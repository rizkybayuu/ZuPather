#include "canvas_render.h"

#if defined(__i386__) || defined(__x86_64__)
#include <emmintrin.h>
#endif

#if !defined(_WIN32) && (defined(__i386__) || defined(__x86_64__))
#include <pthread.h>
#endif

/* Cross-platform min/max for integer types (Windows has these via windef.h; macOS Clang does not) */
#ifndef ZP_IMAX
#  define ZP_IMAX(a, b) ((a) > (b) ? (a) : (b))
#  define ZP_IMIN(a, b) ((a) < (b) ? (a) : (b))
#endif

/* Forward declarations */
static void render_placed_coins(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th);
static void render_placed_frog(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th);

/* Active System-RAM 32-bit DIBScene Backbuffer state (valid only inside render_scene) */
static HDC       g_active_scene_dc        = NULL;
static uint32_t *g_active_scene_bits      = NULL;
static int       g_active_scene_w         = 0;
static int       g_active_scene_h         = 0;
static bool      g_active_scene_gdi_dirty = false;

static inline void scene_flush_gdi_if_needed(void) {
    if (g_active_scene_gdi_dirty) {
        GdiFlush();
        g_active_scene_gdi_dirty = false;
    }
}

static inline void fill_rect_bgra_direct(
    uint32_t *bits, int stride, int w, int h,
    int l, int t, int r, int b, COLORREF col
) {
    if (!bits || w <= 0 || h <= 0) return;
    if (l < 0) l = 0;
    if (t < 0) t = 0;
    if (r > w) r = w;
    if (b > h) b = h;
    if (l >= r || t >= b) return;
    uint32_t px = 0xFF000000u
                | ((uint32_t)GetRValue(col) << 16)
                | ((uint32_t)GetGValue(col) << 8)
                | (uint32_t)GetBValue(col);
    int span = r - l;
    for (int y = t; y < b; ++y) {
        uint32_t *row = bits + (size_t)y * (size_t)stride + l;
        for (int x = 0; x < span; ++x) {
            row[x] = px;
        }
    }
}

#if defined(__i386__) || defined(__x86_64__)
static inline bool has_sse2_cr(void) {
    static int s_init = 0;
    static bool s_has = false;
    if (!s_init) {
        s_init = 1;
#if defined(_WIN32) && !defined(__APPLE__)
        s_has = (IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE) != FALSE);
#elif defined(__SSE2__)
        s_has = true;
#endif
    }
    return s_has;
}

static inline void blit_premul_scalar_px(uint32_t *dst_px_ptr, uint32_t spx) {
    uint32_t sa = spx >> 24;
    if (sa == 0u) return;
    if (sa == 255u) {
        *dst_px_ptr = spx | 0xFF000000u;
    } else {
        uint32_t dpx = *dst_px_ptr;
        uint32_t inv = 255u - sa;
        uint32_t rb = (dpx & 0x00FF00FFu) * inv + 0x00800080u;
        rb = ((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
        uint32_t g = ((((dpx >> 8) & 0xFFu) * inv + 128u) * 257u) >> 16;
        uint32_t out_rb = (spx & 0x00FF00FFu) + rb;
        uint32_t ob = out_rb & 0xFFFFu; if (ob > 255u) ob = 255u;
        uint32_t or_ = out_rb >> 16;    if (or_ > 255u) or_ = 255u;
        uint32_t og = ((spx >> 8) & 0xFFu) + g; if (og > 255u) og = 255u;
        *dst_px_ptr = 0xFF000000u | (or_ << 16) | (og << 8) | ob;
    }
}

#define ZP_PREMUL_STORE4_SSE2(dst_ptr, s4) do { \
    int _m0 = _mm_movemask_epi8(_mm_cmpeq_epi8((s4), zero)) & 0x8888; \
    if (_m0 != 0x8888) { \
        int _m255 = _mm_movemask_epi8(_mm_cmpeq_epi8((s4), ff)) & 0x8888; \
        if (_m255 == 0x8888) { \
            _mm_storeu_si128((__m128i *)(dst_ptr), (s4)); \
        } else { \
            __m128i _d4   = _mm_loadu_si128((const __m128i *)(dst_ptr)); \
            __m128i _slo  = _mm_unpacklo_epi8((s4), zero); \
            __m128i _salo = _mm_shufflehi_epi16(_mm_shufflelo_epi16(_slo, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3)); \
            __m128i _dlo  = _mm_unpacklo_epi8(_d4, zero); \
            __m128i _tlo  = _mm_add_epi16(_mm_mullo_epi16(_dlo, _mm_sub_epi16(c255, _salo)), c128); \
            __m128i _blo  = _mm_srli_epi16(_mm_add_epi16(_tlo, _mm_srli_epi16(_tlo, 8)), 8); \
            __m128i _olo  = _mm_adds_epu16(_slo, _blo); \
            __m128i _shi  = _mm_unpackhi_epi8((s4), zero); \
            __m128i _sahi = _mm_shufflehi_epi16(_mm_shufflelo_epi16(_shi, _MM_SHUFFLE(3, 3, 3, 3)), _MM_SHUFFLE(3, 3, 3, 3)); \
            __m128i _dhi  = _mm_unpackhi_epi8(_d4, zero); \
            __m128i _thi  = _mm_add_epi16(_mm_mullo_epi16(_dhi, _mm_sub_epi16(c255, _sahi)), c128); \
            __m128i _bhi  = _mm_srli_epi16(_mm_add_epi16(_thi, _mm_srli_epi16(_thi, 8)), 8); \
            __m128i _ohi  = _mm_adds_epu16(_shi, _bhi); \
            __m128i _out4 = _mm_or_si128(_mm_packus_epi16(_olo, _ohi), mask_a); \
            _mm_storeu_si128((__m128i *)(dst_ptr), _out4); \
        } \
    } \
} while (0)

#if defined(__GNUC__) && (defined(__i386__) || defined(_M_IX86))
static __attribute__((target("sse2"), force_align_arg_pointer)) void blit_span_1to1_premul_sse2(
#elif defined(__GNUC__) || defined(__clang__)
static __attribute__((target("sse2"))) void blit_span_1to1_premul_sse2(
#else
static void blit_span_1to1_premul_sse2(
#endif
    uint32_t *dst_row, const uint32_t *src_row, int len
) {
    const __m128i zero   = _mm_setzero_si128();
    const __m128i ff     = _mm_set1_epi8(-1);
    const __m128i c128   = _mm_set1_epi16(128);
    const __m128i c255   = _mm_set1_epi16(255);
    const __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);

    int x = 0;
    for (; x + 4 <= len; x += 4) {
        __m128i s4 = _mm_loadu_si128((const __m128i *)(src_row + x));
        ZP_PREMUL_STORE4_SSE2(dst_row + x, s4);
    }

    for (; x < len; ++x) {
        blit_premul_scalar_px(&dst_row[x], src_row[x]);
    }
}

#if defined(__GNUC__) && (defined(__i386__) || defined(_M_IX86))
static __attribute__((target("sse2"), force_align_arg_pointer)) void blit_span_scaled_premul_sse2(
#elif defined(__GNUC__) || defined(__clang__)
static __attribute__((target("sse2"))) void blit_span_scaled_premul_sse2(
#else
static void blit_span_scaled_premul_sse2(
#endif
    uint32_t *dst_span, const uint32_t *src_row,
    uint32_t u_cur, uint32_t u_step, int max_sx, int len
) {
    const __m128i zero   = _mm_setzero_si128();
    const __m128i ff     = _mm_set1_epi8(-1);
    const __m128i c128   = _mm_set1_epi16(128);
    const __m128i c255   = _mm_set1_epi16(255);
    const __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);

    int x = 0;
    for (; x + 4 <= len; x += 4) {
        uint32_t i0 = u_cur >> 16; u_cur += u_step; if ((int)i0 > max_sx) i0 = (uint32_t)max_sx;
        uint32_t i1 = u_cur >> 16; u_cur += u_step; if ((int)i1 > max_sx) i1 = (uint32_t)max_sx;
        uint32_t i2 = u_cur >> 16; u_cur += u_step; if ((int)i2 > max_sx) i2 = (uint32_t)max_sx;
        uint32_t i3 = u_cur >> 16; u_cur += u_step; if ((int)i3 > max_sx) i3 = (uint32_t)max_sx;
        __m128i s4 = _mm_set_epi32((int)src_row[i3], (int)src_row[i2], (int)src_row[i1], (int)src_row[i0]);
        ZP_PREMUL_STORE4_SSE2(dst_span + x, s4);
    }

    for (; x < len; ++x, u_cur += u_step) {
        uint32_t sx = u_cur >> 16;
        if ((int)sx > max_sx) sx = (uint32_t)max_sx;
        blit_premul_scalar_px(&dst_span[x], src_row[sx]);
    }
}
#undef ZP_PREMUL_STORE4_SSE2
#endif

/* O(log N) binary search over monotonically increasing cumulative arc-length PathCache::S */
static inline int path_cache_find_idx(const PathCache *c, double s) {
    int lo = 0;
    int hi = c->count - 2;
    while (lo < hi) {
        int mid = lo + ((hi - lo) >> 1);
        if (c->S[mid + 1] < s) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Precomputed 16-bit reciprocal table for fast un-premultiply (255 << 16) / a */
static uint32_t s_inv_alpha_q16[256];
static bool     s_inv_alpha_init = false;

static inline void ensure_inv_alpha_lut(void) {
    if (s_inv_alpha_init) return;
    s_inv_alpha_q16[0] = 0;
    for (uint32_t a = 1; a < 256; ++a) {
        s_inv_alpha_q16[a] = ((255u << 16) + (a >> 1)) / a;
    }
    s_inv_alpha_init = true;
}

/* Direct System-RAM 32-bit PBGRA scaled blit with 1:1/SSE2/opaque fast paths & exclude rect */
static void blit_pbgra_scaled_direct_ex(
    uint32_t *dst_bits, int dst_stride, int dst_w, int dst_h,
    int clip_l, int clip_t, int clip_r, int clip_b,
    const uint32_t *src_bits, int src_stride, int src_w, int src_h,
    int dx, int dy, int dw, int dh,
    uint8_t master_alpha,
    const RECT *exclude_rect,
    bool src_is_opaque
) {
    if (!dst_bits || !src_bits || dst_w <= 0 || dst_h <= 0 || src_w <= 0 || src_h <= 0 || dw <= 0 || dh <= 0 || master_alpha == 0) {
        return;
    }

    int cl = ZP_IMAX(0, clip_l);
    int ct = ZP_IMAX(0, clip_t);
    int cr = ZP_IMIN(dst_w, clip_r);
    int cb = ZP_IMIN(dst_h, clip_b);

    int x0 = ZP_IMAX(cl, dx);
    int y0 = ZP_IMAX(ct, dy);
    int x1 = ZP_IMIN(cr, dx + dw);
    int y1 = ZP_IMIN(cb, dy + dh);
    if (x0 >= x1 || y0 >= y1) return;

    const bool has_excl = (exclude_rect != NULL && exclude_rect->left < exclude_rect->right && exclude_rect->top < exclude_rect->bottom);
    const int ex_l = has_excl ? exclude_rect->left : 0;
    const int ex_t = has_excl ? exclude_rect->top : 0;
    const int ex_r = has_excl ? exclude_rect->right : 0;
    const int ex_b = has_excl ? exclude_rect->bottom : 0;

    const bool is_1to1 = (dw == src_w && dh == src_h);
    const uint32_t u_step = is_1to1 ? 0x10000u : (uint32_t)(((uint64_t)(uint32_t)src_w << 16) / (uint32_t)dw);
    const uint32_t v_step = is_1to1 ? 0x10000u : (uint32_t)(((uint64_t)(uint32_t)src_h << 16) / (uint32_t)dh);
    const uint32_t u_base = is_1to1 ? (uint32_t)(x0 - dx) : ((uint32_t)(x0 - dx) * u_step + (u_step >> 1));
    uint32_t v_cur = is_1to1 ? (uint32_t)(y0 - dy) : ((uint32_t)(y0 - dy) * v_step + (v_step >> 1));
    const int max_sx = src_w - 1;
    const int max_sy = src_h - 1;

#if defined(__i386__) || defined(__x86_64__)
    const bool use_sse2 = has_sse2_cr();
#endif

    for (int y = y0; y < y1; ++y, v_cur += (is_1to1 ? 1u : v_step)) {
        int sy = is_1to1 ? (int)v_cur : (int)(v_cur >> 16);
        if (sy > max_sy) sy = max_sy;

        const uint32_t *src_row = src_bits + (size_t)sy * (size_t)src_stride;
        uint32_t *dst_row = dst_bits + (size_t)y * (size_t)dst_stride;

        int span_starts[2] = { x0, 0 };
        int span_ends[2]   = { x1, 0 };
        int span_cnt = 1;
        if (has_excl && y >= ex_t && y < ex_b) {
            if (ex_l <= x0 && ex_r >= x1) {
                continue;
            } else if (ex_l > x0 && ex_r < x1) {
                span_starts[0] = x0;   span_ends[0] = ex_l;
                span_starts[1] = ex_r; span_ends[1] = x1;
                span_cnt = 2;
            } else if (ex_l <= x0 && ex_r > x0) {
                span_starts[0] = ex_r; span_ends[0] = x1;
            } else if (ex_l < x1 && ex_r >= x1) {
                span_starts[0] = x0;   span_ends[0] = ex_l;
            }
        }

        for (int sp = 0; sp < span_cnt; ++sp) {
            int sx_beg = span_starts[sp];
            int sx_end = span_ends[sp];
            if (sx_beg >= sx_end) continue;

            if (is_1to1 && master_alpha == 255) {
                int src_x0 = (int)u_base + (sx_beg - x0);
                int len = sx_end - sx_beg;
                if (src_is_opaque) {
                    memcpy(dst_row + sx_beg, src_row + src_x0, (size_t)len * 4u);
                } else {
#if defined(__i386__) || defined(__x86_64__)
                    if (use_sse2) {
                        blit_span_1to1_premul_sse2(dst_row + sx_beg, src_row + src_x0, len);
                        continue;
                    }
#endif
                    const uint32_t *s = src_row + src_x0;
                    uint32_t *d = dst_row + sx_beg;
                    for (int i = 0; i < len; ++i) {
                        uint32_t spx = s[i];
                        uint32_t sa = spx >> 24;
                        if (sa == 0u) continue;
                        if (sa == 255u) {
                            d[i] = spx | 0xFF000000u;
                        } else {
                            uint32_t dpx = d[i];
                            uint32_t inv = 255u - sa;
                            uint32_t rb = (dpx & 0x00FF00FFu) * inv + 0x00800080u;
                            rb = ((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                            uint32_t g = ((((dpx >> 8) & 0xFFu) * inv + 128u) * 257u) >> 16;
                            uint32_t out_rb = (spx & 0x00FF00FFu) + rb;
                            uint32_t ob = out_rb & 0xFFFFu; if (ob > 255u) ob = 255u;
                            uint32_t or_ = out_rb >> 16;    if (or_ > 255u) or_ = 255u;
                            uint32_t og = ((spx >> 8) & 0xFFu) + g; if (og > 255u) og = 255u;
                            d[i] = 0xFF000000u | (or_ << 16) | (og << 8) | ob;
                        }
                    }
                }
                continue;
            }

            uint32_t u_cur = is_1to1
                ? ((uint32_t)(u_base + (uint32_t)(sx_beg - x0)) << 16)
                : (u_base + (uint32_t)(sx_beg - x0) * u_step);

            if (master_alpha == 255) {
                if (src_is_opaque) {
                    int x = sx_beg;
                    for (; x + 4 <= sx_end; x += 4) {
                        uint32_t i0 = u_cur >> 16; u_cur += u_step; if ((int)i0 > max_sx) i0 = (uint32_t)max_sx;
                        uint32_t i1 = u_cur >> 16; u_cur += u_step; if ((int)i1 > max_sx) i1 = (uint32_t)max_sx;
                        uint32_t i2 = u_cur >> 16; u_cur += u_step; if ((int)i2 > max_sx) i2 = (uint32_t)max_sx;
                        uint32_t i3 = u_cur >> 16; u_cur += u_step; if ((int)i3 > max_sx) i3 = (uint32_t)max_sx;
                        dst_row[x + 0] = src_row[i0];
                        dst_row[x + 1] = src_row[i1];
                        dst_row[x + 2] = src_row[i2];
                        dst_row[x + 3] = src_row[i3];
                    }
                    for (; x < sx_end; ++x, u_cur += u_step) {
                        uint32_t sx = u_cur >> 16;
                        if ((int)sx > max_sx) sx = (uint32_t)max_sx;
                        dst_row[x] = src_row[sx];
                    }
                } else {
#if defined(__i386__) || defined(__x86_64__)
                    if (use_sse2) {
                        blit_span_scaled_premul_sse2(dst_row + sx_beg, src_row, u_cur, u_step, max_sx, sx_end - sx_beg);
                        continue;
                    }
#endif
                    for (int x = sx_beg; x < sx_end; ++x, u_cur += u_step) {
                        uint32_t sx = u_cur >> 16;
                        if ((int)sx > max_sx) sx = (uint32_t)max_sx;

                        uint32_t spx = src_row[sx];
                        uint32_t sa = spx >> 24;
                        if (sa == 0u) continue;
                        if (sa == 255u) {
                            dst_row[x] = spx | 0xFF000000u;
                        } else {
                            uint32_t dpx = dst_row[x];
                            uint32_t inv = 255u - sa;
                            uint32_t rb = (dpx & 0x00FF00FFu) * inv + 0x00800080u;
                            rb = ((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                            uint32_t g = ((((dpx >> 8) & 0xFFu) * inv + 128u) * 257u) >> 16;
                            uint32_t out_rb = (spx & 0x00FF00FFu) + rb;
                            uint32_t ob = out_rb & 0xFFFFu; if (ob > 255u) ob = 255u;
                            uint32_t or_ = out_rb >> 16;    if (or_ > 255u) or_ = 255u;
                            uint32_t og = ((spx >> 8) & 0xFFu) + g; if (og > 255u) og = 255u;
                            dst_row[x] = 0xFF000000u | (or_ << 16) | (og << 8) | ob;
                        }
                    }
                }
            } else {
                const uint32_t ma = master_alpha;
                for (int x = sx_beg; x < sx_end; ++x, u_cur += u_step) {
                    uint32_t sx = u_cur >> 16;
                    if ((int)sx > max_sx) sx = (uint32_t)max_sx;

                    uint32_t spx = src_row[sx];
                    uint32_t sa = spx >> 24;
                    if (sa == 0u) continue;
                    uint32_t eff_a = src_is_opaque ? ma : (((sa * ma + 128u) * 257u) >> 16);
                    if (eff_a == 0u) continue;

                    uint32_t srb = (spx & 0x00FF00FFu) * ma + 0x00800080u;
                    srb = ((srb + ((srb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                    uint32_t sg = ((((spx >> 8) & 0xFFu) * ma + 128u) * 257u) >> 16;

                    uint32_t dpx = dst_row[x];
                    uint32_t inv = 255u - eff_a;
                    uint32_t drb = (dpx & 0x00FF00FFu) * inv + 0x00800080u;
                    drb = ((drb + ((drb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                    uint32_t dg = ((((dpx >> 8) & 0xFFu) * inv + 128u) * 257u) >> 16;

                    uint32_t out_rb = srb + drb;
                    uint32_t ob = out_rb & 0xFFFFu; if (ob > 255u) ob = 255u;
                    uint32_t or_ = out_rb >> 16;    if (or_ > 255u) or_ = 255u;
                    uint32_t og = sg + dg;          if (og > 255u) og = 255u;
                    dst_row[x] = 0xFF000000u | (or_ << 16) | (og << 8) | ob;
                }
            }
        }
    }
}

static inline void blit_pbgra_scaled_direct(
    uint32_t *dst_bits, int dst_stride, int dst_w, int dst_h,
    int clip_l, int clip_t, int clip_r, int clip_b,
    const uint32_t *src_bits, int src_stride, int src_w, int src_h,
    int dx, int dy, int dw, int dh,
    uint8_t master_alpha,
    const RECT *exclude_rect
) {
    blit_pbgra_scaled_direct_ex(
        dst_bits, dst_stride, dst_w, dst_h,
        clip_l, clip_t, clip_r, clip_b,
        src_bits, src_stride, src_w, src_h,
        dx, dy, dw, dh, master_alpha, exclude_rect, false
    );
}

static void get_adaptive_grid_steps(float zoom, int *out_major, int *out_minor) {
    if (zoom <= 0.40f) {
        *out_major = 160;
        *out_minor = 80;
    } else if (zoom <= 0.75f) {
        *out_major = 80;
        *out_minor = 40;
    } else if (zoom <= 1.50f) {
        *out_major = 40;
        *out_minor = 20;
    } else if (zoom <= 3.00f) {
        *out_major = 20;
        *out_minor = 10;
    } else if (zoom <= 5.50f) {
        *out_major = 10;
        *out_minor = 5;
    } else {
        *out_major = 5;
        *out_minor = 1;
    }
}

static inline BYTE get_round_rect_alpha(int x, int y, int w, int h, int r, BYTE max_alpha) {
    if (x < 0 || x >= w || y < 0 || y >= h) return 0;
    int dx = 0, dy = 0;
    if (x < r && y < r) {
        dx = r - x; dy = r - y;
    } else if (x >= w - r && y < r) {
        dx = x - (w - r - 1); dy = r - y;
    } else if (x < r && y >= h - r) {
        dx = r - x; dy = y - (h - r - 1);
    } else if (x >= w - r && y >= h - r) {
        dx = x - (w - r - 1); dy = y - (h - r - 1);
    } else {
        return max_alpha;
    }
    int dist_sq = dx * dx + dy * dy;
    if (dist_sq <= (r - 1) * (r - 1)) return max_alpha;
    if (dist_sq <= r * r) return (BYTE)(max_alpha * 2 / 3);
    if (dist_sq <= (r + 1) * (r + 1)) return (BYTE)(max_alpha / 3);
    return 0;
}

/* Floating coordinate badge for hovered entities rendered with translucent alpha (persistent reusable DIB) */
static void render_coord_badge_alpha(HDC hdc, int center_x, int top_y, const char *label, const ThemeColors *th, COLORREF border_col, COLORREF text_col, BYTE alpha) {
    if (!label || !th) return;

    SelectObject(hdc, g_font_mono_bold);
    SIZE sz;
    GetTextExtentPoint32A(hdc, label, (int)strlen(label), &sz);

    int badge_w = sz.cx + 16;
    int badge_h = sz.cy + 6;
    if (badge_h < 22) badge_h = 22;
    int badge_left = center_x - badge_w / 2;
    int badge_top = top_y;
    int r = 8;

    static HDC       s_badge_dc     = NULL;
    static HBITMAP   s_badge_bm     = NULL;
    static HBITMAP   s_badge_old_bm = NULL;
    static uint32_t *s_badge_bits   = NULL;
    static int       s_badge_cap_w  = 0;
    static int       s_badge_cap_h  = 0;

    if (badge_w > s_badge_cap_w || badge_h > s_badge_cap_h || !s_badge_dc) {
        if (s_badge_dc && s_badge_old_bm) {
            SelectObject(s_badge_dc, s_badge_old_bm);
            s_badge_old_bm = NULL;
        }
        if (s_badge_dc) {
            DeleteDC(s_badge_dc);
            s_badge_dc = NULL;
        }
        if (s_badge_bm) {
            DeleteObject(s_badge_bm);
            s_badge_bm = NULL;
            s_badge_bits = NULL;
        }

        int new_w = ZP_IMAX(badge_w + 64, s_badge_cap_w);
        int new_h = ZP_IMAX(badge_h + 16, s_badge_cap_h);
        if (new_w < 256) new_w = 256;
        if (new_h < 32)  new_h = 32;

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = new_w;
        bmi.bmiHeader.biHeight = -new_h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        s_badge_dc = CreateCompatibleDC(NULL);
        if (s_badge_dc) {
            s_badge_bm = CreateDIBSection(s_badge_dc, &bmi, DIB_RGB_COLORS, (void**)&s_badge_bits, NULL, 0);
            if (s_badge_bm && s_badge_bits) {
                s_badge_old_bm = (HBITMAP)SelectObject(s_badge_dc, s_badge_bm);
                s_badge_cap_w = new_w;
                s_badge_cap_h = new_h;
            } else {
                if (s_badge_bm) DeleteObject(s_badge_bm);
                DeleteDC(s_badge_dc);
                s_badge_dc = NULL;
                s_badge_bm = NULL;
                s_badge_bits = NULL;
                s_badge_cap_w = 0;
                s_badge_cap_h = 0;
            }
        } else {
            s_badge_cap_w = 0;
            s_badge_cap_h = 0;
        }
    }

    if (!s_badge_dc || !s_badge_bits || s_badge_cap_w < badge_w || s_badge_cap_h < badge_h) return;

    for (int y = 0; y < badge_h; ++y) {
        memset(s_badge_bits + (size_t)y * (size_t)s_badge_cap_w, 0, (size_t)badge_w * sizeof(uint32_t));
    }

    /* Draw pill background & border */
    HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
    HPEN border_pen = CreatePen(PS_SOLID, 1, border_col);
    HBRUSH old_br = (HBRUSH)SelectObject(s_badge_dc, bg_br);
    HPEN old_pen = (HPEN)SelectObject(s_badge_dc, border_pen);
    RoundRect(s_badge_dc, 0, 0, badge_w, badge_h, r, r);
    SelectObject(s_badge_dc, old_br);
    SelectObject(s_badge_dc, old_pen);
    DeleteObject(bg_br);
    DeleteObject(border_pen);

    /* Draw text */
    SelectObject(s_badge_dc, g_font_mono_bold);
    SetBkMode(s_badge_dc, TRANSPARENT);
    SetTextColor(s_badge_dc, text_col);
    RECT rc_text = { 0, 0, badge_w, badge_h };
    DrawTextA(s_badge_dc, label, -1, &rc_text, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

    GdiFlush();

    /* Apply per-pixel alpha blending with smooth corner anti-aliasing */
    for (int y = 0; y < badge_h; ++y) {
        uint32_t *row = s_badge_bits + (size_t)y * (size_t)s_badge_cap_w;
        for (int x = 0; x < badge_w; ++x) {
            BYTE a = get_round_rect_alpha(x, y, badge_w, badge_h, r, alpha);
            if (a == 0) {
                row[x] = 0;
                continue;
            }
            uint32_t px = row[x];
            uint32_t b = px & 0xFFu;
            uint32_t g = (px >> 8) & 0xFFu;
            uint32_t r_val = (px >> 16) & 0xFFu;
            uint32_t pb = ((b * a + 128u) * 257u) >> 16;
            uint32_t pg = ((g * a + 128u) * 257u) >> 16;
            uint32_t pr = ((r_val * a + 128u) * 257u) >> 16;
            row[x] = ((uint32_t)a << 24) | (pr << 16) | (pg << 8) | pb;
        }
    }

    if (hdc == g_active_scene_dc && g_active_scene_bits) {
        scene_flush_gdi_if_needed();
        blit_pbgra_scaled_direct(
            g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
            0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
            s_badge_bits, s_badge_cap_w, badge_w, badge_h,
            badge_left, badge_top, badge_w, badge_h,
            255, NULL
        );
    } else {
        BLENDFUNCTION bf;
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;
        GdiAlphaBlend(hdc, badge_left, badge_top, badge_w, badge_h,
                      s_badge_dc, 0, 0, badge_w, badge_h, bf);
        if (hdc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
    }
}

static void render_coord_badge_ex(HDC hdc, int center_x, int top_y, const char *label, const ThemeColors *th, COLORREF border_col, COLORREF text_col) {
    render_coord_badge_alpha(hdc, center_x, top_y, label, th, border_col, text_col, 128); /* 50% opacity */
}

static void render_coord_badge(HDC hdc, int center_x, int top_y, const char *label, const ThemeColors *th) {
    render_coord_badge_alpha(hdc, center_x, top_y, label, th, th->text_accent_blue, th->text_primary, 128); /* 50% opacity */
}

static void draw_topleft_corner_brackets(HDC hdc, int x, int y, int w, int h, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    int arm = 10;
    if (arm > w / 3) arm = w / 3;
    if (arm > h / 3) arm = h / 3;
    if (arm < 4) arm = 4;
    /* Top-Left */
    MoveToEx(hdc, x, y, NULL); LineTo(hdc, x + arm, y);
    MoveToEx(hdc, x, y, NULL); LineTo(hdc, x, y + arm);
    /* Top-Right */
    MoveToEx(hdc, x + w, y, NULL); LineTo(hdc, x + w - arm, y);
    MoveToEx(hdc, x + w, y, NULL); LineTo(hdc, x + w, y + arm);
    /* Bottom-Left */
    MoveToEx(hdc, x, y + h, NULL); LineTo(hdc, x + arm, y + h);
    MoveToEx(hdc, x, y + h, NULL); LineTo(hdc, x, y + h - arm);
    /* Bottom-Right */
    MoveToEx(hdc, x + w, y + h, NULL); LineTo(hdc, x + w - arm, y + h);
    MoveToEx(hdc, x + w, y + h, NULL); LineTo(hdc, x + w, y + h - arm);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);
}

static void draw_object_selection_indicator(HDC hdc, int x, int y, int w, int h, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 2, col);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    int arm = 12;
    if (arm > w / 3) arm = w / 3;
    if (arm > h / 3) arm = h / 3;
    if (arm < 4) arm = 4;
    /* Top-Left */
    MoveToEx(hdc, x, y, NULL); LineTo(hdc, x + arm, y);
    MoveToEx(hdc, x, y, NULL); LineTo(hdc, x, y + arm);
    /* Top-Right */
    MoveToEx(hdc, x + w, y, NULL); LineTo(hdc, x + w - arm, y);
    MoveToEx(hdc, x + w, y, NULL); LineTo(hdc, x + w, y + arm);
    /* Bottom-Left */
    MoveToEx(hdc, x, y + h, NULL); LineTo(hdc, x + arm, y + h);
    MoveToEx(hdc, x, y + h, NULL); LineTo(hdc, x, y + h - arm);
    /* Bottom-Right */
    MoveToEx(hdc, x + w, y + h, NULL); LineTo(hdc, x + w - arm, y + h);
    MoveToEx(hdc, x + w, y + h, NULL); LineTo(hdc, x + w, y + h - arm);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);
}

void update_object_marquee_selection(float min_x, float min_y, float max_x, float max_y) {
    if (g_mode_overlay) {
        /* Cutouts */
        for (int i = 0; i < g_cutout_count; ++i) {
            if (!zupather_is_cutout_visible(i)) {
                g_cutouts[i].selected = false;
                continue;
            }
            int cw = g_cutouts[i].has_img ? g_cutouts[i].img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
            int ch = g_cutouts[i].has_img ? g_cutouts[i].img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
            float ox1 = (float)g_cutouts[i].x;
            float oy1 = (float)g_cutouts[i].y;
            float ox2 = ox1 + (float)cw;
            float oy2 = oy1 + (float)ch;
            bool inside = !(ox2 < min_x || ox1 > max_x || oy2 < min_y || oy1 > max_y);
            bool base = g_snap_cutout_selected[i];
            switch (g_obj_marquee_mode) {
                case MARQUEE_MODE_REPLACE:  g_cutouts[i].selected = inside; break;
                case MARQUEE_MODE_ADD:      g_cutouts[i].selected = base || inside; break;
                case MARQUEE_MODE_SUBTRACT: g_cutouts[i].selected = base && !inside; break;
                case MARQUEE_MODE_TOGGLE:   g_cutouts[i].selected = inside ? !base : base; break;
            }
        }
        /* Sprites */
        for (int i = 0; i < g_sprite_count; ++i) {
            if (!zupather_is_sprite_visible(i)) {
                g_sprites[i].selected = false;
                continue;
            }
            int sw = g_sprites[i].has_img ? g_sprites[i].img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
            int sh = g_sprites[i].has_img ? g_sprites[i].img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
            float ox1 = (float)g_sprites[i].x;
            float oy1 = (float)g_sprites[i].y;
            float ox2 = ox1 + (float)sw;
            float oy2 = oy1 + (float)sh;
            bool inside = !(ox2 < min_x || ox1 > max_x || oy2 < min_y || oy1 > max_y);
            bool base = g_snap_sprite_selected[i];
            switch (g_obj_marquee_mode) {
                case MARQUEE_MODE_REPLACE:  g_sprites[i].selected = inside; break;
                case MARQUEE_MODE_ADD:      g_sprites[i].selected = base || inside; break;
                case MARQUEE_MODE_SUBTRACT: g_sprites[i].selected = base && !inside; break;
                case MARQUEE_MODE_TOGGLE:   g_sprites[i].selected = inside ? !base : base; break;
            }
        }
        /* BackgroundAlphas */
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            if (!zupather_is_bgalpha_visible(i)) {
                g_bg_alphas[i].selected = false;
                continue;
            }
            int bw = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
            int bh = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
            float ox1 = (float)g_bg_alphas[i].x;
            float oy1 = (float)g_bg_alphas[i].y;
            float ox2 = ox1 + (float)bw;
            float oy2 = oy1 + (float)bh;
            bool inside = !(ox2 < min_x || ox1 > max_x || oy2 < min_y || oy1 > max_y);
            bool base = g_snap_bgalpha_selected[i];
            switch (g_obj_marquee_mode) {
                case MARQUEE_MODE_REPLACE:  g_bg_alphas[i].selected = inside; break;
                case MARQUEE_MODE_ADD:      g_bg_alphas[i].selected = base || inside; break;
                case MARQUEE_MODE_SUBTRACT: g_bg_alphas[i].selected = base && !inside; break;
                case MARQUEE_MODE_TOGGLE:   g_bg_alphas[i].selected = inside ? !base : base; break;
            }
        }
    } else if (g_mode_element) {
        /* Frog */
        if (zupather_is_frog_visible()) {
            int half_w = g_has_frog_img ? (g_frog_img.width / 2) : 54;
            int half_h = g_has_frog_img ? (g_frog_img.height / 2) : 54;
            int fgx = g_frog_gx, fgy = g_frog_gy;
            zupather_get_effective_frog(&fgx, &fgy);
            float ox1 = (float)(fgx - half_w);
            float oy1 = (float)(fgy - half_h);
            float ox2 = (float)(fgx + half_w);
            float oy2 = (float)(fgy + half_h);
            bool inside = !(ox2 < min_x || ox1 > max_x || oy2 < min_y || oy1 > max_y);
            bool base = g_snap_frog_selected;
            switch (g_obj_marquee_mode) {
                case MARQUEE_MODE_REPLACE:  g_frog_selected = inside; break;
                case MARQUEE_MODE_ADD:      g_frog_selected = base || inside; break;
                case MARQUEE_MODE_SUBTRACT: g_frog_selected = base && !inside; break;
                case MARQUEE_MODE_TOGGLE:   g_frog_selected = inside ? !base : base; break;
            }
        } else {
            g_frog_selected = false;
        }
        /* Coins */
        int coin_w_raw = 36, coin_h_raw = 36;
        zupather_get_coin_frame_dims(&coin_w_raw, &coin_h_raw, NULL, NULL);
        int coin_half_w = coin_w_raw / 2;
        int coin_half_h = coin_h_raw / 2;
        for (int i = 0; i < g_treasure_point_count; ++i) {
            if (!zupather_is_coin_visible(i)) {
                g_treasure_points[i].selected = false;
                continue;
            }
            float ox1 = (float)(g_treasure_points[i].x - coin_half_w);
            float oy1 = (float)(g_treasure_points[i].y - coin_half_h);
            float ox2 = (float)(g_treasure_points[i].x + coin_half_w);
            float oy2 = (float)(g_treasure_points[i].y + coin_half_h);
            bool inside = !(ox2 < min_x || ox1 > max_x || oy2 < min_y || oy1 > max_y);
            bool base = g_snap_coin_selected[i];
            switch (g_obj_marquee_mode) {
                case MARQUEE_MODE_REPLACE:  g_treasure_points[i].selected = inside; break;
                case MARQUEE_MODE_ADD:      g_treasure_points[i].selected = base || inside; break;
                case MARQUEE_MODE_SUBTRACT: g_treasure_points[i].selected = base && !inside; break;
                case MARQUEE_MODE_TOGGLE:   g_treasure_points[i].selected = inside ? !base : base; break;
            }
        }
    }
}

static void render_object_marquee_box(HDC mem_dc, const ThemeColors *th) {
    if (g_obj_drag_state != OBJ_DRAG_MARQUEE) return;

    int left = g_obj_marquee_start_x < g_obj_marquee_cur_x ? g_obj_marquee_start_x : g_obj_marquee_cur_x;
    int right = g_obj_marquee_start_x > g_obj_marquee_cur_x ? g_obj_marquee_start_x : g_obj_marquee_cur_x;
    int top = g_obj_marquee_start_y < g_obj_marquee_cur_y ? g_obj_marquee_start_y : g_obj_marquee_cur_y;
    int bottom = g_obj_marquee_start_y > g_obj_marquee_cur_y ? g_obj_marquee_start_y : g_obj_marquee_cur_y;
    int mw = right - left;
    int mh = bottom - top;
    if (mw > 0 && mh > 0) {
        COLORREF mq_col;
        switch (g_obj_marquee_mode) {
            case MARQUEE_MODE_ADD:
                mq_col = RGB(35, 185, 80);  /* Green for Add */
                break;
            case MARQUEE_MODE_SUBTRACT:
                mq_col = RGB(225, 55, 55);  /* Red for Deselect */
                break;
            case MARQUEE_MODE_TOGGLE:
                mq_col = RGB(175, 65, 220); /* Purple for Toggle */
                break;
            case MARQUEE_MODE_REPLACE:
            default:
                mq_col = th->text_accent_blue; /* Blue for Standard Replace */
                break;
        }

        HDC fill_dc = CreateCompatibleDC(mem_dc);
        HBITMAP fill_bm = CreateCompatibleBitmap(mem_dc, mw, mh);
        HBITMAP old_fbm = (HBITMAP)SelectObject(fill_dc, fill_bm);
        HBRUSH fill_br = CreateSolidBrush(mq_col);
        RECT rc_fill = {0, 0, mw, mh};
        FillRect(fill_dc, &rc_fill, fill_br);
        DeleteObject(fill_br);

        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 48, 0 };
        GdiAlphaBlend(mem_dc, left, top, mw, mh, fill_dc, 0, 0, mw, mh, bf);
        SelectObject(fill_dc, old_fbm);
        DeleteObject(fill_bm);
        DeleteDC(fill_dc);

        HPEN mq_pen = CreatePen(PS_SOLID, 1, mq_col);
        HPEN old_p = (HPEN)SelectObject(mem_dc, mq_pen);
        SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
        Rectangle(mem_dc, left, top, right, bottom);
        SelectObject(mem_dc, old_p);
        DeleteObject(mq_pen);
    }
}

/* Hit Test for Bezier Anchors and Control Handles */
bool hit_test_bezier(
    int mx, int my,
    const RECT *rc_canvas,
    int *out_path_idx,
    int *out_node_idx,
    int *out_type /* 0=anchor, 1=hout, 2=hin */
) {
    if (!g_has_canvas || !g_show_curve) return false;
    float handle_r_sq = 7.0f * 7.0f;
    float anchor_r_sq = 8.0f * 8.0f;

    /* 1. Test anchors FIRST (active path first if valid, then all other paths) */
    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
        BezierPath *bp = &g_paths[g_active_path_idx];
        for (int i = 0; i < bp->node_count; ++i) {
            int sx = rc_canvas->left + (int)roundf(bp->nodes[i].x * g_zoom);
            int sy = rc_canvas->top + (int)roundf(bp->nodes[i].y * g_zoom);
            float dsq = (float)((mx - sx) * (mx - sx) + (my - sy) * (my - sy));
            if (dsq <= anchor_r_sq) {
                if (out_path_idx) *out_path_idx = g_active_path_idx;
                if (out_node_idx) *out_node_idx = i;
                if (out_type) *out_type = 0;
                return true;
            }
        }
    }

    for (int p = 0; p < g_path_count; ++p) {
        if (p == g_active_path_idx) continue;
        BezierPath *bp = &g_paths[p];
        for (int i = 0; i < bp->node_count; ++i) {
            int sx = rc_canvas->left + (int)roundf(bp->nodes[i].x * g_zoom);
            int sy = rc_canvas->top + (int)roundf(bp->nodes[i].y * g_zoom);
            float dsq = (float)((mx - sx) * (mx - sx) + (my - sy) * (my - sy));
            if (dsq <= anchor_r_sq) {
                if (out_path_idx) *out_path_idx = p;
                if (out_node_idx) *out_node_idx = i;
                if (out_type) *out_type = 0;
                return true;
            }
        }
    }

    /* 2. Test handles for active path SELECTED single node (must be >= 6px from anchor on screen) */
    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
        BezierPath *bp = &g_paths[g_active_path_idx];
        for (int i = 0; i < bp->node_count; ++i) {
            BezierNode *n = &bp->nodes[i];
            if (!n->selected) continue;
            if (g_active_node_idx >= 0 && i != g_active_node_idx) continue; /* Strictly single active node */

            int ax = rc_canvas->left + (int)roundf(n->x * g_zoom);
            int ay = rc_canvas->top + (int)roundf(n->y * g_zoom);

            /* Test hout */
            if (hypotf(n->hout_x, n->hout_y) > 0.5f) {
                int hx = rc_canvas->left + (int)roundf((n->x + n->hout_x) * g_zoom);
                int hy = rc_canvas->top + (int)roundf((n->y + n->hout_y) * g_zoom);
                float off_sq = (float)((hx - ax) * (hx - ax) + (hy - ay) * (hy - ay));
                if (off_sq >= 36.0f) {
                    float dsq = (float)((mx - hx) * (mx - hx) + (my - hy) * (my - hy));
                    if (dsq <= handle_r_sq) {
                        if (out_path_idx) *out_path_idx = g_active_path_idx;
                        if (out_node_idx) *out_node_idx = i;
                        if (out_type) *out_type = 1;
                        return true;
                    }
                }
            }
            /* Test hin */
            if (hypotf(n->hin_x, n->hin_y) > 0.5f) {
                int hx = rc_canvas->left + (int)roundf((n->x + n->hin_x) * g_zoom);
                int hy = rc_canvas->top + (int)roundf((n->y + n->hin_y) * g_zoom);
                float off_sq = (float)((hx - ax) * (hx - ax) + (hy - ay) * (hy - ay));
                if (off_sq >= 36.0f) {
                    float dsq = (float)((mx - hx) * (mx - hx) + (my - hy) * (my - hy));
                    if (dsq <= handle_r_sq) {
                        if (out_path_idx) *out_path_idx = g_active_path_idx;
                        if (out_node_idx) *out_node_idx = i;
                        if (out_type) *out_type = 2;
                        return true;
                    }
                }
            }
        }
    }

    return false;
}

/* Hit Test for Bezier Curve Segments (Find segment and parameter t under cursor) */
bool hit_test_bezier_segment(
    int mx, int my,
    const RECT *rc_canvas,
    float max_screen_dist,
    int *out_path_idx,
    int *out_seg_idx,
    float *out_t,
    float *out_canvas_x,
    float *out_canvas_y
) {
    if (!g_has_canvas || !g_show_curve || g_path_count == 0 || !rc_canvas) return false;

    float max_d_sq = max_screen_dist * max_screen_dist;
    float best_dist_sq = 1e18f;
    int best_p = -1;
    int best_seg = -1;
    float best_t = 0.5f;
    float best_cx = 0.0f;
    float best_cy = 0.0f;

    /* Check paths: active path first (if valid and >= 2 nodes), then other paths */
    for (int pass = 0; pass < 2; ++pass) {
        for (int p = 0; p < g_path_count; ++p) {
            if (pass == 0 && p != g_active_path_idx) continue;
            if (pass == 1 && p == g_active_path_idx) continue;

            BezierPath *bp = &g_paths[p];
            if (bp->node_count < 2) continue;

            int num_segs = bp->is_closed ? bp->node_count : (bp->node_count - 1);
            for (int i = 0; i < num_segs; ++i) {
                const BezierNode *n0 = &bp->nodes[i];
                const BezierNode *n1 = (i + 1 < bp->node_count) ? &bp->nodes[i + 1] : &bp->nodes[0];

                float p0x = n0->x, p0y = n0->y;
                float p1x = n0->x + n0->hout_x, p1y = n0->y + n0->hout_y;
                float p2x = n1->x + n1->hin_x, p2y = n1->y + n1->hin_y;
                float p3x = n1->x, p3y = n1->y;

                /* Fast bounding box check with screen margin */
                float min_x = fminf(fminf(p0x, p1x), fminf(p2x, p3x));
                float max_x = fmaxf(fmaxf(p0x, p1x), fmaxf(p2x, p3x));
                float min_y = fminf(fminf(p0y, p1y), fminf(p2y, p3y));
                float max_y = fmaxf(fmaxf(p0y, p1y), fmaxf(p2y, p3y));

                float margin = (max_screen_dist / g_zoom) + 6.0f;
                if (g_canvas_mouse_x < min_x - margin || g_canvas_mouse_x > max_x + margin ||
                    g_canvas_mouse_y < min_y - margin || g_canvas_mouse_y > max_y + margin) {
                    continue;
                }

                /* Sample 32 steps along segment */
                const int SAMPLES = 32;
                float seg_best_d_sq = 1e18f;
                float seg_best_t = 0.5f;
                float seg_best_bx = 0.0f, seg_best_by = 0.0f;

                for (int s = 0; s <= SAMPLES; ++s) {
                    float t = (float)s / (float)SAMPLES;
                    float it = 1.0f - t;
                    float it2 = it * it;
                    float it3 = it2 * it;
                    float t2 = t * t;
                    float t3 = t2 * t;

                    float bx = it3 * p0x + 3.0f * it2 * t * p1x + 3.0f * it * t2 * p2x + t3 * p3x;
                    float by = it3 * p0y + 3.0f * it2 * t * p1y + 3.0f * it * t2 * p2y + t3 * p3y;

                    int bsx = rc_canvas->left + (int)roundf(bx * g_zoom);
                    int bsy = rc_canvas->top + (int)roundf(by * g_zoom);

                    float d_sq = (float)((mx - bsx) * (mx - bsx) + (my - bsy) * (my - bsy));
                    if (d_sq < seg_best_d_sq) {
                        seg_best_d_sq = d_sq;
                        seg_best_t = t;
                        seg_best_bx = bx;
                        seg_best_by = by;
                    }
                }

                /* Refine t with 8 iterations of ternary search */
                float t_low = fmaxf(0.001f, seg_best_t - 1.0f / (float)SAMPLES);
                float t_high = fminf(0.999f, seg_best_t + 1.0f / (float)SAMPLES);

                for (int iter = 0; iter < 8; ++iter) {
                    float m1 = t_low + (t_high - t_low) / 3.0f;
                    float m2 = t_high - (t_high - t_low) / 3.0f;

                    float it1 = 1.0f - m1;
                    float bx1 = it1 * it1 * it1 * p0x + 3.0f * it1 * it1 * m1 * p1x + 3.0f * it1 * m1 * m1 * p2x + m1 * m1 * m1 * p3x;
                    float by1 = it1 * it1 * it1 * p0y + 3.0f * it1 * it1 * m1 * p1y + 3.0f * it1 * m1 * m1 * p2y + m1 * m1 * m1 * p3y;
                    int bsx1 = rc_canvas->left + (int)roundf(bx1 * g_zoom);
                    int bsy1 = rc_canvas->top + (int)roundf(by1 * g_zoom);
                    float d1 = (float)((mx - bsx1) * (mx - bsx1) + (my - bsy1) * (my - bsy1));

                    float it2 = 1.0f - m2;
                    float bx2 = it2 * it2 * it2 * p0x + 3.0f * it2 * it2 * m2 * p1x + 3.0f * it2 * m2 * m2 * p2x + m2 * m2 * m2 * p3x;
                    float by2 = it2 * it2 * it2 * p0y + 3.0f * it2 * it2 * m2 * p1y + 3.0f * it2 * m2 * m2 * p2y + m2 * m2 * m2 * p3y;
                    int bsx2 = rc_canvas->left + (int)roundf(bx2 * g_zoom);
                    int bsy2 = rc_canvas->top + (int)roundf(by2 * g_zoom);
                    float d2 = (float)((mx - bsx2) * (mx - bsx2) + (my - bsy2) * (my - bsy2));

                    if (d1 < d2) {
                        t_high = m2;
                        if (d1 < seg_best_d_sq) {
                            seg_best_d_sq = d1;
                            seg_best_t = m1;
                            seg_best_bx = bx1;
                            seg_best_by = by1;
                        }
                    } else {
                        t_low = m1;
                        if (d2 < seg_best_d_sq) {
                            seg_best_d_sq = d2;
                            seg_best_t = m2;
                            seg_best_bx = bx2;
                            seg_best_by = by2;
                        }
                    }
                }

                /* Exclude ends that are right on top of existing anchors (t < 0.03 or t > 0.97) */
                if (seg_best_t < 0.03f || seg_best_t > 0.97f) continue;

                if (seg_best_d_sq < best_dist_sq) {
                    best_dist_sq = seg_best_d_sq;
                    best_p = p;
                    best_seg = i;
                    best_t = seg_best_t;
                    best_cx = seg_best_bx;
                    best_cy = seg_best_by;
                }
            }
        }
        /* If found on active path (pass 0), prioritize it! */
        if (best_p >= 0 && best_dist_sq <= max_d_sq) break;
    }

    if (best_p >= 0 && best_dist_sq <= max_d_sq) {
        if (out_path_idx) *out_path_idx = best_p;
        if (out_seg_idx)  *out_seg_idx  = best_seg;
        if (out_t)         *out_t         = best_t;
        if (out_canvas_x) *out_canvas_x = best_cx;
        if (out_canvas_y) *out_canvas_y = best_cy;
        return true;
    }
    return false;
}


/* Helper to render an arc-length span along the cached polyline */
static void draw_curve_span_arc(HDC hdc, BezierPath *bp, const RECT *rc_canvas, double s_start, double s_end, HPEN pen) {
    if (!bp) return;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || !c->S || !c->x || !c->y) return;
    if (!isfinite(s_start) || !isfinite(s_end) || s_start >= s_end) return;

    HPEN old_pen = (HPEN)SelectObject(hdc, pen);

    /* Collect deduplicated screen polyline vertices into one batch Polyline() call */
    int i0 = path_cache_find_idx(c, s_start);
    int max_pts = (c->count - i0) + 4;
    if (max_pts < 4) max_pts = 4;
    POINT stack_pts[512];
    POINT *pts = (max_pts <= 512) ? stack_pts : (POINT *)malloc((size_t)max_pts * sizeof(POINT));
    if (!pts) {
        SelectObject(hdc, old_pen);
        return;
    }

    int n_pts = 0;

    /* Start vertex */
    double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s_start - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
    if (t0 < 0.0) t0 = 0.0;
    if (t0 > 1.0) t0 = 1.0;
    float start_x = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
    float start_y = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);

    int last_x = rc_canvas->left + (int)roundf(start_x * g_zoom);
    int last_y = rc_canvas->top + (int)roundf(start_y * g_zoom);
    pts[n_pts].x = last_x;
    pts[n_pts].y = last_y;
    n_pts++;

    /* Intermediate vertices */
    for (int i = i0 + 1; i < c->count; ++i) {
        if (c->S[i] >= s_end) break;
        int vx = rc_canvas->left + (int)roundf(c->x[i] * g_zoom);
        int vy = rc_canvas->top + (int)roundf(c->y[i] * g_zoom);
        if (vx != last_x || vy != last_y) {
            pts[n_pts].x = vx;
            pts[n_pts].y = vy;
            n_pts++;
            last_x = vx;
            last_y = vy;
        }
    }

    /* End vertex */
    int i1 = path_cache_find_idx(c, s_end);
    double t1 = (c->S[i1 + 1] > c->S[i1]) ? (s_end - c->S[i1]) / (c->S[i1 + 1] - c->S[i1]) : 0.0;
    if (t1 < 0.0) t1 = 0.0;
    if (t1 > 1.0) t1 = 1.0;
    float end_x = (float)((1.0 - t1) * c->x[i1] + t1 * c->x[i1 + 1]);
    float end_y = (float)((1.0 - t1) * c->y[i1] + t1 * c->y[i1 + 1]);

    int ex = rc_canvas->left + (int)roundf(end_x * g_zoom);
    int ey = rc_canvas->top + (int)roundf(end_y * g_zoom);
    if (ex != last_x || ey != last_y) {
        pts[n_pts].x = ex;
        pts[n_pts].y = ey;
        n_pts++;
    }

    if (n_pts >= 2) {
        Polyline(hdc, pts, n_pts);
    }

    if (pts != stack_pts) free(pts);
    SelectObject(hdc, old_pen);
}

/* Convert RGB to HSV (H: 0..360, S: 0..1, V: 0..1) */
static void rgb_to_hsv(COLORREF col, float *out_h, float *out_s, float *out_v) {
    float r = GetRValue(col) / 255.0f;
    float g = GetGValue(col) / 255.0f;
    float b = GetBValue(col) / 255.0f;
    float max_val = fmaxf(r, fmaxf(g, b));
    float min_val = fminf(r, fminf(g, b));
    float delta = max_val - min_val;

    *out_v = max_val;
    *out_s = (max_val > 1e-5f) ? (delta / max_val) : 0.0f;

    if (delta < 1e-5f) {
        *out_h = 50.0f; /* Neutral default yellow */
    } else if (max_val == r) {
        float h = 60.0f * fmodf(((g - b) / delta), 6.0f);
        if (h < 0.0f) h += 360.0f;
        *out_h = h;
    } else if (max_val == g) {
        *out_h = 60.0f * (((b - r) / delta) + 2.0f);
    } else {
        *out_h = 60.0f * (((r - g) / delta) + 4.0f);
    }
}

/* Convert HSV back to RGB COLORREF */
static MAYBE_UNUSED COLORREF hsv_to_rgb(float h, float s, float v) {
    while (h < 0.0f) h += 360.0f;
    while (h >= 360.0f) h -= 360.0f;

    float c = v * s;
    float h_prime = h / 60.0f;
    float x = c * (1.0f - fabsf(fmodf(h_prime, 2.0f) - 1.0f));
    float m = v - c;

    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (h_prime >= 0.0f && h_prime < 1.0f) {
        r = c; g = x; b = 0.0f;
    } else if (h_prime >= 1.0f && h_prime < 2.0f) {
        r = x; g = c; b = 0.0f;
    } else if (h_prime >= 2.0f && h_prime < 3.0f) {
        r = 0.0f; g = c; b = x;
    } else if (h_prime >= 3.0f && h_prime < 4.0f) {
        r = 0.0f; g = x; b = c;
    } else if (h_prime >= 4.0f && h_prime < 5.0f) {
        r = x; g = 0.0f; b = c;
    } else if (h_prime >= 5.0f && h_prime < 6.0f) {
        r = c; g = 0.0f; b = x;
    }

    BYTE ir = (BYTE)roundf(fminf(255.0f, fmaxf(0.0f, (r + m) * 255.0f)));
    BYTE ig = (BYTE)roundf(fminf(255.0f, fmaxf(0.0f, (g + m) * 255.0f)));
    BYTE ib = (BYTE)roundf(fminf(255.0f, fmaxf(0.0f, (b + m) * 255.0f)));
    return RGB(ir, ig, ib);
}

/* Priority Base Full Colors (10-color cycle):
 * 0 = Yellow / Kuning (RGB(255, 215, 0))
 * 1 = Hijau muda (RGB(65, 215, 75))
 * 2 = Hijau tua (RGB(20, 130, 40))
 * 3 = Biru muda (RGB(55, 180, 255))
 * 4 = Biru tua (RGB(15, 60, 195))
 * 5 = Ungu muda (RGB(180, 95, 255))
 * 6 = Ungu tua (RGB(105, 20, 155))
 * 7 = Ungu jambon muda (RGB(240, 105, 205))
 * 8 = Ungu jambon tua (RGB(155, 20, 115))
 * 9 = Abu-abu (RGB(165, 170, 180))
 */
static COLORREF get_priority_full_color(int prio) {
    int color_idx = prio % 10;
    switch (color_idx) {
        case 0:  return RGB(255, 215, 0);   /* Kuning (Yellow) */
        case 1:  return RGB(65, 215, 75);   /* Hijau muda (Vibrant light green) */
        case 2:  return RGB(20, 130, 40);   /* Hijau tua (Rich dark green) */
        case 3:  return RGB(55, 180, 255);  /* Biru muda (Sky light blue) */
        case 4:  return RGB(15, 60, 195);   /* Biru tua (Deep dark blue) */
        case 5:  return RGB(180, 95, 255);  /* Ungu muda (Vibrant light violet / lavender) */
        case 6:  return RGB(105, 20, 155);  /* Ungu tua (Deep rich purple) */
        case 7:  return RGB(240, 105, 205); /* Ungu jambon muda (Light magenta / orchid) */
        case 8:  return RGB(155, 20, 115);  /* Ungu jambon tua (Dark magenta / deep plum) */
        default: return RGB(165, 170, 180); /* Abu-abu (Crisp neutral grey, idx 9) */
    }
}

/* Priority Colors across 3 Selection States:
 * - Active: 100% full vibrant priority color
 * - Selected: ~0.76x scaled (half-vibrant, matching prio=0 selected amber)
 * - Deselected: 1/2 grey (base_col) + 1/2 priority color (c_full) for prio >= 1;
 *               prio == 0 stays base_col (neutral grey)
 */
static COLORREF get_priority_mixed_color(COLORREF base_col, int prio) {
    if (prio == 0) return base_col;

    COLORREF c_full = get_priority_full_color(prio);

    float h, s, v;
    rgb_to_hsv(base_col, &h, &s, &v);

    if (s < 0.20f) {
        /* Deselected: 1/2 grey + 1/2 priority color */
        int r = (GetRValue(base_col) + GetRValue(c_full)) / 2;
        int g = (GetGValue(base_col) + GetGValue(c_full)) / 2;
        int b = (GetBValue(base_col) + GetBValue(c_full)) / 2;
        return RGB(r, g, b);
    } else if (v < 0.88f) {
        /* Selected: half-vibrant priority color (analogous to selected amber) */
        int r = (int)roundf(GetRValue(c_full) * 0.76f);
        int g = (int)roundf(GetGValue(c_full) * 0.76f);
        int b = (int)roundf(GetBValue(c_full) * 0.76f);
        return RGB(r, g, b);
    } else {
        /* Active: 100% full vibrant priority color */
        return c_full;
    }
}

/* Priority Stroke Thickness Addition Rule:
 * - prio 0..9: Base width (e.g. 2 px for active path)
 * - prio >= 10: Cycles back to yellow, but stroke width increases by 1.5x of base width.
 * - Each subsequent cycle of 10 priorities adds the exact same addition linearly (additive, not multiply).
 *   Formula: width = base_width + cycle * round(base_width * 0.5)
 */
static int get_priority_pen_width(int base_width, int prio) {
    if (prio < 10) return base_width;
    int cycle = prio / 10;
    int step = (int)roundf((float)base_width * 0.5f);
    if (step < 1) step = 1;
    return base_width + cycle * step;
}

/* Render genuine circular dotted line (titik-titik bukan putus) for unhittable tunnel sections */
static void draw_curve_span_dots(HDC hdc, BezierPath *bp, const RECT *rc_canvas, double s_start, double s_end, COLORREF col, int pen_width) {
    if (!bp || s_start >= s_end) return;
    if (!isfinite(s_start) || !isfinite(s_end)) return;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || !c->S || !c->x || !c->y) return;

    /* Dot diameter and interval scale proportionally with pen_width across priority cycles */
    int d = (pen_width >= 2) ? (pen_width + 1) : 2;
    int half_l = d / 2;
    int half_r = d - half_l;

    double screen_spacing = (double)d * 2.0; /* Maintain clean 1-diameter gap between dots */
    double spacing = screen_spacing / (g_zoom > 0.01f ? g_zoom : 1.0f);
    if (spacing < 0.5) spacing = 0.5;

    bool direct_dots = (hdc == g_active_scene_dc && g_active_scene_bits != NULL && g_active_scene_w > 0 && g_active_scene_h > 0);
    HBRUSH dot_br = NULL;
    HPEN dot_pen = NULL;
    HBRUSH old_br = NULL;
    HPEN old_pen = NULL;
    uint32_t dot_bgra = 0;
    float cx_off = (float)(half_r - half_l) * 0.5f - 0.5f;
    float r_sq = ((float)d * 0.5f + 0.15f);
    r_sq = r_sq * r_sq;

    if (direct_dots) {
        scene_flush_gdi_if_needed();
        dot_bgra = 0xFF000000u
                 | ((uint32_t)GetRValue(col) << 16)
                 | ((uint32_t)GetGValue(col) << 8)
                 | (uint32_t)GetBValue(col);
    } else {
        dot_br = CreateSolidBrush(col);
        dot_pen = CreatePen(PS_SOLID, 1, col);
        old_br = (HBRUSH)SelectObject(hdc, dot_br);
        old_pen = (HPEN)SelectObject(hdc, dot_pen);
    }

    double s = s_start;
    int max_dots = 10000;
    int i0 = path_cache_find_idx(c, s);
    while (s <= s_end && --max_dots >= 0) {
        while (i0 < c->count - 2 && c->S[i0 + 1] < s) i0++;
        double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
        if (t0 < 0.0) t0 = 0.0;
        if (t0 > 1.0) t0 = 1.0;
        float px = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
        float py = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);

        int sx = rc_canvas->left + (int)roundf(px * g_zoom);
        int sy = rc_canvas->top + (int)roundf(py * g_zoom);

        if (direct_dots) {
            int y0 = sy - half_l; if (y0 < TOOLBAR_HEIGHT) y0 = TOOLBAR_HEIGHT;
            int y1 = sy + half_r; if (y1 > g_active_scene_h) y1 = g_active_scene_h;
            int x0 = sx - half_l; if (x0 < 0) x0 = 0;
            int x1 = sx + half_r; if (x1 > g_active_scene_w) x1 = g_active_scene_w;
            if (d <= 2) {
                for (int yy = y0; yy < y1; ++yy) {
                    uint32_t *drow = g_active_scene_bits + (size_t)yy * (size_t)g_active_scene_w;
                    for (int xx = x0; xx < x1; ++xx) drow[xx] = dot_bgra;
                }
            } else {
                for (int yy = y0; yy < y1; ++yy) {
                    float dyf = (float)(yy - sy) - cx_off;
                    float dy2 = dyf * dyf;
                    uint32_t *drow = g_active_scene_bits + (size_t)yy * (size_t)g_active_scene_w;
                    for (int xx = x0; xx < x1; ++xx) {
                        float dxf = (float)(xx - sx) - cx_off;
                        if (dxf * dxf + dy2 <= r_sq) drow[xx] = dot_bgra;
                    }
                }
            }
        } else {
            Ellipse(hdc, sx - half_l, sy - half_l, sx + half_r, sy + half_r);
        }

        if (s >= s_end) break;
        s += spacing;
        if (s > s_end && (s - spacing) < s_end - (spacing * 0.4)) {
            s = s_end;
        }
    }

    if (!direct_dots) {
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(dot_br);
        DeleteObject(dot_pen);
    }
}

/* Helper to evaluate screen point at arc-length s */
static bool get_curve_screen_point_at_s(BezierPath *bp, const RECT *rc_canvas, double s, POINT *out_pt) {
    if (!bp || !rc_canvas || !out_pt) return false;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || !c->S || !c->x || !c->y) return false;
    if (s <= 0.0) {
        out_pt->x = rc_canvas->left + (int)roundf(c->x[0] * g_zoom);
        out_pt->y = rc_canvas->top + (int)roundf(c->y[0] * g_zoom);
        return true;
    }
    if (s >= c->total_length) {
        out_pt->x = rc_canvas->left + (int)roundf(c->x[c->count - 1] * g_zoom);
        out_pt->y = rc_canvas->top + (int)roundf(c->y[c->count - 1] * g_zoom);
        return true;
    }
    int i = path_cache_find_idx(c, s);
    double t = (c->S[i + 1] > c->S[i]) ? (s - c->S[i]) / (c->S[i + 1] - c->S[i]) : 0.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    float wx = (float)((1.0 - t) * c->x[i] + t * c->x[i + 1]);
    float wy = (float)((1.0 - t) * c->y[i] + t * c->y[i + 1]);
    out_pt->x = rc_canvas->left + (int)roundf(wx * g_zoom);
    out_pt->y = rc_canvas->top + (int)roundf(wy * g_zoom);
    return true;
}

/* Helper to render semi-transparent outer stroke (halo) around curve trajectory for Clamping/Loose */
static void draw_curve_span_halo(HDC hdc, BezierPath *bp, const RECT *rc_canvas, double s_start, double s_end, COLORREF halo_col, float opacity, int halo_width) {
    if (!bp || s_start >= s_end || opacity <= 0.005f) return;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || !c->S || !c->x || !c->y) return;

    /* Start vertex */
    int i0 = path_cache_find_idx(c, s_start);
    double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s_start - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
    if (t0 < 0.0) t0 = 0.0;
    if (t0 > 1.0) t0 = 1.0;
    float start_x = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
    float start_y = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);

    int sx = rc_canvas->left + (int)roundf(start_x * g_zoom);
    int sy = rc_canvas->top + (int)roundf(start_y * g_zoom);

    int max_pts = (c->count - i0) + 8;
    if (max_pts < 32) max_pts = 32;
    POINT stack_pts[512];
    POINT *pts = (max_pts <= 512) ? stack_pts : (POINT *)malloc(max_pts * sizeof(POINT));
    if (!pts) return;

    int n_pts = 0;
    pts[n_pts].x = sx;
    pts[n_pts].y = sy;
    n_pts++;

    int min_x = sx, max_x = sx;
    int min_y = sy, max_y = sy;

    /* Intermediate vertices */
    for (int i = i0 + 1; i < c->count; ++i) {
        if (c->S[i] >= s_end) break;
        int vx = rc_canvas->left + (int)roundf(c->x[i] * g_zoom);
        int vy = rc_canvas->top + (int)roundf(c->y[i] * g_zoom);
        pts[n_pts].x = vx;
        pts[n_pts].y = vy;
        n_pts++;
        if (vx < min_x) min_x = vx;
        if (vx > max_x) max_x = vx;
        if (vy < min_y) min_y = vy;
        if (vy > max_y) max_y = vy;
    }

    /* End vertex */
    int i1 = path_cache_find_idx(c, s_end);
    double t1 = (c->S[i1 + 1] > c->S[i1]) ? (s_end - c->S[i1]) / (c->S[i1 + 1] - c->S[i1]) : 0.0;
    if (t1 < 0.0) t1 = 0.0;
    if (t1 > 1.0) t1 = 1.0;
    float end_x = (float)((1.0 - t1) * c->x[i1] + t1 * c->x[i1 + 1]);
    float end_y = (float)((1.0 - t1) * c->y[i1] + t1 * c->y[i1 + 1]);

    int ex = rc_canvas->left + (int)roundf(end_x * g_zoom);
    int ey = rc_canvas->top + (int)roundf(end_y * g_zoom);
    pts[n_pts].x = ex;
    pts[n_pts].y = ey;
    n_pts++;
    if (ex < min_x) min_x = ex;
    if (ex > max_x) max_x = ex;
    if (ey < min_y) min_y = ey;
    if (ey > max_y) max_y = ey;

    if (n_pts < 2) {
        if (pts != stack_pts) free(pts);
        return;
    }

    /* Bounding box with margin for halo width */
    int margin = halo_width + 4;
    int bb_l = min_x - margin;
    int bb_t = min_y - margin;
    int bb_r = max_x + margin;
    int bb_b = max_y + margin;

    int w = bb_r - bb_l;
    int h = bb_b - bb_t;

    if (w <= 0 || h <= 0) {
        if (pts != stack_pts) free(pts);
        return;
    }

    /* Clip against canvas bounds and HDC viewport */
    int clip_l = (bb_l < rc_canvas->left) ? rc_canvas->left : bb_l;
    int clip_t = (bb_t < rc_canvas->top) ? rc_canvas->top : bb_t;
    int clip_r = (bb_r > rc_canvas->right) ? rc_canvas->right : bb_r;
    int clip_b = (bb_b > rc_canvas->bottom) ? rc_canvas->bottom : bb_b;

    RECT rc_hdc_clip;
    if (GetClipBox(hdc, &rc_hdc_clip) != ERROR) {
        if (clip_l < rc_hdc_clip.left)   clip_l = rc_hdc_clip.left;
        if (clip_t < rc_hdc_clip.top)    clip_t = rc_hdc_clip.top;
        if (clip_r > rc_hdc_clip.right)  clip_r = rc_hdc_clip.right;
        if (clip_b > rc_hdc_clip.bottom) clip_b = rc_hdc_clip.bottom;
    }

    int cw = clip_r - clip_l;
    int ch = clip_b - clip_t;
    if (cw <= 0 || ch <= 0) {
        if (pts != stack_pts) free(pts);
        return;
    }

    /* Static reusable 32-bit DIB section sized to clipped region */
    static HDC s_halo_dc = NULL;
    static HBITMAP s_halo_hbm = NULL;
    static HBITMAP s_halo_old_bm = NULL;
    static uint32_t *s_halo_bits = NULL;
    static int s_halo_cap_w = 0, s_halo_cap_h = 0;

    if (cw > s_halo_cap_w || ch > s_halo_cap_h || !s_halo_dc) {
        if (s_halo_dc && s_halo_old_bm) {
            SelectObject(s_halo_dc, s_halo_old_bm);
            s_halo_old_bm = NULL;
        }
        if (s_halo_dc) {
            DeleteDC(s_halo_dc);
            s_halo_dc = NULL;
        }
        if (s_halo_hbm) {
            DeleteObject(s_halo_hbm);
            s_halo_hbm = NULL;
            s_halo_bits = NULL;
        }

        int new_w = (cw + 128 > s_halo_cap_w) ? (cw + 128) : s_halo_cap_w;
        int new_h = (ch + 128 > s_halo_cap_h) ? (ch + 128) : s_halo_cap_h;
        if (new_w < 256) new_w = 256;
        if (new_h < 256) new_h = 256;

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = new_w;
        bmi.bmiHeader.biHeight = -new_h; /* top-down */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        s_halo_dc = CreateCompatibleDC(NULL);
        if (s_halo_dc) {
            s_halo_hbm = CreateDIBSection(s_halo_dc, &bmi, DIB_RGB_COLORS, (void**)&s_halo_bits, NULL, 0);
            if (s_halo_hbm && s_halo_bits) {
                s_halo_old_bm = (HBITMAP)SelectObject(s_halo_dc, s_halo_hbm);
                s_halo_cap_w = new_w;
                s_halo_cap_h = new_h;
            } else {
                if (s_halo_hbm) DeleteObject(s_halo_hbm);
                DeleteDC(s_halo_dc);
                s_halo_dc = NULL;
                s_halo_hbm = NULL;
                s_halo_bits = NULL;
                s_halo_cap_w = 0;
                s_halo_cap_h = 0;
            }
        }
    }

    if (s_halo_dc && s_halo_bits && s_halo_cap_w >= cw && s_halo_cap_h >= ch) {
        /* Clear working sub-rectangle to 0 (fully transparent) */
        for (int y = 0; y < ch; ++y) {
            memset(s_halo_bits + y * s_halo_cap_w, 0, cw * sizeof(uint32_t));
        }

        /* Offset points to local clipped DIB coordinates */
        for (int i = 0; i < n_pts; ++i) {
            pts[i].x -= clip_l;
            pts[i].y -= clip_t;
        }

        /* Draw thick stroke into the DIB */
        HPEN h_pen = CreatePen(PS_SOLID, halo_width, RGB(255, 255, 255));
        HPEN old_pen = (HPEN)SelectObject(s_halo_dc, h_pen);
        Polyline(s_halo_dc, pts, n_pts);
        SelectObject(s_halo_dc, old_pen);
        DeleteObject(h_pen);

        /* Convert drawn pixels into premultiplied alpha with exact opacity */
        float clamped_op = fminf(1.0f, fmaxf(0.0f, opacity));
        BYTE a = (BYTE)roundf(clamped_op * 255.0f);
        if (a > 0) {
            DWORD hr = GetRValue(halo_col);
            DWORD hg = GetGValue(halo_col);
            DWORD hb = GetBValue(halo_col);
            if (hdc == g_active_scene_dc && g_active_scene_bits != NULL && g_active_scene_w > 0 && g_active_scene_h > 0) {
                scene_flush_gdi_if_needed();
                uint32_t inv_a = 255u - (uint32_t)a;
                uint32_t sr_a = hr * (uint32_t)a;
                uint32_t sg_a = hg * (uint32_t)a;
                uint32_t sb_a = hb * (uint32_t)a;
                int x_beg = (clip_l < 0) ? -clip_l : 0;
                int x_end = (clip_l + cw > g_active_scene_w) ? (g_active_scene_w - clip_l) : cw;
                if (x_beg < x_end) {
                    for (int y = 0; y < ch; ++y) {
                        int sy = clip_t + y;
                        if (sy < TOOLBAR_HEIGHT || sy >= g_active_scene_h) continue;
                        const uint32_t *hrow = s_halo_bits + (size_t)y * (size_t)s_halo_cap_w;
                        uint32_t *drow = g_active_scene_bits + (size_t)sy * (size_t)g_active_scene_w + clip_l;
                        for (int x = x_beg; x < x_end; ++x) {
                            if (hrow[x] != 0) {
                                uint32_t dpx = drow[x];
                                uint32_t tr = sr_a + ((dpx >> 16) & 0xFFu) * inv_a + 128u;
                                uint32_t tg = sg_a + ((dpx >> 8)  & 0xFFu) * inv_a + 128u;
                                uint32_t tb = sb_a + (dpx & 0xFFu)         * inv_a + 128u;
                                uint32_t or_c = (tr + (tr >> 8)) >> 8;
                                uint32_t og_c = (tg + (tg >> 8)) >> 8;
                                uint32_t ob_c = (tb + (tb >> 8)) >> 8;
                                drow[x] = 0xFF000000u | (or_c << 16) | (og_c << 8) | ob_c;
                            }
                        }
                    }
                }
            } else {
                DWORD pr = (hr * a) / 255;
                DWORD pg = (hg * a) / 255;
                DWORD pb = (hb * a) / 255;
                DWORD premult_px = ((DWORD)a << 24) | (pr << 16) | (pg << 8) | pb;

                for (int y = 0; y < ch; ++y) {
                    uint32_t *row = s_halo_bits + y * s_halo_cap_w;
                    for (int x = 0; x < cw; ++x) {
                        if (row[x] != 0) {
                            row[x] = premult_px;
                        }
                    }
                }

                BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                GdiAlphaBlend(hdc, clip_l, clip_t, cw, ch, s_halo_dc, 0, 0, cw, ch, bf);
            }
        }
    }

    if (pts != stack_pts) free(pts);
}

/* Render teleport portal span: jump bridge with specified color (overrides priority & tunnel) */
static void draw_curve_span_teleport(HDC hdc, BezierPath *bp, const RECT *rc_canvas, double s_start, double s_end, int pen_width, COLORREF tp_col) {
    if (!bp || s_start >= s_end) return;

    HPEN tp_pen = CreatePen(PS_SOLID, pen_width + 1, tp_col);
    draw_curve_span_arc(hdc, bp, rc_canvas, s_start, s_end, tp_pen);
    DeleteObject(tp_pen);
}

/* Render full trajectory partitioned by attribute spans:
 * - Tunnel (Unhittable): Genuine Dotted Line (titik-titik)
 * - Hittable: Solid Line
 * - Priority: Base full color (0=Yellow, 1=Light Green, 2=Dark Green, 3=Light Blue, 4=Dark Blue, 5=Light Violet, 6=Deep Purple)
 * - Clamping (cl < 0): Red outer stroke with opacity 0% to 100% (-cl)
 * - Loose (cl > 0): White outer stroke with opacity 0% to 100% (cl)
 * - Infinity (cl = +1): Solid Pure White overriding priority & tunnel
 */
static void render_path_trajectory_with_spans(HDC hdc, BezierPath *bp, const RECT *rc_canvas, COLORREF curve_col, int pen_width, int select_state) {
    if (!bp || bp->node_count < 2) return;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || c->total_length <= 0.0) return;

    /* If no active spans exist, render base solid line directly */
    bool has_active_spans = false;
    if (c->baked_spans && c->baked_span_count > 0) {
        for (int i = 0; i < c->baked_span_count; ++i) {
            if (c->baked_spans[i].active) {
                has_active_spans = true;
                break;
            }
        }
    }

    if (!has_active_spans) {
        HPEN base_pen = CreatePen(PS_SOLID, pen_width, curve_col);
        draw_curve_span_arc(hdc, bp, rc_canvas, 0.0, c->total_length, base_pen);
        DeleteObject(base_pen);
        return;
    }

    /* Collect all boundary points along the arc */
    int max_bounds = (int)c->baked_span_count * 2 + 4;
    if (max_bounds < 128) max_bounds = 128;
    double *boundaries = (double*)malloc(max_bounds * sizeof(double));
    if (!boundaries) return;
    int b_count = 0;
    boundaries[b_count++] = 0.0;
    boundaries[b_count++] = c->total_length;

    for (int i = 0; i < c->baked_span_count; ++i) {
        const BakedSpan *b = &c->baked_spans[i];
        if (!b->active) continue;
        double sc = fmax(0.0, fmin(c->total_length, b->s_c));
        double sd = fmax(0.0, fmin(c->total_length, b->s_d));
        if (sd > sc) {
            boundaries[b_count++] = sc;
            boundaries[b_count++] = sd;
        }
    }

    /* Sort boundaries ascending */
    for (int i = 0; i < b_count - 1; ++i) {
        for (int j = i + 1; j < b_count; ++j) {
            if (boundaries[j] < boundaries[i]) {
                double tmp = boundaries[i];
                boundaries[i] = boundaries[j];
                boundaries[j] = tmp;
            }
        }
    }

    /* Deduplicate boundaries closer than 0.1 px */
    int unique_count = 0;
    for (int i = 0; i < b_count; ++i) {
        if (unique_count == 0 || (boundaries[i] - boundaries[unique_count - 1]) > 0.1) {
            boundaries[unique_count++] = boundaries[i];
        }
    }

    /* PASS 1: Render Outer Strokes (Halos for Clamp and Loose) */
    for (int i = 0; i < unique_count - 1; ++i) {
        double s_a = boundaries[i];
        double s_b = boundaries[i + 1];
        if (s_b - s_a < 0.1) continue;

        double s_mid = (s_a + s_b) * 0.5;
        uint8_t tun = 0, prio = 0;
        float cl = 0.0f;
        bezier_path_cache_attrs_ex(c, s_mid, &tun, &prio, &cl);

        /* Teleport spans (Infinity) turn completely solid white in Pass 2 */
        if (cl >= 0.995f) continue;

        int seg_pen_width = get_priority_pen_width(pen_width, prio);
        int halo_extra = (select_state == 2) ? 4 : ((select_state == 1) ? 3 : 2);
        int halo_width = seg_pen_width + halo_extra;
        float state_op_scale = (select_state == 2) ? 1.0f : ((select_state == 1) ? 0.65f : 0.35f);

        if (cl < -0.005f) {
            /* Clamping: Active = Vibrant Red, Selected = Warm Red, Unselected = Muted Dusty Red */
            COLORREF clamp_col = (select_state == 2) ? RGB(255, 30, 30)
                               : ((select_state == 1) ? RGB(205, 55, 55) : RGB(155, 65, 68));
            float op = fminf(1.0f, -cl) * state_op_scale;
            draw_curve_span_halo(hdc, bp, rc_canvas, s_a, s_b, clamp_col, op, halo_width);
        } else if (cl > 0.005f) {
            /* Loose: Active = Pure White, Selected = Soft White, Unselected = Muted Silver-Gray */
            COLORREF loose_col = (select_state == 2) ? RGB(255, 255, 255)
                               : ((select_state == 1) ? RGB(215, 215, 222) : RGB(165, 172, 184));
            float op = fminf(1.0f, cl) * state_op_scale;
            draw_curve_span_halo(hdc, bp, rc_canvas, s_a, s_b, loose_col, op, halo_width);
        }
    }

    /* PASS 2: Render Core Lines (Priority + Tunnel style, or Infinity Teleport) */
    for (int i = 0; i < unique_count - 1; ++i) {
        double s_a = boundaries[i];
        double s_b = boundaries[i + 1];
        if (s_b - s_a < 0.1) continue;

        double s_mid = (s_a + s_b) * 0.5;
        uint8_t tun = 0, prio = 0;
        float cl = 0.0f;
        bezier_path_cache_attrs_ex(c, s_mid, &tun, &prio, &cl);

        int seg_pen_width = get_priority_pen_width(pen_width, prio);

        if (cl >= 0.995f) {
            /* Teleport Jump (Infinity): Active = Pure White, Selected/Unselected = Muted Tone */
            COLORREF tp_col = (select_state == 2) ? RGB(255, 255, 255)
                            : ((select_state == 1) ? RGB(205, 210, 218)
                            : ((g_current_theme == THEME_DARK) ? RGB(155, 162, 172) : RGB(175, 180, 190)));
            draw_curve_span_teleport(hdc, bp, rc_canvas, s_a, s_b, seg_pen_width, tp_col);
        } else {
            /* Core Line: Displays Priority mixed color */
            COLORREF seg_col = get_priority_mixed_color(curve_col, prio);

            if (tun == 1) {
                /* Tunnel (Unhittable): Genuine Dotted Points */
                draw_curve_span_dots(hdc, bp, rc_canvas, s_a, s_b, seg_col, seg_pen_width);
            } else {
                /* Hittable Track: Solid Line */
                HPEN seg_pen = CreatePen(PS_SOLID, seg_pen_width, seg_col);
                draw_curve_span_arc(hdc, bp, rc_canvas, s_a, s_b, seg_pen);
                DeleteObject(seg_pen);
            }
        }
    }

    /* PASS 3: Render Portal Rings strictly at the true entrance and exit of each active teleport span */
    COLORREF ring_fill = (select_state == 2) ? RGB(255, 255, 255)
                       : ((select_state == 1) ? RGB(205, 210, 218) : RGB(150, 156, 166));
    COLORREF ring_bdr  = (select_state == 2) ? RGB(180, 180, 180)
                       : ((select_state == 1) ? RGB(140, 145, 155) : RGB(100, 106, 116));
    int r = (select_state == 2) ? 4 : 3;

    for (int i = 0; i < c->baked_span_count; ++i) {
        const BakedSpan *b = &c->baked_spans[i];
        if (b->active && b->has_clamp && b->clamp_val >= 0.995f) {
            POINT pa, pb;
            if (get_curve_screen_point_at_s(bp, rc_canvas, b->s_c, &pa) &&
                get_curve_screen_point_at_s(bp, rc_canvas, b->s_d, &pb)) {
                HBRUSH port_br = CreateSolidBrush(ring_fill);
                HPEN port_pen = CreatePen(PS_SOLID, 1, ring_bdr);
                HBRUSH old_br = (HBRUSH)SelectObject(hdc, port_br);
                HPEN old_pen = (HPEN)SelectObject(hdc, port_pen);
                Ellipse(hdc, pa.x - r, pa.y - r, pa.x + r + 1, pa.y + r + 1);
                Ellipse(hdc, pb.x - r, pb.y - r, pb.x + r + 1, pb.y + r + 1);
                SelectObject(hdc, old_br);
                SelectObject(hdc, old_pen);
                DeleteObject(port_br);
                DeleteObject(port_pen);
            }
        }
    }

    free(boundaries);
}

/* Helper to render genuine translucent outer halo stroke around directional arrow with GdiAlphaBlend */
static void draw_arrow_halo_alpha(HDC hdc, const POINT *pts, int n_pts, bool is_filled, COLORREF halo_col, float opacity, int pen_w) {
    if (opacity <= 0.005f || n_pts < 3) return;

    int min_x = pts[0].x, max_x = pts[0].x;
    int min_y = pts[0].y, max_y = pts[0].y;
    for (int i = 1; i < n_pts; ++i) {
        if (pts[i].x < min_x) min_x = pts[i].x;
        if (pts[i].x > max_x) max_x = pts[i].x;
        if (pts[i].y < min_y) min_y = pts[i].y;
        if (pts[i].y > max_y) max_y = pts[i].y;
    }
    int margin = pen_w + 4;
    int bb_l = min_x - margin;
    int bb_t = min_y - margin;
    int bb_r = max_x + margin;
    int bb_b = max_y + margin;
    int w = bb_r - bb_l;
    int h = bb_b - bb_t;
    if (w <= 0 || h <= 0) return;

    static HDC s_arr_dc = NULL;
    static HBITMAP s_arr_hbm = NULL;
    static HBITMAP s_arr_old_bm = NULL;
    static uint32_t *s_arr_bits = NULL;
    static int s_arr_cap = 0;

    int need_dim = (w > h) ? w : h;
    if (need_dim < 64) need_dim = 64;

    if (!s_arr_dc || need_dim > s_arr_cap) {
        if (s_arr_dc && s_arr_old_bm) {
            SelectObject(s_arr_dc, s_arr_old_bm);
            s_arr_old_bm = NULL;
        }
        if (s_arr_dc) DeleteDC(s_arr_dc);
        if (s_arr_hbm) DeleteObject(s_arr_hbm);

        s_arr_cap = (need_dim + 63) & ~63;
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = s_arr_cap;
        bmi.bmiHeader.biHeight = -s_arr_cap; /* top-down */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        s_arr_dc = CreateCompatibleDC(NULL);
        s_arr_hbm = CreateDIBSection(s_arr_dc, &bmi, DIB_RGB_COLORS, (void**)&s_arr_bits, NULL, 0);
        if (s_arr_dc && s_arr_hbm && s_arr_bits) {
            s_arr_old_bm = (HBITMAP)SelectObject(s_arr_dc, s_arr_hbm);
        }
    }

    if (!s_arr_dc || !s_arr_bits || s_arr_cap < w || s_arr_cap < h) return;

    /* Clear working area to 0 (fully transparent) */
    for (int y = 0; y < h; ++y) {
        memset(s_arr_bits + y * s_arr_cap, 0, w * sizeof(uint32_t));
    }

    /* Local points */
    POINT local_pts[4];
    for (int i = 0; i < n_pts; ++i) {
        local_pts[i].x = pts[i].x - bb_l;
        local_pts[i].y = pts[i].y - bb_t;
    }

    HPEN h_pen = CreatePen(PS_SOLID, pen_w, RGB(255, 255, 255));
    HPEN old_pen = (HPEN)SelectObject(s_arr_dc, h_pen);
    if (is_filled) {
        HBRUSH h_br = CreateSolidBrush(RGB(255, 255, 255));
        HBRUSH old_br = (HBRUSH)SelectObject(s_arr_dc, h_br);
        Polygon(s_arr_dc, local_pts, n_pts);
        SelectObject(s_arr_dc, old_br);
        DeleteObject(h_br);
    } else {
        Polyline(s_arr_dc, local_pts, n_pts);
    }
    SelectObject(s_arr_dc, old_pen);
    DeleteObject(h_pen);

    /* Premultiply alpha with exact opacity (transparency: 0% = invisible, 100% = full color) */
    float clamped_op = fminf(1.0f, fmaxf(0.0f, opacity));
    BYTE a = (BYTE)roundf(clamped_op * 255.0f);
    if (a > 0) {
        DWORD hr = GetRValue(halo_col);
        DWORD hg = GetGValue(halo_col);
        DWORD hb = GetBValue(halo_col);
        DWORD pr = (hr * a) / 255;
        DWORD pg = (hg * a) / 255;
        DWORD pb = (hb * a) / 255;
        DWORD premult = ((DWORD)a << 24) | (pr << 16) | (pg << 8) | pb;

        for (int y = 0; y < h; ++y) {
            uint32_t *row = s_arr_bits + y * s_arr_cap;
            for (int x = 0; x < w; ++x) {
                if (row[x] != 0) {
                    row[x] = premult;
                }
            }
        }

        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        GdiAlphaBlend(hdc, bb_l, bb_t, w, h, s_arr_dc, 0, 0, w, h, bf);
    }
}

/* Helper to render sharp directional chevron arrows along the curve trajectory:
 * - Hittable: Filled triangle
 * - Unhittable (Tunnel): Open V-shaped chevron line
 * - Teleport (Infinity): Pure White Double-V Arrow (>>)
 * - Clamp/Loose: Translucent outer halo stroke on arrow matching curve halo exactly
 * - Priority >= 10: Scaled size and stroke thickness
 */
static void draw_curve_directional_arrows(HDC hdc, BezierPath *bp, const RECT *rc_canvas, COLORREF arrow_col, int select_state) {
    if (!bp || bp->node_count < 2) return;
    if (bp->cache.is_dirty) path_cache_update(bp);
    const PathCache *c = &bp->cache;
    if (c->count < 2 || c->total_length < 25.0 || !c->S || !c->x || !c->y) return;
    if (!isfinite(c->total_length) || c->total_length > 100000.0) return;

    double arrow_spacing = 65.0; /* px arc-length interval */
    double s = 35.0;
    int max_arrows = 1000;
    int i0 = path_cache_find_idx(c, s);

    HPEN     cached_pen     = NULL;
    COLORREF cached_pen_col = 0;
    int      cached_pen_w   = -1;
    HBRUSH   cached_br      = NULL;
    COLORREF cached_br_col  = 0;
    HPEN     orig_pen       = (HPEN)GetCurrentObject(hdc, OBJ_PEN);
    HBRUSH   orig_br        = (HBRUSH)GetCurrentObject(hdc, OBJ_BRUSH);

    while (s < c->total_length - 20.0 && --max_arrows >= 0) {
        while (i0 < c->count - 2 && c->S[i0 + 1] < s) i0++;
        double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
        if (t0 < 0.0) t0 = 0.0;
        if (t0 > 1.0) t0 = 1.0;
        float px = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
        float py = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);

        double s_fwd = s + 3.0;
        int i1 = i0;
        while (i1 < c->count - 2 && c->S[i1 + 1] < s_fwd) i1++;
        double t1 = (c->S[i1 + 1] > c->S[i1]) ? (s_fwd - c->S[i1]) / (c->S[i1 + 1] - c->S[i1]) : 0.0;
        if (t1 < 0.0) t1 = 0.0;
        if (t1 > 1.0) t1 = 1.0;
        float fx = (float)((1.0 - t1) * c->x[i1] + t1 * c->x[i1 + 1]);
        float fy = (float)((1.0 - t1) * c->y[i1] + t1 * c->y[i1 + 1]);

        float dx = fx - px;
        float dy = fy - py;
        float len = hypotf(dx, dy);
        if (len > 1e-4f) {
            float tx = dx / len;
            float ty = dy / len;
            float nx = -ty;
            float ny = tx;

            float scx = (float)rc_canvas->left + px * g_zoom;
            float scy = (float)rc_canvas->top + py * g_zoom;

            uint8_t tun = 0, prio = 0;
            float cl = 0.0f;
            bezier_path_cache_attrs_ex(c, s, &tun, &prio, &cl);

            /* Scale arrow size and stroke thickness with priority cycle */
            int cycle = prio / 10;
            float tip_len = 6.0f + 2.0f * (float)cycle;
            float wing_w  = 4.5f + 1.5f * (float)cycle;
            int arrow_pen_w = 2 + cycle;

            if (cl >= 0.995f) {
                /* Teleport Mode (Infinity): Pure White Double-V Chevron Arrow (>>) */
                /* Spacious gap so the two chevrons are distinctly separated (>  >) */
                float gap = 14.0f + 4.0f * (float)cycle;

                /* Front V chevron */
                float f_cx = scx + tx * (gap * 0.5f);
                float f_cy = scy + ty * (gap * 0.5f);
                POINT f_pts[3];
                f_pts[0].x = (LONG)roundf(f_cx - tx * tip_len + nx * wing_w);
                f_pts[0].y = (LONG)roundf(f_cy - ty * tip_len + ny * wing_w);
                f_pts[1].x = (LONG)roundf(f_cx + tx * tip_len);
                f_pts[1].y = (LONG)roundf(f_cy + ty * tip_len);
                f_pts[2].x = (LONG)roundf(f_cx - tx * tip_len - nx * wing_w);
                f_pts[2].y = (LONG)roundf(f_cy - ty * tip_len - ny * wing_w);

                /* Rear V chevron */
                float r_cx = scx - tx * (gap * 0.5f);
                float r_cy = scy - ty * (gap * 0.5f);
                POINT r_pts[3];
                r_pts[0].x = (LONG)roundf(r_cx - tx * tip_len + nx * wing_w);
                r_pts[0].y = (LONG)roundf(r_cy - ty * tip_len + ny * wing_w);
                r_pts[1].x = (LONG)roundf(r_cx + tx * tip_len);
                r_pts[1].y = (LONG)roundf(r_cy + ty * tip_len);
                r_pts[2].x = (LONG)roundf(r_cx - tx * tip_len - nx * wing_w);
                r_pts[2].y = (LONG)roundf(r_cy - ty * tip_len - ny * wing_w);

                COLORREF tp_col = (select_state == 2) ? RGB(255, 255, 255)
                                : ((select_state == 1) ? RGB(205, 210, 218)
                                : ((g_current_theme == THEME_DARK) ? RGB(155, 162, 172) : RGB(175, 180, 190)));
                if (!cached_pen || cached_pen_w != arrow_pen_w || cached_pen_col != tp_col) {
                    SelectObject(hdc, orig_pen);
                    if (cached_pen) DeleteObject(cached_pen);
                    cached_pen = CreatePen(PS_SOLID, arrow_pen_w, tp_col);
                    cached_pen_w = arrow_pen_w;
                    cached_pen_col = tp_col;
                }
                SelectObject(hdc, cached_pen);
                Polyline(hdc, f_pts, 3);
                Polyline(hdc, r_pts, 3);
            } else {
                POINT pts[3];
                pts[0].x = (LONG)roundf(scx + tx * tip_len);
                pts[0].y = (LONG)roundf(scy + ty * tip_len);
                pts[1].x = (LONG)roundf(scx - tx * tip_len + nx * wing_w);
                pts[1].y = (LONG)roundf(scy - ty * tip_len + ny * wing_w);
                pts[2].x = (LONG)roundf(scx - tx * tip_len - nx * wing_w);
                pts[2].y = (LONG)roundf(scy - ty * tip_len - ny * wing_w);

                COLORREF cur_arrow_col = get_priority_mixed_color(arrow_col, prio);

                /* Translucent outer stroke for Clamping (Red) / Loose (White), dimmed with select_state */
                bool has_halo = (cl < -0.005f || cl > 0.005f);
                float state_op_scale = (select_state == 2) ? 1.0f : ((select_state == 1) ? 0.65f : 0.35f);
                COLORREF clamp_halo = (select_state == 2) ? RGB(255, 30, 30)
                                    : ((select_state == 1) ? RGB(205, 55, 55) : RGB(155, 65, 68));
                COLORREF loose_halo = (select_state == 2) ? RGB(255, 255, 255)
                                    : ((select_state == 1) ? RGB(215, 215, 222) : RGB(165, 172, 184));
                COLORREF halo_col = (cl < -0.005f) ? clamp_halo : loose_halo;
                float halo_op = has_halo ? (fminf(1.0f, fabsf(cl)) * state_op_scale) : 0.0f;

                if (tun == 1) {
                    /* Unhittable (Tunnel): Open V-shaped line arrow */
                    POINT v_pts[3] = { pts[1], pts[0], pts[2] };
                    if (has_halo) {
                        draw_arrow_halo_alpha(hdc, v_pts, 3, false, halo_col, halo_op, arrow_pen_w + 4);
                    }
                    if (!cached_pen || cached_pen_w != arrow_pen_w || cached_pen_col != cur_arrow_col) {
                        SelectObject(hdc, orig_pen);
                        if (cached_pen) DeleteObject(cached_pen);
                        cached_pen = CreatePen(PS_SOLID, arrow_pen_w, cur_arrow_col);
                        cached_pen_w = arrow_pen_w;
                        cached_pen_col = cur_arrow_col;
                    }
                    SelectObject(hdc, cached_pen);
                    Polyline(hdc, v_pts, 3);
                } else {
                    /* Hittable: Filled triangular arrow */
                    if (has_halo) {
                        draw_arrow_halo_alpha(hdc, pts, 3, true, halo_col, halo_op, 4 + cycle * 2);
                    }
                    int want_pw = 1 + cycle;
                    if (!cached_pen || cached_pen_w != want_pw || cached_pen_col != cur_arrow_col) {
                        SelectObject(hdc, orig_pen);
                        if (cached_pen) DeleteObject(cached_pen);
                        cached_pen = CreatePen(PS_SOLID, want_pw, cur_arrow_col);
                        cached_pen_w = want_pw;
                        cached_pen_col = cur_arrow_col;
                    }
                    if (!cached_br || cached_br_col != cur_arrow_col) {
                        SelectObject(hdc, orig_br);
                        if (cached_br) DeleteObject(cached_br);
                        cached_br = CreateSolidBrush(cur_arrow_col);
                        cached_br_col = cur_arrow_col;
                    }
                    SelectObject(hdc, cached_pen);
                    SelectObject(hdc, cached_br);
                    Polygon(hdc, pts, 3);
                }
            }
        }

        s += arrow_spacing;
    }

    SelectObject(hdc, orig_br);
    SelectObject(hdc, orig_pen);
    if (cached_pen) DeleteObject(cached_pen);
    if (cached_br)  DeleteObject(cached_br);
}

static bool s_rendering_thumbnail = false;
static const char *s_thumbnail_variant_id = NULL;

/* Pixel-by-pixel spatial Cutout Alpha Masking ("IMAGE DENGAN IMAGE") with integer LUT & clipped bounds */
static void apply_cutout_mask_to_buffer(
    uint32_t *bits, int stride, int bw, int bh,
    float canv_cx, float canv_cy,
    int prio,
    int mask_xml_order
) {
    if (!bits || bw <= 0 || bh <= 0) return;
    if (!s_rendering_thumbnail && !g_show_cutout) return;

    static uint8_t s_cutout_mask255[256];
    static bool s_mask255_init = false;
    if (!s_mask255_init) {
        for (int lum = 0; lum < 256; ++lum) {
            if (lum <= 15) s_cutout_mask255[lum] = 0;
            else if (lum >= 240) s_cutout_mask255[lum] = 255;
            else s_cutout_mask255[lum] = (uint8_t)(((lum - 15) * 255 + 112) / 225);
        }
        s_mask255_init = true;
    }

    float cx_dst = (float)bw * 0.5f;
    float cy_dst = (float)bh * 0.5f;
    float ball_left   = canv_cx - cx_dst;
    float ball_right  = canv_cx + cx_dst;
    float ball_top    = canv_cy - cy_dst;
    float ball_bottom = canv_cy + cy_dst;

    for (int c = 0; c < g_cutout_count; ++c) {
        LevelCutout *co = &g_cutouts[c];
        if (s_rendering_thumbnail
                ? !zupather_match_when(co->when_expr, s_thumbnail_variant_id ? s_thumbnail_variant_id : "")
                : !zupather_should_render_when(co->when_expr)) {
            continue;
        }
        int co_pri = overlay_effective_pri(co->pri);

        if (mask_xml_order < 0) {
            int eff_prio = (prio >= 0 && prio <= 99) ? prio : 0;
            if (eff_prio >= co_pri) {
                continue;
            }
        } else {
            int eff_prio = overlay_effective_pri(prio);
            if (co_pri < eff_prio) {
                continue;
            }
            if (co_pri == eff_prio && co->xml_order <= mask_xml_order) {
                continue;
            }
        }

        int cw = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
        int ch = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
        const uint32_t *c_bits = co->has_img ? (const uint32_t *)co->img.bits :
                                 (g_has_default_cutout_img ? (const uint32_t *)g_default_cutout_img.bits : NULL);
        if (cw <= 0 || ch <= 0) continue;

        float co_left   = (float)co->x;
        float co_right  = (float)co->x + (float)cw;
        float co_top    = (float)co->y;
        float co_bottom = (float)co->y + (float)ch;

        /* Bounding box overlap test */
        if (ball_right <= co_left || ball_left >= co_right ||
            ball_bottom <= co_top || ball_top >= co_bottom) {
            continue;
        }

        float org_x = ball_left - co_left;
        float org_y = ball_top  - co_top;
        int y0 = ZP_IMAX(0, (int)ceilf(-org_y));
        int y1 = ZP_IMIN(bh, (int)ceilf((float)ch - org_y));
        int x0 = ZP_IMAX(0, (int)ceilf(-org_x));
        int x1 = ZP_IMIN(bw, (int)ceilf((float)cw - org_x));
        if (x0 >= x1 || y0 >= y1) continue;

        int base_iy = (int)floorf(org_y);
        int base_ix = (int)floorf(org_x);

        /* Spatial pixel-by-pixel integer alpha masking strictly over overlap intersection */
        for (int y = y0; y < y1; ++y) {
            int iy = base_iy + y;
            if (iy < 0) iy = 0; else if (iy >= ch) iy = ch - 1;

            uint32_t *row = bits + (size_t)y * (size_t)stride;
            const uint32_t *c_row = c_bits ? (c_bits + (size_t)iy * (size_t)cw) : NULL;

            if (!c_row) {
                for (int x = x0; x < x1; ++x) row[x] = 0u;
                continue;
            }

            for (int x = x0; x < x1; ++x) {
                uint32_t px = row[x];
                if (px == 0u) continue;

                int ix = base_ix + x;
                if (ix < 0) ix = 0; else if (ix >= cw) ix = cw - 1;

                uint32_t c_px = c_row[ix];
                uint32_t c_a = c_px >> 24;
                if (c_a == 0u) continue;

                uint32_t mask255;
                if (c_a < 255u) {
                    mask255 = c_a;
                } else {
                    uint32_t c_b = c_px & 0xFFu;
                    uint32_t c_g = (c_px >> 8) & 0xFFu;
                    uint32_t c_r = (c_px >> 16) & 0xFFu;
                    uint32_t lum = (c_r * 77u + c_g * 150u + c_b * 29u) >> 8;
                    mask255 = s_cutout_mask255[lum];
                }

                if (mask255 <= 1u) continue;
                if (mask255 >= 254u) {
                    row[x] = 0u;
                } else {
                    uint32_t inv = 255u - mask255;
                    uint32_t a = ((((px >> 24) & 0xFFu) * inv + 128u) * 257u) >> 16;
                    uint32_t r = ((((px >> 16) & 0xFFu) * inv + 128u) * 257u) >> 16;
                    uint32_t g = ((((px >> 8) & 0xFFu) * inv + 128u) * 257u) >> 16;
                    uint32_t b = (((px & 0xFFu) * inv + 128u) * 257u) >> 16;
                    row[x] = (a << 24) | (r << 16) | (g << 8) | b;
                }
            }
        }
    }
}

/* 16:16 fixed-point software rotation & blitting for 32-bit PBGRA images (Balls & Skulls) */
static void draw_rotated_image_fast_cel(
    HDC dest_dc,
    const CanvasImage *img,
    int src_y_offset,
    int src_h_crop,
    float center_x, float center_y,
    float angle_rad,
    float zoom,
    BYTE alpha,
    float canv_cx, float canv_cy,
    int prio,
    bool enable_cutout_mask
) {
    if (!img || !img->hbm || !img->bits || img->width <= 0 || img->height <= 0 || alpha == 0) return;

    int src_w = img->width;
    int src_h = (src_h_crop > 0 && src_h_crop <= img->height) ? src_h_crop : img->height;
    int src_y0 = (src_y_offset >= 0 && src_y_offset + src_h <= img->height) ? src_y_offset : 0;

    static HBITMAP s_rot_hbm = NULL;
    static HDC s_rot_dc = NULL;
    static HBITMAP s_rot_old_bm = NULL;
    static uint32_t *s_rot_bits = NULL;
    static int s_rot_capacity = 0;

    float cos_a = fabsf(cosf(angle_rad));
    float sin_a = fabsf(sinf(angle_rad));
    int bw = (int)ceilf((float)src_w * cos_a + (float)src_h * sin_a) + 2;
    int bh = (int)ceilf((float)src_w * sin_a + (float)src_h * cos_a) + 2;
    if (bw < 4) bw = 4;
    if (bh < 4) bh = 4;

    int req_dim = (bw > bh) ? bw : bh;
    if (req_dim > s_rot_capacity || !s_rot_dc) {
        if (s_rot_dc && s_rot_old_bm) {
            SelectObject(s_rot_dc, s_rot_old_bm);
            s_rot_old_bm = NULL;
        }
        if (s_rot_dc) {
            DeleteDC(s_rot_dc);
            s_rot_dc = NULL;
        }
        if (s_rot_hbm) {
            DeleteObject(s_rot_hbm);
            s_rot_hbm = NULL;
            s_rot_bits = NULL;
        }

        int new_dim = (req_dim > 128) ? req_dim + 32 : 128;
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = new_dim;
        bmi.bmiHeader.biHeight = -new_dim; /* Top-down */
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        s_rot_dc = CreateCompatibleDC(NULL);
        if (!s_rot_dc) {
            s_rot_capacity = 0;
            return;
        }
        s_rot_hbm = CreateDIBSection(s_rot_dc, &bmi, DIB_RGB_COLORS, (void**)&s_rot_bits, NULL, 0);
        if (!s_rot_hbm || !s_rot_bits) {
            DeleteDC(s_rot_dc);
            s_rot_dc = NULL;
            s_rot_hbm = NULL;
            s_rot_bits = NULL;
            s_rot_capacity = 0;
            return;
        }
        s_rot_old_bm = (HBITMAP)SelectObject(s_rot_dc, s_rot_hbm);
        s_rot_capacity = new_dim;
    }

    if (!s_rot_bits) return;

    for (int y = 0; y < bh; ++y) {
        memset(s_rot_bits + (size_t)y * (size_t)s_rot_capacity, 0, (size_t)bw * sizeof(uint32_t));
    }

    double cx_dst = (double)bw * 0.5;
    double cy_dst = (double)bh * 0.5;
    double cx_src = (double)src_w * 0.5;
    double cy_src = (double)src_h * 0.5;
    double cos_neg = cos(-(double)angle_rad);
    double sin_neg = sin(-(double)angle_rad);

    int32_t dux = (int32_t)llround(cos_neg * 65536.0);
    int32_t dvx = (int32_t)llround(sin_neg * 65536.0);
    int32_t duy = (int32_t)llround(-sin_neg * 65536.0);
    int32_t dvy = (int32_t)llround(cos_neg * 65536.0);

    int32_t u_row = (int32_t)llround((cx_src - cx_dst * cos_neg + cy_dst * sin_neg) * 65536.0);
    int32_t v_row = (int32_t)llround((cy_src - cx_dst * sin_neg - cy_dst * cos_neg) * 65536.0);

    const uint32_t *src_bits = (const uint32_t *)img->bits + (size_t)src_y0 * (size_t)img->width;
    int full_stride = img->width;
    int src_wm1 = src_w - 1;
    int src_hm1 = src_h - 1;

    for (int y = 0; y < bh; ++y, u_row += duy, v_row += dvy) {
        uint32_t *row = s_rot_bits + (size_t)y * (size_t)s_rot_capacity;
        int32_t u = u_row;
        int32_t v = v_row;

        for (int x = 0; x < bw; ++x, u += dux, v += dvx) {
            int x0 = u >> 16;
            int y0 = v >> 16;

            if (x0 >= 0 && x0 < src_wm1 && y0 >= 0 && y0 < src_hm1) {
                const uint32_t *r0 = src_bits + (size_t)y0 * (size_t)full_stride + x0;
                const uint32_t *r1 = r0 + full_stride;
                uint32_t p00 = r0[0];
                uint32_t p10 = r0[1];
                uint32_t p01 = r1[0];
                uint32_t p11 = r1[1];
                if ((p00 | p10 | p01 | p11) == 0u) continue;

                uint32_t fx = (uint32_t)((u >> 8) & 0xFF);
                uint32_t fy = (uint32_t)((v >> 8) & 0xFF);
                uint32_t inv_fx = 256u - fx;
                uint32_t inv_fy = 256u - fy;

                uint32_t w00 = (inv_fx * inv_fy) >> 8;
                uint32_t w10 = (fx     * inv_fy) >> 8;
                uint32_t w01 = (inv_fx * fy)     >> 8;
                uint32_t w11 = 256u - (w00 + w10 + w01);

                uint32_t rb = (((p00 & 0x00FF00FFu) * w00 + (p10 & 0x00FF00FFu) * w10 +
                                (p01 & 0x00FF00FFu) * w01 + (p11 & 0x00FF00FFu) * w11 + 0x00800080u) >> 8) & 0x00FF00FFu;
                uint32_t ga = ((((p00 >> 8) & 0x00FF00FFu) * w00 + ((p10 >> 8) & 0x00FF00FFu) * w10 +
                                ((p01 >> 8) & 0x00FF00FFu) * w01 + ((p11 >> 8) & 0x00FF00FFu) * w11 + 0x00800080u) >> 8) & 0x00FF00FFu;
                row[x] = rb | (ga << 8);
            } else if (x0 >= 0 && x0 < src_w && y0 >= 0 && y0 < src_h) {
                row[x] = src_bits[(size_t)y0 * (size_t)full_stride + x0];
            }
        }
    }

    if (enable_cutout_mask && g_cutout_count > 0) {
        apply_cutout_mask_to_buffer(s_rot_bits, s_rot_capacity, bw, bh, canv_cx, canv_cy, prio, -1);
    }

    int screen_w = (int)roundf((float)bw * zoom);
    int screen_h = (int)roundf((float)bh * zoom);
    int screen_x = (int)roundf(center_x - (float)screen_w * 0.5f);
    int screen_y = (int)roundf(center_y - (float)screen_h * 0.5f);

    if (dest_dc == g_active_scene_dc && g_active_scene_bits) {
        scene_flush_gdi_if_needed();
        blit_pbgra_scaled_direct(
            g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
            0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
            s_rot_bits, s_rot_capacity, bw, bh,
            screen_x, screen_y, screen_w, screen_h,
            alpha, NULL
        );
    } else {
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
        GdiAlphaBlend(dest_dc, screen_x, screen_y, screen_w, screen_h,
                      s_rot_dc, 0, 0, bw, bh, bf);
        if (dest_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
    }
}

static inline void draw_rotated_image_fast(
    HDC dest_dc,
    const CanvasImage *img,
    float center_x, float center_y,
    float angle_rad,
    float zoom,
    BYTE alpha,
    float canv_cx, float canv_cy,
    int prio,
    bool enable_cutout_mask
) {
    draw_rotated_image_fast_cel(dest_dc, img, 0, img ? img->height : 0,
                                center_x, center_y, angle_rad, zoom, alpha,
                                canv_cx, canv_cy, prio, enable_cutout_mask);
}

/* ========================================================================= */
/* Complete 33 Sequential Affinity / ZuCompleluxe Live Blending Engine       */
/* 100% exact parity with zumapriolayer.dll & blend_modes_specification.md   */
/* ========================================================================= */

static inline uint8_t blend_clamp255(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static inline int blend_lum(int r, int g, int b) {
    return (77 * r + 150 * g + 29 * b + 128) >> 8;
}

static inline int blend_sat(int r, int g, int b) {
    int min_val = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int max_val = r > g ? (r > b ? r : b) : (g > b ? g : b);
    return max_val - min_val;
}

static inline void blend_clip_color(int *r, int *g, int *b) {
    int l = blend_lum(*r, *g, *b);
    int n = *r < *g ? (*r < *b ? *r : *b) : (*g < *b ? *g : *b);
    int x = *r > *g ? (*r > *b ? *r : *b) : (*g > *b ? *g : *b);
    if (n < 0) {
        int denom = l - n;
        if (denom != 0) {
            *r = l + ((*r - l) * l) / denom;
            *g = l + ((*g - l) * l) / denom;
            *b = l + ((*b - l) * l) / denom;
        }
    }
    if (x > 255) {
        int denom = x - l;
        if (denom != 0) {
            *r = l + ((*r - l) * (255 - l)) / denom;
            *g = l + ((*g - l) * (255 - l)) / denom;
            *b = l + ((*b - l) * (255 - l)) / denom;
        }
    }
    *r = blend_clamp255(*r);
    *g = blend_clamp255(*g);
    *b = blend_clamp255(*b);
}

static inline void blend_set_lum(int *r, int *g, int *b, int l) {
    int d = l - blend_lum(*r, *g, *b);
    *r += d;
    *g += d;
    *b += d;
    blend_clip_color(r, g, b);
}

static inline void blend_set_sat(int *r, int *g, int *b, int s) {
    int *cmin, *cmid, *cmax;
    if (*r <= *g) {
        if (*g <= *b)      { cmin = r; cmid = g; cmax = b; }
        else if (*r <= *b) { cmin = r; cmid = b; cmax = g; }
        else               { cmin = b; cmid = r; cmax = g; }
    } else {
        if (*r <= *b)      { cmin = g; cmid = r; cmax = b; }
        else if (*g <= *b) { cmin = g; cmid = b; cmax = r; }
        else               { cmin = b; cmid = g; cmax = r; }
    }
    if (*cmax > *cmin) {
        *cmid = ((*cmid - *cmin) * s) / (*cmax - *cmin);
        *cmax = s;
    } else {
        *cmid = *cmax = 0;
    }
    *cmin = 0;
}

static inline uint8_t blend_channel(int mode, uint8_t d, uint8_t s) {
    switch (mode) {
        case BLEND_MODE_NORMAL:
            return s;
        case BLEND_MODE_PIGMENT: {
            int inv_d = 255 - d;
            int inv_s = 255 - s;
            int mix = (int)sqrt((inv_d * inv_d + inv_s * inv_s) / 2.0);
            return (uint8_t)(255 - blend_clamp255(mix));
        }
        case BLEND_MODE_DARKEN:
            return (d < s) ? d : s;
        case BLEND_MODE_MULTIPLY:
            return (uint8_t)(((int)d * s) / 255);
        case BLEND_MODE_COLOR_BURN:
            if (s <= 0) return 0;
            return (uint8_t)(255 - blend_clamp255(((255 - (int)d) * 255) / s));
        case BLEND_MODE_LINEAR_BURN:
            return blend_clamp255((int)d + s - 255);
        case BLEND_MODE_LIGHTEN:
            return (d > s) ? d : s;
        case BLEND_MODE_SCREEN:
            return blend_clamp255((int)d + s - ((int)d * s) / 255);
        case BLEND_MODE_COLOR_DODGE:
            if (s >= 255) return 255;
            return blend_clamp255(((int)d * 255) / (255 - s));
        case BLEND_MODE_ADD:
            return blend_clamp255((int)d + s);
        case BLEND_MODE_OVERLAY:
            if (d < 128) return blend_clamp255((2 * (int)d * s) / 255);
            return blend_clamp255(255 - (2 * (255 - (int)d) * (255 - s)) / 255);
        case BLEND_MODE_SOFT_LIGHT: {
            int num = (255 - 2 * s) * (int)d * d + 510 * s * (int)d + 32512;
            return blend_clamp255(num / 65025);
        }
        case BLEND_MODE_HARD_LIGHT:
            if (s < 128) return blend_clamp255((2 * (int)d * s) / 255);
            return blend_clamp255(255 - (2 * (255 - (int)d) * (255 - s)) / 255);
        case BLEND_MODE_VIVID_LIGHT:
            if (s <= 128) {
                if (s == 0) return 0;
                return (uint8_t)(255 - blend_clamp255(((255 - (int)d) * 255) / (2 * s)));
            } else {
                if (s >= 255) return 255;
                return blend_clamp255(((int)d * 255) / (2 * (255 - s)));
            }
        case BLEND_MODE_LINEAR_LIGHT:
            return blend_clamp255((int)d + 2 * s - 255);
        case BLEND_MODE_PIN_LIGHT:
            if (s <= 128) {
                int s2 = 2 * s;
                return (d < s2) ? d : (uint8_t)s2;
            } else {
                int s2 = 2 * (s - 128);
                return (d > s2) ? d : (uint8_t)s2;
            }
        case BLEND_MODE_HARD_MIX:
            return ((int)d + s >= 255) ? 255 : 0;
        case BLEND_MODE_DIFFERENCE:
            return (d > s) ? (d - s) : (s - d);
        case BLEND_MODE_EXCLUSION:
            return blend_clamp255((int)d + s - (2 * (int)d * s) / 255);
        case BLEND_MODE_SUBTRACT:
            return (d > s) ? (d - s) : 0;
        case BLEND_MODE_DIVIDE:
            if (s == 0) return 255;
            return blend_clamp255(((int)d * 255) / s);
        case BLEND_MODE_AVERAGE:
            return (uint8_t)(((int)d + s) >> 1);
        case BLEND_MODE_NEGATION:
            return (uint8_t)(255 - abs(255 - (int)d - s));
        case BLEND_MODE_REFLECT:
            if (s >= 255) return 255;
            return blend_clamp255(((int)d * d) / (255 - s));
        case BLEND_MODE_GLOW:
            if (d >= 255) return 255;
            return blend_clamp255(((int)s * s) / (255 - d));
        case BLEND_MODE_CONTRAST_NEGATE:
            if ((s > 128 && d < 128) || (s <= 128 && d >= 128)) return (uint8_t)(255 - d);
            return d;
        default:
            return s;
    }
}

static bool blend_mode_is_separable(int mode) {
    if (mode <= 0 || mode >= BLEND_MODE_COUNT) return false;
    switch (mode) {
        case BLEND_MODE_ERASE:
        case BLEND_MODE_DARKER_COLOR:
        case BLEND_MODE_LIGHTER_COLOR:
        case BLEND_MODE_HUE:
        case BLEND_MODE_SATURATION:
        case BLEND_MODE_COLOR:
        case BLEND_MODE_LUMINOSITY:
            return false;
        default:
            return true;
    }
}

static const uint8_t *get_blend_channel_lut(int mode) {
    if (!blend_mode_is_separable(mode)) return NULL;
    typedef struct {
        int      mode;
        uint32_t stamp;
        uint8_t *lut;
    } BlendLutSlot;
    static BlendLutSlot s_slots[4] = {0};
    static uint32_t s_clock = 0;

    s_clock++;
    int empty_idx = -1;
    int lru_idx = 0;
    for (int i = 0; i < 4; ++i) {
        if (s_slots[i].lut && s_slots[i].mode == mode) {
            s_slots[i].stamp = s_clock;
            return s_slots[i].lut;
        }
        if (!s_slots[i].lut && empty_idx < 0) empty_idx = i;
        if (s_slots[i].stamp < s_slots[lru_idx].stamp) lru_idx = i;
    }

    int slot = (empty_idx >= 0) ? empty_idx : lru_idx;
    if (!s_slots[slot].lut) {
        s_slots[slot].lut = (uint8_t *)malloc(65536u);
        if (!s_slots[slot].lut) return NULL;
    }
    uint8_t *lut = s_slots[slot].lut;
    for (int d = 0; d < 256; ++d) {
        uint8_t *row = lut + ((size_t)d << 8);
        for (int s = 0; s < 256; ++s) {
            row[s] = blend_channel(mode, (uint8_t)d, (uint8_t)s);
        }
    }
    s_slots[slot].mode = mode;
    s_slots[slot].stamp = s_clock;
    return lut;
}

static inline void blend_lut_scalar_pixel(
    uint32_t *dst_px_ptr, uint32_t src_px,
    uint8_t master_alpha, const uint8_t *lut,
    const uint32_t *inv_alpha_q16
) {
    uint32_t sa = src_px >> 24;
    if (sa == 0u) return;

    uint32_t eff_sa = (master_alpha == 255) ? sa : (((sa * (uint32_t)master_alpha + 128u) * 257u) >> 16);
    if (eff_sa == 0u) return;

    uint32_t sr, sg, sb;
    if (sa == 255u) {
        sr = (src_px >> 16) & 0xFFu;
        sg = (src_px >> 8)  & 0xFFu;
        sb = src_px & 0xFFu;
    } else {
        uint32_t inv_q16 = inv_alpha_q16[sa];
        sr = (((src_px >> 16) & 0xFFu) * inv_q16 + 32768u) >> 16;
        sg = (((src_px >> 8)  & 0xFFu) * inv_q16 + 32768u) >> 16;
        sb = ((src_px & 0xFFu)         * inv_q16 + 32768u) >> 16;
        if (sr > 255u) sr = 255u;
        if (sg > 255u) sg = 255u;
        if (sb > 255u) sb = 255u;
    }

    uint32_t dpx = *dst_px_ptr;
    uint32_t br = lut[((dpx >> 8) & 0xFF00u) | sr];
    uint32_t bg = lut[(dpx & 0xFF00u)        | sg];
    uint32_t bb = lut[((dpx & 0xFFu) << 8)   | sb];

    if (eff_sa == 255u) {
        *dst_px_ptr = 0xFF000000u | (br << 16) | (bg << 8) | bb;
    } else {
        uint32_t inv_a = 255u - eff_sa;
        uint32_t tr = br * eff_sa + ((dpx >> 16) & 0xFFu) * inv_a + 128u;
        uint32_t tg = bg * eff_sa + ((dpx >> 8)  & 0xFFu) * inv_a + 128u;
        uint32_t tb = bb * eff_sa + (dpx & 0xFFu)         * inv_a + 128u;
        uint32_t or_c = (tr + (tr >> 8)) >> 8;
        uint32_t og_c = (tg + (tg >> 8)) >> 8;
        uint32_t ob_c = (tb + (tb >> 8)) >> 8;
        *dst_px_ptr = 0xFF000000u | (or_c << 16) | (og_c << 8) | ob_c;
    }
}

#if defined(__i386__) || defined(__x86_64__)
static inline bool is_sse2_blend_mode(int mode) {
    switch (mode) {
        case BLEND_MODE_HARD_LIGHT:
        case BLEND_MODE_OVERLAY:
        case BLEND_MODE_MULTIPLY:
        case BLEND_MODE_SCREEN:
        case BLEND_MODE_ADD:
        case BLEND_MODE_DARKEN:
        case BLEND_MODE_LIGHTEN:
            return true;
        default:
            return false;
    }
}

#if defined(__GNUC__) && (defined(__i386__) || defined(_M_IX86))
static __attribute__((target("sse2"), force_align_arg_pointer)) void blend_row_sse2(
#elif defined(__GNUC__) || defined(__clang__)
static __attribute__((target("sse2"))) void blend_row_sse2(
#else
static void blend_row_sse2(
#endif
    uint32_t *dst_row, const uint32_t *src_row,
    const int *xmap, int src_x0, bool is_1to1,
    int blit_w, int mode, uint8_t master_alpha,
    bool all_opaque, const uint8_t *lut,
    const uint32_t *inv_alpha_q16
) {
    const __m128i zero   = _mm_setzero_si128();
    const __m128i c127   = _mm_set1_epi16(127);
    const __m128i c128   = _mm_set1_epi16(128);
    const __m128i c255   = _mm_set1_epi16(255);
    const __m128i mask_a = _mm_set1_epi32((int)0xFF000000u);
    const __m128i v_ma   = _mm_set1_epi16((short)master_alpha);
    const __m128i v_ima  = _mm_set1_epi16((short)(255 - master_alpha));

    /* Exact unsigned div255 for t in [0, 65025]: ((t + 128) + ((t + 128) >> 8)) >> 8 */
    #define ZP_DIV255_U16(out16, t16) do { \
        __m128i _t128 = _mm_add_epi16((t16), c128); \
        (out16) = _mm_srli_epi16(_mm_add_epi16(_t128, _mm_srli_epi16(_t128, 8)), 8); \
    } while (0)

    #define ZP_OP_HARD_LIGHT(r16, d16, s16) do { \
        __m128i _lp = _mm_slli_epi16(_mm_mullo_epi16((d16), (s16)), 1); \
        __m128i _lb; ZP_DIV255_U16(_lb, _lp); \
        __m128i _hp = _mm_slli_epi16(_mm_mullo_epi16(_mm_sub_epi16(c255, (d16)), _mm_sub_epi16(c255, (s16))), 1); \
        __m128i _hb; ZP_DIV255_U16(_hb, _hp); _hb = _mm_sub_epi16(c255, _hb); \
        __m128i _mk = _mm_cmpgt_epi16((s16), c127); \
        (r16) = _mm_or_si128(_mm_and_si128(_mk, _hb), _mm_andnot_si128(_mk, _lb)); \
    } while (0)

    #define ZP_OP_OVERLAY(r16, d16, s16) do { \
        __m128i _lp = _mm_slli_epi16(_mm_mullo_epi16((d16), (s16)), 1); \
        __m128i _lb; ZP_DIV255_U16(_lb, _lp); \
        __m128i _hp = _mm_slli_epi16(_mm_mullo_epi16(_mm_sub_epi16(c255, (d16)), _mm_sub_epi16(c255, (s16))), 1); \
        __m128i _hb; ZP_DIV255_U16(_hb, _hp); _hb = _mm_sub_epi16(c255, _hb); \
        __m128i _mk = _mm_cmpgt_epi16((d16), c127); \
        (r16) = _mm_or_si128(_mm_and_si128(_mk, _hb), _mm_andnot_si128(_mk, _lb)); \
    } while (0)

    #define ZP_OP_MULTIPLY(r16, d16, s16) do { \
        __m128i _p = _mm_mullo_epi16((d16), (s16)); \
        ZP_DIV255_U16((r16), _p); \
    } while (0)

    #define ZP_OP_SCREEN(r16, d16, s16) do { \
        __m128i _p = _mm_mullo_epi16(_mm_sub_epi16(c255, (d16)), _mm_sub_epi16(c255, (s16))); \
        __m128i _q; ZP_DIV255_U16(_q, _p); \
        (r16) = _mm_sub_epi16(c255, _q); \
    } while (0)

    #define ZP_OP_ADD(r16, d16, s16) do { \
        (r16) = _mm_min_epi16(_mm_add_epi16((d16), (s16)), c255); \
    } while (0)

    #define ZP_OP_DARKEN(r16, d16, s16) do { \
        (r16) = _mm_min_epi16((d16), (s16)); \
    } while (0)

    #define ZP_OP_LIGHTEN(r16, d16, s16) do { \
        (r16) = _mm_max_epi16((d16), (s16)); \
    } while (0)

    #define ZP_SSE2_ROW_LOOP(OP_MACRO) do { \
        for (; bx + 4 <= blit_w; bx += 4) { \
            __m128i spx; \
            if (is_1to1) { \
                spx = _mm_loadu_si128((const __m128i *)(src_row + src_x0 + bx)); \
            } else { \
                spx = _mm_set_epi32( \
                    (int)src_row[xmap[bx + 3]], \
                    (int)src_row[xmap[bx + 2]], \
                    (int)src_row[xmap[bx + 1]], \
                    (int)src_row[xmap[bx]] \
                ); \
            } \
            if (!all_opaque) { \
                __m128i a_only = _mm_and_si128(spx, mask_a); \
                if (_mm_movemask_epi8(_mm_cmpeq_epi32(a_only, zero)) == 0xFFFF) { \
                    continue; \
                } \
                if (_mm_movemask_epi8(_mm_cmpeq_epi32(a_only, mask_a)) != 0xFFFF) { \
                    if (is_1to1) { \
                        const uint32_t *sptr = src_row + src_x0 + bx; \
                        blend_lut_scalar_pixel(&dst_row[bx + 0], sptr[0], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 1], sptr[1], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 2], sptr[2], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 3], sptr[3], master_alpha, lut, inv_alpha_q16); \
                    } else { \
                        blend_lut_scalar_pixel(&dst_row[bx + 0], src_row[xmap[bx + 0]], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 1], src_row[xmap[bx + 1]], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 2], src_row[xmap[bx + 2]], master_alpha, lut, inv_alpha_q16); \
                        blend_lut_scalar_pixel(&dst_row[bx + 3], src_row[xmap[bx + 3]], master_alpha, lut, inv_alpha_q16); \
                    } \
                    continue; \
                } \
            } \
            __m128i dpx  = _mm_loadu_si128((const __m128i *)(dst_row + bx)); \
            __m128i d_lo = _mm_unpacklo_epi8(dpx, zero); \
            __m128i d_hi = _mm_unpackhi_epi8(dpx, zero); \
            __m128i s_lo = _mm_unpacklo_epi8(spx, zero); \
            __m128i s_hi = _mm_unpackhi_epi8(spx, zero); \
            __m128i r_lo, r_hi; \
            OP_MACRO(r_lo, d_lo, s_lo); \
            OP_MACRO(r_hi, d_hi, s_hi); \
            if (master_alpha < 255) { \
                __m128i a_lo = _mm_add_epi16(_mm_mullo_epi16(r_lo, v_ma), _mm_mullo_epi16(d_lo, v_ima)); \
                __m128i a_hi = _mm_add_epi16(_mm_mullo_epi16(r_hi, v_ma), _mm_mullo_epi16(d_hi, v_ima)); \
                ZP_DIV255_U16(r_lo, a_lo); \
                ZP_DIV255_U16(r_hi, a_hi); \
            } \
            __m128i packed = _mm_or_si128(_mm_packus_epi16(r_lo, r_hi), mask_a); \
            _mm_storeu_si128((__m128i *)(dst_row + bx), packed); \
        } \
    } while (0)

    int bx = 0;
    switch (mode) {
        case BLEND_MODE_HARD_LIGHT: ZP_SSE2_ROW_LOOP(ZP_OP_HARD_LIGHT); break;
        case BLEND_MODE_OVERLAY:    ZP_SSE2_ROW_LOOP(ZP_OP_OVERLAY);    break;
        case BLEND_MODE_MULTIPLY:   ZP_SSE2_ROW_LOOP(ZP_OP_MULTIPLY);   break;
        case BLEND_MODE_SCREEN:     ZP_SSE2_ROW_LOOP(ZP_OP_SCREEN);     break;
        case BLEND_MODE_ADD:        ZP_SSE2_ROW_LOOP(ZP_OP_ADD);        break;
        case BLEND_MODE_DARKEN:     ZP_SSE2_ROW_LOOP(ZP_OP_DARKEN);     break;
        case BLEND_MODE_LIGHTEN:    ZP_SSE2_ROW_LOOP(ZP_OP_LIGHTEN);    break;
        default: break;
    }

    #undef ZP_SSE2_ROW_LOOP
    #undef ZP_OP_LIGHTEN
    #undef ZP_OP_DARKEN
    #undef ZP_OP_ADD
    #undef ZP_OP_SCREEN
    #undef ZP_OP_MULTIPLY
    #undef ZP_OP_OVERLAY
    #undef ZP_OP_HARD_LIGHT
    #undef ZP_DIV255_U16

    for (; bx < blit_w; ++bx) {
        uint32_t src_px = is_1to1 ? src_row[src_x0 + bx] : src_row[xmap[bx]];
        blend_lut_scalar_pixel(&dst_row[bx], src_px, master_alpha, lut, inv_alpha_q16);
    }
}

#if !defined(_WIN32)
typedef struct {
    uint32_t *dst_base;
    int dst_stride;
    const uint32_t *active_sp_bits;
    int active_stride;
    const int *xmap;
    int src_x0;
    bool is_1to1;
    int blit_w;
    int blit_h;
    int64_t v_start;
    int64_t v_step;
    int max_sy;
    int mode;
    uint8_t master_alpha;
    bool all_opaque;
    const uint8_t *lut;
    const uint32_t *inv_alpha_q16;
} ZpBlendJob;

static void zp_blend_exec_strip(const ZpBlendJob *j, int y0, int y1) {
    int64_t v_cur = j->v_start + (int64_t)y0 * j->v_step;
    for (int by = y0; by < y1; ++by, v_cur += j->v_step) {
        int src_y = (int)(v_cur >> 16);
        if (src_y < 0) src_y = 0; else if (src_y > j->max_sy) src_y = j->max_sy;
        const uint32_t *src_row = j->active_sp_bits + (size_t)src_y * (size_t)j->active_stride;
        uint32_t *dst_row = j->dst_base + (size_t)by * (size_t)j->dst_stride;
        blend_row_sse2(dst_row, src_row, j->xmap, j->src_x0, j->is_1to1,
                       j->blit_w, j->mode, j->master_alpha, j->all_opaque, j->lut, j->inv_alpha_q16);
    }
}

#define ZP_BLEND_WORKERS 3
static pthread_mutex_t g_blend_pool_mtx   = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_blend_pool_start = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  g_blend_pool_done  = PTHREAD_COND_INITIALIZER;
static uint64_t        g_blend_pool_gen   = 0;
static int             g_blend_pool_rem   = 0;
static int             g_blend_pool_nthreads = 1;
static ZpBlendJob      g_blend_pool_job;
static bool            g_blend_pool_init  = false;

static void *zp_blend_worker_main(void *arg) {
    int worker_idx = (int)(intptr_t)arg; /* 1..ZP_BLEND_WORKERS */
    uint64_t seen_gen = 0;
    for (;;) {
        pthread_mutex_lock(&g_blend_pool_mtx);
        while (g_blend_pool_gen == seen_gen) {
            pthread_cond_wait(&g_blend_pool_start, &g_blend_pool_mtx);
        }
        seen_gen = g_blend_pool_gen;
        ZpBlendJob job = g_blend_pool_job;
        int nthreads = g_blend_pool_nthreads;
        pthread_mutex_unlock(&g_blend_pool_mtx);

        if (worker_idx < nthreads) {
            int y0 = (job.blit_h * worker_idx) / nthreads;
            int y1 = (job.blit_h * (worker_idx + 1)) / nthreads;
            if (y0 < y1) zp_blend_exec_strip(&job, y0, y1);
        }

        pthread_mutex_lock(&g_blend_pool_mtx);
        if (--g_blend_pool_rem <= 0) {
            pthread_cond_signal(&g_blend_pool_done);
        }
        pthread_mutex_unlock(&g_blend_pool_mtx);
    }
    return NULL;
}

static void zp_blend_dispatch_mt(const ZpBlendJob *job) {
    pthread_mutex_lock(&g_blend_pool_mtx);
    if (!g_blend_pool_init) {
        g_blend_pool_init = true;
        int launched = 0;
        for (int i = 0; i < ZP_BLEND_WORKERS; ++i) {
            pthread_t th;
            if (pthread_create(&th, NULL, zp_blend_worker_main, (void *)(intptr_t)(i + 1)) == 0) {
                pthread_detach(th);
                launched++;
            } else {
                break;
            }
        }
        g_blend_pool_nthreads = 1 + launched;
    }
    int nthreads = g_blend_pool_nthreads;
    if (nthreads <= 1) {
        pthread_mutex_unlock(&g_blend_pool_mtx);
        zp_blend_exec_strip(job, 0, job->blit_h);
        return;
    }
    g_blend_pool_job = *job;
    g_blend_pool_rem = nthreads - 1;
    g_blend_pool_gen++;
    pthread_cond_broadcast(&g_blend_pool_start);
    pthread_mutex_unlock(&g_blend_pool_mtx);

    int y0 = 0;
    int y1 = job->blit_h / nthreads;
    if (y0 < y1) zp_blend_exec_strip(job, y0, y1);

    pthread_mutex_lock(&g_blend_pool_mtx);
    while (g_blend_pool_rem > 0) {
        pthread_cond_wait(&g_blend_pool_done, &g_blend_pool_mtx);
    }
    pthread_mutex_unlock(&g_blend_pool_mtx);
}
#endif
#endif

static inline uint32_t blend_pixel(int mode, uint32_t dst_px, uint32_t src_px, uint8_t effective_sa) {
    if (effective_sa == 0) return dst_px;

    uint8_t sr = (uint8_t)(src_px >> 16);
    uint8_t sg = (uint8_t)(src_px >> 8);
    uint8_t sb = (uint8_t)(src_px);

    uint8_t dr = (uint8_t)(dst_px >> 16);
    uint8_t dg = (uint8_t)(dst_px >> 8);
    uint8_t db = (uint8_t)(dst_px);
    uint8_t da = (uint8_t)(dst_px >> 24);

    if (mode == BLEND_MODE_ERASE) {
        uint8_t inv_a = 255 - effective_sa;
        uint8_t out_r = (uint8_t)(((int)dr * inv_a + 127) / 255);
        uint8_t out_g = (uint8_t)(((int)dg * inv_a + 127) / 255);
        uint8_t out_b = (uint8_t)(((int)db * inv_a + 127) / 255);
        uint8_t out_a = (uint8_t)(((int)da * inv_a + 127) / 255);
        return ((uint32_t)out_a << 24) | ((uint32_t)out_r << 16) | ((uint32_t)out_g << 8) | out_b;
    }

    uint8_t br, bg, bb;

    if (mode == BLEND_MODE_DARKER_COLOR) {
        int lum_d = blend_lum(dr, dg, db);
        int lum_s = blend_lum(sr, sg, sb);
        if (lum_s < lum_d) { br = sr; bg = sg; bb = sb; }
        else               { br = dr; bg = dg; bb = db; }
    } else if (mode == BLEND_MODE_LIGHTER_COLOR) {
        int lum_d = blend_lum(dr, dg, db);
        int lum_s = blend_lum(sr, sg, sb);
        if (lum_s > lum_d) { br = sr; bg = sg; bb = sb; }
        else               { br = dr; bg = dg; bb = db; }
    } else if (mode == BLEND_MODE_HUE) {
        int tr = sr, tg = sg, tb = sb;
        blend_set_sat(&tr, &tg, &tb, blend_sat(dr, dg, db));
        blend_set_lum(&tr, &tg, &tb, blend_lum(dr, dg, db));
        br = (uint8_t)tr; bg = (uint8_t)tg; bb = (uint8_t)tb;
    } else if (mode == BLEND_MODE_SATURATION) {
        int tr = dr, tg = dg, tb = db;
        blend_set_sat(&tr, &tg, &tb, blend_sat(sr, sg, sb));
        blend_set_lum(&tr, &tg, &tb, blend_lum(dr, dg, db));
        br = (uint8_t)tr; bg = (uint8_t)tg; bb = (uint8_t)tb;
    } else if (mode == BLEND_MODE_COLOR) {
        int tr = sr, tg = sg, tb = sb;
        blend_set_lum(&tr, &tg, &tb, blend_lum(dr, dg, db));
        br = (uint8_t)tr; bg = (uint8_t)tg; bb = (uint8_t)tb;
    } else if (mode == BLEND_MODE_LUMINOSITY) {
        int tr = dr, tg = dg, tb = db;
        blend_set_lum(&tr, &tg, &tb, blend_lum(sr, sg, sb));
        br = (uint8_t)tr; bg = (uint8_t)tg; bb = (uint8_t)tb;
    } else {
        br = blend_channel(mode, dr, sr);
        bg = blend_channel(mode, dg, sg);
        bb = blend_channel(mode, db, sb);
    }

    if (effective_sa == 255) {
        return (0xFF << 24) | ((uint32_t)br << 16) | ((uint32_t)bg << 8) | bb;
    }

    uint8_t inv_a = 255 - effective_sa;
    uint8_t out_r = (uint8_t)(((int)br * effective_sa + (int)dr * inv_a + 127) / 255);
    uint8_t out_g = (uint8_t)(((int)bg * effective_sa + (int)dg * inv_a + 127) / 255);
    uint8_t out_b = (uint8_t)(((int)bb * effective_sa + (int)db * inv_a + 127) / 255);

    return (0xFF << 24) | ((uint32_t)out_r << 16) | ((uint32_t)out_g << 8) | out_b;
}

/* Draw Sprite with Live 32-bit Blending & Spatial Cutout Alpha Masking */
static void draw_sprite_blended(
    HDC dest_dc,
    const RECT *rc_canvas,
    LevelSprite *sp,
    int prio,
    float zoom,
    BYTE master_alpha,
    bool apply_cutout_mask
) {
    if (!sp) return;
    if (sp->opacity >= 0.0f && sp->opacity <= 0.0001f) return;
    if (sp->opacity > 0.0f && sp->opacity < 0.999f) {
        master_alpha = (BYTE)roundf((float)master_alpha * sp->opacity);
    }
    HDC sp_hdc = sp->has_img ? sp->img.hdc_mem : (g_has_default_sprite_img ? g_default_sprite_img.hdc_mem : NULL);
    int img_w = sp->has_img ? sp->img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
    int img_h = sp->has_img ? sp->img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
    const uint32_t *sp_bits = sp->has_img ? (const uint32_t *)sp->img.bits :
                              (g_has_default_sprite_img ? (const uint32_t *)g_default_sprite_img.bits : NULL);
    if (!sp_hdc || img_w <= 0 || img_h <= 0) return;

    int sx = rc_canvas->left + (int)roundf((float)sp->x * zoom);
    int sy = rc_canvas->top + (int)roundf((float)sp->y * zoom);
    int sw = (int)roundf((float)img_w * zoom);
    int sh = (int)roundf((float)img_h * zoom);
    if (sw <= 0 || sh <= 0) return;

    /* Fast check: does any higher-(pri, xml_order) cutout cover & overlap this sprite? */
    bool needs_mask = false;
    if (apply_cutout_mask && (s_rendering_thumbnail || g_show_cutout)) {
        for (int c = 0; c < g_cutout_count; ++c) {
            LevelCutout *co = &g_cutouts[c];
            if (s_rendering_thumbnail
                    ? !zupather_match_when(co->when_expr, s_thumbnail_variant_id ? s_thumbnail_variant_id : "")
                    : !zupather_should_render_when(co->when_expr)) {
                continue;
            }
            if (!overlay_cutout_covers_sprite(co, sp)) continue;

            int cw = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
            int ch = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
            if (cw <= 0 || ch <= 0) continue;

            if ((sp->x + img_w) > co->x && sp->x < (co->x + cw) &&
                (sp->y + img_h) > co->y && sp->y < (co->y + ch)) {
                needs_mask = true;
                break;
            }
        }
    }

    static HDC s_sp_dc = NULL;
    static HBITMAP s_sp_hbm = NULL;
    static HBITMAP s_sp_old_bm = NULL;
    static uint32_t *s_sp_bits = NULL;
    static int s_sp_cap_w = 0, s_sp_cap_h = 0;

    const uint32_t *active_sp_bits = sp_bits;
    int active_stride = img_w;

    if (needs_mask && sp_bits) {
        if (img_w > s_sp_cap_w || img_h > s_sp_cap_h || !s_sp_dc) {
            if (s_sp_dc && s_sp_old_bm) {
                SelectObject(s_sp_dc, s_sp_old_bm);
                s_sp_old_bm = NULL;
            }
            if (s_sp_dc) {
                DeleteDC(s_sp_dc);
                s_sp_dc = NULL;
            }
            if (s_sp_hbm) {
                DeleteObject(s_sp_hbm);
                s_sp_hbm = NULL;
                s_sp_bits = NULL;
            }

            int new_w = ZP_IMAX(img_w + 32, s_sp_cap_w);
            int new_h = ZP_IMAX(img_h + 32, s_sp_cap_h);
            if (new_w < 128) new_w = 128;
            if (new_h < 128) new_h = 128;

            BITMAPINFO bmi;
            memset(&bmi, 0, sizeof(bmi));
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = new_w;
            bmi.bmiHeader.biHeight = -new_h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            s_sp_dc = CreateCompatibleDC(NULL);
            if (s_sp_dc) {
                s_sp_hbm = CreateDIBSection(s_sp_dc, &bmi, DIB_RGB_COLORS, (void**)&s_sp_bits, NULL, 0);
                if (s_sp_hbm && s_sp_bits) {
                    s_sp_old_bm = (HBITMAP)SelectObject(s_sp_dc, s_sp_hbm);
                    s_sp_cap_w = new_w;
                    s_sp_cap_h = new_h;
                } else {
                    if (s_sp_hbm) DeleteObject(s_sp_hbm);
                    DeleteDC(s_sp_dc);
                    s_sp_dc = NULL;
                    s_sp_hbm = NULL;
                    s_sp_bits = NULL;
                    s_sp_cap_w = 0;
                    s_sp_cap_h = 0;
                }
            } else {
                s_sp_cap_w = 0;
                s_sp_cap_h = 0;
            }
        }

        if (s_sp_bits && s_sp_cap_w >= img_w && s_sp_cap_h >= img_h) {
            for (int y = 0; y < img_h; ++y) {
                memcpy(s_sp_bits + y * s_sp_cap_w, sp_bits + y * img_w, img_w * sizeof(uint32_t));
            }

            apply_cutout_mask_to_buffer(s_sp_bits, s_sp_cap_w, img_w, img_h,
                                        (float)sp->x + (float)img_w * 0.5f,
                                        (float)sp->y + (float)img_h * 0.5f,
                                        prio, sp->xml_order);
            active_sp_bits = s_sp_bits;
            active_stride = s_sp_cap_w;
        } else {
            active_sp_bits = sp_bits;
            active_stride = img_w;
        }
    }

    ensure_inv_alpha_lut();

    int mode = sp->blend_mode;
    if (mode <= 0 || mode >= BLEND_MODE_COUNT || !active_sp_bits) {
        if (dest_dc == g_active_scene_dc && g_active_scene_bits && active_sp_bits) {
            scene_flush_gdi_if_needed();
            blit_pbgra_scaled_direct_ex(
                g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
                0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
                active_sp_bits, active_stride, img_w, img_h,
                sx, sy, sw, sh, master_alpha, NULL, (!needs_mask && sp->has_img && sp->img.is_opaque)
            );
        } else {
            HDC src_dc_to_use = (needs_mask && s_sp_dc) ? s_sp_dc : sp_hdc;
            BLENDFUNCTION bf = { AC_SRC_OVER, 0, master_alpha, AC_SRC_ALPHA };
            GdiAlphaBlend(dest_dc, sx, sy, sw, sh, src_dc_to_use, 0, 0, img_w, img_h, bf);
            if (dest_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
        }
        return;
    }

    /* Live 32-bit software blend rasterizer directly against System-RAM backbuffer (or fallback DIB) */
    int clip_left   = ZP_IMAX(rc_canvas->left, sx);
    int clip_top    = ZP_IMAX(rc_canvas->top, sy);
    int clip_right  = ZP_IMIN(rc_canvas->right, sx + sw);
    int clip_bottom = ZP_IMIN(rc_canvas->bottom, sy + sh);

    bool direct_scene = (dest_dc == g_active_scene_dc && g_active_scene_bits != NULL);
    if (direct_scene) {
        clip_left   = ZP_IMAX(clip_left, 0);
        clip_top    = ZP_IMAX(clip_top, TOOLBAR_HEIGHT);
        clip_right  = ZP_IMIN(clip_right, g_active_scene_w);
        clip_bottom = ZP_IMIN(clip_bottom, g_active_scene_h);
    }

    if (clip_right <= clip_left || clip_bottom <= clip_top) return;

    int blit_w = clip_right - clip_left;
    int blit_h = clip_bottom - clip_top;

    static HDC s_blend_dib_dc = NULL;
    static HBITMAP s_blend_dib_hbm = NULL;
    static HBITMAP s_blend_old_bm = NULL;
    static uint32_t *s_blend_dib_bits = NULL;
    static int s_blend_cap_w = 0, s_blend_cap_h = 0;

    uint32_t *dst_base   = NULL;
    int       dst_stride = 0;

    if (direct_scene) {
        scene_flush_gdi_if_needed();
        dst_base   = g_active_scene_bits + (size_t)clip_top * (size_t)g_active_scene_w + clip_left;
        dst_stride = g_active_scene_w;
    } else {
        if (blit_w > s_blend_cap_w || blit_h > s_blend_cap_h || !s_blend_dib_dc) {
            if (s_blend_dib_dc && s_blend_old_bm) {
                SelectObject(s_blend_dib_dc, s_blend_old_bm);
                s_blend_old_bm = NULL;
            }
            if (s_blend_dib_dc) {
                DeleteDC(s_blend_dib_dc);
                s_blend_dib_dc = NULL;
            }
            if (s_blend_dib_hbm) {
                DeleteObject(s_blend_dib_hbm);
                s_blend_dib_hbm = NULL;
                s_blend_dib_bits = NULL;
            }

            int new_w = ZP_IMAX(blit_w + 64, s_blend_cap_w);
            int new_h = ZP_IMAX(blit_h + 64, s_blend_cap_h);
            if (new_w < 128) new_w = 128;
            if (new_h < 128) new_h = 128;

            BITMAPINFO bmi;
            memset(&bmi, 0, sizeof(bmi));
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = new_w;
            bmi.bmiHeader.biHeight = -new_h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            s_blend_dib_dc = CreateCompatibleDC(NULL);
            if (s_blend_dib_dc) {
                s_blend_dib_hbm = CreateDIBSection(s_blend_dib_dc, &bmi, DIB_RGB_COLORS, (void**)&s_blend_dib_bits, NULL, 0);
                if (s_blend_dib_hbm && s_blend_dib_bits) {
                    s_blend_old_bm = (HBITMAP)SelectObject(s_blend_dib_dc, s_blend_dib_hbm);
                    s_blend_cap_w = new_w;
                    s_blend_cap_h = new_h;
                } else {
                    if (s_blend_dib_hbm) DeleteObject(s_blend_dib_hbm);
                    DeleteDC(s_blend_dib_dc);
                    s_blend_dib_dc = NULL;
                    s_blend_dib_hbm = NULL;
                    s_blend_dib_bits = NULL;
                    s_blend_cap_w = 0;
                    s_blend_cap_h = 0;
                }
            } else {
                s_blend_cap_w = 0;
                s_blend_cap_h = 0;
            }
        }

        if (!s_blend_dib_dc || !s_blend_dib_bits || s_blend_cap_w < blit_w || s_blend_cap_h < blit_h) {
            HDC src_dc_to_use = (needs_mask && s_sp_dc) ? s_sp_dc : sp_hdc;
            BLENDFUNCTION bf = { AC_SRC_OVER, 0, master_alpha, AC_SRC_ALPHA };
            GdiAlphaBlend(dest_dc, sx, sy, sw, sh, src_dc_to_use, 0, 0, img_w, img_h, bf);
            return;
        }

        BitBlt(s_blend_dib_dc, 0, 0, blit_w, blit_h, dest_dc, clip_left, clip_top, SRCCOPY);
        dst_base   = s_blend_dib_bits;
        dst_stride = s_blend_cap_w;
    }

    const uint8_t *lut = get_blend_channel_lut(mode);
    const int64_t u_step  = ((int64_t)img_w << 16) / sw;
    const int64_t v_step  = ((int64_t)img_h << 16) / sh;
    const int64_t u_start = (int64_t)(clip_left - sx) * u_step + (u_step >> 1);
    int64_t v_cur = (int64_t)(clip_top - sy) * v_step + (v_step >> 1);
    const int max_sx = img_w - 1;
    const int max_sy = img_h - 1;

    static int *s_blend_xmap = NULL;
    static int s_blend_xmap_cap = 0;

#if defined(__i386__) || defined(__x86_64__)
    bool used_sse2 = false;
    if (lut && is_sse2_blend_mode(mode) && has_sse2_cr()) {
        bool is_1to1 = (sw == img_w) && (clip_left >= sx) && (clip_left + blit_w <= sx + img_w);
        int src_x0 = is_1to1 ? (clip_left - sx) : 0;
        if (!is_1to1) {
            if (blit_w > s_blend_xmap_cap) {
                int new_cap = ZP_IMAX(blit_w + 64, 256);
                int *nb = (int *)realloc(s_blend_xmap, (size_t)new_cap * sizeof(int));
                if (nb) {
                    s_blend_xmap = nb;
                    s_blend_xmap_cap = new_cap;
                }
            }
            if (s_blend_xmap && s_blend_xmap_cap >= blit_w) {
                int64_t u_cur = u_start;
                for (int bx = 0; bx < blit_w; ++bx, u_cur += u_step) {
                    int src_x = (int)(u_cur >> 16);
                    if (src_x < 0) src_x = 0; else if (src_x > max_sx) src_x = max_sx;
                    s_blend_xmap[bx] = src_x;
                }
                used_sse2 = true;
            }
        } else {
            used_sse2 = true;
        }

        if (used_sse2) {
            bool all_opaque = (!needs_mask && sp->has_img && sp->img.is_opaque);
#if !defined(_WIN32)
            if (blit_h >= 128 && (size_t)blit_w * (size_t)blit_h >= 131072u) {
                ZpBlendJob job = {
                    dst_base, dst_stride, active_sp_bits, active_stride,
                    s_blend_xmap, src_x0, is_1to1, blit_w, blit_h,
                    v_cur, v_step, max_sy, mode, master_alpha,
                    all_opaque, lut, s_inv_alpha_q16
                };
                zp_blend_dispatch_mt(&job);
            } else
#endif
            {
                for (int by = 0; by < blit_h; ++by, v_cur += v_step) {
                    int src_y = (int)(v_cur >> 16);
                    if (src_y < 0) src_y = 0; else if (src_y > max_sy) src_y = max_sy;
                    const uint32_t *src_row = active_sp_bits + (size_t)src_y * (size_t)active_stride;
                    uint32_t *dst_row = dst_base + (size_t)by * (size_t)dst_stride;
                    blend_row_sse2(dst_row, src_row, s_blend_xmap, src_x0, is_1to1,
                                   blit_w, mode, master_alpha, all_opaque, lut, s_inv_alpha_q16);
                }
            }
        }
    }
    if (used_sse2) {
        /* Already rasterized into dst_base via SSE2 */
    } else
#endif
    if (lut && master_alpha == 255 && !needs_mask && sp->has_img && sp->img.is_opaque) {
        for (int by = 0; by < blit_h; ++by, v_cur += v_step) {
            int src_y = (int)(v_cur >> 16);
            if (src_y < 0) src_y = 0; else if (src_y > max_sy) src_y = max_sy;

            const uint32_t *src_row = active_sp_bits + (size_t)src_y * (size_t)active_stride;
            uint32_t *dst_row = dst_base + (size_t)by * (size_t)dst_stride;
            int64_t u_cur = u_start;

            for (int bx = 0; bx < blit_w; ++bx, u_cur += u_step) {
                int src_x = (int)(u_cur >> 16);
                if (src_x < 0) src_x = 0; else if (src_x > max_sx) src_x = max_sx;

                uint32_t spx = src_row[src_x];
                uint32_t dpx = dst_row[bx];
                uint32_t br = lut[((dpx >> 8) & 0xFF00u) | ((spx >> 16) & 0xFFu)];
                uint32_t bg = lut[(dpx & 0xFF00u)        | ((spx >> 8)  & 0xFFu)];
                uint32_t bb = lut[((dpx & 0xFFu) << 8)   | (spx & 0xFFu)];
                dst_row[bx] = 0xFF000000u | (br << 16) | (bg << 8) | bb;
            }
        }
    } else if (lut) {
        for (int by = 0; by < blit_h; ++by, v_cur += v_step) {
            int src_y = (int)(v_cur >> 16);
            if (src_y < 0) src_y = 0; else if (src_y > max_sy) src_y = max_sy;

            const uint32_t *src_row = active_sp_bits + (size_t)src_y * (size_t)active_stride;
            uint32_t *dst_row = dst_base + (size_t)by * (size_t)dst_stride;
            int64_t u_cur = u_start;

            for (int bx = 0; bx < blit_w; ++bx, u_cur += u_step) {
                int src_x = (int)(u_cur >> 16);
                if (src_x < 0) src_x = 0; else if (src_x > max_sx) src_x = max_sx;

                uint32_t src_px = src_row[src_x];
                uint32_t sa = src_px >> 24;
                if (sa == 0u) continue;

                uint32_t eff_sa = (master_alpha == 255) ? sa : (((sa * (uint32_t)master_alpha + 128u) * 257u) >> 16);
                if (eff_sa == 0u) continue;

                uint32_t sr, sg, sb;
                if (sa == 255u) {
                    sr = (src_px >> 16) & 0xFFu;
                    sg = (src_px >> 8)  & 0xFFu;
                    sb = src_px & 0xFFu;
                } else {
                    uint32_t inv_q16 = s_inv_alpha_q16[sa];
                    sr = (((src_px >> 16) & 0xFFu) * inv_q16 + 32768u) >> 16;
                    sg = (((src_px >> 8)  & 0xFFu) * inv_q16 + 32768u) >> 16;
                    sb = ((src_px & 0xFFu)         * inv_q16 + 32768u) >> 16;
                    if (sr > 255u) sr = 255u;
                    if (sg > 255u) sg = 255u;
                    if (sb > 255u) sb = 255u;
                }

                uint32_t dpx = dst_row[bx];
                uint32_t br = lut[((dpx >> 8) & 0xFF00u) | sr];
                uint32_t bg = lut[(dpx & 0xFF00u)        | sg];
                uint32_t bb = lut[((dpx & 0xFFu) << 8)   | sb];

                if (eff_sa == 255u) {
                    dst_row[bx] = 0xFF000000u | (br << 16) | (bg << 8) | bb;
                } else {
                    uint32_t inv_a = 255u - eff_sa;
                    uint32_t tr = br * eff_sa + ((dpx >> 16) & 0xFFu) * inv_a + 128u;
                    uint32_t tg = bg * eff_sa + ((dpx >> 8)  & 0xFFu) * inv_a + 128u;
                    uint32_t tb = bb * eff_sa + (dpx & 0xFFu)         * inv_a + 128u;
                    uint32_t or_c = (tr + (tr >> 8)) >> 8;
                    uint32_t og_c = (tg + (tg >> 8)) >> 8;
                    uint32_t ob_c = (tb + (tb >> 8)) >> 8;
                    dst_row[bx] = 0xFF000000u | (or_c << 16) | (og_c << 8) | ob_c;
                }
            }
        }
    } else {
        for (int by = 0; by < blit_h; ++by, v_cur += v_step) {
            int src_y = (int)(v_cur >> 16);
            if (src_y < 0) src_y = 0; else if (src_y > max_sy) src_y = max_sy;

            const uint32_t *src_row = active_sp_bits + (size_t)src_y * (size_t)active_stride;
            uint32_t *dst_row = dst_base + (size_t)by * (size_t)dst_stride;
            int64_t u_cur = u_start;

            for (int bx = 0; bx < blit_w; ++bx, u_cur += u_step) {
                int src_x = (int)(u_cur >> 16);
                if (src_x < 0) src_x = 0; else if (src_x > max_sx) src_x = max_sx;

                uint32_t src_px = src_row[src_x];
                uint32_t sa = src_px >> 24;
                if (sa == 0u) continue;

                uint8_t sr, sg, sb;
                if (sa == 255u) {
                    sr = (uint8_t)(src_px >> 16);
                    sg = (uint8_t)(src_px >> 8);
                    sb = (uint8_t)(src_px);
                } else {
                    uint32_t inv_q16 = s_inv_alpha_q16[sa];
                    uint32_t tr = (((src_px >> 16) & 0xFFu) * inv_q16 + 32768u) >> 16;
                    uint32_t tg = (((src_px >> 8)  & 0xFFu) * inv_q16 + 32768u) >> 16;
                    uint32_t tb = ((src_px & 0xFFu) * inv_q16 + 32768u) >> 16;
                    sr = (uint8_t)(tr > 255u ? 255u : tr);
                    sg = (uint8_t)(tg > 255u ? 255u : tg);
                    sb = (uint8_t)(tb > 255u ? 255u : tb);
                }

                uint32_t eff_sa = (master_alpha == 255) ? sa : (((sa * (uint32_t)master_alpha + 128u) * 257u) >> 16);
                if (eff_sa == 0u) continue;

                uint32_t straight_src = (eff_sa << 24) | ((uint32_t)sr << 16) | ((uint32_t)sg << 8) | (uint32_t)sb;
                dst_row[bx] = blend_pixel(mode, dst_row[bx], straight_src, (uint8_t)eff_sa);
            }
        }
    }

    if (!direct_scene) {
        BitBlt(dest_dc, clip_left, clip_top, blit_w, blit_h, s_blend_dib_dc, 0, 0, SRCCOPY);
    }
}

/* Draw Sprite with Cutout Alpha Masking ("IMAGE DENGAN IMAGE") */
static void draw_sprite_masked(
    HDC dest_dc,
    const RECT *rc_canvas,
    LevelSprite *sp,
    int prio,
    float zoom
) {
    draw_sprite_blended(dest_dc, rc_canvas, sp, prio, zoom, 255, true);
}

/* Sample arc-length point and tangent heading on curve */
static bool sample_path_point_and_tangent(const BezierPath *bp, double s, float *out_x, float *out_y, float *out_angle, uint8_t *out_tun, uint8_t *out_prio) {
    if (!bp || bp->node_count < 1) return false;
    const PathCache *c = &bp->cache;
    if (c->count < 2 || c->total_length < 1.0 || !c->S || !c->x || !c->y) {
        if (bp->node_count > 0) {
            if (out_x) *out_x = bp->nodes[0].x;
            if (out_y) *out_y = bp->nodes[0].y;
            if (out_angle) *out_angle = 0.0f;
            if (out_tun) *out_tun = 0;
            if (out_prio) *out_prio = 0;
            return true;
        }
        return false;
    }

    if (s < 0.0) s = 0.0;
    if (s > c->total_length) s = c->total_length;

    int i0 = path_cache_find_idx(c, s);
    double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
    if (t0 < 0.0) t0 = 0.0;
    if (t0 > 1.0) t0 = 1.0;
    float px = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
    float py = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);

    double s_fwd = s + 3.0;
    if (s_fwd > c->total_length) s_fwd = c->total_length;
    double s_back = s;
    if (s_fwd <= s) {
        s_back = (s >= 3.0) ? (s - 3.0) : 0.0;
    }

    int i1 = i0;
    while (i1 < c->count - 2 && c->S[i1 + 1] < s_fwd) i1++;
    double t1 = (c->S[i1 + 1] > c->S[i1]) ? (s_fwd - c->S[i1]) / (c->S[i1 + 1] - c->S[i1]) : 0.0;
    if (t1 < 0.0) t1 = 0.0;
    if (t1 > 1.0) t1 = 1.0;
    float fx = (float)((1.0 - t1) * c->x[i1] + t1 * c->x[i1 + 1]);
    float fy = (float)((1.0 - t1) * c->y[i1] + t1 * c->y[i1 + 1]);

    int ib = (s_back == s) ? i0 : path_cache_find_idx(c, s_back);
    double tb = (c->S[ib + 1] > c->S[ib]) ? (s_back - c->S[ib]) / (c->S[ib + 1] - c->S[ib]) : 0.0;
    if (tb < 0.0) tb = 0.0;
    if (tb > 1.0) tb = 1.0;
    float bx = (float)((1.0 - tb) * c->x[ib] + tb * c->x[ib + 1]);
    float by = (float)((1.0 - tb) * c->y[ib] + tb * c->y[ib + 1]);

    float dx = fx - bx;
    float dy = fy - by;
    float angle = atan2f(dy, dx);

    if (out_x) *out_x = px;
    if (out_y) *out_y = py;
    if (out_angle) *out_angle = angle;
    if (out_tun || out_prio) {
        uint8_t tun = 0, prio = 0;
        bezier_path_cache_attrs_at(c, s, &tun, &prio);
        if (out_tun) *out_tun = tun;
        if (out_prio) *out_prio = prio;
    }
    return true;
}

typedef struct {
    float x;
    float y;
    float angle;
    int prio;
    int luxor_dir_mask;
    float luxor_residual;
} MergedPreviewSkull;

/* Match ZuLuxer/src/zumaluxorport.c zlp_decompose_angle (B=1, L=2, R=4, T=8; cardinal snap 0.20 rad) */
static void zp_luxor_decompose_angle(float angle_ccw, int *out_bit, float *out_res) {
    const float two_pi = 2.0f * (float)M_PI;
    const float q = (float)M_PI * 0.25f;
    while (angle_ccw < 0.0f) angle_ccw += two_pi;
    while (angle_ccw >= two_pi) angle_ccw -= two_pi;
    int bit = 1;
    float res = 0.0f;
    if (angle_ccw < q) {
        bit = 1; res = angle_ccw;
    } else if (angle_ccw >= 7.0f * q) {
        bit = 1; res = angle_ccw - two_pi;
    } else if (angle_ccw < 3.0f * q) {
        bit = 4; res = angle_ccw - (float)M_PI * 0.5f;
    } else if (angle_ccw < 5.0f * q) {
        bit = 8; res = angle_ccw - (float)M_PI;
    } else {
        bit = 2; res = angle_ccw - (float)M_PI * 1.5f;
    }
    if (fabsf(res) < 0.20f) res = 0.0f;
    if (out_bit) *out_bit = bit;
    if (out_res) *out_res = res;
}

static void draw_luxor_hole_shadow_at(
    HDC mem_dc, float scx, float scy, float skull_x, float skull_y,
    int prio, float residual, float zoom, BYTE alpha, bool enable_cutout
) {
    if (g_has_luxor_hole_rot_img && g_luxor_hole_rot_img.width > 0 && g_luxor_hole_rot_rows >= 19) {
        float deg = residual * (180.0f / (float)M_PI);
        if (deg < -45.0f) deg = -45.0f;
        if (deg > 45.0f) deg = 45.0f;
        int frame = (int)floorf((deg + 45.0f) / 5.0f + 0.5f);
        if (frame < 0) frame = 0;
        if (frame >= g_luxor_hole_rot_rows) frame = g_luxor_hole_rot_rows - 1;
        int cel_h = g_luxor_hole_rot_img.height / g_luxor_hole_rot_rows;
        if (cel_h > 0) {
            draw_rotated_image_fast_cel(mem_dc, &g_luxor_hole_rot_img,
                                        frame * cel_h, cel_h, scx, scy,
                                        0.0f, zoom, alpha,
                                        skull_x, skull_y, prio, enable_cutout);
            return;
        }
    }
    if (g_has_luxor_hole_img && g_luxor_hole_img.width > 0) {
        draw_rotated_image_fast(mem_dc, &g_luxor_hole_img, scx, scy,
                                0.0f, zoom, alpha,
                                skull_x, skull_y, prio, enable_cutout);
    }
}

static void draw_luxor_pitcover_at(
    HDC mem_dc, float scx, float scy, float skull_x, float skull_y,
    int prio, int dir_mask, float residual, float zoom, BYTE alpha, bool enable_cutout
) {
    int m = dir_mask & 15;
    if (m == 0) m = 1;
    const CanvasImage *cover = g_has_luxor_pitcover_imgs[m]
        ? &g_luxor_pitcover_imgs[m]
        : (g_has_luxor_pitcover_imgs[1] ? &g_luxor_pitcover_imgs[1] : NULL);
    if (cover && cover->width > 0) {
        draw_rotated_image_fast(mem_dc, cover, scx, scy,
                                -residual, zoom, alpha,
                                skull_x, skull_y, prio, enable_cutout);
    }
}

/* Calculate & Merge Skulls at Endpoints of each curve (Zuma 20px merge threshold: dx*dx + dy*dy < 400.0f) */
static int collect_merged_preview_skulls(MergedPreviewSkull *skulls, int max_skulls) {
    if (!skulls || max_skulls <= 0) return 0;
    int skull_count = 0;

    for (int p = 0; p < g_path_count; ++p) {
        BezierPath *bp = &g_paths[p];
        if (bp->node_count < 1) continue;
        if (bp->has_zr_params && bp->zr_params.draw_pit == 0) continue;
        if (bp->node_count >= 2 && bp->cache.is_dirty) path_cache_update(bp);

        float end_x = 0.0f, end_y = 0.0f, end_angle = 0.0f;
        uint8_t end_tun = 0, end_prio = 0;
        double skull_eval_s = (bp->cache.total_length > 1.0) ? (bp->cache.total_length - 0.5) : bp->cache.total_length;
        if (bp->cache.count >= 2) {
            sample_path_point_and_tangent(bp, skull_eval_s, &end_x, &end_y, &end_angle, &end_tun, &end_prio);
            int last_idx = bp->cache.count - 1;
            end_x = bp->cache.x[last_idx];
            end_y = bp->cache.y[last_idx];
        } else {
            const BezierNode *last_n = &bp->nodes[bp->node_count - 1];
            end_x = last_n->x;
            end_y = last_n->y;
            bezier_path_cache_attrs_at(&bp->cache, skull_eval_s, &end_tun, &end_prio);
        }

        float skull_angle;
        if (bp->has_zr_params) {
            if (bp->zr_params.skull_rotation >= 0) {
                /* ZR skull_rotation (CCW + 180 deg) -> ZD CCW degrees -> negate for CW draw_rotated_image_fast */
                skull_angle = -(float)zr_skull_rot_to_zp(bp->zr_params.skull_rotation) * ((float)M_PI / 180.0f);
            } else {
                /* ZR Auto (-1): align skull mouth with incoming track tangent (overrides ZD skullrot) */
                skull_angle = end_angle + (float)(M_PI / 2.0);
            }
        } else {
            /* Per-skin skullrot override (live canvas or thumbnail variant) */
            ZpEffectiveMapAttrs eff_sr;
            zupather_get_effective_map_attrs_for(s_rendering_thumbnail ? s_thumbnail_variant_id : g_active_edit_variant, &eff_sr);
            if (eff_sr.has_skullrot) {
                /* Zuma Deluxe / ZuCompleluxe skullrot is CCW degrees (Sexy::Graphics::DrawImageRotated);
                 * negate for draw_rotated_image_fast which rotates CW for positive radians. */
                skull_angle = -eff_sr.skullrot * ((float)M_PI / 180.0f);
            } else if (bp->skullrot >= 0) {
                skull_angle = -(float)bp->skullrot * ((float)M_PI / 180.0f);
            } else {
                /* Default (when inactive): align skull mouth with incoming track tangent
                 * (ZD WayPointMgr::CalcPerp rot_CCW = -end_angle - PI/2 -> CW = end_angle + PI/2) */
                skull_angle = end_angle + (float)(M_PI / 2.0);
            }
        }

        int sprio = (int)end_prio;
        int lux_bit = 1;
        float lux_res = 0.0f;
        zp_luxor_decompose_angle(-skull_angle, &lux_bit, &lux_res);

        bool merged = false;
        for (int s = 0; s < skull_count; ++s) {
            float dx = skulls[s].x - end_x;
            float dy = skulls[s].y - end_y;
            if (dx * dx + dy * dy < 400.0f) {
                if (sprio > skulls[s].prio) {
                    skulls[s].prio = sprio;
                }
                skulls[s].luxor_dir_mask |= lux_bit;
                if (skulls[s].luxor_dir_mask != lux_bit) {
                    skulls[s].luxor_residual = 0.0f;
                }
                merged = true;
                break;
            }
        }

        if (!merged && skull_count < max_skulls) {
            skulls[skull_count].x = end_x;
            skulls[skull_count].y = end_y;
            skulls[skull_count].angle = skull_angle;
            skulls[skull_count].prio = sprio;
            skulls[skull_count].luxor_dir_mask = lux_bit;
            skulls[skull_count].luxor_residual = lux_res;
            skull_count++;
        }
    }

    return skull_count;
}

static void draw_sprites_at_priority(HDC mem_dc, const RECT *rc_canvas, int p, float zoom) {
    if (!s_rendering_thumbnail && !g_show_sprite) return;
    int sp_idx_list[MAX_SPRITES];
    int sp_match_cnt = 0;
    for (int i = 0; i < g_sprite_count; ++i) {
        if (s_rendering_thumbnail
                ? !zupather_match_when(g_sprites[i].when_expr, s_thumbnail_variant_id ? s_thumbnail_variant_id : "")
                : !zupather_should_render_when(g_sprites[i].when_expr)) {
            continue;
        }
        if (overlay_effective_pri(g_sprites[i].pri) == p) {
            sp_idx_list[sp_match_cnt++] = i;
        }
    }
    for (int a = 0; a < sp_match_cnt - 1; ++a) {
        for (int b = a + 1; b < sp_match_cnt; ++b) {
            if (g_sprites[sp_idx_list[a]].xml_order > g_sprites[sp_idx_list[b]].xml_order ||
                (g_sprites[sp_idx_list[a]].xml_order == g_sprites[sp_idx_list[b]].xml_order &&
                 sp_idx_list[a] > sp_idx_list[b])) {
                int tmp = sp_idx_list[a];
                sp_idx_list[a] = sp_idx_list[b];
                sp_idx_list[b] = tmp;
            }
        }
    }
    for (int k = 0; k < sp_match_cnt; ++k) {
        LevelSprite *sp = &g_sprites[sp_idx_list[k]];
        draw_sprite_masked(mem_dc, rc_canvas, sp, p, zoom);
    }
}

static void render_placed_overlays_prio(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th,
                                        int min_pri_filter, int max_pri_filter,
                                        int *out_hovered_co_idx, int *out_adjusting_co_idx,
                                        int *out_hovered_sp_idx, int *out_adjusting_sp_idx);

/* Render Level Preview Simulation: Adaptive-color rolling ball trains & merged skulls */
static void render_level_preview_simulation(
    HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th,
    int min_pri_filter, int max_pri_filter,
    int *out_hovered_co_idx, int *out_adjusting_co_idx,
    int *out_hovered_sp_idx, int *out_adjusting_sp_idx
) {
    if (!g_has_canvas) return;

    load_level_preview_assets();
    load_default_cutout_sprite();
    load_default_sprite_sprite();

    /* 1. Calculate & Merge Skulls at Endpoints */
    MergedPreviewSkull skulls[MAX_PATHS];
    int skull_count = collect_merged_preview_skulls(skulls, MAX_PATHS);

    /* 2. Collect Simulation Balls across all Curves */
    typedef struct {
        float x;
        float y;
        float angle;
        int color_idx;
        int prio;
        int spawn_idx;
        BYTE alpha;
        double dist;
    } SimBall;

    static SimBall s_sim_balls[8192];
    int sim_ball_count = 0;

    int min_pri = 0;
    int max_pri = 1;

    for (int s = 0; s < skull_count; ++s) {
        if (skulls[s].prio < min_pri) min_pri = skulls[s].prio;
        if (skulls[s].prio > max_pri) max_pri = skulls[s].prio;
    }

    for (int i = 0; i < g_sprite_count; ++i) {
        int p = overlay_effective_pri(g_sprites[i].pri);
        if (p < min_pri) min_pri = p;
        if (p > max_pri) max_pri = p;
    }

    for (int i = 0; i < g_cutout_count; ++i) {
        int p = overlay_effective_pri(g_cutouts[i].pri);
        if (p < min_pri) min_pri = p;
        if (p > max_pri) max_pri = p;
    }

    int color_count = (g_preview_ball_color_count > 0) ? g_preview_ball_color_count : DEFAULT_PREVIEW_BALL_COLORS;
    const double ball_wp_spacing = 32.0; /* 32 waypoints per ball in Zuma Deluxe */
    const double wave_wp_gap = 256.0;

    for (int p = 0; p < g_path_count; ++p) {
        BezierPath *bp = &g_paths[p];
        if (bp->node_count < 2) continue;
        if (!path_cache_ensure_resampled(bp)) continue;

        int curve_color_count = color_count;
        if (bp->has_zr_params && bp->zr_params.num_colors >= 1) {
            curve_color_count = (bp->zr_params.num_colors < color_count) ? bp->zr_params.num_colors : color_count;
        }
        const double wave_wp_period = (double)curve_color_count * ball_wp_spacing + wave_wp_gap;

        const ResampledPathPoint *pts = bp->cache.resampled_pts;
        int wp_count = bp->cache.resampled_count;
        if (!pts || wp_count < 2) continue;

        double max_wp = (double)(wp_count - 1);
        double max_sim_wp = (double)g_preview_anim_distance;

        int k_min = (int)floor((max_sim_wp - max_wp - wave_wp_period) / wave_wp_period);
        if (k_min < 0) k_min = 0;
        int k_max = (int)ceil(max_sim_wp / wave_wp_period) + 1;

        for (int k = k_min; k <= k_max; ++k) {
            double leader_w = max_sim_wp - (double)k * wave_wp_period;

            for (int b = 0; b < curve_color_count; ++b) {
                double ball_w = leader_w - (double)b * ball_wp_spacing;
                if (ball_w >= 0.0 && ball_w <= max_wp) {
                    int i0 = (int)floor(ball_w);
                    if (i0 < 0) i0 = 0;
                    if (i0 >= wp_count - 1) i0 = wp_count - 2;
                    int i1 = i0 + 1;
                    double frac = ball_w - (double)i0;
                    if (frac < 0.0) frac = 0.0;
                    if (frac > 1.0) frac = 1.0;

                    double ball_s;
                    if (pts[i1].is_teleport_bridge) {
                        /* Instant portal jump across teleport span */
                        ball_s = (frac < 0.5) ? (double)pts[i0].arc_s : (double)pts[i1].arc_s;
                    } else {
                        /* Smooth sub-waypoint arc-length interpolation */
                        ball_s = (1.0 - frac) * (double)pts[i0].arc_s + frac * (double)pts[i1].arc_s;
                    }

                    float bx, by, b_angle;
                    uint8_t tun = 0, prio = 0;
                    if (sample_path_point_and_tangent(bp, ball_s, &bx, &by, &b_angle, &tun, &prio)) {
                        if (sim_ball_count < 8192) {
                            int bprio = (int)prio;
                            if (bprio < min_pri) min_pri = bprio;
                            if (bprio > max_pri) max_pri = bprio;

                            /* 90 degrees CCW rotation: angle = b_angle - PI/2 */
                            float angle = b_angle - (float)(M_PI / 2.0);

                            s_sim_balls[sim_ball_count].x = bx;
                            s_sim_balls[sim_ball_count].y = by;
                            s_sim_balls[sim_ball_count].angle = angle;
                            s_sim_balls[sim_ball_count].color_idx = b;
                            s_sim_balls[sim_ball_count].prio = bprio;
                            s_sim_balls[sim_ball_count].spawn_idx = k * curve_color_count + b;
                            s_sim_balls[sim_ball_count].alpha = 255;
                            s_sim_balls[sim_ball_count].dist = ball_s;
                            sim_ball_count++;
                        }
                    }
                }
            }
        }
    }

    /* 3. Render Sprites/Cutouts, Skulls, and Balls interleaved by Priority within [min_pri_filter, max_pri_filter] */
    static int s_active_prios[MAX_PATHS + MAX_SPRITES + MAX_CUTOUTS + 8192 + 4];
    int active_prio_cnt = 0;
    for (int s = 0; s < skull_count; ++s) {
        s_active_prios[active_prio_cnt++] = skulls[s].prio;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        s_active_prios[active_prio_cnt++] = overlay_effective_pri(g_sprites[i].pri);
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        s_active_prios[active_prio_cnt++] = overlay_effective_pri(g_cutouts[i].pri);
    }
    for (int i = 0; i < sim_ball_count; ++i) {
        s_active_prios[active_prio_cnt++] = s_sim_balls[i].prio;
    }

    int unique_prios[256];
    int unique_cnt = 0;
    for (int idx = 0; idx < active_prio_cnt; ++idx) {
        int val = s_active_prios[idx];
        if (val < min_pri_filter || val > max_pri_filter) continue;
        bool dup = false;
        for (int u = 0; u < unique_cnt; ++u) {
            if (unique_prios[u] == val) { dup = true; break; }
        }
        if (!dup && unique_cnt < 256) {
            int pos = unique_cnt;
            while (pos > 0 && unique_prios[pos - 1] > val) {
                unique_prios[pos] = unique_prios[pos - 1];
                pos--;
            }
            unique_prios[pos] = val;
            unique_cnt++;
        }
    }

    for (int ui = 0; ui < unique_cnt; ++ui) {
        int p = unique_prios[ui];

        /* A. Sprites & Cutouts with priority p (respects Show Sprite, Show Cutout, when, hover/selection) */
        render_placed_overlays_prio(mem_dc, rc_canvas, th, p, p,
                                    out_hovered_co_idx, out_adjusting_co_idx,
                                    out_hovered_sp_idx, out_adjusting_sp_idx);

        /* B. Skulls / Luxor pyramid hole shadows at curve endpoints with priority p (Above sprites, below balls) */
        if (g_show_skull) {
            if (g_luxor_pyramid_mode) {
                for (int s = 0; s < skull_count; ++s) {
                    if (skulls[s].prio != p) continue;
                    float scx = (float)rc_canvas->left + skulls[s].x * g_zoom;
                    float scy = (float)rc_canvas->top + skulls[s].y * g_zoom;
                    draw_luxor_hole_shadow_at(mem_dc, scx, scy, skulls[s].x, skulls[s].y,
                                              skulls[s].prio, skulls[s].luxor_residual,
                                              g_zoom, 255, g_show_cutout);
                }
            } else if (g_has_skull_img) {
                for (int s = 0; s < skull_count; ++s) {
                    if (skulls[s].prio != p) continue;
                    float scx = (float)rc_canvas->left + skulls[s].x * g_zoom;
                    float scy = (float)rc_canvas->top + skulls[s].y * g_zoom;
                    draw_rotated_image_fast(mem_dc, &g_skull_img, scx, scy,
                                            skulls[s].angle, g_zoom, 255,
                                            skulls[s].x, skulls[s].y,
                                            skulls[s].prio, g_show_cutout);
                }
            }
        }

        /* C1. 3D Ball Drop Shadows with priority p (only when 3D Rolling Balls is active) */
        if (g_3d_rolling_balls) {
            const CanvasImage *sh_img = get_3d_ball_shadow_img();
            if (sh_img && sh_img->width > 0) {
                for (int i = 0; i < sim_ball_count; ++i) {
                    if (s_sim_balls[i].prio != p) continue;
                    int b = s_sim_balls[i].color_idx;
                    if (b >= 0 && b < color_count && g_has_ball_imgs[b]) {
                        float ball_d = (float)((g_ball_imgs[b].width > 0) ? g_ball_imgs[b].width : 32);
                        float sh_scale = g_zoom * (ball_d / (float)sh_img->width);
                        float sh_cx = s_sim_balls[i].x - 3.0f;
                        float sh_cy = s_sim_balls[i].y + 4.0f;
                        float sh_scx = (float)rc_canvas->left + sh_cx * g_zoom;
                        float sh_scy = (float)rc_canvas->top  + sh_cy * g_zoom;
                        draw_rotated_image_fast(mem_dc, sh_img, sh_scx, sh_scy,
                                                0.0f, sh_scale, 255,
                                                sh_cx, sh_cy,
                                                s_sim_balls[i].prio, g_show_cutout);
                    }
                }
            }
        }

        /* C2. Rolling Balls with priority p (Top within same p, optional Colorblind emblem) */
        for (int i = 0; i < sim_ball_count; ++i) {
            if (s_sim_balls[i].prio != p) continue;

            int b = s_sim_balls[i].color_idx;
            if (b >= 0 && b < color_count && g_has_ball_imgs[b]) {
                float scx = (float)rc_canvas->left + s_sim_balls[i].x * g_zoom;
                float scy = (float)rc_canvas->top + s_sim_balls[i].y * g_zoom;

                int rows = (g_ball_rows[b] > 1) ? g_ball_rows[b] : ((g_ball_imgs[b].height > g_ball_imgs[b].width && g_ball_imgs[b].width > 0) ? (g_ball_imgs[b].height / g_ball_imgs[b].width) : 1);
                const CanvasImage *ball_src = &g_ball_imgs[b];
                int eff_rows = rows;
                float ball_angle = 0.0f;
                int cel = 0;

                if (g_3d_rolling_balls) {
                    const CanvasImage *strip_3d = get_3d_rolling_ball_strip(b, &eff_rows);
                    if (strip_3d && eff_rows > 0) {
                        ball_src = strip_3d;
                    } else {
                        eff_rows = rows;
                    }
                }
                if (eff_rows > 1) {
                    /* Exact PopCap Zuma.exe Ball::DrawBase (0x00403e20): 1 cel per 1 waypoint */
                    cel = ((int)floor(s_sim_balls[i].dist) + s_sim_balls[i].spawn_idx * 7) % eff_rows;
                    if (cel < 0) cel += eff_rows;
                    ball_angle = s_sim_balls[i].angle;
                } else {
                    cel = 0;
                    ball_angle = 0.0f;
                }

                int cel_h = (eff_rows > 1) ? ball_src->width : ball_src->height;
                int cel_y = cel * cel_h;

                draw_rotated_image_fast_cel(mem_dc, ball_src, cel_y, cel_h, scx, scy,
                                            ball_angle, g_zoom, 255,
                                            s_sim_balls[i].x, s_sim_balls[i].y,
                                            s_sim_balls[i].prio, g_show_cutout);

                if (g_colorblind_mode) {
                    if (!g_has_cb_symbol_imgs[0]) {
                        load_colorblind_symbols();
                    }
                    int cb_idx = get_preview_ball_cb_index(b);
                    if (cb_idx >= 0 && cb_idx < COLORBLIND_SYMBOL_COUNT && g_has_cb_symbol_imgs[cb_idx]) {
                        const CanvasImage *sym = &g_cb_symbol_imgs[cb_idx];
                        float ball_d = (float)((g_ball_imgs[b].width > 0) ? g_ball_imgs[b].width : cel_h);
                        float cb_scale = g_zoom * ((sym->height > 0) ? (ball_d / (float)sym->height) : 1.0f);
                        float cb_angle = (eff_rows > 1) ? s_sim_balls[i].angle : 0.0f;
                        draw_rotated_image_fast(mem_dc, sym, scx, scy,
                                                cb_angle, cb_scale, 255,
                                                s_sim_balls[i].x, s_sim_balls[i].y,
                                                s_sim_balls[i].prio, g_show_cutout);
                    }
                }
            }
        }

        /* D. Luxor pyramid pitcover arches OVER rolling balls within priority p */
        if (g_show_skull && g_luxor_pyramid_mode) {
            for (int s = 0; s < skull_count; ++s) {
                if (skulls[s].prio != p) continue;
                float scx = (float)rc_canvas->left + skulls[s].x * g_zoom;
                float scy = (float)rc_canvas->top + skulls[s].y * g_zoom;
                draw_luxor_pitcover_at(mem_dc, scx, scy, skulls[s].x, skulls[s].y,
                                       skulls[s].prio, skulls[s].luxor_dir_mask,
                                       skulls[s].luxor_residual, g_zoom, 255, g_show_cutout);
            }
        }
    }
}

static COLORREF parse_hex_colorref(const char *s, COLORREF fallback) {
    if (!s || !s[0]) return fallback;
    const char *p = s;
    if (p[0] == '#') p++;
    else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    if (!isxdigit((unsigned char)*p)) return fallback;
    unsigned long rgb = strtoul(p, NULL, 16);
    BYTE r = (BYTE)((rgb >> 16) & 0xFF);
    BYTE g = (BYTE)((rgb >> 8) & 0xFF);
    BYTE b = (BYTE)(rgb & 0xFF);
    return RGB(r, g, b);
}

/* Exact PopCap Zuma.exe DrawSpace (0x00407160): vertically scrolling nebula1 + 1,000 3-tier stars */
static void draw_zuma_space_bg_direct(
    uint32_t *dst_bits, int dst_stride, int dst_w, int dst_h,
    int clip_l, int clip_t, int clip_r, int clip_b,
    int canvas_x, int canvas_y, int canvas_w_logical, int canvas_h_logical,
    float zoom, bool deterministic_thumb
) {
    if (!dst_bits || dst_w <= 0 || dst_h <= 0 || canvas_w_logical <= 0 || canvas_h_logical <= 0) return;
    if (!g_has_nebula_img) load_zuma_nebula_asset();

    int cl = ZP_IMAX(0, ZP_IMAX(clip_l, canvas_x));
    int ct = ZP_IMAX(0, ZP_IMAX(clip_t, canvas_y));
    int cr = ZP_IMIN(dst_w, ZP_IMIN(clip_r, canvas_x + (int)roundf((float)canvas_w_logical * zoom)));
    int cb = ZP_IMIN(dst_h, ZP_IMIN(clip_b, canvas_y + (int)roundf((float)canvas_h_logical * zoom)));
    if (cl >= cr || ct >= cb) return;

    /* Solid cosmic black base (matches FUN_00407160 fallback when nebula1 is absent) */
    for (int y = ct; y < cb; ++y) {
        uint32_t *row = dst_bits + y * dst_stride;
        for (int x = cl; x < cr; ++x) row[x] = 0xFF000000u;
    }

    int star_cnt = 0, sw = canvas_w_logical, sh = canvas_h_logical;
    uint32_t update_cnt = 0;
    const ZpSpaceStar *stars = zupather_space_get_stars(&star_cnt, &sw, &sh, &update_cnt);
    if (deterministic_thumb) update_cnt = 0;

    if (g_has_nebula_img && g_nebula_img.bits && g_nebula_img.width > 0 && g_nebula_img.height > 0) {
        int neb_log_w = canvas_w_logical;
        int neb_log_h = (int)round((double)g_nebula_img.height * ((double)canvas_w_logical / (double)g_nebula_img.width));
        if (neb_log_h < canvas_h_logical) neb_log_h = canvas_h_logical;
        if (neb_log_h > 0) {
            int y_off = (int)((update_cnt >> 2) % (uint32_t)neb_log_h);
            int dw = (int)roundf((float)neb_log_w * zoom);
            int dh = (int)roundf((float)neb_log_h * zoom);
            if (dw < 1) dw = 1;
            if (dh < 1) dh = 1;
            const int tiles[3] = { y_off - neb_log_h, y_off, y_off + neb_log_h };
            for (int ti = 0; ti < 3; ++ti) {
                int dy = canvas_y + (int)roundf((float)tiles[ti] * zoom);
                if (dy >= cb || dy + dh <= ct) continue;
                blit_pbgra_scaled_direct_ex(
                    dst_bits, dst_stride, dst_w, dst_h,
                    cl, ct, cr, cb,
                    (const uint32_t *)g_nebula_img.bits, g_nebula_img.width,
                    g_nebula_img.width, g_nebula_img.height,
                    canvas_x, dy, dw, dh,
                    255, NULL, true
                );
            }
        }
    }

    /* Draw all 1,000 stars on top as 1x1 logical canvas pixels scaled by zoom */
    if (stars && star_cnt > 0) {
        int s_sz = (int)roundf(zoom);
        if (s_sz < 1) s_sz = 1;
        float sx_scale = (sw > 0) ? ((float)canvas_w_logical / (float)sw) : 1.0f;
        float sy_scale = (sh > 0) ? ((float)canvas_h_logical / (float)sh) : 1.0f;
        for (int i = 0; i < star_cnt; ++i) {
            int px = canvas_x + (int)roundf(stars[i].x * sx_scale * zoom);
            int py = canvas_y + (int)roundf(stars[i].y * sy_scale * zoom);
            uint32_t col = stars[i].color;
            int x0 = ZP_IMAX(cl, px);
            int y0 = ZP_IMAX(ct, py);
            int x1 = ZP_IMIN(cr, px + s_sz);
            int y1 = ZP_IMIN(cb, py + s_sz);
            for (int y = y0; y < y1; ++y) {
                uint32_t *row = dst_bits + y * dst_stride;
                for (int x = x0; x < x1; ++x) row[x] = col;
            }
        }
    }
}

bool render_zupather_level_thumbnail_for_variant(const char *dest_jpg_path, const char *variant_id) {
    if (!dest_jpg_path || !dest_jpg_path[0] || !g_has_canvas) return false;
    s_thumbnail_variant_id = (variant_id && variant_id[0]) ? variant_id : "";

    load_level_preview_assets();
    load_default_cutout_sprite();
    load_default_sprite_sprite();

    int cw = (g_canvas_w > 0) ? g_canvas_w : 640;
    int ch = (g_canvas_h > 0) ? g_canvas_h : 480;
    RECT rc_canvas = { 0, 0, cw, ch };

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cw;
    bmi.bmiHeader.biHeight = -ch; /* Top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC mem_dc = CreateCompatibleDC(NULL);
    if (!mem_dc) return false;

    uint32_t *bits = NULL;
    HBITMAP hbm = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    if (!hbm || !bits) {
        if (hbm) DeleteObject(hbm);
        DeleteDC(mem_dc);
        return false;
    }
    HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, hbm);

    /* Base background fill (opaque black, dev bgcolor, or real Zuma Deluxe scrolling nebula + 1,000 stars) */
    ZpEffectiveMapAttrs thumb_eff;
    zupather_get_effective_map_attrs_for(variant_id, &thumb_eff);
    bool thumb_is_space = thumb_eff.is_space || g_map_is_space;
    if (thumb_is_space) {
        draw_zuma_space_bg_direct(bits, cw, cw, ch, 0, 0, cw, ch, 0, 0, cw, ch, 1.0f, true);
    } else {
        COLORREF bg_col = (thumb_eff.has_bgcolor && thumb_eff.bgcolor[0])
                          ? parse_hex_colorref(thumb_eff.bgcolor, RGB(0, 0, 0))
                          : ((g_dev_has_bgcolor && g_dev_bgcolor[0])
                             ? parse_hex_colorref(g_dev_bgcolor, RGB(0, 0, 0))
                             : RGB(0, 0, 0));
        HBRUSH bg_brush = CreateSolidBrush(bg_col);
        FillRect(mem_dc, &rc_canvas, bg_brush);
        DeleteObject(bg_brush);
    }

    if (!thumb_is_space && g_has_bg_image && g_canvas_img.hbm && g_canvas_img.hdc_mem) {
        int place_x = 0, place_y = 0, place_w = g_canvas_img.width, place_h = g_canvas_img.height;
        get_canvas_image_dest_rect(
            cw, ch,
            g_canvas_img.width, g_canvas_img.height,
            g_canvas_fit_mode, g_canvas_alignment,
            &place_x, &place_y, &place_w, &place_h
        );
        BLENDFUNCTION bf_100 = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        GdiAlphaBlend(mem_dc, place_x, place_y, place_w, place_h,
                      g_canvas_img.hdc_mem, 0, 0, g_canvas_img.width, g_canvas_img.height, bf_100);
    }

    MergedPreviewSkull skulls[MAX_PATHS];
    int skull_count = collect_merged_preview_skulls(skulls, MAX_PATHS);

    int max_p = 9;
    for (int s = 0; s < skull_count; ++s) {
        if (skulls[s].prio > max_p) max_p = skulls[s].prio;
    }

    s_rendering_thumbnail = true;
    for (int p = 0; p <= max_p; ++p) {
        if (p <= 9) {
            draw_sprites_at_priority(mem_dc, &rc_canvas, p, 1.0f);
        }
        if (g_luxor_pyramid_mode) {
            for (int s = 0; s < skull_count; ++s) {
                if (skulls[s].prio != p) continue;
                draw_luxor_hole_shadow_at(mem_dc, skulls[s].x, skulls[s].y,
                                          skulls[s].x, skulls[s].y,
                                          skulls[s].prio, skulls[s].luxor_residual,
                                          1.0f, 255, true);
                draw_luxor_pitcover_at(mem_dc, skulls[s].x, skulls[s].y,
                                       skulls[s].x, skulls[s].y,
                                       skulls[s].prio, skulls[s].luxor_dir_mask,
                                       skulls[s].luxor_residual, 1.0f, 255, true);
            }
        } else if (g_has_skull_img) {
            for (int s = 0; s < skull_count; ++s) {
                if (skulls[s].prio != p) continue;
                draw_rotated_image_fast(mem_dc, &g_skull_img,
                                        skulls[s].x, skulls[s].y,
                                        skulls[s].angle, 1.0f, 255,
                                        skulls[s].x, skulls[s].y,
                                        skulls[s].prio, true);
            }
        }
    }
    s_rendering_thumbnail = false;
    s_thumbnail_variant_id = NULL;

#if defined(_WIN32) && !defined(__APPLE__)
    GdiFlush();
#endif

    /* Ensure all pixels have opaque 0xFF alpha before 4:3 crop/downsample + JPEG encode */
    size_t total_px = (size_t)cw * (size_t)ch;
    for (size_t i = 0; i < total_px; ++i) {
        bits[i] |= 0xFF000000U;
    }

    /* 4:3 aspect-fill center crop */
    int crop_x = 0, crop_y = 0, crop_w = cw, crop_h = ch;
    if (cw * 3 > ch * 4) {
        crop_h = ch;
        crop_w = (ch * 4 + 1) / 3;
        if (crop_w > cw) crop_w = cw;
        crop_x = (cw - crop_w) / 2;
    } else if (cw * 3 < ch * 4) {
        crop_w = cw;
        crop_h = (cw * 3 + 2) / 4;
        if (crop_h > ch) crop_h = ch;
        crop_y = (ch - crop_h) / 2;
    }

    const int out_w = 320;
    const int out_h = 240;
    uint32_t *thumb_bits = (uint32_t*)malloc((size_t)out_w * (size_t)out_h * sizeof(uint32_t));
    bool ok = false;

    if (thumb_bits) {
        for (int ty = 0; ty < out_h; ++ty) {
            double sy0_f = (double)crop_y + ((double)ty * (double)crop_h) / (double)out_h;
            double sy1_f = (double)crop_y + ((double)(ty + 1) * (double)crop_h) / (double)out_h;
            int iy0 = (int)floor(sy0_f);
            int iy1 = (int)ceil(sy1_f);
            if (iy0 < 0) iy0 = 0;
            if (iy1 <= iy0) iy1 = iy0 + 1;
            if (iy1 > ch) iy1 = ch;
            if (iy0 >= ch) iy0 = ch - 1;

            for (int tx = 0; tx < out_w; ++tx) {
                if (crop_w < out_w || crop_h < out_h) {
                    double sx_f = (double)crop_x + (((double)tx + 0.5) * (double)crop_w) / (double)out_w - 0.5;
                    double sy_f = (double)crop_y + (((double)ty + 0.5) * (double)crop_h) / (double)out_h - 0.5;
                    int ix = (int)floor(sx_f);
                    int iy = (int)floor(sy_f);
                    double fx = sx_f - (double)ix;
                    double fy = sy_f - (double)iy;
                    if (ix < 0) { ix = 0; fx = 0.0; }
                    if (iy < 0) { iy = 0; fy = 0.0; }
                    int ix_n = (ix + 1 < cw) ? (ix + 1) : ix;
                    int iy_n = (iy + 1 < ch) ? (iy + 1) : iy;

                    uint32_t p00 = bits[(size_t)iy * cw + ix];
                    uint32_t p10 = bits[(size_t)iy * cw + ix_n];
                    uint32_t p01 = bits[(size_t)iy_n * cw + ix];
                    uint32_t p11 = bits[(size_t)iy_n * cw + ix_n];

                    double w00 = (1.0 - fx) * (1.0 - fy);
                    double w10 = fx * (1.0 - fy);
                    double w01 = (1.0 - fx) * fy;
                    double w11 = fx * fy;

                    uint32_t r = (uint32_t)round(((p00 >> 16) & 0xFF) * w00 + ((p10 >> 16) & 0xFF) * w10 + ((p01 >> 16) & 0xFF) * w01 + ((p11 >> 16) & 0xFF) * w11);
                    uint32_t g = (uint32_t)round(((p00 >> 8) & 0xFF) * w00 + ((p10 >> 8) & 0xFF) * w10 + ((p01 >> 8) & 0xFF) * w01 + ((p11 >> 8) & 0xFF) * w11);
                    uint32_t b = (uint32_t)round((p00 & 0xFF) * w00 + (p10 & 0xFF) * w10 + (p01 & 0xFF) * w01 + (p11 & 0xFF) * w11);
                    if (r > 255) r = 255;
                    if (g > 255) g = 255;
                    if (b > 255) b = 255;
                    thumb_bits[(size_t)ty * out_w + tx] = 0xFF000000U | (r << 16) | (g << 8) | b;
                } else {
                    double sx0_f = (double)crop_x + ((double)tx * (double)crop_w) / (double)out_w;
                    double sx1_f = (double)crop_x + ((double)(tx + 1) * (double)crop_w) / (double)out_w;
                    int ix0 = (int)floor(sx0_f);
                    int ix1 = (int)ceil(sx1_f);
                    if (ix0 < 0) ix0 = 0;
                    if (ix1 <= ix0) ix1 = ix0 + 1;
                    if (ix1 > cw) ix1 = cw;
                    if (ix0 >= cw) ix0 = cw - 1;

                    uint64_t sum_r = 0, sum_g = 0, sum_b = 0, cnt = 0;
                    for (int sy = iy0; sy < iy1; ++sy) {
                        const uint32_t *row = bits + (size_t)sy * cw;
                        for (int sx = ix0; sx < ix1; ++sx) {
                            uint32_t px = row[sx];
                            sum_r += (px >> 16) & 0xFF;
                            sum_g += (px >> 8) & 0xFF;
                            sum_b += px & 0xFF;
                            cnt++;
                        }
                    }
                    uint32_t r = (uint32_t)((sum_r + cnt / 2) / cnt);
                    uint32_t g = (uint32_t)((sum_g + cnt / 2) / cnt);
                    uint32_t b = (uint32_t)((sum_b + cnt / 2) / cnt);
                    thumb_bits[(size_t)ty * out_w + tx] = 0xFF000000U | (r << 16) | (g << 8) | b;
                }
            }
        }

        CanvasImage thumb_img;
        memset(&thumb_img, 0, sizeof(thumb_img));
        thumb_img.width = out_w;
        thumb_img.height = out_h;
        thumb_img.orig_width = out_w;
        thumb_img.orig_height = out_h;
        thumb_img.bits = thumb_bits;
        thumb_img.first_frame_bits = thumb_bits;
        ok = image_export_to_file_ex(&thumb_img, dest_jpg_path, IMG_EXPORT_JPG, false, out_w, out_h, 1);
        free(thumb_bits);
    }

    SelectObject(mem_dc, old_bm);
    DeleteObject(hbm);
    DeleteDC(mem_dc);
    return ok;
}

bool render_zupather_level_thumbnail_to_file(const char *dest_jpg_path) {
    const char *base_var = (g_level_variant_count > 0 && g_level_variants[0].id[0]) ? g_level_variants[0].id : "";
    return render_zupather_level_thumbnail_for_variant(dest_jpg_path, base_var);
}

/* Render Bezier Paths, Anchors, Handles, and Marquee Box */
static void render_bezier_curves(HDC mem_dc, const RECT *rc_canvas, int client_w, int work_h, const ThemeColors *th) {
    if (!g_has_canvas) return;

    for (int p = 0; p < g_path_count; ++p) {
        BezierPath *bp = &g_paths[p];
        if (bp->node_count < 1) continue;

        bool is_active_path = (p == g_active_path_idx);
        bool has_selected_node = false;
        for (int i = 0; i < bp->node_count; ++i) {
            if (bp->nodes[i].selected) {
                has_selected_node = true;
                break;
            }
        }
        bool is_selected_path = !is_active_path && has_selected_node;

        /* 3 Sifat Status Path:
         * 1. Deselected: Warna abu-abu (Grey)
         * 2. Selected:   Warna kuning setengah (Muted Amber Yellow)
         * 3. Active:     Warna kuning penuh (Vibrant Gold Yellow)
         */
        COLORREF curve_col;
        int pen_width;
        COLORREF arrow_col;

        if (is_active_path) {
            curve_col = RGB(255, 215, 0);  /* Active: Kuning Penuh */
            pen_width = 2;
            arrow_col = RGB(255, 220, 25);
        } else if (is_selected_path) {
            curve_col = RGB(195, 160, 35); /* Selected: Kuning Setengah */
            pen_width = 2;
            arrow_col = RGB(195, 160, 35);
        } else {
            curve_col = (g_current_theme == THEME_DARK) ? RGB(115, 122, 134) : RGB(150, 156, 166); /* Deselected: Abu-abu */
            pen_width = 1;
            arrow_col = (g_current_theme == THEME_DARK) ? RGB(95, 102, 114) : RGB(135, 142, 152);
        }

        HPEN handle_pen = CreatePen(PS_SOLID, 1, is_active_path ? RGB(230, 195, 20) : (is_selected_path ? RGB(180, 150, 30) : RGB(150, 155, 165)));
        HPEN start_pen  = CreatePen(PS_SOLID, 1, RGB(40, 180, 80));
        HPEN end_pen    = CreatePen(PS_SOLID, 1, RGB(220, 60, 60));
        HBRUSH anchor_act_br = CreateSolidBrush(RGB(255, 215, 0));  /* Active node: Kuning Penuh */
        HBRUSH anchor_sel_br = CreateSolidBrush(RGB(195, 160, 35)); /* Selected node: Kuning Setengah / Amber */
        HBRUSH anchor_def_br = CreateSolidBrush(is_active_path ? RGB(255, 255, 255) : (is_selected_path ? RGB(210, 205, 180) : RGB(170, 175, 185)));
        HBRUSH handle_br = CreateSolidBrush(RGB(255, 215, 0));
        HPEN anchor_pen = CreatePen(PS_SOLID, 1, RGB(30, 35, 45));

        /* A. Render curve segments with attribute spans & priority color mixing */
        int select_state = is_active_path ? 2 : (is_selected_path ? 1 : 0);
        render_path_trajectory_with_spans(mem_dc, bp, rc_canvas, curve_col, pen_width, select_state);

        /* A1. Render Real-time Directional Flow Arrows */
        draw_curve_directional_arrows(mem_dc, bp, rc_canvas, arrow_col, select_state);

        /* A2. Render Active Attribute Drag Preview */
        if (is_active_path && g_var_dragging && is_curve_span_brush_submode(g_curve_submode)) {
            double s_min = (g_var_drag_s_start < g_var_drag_s_cur) ? g_var_drag_s_start : g_var_drag_s_cur;
            double s_max = (g_var_drag_s_start > g_var_drag_s_cur) ? g_var_drag_s_start : g_var_drag_s_cur;
            if (s_max > s_min + 0.5) {
                if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                    if (g_var_clamp_val >= 0.995f) {
                        draw_curve_span_teleport(mem_dc, bp, rc_canvas, s_min, s_max, pen_width, RGB(255, 255, 255));
                        POINT pa, pb;
                        if (get_curve_screen_point_at_s(bp, rc_canvas, s_min, &pa) &&
                            get_curve_screen_point_at_s(bp, rc_canvas, s_max, &pb)) {
                            HBRUSH port_br = CreateSolidBrush(RGB(255, 255, 255));
                            HPEN port_pen = CreatePen(PS_SOLID, 1, RGB(180, 180, 180));
                            HBRUSH old_br = (HBRUSH)SelectObject(mem_dc, port_br);
                            HPEN old_pen = (HPEN)SelectObject(mem_dc, port_pen);
                            int r = 4;
                            Ellipse(mem_dc, pa.x - r, pa.y - r, pa.x + r + 1, pa.y + r + 1);
                            Ellipse(mem_dc, pb.x - r, pb.y - r, pb.x + r + 1, pb.y + r + 1);
                            SelectObject(mem_dc, old_br);
                            SelectObject(mem_dc, old_pen);
                            DeleteObject(port_br);
                            DeleteObject(port_pen);
                        }
                    } else if (g_var_clamp_val < -0.005f) {
                        float op = fminf(1.0f, -g_var_clamp_val);
                        draw_curve_span_halo(mem_dc, bp, rc_canvas, s_min, s_max, RGB(255, 30, 30), op, pen_width + 4);
                        HPEN drag_pen = CreatePen(PS_SOLID, pen_width, RGB(255, 215, 0));
                        draw_curve_span_arc(mem_dc, bp, rc_canvas, s_min, s_max, drag_pen);
                        DeleteObject(drag_pen);
                    } else if (g_var_clamp_val > 0.005f) {
                        float op = fminf(1.0f, g_var_clamp_val);
                        draw_curve_span_halo(mem_dc, bp, rc_canvas, s_min, s_max, RGB(255, 255, 255), op, pen_width + 4);
                        HPEN drag_pen = CreatePen(PS_SOLID, pen_width, RGB(255, 215, 0));
                        draw_curve_span_arc(mem_dc, bp, rc_canvas, s_min, s_max, drag_pen);
                        DeleteObject(drag_pen);
                    } else {
                        /* Normal spacing (0.0): Core yellow active curve */
                        HPEN drag_pen = CreatePen(PS_SOLID, pen_width, RGB(255, 215, 0));
                        draw_curve_span_arc(mem_dc, bp, rc_canvas, s_min, s_max, drag_pen);
                        DeleteObject(drag_pen);
                    }
                } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
                    COLORREF drag_col = (g_var_tunnel_val == 1) ? RGB(255, 140, 40) : RGB(80, 200, 255);
                    if (g_var_tunnel_val == 1) {
                        draw_curve_span_dots(mem_dc, bp, rc_canvas, s_min, s_max, drag_col, pen_width);
                    } else {
                        HPEN drag_pen = CreatePen(PS_SOLID, pen_width, drag_col);
                        draw_curve_span_arc(mem_dc, bp, rc_canvas, s_min, s_max, drag_pen);
                        DeleteObject(drag_pen);
                    }
                } else {
                    COLORREF drag_col = get_priority_full_color(g_var_prio_val);
                    int drag_pen_w = get_priority_pen_width(pen_width, g_var_prio_val);
                    HPEN drag_pen = CreatePen(PS_SOLID, drag_pen_w, drag_col);
                    draw_curve_span_arc(mem_dc, bp, rc_canvas, s_min, s_max, drag_pen);
                    DeleteObject(drag_pen);
                }
            }
        }

        /* B. Render tangent handles strictly for the single active node */
        if (is_active_path) {
            HPEN old_p = (HPEN)SelectObject(mem_dc, handle_pen);
            HBRUSH old_b = (HBRUSH)SelectObject(mem_dc, handle_br);

            for (int i = 0; i < bp->node_count; ++i) {
                const BezierNode *n = &bp->nodes[i];
                if (!n->selected) continue;
                if (g_active_node_idx >= 0 && i != g_active_node_idx) continue; /* Strictly single active node */

                int ax = rc_canvas->left + (int)roundf(n->x * g_zoom);
                int ay = rc_canvas->top + (int)roundf(n->y * g_zoom);

                /* Outgoing handle */
                if (hypotf(n->hout_x, n->hout_y) > 0.5f) {
                    int hx = rc_canvas->left + (int)roundf((n->x + n->hout_x) * g_zoom);
                    int hy = rc_canvas->top + (int)roundf((n->y + n->hout_y) * g_zoom);
                    MoveToEx(mem_dc, ax, ay, NULL);
                    LineTo(mem_dc, hx, hy);
                    Ellipse(mem_dc, hx - 3, hy - 3, hx + 4, hy + 4);
                }

                /* Incoming handle */
                if (hypotf(n->hin_x, n->hin_y) > 0.5f) {
                    int hx = rc_canvas->left + (int)roundf((n->x + n->hin_x) * g_zoom);
                    int hy = rc_canvas->top + (int)roundf((n->y + n->hin_y) * g_zoom);
                    MoveToEx(mem_dc, ax, ay, NULL);
                    LineTo(mem_dc, hx, hy);
                    Ellipse(mem_dc, hx - 3, hy - 3, hx + 4, hy + 4);
                }
            }
            SelectObject(mem_dc, old_b);
            SelectObject(mem_dc, old_p);
        }

        /* C. Render anchors */
        HPEN old_p = (HPEN)SelectObject(mem_dc, anchor_pen);
        for (int i = 0; i < bp->node_count; ++i) {
            const BezierNode *n = &bp->nodes[i];
            int ax = rc_canvas->left + (int)roundf(n->x * g_zoom);
            int ay = rc_canvas->top + (int)roundf(n->y * g_zoom);

            bool is_act_node = (is_active_path && i == g_active_node_idx && n->selected);
            bool is_sel_node = n->selected && !is_act_node;

            HBRUSH br = is_act_node ? anchor_act_br : (is_sel_node ? anchor_sel_br : anchor_def_br);
            RECT rc_anchor = { ax - 3, ay - 3, ax + 4, ay + 4 };
            FillRect(mem_dc, &rc_anchor, br);
            FrameRect(mem_dc, &rc_anchor, (HBRUSH)GetStockObject(BLACK_BRUSH));

            /* First node: green start indicator; Last node: red end indicator */
            if (i == 0 && bp->node_count > 1) {
                HPEN op = (HPEN)SelectObject(mem_dc, start_pen);
                SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                Ellipse(mem_dc, ax - 7, ay - 7, ax + 8, ay + 8);
                SelectObject(mem_dc, op);
            } else if (i == bp->node_count - 1 && bp->node_count > 1) {
                HPEN op = (HPEN)SelectObject(mem_dc, end_pen);
                SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                Ellipse(mem_dc, ax - 7, ay - 7, ax + 8, ay + 8);
                SelectObject(mem_dc, op);
            }
        }
        SelectObject(mem_dc, old_p);

        DeleteObject(handle_pen);
        DeleteObject(start_pen);
        DeleteObject(end_pen);
        DeleteObject(anchor_act_br);
        DeleteObject(anchor_sel_br);
        DeleteObject(anchor_def_br);
        DeleteObject(handle_br);
        DeleteObject(anchor_pen);
    }

    /* D. Marquee rectangle */
    if (g_pen_drag_state == PEN_DRAG_MARQUEE) {
        int left = g_marquee_start_x < g_marquee_cur_x ? g_marquee_start_x : g_marquee_cur_x;
        int right = g_marquee_start_x > g_marquee_cur_x ? g_marquee_start_x : g_marquee_cur_x;
        int top = g_marquee_start_y < g_marquee_cur_y ? g_marquee_start_y : g_marquee_cur_y;
        int bottom = g_marquee_start_y > g_marquee_cur_y ? g_marquee_start_y : g_marquee_cur_y;
        int mw = right - left;
        int mh = bottom - top;
        if (mw > 0 && mh > 0) {
            COLORREF mq_col;
            switch (g_marquee_mode) {
                case MARQUEE_MODE_ADD:
                    mq_col = RGB(35, 185, 80);  /* Green for Add */
                    break;
                case MARQUEE_MODE_SUBTRACT:
                    mq_col = RGB(225, 55, 55);  /* Red for Deselect */
                    break;
                case MARQUEE_MODE_TOGGLE:
                    mq_col = RGB(175, 65, 220); /* Purple for Toggle */
                    break;
                case MARQUEE_MODE_REPLACE:
                default:
                    mq_col = th->text_accent_blue; /* Blue for Standard Replace */
                    break;
            }

            HDC fill_dc = CreateCompatibleDC(mem_dc);
            HBITMAP fill_bm = CreateCompatibleBitmap(mem_dc, mw, mh);
            HBITMAP old_fbm = (HBITMAP)SelectObject(fill_dc, fill_bm);
            HBRUSH fill_br = CreateSolidBrush(mq_col);
            RECT rc_fill = {0, 0, mw, mh};
            FillRect(fill_dc, &rc_fill, fill_br);
            DeleteObject(fill_br);

            BLENDFUNCTION bf = { AC_SRC_OVER, 0, 48, 0 };
            GdiAlphaBlend(mem_dc, left, top, mw, mh, fill_dc, 0, 0, mw, mh, bf);
            SelectObject(fill_dc, old_fbm);
            DeleteObject(fill_bm);
            DeleteDC(fill_dc);

            HPEN mq_pen = CreatePen(PS_SOLID, 1, mq_col);
            HPEN old_p = (HPEN)SelectObject(mem_dc, mq_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, left, top, right, bottom);
            SelectObject(mem_dc, old_p);
            DeleteObject(mq_pen);
        }
    }
}

/* Hover Reticles & Attribute Brush Badges (Drawn AFTER pri >= 10 overlays so overlays never occlude them) */
static void render_curve_hover_overlays(HDC mem_dc, const RECT *rc_canvas, int client_w, int work_h, const ThemeColors *th) {
    /* E. Prospective Path Segment Preview on Hover (Rubber-banding / Next Node Preview) - Draw Mode only */
    if (g_mode_curve && g_curve_submode == CURVE_SUBMODE_DRAW && g_has_canvas && g_mouse_screen_y >= TOOLBAR_HEIGHT && g_pen_drag_state == PEN_DRAG_NONE) {
        int hit_p = -1, hit_n = -1, hit_type = -1;
        bool is_hover_item = hit_test_bezier(g_mouse_screen_x, g_mouse_screen_y, rc_canvas, &hit_p, &hit_n, &hit_type);

        bool is_alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;
        int seg_p = -1, seg_idx = -1;
        float seg_t = 0.0f, seg_cx = 0.0f, seg_cy = 0.0f;
        bool is_hover_seg = false;
        if (!is_hover_item && is_alt_down) {
            is_hover_seg = hit_test_bezier_segment(g_mouse_screen_x, g_mouse_screen_y, rc_canvas, 8.0f, &seg_p, &seg_idx, &seg_t, &seg_cx, &seg_cy);
        }

        if (is_hover_seg) {
            g_hovered_curve_seg_path = seg_p;
            g_hovered_curve_seg_idx  = seg_idx;
            g_hovered_curve_seg_t    = seg_t;
            g_hovered_curve_seg_cx   = seg_cx;
            g_hovered_curve_seg_cy   = seg_cy;

            int isx = rc_canvas->left + (int)roundf(seg_cx * g_zoom);
            int isy = rc_canvas->top + (int)roundf(seg_cy * g_zoom);

            int r = 6;
            HBRUSH br_dot = CreateSolidBrush(RGB(0, 220, 255));
            HPEN pen_bdr = CreatePen(PS_SOLID, 2, RGB(15, 25, 45));
            HBRUSH old_b = (HBRUSH)SelectObject(mem_dc, br_dot);
            HPEN old_p = (HPEN)SelectObject(mem_dc, pen_bdr);

            Ellipse(mem_dc, isx - r, isy - r, isx + r + 1, isy + r + 1);

            HPEN pen_plus = CreatePen(PS_SOLID, 2, RGB(15, 25, 45));
            SelectObject(mem_dc, pen_plus);
            MoveToEx(mem_dc, isx - 3, isy, NULL);
            LineTo(mem_dc, isx + 4, isy);
            MoveToEx(mem_dc, isx, isy - 3, NULL);
            LineTo(mem_dc, isx, isy + 4);

            SelectObject(mem_dc, old_b);
            SelectObject(mem_dc, old_p);
            DeleteObject(br_dot);
            DeleteObject(pen_bdr);
            DeleteObject(pen_plus);

            char badge_str[128];
            snprintf(badge_str, sizeof(badge_str), "+Insert Node (Alt+LMB) [%.0f, %.0f]", seg_cx, seg_cy);
            SelectObject(mem_dc, g_font_mono_bold);
            SIZE b_sz;
            GetTextExtentPoint32A(mem_dc, badge_str, (int)strlen(badge_str), &b_sz);

            int badge_pad_x = 8;
            int badge_pad_y = 4;
            int badge_w = b_sz.cx + badge_pad_x * 2;
            int badge_h = b_sz.cy + badge_pad_y * 2;
            int badge_x = isx + 12;
            int badge_y = isy - badge_h - 6;
            if (badge_y < rc_canvas->top + 6) badge_y = isy + 14;
            if (badge_x + badge_w > rc_canvas->right - 6) badge_x = isx - badge_w - 12;

            RECT rc_badge_bg = { badge_x, badge_y, badge_x + badge_w, badge_y + badge_h };
            HBRUSH br_badge = CreateSolidBrush(RGB(15, 25, 45));
            HPEN pen_badge = CreatePen(PS_SOLID, 1, RGB(0, 220, 255));
            HBRUSH old_bb = (HBRUSH)SelectObject(mem_dc, br_badge);
            HPEN old_bp = (HPEN)SelectObject(mem_dc, pen_badge);
            RoundRect(mem_dc, rc_badge_bg.left, rc_badge_bg.top, rc_badge_bg.right, rc_badge_bg.bottom, 6, 6);
            SelectObject(mem_dc, old_bb);
            SelectObject(mem_dc, old_bp);
            DeleteObject(br_badge);
            DeleteObject(pen_badge);

            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, RGB(0, 220, 255));
            RECT rc_badge_txt = { badge_x, badge_y, badge_x + badge_w, badge_y + badge_h };
            DrawTextA(mem_dc, badge_str, -1, &rc_badge_txt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            g_hovered_curve_seg_path = -1;
            g_hovered_curve_seg_idx  = -1;
        }

        if (!is_hover_item && !is_hover_seg) {
            bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                BezierPath *bp = &g_paths[g_active_path_idx];
                if (!bp->is_closed && bp->node_count > 0) {
                    const BezierNode *last_node = &bp->nodes[bp->node_count - 1];

                    float cand_x = g_canvas_mouse_x;
                    float cand_y = g_canvas_mouse_y;
                    int snap_deg = -1;

                    if (is_shift) {
                        float dx = cand_x - last_node->x;
                        float dy = cand_y - last_node->y;
                        float snap_dx, snap_dy;
                        snap_vector_45_deg(dx, dy, &snap_dx, &snap_dy);
                        cand_x = last_node->x + snap_dx;
                        cand_y = last_node->y + snap_dy;
                        double ang = atan2((double)snap_dy, (double)snap_dx) * 180.0 / 3.14159265358979323846;
                        if (ang < 0.0) ang += 360.0;
                        snap_deg = ((int)round(ang) % 360);
                    }

                    bool is_outside = (cand_x < 0.0f || cand_x > (float)g_canvas_w ||
                                       cand_y < 0.0f || cand_y > (float)g_canvas_h);
                    COLORREF prev_col;
                    COLORREF badge_border_col;
                    COLORREF badge_text_col;

                    if (is_outside) {
                        prev_col = th->text_accent_red;
                        badge_border_col = th->text_accent_red;
                        badge_text_col = th->text_accent_red;
                    } else if (is_shift) {
                        prev_col = th->text_accent_green;
                        badge_border_col = th->text_accent_green;
                        badge_text_col = th->text_primary;
                    } else {
                        prev_col = th->text_accent_blue;
                        badge_border_col = th->text_accent_blue;
                        badge_text_col = th->text_primary;
                    }

                    /* 1. Prospective Cubic Bezier Curve from last node to candidate */
                    float p0x = last_node->x, p0y = last_node->y;
                    float p1x = last_node->x + last_node->hout_x, p1y = last_node->y + last_node->hout_y;
                    float p2x = cand_x, p2y = cand_y;
                    float p3x = cand_x, p3y = cand_y;

                    HPEN prev_pen = CreatePen(PS_DOT, 1, prev_col);
                    HPEN old_p = (HPEN)SelectObject(mem_dc, prev_pen);

                    int start_sx = rc_canvas->left + (int)roundf(p0x * g_zoom);
                    int start_sy = rc_canvas->top + (int)roundf(p0y * g_zoom);
                    MoveToEx(mem_dc, start_sx, start_sy, NULL);

                    float seg_dx = p3x - p0x;
                    float seg_dy = p3y - p0y;
                    float screen_chord = hypotf(seg_dx, seg_dy) * g_zoom;
                    int steps = (int)(screen_chord / 4.0f);
                    if (steps < 12) steps = 12;
                    if (steps > 60) steps = 60;

                    for (int s = 1; s <= steps; ++s) {
                        float t = (float)s / (float)steps;
                        float it = 1.0f - t;
                        float bx = it*it*it*p0x + 3.0f*it*it*t*p1x + 3.0f*it*t*t*p2x + t*t*t*p3x;
                        float by = it*it*it*p0y + 3.0f*it*it*t*p1y + 3.0f*it*t*t*p2y + t*t*t*p3y;
                        int sx = rc_canvas->left + (int)roundf(bx * g_zoom);
                        int sy = rc_canvas->top + (int)roundf(by * g_zoom);
                        LineTo(mem_dc, sx, sy);
                    }
                    SelectObject(mem_dc, old_p);
                    DeleteObject(prev_pen);

                    /* 2. Candidate Anchor Crosshair & Square Reticle */
                    int cand_sx = rc_canvas->left + (int)roundf(cand_x * g_zoom);
                    int cand_sy = rc_canvas->top + (int)roundf(cand_y * g_zoom);

                    HPEN reticle_pen = CreatePen(PS_SOLID, 1, prev_col);
                    old_p = (HPEN)SelectObject(mem_dc, reticle_pen);
                    SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                    Rectangle(mem_dc, cand_sx - 4, cand_sy - 4, cand_sx + 5, cand_sy + 5);
                    MoveToEx(mem_dc, cand_sx - 8, cand_sy, NULL);
                    LineTo(mem_dc, cand_sx + 9, cand_sy);
                    MoveToEx(mem_dc, cand_sx, cand_sy - 8, NULL);
                    LineTo(mem_dc, cand_sx, cand_sy + 9);
                    SelectObject(mem_dc, old_p);
                    DeleteObject(reticle_pen);

                    /* 3. Floating Coordinate & Snap Badge */
                    char badge_str[128];
                    if (is_outside) {
                        if (is_shift && snap_deg >= 0) {
                            snprintf(badge_str, sizeof(badge_str), "+Node #%d [%.0f, %.0f] %d deg (Off-Canvas)", bp->node_count + 1, cand_x, cand_y, snap_deg);
                        } else {
                            snprintf(badge_str, sizeof(badge_str), "+Node #%d [%.0f, %.0f] (Off-Canvas)", bp->node_count + 1, cand_x, cand_y);
                        }
                    } else {
                        if (is_shift && snap_deg >= 0) {
                            snprintf(badge_str, sizeof(badge_str), "+Node #%d [%.0f, %.0f] %d deg", bp->node_count + 1, cand_x, cand_y, snap_deg);
                        } else {
                            snprintf(badge_str, sizeof(badge_str), "+Node #%d [%.0f, %.0f]", bp->node_count + 1, cand_x, cand_y);
                        }
                    }
                    int badge_y = (cand_sy - 28 >= TOOLBAR_HEIGHT + 4) ? (cand_sy - 28) : (cand_sy + 12);
                    render_coord_badge_ex(mem_dc, cand_sx, badge_y, badge_str, th, badge_border_col, badge_text_col);
                } else if (bp->node_count == 0) {
                    float cand_x = g_canvas_mouse_x;
                    float cand_y = g_canvas_mouse_y;
                    bool is_outside = (cand_x < 0.0f || cand_x > (float)g_canvas_w ||
                                       cand_y < 0.0f || cand_y > (float)g_canvas_h);
                    COLORREF prev_col = is_outside ? th->text_accent_red : (is_shift ? th->text_accent_green : th->text_accent_blue);
                    COLORREF badge_border_col = prev_col;
                    COLORREF badge_text_col = is_outside ? th->text_accent_red : th->text_primary;

                    int cand_sx = rc_canvas->left + (int)roundf(cand_x * g_zoom);
                    int cand_sy = rc_canvas->top + (int)roundf(cand_y * g_zoom);

                    HPEN reticle_pen = CreatePen(PS_SOLID, 1, prev_col);
                    HPEN old_p = (HPEN)SelectObject(mem_dc, reticle_pen);
                    SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                    Rectangle(mem_dc, cand_sx - 4, cand_sy - 4, cand_sx + 5, cand_sy + 5);
                    MoveToEx(mem_dc, cand_sx - 8, cand_sy, NULL);
                    LineTo(mem_dc, cand_sx + 9, cand_sy);
                    MoveToEx(mem_dc, cand_sx, cand_sy - 8, NULL);
                    LineTo(mem_dc, cand_sx, cand_sy + 9);
                    SelectObject(mem_dc, old_p);
                    DeleteObject(reticle_pen);

                    char badge_str[96];
                    if (is_outside) {
                        snprintf(badge_str, sizeof(badge_str), "Start Path #%d [%.0f, %.0f] (Off-Canvas)", g_active_path_idx + 1, cand_x, cand_y);
                    } else {
                        snprintf(badge_str, sizeof(badge_str), "Start Path #%d [%.0f, %.0f]", g_active_path_idx + 1, cand_x, cand_y);
                    }
                    int badge_y = (cand_sy - 28 >= TOOLBAR_HEIGHT + 4) ? (cand_sy - 28) : (cand_sy + 12);
                    render_coord_badge_ex(mem_dc, cand_sx, badge_y, badge_str, th, badge_border_col, badge_text_col);
                }
            } else {
                float cand_x = g_canvas_mouse_x;
                float cand_y = g_canvas_mouse_y;
                bool is_outside = (cand_x < 0.0f || cand_x > (float)g_canvas_w ||
                                   cand_y < 0.0f || cand_y > (float)g_canvas_h);
                COLORREF prev_col = is_outside ? th->text_accent_red : (is_shift ? th->text_accent_green : th->text_accent_blue);
                COLORREF badge_border_col = prev_col;
                COLORREF badge_text_col = is_outside ? th->text_accent_red : th->text_primary;

                int cand_sx = rc_canvas->left + (int)roundf(cand_x * g_zoom);
                int cand_sy = rc_canvas->top + (int)roundf(cand_y * g_zoom);

                HPEN reticle_pen = CreatePen(PS_SOLID, 1, prev_col);
                HPEN old_p = (HPEN)SelectObject(mem_dc, reticle_pen);
                SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                Rectangle(mem_dc, cand_sx - 4, cand_sy - 4, cand_sx + 5, cand_sy + 5);
                MoveToEx(mem_dc, cand_sx - 8, cand_sy, NULL);
                LineTo(mem_dc, cand_sx + 9, cand_sy);
                MoveToEx(mem_dc, cand_sx, cand_sy - 8, NULL);
                LineTo(mem_dc, cand_sx, cand_sy + 9);
                SelectObject(mem_dc, old_p);
                DeleteObject(reticle_pen);

                char badge_str[96];
                if (is_outside) {
                    snprintf(badge_str, sizeof(badge_str), "New Path #%d [%.0f, %.0f] (Off-Canvas)", g_path_count + 1, cand_x, cand_y);
                } else {
                    snprintf(badge_str, sizeof(badge_str), "New Path #%d [%.0f, %.0f]", g_path_count + 1, cand_x, cand_y);
                }
                int badge_y = (cand_sy - 28 >= TOOLBAR_HEIGHT + 4) ? (cand_sy - 28) : (cand_sy + 12);
                render_coord_badge_ex(mem_dc, cand_sx, badge_y, badge_str, th, badge_border_col, badge_text_col);
            }
        }
    }

    /* F. Real-time Curve Attribute Tooltip Badge */
    if (g_mode_curve && is_curve_span_brush_submode(g_curve_submode) && !g_var_dragging) {
        if (g_var_hover_active) {
            char badge_txt[128];
            const char *tun_str = g_var_hover_tun ? "Unhittable (Tunnel)" : "Hittable";
            COLORREF badge_border;
            COLORREF pt_col;

            if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                float sp_px = clamp_to_pixel_spacing(g_var_hover_clamp);
                if (g_var_hover_clamp >= 0.995f) {
                    snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Clump: +1.00 (Teleport - ZuCompleluxe v0.6.2+)",
                             g_active_path_idx + 1, g_var_hover_s);
                    badge_border = RGB(255, 255, 255);
                    pt_col = RGB(255, 255, 255);
                } else if (g_var_hover_clamp <= -0.995f) {
                    snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Clump: -1.00 (0.0 px - Ball Trap | Len: Inf [Testing])",
                             g_active_path_idx + 1, g_var_hover_s);
                    badge_border = RGB(255, 60, 60);
                    pt_col = RGB(255, 60, 60);
                } else if (g_var_hover_clamp < -0.005f) {
                    snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Clump: %+.2f (%.1f px Clump)",
                             g_active_path_idx + 1, g_var_hover_s, g_var_hover_clamp, sp_px);
                    badge_border = RGB(255, 60, 60);
                    pt_col = RGB(255, 60, 60);
                } else if (g_var_hover_clamp > 0.005f) {
                    snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Clump: %+.2f (%.1f px Loose)",
                             g_active_path_idx + 1, g_var_hover_s, g_var_hover_clamp, sp_px);
                    badge_border = RGB(255, 255, 255);
                    pt_col = RGB(255, 255, 255);
                } else {
                    snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Clump: 0.00 (Normal - 32 px)",
                             g_active_path_idx + 1, g_var_hover_s);
                    badge_border = RGB(255, 215, 0); /* Kuning (Normal 0.00) */
                    pt_col = RGB(255, 215, 0);
                }
            } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
                snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | %s",
                         g_active_path_idx + 1, g_var_hover_s, tun_str);
                badge_border = g_var_hover_tun ? RGB(255, 140, 40) : th->text_accent_blue;
                pt_col = g_var_hover_tun ? RGB(255, 140, 40) : RGB(80, 200, 255);
            } else {
                snprintf(badge_txt, sizeof(badge_txt), "Path #%d [s: %.0f px] | Priority: %u",
                         g_active_path_idx + 1, g_var_hover_s, g_var_hover_prio);
                badge_border = get_priority_full_color(g_var_hover_prio);
                pt_col = get_priority_full_color(g_var_hover_prio);
            }

            bool is_outside = (g_var_hover_x < 0.0f || g_var_hover_x > (float)g_canvas_w ||
                               g_var_hover_y < 0.0f || g_var_hover_y > (float)g_canvas_h);
            if (is_outside) {
                strncat(badge_txt, " (Off-Canvas)", sizeof(badge_txt) - strlen(badge_txt) - 1);
                badge_border = th->text_accent_red;
                pt_col = th->text_accent_red;
            }
            COLORREF txt_col = is_outside ? th->text_accent_red : th->text_primary;

            int center_sx = rc_canvas->left + (int)roundf(g_var_hover_x * g_zoom);
            int badge_y = rc_canvas->top + (int)roundf(g_var_hover_y * g_zoom) - 28;
            if (badge_y < rc_canvas->top + 4) badge_y = rc_canvas->top + (int)roundf(g_var_hover_y * g_zoom) + 14;

            render_coord_badge_alpha(mem_dc, center_sx, badge_y, badge_txt, th, badge_border, txt_col, 160);

            /* Highlight point on curve */
            int cx_pt = center_sx;
            int cy_pt = rc_canvas->top + (int)roundf(g_var_hover_y * g_zoom);
            HPEN pt_pen = CreatePen(PS_SOLID, 1, pt_col);
            HPEN old_pt_pen = (HPEN)SelectObject(mem_dc, pt_pen);
            HBRUSH pt_br = CreateSolidBrush(pt_col);
            HBRUSH old_pt_br = (HBRUSH)SelectObject(mem_dc, pt_br);
            Ellipse(mem_dc, cx_pt - 4, cy_pt - 4, cx_pt + 5, cy_pt + 5);
            SelectObject(mem_dc, old_pt_br);
            SelectObject(mem_dc, old_pt_pen);
            DeleteObject(pt_br);
            DeleteObject(pt_pen);
        } else if (!g_is_panning && g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            /* Hover Brush Reticle & Badge (On-Canvas or Red Off-Canvas) */
            RECT rc_tr, rc_tl;
            get_top_right_hud_rect(client_w, work_h, &rc_tr);
            get_top_left_hud_rect(work_h, &rc_tl);
            bool over_hud = (g_mouse_screen_x >= rc_tr.left && g_mouse_screen_x <= rc_tr.right &&
                             g_mouse_screen_y >= rc_tr.top && g_mouse_screen_y <= rc_tr.bottom) ||
                            (g_mouse_screen_x >= rc_tl.left && g_mouse_screen_x <= rc_tl.right &&
                             g_mouse_screen_y >= rc_tl.top && g_mouse_screen_y <= rc_tl.bottom);
            if (!over_hud) {
                bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                                   g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
                char badge_txt[128];
                COLORREF badge_border;
                if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                    float sp_px = clamp_to_pixel_spacing(g_var_clamp_val);
                    if (g_var_clamp_val >= 0.995f) {
                        snprintf(badge_txt, sizeof(badge_txt), "Clump Brush | +1.00 (Teleport - ZuCompleluxe v0.6.2+)");
                        badge_border = RGB(255, 255, 255);
                    } else if (g_var_clamp_val <= -0.995f) {
                        snprintf(badge_txt, sizeof(badge_txt), "Clump Brush | -1.00 (0.0 px - Ball Trap | Len: Inf [Testing])");
                        badge_border = RGB(255, 60, 60);
                    } else if (g_var_clamp_val < -0.005f) {
                        snprintf(badge_txt, sizeof(badge_txt), "Clump Brush | %+.2f (%.1f px Clump)", g_var_clamp_val, sp_px);
                        badge_border = RGB(255, 60, 60);
                    } else if (g_var_clamp_val > 0.005f) {
                        snprintf(badge_txt, sizeof(badge_txt), "Clump Brush | %+.2f (%.1f px Loose)", g_var_clamp_val, sp_px);
                        badge_border = RGB(255, 255, 255);
                    } else {
                        snprintf(badge_txt, sizeof(badge_txt), "Clump Brush | 0.00 (Normal - 32 px)");
                        badge_border = RGB(255, 215, 0); /* Kuning (Normal 0.00) */
                    }
                } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
                    const char *tun_str = (g_var_tunnel_val == 1) ? "Unhittable" : "Hittable";
                    snprintf(badge_txt, sizeof(badge_txt), "Tunnel Brush | %s", tun_str);
                    badge_border = (g_var_tunnel_val == 1) ? RGB(255, 140, 40) : th->text_accent_blue;
                } else {
                    snprintf(badge_txt, sizeof(badge_txt), "Priority Brush | Prio: %u", g_var_prio_val);
                    badge_border = get_priority_full_color(g_var_prio_val);
                }
                if (is_outside) {
                    strncat(badge_txt, " (Off-Canvas)", sizeof(badge_txt) - strlen(badge_txt) - 1);
                    badge_border = th->text_accent_red;
                }
                COLORREF reticle_col = is_outside ? th->text_accent_red : badge_border;
                COLORREF txt_col = is_outside ? th->text_accent_red : th->text_primary;

                int center_sx = g_mouse_screen_x;
                int center_sy = g_mouse_screen_y;
                HPEN br_pen = CreatePen(PS_SOLID, 1, reticle_col);
                HPEN old_bp = (HPEN)SelectObject(mem_dc, br_pen);
                SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                Ellipse(mem_dc, center_sx - 6, center_sy - 6, center_sx + 7, center_sy + 7);
                MoveToEx(mem_dc, center_sx - 10, center_sy, NULL);
                LineTo(mem_dc, center_sx + 11, center_sy);
                MoveToEx(mem_dc, center_sx, center_sy - 10, NULL);
                LineTo(mem_dc, center_sx, center_sy + 11);
                SelectObject(mem_dc, old_bp);
                DeleteObject(br_pen);

                int badge_y = center_sy - 28;
                if (badge_y < TOOLBAR_HEIGHT + 4) badge_y = center_sy + 14;
                render_coord_badge_alpha(mem_dc, center_sx, badge_y, badge_txt, th, reticle_col, txt_col, 160);
            }
        }
    }
}


/* Render 2-Step Donut / Ring Direction Widget for BackgroundAlpha (Vx/Vy Animation Velocity) */
static void render_bgalpha_vector_widget(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th) {
    if (!g_placing_bgalpha_vector) return;

    int anchor_sx = rc_canvas->left + (int)roundf((float)g_bgalpha_anchor_x * g_zoom);
    int anchor_sy = rc_canvas->top + (int)roundf((float)g_bgalpha_anchor_y * g_zoom);

    int r_outer = 48;
    int r_dead = 16;

    /* Draw semi-transparent / dark filled background disc */
    HBRUSH ring_bg = CreateSolidBrush(RGB(20, 24, 34));
    HPEN ring_pen = CreatePen(PS_SOLID, 2, th->text_accent_blue);
    HBRUSH old_br = (HBRUSH)SelectObject(mem_dc, ring_bg);
    HPEN old_pen = (HPEN)SelectObject(mem_dc, ring_pen);

    Ellipse(mem_dc, anchor_sx - r_outer, anchor_sy - r_outer, anchor_sx + r_outer, anchor_sy + r_outer);

    /* Draw deadzone circle */
    HPEN dead_pen = CreatePen(PS_DOT, 1, RGB(120, 140, 160));
    SelectObject(mem_dc, dead_pen);
    SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
    Ellipse(mem_dc, anchor_sx - r_dead, anchor_sy - r_dead, anchor_sx + r_dead, anchor_sy + r_dead);
    DeleteObject(dead_pen);

    /* Draw 8 radial direction ticks */
    HPEN spoke_pen = CreatePen(PS_SOLID, 1, RGB(70, 80, 100));
    SelectObject(mem_dc, spoke_pen);
    for (int a = 0; a < 8; a++) {
        float rad = (float)a * 0.785398163f; /* PI / 4 */
        int x1 = anchor_sx + (int)roundf(cosf(rad) * (float)r_dead);
        int y1 = anchor_sy + (int)roundf(sinf(rad) * (float)r_dead);
        int x2 = anchor_sx + (int)roundf(cosf(rad) * (float)r_outer);
        int y2 = anchor_sy + (int)roundf(sinf(rad) * (float)r_outer);
        MoveToEx(mem_dc, x1, y1, NULL);
        LineTo(mem_dc, x2, y2);
    }
    DeleteObject(spoke_pen);

    /* Calculate mouse puck position */
    int dx = g_mouse_screen_x - anchor_sx;
    int dy = g_mouse_screen_y - anchor_sy;
    float dist = sqrtf((float)(dx * dx + dy * dy));

    int puck_x = anchor_sx;
    int puck_y = anchor_sy;
    if (dist >= (float)r_dead) {
        float angle = atan2f((float)dy, (float)dx);
        float p_dist = dist;
        if (p_dist > (float)(r_outer - 8)) p_dist = (float)(r_outer - 8);
        puck_x = anchor_sx + (int)roundf(cosf(angle) * p_dist);
        puck_y = anchor_sy + (int)roundf(sinf(angle) * p_dist);

        /* Draw active direction vector line */
        HPEN active_line_pen = CreatePen(PS_SOLID, 2, th->text_accent_green);
        SelectObject(mem_dc, active_line_pen);
        MoveToEx(mem_dc, anchor_sx, anchor_sy, NULL);
        LineTo(mem_dc, puck_x, puck_y);
        DeleteObject(active_line_pen);
    }

    /* Draw puck (circle) */
    HBRUSH puck_br = CreateSolidBrush(th->text_accent_green);
    HPEN puck_pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    SelectObject(mem_dc, puck_br);
    SelectObject(mem_dc, puck_pen);
    Ellipse(mem_dc, puck_x - 6, puck_y - 6, puck_x + 7, puck_y + 7);
    DeleteObject(puck_pen);
    DeleteObject(puck_br);

    SelectObject(mem_dc, old_pen);
    SelectObject(mem_dc, old_br);
    DeleteObject(ring_pen);
    DeleteObject(ring_bg);

    /* Draw floating badge next to donut */
    char badge[128];
    const char *dir_name = "Stationary";
    if (g_bgalpha_pending_vx == 1 && g_bgalpha_pending_vy == 0) dir_name = "East";
    else if (g_bgalpha_pending_vx == 1 && g_bgalpha_pending_vy == 1) dir_name = "South-East";
    else if (g_bgalpha_pending_vx == 0 && g_bgalpha_pending_vy == 1) dir_name = "South";
    else if (g_bgalpha_pending_vx == -1 && g_bgalpha_pending_vy == 1) dir_name = "South-West";
    else if (g_bgalpha_pending_vx == -1 && g_bgalpha_pending_vy == 0) dir_name = "West";
    else if (g_bgalpha_pending_vx == -1 && g_bgalpha_pending_vy == -1) dir_name = "North-West";
    else if (g_bgalpha_pending_vx == 0 && g_bgalpha_pending_vy == -1) dir_name = "North";
    else if (g_bgalpha_pending_vx == 1 && g_bgalpha_pending_vy == -1) dir_name = "North-East";

    snprintf(badge, sizeof(badge), "Direction: %s | Vx: %d, Vy: %d (Click LMB to Confirm)",
             dir_name, g_bgalpha_pending_vx, g_bgalpha_pending_vy);
    render_coord_badge(mem_dc, anchor_sx, anchor_sy + r_outer + 18, badge, th);
}

/* Hit-testing for 8 Canvas Resize Handles + 4 Border Edges + Center Move */
CanvasHandleType hit_test_canvas_handles(int client_w, int work_h, int sx, int sy) {
    if (!g_has_canvas) return CANVAS_HANDLE_NONE;

    RECT rc;
    get_canvas_screen_rect(client_w, work_h, &rc);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;

    /* 1. Corners (Priority over edges; covers outward (-12,-12) arrow tips + interior pad) */
    if (sx >= rc.left - 16 && sx <= rc.left + 14 && sy >= rc.top - 16 && sy <= rc.top + 14) return CANVAS_HANDLE_TOP_LEFT;
    if (sx >= rc.right - 14 && sx <= rc.right + 16 && sy >= rc.top - 16 && sy <= rc.top + 14) return CANVAS_HANDLE_TOP_RIGHT;
    if (sx >= rc.left - 16 && sx <= rc.left + 14 && sy >= rc.bottom - 14 && sy <= rc.bottom + 16) return CANVAS_HANDLE_BOTTOM_LEFT;
    if (sx >= rc.right - 14 && sx <= rc.right + 16 && sy >= rc.bottom - 14 && sy <= rc.bottom + 16) return CANVAS_HANDLE_BOTTOM_RIGHT;

    /* 2. Midpoint Directional Arrow Triangles (covers outward -14/+14 tips + base) */
    if (abs(sx - cx) <= 16 && sy >= rc.top - 18 && sy <= rc.top + 10) return CANVAS_HANDLE_TOP;
    if (abs(sx - cx) <= 16 && sy >= rc.bottom - 10 && sy <= rc.bottom + 18) return CANVAS_HANDLE_BOTTOM;
    if (abs(sy - cy) <= 16 && sx >= rc.left - 18 && sx <= rc.left + 10) return CANVAS_HANDLE_LEFT;
    if (abs(sy - cy) <= 16 && sx >= rc.right - 10 && sx <= rc.right + 18) return CANVAS_HANDLE_RIGHT;

    /* 3. Center Move Handle */
    float dist = hypotf((float)(sx - cx), (float)(sy - cy));
    if (dist <= 18.0f) {
        return CANVAS_HANDLE_CENTER_MOVE;
    }

    /* 4. Full-Span 4 Canvas Border Edges */
    if (sx >= rc.left - 8 && sx <= rc.right + 8) {
        if (labs((long)sy - rc.top) <= 8) return CANVAS_HANDLE_TOP;
        if (labs((long)sy - rc.bottom) <= 8) return CANVAS_HANDLE_BOTTOM;
    }
    if (sy >= rc.top - 8 && sy <= rc.bottom + 8) {
        if (labs((long)sx - rc.left) <= 8) return CANVAS_HANDLE_LEFT;
        if (labs((long)sx - rc.right) <= 8) return CANVAS_HANDLE_RIGHT;
    }

    return CANVAS_HANDLE_NONE;
}

/* Helper to draw filled directional triangle with border */
static void draw_dir_triangle(HDC hdc, int x1, int y1, int x2, int y2, int x3, int y3, COLORREF fill_col, COLORREF border_col) {
    POINT pts[3] = { {x1, y1}, {x2, y2}, {x3, y3} };
    HBRUSH br = CreateSolidBrush(fill_col);
    HPEN pen = CreatePen(PS_SOLID, 1, border_col);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);

    Polygon(hdc, pts, 3);

    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);
}

/* Visual rendering for Canvas transformation handles in Canvas Mode */
void render_canvas_transform_handles(HDC hdc, int client_w, int work_h, const ThemeColors *th) {
    if (!g_has_canvas) return;

    RECT rc;
    get_canvas_screen_rect(client_w, work_h, &rc);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;

    /* 1. Highlight Outer Border Frame */
    HPEN frame_pen = CreatePen(PS_SOLID, 2, th->text_accent_blue);
    HPEN old_pen = (HPEN)SelectObject(hdc, frame_pen);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));

    Rectangle(hdc, rc.left - 1, rc.top - 1, rc.right + 2, rc.bottom + 2);

    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(frame_pen);

    /* 2. Floating Canvas Dimensions Badge above top edge */
    char sz_badge[64];
    snprintf(sz_badge, sizeof(sz_badge), "Canvas: %d x %d px", g_canvas_w, g_canvas_h);
    int badge_y = (rc.top - 24 >= TOOLBAR_HEIGHT + 4) ? (rc.top - 24) : (rc.top + 16);
    render_coord_badge(hdc, cx, badge_y, sz_badge, th);

    /* 3. Draw 8 Directional Arrow Triangle Handles */
    COLORREF norm_fill = th->text_accent_blue;
    COLORREF norm_border = RGB(20, 20, 25);
    COLORREF hot_fill = RGB(255, 215, 0);     /* Bright Yellow / Amber */
    COLORREF hot_border = RGB(40, 20, 0);
    COLORREF sel_fill = RGB(45, 220, 100);    /* Vibrant Emerald / Green for Active/Selected */
    COLORREF sel_border = RGB(15, 60, 25);

    /* Edge arrow pointers (triangle pointing outwards) */
    /* TOP */
    bool is_sel = g_canvas_handle_selected[CANVAS_HANDLE_TOP];
    bool is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_TOP || g_drag_canvas_handle == CANVAS_HANDLE_TOP);
    draw_dir_triangle(hdc, cx, rc.top - 14, cx - 8, rc.top - 2, cx + 8, rc.top - 2,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* BOTTOM */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_BOTTOM || g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM);
    draw_dir_triangle(hdc, cx, rc.bottom + 14, cx - 8, rc.bottom + 2, cx + 8, rc.bottom + 2,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* LEFT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_LEFT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_LEFT || g_drag_canvas_handle == CANVAS_HANDLE_LEFT);
    draw_dir_triangle(hdc, rc.left - 14, cy, rc.left - 2, cy - 8, rc.left - 2, cy + 8,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* RIGHT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_RIGHT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_RIGHT || g_drag_canvas_handle == CANVAS_HANDLE_RIGHT);
    draw_dir_triangle(hdc, rc.right + 14, cy, rc.right + 2, cy - 8, rc.right + 2, cy + 8,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* Corner arrow pointers (pointing outward diagonally) */
    /* TOP_LEFT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_TOP_LEFT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_TOP_LEFT || g_drag_canvas_handle == CANVAS_HANDLE_TOP_LEFT);
    draw_dir_triangle(hdc, rc.left - 12, rc.top - 12, rc.left - 1, rc.top - 10, rc.left - 10, rc.top - 1,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* TOP_RIGHT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_TOP_RIGHT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_TOP_RIGHT || g_drag_canvas_handle == CANVAS_HANDLE_TOP_RIGHT);
    draw_dir_triangle(hdc, rc.right + 12, rc.top - 12, rc.right + 1, rc.top - 10, rc.right + 10, rc.top - 1,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* BOTTOM_LEFT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_LEFT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT || g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT);
    draw_dir_triangle(hdc, rc.left - 12, rc.bottom + 12, rc.left - 1, rc.bottom + 10, rc.left - 10, rc.bottom + 1,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* BOTTOM_RIGHT */
    is_sel = g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_RIGHT];
    is_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT || g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT);
    draw_dir_triangle(hdc, rc.right + 12, rc.bottom + 12, rc.right + 1, rc.bottom + 10, rc.right + 10, rc.bottom + 1,
                      is_sel ? sel_fill : (is_hot ? hot_fill : norm_fill),
                      is_sel ? sel_border : (is_hot ? hot_border : norm_border));

    /* 4. Center Move 4-Way Cross Arrows Handle (Move frame over scene - Uniform Color Palette) */
    bool is_move_sel = g_canvas_handle_selected[CANVAS_HANDLE_CENTER_MOVE];
    bool is_move_hot = (g_hovered_canvas_handle == CANVAS_HANDLE_CENTER_MOVE || g_drag_canvas_handle == CANVAS_HANDLE_CENTER_MOVE);
    COLORREF move_fill = is_move_sel ? sel_fill : (is_move_hot ? hot_fill : norm_fill);
    COLORREF move_border = is_move_sel ? sel_border : (is_move_hot ? hot_border : norm_border);

    /* Central hub circle */
    HBRUSH move_br = CreateSolidBrush(move_fill);
    HPEN move_pen = CreatePen(PS_SOLID, 1, move_border);
    HPEN old_mp = (HPEN)SelectObject(hdc, move_pen);
    HBRUSH old_mb = (HBRUSH)SelectObject(hdc, move_br);

    Ellipse(hdc, cx - 4, cy - 4, cx + 5, cy + 5);

    /* 4-way cross lines */
    HPEN cross_pen = CreatePen(PS_SOLID, 2, move_fill);
    SelectObject(hdc, cross_pen);
    MoveToEx(hdc, cx - 13, cy, NULL); LineTo(hdc, cx + 14, cy);
    MoveToEx(hdc, cx, cy - 13, NULL); LineTo(hdc, cx, cy + 14);

    SelectObject(hdc, old_mb);
    SelectObject(hdc, old_mp);
    DeleteObject(cross_pen);
    DeleteObject(move_br);
    DeleteObject(move_pen);

    /* 4-way arrowheads */
    draw_dir_triangle(hdc, cx, cy - 16, cx - 3, cy - 11, cx + 3, cy - 11, move_fill, move_border);
    draw_dir_triangle(hdc, cx, cy + 16, cx - 3, cy + 11, cx + 3, cy + 11, move_fill, move_border);
    draw_dir_triangle(hdc, cx - 16, cy, cx - 11, cy - 3, cx - 11, cy + 3, move_fill, move_border);
    draw_dir_triangle(hdc, cx + 16, cy, cx + 11, cy - 3, cx + 11, cy + 3, move_fill, move_border);

    /* Tooltip badge if hovered or selected */
    if (is_move_hot || is_move_sel) {
        if (is_move_sel) {
            render_coord_badge(hdc, cx, cy + 48, "Center Move [ACTIVE] (Arrow keys to nudge 1px)", th);
        } else {
            render_coord_badge(hdc, cx, cy + 48, "Center Move (Shift to Snap 45 deg | Ctrl+Click to Select)", th);
        }
    }
}

/* Placed Coins / Treasure Points Renderer */
static void render_placed_coins(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th) {
    if (!s_rendering_thumbnail && !g_show_coin) return;
    load_coin_sprite();
    if (!g_has_coin_img || !g_coin_img.hbm || !g_coin_img.hdc_mem) return;
    int coin_w = 36, coin_h = 36, rows = 1, cols = 1;
    zupather_get_coin_frame_dims(&coin_w, &coin_h, &rows, &cols);
    int cw = (int)roundf((float)coin_w * g_zoom);
    int ch = (int)roundf((float)coin_h * g_zoom);

    int total_cels = rows * cols;
    int cel = (total_cels > 1) ? (total_cels / 2) : 0;
    if (total_cels > 1 && !s_rendering_thumbnail) {
        /* Zuma.exe Board::DrawTreasure (0x004041D0): 25 fps (40ms/frame) continuously when animated */
        cel = (int)(g_coin_anim_elapsed_ms / 40u) % total_cels;
    }
    int src_x = (cel % cols) * coin_w;
    int src_y = (cel / cols) * coin_h;

    for (int i = 0; i < g_treasure_point_count; ++i) {
        if (!zupather_should_render_when(g_treasure_points[i].when_expr)) continue;
        int center_sx = rc_canvas->left + (int)roundf((float)g_treasure_points[i].x * g_zoom);
        int center_sy = rc_canvas->top + (int)roundf((float)g_treasure_points[i].y * g_zoom);
        int cx = center_sx - cw / 2;
        int cy = center_sy - ch / 2;

        bool is_coin_hovered = (!g_placing_coin && !g_placing_frog && g_mode_element && g_hovered_coin_idx == i);
        BYTE alpha = is_coin_hovered ? 128 : 255;

        if (mem_dc == g_active_scene_dc && g_active_scene_bits && g_coin_img.bits) {
            scene_flush_gdi_if_needed();
            const uint32_t *coin_cel = (const uint32_t *)g_coin_img.bits + (size_t)src_y * (size_t)g_coin_img.width + (size_t)src_x;
            blit_pbgra_scaled_direct(
                g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
                0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
                coin_cel, g_coin_img.width, coin_w, coin_h,
                cx, cy, cw, ch, alpha, NULL
            );
        } else {
            BLENDFUNCTION bf_coin = { AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, cx, cy, cw, ch,
                          g_coin_img.hdc_mem, src_x, src_y, coin_w, coin_h, bf_coin);
            if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
        }

        if (g_treasure_points[i].selected) {
            draw_object_selection_indicator(mem_dc, cx, cy, cw, ch, th->text_accent_blue);
            if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
        }
    }
}

static void render_placed_coin_hover_badge(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th) {
    load_coin_sprite();
    if (!g_show_coin || !g_has_coin_img || g_placing_coin || g_placing_frog || !g_mode_element) return;
    if (g_hovered_coin_idx < 0 || g_hovered_coin_idx >= g_treasure_point_count) return;

    int i = g_hovered_coin_idx;
    if (!zupather_is_coin_visible(i)) return;
    int coin_h = 36;
    zupather_get_coin_frame_dims(NULL, &coin_h, NULL, NULL);
    int ch = (int)roundf((float)coin_h * g_zoom);
    int center_sx = rc_canvas->left + (int)roundf((float)g_treasure_points[i].x * g_zoom);
    int center_sy = rc_canvas->top + (int)roundf((float)g_treasure_points[i].y * g_zoom);

    HPEN hover_pen = CreatePen(PS_SOLID, 1, th->text_accent_blue);
    HPEN old_pen_c = (HPEN)SelectObject(mem_dc, hover_pen);
    MoveToEx(mem_dc, center_sx - 6, center_sy, NULL);
    LineTo(mem_dc, center_sx + 7, center_sy);
    MoveToEx(mem_dc, center_sx, center_sy - 6, NULL);
    LineTo(mem_dc, center_sx, center_sy + 7);
    SelectObject(mem_dc, old_pen_c);
    DeleteObject(hover_pen);

    /* On-canvas coordinate badge on hover */
    char coin_badge[128];
    if (g_treasure_points[i].when_expr[0]) {
        snprintf(coin_badge, sizeof(coin_badge), "Coin #%d [X: %d, Y: %d] | when: %s",
                 i + 1, g_treasure_points[i].x, g_treasure_points[i].y, g_treasure_points[i].when_expr);
    } else {
        snprintf(coin_badge, sizeof(coin_badge), "Coin #%d [X: %d, Y: %d]", i + 1, g_treasure_points[i].x, g_treasure_points[i].y);
    }
    int badge_y = (center_sy - ch / 2 - 24 >= rc_canvas->top + 4) ? (center_sy - ch / 2 - 24) : (center_sy + ch / 2 + 8);
    render_coord_badge(mem_dc, center_sx, badge_y, coin_badge, th);
}

/* Placed Frog Shooter Renderer */
static void render_placed_frog(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th) {
    if (!s_rendering_thumbnail && !g_show_frog) return;
    load_frog_sprite();
    if (!g_has_frog || g_placing_frog || !g_has_frog_img || !g_frog_img.hbm || !g_frog_img.hdc_mem) return;
    int fgx = g_frog_gx, fgy = g_frog_gy;
    if (!s_rendering_thumbnail) zupather_get_effective_frog(&fgx, &fgy);
    int center_sx = rc_canvas->left + (int)roundf((float)fgx * g_zoom);
    int center_sy = rc_canvas->top + (int)roundf((float)fgy * g_zoom);
    int fw = (int)roundf((float)g_frog_img.width * g_zoom);
    int fh = (int)roundf((float)g_frog_img.height * g_zoom);
    int fx = center_sx - fw / 2;
    int fy = center_sy - fh / 2;

    bool is_frog_hovered = (g_frog_hovered && g_mode_element);
    BYTE alpha = is_frog_hovered ? 128 : 255;
    if (mem_dc == g_active_scene_dc && g_active_scene_bits && g_frog_img.bits) {
        scene_flush_gdi_if_needed();
        blit_pbgra_scaled_direct(
            g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
            0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
            (const uint32_t *)g_frog_img.bits, g_frog_img.width, g_frog_img.width, g_frog_img.height,
            fx, fy, fw, fh, alpha, NULL
        );
    } else {
        BLENDFUNCTION bf_frog = { AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
        GdiAlphaBlend(mem_dc, fx, fy, fw, fh,
                      g_frog_img.hdc_mem, 0, 0, g_frog_img.width, g_frog_img.height, bf_frog);
        if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
    }

    if (g_frog_selected) {
        draw_object_selection_indicator(mem_dc, fx, fy, fw, fh, th->text_accent_blue);
        if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
    }
}

static void render_placed_frog_hover_badge(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th) {
    load_frog_sprite();
    if (!g_show_frog || !g_has_frog || g_placing_frog || !g_has_frog_img) return;
    bool is_frog_hovered = (g_frog_hovered && g_mode_element);
    if (!is_frog_hovered) return;

    int fgx = g_frog_gx, fgy = g_frog_gy;
    zupather_get_effective_frog(&fgx, &fgy);
    int center_sx = rc_canvas->left + (int)roundf((float)fgx * g_zoom);
    int center_sy = rc_canvas->top + (int)roundf((float)fgy * g_zoom);
    int fh = (int)roundf((float)g_frog_img.height * g_zoom);

    HPEN hover_pen = CreatePen(PS_SOLID, 1, th->text_accent_blue);
    HPEN old_pen_h = (HPEN)SelectObject(mem_dc, hover_pen);
    MoveToEx(mem_dc, center_sx - 6, center_sy, NULL);
    LineTo(mem_dc, center_sx + 7, center_sy);
    MoveToEx(mem_dc, center_sx, center_sy - 6, NULL);
    LineTo(mem_dc, center_sx, center_sy + 7);
    SelectObject(mem_dc, old_pen_h);
    DeleteObject(hover_pen);

    /* On-canvas coordinate badge on hover */
    char frog_badge[64];
    snprintf(frog_badge, sizeof(frog_badge), "Frog [X: %d, Y: %d]", fgx, fgy);
    int badge_y = (center_sy - fh / 2 - 24 >= rc_canvas->top + 4) ? (center_sy - fh / 2 - 24) : (center_sy + fh / 2 + 8);
    render_coord_badge(mem_dc, center_sx, badge_y, frog_badge, th);
}

void render_splash_elements(HDC mem_dc, int view_w, int view_h, const ThemeColors *th, int offset_y, bool is_workspace) {
    load_splash_image();

    int banner_w = 580;
    int banner_h = 290;
    int pill_h = 34;
    int card_w = 184;
    int card_h = 74;
    int card_gap = 14;
    int total_cards_w = 3 * card_w + 2 * card_gap;

    int total_splash_h = banner_h + 14 + pill_h + 14 + card_h;
    int start_y = offset_y + (view_h - total_splash_h) / 2;
    if (start_y < offset_y + 12) start_y = offset_y + 12;

    bool is_dark = (g_current_theme == THEME_DARK);

    /* 1. Splash Banner Image (ZuSPLASHscreen.jpg) */
    int banner_x = (view_w - banner_w) / 2;
    int banner_y = start_y;

    if (g_has_splash_img && g_splash_img.hbm && g_splash_img.hdc_mem) {
        SetStretchBltMode(mem_dc, HALFTONE);
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        GdiAlphaBlend(mem_dc, banner_x, banner_y, banner_w, banner_h,
                      g_splash_img.hdc_mem, 0, 0, g_splash_img.width, g_splash_img.height, bf);

        /* Subtle crisp border around splash banner */
        HPEN img_pen = CreatePen(PS_SOLID, 1, th->bar_border);
        HPEN old_pen = (HPEN)SelectObject(mem_dc, img_pen);
        SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
        RoundRect(mem_dc, banner_x - 1, banner_y - 1, banner_x + banner_w + 1, banner_y + banner_h + 1, 6, 6);
        SelectObject(mem_dc, old_pen);
        DeleteObject(img_pen);

        /* Dynamic version badge width at bottom-right corner of splash banner image (Rule 13.3: safe for 4-segment tags) */
        HFONT ver_font = g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold;
        HFONT old_vf = ver_font ? (HFONT)SelectObject(mem_dc, ver_font) : NULL;
        SIZE ver_sz = { 0, 0 };
        GetTextExtentPoint32A(mem_dc, ZUPATHER_VERSION_STR, (int)strlen(ZUPATHER_VERSION_STR), &ver_sz);
        if (old_vf) SelectObject(mem_dc, old_vf);
        int ver_w = (int)ver_sz.cx + 18;
        if (ver_w < 60) ver_w = 60;
        int ver_h = 20;
        int ver_x = banner_x + banner_w - ver_w - 8;
        int ver_y = banner_y + banner_h - ver_h - 8;
        RECT rc_ver = { ver_x, ver_y, ver_x + ver_w, ver_y + ver_h };

        COLORREF ver_bg  = is_dark ? RGB(18, 20, 26) : RGB(255, 255, 255);
        COLORREF ver_bdr = is_dark ? RGB(70, 76, 88) : RGB(180, 188, 202);
        COLORREF ver_fg  = is_dark ? RGB(245, 248, 252) : RGB(30, 36, 48);

        HBRUSH br_ver = CreateSolidBrush(ver_bg);
        HPEN pen_ver = CreatePen(PS_SOLID, 1, ver_bdr);
        HPEN old_p_ver = (HPEN)SelectObject(mem_dc, pen_ver);
        HBRUSH old_b_ver = (HBRUSH)SelectObject(mem_dc, br_ver);
        RoundRect(mem_dc, rc_ver.left, rc_ver.top, rc_ver.right, rc_ver.bottom, 6, 6);
        SelectObject(mem_dc, old_b_ver);
        SelectObject(mem_dc, old_p_ver);
        DeleteObject(br_ver);
        DeleteObject(pen_ver);

        SetBkMode(mem_dc, TRANSPARENT);
        SelectObject(mem_dc, ver_font);
        SetTextColor(mem_dc, ver_fg);
        DrawTextA(mem_dc, ZUPATHER_VERSION_STR, -1, &rc_ver, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    }

    /* 2. Author Attribution + GitHub & GitLab Pill Buttons */
    int pill_y = banner_y + banner_h + 14;
    const char *dev_label = "Developed by Rizky Bayuu";
    const char *gh_label = "GitHub >";
    const char *gl_label = "GitLab >";

    SetBkMode(mem_dc, TRANSPARENT);
    HFONT link_font = g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold;

    SIZE sz_dev = {0};
    SelectObject(mem_dc, g_font_primary_bold);
    GetTextExtentPoint32A(mem_dc, dev_label, (int)strlen(dev_label), &sz_dev);

    SIZE sz_gh = {0}, sz_gl = {0};
    SelectObject(mem_dc, link_font);
    GetTextExtentPoint32A(mem_dc, gh_label, (int)strlen(gh_label), &sz_gh);
    GetTextExtentPoint32A(mem_dc, gl_label, (int)strlen(gl_label), &sz_gl);

    int icon_sz = 16;
    int pad_x = 13;
    int icon_gap = 7;
    int max_txt_w = (sz_gh.cx > sz_gl.cx) ? sz_gh.cx : sz_gl.cx;
    int btn_w = pad_x * 2 + icon_sz + icon_gap + max_txt_w;
    if (btn_w < 118) btn_w = 118;

    int dev_gap = 14;
    int btn_gap = 10;
    int row_w = sz_dev.cx + dev_gap + btn_w + btn_gap + btn_w;
    int row_x = (view_w - row_w) / 2;

    SelectObject(mem_dc, g_font_primary_bold);
    SetTextColor(mem_dc, th->text_secondary);
    RECT rc_dev = { row_x, pill_y, row_x + sz_dev.cx, pill_y + pill_h };
    DrawTextA(mem_dc, dev_label, -1, &rc_dev, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

    int gh_x = row_x + sz_dev.cx + dev_gap;
    int gl_x = gh_x + btn_w + btn_gap;
    g_splash_rc_github = (RECT){ gh_x, pill_y, gh_x + btn_w, pill_y + pill_h };
    g_splash_rc_gitlab = (RECT){ gl_x, pill_y, gl_x + btn_w, pill_y + pill_h };

    struct {
        int id;
        const char *label;
        SIZE text_sz;
        RECT rc;
        COLORREF hover_bg;
        COLORREF hover_border;
        COLORREF hover_fg;
    } repo_btns[2] = {
        {
            1, gh_label, sz_gh, g_splash_rc_github,
            is_dark ? RGB(45, 52, 64) : RGB(225, 234, 246),
            th->text_accent_blue,
            th->text_accent_blue
        },
        {
            5, gl_label, sz_gl, g_splash_rc_gitlab,
            is_dark ? RGB(56, 40, 34) : RGB(254, 238, 228),
            is_dark ? RGB(252, 125, 60) : RGB(226, 67, 41),
            is_dark ? RGB(255, 155, 96) : RGB(198, 52, 26)
        }
    };

    for (int i = 0; i < 2; ++i) {
        bool is_btn_hover = (g_splash_hover_item == repo_btns[i].id);
        COLORREF bg = is_btn_hover ? repo_btns[i].hover_bg
                                   : (is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255));
        COLORREF border = is_btn_hover ? repo_btns[i].hover_border : th->bar_border;
        COLORREF fg = is_btn_hover ? repo_btns[i].hover_fg : th->text_primary;

        HBRUSH br_btn = CreateSolidBrush(bg);
        HPEN pen_btn = CreatePen(PS_SOLID, 1, border);
        HPEN old_pen_btn = (HPEN)SelectObject(mem_dc, pen_btn);
        HBRUSH old_br_btn = (HBRUSH)SelectObject(mem_dc, br_btn);
        RoundRect(mem_dc, repo_btns[i].rc.left, repo_btns[i].rc.top,
                  repo_btns[i].rc.right, repo_btns[i].rc.bottom, 16, 16);
        SelectObject(mem_dc, old_br_btn);
        SelectObject(mem_dc, old_pen_btn);
        DeleteObject(br_btn);
        DeleteObject(pen_btn);

        int content_w = icon_sz + icon_gap + repo_btns[i].text_sz.cx;
        int content_x = repo_btns[i].rc.left + (btn_w - content_w) / 2;
        int icon_y = pill_y + (pill_h - icon_sz) / 2;

        if (repo_btns[i].id == 1) {
            draw_github_svg_logo(mem_dc, content_x, icon_y, icon_sz, fg);
        } else {
            draw_gitlab_svg_logo(mem_dc, content_x, icon_y, icon_sz, fg);
        }

        SelectObject(mem_dc, link_font);
        SetTextColor(mem_dc, fg);
        RECT rc_lbl = { content_x + icon_sz + icon_gap, pill_y, repo_btns[i].rc.right - 6, pill_y + pill_h };
        DrawTextA(mem_dc, repo_btns[i].label, -1, &rc_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    }

    /* 3. Three Action Start Cards (New Canvas, Open Canvas, Map Manager) */
    int cards_start_x = (view_w - total_cards_w) / 2;
    int cards_y = pill_y + pill_h + 14;

    struct {
        int id;
        const char *title;
        const char *subtitle;
        const char *shortcut;
        RECT *out_rc;
    } actions[3] = {
#if defined(__APPLE__)
        { 2, "New Canvas",   "Create new level map", "Cmd+N",        &g_splash_rc_new },
        { 3, "Open Canvas",  "Open canvas project",  "Cmd+O",        &g_splash_rc_open },
        { 4, "Map Manager",  "Browse & sync maps",   "Cmd+Shift+M",  &g_splash_rc_map },
#else
        { 2, "New Canvas",   "Create new level map", "Ctrl+N",        &g_splash_rc_new },
        { 3, "Open Canvas",  "Open canvas project",  "Ctrl+O",        &g_splash_rc_open },
        { 4, "Map Manager",  "Browse & sync maps",   "Ctrl+Shift+M",  &g_splash_rc_map },
#endif
    };

    for (int i = 0; i < 3; ++i) {
        int cx = cards_start_x + i * (card_w + card_gap);
        RECT rc_card = { cx, cards_y, cx + card_w, cards_y + card_h };
        *(actions[i].out_rc) = rc_card;

        bool is_card_hover = (g_splash_hover_item == actions[i].id);
        COLORREF card_bg = is_card_hover ? (is_dark ? RGB(42, 49, 62) : RGB(236, 243, 254))
                                         : (is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255));
        COLORREF card_border = is_card_hover ? th->text_accent_blue : th->bar_border;
        COLORREF title_col = is_card_hover ? th->text_accent_blue : th->text_primary;
        COLORREF sub_col = th->text_secondary;

        HBRUSH br_c = CreateSolidBrush(card_bg);
        HPEN pen_c = CreatePen(PS_SOLID, 1, card_border);
        HPEN old_p_c = (HPEN)SelectObject(mem_dc, pen_c);
        HBRUSH old_b_c = (HBRUSH)SelectObject(mem_dc, br_c);
        RoundRect(mem_dc, rc_card.left, rc_card.top, rc_card.right, rc_card.bottom, 8, 8);
        SelectObject(mem_dc, old_b_c);
        SelectObject(mem_dc, old_p_c);
        DeleteObject(br_c);
        DeleteObject(pen_c);

        /* Card Title */
        SelectObject(mem_dc, g_font_primary_bold);
        SetTextColor(mem_dc, title_col);
        RECT rc_t = { cx + 12, cards_y + 10, cx + card_w - 12, cards_y + 28 };
        DrawTextA(mem_dc, actions[i].title, -1, &rc_t, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

        /* Card Subtitle */
        SelectObject(mem_dc, g_font_primary_regular);
        SetTextColor(mem_dc, sub_col);
        RECT rc_s = { cx + 12, cards_y + 30, cx + card_w - 12, cards_y + 46 };
        DrawTextA(mem_dc, actions[i].subtitle, -1, &rc_s, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

        /* Shortcut Badge */
        SelectObject(mem_dc, g_font_mono_regular);
        SIZE sz_sc;
        GetTextExtentPoint32A(mem_dc, actions[i].shortcut, (int)strlen(actions[i].shortcut), &sz_sc);
        int badge_pad_x = 6;
        int badge_w = sz_sc.cx + badge_pad_x * 2;
        int badge_h = sz_sc.cy + 4;
        int badge_x = cx + 12;
        int badge_y = cards_y + card_h - badge_h - 8;
        RECT rc_badge = { badge_x, badge_y, badge_x + badge_w, badge_y + badge_h };

        COLORREF badge_bg = is_dark ? RGB(24, 27, 33) : RGB(240, 243, 248);
        HBRUSH br_bd = CreateSolidBrush(badge_bg);
        HPEN pen_bd = CreatePen(PS_SOLID, 1, th->btn_border);
        HPEN old_p_bd = (HPEN)SelectObject(mem_dc, pen_bd);
        HBRUSH old_b_bd = (HBRUSH)SelectObject(mem_dc, br_bd);
        RoundRect(mem_dc, rc_badge.left, rc_badge.top, rc_badge.right, rc_badge.bottom, 4, 4);
        SelectObject(mem_dc, old_b_bd);
        SelectObject(mem_dc, old_p_bd);
        DeleteObject(br_bd);
        DeleteObject(pen_bd);

        SetTextColor(mem_dc, th->text_secondary);
        DrawTextA(mem_dc, actions[i].shortcut, -1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }
}

static void render_placed_overlays_prio(HDC mem_dc, const RECT *rc_canvas, const ThemeColors *th,
                                        int min_pri_filter, int max_pri_filter,
                                        int *out_hovered_co_idx, int *out_adjusting_co_idx,
                                        int *out_hovered_sp_idx, int *out_adjusting_sp_idx)
{
    load_default_cutout_sprite();
    load_default_sprite_sprite();

    typedef struct {
        int type; /* 0 = Cutout, 1 = Sprite */
        int idx;
        int pri;
        int xml_order;
    } RenderOverlayItem;

    RenderOverlayItem items[MAX_CUTOUTS + MAX_SPRITES];
    int count = 0;

    if (g_show_cutout) {
        for (int i = 0; i < g_cutout_count; ++i) {
            if (!zupather_should_render_when(g_cutouts[i].when_expr)) continue;
            int p = overlay_effective_pri(g_cutouts[i].pri);
            if (p < min_pri_filter || p > max_pri_filter) continue;
            items[count].type = 0;
            items[count].idx = i;
            items[count].pri = p;
            items[count].xml_order = g_cutouts[i].xml_order;
            count++;
        }
    }
    if (g_show_sprite) {
        for (int i = 0; i < g_sprite_count; ++i) {
            if (!zupather_should_render_when(g_sprites[i].when_expr)) continue;
            int p = overlay_effective_pri(g_sprites[i].pri);
            if (p < min_pri_filter || p > max_pri_filter) continue;
            items[count].type = 1;
            items[count].idx = i;
            items[count].pri = p;
            items[count].xml_order = g_sprites[i].xml_order;
            count++;
        }
    }

    /* Sort ascending by (pri, xml_order) so Cutout and Sprite share an identical Z hierarchy */
    for (int a = 0; a < count - 1; ++a) {
        for (int b = a + 1; b < count; ++b) {
            int cmp = overlay_compare_z(items[a].pri, items[a].xml_order, items[a].type,
                                        items[b].pri, items[b].xml_order, items[b].type);
            if (cmp > 0 || (cmp == 0 && items[a].idx > items[b].idx)) {
                RenderOverlayItem tmp = items[a];
                items[a] = items[b];
                items[b] = tmp;
            }
        }
    }

    for (int k = 0; k < count; ++k) {
        if (items[k].type == 1) {
            int i = items[k].idx;
            LevelSprite *sp = &g_sprites[i];
            int s_pri = items[k].pri;

            HDC sp_hdc = sp->has_img ? sp->img.hdc_mem : (g_has_default_sprite_img ? g_default_sprite_img.hdc_mem : NULL);
            int img_w = sp->has_img ? sp->img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
            int img_h = sp->has_img ? sp->img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);

            if (sp_hdc) {
                int sx = rc_canvas->left + (int)roundf((float)sp->x * g_zoom);
                int sy = rc_canvas->top + (int)roundf((float)sp->y * g_zoom);
                int sw = (int)roundf((float)img_w * g_zoom);
                int sh = (int)roundf((float)img_h * g_zoom);

                bool is_hovered = (g_mode_overlay && !g_placing_sprite && !g_placing_cutout &&
                                   !g_adjusting_overlay_priority && !g_placing_bgalpha_vector &&
                                   g_hovered_sprite_idx == i);
                bool is_adjusting = (g_adjusting_overlay_priority && g_editing_prio_type == 1 && g_editing_prio_idx == i);
                if (is_hovered && out_hovered_sp_idx) *out_hovered_sp_idx = i;
                if (is_adjusting && out_adjusting_sp_idx) *out_adjusting_sp_idx = i;
                BYTE alpha = (is_hovered || is_adjusting) ? 128 : 255;

                draw_sprite_blended(mem_dc, rc_canvas, sp, s_pri, g_zoom, alpha, false);

                if (g_mode_overlay && !g_hud_overlay_collapsed && g_overlay_active_tab == 1 && g_selected_sprite_idx == i && !is_hovered && !is_adjusting) {
                    draw_topleft_corner_brackets(mem_dc, sx, sy, sw, sh, th->text_secondary);
                }

                if (sp->selected) {
                    draw_object_selection_indicator(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
                }
            }
        } else {
            int i = items[k].idx;
            LevelCutout *co = &g_cutouts[i];

            HDC co_hdc = co->has_img ? co->img.hdc_mem : (g_has_default_cutout_img ? g_default_cutout_img.hdc_mem : NULL);
            HDC mask_light = co->hdc_mask_light ? co->hdc_mask_light : g_default_cutout_hdc_light;
            HDC mask_dark = co->hdc_mask_dark ? co->hdc_mask_dark : g_default_cutout_hdc_dark;
            HDC active_mask = (g_current_theme == THEME_DARK) ? mask_dark : mask_light;

            int img_w = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
            int img_h = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);

            int sx = rc_canvas->left + (int)roundf((float)co->x * g_zoom);
            int sy = rc_canvas->top + (int)roundf((float)co->y * g_zoom);
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);

            bool is_hovered = (g_mode_overlay && !g_placing_cutout && !g_placing_sprite &&
                               !g_adjusting_overlay_priority && !g_placing_bgalpha_vector &&
                               g_hovered_cutout_idx == i);
            bool is_adjusting = (g_adjusting_overlay_priority && g_editing_prio_type == 0 && g_editing_prio_idx == i);
            if (is_hovered && out_hovered_co_idx) *out_hovered_co_idx = i;
            if (is_adjusting && out_adjusting_co_idx) *out_adjusting_co_idx = i;

            if ((is_hovered || is_adjusting) && co_hdc) {
                /* Hovered state: 50% opacity normal appearance */
                const uint32_t *co_bits = co->has_img ? (const uint32_t *)co->img.bits
                                                      : (g_has_default_cutout_img ? (const uint32_t *)g_default_cutout_img.bits : NULL);
                if (mem_dc == g_active_scene_dc && g_active_scene_bits && co_bits) {
                    scene_flush_gdi_if_needed();
                    blit_pbgra_scaled_direct(
                        g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
                        0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
                        co_bits, img_w, img_w, img_h,
                        sx, sy, sw, sh, 128, NULL
                    );
                } else {
                    BLENDFUNCTION bf_co = { AC_SRC_OVER, 0, 128, AC_SRC_ALPHA };
                    GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                                  co_hdc, 0, 0, img_w, img_h, bf_co);
                    if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
                }
            } else {
                bool is_dark = (g_current_theme == THEME_DARK);
                HDC active_mask = co->has_img
                    ? cutout_ensure_active_mask(co, is_dark)
                    : (is_dark ? g_default_cutout_hdc_dark : g_default_cutout_hdc_light);
                if (!active_mask) {
                    active_mask = is_dark ? g_default_cutout_hdc_dark : g_default_cutout_hdc_light;
                }
                if (active_mask) {
                    const uint32_t *mask_bits = co->has_img
                        ? (const uint32_t *)(is_dark ? co->mask_dark_bits : co->mask_light_bits)
                        : NULL;
                    if (mem_dc == g_active_scene_dc && g_active_scene_bits && mask_bits) {
                        scene_flush_gdi_if_needed();
                        blit_pbgra_scaled_direct(
                            g_active_scene_bits, g_active_scene_w, g_active_scene_w, g_active_scene_h,
                            0, TOOLBAR_HEIGHT, g_active_scene_w, g_active_scene_h,
                            mask_bits, img_w, img_w, img_h,
                            sx, sy, sw, sh, 255, NULL
                        );
                    } else {
                        /* Placed & Unhovered: Black is 100% transparent, White is 25% black (Light Mode) or 25% white (Dark Mode) */
                        BLENDFUNCTION bf_mask = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                        GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                                      active_mask, 0, 0, img_w, img_h, bf_mask);
                        if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
                    }

                    if (g_mode_overlay && !g_hud_overlay_collapsed && g_overlay_active_tab == 0 && g_selected_cutout_idx == i && !is_hovered && !is_adjusting) {
                        draw_topleft_corner_brackets(mem_dc, sx, sy, sw, sh, th->text_secondary);
                        if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
                    }
                }
            }

            if (co->selected) {
                draw_object_selection_indicator(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
                if (mem_dc == g_active_scene_dc) g_active_scene_gdi_dirty = true;
            }
        }
    }
}

/* Render Workspace & Canvas Scene */
void render_scene(HWND hwnd, HDC hdc, int client_w, int client_h) {
    if (client_w <= 0 || client_h <= 0) return;

    const ThemeColors *th = get_theme();
    int work_h = get_workspace_height(hwnd);

    static HDC       s_scene_dc     = NULL;
    static HBITMAP   s_scene_bm     = NULL;
    static HBITMAP   s_scene_old_bm = NULL;
    static uint32_t *s_scene_bits   = NULL;
    static int       s_scene_w = 0, s_scene_h = 0;

    if (!s_scene_dc) {
        s_scene_dc = CreateCompatibleDC(hdc);
    }
    if (!s_scene_bm || s_scene_w != client_w || s_scene_h != client_h) {
        if (s_scene_bm) {
            SelectObject(s_scene_dc, s_scene_old_bm);
            DeleteObject(s_scene_bm);
            s_scene_bm = NULL;
            s_scene_bits = NULL;
        }
        BITMAPINFO bmi_scene;
        memset(&bmi_scene, 0, sizeof(bmi_scene));
        bmi_scene.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi_scene.bmiHeader.biWidth = client_w;
        bmi_scene.bmiHeader.biHeight = -client_h; /* Top-down 32-bit DIB */
        bmi_scene.bmiHeader.biPlanes = 1;
        bmi_scene.bmiHeader.biBitCount = 32;
        bmi_scene.bmiHeader.biCompression = BI_RGB;
        s_scene_bm = CreateDIBSection(s_scene_dc, &bmi_scene, DIB_RGB_COLORS, (void**)&s_scene_bits, NULL, 0);
        if (s_scene_bm) {
            s_scene_old_bm = (HBITMAP)SelectObject(s_scene_dc, s_scene_bm);
        } else {
            s_scene_bits = NULL;
        }
        s_scene_w = client_w;
        s_scene_h = client_h;
    }
    if (!s_scene_dc || !s_scene_bm) return;

    HDC mem_dc = s_scene_dc;
    g_active_scene_dc   = mem_dc;
    g_active_scene_bits = s_scene_bits;
    g_active_scene_w    = client_w;
    g_active_scene_h    = client_h;

    /* 1. Workspace Background */
    RECT rc_work = {0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h};
    if (s_scene_bits) {
        fill_rect_bgra_direct(s_scene_bits, client_w, client_w, client_h,
                              rc_work.left, rc_work.top, rc_work.right, rc_work.bottom, th->workspace_bg);
        g_active_scene_gdi_dirty = false;
    } else {
        HBRUSH bg_brush = CreateSolidBrush(th->workspace_bg);
        FillRect(mem_dc, &rc_work, bg_brush);
        DeleteObject(bg_brush);
        g_active_scene_gdi_dirty = true;
    }

    if (!g_has_canvas) {
        SetBkMode(mem_dc, TRANSPARENT);
        HFONT hf_title = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT old_f = (HFONT)SelectObject(mem_dc, hf_title);
        SetTextColor(mem_dc, th->text_primary);

        int mid_y = TOOLBAR_HEIGHT + work_h / 2 - 28;
        RECT rc_text1 = { 0, mid_y, client_w, mid_y + 30 };
        DrawTextA(mem_dc, "No Active Canvas", -1, &rc_text1, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        HFONT hf_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        SelectObject(mem_dc, hf_body);
        SetTextColor(mem_dc, th->text_secondary);

        RECT rc_text2 = { 0, mid_y + 32, client_w, mid_y + 58 };
#if defined(__APPLE__)
        DrawTextA(mem_dc, "Press Cmd+N to create a new canvas, Cmd+O to open an existing project, or Cmd+Shift+M for Map Manager", -1, &rc_text2, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
#else
        DrawTextA(mem_dc, "Press Ctrl+N to create a new canvas, Ctrl+O to open an existing project, or Ctrl+Shift+M for Map Manager", -1, &rc_text2, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
#endif

        SelectObject(mem_dc, old_f);

        if (g_hud_tool_tooltip.active && g_hud_tool_tooltip.anchor_below) {
            render_hud_tool_tooltip(mem_dc, client_w, th);
        }

        BitBlt(hdc, 0, TOOLBAR_HEIGHT, client_w, work_h, mem_dc, 0, TOOLBAR_HEIGHT, SRCCOPY);
        g_active_scene_dc   = NULL;
        g_active_scene_bits = NULL;
        return;
    }

    /* 2. Canvas Geometry */
    RECT rc_canvas;
    get_canvas_screen_rect(client_w, work_h, &rc_canvas);

    if (InterlockedCompareExchange(&g_bg_canvas_io_busy, 0, 0) > 0) {
        /* Render clean canvas sheet and return early while background worker thread is mutating assets */
        HBRUSH canvas_brush = CreateSolidBrush(th->canvas_bg);
        FillRect(mem_dc, &rc_canvas, canvas_brush);
        DeleteObject(canvas_brush);
        BitBlt(hdc, 0, TOOLBAR_HEIGHT, client_w, work_h, mem_dc, 0, TOOLBAR_HEIGHT, SRCCOPY);
        g_active_scene_dc   = NULL;
        g_active_scene_bits = NULL;
        return;
    }

    /* 3 & 4 & 5. Canvas Body Sheet + Single-Pass Background Artwork (50% overflow outside + 100% clipped inside) */
    if (s_scene_bits) {
        fill_rect_bgra_direct(s_scene_bits, client_w, client_w, client_h,
                              ZP_IMAX(0, rc_canvas.left), ZP_IMAX(TOOLBAR_HEIGHT, rc_canvas.top),
                              ZP_IMIN(client_w, rc_canvas.right), ZP_IMIN(TOOLBAR_HEIGHT + work_h, rc_canvas.bottom),
                              th->canvas_bg);
    } else {
        HBRUSH canvas_brush = CreateSolidBrush(th->canvas_bg);
        FillRect(mem_dc, &rc_canvas, canvas_brush);
        DeleteObject(canvas_brush);
        g_active_scene_gdi_dirty = true;
    }

    bool skin_space = zupather_active_variant_is_space();
    char skin_bgcolor[32] = {0};
    zupather_get_active_variant_bgcolor(skin_bgcolor, sizeof(skin_bgcolor));
    if (skin_space) {
        if (s_scene_bits) {
            scene_flush_gdi_if_needed();
            draw_zuma_space_bg_direct(
                s_scene_bits, client_w, client_w, client_h,
                0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h,
                rc_canvas.left, rc_canvas.top, g_canvas_w, g_canvas_h, g_zoom, false
            );
        } else {
            HBRUSH sp_br = CreateSolidBrush(RGB(0, 0, 0));
            FillRect(mem_dc, &rc_canvas, sp_br);
            DeleteObject(sp_br);
            g_active_scene_gdi_dirty = true;
        }
    } else if (skin_bgcolor[0]) {
        COLORREF bc = parse_hex_colorref(skin_bgcolor, th->canvas_bg);
        HBRUSH bbr = CreateSolidBrush(bc);
        FillRect(mem_dc, &rc_canvas, bbr);
        DeleteObject(bbr);
        g_active_scene_gdi_dirty = true;
    }
    const CanvasImage *draw_bg = NULL;
    if (!skin_space) {
        if (g_has_variant_bg_override && g_variant_bg_override_img.hbm) draw_bg = &g_variant_bg_override_img;
        else if (g_has_bg_image && g_canvas_img.hbm) draw_bg = &g_canvas_img;
    }
    if (draw_bg) {
        int place_x = 0, place_y = 0, place_w = draw_bg->width, place_h = draw_bg->height;
        get_canvas_image_dest_rect(
            g_canvas_w, g_canvas_h,
            draw_bg->width, draw_bg->height,
            g_canvas_fit_mode, g_canvas_alignment,
            &place_x, &place_y, &place_w, &place_h
        );

        int img_sx = rc_canvas.left + (int)roundf((float)place_x * g_zoom);
        int img_sy = rc_canvas.top  + (int)roundf((float)place_y * g_zoom);
        int img_sw = (int)roundf((float)place_w * g_zoom);
        int img_sh = (int)roundf((float)place_h * g_zoom);

        bool extends_outside = (img_sx < rc_canvas.left || img_sy < rc_canvas.top ||
                                (img_sx + img_sw) > rc_canvas.right || (img_sy + img_sh) > rc_canvas.bottom);

        if (draw_bg->bits && g_active_scene_bits) {
            scene_flush_gdi_if_needed();
            if (extends_outside) {
                blit_pbgra_scaled_direct_ex(
                    g_active_scene_bits, client_w, client_w, client_h,
                    0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h,
                    (const uint32_t *)draw_bg->bits, draw_bg->width,
                    draw_bg->width, draw_bg->height,
                    img_sx, img_sy, img_sw, img_sh,
                    128, &rc_canvas, draw_bg->is_opaque
                );
            }
            blit_pbgra_scaled_direct_ex(
                g_active_scene_bits, client_w, client_w, client_h,
                ZP_IMAX(0, rc_canvas.left), ZP_IMAX(TOOLBAR_HEIGHT, rc_canvas.top),
                ZP_IMIN(client_w, rc_canvas.right), ZP_IMIN(TOOLBAR_HEIGHT + work_h, rc_canvas.bottom),
                (const uint32_t *)draw_bg->bits, draw_bg->width,
                draw_bg->width, draw_bg->height,
                img_sx, img_sy, img_sw, img_sh,
                255, NULL, draw_bg->is_opaque
            );
        } else if (draw_bg->hdc_mem) {
            if (extends_outside) {
                BLENDFUNCTION bf_50 = { AC_SRC_OVER, 0, 128, AC_SRC_ALPHA };
                GdiAlphaBlend(mem_dc, img_sx, img_sy, img_sw, img_sh,
                              draw_bg->hdc_mem, 0, 0, draw_bg->width, draw_bg->height, bf_50);
                HBRUSH cv_refill = CreateSolidBrush(th->canvas_bg);
                FillRect(mem_dc, &rc_canvas, cv_refill);
                DeleteObject(cv_refill);
            }
            HRGN hrgn_cv = CreateRectRgn(rc_canvas.left, rc_canvas.top, rc_canvas.right, rc_canvas.bottom);
            SelectClipRgn(mem_dc, hrgn_cv);
            BLENDFUNCTION bf_100 = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, img_sx, img_sy, img_sw, img_sh,
                          draw_bg->hdc_mem, 0, 0, draw_bg->width, draw_bg->height, bf_100);
            SelectClipRgn(mem_dc, NULL);
            DeleteObject(hrgn_cv);
            g_active_scene_gdi_dirty = true;
        }
    }

    /* 6. Placed BackgroundAlpha Elements (Bottom-most overlay layer) */
    int hovered_ba_idx = -1;
    int adjusting_ba_idx = -1;
    if (g_show_bgalpha) {
        load_default_bgalpha_sprite();
        bool is_dark = (g_current_theme == THEME_DARK);
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            LevelBackgroundAlpha *ba = &g_bg_alphas[i];
            if (!zupather_should_render_when(ba->when_expr)) continue;
            HDC ba_hdc = ba->has_img ? ba->img.hdc_mem : (g_has_default_bgalpha_img ? g_default_bgalpha_img.hdc_mem : NULL);
            int img_w = ba->has_img ? ba->img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
            int img_h = ba->has_img ? ba->img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);

            if (ba_hdc) {
                int sx = rc_canvas.left + (int)roundf((float)ba->x * g_zoom);
                int sy = rc_canvas.top + (int)roundf((float)ba->y * g_zoom);
                int sw = (int)roundf((float)img_w * g_zoom);
                int sh = (int)roundf((float)img_h * g_zoom);

                bool is_hovered = (g_mode_overlay && !g_placing_bgalpha && !g_placing_cutout && !g_placing_sprite &&
                                   !g_placing_bgalpha_vector && !g_adjusting_overlay_priority &&
                                   g_hovered_bgalpha_idx == i);
                bool is_adjusting = (g_placing_bgalpha_vector && g_editing_bgalpha_idx == i);
                if (is_hovered) hovered_ba_idx = i;
                if (is_adjusting) adjusting_ba_idx = i;

                if ((is_hovered || is_adjusting) && ba_hdc) {
                    /* Hovered state: 50% opacity normal appearance (clearly visible) */
                    const uint32_t *ba_bits = ba->has_img ? (const uint32_t *)ba->img.bits
                                                          : (g_has_default_bgalpha_img ? (const uint32_t *)g_default_bgalpha_img.bits : NULL);
                    if (g_active_scene_bits && ba_bits) {
                        scene_flush_gdi_if_needed();
                        blit_pbgra_scaled_direct(
                            g_active_scene_bits, client_w, client_w, client_h,
                            0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h,
                            ba_bits, img_w, img_w, img_h,
                            sx, sy, sw, sh, 128, NULL
                        );
                    } else {
                        BLENDFUNCTION bf_ba = { AC_SRC_OVER, 0, 128, AC_SRC_ALPHA };
                        GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                                      ba_hdc, 0, 0, img_w, img_h, bf_ba);
                        g_active_scene_gdi_dirty = true;
                    }
                } else {
                    /* Placed & Unhovered: 25% opacity Red */
                    HDC active_mask = ba->has_img
                        ? bgalpha_ensure_active_mask(ba, is_dark)
                        : (is_dark ? g_default_bgalpha_hdc_dark : g_default_bgalpha_hdc_light);
                    if (!active_mask) {
                        active_mask = is_dark ? g_default_bgalpha_hdc_dark : g_default_bgalpha_hdc_light;
                    }

                    if (active_mask) {
                        const uint32_t *mask_bits = ba->has_img
                            ? (const uint32_t *)(is_dark ? ba->mask_dark_bits : ba->mask_light_bits)
                            : NULL;
                        if (g_active_scene_bits && mask_bits) {
                            scene_flush_gdi_if_needed();
                            blit_pbgra_scaled_direct(
                                g_active_scene_bits, client_w, client_w, client_h,
                                0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h,
                                mask_bits, img_w, img_w, img_h,
                                sx, sy, sw, sh, 255, NULL
                            );
                        } else {
                            BLENDFUNCTION bf_mask = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                            GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                                          active_mask, 0, 0, img_w, img_h, bf_mask);
                            g_active_scene_gdi_dirty = true;
                        }
                    } else {
                        /* Fallback to 25% normal image (alpha=64) */
                        BLENDFUNCTION bf_ba = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
                        GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                                      ba_hdc, 0, 0, img_w, img_h, bf_ba);
                        g_active_scene_gdi_dirty = true;
                    }
                }

                if (ba->selected) {
                    draw_object_selection_indicator(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
                    g_active_scene_gdi_dirty = true;
                }
            }
        }
    }

    /* 7. Low-Priority Layers (pri <= 9: Under coins, frog, grid, and curves) */
    int hovered_sp_idx = -1;
    int adjusting_sp_idx = -1;
    int hovered_co_idx = -1;
    int adjusting_co_idx = -1;
    if (g_show_rolling_balls) {
        render_level_preview_simulation(mem_dc, &rc_canvas, th, -99999, 9,
                                        &hovered_co_idx, &adjusting_co_idx,
                                        &hovered_sp_idx, &adjusting_sp_idx);
    } else {
        render_placed_overlays_prio(mem_dc, &rc_canvas, th, 0, 9,
                                    &hovered_co_idx, &adjusting_co_idx,
                                    &hovered_sp_idx, &adjusting_sp_idx);
    }

    /* 8. Placed Coins / Treasure Points (always respects g_show_coin & variant when) */
    render_placed_coins(mem_dc, &rc_canvas, th);

    /* 9. Placed Frog (always respects g_show_frog) */
    render_placed_frog(mem_dc, &rc_canvas, th);

    /* 11. Adaptive Grid Rendering (Rendered IN FRONT OF placed elements, strictly under hover badges and curves) */
    if (g_show_grid) {
        int step_major = 40;
        int step_minor = 20;
        get_adaptive_grid_steps(g_zoom, &step_major, &step_minor);

        float min_cx = ((float)0 - (float)rc_canvas.left) / g_zoom;
        float max_cx = ((float)client_w - (float)rc_canvas.left) / g_zoom;
        int start_cx = (int)floorf(min_cx / (float)step_minor) * step_minor;
        int end_cx   = (int)ceilf(max_cx / (float)step_minor) * step_minor;

        float min_cy = ((float)TOOLBAR_HEIGHT - (float)rc_canvas.top) / g_zoom;
        float max_cy = ((float)(TOOLBAR_HEIGHT + work_h) - (float)rc_canvas.top) / g_zoom;
        int start_cy = (int)floorf(min_cy / (float)step_minor) * step_minor;
        int end_cy   = (int)ceilf(max_cy / (float)step_minor) * step_minor;

        if (g_active_scene_bits && g_active_scene_w == client_w && g_active_scene_h == client_h) {
            scene_flush_gdi_if_needed();
            #define ZP_GRID_BGRA(c) (0xFF000000u | ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | (uint32_t)GetBValue(c))
            uint32_t col_ws_major = ZP_GRID_BGRA(th->workspace_grid_major);
            uint32_t col_ws_minor = ZP_GRID_BGRA(th->workspace_grid_minor);
            uint32_t col_cv_major = ZP_GRID_BGRA(th->canvas_grid_major);
            uint32_t col_cv_minor = ZP_GRID_BGRA(th->canvas_grid_minor);
            #undef ZP_GRID_BGRA

            int ws_top = TOOLBAR_HEIGHT;
            int ws_bot = ZP_IMIN(client_h, TOOLBAR_HEIGHT + work_h);
            int cv_l = ZP_IMAX(0, rc_canvas.left);
            int cv_t = ZP_IMAX(ws_top, rc_canvas.top);
            int cv_r = ZP_IMIN(client_w, rc_canvas.right);
            int cv_b = ZP_IMIN(ws_bot, rc_canvas.bottom);
            bool has_cv = (cv_r > cv_l && cv_b > cv_t);

            for (int cx = start_cx; cx <= end_cx; cx += step_minor) {
                int sx = rc_canvas.left + (int)roundf((float)cx * g_zoom);
                if (sx < 0 || sx >= client_w) continue;
                uint32_t col = (cx % step_major == 0) ? col_ws_major : col_ws_minor;
                if (has_cv && sx >= cv_l && sx < cv_r) {
                    for (int y = ws_top; y < cv_t; ++y) g_active_scene_bits[(size_t)y * (size_t)client_w + sx] = col;
                    for (int y = cv_b; y < ws_bot; ++y) g_active_scene_bits[(size_t)y * (size_t)client_w + sx] = col;
                } else {
                    for (int y = ws_top; y < ws_bot; ++y) g_active_scene_bits[(size_t)y * (size_t)client_w + sx] = col;
                }
            }
            for (int cy = start_cy; cy <= end_cy; cy += step_minor) {
                int sy = rc_canvas.top + (int)roundf((float)cy * g_zoom);
                if (sy < ws_top || sy >= ws_bot) continue;
                uint32_t col = (cy % step_major == 0) ? col_ws_major : col_ws_minor;
                uint32_t *row = g_active_scene_bits + (size_t)sy * (size_t)client_w;
                if (has_cv && sy >= cv_t && sy < cv_b) {
                    for (int x = 0; x < cv_l; ++x) row[x] = col;
                    for (int x = cv_r; x < client_w; ++x) row[x] = col;
                } else {
                    for (int x = 0; x < client_w; ++x) row[x] = col;
                }
            }
            if (has_cv) {
                for (int cx = 0; cx <= g_canvas_w; cx += step_minor) {
                    int sx = rc_canvas.left + (int)roundf((float)cx * g_zoom);
                    if (sx < cv_l || sx >= cv_r) continue;
                    uint32_t col = (cx % step_major == 0) ? col_cv_major : col_cv_minor;
                    for (int y = cv_t; y < cv_b; ++y) g_active_scene_bits[(size_t)y * (size_t)client_w + sx] = col;
                }
                for (int cy = 0; cy <= g_canvas_h; cy += step_minor) {
                    int sy = rc_canvas.top + (int)roundf((float)cy * g_zoom);
                    if (sy < cv_t || sy >= cv_b) continue;
                    uint32_t col = (cy % step_major == 0) ? col_cv_major : col_cv_minor;
                    uint32_t *row = g_active_scene_bits + (size_t)sy * (size_t)client_w;
                    for (int x = cv_l; x < cv_r; ++x) row[x] = col;
                }
            }
        } else {
            HPEN pen_ws_major = CreatePen(PS_SOLID, 1, th->workspace_grid_major);
            HPEN pen_ws_minor = CreatePen(PS_SOLID, 1, th->workspace_grid_minor);
            HPEN pen_cv_major = CreatePen(PS_SOLID, 1, th->canvas_grid_major);
            HPEN pen_cv_minor = CreatePen(PS_SOLID, 1, th->canvas_grid_minor);
            HPEN old_pen = (HPEN)GetCurrentObject(mem_dc, OBJ_PEN);

            HRGN hrgn_total = CreateRectRgn(0, TOOLBAR_HEIGHT, client_w, TOOLBAR_HEIGHT + work_h);
            HRGN hrgn_cv = CreateRectRgn(rc_canvas.left, rc_canvas.top, rc_canvas.right, rc_canvas.bottom);
            HRGN hrgn_outside = CreateRectRgn(0, 0, 0, 0);
            CombineRgn(hrgn_outside, hrgn_total, hrgn_cv, RGN_DIFF);
            SelectClipRgn(mem_dc, hrgn_outside);

            for (int cx = start_cx; cx <= end_cx; cx += step_minor) {
                int sx = rc_canvas.left + (int)roundf((float)cx * g_zoom);
                if (sx < 0 || sx > client_w) continue;
                SelectObject(mem_dc, (cx % step_major == 0) ? pen_ws_major : pen_ws_minor);
                MoveToEx(mem_dc, sx, TOOLBAR_HEIGHT, NULL);
                LineTo(mem_dc, sx, TOOLBAR_HEIGHT + work_h);
            }
            for (int cy = start_cy; cy <= end_cy; cy += step_minor) {
                int sy = rc_canvas.top + (int)roundf((float)cy * g_zoom);
                if (sy < TOOLBAR_HEIGHT || sy > TOOLBAR_HEIGHT + work_h) continue;
                SelectObject(mem_dc, (cy % step_major == 0) ? pen_ws_major : pen_ws_minor);
                MoveToEx(mem_dc, 0, sy, NULL);
                LineTo(mem_dc, client_w, sy);
            }

            SelectClipRgn(mem_dc, hrgn_cv);
            for (int cx = 0; cx <= g_canvas_w; cx += step_minor) {
                int sx = rc_canvas.left + (int)roundf((float)cx * g_zoom);
                SelectObject(mem_dc, (cx % step_major == 0) ? pen_cv_major : pen_cv_minor);
                MoveToEx(mem_dc, sx, rc_canvas.top, NULL);
                LineTo(mem_dc, sx, rc_canvas.bottom);
            }
            for (int cy = 0; cy <= g_canvas_h; cy += step_minor) {
                int sy = rc_canvas.top + (int)roundf((float)cy * g_zoom);
                SelectObject(mem_dc, (cy % step_major == 0) ? pen_cv_major : pen_cv_minor);
                MoveToEx(mem_dc, rc_canvas.left, sy, NULL);
                LineTo(mem_dc, rc_canvas.right, sy);
            }

            SelectClipRgn(mem_dc, NULL);
            SelectObject(mem_dc, old_pen);
            DeleteObject(pen_ws_major);
            DeleteObject(pen_ws_minor);
            DeleteObject(pen_cv_major);
            DeleteObject(pen_cv_minor);
            DeleteObject(hrgn_outside);
            DeleteObject(hrgn_total);
            DeleteObject(hrgn_cv);
        }
    }

    /* 12. Center Crosshair */
    {
        HPEN center_pen = CreatePen(PS_SOLID, 1, th->canvas_crosshair);
        HPEN old_pen = (HPEN)SelectObject(mem_dc, center_pen);
        int center_sx = rc_canvas.left + (int)roundf((float)g_canvas_w * 0.5f * g_zoom);
        int center_sy = rc_canvas.top + (int)roundf((float)g_canvas_h * 0.5f * g_zoom);
        MoveToEx(mem_dc, center_sx - 12, center_sy, NULL);
        LineTo(mem_dc, center_sx + 13, center_sy);
        MoveToEx(mem_dc, center_sx, center_sy - 12, NULL);
        LineTo(mem_dc, center_sx, center_sy + 13);
        SelectObject(mem_dc, old_pen);
        DeleteObject(center_pen);
    }

    /* 13. Canvas Crisp Border */
    HPEN border_pen = CreatePen(PS_SOLID, 1, th->canvas_border);
    HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
    SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
    Rectangle(mem_dc, rc_canvas.left, rc_canvas.top, rc_canvas.right, rc_canvas.bottom);
    SelectObject(mem_dc, old_pen);
    DeleteObject(border_pen);
    g_active_scene_gdi_dirty = true;

    /* 14. Bezier Curve Paths, Skulls, and High-Priority Overlays / Rolling Balls (pri >= 10) */
    if (!g_show_rolling_balls && g_show_skull && g_path_count > 0) {
        if (!g_has_skull_img && !g_luxor_pyramid_mode) load_level_preview_assets();
        if (g_luxor_pyramid_mode || g_has_skull_img) {
            MergedPreviewSkull edit_skulls[MAX_PATHS];
            int edit_skull_cnt = collect_merged_preview_skulls(edit_skulls, MAX_PATHS);
            for (int s = 0; s < edit_skull_cnt; ++s) {
                float scx = (float)rc_canvas.left + edit_skulls[s].x * g_zoom;
                float scy = (float)rc_canvas.top + edit_skulls[s].y * g_zoom;
                if (g_luxor_pyramid_mode) {
                    draw_luxor_hole_shadow_at(mem_dc, scx, scy, edit_skulls[s].x, edit_skulls[s].y,
                                              edit_skulls[s].prio, edit_skulls[s].luxor_residual,
                                              g_zoom, 225, g_show_cutout);
                    draw_luxor_pitcover_at(mem_dc, scx, scy, edit_skulls[s].x, edit_skulls[s].y,
                                           edit_skulls[s].prio, edit_skulls[s].luxor_dir_mask,
                                           edit_skulls[s].luxor_residual, g_zoom, 225, g_show_cutout);
                } else {
                    draw_rotated_image_fast(mem_dc, &g_skull_img, scx, scy,
                                            edit_skulls[s].angle, g_zoom, 225,
                                            edit_skulls[s].x, edit_skulls[s].y,
                                            edit_skulls[s].prio, g_show_cutout);
                }
            }
        }
    }
    if (g_show_curve) {
        render_bezier_curves(mem_dc, &rc_canvas, client_w, work_h, th);
    }
    g_active_scene_gdi_dirty = true;

    /* 14.1 High-Priority Layers (pri >= 10): Rendered ON TOP of frog, coins, and curves */
    if (g_show_rolling_balls) {
        render_level_preview_simulation(mem_dc, &rc_canvas, th, 10, 99999,
                                        &hovered_co_idx, &adjusting_co_idx,
                                        &hovered_sp_idx, &adjusting_sp_idx);
    } else {
        render_placed_overlays_prio(mem_dc, &rc_canvas, th, 10, 99999,
                                    &hovered_co_idx, &adjusting_co_idx,
                                    &hovered_sp_idx, &adjusting_sp_idx);
    }

    /* 14.2 Hover Brushes & Curve Cursor Badges (Rendered ON TOP of all overlays >= 10!) */
    if (g_show_curve) {
        render_curve_hover_overlays(mem_dc, &rc_canvas, client_w, work_h, th);
    }

    /* 15. Placed Elements Hover Badges and Brackets (Always in front of grid & overlays) */
    {
        render_placed_frog_hover_badge(mem_dc, &rc_canvas, th);
        render_placed_coin_hover_badge(mem_dc, &rc_canvas, th);

        if (hovered_co_idx >= 0 || adjusting_co_idx >= 0) {
            int idx = (hovered_co_idx >= 0) ? hovered_co_idx : adjusting_co_idx;
            LevelCutout *co = &g_cutouts[idx];
            int img_w = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
            int img_h = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
            int sx = rc_canvas.left + (int)roundf((float)co->x * g_zoom);
            int sy = rc_canvas.top + (int)roundf((float)co->y * g_zoom);
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);

            draw_topleft_corner_brackets(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
            if (hovered_co_idx >= 0) {
                char co_badge[192];
                const char *c_id = co->image_name[0] ? co->image_name : ((g_cutout_count == 1) ? "tunnel" : "tunnel1");
                if (co->blend_mode > 0 && co->blend_mode < BLEND_MODE_COUNT) {
                    snprintf(co_badge, sizeof(co_badge), "Cutout ID: %s | Pri: %d | Blend: %s (#%d) [X: %d, Y: %d]%s%s",
                             c_id, overlay_effective_pri(co->pri), get_zuma_blend_mode_name(co->blend_mode), idx + 1, co->x, co->y,
                             co->when_expr[0] ? " | when: " : "", co->when_expr[0] ? co->when_expr : "");
                } else {
                    snprintf(co_badge, sizeof(co_badge), "Cutout ID: %s | Pri: %d (#%d) [X: %d, Y: %d]%s%s",
                             c_id, overlay_effective_pri(co->pri), idx + 1, co->x, co->y,
                             co->when_expr[0] ? " | when: " : "", co->when_expr[0] ? co->when_expr : "");
                }
                int badge_y = (sy - 24 >= rc_canvas.top + 4) ? (sy - 24) : (sy + sh + 8);
                render_coord_badge(mem_dc, sx + sw / 2, badge_y, co_badge, th);
            }
        }

        if (hovered_sp_idx >= 0 || adjusting_sp_idx >= 0) {
            int idx = (hovered_sp_idx >= 0) ? hovered_sp_idx : adjusting_sp_idx;
            LevelSprite *sp = &g_sprites[idx];
            int img_w = sp->has_img ? sp->img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
            int img_h = sp->has_img ? sp->img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
            int sx = rc_canvas.left + (int)roundf((float)sp->x * g_zoom);
            int sy = rc_canvas.top + (int)roundf((float)sp->y * g_zoom);
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);

            draw_topleft_corner_brackets(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
            if (hovered_sp_idx >= 0) {
                char sp_badge[192];
                int s_pri = overlay_effective_pri(sp->pri);
                bool is_overlay = (s_pri >= 10);
                const char *type_name = is_overlay ? "Overlay" : "Sprite";
                const char *def_id = is_overlay ? "overlay" : "sprite";
                const char *s_id = sp->image_name[0] ? sp->image_name : def_id;
                if (sp->blend_mode > 0 && sp->blend_mode < BLEND_MODE_COUNT) {
                    snprintf(sp_badge, sizeof(sp_badge), "%s ID: %s | Pri: %d | Blend: %s (#%d) [X: %d, Y: %d]%s%s",
                             type_name, s_id, s_pri, get_zuma_blend_mode_name(sp->blend_mode), idx + 1, sp->x, sp->y,
                             sp->when_expr[0] ? " | when: " : "", sp->when_expr[0] ? sp->when_expr : "");
                } else {
                    snprintf(sp_badge, sizeof(sp_badge), "%s ID: %s | Pri: %d (#%d) [X: %d, Y: %d]%s%s",
                             type_name, s_id, s_pri, idx + 1, sp->x, sp->y,
                             sp->when_expr[0] ? " | when: " : "", sp->when_expr[0] ? sp->when_expr : "");
                }
                int badge_y = (sy - 24 >= rc_canvas.top + 4) ? (sy - 24) : (sy + sh + 8);
                render_coord_badge(mem_dc, sx + sw / 2, badge_y, sp_badge, th);
            }
        }

        if (hovered_ba_idx >= 0 || adjusting_ba_idx >= 0) {
            int idx = (hovered_ba_idx >= 0) ? hovered_ba_idx : adjusting_ba_idx;
            LevelBackgroundAlpha *ba = &g_bg_alphas[idx];
            int img_w = ba->has_img ? ba->img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
            int img_h = ba->has_img ? ba->img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
            int sx = rc_canvas.left + (int)roundf((float)ba->x * g_zoom);
            int sy = rc_canvas.top + (int)roundf((float)ba->y * g_zoom);
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);

            draw_topleft_corner_brackets(mem_dc, sx, sy, sw, sh, th->text_accent_blue);
            if (hovered_ba_idx >= 0) {
                char ba_badge[192];
                const char *b_id = ba->image_name[0] ? ba->image_name : ((g_bg_alpha_count == 1) ? "quake" : "quake1");
                snprintf(ba_badge, sizeof(ba_badge), "BgAlpha ID: %s | Vx: %d, Vy: %d (#%d) [X: %d, Y: %d]%s%s",
                         b_id, ba->vx, ba->vy, idx + 1, ba->x, ba->y,
                         ba->when_expr[0] ? " | when: " : "", ba->when_expr[0] ? ba->when_expr : "");
                int badge_y = (sy - 24 >= rc_canvas.top + 4) ? (sy - 24) : (sy + sh + 8);
                render_coord_badge(mem_dc, sx + sw / 2, badge_y, ba_badge, th);
            }
        }
    }


    /* 9.1 Ghost Frog (Follows hover cursor with 25% opacity in workspace during placement mode) */
    if (g_placing_frog && g_has_frog_img && g_frog_img.hbm && g_frog_img.hdc_mem) {
        if (g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            int fw = (int)roundf((float)g_frog_img.width * g_zoom);
            int fh = (int)roundf((float)g_frog_img.height * g_zoom);
            int fx = g_mouse_screen_x - fw / 2;
            int fy = g_mouse_screen_y - fh / 2;

            BLENDFUNCTION bf_ghost = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, fx, fy, fw, fh,
                          g_frog_img.hdc_mem, 0, 0, g_frog_img.width, g_frog_img.height, bf_ghost);

            bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                               g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
            COLORREF g_col = is_outside ? th->text_accent_red : th->text_accent_blue;

            /* Center reticle at cursor position for pixel-perfect placement */
            HPEN ghost_pen = CreatePen(PS_SOLID, 1, g_col);
            HPEN old_pen_g = (HPEN)SelectObject(mem_dc, ghost_pen);
            MoveToEx(mem_dc, g_mouse_screen_x - 10, g_mouse_screen_y, NULL);
            LineTo(mem_dc, g_mouse_screen_x + 11, g_mouse_screen_y);
            MoveToEx(mem_dc, g_mouse_screen_x, g_mouse_screen_y - 10, NULL);
            LineTo(mem_dc, g_mouse_screen_x, g_mouse_screen_y + 11);
            SelectObject(mem_dc, old_pen_g);
            DeleteObject(ghost_pen);

            char fg_badge[96];
            snprintf(fg_badge, sizeof(fg_badge), "Frog [%d, %d]%s",
                     (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y),
                     is_outside ? " (Off-Canvas)" : "");
            render_coord_badge_ex(mem_dc, g_mouse_screen_x, g_mouse_screen_y - fh / 2 - 20,
                                  fg_badge, th, g_col, is_outside ? th->text_accent_red : th->text_primary);
        }
    }

    /* 9.2 Ghost Coin (Follows hover cursor with 25% opacity in workspace during placement mode) */
    if (g_placing_coin && g_has_coin_img && g_coin_img.hbm && g_coin_img.hdc_mem) {
        if (g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            int coin_w = 36, coin_h = 36, rows = 1, cols = 1;
            zupather_get_coin_frame_dims(&coin_w, &coin_h, &rows, &cols);
            int cw = (int)roundf((float)coin_w * g_zoom);
            int ch = (int)roundf((float)coin_h * g_zoom);
            int cx = g_mouse_screen_x - cw / 2;
            int cy = g_mouse_screen_y - ch / 2;

            int total_cels = rows * cols;
            int cel = (total_cels > 1) ? ((int)(g_coin_anim_elapsed_ms / 40u) % total_cels) : 0;
            int src_x = (cel % cols) * coin_w;
            int src_y = (cel / cols) * coin_h;

            BLENDFUNCTION bf_ghost = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, cx, cy, cw, ch,
                          g_coin_img.hdc_mem, src_x, src_y, coin_w, coin_h, bf_ghost);

            bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                               g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
            COLORREF g_col = is_outside ? th->text_accent_red : th->text_accent_blue;

            /* Center reticle at cursor position for pixel-perfect placement */
            HPEN ghost_pen = CreatePen(PS_SOLID, 1, g_col);
            HPEN old_pen_g = (HPEN)SelectObject(mem_dc, ghost_pen);
            MoveToEx(mem_dc, g_mouse_screen_x - 10, g_mouse_screen_y, NULL);
            LineTo(mem_dc, g_mouse_screen_x + 11, g_mouse_screen_y);
            MoveToEx(mem_dc, g_mouse_screen_x, g_mouse_screen_y - 10, NULL);
            LineTo(mem_dc, g_mouse_screen_x, g_mouse_screen_y + 11);
            SelectObject(mem_dc, old_pen_g);
            DeleteObject(ghost_pen);

            char cn_badge[96];
            snprintf(cn_badge, sizeof(cn_badge), "Coin [%d, %d]%s",
                     (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y),
                     is_outside ? " (Off-Canvas)" : "");
            render_coord_badge_ex(mem_dc, g_mouse_screen_x, g_mouse_screen_y - ch / 2 - 20,
                                  cn_badge, th, g_col, is_outside ? th->text_accent_red : th->text_primary);
        }
    }

    /* 9.3 Ghost Cutout (Top-Left aligned with mouse cursor, 25% opacity) */
    if (g_placing_cutout) {
        HDC co_hdc = g_has_pending_cutout_img ? g_pending_cutout_img.hdc_mem :
                     (g_has_default_cutout_img ? g_default_cutout_img.hdc_mem : NULL);
        int img_w = g_has_pending_cutout_img ? g_pending_cutout_img.width :
                    (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
        int img_h = g_has_pending_cutout_img ? g_pending_cutout_img.height :
                    (g_has_default_cutout_img ? g_default_cutout_img.height : 140);

        if (!co_hdc) {
            load_default_cutout_sprite();
            co_hdc = g_has_default_cutout_img ? g_default_cutout_img.hdc_mem : NULL;
            img_w = g_has_default_cutout_img ? g_default_cutout_img.width : 160;
            img_h = g_has_default_cutout_img ? g_default_cutout_img.height : 140;
        }

        if (co_hdc && g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);
            int sx = g_mouse_screen_x;
            int sy = g_mouse_screen_y;

            BLENDFUNCTION bf_ghost = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                          co_hdc, 0, 0, img_w, img_h, bf_ghost);

            bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                               g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
            COLORREF g_col = is_outside ? th->text_accent_red : th->text_accent_blue;

            /* Top-left corner indicator for pixel-perfect placement */
            HPEN ghost_pen = CreatePen(PS_SOLID, 1, g_col);
            HPEN old_pen_g = (HPEN)SelectObject(mem_dc, ghost_pen);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx + 15, sy - 1);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx - 1, sy + 15);
            SelectObject(mem_dc, old_pen_g);
            DeleteObject(ghost_pen);

            char pri_badge[64];
            snprintf(pri_badge, sizeof(pri_badge), "Pri: %d%s", g_overlay_current_prio,
                     is_outside ? " (Off-Canvas)" : "");
            render_coord_badge_ex(mem_dc, sx + 24, sy - 12, pri_badge, th, g_col,
                                  is_outside ? th->text_accent_red : th->text_primary);
        }
    }

    /* 9.4 Ghost Sprite (Top-Left aligned with mouse cursor, 25% opacity) */
    if (g_placing_sprite) {
        HDC sp_hdc = g_has_pending_sprite_img ? g_pending_sprite_img.hdc_mem :
                     (g_has_default_sprite_img ? g_default_sprite_img.hdc_mem : NULL);
        int img_w = g_has_pending_sprite_img ? g_pending_sprite_img.width :
                    (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
        int img_h = g_has_pending_sprite_img ? g_pending_sprite_img.height :
                    (g_has_default_sprite_img ? g_default_sprite_img.height : 120);

        if (!sp_hdc) {
            load_default_sprite_sprite();
            sp_hdc = g_has_default_sprite_img ? g_default_sprite_img.hdc_mem : NULL;
            img_w = g_has_default_sprite_img ? g_default_sprite_img.width : 120;
            img_h = g_has_default_sprite_img ? g_default_sprite_img.height : 120;
        }

        if (sp_hdc && g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);
            int sx = g_mouse_screen_x;
            int sy = g_mouse_screen_y;

            BLENDFUNCTION bf_ghost = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                          sp_hdc, 0, 0, img_w, img_h, bf_ghost);

            bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                               g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
            COLORREF g_col = is_outside ? th->text_accent_red : th->text_accent_blue;

            /* Top-left corner indicator for pixel-perfect placement */
            HPEN ghost_pen = CreatePen(PS_SOLID, 1, g_col);
            HPEN old_pen_g = (HPEN)SelectObject(mem_dc, ghost_pen);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx + 15, sy - 1);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx - 1, sy + 15);
            SelectObject(mem_dc, old_pen_g);
            DeleteObject(ghost_pen);

            char pri_badge[64];
            snprintf(pri_badge, sizeof(pri_badge), "Pri: %d%s", g_overlay_current_prio,
                     is_outside ? " (Off-Canvas)" : "");
            render_coord_badge_ex(mem_dc, sx + 24, sy - 12, pri_badge, th, g_col,
                                  is_outside ? th->text_accent_red : th->text_primary);
        }
    }

    /* 9.4.5 Ghost BackgroundAlpha (Step 1: Top-Left aligned with mouse cursor, 25% opacity) */
    if (g_placing_bgalpha && !g_placing_bgalpha_vector) {
        HDC ba_hdc = g_has_pending_bgalpha_img ? g_pending_bgalpha_img.hdc_mem :
                     (g_has_default_bgalpha_img ? g_default_bgalpha_img.hdc_mem : NULL);
        int img_w = g_has_pending_bgalpha_img ? g_pending_bgalpha_img.width :
                    (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
        int img_h = g_has_pending_bgalpha_img ? g_pending_bgalpha_img.height :
                    (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);

        if (!ba_hdc) {
            load_default_bgalpha_sprite();
            ba_hdc = g_has_default_bgalpha_img ? g_default_bgalpha_img.hdc_mem : NULL;
            img_w = g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160;
            img_h = g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140;
        }

        if (ba_hdc && g_mouse_screen_y >= TOOLBAR_HEIGHT && g_mouse_screen_x >= 0) {
            int sw = (int)roundf((float)img_w * g_zoom);
            int sh = (int)roundf((float)img_h * g_zoom);
            int sx = g_mouse_screen_x;
            int sy = g_mouse_screen_y;

            BLENDFUNCTION bf_ghost = { AC_SRC_OVER, 0, 64, AC_SRC_ALPHA };
            GdiAlphaBlend(mem_dc, sx, sy, sw, sh,
                          ba_hdc, 0, 0, img_w, img_h, bf_ghost);

            bool is_outside = (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w ||
                               g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h);
            COLORREF g_col = is_outside ? th->text_accent_red : th->text_accent_blue;

            /* Top-left corner indicator for pixel-perfect placement */
            HPEN ghost_pen = CreatePen(PS_SOLID, 1, g_col);
            HPEN old_pen_g = (HPEN)SelectObject(mem_dc, ghost_pen);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx + 15, sy - 1);
            MoveToEx(mem_dc, sx - 1, sy - 1, NULL);
            LineTo(mem_dc, sx - 1, sy + 15);
            SelectObject(mem_dc, old_pen_g);
            DeleteObject(ghost_pen);

            char pos_badge[64];
            snprintf(pos_badge, sizeof(pos_badge), "[X: %d, Y: %d]%s",
                     (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y),
                     is_outside ? " (Off-Canvas)" : "");
            render_coord_badge_ex(mem_dc, sx + 36, sy - 12, pos_badge, th, g_col,
                                  is_outside ? th->text_accent_red : th->text_primary);
        }
    }

    /* 9.4.6 BackgroundAlpha 2-Step Donut / Ring Direction Widget (Vx/Vy Alignment) */
    if (g_placing_bgalpha_vector) {
        render_bgalpha_vector_widget(mem_dc, &rc_canvas, th);
    }

    /* 9.4.6.1 Overlay Priority Adjustment Widget (Cutout / Sprite) */
    if (g_adjusting_overlay_priority && g_editing_prio_idx >= 0) {
        int target_x = 0, target_y = 0, target_w = 0, target_h = 0;
        const char *kind_str = "Cutout";
        if (g_editing_prio_type == 0 && g_editing_prio_idx < g_cutout_count) {
            LevelCutout *co = &g_cutouts[g_editing_prio_idx];
            int img_w = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
            int img_h = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
            target_x = rc_canvas.left + (int)roundf((float)co->x * g_zoom);
            target_y = rc_canvas.top + (int)roundf((float)co->y * g_zoom);
            target_w = (int)roundf((float)img_w * g_zoom);
            target_h = (int)roundf((float)img_h * g_zoom);
            kind_str = "Cutout";
        } else if (g_editing_prio_type == 1 && g_editing_prio_idx < g_sprite_count) {
            LevelSprite *sp = &g_sprites[g_editing_prio_idx];
            int img_w = sp->has_img ? sp->img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
            int img_h = sp->has_img ? sp->img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
            target_x = rc_canvas.left + (int)roundf((float)sp->x * g_zoom);
            target_y = rc_canvas.top + (int)roundf((float)sp->y * g_zoom);
            target_w = (int)roundf((float)img_w * g_zoom);
            target_h = (int)roundf((float)img_h * g_zoom);
            kind_str = "Sprite";
        }

        if (target_w > 0 && target_h > 0) {
            draw_topleft_corner_brackets(mem_dc, target_x, target_y, target_w, target_h, th->text_accent_blue);

            char pri_badge[128];
            snprintf(pri_badge, sizeof(pri_badge), "%s Priority: %d (Scroll Wheel: Adjust | LMB: Apply | RMB: Cancel)",
                     kind_str, g_pending_overlay_priority);
            int badge_y = (target_y - 28 >= rc_canvas.top + 4) ? (target_y - 28) : (target_y + target_h + 8);
            render_coord_badge(mem_dc, target_x + target_w / 2, badge_y, pri_badge, th);
        }
    }

    /* 9.4.7 Canvas Objects Selection Marquee Box */
    render_object_marquee_box(mem_dc, th);

    /* 9.5 Floating Workspace HUD Panels (Canvas Mode vs Curve Mode vs Overlay Mode vs Element Mode vs Preview Mode) */
    bool need_prio_edit = (g_mode_curve && g_curve_submode == CURVE_SUBMODE_PRIORITY && !g_hud_mode_collapsed) ||
                          (g_mode_overlay && g_has_canvas && !g_hud_overlay_collapsed &&
                           (get_active_selected_cutout_idx() >= 0 || get_active_selected_sprite_idx() >= 0));
    if (!need_prio_edit && g_edit_prio && IsWindowVisible(g_edit_prio)) {
        ShowWindow(g_edit_prio, SW_HIDE);
    }

    bool need_opacity_edit = (g_mode_overlay && g_has_canvas && !g_hud_overlay_collapsed &&
                              (g_placing_sprite || get_active_selected_sprite_idx() >= 0));
    if (!need_opacity_edit && g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
        ShowWindow(g_edit_overlay_opacity, SW_HIDE);
    }

    bool need_clamp_edit = (g_mode_curve && g_curve_submode == CURVE_SUBMODE_CLAMP && !g_hud_mode_collapsed);
    if (!need_clamp_edit && g_edit_clamp_dist && IsWindowVisible(g_edit_clamp_dist)) {
        ShowWindow(g_edit_clamp_dist, SW_HIDE);
    }

    bool need_zr_diff_edits = (g_mode_curve && g_curve_submode == CURVE_SUBMODE_DIFF && !g_hud_mode_collapsed);
    if (!need_zr_diff_edits) {
        hide_all_zr_diff_edits();
    }

    bool need_cv_edit = (g_mode_canvas && g_has_canvas && !g_hud_canvas_collapsed);
    if (!need_cv_edit) {
        if (g_edit_cv_w && IsWindowVisible(g_edit_cv_w)) ShowWindow(g_edit_cv_w, SW_HIDE);
        if (g_edit_cv_h && IsWindowVisible(g_edit_cv_h)) ShowWindow(g_edit_cv_h, SW_HIDE);
    }

    bool need_preview_title_edit = (!g_mode_canvas && !g_mode_curve && !g_mode_overlay && !g_mode_element && !g_hud_preview_info_collapsed && g_has_canvas);
    if (!need_preview_title_edit) {
        hide_all_map_attr_edits();
    }

    if (g_mode_canvas && g_has_canvas) {
        render_canvas_transform_handles(mem_dc, client_w, work_h, th);
        render_canvas_guide_hud(mem_dc, client_w, work_h, th);
        render_canvas_hud(mem_dc, client_w, work_h, th);
    } else if (g_mode_curve) {
        render_curve_submode_huds(mem_dc, client_w, work_h, th);
    } else if (g_mode_overlay && g_has_canvas) {
        render_overlay_guide_hud(mem_dc, client_w, work_h, th);
        render_overlay_hud(mem_dc, client_w, work_h, th);
    } else if (g_mode_element && g_has_canvas) {
        render_element_guide_hud(mem_dc, client_w, work_h, th);
        render_element_hud(mem_dc, client_w, work_h, th);
    } else {
        /* PREVIEW MODE (all edit modes toggled off) */
        render_preview_guide_hud(mem_dc, client_w, work_h, th);
        render_preview_hud(mem_dc, client_w, work_h, th);
        if (!g_hud_preview_info_collapsed) {
            render_map_attr_tooltip(mem_dc, client_w, work_h, th, g_hud_map_attr_hover, g_hud_map_attr_hover_y);
        }
    }

    if (g_hud_tool_tooltip.active &&
        (g_hud_tool_tooltip.anchor_below || g_mode_canvas || g_mode_curve || g_mode_overlay || g_mode_element ||
         g_hud_map_attr_hover == MAP_ATTR_HOVER_NONE)) {
        render_hud_tool_tooltip(mem_dc, client_w, th);
    }

    /* 10. BitBlt Workspace Only (Toolbar handled cleanly by child viewports) */
    BitBlt(hdc, 0, TOOLBAR_HEIGHT, client_w, work_h, mem_dc, 0, TOOLBAR_HEIGHT, SRCCOPY);
    g_active_scene_dc   = NULL;
    g_active_scene_bits = NULL;
}

