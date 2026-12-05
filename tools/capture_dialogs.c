#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "../src/ui/zupather_clay.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../wasm/include/stb_image_write.h"

/* GDI Font handles */
static HFONT s_font_title_bold = NULL;
static HFONT s_font_primary_bold = NULL;
static HFONT s_font_primary_regular = NULL;
static HFONT s_font_small_regular = NULL;
static HFONT s_font_mono_regular = NULL;
static HFONT s_font_mono_bold = NULL;

/* Clay GDI backend font bindings */
HFONT g_font_title_bold = NULL;
HFONT g_font_primary_bold = NULL;
HFONT g_font_primary_regular = NULL;
HFONT g_font_mono_regular = NULL;
HFONT g_font_mono_bold = NULL;

static void init_fonts(void) {
    s_font_title_bold = CreateFontA(
        -16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
    );
    s_font_primary_bold = CreateFontA(
        -13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
    );
    s_font_primary_regular = CreateFontA(
        -13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
    );
    s_font_small_regular = CreateFontA(
        -11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI"
    );
    s_font_mono_regular = CreateFontA(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas"
    );
    s_font_mono_bold = CreateFontA(
        -12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas"
    );

    g_font_title_bold = s_font_title_bold;
    g_font_primary_bold = s_font_primary_bold;
    g_font_primary_regular = s_font_primary_regular;
    g_font_mono_regular = s_font_mono_regular;
    g_font_mono_bold = s_font_mono_bold;
}

static HDC create_dib_dc(int width, int height, HBITMAP *out_bm, uint32_t **out_bits) {
    HDC screen_dc = GetDC(NULL);
    HDC mem_dc = CreateCompatibleDC(screen_dc);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; /* Top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP bm = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    SelectObject(mem_dc, bm);
    ReleaseDC(NULL, screen_dc);

    *out_bm = bm;
    *out_bits = (uint32_t*)bits;
    return mem_dc;
}

static void save_png(uint32_t *pixels, int w, int h, const char *filename) {
    char path2[MAX_PATH];
    snprintf(path2, sizeof(path2), "docs\\mockups\\%s", filename);

    uint8_t *rgba = (uint8_t*)malloc(w * h * 4);
    for (int i = 0; i < w * h; ++i) {
        uint32_t p = pixels[i];
        rgba[i * 4 + 0] = (uint8_t)((p >> 16) & 0xFF); /* R */
        rgba[i * 4 + 1] = (uint8_t)((p >> 8) & 0xFF);  /* G */
        rgba[i * 4 + 2] = (uint8_t)(p & 0xFF);         /* B */
        rgba[i * 4 + 3] = 255;                         /* A */
    }

    stbi_write_png(path2, w, h, 4, rgba, w * 4);

    /* Also write _v048 version to bust any browser webview image caching */
    char v_name[MAX_PATH];
    char path2_v[MAX_PATH];
    const char *dot = strrchr(filename, '.');
    if (dot) {
        int base_len = (int)(dot - filename);
        snprintf(v_name, sizeof(v_name), "%.*s_v048%s", base_len, filename, dot);
    } else {
        snprintf(v_name, sizeof(v_name), "%s_v048", filename);
    }
    snprintf(path2_v, sizeof(path2_v), "docs\\mockups\\%s", v_name);
    stbi_write_png(path2_v, w, h, 4, rgba, w * 4);

    free(rgba);
    printf("  [CAPTURED] %s (%dx%d)\n", filename, w, h); fflush(stdout);
}

/* Helper to render a styled title bar on offscreen window */
static void draw_title_bar(HDC hdc, int w, const char *title) {
    RECT rc_bar = { 0, 0, w, 28 };
    HBRUSH br = CreateSolidBrush(RGB(22, 26, 32));
    FillRect(hdc, &rc_bar, br);
    DeleteObject(br);

    HPEN pen = CreatePen(PS_SOLID, 1, RGB(45, 54, 68));
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    MoveToEx(hdc, 0, 27, NULL);
    LineTo(hdc, w, 27);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(200, 210, 225));
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);
    RECT rc_txt = { 12, 0, w - 40, 27 };
    DrawTextA(hdc, title ? title : "ZuPather", -1, &rc_txt, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

    /* Close button X */
    SetTextColor(hdc, RGB(160, 175, 195));
    RECT rc_x = { w - 30, 0, w - 6, 27 };
    DrawTextA(hdc, "X", 1, &rc_x, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

    SelectObject(hdc, old_f);
}

/* Helper to render outer 1px window border */
static void draw_window_border(HDC hdc, int w, int h) {
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(60, 72, 90));
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, w, h);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);
}

/* Helper to render button */
static void draw_button(HDC hdc, RECT rc, const char *label, bool is_primary, bool is_danger) {
    COLORREF bg_col;
    COLORREF border_col;
    COLORREF text_col = RGB(255, 255, 255);

    if (is_danger) {
        bg_col = RGB(210, 48, 40);
        border_col = bg_col;
    } else if (is_primary) {
        bg_col = RGB(37, 99, 235);
        border_col = bg_col;
    } else {
        bg_col = RGB(45, 52, 64);
        border_col = RGB(70, 80, 100);
        text_col = RGB(210, 220, 235);
    }

    HBRUSH br = CreateSolidBrush(bg_col);
    FillRect(hdc, &rc, br);
    DeleteObject(br);

    HPEN pen = CreatePen(PS_SOLID, 1, border_col);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text_col);
    HFONT old_f = (HFONT)SelectObject(hdc, is_primary ? s_font_primary_bold : s_font_primary_regular);
    DrawTextA(hdc, label, -1, &rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    SelectObject(hdc, old_f);
}

/* Helper to render dual checkboxes */
static void draw_checkboxes(HDC hdc, int x, int y, int right, bool chk_sess, bool chk_perm) {
    int box_sz = 14;
    int line_h = 20;
    int gap_inner = 4;

    /* If permanent is checked, session checkbox is locked active at 50% opacity */
    bool session_locked = chk_perm;
    bool effective_chk_sess = session_locked ? true : chk_sess;

    COLORREF box_bg1 = session_locked ? RGB(22, 27, 36) : RGB(24, 32, 47);
    COLORREF box_bd1 = session_locked ? RGB(58, 68, 84) : RGB(100, 120, 150);
    COLORREF chk_pen_col1 = session_locked ? RGB(50, 95, 145) : RGB(80, 170, 250);
    COLORREF txt_col1 = session_locked ? RGB(115, 125, 140) : RGB(220, 228, 242);

    /* Checkbox 1: Session */
    int y1 = y;
    int box_y1 = y1 + (line_h - box_sz) / 2;
    RECT rc_box1 = { x, box_y1, x + box_sz, box_y1 + box_sz };

    HBRUSH br1 = CreateSolidBrush(box_bg1);
    HPEN pen1 = CreatePen(PS_SOLID, 1, box_bd1);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br1);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen1);
    Rectangle(hdc, rc_box1.left, rc_box1.top, rc_box1.right, rc_box1.bottom);

    if (effective_chk_sess) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, chk_pen_col1);
        SelectObject(hdc, chk_pen);
        MoveToEx(hdc, x + 3, box_y1 + 7, NULL);
        LineTo(hdc, x + 6, box_y1 + 11);
        LineTo(hdc, x + 11, box_y1 + 4);
        DeleteObject(chk_pen);
    }
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br1);
    DeleteObject(pen1);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, txt_col1);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_regular);
    RECT rc_txt1 = { x + box_sz + 8, y1, right, y1 + line_h };
    DrawTextA(hdc, "Don't show this warning again this session", -1, &rc_txt1, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);

    /* Checkbox 2: Permanent */
    int y2 = y1 + line_h + gap_inner;
    int box_y2 = y2 + (line_h - box_sz) / 2;
    RECT rc_box2 = { x, box_y2, x + box_sz, box_y2 + box_sz };

    COLORREF box_bg2 = RGB(24, 32, 47);
    COLORREF box_bd2 = RGB(100, 120, 150);
    COLORREF txt_col2 = RGB(220, 228, 242);

    HBRUSH br2 = CreateSolidBrush(box_bg2);
    HPEN pen2 = CreatePen(PS_SOLID, 1, box_bd2);
    old_br = (HBRUSH)SelectObject(hdc, br2);
    old_pen = (HPEN)SelectObject(hdc, pen2);
    Rectangle(hdc, rc_box2.left, rc_box2.top, rc_box2.right, rc_box2.bottom);

    if (chk_perm) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, RGB(80, 170, 250));
        SelectObject(hdc, chk_pen);
        MoveToEx(hdc, x + 3, box_y2 + 7, NULL);
        LineTo(hdc, x + 6, box_y2 + 11);
        LineTo(hdc, x + 11, box_y2 + 4);
        DeleteObject(chk_pen);
    }
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br2);
    DeleteObject(pen2);

    SetTextColor(hdc, txt_col2);
    RECT rc_txt2 = { x + box_sz + 8, y2, right, y2 + line_h };
    DrawTextA(hdc, "Don't show this warning again permanently", -1, &rc_txt2, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(hdc, old_f);
}

