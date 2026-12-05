#if defined(__linux__)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include <pango/pangofc-fontmap.h>
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include "../common/win32_posix_shim.h"

#define ZP_OBJ_BITMAP 1
#define ZP_OBJ_PEN    2
#define ZP_OBJ_BRUSH  3
#define ZP_OBJ_FONT   4
#define ZP_OBJ_RGN    5

struct ZP_GDIOBJ__ {
    uint32_t type;
};

struct ZP_HBITMAP__ {
    uint32_t         type;
    int              width;
    int              height;
    double           scale;
    uint32_t        *bits;
    cairo_surface_t *surface;
    cairo_t         *cr;
    BOOL             ownsBits;
};

struct ZP_HPEN__ {
    uint32_t type;
    int      style;
    int      width;
    COLORREF color;
};

struct ZP_HBRUSH__ {
    uint32_t type;
    int      style;
    COLORREF color;
};

struct ZP_HFONT__ {
    uint32_t               type;
    PangoFontDescription  *desc;
    int                    height;
    char                   faceName[64];
};

struct ZP_HRGN__ {
    uint32_t type;
    RECT     rect;
};

struct ZP_HDC__ {
    cairo_t             *cr;
    cairo_surface_t     *targetSurface;
    struct ZP_HBITMAP__ *selectedBitmap;
    struct ZP_HPEN__    *selectedPen;
    struct ZP_HBRUSH__  *selectedBrush;
    struct ZP_HFONT__   *selectedFont;
    COLORREF             textColor;
    COLORREF             bkColor;
    int                  bkMode;
    POINT                curPos;
    int                  clipSaveDepth;
    int                  originClipStack[16];
    int                  originDepth;
    int                  polyFillMode;
    BOOL                 hasPath;
    double               baseScale;
};

static struct ZP_HBRUSH__ g_stock_null_brush  = { ZP_OBJ_BRUSH, 1, 0 };
static struct ZP_HBRUSH__ g_stock_white_brush = { ZP_OBJ_BRUSH, 0, 0x00FFFFFF };
static struct ZP_HBRUSH__ g_stock_black_brush = { ZP_OBJ_BRUSH, 0, 0x00000000 };
static struct ZP_HPEN__   g_stock_null_pen    = { ZP_OBJ_PEN,   1, 0, 0 };
static struct ZP_HPEN__   g_stock_black_pen   = { ZP_OBJ_PEN,   0, 1, 0x00000000 };
static struct ZP_HFONT__   g_stock_gui_font    = { ZP_OBJ_FONT, NULL, 13, "Atkinson Hyperlegible" };
static struct ZP_HFONT__   g_stock_fixed_font  = { ZP_OBJ_FONT, NULL, 12, "JetBrains Mono" };
static struct ZP_HBITMAP__ g_stock_1x1_bitmap  = { ZP_OBJ_BITMAP, 1, 1, 1.0, NULL, NULL, NULL, FALSE };

static struct ZP_HBITMAP__ *ensure_stock_1x1_bitmap(void) {
    if (!g_stock_1x1_bitmap.surface) {
        g_stock_1x1_bitmap.surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        g_stock_1x1_bitmap.cr = cairo_create(g_stock_1x1_bitmap.surface);
    }
    return &g_stock_1x1_bitmap;
}

static struct ZP_HFONT__ *ensure_stock_font(struct ZP_HFONT__ *f, const char *familyList, int absPx) {
    if (f && !f->desc) {
        PangoFontDescription *d = pango_font_description_new();
        pango_font_description_set_family(d, familyList);
        pango_font_description_set_absolute_size(d, (double)absPx * PANGO_SCALE);
        pango_font_description_set_weight(d, PANGO_WEIGHT_NORMAL);
        f->desc = d;
        f->height = absPx;
    }
    return f;
}

void zp_linux_hdc_set_base_scale(HDC hdc, double scale) {
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc) return;
    dc->baseScale = (scale > 0.1) ? scale : 1.0;
}

void zp_linux_hdc_push_origin(HDC hdc, int dx, int dy, int clip_w, int clip_h) {
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc || !dc->cr || dc->originDepth >= 16) return;
    dc->originClipStack[dc->originDepth++] = dc->clipSaveDepth;
    dc->clipSaveDepth = 0;
    cairo_save(dc->cr);
    cairo_rectangle(dc->cr, (double)dx, (double)dy,
                    (double)(clip_w > 0 ? clip_w : 0),
                    (double)(clip_h > 0 ? clip_h : 0));
    cairo_clip(dc->cr);
    cairo_translate(dc->cr, (double)dx, (double)dy);
}

void zp_linux_hdc_pop_origin(HDC hdc) {
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc || !dc->cr || dc->originDepth <= 0) return;
    while (dc->clipSaveDepth > 0) {
        cairo_restore(dc->cr);
        dc->clipSaveDepth--;
    }
    cairo_restore(dc->cr);
    dc->clipSaveDepth = dc->originClipStack[--dc->originDepth];
}

static inline void set_cairo_source_colorref(cairo_t *cr, COLORREF c, double alpha) {
    double r = (double)GetRValue(c) / 255.0;
    double g = (double)GetGValue(c) / 255.0;
    double b = (double)GetBValue(c) / 255.0;
    cairo_set_source_rgba(cr, r, g, b, alpha);
}

static inline cairo_surface_t *dc_surface(struct ZP_HDC__ *dc) {
    if (!dc) return NULL;
    if (dc->selectedBitmap && dc->selectedBitmap->surface) return dc->selectedBitmap->surface;
    return dc->targetSurface;
}

cairo_surface_t *zp_linux_get_hdc_surface(HDC hdc) {
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_surface_t *s = dc_surface(dc);
    if (s) cairo_surface_flush(s);
    return s;
}

HDC CreateCompatibleDC(HDC hdc) {
    (void)hdc;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)calloc(1, sizeof(struct ZP_HDC__));
    if (!dc) return NULL;
    struct ZP_HBITMAP__ *def_bm = ensure_stock_1x1_bitmap();
    dc->selectedBitmap = def_bm;
    dc->targetSurface  = def_bm->surface;
    dc->cr             = def_bm->cr;
    dc->selectedBrush  = &g_stock_white_brush;
    dc->selectedPen    = &g_stock_black_pen;
    dc->selectedFont   = ensure_stock_font(&g_stock_gui_font, "Atkinson Hyperlegible, Noto Sans, DejaVu Sans, Sans", 13);
    dc->textColor      = 0x00000000;
    dc->bkColor        = 0x00FFFFFF;
    dc->bkMode         = OPAQUE;
    dc->polyFillMode   = ALTERNATE;
    dc->baseScale      = 1.0;
    return (HDC)dc;
}

BOOL DeleteDC(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    while (dc->cr && dc->clipSaveDepth > 0) {
        cairo_restore(dc->cr);
        dc->clipSaveDepth--;
    }
    free(dc);
    return TRUE;
}

HBITMAP CreateDIBSection(HDC hdc, const BITMAPINFO *pbmi, UINT usage, void **ppvBits, HANDLE hSection, DWORD offset) {
    (void)hdc; (void)usage; (void)hSection; (void)offset;
    if (!pbmi || !ppvBits) return NULL;

    int width = (int)pbmi->bmiHeader.biWidth;
    int height = (int)pbmi->bmiHeader.biHeight;
    int absH = height < 0 ? -height : height;
    if (width <= 0 || absH <= 0) return NULL;

    uint32_t *bits = (uint32_t *)calloc((size_t)width * (size_t)absH, sizeof(uint32_t));
    if (!bits) return NULL;
    *ppvBits = bits;

    cairo_surface_t *surf = cairo_image_surface_create_for_data(
        (unsigned char *)bits, CAIRO_FORMAT_ARGB32, width, absH, width * 4);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        free(bits);
        *ppvBits = NULL;
        return NULL;
    }
    cairo_t *cr = cairo_create(surf);

    struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)calloc(1, sizeof(struct ZP_HBITMAP__));
    bmp->type = ZP_OBJ_BITMAP;
    bmp->width = width;
    bmp->height = absH;
    bmp->scale = 1.0;
    bmp->bits = bits;
    bmp->surface = surf;
    bmp->cr = cr;
    bmp->ownsBits = TRUE;
    return (HBITMAP)bmp;
}

