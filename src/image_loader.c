#if defined(_WIN32) && !defined(__APPLE__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <share.h>
#include <wincodec.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#elif defined(__APPLE__) || defined(__linux__)
#include "compat/common/win32_posix_shim.h"
#include <pthread.h>
#endif
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
#include <emmintrin.h>
#endif
#include <webp/decode.h>
#include <webp/encode.h>
#include <webp/demux.h>
#include <webp/mux.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
#include "image_loader.h"
extern bool zupather_paths_equal(const char *a, const char *b);

#if defined(_WIN32) && !defined(__APPLE__)
#define STBI_NO_SIMD
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb/stb_image_write.h"
#endif

extern void log_app_error(const char *category, const char *fmt, ...);

struct VideoPlaybackCtx {
#if defined(_WIN32) && !defined(__APPLE__)
    IMFSourceReader *reader;
#else
    void            *reader;
#endif
    int              disp_width;
    int              disp_height;
    int              surface_width;
    int              surface_height;
    int              stride;
    int              fps;
    int              frame_interval_ms;
    DWORD            last_tick;
    uint8_t         *frame_buf;
};

#define ZP_WEBP_MIN_FRAME_MS 10

typedef struct {
    uint32_t file_off;   /* file offset of ANMF frame payload (sub-chunks start, +16 past ANMF header) */
    uint32_t sub_len;    /* byte length of sub-chunks (csz - 16) */
    uint16_t x, y, w, h; /* frame rect on canvas */
    uint16_t dur_ms;
    uint8_t  dispose;    /* 1 = clear prev rect after display */
    uint8_t  no_blend;   /* 1 = overwrite, 0 = Porter-Duff over */
} ZpWebpFrameEntry;

struct WebPPlaybackCtx {
    char                filepath[MAX_PATH];
    FILE               *fp;
    ZpWebpFrameEntry   *entries;
    uint32_t            frame_count;
    uint32_t            max_chunk_len;
    uint8_t            *chunk_buf;       /* reusable compressed chunk buffer (30-byte synthetic header + payload) */

    int                 canvas_w;
    int                 canvas_h;
    int                 target_w;
    int                 target_h;
    int                 has_alpha;
    int                 is_opaque;
    int                 all_standalone;
    int                 direct_back;     /* 1 = all frames standalone opaque 1:1 -> decode straight to back_bits */

    uint32_t           *work_canvas;     /* straight BGRA accumulation canvas (allocated only when !direct_back) */
    uint32_t           *scratch_tile;    /* temp decode buffer for blend==0 frames (allocated lazily) */
    size_t              scratch_cap;
    uint32_t           *premul_buf;      /* temp premul canvas for resized transparent animated WebP (allocated lazily) */
    size_t              premul_cap;

    int                 cur_frame_idx;
    int                 cur_end_ms;
    DWORD               base_ms;
    int                 started;
    int                 hibernated;

    /* Prev frame disposal tracking inside worker */
    uint32_t            decoded_idx;
    int                 has_prev_disp;
    uint16_t            prev_x, prev_y, prev_w, prev_h;
    uint8_t             prev_dispose;

    /* Double-buffered 32-bit PBGRA DIBs (created/destroyed on UI thread only) */
    HBITMAP             front_hbm;
    HDC                 front_hdc;
    void               *front_bits;
    HBITMAP             back_hbm;
    HDC                 back_hdc;
    void               *back_bits;

    /* Worker -> UI handoff state */
    volatile uint32_t   target_idx;
    int                 back_frame_idx;
    int                 back_delay_ms;
    volatile int        back_ready;
    volatile int        decode_failed;
    volatile int        stop_flag;
    void               *scale_xw_buf;
    int                 scale_xw_cap;

#if defined(_WIN32) && !defined(__APPLE__)
    CRITICAL_SECTION    cs;
    int                 cs_init;
    HANDLE              hWakeEvent;
    HANDLE              hThread;
#elif defined(__APPLE__) || defined(__linux__)
    pthread_mutex_t     mtx;
    pthread_cond_t      cond;
    int                 mtx_init;
    int                 wake_pending;
    pthread_t           thread;
    int                 thread_started;
#endif
};

static inline DWORD zp_anim_now_ms(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    return timeGetTime();
#else
    return GetTickCount();
#endif
}

static bool check_pbgra_all_opaque(const uint32_t *px, int w, int h) {
    if (!px || w <= 0 || h <= 0) return false;
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        if ((px[i] & 0xFF000000u) != 0xFF000000u) return false;
    }
    return true;
}

static FILE *zp_webp_open_ro(const char *path) {
    if (!path || !path[0]) return NULL;
#if defined(_WIN32) && !defined(__APPLE__)
    return _fsopen(path, "rb", _SH_DENYNO);
#else
    return fopen(path, "rb");
#endif
}

static inline uint32_t zp_rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint32_t zp_rd_le24(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static inline void zp_wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline void zp_wr_le24(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
}

static void zp_fill_rect_bgra(uint32_t *canvas, int cw, int x, int y, int w, int h, uint32_t color) {
    for (int row = 0; row < h; row++) {
        uint32_t *dst = canvas + (size_t)(y + row) * (size_t)cw + (size_t)x;
        if (color == 0) {
            memset(dst, 0, (size_t)w * 4u);
        } else {
            for (int col = 0; col < w; col++) dst[col] = color;
        }
    }
}

static int zp_has_sse2_wp(void) {
    static int s_init = 0, s_has = 0;
    if (!s_init) {
        s_init = 1;
#if defined(_WIN32) && !defined(__APPLE__)
        s_has = IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE) ? 1 : 0;
#elif defined(__SSE2__)
        s_has = 1;
#endif
    }
    return s_has;
}

static inline uint32_t zp_wp_div255(uint32_t x) {
    uint32_t t = x + 128u;
    return (t + (t >> 8)) >> 8;
}