/* ========================================================================= */
/* Render Modal Warning Dialog with Dual Checkboxes                         */
/* ========================================================================= */
static void render_modal_warning(
    const char *filename,
    const char *title,
    const char *header,
    const char *body,
    int width,
    int icon_type, /* 1=warn, 2=info, 3=error, 4=success */
    bool has_cancel,
    const char *primary_btn,
    const char *cancel_btn,
    bool is_danger,
    bool has_checkboxes,
    bool chk_sess_val,
    bool chk_perm_val
) {
    if (width <= 0) width = 580;
    int btn_w = is_danger ? 104 : 92;
    int btn_h = 28;

    HDC temp_dc = GetDC(NULL);
    HFONT old_f = (HFONT)SelectObject(temp_dc, s_font_title_bold);
    int text_x = 22 + 36 + 16;
    int text_r = width - 20;
    int text_w = text_r - text_x;

    RECT rc_hdr_calc = { 0, 0, text_w, 0 };
    DrawTextA(temp_dc, header, -1, &rc_hdr_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int hdr_h = rc_hdr_calc.bottom - rc_hdr_calc.top;
    if (hdr_h < 24) hdr_h = 24;

    SelectObject(temp_dc, s_font_primary_regular);
    RECT rc_body_calc = { 0, 0, text_w, 0 };
    DrawTextA(temp_dc, body, -1, &rc_body_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int body_h = rc_body_calc.bottom - rc_body_calc.top;

    SelectObject(temp_dc, old_f);
    ReleaseDC(NULL, temp_dc);

    int tb_h = 28;
    int icon_y = tb_h + 20;
    int content_bottom = icon_y + hdr_h + 8 + body_h;
    if (content_bottom < icon_y + 36) content_bottom = icon_y + 36;

    int btn_y = has_checkboxes ? (content_bottom + 14 + 20 + 4 + 20 + 20) : (content_bottom + 20);
    int total_h = btn_y + btn_h + 20;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(width, total_h, &bm, &bits);

    /* Background */
    RECT rc_full = { 0, 0, width, total_h };
    HBRUSH bg_br = CreateSolidBrush(RGB(30, 34, 42));
    FillRect(hdc, &rc_full, bg_br);
    DeleteObject(bg_br);

    /* Title Bar */
    draw_title_bar(hdc, width, title);

    /* Circular Badge */
    int icon_x = 22;
    int icon_d = 36;
    COLORREF badge_col = RGB(229, 140, 30);
    const char *badge_sym = "!";
    if (icon_type == 2) { badge_col = RGB(59, 130, 246); badge_sym = "i"; }
    else if (icon_type == 3) { badge_col = RGB(239, 68, 68); badge_sym = "X"; }
    else if (icon_type == 4) { badge_col = RGB(34, 197, 94); badge_sym = "OK"; }

    HBRUSH badge_br = CreateSolidBrush(badge_col);
    HPEN null_pen = (HPEN)GetStockObject(NULL_PEN);
    HPEN old_pen = (HPEN)SelectObject(hdc, null_pen);
    HBRUSH old_brush = (HBRUSH)SelectObject(hdc, badge_br);
    Ellipse(hdc, icon_x, icon_y, icon_x + icon_d, icon_y + icon_d);
    SelectObject(hdc, old_brush);
    SelectObject(hdc, old_pen);
    DeleteObject(badge_br);

    /* Badge Symbol */
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    SelectObject(hdc, (icon_type == 4) ? s_font_primary_bold : s_font_title_bold);
    RECT rc_badge_txt = { icon_x, icon_y, icon_x + icon_d, icon_y + icon_d - 2 };
    DrawTextA(hdc, badge_sym, -1, &rc_badge_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

    /* Header Title */
    SetTextColor(hdc, RGB(240, 243, 246));
    SelectObject(hdc, s_font_title_bold);
    RECT rc_hdr = { text_x, icon_y + 2, text_r, icon_y + 2 + hdr_h };
    DrawTextA(hdc, header, -1, &rc_hdr, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

    /* Multi-line Body text */
    SetTextColor(hdc, RGB(170, 180, 195));
    SelectObject(hdc, s_font_primary_regular);
    int body_y = icon_y + hdr_h + 8;
    RECT rc_body = { text_x, body_y, text_r, body_y + body_h };
    DrawTextA(hdc, body, -1, &rc_body, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

    /* Dual Checkboxes */
    if (has_checkboxes) {
        int chk_y = body_y + body_h + 14;
        draw_checkboxes(hdc, text_x, chk_y, text_r, chk_sess_val, chk_perm_val);
    }

    /* Action Buttons */
    if (has_cancel) {
        int cancel_x = width - 20 - btn_w;
        int primary_x = cancel_x - 10 - btn_w;
        RECT rc_p = { primary_x, btn_y, primary_x + btn_w, btn_y + btn_h };
        RECT rc_c = { cancel_x, btn_y, cancel_x + btn_w, btn_y + btn_h };
        draw_button(hdc, rc_p, primary_btn ? primary_btn : "OK", true, is_danger);
        draw_button(hdc, rc_c, cancel_btn ? cancel_btn : "Cancel", false, false);
    } else {
        int primary_x = width - 20 - btn_w;
        RECT rc_p = { primary_x, btn_y, primary_x + btn_w, btn_y + btn_h };
        draw_button(hdc, rc_p, primary_btn ? primary_btn : "OK", true, false);
    }

    /* Window Outer Border */
    draw_window_border(hdc, width, total_h);

    save_png(bits, width, total_h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}

/* ========================================================================= */
/* Render Auto-Update Status Modal (Progress / Indeterminate)                */
/* ========================================================================= */
static void render_update_status(
    const char *filename,
    const char *title,
    const char *status_msg,
    int progress, /* -1 = indeterminate, 0..100 = percent */
    int width,
    int height
) {
    if (width <= 0) width = 420;
    if (height <= 0) height = (progress >= 0) ? 98 : 76;

    /* Compute declarative layout with Clay */
    ZupatherClayUpdateStatusLayout clay_layout;
    zupather_clay_layout_update_status(width, progress >= 0, &clay_layout);

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(width, height, &bm, &bits);

    RECT rc = { 0, 0, width, height };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    /* 1px border */
    draw_window_border(hdc, width, height);

    /* Accent blue circle */
    int icon_cx = 32;
    int icon_cy = (progress >= 0) ? 34 : 38;
    int icon_r = 16;
    HBRUSH icon_br = CreateSolidBrush(RGB(37, 99, 235));
    HPEN icon_pen = CreatePen(PS_SOLID, 1, RGB(37, 99, 235));
    SelectObject(hdc, icon_br);
    SelectObject(hdc, icon_pen);
    Ellipse(hdc, icon_cx - icon_r, icon_cy - icon_r, icon_cx + icon_r, icon_cy + icon_r);
    DeleteObject(icon_br);
    DeleteObject(icon_pen);

    /* 'i' */
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_title_bold);
    RECT rc_i = { icon_cx - icon_r, icon_cy - icon_r, icon_cx + icon_r, icon_cy + icon_r };
    DrawTextA(hdc, "i", 1, &rc_i, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Title */
    SetTextColor(hdc, RGB(240, 243, 246));
    RECT rc_t = { 58, (progress >= 0) ? 12 : 16, width - 18, (progress >= 0) ? 32 : 36 };
    DrawTextA(hdc, title, -1, &rc_t, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

    /* Status Message */
    SetTextColor(hdc, RGB(170, 180, 195));
    SelectObject(hdc, s_font_primary_regular);
    RECT rc_m = { 58, (progress >= 0) ? 34 : 38, width - 18, (progress >= 0) ? 56 : 62 };
    DrawTextA(hdc, status_msg, -1, &rc_m, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

    /* Progress bar */
    if (progress >= 0) {
        RECT rc_pbar = { 58, 60, width - 20, 78 };
        HBRUSH pbg_br = CreateSolidBrush(RGB(15, 20, 28));
        FillRect(hdc, &rc_pbar, pbg_br);
        DeleteObject(pbg_br);

        HPEN pbd_pen = CreatePen(PS_SOLID, 1, RGB(55, 65, 80));
        HPEN old_p = (HPEN)SelectObject(hdc, pbd_pen);
        SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc_pbar.left, rc_pbar.top, rc_pbar.right, rc_pbar.bottom);
        SelectObject(hdc, old_p);
        DeleteObject(pbd_pen);

        int fill_w = (rc_pbar.right - rc_pbar.left - 4) * progress / 100;
        if (fill_w > 0) {
            RECT rc_fill = { rc_pbar.left + 2, rc_pbar.top + 2, rc_pbar.left + 2 + fill_w, rc_pbar.bottom - 2 };
            HBRUSH fill_br = CreateSolidBrush(RGB(37, 99, 235));
            FillRect(hdc, &rc_fill, fill_br);
            DeleteObject(fill_br);

            /* Bevel highlight */
            HPEN h_pen = CreatePen(PS_SOLID, 1, RGB(96, 165, 250));
            old_p = (HPEN)SelectObject(hdc, h_pen);
            MoveToEx(hdc, rc_fill.left, rc_fill.top, NULL);
            LineTo(hdc, rc_fill.right, rc_fill.top);
            SelectObject(hdc, old_p);
            DeleteObject(h_pen);
        }

        /* Percentage text - regular small non-bold */
        char pct_str[32];
        snprintf(pct_str, sizeof(pct_str), "%d%%", progress);
        SetTextColor(hdc, RGB(255, 255, 255));
        SelectObject(hdc, s_font_small_regular ? s_font_small_regular : s_font_primary_regular);
        DrawTextA(hdc, pct_str, -1, &rc_pbar, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
    }

    SelectObject(hdc, old_f);
    save_png(bits, width, height, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}

/* ========================================================================= */
/* Settings Section Sub-Helpers                                              */
/* ========================================================================= */
static void draw_settings_card_box(HDC hdc, int x, int y, int w, int h, const char *title) {
    HBRUSH br = CreateSolidBrush(RGB(28, 32, 40));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(55, 62, 75));
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, x, y, x + w, y + h, 6, 6);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    if (title && title[0]) {
        RECT rc_t = { x + 12, y + 8, x + w - 12, y + 26 };
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(96, 165, 250));
        HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);
        DrawTextA(hdc, title, -1, &rc_t, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
        SelectObject(hdc, old_f);


    }
}

static void draw_settings_custom_chk_rect(HDC hdc, RECT rc, const char *label, bool checked, bool locked_dimmed) {
    int box_sz = 14;
    int box_y = rc.top + ((rc.bottom - rc.top) - box_sz) / 2;
    RECT rc_box = { rc.left, box_y, rc.left + box_sz, box_y + box_sz };

    COLORREF box_bg = locked_dimmed ? RGB(20, 24, 32) : RGB(24, 32, 47);
    COLORREF box_bd = locked_dimmed ? RGB(60, 70, 85) : RGB(100, 120, 150);
    COLORREF txt_col = locked_dimmed ? RGB(120, 130, 145) : RGB(220, 228, 242);
    COLORREF chk_col = locked_dimmed ? RGB(45, 95, 140) : RGB(80, 170, 250);

    HBRUSH br = CreateSolidBrush(box_bg);
    HPEN pen = CreatePen(PS_SOLID, 1, box_bd);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    Rectangle(hdc, rc_box.left, rc_box.top, rc_box.right, rc_box.bottom);

    if (checked) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, chk_col);
        SelectObject(hdc, chk_pen);
        MoveToEx(hdc, rc_box.left + 3, box_y + 7, NULL);
        LineTo(hdc, rc_box.left + 6, box_y + 11);
        LineTo(hdc, rc_box.left + 11, box_y + 4);
        DeleteObject(chk_pen);
    }
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, txt_col);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_regular);
    RECT rc_txt = { rc.left + box_sz + 8, rc.top, rc.right, rc.bottom };
    DrawTextA(hdc, label, -1, &rc_txt, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(hdc, old_f);
}

static void draw_settings_combobox(HDC hdc, RECT rc, const char *text) {
    HBRUSH br = CreateSolidBrush(RGB(32, 36, 44));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(70, 78, 92));
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);

    /* Vertical arrow divider */
    HPEN div_pen = CreatePen(PS_SOLID, 1, RGB(55, 62, 75));
    SelectObject(hdc, div_pen);
    MoveToEx(hdc, rc.right - 22, rc.top + 3, NULL);
    LineTo(hdc, rc.right - 22, rc.bottom - 3);
    DeleteObject(div_pen);

    /* Real vector down triangle */
    POINT pts[3] = {
        { rc.right - 15, rc.top + (rc.bottom - rc.top) / 2 - 2 },
        { rc.right - 7,  rc.top + (rc.bottom - rc.top) / 2 - 2 },
        { rc.right - 11, rc.top + (rc.bottom - rc.top) / 2 + 3 }
    };
    HBRUSH tri_br = CreateSolidBrush(RGB(160, 175, 195));
    SelectObject(hdc, tri_br);
    SelectObject(hdc, GetStockObject(NULL_PEN));
    Polygon(hdc, pts, 3);
    DeleteObject(tri_br);

    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(220, 228, 242));
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_regular);
    RECT rc_txt = { rc.left + 8, rc.top, rc.right - 24, rc.bottom };
    DrawTextA(hdc, text, -1, &rc_txt, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(hdc, old_f);
}