static HBITMAP create_scaled_surface_bitmap(int cx, int cy, double scale, cairo_format_t fmt) {
    double sc = (scale > 1.01) ? scale : 1.0;
    int logW = cx > 0 ? cx : 1;
    int logH = cy > 0 ? cy : 1;
    int physW = (int)lround((double)logW * sc);
    int physH = (int)lround((double)logH * sc);
    if (physW < 1) physW = 1;
    if (physH < 1) physH = 1;

    uint32_t *bits = (uint32_t *)calloc((size_t)physW * (size_t)physH, sizeof(uint32_t));
    if (!bits) return NULL;

    cairo_surface_t *surf = cairo_image_surface_create_for_data(
        (unsigned char *)bits, fmt, physW, physH, physW * 4);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        free(bits);
        return NULL;
    }
    if (sc > 1.01) {
        cairo_surface_set_device_scale(surf, sc, sc);
    }
    cairo_t *cr = cairo_create(surf);

    struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)calloc(1, sizeof(struct ZP_HBITMAP__));
    bmp->type = ZP_OBJ_BITMAP;
    bmp->width = logW;
    bmp->height = logH;
    bmp->scale = sc;
    bmp->bits = bits;
    bmp->surface = surf;
    bmp->cr = cr;
    bmp->ownsBits = TRUE;
    return (HBITMAP)bmp;
}

HBITMAP CreateCompatibleBitmap(HDC hdc, int cx, int cy) {
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    double sc = (dc && dc->baseScale > 1.01) ? dc->baseScale : 1.0;
    return create_scaled_surface_bitmap(cx, cy, sc, CAIRO_FORMAT_ARGB32);
}

HBITMAP zp_linux_create_rgb24_dib_scaled(int cx, int cy, double scale) {
    return create_scaled_surface_bitmap(cx, cy, scale, CAIRO_FORMAT_RGB24);
}

HBITMAP zp_linux_create_rgb24_dib(int cx, int cy) {
    return create_scaled_surface_bitmap(cx, cy, 1.0, CAIRO_FORMAT_RGB24);
}

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ h) {
    if (!hdc || !h) return NULL;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    struct ZP_GDIOBJ__ *obj = (struct ZP_GDIOBJ__ *)h;

    if (obj->type == ZP_OBJ_BITMAP) {
        struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)obj;
        while (dc->cr && dc->clipSaveDepth > 0) {
            cairo_restore(dc->cr);
            dc->clipSaveDepth--;
        }
        HGDIOBJ old = dc->selectedBitmap;
        dc->selectedBitmap = bmp;
        dc->cr = bmp->cr;
        dc->targetSurface = bmp->surface;
        dc->baseScale = (bmp->scale > 0.1) ? bmp->scale : 1.0;
        dc->clipSaveDepth = 0;
        return old;
    } else if (obj->type == ZP_OBJ_PEN) {
        HGDIOBJ old = dc->selectedPen;
        dc->selectedPen = (struct ZP_HPEN__ *)obj;
        return old;
    } else if (obj->type == ZP_OBJ_BRUSH) {
        HGDIOBJ old = dc->selectedBrush;
        dc->selectedBrush = (struct ZP_HBRUSH__ *)obj;
        return old;
    } else if (obj->type == ZP_OBJ_FONT) {
        HGDIOBJ old = dc->selectedFont;
        dc->selectedFont = (struct ZP_HFONT__ *)obj;
        return old;
    }
    return NULL;
}

BOOL DeleteObject(HGDIOBJ ho) {
    if (!ho) return FALSE;
    if (ho == &g_stock_null_brush || ho == &g_stock_white_brush ||
        ho == &g_stock_black_brush || ho == &g_stock_null_pen ||
        ho == &g_stock_black_pen || ho == &g_stock_gui_font ||
        ho == &g_stock_fixed_font || ho == &g_stock_1x1_bitmap) {
        return TRUE;
    }
    struct ZP_GDIOBJ__ *obj = (struct ZP_GDIOBJ__ *)ho;
    uint32_t t = obj->type;
    obj->type = 0;
    if (t == ZP_OBJ_BITMAP) {
        struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)obj;
        if (bmp->cr) cairo_destroy(bmp->cr);
        if (bmp->surface) cairo_surface_destroy(bmp->surface);
        if (bmp->ownsBits && bmp->bits) free(bmp->bits);
        free(bmp);
    } else if (t == ZP_OBJ_FONT) {
        struct ZP_HFONT__ *f = (struct ZP_HFONT__ *)obj;
        if (f->desc) pango_font_description_free(f->desc);
        free(f);
    } else if (t == ZP_OBJ_PEN || t == ZP_OBJ_BRUSH || t == ZP_OBJ_RGN) {
        free(obj);
    }
    return TRUE;
}

HGDIOBJ GetStockObject(int i) {
    switch (i) {
        case NULL_BRUSH:        return (HGDIOBJ)&g_stock_null_brush;
        case WHITE_BRUSH:       return (HGDIOBJ)&g_stock_white_brush;
        case BLACK_BRUSH:       return (HGDIOBJ)&g_stock_black_brush;
        case NULL_PEN:          return (HGDIOBJ)&g_stock_null_pen;
        case DEFAULT_GUI_FONT:
        case 11: /* ANSI_VAR_FONT */
        case 13: /* SYSTEM_FONT */
            return (HGDIOBJ)ensure_stock_font(&g_stock_gui_font, "Atkinson Hyperlegible, Sans", 13);
        case SYSTEM_FIXED_FONT:
        case 10: /* ANSI_FIXED_FONT */
            return (HGDIOBJ)ensure_stock_font(&g_stock_fixed_font, "JetBrains Mono, Monospace", 12);
        default:                return (HGDIOBJ)&g_stock_white_brush;
    }
}

HGDIOBJ GetCurrentObject(HDC hdc, UINT type) {
    if (!hdc) return NULL;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    switch (type) {
        case OBJ_PEN:    return (HGDIOBJ)dc->selectedPen;
        case OBJ_BRUSH:  return (HGDIOBJ)dc->selectedBrush;
        case OBJ_FONT:   return (HGDIOBJ)dc->selectedFont;
        case OBJ_BITMAP: return (HGDIOBJ)dc->selectedBitmap;
        default:         return (HGDIOBJ)dc->selectedBitmap;
    }
}

int GetObjectA(HGDIOBJ hgdiobj, int cbBuffer, LPVOID lpvObject) {
    if (!hgdiobj) return 0;
    struct ZP_GDIOBJ__ *obj = (struct ZP_GDIOBJ__ *)hgdiobj;
    if (obj->type == ZP_OBJ_BITMAP) {
        if (!lpvObject) return (int)sizeof(BITMAP);
        struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)obj;
        BITMAP bm;
        memset(&bm, 0, sizeof(bm));
        bm.bmWidth = bmp->width;
        bm.bmHeight = bmp->height;
        bm.bmWidthBytes = bmp->width * 4;
        bm.bmPlanes = 1;
        bm.bmBitsPixel = 32;
        bm.bmBits = bmp->bits;
        int copySz = cbBuffer < (int)sizeof(BITMAP) ? cbBuffer : (int)sizeof(BITMAP);
        memcpy(lpvObject, &bm, (size_t)copySz);
        return copySz;
    } else if (obj->type == ZP_OBJ_PEN) {
        if (!lpvObject) return (int)sizeof(LOGPEN);
        struct ZP_HPEN__ *pen = (struct ZP_HPEN__ *)obj;
        LOGPEN lp;
        lp.lopnStyle = (UINT)pen->style;
        lp.lopnWidth.x = pen->width;
        lp.lopnWidth.y = 0;
        lp.lopnColor = pen->color;
        int copySz = cbBuffer < (int)sizeof(LOGPEN) ? cbBuffer : (int)sizeof(LOGPEN);
        memcpy(lpvObject, &lp, (size_t)copySz);
        return copySz;
    }
    return 0;
}