static inline void zp_blend_over_pixel_scalar(uint32_t *dst_px, uint32_t sp) {
    uint32_t sa = sp >> 24;
    if (sa == 255) {
        *dst_px = sp;
    } else if (sa != 0) {
        uint32_t dp = *dst_px;
        uint32_t da = dp >> 24;
        if (da == 0) {
            *dst_px = sp;
        } else if (da == 255) {
            uint32_t inv_a = 255u - sa;
            uint32_t sr = (sp >> 16) & 0xFFu, sg = (sp >> 8) & 0xFFu, sb = sp & 0xFFu;
            uint32_t dr = (dp >> 16) & 0xFFu, dg = (dp >> 8) & 0xFFu, db = dp & 0xFFu;
            uint32_t r = zp_wp_div255(sr * sa + dr * inv_a);
            uint32_t g = zp_wp_div255(sg * sa + dg * inv_a);
            uint32_t b = zp_wp_div255(sb * sa + db * inv_a);
            *dst_px = 0xFF000000u | (r << 16) | (g << 8) | b;
        } else {
            uint32_t inv_sa = 255u - sa;
            uint32_t da_scaled = zp_wp_div255(da * inv_sa);
            uint32_t out_a = sa + da_scaled;
            if (out_a == 0) {
                *dst_px = 0;
            } else {
                uint32_t sr = (sp >> 16) & 0xFFu, sg = (sp >> 8) & 0xFFu, sb = sp & 0xFFu;
                uint32_t dr = (dp >> 16) & 0xFFu, dg = (dp >> 8) & 0xFFu, db = dp & 0xFFu;
                uint32_t half = out_a >> 1;
                uint32_t r = (sr * sa + dr * da_scaled + half) / out_a;
                uint32_t g = (sg * sa + dg * da_scaled + half) / out_a;
                uint32_t b = (sb * sa + db * da_scaled + half) / out_a;
                if (r > 255) r = 255;
                if (g > 255) g = 255;
                if (b > 255) b = 255;
                *dst_px = (out_a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
}

#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
#if defined(__GNUC__) && defined(__i386__)
#define ZP_WP_ALIGN_STACK __attribute__((force_align_arg_pointer))
#else
#define ZP_WP_ALIGN_STACK
#endif

static inline __attribute__((target("sse2"), always_inline)) __m128i zp_wp_sse2_div255(__m128i x, __m128i c128) {
    __m128i t = _mm_add_epi16(x, c128);
    return _mm_srli_epi16(_mm_add_epi16(t, _mm_srli_epi16(t, 8)), 8);
}

static __attribute__((target("sse2"))) ZP_WP_ALIGN_STACK void zp_blend_over_rect_sse2(
    uint32_t *canvas, int cw, int fx, int fy, int fw, int fh, const uint32_t *src)
{
    const __m128i zero   = _mm_setzero_si128();
    const __m128i ff     = _mm_set1_epi8(-1);
    const __m128i c128   = _mm_set1_epi16(128);
    const __m128i c255   = _mm_set1_epi16(255);
    const __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);

    for (int row = 0; row < fh; row++) {
        uint32_t *dst_row = canvas + (size_t)(fy + row) * (size_t)cw + (size_t)fx;
        const uint32_t *src_row = src + (size_t)row * (size_t)fw;
        int col = 0;
        for (; col + 4 <= fw; col += 4) {
            __m128i s4 = _mm_loadu_si128((const __m128i *)(src_row + col));
            int m0 = _mm_movemask_epi8(_mm_cmpeq_epi8(s4, zero)) & 0x8888;
            if (m0 == 0x8888) continue;

            int m255 = _mm_movemask_epi8(_mm_cmpeq_epi8(s4, ff)) & 0x8888;
            if (m255 == 0x8888) {
                _mm_storeu_si128((__m128i *)(dst_row + col), s4);
                continue;
            }
            if ((m0 | m255) == 0x8888) {
                __m128i d4 = _mm_loadu_si128((const __m128i *)(dst_row + col));
                __m128i keep = _mm_srai_epi32(s4, 31);
                _mm_storeu_si128((__m128i *)(dst_row + col), _mm_or_si128(_mm_and_si128(keep, s4), _mm_andnot_si128(keep, d4)));
                continue;
            }

            __m128i d4 = _mm_loadu_si128((const __m128i *)(dst_row + col));
            int md255 = _mm_movemask_epi8(_mm_cmpeq_epi8(d4, ff)) & 0x8888;
            if (md255 == 0x8888) {
                __m128i s_lo  = _mm_unpacklo_epi8(s4, zero);
                __m128i sa_lo = _mm_shufflehi_epi16(_mm_shufflelo_epi16(s_lo, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
                __m128i d_lo  = _mm_unpacklo_epi8(d4, zero);
                __m128i o_lo  = zp_wp_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(s_lo, sa_lo), _mm_mullo_epi16(d_lo, _mm_sub_epi16(c255, sa_lo))), c128);

                __m128i s_hi  = _mm_unpackhi_epi8(s4, zero);
                __m128i sa_hi = _mm_shufflehi_epi16(_mm_shufflelo_epi16(s_hi, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
                __m128i d_hi  = _mm_unpackhi_epi8(d4, zero);
                __m128i o_hi  = zp_wp_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(s_hi, sa_hi), _mm_mullo_epi16(d_hi, _mm_sub_epi16(c255, sa_hi))), c128);

                __m128i out4 = _mm_or_si128(_mm_packus_epi16(o_lo, o_hi), mask_a);
                _mm_storeu_si128((__m128i *)(dst_row + col), out4);
            } else {
                for (int k = 0; k < 4; k++) zp_blend_over_pixel_scalar(&dst_row[col + k], src_row[col + k]);
            }
        }
        for (; col < fw; col++) zp_blend_over_pixel_scalar(&dst_row[col], src_row[col]);
    }
}

static __attribute__((target("sse2"))) ZP_WP_ALIGN_STACK void zp_copy_bgra_to_pbgra_sse2(
    const uint32_t *src, uint32_t *dst, size_t n_px)
{
    const __m128i zero   = _mm_setzero_si128();
    const __m128i ff     = _mm_set1_epi8(-1);
    const __m128i c128   = _mm_set1_epi16(128);
    const __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);

    size_t i = 0;
    for (; i + 4 <= n_px; i += 4) {
        __m128i s4 = _mm_loadu_si128((const __m128i *)(src + i));
        int m0 = _mm_movemask_epi8(_mm_cmpeq_epi8(s4, zero)) & 0x8888;
        if (m0 == 0x8888) {
            _mm_storeu_si128((__m128i *)(dst + i), zero);
            continue;
        }
        int m255 = _mm_movemask_epi8(_mm_cmpeq_epi8(s4, ff)) & 0x8888;
        if (m255 == 0x8888) {
            _mm_storeu_si128((__m128i *)(dst + i), s4);
            continue;
        }
        __m128i s_lo  = _mm_unpacklo_epi8(s4, zero);
        __m128i sa_lo = _mm_shufflehi_epi16(_mm_shufflelo_epi16(s_lo, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
        __m128i o_lo  = zp_wp_sse2_div255(_mm_mullo_epi16(s_lo, sa_lo), c128);

        __m128i s_hi  = _mm_unpackhi_epi8(s4, zero);
        __m128i sa_hi = _mm_shufflehi_epi16(_mm_shufflelo_epi16(s_hi, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3));
        __m128i o_hi  = zp_wp_sse2_div255(_mm_mullo_epi16(s_hi, sa_hi), c128);

        __m128i rgb   = _mm_andnot_si128(mask_a, _mm_packus_epi16(o_lo, o_hi));
        __m128i out4  = _mm_or_si128(rgb, _mm_and_si128(s4, mask_a));
        _mm_storeu_si128((__m128i *)(dst + i), out4);
    }
    for (; i < n_px; ++i) {
        uint32_t sp = src[i];
        uint32_t a = sp >> 24;
        if (a == 255u) {
            dst[i] = sp;
        } else if (a == 0u) {
            dst[i] = 0u;
        } else {
            uint32_t r = zp_wp_div255(((sp >> 16) & 0xFFu) * a);
            uint32_t g = zp_wp_div255(((sp >> 8) & 0xFFu) * a);
            uint32_t b = zp_wp_div255((sp & 0xFFu) * a);
            dst[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}
#endif

static void zp_blend_over_rect(uint32_t *canvas, int cw, int fx, int fy, int fw, int fh, const uint32_t *src) {
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
    if (zp_has_sse2_wp()) {
        zp_blend_over_rect_sse2(canvas, cw, fx, fy, fw, fh, src);
        return;
    }
#endif
    for (int row = 0; row < fh; row++) {
        uint32_t *dst_row = canvas + (size_t)(fy + row) * (size_t)cw + (size_t)fx;
        const uint32_t *src_row = src + (size_t)row * (size_t)fw;
        int col = 0;
        for (; col + 4 <= fw; ) {
            if (((src_row[col] | src_row[col + 1] | src_row[col + 2] | src_row[col + 3]) & 0xFF000000u) == 0) {
                col += 4;
                continue;
            }
            for (int k = 0; k < 4; k++, col++) {
                zp_blend_over_pixel_scalar(&dst_row[col], src_row[col]);
            }
        }
        for (; col < fw; col++) {
            zp_blend_over_pixel_scalar(&dst_row[col], src_row[col]);
        }
    }
}

static void zp_copy_bgra_to_pbgra(const uint32_t *src, uint32_t *dst, int w, int h) {
    if (!src || !dst || w <= 0 || h <= 0) return;
    size_t n_px = (size_t)w * (size_t)h;
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
    if (zp_has_sse2_wp()) {
        zp_copy_bgra_to_pbgra_sse2(src, dst, n_px);
        return;
    }
#endif
    for (size_t i = 0; i < n_px; ++i) {
        uint32_t sp = src[i];
        uint32_t a = sp >> 24;
        if (a == 255u) {
            dst[i] = sp;
        } else if (a == 0u) {
            dst[i] = 0u;
        } else {
            uint32_t r = zp_wp_div255(((sp >> 16) & 0xFFu) * a);
            uint32_t g = zp_wp_div255(((sp >> 8) & 0xFFu) * a);
            uint32_t b = zp_wp_div255((sp & 0xFFu) * a);
            dst[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

static int zp_decode_subchunks_bgra(
    uint8_t *buf_with_30b_head, uint32_t sub_len, int fw, int fh,
    uint8_t *out_ptr, int out_stride_bytes, size_t out_buf_bytes)
{
    if (sub_len < 8) return 0;
    uint8_t *sub = buf_with_30b_head + 30;
    uint8_t *webp_ptr = buf_with_30b_head;
    size_t   webp_len = 0;

    if (memcmp(sub, "VP8 ", 4) == 0 || memcmp(sub, "VP8L", 4) == 0) {
        webp_ptr = buf_with_30b_head + 18;
        memcpy(webp_ptr, "RIFF", 4);
        zp_wr_le32(webp_ptr + 4, 4u + sub_len);
        memcpy(webp_ptr + 8, "WEBP", 4);
        webp_len = 12u + (size_t)sub_len;
    } else {
        int has_alph = (memcmp(sub, "ALPH", 4) == 0);
        memcpy(buf_with_30b_head, "RIFF", 4);
        zp_wr_le32(buf_with_30b_head + 4, 22u + sub_len);
        memcpy(buf_with_30b_head + 8, "WEBP", 4);
        memcpy(buf_with_30b_head + 12, "VP8X", 4);
        zp_wr_le32(buf_with_30b_head + 16, 10u);
        buf_with_30b_head[20] = has_alph ? 0x10 : 0x00;
        buf_with_30b_head[21] = 0;
        buf_with_30b_head[22] = 0;
        buf_with_30b_head[23] = 0;
        zp_wr_le24(buf_with_30b_head + 24, (uint32_t)(fw - 1));
        zp_wr_le24(buf_with_30b_head + 27, (uint32_t)(fh - 1));
        webp_ptr = buf_with_30b_head;
        webp_len = 30u + (size_t)sub_len;
    }

    uint8_t *res = WebPDecodeBGRAInto(webp_ptr, webp_len, out_ptr, out_buf_bytes, out_stride_bytes);
    return (res != NULL);
}

static int zp_scan_riff_index(
    FILE *f, long file_sz,
    int *out_w, int *out_h, uint32_t *out_frames,
    int *out_has_alpha, int *out_all_standalone,
    ZpWebpFrameEntry **out_entries, uint32_t *out_max_chunk_len)
{
    uint8_t hdr[12];
    if (file_sz < 20) return 0;
    fseek(f, 0, SEEK_SET);
    if (fread(hdr, 1, 12, f) != 12) return 0;
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WEBP", 4) != 0) return 0;

    int cw = 0, ch = 0, has_alpha = 0, is_anim = 0;
    uint32_t max_len = 0;

    ZpWebpFrameEntry *entries = NULL;
    uint32_t count = 0, cap = 0;

    long pos = 12;
    while (pos + 8 <= file_sz) {
        uint8_t chdr[8];
        if (fseek(f, pos, SEEK_SET) != 0 || fread(chdr, 1, 8, f) != 8) break;
        uint32_t csz = zp_rd_le32(chdr + 4);
        long payload_pos = pos + 8;
        if (payload_pos + (long)csz > file_sz) break;

        if (memcmp(chdr, "VP8X", 4) == 0 && csz >= 10) {
            uint8_t vp8x[10];
            if (fread(vp8x, 1, 10, f) != 10) break;
            is_anim   = (vp8x[0] & 0x02) != 0;
            has_alpha = (vp8x[0] & 0x10) != 0;
            cw = (int)(1u + zp_rd_le24(vp8x + 4));
            ch = (int)(1u + zp_rd_le24(vp8x + 7));
        } else if (memcmp(chdr, "ANMF", 4) == 0 && csz > 16) {
            uint8_t anmf[16];
            if (fread(anmf, 1, 16, f) != 16) break;
            uint32_t sub_len = csz - 16u;
            uint16_t fx = (uint16_t)(zp_rd_le24(anmf + 0) * 2u);
            uint16_t fy = (uint16_t)(zp_rd_le24(anmf + 3) * 2u);
            uint16_t fw = (uint16_t)(1u + zp_rd_le24(anmf + 6));
            uint16_t fh = (uint16_t)(1u + zp_rd_le24(anmf + 9));
            uint32_t dur = zp_rd_le24(anmf + 12);
            if (dur < ZP_WEBP_MIN_FRAME_MS) dur = ZP_WEBP_MIN_FRAME_MS;
            if (dur > 60000u) dur = 60000u;
            uint8_t flags = anmf[15];

            if (cw > 0 && ch > 0 && (int)fx + fw <= cw && (int)fy + fh <= ch && fw > 0 && fh > 0) {
                if (count >= cap) {
                    uint32_t ncap = cap ? cap * 2 : 128;
                    ZpWebpFrameEntry *tmp = (ZpWebpFrameEntry *)realloc(entries, (size_t)ncap * sizeof(ZpWebpFrameEntry));
                    if (!tmp) { free(entries); return 0; }
                    entries = tmp;
                    cap = ncap;
                }
                ZpWebpFrameEntry *e = &entries[count++];
                e->file_off = (uint32_t)(payload_pos + 16);
                e->sub_len  = sub_len;
                e->x = fx; e->y = fy; e->w = fw; e->h = fh;
                e->dur_ms   = (uint16_t)dur;
                e->dispose  = (uint8_t)(flags & 1u);
                e->no_blend = (uint8_t)((flags >> 1) & 1u);
                if (sub_len > max_len) max_len = sub_len;
            }
        } else if (!is_anim && count == 0 && (memcmp(chdr, "VP8 ", 4) == 0 || memcmp(chdr, "VP8L", 4) == 0)) {
            if (cw == 0 || ch == 0) {
                uint8_t probe[64];
                size_t pn = (size_t)file_sz < sizeof(probe) ? (size_t)file_sz : sizeof(probe);
                fseek(f, 0, SEEK_SET);
                if (fread(probe, 1, pn, f) == pn) {
                    WebPGetInfo(probe, pn, &cw, &ch);
                }
            }
            if (cw > 0 && ch > 0) {
                entries = (ZpWebpFrameEntry *)calloc(1, sizeof(ZpWebpFrameEntry));
                if (!entries) return 0;
                entries[0].file_off = 0;
                entries[0].sub_len  = (uint32_t)file_sz;
                entries[0].x = 0; entries[0].y = 0;
                entries[0].w = (uint16_t)cw; entries[0].h = (uint16_t)ch;
                entries[0].dur_ms = 100;
                entries[0].dispose = 0;
                entries[0].no_blend = 1;
                count = 1;
                max_len = (uint32_t)file_sz;
            }
            break;
        }

        long step = 8L + (long)csz + (long)(csz & 1u);
        pos += step;
    }

    if (cw <= 0 || ch <= 0 || count == 0) {
        free(entries);
        return 0;
    }

    int all_standalone = 1;
    for (uint32_t i = 0; i < count; ++i) {
        const ZpWebpFrameEntry *e = &entries[i];
        int full_rect = (e->x == 0 && e->y == 0 && (int)e->w == cw && (int)e->h == ch);
        if (!full_rect || (i > 0 && e->no_blend == 0 && has_alpha)) {
            all_standalone = 0;
            break;
        }
    }

    *out_w = cw;
    *out_h = ch;
    *out_frames = count;
    *out_has_alpha = has_alpha;
    *out_all_standalone = all_standalone;
    *out_entries = entries;
    *out_max_chunk_len = max_len;
    return 1;
}

static int zp_webp_is_standalone_frame(const WebPPlaybackCtx *wctx, uint32_t idx) {
    if (!wctx || idx >= wctx->frame_count || !wctx->entries) return 0;
    if (idx == 0) return 1;
    const ZpWebpFrameEntry *e = &wctx->entries[idx];
    int full_rect = (e->x == 0 && e->y == 0 && (int)e->w == wctx->canvas_w && (int)e->h == wctx->canvas_h);
    if (full_rect && (e->no_blend == 1 || !wctx->has_alpha)) return 1;
    const ZpWebpFrameEntry *prev = &wctx->entries[idx - 1u];
    if (prev->dispose == 1 && prev->x == 0 && prev->y == 0 &&
        (int)prev->w == wctx->canvas_w && (int)prev->h == wctx->canvas_h) {
        return 1;
    }
    return 0;
}

static int zp_webp_decode_frame_onto_canvas(WebPPlaybackCtx *wctx, uint32_t *canvas, uint32_t idx, bool update_disp) {
    if (!wctx || !wctx->fp || !wctx->chunk_buf || !canvas || idx >= wctx->frame_count) return 0;
    const ZpWebpFrameEntry *e = &wctx->entries[idx];

    if (wctx->frame_count == 1 && e->file_off == 0) {
        fseek(wctx->fp, 0, SEEK_SET);
        if (fread(wctx->chunk_buf, 1, e->sub_len, wctx->fp) != e->sub_len) return 0;
        uint8_t *ok = WebPDecodeBGRAInto(
            wctx->chunk_buf, e->sub_len,
            (uint8_t *)canvas, (size_t)wctx->canvas_w * (size_t)wctx->canvas_h * 4u, wctx->canvas_w * 4);
        return ok != NULL;
    }

    if (idx == 0) {
        zp_fill_rect_bgra(canvas, wctx->canvas_w, 0, 0, wctx->canvas_w, wctx->canvas_h, 0);
        if (update_disp) wctx->has_prev_disp = 0;
    } else if (update_disp && wctx->has_prev_disp && wctx->prev_dispose == 1) {
        zp_fill_rect_bgra(canvas, wctx->canvas_w, wctx->prev_x, wctx->prev_y, wctx->prev_w, wctx->prev_h, 0);
    }

    if (fseek(wctx->fp, (long)e->file_off, SEEK_SET) != 0) return 0;
    if (fread(wctx->chunk_buf + 30, 1, e->sub_len, wctx->fp) != e->sub_len) return 0;

    int ok = 0;
    if (idx == 0 || e->no_blend == 1 || (wctx->direct_back && canvas != wctx->work_canvas)) {
        uint8_t *dst_ptr = (uint8_t *)(canvas + (size_t)e->y * (size_t)wctx->canvas_w + (size_t)e->x);
        size_t rem_bytes = ((size_t)(wctx->canvas_h - e->y) * (size_t)wctx->canvas_w - (size_t)e->x) * 4u;
        ok = zp_decode_subchunks_bgra(
            wctx->chunk_buf, e->sub_len, e->w, e->h,
            dst_ptr, wctx->canvas_w * 4, rem_bytes);
    } else {
        size_t need = (size_t)e->w * (size_t)e->h * 4u;
        if (wctx->scratch_cap < need) {
            uint32_t *tmp = (uint32_t *)realloc(wctx->scratch_tile, need);
            if (!tmp) return 0;
            wctx->scratch_tile = tmp;
            wctx->scratch_cap = need;
        }
        ok = zp_decode_subchunks_bgra(
            wctx->chunk_buf, e->sub_len, e->w, e->h,
            (uint8_t *)wctx->scratch_tile, e->w * 4, need);
        if (ok) {
            zp_blend_over_rect(canvas, wctx->canvas_w, e->x, e->y, e->w, e->h, wctx->scratch_tile);
        }
    }

    if (ok && update_disp) {
        wctx->decoded_idx = idx;
        wctx->has_prev_disp = 1;
        wctx->prev_x = e->x; wctx->prev_y = e->y; wctx->prev_w = e->w; wctx->prev_h = e->h;
        wctx->prev_dispose = e->dispose;
    }
    return ok;
}

typedef struct {
    int x0;
    int x1;
    uint16_t fx;
    uint16_t inv_fx;
} RealtimeXWeightInt;

static void scale_bgra_realtime_bilinear_ctx(
    const uint8_t *src, int src_w, int src_h,
    uint8_t *dst, int dst_w, int dst_h,
    void **cache_xw, int *cache_cap
);

static int zp_webp_decode_to_target(WebPPlaybackCtx *wctx, uint32_t want, uint32_t *dst_bits, bool check_abort) {
    if (!wctx || want >= wctx->frame_count || !dst_bits) return 0;

    if (wctx->direct_back && wctx->target_w == wctx->canvas_w && wctx->target_h == wctx->canvas_h) {
        if (check_abort && wctx->stop_flag) return 0;
        return zp_webp_decode_frame_onto_canvas(wctx, dst_bits, want, false);
    }

    if (!wctx->work_canvas) return 0;
    if (!(wctx->has_prev_disp && wctx->decoded_idx == want)) {
        if (zp_webp_is_standalone_frame(wctx, want)) {
            const ZpWebpFrameEntry *e = &wctx->entries[want];
            int full_overwrite = (e->x == 0 && e->y == 0 && (int)e->w == wctx->canvas_w && (int)e->h == wctx->canvas_h &&
                                  (e->no_blend == 1 || !wctx->has_alpha));
            if (want > 0 && !full_overwrite) {
                zp_fill_rect_bgra(wctx->work_canvas, wctx->canvas_w, 0, 0, wctx->canvas_w, wctx->canvas_h, 0);
            }
            wctx->has_prev_disp = 0;
            if (!zp_webp_decode_frame_onto_canvas(wctx, wctx->work_canvas, want, true)) return 0;
        } else {
            uint32_t kf = want;
            while (kf > 0 && !zp_webp_is_standalone_frame(wctx, kf)) kf--;

            uint32_t start = kf;
            if (wctx->has_prev_disp && wctx->decoded_idx < want && wctx->decoded_idx >= kf) {
                start = wctx->decoded_idx + 1u;
            } else if (kf > 0) {
                const ZpWebpFrameEntry *ek = &wctx->entries[kf];
                int full_overwrite = (ek->x == 0 && ek->y == 0 && (int)ek->w == wctx->canvas_w && (int)ek->h == wctx->canvas_h &&
                                      (ek->no_blend == 1 || !wctx->has_alpha));
                if (!full_overwrite) {
                    zp_fill_rect_bgra(wctx->work_canvas, wctx->canvas_w, 0, 0, wctx->canvas_w, wctx->canvas_h, 0);
                }
                wctx->has_prev_disp = 0;
            }

            for (uint32_t i = start; i <= want; i++) {
                if (check_abort && (wctx->stop_flag || wctx->target_idx != want)) return 0;
                if (!zp_webp_decode_frame_onto_canvas(wctx, wctx->work_canvas, i, true)) return 0;
            }
        }
    }

    if (check_abort && (wctx->stop_flag || wctx->target_idx != want)) return 0;

    if (wctx->target_w == wctx->canvas_w && wctx->target_h == wctx->canvas_h) {
        if (wctx->is_opaque || !wctx->has_alpha) {
            memcpy(dst_bits, wctx->work_canvas, (size_t)wctx->canvas_w * (size_t)wctx->canvas_h * 4u);
        } else {
            zp_copy_bgra_to_pbgra(wctx->work_canvas, dst_bits, wctx->canvas_w, wctx->canvas_h);
        }
    } else if (wctx->target_w > 0 && wctx->target_h > 0 && wctx->canvas_w > 0 && wctx->canvas_h > 0) {
        const uint8_t *scale_src = (const uint8_t *)wctx->work_canvas;
        if (!wctx->is_opaque && wctx->has_alpha) {
            size_t need = (size_t)wctx->canvas_w * (size_t)wctx->canvas_h * 4u;
            if (wctx->premul_cap < need) {
                uint32_t *tmp = (uint32_t *)realloc(wctx->premul_buf, need);
                if (!tmp) return 0;
                wctx->premul_buf = tmp;
                wctx->premul_cap = need;
            }
            zp_copy_bgra_to_pbgra(wctx->work_canvas, wctx->premul_buf, wctx->canvas_w, wctx->canvas_h);
            scale_src = (const uint8_t *)wctx->premul_buf;
        }
        scale_bgra_realtime_bilinear_ctx(
            scale_src, wctx->canvas_w, wctx->canvas_h,
            (uint8_t *)dst_bits, wctx->target_w, wctx->target_h,
            &wctx->scale_xw_buf, &wctx->scale_xw_cap
        );
    }
    return 1;
}

static void webp_ctx_lock(WebPPlaybackCtx *wctx) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (wctx->cs_init) EnterCriticalSection(&wctx->cs);
#elif defined(__APPLE__) || defined(__linux__)
    if (wctx->mtx_init) pthread_mutex_lock(&wctx->mtx);
#else
    (void)wctx;
#endif
}

static void webp_ctx_unlock(WebPPlaybackCtx *wctx) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (wctx->cs_init) LeaveCriticalSection(&wctx->cs);
#elif defined(__APPLE__) || defined(__linux__)
    if (wctx->mtx_init) pthread_mutex_unlock(&wctx->mtx);
#else
    (void)wctx;
#endif
}

static void webp_ctx_signal_wake(WebPPlaybackCtx *wctx) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (wctx->hWakeEvent) SetEvent(wctx->hWakeEvent);
#elif defined(__APPLE__) || defined(__linux__)
    if (wctx->mtx_init) {
        wctx->wake_pending = 1;
        pthread_cond_signal(&wctx->cond);
    }
#else
    (void)wctx;
#endif
}

static void webp_worker_run_loop(WebPPlaybackCtx *wctx) {
    for (;;) {
#if defined(_WIN32) && !defined(__APPLE__)
        if (wctx->hWakeEvent) {
            WaitForSingleObject(wctx->hWakeEvent, INFINITE);
        }
        if (wctx->stop_flag) break;
#elif defined(__APPLE__) || defined(__linux__)
        pthread_mutex_lock(&wctx->mtx);
        while (!wctx->stop_flag && wctx->back_ready && !wctx->wake_pending) {
            pthread_cond_wait(&wctx->cond, &wctx->mtx);
        }
        wctx->wake_pending = 0;
        int do_stop = wctx->stop_flag;
        pthread_mutex_unlock(&wctx->mtx);
        if (do_stop) break;
#else
        break;
#endif

        for (;;) {
            webp_ctx_lock(wctx);
            int stop = wctx->stop_flag;
            int ready = wctx->back_ready;
            uint32_t want = wctx->target_idx;
            uint32_t *dst_bits = (uint32_t *)wctx->back_bits;
            webp_ctx_unlock(wctx);

            if (stop || ready || !dst_bits || !wctx->fp || want >= wctx->frame_count) break;

            int ok = zp_webp_decode_to_target(wctx, want, dst_bits, true);
            int delay_ms = (int)wctx->entries[want].dur_ms;
            if (delay_ms < ZP_WEBP_MIN_FRAME_MS) delay_ms = ZP_WEBP_MIN_FRAME_MS;

            webp_ctx_lock(wctx);
            if (ok && !wctx->stop_flag && !wctx->back_ready && wctx->target_idx == want && (uint32_t *)wctx->back_bits == dst_bits) {
                wctx->back_frame_idx = (int)want;
                wctx->back_delay_ms = delay_ms;
                wctx->back_ready = 1;
                wctx->decode_failed = 0;
            } else if (!ok && !wctx->stop_flag && wctx->target_idx == want) {
                wctx->decode_failed = 1;
            }
            int more = (!wctx->stop_flag && !wctx->back_ready && !wctx->decode_failed);
            webp_ctx_unlock(wctx);

            if (!more) break;
        }
    }
}

#if defined(_WIN32) && !defined(__APPLE__)
static DWORD WINAPI webp_worker_proc(LPVOID param) {
    webp_worker_run_loop((WebPPlaybackCtx *)param);
    return 0;
}
#elif defined(__APPLE__) || defined(__linux__)
static void *webp_worker_proc(void *param) {
    webp_worker_run_loop((WebPPlaybackCtx *)param);
    return NULL;
}
#endif

static void webp_ctx_start_worker(WebPPlaybackCtx *wctx) {
    if (!wctx) return;
    wctx->stop_flag = 0;
#if defined(_WIN32) && !defined(__APPLE__)
    if (!wctx->cs_init) {
        InitializeCriticalSection(&wctx->cs);
        wctx->cs_init = 1;
    }
    if (!wctx->hWakeEvent) {
        wctx->hWakeEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
    }
    if (!wctx->hThread && wctx->hWakeEvent) {
        wctx->hThread = CreateThread(NULL, 0, webp_worker_proc, wctx, 0, NULL);
        if (wctx->hThread) {
            SetEvent(wctx->hWakeEvent);
        }
    }
#elif defined(__APPLE__) || defined(__linux__)
    if (!wctx->mtx_init) {
        pthread_mutex_init(&wctx->mtx, NULL);
        pthread_cond_init(&wctx->cond, NULL);
        wctx->mtx_init = 1;
    }
    if (!wctx->thread_started) {
        wctx->wake_pending = 1;
        if (pthread_create(&wctx->thread, NULL, webp_worker_proc, wctx) == 0) {
            wctx->thread_started = 1;
        }
    }
#endif
}

static void webp_ctx_stop_worker(WebPPlaybackCtx *wctx) {
    if (!wctx) return;
#if defined(_WIN32) && !defined(__APPLE__)
    if (wctx->hThread) {
        webp_ctx_lock(wctx);
        wctx->stop_flag = 1;
        webp_ctx_unlock(wctx);
        if (wctx->hWakeEvent) SetEvent(wctx->hWakeEvent);
        WaitForSingleObject(wctx->hThread, 5000);
        CloseHandle(wctx->hThread);
        wctx->hThread = NULL;
    }
#elif defined(__APPLE__) || defined(__linux__)
    if (wctx->thread_started) {
        pthread_mutex_lock(&wctx->mtx);
        wctx->stop_flag = 1;
        wctx->wake_pending = 1;
        pthread_cond_signal(&wctx->cond);
        pthread_mutex_unlock(&wctx->mtx);
        pthread_join(wctx->thread, NULL);
        wctx->thread_started = 0;
    }
#endif
}

static void webp_ctx_destroy_sync(WebPPlaybackCtx *wctx) {
    if (!wctx) return;
#if defined(_WIN32) && !defined(__APPLE__)
    if (wctx->hWakeEvent) { CloseHandle(wctx->hWakeEvent); wctx->hWakeEvent = NULL; }
    if (wctx->cs_init) { DeleteCriticalSection(&wctx->cs); wctx->cs_init = 0; }
#elif defined(__APPLE__) || defined(__linux__)
    if (wctx->mtx_init) {
        pthread_cond_destroy(&wctx->cond);
        pthread_mutex_destroy(&wctx->mtx);
        wctx->mtx_init = 0;
    }
#endif
}

static void scale_bgra_buffer(const uint8_t *src, int src_w, int src_h, uint8_t *dst, int dst_w, int dst_h, bool is_premultiplied);

static const GUID k_GUID_NULL = { 0, 0, 0, { 0, 0, 0, 0, 0, 0, 0, 0 } };

#if defined(_WIN32) && !defined(__APPLE__)
typedef HRESULT (WINAPI *PFN_MFStartup)(ULONG, DWORD);
typedef HRESULT (WINAPI *PFN_MFShutdown)(void);
typedef HRESULT (WINAPI *PFN_MFCreateAttributes)(IMFAttributes **, UINT32);
typedef HRESULT (WINAPI *PFN_MFCreateMediaType)(IMFMediaType **);
typedef HRESULT (WINAPI *PFN_MFGetStrideForBitmapInfoHeader)(DWORD, DWORD, LONG *);
typedef HRESULT (WINAPI *PFN_MFCreateSourceReaderFromURL)(const WCHAR *, IMFAttributes *, IMFSourceReader **);

static struct {
    bool initialized;
    bool available;
    bool started;
    PFN_MFStartup pMFStartup;
    PFN_MFShutdown pMFShutdown;
    PFN_MFCreateAttributes pMFCreateAttributes;
    PFN_MFCreateMediaType pMFCreateMediaType;
    PFN_MFGetStrideForBitmapInfoHeader pMFGetStrideForBitmapInfoHeader;
    PFN_MFCreateSourceReaderFromURL pMFCreateSourceReaderFromURL;
} g_zp_mf = {0};

static bool zp_mf_ensure(void) {
    if (!g_zp_mf.initialized) {
        g_zp_mf.initialized = true;
        HMODULE hPlat = LoadLibraryA("mfplat.dll");
        HMODULE hRw   = LoadLibraryA("mfreadwrite.dll");
        if (hPlat && hRw) {
            g_zp_mf.pMFStartup = (PFN_MFStartup)(void*)GetProcAddress(hPlat, "MFStartup");
            g_zp_mf.pMFShutdown = (PFN_MFShutdown)(void*)GetProcAddress(hPlat, "MFShutdown");
            g_zp_mf.pMFCreateAttributes = (PFN_MFCreateAttributes)(void*)GetProcAddress(hPlat, "MFCreateAttributes");
            g_zp_mf.pMFCreateMediaType = (PFN_MFCreateMediaType)(void*)GetProcAddress(hPlat, "MFCreateMediaType");
            g_zp_mf.pMFGetStrideForBitmapInfoHeader = (PFN_MFGetStrideForBitmapInfoHeader)(void*)GetProcAddress(hPlat, "MFGetStrideForBitmapInfoHeader");
            g_zp_mf.pMFCreateSourceReaderFromURL = (PFN_MFCreateSourceReaderFromURL)(void*)GetProcAddress(hRw, "MFCreateSourceReaderFromURL");
            if (g_zp_mf.pMFStartup && g_zp_mf.pMFShutdown && g_zp_mf.pMFCreateAttributes &&
                g_zp_mf.pMFCreateMediaType && g_zp_mf.pMFCreateSourceReaderFromURL) {
                g_zp_mf.available = true;
            }
        }
    }
    return g_zp_mf.available;
}
#endif

void image_subsystem_init(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    CoInitialize(NULL);
    if (zp_mf_ensure() && SUCCEEDED(g_zp_mf.pMFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) {
        g_zp_mf.started = true;
    }
#endif
}

void image_subsystem_shutdown(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (g_zp_mf.started && g_zp_mf.pMFShutdown) {
        g_zp_mf.pMFShutdown();
        g_zp_mf.started = false;
    }
    CoUninitialize();
#endif
}

void image_get_basename_no_ext(const char *filepath, char *out_basename, size_t max_len) {
    if (!filepath || !out_basename || max_len == 0) return;
    out_basename[0] = '\0';

    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) {
        last_slash = slash2;
    }

    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_basename, name_start, max_len - 1);
    out_basename[max_len - 1] = '\0';

    char *last_dot = strrchr(out_basename, '.');
    if (last_dot && last_dot != out_basename) {
        *last_dot = '\0';
    }
}

void image_get_extension(const char *filepath, char *out_ext, size_t max_len) {
    if (!filepath || !out_ext || max_len == 0) return;
    out_ext[0] = '\0';
    const char *dot = strrchr(filepath, '.');
    if (dot && *(dot + 1) != '\0') {
        strncpy(out_ext, dot + 1, max_len - 1);
        out_ext[max_len - 1] = '\0';
        for (char *p = out_ext; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + ('a' - 'A'));
        }
    }
}

bool image_is_zuma_native_ext(const char *ext_or_filepath) {
    if (!ext_or_filepath || ext_or_filepath[0] == '\0') return false;
    char ext[16] = {0};
    if (strchr(ext_or_filepath, '.') != NULL) {
        image_get_extension(ext_or_filepath, ext, sizeof(ext));
    } else {
        strncpy(ext, ext_or_filepath, sizeof(ext) - 1);
        for (char *p = ext; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + ('a' - 'A'));
        }
    }
    return (_stricmp(ext, "png") == 0 ||
            _stricmp(ext, "webp") == 0 ||
            _stricmp(ext, "jpg") == 0 ||
            _stricmp(ext, "jpeg") == 0 ||
            _stricmp(ext, "gif") == 0);
}

bool image_is_video_ext(const char *ext_or_filepath) {
    if (!ext_or_filepath || ext_or_filepath[0] == '\0') return false;
    char ext[16] = {0};
    if (strchr(ext_or_filepath, '.') != NULL) {
        image_get_extension(ext_or_filepath, ext, sizeof(ext));
    } else {
        strncpy(ext, ext_or_filepath, sizeof(ext) - 1);
        for (char *p = ext; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + ('a' - 'A'));
        }
    }
    return (_stricmp(ext, "mp4") == 0 ||
            _stricmp(ext, "mkv") == 0 ||
            _stricmp(ext, "avi") == 0 ||
            _stricmp(ext, "mov") == 0 ||
            _stricmp(ext, "wmv") == 0 ||
            _stricmp(ext, "webm") == 0 ||
            _stricmp(ext, "flv") == 0 ||
            _stricmp(ext, "m4v") == 0 ||
            _stricmp(ext, "mpg") == 0 ||
            _stricmp(ext, "mpeg") == 0 ||
            _stricmp(ext, "3gp") == 0 ||
            _stricmp(ext, "ts") == 0 ||
            _stricmp(ext, "m2ts") == 0 ||
            _stricmp(ext, "asf") == 0 ||
            _stricmp(ext, "vob") == 0 ||
            _stricmp(ext, "ogv") == 0 ||
            _stricmp(ext, "divx") == 0);
}


static bool is_webp_file(const char *filepath, const uint8_t *header, size_t header_len) {
    if (header_len >= 12) {
        if (memcmp(header, "RIFF", 4) == 0 && memcmp(header + 8, "WEBP", 4) == 0) {
            return true;
        }
    }
    const char *dot = strrchr(filepath, '.');
    if (dot && _stricmp(dot, ".webp") == 0) {
        return true;
    }
    return false;
}

static HBITMAP create_premultiplied_dib(int width, int height, const uint8_t *bgra, void **out_bits, HDC *out_dc) {
    if (width <= 0 || height <= 0) return NULL;
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; /* Top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    bmi.bmiHeader.biSizeImage = (DWORD)((size_t)width * height * 4);

    void *bits = NULL;
    HBITMAP hbm = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!hbm || !bits) return NULL;

    if (bgra) {
        uint8_t *dst = (uint8_t*)bits;
        for (int i = 0; i < width * height; ++i) {
            uint8_t a = bgra[i * 4 + 3];
            dst[i * 4 + 0] = (uint8_t)(((int)bgra[i * 4 + 0] * a) / 255);
            dst[i * 4 + 1] = (uint8_t)(((int)bgra[i * 4 + 1] * a) / 255);
            dst[i * 4 + 2] = (uint8_t)(((int)bgra[i * 4 + 2] * a) / 255);
            dst[i * 4 + 3] = a;
        }
    }

    HDC screen_dc = GetDC(NULL);
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    SelectObject(mem_dc, hbm);
    ReleaseDC(NULL, screen_dc);

    if (out_bits) *out_bits = bits;
    if (out_dc) *out_dc = mem_dc;
    return hbm;
}

static void zp_webp_free_ctx_resources(WebPPlaybackCtx *wctx, HDC front_hdc, HBITMAP front_hbm, bool free_entries) {
    if (!wctx) return;
    if (wctx->back_hdc && wctx->back_hdc != front_hdc) {
        DeleteDC(wctx->back_hdc);
        wctx->back_hdc = NULL;
    }
    if (wctx->back_hbm && wctx->back_hbm != front_hbm) {
        DeleteObject(wctx->back_hbm);
        wctx->back_hbm = NULL;
    }
    wctx->back_bits = NULL;
    if (wctx->scale_xw_buf) { free(wctx->scale_xw_buf); wctx->scale_xw_buf = NULL; wctx->scale_xw_cap = 0; }
    if (wctx->premul_buf)   { free(wctx->premul_buf);   wctx->premul_buf = NULL;   wctx->premul_cap = 0; }
    if (wctx->scratch_tile) { free(wctx->scratch_tile); wctx->scratch_tile = NULL; wctx->scratch_cap = 0; }
    if (wctx->work_canvas)  { free(wctx->work_canvas);  wctx->work_canvas = NULL; }
    if (wctx->chunk_buf)    { free(wctx->chunk_buf);    wctx->chunk_buf = NULL; }
    if (free_entries && wctx->entries) {
        free(wctx->entries);
        wctx->entries = NULL;
    }
    if (wctx->fp)           { fclose(wctx->fp);         wctx->fp = NULL; }
}

static bool load_webp_internal(const char *filepath, CanvasImage *out_img) {
    FILE *f = zp_webp_open_ro(filepath);
    if (!f) return false;

    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (fsize <= 12) {
        fclose(f);
        return false;
    }

    /* 1. Try streaming RIFF ANMF indexed playback (ZuCompleluxe parity: zero eager file buffer / WebPAnimDecoder) */
    int cw = 0, ch = 0, has_alpha = 0, all_standalone = 0;
    uint32_t frame_count = 0, max_chunk_len = 0;
    ZpWebpFrameEntry *entries = NULL;

    if (zp_scan_riff_index(f, fsize, &cw, &ch, &frame_count, &has_alpha, &all_standalone, &entries, &max_chunk_len) &&
        frame_count > 1 && entries != NULL && cw > 0 && ch > 0) {
        WebPPlaybackCtx *wctx = (WebPPlaybackCtx *)calloc(1, sizeof(WebPPlaybackCtx));
        void *bits = NULL, *back_bits = NULL;
        HDC hdc = NULL, back_hdc = NULL;
        HBITMAP hbm = NULL, back_hbm = NULL;

        if (!wctx) {
            free(entries);
            fclose(f);
            return false;
        }

        strncpy(wctx->filepath, filepath, sizeof(wctx->filepath) - 1);
        wctx->fp = f;
        wctx->entries = entries;
        wctx->frame_count = frame_count;
        wctx->max_chunk_len = max_chunk_len;
        wctx->chunk_buf = (uint8_t *)malloc((size_t)max_chunk_len + 32u);
        wctx->canvas_w = cw;
        wctx->canvas_h = ch;
        wctx->target_w = cw;
        wctx->target_h = ch;
        wctx->has_alpha = has_alpha;
        wctx->all_standalone = all_standalone;
        wctx->is_opaque = (has_alpha == 0) ? 1 : 0;
        wctx->direct_back = (!has_alpha && all_standalone) ? 1 : 0;
        if (!wctx->direct_back) {
            wctx->work_canvas = (uint32_t *)calloc((size_t)cw * (size_t)ch, 4u);
        }

        hbm = create_premultiplied_dib(cw, ch, NULL, &bits, &hdc);
        back_hbm = create_premultiplied_dib(cw, ch, NULL, &back_bits, &back_hdc);

        wctx->front_hbm = hbm;
        wctx->front_hdc = hdc;
        wctx->front_bits = bits;
        wctx->back_hbm = back_hbm;
        wctx->back_hdc = back_hdc;
        wctx->back_bits = back_bits;

        if (!wctx->chunk_buf || (!wctx->direct_back && !wctx->work_canvas) ||
            !hbm || !bits || !back_hbm || !back_bits ||
            !zp_webp_decode_to_target(wctx, 0u, (uint32_t *)bits, false)) {
            zp_webp_free_ctx_resources(wctx, hdc, hbm, true);
            if (hdc) DeleteDC(hdc);
            if (hbm) DeleteObject(hbm);
            free(wctx);
            return false;
        }

        int first_dur = (int)entries[0].dur_ms;
        if (first_dur < ZP_WEBP_MIN_FRAME_MS) first_dur = ZP_WEBP_MIN_FRAME_MS;
        wctx->cur_frame_idx = 0;
        wctx->cur_end_ms = first_dur;
        wctx->base_ms = zp_anim_now_ms();
        wctx->started = 1;
        wctx->hibernated = 0;
        wctx->target_idx = 1u;
        wctx->back_frame_idx = 1;
        wctx->back_delay_ms = (int)entries[1].dur_ms;
        if (wctx->back_delay_ms < ZP_WEBP_MIN_FRAME_MS) wctx->back_delay_ms = ZP_WEBP_MIN_FRAME_MS;

        out_img->media_type = MEDIA_TYPE_ANIMATED_WEBP;
        out_img->is_video = false;
        out_img->is_opaque = (has_alpha == 0);
        out_img->frame_count = (int)frame_count;
        out_img->cur_frame_idx = 0;
        out_img->last_frame_tick = wctx->base_ms;

        out_img->width = cw;
        out_img->height = ch;
        out_img->hbm = hbm;
        out_img->hdc_mem = hdc;
        out_img->bits = bits;

        /* Lightweight streaming parity: no duplicate first_frame_hbm or eager orig_bits */
        out_img->first_frame_hbm = NULL;
        out_img->first_frame_hdc = NULL;
        out_img->first_frame_bits = NULL;
        out_img->orig_bits = NULL;
        out_img->orig_width = cw;
        out_img->orig_height = ch;

        strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
        const char *last_slash = strrchr(filepath, '\\');
        const char *slash2 = strrchr(filepath, '/');
        if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
        const char *name_start = last_slash ? (last_slash + 1) : filepath;
        strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
        image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));

        MemoryBarrier();
        out_img->webp_ctx = wctx;
        out_img->is_animated = true;
        webp_ctx_start_worker(wctx);
        return true;
    }

    if (entries) {
        free(entries);
        entries = NULL;
    }

    uint8_t *file_data = (uint8_t*)malloc((size_t)fsize + 64);
    if (!file_data) {
        fclose(f);
        return false;
    }
    memset(file_data + fsize, 0, 64);

    fseek(f, 0, SEEK_SET);
    if (fread(file_data, 1, fsize, f) != (size_t)fsize) {
        free(file_data);
        fclose(f);
        return false;
    }
    fclose(f);

    /* 2. Single-frame fallback */
    int width = 0, height = 0;
    if (!WebPGetInfo(file_data, fsize, &width, &height) || width <= 0 || height <= 0) {
        free(file_data);
        return false;
    }

    uint8_t *bgra = WebPDecodeBGRA(file_data, fsize, &width, &height);
    free(file_data);
    if (!bgra) return false;

    void *bits = NULL;
    HDC mem_dc = NULL;
    HBITMAP hbm = create_premultiplied_dib(width, height, bgra, &bits, &mem_dc);
    WebPFree(bgra);
    if (!hbm || !bits) return false;

    out_img->hbm = hbm;
    out_img->hdc_mem = mem_dc;
    out_img->bits = bits;
    out_img->width = width;
    out_img->height = height;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, width, height);
    out_img->frame_count = 1;
    strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);

    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
    image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));

    return true;
}

