#include "dialog_modals.h"
#if defined(_WIN32) && !defined(__APPLE__)
#include <wininet.h>
#include <shellapi.h>
#include "compat/windows/win32_tls12_http.h"
#if defined(__has_include)
  #if __has_include(<zlib.h>)
    #include <zlib.h>
    #define HAVE_ZLIB 1
  #endif
#else
  #include <zlib.h>
  #define HAVE_ZLIB 1
#endif
#elif defined(__linux__)
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <errno.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include "level_io.h"
#include "hud_overlay.h"
#include "undo_redo.h"
#include "canvas_render.h"
#include "ui/zupather_clay.h"

/* ========================================================================= */
/* Custom Floating Warning Popup Dialog Box (Rendered right below caret)     */
/* ========================================================================= */
typedef struct {
    char header[128];
    char detail[512];
    char forbidden[512];
    char allow_lbl[32];
    char allowed[512];
    char rules[512];
    HWND hwnd_anchor_edit;
} FloatingWarnData;

static HWND s_hwnd_warn_popup = NULL;
static FloatingWarnData s_warn_popup_data;
static WNDPROC g_orig_canvas_name_proc = NULL;
static WNDPROC g_orig_canvas_title_proc = NULL;

static LRESULT CALLBACK WarnPopupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 9922, 6500, NULL); /* 6.5s auto dismiss */
            return 0;

        case WM_TIMER:
            if (wParam == 9922) {
                KillTimer(hwnd, 9922);
                DestroyWindow(hwnd);
                return 0;
            }
            break;

        case WM_LBUTTONDOWN:
            DestroyWindow(hwnd);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            bool is_dark = (g_current_theme == THEME_DARK);

            COLORREF bg_col        = is_dark ? RGB(36, 18, 20)  : RGB(255, 243, 244);
            COLORREF border_col    = is_dark ? RGB(220, 60, 72) : RGB(215, 45, 58);
            COLORREF title_col     = is_dark ? RGB(255, 120, 130): RGB(175, 20, 30);
            COLORREF detail_col    = is_dark ? RGB(235, 215, 220): RGB(55, 20, 25);
            COLORREF sep_col       = is_dark ? RGB(75, 36, 42)  : RGB(238, 200, 206);
            COLORREF forb_lbl_col  = is_dark ? RGB(255, 95, 105) : RGB(185, 20, 30);
            COLORREF forb_txt_col  = is_dark ? RGB(255, 190, 195): RGB(110, 20, 28);
            COLORREF allow_lbl_col = is_dark ? RGB(70, 215, 135) : RGB(20, 135, 60);
            COLORREF allow_txt_col = is_dark ? RGB(185, 245, 210): RGB(25, 95, 45);
            COLORREF rule_lbl_col  = is_dark ? RGB(180, 185, 195): RGB(85, 90, 100);
            COLORREF rule_txt_col  = is_dark ? RGB(160, 165, 175): RGB(95, 100, 110);

            /* Fill Background */
            HBRUSH bg_br = CreateSolidBrush(bg_col);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            /* Draw Outer Border */
            HPEN border_pen = CreatePen(PS_SOLID, 2, border_col);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);

            SetBkMode(mem_dc, TRANSPARENT);

            /* 1. Badge [ ! ] */
            RECT rc_badge = { 14, 12, 42, 34 };
            HBRUSH badge_br = CreateSolidBrush(border_col);
            HPEN badge_pen = CreatePen(PS_SOLID, 1, border_col);
            old_pen = (HPEN)SelectObject(mem_dc, badge_pen);
            HBRUSH old_b = (HBRUSH)SelectObject(mem_dc, badge_br);
            RoundRect(mem_dc, rc_badge.left, rc_badge.top, rc_badge.right, rc_badge.bottom, 6, 6);
            SelectObject(mem_dc, old_b);
            SelectObject(mem_dc, old_pen);
            DeleteObject(badge_br);
            DeleteObject(badge_pen);

            HFONT hf_bold = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT hf_reg = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT old_f = (HFONT)SelectObject(mem_dc, hf_bold);
            SetTextColor(mem_dc, RGB(255, 255, 255));
            DrawTextA(mem_dc, "!", 1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            /* Close hint [x] in top-right */
            RECT rc_close = { rc.right - 28, 8, rc.right - 8, 28 };
            SetTextColor(mem_dc, rule_lbl_col);
            DrawTextA(mem_dc, "x", 1, &rc_close, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            /* 2. Header Text */
            SetTextColor(mem_dc, title_col);
            RECT rc_title = { 50, 13, rc.right - 32, 33 };
            DrawTextA(mem_dc, s_warn_popup_data.header, -1, &rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* 3. Detail Message */
            SelectObject(mem_dc, hf_reg);
            SetTextColor(mem_dc, detail_col);
            RECT rc_detail_calc = { 14, 38, rc.right - 14, 600 };
            DrawTextA(mem_dc, s_warn_popup_data.detail, -1, &rc_detail_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
            int d_h = rc_detail_calc.bottom - rc_detail_calc.top;
            if (d_h < 18) d_h = 18;
            RECT rc_detail = { 14, 38, rc.right - 14, 38 + d_h };
            DrawTextA(mem_dc, s_warn_popup_data.detail, -1, &rc_detail, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

            /* Separator Line */
            int sep_y = 38 + d_h + 8;
            HPEN sep_pen = CreatePen(PS_SOLID, 1, sep_col);
            old_pen = (HPEN)SelectObject(mem_dc, sep_pen);
            MoveToEx(mem_dc, 14, sep_y, NULL);
            LineTo(mem_dc, rc.right - 14, sep_y);
            SelectObject(mem_dc, old_pen);
            DeleteObject(sep_pen);

            int row_y = sep_y + 8;
            int text_x = 96;

            /* 4. FORBIDDEN row */
            if (s_warn_popup_data.forbidden[0] != '\0') {
                SelectObject(mem_dc, hf_bold);
                SetTextColor(mem_dc, forb_lbl_col);
                RECT rc_f_lbl = { 14, row_y, text_x - 6, row_y + 18 };
                DrawTextA(mem_dc, "FORBIDDEN:", -1, &rc_f_lbl, DT_SINGLELINE | DT_LEFT | DT_TOP);

                SelectObject(mem_dc, hf_reg);
                SetTextColor(mem_dc, forb_txt_col);
                RECT rc_f_calc = { text_x, row_y, rc.right - 14, row_y + 300 };
                DrawTextA(mem_dc, s_warn_popup_data.forbidden, -1, &rc_f_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
                int f_h = rc_f_calc.bottom - rc_f_calc.top;
                if (f_h < 18) f_h = 18;
                RECT rc_f_txt = { text_x, row_y, rc.right - 14, row_y + f_h };
                DrawTextA(mem_dc, s_warn_popup_data.forbidden, -1, &rc_f_txt, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                row_y += f_h + 6;
            }

            /* 5. ALLOWED / STATUS row */
            if (s_warn_popup_data.allowed[0] != '\0') {
                const char *lbl = s_warn_popup_data.allow_lbl[0] ? s_warn_popup_data.allow_lbl : "ALLOWED:";
                SelectObject(mem_dc, hf_bold);
                SetTextColor(mem_dc, allow_lbl_col);
                RECT rc_a_lbl = { 14, row_y, text_x - 6, row_y + 18 };
                DrawTextA(mem_dc, lbl, -1, &rc_a_lbl, DT_SINGLELINE | DT_LEFT | DT_TOP);

                SelectObject(mem_dc, hf_reg);
                SetTextColor(mem_dc, allow_txt_col);
                RECT rc_a_calc = { text_x, row_y, rc.right - 14, row_y + 300 };
                DrawTextA(mem_dc, s_warn_popup_data.allowed, -1, &rc_a_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
                int a_h = rc_a_calc.bottom - rc_a_calc.top;
                if (a_h < 18) a_h = 18;
                RECT rc_a_txt = { text_x, row_y, rc.right - 14, row_y + a_h };
                DrawTextA(mem_dc, s_warn_popup_data.allowed, -1, &rc_a_txt, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                row_y += a_h + 6;
            }

            /* 6. RULES row */
            if (s_warn_popup_data.rules[0] != '\0') {
                SelectObject(mem_dc, hf_bold);
                SetTextColor(mem_dc, rule_lbl_col);
                RECT rc_r_lbl = { 14, row_y, text_x - 6, row_y + 18 };
                DrawTextA(mem_dc, "RULES:", -1, &rc_r_lbl, DT_SINGLELINE | DT_LEFT | DT_TOP);

                SelectObject(mem_dc, hf_reg);
                SetTextColor(mem_dc, rule_txt_col);
                RECT rc_r_calc = { text_x, row_y, rc.right - 14, row_y + 300 };
                DrawTextA(mem_dc, s_warn_popup_data.rules, -1, &rc_r_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
                int r_h = rc_r_calc.bottom - rc_r_calc.top;
                if (r_h < 18) r_h = 18;
                RECT rc_r_txt = { text_x, row_y, rc.right - 14, row_y + r_h };
                DrawTextA(mem_dc, s_warn_popup_data.rules, -1, &rc_r_txt, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);

            SelectObject(mem_dc, old_f);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DESTROY:
            s_hwnd_warn_popup = NULL;
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void hide_edit_warning_popup(void) {
    if (s_hwnd_warn_popup && IsWindow(s_hwnd_warn_popup)) {
        DestroyWindow(s_hwnd_warn_popup);
        s_hwnd_warn_popup = NULL;
    }
}

static void hide_edit_warning_tooltip(void) {
    hide_edit_warning_popup();
}

static void destroy_edit_warning_tooltip(void) {
    hide_edit_warning_popup();
}

static void show_floating_warning_popup_at_point(
    HWND hwnd_parent,
    int screen_x,
    int screen_y,
    const char *header,
    const char *detail,
    const char *forbidden,
    const char *allow_lbl,
    const char *allowed,
    const char *rules
) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_popup_class_registered = false;
    if (!s_popup_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = WarnPopupWndProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherFloatingWarnPopup";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_popup_class_registered = true;
    }

    if (s_hwnd_warn_popup && IsWindow(s_hwnd_warn_popup)) {
        DestroyWindow(s_hwnd_warn_popup);
        s_hwnd_warn_popup = NULL;
    }

    memset(&s_warn_popup_data, 0, sizeof(s_warn_popup_data));
    strncpy(s_warn_popup_data.header, header ? header : "Warning", sizeof(s_warn_popup_data.header) - 1);
    strncpy(s_warn_popup_data.detail, detail ? detail : "", sizeof(s_warn_popup_data.detail) - 1);
    strncpy(s_warn_popup_data.forbidden, forbidden ? forbidden : "", sizeof(s_warn_popup_data.forbidden) - 1);
    strncpy(s_warn_popup_data.allow_lbl, (allow_lbl && allow_lbl[0]) ? allow_lbl : "ALLOWED:", sizeof(s_warn_popup_data.allow_lbl) - 1);
    strncpy(s_warn_popup_data.allowed, allowed ? allowed : "", sizeof(s_warn_popup_data.allowed) - 1);
    strncpy(s_warn_popup_data.rules, rules ? rules : "", sizeof(s_warn_popup_data.rules) - 1);
    s_warn_popup_data.hwnd_anchor_edit = NULL;

    int popup_w = 510;
    int pad_x = 14;
    int text_x = 96;
    int content_w = popup_w - text_x - pad_x;

    /* Measure dynamic heights using screen DC */
    HDC hdc_screen = GetDC(NULL);
    HFONT hf_reg = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(hdc_screen, hf_reg);

    /* Detail height */
    RECT rc_d_calc = { 0, 0, popup_w - 28, 600 };
    DrawTextA(hdc_screen, s_warn_popup_data.detail, -1, &rc_d_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    int d_h = rc_d_calc.bottom - rc_d_calc.top;
    if (d_h < 18) d_h = 18;

    /* FORBIDDEN height */
    int f_h = 0;
    if (s_warn_popup_data.forbidden[0] != '\0') {
        RECT rc_f_calc = { 0, 0, content_w, 600 };
        DrawTextA(hdc_screen, s_warn_popup_data.forbidden, -1, &rc_f_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        f_h = rc_f_calc.bottom - rc_f_calc.top;
        if (f_h < 18) f_h = 18;
    }

    /* ALLOWED / STATUS height */
    int a_h = 0;
    if (s_warn_popup_data.allowed[0] != '\0') {
        RECT rc_a_calc = { 0, 0, content_w, 600 };
        DrawTextA(hdc_screen, s_warn_popup_data.allowed, -1, &rc_a_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        a_h = rc_a_calc.bottom - rc_a_calc.top;
        if (a_h < 18) a_h = 18;
    }

    /* RULES height */
    int r_h = 0;
    if (s_warn_popup_data.rules[0] != '\0') {
        RECT rc_r_calc = { 0, 0, content_w, 600 };
        DrawTextA(hdc_screen, s_warn_popup_data.rules, -1, &rc_r_calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        r_h = rc_r_calc.bottom - rc_r_calc.top;
        if (r_h < 18) r_h = 18;
    }

    SelectObject(hdc_screen, old_f);
    ReleaseDC(NULL, hdc_screen);

    int sep_y = 38 + d_h + 8;
    int cur_y = sep_y + 8;
    if (f_h > 0) cur_y += f_h + 6;
    if (a_h > 0) cur_y += a_h + 6;
    if (r_h > 0) cur_y += r_h + 6;
    int popup_h = cur_y + 8;

    int popup_x = screen_x;
    int popup_y = screen_y;

    /* Clamp inside current monitor work area */
    POINT pt_pt = { screen_x, screen_y };
    HMONITOR hMon = MonitorFromPoint(pt_pt, MONITOR_DEFAULTTONEAREST);
    if (hMon) {
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoA(hMon, &mi)) {
            RECT rc_work = mi.rcWork;
            if (popup_x + popup_w > rc_work.right - 12) {
                popup_x = rc_work.right - popup_w - 12;
            }
            if (popup_x < rc_work.left + 12) {
                popup_x = rc_work.left + 12;
            }
            if (popup_y + popup_h > rc_work.bottom - 12) {
                popup_y = screen_y - popup_h - 6;
                if (popup_y < rc_work.top + 12) {
                    popup_y = rc_work.top + 12;
                }
            }
        }
    }

    s_hwnd_warn_popup = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        "ZuPatherFloatingWarnPopup", "",
        WS_POPUP | WS_VISIBLE,
        popup_x, popup_y, popup_w, popup_h,
        hwnd_parent, NULL, hinst, NULL
    );

    if (s_hwnd_warn_popup) {
        ShowWindow(s_hwnd_warn_popup, SW_SHOWNOACTIVATE);
        UpdateWindow(s_hwnd_warn_popup);
    }
}

void show_edit_warning_popup(
    HWND hwnd_edit,
    const char *header,
    const char *detail,
    const char *forbidden,
    const char *allowed,
    const char *rules
) {
    if (!hwnd_edit || !IsWindow(hwnd_edit)) return;

    RECT rc_edit;
    GetWindowRect(hwnd_edit, &rc_edit);

    POINT pt_caret = {0, 0};
    DWORD sel = (DWORD)SendMessage(hwnd_edit, EM_GETSEL, 0, 0);
    int char_idx = LOWORD(sel);
    LRESULT lpos = SendMessage(hwnd_edit, EM_POSFROMCHAR, (WPARAM)char_idx, 0);
    if (lpos != -1) {
        pt_caret.x = (short)LOWORD(lpos);
        pt_caret.y = (short)HIWORD(lpos);
        ClientToScreen(hwnd_edit, &pt_caret);
    } else {
        pt_caret.x = rc_edit.left + 10;
        pt_caret.y = rc_edit.top;
    }

    int popup_x = pt_caret.x - 20;
    int popup_y = rc_edit.bottom + 4;

    show_floating_warning_popup_at_point(
        GetParent(hwnd_edit),
        popup_x, popup_y,
        header, detail, forbidden, "ALLOWED:", allowed, rules
    );
    if (s_hwnd_warn_popup) {
        s_warn_popup_data.hwnd_anchor_edit = hwnd_edit;
    }
}

static void show_original_map_protected_popup_at_point(HWND parent_hwnd, int x, int y, const char *level_id, const char *level_title) {
    char header[128];
    snprintf(header, sizeof(header), "Original Zuma Deluxe Map Protected");

    char detail[512];
    if (level_title && level_title[0] != '\0') {
        snprintf(detail, sizeof(detail),
            "Map '%s' (%s) is an official original Zuma Deluxe map registered in StageProgression.",
            level_id ? level_id : "", level_title);
    } else {
        snprintf(detail, sizeof(detail),
            "Map '%s' is an official original Zuma Deluxe map registered in StageProgression.",
            level_id ? level_id : "");
    }

    const char *forb = "Renaming, deleting, or modifying official Zuma Deluxe original maps via ZuPather.";
    const char *stat = "Protected Core Game File - Verified in levels.xml <StageProgression>. Integrity enforced.";
    const char *rule = "Original vanilla Zuma Deluxe maps cannot be altered by ZuPather to prevent game crashes and broken stages. If you wish to customize vanilla maps, edit them directly in your Zuma Deluxe installation directory.";

    MessageBeep(MB_ICONWARNING);
    show_floating_warning_popup_at_point(
        parent_hwnd,
        x + 4, y + 4,
        header,
        detail,
        forb,
        "STATUS:",
        stat,
        rule
    );
}

static void show_original_map_protected_dialog(HWND parent_hwnd, const char *level_id, const char *level_title) {
    POINT pt;
    GetCursorPos(&pt);
    show_original_map_protected_popup_at_point(parent_hwnd, pt.x, pt.y, level_id, level_title);
}

static LRESULT CALLBACK CanvasNameEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            HWND parent = GetParent(hwnd);
            if (parent) {
                HWND btn = GetDlgItem(parent, ID_SAVE_BTN_SAVE);
                if (btn) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_SAVE_BTN_SAVE, BN_CLICKED), (LPARAM)btn);
                else if ((btn = GetDlgItem(parent, ID_DLG_BTN_CREATE)) != NULL) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_DLG_BTN_CREATE, BN_CLICKED), (LPARAM)btn);
                else if ((btn = GetDlgItem(parent, ID_RENAME_BTN_OK)) != NULL) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_RENAME_BTN_OK, BN_CLICKED), (LPARAM)btn);
                else if ((btn = GetDlgItem(parent, ID_RENAME_ZUMA_BTN_OK)) != NULL) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_RENAME_ZUMA_BTN_OK, BN_CLICKED), (LPARAM)btn);
                else if ((btn = GetDlgItem(parent, ID_RENAME_EXP_BTN_OK)) != NULL) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_RENAME_EXP_BTN_OK, BN_CLICKED), (LPARAM)btn);
            }
            return 0;
        } else if (wParam == VK_ESCAPE) {
            hide_edit_warning_popup();
            HWND parent = GetParent(hwnd);
            if (parent) PostMessage(parent, WM_CLOSE, 0, 0);
            return 0;
        }
    }

    if (msg == WM_KILLFOCUS) {
        hide_edit_warning_popup();
        return CallWindowProcA(g_orig_canvas_name_proc ? g_orig_canvas_name_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
    }

    if (msg == WM_CHAR) {
        char ch = (char)wParam;
        if (wParam < 32) {
            return CallWindowProcA(g_orig_canvas_name_proc ? g_orig_canvas_name_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
        }

        /* 1. Force uppercase characters to lowercase automatically */
        if (ch >= 'A' && ch <= 'Z') {
            ch = (char)(ch + ('a' - 'A'));
            wParam = (WPARAM)ch;
        }

        DWORD sel = (DWORD)SendMessage(hwnd, EM_GETSEL, 0, 0);
        int start_sel = LOWORD(sel);

        /* 2. Check first character rule: Must start with a lowercase letter (a-z) */
        if (start_sel == 0 && !(ch >= 'a' && ch <= 'z')) {
            MessageBeep(MB_ICONWARNING);
            if (ch >= '0' && ch <= '9') {
                show_edit_warning_popup(
                    hwnd,
                    "Forbidden Start Character: Cannot Start with a Number",
                    "Zuma Deluxe requires Level IDs to start with a letter (a-z).\nStarting with a digit causes Zuma's difficulty parser (atol) to confuse the level with a numerical difficulty index and crash.",
                    "Digits (0-9) as the first character",
                    "Lowercase letters (a-z) only as the first character",
                    "Must start with a-z (cannot start with a number or symbol), max 32 chars."
                );
            } else if (ch == '_' || ch == '-') {
                show_edit_warning_popup(
                    hwnd,
                    "Forbidden Start Character: Cannot Start with Symbol",
                    "Zuma Deluxe requires Level IDs to start with a letter (a-z).\nStarting with an underscore or hyphen causes XML attribute parsing and asset loading errors in Zuma Deluxe.",
                    "Symbols (_ or -) as the first character",
                    "Lowercase letters (a-z) only as the first character",
                    "Must start with a-z (cannot start with a number or symbol), max 32 chars."
                );
            } else {
                goto check_forbidden_chars;
            }
            return 0;
        }

        /* 3. Check Zuma Deluxe valid ID characters: [a-z0-9_-] */
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            char text[128] = {0};
            GetWindowTextA(hwnd, text, sizeof(text));
            int sel_len = HIWORD(sel) - LOWORD(sel);
            if ((int)strlen(text) - sel_len >= 32) {
                MessageBeep(MB_ICONWARNING);
                show_edit_warning_popup(
                    hwnd,
                    "Maximum Level ID Length (32 chars)",
                    "Zuma Deluxe allocates fixed 1024-byte stack buffers for stage parsing. IDs are limited to 32 characters to prevent buffer overflow.",
                    "Character inputs beyond 32 characters are blocked",
                    "Lowercase letters (a-z), digits (0-9), _ (underscore), - (hyphen)",
                    "Must start with a-z (not a number), max 32 chars."
                );
                return 0;
            }
            hide_edit_warning_popup();
            return CallWindowProcA(g_orig_canvas_name_proc ? g_orig_canvas_name_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
        }

check_forbidden_chars:
        /* 4. Forbidden character typed: Block + Show Custom Floating Dialog Box */
        MessageBeep(MB_ICONWARNING);
        char hdr[128];
        const char *desc = "";
        if (ch == ' ') {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: ' ' (Space)");
            desc = "Spaces are not allowed in Level IDs! Zuma Deluxe splits levels by comma without trimming, causing a fatal 'Level not found' crash.";
        } else if (ch == ',') {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: ',' (Comma)");
            desc = "Commas are not allowed! Zuma Deluxe uses commas as stage progression delimiters in levels.xml.";
        } else if (ch == '"' || ch == '\'') {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: Quotes (\" or ')");
            desc = "Quotes are not allowed! They corrupt XML attribute and file parsing in Zuma Deluxe.";
        } else if (ch == '<' || ch == '>' || ch == '&') {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: XML Symbol ('%c')", ch);
            desc = "Angle brackets and ampersands are not allowed! They break XML tags and entities in levels.xml.";
        } else if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '|' || ch == '.') {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: Filesystem Symbol ('%c')", ch);
            desc = "Filesystem symbols (/ \\ : * ? | .) are not allowed in folder and file names on Windows.";
        } else {
            snprintf(hdr, sizeof(hdr), "Forbidden Character: '%c'", ch);
            desc = "Special punctuation and symbols are not supported in Zuma Deluxe level IDs.";
        }

        show_edit_warning_popup(
            hwnd,
            hdr,
            desc,
            "Space, Comma (,), Quotes (\", '), / \\ : * ? < > | & . ! @ # $ % ^ + = [ ] { } ; ` ~",
            "Lowercase letters (a-z), digits (0-9), underscore (_), and hyphen (-)",
            "Must start with a-z (cannot start with a number), max 32 chars."
        );
        return 0;
    }

    if (msg == WM_PASTE) {
        if (OpenClipboard(hwnd)) {
            HANDLE hData = GetClipboardData(CF_TEXT);
            if (hData) {
                char *clip_text = (char*)GlobalLock(hData);
                if (clip_text) {
                    char clean[64] = {0};
                    int dst = 0;
                    bool modified = false;
                    DWORD sel = (DWORD)SendMessage(hwnd, EM_GETSEL, 0, 0);
                    int start_sel = LOWORD(sel);

                    for (int s = 0; clip_text[s] && dst < 32; ++s) {
                        char c = clip_text[s];
                        if (c >= 'A' && c <= 'Z') {
                            c = (char)(c + ('a' - 'A'));
                            modified = true;
                        }
                        if (start_sel == 0 && dst == 0) {
                            if (c >= 'a' && c <= 'z') {
                                clean[dst++] = c;
                            } else {
                                modified = true;
                            }
                        } else {
                            if (c == ' ') {
                                clean[dst++] = '_';
                                modified = true;
                            } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
                                clean[dst++] = c;
                            } else {
                                modified = true;
                            }
                        }
                    }
                    GlobalUnlock(hData);
                    CloseClipboard();

                    if (clean[0] != '\0') {
                        SendMessageA(hwnd, EM_REPLACESEL, TRUE, (LPARAM)clean);
                    }
                    if (modified) {
                        MessageBeep(MB_ICONINFORMATION);
                        show_edit_warning_popup(
                            hwnd,
                            "Pasted Level ID Sanitized",
                            "Pasted text was automatically converted to lowercase and cleaned for Zuma Deluxe compatibility.",
                            "Spaces, commas, quotes, and invalid symbols were cleaned",
                            "Must start with a-z; allowed: [a-z0-9_-]",
                            "Max 32 characters limit."
                        );
                    }
                    return 0;
                }
            }
            CloseClipboard();
        }
    }

    return CallWindowProcA(g_orig_canvas_name_proc ? g_orig_canvas_name_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK CanvasTitleEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            HWND parent = GetParent(hwnd);
            if (parent) {
                HWND btn = GetDlgItem(parent, ID_SAVE_BTN_SAVE);
                if (btn) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_SAVE_BTN_SAVE, BN_CLICKED), (LPARAM)btn);
                else {
                    btn = GetDlgItem(parent, ID_DLG_BTN_CREATE);
                    if (btn) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_DLG_BTN_CREATE, BN_CLICKED), (LPARAM)btn);
                    else {
                        btn = GetDlgItem(parent, ID_RENAME_BTN_OK);
                        if (btn) SendMessage(parent, WM_COMMAND, MAKEWPARAM(ID_RENAME_BTN_OK, BN_CLICKED), (LPARAM)btn);
                    }
                }
            }
            return 0;
        } else if (wParam == VK_ESCAPE) {
            hide_edit_warning_popup();
            HWND parent = GetParent(hwnd);
            if (parent) PostMessage(parent, WM_CLOSE, 0, 0);
            return 0;
        }
    }

    if (msg == WM_KILLFOCUS) {
        hide_edit_warning_popup();
        return CallWindowProcA(g_orig_canvas_title_proc ? g_orig_canvas_title_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
    }

    if (msg == WM_CHAR) {
        char ch = (char)wParam;
        if (wParam < 32) {
            return CallWindowProcA(g_orig_canvas_title_proc ? g_orig_canvas_title_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
        }

        /* Forbidden in Title / dispname:
           1. " (double quote, breaks dispname="..." XML attribute)
           2. < and > (breaks XML tags)
           3. & (breaks XML entity parsing)
        */
        if (ch == '"' || ch == '<' || ch == '>' || ch == '&') {
            MessageBeep(MB_ICONWARNING);
            char hdr[128];
            const char *desc = "";
            if (ch == '"') {
                snprintf(hdr, sizeof(hdr), "Forbidden in Title: '\"' (Double Quote)");
                desc = "Double quotes are forbidden because they prematurely close the dispname=\"...\" XML attribute.";
            } else if (ch == '&') {
                snprintf(hdr, sizeof(hdr), "Forbidden in Title: '&' (Ampersand)");
                desc = "Ampersands are forbidden because they corrupt Zuma Deluxe's XML entity parser.";
            } else {
                snprintf(hdr, sizeof(hdr), "Forbidden in Title: '%c' (Angle Bracket)", ch);
                desc = "Angle brackets ('<' and '>') are forbidden because they break XML tags in levels.xml.";
            }

            show_edit_warning_popup(
                hwnd,
                hdr,
                desc,
                "\" (double quote), < (less than), > (greater than), & (ampersand)",
                "Uppercase & lowercase letters, numbers, spaces, and punctuation (' - . ! , : ( ) /)",
                "Max 64 characters (fits Zuma Deluxe in-game intro banner)."
            );
            return 0;
        }

        /* Length limit: max 64 characters */
        char text[128] = {0};
        GetWindowTextA(hwnd, text, sizeof(text));
        DWORD sel = (DWORD)SendMessage(hwnd, EM_GETSEL, 0, 0);
        int sel_len = HIWORD(sel) - LOWORD(sel);
        if ((int)strlen(text) - sel_len >= 64) {
            MessageBeep(MB_ICONWARNING);
            show_edit_warning_popup(
                hwnd,
                "Maximum Title Length (64 chars)",
                "The in-game level intro banner in Zuma Deluxe fits up to 64 characters.",
                "Character inputs beyond 64 characters are blocked",
                "Uppercase & lowercase letters, numbers, spaces, and punctuation (' - . ! , : ( ) /)",
                "Max 64 characters limit."
            );
            return 0;
        }

        /* All other characters (spaces, uppercase, lowercase, punctuation) are allowed! */
        hide_edit_warning_popup();
        return CallWindowProcA(g_orig_canvas_title_proc ? g_orig_canvas_title_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
    }

    if (msg == WM_PASTE) {
        if (OpenClipboard(hwnd)) {
            HANDLE hData = GetClipboardData(CF_TEXT);
            if (hData) {
                char *clip_text = (char*)GlobalLock(hData);
                if (clip_text) {
                    char clean[128] = {0};
                    int dst = 0;
                    bool modified = false;
                    for (int s = 0; clip_text[s] && dst < 64; ++s) {
                        char c = clip_text[s];
                        if (c == '"' || c == '<' || c == '>' || c == '&' || c == '\r' || c == '\n') {
                            modified = true;
                        } else {
                            clean[dst++] = c;
                        }
                    }
                    GlobalUnlock(hData);
                    CloseClipboard();

                    if (clean[0] != '\0') {
                        SendMessageA(hwnd, EM_REPLACESEL, TRUE, (LPARAM)clean);
                    }
                    if (modified) {
                        MessageBeep(MB_ICONINFORMATION);
                        show_edit_warning_popup(
                            hwnd,
                            "Pasted Title Sanitized",
                            "Pasted text was automatically cleaned of XML breaking symbols.",
                            "Double quotes (\"), angle brackets (< >), and ampersands (&) were removed",
                            "Uppercase & lowercase letters, numbers, spaces, and punctuation",
                            "Max 64 characters limit."
                        );
                    }
                    return 0;
                }
            }
            CloseClipboard();
        }
    }

    return CallWindowProcA(g_orig_canvas_title_proc ? g_orig_canvas_title_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

/* ========================================================================= */
/* New Canvas Modal Dialog (Centered, Themed, Image Auto-detection)          */
/* ========================================================================= */
typedef struct {
    HWND        hwnd_dlg;
    HWND        hwnd_name;
    HWND        hwnd_title;
    HWND        hwnd_w;
    HWND        hwnd_h;
    HWND        hwnd_imgpath;
    HWND        hwnd_btn_browse;
    HWND        hwnd_btn_clear;
    HWND        hwnd_btn_create;
    HWND        hwnd_btn_cancel;
    CanvasImage temp_img;
    bool        has_temp_img;
    char        selected_path[MAX_PATH];
} NewCanvasDlgData;

static NewCanvasDlgData *g_dlg_data = NULL;
static WNDPROC g_orig_imgpath_edit_proc = NULL;

static LRESULT CALLBACK ImgPathEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SETFOCUS: {
            LRESULT res = CallWindowProcA(g_orig_imgpath_edit_proc, hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, NULL, TRUE);
            return res;
        }

        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(g_orig_imgpath_edit_proc, hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, NULL, TRUE);
            return res;
        }

        case WM_PAINT: {
            LRESULT res = CallWindowProcA(g_orig_imgpath_edit_proc, hwnd, msg, wParam, lParam);
            int len = GetWindowTextLengthA(hwnd);
            if (len == 0) {
                bool is_active = (GetFocus() == hwnd);
                if (!is_active) {
                    HDC hdc = wParam ? (HDC)wParam : GetDC(hwnd);
                    if (hdc) {
                        RECT rc;
                        GetClientRect(hwnd, &rc);
                        rc.left += 7;
                        SetBkMode(hdc, TRANSPARENT);
                        COLORREF placeholder_col = (g_current_theme == THEME_DARK)
                            ? RGB(130, 138, 150)
                            : RGB(150, 155, 165);
                        SetTextColor(hdc, placeholder_col);
                        SelectObject(hdc, g_font_primary_regular);
                        DrawTextA(hdc, "No image selected", -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
                        if (!wParam) ReleaseDC(hwnd, hdc);
                    }
                }
            }
            return res;
        }
    }
    return CallWindowProcA(g_orig_imgpath_edit_proc, hwnd, msg, wParam, lParam);
}

static void sanitize_canvas_names_from_image(
    const char *raw_display_name,
    char *out_safe_name, size_t max_name,
    char *out_safe_title, size_t max_title,
    bool *out_violation_found,
    char *out_folder_issues, size_t max_folder_iss,
    char *out_title_issues, size_t max_title_iss
) {
    if (!raw_display_name || raw_display_name[0] == '\0') {
        raw_display_name = "level1";
    }

    /* 1. Folder / Level ID Sanitization */
    bool name_has_forbidden = false;
    bool name_starts_with_num = false;
    bool name_too_long = false;

    char raw_trimmed[128] = {0};
    strncpy(raw_trimmed, raw_display_name, sizeof(raw_trimmed) - 1);

    if (raw_trimmed[0] >= '0' && raw_trimmed[0] <= '9') {
        name_starts_with_num = true;
    }

    char temp_name[128] = {0};
    int dst_n = 0;
    if (name_starts_with_num) {
        strcpy(temp_name, "lvl_");
        dst_n = 4;
    }

    for (const char *p = raw_trimmed; *p && dst_n < 120; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') {
            name_has_forbidden = true;
            temp_name[dst_n++] = (char)(c + ('a' - 'A'));
        } else if (c == ' ') {
            name_has_forbidden = true;
            temp_name[dst_n++] = '_';
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            temp_name[dst_n++] = c;
        } else {
            name_has_forbidden = true;
            temp_name[dst_n++] = '_';
        }
    }
    temp_name[dst_n] = '\0';

    /* Collapse consecutive underscores */
    char collapsed_name[128] = {0};
    int cd = 0;
    bool prev_us = false;
    for (int i = 0; temp_name[i]; ++i) {
        if (temp_name[i] == '_') {
            if (!prev_us) {
                collapsed_name[cd++] = '_';
                prev_us = true;
            }
        } else {
            collapsed_name[cd++] = temp_name[i];
            prev_us = false;
        }
    }
    collapsed_name[cd] = '\0';

    /* Trim leading and trailing underscores */
    char *sn = collapsed_name;
    while (*sn == '_' && !name_starts_with_num) sn++;
    char *en = sn + strlen(sn);
    while (en > sn && *(en - 1) == '_') {
        en--;
        *en = '\0';
    }

    bool name_was_reserved = false;
    if (*sn == '\0') {
        strncpy(out_safe_name, "level1", max_name - 1);
        out_safe_name[max_name - 1] = '\0';
    } else {
        if (strlen(sn) > 32) {
            name_too_long = true;
            sn[32] = '\0';
        }
        strncpy(out_safe_name, sn, max_name - 1);
        out_safe_name[max_name - 1] = '\0';
    }
    if (is_forbidden_zuma_level_id(out_safe_name)) {
        name_was_reserved = true;
        strncpy(out_safe_name, "untitled_map", max_name - 1);
        out_safe_name[max_name - 1] = '\0';
    }

    /* 2. Level Title Sanitization */
    bool title_has_forbidden = false;
    bool title_too_long = false;

    char temp_title[128] = {0};
    int dst_t = 0;
    for (const char *p = raw_display_name; *p && dst_t < 120; ++p) {
        char c = *p;
        if (c == '"') {
            title_has_forbidden = true;
            temp_title[dst_t++] = '\'';
        } else if (c == '<' || c == '>') {
            title_has_forbidden = true;
            temp_title[dst_t++] = ' ';
        } else if (c == '&') {
            title_has_forbidden = true;
            temp_title[dst_t++] = ' ';
        } else if (c == '\r' || c == '\n' || c == '\t') {
            title_has_forbidden = true;
            temp_title[dst_t++] = ' ';
        } else {
            temp_title[dst_t++] = c;
        }
    }
    temp_title[dst_t] = '\0';

    /* Collapse consecutive spaces */
    char collapsed_title[128] = {0};
    int ctd = 0;
    bool prev_sp = false;
    for (int i = 0; temp_title[i]; ++i) {
        if (temp_title[i] == ' ') {
            if (!prev_sp) {
                collapsed_title[ctd++] = ' ';
                prev_sp = true;
            }
        } else {
            collapsed_title[ctd++] = temp_title[i];
            prev_sp = false;
        }
    }
    collapsed_title[ctd] = '\0';

    char *st = collapsed_title;
    while (*st == ' ') st++;
    char *et = st + strlen(st);
    while (et > st && *(et - 1) == ' ') {
        et--;
        *et = '\0';
    }

    if (*st == '\0') {
        strncpy(out_safe_title, out_safe_name, max_title - 1);
        out_safe_title[max_title - 1] = '\0';
    } else {
        if (strlen(st) > 64) {
            title_too_long = true;
            st[64] = '\0';
        }
        strncpy(out_safe_title, st, max_title - 1);
        out_safe_title[max_title - 1] = '\0';
    }

    /* 3. Build Issue Notes */
    if (out_folder_issues) {
        out_folder_issues[0] = '\0';
        if (name_starts_with_num) {
            strncat(out_folder_issues, "  - Started with a number (automatically prefixed with 'lvl_').\n", max_folder_iss - strlen(out_folder_issues) - 1);
        }
        if (name_has_forbidden) {
            strncat(out_folder_issues, "  - Contained uppercase, spaces, or special symbols (converted to lowercase / underscores).\n", max_folder_iss - strlen(out_folder_issues) - 1);
        }
        if (name_too_long) {
            strncat(out_folder_issues, "  - Exceeded 32-character limit (truncated to 32 characters).\n", max_folder_iss - strlen(out_folder_issues) - 1);
        }
        if (name_was_reserved) {
            strncat(out_folder_issues, "  - Matched a reserved Zuma Deluxe / ZuPather system ID (renamed to 'untitled_map').\n", max_folder_iss - strlen(out_folder_issues) - 1);
        }
        if (out_folder_issues[0] == '\0') {
            strncat(out_folder_issues, "  - Valid.\n", max_folder_iss - strlen(out_folder_issues) - 1);
        }
    }

    if (out_title_issues) {
        out_title_issues[0] = '\0';
        if (title_has_forbidden) {
            strncat(out_title_issues, "  - Contained forbidden XML characters (\", <, >, &) (filtered to safe characters).\n", max_title_iss - strlen(out_title_issues) - 1);
        }
        if (title_too_long) {
            strncat(out_title_issues, "  - Exceeded 64-character limit (truncated to 64 characters).\n", max_title_iss - strlen(out_title_issues) - 1);
        }
        if (out_title_issues[0] == '\0') {
            strncat(out_title_issues, "  - Valid.\n", max_title_iss - strlen(out_title_issues) - 1);
        }
    }

    bool has_viol = name_starts_with_num || name_has_forbidden || name_too_long || name_was_reserved || title_has_forbidden || title_too_long;
    if (out_violation_found) *out_violation_found = has_viol;
}

static void show_reserved_level_id_warning(HWND hwnd, HWND focus_hwnd, const char *bad_name) {
    char body[768];
    snprintf(body, sizeof(body),
        "The name '%s' is a reserved Zuma Deluxe / ZuPather / system identifier and cannot be used as a Canvas or Level ID.\n\n"
        "Reserved names include:\n"
        "- Thumbnail caches: cached_thumbnails, perm_thumbnails, zupather_thumbnails (and singular forms)\n"
        "- Game directories: levels, images, imagescustomres, properties, sounds, music, fonts, canvas\n"
        "- Engine keywords: random, none, sequence, default, null, bak\n"
        "- OS device names: con, prn, aux, nul, com1..9, lpt1..9\n\n"
        "Please choose a unique level name.",
        (bad_name && bad_name[0]) ? bad_name : "");
    show_themed_notice_dialog(hwnd, "Reserved ID Prohibited - ZuPather", "Reserved Canvas / Level ID", body, 560, 350);
    if (focus_hwnd) SetFocus(focus_hwnd);
}

static LRESULT CALLBACK NewCanvasModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, bg_brush);
            DeleteObject(bg_brush);

            /* Outer subtle border */
            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, border_pen);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, rc.right, rc.bottom);

            /* Title Header */
            ZupatherClayNewCanvasLayout clay;
            zupather_clay_layout_new_canvas(rc.right, &clay);

            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, th->text_primary);
            SelectObject(hdc, g_font_primary_bold);
            DrawTextA(hdc, "New Canvas Setup", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SetTextColor(hdc, th->text_secondary);
            SelectObject(hdc, g_font_primary_regular);
            DrawTextA(hdc, "Configure canvas size or auto-detect from reference image", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            /* Field Labels */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);

            DrawTextA(hdc, "Canvas Name (Folder):", -1, &clay.rc_lbl_name, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
            DrawTextA(hdc, "Canvas Title (dispname):", -1, &clay.rc_lbl_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
            DrawTextA(hdc, "Dimensions (Width x Height in px):", -1, &clay.rc_lbl_dim, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SelectObject(hdc, g_font_mono_bold);
            DrawTextA(hdc, "x", -1, &clay.rc_lbl_x, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            SelectObject(hdc, g_font_primary_bold);
            DrawTextA(hdc, "Reference Image (PNG, JPG, BMP, WebP) - Optional:", -1, &clay.rc_lbl_img, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SelectObject(hdc, old_pen);
            DeleteObject(border_pen);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc_ctl = (HDC)wParam;
            HWND hwnd_ctl = (HWND)lParam;
            if (g_dlg_data && (hwnd_ctl == g_dlg_data->hwnd_name || hwnd_ctl == g_dlg_data->hwnd_title ||
                               hwnd_ctl == g_dlg_data->hwnd_w || hwnd_ctl == g_dlg_data->hwnd_h ||
                               hwnd_ctl == g_dlg_data->hwnd_imgpath)) {
                COLORREF edit_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
                SetTextColor(hdc_ctl, th->text_primary);
                SetBkColor(hdc_ctl, edit_bg);
                static HBRUSH s_edit_br_light = NULL;
                static HBRUSH s_edit_br_dark = NULL;
                if (!s_edit_br_light) s_edit_br_light = CreateSolidBrush(RGB(255, 255, 255));
                if (!s_edit_br_dark)  s_edit_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_br_dark : s_edit_br_light);
            }
            break;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_create = (dis->CtlID == ID_DLG_BTN_CREATE);

                COLORREF bg_color = is_create ? (is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue)
                                              : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_create ? th->text_accent_blue : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_create ? ((g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255)) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_create ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!g_dlg_data) break;

            if (cmd == ID_DLG_BTN_BROWSE) {
                OPENFILENAMEA ofn;
                char filepath[MAX_PATH] = {0};
                memset(&ofn, 0, sizeof(ofn));
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner   = hwnd;
                ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
                ofn.lpstrFile   = filepath;
                ofn.nMaxFile    = sizeof(filepath);
                ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

                if (GetOpenFileNameA(&ofn)) {
                    CanvasImage temp;
                    if (image_load_from_file(filepath, &temp)) {
                        if (g_dlg_data->has_temp_img) {
                            image_free(&g_dlg_data->temp_img);
                        }
                        g_dlg_data->temp_img = temp;
                        g_dlg_data->has_temp_img = true;
                        strncpy(g_dlg_data->selected_path, filepath, sizeof(g_dlg_data->selected_path) - 1);

                        /* Auto-fill Name & Title with Zuma Deluxe sanitization and single warning */
                        char safe_name[64] = {0};
                        char safe_title[128] = {0};
                        bool has_violations = false;
                        char folder_issues[512] = {0};
                        char title_issues[512] = {0};

                        sanitize_canvas_names_from_image(
                            temp.display_name,
                            safe_name, sizeof(safe_name),
                            safe_title, sizeof(safe_title),
                            &has_violations,
                            folder_issues, sizeof(folder_issues),
                            title_issues, sizeof(title_issues)
                        );

                        SetWindowTextA(g_dlg_data->hwnd_name, safe_name);
                        SetWindowTextA(g_dlg_data->hwnd_title, safe_title);

                        char buf_dim[32];
                        snprintf(buf_dim, sizeof(buf_dim), "%d", temp.width);
                        SetWindowTextA(g_dlg_data->hwnd_w, buf_dim);
                        snprintf(buf_dim, sizeof(buf_dim), "%d", temp.height);
                        SetWindowTextA(g_dlg_data->hwnd_h, buf_dim);

                        SetWindowTextA(g_dlg_data->hwnd_imgpath, temp.filename);
                        InvalidateRect(g_dlg_data->hwnd_imgpath, NULL, TRUE);

                        if (has_violations) {
                            char body[1536];
                            snprintf(body, sizeof(body),
                                "The selected image filename contains formatting or characters that do not conform to Zuma Deluxe rules:\n\n"
                                "1. Canvas Folder / Level ID:\n%s\n"
                                "2. Level Title:\n%s\n"
                                "To ensure your project is valid and typing is not blocked, both names have been automatically modified and sanitized by the system:\n"
                                "- Folder Name: %s\n"
                                "- Level Title: %s",
                                folder_issues, title_issues, safe_name, safe_title
                            );
                            show_themed_notice_dialog(hwnd, "Canvas Name Sanitization Notice", "Image Filename Sanitized for Zuma Compatibility", body, 600, 440);
                        }

                        if (temp.is_video) {
                            show_video_load_warning(hwnd);
                        } else {
                            char ext[16] = {0};
                            image_get_extension(temp.filepath, ext, sizeof(ext));
                            if (_stricmp(ext, "webp") == 0) {
                                show_webp_patch_warning(hwnd);
                            }
                        }
                    } else {
                        show_themed_notice_dialog(hwnd, "Media Load Error", "Failed to Load Media", "Failed to load selected media format.", 460, 240);
                    }
                }
            } else if (cmd == ID_DLG_BTN_CLEAR_IMG) {
                if (g_dlg_data->has_temp_img) {
                    image_free(&g_dlg_data->temp_img);
                    g_dlg_data->has_temp_img = false;
                }
                g_dlg_data->selected_path[0] = '\0';
                SetWindowTextA(g_dlg_data->hwnd_imgpath, "");
                InvalidateRect(g_dlg_data->hwnd_imgpath, NULL, TRUE);
            } else if (cmd == ID_DLG_BTN_CREATE) {
                char raw_name[128] = {0};
                char raw_title[128] = {0};
                char w_buf[32] = {0};
                char h_buf[32] = {0};

                GetWindowTextA(g_dlg_data->hwnd_name, raw_name, sizeof(raw_name));
                GetWindowTextA(g_dlg_data->hwnd_title, raw_title, sizeof(raw_title));
                GetWindowTextA(g_dlg_data->hwnd_w, w_buf, sizeof(w_buf));
                GetWindowTextA(g_dlg_data->hwnd_h, h_buf, sizeof(h_buf));

                int nw = atoi(w_buf);
                int nh = atoi(h_buf);
                if (nw <= 0) nw = DEFAULT_CANVAS_WIDTH;
                if (nh <= 0) nh = DEFAULT_CANVAS_HEIGHT;

                /* Trim whitespace for name */
                char *s_name = raw_name;
                while (*s_name == ' ' || *s_name == '\t' || *s_name == '\r' || *s_name == '\n') s_name++;
                char *e_name = s_name + strlen(s_name);
                while (e_name > s_name && (*(e_name - 1) == ' ' || *(e_name - 1) == '\t' || *(e_name - 1) == '\r' || *(e_name - 1) == '\n')) e_name--;
                *e_name = '\0';

                if (*s_name == '\0') {
                    show_themed_notice_dialog(hwnd, "Validation Error", "Invalid Canvas Name",
                        "Canvas Name (Folder / Level ID) cannot be empty.\nPlease enter a valid name using lowercase letters (a-z), numbers, '_' or '-'.", 480, 250);
                    SetFocus(g_dlg_data->hwnd_name);
                    break;
                }

                if (*s_name >= '0' && *s_name <= '9') {
                    show_themed_notice_dialog(hwnd, "Zuma Deluxe Warning", "Level Name Cannot Start with a Number",
                        "Zuma Deluxe level IDs must start with a letter (a-z), not a number.\n\n"
                        "Starting with a number causes Zuma's difficulty parser (atol) to confuse the level with a numerical difficulty index and crash.\n\n"
                        "Please prefix your level name with letters (e.g. 'lvl_' or 'stage_').", 540, 310);
                    SetFocus(g_dlg_data->hwnd_name);
                    break;
                }

                if (is_forbidden_zuma_level_id(s_name)) {
                    show_reserved_level_id_warning(hwnd, g_dlg_data->hwnd_name, s_name);
                    break;
                }

                char name_buf[128] = {0};
                strncpy(name_buf, s_name, sizeof(name_buf) - 1);

                /* Trim whitespace for title */
                char *s_title = raw_title;
                while (*s_title == ' ' || *s_title == '\t' || *s_title == '\r' || *s_title == '\n') s_title++;
                char *e_title = s_title + strlen(s_title);
                while (e_title > s_title && (*(e_title - 1) == ' ' || *(e_title - 1) == '\t' || *(e_title - 1) == '\r' || *(e_title - 1) == '\n')) e_title--;
                *e_title = '\0';

                char title_buf[128] = {0};
                if (*s_title != '\0') {
                    strncpy(title_buf, s_title, sizeof(title_buf) - 1);
                } else {
                    strncpy(title_buf, name_buf, sizeof(title_buf) - 1);
                }

                /* Apply new canvas */
                g_has_canvas = true;
                g_level_difficulty = LEVEL_DIFF_MEDIUM;
                reset_map_and_dev_attributes();
                strncpy(g_canvas_name, name_buf, sizeof(g_canvas_name) - 1);
                sync_canvas_title_everywhere(title_buf, NULL);
                sync_all_map_attr_edits_from_state();
                g_has_frog = true;
                g_frog_gx = nw / 2;
                g_frog_gy = nh / 2;
                g_placing_frog = false;
                g_frog_hovered = false;
                load_frog_sprite();
                set_canvas_size(g_hwnd_main, nw, nh);
                zupather_reset_all_subpixel_state();

                /* Reset vector curve paths */
                for (int p = 0; p < g_path_count; ++p) {
                    bezier_path_free(&g_paths[p]);
                }
                g_path_count = 0;
                g_active_path_idx = -1;
                g_mode_curve = false;
                if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);

                /* Reset coins, cutouts, sprites, and background alphas */
                g_treasure_point_count = 0;
                g_placing_coin = false;
                g_hovered_coin_idx = -1;
                if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);

                for (int i = 0; i < g_bg_alpha_count; ++i) free_bgalpha(&g_bg_alphas[i]);
                g_bg_alpha_count = 0;
                g_placing_bgalpha = false;
                g_placing_bgalpha_vector = false;
                g_hovered_bgalpha_idx = -1;

                for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
                g_cutout_count = 0;
                g_placing_cutout = false;
                g_hovered_cutout_idx = -1;

                for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
                g_sprite_count = 0;
                g_placing_sprite = false;
                g_hovered_sprite_idx = -1;
                if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);

                g_canvas_folder[0] = '\0';

                if (g_has_bg_image) {
                    image_free(&g_canvas_img);
                    g_has_bg_image = false;
                }

                if (g_dlg_data->has_temp_img) {
                    g_canvas_img = g_dlg_data->temp_img;
                    g_has_bg_image = true;
                    memset(&g_dlg_data->temp_img, 0, sizeof(CanvasImage));
                    g_dlg_data->has_temp_img = false;
                }

                /* Update main window title */
                update_window_title();

                zoom_to_fit(g_hwnd_main);
                undo_reset();
                undo_ensure_baseline();
                undo_mark_dirty();
                if (g_hwnd_main && IsWindow(g_hwnd_main)) {
                    undo_redo_update_menu(g_hwnd_main);
                    create_main_menu(g_hwnd_main);
                }
                DestroyWindow(hwnd);
            } else if (cmd == ID_DLG_BTN_CANCEL) {
                DestroyWindow(hwnd);
            }
            break;
        }

        case WM_TIMER:
            if (wParam == 9921) {
                KillTimer(hwnd, 9921);
                hide_edit_warning_tooltip();
                return 0;
            }
            break;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY: {
            destroy_edit_warning_tooltip();
            if (g_active_modal_dlg == hwnd) g_active_modal_dlg = NULL;
            if (g_dlg_data) {
                if (g_dlg_data->has_temp_img) {
                    image_free(&g_dlg_data->temp_img);
                }
                free(g_dlg_data);
                g_dlg_data = NULL;
            }
            EnableWindow(g_hwnd_main, TRUE);
            SetFocus(g_hwnd_main);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_new_canvas_dialog(HWND parent_hwnd) {
    if (g_dlg_data) {
        SetFocus(g_dlg_data->hwnd_dlg);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = NewCanvasModalProc;
    wc.hInstance     = hinst;
    wc.lpszClassName = "ZuPatherNewCanvasModal";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    ZupatherClayNewCanvasLayout clay;
    zupather_clay_layout_new_canvas(460, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent;
    GetWindowRect(parent_hwnd, &rc_parent);
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    g_dlg_data = (NewCanvasDlgData*)calloc(1, sizeof(NewCanvasDlgData));

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherNewCanvasModal", "New Canvas Setup",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    g_dlg_data->hwnd_dlg = hwnd_dlg;
    EnableWindow(parent_hwnd, FALSE);

    /* Canvas Name Edit (forced lowercase, no space default) */
    char init_canvas_name[128] = "level1";
    if (g_has_canvas && g_canvas_name[0]) {
        strncpy(init_canvas_name, g_canvas_name, sizeof(init_canvas_name) - 1);
        for (char *p = init_canvas_name; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + ('a' - 'A'));
            else if (*p == ' ') *p = '_';
        }
    }
    g_dlg_data->hwnd_name = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", init_canvas_name,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit_name.left, clay.rc_edit_name.top,
        clay.rc_edit_name.right - clay.rc_edit_name.left,
        clay.rc_edit_name.bottom - clay.rc_edit_name.top,
        hwnd_dlg, (HMENU)ID_DLG_EDIT_NAME, hinst, NULL
    );
    SendMessage(g_dlg_data->hwnd_name, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

    /* Canvas Title Edit */
    const char *init_title = g_has_canvas ? (g_canvas_title[0] ? g_canvas_title : g_canvas_name) : "Level 1";
    g_dlg_data->hwnd_title = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", init_title,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit_title.left, clay.rc_edit_title.top,
        clay.rc_edit_title.right - clay.rc_edit_title.left,
        clay.rc_edit_title.bottom - clay.rc_edit_title.top,
        hwnd_dlg, (HMENU)ID_DLG_EDIT_TITLE, hinst, NULL
    );
    SendMessage(g_dlg_data->hwnd_title, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

    g_orig_canvas_name_proc = (WNDPROC)SetWindowLongPtrA(
        g_dlg_data->hwnd_name, GWLP_WNDPROC, (LONG_PTR)CanvasNameEditSubclassProc
    );
    g_orig_canvas_title_proc = (WNDPROC)SetWindowLongPtrA(
        g_dlg_data->hwnd_title, GWLP_WNDPROC, (LONG_PTR)CanvasTitleEditSubclassProc
    );

    /* Dimensions W x H */
    char buf_w[32], buf_h[32];
    snprintf(buf_w, sizeof(buf_w), "%d", g_has_canvas ? g_canvas_w : DEFAULT_CANVAS_WIDTH);
    snprintf(buf_h, sizeof(buf_h), "%d", g_has_canvas ? g_canvas_h : DEFAULT_CANVAS_HEIGHT);

    g_dlg_data->hwnd_w = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", buf_w,
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER | WS_TABSTOP,
        clay.rc_edit_w.left, clay.rc_edit_w.top,
        clay.rc_edit_w.right - clay.rc_edit_w.left,
        clay.rc_edit_w.bottom - clay.rc_edit_w.top,
        hwnd_dlg, (HMENU)ID_DLG_EDIT_W, hinst, NULL
    );
    g_dlg_data->hwnd_h = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", buf_h,
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_CENTER | WS_TABSTOP,
        clay.rc_edit_h.left, clay.rc_edit_h.top,
        clay.rc_edit_h.right - clay.rc_edit_h.left,
        clay.rc_edit_h.bottom - clay.rc_edit_h.top,
        hwnd_dlg, (HMENU)ID_DLG_EDIT_H, hinst, NULL
    );
    SendMessage(g_dlg_data->hwnd_w, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
    SendMessage(g_dlg_data->hwnd_h, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);

    /* Image Path / Name Display (starts EMPTY; displays 'No image selected' placeholder when inactive) */
    g_dlg_data->hwnd_imgpath = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", "",
        WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
        clay.rc_edit_img.left, clay.rc_edit_img.top,
        clay.rc_edit_img.right - clay.rc_edit_img.left,
        clay.rc_edit_img.bottom - clay.rc_edit_img.top,
        hwnd_dlg, (HMENU)ID_DLG_EDIT_IMGPATH, hinst, NULL
    );
    SendMessage(g_dlg_data->hwnd_imgpath, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
    g_orig_imgpath_edit_proc = (WNDPROC)SetWindowLongPtrA(
        g_dlg_data->hwnd_imgpath, GWLP_WNDPROC, (LONG_PTR)ImgPathEditSubclassProc
    );

    /* Browse & Clear Image Buttons */
    g_dlg_data->hwnd_btn_browse = CreateWindowA(
        "BUTTON", "Browse...", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_browse.left, clay.rc_btn_browse.top,
        clay.rc_btn_browse.right - clay.rc_btn_browse.left,
        clay.rc_btn_browse.bottom - clay.rc_btn_browse.top,
        hwnd_dlg, (HMENU)ID_DLG_BTN_BROWSE, hinst, NULL
    );
    g_dlg_data->hwnd_btn_clear = CreateWindowA(
        "BUTTON", "Clear", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_clear.left, clay.rc_btn_clear.top,
        clay.rc_btn_clear.right - clay.rc_btn_clear.left,
        clay.rc_btn_clear.bottom - clay.rc_btn_clear.top,
        hwnd_dlg, (HMENU)ID_DLG_BTN_CLEAR_IMG, hinst, NULL
    );

    /* Bottom Action Buttons */
    g_dlg_data->hwnd_btn_create = CreateWindowA(
        "BUTTON", "Create Canvas", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_create.left, clay.rc_btn_create.top,
        clay.rc_btn_create.right - clay.rc_btn_create.left,
        clay.rc_btn_create.bottom - clay.rc_btn_create.top,
        hwnd_dlg, (HMENU)ID_DLG_BTN_CREATE, hinst, NULL
    );
    g_dlg_data->hwnd_btn_cancel = CreateWindowA(
        "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
        clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
        clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
        hwnd_dlg, (HMENU)ID_DLG_BTN_CANCEL, hinst, NULL
    );

    SetFocus(g_dlg_data->hwnd_name);
}


/* ========================================================================= */
/* Shared High-Contrast ListBox Row Helper                                   */
/* ========================================================================= */
static void draw_zp_listbox_row_bg(
    HDC hdc,
    const RECT *rc,
    bool is_sel,
    bool is_focused,
    bool is_hovered,
    COLORREF accent_col,
    COLORREF base_bg
) {
    if (!hdc || !rc) return;
    bool is_dark = (g_current_theme == THEME_DARK);

    COLORREF bg_col = base_bg;
    if (is_sel) {
        if (is_focused) {
            bg_col = is_dark ? RGB(36, 92, 168) : RGB(196, 222, 255);
        } else {
            bg_col = is_dark ? RGB(42, 56, 78) : RGB(216, 228, 244);
        }
    } else if (is_hovered) {
        bg_col = is_dark ? RGB(38, 44, 56) : RGB(236, 242, 250);
    }

    HBRUSH bg_br = CreateSolidBrush(bg_col);
    FillRect(hdc, rc, bg_br);
    DeleteObject(bg_br);

    if (is_sel) {
        COLORREF bar_col = accent_col;
        if (!is_focused) {
            int r = (GetRValue(accent_col) + (is_dark ? 70 : 120)) / 2;
            int g = (GetGValue(accent_col) + (is_dark ? 80 : 135)) / 2;
            int b = (GetBValue(accent_col) + (is_dark ? 95 : 155)) / 2;
            bar_col = RGB(r, g, b);
        }

        RECT rc_bar = *rc;
        rc_bar.right = rc_bar.left + 4;
        if (rc_bar.right > rc->right) rc_bar.right = rc->right;
        HBRUSH bar_br = CreateSolidBrush(bar_col);
        FillRect(hdc, &rc_bar, bar_br);
        DeleteObject(bar_br);

        COLORREF frame_col = is_focused
            ? accent_col
            : (is_dark ? RGB(95, 130, 175) : RGB(130, 165, 210));
        HBRUSH fr_br = CreateSolidBrush(frame_col);
        FrameRect(hdc, rc, fr_br);
        DeleteObject(fr_br);
    } else if (is_hovered) {
        COLORREF hov_frame = is_dark ? RGB(65, 78, 98) : RGB(195, 210, 232);
        HBRUSH hov_br = CreateSolidBrush(hov_frame);
        FrameRect(hdc, rc, hov_br);
        DeleteObject(hov_br);
    }
}

/* ========================================================================= */
/* Save Canvas Modal Dialog                                                  */
/* ========================================================================= */
typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_name;
    HWND hwnd_title;
    HWND hwnd_chk_orig;
    HWND hwnd_lbl_orig_ext;
    HWND hwnd_combo_fmt;
    HWND hwnd_combo_diff;
    HWND hwnd_lbl_prog_id;
    LevelDifficulty selected_diff;
    HWND hwnd_btn_save;
    HWND hwnd_btn_cancel;
    HWND hwnd_tooltip;
    bool can_keep_orig;
    bool chk_orig_checked;

    /* Multi-asset support */
    SaveCanvasAssetPlan plan;
    int selected_asset_idx;
    int hovered_asset_idx;
    int asset_scroll_x;
    bool is_dragging_scroll;
    int drag_start_mx;
    int drag_start_scroll_x;
    bool is_hovering_thumb;
} SaveCanvasDlgData;

static SaveCanvasDlgData *g_save_dlg_data = NULL;

void sync_save_dialog_title_if_open(const char *title, HWND sender_hwnd) {
    if (g_save_dlg_data && g_save_dlg_data->hwnd_title && IsWindow(g_save_dlg_data->hwnd_title)) {
        if (sender_hwnd != g_save_dlg_data->hwnd_title) {
            char cur[128] = {0};
            GetWindowTextA(g_save_dlg_data->hwnd_title, cur, sizeof(cur));
            if (strcmp(cur, title ? title : "") != 0) {
                SetWindowTextA(g_save_dlg_data->hwnd_title, title ? title : "");
            }
        }
    }
}

static WNDPROC g_orig_save_chk_proc = NULL;
static WNDPROC g_orig_save_combo_proc = NULL;
static WNDPROC g_orig_save_combo_diff_proc = NULL;
static void format_calc_ram_str(uint64_t bytes, char *out_buf, size_t sz);
static void format_calc_time_str(double sec, char *out_buf, size_t sz);

static bool canvas_has_extravar_features(void) {
    if (g_level_variant_count > 0) return true;
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].when_expr[0] != '\0') return true;
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].when_expr[0] != '\0') return true;
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].when_expr[0] != '\0') return true;
    }
    for (int i = 0; i < g_treasure_point_count; ++i) {
        if (g_treasure_points[i].when_expr[0] != '\0') return true;
    }
    return false;
}

static void sync_save_dlg_asset_controls(HWND hwnd) {
    if (!g_save_dlg_data) return;
    if (g_save_dlg_data->selected_asset_idx < 0 || g_save_dlg_data->selected_asset_idx >= g_save_dlg_data->plan.count) {
        if (g_save_dlg_data->hwnd_chk_orig) ShowWindow(g_save_dlg_data->hwnd_chk_orig, SW_HIDE);
        if (g_save_dlg_data->hwnd_lbl_orig_ext) ShowWindow(g_save_dlg_data->hwnd_lbl_orig_ext, SW_HIDE);
        if (g_save_dlg_data->hwnd_combo_fmt) ShowWindow(g_save_dlg_data->hwnd_combo_fmt, SW_HIDE);
        return;
    }

    SaveCanvasAssetItem *item = &g_save_dlg_data->plan.items[g_save_dlg_data->selected_asset_idx];
    ShowWindow(g_save_dlg_data->hwnd_chk_orig, SW_SHOW);

    /* Keep original format checkbox */
    g_save_dlg_data->can_keep_orig = item->can_keep_orig;
    /* Keep HWND enabled so SaveThemedChkSubclassProc and Tooltip receive hover messages even when uneditable */
    EnableWindow(g_save_dlg_data->hwnd_chk_orig, TRUE);
    CheckDlgButton(hwnd, ID_SAVE_CHK_ORIG, item->keep_orig ? BST_CHECKED : BST_UNCHECKED);
    g_save_dlg_data->chk_orig_checked = item->keep_orig;
    InvalidateRect(g_save_dlg_data->hwnd_chk_orig, NULL, TRUE);

    /* Tooltip trigger logic:
     * ONLY show format not supported warning when checkbox is UNEDITABLE (!item->can_keep_orig).
     * When EDITABLE (item->can_keep_orig == true), the format is fully supported, so DEACTIVATE tooltip. */
    if (g_save_dlg_data->hwnd_tooltip) {
        TOOLINFOA ti;
        memset(&ti, 0, sizeof(ti));
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
        ti.hwnd = g_save_dlg_data->hwnd_dlg;
        ti.uId = (UINT_PTR)g_save_dlg_data->hwnd_chk_orig;

        if (!item->can_keep_orig) {
            ti.lpszText = "Original format is not supported by Zuma Deluxe.\nPlease select an export format (.webp, .png, .jpg, .gif) from the dropdown.";
            SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&ti);
            SendMessage(g_save_dlg_data->hwnd_tooltip, TTM_ACTIVATE, TRUE, 0);
        } else {
            SendMessage(g_save_dlg_data->hwnd_tooltip, TTM_POP, 0, 0);
            SendMessage(g_save_dlg_data->hwnd_tooltip, TTM_ACTIVATE, FALSE, 0);
            ti.lpszText = NULL;
            SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&ti);
        }
    }

    /* Label extension vs ComboBox */
    if (item->keep_orig) {
        ShowWindow(g_save_dlg_data->hwnd_combo_fmt, SW_HIDE);
        EnableWindow(g_save_dlg_data->hwnd_combo_fmt, FALSE);
        ShowWindow(g_save_dlg_data->hwnd_lbl_orig_ext, SW_SHOW);
        char ext_lbl[64];
        snprintf(ext_lbl, sizeof(ext_lbl), "(format: .%s)", item->orig_ext[0] ? item->orig_ext : "png");
        SetWindowTextA(g_save_dlg_data->hwnd_lbl_orig_ext, ext_lbl);
    } else {
        ShowWindow(g_save_dlg_data->hwnd_combo_fmt, SW_SHOW);
        EnableWindow(g_save_dlg_data->hwnd_combo_fmt, TRUE);
        ShowWindow(g_save_dlg_data->hwnd_lbl_orig_ext, SW_HIDE);
        int sel = 1; /* PNG default */
        if (item->selected_format == IMG_EXPORT_WEBP) sel = 0;
        else if (item->selected_format == IMG_EXPORT_PNG) sel = 1;
        else if (item->selected_format == IMG_EXPORT_JPG) sel = 2;
        else if (item->selected_format == IMG_EXPORT_GIF) sel = 3;
        SendMessage(g_save_dlg_data->hwnd_combo_fmt, CB_SETCURSEL, sel, 0);
    }
}

static void draw_dialog_themed_checkbox(HWND hwnd, HDC hdc, bool is_checked, bool is_disabled) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const ThemeColors *th = get_theme();
    bool is_dark = (g_current_theme == THEME_DARK);

    COLORREF bg_col = th->bar_bg;
    COLORREF box_bg = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
    COLORREF box_bd = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
    COLORREF text_col = th->text_primary;
    COLORREF check_col = is_dark ? RGB(97, 175, 239) : RGB(24, 90, 175);

    if (is_disabled) {
        BYTE bg_r = GetRValue(bg_col), bg_g = GetGValue(bg_col), bg_b = GetBValue(bg_col);
        BYTE tx_r = GetRValue(text_col), tx_g = GetGValue(text_col), tx_b = GetBValue(text_col);
        BYTE bd_r = GetRValue(box_bd), bd_g = GetGValue(box_bd), bd_b = GetBValue(box_bd);
        text_col = RGB((tx_r + bg_r) / 2, (tx_g + bg_g) / 2, (tx_b + bg_b) / 2);
        box_bd = RGB((bd_r + bg_r) / 2, (bd_g + bg_g) / 2, (bd_b + bg_b) / 2);
        box_bg = is_dark ? RGB(bg_r + 10, bg_g + 10, bg_b + 10) : RGB(bg_r - 8, bg_g - 8, bg_b - 8);
    }

    HBRUSH bg_br = CreateSolidBrush(bg_col);
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    int box_sz = 13;
    int box_x = 1;
    int box_y = (rc.bottom - rc.top - box_sz) / 2;
    RECT rc_box = { box_x, box_y, box_x + box_sz, box_y + box_sz };

    HBRUSH in_br = CreateSolidBrush(box_bg);
    FillRect(hdc, &rc_box, in_br);
    DeleteObject(in_br);

    HPEN pen = CreatePen(PS_SOLID, 1, box_bd);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc_box.left, rc_box.top, rc_box.right, rc_box.bottom);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    if (is_checked) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, check_col);
        old_pen = (HPEN)SelectObject(hdc, chk_pen);
        MoveToEx(hdc, box_x + 3, box_y + 6, NULL);
        LineTo(hdc, box_x + 5, box_y + 10);
        LineTo(hdc, box_x + 10, box_y + 3);
        SelectObject(hdc, old_pen);
        DeleteObject(chk_pen);
    }

    char text[128] = {0};
    GetWindowTextA(hwnd, text, sizeof(text));
    RECT rc_text = { box_x + box_sz + 6, 0, rc.right, rc.bottom };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text_col);
    HFONT font = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_font = (HFONT)SelectObject(hdc, font);
    DrawTextA(hdc, text, -1, &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(hdc, old_font);
}

static LRESULT CALLBACK SaveThemedChkSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_save_dlg_data) return DefWindowProcA(hwnd, msg, wParam, lParam);
    bool is_disabled = !g_save_dlg_data->can_keep_orig;
    bool *p_chk = &g_save_dlg_data->chk_orig_checked;

    switch (msg) {
        case WM_LBUTTONDOWN:
            if (!is_disabled) {
                SetFocus(hwnd);
                *p_chk = !(*p_chk);
                InvalidateRect(hwnd, NULL, TRUE);
                SendMessage(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
            } else {
                if (g_save_dlg_data && g_save_dlg_data->hwnd_tooltip) {
                    SendMessage(g_save_dlg_data->hwnd_tooltip, TTM_POPUP, 0, 0);
                }
            }
            return 0;

        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            return 0;

        case WM_KEYDOWN:
            if (!is_disabled && wParam == VK_SPACE) {
                *p_chk = !(*p_chk);
                InvalidateRect(hwnd, NULL, TRUE);
                SendMessage(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
                return 0;
            }
            if (is_disabled) return 0;
            break;

        case WM_KEYUP:
        case WM_CHAR:
            if (is_disabled) return 0;
            break;

        case WM_SETCURSOR:
            if (is_disabled) {
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                return TRUE;
            }
            break;

        case BM_SETCHECK:
            *p_chk = (wParam == BST_CHECKED);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;

        case BM_GETCHECK:
            return *p_chk ? BST_CHECKED : BST_UNCHECKED;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            draw_dialog_themed_checkbox(hwnd, hdc, *p_chk, is_disabled);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return CallWindowProcA(g_orig_save_chk_proc ? g_orig_save_chk_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

static WNDPROC g_orig_save_combo_diff_list_proc = NULL;
static int g_last_diff_hover_idx = -1;

static LRESULT CALLBACK SaveComboDiffListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEMOVE) {
        POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
        LRESULT item = CallWindowProcA(g_orig_save_combo_diff_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
        if (HIWORD(item) == 0) { /* 0 means cursor is inside listbox rect */
            int idx = LOWORD(item);
            if (idx != g_last_diff_hover_idx && g_save_dlg_data && g_save_dlg_data->hwnd_tooltip) {
                g_last_diff_hover_idx = idx;
                LevelDifficulty hov_diff = LEVEL_DIFF_MEDIUM;
                if (idx == 0) hov_diff = LEVEL_DIFF_DEV_TEST;
                else if (idx == 1) hov_diff = LEVEL_DIFF_EASY;
                else if (idx == 2) hov_diff = LEVEL_DIFF_MEDIUM;
                else if (idx == 3) hov_diff = LEVEL_DIFF_HARD;
                else if (idx == 4) hov_diff = LEVEL_DIFF_EXTREME;

                TOOLINFOA ti;
                memset(&ti, 0, sizeof(ti));
                ti.cbSize = sizeof(ti);
                ti.hwnd = hwnd;
                ti.uId = (UINT_PTR)hwnd;
                ti.lpszText = (LPSTR)level_difficulty_get_description(hov_diff);
                SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&ti);
            }
        }
    }
    return CallWindowProcA(g_orig_save_combo_diff_list_proc ? g_orig_save_combo_diff_list_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

static bool step_combo_box_wheel(HWND hwnd_combo, WNDPROC orig_proc, int wheel_delta) {
    if (!hwnd_combo || !IsWindowEnabled(hwnd_combo) || !IsWindowVisible(hwnd_combo)) return false;
    if (!orig_proc) orig_proc = DefWindowProcA;
    if (CallWindowProcA(orig_proc, hwnd_combo, CB_GETDROPPEDSTATE, 0, 0) != 0) return false;
    int count = (int)CallWindowProcA(orig_proc, hwnd_combo, CB_GETCOUNT, 0, 0);
    if (count <= 0) return false;
    int sel = (int)CallWindowProcA(orig_proc, hwnd_combo, CB_GETCURSEL, 0, 0);
    int cur = (sel < 0) ? 0 : sel;
    int step = (wheel_delta < 0) ? 1 : -1;
    int next = cur + step;
    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
    if (next != sel) {
        CallWindowProcA(orig_proc, hwnd_combo, CB_SETCURSEL, (WPARAM)next, 0);
        InvalidateRect(hwnd_combo, NULL, TRUE);
        HWND parent = GetParent(hwnd_combo);
        if (parent) {
            SendMessageA(parent, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd_combo), CBN_SELCHANGE), (LPARAM)hwnd_combo);
        }
    }
    return true;
}

static LRESULT CALLBACK SaveThemedComboSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC orig_proc = (g_save_dlg_data && hwnd == g_save_dlg_data->hwnd_combo_diff)
                        ? g_orig_save_combo_diff_proc
                        : g_orig_save_combo_proc;
    if (!orig_proc) orig_proc = DefWindowProcA;

    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            bool is_dark = (g_current_theme == THEME_DARK);

            COLORREF bg_col = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF border_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
            COLORREF text_col = is_dark ? RGB(222, 226, 235) : RGB(32, 36, 44);
            COLORREF arrow_col = is_dark ? RGB(160, 168, 182) : RGB(85, 92, 105);

            HBRUSH bg_br = CreateSolidBrush(bg_col);
            FillRect(hdc, &rc, bg_br);
            DeleteObject(bg_br);

            HPEN pen = CreatePen(PS_SOLID, 1, border_col);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            int btn_w = 20;
            int arrow_cx = rc.right - btn_w / 2 - 2;
            int arrow_cy = (rc.bottom - rc.top) / 2;

            HPEN sep_pen = CreatePen(PS_SOLID, 1, border_col);
            old_pen = (HPEN)SelectObject(hdc, sep_pen);
            MoveToEx(hdc, rc.right - btn_w, rc.top + 3, NULL);
            LineTo(hdc, rc.right - btn_w, rc.bottom - 3);
            SelectObject(hdc, old_pen);
            DeleteObject(sep_pen);

            POINT pts[3];
            pts[0].x = arrow_cx - 4; pts[0].y = arrow_cy - 2;
            pts[1].x = arrow_cx + 4; pts[1].y = arrow_cy - 2;
            pts[2].x = arrow_cx;     pts[2].y = arrow_cy + 2;

            HBRUSH ar_br = CreateSolidBrush(arrow_col);
            HPEN ar_pen = CreatePen(PS_SOLID, 1, arrow_col);
            old_pen = (HPEN)SelectObject(hdc, ar_pen);
            HBRUSH old_br = (HBRUSH)SelectObject(hdc, ar_br);
            Polygon(hdc, pts, 3);
            SelectObject(hdc, old_br);
            SelectObject(hdc, old_pen);
            DeleteObject(ar_br);
            DeleteObject(ar_pen);

            int sel = (int)CallWindowProcA(orig_proc, hwnd, CB_GETCURSEL, 0, 0);
            char text[64] = {0};
            if (sel >= 0) {
                CallWindowProcA(orig_proc, hwnd, CB_GETLBTEXT, sel, (LPARAM)text);
            }

            bool is_dev = (strstr(text, "Dev-Test") != NULL);
            if (is_dev) {
                text_col = is_dark ? RGB(255, 175, 45) : RGB(210, 100, 0);
            }

            RECT rc_text = { rc.left + 8, rc.top, rc.right - btn_w - 4, rc.bottom };
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, text_col);
            HFONT hfont = is_dev ? (g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT))
                                 : (g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
            HFONT old_font = (HFONT)SelectObject(hdc, hfont);
            DrawTextA(hdc, text, -1, &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
            SelectObject(hdc, old_font);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (step_combo_box_wheel(hwnd, orig_proc, GET_WHEEL_DELTA_WPARAM(wParam))) {
                return 0;
            }
            break;
        }

        case WM_ERASEBKGND:
            return 1;
    }
    return CallWindowProcA(orig_proc, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK SaveCanvasModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            /* Double buffering */
            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_brush);
            DeleteObject(bg_brush);

            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);

            ZupatherClaySaveCanvasLayout clay;
            zupather_clay_layout_save_canvas(rc.right, &clay);

            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_bold);
            DrawTextA(mem_dc, "Save Canvas Project", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_TOP);

            if (g_map_is_space) {
                RECT rc_calc = {0, 0, 0, 0};
                DrawTextA(mem_dc, "Save Canvas Project", -1, &rc_calc, DT_CALCRECT | DT_SINGLELINE);
                int badge_x = clay.rc_title.left + (rc_calc.right - rc_calc.left) + 8;
                int badge_y = clay.rc_title.top + 1;
                RECT rc_sp_badge = {badge_x, badge_y, badge_x + 90, badge_y + 18};
                HBRUSH sp_br = CreateSolidBrush(RGB(110, 45, 175));
                HPEN sp_p = CreatePen(PS_SOLID, 1, RGB(145, 75, 220));
                HBRUSH old_sp_br = (HBRUSH)SelectObject(mem_dc, sp_br);
                HPEN old_sp_p = (HPEN)SelectObject(mem_dc, sp_p);
                RoundRect(mem_dc, rc_sp_badge.left, rc_sp_badge.top, rc_sp_badge.right, rc_sp_badge.bottom, 4, 4);
                SelectObject(mem_dc, old_sp_br);
                SelectObject(mem_dc, old_sp_p);
                DeleteObject(sp_br);
                DeleteObject(sp_p);
                SetTextColor(mem_dc, RGB(255, 255, 255));
                SelectObject(mem_dc, g_font_primary_bold);
                DrawTextA(mem_dc, "SPACE ARENA", -1, &rc_sp_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }

            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "Saves canvas folder and settings.xml to ./canvas/<name>/", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_TOP);

            /* Calculate live multi-asset animation RAM budget */
            CanvasAnimationBudgetReport anim_report;
            memset(&anim_report, 0, sizeof(anim_report));
            if (g_save_dlg_data) {
                calculate_canvas_animation_budget(&g_save_dlg_data->plan, &anim_report);
            }

            if (anim_report.count > 0) {
                char ram_str[96];
                char used_str[32];
                format_calc_ram_str(anim_report.total_capped_ram_bytes, used_str, sizeof(used_str));
                snprintf(ram_str, sizeof(ram_str), "Streaming RAM: ~%s", used_str);

                SetTextColor(mem_dc, (g_current_theme == THEME_DARK) ? RGB(80, 200, 120) : RGB(25, 140, 60));
                SelectObject(mem_dc, g_font_primary_bold);
                DrawTextA(mem_dc, ram_str, -1, &clay.rc_ram, DT_SINGLELINE | DT_RIGHT | DT_TOP);
            }

            /* 1. Horizontal Asset Carousel Strip (Between Subtitle and Canvas Name) */
            RECT rc_strip = clay.rc_strip;
            int strip_x = rc_strip.left;
            int strip_y = rc_strip.top;
            int strip_w = rc_strip.right - rc_strip.left;

            COLORREF strip_bg = (g_current_theme == THEME_DARK) ? RGB(24, 28, 36) : RGB(236, 240, 246);
            HBRUSH strip_br = CreateSolidBrush(strip_bg);
            HPEN strip_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HBRUSH old_st_br = (HBRUSH)SelectObject(mem_dc, strip_br);
            HPEN old_st_pen = (HPEN)SelectObject(mem_dc, strip_pen);
            RoundRect(mem_dc, rc_strip.left, rc_strip.top, rc_strip.right, rc_strip.bottom, 6, 6);
            SelectObject(mem_dc, old_st_br);
            SelectObject(mem_dc, old_st_pen);
            DeleteObject(strip_br);
            DeleteObject(strip_pen);

            int total_cards_w = 0;
            if (g_save_dlg_data && g_save_dlg_data->plan.count > 0) {
                int card_w = 84;
                int card_h = 66;
                int card_gap = 6;
                total_cards_w = g_save_dlg_data->plan.count * (card_w + card_gap) - card_gap + 8;

                HRGN clip_rgn = CreateRectRgn(rc_strip.left + 2, rc_strip.top + 2, rc_strip.right - 2, strip_y + 71);
                SelectClipRgn(mem_dc, clip_rgn);

                for (int k = 0; k < g_save_dlg_data->plan.count; ++k) {
                    SaveCanvasAssetItem *item = &g_save_dlg_data->plan.items[k];
                    int card_x = rc_strip.left + 4 + k * (card_w + card_gap) - g_save_dlg_data->asset_scroll_x;
                    int card_y = rc_strip.top + 4;

                    if (card_x + card_w < rc_strip.left || card_x > rc_strip.right) continue;

                    bool is_sel = (k == g_save_dlg_data->selected_asset_idx);
                    bool is_hov = (k == g_save_dlg_data->hovered_asset_idx);

                    COLORREF card_bg = is_sel ? ((g_current_theme == THEME_DARK) ? RGB(36, 68, 116) : RGB(204, 226, 255))
                                              : (is_hov ? ((g_current_theme == THEME_DARK) ? RGB(42, 48, 60) : RGB(236, 242, 250))
                                                        : ((g_current_theme == THEME_DARK) ? RGB(32, 36, 44) : RGB(248, 250, 252)));
                    COLORREF card_bd = is_sel ? th->text_accent_blue : (is_hov ? th->text_secondary : th->bar_border);

                    HBRUSH card_br = CreateSolidBrush(card_bg);
                    HPEN card_pen = CreatePen(PS_SOLID, is_sel ? 2 : 1, card_bd);
                    HBRUSH old_cbr = (HBRUSH)SelectObject(mem_dc, card_br);
                    HPEN old_cpen = (HPEN)SelectObject(mem_dc, card_pen);
                    RoundRect(mem_dc, card_x, card_y, card_x + card_w, card_y + card_h, 4, 4);
                    SelectObject(mem_dc, old_cbr);
                    SelectObject(mem_dc, old_cpen);
                    DeleteObject(card_br);
                    DeleteObject(card_pen);

                    /* Thumbnail preview */
                    int box_x = card_x + 4;
                    int box_y = card_y + 4;
                    int box_w = card_w - 8;
                    int box_h = 36;

                    if (item->img_ref && (item->img_ref->first_frame_hdc || item->img_ref->hdc_mem) && item->width > 0 && item->height > 0) {
                        HDC src_hdc = item->img_ref->first_frame_hdc ? item->img_ref->first_frame_hdc : item->img_ref->hdc_mem;
                        float aspect_src = (float)item->width / (float)item->height;
                        float aspect_box = (float)box_w / (float)box_h;
                        int dw = box_w, dh = box_h;
                        if (aspect_src > aspect_box) {
                            dh = (int)((float)box_w / aspect_src);
                            if (dh < 1) dh = 1;
                        } else {
                            dw = (int)((float)box_h * aspect_src);
                            if (dw < 1) dw = 1;
                        }
                        int dx = box_x + (box_w - dw) / 2;
                        int dy = box_y + (box_h - dh) / 2;

                        SetStretchBltMode(mem_dc, HALFTONE);
                        SetBrushOrgEx(mem_dc, 0, 0, NULL);
                        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                        GdiAlphaBlend(mem_dc, dx, dy, dw, dh, src_hdc, 0, 0, item->width, item->height, bf);
                    } else {
                        RECT rc_ph = {box_x, box_y, box_x + box_w, box_y + box_h};
                        SetTextColor(mem_dc, th->text_dim);
                        SelectObject(mem_dc, g_font_primary_regular);
                        DrawTextA(mem_dc, item->orig_ext, -1, &rc_ph, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                    }

                    /* Format Pill Badge (top-right of thumbnail) - Reflects CURRENT ORIGINAL FILE format */
                    const char *badge_fmt = item->orig_ext[0] ? item->orig_ext : (item->is_video ? "mp4" : "png");
                    char fmt_str[16];
                    snprintf(fmt_str, sizeof(fmt_str), ".%s", badge_fmt);
                    for (char *p = fmt_str; *p; p++) {
                        if (*p >= 'a' && *p <= 'z') *p = (char)(*p - ('a' - 'A'));
                    }

                    /* Dynamically calculate badge width from font metrics so text is never truncated */
                    RECT rc_calc = {0, 0, 0, 0};
                    HFONT badge_font = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                    HFONT old_bf = (HFONT)SelectObject(mem_dc, badge_font);
                    DrawTextA(mem_dc, fmt_str, -1, &rc_calc, DT_CALCRECT | DT_SINGLELINE);
                    int tw = rc_calc.right - rc_calc.left;
                    int bw = tw + 8;
                    if (bw < 28) bw = 28;
                    int bh = 13;
                    int bx = card_x + card_w - bw - 3;
                    int by = card_y + 3;
                    RECT rc_badge = {bx, by, bx + bw, by + bh};

                    COLORREF badge_bg = item->is_video ? RGB(200, 50, 50) : (image_is_zuma_native_ext(badge_fmt) ? RGB(35, 130, 65) : th->text_accent_blue);
                    HBRUSH b_br = CreateSolidBrush(badge_bg);
                    FillRect(mem_dc, &rc_badge, b_br);
                    DeleteObject(b_br);

                    SetBkMode(mem_dc, TRANSPARENT);
                    SetTextColor(mem_dc, RGB(255, 255, 255));
                    DrawTextA(mem_dc, fmt_str, -1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                    SelectObject(mem_dc, old_bf);

                    if (is_sel) {
                        RECT rc_top_bar = {card_x + 4, card_y + 1, card_x + card_w - 4, card_y + 4};
                        HBRUSH sel_bar_br = CreateSolidBrush(th->text_accent_blue);
                        FillRect(mem_dc, &rc_top_bar, sel_bar_br);
                        DeleteObject(sel_bar_br);
                    }

                    /* Card label below thumbnail */
                    RECT rc_lbl = {card_x + 2, card_y + 43, card_x + card_w - 2, card_y + card_h - 2};
                    COLORREF lbl_col = is_sel
                        ? ((g_current_theme == THEME_DARK) ? RGB(255, 255, 255) : RGB(10, 48, 112))
                        : th->text_primary;
                    SetTextColor(mem_dc, lbl_col);
                    SelectObject(mem_dc, is_sel ? g_font_primary_bold : g_font_primary_regular);
                    DrawTextA(mem_dc, item->label, -1, &rc_lbl, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
                }

                SelectClipRgn(mem_dc, NULL);
                DeleteObject(clip_rgn);

                /* Horizontal Drag Scrollbar at the bottom of the strip */
                if (total_cards_w > strip_w) {
                    int track_x = strip_x + 8;
                    int track_y = strip_y + 74;
                    int track_w = strip_w - 16;
                    int track_h = 6;
                    int max_scroll = total_cards_w - strip_w;

                    float view_ratio = (float)strip_w / (float)total_cards_w;
                    int thumb_w = (int)(track_w * view_ratio);
                    if (thumb_w < 36) thumb_w = 36;
                    if (thumb_w > track_w) thumb_w = track_w;
                    int scrollable_track_w = track_w - thumb_w;

                    int thumb_x = track_x;
                    if (max_scroll > 0 && scrollable_track_w > 0) {
                        thumb_x = track_x + (int)((float)g_save_dlg_data->asset_scroll_x / (float)max_scroll * scrollable_track_w);
                    }
                    if (thumb_x < track_x) thumb_x = track_x;
                    if (thumb_x + thumb_w > track_x + track_w) thumb_x = track_x + track_w - thumb_w;

                    bool is_dark = (g_current_theme == THEME_DARK);

                    /* Track colors */
                    COLORREF tr_bg = is_dark ? RGB(16, 20, 26) : RGB(220, 226, 235);
                    COLORREF tr_bd = is_dark ? RGB(38, 44, 54) : RGB(200, 206, 216);

                    /* Thumb colors (Adaptive Dark / Light) */
                    COLORREF th_bg, th_bd;
                    if (g_save_dlg_data->is_dragging_scroll) {
                        th_bg = th->text_accent_blue;
                        th_bd = is_dark ? RGB(160, 210, 255) : RGB(14, 60, 125);
                    } else if (g_save_dlg_data->is_hovering_thumb) {
                        th_bg = is_dark ? RGB(88, 98, 116) : RGB(140, 150, 166);
                        th_bd = is_dark ? RGB(110, 122, 142) : RGB(115, 125, 140);
                    } else {
                        th_bg = is_dark ? RGB(60, 68, 82) : RGB(172, 180, 194);
                        th_bd = is_dark ? RGB(78, 88, 104) : RGB(150, 158, 172);
                    }

                    /* Draw track capsule */
                    HBRUSH tr_br = CreateSolidBrush(tr_bg);
                    HPEN tr_pen = CreatePen(PS_SOLID, 1, tr_bd);
                    SelectObject(mem_dc, tr_br);
                    SelectObject(mem_dc, tr_pen);
                    RoundRect(mem_dc, track_x, track_y, track_x + track_w, track_y + track_h, 4, 4);
                    DeleteObject(tr_br);
                    DeleteObject(tr_pen);

                    /* Draw thumb capsule */
                    HBRUSH th_br = CreateSolidBrush(th_bg);
                    HPEN th_pen = CreatePen(PS_SOLID, 1, th_bd);
                    SelectObject(mem_dc, th_br);
                    SelectObject(mem_dc, th_pen);
                    RoundRect(mem_dc, thumb_x, track_y, thumb_x + thumb_w, track_y + track_h, 4, 4);
                    DeleteObject(th_br);
                    DeleteObject(th_pen);
                }
            } else {
                RECT rc_empty = rc_strip;
                if (g_map_is_space) {
                    COLORREF sp_card_bg = (g_current_theme == THEME_DARK) ? RGB(38, 24, 56) : RGB(244, 236, 252);
                    COLORREF sp_card_bd = (g_current_theme == THEME_DARK) ? RGB(140, 70, 220) : RGB(160, 90, 230);
                    HBRUSH sp_cbr = CreateSolidBrush(sp_card_bg);
                    HPEN sp_cpen = CreatePen(PS_SOLID, 1, sp_card_bd);
                    SelectObject(mem_dc, sp_cbr);
                    SelectObject(mem_dc, sp_cpen);
                    RoundRect(mem_dc, rc_empty.left + 8, rc_empty.top + 6, rc_empty.right - 8, rc_empty.bottom - 6, 6, 6);
                    DeleteObject(sp_cbr);
                    DeleteObject(sp_cpen);

                    RECT rc_sp_title = {rc_empty.left + 16, rc_empty.top + 12, rc_empty.right - 16, rc_empty.top + 28};
                    SetTextColor(mem_dc, (g_current_theme == THEME_DARK) ? RGB(230, 185, 255) : RGB(120, 30, 180));
                    SelectObject(mem_dc, g_font_primary_bold);
                    DrawTextA(mem_dc, "SPACE ARENA (space=\"true\")", -1, &rc_sp_title, DT_SINGLELINE | DT_LEFT | DT_TOP);

                    RECT rc_sp_desc = {rc_empty.left + 16, rc_empty.top + 32, rc_empty.right - 16, rc_empty.bottom - 8};
                    SetTextColor(mem_dc, (g_current_theme == THEME_DARK) ? RGB(200, 180, 220) : RGB(90, 60, 120));
                    SelectObject(mem_dc, g_font_primary_regular);
                    DrawTextA(mem_dc, "Procedural 3D starfield active in Zuma Deluxe.\r\nBackground, cutouts, sprites, and bgcolor are overridden.", -1, &rc_sp_desc, DT_LEFT | DT_WORDBREAK);
                } else {
                    SetTextColor(mem_dc, th->text_dim);
                    SelectObject(mem_dc, g_font_primary_regular);
                    DrawTextA(mem_dc, "No images or overlay assets detected in canvas", -1, &rc_empty, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                }
            }

            /* Detail hover / selected status text below carousel */
            int active_idx = (g_save_dlg_data && g_save_dlg_data->hovered_asset_idx >= 0)
                             ? g_save_dlg_data->hovered_asset_idx
                             : (g_save_dlg_data ? g_save_dlg_data->selected_asset_idx : -1);
            if (g_save_dlg_data && active_idx >= 0 && active_idx < g_save_dlg_data->plan.count) {
                SaveCanvasAssetItem *it = &g_save_dlg_data->plan.items[active_idx];
                char detail_str[384];
                const char *exp_txt = it->keep_orig ? "Keep original format"
                                                    : (it->selected_format == IMG_EXPORT_WEBP ? "Convert to WebP" :
                                                      (it->selected_format == IMG_EXPORT_PNG ? "Convert to PNG" :
                                                      (it->selected_format == IMG_EXPORT_JPG ? "Convert to JPG" : "Convert to GIF")));

                /* Match with anim_report if available */
                const CanvasAnimationAssetStat *matched_st = NULL;
                for (int s = 0; s < anim_report.count; ++s) {
                    if (anim_report.assets[s].plan_index == active_idx) {
                        matched_st = &anim_report.assets[s];
                        break;
                    }
                }

                if (matched_st) {
                    char ram_buf[32], dur_buf[32];
                    format_calc_ram_str(matched_st->capped_ram_bytes, ram_buf, sizeof(ram_buf));
                    format_calc_time_str(matched_st->orig_duration_sec, dur_buf, sizeof(dur_buf));
                    snprintf(detail_str, sizeof(detail_str), "%s (%s) | %dx%d px | %s%s -> %s | Streaming RAM: ~%s (%s, %d fr)",
                             it->label, it->id_name, matched_st->target_w, matched_st->target_h,
                             it->orig_ext, it->is_video ? " (Video)" : "", exp_txt,
                             ram_buf, dur_buf, matched_st->orig_frames);
                } else {
                    snprintf(detail_str, sizeof(detail_str), "%s (%s) | %dx%d px | %s%s -> %s",
                             it->label, it->id_name, it->width, it->height,
                             it->orig_ext, it->is_video ? " (Video)" : "", exp_txt);
                }
                SetTextColor(mem_dc, th->text_secondary);
                SelectObject(mem_dc, g_font_primary_regular);
                DrawTextA(mem_dc, detail_str, -1, &clay.rc_detail, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            }

            /* 2. Canvas Name & Title Form */
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_primary);
            DrawTextA(mem_dc, "Canvas Name (Folder):", -1, &clay.rc_lbl_name, DT_SINGLELINE | DT_LEFT | DT_TOP);
            DrawTextA(mem_dc, "Canvas Title (dispname):", -1, &clay.rc_lbl_title, DT_SINGLELINE | DT_LEFT | DT_TOP);

            SelectObject(mem_dc, g_font_primary_regular);
            SetTextColor(mem_dc, th->text_secondary);
            char info_buf[128];
            snprintf(info_buf, sizeof(info_buf), "Canvas Size: %d x %d px", g_canvas_w, g_canvas_h);
            DrawTextA(mem_dc, info_buf, -1, &clay.rc_dim, DT_SINGLELINE | DT_LEFT | DT_TOP);

            /* 3. Asset Export Options Header */
            if (g_save_dlg_data && g_save_dlg_data->selected_asset_idx >= 0 && g_save_dlg_data->selected_asset_idx < g_save_dlg_data->plan.count) {
                SaveCanvasAssetItem *sel_it = &g_save_dlg_data->plan.items[g_save_dlg_data->selected_asset_idx];
                char opt_hdr[160];
                if (g_map_is_space) {
                    snprintf(opt_hdr, sizeof(opt_hdr), "Export Options: %s (%s) [Overridden by Space]:", sel_it->label, sel_it->id_name);
                } else {
                    snprintf(opt_hdr, sizeof(opt_hdr), "Export Options for %s (%s):", sel_it->label, sel_it->id_name);
                }
                SelectObject(mem_dc, g_font_primary_bold);
                SetTextColor(mem_dc, g_map_is_space ? ((g_current_theme == THEME_DARK) ? RGB(215, 160, 255) : RGB(130, 40, 190)) : th->text_primary);
                DrawTextA(mem_dc, opt_hdr, -1, &clay.rc_lbl_opt, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX | DT_END_ELLIPSIS);
            } else {
                SelectObject(mem_dc, g_font_primary_regular);
                SetTextColor(mem_dc, th->text_dim);
                DrawTextA(mem_dc, "No assets selected to configure.", -1, &clay.rc_lbl_opt, DT_SINGLELINE | DT_LEFT | DT_TOP);
            }

            /* 4. Level Progression & Difficulty Section */
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_primary);
            DrawTextA(mem_dc, "Progression Difficulty:", -1, &clay.rc_lbl_diff, DT_SINGLELINE | DT_LEFT | DT_TOP);
            DrawTextA(mem_dc, "Mapped Zuma Progression:", -1, &clay.rc_lbl_prog, DT_SINGLELINE | DT_LEFT | DT_TOP);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);

            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int mx = LOWORD(lParam);
            int my = HIWORD(lParam);
            RECT rc;
            GetClientRect(hwnd, &rc);
            ZupatherClaySaveCanvasLayout clay_hit;
            zupather_clay_layout_save_canvas(rc.right, &clay_hit);
            int strip_x = clay_hit.rc_strip.left;
            int strip_y = clay_hit.rc_strip.top;
            int strip_w = clay_hit.rc_strip.right - clay_hit.rc_strip.left;

            if (g_save_dlg_data && g_save_dlg_data->plan.count > 0) {
                int card_w = 84;
                int card_gap = 6;
                int total_cards_w = g_save_dlg_data->plan.count * (card_w + card_gap) - card_gap + 8;
                bool has_overflow = (total_cards_w > strip_w);

                /* 1. Check Scrollbar Hit & Drag */
                if (has_overflow) {
                    int track_x = strip_x + 8;
                    int track_y = strip_y + 74;
                    int track_w = strip_w - 16;
                    int track_h = 6;
                    int max_scroll = total_cards_w - strip_w;

                    if (my >= track_y - 4 && my <= track_y + track_h + 4 && mx >= track_x && mx <= track_x + track_w) {
                        float view_ratio = (float)strip_w / (float)total_cards_w;
                        int thumb_w = (int)(track_w * view_ratio);
                        if (thumb_w < 36) thumb_w = 36;
                        if (thumb_w > track_w) thumb_w = track_w;
                        int scrollable_track_w = track_w - thumb_w;

                        int thumb_x = track_x;
                        if (max_scroll > 0 && scrollable_track_w > 0) {
                            thumb_x = track_x + (int)((float)g_save_dlg_data->asset_scroll_x / (float)max_scroll * scrollable_track_w);
                        }
                        if (thumb_x < track_x) thumb_x = track_x;
                        if (thumb_x + thumb_w > track_x + track_w) thumb_x = track_x + track_w - thumb_w;

                        if (mx >= thumb_x && mx <= thumb_x + thumb_w) {
                            /* Clicked directly inside thumb */
                            g_save_dlg_data->is_dragging_scroll = true;
                            g_save_dlg_data->drag_start_mx = mx;
                            g_save_dlg_data->drag_start_scroll_x = g_save_dlg_data->asset_scroll_x;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        } else {
                            /* Clicked on track: jump thumb center to click position */
                            int click_rel = mx - track_x - thumb_w / 2;
                            float pct = (scrollable_track_w > 0) ? ((float)click_rel / (float)scrollable_track_w) : 0.0f;
                            if (pct < 0.0f) pct = 0.0f;
                            if (pct > 1.0f) pct = 1.0f;
                            g_save_dlg_data->asset_scroll_x = (int)(pct * max_scroll);
                            g_save_dlg_data->is_dragging_scroll = true;
                            g_save_dlg_data->drag_start_mx = mx;
                            g_save_dlg_data->drag_start_scroll_x = g_save_dlg_data->asset_scroll_x;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                }

                /* 2. Check Card Selection (inside card area, above scrollbar) */
                if (my >= strip_y && my < strip_y + 72 && mx >= strip_x && mx <= strip_x + strip_w) {
                    int rel_x = mx - strip_x - 4 + g_save_dlg_data->asset_scroll_x;
                    int hit = rel_x / (card_w + card_gap);
                    if (hit >= 0 && hit < g_save_dlg_data->plan.count) {
                        g_save_dlg_data->selected_asset_idx = hit;
                        sync_save_dlg_asset_controls(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
            }
            break;
        }

        case WM_LBUTTONUP: {
            if (g_save_dlg_data && g_save_dlg_data->is_dragging_scroll) {
                g_save_dlg_data->is_dragging_scroll = false;
                g_save_dlg_data->is_hovering_thumb = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        }

        case WM_CAPTURECHANGED: {
            if (g_save_dlg_data && (g_save_dlg_data->is_dragging_scroll || g_save_dlg_data->is_hovering_thumb)) {
                g_save_dlg_data->is_dragging_scroll = false;
                g_save_dlg_data->is_hovering_thumb = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }

        case WM_SETCURSOR: {
            if (g_save_dlg_data) {
                if (g_save_dlg_data->is_dragging_scroll ||
                    (g_save_dlg_data->is_hovering_thumb && (HWND)wParam == hwnd)) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                    return TRUE;
                }
                if ((HWND)wParam != hwnd && g_save_dlg_data->is_hovering_thumb) {
                    g_save_dlg_data->is_hovering_thumb = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            break;
        }

        case WM_MOUSEMOVE: {
            if (g_save_dlg_data && g_save_dlg_data->is_dragging_scroll && !(wParam & MK_LBUTTON)) {
                g_save_dlg_data->is_dragging_scroll = false;
                g_save_dlg_data->is_hovering_thumb = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            int mx = LOWORD(lParam);
            int my = HIWORD(lParam);
            RECT rc;
            GetClientRect(hwnd, &rc);
            ZupatherClaySaveCanvasLayout clay_hit;
            zupather_clay_layout_save_canvas(rc.right, &clay_hit);
            int strip_x = clay_hit.rc_strip.left;
            int strip_y = clay_hit.rc_strip.top;
            int strip_w = clay_hit.rc_strip.right - clay_hit.rc_strip.left;

            if (g_save_dlg_data && g_save_dlg_data->plan.count > 0) {
                int card_w = 84;
                int card_gap = 6;
                int total_cards_w = g_save_dlg_data->plan.count * (card_w + card_gap) - card_gap + 8;
                bool has_overflow = (total_cards_w > strip_w);

                /* Handle scroll dragging */
                if (g_save_dlg_data->is_dragging_scroll && has_overflow) {
                    int track_w = strip_w - 16;
                    int max_scroll = total_cards_w - strip_w;
                    float view_ratio = (float)strip_w / (float)total_cards_w;
                    int thumb_w = (int)(track_w * view_ratio);
                    if (thumb_w < 36) thumb_w = 36;
                    if (thumb_w > track_w) thumb_w = track_w;
                    int scrollable_track_w = track_w - thumb_w;

                    if (scrollable_track_w > 0) {
                        int dx = mx - g_save_dlg_data->drag_start_mx;
                        float scroll_per_pixel = (float)max_scroll / (float)scrollable_track_w;
                        int new_scroll = g_save_dlg_data->drag_start_scroll_x + (int)(dx * scroll_per_pixel);
                        if (new_scroll < 0) new_scroll = 0;
                        if (new_scroll > max_scroll) new_scroll = max_scroll;
                        if (g_save_dlg_data->asset_scroll_x != new_scroll) {
                            g_save_dlg_data->asset_scroll_x = new_scroll;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                    return 0;
                }

                /* Check thumb hover */
                bool new_hover_thumb = false;
                if (has_overflow) {
                    int track_x = strip_x + 8;
                    int track_y = strip_y + 74;
                    int track_w = strip_w - 16;
                    int track_h = 6;
                    int max_scroll = total_cards_w - strip_w;
                    float view_ratio = (float)strip_w / (float)total_cards_w;
                    int thumb_w = (int)(track_w * view_ratio);
                    if (thumb_w < 36) thumb_w = 36;
                    if (thumb_w > track_w) thumb_w = track_w;
                    int scrollable_track_w = track_w - thumb_w;

                    int thumb_x = track_x;
                    if (max_scroll > 0 && scrollable_track_w > 0) {
                        thumb_x = track_x + (int)((float)g_save_dlg_data->asset_scroll_x / (float)max_scroll * scrollable_track_w);
                    }
                    if (thumb_x < track_x) thumb_x = track_x;
                    if (thumb_x + thumb_w > track_x + track_w) thumb_x = track_x + track_w - thumb_w;

                    if (my >= track_y - 3 && my <= track_y + track_h + 3 && mx >= thumb_x && mx <= thumb_x + thumb_w) {
                        new_hover_thumb = true;
                    }
                }
                if (g_save_dlg_data->is_hovering_thumb != new_hover_thumb) {
                    g_save_dlg_data->is_hovering_thumb = new_hover_thumb;
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                /* Check card hover */
                int new_hover = -1;
                if (my >= strip_y && my < strip_y + 72 && mx >= strip_x && mx <= strip_x + strip_w) {
                    int rel_x = mx - strip_x - 4 + g_save_dlg_data->asset_scroll_x;
                    int hit = rel_x / (card_w + card_gap);
                    if (hit >= 0 && hit < g_save_dlg_data->plan.count) {
                        new_hover = hit;
                    }
                }
                if (g_save_dlg_data->hovered_asset_idx != new_hover) {
                    g_save_dlg_data->hovered_asset_idx = new_hover;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            break;
        }

        case WM_MOUSEWHEEL: {
            POINT pt_scr = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (g_save_dlg_data) {
                HWND combos[2] = { g_save_dlg_data->hwnd_combo_fmt, g_save_dlg_data->hwnd_combo_diff };
                for (int i = 0; i < 2; ++i) {
                    HWND c = combos[i];
                    if (c && IsWindowVisible(c) && IsWindowEnabled(c)) {
                        RECT rc_c;
                        GetWindowRect(c, &rc_c);
                        if (PtInRect(&rc_c, pt_scr) && SendMessageA(c, CB_GETDROPPEDSTATE, 0, 0) == 0) {
                            SendMessageA(c, WM_MOUSEWHEEL, wParam, lParam);
                            return 0;
                        }
                    }
                }
            }
            POINT pt = pt_scr;
            ScreenToClient(hwnd, &pt);
            RECT rc;
            GetClientRect(hwnd, &rc);
            ZupatherClaySaveCanvasLayout clay_hit;
            zupather_clay_layout_save_canvas(rc.right, &clay_hit);
            int strip_x = clay_hit.rc_strip.left;
            int strip_y = clay_hit.rc_strip.top;
            int strip_w = clay_hit.rc_strip.right - clay_hit.rc_strip.left;
            int strip_h = clay_hit.rc_strip.bottom - clay_hit.rc_strip.top;

            if (pt.y >= strip_y && pt.y <= strip_y + strip_h && pt.x >= strip_x && pt.x <= strip_x + strip_w) {
                if (g_save_dlg_data && g_save_dlg_data->plan.count > 0) {
                    int card_w = 84;
                    int card_gap = 6;
                    int total_cards_w = g_save_dlg_data->plan.count * (card_w + card_gap) - card_gap + 8;
                    int max_s = (total_cards_w > strip_w) ? (total_cards_w - strip_w) : 0;
                    short delta = (short)HIWORD(wParam);
                    g_save_dlg_data->asset_scroll_x -= (delta / WHEEL_DELTA) * (card_w + card_gap);
                    if (g_save_dlg_data->asset_scroll_x < 0) g_save_dlg_data->asset_scroll_x = 0;
                    if (g_save_dlg_data->asset_scroll_x > max_s) g_save_dlg_data->asset_scroll_x = max_s;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            break;
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc_ctl = (HDC)wParam;
            HWND hwnd_ctl = (HWND)lParam;
            if (g_save_dlg_data && g_save_dlg_data->hwnd_lbl_orig_ext && hwnd_ctl == g_save_dlg_data->hwnd_lbl_orig_ext) {
                SetTextColor(hdc_ctl, th->text_secondary);
                SetBkColor(hdc_ctl, th->bar_bg);
                static HBRUSH s_lbl_br_light = NULL;
                static HBRUSH s_lbl_br_dark = NULL;
                if (!s_lbl_br_light) s_lbl_br_light = CreateSolidBrush(g_theme_light.bar_bg);
                if (!s_lbl_br_dark)  s_lbl_br_dark  = CreateSolidBrush(g_theme_dark.bar_bg);
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_lbl_br_dark : s_lbl_br_light);
            }
            if (g_save_dlg_data && g_save_dlg_data->hwnd_lbl_prog_id && hwnd_ctl == g_save_dlg_data->hwnd_lbl_prog_id) {
                SetTextColor(hdc_ctl, th->text_accent_blue);
                SetBkColor(hdc_ctl, th->bar_bg);
                static HBRUSH s_prog_br_light = NULL;
                static HBRUSH s_prog_br_dark = NULL;
                if (!s_prog_br_light) s_prog_br_light = CreateSolidBrush(g_theme_light.bar_bg);
                if (!s_prog_br_dark)  s_prog_br_dark  = CreateSolidBrush(g_theme_dark.bar_bg);
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_prog_br_dark : s_prog_br_light);
            }
            SetTextColor(hdc_ctl, th->text_primary);
            SetBkColor(hdc_ctl, th->bar_bg);
            static HBRUSH s_bar_br_light = NULL;
            static HBRUSH s_bar_br_dark = NULL;
            if (!s_bar_br_light) s_bar_br_light = CreateSolidBrush(g_theme_light.bar_bg);
            if (!s_bar_br_dark)  s_bar_br_dark  = CreateSolidBrush(g_theme_dark.bar_bg);
            return (LRESULT)((g_current_theme == THEME_DARK) ? s_bar_br_dark : s_bar_br_light);
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc_ctl = (HDC)wParam;
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF edit_bg = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
            SetTextColor(hdc_ctl, th->text_primary);
            SetBkColor(hdc_ctl, edit_bg);
            static HBRUSH s_combo_br_light = NULL;
            static HBRUSH s_combo_br_dark = NULL;
            if (!s_combo_br_light) s_combo_br_light = CreateSolidBrush(RGB(255, 255, 255));
            if (!s_combo_br_dark)  s_combo_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
            return (LRESULT)(is_dark ? s_combo_br_dark : s_combo_br_light);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc_ctl = (HDC)wParam;
            HWND hwnd_ctl = (HWND)lParam;
            if (g_save_dlg_data && (hwnd_ctl == g_save_dlg_data->hwnd_name || hwnd_ctl == g_save_dlg_data->hwnd_title)) {
                COLORREF edit_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
                SetTextColor(hdc_ctl, th->text_primary);
                SetBkColor(hdc_ctl, edit_bg);
                static HBRUSH s_edit_br_light = NULL;
                static HBRUSH s_edit_br_dark = NULL;
                if (!s_edit_br_light) s_edit_br_light = CreateSolidBrush(RGB(255, 255, 255));
                if (!s_edit_br_dark)  s_edit_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_br_dark : s_edit_br_light);
            }
            break;
        }

        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT mis = (LPMEASUREITEMSTRUCT)lParam;
            if (mis->CtlType == ODT_COMBOBOX && mis->CtlID == ID_SAVE_COMBO_DIFF) {
                mis->itemHeight = 24;
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_COMBOBOX && dis->CtlID == ID_SAVE_COMBO_DIFF) {
                if (dis->itemID == (UINT)-1) return TRUE;
                bool is_dark = (g_current_theme == THEME_DARK);
                bool is_sel = (dis->itemState & ODS_SELECTED) != 0;

                char item_text[128] = {0};
                SendMessageA(dis->hwndItem, CB_GETLBTEXT, dis->itemID, (LPARAM)item_text);

                bool is_dev = (dis->itemID == 0 || strstr(item_text, "Dev-Test") != NULL);
                COLORREF accent_col = is_dev ? (is_dark ? RGB(255, 175, 45) : RGB(210, 100, 0)) : th->text_accent_blue;
                COLORREF base_bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
                draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, true, false, accent_col, base_bg);

                COLORREF text_col;
                if (is_dev) {
                    text_col = is_sel
                        ? (is_dark ? RGB(255, 215, 120) : RGB(175, 78, 0))
                        : (is_dark ? RGB(255, 175, 45) : RGB(210, 100, 0));
                } else {
                    text_col = is_sel
                        ? (is_dark ? RGB(255, 255, 255) : RGB(10, 35, 75))
                        : (is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45));
                }

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_col);
                HFONT f = is_dev ? (g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT))
                                 : (g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
                HFONT old_f = (HFONT)SelectObject(dis->hDC, f);

                RECT rc_t = dis->rcItem;
                rc_t.left += 8;
                DrawTextA(dis->hDC, item_text, -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
                SelectObject(dis->hDC, old_f);
                return TRUE;
            }
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_save = (dis->CtlID == ID_SAVE_BTN_SAVE);

                COLORREF bg_color = is_save ? (is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue)
                                            : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_save ? th->text_accent_blue : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_save ? ((g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255)) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_save ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!g_save_dlg_data) break;

            if (cmd == ID_SAVE_CHK_ORIG) {
                if (g_save_dlg_data->selected_asset_idx >= 0 && g_save_dlg_data->selected_asset_idx < g_save_dlg_data->plan.count) {
                    SaveCanvasAssetItem *item = &g_save_dlg_data->plan.items[g_save_dlg_data->selected_asset_idx];
                    if (!item->can_keep_orig) {
                        /* Uneditable: force unchecked */
                        item->keep_orig = false;
                        g_save_dlg_data->chk_orig_checked = false;
                        CheckDlgButton(hwnd, ID_SAVE_CHK_ORIG, BST_UNCHECKED);
                        sync_save_dlg_asset_controls(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    bool is_chk = (IsDlgButtonChecked(hwnd, ID_SAVE_CHK_ORIG) == BST_CHECKED);
                    g_save_dlg_data->chk_orig_checked = is_chk;
                    item->keep_orig = is_chk;
                    if (is_chk) {
                        if (_stricmp(item->orig_ext, "webp") == 0) {
                            show_webp_patch_warning(hwnd);
                        }
                    } else {
                        if (item->selected_format == IMG_EXPORT_WEBP) {
                            show_webp_patch_warning(hwnd);
                        }
                    }
                }
                sync_save_dlg_asset_controls(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (cmd == ID_SAVE_COMBO_FORMAT && HIWORD(wParam) == CBN_SELCHANGE) {
                int sel = (int)SendMessage(g_save_dlg_data->hwnd_combo_fmt, CB_GETCURSEL, 0, 0);
                if (g_save_dlg_data->selected_asset_idx >= 0 && g_save_dlg_data->selected_asset_idx < g_save_dlg_data->plan.count) {
                    SaveCanvasAssetItem *item = &g_save_dlg_data->plan.items[g_save_dlg_data->selected_asset_idx];
                    if (sel == 0) item->selected_format = IMG_EXPORT_WEBP;
                    else if (sel == 1) item->selected_format = IMG_EXPORT_PNG;
                    else if (sel == 2) item->selected_format = IMG_EXPORT_JPG;
                    else if (sel == 3) item->selected_format = IMG_EXPORT_GIF;

                    if (item->selected_format == IMG_EXPORT_WEBP) {
                        show_webp_patch_warning(hwnd);
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (cmd == ID_SAVE_COMBO_DIFF && HIWORD(wParam) == CBN_SELCHANGE) {
                int sel = (int)SendMessage(g_save_dlg_data->hwnd_combo_diff, CB_GETCURSEL, 0, 0);
                LevelDifficulty new_diff = LEVEL_DIFF_MEDIUM;
                if (sel == 0) new_diff = LEVEL_DIFF_DEV_TEST;
                else if (sel == 1) new_diff = LEVEL_DIFF_EASY;
                else if (sel == 2) new_diff = LEVEL_DIFF_MEDIUM;
                else if (sel == 3) new_diff = LEVEL_DIFF_HARD;
                else if (sel == 4) new_diff = LEVEL_DIFF_EXTREME;
                g_save_dlg_data->selected_diff = new_diff;

                int actual_paths = (g_path_count > 0 && g_path_count <= 10) ? g_path_count : 1;
                char p_id[64];
                get_level_progression_id(actual_paths, new_diff, p_id, sizeof(p_id));
                SetWindowTextA(g_save_dlg_data->hwnd_lbl_prog_id, p_id);

                if (g_save_dlg_data->hwnd_tooltip) {
                    TOOLINFOA ti;
                    memset(&ti, 0, sizeof(ti));
                    ti.cbSize = sizeof(ti);
                    ti.hwnd = hwnd;
                    ti.uId = (UINT_PTR)g_save_dlg_data->hwnd_combo_diff;
                    ti.lpszText = (LPSTR)level_difficulty_get_description(new_diff);
                    SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&ti);
                }
            } else if (cmd == ID_SAVE_EDIT_TITLE && HIWORD(wParam) == EN_CHANGE) {
                static bool s_in_save_title_sync = false;
                if (!s_in_save_title_sync && g_save_dlg_data && g_save_dlg_data->hwnd_title) {
                    s_in_save_title_sync = true;
                    char buf[128] = {0};
                    GetWindowTextA(g_save_dlg_data->hwnd_title, buf, sizeof(buf));
                    sync_canvas_title_everywhere(buf, g_save_dlg_data->hwnd_title);
                    s_in_save_title_sync = false;
                }
            } else if (cmd == ID_SAVE_BTN_SAVE) {
                g_level_difficulty = g_save_dlg_data->selected_diff;
                char raw_name[128] = {0};
                char raw_title[128] = {0};
                GetWindowTextA(g_save_dlg_data->hwnd_name, raw_name, sizeof(raw_name));
                GetWindowTextA(g_save_dlg_data->hwnd_title, raw_title, sizeof(raw_title));

                /* Trim whitespace for name */
                char *s_name = raw_name;
                while (*s_name == ' ' || *s_name == '\t' || *s_name == '\r' || *s_name == '\n') s_name++;
                char *e_name = s_name + strlen(s_name);
                while (e_name > s_name && (*(e_name - 1) == ' ' || *(e_name - 1) == '\t' || *(e_name - 1) == '\r' || *(e_name - 1) == '\n')) e_name--;
                *e_name = '\0';

                if (*s_name == '\0') {
                    show_themed_notice_dialog(hwnd, "Validation Error", "Invalid Canvas Name",
                        "Canvas Name (Folder / Level ID) cannot be empty.\nPlease enter a valid name using lowercase letters (a-z), numbers, '_' or '-'.", 480, 250);
                    SetFocus(g_save_dlg_data->hwnd_name);
                    break;
                }

                if (*s_name >= '0' && *s_name <= '9') {
                    show_themed_notice_dialog(hwnd, "Zuma Deluxe Warning", "Level Name Cannot Start with a Number",
                        "Zuma Deluxe level IDs must start with a letter (a-z), not a number.\n\n"
                        "Starting with a number causes Zuma's difficulty parser (atol) to confuse the level with a numerical difficulty index and crash.\n\n"
                        "Please prefix your level name with letters (e.g. 'lvl_' or 'stage_').", 540, 310);
                    SetFocus(g_save_dlg_data->hwnd_name);
                    break;
                }

                if (is_forbidden_zuma_level_id(s_name)) {
                    show_reserved_level_id_warning(hwnd, g_save_dlg_data->hwnd_name, s_name);
                    break;
                }

                char name_buf[128] = {0};
                strncpy(name_buf, s_name, sizeof(name_buf) - 1);

                /* Trim whitespace for title */
                char *s_title = raw_title;
                while (*s_title == ' ' || *s_title == '\t' || *s_title == '\r' || *s_title == '\n') s_title++;
                char *e_title = s_title + strlen(s_title);
                while (e_title > s_title && (*(e_title - 1) == ' ' || *(e_title - 1) == '\t' || *(e_title - 1) == '\r' || *(e_title - 1) == '\n')) e_title--;
                *e_title = '\0';

                char title_buf[128] = {0};
                if (*s_title != '\0') {
                    strncpy(title_buf, s_title, sizeof(title_buf) - 1);
                } else {
                    strncpy(title_buf, name_buf, sizeof(title_buf) - 1);
                }

                /* Multi-asset validation across all detected canvas assets */
                bool has_webp = false;
                char flatten_assets[1024] = {0};

                for (int k = 0; k < g_save_dlg_data->plan.count; ++k) {
                    SaveCanvasAssetItem *it = &g_save_dlg_data->plan.items[k];
                    ImageExportFormat it_fmt = it->keep_orig ? IMG_EXPORT_KEEP_ORIGINAL : it->selected_format;
                    if (it_fmt == IMG_EXPORT_WEBP || (it_fmt == IMG_EXPORT_KEEP_ORIGINAL && _stricmp(it->orig_ext, "webp") == 0)) {
                        has_webp = true;
                    }
                    bool is_multi = it->is_video || (it->is_animated && it->frame_count > 1);
                    bool is_static = (it_fmt == IMG_EXPORT_PNG || it_fmt == IMG_EXPORT_JPG || it_fmt == IMG_EXPORT_BMP || (it_fmt == IMG_EXPORT_GIF && it->is_video));
                    if (is_multi && is_static) {
                        char line[128];
                        snprintf(line, sizeof(line), "- %s (%s)\n", it->label, it->id_name);
                        strncat(flatten_assets, line, sizeof(flatten_assets) - strlen(flatten_assets) - 1);
                    }
                }

                /* Trigger warnings if needed */
                if (flatten_assets[0] != '\0') {
                    if (!show_animation_flatten_warning(hwnd, flatten_assets, true)) {
                        break;
                    }
                }
                if (has_webp) {
                    if (!show_webp_patch_warning_ex(hwnd, true)) {
                        break;
                    }
                }
                for (int k = 0; k < g_save_dlg_data->plan.count; ++k) {
                    g_save_dlg_data->plan.items[k].max_export_frames = 0;
                }

                /* Check safeguards: Teleport (+1.00), Clump Trap (-1.00 / 0.0 px), and Extended Loose (> 40.7 px) */
                if (canvas_has_teleport() && !is_warning_suppressed_teleport()) {
                    if (!show_teleport_warning_dialog(hwnd)) {
                        break;
                    }
                }
                if (canvas_has_zero_clump_trap() && !is_warning_suppressed_clump_trap()) {
                    if (!show_clump_trap_warning_dialog(hwnd)) {
                        break;
                    }
                }
                if (canvas_has_extended_loose() && !is_warning_suppressed_clump_loose()) {
                    if (!show_clump_loose_warning_dialog(hwnd)) {
                        break;
                    }
                }
                if (canvas_has_extra_priority() && !is_warning_suppressed_priority()) {
                    if (!show_priority_warning_dialog(hwnd)) {
                        break;
                    }
                }
                if (canvas_has_full_path_teleport() && !is_warning_suppressed_extreme_curve()) {
                    char warn_body[1024];
                    snprintf(warn_body, sizeof(warn_body),
                        "Testing-Only Curve Path Dynamics Detected!\r\n\r\n"
                        "One or more curve paths contain extreme ball flow configurations:\r\n"
                        " * 100%% Full-Path Teleport: Path Start and End/Skull collide immediately upon launch (Practical Length = 0 / Instant Loss).\r\n\r\n"
                        "NOTE: This feature is intended strictly for TESTING and CHAOS EXPERIMENTS, "
                        "not a functional playable game level.\r\n\r\n"
                        "Do you want to proceed with saving this canvas project?");
                    bool chk_sess = false, chk_perm = false;
                    int res = show_themed_choice_dialog_with_checkbox(
                        hwnd, "Testing-Only Curve Dynamics", "Extreme Curve Warning", warn_body,
                        "Save Anyway", "Cancel", NULL, 620, 0, &chk_sess, &chk_perm
                    );
                    if (chk_sess) g_suppress_warn_extreme_curve_session = true;
                    if (chk_perm) {
                        g_suppress_warn_extreme_curve_perm = true;
                        save_zuma_config();
                    }
                    if (res != 1) {
                        break;
                    }
                }

                compact_empty_paths();
                if (g_path_count >= 4) {
                    if (!show_extra_paths_warning_ex(hwnd, g_path_count, true)) {
                        break;
                    }
                }

                if (g_map_is_space) {
                    const char *space_note =
                        "Enabling space=\"true\" converts this level into a procedural scrolling nebula arena in Zuma Deluxe.\r\n\r\n"
                        "CRITICAL: The following attributes and visual layers will be IGNORED or overridden by the Zuma game engine:\r\n\r\n"
                        " * Background Graphic (image): Completely ignored. Zuma replaces it with a procedural field of 1,000 3D stars and a scrolling nebula.\r\n"
                        " * Background Color (bgcolor): Ignored. Zuma forces the cosmic space void.\r\n"
                        " * Hue Rotation (huerot): Ignored for background rendering.\r\n"
                        " * BackgroundAlpha Cutouts: Static atmospheric and earthquake layers will not render against the space starfield.\r\n"
                        " * Cutout Layers: May float awkwardly over dynamic space particles.\r\n"
                        " * Sprite Layers: Ignored or may float awkwardly over dynamic space particles.\r\n\r\n"
                        "Do you want to proceed with saving this Scrolling Nebula canvas project?";
                    int res = show_themed_choice_dialog_ex(hwnd, "Space Mode Warning", "Procedural Scrolling Nebula Activated", space_note, "Save Level", "Cancel", NULL, 600, 420);
                    if (res != 1) {
                        break;
                    }
                }
                if (canvas_has_extravar_features()) {
                    if (!show_extravar_warning_dialog(hwnd)) {
                        break;
                    }
                }

                SaveCanvasAssetPlan final_plan = g_save_dlg_data->plan;
                DestroyWindow(hwnd);
                show_saving_canvas_modal(g_hwnd_main, name_buf, title_buf, &final_plan);
            } else if (cmd == ID_SAVE_BTN_CANCEL) {
                DestroyWindow(hwnd);
            }
            break;
        }

        case WM_TIMER:
            if (wParam == 9921) {
                KillTimer(hwnd, 9921);
                hide_edit_warning_tooltip();
                return 0;
            }
            break;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            destroy_edit_warning_tooltip();
            if (g_active_modal_dlg == hwnd) g_active_modal_dlg = NULL;
            if (g_save_dlg_data) {
                if (g_save_dlg_data->selected_asset_idx >= 0 && g_save_dlg_data->selected_asset_idx < g_save_dlg_data->plan.count) {
                    strncpy(g_ui_save_asset_sel, g_save_dlg_data->plan.items[g_save_dlg_data->selected_asset_idx].label, sizeof(g_ui_save_asset_sel) - 1);
                    g_ui_save_asset_sel[sizeof(g_ui_save_asset_sel) - 1] = '\0';
                } else {
                    g_ui_save_asset_sel[0] = '\0';
                }
                g_ui_save_asset_scroll_x = g_save_dlg_data->asset_scroll_x;
                save_zuma_config();
                if (g_save_dlg_data->hwnd_tooltip && IsWindow(g_save_dlg_data->hwnd_tooltip)) {
                    DestroyWindow(g_save_dlg_data->hwnd_tooltip);
                }
                free(g_save_dlg_data);
                g_save_dlg_data = NULL;
            }
            g_orig_save_chk_proc = NULL;
            g_orig_save_combo_proc = NULL;
            g_orig_save_combo_diff_proc = NULL;
            g_orig_save_combo_diff_list_proc = NULL;
            g_last_diff_hover_idx = -1;
            EnableWindow(g_hwnd_main, TRUE);
            SetFocus(g_hwnd_main);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

/* ========================================================================= */
/* Saving Canvas Progress Modal Dialog                                       */
/* ========================================================================= */
#define WM_SAVE_PROGRESS (WM_USER + 101)
#define WM_SAVE_DONE     (WM_USER + 102)

typedef struct {
    char name[128];
    char title[128];
    SaveCanvasAssetPlan plan;
    HWND hwnd_dlg;
    HWND hwnd_parent;
} SaveWorkerParams;

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_parent;
    char status_text[256];
    int progress_pct; /* 0..100, or -1 for indeterminate marquee */
    int anim_tick;
    bool is_done;
    bool is_dark;
    bool save_success;
} SaveProgressModalState;

static SaveProgressModalState *g_saving_modal_state = NULL;

static void on_save_progress_callback(const char *status_msg, int pct) {
    if (g_saving_modal_state && g_saving_modal_state->hwnd_dlg && IsWindow(g_saving_modal_state->hwnd_dlg)) {
        char *dup = status_msg ? _strdup(status_msg) : NULL;
        PostMessageA(g_saving_modal_state->hwnd_dlg, WM_SAVE_PROGRESS, (WPARAM)pct, (LPARAM)dup);
    }
}

static DWORD WINAPI SaveWorkerThread(LPVOID lpParam) {
    SaveWorkerParams *params = (SaveWorkerParams*)lpParam;
    if (!params) return 0;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    set_save_progress_handler(on_save_progress_callback);

    bool ok = execute_save_canvas_with_plan(params->hwnd_parent, params->name, params->title, &params->plan);

    set_save_progress_handler(NULL);
    CoUninitialize();

    if (params->hwnd_dlg && IsWindow(params->hwnd_dlg)) {
        PostMessageA(params->hwnd_dlg, WM_SAVE_DONE, ok ? 100 : 0, 0);
    }

    free(params);
    return 0;
}

static LRESULT CALLBACK SaveProgressModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 1, 30, NULL); /* 30ms animation ticker */
            return 0;

        case WM_TIMER:
            if (wParam == 1) {
                if (g_saving_modal_state) {
                    g_saving_modal_state->anim_tick++;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (wParam == 2) {
                KillTimer(hwnd, 2);
                DestroyWindow(hwnd);
            }
            return 0;

        case WM_SAVE_PROGRESS: {
            char *dup = (char *)lParam;
            if (g_saving_modal_state) {
                if (dup) {
                    strncpy(g_saving_modal_state->status_text, dup, sizeof(g_saving_modal_state->status_text) - 1);
                    g_saving_modal_state->status_text[sizeof(g_saving_modal_state->status_text) - 1] = '\0';
                }
                g_saving_modal_state->progress_pct = (int)wParam;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (dup) free(dup);
            return 0;
        }

        case WM_SAVE_DONE: {
            if (g_saving_modal_state) {
                g_saving_modal_state->is_done = true;
                g_saving_modal_state->save_success = (wParam == 100);
                if (g_saving_modal_state->save_success) {
                    g_saving_modal_state->progress_pct = 100;
                    strncpy(g_saving_modal_state->status_text, "Canvas Project saved successfully!", sizeof(g_saving_modal_state->status_text) - 1);
                    SetTimer(hwnd, 2, 750, NULL); /* Auto close after 750ms */
                } else {
                    strncpy(g_saving_modal_state->status_text, "Error saving canvas project.", sizeof(g_saving_modal_state->status_text) - 1);
                    SetTimer(hwnd, 2, 2000, NULL);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = th->bar_bg;
            COLORREF border_col = th->bar_border;
            COLORREF text_pri = th->text_primary;
            COLORREF text_sec = th->text_secondary;
            COLORREF bar_track = is_dark ? RGB(36, 40, 48) : RGB(218, 222, 230);
            COLORREF bar_fill  = is_dark ? RGB(97, 175, 239) : RGB(24, 90, 175);
            COLORREF done_fill = is_dark ? RGB(152, 195, 121) : RGB(40, 167, 69);

            /* Double buffering */
            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_br = CreateSolidBrush(bg_col);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            HPEN bpen = CreatePen(PS_SOLID, 1, border_col);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, bpen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(bpen);

            /* Header Title */
            ZupatherClayProgressLayout clay;
            zupather_clay_layout_progress_modal(rc.right, &clay);

            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, text_pri);
            HFONT hfont_hdr = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT old_font = (HFONT)SelectObject(mem_dc, hfont_hdr);

            const char *hdr_text = (g_saving_modal_state && g_saving_modal_state->is_done)
                ? (g_saving_modal_state->save_success ? "Save Completed" : "Save Error")
                : "Saving Canvas Project...";
            DrawTextA(mem_dc, hdr_text, -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            /* Status Text */
            SetTextColor(mem_dc, text_sec);
            HFONT hfont_reg = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            SelectObject(mem_dc, hfont_reg);
            const char *msg_str = (g_saving_modal_state && g_saving_modal_state->status_text[0])
                ? g_saving_modal_state->status_text
                : "Please wait while assets and paths are being saved...";
            DrawTextA(mem_dc, msg_str, -1, &clay.rc_status, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

            /* Progress Bar */
            RECT rc_bar = clay.rc_bar;
            HBRUSH tr_br = CreateSolidBrush(bar_track);
            FillRect(mem_dc, &rc_bar, tr_br);
            DeleteObject(tr_br);

            HPEN tr_pen = CreatePen(PS_SOLID, 1, border_col);
            old_pen = (HPEN)SelectObject(mem_dc, tr_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, rc_bar.left, rc_bar.top, rc_bar.right, rc_bar.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(tr_pen);

            int track_w = rc_bar.right - rc_bar.left - 2;

            if (g_saving_modal_state && g_saving_modal_state->is_done) {
                if (g_saving_modal_state->save_success) {
                    HBRUSH d_br = CreateSolidBrush(done_fill);
                    RECT rc_full = { rc_bar.left + 1, rc_bar.top + 1, rc_bar.right - 1, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_full, d_br);
                    DeleteObject(d_br);
                }
            } else if (g_saving_modal_state && g_saving_modal_state->progress_pct >= 0) {
                int fill_w = (track_w * g_saving_modal_state->progress_pct) / 100;
                if (fill_w > 0) {
                    HBRUSH f_br = CreateSolidBrush(bar_fill);
                    RECT rc_f = { rc_bar.left + 1, rc_bar.top + 1, rc_bar.left + 1 + fill_w, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_f, f_br);
                    DeleteObject(f_br);
                }
                char pct_str[16];
                snprintf(pct_str, sizeof(pct_str), "%d%%", g_saving_modal_state->progress_pct);
                SetTextColor(mem_dc, is_dark ? RGB(255, 255, 255) : RGB(20, 20, 20));
                HFONT old_f = (HFONT)SelectObject(mem_dc, g_font_mono_bold ? g_font_mono_bold : hfont_reg);
                DrawTextA(mem_dc, pct_str, -1, &rc_bar, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                SelectObject(mem_dc, old_f);
            } else {
                int block_w = 80;
                int tick = g_saving_modal_state ? g_saving_modal_state->anim_tick : 0;
                int span = track_w + block_w;
                int pos = (tick * 4) % span - block_w;

                int x1 = rc_bar.left + 1 + pos;
                int x2 = x1 + block_w;
                if (x1 < rc_bar.left + 1) x1 = rc_bar.left + 1;
                if (x2 > rc_bar.right - 1) x2 = rc_bar.right - 1;

                if (x2 > x1) {
                    HBRUSH f_br = CreateSolidBrush(bar_fill);
                    RECT rc_ind = { x1, rc_bar.top + 1, x2, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_ind, f_br);
                    DeleteObject(f_br);
                }
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_font);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CLOSE:
            if (g_saving_modal_state && !g_saving_modal_state->is_done) return 0;
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 2);
            PostMessageA(hwnd, WM_NULL, 0, 0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_saving_canvas_modal(HWND parent_hwnd, const char *canvas_name, const char *canvas_title, const SaveCanvasAssetPlan *plan) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = SaveProgressModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherSaveProgressModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    ZupatherClayProgressLayout clay;
    zupather_clay_layout_progress_modal(448, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    SaveProgressModalState state;
    memset(&state, 0, sizeof(state));
    state.progress_pct = 0;
    state.is_done = false;
    state.save_success = false;
    strncpy(state.status_text, "Initializing canvas export...", sizeof(state.status_text) - 1);
    state.hwnd_parent = parent_hwnd;
    g_saving_modal_state = &state;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherSaveProgressModal", "Saving Canvas Project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    state.hwnd_dlg = hwnd_dlg;

    SaveWorkerParams *params = (SaveWorkerParams*)calloc(1, sizeof(SaveWorkerParams));
    if (params) {
        strncpy(params->name, canvas_name ? canvas_name : "Untitled", sizeof(params->name) - 1);
        strncpy(params->title, canvas_title ? canvas_title : params->name, sizeof(params->title) - 1);
        if (plan) {
            params->plan = *plan;
        }
        params->hwnd_dlg = hwnd_dlg;
        params->hwnd_parent = parent_hwnd;
    }

    undo_ensure_baseline();

    InterlockedIncrement(&g_bg_canvas_io_busy);
    HANDLE h_thread = CreateThread(NULL, 0, SaveWorkerThread, params, 0, NULL);

    MSG msg;
    while (IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (h_thread) {
        WaitForSingleObject(h_thread, INFINITE);
        CloseHandle(h_thread);
    }
    InterlockedDecrement(&g_bg_canvas_io_busy);
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        InvalidateRect(parent_hwnd, NULL, FALSE);
    }

    if (state.save_success) {
        undo_snapshot_capture("Save Canvas");
        undo_mark_saved();
    }

    g_saving_modal_state = NULL;
    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
        undo_redo_update_menu(parent_hwnd);
        InvalidateRect(parent_hwnd, NULL, FALSE);
    }
}

/* ========================================================================= */
/* Opening Canvas Progress Modal Dialog                                      */
/* ========================================================================= */
#define WM_OPEN_PROGRESS (WM_USER + 103)
#define WM_OPEN_DONE     (WM_USER + 104)

typedef struct {
    char folder_path[MAX_PATH];
    HWND hwnd_dlg;
    HWND hwnd_parent;
} OpenWorkerParams;

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_parent;
    char status_text[256];
    int progress_pct; /* 0..100 */
    int anim_tick;
    bool is_done;
    bool is_dark;
    bool open_success;
} OpenProgressModalState;

static OpenProgressModalState *g_opening_modal_state = NULL;

static void on_open_progress_callback(const char *status_msg, int pct) {
    if (g_opening_modal_state && g_opening_modal_state->hwnd_dlg && IsWindow(g_opening_modal_state->hwnd_dlg)) {
        char *dup = status_msg ? _strdup(status_msg) : NULL;
        PostMessageA(g_opening_modal_state->hwnd_dlg, WM_OPEN_PROGRESS, (WPARAM)pct, (LPARAM)dup);
    }
}

static DWORD WINAPI OpenWorkerThread(LPVOID lpParam) {
    OpenWorkerParams *params = (OpenWorkerParams*)lpParam;
    if (!params) return 0;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    set_open_progress_handler(on_open_progress_callback);

    bool ok = execute_open_canvas_folder(params->hwnd_parent, params->folder_path);

    set_open_progress_handler(NULL);
    CoUninitialize();

    if (params->hwnd_dlg && IsWindow(params->hwnd_dlg)) {
        PostMessageA(params->hwnd_dlg, WM_OPEN_DONE, ok ? 100 : 0, 0);
    }

    free(params);
    return 0;
}

static LRESULT CALLBACK OpenProgressModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 1, 30, NULL); /* 30ms animation ticker */
            return 0;

        case WM_TIMER:
            if (wParam == 1) {
                if (g_opening_modal_state) {
                    g_opening_modal_state->anim_tick++;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (wParam == 2) {
                KillTimer(hwnd, 2);
                DestroyWindow(hwnd);
            }
            return 0;

        case WM_OPEN_PROGRESS: {
            char *dup = (char *)lParam;
            if (g_opening_modal_state) {
                if (dup) {
                    strncpy(g_opening_modal_state->status_text, dup, sizeof(g_opening_modal_state->status_text) - 1);
                    g_opening_modal_state->status_text[sizeof(g_opening_modal_state->status_text) - 1] = '\0';
                }
                g_opening_modal_state->progress_pct = (int)wParam;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (dup) free(dup);
            return 0;
        }

        case WM_OPEN_DONE: {
            if (g_opening_modal_state) {
                g_opening_modal_state->is_done = true;
                g_opening_modal_state->open_success = (wParam == 100);
                if (g_opening_modal_state->open_success) {
                    g_opening_modal_state->progress_pct = 100;
                    strncpy(g_opening_modal_state->status_text, "Canvas Project loaded successfully!", sizeof(g_opening_modal_state->status_text) - 1);
                    SetTimer(hwnd, 2, 600, NULL); /* Auto close after 600ms */
                } else {
                    strncpy(g_opening_modal_state->status_text, "Error loading canvas project.", sizeof(g_opening_modal_state->status_text) - 1);
                    SetTimer(hwnd, 2, 2000, NULL);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = th->bar_bg;
            COLORREF border_col = th->bar_border;
            COLORREF text_pri = th->text_primary;
            COLORREF text_sec = th->text_secondary;
            COLORREF bar_track = is_dark ? RGB(36, 40, 48) : RGB(218, 222, 230);
            COLORREF bar_fill  = is_dark ? RGB(97, 175, 239) : RGB(24, 90, 175);
            COLORREF done_fill = is_dark ? RGB(152, 195, 121) : RGB(40, 167, 69);

            /* Double buffering */
            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_br = CreateSolidBrush(bg_col);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            HPEN bpen = CreatePen(PS_SOLID, 1, border_col);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, bpen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(bpen);

            /* Header Title */
            ZupatherClayProgressLayout clay;
            zupather_clay_layout_progress_modal(rc.right, &clay);

            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, text_pri);
            HFONT hfont_hdr = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT old_font = (HFONT)SelectObject(mem_dc, hfont_hdr);

            const char *hdr_text = (g_opening_modal_state && g_opening_modal_state->is_done)
                ? (g_opening_modal_state->open_success ? "Open Completed" : "Open Error")
                : "Opening Canvas Project...";
            DrawTextA(mem_dc, hdr_text, -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            /* Status Text */
            SetTextColor(mem_dc, text_sec);
            HFONT hfont_reg = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            SelectObject(mem_dc, hfont_reg);
            const char *msg_str = (g_opening_modal_state && g_opening_modal_state->status_text[0])
                ? g_opening_modal_state->status_text
                : "Please wait while canvas assets are loading...";
            DrawTextA(mem_dc, msg_str, -1, &clay.rc_status, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

            /* Progress Bar */
            RECT rc_bar = clay.rc_bar;
            HBRUSH tr_br = CreateSolidBrush(bar_track);
            FillRect(mem_dc, &rc_bar, tr_br);
            DeleteObject(tr_br);

            HPEN tr_pen = CreatePen(PS_SOLID, 1, border_col);
            old_pen = (HPEN)SelectObject(mem_dc, tr_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, rc_bar.left, rc_bar.top, rc_bar.right, rc_bar.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(tr_pen);

            int track_w = rc_bar.right - rc_bar.left - 2;

            if (g_opening_modal_state && g_opening_modal_state->is_done) {
                if (g_opening_modal_state->open_success) {
                    HBRUSH d_br = CreateSolidBrush(done_fill);
                    RECT rc_full = { rc_bar.left + 1, rc_bar.top + 1, rc_bar.right - 1, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_full, d_br);
                    DeleteObject(d_br);
                }
            } else if (g_opening_modal_state && g_opening_modal_state->progress_pct >= 0) {
                int fill_w = (track_w * g_opening_modal_state->progress_pct) / 100;
                if (fill_w > 0) {
                    HBRUSH f_br = CreateSolidBrush(bar_fill);
                    RECT rc_f = { rc_bar.left + 1, rc_bar.top + 1, rc_bar.left + 1 + fill_w, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_f, f_br);
                    DeleteObject(f_br);
                }
                char pct_str[16];
                snprintf(pct_str, sizeof(pct_str), "%d%%", g_opening_modal_state->progress_pct);
                SetTextColor(mem_dc, is_dark ? RGB(255, 255, 255) : RGB(20, 20, 20));
                HFONT old_f = (HFONT)SelectObject(mem_dc, g_font_mono_bold ? g_font_mono_bold : hfont_reg);
                DrawTextA(mem_dc, pct_str, -1, &rc_bar, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                SelectObject(mem_dc, old_f);
            } else {
                int block_w = 80;
                int tick = g_opening_modal_state ? g_opening_modal_state->anim_tick : 0;
                int span = track_w + block_w;
                int pos = (tick * 4) % span - block_w;

                int x1 = rc_bar.left + 1 + pos;
                int x2 = x1 + block_w;
                if (x1 < rc_bar.left + 1) x1 = rc_bar.left + 1;
                if (x2 > rc_bar.right - 1) x2 = rc_bar.right - 1;

                if (x2 > x1) {
                    HBRUSH f_br = CreateSolidBrush(bar_fill);
                    RECT rc_ind = { x1, rc_bar.top + 1, x2, rc_bar.bottom - 1 };
                    FillRect(mem_dc, &rc_ind, f_br);
                    DeleteObject(f_br);
                }
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_font);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CLOSE:
            if (g_opening_modal_state && !g_opening_modal_state->is_done) return 0;
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 2);
            PostMessageA(hwnd, WM_NULL, 0, 0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_opening_canvas_modal(HWND parent_hwnd, const char *folder_path) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_open_class_registered = false;
    if (!s_open_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = OpenProgressModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherOpenProgressModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_open_class_registered = true;
    }

    ZupatherClayProgressLayout clay;
    zupather_clay_layout_progress_modal(448, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    OpenProgressModalState state;
    memset(&state, 0, sizeof(state));
    state.progress_pct = 0;
    state.is_done = false;
    state.open_success = false;
    strncpy(state.status_text, "Initializing canvas loader...", sizeof(state.status_text) - 1);
    state.hwnd_parent = parent_hwnd;
    g_opening_modal_state = &state;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherOpenProgressModal", "Opening Canvas Project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    state.hwnd_dlg = hwnd_dlg;

    OpenWorkerParams *params = (OpenWorkerParams*)calloc(1, sizeof(OpenWorkerParams));
    if (params) {
        strncpy(params->folder_path, folder_path ? folder_path : "", sizeof(params->folder_path) - 1);
        params->hwnd_dlg = hwnd_dlg;
        params->hwnd_parent = parent_hwnd;
    }

    InterlockedIncrement(&g_bg_canvas_io_busy);
    HANDLE h_thread = CreateThread(NULL, 0, OpenWorkerThread, params, 0, NULL);

    MSG msg;
    while (IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (h_thread) {
        WaitForSingleObject(h_thread, INFINITE);
        CloseHandle(h_thread);
    }
    InterlockedDecrement(&g_bg_canvas_io_busy);
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        InvalidateRect(parent_hwnd, NULL, FALSE);
    }

    if (state.open_success) {
        undo_reset();
        undo_ensure_baseline();
    }

    g_opening_modal_state = NULL;
    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
        zoom_to_fit(parent_hwnd);
        update_status_bar();
        undo_redo_update_menu(parent_hwnd);
        create_main_menu(parent_hwnd);
        InvalidateRect(parent_hwnd, NULL, TRUE);
    }
}

void show_save_canvas_dialog(HWND parent_hwnd) {
    if (!g_has_canvas) {
        show_themed_notice_dialog(parent_hwnd, "Notice", "No Active Canvas", "No active canvas to save. Please create or open a canvas first.", 460, 240);
        return;
    }

    if (g_save_dlg_data) {
        SetFocus(g_save_dlg_data->hwnd_dlg);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = SaveCanvasModalProc;
    wc.hInstance     = hinst;
    wc.lpszClassName = "ZuPatherSaveCanvasModal";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    ZupatherClaySaveCanvasLayout clay;
    zupather_clay_layout_save_canvas(480, &clay);
    RECT rc_dlg = {0, 0, clay.dialog_width, clay.dialog_height};
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent;
    GetWindowRect(parent_hwnd, &rc_parent);
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    g_save_dlg_data = (SaveCanvasDlgData*)calloc(1, sizeof(SaveCanvasDlgData));
    if (!g_save_dlg_data) return;

    /* Build multi-asset plan across all detected canvas images */
    build_save_canvas_asset_plan(&g_save_dlg_data->plan);
    int init_asset_idx = (g_save_dlg_data->plan.count > 0) ? 0 : -1;
    if (g_ui_save_asset_sel[0] != '\0') {
        for (int k = 0; k < g_save_dlg_data->plan.count; ++k) {
            if (_stricmp(g_save_dlg_data->plan.items[k].label, g_ui_save_asset_sel) == 0) {
                init_asset_idx = k;
                break;
            }
        }
    }
    g_save_dlg_data->selected_asset_idx = init_asset_idx;
    g_save_dlg_data->hovered_asset_idx = -1;
    g_save_dlg_data->asset_scroll_x = (g_ui_save_asset_scroll_x > 0) ? g_ui_save_asset_scroll_x : 0;

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherSaveCanvasModal", "Save Canvas Project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    g_save_dlg_data->hwnd_dlg = hwnd_dlg;
    EnableWindow(parent_hwnd, FALSE);

    /* Canvas Name (sanitized to lowercase, no spaces default) */
    char init_save_name[128] = "level1";
    if (g_canvas_name[0]) {
        strncpy(init_save_name, g_canvas_name, sizeof(init_save_name) - 1);
        for (char *p = init_save_name; *p; ++p) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + ('a' - 'A'));
            else if (*p == ' ') *p = '_';
            else if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) *p = '_';
        }
    }
    g_save_dlg_data->hwnd_name = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", init_save_name,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit_name.left, clay.rc_edit_name.top,
        clay.rc_edit_name.right - clay.rc_edit_name.left,
        clay.rc_edit_name.bottom - clay.rc_edit_name.top,
        hwnd_dlg, (HMENU)ID_SAVE_EDIT_NAME, hinst, NULL
    );
    SendMessage(g_save_dlg_data->hwnd_name, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

    /* Ensure HUD Level Title and state are aligned first */
    if (g_edit_preview_title && IsWindow(g_edit_preview_title)) {
        char hud_buf[256] = {0};
        GetWindowTextA(g_edit_preview_title, hud_buf, sizeof(hud_buf));
        if (hud_buf[0] != '\0') {
            set_canvas_title_sanitized(hud_buf);
        }
    }

    /* Canvas Title (sanitized from XML breaking characters) */
    char initial_title[128] = "Level 1";
    const char *src_title = g_canvas_title[0] ? g_canvas_title : (g_canvas_name[0] ? g_canvas_name : "Level 1");
    strncpy(initial_title, src_title, sizeof(initial_title) - 1);
    for (char *p = initial_title; *p; ++p) {
        if (*p == '"' || *p == '<' || *p == '>' || *p == '&') *p = ' ';
    }
    g_save_dlg_data->hwnd_title = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", initial_title,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit_title.left, clay.rc_edit_title.top,
        clay.rc_edit_title.right - clay.rc_edit_title.left,
        clay.rc_edit_title.bottom - clay.rc_edit_title.top,
        hwnd_dlg, (HMENU)ID_SAVE_EDIT_TITLE, hinst, NULL
    );
    SendMessage(g_save_dlg_data->hwnd_title, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

    g_orig_canvas_name_proc = (WNDPROC)SetWindowLongPtrA(
        g_save_dlg_data->hwnd_name, GWLP_WNDPROC, (LONG_PTR)CanvasNameEditSubclassProc
    );
    g_orig_canvas_title_proc = (WNDPROC)SetWindowLongPtrA(
        g_save_dlg_data->hwnd_title, GWLP_WNDPROC, (LONG_PTR)CanvasTitleEditSubclassProc
    );

    if (g_save_dlg_data->plan.count > 0) {
        g_save_dlg_data->hwnd_chk_orig = CreateWindowA(
            "BUTTON", "Keep original format",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
            clay.rc_chk_orig.left, clay.rc_chk_orig.top,
            clay.rc_chk_orig.right - clay.rc_chk_orig.left,
            clay.rc_chk_orig.bottom - clay.rc_chk_orig.top,
            hwnd_dlg, (HMENU)ID_SAVE_CHK_ORIG, hinst, NULL
        );
        SendMessage(g_save_dlg_data->hwnd_chk_orig, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

        g_orig_save_chk_proc = (WNDPROC)SetWindowLongPtrA(
            g_save_dlg_data->hwnd_chk_orig, GWLP_WNDPROC, (LONG_PTR)SaveThemedChkSubclassProc
        );

        /* Static gray label showing original file extension when Keep original format is checked */
        g_save_dlg_data->hwnd_lbl_orig_ext = CreateWindowA(
            "STATIC", "(format: .png)",
            WS_CHILD | SS_LEFT | SS_CENTERIMAGE | WS_VISIBLE,
            clay.rc_lbl_orig_ext.left, clay.rc_lbl_orig_ext.top,
            clay.rc_lbl_orig_ext.right - clay.rc_lbl_orig_ext.left,
            clay.rc_lbl_orig_ext.bottom - clay.rc_lbl_orig_ext.top,
            hwnd_dlg, (HMENU)ID_SAVE_LBL_ORIG_EXT, hinst, NULL
        );
        SendMessage(g_save_dlg_data->hwnd_lbl_orig_ext, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

        /* ComboBox to the right of Keep original format */
        g_save_dlg_data->hwnd_combo_fmt = CreateWindowA(
            "COMBOBOX", "",
            WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            clay.rc_combo_fmt.left, clay.rc_combo_fmt.top,
            clay.rc_combo_fmt.right - clay.rc_combo_fmt.left, 160,
            hwnd_dlg, (HMENU)ID_SAVE_COMBO_FORMAT, hinst, NULL
        );
        SendMessage(g_save_dlg_data->hwnd_combo_fmt, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

        g_orig_save_combo_proc = (WNDPROC)SetWindowLongPtrA(
            g_save_dlg_data->hwnd_combo_fmt, GWLP_WNDPROC, (LONG_PTR)SaveThemedComboSubclassProc
        );

        /* Ordered: .webp first, followed by .png, .jpg, .gif */
        SendMessageA(g_save_dlg_data->hwnd_combo_fmt, CB_ADDSTRING, 0, (LPARAM)".webp");
        SendMessageA(g_save_dlg_data->hwnd_combo_fmt, CB_ADDSTRING, 0, (LPARAM)".png");
        SendMessageA(g_save_dlg_data->hwnd_combo_fmt, CB_ADDSTRING, 0, (LPARAM)".jpg");
        SendMessageA(g_save_dlg_data->hwnd_combo_fmt, CB_ADDSTRING, 0, (LPARAM)".gif");

        /* Themed tooltip for blocked checkbox */
        HWND hwnd_tt = CreateWindowExA(
            WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL,
            WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            hwnd_dlg, NULL, hinst, NULL
        );
        if (hwnd_tt) {
            SetWindowPos(hwnd_tt, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            zp_set_window_theme(hwnd_tt, L"", L"");

            COLORREF tt_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF tt_fg = (g_current_theme == THEME_DARK) ? RGB(222, 226, 235) : RGB(32, 36, 44);
            SendMessage(hwnd_tt, TTM_SETTIPBKCOLOR, (WPARAM)tt_bg, 0);
            SendMessage(hwnd_tt, TTM_SETTIPTEXTCOLOR, (WPARAM)tt_fg, 0);
            SendMessage(hwnd_tt, TTM_SETMAXTIPWIDTH, 0, (LPARAM)320);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_INITIAL, 200);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 10000);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_RESHOW, 100);
            if (g_font_primary_regular) {
                SendMessage(hwnd_tt, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
            }

            TOOLINFOA ti;
            memset(&ti, 0, sizeof(ti));
            ti.cbSize = sizeof(ti);
            ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
            ti.hwnd = hwnd_dlg;
            ti.uId = (UINT_PTR)g_save_dlg_data->hwnd_chk_orig;
            ti.lpszText = NULL;
            SendMessageA(hwnd_tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
            SendMessage(hwnd_tt, TTM_ACTIVATE, FALSE, 0);

            g_save_dlg_data->hwnd_tooltip = hwnd_tt;
        }

        /* Initial sync of asset controls with the first asset item */
        sync_save_dlg_asset_controls(hwnd_dlg);
    }

    if (!g_save_dlg_data->hwnd_tooltip) {
        HWND hwnd_tt = CreateWindowExA(
            WS_EX_TOPMOST, TOOLTIPS_CLASS, NULL,
            WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            hwnd_dlg, NULL, hinst, NULL
        );
        if (hwnd_tt) {
            SetWindowPos(hwnd_tt, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            zp_set_window_theme(hwnd_tt, L"", L"");
            COLORREF tt_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF tt_fg = (g_current_theme == THEME_DARK) ? RGB(222, 226, 235) : RGB(32, 36, 44);
            SendMessage(hwnd_tt, TTM_SETTIPBKCOLOR, (WPARAM)tt_bg, 0);
            SendMessage(hwnd_tt, TTM_SETTIPTEXTCOLOR, (WPARAM)tt_fg, 0);
            SendMessage(hwnd_tt, TTM_SETMAXTIPWIDTH, 0, (LPARAM)360);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_INITIAL, 200);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 10000);
            SendMessage(hwnd_tt, TTM_SETDELAYTIME, TTDT_RESHOW, 100);
            if (g_font_primary_regular) {
                SendMessage(hwnd_tt, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
            }
            g_save_dlg_data->hwnd_tooltip = hwnd_tt;
        }
    }

    /* Level Difficulty ComboBox */
    g_save_dlg_data->selected_diff = g_level_difficulty;
    g_save_dlg_data->hwnd_combo_diff = CreateWindowA(
        "COMBOBOX", "",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
        clay.rc_combo_diff.left, clay.rc_combo_diff.top,
        clay.rc_combo_diff.right - clay.rc_combo_diff.left, 160,
        hwnd_dlg, (HMENU)ID_SAVE_COMBO_DIFF, hinst, NULL
    );
    SendMessage(g_save_dlg_data->hwnd_combo_diff, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
    g_orig_save_combo_diff_proc = (WNDPROC)SetWindowLongPtrA(
        g_save_dlg_data->hwnd_combo_diff, GWLP_WNDPROC, (LONG_PTR)SaveThemedComboSubclassProc
    );

    SendMessageA(g_save_dlg_data->hwnd_combo_diff, CB_ADDSTRING, 0, (LPARAM)"Dev-Test (Testing Kit)");
    SendMessageA(g_save_dlg_data->hwnd_combo_diff, CB_ADDSTRING, 0, (LPARAM)"Easy (Relaxed)");
    SendMessageA(g_save_dlg_data->hwnd_combo_diff, CB_ADDSTRING, 0, (LPARAM)"Medium (Standard Default)");
    SendMessageA(g_save_dlg_data->hwnd_combo_diff, CB_ADDSTRING, 0, (LPARAM)"Hard (Challenging)");
    SendMessageA(g_save_dlg_data->hwnd_combo_diff, CB_ADDSTRING, 0, (LPARAM)"Extreme (Intense)");

    int diff_cb_idx = 2; /* Default: Medium is index 2 (below Easy) */
    if (g_save_dlg_data->selected_diff == LEVEL_DIFF_DEV_TEST) diff_cb_idx = 0;
    else if (g_save_dlg_data->selected_diff == LEVEL_DIFF_EASY) diff_cb_idx = 1;
    else if (g_save_dlg_data->selected_diff == LEVEL_DIFF_MEDIUM) diff_cb_idx = 2;
    else if (g_save_dlg_data->selected_diff == LEVEL_DIFF_HARD) diff_cb_idx = 3;
    else if (g_save_dlg_data->selected_diff == LEVEL_DIFF_EXTREME) diff_cb_idx = 4;
    SendMessage(g_save_dlg_data->hwnd_combo_diff, CB_SETCURSEL, diff_cb_idx, 0);

    /* Progression ID Label */
    int actual_paths = (g_path_count > 0 && g_path_count <= 10) ? g_path_count : 1;
    char init_prog_id[64];
    get_level_progression_id(actual_paths, g_save_dlg_data->selected_diff, init_prog_id, sizeof(init_prog_id));

    g_save_dlg_data->hwnd_lbl_prog_id = CreateWindowA(
        "STATIC", init_prog_id,
        WS_CHILD | SS_LEFT | SS_CENTERIMAGE | WS_VISIBLE,
        clay.rc_lbl_prog_val.left, clay.rc_lbl_prog_val.top,
        clay.rc_lbl_prog_val.right - clay.rc_lbl_prog_val.left,
        clay.rc_lbl_prog_val.bottom - clay.rc_lbl_prog_val.top,
        hwnd_dlg, (HMENU)ID_SAVE_LBL_PROG_ID, hinst, NULL
    );
    SendMessage(g_save_dlg_data->hwnd_lbl_prog_id, WM_SETFONT, (WPARAM)g_font_primary_bold, TRUE);

    /* Tooltip for difficulty combobox */
    if (g_save_dlg_data->hwnd_tooltip) {
        TOOLINFOA ti_diff;
        memset(&ti_diff, 0, sizeof(ti_diff));
        ti_diff.cbSize = sizeof(ti_diff);
        ti_diff.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
        ti_diff.hwnd = hwnd_dlg;
        ti_diff.uId = (UINT_PTR)g_save_dlg_data->hwnd_combo_diff;
        ti_diff.lpszText = (LPSTR)level_difficulty_get_description(g_save_dlg_data->selected_diff);
        SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_ADDTOOLA, 0, (LPARAM)&ti_diff);

        /* Subclass dropdown listbox to support live hover tooltips for all difficulty items */
        COMBOBOXINFO cbi;
        memset(&cbi, 0, sizeof(cbi));
        cbi.cbSize = sizeof(COMBOBOXINFO);
        if (GetComboBoxInfo(g_save_dlg_data->hwnd_combo_diff, &cbi) && cbi.hwndList) {
            g_orig_save_combo_diff_list_proc = (WNDPROC)SetWindowLongPtrA(cbi.hwndList, GWLP_WNDPROC, (LONG_PTR)SaveComboDiffListSubclassProc);
            TOOLINFOA ti_list;
            memset(&ti_list, 0, sizeof(ti_list));
            ti_list.cbSize = sizeof(ti_list);
            ti_list.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
            ti_list.hwnd = hwnd_dlg;
            ti_list.uId = (UINT_PTR)cbi.hwndList;
            ti_list.lpszText = (LPSTR)level_difficulty_get_description(g_save_dlg_data->selected_diff);
            SendMessageA(g_save_dlg_data->hwnd_tooltip, TTM_ADDTOOLA, 0, (LPARAM)&ti_list);
        }
    }

    /* Buttons (Clay declarative footer row) */
    g_save_dlg_data->hwnd_btn_save = CreateWindowA(
        "BUTTON", "Save Canvas", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_save.left, clay.rc_btn_save.top,
        clay.rc_btn_save.right - clay.rc_btn_save.left,
        clay.rc_btn_save.bottom - clay.rc_btn_save.top,
        hwnd_dlg, (HMENU)ID_SAVE_BTN_SAVE, hinst, NULL
    );
    g_save_dlg_data->hwnd_btn_cancel = CreateWindowA(
        "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
        clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
        clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
        hwnd_dlg, (HMENU)ID_SAVE_BTN_CANCEL, hinst, NULL
    );

    SetFocus(g_save_dlg_data->hwnd_name);
    SendMessage(g_save_dlg_data->hwnd_name, EM_SETSEL, 0, -1);
}

/* ========================================================================= */
/* Open Canvas Modal Dialog                                                  */
/* ========================================================================= */
typedef struct {
    char folder[64];
    char name[64];
    char title[128];
} OpenCanvasEntry;

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_list;
    WNDPROC orig_list_proc;
    int hover_idx;
    HWND hwnd_btn_select;
    HWND hwnd_btn_rename;
    HWND hwnd_btn_delete;
    HWND hwnd_btn_refresh;
    HWND hwnd_btn_cancel;
    char base_dir[MAX_PATH];
    char selected_folder[MAX_PATH];
    char selected_name[128];
    char selected_title[128];
    int  selected_w;
    int  selected_h;
    char selected_img[MAX_PATH];
    bool selected_has_xml;
    int  selected_coins_count;
    bool has_selection;

    int entry_count;
    OpenCanvasEntry entries[256];
} OpenCanvasDlgData;

static OpenCanvasDlgData *g_open_dlg_data = NULL;

static int cmp_open_canvas_entry(const void *a, const void *b) {
    const OpenCanvasEntry *ea = (const OpenCanvasEntry *)a;
    const OpenCanvasEntry *eb = (const OpenCanvasEntry *)b;
    return _stricmp(ea->folder, eb->folder);
}

static void save_open_canvas_ui_state(bool write_ini) {
    if (!g_open_dlg_data) return;
    if (g_open_dlg_data->hwnd_list && IsWindow(g_open_dlg_data->hwnd_list)) {
        int sel = (int)SendMessage(g_open_dlg_data->hwnd_list, LB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < g_open_dlg_data->entry_count) {
            strncpy(g_ui_open_canvas_sel, g_open_dlg_data->entries[sel].folder, sizeof(g_ui_open_canvas_sel) - 1);
            g_ui_open_canvas_sel[sizeof(g_ui_open_canvas_sel) - 1] = '\0';
        }
        int top = (int)SendMessage(g_open_dlg_data->hwnd_list, LB_GETTOPINDEX, 0, 0);
        if (top != LB_ERR && top >= 0) {
            g_ui_open_canvas_scroll = top;
        }
    }
    if (write_ini) {
        save_zuma_config();
    }
}

static void zp_invalidate_listbox_item(HWND hwnd_lb, int idx) {
    if (!hwnd_lb || idx < 0) return;
    RECT rc_item;
    if (SendMessage(hwnd_lb, LB_GETITEMRECT, (WPARAM)idx, (LPARAM)&rc_item) != LB_ERR) {
        InvalidateRect(hwnd_lb, &rc_item, FALSE);
    }
}

static LRESULT CALLBACK OpenCanvasListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_open_dlg_data) return DefWindowProcA(hwnd, msg, wParam, lParam);
    WNDPROC orig = g_open_dlg_data->orig_list_proc ? g_open_dlg_data->orig_list_proc : DefWindowProcA;

    switch (msg) {
        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(orig, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            int new_hover = (HIWORD(item) == 0 && (int)LOWORD(item) < g_open_dlg_data->entry_count)
                ? (int)LOWORD(item)
                : -1;
            if (new_hover != g_open_dlg_data->hover_idx) {
                int old_hover = g_open_dlg_data->hover_idx;
                g_open_dlg_data->hover_idx = new_hover;
                zp_invalidate_listbox_item(hwnd, old_hover);
                zp_invalidate_listbox_item(hwnd, new_hover);
            }
            TRACKMOUSEEVENT tme;
            memset(&tme, 0, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE:
            if (g_open_dlg_data->hover_idx != -1) {
                int old_hover = g_open_dlg_data->hover_idx;
                g_open_dlg_data->hover_idx = -1;
                zp_invalidate_listbox_item(hwnd, old_hover);
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(orig, hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, NULL, FALSE);
            if (GetParent(hwnd)) InvalidateRect(GetParent(hwnd), NULL, FALSE);
            return res;
        }
        case WM_VSCROLL:
        case WM_MOUSEWHEEL: {
            LRESULT res = CallWindowProcA(orig, hwnd, msg, wParam, lParam);
            int top = (int)SendMessage(hwnd, LB_GETTOPINDEX, 0, 0);
            if (top != LB_ERR && top >= 0) g_ui_open_canvas_scroll = top;
            return res;
        }
    }
    return CallWindowProcA(orig, hwnd, msg, wParam, lParam);
}

static void update_open_canvas_selection_info(HWND hwnd_dlg) {
    if (!g_open_dlg_data) return;
    int idx = (int)SendMessage(g_open_dlg_data->hwnd_list, LB_GETCURSEL, 0, 0);
    if (idx != LB_ERR) {
        char item_text[MAX_PATH] = {0};
        SendMessageA(g_open_dlg_data->hwnd_list, LB_GETTEXT, idx, (LPARAM)item_text);
        snprintf(g_open_dlg_data->selected_folder, sizeof(g_open_dlg_data->selected_folder),
                 "%s\\%s", g_open_dlg_data->base_dir, item_text);

        g_open_dlg_data->selected_has_xml = load_canvas_settings_xml(
            g_open_dlg_data->selected_folder,
            g_open_dlg_data->selected_name, sizeof(g_open_dlg_data->selected_name),
            g_open_dlg_data->selected_title, sizeof(g_open_dlg_data->selected_title),
            &g_open_dlg_data->selected_w, &g_open_dlg_data->selected_h,
            g_open_dlg_data->selected_img, sizeof(g_open_dlg_data->selected_img),
            NULL, NULL, NULL,
            NULL, NULL,
            NULL, &g_open_dlg_data->selected_coins_count, 0,
            NULL, NULL, 0,
            NULL, NULL, 0,
            NULL, NULL, 0
        );

        if (g_open_dlg_data->selected_name[0] == '\0') {
            strncpy(g_open_dlg_data->selected_name, item_text, sizeof(g_open_dlg_data->selected_name) - 1);
        }
        if (g_open_dlg_data->selected_title[0] == '\0') {
            strncpy(g_open_dlg_data->selected_title, g_open_dlg_data->selected_name, sizeof(g_open_dlg_data->selected_title) - 1);
        }
        if (g_open_dlg_data->selected_img[0] == '\0') {
            find_image_in_folder(g_open_dlg_data->selected_folder, g_open_dlg_data->selected_name,
                                 g_open_dlg_data->selected_img, sizeof(g_open_dlg_data->selected_img));
        }
        if (g_open_dlg_data->selected_w <= 0) g_open_dlg_data->selected_w = DEFAULT_CANVAS_WIDTH;
        if (g_open_dlg_data->selected_h <= 0) g_open_dlg_data->selected_h = DEFAULT_CANVAS_HEIGHT;

        g_open_dlg_data->has_selection = true;
    }
    InvalidateRect(hwnd_dlg, NULL, FALSE);
}

static void populate_open_canvas_list(HWND hwnd_dlg) {
    if (!g_open_dlg_data || !g_open_dlg_data->hwnd_list) return;
    SendMessage(g_open_dlg_data->hwnd_list, LB_RESETCONTENT, 0, 0);
    g_open_dlg_data->entry_count = 0;

    get_canvas_base_directory(g_open_dlg_data->base_dir, sizeof(g_open_dlg_data->base_dir));

    char search_pattern[MAX_PATH];
    snprintf(search_pattern, sizeof(search_pattern), "%s\\*.*", g_open_dlg_data->base_dir);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    int count = 0;
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {

                char c_name[128] = {0};
                char c_title[128] = {0};
                char folder_path[MAX_PATH];
                snprintf(folder_path, sizeof(folder_path), "%s\\%s", g_open_dlg_data->base_dir, fd.cFileName);
                load_canvas_settings_xml(
                    folder_path,
                    c_name, sizeof(c_name),
                    c_title, sizeof(c_title),
                    NULL, NULL, NULL, 0,
                    NULL, NULL, NULL,
                    NULL, NULL,
                    NULL, NULL, 0,
                    NULL, NULL, 0,
                    NULL, NULL, 0,
                    NULL, NULL, 0
                );
                const char *disp_name = (c_name[0] != '\0') ? c_name : fd.cFileName;
                const char *disp_title = (c_title[0] != '\0') ? c_title : disp_name;

                if (count < 256) {
                    strncpy(g_open_dlg_data->entries[count].folder, fd.cFileName, 63);
                    g_open_dlg_data->entries[count].folder[63] = '\0';
                    strncpy(g_open_dlg_data->entries[count].name, disp_name, 63);
                    g_open_dlg_data->entries[count].name[63] = '\0';
                    strncpy(g_open_dlg_data->entries[count].title, disp_title, 127);
                    g_open_dlg_data->entries[count].title[127] = '\0';
                    count++;
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    if (count > 1) {
        qsort(g_open_dlg_data->entries, (size_t)count, sizeof(OpenCanvasEntry), cmp_open_canvas_entry);
    }
    for (int i = 0; i < count; ++i) {
        SendMessageA(g_open_dlg_data->hwnd_list, LB_ADDSTRING, 0, (LPARAM)g_open_dlg_data->entries[i].folder);
    }
    g_open_dlg_data->entry_count = count;

    if (count > 0) {
        int sel_idx = 0;
        bool matched_sel = false;
        if (g_ui_open_canvas_sel[0] != '\0') {
            for (int i = 0; i < count; ++i) {
                if (_stricmp(g_open_dlg_data->entries[i].folder, g_ui_open_canvas_sel) == 0 ||
                    _stricmp(g_open_dlg_data->entries[i].name, g_ui_open_canvas_sel) == 0) {
                    sel_idx = i;
                    matched_sel = true;
                    break;
                }
            }
        }
        if (!matched_sel && g_has_canvas && g_canvas_name[0] != '\0') {
            for (int i = 0; i < count; ++i) {
                if (_stricmp(g_open_dlg_data->entries[i].name, g_canvas_name) == 0 ||
                    _stricmp(g_open_dlg_data->entries[i].folder, g_canvas_name) == 0) {
                    sel_idx = i;
                    break;
                }
            }
        }
        SendMessage(g_open_dlg_data->hwnd_list, LB_SETCURSEL, sel_idx, 0);
        if (g_ui_open_canvas_scroll > 0) {
            int max_top = count - 1;
            int restore_top = (g_ui_open_canvas_scroll <= max_top) ? g_ui_open_canvas_scroll : max_top;
            SendMessage(g_open_dlg_data->hwnd_list, LB_SETTOPINDEX, restore_top, 0);
        }
        update_open_canvas_selection_info(hwnd_dlg);
    } else {
        g_open_dlg_data->has_selection = false;
        InvalidateRect(hwnd_dlg, NULL, FALSE);
    }
}

/* Helper to replace all occurrences of a substring */
static char *replace_string_all(const char *src, const char *old_str, const char *new_str) {
    if (!src || !old_str || !new_str || old_str[0] == '\0') return NULL;

    size_t old_len = strlen(old_str);
    size_t new_len = strlen(new_str);

    int count = 0;
    const char *p = src;
    while ((p = strstr(p, old_str)) != NULL) {
        count++;
        p += old_len;
    }

    if (count == 0) {
        size_t slen = strlen(src);
        char *dup = (char *)malloc(slen + 1);
        if (dup) memcpy(dup, src, slen + 1);
        return dup;
    }

    size_t src_len = strlen(src);
    size_t new_total_len = src_len + count * (new_len - old_len);
    char *result = (char *)malloc(new_total_len + 1);
    if (!result) return NULL;

    char *dest = result;
    p = src;
    const char *match;
    while ((match = strstr(p, old_str)) != NULL) {
        size_t chunk_len = match - p;
        memcpy(dest, p, chunk_len);
        dest += chunk_len;
        memcpy(dest, new_str, new_len);
        dest += new_len;
        p = match + old_len;
    }
    strcpy(dest, p);
    return result;
}

static char *replace_range(const char *src, const char *range_start, const char *range_end, const char *repl) {
    if (!src || !range_start || !range_end || range_end < range_start) return NULL;
    size_t prefix_len = range_start - src;
    size_t repl_len = strlen(repl);
    size_t suffix_len = strlen(range_end);
    char *out = (char *)malloc(prefix_len + repl_len + suffix_len + 1);
    if (!out) return NULL;
    memcpy(out, src, prefix_len);
    memcpy(out + prefix_len, repl, repl_len);
    memcpy(out + prefix_len + repl_len, range_end, suffix_len + 1);
    return out;
}

static char *update_xml_canvas_title(char *xml_buf, const char *new_title) {
    if (!xml_buf || !new_title) return xml_buf;

    /* 1. Update CanvasTitle: in comments */
    char *ct = strstr(xml_buf, "CanvasTitle:");
    if (ct) {
        char *val = ct + 12;
        while (*val == ' ' || *val == '\t') val++;
        char *eol = strpbrk(val, "\r\n");
        if (!eol) eol = val + strlen(val);
        char *next_xml = replace_range(xml_buf, val, eol, new_title);
        if (next_xml) {
            free(xml_buf);
            xml_buf = next_xml;
        }
    } else {
        char *cn = strstr(xml_buf, "CanvasName:");
        if (cn) {
            char *eol = strpbrk(cn, "\r\n");
            if (eol) {
                if (*eol == '\r' && *(eol + 1) == '\n') eol += 2;
                else eol += 1;
                char ins[256];
                snprintf(ins, sizeof(ins), "    CanvasTitle: %s\n", new_title);
                char *next_xml = replace_range(xml_buf, eol, eol, ins);
                if (next_xml) {
                    free(xml_buf);
                    xml_buf = next_xml;
                }
            }
        }
    }

    /* 2. Update dispname="..." in <Graphics */
    char *gfx = strstr(xml_buf, "<Graphics");
    if (gfx) {
        char *tag_end = strchr(gfx, '>');
        if (tag_end) {
            char *dn = strstr(gfx, "dispname=\"");
            if (dn && dn < tag_end) {
                char *val = dn + 10;
                char *q = strchr(val, '"');
                if (q && q < tag_end) {
                    char *next_xml = replace_range(xml_buf, val, q, new_title);
                    if (next_xml) {
                        free(xml_buf);
                        xml_buf = next_xml;
                    }
                }
            } else {
                char ins[256];
                snprintf(ins, sizeof(ins), " dispname=\"%s\"", new_title);
                char *next_xml = replace_range(xml_buf, tag_end, tag_end, ins);
                if (next_xml) {
                    free(xml_buf);
                    xml_buf = next_xml;
                }
            }
        }
    }

    return xml_buf;
}

static void notify_manage_levels_canvas_renamed(const char *new_name);

/* ========================================================================= */
/* Rename Canvas Modal Dialog                                                */
/* ========================================================================= */
typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_edit;
    HWND hwnd_edit_title;
    HWND hwnd_btn_ok;
    HWND hwnd_btn_cancel;
    HWND hwnd_open_parent;
    char old_name[MAX_PATH];
    char old_title[128];
    char old_folder[MAX_PATH];
    char base_dir[MAX_PATH];
} RenameCanvasDlgData;

static RenameCanvasDlgData *g_rename_dlg_data = NULL;

static LRESULT CALLBACK RenameCanvasModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, bg_brush);
            DeleteObject(bg_brush);

            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, border_pen);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, rc.right, rc.bottom);

            ZupatherClayRenameLayout clay;
            zupather_clay_layout_rename_dialog(rc.right, false, true, false, 90, 90, 28, &clay);

            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, th->text_primary);
            SelectObject(hdc, g_font_primary_bold);
            DrawTextA(hdc, "Rename Canvas Project", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_TOP);

            SetTextColor(hdc, th->text_secondary);
            SelectObject(hdc, g_font_primary_regular);
            DrawTextA(hdc, "Update canvas folder name/ID and display title:", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_TOP);

            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);
            DrawTextA(hdc, "Canvas Name (Folder/ID):", -1, &clay.rc_lbl1, DT_SINGLELINE | DT_LEFT | DT_TOP);

            DrawTextA(hdc, "Canvas Title (dispname):", -1, &clay.rc_lbl2, DT_SINGLELINE | DT_LEFT | DT_TOP);

            SelectObject(hdc, old_pen);
            DeleteObject(border_pen);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc_ctl = (HDC)wParam;
            HWND hwnd_ctl = (HWND)lParam;
            if (g_rename_dlg_data && (hwnd_ctl == g_rename_dlg_data->hwnd_edit ||
                                      hwnd_ctl == g_rename_dlg_data->hwnd_edit_title)) {
                COLORREF edit_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
                SetTextColor(hdc_ctl, th->text_primary);
                SetBkColor(hdc_ctl, edit_bg);
                static HBRUSH s_edit_br_light = NULL;
                static HBRUSH s_edit_br_dark = NULL;
                if (!s_edit_br_light) s_edit_br_light = CreateSolidBrush(RGB(255, 255, 255));
                if (!s_edit_br_dark)  s_edit_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_br_dark : s_edit_br_light);
            }
            break;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_ok = (dis->CtlID == ID_RENAME_BTN_OK);

                COLORREF bg_color = is_ok ? (is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue)
                                          : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_ok ? th->text_accent_blue : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_ok ? ((g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255)) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_ok ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!g_rename_dlg_data) break;

            if (cmd == ID_RENAME_BTN_OK) {
                char raw_name[128] = {0};
                char raw_title[128] = {0};
                GetWindowTextA(g_rename_dlg_data->hwnd_edit, raw_name, sizeof(raw_name));
                GetWindowTextA(g_rename_dlg_data->hwnd_edit_title, raw_title, sizeof(raw_title));

                /* Trim whitespace for name */
                char *s_name = raw_name;
                while (*s_name == ' ' || *s_name == '\t' || *s_name == '\r' || *s_name == '\n') s_name++;
                char *e_name = s_name + strlen(s_name);
                while (e_name > s_name && (*(e_name - 1) == ' ' || *(e_name - 1) == '\t' || *(e_name - 1) == '\r' || *(e_name - 1) == '\n')) {
                    e_name--;
                }
                *e_name = '\0';

                if (*s_name == '\0') {
                    show_themed_notice_dialog(hwnd, "Invalid Name", "Canvas Name Required", "Canvas name cannot be empty.", 460, 240);
                    SetFocus(g_rename_dlg_data->hwnd_edit);
                    return 0;
                }

                if (*s_name >= '0' && *s_name <= '9') {
                    show_themed_notice_dialog(hwnd, "Zuma Deluxe Warning", "Level Name Cannot Start with a Number",
                        "Zuma Deluxe level IDs must start with a letter (a-z), not a number.\n\n"
                        "Starting with a number causes Zuma's difficulty parser (atol) to confuse the level with a numerical difficulty index and crash.\n\n"
                        "Please prefix your level name with letters (e.g. 'lvl_' or 'stage_').", 540, 310);
                    SetFocus(g_rename_dlg_data->hwnd_edit);
                    return 0;
                }

                if (is_forbidden_zuma_level_id(s_name)) {
                    show_reserved_level_id_warning(hwnd, g_rename_dlg_data->hwnd_edit, s_name);
                    return 0;
                }

                /* Trim whitespace for title */
                char *s_title = raw_title;
                while (*s_title == ' ' || *s_title == '\t' || *s_title == '\r' || *s_title == '\n') s_title++;
                char *e_title = s_title + strlen(s_title);
                while (e_title > s_title && (*(e_title - 1) == ' ' || *(e_title - 1) == '\t' || *(e_title - 1) == '\r' || *(e_title - 1) == '\n')) {
                    e_title--;
                }
                *e_title = '\0';

                char new_name[128];
                strncpy(new_name, s_name, sizeof(new_name) - 1);
                new_name[sizeof(new_name) - 1] = '\0';

                char new_title[128];
                if (*s_title != '\0') {
                    strncpy(new_title, s_title, sizeof(new_title) - 1);
                } else {
                    strncpy(new_title, new_name, sizeof(new_title) - 1);
                }
                new_title[sizeof(new_title) - 1] = '\0';

                bool name_changed = (strcmp(new_name, g_rename_dlg_data->old_name) != 0);
                bool title_changed = (strcmp(new_title, g_rename_dlg_data->old_title) != 0);

                /* If neither changed, simply close */
                if (!name_changed && !title_changed) {
                    DestroyWindow(hwnd);
                    return 0;
                }

                char target_folder[MAX_PATH];
                if (name_changed) {
                    /* Check invalid characters: \ / : * ? " < > | */
                    const char *invalid_chars = "\\/:*?\"<>|";
                    for (const char *c = new_name; *c; ++c) {
                        if (strchr(invalid_chars, *c) != NULL) {
                            show_themed_notice_dialog(hwnd, "Invalid Characters", "Invalid Characters in Canvas Name",
                                "A canvas name cannot contain any of the following characters:\n\\ / : * ? \" < > |", 480, 250);
                            SetFocus(g_rename_dlg_data->hwnd_edit);
                            return 0;
                        }
                    }

                    /* Check if target folder already exists */
                    snprintf(target_folder, sizeof(target_folder), "%s\\%s", g_rename_dlg_data->base_dir, new_name);

                    DWORD attr = GetFileAttributesA(target_folder);
                    if (attr != INVALID_FILE_ATTRIBUTES) {
                        show_themed_notice_dialog(hwnd, "Canvas Already Exists", "Canvas Folder Already Exists",
                            "A canvas project with this name already exists in ./canvas/.\nPlease choose a different name.", 480, 250);
                        SetFocus(g_rename_dlg_data->hwnd_edit);
                        return 0;
                    }

                    /* Step 1: Rename the folder first */
                    if (!MoveFileA(g_rename_dlg_data->old_folder, target_folder)) {
                        DWORD err = GetLastError();
                        char err_msg[256];
                        snprintf(err_msg, sizeof(err_msg), "Failed to rename canvas folder (Error %lu).\nPlease check if the folder is open in another program.", err);
                        show_themed_notice_dialog(hwnd, "Rename Failed", "Folder In Use", err_msg, 480, 250);
                        return 0;
                    }

                    /* Step 2: Rename internal files inside target_folder */
                    char search_spec[MAX_PATH];
                    snprintf(search_spec, sizeof(search_spec), "%s\\*.*", target_folder);

                    WIN32_FIND_DATAA fd;
                    HANDLE hFind = FindFirstFileA(search_spec, &fd);
                    if (hFind != INVALID_HANDLE_VALUE) {
                        size_t old_len = strlen(g_rename_dlg_data->old_name);
                        do {
                            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                                continue;
                            }

                            if (strncmp(fd.cFileName, g_rename_dlg_data->old_name, old_len) == 0) {
                                char next_ch = fd.cFileName[old_len];
                                if (next_ch == '.' || next_ch == '-') {
                                    const char *suffix = fd.cFileName + old_len;
                                    char new_file_name[MAX_PATH];
                                    snprintf(new_file_name, sizeof(new_file_name), "%s%s", new_name, suffix);

                                    char old_file_path[MAX_PATH];
                                    char new_file_path[MAX_PATH];
                                    snprintf(old_file_path, sizeof(old_file_path), "%s\\%s", target_folder, fd.cFileName);
                                    snprintf(new_file_path, sizeof(new_file_path), "%s\\%s", target_folder, new_file_name);

                                    MoveFileA(old_file_path, new_file_path);
                                }
                            }
                        } while (FindNextFileA(hFind, &fd));
                        FindClose(hFind);
                    }
                } else {
                    strncpy(target_folder, g_rename_dlg_data->old_folder, sizeof(target_folder) - 1);
                    target_folder[sizeof(target_folder) - 1] = '\0';
                }

                /* Step 3: Update settings.xml */
                char xml_path[MAX_PATH];
                snprintf(xml_path, sizeof(xml_path), "%s\\settings.xml", target_folder);

                FILE *fx = fopen(xml_path, "rb");
                if (fx) {
                    fseek(fx, 0, SEEK_END);
                    long sz = ftell(fx);
                    fseek(fx, 0, SEEK_SET);
                    if (sz > 0 && sz < 4 * 1024 * 1024) {
                        char *xml_buf = (char *)malloc(sz + 1);
                        if (xml_buf) {
                            fread(xml_buf, 1, sz, fx);
                            xml_buf[sz] = '\0';
                            fclose(fx);
                            fx = NULL;

                            char *processed_xml = NULL;
                            if (name_changed) {
                                processed_xml = replace_string_all(xml_buf, g_rename_dlg_data->old_name, new_name);
                                free(xml_buf);
                            } else {
                                processed_xml = xml_buf;
                            }

                            if (processed_xml) {
                                processed_xml = update_xml_canvas_title(processed_xml, new_title);
                                FILE *fw = fopen(xml_path, "wb");
                                if (fw) {
                                    fwrite(processed_xml, 1, strlen(processed_xml), fw);
                                    fclose(fw);
                                }
                                free(processed_xml);
                            }
                        }
                    }
                    if (fx) fclose(fx);
                }

                /* Step 4: If active canvas was renamed or title updated, sync memory state */
                bool is_active_canvas = (g_has_canvas &&
                    (_stricmp(g_canvas_name, g_rename_dlg_data->old_name) == 0 ||
                     _stricmp(g_canvas_folder, g_rename_dlg_data->old_folder) == 0));

                if (is_active_canvas) {
                    if (name_changed) {
                        size_t old_len = strlen(g_rename_dlg_data->old_name);
                        strncpy(g_canvas_name, new_name, sizeof(g_canvas_name) - 1);
                        g_canvas_name[sizeof(g_canvas_name) - 1] = '\0';
                        strncpy(g_canvas_folder, target_folder, sizeof(g_canvas_folder) - 1);
                        g_canvas_folder[sizeof(g_canvas_folder) - 1] = '\0';

                        if (g_has_bg_image) {
                            if (strncmp(g_canvas_img.filename, g_rename_dlg_data->old_name, old_len) == 0) {
                                char next_ch = g_canvas_img.filename[old_len];
                                if (next_ch == '.' || next_ch == '-') {
                                    char new_img_name[MAX_PATH];
                                    snprintf(new_img_name, sizeof(new_img_name), "%s%s", new_name, g_canvas_img.filename + old_len);
                                    strncpy(g_canvas_img.filename, new_img_name, sizeof(g_canvas_img.filename) - 1);
                                    snprintf(g_canvas_img.filepath, sizeof(g_canvas_img.filepath), "%s\\%s", target_folder, new_img_name);
                                    image_get_basename_no_ext(g_canvas_img.filepath, g_canvas_img.display_name, sizeof(g_canvas_img.display_name));
                                }
                            } else {
                                snprintf(g_canvas_img.filepath, sizeof(g_canvas_img.filepath), "%s\\%s", target_folder, g_canvas_img.filename);
                            }
                        }

                        if (g_path_count == 1) {
                            snprintf(g_paths[0].name, sizeof(g_paths[0].name), "%s", new_name);
                        } else {
                            for (int p = 0; p < g_path_count; ++p) {
                                snprintf(g_paths[p].name, sizeof(g_paths[p].name), "%s-%d", new_name, p + 1);
                            }
                        }
                    }

                    sync_canvas_title_everywhere(new_title, NULL);
                    sync_all_map_attr_edits_from_state();
                    InvalidateRect(g_hwnd_main, NULL, FALSE);
                }

                /* Step 5: Refresh parent list and select the newly renamed folder */
                HWND parent = g_rename_dlg_data->hwnd_open_parent;
                if (g_open_dlg_data && parent == g_open_dlg_data->hwnd_dlg) {
                    populate_open_canvas_list(parent);
                    if (g_open_dlg_data->hwnd_list) {
                        int found_idx = (int)SendMessageA(g_open_dlg_data->hwnd_list, LB_FINDSTRINGEXACT, -1, (LPARAM)new_name);
                        if (found_idx != LB_ERR) {
                            SendMessage(g_open_dlg_data->hwnd_list, LB_SETCURSEL, found_idx, 0);
                            update_open_canvas_selection_info(parent);
                        }
                    }
                }
                notify_manage_levels_canvas_renamed(new_name);

                DestroyWindow(hwnd);
                return 0;
            } else if (cmd == ID_RENAME_BTN_CANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_TIMER:
            if (wParam == 9921) {
                KillTimer(hwnd, 9921);
                hide_edit_warning_tooltip();
                return 0;
            }
            break;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY: {
            destroy_edit_warning_tooltip();
            HWND parent = g_rename_dlg_data ? g_rename_dlg_data->hwnd_open_parent : NULL;
            if (g_active_modal_dlg == hwnd) {
                g_active_modal_dlg = parent;
            }
            if (g_rename_dlg_data) {
                free(g_rename_dlg_data);
                g_rename_dlg_data = NULL;
            }
            if (parent && IsWindow(parent)) {
                EnableWindow(parent, TRUE);
                SetFocus(parent);
            }
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void show_rename_canvas_dialog(HWND parent_hwnd, const char *old_name, const char *old_title, const char *old_folder, const char *base_dir) {
    if (!old_name || !old_folder || !base_dir || old_name[0] == '\0') return;

    if (g_rename_dlg_data) {
        SetFocus(g_rename_dlg_data->hwnd_dlg);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = RenameCanvasModalProc;
    wc.hInstance     = hinst;
    wc.lpszClassName = "ZuPatherRenameCanvasModal";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    ZupatherClayRenameLayout clay;
    zupather_clay_layout_rename_dialog(440, false, true, false, 90, 90, 28, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent;
    GetWindowRect(parent_hwnd, &rc_parent);
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    g_rename_dlg_data = (RenameCanvasDlgData*)calloc(1, sizeof(RenameCanvasDlgData));
    g_rename_dlg_data->hwnd_open_parent = parent_hwnd;
    strncpy(g_rename_dlg_data->old_name, old_name, sizeof(g_rename_dlg_data->old_name) - 1);
    const char *safe_old_title = (old_title && old_title[0]) ? old_title : old_name;
    strncpy(g_rename_dlg_data->old_title, safe_old_title, sizeof(g_rename_dlg_data->old_title) - 1);
    strncpy(g_rename_dlg_data->old_folder, old_folder, sizeof(g_rename_dlg_data->old_folder) - 1);
    strncpy(g_rename_dlg_data->base_dir, base_dir, sizeof(g_rename_dlg_data->base_dir) - 1);

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherRenameCanvasModal", "Rename Canvas Project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    g_rename_dlg_data->hwnd_dlg = hwnd_dlg;
    EnableWindow(parent_hwnd, FALSE);

    /* Edit Box 1: Canvas Name */
    g_rename_dlg_data->hwnd_edit = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", old_name,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit1.left, clay.rc_edit1.top,
        clay.rc_edit1.right - clay.rc_edit1.left,
        clay.rc_edit1.bottom - clay.rc_edit1.top,
        hwnd_dlg, (HMENU)ID_RENAME_EDIT_NAME, hinst, NULL
    );
    SendMessage(g_rename_dlg_data->hwnd_edit, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
    g_orig_canvas_name_proc = (WNDPROC)SetWindowLongPtrA(
        g_rename_dlg_data->hwnd_edit, GWLP_WNDPROC, (LONG_PTR)CanvasNameEditSubclassProc
    );

    /* Edit Box 2: Canvas Title */
    g_rename_dlg_data->hwnd_edit_title = CreateWindowExA(
        WS_EX_CLIENTEDGE, "EDIT", safe_old_title,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
        clay.rc_edit2.left, clay.rc_edit2.top,
        clay.rc_edit2.right - clay.rc_edit2.left,
        clay.rc_edit2.bottom - clay.rc_edit2.top,
        hwnd_dlg, (HMENU)ID_RENAME_EDIT_TITLE, hinst, NULL
    );
    SendMessage(g_rename_dlg_data->hwnd_edit_title, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
    g_orig_canvas_title_proc = (WNDPROC)SetWindowLongPtrA(
        g_rename_dlg_data->hwnd_edit_title, GWLP_WNDPROC, (LONG_PTR)CanvasTitleEditSubclassProc
    );

    /* Buttons */
    g_rename_dlg_data->hwnd_btn_ok = CreateWindowA(
        "BUTTON", "Rename", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_ok.left, clay.rc_btn_ok.top,
        clay.rc_btn_ok.right - clay.rc_btn_ok.left,
        clay.rc_btn_ok.bottom - clay.rc_btn_ok.top,
        hwnd_dlg, (HMENU)ID_RENAME_BTN_OK, hinst, NULL
    );
    g_rename_dlg_data->hwnd_btn_cancel = CreateWindowA(
        "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
        clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
        clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
        hwnd_dlg, (HMENU)ID_RENAME_BTN_CANCEL, hinst, NULL
    );

    ShowWindow(hwnd_dlg, SW_SHOW);
    UpdateWindow(hwnd_dlg);

    SetFocus(g_rename_dlg_data->hwnd_edit);
    SendMessage(g_rename_dlg_data->hwnd_edit, EM_SETSEL, 0, -1);
}

static LRESULT CALLBACK OpenCanvasModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;

        case WM_THEMECHANGED:
            if (g_open_dlg_data && g_open_dlg_data->hwnd_list) {
                apply_control_dark_mode(g_open_dlg_data->hwnd_list, g_current_theme == THEME_DARK);
            }
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_brush);
            DeleteObject(bg_brush);

            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            HBRUSH old_br = (HBRUSH)SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);

            /* Title Header */
            ZupatherClayOpenCanvasLayout clay;
            zupather_clay_layout_open_canvas(rc.right, rc.bottom, &clay);

            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_bold);
            DrawTextA(mem_dc, "Open Canvas Project", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "Select a canvas folder from ./canvas/ to open, rename, or delete", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            /* Column Labels */
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_primary);
            DrawTextA(mem_dc, "Folders in ./canvas/:", -1, &clay.rc_lbl_list, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
            DrawTextA(mem_dc, "Canvas Details:", -1, &clay.rc_lbl_details, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            /* Focus-aware border around listbox */
            bool list_focused = (g_open_dlg_data && GetFocus() == g_open_dlg_data->hwnd_list);
            if (list_focused) {
                HPEN foc_pen = CreatePen(PS_SOLID, 2, th->text_accent_blue);
                SelectObject(mem_dc, foc_pen);
                Rectangle(mem_dc, clay.rc_list.left - 2, clay.rc_list.top - 2, clay.rc_list.right + 2, clay.rc_list.bottom + 2);
                SelectObject(mem_dc, border_pen);
                DeleteObject(foc_pen);
            } else {
                Rectangle(mem_dc, clay.rc_list.left - 1, clay.rc_list.top - 1, clay.rc_list.right + 1, clay.rc_list.bottom + 1);
            }

            /* Details Card */
            RECT rc_card = clay.rc_card;
            HBRUSH card_br = CreateSolidBrush(th->canvas_bg);
            FillRect(mem_dc, &rc_card, card_br);
            DeleteObject(card_br);

            Rectangle(mem_dc, rc_card.left, rc_card.top, rc_card.right, rc_card.bottom);

            if (g_open_dlg_data && g_open_dlg_data->has_selection) {
                SetTextColor(mem_dc, th->text_primary);
                SelectObject(mem_dc, g_font_primary_bold);

                char buf_name[160];
                snprintf(buf_name, sizeof(buf_name), "Canvas: %s", g_open_dlg_data->selected_name);
                RECT rc_t1 = {rc_card.left + 16, rc_card.top + 14, rc_card.right - 16, rc_card.top + 34};
                DrawTextA(mem_dc, buf_name, -1, &rc_t1, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                SelectObject(mem_dc, g_font_primary_regular);
                SetTextColor(mem_dc, th->text_primary);
                char buf_title[160];
                snprintf(buf_title, sizeof(buf_title), "Title: %s", g_open_dlg_data->selected_title[0] ? g_open_dlg_data->selected_title : g_open_dlg_data->selected_name);
                RECT rc_t_title = {rc_card.left + 16, rc_card.top + 36, rc_card.right - 16, rc_card.top + 56};
                DrawTextA(mem_dc, buf_title, -1, &rc_t_title, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                SetTextColor(mem_dc, th->text_secondary);

                char buf_dim[160];
                snprintf(buf_dim, sizeof(buf_dim), "Dimensions: %d x %d px", g_open_dlg_data->selected_w, g_open_dlg_data->selected_h);
                RECT rc_t2 = {rc_card.left + 16, rc_card.top + 58, rc_card.right - 16, rc_card.top + 78};
                DrawTextA(mem_dc, buf_dim, -1, &rc_t2, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                char buf_img[256];
                if (g_open_dlg_data->selected_img[0]) {
                    snprintf(buf_img, sizeof(buf_img), "Image: %s", g_open_dlg_data->selected_img);
                } else {
                    snprintf(buf_img, sizeof(buf_img), "Image: None (Blank Canvas)");
                }
                RECT rc_t3 = {rc_card.left + 16, rc_card.top + 80, rc_card.right - 16, rc_card.top + 100};
                DrawTextA(mem_dc, buf_img, -1, &rc_t3, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                char buf_xml[160];
                if (g_open_dlg_data->selected_has_xml) {
                    snprintf(buf_xml, sizeof(buf_xml), "Config: settings.xml verified");
                    SetTextColor(mem_dc, th->text_accent_green);
                } else {
                    snprintf(buf_xml, sizeof(buf_xml), "Config: Scanned from folder files");
                    SetTextColor(mem_dc, th->text_accent_blue);
                }
                RECT rc_t4 = {rc_card.left + 16, rc_card.top + 102, rc_card.right - 16, rc_card.top + 122};
                DrawTextA(mem_dc, buf_xml, -1, &rc_t4, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                char buf_coins[160];
                if (g_open_dlg_data->selected_coins_count > 0) {
                    snprintf(buf_coins, sizeof(buf_coins), "Coins: %d placed", g_open_dlg_data->selected_coins_count);
                } else {
                    snprintf(buf_coins, sizeof(buf_coins), "Coins: None");
                }
                SetTextColor(mem_dc, th->text_secondary);
                RECT rc_t_coins = {rc_card.left + 16, rc_card.top + 124, rc_card.right - 16, rc_card.top + 144};
                DrawTextA(mem_dc, buf_coins, -1, &rc_t_coins, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                SetTextColor(mem_dc, th->text_dim);
                RECT rc_t5_lbl = {rc_card.left + 16, rc_card.top + 148, rc_card.right - 16, rc_card.top + 166};
                DrawTextA(mem_dc, "Folder Location:", -1, &rc_t5_lbl, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

                SelectObject(mem_dc, g_font_mono_regular);
                RECT rc_t5 = {rc_card.left + 16, rc_card.top + 168, rc_card.right - 16, rc_card.bottom - 16};
                DrawTextA(mem_dc, g_open_dlg_data->selected_folder, -1, &rc_t5, DT_WORDBREAK | DT_LEFT | DT_TOP | DT_NOPREFIX);
            } else {
                SetTextColor(mem_dc, th->text_dim);
                SelectObject(mem_dc, g_font_primary_regular);
                RECT rc_empty = {rc_card.left + 20, rc_card.top + 80, rc_card.right - 20, rc_card.bottom - 20};
                DrawTextA(mem_dc, "No canvas folder selected.\n\nPick a folder from the list to open, rename, or delete.",
                          -1, &rc_empty, DT_CENTER | DT_WORDBREAK);
            }

            SelectObject(mem_dc, old_br);
            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT lpmi = (LPMEASUREITEMSTRUCT)lParam;
            if (lpmi->CtlType == ODT_LISTBOX) {
                lpmi->itemHeight = 24;
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc_lb = (HDC)wParam;
            SetTextColor(hdc_lb, th->text_primary);
            SetBkColor(hdc_lb, th->canvas_bg);
            static HBRUSH s_lb_br_light = NULL;
            static HBRUSH s_lb_br_dark = NULL;
            if (!s_lb_br_light) s_lb_br_light = CreateSolidBrush(g_theme_light.canvas_bg);
            if (!s_lb_br_dark)  s_lb_br_dark  = CreateSolidBrush(g_theme_dark.canvas_bg);
            return (LRESULT)((g_current_theme == THEME_DARK) ? s_lb_br_dark : s_lb_br_light);
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_LISTBOX) {
                if (dis->itemID == (UINT)-1) return TRUE;
                bool is_sel = (dis->itemState & ODS_SELECTED) != 0;
                bool is_focused = (GetFocus() == dis->hwndItem) || ((dis->itemState & ODS_FOCUS) != 0);
                bool is_hovered = (g_open_dlg_data && (int)dis->itemID == g_open_dlg_data->hover_idx);
                bool is_dark = (g_current_theme == THEME_DARK);

                draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, is_focused, is_hovered, th->text_accent_blue, th->canvas_bg);

                COLORREF text_id_color = is_sel
                    ? (is_dark ? RGB(255, 255, 255) : RGB(8, 32, 72))
                    : th->text_primary;
                COLORREF text_title_color = is_sel
                    ? (is_dark ? RGB(195, 224, 255) : RGB(32, 68, 128))
                    : th->text_secondary;

                const char *id_str = "";
                const char *title_str = "";
                if (g_open_dlg_data && dis->itemID < (UINT)g_open_dlg_data->entry_count) {
                    id_str = g_open_dlg_data->entries[dis->itemID].name;
                    title_str = g_open_dlg_data->entries[dis->itemID].title;
                }

                SetBkMode(dis->hDC, TRANSPARENT);

                /* 1. Left Text: Canvas ID (Bold Monospace / Primary) */
                HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold);
                SetTextColor(dis->hDC, text_id_color);
                RECT rc_left = dis->rcItem;
                rc_left.left += 10;
                rc_left.right = dis->rcItem.left + 140;
                DrawTextA(dis->hDC, id_str, -1, &rc_left, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

                /* 2. Right Text: Display Title (Regular Secondary Font) */
                SelectObject(dis->hDC, g_font_primary_regular);
                SetTextColor(dis->hDC, text_title_color);
                RECT rc_right = dis->rcItem;
                rc_right.left = dis->rcItem.left + 145;
                rc_right.right = dis->rcItem.right - 10;
                DrawTextA(dis->hDC, title_str, -1, &rc_right, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(dis->hDC, old_f);

                return TRUE;
            }

            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_select = (dis->CtlID == ID_OPEN_BTN_SELECT);

                COLORREF bg_color = is_select ? (is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue)
                                              : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_select ? th->text_accent_blue : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_select ? ((g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255)) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_select ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!g_open_dlg_data) break;

            if (cmd == ID_OPEN_LIST_FOLDERS) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    save_open_canvas_ui_state(false);
                    update_open_canvas_selection_info(hwnd);
                } else if (HIWORD(wParam) == LBN_DBLCLK) {
                    if (g_open_dlg_data->has_selection) {
                        char *dup_folder = _strdup(g_open_dlg_data->selected_folder);
                        DestroyWindow(hwnd);
                        if (dup_folder) {
                            PostMessageA(g_hwnd_main, WM_DEFER_OPEN_CANVAS, 0, (LPARAM)dup_folder);
                        }
                    }
                }
            } else if (cmd == ID_OPEN_BTN_REFRESH) {
                populate_open_canvas_list(hwnd);
            } else if (cmd == ID_OPEN_BTN_RENAME) {
                if (g_open_dlg_data->has_selection && g_open_dlg_data->selected_name[0] != '\0') {
                    show_rename_canvas_dialog(hwnd, g_open_dlg_data->selected_name,
                                              g_open_dlg_data->selected_title,
                                              g_open_dlg_data->selected_folder,
                                              g_open_dlg_data->base_dir);
                } else {
                    show_themed_notice_dialog(hwnd, "Notice", "No Canvas Selected", "Please select a canvas folder from the list first.", 460, 240);
                }
            } else if (cmd == ID_OPEN_BTN_DELETE) {
                if (g_open_dlg_data->has_selection && g_open_dlg_data->selected_name[0] != '\0') {
                    char header[128];
                    snprintf(header, sizeof(header), "Permanently Delete '%s'?", g_open_dlg_data->selected_name);
                    char body[512];
                    snprintf(body, sizeof(body),
                             "Are you sure you want to permanently delete canvas '%s'?\n\n"
                             "This will delete the entire folder and all its files:\n%s\n\n"
                             "This action cannot be undone.",
                             g_open_dlg_data->selected_name, g_open_dlg_data->selected_folder);
                    if (show_themed_confirm_dialog(hwnd, "Confirm Canvas Deletion", header, body, true)) {
                        bool is_active_canvas = (g_has_canvas &&
                            (_stricmp(g_canvas_name, g_open_dlg_data->selected_name) == 0 ||
                             _stricmp(g_canvas_folder, g_open_dlg_data->selected_folder) == 0));

                        if (is_active_canvas) {
                            for (int p = 0; p < MAX_PATHS; ++p) {
                                bezier_path_free(&g_paths[p]);
                            }
                            g_path_count = 0;
                            g_active_path_idx = -1;
                            g_active_node_idx = -1;
                            if (g_has_bg_image) {
                                image_free(&g_canvas_img);
                                g_has_bg_image = false;
                            }
                            g_canvas_name[0] = '\0';
                            g_canvas_folder[0] = '\0';
                            g_has_canvas = false;
                            g_canvas_w = DEFAULT_CANVAS_WIDTH;
                            g_canvas_h = DEFAULT_CANVAS_HEIGHT;
                            g_has_frog = false;
                            g_frog_gx = DEFAULT_CANVAS_WIDTH / 2;
                            g_frog_gy = DEFAULT_CANVAS_HEIGHT / 2;
                            g_treasure_point_count = 0;
                            zupather_reset_all_subpixel_state();
                            for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
                            g_cutout_count = 0;
                            for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
                            g_sprite_count = 0;
                            for (int i = 0; i < g_bg_alpha_count; ++i) free_bgalpha(&g_bg_alphas[i]);
                            g_bg_alpha_count = 0;
                            SetWindowTextA(g_hwnd_main, "ZuPather");
                            update_status_bar();
                            InvalidateRect(g_hwnd_main, NULL, FALSE);
                        }

                        char double_null_path[MAX_PATH + 2];
                        memset(double_null_path, 0, sizeof(double_null_path));
                        strncpy(double_null_path, g_open_dlg_data->selected_folder, MAX_PATH);

                        SHFILEOPSTRUCTA sfop;
                        memset(&sfop, 0, sizeof(sfop));
                        sfop.hwnd = hwnd;
                        sfop.wFunc = FO_DELETE;
                        sfop.pFrom = double_null_path;
                        sfop.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
                        int res = SHFileOperationA(&sfop);

                        if (res == 0 && !sfop.fAnyOperationsAborted) {
                            populate_open_canvas_list(hwnd);
                        } else {
                            show_themed_notice_dialog(hwnd, "Delete Failed", "Folder Deletion Error",
                                "Failed to delete canvas folder.\nMake sure the folder is not in use by another program.", 480, 250);
                        }
                    }
                } else {
                    show_themed_notice_dialog(hwnd, "Notice", "No Canvas Selected", "Please select a canvas folder from the list first.", 460, 240);
                }
            } else if (cmd == ID_OPEN_BTN_SELECT) {
                if (g_open_dlg_data->has_selection) {
                    char *dup_folder = _strdup(g_open_dlg_data->selected_folder);
                    DestroyWindow(hwnd);
                    if (dup_folder) {
                        PostMessageA(g_hwnd_main, WM_DEFER_OPEN_CANVAS, 0, (LPARAM)dup_folder);
                    }
                } else {
                    show_themed_notice_dialog(hwnd, "Notice", "No Canvas Selected", "Please select a canvas folder from the list first.", 460, 240);
                }
            } else if (cmd == ID_OPEN_BTN_CANCEL) {
                DestroyWindow(hwnd);
            }
            break;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (g_active_modal_dlg == hwnd) g_active_modal_dlg = NULL;
            if (g_open_dlg_data) {
                save_open_canvas_ui_state(true);
                free(g_open_dlg_data);
                g_open_dlg_data = NULL;
            }
            EnableWindow(g_hwnd_main, TRUE);
            SetFocus(g_hwnd_main);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_open_canvas_dialog(HWND parent_hwnd) {
    if (g_open_dlg_data) {
        SetFocus(g_open_dlg_data->hwnd_dlg);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = OpenCanvasModalProc;
    wc.hInstance     = hinst;
    wc.lpszClassName = "ZuPatherOpenCanvasModal";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    ZupatherClayOpenCanvasLayout clay;
    zupather_clay_layout_open_canvas(680, 420, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent;
    GetWindowRect(parent_hwnd, &rc_parent);
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    g_open_dlg_data = (OpenCanvasDlgData*)calloc(1, sizeof(OpenCanvasDlgData));

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherOpenCanvasModal", "Open Canvas Project",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    g_open_dlg_data->hwnd_dlg = hwnd_dlg;
    EnableWindow(parent_hwnd, FALSE);

    /* ListBox */
    g_open_dlg_data->hwnd_list = CreateWindowExA(
        0, "LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        clay.rc_list.left, clay.rc_list.top,
        clay.rc_list.right - clay.rc_list.left,
        clay.rc_list.bottom - clay.rc_list.top,
        hwnd_dlg, (HMENU)ID_OPEN_LIST_FOLDERS, hinst, NULL
    );
    SendMessage(g_open_dlg_data->hwnd_list, LB_SETITEMHEIGHT, 0, 24);
    apply_control_dark_mode(g_open_dlg_data->hwnd_list, g_current_theme == THEME_DARK);
    g_open_dlg_data->hover_idx = -1;
    g_open_dlg_data->orig_list_proc = (WNDPROC)SetWindowLongPtrA(
        g_open_dlg_data->hwnd_list, GWLP_WNDPROC, (LONG_PTR)OpenCanvasListSubclassProc
    );

    /* Bottom action buttons */
    g_open_dlg_data->hwnd_btn_select = CreateWindowA(
        "BUTTON", "Select as Canvas", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_select.left, clay.rc_btn_select.top,
        clay.rc_btn_select.right - clay.rc_btn_select.left,
        clay.rc_btn_select.bottom - clay.rc_btn_select.top,
        hwnd_dlg, (HMENU)ID_OPEN_BTN_SELECT, hinst, NULL
    );
    g_open_dlg_data->hwnd_btn_rename = CreateWindowA(
        "BUTTON", "Rename", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_rename.left, clay.rc_btn_rename.top,
        clay.rc_btn_rename.right - clay.rc_btn_rename.left,
        clay.rc_btn_rename.bottom - clay.rc_btn_rename.top,
        hwnd_dlg, (HMENU)ID_OPEN_BTN_RENAME, hinst, NULL
    );
    g_open_dlg_data->hwnd_btn_delete = CreateWindowA(
        "BUTTON", "Delete", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_delete.left, clay.rc_btn_delete.top,
        clay.rc_btn_delete.right - clay.rc_btn_delete.left,
        clay.rc_btn_delete.bottom - clay.rc_btn_delete.top,
        hwnd_dlg, (HMENU)ID_OPEN_BTN_DELETE, hinst, NULL
    );
    g_open_dlg_data->hwnd_btn_refresh = CreateWindowA(
        "BUTTON", "Refresh", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_refresh.left, clay.rc_btn_refresh.top,
        clay.rc_btn_refresh.right - clay.rc_btn_refresh.left,
        clay.rc_btn_refresh.bottom - clay.rc_btn_refresh.top,
        hwnd_dlg, (HMENU)ID_OPEN_BTN_REFRESH, hinst, NULL
    );
    g_open_dlg_data->hwnd_btn_cancel = CreateWindowA(
        "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
        clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
        clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
        hwnd_dlg, (HMENU)ID_OPEN_BTN_CANCEL, hinst, NULL
    );

    populate_open_canvas_list(hwnd_dlg);
    SetFocus(g_open_dlg_data->hwnd_list);
}

void prompt_change_background_image(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }

    OPENFILENAMEA ofn;
    char filepath[MAX_PATH] = {0};
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
    ofn.lpstrFile   = filepath;
    ofn.nMaxFile    = sizeof(filepath);
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

    if (GetOpenFileNameA(&ofn)) {
        if (g_active_edit_variant[0] && g_canvas_folder[0]) {
            /* Per-skin background override: copy into g_canvas_folder and update <Image value="..." when="<skin>" /> */
            char ext[16] = {0};
            image_get_extension(filepath, ext, sizeof(ext));
            if (!ext[0]) snprintf(ext, sizeof(ext), "jpg");
            char stem[96];
            snprintf(stem, sizeof(stem), "%s_%s", g_canvas_name[0] ? g_canvas_name : "level", g_active_edit_variant);
            char dest_path[MAX_PATH];
            snprintf(dest_path, sizeof(dest_path), "%s\\%s.%s", g_canvas_folder, stem, ext);
            bool same_file = zupather_paths_equal(filepath, dest_path);
            if (!same_file && !CopyFileA(filepath, dest_path, FALSE)) {
                show_themed_notice_dialog(hwnd, "Error", "Failed to Copy Media", "Failed to copy the selected media file into the canvas folder.", 460, 240);
                return;
            }
            CanvasImage test_img;
            memset(&test_img, 0, sizeof(test_img));
            if (!image_load_from_file(dest_path, &test_img)) {
                show_themed_notice_dialog(hwnd, "Error", "Failed to Load Media", "Failed to load the selected media file.", 460, 240);
                return;
            }
            image_free(&test_img);

            undo_ensure_baseline();
            bool updated = false;
            for (int i = 0; i < g_level_variant_count; ++i) {
                if (_stricmp(g_level_variants[i].id, g_active_edit_variant) == 0 && (g_level_variants[i].ov_flags & EVF_IMAGE)) {
                    snprintf(g_level_variants[i].image, sizeof(g_level_variants[i].image), "%s", stem);
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
                    if (g_extravar_rules[i].kind == EVR_IMAGE && _stricmp(g_extravar_rules[i].when_expr, g_active_edit_variant) == 0) {
                        snprintf(g_extravar_rules[i].str_val, sizeof(g_extravar_rules[i].str_val), "%s", stem);
                        g_extravar_rules[i].flags |= EVF_IMAGE;
                        updated = true;
                        break;
                    }
                }
            }
            if (!updated && g_extravar_rule_count < MAX_EXTRAVAR_RULES) {
                LevelExtraVarRule r;
                memset(&r, 0, sizeof(r));
                r.kind = EVR_IMAGE;
                r.flags = EVF_IMAGE;
                snprintf(r.str_val, sizeof(r.str_val), "%s", stem);
                snprintf(r.when_expr, sizeof(r.when_expr), "%s", g_active_edit_variant);
                g_extravar_rules[g_extravar_rule_count++] = r;
            }
            zupather_clear_variant_bg_override();
            zupather_refresh_active_variant_preview();
            invalidate_hud_cache();
            update_status_bar();
            InvalidateRect(hwnd, NULL, FALSE);
            undo_snapshot_capture("Change Skin Background");
            return;
        }
        CanvasImage new_img;
        if (image_load_from_file(filepath, &new_img)) {
            undo_ensure_baseline();
            if (g_has_bg_image) {
                image_free(&g_canvas_img);
            }
            g_canvas_img = new_img;
            g_has_bg_image = true;
            update_status_bar();
            InvalidateRect(hwnd, NULL, FALSE);
            undo_snapshot_capture("Change Background");

            if (new_img.is_video) {
                show_video_load_warning(hwnd);
            } else {
                char ext[16] = {0};
                image_get_extension(filepath, ext, sizeof(ext));
                if (_stricmp(ext, "webp") == 0) {
                    show_webp_patch_warning(hwnd);
                }
            }
        } else {
            show_themed_notice_dialog(hwnd, "Error", "Failed to Load Media", "Failed to load the selected media file.", 460, 240);
        }
    }
}

/* ========================================================================= */
/* Custom Themed Notice & Warning Modal Dialog                               */
/* Supports Dark / Light Theme, English Text, and DWM Title Bar Attributes   */
/* ========================================================================= */
#define ID_NOTICE_BTN_OK     101
#define ID_NOTICE_BTN_CANCEL 102

typedef struct {
    HWND                    hwnd_dlg;
    HWND                    hwnd_btn_ok;
    HWND                    hwnd_btn_cancel;
    const char             *title;
    const char             *header;
    const char             *body;
    int                     dlg_w;
    int                     dlg_h;
    int                     client_w;
    int                     client_h;
    int                     hdr_h;
    int                     body_h;
    bool                    has_cancel;
    bool                    result;
    bool                    is_done;
    bool                    show_checkboxes;
    bool                    chk_session_checked;
    bool                    chk_perm_checked;
    RECT                    rc_chk_session;
    RECT                    rc_chk_perm;
    ZupatherClayModalLayout clay_layout;
} ThemedNoticeData;

static void draw_dialog_dual_checkboxes(
    HDC hdc,
    const ThemeColors *th,
    int x,
    int y,
    int right,
    bool chk_session,
    bool chk_perm,
    RECT *out_rc_session,
    RECT *out_rc_perm
) {
    bool is_dark = (g_current_theme == THEME_DARK);
    HFONT hfont_chk = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(hdc, hfont_chk);
    SetBkMode(hdc, TRANSPARENT);

    int box_sz = 14;
    int line_h = 20;
    int gap_inner = 4;

    /* If permanent suppression is active, session suppression is automatically locked active (50% opacity) */
    bool session_locked = chk_perm;
    bool effective_chk_session = session_locked ? true : chk_session;

    /* Checkbox 1: Session */
    int y1 = y;
    int box_y1 = y1 + (line_h - box_sz) / 2;
    RECT rc_box1 = { x, box_y1, x + box_sz, box_y1 + box_sz };

    COLORREF box_bg1 = session_locked
        ? (is_dark ? RGB(22, 27, 36) : RGB(235, 238, 242))
        : (is_dark ? RGB(24, 32, 47) : RGB(255, 255, 255));
    COLORREF box_bd1 = session_locked
        ? (is_dark ? RGB(58, 68, 84) : RGB(180, 188, 198))
        : (is_dark ? RGB(100, 120, 150) : th->btn_border);
    COLORREF chk_pen_col1 = session_locked
        ? (is_dark ? RGB(50, 95, 145) : RGB(110, 155, 210))
        : (is_dark ? RGB(80, 170, 250) : RGB(20, 100, 210));
    COLORREF txt_col1 = session_locked
        ? (is_dark ? RGB(115, 125, 140) : RGB(130, 140, 155))
        : (is_dark ? RGB(220, 228, 242) : RGB(30, 40, 55));

    HBRUSH br1 = CreateSolidBrush(box_bg1);
    HPEN pen1 = CreatePen(PS_SOLID, 1, box_bd1);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br1);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen1);
    Rectangle(hdc, rc_box1.left, rc_box1.top, rc_box1.right, rc_box1.bottom);

    if (effective_chk_session) {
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

    SetTextColor(hdc, txt_col1);
    RECT rc_txt1 = { x + box_sz + 8, y1, right, y1 + line_h };
    DrawTextA(hdc, "Don't show this warning again this session", -1, &rc_txt1, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);

    if (out_rc_session) {
        out_rc_session->left = x;
        out_rc_session->top = y1;
        out_rc_session->right = right;
        out_rc_session->bottom = y1 + line_h;
    }

    /* Checkbox 2: Permanent */
    int y2 = y1 + line_h + gap_inner;
    int box_y2 = y2 + (line_h - box_sz) / 2;
    RECT rc_box2 = { x, box_y2, x + box_sz, box_y2 + box_sz };
    COLORREF box_bg2 = is_dark ? RGB(24, 32, 47) : RGB(255, 255, 255);
    COLORREF box_bd2 = is_dark ? RGB(100, 120, 150) : th->btn_border;
    COLORREF txt_col2 = is_dark ? RGB(220, 228, 242) : RGB(30, 40, 55);

    HBRUSH br2 = CreateSolidBrush(box_bg2);
    HPEN pen2 = CreatePen(PS_SOLID, 1, box_bd2);
    old_br = (HBRUSH)SelectObject(hdc, br2);
    old_pen = (HPEN)SelectObject(hdc, pen2);
    Rectangle(hdc, rc_box2.left, rc_box2.top, rc_box2.right, rc_box2.bottom);

    if (chk_perm) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, is_dark ? RGB(80, 170, 250) : RGB(20, 100, 210));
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

    if (out_rc_perm) {
        out_rc_perm->left = x;
        out_rc_perm->top = y2;
        out_rc_perm->right = right;
        out_rc_perm->bottom = y2 + line_h;
    }

    SelectObject(hdc, old_f);
}

static LRESULT CALLBACK ThemedNoticeModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    ThemedNoticeData *data = (ThemedNoticeData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (ThemedNoticeData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            if (data) data->hwnd_dlg = hwnd;

            HINSTANCE hinst = GetModuleHandle(NULL);
            HWND btn_ok = CreateWindowA(
                "BUTTON", "OK",
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 92, 28, hwnd, (HMENU)ID_NOTICE_BTN_OK, hinst, NULL
            );
            if (data) data->hwnd_btn_ok = btn_ok;

            if (data && data->has_cancel) {
                HWND btn_cancel = CreateWindowA(
                    "BUTTON", "Cancel",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                    0, 0, 92, 28, hwnd, (HMENU)ID_NOTICE_BTN_CANCEL, hinst, NULL
                );
                if (data) data->hwnd_btn_cancel = btn_cancel;
            }

            if (data && data->clay_layout.dialog_height > 0) {
                SetWindowPos(btn_ok, NULL, data->clay_layout.rc_btn_primary.left, data->clay_layout.rc_btn_primary.top,
                             data->clay_layout.rc_btn_primary.right - data->clay_layout.rc_btn_primary.left,
                             data->clay_layout.rc_btn_primary.bottom - data->clay_layout.rc_btn_primary.top, SWP_NOZORDER);
                if (data->has_cancel && data->hwnd_btn_cancel) {
                    SetWindowPos(data->hwnd_btn_cancel, NULL, data->clay_layout.rc_btn_cancel.left, data->clay_layout.rc_btn_cancel.top,
                                 data->clay_layout.rc_btn_cancel.right - data->clay_layout.rc_btn_cancel.left,
                                 data->clay_layout.rc_btn_cancel.bottom - data->clay_layout.rc_btn_cancel.top, SWP_NOZORDER);
                }
            }
            return 0;
        }

        case WM_SIZE: {
            if (data && data->hwnd_btn_ok) {
                int cw = LOWORD(lParam);
                int ch = HIWORD(lParam);
                zupather_clay_layout_modal(cw, data->hdr_h, data->body_h, data->show_checkboxes, data->has_cancel, 92, 28, &data->clay_layout);
                SetWindowPos(data->hwnd_btn_ok, NULL, data->clay_layout.rc_btn_primary.left, data->clay_layout.rc_btn_primary.top,
                             data->clay_layout.rc_btn_primary.right - data->clay_layout.rc_btn_primary.left,
                             data->clay_layout.rc_btn_primary.bottom - data->clay_layout.rc_btn_primary.top, SWP_NOZORDER);
                if (data->has_cancel && data->hwnd_btn_cancel) {
                    SetWindowPos(data->hwnd_btn_cancel, NULL, data->clay_layout.rc_btn_cancel.left, data->clay_layout.rc_btn_cancel.top,
                                 data->clay_layout.rc_btn_cancel.right - data->clay_layout.rc_btn_cancel.left,
                                 data->clay_layout.rc_btn_cancel.bottom - data->clay_layout.rc_btn_cancel.top, SWP_NOZORDER);
                }
            }
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }

        case WM_LBUTTONUP: {
            if (data && data->show_checkboxes) {
                POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                if (PtInRect(&data->clay_layout.rc_chk_session, pt)) {
                    if (!data->chk_perm_checked) {
                        data->chk_session_checked = !data->chk_session_checked;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (PtInRect(&data->clay_layout.rc_chk_perm, pt)) {
                    data->chk_perm_checked = !data->chk_perm_checked;
                    if (data->chk_perm_checked) {
                        data->chk_session_checked = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            break;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc_client;
            GetClientRect(hwnd, &rc_client);

            bool is_dark = (g_current_theme == THEME_DARK);

            /* Fill solid background matching active theme */
            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc_client, bg_brush);
            DeleteObject(bg_brush);

            if (data) {
                /* Accent circular info / warning badge on the left */
                bool is_warn = data->has_cancel;
                COLORREF badge_col = is_warn ? (is_dark ? RGB(229, 140, 30) : RGB(210, 120, 20)) : th->text_accent_blue;
                const char *badge_symbol = is_warn ? "!" : "i";

                HBRUSH badge_brush = CreateSolidBrush(badge_col);
                HPEN null_pen = (HPEN)GetStockObject(NULL_PEN);
                HPEN old_pen = (HPEN)SelectObject(hdc, null_pen);
                HBRUSH old_brush = (HBRUSH)SelectObject(hdc, badge_brush);
                Ellipse(hdc, data->clay_layout.rc_badge.left, data->clay_layout.rc_badge.top,
                             data->clay_layout.rc_badge.right, data->clay_layout.rc_badge.bottom);
                SelectObject(hdc, old_brush);
                SelectObject(hdc, old_pen);
                DeleteObject(badge_brush);

                /* Glyph centered inside the badge */
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(255, 255, 255));
                HFONT hfont_icon = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                HFONT old_font = (HFONT)SelectObject(hdc, hfont_icon);
                RECT rc_icon = data->clay_layout.rc_badge;
                rc_icon.bottom -= 2;
                DrawTextA(hdc, badge_symbol, -1, &rc_icon, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

                /* Header Title */
                SetTextColor(hdc, th->text_primary);
                HFONT hfont_hdr = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                SelectObject(hdc, hfont_hdr);
                if (data->header) {
                    DrawTextA(hdc, data->header, -1, &data->clay_layout.rc_header, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                }

                /* Multi-line Body text */
                SetTextColor(hdc, th->text_secondary);
                HFONT hfont_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                SelectObject(hdc, hfont_body);
                if (data->body) {
                    DrawTextA(hdc, data->body, -1, &data->clay_layout.rc_body, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                }

                /* Dual Checkboxes */
                if (data->show_checkboxes) {
                    draw_dialog_dual_checkboxes(hdc, th,
                                                data->clay_layout.rc_chk_session.left,
                                                data->clay_layout.rc_chk_session.top,
                                                data->clay_layout.rc_chk_session.right,
                                                data->chk_session_checked, data->chk_perm_checked,
                                                &data->clay_layout.rc_chk_session,
                                                &data->clay_layout.rc_chk_perm);
                }

                SelectObject(hdc, old_font);
            }

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_cancel = (dis->CtlID == ID_NOTICE_BTN_CANCEL);

                COLORREF bg_color;
                COLORREF border_color;
                COLORREF text_color;

                if (is_cancel) {
                    bg_color = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    border_color = th->btn_border;
                    text_color = th->btn_text;
                } else {
                    bg_color = is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue;
                    border_color = bg_color;
                    text_color = (g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255);
                }

                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, border_color);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_color);
                HFONT hfont_btn = (!is_cancel && g_font_primary_bold) ? g_font_primary_bold : (g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
                HFONT old_font = (HFONT)SelectObject(dis->hDC, hfont_btn);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                SelectObject(dis->hDC, old_font);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (cmd == ID_NOTICE_BTN_OK || cmd == IDOK) {
                if (data) {
                    data->result = true;
                    data->is_done = true;
                }
                DestroyWindow(hwnd);
                return 0;
            } else if (cmd == ID_NOTICE_BTN_CANCEL || cmd == IDCANCEL) {
                if (data) {
                    data->result = false;
                    data->is_done = true;
                }
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            if (data) {
                data->result = false;
                data->is_done = true;
            }
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (data) data->is_done = true;
            PostMessageA(hwnd, WM_NULL, 0, 0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

bool show_themed_notice_dialog_ex(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    int dlg_w,
    int dlg_h,
    bool has_cancel
) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = ThemedNoticeModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherNoticeModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    if ((title && (strstr(title, "Error") || strstr(title, "Failed") || strstr(title, "Corrupted") || strstr(title, "Malformed") || strstr(title, "Invalid"))) ||
        (header && (strstr(header, "Error") || strstr(header, "Failed") || strstr(header, "Corrupted") || strstr(header, "Malformed") || strstr(header, "Invalid")))) {
        log_app_error("DIALOG", "%s | %s - %s", title ? title : "", header ? header : "", body ? body : "");
    }

    if (dlg_w <= 0) dlg_w = 560;

    /* Measure header and body to fit dialog height perfectly with balanced button distance */
    int client_w = dlg_w;
    int icon_x = 22;
    int icon_y = 20;
    int icon_d = 36;
    int text_x = icon_x + icon_d + 16;
    int text_r = client_w - 24;
    int text_w = text_r - text_x;
    if (text_w < 120) text_w = 120;

    HDC screen_dc = GetDC(NULL);
    HFONT hfont_hdr = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(screen_dc, hfont_hdr);
    RECT rc_calc_hdr = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (header && header[0]) ? header : "", -1, &rc_calc_hdr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int hdr_h = rc_calc_hdr.bottom - rc_calc_hdr.top;
    if (hdr_h < 24) hdr_h = 24;

    HFONT hfont_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    SelectObject(screen_dc, hfont_body);
    RECT rc_calc_b = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (body && body[0]) ? body : "", -1, &rc_calc_b, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int body_h = rc_calc_b.bottom - rc_calc_b.top;
    SelectObject(screen_dc, old_f);
    ReleaseDC(NULL, screen_dc);

    int content_bottom = icon_y + hdr_h + 10 + body_h;
    if (content_bottom < icon_y + icon_d) content_bottom = icon_y + icon_d;

    /* Distance from last text line to button: 22px; button height: 28px; bottom margin: 24px */
    ZupatherClayModalLayout clay_layout;
    zupather_clay_layout_modal(client_w, hdr_h, body_h, false, has_cancel, 92, 28, &clay_layout);
    int client_h = clay_layout.dialog_height;

    RECT rc_dlg = {0, 0, client_w, client_h};
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_dlg_w = rc_dlg.right - rc_dlg.left;
    int final_dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - final_dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - final_dlg_h) / 2;

    ThemedNoticeData data;
    memset(&data, 0, sizeof(data));
    data.title = title;
    data.header = header;
    data.body = body;
    data.dlg_w = final_dlg_w;
    data.dlg_h = final_dlg_h;
    data.client_w = client_w;
    data.client_h = client_h;
    data.hdr_h = hdr_h;
    data.body_h = body_h;
    data.clay_layout = clay_layout;
    data.has_cancel = has_cancel;
    data.result = false;
    data.is_done = false;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherNoticeModal",
        (title && title[0]) ? title : "Notice",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, final_dlg_w, final_dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    if (data.hwnd_btn_ok) {
        SetFocus(data.hwnd_btn_ok);
    }

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_RETURN) {
                data.result = true;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            } else if (msg.wParam == VK_ESCAPE) {
                data.result = false;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }

    return data.result;
}

void show_themed_notice_dialog(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    int dlg_w,
    int dlg_h
) {
    show_themed_notice_dialog_ex(parent_hwnd, title, header, body, dlg_w, dlg_h, false);
}

bool show_themed_notice_dialog_with_checkbox(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    int dlg_w,
    int dlg_h,
    bool has_cancel,
    bool *out_chk_session,
    bool *out_chk_perm
) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = ThemedNoticeModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherNoticeModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    if (dlg_w <= 0) dlg_w = 560;

    int client_w = dlg_w;
    int icon_x = 22;
    int icon_y = 20;
    int icon_d = 36;
    int text_x = icon_x + icon_d + 16;
    int text_r = client_w - 20;
    int text_w = text_r - text_x;
    if (text_w < 120) text_w = 120;

    HDC screen_dc = GetDC(NULL);
    HFONT hfont_hdr = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(screen_dc, hfont_hdr);
    RECT rc_calc_hdr = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (header && header[0]) ? header : "", -1, &rc_calc_hdr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int hdr_h = rc_calc_hdr.bottom - rc_calc_hdr.top;
    if (hdr_h < 24) hdr_h = 24;

    HFONT hfont_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    SelectObject(screen_dc, hfont_body);
    RECT rc_calc_b = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (body && body[0]) ? body : "", -1, &rc_calc_b, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int body_h = rc_calc_b.bottom - rc_calc_b.top;
    SelectObject(screen_dc, old_f);
    ReleaseDC(NULL, screen_dc);

    int content_bottom = icon_y + hdr_h + 8 + body_h;
    if (content_bottom < icon_y + icon_d) content_bottom = icon_y + icon_d;

    /* V3 Proportional Spacing:
       Body to Checkbox 1: 14px
       Checkbox 1: 16px
       Checkbox 1 to Checkbox 2: 4px
       Checkbox 2: 16px
       Checkbox 2 to Buttons: 16px
       Button Height: 28px
       Bottom Margin: 20px
       Total below body = 14 + 16 + 4 + 16 + 16 + 28 + 20 = 114px
    */
    bool has_cancel_btn = has_cancel;
    ZupatherClayModalLayout clay_layout;
    zupather_clay_layout_modal(client_w, hdr_h, body_h, true, has_cancel_btn, 92, 28, &clay_layout);
    int client_h = clay_layout.dialog_height;

    RECT rc_dlg = {0, 0, client_w, client_h};
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_dlg_w = rc_dlg.right - rc_dlg.left;
    int final_dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - final_dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - final_dlg_h) / 2;

    ThemedNoticeData data;
    memset(&data, 0, sizeof(data));
    data.title = title;
    data.header = header;
    data.body = body;
    data.dlg_w = final_dlg_w;
    data.dlg_h = final_dlg_h;
    data.client_w = client_w;
    data.client_h = client_h;
    data.hdr_h = hdr_h;
    data.body_h = body_h;
    data.clay_layout = clay_layout;
    data.has_cancel = has_cancel;
    data.result = false;
    data.is_done = false;
    data.show_checkboxes = true;
    data.chk_session_checked = false;
    data.chk_perm_checked = false;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherNoticeModal",
        (title && title[0]) ? title : "Warning",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, final_dlg_w, final_dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    if (data.hwnd_btn_ok) {
        SetFocus(data.hwnd_btn_ok);
    }

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_RETURN) {
                data.result = true;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            } else if (msg.wParam == VK_ESCAPE) {
                data.result = false;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }

    if (out_chk_session) *out_chk_session = data.chk_session_checked;
    if (out_chk_perm) *out_chk_perm = data.chk_perm_checked;

    return data.result;
}

void show_video_load_warning(HWND hwnd_parent) {
    const char *title = "Video Media Notice - ZuPather";
    const char *header = "Video Animation File Loaded";
    const char *body =
        "1. Audio in video files is NOT loaded or saved (only visual video frames are processed).\n\n"
        "2. Vanilla Zuma Deluxe does NOT support video or WebP files. In-game disk-streaming playback is supported in Zuma.exe patched with \"ZuCompleluxe\" (bin\\modules\\zumawebploader.dll & zumawebpplayer.dll) and in \"Zuma Compleluxe\".\n\n"
        "3. When saving the canvas project, video media will be exported as full-duration Animated WebP (.webp).\n\n"
        "4. The video will play in a continuous loop on the canvas.";

    show_themed_notice_dialog_ex(hwnd_parent, title, header, body, 580, 390, false);
}

bool show_webp_patch_warning_ex(HWND hwnd_parent, bool allow_cancel) {
    if (is_warning_suppressed_webp()) {
        return true;
    }
    const char *title = "WebP Compatibility - ZuCompleluxe";
    const char *header = "Animated WebP Compatibility Notice";
    const char *body =
        "WebP format (specifically Animated WebP) is supported in Zuma.exe patched with the \"ZuCompleluxe\" framework (bin\\modules\\zumawebploader.dll & zumawebpplayer.dll) and in \"Zuma Compleluxe\".\n\n"
        "Original vanilla Zuma Deluxe only supports standard formats (.jpg, .png, .gif) and does not natively read WebP images.\n\n"
        "ZuCompleluxe streams Animated WebP frames directly from disk with constant low RAM usage regardless of animation length. Please ensure your target game is patched with ZuCompleluxe to play WebP assets in-game.";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(hwnd_parent, title, header, body, 560, 0, allow_cancel, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_webp_perm = true;
            g_suppress_warn_webp_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_webp_session = true;
        }
    }
    return res;
}

void show_webp_patch_warning(HWND hwnd_parent) {
    show_webp_patch_warning_ex(hwnd_parent, false);
}

bool show_animation_flatten_warning(HWND hwnd_parent, const char *asset_names, bool allow_cancel) {
    char body[1536];
    snprintf(
        body, sizeof(body),
        "The following media assets contain multiple animation frames or video streams, but the selected export format is a static image (*.png / *.jpg / *.gif):\n\n"
        "%s\n"
        "Animation will NOT play in-game, and only the first still frame will be exported as the static replacement image.\n\n"
        "If you wish to preserve in-game animation, select the *.webp format and use Zuma.exe patched with ZuCompleluxe (bin\\modules\\zumawebploader.dll & zumawebpplayer.dll).",
        (asset_names && asset_names[0]) ? asset_names : "- Background Image\n"
    );

    const char *title = "Static Image Conversion Warning";
    const char *header = "Animated Media Flattened to Still Image";
    return show_themed_notice_dialog_ex(hwnd_parent, title, header, body, 580, 390, allow_cancel);
}

bool show_extra_paths_warning_ex(HWND hwnd_parent, int path_count, bool allow_cancel) {
    if (is_warning_suppressed_extra_paths()) {
        return true;
    }
    char body[1024];
    snprintf(
        body, sizeof(body),
        "This level contains %d curve paths (tracks).\n\n"
        "1. Vanilla Zuma Deluxe natively only supports up to 3 curve paths per level (curve, curve2, curve3). Any 4th curve or beyond is completely ignored by vanilla Zuma.exe.\n\n"
        "2. Having 4 to 10 curve paths (extra tracks) is supported when using Zuma.exe patched with the \"ZuCompleluxe\" framework (modules\\zumaextrapath.dll) or playing on the upcoming \"Zuma Compleluxe\" mod.\n\n"
        "3. ZuCompleluxe is hosted on GitHub and will be released to the public alongside the official release of the \"Zuma Compleluxe\" mod, which is currently in active development.\n\n"
        "Please ensure your target game is patched with ZuCompleluxe to play all %d curve tracks in-game.",
        path_count,
        path_count
    );

    const char *title = "Extra Paths Compatibility - ZuCompleluxe";
    const char *header = "Multi-Track Level Compatibility (4 to 10 Paths)";
    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(hwnd_parent, title, header, body, 580, 0, allow_cancel, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_extra_paths_perm = true;
            g_suppress_warn_extra_paths_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_extra_paths_session = true;
        }
    }
    return res;
}

void show_extra_paths_warning(HWND hwnd_parent, int path_count) {
    show_extra_paths_warning_ex(hwnd_parent, path_count, false);
}

bool show_path_limit_warning_ex(HWND hwnd_parent, int total_count, bool is_import) {
    if (is_warning_suppressed_path_limit()) {
        return true;
    }
    char body[1024];
    if (is_import) {
        int excess = total_count - 10;
        snprintf(
            body, sizeof(body),
            "The imported file contains %d curve paths (tracks).\n\n"
            "1. The ZuCompleluxe framework (modules\\zumaextrapath.dll) and Zuma Compleluxe support a maximum limit of 10 curve tracks per level.\n\n"
            "2. Vanilla Zuma Deluxe natively only reads up to 3 paths, while ZuCompleluxe expands capacity up to 10 paths.\n\n"
            "3. Only the first 10 paths will be preserved. Paths #11 onwards (%d excess path%s) will be automatically removed.\n\n"
            "Click Proceed to keep the first 10 paths, or Cancel to abort.",
            total_count,
            excess,
            excess > 1 ? "s" : ""
        );
    } else {
        snprintf(
            body, sizeof(body),
            "You have reached the maximum limit of 10 curve paths (tracks).\n\n"
            "1. The ZuCompleluxe framework (modules\\zumaextrapath.dll) and Zuma Compleluxe support a maximum of 10 curve tracks per level (curve, curve2..curve10).\n\n"
            "2. Vanilla Zuma Deluxe natively only supports up to 3 paths, ignoring any 4th track onwards.\n\n"
            "3. Adding an 11th path or beyond exceeds the engine allocation limit and has been blocked.\n\n"
            "To create or split another path, please delete one of your existing paths first."
        );
    }

    const char *title = "Curve Path Limit - ZuCompleluxe";
    const char *header = "Maximum 10 Curve Paths Limit";
    bool chk_sess = false;
    bool chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(
        hwnd_parent, title, header, body, 580, 0, is_import, &chk_sess, &chk_perm
    );
    if (chk_sess) g_suppress_warn_path_limit_session = true;
    if (chk_perm) {
        g_suppress_warn_path_limit_perm = true;
        save_zuma_config();
    }
    return res;
}

void show_path_limit_warning(HWND hwnd_parent) {
    show_path_limit_warning_ex(hwnd_parent, 11, false);
}

void show_import_path_limit_warning(HWND hwnd_parent, int canvas_count, int imported_count, bool replace) {
    char body[1024];

    if (replace) {
        int excess = imported_count - 10;
        if (canvas_count > 0) {
            snprintf(
                body, sizeof(body),
                "The imported SVG file contains %d curve paths (tracks):\n\n"
                "- Canvas project paths: Replaced (%d existing track%s cleared)\n"
                "- Imported SVG tracks: %d paths\n"
                "- Total resulting tracks: %d paths (exceeds limit by %d)\n\n"
                "Path Handling & Resolution:\n"
                "The ZuCompleluxe framework and Zuma Compleluxe support up to 10 curve tracks per level (vanilla Zuma Deluxe natively only reads up to 3). Only the first 10 paths from the imported SVG (tracks #1 to #10) will be kept. The remaining %d excess path%s (tracks #11 to #%d) will be automatically discarded.\n\n"
                "Click OK to proceed with the preserved 10 tracks.",
                imported_count,
                canvas_count, canvas_count > 1 ? "s" : "",
                imported_count,
                imported_count, excess,
                excess, excess > 1 ? "s" : "", imported_count
            );
        } else {
            snprintf(
                body, sizeof(body),
                "The imported SVG file contains %d curve paths (tracks):\n\n"
                "- Canvas project paths: None (0 existing tracks)\n"
                "- Imported SVG tracks: %d paths\n"
                "- Total resulting tracks: %d paths (exceeds limit by %d)\n\n"
                "Path Handling & Resolution:\n"
                "The ZuCompleluxe framework and Zuma Compleluxe support up to 10 curve tracks per level (vanilla Zuma Deluxe natively only reads up to 3). Only the first 10 paths from the imported SVG (tracks #1 to #10) will be kept. The remaining %d excess path%s (tracks #11 to #%d) will be automatically discarded.\n\n"
                "Click OK to proceed with the preserved 10 tracks.",
                imported_count,
                imported_count,
                imported_count, excess,
                excess, excess > 1 ? "s" : "", imported_count
            );
        }
    } else {
        /* Append mode */
        int total = canvas_count + imported_count;
        int can_add = 10 - canvas_count;
        if (can_add < 0) can_add = 0;
        int excess = imported_count - can_add;

        if (can_add > 0) {
            snprintf(
                body, sizeof(body),
                "The combined curve tracks exceed the maximum limit of 10 paths:\n\n"
                "- Canvas project currently has: %d path%s\n"
                "- Imported SVG file contains: %d path%s\n"
                "- Total combined tracks: %d paths (exceeds limit by %d)\n\n"
                "Path Handling & Resolution:\n"
                "All %d existing path%s in the canvas will be kept. To comply with the 10-path limit, only the first %d path%s from the imported SVG will be added (SVG tracks #1 to #%d). The remaining %d path%s from the SVG (SVG tracks #%d to #%d) will be automatically discarded.\n\n"
                "Click OK to proceed with the preserved 10 tracks.",
                canvas_count, canvas_count > 1 ? "s" : "",
                imported_count, imported_count > 1 ? "s" : "",
                total, excess,
                canvas_count, canvas_count > 1 ? "s" : "",
                can_add, can_add > 1 ? "s" : "", can_add,
                excess, excess > 1 ? "s" : "", can_add + 1, imported_count
            );
        } else {
            /* Canvas already had 10 paths */
            snprintf(
                body, sizeof(body),
                "The canvas project already has %d curve paths (the maximum limit):\n\n"
                "- Canvas project currently has: %d paths\n"
                "- Imported SVG file contains: %d path%s\n"
                "- Total combined tracks: %d paths\n\n"
                "Path Handling & Resolution:\n"
                "All %d existing paths in the canvas will be kept. None of the %d path%s from the imported SVG can be added, and all imported tracks will be discarded.\n\n"
                "To import new tracks from SVG, please delete existing paths in the canvas first.",
                canvas_count,
                canvas_count,
                imported_count, imported_count > 1 ? "s" : "",
                total,
                canvas_count,
                imported_count, imported_count > 1 ? "s" : ""
            );
        }
    }

    const char *title = "Curve Path Limit - ZuCompleluxe";
    const char *header = "Maximum 10 Curve Paths Limit";
    if (is_warning_suppressed_path_limit()) return;
    bool chk_sess = false;
    bool chk_perm = false;
    show_themed_notice_dialog_with_checkbox(hwnd_parent, title, header, body, 620, 0, false, &chk_sess, &chk_perm);
    if (chk_sess) g_suppress_warn_path_limit_session = true;
    if (chk_perm) {
        g_suppress_warn_path_limit_perm = true;
        save_zuma_config();
    }
}

static void format_calc_time_str(double sec, char *out_buf, size_t sz) {
    if (sec < 0.0) sec = 0.0;
    int total_s = (int)sec;
    int mins = total_s / 60;
    double rem_s = sec - (mins * 60);
    if (mins > 0) {
        snprintf(out_buf, sz, "%02d:%04.1f (%0.1fs)", mins, rem_s, sec);
    } else {
        snprintf(out_buf, sz, "%04.1fs", sec);
    }
}

static void format_calc_ram_str(uint64_t bytes, char *out_buf, size_t sz) {
    double mb = (double)bytes / (1024.0 * 1024.0);
    if (mb >= 1000.0) {
        double gb = mb / 1024.0;
        snprintf(out_buf, sz, "%.2f GB", gb);
    } else if (mb >= 1.0) {
        snprintf(out_buf, sz, "%.1f MB", mb);
    } else {
        double kb = (double)bytes / 1024.0;
        snprintf(out_buf, sz, "%.1f KB", kb);
    }
}

void calculate_canvas_animation_budget(const SaveCanvasAssetPlan *plan, CanvasAnimationBudgetReport *report) {
    if (!report) return;
    memset(report, 0, sizeof(*report));
    report->ram_budget_bytes = 0;
    report->exceeds_budget = false;
    if (!plan || plan->count <= 0) return;

    for (int i = 0; i < plan->count; ++i) {
        const SaveCanvasAssetItem *it = &plan->items[i];
        ImageExportFormat it_fmt = it->keep_orig ? IMG_EXPORT_KEEP_ORIGINAL : it->selected_format;
        bool is_target_webp = (it_fmt == IMG_EXPORT_WEBP ||
                               (it_fmt == IMG_EXPORT_KEEP_ORIGINAL && _stricmp(it->orig_ext, "webp") == 0));
        if (!is_target_webp) continue;

        bool is_video = it->is_video || image_is_video_ext(it->source_path);
        bool is_anim = it->is_animated || (it->frame_count > 1);

        if (!is_video && !is_anim) continue;

        double dur_sec = 0.0;
        int fps = 30;
        int total_frames = 0;

        if (is_video && it->source_path[0] != '\0') {
            if (!get_video_stream_info(it->source_path, &dur_sec, &fps, &total_frames)) {
                total_frames = it->frame_count > 0 ? it->frame_count : 30;
                fps = 30;
                dur_sec = (double)total_frames / (double)fps;
            }
        } else if (!image_get_animation_timing(it->img_ref, &dur_sec, &fps, &total_frames)) {
            total_frames = it->frame_count > 0 ? it->frame_count : 1;
            fps = 30;
            dur_sec = (double)total_frames / (double)fps;
        }

        if (total_frames <= 1) continue;

        int target_w = it->width;
        int target_h = it->height;
        if (it->type == SAVE_ASSET_BACKGROUND) {
            target_w = (g_canvas_w > 0) ? g_canvas_w : it->width;
            target_h = (g_canvas_h > 0) ? g_canvas_h : it->height;
            if (target_w <= 0) target_w = g_canvas_w;
            if (target_h <= 0) target_h = g_canvas_h;
        }
        if (target_w <= 0) target_w = 640;
        if (target_h <= 0) target_h = 480;

        if (report->count < MAX_SAVE_CANVAS_ASSETS) {
            CanvasAnimationAssetStat *st = &report->assets[report->count];
            st->plan_index = i;
            st->type = it->type;
            strncpy(st->label, it->label, sizeof(st->label) - 1);
            strncpy(st->id_name, it->id_name, sizeof(st->id_name) - 1);

            const char *slash = strrchr(it->source_path, '\\');
            if (!slash) slash = strrchr(it->source_path, '/');
            const char *fname = slash ? (slash + 1) : it->source_path;
            if (fname[0] == '\0') fname = it->id_name;
            strncpy(st->filename, fname, sizeof(st->filename) - 1);

            st->target_w = target_w;
            st->target_h = target_h;
            st->orig_fps = (fps > 0) ? fps : 30;
            st->orig_frames = total_frames;
            st->orig_duration_sec = dur_sec;

            /* ZuCompleluxe RIFF ANMF streaming RAM: ~3 canvas surfaces + 20 B/frame index + stream overhead */
            uint64_t surface_bytes = (uint64_t)target_w * (uint64_t)target_h * 4ULL;
            uint64_t stream_ram = (surface_bytes * 3ULL) + ((uint64_t)total_frames * 20ULL) + (128ULL * 1024ULL);
            st->ram_per_frame = surface_bytes;
            st->orig_ram_bytes = stream_ram;
            st->capped_frames = total_frames;
            st->capped_duration_sec = dur_sec;
            st->capped_ram_bytes = stream_ram;
            st->is_capped = false;

            report->total_orig_ram_bytes += st->orig_ram_bytes;
            report->total_capped_ram_bytes += st->capped_ram_bytes;
            report->count++;
        }
    }
}

/* ========================================================================= */
/* Custom Themed Confirmation Modal Dialog                                   */
/* Supports Dark / Light Theme, Danger Action, and DWM Title Bar Attributes  */
/* ========================================================================= */
#define ID_CONFIRM_BTN_YES    101
#define ID_CONFIRM_BTN_NO     102
#define ID_CONFIRM_BTN_CANCEL 103

typedef struct {
    HWND        hwnd_dlg;
    HWND        hwnd_btn_yes;
    HWND        hwnd_btn_no;
    HWND        hwnd_btn_cancel;
    const char *title;
    const char *header;
    const char *body;
    const char *btn1_label;
    const char *btn2_label;
    const char *btn3_label;
    bool        is_danger;
    int         choice_result; /* 1 = btn1, 2 = btn2, 0 = cancel / closed */
    bool        result;
    bool        is_done;
    bool        show_checkboxes;
    bool        chk_session_checked;
    bool        chk_perm_checked;
    int         hdr_h;
    int         body_h;
    int         btn_w;
    ZupatherClayConfirmLayout clay_layout;
} ThemedConfirmData;

static LRESULT CALLBACK ThemedConfirmModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    ThemedConfirmData *data = (ThemedConfirmData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (ThemedConfirmData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            if (data) data->hwnd_dlg = hwnd;

            HINSTANCE hinst = GetModuleHandle(NULL);
            const char *label1 = (data && data->btn1_label) ? data->btn1_label : ((data && data->is_danger) ? "Delete" : "Yes");
            const char *label2 = (data && data->btn2_label) ? data->btn2_label : "No";
            const char *label3 = (data && data->btn3_label) ? data->btn3_label : NULL;

            HWND btn_yes = CreateWindowA(
                "BUTTON", label1,
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 100, 28, hwnd, (HMENU)ID_CONFIRM_BTN_YES, hinst, NULL
            );
            HWND btn_no = CreateWindowA(
                "BUTTON", label2,
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 100, 28, hwnd, (HMENU)ID_CONFIRM_BTN_NO, hinst, NULL
            );
            HWND btn_cancel = NULL;
            if (label3 && label3[0]) {
                btn_cancel = CreateWindowA(
                    "BUTTON", label3,
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                    0, 0, 100, 28, hwnd, (HMENU)ID_CONFIRM_BTN_CANCEL, hinst, NULL
                );
            }

            if (data) {
                data->hwnd_btn_yes = btn_yes;
                data->hwnd_btn_no = btn_no;
                data->hwnd_btn_cancel = btn_cancel;
                if (data->clay_layout.dialog_height > 0) {
                    SetWindowPos(btn_yes, NULL, data->clay_layout.rc_btn1.left, data->clay_layout.rc_btn1.top,
                                 data->clay_layout.rc_btn1.right - data->clay_layout.rc_btn1.left,
                                 data->clay_layout.rc_btn1.bottom - data->clay_layout.rc_btn1.top, SWP_NOZORDER);
                    SetWindowPos(btn_no, NULL, data->clay_layout.rc_btn2.left, data->clay_layout.rc_btn2.top,
                                 data->clay_layout.rc_btn2.right - data->clay_layout.rc_btn2.left,
                                 data->clay_layout.rc_btn2.bottom - data->clay_layout.rc_btn2.top, SWP_NOZORDER);
                    if (btn_cancel) {
                        SetWindowPos(btn_cancel, NULL, data->clay_layout.rc_btn3.left, data->clay_layout.rc_btn3.top,
                                     data->clay_layout.rc_btn3.right - data->clay_layout.rc_btn3.left,
                                     data->clay_layout.rc_btn3.bottom - data->clay_layout.rc_btn3.top, SWP_NOZORDER);
                    }
                }
            }
            SetFocus(btn_no); /* Default focus to No/Secondary button for safety */
            return 0;
        }

        case WM_SIZE: {
            if (data && data->hwnd_btn_yes && data->hwnd_btn_no) {
                int cw = LOWORD(lParam);
                zupather_clay_layout_confirm(cw, data->hdr_h, data->body_h,
                                             data->show_checkboxes, data->hwnd_btn_cancel != NULL,
                                             data->btn_w > 0 ? data->btn_w : 100, 28, &data->clay_layout);
                SetWindowPos(data->hwnd_btn_yes, NULL, data->clay_layout.rc_btn1.left, data->clay_layout.rc_btn1.top,
                             data->clay_layout.rc_btn1.right - data->clay_layout.rc_btn1.left,
                             data->clay_layout.rc_btn1.bottom - data->clay_layout.rc_btn1.top, SWP_NOZORDER);
                SetWindowPos(data->hwnd_btn_no, NULL, data->clay_layout.rc_btn2.left, data->clay_layout.rc_btn2.top,
                             data->clay_layout.rc_btn2.right - data->clay_layout.rc_btn2.left,
                             data->clay_layout.rc_btn2.bottom - data->clay_layout.rc_btn2.top, SWP_NOZORDER);
                if (data->hwnd_btn_cancel) {
                    SetWindowPos(data->hwnd_btn_cancel, NULL, data->clay_layout.rc_btn3.left, data->clay_layout.rc_btn3.top,
                                 data->clay_layout.rc_btn3.right - data->clay_layout.rc_btn3.left,
                                 data->clay_layout.rc_btn3.bottom - data->clay_layout.rc_btn3.top, SWP_NOZORDER);
                }
            }
            InvalidateRect(hwnd, NULL, TRUE);
            return 0;
        }

        case WM_LBUTTONUP: {
            if (data && data->show_checkboxes) {
                POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                if (PtInRect(&data->clay_layout.rc_chk_session, pt)) {
                    if (!data->chk_perm_checked) {
                        data->chk_session_checked = !data->chk_session_checked;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (PtInRect(&data->clay_layout.rc_chk_perm, pt)) {
                    data->chk_perm_checked = !data->chk_perm_checked;
                    if (data->chk_perm_checked) {
                        data->chk_session_checked = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            break;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc_client;
            GetClientRect(hwnd, &rc_client);

            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF warn_col = is_dark ? RGB(229, 140, 30) : RGB(210, 120, 20);

            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc_client, bg_brush);
            DeleteObject(bg_brush);

            if (data) {
                HBRUSH badge_brush = CreateSolidBrush(warn_col);
                HPEN null_pen = (HPEN)GetStockObject(NULL_PEN);
                HPEN old_pen = (HPEN)SelectObject(hdc, null_pen);
                HBRUSH old_brush = (HBRUSH)SelectObject(hdc, badge_brush);
                Ellipse(hdc, data->clay_layout.rc_badge.left, data->clay_layout.rc_badge.top,
                             data->clay_layout.rc_badge.right, data->clay_layout.rc_badge.bottom);
                SelectObject(hdc, old_brush);
                SelectObject(hdc, old_pen);
                DeleteObject(badge_brush);

                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(255, 255, 255));
                HFONT hfont_icon = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                HFONT old_font = (HFONT)SelectObject(hdc, hfont_icon);
                RECT rc_icon = data->clay_layout.rc_badge;
                rc_icon.bottom -= 2;
                DrawTextA(hdc, "!", -1, &rc_icon, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

                SetTextColor(hdc, th->text_primary);
                SelectObject(hdc, hfont_icon);
                if (data->header) {
                    DrawTextA(hdc, data->header, -1, &data->clay_layout.rc_header, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                }

                SetTextColor(hdc, th->text_secondary);
                SelectObject(hdc, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
                if (data->body) {
                    DrawTextA(hdc, data->body, -1, &data->clay_layout.rc_body, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
                }

                if (data->show_checkboxes) {
                    draw_dialog_dual_checkboxes(hdc, th,
                                                data->clay_layout.rc_chk_session.left,
                                                data->clay_layout.rc_chk_session.top,
                                                data->clay_layout.rc_chk_session.right,
                                                data->chk_session_checked, data->chk_perm_checked,
                                                &data->clay_layout.rc_chk_session,
                                                &data->clay_layout.rc_chk_perm);
                }

                SelectObject(hdc, old_font);
            }

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_yes = (dis->CtlID == ID_CONFIRM_BTN_YES);

                COLORREF bg_col;
                COLORREF border_col;
                COLORREF text_col;

                if (is_yes) {
                    if (data && data->is_danger) {
                        bg_col = is_pressed ? RGB(160, 35, 30) : RGB(210, 48, 40);
                        border_col = bg_col;
                        text_col = RGB(255, 255, 255);
                    } else {
                        bg_col = is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue;
                        border_col = bg_col;
                        text_col = (g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255);
                    }
                } else {
                    bg_col = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    border_col = th->btn_border;
                    text_col = th->btn_text;
                }

                HBRUSH bg_brush = CreateSolidBrush(bg_col);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_col);
                HFONT hfont_btn = (is_yes && data && data->is_danger) ? g_font_primary_bold : g_font_primary_regular;
                if (!hfont_btn) hfont_btn = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                HFONT old_font = (HFONT)SelectObject(dis->hDC, hfont_btn);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                SelectObject(dis->hDC, old_font);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (cmd == ID_CONFIRM_BTN_YES) {
                if (data) {
                    data->result = true;
                    data->choice_result = 1;
                    data->is_done = true;
                }
                DestroyWindow(hwnd);
                return 0;
            } else if (cmd == ID_CONFIRM_BTN_NO) {
                if (data) {
                    data->result = false;
                    data->choice_result = 2;
                    data->is_done = true;
                }
                DestroyWindow(hwnd);
                return 0;
            } else if (cmd == ID_CONFIRM_BTN_CANCEL || cmd == IDCANCEL) {
                if (data) {
                    data->result = false;
                    data->choice_result = 0;
                    data->is_done = true;
                }
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            if (data) {
                data->result = false;
                data->choice_result = 0;
                data->is_done = true;
            }
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (data) data->is_done = true;
            PostMessageA(hwnd, WM_NULL, 0, 0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static int calc_confirm_btn_width(HDC hdc, HFONT hfont, const char *b1, const char *b2, const char *b3, int min_w) {
    int best = (min_w > 0) ? min_w : 100;
    HFONT old_f = hfont ? (HFONT)SelectObject(hdc, hfont) : NULL;
    const char *labels[3] = { b1, b2, b3 };
    for (int i = 0; i < 3; ++i) {
        if (labels[i] && labels[i][0]) {
            SIZE sz = {0, 0};
            GetTextExtentPoint32A(hdc, labels[i], (int)strlen(labels[i]), &sz);
            int w = sz.cx + 32; /* 16px horizontal padding each side */
            if (w > best) best = w;
        }
    }
    if (old_f) SelectObject(hdc, old_f);
    return best;
}

int show_themed_choice_dialog_ex(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    const char *btn1_label,
    const char *btn2_label,
    const char *btn3_label,
    int dlg_w,
    int dlg_h
) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = ThemedConfirmModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherConfirmModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    if (dlg_w <= 0) dlg_w = (btn3_label && btn3_label[0]) ? 580 : 560;

    /* Measure header and body dynamically via Clay text width */
    int client_w = dlg_w;
    int text_w = client_w - 94;
    if (text_w < 120) text_w = 120;

    HDC screen_dc = GetDC(NULL);
    HFONT hfont_hdr = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(screen_dc, hfont_hdr);
    RECT rc_calc_hdr = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (header && header[0]) ? header : "", -1, &rc_calc_hdr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int hdr_h = rc_calc_hdr.bottom - rc_calc_hdr.top;
    if (hdr_h < 26) hdr_h = 26;

    HFONT hfont_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    SelectObject(screen_dc, hfont_body);
    RECT rc_calc_b = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (body && body[0]) ? body : "", -1, &rc_calc_b, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int body_h = rc_calc_b.bottom - rc_calc_b.top;
    int btn_w = calc_confirm_btn_width(
        screen_dc, hfont_body,
        (btn1_label && btn1_label[0]) ? btn1_label : "Yes",
        (btn2_label && btn2_label[0]) ? btn2_label : "No",
        btn3_label, 100);
    SelectObject(screen_dc, old_f);
    ReleaseDC(NULL, screen_dc);

    bool has_btn3 = (btn3_label && btn3_label[0] != '\0');
    int btn_count = has_btn3 ? 3 : 2;
    int min_row_w = 40 + btn_count * btn_w + (btn_count - 1) * 10;
    if (client_w < min_row_w) client_w = min_row_w;
    ZupatherClayConfirmLayout clay_layout;
    zupather_clay_layout_confirm(client_w, hdr_h, body_h, false, has_btn3, btn_w, 28, &clay_layout);
    int client_h = clay_layout.dialog_height;

    RECT rc_dlg = {0, 0, client_w, client_h};
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_dlg_w = rc_dlg.right - rc_dlg.left;
    int final_dlg_h = rc_dlg.bottom - rc_dlg.top;

    dlg_w = final_dlg_w;
    dlg_h = final_dlg_h;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    ThemedConfirmData data;
    memset(&data, 0, sizeof(data));
    data.title = title;
    data.header = header;
    data.body = body;
    data.btn1_label = btn1_label;
    data.btn2_label = btn2_label;
    data.btn3_label = btn3_label;
    data.is_danger = false;
    data.choice_result = 0;
    data.result = false;
    data.is_done = false;
    data.hdr_h = hdr_h;
    data.body_h = body_h;
    data.btn_w = btn_w;
    data.clay_layout = clay_layout;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherConfirmModal",
        (title && title[0]) ? title : "Confirmation",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    if (data.hwnd_btn_no) {
        SetFocus(data.hwnd_btn_no);
    }

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                data.choice_result = 0;
                data.result = false;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
    return data.choice_result;
}

int show_themed_choice_dialog(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    const char *btn1_label,
    const char *btn2_label,
    const char *btn3_label
) {
    return show_themed_choice_dialog_ex(parent_hwnd, title, header, body, btn1_label, btn2_label, btn3_label, 0, 0);
}

bool show_themed_confirm_dialog(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    bool is_danger
) {
    int res = show_themed_choice_dialog(
        parent_hwnd,
        title,
        header,
        body,
        is_danger ? "Delete" : "Yes",
        "No",
        NULL
    );
    return (res == 1);
}

int show_themed_choice_dialog_with_checkbox(
    HWND parent_hwnd,
    const char *title,
    const char *header,
    const char *body,
    const char *btn1_label,
    const char *btn2_label,
    const char *btn3_label,
    int dlg_w,
    int dlg_h,
    bool *out_chk_session,
    bool *out_chk_perm
) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = ThemedConfirmModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherConfirmModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    if (dlg_w <= 0) dlg_w = (btn3_label && btn3_label[0]) ? 580 : 560;

    int client_w = dlg_w;
    int text_w = client_w - 94;
    if (text_w < 120) text_w = 120;

    HDC screen_dc = GetDC(NULL);
    HFONT hfont_hdr = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_f = (HFONT)SelectObject(screen_dc, hfont_hdr);
    RECT rc_calc_hdr = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (header && header[0]) ? header : "", -1, &rc_calc_hdr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int hdr_h = rc_calc_hdr.bottom - rc_calc_hdr.top;
    if (hdr_h < 26) hdr_h = 26;

    HFONT hfont_body = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    SelectObject(screen_dc, hfont_body);
    RECT rc_calc_b = {0, 0, text_w, 0};
    DrawTextA(screen_dc, (body && body[0]) ? body : "", -1, &rc_calc_b, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int body_h = rc_calc_b.bottom - rc_calc_b.top;
    int btn_w = calc_confirm_btn_width(
        screen_dc, hfont_body,
        (btn1_label && btn1_label[0]) ? btn1_label : "Yes",
        (btn2_label && btn2_label[0]) ? btn2_label : "No",
        btn3_label, 100);
    SelectObject(screen_dc, old_f);
    ReleaseDC(NULL, screen_dc);

    bool has_btn3 = (btn3_label && btn3_label[0] != '\0');
    int btn_count = has_btn3 ? 3 : 2;
    int min_row_w = 40 + btn_count * btn_w + (btn_count - 1) * 10;
    if (client_w < min_row_w) client_w = min_row_w;
    ZupatherClayConfirmLayout clay_layout;
    zupather_clay_layout_confirm(client_w, hdr_h, body_h, true, has_btn3, btn_w, 28, &clay_layout);
    int client_h = clay_layout.dialog_height;

    RECT rc_dlg = {0, 0, client_w, client_h};
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_dlg_w = rc_dlg.right - rc_dlg.left;
    int final_dlg_h = rc_dlg.bottom - rc_dlg.top;

    dlg_w = final_dlg_w;
    dlg_h = final_dlg_h;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    ThemedConfirmData data;
    memset(&data, 0, sizeof(data));
    data.title = title;
    data.header = header;
    data.body = body;
    data.btn1_label = btn1_label;
    data.btn2_label = btn2_label;
    data.btn3_label = btn3_label;
    data.is_danger = false;
    data.choice_result = 0;
    data.result = false;
    data.is_done = false;
    data.show_checkboxes = true;
    data.chk_session_checked = false;
    data.chk_perm_checked = false;
    data.hdr_h = hdr_h;
    data.body_h = body_h;
    data.btn_w = btn_w;
    data.clay_layout = clay_layout;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherConfirmModal",
        (title && title[0]) ? title : "Confirmation",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    if (data.hwnd_btn_no) {
        SetFocus(data.hwnd_btn_no);
    }

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                data.choice_result = 0;
                data.result = false;
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }

    if (out_chk_session) *out_chk_session = data.chk_session_checked;
    if (out_chk_perm) *out_chk_perm = data.chk_perm_checked;

    return data.choice_result;
}

bool show_teleport_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_teleport()) {
        return true;
    }
    const char *title = "Curve Clamp Hazard - ZuPather";
    const char *header = "Teleport Clump Hazard Detected (+1.00)";
    const char *body =
        "A curve clamp value of +1.00 sets ball spacing to maximum speed (600 px/sec in ZuCompleluxe) or emits native warp teleportation keyframes (in Zuma's Revenge).\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (introduced zumateleport.dll) / v0.7+ (renamed to zumapathattr.dll): Full native instant portal teleportation.\n"
        " * Zuma's Revenge (.dat CURV v15 & ZumaCurveEditor .txt): Full native instant teleportation via CURV v15 warp keyframes (flags & 0x02) and '=======' bridges.\n"
        " * Zuma Deluxe Vanilla: Cannot handle teleportation or spacing >= 40.7 px (Vanilla standard maximum is 40.6 px). In Vanilla or ZuCompleluxe <= v0.6.1.4, paths safely fall back to maximum loose curve speed (~40.6 - 57.5 px).\n\n"
        "Do you want to proceed with this extreme teleportation value?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 600, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_teleport_perm = true;
            g_suppress_warn_teleport_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_teleport_session = true;
        }
    }
    return res;
}

bool show_clump_trap_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_clump_trap()) {
        return true;
    }
    const char *title = "Curve Clamp Hazard - ZuPather";
    const char *header = "Clump Trap Hazard Detected (-1.00 / 0.0 px)";
    const char *body =
        "A curve clamp value of -1.00 sets ball spacing to 0.0 px (infinite practical curve length). Balls will clump permanently and freeze in place, making the level unwinnable.\n\n"
        "Engine Compatibility:\n"
        " * Testing / Chaos Experiments Only: Intended strictly for test traps and puzzle mechanics.\n"
        " * Zuma Deluxe Vanilla, ZuCompleluxe & Zuma's Revenge: Repeated 0.0 px waypoints stall ball movement identically across all engines.\n\n"
        "Do you want to proceed with this clump trap value?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 580, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_clump_trap_perm = true;
            g_suppress_warn_clump_trap_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_clump_trap_session = true;
        }
    }
    return res;
}

bool show_clump_loose_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_clump_loose()) {
        return true;
    }
    const char *title = "Curve Clamp Warning - ZuPather";
    const char *header = "Extended Loose Spacing (>= 40.7 px)";
    const char *body =
        "Extended loose ball spacing detected (>= 40.7 px, e.g. 128 / 256 / 1000 px).\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.6.2 (zumateleport.dll) / v0.7+ (zumapathattr.dll): Full native extended loose ball spacing via ZPV1 float32 trailers.\n"
        " * Zuma Deluxe Vanilla (<= v0.6.1.4): Capped by 8-bit centi-pixel deltas (1.27 px/axis max) to ~40.6 - 57.5 px.\n"
        " * Zuma's Revenge (.dat CURV v15 & ZumaCurveEditor .txt): Supports Instant Teleportation (+1.00) and Clump 0.0 .. ~40.6 px (~57.5 px diagonal) natively, but prohibits ZPV1 trailers — wider loose Clump (>= 40.7 px) is automatically capped at ~40.6 - 57.5 px.\n\n"
        "Do you want to keep this loose spacing?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 620, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_clump_loose_perm = true;
            g_suppress_warn_clump_loose_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_clump_loose_session = true;
        }
    }
    return res;
}

bool show_priority_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_priority()) {
        return true;
    }
    const char *title = "Curve Priority Warning - ZuPather";
    const char *header = "Extended Curve Priority Layers Detected (Priority 5..20 / Max 20)";
    const char *body =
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
                "Do you want to proceed with these extended priority layers (5..20)?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 640, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_priority_perm = true;
            g_suppress_warn_priority_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_priority_session = true;
        }
    }
    return res;
}

bool show_extravar_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_extravar()) {
        return true;
    }
    const char *title = "Conditional Variant (when) Warning - ZuPather";
    const char *header = "Conditional Variant Expression (when=\"...\") - ZuCompleluxe v0.8.1+";
    const char *body =
        "A conditional skin filter expression (when=\"...\") has been configured on this level element.\n\n"
        "Semantics:\n"
        " * Empty (or 'default'): Layer/overlay is shown in ALL modes (Base & every skin).\n"
        " * Specific skin ID(s), e.g. 'sunset' or 'sunset,night': Shown ONLY when that skin is active via zumaextraskin.dll.\n"
        " * Negation, e.g. '!sunset': Shown in ALL modes EXCEPT 'sunset'.\n\n"
        "Engine & Module Compatibility:\n"
        " * ZuCompleluxe v0.8.1+ (modules\\zumaextraskin.dll): Dynamically filters <Sprite>, <Cutout>, <BackgroundAlpha>, and <TreasurePoint> per <StageProgression var1..var13> / Gauntlet skin selection.\n"
        " * Zuma Deluxe Vanilla & ZuCompleluxe <= v0.8.0.x: The when=\"...\" attribute, <Variant> tags, and <StageProgression varN> are ignored. Every element renders unconditionally as a normal static asset.\n\n"
        "Do you want to apply this conditional when=\"...\" expression?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 640, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_extravar_perm = true;
            g_suppress_warn_extravar_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_extravar_session = true;
        }
    }
    return res;
}

bool show_colorblind_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_colorblind()) {
        return true;
    }
    const char *title = "Colorblind Mode Compatibility - ZuPather";
    const char *header = "Colorblind Mode (Supported in ZuCompleluxe v0.7.3+)";
    const char *body =
        "Colorblind Mode overlays distinct geometric symbols onto rolling spheres to improve visual color accessibility.\n\n"
        "Engine Compatibility:\n"
        " * ZuCompleluxe v0.7.3+ (built-in feature): Renders matching colorblind emblems in-game when Colorblind Mode is enabled in Settings.\n"
        " * Zuma Deluxe Vanilla & ZuCompleluxe < v0.7.3: Only ZuPather's editor preview displays these emblems; vanilla Zuma Deluxe does not include Colorblind sphere symbols.\n\n"
        "Do you want to enable Colorblind Mode preview?";

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, title, header, body, 600, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_colorblind_perm = true;
            g_suppress_warn_colorblind_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_colorblind_session = true;
        }
    }
    return res;
}

bool show_zrdiff_warning_dialog(HWND parent_hwnd) {
    if (is_warning_suppressed_zrdiff()) {
        return true;
    }
    const char *title = "ZR Path Difficulty Warning - ZuPather";
    const char *header = "Optional Zuma's Revenge CurveDesc Difficulty";
    const char *body =
        "Enabling ZR Path Difficulty stores Zuma's Revenge gameplay tuning (speed, ball colors, Zuma score target, powerup pool, and engine flags) on this curve.\n\n"
        "Engine Compatibility:\n"
        " * Zuma's Revenge (.dat / ZumaCurveEditor .txt): Uses all CurveDesc difficulty attributes and presets directly inside exported path files.\n"
        " * ZR Clump & Teleport Scope: Instant Teleportation (+1.00) and Clump 0.0 .. ~40.6 px (~57.5 px diagonal) are supported natively; wider continuous loose Clump >= 40.7 px (e.g. 128 / 256 / 1000 px) is capped at ~40.6 - 57.5 px by ZR's 8-bit centi-pixel waypoint deltas.\n"
        " * Zuma Deluxe & ZuCompleluxe (levels.xml): Completely IGNORED. Zuma Deluxe controls speed, colors, and score per stage inside levels.xml and does not read CurveDesc difficulty from .dat.\n\n"
        "Do you want to enable custom Zuma's Revenge Path Difficulty for this curve?";

    bool chk_sess = false, chk_perm = false;
    int res = show_themed_choice_dialog_with_checkbox(
        parent_hwnd, title, header, body,
        "Enable ZR Difficulty", "Cancel", NULL, 620, 0, &chk_sess, &chk_perm
    );
    if (res == 1) {
        if (chk_perm) {
            g_suppress_warn_zrdiff_perm = true;
            g_suppress_warn_zrdiff_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_zrdiff_session = true;
        }
        return true;
    }
    return false;
}

void check_first_draw_clamp_warning(HWND hwnd) {
    if (g_path_count <= 0) return;
    if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
        if (g_var_prio_val > 4) {
            if (!show_priority_warning_dialog(hwnd)) {
                sync_active_prio_span_value(0);
                InvalidateRect(hwnd, NULL, FALSE);
            }
        }
        return;
    }

    if (g_var_clamp_val >= 0.995f) {
        if (!show_teleport_warning_dialog(hwnd)) {
            sync_active_clamp_span_value(0.0f);
            InvalidateRect(hwnd, NULL, FALSE);
        }
    } else if (g_var_clamp_val <= -0.995f) {
        if (!show_clump_trap_warning_dialog(hwnd)) {
            sync_active_clamp_span_value(0.0f);
            InvalidateRect(hwnd, NULL, FALSE);
        }
    } else if (clamp_to_pixel_spacing(g_var_clamp_val) >= 40.6f) {
        if (!show_clump_loose_warning_dialog(hwnd)) {
            sync_active_clamp_span_value(0.0f);
            InvalidateRect(hwnd, NULL, FALSE);
        }
    }
}

bool show_extra_paths_warning_dialog(HWND parent_hwnd, int path_idx) {
    if (is_warning_suppressed_extra_paths()) {
        return true;
    }
    char body[1024];
    snprintf(body, sizeof(body),
        "Zuma Deluxe engine natively supports up to 3 curve paths per level.\n\n"
        "Adding Path #%d may cause Zuma Deluxe to crash or fail to load unless custom engine mods or patches (such as ZuCompleluxe) are applied.\n\n"
        "Do you want to proceed adding this path?",
        path_idx);

    bool chk_sess = false, chk_perm = false;
    bool res = show_themed_notice_dialog_with_checkbox(parent_hwnd, "Multi-Track Warning - ZuCompleluxe",
                                                       "Zuma Deluxe Multi-Track Warning (> 3 Paths)",
                                                       body, 560, 0, true, &chk_sess, &chk_perm);
    if (res) {
        if (chk_perm) {
            g_suppress_warn_extra_paths_perm = true;
            g_suppress_warn_extra_paths_session = true;
            save_zuma_config();
        } else if (chk_sess) {
            g_suppress_warn_extra_paths_session = true;
        }
    }
    return res;
}

/* ========================================================================= */
/* ========================================================================= */
/* Manage Levels Modal (Zuma Deluxe Levels & Canvas Projects Bridge)        */
/* ========================================================================= */

typedef enum {
    ZUMA_MAP_ORIGINAL = 0, /* Putih (White): Terdaftar di StageProgression resmi Zuma (Protected) */
    ZUMA_MAP_MISC     = 1, /* Oranye (Orange): Punya <Graphics> di levels.xml tapi tidak di StageProgression & bukan zupath */
    ZUMA_MAP_CUSTOM   = 2  /* Hijau (Green): Level progression adalah zupath[n]-[diff] (dibuat/diekspor oleh ZuPather) */
} ZumaMapType;

typedef struct {
    char id[64];
    char dispname[128];
    ZumaMapType type;
    char prog_id[64];
} ZumaLevelEntry;

typedef struct {
    char name[64];
    char title[128];
} CanvasLevelEntry;

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_btn_set_folder;
    HWND hwnd_list_zuma;
    HWND hwnd_btn_import;
    HWND hwnd_list_canvases;
    HWND hwnd_btn_export;
    HWND hwnd_btn_close;

    HWND hwnd_tooltip;
    WNDPROC orig_zuma_list_proc;
    WNDPROC orig_canvas_list_proc;
    int last_hover_zuma_idx;
    int hover_zuma_idx;
    int hover_canvas_idx;

    int zuma_level_count;
    ZumaLevelEntry zuma_levels[128];
    int selected_zuma_idx;

    int canvas_count;
    CanvasLevelEntry canvas_entries[128];
    int selected_canvas_idx;
} ManageLevelsDlgData;

static bool get_loose_xml_attr_str(const char *text, const char *attr_name, char *out_val, size_t max_len);
static int find_index_in_comma_list(const char *list, const char *target);
static bool export_canvas_to_zuma_map(HWND parent_hwnd, const char *canvas_name);
static void populate_manage_canvas_list(HWND hwnd_dlg);
static void populate_manage_zuma_levels(HWND hwnd_dlg);
static void show_rename_canvas_and_export_dialog(HWND parent_hwnd, const char *canvas_name);
static void show_rename_zuma_map_dialog(HWND parent_hwnd, const char *old_id);
static void handle_delete_zuma_map(HWND parent_hwnd, const char *level_id);
static void show_zuma_map_context_menu(HWND parent_hwnd, int idx, int x, int y);
static void show_canvas_list_context_menu(HWND parent_hwnd, int idx, int x, int y);
static LRESULT CALLBACK ManageZumaListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK ManageCanvasListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

static ManageLevelsDlgData *g_manage_dlg_data = NULL;

static int cmp_zuma_level_entry(const void *a, const void *b) {
    const ZumaLevelEntry *ea = (const ZumaLevelEntry *)a;
    const ZumaLevelEntry *eb = (const ZumaLevelEntry *)b;
    return _stricmp(ea->id, eb->id);
}

static int cmp_canvas_level_entry(const void *a, const void *b) {
    const CanvasLevelEntry *ea = (const CanvasLevelEntry *)a;
    const CanvasLevelEntry *eb = (const CanvasLevelEntry *)b;
    return _stricmp(ea->name, eb->name);
}

static void save_map_manager_ui_state(bool write_ini) {
    if (!g_manage_dlg_data) return;
    if (g_manage_dlg_data->hwnd_list_zuma && IsWindow(g_manage_dlg_data->hwnd_list_zuma)) {
        int sel_z = (int)SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_GETCURSEL, 0, 0);
        if (sel_z >= 0 && sel_z < g_manage_dlg_data->zuma_level_count) {
            strncpy(g_ui_mapmgr_zuma_sel, g_manage_dlg_data->zuma_levels[sel_z].id, sizeof(g_ui_mapmgr_zuma_sel) - 1);
            g_ui_mapmgr_zuma_sel[sizeof(g_ui_mapmgr_zuma_sel) - 1] = '\0';
        }
        int top_z = (int)SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_GETTOPINDEX, 0, 0);
        if (top_z != LB_ERR && top_z >= 0) {
            g_ui_mapmgr_zuma_scroll = top_z;
        }
    }
    if (g_manage_dlg_data->hwnd_list_canvases && IsWindow(g_manage_dlg_data->hwnd_list_canvases)) {
        int sel_c = (int)SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_GETCURSEL, 0, 0);
        if (sel_c >= 0 && sel_c < g_manage_dlg_data->canvas_count) {
            strncpy(g_ui_mapmgr_canvas_sel, g_manage_dlg_data->canvas_entries[sel_c].name, sizeof(g_ui_mapmgr_canvas_sel) - 1);
            g_ui_mapmgr_canvas_sel[sizeof(g_ui_mapmgr_canvas_sel) - 1] = '\0';
        }
        int top_c = (int)SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_GETTOPINDEX, 0, 0);
        if (top_c != LB_ERR && top_c >= 0) {
            g_ui_mapmgr_canvas_scroll = top_c;
        }
    }
    HWND foc = GetFocus();
    if (foc == g_manage_dlg_data->hwnd_list_canvases) {
        g_ui_mapmgr_focused_pane = 1;
    } else if (foc == g_manage_dlg_data->hwnd_list_zuma) {
        g_ui_mapmgr_focused_pane = 0;
    }
    if (write_ini) {
        save_zuma_config();
    }
}

static bool is_valid_zuma_level_id(const char *name) {
    if (!name || name[0] == '\0') return false;
    if (is_forbidden_zuma_level_id(name)) return false;
    size_t len = strlen(name);
    if (len > 32) return false;
    /* Must start with lowercase letter [a-z] (strictly no uppercase, digits, or symbols at start) */
    if (name[0] < 'a' || name[0] > 'z') return false;
    for (size_t i = 0; i < len; ++i) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return false;
        }
    }
    return true;
}

static bool get_xml_attr_str(const char *tag, const char *attr_name, char *out_val, size_t max_len) {
    if (!tag || !attr_name || !out_val || max_len == 0) return false;
    out_val[0] = '\0';
    size_t nlen = strlen(attr_name);
    const char *p = tag;
    while ((p = strstr(p, attr_name)) != NULL) {
        if (p > tag && (isalnum((unsigned char)*(p - 1)) || *(p - 1) == '_')) {
            p += nlen;
            continue;
        }
        const char *after = p + nlen;
        while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
        if (*after == '=') {
            after++;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
            if (*after == '"' || *after == '\'') {
                char quote = *after;
                after++;
                const char *end = strchr(after, quote);
                if (!end) return false;
                size_t len = (size_t)(end - after);
                if (len >= max_len) len = max_len - 1;
                strncpy(out_val, after, len);
                out_val[len] = '\0';
                return true;
            } else {
                const char *end = after;
                while (*end && *end != ' ' && *end != '\t' && *end != '>' && *end != '/' && *end != '\r' && *end != '\n') end++;
                size_t len = (size_t)(end - after);
                if (len >= max_len) len = max_len - 1;
                strncpy(out_val, after, len);
                out_val[len] = '\0';
                return (len > 0);
            }
        }
        p += nlen;
    }
    return false;
}

static bool get_xml_attr_int(const char *tag, const char *attr_name, int *out_val) {
    char val[64];
    if (get_xml_attr_str(tag, attr_name, val, sizeof(val))) {
        if (out_val) *out_val = atoi(val);
        return true;
    }
    return false;
}

/* Helper to check if an id is registered in StageProgression stageX lists */
static bool is_id_in_stage_progression(const char *xml_buf, const char *level_id) {
    if (!xml_buf || !level_id || !level_id[0]) return false;
    const char *sp = strstr(xml_buf, "<StageProgression");
    if (!sp) return false;
    const char *sp_end = strstr(sp, "/>");
    if (!sp_end) sp_end = strstr(sp, "</StageProgression>");
    if (!sp_end) sp_end = sp + 16384;

    for (int s = 1; s <= 25; ++s) {
        char stage_key[32];
        snprintf(stage_key, sizeof(stage_key), "stage%d", s);
        const char *st_ptr = strstr(sp, stage_key);
        if (st_ptr && st_ptr < sp_end) {
            char stage_list[1024] = {0};
            get_loose_xml_attr_str(st_ptr, stage_key, stage_list, sizeof(stage_list));
            if (find_index_in_comma_list(stage_list, level_id) >= 0) {
                return true;
            }
        }
    }
    return false;
}

/* Helper to extract level progression attribute for a map */
static bool get_zuma_level_progression(const char *xml_buf, const char *level_id, char *out_prog, size_t out_sz) {
    if (!xml_buf || !level_id || !level_id[0] || !out_prog || out_sz == 0) return false;
    out_prog[0] = '\0';

    const char *p = xml_buf;
    while ((p = strstr(p, "<Level")) != NULL) {
        char next_c = p[6];
        if (next_c == ' ' || next_c == '\t' || next_c == '\r' || next_c == '\n') {
            const char *tag_end = strchr(p, '>');
            if (tag_end) {
                size_t tlen = (size_t)(tag_end - p + 1);
                char tag_buf[512] = {0};
                if (tlen >= sizeof(tag_buf)) tlen = sizeof(tag_buf) - 1;
                strncpy(tag_buf, p, tlen);
                tag_buf[tlen] = '\0';

                char gfx[64] = {0}, lvl_id[64] = {0}, prog[64] = {0};
                get_loose_xml_attr_str(tag_buf, "graphics", gfx, sizeof(gfx));
                get_loose_xml_attr_str(tag_buf, "id", lvl_id, sizeof(lvl_id));
                get_loose_xml_attr_str(tag_buf, "progression", prog, sizeof(prog));

                if ((gfx[0] && _stricmp(gfx, level_id) == 0) ||
                    (lvl_id[0] && _stricmp(lvl_id, level_id) == 0)) {
                    strncpy(out_prog, prog, out_sz - 1);
                    out_prog[out_sz - 1] = '\0';
                    return true;
                }
            }
        }
        p += 6;
    }
    return false;
}

/* Classify Zuma map into:
 * 1. ZUMA_MAP_ORIGINAL (White): In StageProgression and not zupath
 * 2. ZUMA_MAP_CUSTOM (Green): Has zupath[n]-[diff] progression
 * 3. ZUMA_MAP_MISC (Orange): Has <Graphics> but not in StageProgression & not zupath */
static ZumaMapType classify_zuma_map(const char *xml_buf, const char *level_id, char *out_prog, size_t out_sz) {
    char prog[64] = {0};
    bool has_prog = get_zuma_level_progression(xml_buf, level_id, prog, sizeof(prog));
    if (out_prog && out_sz > 0) {
        strncpy(out_prog, prog, out_sz - 1);
        out_prog[out_sz - 1] = '\0';
    }

    /* 1. Custom ZuPather Map: progression matches zupath[n]-[diff] */
    if (has_prog && _strnicmp(prog, "zupath", 6) == 0) {
        return ZUMA_MAP_CUSTOM;
    }

    /* 2. Authentic Original Zuma Deluxe Map: registered in StageProgression */
    if (is_id_in_stage_progression(xml_buf, level_id)) {
        return ZUMA_MAP_ORIGINAL;
    }

    /* 3. Misc Map: defined in <Graphics> but not in StageProgression & not zupath */
    return ZUMA_MAP_MISC;
}

static bool find_zuma_graphics_node(const char *xml, const char *level_id, char *out_dispname, size_t max_disp) {
    if (!xml || !level_id || !level_id[0]) return false;
    char search[128];
    snprintf(search, sizeof(search), "id=\"%s\"", level_id);
    const char *p = xml;
    while ((p = strstr(p, search)) != NULL) {
        const char *tag_start = p;
        while (tag_start > xml && *tag_start != '<' && *tag_start != '>') tag_start--;
        if (tag_start >= xml && *tag_start == '<' && strncasecmp(tag_start, "<Graphics", 9) == 0) {
            const char *tag_end = strchr(p, '>');
            if (tag_end) {
                char tag[512] = {0};
                size_t tlen = (size_t)(tag_end - tag_start);
                if (tlen >= sizeof(tag)) tlen = sizeof(tag) - 1;
                strncpy(tag, tag_start, tlen);
                tag[tlen] = '\0';
                if (out_dispname && max_disp > 0) {
                    if (!get_xml_attr_str(tag, "dispname", out_dispname, max_disp) || out_dispname[0] == '\0') {
                        strncpy(out_dispname, level_id, max_disp - 1);
                        out_dispname[max_disp - 1] = '\0';
                    }
                }
                return true;
            }
        }
        p += strlen(search);
    }
    return false;
}

static void populate_manage_zuma_levels(HWND hwnd_dlg) {
    if (!g_manage_dlg_data) return;
    g_manage_dlg_data->zuma_level_count = 0;
    g_manage_dlg_data->selected_zuma_idx = -1;

    if (g_manage_dlg_data->hwnd_list_zuma) {
        SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_RESETCONTENT, 0, 0);
    }

    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0') {
        if (g_manage_dlg_data->hwnd_list_zuma) {
            ShowWindow(g_manage_dlg_data->hwnd_list_zuma, SW_HIDE);
            EnableWindow(g_manage_dlg_data->hwnd_list_zuma, FALSE);
        }
        if (g_manage_dlg_data->hwnd_btn_import) {
            EnableWindow(g_manage_dlg_data->hwnd_btn_import, FALSE);
        }
        InvalidateRect(hwnd_dlg, NULL, TRUE);
        return;
    }

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    FILE *f = fopen(xml_path, "rb");
    if (!f) {
        if (g_manage_dlg_data->hwnd_list_zuma) {
            ShowWindow(g_manage_dlg_data->hwnd_list_zuma, SW_HIDE);
            EnableWindow(g_manage_dlg_data->hwnd_list_zuma, FALSE);
        }
        if (g_manage_dlg_data->hwnd_btn_import) {
            EnableWindow(g_manage_dlg_data->hwnd_btn_import, FALSE);
        }
        InvalidateRect(hwnd_dlg, NULL, TRUE);
        return;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) {
        fclose(f);
        return;
    }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        fclose(f);
        return;
    }
    fread(buf, 1, sz, f);
    fclose(f);
    buf[sz] = '\0';

    char search_pattern[MAX_PATH];
    snprintf(search_pattern, sizeof(search_pattern), "%s\\*.*", g_zuma_levels_dir);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    int count = 0;
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {

                /* 1. Subfolder must conform to lowercase Zuma ID rules */
                if (!is_valid_zuma_level_id(fd.cFileName)) {
                    continue;
                }

                /* 2. Subfolder must match <Graphics id="..."> in levels.xml */
                char disp[128] = {0};
                if (find_zuma_graphics_node(buf, fd.cFileName, disp, sizeof(disp))) {
                    if (count < 128) {
                        strncpy(g_manage_dlg_data->zuma_levels[count].id, fd.cFileName, 63);
                        g_manage_dlg_data->zuma_levels[count].id[63] = '\0';
                        strncpy(g_manage_dlg_data->zuma_levels[count].dispname, disp, 127);
                        g_manage_dlg_data->zuma_levels[count].dispname[127] = '\0';

                        char prog_buf[64] = {0};
                        ZumaMapType mtype = classify_zuma_map(buf, fd.cFileName, prog_buf, sizeof(prog_buf));
                        g_manage_dlg_data->zuma_levels[count].type = mtype;
                        strncpy(g_manage_dlg_data->zuma_levels[count].prog_id, prog_buf, 63);
                        g_manage_dlg_data->zuma_levels[count].prog_id[63] = '\0';
                        count++;
                    }
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    free(buf);

    if (count > 1) {
        qsort(g_manage_dlg_data->zuma_levels, (size_t)count, sizeof(ZumaLevelEntry), cmp_zuma_level_entry);
    }
    if (g_manage_dlg_data->hwnd_list_zuma) {
        for (int i = 0; i < count; ++i) {
            SendMessageA(g_manage_dlg_data->hwnd_list_zuma, LB_ADDSTRING, 0, (LPARAM)g_manage_dlg_data->zuma_levels[i].id);
        }
    }

    g_manage_dlg_data->zuma_level_count = count;
    if (g_manage_dlg_data->hwnd_list_zuma) {
        ShowWindow(g_manage_dlg_data->hwnd_list_zuma, SW_SHOW);
        EnableWindow(g_manage_dlg_data->hwnd_list_zuma, TRUE);
        if (count > 0) {
            int sel_idx = 0;
            if (g_ui_mapmgr_zuma_sel[0] != '\0') {
                for (int i = 0; i < count; ++i) {
                    if (_stricmp(g_manage_dlg_data->zuma_levels[i].id, g_ui_mapmgr_zuma_sel) == 0) {
                        sel_idx = i;
                        break;
                    }
                }
            }
            SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_SETCURSEL, sel_idx, 0);
            if (g_ui_mapmgr_zuma_scroll > 0) {
                int max_top = count - 1;
                int restore_top = (g_ui_mapmgr_zuma_scroll <= max_top) ? g_ui_mapmgr_zuma_scroll : max_top;
                SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_SETTOPINDEX, restore_top, 0);
            }
            g_manage_dlg_data->selected_zuma_idx = sel_idx;
            if (g_manage_dlg_data->hwnd_btn_import) {
                EnableWindow(g_manage_dlg_data->hwnd_btn_import, TRUE);
            }
        } else {
            if (g_manage_dlg_data->hwnd_btn_import) {
                EnableWindow(g_manage_dlg_data->hwnd_btn_import, FALSE);
            }
        }
    }
    InvalidateRect(hwnd_dlg, NULL, TRUE);
}

static void populate_manage_canvas_list(HWND hwnd_dlg) {
    if (!g_manage_dlg_data) return;
    g_manage_dlg_data->canvas_count = 0;
    g_manage_dlg_data->selected_canvas_idx = -1;

    if (g_manage_dlg_data->hwnd_list_canvases) {
        SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_RESETCONTENT, 0, 0);
    }

    char base_dir[MAX_PATH];
    get_canvas_base_directory(base_dir, sizeof(base_dir));

    char search_pattern[MAX_PATH];
    snprintf(search_pattern, sizeof(search_pattern), "%s\\*.*", base_dir);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    int count = 0;
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                strcmp(fd.cFileName, ".") != 0 && strcmp(fd.cFileName, "..") != 0) {

                char folder_path[MAX_PATH];
                snprintf(folder_path, sizeof(folder_path), "%s\\%s", base_dir, fd.cFileName);

                char xml_file[MAX_PATH];
                snprintf(xml_file, sizeof(xml_file), "%s\\settings.xml", folder_path);

                if (GetFileAttributesA(xml_file) == INVALID_FILE_ATTRIBUTES) {
                    continue; /* Skip folders without settings.xml */
                }

                char cv_name[64] = {0};
                char cv_title[128] = {0};
                if (!load_canvas_settings_xml(
                    folder_path,
                    cv_name, sizeof(cv_name),
                    cv_title, sizeof(cv_title),
                    NULL, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL,
                    NULL, NULL, 0,
                    NULL, NULL, 0,
                    NULL, NULL, 0,
                    NULL, NULL, 0
                )) {
                    continue; /* Skip invalid settings.xml */
                }

                if (count < 128) {
                    const char *final_name = (cv_name[0] != '\0') ? cv_name : fd.cFileName;
                    const char *final_title = (cv_title[0] != '\0') ? cv_title : final_name;

                    strncpy(g_manage_dlg_data->canvas_entries[count].name, final_name, 63);
                    g_manage_dlg_data->canvas_entries[count].name[63] = '\0';
                    strncpy(g_manage_dlg_data->canvas_entries[count].title, final_title, 127);
                    g_manage_dlg_data->canvas_entries[count].title[127] = '\0';
                    count++;
                }
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    if (count > 1) {
        qsort(g_manage_dlg_data->canvas_entries, (size_t)count, sizeof(CanvasLevelEntry), cmp_canvas_level_entry);
    }
    if (g_manage_dlg_data->hwnd_list_canvases) {
        for (int i = 0; i < count; ++i) {
            SendMessageA(g_manage_dlg_data->hwnd_list_canvases, LB_ADDSTRING, 0, (LPARAM)g_manage_dlg_data->canvas_entries[i].name);
        }
    }

    g_manage_dlg_data->canvas_count = count;
    if (g_manage_dlg_data->hwnd_list_canvases) {
        if (count > 0) {
            int sel_idx = 0;
            bool matched = false;
            if (g_ui_mapmgr_canvas_sel[0] != '\0') {
                for (int i = 0; i < count; ++i) {
                    if (_stricmp(g_manage_dlg_data->canvas_entries[i].name, g_ui_mapmgr_canvas_sel) == 0) {
                        sel_idx = i;
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched && g_has_canvas && g_canvas_name[0] != '\0') {
                for (int i = 0; i < count; ++i) {
                    if (_stricmp(g_manage_dlg_data->canvas_entries[i].name, g_canvas_name) == 0) {
                        sel_idx = i;
                        break;
                    }
                }
            }
            SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETCURSEL, sel_idx, 0);
            if (g_ui_mapmgr_canvas_scroll > 0) {
                int max_top = count - 1;
                int restore_top = (g_ui_mapmgr_canvas_scroll <= max_top) ? g_ui_mapmgr_canvas_scroll : max_top;
                SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETTOPINDEX, restore_top, 0);
            }
            g_manage_dlg_data->selected_canvas_idx = sel_idx;
            if (g_manage_dlg_data->hwnd_btn_export) {
                EnableWindow(g_manage_dlg_data->hwnd_btn_export, g_has_zuma_dir ? TRUE : FALSE);
            }
        } else {
            if (g_manage_dlg_data->hwnd_btn_export) {
                EnableWindow(g_manage_dlg_data->hwnd_btn_export, FALSE);
            }
        }
    }
    InvalidateRect(hwnd_dlg, NULL, TRUE);
}

/* ========================================================================= */
/* Zuma Deluxe levels.xml to ZuPather settings.xml Level Import Engine       */
/* ========================================================================= */

static void zp_modal_split_rel_path(const char *raw_name, char *out_dir, size_t dir_sz, char *out_base, size_t base_sz) {
    if (out_dir && dir_sz > 0) out_dir[0] = '\0';
    if (out_base && base_sz > 0) out_base[0] = '\0';
    if (!raw_name || !raw_name[0]) return;
    char norm[256];
    snprintf(norm, sizeof(norm), "%s", raw_name);
    for (int i = 0; norm[i]; ++i) {
        if (norm[i] == '\\') norm[i] = '/';
    }
    const char *slash = strrchr(norm, '/');
    if (slash) {
        size_t dl = (size_t)(slash - norm + 1);
        if (out_dir && dir_sz > 0) {
            if (dl >= dir_sz) dl = dir_sz - 1;
            memcpy(out_dir, norm, dl);
            out_dir[dl] = '\0';
        }
        const char *bn = slash + 1;
        if (*bn == '_') bn++;
        if (out_base && base_sz > 0) snprintf(out_base, base_sz, "%s", bn);
    } else {
        const char *bn = (norm[0] == '_') ? (norm + 1) : norm;
        if (out_base && base_sz > 0) snprintf(out_base, base_sz, "%s", bn);
    }
}

static bool copy_zuma_overlay_asset(
    const char *base_ctx,
    const char *orig_name,
    const char *dest_folder,
    const char *dest_prefix,
    const char *dest_name,
    bool prefer_underscore,
    char *out_copied_filename,
    size_t max_out
) {
    if (!orig_name || !orig_name[0] || !dest_folder || !dest_name || !dest_name[0]) return false;

    static const char *const kExtsSprite[] = {"webp", "png", "gif", "jpg", "jpeg", "bmp"};
    static const char *const kExtsMask[]   = {"webp", "gif", "png", "jpg", "jpeg", "bmp"};
    const char *const *exts = prefer_underscore ? kExtsMask : kExtsSprite;

    char src_file[MAX_PATH] = {0};
    if (!zupather_resolve_zuma_custom_path(g_zuma_levels_dir, base_ctx, orig_name, prefer_underscore, exts, 6, src_file, sizeof(src_file))) {
        return false;
    }

    char ext[16] = "png";
    image_get_extension(src_file, ext, sizeof(ext));
    if (ext[0] == '\0') snprintf(ext, sizeof(ext), "png");

    char rel_dir[128] = {0}, rel_base[128] = {0};
    zp_modal_split_rel_path(dest_name, rel_dir, sizeof(rel_dir), rel_base, sizeof(rel_base));
    if (!rel_base[0]) return false;

    char dest_file[MAX_PATH];
    snprintf(dest_file, sizeof(dest_file), "%s\\%s%s%s.%s",
             dest_folder, rel_dir, dest_prefix ? dest_prefix : "", rel_base, ext);
    if (CopyFileA(src_file, dest_file, FALSE)) {
        if (out_copied_filename && max_out > 0) {
            snprintf(out_copied_filename, max_out, "%s%s%s.%s", rel_dir, dest_prefix ? dest_prefix : "", rel_base, ext);
        }
        return true;
    }
    return false;
}

static bool copy_zuma_background_image(
    const char *zuma_levels_dir,
    const char *level_id,
    const char *base_ctx,
    const char *orig_image_name,
    const char *dest_folder,
    char *out_bg_filename,
    size_t max_bg
) {
    if (!zuma_levels_dir || !level_id || !dest_folder) return false;

    static const char *const exts[] = {"jpg", "png", "jpeg", "gif", "webp", "bmp"};
    const char *candidates[2];
    candidates[0] = (orig_image_name && orig_image_name[0]) ? orig_image_name : level_id;
    candidates[1] = level_id;

    char src_path[MAX_PATH];
    for (int c = 0; c < 2; ++c) {
        if (zupather_resolve_zuma_custom_path(zuma_levels_dir, base_ctx, candidates[c], false, exts, 6, src_path, sizeof(src_path))) {
            char ext[16] = "jpg";
            image_get_extension(src_path, ext, sizeof(ext));
            if (ext[0] == '\0') snprintf(ext, sizeof(ext), "jpg");
            char dest_path[MAX_PATH];
            snprintf(dest_path, sizeof(dest_path), "%s\\%s.%s", dest_folder, level_id, ext);
            if (CopyFileA(src_path, dest_path, FALSE)) {
                if (out_bg_filename && max_bg > 0) {
                    snprintf(out_bg_filename, max_bg, "%s.%s", level_id, ext);
                }
                return true;
            }
        }
    }

    /* Fallback: search in Zuma's parent images/ directory */
    char parent_images[MAX_PATH];
    snprintf(parent_images, sizeof(parent_images), "%s\\..\\images", zuma_levels_dir);
    for (int c = 0; c < 2; ++c) {
        for (int e = 0; e < 6; ++e) {
            snprintf(src_path, sizeof(src_path), "%s\\%s.%s", parent_images, candidates[c], exts[e]);
            if (GetFileAttributesA(src_path) != INVALID_FILE_ATTRIBUTES) {
                char dest_path[MAX_PATH];
                snprintf(dest_path, sizeof(dest_path), "%s\\%s.%s", dest_folder, level_id, exts[e]);
                if (CopyFileA(src_path, dest_path, FALSE)) {
                    if (out_bg_filename && max_bg > 0) {
                        snprintf(out_bg_filename, max_bg, "%s.%s", level_id, exts[e]);
                    }
                    return true;
                }
            }
        }
    }

    return false;
}

static bool copy_zuma_curves_and_generate_zupath(
    const char *zuma_levels_dir,
    const char *level_id,
    const char *base_ctx,
    char curves[MAX_PATHS][128],
    int curve_count,
    const char *dest_folder,
    char *out_error_buf,
    size_t error_buf_size
) {
    if (out_error_buf && error_buf_size > 0) out_error_buf[0] = '\0';
    if (!zuma_levels_dir || !level_id || !dest_folder) {
        if (out_error_buf && error_buf_size > 0) {
            snprintf(out_error_buf, error_buf_size, "Invalid parameter (missing directory or level ID).");
        }
        return false;
    }

    char src_folder[MAX_PATH];
    snprintf(src_folder, sizeof(src_folder), "%s\\%s", zuma_levels_dir, level_id);

    int actual_count = (curve_count > 0 && curve_count <= MAX_PATHS) ? curve_count : 1;
    BezierPath *bpaths = (BezierPath *)calloc((size_t)actual_count, sizeof(BezierPath));
    if (!bpaths) return false;

    static const char *const kDatExts[] = {"dat"};
    for (int k = 0; k < actual_count; ++k) {
        const char *cname = (curves[k][0] != '\0') ? curves[k] : level_id;
        bezier_path_init(&bpaths[k], cname);

        char src_dat[MAX_PATH] = {0};
        if (!zupather_resolve_zuma_custom_path(zuma_levels_dir, base_ctx, cname, false, kDatExts, 1, src_dat, sizeof(src_dat))) {
            /* Legacy fallbacks inside level_id/ and levels/ */
            snprintf(src_dat, sizeof(src_dat), "%s\\%s.dat", src_folder, cname);
            if (GetFileAttributesA(src_dat) == INVALID_FILE_ATTRIBUTES) {
                if (actual_count > 1) snprintf(src_dat, sizeof(src_dat), "%s\\%s-%d.dat", src_folder, level_id, k + 1);
                else                  snprintf(src_dat, sizeof(src_dat), "%s\\%s.dat", src_folder, level_id);
            }
            if (GetFileAttributesA(src_dat) == INVALID_FILE_ATTRIBUTES) {
                snprintf(src_dat, sizeof(src_dat), "%s\\%s.dat", zuma_levels_dir, cname);
                if (GetFileAttributesA(src_dat) == INVALID_FILE_ATTRIBUTES) {
                    if (actual_count > 1) snprintf(src_dat, sizeof(src_dat), "%s\\%s-%d.dat", zuma_levels_dir, level_id, k + 1);
                    else                  snprintf(src_dat, sizeof(src_dat), "%s\\%s.dat", zuma_levels_dir, level_id);
                }
            }
        }

        char dest_dat[MAX_PATH];
        if (actual_count > 1) {
            snprintf(dest_dat, sizeof(dest_dat), "%s\\%s-%d.dat", dest_folder, level_id, k + 1);
        } else {
            snprintf(dest_dat, sizeof(dest_dat), "%s\\%s.dat", dest_folder, level_id);
        }

        if (GetFileAttributesA(src_dat) == INVALID_FILE_ATTRIBUTES) {
            if (out_error_buf && error_buf_size > 0) {
                snprintf(out_error_buf, error_buf_size,
                    "Zuma curve file '%s.dat' not found under:\n  - %s\n  - %s",
                    cname, src_folder, zuma_levels_dir);
            }
            for (int i = 0; i <= k; ++i) bezier_path_free(&bpaths[i]);
            free(bpaths);
            return false;
        }

        CopyFileA(src_dat, dest_dat, FALSE);
        DatImportError dat_err = DAT_ERR_OK;
        if (!bezier_path_import_dat_ex(&bpaths[k], dest_dat, 0.0f, &dat_err)) {
            if (out_error_buf && error_buf_size > 0) {
                snprintf(out_error_buf, error_buf_size,
                    "Failed to parse Zuma curve data for track %d (%s):\nReason: %s",
                    k + 1, dest_dat, dat_import_error_to_string(dat_err));
            }
            for (int i = 0; i <= k; ++i) bezier_path_free(&bpaths[i]);
            free(bpaths);
            return false;
        }

        path_cache_update(&bpaths[k]);
    }

    /* Save .zupath vector sidecar */
    char zupath_file[MAX_PATH];
    snprintf(zupath_file, sizeof(zupath_file), "%s\\%s.zupath", dest_folder, level_id);
    bezier_path_save_zupath(bpaths, actual_count, zupath_file);

    for (int k = 0; k < actual_count; ++k) {
        bezier_path_free(&bpaths[k]);
    }
    free(bpaths);

    return true;
}

static bool generate_zuma_settings_xml(
    const char *dest_folder,
    const char *level_id,
    const char *dispname,
    const char *custom_dir,
    int frog_gx, int frog_gy,
    const char *bg_filename,
    int img_w, int img_h,
    int curve_count,
    const LevelCutout *cutouts, int cutout_count,
    const LevelBackgroundAlpha *bgalphas, int bgalpha_count,
    const LevelSprite *sprites, int sprite_count,
    const TreasurePoint *coins, int coin_count,
    const LevelVariantDef *variants, int variant_count,
    const char *extra_attrs
) {
    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\settings.xml", dest_folder);

    FILE *f = fopen(xml_path, "w");
    if (!f) return false;

    const char *safe_name = (level_id && level_id[0]) ? level_id : "level";
    const char *safe_title = (dispname && dispname[0]) ? dispname : safe_name;
    int cv_w = (img_w > 0) ? img_w : 640;
    int cv_h = (img_h > 0) ? img_h : 480;

    fprintf(f, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    fprintf(f, "<!--\n");
    fprintf(f, "    ZuPather Canvas Configuration\n");
    fprintf(f, "    CanvasName: %s\n", safe_name);
    fprintf(f, "    CanvasTitle: %s\n", safe_title);
    fprintf(f, "    CanvasWidth: %d\n", cv_w);
    fprintf(f, "    CanvasHeight: %d\n", cv_h);
    if (bg_filename && bg_filename[0] && _stricmp(bg_filename, "none") != 0) {
        fprintf(f, "    BackgroundImage: %s\n", bg_filename);
        fprintf(f, "    ImageWidth: %d\n", cv_w);
        fprintf(f, "    ImageHeight: %d\n", cv_h);
        fprintf(f, "    ImageResized: true\n");
    } else {
        fprintf(f, "    BackgroundImage: none\n");
        fprintf(f, "    ImageWidth: 0\n");
        fprintf(f, "    ImageHeight: 0\n");
        fprintf(f, "    ImageResized: false\n");
    }
    fprintf(f, "    FrogGX: %d\n", frog_gx);
    fprintf(f, "    FrogGY: %d\n", frog_gy);
    fprintf(f, "    TreasurePointCount: %d\n", coin_count);
    fprintf(f, "    CutoutCount: %d\n", cutout_count);
    fprintf(f, "    SpriteCount: %d\n", sprite_count);
    fprintf(f, "    BackgroundAlphaCount: %d\n", bgalpha_count);
    int actual_paths = (curve_count > 0 && curve_count <= 10) ? curve_count : 1;
    char prog_id[64];
    get_level_progression_id(actual_paths, g_level_difficulty, prog_id, sizeof(prog_id));
    const char *diff_str = level_difficulty_to_string(g_level_difficulty);
    fprintf(f, "    Progression: %s\n", prog_id);
    fprintf(f, "    Difficulty: %s\n", diff_str);
    fprintf(f, "-->\n");
    fprintf(f, "<Levels>\n");

    /* Graphics tag */
    fprintf(f, "    <Graphics id=\"%s\" image=\"%s\"", safe_name, safe_name);
    if (curve_count <= 1) {
        fprintf(f, " curve=\"%s\"", safe_name);
    } else {
        for (int p = 0; p < curve_count; ++p) {
            char cname[128];
            snprintf(cname, sizeof(cname), "%s-%d", safe_name, p + 1);
            if (p == 0) {
                fprintf(f, " curve=\"%s\"", cname);
            } else {
                fprintf(f, " curve%d=\"%s\"", p + 1, cname);
            }
        }
    }
    fprintf(f, " dispname=\"%s\" gx=\"%d\" gy=\"%d\"", safe_title, frog_gx, frog_gy);
    if (custom_dir && custom_dir[0]) {
        fprintf(f, " dir=\"%s\"", custom_dir);
    }
    if (extra_attrs && extra_attrs[0]) {
        fprintf(f, "%s", extra_attrs);
    }
    fprintf(f, ">\n");
    for (int v = 0; v < variant_count; ++v) {
        const LevelVariantDef *vd = &variants[v];
        if (!vd->id[0]) continue;
        fprintf(f, "        <Variant id=\"%s\"", vd->id);
        if (vd->dispname[0])      fprintf(f, " dispname=\"%s\"", vd->dispname);
        if (vd->thumbnail[0])     fprintf(f, " thumbnail=\"%s\"", vd->thumbnail);
        if (vd->image[0])         fprintf(f, " image=\"%s\"", vd->image);
        if (vd->leveldispname[0]) fprintf(f, " leveldispname=\"%s\"", vd->leveldispname);
        if (vd->dir[0])           fprintf(f, " dir=\"%s\"", vd->dir);
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            if (!vd->curves[c][0]) continue;
            if (c == 0) fprintf(f, " curve=\"%s\"", vd->curves[c]);
            else        fprintf(f, " curve%d=\"%s\"", c + 1, vd->curves[c]);
        }
        if (vd->ov_flags & EVF_X) fprintf(f, " gx=\"%d\"", (int)vd->gx);
        if (vd->ov_flags & EVF_Y) fprintf(f, " gy=\"%d\"", (int)vd->gy);
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            if (!vd->has_skullrot[c]) continue;
            if (c == 0) fprintf(f, " skullrot=\"%d\"", (int)vd->skullrot[c]);
            else        fprintf(f, " skullrot%d=\"%d\"", c + 1, (int)vd->skullrot[c]);
        }
        if (vd->ov_flags & EVF_SPACE)       fprintf(f, " space=\"%s\"", vd->space ? "true" : "false");
        if (vd->ov_flags & EVF_DRAWCURVE)   fprintf(f, " drawcurve=\"%s\"", vd->drawcurve ? "true" : "false");
        if (vd->ov_flags & EVF_DRAWTUNNELS) fprintf(f, " drawtunnels=\"%s\"", vd->drawtunnels ? "true" : "false");
        if (vd->ov_flags & EVF_DESTROYALL)  fprintf(f, " destroyall=\"%s\"", vd->destroyall ? "true" : "false");
        if ((vd->ov_flags & EVF_CURVECOLOR) && vd->curvecolor_str[0]) fprintf(f, " curvecolor=\"%s\"", vd->curvecolor_str);
        if ((vd->ov_flags & EVF_BGCOLOR) && vd->bgcolor_str[0])       fprintf(f, " bgcolor=\"%s\"", vd->bgcolor_str);
        if (vd->ov_flags & EVF_FIRESPEED)   { char b[32]; format_xml_float(b, sizeof(b), (double)vd->firespeed); fprintf(f, " firespeed=\"%s\"", b); }
        if (vd->ov_flags & EVF_RELOADDELAY) fprintf(f, " reloaddelay=\"%d\"", (int)vd->reloaddelay);
        if (vd->ov_flags & EVF_DIFFICULTY)  fprintf(f, " difficulty=\"%d\"", (int)vd->difficulty);
        if (vd->ov_flags & EVF_HUEROT)      fprintf(f, " huerot=\"%d\"", (int)vd->huerot);
        if (vd->ov_flags & EVF_TREASUREFRQ) fprintf(f, " treasurefreq=\"%d\"", (int)vd->treasurefreq);
        if (vd->ov_flags & EVF_PARTIME)     fprintf(f, " partime=\"%d\"", (int)vd->partime);
        fprintf(f, " />\n");
    }
    for (int r = 0; r < g_extravar_rule_count; ++r) {
        const LevelExtraVarRule *er = &g_extravar_rules[r];
        if (!er->when_expr[0] && er->kind != EVR_GENERIC) continue;
        switch (er->kind) {
            case EVR_DISPNAME:
                fprintf(f, "        <DispName value=\"%s\"", er->str_val);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_IMAGE:
                fprintf(f, "        <Image value=\"%s\"", er->str_val);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_DIR:
                fprintf(f, "        <Dir value=\"%s\"", er->str_val);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_CURVE:
                fprintf(f, "        <Curve index=\"%d\" value=\"%s\"", er->index > 0 ? er->index : 1, er->str_val);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_FROG:
                fprintf(f, "        <Frog");
                if (er->flags & EVF_X) fprintf(f, " gx=\"%d\"", (int)er->x);
                if (er->flags & EVF_Y) fprintf(f, " gy=\"%d\"", (int)er->y);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_SKULLROT:
                fprintf(f, "        <SkullRot");
                if (er->index > 0) fprintf(f, " index=\"%d\"", er->index);
                fprintf(f, " value=\"%d\"", (int)er->skullrot);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_CURVESTYLE:
                fprintf(f, "        <CurveStyle");
                if (er->index > 0) fprintf(f, " index=\"%d\"", er->index);
                if (er->flags & EVF_DRAWCURVE)   fprintf(f, " drawcurve=\"%s\"", er->drawcurve ? "true" : "false");
                if (er->flags & EVF_DRAWTUNNELS) fprintf(f, " drawtunnels=\"%s\"", er->drawtunnels ? "true" : "false");
                if (er->flags & EVF_DESTROYALL)  fprintf(f, " destroyall=\"%s\"", er->destroyall ? "true" : "false");
                if ((er->flags & EVF_CURVECOLOR) && er->curvecolor_str[0]) fprintf(f, " curvecolor=\"%s\"", er->curvecolor_str);
                if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                fprintf(f, " />\n");
                break;
            case EVR_GENERIC:
                if (er->name[0]) {
                    fprintf(f, "        <Var name=\"%s\"", er->name);
                    if (er->index > 0) fprintf(f, " index=\"%d\"", er->index);
                    fprintf(f, " value=\"%s\"", er->str_val);
                    if (er->when_expr[0]) fprintf(f, " when=\"%s\"", er->when_expr);
                    fprintf(f, " />\n");
                }
                break;
            default: break;
        }
    }
    fprintf(f, "        <!-- Zuma Deluxe Visual Elements (Child tags ordered: BackgroundAlpha -> Sprite -> Cutout -> TreasurePoint) -->\n");

    /* BackgroundAlpha elements */
    if (bgalpha_count > 0) {
        for (int i = 0; i < bgalpha_count; ++i) {
            const char *xml_img = (bgalphas[i].image_name[0] == '_') ? (bgalphas[i].image_name + 1) : bgalphas[i].image_name;
            fprintf(f, "        <BackgroundAlpha image=\"%s\" x=\"%d\" y=\"%d\" vx=\"%d\" vy=\"%d\"",
                    xml_img, bgalphas[i].x, bgalphas[i].y, bgalphas[i].vx, bgalphas[i].vy);
            if (bgalphas[i].when_expr[0]) {
                fprintf(f, " when=\"%s\"", bgalphas[i].when_expr);
            }
            fprintf(f, " />\n");
        }
    } else {
        fprintf(f, "        <!-- <BackgroundAlpha image=\"water\" x=\"0\" y=\"0\" vx=\"0\" vy=\"1\" /> -->\n");
    }

    /* Sprite & Cutout elements (merged in ascending xml_order for equal-pri occlusion parity) */
    if (sprite_count > 0 || cutout_count > 0) {
        typedef struct {
            int type; /* 0 = Cutout, 1 = Sprite */
            int idx;
            int xml_order;
        } BatchOverlayWriteItem;
        BatchOverlayWriteItem w_items[MAX_CUTOUTS + MAX_SPRITES];
        int w_count = 0;
        for (int i = 0; i < sprite_count; ++i) {
            w_items[w_count].type = 1;
            w_items[w_count].idx = i;
            w_items[w_count].xml_order = sprites[i].xml_order;
            w_count++;
        }
        for (int i = 0; i < cutout_count; ++i) {
            w_items[w_count].type = 0;
            w_items[w_count].idx = i;
            w_items[w_count].xml_order = cutouts[i].xml_order;
            w_count++;
        }
        for (int a = 0; a < w_count - 1; ++a) {
            for (int b = a + 1; b < w_count; ++b) {
                if (w_items[a].xml_order > w_items[b].xml_order ||
                    (w_items[a].xml_order == w_items[b].xml_order &&
                     (w_items[a].type > w_items[b].type || (w_items[a].type == w_items[b].type && w_items[a].idx > w_items[b].idx)))) {
                    BatchOverlayWriteItem tmp = w_items[a];
                    w_items[a] = w_items[b];
                    w_items[b] = tmp;
                }
            }
        }
        for (int w = 0; w < w_count; ++w) {
            if (w_items[w].type == 1) {
                int i = w_items[w].idx;
                int pri = overlay_effective_pri(sprites[i].pri);
                fprintf(f, "        <Sprite pri=\"%d\" image=\"%s\" x=\"%d\" y=\"%d\"",
                        pri, sprites[i].image_name, sprites[i].x, sprites[i].y);
                if (sprites[i].blend_mode > 0 && sprites[i].blend_mode < BLEND_MODE_COUNT) {
                    const char *bkey = get_zuma_blend_mode_xml_key(sprites[i].blend_mode);
                    fprintf(f, " blend=\"%s\"", bkey);
                }
                if (sprites[i].opacity >= 0.0f && sprites[i].opacity < 0.999f) {
                    char op_buf[32];
                    format_xml_float(op_buf, sizeof(op_buf), (double)sprites[i].opacity);
                    fprintf(f, " opacity=\"%s\"", op_buf);
                }
                if (sprites[i].when_expr[0]) {
                    fprintf(f, " when=\"%s\"", sprites[i].when_expr);
                }
                fprintf(f, " />\n");
            } else {
                int i = w_items[w].idx;
                int pri = overlay_effective_pri(cutouts[i].pri);
                fprintf(f, "        <Cutout pri=\"%d\" image=\"%s\" x=\"%d\" y=\"%d\"",
                        pri, cutouts[i].image_name, cutouts[i].x, cutouts[i].y);
                if (cutouts[i].when_expr[0]) {
                    fprintf(f, " when=\"%s\"", cutouts[i].when_expr);
                }
                fprintf(f, " />\n");
            }
        }
    }
    if (sprite_count == 0) {
        fprintf(f, "        <!-- <Sprite image=\"tree\" x=\"100\" y=\"200\" /> -->\n");
    }
    if (cutout_count == 0) {
        fprintf(f, "        <!-- <Cutout pri=\"1\" image=\"tunnel\" x=\"0\" y=\"0\" /> -->\n");
    }

    /* TreasurePoint elements */
    if (coin_count > 0) {
        for (int i = 0; i < coin_count; ++i) {
            int d = coins[i].dist1 > 0 ? coins[i].dist1 : 35;
            if (coins[i].when_expr[0]) {
                fprintf(f, "        <TreasurePoint x=\"%d\" y=\"%d\" dist1=\"%d\" when=\"%s\" />\n",
                        coins[i].x, coins[i].y, d, coins[i].when_expr);
            } else {
                fprintf(f, "        <TreasurePoint x=\"%d\" y=\"%d\" dist1=\"%d\" />\n",
                        coins[i].x, coins[i].y, d);
            }
        }
    } else {
        fprintf(f, "        <!-- <TreasurePoint x=\"100\" y=\"100\" dist1=\"35\" /> -->\n");
    }

    fprintf(f, "    </Graphics>\n");
    fprintf(f, "</Levels>\n");

    fclose(f);
    return true;
}

static int find_index_in_comma_list(const char *list, const char *target) {
    if (!list || !target || !target[0]) return -1;
    int idx = 0;
    const char *p = list;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        const char *next = strchr(p, ',');
        size_t len = next ? (size_t)(next - p) : strlen(p);
        while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t' || p[len - 1] == '\r' || p[len - 1] == '\n')) {
            len--;
        }
        if (len == strlen(target) && _strnicmp(p, target, len) == 0) {
            return idx;
        }
        idx++;
        if (!next) break;
        p = next + 1;
    }
    return -1;
}

static bool get_index_from_comma_list(const char *list, int target_idx, char *out_val, size_t out_sz) {
    if (!list || target_idx < 0 || !out_val || out_sz == 0) return false;
    out_val[0] = '\0';
    int idx = 0;
    const char *p = list;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        const char *next = strchr(p, ',');
        size_t len = next ? (size_t)(next - p) : strlen(p);
        while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t' || p[len - 1] == '\r' || p[len - 1] == '\n')) {
            len--;
        }
        if (idx == target_idx) {
            if (len >= out_sz) len = out_sz - 1;
            strncpy(out_val, p, len);
            out_val[len] = '\0';
            return true;
        }
        idx++;
        if (!next) break;
        p = next + 1;
    }
    return false;
}

static bool get_loose_xml_attr_str(const char *text, const char *attr_name, char *out_val, size_t max_len) {
    if (!text || !attr_name || !out_val || max_len == 0) return false;
    out_val[0] = '\0';
    const char *p = text;
    size_t nlen = strlen(attr_name);
    while ((p = strstr(p, attr_name)) != NULL) {
        if (p > text && (isalnum((unsigned char)*(p - 1)) || *(p - 1) == '_')) {
            p += nlen;
            continue;
        }
        const char *after = p + nlen;
        while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
        if (*after == '=') {
            after++;
            while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') after++;
            if (*after == '"' || *after == '\'') {
                char quote = *after;
                after++;
                const char *end = strchr(after, quote);
                if (!end) return false;
                size_t len = (size_t)(end - after);
                if (len >= max_len) len = max_len - 1;
                strncpy(out_val, after, len);
                out_val[len] = '\0';
                return true;
            } else {
                const char *end = after;
                while (*end && *end != ' ' && *end != '\t' && *end != '>' && *end != '/' && *end != '\r' && *end != '\n') end++;
                size_t len = (size_t)(end - after);
                if (len >= max_len) len = max_len - 1;
                strncpy(out_val, after, len);
                out_val[len] = '\0';
                return (len > 0);
            }
        }
        p += nlen;
    }
    return false;
}

static bool find_zuma_settings_value(const char *xml_buf, const char *level_id, const char *attr_name, char *out_val, size_t out_sz) {
    if (!xml_buf || !level_id || !level_id[0] || !attr_name || !out_val || out_sz == 0) return false;
    out_val[0] = '\0';

    char search_pattern[128];
    snprintf(search_pattern, sizeof(search_pattern), "<Settings id=\"%s\"", level_id);
    const char *p = strstr(xml_buf, search_pattern);
    if (!p) {
        snprintf(search_pattern, sizeof(search_pattern), "<Settings id='%s'", level_id);
        p = strstr(xml_buf, search_pattern);
    }
    if (!p) {
        snprintf(search_pattern, sizeof(search_pattern), "<Settings id=\"%s_settings\"", level_id);
        p = strstr(xml_buf, search_pattern);
    }

    if (!p) {
        const char *sp = strstr(xml_buf, "<StageProgression");
        if (sp) {
            const char *sp_end = strstr(sp, "/>");
            if (!sp_end) sp_end = strstr(sp, "</StageProgression>");
            if (!sp_end) sp_end = sp + 8192;

            for (int s = 1; s <= 15; ++s) {
                char stage_key[32], diffi_key[32];
                snprintf(stage_key, sizeof(stage_key), "stage%d", s);
                snprintf(diffi_key, sizeof(diffi_key), "diffi%d", s);

                char stage_list[512] = {0};
                char diffi_list[512] = {0};

                const char *st_ptr = strstr(sp, stage_key);
                if (st_ptr && st_ptr < sp_end) {
                    get_loose_xml_attr_str(st_ptr, stage_key, stage_list, sizeof(stage_list));
                }

                int target_idx = find_index_in_comma_list(stage_list, level_id);
                if (target_idx >= 0) {
                    const char *df_ptr = strstr(sp, diffi_key);
                    if (df_ptr && df_ptr < sp_end) {
                        get_loose_xml_attr_str(df_ptr, diffi_key, diffi_list, sizeof(diffi_list));
                        char matched_diffi[64] = {0};
                        if (get_index_from_comma_list(diffi_list, target_idx, matched_diffi, sizeof(matched_diffi)) && matched_diffi[0]) {
                            snprintf(search_pattern, sizeof(search_pattern), "<Settings id=\"%s\"", matched_diffi);
                            p = strstr(xml_buf, search_pattern);
                            if (!p) {
                                snprintf(search_pattern, sizeof(search_pattern), "<Settings id='%s'", matched_diffi);
                                p = strstr(xml_buf, search_pattern);
                            }
                            if (p) break;
                        }
                    }
                }
            }
        }
    }

    if (p) {
        const char *tag_end = strchr(p, '>');
        if (tag_end) {
            char tag_buf[1024] = {0};
            size_t tlen = (size_t)(tag_end - p + 1);
            if (tlen >= sizeof(tag_buf)) tlen = sizeof(tag_buf) - 1;
            strncpy(tag_buf, p, tlen);
            tag_buf[tlen] = '\0';

            return get_loose_xml_attr_str(tag_buf, attr_name, out_val, out_sz);
        }
    }

    return false;
}

static int zp_modal_add_variant(
    LevelVariantDef *vars, int *cnt,
    const char *raw_id, const char *disp, const char *thumb, const char *img
) {
    if (!vars || !cnt || !raw_id) return -1;
    const char *s = raw_id;
    while (*s == ' ' || *s == '\t') s++;
    char clean[64];
    snprintf(clean, sizeof(clean), "%s", s);
    size_t len = strlen(clean);
    while (len > 0 && (clean[len - 1] == ' ' || clean[len - 1] == '\t')) clean[--len] = '\0';
    if (!clean[0] || zupather_is_var_default(clean)) return -1;

    for (int i = 0; i < *cnt; ++i) {
        if (_stricmp(vars[i].id, clean) == 0) {
            if (disp && disp[0]) snprintf(vars[i].dispname, sizeof(vars[i].dispname), "%s", disp);
            if (thumb && thumb[0]) snprintf(vars[i].thumbnail, sizeof(vars[i].thumbnail), "%s", thumb);
            if (img && img[0]) snprintf(vars[i].image, sizeof(vars[i].image), "%s", img);
            return i;
        }
    }
    if (*cnt >= MAX_LEVEL_VARIANTS) return -1;
    LevelVariantDef *v = &vars[(*cnt)++];
    memset(v, 0, sizeof(*v));
    snprintf(v->id, sizeof(v->id), "%s", clean);
    if (disp && disp[0]) {
        snprintf(v->dispname, sizeof(v->dispname), "%s", disp);
    } else {
        snprintf(v->dispname, sizeof(v->dispname), "%s", clean);
        if (v->dispname[0] >= 'a' && v->dispname[0] <= 'z') v->dispname[0] -= ('a' - 'A');
    }
    if (thumb && thumb[0]) snprintf(v->thumbnail, sizeof(v->thumbnail), "%s", thumb);
    if (img && img[0]) snprintf(v->image, sizeof(v->image), "%s", img);
    return *cnt - 1;
}

static void zp_modal_parse_vars_attr(LevelVariantDef *vars, int *cnt, const char *vars_attr) {
    if (!vars_attr || !vars_attr[0]) return;
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", vars_attr);
    char *p = buf;
    while (*p) {
        while (*p == ';' || *p == ',' || *p == ' ' || *p == '\t') p++;
        if (!*p) break;
        char *semi = strchr(p, ';');
        char *comma = strchr(p, ',');
        char *sep = (semi && comma) ? ((semi < comma) ? semi : comma) : (semi ? semi : comma);
        if (sep) *sep = '\0';
        char *f1 = p;
        char *c1 = strchr(f1, ':');
        char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
        char *c3 = c2 ? strchr(c2 + 1, ':') : NULL;
        if (c1) *c1 = '\0';
        if (c2) *c2 = '\0';
        if (c3) *c3 = '\0';
        zp_modal_add_variant(vars, cnt, f1, c1 ? (c1 + 1) : NULL, c2 ? (c2 + 1) : NULL, c3 ? (c3 + 1) : NULL);
        if (sep) p = sep + 1;
        else break;
    }
}

static void zp_modal_register_variants_from_when(LevelVariantDef *vars, int *cnt, const char *when_expr) {
    if (!when_expr || !when_expr[0]) return;
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", when_expr);
    char *p = buf;
    while (*p) {
        while (*p == ',' || *p == '|' || *p == ' ' || *p == '\t') p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != ',' && *p != '|') p++;
        char saved = *p;
        *p = '\0';
        while (*start == ' ' || *start == '\t') start++;
        if (*start == '!') start++;
        zp_modal_add_variant(vars, cnt, start, NULL, NULL, NULL);
        if (saved) p++;
        else break;
    }
}

typedef struct {
    char orig_ref[256];
    char local_stem[128];
} ZpImportLocEntry;

static bool zp_loc_stem_taken(const ZpImportLocEntry *map, int map_cnt, const char *cand, const char *ignore_ref) {
    for (int k = 0; k < map_cnt; ++k) {
        if (ignore_ref && _stricmp(map[k].orig_ref, ignore_ref) == 0) continue;
        if (_stricmp(map[k].local_stem, cand) == 0) return true;
    }
    return false;
}

static void zp_import_localize_asset_name(
    const char *src_ref,
    const char *fallback_stem,
    bool strip_underscore,
    ZpImportLocEntry *map,
    int *map_cnt,
    int map_cap,
    char *out_stem,
    size_t out_sz
) {
    if (!out_stem || out_sz == 0) return;
    out_stem[0] = '\0';
    if (!src_ref || !src_ref[0]) src_ref = fallback_stem;
    if (!src_ref || !src_ref[0]) return;

    for (int k = 0; k < *map_cnt; ++k) {
        if (_stricmp(map[k].orig_ref, src_ref) == 0) {
            snprintf(out_stem, out_sz, "%s", map[k].local_stem);
            return;
        }
    }

    char base[128] = {0};
    if (!zupather_is_custom_asset_path(src_ref)) {
        const char *clean = (strip_underscore && src_ref[0] == '_') ? (src_ref + 1) : src_ref;
        snprintf(base, sizeof(base), "%s", clean[0] ? clean : (fallback_stem ? fallback_stem : "asset"));
    } else {
        const char *p1 = strrchr(src_ref, '/');
        const char *p2 = strrchr(src_ref, '\\');
        const char *bn = (p1 && p2) ? (p1 > p2 ? p1 + 1 : p2 + 1)
                       : (p1 ? p1 + 1 : (p2 ? p2 + 1 : src_ref));
        if (strip_underscore && bn[0] == '_') bn++;
        char raw[128];
        snprintf(raw, sizeof(raw), "%s", bn);
        char *dot = strrchr(raw, '.');
        if (dot) {
            const char *ext = dot + 1;
            if (_stricmp(ext, "png") == 0 || _stricmp(ext, "jpg") == 0 || _stricmp(ext, "jpeg") == 0 ||
                _stricmp(ext, "gif") == 0 || _stricmp(ext, "webp") == 0 || _stricmp(ext, "bmp") == 0) {
                *dot = '\0';
            }
        }
        int d = 0;
        for (int i = 0; raw[i] && d < (int)sizeof(base) - 1; ++i) {
            unsigned char c = (unsigned char)raw[i];
            if (isalnum(c) || c == '_' || c == '-') base[d++] = (char)c;
            else base[d++] = '_';
        }
        base[d] = '\0';
        if (!base[0]) snprintf(base, sizeof(base), "%s", fallback_stem ? fallback_stem : "asset");
    }

    char cand[128];
    snprintf(cand, sizeof(cand), "%s", base);
    if (zupather_is_custom_asset_path(src_ref)) {
        int suffix = 2;
        while (zp_loc_stem_taken(map, *map_cnt, cand, src_ref)) {
            snprintf(cand, sizeof(cand), "%s%d", base, suffix++);
        }
    }

    if (*map_cnt < map_cap) {
        snprintf(map[*map_cnt].orig_ref, sizeof(map[*map_cnt].orig_ref), "%s", src_ref);
        snprintf(map[*map_cnt].local_stem, sizeof(map[*map_cnt].local_stem), "%s", cand);
        (*map_cnt)++;
    }
    snprintf(out_stem, out_sz, "%s", cand);
}

static bool import_zuma_level_to_canvas(HWND hwnd_dlg, const char *level_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !level_id || !level_id[0]) {
        show_themed_notice_dialog(hwnd_dlg, "Notice", "Zuma Folder Required", "Please configure the Zuma Deluxe folder first.", 460, 240);
        return false;
    }

    g_level_difficulty = LEVEL_DIFF_MEDIUM;

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    FILE *f = fopen(xml_path, "rb");
    if (!f) {
        show_themed_notice_dialog(hwnd_dlg, "Import Error", "Missing levels.xml", "Could not open levels.xml in the Zuma Deluxe directory.", 480, 240);
        return false;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) {
        fclose(f);
        return false;
    }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        fclose(f);
        return false;
    }
    fread(buf, 1, sz, f);
    fclose(f);
    buf[sz] = '\0';

    /* Locate the <Graphics id="level_id" ...> node */
    char search_id[128];
    snprintf(search_id, sizeof(search_id), "id=\"%s\"", level_id);

    const char *p = buf;
    const char *found_gfx = NULL;
    while ((p = strstr(p, search_id)) != NULL) {
        const char *tag_start = p;
        while (tag_start > buf && *tag_start != '<' && *tag_start != '>') tag_start--;
        if (tag_start >= buf && *tag_start == '<' && strncasecmp(tag_start, "<Graphics", 9) == 0) {
            found_gfx = tag_start;
            break;
        }
        p += strlen(search_id);
    }

    if (!found_gfx) {
        free(buf);
        show_themed_notice_dialog(hwnd_dlg, "Import Error", "Level Definition Missing", "Could not locate graphics definition for the selected level in levels.xml.", 500, 240);
        return false;
    }

    /* Extract the opening <Graphics ...> tag */
    const char *gfx_end = strchr(found_gfx, '>');
    if (!gfx_end) {
        free(buf);
        return false;
    }

    char gfx_tag[1024] = {0};
    size_t tag_len = (size_t)(gfx_end - found_gfx);
    if (tag_len >= sizeof(gfx_tag)) tag_len = sizeof(gfx_tag) - 1;
    strncpy(gfx_tag, found_gfx, tag_len);
    gfx_tag[tag_len] = '\0';

    char dispname[128] = {0};
    char custom_dir[128] = {0};
    char image_attr[128] = {0};
    char curve_names[MAX_PATHS][128];
    memset(curve_names, 0, sizeof(curve_names));
    int curve_count = 0;
    int frog_gx = 320;
    int frog_gy = 240;
    LevelVariantDef *imported_variants = (LevelVariantDef *)calloc(MAX_LEVEL_VARIANTS, sizeof(LevelVariantDef));
    int imported_variant_count = 0;
    if (!imported_variants) { free(buf); return false; }
    g_extravar_rule_count = 0;

    get_xml_attr_str(gfx_tag, "dispname", dispname, sizeof(dispname));
    if (dispname[0] == '\0') strncpy(dispname, level_id, sizeof(dispname) - 1);

    get_xml_attr_str(gfx_tag, "dir", custom_dir, sizeof(custom_dir));
    get_xml_attr_str(gfx_tag, "image", image_attr, sizeof(image_attr));
    if (image_attr[0] == '\0') strncpy(image_attr, level_id, sizeof(image_attr) - 1);

    char vars_attr[512] = {0};
    if (get_xml_attr_str(gfx_tag, "vars", vars_attr, sizeof(vars_attr)) && vars_attr[0]) {
        zp_modal_parse_vars_attr(imported_variants, &imported_variant_count, vars_attr);
    }
    if (get_xml_attr_str(gfx_tag, "variants", vars_attr, sizeof(vars_attr)) && vars_attr[0]) {
        zp_modal_parse_vars_attr(imported_variants, &imported_variant_count, vars_attr);
    }

    get_xml_attr_int(gfx_tag, "gx", &frog_gx);
    get_xml_attr_int(gfx_tag, "gy", &frog_gy);

    char c1[128] = {0};
    if (get_xml_attr_str(gfx_tag, "curve", c1, sizeof(c1)) && c1[0]) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", c1);
        curve_count = 1;
    } else if (get_xml_attr_str(gfx_tag, "curve1", c1, sizeof(c1)) && c1[0]) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", c1);
        curve_count = 1;
    }
    for (int k = 2; k <= MAX_PATHS; ++k) {
        char attr[16];
        snprintf(attr, sizeof(attr), "curve%d", k);
        char ck[128] = {0};
        if (get_xml_attr_str(gfx_tag, attr, ck, sizeof(ck)) && ck[0]) {
            snprintf(curve_names[curve_count], sizeof(curve_names[curve_count]), "%s", ck);
            curve_count++;
        }
    }
    if (curve_count == 0) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", level_id);
        curve_count = 1;
    }

    /* Extract extra Zuma Deluxe attributes (skullrot, space, drawcurve, drawtunnels, curvecolor, bgcolor, destroyall, huerot, treasurefreq, partime) */
    char extra_gfx_attrs[1024] = {0};
    char extra_val[64] = {0};
    if (get_xml_attr_str(gfx_tag, "skullrot", extra_val, sizeof(extra_val)) && extra_val[0]) {
        int sr = ((int)round(fmod(atof(extra_val), 360.0)) % 360 + 360) % 360;
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " skullrot=\"%d\"", sr);
    }
    if (get_xml_attr_str(gfx_tag, "space", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " space=\"%s\"", extra_val);
    }
    if (get_xml_attr_str(gfx_tag, "drawcurve", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " drawcurve=\"%s\"", extra_val);
    }
    if (get_xml_attr_str(gfx_tag, "drawtunnels", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " drawtunnels=\"%s\"", extra_val);
    }
    if (get_xml_attr_str(gfx_tag, "curvecolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " curvecolor=\"%s\"", extra_val);
    }
    if (get_xml_attr_str(gfx_tag, "bgcolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " bgcolor=\"%s\"", extra_val);
    }
    if (get_xml_attr_str(gfx_tag, "huerot", extra_val, sizeof(extra_val)) && extra_val[0]) {
        char hr_buf[32];
        format_xml_float(hr_buf, sizeof(hr_buf), atof(extra_val));
        snprintf(extra_gfx_attrs + strlen(extra_gfx_attrs), sizeof(extra_gfx_attrs) - strlen(extra_gfx_attrs), " huerot=\"%s\"", hr_buf);
    }

    /* Find the closing </Graphics> */
    const char *block_end = strstr(gfx_end, "</Graphics>");
    if (!block_end) {
        block_end = strstr(gfx_end, "<Graphics");
        if (!block_end) block_end = strstr(gfx_end, "<Settings");
        if (!block_end) block_end = buf + sz;
    }

    /* Parse child tags inside block (heap-allocated to protect 32-bit stack) */
    LevelBackgroundAlpha *bgalphas = (LevelBackgroundAlpha *)calloc(MAX_BG_ALPHAS, sizeof(LevelBackgroundAlpha));
    char (*orig_bg_images)[128] = (char (*)[128])calloc(MAX_BG_ALPHAS, 128);
    int bgalpha_count = 0;

    LevelSprite *sprites = (LevelSprite *)calloc(MAX_SPRITES, sizeof(LevelSprite));
    char (*orig_sprite_images)[128] = (char (*)[128])calloc(MAX_SPRITES, 128);
    int sprite_count = 0;

    LevelCutout *cutouts = (LevelCutout *)calloc(MAX_CUTOUTS, sizeof(LevelCutout));
    char (*orig_cutout_images)[128] = (char (*)[128])calloc(MAX_CUTOUTS, 128);
    int cutout_count = 0;

    TreasurePoint *coins = (TreasurePoint *)calloc(MAX_TREASURE_POINTS, sizeof(TreasurePoint));
    int coin_count = 0;
    int overlay_seq = 0;
    if (!bgalphas || !orig_bg_images || !sprites || !orig_sprite_images || !cutouts || !orig_cutout_images || !coins) {
        free(bgalphas); free(orig_bg_images); free(sprites); free(orig_sprite_images);
        free(cutouts); free(orig_cutout_images); free(coins); free(imported_variants); free(buf);
        return false;
    }

    const char *scan = gfx_end;
    while (scan < block_end) {
        const char *tag_s = strchr(scan, '<');
        if (!tag_s || tag_s >= block_end) break;
        if (strncmp(tag_s, "<!--", 4) == 0) {
            const char *ce = strstr(tag_s + 4, "-->");
            scan = (ce && ce < block_end) ? (ce + 3) : block_end;
            continue;
        }
        const char *tag_e = strchr(tag_s, '>');
        if (!tag_e || tag_e > block_end) break;

        char elem[4096] = {0};
        size_t elen = (size_t)(tag_e - tag_s + 1);
        if (elen >= sizeof(elem)) elen = sizeof(elem) - 1;
        strncpy(elem, tag_s, elen);
        elem[elen] = '\0';

        if (strncasecmp(elem, "<Variant", 8) == 0 && (elem[8] == ' ' || elem[8] == '\t' || elem[8] == '/')) {
            char vid[64] = {0}, vdisp[64] = {0}, vthumb[128] = {0}, vimg[128] = {0};
            if (get_xml_attr_str(elem, "id", vid, sizeof(vid)) && vid[0]) {
                get_xml_attr_str(elem, "dispname", vdisp, sizeof(vdisp));
                get_xml_attr_str(elem, "thumbnail", vthumb, sizeof(vthumb));
                get_xml_attr_str(elem, "image", vimg, sizeof(vimg));
                int vidx = zp_modal_add_variant(imported_variants, &imported_variant_count, vid, vdisp, vthumb, vimg);
                if (vidx >= 0 && vidx < MAX_LEVEL_VARIANTS) {
                    zupather_parse_variant_tag_shorthands(&imported_variants[vidx], elem);
                }
            }
        } else if (strncasecmp(elem, "<DispName", 9) == 0 && (elem[9] == ' ' || elem[9] == '\t' || elem[9] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_DISPNAME;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            if (!get_xml_attr_str(elem, "value", r.str_val, sizeof(r.str_val))) get_xml_attr_str(elem, "dispname", r.str_val, sizeof(r.str_val));
            if (r.str_val[0]) { r.flags |= EVF_DISPNAME; zupather_add_extravar_rule(&r); }
        } else if (strncasecmp(elem, "<Image", 6) == 0 && (elem[6] == ' ' || elem[6] == '\t' || elem[6] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_IMAGE;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            if (!get_xml_attr_str(elem, "value", r.str_val, sizeof(r.str_val))) get_xml_attr_str(elem, "image", r.str_val, sizeof(r.str_val));
            if (r.str_val[0]) { r.flags |= EVF_IMAGE; zupather_add_extravar_rule(&r); }
        } else if (strncasecmp(elem, "<Dir", 4) == 0 && (elem[4] == ' ' || elem[4] == '\t' || elem[4] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_DIR;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            if (!get_xml_attr_str(elem, "value", r.str_val, sizeof(r.str_val))) get_xml_attr_str(elem, "dir", r.str_val, sizeof(r.str_val));
            if (r.str_val[0]) { r.flags |= EVF_DIR; zupather_add_extravar_rule(&r); }
        } else if (strncasecmp(elem, "<CurveStyle", 11) == 0) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_CURVESTYLE;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            int iv = 0; if (get_xml_attr_int(elem, "index", &iv)) r.index = (uint8_t)iv;
            char b[64] = {0};
            if (get_xml_attr_str(elem, "drawcurve", b, sizeof(b))) { r.flags |= EVF_DRAWCURVE; r.drawcurve = (_stricmp(b, "false") != 0 && strcmp(b, "0") != 0) ? 1 : 0; }
            if (get_xml_attr_str(elem, "drawtunnels", b, sizeof(b))) { r.flags |= EVF_DRAWTUNNELS; r.drawtunnels = (_stricmp(b, "false") != 0 && strcmp(b, "0") != 0) ? 1 : 0; }
            if (get_xml_attr_str(elem, "destroyall", b, sizeof(b))) { r.flags |= EVF_DESTROYALL; r.destroyall = (_stricmp(b, "false") != 0 && strcmp(b, "0") != 0) ? 1 : 0; }
            if (get_xml_attr_str(elem, "curvecolor", r.curvecolor_str, sizeof(r.curvecolor_str))) r.flags |= EVF_CURVECOLOR;
            zupather_add_extravar_rule(&r);
        } else if (strncasecmp(elem, "<Curve", 6) == 0 && (elem[6] == ' ' || elem[6] == '\t' || elem[6] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_CURVE; r.index = 1;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            int iv = 1; if (get_xml_attr_int(elem, "index", &iv)) r.index = (uint8_t)iv;
            if (!get_xml_attr_str(elem, "value", r.str_val, sizeof(r.str_val))) get_xml_attr_str(elem, "curve", r.str_val, sizeof(r.str_val));
            if (r.str_val[0]) { r.flags |= EVF_CURVE; zupather_add_extravar_rule(&r); }
        } else if (strncasecmp(elem, "<Frog", 5) == 0 && (elem[5] == ' ' || elem[5] == '\t' || elem[5] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_FROG;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            int iv = 0;
            if (get_xml_attr_int(elem, "gx", &iv) || get_xml_attr_int(elem, "x", &iv)) { r.flags |= EVF_X; r.x = iv; }
            if (get_xml_attr_int(elem, "gy", &iv) || get_xml_attr_int(elem, "y", &iv)) { r.flags |= EVF_Y; r.y = iv; }
            if (r.flags && r.when_expr[0]) zupather_add_extravar_rule(&r);
        } else if (strncasecmp(elem, "<SkullRot", 9) == 0) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_SKULLROT;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            int iv = 0; if (get_xml_attr_int(elem, "index", &iv)) r.index = (uint8_t)iv;
            if (get_xml_attr_int(elem, "value", &iv) || get_xml_attr_int(elem, "skullrot", &iv)) { r.flags |= EVF_SKULLROT; r.skullrot = iv; zupather_add_extravar_rule(&r); }
        } else if (strncasecmp(elem, "<Var", 4) == 0 && (elem[4] == ' ' || elem[4] == '\t' || elem[4] == '/')) {
            LevelExtraVarRule r; memset(&r, 0, sizeof(r)); r.kind = EVR_GENERIC;
            get_xml_attr_str(elem, "when", r.when_expr, sizeof(r.when_expr));
            get_xml_attr_str(elem, "name", r.name, sizeof(r.name));
            get_xml_attr_str(elem, "value", r.str_val, sizeof(r.str_val));
            int iv = 0; if (get_xml_attr_int(elem, "index", &iv)) r.index = (uint8_t)iv;
            if (r.name[0]) zupather_add_extravar_rule(&r);
        } else if (strncasecmp(elem, "<BackgroundAlpha", 16) == 0 && bgalpha_count < MAX_BG_ALPHAS) {
            LevelBackgroundAlpha *ba = &bgalphas[bgalpha_count];
            memset(ba, 0, sizeof(LevelBackgroundAlpha));
            get_xml_attr_int(elem, "x", &ba->x);
            get_xml_attr_int(elem, "y", &ba->y);
            get_xml_attr_int(elem, "vx", &ba->vx);
            get_xml_attr_int(elem, "vy", &ba->vy);
            ba->pri = 1;
            get_xml_attr_int(elem, "pri", &ba->pri);
            if (get_xml_attr_str(elem, "when", ba->when_expr, sizeof(ba->when_expr)) && ba->when_expr[0]) {
                zp_modal_register_variants_from_when(imported_variants, &imported_variant_count, ba->when_expr);
            }
            char bimg[128] = {0};
            get_xml_attr_str(elem, "image", bimg, sizeof(bimg));
            snprintf(orig_bg_images[bgalpha_count], sizeof(orig_bg_images[bgalpha_count]), "%s", bimg);
            bgalpha_count++;
        } else if (strncasecmp(elem, "<Sprite", 7) == 0 && sprite_count < MAX_SPRITES) {
            LevelSprite *sp = &sprites[sprite_count];
            memset(sp, 0, sizeof(LevelSprite));
            get_xml_attr_int(elem, "x", &sp->x);
            get_xml_attr_int(elem, "y", &sp->y);
            sp->pri = 0;
            get_xml_attr_int(elem, "pri", &sp->pri);
            sp->pri = overlay_effective_pri(sp->pri);
            sp->xml_order = overlay_seq++;
            sp->opacity = 1.0f;
            char opbuf[32] = {0};
            if (get_xml_attr_str(elem, "opacity", opbuf, sizeof(opbuf)) && opbuf[0]) {
                float opv = (float)atof(opbuf);
                if (opv >= 0.0f && opv <= 1.0f) sp->opacity = opv;
            }
            char bbuf[64] = {0};
            if (get_xml_attr_str(elem, "blend", bbuf, sizeof(bbuf))) {
                sp->blend_mode = parse_zuma_blend_mode(bbuf);
            }
            if (get_xml_attr_str(elem, "when", sp->when_expr, sizeof(sp->when_expr)) && sp->when_expr[0]) {
                zp_modal_register_variants_from_when(imported_variants, &imported_variant_count, sp->when_expr);
            }
            char simg[128] = {0};
            get_xml_attr_str(elem, "image", simg, sizeof(simg));
            snprintf(orig_sprite_images[sprite_count], sizeof(orig_sprite_images[sprite_count]), "%s", simg);
            sprite_count++;
        } else if (strncasecmp(elem, "<Cutout", 7) == 0 && cutout_count < MAX_CUTOUTS) {
            LevelCutout *co = &cutouts[cutout_count];
            memset(co, 0, sizeof(LevelCutout));
            get_xml_attr_int(elem, "x", &co->x);
            get_xml_attr_int(elem, "y", &co->y);
            co->pri = 0;
            get_xml_attr_int(elem, "pri", &co->pri);
            co->pri = overlay_effective_pri(co->pri);
            co->xml_order = overlay_seq++;
            if (get_xml_attr_str(elem, "when", co->when_expr, sizeof(co->when_expr)) && co->when_expr[0]) {
                zp_modal_register_variants_from_when(imported_variants, &imported_variant_count, co->when_expr);
            }
            char cimg[128] = {0};
            get_xml_attr_str(elem, "image", cimg, sizeof(cimg));
            snprintf(orig_cutout_images[cutout_count], sizeof(orig_cutout_images[cutout_count]), "%s", cimg);
            cutout_count++;
        } else if (strncasecmp(elem, "<TreasurePoint", 14) == 0 && coin_count < MAX_TREASURE_POINTS) {
            TreasurePoint *tp = &coins[coin_count];
            memset(tp, 0, sizeof(TreasurePoint));
            get_xml_attr_int(elem, "x", &tp->x);
            get_xml_attr_int(elem, "y", &tp->y);
            tp->dist1 = 35;
            if (!get_xml_attr_int(elem, "dist1", &tp->dist1)) {
                get_xml_attr_int(elem, "dist2", &tp->dist1);
            }
            if (tp->dist1 <= 0) tp->dist1 = 35;
            if (get_xml_attr_str(elem, "when", tp->when_expr, sizeof(tp->when_expr)) && tp->when_expr[0]) {
                zp_modal_register_variants_from_when(imported_variants, &imported_variant_count, tp->when_expr);
            }
            coin_count++;
        }

        scan = tag_e + 1;
    }
    free(buf);

    /* Pre-reserve bare local names and detect any external/custom paths to localize */
    ZpImportLocEntry mask_map[256];
    int mask_map_cnt = 0;
    ZpImportLocEntry img_map[256];
    int img_map_cnt = 0;

    for (int i = 0; i < cutout_count; ++i) {
        const char *orig = orig_cutout_images[i];
        char def_name[64];
        snprintf(def_name, sizeof(def_name), (cutout_count == 1) ? "tunnel" : "tunnel%d", i + 1);
        const char *src_ref = orig[0] ? orig : def_name;
        if (!zupather_is_custom_asset_path(src_ref)) {
            char tmp_stem[128];
            zp_import_localize_asset_name(src_ref, def_name, true, mask_map, &mask_map_cnt, 256, tmp_stem, sizeof(tmp_stem));
        }
    }
    for (int i = 0; i < bgalpha_count; ++i) {
        const char *orig = orig_bg_images[i];
        char def_name[64];
        snprintf(def_name, sizeof(def_name), (bgalpha_count == 1) ? "quake" : "quake%d", i + 1);
        const char *src_ref = orig[0] ? orig : def_name;
        if (!zupather_is_custom_asset_path(src_ref)) {
            char tmp_stem[128];
            zp_import_localize_asset_name(src_ref, def_name, true, mask_map, &mask_map_cnt, 256, tmp_stem, sizeof(tmp_stem));
        }
    }
    {
        int pre_sp_cnt = 0, pre_ov_cnt = 0;
        for (int i = 0; i < sprite_count; ++i) {
            if (overlay_effective_pri(sprites[i].pri) >= 10) pre_ov_cnt++;
            else pre_sp_cnt++;
        }
        int cur_ps = 0, cur_po = 0;
        for (int i = 0; i < sprite_count; ++i) {
            const char *orig = orig_sprite_images[i];
            char def_name[64];
            if (overlay_effective_pri(sprites[i].pri) >= 10) {
                cur_po++;
                if (pre_ov_cnt <= 1) snprintf(def_name, sizeof(def_name), "overlay");
                else snprintf(def_name, sizeof(def_name), "overlay%d", cur_po);
            } else {
                cur_ps++;
                if (pre_sp_cnt <= 1) snprintf(def_name, sizeof(def_name), "sprite");
                else snprintf(def_name, sizeof(def_name), "sprite%d", cur_ps);
            }
            const char *src_ref = orig[0] ? orig : def_name;
            if (!zupather_is_custom_asset_path(src_ref)) {
                char tmp_stem[128];
                zp_import_localize_asset_name(src_ref, def_name, true, img_map, &img_map_cnt, 256, tmp_stem, sizeof(tmp_stem));
            }
        }
    }
    for (int v = 0; v < imported_variant_count; ++v) {
        if (imported_variants[v].image[0] && !zupather_is_custom_asset_path(imported_variants[v].image)) {
            char tmp_stem[128];
            zp_import_localize_asset_name(imported_variants[v].image, "variant", false, img_map, &img_map_cnt, 256, tmp_stem, sizeof(tmp_stem));
        }
        if (imported_variants[v].thumbnail[0] && !zupather_is_custom_asset_path(imported_variants[v].thumbnail)) {
            char tmp_stem[128];
            zp_import_localize_asset_name(imported_variants[v].thumbnail, "thumb", false, img_map, &img_map_cnt, 256, tmp_stem, sizeof(tmp_stem));
        }
    }

    ZpImportLocEntry cust_list[64];
    int cust_cnt = 0;
    for (int i = 0; i < cutout_count; ++i) {
        const char *orig = orig_cutout_images[i];
        if (orig[0] && zupather_is_custom_asset_path(orig)) {
            char local_stem[128];
            zp_import_localize_asset_name(orig, "tunnel", true, mask_map, &mask_map_cnt, 256, local_stem, sizeof(local_stem));
            bool seen = false;
            for (int k = 0; k < cust_cnt; ++k) { if (_stricmp(cust_list[k].orig_ref, orig) == 0) { seen = true; break; } }
            if (!seen && cust_cnt < 64) {
                snprintf(cust_list[cust_cnt].orig_ref, sizeof(cust_list[cust_cnt].orig_ref), "%s", orig);
                snprintf(cust_list[cust_cnt].local_stem, sizeof(cust_list[cust_cnt].local_stem), "%s", local_stem);
                cust_cnt++;
            }
        }
    }
    for (int i = 0; i < bgalpha_count; ++i) {
        const char *orig = orig_bg_images[i];
        if (orig[0] && zupather_is_custom_asset_path(orig)) {
            char local_stem[128];
            zp_import_localize_asset_name(orig, "quake", true, mask_map, &mask_map_cnt, 256, local_stem, sizeof(local_stem));
            bool seen = false;
            for (int k = 0; k < cust_cnt; ++k) { if (_stricmp(cust_list[k].orig_ref, orig) == 0) { seen = true; break; } }
            if (!seen && cust_cnt < 64) {
                snprintf(cust_list[cust_cnt].orig_ref, sizeof(cust_list[cust_cnt].orig_ref), "%s", orig);
                snprintf(cust_list[cust_cnt].local_stem, sizeof(cust_list[cust_cnt].local_stem), "%s", local_stem);
                cust_cnt++;
            }
        }
    }
    for (int i = 0; i < sprite_count; ++i) {
        const char *orig = orig_sprite_images[i];
        if (orig[0] && zupather_is_custom_asset_path(orig)) {
            char local_stem[128];
            const char *fb = (overlay_effective_pri(sprites[i].pri) >= 10) ? "overlay" : "sprite";
            zp_import_localize_asset_name(orig, fb, true, img_map, &img_map_cnt, 256, local_stem, sizeof(local_stem));
            bool seen = false;
            for (int k = 0; k < cust_cnt; ++k) { if (_stricmp(cust_list[k].orig_ref, orig) == 0) { seen = true; break; } }
            if (!seen && cust_cnt < 64) {
                snprintf(cust_list[cust_cnt].orig_ref, sizeof(cust_list[cust_cnt].orig_ref), "%s", orig);
                snprintf(cust_list[cust_cnt].local_stem, sizeof(cust_list[cust_cnt].local_stem), "%s", local_stem);
                cust_cnt++;
            }
        }
    }
    for (int v = 0; v < imported_variant_count; ++v) {
        const char *vrefs[2] = { imported_variants[v].image, imported_variants[v].thumbnail };
        const char *vfbs[2]  = { "variant", "thumb" };
        for (int a = 0; a < 2; ++a) {
            const char *orig = vrefs[a];
            if (orig[0] && zupather_is_custom_asset_path(orig)) {
                char local_stem[128];
                zp_import_localize_asset_name(orig, vfbs[a], false, img_map, &img_map_cnt, 256, local_stem, sizeof(local_stem));
                bool seen = false;
                for (int k = 0; k < cust_cnt; ++k) { if (_stricmp(cust_list[k].orig_ref, orig) == 0) { seen = true; break; } }
                if (!seen && cust_cnt < 64) {
                    snprintf(cust_list[cust_cnt].orig_ref, sizeof(cust_list[cust_cnt].orig_ref), "%s", orig);
                    snprintf(cust_list[cust_cnt].local_stem, sizeof(cust_list[cust_cnt].local_stem), "%s", local_stem);
                    cust_cnt++;
                }
            }
        }
    }

    if (cust_cnt > 0 && hwnd_dlg != NULL) {
        char mapping_buf[768] = {0};
        int show_n = (cust_cnt > 8) ? 8 : cust_cnt;
        for (int k = 0; k < show_n; ++k) {
            snprintf(mapping_buf + strlen(mapping_buf), sizeof(mapping_buf) - strlen(mapping_buf),
                     "  - %s -> %s\n", cust_list[k].orig_ref, cust_list[k].local_stem);
        }
        if (cust_cnt > 8) {
            snprintf(mapping_buf + strlen(mapping_buf), sizeof(mapping_buf) - strlen(mapping_buf),
                     "  ... and %d more\n", cust_cnt - 8);
        }
        char warn_msg[1536];
        snprintf(warn_msg, sizeof(warn_msg),
            "Map '%s' references %d external asset path(s) outside its own folder:\n\n%s\n"
            "ZuPather will copy these assets into ./canvas/%s/ and convert them to local references so all files stay together in one folder.",
            level_id, cust_cnt, mapping_buf, level_id);
        int warn_choice = show_themed_choice_dialog_ex(
            hwnd_dlg,
            "External Custom Path Detected - ZuPather",
            "External Custom Path Detected",
            warn_msg,
            "Convert to Local",
            "Cancel",
            NULL,
            560,
            320
        );
        if (warn_choice != 1) {
            free(bgalphas); free(orig_bg_images); free(sprites); free(orig_sprite_images);
            free(cutouts); free(orig_cutout_images); free(coins); free(imported_variants);
            return false;
        }
    }

    /* Target directory: ./canvas/<level_id> */
    char base_dir[MAX_PATH];
    get_canvas_base_directory(base_dir, sizeof(base_dir));

    char target_canvas_dir[MAX_PATH];
    snprintf(target_canvas_dir, sizeof(target_canvas_dir), "%s\\%s", base_dir, level_id);

    if (GetFileAttributesA(target_canvas_dir) != INVALID_FILE_ATTRIBUTES) {
        char confirm_msg[512];
        snprintf(confirm_msg, sizeof(confirm_msg),
            "A canvas project named '%s' already exists in ./canvas/.\n\n"
            "Do you want to overwrite it with the imported level from Zuma Deluxe?",
            level_id);
        if (hwnd_dlg && !show_themed_confirm_dialog(hwnd_dlg, "Canvas Already Exists", "Canvas Conflict", confirm_msg, true)) {
            free(bgalphas); free(orig_bg_images); free(sprites); free(orig_sprite_images);
            free(cutouts); free(orig_cutout_images); free(coins); free(imported_variants);
            return false;
        }
    } else {
        CreateDirectoryA(target_canvas_dir, NULL);
    }

    char zuma_level_folder[MAX_PATH];
    snprintf(zuma_level_folder, sizeof(zuma_level_folder), "%s\\%s", g_zuma_levels_dir, level_id);

    const char *base_ctx = custom_dir[0] ? custom_dir : level_id;

    /* A. Copy Background Image */
    char bg_copied_filename[MAX_PATH] = "none";
    int bg_w = 640;
    int bg_h = 480;
    if (copy_zuma_background_image(g_zuma_levels_dir, level_id, base_ctx, image_attr, target_canvas_dir, bg_copied_filename, sizeof(bg_copied_filename))) {
        char full_bg_path[MAX_PATH];
        snprintf(full_bg_path, sizeof(full_bg_path), "%s\\%s", target_canvas_dir, bg_copied_filename);
        CanvasImage tmp_img;
        memset(&tmp_img, 0, sizeof(CanvasImage));
        if (image_load_from_file(full_bg_path, &tmp_img)) {
            if (tmp_img.width > 0) bg_w = tmp_img.width;
            if (tmp_img.height > 0) bg_h = tmp_img.height;
            image_free(&tmp_img);
        }
    }

    /* B. Copy Curves (.dat) and Generate Vector Sidecar (.zupath) */
    char curve_err[512] = {0};
    if (!copy_zuma_curves_and_generate_zupath(g_zuma_levels_dir, level_id, base_ctx, curve_names, curve_count, target_canvas_dir, curve_err, sizeof(curve_err))) {
        char err_msg[768];
        snprintf(err_msg, sizeof(err_msg),
            "Failed to import curve path(s) for map '%s':\n\n%s\n\n"
            "The canvas project directory was created, but curve paths could not be fully imported.",
            level_id, curve_err[0] ? curve_err : "Unknown error while reading curve .dat file.");
        show_themed_notice_dialog(
            hwnd_dlg,
            "Curve Import Notice - ZuPather",
            "Curve Import Incomplete",
            err_msg,
            560, 280
        );
    }

    /* C. Copy Cutouts into single canvas folder (localize external/custom paths too) */
    for (int i = 0; i < cutout_count; ++i) {
        const char *orig = orig_cutout_images[i];
        char def_name[64];
        snprintf(def_name, sizeof(def_name), (cutout_count == 1) ? "tunnel" : "tunnel%d", i + 1);
        const char *src_ref = orig[0] ? orig : def_name;
        bool is_cust = zupather_is_custom_asset_path(src_ref);
        char local_stem[128];
        zp_import_localize_asset_name(src_ref, def_name, true, mask_map, &mask_map_cnt, 256, local_stem, sizeof(local_stem));
        bool copied = copy_zuma_overlay_asset(base_ctx, src_ref, target_canvas_dir, "_", local_stem, true, NULL, 0);
        if (copied || !is_cust) {
            snprintf(cutouts[i].image_name, sizeof(cutouts[i].image_name), "%s", local_stem);
        } else {
            snprintf(cutouts[i].image_name, sizeof(cutouts[i].image_name), "%s", src_ref);
        }
    }

    /* D. Copy BackgroundAlphas into single canvas folder */
    for (int i = 0; i < bgalpha_count; ++i) {
        const char *orig = orig_bg_images[i];
        char def_name[64];
        snprintf(def_name, sizeof(def_name), (bgalpha_count == 1) ? "quake" : "quake%d", i + 1);
        const char *src_ref = orig[0] ? orig : def_name;
        bool is_cust = zupather_is_custom_asset_path(src_ref);
        char local_stem[128];
        zp_import_localize_asset_name(src_ref, def_name, true, mask_map, &mask_map_cnt, 256, local_stem, sizeof(local_stem));
        bool copied = copy_zuma_overlay_asset(base_ctx, src_ref, target_canvas_dir, "_", local_stem, true, NULL, 0);
        if (copied || !is_cust) {
            snprintf(bgalphas[i].image_name, sizeof(bgalphas[i].image_name), "%s", local_stem);
        } else {
            snprintf(bgalphas[i].image_name, sizeof(bgalphas[i].image_name), "%s", src_ref);
        }
    }

    /* E. Copy Sprites/Overlays into single canvas folder (localize custom paths like ../spiral/overlay1) */
    int imp_sp_cnt = 0, imp_ov_cnt = 0;
    for (int i = 0; i < sprite_count; ++i) {
        if (overlay_effective_pri(sprites[i].pri) >= 10) imp_ov_cnt++;
        else imp_sp_cnt++;
    }
    int cur_imp_sp = 0, cur_imp_ov = 0;
    for (int i = 0; i < sprite_count; ++i) {
        const char *orig = orig_sprite_images[i];
        char def_name[64];
        if (overlay_effective_pri(sprites[i].pri) >= 10) {
            cur_imp_ov++;
            if (imp_ov_cnt <= 1) snprintf(def_name, sizeof(def_name), "overlay");
            else snprintf(def_name, sizeof(def_name), "overlay%d", cur_imp_ov);
        } else {
            cur_imp_sp++;
            if (imp_sp_cnt <= 1) snprintf(def_name, sizeof(def_name), "sprite");
            else snprintf(def_name, sizeof(def_name), "sprite%d", cur_imp_sp);
        }
        const char *src_ref = orig[0] ? orig : def_name;
        bool is_cust = zupather_is_custom_asset_path(src_ref);
        char local_stem[128];
        zp_import_localize_asset_name(src_ref, def_name, true, img_map, &img_map_cnt, 256, local_stem, sizeof(local_stem));
        bool copied = copy_zuma_overlay_asset(base_ctx, src_ref, target_canvas_dir, "", local_stem, false, NULL, 0);
        if (copied || !is_cust) {
            snprintf(sprites[i].image_name, sizeof(sprites[i].image_name), "%s", local_stem);
        } else {
            snprintf(sprites[i].image_name, sizeof(sprites[i].image_name), "%s", src_ref);
        }
    }

    /* E2. Copy <Variant image/thumbnail> assets into single canvas folder (including custom paths) */
    for (int v = 0; v < imported_variant_count; ++v) {
        if (imported_variants[v].image[0]) {
            char orig_vimg[256];
            snprintf(orig_vimg, sizeof(orig_vimg), "%s", imported_variants[v].image);
            char local_stem[128];
            zp_import_localize_asset_name(orig_vimg, "variant", false, img_map, &img_map_cnt, 256, local_stem, sizeof(local_stem));
            if (copy_zuma_overlay_asset(base_ctx, orig_vimg, target_canvas_dir, "", local_stem, false, NULL, 0)) {
                snprintf(imported_variants[v].image, sizeof(imported_variants[v].image), "%s", local_stem);
            }
        }
        if (imported_variants[v].thumbnail[0]) {
            char orig_vth[256];
            snprintf(orig_vth, sizeof(orig_vth), "%s", imported_variants[v].thumbnail);
            char local_stem[128];
            zp_import_localize_asset_name(orig_vth, "thumb", false, img_map, &img_map_cnt, 256, local_stem, sizeof(local_stem));
            if (copy_zuma_overlay_asset(base_ctx, orig_vth, target_canvas_dir, "", local_stem, false, NULL, 0)) {
                snprintf(imported_variants[v].thumbnail, sizeof(imported_variants[v].thumbnail), "%s", local_stem);
            }
        }
    }

    /* E3. Copy variant .dat curves into target_canvas_dir */
    for (int v = 0; v < imported_variant_count; ++v) {
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            const char *cname = imported_variants[v].curves[c];
            if (!cname || !cname[0]) continue;
            char src_dat[MAX_PATH], dst_dat[MAX_PATH];
            snprintf(src_dat, sizeof(src_dat), "%s\\%s\\%s.dat", g_zuma_levels_dir, base_ctx, cname);
            snprintf(dst_dat, sizeof(dst_dat), "%s\\%s.dat", target_canvas_dir, cname);
            if (GetFileAttributesA(src_dat) != INVALID_FILE_ATTRIBUTES) CopyFileA(src_dat, dst_dat, FALSE);
        }
    }
    for (int r = 0; r < g_extravar_rule_count; ++r) {
        if (g_extravar_rules[r].kind == EVR_CURVE && g_extravar_rules[r].str_val[0]) {
            char src_dat[MAX_PATH], dst_dat[MAX_PATH];
            snprintf(src_dat, sizeof(src_dat), "%s\\%s\\%s.dat", g_zuma_levels_dir, base_ctx, g_extravar_rules[r].str_val);
            snprintf(dst_dat, sizeof(dst_dat), "%s\\%s.dat", target_canvas_dir, g_extravar_rules[r].str_val);
            if (GetFileAttributesA(src_dat) != INVALID_FILE_ATTRIBUTES) CopyFileA(src_dat, dst_dat, FALSE);
        }
    }

    /* F. Generate Structured settings.xml */
    generate_zuma_settings_xml(
        target_canvas_dir,
        level_id,
        dispname,
        custom_dir,
        frog_gx, frog_gy,
        bg_copied_filename,
        bg_w, bg_h,
        curve_count,
        cutouts, cutout_count,
        bgalphas, bgalpha_count,
        sprites, sprite_count,
        coins, coin_count,
        imported_variants, imported_variant_count,
        extra_gfx_attrs
    );

    /* Clean up any obsolete/stale files in target folder */
    prune_unregistered_canvas_files(target_canvas_dir, level_id);
    free(bgalphas); free(orig_bg_images); free(sprites); free(orig_sprite_images);
    free(cutouts); free(orig_cutout_images); free(coins); free(imported_variants);

    /* G. Refresh Canvas list and present completion */
    populate_manage_canvas_list(hwnd_dlg);

    /* Select the newly imported canvas in right listbox */
    for (int i = 0; i < g_manage_dlg_data->canvas_count; ++i) {
        if (_stricmp(g_manage_dlg_data->canvas_entries[i].name, level_id) == 0) {
            SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETCURSEL, i, 0);
            g_manage_dlg_data->selected_canvas_idx = i;
            break;
        }
    }

    char prompt[512];
    snprintf(prompt, sizeof(prompt),
        "Map '%s' (%s) was successfully imported to:\n%s\n\n"
        "All visual overlay assets (cutouts, background alpha layers) and curve paths have been converted into ZuPather standard format.\n\n"
        "Would you like to open and edit this map in ZuPather now, or stay in Map Manager?",
        level_id, dispname, target_canvas_dir);

    int choice = show_themed_choice_dialog_ex(
        hwnd_dlg,
        "Import Successful",
        "Map Imported Successfully",
        prompt,
        "Open Map",
        "Stay Here",
        NULL,
        560,
        280
    );

    if (choice == 1) {
        DestroyWindow(hwnd_dlg);
        execute_open_canvas_folder(g_hwnd_main, target_canvas_dir);
    } else {
        InvalidateRect(hwnd_dlg, NULL, TRUE);
    }

    return true;
}

static void show_zuma_level_attributes_dialog(HWND parent_hwnd, const char *level_id) {
    if (!parent_hwnd || !level_id || !level_id[0] || !g_has_zuma_dir || g_zuma_levels_dir[0] == '\0') {
        show_themed_notice_dialog(parent_hwnd, "Notice", "Zuma Folder Required", "Please configure the Zuma Deluxe folder first.", 460, 240);
        return;
    }

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    FILE *f = fopen(xml_path, "rb");
    if (!f) {
        show_themed_notice_dialog(parent_hwnd, "Notice", "Missing levels.xml", "Could not open levels.xml in the Zuma Deluxe directory.", 480, 240);
        return;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) {
        fclose(f);
        return;
    }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        fclose(f);
        return;
    }
    fread(buf, 1, sz, f);
    fclose(f);
    buf[sz] = '\0';

    char search_id[128];
    snprintf(search_id, sizeof(search_id), "id=\"%s\"", level_id);

    const char *p = buf;
    const char *found_gfx = NULL;
    while ((p = strstr(p, search_id)) != NULL) {
        const char *tag_start = p;
        while (tag_start > buf && *tag_start != '<' && *tag_start != '>') tag_start--;
        if (tag_start >= buf && *tag_start == '<' && strncasecmp(tag_start, "<Graphics", 9) == 0) {
            found_gfx = tag_start;
            break;
        }
        p += strlen(search_id);
    }

    if (!found_gfx) {
        free(buf);
        show_themed_notice_dialog(parent_hwnd, "Notice", "Level Not Found", "Could not locate graphics definition for this level in levels.xml.", 500, 240);
        return;
    }

    const char *gfx_end = strchr(found_gfx, '>');
    if (!gfx_end) {
        free(buf);
        return;
    }

    char gfx_tag[1024] = {0};
    size_t tag_len = (size_t)(gfx_end - found_gfx);
    if (tag_len >= sizeof(gfx_tag)) tag_len = sizeof(gfx_tag) - 1;
    strncpy(gfx_tag, found_gfx, tag_len);
    gfx_tag[tag_len] = '\0';

    char dispname[128] = {0};
    char image_attr[128] = {0};
    char curve_names[MAX_PATHS][128];
    memset(curve_names, 0, sizeof(curve_names));
    int curve_count = 0;
    int frog_gx = 320;
    int frog_gy = 240;

    get_xml_attr_str(gfx_tag, "dispname", dispname, sizeof(dispname));
    if (dispname[0] == '\0') strncpy(dispname, level_id, sizeof(dispname) - 1);

    get_xml_attr_str(gfx_tag, "image", image_attr, sizeof(image_attr));
    if (image_attr[0] == '\0') strncpy(image_attr, level_id, sizeof(image_attr) - 1);

    get_xml_attr_int(gfx_tag, "gx", &frog_gx);
    get_xml_attr_int(gfx_tag, "gy", &frog_gy);

    char c1[128] = {0};
    if (get_xml_attr_str(gfx_tag, "curve", c1, sizeof(c1)) && c1[0]) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", c1);
        curve_count = 1;
    } else if (get_xml_attr_str(gfx_tag, "curve1", c1, sizeof(c1)) && c1[0]) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", c1);
        curve_count = 1;
    }
    for (int k = 2; k <= MAX_PATHS; ++k) {
        char attr[16];
        snprintf(attr, sizeof(attr), "curve%d", k);
        char ck[128] = {0};
        if (get_xml_attr_str(gfx_tag, attr, ck, sizeof(ck)) && ck[0]) {
            snprintf(curve_names[curve_count], sizeof(curve_names[curve_count]), "%s", ck);
            curve_count++;
        }
    }
    if (curve_count == 0) {
        snprintf(curve_names[0], sizeof(curve_names[0]), "%s", level_id);
        curve_count = 1;
    }

    char skullrot[48] = "Tangential (Auto)";
    char extra_val[64] = {0};
    if (get_xml_attr_str(gfx_tag, "skullrot", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(skullrot, sizeof(skullrot), "%s deg", extra_val);
    }

    char space_val[48] = "Disabled (Standard Arena)";
    if (get_xml_attr_str(gfx_tag, "space", extra_val, sizeof(extra_val)) && extra_val[0]) {
        if (_stricmp(extra_val, "true") == 0) {
            strncpy(space_val, "Enabled (Cosmic Arena)", sizeof(space_val) - 1);
        } else {
            snprintf(space_val, sizeof(space_val), "%s", extra_val);
        }
    }

    char zuma_prog_id[64] = "standard";
    char search_lvl[128];
    snprintf(search_lvl, sizeof(search_lvl), "graphics=\"%s\"", level_id);
    const char *lvl_node = strstr(buf, search_lvl);
    if (lvl_node) {
        const char *t_start = lvl_node;
        while (t_start > buf && *t_start != '<') t_start--;
        if (t_start >= buf && strncasecmp(t_start, "<Level", 6) == 0) {
            get_xml_attr_str(t_start, "progression", zuma_prog_id, sizeof(zuma_prog_id));
        }
    }
    if (zuma_prog_id[0] == '\0') {
        strncpy(zuma_prog_id, (curve_count > 1) ? "dual" : "standard", sizeof(zuma_prog_id) - 1);
    }

    char drawcurve[32] = "Default (false)";
    if (get_xml_attr_str(gfx_tag, "drawcurve", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(drawcurve, extra_val, sizeof(drawcurve) - 1);
    }

    char drawtunnels[32] = "Default (false)";
    if (get_xml_attr_str(gfx_tag, "drawtunnels", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(drawtunnels, extra_val, sizeof(drawtunnels) - 1);
    }

    char curvecolor[32] = "Default (White)";
    if (get_xml_attr_str(gfx_tag, "curvecolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(curvecolor, extra_val, sizeof(curvecolor) - 1);
    }

    char bgcolor[32] = "Default (0x000000)";
    if (get_xml_attr_str(gfx_tag, "bgcolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(bgcolor, extra_val, sizeof(bgcolor) - 1);
    }

    char destroyall[32] = "Default (false)";
    if (get_xml_attr_str(gfx_tag, "destroyall", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(destroyall, extra_val, sizeof(destroyall) - 1);
    } else if (find_zuma_settings_value(buf, level_id, "destroyall", extra_val, sizeof(extra_val)) && extra_val[0]) {
        strncpy(destroyall, extra_val, sizeof(destroyall) - 1);
    }

    char huerot[32] = "Default (0.0 deg)";
    if (get_xml_attr_str(gfx_tag, "huerot", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(huerot, sizeof(huerot), "%s deg", extra_val);
    }

    char treasurefreq[32] = "Default (1000 frames)";
    if (find_zuma_settings_value(buf, level_id, "treasurefreq", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(treasurefreq, sizeof(treasurefreq), "%s frames", extra_val);
    }

    char partime[32] = "Default (None / Untimed)";
    if (find_zuma_settings_value(buf, level_id, "partime", extra_val, sizeof(extra_val)) && extra_val[0]) {
        snprintf(partime, sizeof(partime), "%s sec", extra_val);
    }

    /* Count child tags inside block */
    const char *block_end = strstr(gfx_end, "</Graphics>");
    if (!block_end) {
        block_end = strstr(gfx_end, "<Graphics");
        if (!block_end) block_end = strstr(gfx_end, "<Settings");
        if (!block_end) block_end = buf + sz;
    }

    int coins_cnt = 0;
    int cutouts_cnt = 0;
    int bgalphas_cnt = 0;
    int sprites_cnt = 0;

    const char *scan = gfx_end;
    while (scan < block_end) {
        const char *tag_s = strchr(scan, '<');
        if (!tag_s || tag_s >= block_end) break;
        const char *tag_e = strchr(tag_s, '>');
        if (!tag_e || tag_e > block_end) break;

        char elem[512] = {0};
        size_t elen = (size_t)(tag_e - tag_s + 1);
        if (elen >= sizeof(elem)) elen = sizeof(elem) - 1;
        strncpy(elem, tag_s, elen);
        elem[elen] = '\0';

        if (strncasecmp(elem, "<TreasurePoint", 14) == 0) coins_cnt++;
        else if (strncasecmp(elem, "<Cutout", 7) == 0) cutouts_cnt++;
        else if (strncasecmp(elem, "<BackgroundAlpha", 16) == 0) bgalphas_cnt++;
        else if (strncasecmp(elem, "<Sprite", 7) == 0) sprites_cnt++;

        scan = tag_e + 1;
    }
    free(buf);

    char curves_str[256] = {0};
    for (int i = 0; i < curve_count; ++i) {
        if (i > 0) strncat(curves_str, ", ", sizeof(curves_str) - strlen(curves_str) - 1);
        strncat(curves_str, curve_names[i], sizeof(curves_str) - strlen(curves_str) - 1);
        strncat(curves_str, ".dat", sizeof(curves_str) - strlen(curves_str) - 1);
    }

    /* Check disk assets in Zuma folder */
    char zuma_folder[MAX_PATH];
    snprintf(zuma_folder, sizeof(zuma_folder), "%s\\%s", g_zuma_levels_dir, level_id);

    char bg_disk_test[MAX_PATH];
    snprintf(bg_disk_test, sizeof(bg_disk_test), "%s\\%s.jpg", zuma_folder, image_attr);
    bool bg_found = (GetFileAttributesA(bg_disk_test) != INVALID_FILE_ATTRIBUTES);
    if (!bg_found) {
        snprintf(bg_disk_test, sizeof(bg_disk_test), "%s\\%s.png", zuma_folder, image_attr);
        bg_found = (GetFileAttributesA(bg_disk_test) != INVALID_FILE_ATTRIBUTES);
    }

    int curves_found_cnt = 0;
    for (int i = 0; i < curve_count; ++i) {
        char dat_test[MAX_PATH];
        snprintf(dat_test, sizeof(dat_test), "%s\\%s.dat", zuma_folder, curve_names[i]);
        if (GetFileAttributesA(dat_test) != INVALID_FILE_ATTRIBUTES) curves_found_cnt++;
    }

    char frog_str[64];
    if (frog_gx >= 0 && frog_gy >= 0) {
        snprintf(frog_str, sizeof(frog_str), "X: %d, Y: %d", frog_gx, frog_gy);
    } else {
        snprintf(frog_str, sizeof(frog_str), "Not Placed");
    }

    char header[256];
    snprintf(header, sizeof(header), "Zuma Deluxe Map: %s (%s)", dispname, level_id);

    char body[1536];
    snprintf(body, sizeof(body),
        "General Properties:\n"
        "  - Map ID: %s\n"
        "  - Location Path: levels/%s/\n"
        "  - Display Title: %s\n"
        "  - Level Progression: %s\n"
        "  - Skull Rotation: %s\n"
        "  - Space Level: %s\n\n"
        "Level Objects & Elements:\n"
        "  - Frog Shooter Center: %s\n"
        "  - Treasure Coins: %d spawn point(s)\n"
        "  - Curve Tracks: %d track(s) / max 10 [%s]\n"
        "  - Bridge / Cutout Masks: %d tunnel(s)\n"
        "  - Decorative Sprites: %d sprite(s)\n"
        "  - Ambient BG Alphas: %d layer(s)\n"
        "  - Canvas Dimensions: 640 x 480 px (Standard)\n"
        "  - Background Graphic: %s\n\n"
        "Developer Attributes (Testing Kit):\n"
        "  - drawcurve: %s  |  drawtunnels: %s\n"
        "  - curvecolor: %s  |  bgcolor: %s\n"
        "  - destroyall: %s  |  huerot: %s\n"
        "  - treasurefreq: %s  |  partime: %s\n\n"
        "Additional Information:\n"
        "  - Data Source: levels/levels.xml (Zuma Deluxe Directory)\n"
        "  - Asset Status: Backdrop: %s | Rails: %d/%d Verified",
        level_id,
        level_id,
        dispname,
        zuma_prog_id,
        skullrot,
        space_val,
        frog_str,
        coins_cnt,
        curve_count, curves_str,
        cutouts_cnt,
        sprites_cnt,
        bgalphas_cnt,
        image_attr,
        drawcurve, drawtunnels,
        curvecolor, bgcolor,
        destroyall, huerot,
        treasurefreq, partime,
        bg_found ? "Verified" : "Missing / Non-standard",
        curves_found_cnt, curve_count
    );

    show_themed_notice_dialog(parent_hwnd, "Zuma Deluxe Map Attributes", header, body, 600, 560);
}

static void show_canvas_project_attributes_dialog(HWND parent_hwnd, const char *canvas_name) {
    if (!parent_hwnd || !canvas_name || !canvas_name[0]) return;

    char base_dir[MAX_PATH];
    get_canvas_base_directory(base_dir, sizeof(base_dir));

    char folder_path[MAX_PATH];
    snprintf(folder_path, sizeof(folder_path), "%s\\%s", base_dir, canvas_name);

    char cv_name[128] = {0};
    char cv_title[128] = {0};
    int cv_w = DEFAULT_CANVAS_WIDTH;
    int cv_h = DEFAULT_CANVAS_HEIGHT;
    char cv_img[MAX_PATH] = {0};
    int frog_x = 320, frog_y = 240;
    int coins_cnt = 0;
    int cutouts_cnt = 0;
    int sprites_cnt = 0;
    int bgalphas_cnt = 0;

    char skullrot[48] = "Tangential (Auto)";
    char space_val[48] = "Disabled (Standard Arena)";
    char drawcurve[32] = "Default (false)";
    char drawtunnels[32] = "Default (false)";
    char curvecolor[32] = "Default (White)";
    char bgcolor[32] = "Default (0x000000)";
    char destroyall[32] = "Default (false)";
    char huerot[32] = "Default (0.0 deg)";
    char treasurefreq[32] = "Default (1000 frames)";
    char partime[32] = "Default (None / Untimed)";
    char cv_prog_id[64] = {0};
    bool has_xml = false;

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\settings.xml", folder_path);

    FILE *f = fopen(xml_path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > 0 && sz <= 16 * 1024 * 1024) {
            char *buf = (char *)malloc(sz + 1);
            if (buf) {
                fread(buf, 1, sz, f);
                buf[sz] = '\0';
                has_xml = true;

                /* Parse Graphics tag */
                const char *gfx = strstr(buf, "<Graphics");
                if (gfx) {
                    const char *gfx_end = strchr(gfx, '>');
                    if (gfx_end) {
                        char gfx_tag[1024] = {0};
                        size_t tlen = (size_t)(gfx_end - gfx);
                        if (tlen >= sizeof(gfx_tag)) tlen = sizeof(gfx_tag) - 1;
                        strncpy(gfx_tag, gfx, tlen);
                        gfx_tag[tlen] = '\0';

                        get_xml_attr_str(gfx_tag, "id", cv_name, sizeof(cv_name));
                        get_xml_attr_str(gfx_tag, "dispname", cv_title, sizeof(cv_title));
                        get_xml_attr_str(gfx_tag, "image", cv_img, sizeof(cv_img));
                        get_xml_attr_int(gfx_tag, "gx", &frog_x);
                        get_xml_attr_int(gfx_tag, "gy", &frog_y);

                        char extra_val[64] = {0};
                        if (get_xml_attr_str(gfx_tag, "skullrot", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            snprintf(skullrot, sizeof(skullrot), "%s deg", extra_val);
                        }
                        if (get_xml_attr_str(gfx_tag, "space", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            if (_stricmp(extra_val, "true") == 0) {
                                strncpy(space_val, "Enabled (Cosmic Arena)", sizeof(space_val) - 1);
                            } else {
                                snprintf(space_val, sizeof(space_val), "%s", extra_val);
                            }
                        }
                        if (get_xml_attr_str(gfx_tag, "drawcurve", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            strncpy(drawcurve, extra_val, sizeof(drawcurve) - 1);
                        }
                        if (get_xml_attr_str(gfx_tag, "drawtunnels", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            strncpy(drawtunnels, extra_val, sizeof(drawtunnels) - 1);
                        }
                        if (get_xml_attr_str(gfx_tag, "curvecolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            strncpy(curvecolor, extra_val, sizeof(curvecolor) - 1);
                        }
                        if (get_xml_attr_str(gfx_tag, "bgcolor", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            strncpy(bgcolor, extra_val, sizeof(bgcolor) - 1);
                        }
                        if (get_xml_attr_str(gfx_tag, "destroyall", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            strncpy(destroyall, extra_val, sizeof(destroyall) - 1);
                        }
                        if (get_xml_attr_str(gfx_tag, "huerot", extra_val, sizeof(extra_val)) && extra_val[0]) {
                            snprintf(huerot, sizeof(huerot), "%s deg", extra_val);
                        }
                    }

                    /* Check Settings tag and comments for partime, treasurefreq, destroyall */
                    char *pt_c = strstr(buf, "ParTime:");
                    if (pt_c) {
                        snprintf(partime, sizeof(partime), "%d sec", atoi(pt_c + 8));
                    }
                    char *tf_c = strstr(buf, "TreasureFreq:");
                    if (tf_c) {
                        snprintf(treasurefreq, sizeof(treasurefreq), "%d frames", atoi(tf_c + 13));
                    }
                    char *da_c = strstr(buf, "DestroyAll:");
                    if (da_c) {
                        char *q = da_c + 11;
                        while (*q == ' ' || *q == '\t') q++;
                        if (strncmp(q, "true", 4) == 0) strncpy(destroyall, "true", sizeof(destroyall) - 1);
                    }
                    const char *st_tag = strstr(buf, "<Settings");
                    if (st_tag) {
                        char extra_s[64] = {0};
                        if (get_xml_attr_str(st_tag, "partime", extra_s, sizeof(extra_s)) && extra_s[0]) {
                            snprintf(partime, sizeof(partime), "%s sec", extra_s);
                        }
                        if (get_xml_attr_str(st_tag, "treasurefreq", extra_s, sizeof(extra_s)) && extra_s[0]) {
                            snprintf(treasurefreq, sizeof(treasurefreq), "%s frames", extra_s);
                        }
                        if (get_xml_attr_str(st_tag, "destroyall", extra_s, sizeof(extra_s)) && extra_s[0]) {
                            strncpy(destroyall, extra_s, sizeof(destroyall) - 1);
                        }
                    }

                    /* Extract Progression */
                    char *prog_c = strstr(buf, "Progression:");
                    if (prog_c) {
                        char *q = prog_c + 12;
                        while (*q == ' ' || *q == '\t') q++;
                        char *endl = strpbrk(q, "\r\n");
                        size_t pl = endl ? (size_t)(endl - q) : strlen(q);
                        if (pl >= sizeof(cv_prog_id)) pl = sizeof(cv_prog_id) - 1;
                        strncpy(cv_prog_id, q, pl);
                        cv_prog_id[pl] = '\0';
                    }
                    if (cv_prog_id[0] == '\0') {
                        const char *lvl_p = strstr(buf, "<Level");
                        if (lvl_p) {
                            get_xml_attr_str(lvl_p, "progression", cv_prog_id, sizeof(cv_prog_id));
                        }
                    }

                    /* Count child elements */
                    const char *scan = gfx;
                    const char *block_end = strstr(gfx, "</Graphics>");
                    if (!block_end) block_end = buf + sz;

                    while (scan < block_end) {
                        const char *tag_s = strchr(scan, '<');
                        if (!tag_s || tag_s >= block_end) break;
                        const char *tag_e = strchr(tag_s, '>');
                        if (!tag_e || tag_e > block_end) break;

                        char elem[512] = {0};
                        size_t elen = (size_t)(tag_e - tag_s + 1);
                        if (elen >= sizeof(elem)) elen = sizeof(elem) - 1;
                        strncpy(elem, tag_s, elen);
                        elem[elen] = '\0';

                        if (strncasecmp(elem, "<TreasurePoint", 14) == 0) coins_cnt++;
                        else if (strncasecmp(elem, "<Cutout", 7) == 0) cutouts_cnt++;
                        else if (strncasecmp(elem, "<BackgroundAlpha", 16) == 0) bgalphas_cnt++;
                        else if (strncasecmp(elem, "<Sprite", 7) == 0) sprites_cnt++;

                        scan = tag_e + 1;
                    }
                }

                /* Also check comments for CanvasWidth / CanvasHeight */
                char *cw = strstr(buf, "CanvasWidth:");
                if (cw) cv_w = atoi(cw + 12);
                char *ch = strstr(buf, "CanvasHeight:");
                if (ch) cv_h = atoi(ch + 13);
                char *bg = strstr(buf, "BackgroundImage:");
                if (bg && cv_img[0] == '\0') {
                    char *q = bg + 16;
                    while (*q == ' ' || *q == '\t') q++;
                    char *endl = strpbrk(q, "\r\n");
                    if (endl) {
                        size_t len = (size_t)(endl - q);
                        if (len >= sizeof(cv_img)) len = sizeof(cv_img) - 1;
                        strncpy(cv_img, q, len);
                        cv_img[len] = '\0';
                    }
                }

                free(buf);
            }
        }
        fclose(f);
    }

    if (cv_name[0] == '\0') strncpy(cv_name, canvas_name, sizeof(cv_name) - 1);
    if (cv_title[0] == '\0') strncpy(cv_title, cv_name, sizeof(cv_title) - 1);
    if (cv_w <= 0) cv_w = DEFAULT_CANVAS_WIDTH;
    if (cv_h <= 0) cv_h = DEFAULT_CANVAS_HEIGHT;

    int path_cnt = 0;
    char path_files[256] = {0};
    for (int p = 0; p < MAX_PATHS; ++p) {
        char test_file[MAX_PATH];
        if (p == 0) {
            snprintf(test_file, sizeof(test_file), "%s\\%s.zupath", folder_path, cv_name);
        } else {
            snprintf(test_file, sizeof(test_file), "%s\\%s_%d.zupath", folder_path, cv_name, p + 1);
        }
        if (GetFileAttributesA(test_file) != INVALID_FILE_ATTRIBUTES) {
            if (path_cnt > 0) strncat(path_files, ", ", sizeof(path_files) - strlen(path_files) - 1);
            char fname[64];
            snprintf(fname, sizeof(fname), (p == 0) ? "%s.zupath" : "%s_%d.zupath", cv_name, p + 1);
            strncat(path_files, fname, sizeof(path_files) - strlen(path_files) - 1);
            path_cnt++;
        }
    }
    if (path_cnt == 0) {
        char test_dat[MAX_PATH];
        snprintf(test_dat, sizeof(test_dat), "%s\\%s.dat", folder_path, cv_name);
        if (GetFileAttributesA(test_dat) != INVALID_FILE_ATTRIBUTES) {
            path_cnt = 1;
            snprintf(path_files, sizeof(path_files), "%s.dat", cv_name);
        }
    }

    char frog_str[64];
    if (frog_x >= 0 && frog_y >= 0) {
        snprintf(frog_str, sizeof(frog_str), "X: %d, Y: %d", frog_x, frog_y);
    } else {
        snprintf(frog_str, sizeof(frog_str), "Not Placed");
    }

    char header[256];
    snprintf(header, sizeof(header), "Canvas Project: %s (%s)", cv_title, cv_name);

    if (cv_prog_id[0] == '\0') {
        snprintf(cv_prog_id, sizeof(cv_prog_id), "zupath%d-medium", path_cnt > 0 ? path_cnt : 1);
    }

    char body[1536];
    snprintf(body, sizeof(body),
        "General Properties:\n"
        "  - Map ID: %s\n"
        "  - Location Path: ./canvas/%s/\n"
        "  - Display Title: %s\n"
        "  - Level Progression: %s\n"
        "  - Skull Rotation: %s\n"
        "  - Space Level: %s\n\n"
        "Level Objects & Elements:\n"
        "  - Frog Shooter Center: %s\n"
        "  - Treasure Coins: %d spawn point(s)\n"
        "  - Curve Tracks: %d track(s) / max 10 [%s]\n"
        "  - Bridge / Cutout Masks: %d tunnel(s)\n"
        "  - Decorative Sprites: %d sprite(s)\n"
        "  - Ambient BG Alphas: %d layer(s)\n"
        "  - Canvas Dimensions: %d x %d px\n"
        "  - Background Graphic: %s\n\n"
        "Developer Attributes (Testing Kit):\n"
        "  - drawcurve: %s  |  drawtunnels: %s\n"
        "  - curvecolor: %s  |  bgcolor: %s\n"
        "  - destroyall: %s  |  huerot: %s\n"
        "  - treasurefreq: %s  |  partime: %s\n\n"
        "Additional Information:\n"
        "  - Data Source: ./canvas/%s/settings.xml (ZuPather Canvas Project)\n"
        "  - Asset Status: Configuration: %s | Vector Tracks: %s",
        cv_name,
        cv_name,
        cv_title,
        cv_prog_id,
        skullrot,
        space_val,
        frog_str,
        coins_cnt,
        path_cnt,
        path_cnt > 0 ? path_files : "No paths drawn yet",
        cutouts_cnt,
        sprites_cnt,
        bgalphas_cnt,
        cv_w, cv_h,
        cv_img[0] ? cv_img : "None (Blank Canvas)",
        drawcurve, drawtunnels,
        curvecolor, bgcolor,
        destroyall, huerot,
        treasurefreq, partime,
        cv_name,
        has_xml ? "settings.xml OK" : "Auto-detected from directory",
        path_cnt > 0 ? "Sidecar OK" : "None"
    );

    show_themed_notice_dialog(parent_hwnd, "Canvas Project Attributes", header, body, 600, 560);
}

/* ========================================================================= */
/* DynBuffer: Lightweight Dynamic String Buffer for Safe XML Operations      */
/* ========================================================================= */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} DynBuffer;

static void dyn_init(DynBuffer *b, size_t initial_cap) {
    if (initial_cap < 512) initial_cap = 512;
    b->data = (char *)malloc(initial_cap);
    b->len = 0;
    b->cap = initial_cap;
    if (b->data) b->data[0] = '\0';
}

static void dyn_free(DynBuffer *b) {
    if (b->data) {
        free(b->data);
        b->data = NULL;
    }
    b->len = 0;
    b->cap = 0;
}

static bool dyn_ensure(DynBuffer *b, size_t add_len) {
    if (b->len + add_len + 1 > b->cap) {
        size_t new_cap = (b->cap * 3) / 2 + add_len + 2048;
        char *p = (char *)realloc(b->data, new_cap);
        if (!p) return false;
        b->data = p;
        b->cap = new_cap;
    }
    return true;
}

static bool dyn_append_str(DynBuffer *b, const char *str) {
    if (!str) return true;
    size_t slen = strlen(str);
    if (!dyn_ensure(b, slen)) return false;
    memcpy(b->data + b->len, str, slen);
    b->len += slen;
    b->data[b->len] = '\0';
    return true;
}

static bool dyn_insert_str(DynBuffer *b, size_t pos, const char *str) {
    if (!str) return true;
    if (pos > b->len) pos = b->len;
    size_t slen = strlen(str);
    if (!dyn_ensure(b, slen)) return false;
    memmove(b->data + pos + slen, b->data + pos, b->len - pos + 1);
    memcpy(b->data + pos, str, slen);
    b->len += slen;
    return true;
}

static bool dyn_replace_range(DynBuffer *b, size_t start_pos, size_t end_pos, const char *replacement) {
    if (start_pos > b->len) start_pos = b->len;
    if (end_pos > b->len) end_pos = b->len;
    if (end_pos < start_pos) end_pos = start_pos;
    size_t old_len = end_pos - start_pos;
    size_t rep_len = replacement ? strlen(replacement) : 0;

    if (rep_len > old_len) {
        if (!dyn_ensure(b, rep_len - old_len)) return false;
    }
    memmove(b->data + start_pos + rep_len, b->data + end_pos, b->len - end_pos + 1);
    if (rep_len > 0) {
        memcpy(b->data + start_pos, replacement, rep_len);
    }
    b->len = b->len - old_len + rep_len;
    b->data[b->len] = '\0';
    return true;
}

static void format_progression_settings_string(const ZumaLevelProgressionDef *prog, DynBuffer *out_buf) {
    if (!prog || !out_buf) return;
    char line[512];
    for (int i = 0; i < prog->step_count; ++i) {
        const ZumaProgressionSetting *s = &prog->steps[i];
        char spd_buf[32], sf_buf[32];
        format_xml_float(spd_buf, sizeof(spd_buf), (double)s->speed);
        snprintf(line, sizeof(line), "<Settings id=\"%s\" speed=\"%s\" start=\"%d\" score=\"%d\"",
                 s->id, spd_buf, s->start, s->score);
        dyn_append_str(out_buf, line);

        if (prog->difficulty == LEVEL_DIFF_DEV_TEST && s->repeat > 0) {
            snprintf(line, sizeof(line), " repeat=\"%d\"", s->repeat);
            dyn_append_str(out_buf, line);
        }
        if (s->slowfactor > 0.0001f) {
            format_xml_float(sf_buf, sizeof(sf_buf), (double)s->slowfactor);
            snprintf(line, sizeof(line), " slowfactor=\"%s\"", sf_buf);
            dyn_append_str(out_buf, line);
        }
        if (s->powerfreq > 0) {
            snprintf(line, sizeof(line), " powerfreq=\"%d\"", s->powerfreq);
            dyn_append_str(out_buf, line);
        }
        if (s->destroyall) {
            dyn_append_str(out_buf, " destroyall=\"true\"");
        }
        if (s->firespeed != 6 && s->firespeed > 0) {
            snprintf(line, sizeof(line), " firespeed=\"%d\"", s->firespeed);
            dyn_append_str(out_buf, line);
        }
        if (s->partime > 0) {
            snprintf(line, sizeof(line), " partime=\"%d\"", s->partime);
            dyn_append_str(out_buf, line);
        }

        dyn_append_str(out_buf, " />\r\n");
    }
}

static void format_progression_def_string(const ZumaLevelProgressionDef *prog, DynBuffer *out_buf) {
    if (!prog || !out_buf) return;
    char line[1024];
    snprintf(line, sizeof(line), "<LevelProgression\r\n\tid=\"%s\"\r\n\tsettings=\"", prog->id);
    dyn_append_str(out_buf, line);

    for (int i = 0; i < prog->step_count; ++i) {
        snprintf(line, sizeof(line), "%s%s", prog->steps[i].id, (i + 1 < prog->step_count) ? "," : "");
        dyn_append_str(out_buf, line);
    }
    dyn_append_str(out_buf, "\"\r\n\tdifficulty=\"");

    for (int i = 0; i < prog->step_count; ++i) {
        snprintf(line, sizeof(line), "%d%s", i + 1, (i + 1 < prog->step_count) ? "," : "");
        dyn_append_str(out_buf, line);
    }
    dyn_append_str(out_buf, "\"\r\n\t/>\r\n");
}

static bool extract_cleaned_graphics_block(const char *cv_xml, const char *canvas_name, DynBuffer *out_gfx) {
    if (!cv_xml || !canvas_name || !out_gfx) return false;
    const char *gfx_start = strstr(cv_xml, "<Graphics");
    if (!gfx_start) return false;
    const char *gfx_end = strstr(gfx_start, "</Graphics>");
    if (!gfx_end) return false;
    gfx_end += strlen("</Graphics>");

    /* Extract lines, filtering out placeholder template comments */
    const char *line_p = gfx_start;
    while (line_p < gfx_end) {
        const char *next_line = strchr(line_p, '\n');
        if (!next_line || next_line > gfx_end) next_line = gfx_end;
        else next_line++;

        size_t line_len = (size_t)(next_line - line_p);
        char line_buf[1024];
        if (line_len >= sizeof(line_buf)) line_len = sizeof(line_buf) - 1;
        strncpy(line_buf, line_p, line_len);
        line_buf[line_len] = '\0';

        if (!strstr(line_buf, "<!-- <") && !strstr(line_buf, "<!-- Zuma Deluxe Visual Elements")) {
            dyn_append_str(out_gfx, line_buf);
        }

        line_p = next_line;
    }

    if (out_gfx->len > 0 && out_gfx->data[out_gfx->len - 1] != '\n') {
        dyn_append_str(out_gfx, "\r\n");
    }

    return (out_gfx->len > 0);
}

static void delete_dir_level_thumbs(const char *subdir, const char *level_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !subdir || !level_id || !level_id[0]) return;
    static const char *exts[] = { "jpg", "jpeg", "png", "bmp", "gif" };
    char path[MAX_PATH];
    for (int i = 0; i < 5; ++i) {
        snprintf(path, sizeof(path), "%s\\%s\\%s.%s", g_zuma_levels_dir, subdir, level_id, exts[i]);
        DeleteFileA(path);
    }
}

static void rename_dir_level_thumbs(const char *subdir, const char *old_id, const char *new_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !subdir || !old_id || !new_id) return;
    static const char *exts[] = { "jpg", "jpeg", "png", "bmp", "gif" };
    char old_path[MAX_PATH], new_path[MAX_PATH];
    for (int i = 0; i < 5; ++i) {
        snprintf(old_path, sizeof(old_path), "%s\\%s\\%s.%s", g_zuma_levels_dir, subdir, old_id, exts[i]);
        if (GetFileAttributesA(old_path) != INVALID_FILE_ATTRIBUTES) {
            snprintf(new_path, sizeof(new_path), "%s\\%s\\%s.%s", g_zuma_levels_dir, subdir, new_id, exts[i]);
            DeleteFileA(new_path);
            MoveFileA(old_path, new_path);
        }
    }
}

typedef struct {
    bool has_canvas;
    int canvas_w, canvas_h;
    CanvasFitMode fit_mode;
    CanvasAlignment alignment;
    bool has_bg_image;
    CanvasImage canvas_img;
    int path_count;
    BezierPath paths[MAX_PATHS];
    int sprite_count;
    LevelSprite sprites[MAX_SPRITES];
    int cutout_count;
    LevelCutout cutouts[MAX_CUTOUTS];
    LevelVariantDef level_variants[MAX_LEVEL_VARIANTS];
    int level_variant_count;
    char map_custom_dir[128];
    LevelDifficulty level_difficulty;
    bool map_has_skullrot;
    float map_skullrot;
    bool map_is_space;
    bool dev_has_drawcurve, dev_drawcurve;
    bool dev_has_drawtunnels, dev_drawtunnels;
    bool dev_has_curvecolor;
    char dev_curvecolor[32];
    bool dev_has_bgcolor;
    char dev_bgcolor[32];
    bool dev_has_destroyall, dev_destroyall;
    bool dev_has_huerot;
    float dev_huerot;
    bool dev_has_treasurefreq;
    int dev_treasurefreq;
    bool dev_has_partime;
    int dev_partime;
} ThumbCanvasSnapshot;

static bool render_variant_thumb_with_bg_override(
    const char *src_canvas_dir,
    const LevelVariantDef *var_def,
    const char *dest_jpg_path
) {
    const char *vid = (var_def && var_def->id[0]) ? var_def->id : "";
    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(vid, &rv);
    CanvasImage orig_img = g_canvas_img;
    bool orig_has = g_has_bg_image;
    bool orig_space = g_map_is_space;
    int orig_gx = g_frog_gx, orig_gy = g_frog_gy;
    BezierPath orig_p0 = g_paths[0];
    bool swapped_curve = false;
    if ((rv.flags & EVF_SPACE)) g_map_is_space = (rv.space != 0);
    if ((rv.flags & EVF_X)) g_frog_gx = rv.gx;
    if ((rv.flags & EVF_Y)) g_frog_gy = rv.gy;
    if ((rv.flags & EVF_IMAGE) && rv.image[0]) {
        static const char *const kBgExts[] = {"jpg", "png", "jpeg", "gif", "webp", "bmp"};
        char bg_path[MAX_PATH] = {0};
        if (!zupather_is_custom_asset_path(rv.image)) {
            for (int e = 0; e < 6; ++e) {
                snprintf(bg_path, sizeof(bg_path), "%s\\%s.%s", src_canvas_dir, rv.image, kBgExts[e]);
                if (GetFileAttributesA(bg_path) != INVALID_FILE_ATTRIBUTES) break;
                bg_path[0] = '\0';
            }
        }
        if (!bg_path[0] && g_has_zuma_dir && g_zuma_levels_dir[0]) {
            const char *base_ctx = (rv.flags & EVF_DIR) && rv.dir[0] ? rv.dir : (g_map_custom_dir[0] ? g_map_custom_dir : g_canvas_name);
            zupather_resolve_zuma_custom_path(g_zuma_levels_dir, base_ctx, rv.image, false, kBgExts, 6, bg_path, sizeof(bg_path));
        }
        if (bg_path[0]) {
            CanvasImage ov_img; memset(&ov_img, 0, sizeof(ov_img));
            if (image_load_from_file(bg_path, &ov_img)) {
                g_canvas_img = ov_img;
                g_has_bg_image = true;
            }
        }
    }
    if (rv.curves[0][0] && g_path_count > 0) {
        char cpath[MAX_PATH];
        snprintf(cpath, sizeof(cpath), "%s\\%s.dat", src_canvas_dir, rv.curves[0]);
        if (GetFileAttributesA(cpath) != INVALID_FILE_ATTRIBUTES) {
            BezierPath tmp; memset(&tmp, 0, sizeof(tmp));
            bezier_path_init(&tmp, rv.curves[0]);
            if (bezier_path_import_dat(&tmp, cpath, 0.0f)) {
                g_paths[0] = tmp;
                swapped_curve = true;
            } else {
                bezier_path_free(&tmp);
            }
        }
    }
    bool ok = render_zupather_level_thumbnail_for_variant(dest_jpg_path, vid);
    if (swapped_curve) {
        bezier_path_free(&g_paths[0]);
        g_paths[0] = orig_p0;
    }
    if (g_has_bg_image && g_canvas_img.hbm != orig_img.hbm) {
        image_free(&g_canvas_img);
    }
    g_canvas_img = orig_img;
    g_has_bg_image = orig_has;
    g_map_is_space = orig_space;
    g_frog_gx = orig_gx;
    g_frog_gy = orig_gy;
    return ok;
}

static bool render_all_variant_thumbnails_for_active_canvas(
    const char *canvas_name,
    const char *src_canvas_dir,
    const char *thumb_jpg_path
) {
    bool ok = render_variant_thumb_with_bg_override(
        src_canvas_dir,
        (g_level_variant_count > 0) ? &g_level_variants[0] : NULL,
        thumb_jpg_path
    );
    for (int v = 1; v < g_level_variant_count; ++v) {
        if (!g_level_variants[v].id[0]) continue;
        char stem[160];
        if (g_level_variants[v].thumbnail[0] && !zupather_is_custom_asset_path(g_level_variants[v].thumbnail)) {
            snprintf(stem, sizeof(stem), "%s", g_level_variants[v].thumbnail);
            char *dot = strrchr(stem, '.');
            if (dot) *dot = '\0';
        } else {
            snprintf(stem, sizeof(stem), "%s_%s", canvas_name, g_level_variants[v].id);
        }
        delete_dir_level_thumbs("zupather_thumbnails", stem);
        delete_dir_level_thumbs("cached_thumbnails", stem);
        if (g_zuma_levels_dir[0]) {
            char v_jpg[MAX_PATH];
            snprintf(v_jpg, sizeof(v_jpg), "%s\\zupather_thumbnails\\%s.jpg", g_zuma_levels_dir, stem);
            render_variant_thumb_with_bg_override(src_canvas_dir, &g_level_variants[v], v_jpg);
        }
    }
    return ok;
}

static bool render_exported_map_zupather_thumbnail(
    const char *canvas_name,
    const char *src_canvas_dir,
    const char (*curve_names)[64],
    int curve_count,
    const char *thumb_jpg_path
) {
    if (!canvas_name || !src_canvas_dir || !thumb_jpg_path) return false;

    /* Fast path if this exact canvas is currently open in the editor */
    if (g_has_canvas && _stricmp(g_canvas_name, canvas_name) == 0) {
        return render_all_variant_thumbnails_for_active_canvas(canvas_name, src_canvas_dir, thumb_jpg_path);
    }

    ThumbCanvasSnapshot *bak = (ThumbCanvasSnapshot*)calloc(1, sizeof(ThumbCanvasSnapshot));
    if (!bak) return false;

    InterlockedIncrement(&g_bg_canvas_io_busy);

    bak->has_canvas = g_has_canvas;
    bak->canvas_w = g_canvas_w;
    bak->canvas_h = g_canvas_h;
    bak->fit_mode = g_canvas_fit_mode;
    bak->alignment = g_canvas_alignment;
    bak->has_bg_image = g_has_bg_image;
    bak->canvas_img = g_canvas_img;
    bak->path_count = g_path_count;
    memcpy(bak->paths, g_paths, sizeof(g_paths));
    bak->sprite_count = g_sprite_count;
    memcpy(bak->sprites, g_sprites, sizeof(g_sprites));
    bak->cutout_count = g_cutout_count;
    memcpy(bak->cutouts, g_cutouts, sizeof(g_cutouts));
    memcpy(bak->level_variants, g_level_variants, sizeof(g_level_variants));
    bak->level_variant_count = g_level_variant_count;
    snprintf(bak->map_custom_dir, sizeof(bak->map_custom_dir), "%s", g_map_custom_dir);
    bak->level_difficulty = g_level_difficulty;
    bak->map_has_skullrot = g_map_has_skullrot;
    bak->map_skullrot = g_map_skullrot;
    bak->map_is_space = g_map_is_space;
    bak->dev_has_drawcurve = g_dev_has_drawcurve;
    bak->dev_drawcurve = g_dev_drawcurve;
    bak->dev_has_drawtunnels = g_dev_has_drawtunnels;
    bak->dev_drawtunnels = g_dev_drawtunnels;
    bak->dev_has_curvecolor = g_dev_has_curvecolor;
    strncpy(bak->dev_curvecolor, g_dev_curvecolor, sizeof(bak->dev_curvecolor) - 1);
    bak->dev_has_bgcolor = g_dev_has_bgcolor;
    strncpy(bak->dev_bgcolor, g_dev_bgcolor, sizeof(bak->dev_bgcolor) - 1);
    bak->dev_has_destroyall = g_dev_has_destroyall;
    bak->dev_destroyall = g_dev_destroyall;
    bak->dev_has_huerot = g_dev_has_huerot;
    bak->dev_huerot = g_dev_huerot;
    bak->dev_has_treasurefreq = g_dev_has_treasurefreq;
    bak->dev_treasurefreq = g_dev_treasurefreq;
    bak->dev_has_partime = g_dev_has_partime;
    bak->dev_partime = g_dev_partime;

    g_has_canvas = false;
    g_has_bg_image = false;
    memset(&g_canvas_img, 0, sizeof(g_canvas_img));
    g_path_count = 0;
    memset(g_paths, 0, sizeof(g_paths));
    g_sprite_count = 0;
    memset(g_sprites, 0, sizeof(g_sprites));
    g_cutout_count = 0;
    memset(g_cutouts, 0, sizeof(g_cutouts));
    g_canvas_fit_mode = CANVAS_FIT_ORIGINAL;
    g_canvas_alignment = CANVAS_ALIGN_TOP_LEFT;
    reset_map_and_dev_attributes();

    bool ok = false;
    char tmp_name[128] = {0}, tmp_title[128] = {0}, img_fn[MAX_PATH] = {0};
    int cw = 0, ch = 0, iw = 0, ih = 0, gx = -1, gy = -1;
    bool resized = false;
    LevelCutout *loaded_co = (LevelCutout *)calloc(MAX_CUTOUTS, sizeof(LevelCutout));
    int loaded_co_cnt = 0;
    LevelSprite *loaded_sp = (LevelSprite *)calloc(MAX_SPRITES, sizeof(LevelSprite));
    int loaded_sp_cnt = 0;
    if (!loaded_co || !loaded_sp) { free(loaded_co); free(loaded_sp); InterlockedDecrement(&g_bg_canvas_io_busy); free(bak); return false; }

    load_canvas_settings_xml(
        src_canvas_dir, tmp_name, sizeof(tmp_name),
        tmp_title, sizeof(tmp_title), &cw, &ch, img_fn, sizeof(img_fn),
        &iw, &ih, &resized, &gx, &gy,
        NULL, NULL, 0,
        loaded_co, &loaded_co_cnt, MAX_CUTOUTS,
        loaded_sp, &loaded_sp_cnt, MAX_SPRITES,
        NULL, NULL, 0
    );

    if (img_fn[0] == '\0') {
        find_image_in_folder(src_canvas_dir, canvas_name, img_fn, sizeof(img_fn));
    }
    if (img_fn[0] != '\0') {
        char full_bg[MAX_PATH];
        snprintf(full_bg, sizeof(full_bg), "%s\\%s", src_canvas_dir, img_fn);
        if (image_load_from_file(full_bg, &g_canvas_img)) {
            g_has_bg_image = true;
            if (cw <= 0) cw = g_canvas_img.width;
            if (ch <= 0) ch = g_canvas_img.height;
        }
    }
    g_canvas_w = (cw > 0) ? cw : DEFAULT_CANVAS_WIDTH;
    g_canvas_h = (ch > 0) ? ch : DEFAULT_CANVAS_HEIGHT;

    for (int i = 0; i < loaded_co_cnt && i < MAX_CUTOUTS; ++i) {
        g_cutouts[i] = loaded_co[i];
        if (resolve_cutout_image_in_folder(src_canvas_dir, g_cutouts[i].image_name, &g_cutouts[i].img)) {
            g_cutouts[i].has_img = true;
        }
        g_cutout_count++;
    }
    for (int i = 0; i < loaded_sp_cnt && i < MAX_SPRITES; ++i) {
        g_sprites[i] = loaded_sp[i];
        if (resolve_sprite_image_in_folder(src_canvas_dir, g_sprites[i].image_name, &g_sprites[i].img)) {
            g_sprites[i].has_img = true;
        }
        g_sprite_count++;
    }

    char zupath_fp[MAX_PATH];
    snprintf(zupath_fp, sizeof(zupath_fp), "%s\\%s.zupath", src_canvas_dir, canvas_name);
    BezierPath *loaded_paths = NULL;
    int loaded_path_cnt = 0;
    if (bezier_path_load_zupath(&loaded_paths, &loaded_path_cnt, zupath_fp) && loaded_paths) {
        for (int i = 0; i < loaded_path_cnt && i < MAX_PATHS; ++i) {
            g_paths[g_path_count++] = loaded_paths[i];
        }
        free(loaded_paths);
    } else {
        for (int k = 0; k < curve_count && g_path_count < MAX_PATHS; ++k) {
            char dat_fp[MAX_PATH];
            snprintf(dat_fp, sizeof(dat_fp), "%s\\%s.dat", src_canvas_dir, curve_names[k]);
            bezier_path_init(&g_paths[g_path_count], curve_names[k]);
            if (bezier_path_import_dat_ex(&g_paths[g_path_count], dat_fp, 0.0f, NULL)) {
                g_path_count++;
            } else {
                bezier_path_free(&g_paths[g_path_count]);
            }
        }
    }

    g_has_canvas = true;
    ok = render_all_variant_thumbnails_for_active_canvas(canvas_name, src_canvas_dir, thumb_jpg_path);

    for (int i = 0; i < g_path_count; ++i) bezier_path_free(&g_paths[i]);
    for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
    for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
    if (g_has_bg_image) image_free(&g_canvas_img);

    g_has_canvas = bak->has_canvas;
    g_canvas_w = bak->canvas_w;
    g_canvas_h = bak->canvas_h;
    g_canvas_fit_mode = bak->fit_mode;
    g_canvas_alignment = bak->alignment;
    g_has_bg_image = bak->has_bg_image;
    g_canvas_img = bak->canvas_img;
    g_path_count = bak->path_count;
    memcpy(g_paths, bak->paths, sizeof(g_paths));
    g_sprite_count = bak->sprite_count;
    memcpy(g_sprites, bak->sprites, sizeof(g_sprites));
    g_cutout_count = bak->cutout_count;
    memcpy(g_cutouts, bak->cutouts, sizeof(g_cutouts));
    memcpy(g_level_variants, bak->level_variants, sizeof(g_level_variants));
    g_level_variant_count = bak->level_variant_count;
    snprintf(g_map_custom_dir, sizeof(g_map_custom_dir), "%s", bak->map_custom_dir);
    g_level_difficulty = bak->level_difficulty;
    g_map_has_skullrot = bak->map_has_skullrot;
    g_map_skullrot = bak->map_skullrot;
    g_map_is_space = bak->map_is_space;
    g_dev_has_drawcurve = bak->dev_has_drawcurve;
    g_dev_drawcurve = bak->dev_drawcurve;
    g_dev_has_drawtunnels = bak->dev_has_drawtunnels;
    g_dev_drawtunnels = bak->dev_drawtunnels;
    g_dev_has_curvecolor = bak->dev_has_curvecolor;
    strncpy(g_dev_curvecolor, bak->dev_curvecolor, sizeof(g_dev_curvecolor) - 1);
    g_dev_has_bgcolor = bak->dev_has_bgcolor;
    strncpy(g_dev_bgcolor, bak->dev_bgcolor, sizeof(g_dev_bgcolor) - 1);
    g_dev_has_destroyall = bak->dev_has_destroyall;
    g_dev_destroyall = bak->dev_destroyall;
    g_dev_has_huerot = bak->dev_has_huerot;
    g_dev_huerot = bak->dev_huerot;
    g_dev_has_treasurefreq = bak->dev_has_treasurefreq;
    g_dev_treasurefreq = bak->dev_treasurefreq;
    g_dev_has_partime = bak->dev_has_partime;
    g_dev_partime = bak->dev_partime;

    free(loaded_co);
    free(loaded_sp);
    InterlockedDecrement(&g_bg_canvas_io_busy);
    free(bak);
    return ok;
}

/* (Original Zuma Deluxe Map Protection is rendered as a floating popup card via show_original_map_protected_popup_at_point) */

/* ========================================================================= */
/* Export to Maps: Full-featured Canvas Project -> Zuma Deluxe Exporter      */
/* ========================================================================= */
static void zp_ensure_dir_recursive(const char *path) {
    if (!path || !path[0]) return;
    char tmp[MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '\\' || *p == '/') {
            char saved = *p;
            if (*(p - 1) != ':') {
                *p = '\0';
                CreateDirectoryA(tmp, NULL);
                *p = saved;
            }
        }
    }
    CreateDirectoryA(tmp, NULL);
}

static void copy_canvas_overlays_recursive(
    const char *src_dir,
    const char *dst_dir,
    const char *bg_src_filename,
    bool is_root_dir,
    int *overlays_copied
) {
    char search_pat[MAX_PATH];
    snprintf(search_pat, sizeof(search_pat), "%s\\*.*", src_dir);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pat, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char sub_src[MAX_PATH], sub_dst[MAX_PATH];
            snprintf(sub_src, sizeof(sub_src), "%s\\%s", src_dir, fd.cFileName);
            snprintf(sub_dst, sizeof(sub_dst), "%s\\%s", dst_dir, fd.cFileName);
            CreateDirectoryA(sub_dst, NULL);
            copy_canvas_overlays_recursive(sub_src, sub_dst, NULL, false, overlays_copied);
            continue;
        }
        if (is_root_dir) {
            if (_stricmp(fd.cFileName, "settings.xml") == 0) continue;
            if (strstr(fd.cFileName, ".zupath") != NULL) continue;
            if (strstr(fd.cFileName, ".dat") != NULL) continue;
            if (bg_src_filename && bg_src_filename[0] && _stricmp(fd.cFileName, bg_src_filename) == 0) continue;
        }
        char fext[16] = {0};
        image_get_extension(fd.cFileName, fext, sizeof(fext));
        if (_stricmp(fext, "png") == 0 || _stricmp(fext, "gif") == 0 ||
            _stricmp(fext, "jpg") == 0 || _stricmp(fext, "jpeg") == 0 ||
            _stricmp(fext, "webp") == 0 || _stricmp(fext, "bmp") == 0) {
            char src_f[MAX_PATH], dst_f[MAX_PATH];
            snprintf(src_f, sizeof(src_f), "%s\\%s", src_dir, fd.cFileName);
            snprintf(dst_f, sizeof(dst_f), "%s\\%s", dst_dir, fd.cFileName);
            if (CopyFileA(src_f, dst_f, FALSE) && overlays_copied) {
                (*overlays_copied)++;
            }
            if (_stricmp(fext, "webp") == 0 || _stricmp(fext, "bmp") == 0) {
                CanvasImage oimg;
                memset(&oimg, 0, sizeof(CanvasImage));
                if (image_load_from_file(src_f, &oimg)) {
                    char base_no_ext[MAX_PATH];
                    strncpy(base_no_ext, fd.cFileName, sizeof(base_no_ext) - 1);
                    base_no_ext[sizeof(base_no_ext) - 1] = '\0';
                    char *dot = strrchr(base_no_ext, '.');
                    if (dot) *dot = '\0';
                    char dst_png[MAX_PATH];
                    snprintf(dst_png, sizeof(dst_png), "%s\\%s.png", dst_dir, base_no_ext);
                    image_export_to_file(&oimg, dst_png, IMG_EXPORT_PNG, false, 0, 0);
                    image_free(&oimg);
                }
            }
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

static bool export_canvas_to_zuma_map(HWND parent_hwnd, const char *canvas_name) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0') {
        show_themed_notice_dialog(parent_hwnd, "Notice", "Zuma Folder Required",
                                  "Please configure the Zuma Deluxe folder first.", 460, 240);
        return false;
    }

    if (!canvas_name || canvas_name[0] == '\0') {
        show_themed_notice_dialog(parent_hwnd, "Notice", "No Canvas Selected",
                                  "Please select a canvas project from the list to export.", 460, 240);
        return false;
    }

    if (!is_valid_zuma_level_id(canvas_name)) {
        char err_msg[768];
        snprintf(err_msg, sizeof(err_msg),
            "Canvas project name '%s' cannot be exported to Zuma Deluxe.\n\n"
            "Zuma Deluxe requires level identifiers to:\n"
            "- Start with a lowercase letter [a-z]\n"
            "- Contain only lowercase letters, digits, underscores, or dashes\n"
            "- Be 32 characters or fewer\n"
            "- Not use reserved names (cached_thumbnails, perm_thumbnails, zupather_thumbnails, levels, random, etc.)\n\n"
            "Please rename this canvas project before exporting.",
            canvas_name);
        show_themed_notice_dialog(parent_hwnd, "Invalid Level ID - ZuPather", "Level ID Incompatible", err_msg, 540, 310);
        return false;
    }

    /* 1. Locate Source Canvas Project Directory & settings.xml */
    char base_canvas_dir[MAX_PATH];
    get_canvas_base_directory(base_canvas_dir, sizeof(base_canvas_dir));

    char src_canvas_dir[MAX_PATH];
    snprintf(src_canvas_dir, sizeof(src_canvas_dir), "%s\\%s", base_canvas_dir, canvas_name);

    char settings_xml_path[MAX_PATH];
    snprintf(settings_xml_path, sizeof(settings_xml_path), "%s\\settings.xml", src_canvas_dir);

    FILE *f_cv = fopen(settings_xml_path, "rb");
    if (!f_cv) {
        char err_msg[512];
        snprintf(err_msg, sizeof(err_msg),
            "Could not open 'settings.xml' in:\n%s\n\n"
            "Please open and save this canvas in ZuPather before exporting.",
            src_canvas_dir);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Missing settings.xml", err_msg, 520, 260);
        return false;
    }

    fseek(f_cv, 0, SEEK_END);
    long cv_sz = ftell(f_cv);
    fseek(f_cv, 0, SEEK_SET);
    if (cv_sz <= 0 || cv_sz > 8 * 1024 * 1024) {
        fclose(f_cv);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Corrupted settings.xml",
                                  "Canvas settings.xml is empty or exceeds allowable size limit.", 480, 240);
        return false;
    }

    char *cv_xml = (char *)malloc(cv_sz + 1);
    if (!cv_xml) {
        fclose(f_cv);
        return false;
    }
    fread(cv_xml, 1, cv_sz, f_cv);
    fclose(f_cv);
    cv_xml[cv_sz] = '\0';

    /* 2. Extract Cleaned <Graphics> Block */
    DynBuffer cleaned_gfx;
    dyn_init(&cleaned_gfx, 2048);
    if (!extract_cleaned_graphics_block(cv_xml, canvas_name, &cleaned_gfx)) {
        free(cv_xml);
        dyn_free(&cleaned_gfx);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Malformed settings.xml",
                                  "Could not find a valid <Graphics> block in canvas settings.xml.", 500, 240);
        return false;
    }

    /* 3. Parse Track Count, Curve Names, Custom Dir, and Difficulty */
    const char *gfx_tag = strstr(cv_xml, "<Graphics");
    int curve_count = 0;
    char curve_names[10][64];
    memset(curve_names, 0, sizeof(curve_names));
    char export_custom_dir[128] = {0};

    if (gfx_tag) {
        const char *tag_end = strchr(gfx_tag, '>');
        if (tag_end) {
            size_t tlen = tag_end - gfx_tag + 1;
            char tag_hdr[1024];
            if (tlen >= sizeof(tag_hdr)) tlen = sizeof(tag_hdr) - 1;
            strncpy(tag_hdr, gfx_tag, tlen);
            tag_hdr[tlen] = '\0';

            get_loose_xml_attr_str(tag_hdr, "dir", export_custom_dir, sizeof(export_custom_dir));

            char ck[64] = {0};
            if (get_loose_xml_attr_str(tag_hdr, "curve", ck, sizeof(ck)) && ck[0]) {
                strncpy(curve_names[0], ck, 63);
                curve_count = 1;
            }
            for (int k = 2; k <= 10; ++k) {
                char attr[16];
                snprintf(attr, sizeof(attr), "curve%d", k);
                if (get_loose_xml_attr_str(tag_hdr, attr, ck, sizeof(ck)) && ck[0]) {
                    strncpy(curve_names[curve_count], ck, 63);
                    curve_count++;
                }
            }
        }
    }
    if (curve_count == 0) {
        strncpy(curve_names[0], canvas_name, 63);
        curve_count = 1;
    }

    LevelDifficulty diff = LEVEL_DIFF_MEDIUM;
    const char *p_diff = strstr(cv_xml, "Difficulty:");
    if (p_diff) {
        p_diff += 11;
        while (*p_diff == ' ' || *p_diff == '\t') p_diff++;
        char diff_str[32] = {0};
        const char *eol = strpbrk(p_diff, "\r\n");
        size_t dl = eol ? (size_t)(eol - p_diff) : strlen(p_diff);
        if (dl >= sizeof(diff_str)) dl = sizeof(diff_str) - 1;
        strncpy(diff_str, p_diff, dl);
        diff_str[dl] = '\0';
        diff = level_difficulty_from_string(diff_str);
    } else {
        const char *p_prog = strstr(cv_xml, "Progression:");
        if (p_prog) {
            p_prog += 12;
            while (*p_prog == ' ' || *p_prog == '\t') p_prog++;
            const char *dash = strchr(p_prog, '-');
            if (dash) {
                char diff_str[32] = {0};
                const char *eol = strpbrk(dash + 1, "\r\n");
                size_t dl = eol ? (size_t)(eol - (dash + 1)) : strlen(dash + 1);
                if (dl >= sizeof(diff_str)) dl = sizeof(diff_str) - 1;
                strncpy(diff_str, dash + 1, dl);
                diff_str[dl] = '\0';
                diff = level_difficulty_from_string(diff_str);
            }
        }
    }

    char prog_id[64];
    get_level_progression_id(curve_count, diff, prog_id, sizeof(prog_id));

    /* 4. Check if Level Already Exists in Zuma Deluxe */
    char zuma_xml_path[MAX_PATH];
    snprintf(zuma_xml_path, sizeof(zuma_xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    char target_zuma_dir[MAX_PATH];
    if (export_custom_dir[0]) {
        char norm_d[128];
        snprintf(norm_d, sizeof(norm_d), "%s", export_custom_dir);
        for (int i = 0; norm_d[i]; ++i) if (norm_d[i] == '/') norm_d[i] = '\\';
        char zuma_root[MAX_PATH];
        snprintf(zuma_root, sizeof(zuma_root), "%s", g_zuma_levels_dir);
        size_t zl = strlen(zuma_root);
        while (zl > 0 && (zuma_root[zl - 1] == '\\' || zuma_root[zl - 1] == '/')) zuma_root[--zl] = '\0';
        char *sl = strrchr(zuma_root, '\\');
        if (!sl) sl = strrchr(zuma_root, '/');
        if (sl) *sl = '\0';
        if (norm_d[0] == '\\' || (norm_d[0] == '@' && norm_d[1] == '\\')) {
            const char *sub = (norm_d[0] == '\\') ? (norm_d + 1) : (norm_d + 2);
            snprintf(target_zuma_dir, sizeof(target_zuma_dir), "%s\\%s", zuma_root, sub);
        } else if (_strnicmp(norm_d, "levels\\", 7) == 0 || _strnicmp(norm_d, "images\\", 7) == 0 ||
                   _strnicmp(norm_d, "imagescustomres\\", 16) == 0) {
            snprintf(target_zuma_dir, sizeof(target_zuma_dir), "%s\\%s", zuma_root, norm_d);
        } else {
            snprintf(target_zuma_dir, sizeof(target_zuma_dir), "%s\\%s", g_zuma_levels_dir, norm_d);
        }
    } else {
        snprintf(target_zuma_dir, sizeof(target_zuma_dir), "%s\\%s", g_zuma_levels_dir, canvas_name);
    }

    bool folder_exists = (GetFileAttributesA(target_zuma_dir) != INVALID_FILE_ATTRIBUTES);

    FILE *f_zx = fopen(zuma_xml_path, "rb");
    if (!f_zx) {
        free(cv_xml);
        dyn_free(&cleaned_gfx);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Missing levels.xml",
                                  "Could not open levels.xml in the configured Zuma Deluxe directory.", 500, 240);
        return false;
    }

    fseek(f_zx, 0, SEEK_END);
    long zx_sz = ftell(f_zx);
    fseek(f_zx, 0, SEEK_SET);
    if (zx_sz <= 0 || zx_sz > 16 * 1024 * 1024) {
        fclose(f_zx);
        free(cv_xml);
        dyn_free(&cleaned_gfx);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Corrupted levels.xml",
                                  "Zuma levels.xml is empty or exceeds allowable size limit.", 480, 240);
        return false;
    }

    DynBuffer dyn_xml;
    dyn_init(&dyn_xml, zx_sz + 16384);
    fread(dyn_xml.data, 1, zx_sz, f_zx);
    fclose(f_zx);
    dyn_xml.data[zx_sz] = '\0';
    dyn_xml.len = zx_sz;

    /* Search for existing <Graphics ... id="canvas_name" ...> */
    const char *existing_gfx_ptr = NULL;
    const char *p_scan = dyn_xml.data;
    while ((p_scan = strstr(p_scan, "<Graphics")) != NULL) {
        const char *tag_close = strchr(p_scan, '>');
        if (tag_close) {
            size_t tlen = (size_t)(tag_close - p_scan);
            char tag_hdr[1024];
            if (tlen >= sizeof(tag_hdr)) tlen = sizeof(tag_hdr) - 1;
            strncpy(tag_hdr, p_scan, tlen);
            tag_hdr[tlen] = '\0';

            char found_id[64] = {0};
            if (get_loose_xml_attr_str(tag_hdr, "id", found_id, sizeof(found_id)) &&
                _stricmp(found_id, canvas_name) == 0) {
                existing_gfx_ptr = p_scan;
                break;
            }
        }
        p_scan += 9;
    }

    ZumaMapType mtype = classify_zuma_map(dyn_xml.data, canvas_name, NULL, 0);
    bool is_replace = (existing_gfx_ptr != NULL) || folder_exists;

    /* 5. Confirmation Prompt & Protection Check (A3: allow override on original map when ExtraVar/skin rules present) */
    bool allow_orig_override = false;
    if (mtype == ZUMA_MAP_ORIGINAL) {
        bool has_ev = (strstr(cv_xml, "<Variant") != NULL || strstr(cv_xml, "when=\"") != NULL ||
                       strstr(cv_xml, "<Image") != NULL || strstr(cv_xml, "<Curve") != NULL ||
                       zupather_has_extravar_features());
        if (has_ev) {
            char omsg[768];
            snprintf(omsg, sizeof(omsg),
                "Map '%s' is an original Zuma Deluxe map, and this canvas uses ExtraVar / ExtraSkin rules.\n\n"
                "Choose 'Override Original Map' to update its <Graphics> and skin assets in place (levels.xml.bak will be saved automatically), "
                "'Rename & Export Custom' to export under a new custom ID, or 'Cancel'.",
                canvas_name);
            int choice = show_themed_choice_dialog_ex(
                parent_hwnd,
                "Original Map With Skins - ZuPather",
                "Override Original Map?",
                omsg,
                "Override Original Map",
                "Rename & Export Custom",
                "Cancel",
                580, 300
            );
            if (choice == 1) {
                allow_orig_override = true;
            } else if (choice == 2) {
                free(cv_xml); dyn_free(&cleaned_gfx); dyn_free(&dyn_xml);
                show_rename_canvas_and_export_dialog(parent_hwnd, canvas_name);
                return false;
            } else {
                free(cv_xml); dyn_free(&cleaned_gfx); dyn_free(&dyn_xml);
                return false;
            }
        } else {
            free(cv_xml); dyn_free(&cleaned_gfx); dyn_free(&dyn_xml);
            show_rename_canvas_and_export_dialog(parent_hwnd, canvas_name);
            return false;
        }
    }

    if (is_replace && !allow_orig_override) {
        const char *type_desc = (mtype == ZUMA_MAP_CUSTOM) ? "ZuPather Custom Map" : "Zuma Misc / Unregistered Map";
        char confirm_msg[600];
        snprintf(confirm_msg, sizeof(confirm_msg),
            "Map '%s' (%s) already exists in Zuma Deluxe.\n\n"
            "Exporting will update the <Graphics> definition in levels.xml, set progression (%s), and overwrite track curves and assets in:\n"
            "%s\\%s\n\n"
            "A safety backup file (levels.xml.bak) will be created automatically.\n\n"
            "Are you sure you want to overwrite this map in Zuma Deluxe?",
            canvas_name, type_desc, prog_id, g_zuma_levels_dir, canvas_name);
        if (!show_themed_confirm_dialog(parent_hwnd, "Confirm Map Overwrite - ZuPather", "Overwrite Map in Zuma Deluxe?", confirm_msg, false)) {
            free(cv_xml);
            dyn_free(&cleaned_gfx);
            dyn_free(&dyn_xml);
            return false;
        }
    } else {
        char confirm_msg[600];
        snprintf(confirm_msg, sizeof(confirm_msg),
            "Export canvas project '%s' to Zuma Deluxe?\n\n"
            "This will add <Graphics>, progression settings (%s), and <Level> mapping to levels.xml, and copy all level assets to:\n"
            "%s\\%s\n\n"
            "A safety backup of levels.xml will be created as levels.xml.bak.\n\n"
            "Do you want to proceed?",
            canvas_name, prog_id, g_zuma_levels_dir, canvas_name);
        if (!show_themed_confirm_dialog(parent_hwnd, "Export to Maps - ZuPather", "Export Map to Zuma Deluxe", confirm_msg, false)) {
            free(cv_xml);
            dyn_free(&cleaned_gfx);
            dyn_free(&dyn_xml);
            return false;
        }
    }

    /* 6. Modify levels.xml: Step A - <Graphics> */
    if (existing_gfx_ptr) {
        const char *existing_gfx_close = strstr(existing_gfx_ptr, "</Graphics>");
        if (existing_gfx_close) {
            existing_gfx_close += strlen("</Graphics>");
            while (*existing_gfx_close == ' ' || *existing_gfx_close == '\t' ||
                   *existing_gfx_close == '\r' || *existing_gfx_close == '\n') {
                existing_gfx_close++;
            }
            size_t start_off = existing_gfx_ptr - dyn_xml.data;
            size_t end_off = existing_gfx_close - dyn_xml.data;
            dyn_replace_range(&dyn_xml, start_off, end_off, cleaned_gfx.data);
        }
    } else {
        /* Find last </Graphics> in levels.xml */
        const char *last_gfx = NULL;
        const char *s_pos = dyn_xml.data;
        while ((s_pos = strstr(s_pos, "</Graphics>")) != NULL) {
            last_gfx = s_pos;
            s_pos += 11;
        }

        if (last_gfx) {
            last_gfx += 11;
            while (*last_gfx == ' ' || *last_gfx == '\t') last_gfx++;
            if (*last_gfx == '\r') last_gfx++;
            if (*last_gfx == '\n') last_gfx++;

            size_t ins_off = last_gfx - dyn_xml.data;
            if (strstr(dyn_xml.data, "<!-- ZuPather Exported Graphics -->") == NULL) {
                DynBuffer block;
                dyn_init(&block, cleaned_gfx.len + 64);
                dyn_append_str(&block, "\r\n<!-- ZuPather Exported Graphics -->\r\n");
                dyn_append_str(&block, cleaned_gfx.data);
                dyn_insert_str(&dyn_xml, ins_off, block.data);
                dyn_free(&block);
            } else {
                dyn_insert_str(&dyn_xml, ins_off, cleaned_gfx.data);
            }
        } else {
            const char *end_lvl = strstr(dyn_xml.data, "</Levels>");
            size_t ins_off = end_lvl ? (size_t)(end_lvl - dyn_xml.data) : dyn_xml.len;
            dyn_insert_str(&dyn_xml, ins_off, cleaned_gfx.data);
        }
    }
    dyn_free(&cleaned_gfx);

    /* 7. Modify levels.xml: Step B - <Settings> */
    ZumaLevelProgressionDef prog_def;
    generate_zuma_level_progression(curve_count, diff, &prog_def);

    if (strstr(dyn_xml.data, prog_def.steps[0].id) == NULL) {
        DynBuffer st_buf;
        dyn_init(&st_buf, 4096);
        format_progression_settings_string(&prog_def, &st_buf);

        const char *last_st = NULL;
        const char *st_scan = dyn_xml.data;
        while ((st_scan = strstr(st_scan, "<Settings")) != NULL) {
            last_st = st_scan;
            st_scan += 9;
        }

        if (last_st) {
            const char *st_end = strchr(last_st, '>');
            if (st_end) {
                st_end++;
                while (*st_end == ' ' || *st_end == '\t') st_end++;
                if (*st_end == '\r') st_end++;
                if (*st_end == '\n') st_end++;

                size_t st_off = st_end - dyn_xml.data;
                if (strstr(dyn_xml.data, "<!-- ZuPather Exported Settings -->") == NULL) {
                    DynBuffer st_comment;
                    dyn_init(&st_comment, st_buf.len + 64);
                    dyn_append_str(&st_comment, "\r\n<!-- ZuPather Exported Settings -->\r\n");
                    dyn_append_str(&st_comment, st_buf.data);
                    dyn_insert_str(&dyn_xml, st_off, st_comment.data);
                    dyn_free(&st_comment);
                } else {
                    dyn_insert_str(&dyn_xml, st_off, st_buf.data);
                }
            }
        }
        dyn_free(&st_buf);
    }

    /* 8. Modify levels.xml: Step C - <LevelProgression> */
    char lp_search[128];
    snprintf(lp_search, sizeof(lp_search), "id=\"%s\"", prog_def.id);
    bool lp_exists = (strstr(dyn_xml.data, lp_search) != NULL);
    if (!lp_exists) {
        snprintf(lp_search, sizeof(lp_search), "id='%s'", prog_def.id);
        lp_exists = (strstr(dyn_xml.data, lp_search) != NULL);
    }

    if (!lp_exists) {
        DynBuffer lp_buf;
        dyn_init(&lp_buf, 1024);
        format_progression_def_string(&prog_def, &lp_buf);

        const char *last_lp = NULL;
        const char *lp_scan = dyn_xml.data;
        while ((lp_scan = strstr(lp_scan, "<LevelProgression")) != NULL) {
            last_lp = lp_scan;
            lp_scan += 17;
        }

        if (last_lp) {
            const char *lp_end = strstr(last_lp, "/>");
            if (!lp_end) lp_end = strstr(last_lp, "</LevelProgression>");
            if (lp_end) {
                lp_end += (*lp_end == '/') ? 2 : strlen("</LevelProgression>");
                while (*lp_end == ' ' || *lp_end == '\t') lp_end++;
                if (*lp_end == '\r') lp_end++;
                if (*lp_end == '\n') lp_end++;

                size_t lp_off = lp_end - dyn_xml.data;
                if (strstr(dyn_xml.data, "<!-- ZuPather Exported LevelProgression -->") == NULL) {
                    DynBuffer lp_comment;
                    dyn_init(&lp_comment, lp_buf.len + 64);
                    dyn_append_str(&lp_comment, "\r\n<!-- ZuPather Exported LevelProgression -->\r\n");
                    dyn_append_str(&lp_comment, lp_buf.data);
                    dyn_insert_str(&dyn_xml, lp_off, lp_comment.data);
                    dyn_free(&lp_comment);
                } else {
                    dyn_insert_str(&dyn_xml, lp_off, lp_buf.data);
                }
            }
        }
        dyn_free(&lp_buf);
    }

    /* 9. Modify levels.xml: Step D - <Level> */
    const char *existing_lvl = NULL;
    const char *lvl_scan = dyn_xml.data;
    while ((lvl_scan = strstr(lvl_scan, "<Level")) != NULL) {
        char next_c = lvl_scan[6];
        if (next_c == ' ' || next_c == '\t' || next_c == '\r' || next_c == '\n') {
            const char *tag_end = strchr(lvl_scan, '>');
            if (tag_end) {
                size_t tlen = (size_t)(tag_end - lvl_scan + 1);
                char tag_buf[512];
                if (tlen >= sizeof(tag_buf)) tlen = sizeof(tag_buf) - 1;
                strncpy(tag_buf, lvl_scan, tlen);
                tag_buf[tlen] = '\0';

                char gfx_attr[64] = {0};
                if (get_loose_xml_attr_str(tag_buf, "graphics", gfx_attr, sizeof(gfx_attr)) &&
                    _stricmp(gfx_attr, canvas_name) == 0) {
                    existing_lvl = lvl_scan;
                    break;
                }
            }
        }
        lvl_scan += 6;
    }

    char new_lvl_tag[256];
    snprintf(new_lvl_tag, sizeof(new_lvl_tag), "<Level graphics=\"%s\" progression=\"%s\" />\r\n",
             canvas_name, prog_id);

    if (existing_lvl) {
        const char *lvl_close = strchr(existing_lvl, '>');
        if (lvl_close) {
            lvl_close++;
            while (*lvl_close == ' ' || *lvl_close == '\t' || *lvl_close == '\r' || *lvl_close == '\n') lvl_close++;
            size_t start_off = existing_lvl - dyn_xml.data;
            size_t end_off = lvl_close - dyn_xml.data;
            dyn_replace_range(&dyn_xml, start_off, end_off, new_lvl_tag);
        }
    } else {
        const char *last_lvl = NULL;
        const char *scan2 = dyn_xml.data;
        while ((scan2 = strstr(scan2, "<Level")) != NULL) {
            char next_c = scan2[6];
            if (next_c == ' ' || next_c == '\t' || next_c == '\r' || next_c == '\n') {
                last_lvl = scan2;
            }
            scan2 += 6;
        }

        if (last_lvl) {
            const char *lvl_end = strchr(last_lvl, '>');
            if (lvl_end) {
                lvl_end++;
                while (*lvl_end == ' ' || *lvl_end == '\t') lvl_end++;
                if (*lvl_end == '\r') lvl_end++;
                if (*lvl_end == '\n') lvl_end++;

                size_t lvl_off = lvl_end - dyn_xml.data;
                if (strstr(dyn_xml.data, "<!-- ZuPather Exported Level -->") == NULL) {
                    DynBuffer lvl_comment;
                    dyn_init(&lvl_comment, sizeof(new_lvl_tag) + 64);
                    dyn_append_str(&lvl_comment, "\r\n<!-- ZuPather Exported Level -->\r\n");
                    dyn_append_str(&lvl_comment, new_lvl_tag);
                    dyn_insert_str(&dyn_xml, lvl_off, lvl_comment.data);
                    dyn_free(&lvl_comment);
                } else {
                    dyn_insert_str(&dyn_xml, lvl_off, new_lvl_tag);
                }
            }
        }
    }

    /* 10. Atomic Save levels.xml with Backup */
    char bak_path[MAX_PATH];
    snprintf(bak_path, sizeof(bak_path), "%s\\levels.xml.bak", g_zuma_levels_dir);
    CopyFileA(zuma_xml_path, bak_path, FALSE);

    char tmp_path[MAX_PATH];
    snprintf(tmp_path, sizeof(tmp_path), "%s\\levels.xml.tmp", g_zuma_levels_dir);
    FILE *fout = fopen(tmp_path, "wb");
    if (!fout) {
        dyn_free(&dyn_xml);
        free(cv_xml);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Failed to Write levels.xml.tmp",
                                  "Could not create temporary XML file. Check folder permissions.", 520, 260);
        return false;
    }
    fwrite(dyn_xml.data, 1, dyn_xml.len, fout);
    fclose(fout);

    if (!CopyFileA(tmp_path, zuma_xml_path, FALSE)) {
        dyn_free(&dyn_xml);
        free(cv_xml);
        show_themed_notice_dialog(parent_hwnd, "Export Error - ZuPather", "Failed to Update levels.xml",
                                  "Failed to replace levels.xml. The backup levels.xml.bak is preserved.", 520, 260);
        return false;
    }
    DeleteFileA(tmp_path);
    dyn_free(&dyn_xml);

    /* 11. Copy and Export Assets to Zuma Deluxe target_zuma_dir */
    zp_ensure_dir_recursive(target_zuma_dir);

    int curves_exported = 0;
    int curves_failed = 0;

    for (int k = 0; k < curve_count; ++k) {
        const char *cname = curve_names[k];
        char dat_fn[MAX_PATH];
        snprintf(dat_fn, sizeof(dat_fn), "%s.dat", cname);

        char src_dat[MAX_PATH], dst_dat[MAX_PATH];
        snprintf(src_dat, sizeof(src_dat), "%s\\%s", src_canvas_dir, dat_fn);
        snprintf(dst_dat, sizeof(dst_dat), "%s\\%s", target_zuma_dir, dat_fn);

        bool dat_ok = false;
        if (GetFileAttributesA(src_dat) != INVALID_FILE_ATTRIBUTES) {
            dat_ok = CopyFileA(src_dat, dst_dat, FALSE);
        }

        if (!dat_ok) {
            /* Fallback: compile directly from .zupath vector sidecar */
            char zupath_fp[MAX_PATH];
            snprintf(zupath_fp, sizeof(zupath_fp), "%s\\%s.zupath", src_canvas_dir, canvas_name);
            BezierPath *loaded_paths = NULL;
            int loaded_cnt = 0;
            if (bezier_path_load_zupath(&loaded_paths, &loaded_cnt, zupath_fp) && loaded_paths) {
                if (k < loaded_cnt && loaded_paths[k].node_count >= 2) {
                    dat_ok = bezier_path_export_dat(&loaded_paths[k], dst_dat);
                }
                for (int p = 0; p < loaded_cnt; ++p) bezier_path_free(&loaded_paths[p]);
                free(loaded_paths);
            }
        }

        if (dat_ok) {
            curves_exported++;
        } else {
            curves_failed++;
        }
    }

    /* Copy all variant / ExtraVar .dat curves into target_zuma_dir */
    char (*var_dats)[128] = (char (*)[128])calloc(128, 128);
    int var_dat_cnt = 0;
    if (var_dats) {
        const char *vp = cv_xml;
        while ((vp = strstr(vp, "<Variant")) != NULL) {
            const char *ve = strchr(vp, '>');
            if (!ve) break;
            for (int c = 1; c <= ZP_MAX_VAR_CURVES; ++c) {
                char cattr[16];
                if (c == 1) snprintf(cattr, sizeof(cattr), "curve");
                else        snprintf(cattr, sizeof(cattr), "curve%d", c);
                char cb[128] = {0};
                if (get_xml_attr_str(vp, cattr, cb, sizeof(cb)) && cb[0] && var_dat_cnt < 128) {
                    snprintf(var_dats[var_dat_cnt++], 128, "%s.dat", cb);
                    char s_d[MAX_PATH], d_d[MAX_PATH];
                    snprintf(s_d, sizeof(s_d), "%s\\%s.dat", src_canvas_dir, cb);
                    snprintf(d_d, sizeof(d_d), "%s\\%s.dat", target_zuma_dir, cb);
                    if (GetFileAttributesA(s_d) != INVALID_FILE_ATTRIBUTES) CopyFileA(s_d, d_d, FALSE);
                }
            }
            vp = ve + 1;
        }
        const char *cp = cv_xml;
        while ((cp = strstr(cp, "<Curve")) != NULL) {
            if (strncmp(cp, "<CurveStyle", 11) == 0) { cp += 11; continue; }
            const char *ce = strchr(cp, '>');
            if (!ce) break;
            char cb[128] = {0};
            if (!get_xml_attr_str(cp, "value", cb, sizeof(cb))) get_xml_attr_str(cp, "curve", cb, sizeof(cb));
            if (cb[0] && var_dat_cnt < 128) {
                snprintf(var_dats[var_dat_cnt++], 128, "%s.dat", cb);
                char s_d[MAX_PATH], d_d[MAX_PATH];
                snprintf(s_d, sizeof(s_d), "%s\\%s.dat", src_canvas_dir, cb);
                snprintf(d_d, sizeof(d_d), "%s\\%s.dat", target_zuma_dir, cb);
                if (GetFileAttributesA(s_d) != INVALID_FILE_ATTRIBUTES) CopyFileA(s_d, d_d, FALSE);
            }
            cp = ce + 1;
        }
    }

    /* Prune obsolete .dat files in target_zuma_dir */
    if (curve_count == 1) {
        for (int p = 1; p <= 64; ++p) {
            char stale[MAX_PATH];
            snprintf(stale, sizeof(stale), "%s\\%s-%d.dat", target_zuma_dir, canvas_name, p);
            DeleteFileA(stale);
        }
    } else {
        char stale_single[MAX_PATH];
        snprintf(stale_single, sizeof(stale_single), "%s\\%s.dat", target_zuma_dir, canvas_name);
        DeleteFileA(stale_single);
        for (int p = curve_count + 1; p <= 64; ++p) {
            char stale_multi[MAX_PATH];
            snprintf(stale_multi, sizeof(stale_multi), "%s\\%s-%d.dat", target_zuma_dir, canvas_name, p);
            DeleteFileA(stale_multi);
        }
    }

    /* Background image export / copy */
    char bg_src_filename[MAX_PATH] = {0};
    const char *p_bg = strstr(cv_xml, "BackgroundImage:");
    if (p_bg) {
        p_bg += 16;
        while (*p_bg == ' ' || *p_bg == '\t') p_bg++;
        const char *eol = strpbrk(p_bg, "\r\n");
        if (eol) {
            size_t l = (size_t)(eol - p_bg);
            if (l < sizeof(bg_src_filename)) {
                strncpy(bg_src_filename, p_bg, l);
                bg_src_filename[l] = '\0';
                if (_stricmp(bg_src_filename, "none") == 0) bg_src_filename[0] = '\0';
            }
        }
    }

    const char *bg_exts[] = {"jpg", "jpeg", "png", "webp", "gif", "bmp"};
    if (bg_src_filename[0] == '\0') {
        for (int e = 0; e < 6; ++e) {
            char t_fn[MAX_PATH], t_fp[MAX_PATH];
            snprintf(t_fn, sizeof(t_fn), "%s.%s", canvas_name, bg_exts[e]);
            snprintf(t_fp, sizeof(t_fp), "%s\\%s", src_canvas_dir, t_fn);
            if (GetFileAttributesA(t_fp) != INVALID_FILE_ATTRIBUTES) {
                strncpy(bg_src_filename, t_fn, sizeof(bg_src_filename) - 1);
                break;
            }
        }
    }

    char bg_status[128] = "None (Blank Canvas)";
    if (bg_src_filename[0] != '\0') {
        char bg_src_full[MAX_PATH];
        snprintf(bg_src_full, sizeof(bg_src_full), "%s\\%s", src_canvas_dir, bg_src_filename);
        char ext[16] = {0};
        image_get_extension(bg_src_filename, ext, sizeof(ext));

        if (_stricmp(ext, "jpg") == 0 || _stricmp(ext, "jpeg") == 0 || _stricmp(ext, "png") == 0) {
            char bg_dst_full[MAX_PATH];
            snprintf(bg_dst_full, sizeof(bg_dst_full), "%s\\%s.%s", target_zuma_dir, canvas_name, ext);
            if (CopyFileA(bg_src_full, bg_dst_full, FALSE)) {
                snprintf(bg_status, sizeof(bg_status), "%s.%s", canvas_name, ext);
            }
        } else {
            CanvasImage cimg;
            memset(&cimg, 0, sizeof(CanvasImage));
            if (image_load_from_file(bg_src_full, &cimg)) {
                char bg_dst_png[MAX_PATH];
                snprintf(bg_dst_png, sizeof(bg_dst_png), "%s\\%s.png", target_zuma_dir, canvas_name);
                if (image_export_to_file(&cimg, bg_dst_png, IMG_EXPORT_PNG, false, 0, 0)) {
                    snprintf(bg_status, sizeof(bg_status), "%s.png (Converted to PNG)", canvas_name);
                }
                image_free(&cimg);
            }
            char bg_dst_orig[MAX_PATH];
            snprintf(bg_dst_orig, sizeof(bg_dst_orig), "%s\\%s", target_zuma_dir, bg_src_filename);
            CopyFileA(bg_src_full, bg_dst_orig, FALSE);
        }
    }

    /* Copy Overlays (Cutouts, BackgroundAlphas, Sprites) incl. subdirectories */
    int overlays_copied = 0;
    copy_canvas_overlays_recursive(src_canvas_dir, target_zuma_dir, bg_src_filename, true, &overlays_copied);

    /* Prune any stale files in target_zuma_dir that do not exist in src_canvas_dir */
    if (is_replace) {
        char tgt_pat[MAX_PATH];
        snprintf(tgt_pat, sizeof(tgt_pat), "%s\\*.*", target_zuma_dir);
        WIN32_FIND_DATAA tfd;
        HANDLE htFind = FindFirstFileA(tgt_pat, &tfd);
        if (htFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(tfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    char src_check[MAX_PATH];
                    snprintf(src_check, sizeof(src_check), "%s\\%s", src_canvas_dir, tfd.cFileName);
                    bool is_active_dat = false;
                    if (strstr(tfd.cFileName, ".dat") != NULL) {
                        if (var_dats) {
                            for (int vd = 0; vd < var_dat_cnt; ++vd) {
                                if (_stricmp(tfd.cFileName, var_dats[vd]) == 0) { is_active_dat = true; break; }
                            }
                        }
                        if (!is_active_dat) for (int p = 1; p <= curve_count; ++p) {
                            char expected_dat[MAX_PATH];
                            if (curve_count == 1) {
                                snprintf(expected_dat, sizeof(expected_dat), "%s.dat", canvas_name);
                            } else {
                                snprintf(expected_dat, sizeof(expected_dat), "%s-%d.dat", canvas_name, p);
                            }
                            if (_stricmp(tfd.cFileName, expected_dat) == 0) {
                                is_active_dat = true;
                                break;
                            }
                        }
                    }
                    bool is_active_bg = false;
                    if (bg_src_filename[0]) {
                        char bg_name_only[MAX_PATH];
                        char ext[16] = {0};
                        image_get_extension(bg_src_filename, ext, sizeof(ext));
                        snprintf(bg_name_only, sizeof(bg_name_only), "%s.%s", canvas_name, ext);
                        if (_stricmp(tfd.cFileName, bg_name_only) == 0 ||
                            _stricmp(tfd.cFileName, bg_src_filename) == 0) {
                            is_active_bg = true;
                        }
                    }
                    bool is_converted_png = false;
                    const char *png_ext = strrchr(tfd.cFileName, '.');
                    if (png_ext && _stricmp(png_ext, ".png") == 0) {
                        char stem_buf[MAX_PATH];
                        size_t slen = (size_t)(png_ext - tfd.cFileName);
                        if (slen >= sizeof(stem_buf)) slen = sizeof(stem_buf) - 1;
                        memcpy(stem_buf, tfd.cFileName, slen);
                        stem_buf[slen] = '\0';
                        char fb_webp[MAX_PATH], fb_bmp[MAX_PATH];
                        snprintf(fb_webp, sizeof(fb_webp), "%s\\%s.webp", src_canvas_dir, stem_buf);
                        snprintf(fb_bmp, sizeof(fb_bmp), "%s\\%s.bmp", src_canvas_dir, stem_buf);
                        if (GetFileAttributesA(fb_webp) != INVALID_FILE_ATTRIBUTES ||
                            GetFileAttributesA(fb_bmp) != INVALID_FILE_ATTRIBUTES) {
                            is_converted_png = true;
                        }
                    }
                    if (!is_active_dat && !is_active_bg && !is_converted_png &&
                        GetFileAttributesA(src_check) == INVALID_FILE_ATTRIBUTES) {
                        char to_del[MAX_PATH];
                        snprintf(to_del, sizeof(to_del), "%s\\%s", target_zuma_dir, tfd.cFileName);
                        DeleteFileA(to_del);
                    }
                }
            } while (FindNextFileA(htFind, &tfd));
            FindClose(htFind);
        }
    free(var_dats);
    }

    /* 11b. Generate levels/zupather_thumbnails/<canvas_name>.jpg & clear stale cached_thumbnails */
    char zpt_dir[MAX_PATH];
    snprintf(zpt_dir, sizeof(zpt_dir), "%s\\zupather_thumbnails", g_zuma_levels_dir);
    CreateDirectoryA(zpt_dir, NULL);

    char zpt_jpg[MAX_PATH];
    snprintf(zpt_jpg, sizeof(zpt_jpg), "%s\\%s.jpg", zpt_dir, canvas_name);
    delete_dir_level_thumbs("zupather_thumbnails", canvas_name);
    delete_dir_level_thumbs("cached_thumbnails", canvas_name);
    bool thumb_ok = render_exported_map_zupather_thumbnail(canvas_name, src_canvas_dir, curve_names, curve_count, zpt_jpg);

    free(cv_xml);

    /* 12. Refresh Zuma Deluxe Map List in Modal and Select Exported Map */
    populate_manage_zuma_levels(parent_hwnd);

    if (g_manage_dlg_data && g_manage_dlg_data->hwnd_list_zuma) {
        for (int i = 0; i < g_manage_dlg_data->zuma_level_count; ++i) {
            if (_stricmp(g_manage_dlg_data->zuma_levels[i].id, canvas_name) == 0) {
                SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_SETCURSEL, i, 0);
                g_manage_dlg_data->selected_zuma_idx = i;
                break;
            }
        }
    }

    /* 13. Present Formatted Completion Summary */
    char body[1024];
    snprintf(body, sizeof(body),
        "Canvas project '%s' was successfully exported to Zuma Deluxe!\n\n"
        "Target Directory:\n %s\\%s\n\n"
        "Export Summary:\n"
        "- Graphics: %s in levels.xml\n"
        "- Level Progression: %s (%s)\n"
        "- Curve Tracks: %d track(s) exported (.dat)%s\n"
        "- Background Image: %s\n"
        "- Overlay Assets: %d file(s) copied\n"
        "- Thumbnail: %s\n"
        "- XML Backup: levels.xml.bak created\n\n"
        "The map is now ready to play in Zuma Deluxe!",
        canvas_name,
        g_zuma_levels_dir, canvas_name,
        is_replace ? "Updated" : "Added",
        prog_id, level_difficulty_get_display_name(diff),
        curves_exported, (curves_failed > 0) ? " (some failed!)" : "",
        bg_status,
        overlays_copied,
        thumb_ok ? "Generated (zupather_thumbnails/<id>.jpg)" : "Skipped (engine fallback)");

    if (g_manage_dlg_data && g_manage_dlg_data->hwnd_dlg) {
        populate_manage_zuma_levels(g_manage_dlg_data->hwnd_dlg);
    }

    show_themed_notice_dialog(parent_hwnd, "Export to Maps - ZuPather", "Export Successful", body, 580, 420);
    return true;
}

/* ========================================================================= */
/* Manage Levels Context Menus, Rename Sub-Modals & List Subclasses         */
/* ========================================================================= */

static void notify_manage_levels_canvas_renamed(const char *new_name) {
    if (g_manage_dlg_data && g_manage_dlg_data->hwnd_dlg) {
        populate_manage_canvas_list(g_manage_dlg_data->hwnd_dlg);
        if (g_manage_dlg_data->hwnd_list_canvases && new_name && new_name[0]) {
            int found_idx = (int)SendMessageA(g_manage_dlg_data->hwnd_list_canvases, LB_FINDSTRINGEXACT, -1, (LPARAM)new_name);
            if (found_idx != LB_ERR) {
                SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETCURSEL, found_idx, 0);
                g_manage_dlg_data->selected_canvas_idx = found_idx;
            }
        }
    }
}

static bool rename_zuma_map_in_xml(const char *old_id, const char *new_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !old_id || !new_id) return false;

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    char bak_path[MAX_PATH];
    snprintf(bak_path, sizeof(bak_path), "%s\\levels.xml.bak", g_zuma_levels_dir);
    CopyFileA(xml_path, bak_path, FALSE);

    FILE *f = fopen(xml_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) { fclose(f); return false; }

    DynBuffer dyn;
    dyn_init(&dyn, sz + 8192);
    fread(dyn.data, 1, sz, f);
    fclose(f);
    dyn.data[sz] = '\0';
    dyn.len = sz;

    char old_id_attr[128], new_id_attr[128];
    snprintf(old_id_attr, sizeof(old_id_attr), "id=\"%s\"", old_id);
    snprintf(new_id_attr, sizeof(new_id_attr), "id=\"%s\"", new_id);

    char old_gfx_attr[128], new_gfx_attr[128];
    snprintf(old_gfx_attr, sizeof(old_gfx_attr), "graphics=\"%s\"", old_id);
    snprintf(new_gfx_attr, sizeof(new_gfx_attr), "graphics=\"%s\"", new_id);

    /* 1. In <Graphics ...>, update id="..." */
    const char *p = dyn.data;
    while ((p = strstr(p, "<Graphics")) != NULL) {
        const char *tag_end = strchr(p, '>');
        if (tag_end) {
            const char *attr_pos = strstr(p, old_id_attr);
            if (attr_pos && attr_pos < tag_end) {
                size_t off = attr_pos - dyn.data;
                dyn_replace_range(&dyn, off, off + strlen(old_id_attr), new_id_attr);
                p = dyn.data + off + strlen(new_id_attr);
                continue;
            }
        }
        p += 9;
    }

    /* 2. In <Level ...>, update id="..." and graphics="..." */
    p = dyn.data;
    while ((p = strstr(p, "<Level")) != NULL) {
        char next_c = p[6];
        if (next_c == ' ' || next_c == '\t' || next_c == '\r' || next_c == '\n') {
            const char *tag_end = strchr(p, '>');
            if (tag_end) {
                const char *attr_pos = strstr(p, old_id_attr);
                if (attr_pos && attr_pos < tag_end) {
                    size_t off = attr_pos - dyn.data;
                    dyn_replace_range(&dyn, off, off + strlen(old_id_attr), new_id_attr);
                    p = dyn.data + off + strlen(new_id_attr);
                    tag_end = strchr(p, '>');
                }
                if (tag_end) {
                    const char *gfx_pos = strstr(p, old_gfx_attr);
                    if (gfx_pos && gfx_pos < tag_end) {
                        size_t off = gfx_pos - dyn.data;
                        dyn_replace_range(&dyn, off, off + strlen(old_gfx_attr), new_gfx_attr);
                        p = dyn.data + off + strlen(new_gfx_attr);
                        continue;
                    }
                }
            }
        }
        p += 6;
    }

    /* 3. In <Settings ...>, update id="..." */
    p = dyn.data;
    while ((p = strstr(p, "<Settings")) != NULL) {
        const char *tag_end = strchr(p, '>');
        if (tag_end) {
            const char *attr_pos = strstr(p, old_id_attr);
            if (attr_pos && attr_pos < tag_end) {
                size_t off = attr_pos - dyn.data;
                dyn_replace_range(&dyn, off, off + strlen(old_id_attr), new_id_attr);
                p = dyn.data + off + strlen(new_id_attr);
                continue;
            }
        }
        p += 9;
    }

    /* Write updated levels.xml safely */
    char tmp_path[MAX_PATH];
    snprintf(tmp_path, sizeof(tmp_path), "%s\\levels.xml.tmp", g_zuma_levels_dir);
    FILE *fw = fopen(tmp_path, "wb");
    if (!fw) {
        dyn_free(&dyn);
        return false;
    }
    fwrite(dyn.data, 1, dyn.len, fw);
    fclose(fw);
    dyn_free(&dyn);

    if (!MoveFileExA(tmp_path, xml_path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(xml_path);
        MoveFileA(tmp_path, xml_path);
    }
    return true;
}

static bool delete_zuma_map_from_xml(const char *level_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !level_id || !level_id[0]) return false;

    char xml_path[MAX_PATH];
    snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);

    char bak_path[MAX_PATH];
    snprintf(bak_path, sizeof(bak_path), "%s\\levels.xml.bak", g_zuma_levels_dir);
    CopyFileA(xml_path, bak_path, FALSE);

    FILE *f = fopen(xml_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) { fclose(f); return false; }

    DynBuffer dyn;
    dyn_init(&dyn, sz + 1024);
    fread(dyn.data, 1, sz, f);
    fclose(f);
    dyn.data[sz] = '\0';
    dyn.len = sz;

    char id_attr[128], gfx_attr[128];
    snprintf(id_attr, sizeof(id_attr), "id=\"%s\"", level_id);
    snprintf(gfx_attr, sizeof(gfx_attr), "graphics=\"%s\"", level_id);

    /* 1. Remove <Graphics ... id="level_id" ...> ... </Graphics> */
    const char *p = dyn.data;
    while ((p = strstr(p, "<Graphics")) != NULL) {
        const char *tag_end = strchr(p, '>');
        if (tag_end) {
            const char *attr_pos = strstr(p, id_attr);
            if (attr_pos && attr_pos < tag_end) {
                const char *block_start = p;
                while (block_start > dyn.data && (*(block_start - 1) == ' ' || *(block_start - 1) == '\t')) block_start--;
                if (block_start > dyn.data && *(block_start - 1) == '\n') {
                    block_start--;
                    if (block_start > dyn.data && *(block_start - 1) == '\r') block_start--;
                }

                const char *block_end = NULL;
                if (*(tag_end - 1) == '/') {
                    block_end = tag_end + 1;
                } else {
                    const char *close_tag = strstr(tag_end, "</Graphics>");
                    if (close_tag) {
                        block_end = close_tag + strlen("</Graphics>");
                    } else {
                        block_end = tag_end + 1;
                    }
                }
                while (*block_end == '\r' || *block_end == '\n') block_end++;

                size_t s_off = block_start - dyn.data;
                size_t e_off = block_end - dyn.data;
                dyn_replace_range(&dyn, s_off, e_off, "");
                p = dyn.data + s_off;
                continue;
            }
        }
        p += 9;
    }

    /* 2. Remove <Level ... id="level_id" ...> or graphics="level_id" */
    p = dyn.data;
    while ((p = strstr(p, "<Level")) != NULL) {
        char next_c = p[6];
        if (next_c == ' ' || next_c == '\t' || next_c == '\r' || next_c == '\n') {
            const char *tag_end = strchr(p, '>');
            if (tag_end) {
                const char *id_pos = strstr(p, id_attr);
                const char *gfx_pos = strstr(p, gfx_attr);
                if ((id_pos && id_pos < tag_end) || (gfx_pos && gfx_pos < tag_end)) {
                    const char *block_start = p;
                    while (block_start > dyn.data && (*(block_start - 1) == ' ' || *(block_start - 1) == '\t')) block_start--;
                    if (block_start > dyn.data && *(block_start - 1) == '\n') {
                        block_start--;
                        if (block_start > dyn.data && *(block_start - 1) == '\r') block_start--;
                    }

                    const char *block_end = NULL;
                    if (*(tag_end - 1) == '/') {
                        block_end = tag_end + 1;
                    } else {
                        const char *close_tag = strstr(tag_end, "</Level>");
                        if (close_tag) {
                            block_end = close_tag + strlen("</Level>");
                        } else {
                            block_end = tag_end + 1;
                        }
                    }
                    while (*block_end == '\r' || *block_end == '\n') block_end++;

                    size_t s_off = block_start - dyn.data;
                    size_t e_off = block_end - dyn.data;
                    dyn_replace_range(&dyn, s_off, e_off, "");
                    p = dyn.data + s_off;
                    continue;
                }
            }
        }
        p += 6;
    }

    /* Write updated levels.xml safely */
    char tmp_path[MAX_PATH];
    snprintf(tmp_path, sizeof(tmp_path), "%s\\levels.xml.tmp", g_zuma_levels_dir);
    FILE *fw = fopen(tmp_path, "wb");
    if (!fw) {
        dyn_free(&dyn);
        return false;
    }
    fwrite(dyn.data, 1, dyn.len, fw);
    fclose(fw);
    dyn_free(&dyn);

    if (!MoveFileExA(tmp_path, xml_path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(xml_path);
        MoveFileA(tmp_path, xml_path);
    }
    return true;
}

static void handle_delete_zuma_map(HWND parent_hwnd, const char *level_id) {
    if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0' || !level_id || !level_id[0]) return;

    /* Guard: original map is 100% protected from deletion */
    char xml_path_chk[MAX_PATH];
    snprintf(xml_path_chk, sizeof(xml_path_chk), "%s\\levels.xml", g_zuma_levels_dir);
    FILE *fx_chk = fopen(xml_path_chk, "rb");
    if (fx_chk) {
        fseek(fx_chk, 0, SEEK_END);
        long sz = ftell(fx_chk);
        fseek(fx_chk, 0, SEEK_SET);
        if (sz > 0 && sz < 16*1024*1024) {
            char *buf = (char *)malloc(sz + 1);
            if (buf) {
                fread(buf, 1, sz, fx_chk);
                buf[sz] = '\0';
                if (is_id_in_stage_progression(buf, level_id)) {
                    free(buf);
                    fclose(fx_chk);
                    show_original_map_protected_dialog(parent_hwnd, level_id, NULL);
                    return;
                }
                free(buf);
            }
        }
        fclose(fx_chk);
    }

    char header[128];
    snprintf(header, sizeof(header), "Delete Map '%s' from Zuma Deluxe?", level_id);
    char body[600];
    snprintf(body, sizeof(body),
        "Are you sure you want to delete Zuma Deluxe map '%s'?\n\n"
        "This action will:\n"
        "- Delete folder: %s\\%s\n"
        "- Remove associated <Graphics> and <Level> definitions from levels.xml\n\n"
        "A backup file (levels.xml.bak) will be created automatically.\n\n"
        "This action cannot be undone.",
        level_id, g_zuma_levels_dir, level_id);

    if (!show_themed_confirm_dialog(parent_hwnd, "Confirm Zuma Map Deletion - ZuPather", header, body, true)) {
        return;
    }

    /* 1. Clean from levels.xml */
    delete_zuma_map_from_xml(level_id);

    /* 2. Delete folder levels\<level_id> */
    char folder_path[MAX_PATH];
    snprintf(folder_path, sizeof(folder_path), "%s\\%s", g_zuma_levels_dir, level_id);

    char double_null_path[MAX_PATH + 2];
    memset(double_null_path, 0, sizeof(double_null_path));
    strncpy(double_null_path, folder_path, MAX_PATH);

    SHFILEOPSTRUCTA sfop;
    memset(&sfop, 0, sizeof(sfop));
    sfop.hwnd = parent_hwnd;
    sfop.wFunc = FO_DELETE;
    sfop.pFrom = double_null_path;
    sfop.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationA(&sfop);

    /* 2b. Clean up level thumbnails in zupather_thumbnails & cached_thumbnails */
    delete_dir_level_thumbs("zupather_thumbnails", level_id);
    delete_dir_level_thumbs("cached_thumbnails", level_id);

    /* 3. Refresh Zuma maps list */
    populate_manage_zuma_levels(parent_hwnd);

    char succ_msg[512];
    snprintf(succ_msg, sizeof(succ_msg),
        "Zuma map '%s' was successfully deleted from Zuma Deluxe.\n\n"
        "The level folder and corresponding XML nodes have been cleaned up.",
        level_id);
    show_themed_notice_dialog(parent_hwnd, "Map Deleted - ZuPather", "Deletion Successful", succ_msg, 500, 260);
}

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_parent;
    HWND hwnd_edit;
    HWND hwnd_btn_ok;
    HWND hwnd_btn_cancel;
    char old_id[64];
    bool is_done;
} RenameZumaMapDlgData;

static LRESULT CALLBACK RenameZumaMapModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    RenameZumaMapDlgData *data = (RenameZumaMapDlgData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (RenameZumaMapDlgData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);

            RECT rc_c;
            GetClientRect(hwnd, &rc_c);
            ZupatherClayRenameLayout clay;
            zupather_clay_layout_rename_dialog(rc_c.right > 0 ? rc_c.right : 460, true, false, true, 115, 75, 32, &clay);

            HINSTANCE hinst = GetModuleHandle(NULL);
            data->hwnd_edit = CreateWindowExA(
                WS_EX_CLIENTEDGE, "EDIT", data->old_id,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                clay.rc_edit1.left, clay.rc_edit1.top,
                clay.rc_edit1.right - clay.rc_edit1.left,
                clay.rc_edit1.bottom - clay.rc_edit1.top,
                hwnd, (HMENU)ID_RENAME_ZUMA_EDIT_ID, hinst, NULL
            );
            SendMessage(data->hwnd_edit, WM_SETFONT, (WPARAM)(g_font_mono_bold ? g_font_mono_bold : g_font_primary_regular), TRUE);
            SendMessage(data->hwnd_edit, EM_SETSEL, 0, -1);
            g_orig_canvas_name_proc = (WNDPROC)SetWindowLongPtrA(
                data->hwnd_edit, GWLP_WNDPROC, (LONG_PTR)CanvasNameEditSubclassProc
            );

            data->hwnd_btn_ok = CreateWindowA(
                "BUTTON", "Rename Map", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_DEFPUSHBUTTON,
                clay.rc_btn_ok.left, clay.rc_btn_ok.top,
                clay.rc_btn_ok.right - clay.rc_btn_ok.left,
                clay.rc_btn_ok.bottom - clay.rc_btn_ok.top,
                hwnd, (HMENU)ID_RENAME_ZUMA_BTN_OK, hinst, NULL
            );

            data->hwnd_btn_cancel = CreateWindowA(
                "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
                clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
                clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
                hwnd, (HMENU)ID_RENAME_ZUMA_BTN_CANCEL, hinst, NULL
            );
            SetFocus(data->hwnd_edit);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, bg_br);
            DeleteObject(bg_br);

            HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            HBRUSH old_null_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, rc.right, rc.bottom);
            SelectObject(hdc, old_null_br);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            ZupatherClayRenameLayout clay;
            zupather_clay_layout_rename_dialog(rc.right, true, false, true, 115, 75, 32, &clay);

            SetBkMode(hdc, TRANSPARENT);

            /* Title & Subtitle */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);
            DrawTextA(hdc, "Rename Zuma Deluxe Map", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            SelectObject(hdc, g_font_primary_regular);
            SetTextColor(hdc, th->text_secondary);
            DrawTextA(hdc, "Rename map ID in levels.xml and level folder in Zuma Deluxe", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* Current ID label & value */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_dim);
            DrawTextA(hdc, "Current Map ID:", -1, &clay.rc_cur_id_lbl, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            SelectObject(hdc, g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold);
            SetTextColor(hdc, (g_current_theme == THEME_DARK) ? RGB(255, 175, 55) : RGB(215, 110, 10));
            DrawTextA(hdc, data ? data->old_id : "", -1, &clay.rc_cur_id_val, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* New ID label */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);
            DrawTextA(hdc, "New Map ID (lowercase [a-z]):", -1, &clay.rc_lbl1, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* Note */
            SelectObject(hdc, g_font_primary_regular);
            SetTextColor(hdc, th->text_dim);
            DrawTextA(hdc, "Note: Only the folder name and ID in levels.xml will be updated.\nAll background graphics, curve tracks, and assets remain unchanged.", -1, &clay.rc_note, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc_ctl = (HDC)wParam;
            COLORREF edit_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
            SetTextColor(hdc_ctl, th->text_primary);
            SetBkColor(hdc_ctl, edit_bg);
            static HBRUSH s_edit_br_light = NULL;
            static HBRUSH s_edit_br_dark = NULL;
            if (!s_edit_br_light) s_edit_br_light = CreateSolidBrush(RGB(255, 255, 255));
            if (!s_edit_br_dark)  s_edit_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
            return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_br_dark : s_edit_br_light);
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_ok = (dis->CtlID == ID_RENAME_ZUMA_BTN_OK);

                COLORREF bg_color = is_ok ? (is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue)
                                          : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_ok ? th->text_accent_blue : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_ok ? ((g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255)) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_ok ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!data) break;

            if (cmd == ID_RENAME_ZUMA_BTN_OK) {
                char raw_id[128] = {0};
                GetWindowTextA(data->hwnd_edit, raw_id, sizeof(raw_id));

                char *s = raw_id;
                while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
                char *e = s + strlen(s);
                while (e > s && (*(e - 1) == ' ' || *(e - 1) == '\t' || *(e - 1) == '\r' || *(e - 1) == '\n')) e--;
                *e = '\0';

                if (*s == '\0') {
                    show_themed_notice_dialog(hwnd, "Invalid ID", "Map ID Cannot Be Empty",
                        "Please enter a new ID for this Zuma Deluxe map.", 460, 240);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                if (is_forbidden_zuma_level_id(s)) {
                    show_reserved_level_id_warning(hwnd, data->hwnd_edit, s);
                    return 0;
                }

                if (!is_valid_zuma_level_id(s)) {
                    show_themed_notice_dialog(hwnd, "Invalid Zuma ID", "Invalid Zuma ID Format",
                        "Map ID must start with a lowercase letter [a-z], maximum 32 characters, and contain only lowercase letters [a-z], digits [0-9], underscores (_), or hyphens (-).", 540, 260);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                if (_stricmp(s, data->old_id) == 0) {
                    data->is_done = true;
                    DestroyWindow(hwnd);
                    return 0;
                }

                /* Check folder existence */
                char target_folder[MAX_PATH];
                snprintf(target_folder, sizeof(target_folder), "%s\\%s", g_zuma_levels_dir, s);
                if (GetFileAttributesA(target_folder) != INVALID_FILE_ATTRIBUTES) {
                    show_themed_notice_dialog(hwnd, "Folder Exists", "Level Folder Already Exists",
                        "A level folder with that name already exists in your Zuma Deluxe directory. Please choose a different ID.", 520, 240);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                /* Check in levels.xml */
                char xml_path[MAX_PATH];
                snprintf(xml_path, sizeof(xml_path), "%s\\levels.xml", g_zuma_levels_dir);
                FILE *fx = fopen(xml_path, "rb");
                if (fx) {
                    fseek(fx, 0, SEEK_END);
                    long sz = ftell(fx);
                    fseek(fx, 0, SEEK_SET);
                    if (sz > 0 && sz < 16*1024*1024) {
                        char *buf = (char *)malloc(sz + 1);
                        if (buf) {
                            fread(buf, 1, sz, fx);
                            buf[sz] = '\0';
                            if (is_id_in_stage_progression(buf, s)) {
                                free(buf);
                                fclose(fx);
                                MessageBeep(MB_ICONWARNING);
                                show_edit_warning_popup(
                                    data->hwnd_edit,
                                    "Original Zuma Deluxe Map Protected",
                                    "Target ID is an official original Zuma Deluxe map registered in StageProgression.",
                                    "Renaming any level to match an official Zuma Deluxe map ID",
                                    "Custom unique identifiers not reserved by Zuma Deluxe core stages",
                                    "Vanilla Zuma Deluxe maps cannot be altered by ZuPather to prevent crashes and broken game stages."
                                );
                                SetFocus(data->hwnd_edit);
                                return 0;
                            }
                            if (find_zuma_graphics_node(buf, s, NULL, 0)) {
                                free(buf);
                                fclose(fx);
                                show_themed_notice_dialog(hwnd, "ID Conflicted", "Map ID Already in Use",
                                    "That ID is already registered in levels.xml. Please choose a different ID.", 520, 240);
                                SetFocus(data->hwnd_edit);
                                return 0;
                            }
                            free(buf);
                        }
                    }
                    fclose(fx);
                }

                /* Perform Folder Rename */
                char old_folder[MAX_PATH];
                snprintf(old_folder, sizeof(old_folder), "%s\\%s", g_zuma_levels_dir, data->old_id);
                if (!MoveFileA(old_folder, target_folder)) {
                    show_themed_notice_dialog(hwnd, "Rename Failed", "Failed to Rename Folder",
                        "Failed to rename the Zuma Deluxe level folder. Make sure files are not in use by another program.", 540, 240);
                    return 0;
                }

                /* Update levels.xml & thumbnails */
                rename_zuma_map_in_xml(data->old_id, s);
                rename_dir_level_thumbs("zupather_thumbnails", data->old_id, s);
                rename_dir_level_thumbs("cached_thumbnails", data->old_id, s);

                /* Refresh parent list */
                HWND parent_dlg = data->hwnd_parent;
                populate_manage_zuma_levels(parent_dlg);
                if (g_manage_dlg_data && g_manage_dlg_data->hwnd_list_zuma) {
                    int found_idx = (int)SendMessageA(g_manage_dlg_data->hwnd_list_zuma, LB_FINDSTRINGEXACT, -1, (LPARAM)s);
                    if (found_idx != LB_ERR) {
                        SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_SETCURSEL, found_idx, 0);
                        g_manage_dlg_data->selected_zuma_idx = found_idx;
                    }
                }

                char succ_msg[512];
                snprintf(succ_msg, sizeof(succ_msg),
                    "Zuma map '%s' was successfully renamed to '%s'!\n\n"
                    "The folder name and ID in levels.xml have been updated. All curve tracks and graphics assets remain untouched.",
                    data->old_id, s);

                data->is_done = true;
                DestroyWindow(hwnd);
                show_themed_notice_dialog(parent_dlg, "Rename Successful - ZuPather", "Map Rename Successful", succ_msg, 540, 260);
                return 0;
            } else if (cmd == ID_RENAME_ZUMA_BTN_CANCEL) {
                hide_edit_warning_popup();
                data->is_done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            hide_edit_warning_popup();
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            hide_edit_warning_popup();
            if (data) data->is_done = true;
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void show_rename_zuma_map_dialog(HWND parent_hwnd, const char *old_id) {
    if (!old_id || old_id[0] == '\0') return;

    /* Guard: original map is 100% protected from renaming */
    char xml_path_chk[MAX_PATH];
    snprintf(xml_path_chk, sizeof(xml_path_chk), "%s\\levels.xml", g_zuma_levels_dir);
    FILE *fx_chk = fopen(xml_path_chk, "rb");
    if (fx_chk) {
        fseek(fx_chk, 0, SEEK_END);
        long sz = ftell(fx_chk);
        fseek(fx_chk, 0, SEEK_SET);
        if (sz > 0 && sz < 16*1024*1024) {
            char *buf = (char *)malloc(sz + 1);
            if (buf) {
                fread(buf, 1, sz, fx_chk);
                buf[sz] = '\0';
                if (is_id_in_stage_progression(buf, old_id)) {
                    free(buf);
                    fclose(fx_chk);
                    show_original_map_protected_dialog(parent_hwnd, old_id, NULL);
                    return;
                }
                free(buf);
            }
        }
        fclose(fx_chk);
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_registered = false;
    if (!s_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = RenameZumaMapModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherRenameZumaModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_registered = true;
    }

    ZupatherClayRenameLayout clay;
    zupather_clay_layout_rename_dialog(460, true, false, true, 115, 75, 32, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_p;
    GetWindowRect(parent_hwnd, &rc_p);
    int cx = rc_p.left + ((rc_p.right - rc_p.left) - dlg_w) / 2;
    int cy = rc_p.top + ((rc_p.bottom - rc_p.top) - dlg_h) / 2;

    RenameZumaMapDlgData data;
    memset(&data, 0, sizeof(data));
    data.hwnd_parent = parent_hwnd;
    strncpy(data.old_id, old_id, sizeof(data.old_id) - 1);

    HWND prev_modal = g_active_modal_dlg;
    BOOL was_enabled = IsWindowEnabled(parent_hwnd);
    if (was_enabled) EnableWindow(parent_hwnd, FALSE);

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherRenameZumaModal", "Rename Zuma Deluxe Map",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            data.is_done = true;
            DestroyWindow(hwnd_dlg);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (was_enabled) EnableWindow(parent_hwnd, TRUE);
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
}

/* ============================================================================
 * Rename Canvas Export Dialog
 * ============================================================================ */
typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_parent;
    HWND hwnd_edit;
    HWND hwnd_btn_ok;
    HWND hwnd_btn_cancel;
    char old_canvas_name[64];
    bool is_done;
} RenameCanvasExportDlgData;

static LRESULT CALLBACK RenameCanvasExportModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    RenameCanvasExportDlgData *data = (RenameCanvasExportDlgData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (RenameCanvasExportDlgData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);

            char def_name[64];
            snprintf(def_name, sizeof(def_name), "%s_custom", data->old_canvas_name);

            RECT rc_c;
            GetClientRect(hwnd, &rc_c);
            ZupatherClayRenameLayout clay;
            zupather_clay_layout_rename_dialog(rc_c.right > 0 ? rc_c.right : 480, false, false, true, 130, 70, 32, &clay);

            HINSTANCE hinst = GetModuleHandle(NULL);
            data->hwnd_edit = CreateWindowExA(
                WS_EX_CLIENTEDGE, "EDIT", def_name,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                clay.rc_edit1.left, clay.rc_edit1.top,
                clay.rc_edit1.right - clay.rc_edit1.left,
                clay.rc_edit1.bottom - clay.rc_edit1.top,
                hwnd, (HMENU)ID_RENAME_EXP_EDIT_NAME, hinst, NULL
            );
            SendMessage(data->hwnd_edit, WM_SETFONT, (WPARAM)(g_font_mono_bold ? g_font_mono_bold : g_font_primary_regular), TRUE);
            SendMessage(data->hwnd_edit, EM_SETSEL, 0, -1);
            g_orig_canvas_name_proc = (WNDPROC)SetWindowLongPtrA(
                data->hwnd_edit, GWLP_WNDPROC, (LONG_PTR)CanvasNameEditSubclassProc
            );

            data->hwnd_btn_ok = CreateWindowA(
                "BUTTON", "Rename & Export", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_DEFPUSHBUTTON,
                clay.rc_btn_ok.left, clay.rc_btn_ok.top,
                clay.rc_btn_ok.right - clay.rc_btn_ok.left,
                clay.rc_btn_ok.bottom - clay.rc_btn_ok.top,
                hwnd, (HMENU)ID_RENAME_EXP_BTN_OK, hinst, NULL
            );

            data->hwnd_btn_cancel = CreateWindowA(
                "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                clay.rc_btn_cancel.left, clay.rc_btn_cancel.top,
                clay.rc_btn_cancel.right - clay.rc_btn_cancel.left,
                clay.rc_btn_cancel.bottom - clay.rc_btn_cancel.top,
                hwnd, (HMENU)ID_RENAME_EXP_BTN_CANCEL, hinst, NULL
            );
            SetFocus(data->hwnd_edit);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, bg_br);
            DeleteObject(bg_br);

            HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            HBRUSH old_null_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, 0, 0, rc.right, rc.bottom);
            SelectObject(hdc, old_null_br);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            ZupatherClayRenameLayout clay;
            zupather_clay_layout_rename_dialog(rc.right, false, false, true, 130, 70, 32, &clay);

            SetBkMode(hdc, TRANSPARENT);

            /* Title & Subtitle */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);
            DrawTextA(hdc, "Rename Canvas Project & Export", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            SelectObject(hdc, g_font_primary_regular);
            SetTextColor(hdc, (g_current_theme == THEME_DARK) ? RGB(245, 175, 45) : RGB(195, 105, 0));
            char sub_txt[256];
            snprintf(sub_txt, sizeof(sub_txt), "'%s' is an official Zuma Deluxe map name and is protected.", data ? data->old_canvas_name : "");
            DrawTextA(hdc, sub_txt, -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* Label */
            SelectObject(hdc, g_font_primary_bold);
            SetTextColor(hdc, th->text_primary);
            DrawTextA(hdc, "New Canvas Name (lowercase [a-z]):", -1, &clay.rc_lbl1, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* Note */
            SelectObject(hdc, g_font_primary_regular);
            SetTextColor(hdc, th->text_dim);
            DrawTextA(hdc, "The canvas project folder in ./canvas/ will be renamed first,\nthen ZuPather will automatically export this project to Zuma Deluxe.", -1, &clay.rc_note, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc_ctl = (HDC)wParam;
            COLORREF edit_bg = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
            SetTextColor(hdc_ctl, th->text_primary);
            SetBkColor(hdc_ctl, edit_bg);
            static HBRUSH s_edit_br_light = NULL;
            static HBRUSH s_edit_br_dark = NULL;
            if (!s_edit_br_light) s_edit_br_light = CreateSolidBrush(RGB(255, 255, 255));
            if (!s_edit_br_dark)  s_edit_br_dark  = CreateSolidBrush(RGB(36, 40, 48));
            return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_br_dark : s_edit_br_light);
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_ok = (dis->CtlID == ID_RENAME_EXP_BTN_OK);

                COLORREF bg_color = is_ok ? (is_pressed ? RGB(20, 105, 55) : RGB(35, 140, 75))
                                          : (is_pressed ? th->btn_bg_pressed : th->btn_bg);
                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                COLORREF border_col = is_ok ? RGB(35, 140, 75) : th->btn_border;
                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                COLORREF text_col = is_ok ? RGB(255, 255, 255) : th->btn_text;
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, is_ok ? g_font_primary_bold : g_font_primary_regular);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!data) break;

            if (cmd == ID_RENAME_EXP_BTN_OK) {
                char raw_name[128] = {0};
                GetWindowTextA(data->hwnd_edit, raw_name, sizeof(raw_name));

                char *s = raw_name;
                while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
                char *e = s + strlen(s);
                while (e > s && (*(e - 1) == ' ' || *(e - 1) == '\t' || *(e - 1) == '\r' || *(e - 1) == '\n')) e--;
                *e = '\0';

                if (*s == '\0') {
                    show_themed_notice_dialog(hwnd, "Invalid Name", "Canvas Name Cannot Be Empty",
                        "Please enter a new name for this canvas project.", 460, 240);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                if (is_forbidden_zuma_level_id(s)) {
                    show_reserved_level_id_warning(hwnd, data->hwnd_edit, s);
                    return 0;
                }

                if (!is_valid_zuma_level_id(s)) {
                    show_themed_notice_dialog(hwnd, "Invalid Zuma ID", "Invalid Canvas Name Format",
                        "Canvas name must start with a lowercase letter [a-z], maximum 32 characters, and contain only lowercase letters [a-z], digits [0-9], underscores (_), or hyphens (-).", 540, 260);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                /* Check if it's an original Zuma map */
                char zuma_xml[MAX_PATH];
                snprintf(zuma_xml, sizeof(zuma_xml), "%s\\levels.xml", g_zuma_levels_dir);
                FILE *fx = fopen(zuma_xml, "rb");
                if (fx) {
                    fseek(fx, 0, SEEK_END);
                    long sz = ftell(fx);
                    fseek(fx, 0, SEEK_SET);
                    if (sz > 0 && sz < 16*1024*1024) {
                        char *buf = (char *)malloc(sz + 1);
                        if (buf) {
                            fread(buf, 1, sz, fx);
                            buf[sz] = '\0';
                            if (is_id_in_stage_progression(buf, s)) {
                                free(buf);
                                fclose(fx);
                                MessageBeep(MB_ICONWARNING);
                                show_edit_warning_popup(
                                    data->hwnd_edit,
                                    "Original Zuma Deluxe Map Protected",
                                    "Target ID is an official original Zuma Deluxe map registered in StageProgression.",
                                    "Exporting with an official Zuma Deluxe map ID",
                                    "Custom unique identifiers not reserved by Zuma Deluxe core stages",
                                    "Vanilla Zuma Deluxe maps cannot be altered by ZuPather to prevent crashes and broken game stages."
                                );
                                SetFocus(data->hwnd_edit);
                                return 0;
                            }
                            free(buf);
                        }
                    }
                    fclose(fx);
                }

                /* Check if folder canvas/<new_name> already exists */
                char base_canvas_dir[MAX_PATH];
                get_canvas_base_directory(base_canvas_dir, sizeof(base_canvas_dir));

                char new_canvas_folder[MAX_PATH];
                snprintf(new_canvas_folder, sizeof(new_canvas_folder), "%s\\%s", base_canvas_dir, s);
                if (GetFileAttributesA(new_canvas_folder) != INVALID_FILE_ATTRIBUTES) {
                    show_themed_notice_dialog(hwnd, "Canvas Exists", "Canvas Folder Already Exists",
                        "A canvas folder with that name already exists in your ./canvas/ directory. Please choose a different name.", 520, 240);
                    SetFocus(data->hwnd_edit);
                    return 0;
                }

                /* Perform Canvas Rename on disk */
                char old_canvas_folder[MAX_PATH];
                snprintf(old_canvas_folder, sizeof(old_canvas_folder), "%s\\%s", base_canvas_dir, data->old_canvas_name);

                if (!MoveFileA(old_canvas_folder, new_canvas_folder)) {
                    show_themed_notice_dialog(hwnd, "Rename Failed", "Failed to Rename Canvas",
                        "Failed to rename canvas folder. Make sure files are not in use by another program.", 500, 240);
                    return 0;
                }

                /* Rename internal files */
                char search_spec[MAX_PATH];
                snprintf(search_spec, sizeof(search_spec), "%s\\*.*", new_canvas_folder);
                WIN32_FIND_DATAA fd;
                HANDLE hFind = FindFirstFileA(search_spec, &fd);
                if (hFind != INVALID_HANDLE_VALUE) {
                    size_t old_len = strlen(data->old_canvas_name);
                    do {
                        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                            if (strncmp(fd.cFileName, data->old_canvas_name, old_len) == 0) {
                                char next_ch = fd.cFileName[old_len];
                                if (next_ch == '.' || next_ch == '-') {
                                    const char *suffix = fd.cFileName + old_len;
                                    char new_fn[MAX_PATH], old_fp[MAX_PATH], new_fp[MAX_PATH];
                                    snprintf(new_fn, sizeof(new_fn), "%s%s", s, suffix);
                                    snprintf(old_fp, sizeof(old_fp), "%s\\%s", new_canvas_folder, fd.cFileName);
                                    snprintf(new_fp, sizeof(new_fp), "%s\\%s", new_canvas_folder, new_fn);
                                    MoveFileA(old_fp, new_fp);
                                }
                            }
                        }
                    } while (FindNextFileA(hFind, &fd));
                    FindClose(hFind);
                }

                /* Update settings.xml */
                char set_xml_path[MAX_PATH];
                snprintf(set_xml_path, sizeof(set_xml_path), "%s\\settings.xml", new_canvas_folder);
                FILE *f_st = fopen(set_xml_path, "rb");
                if (f_st) {
                    fseek(f_st, 0, SEEK_END);
                    long s_sz = ftell(f_st);
                    fseek(f_st, 0, SEEK_SET);
                    if (s_sz > 0 && s_sz < 4*1024*1024) {
                        char *s_buf = (char *)malloc(s_sz + 1);
                        if (s_buf) {
                            fread(s_buf, 1, s_sz, f_st);
                            s_buf[s_sz] = '\0';
                            fclose(f_st);
                            f_st = NULL;

                            char *proc_xml = replace_string_all(s_buf, data->old_canvas_name, s);
                            free(s_buf);
                            if (proc_xml) {
                                FILE *fw = fopen(set_xml_path, "wb");
                                if (fw) {
                                    fwrite(proc_xml, 1, strlen(proc_xml), fw);
                                    fclose(fw);
                                }
                                free(proc_xml);
                            }
                        }
                    }
                    if (f_st) fclose(f_st);
                }

                /* If active canvas is loaded in workspace, update in-memory state */
                if (g_has_canvas && (_stricmp(g_canvas_name, data->old_canvas_name) == 0 || _stricmp(g_canvas_folder, old_canvas_folder) == 0)) {
                    strncpy(g_canvas_name, s, sizeof(g_canvas_name) - 1);
                    strncpy(g_canvas_folder, new_canvas_folder, sizeof(g_canvas_folder) - 1);
                    char win_title[256];
                    snprintf(win_title, sizeof(win_title), "%s - ZuPather [Zuma Path Editor]", s);
                    SetWindowTextA(g_hwnd_main, win_title);
                    update_status_bar();
                    InvalidateRect(g_hwnd_main, NULL, FALSE);
                }

                /* Refresh canvas list in Map Manager */
                HWND parent_dlg = data->hwnd_parent;
                populate_manage_canvas_list(parent_dlg);
                if (g_manage_dlg_data && g_manage_dlg_data->hwnd_list_canvases) {
                    int found_idx = (int)SendMessageA(g_manage_dlg_data->hwnd_list_canvases, LB_FINDSTRINGEXACT, -1, (LPARAM)s);
                    if (found_idx != LB_ERR) {
                        SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETCURSEL, found_idx, 0);
                        g_manage_dlg_data->selected_canvas_idx = found_idx;
                    }
                }

                char newly_named_canvas[64];
                strncpy(newly_named_canvas, s, sizeof(newly_named_canvas) - 1);
                newly_named_canvas[sizeof(newly_named_canvas) - 1] = '\0';

                data->is_done = true;
                DestroyWindow(hwnd);

                /* Now automatically proceed to export under the new name! */
                export_canvas_to_zuma_map(parent_dlg, newly_named_canvas);
                return 0;
            } else if (cmd == ID_RENAME_EXP_BTN_CANCEL) {
                hide_edit_warning_popup();
                data->is_done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            hide_edit_warning_popup();
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            hide_edit_warning_popup();
            if (data) data->is_done = true;
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void show_rename_canvas_and_export_dialog(HWND parent_hwnd, const char *canvas_name) {
    if (!canvas_name || canvas_name[0] == '\0') return;

    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_registered = false;
    if (!s_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = RenameCanvasExportModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherRenameExportModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_registered = true;
    }

    ZupatherClayRenameLayout clay;
    zupather_clay_layout_rename_dialog(480, false, false, true, 130, 70, 32, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_p;
    GetWindowRect(parent_hwnd, &rc_p);
    int cx = rc_p.left + ((rc_p.right - rc_p.left) - dlg_w) / 2;
    int cy = rc_p.top + ((rc_p.bottom - rc_p.top) - dlg_h) / 2;

    RenameCanvasExportDlgData data;
    memset(&data, 0, sizeof(data));
    data.hwnd_parent = parent_hwnd;
    strncpy(data.old_canvas_name, canvas_name, sizeof(data.old_canvas_name) - 1);

    HWND prev_modal = g_active_modal_dlg;
    BOOL was_enabled = IsWindowEnabled(parent_hwnd);
    if (was_enabled) EnableWindow(parent_hwnd, FALSE);

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherRenameExportModal", "Rename Canvas & Export",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;

    if (data.hwnd_edit) {
        show_edit_warning_popup(
            data.hwnd_edit,
            "Original Zuma Deluxe Map Protected",
            "Target level is an official original Zuma Deluxe map registered in StageProgression.",
            "Overwriting official Zuma Deluxe maps directly",
            "A new unique custom ID for your canvas project",
            "Vanilla Zuma Deluxe maps cannot be altered by ZuPather. Enter a new custom name to export."
        );
    }

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            data.is_done = true;
            DestroyWindow(hwnd_dlg);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (was_enabled) EnableWindow(parent_hwnd, TRUE);
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
}

static void show_zuma_map_context_menu(HWND parent_hwnd, int idx, int x, int y) {
    if (!g_manage_dlg_data || idx < 0 || idx >= g_manage_dlg_data->zuma_level_count) return;
    ZumaLevelEntry *ze = &g_manage_dlg_data->zuma_levels[idx];

    if (ze->type == ZUMA_MAP_ORIGINAL) {
        show_original_map_protected_popup_at_point(parent_hwnd, x, y, ze->id, ze->dispname);
        return;
    }

    HMENU hmenu = CreatePopupMenu();
    AppendMenuA(hmenu, MF_STRING, ID_ZUMA_CTX_RENAME, "Rename Zuma Map...");
    AppendMenuA(hmenu, MF_STRING, ID_ZUMA_CTX_DELETE, "Delete Zuma Map...");

    SetForegroundWindow(parent_hwnd);
    int cmd = TrackPopupMenu(hmenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, x, y, 0, parent_hwnd, NULL);
    DestroyMenu(hmenu);

    if (cmd == ID_ZUMA_CTX_RENAME) {
        show_rename_zuma_map_dialog(parent_hwnd, ze->id);
    } else if (cmd == ID_ZUMA_CTX_DELETE) {
        handle_delete_zuma_map(parent_hwnd, ze->id);
    }
}

static void show_canvas_list_context_menu(HWND parent_hwnd, int idx, int x, int y) {
    if (!g_manage_dlg_data || idx < 0 || idx >= g_manage_dlg_data->canvas_count) return;
    CanvasLevelEntry *ce = &g_manage_dlg_data->canvas_entries[idx];

    HMENU hmenu = CreatePopupMenu();
    AppendMenuA(hmenu, MF_STRING, ID_CANVAS_CTX_OPEN,   "Open Canvas");
    AppendMenuA(hmenu, MF_STRING, ID_CANVAS_CTX_RENAME, "Rename Canvas...");
    AppendMenuA(hmenu, MF_STRING, ID_CANVAS_CTX_DELETE, "Delete Canvas...");

    SetForegroundWindow(parent_hwnd);
    int cmd = TrackPopupMenu(hmenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, x, y, 0, parent_hwnd, NULL);
    DestroyMenu(hmenu);

    char base_dir[MAX_PATH];
    get_canvas_base_directory(base_dir, sizeof(base_dir));
    char folder_path[MAX_PATH];
    snprintf(folder_path, sizeof(folder_path), "%s\\%s", base_dir, ce->name);

    if (cmd == ID_CANVAS_CTX_OPEN) {
        DestroyWindow(parent_hwnd);
        show_opening_canvas_modal(g_hwnd_main, folder_path);
    } else if (cmd == ID_CANVAS_CTX_RENAME) {
        show_rename_canvas_dialog(parent_hwnd, ce->name, ce->title, folder_path, base_dir);
    } else if (cmd == ID_CANVAS_CTX_DELETE) {
        char header[128];
        snprintf(header, sizeof(header), "Permanently Delete '%s'?", ce->name);
        char body[512];
        snprintf(body, sizeof(body),
                 "Are you sure you want to permanently delete canvas '%s'?\n\n"
                 "This will delete the entire folder and all its files:\n%s\n\n"
                 "This action cannot be undone.",
                 ce->name, folder_path);

        if (show_themed_confirm_dialog(parent_hwnd, "Confirm Canvas Deletion", header, body, true)) {
            bool is_active_canvas = (g_has_canvas &&
                (_stricmp(g_canvas_name, ce->name) == 0 ||
                 _stricmp(g_canvas_folder, folder_path) == 0));

            if (is_active_canvas) {
                for (int p = 0; p < MAX_PATHS; ++p) {
                    bezier_path_free(&g_paths[p]);
                }
                g_path_count = 0;
                g_active_path_idx = -1;
                g_active_node_idx = -1;
                if (g_has_bg_image) {
                    image_free(&g_canvas_img);
                    g_has_bg_image = false;
                }
                g_canvas_name[0] = '\0';
                g_canvas_folder[0] = '\0';
                g_has_canvas = false;
                g_canvas_w = DEFAULT_CANVAS_WIDTH;
                g_canvas_h = DEFAULT_CANVAS_HEIGHT;
                g_has_frog = false;
                g_frog_gx = DEFAULT_CANVAS_WIDTH / 2;
                g_frog_gy = DEFAULT_CANVAS_HEIGHT / 2;
                g_treasure_point_count = 0;
                for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
                g_cutout_count = 0;
                for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
                g_sprite_count = 0;
                for (int i = 0; i < g_bg_alpha_count; ++i) free_bgalpha(&g_bg_alphas[i]);
                g_bg_alpha_count = 0;
                SetWindowTextA(g_hwnd_main, "ZuPather");
                update_status_bar();
                InvalidateRect(g_hwnd_main, NULL, FALSE);
            }

            char double_null_path[MAX_PATH + 2];
            memset(double_null_path, 0, sizeof(double_null_path));
            strncpy(double_null_path, folder_path, MAX_PATH);

            SHFILEOPSTRUCTA sfop;
            memset(&sfop, 0, sizeof(sfop));
            sfop.hwnd = parent_hwnd;
            sfop.wFunc = FO_DELETE;
            sfop.pFrom = double_null_path;
            sfop.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
            int res = SHFileOperationA(&sfop);

            if (res == 0 && !sfop.fAnyOperationsAborted) {
                populate_manage_canvas_list(parent_hwnd);
            } else {
                show_themed_notice_dialog(parent_hwnd, "Delete Failed", "Folder Deletion Error",
                    "Failed to delete canvas folder.\nMake sure the folder is not in use by another program.", 480, 250);
            }
        }
    }
}

static LRESULT CALLBACK ManageZumaListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_manage_dlg_data) return DefWindowProcA(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            int new_hover = (HIWORD(item) == 0 && (int)LOWORD(item) < g_manage_dlg_data->zuma_level_count)
                ? (int)LOWORD(item)
                : -1;
            if (new_hover != g_manage_dlg_data->hover_zuma_idx) {
                int old_hover = g_manage_dlg_data->hover_zuma_idx;
                g_manage_dlg_data->hover_zuma_idx = new_hover;
                zp_invalidate_listbox_item(hwnd, old_hover);
                zp_invalidate_listbox_item(hwnd, new_hover);
            }
            if (HIWORD(item) == 0) {
                int idx = LOWORD(item);
                if (idx != g_manage_dlg_data->last_hover_zuma_idx && idx >= 0 && idx < g_manage_dlg_data->zuma_level_count) {
                    g_manage_dlg_data->last_hover_zuma_idx = idx;
                    ZumaLevelEntry *ze = &g_manage_dlg_data->zuma_levels[idx];
                    const char *desc = "";
                    if (ze->type == ZUMA_MAP_ORIGINAL) {
                        desc = "Original Zuma Deluxe Map (Protected)\n"
                               "Official game map registered in StageProgression levels.xml.\n"
                               "Protected: cannot be renamed, modified, or deleted.";
                    } else if (ze->type == ZUMA_MAP_MISC) {
                        desc = "Zuma Misc Map (Unregistered)\n"
                               "Contains <Graphics> definition in levels.xml, but not in official StageProgression.\n"
                               "Right-click to Rename ID or Delete this map.";
                    } else if (ze->type == ZUMA_MAP_CUSTOM) {
                        desc = "ZuPather Custom Map\n"
                               "Custom level created and exported using ZuPather progression (zupath[n]-[diff]).\n"
                               "Right-click to Rename ID or Delete this map.";
                    }

                    if (g_manage_dlg_data->hwnd_tooltip) {
                        COLORREF tt_bg = (g_current_theme == THEME_DARK) ? RGB(26, 30, 38) : RGB(255, 255, 255);
                        COLORREF tt_fg = (g_current_theme == THEME_DARK) ? RGB(230, 235, 245) : RGB(30, 35, 45);
                        SendMessageA(g_manage_dlg_data->hwnd_tooltip, TTM_SETTIPBKCOLOR, (WPARAM)tt_bg, 0);
                        SendMessageA(g_manage_dlg_data->hwnd_tooltip, TTM_SETTIPTEXTCOLOR, (WPARAM)tt_fg, 0);

                        TOOLINFOA ti;
                        memset(&ti, 0, sizeof(ti));
                        ti.cbSize = sizeof(ti);
                        ti.hwnd = hwnd;
                        ti.uId = (UINT_PTR)hwnd;
                        ti.lpszText = (LPSTR)desc;
                        SendMessageA(g_manage_dlg_data->hwnd_tooltip, TTM_UPDATETIPTEXTA, 0, (LPARAM)&ti);
                    }
                }
            }
            TRACKMOUSEEVENT tme;
            memset(&tme, 0, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }

        case WM_LBUTTONDOWN:
            hide_edit_warning_popup();
            break;

        case WM_MOUSELEAVE:
            if (g_manage_dlg_data) {
                g_manage_dlg_data->last_hover_zuma_idx = -1;
                if (g_manage_dlg_data->hover_zuma_idx != -1) {
                    int old_hover = g_manage_dlg_data->hover_zuma_idx;
                    g_manage_dlg_data->hover_zuma_idx = -1;
                    zp_invalidate_listbox_item(hwnd, old_hover);
                }
            }
            break;

        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc ? g_manage_dlg_data->orig_zuma_list_proc : DefWindowProcA,
                                          hwnd, msg, wParam, lParam);
            if (msg == WM_SETFOCUS) g_ui_mapmgr_focused_pane = 0;
            InvalidateRect(hwnd, NULL, FALSE);
            if (GetParent(hwnd)) InvalidateRect(GetParent(hwnd), NULL, FALSE);
            return res;
        }

        case WM_VSCROLL:
        case WM_MOUSEWHEEL: {
            LRESULT res = CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc ? g_manage_dlg_data->orig_zuma_list_proc : DefWindowProcA,
                                          hwnd, msg, wParam, lParam);
            int top_z = (int)SendMessage(hwnd, LB_GETTOPINDEX, 0, 0);
            if (top_z != LB_ERR && top_z >= 0) g_ui_mapmgr_zuma_scroll = top_z;
            return res;
        }

        case WM_RBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            if (HIWORD(item) == 0) {
                int idx = LOWORD(item);
                if (idx >= 0 && idx < g_manage_dlg_data->zuma_level_count) {
                    SendMessage(hwnd, LB_SETCURSEL, idx, 0);
                    g_manage_dlg_data->selected_zuma_idx = idx;
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            if (HIWORD(item) == 0) {
                int idx = LOWORD(item);
                if (idx >= 0 && idx < g_manage_dlg_data->zuma_level_count) {
                    SendMessage(hwnd, LB_SETCURSEL, idx, 0);
                    g_manage_dlg_data->selected_zuma_idx = idx;
                    POINT screen_pt = pt;
                    ClientToScreen(hwnd, &screen_pt);
                    show_zuma_map_context_menu(GetParent(hwnd), idx, screen_pt.x, screen_pt.y);
                }
            }
            return 0;
        }
    }
    return CallWindowProcA(g_manage_dlg_data->orig_zuma_list_proc ? g_manage_dlg_data->orig_zuma_list_proc : DefWindowProcA,
                          hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK ManageCanvasListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_manage_dlg_data) return DefWindowProcA(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            int new_hover = (HIWORD(item) == 0 && (int)LOWORD(item) < g_manage_dlg_data->canvas_count)
                ? (int)LOWORD(item)
                : -1;
            if (new_hover != g_manage_dlg_data->hover_canvas_idx) {
                int old_hover = g_manage_dlg_data->hover_canvas_idx;
                g_manage_dlg_data->hover_canvas_idx = new_hover;
                zp_invalidate_listbox_item(hwnd, old_hover);
                zp_invalidate_listbox_item(hwnd, new_hover);
            }
            TRACKMOUSEEVENT tme;
            memset(&tme, 0, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }

        case WM_MOUSELEAVE:
            if (g_manage_dlg_data && g_manage_dlg_data->hover_canvas_idx != -1) {
                int old_hover = g_manage_dlg_data->hover_canvas_idx;
                g_manage_dlg_data->hover_canvas_idx = -1;
                zp_invalidate_listbox_item(hwnd, old_hover);
            }
            break;

        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc ? g_manage_dlg_data->orig_canvas_list_proc : DefWindowProcA,
                                          hwnd, msg, wParam, lParam);
            if (msg == WM_SETFOCUS) g_ui_mapmgr_focused_pane = 1;
            InvalidateRect(hwnd, NULL, FALSE);
            if (GetParent(hwnd)) InvalidateRect(GetParent(hwnd), NULL, FALSE);
            return res;
        }

        case WM_VSCROLL:
        case WM_MOUSEWHEEL: {
            LRESULT res = CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc ? g_manage_dlg_data->orig_canvas_list_proc : DefWindowProcA,
                                          hwnd, msg, wParam, lParam);
            int top_c = (int)SendMessage(hwnd, LB_GETTOPINDEX, 0, 0);
            if (top_c != LB_ERR && top_c >= 0) g_ui_mapmgr_canvas_scroll = top_c;
            return res;
        }

        case WM_LBUTTONDOWN:
            hide_edit_warning_popup();
            break;

        case WM_RBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            if (HIWORD(item) == 0) {
                int idx = LOWORD(item);
                if (idx >= 0 && idx < g_manage_dlg_data->canvas_count) {
                    SendMessage(hwnd, LB_SETCURSEL, idx, 0);
                    g_manage_dlg_data->selected_canvas_idx = idx;
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            if (HIWORD(item) == 0) {
                int idx = LOWORD(item);
                if (idx >= 0 && idx < g_manage_dlg_data->canvas_count) {
                    SendMessage(hwnd, LB_SETCURSEL, idx, 0);
                    g_manage_dlg_data->selected_canvas_idx = idx;
                    POINT screen_pt = pt;
                    ClientToScreen(hwnd, &screen_pt);
                    show_canvas_list_context_menu(GetParent(hwnd), idx, screen_pt.x, screen_pt.y);
                }
            }
            return 0;
        }
    }
    return CallWindowProcA(g_manage_dlg_data->orig_canvas_list_proc ? g_manage_dlg_data->orig_canvas_list_proc : DefWindowProcA,
                          hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK ManageLevelsModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE:
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;

        case WM_LBUTTONDOWN:
            hide_edit_warning_popup();
            break;

        case WM_ERASEBKGND:
            return 1;

        case WM_THEMECHANGED:
            if (g_manage_dlg_data) {
                apply_control_dark_mode(g_manage_dlg_data->hwnd_list_zuma, g_current_theme == THEME_DARK);
                apply_control_dark_mode(g_manage_dlg_data->hwnd_list_canvases, g_current_theme == THEME_DARK);
                if (g_manage_dlg_data->hwnd_tooltip) {
                    COLORREF tt_bg = (g_current_theme == THEME_DARK) ? RGB(26, 30, 38) : RGB(255, 255, 255);
                    COLORREF tt_fg = (g_current_theme == THEME_DARK) ? RGB(230, 235, 245) : RGB(30, 35, 45);
                    SendMessageA(g_manage_dlg_data->hwnd_tooltip, TTM_SETTIPBKCOLOR, (WPARAM)tt_bg, 0);
                    SendMessageA(g_manage_dlg_data->hwnd_tooltip, TTM_SETTIPTEXTCOLOR, (WPARAM)tt_fg, 0);
                }
            }
            InvalidateRect(hwnd, NULL, TRUE);
            break;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            /* Main background */
            HBRUSH bg_brush = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_brush);
            DeleteObject(bg_brush);

            /* Outer window border */
            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            HBRUSH old_br = (HBRUSH)SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);

            SetBkMode(mem_dc, TRANSPARENT);

            /* Declarative layout computed 100% via Clay Flexbox Engine */
            ZupatherClayMapManagerLayout clay;
            zupather_clay_layout_map_manager(rc.right, rc.bottom, 0, &clay);

            /* 1. Header Title & Subtitle */
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_bold);
            DrawTextA(mem_dc, "Map Manager", -1, &clay.rc_header_title, DT_SINGLELINE | DT_LEFT | DT_TOP);

            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "Bridge Zuma Deluxe maps with ZuPather canvas projects (Import & Export)", -1, &clay.rc_header_sub, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* 2. Top Card: Zuma Folder Configuration (Clay Layout) */
            COLORREF card_bg_col = (g_current_theme == THEME_DARK) ? RGB(30, 34, 42) : RGB(246, 248, 251);
            HBRUSH card_br = CreateSolidBrush(card_bg_col);
            FillRect(mem_dc, &clay.rc_card_folder, card_br);
            DeleteObject(card_br);

            HPEN card_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            SelectObject(mem_dc, card_pen);
            Rectangle(mem_dc, clay.rc_card_folder.left, clay.rc_card_folder.top, clay.rc_card_folder.right, clay.rc_card_folder.bottom);
            SelectObject(mem_dc, border_pen);
            DeleteObject(card_pen);

            /* Card Content: Left side text */
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_primary);
            DrawTextA(mem_dc, "Zuma Deluxe Folder:", -1, &clay.rc_folder_label, DT_SINGLELINE | DT_LEFT | DT_TOP);

            if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0') {
                COLORREF warn_col = (g_current_theme == THEME_DARK) ? RGB(245, 175, 45) : RGB(195, 105, 0);
                SetTextColor(mem_dc, warn_col);
                SelectObject(mem_dc, g_font_primary_bold);
                DrawTextA(mem_dc, "[!] Zuma folder is not set.", -1, &clay.rc_folder_status, DT_SINGLELINE | DT_LEFT | DT_TOP);

                SetTextColor(mem_dc, th->text_dim);
                SelectObject(mem_dc, g_font_primary_regular);
                DrawTextA(mem_dc, "Click 'Set Zuma Folder' to link your Zuma game directory and enable import/export.", -1, &clay.rc_folder_hint, DT_SINGLELINE | DT_LEFT | DT_TOP);
            } else {
                COLORREF ok_col = (g_current_theme == THEME_DARK) ? RGB(80, 215, 130) : RGB(20, 145, 60);
                SetTextColor(mem_dc, ok_col);
                SelectObject(mem_dc, g_font_primary_bold);
                char buf_ok[512];
                snprintf(buf_ok, sizeof(buf_ok), "Linked: %s", g_zuma_levels_dir);
                DrawTextA(mem_dc, buf_ok, -1, &clay.rc_folder_status, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS | DT_NOPREFIX);

                SetTextColor(mem_dc, th->text_secondary);
                SelectObject(mem_dc, g_font_primary_regular);
                char buf_cnt[128];
                snprintf(buf_cnt, sizeof(buf_cnt), "Verified levels.xml (%d map definitions active)", g_manage_dlg_data ? g_manage_dlg_data->zuma_level_count : 0);
                DrawTextA(mem_dc, buf_cnt, -1, &clay.rc_folder_hint, DT_SINGLELINE | DT_LEFT | DT_TOP);
            }

            /* 3. Column Headers (Clay Layout) */
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_primary);
            char hdr_left_txt[128];
            if (g_has_zuma_dir && g_manage_dlg_data && g_manage_dlg_data->zuma_level_count > 0) {
                snprintf(hdr_left_txt, sizeof(hdr_left_txt), "Zuma Deluxe Maps (%d)", g_manage_dlg_data->zuma_level_count);
            } else {
                snprintf(hdr_left_txt, sizeof(hdr_left_txt), "Zuma Deluxe Maps");
            }
            DrawTextA(mem_dc, hdr_left_txt, -1, &clay.rc_hdr_zuma, DT_SINGLELINE | DT_LEFT | DT_TOP);
            char hdr_right_txt[128];
            snprintf(hdr_right_txt, sizeof(hdr_right_txt), "Canvas Projects (%d in ./canvas/)", g_manage_dlg_data ? g_manage_dlg_data->canvas_count : 0);
            DrawTextA(mem_dc, hdr_right_txt, -1, &clay.rc_hdr_canvas, DT_SINGLELINE | DT_LEFT | DT_TOP);

            HWND cur_focus = GetFocus();
            bool zuma_focused = (g_manage_dlg_data && cur_focus == g_manage_dlg_data->hwnd_list_zuma);
            bool canvas_focused = (g_manage_dlg_data && cur_focus == g_manage_dlg_data->hwnd_list_canvases);

            /* 4. Left Box 50% Opacity Card when Zuma Folder NOT set */
            if (!g_has_zuma_dir || g_zuma_levels_dir[0] == '\0') {
                RECT rc_dimmed = clay.rc_list_zuma;

                COLORREF dim_bg = (g_current_theme == THEME_DARK) ? RGB(22, 25, 30) : RGB(236, 239, 243);
                HBRUSH dim_br = CreateSolidBrush(dim_bg);
                FillRect(mem_dc, &rc_dimmed, dim_br);
                DeleteObject(dim_br);

                COLORREF dim_border = (g_current_theme == THEME_DARK) ? RGB(45, 50, 60) : RGB(210, 215, 222);
                HPEN dim_pen = CreatePen(PS_SOLID, 1, dim_border);
                SelectObject(mem_dc, dim_pen);
                Rectangle(mem_dc, rc_dimmed.left, rc_dimmed.top, rc_dimmed.right, rc_dimmed.bottom);
                SelectObject(mem_dc, border_pen);
                DeleteObject(dim_pen);

                /* Centered warning message inside 50% dimmed box */
                COLORREF dim_warn = (g_current_theme == THEME_DARK) ? RGB(210, 150, 40) : RGB(175, 100, 10);
                SetTextColor(mem_dc, dim_warn);
                SelectObject(mem_dc, g_font_primary_bold);
                RECT rc_t_w1 = {rc_dimmed.left + 16, rc_dimmed.top + 72, rc_dimmed.right - 16, rc_dimmed.top + 94};
                DrawTextA(mem_dc, "[!] Zuma Folder Not Set", -1, &rc_t_w1, DT_SINGLELINE | DT_CENTER | DT_TOP);

                COLORREF dim_sub = (g_current_theme == THEME_DARK) ? RGB(120, 126, 138) : RGB(140, 145, 155);
                SetTextColor(mem_dc, dim_sub);
                SelectObject(mem_dc, g_font_primary_regular);
                RECT rc_t_w2 = {rc_dimmed.left + 24, rc_dimmed.top + 100, rc_dimmed.right - 24, rc_dimmed.bottom - 40};
                DrawTextA(mem_dc, "Maps list is empty because Zuma Deluxe folder has not been linked yet.\n\nPlease click 'Set Zuma Folder' above to choose your game directory.", -1, &rc_t_w2, DT_CENTER | DT_WORDBREAK);
            } else {
                /* Focus-aware border around Left ListBox when active */
                HPEN box_pen = CreatePen(PS_SOLID, zuma_focused ? 2 : 1, zuma_focused ? th->text_accent_blue : th->bar_border);
                SelectObject(mem_dc, box_pen);
                int pad = zuma_focused ? 2 : 1;
                Rectangle(mem_dc, clay.rc_list_zuma.left - pad, clay.rc_list_zuma.top - pad, clay.rc_list_zuma.right + pad, clay.rc_list_zuma.bottom + pad);
                SelectObject(mem_dc, border_pen);
                DeleteObject(box_pen);
            }

            /* Focus-aware border around Right ListBox */
            {
                HPEN box_pen = CreatePen(PS_SOLID, canvas_focused ? 2 : 1, canvas_focused ? th->text_accent_blue : th->bar_border);
                SelectObject(mem_dc, box_pen);
                int pad = canvas_focused ? 2 : 1;
                Rectangle(mem_dc, clay.rc_list_canvas.left - pad, clay.rc_list_canvas.top - pad, clay.rc_list_canvas.right + pad, clay.rc_list_canvas.bottom + pad);
                SelectObject(mem_dc, border_pen);
                DeleteObject(box_pen);
            }

            /* 5. Bottom Separator and Footer */
            RECT rc_sep = {clay.rc_header_title.left, clay.rc_btn_close.top - 8, rc.right - clay.rc_header_title.left, clay.rc_btn_close.top - 7};
            HBRUSH sep_br = CreateSolidBrush(th->bar_border);
            FillRect(mem_dc, &rc_sep, sep_br);
            DeleteObject(sep_br);

            SetTextColor(mem_dc, th->text_dim);
            SelectObject(mem_dc, g_font_primary_regular);
            RECT rc_tip = {clay.rc_header_title.left, clay.rc_btn_close.top, clay.rc_btn_close.left - 12, clay.rc_btn_close.bottom};
            DrawTextA(mem_dc, "Select a Zuma map on the left to import, or select a canvas project on the right to export.", -1, &rc_tip, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOCLIP);

            SelectObject(mem_dc, old_br);
            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT lpmi = (LPMEASUREITEMSTRUCT)lParam;
            if (lpmi->CtlType == ODT_LISTBOX) {
                lpmi->itemHeight = 24;
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc_lb = (HDC)wParam;
            SetTextColor(hdc_lb, th->text_primary);
            SetBkColor(hdc_lb, (g_current_theme == THEME_DARK) ? RGB(24, 27, 33) : RGB(255, 255, 255));
            static HBRUSH s_manage_lb_br_light = NULL;
            static HBRUSH s_manage_lb_br_dark = NULL;
            if (!s_manage_lb_br_light) s_manage_lb_br_light = CreateSolidBrush(RGB(255, 255, 255));
            if (!s_manage_lb_br_dark)  s_manage_lb_br_dark  = CreateSolidBrush(RGB(24, 27, 33));
            return (LRESULT)((g_current_theme == THEME_DARK) ? s_manage_lb_br_dark : s_manage_lb_br_light);
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_LISTBOX) {
                if (dis->itemID == (UINT)-1) return TRUE;

                bool is_sel = (dis->itemState & ODS_SELECTED) != 0;
                bool is_focused = (GetFocus() == dis->hwndItem) || ((dis->itemState & ODS_FOCUS) != 0);
                bool is_dark = (g_current_theme == THEME_DARK);
                COLORREF list_bg = is_dark ? RGB(24, 27, 33) : RGB(255, 255, 255);
                int cid = dis->CtlID;

                if (cid == ID_MANAGE_LIST_ZUMA_LEVELS && g_manage_dlg_data) {
                    if (dis->itemID < (UINT)g_manage_dlg_data->zuma_level_count) {
                        ZumaLevelEntry *ze = &g_manage_dlg_data->zuma_levels[dis->itemID];
                        const char *id_str = ze->id;
                        const char *title_str = ze->dispname;
                        bool is_hovered = ((int)dis->itemID == g_manage_dlg_data->hover_zuma_idx);

                        /* 3 Distinct Zuma Map Conditions:
                         * 1. ZUMA_MAP_ORIGINAL = Putih / White
                         * 2. ZUMA_MAP_MISC     = Oranye / Orange
                         * 3. ZUMA_MAP_CUSTOM   = Hijau / Green
                         */
                        COLORREF accent_col = th->text_accent_blue;
                        COLORREF type_col;
                        COLORREF title_col;
                        if (ze->type == ZUMA_MAP_ORIGINAL) {
                            type_col = is_sel ? (is_dark ? RGB(255, 255, 255) : RGB(8, 32, 72))
                                              : (is_dark ? RGB(245, 248, 252) : RGB(35, 40, 50));
                            title_col = is_sel ? (is_dark ? RGB(220, 236, 255) : RGB(24, 52, 95))
                                               : th->text_secondary;
                        } else if (ze->type == ZUMA_MAP_MISC) {
                            accent_col = is_dark ? RGB(255, 168, 50) : RGB(215, 110, 10);
                            type_col = is_sel ? (is_dark ? RGB(255, 215, 120) : RGB(170, 75, 0))
                                              : accent_col;
                            title_col = type_col;
                        } else { /* ZUMA_MAP_CUSTOM */
                            accent_col = is_dark ? RGB(65, 215, 120) : RGB(20, 150, 60);
                            type_col = is_sel ? (is_dark ? RGB(140, 255, 180) : RGB(8, 118, 38))
                                              : accent_col;
                            title_col = type_col;
                        }

                        draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, is_focused, is_hovered, accent_col, list_bg);

                        SetBkMode(dis->hDC, TRANSPARENT);

                        /* 1. Left Text: Map ID (in designated map type color) */
                        HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold);
                        SetTextColor(dis->hDC, type_col);
                        RECT rc_left = dis->rcItem;
                        rc_left.left += 10;
                        rc_left.right = dis->rcItem.left + 140;
                        DrawTextA(dis->hDC, id_str, -1, &rc_left, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

                        /* 2. Right Text: Display Name (colored matching map type) */
                        SelectObject(dis->hDC, g_font_primary_regular);
                        SetTextColor(dis->hDC, title_col);
                        RECT rc_mid = dis->rcItem;
                        rc_mid.left = dis->rcItem.left + 145;
                        rc_mid.right = dis->rcItem.right - 10;
                        DrawTextA(dis->hDC, title_str, -1, &rc_mid, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                        SelectObject(dis->hDC, old_f);

                        return TRUE;
                    }
                } else if (cid == ID_MANAGE_LIST_CANVASES && g_manage_dlg_data) {
                    if (dis->itemID < (UINT)g_manage_dlg_data->canvas_count) {
                        const char *id_str = g_manage_dlg_data->canvas_entries[dis->itemID].name;
                        const char *title_str = g_manage_dlg_data->canvas_entries[dis->itemID].title;
                        bool is_hovered = ((int)dis->itemID == g_manage_dlg_data->hover_canvas_idx);

                        draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, is_focused, is_hovered, th->text_accent_blue, list_bg);

                        SetBkMode(dis->hDC, TRANSPARENT);

                        /* 1. Left Text: Canvas ID */
                        HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold);
                        COLORREF id_col = is_sel ? (is_dark ? RGB(255, 255, 255) : RGB(8, 32, 72))
                                                 : th->text_primary;
                        SetTextColor(dis->hDC, id_col);
                        RECT rc_left = dis->rcItem;
                        rc_left.left += 10;
                        rc_left.right = dis->rcItem.left + 140;
                        DrawTextA(dis->hDC, id_str, -1, &rc_left, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

                        /* 2. Right Text: Canvas Title */
                        SelectObject(dis->hDC, g_font_primary_regular);
                        COLORREF title_col = is_sel ? (is_dark ? RGB(195, 224, 255) : RGB(32, 68, 128))
                                                    : th->text_secondary;
                        SetTextColor(dis->hDC, title_col);
                        RECT rc_right = dis->rcItem;
                        rc_right.left = dis->rcItem.left + 145;
                        rc_right.right = dis->rcItem.right - 10;
                        DrawTextA(dis->hDC, title_str, -1, &rc_right, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                        SelectObject(dis->hDC, old_f);

                        return TRUE;
                    }
                }
            }

            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_disabled = (dis->itemState & ODS_DISABLED) != 0;
                int cid = dis->CtlID;

                COLORREF bg_color;
                COLORREF text_color;
                COLORREF border_color;
                HFONT font_to_use = g_font_primary_bold;

                if (cid == ID_MANAGE_BTN_SET_FOLDER) {
                    bg_color = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    text_color = th->btn_text;
                    border_color = th->text_accent_blue;
                } else if (cid == ID_MANAGE_BTN_IMPORT) {
                    if (is_disabled) {
                        bg_color = (g_current_theme == THEME_DARK) ? RGB(32, 36, 44) : RGB(230, 233, 238);
                        text_color = th->text_dim;
                        border_color = th->btn_border;
                    } else {
                        bg_color = is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue;
                        text_color = (g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255);
                        border_color = th->text_accent_blue;
                    }
                } else if (cid == ID_MANAGE_BTN_EXPORT) {
                    if (is_disabled) {
                        bg_color = (g_current_theme == THEME_DARK) ? RGB(32, 36, 44) : RGB(230, 233, 238);
                        text_color = th->text_dim;
                        border_color = th->btn_border;
                    } else {
                        bg_color = is_pressed ? RGB(20, 105, 55) : RGB(35, 140, 75);
                        text_color = RGB(255, 255, 255);
                        border_color = RGB(35, 140, 75);
                    }
                } else {
                    /* Close button */
                    bg_color = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    text_color = th->btn_text;
                    border_color = th->btn_border;
                    font_to_use = g_font_primary_regular;
                }

                HBRUSH bg_brush = CreateSolidBrush(bg_color);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, border_color);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_color);
                SelectObject(dis->hDC, font_to_use);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!g_manage_dlg_data) break;

            if (cmd == ID_MANAGE_BTN_SET_FOLDER) {
                handle_set_zuma_folder(hwnd);
                if (!IsWindow(hwnd) || !g_manage_dlg_data) return 0;
                populate_manage_zuma_levels(hwnd);
                populate_manage_canvas_list(hwnd);
                InvalidateRect(hwnd, NULL, TRUE);
            } else if (cmd == ID_MANAGE_LIST_ZUMA_LEVELS) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_GETCURSEL, 0, 0);
                    g_manage_dlg_data->selected_zuma_idx = sel;
                    save_map_manager_ui_state(false);
                } else if (HIWORD(wParam) == LBN_DBLCLK) {
                    int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel < g_manage_dlg_data->zuma_level_count) {
                        show_zuma_level_attributes_dialog(hwnd, g_manage_dlg_data->zuma_levels[sel].id);
                    }
                }
            } else if (cmd == ID_MANAGE_LIST_CANVASES) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_GETCURSEL, 0, 0);
                    g_manage_dlg_data->selected_canvas_idx = sel;
                    save_map_manager_ui_state(false);
                } else if (HIWORD(wParam) == LBN_DBLCLK) {
                    int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel < g_manage_dlg_data->canvas_count) {
                        show_canvas_project_attributes_dialog(hwnd, g_manage_dlg_data->canvas_entries[sel].name);
                    }
                }
            } else if (cmd == ID_MANAGE_BTN_IMPORT) {
                if (!g_has_zuma_dir) {
                    show_themed_notice_dialog(hwnd, "Notice", "Zuma Folder Required", "Please configure the Zuma Deluxe folder first.", 460, 240);
                    break;
                }
                int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_manage_dlg_data->zuma_level_count) {
                    const char *lvl_id = g_manage_dlg_data->zuma_levels[sel].id;
                    import_zuma_level_to_canvas(hwnd, lvl_id);
                } else {
                    show_themed_notice_dialog(hwnd, "Notice", "No Map Selected", "Please select a map from the Zuma Deluxe list to import.", 460, 240);
                }
            } else if (cmd == ID_MANAGE_BTN_EXPORT) {
                if (!g_has_zuma_dir) {
                    show_themed_notice_dialog(hwnd, "Notice", "Zuma Folder Required", "Please configure the Zuma Deluxe folder first.", 460, 240);
                    break;
                }
                int sel = (int)SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_manage_dlg_data->canvas_count) {
                    const char *cv_name = g_manage_dlg_data->canvas_entries[sel].name;
                    export_canvas_to_zuma_map(hwnd, cv_name);
                } else {
                    show_themed_notice_dialog(hwnd, "Notice", "No Canvas Selected", "Please select a canvas project from the list to export.", 460, 240);
                }
            } else if (cmd == ID_MANAGE_BTN_CLOSE) {
                DestroyWindow(hwnd);
            }
            break;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (g_active_modal_dlg == hwnd) g_active_modal_dlg = NULL;
            if (g_manage_dlg_data) {
                save_map_manager_ui_state(true);
                if (g_manage_dlg_data->hwnd_tooltip && IsWindow(g_manage_dlg_data->hwnd_tooltip)) {
                    DestroyWindow(g_manage_dlg_data->hwnd_tooltip);
                    g_manage_dlg_data->hwnd_tooltip = NULL;
                }
                free(g_manage_dlg_data);
                g_manage_dlg_data = NULL;
            }
            EnableWindow(g_hwnd_main, TRUE);
            SetFocus(g_hwnd_main);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_manage_levels_dialog(HWND parent_hwnd) {
    if (g_manage_dlg_data) {
        SetFocus(g_manage_dlg_data->hwnd_dlg);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = ManageLevelsModalProc;
    wc.hInstance     = hinst;
    wc.lpszClassName = "ZuPatherManageLevelsModal";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);

    int dlg_w = 760;
    int dlg_h = 550;

    RECT rc_dlg = { 0, 0, dlg_w, dlg_h };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_w = rc_dlg.right - rc_dlg.left;
    int final_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent;
    GetWindowRect(parent_hwnd, &rc_parent);
    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - final_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - final_h) / 2;

    g_manage_dlg_data = (ManageLevelsDlgData*)calloc(1, sizeof(ManageLevelsDlgData));

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME, "ZuPatherManageLevelsModal", "Map Manager",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, final_w, final_h,
        parent_hwnd, NULL, hinst, NULL
    );

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    g_manage_dlg_data->hwnd_dlg = hwnd_dlg;
    EnableWindow(parent_hwnd, FALSE);

    /* Declarative layout computed 100% via Clay Flexbox Engine */
    ZupatherClayMapManagerLayout clay;
    zupather_clay_layout_map_manager(dlg_w, dlg_h, 0, &clay);

    /* 1. Button: Set Zuma Folder */
    g_manage_dlg_data->hwnd_btn_set_folder = CreateWindowA(
        "BUTTON", "Set Zuma Folder...", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_set_folder.left, clay.rc_btn_set_folder.top,
        clay.rc_btn_set_folder.right - clay.rc_btn_set_folder.left,
        clay.rc_btn_set_folder.bottom - clay.rc_btn_set_folder.top,
        hwnd_dlg, (HMENU)ID_MANAGE_BTN_SET_FOLDER, hinst, NULL
    );

    /* 2. Left ListBox: Zuma Maps */
    g_manage_dlg_data->hwnd_list_zuma = CreateWindowExA(
        0, "LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        clay.rc_list_zuma.left, clay.rc_list_zuma.top,
        clay.rc_list_zuma.right - clay.rc_list_zuma.left,
        clay.rc_list_zuma.bottom - clay.rc_list_zuma.top,
        hwnd_dlg, (HMENU)ID_MANAGE_LIST_ZUMA_LEVELS, hinst, NULL
    );
    SendMessage(g_manage_dlg_data->hwnd_list_zuma, LB_SETITEMHEIGHT, 0, 24);
    apply_control_dark_mode(g_manage_dlg_data->hwnd_list_zuma, g_current_theme == THEME_DARK);

    /* 3. Left Action Button: Import to Canvas */
    g_manage_dlg_data->hwnd_btn_import = CreateWindowA(
        "BUTTON", "Import to Canvas", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_import.left, clay.rc_btn_import.top,
        clay.rc_btn_import.right - clay.rc_btn_import.left,
        clay.rc_btn_import.bottom - clay.rc_btn_import.top,
        hwnd_dlg, (HMENU)ID_MANAGE_BTN_IMPORT, hinst, NULL
    );

    /* 4. Right ListBox: Canvas Projects */
    g_manage_dlg_data->hwnd_list_canvases = CreateWindowExA(
        0, "LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        clay.rc_list_canvas.left, clay.rc_list_canvas.top,
        clay.rc_list_canvas.right - clay.rc_list_canvas.left,
        clay.rc_list_canvas.bottom - clay.rc_list_canvas.top,
        hwnd_dlg, (HMENU)ID_MANAGE_LIST_CANVASES, hinst, NULL
    );
    SendMessage(g_manage_dlg_data->hwnd_list_canvases, LB_SETITEMHEIGHT, 0, 24);
    apply_control_dark_mode(g_manage_dlg_data->hwnd_list_canvases, g_current_theme == THEME_DARK);

    /* 5. Right Action Button: Export to Maps */
    g_manage_dlg_data->hwnd_btn_export = CreateWindowA(
        "BUTTON", "Export to Maps", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_export.left, clay.rc_btn_export.top,
        clay.rc_btn_export.right - clay.rc_btn_export.left,
        clay.rc_btn_export.bottom - clay.rc_btn_export.top,
        hwnd_dlg, (HMENU)ID_MANAGE_BTN_EXPORT, hinst, NULL
    );

    /* 6. Close Button */
    g_manage_dlg_data->hwnd_btn_close = CreateWindowA(
        "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        clay.rc_btn_close.left, clay.rc_btn_close.top,
        clay.rc_btn_close.right - clay.rc_btn_close.left,
        clay.rc_btn_close.bottom - clay.rc_btn_close.top,
        hwnd_dlg, (HMENU)ID_MANAGE_BTN_CLOSE, hinst, NULL
    );

    /* Subclass both listboxes for context menus & hover tooltips */
    g_manage_dlg_data->orig_zuma_list_proc = (WNDPROC)SetWindowLongPtrA(
        g_manage_dlg_data->hwnd_list_zuma, GWLP_WNDPROC, (LONG_PTR)ManageZumaListSubclassProc
    );

    g_manage_dlg_data->orig_canvas_list_proc = (WNDPROC)SetWindowLongPtrA(
        g_manage_dlg_data->hwnd_list_canvases, GWLP_WNDPROC, (LONG_PTR)ManageCanvasListSubclassProc
    );

    /* Create and configure tooltip for Zuma Deluxe Maps list hover */
    HWND hwnd_tt = CreateWindowExA(
        WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        hwnd_dlg, NULL, hinst, NULL
    );
    SetWindowPos(hwnd_tt, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    zp_set_window_theme(hwnd_tt, L"", L"");
    COLORREF tt_bg = (g_current_theme == THEME_DARK) ? RGB(26, 30, 38) : RGB(255, 255, 255);
    COLORREF tt_fg = (g_current_theme == THEME_DARK) ? RGB(230, 235, 245) : RGB(30, 35, 45);
    SendMessageA(hwnd_tt, TTM_SETTIPBKCOLOR, (WPARAM)tt_bg, 0);
    SendMessageA(hwnd_tt, TTM_SETTIPTEXTCOLOR, (WPARAM)tt_fg, 0);
    SendMessageA(hwnd_tt, TTM_SETMAXTIPWIDTH, 0, 460);
    SendMessageA(hwnd_tt, TTM_SETDELAYTIME, TTDT_INITIAL, 100);
    SendMessageA(hwnd_tt, TTM_SETDELAYTIME, TTDT_RESHOW, 50);
    g_manage_dlg_data->hwnd_tooltip = hwnd_tt;
    g_manage_dlg_data->last_hover_zuma_idx = -1;
    g_manage_dlg_data->hover_zuma_idx = -1;
    g_manage_dlg_data->hover_canvas_idx = -1;

    TOOLINFOA ti;
    memset(&ti, 0, sizeof(ti));
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = g_manage_dlg_data->hwnd_list_zuma;
    ti.uId = (UINT_PTR)g_manage_dlg_data->hwnd_list_zuma;
    ti.lpszText = "";
    SendMessageA(hwnd_tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);

    populate_manage_zuma_levels(hwnd_dlg);
    populate_manage_canvas_list(hwnd_dlg);

    if (g_has_zuma_dir) {
        SetFocus((g_ui_mapmgr_focused_pane == 1) ? g_manage_dlg_data->hwnd_list_canvases : g_manage_dlg_data->hwnd_list_zuma);
    } else {
        SetFocus((g_manage_dlg_data->canvas_count > 0 && g_ui_mapmgr_focused_pane == 1)
                 ? g_manage_dlg_data->hwnd_list_canvases
                 : g_manage_dlg_data->hwnd_btn_set_folder);
    }
}

/* ============================================================================
 * Splash Screen Modal Dialog Implementation
 * ============================================================================ */
static enum {
    SPLASH_ACT_NONE = 0,
    SPLASH_ACT_NEW,
    SPLASH_ACT_OPEN,
    SPLASH_ACT_MAP
} s_splash_chosen_action = SPLASH_ACT_NONE;

static bool s_splash_dlg_done = false;

static LRESULT CALLBACK SplashModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            const ThemeColors *th = get_theme();
            bool is_dark = (g_current_theme == THEME_DARK);

            /* Fill adaptive background */
            COLORREF bg_col = is_dark ? RGB(26, 29, 35) : RGB(242, 244, 248);
            HBRUSH bg_br = CreateSolidBrush(bg_col);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            /* Clean adaptive outer border */
            HPEN pen_bdr = CreatePen(PS_SOLID, 1, is_dark ? RGB(56, 62, 74) : RGB(180, 185, 195));
            HPEN old_pen = (HPEN)SelectObject(mem_dc, pen_bdr);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, 0, 0, rc.right, rc.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(pen_bdr);

            /* Render splash banner, github link, 3 action cards, and footer */
            render_splash_elements(mem_dc, rc.right, rc.bottom, th, 0, false);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            int old_hover = g_splash_hover_item;
            int new_hover = 0;
            if (PtInRect(&g_splash_rc_github, pt)) new_hover = 1;
            else if (PtInRect(&g_splash_rc_gitlab, pt)) new_hover = 5;
            else if (PtInRect(&g_splash_rc_new, pt)) new_hover = 2;
            else if (PtInRect(&g_splash_rc_open, pt)) new_hover = 3;
            else if (PtInRect(&g_splash_rc_map, pt)) new_hover = 4;

            if (new_hover != old_hover) {
                g_splash_hover_item = new_hover;
                InvalidateRect(hwnd, NULL, FALSE);
            }

            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            return 0;
        }

        case WM_MOUSELEAVE: {
            if (g_splash_hover_item != 0) {
                g_splash_hover_item = 0;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                if (g_splash_hover_item > 0) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            if (PtInRect(&g_splash_rc_github, pt)) {
                ShellExecuteA(NULL, "open", ZUPATHER_GITHUB_REPO_URL, NULL, NULL, SW_SHOWNORMAL);
                DestroyWindow(hwnd);
                return 0;
            } else if (PtInRect(&g_splash_rc_gitlab, pt)) {
                ShellExecuteA(NULL, "open", ZUPATHER_GITLAB_REPO_URL, NULL, NULL, SW_SHOWNORMAL);
                DestroyWindow(hwnd);
                return 0;
            } else if (PtInRect(&g_splash_rc_new, pt)) {
                s_splash_chosen_action = SPLASH_ACT_NEW;
                DestroyWindow(hwnd);
                return 0;
            } else if (PtInRect(&g_splash_rc_open, pt)) {
                s_splash_chosen_action = SPLASH_ACT_OPEN;
                DestroyWindow(hwnd);
                return 0;
            } else if (PtInRect(&g_splash_rc_map, pt)) {
                s_splash_chosen_action = SPLASH_ACT_MAP;
                DestroyWindow(hwnd);
                return 0;
            } else {
                /* User clicked anywhere on background or image -> dismiss immediately! */
                DestroyWindow(hwnd);
                return 0;
            }
        }

        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN: {
            /* Any mouse button click dismisses immediately */
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_KEYDOWN: {
            /* Any key press dismisses immediately */
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                if (wParam == 'N' || wParam == 'n') {
                    s_splash_chosen_action = SPLASH_ACT_NEW;
                } else if (wParam == 'O' || wParam == 'o') {
                    s_splash_chosen_action = SPLASH_ACT_OPEN;
                } else if (wParam == 'M' || wParam == 'm') {
                    s_splash_chosen_action = SPLASH_ACT_MAP;
                }
            }
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_ACTIVATE: {
            if (LOWORD(wParam) == WA_INACTIVE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE: {
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY: {
            s_splash_dlg_done = true;
            g_splash_hover_item = 0;
            PostMessageA(hwnd, WM_NULL, 0, 0);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_splash_screen_dialog(HWND parent_hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_class_registered = false;
    if (!s_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = SplashModalWndProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherSplashModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_class_registered = true;
    }

    int dlg_w = 620;
    int dlg_h = 466;

    int cx = 0, cy = 0;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        RECT rc_client = {0};
        GetClientRect(parent_hwnd, &rc_client);
        int cw = rc_client.right - rc_client.left;
        int ch = rc_client.bottom - rc_client.top;
        int work_h = get_workspace_height(parent_hwnd);
        if (work_h <= 0) {
            work_h = (ch > TOOLBAR_HEIGHT) ? (ch - TOOLBAR_HEIGHT) : ch;
        }
        POINT pt_center = { cw / 2, TOOLBAR_HEIGHT + work_h / 2 };
        ClientToScreen(parent_hwnd, &pt_center);
        cx = pt_center.x - dlg_w / 2;
        cy = pt_center.y - dlg_h / 2;
    } else {
        RECT rc_desk = {0};
        GetWindowRect(GetDesktopWindow(), &rc_desk);
        cx = rc_desk.left + ((rc_desk.right - rc_desk.left) - dlg_w) / 2;
        cy = rc_desk.top + ((rc_desk.bottom - rc_desk.top) - dlg_h) / 2;
    }

#if defined(_WIN32) && !defined(__APPLE__)
    HMONITOR hmon = MonitorFromWindow((parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : GetDesktopWindow(),
                                      MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoA(hmon, &mi)) {
            if (cx < mi.rcWork.left) cx = mi.rcWork.left;
            if (cy < mi.rcWork.top) cy = mi.rcWork.top;
            if (cx + dlg_w > mi.rcWork.right) cx = mi.rcWork.right - dlg_w;
            if (cy + dlg_h > mi.rcWork.bottom) cy = mi.rcWork.bottom - dlg_h;
        }
    }
#else
    int scr_w = GetSystemMetrics(SM_CXSCREEN);
    int scr_h = GetSystemMetrics(SM_CYSCREEN);
    if (scr_w > dlg_w) {
        if (cx < 0) cx = 0;
        if (cx + dlg_w > scr_w) cx = scr_w - dlg_w;
    }
    if (scr_h > dlg_h) {
        if (cy < 0) cy = 0;
        if (cy + dlg_h > scr_h) cy = scr_h - dlg_h;
    }
#endif

    s_splash_chosen_action = SPLASH_ACT_NONE;
    s_splash_dlg_done = false;
    g_splash_hover_item = 0;

    HWND prev_modal = g_active_modal_dlg;

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_TOPMOST,
        "ZuPatherSplashModal",
        "ZuPather - Zuma Path Editor",
        WS_POPUP | WS_VISIBLE,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, NULL
    );

    if (!hwnd_dlg) {
        return;
    }

    SetWindowPos(hwnd_dlg, NULL, cx, cy, dlg_w, dlg_h, SWP_NOZORDER | SWP_NOACTIVATE);
    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    SetFocus(hwnd_dlg);

    MSG msg;
    while (!s_splash_dlg_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (s_splash_dlg_done) break;
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }

    /* Trigger selected action after splash modal has cleanly closed */
    if (s_splash_chosen_action == SPLASH_ACT_NEW) {
        show_new_canvas_dialog(parent_hwnd);
    } else if (s_splash_chosen_action == SPLASH_ACT_OPEN) {
        show_open_canvas_dialog(parent_hwnd);
    } else if (s_splash_chosen_action == SPLASH_ACT_MAP) {
        show_manage_levels_dialog(parent_hwnd);
    }
}


/* ========================================================================= */
/* Settings & Preferences Modal Dialog Implementation                        */
/* ========================================================================= */

#define SETTINGS_SAFEGUARD_COUNT 11
#define SETTINGS_HEADER_H        54
#define SETTINGS_FOOTER_H        48
#define SETTINGS_DIALOG_W        544

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_scroll_view;
    HWND hwnd_chk_direct_blit;
    HWND hwnd_chk_hud_cache;
    HWND hwnd_chk_smooth_scroll;
    HWND hwnd_edit_undo_limit;
    HWND hwnd_btn_undo_dec;
    HWND hwnd_btn_undo_inc;
    HWND hwnd_combo_theme;
    HWND hwnd_combo_auto_update;
    HWND hwnd_chk_show_grid;
    HWND hwnd_chk_rolling_balls;
    HWND hwnd_chk_3d_balls;
    HWND hwnd_chk_show_curve;
    HWND hwnd_chk_show_skull;
    HWND hwnd_chk_show_frog;
    HWND hwnd_chk_show_coin;
    HWND hwnd_chk_show_cutout;
    HWND hwnd_chk_show_sprite;
    HWND hwnd_chk_show_bgalpha;
    HWND hwnd_chk_colorblind;
    HWND hwnd_chk_animate_media;
    HWND hwnd_chk_use_zuma_assets;
    HWND hwnd_btn_change_zuma;
    HWND hwnd_combo_link_mode;
    HWND hwnd_combo_zl_mod;
    ZumaLinkMode link_mode_val;
    char zl_mod_names[64][128];
    int zl_mod_count;
    int zl_mod_sel_idx;
    HWND hwnd_combo_safeguard;
    HWND hwnd_chk_mute_session;
    HWND hwnd_chk_mute_perm;
    HWND hwnd_btn_reset_all_warn;
    HWND hwnd_btn_save;
    HWND hwnd_btn_cancel;
    HWND hwnd_btn_reset;

    bool chk_direct_blit;
    bool chk_hud_cache;
    bool chk_smooth_scroll;
    int  undo_limit_val;
    AppThemePreference theme_pref_val;
    AutoUpdateMode auto_update_mode_val;
    bool show_grid;
    bool show_rolling_balls;
    bool rolling_balls_3d;
    bool show_curve;
    bool show_skull;
    bool show_frog;
    bool show_coin;
    bool show_cutout;
    bool show_sprite;
    bool show_bgalpha;
    bool colorblind_mode;
    bool animate_media;
    bool use_zuma_assets;

    bool warn_session[SETTINGS_SAFEGUARD_COUNT];
    bool warn_perm[SETTINGS_SAFEGUARD_COUNT];
    int  cur_safeguard_idx;

    int  scroll_y;
    int  max_scroll;
    int  view_w;
    int  view_h;
    int  cards_content_h;
    bool is_dragging_scroll;
    int  drag_scroll_mouse_y;
    int  drag_scroll_start_y;
    bool is_done;
} SettingsModalData;

static const char *s_safeguard_names[SETTINGS_SAFEGUARD_COUNT] = {
    "1. Teleport Jump (+1.00 Hazard)",
    "2. Clump Trap Reverse (-1.00 Hazard)",
    "3. Loose Clump Spacing (>= 40.7 px Cap)",
    "4. Multi-Track Curve Warning (4+ Paths)",
    "5. Engine Path Capacity (10+ Paths)",
    "6. WebP High-Quality Background",
    "7. Extreme Curve Geometry Warning",
    "8. Extended Curve Priority (5+ Layers)",
    "9. Conditional Skins / ExtraSkin (v0.8.1+)",
    "10. Colorblind Mode Compatibility (v0.7.3+)",
    "11. Zuma's Revenge Path Difficulty (.dat/.txt)"
};

static void settings_format_safeguard_item(char *buf, size_t sz, int idx, bool is_sess, bool is_perm) {
    const char *status = "Active";
    if (is_perm) status = "Muted: Permanent";
    else if (is_sess) status = "Muted: Session";
    snprintf(buf, sz, "%s  [%s]", s_safeguard_names[idx], status);
}

static int settings_count_muted_safeguards(const SettingsModalData *data) {
    if (!data) return 0;
    int cnt = 0;
    for (int i = 0; i < SETTINGS_SAFEGUARD_COUNT; ++i) {
        if (data->warn_session[i] || data->warn_perm[i]) cnt++;
    }
    return cnt;
}

static void draw_settings_card(HDC hdc, int x, int y, int w, int h, const char *title, const ThemeColors *th, bool is_dark) {
    COLORREF card_bg = is_dark ? RGB(28, 32, 40) : RGB(255, 255, 255);
    COLORREF card_bd = is_dark ? RGB(55, 62, 75) : RGB(215, 220, 230);

    HBRUSH br = CreateSolidBrush(card_bg);
    HPEN pen = CreatePen(PS_SOLID, 1, card_bd);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    RoundRect(hdc, x, y, x + w, y + h, 6, 6);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    if (title && title[0]) {
        RECT rc_t = { x + 12, y + 8, x + w - 12, y + 26 };
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, th->text_accent_blue);
        HFONT old_f = (HFONT)SelectObject(hdc, g_font_primary_bold);
        DrawTextA(hdc, title, -1, &rc_t, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
        SelectObject(hdc, old_f);

        int sep_y = y + 28;
        HPEN sep_pen = CreatePen(PS_SOLID, 1, card_bd);
        HPEN old_sp = (HPEN)SelectObject(hdc, sep_pen);
        MoveToEx(hdc, x + 12, sep_y, NULL);
        LineTo(hdc, x + w - 12, sep_y);
        SelectObject(hdc, old_sp);
        DeleteObject(sep_pen);
    }
}

static void draw_settings_themed_checkbox(HWND hwnd, HDC hdc, bool is_checked) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const ThemeColors *th = get_theme();
    bool is_dark = (g_current_theme == THEME_DARK);
    bool is_enabled = IsWindowEnabled(hwnd);

    COLORREF bg_col = is_dark ? RGB(28, 32, 40) : RGB(255, 255, 255);
    COLORREF box_bg = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
    COLORREF box_bd = is_enabled ? (is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194))
                                 : (is_dark ? RGB(45, 50, 60) : RGB(205, 210, 220));
    COLORREF text_col = is_enabled ? th->text_primary : th->text_dim;
    COLORREF check_col = is_enabled ? (is_dark ? RGB(97, 175, 239) : RGB(24, 90, 175))
                                    : (is_dark ? RGB(55, 95, 130) : RGB(140, 170, 205));

    HBRUSH bg_br = CreateSolidBrush(bg_col);
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    int box_sz = 13;
    int box_x = 0;
    int box_y = (rc.bottom - rc.top - box_sz) / 2;
    RECT rc_box = { box_x, box_y, box_x + box_sz, box_y + box_sz };

    HBRUSH in_br = CreateSolidBrush(box_bg);
    FillRect(hdc, &rc_box, in_br);
    DeleteObject(in_br);

    HPEN pen = CreatePen(PS_SOLID, 1, box_bd);
    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc_box.left, rc_box.top, rc_box.right, rc_box.bottom);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    if (is_checked) {
        HPEN chk_pen = CreatePen(PS_SOLID, 2, check_col);
        old_pen = (HPEN)SelectObject(hdc, chk_pen);
        MoveToEx(hdc, box_x + 3, box_y + 6, NULL);
        LineTo(hdc, box_x + 5, box_y + 10);
        LineTo(hdc, box_x + 10, box_y + 3);
        SelectObject(hdc, old_pen);
        DeleteObject(chk_pen);
    }

    char text[128] = {0};
    GetWindowTextA(hwnd, text, sizeof(text));
    RECT rc_text = { box_x + box_sz + 8, 0, rc.right, rc.bottom };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text_col);
    HFONT font = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT old_font = (HFONT)SelectObject(hdc, font);
    DrawTextA(hdc, text, -1, &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(hdc, old_font);
}

static WNDPROC s_orig_settings_edit_proc = NULL;
static LRESULT CALLBACK SettingsUndoEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC orig_proc = s_orig_settings_edit_proc ? s_orig_settings_edit_proc : DefWindowProcA;
    bool is_dark = (g_current_theme == THEME_DARK);
    switch (msg) {
        case WM_NCPAINT: {
            HDC hdc = GetWindowDC(hwnd);
            if (hdc) {
                RECT rc;
                GetWindowRect(hwnd, &rc);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;
                bool has_focus = (GetFocus() == hwnd);
                COLORREF bd_col = has_focus ? (is_dark ? RGB(56, 189, 248) : RGB(37, 99, 235))
                                            : (is_dark ? RGB(70, 78, 92) : RGB(200, 206, 218));
                HPEN pen = CreatePen(PS_SOLID, 1, bd_col);
                HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, 0, 0, w, h);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);
                ReleaseDC(hwnd, hdc);
            }
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(orig_proc, hwnd, msg, wParam, lParam);
            HWND parent = GetParent(hwnd);
            if (parent) {
                InvalidateRect(parent, NULL, FALSE);
            }
            return res;
        }
        case WM_NCCALCSIZE: {
            if (wParam) {
                LPNCCALCSIZE_PARAMS params = (LPNCCALCSIZE_PARAMS)lParam;
                InflateRect(&params->rgrc[0], -1, -1);
                return WVR_REDRAW;
            }
            break;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int step = (GetKeyState(VK_CONTROL) & 0x8000) ? 16 : ((GetKeyState(VK_SHIFT) & 0x8000) ? 8 : 1);
            if (delta < 0) step = -step;
            char buf[32] = {0};
            GetWindowTextA(hwnd, buf, sizeof(buf));
            int val = atoi(buf) + step;
            if (val < 10) val = 10;
            if (val > MAX_UNDO_STACK) val = MAX_UNDO_STACK;
            snprintf(buf, sizeof(buf), "%d", val);
            SetWindowTextA(hwnd, buf);
            SendMessage(hwnd, EM_SETSEL, 0, -1);
            HWND parent = GetParent(hwnd);
            if (parent) {
                SettingsModalData *sdata = (SettingsModalData*)GetWindowLongPtrA(parent, GWLP_USERDATA);
                if (sdata) sdata->undo_limit_val = val;
            }
            return 0;
        }
    }
    return CallWindowProcA(orig_proc, hwnd, msg, wParam, lParam);
}

static WNDPROC s_orig_settings_chk_proc = NULL;
static LRESULT CALLBACK SettingsChkSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    bool *p_chk = (bool*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_LBUTTONDOWN:
            SetFocus(hwnd);
            if (p_chk) {
                *p_chk = !(*p_chk);
                InvalidateRect(hwnd, NULL, TRUE);
                SendMessage(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
            }
            return 0;
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_SPACE) {
                if (p_chk) {
                    *p_chk = !(*p_chk);
                    InvalidateRect(hwnd, NULL, TRUE);
                    SendMessage(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
                }
                return 0;
            }
            break;
        case BM_SETCHECK:
            if (p_chk) {
                *p_chk = (wParam == BST_CHECKED);
                InvalidateRect(hwnd, NULL, TRUE);
            }
            return 0;
        case BM_GETCHECK:
            return (p_chk && *p_chk) ? BST_CHECKED : BST_UNCHECKED;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            draw_settings_themed_checkbox(hwnd, hdc, p_chk ? *p_chk : false);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return CallWindowProcA(s_orig_settings_chk_proc ? s_orig_settings_chk_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

static WNDPROC s_orig_settings_combo_proc = NULL;
static LRESULT CALLBACK SettingsThemedComboSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC orig_proc = s_orig_settings_combo_proc ? s_orig_settings_combo_proc : DefWindowProcA;
    if (msg == WM_CTLCOLORLISTBOX) {
        HDC hdc_ctl = (HDC)wParam;
        bool is_dark = (g_current_theme == THEME_DARK);
        COLORREF bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
        COLORREF fg = is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45);
        SetBkColor(hdc_ctl, bg);
        SetTextColor(hdc_ctl, fg);
        static HBRUSH s_combo_lb_br_dark = NULL;
        static HBRUSH s_combo_lb_br_light = NULL;
        if (!s_combo_lb_br_dark) s_combo_lb_br_dark = CreateSolidBrush(RGB(32, 36, 44));
        if (!s_combo_lb_br_light) s_combo_lb_br_light = CreateSolidBrush(RGB(255, 255, 255));
        return (LRESULT)(is_dark ? s_combo_lb_br_dark : s_combo_lb_br_light);
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        bool is_dark = (g_current_theme == THEME_DARK);

        COLORREF bg_col = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
        COLORREF border_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
        COLORREF text_col = is_dark ? RGB(222, 226, 235) : RGB(32, 36, 44);
        COLORREF arrow_col = is_dark ? RGB(160, 168, 182) : RGB(85, 92, 105);

        HBRUSH bg_br = CreateSolidBrush(bg_col);
        FillRect(hdc, &rc, bg_br);
        DeleteObject(bg_br);

        HPEN pen = CreatePen(PS_SOLID, 1, border_col);
        HPEN old_pen = (HPEN)SelectObject(hdc, pen);
        SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, old_pen);
        DeleteObject(pen);

        int btn_w = 16;
        int arrow_cx = rc.right - btn_w / 2 - 1;
        int arrow_cy = (rc.bottom - rc.top) / 2;

        HPEN sep_pen = CreatePen(PS_SOLID, 1, border_col);
        old_pen = (HPEN)SelectObject(hdc, sep_pen);
        MoveToEx(hdc, rc.right - btn_w, rc.top + 3, NULL);
        LineTo(hdc, rc.right - btn_w, rc.bottom - 3);
        SelectObject(hdc, old_pen);
        DeleteObject(sep_pen);

        POINT pts[3];
        pts[0].x = arrow_cx - 3; pts[0].y = arrow_cy - 2;
        pts[1].x = arrow_cx + 3; pts[1].y = arrow_cy - 2;
        pts[2].x = arrow_cx;     pts[2].y = arrow_cy + 2;

        HBRUSH ar_br = CreateSolidBrush(arrow_col);
        HPEN ar_pen = CreatePen(PS_SOLID, 1, arrow_col);
        old_pen = (HPEN)SelectObject(hdc, ar_pen);
        HBRUSH old_br = (HBRUSH)SelectObject(hdc, ar_br);
        Polygon(hdc, pts, 3);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(ar_br);
        DeleteObject(ar_pen);

        int sel = (int)CallWindowProcA(orig_proc, hwnd, CB_GETCURSEL, 0, 0);
        char disp_text[128] = "Dark";
        if (sel >= 0) {
            CallWindowProcA(orig_proc, hwnd, CB_GETLBTEXT, sel, (LPARAM)disp_text);
        }

        RECT rc_text = { rc.left + 8, rc.top, rc.right - btn_w - 4, rc.bottom };
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, text_col);
        HFONT font = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT old_font = (HFONT)SelectObject(hdc, font);
        DrawTextA(hdc, disp_text, -1, &rc_text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        SelectObject(hdc, old_font);

        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL) {
        if (step_combo_box_wheel(hwnd, orig_proc, GET_WHEEL_DELTA_WPARAM(wParam))) {
            return 0;
        }
    }
    return CallWindowProcA(orig_proc, hwnd, msg, wParam, lParam);
}

static void settings_refresh_safeguards_ui(HWND hwnd, SettingsModalData *data) {
    if (!data || !data->hwnd_combo_safeguard) return;
    int cur_sel = data->cur_safeguard_idx;
    if (cur_sel < 0) cur_sel = 0;
    if (cur_sel >= SETTINGS_SAFEGUARD_COUNT) cur_sel = SETTINGS_SAFEGUARD_COUNT - 1;

    SendMessage(data->hwnd_combo_safeguard, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < SETTINGS_SAFEGUARD_COUNT; ++i) {
        char item_str[96];
        settings_format_safeguard_item(item_str, sizeof(item_str), i, data->warn_session[i], data->warn_perm[i]);
        SendMessageA(data->hwnd_combo_safeguard, CB_ADDSTRING, 0, (LPARAM)item_str);
    }
    SendMessage(data->hwnd_combo_safeguard, CB_SETCURSEL, cur_sel, 0);

    bool is_perm = data->warn_perm[cur_sel];
    bool is_sess = data->warn_session[cur_sel] || is_perm;
    data->warn_session[cur_sel] = is_sess;

    if (data->hwnd_chk_mute_perm) {
        SetWindowLongPtrA(data->hwnd_chk_mute_perm, GWLP_USERDATA, (LONG_PTR)&data->warn_perm[cur_sel]);
        SendMessage(data->hwnd_chk_mute_perm, BM_SETCHECK, is_perm ? BST_CHECKED : BST_UNCHECKED, 0);
        InvalidateRect(data->hwnd_chk_mute_perm, NULL, TRUE);
    }
    if (data->hwnd_chk_mute_session) {
        SetWindowLongPtrA(data->hwnd_chk_mute_session, GWLP_USERDATA, (LONG_PTR)&data->warn_session[cur_sel]);
        SendMessage(data->hwnd_chk_mute_session, BM_SETCHECK, is_sess ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(data->hwnd_chk_mute_session, !is_perm);
        InvalidateRect(data->hwnd_chk_mute_session, NULL, TRUE);
    }

    if (data->hwnd_btn_reset_all_warn) {
        int muted_cnt = settings_count_muted_safeguards(data);
        char btn_text[48];
        if (muted_cnt > 0) {
            snprintf(btn_text, sizeof(btn_text), "Reset All (%d)", muted_cnt);
        } else {
            snprintf(btn_text, sizeof(btn_text), "Reset All");
        }
        SetWindowTextA(data->hwnd_btn_reset_all_warn, btn_text);
        InvalidateRect(data->hwnd_btn_reset_all_warn, NULL, TRUE);
    }
}

static void settings_compute_clay_in_view(const SettingsModalData *data, ZupatherClaySettingsLayout *clay, int *out_dy) {
    int cw = (data && data->view_w > 0) ? data->view_w : SETTINGS_DIALOG_W;
    int layout_w = cw - ((data && data->max_scroll > 0) ? 8 : 0);
    bool is_zl = (data && g_zulauncher_detected && data->link_mode_val == ZUMA_LINK_ZULAUNCHER);
    zupather_clay_layout_settings(layout_w, 0, g_zulauncher_detected, is_zl, clay);
    int dy = 8 - clay->rc_card_perf.top - (data ? data->scroll_y : 0);
    if (out_dy) *out_dy = dy;
}

static bool settings_get_scroll_geometry(const SettingsModalData *data, int *out_track_x, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    if (!data || data->max_scroll <= 0 || data->cards_content_h <= 0 || data->view_h <= 40) return false;
    int track_x = data->view_w - 8;
    int track_y = 6;
    int track_h = data->view_h - 12;
    if (track_h <= 20) return false;
    float vis_ratio = (float)data->view_h / (float)data->cards_content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 28) thumb_h = 28;
    if (thumb_h > track_h) thumb_h = track_h;
    float scroll_ratio = (float)data->scroll_y / (float)data->max_scroll;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;
    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));
    if (out_track_x) *out_track_x = track_x;
    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

static void settings_reposition_scroll_children(SettingsModalData *data) {
    if (!data || !data->hwnd_scroll_view) return;
    ZupatherClaySettingsLayout clay;
    int dy = 0;
    settings_compute_clay_in_view(data, &clay, &dy);

    #define MOVE_CHILD(hw, rc) do { \
        if (hw) SetWindowPos((hw), NULL, (rc).left, (rc).top + dy, (rc).right - (rc).left, (rc).bottom - (rc).top, SWP_NOZORDER | SWP_NOACTIVATE); \
    } while (0)
    #define MOVE_COMBO(hw, rc) do { \
        if (hw) SetWindowPos((hw), NULL, (rc).left, (rc).top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); \
    } while (0)

    MOVE_CHILD(data->hwnd_chk_direct_blit, clay.rc_chk_direct_blit);
    MOVE_CHILD(data->hwnd_chk_hud_cache, clay.rc_chk_hud_cache);
    MOVE_CHILD(data->hwnd_chk_smooth_scroll, clay.rc_chk_smooth_scroll);

    if (data->hwnd_edit_undo_limit) {
        int box_h = clay.rc_edit_undo_limit.bottom - clay.rc_edit_undo_limit.top;
        int edit_y = clay.rc_edit_undo_limit.top + (box_h - 16) / 2 + dy;
        SetWindowPos(data->hwnd_edit_undo_limit, NULL, clay.rc_edit_undo_limit.left + 3, edit_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    MOVE_COMBO(data->hwnd_combo_theme, clay.rc_combo_theme);
    MOVE_COMBO(data->hwnd_combo_auto_update, clay.rc_combo_auto_update);
    MOVE_CHILD(data->hwnd_chk_use_zuma_assets, clay.rc_chk_use_zuma_assets);
    if (g_zulauncher_detected) {
        bool is_zl = (data->link_mode_val == ZUMA_LINK_ZULAUNCHER);
        if (data->hwnd_combo_link_mode) {
            ShowWindow(data->hwnd_combo_link_mode, SW_SHOW);
            SetWindowPos(data->hwnd_combo_link_mode, NULL,
                         clay.rc_combo_link_mode.left, clay.rc_combo_link_mode.top + dy,
                         clay.rc_combo_link_mode.right - clay.rc_combo_link_mode.left, 24,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (data->hwnd_combo_zl_mod) {
            ShowWindow(data->hwnd_combo_zl_mod, is_zl ? SW_SHOW : SW_HIDE);
            if (is_zl) {
                SetWindowPos(data->hwnd_combo_zl_mod, NULL,
                             clay.rc_combo_zl_mod.left, clay.rc_combo_zl_mod.top + dy,
                             clay.rc_combo_zl_mod.right - clay.rc_combo_zl_mod.left, 24,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        if (data->hwnd_btn_change_zuma) {
            ShowWindow(data->hwnd_btn_change_zuma, is_zl ? SW_HIDE : SW_SHOW);
            if (!is_zl) MOVE_CHILD(data->hwnd_btn_change_zuma, clay.rc_btn_change_zuma);
        }
    } else {
        if (data->hwnd_combo_link_mode) ShowWindow(data->hwnd_combo_link_mode, SW_HIDE);
        if (data->hwnd_combo_zl_mod) ShowWindow(data->hwnd_combo_zl_mod, SW_HIDE);
        if (data->hwnd_btn_change_zuma) {
            ShowWindow(data->hwnd_btn_change_zuma, SW_SHOW);
            MOVE_CHILD(data->hwnd_btn_change_zuma, clay.rc_btn_change_zuma);
        }
    }

    MOVE_CHILD(data->hwnd_chk_show_grid, clay.rc_chk_show_grid);
    MOVE_CHILD(data->hwnd_chk_rolling_balls, clay.rc_chk_rolling_balls);
    MOVE_CHILD(data->hwnd_chk_3d_balls, clay.rc_chk_3d_balls);
    MOVE_CHILD(data->hwnd_chk_show_curve, clay.rc_chk_show_curve);
    MOVE_CHILD(data->hwnd_chk_show_skull, clay.rc_chk_show_skull);
    MOVE_CHILD(data->hwnd_chk_show_frog, clay.rc_chk_show_frog);
    MOVE_CHILD(data->hwnd_chk_show_coin, clay.rc_chk_show_coin);
    MOVE_CHILD(data->hwnd_chk_show_cutout, clay.rc_chk_show_cutout);
    MOVE_CHILD(data->hwnd_chk_show_sprite, clay.rc_chk_show_sprite);
    MOVE_CHILD(data->hwnd_chk_show_bgalpha, clay.rc_chk_show_bgalpha);
    MOVE_CHILD(data->hwnd_chk_colorblind, clay.rc_chk_colorblind);
    MOVE_CHILD(data->hwnd_chk_animate_media, clay.rc_chk_animate_media);

    MOVE_COMBO(data->hwnd_combo_safeguard, clay.rc_safeguard_combo);
    MOVE_CHILD(data->hwnd_chk_mute_session, clay.rc_safeguard_chk_session);
    MOVE_CHILD(data->hwnd_chk_mute_perm, clay.rc_safeguard_chk_perm);
    MOVE_CHILD(data->hwnd_btn_reset_all_warn, clay.rc_safeguard_btn_reset_all);

    #undef MOVE_CHILD
    #undef MOVE_COMBO
}

static void settings_invalidate_scroll_children(const SettingsModalData *data) {
    if (!data) return;
    HWND ctrls[] = {
        data->hwnd_chk_direct_blit,
        data->hwnd_chk_hud_cache,
        data->hwnd_chk_smooth_scroll,
        data->hwnd_edit_undo_limit,
        data->hwnd_combo_theme,
        data->hwnd_combo_auto_update,
        data->hwnd_chk_show_grid,
        data->hwnd_chk_rolling_balls,
        data->hwnd_chk_3d_balls,
        data->hwnd_chk_show_curve,
        data->hwnd_chk_show_skull,
        data->hwnd_chk_show_frog,
        data->hwnd_chk_show_coin,
        data->hwnd_chk_show_cutout,
        data->hwnd_chk_show_sprite,
        data->hwnd_chk_show_bgalpha,
        data->hwnd_chk_colorblind,
        data->hwnd_chk_animate_media,
        data->hwnd_chk_use_zuma_assets,
        data->hwnd_combo_link_mode,
        data->hwnd_combo_zl_mod,
        data->hwnd_btn_change_zuma,
        data->hwnd_combo_safeguard,
        data->hwnd_chk_mute_session,
        data->hwnd_chk_mute_perm,
        data->hwnd_btn_reset_all_warn
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); ++i) {
        if (ctrls[i] && IsWindow(ctrls[i])) {
            InvalidateRect(ctrls[i], NULL, TRUE);
        }
    }
}

static LRESULT CALLBACK SettingsScrollViewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsModalData *data = (SettingsModalData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    const ThemeColors *th = get_theme();
    bool is_dark = (g_current_theme == THEME_DARK);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
        case WM_MEASUREITEM:
        case WM_DRAWITEM:
        case WM_COMMAND:
        case WM_MOUSEWHEEL: {
            HWND dlg = GetParent(hwnd);
            if (dlg) return SendMessageA(dlg, msg, wParam, lParam);
            break;
        }

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            if (data && data->max_scroll > 0) {
                int mx = GET_X_LPARAM(lParam);
                int my = GET_Y_LPARAM(lParam);
                int tx = 0, ty = 0, th_s = 0, thumb_y = 0, thumb_h = 0;
                if (settings_get_scroll_geometry(data, &tx, &ty, &th_s, &thumb_y, &thumb_h) &&
                    mx >= tx - 6 && mx <= data->view_w && my >= ty && my <= ty + th_s) {
                    if (my < thumb_y || my > thumb_y + thumb_h) {
                        int travel = th_s - thumb_h;
                        if (travel > 0) {
                            float ratio = (float)(my - ty - thumb_h / 2) / (float)travel;
                            if (ratio < 0.0f) ratio = 0.0f;
                            if (ratio > 1.0f) ratio = 1.0f;
                            data->scroll_y = (int)roundf(ratio * (float)data->max_scroll);
                            g_ui_settings_scroll_y = data->scroll_y;
                            settings_reposition_scroll_children(data);
                            settings_get_scroll_geometry(data, &tx, &ty, &th_s, &thumb_y, &thumb_h);
                        }
                    }
                    data->is_dragging_scroll = true;
                    data->drag_scroll_mouse_y = my;
                    data->drag_scroll_start_y = data->scroll_y;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (data && data->is_dragging_scroll && data->max_scroll > 0) {
                int my = GET_Y_LPARAM(lParam);
                int tx = 0, ty = 0, th_s = 0, thumb_y = 0, thumb_h = 0;
                if (settings_get_scroll_geometry(data, &tx, &ty, &th_s, &thumb_y, &thumb_h)) {
                    int travel = th_s - thumb_h;
                    if (travel > 0) {
                        int dy_m = my - data->drag_scroll_mouse_y;
                        int new_s = data->drag_scroll_start_y + (int)roundf((float)dy_m * (float)data->max_scroll / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > data->max_scroll) new_s = data->max_scroll;
                        if (new_s != data->scroll_y) {
                            data->scroll_y = new_s;
                            g_ui_settings_scroll_y = new_s;
                            settings_reposition_scroll_children(data);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            break;
        }

        case WM_LBUTTONUP: {
            if (data && data->is_dragging_scroll) {
                data->is_dragging_scroll = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (!data || rc.right <= 0 || rc.bottom <= 0) {
                EndPaint(hwnd, &ps);
                return 0;
            }

            ZupatherClaySettingsLayout clay;
            int dy = 0;
            settings_compute_clay_in_view(data, &clay, &dy);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);
            SetBkMode(mem_dc, TRANSPARENT);

            #define SHIFT_RC(r) { (r).left, (r).top + dy, (r).right, (r).bottom + dy }

            /* Card 1: PERFORMANCE */
            draw_settings_card(mem_dc, clay.rc_card_perf.left, clay.rc_card_perf.top + dy,
                               clay.rc_card_perf.right - clay.rc_card_perf.left,
                               clay.rc_card_perf.bottom - clay.rc_card_perf.top,
                               "PERFORMANCE & GPU ACCELERATION", th, is_dark);
            SelectObject(mem_dc, g_font_primary_regular);
            SetTextColor(mem_dc, th->text_dim);
            RECT rc_d1 = SHIFT_RC(clay.rc_desc_direct_blit);
            RECT rc_d2 = SHIFT_RC(clay.rc_desc_hud_cache);
            RECT rc_d3 = SHIFT_RC(clay.rc_desc_smooth_scroll);
            DrawTextA(mem_dc, "Hardware block transfer (BitBlt). Eliminates CPU blend loops on opaque HUDs.", -1, &rc_d1, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
            DrawTextA(mem_dc, "Caches rendered HUD surfaces for zero-lag 60+ FPS zoom & scroll.", -1, &rc_d2, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
            DrawTextA(mem_dc, "Smoothly handles high-frequency wheel ticks on gaming and precision mice.", -1, &rc_d3, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

            /* Card 2: ACTION HISTORY */
            draw_settings_card(mem_dc, clay.rc_card_history.left, clay.rc_card_history.top + dy,
                               clay.rc_card_history.right - clay.rc_card_history.left,
                               clay.rc_card_history.bottom - clay.rc_card_history.top,
                               "ACTION HISTORY", th, is_dark);
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_regular);
            RECT rc_lu = SHIFT_RC(clay.rc_lbl_undo_limit);
            DrawTextA(mem_dc, "Snapshot History Limit:", -1, &rc_lu, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            RECT rc_edit_box = SHIFT_RC(clay.rc_edit_undo_limit);
            bool is_edit_focus = (GetFocus() == data->hwnd_edit_undo_limit);
            COLORREF box_bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
            COLORREF box_border = is_edit_focus ? (is_dark ? RGB(56, 189, 248) : RGB(37, 99, 235))
                                                : (is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194));
            HBRUSH br_edit_box = CreateSolidBrush(box_bg);
            HPEN pen_edit_box = CreatePen(PS_SOLID, 1, box_border);
            HBRUSH old_br_box = (HBRUSH)SelectObject(mem_dc, br_edit_box);
            HPEN old_pen_box = (HPEN)SelectObject(mem_dc, pen_edit_box);
            RoundRect(mem_dc, rc_edit_box.left, rc_edit_box.top, rc_edit_box.right, rc_edit_box.bottom, 4, 4);
            SelectObject(mem_dc, old_pen_box);
            SelectObject(mem_dc, old_br_box);
            DeleteObject(pen_edit_box);
            DeleteObject(br_edit_box);

            SetTextColor(mem_dc, th->text_secondary);
            RECT rc_uu = SHIFT_RC(clay.rc_unit_undo_limit);
            DrawTextA(mem_dc, "actions", -1, &rc_uu, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
            SetTextColor(mem_dc, th->text_dim);
            RECT rc_du = SHIFT_RC(clay.rc_desc_undo_limit);
            DrawTextA(mem_dc, "Maximum undo/redo states retained in memory (zero disk cache).", -1, &rc_du, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

            /* Card 3: WORKSPACE & ENVIRONMENT */
            draw_settings_card(mem_dc, clay.rc_card_workspace.left, clay.rc_card_workspace.top + dy,
                               clay.rc_card_workspace.right - clay.rc_card_workspace.left,
                               clay.rc_card_workspace.bottom - clay.rc_card_workspace.top,
                               "WORKSPACE & ENVIRONMENT", th, is_dark);
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_regular);
            RECT rc_lt = SHIFT_RC(clay.rc_lbl_theme);
            RECT rc_la = SHIFT_RC(clay.rc_lbl_auto_update);
            DrawTextA(mem_dc, "Theme:", -1, &rc_lt, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
            DrawTextA(mem_dc, "Auto-Update:", -1, &rc_la, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            if (g_zulauncher_detected) {
                RECT rc_lm = SHIFT_RC(clay.rc_lbl_link_mode);
                DrawTextA(mem_dc, "Link Mode:", -1, &rc_lm, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
                if (data->link_mode_val == ZUMA_LINK_ZULAUNCHER) {
                    RECT rc_lmod = SHIFT_RC(clay.rc_lbl_zl_mod);
                    DrawTextA(mem_dc, "Mod Target:", -1, &rc_lmod, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

                    char info_buf[MAX_PATH + 128];
                    const char *mname = (data->zl_mod_sel_idx > 0 && data->zl_mod_sel_idx <= data->zl_mod_count)
                        ? data->zl_mod_names[data->zl_mod_sel_idx - 1]
                        : "Vanilla Base";
                    if (g_zulauncher_patch[0]) {
                        snprintf(info_buf, sizeof(info_buf), "Active: %s (+ Patch: %s)", mname, g_zulauncher_patch);
                    } else {
                        snprintf(info_buf, sizeof(info_buf), "Active: %s", mname);
                    }
                    SetTextColor(mem_dc, th->text_accent_green);
                    SelectObject(mem_dc, g_font_mono_regular);
                    RECT rc_info = SHIFT_RC(clay.rc_txt_zl_info);
                    DrawTextA(mem_dc, info_buf, -1, &rc_info, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_PATH_ELLIPSIS | DT_NOPREFIX);
                } else {
                    RECT rc_lz = SHIFT_RC(clay.rc_lbl_zuma_dir);
                    DrawTextA(mem_dc, "Zuma Folder:", -1, &rc_lz, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

                    char zuma_disp[MAX_PATH];
                    if (g_zuma_ext_levels_dir[0]) {
                        snprintf(zuma_disp, sizeof(zuma_disp), "%s", g_zuma_ext_levels_dir);
                    } else {
                        snprintf(zuma_disp, sizeof(zuma_disp), "(No external Zuma folder configured)");
                    }
                    SetTextColor(mem_dc, g_zuma_ext_levels_dir[0] ? th->text_accent_green : th->text_secondary);
                    SelectObject(mem_dc, g_font_mono_regular);
                    RECT rc_tz = SHIFT_RC(clay.rc_txt_zuma_dir);
                    DrawTextA(mem_dc, zuma_disp, -1, &rc_tz, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_PATH_ELLIPSIS | DT_NOPREFIX);
                }
            } else {
                RECT rc_lz = SHIFT_RC(clay.rc_lbl_zuma_dir);
                DrawTextA(mem_dc, "Zuma Folder:", -1, &rc_lz, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

                char zuma_disp[MAX_PATH];
                if (g_has_zuma_dir && g_zuma_levels_dir[0]) {
                    snprintf(zuma_disp, sizeof(zuma_disp), "%s", g_zuma_levels_dir);
                } else {
                    snprintf(zuma_disp, sizeof(zuma_disp), "(No Zuma folder configured)");
                }
                SetTextColor(mem_dc, (g_has_zuma_dir && g_zuma_levels_dir[0]) ? th->text_accent_green : th->text_secondary);
                SelectObject(mem_dc, g_font_mono_regular);
                RECT rc_tz = SHIFT_RC(clay.rc_txt_zuma_dir);
                DrawTextA(mem_dc, zuma_disp, -1, &rc_tz, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_PATH_ELLIPSIS | DT_NOPREFIX);
            }

            /* Card 4: VIEWS & LAYER VISIBILITY */
            draw_settings_card(mem_dc, clay.rc_card_views.left, clay.rc_card_views.top + dy,
                               clay.rc_card_views.right - clay.rc_card_views.left,
                               clay.rc_card_views.bottom - clay.rc_card_views.top,
                               "VIEWS & LAYER VISIBILITY", th, is_dark);

            /* Card 5: NOTIFICATIONS & SAFEGUARDS */
            draw_settings_card(mem_dc, clay.rc_card_safeguards.left, clay.rc_card_safeguards.top + dy,
                               clay.rc_card_safeguards.right - clay.rc_card_safeguards.left,
                               clay.rc_card_safeguards.bottom - clay.rc_card_safeguards.top,
                               "NOTIFICATIONS & SAFEGUARDS", th, is_dark);
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_regular);
            RECT rc_sl = SHIFT_RC(clay.rc_safeguard_label);
            DrawTextA(mem_dc, "Safeguard Rule:", -1, &rc_sl, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

            #undef SHIFT_RC

            /* Custom slim vertical scrollbar when content exceeds viewport */
            int tx = 0, ty = 0, th_s = 0, thumb_y = 0, thumb_h = 0;
            if (settings_get_scroll_geometry(data, &tx, &ty, &th_s, &thumb_y, &thumb_h)) {
                COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
                HBRUSH tr_br = CreateSolidBrush(track_col);
                RECT rc_sb = { tx, ty, tx + 4, ty + th_s };
                FillRect(mem_dc, &rc_sb, tr_br);
                DeleteObject(tr_br);

                COLORREF thumb_col = is_dark
                    ? (data->is_dragging_scroll ? RGB(170, 178, 195) : RGB(90, 96, 110))
                    : (data->is_dragging_scroll ? RGB(95, 102, 115) : RGB(175, 180, 190));
                HBRUSH th_br = CreateSolidBrush(thumb_col);
                HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
                HPEN old_tp = (HPEN)SelectObject(mem_dc, th_pen);
                HBRUSH old_tb = (HBRUSH)SelectObject(mem_dc, th_br);
                RoundRect(mem_dc, tx, thumb_y, tx + 4, thumb_y + thumb_h, 4, 4);
                SelectObject(mem_dc, old_tb);
                SelectObject(mem_dc, old_tp);
                DeleteObject(th_br);
                DeleteObject(th_pen);
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK SettingsModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    SettingsModalData *data = (SettingsModalData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    bool is_dark = (g_current_theme == THEME_DARK);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (SettingsModalData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            if (!data) return 0;
            data->hwnd_dlg = hwnd;
            HINSTANCE hinst = GetModuleHandle(NULL);

            RECT rc_cli;
            GetClientRect(hwnd, &rc_cli);
            int cli_w = (rc_cli.right > 0) ? rc_cli.right : SETTINGS_DIALOG_W;
            int cli_h = (rc_cli.bottom > 0) ? rc_cli.bottom : 640;
            data->view_w = cli_w;
            data->view_h = cli_h - SETTINGS_HEADER_H - SETTINGS_FOOTER_H;
            if (data->view_h < 200) data->view_h = 200;

            ZupatherClaySettingsLayout clay_probe;
            zupather_clay_layout_settings(cli_w, 0, g_zulauncher_detected,
                                          g_zulauncher_detected && data->link_mode_val == ZUMA_LINK_ZULAUNCHER,
                                          &clay_probe);
            data->cards_content_h = clay_probe.cards_total_height;
            data->max_scroll = (data->cards_content_h > data->view_h) ? (data->cards_content_h - data->view_h) : 0;
            if (data->scroll_y < 0) data->scroll_y = 0;
            if (data->scroll_y > data->max_scroll) data->scroll_y = data->max_scroll;

            data->hwnd_scroll_view = CreateWindowA(
                "ZuPatherSettingsScrollView", "",
                WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                0, SETTINGS_HEADER_H, data->view_w, data->view_h,
                hwnd, (HMENU)5859, hinst, NULL
            );
            HWND card_parent = data->hwnd_scroll_view ? data->hwnd_scroll_view : hwnd;
            if (data->hwnd_scroll_view) {
                SetWindowLongPtrA(data->hwnd_scroll_view, GWLP_USERDATA, (LONG_PTR)data);
            }

            ZupatherClaySettingsLayout clay;
            int dy = 0;
            settings_compute_clay_in_view(data, &clay, &dy);

            #define MAKE_CHK(out_hw, id, text, rect, bool_ptr) \
                do { \
                    HWND chk = CreateWindowA("BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, \
                                            (rect).left, (rect).top + dy, (rect).right - (rect).left, (rect).bottom - (rect).top, \
                                            card_parent, (HMENU)(UINT_PTR)(id), hinst, NULL); \
                    SendMessage(chk, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE); \
                    SetWindowLongPtrA(chk, GWLP_USERDATA, (LONG_PTR)(bool_ptr)); \
                    s_orig_settings_chk_proc = (WNDPROC)SetWindowLongPtrA(chk, GWLP_WNDPROC, (LONG_PTR)SettingsChkSubclassProc); \
                    if (out_hw) *(out_hw) = chk; \
                } while (0)

            /* Section 1: Performance Checkboxes (Clay Layout) */
            MAKE_CHK(&data->hwnd_chk_direct_blit, ID_SETTINGS_CHK_DIRECT_BLIT,
                     "Direct Blit (Bypass CPU AlphaBlend on opaque HUDs)",
                     clay.rc_chk_direct_blit, &data->chk_direct_blit);
            MAKE_CHK(&data->hwnd_chk_hud_cache, ID_SETTINGS_CHK_HUD_CACHE,
                     "Offscreen HUD Surface Caching (60+ FPS Viewport)",
                     clay.rc_chk_hud_cache, &data->chk_hud_cache);
            MAKE_CHK(&data->hwnd_chk_smooth_scroll, ID_SETTINGS_CHK_SMOOTH_SCROLL,
                     "Smooth Mouse Wheel & Precision Event Coalescing",
                     clay.rc_chk_smooth_scroll, &data->chk_smooth_scroll);

            /* Section 2: Action History Edit Box (Clay Layout) */
            data->hwnd_btn_undo_dec = NULL;
            data->hwnd_btn_undo_inc = NULL;
            int box_w = clay.rc_edit_undo_limit.right - clay.rc_edit_undo_limit.left;
            int box_h = clay.rc_edit_undo_limit.bottom - clay.rc_edit_undo_limit.top;
            int edit_w = box_w - 6;
            int edit_h = 16;
            int edit_x = clay.rc_edit_undo_limit.left + 3;
            int edit_y = clay.rc_edit_undo_limit.top + (box_h - edit_h) / 2 + dy;
            data->hwnd_edit_undo_limit = CreateWindowExA(
                0, "EDIT", "64",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER,
                edit_x, edit_y,
                edit_w, edit_h,
                card_parent, (HMENU)ID_SETTINGS_EDIT_UNDO_LIMIT, hinst, NULL
            );
            SendMessage(data->hwnd_edit_undo_limit, WM_SETFONT, (WPARAM)(g_font_primary_bold ? g_font_primary_bold : g_font_primary_regular), TRUE);
            SendMessage(data->hwnd_edit_undo_limit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELONG(2, 2));
            s_orig_settings_edit_proc = (WNDPROC)SetWindowLongPtrA(data->hwnd_edit_undo_limit, GWLP_WNDPROC, (LONG_PTR)SettingsUndoEditSubclassProc);
            apply_control_dark_mode(data->hwnd_edit_undo_limit, is_dark);
            char cur_limit_str[32];
            snprintf(cur_limit_str, sizeof(cur_limit_str), "%d", data->undo_limit_val);
            SetWindowTextA(data->hwnd_edit_undo_limit, cur_limit_str);

            /* Section 3: Workspace & Environment (Clay Layout) */
            data->hwnd_combo_theme = CreateWindowA(
                "COMBOBOX", "",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                clay.rc_combo_theme.left, clay.rc_combo_theme.top + dy,
                clay.rc_combo_theme.right - clay.rc_combo_theme.left, 120,
                card_parent, (HMENU)ID_SETTINGS_COMBO_THEME, hinst, NULL
            );
            SendMessage(data->hwnd_combo_theme, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
            s_orig_settings_combo_proc = (WNDPROC)SetWindowLongPtrA(data->hwnd_combo_theme, GWLP_WNDPROC, (LONG_PTR)SettingsThemedComboSubclassProc);
            SendMessage(data->hwnd_combo_theme, CB_SETDROPPEDWIDTH, 156, 0);

            SendMessageA(data->hwnd_combo_theme, CB_ADDSTRING, 0, (LPARAM)"Light");
            SendMessageA(data->hwnd_combo_theme, CB_ADDSTRING, 0, (LPARAM)"Dark");
            SendMessageA(data->hwnd_combo_theme, CB_ADDSTRING, 0, (LPARAM)"Use System Default");
            int sel_th = (int)data->theme_pref_val;
            if (sel_th < 0 || sel_th > 2) {
                sel_th = (int)THEME_PREF_SYSTEM;
            }
            SendMessage(data->hwnd_combo_theme, CB_SETCURSEL, sel_th, 0);
            apply_control_dark_mode(data->hwnd_combo_theme, is_dark);

            data->hwnd_combo_auto_update = CreateWindowA(
                "COMBOBOX", "",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                clay.rc_combo_auto_update.left, clay.rc_combo_auto_update.top + dy,
                clay.rc_combo_auto_update.right - clay.rc_combo_auto_update.left, 120,
                card_parent, (HMENU)ID_SETTINGS_COMBO_AUTO_UPDATE, hinst, NULL
            );
            SendMessage(data->hwnd_combo_auto_update, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
            SetWindowLongPtrA(data->hwnd_combo_auto_update, GWLP_WNDPROC, (LONG_PTR)SettingsThemedComboSubclassProc);
            SendMessage(data->hwnd_combo_auto_update, CB_SETDROPPEDWIDTH, 176, 0);

            SendMessageA(data->hwnd_combo_auto_update, CB_ADDSTRING, 0, (LPARAM)"Off (Disabled)");
            SendMessageA(data->hwnd_combo_auto_update, CB_ADDSTRING, 0, (LPARAM)"Always Ask (Default)");
            SendMessageA(data->hwnd_combo_auto_update, CB_ADDSTRING, 0, (LPARAM)"Update Automatically");
            int sel_upd = (int)data->auto_update_mode_val;
            if (sel_upd < 0 || sel_upd > 2) sel_upd = (int)AUTO_UPDATE_ASK;
            SendMessage(data->hwnd_combo_auto_update, CB_SETCURSEL, sel_upd, 0);
            apply_control_dark_mode(data->hwnd_combo_auto_update, is_dark);

            MAKE_CHK(&data->hwnd_chk_use_zuma_assets, ID_SETTINGS_CHK_USE_ZUMA_ASSETS,
                     "Use Assets from Linked Zuma Folder",
                     clay.rc_chk_use_zuma_assets, &data->use_zuma_assets);

            if (g_zulauncher_detected) {
                data->hwnd_combo_link_mode = CreateWindowA(
                    "COMBOBOX", "",
                    WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                    clay.rc_combo_link_mode.left, clay.rc_combo_link_mode.top + dy,
                    clay.rc_combo_link_mode.right - clay.rc_combo_link_mode.left, 100,
                    card_parent, (HMENU)ID_SETTINGS_COMBO_LINK_MODE, hinst, NULL
                );
                SendMessage(data->hwnd_combo_link_mode, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
                SetWindowLongPtrA(data->hwnd_combo_link_mode, GWLP_WNDPROC, (LONG_PTR)SettingsThemedComboSubclassProc);
                SendMessageA(data->hwnd_combo_link_mode, CB_ADDSTRING, 0, (LPARAM)"ZuLauncher (Synced)");
                SendMessageA(data->hwnd_combo_link_mode, CB_ADDSTRING, 0, (LPARAM)"External Zuma Folder");
                SendMessage(data->hwnd_combo_link_mode, CB_SETCURSEL,
                            (data->link_mode_val == ZUMA_LINK_ZULAUNCHER) ? 0 : 1, 0);
                apply_control_dark_mode(data->hwnd_combo_link_mode, is_dark);

                data->hwnd_combo_zl_mod = CreateWindowA(
                    "COMBOBOX", "",
                    WS_CHILD | (data->link_mode_val == ZUMA_LINK_ZULAUNCHER ? WS_VISIBLE : 0) | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                    clay.rc_combo_zl_mod.left, clay.rc_combo_zl_mod.top + dy,
                    clay.rc_combo_zl_mod.right - clay.rc_combo_zl_mod.left, 220,
                    card_parent, (HMENU)ID_SETTINGS_COMBO_ZL_MOD, hinst, NULL
                );
                SendMessage(data->hwnd_combo_zl_mod, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
                SetWindowLongPtrA(data->hwnd_combo_zl_mod, GWLP_WNDPROC, (LONG_PTR)SettingsThemedComboSubclassProc);
                SendMessageA(data->hwnd_combo_zl_mod, CB_ADDSTRING, 0, (LPARAM)"(Vanilla / Base Game)");
                for (int mi = 0; mi < data->zl_mod_count; ++mi) {
                    SendMessageA(data->hwnd_combo_zl_mod, CB_ADDSTRING, 0, (LPARAM)data->zl_mod_names[mi]);
                }
                SendMessage(data->hwnd_combo_zl_mod, CB_SETCURSEL, data->zl_mod_sel_idx, 0);
                apply_control_dark_mode(data->hwnd_combo_zl_mod, is_dark);
            }

            data->hwnd_btn_change_zuma = CreateWindowA(
                "BUTTON", "Change...",
                WS_CHILD | ((!g_zulauncher_detected || data->link_mode_val != ZUMA_LINK_ZULAUNCHER) ? WS_VISIBLE : 0) | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_change_zuma.left, clay.rc_btn_change_zuma.top + dy,
                clay.rc_btn_change_zuma.right - clay.rc_btn_change_zuma.left,
                clay.rc_btn_change_zuma.bottom - clay.rc_btn_change_zuma.top,
                card_parent, (HMENU)ID_SETTINGS_BTN_CHANGE_ZUMA, hinst, NULL
            );

            /* Section 4: Views & Layer Visibility (Full 1:1 View Menu Parity) */
            MAKE_CHK(&data->hwnd_chk_show_grid, ID_SETTINGS_CHK_SHOW_GRID,
                     "Show Coordinate Grid", clay.rc_chk_show_grid, &data->show_grid);
            MAKE_CHK(&data->hwnd_chk_rolling_balls, ID_SETTINGS_CHK_ROLLING_BALLS,
                     "Show Rolling Balls", clay.rc_chk_rolling_balls, &data->show_rolling_balls);
            if (!g_has_canvas && data->hwnd_chk_rolling_balls) {
                EnableWindow(data->hwnd_chk_rolling_balls, FALSE);
            }
            MAKE_CHK(&data->hwnd_chk_3d_balls, ID_SETTINGS_CHK_3D_BALLS,
                     "3D Rolling Balls", clay.rc_chk_3d_balls, &data->rolling_balls_3d);
            MAKE_CHK(&data->hwnd_chk_show_curve, ID_SETTINGS_CHK_SHOW_CURVE,
                     "Show Curve", clay.rc_chk_show_curve, &data->show_curve);
            MAKE_CHK(&data->hwnd_chk_show_skull, ID_SETTINGS_CHK_SHOW_SKULL,
                     "Show Skull", clay.rc_chk_show_skull, &data->show_skull);
            MAKE_CHK(&data->hwnd_chk_show_frog, ID_SETTINGS_CHK_SHOW_FROG,
                     "Show Frog", clay.rc_chk_show_frog, &data->show_frog);
            MAKE_CHK(&data->hwnd_chk_show_coin, ID_SETTINGS_CHK_SHOW_COIN,
                     "Show Coin", clay.rc_chk_show_coin, &data->show_coin);
            MAKE_CHK(&data->hwnd_chk_show_cutout, ID_SETTINGS_CHK_SHOW_CUTOUT,
                     "Show Cutout", clay.rc_chk_show_cutout, &data->show_cutout);
            MAKE_CHK(&data->hwnd_chk_show_sprite, ID_SETTINGS_CHK_SHOW_SPRITE,
                     "Show Sprite", clay.rc_chk_show_sprite, &data->show_sprite);
            MAKE_CHK(&data->hwnd_chk_show_bgalpha, ID_SETTINGS_CHK_SHOW_BGALPHA,
                     "Show BackgroundAlpha", clay.rc_chk_show_bgalpha, &data->show_bgalpha);
            MAKE_CHK(&data->hwnd_chk_colorblind, ID_SETTINGS_CHK_COLORBLIND,
                     "Colorblind Mode", clay.rc_chk_colorblind, &data->colorblind_mode);
            MAKE_CHK(&data->hwnd_chk_animate_media, ID_SETTINGS_CHK_ANIMATE_MEDIA,
                     "Animate WebP & Spritesheet", clay.rc_chk_animate_media, &data->animate_media);

            /* Section 5: Safeguard Warnings Selector Matrix */
            data->hwnd_combo_safeguard = CreateWindowA(
                "COMBOBOX", "",
                WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP,
                clay.rc_safeguard_combo.left, clay.rc_safeguard_combo.top + dy,
                clay.rc_safeguard_combo.right - clay.rc_safeguard_combo.left, 240,
                card_parent, (HMENU)ID_SETTINGS_COMBO_SAFEGUARD_RULE, hinst, NULL
            );
            SendMessage(data->hwnd_combo_safeguard, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
            SetWindowLongPtrA(data->hwnd_combo_safeguard, GWLP_WNDPROC, (LONG_PTR)SettingsThemedComboSubclassProc);
            SendMessage(data->hwnd_combo_safeguard, CB_SETDROPPEDWIDTH, 380, 0);
            apply_control_dark_mode(data->hwnd_combo_safeguard, is_dark);

            MAKE_CHK(&data->hwnd_chk_mute_session, ID_SETTINGS_CHK_MUTE_SESSION, "Mute this session",
                     clay.rc_safeguard_chk_session, &data->warn_session[data->cur_safeguard_idx]);

            MAKE_CHK(&data->hwnd_chk_mute_perm, ID_SETTINGS_CHK_MUTE_PERM, "Mute permanently",
                     clay.rc_safeguard_chk_perm, &data->warn_perm[data->cur_safeguard_idx]);

            data->hwnd_btn_reset_all_warn = CreateWindowA(
                "BUTTON", "Reset All", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_safeguard_btn_reset_all.left, clay.rc_safeguard_btn_reset_all.top + dy,
                clay.rc_safeguard_btn_reset_all.right - clay.rc_safeguard_btn_reset_all.left,
                clay.rc_safeguard_btn_reset_all.bottom - clay.rc_safeguard_btn_reset_all.top,
                card_parent, (HMENU)ID_SETTINGS_BTN_RESET_ALL_WARN, hinst, NULL
            );

            settings_refresh_safeguards_ui(hwnd, data);

            /* Pinned Bottom Action Buttons (Direct Children of Dialog HWND) */
            int foot_y = cli_h - 38;
            int reset_w = clay.rc_btn_reset_defaults.right - clay.rc_btn_reset_defaults.left;
            int cancel_w = clay.rc_btn_cancel.right - clay.rc_btn_cancel.left;
            int save_w = clay.rc_btn_save.right - clay.rc_btn_save.left;
            data->hwnd_btn_reset = CreateWindowA(
                "BUTTON", "Reset Defaults", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                18, foot_y, reset_w, 28,
                hwnd, (HMENU)ID_SETTINGS_BTN_RESET, hinst, NULL
            );
            data->hwnd_btn_cancel = CreateWindowA(
                "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                cli_w - 18 - save_w - 10 - cancel_w, foot_y, cancel_w, 28,
                hwnd, (HMENU)ID_SETTINGS_BTN_CANCEL, hinst, NULL
            );
            data->hwnd_btn_save = CreateWindowA(
                "BUTTON", "Save & Apply", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                cli_w - 18 - save_w, foot_y, save_w, 28,
                hwnd, (HMENU)ID_SETTINGS_BTN_SAVE, hinst, NULL
            );

            #undef MAKE_CHK
            return 0;
        }

        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT mis = (LPMEASUREITEMSTRUCT)lParam;
            if (mis->CtlType == ODT_COMBOBOX && (mis->CtlID == ID_SETTINGS_COMBO_THEME || mis->CtlID == ID_SETTINGS_COMBO_AUTO_UPDATE || mis->CtlID == ID_SETTINGS_COMBO_SAFEGUARD_RULE || mis->CtlID == ID_SETTINGS_COMBO_LINK_MODE || mis->CtlID == ID_SETTINGS_COMBO_ZL_MOD)) {
                mis->itemHeight = 18;
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc_ctl = (HDC)wParam;
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
            COLORREF fg = is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45);
            SetBkColor(hdc_ctl, bg);
            SetTextColor(hdc_ctl, fg);
            static HBRUSH s_settings_lb_br_dark = NULL;
            static HBRUSH s_settings_lb_br_light = NULL;
            if (!s_settings_lb_br_dark) s_settings_lb_br_dark = CreateSolidBrush(RGB(32, 36, 44));
            if (!s_settings_lb_br_light) s_settings_lb_br_light = CreateSolidBrush(RGB(255, 255, 255));
            return (LRESULT)(is_dark ? s_settings_lb_br_dark : s_settings_lb_br_light);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wParam;
            COLORREF bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
            COLORREF fg = is_dark ? RGB(240, 243, 246) : RGB(20, 24, 32);
            SetBkColor(hdc, bg);
            SetTextColor(hdc, fg);
            static HBRUSH s_edit_brush = NULL;
            if (s_edit_brush) DeleteObject(s_edit_brush);
            s_edit_brush = CreateSolidBrush(bg);
            return (LRESULT)s_edit_brush;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, th->text_primary);
            return (LRESULT)GetStockObject(NULL_BRUSH);
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            /* 1. Dialog Background */
            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            SetBkMode(mem_dc, TRANSPARENT);

            /* 2. Pinned Header Banner */
            RECT rc_hdr_t = { 18, 10, rc.right - 18, 28 };
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_bold);
            DrawTextA(mem_dc, "Settings & Preferences", -1, &rc_hdr_t, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            RECT rc_hdr_s = { 18, 30, rc.right - 18, 46 };
            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "Configure viewport, layer visibility, history, workspace, and safeguards.", -1, &rc_hdr_s, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            COLORREF sep_col = is_dark ? RGB(55, 62, 75) : RGB(215, 220, 230);
            HPEN sep_pen = CreatePen(PS_SOLID, 1, sep_col);
            HPEN old_sp = (HPEN)SelectObject(mem_dc, sep_pen);
            MoveToEx(mem_dc, 0, SETTINGS_HEADER_H - 1, NULL);
            LineTo(mem_dc, rc.right, SETTINGS_HEADER_H - 1);
            MoveToEx(mem_dc, 0, rc.bottom - SETTINGS_FOOTER_H, NULL);
            LineTo(mem_dc, rc.right, rc.bottom - SETTINGS_FOOTER_H);
            SelectObject(mem_dc, old_sp);
            DeleteObject(sep_pen);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_COMBOBOX && (dis->CtlID == ID_SETTINGS_COMBO_THEME || dis->CtlID == ID_SETTINGS_COMBO_AUTO_UPDATE || dis->CtlID == ID_SETTINGS_COMBO_SAFEGUARD_RULE || dis->CtlID == ID_SETTINGS_COMBO_LINK_MODE || dis->CtlID == ID_SETTINGS_COMBO_ZL_MOD)) {
                if (dis->itemID == (UINT)-1) return TRUE;
                bool is_dark = (g_current_theme == THEME_DARK);
                bool is_sel = (dis->itemState & ODS_SELECTED) != 0;

                COLORREF base_bg = is_dark ? RGB(32, 36, 44) : RGB(255, 255, 255);
                draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, true, false, th->text_accent_blue, base_bg);

                char item_text[128] = {0};
                SendMessageA(dis->hwndItem, CB_GETLBTEXT, dis->itemID, (LPARAM)item_text);

                COLORREF text_col = is_sel
                    ? (is_dark ? RGB(255, 255, 255) : RGB(10, 35, 75))
                    : (is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45));
                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_col);
                HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));

                RECT rc_t = dis->rcItem;
                rc_t.left += 8;
                DrawTextA(dis->hDC, item_text, -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
                SelectObject(dis->hDC, old_f);
                return TRUE;
            }

            if (dis->CtlType == ODT_BUTTON) {
                if (dis->CtlID == ID_SETTINGS_BTN_UNDO_DEC || dis->CtlID == ID_SETTINGS_BTN_UNDO_INC) {
                    bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                    COLORREF bg_col = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    COLORREF border_col = is_pressed ? th->text_accent_blue : th->btn_border;
                    HBRUSH br = CreateSolidBrush(bg_col);
                    FillRect(dis->hDC, &dis->rcItem, br);
                    DeleteObject(br);
                    HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                    HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                    HBRUSH old_br = (HBRUSH)SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                    RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, 4, 4);
                    SelectObject(dis->hDC, old_br);
                    SelectObject(dis->hDC, old_pen);
                    DeleteObject(pen);
                    const char *sym = (dis->CtlID == ID_SETTINGS_BTN_UNDO_DEC) ? "-" : "+";
                    SetBkMode(dis->hDC, TRANSPARENT);
                    SetTextColor(dis->hDC, th->text_primary);
                    HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
                    DrawTextA(dis->hDC, sym, -1, &dis->rcItem, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                    SelectObject(dis->hDC, old_f);
                    return TRUE;
                }
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_save = (dis->CtlID == ID_SETTINGS_BTN_SAVE);

                COLORREF bg_col;
                COLORREF border_col;
                COLORREF text_col;

                if (is_save) {
                    bg_col = is_pressed ? ((g_current_theme == THEME_DARK) ? RGB(72, 145, 210) : RGB(18, 70, 140)) : th->text_accent_blue;
                    border_col = bg_col;
                    text_col = (g_current_theme == THEME_DARK) ? RGB(12, 15, 20) : RGB(255, 255, 255);
                } else {
                    bg_col = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    border_col = th->btn_border;
                    text_col = th->btn_text;
                }

                HBRUSH bg_brush = CreateSolidBrush(bg_col);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[48] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_col);
                HFONT hfont_btn = is_save ? g_font_primary_bold : g_font_primary_regular;
                if (!hfont_btn) hfont_btn = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                HFONT old_font = (HFONT)SelectObject(dis->hDC, hfont_btn);

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                SelectObject(dis->hDC, old_font);
                return TRUE;
            }
            break;
        }

        case WM_MOUSEWHEEL: {
            if (data) {
                POINT pt_scr = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
                RECT rc_sv_scr = {0};
                bool in_sv = true;
                if (data->hwnd_scroll_view && GetWindowRect(data->hwnd_scroll_view, &rc_sv_scr)) {
                    in_sv = (PtInRect(&rc_sv_scr, pt_scr) != 0);
                }
                if (in_sv) {
                    HWND combos[5] = {
                        data->hwnd_combo_theme,
                        data->hwnd_combo_auto_update,
                        data->hwnd_combo_link_mode,
                        data->hwnd_combo_zl_mod,
                        data->hwnd_combo_safeguard
                    };
                    for (int i = 0; i < 5; ++i) {
                        HWND c = combos[i];
                        if (c && SendMessageA(c, CB_GETDROPPEDSTATE, 0, 0) != 0) {
                            break; /* Do not steal wheel while a dropdown list is open */
                        }
                        if (c && IsWindowVisible(c) && IsWindowEnabled(c)) {
                            RECT rc_c;
                            GetWindowRect(c, &rc_c);
                            if (PtInRect(&rc_c, pt_scr)) {
                                SendMessageA(c, WM_MOUSEWHEEL, wParam, lParam);
                                return 0;
                            }
                        }
                    }
                    if (data->hwnd_edit_undo_limit && IsWindowVisible(data->hwnd_edit_undo_limit) &&
                        IsWindowEnabled(data->hwnd_edit_undo_limit)) {
                        RECT rc_e;
                        GetWindowRect(data->hwnd_edit_undo_limit, &rc_e);
                        if (PtInRect(&rc_e, pt_scr)) {
                            SendMessageA(data->hwnd_edit_undo_limit, WM_MOUSEWHEEL, wParam, lParam);
                            return 0;
                        }
                    }
                }
                if (data->max_scroll > 0 && data->hwnd_scroll_view) {
                    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                    if (delta != 0) {
                        int step = -(delta * 44) / 120;
                        if (step == 0) step = (delta > 0) ? -12 : 12;
                        int new_s = data->scroll_y + step;
                        if (new_s < 0) new_s = 0;
                        if (new_s > data->max_scroll) new_s = data->max_scroll;
                        if (new_s != data->scroll_y) {
                            data->scroll_y = new_s;
                            g_ui_settings_scroll_y = new_s;
                            settings_reposition_scroll_children(data);
                            InvalidateRect(data->hwnd_scroll_view, NULL, FALSE);
                        }
                        return 0;
                    }
                }
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (cmd == ID_SETTINGS_CHK_COLORBLIND && data) {
                if (data->colorblind_mode && !g_colorblind_mode && !data->warn_session[9] && !data->warn_perm[9]) {
                    g_suppress_warn_colorblind_session = data->warn_session[9];
                    g_suppress_warn_colorblind_perm    = data->warn_perm[9];
                    if (!show_colorblind_warning_dialog(hwnd)) {
                        data->colorblind_mode = false;
                        if (data->hwnd_chk_colorblind) {
                            SendMessage(data->hwnd_chk_colorblind, BM_SETCHECK, BST_UNCHECKED, 0);
                            InvalidateRect(data->hwnd_chk_colorblind, NULL, TRUE);
                        }
                    } else {
                        data->warn_session[9] = g_suppress_warn_colorblind_session;
                        data->warn_perm[9]    = g_suppress_warn_colorblind_perm;
                        settings_refresh_safeguards_ui(hwnd, data);
                    }
                }
#if defined(__APPLE__) || defined(__linux__)
                if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, FALSE);
                InvalidateRect(hwnd, NULL, FALSE);
#endif
                return 0;
            }
#if defined(__APPLE__) || defined(__linux__)
            if ((cmd == ID_SETTINGS_CHK_DIRECT_BLIT ||
                 cmd == ID_SETTINGS_CHK_HUD_CACHE ||
                 cmd == ID_SETTINGS_CHK_SMOOTH_SCROLL ||
                 cmd == ID_SETTINGS_CHK_SHOW_GRID ||
                 cmd == ID_SETTINGS_CHK_USE_ZUMA_ASSETS ||
                 (cmd >= ID_SETTINGS_CHK_SHOW_CURVE && cmd <= ID_SETTINGS_CHK_3D_BALLS)) && data) {
                if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, FALSE);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
#endif
            if (cmd == ID_SETTINGS_BTN_UNDO_DEC && data) {
                if (data->undo_limit_val > 16) {
                    data->undo_limit_val -= 16;
                    if (data->undo_limit_val < 16) data->undo_limit_val = 16;
                    char buf_num[32];
                    snprintf(buf_num, sizeof(buf_num), "%d", data->undo_limit_val);
                    if (data->hwnd_edit_undo_limit) SetWindowTextA(data->hwnd_edit_undo_limit, buf_num);
                }
            } else if (cmd == ID_SETTINGS_BTN_UNDO_INC && data) {
                if (data->undo_limit_val < 256) {
                    data->undo_limit_val += 16;
                    if (data->undo_limit_val > 256) data->undo_limit_val = 256;
                    char buf_num[32];
                    snprintf(buf_num, sizeof(buf_num), "%d", data->undo_limit_val);
                    if (data->hwnd_edit_undo_limit) SetWindowTextA(data->hwnd_edit_undo_limit, buf_num);
                }
            } else if (cmd == ID_SETTINGS_COMBO_THEME) {
                if (HIWORD(wParam) == CBN_SELCHANGE && data) {
                    int sel = (int)SendMessage(data->hwnd_combo_theme, CB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel <= 2) {
                        data->theme_pref_val = (AppThemePreference)sel;
                        bool new_dark = (sel == 1) || (sel == 2 && is_system_dark_mode()) || (sel == 0 ? false : (g_current_theme == THEME_DARK));
                        apply_control_dark_mode(data->hwnd_combo_theme, new_dark);
                        apply_control_dark_mode(data->hwnd_combo_auto_update, new_dark);
                        if (data->hwnd_combo_link_mode) apply_control_dark_mode(data->hwnd_combo_link_mode, new_dark);
                        if (data->hwnd_combo_zl_mod) apply_control_dark_mode(data->hwnd_combo_zl_mod, new_dark);
                        apply_control_dark_mode(data->hwnd_combo_safeguard, new_dark);
                        apply_control_dark_mode(data->hwnd_edit_undo_limit, new_dark);
                        update_window_theme_attributes(hwnd, new_dark);
                        if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, TRUE);
                        settings_invalidate_scroll_children(data);
                        InvalidateRect(hwnd, NULL, TRUE);
                    }
                }
            } else if (cmd == ID_SETTINGS_COMBO_AUTO_UPDATE) {
                if (HIWORD(wParam) == CBN_SELCHANGE && data) {
                    int sel = (int)SendMessage(data->hwnd_combo_auto_update, CB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel <= 2) {
                        data->auto_update_mode_val = (AutoUpdateMode)sel;
                        InvalidateRect(data->hwnd_combo_auto_update, NULL, TRUE);
                    }
                }
            } else if (cmd == ID_SETTINGS_COMBO_LINK_MODE) {
                if (HIWORD(wParam) == CBN_SELCHANGE && data && g_zulauncher_detected) {
                    int sel = (int)SendMessage(data->hwnd_combo_link_mode, CB_GETCURSEL, 0, 0);
                    data->link_mode_val = (sel == 0) ? ZUMA_LINK_ZULAUNCHER : ZUMA_LINK_EXTERNAL;
                    ZupatherClaySettingsLayout clay_recalc;
                    zupather_clay_layout_settings(data->view_w > 0 ? data->view_w : SETTINGS_DIALOG_W, 0,
                                                  true, data->link_mode_val == ZUMA_LINK_ZULAUNCHER, &clay_recalc);
                    data->cards_content_h = clay_recalc.cards_total_height;
                    data->max_scroll = (data->cards_content_h > data->view_h) ? (data->cards_content_h - data->view_h) : 0;
                    if (data->scroll_y > data->max_scroll) data->scroll_y = data->max_scroll;
                    settings_reposition_scroll_children(data);
                    if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, TRUE);
                    settings_invalidate_scroll_children(data);
                    InvalidateRect(hwnd, NULL, TRUE);
                }
            } else if (cmd == ID_SETTINGS_COMBO_ZL_MOD) {
                if (HIWORD(wParam) == CBN_SELCHANGE && data && g_zulauncher_detected) {
                    int sel = (int)SendMessage(data->hwnd_combo_zl_mod, CB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel <= data->zl_mod_count) {
                        data->zl_mod_sel_idx = sel;
                        if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, TRUE);
                        InvalidateRect(data->hwnd_combo_zl_mod, NULL, TRUE);
                    }
                }
            } else if (cmd == ID_SETTINGS_COMBO_SAFEGUARD_RULE) {
                if (HIWORD(wParam) == CBN_SELCHANGE && data) {
                    int sel = (int)SendMessage(data->hwnd_combo_safeguard, CB_GETCURSEL, 0, 0);
                    if (sel >= 0 && sel < SETTINGS_SAFEGUARD_COUNT) {
                        data->cur_safeguard_idx = sel;
                        g_ui_settings_safeguard_idx = sel;
                        bool is_perm = data->warn_perm[sel];
                        bool is_sess = data->warn_session[sel] || is_perm;
                        data->warn_session[sel] = is_sess;

                        SetWindowLongPtrA(data->hwnd_chk_mute_session, GWLP_USERDATA, (LONG_PTR)&data->warn_session[sel]);
                        SendMessage(data->hwnd_chk_mute_session, BM_SETCHECK, is_sess ? BST_CHECKED : BST_UNCHECKED, 0);
                        EnableWindow(data->hwnd_chk_mute_session, !is_perm);
                        InvalidateRect(data->hwnd_chk_mute_session, NULL, TRUE);

                        SetWindowLongPtrA(data->hwnd_chk_mute_perm, GWLP_USERDATA, (LONG_PTR)&data->warn_perm[sel]);
                        SendMessage(data->hwnd_chk_mute_perm, BM_SETCHECK, is_perm ? BST_CHECKED : BST_UNCHECKED, 0);
                        InvalidateRect(data->hwnd_chk_mute_perm, NULL, TRUE);
                    }
                }
            } else if (cmd == ID_SETTINGS_CHK_MUTE_SESSION) {
                if (data) {
                    int idx = data->cur_safeguard_idx;
                    if (idx >= 0 && idx < SETTINGS_SAFEGUARD_COUNT && !data->warn_perm[idx]) {
                        settings_refresh_safeguards_ui(hwnd, data);
                    }
                }
            } else if (cmd == ID_SETTINGS_CHK_MUTE_PERM) {
                if (data) {
                    int idx = data->cur_safeguard_idx;
                    if (idx >= 0 && idx < SETTINGS_SAFEGUARD_COUNT) {
                        if (data->warn_perm[idx]) {
                            data->warn_session[idx] = true;
                        }
                        settings_refresh_safeguards_ui(hwnd, data);
                    }
                }
            } else if (cmd == ID_SETTINGS_BTN_RESET_ALL_WARN) {
                if (data) {
                    for (int i = 0; i < SETTINGS_SAFEGUARD_COUNT; ++i) {
                        data->warn_session[i] = false;
                        data->warn_perm[i] = false;
                    }
                    settings_refresh_safeguards_ui(hwnd, data);
                }
            } else if (cmd == ID_SETTINGS_CHK_USE_ZUMA_ASSETS) {
                if (data) {
                    g_use_zuma_assets = data->use_zuma_assets;
                    reload_all_game_assets();
                    save_zuma_config();
                    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
                        InvalidateRect(g_hwnd_main, NULL, TRUE);
                        UpdateWindow(g_hwnd_main);
                    }
                }
            } else if (cmd == ID_SETTINGS_BTN_CHANGE_ZUMA) {
                handle_set_zuma_folder(hwnd);
                if (!IsWindow(hwnd)) return 0;
                if (data) {
                    g_use_zuma_assets = data->use_zuma_assets;
                    data->link_mode_val = g_zuma_link_mode;
                    if (data->hwnd_combo_link_mode) {
                        SendMessage(data->hwnd_combo_link_mode, CB_SETCURSEL,
                                    (data->link_mode_val == ZUMA_LINK_ZULAUNCHER) ? 0 : 1, 0);
                    }
                    settings_reposition_scroll_children(data);
                }
                reload_all_game_assets();
                if (g_hwnd_main && IsWindow(g_hwnd_main)) {
                    InvalidateRect(g_hwnd_main, NULL, TRUE);
                    UpdateWindow(g_hwnd_main);
                }
                InvalidateRect(hwnd, NULL, TRUE);
            } else if (cmd == ID_SETTINGS_BTN_RESET) {
                if (data) {
                    data->chk_direct_blit = true;
                    data->chk_hud_cache = true;
                    data->chk_smooth_scroll = true;
                    data->show_grid = true;
                    data->show_rolling_balls = false;
                    data->rolling_balls_3d = false;
                    data->show_curve = true;
                    data->show_skull = true;
                    data->show_frog = true;
                    data->show_coin = true;
                    data->show_cutout = true;
                    data->show_sprite = true;
                    data->show_bgalpha = true;
                    data->colorblind_mode = false;
                    data->animate_media = true;
                    data->use_zuma_assets = true;
                    data->link_mode_val = g_zulauncher_detected ? ZUMA_LINK_ZULAUNCHER : ZUMA_LINK_EXTERNAL;
                    if (data->hwnd_combo_link_mode) {
                        SendMessage(data->hwnd_combo_link_mode, CB_SETCURSEL,
                                    (data->link_mode_val == ZUMA_LINK_ZULAUNCHER) ? 0 : 1, 0);
                    }
                    settings_reposition_scroll_children(data);
                    data->theme_pref_val = THEME_PREF_SYSTEM;
                    if (data->hwnd_combo_theme) {
                        SendMessage(data->hwnd_combo_theme, CB_SETCURSEL, (WPARAM)THEME_PREF_SYSTEM, 0);
                        InvalidateRect(data->hwnd_combo_theme, NULL, TRUE);
                    }
                    data->auto_update_mode_val = AUTO_UPDATE_ASK;
                    if (data->hwnd_combo_auto_update) {
                        SendMessage(data->hwnd_combo_auto_update, CB_SETCURSEL, (WPARAM)AUTO_UPDATE_ASK, 0);
                        InvalidateRect(data->hwnd_combo_auto_update, NULL, TRUE);
                    }
                    if (data->hwnd_edit_undo_limit) SetWindowTextA(data->hwnd_edit_undo_limit, "64");

                    for (int i = 0; i < SETTINGS_SAFEGUARD_COUNT; ++i) {
                        data->warn_session[i] = false;
                        data->warn_perm[i] = false;
                    }
                    data->cur_safeguard_idx = 0;
                    g_ui_settings_safeguard_idx = 0;
                    settings_refresh_safeguards_ui(hwnd, data);

                    if (data->hwnd_scroll_view) InvalidateRect(data->hwnd_scroll_view, NULL, TRUE);
                    settings_invalidate_scroll_children(data);
                    InvalidateRect(hwnd, NULL, TRUE);
                }
            } else if (cmd == ID_SETTINGS_BTN_CANCEL) {
                if (data) data->is_done = true;
                DestroyWindow(hwnd);
            } else if (cmd == ID_SETTINGS_BTN_SAVE) {
                if (data) {
                    char buf[32] = {0};
                    if (data->hwnd_edit_undo_limit) {
                        GetWindowTextA(data->hwnd_edit_undo_limit, buf, sizeof(buf));
                    }
                    int lim = atoi(buf);
                    if (lim < 10) lim = 10;
                    if (lim > MAX_UNDO_STACK) lim = MAX_UNDO_STACK;

                    g_perf_direct_blit = data->chk_direct_blit;
                    g_perf_hud_cache = data->chk_hud_cache;
                    g_perf_smooth_scroll = data->chk_smooth_scroll;
                    g_show_grid = data->show_grid;
                    g_show_curve = data->show_curve;
                    g_show_skull = data->show_skull;
                    g_show_frog = data->show_frog;
                    g_show_coin = data->show_coin;
                    g_show_cutout = data->show_cutout;
                    g_show_sprite = data->show_sprite;
                    g_show_bgalpha = data->show_bgalpha;
                    g_animate_media = data->animate_media;
                    g_colorblind_mode = data->colorblind_mode;
                    g_3d_rolling_balls = data->rolling_balls_3d;
                    if (g_colorblind_mode) {
                        load_colorblind_symbols();
                    }
                    if (g_has_canvas && g_show_rolling_balls != data->show_rolling_balls) {
                        g_show_rolling_balls = data->show_rolling_balls;
                        sync_level_preview_state();
                        if (g_show_rolling_balls) {
                            g_preview_anim_distance = 0.0f;
                            g_preview_elapsed_ms = 0;
                            load_level_preview_assets();
                        }
                    }
                    zupather_deselect_hidden_objects();
                    hibernate_hidden_or_paused_media(g_animate_media, !g_animate_media);

                    bool old_use_assets = g_use_zuma_assets;
                    ZumaLinkMode old_link_mode = g_zuma_link_mode;
                    char old_zl_mod[128];
                    strncpy(old_zl_mod, g_zulauncher_mod, sizeof(old_zl_mod) - 1);
                    old_zl_mod[sizeof(old_zl_mod) - 1] = '\0';

                    g_use_zuma_assets = data->use_zuma_assets;
                    if (g_zulauncher_detected) {
                        g_zuma_link_mode = data->link_mode_val;
                        if (data->zl_mod_sel_idx > 0 && data->zl_mod_sel_idx <= data->zl_mod_count) {
                            strncpy(g_zulauncher_mod, data->zl_mod_names[data->zl_mod_sel_idx - 1], sizeof(g_zulauncher_mod) - 1);
                            g_zulauncher_mod[sizeof(g_zulauncher_mod) - 1] = '\0';
                        } else {
                            g_zulauncher_mod[0] = '\0';
                        }
                        zp_apply_zuma_link_state();
                    }
                    bool link_changed = (old_link_mode != g_zuma_link_mode) || (_stricmp(old_zl_mod, g_zulauncher_mod) != 0);
                    if (old_use_assets != g_use_zuma_assets || link_changed || g_use_zuma_assets) {
                        reload_all_game_assets();
                    }
                    if (link_changed) {
                        update_status_bar();
                    }

                    int sel_th = (int)SendMessage(data->hwnd_combo_theme, CB_GETCURSEL, 0, 0);
                    if (sel_th < 0 || sel_th > 2) sel_th = (int)THEME_PREF_SYSTEM;
                    AppThemePreference new_pref = (AppThemePreference)sel_th;

                    HWND parent = GetParent(hwnd);
                    if (parent && IsWindow(parent)) {
                        apply_theme_preference(parent, new_pref);
                    } else {
                        g_theme_preference = new_pref;
                        g_current_theme = (new_pref == THEME_PREF_SYSTEM)
                            ? (is_system_dark_mode() ? THEME_DARK : THEME_LIGHT)
                            : (new_pref == THEME_PREF_DARK ? THEME_DARK : THEME_LIGHT);
                    }

                    undo_set_history_limit(lim);
                    int sel_upd = (int)SendMessage(data->hwnd_combo_auto_update, CB_GETCURSEL, 0, 0);
                    if (sel_upd < 0 || sel_upd > 2) sel_upd = (int)AUTO_UPDATE_ASK;
                    g_auto_update_mode = (AutoUpdateMode)sel_upd;

                    g_suppress_warn_teleport_session      = data->warn_session[0];
                    g_suppress_warn_teleport_perm         = data->warn_perm[0];
                    g_suppress_warn_clump_trap_session    = data->warn_session[1];
                    g_suppress_warn_clump_trap_perm       = data->warn_perm[1];
                    g_suppress_warn_clump_loose_session   = data->warn_session[2];
                    g_suppress_warn_clump_loose_perm      = data->warn_perm[2];
                    g_suppress_warn_extra_paths_session   = data->warn_session[3];
                    g_suppress_warn_extra_paths_perm      = data->warn_perm[3];
                    g_suppress_warn_path_limit_session    = data->warn_session[4];
                    g_suppress_warn_path_limit_perm       = data->warn_perm[4];
                    g_suppress_warn_webp_session          = data->warn_session[5];
                    g_suppress_warn_webp_perm             = data->warn_perm[5];
                    g_suppress_warn_extreme_curve_session = data->warn_session[6];
                    g_suppress_warn_extreme_curve_perm    = data->warn_perm[6];
                    g_suppress_warn_priority_session      = data->warn_session[7];
                    g_suppress_warn_priority_perm         = data->warn_perm[7];
                    g_suppress_warn_extravar_session      = data->warn_session[8];
                    g_suppress_warn_extravar_perm         = data->warn_perm[8];
                    g_suppress_warn_colorblind_session    = data->warn_session[9];
                    g_suppress_warn_colorblind_perm       = data->warn_perm[9];
                    g_suppress_warn_zrdiff_session        = data->warn_session[10];
                    g_suppress_warn_zrdiff_perm           = data->warn_perm[10];

                    g_ui_settings_safeguard_idx = data->cur_safeguard_idx;
                    g_ui_settings_scroll_y      = data->scroll_y;

                    invalidate_hud_cache();
                    save_zuma_config();

                    if (parent && IsWindow(parent)) {
                        create_main_menu(parent);
                        InvalidateRect(parent, NULL, TRUE);
                        UpdateWindow(parent);
                    }
                    update_status_bar();

                    data->is_done = true;
                }
                DestroyWindow(hwnd);
            }
            break;
        }

        case WM_CLOSE: {
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_settings_dialog(HWND parent_hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_settings_class_registered = false;
    if (!s_settings_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = SettingsModalWndProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherSettingsModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);

        WNDCLASSA wc_sv;
        memset(&wc_sv, 0, sizeof(wc_sv));
        wc_sv.style         = CS_DBLCLKS;
        wc_sv.lpfnWndProc   = SettingsScrollViewWndProc;
        wc_sv.hInstance     = hinst;
        wc_sv.lpszClassName = "ZuPatherSettingsScrollView";
        wc_sv.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc_sv);
        s_settings_class_registered = true;
    }

    ZupatherClaySettingsLayout clay_calc;
    zupather_clay_layout_settings(SETTINGS_DIALOG_W, 0, g_zulauncher_detected,
                                  g_zulauncher_detected && g_zuma_link_mode == ZUMA_LINK_ZULAUNCHER,
                                  &clay_calc);
    int full_h = SETTINGS_HEADER_H + clay_calc.cards_total_height + SETTINGS_FOOTER_H;

    int work_h = GetSystemMetrics(SM_CYSCREEN);
    HMONITOR hmon = MonitorFromWindow((parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : GetDesktopWindow(),
                                      MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoA(hmon, &mi)) {
            int mh = mi.rcWork.bottom - mi.rcWork.top;
            if (mh > 200) work_h = mh;
        }
    }
    if (work_h <= 200) work_h = 720;
    int max_cli_h = work_h - 64;
    if (max_cli_h > 700) max_cli_h = 700;
    if (max_cli_h < 420) max_cli_h = 420;
    int cli_h = (full_h < max_cli_h) ? full_h : max_cli_h;

    RECT rc_dlg = { 0, 0, SETTINGS_DIALOG_W, cli_h };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int dlg_w = rc_dlg.right - rc_dlg.left;
    int dlg_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }

    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    SettingsModalData data;
    memset(&data, 0, sizeof(data));
    data.chk_direct_blit = g_perf_direct_blit;
    data.chk_hud_cache = g_perf_hud_cache;
    data.chk_smooth_scroll = g_perf_smooth_scroll;
    data.undo_limit_val = g_undo_limit;
    data.theme_pref_val = g_theme_preference;
    data.auto_update_mode_val = g_auto_update_mode;
    data.show_grid = g_show_grid;
    data.show_rolling_balls = g_has_canvas ? g_show_rolling_balls : false;
    data.rolling_balls_3d = g_3d_rolling_balls;
    data.show_curve = g_show_curve;
    data.show_skull = g_show_skull;
    data.show_frog = g_show_frog;
    data.show_coin = g_show_coin;
    data.show_cutout = g_show_cutout;
    data.show_sprite = g_show_sprite;
    data.show_bgalpha = g_show_bgalpha;
    data.colorblind_mode = g_colorblind_mode;
    data.animate_media = g_animate_media;
    data.use_zuma_assets = g_use_zuma_assets;
    data.link_mode_val = g_zulauncher_detected ? g_zuma_link_mode : ZUMA_LINK_EXTERNAL;
    data.zl_mod_count = g_zulauncher_detected ? zp_list_zulauncher_mods(data.zl_mod_names, 64) : 0;
    data.zl_mod_sel_idx = 0;
    if (g_zulauncher_detected && g_zulauncher_mod[0]) {
        for (int mi = 0; mi < data.zl_mod_count; ++mi) {
            if (_stricmp(data.zl_mod_names[mi], g_zulauncher_mod) == 0) {
                data.zl_mod_sel_idx = mi + 1;
                break;
            }
        }
    }

    data.warn_session[0] = g_suppress_warn_teleport_session;
    data.warn_perm[0]    = g_suppress_warn_teleport_perm;
    data.warn_session[1] = g_suppress_warn_clump_trap_session;
    data.warn_perm[1]    = g_suppress_warn_clump_trap_perm;
    data.warn_session[2] = g_suppress_warn_clump_loose_session;
    data.warn_perm[2]    = g_suppress_warn_clump_loose_perm;
    data.warn_session[3] = g_suppress_warn_extra_paths_session;
    data.warn_perm[3]    = g_suppress_warn_extra_paths_perm;
    data.warn_session[4] = g_suppress_warn_path_limit_session;
    data.warn_perm[4]    = g_suppress_warn_path_limit_perm;
    data.warn_session[5] = g_suppress_warn_webp_session;
    data.warn_perm[5]    = g_suppress_warn_webp_perm;
    data.warn_session[6] = g_suppress_warn_extreme_curve_session;
    data.warn_perm[6]    = g_suppress_warn_extreme_curve_perm;
    data.warn_session[7] = g_suppress_warn_priority_session;
    data.warn_perm[7]    = g_suppress_warn_priority_perm;
    data.warn_session[8] = g_suppress_warn_extravar_session;
    data.warn_perm[8]    = g_suppress_warn_extravar_perm;
    data.warn_session[9] = g_suppress_warn_colorblind_session;
    data.warn_perm[9]    = g_suppress_warn_colorblind_perm;
    data.warn_session[10] = g_suppress_warn_zrdiff_session;
    data.warn_perm[10]    = g_suppress_warn_zrdiff_perm;

    for (int i = 0; i < SETTINGS_SAFEGUARD_COUNT; ++i) {
        if (data.warn_perm[i]) data.warn_session[i] = true;
    }
    data.cur_safeguard_idx = (g_ui_settings_safeguard_idx >= 0 && g_ui_settings_safeguard_idx < SETTINGS_SAFEGUARD_COUNT)
                             ? g_ui_settings_safeguard_idx : 0;
    data.scroll_y = (g_ui_settings_scroll_y >= 0) ? g_ui_settings_scroll_y : 0;
    data.is_done = false;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME,
        "ZuPatherSettingsModal",
        "Settings & Preferences",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, dlg_w, dlg_h,
        parent_hwnd, NULL, hinst, &data
    );

    if (!hwnd_dlg) {
        if (parent_hwnd && IsWindow(parent_hwnd) && parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        return;
    }

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    SetFocus(hwnd_dlg);

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    /* Persist selected Safeguard Rule & scroll offset across closes (Save, Cancel, or Esc) */
    if (data.cur_safeguard_idx >= 0 && data.cur_safeguard_idx < SETTINGS_SAFEGUARD_COUNT) {
        g_ui_settings_safeguard_idx = data.cur_safeguard_idx;
    }
    g_ui_settings_scroll_y = (data.scroll_y >= 0) ? data.scroll_y : 0;
    save_zuma_config();

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
}


/* ========================================================================= */
/* ZuPather Auto-Updater & About Dialog System                               */
/* ========================================================================= */

static int zp_upd_strcasecmp(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool zp_ends_with_ci(const char *str, const char *suffix) {
    if (!str || !suffix) return false;
    size_t slen = strlen(str);
    size_t flen = strlen(suffix);
    if (slen < flen) return false;
    return zp_upd_strcasecmp(str + slen - flen, suffix) == 0;
}

static void zp_parse_version_numbers(
    const char *ver_str,
    int *major,
    int *minor,
    int *patch,
    int *build,
    bool *is_prerelease,
    char *pre_tag,
    size_t pre_cap
) {
    *major = 0; *minor = 0; *patch = 0; *build = 0;
    if (is_prerelease) *is_prerelease = false;
    if (pre_tag && pre_cap > 0) pre_tag[0] = '\0';
    if (!ver_str) return;

    while (*ver_str && (*ver_str == 'v' || *ver_str == 'V' || *ver_str == ' ' || *ver_str == '\t')) {
        ver_str++;
    }
    int nums[4] = {0, 0, 0, 0};
    int idx = 0;
    bool have_digit = false;
    while (*ver_str && idx < 4) {
        if (*ver_str >= '0' && *ver_str <= '9') {
            nums[idx] = nums[idx] * 10 + (*ver_str - '0');
            have_digit = true;
        } else if (*ver_str == '.' && have_digit && idx < 3) {
            idx++;
            have_digit = false;
        } else if (*ver_str == '-') {
            ver_str++;
            if (*ver_str && *ver_str != '+' && is_prerelease) {
                *is_prerelease = true;
                if (pre_tag && pre_cap > 0) {
                    size_t pi = 0;
                    while (*ver_str && *ver_str != '+' && *ver_str != ' ' && pi + 1 < pre_cap) {
                        pre_tag[pi++] = *ver_str++;
                    }
                    pre_tag[pi] = '\0';
                }
            }
            break;
        } else {
            break;
        }
        ver_str++;
    }
    *major = nums[0];
    *minor = nums[1];
    *patch = nums[2];
    *build = nums[3];
}

static int compare_semver_tags(const char *local_ver, const char *remote_ver) {
    int l_maj, l_min, l_pat, l_bld;
    int r_maj, r_min, r_pat, r_bld;
    bool l_pre = false, r_pre = false;
    char l_ptag[64] = {0}, r_ptag[64] = {0};
    zp_parse_version_numbers(local_ver, &l_maj, &l_min, &l_pat, &l_bld, &l_pre, l_ptag, sizeof(l_ptag));
    zp_parse_version_numbers(remote_ver, &r_maj, &r_min, &r_pat, &r_bld, &r_pre, r_ptag, sizeof(r_ptag));

    if (r_maj != l_maj) return (r_maj > l_maj) ? 1 : -1;
    if (r_min != l_min) return (r_min > l_min) ? 1 : -1;
    if (r_pat != l_pat) return (r_pat > l_pat) ? 1 : -1;
    if (r_bld != l_bld) return (r_bld > l_bld) ? 1 : -1;

    if (l_pre != r_pre) {
        return l_pre ? 1 : -1; /* Final release > pre-release */
    }
    if (l_pre && r_pre) {
        int c = zp_upd_strcasecmp(r_ptag, l_ptag);
        if (c != 0) return (c > 0) ? 1 : -1;
    }
    return 0;
}

/* ---- Pure-C RFC 6234 SHA-256 & SHA256SUMS.txt Verifier ---- */
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  data[64];
    size_t   datalen;
} ZPSha256Ctx;

static void zp_sha256_transform(ZPSha256Ctx *ctx, const uint8_t data[64]) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    uint32_t m[64];
    for (int i = 0, j = 0; i < 16; ++i, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) | ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) | ((uint32_t)data[j + 3]);
    }
    #define ZP_ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = ZP_ROTR(m[i - 15], 7) ^ ZP_ROTR(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = ZP_ROTR(m[i - 2], 17) ^ ZP_ROTR(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = ZP_ROTR(e, 6) ^ ZP_ROTR(e, 11) ^ ZP_ROTR(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k[i] + m[i];
        uint32_t S0 = ZP_ROTR(a, 2) ^ ZP_ROTR(a, 13) ^ ZP_ROTR(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    #undef ZP_ROTR
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void zp_sha256_init(ZPSha256Ctx *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
}

static void zp_sha256_update(ZPSha256Ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            zp_sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void zp_sha256_final(ZPSha256Ctx *ctx, uint8_t hash[32]) {
    size_t i = ctx->datalen;
    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80;
        while (i < 56) ctx->data[i++] = 0x00;
    } else {
        ctx->data[i++] = 0x80;
        while (i < 64) ctx->data[i++] = 0x00;
        zp_sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += (uint64_t)ctx->datalen * 8ULL;
    for (int j = 0; j < 8; ++j) {
        ctx->data[63 - j] = (uint8_t)(ctx->bitlen >> (8 * j));
    }
    zp_sha256_transform(ctx, ctx->data);
    for (int j = 0; j < 8; ++j) {
        hash[j * 4 + 0] = (uint8_t)((ctx->state[j] >> 24) & 0xFFu);
        hash[j * 4 + 1] = (uint8_t)((ctx->state[j] >> 16) & 0xFFu);
        hash[j * 4 + 2] = (uint8_t)((ctx->state[j] >> 8) & 0xFFu);
        hash[j * 4 + 3] = (uint8_t)(ctx->state[j] & 0xFFu);
    }
}

static bool zp_sha256_file(const char *path, char out_hex[65]) {
    if (!path || !out_hex) return false;
    out_hex[0] = '\0';
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    ZPSha256Ctx ctx;
    zp_sha256_init(&ctx);
    uint8_t buf[32768];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        zp_sha256_update(&ctx, buf, n);
    }
    bool io_err = (ferror(fp) != 0);
    fclose(fp);
    if (io_err) return false;
    uint8_t digest[32];
    zp_sha256_final(&ctx, digest);
    static const char hex_chars[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out_hex[i * 2 + 0] = hex_chars[(digest[i] >> 4) & 0x0F];
        out_hex[i * 2 + 1] = hex_chars[digest[i] & 0x0F];
    }
    out_hex[64] = '\0';
    return true;
}

static bool zp_parse_sha256sums(const char *sums_text, const char *asset_name, char out_expected_hex[65]) {
    if (!sums_text || !asset_name || !asset_name[0] || !out_expected_hex) return false;
    out_expected_hex[0] = '\0';

    const char *slash_a = strrchr(asset_name, '/');
    const char *bslash_a = strrchr(asset_name, '\\');
    const char *target_base = asset_name;
    if (slash_a && slash_a + 1 > target_base) target_base = slash_a + 1;
    if (bslash_a && bslash_a + 1 > target_base) target_base = bslash_a + 1;

    const char *p = sums_text;
    while (*p) {
        while (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *line_start = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        size_t line_len = (size_t)(p - line_start);
        if (line_len < 66) continue;

        bool hex_ok = true;
        char cand_hex[65];
        for (int i = 0; i < 64; ++i) {
            unsigned char c = (unsigned char)line_start[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                hex_ok = false;
                break;
            }
            cand_hex[i] = (char)tolower(c);
        }
        cand_hex[64] = '\0';
        if (!hex_ok) continue;
        if (line_start[64] != ' ' && line_start[64] != '\t') continue;

        const char *fn = line_start + 64;
        size_t rem = line_len - 64;
        while (rem > 0 && (*fn == ' ' || *fn == '\t' || *fn == '*')) {
            fn++;
            rem--;
        }
        while (rem > 0 && (fn[rem - 1] == ' ' || fn[rem - 1] == '\t')) rem--;
        if (rem == 0 || rem >= 256) continue;

        char fname_buf[256];
        memcpy(fname_buf, fn, rem);
        fname_buf[rem] = '\0';
        const char *fslash = strrchr(fname_buf, '/');
        const char *fbslash = strrchr(fname_buf, '\\');
        const char *fbase = fname_buf;
        if (fslash && fslash + 1 > fbase) fbase = fslash + 1;
        if (fbslash && fbslash + 1 > fbase) fbase = fbslash + 1;

        if (zp_upd_strcasecmp(fbase, target_base) == 0) {
            memcpy(out_expected_hex, cand_hex, 65);
            return true;
        }
    }
    return false;
}

/* ---- Depth-Aware JSON Parser (Immune to Nested Objects & Markdown Strings) ---- */
static const char *zp_json_skip_ws(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char *zp_json_skip_string(const char *p, const char *end) {
    if (p >= end || *p != '\"') return p;
    p++;
    while (p < end) {
        if (*p == '\\') {
            p += 2;
            continue;
        }
        if (*p == '\"') {
            return p + 1;
        }
        p++;
    }
    return end;
}

static const char *zp_json_find_matching_delim(const char *open_ptr, const char *end) {
    if (!open_ptr || open_ptr >= end) return open_ptr;
    char open_ch = *open_ptr;
    char close_ch = (open_ch == '{') ? '}' : ((open_ch == '[') ? ']' : '\0');
    if (!close_ch) return open_ptr;
    int depth = 0;
    const char *p = open_ptr;
    while (p < end) {
        if (*p == '\"') {
            p = zp_json_skip_string(p, end);
            continue;
        }
        if (*p == open_ch) depth++;
        else if (*p == close_ch) {
            depth--;
            if (depth == 0) return p + 1;
        }
        p++;
    }
    return end;
}

static bool zp_json_extract_string_at(const char *val_ptr, const char *end, char *out, size_t out_sz, bool unescape_nl) {
    if (!val_ptr || !out || out_sz == 0) return false;
    out[0] = '\0';
    const char *p = zp_json_skip_ws(val_ptr, end);
    if (p < end && *p == ':') p = zp_json_skip_ws(p + 1, end);
    if (p >= end || *p != '\"') return false;
    p++;
    size_t idx = 0;
    while (p < end && *p != '\"' && idx + 1 < out_sz) {
        if (*p == '\\') {
            p++;
            if (p >= end) break;
            if (*p == 'n') {
                if (unescape_nl) out[idx++] = '\n';
                else { out[idx++] = '\\'; if (idx + 1 < out_sz) out[idx++] = 'n'; }
            } else if (*p == 'r') {
                if (unescape_nl) out[idx++] = '\r';
            } else if (*p == 't') {
                out[idx++] = '\t';
            } else if (*p == 'u' && p + 4 < end) {
                unsigned int code = 0;
                bool valid_hex = true;
                for (int hi = 1; hi <= 4; ++hi) {
                    char hc = p[hi];
                    code <<= 4;
                    if (hc >= '0' && hc <= '9') code |= (unsigned int)(hc - '0');
                    else if (hc >= 'a' && hc <= 'f') code |= (unsigned int)(hc - 'a' + 10);
                    else if (hc >= 'A' && hc <= 'F') code |= (unsigned int)(hc - 'A' + 10);
                    else { valid_hex = false; break; }
                }
                if (valid_hex) {
                    if (code >= 0x20 && code <= 0x7E) {
                        out[idx++] = (char)code;
                    }
                    p += 4;
                } else {
                    out[idx++] = 'u';
                }
            } else {
                out[idx++] = *p;
            }
            p++;
        } else {
            out[idx++] = *p++;
        }
    }
    out[idx] = '\0';
    return (idx > 0);
}

static const char *zp_json_skip_value(const char *p, const char *end) {
    p = zp_json_skip_ws(p, end);
    if (p >= end) return end;
    if (*p == '\"') return zp_json_skip_string(p, end);
    if (*p == '{' || *p == '[') return zp_json_find_matching_delim(p, end);
    while (p < end && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

static const char *zp_json_find_key_in_object(const char *obj_start, const char *obj_end, const char *target_key) {
    if (!obj_start || !obj_end || obj_start >= obj_end || !target_key) return NULL;
    const char *p = zp_json_skip_ws(obj_start, obj_end);
    if (p >= obj_end || *p != '{') return NULL;
    p++;
    while (p < obj_end) {
        p = zp_json_skip_ws(p, obj_end);
        if (p >= obj_end || *p == '}') break;
        if (*p == ',') { p++; continue; }
        if (*p != '\"') { p++; continue; }

        char key_buf[128];
        bool ok = zp_json_extract_string_at(p, obj_end, key_buf, sizeof(key_buf), false);
        p = zp_json_skip_string(p, obj_end);
        p = zp_json_skip_ws(p, obj_end);
        if (p < obj_end && *p == ':') p++;
        const char *val_ptr = zp_json_skip_ws(p, obj_end);
        if (ok && strcmp(key_buf, target_key) == 0) {
            return val_ptr;
        }
        p = zp_json_skip_value(val_ptr, obj_end);
    }
    return NULL;
}

static bool zp_json_parse_release_root(
    const char *json_buf,
    size_t len,
    const char **out_obj_start,
    const char **out_obj_end,
    bool *out_has_obj
) {
    *out_obj_start = NULL;
    *out_obj_end = NULL;
    *out_has_obj = false;
    if (!json_buf || len == 0) return false;
    const char *end = json_buf + len;
    const char *p = zp_json_skip_ws(json_buf, end);
    if (p >= end) return false;

    if (*p == '{') {
        const char *obj_end = zp_json_find_matching_delim(p, end);
        *out_obj_start = p;
        *out_obj_end = obj_end;
        *out_has_obj = true;
        return true;
    }
    if (*p == '[') {
        const char *arr_end = zp_json_find_matching_delim(p, end);
        p = zp_json_skip_ws(p + 1, arr_end);
        if (p < arr_end && *p == ']') {
            /* Valid empty JSON array (e.g. GitLab 0 releases) */
            *out_has_obj = false;
            return true;
        }

        const char *best_start = NULL;
        const char *best_end = NULL;
        char best_tag[64] = {0};

        while (p < arr_end && *p != ']') {
            if (*p == ',') {
                p = zp_json_skip_ws(p + 1, arr_end);
                continue;
            }
            if (*p != '{') {
                p = zp_json_skip_value(p, arr_end);
                continue;
            }
            const char *obj_start = p;
            const char *obj_end = zp_json_find_matching_delim(p, arr_end);
            p = obj_end;

            /* Skip upcoming/unreleased GitLab entries */
            const char *v_up = zp_json_find_key_in_object(obj_start, obj_end, "upcoming_release");
            if (v_up && (size_t)(obj_end - v_up) >= 4 && strncmp(v_up, "true", 4) == 0) {
                continue;
            }

            char cand_tag[64] = {0};
            const char *v_tag = zp_json_find_key_in_object(obj_start, obj_end, "tag_name");
            bool has_tag = (v_tag && zp_json_extract_string_at(v_tag, obj_end, cand_tag, sizeof(cand_tag), false));

            if (!best_start) {
                best_start = obj_start;
                best_end = obj_end;
                if (has_tag) snprintf(best_tag, sizeof(best_tag), "%s", cand_tag);
            } else if (has_tag && (!best_tag[0] || compare_semver_tags(best_tag, cand_tag) > 0)) {
                best_start = obj_start;
                best_end = obj_end;
                snprintf(best_tag, sizeof(best_tag), "%s", cand_tag);
            }
        }

        if (best_start) {
            *out_obj_start = best_start;
            *out_obj_end = best_end;
            *out_has_obj = true;
            return true;
        }
        /* All items were upcoming releases or no valid release object found */
        *out_has_obj = false;
        return true;
    }
    return false;
}

#define ZP_PROVIDER_GITHUB 0
#define ZP_PROVIDER_GITLAB 1

typedef struct {
    HWND parent_hwnd;
    int  provider;
    bool is_manual;
    bool network_ok;
    bool has_release;
    bool update_available;
    char latest_tag[64];
    char release_title[128];
    char release_notes[2048];
    char html_url[512];
    char download_url[512];
    char asset_name[128];
    char sha256sums_url[512];
    char fallback_download_url[512];
    char fallback_asset_name[128];
    char fallback_sha256sums_url[512];
} UpdateCheckResult;

#if defined(_WIN32) && !defined(__APPLE__)
static uint16_t zp_zip_read_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t zp_zip_read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool zip_extract_file(const char *zip_path, const char *target_filename, const char *out_file_path) {
#if defined(HAVE_ZLIB)
    FILE *fp = fopen(zip_path, "rb");
    if (!fp) return false;

    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return false; }
    long file_size = ftell(fp);
    if (file_size < 22) { fclose(fp); return false; }

    long search_len = (file_size < 65557) ? file_size : 65557;
    long search_start = file_size - search_len;
    if (fseek(fp, search_start, SEEK_SET) != 0) { fclose(fp); return false; }

    uint8_t *search_buf = (uint8_t*)malloc((size_t)search_len);
    if (!search_buf) { fclose(fp); return false; }
    if (fread(search_buf, 1, (size_t)search_len, fp) != (size_t)search_len) {
        free(search_buf); fclose(fp); return false;
    }

    long eocd_pos = -1;
    for (long i = search_len - 22; i >= 0; i--) {
        if (search_buf[i] == 0x50 && search_buf[i+1] == 0x4B &&
            search_buf[i+2] == 0x05 && search_buf[i+3] == 0x06) {
            eocd_pos = search_start + i;
            break;
        }
    }
    if (eocd_pos < 0) {
        free(search_buf); fclose(fp); return false;
    }

    uint8_t eocd_hdr[22];
    if (fseek(fp, eocd_pos, SEEK_SET) != 0 || fread(eocd_hdr, 1, 22, fp) != 22) {
        free(search_buf); fclose(fp); return false;
    }
    free(search_buf);

    uint16_t num_entries = zp_zip_read_u16(eocd_hdr + 10);
    uint32_t cd_size = zp_zip_read_u32(eocd_hdr + 12);
    uint32_t cd_offset = zp_zip_read_u32(eocd_hdr + 16);

    if (cd_size == 0 || (uint64_t)cd_offset + (uint64_t)cd_size > (uint64_t)file_size) {
        fclose(fp); return false;
    }

    uint8_t *cd_buf = (uint8_t*)malloc(cd_size);
    if (!cd_buf) { fclose(fp); return false; }
    if (fseek(fp, (long)cd_offset, SEEK_SET) != 0 || fread(cd_buf, 1, cd_size, fp) != cd_size) {
        free(cd_buf); fclose(fp); return false;
    }

    uint32_t offset = 0;
    bool found = false;
    uint16_t method = 0;
    uint32_t crc = 0;
    uint32_t comp_size = 0;
    uint32_t uncomp_size = 0;
    uint32_t local_header_offset = 0;

    for (uint16_t e = 0; e < num_entries && offset + 46 <= cd_size; e++) {
        if (zp_zip_read_u32(cd_buf + offset) != 0x02014B50) break;
        method = zp_zip_read_u16(cd_buf + offset + 10);
        crc = zp_zip_read_u32(cd_buf + offset + 16);
        comp_size = zp_zip_read_u32(cd_buf + offset + 20);
        uncomp_size = zp_zip_read_u32(cd_buf + offset + 24);
        uint16_t fn_len = zp_zip_read_u16(cd_buf + offset + 28);
        uint16_t extra_len = zp_zip_read_u16(cd_buf + offset + 30);
        uint16_t comment_len = zp_zip_read_u16(cd_buf + offset + 32);
        local_header_offset = zp_zip_read_u32(cd_buf + offset + 42);

        if (offset + 46 + fn_len > cd_size) break;

        char entry_name[512] = {0};
        size_t cpy_len = (fn_len < sizeof(entry_name) - 1) ? fn_len : sizeof(entry_name) - 1;
        memcpy(entry_name, cd_buf + offset + 46, cpy_len);
        entry_name[cpy_len] = '\0';

        const char *base = strrchr(entry_name, '/');
        if (!base) base = strrchr(entry_name, '\\');
        base = base ? base + 1 : entry_name;

        if (zp_upd_strcasecmp(base, target_filename) == 0 && strstr(entry_name, "..") == NULL) {
            found = true;
            break;
        }

        offset += 46 + fn_len + extra_len + comment_len;
    }
    free(cd_buf);

    if (!found || uncomp_size == 0 || uncomp_size > 256u * 1024u * 1024u ||
        comp_size == 0 || (uint64_t)local_header_offset + 30ULL > (uint64_t)file_size) {
        fclose(fp); return false;
    }

    if (fseek(fp, (long)local_header_offset, SEEK_SET) != 0) { fclose(fp); return false; }
    uint8_t loc_hdr[30];
    if (fread(loc_hdr, 1, 30, fp) != 30 || zp_zip_read_u32(loc_hdr) != 0x04034B50) {
        fclose(fp); return false;
    }
    uint16_t loc_fn_len = zp_zip_read_u16(loc_hdr + 26);
    uint16_t loc_extra_len = zp_zip_read_u16(loc_hdr + 28);
    uint64_t data_offset = (uint64_t)local_header_offset + 30ULL + (uint64_t)loc_fn_len + (uint64_t)loc_extra_len;
    if (data_offset + (uint64_t)comp_size > (uint64_t)file_size) {
        fclose(fp); return false;
    }

    if (fseek(fp, (long)data_offset, SEEK_SET) != 0) { fclose(fp); return false; }

    uint8_t *comp_buf = (uint8_t*)malloc(comp_size);
    if (!comp_buf) { fclose(fp); return false; }
    if (fread(comp_buf, 1, comp_size, fp) != comp_size) {
        free(comp_buf); fclose(fp); return false;
    }
    fclose(fp);

    uint8_t *uncomp_buf = (uint8_t*)malloc(uncomp_size);
    if (!uncomp_buf) { free(comp_buf); return false; }

    if (method == 0) {
        if (comp_size != uncomp_size) {
            free(comp_buf); free(uncomp_buf); return false;
        }
        memcpy(uncomp_buf, comp_buf, uncomp_size);
    } else if (method == 8) {
        z_stream strm;
        memset(&strm, 0, sizeof(strm));
        strm.next_in = (Bytef*)comp_buf;
        strm.avail_in = comp_size;
        strm.next_out = (Bytef*)uncomp_buf;
        strm.avail_out = uncomp_size;

        if (inflateInit2(&strm, -15) != Z_OK) {
            free(comp_buf); free(uncomp_buf); return false;
        }
        int ret = inflate(&strm, Z_FINISH);
        uLong tot_out = strm.total_out;
        inflateEnd(&strm);
        if (ret != Z_STREAM_END || tot_out != uncomp_size) {
            free(comp_buf); free(uncomp_buf); return false;
        }
    } else {
        free(comp_buf); free(uncomp_buf); return false;
    }
    free(comp_buf);

    uint32_t calc_crc = crc32(0L, (const Bytef*)uncomp_buf, uncomp_size);
    if (calc_crc != crc) {
        free(uncomp_buf); return false;
    }

    FILE *fout = fopen(out_file_path, "wb");
    if (!fout) { free(uncomp_buf); return false; }
    size_t written = fwrite(uncomp_buf, 1, uncomp_size, fout);
    fclose(fout);
    free(uncomp_buf);

    return (written == uncomp_size);
#else
    (void)zip_path;
    (void)target_filename;
    (void)out_file_path;
    return false;
#endif
}
#endif

static bool zp_host_matches_domain(const char *host, const char *domain) {
    size_t hlen = strlen(host);
    size_t dlen = strlen(domain);
    if (hlen == dlen) return zp_upd_strcasecmp(host, domain) == 0;
    if (hlen > dlen + 1) {
        return host[hlen - dlen - 1] == '.' &&
               zp_upd_strcasecmp(host + (hlen - dlen), domain) == 0;
    }
    return false;
}

static bool zp_is_trusted_release_url(const char *url) {
    if (!url || strncasecmp(url, "https://", 8) != 0) return false;
    /* Reject control chars, spaces, or backslashes anywhere in URL */
    for (const unsigned char *s = (const unsigned char *)url; *s; ++s) {
        if (*s < 0x21 || *s >= 0x7F || *s == '\\') return false;
    }

    const char *host_start = url + 8;
    const char *host_end = host_start;
    while (*host_end && *host_end != '/' && *host_end != ':' && *host_end != '?' && *host_end != '#') {
        unsigned char c = (unsigned char)*host_end;
        /* Strictly allow RFC host characters only (blocks '@' userinfo spoofing) */
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) {
            return false;
        }
        host_end++;
    }
    if (*host_end == ':') {
        const char *port_p = host_end + 1;
        if (*port_p < '0' || *port_p > '9') return false;
        while (*port_p >= '0' && *port_p <= '9') port_p++;
        if (*port_p && *port_p != '/' && *port_p != '?' && *port_p != '#') return false;
    } else if (*host_end == '?' || *host_end == '#') {
        return false; /* No path after authority */
    }

    size_t hlen = (size_t)(host_end - host_start);
    if (hlen == 0 || hlen >= 256) return false;
    if (host_start[0] == '.' || host_end[-1] == '.' || strstr(host_start, "..") != NULL) {
        if (host_end[-1] == '.' || host_start[0] == '.') return false;
    }
    char host[256];
    memcpy(host, host_start, hlen);
    host[hlen] = '\0';
    if (strstr(host, "..") != NULL) return false;

    static const char *const k_allowed[] = {
        "github.com",
        "api.github.com",
        "githubusercontent.com",
        "gitlab.com",
        "gitlab-static.net",
        "storage.googleapis.com"
    };
    for (size_t i = 0; i < sizeof(k_allowed) / sizeof(k_allowed[0]); ++i) {
        if (zp_host_matches_domain(host, k_allowed[i])) return true;
    }
    return false;
}

static void score_and_pick_release_url(
    const char *cand_url,
    bool is_gitlab,
    int *best_score,
    char *best_url,
    size_t best_url_sz,
    char *best_name,
    size_t best_name_sz,
    int *best_sums_score,
    char *best_sums_url,
    size_t best_sums_sz
) {
    if (!cand_url || !cand_url[0]) return;
    if (is_gitlab && strstr(cand_url, "/-/archive/") != NULL) return;
    if (!zp_is_trusted_release_url(cand_url)) return;

    const char *slash = strrchr(cand_url, '/');
    const char *raw_name = slash ? slash + 1 : cand_url;
    if (!raw_name[0]) return;

    char clean_name[128] = {0};
    for (size_t i = 0; i < sizeof(clean_name) - 1 && raw_name[i] && raw_name[i] != '?' && raw_name[i] != '#'; i++) {
        clean_name[i] = raw_name[i];
    }
    if (!clean_name[0]) return;

    /* Capture SHA256SUMS manifest URLs */
    if (best_sums_url && best_sums_sz > 0 && best_sums_score) {
        int sscore = -1;
        if (zp_upd_strcasecmp(clean_name, "SHA256SUMS.txt") == 0) {
            sscore = 10;
        }
#if defined(_WIN32) && !defined(__APPLE__)
        else if (zp_upd_strcasecmp(clean_name, "SHA256SUMS-windows.txt") == 0) {
            sscore = 20;
        }
#endif
        if (sscore > *best_sums_score) {
            *best_sums_score = sscore;
            snprintf(best_sums_url, best_sums_sz, "%s", cand_url);
        }
    }

    /* Strictly ignore detached signatures, checksums, metadata, docs */
    if (zp_ends_with_ci(clean_name, ".asc") ||
        zp_ends_with_ci(clean_name, ".sig") ||
        zp_ends_with_ci(clean_name, ".sha256") ||
        zp_ends_with_ci(clean_name, ".sha512") ||
        zp_ends_with_ci(clean_name, ".sigstore") ||
        zp_ends_with_ci(clean_name, ".sigstore.json") ||
        zp_ends_with_ci(clean_name, ".json") ||
        zp_ends_with_ci(clean_name, ".txt") ||
        zp_ends_with_ci(clean_name, ".md") ||
        zp_ends_with_ci(clean_name, ".pem") ||
        zp_ends_with_ci(clean_name, ".pub")) {
        return;
    }

    char lower_name[128] = {0};
    for (size_t i = 0; i < sizeof(lower_name) - 1 && clean_name[i]; i++) {
        lower_name[i] = (char)tolower((unsigned char)clean_name[i]);
    }

    bool is_zip = zp_ends_with_ci(lower_name, ".zip");
    bool is_dmg = zp_ends_with_ci(lower_name, ".dmg");
    bool is_exe = zp_ends_with_ci(lower_name, ".exe");
    bool is_tgz = zp_ends_with_ci(lower_name, ".tar.gz");
    bool is_appimage = zp_ends_with_ci(lower_name, ".appimage");
    if (!is_zip && !is_dmg && !is_exe && !is_tgz && !is_appimage) {
        return;
    }

    int score = 0;
#if defined(__APPLE__)
    if (strstr(lower_name, "macos") || strstr(lower_name, "mac-") || strstr(lower_name, "darwin")) score += 100;
    if (is_tgz || is_zip || is_dmg) score += 50;
#if defined(__arm64__) || defined(__aarch64__)
    if (strstr(lower_name, "arm64") || strstr(lower_name, "aarch64")) score += 30;
    else if (strstr(lower_name, "universal")) score += 15;
    else if (strstr(lower_name, "x86_64") || strstr(lower_name, "intel") || strstr(lower_name, "amd64")) score -= 60;
#elif defined(__x86_64__) || defined(_M_X64)
    if (strstr(lower_name, "x86_64") || strstr(lower_name, "intel") || strstr(lower_name, "amd64")) score += 30;
    else if (strstr(lower_name, "universal")) score += 15;
    else if (strstr(lower_name, "arm64") || strstr(lower_name, "aarch64")) score -= 60;
#endif
    if (strstr(lower_name, "windows") || strstr(lower_name, "win32") || strstr(lower_name, "win64") ||
        is_exe || strstr(lower_name, "linux") || is_appimage) score -= 200;
#elif defined(__linux__)
    if (is_appimage) score += 120;
    if (strstr(lower_name, "linux") || strstr(lower_name, "x86_64")) score += 60;
    if (is_tgz) score += 40;
    if (strstr(lower_name, "windows") || strstr(lower_name, "win32") || strstr(lower_name, "win64") ||
        is_exe || strstr(lower_name, "macos") || strstr(lower_name, "mac-") || is_dmg) score -= 200;
#else
    if (strstr(lower_name, "windows") || strstr(lower_name, "win64") || strstr(lower_name, "win32")) score += 100;
    if (is_zip) score += 70;
    if (is_exe) score += 50;
    if (strstr(lower_name, "macos") || strstr(lower_name, "mac-") || strstr(lower_name, "darwin") ||
        strstr(lower_name, "linux") || is_appimage || is_tgz) score -= 200;
#endif
    if (is_gitlab && strstr(cand_url, "/packages/generic/") != NULL) {
        score += 5;
    }
    if (score > 0 && score > *best_score) {
        *best_score = score;
        snprintf(best_url, best_url_sz, "%s", cand_url);
        snprintf(best_name, best_name_sz, "%s", clean_name);
    }
}

static void select_best_release_asset(
    const char *rel_obj,
    const char *rel_end,
    int provider,
    char *out_url,
    size_t url_sz,
    char *out_name,
    size_t name_sz,
    char *out_sums_url,
    size_t sums_sz
) {
    if (out_url && url_sz > 0) out_url[0] = '\0';
    if (out_name && name_sz > 0) out_name[0] = '\0';
    if (out_sums_url && sums_sz > 0) out_sums_url[0] = '\0';
    if (!rel_obj || !rel_end || rel_end <= rel_obj) return;

    const char *assets_val = zp_json_find_key_in_object(rel_obj, rel_end, "assets");
    if (!assets_val) return;

    bool is_gitlab = (provider == ZP_PROVIDER_GITLAB);
    const char *arr_start = NULL;
    const char *arr_end = NULL;

    if (is_gitlab) {
        if (*assets_val != '{') return;
        const char *assets_end = zp_json_find_matching_delim(assets_val, rel_end);
        const char *links_val = zp_json_find_key_in_object(assets_val, assets_end, "links");
        if (!links_val || *links_val != '[') return;
        arr_start = links_val;
        arr_end = zp_json_find_matching_delim(links_val, assets_end);
    } else {
        if (*assets_val != '[') return;
        arr_start = assets_val;
        arr_end = zp_json_find_matching_delim(assets_val, rel_end);
    }

    int best_score = 0;
    int best_sums_score = -1;
    char best_url[512] = {0};
    char best_name[128] = {0};
    char best_sums_url[512] = {0};

    const char *p = zp_json_skip_ws(arr_start + 1, arr_end);
    while (p < arr_end && *p != ']') {
        if (*p == ',') {
            p = zp_json_skip_ws(p + 1, arr_end);
            continue;
        }
        if (*p != '{') {
            p = zp_json_skip_value(p, arr_end);
            continue;
        }
        const char *item_end = zp_json_find_matching_delim(p, arr_end);
        char cand_url[512] = {0};
        if (is_gitlab) {
            const char *v = zp_json_find_key_in_object(p, item_end, "direct_asset_url");
            if (!v || !zp_json_extract_string_at(v, item_end, cand_url, sizeof(cand_url), false)) {
                v = zp_json_find_key_in_object(p, item_end, "url");
                if (v) zp_json_extract_string_at(v, item_end, cand_url, sizeof(cand_url), false);
            }
        } else {
            const char *v = zp_json_find_key_in_object(p, item_end, "browser_download_url");
            if (v) zp_json_extract_string_at(v, item_end, cand_url, sizeof(cand_url), false);
        }

        if (cand_url[0]) {
            score_and_pick_release_url(cand_url, is_gitlab,
                                       &best_score, best_url, sizeof(best_url), best_name, sizeof(best_name),
                                       &best_sums_score, best_sums_url, sizeof(best_sums_url));
        }
        p = item_end;
    }

    if (best_score > 0 && out_url && out_name) {
        snprintf(out_url, url_sz, "%s", best_url);
        snprintf(out_name, name_sz, "%s", best_name);
    }
    if (best_sums_score >= 0 && out_sums_url && sums_sz > 0) {
        snprintf(out_sums_url, sums_sz, "%s", best_sums_url);
    }
}

#ifndef WM_APP_UPDATE_STATUS_TEXT
#define WM_APP_UPDATE_STATUS_TEXT (WM_APP + 102)
#endif

static HWND g_hwnd_update_status = NULL;
static char g_update_status_title[128] = "Checking for Updates";
static char g_update_status_msg[256] = "Connecting to GitHub Releases...";
static int  g_update_status_progress = -1; /* -1 for indeterminate, 0-100 for percentage */
static volatile LONG s_update_check_busy = 0;
static volatile LONG s_update_check_manual = 0;
static volatile LONG s_update_download_busy = 0;
static HWND s_about_btn_check_hwnd = NULL;

#if defined(__linux__) || defined(__APPLE__)
static void zp_atomic_store(volatile LONG *p, LONG v) {
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
}
static pthread_mutex_t s_upd_status_mutex = PTHREAD_MUTEX_INITIALIZER;
static void zp_upd_status_lock(void) { pthread_mutex_lock(&s_upd_status_mutex); }
static void zp_upd_status_unlock(void) { pthread_mutex_unlock(&s_upd_status_mutex); }
#else
static void zp_atomic_store(volatile LONG *p, LONG v) {
    InterlockedExchange(p, v);
}
static CRITICAL_SECTION s_upd_status_cs;
static volatile LONG s_upd_status_cs_init = 0;
static void zp_upd_status_lock(void) {
    if (s_upd_status_cs_init != 2) {
        if (InterlockedCompareExchange(&s_upd_status_cs_init, 1, 0) == 0) {
            InitializeCriticalSection(&s_upd_status_cs);
            zp_atomic_store(&s_upd_status_cs_init, 2);
        } else {
            while (s_upd_status_cs_init != 2) Sleep(0);
        }
    }
    EnterCriticalSection(&s_upd_status_cs);
}
static void zp_upd_status_unlock(void) { LeaveCriticalSection(&s_upd_status_cs); }
#endif

static LRESULT CALLBACK UpdateStatusModalProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_APP_UPDATE_STATUS_TEXT:
            InvalidateRect(hwnd, NULL, TRUE);
            UpdateWindow(hwnd);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            char title_copy[128];
            char msg_copy[256];
            int  prog_copy;
            zp_upd_status_lock();
            snprintf(title_copy, sizeof(title_copy), "%s", g_update_status_title);
            snprintf(msg_copy, sizeof(msg_copy), "%s", g_update_status_msg);
            prog_copy = g_update_status_progress;
            zp_upd_status_unlock();

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            /* Fill background */
            COLORREF bg_col = (g_current_theme == THEME_DARK) ? RGB(22, 26, 33) : RGB(248, 250, 252);
            HBRUSH bg_brush = CreateSolidBrush(bg_col);
            FillRect(mem_dc, &rc, bg_brush);
            DeleteObject(bg_brush);

            /* Draw 1px border */
            COLORREF border_col = (g_current_theme == THEME_DARK) ? RGB(56, 68, 85) : RGB(203, 213, 225);
            HPEN border_pen = CreatePen(PS_SOLID, 1, border_col);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
            Rectangle(mem_dc, rc.left, rc.top, rc.right, rc.bottom);
            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);

            /* Clay layout calculation for UpdateStatusModal */
            bool has_progress = (prog_copy >= 0);
            ZupatherClayUpdateStatusLayout clay;
            zupather_clay_layout_update_status(rc.right, has_progress, &clay);

            /* Draw Icon circle (accent blue) */
            COLORREF icon_bg = th->text_accent_blue;
            HBRUSH icon_brush = CreateSolidBrush(icon_bg);
            HPEN icon_pen = CreatePen(PS_SOLID, 1, icon_bg);
            HBRUSH old_icon_br = (HBRUSH)SelectObject(mem_dc, icon_brush);
            HPEN old_icon_pen = (HPEN)SelectObject(mem_dc, icon_pen);
            Ellipse(mem_dc, clay.rc_badge.left, clay.rc_badge.top, clay.rc_badge.right, clay.rc_badge.bottom);
            SelectObject(mem_dc, old_icon_br);
            SelectObject(mem_dc, old_icon_pen);
            DeleteObject(icon_brush);
            DeleteObject(icon_pen);

            /* Draw 'i' inside circle */
            SetBkMode(mem_dc, TRANSPARENT);
            SetTextColor(mem_dc, RGB(255, 255, 255));
            HFONT icon_font = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            HFONT old_f = (HFONT)SelectObject(mem_dc, icon_font);
            RECT rc_icon = clay.rc_badge;
            DrawTextA(mem_dc, "i", 1, &rc_icon, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Draw Title */
            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
            DrawTextA(mem_dc, title_copy, -1, &clay.rc_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            /* Draw Status message */
            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
            DrawTextA(mem_dc, msg_copy, -1, &clay.rc_msg, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

            /* Draw Progress bar if progress >= 0 */
            if (has_progress) {
                RECT rc_bar_bg = clay.rc_pbar;
                int bar_w = rc_bar_bg.right - rc_bar_bg.left;
                HBRUSH bar_bg_br = CreateSolidBrush((g_current_theme == THEME_DARK) ? RGB(35, 42, 54) : RGB(226, 232, 240));
                FillRect(mem_dc, &rc_bar_bg, bar_bg_br);
                DeleteObject(bar_bg_br);

                HPEN pbd_pen = CreatePen(PS_SOLID, 1, (g_current_theme == THEME_DARK) ? RGB(55, 65, 80) : RGB(200, 210, 225));
                HPEN old_p = (HPEN)SelectObject(mem_dc, pbd_pen);
                HBRUSH old_null_br = (HBRUSH)SelectObject(mem_dc, GetStockObject(NULL_BRUSH));
                Rectangle(mem_dc, rc_bar_bg.left, rc_bar_bg.top, rc_bar_bg.right, rc_bar_bg.bottom);
                SelectObject(mem_dc, old_null_br);
                SelectObject(mem_dc, old_p);
                DeleteObject(pbd_pen);

                int pct_clamped = (prog_copy > 100) ? 100 : prog_copy;
                int fill_w = (int)((double)(bar_w - 4) * ((double)pct_clamped / 100.0));
                if (fill_w > bar_w - 4) fill_w = bar_w - 4;
                if (fill_w > 0) {
                    RECT rc_bar_fill = {rc_bar_bg.left + 2, rc_bar_bg.top + 2, rc_bar_bg.left + 2 + fill_w, rc_bar_bg.bottom - 2};
                    HBRUSH bar_fill_br = CreateSolidBrush(th->text_accent_blue);
                    FillRect(mem_dc, &rc_bar_fill, bar_fill_br);
                    DeleteObject(bar_fill_br);
                }

                char pct_str[32];
                snprintf(pct_str, sizeof(pct_str), "%d%%", pct_clamped);
                SetTextColor(mem_dc, RGB(255, 255, 255));
                HFONT pfont = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");
                HFONT old_pf = (HFONT)SelectObject(mem_dc, pfont ? pfont : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
                DrawTextA(mem_dc, pct_str, -1, &rc_bar_bg, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
                SelectObject(mem_dc, old_pf);
                if (pfont) DeleteObject(pfont);
            }

            SelectObject(mem_dc, old_f);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            zp_upd_status_lock();
            g_hwnd_update_status = NULL;
            zp_upd_status_unlock();
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void zp_pump_ui_events_preserve_quit(void) {
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) {
            PostQuitMessage((int)m.wParam);
            break;
        }
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

static void update_status_modal_show(HWND parent_hwnd, const char *title, const char *msg) {
    zp_upd_status_lock();
    if (title) {
        snprintf(g_update_status_title, sizeof(g_update_status_title), "%s", title);
    }
    if (msg) {
        snprintf(g_update_status_msg, sizeof(g_update_status_msg), "%s", msg);
    }
    g_update_status_progress = -1;
    HWND existing_hwnd = g_hwnd_update_status;
    zp_upd_status_unlock();

    if (existing_hwnd && IsWindow(existing_hwnd)) {
        InvalidateRect(existing_hwnd, NULL, TRUE);
        UpdateWindow(existing_hwnd);
        return;
    }

    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_status_class_registered = false;
    if (!s_status_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = UpdateStatusModalProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherUpdateStatusModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_status_class_registered = true;
    }

    ZupatherClayUpdateStatusLayout clay;
    zupather_clay_layout_update_status(420, false, &clay);
    int dlg_w = clay.dialog_width;
    int dlg_h = clay.dialog_height;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        GetWindowRect(g_hwnd_main, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }

    int x = rc_parent.left + ((rc_parent.right - rc_parent.left) - dlg_w) / 2;
    int y = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - dlg_h) / 2;

    HWND hwnd_owner = (parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : g_hwnd_main;

    HWND new_hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        "ZuPatherUpdateStatusModal",
        title ? title : "Checking for Updates",
        WS_POPUP | WS_VISIBLE,
        x, y, dlg_w, dlg_h,
        hwnd_owner, NULL, hinst, NULL
    );

    zp_upd_status_lock();
    g_hwnd_update_status = new_hwnd;
    zp_upd_status_unlock();

    if (new_hwnd) {
        UpdateWindow(new_hwnd);
    }
}

static void update_status_modal_set_text(const char *msg) {
    if (!msg) return;
    zp_upd_status_lock();
    snprintf(g_update_status_msg, sizeof(g_update_status_msg), "%s", msg);
    HWND h = g_hwnd_update_status;
    zp_upd_status_unlock();
    if (h && IsWindow(h)) {
        PostMessageA(h, WM_APP_UPDATE_STATUS_TEXT, 0, 0);
    }
}

static void update_status_modal_set_progress(int progress) {
    zp_upd_status_lock();
    int prev = g_update_status_progress;
    g_update_status_progress = progress;
    HWND h = g_hwnd_update_status;
    zp_upd_status_unlock();
    if (h && IsWindow(h)) {
        if ((prev >= 0) != (progress >= 0)) {
            ZupatherClayUpdateStatusLayout clay;
            zupather_clay_layout_update_status(420, progress >= 0, &clay);
            SetWindowPos(h, NULL, 0, 0, clay.dialog_width, clay.dialog_height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        PostMessageA(h, WM_APP_UPDATE_STATUS_TEXT, 0, 0);
    }
}

static void update_status_modal_close(void) {
    zp_upd_status_lock();
    HWND h = g_hwnd_update_status;
    g_hwnd_update_status = NULL;
    zp_upd_status_unlock();
    if (h && IsWindow(h)) {
        DestroyWindow(h);
    }
}

#if defined(__linux__)
/* ---- Linux In-Process Dynamic libcurl.so.4 HTTP Engine + Pure-C .tar.gz Extractor ---- */
#define ZP_CURL_GLOBAL_DEFAULT       3L
#define ZP_CURLOPT_WRITEDATA         10001
#define ZP_CURLOPT_URL               10002
#define ZP_CURLOPT_USERAGENT         10018
#define ZP_CURLOPT_HTTPHEADER        10023
#define ZP_CURLOPT_XFERINFODATA      10057
#define ZP_CURLOPT_CAINFO            10065
#define ZP_CURLOPT_PROTOCOLS_STR     10318
#define ZP_CURLOPT_REDIR_PROTOCOLS_STR 10319
#define ZP_CURLOPT_TIMEOUT           13L
#define ZP_CURLOPT_LOW_SPEED_LIMIT   19L
#define ZP_CURLOPT_LOW_SPEED_TIME    20L
#define ZP_CURLOPT_NOPROGRESS        43L
#define ZP_CURLOPT_FOLLOWLOCATION    52L
#define ZP_CURLOPT_SSL_VERIFYPEER    64L
#define ZP_CURLOPT_MAXREDIRS         68L
#define ZP_CURLOPT_CONNECTTIMEOUT    78L
#define ZP_CURLOPT_SSL_VERIFYHOST    81L
#define ZP_CURLOPT_NOSIGNAL          99L
#define ZP_CURLOPT_PROTOCOLS         181L
#define ZP_CURLOPT_REDIR_PROTOCOLS   182L
#define ZP_CURLPROTO_HTTPS           2L
#define ZP_CURLOPT_WRITEFUNCTION     20011
#define ZP_CURLOPT_XFERINFOFUNCTION  20219
#define ZP_CURLINFO_EFFECTIVE_URL    0x100001
#define ZP_CURLINFO_RESPONSE_CODE    0x200002

typedef void ZP_CURL;
struct zp_curl_slist { char *data; struct zp_curl_slist *next; };

typedef int  (*zp_fn_curl_global_init)(long flags);
typedef ZP_CURL *(*zp_fn_curl_easy_init)(void);
typedef int  (*zp_fn_curl_easy_setopt)(ZP_CURL *curl, int option, ...);
typedef int  (*zp_fn_curl_easy_perform)(ZP_CURL *curl);
typedef int  (*zp_fn_curl_easy_getinfo)(ZP_CURL *curl, int info, ...);
typedef void (*zp_fn_curl_easy_cleanup)(ZP_CURL *curl);
typedef struct zp_curl_slist *(*zp_fn_curl_slist_append)(struct zp_curl_slist *list, const char *str);
typedef void (*zp_fn_curl_slist_free_all)(struct zp_curl_slist *list);

static pthread_mutex_t s_zp_curl_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    bool initialized;
    bool available;
    void *dl;
    zp_fn_curl_global_init    global_init;
    zp_fn_curl_easy_init      easy_init;
    zp_fn_curl_easy_setopt    easy_setopt;
    zp_fn_curl_easy_perform   easy_perform;
    zp_fn_curl_easy_getinfo   easy_getinfo;
    zp_fn_curl_easy_cleanup   easy_cleanup;
    zp_fn_curl_slist_append   slist_append;
    zp_fn_curl_slist_free_all slist_free_all;
} s_zp_curl;

static bool zp_ensure_libcurl(void) {
    pthread_mutex_lock(&s_zp_curl_lock);
    if (!s_zp_curl.initialized) {
        s_zp_curl.initialized = true;
        const char *cands[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
        for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); ++i) {
            void *h = dlopen(cands[i], RTLD_LAZY | RTLD_LOCAL);
            if (!h) continue;
            s_zp_curl.global_init    = (zp_fn_curl_global_init)dlsym(h, "curl_global_init");
            s_zp_curl.easy_init      = (zp_fn_curl_easy_init)dlsym(h, "curl_easy_init");
            s_zp_curl.easy_setopt    = (zp_fn_curl_easy_setopt)dlsym(h, "curl_easy_setopt");
            s_zp_curl.easy_perform   = (zp_fn_curl_easy_perform)dlsym(h, "curl_easy_perform");
            s_zp_curl.easy_getinfo   = (zp_fn_curl_easy_getinfo)dlsym(h, "curl_easy_getinfo");
            s_zp_curl.easy_cleanup   = (zp_fn_curl_easy_cleanup)dlsym(h, "curl_easy_cleanup");
            s_zp_curl.slist_append   = (zp_fn_curl_slist_append)dlsym(h, "curl_slist_append");
            s_zp_curl.slist_free_all = (zp_fn_curl_slist_free_all)dlsym(h, "curl_slist_free_all");
            if (s_zp_curl.global_init && s_zp_curl.easy_init && s_zp_curl.easy_setopt &&
                s_zp_curl.easy_perform && s_zp_curl.easy_getinfo && s_zp_curl.easy_cleanup &&
                s_zp_curl.slist_append && s_zp_curl.slist_free_all) {
                s_zp_curl.dl = h;
                s_zp_curl.global_init(ZP_CURL_GLOBAL_DEFAULT);
                s_zp_curl.available = true;
                break;
            }
            dlclose(h);
        }
    }
    bool ok = s_zp_curl.available;
    pthread_mutex_unlock(&s_zp_curl_lock);
    return ok;
}

static void zp_linux_curl_set_security_and_ca(ZP_CURL *curl) {
    s_zp_curl.easy_setopt(curl, ZP_CURLOPT_NOSIGNAL, 1L);
    s_zp_curl.easy_setopt(curl, ZP_CURLOPT_SSL_VERIFYPEER, 1L);
    s_zp_curl.easy_setopt(curl, ZP_CURLOPT_SSL_VERIFYHOST, 2L);
    /* Force HTTPS only (set both modern _STR and legacy bitmask options; libcurl ignores unknown one) */
    (void)s_zp_curl.easy_setopt(curl, ZP_CURLOPT_PROTOCOLS, ZP_CURLPROTO_HTTPS);
    (void)s_zp_curl.easy_setopt(curl, ZP_CURLOPT_REDIR_PROTOCOLS, ZP_CURLPROTO_HTTPS);
    (void)s_zp_curl.easy_setopt(curl, ZP_CURLOPT_PROTOCOLS_STR, "https");
    (void)s_zp_curl.easy_setopt(curl, ZP_CURLOPT_REDIR_PROTOCOLS_STR, "https");

    const char *env_ca = getenv("CURL_CA_BUNDLE");
    if (!env_ca || !env_ca[0]) env_ca = getenv("SSL_CERT_FILE");
    if (env_ca && env_ca[0] && access(env_ca, R_OK) == 0) {
        s_zp_curl.easy_setopt(curl, ZP_CURLOPT_CAINFO, env_ca);
        return;
    }
    static const char *const k_ca_paths[] = {
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/ca-bundle.pem",
        "/etc/ssl/cert.pem"
    };
    for (size_t i = 0; i < sizeof(k_ca_paths) / sizeof(k_ca_paths[0]); ++i) {
        if (access(k_ca_paths[i], R_OK) == 0) {
            s_zp_curl.easy_setopt(curl, ZP_CURLOPT_CAINFO, k_ca_paths[i]);
            return;
        }
    }
}

static bool zp_linux_curl_verify_effective_url(ZP_CURL *curl) {
    const char *eff_url = NULL;
    if (s_zp_curl.easy_getinfo(curl, ZP_CURLINFO_EFFECTIVE_URL, &eff_url) == 0 && eff_url && eff_url[0]) {
        return zp_is_trusted_release_url(eff_url);
    }
    return false;
}

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
} ZPCurlMemBuf;

static size_t zp_curl_mem_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    ZPCurlMemBuf *mb = (ZPCurlMemBuf *)userdata;
    size_t add = size * nmemb;
    if (add == 0 || !mb || mb->len + add + 1 > mb->cap) return 0;
    memcpy(mb->buf + mb->len, ptr, add);
    mb->len += add;
    mb->buf[mb->len] = '\0';
    return add;
}

typedef struct {
    FILE    *fp;
    uint64_t dl_bytes;
    int64_t  expected_total;
    int      last_pct;
    DWORD    last_pump_tick;
} ZPLinuxDlCtx;

static size_t zp_curl_file_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    ZPLinuxDlCtx *ctx = (ZPLinuxDlCtx *)userdata;
    size_t total = size * nmemb;
    if (total == 0 || !ctx || !ctx->fp) return 0;
    size_t w = fwrite(ptr, 1, total, ctx->fp);
    ctx->dl_bytes += (uint64_t)w;
    return w;
}

static int zp_curl_xfer_cb(void *clientp, int64_t dltotal, int64_t dlnow, int64_t ultotal, int64_t ulnow) {
    (void)ultotal; (void)ulnow;
    ZPLinuxDlCtx *ctx = (ZPLinuxDlCtx *)clientp;
    if (!ctx) return 0;
    if (dltotal > 0) ctx->expected_total = dltotal;
    DWORD now = GetTickCount();
    if (now - ctx->last_pump_tick >= 50 || (dltotal > 0 && dlnow == dltotal)) {
        ctx->last_pump_tick = now;
        char msg[128];
        if (dltotal > 0) {
            int pct = (int)((double)dlnow * 100.0 / (double)dltotal);
            if (pct > 100) pct = 100;
            if (pct != ctx->last_pct) {
                ctx->last_pct = pct;
                update_status_modal_set_progress(pct);
            }
            snprintf(msg, sizeof(msg), "Downloading update: %llu KB / %llu KB...",
                     (unsigned long long)(dlnow / 1024), (unsigned long long)(dltotal / 1024));
        } else {
            snprintf(msg, sizeof(msg), "Downloading update: %llu KB...",
                     (unsigned long long)(dlnow / 1024));
        }
        update_status_modal_set_text(msg);
        zp_pump_ui_events_preserve_quit();
    }
    return 0;
}

static bool zp_linux_http_get_mem(const char *url, const char *accept_hdr, char *out_buf, size_t buf_cap, size_t *out_len, long *out_http_code) {
    if (!url || !out_buf || buf_cap < 2) return false;
    if (!zp_is_trusted_release_url(url)) return false;
    out_buf[0] = '\0';
    if (out_len) *out_len = 0;
    if (out_http_code) *out_http_code = 0;

    if (zp_ensure_libcurl()) {
        for (int attempt = 0; attempt < 2; ++attempt) {
            ZP_CURL *c = s_zp_curl.easy_init();
            if (!c) continue;
            ZPCurlMemBuf mb = { out_buf, 0, buf_cap };
            struct zp_curl_slist *hdrs = NULL;
            if (accept_hdr && accept_hdr[0]) {
                hdrs = s_zp_curl.slist_append(hdrs, accept_hdr);
            }
            zp_linux_curl_set_security_and_ca(c);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_URL, url);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_USERAGENT, "ZuPather-Updater/" ZUPATHER_VERSION_STR);
            if (hdrs) s_zp_curl.easy_setopt(c, ZP_CURLOPT_HTTPHEADER, hdrs);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_FOLLOWLOCATION, 1L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_MAXREDIRS, 6L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_CONNECTTIMEOUT, 8L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_TIMEOUT, 15L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_WRITEFUNCTION, zp_curl_mem_write_cb);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_WRITEDATA, &mb);

            int rc = s_zp_curl.easy_perform(c);
            long code = 0;
            s_zp_curl.easy_getinfo(c, ZP_CURLINFO_RESPONSE_CODE, &code);
            bool eff_ok = zp_linux_curl_verify_effective_url(c);
            if (hdrs) s_zp_curl.slist_free_all(hdrs);
            s_zp_curl.easy_cleanup(c);

            if (out_http_code) *out_http_code = code;
            if (rc == 0 && eff_ok && (code == 200 || code == 404)) {
                if (out_len) *out_len = mb.len;
                return true;
            }
            out_buf[0] = '\0';
            if (attempt == 0) usleep(400 * 1000);
        }
        return false;
    }

    /* In-process libcurl (via dlopen) only; do not spawn external CLI tools */
    (void)accept_hdr;
    if (out_buf && buf_cap > 0) out_buf[0] = '\0';
    if (out_len) *out_len = 0;
    if (out_http_code) *out_http_code = 0;
    return false;
}

static bool zp_linux_http_download_file(const char *url, const char *dst_path, uint64_t min_bytes) {
    if (!zp_is_trusted_release_url(url)) return false;
    for (int attempt = 1; attempt <= 3; ++attempt) {
        if (attempt > 1) {
            char rmsg[128];
            snprintf(rmsg, sizeof(rmsg), "Download interrupted, retrying (Attempt %d of 3)...", attempt);
            update_status_modal_set_text(rmsg);
            update_status_modal_set_progress(-1);
            zp_pump_ui_events_preserve_quit();
            usleep((useconds_t)(500 * attempt * 1000));
        }

        unlink(dst_path);
        int fd = open(dst_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
        FILE *fp = (fd >= 0) ? fdopen(fd, "wb") : NULL;
        if (!fp) {
            if (fd >= 0) close(fd);
            return false;
        }

        if (zp_ensure_libcurl()) {
            ZPLinuxDlCtx ctx;
            memset(&ctx, 0, sizeof(ctx));
            ctx.fp = fp;
            ctx.expected_total = -1;
            ctx.last_pct = -1;
            ctx.last_pump_tick = GetTickCount();

            ZP_CURL *c = s_zp_curl.easy_init();
            if (!c) { fclose(fp); unlink(dst_path); continue; }
            zp_linux_curl_set_security_and_ca(c);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_URL, url);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_USERAGENT, "ZuPather-Updater/" ZUPATHER_VERSION_STR);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_FOLLOWLOCATION, 1L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_MAXREDIRS, 8L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_CONNECTTIMEOUT, 15L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_TIMEOUT, 180L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_LOW_SPEED_LIMIT, 1024L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_LOW_SPEED_TIME, 25L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_WRITEFUNCTION, zp_curl_file_write_cb);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_WRITEDATA, &ctx);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_NOPROGRESS, 0L);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_XFERINFOFUNCTION, zp_curl_xfer_cb);
            s_zp_curl.easy_setopt(c, ZP_CURLOPT_XFERINFODATA, &ctx);

            int rc = s_zp_curl.easy_perform(c);
            long code = 0;
            s_zp_curl.easy_getinfo(c, ZP_CURLINFO_RESPONSE_CODE, &code);
            bool eff_ok = zp_linux_curl_verify_effective_url(c);
            s_zp_curl.easy_cleanup(c);
            fflush(fp);
            fsync(fileno(fp));
            fclose(fp);

            bool size_ok = (ctx.dl_bytes >= min_bytes) &&
                           (ctx.expected_total <= 0 || ctx.dl_bytes == (uint64_t)ctx.expected_total);
            if (rc == 0 && eff_ok && code == 200 && size_ok) {
                return true;
            }
            unlink(dst_path);
        } else {
            fclose(fp);
            unlink(dst_path);
            return false;
        }
    }
    return false;
}

typedef void *(*zp_fn_gzopen)(const char *path, const char *mode);
typedef int (*zp_fn_gzread)(void *file, void *buf, unsigned len);
typedef int (*zp_fn_gzclose)(void *file);
typedef int (*zp_fn_gzeof)(void *file);
typedef const char *(*zp_fn_gzerror)(void *file, int *errnum);

static uint64_t zp_tar_octal(const uint8_t *p, size_t n) {
    uint64_t v = 0;
    size_t i = 0;
    while (i < n && (p[i] == ' ' || p[i] == '\0')) ++i;
    while (i < n && p[i] >= '0' && p[i] <= '7') {
        v = (v << 3) | (uint64_t)(p[i] - '0');
        ++i;
    }
    return v;
}

static bool zp_tar_header_checksum_ok(const uint8_t hdr[512]) {
    bool has_digit = false;
    for (size_t i = 148; i < 156; ++i) {
        if (hdr[i] >= '0' && hdr[i] <= '7') { has_digit = true; break; }
    }
    if (!has_digit) return false;
    uint64_t expected = zp_tar_octal(hdr + 148, 8);
    uint64_t u_sum = 0;
    int64_t  s_sum = 0;
    for (size_t i = 0; i < 512; ++i) {
        uint8_t ub = (i >= 148 && i < 156) ? (uint8_t)' ' : hdr[i];
        int8_t  sb = (i >= 148 && i < 156) ? (int8_t)' '  : (int8_t)hdr[i];
        u_sum += (uint64_t)ub;
        s_sum += (int64_t)sb;
    }
    return (u_sum == expected) || (s_sum >= 0 && (uint64_t)s_sum == expected);
}

static int zp_gz_read_exact(zp_fn_gzread fn_read, void *gz, uint8_t *dst, size_t n) {
    size_t got = 0;
    while (got < n) {
        int r = fn_read(gz, dst + got, (unsigned)(n - got));
        if (r <= 0) return (got == 0) ? 0 : -1;
        got += (size_t)r;
    }
    return 1;
}

static bool zp_linux_extract_targz_appimage(const char *tgz_path, const char *out_path, char *out_err, size_t err_cap) {
    if (out_err && err_cap > 0) out_err[0] = '\0';
    void *zh = dlopen("libz.so.1", RTLD_LAZY);
    if (!zh) zh = dlopen("libz.so", RTLD_LAZY);
    if (!zh) {
        snprintf(out_err, err_cap, "libz.so.1 not available to extract .tar.gz update.");
        return false;
    }
    zp_fn_gzopen  p_gzopen  = (zp_fn_gzopen)dlsym(zh, "gzopen");
    zp_fn_gzread  p_gzread  = (zp_fn_gzread)dlsym(zh, "gzread");
    zp_fn_gzclose p_gzclose = (zp_fn_gzclose)dlsym(zh, "gzclose");
    zp_fn_gzeof   p_gzeof   = (zp_fn_gzeof)dlsym(zh, "gzeof");
    zp_fn_gzerror p_gzerror = (zp_fn_gzerror)dlsym(zh, "gzerror");
    if (!p_gzopen || !p_gzread || !p_gzclose || !p_gzeof || !p_gzerror) {
        dlclose(zh);
        snprintf(out_err, err_cap, "Required zlib symbols missing for .tar.gz extraction.");
        return false;
    }

    void *gz = p_gzopen(tgz_path, "rb");
    if (!gz) {
        dlclose(zh);
        snprintf(out_err, err_cap, "Failed to open downloaded .tar.gz package.");
        return false;
    }

    uint8_t hdr[512];
    uint8_t buf[32768];
    char long_name[2048] = {0};
    bool extracted = false;
    bool io_err = false;

    for (;;) {
        int hr = zp_gz_read_exact(p_gzread, gz, hdr, sizeof(hdr));
        if (hr <= 0) { if (hr < 0) io_err = true; break; }

        bool all_zero = true;
        for (size_t i = 0; i < sizeof(hdr); ++i) {
            if (hdr[i] != 0) { all_zero = false; break; }
        }
        if (all_zero) break;

        if (!zp_tar_header_checksum_ok(hdr)) {
            snprintf(out_err, err_cap, "TAR header checksum verification failed.");
            io_err = true;
            break;
        }

        uint64_t fsz = zp_tar_octal(hdr + 124, 12);
        uint8_t tflag = hdr[156];
        if (fsz > (512ULL * 1024ULL * 1024ULL)) {
            snprintf(out_err, err_cap, "Archive entry exceeds 512 MB safety limit.");
            io_err = true;
            break;
        }

        char name[2048] = {0};
        if (long_name[0]) {
            snprintf(name, sizeof(name), "%s", long_name);
            long_name[0] = '\0';
        } else {
            char n_part[101] = {0}, p_part[156] = {0};
            memcpy(n_part, hdr, 100);
            memcpy(p_part, hdr + 345, 155);
            if (p_part[0]) snprintf(name, sizeof(name), "%s/%s", p_part, n_part);
            else snprintf(name, sizeof(name), "%s", n_part);
        }
        if (strstr(name, "..") != NULL) {
            snprintf(out_err, err_cap, "Refused unsafe path traversal entry in archive.");
            io_err = true;
            break;
        }

        if (tflag == 'L' && fsz > 0 && fsz < sizeof(long_name)) {
            if (zp_gz_read_exact(p_gzread, gz, (uint8_t *)long_name, (size_t)fsz) != 1) {
                io_err = true; break;
            }
            long_name[fsz] = '\0';
            size_t pad = (512u - (size_t)(fsz % 512u)) % 512u;
            if (pad && zp_gz_read_exact(p_gzread, gz, hdr, pad) != 1) { io_err = true; break; }
            continue;
        }
        if (tflag == 'x' && fsz > 0 && fsz < 16384u) {
            char *pax = (char *)malloc((size_t)fsz + 1u);
            if (!pax) { io_err = true; break; }
            if (zp_gz_read_exact(p_gzread, gz, (uint8_t *)pax, (size_t)fsz) != 1) {
                free(pax); io_err = true; break;
            }
            pax[fsz] = '\0';
            size_t pad = (512u - (size_t)(fsz % 512u)) % 512u;
            if (pad && zp_gz_read_exact(p_gzread, gz, hdr, pad) != 1) {
                free(pax); io_err = true; break;
            }
            const char *pp = pax;
            const char *pe = pax + fsz;
            while (pp < pe) {
                const char *sp = (const char *)memchr(pp, ' ', (size_t)(pe - pp));
                const char *nl = (const char *)memchr(pp, '\n', (size_t)(pe - pp));
                if (!nl) break;
                if (sp && sp < nl && (size_t)(nl - (sp + 1)) > 5 && strncmp(sp + 1, "path=", 5) == 0) {
                    const char *val = sp + 6;
                    size_t vlen = (size_t)(nl - val);
                    if (vlen > 0 && vlen < sizeof(long_name)) {
                        memcpy(long_name, val, vlen);
                        long_name[vlen] = '\0';
                    }
                }
                pp = nl + 1;
            }
            free(pax);
            continue;
        }

        bool is_reg = (tflag == '0' || tflag == '\0');
        if (is_reg && fsz >= 512u * 1024u && zp_ends_with_ci(name, ".AppImage")) {
            unlink(out_path);
            int fd = open(out_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0755);
            FILE *out = (fd >= 0) ? fdopen(fd, "wb") : NULL;
            if (!out) {
                if (fd >= 0) close(fd);
                snprintf(out_err, err_cap, "Failed to create extracted AppImage file.");
                io_err = true;
                break;
            }
            uint64_t rem = fsz;
            while (rem > 0) {
                size_t chunk = rem > sizeof(buf) ? sizeof(buf) : (size_t)rem;
                if (zp_gz_read_exact(p_gzread, gz, buf, chunk) != 1 ||
                    fwrite(buf, 1, chunk, out) != chunk) {
                    io_err = true;
                    break;
                }
                rem -= chunk;
            }
            fflush(out);
            fsync(fileno(out));
            fclose(out);
            if (!io_err) extracted = true;
            break;
        }

        uint64_t skip = ((fsz + 511u) / 512u) * 512u;
        while (skip > 0) {
            size_t chunk = skip > sizeof(buf) ? sizeof(buf) : (size_t)skip;
            if (zp_gz_read_exact(p_gzread, gz, buf, chunk) != 1) { io_err = true; break; }
            skip -= chunk;
        }
        if (io_err) break;
    }

    int gz_errnum = 0;
    if (extracted && !io_err) {
        int r;
        while ((r = p_gzread(gz, buf, sizeof(buf))) > 0) {}
        if (r < 0) io_err = true;
        (void)p_gzerror(gz, &gz_errnum);
        if (gz_errnum != 0 || p_gzeof(gz) != 1) {
            io_err = true;
            if (!out_err[0]) {
                snprintf(out_err, err_cap, "Gzip CRC-32 / stream trailer verification failed.");
            }
        }
    }

    if (p_gzclose(gz) != 0) io_err = true;
    dlclose(zh);

    if (!extracted || io_err) {
        unlink(out_path);
        if (!out_err[0]) {
            snprintf(out_err, err_cap, io_err
                     ? "Corrupt or truncated .tar.gz archive (CRC mismatch)."
                     : "No valid .AppImage executable found inside .tar.gz archive.");
        }
        return false;
    }
    return true;
}

static bool zp_linux_verify_appimage(const char *path, bool require_appimage_magic, char *out_err, size_t err_cap) {
    if (out_err && err_cap > 0) out_err[0] = '\0';
    struct stat st;
    if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        snprintf(out_err, err_cap, "Integrity check failed: downloaded file is missing or not a regular file.");
        return false;
    }
    if (st.st_size < (off_t)(512 * 1024) || st.st_size > (off_t)(512LL * 1024 * 1024)) {
        snprintf(out_err, err_cap, "Integrity check failed: downloaded file size is outside valid bounds.");
        return false;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        snprintf(out_err, err_cap, "Integrity check failed: unable to inspect ELF header.");
        return false;
    }
    uint8_t hdr[64];
    size_t nr = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    if (nr < sizeof(hdr)) {
        snprintf(out_err, err_cap, "Integrity check failed: truncated ELF header.");
        return false;
    }
    uint16_t etype = (uint16_t)(hdr[16] | ((uint16_t)hdr[17] << 8));
    uint16_t emach = (uint16_t)(hdr[18] | ((uint16_t)hdr[19] << 8));
    uint64_t ephoff = 0;
    for (int i = 0; i < 8; ++i) ephoff |= ((uint64_t)hdr[32 + i] << (8 * i));
    uint16_t ephnum = (uint16_t)(hdr[56] | ((uint16_t)hdr[57] << 8));
    if (hdr[0] != 0x7F || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F' ||
        hdr[4] != 2 || hdr[5] != 1 || (etype != 2 && etype != 3) || emach != 0x3E ||
        ephoff < 64 || ephoff >= (uint64_t)st.st_size || ephnum == 0 || ephnum > 64) {
        snprintf(out_err, err_cap, "Integrity verification failed: file is not a valid Linux x86_64 ELF64 binary.");
        return false;
    }
    if (require_appimage_magic && (hdr[8] != 'A' || hdr[9] != 'I' || hdr[10] != 0x02)) {
        snprintf(out_err, err_cap, "Integrity verification failed: missing AppImage Type-2 signature (AI\\x02).");
        return false;
    }
    return true;
}

static bool zp_linux_check_fuse2_available(void) {
    if (access("/dev/fuse", R_OK | W_OK) != 0) return false;
    void *h = dlopen("libfuse.so.2", RTLD_LAZY | RTLD_LOCAL);
    if (h) { dlclose(h); return true; }
    return false;
}

static void zp_linux_resolve_self_path(char *out_exe, size_t cap) {
    out_exe[0] = '\0';
    const char *appimage_env = getenv("APPIMAGE");
    if (appimage_env && appimage_env[0] != '\0') {
        char *rp = realpath(appimage_env, NULL);
        if (rp) {
            snprintf(out_exe, cap, "%s", rp);
            free(rp);
            return;
        }
        snprintf(out_exe, cap, "%s", appimage_env);
        return;
    }
    GetModuleFileNameA(NULL, out_exe, (DWORD)cap);
}
#endif

static void zp_set_owner_modal_lock(HWND owner, bool enable) {
    if (owner && IsWindow(owner)) {
        EnableWindow(owner, enable ? TRUE : FALSE);
    }
}

#if defined(_WIN32) && !defined(__APPLE__)
static bool zp_wininet_verify_trusted_url(HINTERNET hUrl) {
    char eff_url[1024] = {0};
    DWORD eff_len = (DWORD)(sizeof(eff_url) - 1);
    if (InternetQueryOptionA(hUrl, INTERNET_OPTION_URL, eff_url, &eff_len) && eff_url[0]) {
        return zp_is_trusted_release_url(eff_url);
    }
    return false;
}

static void zp_tls12_dl_progress_cb(unsigned long downloaded, unsigned long total, bool has_total, void *ctx) {
    (void)ctx;
    char prog_msg[128];
    if (has_total && total > 0) {
        int pct = (int)((double)downloaded * 100.0 / (double)total);
        if (pct > 100) pct = 100;
        snprintf(prog_msg, sizeof(prog_msg), "Downloading update: %lu KB / %lu KB...",
                 downloaded / 1024UL, total / 1024UL);
        update_status_modal_set_progress(pct);
    } else {
        snprintf(prog_msg, sizeof(prog_msg), "Downloading update: %lu KB...", downloaded / 1024UL);
        update_status_modal_set_progress(-1);
    }
    update_status_modal_set_text(prog_msg);
    zp_pump_ui_events_preserve_quit();
}

static bool zp_wininet_download_to_file(const char *url, const char *dst_path) {
    if (!url || !zp_is_trusted_release_url(url)) return false;
    bool download_ok = false;
    if (!zp_is_winxp_or_older()) {
        for (int attempt = 1; attempt <= 3; attempt++) {
            if (attempt > 1) {
                char retry_msg[128];
                snprintf(retry_msg, sizeof(retry_msg), "Download interrupted, retrying (Attempt %d of 3)...", attempt);
                update_status_modal_set_text(retry_msg);
                update_status_modal_set_progress(-1);
                zp_pump_ui_events_preserve_quit();
                Sleep(800 * attempt);
            }

            DWORD access_type = (attempt == 2) ? INTERNET_OPEN_TYPE_PRECONFIG : INTERNET_OPEN_TYPE_DIRECT;
            HINTERNET hInternet = InternetOpenA("ZuPather-Updater/" ZUPATHER_VERSION_STR, access_type, NULL, NULL, 0);
            if (!hInternet) continue;

            DWORD timeout_connect = 15000;
            DWORD timeout_receive = 20000;
            InternetSetOptionA(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout_connect, sizeof(timeout_connect));
            InternetSetOptionA(hInternet, INTERNET_OPTION_SEND_TIMEOUT, &timeout_connect, sizeof(timeout_connect));
            InternetSetOptionA(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout_receive, sizeof(timeout_receive));

            HINTERNET hUrl = InternetOpenUrlA(hInternet, url, NULL, 0,
                                              INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_KEEP_CONNECTION, 0);
            if (!hUrl) {
                InternetCloseHandle(hInternet);
                continue;
            }
            if (!zp_wininet_verify_trusted_url(hUrl)) {
                InternetCloseHandle(hUrl);
                InternetCloseHandle(hInternet);
                break;
            }

            DWORD status_code = 0;
            DWORD status_len = sizeof(status_code);
            if (HttpQueryInfoA(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status_code, &status_len, NULL)) {
                if (status_code != 200) {
                    InternetCloseHandle(hUrl);
                    InternetCloseHandle(hInternet);
                    continue;
                }
            }

            DWORD content_len = 0;
            DWORD cl_size = sizeof(content_len);
            bool has_content_len = (HttpQueryInfoA(hUrl, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &content_len, &cl_size, NULL) && content_len > 0);

            FILE *fp = fopen(dst_path, "wb");
            if (!fp) {
                InternetCloseHandle(hUrl);
                InternetCloseHandle(hInternet);
                break;
            }

            char chunk[16384];
            DWORD bytes_read = 0;
            DWORD total_downloaded = 0;
            bool chunk_ok = true;

            while (InternetReadFile(hUrl, chunk, sizeof(chunk), &bytes_read)) {
                if (bytes_read == 0) break;
                if (fwrite(chunk, 1, bytes_read, fp) != bytes_read) {
                    chunk_ok = false;
                    break;
                }
                total_downloaded += bytes_read;

                char prog_msg[128];
                if (has_content_len) {
                    int pct = (int)((double)total_downloaded * 100.0 / (double)content_len);
                    if (pct > 100) pct = 100;
                    snprintf(prog_msg, sizeof(prog_msg), "Downloading update: %lu KB / %lu KB...",
                             total_downloaded / 1024, content_len / 1024);
                    update_status_modal_set_progress(pct);
                } else {
                    snprintf(prog_msg, sizeof(prog_msg), "Downloading update: %lu KB...", total_downloaded / 1024);
                    update_status_modal_set_progress(-1);
                }
                update_status_modal_set_text(prog_msg);
                zp_pump_ui_events_preserve_quit();
            }

            fclose(fp);
            InternetCloseHandle(hUrl);
            InternetCloseHandle(hInternet);

            if (chunk_ok && total_downloaded > 200000 && (!has_content_len || total_downloaded == content_len)) {
                download_ok = true;
                break;
            }
            DeleteFileA(dst_path);
        }
    }

    if (!download_ok) {
        for (int attempt = 1; attempt <= 2; attempt++) {
            if (attempt > 1) {
                update_status_modal_set_text("Retrying TLS 1.2 download (Attempt 2 of 2)...");
                update_status_modal_set_progress(-1);
                zp_pump_ui_events_preserve_quit();
                Sleep(800);
            }
            DWORD tls_status = 0;
            unsigned long dl_bytes = 0, exp_bytes = 0;
            bool has_exp = false;
            bool ok = zp_tls12_http_download_file(
                url, "ZuPather-Updater/" ZUPATHER_VERSION_STR, dst_path,
                zp_is_trusted_release_url, zp_tls12_dl_progress_cb, NULL,
                &tls_status, &dl_bytes, &exp_bytes, &has_exp
            );
            if (ok && tls_status == 200 && dl_bytes > 200000 && (!has_exp || dl_bytes == exp_bytes)) {
                download_ok = true;
                break;
            }
            DeleteFileA(dst_path);
        }
    }
    return download_ok;
}

static bool zp_wininet_fetch_sums(const char *sha256sums_url, char *sums_buf, size_t sums_cap) {
    if (!sha256sums_url || !sha256sums_url[0] || !zp_is_trusted_release_url(sha256sums_url)) return false;
    if (!zp_is_winxp_or_older()) {
        for (int attempt = 1; attempt <= 2; attempt++) {
            DWORD access_type = (attempt == 2) ? INTERNET_OPEN_TYPE_PRECONFIG : INTERNET_OPEN_TYPE_DIRECT;
            HINTERNET hNet = InternetOpenA("ZuPather-Updater/" ZUPATHER_VERSION_STR, access_type, NULL, NULL, 0);
            if (!hNet) continue;
            DWORD tmo = 10000;
            InternetSetOptionA(hNet, INTERNET_OPTION_CONNECT_TIMEOUT, &tmo, sizeof(tmo));
            InternetSetOptionA(hNet, INTERNET_OPTION_RECEIVE_TIMEOUT, &tmo, sizeof(tmo));
            HINTERNET hSums = InternetOpenUrlA(hNet, sha256sums_url, NULL, 0,
                                               INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_CACHE_WRITE, 0);
            bool ok = false;
            if (hSums) {
                DWORD scode = 0, slen = sizeof(scode);
                if (zp_wininet_verify_trusted_url(hSums) &&
                    HttpQueryInfoA(hSums, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &scode, &slen, NULL) &&
                    scode == 200) {
                    DWORD stot = 0, srd = 0;
                    while (stot + 512 < (DWORD)sums_cap && InternetReadFile(hSums, sums_buf + stot, 512, &srd) && srd > 0) {
                        stot += srd;
                    }
                    sums_buf[stot] = '\0';
                    ok = (stot > 0);
                }
                InternetCloseHandle(hSums);
            }
            InternetCloseHandle(hNet);
            if (ok) return true;
            if (attempt < 2) Sleep(400);
        }
    }

    for (int attempt = 1; attempt <= 2; attempt++) {
        DWORD scode = 0;
        size_t slen = 0;
        if (zp_tls12_http_get_memory(sha256sums_url, "ZuPather-Updater/" ZUPATHER_VERSION_STR, "*/*",
                                     zp_is_trusted_release_url, &scode, sums_buf, sums_cap, &slen) &&
            scode == 200 && slen > 0) {
            return true;
        }
        if (attempt < 2) Sleep(400);
    }
    return false;
}
#endif

static void download_and_apply_update_impl(
    HWND parent_hwnd,
    int provider,
    const char *download_url,
    const char *asset_name,
    const char *html_url,
    const char *sha256sums_url,
    int fallback_provider,
    const char *fallback_download_url,
    const char *fallback_asset_name,
    const char *fallback_sha256sums_url
) {
    bool is_gitlab = (provider == ZP_PROVIDER_GITLAB) ||
                     (download_url && strstr(download_url, "gitlab.com") != NULL) ||
                     (html_url && strstr(html_url, "gitlab.com") != NULL);
    const char *prov_name = is_gitlab ? "GitLab" : "GitHub";
    const char *fallback_repo = is_gitlab ? ZUPATHER_GITLAB_REPO_URL : ZUPATHER_GITHUB_REPO_URL;

    if (!download_url || !download_url[0] || !zp_is_trusted_release_url(download_url)) {
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }

#if defined(__APPLE__)
    (void)asset_name; (void)sha256sums_url;
    (void)fallback_provider; (void)fallback_download_url;
    (void)fallback_asset_name; (void)fallback_sha256sums_url;
    ShellExecuteA(parent_hwnd, "open",
                  (download_url && download_url[0]) ? download_url :
                  ((html_url && html_url[0]) ? html_url : fallback_repo),
                  NULL, NULL, SW_SHOWNORMAL);
    return;
#elif defined(__linux__)
    char exe_path[4096] = {0};
    zp_linux_resolve_self_path(exe_path, sizeof(exe_path));
    char exe_dir[4096] = {0};
    snprintf(exe_dir, sizeof(exe_dir), "%s", exe_path);
    char *last_slash = strrchr(exe_dir, '/');
    if (last_slash) *last_slash = '\0';
    else snprintf(exe_dir, sizeof(exe_dir), ".");

    const char *appimage_env = getenv("APPIMAGE");
    bool target_is_appimage = (appimage_env && appimage_env[0] != '\0') ||
                              zp_ends_with_ci(exe_path, ".appimage");
    bool pri_is_appimage = (asset_name && zp_ends_with_ci(asset_name, ".appimage")) ||
                           zp_ends_with_ci(download_url, ".appimage");
    bool pri_is_tgz      = (asset_name && zp_ends_with_ci(asset_name, ".tar.gz")) ||
                           zp_ends_with_ci(download_url, ".tar.gz");
    if (!target_is_appimage || (!pri_is_appimage && !pri_is_tgz)) {
        ShellExecuteA(parent_hwnd, "open",
                      (download_url && download_url[0]) ? download_url :
                      ((html_url && html_url[0]) ? html_url : fallback_repo),
                      NULL, NULL, SW_SHOWNORMAL);
        return;
    }

    if (access(exe_dir, W_OK) != 0) {
        show_themed_notice_dialog(parent_hwnd, "Directory Not Writable", "Cannot Apply Automatic Update",
                                  "The folder containing ZuPather.AppImage is read-only.\nPlease move ZuPather.AppImage to a writable folder or download manually from the release page.", 480, 0);
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }

    char dl_tmp[4096 + 64] = {0};
    char new_path[4096 + 64] = {0};
    char old_path[4096 + 64] = {0};
    int n1 = snprintf(new_path, sizeof(new_path), "%s/ZuPather_new.AppImage", exe_dir);
    int n2 = snprintf(old_path, sizeof(old_path), "%s.old", exe_path);
    if (n1 <= 0 || (size_t)n1 >= sizeof(new_path) || n2 <= 0 || (size_t)n2 >= sizeof(old_path)) {
        show_themed_notice_dialog(parent_hwnd, "Update Failed", "Path Too Long",
                                  "Executable directory path is too long for safe atomic replacement.", 480, 0);
        return;
    }
    unlink(new_path);

    HWND lock_owner = (parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : g_hwnd_main;
    bool owner_was_enabled = (lock_owner && IsWindow(lock_owner)) ? (IsWindowEnabled(lock_owner) != FALSE) : false;
    if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, false);

    update_status_modal_show(parent_hwnd, "Updating ZuPather", "Connecting to release download server...");

    const char *active_url = download_url;
    const char *active_asset = asset_name;
    const char *active_sums = sha256sums_url;
    bool asset_is_tgz = pri_is_tgz;

    int ndl = snprintf(dl_tmp, sizeof(dl_tmp), "%s/%s", exe_dir, asset_is_tgz ? "ZuPather_dl.tar.gz" : "ZuPather_dl.tmp");
    bool dl_ok = (ndl > 0 && (size_t)ndl < sizeof(dl_tmp)) &&
                 zp_linux_http_download_file(active_url, dl_tmp, 200000ULL);

    if (!dl_ok && fallback_download_url && fallback_download_url[0] && zp_is_trusted_release_url(fallback_download_url)) {
        bool fb_appimage = (fallback_asset_name && zp_ends_with_ci(fallback_asset_name, ".appimage")) ||
                           zp_ends_with_ci(fallback_download_url, ".appimage");
        bool fb_tgz      = (fallback_asset_name && zp_ends_with_ci(fallback_asset_name, ".tar.gz")) ||
                           zp_ends_with_ci(fallback_download_url, ".tar.gz");
        if (fb_appimage || fb_tgz) {
            const char *fb_prov_name = (fallback_provider == ZP_PROVIDER_GITLAB) ? "GitLab" : "GitHub";
            char sw_msg[128];
            snprintf(sw_msg, sizeof(sw_msg), "Primary mirror failed, switching to %s...", fb_prov_name);
            update_status_modal_set_text(sw_msg);
            update_status_modal_set_progress(-1);
            unlink(dl_tmp);
            active_url = fallback_download_url;
            active_asset = fallback_asset_name;
            active_sums = fallback_sha256sums_url;
            asset_is_tgz = fb_tgz;
            ndl = snprintf(dl_tmp, sizeof(dl_tmp), "%s/%s", exe_dir, asset_is_tgz ? "ZuPather_dl.tar.gz" : "ZuPather_dl.tmp");
            if (ndl > 0 && (size_t)ndl < sizeof(dl_tmp)) {
                dl_ok = zp_linux_http_download_file(active_url, dl_tmp, 200000ULL);
            }
        }
    }

    if (!dl_ok) {
        unlink(dl_tmp);
        unlink(new_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        char dl_err[256];
        snprintf(dl_err, sizeof(dl_err),
                 "Could not download the update package after retrying.\nPlease check your connection or download directly from %s.",
                 prov_name);
        show_themed_notice_dialog(parent_hwnd, "Update Download Failed", "Download Interrupted", dl_err, 480, 0);
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }

    /* Fail-closed SHA-256 verification when release publishes a SHA256SUMS manifest */
    char sums_buf[65536];
    sums_buf[0] = '\0';
    bool has_sums_manifest = false;
    if (active_sums && active_sums[0] && zp_is_trusted_release_url(active_sums)) {
        update_status_modal_set_text("Verifying SHA-256 checksum manifest...");
        update_status_modal_set_progress(-1);
        size_t sums_len = 0;
        long sums_code = 0;
        if (!zp_linux_http_get_mem(active_sums, "Accept: text/plain", sums_buf, sizeof(sums_buf), &sums_len, &sums_code) ||
            sums_code != 200 || sums_len == 0) {
            unlink(dl_tmp);
            unlink(new_path);
            update_status_modal_close();
            if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
            show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "Checksum Manifest Unavailable",
                                      "Could not download SHA-256 checksum manifest to verify the update.\nUpdate aborted for your security.", 480, 0);
            return;
        }
        has_sums_manifest = true;
        if (active_asset && active_asset[0]) {
            char expected_hex[65] = {0};
            if (zp_parse_sha256sums(sums_buf, active_asset, expected_hex)) {
                char actual_hex[65] = {0};
                if (!zp_sha256_file(dl_tmp, actual_hex) || strcmp(actual_hex, expected_hex) != 0) {
                    unlink(dl_tmp);
                    unlink(new_path);
                    update_status_modal_close();
                    if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
                    show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "SHA-256 Checksum Mismatch",
                                              "The downloaded update package failed SHA-256 integrity verification and was discarded safely.", 480, 0);
                    return;
                }
            }
        }
    }

    if (asset_is_tgz) {
        update_status_modal_set_text("Extracting .tar.gz AppImage update...");
        update_status_modal_set_progress(-1);
        char ext_err[256] = {0};
        bool ex_ok = zp_linux_extract_targz_appimage(dl_tmp, new_path, ext_err, sizeof(ext_err));
        unlink(dl_tmp);
        if (!ex_ok) {
            unlink(new_path);
            update_status_modal_close();
            if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
            show_themed_notice_dialog(parent_hwnd, "Update Extraction Failed", "Archive Verification Failed",
                                      ext_err[0] ? ext_err : "Could not extract valid AppImage from .tar.gz package.", 480, 0);
            ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
            return;
        }
    } else if (rename(dl_tmp, new_path) != 0) {
        unlink(dl_tmp);
        unlink(new_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Staging Failed", "Unable to Stage Update",
                                  "Could not stage the downloaded AppImage update.", 480, 0);
        return;
    }

    if (has_sums_manifest) {
        char expected_bin_hex[65] = {0};
        if (zp_parse_sha256sums(sums_buf, "ZuPather.AppImage", expected_bin_hex)) {
            char actual_bin_hex[65] = {0};
            if (!zp_sha256_file(new_path, actual_bin_hex) || strcmp(actual_bin_hex, expected_bin_hex) != 0) {
                unlink(new_path);
                update_status_modal_close();
                if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
                show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "SHA-256 Checksum Mismatch",
                                          "Extracted AppImage binary failed SHA-256 verification and was discarded safely.", 480, 0);
                return;
            }
        }
    }

    /* Verify ELF64 x86_64 header & AppImage Type-2 magic (AI\x02) before atomic swap */
    update_status_modal_set_text("Verifying AppImage ELF64 integrity...");
    char elf_err[256] = {0};
    if (!zp_linux_verify_appimage(new_path, true, elf_err, sizeof(elf_err))) {
        unlink(new_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "Invalid AppImage Binary",
                                  elf_err[0] ? elf_err : "Downloaded file is not a valid Type-2 ELF64 AppImage.", 480, 0);
        return;
    }

    struct stat st_orig;
    mode_t new_mode = (stat(exe_path, &st_orig) == 0) ? ((st_orig.st_mode & 07777) | 0700) : 0755;
    chmod(new_path, new_mode);
    unlink(old_path);
    if (rename(exe_path, old_path) != 0) {
        unlink(new_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Swap Failed", "Access Denied",
                                  "Could not rename running AppImage for atomic update (check folder permissions).", 480, 0);
        return;
    }
    if (rename(new_path, exe_path) != 0) {
        /* Immediate auto-rollback */
        rename(old_path, exe_path);
        unlink(new_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Rolled Back", "Atomic Swap Failed",
                                  "Atomic AppImage swap failed and previous version was restored automatically.", 480, 0);
        return;
    }
    {
        int dfd = open(exe_dir, O_RDONLY | O_DIRECTORY);
        if (dfd >= 0) {
            fsync(dfd);
            close(dfd);
        }
    }

    /* Fork + CLOEXEC pipe relaunch verification: if execv fails, roll back immediately! */
    int err_pipe[2] = { -1, -1 };
    if (pipe(err_pipe) == 0) {
        fcntl(err_pipe[0], F_SETFD, FD_CLOEXEC);
        fcntl(err_pipe[1], F_SETFD, FD_CLOEXEC);
    }
    bool has_fuse2 = zp_linux_check_fuse2_available();
    const char *prev_extract_run = getenv("APPIMAGE_EXTRACT_AND_RUN");
    bool keep_extract_run = (!has_fuse2) || (prev_extract_run && strcmp(prev_extract_run, "1") == 0);

    pid_t relaunch_pid = fork();
    if (relaunch_pid < 0) {
        if (err_pipe[0] >= 0) close(err_pipe[0]);
        if (err_pipe[1] >= 0) close(err_pipe[1]);
        rename(old_path, exe_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Relaunch Failed", "Update Rolled Back",
                                  "Failed to fork updated AppImage process. Previous version has been restored.", 480, 0);
        return;
    }
    if (relaunch_pid == 0) {
        if (err_pipe[0] >= 0) close(err_pipe[0]);
        for (int fd = 3; fd < 1024; ++fd) {
            if (fd != err_pipe[1]) close(fd);
        }
        setsid();
        unsetenv("LD_LIBRARY_PATH");
        unsetenv("APPIMAGE");
        unsetenv("APPDIR");
        unsetenv("ARGV0");
        unsetenv("OWD");
        if (keep_extract_run) {
            setenv("APPIMAGE_EXTRACT_AND_RUN", "1", 1);
        } else {
            unsetenv("APPIMAGE_EXTRACT_AND_RUN");
        }
        const char *av[] = { exe_path, NULL };
        execv(exe_path, (char *const *)av);
        int saved_errno = errno;
        if (err_pipe[1] >= 0) {
            if (write(err_pipe[1], &saved_errno, sizeof(saved_errno)) < 0) {}
            close(err_pipe[1]);
        }
        _exit(127);
    }

    bool child_exec_ok = true;
    if (err_pipe[1] >= 0) close(err_pipe[1]);
    if (err_pipe[0] >= 0) {
        int child_errno = 0;
        ssize_t r = read(err_pipe[0], &child_errno, sizeof(child_errno));
        close(err_pipe[0]);
        if (r > 0 && child_errno != 0) {
            child_exec_ok = false;
            int wstat = 0;
            while (waitpid(relaunch_pid, &wstat, 0) < 0 && errno == EINTR) {}
        }
    }
    if (!child_exec_ok) {
        rename(old_path, exe_path);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Relaunch Failed", "Update Rolled Back",
                                  "Updated AppImage failed to execute. Previous version has been restored automatically.", 480, 0);
        return;
    }

    update_status_modal_close();
    fflush(NULL);
    _exit(0);
#else
    char exe_path[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_path, sizeof(exe_path));
    char exe_dir[MAX_PATH] = {0};
    snprintf(exe_dir, sizeof(exe_dir), "%s", exe_path);
    char *last_slash = strrchr(exe_dir, '\\');
    if (!last_slash) last_slash = strrchr(exe_dir, '/');
    if (last_slash) *last_slash = '\0';

    /* Pre-check folder writability before downloading large packages */
    {
        char probe_path[MAX_PATH] = {0};
        snprintf(probe_path, sizeof(probe_path), "%s\\ZuPather_wtest.tmp", exe_dir);
        HANDLE hProbe = CreateFileA(probe_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (hProbe == INVALID_HANDLE_VALUE) {
            show_themed_notice_dialog(parent_hwnd, "Directory Not Writable", "Cannot Apply Automatic Update",
                                      "The folder containing ZuPather.exe is read-only.\nPlease run from a writable folder or download manually from the release page.", 480, 0);
            ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
            return;
        }
        CloseHandle(hProbe);
        DeleteFileA(probe_path);
    }

    char zip_path[MAX_PATH] = {0};
    char new_path[MAX_PATH] = {0};
    char old_path[MAX_PATH] = {0};

    snprintf(zip_path, sizeof(zip_path), "%s\\ZuPather_update.zip", exe_dir);
    snprintf(new_path, sizeof(new_path), "%s\\ZuPather_new.exe", exe_dir);
    snprintf(old_path, sizeof(old_path), "%s.old", exe_path);

    const char *active_url = download_url;
    const char *active_asset = asset_name;
    const char *active_sums = sha256sums_url;
    bool is_zip = (active_asset && zp_ends_with_ci(active_asset, ".zip")) ||
                  zp_ends_with_ci(active_url, ".zip");
    const char *target_dl_path = is_zip ? zip_path : new_path;
    DeleteFileA(zip_path);
    DeleteFileA(new_path);

    HWND lock_owner = (parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : g_hwnd_main;
    bool owner_was_enabled = (lock_owner && IsWindow(lock_owner)) ? (IsWindowEnabled(lock_owner) != FALSE) : false;
    if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, false);

    update_status_modal_show(parent_hwnd, "Updating ZuPather", "Connecting to download server...");
    HCURSOR hPrevCursor = SetCursor(LoadCursorA(NULL, IDC_WAIT));

    bool download_ok = zp_wininet_download_to_file(active_url, target_dl_path);
    if (!download_ok && fallback_download_url && fallback_download_url[0] && zp_is_trusted_release_url(fallback_download_url)) {
        const char *fb_prov_name = (fallback_provider == ZP_PROVIDER_GITLAB) ? "GitLab" : "GitHub";
        char sw_msg[128];
        snprintf(sw_msg, sizeof(sw_msg), "Primary mirror failed, switching to %s...", fb_prov_name);
        update_status_modal_set_text(sw_msg);
        update_status_modal_set_progress(-1);
        DeleteFileA(target_dl_path);
        active_url = fallback_download_url;
        active_asset = fallback_asset_name;
        active_sums = fallback_sha256sums_url;
        is_zip = (active_asset && zp_ends_with_ci(active_asset, ".zip")) ||
                 zp_ends_with_ci(active_url, ".zip");
        target_dl_path = is_zip ? zip_path : new_path;
        DeleteFileA(target_dl_path);
        download_ok = zp_wininet_download_to_file(active_url, target_dl_path);
    }

    SetCursor(hPrevCursor);

    if (!download_ok) {
        update_status_modal_close();
        DeleteFileA(target_dl_path);
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        char dl_err[256];
        snprintf(dl_err, sizeof(dl_err),
                 "Could not download the update package after retrying.\nPlease check your connection or download directly from %s.",
                 prov_name);
        show_themed_notice_dialog(parent_hwnd, "Update Download Failed", "Download Interrupted", dl_err, 480, 0);
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }

    /* Fail-closed SHA-256 verification when SHA256SUMS manifest is published */
    char sums_buf[65536];
    sums_buf[0] = '\0';
    bool has_sums_manifest = false;
    if (active_sums && active_sums[0] && zp_is_trusted_release_url(active_sums)) {
        update_status_modal_set_text("Verifying SHA-256 checksum manifest...");
        update_status_modal_set_progress(-1);
        if (!zp_wininet_fetch_sums(active_sums, sums_buf, sizeof(sums_buf))) {
            update_status_modal_close();
            DeleteFileA(target_dl_path);
            if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
            show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "Checksum Manifest Unavailable",
                                      "Could not download SHA-256 checksum manifest to verify the update.\nUpdate aborted for your security.", 480, 0);
            return;
        }
        has_sums_manifest = true;
        if (active_asset && active_asset[0]) {
            char expected_hex[65] = {0};
            if (zp_parse_sha256sums(sums_buf, active_asset, expected_hex)) {
                char actual_hex[65] = {0};
                if (!zp_sha256_file(target_dl_path, actual_hex) || strcmp(actual_hex, expected_hex) != 0) {
                    update_status_modal_close();
                    DeleteFileA(target_dl_path);
                    if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
                    show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "SHA-256 Checksum Mismatch",
                                              "The downloaded update package failed SHA-256 integrity verification and was discarded safely.", 480, 0);
                    return;
                }
            }
        }
    }

    /* Extract binary from ZIP archive in pure C via zlib */
    if (is_zip) {
        update_status_modal_set_text("Extracting and verifying ZuPather.exe...");
        update_status_modal_set_progress(-1);
        zp_pump_ui_events_preserve_quit();

        DeleteFileA(new_path);
        bool extracted = zip_extract_file(zip_path, "ZuPather.exe", new_path);
        DeleteFileA(zip_path);
        if (!extracted) {
            update_status_modal_close();
            DeleteFileA(new_path);
            if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
            show_themed_notice_dialog(parent_hwnd, "Update Extraction Failed", "Archive Corrupted",
                                      "Could not extract ZuPather.exe from the downloaded archive.\nOpening the release page in your browser...", 480, 0);
            ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
            return;
        }
    }

    if (has_sums_manifest) {
        char expected_exe_hex[65] = {0};
        if (zp_parse_sha256sums(sums_buf, "ZuPather.exe", expected_exe_hex)) {
            char actual_exe_hex[65] = {0};
            if (!zp_sha256_file(new_path, actual_exe_hex) || strcmp(actual_exe_hex, expected_exe_hex) != 0) {
                update_status_modal_close();
                DeleteFileA(new_path);
                if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
                show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "SHA-256 Checksum Mismatch",
                                          "Extracted ZuPather.exe failed SHA-256 integrity verification and was discarded safely.", 480, 0);
                return;
            }
        }
    }

    /* Verify PE DOS/NT signature, Machine arch, & size (> 200 KB) */
    update_status_modal_set_text("Verifying binary integrity...");
    FILE *fnew = fopen(new_path, "rb");
    if (!fnew) {
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }
    fseek(fnew, 0, SEEK_END);
    long new_size = ftell(fnew);
    fseek(fnew, 0, SEEK_SET);
    uint8_t dos_hdr[64] = {0};
    bool valid_pe = false;
    if (new_size >= 200000 && fread(dos_hdr, 1, sizeof(dos_hdr), fnew) == sizeof(dos_hdr) &&
        dos_hdr[0] == 'M' && dos_hdr[1] == 'Z') {
        uint32_t e_lfanew = (uint32_t)dos_hdr[60] | ((uint32_t)dos_hdr[61] << 8) |
                            ((uint32_t)dos_hdr[62] << 16) | ((uint32_t)dos_hdr[63] << 24);
        if (e_lfanew >= 64 && (uint64_t)e_lfanew + 24ULL <= (uint64_t)new_size) {
            uint8_t nt_hdr[8] = {0};
            if (fseek(fnew, (long)e_lfanew, SEEK_SET) == 0 && fread(nt_hdr, 1, sizeof(nt_hdr), fnew) == sizeof(nt_hdr) &&
                nt_hdr[0] == 'P' && nt_hdr[1] == 'E' && nt_hdr[2] == 0 && nt_hdr[3] == 0) {
                uint16_t machine = (uint16_t)nt_hdr[4] | ((uint16_t)nt_hdr[5] << 8);
                if (machine == 0x014Cu || machine == 0x8664u) {
                    valid_pe = true;
                }
            }
        }
    }
    fclose(fnew);

    if (!valid_pe) {
        update_status_modal_close();
        DeleteFileA(new_path);
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Verification Failed", "Invalid Binary",
                                  "The downloaded binary appears to be corrupted or not a valid ZuPather PE executable.\nOpening release page...", 480, 0);
        ShellExecuteA(parent_hwnd, "open", (html_url && html_url[0]) ? html_url : fallback_repo, NULL, NULL, SW_SHOWNORMAL);
        return;
    }

    /* Atomic In-Process Swap (NTFS Rename of Running Executable) */
    update_status_modal_set_text("Applying update and restarting...");
    DeleteFileA(old_path);
    if (!MoveFileExA(exe_path, old_path, MOVEFILE_REPLACE_EXISTING)) {
        update_status_modal_close();
        DeleteFileA(new_path);
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Failed", "Access Denied",
                                  "Could not rename current executable. Please check folder permissions.", 480, 0);
        return;
    }

    if (!MoveFileExA(new_path, exe_path, MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExA(old_path, exe_path, MOVEFILE_REPLACE_EXISTING);
        update_status_modal_close();
        DeleteFileA(new_path);
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Update Failed", "Rollback Successful",
                                  "Could not place new executable. The original version was restored safely.", 480, 0);
        return;
    }

    /* Launch newly installed binary and exit cleanly */
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = {0};
    if (CreateProcessA(exe_path, NULL, NULL, NULL, FALSE, 0, NULL, exe_dir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        update_status_modal_close();
        ExitProcess(0);
    } else {
        MoveFileExA(old_path, exe_path, MOVEFILE_REPLACE_EXISTING);
        update_status_modal_close();
        if (owner_was_enabled) zp_set_owner_modal_lock(lock_owner, true);
        show_themed_notice_dialog(parent_hwnd, "Launch Failed", "Rollback Successful",
                                  "Failed to start the new version of ZuPather. Restored original version.", 480, 0);
    }
#endif
}

static void download_and_apply_update(
    HWND parent_hwnd,
    int provider,
    const char *download_url,
    const char *asset_name,
    const char *html_url,
    const char *sha256sums_url,
    int fallback_provider,
    const char *fallback_download_url,
    const char *fallback_asset_name,
    const char *fallback_sha256sums_url
) {
    if (InterlockedCompareExchange(&s_update_download_busy, 1, 0) != 0) {
        return;
    }
    download_and_apply_update_impl(parent_hwnd, provider, download_url, asset_name, html_url, sha256sums_url,
                                   fallback_provider, fallback_download_url, fallback_asset_name, fallback_sha256sums_url);
    zp_atomic_store(&s_update_download_busy, 0);
}

static void zp_fetch_release_from_provider(int provider, HWND parent_hwnd, bool is_manual, UpdateCheckResult *out_res) {
    if (!out_res) return;
    memset(out_res, 0, sizeof(*out_res));
    out_res->parent_hwnd = parent_hwnd;
    out_res->is_manual = is_manual;
    out_res->provider = provider;

    bool is_gitlab = (provider == ZP_PROVIDER_GITLAB);
    const char *api_url = is_gitlab ? ZUPATHER_GITLAB_API_URL : ZUPATHER_GITHUB_API_URL;
    const char *prov_name = is_gitlab ? "GitLab Releases" : "GitHub Releases";

    const size_t json_cap = 524288u;
    char *json_buf = (char*)malloc(json_cap);
    if (!json_buf) {
        out_res->network_ok = false;
        return;
    }
    size_t total_read = 0;

#if defined(__linux__)
    if (is_manual || InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) {
        char st[96];
        snprintf(st, sizeof(st), "Connecting to %s...", prov_name);
        update_status_modal_set_text(st);
    }
    long http_code = 0;
    const char *acc = is_gitlab ? "Accept: application/json" : "Accept: application/vnd.github.v3+json";
    if (!zp_linux_http_get_mem(api_url, acc, json_buf, json_cap, &total_read, &http_code)) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
    if (http_code == 404) {
        free(json_buf);
        out_res->network_ok = !is_gitlab;
        out_res->has_release = false;
        out_res->update_available = false;
        return;
    }
#elif defined(__APPLE__)
    if (is_manual || InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) {
        char st[96];
        snprintf(st, sizeof(st), "Connecting to %s...", prov_name);
        update_status_modal_set_text(st);
    }
    int pfd[2];
    if (pipe(pfd) != 0) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        const char *acc_hdr = is_gitlab ? "Accept: application/json" : "Accept: application/vnd.github.v3+json";
        char ua_hdr[128];
        snprintf(ua_hdr, sizeof(ua_hdr), "ZuPather-Updater/%s", ZUPATHER_VERSION_STR);
        const char *argv[] = {
            "curl", "-sL", "--proto", "=https", "--proto-redir", "=https",
            "--max-redirs", "6", "--retry", "2", "--retry-delay", "1",
            "--connect-timeout", "8", "-m", "15",
            "-A", ua_hdr, "-H", acc_hdr, "-w", "\n%{http_code}", "--", api_url, NULL
        };
        execvp("curl", (char *const *)argv);
        _exit(127);
    }
    close(pfd[1]);
    if (pid < 0) {
        close(pfd[0]);
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
    ssize_t nr;
    while (total_read + 1024 < json_cap - 1 && (nr = read(pfd[0], json_buf + total_read, 1024)) > 0) {
        total_read += (size_t)nr;
    }
    close(pfd[0]);
    int mac_st = -1;
    while (waitpid(pid, &mac_st, 0) < 0 && errno == EINTR) {}
    json_buf[total_read] = '\0';
    if (!WIFEXITED(mac_st) || WEXITSTATUS(mac_st) != 0 || total_read == 0) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
    char *mac_nl = strrchr(json_buf, '\n');
    long mac_code = 0;
    if (mac_nl) {
        mac_code = atol(mac_nl + 1);
        *mac_nl = '\0';
        total_read = (size_t)(mac_nl - json_buf);
    }
    if (mac_code == 404) {
        free(json_buf);
        out_res->network_ok = !is_gitlab;
        out_res->has_release = false;
        out_res->update_available = false;
        return;
    }
    if (mac_code != 200 || total_read == 0) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
#else
    bool fetch_success = false;
    if (!zp_is_winxp_or_older()) {
        for (int attempt = 1; attempt <= 2; attempt++) {
            if (is_manual || InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) {
                if (attempt == 1) {
                    char st[96];
                    snprintf(st, sizeof(st), "Connecting to %s...", prov_name);
                    update_status_modal_set_text(st);
                } else {
                    char retry_msg[128];
                    snprintf(retry_msg, sizeof(retry_msg), "Retrying %s (Attempt %d of 2)...", prov_name, attempt);
                    update_status_modal_set_text(retry_msg);
                }
            }

            DWORD access_type = (attempt == 2) ? INTERNET_OPEN_TYPE_PRECONFIG : INTERNET_OPEN_TYPE_DIRECT;
            HINTERNET hInternet = InternetOpenA("ZuPather-Updater/" ZUPATHER_VERSION_STR, access_type, NULL, NULL, 0);
            if (!hInternet) {
                if (attempt < 2) { Sleep(600); continue; }
                break;
            }

            DWORD timeout_connect = 8000;
            DWORD timeout_receive = 10000;
            InternetSetOptionA(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout_connect, sizeof(timeout_connect));
            InternetSetOptionA(hInternet, INTERNET_OPTION_SEND_TIMEOUT, &timeout_connect, sizeof(timeout_connect));
            InternetSetOptionA(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout_receive, sizeof(timeout_receive));

            const char *headers = is_gitlab
                ? "User-Agent: ZuPather-Updater/" ZUPATHER_VERSION_STR "\r\nAccept: application/json\r\n"
                : "User-Agent: ZuPather-Updater/" ZUPATHER_VERSION_STR "\r\nAccept: application/vnd.github.v3+json\r\n";
            HINTERNET hUrl = InternetOpenUrlA(hInternet, api_url, headers, (DWORD)strlen(headers),
                                              INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_KEEP_CONNECTION, 0);
            if (!hUrl) {
                InternetCloseHandle(hInternet);
                if (attempt < 2) { Sleep(600); continue; }
                break;
            }
            if (!zp_wininet_verify_trusted_url(hUrl)) {
                InternetCloseHandle(hUrl);
                InternetCloseHandle(hInternet);
                break;
            }

            DWORD status_code = 0;
            DWORD status_len = sizeof(status_code);
            if (HttpQueryInfoA(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status_code, &status_len, NULL)) {
                if (status_code == 404) {
                    InternetCloseHandle(hUrl);
                    InternetCloseHandle(hInternet);
                    free(json_buf);
                    out_res->network_ok = !is_gitlab;
                    out_res->has_release = false;
                    out_res->update_available = false;
                    return;
                } else if (status_code != 200) {
                    InternetCloseHandle(hUrl);
                    InternetCloseHandle(hInternet);
                    if (attempt < 2) { Sleep(600); continue; }
                    break;
                }
            }

            total_read = 0;
            DWORD bytes_read = 0;
            while (total_read + 1024 < json_cap - 1 && InternetReadFile(hUrl, json_buf + total_read, 1024, &bytes_read) && bytes_read > 0) {
                total_read += bytes_read;
            }
            json_buf[total_read] = '\0';
            InternetCloseHandle(hUrl);
            InternetCloseHandle(hInternet);

            if (total_read > 0) {
                fetch_success = true;
                break;
            }
            if (attempt < 2) {
                Sleep(600);
            }
        }
    }

    if (!fetch_success) {
        const char *accept_hdr = is_gitlab ? "application/json" : "application/vnd.github.v3+json";
        for (int attempt = 1; attempt <= 2; attempt++) {
            if (is_manual || InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) {
                char st[96];
                if (attempt == 1) {
                    snprintf(st, sizeof(st), zp_is_winxp_or_older()
                             ? "Connecting to %s (TLS 1.2)..."
                             : "Retrying %s via TLS 1.2...", prov_name);
                } else {
                    snprintf(st, sizeof(st), "Retrying %s (Attempt 2 of 2)...", prov_name);
                }
                update_status_modal_set_text(st);
            }
            DWORD tls_status = 0;
            size_t tls_len = 0;
            bool ok = zp_tls12_http_get_memory(
                api_url, "ZuPather-Updater/" ZUPATHER_VERSION_STR, accept_hdr,
                zp_is_trusted_release_url, &tls_status, json_buf, json_cap, &tls_len
            );
            if (tls_status == 404) {
                free(json_buf);
                out_res->network_ok = !is_gitlab;
                out_res->has_release = false;
                out_res->update_available = false;
                return;
            }
            if (ok && tls_status == 200 && tls_len > 0) {
                total_read = (DWORD)tls_len;
                fetch_success = true;
                break;
            }
            if (attempt < 2) Sleep(600);
        }
    }

    if (!fetch_success) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
#endif

    const char *rel_obj = NULL;
    const char *rel_end = NULL;
    bool has_obj = false;
    if (!zp_json_parse_release_root(json_buf, total_read, &rel_obj, &rel_end, &has_obj)) {
        free(json_buf);
        out_res->network_ok = false;
        return;
    }
    out_res->network_ok = true;
    if (!has_obj) {
        free(json_buf);
        out_res->has_release = false;
        out_res->update_available = false;
        return;
    }

    const char *v_tag = zp_json_find_key_in_object(rel_obj, rel_end, "tag_name");
    out_res->has_release = (v_tag && zp_json_extract_string_at(v_tag, rel_end, out_res->latest_tag, sizeof(out_res->latest_tag), false));
    if (out_res->has_release) {
        const char *v_name = zp_json_find_key_in_object(rel_obj, rel_end, "name");
        if (v_name) zp_json_extract_string_at(v_name, rel_end, out_res->release_title, sizeof(out_res->release_title), false);

        const char *v_html = zp_json_find_key_in_object(rel_obj, rel_end, "html_url");
        if (!v_html || !zp_json_extract_string_at(v_html, rel_end, out_res->html_url, sizeof(out_res->html_url), false)) {
            const char *v_links = zp_json_find_key_in_object(rel_obj, rel_end, "_links");
            bool got_self = false;
            if (v_links && *v_links == '{') {
                const char *links_end = zp_json_find_matching_delim(v_links, rel_end);
                const char *v_self = zp_json_find_key_in_object(v_links, links_end, "self");
                if (v_self && zp_json_extract_string_at(v_self, links_end, out_res->html_url, sizeof(out_res->html_url), false)) {
                    got_self = true;
                }
            }
            if (!got_self) {
                snprintf(out_res->html_url, sizeof(out_res->html_url), "%s/%s%s",
                         is_gitlab ? ZUPATHER_GITLAB_REPO_URL : ZUPATHER_GITHUB_REPO_URL,
                         is_gitlab ? "-/releases/" : "releases/tag/",
                         out_res->latest_tag);
            }
        }

        const char *v_body = zp_json_find_key_in_object(rel_obj, rel_end, "body");
        if (!v_body || !zp_json_extract_string_at(v_body, rel_end, out_res->release_notes, sizeof(out_res->release_notes), true)) {
            const char *v_desc = zp_json_find_key_in_object(rel_obj, rel_end, "description");
            if (v_desc) zp_json_extract_string_at(v_desc, rel_end, out_res->release_notes, sizeof(out_res->release_notes), true);
        }

        select_best_release_asset(rel_obj, rel_end, provider,
                                  out_res->download_url, sizeof(out_res->download_url),
                                  out_res->asset_name, sizeof(out_res->asset_name),
                                  out_res->sha256sums_url, sizeof(out_res->sha256sums_url));

        int cmp = compare_semver_tags(ZUPATHER_VERSION_STR, out_res->latest_tag);
        out_res->update_available = (cmp > 0);
    } else {
        out_res->update_available = false;
    }

    free(json_buf);
}

static DWORD WINAPI UpdateCheckThreadProc(LPVOID lpParam) {
    UpdateCheckResult *res = (UpdateCheckResult*)lpParam;
    if (!res) {
        zp_atomic_store(&s_update_check_busy, 0);
        return 0;
    }

    HWND parent_hwnd = res->parent_hwnd;
    bool is_manual = res->is_manual;

    if (!is_manual) {
#if defined(__APPLE__) || defined(__linux__)
        usleep(1200 * 1000);
#else
        Sleep(1200);
#endif
    }

    UpdateCheckResult *pair = (UpdateCheckResult*)calloc(2, sizeof(UpdateCheckResult));
    if (!pair) {
        res->network_ok = false;
        res->is_manual = (InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) || is_manual;
        PostMessageA(g_hwnd_main ? g_hwnd_main : parent_hwnd, WM_APP_UPDATE_CHECK_DONE, 0, (LPARAM)res);
        return 0;
    }

    UpdateCheckResult *gh = &pair[0];
    UpdateCheckResult *gl = &pair[1];

    bool manual_now = (InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) || is_manual;
    zp_fetch_release_from_provider(ZP_PROVIDER_GITHUB, parent_hwnd, manual_now, gh);

    /* Dual-provider failover / mirror freshness check:
       Query GitLab automatically if GitHub failed, has no release, has no newer update, or lacks a platform asset */
    if (!gh->network_ok || !gh->has_release || !gh->update_available || !gh->download_url[0]) {
        manual_now = (InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) || is_manual;
        zp_fetch_release_from_provider(ZP_PROVIDER_GITLAB, parent_hwnd, manual_now, gl);

        bool pick_gitlab = false;
        if (gl->update_available) {
            if (!gh->update_available) {
                pick_gitlab = true;
            } else {
                int tag_cmp = compare_semver_tags(gh->latest_tag, gl->latest_tag);
                if (tag_cmp > 0) {
                    pick_gitlab = true;
                } else if (tag_cmp == 0 && !gh->download_url[0] && gl->download_url[0]) {
                    pick_gitlab = true;
                }
            }
        } else if (!gh->has_release && gl->has_release) {
            pick_gitlab = true;
        } else if (!gh->network_ok && gl->network_ok) {
            pick_gitlab = true;
        }

        *res = pick_gitlab ? *gl : *gh;
        const UpdateCheckResult *alt = pick_gitlab ? gh : gl;
        if (res->update_available && alt->has_release && alt->download_url[0] &&
            compare_semver_tags(res->latest_tag, alt->latest_tag) == 0 &&
            strcmp(alt->download_url, res->download_url) != 0) {
            snprintf(res->fallback_download_url, sizeof(res->fallback_download_url), "%s", alt->download_url);
            snprintf(res->fallback_asset_name, sizeof(res->fallback_asset_name), "%s", alt->asset_name);
            snprintf(res->fallback_sha256sums_url, sizeof(res->fallback_sha256sums_url), "%s", alt->sha256sums_url);
        }
    } else {
        *res = *gh;
    }

    /* Reflect mid-flight promotion from silent background check to manual check */
    if (InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0 || is_manual) {
        res->is_manual = true;
    }

    free(pair);
    PostMessageA(g_hwnd_main ? g_hwnd_main : parent_hwnd, WM_APP_UPDATE_CHECK_DONE, 0, (LPARAM)res);
    return 0;
}

void trigger_update_check(HWND parent_hwnd, bool is_manual) {
    if (InterlockedCompareExchange(&s_update_download_busy, 0, 0) != 0) {
        return;
    }
    if (InterlockedCompareExchange(&s_update_check_busy, 1, 0) != 0) {
        /* A silent startup check may be running when user explicitly clicks Check for Updates */
        if (is_manual && InterlockedCompareExchange(&s_update_check_manual, 1, 0) == 0) {
            update_status_modal_show(parent_hwnd, "Checking for Updates", "Connecting to GitHub / GitLab Releases...");
        }
        return;
    }

    zp_atomic_store(&s_update_check_manual, is_manual ? 1 : 0);
    if (is_manual) {
        update_status_modal_show(parent_hwnd, "Checking for Updates", "Connecting to GitHub / GitLab Releases...");
    }

    UpdateCheckResult *res = (UpdateCheckResult*)calloc(1, sizeof(UpdateCheckResult));
    if (!res) {
        if (is_manual) update_status_modal_close();
        zp_atomic_store(&s_update_check_busy, 0);
        zp_atomic_store(&s_update_check_manual, 0);
        return;
    }
    res->parent_hwnd = parent_hwnd;
    res->is_manual = is_manual;

    HANDLE hThread = CreateThread(NULL, 0, UpdateCheckThreadProc, res, 0, NULL);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        if (is_manual) update_status_modal_close();
        free(res);
        zp_atomic_store(&s_update_check_busy, 0);
        zp_atomic_store(&s_update_check_manual, 0);
    }
}

void handle_update_check_result(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    (void)wParam;
    UpdateCheckResult *res = (UpdateCheckResult*)lParam;

    /* Close status popup */
    update_status_modal_close();

    /* Restore About dialog check button if it was disabled */
    if (s_about_btn_check_hwnd && IsWindow(s_about_btn_check_hwnd)) {
        SetWindowTextA(s_about_btn_check_hwnd, "Check for Updates");
        EnableWindow(s_about_btn_check_hwnd, TRUE);
        InvalidateRect(s_about_btn_check_hwnd, NULL, TRUE);
    }
    s_about_btn_check_hwnd = NULL;
    zp_atomic_store(&s_update_check_busy, 0);
    zp_atomic_store(&s_update_check_manual, 0);

    if (!res) return;

    HWND modal_owner = (res->parent_hwnd && IsWindow(res->parent_hwnd)) ? res->parent_hwnd : hwnd;
    int alt_provider = (res->provider == ZP_PROVIDER_GITLAB) ? ZP_PROVIDER_GITHUB : ZP_PROVIDER_GITLAB;

    if (!res->network_ok) {
        if (res->is_manual) {
            show_themed_notice_dialog(modal_owner, "Update Check Failed", "Unable to Connect to Update Server",
                                      "Could not connect to GitHub or GitLab to check for updates.\nPlease check your internet connection and try again.", 480, 0);
        }
    } else if (!res->has_release || !res->update_available) {
        if (res->is_manual) {
            char body[256];
            snprintf(body, sizeof(body),
                     "You are running the latest version of ZuPather (%s).\nNo newer updates are currently available.",
                     ZUPATHER_VERSION_STR);
            show_themed_notice_dialog(modal_owner, "Check for Updates", "ZuPather is Up to Date", body, 480, 0);
        }
    } else {
        /* Update available: never disrupt active edits, background I/O, or an open modal during silent check */
        bool safe_for_silent = !res->is_manual &&
                               g_auto_update_mode == AUTO_UPDATE_SILENT &&
                               res->download_url[0] != '\0' &&
                               !undo_can_undo() &&
                               InterlockedCompareExchange(&g_bg_canvas_io_busy, 0, 0) == 0 &&
                               !(g_active_modal_dlg && IsWindow(g_active_modal_dlg));
        if (safe_for_silent) {
            download_and_apply_update(modal_owner, res->provider, res->download_url, res->asset_name,
                                      res->html_url, res->sha256sums_url,
                                      alt_provider, res->fallback_download_url, res->fallback_asset_name, res->fallback_sha256sums_url);
        } else {
            char clean_title[128] = {0};
            const char *raw_title = (res->release_title[0]) ? res->release_title : res->latest_tag;
            snprintf(clean_title, sizeof(clean_title), "%s", raw_title);
            for (int i = 0; clean_title[i]; i++) {
                if (clean_title[i] == '\r' || clean_title[i] == '\n') {
                    clean_title[i] = ' ';
                }
            }
            if (strlen(clean_title) > 96) {
                clean_title[93] = '.';
                clean_title[94] = '.';
                clean_title[95] = '.';
                clean_title[96] = '\0';
            }

            const char *src_name = (res->provider == ZP_PROVIDER_GITLAB) ? "GitLab Releases" : "GitHub Releases";
            const char *action_prompt =
#if defined(__APPLE__)
                "Would you like to open the browser to download the latest macOS package?";
#elif defined(__linux__)
                (res->download_url[0] != '\0')
                    ? "Would you like to download and install this update now?"
                    : "Would you like to open the browser to download the latest Linux package?";
#else
                (res->download_url[0] != '\0')
                    ? "Would you like to download and install this update now?"
                    : "Would you like to open the release page in your browser to download this update?";
#endif

            char prompt_text[1024];
            snprintf(prompt_text, sizeof(prompt_text),
                     "A new version of ZuPather is available!\n\n"
                     "  - Current Version: %s\n"
                     "  - Latest Version:  %s\n"
                     "  - Release Title:   %s\n"
                     "  - Source:          %s\n\n"
                     "%s",
                     ZUPATHER_VERSION_STR,
                     res->latest_tag,
                     clean_title,
                     src_name,
                     action_prompt);

            bool proceed = show_themed_confirm_dialog(modal_owner, "Software Update Available",
                                                      "A New Version of ZuPather is Available",
                                                      prompt_text, false);
            if (proceed) {
                download_and_apply_update(modal_owner, res->provider, res->download_url, res->asset_name,
                                          res->html_url, res->sha256sums_url,
                                          alt_provider, res->fallback_download_url, res->fallback_asset_name, res->fallback_sha256sums_url);
            }
        }
    }

    free(res);
}


/* ========================================================================= */
/* About ZuPather Modal Dialog Implementation                                */
/* ========================================================================= */

typedef struct {
    HWND hwnd_dlg;
    HWND hwnd_btn_check;
    HWND hwnd_btn_kofi;
    HWND hwnd_btn_github;
    HWND hwnd_btn_gitlab;
    HWND hwnd_btn_close;
    bool is_done;
} AboutModalData;

static LRESULT CALLBACK AboutModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    AboutModalData *data = (AboutModalData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    bool is_dark = (g_current_theme == THEME_DARK);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (AboutModalData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            if (!data) return 0;
            data->hwnd_dlg = hwnd;
            HINSTANCE hinst = GetModuleHandle(NULL);

            ZupatherClayAboutLayout clay;
            zupather_clay_layout_about(580, 0, &clay);

            data->hwnd_btn_check = CreateWindowA(
                "BUTTON", "Check for Updates", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_check_updates.left, clay.rc_btn_check_updates.top,
                clay.rc_btn_check_updates.right - clay.rc_btn_check_updates.left,
                clay.rc_btn_check_updates.bottom - clay.rc_btn_check_updates.top,
                hwnd, (HMENU)ID_ABOUT_BTN_CHECK_UPDATES, hinst, NULL
            );
            data->hwnd_btn_kofi = CreateWindowA(
                "BUTTON", "Buy Me a Coffee", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_buy_coffee.left, clay.rc_btn_buy_coffee.top,
                clay.rc_btn_buy_coffee.right - clay.rc_btn_buy_coffee.left,
                clay.rc_btn_buy_coffee.bottom - clay.rc_btn_buy_coffee.top,
                hwnd, (HMENU)ID_ABOUT_BTN_BUY_COFFEE, hinst, NULL
            );
            data->hwnd_btn_github = CreateWindowA(
                "BUTTON", "GitHub", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_github.left, clay.rc_btn_github.top,
                clay.rc_btn_github.right - clay.rc_btn_github.left,
                clay.rc_btn_github.bottom - clay.rc_btn_github.top,
                hwnd, (HMENU)ID_ABOUT_BTN_GITHUB, hinst, NULL
            );
            data->hwnd_btn_gitlab = CreateWindowA(
                "BUTTON", "GitLab", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_gitlab.left, clay.rc_btn_gitlab.top,
                clay.rc_btn_gitlab.right - clay.rc_btn_gitlab.left,
                clay.rc_btn_gitlab.bottom - clay.rc_btn_gitlab.top,
                hwnd, (HMENU)ID_ABOUT_BTN_GITLAB, hinst, NULL
            );
            data->hwnd_btn_close = CreateWindowA(
                "BUTTON", "Close", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_close.left, clay.rc_btn_close.top,
                clay.rc_btn_close.right - clay.rc_btn_close.left,
                clay.rc_btn_close.bottom - clay.rc_btn_close.top,
                hwnd, (HMENU)ID_ABOUT_BTN_CLOSE, hinst, NULL
            );
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            /* 1. Dialog Background */
            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            SetBkMode(mem_dc, TRANSPARENT);

            /* Declarative layout computed 100% via Clay Flexbox Engine */
            ZupatherClayAboutLayout clay;
            zupather_clay_layout_about(rc.right, 0, &clay);

            /* 2. Application Icon */
            HINSTANCE hinst = GetModuleHandle(NULL);
            HICON hAppIcon = (HICON)LoadImageA(hinst, MAKEINTRESOURCEA(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR);
            if (!hAppIcon) hAppIcon = LoadIconA(hinst, MAKEINTRESOURCEA(1));
            if (hAppIcon) {
                DrawIconEx(mem_dc, clay.rc_icon.left, clay.rc_icon.top, hAppIcon, 48, 48, 0, NULL, DI_NORMAL);
                DestroyIcon(hAppIcon);
            }

            /* 3. Header Identity beside Icon */
            SetTextColor(mem_dc, th->text_accent_blue);
            SelectObject(mem_dc, g_font_title_bold);
            DrawTextA(mem_dc, "ZuPather", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            SetTextColor(mem_dc, th->text_primary);
            SelectObject(mem_dc, g_font_primary_bold);
            DrawTextA(mem_dc, "Zuma Deluxe Path & Level Progression Editor", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            SetTextColor(mem_dc, th->text_accent_green);
            SelectObject(mem_dc, g_font_mono_bold);
#if defined(__APPLE__) && defined(__aarch64__)
#define ZUPATHER_ARCH_LABEL " (macOS ARM64)"
#elif defined(__APPLE__)
#define ZUPATHER_ARCH_LABEL " (macOS x86_64)"
#elif defined(__linux__) && defined(__aarch64__)
#define ZUPATHER_ARCH_LABEL " (Linux ARM64)"
#elif defined(__linux__)
#define ZUPATHER_ARCH_LABEL " (Linux x86_64)"
#elif defined(_WIN64)
#define ZUPATHER_ARCH_LABEL " (64-bit x64)"
#else
#define ZUPATHER_ARCH_LABEL " (32-bit x86)"
#endif
            DrawTextA(mem_dc, "Version " ZUPATHER_VERSION_STR ZUPATHER_ARCH_LABEL, -1, &clay.rc_version, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
#undef ZUPATHER_ARCH_LABEL

            /* 4. Concise 2-Line Summary (Clay Layout) */
            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc,
                "A modding utility for authoring custom Bezier ball tracks (.dat), curve "
                "spans, stage overlays, and levels.xml progressions for Zuma Deluxe.",
                -1, &clay.rc_desc, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

            /* 5. Software Information Card (Clay Layout) */
            draw_settings_card(mem_dc, clay.rc_card_info.left, clay.rc_card_info.top,
                               clay.rc_card_info.right - clay.rc_card_info.left,
                               clay.rc_card_info.bottom - clay.rc_card_info.top,
                               "SOFTWARE INFORMATION", th, is_dark);

            static const struct {
                const char *label;
                const char *val;
            } s_info_rows[8] = {
                { "Author / Creator:",  "Rizky Bayuu (@rizkybayuu)" },
                { "Target Game:",       "PopCap Zuma Deluxe (1.0 / 1.1.0.0)" },
                { "UI Layout Engine:",  "Clay UI by Nic Barker (zlib License)" },
                { "Curve & Vector:",    "Zuma .dat, SVG, AI, EPS, PSD, PDF, Affinity (.af)" },
                { "Image Formats:",     "PNG, JPG, WebP, GIF, BMP, TIFF, ICO, PopCap .img" },
                { "Video & Config:",    "MP4, MKV, WebM, AVI, MOV, WMV, levels.xml" },
                { "Software License:",  "GNU GPLv3 (Copyleft Free & Open Source)" },
                { "Copyright:",         "Copyright (c) 2026 Rizky Bayuu. All rights reserved." }
            };

            for (int i = 0; i < 8; ++i) {
                SetTextColor(mem_dc, th->text_secondary);
                SelectObject(mem_dc, g_font_primary_bold);
                DrawTextA(mem_dc, s_info_rows[i].label, -1, &clay.rc_info_row_lbl[i], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);

                SetTextColor(mem_dc, th->text_primary);
                SelectObject(mem_dc, g_font_primary_regular);
                DrawTextA(mem_dc, s_info_rows[i].val, -1, &clay.rc_info_row_val[i], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
            }

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                int cid = dis->CtlID;

                COLORREF bg_col;
                COLORREF text_col;
                COLORREF border_col;
                HFONT font_to_use = g_font_primary_bold;

                if (cid == ID_ABOUT_BTN_BUY_COFFEE) {
                    /* Amber / Warm golden highlight (Theme Adaptive) */
                    if (is_dark) {
                        bg_col = is_pressed ? RGB(210, 130, 10) : RGB(235, 155, 15);
                        text_col = RGB(12, 15, 20); /* High-contrast dark text on bright golden amber */
                        border_col = RGB(200, 120, 10);
                    } else {
                        bg_col = is_pressed ? RGB(180, 105, 5) : RGB(215, 130, 10);
                        text_col = RGB(255, 255, 255); /* Crisp white text on dark golden amber */
                        border_col = RGB(160, 90, 5);
                    }
                } else if (cid == ID_ABOUT_BTN_CHECK_UPDATES) {
                    /* Blue accent button (Theme Adaptive) */
                    if (is_dark) {
                        bg_col = is_pressed ? RGB(72, 145, 210) : th->text_accent_blue;
                        text_col = RGB(12, 15, 20); /* High-contrast dark text on bright pastel sky blue */
                        border_col = th->text_accent_blue;
                    } else {
                        bg_col = is_pressed ? RGB(18, 70, 140) : th->text_accent_blue;
                        text_col = RGB(255, 255, 255); /* Crisp white text on dark navy blue */
                        border_col = th->text_accent_blue;
                    }
                } else if (cid == ID_ABOUT_BTN_GITHUB || cid == ID_ABOUT_BTN_GITLAB) {
                    /* Standard framed button */
                    bg_col = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    text_col = th->btn_text;
                    border_col = th->btn_border;
                } else {
                    /* Close button */
                    bg_col = is_pressed ? th->btn_bg_pressed : th->btn_bg;
                    text_col = th->btn_text;
                    border_col = th->btn_border;
                    font_to_use = g_font_primary_regular;
                }

                HBRUSH bg_brush = CreateSolidBrush(bg_col);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, border_col);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, text_col);
                SelectObject(dis->hDC, font_to_use ? font_to_use : (HFONT)GetStockObject(DEFAULT_GUI_FONT));

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (cmd == ID_ABOUT_BTN_CHECK_UPDATES) {
                if (InterlockedCompareExchange(&s_update_download_busy, 0, 0) != 0) {
                    return 0;
                }
                if (InterlockedCompareExchange(&s_update_check_busy, 0, 0) != 0 &&
                    InterlockedCompareExchange(&s_update_check_manual, 0, 0) != 0) {
                    return 0; /* Manual check already running */
                }
                s_about_btn_check_hwnd = data ? data->hwnd_btn_check : NULL;
                if (s_about_btn_check_hwnd && IsWindow(s_about_btn_check_hwnd)) {
                    SetWindowTextA(s_about_btn_check_hwnd, "Checking...");
                    EnableWindow(s_about_btn_check_hwnd, FALSE);
                    InvalidateRect(s_about_btn_check_hwnd, NULL, TRUE);
                }
                trigger_update_check(hwnd, true);
                return 0;
            } else if (cmd == ID_ABOUT_BTN_BUY_COFFEE) {
                ShellExecuteA(hwnd, "open", ZUPATHER_KOFI_URL, NULL, NULL, SW_SHOWNORMAL);
                return 0;
            } else if (cmd == ID_ABOUT_BTN_GITHUB) {
                ShellExecuteA(hwnd, "open", ZUPATHER_GITHUB_REPO_URL, NULL, NULL, SW_SHOWNORMAL);
                return 0;
            } else if (cmd == ID_ABOUT_BTN_GITLAB) {
                ShellExecuteA(hwnd, "open", ZUPATHER_GITLAB_REPO_URL, NULL, NULL, SW_SHOWNORMAL);
                return 0;
            } else if (cmd == ID_ABOUT_BTN_CLOSE || cmd == IDCANCEL || cmd == IDOK) {
                if (data) data->is_done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE: {
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY: {
            if (s_about_btn_check_hwnd == (data ? data->hwnd_btn_check : NULL)) {
                s_about_btn_check_hwnd = NULL;
            }
            break;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_about_dialog(HWND parent_hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_about_class_registered = false;
    if (!s_about_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = AboutModalWndProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherAboutModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_about_class_registered = true;
    }

    ZupatherClayAboutLayout clay_calc;
    zupather_clay_layout_about(580, 0, &clay_calc);
    int dlg_w = clay_calc.dialog_width;
    int dlg_h = clay_calc.dialog_height;

    RECT rc_dlg = { 0, 0, dlg_w, dlg_h };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_w = rc_dlg.right - rc_dlg.left;
    int final_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }

    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - final_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - final_h) / 2;

    AboutModalData data;
    memset(&data, 0, sizeof(data));
    data.is_done = false;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME,
        "ZuPatherAboutModal",
        "About ZuPather",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, final_w, final_h,
        parent_hwnd, NULL, hinst, &data
    );

    if (!hwnd_dlg) {
        if (parent_hwnd && IsWindow(parent_hwnd) && parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        return;
    }

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    SetFocus(hwnd_dlg);

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE || msg.wParam == VK_RETURN) {
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
}

/* ========================================================================= */
/* Keyboard Shortcuts Modal Dialog (Powered by Clay UI Engine)               */
/* ========================================================================= */

typedef struct {
    HWND hwnd_btn_close;
    bool is_done;
} ShortcutsModalData;

#if defined(__APPLE__)
    #define K_CTRL "Cmd + "
    #define K_ALT  "Opt + "
#else
    #define K_CTRL "Ctrl + "
    #define K_ALT  "Alt + "
#endif

typedef struct {
    const char *desc;
    const char *key;
} ShortcutEntry;

static const ShortcutEntry s_sc_card_entries[6][16] = {
    /* Card 0: GENERAL & CANVAS (14 items) */
    {
        { "New Canvas Project",        K_CTRL "N" },
        { "Open Project / Import",     K_CTRL "O" },
        { "Save Canvas Project",       K_CTRL "S" },
#if defined(__APPLE__)
        { "Close Active Canvas",       "Ctrl + Q" },
#else
        { "Close Active Canvas",       K_CTRL "Q" },
#endif
        { "Undo Last Action",          K_CTRL "Z" },
        { "Redo Action",               K_CTRL "Y" },
        { "Settings & Preferences",    K_CTRL "," },
        { "Toggle Dark / Light Theme", K_CTRL "T" },
        { "Keyboard Shortcuts Dialog", K_CTRL "H" },
        { "Minimize / Maximize Guide", "F1" },
        { "Toggle HUD Tool Panels",    "F2" },
        { "Activate Canvas Mode",      K_CTRL "M" },
        { "Change Background Image",   K_CTRL "B" },
        { "Remove Background Image",   K_CTRL "Shift + R" }
    },
    /* Card 1: VIEWPORT & SELECTION (11 items) */
    {
        { "Fit Canvas to Viewport",    K_CTRL "0" },
        { "100% Zoom (1:1 Pixels)",    K_CTRL "1" },
        { "Reset Viewport Pan & Zoom", K_CTRL "R" },
        { "Zoom In / Out",             "Mouse Wheel" },
        { "Pan Canvas Viewport",       "MMB Drag" },
        { "Select All Objects / Nodes",K_CTRL "A" },
        { "Invert Selection",          K_CTRL "I" },
        { "Deselect All",              K_CTRL "D" },
        { "Cancel Drag / Selection",   "Esc" },
        { "Import Curve Path",         K_CTRL "Shift + I" },
        { "Export Curve Path",         K_CTRL "Shift + E" }
    },
    /* Card 2: CURVE PATH MODE (PEN TOOL) (14 items) */
    {
        { "Activate Curve Mode",       K_CTRL "U" },
        { "Place Anchor Node",         "LMB Click" },
        { "Extrude Tangents",          "LMB Drag" },
        { "Angle-Snap Tangent (15 deg)","Shift + Drag" },
        { "Break Tangent Symmetry",    K_ALT "Click" },
        { "Subdivide Segment",         "Insert" },
        { "Delete Selected Node(s)",   "Delete" },
        { "Delete Entire Curve Path",  "Shift + Delete" },
        { "Nudge Node / Path (1 px)",  "Arrow Keys" },
        { "Corner / Smooth Node",      "C  /  S" },
        { "Reverse Path Direction",    "R" },
        { "Split Path / Join Ends",    "X  /  J" },
        { "Cycle Track / New Track",   "[ / ]  /  N" },
        { "Submode (Draw..Diff) / Step", "Tab  /  +  /  -" }
    },
    /* Card 3: OVERLAYS, ELEMENTS & LAYOUT (12 items) */
    {
        { "Activate Overlay Mode",     K_CTRL "Shift + O" },
        { "Add Cutout Overlay",        K_CTRL "Shift + C" },
        { "Add Sprite Overlay",        K_CTRL "Shift + S" },
        { "Add Background Alpha",      K_CTRL "Shift + B" },
        { "Toggle Variable Expr Mode", K_CTRL "J" },
        { "Activate Element Mode",     K_CTRL "E" },
        { "Place Frog Shooter Pad",    K_CTRL "P" },
        { "Place Treasure Coin",       K_CTRL "K" },
        { "Nudge Selected Object",     "Arrow Keys" },
        { "Delete Selected Object",    "Delete" },
        { "Map Manager",               K_CTRL "Shift + M" },
        { "Layout Editor",             K_CTRL "Shift + L" }
    },
    /* Card 4: VIEWS & LAYERS (12 items) */
    {
        { "Show Coordinate Grid",      K_CTRL "G" },
        { "Show Rolling Balls",        K_CTRL "L" },
        { "3D Rolling Balls",          K_CTRL "Shift + D" },
        { "Colorblind Mode (v0.7.3+)", K_CTRL "Shift + N" },
        { "Animate WebP & Spritesheet",K_CTRL "Shift + A" },
        { "Show Bezier Curve Track",   K_CTRL "Shift + V" },
        { "Show Curve Skulls",         K_CTRL "Shift + K" },
        { "Show Frog Shooter",         K_CTRL "Shift + F" },
        { "Show Treasure Coins",       K_CTRL "Shift + T" },
        { "Show Cutout Overlays",      K_CTRL "Shift + X" },
        { "Show Sprite Overlays",      K_CTRL "Shift + P" },
        { "Show BackgroundAlpha",      K_CTRL "Shift + G" }
    },
    /* Card 5: VARIANTS (WHEN) (3 items) */
    {
        { "Toggle All Variants (Show/Hide)", K_ALT "0" },
        { "Toggle Variant #1 .. #9",         K_ALT "1 .. 9" },
        { "Variant Order Basis",             "By ID Index" }
    }
};

static const int s_sc_card_row_counts[6] = { 14, 11, 14, 12, 12, 3 };
static const char *s_sc_card_titles[6] = {
    "GENERAL & CANVAS",
    "VIEWPORT & SELECTION",
    "CURVE PATH MODE (PEN TOOL)",
    "OVERLAYS, ELEMENTS & LAYOUT",
    "VIEWS & LAYERS",
    "VARIANTS (WHEN)"
};

#undef K_CTRL
#undef K_ALT

static LRESULT CALLBACK ShortcutsModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ShortcutsModalData *data = (ShortcutsModalData*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    bool is_dark = (g_current_theme == THEME_DARK);
    const ThemeColors *th = get_theme();

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA*)lParam;
            data = (ShortcutsModalData*)cs->lpCreateParams;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);

            HINSTANCE hinst = cs->hInstance;
            RECT rc;
            GetClientRect(hwnd, &rc);

            data->hwnd_btn_close = CreateWindowExA(
                0, "BUTTON", "Close",
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                rc.right - 114, rc.bottom - 42, 96, 28,
                hwnd, (HMENU)(UINT_PTR)IDOK, hinst, NULL
            );
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            SetBkMode(mem_dc, TRANSPARENT);

            /* 1. Dynamic Text Measurement for Badges */
            int badge_widths[6][16] = {0};
            HFONT f_key = g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold;
            HFONT old_f = (HFONT)SelectObject(mem_dc, f_key);

            int max_bw = 104;
            for (int c = 0; c < 6; ++c) {
                for (int r = 0; r < s_sc_card_row_counts[c]; ++r) {
                    const char *k = s_sc_card_entries[c][r].key;
                    SIZE sz = {0};
                    GetTextExtentPoint32A(mem_dc, k, (int)strlen(k), &sz);
                    int bw = sz.cx + 18; /* 9px left & right padding inside pill */
                    if (bw > max_bw) max_bw = bw;
                }
            }
            for (int c = 0; c < 6; ++c) {
                for (int r = 0; r < s_sc_card_row_counts[c]; ++r) {
                    badge_widths[c][r] = max_bw;
                }
            }
            SelectObject(mem_dc, old_f);

            /* 2. Execute Declarative Layout via Clay */
            ZupatherClayShortcutsLayout clay;
            zupather_clay_layout_shortcuts(rc.right, 0, s_sc_card_row_counts, badge_widths, &clay);

            /* Position Close Button to match Clay layout */
            if (data && data->hwnd_btn_close && IsWindow(data->hwnd_btn_close)) {
                SetWindowPos(data->hwnd_btn_close, NULL,
                    clay.rc_btn_close.left, clay.rc_btn_close.top,
                    clay.rc_btn_close.right - clay.rc_btn_close.left,
                    clay.rc_btn_close.bottom - clay.rc_btn_close.top,
                    SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }

            /* 3. Header Identity */
            SetTextColor(mem_dc, th->text_accent_blue);
            SelectObject(mem_dc, g_font_title_bold);
            DrawTextA(mem_dc, "Keyboard Shortcuts", -1, &clay.rc_title, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "One function, one shortcut - unified controls across Windows, Linux & macOS", -1, &clay.rc_subtitle, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            /* Colors */
            COLORREF card_bg_col = is_dark ? RGB(26, 32, 44) : RGB(255, 255, 255);
            COLORREF card_border_col = is_dark ? RGB(45, 55, 75) : RGB(218, 224, 233);
            COLORREF card_sep_col = is_dark ? RGB(38, 48, 66) : RGB(230, 235, 242);
            COLORREF row_alt_col = is_dark ? RGB(31, 38, 52) : RGB(247, 249, 252);
            COLORREF badge_bg_col = is_dark ? RGB(36, 44, 60) : RGB(230, 236, 245);
            COLORREF badge_border_col = is_dark ? RGB(62, 78, 104) : RGB(195, 206, 222);
            COLORREF badge_text_col = is_dark ? RGB(140, 195, 255) : RGB(20, 90, 190);

            /* 4. Render the 6 Cards */
            for (int c = 0; c < 6; ++c) {
                /* Card Background */
                HBRUSH c_br = CreateSolidBrush(card_bg_col);
                HPEN c_pen = CreatePen(PS_SOLID, 1, card_border_col);
                HBRUSH old_c_br = (HBRUSH)SelectObject(mem_dc, c_br);
                HPEN old_c_pen = (HPEN)SelectObject(mem_dc, c_pen);
                RoundRect(mem_dc, clay.rc_card[c].left, clay.rc_card[c].top, clay.rc_card[c].right, clay.rc_card[c].bottom, 8, 8);
                SelectObject(mem_dc, old_c_pen);
                SelectObject(mem_dc, old_c_br);
                DeleteObject(c_pen);
                DeleteObject(c_br);

                /* Card Title */
                SetTextColor(mem_dc, th->text_accent_blue);
                SelectObject(mem_dc, g_font_primary_bold);
                RECT rc_thdr = clay.rc_card_title[c];
                DrawTextA(mem_dc, s_sc_card_titles[c], -1, &rc_thdr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

                /* Card Separator Line */
                HPEN sep_pen = CreatePen(PS_SOLID, 1, card_sep_col);
                HPEN old_s_pen = (HPEN)SelectObject(mem_dc, sep_pen);
                MoveToEx(mem_dc, clay.rc_card_sep[c].left, clay.rc_card_sep[c].top, NULL);
                LineTo(mem_dc, clay.rc_card_sep[c].right, clay.rc_card_sep[c].top);
                SelectObject(mem_dc, old_s_pen);
                DeleteObject(sep_pen);

                /* Card Rows */
                for (int r = 0; r < s_sc_card_row_counts[c]; ++r) {
                    /* Alternating Row Stripe */
                    if (r % 2 == 1) {
                        HBRUSH alt_br = CreateSolidBrush(row_alt_col);
                        FillRect(mem_dc, &clay.rc_row_bg[c][r], alt_br);
                        DeleteObject(alt_br);
                    }

                    /* Action Description (Left) */
                    SetTextColor(mem_dc, th->text_primary);
                    SelectObject(mem_dc, g_font_primary_regular);
                    DrawTextA(mem_dc, s_sc_card_entries[c][r].desc, -1, &clay.rc_row_lbl[c][r], DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

                    /* Keycap Badge Pill (Right) */
                    RECT rc_badge = clay.rc_row_badge[c][r];
                    HBRUSH b_br = CreateSolidBrush(badge_bg_col);
                    HPEN b_pen = CreatePen(PS_SOLID, 1, badge_border_col);
                    HBRUSH old_b_br = (HBRUSH)SelectObject(mem_dc, b_br);
                    HPEN old_b_pen = (HPEN)SelectObject(mem_dc, b_pen);
                    RoundRect(mem_dc, rc_badge.left, rc_badge.top, rc_badge.right, rc_badge.bottom, 6, 6);
                    SelectObject(mem_dc, old_b_pen);
                    SelectObject(mem_dc, old_b_br);
                    DeleteObject(b_pen);
                    DeleteObject(b_br);

                    SetTextColor(mem_dc, badge_text_col);
                    SelectObject(mem_dc, f_key);
                    DrawTextA(mem_dc, s_sc_card_entries[c][r].key, -1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                }
            }

            /* 5. Footer Hint */
            SetTextColor(mem_dc, th->text_secondary);
            SelectObject(mem_dc, g_font_primary_regular);
            DrawTextA(mem_dc, "Press Ctrl+H (Cmd+H) or Esc to close this dialog", -1, &clay.rc_footer_hint, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_BUTTON) {
                bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;
                HBRUSH bg_brush = CreateSolidBrush(is_pressed ? th->btn_bg_pressed : th->btn_bg);
                FillRect(dis->hDC, &dis->rcItem, bg_brush);
                DeleteObject(bg_brush);

                HPEN pen = CreatePen(PS_SOLID, 1, th->btn_border);
                HPEN old_pen = (HPEN)SelectObject(dis->hDC, pen);
                SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, 4, 4);
                SelectObject(dis->hDC, old_pen);
                DeleteObject(pen);

                char text[64] = {0};
                GetWindowTextA(dis->hwndItem, text, sizeof(text));
                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, th->btn_text);
                SelectObject(dis->hDC, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));

                RECT rc_t = dis->rcItem;
                if (is_pressed) { rc_t.left += 1; rc_t.top += 1; }
                DrawTextA(dis->hDC, text, -1, &rc_t, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (cmd == IDOK || cmd == IDCANCEL) {
                if (data) data->is_done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }

        case WM_CLOSE: {
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_keyboard_shortcuts_dialog(HWND parent_hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_shortcuts_class_registered = false;
    if (!s_shortcuts_class_registered) {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.style         = CS_DBLCLKS;
        wc.lpfnWndProc   = ShortcutsModalWndProc;
        wc.hInstance     = hinst;
        wc.lpszClassName = "ZuPatherShortcutsModal";
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_shortcuts_class_registered = true;
    }

    int dlg_w = 1120;
    int dlg_h = 740;

    RECT rc_dlg = { 0, 0, dlg_w, dlg_h };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int final_w = rc_dlg.right - rc_dlg.left;
    int final_h = rc_dlg.bottom - rc_dlg.top;

    RECT rc_parent = {0};
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        GetWindowRect(parent_hwnd, &rc_parent);
    } else {
        GetWindowRect(GetDesktopWindow(), &rc_parent);
    }

    int cx = rc_parent.left + ((rc_parent.right - rc_parent.left) - final_w) / 2;
    int cy = rc_parent.top + ((rc_parent.bottom - rc_parent.top) - final_h) / 2;

    ShortcutsModalData data;
    memset(&data, 0, sizeof(data));
    data.is_done = false;

    HWND prev_modal = g_active_modal_dlg;
    BOOL parent_was_enabled = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        parent_was_enabled = IsWindowEnabled(parent_hwnd);
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, FALSE);
        }
    }

    HWND hwnd_dlg = CreateWindowExA(
        WS_EX_DLGMODALFRAME,
        "ZuPatherShortcutsModal",
        "Keyboard Shortcuts - ZuPather",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
        cx, cy, final_w, final_h,
        parent_hwnd, NULL, hinst, &data
    );

    if (!hwnd_dlg) {
        if (parent_hwnd && IsWindow(parent_hwnd) && parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        return;
    }

    update_window_theme_attributes(hwnd_dlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hwnd_dlg;
    SetFocus(hwnd_dlg);

    MSG msg;
    while (!data.is_done && IsWindow(hwnd_dlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN) {
            bool ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (msg.wParam == VK_ESCAPE || msg.wParam == VK_RETURN || (ctrl_down && (msg.wParam == 'H' || msg.wParam == 'h'))) {
                data.is_done = true;
                DestroyWindow(hwnd_dlg);
                break;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev_modal;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (parent_was_enabled) {
            EnableWindow(parent_hwnd, TRUE);
        }
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
}

/* ============================================================================
 * ZuCompleluxe v0.8.1+ ExtraVar Modals: Manage Variants
 * ============================================================================ */

#define ID_VAR_EDIT_ID        7120
#define ID_VAR_EDIT_DISP      7121
#define ID_VAR_BTN_ADD        7122
#define ID_VAR_BTN_DEL        7123
#define ID_VAR_LIST           7124
#define ID_VAR_BTN_CLOSE      7125
#define ID_VAR_EDIT_LEVELDISP 7126

typedef struct {
    HWND hwnd_list;
    WNDPROC orig_list_proc;
    int hover_idx;
    HWND hwnd_edit_id;
    HWND hwnd_edit_disp;
    HWND hwnd_edit_leveldisp;
    HWND hwnd_btn_add;
    HWND hwnd_btn_del;
    HWND hwnd_btn_close;
    bool is_done;
} ManageVariantsModalData;

static void fill_variants_edits_from_selection(ManageVariantsModalData *data) {
    if (!data || !data->hwnd_list || !IsWindow(data->hwnd_list)) return;
    int sel = (int)SendMessage(data->hwnd_list, LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= g_level_variant_count) return;
    const LevelVariantDef *vd = &g_level_variants[sel];
    ZpEffectiveMapAttrs eff;
    zupather_get_effective_map_attrs_for(vd->id, &eff);
    if (data->hwnd_edit_id) SetWindowTextA(data->hwnd_edit_id, vd->id);
    if (data->hwnd_edit_disp) SetWindowTextA(data->hwnd_edit_disp, vd->dispname);
    if (data->hwnd_edit_leveldisp) SetWindowTextA(data->hwnd_edit_leveldisp, eff.dispname);
}

static ManageVariantsModalData *g_variants_modal_data = NULL;

static void save_variants_ui_state(ManageVariantsModalData *data, bool write_ini) {
    if (!data || !data->hwnd_list || !IsWindow(data->hwnd_list)) return;
    int sel = (int)SendMessage(data->hwnd_list, LB_GETCURSEL, 0, 0);
    if (sel >= 0 && sel < g_level_variant_count) {
        strncpy(g_ui_variants_sel, g_level_variants[sel].id, sizeof(g_ui_variants_sel) - 1);
        g_ui_variants_sel[sizeof(g_ui_variants_sel) - 1] = '\0';
    }
    int top = (int)SendMessage(data->hwnd_list, LB_GETTOPINDEX, 0, 0);
    if (top != LB_ERR && top >= 0) {
        g_ui_variants_scroll = top;
    }
    if (write_ini) {
        save_zuma_config();
    }
}

static LRESULT CALLBACK ManageVariantsListSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ManageVariantsModalData *data = g_variants_modal_data;
    WNDPROC orig = (data && data->orig_list_proc) ? data->orig_list_proc : DefWindowProcA;
    if (!data) return orig(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            LRESULT item = CallWindowProcA(orig, hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
            int new_hover = (HIWORD(item) == 0 && (int)LOWORD(item) < g_level_variant_count)
                ? (int)LOWORD(item)
                : -1;
            if (new_hover != data->hover_idx) {
                int old_hover = data->hover_idx;
                data->hover_idx = new_hover;
                zp_invalidate_listbox_item(hwnd, old_hover);
                zp_invalidate_listbox_item(hwnd, new_hover);
            }
            TRACKMOUSEEVENT tme;
            memset(&tme, 0, sizeof(tme));
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE:
            if (data->hover_idx != -1) {
                int old_hover = data->hover_idx;
                data->hover_idx = -1;
                zp_invalidate_listbox_item(hwnd, old_hover);
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT res = CallWindowProcA(orig, hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, NULL, FALSE);
            return res;
        }
        case WM_VSCROLL:
        case WM_MOUSEWHEEL: {
            LRESULT res = CallWindowProcA(orig, hwnd, msg, wParam, lParam);
            int top = (int)SendMessage(hwnd, LB_GETTOPINDEX, 0, 0);
            if (top != LB_ERR && top >= 0) g_ui_variants_scroll = top;
            return res;
        }
    }
    return CallWindowProcA(orig, hwnd, msg, wParam, lParam);
}

static void refresh_variants_listbox(ManageVariantsModalData *data) {
    if (!data || !data->hwnd_list) return;
    SendMessage(data->hwnd_list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_level_variant_count; ++i) {
        ZpEffectiveMapAttrs eff;
        zupather_get_effective_map_attrs_for(g_level_variants[i].id, &eff);
        char line[256];
        snprintf(line, sizeof(line), "%s | %s | %s",
                 g_level_variants[i].id,
                 g_level_variants[i].dispname[0] ? g_level_variants[i].dispname : g_level_variants[i].id,
                 eff.dispname[0] ? eff.dispname : "");
        SendMessageA(data->hwnd_list, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (g_level_variant_count > 0) {
        int sel_idx = 0;
        if (g_ui_variants_sel[0] != '\0') {
            for (int i = 0; i < g_level_variant_count; ++i) {
                if (_stricmp(g_level_variants[i].id, g_ui_variants_sel) == 0) {
                    sel_idx = i;
                    break;
                }
            }
        }
        SendMessage(data->hwnd_list, LB_SETCURSEL, sel_idx, 0);
        if (g_ui_variants_scroll > 0) {
            int max_top = g_level_variant_count - 1;
            int restore_top = (g_ui_variants_scroll <= max_top) ? g_ui_variants_scroll : max_top;
            SendMessage(data->hwnd_list, LB_SETTOPINDEX, restore_top, 0);
        }
    }
}

static LRESULT CALLBACK ManageVariantsModalWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const ThemeColors *th = get_theme();
    ManageVariantsModalData *data = (ManageVariantsModalData *)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    bool is_dark = (g_current_theme == THEME_DARK);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTA *cs = (CREATESTRUCTA *)lParam;
            data = (ManageVariantsModalData *)cs->lpCreateParams;
            g_variants_modal_data = data;
            SetWindowLongPtrA(hwnd, GWLP_USERDATA, (LONG_PTR)data);
            HINSTANCE hinst = GetModuleHandle(NULL);

            RECT rc_c = {0};
            GetClientRect(hwnd, &rc_c);
            ZupatherClayManageVariantsLayout clay;
            zupather_clay_layout_manage_variants(rc_c.right > 0 ? rc_c.right : 540, &clay);

            data->hwnd_list = CreateWindowA(
                "LISTBOX", "",
                WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                clay.rc_list.left, clay.rc_list.top,
                clay.rc_list.right - clay.rc_list.left,
                clay.rc_list.bottom - clay.rc_list.top,
                hwnd, (HMENU)ID_VAR_LIST, hinst, NULL
            );
            SendMessage(data->hwnd_list, WM_SETFONT, (WPARAM)g_font_mono_regular, TRUE);
            SendMessage(data->hwnd_list, LB_SETITEMHEIGHT, 0, 24);
            apply_control_dark_mode(data->hwnd_list, is_dark);
            data->hover_idx = -1;
            data->orig_list_proc = (WNDPROC)SetWindowLongPtrA(
                data->hwnd_list, GWLP_WNDPROC, (LONG_PTR)ManageVariantsListSubclassProc
            );
            refresh_variants_listbox(data);

            data->hwnd_edit_id = CreateWindowA(
                "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP,
                clay.rc_edit_id.left, clay.rc_edit_id.top,
                clay.rc_edit_id.right - clay.rc_edit_id.left,
                clay.rc_edit_id.bottom - clay.rc_edit_id.top,
                hwnd, (HMENU)ID_VAR_EDIT_ID, hinst, NULL
            );
            SendMessage(data->hwnd_edit_id, WM_SETFONT, (WPARAM)g_font_mono_regular, TRUE);

            data->hwnd_edit_disp = CreateWindowA(
                "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP,
                clay.rc_edit_disp.left, clay.rc_edit_disp.top,
                clay.rc_edit_disp.right - clay.rc_edit_disp.left,
                clay.rc_edit_disp.bottom - clay.rc_edit_disp.top,
                hwnd, (HMENU)ID_VAR_EDIT_DISP, hinst, NULL
            );
            SendMessage(data->hwnd_edit_disp, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

            data->hwnd_edit_leveldisp = CreateWindowA(
                "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP,
                clay.rc_edit_leveldisp.left, clay.rc_edit_leveldisp.top,
                clay.rc_edit_leveldisp.right - clay.rc_edit_leveldisp.left,
                clay.rc_edit_leveldisp.bottom - clay.rc_edit_leveldisp.top,
                hwnd, (HMENU)ID_VAR_EDIT_LEVELDISP, hinst, NULL
            );
            SendMessage(data->hwnd_edit_leveldisp, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);

            fill_variants_edits_from_selection(data);

            data->hwnd_btn_add = CreateWindowA(
                "BUTTON", "Add / Update", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_add.left, clay.rc_btn_add.top,
                clay.rc_btn_add.right - clay.rc_btn_add.left,
                clay.rc_btn_add.bottom - clay.rc_btn_add.top,
                hwnd, (HMENU)ID_VAR_BTN_ADD, hinst, NULL
            );
            data->hwnd_btn_del = CreateWindowA(
                "BUTTON", "Remove Selected", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_del.left, clay.rc_btn_del.top,
                clay.rc_btn_del.right - clay.rc_btn_del.left,
                clay.rc_btn_del.bottom - clay.rc_btn_del.top,
                hwnd, (HMENU)ID_VAR_BTN_DEL, hinst, NULL
            );
            data->hwnd_btn_close = CreateWindowA(
                "BUTTON", "Done", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                clay.rc_btn_close.left, clay.rc_btn_close.top,
                clay.rc_btn_close.right - clay.rc_btn_close.left,
                clay.rc_btn_close.bottom - clay.rc_btn_close.top,
                hwnd, (HMENU)ID_VAR_BTN_CLOSE, hinst, NULL
            );
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            ZupatherClayManageVariantsLayout clay;
            zupather_clay_layout_manage_variants(rc.right, &clay);

            HBRUSH bg_br = CreateSolidBrush(is_dark ? RGB(20, 23, 30) : RGB(244, 246, 250));
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            SetBkMode(mem_dc, TRANSPARENT);
            SelectObject(mem_dc, g_font_primary_bold);
            SetTextColor(mem_dc, th->text_accent_blue);
            DrawTextA(mem_dc, "Level Variants (<Variant> / ExtraVar v0.8.3+)", -1, &clay.rc_hdr, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            SelectObject(mem_dc, g_font_primary_regular);
            SetTextColor(mem_dc, th->text_secondary);
            DrawTextA(mem_dc, "Select a variant to edit its ID, short switcher label (dispname), and full in-game title (<DispName>).", -1, &clay.rc_sub, DT_LEFT | DT_WORDBREAK);

            SetTextColor(mem_dc, th->text_dim);
            DrawTextA(mem_dc, "Variant ID (e.g. oval):", -1, &clay.rc_lbl_id, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
            DrawTextA(mem_dc, "Skin Switcher Label (dispname, e.g. Oval):", -1, &clay.rc_lbl_disp, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
            DrawTextA(mem_dc, "In-Game Level Title (<DispName>, e.g. Oval of Doom):", -1, &clay.rc_lbl_leveldisp, DT_SINGLELINE | DT_LEFT | DT_VCENTER);

            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem_dc, 0, 0, SRCCOPY);
            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT lpmi = (LPMEASUREITEMSTRUCT)lParam;
            if (lpmi->CtlType == ODT_LISTBOX) {
                lpmi->itemHeight = 24;
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLORLISTBOX: {
            HDC hdc_lb = (HDC)wParam;
            SetTextColor(hdc_lb, th->text_primary);
            SetBkColor(hdc_lb, is_dark ? RGB(24, 27, 33) : RGB(255, 255, 255));
            static HBRUSH s_var_lb_br_light = NULL;
            static HBRUSH s_var_lb_br_dark = NULL;
            if (!s_var_lb_br_light) s_var_lb_br_light = CreateSolidBrush(RGB(255, 255, 255));
            if (!s_var_lb_br_dark)  s_var_lb_br_dark  = CreateSolidBrush(RGB(24, 27, 33));
            return (LRESULT)(is_dark ? s_var_lb_br_dark : s_var_lb_br_light);
        }
        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlType == ODT_LISTBOX && dis->CtlID == ID_VAR_LIST) {
                if (dis->itemID == (UINT)-1) return TRUE;
                bool is_sel = (dis->itemState & ODS_SELECTED) != 0;
                bool is_focused = (GetFocus() == dis->hwndItem) || ((dis->itemState & ODS_FOCUS) != 0);
                bool is_hovered = (data && (int)dis->itemID == data->hover_idx);
                COLORREF list_bg = is_dark ? RGB(24, 27, 33) : RGB(255, 255, 255);
                draw_zp_listbox_row_bg(dis->hDC, &dis->rcItem, is_sel, is_focused, is_hovered, th->text_accent_blue, list_bg);

                const char *id_str = "";
                const char *disp_str = "";
                char ldisp_buf[128] = "";
                if (dis->itemID < (UINT)g_level_variant_count) {
                    id_str = g_level_variants[dis->itemID].id;
                    disp_str = g_level_variants[dis->itemID].dispname[0]
                        ? g_level_variants[dis->itemID].dispname
                        : g_level_variants[dis->itemID].id;
                    ZpEffectiveMapAttrs eff;
                    zupather_get_effective_map_attrs_for(id_str, &eff);
                    snprintf(ldisp_buf, sizeof(ldisp_buf), "%s", eff.dispname);
                }

                SetBkMode(dis->hDC, TRANSPARENT);
                HFONT old_f = (HFONT)SelectObject(dis->hDC, g_font_mono_bold ? g_font_mono_bold : g_font_primary_bold);
                SetTextColor(dis->hDC, is_sel ? (is_dark ? RGB(255, 255, 255) : RGB(8, 32, 72)) : th->text_primary);
                RECT rc_left = dis->rcItem;
                rc_left.left += 10;
                rc_left.right = dis->rcItem.left + 125;
                DrawTextA(dis->hDC, id_str, -1, &rc_left, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

                SelectObject(dis->hDC, g_font_primary_regular);
                SetTextColor(dis->hDC, is_sel ? (is_dark ? RGB(195, 224, 255) : RGB(32, 68, 128)) : th->text_secondary);
                RECT rc_mid = dis->rcItem;
                rc_mid.left = dis->rcItem.left + 130;
                rc_mid.right = dis->rcItem.left + 250;
                DrawTextA(dis->hDC, disp_str, -1, &rc_mid, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

                RECT rc_right = dis->rcItem;
                rc_right.left = dis->rcItem.left + 255;
                rc_right.right = dis->rcItem.right - 10;
                DrawTextA(dis->hDC, ldisp_buf, -1, &rc_right, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(dis->hDC, old_f);
                return TRUE;
            }
            if (dis->CtlType == ODT_BUTTON) {
                bool pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool is_pri = (dis->CtlID == ID_VAR_BTN_CLOSE || dis->CtlID == ID_VAR_BTN_ADD);
                COLORREF bg = is_pri
                    ? (pressed ? RGB(45, 115, 195) : th->text_accent_blue)
                    : (pressed ? th->btn_bg_pressed : th->btn_bg);
                COLORREF bd = is_pri ? bg : th->btn_border;
                COLORREF tc = is_pri ? (is_dark ? RGB(14, 18, 24) : RGB(255, 255, 255)) : th->text_primary;
                HBRUSH br = CreateSolidBrush(bg);
                FillRect(dis->hDC, &dis->rcItem, br);
                DeleteObject(br);
                HPEN pen = CreatePen(PS_SOLID, 1, bd);
                HPEN old_p = (HPEN)SelectObject(dis->hDC, pen);
                HBRUSH old_b = (HBRUSH)SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
                RoundRect(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom, 4, 4);
                SelectObject(dis->hDC, old_b);
                SelectObject(dis->hDC, old_p);
                DeleteObject(pen);
                char txt[64] = {0};
                GetWindowTextA(dis->hwndItem, txt, sizeof(txt));
                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, tc);
                SelectObject(dis->hDC, g_font_primary_bold);
                DrawTextA(dis->hDC, txt, -1, &dis->rcItem, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            int cmd = LOWORD(wParam);
            if (!data) break;
            if (cmd == ID_VAR_BTN_ADD) {
                char vid[64] = {0}, vdisp[64] = {0}, vldisp[128] = {0};
                GetWindowTextA(data->hwnd_edit_id, vid, sizeof(vid));
                GetWindowTextA(data->hwnd_edit_disp, vdisp, sizeof(vdisp));
                if (data->hwnd_edit_leveldisp) GetWindowTextA(data->hwnd_edit_leveldisp, vldisp, sizeof(vldisp));
                if (vid[0] && !zupather_is_var_default(vid)) {
                    if (g_level_variant_count == 0 && !show_extravar_warning_dialog(hwnd)) return 0;
                    undo_ensure_baseline();
                    int vidx = zupather_find_or_add_variant(vid, vdisp[0] ? vdisp : NULL, NULL, NULL);
                    if (vidx >= 0 && vidx < g_level_variant_count && vdisp[0]) {
                        snprintf(g_level_variants[vidx].dispname, sizeof(g_level_variants[vidx].dispname), "%s", vdisp);
                    }
                    zupather_set_variant_dispname_by_id(vid, vldisp);
                    strncpy(g_ui_variants_sel, vid, sizeof(g_ui_variants_sel) - 1);
                    g_ui_variants_sel[sizeof(g_ui_variants_sel) - 1] = '\0';
                    undo_snapshot_capture("Add / Update Level Variant");
                    refresh_variants_listbox(data);
                    sync_all_map_attr_edits_from_state_force(true);
                    invalidate_hud_cache();
                    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
                        create_main_menu(g_hwnd_main);
                        update_window_title();
                        InvalidateRect(g_hwnd_main, NULL, FALSE);
                        update_status_bar();
                    }
                }
            } else if (cmd == ID_VAR_BTN_DEL) {
                int sel = (int)SendMessage(data->hwnd_list, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < g_level_variant_count) {
                    undo_ensure_baseline();
                    zupather_remove_variant_at(sel);
                    undo_snapshot_capture("Remove Level Variant");
                    refresh_variants_listbox(data);
                    fill_variants_edits_from_selection(data);
                    sync_all_map_attr_edits_from_state_force(true);
                    invalidate_hud_cache();
                    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
                        create_main_menu(g_hwnd_main);
                        update_window_title();
                        InvalidateRect(g_hwnd_main, NULL, FALSE);
                        update_status_bar();
                    }
                }
            } else if (cmd == ID_VAR_LIST && HIWORD(wParam) == LBN_SELCHANGE) {
                save_variants_ui_state(data, false);
                fill_variants_edits_from_selection(data);
            } else if (cmd == ID_VAR_BTN_CLOSE) {
                data->is_done = true;
                DestroyWindow(hwnd);
            }
            break;
        }
        case WM_CLOSE:
            if (data) data->is_done = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (data) {
                save_variants_ui_state(data, true);
            }
            if (g_variants_modal_data == data) g_variants_modal_data = NULL;
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void show_manage_variants_dialog(HWND parent_hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);
    static bool s_cls_reg = false;
    if (!s_cls_reg) {
        WNDCLASSA wc = {0};
        wc.lpfnWndProc = ManageVariantsModalWndProc;
        wc.hInstance = hinst;
        wc.lpszClassName = "ZuPatherManageVariantsModal";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassA(&wc);
        s_cls_reg = true;
    }
    ZupatherClayManageVariantsLayout clay;
    zupather_clay_layout_manage_variants(540, &clay);
    RECT rc_dlg = { 0, 0, clay.dialog_width, clay.dialog_height };
    AdjustWindowRectEx(&rc_dlg, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    int w = rc_dlg.right - rc_dlg.left, h = rc_dlg.bottom - rc_dlg.top;
    RECT rc_p = {0};
    GetWindowRect((parent_hwnd && IsWindow(parent_hwnd)) ? parent_hwnd : GetDesktopWindow(), &rc_p);
    int cx = rc_p.left + ((rc_p.right - rc_p.left) - w) / 2;
    int cy = rc_p.top + ((rc_p.bottom - rc_p.top) - h) / 2;

    ManageVariantsModalData data = {0};
    HWND prev = g_active_modal_dlg;
    BOOL was_en = TRUE;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        was_en = IsWindowEnabled(parent_hwnd);
        if (was_en) EnableWindow(parent_hwnd, FALSE);
    }

    HWND hdlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "ZuPatherManageVariantsModal",
                                "Manage Level Variants - ZuPather",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
                                cx, cy, w, h, parent_hwnd, NULL, hinst, &data);
    if (!hdlg) {
        if (parent_hwnd && IsWindow(parent_hwnd) && was_en) EnableWindow(parent_hwnd, TRUE);
        return;
    }
    update_window_theme_attributes(hdlg, g_current_theme == THEME_DARK);
    g_active_modal_dlg = hdlg;

    MSG msg;
    while (!data.is_done && IsWindow(hdlg) && GetMessageA(&msg, NULL, 0, 0)) {
        if (data.is_done) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            SendMessage(hdlg, WM_COMMAND, ID_VAR_BTN_CLOSE, 0);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    g_active_modal_dlg = prev;
    if (parent_hwnd && IsWindow(parent_hwnd)) {
        if (was_en) EnableWindow(parent_hwnd, TRUE);
        SetForegroundWindow(parent_hwnd);
        SetFocus(parent_hwnd);
    }
    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        create_main_menu(g_hwnd_main);
    }
}