HPEN CreatePen(int iStyle, int cWidth, COLORREF color) {
    struct ZP_HPEN__ *pen = (struct ZP_HPEN__ *)malloc(sizeof(struct ZP_HPEN__));
    if (!pen) return NULL;
    pen->type  = ZP_OBJ_PEN;
    pen->style = iStyle;
    pen->width = cWidth > 0 ? cWidth : 1;
    pen->color = color;
    return (HPEN)pen;
}

HPEN CreatePenIndirect(const LOGPEN *plp) {
    if (!plp) return NULL;
    return CreatePen((int)plp->lopnStyle, (int)plp->lopnWidth.x, plp->lopnColor);
}

HPEN ExtCreatePen(DWORD iPenStyle, DWORD cWidth, const LOGBRUSH *plbrush, DWORD cStyle, const DWORD *pstyle) {
    (void)cStyle; (void)pstyle;
    COLORREF col = plbrush ? plbrush->lbColor : 0;
    return CreatePen((int)iPenStyle, (int)cWidth, col);
}

HBRUSH CreateSolidBrush(COLORREF color) {
    struct ZP_HBRUSH__ *br = (struct ZP_HBRUSH__ *)malloc(sizeof(struct ZP_HBRUSH__));
    if (!br) return NULL;
    br->type  = ZP_OBJ_BRUSH;
    br->style = 0;
    br->color = color;
    return (HBRUSH)br;
}

HFONT CreateFontA(int cHeight, int cWidth, int cEscapement, int cOrientation, int cWeight,
                  DWORD bItalic, DWORD bUnderline, DWORD bStrikeOut, DWORD iCharSet,
                  DWORD iOutPrecision, DWORD iClipPrecision, DWORD iQuality,
                  DWORD iPitchAndFamily, LPCSTR pszFaceName) {
    (void)cWidth; (void)cEscapement; (void)cOrientation; (void)bUnderline; (void)bStrikeOut;
    (void)iCharSet; (void)iOutPrecision; (void)iClipPrecision; (void)iQuality; (void)iPitchAndFamily;

    int pxSize = cHeight < 0 ? -cHeight : cHeight;
    if (pxSize <= 0) pxSize = 13;

    /* Match Windows 1:1 Win32 em-height for negative heights */
    double emPx = (cHeight < 0) ? (double)pxSize : ((double)pxSize * 0.85);
    if (emPx < 8.0) emPx = 8.0;

    const char *face = (pszFaceName && pszFaceName[0]) ? pszFaceName : "Atkinson Hyperlegible, Sans";
    char familyBuf[128];
    if (strcasecmp(face, "JetBrains Mono") == 0) {
        snprintf(familyBuf, sizeof(familyBuf), "JetBrains Mono, Monospace");
    } else if (strcasecmp(face, "Atkinson Hyperlegible") == 0) {
        snprintf(familyBuf, sizeof(familyBuf), "Atkinson Hyperlegible, Sans");
    } else {
        snprintf(familyBuf, sizeof(familyBuf), "%s, Sans", face);
    }

    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, familyBuf);
    pango_font_description_set_absolute_size(desc, emPx * PANGO_SCALE);
    pango_font_description_set_weight(desc, (cWeight >= FW_BOLD) ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_style(desc, bItalic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);

    struct ZP_HFONT__ *f = (struct ZP_HFONT__ *)calloc(1, sizeof(struct ZP_HFONT__));
    f->type = ZP_OBJ_FONT;
    f->desc = desc;
    f->height = (int)(emPx + 0.5);
    strncpy(f->faceName, face, sizeof(f->faceName) - 1);
    return (HFONT)f;
}

typedef struct {
    char tmpPath[256];
} ZP_FontHandle;

#define ZP_MAX_TEMP_FONTS 32
static char g_temp_font_paths[ZP_MAX_TEMP_FONTS][256];
static int  g_temp_font_count = 0;
static int  g_temp_font_atexit_registered = 0;

static void cleanup_temp_font_files(void) {
    for (int i = 0; i < g_temp_font_count; ++i) {
        if (g_temp_font_paths[i][0]) {
            unlink(g_temp_font_paths[i]);
            g_temp_font_paths[i][0] = '\0';
        }
    }
    g_temp_font_count = 0;
}

HANDLE AddFontMemResourceEx(void *pFileView, DWORD cjSize, void *pvResrved, DWORD *pNumFonts) {
    (void)pvResrved;
    if (!pFileView || cjSize == 0) return NULL;
    FcInit();
    char tmpl[] = "/tmp/zupather_font_XXXXXX.ttf";
    int fd = mkstemps(tmpl, 4);
    if (fd < 0) return NULL;
    ssize_t wr = write(fd, pFileView, (size_t)cjSize);
    close(fd);
    if (wr <= 0) {
        unlink(tmpl);
        return NULL;
    }
    FcConfigAppFontAddFile(FcConfigGetCurrent(), (const FcChar8 *)tmpl);
    PangoFontMap *fm = pango_cairo_font_map_get_default();
    if (fm && PANGO_IS_FC_FONT_MAP(fm)) {
        pango_fc_font_map_config_changed(PANGO_FC_FONT_MAP(fm));
    }
    if (!g_temp_font_atexit_registered) {
        atexit(cleanup_temp_font_files);
        g_temp_font_atexit_registered = 1;
    }
    if (g_temp_font_count < ZP_MAX_TEMP_FONTS) {
        snprintf(g_temp_font_paths[g_temp_font_count], sizeof(g_temp_font_paths[0]), "%s", tmpl);
        g_temp_font_count++;
    }
    if (pNumFonts) *pNumFonts = 1;
    ZP_FontHandle *fh = (ZP_FontHandle *)calloc(1, sizeof(ZP_FontHandle));
    if (fh) snprintf(fh->tmpPath, sizeof(fh->tmpPath), "%s", tmpl);
    return (HANDLE)fh;
}

BOOL RemoveFontMemResourceEx(HANDLE h) {
    if (!h) return FALSE;
    ZP_FontHandle *fh = (ZP_FontHandle *)h;
    if (fh->tmpPath[0]) {
        unlink(fh->tmpPath);
        for (int i = 0; i < g_temp_font_count; ++i) {
            if (strcmp(g_temp_font_paths[i], fh->tmpPath) == 0) {
                g_temp_font_paths[i][0] = '\0';
            }
        }
    }
    free(fh);
    return TRUE;
}