#if defined(_WIN32) && !defined(__APPLE__)
static bool fill_premul_bgra_dib_from_rgba(const unsigned char *rgba, int w, int h,
                                           HBITMAP *out_hbm, HDC *out_hdc, void **out_bits) {
    if (!rgba || w <= 0 || h <= 0) return false;
    void *bits = NULL;
    HDC mem_dc = NULL;
    HBITMAP hbm = create_premultiplied_dib(w, h, NULL, &bits, &mem_dc);
    if (!hbm || !bits) {
        if (mem_dc) DeleteDC(mem_dc);
        if (hbm) DeleteObject(hbm);
        return false;
    }
    uint8_t *dst = (uint8_t *)bits;
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i) {
        uint8_t r = rgba[i * 4 + 0];
        uint8_t g = rgba[i * 4 + 1];
        uint8_t b = rgba[i * 4 + 2];
        uint8_t a = rgba[i * 4 + 3];
        if (a == 255) {
            dst[i * 4 + 0] = b;
            dst[i * 4 + 1] = g;
            dst[i * 4 + 2] = r;
        } else if (a == 0) {
            dst[i * 4 + 0] = 0;
            dst[i * 4 + 1] = 0;
            dst[i * 4 + 2] = 0;
        } else {
            dst[i * 4 + 0] = (uint8_t)(((int)b * a + 127) / 255);
            dst[i * 4 + 1] = (uint8_t)(((int)g * a + 127) / 255);
            dst[i * 4 + 2] = (uint8_t)(((int)r * a + 127) / 255);
        }
        dst[i * 4 + 3] = a;
    }
    *out_hbm = hbm;
    *out_hdc = mem_dc;
    *out_bits = bits;
    return true;
}

static bool load_stb_rgba_to_canvas(const unsigned char *rgba, int w, int h, CanvasImage *out_img) {
    if (!rgba || w <= 0 || h <= 0 || !out_img) return false;
    HBITMAP hbm = NULL;
    HDC mem_dc = NULL;
    void *bits = NULL;
    if (!fill_premul_bgra_dib_from_rgba(rgba, w, h, &hbm, &mem_dc, &bits)) return false;

    out_img->hbm = hbm;
    out_img->hdc_mem = mem_dc;
    out_img->bits = bits;
    out_img->width = w;
    out_img->height = h;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, w, h);
    out_img->frame_count = 1;
    return true;
}

static bool load_stb_from_memory_internal(const void *data, size_t size, CanvasImage *out_img) {
    if (!data || size == 0 || !out_img) return false;
    int w = 0, h = 0, comp = 0;
    unsigned char *rgba = stbi_load_from_memory((const stbi_uc *)data, (int)size, &w, &h, &comp, 4);
    if (!rgba) return false;
    bool ok = load_stb_rgba_to_canvas(rgba, w, h, out_img);
    stbi_image_free(rgba);
    if (!ok) return false;

    strncpy(out_img->filename, "embedded_resource", sizeof(out_img->filename) - 1);
    strncpy(out_img->display_name, "embedded_resource", sizeof(out_img->display_name) - 1);
    if (out_img->bits && w > 0 && h > 0 && !out_img->orig_bits) {
        out_img->orig_bits = malloc((size_t)w * (size_t)h * 4);
        if (out_img->orig_bits) {
            memcpy(out_img->orig_bits, out_img->bits, (size_t)w * (size_t)h * 4);
            out_img->orig_width = w;
            out_img->orig_height = h;
        }
    }
    return true;
}

static bool load_stb_from_file_internal(const char *filepath, CanvasImage *out_img) {
    if (!filepath || !out_img) return false;
    char ext[16] = {0};
    image_get_extension(filepath, ext, sizeof(ext));
    if (_stricmp(ext, "gif") == 0) {
        FILE *f = fopen(filepath, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long fsz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (fsz > 0 && fsz < 64L * 1024L * 1024L) {
                uint8_t *raw = (uint8_t *)malloc((size_t)fsz);
                if (raw) {
                    size_t nread = fread(raw, 1, (size_t)fsz, f);
                    fclose(f);
                    int *delays = NULL;
                    int w = 0, h = 0, frames = 0, comp = 0;
                    unsigned char *gif_rgba = stbi_load_gif_from_memory(raw, (int)nread, &delays, &w, &h, &frames, &comp, 4);
                    free(raw);
                    if (gif_rgba && w > 0 && h > 0 && frames > 1) {
                        out_img->media_type = MEDIA_TYPE_ANIMATED_GIF;
                        out_img->is_animated = true;
                        out_img->is_video = false;
                        out_img->frame_count = frames;
                        out_img->cur_frame_idx = 0;
                        out_img->last_frame_tick = GetTickCount();
                        out_img->frames = (ImageAnimationFrame *)calloc((size_t)frames, sizeof(ImageAnimationFrame));
                        if (out_img->frames) {
                            size_t frame_stride = (size_t)w * (size_t)h * 4;
                            for (int i = 0; i < frames; ++i) {
                                HBITMAP fhbm = NULL;
                                HDC fhdc = NULL;
                                void *fbits = NULL;
                                if (fill_premul_bgra_dib_from_rgba(gif_rgba + (size_t)i * frame_stride, w, h, &fhbm, &fhdc, &fbits)) {
                                    out_img->frames[i].hbm = fhbm;
                                    out_img->frames[i].hdc_mem = fhdc;
                                    out_img->frames[i].bits = fbits;
                                }
                                int d_ms = (delays && delays[i] > 0) ? delays[i] : 100;
                                out_img->frames[i].duration_ms = d_ms;
                            }
                        }
                        stbi_image_free(gif_rgba);
                        if (delays) free(delays);
                        if (out_img->frames && out_img->frames[0].hbm && out_img->frames[0].bits) {
                            out_img->width = w;
                            out_img->height = h;
                            out_img->hbm = out_img->frames[0].hbm;
                            out_img->hdc_mem = out_img->frames[0].hdc_mem;
                            out_img->bits = out_img->frames[0].bits;
                            out_img->first_frame_hbm = create_premultiplied_dib(w, h, NULL, &out_img->first_frame_bits, &out_img->first_frame_hdc);
                            if (out_img->first_frame_bits && out_img->frames[0].bits) {
                                memcpy(out_img->first_frame_bits, out_img->frames[0].bits, (size_t)w * (size_t)h * 4);
                            }
                            strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
                            const char *last_slash = strrchr(filepath, '\\');
                            const char *slash2 = strrchr(filepath, '/');
                            if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
                            const char *name_start = last_slash ? (last_slash + 1) : filepath;
                            strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
                            image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));
                            return true;
                        }
                        if (out_img->frames) { free(out_img->frames); out_img->frames = NULL; }
                    } else {
                        if (gif_rgba) stbi_image_free(gif_rgba);
                        if (delays) free(delays);
                    }
                } else {
                    fclose(f);
                }
            } else {
                fclose(f);
            }
        }
    }

    int w = 0, h = 0, comp = 0;
    unsigned char *rgba = stbi_load(filepath, &w, &h, &comp, 4);
    if (!rgba) return false;
    bool ok = load_stb_rgba_to_canvas(rgba, w, h, out_img);
    stbi_image_free(rgba);
    if (!ok) return false;

    strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
    image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));
    return true;
}
#endif

static bool load_wic_internal(const char *filepath, CanvasImage *out_img) {
#if defined(_WIN32) && !defined(__APPLE__)
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr) || !factory) {
        return load_stb_from_file_internal(filepath, out_img);
    }

    WCHAR wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, filepath, -1, wpath, MAX_PATH);

    IWICBitmapDecoder *decoder = NULL;
    hr = factory->lpVtbl->CreateDecoderFromFilename(factory, wpath, NULL, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        factory->lpVtbl->Release(factory);
        return false;
    }

    UINT frameCount = 0;
    decoder->lpVtbl->GetFrameCount(decoder, &frameCount);
    if (frameCount == 0) {
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    /* Check if multi-frame animated GIF */
    char ext[16] = {0};
    image_get_extension(filepath, ext, sizeof(ext));
    bool is_gif = (_stricmp(ext, "gif") == 0);

    if (is_gif && frameCount > 1) {
        out_img->media_type = MEDIA_TYPE_ANIMATED_GIF;
        out_img->is_animated = true;
        out_img->is_video = false;
        out_img->frame_count = (int)frameCount;
        out_img->cur_frame_idx = 0;
        out_img->last_frame_tick = GetTickCount();
        out_img->frames = (ImageAnimationFrame*)calloc(frameCount, sizeof(ImageAnimationFrame));

        UINT first_w = 0, first_h = 0;
        for (UINT i = 0; i < frameCount; ++i) {
            IWICBitmapFrameDecode *pFrame = NULL;
            if (SUCCEEDED(decoder->lpVtbl->GetFrame(decoder, i, &pFrame)) && pFrame) {
                UINT fw = 0, fh = 0;
                pFrame->lpVtbl->GetSize(pFrame, &fw, &fh);
                if (i == 0) { first_w = fw; first_h = fh; }

                IWICFormatConverter *converter = NULL;
                factory->lpVtbl->CreateFormatConverter(factory, &converter);
                if (converter) {
                    converter->lpVtbl->Initialize(converter, (IWICBitmapSource*)pFrame,
                                                  &GUID_WICPixelFormat32bppPBGRA,
                                                  WICBitmapDitherTypeNone, NULL, 0.0,
                                                  WICBitmapPaletteTypeCustom);
                    void *bits = NULL;
                    HDC hdc = NULL;
                    HBITMAP hbm = create_premultiplied_dib((int)fw, (int)fh, NULL, &bits, &hdc);
                    if (hbm && bits) {
                        converter->lpVtbl->CopyPixels(converter, NULL, fw * 4, fw * fh * 4, (BYTE*)bits);
                        out_img->frames[i].hbm = hbm;
                        out_img->frames[i].hdc_mem = hdc;
                        out_img->frames[i].bits = bits;
                        out_img->frames[i].duration_ms = 100; /* standard default GIF delay */
                    }
                    converter->lpVtbl->Release(converter);
                }
                pFrame->lpVtbl->Release(pFrame);
            }
        }

        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);

        out_img->width = (int)first_w;
        out_img->height = (int)first_h;
        out_img->hbm = out_img->frames[0].hbm;
        out_img->hdc_mem = out_img->frames[0].hdc_mem;
        out_img->bits = out_img->frames[0].bits;

        out_img->first_frame_hbm = create_premultiplied_dib((int)first_w, (int)first_h, NULL, &out_img->first_frame_bits, &out_img->first_frame_hdc);
        if (out_img->first_frame_bits && out_img->frames[0].bits) {
            memcpy(out_img->first_frame_bits, out_img->frames[0].bits, (size_t)first_w * first_h * 4);
        }

        strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
        const char *last_slash = strrchr(filepath, '\\');
        const char *slash2 = strrchr(filepath, '/');
        if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
        const char *name_start = last_slash ? (last_slash + 1) : filepath;
        strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
        image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));
        return true;
    }

    /* Single frame decoding */
    IWICBitmapFrameDecode *frame = NULL;
    hr = decoder->lpVtbl->GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) {
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    UINT width = 0, height = 0;
    frame->lpVtbl->GetSize(frame, &width, &height);
    if (width == 0 || height == 0) {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICFormatConverter *converter = NULL;
    hr = factory->lpVtbl->CreateFormatConverter(factory, &converter);
    if (FAILED(hr) || !converter) {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    hr = converter->lpVtbl->Initialize(converter, (IWICBitmapSource*)frame,
                                       &GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, NULL, 0.0,
                                       WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        converter->lpVtbl->Release(converter);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    void *bits = NULL;
    HDC mem_dc = NULL;
    HBITMAP hbm = create_premultiplied_dib((int)width, (int)height, NULL, &bits, &mem_dc);
    if (!hbm || !bits) {
        converter->lpVtbl->Release(converter);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        factory->lpVtbl->Release(factory);
        return false;
    }

    UINT stride = width * 4;
    UINT buffer_size = width * height * 4;
    hr = converter->lpVtbl->CopyPixels(converter, NULL, stride, buffer_size, (BYTE*)bits);

    converter->lpVtbl->Release(converter);
    frame->lpVtbl->Release(frame);
    decoder->lpVtbl->Release(decoder);
    factory->lpVtbl->Release(factory);

    if (FAILED(hr)) {
        DeleteDC(mem_dc);
        DeleteObject(hbm);
        return false;
    }

    out_img->hbm = hbm;
    out_img->hdc_mem = mem_dc;
    out_img->bits = bits;
    out_img->width = (int)width;
    out_img->height = (int)height;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, width, height);
    out_img->frame_count = 1;
    strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);

    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
    image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));

    return true;