static void draw_settings_sunken_edit(HDC hdc, RECT rc, const char *text) {
    HBRUSH br = CreateSolidBrush(RGB(32, 36, 44));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(70, 78, 92));
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 4, 4);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(240, 243, 246));
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);
    DrawTextA(hdc, text, -1, &rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    SelectObject(hdc, old_f);
}

/* ========================================================================= */
/* Render Settings / Preferences Section (Ctrl+,)                            */
/* ========================================================================= */
static void render_settings_section(const char *filename) {
    int w = 528;
    int top_offset = 28; /* Top offset under the 28px offscreen title bar */

    /* Declarative layout computed 100% via Clay Flexbox Engine */
    ZupatherClaySettingsLayout clay;
    zupather_clay_layout_settings(w, top_offset, &clay);

    int h = clay.dialog_height;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    draw_title_bar(hdc, w, "Preferences - ZuPather");

    SetBkMode(hdc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);

    /* Header Banner (Clay Layout) */
    SetTextColor(hdc, RGB(240, 243, 246));
    DrawTextA(hdc, "Settings & Preferences", -1, &clay.rc_header_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SetTextColor(hdc, RGB(160, 172, 190));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "Configure viewport optimizations, action history, and workspace.", -1, &clay.rc_header_sub, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    /* Card 1: PERFORMANCE & GPU ACCELERATION (Clay Layout) */
    draw_settings_card_box(hdc, clay.rc_card_perf.left, clay.rc_card_perf.top,
                           clay.rc_card_perf.right - clay.rc_card_perf.left,
                           clay.rc_card_perf.bottom - clay.rc_card_perf.top,
                           "PERFORMANCE & GPU ACCELERATION");
    draw_settings_custom_chk_rect(hdc, clay.rc_chk_direct_blit, "Direct Blit (Bypass CPU AlphaBlend on opaque HUDs)", true, false);
    SelectObject(hdc, s_font_primary_regular);
    SetTextColor(hdc, RGB(130, 140, 155));
    DrawTextA(hdc, "Hardware block transfer (BitBlt). Eliminates CPU blend loops on opaque HUDs.", -1, &clay.rc_desc_direct_blit, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

    draw_settings_custom_chk_rect(hdc, clay.rc_chk_hud_cache, "Offscreen HUD Surface Caching (60+ FPS Viewport)", true, false);
    DrawTextA(hdc, "Caches rendered HUD surfaces for zero-lag 60+ FPS zoom & scroll.", -1, &clay.rc_desc_hud_cache, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

    draw_settings_custom_chk_rect(hdc, clay.rc_chk_smooth_scroll, "Smooth Mouse Wheel & Precision Event Coalescing", true, false);
    DrawTextA(hdc, "Smoothly handles high-frequency wheel ticks on gaming and precision mice.", -1, &clay.rc_desc_smooth_scroll, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

    /* Card 2: ACTION HISTORY (Clay Layout) */
    draw_settings_card_box(hdc, clay.rc_card_history.left, clay.rc_card_history.top,
                           clay.rc_card_history.right - clay.rc_card_history.left,
                           clay.rc_card_history.bottom - clay.rc_card_history.top,
                           "ACTION HISTORY");
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Snapshot History Limit:", -1, &clay.rc_lbl_undo_limit, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    draw_settings_sunken_edit(hdc, clay.rc_edit_undo_limit, "64");
    SetTextColor(hdc, RGB(160, 172, 190));
    DrawTextA(hdc, "actions", -1, &clay.rc_unit_undo_limit, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    SetTextColor(hdc, RGB(130, 140, 155));
    DrawTextA(hdc, "Maximum undo/redo states retained in memory (zero disk cache).", -1, &clay.rc_desc_undo_limit, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

    /* Card 3: WORKSPACE & ENVIRONMENT (Clay Layout) */
    draw_settings_card_box(hdc, clay.rc_card_workspace.left, clay.rc_card_workspace.top,
                           clay.rc_card_workspace.right - clay.rc_card_workspace.left,
                           clay.rc_card_workspace.bottom - clay.rc_card_workspace.top,
                           "WORKSPACE & ENVIRONMENT");
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Theme:", -1, &clay.rc_lbl_theme, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    draw_settings_combobox(hdc, clay.rc_combo_theme, "Dark");
    DrawTextA(hdc, "Auto-Update:", -1, &clay.rc_lbl_auto_update, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    draw_settings_combobox(hdc, clay.rc_combo_auto_update, "Always Ask (Default)");
    draw_settings_custom_chk_rect(hdc, clay.rc_chk_show_grid, "Show Canvas Coordinate Grid by Default", true, false);
    draw_settings_custom_chk_rect(hdc, clay.rc_chk_use_zuma_assets, "Use Assets from Linked Zuma Folder", true, false);
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Zuma Folder:", -1, &clay.rc_lbl_zuma_dir, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    SetTextColor(hdc, RGB(74, 222, 128));
    SelectObject(hdc, s_font_mono_regular);
    DrawTextA(hdc, "C:\\Games\\Zuma Deluxe", -1, &clay.rc_txt_zuma_dir, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_PATH_ELLIPSIS);
    draw_button(hdc, clay.rc_btn_change_zuma, "Change...", false, false);

    /* Card 4: NOTIFICATIONS & SAFEGUARDS (Clay Layout: 100% Symmetrical 10px:10px:10px) */
    draw_settings_card_box(hdc, clay.rc_card_safeguards.left, clay.rc_card_safeguards.top,
                           clay.rc_card_safeguards.right - clay.rc_card_safeguards.left,
                           clay.rc_card_safeguards.bottom - clay.rc_card_safeguards.top,
                           "NOTIFICATIONS & SAFEGUARDS");
    SetTextColor(hdc, RGB(240, 243, 246));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "Safeguard Rule:", -1, &clay.rc_safeguard_label, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
    draw_settings_combobox(hdc, clay.rc_safeguard_combo, "4. Multi-Track Curve Warning (4+ Paths)  [Muted: Permanent]");
    draw_settings_custom_chk_rect(hdc, clay.rc_safeguard_chk_session, "Mute this session", true, true);
    draw_settings_custom_chk_rect(hdc, clay.rc_safeguard_chk_perm, "Mute permanently", true, false);
    draw_button(hdc, clay.rc_safeguard_btn_reset_all, "Reset All (3)", false, false);

    /* Bottom Action Buttons (Clay Layout) */
    draw_button(hdc, clay.rc_btn_reset_defaults, "Reset Defaults", false, false);
    draw_button(hdc, clay.rc_btn_cancel, "Cancel", false, false);
    draw_button(hdc, clay.rc_btn_save, "Save & Apply", true, false);

    draw_window_border(hdc, w, h);

    SelectObject(hdc, old_f);
    save_png(bits, w, h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}


/* ========================================================================= */
/* Map Manager Modal Offscreen Renderer (100% Clay Flexbox)                 */
/* ========================================================================= */
static void render_map_manager_dialog(const char *filename) {
    int w = 760;
    int h = 550;
    int top_offset = 28;

    ZupatherClayMapManagerLayout clay;
    zupather_clay_layout_map_manager(w, h, top_offset, &clay);

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);
    draw_title_bar(hdc, w, "Map Manager");

    SetBkMode(hdc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);

    /* 1. Header Title & Subtitle */
    SetTextColor(hdc, RGB(240, 243, 246));
    DrawTextA(hdc, "Map Manager", -1, &clay.rc_header_title, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    SetTextColor(hdc, RGB(160, 172, 190));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "Bridge Zuma Deluxe maps with ZuPather canvas projects (Import & Export)", -1, &clay.rc_header_sub, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    /* 2. Top Card: Zuma Folder Configuration */
    HBRUSH card_br = CreateSolidBrush(RGB(30, 34, 42));
    FillRect(hdc, &clay.rc_card_folder, card_br);
    DeleteObject(card_br);

    HPEN card_pen = CreatePen(PS_SOLID, 1, RGB(55, 62, 75));
    HPEN old_pen = (HPEN)SelectObject(hdc, card_pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, clay.rc_card_folder.left, clay.rc_card_folder.top, clay.rc_card_folder.right, clay.rc_card_folder.bottom);

    SelectObject(hdc, s_font_primary_bold);
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Zuma Deluxe Folder:", -1, &clay.rc_folder_label, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    SetTextColor(hdc, RGB(80, 215, 130));
    DrawTextA(hdc, "Linked: C:\\Games\\Zuma Deluxe", -1, &clay.rc_folder_status, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX);

    SetTextColor(hdc, RGB(140, 150, 165));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "Verified levels.xml (22 map definitions active)", -1, &clay.rc_folder_hint, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    draw_button(hdc, clay.rc_btn_set_folder, "Set Zuma Folder...", false, false);

    /* 3. Left Column: Zuma Maps */
    SelectObject(hdc, s_font_primary_bold);
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Zuma Deluxe Maps (22)", -1, &clay.rc_hdr_zuma, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    HBRUSH list_br = CreateSolidBrush(RGB(20, 24, 32));
    FillRect(hdc, &clay.rc_list_zuma, list_br);
    DeleteObject(list_br);
    Rectangle(hdc, clay.rc_list_zuma.left - 1, clay.rc_list_zuma.top - 1, clay.rc_list_zuma.right + 1, clay.rc_list_zuma.bottom + 1);

    static const char *s_zuma_items[8] = {
        "spiral (Spiral of Doom)", "riverbed (Riverbed Inlet)", "volcano (Mount Zuma)",
        "temple (Temple of Zukulkan)", "claw (Dark Claw Pass)", "serpent (Serpent Caverns)",
        "pyramid (Pyramid Steps)", "dune (Shifting Dunes)"
    };
    SelectObject(hdc, s_font_primary_regular);
    for (int i = 0; i < 8; ++i) {
        RECT rc_item = { clay.rc_list_zuma.left + 8, clay.rc_list_zuma.top + 4 + i * 26, clay.rc_list_zuma.right - 8, clay.rc_list_zuma.top + 4 + (i + 1) * 26 };
        if (i == 0) {
            HBRUSH sel_br = CreateSolidBrush(RGB(35, 75, 140));
            FillRect(hdc, &rc_item, sel_br);
            DeleteObject(sel_br);
            SetTextColor(hdc, RGB(255, 255, 255));
        } else {
            SetTextColor(hdc, RGB(190, 200, 215));
        }
        DrawTextA(hdc, s_zuma_items[i], -1, &rc_item, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    }
    draw_button(hdc, clay.rc_btn_import, "Import to Canvas", false, false);

    /* 4. Right Column: Canvas Projects */
    SelectObject(hdc, s_font_primary_bold);
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Canvas Projects (6 in ./canvas/)", -1, &clay.rc_hdr_canvas, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

    FillRect(hdc, &clay.rc_list_canvas, list_br = CreateSolidBrush(RGB(20, 24, 32)));
    DeleteObject(list_br);
    Rectangle(hdc, clay.rc_list_canvas.left - 1, clay.rc_list_canvas.top - 1, clay.rc_list_canvas.right + 1, clay.rc_list_canvas.bottom + 1);

    static const char *s_canvas_items[6] = {
        "level1_remake.zupath", "volcano_expert.zupath", "serpent_dual_track.zupath",
        "custom_waterfall.zupath", "retro_space_maze.zupath", "temple_challenge.zupath"
    };
    SelectObject(hdc, s_font_primary_regular);
    for (int i = 0; i < 6; ++i) {
        RECT rc_item = { clay.rc_list_canvas.left + 8, clay.rc_list_canvas.top + 4 + i * 26, clay.rc_list_canvas.right - 8, clay.rc_list_canvas.top + 4 + (i + 1) * 26 };
        SetTextColor(hdc, RGB(190, 200, 215));
        DrawTextA(hdc, s_canvas_items[i], -1, &rc_item, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    }
    draw_button(hdc, clay.rc_btn_export, "Export to Maps", false, false);

    /* 5. Footer Row */
    RECT rc_sep = { clay.rc_header_title.left, clay.rc_btn_close.top - 10, w - clay.rc_header_title.left, clay.rc_btn_close.top - 9 };
    HBRUSH sep_br = CreateSolidBrush(RGB(55, 62, 75));
    FillRect(hdc, &rc_sep, sep_br);
    DeleteObject(sep_br);

    RECT rc_tip = { clay.rc_header_title.left, clay.rc_btn_close.top, clay.rc_btn_close.left - 12, clay.rc_btn_close.bottom };
    SetTextColor(hdc, RGB(130, 140, 155));
    DrawTextA(hdc, "Select a Zuma map on the left to import, or select a canvas project on the right to export.", -1, &rc_tip, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

    draw_button(hdc, clay.rc_btn_close, "Close", false, false);

    SelectObject(hdc, old_pen);
    DeleteObject(card_pen);

    draw_window_border(hdc, w, h);
    SelectObject(hdc, old_f);
    save_png(bits, w, h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}

/* ========================================================================= */
/* About ZuPather Modal Offscreen Renderer (100% Clay Flexbox)               */
/* ========================================================================= */
static void render_about_dialog(const char *filename) {
    int w = 580;
    int top_offset = 28;

    ZupatherClayAboutLayout clay;
    zupather_clay_layout_about(w, top_offset, &clay);

    int h = clay.dialog_height;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);
    draw_title_bar(hdc, w, "About ZuPather");

    SetBkMode(hdc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);

    /* 1. Header Icon Mockup */
    HBRUSH icon_br = CreateSolidBrush(RGB(35, 75, 140));
    FillRect(hdc, &clay.rc_icon, icon_br);
    DeleteObject(icon_br);
    HPEN icon_pen = CreatePen(PS_SOLID, 1, RGB(96, 165, 250));
    HPEN old_pen = (HPEN)SelectObject(hdc, icon_pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, clay.rc_icon.left, clay.rc_icon.top, clay.rc_icon.right, clay.rc_icon.bottom);
    DeleteObject(icon_pen);

    /* 2. Header Text Identity */
    SetTextColor(hdc, RGB(96, 165, 250));
    SelectObject(hdc, s_font_title_bold);
    DrawTextA(hdc, "ZuPather", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SetTextColor(hdc, RGB(240, 243, 246));
    SelectObject(hdc, s_font_primary_bold);
    DrawTextA(hdc, "Zuma Deluxe Path & Level Progression Editor", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SetTextColor(hdc, RGB(80, 215, 130));
    SelectObject(hdc, s_font_mono_bold);
    DrawTextA(hdc, "Version v0.5 (32-bit x86)", -1, &clay.rc_version, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    /* 3. Summary Description */
    SetTextColor(hdc, RGB(160, 172, 190));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc,
        "A modding utility for authoring custom Bezier ball tracks (.dat), curve "
        "spans, stage overlays, and levels.xml progressions for Zuma Deluxe.",
        -1, &clay.rc_desc, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

    /* 4. Software Information Card */
    draw_settings_card_box(hdc, clay.rc_card_info.left, clay.rc_card_info.top,
                           clay.rc_card_info.right - clay.rc_card_info.left,
                           clay.rc_card_info.bottom - clay.rc_card_info.top,
                           "SOFTWARE INFORMATION");

    static const struct {
        const char *label;
        const char *val;
    } s_info[7] = {
        { "Author / Creator:",  "Rizky Bayuu (@rizkybayuu)" },
        { "Target Game:",       "PopCap Zuma Deluxe (1.0 / 1.1.0.0)" },
        { "Curve & Vector:",    "Zuma .dat, SVG, AI, EPS, PSD, PDF, Affinity (.af)" },
        { "Image Formats:",     "PNG, JPG, WebP, GIF, BMP, TIFF, ICO, PopCap .img" },
        { "Video & Config:",    "MP4, MKV, WebM, AVI, MOV, WMV, levels.xml" },
        { "Software License:",  "MIT License (Free & Open Source Software)" },
        { "Copyright:",         "Copyright (c) 2026 Rizky Bayuu. All rights reserved." }
    };

    for (int i = 0; i < 7; ++i) {
        SetTextColor(hdc, RGB(140, 150, 165));
        SelectObject(hdc, s_font_primary_bold);
        DrawTextA(hdc, s_info[i].label, -1, &clay.rc_info_row_lbl[i], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

        SetTextColor(hdc, RGB(220, 228, 242));
        SelectObject(hdc, s_font_primary_regular);
        DrawTextA(hdc, s_info[i].val, -1, &clay.rc_info_row_val[i], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
    }

    /* 5. Bottom Action Buttons */
    draw_button(hdc, clay.rc_btn_check_updates, "Check for Updates", false, false);
    draw_button(hdc, clay.rc_btn_buy_coffee, "Buy Me a Coffee", false, false);
    draw_button(hdc, clay.rc_btn_github, "GitHub", false, false);
    draw_button(hdc, clay.rc_btn_gitlab, "GitLab", false, false);
    draw_button(hdc, clay.rc_btn_close, "Close", false, false);

    SelectObject(hdc, old_pen);
    draw_window_border(hdc, w, h);
    SelectObject(hdc, old_f);
    save_png(bits, w, h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}

/* ========================================================================= */
/* HUD Floating Tools & Guide Panels Offscreen Renderer                      */
/* ========================================================================= */
static void render_hud_tools_panels(const char *filename) {
    int w = 580;
    int h = 320;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);
    draw_title_bar(hdc, w, "HUD Floating Tools & Guide Panels (Vector Chevrons)");

    SetBkMode(hdc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);

    /* Panel 1: Curve Tools Expanded (with Up Vector Triangle) */
    RECT rc_p1 = { 20, 44, 280, 290 };
    draw_settings_card_box(hdc, rc_p1.left, rc_p1.top, rc_p1.right - rc_p1.left, rc_p1.bottom - rc_p1.top, "CURVE TOOLS (EXPANDED)");

    RECT rc_up = { rc_p1.right - 24, rc_p1.top + 8, rc_p1.right - 8, rc_p1.top + 24 };
    draw_ui_chevron_triangle(hdc, rc_up, CHEVRON_UP, RGB(160, 175, 195));

    SelectObject(hdc, s_font_primary_regular);
    SetTextColor(hdc, RGB(220, 228, 242));
    RECT rc_r1 = { rc_p1.left + 16, rc_p1.top + 42, rc_p1.right - 16, rc_p1.top + 62 };
    DrawTextA(hdc, "Sub-mode: Priority (Depth Sorting)", -1, &rc_r1, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

    RECT rc_btn_dd = { rc_p1.left + 16, rc_p1.top + 72, rc_p1.right - 16, rc_p1.top + 98 };
    draw_settings_combobox(hdc, rc_btn_dd, "01: Default Overlap");

    RECT rc_chk1 = { rc_p1.left + 16, rc_p1.top + 112, rc_p1.right - 16, rc_p1.top + 132 };
    draw_settings_custom_chk_rect(hdc, rc_chk1, "Tunnel Visibility Clip", true, false);

    RECT rc_chk2 = { rc_p1.left + 16, rc_p1.top + 140, rc_p1.right - 16, rc_p1.top + 160 };
    draw_settings_custom_chk_rect(hdc, rc_chk2, "Auto-Snap Handles (Shift)", true, false);

    /* Panel 2: Collapsed State (with Down Vector Triangle) */
    RECT rc_p2 = { 300, 44, 560, 84 };
    draw_settings_card_box(hdc, rc_p2.left, rc_p2.top, rc_p2.right - rc_p2.left, rc_p2.bottom - rc_p2.top, NULL);

    SetTextColor(hdc, RGB(96, 165, 250));
    SelectObject(hdc, s_font_primary_bold);
    RECT rc_p2_t = { rc_p2.left + 12, rc_p2.top + 10, rc_p2.right - 40, rc_p2.top + 30 };
    DrawTextA(hdc, "[?] Guide: Draw Mode", -1, &rc_p2_t, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

    RECT rc_down = { rc_p2.right - 24, rc_p2.top + 10, rc_p2.right - 8, rc_p2.top + 26 };
    draw_ui_chevron_triangle(hdc, rc_down, CHEVRON_DOWN, RGB(160, 175, 195));

    /* Panel 3: Element Tools Collapsed (with Down Vector Triangle) */
    RECT rc_p3 = { 300, 96, 560, 136 };
    draw_settings_card_box(hdc, rc_p3.left, rc_p3.top, rc_p3.right - rc_p3.left, rc_p3.bottom - rc_p3.top, NULL);

    SetTextColor(hdc, RGB(220, 228, 242));
    RECT rc_p3_t = { rc_p3.left + 12, rc_p3.top + 10, rc_p3.right - 40, rc_p3.top + 30 };
    DrawTextA(hdc, "Element Tools (Frog & Coins)", -1, &rc_p3_t, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

    RECT rc_down2 = { rc_p3.right - 24, rc_p3.top + 10, rc_p3.right - 8, rc_p3.top + 26 };
    draw_ui_chevron_triangle(hdc, rc_down2, CHEVRON_DOWN, RGB(160, 175, 195));

    /* Panel 4: Affinity Blend Modes Dropdown with vector chevrons & vector checkmark */
    RECT rc_p4 = { 300, 148, 560, 290 };
    draw_settings_card_box(hdc, rc_p4.left, rc_p4.top, rc_p4.right - rc_p4.left, rc_p4.bottom - rc_p4.top, "AFFINITY BLEND MODES");

    RECT rc_dd_b = { rc_p4.left + 16, rc_p4.top + 42, rc_p4.right - 16, rc_p4.top + 68 };
    draw_settings_combobox(hdc, rc_dd_b, "04: Screen (Affinity)");

    RECT rc_chk_b1 = { rc_p4.left + 16, rc_p4.top + 80, rc_p4.right - 16, rc_p4.top + 100 };
    draw_settings_custom_chk_rect(hdc, rc_chk_b1, "Preserve Alpha Gradient", true, false);

    RECT rc_chk_b2 = { rc_p4.left + 16, rc_p4.top + 108, rc_p4.right - 16, rc_p4.top + 128 };
    draw_settings_custom_chk_rect(hdc, rc_chk_b2, "Color Burn Compensation", false, false);

    draw_window_border(hdc, w, h);
    SelectObject(hdc, old_f);
    save_png(bits, w, h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}

/* ========================================================================= */
/* HUD Clump Mode Guide & Curve Tools Panels Offscreen Renderer              */
/* ========================================================================= */
static void render_hud_clump_guide_and_tools(const char *filename) {
    int w = 720;
    int h = 480;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(22, 26, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);
    draw_title_bar(hdc, w, "HUD Clump Mode - Guide (F1) & Curve Tools (F2) Panels");

    SetBkMode(hdc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(hdc, s_font_primary_bold);

    static const struct { const char *k; const char *d; bool p; } g_rows[] = {
        { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump)", true },
        { "Ctrl+Shift+I",    "Import curve path (.dat, .svg)", true },
        { "Ctrl+Shift+E",    "Export curve paths (.dat, .svg)", true },
        { "F1",              "Toggle Guide panel",            true },
        { "F2",              "Toggle Curve Tools panel",      true },
        { "LMB Drag",        "Paint Clump/Teleport span on track", false },
        { "Slider Drag",     "Adjust clump: -1 trap .. +1 teleport", false },
        { "Dist Box",        "Type exact ball spacing (0.0 px .. Inf)", false },
        { "[-1] Button",     "Instant Trap: -1.00 (0.0 px trap [Testing])", false },
        { "[0] Button",      "Instant Normal: 0.00 (32.0 px gap)", false },
        { "[1] Button",      "Instant Teleport: +1.00 (ZuCompleluxe v0.6.2+)", false },
        { "Engine Support",  "Teleport requires ZuCompleluxe v0.6.2+ (Vanilla falls back to max loose)", false },
        { "Mouse Wheel",     "Scroll canvas: Clump +/- 0.05", false },
        { "+ / - Keys",      "Step clump value up / down",    false },
        { "RMB Click",       "Quick reset Clump to Normal (0.00)", false },
        { "Shift + RMB",     "Remove Clump attribute at cursor", false },
        { "Ctrl + LMB",      "Switch active path under cursor", false },
        { "Hover Track",     "Inspect Clump & Spacing badge", false }
    };
    int num_g = sizeof(g_rows) / sizeof(g_rows[0]);

    /* Calculate dynamic height for Clump Guide to eliminate bottom dead space */
    int gl_x = 16, gl_y = 38, gl_w = 330;
    int key_w = 104, gap = 8;
    int desc_w = gl_w - (10 + key_w + gap) - 12;
    int calc_gl_h = 28;
    for (int i = 0; i < num_g; ++i) {
        RECT rc_calc = { 0, 0, desc_w, 0 };
        SelectObject(hdc, g_rows[i].p ? s_font_primary_bold : s_font_primary_regular);
        DrawTextA(hdc, g_rows[i].d, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int th = rc_calc.bottom - rc_calc.top;
        int row_h = (th + 6 > 20) ? (th + 6) : 20;
        calc_gl_h += row_h;
        if (g_rows[i].p && (i + 1 < num_g) && !g_rows[i + 1].p) {
            calc_gl_h += 6;
        }
    }
    calc_gl_h += 8; /* Bottom margin */
    int gl_h = calc_gl_h;

    /* Panel 1: Top-Left Guide: Clump Mode (Clay Sizing Fit) */
    draw_settings_card_box(hdc, gl_x, gl_y, gl_w, gl_h, NULL);

    /* Title */
    SetTextColor(hdc, RGB(240, 243, 246));
    SelectObject(hdc, s_font_primary_bold);
    RECT rc_g_title = { gl_x + 10, gl_y + 4, gl_x + 180, gl_y + 24 };
    DrawTextA(hdc, "Guide: Clump Mode", -1, &rc_g_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

    SelectObject(hdc, s_font_mono_regular);
    SetTextColor(hdc, RGB(160, 175, 195));
    RECT rc_g_hint = { gl_x + gl_w - 120, gl_y + 4, gl_x + gl_w - 24, gl_y + 24 };
    DrawTextA(hdc, "[F1 to hide]", -1, &rc_g_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);

    RECT rc_g_chev = { gl_x + gl_w - 20, gl_y + 6, gl_x + gl_w - 6, gl_y + 22 };
    draw_ui_chevron_triangle(hdc, rc_g_chev, CHEVRON_UP, RGB(160, 175, 195));

    /* Separator line below title */
    HPEN g_sep = CreatePen(PS_SOLID, 1, RGB(45, 52, 68));
    HPEN old_p = (HPEN)SelectObject(hdc, g_sep);
    MoveToEx(hdc, gl_x + 8, gl_y + 25, NULL);
    LineTo(hdc, gl_x + gl_w - 8, gl_y + 25);
    SelectObject(hdc, old_p);
    DeleteObject(g_sep);

    /* Rows */
    int cur_y = gl_y + 28;
    for (int i = 0; i < num_g; ++i) {
        RECT rc_calc = { 0, 0, desc_w, 0 };
        SelectObject(hdc, g_rows[i].p ? s_font_primary_bold : s_font_primary_regular);
        DrawTextA(hdc, g_rows[i].d, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int th = rc_calc.bottom - rc_calc.top;
        int row_h = (th + 6 > 20) ? (th + 6) : 20;

        if (g_rows[i].p) {
            RECT rc_row_bg = { gl_x + 6, cur_y, gl_x + gl_w - 6, cur_y + row_h - 2 };
            HBRUSH br_hl = CreateSolidBrush(RGB(45, 38, 18));
            FillRect(hdc, &rc_row_bg, br_hl);
            DeleteObject(br_hl);

            RECT rc_bar = { gl_x + 6, cur_y, gl_x + 9, cur_y + row_h - 2 };
            HBRUSH br_b = CreateSolidBrush(RGB(255, 215, 0));
            FillRect(hdc, &rc_bar, br_b);
            DeleteObject(br_b);

            SelectObject(hdc, s_font_mono_bold);
            SetTextColor(hdc, RGB(255, 215, 0));
            RECT rc_k = { gl_x + 13, cur_y + 2, gl_x + 10 + key_w, cur_y + row_h };
            DrawTextA(hdc, g_rows[i].k, -1, &rc_k, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX);

            SelectObject(hdc, s_font_primary_bold);
            SetTextColor(hdc, RGB(255, 235, 120));
            RECT rc_d = { gl_x + 10 + key_w + gap, cur_y + 2, gl_x + gl_w - 12, cur_y + row_h };
            DrawTextA(hdc, g_rows[i].d, -1, &rc_d, DT_WORDBREAK | DT_TOP | DT_LEFT | DT_NOPREFIX);

            cur_y += row_h;
            if (i + 1 < num_g && !g_rows[i+1].p) {
                cur_y += 2;
                HPEN dp = CreatePen(PS_SOLID, 1, RGB(65, 55, 30));
                old_p = (HPEN)SelectObject(hdc, dp);
                MoveToEx(hdc, gl_x + 8, cur_y, NULL);
                LineTo(hdc, gl_x + gl_w - 8, cur_y);
                SelectObject(hdc, old_p);
                DeleteObject(dp);
                cur_y += 4;
            }
        } else {
            RECT rc_row_bg = { gl_x + 6, cur_y, gl_x + gl_w - 6, cur_y + row_h };
            HBRUSH br_row_bg = CreateSolidBrush(RGB(22, 26, 33));
            FillRect(hdc, &rc_row_bg, br_row_bg);
            DeleteObject(br_row_bg);

            SelectObject(hdc, s_font_mono_bold);
            SetTextColor(hdc, RGB(96, 165, 250));
            RECT rc_k = { gl_x + 10, cur_y + 2, gl_x + 10 + key_w, cur_y + row_h };
            DrawTextA(hdc, g_rows[i].k, -1, &rc_k, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX);

            SelectObject(hdc, s_font_primary_regular);
            SetTextColor(hdc, RGB(220, 228, 242));
            RECT rc_d = { gl_x + 10 + key_w + gap, cur_y + 2, gl_x + gl_w - 12, cur_y + row_h };
            DrawTextA(hdc, g_rows[i].d, -1, &rc_d, DT_WORDBREAK | DT_TOP | DT_LEFT | DT_NOPREFIX);

            cur_y += row_h;
        }
    }

    /* Panel 2: Top-Right Curve Tools Panel in Clump Mode */
    int tr_x = gl_x + gl_w + 14, tr_y = 38, tr_w = 236, tr_h = 175;
    draw_settings_card_box(hdc, tr_x, tr_y, tr_w, tr_h, NULL);

    SetTextColor(hdc, RGB(240, 243, 246));
    SelectObject(hdc, s_font_primary_bold);
    RECT rc_t_title = { tr_x + 8, tr_y + 4, tr_x + 130, tr_y + 24 };
    DrawTextA(hdc, "Curve Tools", -1, &rc_t_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

    SelectObject(hdc, s_font_mono_regular);
    SetTextColor(hdc, RGB(160, 175, 195));
    RECT rc_t_hint = { tr_x + tr_w - 110, tr_y + 4, tr_x + tr_w - 22, tr_y + 24 };
    DrawTextA(hdc, "[F2 to hide]", -1, &rc_t_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);

    RECT rc_t_chev = { tr_x + tr_w - 20, tr_y + 6, tr_x + tr_w - 6, tr_y + 22 };
    draw_ui_chevron_triangle(hdc, rc_t_chev, CHEVRON_UP, RGB(160, 175, 195));

    /* Row 1: Import / Export buttons */
    RECT rc_b1 = { tr_x + 8, tr_y + 26, tr_x + 114, tr_y + 48 };
    RECT rc_b2 = { tr_x + 120, tr_y + 26, tr_x + 228, tr_y + 48 };
    HBRUSH br_tb = CreateSolidBrush(RGB(36, 42, 56));
    FillRect(hdc, &rc_b1, br_tb);
    FillRect(hdc, &rc_b2, br_tb);
    DeleteObject(br_tb);
    FrameRect(hdc, &rc_b1, (HBRUSH)GetStockObject(BLACK_BRUSH));
    FrameRect(hdc, &rc_b2, (HBRUSH)GetStockObject(BLACK_BRUSH));
    SelectObject(hdc, s_font_mono_bold);
    SetTextColor(hdc, RGB(96, 165, 250));
    DrawTextA(hdc, "Import Path", -1, &rc_b1, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    DrawTextA(hdc, "Export Path", -1, &rc_b2, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

    /* Row 2: Submode Switch (Clump active) */
    RECT rc_sw_all = { tr_x + 8, tr_y + 52, tr_x + 228, tr_y + 74 };
    RECT rc_sws[4] = {
        { tr_x + 8,   tr_y + 52, tr_x + 63,  tr_y + 74 },
        { tr_x + 63,  tr_y + 52, tr_x + 118, tr_y + 74 },
        { tr_x + 118, tr_y + 52, tr_x + 173, tr_y + 74 },
        { tr_x + 173, tr_y + 52, tr_x + 228, tr_y + 74 }
    };
    const char *sw_l[4] = { "Draw", "Prio", "Tunnel", "Clump" };
    for (int m = 0; m < 4; ++m) {
        bool act = (m == 3);
        HBRUSH bsw = CreateSolidBrush(act ? RGB(37, 99, 235) : RGB(30, 35, 46));
        FillRect(hdc, &rc_sws[m], bsw);
        DeleteObject(bsw);
        SelectObject(hdc, act ? s_font_primary_bold : s_font_primary_regular);
        SetTextColor(hdc, act ? RGB(255, 255, 255) : RGB(160, 175, 195));
        DrawTextA(hdc, sw_l[m], -1, &rc_sws[m], DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }
    FrameRect(hdc, &rc_sw_all, (HBRUSH)GetStockObject(BLACK_BRUSH));

    /* Row 3: Horizontal Slider */
    int trk_x0 = tr_x + 16, trk_x1 = tr_x + 220, trk_y = tr_y + 86;
    HPEN trk_p = CreatePen(PS_SOLID, 3, RGB(50, 58, 75));
    old_p = (HPEN)SelectObject(hdc, trk_p);
    MoveToEx(hdc, trk_x0, trk_y, NULL);
    LineTo(hdc, trk_x1, trk_y);
    SelectObject(hdc, old_p);
    DeleteObject(trk_p);

    /* Center Notch */
    int mid_x = (trk_x0 + trk_x1) / 2;
    HPEN notch_p = CreatePen(PS_SOLID, 1, RGB(100, 115, 140));
    old_p = (HPEN)SelectObject(hdc, notch_p);
    MoveToEx(hdc, mid_x, trk_y - 4, NULL);
    LineTo(hdc, mid_x, trk_y + 5);
    SelectObject(hdc, old_p);
    DeleteObject(notch_p);

    /* Slider Thumb at +1.00 (Teleport) */
    int thumb_x = trk_x1;
    HBRUSH th_b = CreateSolidBrush(RGB(255, 255, 255));
    HPEN th_p = CreatePen(PS_SOLID, 2, RGB(20, 25, 35));
    old_p = (HPEN)SelectObject(hdc, th_p);
    HBRUSH old_b = (HBRUSH)SelectObject(hdc, th_b);
    Ellipse(hdc, thumb_x - 6, trk_y - 6, thumb_x + 7, trk_y + 7);
    SelectObject(hdc, old_b);
    SelectObject(hdc, old_p);
    DeleteObject(th_b);
    DeleteObject(th_p);

    /* Row 4: Dist Edit Box & Status Tag */
    RECT rc_dl = { tr_x + 10, tr_y + 98, tr_x + 76, tr_y + 118 };
    SelectObject(hdc, s_font_primary_bold);
    SetTextColor(hdc, RGB(220, 228, 242));
    DrawTextA(hdc, "Dist (px):", -1, &rc_dl, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

    RECT rc_df = { tr_x + 78, tr_y + 98, tr_x + 142, tr_y + 118 };
    draw_settings_sunken_edit(hdc, rc_df, "600.0");

    RECT rc_dtag = { tr_x + 148, tr_y + 98, tr_x + 228, tr_y + 118 };
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextA(hdc, "Teleport", -1, &rc_dtag, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

    /* Row 5: Preset buttons [-1] [0] [+1] */
    RECT rc_ps[3] = {
        { tr_x + 10,  tr_y + 126, tr_x + 78,  tr_y + 146 },
        { tr_x + 85,  tr_y + 126, tr_x + 153, tr_y + 146 },
        { tr_x + 160, tr_y + 126, tr_x + 228, tr_y + 146 }
    };
    const char *ps_l[3] = { "[-1]", "[0]", "[+1]" };
    for (int k = 0; k < 3; ++k) {
        HBRUSH bpre = CreateSolidBrush(RGB(38, 44, 56));
        FillRect(hdc, &rc_ps[k], bpre);
        DeleteObject(bpre);
        FrameRect(hdc, &rc_ps[k], (HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(hdc, s_font_mono_bold);
        SetTextColor(hdc, RGB(240, 243, 246));
        DrawTextA(hdc, ps_l[k], -1, &rc_ps[k], DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    }

    draw_window_border(hdc, w, h);
    SelectObject(hdc, old_f);
    save_png(bits, w, h, filename);

    DeleteDC(hdc);
    DeleteObject(bm);
}


/* ========================================================================= */
/* Keyboard Shortcuts Modal Capture                                          */
/* ========================================================================= */
/* Keyboard Shortcuts Modal Dialog Mockup (Powered by Clay UI)               */
/* ========================================================================= */
static void render_shortcuts_dialog(const char *filename) {
    int w = 900;
    int top_offset = 30;

    typedef struct {
        const char *desc;
        const char *key;
    } ShortcutEntry;

    static const ShortcutEntry s_card_entries[4][16] = {
        /* Card 0: GENERAL & CANVAS (14 items) */
        {
            { "New Canvas Project",        "Ctrl + N" },
            { "Open Project / Import",     "Ctrl + O" },
            { "Save Canvas Project",       "Ctrl + S" },
            { "Undo Last Action",          "Ctrl + Z" },
            { "Redo Action",               "Ctrl + Y" },
            { "Settings & Preferences",    "Ctrl + ," },
            { "Toggle Dark / Light Theme", "Ctrl + T" },
            { "Toggle Coordinate Grid",    "Ctrl + G" },
            { "Keyboard Shortcuts Dialog", "Ctrl + H" },
            { "Minimize / Maximize Guide", "F1" },
            { "Toggle HUD Tool Panels",    "F2" },
            { "Activate Canvas Mode",      "Ctrl + M" },
            { "Change Background Image",   "Ctrl + B" },
            { "Remove Background Image",   "Ctrl + Alt + B" }
        },
        /* Card 1: VIEWPORT & SELECTION (12 items) */
        {
            { "Fit Canvas to Viewport",    "Ctrl + 0" },
            { "100% Zoom (1:1 Pixels)",    "Ctrl + 1" },
            { "Reset Viewport Pan & Zoom", "Ctrl + R" },
            { "Zoom In / Out",             "Mouse Wheel" },
            { "Pan Canvas Viewport",       "MMB Drag" },
            { "Select All Objects / Nodes","Ctrl + A" },
            { "Invert Selection",          "Ctrl + I" },
            { "Deselect All",              "Ctrl + D" },
            { "Cancel Drag / Selection",   "Esc" },
            { "Toggle Live Simulation",    "Ctrl + L" },
            { "Import Path from SVG",      "Ctrl + Shift + I" },
            { "Export Path to SVG",        "Ctrl + Shift + E" }
        },
        /* Card 2: CURVE PATH MODE (PEN TOOL) (14 items) */
        {
            { "Activate Curve Mode",       "Ctrl + U" },
            { "Place Anchor Node",         "LMB Click" },
            { "Extrude Tangents",          "LMB Drag" },
            { "Angle-Snap Tangent (15 deg)","Shift + Drag" },
            { "Break Tangent Symmetry",    "Alt + Click" },
            { "Subdivide Segment",         "Insert" },
            { "Delete Selected Node(s)",   "Delete" },
            { "Delete Entire Curve Path",  "Shift + Delete" },
            { "Nudge Node / Path (1 px)",  "Arrow Keys" },
            { "Corner / Smooth Node",      "C  /  S" },
            { "Reverse Path Direction",    "R" },
            { "Split Path / Join Ends",    "X  /  J" },
            { "Cycle Track / New Track",   "[ / ]  /  N" },
            { "Submode / Prio / Clamp",    "Tab  /  +  /  -" }
        },
        /* Card 3: OVERLAYS, ELEMENTS & LAYOUT (12 items) */
        {
            { "Activate Overlay Mode",     "Ctrl + Shift + O" },
            { "Add Cutout Overlay",        "Ctrl + Shift + C" },
            { "Add Sprite Overlay",        "Ctrl + Shift + S" },
            { "Add Background Alpha",      "Ctrl + Shift + B" },
            { "Toggle Variable Expr Mode", "Ctrl + J" },
            { "Activate Element Mode",     "Ctrl + E" },
            { "Place Frog Shooter Pad",    "Ctrl + P" },
            { "Place Treasure Coin",       "Ctrl + K" },
            { "Nudge Selected Object",     "Arrow Keys" },
            { "Delete Selected Object",    "Delete" },
            { "Map Manager",               "Ctrl + Shift + M" },
            { "Layout Editor",             "Ctrl + Shift + L" }
        }
    };

    static const int s_row_counts[4] = { 14, 12, 14, 12 };
    static const char *s_titles[4] = {
        "GENERAL & CANVAS",
        "VIEWPORT & SELECTION",
        "CURVE PATH MODE (PEN TOOL)",
        "OVERLAYS, ELEMENTS & LAYOUT"
    };

    /* 1. Dynamic Text Measurement for Badges */
    HDC temp_dc = CreateCompatibleDC(NULL);
    HFONT f_key = s_font_mono_bold ? s_font_mono_bold : s_font_primary_bold;
    HFONT old_f = (HFONT)SelectObject(temp_dc, f_key);

    int badge_widths[4][16] = {0};
    int max_bw = 120;
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < s_row_counts[c]; ++r) {
            const char *k = s_card_entries[c][r].key;
            SIZE sz = {0};
            GetTextExtentPoint32A(temp_dc, k, (int)strlen(k), &sz);
            int bw = sz.cx + 20;
            if (bw > max_bw) max_bw = bw;
        }
    }
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < s_row_counts[c]; ++r) {
            badge_widths[c][r] = max_bw;
        }
    }
    SelectObject(temp_dc, old_f);
    DeleteDC(temp_dc);

    /* 2. Execute Clay Layout to obtain exact height needed */
    ZupatherClayShortcutsLayout clay;
    zupather_clay_layout_shortcuts(w, top_offset, s_row_counts, badge_widths, &clay);
    int h = clay.dialog_height;
    if (h < 780) h = 780;

    HBITMAP bm = NULL;
    uint32_t *bits = NULL;
    HDC hdc = create_dib_dc(w, h, &bm, &bits);

    RECT rc = { 0, 0, w, h };
    HBRUSH bg_br = CreateSolidBrush(RGB(20, 24, 33));
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    draw_title_bar(hdc, w, "Keyboard Shortcuts - ZuPather");
    SetBkMode(hdc, TRANSPARENT);

    /* 3. Header Identity */
    SetTextColor(hdc, RGB(96, 165, 250));
    SelectObject(hdc, s_font_title_bold);
    DrawTextA(hdc, "Keyboard Shortcuts", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    SetTextColor(hdc, RGB(160, 172, 190));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "One function, one shortcut - unified controls across Windows & macOS", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    /* 4. Render 4 Cards */
    COLORREF card_bg_col = RGB(26, 32, 44);
    COLORREF card_border_col = RGB(45, 55, 75);
    COLORREF card_sep_col = RGB(38, 48, 66);
    COLORREF row_alt_col = RGB(31, 38, 52);
    COLORREF badge_bg_col = RGB(36, 44, 60);
    COLORREF badge_border_col = RGB(62, 78, 104);
    COLORREF badge_text_col = RGB(140, 195, 255);

    for (int c = 0; c < 4; ++c) {
        HBRUSH c_br = CreateSolidBrush(card_bg_col);
        HPEN c_pen = CreatePen(PS_SOLID, 1, card_border_col);
        HBRUSH old_c_br = (HBRUSH)SelectObject(hdc, c_br);
        HPEN old_c_pen = (HPEN)SelectObject(hdc, c_pen);
        RoundRect(hdc, clay.rc_card[c].left, clay.rc_card[c].top, clay.rc_card[c].right, clay.rc_card[c].bottom, 8, 8);
        SelectObject(hdc, old_c_pen);
        SelectObject(hdc, old_c_br);
        DeleteObject(c_pen);
        DeleteObject(c_br);

        SetTextColor(hdc, RGB(96, 165, 250));
        SelectObject(hdc, s_font_primary_bold);
        RECT rc_thdr = clay.rc_card_title[c];
        DrawTextA(hdc, s_titles[c], -1, &rc_thdr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

        HPEN sep_pen = CreatePen(PS_SOLID, 1, card_sep_col);
        HPEN old_s_pen = (HPEN)SelectObject(hdc, sep_pen);
        MoveToEx(hdc, clay.rc_card_sep[c].left, clay.rc_card_sep[c].top, NULL);
        LineTo(hdc, clay.rc_card_sep[c].right, clay.rc_card_sep[c].top);
        SelectObject(hdc, old_s_pen);
        DeleteObject(sep_pen);

        for (int r = 0; r < s_row_counts[c]; ++r) {
            if (r % 2 == 1) {
                HBRUSH alt_br = CreateSolidBrush(row_alt_col);
                FillRect(hdc, &clay.rc_row_bg[c][r], alt_br);
                DeleteObject(alt_br);
            }

            SetTextColor(hdc, RGB(220, 228, 242));
            SelectObject(hdc, s_font_primary_regular);
            DrawTextA(hdc, s_card_entries[c][r].desc, -1, &clay.rc_row_lbl[c][r], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            RECT rc_badge = clay.rc_row_badge[c][r];
            HBRUSH b_br = CreateSolidBrush(badge_bg_col);
            HPEN b_pen = CreatePen(PS_SOLID, 1, badge_border_col);
            HBRUSH old_b_br = (HBRUSH)SelectObject(hdc, b_br);
            HPEN old_b_pen = (HPEN)SelectObject(hdc, b_pen);
            RoundRect(hdc, rc_badge.left, rc_badge.top, rc_badge.right, rc_badge.bottom, 6, 6);
            SelectObject(hdc, old_b_pen);
            SelectObject(hdc, old_b_br);
            DeleteObject(b_pen);
            DeleteObject(b_br);

            SetTextColor(hdc, badge_text_col);
            SelectObject(hdc, f_key);
            DrawTextA(hdc, s_card_entries[c][r].key, -1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        }
    }

    /* 5. Footer Hint & Button */
    SetTextColor(hdc, RGB(160, 172, 190));
    SelectObject(hdc, s_font_primary_regular);
    DrawTextA(hdc, "Press Ctrl+H (Cmd+H) or Esc to close this dialog", -1, &clay.rc_footer_hint, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

    draw_button(hdc, clay.rc_btn_close, "Close", false, false);

    draw_window_border(hdc, w, h);
    save_png(bits, w, h, filename);
    DeleteDC(hdc);
    DeleteObject(bm);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("Starting capture_dialogs...\n");
    init_fonts();
    printf("Fonts initialized.\n"); fflush(stdout);

    /* 1. Teleport Clamp Warning (Exact Runtime Strings & Geometry) */
    render_modal_warning(
        "ui_dialog_curve_clamp_teleport.png",
        "Curve Clamp Hazard - ZuPather",
        "Teleport Clump Hazard Detected (+1.00)",
        "A curve clamp value of +1.00 sets ball spacing to maximum speed (600 px/sec), causing balls to instantly teleport into the skull pit within 1 second.\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (introduced zumateleport.dll) / v0.7+ (renamed to zumapathattr.dll): Native instant portal teleportation supported.\n"
        " * Zuma Deluxe Vanilla: Teleportation is not supported. Vanilla Zuma only supports ball spacing up to 40.6 px. Running this path in Vanilla Zuma (or ZuCompleluxe <= v0.6.1.4) will fall back to standard curve movement.\n\n"
        "Do you want to proceed with this extreme teleportation value?",
        600, 1, true, "OK", "Cancel", false, true, false, false
    );
    render_modal_warning(
        "ui_dialog_first_teleport_draw.png",
        "Curve Clamp Hazard - ZuPather",
        "Teleport Clump Hazard Detected (+1.00)",
        "A curve clamp value of +1.00 sets ball spacing to maximum speed (600 px/sec), causing balls to instantly teleport into the skull pit within 1 second.\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (with zumateleport.dll) / v0.7+ (with zumapathattr.dll): Native instant portal teleportation supported.\n"
        " * Zuma Deluxe Vanilla: Teleportation is not supported. Vanilla Zuma only supports ball spacing up to 40.6 px. Running this path in Vanilla Zuma (or ZuCompleluxe <= v0.6.1.4) will fall back to standard curve movement.\n\n"
        "Do you want to proceed with this extreme teleportation value?",
        600, 1, true, "OK", "Cancel", false, true, false, false
    );

    /* 2. Clump Trap Warning (Exact Runtime Strings & Geometry) */
    render_modal_warning(
        "ui_dialog_curve_clamp_trap.png",
        "Curve Clamp Hazard - ZuPather",
        "Clump Trap Hazard Detected (-1.00 / 0.0 px)",
        "A curve clamp value of -1.00 sets ball spacing to 0.0 px (infinite practical curve length). Balls will clump permanently and freeze in place, making the level unwinnable.\n\n"
        "Engine Compatibility:\n"
        " * Testing / Chaos Experiments Only: Intended strictly for test traps and puzzle mechanics.\n"
        " * Zuma Deluxe Vanilla & ZuCompleluxe: Ball movement stalls completely at 0.0 px spacing.\n\n"
        "Do you want to proceed with this clump trap value?",
        580, 1, true, "OK", "Cancel", false, true, false, false
    );
    render_modal_warning(
        "ui_dialog_first_clump_trap_draw.png",
        "Curve Clamp Hazard - ZuPather",
        "Clump Trap Hazard Detected (-1.00 / 0.0 px)",
        "A curve clamp value of -1.00 sets ball spacing to 0.0 px (infinite practical curve length). Balls will clump permanently and freeze in place, making the level unwinnable.\n\n"
        "Engine Compatibility:\n"
        " * Testing / Chaos Experiments Only: Intended strictly for test traps and puzzle mechanics.\n"
        " * Zuma Deluxe Vanilla & ZuCompleluxe: Ball movement stalls completely at 0.0 px spacing.\n\n"
        "Do you want to proceed with this clump trap value?",
        580, 1, true, "OK", "Cancel", false, true, false, false
    );

    /* 3. Loose Spacing Warning (Exact Runtime Strings & Geometry) */
    render_modal_warning(
        "ui_dialog_curve_clamp_loose.png",
        "Curve Clamp Warning - ZuPather",
        "Extended Loose Spacing (> 40.6 px)",
        "Extended loose ball spacing detected (> 40.6 px).\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (introduced zumateleport.dll) / v0.7+ (renamed to zumapathattr.dll): Extended loose ball spacing (> 40.6 px) supported natively.\n"
        " * Zuma Deluxe Vanilla: Maximum supported ball spacing is 40.6 px (1.27 px x 32 waypoints). Any spacing exceeding 40.6 px will be clamped to the vanilla limit during gameplay.\n\n"
        "Do you want to keep this loose spacing?",
        580, 1, true, "OK", "Cancel", false, true, false, false
    );
    render_modal_warning(
        "ui_dialog_first_clump_loose_draw.png",
        "Curve Clamp Warning - ZuPather",
        "Extended Loose Spacing (> 40.6 px)",
        "Extended loose ball spacing detected (> 40.6 px).\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (with zumateleport.dll) / v0.7+ (with zumapathattr.dll): Extended loose ball spacing (> 40.6 px) supported natively.\n"
        " * Zuma Deluxe Vanilla: Maximum supported ball spacing is 40.6 px (1.27 px x 32 waypoints). Any spacing exceeding 40.6 px will be clamped to the vanilla limit during gameplay.\n\n"
        "Do you want to keep this loose spacing?",
        580, 1, true, "OK", "Cancel", false, true, false, false
    );

    /* 3b. Priority Warning (Exact Runtime Strings & Geometry) */
    render_modal_warning(
        "ui_dialog_curve_priority_warning.png",
        "Curve Priority Warning - ZuPather",
        "Extended Curve Priority Layers Detected (Priority 5..20 / Max 20)",
        "Extended curve priority depth layers (Priority >= 5) have been detected on this track.\n\n"
        "Priority Limits in ZuPather:\n"
        " * Maximum Priority is 20 (Layers 0..20).\n"
        " * Layers 0..4: Standard priority tiers natively supported by Zuma Deluxe Vanilla (5 layers).\n"
        " * Layers 5..9: Extended low-priority tiers rendered beneath the Frog shooter.\n"
        " * Layers 10..20: Extended high-priority tiers rendered above the Frog shooter and UI elements.\n\n"
        "Engine & Module Compatibility:\n"
        " * Zuma Deluxe Vanilla (Max Priority 4): Hardcoded to 5 layers (0..4) across BallDrawer, HoleMgr, CurveMgr, and SparkleMgr with zero bounds checking. Running a curve with Priority >= 5 in Vanilla Zuma (or ZuCompleluxe <= v0.6.2) will corrupt heap/struct memory and cause an immediate 0xC0000005 Access Violation crash!\n"
        " * ZuCompleluxe v0.6 (zumapriolayer.dll): Introduced extended priority layers (0..20) and 33 Affinity blend modes for <Sprite> and <Cutout> overlays.\n"
        " * ZuCompleluxe v0.6.2 (zumateleport.dll): Introduced instant portal teleportation (+1.00), extended loose ball spacing (>= 40.7 px), and ZPV1 float32 curve trailers.\n"
        " * ZuCompleluxe v0.7+ (zumapathattr.dll & zumapriolayer.dll): Renamed zumateleport.dll to zumapathattr.dll and expanded curve priority (rolling marbles, shadows, cutouts, and path preview sparkles) to natively interleave across all layers 0..20.\n\n"
        "Do you want to proceed with these extended priority layers (5..20)?",
        640, 1, true, "OK", "Cancel", false, true, false, false
    );

    /* 4. Multi-Track 4+ Warning */
    render_modal_warning(
        "ui_dialog_warning_extra_paths.png",
        "Multi-Track Warning - ZuCompleluxe",
        "Multi-Track Curve Warning (4+ Paths)",
        "This level contains 4 curve tracks.\n\n"
        "1. Vanilla Zuma Deluxe natively only reads up to 3 curve paths.\n\n"
        "2. Zuma Compleluxe / ZuCompleluxe engine supports up to 10 curve tracks seamlessly.\n\n"
        "3. In vanilla Zuma, tracks #4 onwards will not be spawned by the engine.",
        580, 1, true, "Proceed", "Cancel", false, true, false, false
    );

    /* 5. Path Limit 10+ Warning */
    render_modal_warning(
        "ui_dialog_warning_path_limit.png",
        "Curve Path Limit - ZuCompleluxe",
        "Maximum 10 Curve Paths Limit",
        "The imported file contains 12 curve paths (tracks).\n\n"
        "1. The ZuCompleluxe framework (modules\\zumaextrapath.dll) and Zuma Compleluxe support a maximum limit of 10 curve tracks per level.\n\n"
        "2. Vanilla Zuma Deluxe natively only reads up to 3 paths, while ZuCompleluxe expands capacity up to 10 paths.\n\n"
        "3. Only the first 10 paths will be preserved. Paths #11 onwards (2 excess paths) will be automatically removed.\n\n"
        "Click Proceed to keep the first 10 paths, or Cancel to abort.",
        580, 1, true, "Proceed", "Cancel", false, true, false, false
    );

    /* 6. WebP Background Warning */
    render_modal_warning(
        "ui_dialog_warning_webp.png",
        "Background Format Compatibility - ZuPather",
        "WebP Background Compatibility Warning",
        "You have selected a WebP background image.\n\n"
        "1. Vanilla Zuma Deluxe natively ONLY supports JPEG (.jpg) and PNG (.png) backgrounds.\n\n"
        "2. Zuma Compleluxe supports WebP backgrounds via the ZuCompleluxe enhanced runtime.\n\n"
        "If you plan to export for vanilla Zuma Deluxe, please convert this image to PNG or JPG.",
        580, 1, false, "OK", NULL, false, true, false, false
    );

    /* 7. Extreme Save Fixed Confirmation */
    render_modal_warning(
        "ui_dialog_extreme_save_fixed.png",
        "Testing-Only Curve Dynamics",
        "Extreme Curve Warning",
        "Testing-Only Curve Path Dynamics Detected!\n\n"
        "One or more curve paths contain extreme ball flow configurations:\n"
        " * Clump = -1.00 (0.0 px Spacing / Ball Trap): Balls get trapped permanently at this point (Practical Length = Infinity).\n"
        " * 100% Full-Path Teleport: Path Start and End/Skull collide immediately upon launch (Practical Length = 0 / Instant Loss).\n\n"
        "NOTE: This feature is intended strictly for TESTING and CHAOS EXPERIMENTS, not a functional playable game level.\n\n"
        "Do you want to proceed with saving this canvas project?",
        620, 1, true, "Save Anyway", "Cancel", true, false, false, false
    );

    /* 8. Settings Notifications Section */
    render_settings_section("ui_settings_notifications_section.png");

    /* 9. Auto-Update Prompt */
    render_modal_warning(
        "ui_dialog_autoupdate_prompt.png",
        "Software Update Available",
        "New Version Available (v0.5)",
        "A new version of ZuPather (v0.5) is available for download.\n\n"
        "Release Highlights:\n"
        "- Declarative GUI layout engine powered by nicbarker/clay\n"
        "- Complete dual-checkbox warning safeguards with persistence\n"
        "- Enhanced curve hazard analyzers & space arena support\n\n"
        "Would you like to download and install this update now?",
        520, 2, true, "Update Now", "Later", false, false, false, false
    );

    /* 10. Auto-Update Connecting */
    render_update_status(
        "ui_dialog_autoupdate_connecting.png",
        "Checking for Updates",
        "Connecting to GitHub Releases API (api.github.com)...",
        -1, 420, 76
    );

    /* 11. Auto-Update Downloading */
    render_update_status(
        "ui_dialog_autoupdate_downloading.png",
        "Updating ZuPather",
        "Downloading update: 1,482 KB / 3,245 KB  |  2.4 MB/s",
        45, 420, 98
    );

    /* 12. Auto-Update Verifying */
    render_update_status(
        "ui_dialog_autoupdate_verifying.png",
        "Updating ZuPather",
        "Verifying package integrity (CRC-32 & PE Header magic)...",
        -1, 420, 76
    );

    /* 13. Auto-Update Up-to-date (Exact Runtime Strings & Geometry) */
    render_modal_warning(
        "ui_dialog_autoupdate_uptodate.png",
        "Check for Updates",
        "ZuPather is Up to Date",
        "You are running the latest version of ZuPather (v0.5).\nNo newer updates are currently available.",
        480, 2, false, "OK", NULL, false, false, false, false
    );

    /* 14. Auto-Update Success */
    render_modal_warning(
        "ui_dialog_autoupdate_success.png",
        "Software Update - ZuPather",
        "Update Installed Successfully!",
        "ZuPather has been updated to v0.5.\n\nThe application will restart automatically to load the new version.",
        480, 4, false, "Restart Now", NULL, false, false, false, false
    );

    /* 15. Auto-Update Failed Download */
    render_modal_warning(
        "ui_dialog_autoupdate_failed_download.png",
        "Update Download Failed",
        "Download Interrupted",
        "Could not complete update download: Connection timed out while connecting to GitHub Releases.\n\nPlease check your internet connection or try again later.",
        480, 3, false, "OK", NULL, false, false, false, false
    );

    /* 16. Auto-Update Failed Corrupted */
    render_modal_warning(
        "ui_dialog_autoupdate_failed_corrupted.png",
        "Update Extraction Failed",
        "Archive Corrupted",
        "The downloaded update package failed integrity verification (CRC-32 checksum mismatch or corrupted payload).\n\nFor security, the update was discarded and no files were modified.",
        480, 3, false, "OK", NULL, false, false, false, false
    );

    /* 17. Map Manager Modal (100% Clay Flexbox) */
    render_map_manager_dialog("ui_dialog_map_manager.png");

    /* 18. About ZuPather Modal (100% Clay Flexbox) */
    render_about_dialog("ui_dialog_about.png");
    render_shortcuts_dialog("ui_dialog_keyboard_shortcuts.png");

    /* 19. HUD Floating Tools & Guide Panels (Vector Chevrons) */
    render_hud_tools_panels("ui_hud_tools_panels.png");

    /* 20. HUD Clump Mode Guide & Curve Tools Panels */
    render_hud_clump_guide_and_tools("ui_hud_clump_guide_and_tools.png");

    printf("\n=======================================================\n");
    printf(" [SUCCESS] All 20 Dialog & HUD States Captured! \n");
    printf("=======================================================\n");
    return 0;
}