COLORREF SetTextColor(HDC hdc, COLORREF color) {
    if (!hdc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    COLORREF old = dc->textColor;
    dc->textColor = color;
    return old;
}

COLORREF SetBkColor(HDC hdc, COLORREF color) {
    if (!hdc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    COLORREF old = dc->bkColor;
    dc->bkColor = color;
    return old;
}

int SetBkMode(HDC hdc, int mode) {
    if (!hdc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    int old = dc->bkMode;
    dc->bkMode = mode;
    return old;
}

BOOL SetBrushOrgEx(HDC hdc, int x, int y, LPPOINT lppt) {
    (void)hdc; (void)x; (void)y; (void)lppt;
    return TRUE;
}

int SetROP2(HDC hdc, int rop2) {
    (void)hdc; (void)rop2;
    return R2_COPYPEN;
}

HRGN CreateRectRgn(int x1, int y1, int x2, int y2) {
    struct ZP_HRGN__ *rgn = (struct ZP_HRGN__ *)malloc(sizeof(struct ZP_HRGN__));
    if (!rgn) return NULL;
    rgn->type = ZP_OBJ_RGN;
    rgn->rect.left = x1 < x2 ? x1 : x2;
    rgn->rect.top = y1 < y2 ? y1 : y2;
    rgn->rect.right = x1 > x2 ? x1 : x2;
    rgn->rect.bottom = y1 > y2 ? y1 : y2;
    return (HRGN)rgn;
}

int SelectClipRgn(HDC hdc, HRGN hrgn) {
    if (!hdc) return ERROR;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return ERROR;
    while (dc->clipSaveDepth > 0) {
        cairo_restore(dc->cr);
        dc->clipSaveDepth--;
    }
    if (!hrgn) return NULLREGION;
    struct ZP_HRGN__ *rgn = (struct ZP_HRGN__ *)hrgn;
    cairo_save(dc->cr);
    dc->clipSaveDepth = 1;
    cairo_rectangle(dc->cr, rgn->rect.left, rgn->rect.top,
                    rgn->rect.right - rgn->rect.left, rgn->rect.bottom - rgn->rect.top);
    cairo_clip(dc->cr);
    return SIMPLEREGION;
}

int CombineRgn(HRGN hrgnDst, HRGN hrgnSrc1, HRGN hrgnSrc2, int iMode) {
    if (!hrgnDst || !hrgnSrc1) return ERROR;
    struct ZP_HRGN__ *dst = (struct ZP_HRGN__ *)hrgnDst;
    struct ZP_HRGN__ *s1 = (struct ZP_HRGN__ *)hrgnSrc1;
    struct ZP_HRGN__ *s2 = (struct ZP_HRGN__ *)hrgnSrc2;
    if (iMode == RGN_COPY || !s2) {
        dst->rect = s1->rect;
    } else if (iMode == RGN_AND) {
        IntersectRect(&dst->rect, &s1->rect, &s2->rect);
    } else if (iMode == RGN_OR) {
        UnionRect(&dst->rect, &s1->rect, &s2->rect);
    } else {
        dst->rect = s1->rect;
    }
    return SIMPLEREGION;
}

int GetClipBox(HDC hdc, LPRECT lprect) {
    if (!hdc || !lprect) return ERROR;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (dc->selectedBitmap) {
        lprect->left = 0; lprect->top = 0;
        lprect->right = dc->selectedBitmap->width;
        lprect->bottom = dc->selectedBitmap->height;
        return SIMPLEREGION;
    }
    cairo_surface_t *s = dc_surface(dc);
    if (s) {
        double sc = (dc->baseScale > 0.1) ? dc->baseScale : 1.0;
        lprect->left = 0; lprect->top = 0;
        lprect->right = (LONG)lround((double)cairo_image_surface_get_width(s) / sc);
        lprect->bottom = (LONG)lround((double)cairo_image_surface_get_height(s) / sc);
        return SIMPLEREGION;
    }
    lprect->left = lprect->top = 0; lprect->right = 800; lprect->bottom = 600;
    return NULLREGION;
}

int ExcludeClipRect(HDC hdc, int left, int top, int right, int bottom) {
    (void)hdc; (void)left; (void)top; (void)right; (void)bottom;
    return SIMPLEREGION;
}

static void apply_pen_to_cairo(struct ZP_HDC__ *dc) {
    struct ZP_HPEN__ *pen = dc->selectedPen;
    set_cairo_source_colorref(dc->cr, pen->color, 1.0);
    cairo_set_line_width(dc->cr, pen->width > 0 ? (double)pen->width : 1.0);
    if ((pen->style & PS_DASH) == PS_DASH) {
        double dashes[] = { 6.0, 4.0 };
        cairo_set_dash(dc->cr, dashes, 2, 0.0);
    } else if ((pen->style & PS_DOT) == PS_DOT) {
        double dashes[] = { 2.0, 3.0 };
        cairo_set_dash(dc->cr, dashes, 2, 0.0);
    } else {
        cairo_set_dash(dc->cr, NULL, 0, 0.0);
    }
}

BOOL MoveToEx(HDC hdc, int x, int y, LPPOINT lppt) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (lppt) *lppt = dc->curPos;
    dc->curPos.x = x;
    dc->curPos.y = y;
    if (dc->hasPath && dc->cr) {
        cairo_move_to(dc->cr, (double)x + 0.5, (double)y + 0.5);
    }
    return TRUE;
}

BOOL LineTo(HDC hdc, int x, int y) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    if (dc->hasPath) {
        cairo_line_to(cr, (double)x + 0.5, (double)y + 0.5);
        dc->curPos.x = x;
        dc->curPos.y = y;
        return TRUE;
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen && dc->selectedPen->style != PS_NULL) {
        cairo_save(cr);
        apply_pen_to_cairo(dc);
        cairo_move_to(cr, (double)dc->curPos.x + 0.5, (double)dc->curPos.y + 0.5);
        cairo_line_to(cr, (double)x + 0.5, (double)y + 0.5);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    dc->curPos.x = x;
    dc->curPos.y = y;
    return TRUE;
}

BOOL Polyline(HDC hdc, const POINT *apt, int cpt) {
    if (!hdc || !apt || cpt < 2) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    if (!dc->selectedPen || dc->selectedPen == &g_stock_null_pen || dc->selectedPen->style == PS_NULL) return TRUE;
    cairo_save(cr);
    apply_pen_to_cairo(dc);
    cairo_move_to(cr, (double)apt[0].x + 0.5, (double)apt[0].y + 0.5);
    for (int i = 1; i < cpt; ++i) cairo_line_to(cr, (double)apt[i].x + 0.5, (double)apt[i].y + 0.5);
    cairo_stroke(cr);
    cairo_restore(cr);
    dc->curPos = apt[cpt - 1];
    return TRUE;
}

BOOL Rectangle(HDC hdc, int left, int top, int right, int bottom) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    double w = (double)(right - left);
    double h = (double)(bottom - top);
    if (w <= 0 || h <= 0) return FALSE;

    cairo_save(cr);
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush && dc->selectedBrush->style == 0) {
        set_cairo_source_colorref(cr, dc->selectedBrush->color, 1.0);
        cairo_rectangle(cr, (double)left, (double)top, w, h);
        cairo_fill(cr);
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen && dc->selectedPen->style != PS_NULL) {
        apply_pen_to_cairo(dc);
        cairo_rectangle(cr, (double)left + 0.5, (double)top + 0.5, w > 1 ? w - 1 : w, h > 1 ? h - 1 : h);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    return TRUE;
}

static void add_roundrect_path(cairo_t *cr, double x, double y, double w, double h, double rx, double ry) {
    double r = (rx < ry ? rx : ry);
    if (r > w * 0.5) r = w * 0.5;
    if (r > h * 0.5) r = h * 0.5;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2.0, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2.0);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(cr);
}

BOOL RoundRect(HDC hdc, int left, int top, int right, int bottom, int width, int height) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    double w = (double)(right - left);
    double h = (double)(bottom - top);
    if (w <= 0 || h <= 0) return FALSE;

    cairo_save(cr);
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush && dc->selectedBrush->style == 0) {
        set_cairo_source_colorref(cr, dc->selectedBrush->color, 1.0);
        add_roundrect_path(cr, (double)left, (double)top, w, h, width * 0.5, height * 0.5);
        cairo_fill(cr);
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen && dc->selectedPen->style != PS_NULL) {
        apply_pen_to_cairo(dc);
        add_roundrect_path(cr, (double)left + 0.5, (double)top + 0.5, w > 1 ? w - 1 : w, h > 1 ? h - 1 : h, width * 0.5, height * 0.5);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    return TRUE;
}

BOOL Ellipse(HDC hdc, int left, int top, int right, int bottom) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    double w = (double)(right - left);
    double h = (double)(bottom - top);
    if (w <= 0 || h <= 0) return FALSE;

    cairo_save(cr);
    cairo_translate(cr, (double)left + w * 0.5, (double)top + h * 0.5);
    cairo_scale(cr, w * 0.5, h * 0.5);
    cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * M_PI);
    cairo_restore(cr);

    cairo_save(cr);
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush && dc->selectedBrush->style == 0) {
        set_cairo_source_colorref(cr, dc->selectedBrush->color, 1.0);
        cairo_fill_preserve(cr);
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen && dc->selectedPen->style != PS_NULL) {
        apply_pen_to_cairo(dc);
        cairo_stroke(cr);
    } else {
        cairo_new_path(cr);
    }
    cairo_restore(cr);
    return TRUE;
}