#elif defined(__APPLE__) || defined(__linux__)
    int w = 0, h = 0;
    uint32_t *raw_bgra = NULL;
    if (!zp_macos_decode_image_file(filepath, &w, &h, &raw_bgra) || !raw_bgra) return false;
    void *bits = NULL;
    HDC mem_dc = NULL;
    HBITMAP hbm = create_premultiplied_dib(w, h, (const uint8_t*)raw_bgra, &bits, &mem_dc);
    free(raw_bgra);
    if (!hbm || !bits) return false;
    out_img->hbm = hbm;
    out_img->hdc_mem = mem_dc;
    out_img->bits = bits;
    out_img->width = w;
    out_img->height = h;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, w, h);
    out_img->frame_count = 1;
    strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
    image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));
    return true;
#else
    (void)filepath; (void)out_img;
    return false;
#endif
}

#if defined(_WIN32) && !defined(__APPLE__)
static void copy_rows_to_dib(const BYTE *row0, LONG pitch, uint32_t *dst, int w, int h) {
    if (!row0 || !dst || w <= 0 || h <= 0) return;
    for (int y = 0; y < h; ++y) {
        const uint32_t *src = (const uint32_t*)(row0 + (ptrdiff_t)y * pitch);
        uint32_t *dst_row = dst + (size_t)y * w;
        for (int x = 0; x < w; ++x) {
            dst_row[x] = src[x] | 0xFF000000;
        }
    }
}

static void extract_sample_to_dib(IMFSample *sample, void *dst_bits, int w, int h, int default_stride, const char *log_tag) {
    if (!sample || !dst_bits || w <= 0 || h <= 0) return;

    IMFMediaBuffer *buf = NULL;
    HRESULT hr = sample->lpVtbl->ConvertToContiguousBuffer(sample, &buf);
    if (FAILED(hr) || !buf) return;

    uint32_t *dst = (uint32_t*)dst_bits;

    /* 1. Primary: Query IMF2DBuffer to get the exact hardware row pitch */
    IMF2DBuffer *p2D = NULL;
    hr = buf->lpVtbl->QueryInterface(buf, &IID_IMF2DBuffer, (void**)&p2D);
    if (SUCCEEDED(hr) && p2D) {
        BYTE *p0 = NULL;
        LONG pitch = 0;
        if (SUCCEEDED(p2D->lpVtbl->Lock2D(p2D, &p0, &pitch))) {
            if (log_tag) {
                printf("[VIDEO_LOG %s] Lock2D: pitch=%ld, w=%d, h=%d\n", log_tag, pitch, w, h);
            }
            copy_rows_to_dib(p0, pitch, dst, w, h);
            p2D->lpVtbl->Unlock2D(p2D);
        }
        p2D->lpVtbl->Release(p2D);
    } else {
        /* 2. Fallback: 1D IMFMediaBuffer Lock */
        BYTE *pData = NULL;
        DWORD cbLen = 0;
        if (SUCCEEDED(buf->lpVtbl->Lock(buf, &pData, NULL, &cbLen))) {
            int s = abs(default_stride);
            if (s < w * 4) s = w * 4;
            if (log_tag) {
                printf("[VIDEO_LOG %s] 1D Lock fallback: cbLen=%lu, stride=%d, default_stride=%d\n",
                       log_tag, (unsigned long)cbLen, s, default_stride);
            }
            if ((size_t)s * h <= cbLen) {
                if (default_stride < 0) {
                    /* Bottom-up 1D buffer: first visual scanline is at bottom in memory */
                    copy_rows_to_dib(pData + (size_t)(h - 1) * s, -s, dst, w, h);
                } else {
                    /* Top-down 1D buffer */
                    copy_rows_to_dib(pData, s, dst, w, h);
                }
            }
            buf->lpVtbl->Unlock(buf);
        }
    }
    buf->lpVtbl->Release(buf);
}
#endif