BOOL Polygon(HDC hdc, const POINT *apt, int cpt) {
    if (!hdc || !apt || cpt < 2) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    cairo_save(cr);
    cairo_set_fill_rule(cr, dc->polyFillMode == WINDING ? CAIRO_FILL_RULE_WINDING : CAIRO_FILL_RULE_EVEN_ODD);
    cairo_move_to(cr, (double)apt[0].x + 0.5, (double)apt[0].y + 0.5);
    for (int i = 1; i < cpt; ++i) cairo_line_to(cr, (double)apt[i].x + 0.5, (double)apt[i].y + 0.5);
    cairo_close_path(cr);
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush && dc->selectedBrush->style == 0) {
        set_cairo_source_colorref(cr, dc->selectedBrush->color, 1.0);
        cairo_fill_preserve(cr);
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen && dc->selectedPen->style != PS_NULL) {
        apply_pen_to_cairo(dc);
        cairo_stroke(cr);
    } else {
        cairo_new_path(cr);
    }
    cairo_restore(cr);
    return TRUE;
}

BOOL PolyBezier(HDC hdc, const POINT *apt, DWORD cpt) {
    if (!hdc || !apt || cpt < 4) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    cairo_save(cr);
    apply_pen_to_cairo(dc);
    cairo_move_to(cr, (double)apt[0].x, (double)apt[0].y);
    for (DWORD i = 1; i + 2 < cpt; i += 3) {
        cairo_curve_to(cr, apt[i].x, apt[i].y, apt[i + 1].x, apt[i + 1].y, apt[i + 2].x, apt[i + 2].y);
    }
    if (!dc->hasPath) cairo_stroke(cr);
    cairo_restore(cr);
    dc->curPos = apt[cpt - 1];
    return TRUE;
}

BOOL PolyBezierTo(HDC hdc, const POINT *apt, DWORD cpt) {
    if (!hdc || !apt || cpt < 3) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    cairo_t *cr = dc->cr;
    if (!cr) return FALSE;
    if (!dc->hasPath) {
        cairo_move_to(cr, (double)dc->curPos.x, (double)dc->curPos.y);
    }
    for (DWORD i = 0; i + 2 < cpt; i += 3) {
        cairo_curve_to(cr, apt[i].x, apt[i].y, apt[i + 1].x, apt[i + 1].y, apt[i + 2].x, apt[i + 2].y);
    }
    if (!dc->hasPath && dc->selectedPen && dc->selectedPen != &g_stock_null_pen) {
        cairo_save(cr);
        apply_pen_to_cairo(dc);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    dc->curPos = apt[cpt - 1];
    return TRUE;
}

BOOL BeginPath(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (dc->cr) {
        cairo_new_path(dc->cr);
        dc->hasPath = TRUE;
    }
    return TRUE;
}

BOOL CloseFigure(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (dc->cr) cairo_close_path(dc->cr);
    return TRUE;
}

BOOL EndPath(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    dc->hasPath = FALSE;
    return TRUE;
}

BOOL FillPath(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return FALSE;
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush) {
        cairo_save(dc->cr);
        cairo_set_fill_rule(dc->cr, dc->polyFillMode == WINDING ? CAIRO_FILL_RULE_WINDING : CAIRO_FILL_RULE_EVEN_ODD);
        set_cairo_source_colorref(dc->cr, dc->selectedBrush->color, 1.0);
        cairo_fill(dc->cr);
        cairo_restore(dc->cr);
    } else {
        cairo_new_path(dc->cr);
    }
    return TRUE;
}

BOOL StrokePath(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return FALSE;
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen) {
        cairo_save(dc->cr);
        apply_pen_to_cairo(dc);
        cairo_stroke(dc->cr);
        cairo_restore(dc->cr);
    } else {
        cairo_new_path(dc->cr);
    }
    return TRUE;
}

BOOL StrokeAndFillPath(HDC hdc) {
    if (!hdc) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return FALSE;
    if (dc->selectedBrush && dc->selectedBrush != &g_stock_null_brush) {
        cairo_save(dc->cr);
        cairo_set_fill_rule(dc->cr, dc->polyFillMode == WINDING ? CAIRO_FILL_RULE_WINDING : CAIRO_FILL_RULE_EVEN_ODD);
        set_cairo_source_colorref(dc->cr, dc->selectedBrush->color, 1.0);
        cairo_fill_preserve(dc->cr);
        cairo_restore(dc->cr);
    }
    if (dc->selectedPen && dc->selectedPen != &g_stock_null_pen) {
        cairo_save(dc->cr);
        apply_pen_to_cairo(dc);
        cairo_stroke(dc->cr);
        cairo_restore(dc->cr);
    } else {
        cairo_new_path(dc->cr);
    }
    return TRUE;
}