static bool load_video_internal(const char *filepath, CanvasImage *out_img) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (!zp_mf_ensure()) return false;
    WCHAR wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, filepath, -1, wpath, MAX_PATH);

    IMFAttributes *attr = NULL;
    g_zp_mf.pMFCreateAttributes(&attr, 1);
    if (attr) {
        attr->lpVtbl->SetUINT32(attr, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    }

    IMFSourceReader *reader = NULL;
    HRESULT hr = g_zp_mf.pMFCreateSourceReaderFromURL(wpath, attr, &reader);
    if (attr) attr->lpVtbl->Release(attr);
    if (FAILED(hr) || !reader) return false;

    /* Request RGB32 (32bpp BGRA uncompressed) */
    IMFMediaType *pType = NULL;
    if (FAILED(g_zp_mf.pMFCreateMediaType(&pType)) || !pType) {
        reader->lpVtbl->Release(reader);
        return false;
    }
    pType->lpVtbl->SetGUID(pType, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    pType->lpVtbl->SetGUID(pType, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
    hr = reader->lpVtbl->SetCurrentMediaType(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, pType);
    pType->lpVtbl->Release(pType);
    if (FAILED(hr)) {
        reader->lpVtbl->Release(reader);
        return false;
    }

    /* Disable all audio streams (NO AUDIO IS PLAYED OR USED) */
    reader->lpVtbl->SetStreamSelection(reader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader->lpVtbl->SetStreamSelection(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

    /* Read first frame to initialize pipeline and trigger format negotiation */
    DWORD streamIdx = 0, flags = 0;
    LONGLONG timestamp = 0;
    IMFSample *sample = NULL;
    hr = reader->lpVtbl->ReadSample(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &streamIdx, &flags, &timestamp, &sample);
    if (FAILED(hr) || !sample) {
        reader->lpVtbl->Release(reader);
        return false;
    }

    /* Query media type AFTER first sample to get negotiated surface & aperture dimensions */
    IMFMediaType *curType = NULL;
    reader->lpVtbl->GetCurrentMediaType(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, &curType);

    UINT32 disp_w = 0, disp_h = 0;
    UINT32 surf_w = 0, surf_h = 0;
    int fps = 30;
    int stride = 0;

    if (curType) {
        /* 1. Aperture (visible display dimensions) */
        MFVideoArea area;
        if (SUCCEEDED(curType->lpVtbl->GetBlob(curType, &MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&area, sizeof(area), NULL)) && area.Area.cx > 0 && area.Area.cy > 0) {
            disp_w = area.Area.cx;
            disp_h = area.Area.cy;
        } else if (SUCCEEDED(curType->lpVtbl->GetBlob(curType, &MF_MT_GEOMETRIC_APERTURE, (UINT8*)&area, sizeof(area), NULL)) && area.Area.cx > 0 && area.Area.cy > 0) {
            disp_w = area.Area.cx;
            disp_h = area.Area.cy;
        }

        /* 2. Surface frame size */
        UINT64 size_val = 0;
        if (SUCCEEDED(curType->lpVtbl->GetUINT64(curType, &MF_MT_FRAME_SIZE, &size_val))) {
            surf_w = (UINT32)(size_val >> 32);
            surf_h = (UINT32)(size_val & 0xFFFFFFFF);
        }
        if (disp_w == 0 || disp_h == 0) {
            disp_w = surf_w;
            disp_h = surf_h;
        }

        /* 3. Frame rate: Query native stream first for exact fps (e.g. 60 FPS, 59.94 FPS, 30 FPS) */
        IMFMediaType *nativeType = NULL;
        if (SUCCEEDED(reader->lpVtbl->GetNativeMediaType(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &nativeType)) && nativeType) {
            UINT64 r_val = 0;
            if (SUCCEEDED(nativeType->lpVtbl->GetUINT64(nativeType, &MF_MT_FRAME_RATE, &r_val))) {
                UINT32 num = (UINT32)(r_val >> 32);
                UINT32 den = (UINT32)(r_val & 0xFFFFFFFF);
                if (den > 0) fps = (int)((num + (den / 2)) / den);
            }
            nativeType->lpVtbl->Release(nativeType);
        } else {
            UINT64 rate_val = 0;
            if (SUCCEEDED(curType->lpVtbl->GetUINT64(curType, &MF_MT_FRAME_RATE, &rate_val))) {
                UINT32 num = (UINT32)(rate_val >> 32);
                UINT32 den = (UINT32)(rate_val & 0xFFFFFFFF);
                if (den > 0) fps = (int)((num + (den / 2)) / den);
            }
        }

        /* 4. Default stride */
        UINT32 u_stride = 0;
        if (SUCCEEDED(curType->lpVtbl->GetUINT32(curType, &MF_MT_DEFAULT_STRIDE, &u_stride)) && u_stride > 0) {
            stride = (int)u_stride;
        } else {
            LONG calc_stride = 0;
            if (g_zp_mf.pMFGetStrideForBitmapInfoHeader &&
                SUCCEEDED(g_zp_mf.pMFGetStrideForBitmapInfoHeader(MFVideoFormat_RGB32.Data1, surf_w > 0 ? surf_w : disp_w, &calc_stride))) {
                stride = abs(calc_stride);
            } else {
                stride = (surf_w > 0 ? surf_w : disp_w) * 4;
            }
        }
        curType->lpVtbl->Release(curType);
    }

    if (disp_w == 0 || disp_h == 0) {
        sample->lpVtbl->Release(sample);
        reader->lpVtbl->Release(reader);
        return false;
    }
    if (fps <= 0) fps = 30;
    if (fps > 60) fps = 60;

    /* Fallback hardware buffer alignment verification against sample length */
    IMFMediaBuffer *test_buf = NULL;
    if (SUCCEEDED(sample->lpVtbl->ConvertToContiguousBuffer(sample, &test_buf)) && test_buf) {
        BYTE *pD = NULL;
        DWORD cLen = 0;
        if (SUCCEEDED(test_buf->lpVtbl->Lock(test_buf, &pD, NULL, &cLen))) {
            if (surf_h > 0 && cLen >= (DWORD)stride * surf_h) {
                /* Verified exact stride */
            } else {
                for (int a = 64; a >= 16; a /= 2) {
                    int aw = (disp_w + a - 1) & ~(a - 1);
                    int ah = (disp_h + a - 1) & ~(a - 1);
                    if (cLen == (DWORD)aw * 4 * ah || cLen == (DWORD)aw * 4 * disp_h) {
                        stride = aw * 4;
                        break;
                    }
                }
            }
            test_buf->lpVtbl->Unlock(test_buf);
        }
        test_buf->lpVtbl->Release(test_buf);
    }

    void *bits = NULL;
    HDC mem_dc = NULL;
    HBITMAP hbm = create_premultiplied_dib((int)disp_w, (int)disp_h, NULL, &bits, &mem_dc);
    if (!hbm || !bits) {
        sample->lpVtbl->Release(sample);
        reader->lpVtbl->Release(reader);
        return false;
    }

    extract_sample_to_dib(sample, bits, (int)disp_w, (int)disp_h, stride, "INIT");
    sample->lpVtbl->Release(sample);

    /* Allocate VideoPlaybackCtx */
    VideoPlaybackCtx *vctx = (VideoPlaybackCtx*)calloc(1, sizeof(VideoPlaybackCtx));
    vctx->reader = reader;
    vctx->disp_width = (int)disp_w;
    vctx->disp_height = (int)disp_h;
    vctx->surface_width = (int)surf_w;
    vctx->surface_height = (int)surf_h;
    vctx->stride = stride;
    vctx->fps = fps;
    vctx->frame_interval_ms = 1000 / fps;
    vctx->last_tick = GetTickCount();

    out_img->video_ctx = vctx;
    out_img->media_type = MEDIA_TYPE_VIDEO;
    out_img->is_animated = true;
    out_img->is_video = true;
    out_img->is_opaque = true;
    out_img->frame_count = 1;
    out_img->width = (int)disp_w;
    out_img->height = (int)disp_h;
    out_img->hbm = hbm;
    out_img->hdc_mem = mem_dc;
    out_img->bits = bits;
    out_img->last_frame_tick = GetTickCount();

    /* Save still frame copy of frame 0 */
    out_img->first_frame_hbm = create_premultiplied_dib((int)disp_w, (int)disp_h, NULL, &out_img->first_frame_bits, &out_img->first_frame_hdc);
    if (out_img->first_frame_bits && bits) {
        memcpy(out_img->first_frame_bits, bits, (size_t)disp_w * disp_h * 4);
    }

    strncpy(out_img->filepath, filepath, sizeof(out_img->filepath) - 1);
    const char *last_slash = strrchr(filepath, '\\');
    const char *slash2 = strrchr(filepath, '/');
    if (slash2 && (!last_slash || slash2 > last_slash)) last_slash = slash2;
    const char *name_start = last_slash ? (last_slash + 1) : filepath;
    strncpy(out_img->filename, name_start, sizeof(out_img->filename) - 1);
    image_get_basename_no_ext(filepath, out_img->display_name, sizeof(out_img->display_name));

    return true;
#else
    (void)filepath; (void)out_img;
    return false;
#endif
}

bool image_load_from_file(const char *filepath, CanvasImage *out_img) {
    if (!filepath || !out_img) return false;
    memset(out_img, 0, sizeof(CanvasImage));

    bool ok = false;
    /* 1. Check if video file */
    if (image_is_video_ext(filepath)) {
        if (load_video_internal(filepath, out_img)) {
            ok = true;
        }
    }

    if (!ok) {
        /* 2. Peek first 16 bytes for WebP magic */
        uint8_t header[16] = {0};
        FILE *f = fopen(filepath, "rb");
        if (f) {
            fread(header, 1, sizeof(header), f);
            fclose(f);
        }

        if (is_webp_file(filepath, header, sizeof(header))) {
            if (load_webp_internal(filepath, out_img)) {
                ok = true;
            }
        }

        /* 3. Fallback to WIC (PNG, JPG, BMP, TIFF, GIF, etc.) */
        if (!ok && load_wic_internal(filepath, out_img)) {
            ok = true;
        }

        /* 4. If WIC didn't succeed and haven't tried WebP yet */
        if (!ok && !is_webp_file(filepath, header, sizeof(header))) {
            if (load_webp_internal(filepath, out_img)) {
                ok = true;
            }
        }

        /* 5. Final fallback: try Media Foundation in case video has unusual extension */
        if (!ok && load_video_internal(filepath, out_img)) {
            ok = true;
        }
    }

    if (!ok) {
        log_app_error("IMAGE_LOAD", "Failed to load image from file: '%s'", filepath);
        return false;
    }

    if (ok) {
        if (out_img->bits && out_img->width > 0 && out_img->height > 0 &&
            !out_img->orig_bits && !out_img->webp_ctx) {
            out_img->orig_bits = malloc(((size_t)out_img->width * out_img->height * 4) + 64);
            if (out_img->orig_bits) {
                memcpy(out_img->orig_bits, out_img->bits, (size_t)out_img->width * out_img->height * 4);
                memset((uint8_t*)out_img->orig_bits + ((size_t)out_img->width * out_img->height * 4), 0, 64);
                out_img->orig_width = out_img->width;
                out_img->orig_height = out_img->height;
            }
        }
        return true;
    }

    return false;
}

bool image_load_from_memory(const void *data, size_t size, CanvasImage *out_img) {
    if (!data || size == 0 || !out_img) return false;
    memset(out_img, 0, sizeof(CanvasImage));
#if defined(_WIN32) && !defined(__APPLE__)
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr) || !factory) {
        return load_stb_from_memory_internal(data, size, out_img);
    }

    IWICStream *stream = NULL;
    hr = factory->lpVtbl->CreateStream(factory, &stream);
    if (FAILED(hr) || !stream) {
        factory->lpVtbl->Release(factory);
        return false;
    }

    hr = stream->lpVtbl->InitializeFromMemory(stream, (BYTE*)data, (DWORD)size);
    if (FAILED(hr)) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICBitmapDecoder *decoder = NULL;
    hr = factory->lpVtbl->CreateDecoderFromStream(factory, (IStream*)stream, NULL,
                                                  WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICBitmapFrameDecode *frame = NULL;
    hr = decoder->lpVtbl->GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) {
        decoder->lpVtbl->Release(decoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    UINT width = 0, height = 0;
    frame->lpVtbl->GetSize(frame, &width, &height);
    if (width == 0 || height == 0) {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICFormatConverter *converter = NULL;
    hr = factory->lpVtbl->CreateFormatConverter(factory, &converter);
    if (FAILED(hr) || !converter) {
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    converter->lpVtbl->Initialize(converter, (IWICBitmapSource*)frame,
                                  &GUID_WICPixelFormat32bppPBGRA,
                                  WICBitmapDitherTypeNone, NULL, 0.0,
                                  WICBitmapPaletteTypeCustom);

    void *bits = NULL;
    HDC hdc_mem = NULL;
    HBITMAP hbm = create_premultiplied_dib((int)width, (int)height, NULL, &bits, &hdc_mem);
    if (!hbm || !bits) {
        converter->lpVtbl->Release(converter);
        frame->lpVtbl->Release(frame);
        decoder->lpVtbl->Release(decoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    converter->lpVtbl->CopyPixels(converter, NULL, width * 4, width * height * 4, (BYTE*)bits);

    converter->lpVtbl->Release(converter);
    frame->lpVtbl->Release(frame);
    decoder->lpVtbl->Release(decoder);
    stream->lpVtbl->Release(stream);
    factory->lpVtbl->Release(factory);

    out_img->width = (int)width;
    out_img->height = (int)height;
    out_img->hbm = hbm;
    out_img->hdc_mem = hdc_mem;
    out_img->bits = bits;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, (int)width, (int)height);
    out_img->frame_count = 1;
    strncpy(out_img->filename, "embedded_resource", sizeof(out_img->filename) - 1);
    strncpy(out_img->display_name, "embedded_resource", sizeof(out_img->display_name) - 1);

    if (bits && width > 0 && height > 0 && !out_img->orig_bits) {
        out_img->orig_bits = malloc((size_t)width * height * 4);
        if (out_img->orig_bits) {
            memcpy(out_img->orig_bits, bits, (size_t)width * height * 4);
            out_img->orig_width = (int)width;
            out_img->orig_height = (int)height;
        }
    }

    return true;
#elif defined(__APPLE__) || defined(__linux__)
    int w = 0, h = 0;
    uint32_t *raw_bgra = NULL;
    if (!zp_macos_decode_image_memory(data, size, &w, &h, &raw_bgra) || !raw_bgra) return false;

    void *bits = NULL;
    HDC hdc_mem = NULL;
    HBITMAP hbm = create_premultiplied_dib(w, h, (const uint8_t*)raw_bgra, &bits, &hdc_mem);
    free(raw_bgra);
    if (!hbm || !bits) return false;

    out_img->width = w;
    out_img->height = h;
    out_img->hbm = hbm;
    out_img->hdc_mem = hdc_mem;
    out_img->bits = bits;
    out_img->media_type = MEDIA_TYPE_STATIC;
    out_img->is_animated = false;
    out_img->is_video = false;
    out_img->is_opaque = check_pbgra_all_opaque((const uint32_t *)bits, w, h);
    out_img->frame_count = 1;
    strncpy(out_img->filename, "embedded_resource", sizeof(out_img->filename) - 1);
    strncpy(out_img->display_name, "embedded_resource", sizeof(out_img->display_name) - 1);

    if (bits && w > 0 && h > 0 && !out_img->orig_bits) {
        out_img->orig_bits = malloc(((size_t)w * h * 4) + 64);
        if (out_img->orig_bits) {
            memcpy(out_img->orig_bits, bits, (size_t)w * h * 4);
            memset((uint8_t*)out_img->orig_bits + ((size_t)w * h * 4), 0, 64);
            out_img->orig_width = w;
            out_img->orig_height = h;
        }
    }
    return true;
#endif
}

bool image_load_from_resource(int res_id, CanvasImage *out_img) {
    if (!out_img) return false;
    HRSRC hRes = FindResourceA(NULL, MAKEINTRESOURCEA(res_id), (LPCSTR)RT_RCDATA);
    if (!hRes) return false;
    HGLOBAL hMem = LoadResource(NULL, hRes);
    if (!hMem) return false;
    DWORD sz = SizeofResource(NULL, hRes);
    const void *ptr = LockResource(hMem);
    if (!ptr || sz == 0) return false;
    return image_load_from_memory(ptr, (size_t)sz, out_img);
}

/* Thread-safe fixed-point 2x2 bilinear scaler using caller-owned X-weight scratch & packed RB/GA math */
static void scale_bgra_realtime_bilinear_ctx(
    const uint8_t *src, int src_w, int src_h,
    uint8_t *dst, int dst_w, int dst_h,
    void **cache_xw, int *cache_cap
) {
    if (!src || !dst || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    if (src_w == dst_w && src_h == dst_h) {
        memcpy(dst, src, (size_t)dst_w * (size_t)dst_h * 4);
        return;
    }

    static RealtimeXWeightInt *s_fallback_xw = NULL;
    static int s_fallback_cap = 0;
    RealtimeXWeightInt **pxw = cache_xw ? (RealtimeXWeightInt **)cache_xw : &s_fallback_xw;
    int *pcap = cache_cap ? cache_cap : &s_fallback_cap;

    if (dst_w > *pcap) {
        RealtimeXWeightInt *nw = (RealtimeXWeightInt*)realloc(*pxw, (size_t)dst_w * sizeof(RealtimeXWeightInt));
        if (!nw) return;
        *pxw = nw;
        *pcap = dst_w;
    }
    RealtimeXWeightInt *xw_arr = *pxw;

    int64_t step_x = ((int64_t)src_w << 16) / dst_w;
    int64_t pos_x  = (step_x >> 1) - (1 << 15);
    for (int x = 0; x < dst_w; ++x) {
        int64_t p = pos_x;
        int x0, x1;
        uint16_t fx;
        if (p <= 0) {
            x0 = 0;
            x1 = (src_w > 1) ? 1 : 0;
            fx = 0;
        } else {
            x0 = (int)(p >> 16);
            if (x0 >= src_w - 1) {
                x0 = src_w - 1;
                x1 = src_w - 1;
                fx = 0;
            } else {
                x1 = x0 + 1;
                fx = (uint16_t)((p >> 8) & 0xFF);
            }
        }
        xw_arr[x].x0 = x0;
        xw_arr[x].x1 = x1;
        xw_arr[x].fx = fx;
        xw_arr[x].inv_fx = (uint16_t)(256u - fx);
        pos_x += step_x;
    }

    int64_t step_y = ((int64_t)src_h << 16) / dst_h;
    int64_t pos_y  = (step_y >> 1) - (1 << 15);
    const uint32_t *src32 = (const uint32_t *)src;
    uint32_t *dst32 = (uint32_t *)dst;

    for (int y = 0; y < dst_h; ++y) {
        int64_t p = pos_y;
        int y0, y1;
        uint32_t fy;
        if (p <= 0) {
            y0 = 0;
            y1 = (src_h > 1) ? 1 : 0;
            fy = 0;
        } else {
            y0 = (int)(p >> 16);
            if (y0 >= src_h - 1) {
                y0 = src_h - 1;
                y1 = src_h - 1;
                fy = 0;
            } else {
                y1 = y0 + 1;
                fy = (uint32_t)((p >> 8) & 0xFF);
            }
        }
        uint32_t inv_fy = 256u - fy;
        const uint32_t *row0 = src32 + (size_t)y0 * (size_t)src_w;
        const uint32_t *row1 = src32 + (size_t)y1 * (size_t)src_w;
        uint32_t *drow = dst32 + (size_t)y * (size_t)dst_w;

        for (int x = 0; x < dst_w; ++x) {
            const RealtimeXWeightInt *xw = &xw_arr[x];
            uint32_t w00 = ((uint32_t)xw->inv_fx * inv_fy) >> 8;
            uint32_t w10 = ((uint32_t)xw->fx     * inv_fy) >> 8;
            uint32_t w01 = ((uint32_t)xw->inv_fx * fy)     >> 8;
            uint32_t w11 = 256u - (w00 + w10 + w01);

            uint32_t p00 = row0[xw->x0];
            uint32_t p10 = row0[xw->x1];
            uint32_t p01 = row1[xw->x0];
            uint32_t p11 = row1[xw->x1];

            uint32_t rb = (((p00 & 0x00FF00FFu) * w00 + (p10 & 0x00FF00FFu) * w10 +
                            (p01 & 0x00FF00FFu) * w01 + (p11 & 0x00FF00FFu) * w11 + 0x00800080u) >> 8) & 0x00FF00FFu;
            uint32_t ga = ((((p00 >> 8) & 0x00FF00FFu) * w00 + ((p10 >> 8) & 0x00FF00FFu) * w10 +
                            ((p01 >> 8) & 0x00FF00FFu) * w01 + ((p11 >> 8) & 0x00FF00FFu) * w11 + 0x00800080u) >> 8) & 0x00FF00FFu;
            drow[x] = rb | (ga << 8);
        }
        pos_y += step_y;
    }
}

static void scale_bgra_realtime_bilinear(const uint8_t *src, int src_w, int src_h, uint8_t *dst, int dst_w, int dst_h) {
    scale_bgra_realtime_bilinear_ctx(src, src_w, src_h, dst, dst_w, dst_h, NULL, NULL);
}

static bool image_wake_webp(CanvasImage *img) {
    if (!img || !img->webp_ctx) return false;
    WebPPlaybackCtx *wctx = img->webp_ctx;
    if (!wctx->hibernated && wctx->fp && wctx->back_hbm && wctx->back_bits) return true;

    if (!wctx->fp) {
        wctx->fp = zp_webp_open_ro(wctx->filepath);
        if (!wctx->fp) return false;
    }
    if (!wctx->chunk_buf && wctx->max_chunk_len > 0) {
        wctx->chunk_buf = (uint8_t *)malloc((size_t)wctx->max_chunk_len + 32u);
        if (!wctx->chunk_buf) {
            image_hibernate_webp(img, false);
            return false;
        }
    }

    wctx->direct_back = (!wctx->has_alpha && wctx->all_standalone &&
                         wctx->target_w == wctx->canvas_w && wctx->target_h == wctx->canvas_h) ? 1 : 0;
    if (!wctx->direct_back && !wctx->work_canvas && wctx->canvas_w > 0 && wctx->canvas_h > 0) {
        wctx->work_canvas = (uint32_t *)calloc((size_t)wctx->canvas_w * (size_t)wctx->canvas_h, 4u);
        if (!wctx->work_canvas) {
            image_hibernate_webp(img, false);
            return false;
        }
    }

    if (!wctx->back_hbm || !wctx->back_bits) {
        void *back_bits = NULL;
        HDC back_hdc = NULL;
        HBITMAP back_hbm = create_premultiplied_dib(
            wctx->target_w > 0 ? wctx->target_w : wctx->canvas_w,
            wctx->target_h > 0 ? wctx->target_h : wctx->canvas_h,
            NULL, &back_bits, &back_hdc);
        if (!back_hbm || !back_bits) {
            if (back_hdc) DeleteDC(back_hdc);
            if (back_hbm) DeleteObject(back_hbm);
            image_hibernate_webp(img, false);
            return false;
        }
        wctx->back_hbm = back_hbm;
        wctx->back_hdc = back_hdc;
        wctx->back_bits = back_bits;
    }

    uint32_t cur = (wctx->cur_frame_idx >= 0 && (uint32_t)wctx->cur_frame_idx < wctx->frame_count)
                   ? (uint32_t)wctx->cur_frame_idx : 0u;
    uint32_t next = (wctx->frame_count > 1u) ? ((cur + 1u) % wctx->frame_count) : 0u;
    int cur_dur = (wctx->entries && cur < wctx->frame_count) ? (int)wctx->entries[cur].dur_ms : ZP_WEBP_MIN_FRAME_MS;
    if (cur_dur < ZP_WEBP_MIN_FRAME_MS) cur_dur = ZP_WEBP_MIN_FRAME_MS;

    wctx->base_ms = zp_anim_now_ms();
    wctx->cur_end_ms = cur_dur;
    wctx->started = 1;
    wctx->hibernated = 0;
    wctx->has_prev_disp = 0;
    wctx->back_ready = 0;
    wctx->decode_failed = 0;
    wctx->target_idx = next;
    wctx->back_frame_idx = (int)next;
    wctx->back_delay_ms = (wctx->entries && next < wctx->frame_count) ? (int)wctx->entries[next].dur_ms : cur_dur;
    if (wctx->back_delay_ms < ZP_WEBP_MIN_FRAME_MS) wctx->back_delay_ms = ZP_WEBP_MIN_FRAME_MS;

    webp_ctx_start_worker(wctx);
    return true;
}

void image_hibernate_webp(CanvasImage *img, bool reset_to_frame0) {
    if (!img || !img->webp_ctx) return;
    WebPPlaybackCtx *wctx = img->webp_ctx;
    if (wctx->hibernated && (!reset_to_frame0 || wctx->cur_frame_idx == 0)) return;

    webp_ctx_stop_worker(wctx);

    if (reset_to_frame0 && wctx->cur_frame_idx != 0 && wctx->front_bits &&
        wctx->entries && wctx->frame_count > 0) {
        if (!wctx->fp) wctx->fp = zp_webp_open_ro(wctx->filepath);
        if (!wctx->chunk_buf && wctx->max_chunk_len > 0) {
            wctx->chunk_buf = (uint8_t *)malloc((size_t)wctx->max_chunk_len + 32u);
        }
        wctx->direct_back = (!wctx->has_alpha && wctx->all_standalone &&
                             wctx->target_w == wctx->canvas_w && wctx->target_h == wctx->canvas_h) ? 1 : 0;
        if (!wctx->direct_back && !wctx->work_canvas && wctx->canvas_w > 0 && wctx->canvas_h > 0) {
            wctx->work_canvas = (uint32_t *)calloc((size_t)wctx->canvas_w * (size_t)wctx->canvas_h, 4u);
        }
        if (wctx->fp && wctx->chunk_buf && (wctx->direct_back || wctx->work_canvas)) {
            wctx->has_prev_disp = 0;
            if (zp_webp_decode_to_target(wctx, 0u, (uint32_t *)wctx->front_bits, false)) {
                wctx->cur_frame_idx = 0;
                img->cur_frame_idx = 0;
            }
        }
    }

    wctx->hibernated = 1;
    wctx->back_ready = 0;
    wctx->started = 0;
    wctx->has_prev_disp = 0;
    zp_webp_free_ctx_resources(wctx, img->hdc_mem, img->hbm, false);
}

bool image_advance_animation(CanvasImage *img) {
    if (!img || !img->is_animated) return false;
    DWORD now = zp_anim_now_ms();

    /* 1. Animated WebP streaming playback: instant O(1) backbuffer DIB swap with zero UI-thread decode */
    if (img->webp_ctx && img->webp_ctx->entries && img->webp_ctx->frame_count > 1) {
        WebPPlaybackCtx *wctx = img->webp_ctx;
        if (wctx->hibernated) {
            if (!image_wake_webp(img)) return false;
        }

        if (!wctx->started || (int32_t)(now - wctx->base_ms) < 0) {
            int cur_dur = (wctx->cur_frame_idx >= 0 && (uint32_t)wctx->cur_frame_idx < wctx->frame_count)
                          ? (int)wctx->entries[wctx->cur_frame_idx].dur_ms : ZP_WEBP_MIN_FRAME_MS;
            if (cur_dur < ZP_WEBP_MIN_FRAME_MS) cur_dur = ZP_WEBP_MIN_FRAME_MS;
            wctx->base_ms = now;
            wctx->cur_end_ms = cur_dur;
            wctx->started = 1;
        }

        int32_t elapsed = (int32_t)(now - wctx->base_ms);
        if (elapsed < wctx->cur_end_ms) {
            return false;
        }

        bool swapped = false;
        webp_ctx_lock(wctx);
        if (wctx->back_ready && !wctx->stop_flag) {
            HBITMAP tmp_hbm  = wctx->front_hbm;
            HDC     tmp_hdc  = wctx->front_hdc;
            void   *tmp_bits = wctx->front_bits;

            wctx->front_hbm  = wctx->back_hbm;
            wctx->front_hdc  = wctx->back_hdc;
            wctx->front_bits = wctx->back_bits;

            wctx->back_hbm   = tmp_hbm;
            wctx->back_hdc   = tmp_hdc;
            wctx->back_bits  = tmp_bits;

            img->hbm     = wctx->front_hbm;
            img->hdc_mem = wctx->front_hdc;
            img->bits    = wctx->front_bits;

            uint32_t shown_idx = (uint32_t)wctx->back_frame_idx;
            if (shown_idx >= wctx->frame_count) shown_idx = 0u;
            img->cur_frame_idx = (int)shown_idx;
            wctx->cur_frame_idx = (int)shown_idx;

            int shown_dur = (int)wctx->entries[shown_idx].dur_ms;
            if (shown_dur < ZP_WEBP_MIN_FRAME_MS) shown_dur = ZP_WEBP_MIN_FRAME_MS;

            int next_start = wctx->cur_end_ms + shown_dur;
            if (elapsed - next_start > 500) {
                wctx->base_ms = now;
                elapsed = 0;
                next_start = shown_dur;
            }

            uint32_t next_want = (shown_idx + 1u) % wctx->frame_count;
            uint32_t skipped = 0u;
            while (skipped < wctx->frame_count) {
                int nd = (int)wctx->entries[next_want].dur_ms;
                if (nd < ZP_WEBP_MIN_FRAME_MS) nd = ZP_WEBP_MIN_FRAME_MS;
                if (elapsed < next_start + nd) break;
                next_start += nd;
                next_want = (next_want + 1u) % wctx->frame_count;
                skipped++;
            }

            wctx->cur_end_ms = next_start;
            wctx->target_idx = next_want;
            img->last_frame_tick = now;

            wctx->back_ready = 0;
            wctx->decode_failed = 0;
            webp_ctx_signal_wake(wctx);
            swapped = true;
        }
        webp_ctx_unlock(wctx);
        return swapped;
    }

    /* 2. Multi-frame buffer: GIF */
    if (img->frames && img->frame_count > 1) {
        int dur = img->frames[img->cur_frame_idx].duration_ms;
        if (dur <= 0) dur = 100;
        if ((now - img->last_frame_tick) >= (DWORD)dur) {
            img->cur_frame_idx = (img->cur_frame_idx + 1) % img->frame_count;
            img->hbm = img->frames[img->cur_frame_idx].hbm;
            img->hdc_mem = img->frames[img->cur_frame_idx].hdc_mem;
            img->bits = img->frames[img->cur_frame_idx].bits;
            img->last_frame_tick = now;
            return true;
        }
        return false;
    }

    /* 3. Video stream via IMFSourceReader */
#if defined(_WIN32) && !defined(__APPLE__)
    if (img->is_video && img->video_ctx && img->video_ctx->reader) {
        VideoPlaybackCtx *vc = img->video_ctx;
        int interval = vc->frame_interval_ms > 0 ? vc->frame_interval_ms : 16;
        if ((now - img->last_frame_tick) >= (DWORD)interval) {
            DWORD streamIdx = 0, flags = 0;
            LONGLONG timestamp = 0;
            IMFSample *sample = NULL;
            HRESULT hr = vc->reader->lpVtbl->ReadSample(
                vc->reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                &streamIdx, &flags, &timestamp, &sample
            );

            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                IMFMediaType *newType = NULL;
                if (SUCCEEDED(vc->reader->lpVtbl->GetCurrentMediaType(vc->reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, &newType))) {
                    UINT32 u_stride = 0;
                    if (SUCCEEDED(newType->lpVtbl->GetUINT32(newType, &MF_MT_DEFAULT_STRIDE, &u_stride)) && u_stride > 0) {
                        vc->stride = (int)u_stride;
                    }
                    newType->lpVtbl->Release(newType);
                }
            }

            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                /* Loop back to beginning! */
                PROPVARIANT var;
                PropVariantInit(&var);
                var.vt = VT_I8;
                var.hVal.QuadPart = 0;
                vc->reader->lpVtbl->SetCurrentPosition(vc->reader, &k_GUID_NULL, &var);
                PropVariantClear(&var);
                if (sample) { sample->lpVtbl->Release(sample); sample = NULL; }

                hr = vc->reader->lpVtbl->ReadSample(
                    vc->reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                    &streamIdx, &flags, &timestamp, &sample
                );
            }

            if (sample) {
                if (img->bits) {
                    if (img->width == vc->disp_width && img->height == vc->disp_height) {
                        extract_sample_to_dib(sample, img->bits, vc->disp_width, vc->disp_height, vc->stride, NULL);
                    } else if (img->width > 0 && img->height > 0) {
                        if (!vc->frame_buf) {
                            vc->frame_buf = (uint8_t*)malloc((size_t)vc->disp_width * vc->disp_height * 4);
                        }
                        if (vc->frame_buf) {
                            extract_sample_to_dib(sample, vc->frame_buf, vc->disp_width, vc->disp_height, vc->stride, NULL);
                            scale_bgra_realtime_bilinear(vc->frame_buf, vc->disp_width, vc->disp_height,
                                                         (uint8_t*)img->bits, img->width, img->height);
                        }
                    }
                }
                sample->lpVtbl->Release(sample);
            }
            img->last_frame_tick = now;
            return true;
        }
        return false;
    }
#endif

    return false;
}

void image_free(CanvasImage *img) {
    if (!img) return;

    /* Mark animation inactive immediately and barrier before freeing animation contexts */
    img->is_animated = false;
    MemoryBarrier();

    if (img->video_ctx) {
#if defined(_WIN32) && !defined(__APPLE__)
        if (img->video_ctx->reader) {
            img->video_ctx->reader->lpVtbl->Release(img->video_ctx->reader);
            img->video_ctx->reader = NULL;
        }
#endif
        if (img->video_ctx->frame_buf) {
            free(img->video_ctx->frame_buf);
            img->video_ctx->frame_buf = NULL;
        }
        free(img->video_ctx);
        img->video_ctx = NULL;
    }

    if (img->webp_ctx) {
        WebPPlaybackCtx *wctx = img->webp_ctx;
        webp_ctx_stop_worker(wctx);
        webp_ctx_destroy_sync(wctx);
        zp_webp_free_ctx_resources(wctx, img->hdc_mem, img->hbm, true);
        free(wctx);
        img->webp_ctx = NULL;
    }

    if (img->frames) {
        for (int i = 0; i < img->frame_count; ++i) {
            if (img->frames[i].hdc_mem) DeleteDC(img->frames[i].hdc_mem);
            if (img->frames[i].hbm) DeleteObject(img->frames[i].hbm);
            if (img->frames[i].orig_bits) {
                free(img->frames[i].orig_bits);
                img->frames[i].orig_bits = NULL;
            }
        }
        free(img->frames);
        img->frames = NULL;
    } else {
        if (img->hdc_mem) {
            DeleteDC(img->hdc_mem);
            img->hdc_mem = NULL;
        }
        if (img->hbm) {
            DeleteObject(img->hbm);
            img->hbm = NULL;
        }
    }

    if (img->first_frame_hdc) {
        DeleteDC(img->first_frame_hdc);
        img->first_frame_hdc = NULL;
    }
    if (img->first_frame_hbm) {
        DeleteObject(img->first_frame_hbm);
        img->first_frame_hbm = NULL;
    }

    img->bits = NULL;
    img->first_frame_bits = NULL;
    if (img->orig_bits) {
        free(img->orig_bits);
        img->orig_bits = NULL;
    }
    img->orig_width = 0;
    img->orig_height = 0;
    img->width = 0;
    img->height = 0;
    img->media_type = MEDIA_TYPE_STATIC;
    img->is_animated = false;
    img->is_video = false;
    img->is_opaque = false;
    img->frame_count = 0;
    img->cur_frame_idx = 0;
    memset(img->filepath, 0, sizeof(img->filepath));
    memset(img->filename, 0, sizeof(img->filename));
    memset(img->display_name, 0, sizeof(img->display_name));
}

bool get_video_stream_info(const char *filepath, double *out_duration_sec, int *out_fps, int *out_total_frames) {
    if (!filepath || filepath[0] == '\0') return false;
#if defined(_WIN32) && !defined(__APPLE__)
    if (!zp_mf_ensure()) return false;
    WCHAR wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, filepath, -1, wpath, MAX_PATH);

    IMFSourceReader *reader = NULL;
    HRESULT hr = g_zp_mf.pMFCreateSourceReaderFromURL(wpath, NULL, &reader);
    if (FAILED(hr) || !reader) return false;

    double dur_sec = 0.0;
    PROPVARIANT var;
    PropVariantInit(&var);
    if (SUCCEEDED(reader->lpVtbl->GetPresentationAttribute(reader, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
            dur_sec = (double)var.uhVal.QuadPart / 10000000.0;
        }
        PropVariantClear(&var);
    }

    int fps = 30;
    IMFMediaType *pType = NULL;
    if (SUCCEEDED(reader->lpVtbl->GetNativeMediaType(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &pType)) && pType) {
        UINT64 r_val = 0;
        if (SUCCEEDED(pType->lpVtbl->GetUINT64(pType, &MF_MT_FRAME_RATE, &r_val))) {
            UINT32 num = (UINT32)(r_val >> 32);
            UINT32 den = (UINT32)(r_val & 0xFFFFFFFF);
            if (den > 0) {
                fps = (int)((num + (den / 2)) / den);
            }
        }
        pType->lpVtbl->Release(pType);
    }
    reader->lpVtbl->Release(reader);

    if (fps <= 0) fps = 30;
    if (fps > 60) fps = 60;

    int total_frames = (int)(dur_sec * (double)fps);
    if (out_duration_sec) *out_duration_sec = dur_sec;
    if (out_fps) *out_fps = fps;
    if (out_total_frames) *out_total_frames = total_frames;
    return true;
#else
    (void)out_duration_sec; (void)out_fps; (void)out_total_frames;
    return false;
#endif
}

/* High-quality 32-bit BGRA image scaling using Windows Imaging Component (WIC) */
static bool scale_bgra_wic(const uint8_t *src_bgra, int src_w, int src_h, uint8_t *dst_bgra, int dst_w, int dst_h, bool is_premultiplied) {
    if (!src_bgra || !dst_bgra || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return false;
#if defined(_WIN32) && !defined(__APPLE__)
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr) || !factory) return false;

    const GUID *fmt = is_premultiplied ? &GUID_WICPixelFormat32bppPBGRA : &GUID_WICPixelFormat32bppBGRA;

    IWICBitmap *wic_bitmap = NULL;
    hr = factory->lpVtbl->CreateBitmapFromMemory(
        factory, (UINT)src_w, (UINT)src_h,
        fmt,
        (UINT)(src_w * 4),
        (UINT)(src_w * src_h * 4),
        (BYTE*)src_bgra,
        &wic_bitmap
    );
    if (FAILED(hr) || !wic_bitmap) {
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICBitmapScaler *scaler = NULL;
    hr = factory->lpVtbl->CreateBitmapScaler(factory, &scaler);
    if (FAILED(hr) || !scaler) {
        wic_bitmap->lpVtbl->Release(wic_bitmap);
        factory->lpVtbl->Release(factory);
        return false;
    }

    /* Fant interpolation provides optimal anti-aliased area-averaging for downscaling and crisp upscaling */
    hr = scaler->lpVtbl->Initialize(scaler, (IWICBitmapSource*)wic_bitmap, (UINT)dst_w, (UINT)dst_h, WICBitmapInterpolationModeFant);
    if (FAILED(hr)) {
        hr = scaler->lpVtbl->Initialize(scaler, (IWICBitmapSource*)wic_bitmap, (UINT)dst_w, (UINT)dst_h, WICBitmapInterpolationModeCubic);
    }

    if (SUCCEEDED(hr)) {
        hr = scaler->lpVtbl->CopyPixels(scaler, NULL, (UINT)(dst_w * 4), (UINT)(dst_w * dst_h * 4), (BYTE*)dst_bgra);
    }

    scaler->lpVtbl->Release(scaler);
    wic_bitmap->lpVtbl->Release(wic_bitmap);
    factory->lpVtbl->Release(factory);

    return SUCCEEDED(hr);
#else
    (void)is_premultiplied;
    return false;
#endif
}

/* Fast pure C bilinear interpolation rescaler for 32-bit BGRA with precalculated X table */
static void scale_bgra_software_bilinear(const uint8_t *src, int src_w, int src_h, uint8_t *dst, int dst_w, int dst_h) {
    if (!src || !dst || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    float scale_x = (float)src_w / (float)dst_w;
    float scale_y = (float)src_h / (float)dst_h;

    typedef struct {
        int x0, x1;
        float fx, inv_fx;
    } XWeight;

    XWeight *x_weights = (XWeight*)malloc(sizeof(XWeight) * dst_w);
    if (!x_weights) return;

    for (int x = 0; x < dst_w; ++x) {
        float src_x = (x + 0.5f) * scale_x - 0.5f;
        int x0 = (int)floorf(src_x);
        int x1 = x0 + 1;
        float fx = src_x - (float)x0;
        if (x0 < 0) { x0 = 0; fx = 0.0f; }
        if (x1 >= src_w) { x1 = src_w - 1; }
        if (x0 >= src_w) { x0 = src_w - 1; }
        x_weights[x].x0 = x0 * 4;
        x_weights[x].x1 = x1 * 4;
        x_weights[x].fx = fx;
        x_weights[x].inv_fx = 1.0f - fx;
    }

    for (int y = 0; y < dst_h; ++y) {
        float src_y = (y + 0.5f) * scale_y - 0.5f;
        int y0 = (int)floorf(src_y);
        int y1 = y0 + 1;
        float fy = src_y - (float)y0;
        if (y0 < 0) { y0 = 0; fy = 0.0f; }
        if (y1 >= src_h) { y1 = src_h - 1; }
        if (y0 >= src_h) { y0 = src_h - 1; }

        float inv_fy = 1.0f - fy;
        uint8_t *dst_row = dst + (size_t)y * dst_w * 4;
        const uint8_t *src_row0 = src + (size_t)y0 * src_w * 4;
        const uint8_t *src_row1 = src + (size_t)y1 * src_w * 4;

        for (int x = 0; x < dst_w; ++x) {
            float w00 = x_weights[x].inv_fx * inv_fy;
            float w10 = x_weights[x].fx * inv_fy;
            float w01 = x_weights[x].inv_fx * fy;
            float w11 = x_weights[x].fx * fy;

            const uint8_t *p00 = src_row0 + x_weights[x].x0;
            const uint8_t *p10 = src_row0 + x_weights[x].x1;
            const uint8_t *p01 = src_row1 + x_weights[x].x0;
            const uint8_t *p11 = src_row1 + x_weights[x].x1;

            float b = (float)p00[0] * w00 + (float)p10[0] * w10 + (float)p01[0] * w01 + (float)p11[0] * w11 + 0.5f;
            float g = (float)p00[1] * w00 + (float)p10[1] * w10 + (float)p01[1] * w01 + (float)p11[1] * w11 + 0.5f;
            float r = (float)p00[2] * w00 + (float)p10[2] * w10 + (float)p01[2] * w01 + (float)p11[2] * w11 + 0.5f;
            float a = (float)p00[3] * w00 + (float)p10[3] * w10 + (float)p01[3] * w01 + (float)p11[3] * w11 + 0.5f;

            dst_row[x * 4 + 0] = (uint8_t)(b < 0.0f ? 0 : (b > 255.0f ? 255 : (int)b));
            dst_row[x * 4 + 1] = (uint8_t)(g < 0.0f ? 0 : (g > 255.0f ? 255 : (int)g));
            dst_row[x * 4 + 2] = (uint8_t)(r < 0.0f ? 0 : (r > 255.0f ? 255 : (int)r));
            dst_row[x * 4 + 3] = (uint8_t)(a < 0.0f ? 0 : (a > 255.0f ? 255 : (int)a));
        }
    }

    free(x_weights);
}

/* Master scaling function: attempts WIC scaler first, falls back to software bilinear */
static void scale_bgra_buffer(const uint8_t *src, int src_w, int src_h, uint8_t *dst, int dst_w, int dst_h, bool is_premultiplied) {
    if (!src || !dst || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    if (src_w == dst_w && src_h == dst_h) {
        memcpy(dst, src, (size_t)dst_w * dst_h * 4);
        return;
    }
    if (!scale_bgra_wic(src, src_w, src_h, dst, dst_w, dst_h, is_premultiplied)) {
        scale_bgra_software_bilinear(src, src_w, src_h, dst, dst_w, dst_h);
    }
}

bool image_resize_in_place(CanvasImage *img, int new_w, int new_h) {
    if (!img) return false;
    if (new_w < 1) new_w = 1;
    if (new_h < 1) new_h = 1;
    if (new_w > 4096) new_w = 4096;
    if (new_h > 4096) new_h = 4096;

    if (img->width == new_w && img->height == new_h && img->hbm) {
        return true;
    }

    /* Resize multi-frame GIF frames if present (resample from pristine orig_bits) */
    if (img->frames && img->frame_count > 1) {
        for (int i = 0; i < img->frame_count; ++i) {
            if (!img->frames[i].orig_bits && img->frames[i].bits && img->width > 0 && img->height > 0) {
                size_t byte_sz = (size_t)img->width * (size_t)img->height * 4u;
                img->frames[i].orig_bits = malloc(byte_sz);
                if (img->frames[i].orig_bits) {
                    memcpy(img->frames[i].orig_bits, img->frames[i].bits, byte_sz);
                    img->frames[i].orig_width = img->width;
                    img->frames[i].orig_height = img->height;
                }
            }
            const uint8_t *src_bits = img->frames[i].orig_bits
                                      ? (const uint8_t*)img->frames[i].orig_bits
                                      : (const uint8_t*)img->frames[i].bits;
            int src_w = img->frames[i].orig_bits ? img->frames[i].orig_width  : img->width;
            int src_h = img->frames[i].orig_bits ? img->frames[i].orig_height : img->height;
            if (!src_bits || src_w <= 0 || src_h <= 0) continue;

            void *f_bits = NULL;
            HDC f_dc = NULL;
            HBITMAP f_hbm = create_premultiplied_dib(new_w, new_h, NULL, &f_bits, &f_dc);
            if (f_hbm && f_bits) {
                scale_bgra_buffer(src_bits, src_w, src_h,
                                  (uint8_t*)f_bits, new_w, new_h, true);
                if (img->frames[i].hdc_mem) DeleteDC(img->frames[i].hdc_mem);
                if (img->frames[i].hbm) DeleteObject(img->frames[i].hbm);
                img->frames[i].hbm = f_hbm;
                img->frames[i].hdc_mem = f_dc;
                img->frames[i].bits = f_bits;
            }
        }
        img->hbm = img->frames[img->cur_frame_idx].hbm;
        img->hdc_mem = img->frames[img->cur_frame_idx].hdc_mem;
        img->bits = img->frames[img->cur_frame_idx].bits;
        img->width = new_w;
        img->height = new_h;
        return true;
    }

    /* Resize streaming animated WebP directly from full-res RIFF stream (zero orig_bits needed) */
    if (img->webp_ctx && img->webp_ctx->entries && img->webp_ctx->frame_count > 1) {
        WebPPlaybackCtx *wctx = img->webp_ctx;
        int was_hibernated = wctx->hibernated;
        webp_ctx_stop_worker(wctx);

        if (wctx->back_hdc && wctx->back_hdc != img->hdc_mem) {
            DeleteDC(wctx->back_hdc);
            wctx->back_hdc = NULL;
        }
        if (wctx->back_hbm && wctx->back_hbm != img->hbm) {
            DeleteObject(wctx->back_hbm);
            wctx->back_hbm = NULL;
        }
        wctx->back_bits = NULL;
        wctx->back_ready = 0;

        void *new_bits = NULL;
        HDC new_dc = NULL;
        HBITMAP new_hbm = create_premultiplied_dib(new_w, new_h, NULL, &new_bits, &new_dc);
        if (!new_hbm || !new_bits) {
            if (new_dc) DeleteDC(new_dc);
            if (new_hbm) DeleteObject(new_hbm);
            if (!was_hibernated) image_wake_webp(img);
            return false;
        }

        if (!wctx->fp) wctx->fp = zp_webp_open_ro(wctx->filepath);
        if (!wctx->chunk_buf && wctx->max_chunk_len > 0) {
            wctx->chunk_buf = (uint8_t *)malloc((size_t)wctx->max_chunk_len + 32u);
        }
        int prev_tw = wctx->target_w;
        int prev_th = wctx->target_h;
        int prev_db = wctx->direct_back;
        wctx->target_w = new_w;
        wctx->target_h = new_h;
        wctx->direct_back = (!wctx->has_alpha && wctx->all_standalone &&
                             new_w == wctx->canvas_w && new_h == wctx->canvas_h) ? 1 : 0;
        if (!wctx->direct_back && !wctx->work_canvas && wctx->canvas_w > 0 && wctx->canvas_h > 0) {
            wctx->work_canvas = (uint32_t *)calloc((size_t)wctx->canvas_w * (size_t)wctx->canvas_h, 4u);
        }

        uint32_t cur_idx = (wctx->cur_frame_idx >= 0 && (uint32_t)wctx->cur_frame_idx < wctx->frame_count)
                           ? (uint32_t)wctx->cur_frame_idx : 0u;
        wctx->has_prev_disp = 0;
        if (!wctx->fp || !wctx->chunk_buf || (!wctx->direct_back && !wctx->work_canvas) ||
            !zp_webp_decode_to_target(wctx, cur_idx, (uint32_t *)new_bits, false)) {
            wctx->target_w = prev_tw;
            wctx->target_h = prev_th;
            wctx->direct_back = prev_db;
            DeleteDC(new_dc);
            DeleteObject(new_hbm);
            if (was_hibernated) image_hibernate_webp(img, false);
            else image_wake_webp(img);
            return false;
        }

        if (img->hdc_mem) DeleteDC(img->hdc_mem);
        if (img->hbm) DeleteObject(img->hbm);
        img->hbm = new_hbm;
        img->hdc_mem = new_dc;
        img->bits = new_bits;
        img->width = new_w;
        img->height = new_h;
        img->is_opaque = (wctx->has_alpha == 0);

        wctx->front_hbm = new_hbm;
        wctx->front_hdc = new_dc;
        wctx->front_bits = new_bits;
        wctx->hibernated = was_hibernated;

        if (was_hibernated) {
            image_hibernate_webp(img, false);
        } else {
            image_wake_webp(img);
        }

        if (img->first_frame_hdc) { DeleteDC(img->first_frame_hdc); img->first_frame_hdc = NULL; }
        if (img->first_frame_hbm) { DeleteObject(img->first_frame_hbm); img->first_frame_hbm = NULL; }
        img->first_frame_bits = NULL;
        return true;
    }

    /* Ensure we have pristine orig_bits */
    if (!img->orig_bits && img->bits && img->width > 0 && img->height > 0) {
        img->orig_bits = malloc((size_t)img->width * img->height * 4);
        if (img->orig_bits) {
            memcpy(img->orig_bits, img->bits, (size_t)img->width * img->height * 4);
            img->orig_width = img->width;
            img->orig_height = img->height;
        }
    }

    if (!img->orig_bits || img->orig_width <= 0 || img->orig_height <= 0) {
        return false;
    }

    void *new_bits = NULL;
    HDC new_dc = NULL;
    HBITMAP new_hbm = create_premultiplied_dib(new_w, new_h, NULL, &new_bits, &new_dc);
    if (!new_hbm || !new_bits) {
        if (new_dc) DeleteDC(new_dc);
        if (new_hbm) DeleteObject(new_hbm);
        return false;
    }

    scale_bgra_buffer(
        (const uint8_t*)img->orig_bits, img->orig_width, img->orig_height,
        (uint8_t*)new_bits, new_w, new_h, true
    );

    /* Delete old GDI bitmap and DC if not pointing to an animation frame */
    if (!img->frames) {
        if (img->hdc_mem) DeleteDC(img->hdc_mem);
        if (img->hbm) DeleteObject(img->hbm);
    }
    img->hbm = new_hbm;
    img->hdc_mem = new_dc;
    img->bits = new_bits;
    img->width = new_w;
    img->height = new_h;
    img->is_opaque = check_pbgra_all_opaque((const uint32_t *)new_bits, new_w, new_h);

    /* If first_frame_hbm exists, invalidate it so export uses resized bits directly */
    if (img->first_frame_hdc) {
        DeleteDC(img->first_frame_hdc);
        img->first_frame_hdc = NULL;
    }
    if (img->first_frame_hbm) {
        DeleteObject(img->first_frame_hbm);
        img->first_frame_hbm = NULL;
    }
    img->first_frame_bits = NULL;

    return true;
}

extern CanvasFitMode   g_canvas_fit_mode;
extern CanvasAlignment g_canvas_alignment;

bool image_get_animation_timing(const CanvasImage *img, double *out_duration_sec, int *out_fps, int *out_total_frames) {
    if (!img) return false;
    uint32_t count = 0;
    uint64_t total_ms = 0;
    if (img->webp_ctx && img->webp_ctx->entries && img->webp_ctx->frame_count > 1) {
        count = img->webp_ctx->frame_count;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t d = img->webp_ctx->entries[i].dur_ms;
            total_ms += (d > 0u) ? d : 33u;
        }
    } else if (img->frames && img->frame_count > 1) {
        count = (uint32_t)img->frame_count;
        for (uint32_t i = 0; i < count; ++i) {
            int d = img->frames[i].duration_ms;
            total_ms += (uint64_t)((d > 0) ? d : 100);
        }
    } else {
        return false;
    }
    if (count <= 1) return false;
    double dur_sec = (double)total_ms / 1000.0;
    int fps = (total_ms > 0) ? (int)((count * 1000ULL + (total_ms / 2ULL)) / total_ms) : 30;
    if (fps < 1) fps = 1;
    if (out_duration_sec) *out_duration_sec = dur_sec;
    if (out_fps) *out_fps = fps;
    if (out_total_frames) *out_total_frames = (int)count;
    return true;
}

static bool zp_write_file_atomic(const char *dest_filepath, const uint8_t *bytes, size_t size) {
    if (!dest_filepath || !dest_filepath[0] || !bytes || size == 0) return false;
    char tmp_path[MAX_PATH + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.zp_tmp", dest_filepath);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return false;
    size_t written = fwrite(bytes, 1, size, f);
    int close_rc = fclose(f);
    if (written != size || close_rc != 0) {
        remove(tmp_path);
        return false;
    }
#if defined(_WIN32) && !defined(__APPLE__)
    if (!MoveFileExA(tmp_path, dest_filepath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(dest_filepath);
        if (!MoveFileA(tmp_path, dest_filepath)) {
            DeleteFileA(tmp_path);
            return false;
        }
    }
#else
    if (rename(tmp_path, dest_filepath) != 0) {
        remove(tmp_path);
        return false;
    }
#endif
    return true;
}

void get_canvas_image_dest_rect(
    int canvas_w, int canvas_h,
    int img_src_w, int img_src_h,
    CanvasFitMode fit_mode,
    CanvasAlignment alignment,
    int *out_x, int *out_y,
    int *out_w, int *out_h
) {
    if (img_src_w <= 0 || img_src_h <= 0 || canvas_w <= 0 || canvas_h <= 0) {
        if (out_x) *out_x = 0;
        if (out_y) *out_y = 0;
        if (out_w) *out_w = (canvas_w > 0) ? canvas_w : 640;
        if (out_h) *out_h = (canvas_h > 0) ? canvas_h : 480;
        return;
    }

    int dest_w = img_src_w;
    int dest_h = img_src_h;

    switch (fit_mode) {
        case CANVAS_FIT_ORIGINAL:
            dest_w = img_src_w;
            dest_h = img_src_h;
            break;

        case CANVAS_FIT_FIT: { /* Contain / Letterbox */
            float sw = (float)canvas_w / (float)img_src_w;
            float sh = (float)canvas_h / (float)img_src_h;
            float s = (sw < sh) ? sw : sh;
            dest_w = (int)roundf((float)img_src_w * s);
            dest_h = (int)roundf((float)img_src_h * s);
            if (dest_w < 1) dest_w = 1;
            if (dest_h < 1) dest_h = 1;
            break;
        }

        case CANVAS_FIT_FILL: { /* Cover / Crop */
            float sw = (float)canvas_w / (float)img_src_w;
            float sh = (float)canvas_h / (float)img_src_h;
            float s = (sw > sh) ? sw : sh;
            dest_w = (int)roundf((float)img_src_w * s);
            dest_h = (int)roundf((float)img_src_h * s);
            if (dest_w < 1) dest_w = 1;
            if (dest_h < 1) dest_h = 1;
            break;
        }

        case CANVAS_FIT_STRETCH:
        default:
            dest_w = canvas_w;
            dest_h = canvas_h;
            break;
    }

    int dest_x = 0;
    int dest_y = 0;

    /* Horizontal alignment */
    switch (alignment) {
        case CANVAS_ALIGN_TOP_LEFT:
        case CANVAS_ALIGN_MIDDLE_LEFT:
        case CANVAS_ALIGN_BOTTOM_LEFT:
            dest_x = 0;
            break;

        case CANVAS_ALIGN_TOP_CENTER:
        case CANVAS_ALIGN_MIDDLE_CENTER:
        case CANVAS_ALIGN_BOTTOM_CENTER:
            dest_x = (canvas_w - dest_w) / 2;
            break;

        case CANVAS_ALIGN_TOP_RIGHT:
        case CANVAS_ALIGN_MIDDLE_RIGHT:
        case CANVAS_ALIGN_BOTTOM_RIGHT:
            dest_x = canvas_w - dest_w;
            break;
    }

    /* Vertical alignment */
    switch (alignment) {
        case CANVAS_ALIGN_TOP_LEFT:
        case CANVAS_ALIGN_TOP_CENTER:
        case CANVAS_ALIGN_TOP_RIGHT:
            dest_y = 0;
            break;

        case CANVAS_ALIGN_MIDDLE_LEFT:
        case CANVAS_ALIGN_MIDDLE_CENTER:
        case CANVAS_ALIGN_MIDDLE_RIGHT:
            dest_y = (canvas_h - dest_h) / 2;
            break;

        case CANVAS_ALIGN_BOTTOM_LEFT:
        case CANVAS_ALIGN_BOTTOM_CENTER:
        case CANVAS_ALIGN_BOTTOM_RIGHT:
            dest_y = canvas_h - dest_h;
            break;
    }

    if (out_x) *out_x = dest_x;
    if (out_y) *out_y = dest_y;
    if (out_w) *out_w = dest_w;
    if (out_h) *out_h = dest_h;
}

static void blit_bgra_to_canvas(
    const uint8_t *src, int src_w, int src_h,
    uint8_t *dst, int dst_w, int dst_h,
    int place_x, int place_y
) {
    if (!src || !dst || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) return;
    int start_y = (place_y < 0) ? -place_y : 0;
    int end_y = src_h;
    if (place_y + end_y > dst_h) end_y = dst_h - place_y;

    int start_x = (place_x < 0) ? -place_x : 0;
    int end_x = src_w;
    if (place_x + end_x > dst_w) end_x = dst_w - place_x;

    if (start_x >= end_x || start_y >= end_y) return;
    int copy_bytes = (end_x - start_x) * 4;

    for (int y = start_y; y < end_y; ++y) {
        int dy = place_y + y;
        int dx = place_x + start_x;
        const uint8_t *src_row = src + ((size_t)y * src_w + start_x) * 4;
        uint8_t *dst_row = dst + ((size_t)dy * dst_w + dx) * 4;
        memcpy(dst_row, src_row, copy_bytes);
    }
}

static bool export_webp_file(
    const CanvasImage *img,
    const char *dest_filepath,
    bool resize,
    int target_w,
    int target_h,
    int max_frames_limit
) {
    if (!img || !dest_filepath || dest_filepath[0] == '\0') return false;

    int out_w = (resize && target_w > 0) ? target_w : img->width;
    int out_h = (resize && target_h > 0) ? target_h : img->height;
    if (out_w <= 0) out_w = 640;
    if (out_h <= 0) out_h = 480;

    /* 1. If video: encode video frames into animated WebP */
#if defined(_WIN32) && !defined(__APPLE__)
    if (img->is_video && img->filepath[0] != '\0' && zp_mf_ensure()) {
        WCHAR wpath[MAX_PATH] = {0};
        MultiByteToWideChar(CP_ACP, 0, img->filepath, -1, wpath, MAX_PATH);

        IMFAttributes *attr = NULL;
        g_zp_mf.pMFCreateAttributes(&attr, 1);
        if (attr) {
            attr->lpVtbl->SetUINT32(attr, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        }
        IMFSourceReader *v_reader = NULL;
        HRESULT hr = g_zp_mf.pMFCreateSourceReaderFromURL(wpath, attr, &v_reader);
        if (attr) attr->lpVtbl->Release(attr);

        if (SUCCEEDED(hr) && v_reader) {
            IMFMediaType *pType = NULL;
            if (FAILED(g_zp_mf.pMFCreateMediaType(&pType)) || !pType) {
                v_reader->lpVtbl->Release(v_reader);
                return false;
            }
            pType->lpVtbl->SetGUID(pType, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
            pType->lpVtbl->SetGUID(pType, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
            v_reader->lpVtbl->SetCurrentMediaType(v_reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, pType);
            pType->lpVtbl->Release(pType);

            v_reader->lpVtbl->SetStreamSelection(v_reader, MF_SOURCE_READER_ALL_STREAMS, FALSE);
            v_reader->lpVtbl->SetStreamSelection(v_reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

            int stride = img->video_ctx ? img->video_ctx->stride : (img->width * 4);
            int fps = 30;
            if (img->video_ctx && img->video_ctx->fps > 0) {
                fps = img->video_ctx->fps;
            }
            /* Query native stream type for exact real frame rate (e.g. 60 FPS) */
            IMFMediaType *nativeType = NULL;
            if (SUCCEEDED(v_reader->lpVtbl->GetNativeMediaType(v_reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &nativeType)) && nativeType) {
                UINT64 r_val = 0;
                if (SUCCEEDED(nativeType->lpVtbl->GetUINT64(nativeType, &MF_MT_FRAME_RATE, &r_val))) {
                    UINT32 num = (UINT32)(r_val >> 32);
                    UINT32 den = (UINT32)(r_val & 0xFFFFFFFF);
                    if (den > 0) fps = (int)((num + (den / 2)) / den);
                }
                nativeType->lpVtbl->Release(nativeType);
            }
            if (fps <= 0) fps = 30;
            if (fps > 60) fps = 60;

            double vid_dur = 0.0;
            int vid_fps = 0, vid_total = 0;
            get_video_stream_info(img->filepath, &vid_dur, &vid_fps, &vid_total);
            int est_total = (max_frames_limit > 0) ? max_frames_limit : (vid_total > 0 ? vid_total : 300);
            if (est_total <= 0) est_total = 300;

            WebPAnimEncoderOptions enc_options;
            WebPAnimEncoderOptionsInit(&enc_options);
            WebPAnimEncoder *enc = WebPAnimEncoderNew(out_w, out_h, &enc_options);
            if (enc) {
                WebPConfig config;
                WebPConfigInit(&config);
                config.lossless = 0;
                config.quality = 85.0f;

                int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
                if (resize) {
                    get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
                }
                uint8_t *raw_bits = (uint8_t*)malloc((size_t)img->width * img->height * 4);
                uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
                uint8_t *canvas_bits = (place_w != out_w || place_h != out_h || place_x != 0 || place_y != 0) ? (uint8_t*)malloc((size_t)out_w * out_h * 4) : NULL;
                int frame_idx = 0;

                while (max_frames_limit <= 0 || frame_idx < max_frames_limit) {
                    DWORD s_idx = 0, s_flags = 0;
                    LONGLONG s_ts = 0;
                    IMFSample *s_sample = NULL;
                    HRESULT hr_s = v_reader->lpVtbl->ReadSample(v_reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &s_idx, &s_flags, &s_ts, &s_sample);
                    if (FAILED(hr_s) || (s_flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
                    if (s_flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                        IMFMediaType *nT = NULL;
                        if (SUCCEEDED(v_reader->lpVtbl->GetCurrentMediaType(v_reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, &nT))) {
                            UINT32 u_s = 0;
                            if (SUCCEEDED(nT->lpVtbl->GetUINT32(nT, &MF_MT_DEFAULT_STRIDE, &u_s)) && u_s > 0) {
                                stride = (int)u_s;
                            }
                            nT->lpVtbl->Release(nT);
                        }
                    }
                    if (s_sample) {
                        if (raw_bits && scaled_bits) {
                            extract_sample_to_dib(s_sample, raw_bits, img->width, img->height, stride, NULL);

                            scale_bgra_buffer(raw_bits, img->width, img->height, scaled_bits, place_w, place_h, false);

                            /* Ensure alpha is 255 for video frames */
                            for (int p = 0; p < place_w * place_h; ++p) {
                                scaled_bits[p * 4 + 3] = 255;
                            }

                            const uint8_t *final_bits = scaled_bits;
                            if (canvas_bits) {
                                memset(canvas_bits, 0, (size_t)out_w * out_h * 4);
                                blit_bgra_to_canvas(scaled_bits, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
                                final_bits = canvas_bits;
                            }

                            int ts_ms = (int)(((uint64_t)frame_idx * 1000ULL) / (uint64_t)fps);
                            WebPPicture pic;
                            WebPPictureInit(&pic);
                            pic.use_argb = 1;
                            pic.width = out_w;
                            pic.height = out_h;
                            WebPPictureImportBGRA(&pic, (uint8_t*)final_bits, out_w * 4);
                            WebPAnimEncoderAdd(enc, &pic, ts_ms, &config);
                            WebPPictureFree(&pic);
                        }
                        s_sample->lpVtbl->Release(s_sample);
                        frame_idx++;

                        if (frame_idx % 10 == 0 || frame_idx == 1) {
                            char pmsg[128];
                            snprintf(pmsg, sizeof(pmsg), "Encoding video frame %d (@ %d FPS) to Animated WebP...", frame_idx, fps);
                            int pct = 15 + (int)(((int64_t)frame_idx * 40LL) / (int64_t)est_total);
                            if (pct > 58) pct = 58;
                            update_save_progress(pmsg, pct);
                        }
                    }
                }
                if (raw_bits) free(raw_bits);
                if (scaled_bits) free(scaled_bits);
                if (canvas_bits) free(canvas_bits);

                update_save_progress("Assembling Animated WebP payload...", 58);

                int end_ts_ms = (int)(((uint64_t)frame_idx * 1000ULL) / (uint64_t)fps);
                if (end_ts_ms <= 0) end_ts_ms = 1000 / fps;
                WebPAnimEncoderAdd(enc, NULL, end_ts_ms, NULL);
                WebPData webp_data;
                WebPDataInit(&webp_data);
                bool ok = false;
                if (WebPAnimEncoderAssemble(enc, &webp_data)) {
                    ok = zp_write_file_atomic(dest_filepath, webp_data.bytes, webp_data.size);
                    WebPDataClear(&webp_data);
                }
                WebPAnimEncoderDelete(enc);
                v_reader->lpVtbl->Release(v_reader);
                if (ok) return true;
            } else {
                v_reader->lpVtbl->Release(v_reader);
            }
        }
    }
#endif

    /* 2. If animated WebP: stream-decode frames and re-encode */
    if (img->is_animated && (img->media_type == MEDIA_TYPE_ANIMATED_WEBP || img->webp_ctx != NULL || (!img->frames && img->frame_count > 1))) {
        if (img->webp_ctx && dest_filepath && img->filepath[0] != '\0' && zupather_paths_equal(img->filepath, dest_filepath)) {
            image_hibernate_webp((CanvasImage *)img, false);
        }

        /* 2a. Fast streaming RIFF ANMF path (zero full-file RAM buffer) */
        if (img->filepath[0] != '\0') {
            FILE *sf = zp_webp_open_ro(img->filepath);
            if (sf) {
                fseek(sf, 0, SEEK_END);
                long sfsz = ftell(sf);
                fseek(sf, 0, SEEK_SET);
                int cw = 0, ch = 0, has_alpha = 0, all_standalone = 0;
                uint32_t u_frames = 0, max_chunk_len = 0;
                ZpWebpFrameEntry *entries = NULL;
                if (sfsz > 12 &&
                    zp_scan_riff_index(sf, sfsz, &cw, &ch, &u_frames, &has_alpha, &all_standalone, &entries, &max_chunk_len) &&
                    u_frames > 1 && entries != NULL && cw > 0 && ch > 0) {
                    WebPPlaybackCtx sctx;
                    memset(&sctx, 0, sizeof(sctx));
                    sctx.fp = sf;
                    sctx.entries = entries;
                    sctx.frame_count = u_frames;
                    sctx.max_chunk_len = max_chunk_len;
                    sctx.canvas_w = cw;
                    sctx.canvas_h = ch;
                    sctx.has_alpha = has_alpha;
                    sctx.all_standalone = all_standalone;
                    sctx.direct_back = 0;
                    sctx.chunk_buf = (uint8_t *)malloc(32u + (size_t)max_chunk_len);
                    uint32_t *work_canvas = (uint32_t *)malloc((size_t)cw * (size_t)ch * 4u);

                    if (sctx.chunk_buf && work_canvas) {
                        WebPAnimEncoderOptions enc_options;
                        WebPAnimEncoderOptionsInit(&enc_options);
                        WebPAnimEncoder *enc = WebPAnimEncoderNew(out_w, out_h, &enc_options);
                        if (enc) {
                            WebPConfig config;
                            WebPConfigInit(&config);
                            config.lossless = 0;
                            config.quality = 90.0f;
                            config.method = 2;

                            int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
                            if (resize) {
                                get_canvas_image_dest_rect(out_w, out_h, cw, ch, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
                            }

                            uint8_t *scaled_bits = NULL;
                            if (place_w != cw || place_h != ch) {
                                scaled_bits = (uint8_t*)malloc(((size_t)place_w * (size_t)place_h * 4u) + 64u);
                                if (scaled_bits) memset(scaled_bits + ((size_t)place_w * (size_t)place_h * 4u), 0, 64u);
                            }
                            uint8_t *canvas_bits = (place_w != out_w || place_h != out_h || place_x != 0 || place_y != 0)
                                                 ? (uint8_t*)malloc(((size_t)out_w * (size_t)out_h * 4u) + 64u) : NULL;
                            if (canvas_bits) memset(canvas_bits + ((size_t)out_w * (size_t)out_h * 4u), 0, 64u);

                            uint32_t limit_f = (max_frames_limit > 0 && (uint32_t)max_frames_limit < u_frames) ? (uint32_t)max_frames_limit : u_frames;
                            int cur_ts_ms = 0;
                            uint32_t encoded_cnt = 0;

                            for (uint32_t fi = 0; fi < limit_f; ++fi) {
                                if (!zp_webp_decode_frame_onto_canvas(&sctx, work_canvas, fi, true)) break;

                                const uint8_t *out_pixels = (const uint8_t *)work_canvas;
                                if ((place_w != cw || place_h != ch) && scaled_bits) {
                                    scale_bgra_software_bilinear((const uint8_t *)work_canvas, cw, ch, scaled_bits, place_w, place_h);
                                    out_pixels = scaled_bits;
                                }
                                if (canvas_bits) {
                                    memset(canvas_bits, 0, (size_t)out_w * (size_t)out_h * 4u);
                                    blit_bgra_to_canvas(out_pixels, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
                                    out_pixels = canvas_bits;
                                }

                                WebPPicture pic;
                                WebPPictureInit(&pic);
                                pic.use_argb = 1;
                                pic.width = out_w;
                                pic.height = out_h;
                                WebPPictureImportBGRA(&pic, (uint8_t*)out_pixels, out_w * 4);
                                WebPAnimEncoderAdd(enc, &pic, cur_ts_ms, &config);
                                WebPPictureFree(&pic);

                                cur_ts_ms += (entries[fi].dur_ms > 0) ? (int)entries[fi].dur_ms : 33;
                                encoded_cnt++;

                                if (encoded_cnt % 10 == 0 || encoded_cnt == 1) {
                                    char pmsg[128];
                                    snprintf(pmsg, sizeof(pmsg), "Encoding WebP animation frame %u / %u (@ %dx%d)...", encoded_cnt, limit_f, out_w, out_h);
                                    int pct = 15 + (int)(((uint64_t)encoded_cnt * 43ULL) / (limit_f > 0 ? limit_f : 1u));
                                    if (pct > 58) pct = 58;
                                    update_save_progress(pmsg, pct);
                                }
                            }

                            /* Free decode & stream buffers BEFORE assembling output payload (maximizes 32-bit RAM headroom) */
                            if (scaled_bits) free(scaled_bits);
                            if (canvas_bits) free(canvas_bits);
                            fclose(sf); sf = NULL; sctx.fp = NULL;
                            if (sctx.scratch_tile) { free(sctx.scratch_tile); sctx.scratch_tile = NULL; }
                            free(sctx.chunk_buf); sctx.chunk_buf = NULL;
                            free(work_canvas); work_canvas = NULL;
                            free(entries); entries = NULL;

                            update_save_progress("Assembling Animated WebP payload...", 58);

                            bool ok = false;
                            if (encoded_cnt > 0) {
                                WebPAnimEncoderAdd(enc, NULL, cur_ts_ms, NULL);
                                WebPData webp_out;
                                WebPDataInit(&webp_out);
                                if (WebPAnimEncoderAssemble(enc, &webp_out)) {
                                    ok = zp_write_file_atomic(dest_filepath, webp_out.bytes, webp_out.size);
                                    WebPDataClear(&webp_out);
                                }
                            }
                            WebPAnimEncoderDelete(enc);
                            if (ok) return true;
                        }
                    }
                    if (sctx.scratch_tile) free(sctx.scratch_tile);
                    if (sctx.chunk_buf) free(sctx.chunk_buf);
                    if (work_canvas) free(work_canvas);
                    if (entries) free(entries);
                } else if (entries) {
                    free(entries);
                }
                if (sf) fclose(sf);
            }
        }

        /* 2b. Fallback WebPAnimDecoder path for atypical WebP containers */
        const uint8_t *file_data = NULL;
        size_t file_size = 0;
        bool must_free_file_data = false;

        if (img->filepath[0] != '\0') {
            FILE *f = fopen(img->filepath, "rb");
            if (f) {
                fseek(f, 0, SEEK_END);
                long fsz = ftell(f);
                fseek(f, 0, SEEK_SET);
                if (fsz > 12) {
                    uint8_t *tmp_buf = (uint8_t*)malloc(fsz);
                    if (tmp_buf && fread(tmp_buf, 1, fsz, f) == (size_t)fsz) {
                        file_data = tmp_buf;
                        file_size = (size_t)fsz;
                        must_free_file_data = true;
                    } else if (tmp_buf) {
                        free(tmp_buf);
                    }
                }
                fclose(f);
            }
        }

        if (file_data && file_size > 0) {
            WebPData webp_in;
            webp_in.bytes = file_data;
            webp_in.size = file_size;

            WebPAnimDecoderOptions dec_opt;
            WebPAnimDecoderOptionsInit(&dec_opt);
            dec_opt.color_mode = MODE_BGRA;
            dec_opt.use_threads = 0;

            WebPAnimDecoder *dec = WebPAnimDecoderNew(&webp_in, &dec_opt);
            if (dec) {
                WebPAnimInfo info;
                if (WebPAnimDecoderGetInfo(dec, &info) && info.frame_count > 1) {
                    WebPAnimEncoderOptions enc_options;
                    WebPAnimEncoderOptionsInit(&enc_options);
                    WebPAnimEncoder *enc = WebPAnimEncoderNew(out_w, out_h, &enc_options);
                    if (enc) {
                        WebPConfig config;
                        WebPConfigInit(&config);
                        config.lossless = 0;
                        config.quality = 90.0f;
                        config.method = 2;

                        int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
                        if (resize) {
                            get_canvas_image_dest_rect(out_w, out_h, (int)info.canvas_width, (int)info.canvas_height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
                        }

                        uint8_t *scaled_bits = NULL;
                        if (place_w != (int)info.canvas_width || place_h != (int)info.canvas_height) {
                            scaled_bits = (uint8_t*)malloc(((size_t)place_w * place_h * 4) + 64);
                            if (scaled_bits) memset(scaled_bits + ((size_t)place_w * place_h * 4), 0, 64);
                        }
                        uint8_t *canvas_bits = (place_w != out_w || place_h != out_h || place_x != 0 || place_y != 0) ? (uint8_t*)malloc(((size_t)out_w * out_h * 4) + 64) : NULL;
                        if (canvas_bits) memset(canvas_bits + ((size_t)out_w * out_h * 4), 0, 64);
                        int prev_timestamp_ms = 0;
                        int frame_idx = 0;
                        int max_frames = (max_frames_limit > 0) ? max_frames_limit : (int)info.frame_count;

                        while (WebPAnimDecoderHasMoreFrames(dec) && frame_idx < max_frames) {
                            uint8_t *frame_buf = NULL;
                            int timestamp_ms = 0;
                            if (!WebPAnimDecoderGetNext(dec, &frame_buf, &timestamp_ms)) break;

                            const uint8_t *out_pixels = frame_buf;
                            if (place_w != (int)info.canvas_width || place_h != (int)info.canvas_height) {
                                if (scaled_bits) {
                                    scale_bgra_software_bilinear(frame_buf, (int)info.canvas_width, (int)info.canvas_height, scaled_bits, place_w, place_h);
                                    out_pixels = scaled_bits;
                                }
                            }

                            if (canvas_bits) {
                                memset(canvas_bits, 0, (size_t)out_w * out_h * 4);
                                blit_bgra_to_canvas(out_pixels, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
                                out_pixels = canvas_bits;
                            }

                            WebPPicture pic;
                            WebPPictureInit(&pic);
                            pic.use_argb = 1;
                            pic.width = out_w;
                            pic.height = out_h;
                            WebPPictureImportBGRA(&pic, (uint8_t*)out_pixels, out_w * 4);
                            WebPAnimEncoderAdd(enc, &pic, prev_timestamp_ms, &config);
                            WebPPictureFree(&pic);

                            prev_timestamp_ms = timestamp_ms;
                            frame_idx++;

                            if (frame_idx % 5 == 0 || frame_idx == 1) {
                                char pmsg[128];
                                snprintf(pmsg, sizeof(pmsg), "Encoding WebP animation frame %d / %d (@ %dx%d)...", frame_idx, max_frames, out_w, out_h);
                                int pct = 15 + (frame_idx * 43 / (max_frames > 0 ? max_frames : 1));
                                if (pct > 58) pct = 58;
                                update_save_progress(pmsg, pct);
                            }
                        }

                        if (scaled_bits) free(scaled_bits);
                        if (canvas_bits) free(canvas_bits);
                        WebPAnimDecoderDelete(dec); dec = NULL;
                        if (must_free_file_data) { free((void*)file_data); file_data = NULL; must_free_file_data = false; }

                        update_save_progress("Assembling Animated WebP payload...", 58);

                        WebPAnimEncoderAdd(enc, NULL, prev_timestamp_ms, NULL);
                        WebPData webp_out;
                        WebPDataInit(&webp_out);
                        bool ok = false;
                        if (WebPAnimEncoderAssemble(enc, &webp_out)) {
                            ok = zp_write_file_atomic(dest_filepath, webp_out.bytes, webp_out.size);
                            WebPDataClear(&webp_out);
                        }

                        WebPAnimEncoderDelete(enc);
                        if (ok) return true;
                    }
                }
                if (dec) WebPAnimDecoderDelete(dec);
            }
            if (must_free_file_data) free((void*)file_data);
        }
    }

    /* 3. If animated GIF: encode all frames into animated WebP */
    if (img->is_animated && img->frames && img->frame_count > 1) {
        WebPAnimEncoderOptions enc_options;
        WebPAnimEncoderOptionsInit(&enc_options);
        WebPAnimEncoder *enc = WebPAnimEncoderNew(out_w, out_h, &enc_options);
        if (!enc) return false;

        WebPConfig config;
        WebPConfigInit(&config);
        config.lossless = 0;
        config.quality = 90.0f;
        config.method = 2;

        int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
        if (resize) {
            get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
        }

        uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
        uint8_t *canvas_bits = (place_w != out_w || place_h != out_h || place_x != 0 || place_y != 0) ? (uint8_t*)malloc((size_t)out_w * out_h * 4) : NULL;
        int timestamp_ms = 0;
        int total_to_export = (max_frames_limit > 0 && img->frame_count > max_frames_limit) ? max_frames_limit : img->frame_count;

        for (int i = 0; i < total_to_export; ++i) {
            const uint8_t *src_bits = (const uint8_t*)img->frames[i].bits;
            if (!src_bits || !scaled_bits) continue;

            if (place_w != img->width || place_h != img->height) {
                scale_bgra_software_bilinear(src_bits, img->width, img->height, scaled_bits, place_w, place_h);
            } else {
                memcpy(scaled_bits, src_bits, (size_t)place_w * place_h * 4);
            }

            /* Unpremultiply alpha for WebPPicture */
            for (int p = 0; p < place_w * place_h; ++p) {
                uint8_t a = scaled_bits[p * 4 + 3];
                if (a > 0 && a < 255) {
                    int b = (int)scaled_bits[p * 4 + 0] * 255 / a;
                    int g = (int)scaled_bits[p * 4 + 1] * 255 / a;
                    int r = (int)scaled_bits[p * 4 + 2] * 255 / a;
                    scaled_bits[p * 4 + 0] = (uint8_t)(b > 255 ? 255 : b);
                    scaled_bits[p * 4 + 1] = (uint8_t)(g > 255 ? 255 : g);
                    scaled_bits[p * 4 + 2] = (uint8_t)(r > 255 ? 255 : r);
                } else if (a == 0) {
                    scaled_bits[p * 4 + 0] = 0;
                    scaled_bits[p * 4 + 1] = 0;
                    scaled_bits[p * 4 + 2] = 0;
                }
            }

            const uint8_t *final_bits = scaled_bits;
            if (canvas_bits) {
                memset(canvas_bits, 0, (size_t)out_w * out_h * 4);
                blit_bgra_to_canvas(scaled_bits, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
                final_bits = canvas_bits;
            }

            WebPPicture pic;
            WebPPictureInit(&pic);
            pic.use_argb = 1;
            pic.width = out_w;
            pic.height = out_h;
            WebPPictureImportBGRA(&pic, (uint8_t*)final_bits, out_w * 4);

            WebPAnimEncoderAdd(enc, &pic, timestamp_ms, &config);
            WebPPictureFree(&pic);

            int dur = img->frames[i].duration_ms > 0 ? img->frames[i].duration_ms : 100;
            timestamp_ms += dur;

            if ((i + 1) % 5 == 0 || i == 0) {
                char pmsg[128];
                snprintf(pmsg, sizeof(pmsg), "Encoding GIF animation frame %d / %d (@ %dx%d)...", i + 1, total_to_export, out_w, out_h);
                int pct = 15 + ((i + 1) * 43 / (total_to_export > 0 ? total_to_export : 1));
                if (pct > 58) pct = 58;
                update_save_progress(pmsg, pct);
            }
        }

        update_save_progress("Assembling Animated WebP payload...", 58);

        if (scaled_bits) free(scaled_bits);
        if (canvas_bits) free(canvas_bits);

        WebPAnimEncoderAdd(enc, NULL, timestamp_ms, NULL);
        WebPData webp_data;
        WebPDataInit(&webp_data);
        bool ok = false;
        if (WebPAnimEncoderAssemble(enc, &webp_data)) {
            ok = zp_write_file_atomic(dest_filepath, webp_data.bytes, webp_data.size);
            WebPDataClear(&webp_data);
        }
        WebPAnimEncoderDelete(enc);
        return ok;
    }

    /* 4. Single frame WebP export */
    const uint8_t *src_bits = (img->first_frame_bits) ? (const uint8_t*)img->first_frame_bits : (const uint8_t*)img->bits;
    if (!src_bits) return false;

    int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
    if (resize) {
        get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
    }

    uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
    if (!scaled_bits) return false;

    scale_bgra_buffer(src_bits, img->width, img->height, scaled_bits, place_w, place_h, true);

    for (int p = 0; p < place_w * place_h; ++p) {
        uint8_t a = scaled_bits[p * 4 + 3];
        if (a > 0 && a < 255) {
            int b = (int)scaled_bits[p * 4 + 0] * 255 / a;
            int g = (int)scaled_bits[p * 4 + 1] * 255 / a;
            int r = (int)scaled_bits[p * 4 + 2] * 255 / a;
            scaled_bits[p * 4 + 0] = (uint8_t)(b > 255 ? 255 : b);
            scaled_bits[p * 4 + 1] = (uint8_t)(g > 255 ? 255 : g);
            scaled_bits[p * 4 + 2] = (uint8_t)(r > 255 ? 255 : r);
        } else if (a == 0) {
            scaled_bits[p * 4 + 0] = 0;
            scaled_bits[p * 4 + 1] = 0;
            scaled_bits[p * 4 + 2] = 0;
        }
    }

    const uint8_t *final_bits = scaled_bits;
    uint8_t *canvas_bits = NULL;
    if (place_w != out_w || place_h != out_h || place_x != 0 || place_y != 0) {
        canvas_bits = (uint8_t*)calloc((size_t)out_w * out_h * 4, 1);
        if (canvas_bits) {
            blit_bgra_to_canvas(scaled_bits, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
            final_bits = canvas_bits;
        }
    }

    uint8_t *output = NULL;
    size_t out_size = WebPEncodeLosslessBGRA(final_bits, out_w, out_h, out_w * 4, &output);
    bool ok = false;
    if (out_size > 0 && output) {
        ok = zp_write_file_atomic(dest_filepath, output, out_size);
        WebPFree(output);
    }
    free(scaled_bits);
    if (canvas_bits) free(canvas_bits);
    return ok;
}

/* GIF Export Helper via WIC with full palette generation and 1-bit transparency support */
static bool export_gif_file(
    const CanvasImage *img,
    const char *dest_filepath,
    bool resize,
    int target_w,
    int target_h,
    int max_frames_limit
) {
    if (!img || !dest_filepath || dest_filepath[0] == '\0' || img->width <= 0 || img->height <= 0) return false;
#if defined(_WIN32) && !defined(__APPLE__)
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr) || !factory) return false;

    IWICStream *stream = NULL;
    hr = factory->lpVtbl->CreateStream(factory, &stream);
    if (FAILED(hr) || !stream) {
        factory->lpVtbl->Release(factory);
        return false;
    }

    WCHAR wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, dest_filepath, -1, wpath, MAX_PATH);

    hr = stream->lpVtbl->InitializeFromFilename(stream, wpath, GENERIC_WRITE);
    if (FAILED(hr)) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    IWICBitmapEncoder *encoder = NULL;
    hr = CoCreateInstance(&CLSID_WICGifEncoder, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWICBitmapEncoder, (void**)&encoder);
    if (FAILED(hr) || !encoder) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    hr = encoder->lpVtbl->Initialize(encoder, (IStream*)stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) {
        encoder->lpVtbl->Release(encoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    int out_w = (resize && target_w > 0) ? target_w : img->width;
    int out_h = (resize && target_h > 0) ? target_h : img->height;
    if (out_w <= 0) out_w = 640;
    if (out_h <= 0) out_h = 480;

    int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
    if (resize) {
        get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
    }

    bool is_anim = (img->is_animated && img->frames && img->frame_count > 1);
    int total_frames = 1;
    if (is_anim) {
        total_frames = (max_frames_limit > 0 && img->frame_count > max_frames_limit) ? max_frames_limit : img->frame_count;
    }

    uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
    uint8_t *px = (uint8_t*)calloc((size_t)out_w * out_h * 4, 1);
    if (!scaled_bits || !px) {
        if (scaled_bits) free(scaled_bits);
        if (px) free(px);
        encoder->lpVtbl->Release(encoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        return false;
    }

    bool global_palette_set = false;

    for (int fr = 0; fr < total_frames; ++fr) {
        const uint8_t *src_bits = NULL;
        if (is_anim && img->frames[fr].bits) {
            src_bits = (const uint8_t*)img->frames[fr].bits;
        } else if (img->first_frame_bits) {
            src_bits = (const uint8_t*)img->first_frame_bits;
        } else {
            src_bits = (const uint8_t*)img->bits;
        }
        if (!src_bits) continue;

        /* 1. Scale frame */
        scale_bgra_buffer(src_bits, img->width, img->height, scaled_bits, place_w, place_h, true);

        /* 2. Unpremultiply alpha */
        for (int p = 0; p < place_w * place_h; ++p) {
            uint8_t a = scaled_bits[p * 4 + 3];
            if (a > 0 && a < 255) {
                int b = (int)scaled_bits[p * 4 + 0] * 255 / a;
                int g = (int)scaled_bits[p * 4 + 1] * 255 / a;
                int r = (int)scaled_bits[p * 4 + 2] * 255 / a;
                scaled_bits[p * 4 + 0] = (uint8_t)(b > 255 ? 255 : b);
                scaled_bits[p * 4 + 1] = (uint8_t)(g > 255 ? 255 : g);
                scaled_bits[p * 4 + 2] = (uint8_t)(r > 255 ? 255 : r);
            } else if (a == 0) {
                scaled_bits[p * 4 + 0] = 0;
                scaled_bits[p * 4 + 1] = 0;
                scaled_bits[p * 4 + 2] = 0;
            }
        }

        /* 3. Blit to target canvas buffer */
        memset(px, 0, (size_t)out_w * out_h * 4);
        blit_bgra_to_canvas(scaled_bits, place_w, place_h, px, out_w, out_h, place_x, place_y);

        /* 4. Create new frame on encoder */
        IWICBitmapFrameEncode *frame = NULL;
        IPropertyBag2 *propBag = NULL;
        hr = encoder->lpVtbl->CreateNewFrame(encoder, &frame, &propBag);
        if (FAILED(hr) || !frame) continue;

        hr = frame->lpVtbl->Initialize(frame, propBag);
        frame->lpVtbl->SetSize(frame, (UINT)out_w, (UINT)out_h);

        /* 5. Create 32bpp WIC bitmap from px */
        IWICBitmap *bitmap = NULL;
        UINT stride32 = (UINT)out_w * 4;
        hr = factory->lpVtbl->CreateBitmapFromMemory(factory, (UINT)out_w, (UINT)out_h,
                                                     &GUID_WICPixelFormat32bppBGRA,
                                                     stride32, stride32 * (UINT)out_h,
                                                     px, &bitmap);
        if (SUCCEEDED(hr) && bitmap) {
            /* 6. Generate 256-color palette with transparency support */
            IWICPalette *palette = NULL;
            hr = factory->lpVtbl->CreatePalette(factory, &palette);
            if (SUCCEEDED(hr) && palette) {
                hr = palette->lpVtbl->InitializeFromBitmap(palette, (IWICBitmapSource*)bitmap, 256, TRUE);
                if (FAILED(hr)) {
                    palette->lpVtbl->InitializePredefined(palette, WICBitmapPaletteTypeFixedHalftone256, TRUE);
                }

                if (!global_palette_set) {
                    encoder->lpVtbl->SetPalette(encoder, palette);
                    global_palette_set = true;
                }
                frame->lpVtbl->SetPalette(frame, palette);

                WICPixelFormatGUID pfmt = GUID_WICPixelFormat8bppIndexed;
                frame->lpVtbl->SetPixelFormat(frame, &pfmt);

                /* 7. Convert 32bpp BGRA to 8bpp Indexed */
                IWICFormatConverter *converter = NULL;
                hr = factory->lpVtbl->CreateFormatConverter(factory, &converter);
                if (SUCCEEDED(hr) && converter) {
                    hr = converter->lpVtbl->Initialize(converter,
                                                       (IWICBitmapSource*)bitmap,
                                                       &GUID_WICPixelFormat8bppIndexed,
                                                       WICBitmapDitherTypeNone,
                                                       palette,
                                                       0.5f,
                                                       WICBitmapPaletteTypeCustom);
                    if (SUCCEEDED(hr)) {
                        frame->lpVtbl->WriteSource(frame, (IWICBitmapSource*)converter, NULL);
                    }
                    converter->lpVtbl->Release(converter);
                }
                palette->lpVtbl->Release(palette);
            }
            bitmap->lpVtbl->Release(bitmap);
        }

        /* 8. If animated, set GIF frame delay metadata */
        if (is_anim) {
            IWICMetadataQueryWriter *meta = NULL;
            if (SUCCEEDED(frame->lpVtbl->GetMetadataQueryWriter(frame, &meta)) && meta) {
                PROPVARIANT pv;
                PropVariantInit(&pv);
                pv.vt = VT_UI2;
                int ms = (img->frames[fr].duration_ms > 0) ? img->frames[fr].duration_ms : 100;
                pv.uiVal = (USHORT)(ms / 10); /* 10ms units */
                meta->lpVtbl->SetMetadataByName(meta, L"/grctlext/Delay", &pv);
                meta->lpVtbl->Release(meta);
            }
        }

        frame->lpVtbl->Commit(frame);
        if (propBag) propBag->lpVtbl->Release(propBag);
        frame->lpVtbl->Release(frame);
    }

    free(scaled_bits);
    free(px);

    /* 9. Commit encoder to flush all GIF blocks to disk */
    hr = encoder->lpVtbl->Commit(encoder);

    encoder->lpVtbl->Release(encoder);
    stream->lpVtbl->Release(stream);
    factory->lpVtbl->Release(factory);

    return SUCCEEDED(hr);
#elif defined(__APPLE__) || defined(__linux__)
    (void)max_frames_limit;
    const uint8_t *src_bits = (img->first_frame_bits) ? (const uint8_t*)img->first_frame_bits : (const uint8_t*)img->bits;
    if (!src_bits) return false;
    int out_w = (resize && target_w > 0) ? target_w : img->width;
    int out_h = (resize && target_h > 0) ? target_h : img->height;
    if (out_w <= 0) out_w = 640;
    if (out_h <= 0) out_h = 480;
    int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
    if (resize) {
        get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
    }
    uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
    if (!scaled_bits) return false;
    scale_bgra_software_bilinear(src_bits, img->width, img->height, scaled_bits, place_w, place_h);
    uint8_t *canvas_bits = (uint8_t*)calloc((size_t)out_w * out_h * 4, 1);
    if (canvas_bits) {
        blit_bgra_to_canvas(scaled_bits, place_w, place_h, canvas_bits, out_w, out_h, place_x, place_y);
    }
    bool ok = zp_macos_encode_image_file(dest_filepath, out_w, out_h, canvas_bits ? (const uint32_t*)canvas_bits : (const uint32_t*)scaled_bits, 3);
    free(scaled_bits);
    if (canvas_bits) free(canvas_bits);
    return ok;
#endif
}

bool image_export_to_file_ex(
    const CanvasImage *img,
    const char *dest_filepath,
    ImageExportFormat format,
    bool resize,
    int target_w,
    int target_h,
    int max_frames
) {
    if (!img || !dest_filepath || dest_filepath[0] == '\0') return false;

    /* 1. Determine target extension early */
    char ext[16] = {0};
    image_get_extension(dest_filepath, ext, sizeof(ext));

    bool is_dim_changed = (img->orig_width > 0 && (img->width != img->orig_width || img->height != img->orig_height));
    bool same_target_dims = (!resize || (target_w == img->width && target_h == img->height));

    /* Skip redundant re-encode only when saving unchanged asset back onto its own existing path */
    if (format == IMG_EXPORT_KEEP_ORIGINAL && !is_dim_changed && same_target_dims && !img->is_video) {
        if (img->filepath[0] != '\0' && zupather_paths_equal(img->filepath, dest_filepath) &&
            GetFileAttributesA(dest_filepath) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }

#if !defined(_WIN32) || defined(__APPLE__)
    /* On Linux/macOS where WIC GIF encoder is unavailable, preserve multi-frame animated GIFs by copying */
    if (_stricmp(ext, "gif") == 0 && img->is_animated && img->frame_count > 1 && !resize && !is_dim_changed) {
        if (img->filepath[0] != '\0' && GetFileAttributesA(img->filepath) != INVALID_FILE_ATTRIBUTES) {
            if (zupather_paths_equal(img->filepath, dest_filepath)) return true;
            if (CopyFileA(img->filepath, dest_filepath, FALSE)) return true;
        }
    }
#endif

    /* 2. Handle WebP Export */
    if (format == IMG_EXPORT_WEBP || _stricmp(ext, "webp") == 0) {
        return export_webp_file(img, dest_filepath, resize, target_w, target_h, max_frames);
    }

    /* 3.1 Handle GIF Export (Palette generation + Transparency) */
    if (format == IMG_EXPORT_GIF || _stricmp(ext, "gif") == 0) {
        return export_gif_file(img, dest_filepath, resize, target_w, target_h, max_frames);
    }

    /* 4. Determine target dimensions & source bits */
    const uint8_t *src_bits = (img->first_frame_bits) ? (const uint8_t*)img->first_frame_bits : (const uint8_t*)img->bits;
    if (!src_bits || img->width <= 0 || img->height <= 0) {
        return false;
    }

    int out_w = (resize && target_w > 0) ? target_w : img->width;
    int out_h = (resize && target_h > 0) ? target_h : img->height;
    if (out_w <= 0) out_w = 640;
    if (out_h <= 0) out_h = 480;

    bool is_jpeg = false;
#if defined(_WIN32) && !defined(__APPLE__)
    CLSID encoder_clsid = CLSID_WICPngEncoder;
    if (format == IMG_EXPORT_JPG || _stricmp(ext, "jpg") == 0 || _stricmp(ext, "jpeg") == 0) {
        encoder_clsid = CLSID_WICJpegEncoder;
        is_jpeg = true;
    } else if (format == IMG_EXPORT_BMP || _stricmp(ext, "bmp") == 0) {
        encoder_clsid = CLSID_WICBmpEncoder;
    } else {
        encoder_clsid = CLSID_WICPngEncoder;
    }
#else
    if (format == IMG_EXPORT_JPG || _stricmp(ext, "jpg") == 0 || _stricmp(ext, "jpeg") == 0) {
        is_jpeg = true;
    }
#endif

    /* 5. Scale to buffer and unpremultiply alpha for WIC encoder */
    int place_x = 0, place_y = 0, place_w = out_w, place_h = out_h;
    if (resize) {
        get_canvas_image_dest_rect(out_w, out_h, img->width, img->height, g_canvas_fit_mode, g_canvas_alignment, &place_x, &place_y, &place_w, &place_h);
    }

    uint8_t *scaled_bits = (uint8_t*)malloc((size_t)place_w * place_h * 4);
    if (!scaled_bits) return false;

    scale_bgra_buffer(src_bits, img->width, img->height, scaled_bits, place_w, place_h, true);

    for (int i = 0; i < place_w * place_h; ++i) {
        uint8_t a = scaled_bits[i * 4 + 3];
        if (a > 0 && a < 255) {
            int b = (int)scaled_bits[i * 4 + 0] * 255 / a;
            int g = (int)scaled_bits[i * 4 + 1] * 255 / a;
            int r = (int)scaled_bits[i * 4 + 2] * 255 / a;
            scaled_bits[i * 4 + 0] = (uint8_t)(b > 255 ? 255 : b);
            scaled_bits[i * 4 + 1] = (uint8_t)(g > 255 ? 255 : g);
            scaled_bits[i * 4 + 2] = (uint8_t)(r > 255 ? 255 : r);
        } else if (a == 0) {
            scaled_bits[i * 4 + 0] = 0;
            scaled_bits[i * 4 + 1] = 0;
            scaled_bits[i * 4 + 2] = 0;
        }
    }

    uint8_t *px = (uint8_t*)calloc((size_t)out_w * out_h * 4, 1);
    if (!px) {
        free(scaled_bits);
        return false;
    }

    blit_bgra_to_canvas(scaled_bits, place_w, place_h, px, out_w, out_h, place_x, place_y);
    free(scaled_bits);

    /* 6. Encode via WIC on Windows, or ImageIO on macOS */
#if defined(_WIN32) && !defined(__APPLE__)
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&factory);
    if (FAILED(hr) || !factory) {
        /* Windows XP without WIC: encode via stb_image_write */
        int wr_ok = 0;
        size_t n = (size_t)out_w * (size_t)out_h;
        if (is_jpeg) {
            uint8_t *rgb = (uint8_t *)malloc(n * 3);
            if (rgb) {
                for (size_t i = 0; i < n; ++i) {
                    rgb[i * 3 + 0] = px[i * 4 + 2];
                    rgb[i * 3 + 1] = px[i * 4 + 1];
                    rgb[i * 3 + 2] = px[i * 4 + 0];
                }
                wr_ok = stbi_write_jpg(dest_filepath, out_w, out_h, 3, rgb, 92);
                free(rgb);
            }
        } else {
            uint8_t *rgba = (uint8_t *)malloc(n * 4);
            if (rgba) {
                for (size_t i = 0; i < n; ++i) {
                    rgba[i * 4 + 0] = px[i * 4 + 2];
                    rgba[i * 4 + 1] = px[i * 4 + 1];
                    rgba[i * 4 + 2] = px[i * 4 + 0];
                    rgba[i * 4 + 3] = px[i * 4 + 3];
                }
                if (format == IMG_EXPORT_BMP || _stricmp(ext, "bmp") == 0) {
                    wr_ok = stbi_write_bmp(dest_filepath, out_w, out_h, 4, rgba);
                } else {
                    wr_ok = stbi_write_png(dest_filepath, out_w, out_h, 4, rgba, out_w * 4);
                }
                free(rgba);
            }
        }
        free(px);
        return (wr_ok != 0);
    }

    IWICStream *stream = NULL;
    hr = factory->lpVtbl->CreateStream(factory, &stream);
    if (FAILED(hr) || !stream) {
        factory->lpVtbl->Release(factory);
        free(px);
        return false;
    }

    WCHAR wpath[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, dest_filepath, -1, wpath, MAX_PATH);

    hr = stream->lpVtbl->InitializeFromFilename(stream, wpath, GENERIC_WRITE);
    if (FAILED(hr)) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        free(px);
        return false;
    }

    IWICBitmapEncoder *encoder = NULL;
    hr = CoCreateInstance(&encoder_clsid, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWICBitmapEncoder, (void**)&encoder);
    if (FAILED(hr) || !encoder) {
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        free(px);
        return false;
    }

    hr = encoder->lpVtbl->Initialize(encoder, (IStream*)stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) {
        encoder->lpVtbl->Release(encoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        free(px);
        return false;
    }

    IWICBitmapFrameEncode *frame = NULL;
    IPropertyBag2 *propBag = NULL;
    hr = encoder->lpVtbl->CreateNewFrame(encoder, &frame, &propBag);
    if (FAILED(hr) || !frame) {
        encoder->lpVtbl->Release(encoder);
        stream->lpVtbl->Release(stream);
        factory->lpVtbl->Release(factory);
        free(px);
        return false;
    }

    hr = frame->lpVtbl->Initialize(frame, propBag);
    frame->lpVtbl->SetSize(frame, (UINT)out_w, (UINT)out_h);

    if (is_jpeg) {
        WICPixelFormatGUID pfmt = GUID_WICPixelFormat24bppBGR;
        frame->lpVtbl->SetPixelFormat(frame, &pfmt);

        UINT stride = ((out_w * 3 + 3) / 4) * 4;
        BYTE *bgr = (BYTE*)calloc(1, stride * out_h);
        if (bgr) {
            for (int y = 0; y < out_h; ++y) {
                for (int x = 0; x < out_w; ++x) {
                    int s = (y * out_w + x) * 4;
                    int d = y * stride + x * 3;
                    bgr[d + 0] = px[s + 0];
                    bgr[d + 1] = px[s + 1];
                    bgr[d + 2] = px[s + 2];
                }
            }
            frame->lpVtbl->WritePixels(frame, out_h, stride, stride * out_h, bgr);
            free(bgr);
        }
    } else {
        WICPixelFormatGUID pfmt = GUID_WICPixelFormat32bppBGRA;
        frame->lpVtbl->SetPixelFormat(frame, &pfmt);
        UINT stride = out_w * 4;
        frame->lpVtbl->WritePixels(frame, out_h, stride, stride * out_h, (BYTE*)px);
    }

    frame->lpVtbl->Commit(frame);
    encoder->lpVtbl->Commit(encoder);

    if (propBag) propBag->lpVtbl->Release(propBag);
    frame->lpVtbl->Release(frame);
    encoder->lpVtbl->Release(encoder);
    stream->lpVtbl->Release(stream);
    factory->lpVtbl->Release(factory);
    free(px);

    return true;
#elif defined(__APPLE__) || defined(__linux__)
    int fmt_type = 0; /* PNG */
    if (is_jpeg) {
        fmt_type = 1;
    } else if (format == IMG_EXPORT_BMP || _stricmp(ext, "bmp") == 0) {
        fmt_type = 2;
    }
    bool ok = zp_macos_encode_image_file(dest_filepath, out_w, out_h, (const uint32_t*)px, fmt_type);
    free(px);
    return ok;
#endif
}

bool image_export_to_file(
    const CanvasImage *img,
    const char *dest_filepath,
    ImageExportFormat format,
    bool resize,
    int target_w,
    int target_h
) {
    return image_export_to_file_ex(img, dest_filepath, format, resize, target_w, target_h, 0);
}