COLORREF SetPixel(HDC hdc, int x, int y, COLORREF color) {
    if (!hdc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (dc->selectedBitmap && dc->selectedBitmap->bits) {
        int w = dc->selectedBitmap->width, h = dc->selectedBitmap->height;
        if (x >= 0 && x < w && y >= 0 && y < h) {
            cairo_surface_flush(dc->selectedBitmap->surface);
            dc->selectedBitmap->bits[y * w + x] =
                (0xFFu << 24) | ((uint32_t)GetRValue(color) << 16) | ((uint32_t)GetGValue(color) << 8) | GetBValue(color);
            cairo_surface_mark_dirty(dc->selectedBitmap->surface);
            return color;
        }
    }
    return 0;
}

COLORREF GetPixel(HDC hdc, int x, int y) {
    if (!hdc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (dc->selectedBitmap && dc->selectedBitmap->bits) {
        int w = dc->selectedBitmap->width, h = dc->selectedBitmap->height;
        if (x >= 0 && x < w && y >= 0 && y < h) {
            cairo_surface_flush(dc->selectedBitmap->surface);
            uint32_t px = dc->selectedBitmap->bits[y * w + x];
            return RGB((px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF);
        }
    }
    return 0;
}

int GetDIBits(HDC hdc, HBITMAP hbm, UINT start, UINT cLines, LPVOID lpvBits, LPBITMAPINFO lpbmi, UINT usage) {
    (void)hdc; (void)usage;
    if (!hbm || !lpbmi) return 0;
    struct ZP_HBITMAP__ *bmp = (struct ZP_HBITMAP__ *)hbm;
    if (bmp->surface) cairo_surface_flush(bmp->surface);
    lpbmi->bmiHeader.biWidth = bmp->width;
    lpbmi->bmiHeader.biHeight = -bmp->height;
    lpbmi->bmiHeader.biPlanes = 1;
    lpbmi->bmiHeader.biBitCount = 32;
    lpbmi->bmiHeader.biCompression = BI_RGB;
    if (lpvBits && bmp->bits && start < (UINT)bmp->height) {
        UINT lines = cLines;
        if (start + lines > (UINT)bmp->height) lines = (UINT)bmp->height - start;
        memcpy(lpvBits, bmp->bits + (size_t)start * (size_t)bmp->width, (size_t)lines * (size_t)bmp->width * 4u);
        return (int)lines;
    }
    return bmp->height;
}

int FillRect(HDC hdc, const RECT *lprc, HBRUSH hbr) {
    if (!hdc || !lprc || !hbr) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return 0;
    struct ZP_HBRUSH__ *br = (struct ZP_HBRUSH__ *)hbr;
    if (br == &g_stock_null_brush) return 1;
    double w = (double)(lprc->right - lprc->left);
    double h = (double)(lprc->bottom - lprc->top);
    if (w <= 0 || h <= 0) return 1;
    cairo_save(dc->cr);
    set_cairo_source_colorref(dc->cr, br->color, 1.0);
    cairo_rectangle(dc->cr, (double)lprc->left, (double)lprc->top, w, h);
    cairo_fill(dc->cr);
    cairo_restore(dc->cr);
    return 1;
}

int FrameRect(HDC hdc, const RECT *lprc, HBRUSH hbr) {
    if (!hdc || !lprc || !hbr) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    if (!dc->cr) return 0;
    struct ZP_HBRUSH__ *br = (struct ZP_HBRUSH__ *)hbr;
    if (br == &g_stock_null_brush) return 1;
    double w = (double)(lprc->right - lprc->left);
    double h = (double)(lprc->bottom - lprc->top);
    if (w <= 0 || h <= 0) return 1;
    cairo_save(dc->cr);
    set_cairo_source_colorref(dc->cr, br->color, 1.0);
    cairo_set_line_width(dc->cr, 1.0);
    cairo_rectangle(dc->cr, (double)lprc->left + 0.5, (double)lprc->top + 0.5, w > 1 ? w - 1 : w, h > 1 ? h - 1 : h);
    cairo_stroke(dc->cr);
    cairo_restore(dc->cr);
    return 1;
}

BOOL BitBlt(HDC hdcDest, int xDest, int yDest, int w, int h, HDC hdcSrc, int xSrc, int ySrc, DWORD rop) {
    if (!hdcDest || w <= 0 || h <= 0) return FALSE;
    struct ZP_HDC__ *dDest = (struct ZP_HDC__ *)hdcDest;
    if (!dDest->cr) return FALSE;
    if (rop == BLACKNESS) {
        cairo_save(dDest->cr);
        cairo_set_source_rgb(dDest->cr, 0, 0, 0);
        cairo_rectangle(dDest->cr, xDest, yDest, w, h);
        cairo_fill(dDest->cr);
        cairo_restore(dDest->cr);
        return TRUE;
    } else if (rop == WHITENESS) {
        cairo_save(dDest->cr);
        cairo_set_source_rgb(dDest->cr, 1, 1, 1);
        cairo_rectangle(dDest->cr, xDest, yDest, w, h);
        cairo_fill(dDest->cr);
        cairo_restore(dDest->cr);
        return TRUE;
    }
    struct ZP_HDC__ *dSrc = (struct ZP_HDC__ *)hdcSrc;
    cairo_surface_t *srcSurf = dc_surface(dSrc);
    if (!srcSurf || cairo_surface_status(srcSurf) != CAIRO_STATUS_SUCCESS) return FALSE;
    if (dSrc->selectedBitmap && dSrc->selectedBitmap->bits) {
        cairo_surface_flush(srcSurf);
        cairo_surface_mark_dirty(srcSurf);
    }

    /* Ultra-fast 1:1 unscaled memcpy row blit when both HDCs point to raw 32-bit DIB bits */
    if (rop == SRCCOPY &&
        dDest->clipSaveDepth == 0 && dDest->originDepth == 0 && dDest->baseScale <= 1.01 &&
        dDest->selectedBitmap && dDest->selectedBitmap->bits && dDest->selectedBitmap->scale <= 1.01 &&
        dSrc->selectedBitmap && dSrc->selectedBitmap->bits && dSrc->selectedBitmap->scale <= 1.01 &&
        dSrc->originDepth == 0) {
        int dstW = dDest->selectedBitmap->width;
        int dstH = dDest->selectedBitmap->height;
        int srcW = dSrc->selectedBitmap->width;
        int srcH = dSrc->selectedBitmap->height;
        int sx0 = xSrc, sy0 = ySrc, dx0 = xDest, dy0 = yDest, cw = w, ch = h;
        if (dx0 < 0) { sx0 -= dx0; cw += dx0; dx0 = 0; }
        if (dy0 < 0) { sy0 -= dy0; ch += dy0; dy0 = 0; }
        if (sx0 < 0) { dx0 -= sx0; cw += sx0; sx0 = 0; }
        if (sy0 < 0) { dy0 -= sy0; ch += sy0; sy0 = 0; }
        if (dx0 + cw > dstW) cw = dstW - dx0;
        if (dy0 + ch > dstH) ch = dstH - dy0;
        if (sx0 + cw > srcW) cw = srcW - sx0;
        if (sy0 + ch > srcH) ch = srcH - sy0;
        if (cw > 0 && ch > 0) {
            cairo_surface_t *dstSurf = dDest->selectedBitmap->surface;
            if (dstSurf) cairo_surface_flush(dstSurf);
            uint32_t *dstPx = dDest->selectedBitmap->bits;
            const uint32_t *srcPx = dSrc->selectedBitmap->bits;
            size_t rowBytes = (size_t)cw * 4u;
            for (int r = 0; r < ch; ++r) {
                memcpy(dstPx + (size_t)(dy0 + r) * (size_t)dstW + dx0,
                       srcPx + (size_t)(sy0 + r) * (size_t)srcW + sx0,
                       rowBytes);
            }
            if (dstSurf) cairo_surface_mark_dirty(dstSurf);
        }
        return TRUE;
    }

    cairo_save(dDest->cr);
    cairo_set_operator(dDest->cr, CAIRO_OPERATOR_SOURCE);
    cairo_rectangle(dDest->cr, xDest, yDest, w, h);
    cairo_clip(dDest->cr);
    cairo_set_source_surface(dDest->cr, srcSurf, xDest - xSrc, yDest - ySrc);
    cairo_paint(dDest->cr);
    cairo_restore(dDest->cr);
    return TRUE;
}

BOOL StretchBlt(HDC hdcDest, int xDest, int yDest, int wDest, int hDest,
                HDC hdcSrc, int xSrc, int ySrc, int wSrc, int hSrc, DWORD rop) {
    (void)rop;
    if (!hdcDest || !hdcSrc || wDest <= 0 || hDest <= 0 || wSrc <= 0 || hSrc <= 0) return FALSE;
    struct ZP_HDC__ *dDest = (struct ZP_HDC__ *)hdcDest;
    struct ZP_HDC__ *dSrc  = (struct ZP_HDC__ *)hdcSrc;
    cairo_surface_t *srcSurf = dc_surface(dSrc);
    if (!dDest->cr || !srcSurf || cairo_surface_status(srcSurf) != CAIRO_STATUS_SUCCESS) return FALSE;
    if (dSrc->selectedBitmap && dSrc->selectedBitmap->bits) {
        cairo_surface_flush(srcSurf);
        cairo_surface_mark_dirty(srcSurf);
    }
    cairo_save(dDest->cr);
    cairo_set_operator(dDest->cr, CAIRO_OPERATOR_SOURCE);
    cairo_rectangle(dDest->cr, xDest, yDest, wDest, hDest);
    cairo_clip(dDest->cr);
    cairo_translate(dDest->cr, xDest, yDest);
    cairo_scale(dDest->cr, (double)wDest / (double)wSrc, (double)hDest / (double)hSrc);
    cairo_set_source_surface(dDest->cr, srcSurf, -xSrc, -ySrc);
    cairo_pattern_set_filter(cairo_get_source(dDest->cr),
        (wDest == wSrc && hDest == hSrc) ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_BILINEAR);
    cairo_paint(dDest->cr);
    cairo_restore(dDest->cr);
    return TRUE;
}

BOOL AlphaBlend(HDC hdcDest, int xoriginDest, int yoriginDest, int wDest, int hDest,
                HDC hdcSrc, int xoriginSrc, int yoriginSrc, int wSrc, int hSrc,
                BLENDFUNCTION ftn) {
    if (!hdcDest || !hdcSrc || wDest <= 0 || hDest <= 0 || wSrc <= 0 || hSrc <= 0) return FALSE;
    struct ZP_HDC__ *dDest = (struct ZP_HDC__ *)hdcDest;
    struct ZP_HDC__ *dSrc  = (struct ZP_HDC__ *)hdcSrc;
    cairo_surface_t *srcSurf = dc_surface(dSrc);
    if (!dDest->cr || !srcSurf || cairo_surface_status(srcSurf) != CAIRO_STATUS_SUCCESS) return FALSE;
    if (dSrc->selectedBitmap && dSrc->selectedBitmap->bits) {
        cairo_surface_flush(srcSurf);
        cairo_surface_mark_dirty(srcSurf);
    }
    cairo_save(dDest->cr);
    cairo_set_operator(dDest->cr, CAIRO_OPERATOR_OVER);
    cairo_rectangle(dDest->cr, xoriginDest, yoriginDest, wDest, hDest);
    cairo_clip(dDest->cr);
    cairo_translate(dDest->cr, xoriginDest, yoriginDest);
    cairo_scale(dDest->cr, (double)wDest / (double)wSrc, (double)hDest / (double)hSrc);
    cairo_set_source_surface(dDest->cr, srcSurf, -xoriginSrc, -yoriginSrc);
    cairo_pattern_set_filter(cairo_get_source(dDest->cr),
        (wDest == wSrc && hDest == hSrc) ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_BILINEAR);
    cairo_paint_with_alpha(dDest->cr, (double)ftn.SourceConstantAlpha / 255.0);
    cairo_restore(dDest->cr);
    return TRUE;
}

int SetStretchBltMode(HDC hdc, int mode) {
    (void)hdc; (void)mode;
    return HALFTONE;
}

int SetPolyFillMode(HDC hdc, int mode) {
    if (!hdc) return ALTERNATE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    int old = dc->polyFillMode;
    dc->polyFillMode = mode;
    return old;
}

/* =========================================================================
 * Typography & Text Layout via PangoCairo
 * ========================================================================= */
static cairo_surface_t *s_scratch_surf = NULL;
static cairo_t *s_scratch_cr = NULL;

static cairo_t *ensure_scratch_cairo(void) {
    if (!s_scratch_surf) {
        s_scratch_surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8);
        s_scratch_cr = cairo_create(s_scratch_surf);
    }
    return s_scratch_cr;
}

static void apply_pango_font(PangoLayout *layout, struct ZP_HDC__ *dc) {
    if (dc && dc->selectedFont && dc->selectedFont->desc) {
        pango_layout_set_font_description(layout, dc->selectedFont->desc);
    } else {
        struct ZP_HFONT__ *def = ensure_stock_font(&g_stock_gui_font, "Atkinson Hyperlegible, Sans", 13);
        pango_layout_set_font_description(layout, def->desc);
    }
}

int DrawTextA(HDC hdc, LPCSTR lpchText, int cchText, LPRECT lprc, UINT format) {
    if (!hdc || !lpchText || !lprc) return 0;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    size_t len = (cchText < 0) ? strlen(lpchText) : (size_t)cchText;
    if (len == 0) {
        if (format & DT_CALCRECT) {
            lprc->right = lprc->left;
            lprc->bottom = lprc->top;
        }
        return 0;
    }

    char *clean = (char *)malloc(len + 1);
    if (!clean) return 0;
    size_t out_len = 0;
    bool strip_amp = !(format & DT_NOPREFIX);
    for (size_t i = 0; i < len; ++i) {
        if (strip_amp && lpchText[i] == '&') {
            if (i + 1 < len && lpchText[i + 1] == '&') {
                clean[out_len++] = '&';
                i++;
            } else if (i + 1 >= len || lpchText[i + 1] == ' ') {
                clean[out_len++] = '&';
            }
            continue;
        }
        clean[out_len++] = lpchText[i];
    }
    clean[out_len] = '\0';

    cairo_t *cr = dc->cr ? dc->cr : ensure_scratch_cairo();
    PangoLayout *layout = pango_cairo_create_layout(cr);
    apply_pango_font(layout, dc);

    int boxW = (lprc->right > lprc->left) ? (lprc->right - lprc->left) : 0;
    int boxH = (lprc->bottom > lprc->top) ? (lprc->bottom - lprc->top) : 0;
    if ((format & DT_WORDBREAK) && boxW > 0) {
        pango_layout_set_width(layout, boxW * PANGO_SCALE);
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    }
    if ((format & DT_SINGLELINE) && boxW > 0) {
        if (format & DT_END_ELLIPSIS) {
            pango_layout_set_width(layout, boxW * PANGO_SCALE);
            pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        } else if (format & DT_PATH_ELLIPSIS) {
            pango_layout_set_width(layout, boxW * PANGO_SCALE);
            pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_MIDDLE);
        }
    }
    if (format & DT_CENTER) pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    else if (format & DT_RIGHT) pango_layout_set_alignment(layout, PANGO_ALIGN_RIGHT);
    else pango_layout_set_alignment(layout, PANGO_ALIGN_LEFT);

    if (g_utf8_validate(clean, (gssize)out_len, NULL)) {
        pango_layout_set_text(layout, clean, (int)out_len);
    } else {
        gsize br = 0, bw = 0;
        gchar *u8 = g_convert(clean, (gssize)out_len, "UTF-8", "ISO-8859-1", &br, &bw, NULL);
        if (u8) {
            pango_layout_set_text(layout, u8, (int)bw);
            g_free(u8);
        } else {
            pango_layout_set_text(layout, "", 0);
        }
    }
    free(clean);

    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(layout, &pw, &ph);

    if (format & DT_CALCRECT) {
        lprc->right = lprc->left + pw;
        lprc->bottom = lprc->top + ph;
        g_object_unref(layout);
        return ph;
    }

    if (dc->cr) {
        cairo_save(dc->cr);
        if (!(format & DT_NOCLIP) && boxW > 0 && boxH > 0) {
            int clipY = lprc->top;
            int clipH = boxH;
            if ((format & DT_VCENTER) && ph > boxH) {
                clipY -= 2;
                clipH += 4;
            }
            cairo_rectangle(dc->cr, lprc->left, clipY, boxW, clipH);
            cairo_clip(dc->cr);
        }
        int dx = lprc->left;
        if (pango_layout_get_width(layout) < 0) {
            if (format & DT_CENTER) dx = lprc->left + (boxW - pw) / 2;
            else if (format & DT_RIGHT) dx = lprc->right - pw;
        }
        int dy = lprc->top;
        if (format & DT_VCENTER) dy = lprc->top + (boxH - ph) / 2;
        else if (format & DT_BOTTOM) dy = lprc->bottom - ph;

        set_cairo_source_colorref(dc->cr, dc->textColor, 1.0);
        cairo_move_to(dc->cr, (double)dx, (double)dy);
        pango_cairo_show_layout(dc->cr, layout);
        cairo_restore(dc->cr);
    }
    g_object_unref(layout);
    return ph;
}

int DrawTextW(HDC hdc, LPCWSTR lpchText, int cchText, LPRECT lprc, UINT format) {
    if (!lpchText) return 0;
    (void)cchText;
    char buf[1024];
    size_t n = wcstombs(buf, lpchText, sizeof(buf) - 1);
    if (n == (size_t)-1) return 0;
    buf[n] = '\0';
    return DrawTextA(hdc, buf, (int)n, lprc, format);
}

BOOL GetTextExtentPoint32A(HDC hdc, LPCSTR lpString, int c, LPSIZE lpsz) {
    if (!lpString || !lpsz) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    size_t len = (c < 0) ? strlen(lpString) : (size_t)c;
    if (len == 0) {
        lpsz->cx = 0;
        lpsz->cy = (dc && dc->selectedFont) ? dc->selectedFont->height : 12;
        return TRUE;
    }
    cairo_t *cr = (dc && dc->cr) ? dc->cr : ensure_scratch_cairo();
    PangoLayout *layout = pango_cairo_create_layout(cr);
    apply_pango_font(layout, dc);
    if (g_utf8_validate(lpString, (gssize)len, NULL)) {
        pango_layout_set_text(layout, lpString, (int)len);
    } else {
        gsize br = 0, bw = 0;
        gchar *u8 = g_convert(lpString, (gssize)len, "UTF-8", "ISO-8859-1", &br, &bw, NULL);
        if (u8) { pango_layout_set_text(layout, u8, (int)bw); g_free(u8); }
    }
    int pw = 0, ph = 0;
    pango_layout_get_pixel_size(layout, &pw, &ph);
    lpsz->cx = pw;
    lpsz->cy = ph;
    g_object_unref(layout);
    return TRUE;
}

BOOL GetTextExtentPoint32W(HDC hdc, LPCWSTR lpString, int c, LPSIZE lpsz) {
    if (!lpString) return FALSE;
    (void)c;
    char buf[1024];
    size_t n = wcstombs(buf, lpString, sizeof(buf) - 1);
    if (n == (size_t)-1) return FALSE;
    buf[n] = '\0';
    return GetTextExtentPoint32A(hdc, buf, (int)n, lpsz);
}

BOOL GetTextMetricsA(HDC hdc, LPTEXTMETRICA lptm) {
    if (!lptm) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    int h = (dc && dc->selectedFont) ? dc->selectedFont->height : 14;
    memset(lptm, 0, sizeof(TEXTMETRICA));

    cairo_t *cr = (dc && dc->cr) ? dc->cr : ensure_scratch_cairo();
    PangoLayout *layout = pango_cairo_create_layout(cr);
    apply_pango_font(layout, dc);
    PangoContext *ctx = pango_layout_get_context(layout);
    const PangoFontDescription *fdesc = pango_layout_get_font_description(layout);
    PangoFontMetrics *fm = (ctx && fdesc) ? pango_context_get_metrics(ctx, fdesc, NULL) : NULL;
    if (fm) {
        int asc = PANGO_PIXELS(pango_font_metrics_get_ascent(fm));
        int dsc = PANGO_PIXELS(pango_font_metrics_get_descent(fm));
        int avg = PANGO_PIXELS(pango_font_metrics_get_approximate_char_width(fm));
        pango_font_metrics_unref(fm);
        lptm->tmAscent = asc > 0 ? asc : (LONG)(h * 0.8);
        lptm->tmDescent = dsc > 0 ? dsc : (h - lptm->tmAscent);
        lptm->tmHeight = lptm->tmAscent + lptm->tmDescent;
        lptm->tmAveCharWidth = avg > 0 ? avg : (LONG)(h * 0.5);
    } else {
        lptm->tmHeight = h;
        lptm->tmAscent = (LONG)(h * 0.8);
        lptm->tmDescent = h - lptm->tmAscent;
        lptm->tmAveCharWidth = (LONG)(h * 0.5);
    }
    g_object_unref(layout);
    return TRUE;
}

/* =========================================================================
 * Geometry & Icon Helpers
 * ========================================================================= */
BOOL SetRect(LPRECT lprc, int xLeft, int yTop, int xRight, int yBottom) {
    if (!lprc) return FALSE;
    lprc->left = xLeft; lprc->top = yTop; lprc->right = xRight; lprc->bottom = yBottom;
    return TRUE;
}

BOOL OffsetRect(LPRECT lprc, int dx, int dy) {
    if (!lprc) return FALSE;
    lprc->left += dx; lprc->right += dx; lprc->top += dy; lprc->bottom += dy;
    return TRUE;
}

BOOL InflateRect(LPRECT lprc, int dx, int dy) {
    if (!lprc) return FALSE;
    lprc->left -= dx; lprc->right += dx; lprc->top -= dy; lprc->bottom += dy;
    return TRUE;
}

BOOL PtInRect(const RECT *lprc, POINT pt) {
    if (!lprc) return FALSE;
    return (pt.x >= lprc->left && pt.x < lprc->right && pt.y >= lprc->top && pt.y < lprc->bottom);
}

BOOL IntersectRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2) {
    if (!lprcDst || !lprcSrc1 || !lprcSrc2) return FALSE;
    LONG l = lprcSrc1->left > lprcSrc2->left ? lprcSrc1->left : lprcSrc2->left;
    LONG t = lprcSrc1->top > lprcSrc2->top ? lprcSrc1->top : lprcSrc2->top;
    LONG r = lprcSrc1->right < lprcSrc2->right ? lprcSrc1->right : lprcSrc2->right;
    LONG b = lprcSrc1->bottom < lprcSrc2->bottom ? lprcSrc1->bottom : lprcSrc2->bottom;
    if (l >= r || t >= b) { SetRectEmpty(lprcDst); return FALSE; }
    lprcDst->left = l; lprcDst->top = t; lprcDst->right = r; lprcDst->bottom = b;
    return TRUE;
}

BOOL UnionRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2) {
    if (!lprcDst || !lprcSrc1 || !lprcSrc2) return FALSE;
    lprcDst->left   = lprcSrc1->left < lprcSrc2->left ? lprcSrc1->left : lprcSrc2->left;
    lprcDst->top    = lprcSrc1->top < lprcSrc2->top ? lprcSrc1->top : lprcSrc2->top;
    lprcDst->right  = lprcSrc1->right > lprcSrc2->right ? lprcSrc1->right : lprcSrc2->right;
    lprcDst->bottom = lprcSrc1->bottom > lprcSrc2->bottom ? lprcSrc1->bottom : lprcSrc2->bottom;
    return !IsRectEmpty(lprcDst);
}

BOOL EqualRect(const RECT *lprc1, const RECT *lprc2) {
    if (!lprc1 || !lprc2) return FALSE;
    return memcmp(lprc1, lprc2, sizeof(RECT)) == 0;
}

BOOL IsRectEmpty(const RECT *lprc) {
    if (!lprc) return TRUE;
    return (lprc->right <= lprc->left || lprc->bottom <= lprc->top);
}

int MapWindowPoints(HWND hWndFrom, HWND hWndTo, LPPOINT lpPoints, UINT cPoints) {
    if (!lpPoints || cPoints == 0) return 0;
    POINT offFrom = {0, 0}, offTo = {0, 0};
    if (hWndFrom) ClientToScreen(hWndFrom, &offFrom);
    if (hWndTo) ClientToScreen(hWndTo, &offTo);
    int dx = offFrom.x - offTo.x;
    int dy = offFrom.y - offTo.y;
    for (UINT i = 0; i < cPoints; ++i) {
        lpPoints[i].x += dx;
        lpPoints[i].y += dy;
    }
    return MAKELONG(dx, dy);
}

typedef struct {
    int w, h;
    uint32_t *bits;
    cairo_surface_t *surf;
} ZP_LinuxIcon;

HICON LoadIconA(HINSTANCE hInstance, LPCSTR lpIconName) {
    (void)hInstance;
    HRSRC hRes = FindResourceA(NULL, lpIconName, RT_RCDATA);
    if (!hRes) return NULL;
    HGLOBAL hg = LoadResource(NULL, hRes);
    const void *ptr = LockResource(hg);
    DWORD sz = SizeofResource(NULL, hRes);
    if (!ptr || sz == 0) return NULL;
    int w = 0, h = 0;
    uint32_t *bits = NULL;
    if (!zp_macos_decode_image_memory(ptr, (size_t)sz, &w, &h, &bits) || !bits) return NULL;
    ZP_LinuxIcon *ico = (ZP_LinuxIcon *)calloc(1, sizeof(ZP_LinuxIcon));
    ico->w = w; ico->h = h; ico->bits = bits;
    ico->surf = cairo_image_surface_create_for_data((unsigned char *)bits, CAIRO_FORMAT_ARGB32, w, h, w * 4);
    return (HICON)ico;
}

BOOL DestroyIcon(HICON hIcon) {
    if (!hIcon) return FALSE;
    ZP_LinuxIcon *ico = (ZP_LinuxIcon *)hIcon;
    if (ico->surf) cairo_surface_destroy(ico->surf);
    if (ico->bits) free(ico->bits);
    free(ico);
    return TRUE;
}

BOOL DrawIconEx(HDC hdc, int xLeft, int yTop, HICON hIcon, int cxWidth, int cyHeight,
                UINT istepIfAniCur, HBRUSH hbrFlickerFreeDraw, UINT diFlags) {
    (void)istepIfAniCur; (void)hbrFlickerFreeDraw; (void)diFlags;
    if (!hdc || !hIcon) return FALSE;
    struct ZP_HDC__ *dc = (struct ZP_HDC__ *)hdc;
    ZP_LinuxIcon *ico = (ZP_LinuxIcon *)hIcon;
    if (!dc->cr || !ico->surf || ico->w <= 0 || ico->h <= 0) return FALSE;
    int dw = cxWidth > 0 ? cxWidth : ico->w;
    int dh = cyHeight > 0 ? cyHeight : ico->h;
    cairo_save(dc->cr);
    cairo_translate(dc->cr, xLeft, yTop);
    cairo_scale(dc->cr, (double)dw / (double)ico->w, (double)dh / (double)ico->h);
    cairo_set_source_surface(dc->cr, ico->surf, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(dc->cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(dc->cr);
    cairo_restore(dc->cr);
    return TRUE;
}

#endif /* __linux__ */
