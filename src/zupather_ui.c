#include "zupather_state.h"
#include "zupather_error_report.h"
#include "hud_overlay.h"
#include "canvas_render.h"
#include "level_io.h"
#include "dialog_modals.h"
#include "layout_editor.h"
#include "undo_redo.h"
#if defined(_WIN32) && !defined(__APPLE__)
#include <mmsystem.h>
#include <timeapi.h>
#endif

static WNDPROC g_orig_edit_proc = NULL;
static WNDPROC g_orig_status_proc = NULL;
static WNDPROC g_orig_tb_btn_proc = NULL;
static bool s_drag_canvas_ctrl_pending = false;
static bool s_drag_canvas_moved        = false;
static char s_status_part_text[4][256] = {
    "No active canvas | Ctrl+N: New Canvas | Ctrl+O: Open Canvas | Ctrl+Shift+M: Map Manager",
    "---",
    "X: ---",
    "Y: ---"
};

static HWND g_hwnd_toolbar_scroll = NULL;
static LRESULT CALLBACK ToolbarLeftProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK ToolbarScrollProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK ToolbarRightProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
static LRESULT CALLBACK StatusBarSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void apply_theme(HWND hwnd, AppTheme new_theme);
static void apply_menu_dark_mode_to_hwnd(HWND hwnd);


/* Calculate uniform, dynamically fitted toolbar button widths and positions.
 * Ensures the padding from text to outer border is mathematically identical across all buttons. */
static void calculate_toolbar_button_layout(int xs[4], int ws[4]) {
    HWND btns[] = { g_btn_canvas, g_btn_element, g_btn_curve, g_btn_overlay };
    const char *fallback_texts[] = {
        "Canvas",
        "Element",
        "Curve",
        "Overlay"
    };
    const int PADDING_X = 18; /* Exactly 9px left padding + 9px right padding for all buttons */
    const int GAP = 4;        /* 4px gap between buttons */

    HDC hdc = g_hwnd_toolbar_left ? GetDC(g_hwnd_toolbar_left) : NULL;
    HFONT old_f = NULL;
    if (hdc && g_font_primary_regular) {
        old_f = (HFONT)SelectObject(hdc, g_font_primary_regular);
    }

    int cur_x = 8;
    for (int i = 0; i < 4; ++i) {
        int text_w = 0;
        wchar_t wtext[64] = {0};
        if (btns[i]) {
            GetWindowTextW(btns[i], wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));
        }
        if (hdc && wtext[0]) {
            SIZE sz;
            if (GetTextExtentPoint32W(hdc, wtext, (int)wcslen(wtext), &sz)) {
                text_w = sz.cx;
            }
        }
        if (text_w <= 0 && hdc) {
            SIZE sz;
            if (GetTextExtentPoint32A(hdc, fallback_texts[i], (int)strlen(fallback_texts[i]), &sz)) {
                text_w = sz.cx;
            }
        }
        if (text_w <= 0) {
            text_w = (int)strlen(fallback_texts[i]) * 7;
        }

        ws[i] = text_w + PADDING_X;
        xs[i] = cur_x;
        cur_x += ws[i] + GAP;
    }

    if (hdc) {
        if (old_f) SelectObject(hdc, old_f);
        ReleaseDC(g_hwnd_toolbar_left, hdc);
    }
}

static int get_toolbar_needed_width(void) {
    int xs[4], ws[4];
    calculate_toolbar_button_layout(xs, ws);
    return xs[3] + ws[3] + 8;
}

static void get_toolbar_action_buttons_geometry(int tb_w, int *out_lb_x, int *out_lb_w, int *out_mm_x, int *out_mm_w) {
    int mm_w = 48;
    int lb_w = 60;
    HDC hdc = g_hwnd_toolbar_left ? GetDC(g_hwnd_toolbar_left) : NULL;
    if (hdc) {
        HFONT old_f = g_font_primary_bold ? (HFONT)SelectObject(hdc, g_font_primary_bold) : NULL;
        SIZE sz;
        if (GetTextExtentPoint32A(hdc, "Map", 3, &sz)) {
            mm_w = sz.cx + 18;
        }
        if (GetTextExtentPoint32A(hdc, "Layout", 6, &sz)) {
            lb_w = sz.cx + 18;
        }
        if (old_f) SelectObject(hdc, old_f);
        ReleaseDC(g_hwnd_toolbar_left, hdc);
    }
    int mm_x = tb_w - mm_w - 8;
    if (mm_x < 8) mm_x = 8;
    int lb_x = mm_x - lb_w - 6;
    if (lb_x < 8) lb_x = 8;

    if (out_mm_x) *out_mm_x = mm_x;
    if (out_mm_w) *out_mm_w = mm_w;
    if (out_lb_x) *out_lb_x = lb_x;
    if (out_lb_w) *out_lb_w = lb_w;
}

static int get_toolbar_avail_width(void) {
    if (!g_hwnd_toolbar_left) return 0;
    RECT rc;
    GetClientRect(g_hwnd_toolbar_left, &rc);
    int tb_w = rc.right - rc.left;
    int lb_x, lb_w, mm_x, mm_w;
    get_toolbar_action_buttons_geometry(tb_w, &lb_x, &lb_w, &mm_x, &mm_w);
    int avail_w = lb_x - 4; /* Tepat di sebelah kiri tombol Layout */
    return avail_w > 0 ? avail_w : 0;
}

/* Grab Scroll Geometry calculation */
static int get_toolbar_max_scroll(void) {
    int avail_w = get_toolbar_avail_width();
    int needed = get_toolbar_needed_width();
    int max_s = needed - avail_w;
    return max_s > 0 ? max_s : 0;
}

static bool get_grab_scroll_geometry(int *out_track_x, int *out_track_w, int *out_thumb_x, int *out_thumb_w) {
    int avail_w = get_toolbar_avail_width();
    int needed = get_toolbar_needed_width();
    int max_s = needed - avail_w;
    if (max_s <= 0) return false;

    int track_x = 8;
    int track_w = avail_w - 16;
    if (track_w <= 30) return false;

    float vis_ratio = (float)avail_w / (float)needed;
    int thumb_w = (int)roundf((float)track_w * vis_ratio);
    if (thumb_w < 35) thumb_w = 35;
    if (thumb_w > track_w) thumb_w = track_w;

    float scroll_ratio = (max_s > 0) ? ((float)g_tb_scroll_x / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_x = track_x + (int)roundf(scroll_ratio * (float)(track_w - thumb_w));

    if (out_track_x) *out_track_x = track_x;
    if (out_track_w) *out_track_w = track_w;
    if (out_thumb_x) *out_thumb_x = thumb_x;
    if (out_thumb_w) *out_thumb_w = thumb_w;
    return true;
}

static void update_toolbar_buttons_layout(void) {
    if (!g_hwnd_toolbar_left) return;
    RECT rc_tb;
    GetClientRect(g_hwnd_toolbar_left, &rc_tb);
    int tb_w = rc_tb.right - rc_tb.left;

    int lb_x, lb_w, mm_x, mm_w;
    get_toolbar_action_buttons_geometry(tb_w, &lb_x, &lb_w, &mm_x, &mm_w);

    int avail_w = lb_x - 4; /* Tepat di sebelah kiri tombol "Layout" */
    if (avail_w < 0) avail_w = 0;

    if (g_hwnd_toolbar_scroll) {
        SetWindowPos(g_hwnd_toolbar_scroll, NULL, 0, 0, avail_w, TOOLBAR_HEIGHT,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (g_btn_manage_layout) {
        SetWindowPos(g_btn_manage_layout, NULL, lb_x, 5, lb_w, 26,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (g_btn_manage_maps) {
        SetWindowPos(g_btn_manage_maps, NULL, mm_x, 5, mm_w, 26,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    int max_s = get_toolbar_max_scroll();
    if (g_tb_scroll_x > max_s) g_tb_scroll_x = max_s;
    if (g_tb_scroll_x < 0) g_tb_scroll_x = 0;

    int xs[4], ws[4];
    calculate_toolbar_button_layout(xs, ws);
    HWND btns[] = { g_btn_canvas, g_btn_element, g_btn_curve, g_btn_overlay };

    HDWP hdwp = BeginDeferWindowPos(4);
    for (int i = 0; i < 4; ++i) {
        if (btns[i]) {
            hdwp = DeferWindowPos(hdwp, btns[i], NULL, xs[i] - g_tb_scroll_x, 5, ws[i], 26,
                                  SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    EndDeferWindowPos(hdwp);

    refresh_toolbar_buttons();
}

/* Force instant synchronous redraw on all toolbar buttons without message queue lag */
void refresh_toolbar_buttons(void) {
    if (!g_hwnd_toolbar_left) return;
    HWND btns[] = { g_btn_canvas, g_btn_element, g_btn_curve, g_btn_overlay, g_btn_manage_layout, g_btn_manage_maps };
    for (int i = 0; i < 6; ++i) {
        if (btns[i]) {
            RedrawWindow(btns[i], NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
        }
    }
    if (g_hwnd_toolbar_scroll) {
        RedrawWindow(g_hwnd_toolbar_scroll, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
    }
    RedrawWindow(g_hwnd_toolbar_left, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
}

/* Helper to draw owner-drawn buttons cleanly across all toolbars and views */
static void draw_custom_button(LPDRAWITEMSTRUCT dis) {
    if (!dis) return;
    const ThemeColors *th = get_theme();
    bool is_pressed = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF bg_color = is_pressed ? th->btn_bg_pressed : th->btn_bg;
    if (dis->CtlID == ID_BTN_MANAGE_MAPS) {
        bg_color = is_pressed ? RGB(18, 70, 140) : (g_current_theme == THEME_DARK ? RGB(30, 42, 60) : RGB(232, 240, 252));
    } else if (dis->CtlID == ID_BTN_MANAGE_LAYOUT) {
        bg_color = is_pressed ? (g_current_theme == THEME_DARK ? RGB(35, 38, 45) : RGB(225, 226, 230))
                              : (g_current_theme == THEME_DARK ? RGB(26, 30, 36) : RGB(238, 239, 242));
    }
    HBRUSH bg_brush = CreateSolidBrush(bg_color);
    FillRect(dis->hDC, &dis->rcItem, bg_brush);
    DeleteObject(bg_brush);

    COLORREF border_color = th->btn_border;
    if (dis->CtlID == ID_BTN_MANAGE_MAPS) {
        border_color = th->text_accent_blue;
    } else if (dis->CtlID == ID_BTN_MANAGE_LAYOUT) {
        border_color = (g_current_theme == THEME_DARK ? RGB(55, 62, 72) : RGB(195, 198, 204));
    } else if (dis->CtlID == ID_BTN_CANVAS && g_mode_canvas) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_ELEMENT && g_mode_element) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_CURVE && g_mode_curve) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_OVERLAY && g_mode_overlay) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_FROG && g_placing_frog) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_COIN && g_placing_coin) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_CUTOUT && g_placing_cutout) {
        border_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_SPRITE && g_placing_sprite) {
        border_color = th->text_accent_green;
    } else if (is_pressed) {
        border_color = th->text_accent_blue;
    }

    HPEN border_pen = CreatePen(PS_SOLID, 1, border_color);
    HPEN old_pen = (HPEN)SelectObject(dis->hDC, border_pen);
    SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, old_pen);
    DeleteObject(border_pen);

    SetBkMode(dis->hDC, TRANSPARENT);
    COLORREF text_color = is_pressed ? th->text_accent_blue : th->btn_text;
    if (dis->CtlID == ID_BTN_MANAGE_MAPS) {
        text_color = is_pressed ? RGB(255, 255, 255) : th->text_accent_blue;
    } else if (dis->CtlID == ID_BTN_MANAGE_LAYOUT) {
        text_color = (g_current_theme == THEME_DARK ? RGB(110, 118, 130) : RGB(145, 150, 158));
    } else if (dis->CtlID == ID_BTN_CANVAS && g_mode_canvas && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_ELEMENT && g_mode_element && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_CURVE && g_mode_curve && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_OVERLAY && g_mode_overlay && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_FROG && g_placing_frog && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_COIN && g_placing_coin && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_CUTOUT && g_placing_cutout && !is_pressed) {
        text_color = th->text_accent_green;
    } else if (dis->CtlID == ID_BTN_SPRITE && g_placing_sprite && !is_pressed) {
        text_color = th->text_accent_green;
    }
    SetTextColor(dis->hDC, text_color);
    HFONT btn_font = (dis->CtlID == ID_BTN_CANVAS_APPLY) ? g_font_mono_bold :
                     ((dis->CtlID == ID_BTN_MANAGE_MAPS && g_font_primary_bold) ? g_font_primary_bold : g_font_primary_regular);
    SelectObject(dis->hDC, btn_font);

    wchar_t wtext[64];
    GetWindowTextW(dis->hwndItem, wtext, (int)(sizeof(wtext) / sizeof(wtext[0])));

    RECT rc_text = dis->rcItem;
    if (is_pressed) {
        rc_text.left += 1;
        rc_text.top += 1;
    }
    DrawTextW(dis->hDC, wtext, -1, &rc_text, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
}

/* Viewport Procedure for the scrollable container wrapping the 4 authoring buttons:
 * Canvas, Element, Curve, and Overlay.
 * Hardware-clipped to avail_w so it NEVER bleeds or draws over the Map button area! */
static LRESULT CALLBACK ToolbarScrollProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_COMMAND:
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_COMMAND, wParam, lParam);

        case WM_CTLCOLORBTN: {
            const ThemeColors *th = get_theme();
            static HBRUSH s_btn_bg_brush = NULL;
            static COLORREF s_last_btn_bg = 0xFFFFFFFF;
            if (!s_btn_bg_brush || s_last_btn_bg != th->btn_bg) {
                if (s_btn_bg_brush) DeleteObject(s_btn_bg_brush);
                s_btn_bg_brush = CreateSolidBrush(th->btn_bg);
                s_last_btn_bg = th->btn_bg;
            }
            return (LRESULT)s_btn_bg_brush;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis && dis->CtlType == ODT_BUTTON) {
                draw_custom_button(dis);
                return TRUE;
            }
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_DRAWITEM, wParam, lParam);
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            const ThemeColors *th = get_theme();

            /* Solid background */
            HBRUSH brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, brush);
            DeleteObject(brush);

            /* Bottom border */
            HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            MoveToEx(hdc, 0, rc.bottom - 1, NULL);
            LineTo(hdc, rc.right, rc.bottom - 1);

            /* Grab Scroll Bar if overflowing (strictly bounded within the scrollable viewport) */
            int track_x, track_w, thumb_x, thumb_w;
            if (get_grab_scroll_geometry(&track_x, &track_w, &thumb_x, &thumb_w)) {
                int track_y = TOOLBAR_HEIGHT - 6;
                int track_h = 3;

                COLORREF track_col = (g_current_theme == THEME_DARK) ? RGB(38, 42, 50) : RGB(220, 224, 230);
                HBRUSH tr_br = CreateSolidBrush(track_col);
                RECT rc_tr = {track_x, track_y, track_x + track_w, track_y + track_h};
                FillRect(hdc, &rc_tr, tr_br);
                DeleteObject(tr_br);

                COLORREF thumb_col;
                if (g_current_theme == THEME_DARK) {
                    thumb_col = (g_is_dragging_thumb || g_is_dragging_tb_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
                } else {
                    thumb_col = (g_is_dragging_thumb || g_is_dragging_tb_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
                }

                HBRUSH th_br = CreateSolidBrush(thumb_col);
                HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
                SelectObject(hdc, th_pen);
                SelectObject(hdc, th_br);

                RoundRect(hdc, thumb_x, track_y - 1, thumb_x + thumb_w, track_y + track_h + 1, 4, 4);

                DeleteObject(th_pen);
                DeleteObject(th_br);
            }

            SelectObject(hdc, old_pen);
            DeleteObject(pen);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                if (g_is_dragging_thumb || g_is_dragging_tb_bg) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                int track_x, track_w, thumb_x, thumb_w;
                if (get_grab_scroll_geometry(&track_x, &track_w, &thumb_x, &thumb_w)) {
                    POINT pt;
                    GetCursorPos(&pt);
                    ScreenToClient(hwnd, &pt);
                    if (pt.y >= TOOLBAR_HEIGHT - 10 && pt.y <= TOOLBAR_HEIGHT &&
                        pt.x >= track_x && pt.x <= track_x + track_w) {
                        SetCursor(LoadCursor(NULL, IDC_HAND));
                        return TRUE;
                    }
                }
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);
            SetFocus(GetAncestor(hwnd, GA_ROOT));

            int track_x, track_w, thumb_x, thumb_w;
            if (get_grab_scroll_geometry(&track_x, &track_w, &thumb_x, &thumb_w)) {
                int max_s = get_toolbar_max_scroll();
                if (my >= TOOLBAR_HEIGHT - 10 && mx >= track_x && mx <= track_x + track_w) {
                    if (mx >= thumb_x && mx <= thumb_x + thumb_w) {
                        g_is_dragging_thumb = true;
                        g_drag_thumb_mouse_start_x = mx;
                        g_drag_thumb_scroll_start = g_tb_scroll_x;
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    } else {
                        int travel = track_w - thumb_w;
                        if (travel > 0 && max_s > 0) {
                            float ratio = (float)(mx - track_x - thumb_w / 2) / (float)travel;
                            if (ratio < 0.0f) ratio = 0.0f;
                            if (ratio > 1.0f) ratio = 1.0f;
                            g_tb_scroll_x = (int)roundf(ratio * (float)max_s);
                            g_is_dragging_thumb = true;
                            g_drag_thumb_mouse_start_x = mx;
                            g_drag_thumb_scroll_start = g_tb_scroll_x;
                            update_toolbar_buttons_layout();
                            SetCapture(hwnd);
                            return 0;
                        }
                    }
                } else {
                    g_is_dragging_tb_bg = true;
                    g_drag_bg_mouse_start_x = mx;
                    g_drag_bg_scroll_start = g_tb_scroll_x;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lParam);
            if (g_is_dragging_thumb) {
                int track_x, track_w, thumb_x, thumb_w;
                if (get_grab_scroll_geometry(&track_x, &track_w, &thumb_x, &thumb_w)) {
                    int max_s = get_toolbar_max_scroll();
                    int travel = track_w - thumb_w;
                    if (travel > 0 && max_s > 0) {
                        int dx = mx - g_drag_thumb_mouse_start_x;
                        int new_s = g_drag_thumb_scroll_start + (int)roundf((float)dx * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_tb_scroll_x) {
                            g_tb_scroll_x = new_s;
                            update_toolbar_buttons_layout();
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_tb_bg) {
                int max_s = get_toolbar_max_scroll();
                if (max_s > 0) {
                    int dx = mx - g_drag_bg_mouse_start_x;
                    int new_s = g_drag_bg_scroll_start - dx;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_tb_scroll_x) {
                        g_tb_scroll_x = new_s;
                        update_toolbar_buttons_layout();
                    }
                }
                return 0;
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (g_is_dragging_thumb || g_is_dragging_tb_bg) {
                g_is_dragging_thumb = false;
                g_is_dragging_tb_bg = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_CAPTURECHANGED: {
            g_is_dragging_thumb = false;
            g_is_dragging_tb_bg = false;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            int max_s = get_toolbar_max_scroll();
            if (max_s > 0) {
                g_tb_scroll_x -= (zDelta > 0 ? 50 : -50);
                if (g_tb_scroll_x < 0) g_tb_scroll_x = 0;
                if (g_tb_scroll_x > max_s) g_tb_scroll_x = max_s;
                update_toolbar_buttons_layout();
            }
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

/* Master Toolbar Procedure: Hosts the scrollable buttons container and the fixed Map button */
static LRESULT CALLBACK ToolbarLeftProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_COMMAND:
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_COMMAND, wParam, lParam);

        case WM_CTLCOLORBTN: {
            const ThemeColors *th = get_theme();
            static HBRUSH s_btn_bg_brush = NULL;
            static COLORREF s_last_btn_bg = 0xFFFFFFFF;
            if (!s_btn_bg_brush || s_last_btn_bg != th->btn_bg) {
                if (s_btn_bg_brush) DeleteObject(s_btn_bg_brush);
                s_btn_bg_brush = CreateSolidBrush(th->btn_bg);
                s_last_btn_bg = th->btn_bg;
            }
            return (LRESULT)s_btn_bg_brush;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis && dis->CtlType == ODT_BUTTON) {
                draw_custom_button(dis);
                return TRUE;
            }
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_DRAWITEM, wParam, lParam);
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            const ThemeColors *th = get_theme();

            /* Solid background */
            HBRUSH brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, brush);
            DeleteObject(brush);

            /* Bottom border */
            HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            MoveToEx(hdc, 0, rc.bottom - 1, NULL);
            LineTo(hdc, rc.right, rc.bottom - 1);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_SIZE: {
            update_toolbar_buttons_layout();
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            int max_s = get_toolbar_max_scroll();
            if (max_s > 0) {
                g_tb_scroll_x -= (zDelta > 0 ? 50 : -50);
                if (g_tb_scroll_x < 0) g_tb_scroll_x = 0;
                if (g_tb_scroll_x > max_s) g_tb_scroll_x = max_s;
                update_toolbar_buttons_layout();
            }
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

/* Viewport Procedure for the solid Right Panel */
static LRESULT CALLBACK ToolbarRightProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_COMMAND:
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_COMMAND, wParam, lParam);

        case WM_DRAWITEM:
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_DRAWITEM, wParam, lParam);

        case WM_CTLCOLOREDIT:
            return SendMessage(GetAncestor(hwnd, GA_ROOT), WM_CTLCOLOREDIT, wParam, lParam);

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            const ThemeColors *th = get_theme();

            /* Solid background */
            HBRUSH brush = CreateSolidBrush(th->bar_bg);
            FillRect(hdc, &rc, brush);
            DeleteObject(brush);

            /* Left vertical border separating from toolbar buttons */
            HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            MoveToEx(hdc, 0, 0, NULL);
            LineTo(hdc, 0, rc.bottom);

            /* Bottom border */
            MoveToEx(hdc, 0, rc.bottom - 1, NULL);
            LineTo(hdc, rc.right, rc.bottom - 1);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            /* Labels */
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, th->text_secondary);
            SelectObject(hdc, g_font_primary_regular);
            RECT rc_lbl_canvas = {8, 0, 63, TOOLBAR_HEIGHT};
            DrawTextA(hdc, "Canvas:", -1, &rc_lbl_canvas, DT_SINGLELINE | DT_RIGHT | DT_VCENTER);

            SelectObject(hdc, g_font_mono_bold);
            RECT rc_lbl_x = {128, 0, 144, TOOLBAR_HEIGHT};
            DrawTextA(hdc, "x", -1, &rc_lbl_x, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void update_hud_tool_hover_at_client_pos(HWND main_wnd, int mx, int my) {
    if (!main_wnd) return;
    RECT rc_c;
    GetClientRect(main_wnd, &rc_c);
    int client_w = rc_c.right - rc_c.left;
    int work_h = get_workspace_height(main_wnd);

    HudHoverTooltip new_tip;
    bool hit = hit_test_hud_tool_tooltip(mx, my, client_w, work_h, &new_tip);
    if (!hit) new_tip.active = false;

    bool changed = (new_tip.active != g_hud_tool_tooltip.active);
    if (!changed && new_tip.active) {
        changed = (new_tip.anchor_y != g_hud_tool_tooltip.anchor_y ||
                   strcmp(new_tip.title, g_hud_tool_tooltip.title) != 0 ||
                   strcmp(new_tip.tag, g_hud_tool_tooltip.tag) != 0);
    }
    if (changed) {
        g_hud_tool_tooltip = new_tip;
        InvalidateRect(main_wnd, NULL, FALSE);
    }
}

static LRESULT CALLBACK ToolbarBtnTooltipSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tme;
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        tme.dwHoverTime = 0;
        TrackMouseEvent(&tme);

        HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
        if (main_wnd) {
            const char *title = NULL, *tag = NULL, *desc = NULL;
            if (hwnd == g_btn_canvas) {
                title = "Canvas Mode";
                tag   = "Shortcut: Ctrl+M";
                desc  = "Configure logical canvas resolution (W x H), background image, fit/alignment anchors, and global transform behavior.";
            } else if (hwnd == g_btn_element) {
                title = "Element Mode";
                tag   = "Shortcut: Ctrl+E";
                desc  = "Place, move, or remove the Frog shooter (Ctrl+P) and Treasure Coin spawn points (Ctrl+K).";
            } else if (hwnd == g_btn_curve) {
                title = "Curve Mode";
                tag   = "Shortcut: Ctrl+U";
                desc  = "Draw Bezier curve paths, import/export SVG, and paint priority, tunnel, or clump/teleport spans.";
            } else if (hwnd == g_btn_overlay) {
                title = "Overlay Mode";
                tag   = "Shortcut: Ctrl+Shift+O";
                desc  = "Manage Cutout, Sprite, Overlay (pri >= 10), and BackgroundAlpha layers, blend modes, opacity, motion, and when=\"...\" variants.";
            } else if (hwnd == g_btn_manage_layout) {
                title = "Layout Editor (Disabled)";
                tag   = "Shortcut: Ctrl+Shift+L";
                desc  = "Preview or inspect stage progression door/board layout coordinates (currently locked/read-only).";
            } else if (hwnd == g_btn_manage_maps) {
                title = "Map Manager";
                tag   = "Shortcut: Ctrl+Shift+M";
                desc  = "Browse, inspect, or edit Zuma levels and StageProgression entries from your linked Zuma Deluxe folder.";
            }

            if (title && desc) {
                RECT rc_scr = { 0 };
                GetWindowRect(hwnd, &rc_scr);
                POINT pt_tl = { rc_scr.left, rc_scr.top };
                ScreenToClient(main_wnd, &pt_tl);

                HudHoverTooltip new_tip;
                memset(&new_tip, 0, sizeof(new_tip));
                new_tip.active = true;
                new_tip.anchor_below = true;
                new_tip.panel_rc.left = pt_tl.x;
                new_tip.panel_rc.top = 0;
                new_tip.panel_rc.right = pt_tl.x + (rc_scr.right - rc_scr.left);
                new_tip.panel_rc.bottom = TOOLBAR_HEIGHT;
                new_tip.anchor_y = TOOLBAR_HEIGHT + 6;
                snprintf(new_tip.title, sizeof(new_tip.title), "%s", title);
                snprintf(new_tip.tag, sizeof(new_tip.tag), "%s", tag ? tag : "");
                snprintf(new_tip.desc, sizeof(new_tip.desc), "%s", desc);

                bool changed = (!g_hud_tool_tooltip.active ||
                                !g_hud_tool_tooltip.anchor_below ||
                                strcmp(g_hud_tool_tooltip.title, new_tip.title) != 0 ||
                                g_hud_tool_tooltip.panel_rc.left != new_tip.panel_rc.left);
                if (changed) {
                    g_hud_tool_tooltip = new_tip;
                    InvalidateRect(main_wnd, NULL, FALSE);
                }
            }
        }
    } else if (msg == WM_MOUSELEAVE) {
        HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
        if (main_wnd && g_hud_tool_tooltip.active && g_hud_tool_tooltip.anchor_below) {
            g_hud_tool_tooltip.active = false;
            g_hud_tool_tooltip.anchor_below = false;
            InvalidateRect(main_wnd, NULL, FALSE);
        }
    }
    return CallWindowProcA(g_orig_tb_btn_proc ? g_orig_tb_btn_proc : DefWindowProcA, hwnd, msg, wParam, lParam);
}

static int get_zr_diff_edit_index(HWND hwnd) {
    if (!hwnd) return -1;
    for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
        if (i != 12 && g_edit_zr_diff[i] == hwnd) return i;
    }
    return -1;
}

static int get_map_attr_wheel_edit_id(HWND hwnd) {
    if (!hwnd) return 0;
    if (hwnd == g_edit_preview_ball_speed) return ID_EDIT_PREVIEW_BALL_SPEED;
    if (hwnd == g_edit_map_skullrot)       return ID_EDIT_MAP_SKULLROT;
    if (hwnd == g_edit_dev_curvecolor)     return ID_EDIT_DEV_CURVECOLOR;
    if (hwnd == g_edit_dev_bgcolor)        return ID_EDIT_DEV_BGCOLOR;
    if (hwnd == g_edit_dev_huerot)         return ID_EDIT_DEV_HUEROT;
    if (hwnd == g_edit_dev_treasurefreq)   return ID_EDIT_DEV_TREASUREFREQ;
    if (hwnd == g_edit_dev_partime)        return ID_EDIT_DEV_PARTIME;
    return 0;
}

static void step_canvas_dim_wheel(HWND main_wnd, bool is_height, int dir, bool shift_held, bool ctrl_held) {
    if (!g_has_canvas || dir == 0) return;
    int step = ctrl_held ? 100 : (shift_held ? 10 : 1);
    int nw = g_canvas_w;
    int nh = g_canvas_h;
    int s = (dir > 0) ? 1 : -1;
    if (is_height) {
        nh += s * step;
        if (nh < 64) nh = 64;
        if (nh > 8192) nh = 8192;
    } else {
        nw += s * step;
        if (nw < 64) nw = 64;
        if (nw > 8192) nw = 8192;
    }
    if (nw == g_canvas_w && nh == g_canvas_h) return;
    undo_ensure_baseline();
    g_in_canvas_edit_sync = true;
    resize_canvas_with_transform(main_wnd, nw, nh);
    char bw[16], bh[16];
    snprintf(bw, sizeof(bw), "%d", g_canvas_w);
    snprintf(bh, sizeof(bh), "%d", g_canvas_h);
    if (g_edit_cv_w) SetWindowTextA(g_edit_cv_w, bw);
    if (g_edit_cv_h) SetWindowTextA(g_edit_cv_h, bh);
    if (g_edit_w)    SetWindowTextA(g_edit_w, bw);
    if (g_edit_h)    SetWindowTextA(g_edit_h, bh);
    g_in_canvas_edit_sync = false;
    undo_snapshot_capture("Resize Canvas");
    invalidate_hud_cache();
    update_window_title();
    InvalidateRect(main_wnd, NULL, FALSE);
    update_status_bar();
}

/* Subclass procedure for Edit controls to catch Enter and Tab keys */
static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    int zr_char_idx = (msg == WM_CHAR) ? get_zr_diff_edit_index(hwnd) : -1;
    if (zr_char_idx >= 0) {
        bool allow_dot = (zr_char_idx == 0 || zr_char_idx == 10);
        bool allow_neg = (zr_char_idx == 7 || zr_char_idx == 13);
        if ((wParam >= '0' && wParam <= '9') ||
            (allow_dot && wParam == '.') ||
            (allow_neg && wParam == '-') ||
            wParam == VK_BACK || wParam == 8 || wParam == 13 || wParam == 27 ||
            wParam == 1 || wParam == 3 || wParam == 22 || wParam == 24) {
            return CallWindowProcA(g_orig_edit_proc, hwnd, msg, wParam, lParam);
        }
        return 0;
    }
    if (msg == WM_CHAR && hwnd == g_edit_clamp_dist) {
        if ((wParam >= '0' && wParam <= '9') || wParam == '.' ||
            wParam == 'i' || wParam == 'I' || wParam == 'n' || wParam == 'N' ||
            wParam == 'f' || wParam == 'F' || wParam == 't' || wParam == 'T' ||
            wParam == 'y' || wParam == 'Y' ||
            wParam == VK_BACK || wParam == 8 || wParam == 13 || wParam == 27 ||
            wParam == 1 || wParam == 3 || wParam == 22 || wParam == 24) {
            return CallWindowProcA(g_orig_edit_proc, hwnd, msg, wParam, lParam);
        }
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
            if (hwnd == g_edit_clamp_dist) {
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            if (hwnd == g_edit_preview_title) {
                char buf[256];
                GetWindowTextA(g_edit_preview_title, buf, sizeof(buf));
                sync_canvas_title_everywhere(buf, g_edit_preview_title);
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            if (hwnd == g_edit_preview_ball_speed) {
                char buf[32] = {0};
                GetWindowTextA(g_edit_preview_ball_speed, buf, sizeof(buf));
                char *endp = NULL;
                double v = strtod(buf, &endp);
                if (endp != buf && isfinite(v)) {
                    if (v < 0.0) v = 0.0;
                    if (v > 100.0) v = 100.0;
                    g_preview_ball_speed = (float)v;
                }
                sync_preview_ball_speed_edit_box();
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (hwnd == g_edit_map_skullrot || hwnd == g_edit_dev_curvecolor ||
                hwnd == g_edit_dev_bgcolor || hwnd == g_edit_dev_huerot ||
                hwnd == g_edit_dev_treasurefreq || hwnd == g_edit_dev_partime) {
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            {
                int zr_ret = get_zr_diff_edit_index(hwnd);
                if (zr_ret >= 0) {
                    char buf[32] = {0};
                    GetWindowTextA(hwnd, buf, sizeof(buf));
                    set_zr_diff_field_from_text(zr_ret, buf, true);
                    sync_zr_diff_edit_box(zr_ret);
                    g_in_zr_diff_edit_update = true;
                    SetFocus(main_wnd);
                    g_in_zr_diff_edit_update = false;
                    InvalidateRect(main_wnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }
            if (hwnd == g_edit_prio) {
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            if (hwnd == g_edit_overlay_opacity) {
                char buf[16] = {0};
                GetWindowTextA(g_edit_overlay_opacity, buf, sizeof(buf));
                if (buf[0] != '\0') {
                    int val = atoi(buf);
                    if (val < 0) val = 0;
                    if (val > 100) val = 100;
                    undo_ensure_baseline();
                    apply_selected_overlay_opacity((float)val / 100.0f, true);
                    sync_overlay_opacity_edit_box((float)val / 100.0f);
                } else {
                    int sel_sp = get_active_selected_sprite_idx();
                    float cur_op = g_placing_sprite ? g_pending_sprite_opacity : ((sel_sp >= 0) ? g_sprites[sel_sp].opacity : 1.0f);
                    sync_overlay_opacity_edit_box(cur_op);
                }
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (hwnd == g_edit_cv_w || hwnd == g_edit_cv_h) {
                SendMessage(main_wnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_APPLY, BN_CLICKED), (LPARAM)hwnd);
                SetFocus(main_wnd);
                return 0;
            }
            SendMessage(main_wnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CANVAS_APPLY, BN_CLICKED), (LPARAM)hwnd);
            SetFocus(main_wnd);
            return 0;
        } else if (wParam == VK_ESCAPE) {
            HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
            if (hwnd == g_edit_clamp_dist) {
                sync_clamp_dist_edit_box();
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            if (hwnd == g_edit_preview_title) {
                SetWindowTextA(g_edit_preview_title, g_canvas_title);
                SetFocus(main_wnd);
                return 0;
            }
            if (hwnd == g_edit_preview_ball_speed || hwnd == g_edit_map_skullrot || hwnd == g_edit_dev_curvecolor ||
                hwnd == g_edit_dev_bgcolor || hwnd == g_edit_dev_huerot ||
                hwnd == g_edit_dev_treasurefreq || hwnd == g_edit_dev_partime) {
                sync_all_map_attr_edits_from_state();
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            {
                int zr_esc = get_zr_diff_edit_index(hwnd);
                if (zr_esc >= 0) {
                    sync_zr_diff_edit_box(zr_esc);
                    g_in_zr_diff_edit_update = true;
                    SetFocus(main_wnd);
                    g_in_zr_diff_edit_update = false;
                    InvalidateRect(main_wnd, NULL, FALSE);
                    return 0;
                }
            }
            if (hwnd == g_edit_overlay_opacity) {
                int sel_sp = get_active_selected_sprite_idx();
                float cur_op = g_placing_sprite ? g_pending_sprite_opacity : ((sel_sp >= 0) ? g_sprites[sel_sp].opacity : 1.0f);
                sync_overlay_opacity_edit_box(cur_op);
                SetFocus(main_wnd);
                InvalidateRect(main_wnd, NULL, FALSE);
                return 0;
            }
            if (hwnd == g_edit_cv_w || hwnd == g_edit_cv_h) {
                char buf_w[32], buf_h[32];
                snprintf(buf_w, sizeof(buf_w), "%d", g_canvas_w);
                snprintf(buf_h, sizeof(buf_h), "%d", g_canvas_h);
                if (g_edit_cv_w) SetWindowTextA(g_edit_cv_w, buf_w);
                if (g_edit_cv_h) SetWindowTextA(g_edit_cv_h, buf_h);
            }
            SetFocus(main_wnd);
            return 0;
        } else if (wParam == VK_TAB) {
            if (hwnd == g_edit_preview_ball_speed || hwnd == g_edit_preview_title || hwnd == g_edit_map_skullrot ||
                hwnd == g_edit_dev_curvecolor || hwnd == g_edit_dev_bgcolor ||
                hwnd == g_edit_dev_huerot || hwnd == g_edit_dev_treasurefreq ||
                hwnd == g_edit_dev_partime) {
                HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
                SetFocus(main_wnd);
                return 0;
            }
            if (hwnd == g_edit_cv_w) {
                if (g_edit_cv_h) {
                    SetFocus(g_edit_cv_h);
                    SendMessage(g_edit_cv_h, EM_SETSEL, 0, -1);
                }
                return 0;
            } else if (hwnd == g_edit_cv_h) {
                HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
                SetFocus(main_wnd);
                return 0;
            }
            if (hwnd == g_edit_prio || hwnd == g_edit_overlay_opacity || hwnd == g_edit_clamp_dist ||
                get_zr_diff_edit_index(hwnd) >= 0) {
                HWND root = GetAncestor(hwnd, GA_ROOT);
                SetFocus(root);
                return 0;
            }
            if (hwnd == g_edit_w) {
                SetFocus(g_edit_h);
                SendMessage(g_edit_h, EM_SETSEL, 0, -1);
            } else if (hwnd == g_edit_h) {
                SetFocus(g_btn_apply_size);
            }
            return 0;
        }
    } else if (msg == WM_MOUSEWHEEL && get_map_attr_wheel_edit_id(hwnd) != 0) {
        int fid = get_map_attr_wheel_edit_id(hwnd);
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        int fwKeys = GET_KEYSTATE_WPARAM(wParam);
        if (step_map_attr_field_wheel(fid, zDelta > 0 ? 1 : -1, (fwKeys & MK_SHIFT) != 0, (fwKeys & MK_CONTROL) != 0)) {
            HWND root = GetAncestor(hwnd, GA_ROOT);
            InvalidateRect(root, NULL, FALSE);
            update_status_bar();
        }
        return 0;
    } else if (msg == WM_MOUSEWHEEL && (hwnd == g_edit_cv_w || hwnd == g_edit_w || hwnd == g_edit_cv_h || hwnd == g_edit_h)) {
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        int fwKeys = GET_KEYSTATE_WPARAM(wParam);
        bool is_h = (hwnd == g_edit_cv_h || hwnd == g_edit_h);
        HWND root = GetAncestor(hwnd, GA_ROOT);
        step_canvas_dim_wheel(root, is_h, zDelta > 0 ? 1 : -1, (fwKeys & MK_SHIFT) != 0, (fwKeys & MK_CONTROL) != 0);
        return 0;
    } else if (msg == WM_MOUSEWHEEL && get_zr_diff_edit_index(hwnd) >= 0) {
        int zr_idx = get_zr_diff_edit_index(hwnd);
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        int fwKeys = GET_KEYSTATE_WPARAM(wParam);
        step_zr_diff_field(zr_idx, zDelta > 0 ? 1 : -1, (fwKeys & MK_SHIFT) != 0);
        sync_zr_diff_edit_box(zr_idx);
        HWND root = GetAncestor(hwnd, GA_ROOT);
        InvalidateRect(root, NULL, FALSE);
        update_status_bar();
        return 0;
    } else if (msg == WM_MOUSEWHEEL && hwnd == g_edit_clamp_dist) {
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        float delta_c = (zDelta > 0) ? 0.05f : -0.05f;
        float nv = fmaxf(-1.0f, fminf(1.0f, g_var_clamp_val + delta_c));
        if (fabsf(nv) < 0.02f) nv = 0.0f;
        sync_active_clamp_span_value(nv);
        HWND root = GetAncestor(hwnd, GA_ROOT);
        InvalidateRect(root, NULL, FALSE);
        update_status_bar();
        return 0;
    } else if (msg == WM_MOUSEWHEEL && hwnd == g_edit_prio) {
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        if (g_mode_overlay) {
            if (zDelta > 0) {
                if (g_overlay_current_prio < 20) g_overlay_current_prio++;
            } else if (g_overlay_current_prio > 0) {
                g_overlay_current_prio--;
            }
            g_pending_cutout_pri = g_overlay_current_prio;
            g_pending_sprite_pri = g_overlay_current_prio;
            int sel_co = get_active_selected_cutout_idx();
            int sel_sp = get_active_selected_sprite_idx();
            if (sel_co >= 0 && sel_co < g_cutout_count) {
                g_cutouts[sel_co].pri = g_overlay_current_prio;
            } else if (sel_sp >= 0 && sel_sp < g_sprite_count) {
                g_sprites[sel_sp].pri = g_overlay_current_prio;
                sync_sprite_image_names();
            }
            char buf[16];
            snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
            g_in_prio_update = true;
            SetWindowTextA(g_edit_prio, buf);
            g_in_prio_update = false;
        } else {
            uint8_t nv = g_var_prio_val;
            if (zDelta > 0) {
                if (nv < 20) nv++;
            } else if (nv > 0) {
                nv--;
            }
            sync_active_prio_span_value(nv);
        }
        HWND root = GetAncestor(hwnd, GA_ROOT);
        InvalidateRect(root, NULL, FALSE);
        return 0;
    } else if (msg == WM_MOUSEWHEEL && hwnd == g_edit_overlay_opacity) {
        int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
        int fwKeys = GET_KEYSTATE_WPARAM(wParam);
        int step = (fwKeys & MK_SHIFT) ? 1 : 5;
        char buf[16] = {0};
        GetWindowTextA(g_edit_overlay_opacity, buf, sizeof(buf));
        int sel_sp = get_active_selected_sprite_idx();
        int cur_pct = (buf[0] != '\0') ? atoi(buf) : (int)roundf((g_placing_sprite ? g_pending_sprite_opacity : ((sel_sp >= 0) ? g_sprites[sel_sp].opacity : 1.0f)) * 100.0f);
        cur_pct += (zDelta > 0) ? step : -step;
        if (cur_pct < 0) cur_pct = 0;
        if (cur_pct > 100) cur_pct = 100;
        undo_ensure_baseline();
        apply_selected_overlay_opacity((float)cur_pct / 100.0f, true);
        sync_overlay_opacity_edit_box((float)cur_pct / 100.0f);
        HWND root = GetAncestor(hwnd, GA_ROOT);
        InvalidateRect(root, NULL, FALSE);
        update_status_bar();
        return 0;
    } else if (msg == WM_MOUSEMOVE) {
        HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
        MapAttrHoverItem h_item = MAP_ATTR_HOVER_NONE;
        int box_y, skull_y, space_y, sep3_y, sum_y, sep4_y, dev_y, dev_items[8];
        get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);
        int sy = -g_hud_preview_info_scroll_y;
        int anchor_y = 0;

        if (hwnd == g_edit_preview_ball_speed) {
            h_item = MAP_ATTR_HOVER_BALL_SPEED;
            anchor_y = MAP_ATTR_BALLSPEED_Y + 11 + sy;
        } else if (hwnd == g_edit_preview_title) {
            h_item = MAP_ATTR_HOVER_TITLE;
            anchor_y = box_y + 12 + sy;
        } else if (hwnd == g_edit_map_skullrot) {
            h_item = MAP_ATTR_HOVER_SKULLROT;
            anchor_y = skull_y + 11 + sy;
        } else if (hwnd == g_edit_dev_curvecolor) {
            h_item = MAP_ATTR_HOVER_CURVECOLOR;
            anchor_y = dev_items[2] + 11 + sy;
        } else if (hwnd == g_edit_dev_bgcolor) {
            h_item = MAP_ATTR_HOVER_BGCOLOR;
            anchor_y = dev_items[3] + 11 + sy;
        } else if (hwnd == g_edit_dev_huerot) {
            h_item = MAP_ATTR_HOVER_HUEROT;
            anchor_y = dev_items[5] + 11 + sy;
        } else if (hwnd == g_edit_dev_treasurefreq) {
            h_item = MAP_ATTR_HOVER_TREASUREFREQ;
            anchor_y = dev_items[6] + 11 + sy;
        } else if (hwnd == g_edit_dev_partime) {
            h_item = MAP_ATTR_HOVER_PARTIME;
            anchor_y = dev_items[7] + 11 + sy;
        }

        if (h_item != MAP_ATTR_HOVER_NONE) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);

            if (g_hud_map_attr_hover != h_item || g_hud_map_attr_hover_y != anchor_y) {
                g_hud_map_attr_hover = h_item;
                g_hud_map_attr_hover_y = anchor_y;
                InvalidateRect(main_wnd, NULL, FALSE);
                update_status_bar();
            }
        } else if (hwnd == g_edit_cv_w || hwnd == g_edit_cv_h || hwnd == g_edit_prio ||
                   hwnd == g_edit_clamp_dist || hwnd == g_edit_overlay_opacity ||
                   get_zr_diff_edit_index(hwnd) >= 0) {
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);

            POINT pt_m = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
            ClientToScreen(hwnd, &pt_m);
            ScreenToClient(main_wnd, &pt_m);
            update_hud_tool_hover_at_client_pos(main_wnd, pt_m.x, pt_m.y);
        }
    } else if (msg == WM_MOUSELEAVE) {
        HWND main_wnd = GetAncestor(hwnd, GA_ROOT);
        if (g_hud_map_attr_hover != MAP_ATTR_HOVER_NONE) {
            g_hud_map_attr_hover = MAP_ATTR_HOVER_NONE;
            InvalidateRect(main_wnd, NULL, FALSE);
            update_status_bar();
        }
        if (g_hud_tool_tooltip.active) {
            g_hud_tool_tooltip.active = false;
            InvalidateRect(main_wnd, NULL, FALSE);
        }
    }
    return CallWindowProcA(g_orig_edit_proc, hwnd, msg, wParam, lParam);
}

/* Custom dark-mode-aware subclass for status bar (eliminates Win32 white borders, gaps, and size grip) */
static LRESULT CALLBACK StatusBarSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_NCPAINT:
            return 0;

        case WM_SETCURSOR: {
            HWND root_wnd = GetAncestor(hwnd, GA_ROOT);
            if (root_wnd && !IsZoomed(root_wnd)) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                RECT rc;
                GetClientRect(hwnd, &rc);
                if (pt.x >= rc.right - 18 && pt.y >= rc.bottom - 18) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENWSE));
                    return TRUE;
                }
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            HWND root_wnd = GetAncestor(hwnd, GA_ROOT);
            if (root_wnd && !IsZoomed(root_wnd)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                RECT rc;
                GetClientRect(hwnd, &rc);
                if (pt.x >= rc.right - 18 && pt.y >= rc.bottom - 18) {
                    ReleaseCapture();
                    SendMessage(root_wnd, WM_SYSCOMMAND, (WPARAM)(SC_SIZE + 8), 0);
                    return 0;
                }
            }
            break;
        }

        case SB_SETTEXTA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 4 && lParam) {
                strncpy(s_status_part_text[part], (const char*)lParam, sizeof(s_status_part_text[part]) - 1);
                s_status_part_text[part][sizeof(s_status_part_text[part]) - 1] = '\0';
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return CallWindowProcA(g_orig_status_proc, hwnd, msg, wParam, lParam);
        }

        case SB_SETTEXTW: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 4 && lParam) {
                WideCharToMultiByte(CP_ACP, 0, (LPCWSTR)lParam, -1, s_status_part_text[part], sizeof(s_status_part_text[part]), NULL, NULL);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return CallWindowProcA(g_orig_status_proc, hwnd, msg, wParam, lParam);
        }

        case SB_GETTEXTA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 4 && lParam) {
                strcpy((char*)lParam, s_status_part_text[part]);
                return (LRESULT)strlen(s_status_part_text[part]);
            }
            return 0;
        }

        case SB_GETTEXTLENGTHA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 4) {
                return (LRESULT)strlen(s_status_part_text[part]);
            }
            return 0;
        }

        case WM_SIZE: {
            LRESULT res = CallWindowProcA(g_orig_status_proc, hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, NULL, FALSE);
            return res;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;

            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w <= 0 || h <= 0) {
                EndPaint(hwnd, &ps);
                return 0;
            }

            /* Off-screen buffer to eliminate all flicker and eliminate native white borders */
            HDC mem_dc = CreateCompatibleDC(hdc);
            HBITMAP mem_bm = CreateCompatibleBitmap(hdc, w, h);
            HBITMAP old_bm = (HBITMAP)SelectObject(mem_dc, mem_bm);

            const ThemeColors *th = get_theme();

            /* 1. Fill entire bar background with theme bar_bg (ZERO white pixels!) */
            HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
            FillRect(mem_dc, &rc, bg_br);
            DeleteObject(bg_br);

            /* 2. Crisp 1px top border with theme bar_border */
            HPEN border_pen = CreatePen(PS_SOLID, 1, th->bar_border);
            HPEN old_pen = (HPEN)SelectObject(mem_dc, border_pen);
            MoveToEx(mem_dc, 0, 0, NULL);
            LineTo(mem_dc, w, 0);

            /* 3. Compute part rectangles */
            HWND root_wnd = GetAncestor(hwnd, GA_ROOT);
            bool show_grip = (root_wnd && !IsZoomed(root_wnd));
            int grip_w = show_grip ? 18 : 0;

            int p0_right = (w - 285 > 100) ? (w - 285) : (w / 2);
            int p1_right = p0_right + 95;
            int p2_right = p1_right + 95;
            int p3_right = w - grip_w;
            if (p3_right < p2_right) p3_right = w;

            RECT part_rc[4];
            part_rc[0].left = 0;        part_rc[0].right = p0_right;
            part_rc[1].left = p0_right;  part_rc[1].right = p1_right;
            part_rc[2].left = p1_right;  part_rc[2].right = p2_right;
            part_rc[3].left = p2_right;  part_rc[3].right = p3_right;

            for (int i = 0; i < 4; ++i) {
                part_rc[i].top = 1;
                part_rc[i].bottom = h;
            }

            /* 4. Draw vertical divider lines between panels */
            for (int i = 1; i < 4; ++i) {
                int div_x = part_rc[i].left;
                if (div_x > 0 && div_x < w) {
                    MoveToEx(mem_dc, div_x, 3, NULL);
                    LineTo(mem_dc, div_x, h - 3);
                }
            }

            /* 5. Draw text for each panel */
            SetBkMode(mem_dc, TRANSPARENT);
            for (int i = 0; i < 4; ++i) {
                HFONT font = (i == 0) ? g_font_primary_regular : g_font_mono_bold;
                bool x_out = g_has_canvas ? (g_canvas_mouse_x < 0.0f || g_canvas_mouse_x > (float)g_canvas_w) : false;
                bool y_out = g_has_canvas ? (g_canvas_mouse_y < 0.0f || g_canvas_mouse_y > (float)g_canvas_h) : false;

                COLORREF color = (i == 0) ? th->text_primary :
                                 (i == 1) ? (g_has_canvas ? th->text_accent_green : th->text_dim) :
                                 (i == 2) ? (!g_has_canvas ? th->text_dim : (x_out ? th->text_accent_red : th->text_primary)) :
                                            (!g_has_canvas ? th->text_dim : (y_out ? th->text_accent_red : th->text_primary));

                SelectObject(mem_dc, font);
                SetTextColor(mem_dc, color);

                RECT text_rc = part_rc[i];
                if (i == 0) {
                    text_rc.left += 8;
                    text_rc.right -= 6;
                    DrawTextA(mem_dc, s_status_part_text[0], -1, &text_rc, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                } else {
                    DrawTextA(mem_dc, s_status_part_text[i], -1, &text_rc, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
                }
            }

            /* 6. Draw clean themed size grip dots (NO white background box!) */
            if (show_grip) {
                COLORREF grip_dot = (g_current_theme == THEME_DARK) ? RGB(90, 96, 110) : RGB(140, 145, 155);
                COLORREF grip_shadow = (g_current_theme == THEME_DARK) ? RGB(16, 18, 22) : RGB(255, 255, 255);
                for (int row = 0; row < 3; ++row) {
                    for (int col = 0; col <= row; ++col) {
                        int gx = w - 6 - (row * 4) + (col * 4);
                        int gy = h - 6 - (col * 4);
                        if (gx >= 0 && gy >= 0 && gx < w && gy < h) {
                            SetPixel(mem_dc, gx, gy, grip_dot);
                            if (gx + 1 < w && gy + 1 < h) {
                                SetPixel(mem_dc, gx + 1, gy + 1, grip_shadow);
                            }
                        }
                    }
                }
            }

            SelectObject(mem_dc, old_pen);
            DeleteObject(border_pen);

            /* Blit to screen atomically */
            BitBlt(hdc, 0, 0, w, h, mem_dc, 0, 0, SRCCOPY);

            SelectObject(mem_dc, old_bm);
            DeleteObject(mem_bm);
            DeleteDC(mem_dc);

            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return CallWindowProcA(g_orig_status_proc, hwnd, msg, wParam, lParam);
}


/* Keyboard Accelerator Table (Consistent Ctrl+ Required) */
static HACCEL create_app_accelerators(void) {
    ACCEL accels[] = {
        { FCONTROL | FVIRTKEY, 'Z', ID_MENU_EDIT_UNDO },
        { FCONTROL | FVIRTKEY, 'Y', ID_MENU_EDIT_REDO },
        { FCONTROL | FVIRTKEY, 'N', ID_MENU_FILE_NEW },
        { FCONTROL | FVIRTKEY, 'O', ID_MENU_FILE_OPEN },
        { FCONTROL | FVIRTKEY, 'S', ID_MENU_FILE_SAVE },
        { FCONTROL | FVIRTKEY, 'Q', ID_MENU_FILE_CLOSE },
        { FCONTROL | FVIRTKEY, 'H', ID_MENU_HELP_SHORTCUTS },
        { FCONTROL | FVIRTKEY, 'B', ID_MENU_CANVAS_CHANGE_IMG },
        { FCONTROL | FSHIFT | FVIRTKEY, 'R', ID_MENU_CANVAS_REMOVE_IMG },
        { FCONTROL | FVIRTKEY, 'M', ID_BTN_CANVAS },
        { FCONTROL | FSHIFT | FVIRTKEY, 'L', ID_MENU_FILE_MANAGE_LAYOUT },
        { FCONTROL | FSHIFT | FVIRTKEY, 'M', ID_MENU_FILE_MANAGE_LEVELS },
        { FCONTROL | FSHIFT | FVIRTKEY, 'C', ID_MENU_CANVAS_ADD_CUTOUT },
        { FCONTROL | FVIRTKEY, 'E', ID_BTN_ELEMENT },
        { FCONTROL | FVIRTKEY, 'P', ID_BTN_FROG },
        { FCONTROL | FVIRTKEY, 'K', ID_BTN_COIN },
        { FCONTROL | FVIRTKEY, 'U', ID_BTN_CURVE },
        { FCONTROL | FSHIFT | FVIRTKEY, 'O', ID_BTN_OVERLAY },
        { FCONTROL | FSHIFT | FVIRTKEY, 'B', ID_OVERLAY_ADD_BGALPHA },
        { FCONTROL | FSHIFT | FVIRTKEY, 'S', ID_MENU_CANVAS_ADD_SPRITE },
        { FCONTROL | FVIRTKEY, 'J', ID_OVERLAY_SET_VARIABLE },
        { FCONTROL | FVIRTKEY, 'A', ID_MENU_SELECT_ALL },
        { FCONTROL | FVIRTKEY, 'I', ID_MENU_INVERT_SEL },
        { FCONTROL | FVIRTKEY, 'D', ID_MENU_DESELECT_ALL },
        { FCONTROL | FSHIFT | FVIRTKEY, 'I', ID_MENU_CURVE_IMPORT_SVG },
        { FCONTROL | FSHIFT | FVIRTKEY, 'E', ID_MENU_CURVE_EXPORT_SVG },
        { FCONTROL | FVIRTKEY, '0', ID_MENU_VIEW_FIT },
        { FCONTROL | FVIRTKEY, '1', ID_MENU_VIEW_100 },
        { FCONTROL | FVIRTKEY, 'R', ID_MENU_VIEW_RESET },
        { FCONTROL | FVIRTKEY, 'T', ID_MENU_THEME_TOGGLE },
        { FCONTROL | FVIRTKEY, 'G', ID_MENU_VIEW_GRID },
        { FCONTROL | FVIRTKEY, VK_OEM_COMMA, ID_MENU_SETTINGS_PREFERENCES },
        { FCONTROL | FVIRTKEY, 'L', ID_MENU_VIEW_ROLLING_BALLS },
        { FCONTROL | FSHIFT | FVIRTKEY, 'D', ID_MENU_VIEW_3D_BALLS },
        { FCONTROL | FSHIFT | FVIRTKEY, 'N', ID_MENU_VIEW_COLORBLIND },
        { FCONTROL | FSHIFT | FVIRTKEY, 'A', ID_MENU_VIEW_ANIMATE_MEDIA },
        { FCONTROL | FSHIFT | FVIRTKEY, 'V', ID_MENU_VIEW_CURVE },
        { FCONTROL | FSHIFT | FVIRTKEY, 'K', ID_MENU_VIEW_SKULL },
        { FCONTROL | FSHIFT | FVIRTKEY, 'F', ID_MENU_VIEW_FROG },
        { FCONTROL | FSHIFT | FVIRTKEY, 'T', ID_MENU_VIEW_COIN },
        { FCONTROL | FSHIFT | FVIRTKEY, 'X', ID_MENU_VIEW_CUTOUT },
        { FCONTROL | FSHIFT | FVIRTKEY, 'P', ID_MENU_VIEW_SPRITE },
        { FCONTROL | FSHIFT | FVIRTKEY, 'G', ID_MENU_VIEW_BGALPHA },
        { FALT | FVIRTKEY, '0', ID_MENU_VIEW_VAR_TOGGLE },
        { FALT | FVIRTKEY, '1', ID_MENU_VIEW_VAR_BASE + 0 },
        { FALT | FVIRTKEY, '2', ID_MENU_VIEW_VAR_BASE + 1 },
        { FALT | FVIRTKEY, '3', ID_MENU_VIEW_VAR_BASE + 2 },
        { FALT | FVIRTKEY, '4', ID_MENU_VIEW_VAR_BASE + 3 },
        { FALT | FVIRTKEY, '5', ID_MENU_VIEW_VAR_BASE + 4 },
        { FALT | FVIRTKEY, '6', ID_MENU_VIEW_VAR_BASE + 5 },
        { FALT | FVIRTKEY, '7', ID_MENU_VIEW_VAR_BASE + 6 },
        { FALT | FVIRTKEY, '8', ID_MENU_VIEW_VAR_BASE + 7 },
        { FALT | FVIRTKEY, '9', ID_MENU_VIEW_VAR_BASE + 8 },
        { FCONTROL | FVIRTKEY, VK_OEM_PLUS, ID_MENU_VIEW_ZOOMIN },
        { FCONTROL | FVIRTKEY, VK_OEM_MINUS, ID_MENU_VIEW_ZOOMOUT }
    };
    return CreateAcceleratorTableA(accels, (int)(sizeof(accels) / sizeof(accels[0])));
}

/* Create Themed Toolbar Viewports and Controls */
static void create_toolbar_buttons(HWND hwnd) {
    HINSTANCE hinst = GetModuleHandle(NULL);

    WNDCLASSA wc_left;
    memset(&wc_left, 0, sizeof(wc_left));
    wc_left.lpfnWndProc = ToolbarLeftProc;
    wc_left.hInstance = hinst;
    wc_left.lpszClassName = "ZuPatherToolbarLeft";
    wc_left.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc_left);

    RECT rc_client;
    GetClientRect(hwnd, &rc_client);
    int client_w = rc_client.right - rc_client.left;

    WNDCLASSA wc_scroll;
    memset(&wc_scroll, 0, sizeof(wc_scroll));
    wc_scroll.lpfnWndProc = ToolbarScrollProc;
    wc_scroll.hInstance = hinst;
    wc_scroll.lpszClassName = "ZuPatherToolbarScroll";
    wc_scroll.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc_scroll);

    g_hwnd_toolbar_left = CreateWindowExA(
        0, "ZuPatherToolbarLeft", NULL,
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, client_w, TOOLBAR_HEIGHT,
        hwnd, (HMENU)991, hinst, NULL
    );

    int mm_x, mm_w, lb_x, lb_w;
    get_toolbar_action_buttons_geometry(client_w, &lb_x, &lb_w, &mm_x, &mm_w);
    int avail_w = lb_x - 4; /* Tepat di sebelah kiri tombol Layout */
    if (avail_w < 0) avail_w = 0;

    /* Scrollable viewport container strictly masked right before the Layout button */
    g_hwnd_toolbar_scroll = CreateWindowExA(
        0, "ZuPatherToolbarScroll", NULL,
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, avail_w, TOOLBAR_HEIGHT,
        g_hwnd_toolbar_left, (HMENU)992, hinst, NULL
    );

    g_hwnd_toolbar_right = NULL;
    g_edit_w = NULL;
    g_edit_h = NULL;
    g_btn_apply_size = NULL;

    /* In-Level Attribute Authoring Buttons: Canvas, Element, Curve, and Overlay */
    /* Created inside g_hwnd_toolbar_scroll so they are hardware-masked from the Layout & Map button area */
    g_btn_canvas  = CreateWindowA("BUTTON", "Canvas", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                  8, 5, 80, 26, g_hwnd_toolbar_scroll, (HMENU)ID_BTN_CANVAS, hinst, NULL);
    g_btn_element = CreateWindowA("BUTTON", "Element", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                  94, 5, 85, 26, g_hwnd_toolbar_scroll, (HMENU)ID_BTN_ELEMENT, hinst, NULL);
    g_btn_curve   = CreateWindowA("BUTTON", "Curve",   WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                  185, 5, 75, 26, g_hwnd_toolbar_scroll, (HMENU)ID_BTN_CURVE, hinst, NULL);
    g_btn_overlay = CreateWindowA("BUTTON", "Overlay", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                  266, 5, 85, 26, g_hwnd_toolbar_scroll, (HMENU)ID_BTN_OVERLAY, hinst, NULL);

    /* Action Buttons (Layout & Map) - positioned on right side of g_hwnd_toolbar_left with distinct blue style */
    g_btn_manage_layout = CreateWindowA("BUTTON", "Layout", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                        lb_x, 5, lb_w, 26, g_hwnd_toolbar_left, (HMENU)ID_BTN_MANAGE_LAYOUT, hinst, NULL);
    g_btn_manage_maps   = CreateWindowA("BUTTON", "Map", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                                        mm_x, 5, mm_w, 26, g_hwnd_toolbar_left, (HMENU)ID_BTN_MANAGE_MAPS, hinst, NULL);

    g_orig_tb_btn_proc = (WNDPROC)SetWindowLongPtrA(g_btn_canvas, GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);
    SetWindowLongPtrA(g_btn_element,       GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);
    SetWindowLongPtrA(g_btn_curve,         GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);
    SetWindowLongPtrA(g_btn_overlay,       GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);
    SetWindowLongPtrA(g_btn_manage_layout, GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);
    SetWindowLongPtrA(g_btn_manage_maps,   GWLP_WNDPROC, (LONG_PTR)ToolbarBtnTooltipSubclassProc);

    update_toolbar_buttons_layout();

    g_edit_cv_w = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "---",
                                  WS_CHILD | WS_CLIPSIBLINGS | ES_NUMBER | ES_CENTER | WS_TABSTOP,
                                  0, 0, 62, 24, hwnd, (HMENU)ID_EDIT_CV_W, hinst, NULL);
    g_edit_cv_h = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "---",
                                  WS_CHILD | WS_CLIPSIBLINGS | ES_NUMBER | ES_CENTER | WS_TABSTOP,
                                  0, 0, 62, 24, hwnd, (HMENU)ID_EDIT_CV_H, hinst, NULL);

    SendMessage(g_edit_cv_w, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
    SendMessage(g_edit_cv_h, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);

    g_orig_edit_proc = (WNDPROC)SetWindowLongPtrA(g_edit_cv_w, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    SetWindowLongPtrA(g_edit_cv_h, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);

    g_edit_prio = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0",
                                  WS_CHILD | ES_NUMBER | ES_CENTER | WS_TABSTOP,
                                  0, 0, 52, 22, hwnd, (HMENU)ID_EDIT_PRIO, hinst, NULL);
    SendMessage(g_edit_prio, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
    SetWindowLongPtrA(g_edit_prio, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);

    g_edit_overlay_opacity = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "100",
                                             WS_CHILD | ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 40, 20, hwnd, (HMENU)ID_EDIT_OVERLAY_OPACITY, hinst, NULL);
    if (g_edit_overlay_opacity) {
        SendMessage(g_edit_overlay_opacity, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_overlay_opacity, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_clamp_dist = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "32.0",
                                        WS_CHILD | ES_CENTER | ES_AUTOHSCROLL | WS_TABSTOP,
                                        0, 0, 64, 20, hwnd, (HMENU)ID_EDIT_CLAMP_DIST, hinst, NULL);
    if (g_edit_clamp_dist) {
        SendMessage(g_edit_clamp_dist, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_clamp_dist, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_preview_ball_speed = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "1.00",
                                                WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                                0, 0, 60, 20, hwnd, (HMENU)ID_EDIT_PREVIEW_BALL_SPEED, hinst, NULL);
    if (g_edit_preview_ball_speed) {
        SendMessage(g_edit_preview_ball_speed, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_preview_ball_speed, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_preview_title = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                           WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | WS_TABSTOP,
                                           0, 0, 100, 24, hwnd, (HMENU)ID_EDIT_PREVIEW_TITLE, hinst, NULL);
    if (g_edit_preview_title) {
        SendMessage(g_edit_preview_title, WM_SETFONT, (WPARAM)g_font_primary_regular, TRUE);
        SetWindowLongPtrA(g_edit_preview_title, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_map_skullrot = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0.0",
                                          WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                          0, 0, 60, 20, hwnd, (HMENU)ID_EDIT_MAP_SKULLROT, hinst, NULL);
    if (g_edit_map_skullrot) {
        SendMessage(g_edit_map_skullrot, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_map_skullrot, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_dev_curvecolor = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0x000000",
                                            WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                            0, 0, 72, 20, hwnd, (HMENU)ID_EDIT_DEV_CURVECOLOR, hinst, NULL);
    if (g_edit_dev_curvecolor) {
        SendMessage(g_edit_dev_curvecolor, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_dev_curvecolor, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_dev_bgcolor = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0x000000",
                                         WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                         0, 0, 72, 20, hwnd, (HMENU)ID_EDIT_DEV_BGCOLOR, hinst, NULL);
    if (g_edit_dev_bgcolor) {
        SendMessage(g_edit_dev_bgcolor, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_dev_bgcolor, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_dev_huerot = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0.0",
                                        WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                        0, 0, 60, 20, hwnd, (HMENU)ID_EDIT_DEV_HUEROT, hinst, NULL);
    if (g_edit_dev_huerot) {
        SendMessage(g_edit_dev_huerot, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_dev_huerot, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_dev_treasurefreq = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0",
                                              WS_CHILD | WS_CLIPSIBLINGS | ES_NUMBER | ES_CENTER | WS_TABSTOP,
                                              0, 0, 60, 20, hwnd, (HMENU)ID_EDIT_DEV_TREASUREFREQ, hinst, NULL);
    if (g_edit_dev_treasurefreq) {
        SendMessage(g_edit_dev_treasurefreq, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_dev_treasurefreq, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    g_edit_dev_partime = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "0",
                                         WS_CHILD | WS_CLIPSIBLINGS | ES_NUMBER | ES_CENTER | WS_TABSTOP,
                                         0, 0, 60, 20, hwnd, (HMENU)ID_EDIT_DEV_PARTIME, hinst, NULL);
    if (g_edit_dev_partime) {
        SendMessage(g_edit_dev_partime, WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
        SetWindowLongPtrA(g_edit_dev_partime, GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
    }

    for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
        if (i == 12) continue; /* Powerup Set uses profile selector box */
        g_edit_zr_diff[i] = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                            WS_CHILD | WS_CLIPSIBLINGS | ES_AUTOHSCROLL | ES_CENTER | WS_TABSTOP,
                                            0, 0, 72, 20, hwnd, (HMENU)(intptr_t)(ID_EDIT_ZR_DIFF_BASE + i), hinst, NULL);
        if (g_edit_zr_diff[i]) {
            SendMessage(g_edit_zr_diff[i], WM_SETFONT, (WPARAM)g_font_mono_bold, TRUE);
            SetWindowLongPtrA(g_edit_zr_diff[i], GWLP_WNDPROC, (LONG_PTR)EditSubclassProc);
        }
    }
}

static void apply_menu_bar_theme(HWND hwnd);

static void apply_theme_internal(HWND hwnd, AppTheme new_theme) {
    g_current_theme = new_theme;
    save_zuma_config();

    HMENU hmenu = GetMenu(hwnd);
    if (hmenu) {
        CheckMenuItem(hmenu, ID_MENU_THEME_LIGHT,  (g_theme_preference == THEME_PREF_LIGHT)  ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_THEME_DARK,   (g_theme_preference == THEME_PREF_DARK)   ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_THEME_SYSTEM, (g_theme_preference == THEME_PREF_SYSTEM) ? MF_CHECKED : MF_UNCHECKED);
    }

    update_status_bar();
    if (g_hwnd_status) {
        apply_control_dark_mode(g_hwnd_status, g_current_theme == THEME_DARK);
        InvalidateRect(g_hwnd_status, NULL, TRUE);
    }

    refresh_toolbar_buttons();
    if (g_hwnd_toolbar_right) { InvalidateRect(g_hwnd_toolbar_right, NULL, TRUE); UpdateWindow(g_hwnd_toolbar_right); }
    if (g_btn_frog)        { InvalidateRect(g_btn_frog, NULL, TRUE);        UpdateWindow(g_btn_frog); }
    if (g_btn_coin)        { InvalidateRect(g_btn_coin, NULL, TRUE);        UpdateWindow(g_btn_coin); }
    if (g_edit_cv_w)       { RedrawWindow(g_edit_cv_w, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_cv_h)       { RedrawWindow(g_edit_cv_h, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_prio)       { RedrawWindow(g_edit_prio, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_overlay_opacity) { RedrawWindow(g_edit_overlay_opacity, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_clamp_dist) { RedrawWindow(g_edit_clamp_dist, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_preview_ball_speed) { RedrawWindow(g_edit_preview_ball_speed, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_preview_title) { RedrawWindow(g_edit_preview_title, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_map_skullrot)  { RedrawWindow(g_edit_map_skullrot, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_dev_curvecolor){ RedrawWindow(g_edit_dev_curvecolor, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_dev_bgcolor)   { RedrawWindow(g_edit_dev_bgcolor, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_dev_huerot)    { RedrawWindow(g_edit_dev_huerot, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_dev_treasurefreq) { RedrawWindow(g_edit_dev_treasurefreq, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    if (g_edit_dev_partime)   { RedrawWindow(g_edit_dev_partime, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
        if (g_edit_zr_diff[i]) { RedrawWindow(g_edit_zr_diff[i], NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); }
    }

    update_window_theme_attributes(hwnd, g_current_theme == THEME_DARK);
    apply_menu_bar_theme(hwnd);

    HWND hMenuWnd = NULL;
    while ((hMenuWnd = FindWindowExA(NULL, hMenuWnd, "#32768", NULL)) != NULL) {
        apply_menu_dark_mode_to_hwnd(hMenuWnd);
        InvalidateRect(hMenuWnd, NULL, TRUE);
    }

    if (g_active_modal_dlg && IsWindow(g_active_modal_dlg)) {
        update_window_theme_attributes(g_active_modal_dlg, g_current_theme == THEME_DARK);
        InvalidateRect(g_active_modal_dlg, NULL, TRUE);
    }

    InvalidateRect(hwnd, NULL, FALSE);
    UpdateWindow(hwnd);
}

void apply_theme_preference(HWND hwnd, AppThemePreference pref) {
    g_theme_preference = pref;
    AppTheme resolved = (pref == THEME_PREF_SYSTEM)
        ? (is_system_dark_mode() ? THEME_DARK : THEME_LIGHT)
        : (pref == THEME_PREF_DARK ? THEME_DARK : THEME_LIGHT);
    apply_theme_internal(hwnd, resolved);
}

void apply_theme(HWND hwnd, AppTheme new_theme) {
    g_theme_preference = (new_theme == THEME_DARK) ? THEME_PREF_DARK : THEME_PREF_LIGHT;
    apply_theme_internal(hwnd, new_theme);
}

/* ========================================================================= */
/* Custom Owner-Drawn Menu Typography & Styling System                       */
/* - Left: Atkinson Hyperlegible (g_font_primary_regular / bold)             */
/* - Right: JetBrains Mono (g_font_mono_regular)                             */
/* - Full support for Dark & Light Themes with zero white flashes             */
/* ========================================================================= */

#define MAX_STATIC_MENU_ITEMS 256
static MenuItemVisual s_static_menu_items[MAX_STATIC_MENU_ITEMS];
static int s_static_menu_item_count = 0;
static HBRUSH s_menu_bar_brush = NULL;

static void apply_menu_bar_theme(HWND hwnd) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (!hwnd || !IsWindow(hwnd)) return;
    HMENU hmenu = GetMenu(hwnd);
    if (!hmenu) return;

    const ThemeColors *th = get_theme();
    HBRUSH new_br = CreateSolidBrush(th->bar_bg);
    if (new_br) {
        MENUINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        mi.fMask = MIM_BACKGROUND;
        mi.hbrBack = new_br;
        SetMenuInfo(hmenu, &mi);
        if (s_menu_bar_brush) {
            DeleteObject(s_menu_bar_brush);
        }
        s_menu_bar_brush = new_br;
    }

    DrawMenuBar(hwnd);
    RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE);
#else
    (void)hwnd;
#endif
}

static MenuItemVisual* alloc_static_menu_visual(const char *raw_text, UINT id, HMENU hsub, bool is_sep) {
    if (s_static_menu_item_count >= MAX_STATIC_MENU_ITEMS) return NULL;
    MenuItemVisual *v = &s_static_menu_items[s_static_menu_item_count++];
    memset(v, 0, sizeof(*v));
    v->id = id;
    v->hsubmenu = hsub;
    v->is_separator = is_sep;
    v->is_bold = false;
    v->is_top_bar = false;
    if (raw_text) {
        const char *tab = strchr(raw_text, '\t');
        if (tab) {
            size_t nlen = (size_t)(tab - raw_text);
            if (nlen >= sizeof(v->name)) nlen = sizeof(v->name) - 1;
            strncpy(v->name, raw_text, nlen);
            v->name[nlen] = '\0';
            strncpy(v->shortcut, tab + 1, sizeof(v->shortcut) - 1);
        } else {
            strncpy(v->name, raw_text, sizeof(v->name) - 1);
            v->shortcut[0] = '\0';
        }
    }
    return v;
}

static void add_custom_menu_item(HMENU hmenu, UINT flags, UINT_PTR id_or_sub, const char *raw_text) {
    bool is_sep = (flags & MF_SEPARATOR) != 0;
    bool is_sub = (flags & MF_POPUP) != 0;
    MenuItemVisual *v = alloc_static_menu_visual(raw_text, is_sub ? 0 : (UINT)id_or_sub, is_sub ? (HMENU)id_or_sub : NULL, is_sep);
    UINT final_flags = (flags & ~(MF_STRING)) | MF_OWNERDRAW;
    AppendMenuA(hmenu, final_flags, id_or_sub, (LPCSTR)v);
}

static void add_top_bar_menu_item(HMENU hmenu, HMENU hsub, const char *raw_text) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (zp_is_win10_dark_mode_supported()) {
        AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hsub, raw_text);
        return;
    }
    MenuItemVisual *v = alloc_static_menu_visual(raw_text, 0, hsub, false);
    if (v) v->is_top_bar = true;
    AppendMenuA(hmenu, MF_POPUP | MF_OWNERDRAW, (UINT_PTR)hsub, (LPCSTR)v);
#else
    AppendMenuA(hmenu, MF_POPUP, (UINT_PTR)hsub, raw_text);
#endif
}

static void strip_menu_mnemonics(const char *src, char *dst, size_t dst_sz) {
    if (!src || !dst || dst_sz == 0) return;
    size_t di = 0;
    for (size_t si = 0; src[si] && di + 1 < dst_sz; ++si) {
        if (src[si] == '&') {
            if (src[si + 1] == '&') {
                dst[di++] = '&';
                si++;
            }
            /* Skip single '&' mnemonic */
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

/* Forward declarations for popup menu theming */
static LRESULT CALLBACK MenuSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

static void apply_menu_dark_mode_to_hwnd(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;

    bool is_dark = (g_current_theme == THEME_DARK);
    BOOL dwm_dark = is_dark ? TRUE : FALSE;

    /* 1. DWM Immersive Dark Mode (dynamically resolved for Windows XP SP3 compatibility) */
    zp_dwm_set_window_attribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dwm_dark, sizeof(dwm_dark));
    zp_dwm_set_window_attribute(hwnd, 19 /* DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 */, &dwm_dark, sizeof(dwm_dark));

    /* 2. DWM Border Color (Windows 11): RGB(55, 65, 82) in dark mode, RGB(180, 190, 205) in light mode */
    COLORREF border_col = is_dark ? RGB(55, 65, 82) : RGB(180, 190, 205);
    zp_dwm_set_window_attribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border_col, sizeof(border_col));

    /* 3. Small clean rounded corners */
    DWORD corner_pref = 3; /* DWMWCP_ROUNDSMALL */
    zp_dwm_set_window_attribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner_pref, sizeof(corner_pref));

    /* 4. UxTheme: Allow dark mode for the popup menu window */
    HMODULE hUxTheme = GetModuleHandleA("uxtheme.dll");
    if (!hUxTheme) hUxTheme = LoadLibraryA("uxtheme.dll");
    if (hUxTheme) {
        typedef BOOL (WINAPI *pfnAllowDarkModeForWindow)(HWND, BOOL);
        pfnAllowDarkModeForWindow pAllowDarkModeForWindow = (pfnAllowDarkModeForWindow)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
        if (pAllowDarkModeForWindow) {
            pAllowDarkModeForWindow(hwnd, dwm_dark);
        }
    }

    /* 5. Subclass window procedure to intercept WM_NCPAINT, WM_PRINT, and WM_ERASEBKGND */
    WNDPROC old_proc = (WNDPROC)GetWindowLongPtrA(hwnd, GWLP_WNDPROC);
    if (old_proc && old_proc != MenuSubclassProc) {
        SetPropA(hwnd, "ZuPMenuOrigProc", (HANDLE)old_proc);
        SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)MenuSubclassProc);
    }
}

/* Subclass procedure for Win32 popup menu window (#32768) */
static LRESULT CALLBACK MenuSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WNDPROC origProc = (WNDPROC)GetPropA(hwnd, "ZuPMenuOrigProc");
    if (!origProc) return DefWindowProcA(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_NCPAINT: {
            HDC hdc = GetWindowDC(hwnd);
            if (hdc) {
                RECT rc;
                GetWindowRect(hwnd, &rc);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;

                bool is_dark = (g_current_theme == THEME_DARK);
                COLORREF border_col = is_dark ? RGB(55, 65, 82) : RGB(180, 190, 205);
                COLORREF bg_col = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);

                /* 1. Outer crisp border (1px) */
                RECT rc_outer = { 0, 0, w, h };
                HBRUSH br_border = CreateSolidBrush(border_col);
                FrameRect(hdc, &rc_outer, br_border);
                DeleteObject(br_border);

                /* 2. Fill inner margin with theme background to eliminate any white bleed */
                HBRUSH br_inner = CreateSolidBrush(bg_col);
                for (int inset = 1; inset <= 3; ++inset) {
                    RECT rc_in = { inset, inset, w - inset, h - inset };
                    FrameRect(hdc, &rc_in, br_inner);
                }
                DeleteObject(br_inner);

                ReleaseDC(hwnd, hdc);
            }
            return 0; /* Fully intercept and block native white border */
        }

        case WM_PRINT: {
            LRESULT res = CallWindowProcA(origProc, hwnd, msg, wParam, lParam);
            if (lParam & PRF_NONCLIENT) {
                HDC hdc = (HDC)wParam;
                if (hdc) {
                    RECT rc;
                    GetWindowRect(hwnd, &rc);
                    int w = rc.right - rc.left;
                    int h = rc.bottom - rc.top;

                    bool is_dark = (g_current_theme == THEME_DARK);
                    COLORREF border_col = is_dark ? RGB(55, 65, 82) : RGB(180, 190, 205);
                    COLORREF bg_col = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);

                    RECT rc_outer = { 0, 0, w, h };
                    HBRUSH br_border = CreateSolidBrush(border_col);
                    FrameRect(hdc, &rc_outer, br_border);
                    DeleteObject(br_border);

                    HBRUSH br_inner = CreateSolidBrush(bg_col);
                    for (int inset = 1; inset <= 3; ++inset) {
                        RECT rc_in = { inset, inset, w - inset, h - inset };
                        FrameRect(hdc, &rc_in, br_inner);
                    }
                    DeleteObject(br_inner);
                }
            }
            return res;
        }

        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            if (hdc) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                bool is_dark = (g_current_theme == THEME_DARK);
                HBRUSH br = CreateSolidBrush(is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250));
                FillRect(hdc, &rc, br);
                DeleteObject(br);
                return 1;
            }
            break;
        }

        case WM_NCDESTROY: {
            RemovePropA(hwnd, "ZuPMenuOrigProc");
            SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)origProc);
            break;
        }
    }
    return CallWindowProcA(origProc, hwnd, msg, wParam, lParam);
}

static HHOOK s_hMenuCbtHook = NULL;

static LRESULT CALLBACK MenuCbtHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HCBT_CREATEWND) {
        HWND hwnd = (HWND)wParam;
        LPCBT_CREATEWNDA cbt = (LPCBT_CREATEWNDA)lParam;
        bool is_menu = false;
        if (cbt && cbt->lpcs && cbt->lpcs->lpszClass) {
            if ((ULONG_PTR)cbt->lpcs->lpszClass <= 0xFFFF) {
                if (LOWORD((ULONG_PTR)cbt->lpcs->lpszClass) == 0x8000) {
                    is_menu = true;
                }
            } else if (strcmp(cbt->lpcs->lpszClass, "#32768") == 0) {
                is_menu = true;
            }
        }
        if (is_menu) {
            apply_menu_dark_mode_to_hwnd(hwnd);
        }
    } else if (nCode == HCBT_ACTIVATE || nCode == HCBT_SETFOCUS) {
        HWND hwnd = (HWND)wParam;
        char cls_name[32] = {0};
        if (GetClassNameA(hwnd, cls_name, sizeof(cls_name)) > 0) {
            if (strcmp(cls_name, "#32768") == 0) {
                apply_menu_dark_mode_to_hwnd(hwnd);
            }
        }
    }
    return CallNextHookEx(s_hMenuCbtHook, nCode, wParam, lParam);
}

static void measure_custom_menu_item(LPMEASUREITEMSTRUCT mis, HWND hwnd) {
    if (!mis || mis->CtlType != ODT_MENU) return;
    MenuItemVisual *v = (MenuItemVisual*)mis->itemData;
    if (!v) return;

    if (v->is_top_bar) {
        int cy_menu = GetSystemMetrics(SM_CYMENU);
        int base_h = (cy_menu > 18) ? cy_menu : 20;
        HDC hdc = GetDC(hwnd);
        if (!hdc) {
            mis->itemWidth = 48;
            mis->itemHeight = (UINT)base_h;
            return;
        }
        HFONT font_to_use = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT old_f = (HFONT)SelectObject(hdc, font_to_use);
        char clean_name[128];
        strip_menu_mnemonics(v->name, clean_name, sizeof(clean_name));
        SIZE sz_name = { 0, 0 };
        GetTextExtentPoint32A(hdc, clean_name, (int)strlen(clean_name), &sz_name);
        SelectObject(hdc, old_f);
        ReleaseDC(hwnd, hdc);

        mis->itemWidth = (UINT)(sz_name.cx + 8);
        mis->itemHeight = (UINT)base_h;
        return;
    }

    if (v->is_separator) {
        mis->itemWidth = 50;
        mis->itemHeight = 5; /* Compact 5px separator */
        return;
    }

    HDC hdc = GetDC(hwnd);
    if (!hdc) {
        mis->itemWidth = 160;
        mis->itemHeight = 20;
        return;
    }

    HFONT font_to_use = g_font_primary_bold ? g_font_primary_bold : g_font_primary_regular;
    HFONT old_f = (HFONT)SelectObject(hdc, font_to_use);

    char clean_name[128];
    strip_menu_mnemonics(v->name, clean_name, sizeof(clean_name));

    SIZE sz_name = { 0, 0 };
    GetTextExtentPoint32A(hdc, clean_name, (int)strlen(clean_name), &sz_name);

    SIZE sz_sc = { 0, 0 };
    if (v->shortcut[0]) {
        SelectObject(hdc, g_font_mono_regular ? g_font_mono_regular : font_to_use);
        GetTextExtentPoint32A(hdc, v->shortcut, (int)strlen(v->shortcut), &sz_sc);
    }

    SelectObject(hdc, old_f);
    ReleaseDC(hwnd, hdc);

    int padding_left = 22; /* Compact checkmark column */
    int gap = v->shortcut[0] ? 20 : 8;
    int padding_right = v->hsubmenu ? 18 : 10;

    mis->itemWidth = padding_left + sz_name.cx + gap + sz_sc.cx + padding_right;
    mis->itemHeight = 20; /* Compact 20px item row height for tighter spacing */
}

static void draw_custom_menu_item(LPDRAWITEMSTRUCT dis) {
    if (!dis || dis->CtlType != ODT_MENU) return;
    MenuItemVisual *v = (MenuItemVisual*)dis->itemData;
    if (!v) return;

    const ThemeColors *th = get_theme();
    bool is_dark = (g_current_theme == THEME_DARK);
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;

    if (v->is_top_bar) {
        bool is_hot = (dis->itemState & ODS_HOTLIGHT) != 0;
        bool is_selected = (dis->itemState & ODS_SELECTED) != 0;
        COLORREF bg_col;
        if (is_dark) {
            if (is_selected)      bg_col = RGB(55, 62, 76);
            else if (is_hot)      bg_col = RGB(45, 50, 60);
            else                  bg_col = th->bar_bg;
        } else {
            if (is_selected)      bg_col = RGB(200, 210, 225);
            else if (is_hot)      bg_col = RGB(218, 222, 230);
            else                  bg_col = th->bar_bg;
        }
        COLORREF text_col = (is_hot || is_selected) ? th->text_accent_blue : th->text_primary;

        HBRUSH br = CreateSolidBrush(bg_col);
        FillRect(hdc, &rc, br);
        DeleteObject(br);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, text_col);
        HFONT font_to_use = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HFONT old_f = (HFONT)SelectObject(hdc, font_to_use);
        DWORD draw_flags = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
        if (dis->itemState & ODS_NOACCEL) {
            draw_flags |= DT_HIDEPREFIX;
        }
        DrawTextA(hdc, v->name, -1, &rc, draw_flags);
        SelectObject(hdc, old_f);
        return;
    }

    bool is_selected = (dis->itemState & ODS_SELECTED) != 0;
    bool is_disabled = (dis->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    bool is_checked  = (dis->itemState & ODS_CHECKED) != 0;
    bool is_bold     = v->is_bold || is_checked;

    if (v->is_separator) {
        HBRUSH bg_br = CreateSolidBrush(th->bar_bg);
        FillRect(hdc, &rc, bg_br);
        DeleteObject(bg_br);

        HPEN pen = CreatePen(PS_SOLID, 1, th->bar_border);
        HPEN old_pen = (HPEN)SelectObject(hdc, pen);
        int mid_y = rc.top + (rc.bottom - rc.top) / 2;
        MoveToEx(hdc, rc.left + 20, mid_y, NULL);
        LineTo(hdc, rc.right - 6, mid_y);
        SelectObject(hdc, old_pen);
        DeleteObject(pen);
        return;
    }

    /* 1. Item Background */
    COLORREF bg_color = th->bar_bg;
    if (is_selected && !is_disabled) {
        bg_color = is_dark ? RGB(38, 54, 82) : RGB(220, 232, 250);
    }
    HBRUSH bg_br = CreateSolidBrush(bg_color);
    FillRect(hdc, &rc, bg_br);
    DeleteObject(bg_br);

    /* 2. Selection Border */
    if (is_selected && !is_disabled) {
        HPEN pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(70, 110, 180) : RGB(140, 180, 235));
        HPEN old_pen = (HPEN)SelectObject(hdc, pen);
        SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left + 2, rc.top + 1, rc.right - 2, rc.bottom);
        SelectObject(hdc, old_pen);
        DeleteObject(pen);
    }

    /* 3. Checkmark */
    if (is_checked) {
        COLORREF chk_col = is_disabled ? th->text_dim : (is_dark ? RGB(90, 205, 255) : RGB(0, 102, 204));
        int chk_cx = rc.left + 11;
        int chk_cy = rc.top + (rc.bottom - rc.top) / 2;
        HPEN chk_pen = CreatePen(PS_SOLID, 2, chk_col);
        HPEN old_cp = (HPEN)SelectObject(hdc, chk_pen);
        MoveToEx(hdc, chk_cx - 4, chk_cy, NULL);
        LineTo(hdc, chk_cx - 1, chk_cy + 3);
        LineTo(hdc, chk_cx + 4, chk_cy - 4);
        SelectObject(hdc, old_cp);
        DeleteObject(chk_pen);
    }

    /* 4. Submenu Indicator Arrow (Consistent Theme Opacity) */
    if (v->hsubmenu != NULL) {
        COLORREF arrow_col;
        if (is_dark) {
            arrow_col = is_selected ? RGB(255, 255, 255) : RGB(138, 140, 148); /* 100% white on hover, 50% opacity on non-hover */
        } else {
            arrow_col = is_selected ? RGB(0, 0, 0) : RGB(135, 140, 150);       /* 100% black on hover, 50% opacity on non-hover */
        }

        int mid_y = rc.top + (rc.bottom - rc.top) / 2;
        int arr_tip_x = rc.right - 8;
        int arr_base_x = arr_tip_x - 4;
        POINT pts[3] = {
            { arr_base_x, mid_y - 4 },
            { arr_tip_x,  mid_y },
            { arr_base_x, mid_y + 4 }
        };

        HBRUSH arr_br = CreateSolidBrush(arrow_col);
        HPEN arr_pen = CreatePen(PS_SOLID, 1, arrow_col);
        HBRUSH old_br = (HBRUSH)SelectObject(hdc, arr_br);
        HPEN old_p = (HPEN)SelectObject(hdc, arr_pen);
        Polygon(hdc, pts, 3);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_p);
        DeleteObject(arr_br);
        DeleteObject(arr_pen);
    }

    SetBkMode(hdc, TRANSPARENT);

    /* 5. Item Label (Atkinson Hyperlegible) */
    HFONT font_name = (is_bold && g_font_primary_bold) ? g_font_primary_bold : g_font_primary_regular;
    HFONT old_f = (HFONT)SelectObject(hdc, font_name);

    COLORREF col_name;
    if (is_disabled) {
        if (strncmp(v->name, "[!]", 3) == 0) {
            col_name = is_dark ? RGB(255, 175, 50) : RGB(200, 110, 0);
        } else {
            col_name = th->text_dim;
        }
    } else if (is_selected) {
        col_name = is_dark ? RGB(255, 255, 255) : RGB(10, 20, 40);
    } else if (is_checked) {
        col_name = is_dark ? RGB(100, 215, 255) : RGB(0, 102, 204);
    } else {
        col_name = th->text_primary;
    }
    SetTextColor(hdc, col_name);

    SIZE sz_sc = { 0, 0 };
    if (v->shortcut[0]) {
        SelectObject(hdc, g_font_mono_regular ? g_font_mono_regular : font_name);
        GetTextExtentPoint32A(hdc, v->shortcut, (int)strlen(v->shortcut), &sz_sc);
        SelectObject(hdc, font_name);
    }

    RECT rc_name = rc;
    rc_name.left += 22;
    rc_name.right = rc.right - (v->hsubmenu ? 18 : 10) - (v->shortcut[0] ? (sz_sc.cx + 12) : 0);
    DrawTextA(hdc, v->name, -1, &rc_name, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

    /* 6. Item Shortcut (JetBrains Mono) */
    if (v->shortcut[0]) {
        SelectObject(hdc, g_font_mono_regular ? g_font_mono_regular : font_name);
        COLORREF col_sc;
        if (is_disabled) {
            col_sc = th->text_dim;
        } else if (is_selected) {
            col_sc = is_dark ? RGB(180, 205, 240) : RGB(40, 80, 140);
        } else {
            col_sc = th->text_secondary;
        }
        SetTextColor(hdc, col_sc);

        RECT rc_sc = rc;
        rc_sc.right -= (v->hsubmenu ? 18 : 10);
        DrawTextA(hdc, v->shortcut, -1, &rc_sc, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    }

    SelectObject(hdc, old_f);

    /* 7. Suppress native Windows User32 default submenu arrow to prevent duplicate/stacked arrows */
    if (v->hsubmenu != NULL) {
        ExcludeClipRect(hdc, rc.left, rc.top, rc.right, rc.bottom);
    }
}

static LRESULT handle_custom_menuchar(WPARAM wParam, LPARAM lParam) {
    char ch = (char)LOWORD(wParam);
    HMENU hmenu = (HMENU)lParam;
    if (!hmenu) return 0;
    int count = GetMenuItemCount(hmenu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOA mii;
        memset(&mii, 0, sizeof(mii));
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_DATA | MIIM_FTYPE;
        if (GetMenuItemInfoA(hmenu, i, TRUE, &mii) && (mii.fType & MFT_OWNERDRAW)) {
            MenuItemVisual *v = (MenuItemVisual*)mii.dwItemData;
            if (v && !v->is_separator) {
                const char *p = v->name;
                while (*p) {
                    if (*p == '&' && *(p + 1) != '&') {
                        char m = *(p + 1);
                        if (tolower((unsigned char)m) == tolower((unsigned char)ch)) {
                            return MAKELRESULT(i, MNC_EXECUTE);
                        }
                    }
                    p++;
                }
            }
        }
    }
    return 0;
}

/* Create Classic Windows Menu Bar */
void create_main_menu(HWND hwnd) {
    s_static_menu_item_count = 0;
    HMENU hmenu = CreateMenu();

    HMENU hfile = CreatePopupMenu();
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_NEW,  "&New Canvas...\tCtrl+N");
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_OPEN, "&Open Canvas...\tCtrl+O");
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_SAVE, "&Save Canvas...\tCtrl+S");
    add_custom_menu_item(hfile, MF_STRING | (g_has_canvas ? 0 : MF_GRAYED), ID_MENU_FILE_CLOSE, "&Close Canvas...\tCtrl+Q");
    add_custom_menu_item(hfile, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_MANAGE_LAYOUT, "&Layout Editor (Disabled)...\tCtrl+Shift+L");
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_MANAGE_LEVELS, "&Map Manager...\tCtrl+Shift+M");
    add_custom_menu_item(hfile, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_SPLASH, "&Splash Screen...");
    add_custom_menu_item(hfile, MF_STRING, ID_MENU_FILE_EXIT, "E&xit\tAlt+F4");
    add_top_bar_menu_item(hmenu, hfile, "&File");

    HMENU hview = CreatePopupMenu();
    add_custom_menu_item(hview, MF_STRING, ID_MENU_VIEW_ZOOMIN, "Zoom &In\tCtrl++");
    add_custom_menu_item(hview, MF_STRING, ID_MENU_VIEW_ZOOMOUT, "Zoom &Out\tCtrl+-");
    add_custom_menu_item(hview, MF_STRING, ID_MENU_VIEW_100, "Zoom to &100%\tCtrl+1");
    add_custom_menu_item(hview, MF_STRING, ID_MENU_VIEW_RESET, "&Center Canvas\tCtrl+R");
    add_custom_menu_item(hview, MF_STRING, ID_MENU_VIEW_FIT, "Zoom to &Fit\tCtrl+0");
    add_custom_menu_item(hview, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hview, MF_STRING | (g_show_grid   ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_GRID,          "Show &Grid\tCtrl+G");
    add_custom_menu_item(hview, MF_STRING | (g_show_rolling_balls ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_ROLLING_BALLS, "Show &Rolling Balls\tCtrl+L");
    add_custom_menu_item(hview, MF_STRING | (g_3d_rolling_balls ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_3D_BALLS, "&3D Rolling Balls\tCtrl+Shift+D");
    add_custom_menu_item(hview, MF_STRING | (g_colorblind_mode ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_COLORBLIND, "Color&blind Mode\tCtrl+Shift+N");
    add_custom_menu_item(hview, MF_STRING | (g_animate_media ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_ANIMATE_MEDIA, "&Animate WebP && Spritesheet\tCtrl+Shift+A");
    add_custom_menu_item(hview, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hview, MF_STRING | (g_show_curve  ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_CURVE,         "Show C&urve\tCtrl+Shift+V");
    add_custom_menu_item(hview, MF_STRING | (g_show_skull  ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_SKULL,         "Show S&kull\tCtrl+Shift+K");
    add_custom_menu_item(hview, MF_STRING | (g_show_frog   ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_FROG,          "Show &Frog\tCtrl+Shift+F");
    add_custom_menu_item(hview, MF_STRING | (g_show_coin   ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_COIN,          "Show Coi&n\tCtrl+Shift+T");
    add_custom_menu_item(hview, MF_STRING | (g_show_cutout ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_CUTOUT,        "Show Cu&tout\tCtrl+Shift+X");
    add_custom_menu_item(hview, MF_STRING | (g_show_sprite ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_SPRITE,        "Show &Sprite\tCtrl+Shift+P");
    add_custom_menu_item(hview, MF_STRING | (g_show_bgalpha ? MF_CHECKED : MF_UNCHECKED), ID_MENU_VIEW_BGALPHA,      "Show &BackgroundAlpha\tCtrl+Shift+G");

    HMENU hvars = CreatePopupMenu();
    {
        char var_ids[MAX_LEVEL_VARIANTS * 2][64];
        int n_vars = zupather_collect_variant_ids(var_ids, MAX_LEVEL_VARIANTS * 2);
        if (n_vars > 0) {
            int max_slots = (n_vars > 48) ? 48 : n_vars;
            for (int i = 0; i < max_slots; ++i) {
                const char *disp = var_ids[i];
                for (int k = 0; k < g_level_variant_count; ++k) {
                    if (_stricmp(g_level_variants[k].id, var_ids[i]) == 0 && g_level_variants[k].dispname[0]) {
                        disp = g_level_variants[k].dispname;
                        break;
                    }
                }
                char base_lbl[112];
                if (_stricmp(disp, var_ids[i]) != 0) {
                    snprintf(base_lbl, sizeof(base_lbl), "%d: %s (%s)", i + 1, disp, var_ids[i]);
                } else {
                    snprintf(base_lbl, sizeof(base_lbl), "%d: %s", i + 1, var_ids[i]);
                }
                char vlabel[128];
                if (i < 9) {
                    snprintf(vlabel, sizeof(vlabel), "%s\tAlt+%d", base_lbl, i + 1);
                } else {
                    snprintf(vlabel, sizeof(vlabel), "%s", base_lbl);
                }
                bool is_act = (g_active_edit_variant[0] && _stricmp(g_active_edit_variant, var_ids[i]) == 0);
                UINT chk = is_act ? MF_CHECKED : MF_UNCHECKED;
                add_custom_menu_item(hvars, MF_STRING | chk, ID_MENU_VIEW_VAR_BASE + i, vlabel);
            }
            add_custom_menu_item(hvars, MF_SEPARATOR, 0, NULL);
            add_custom_menu_item(hvars, MF_STRING, ID_MENU_VIEW_VAR_TOGGLE,
                                 g_active_edit_variant[0] ? "Switch to &Base / All Skins\tAlt+0" : "&All Skins Active (Base)\tAlt+0");
        } else {
            add_custom_menu_item(hvars, MF_STRING | MF_GRAYED, 0, "(No Variants Defined)");
        }
        add_custom_menu_item(hvars, MF_SEPARATOR, 0, NULL);
        add_custom_menu_item(hvars, MF_STRING, ID_MENU_CANVAS_MANAGE_VARIANTS, "&Manage Level Variants...");
    }
    add_custom_menu_item(hview, MF_POPUP, (UINT_PTR)hvars, "&Variants (when)");
    add_custom_menu_item(hview, MF_SEPARATOR, 0, NULL);

    HMENU htheme = CreatePopupMenu();
    add_custom_menu_item(htheme, MF_STRING | (g_theme_preference == THEME_PREF_LIGHT  ? MF_CHECKED : MF_UNCHECKED), ID_MENU_THEME_LIGHT,  "&Light Mode");
    add_custom_menu_item(htheme, MF_STRING | (g_theme_preference == THEME_PREF_DARK   ? MF_CHECKED : MF_UNCHECKED), ID_MENU_THEME_DARK,   "&Dark Mode");
    add_custom_menu_item(htheme, MF_STRING | (g_theme_preference == THEME_PREF_SYSTEM ? MF_CHECKED : MF_UNCHECKED), ID_MENU_THEME_SYSTEM, "&Use System Default");
    add_custom_menu_item(htheme, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(htheme, MF_STRING, ID_MENU_THEME_TOGGLE, "&Toggle Theme\tCtrl+T");
    add_custom_menu_item(hview, MF_POPUP, (UINT_PTR)htheme, "&Theme");

    add_top_bar_menu_item(hmenu, hview, "&View");

    /* Action History Submenu */
    g_hmenu_action_history = CreatePopupMenu();
    undo_redo_populate_history_menu(g_hmenu_action_history);

    /* Edit Menu */
    HMENU hcanvas = CreatePopupMenu();
    add_custom_menu_item(hcanvas, MF_POPUP, (UINT_PTR)g_hmenu_action_history, "Action &History");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_EDIT_UNDO, "&Undo\tCtrl+Z");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_EDIT_REDO, "&Redo\tCtrl+Y");
    add_custom_menu_item(hcanvas, MF_SEPARATOR, 0, NULL);

    /* 4 Level Authoring Modes: Canvas, Element, Curve, and Overlay (Satu Rumpun & Setara) */
    add_custom_menu_item(hcanvas, MF_STRING | (g_mode_canvas ? MF_CHECKED : MF_UNCHECKED), ID_MENU_CANVAS_MODE, "Canvas &Mode...\tCtrl+M");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_CHANGE_IMG, "   &Add/Change Background...\tCtrl+B");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_REMOVE_IMG, "   &Remove Background\tCtrl+Shift+R");
    add_custom_menu_item(hcanvas, MF_STRING | (g_canvas_w == 640 && g_canvas_h == 480 ? MF_CHECKED : MF_UNCHECKED),
                ID_MENU_CANVAS_640_480, "   &640 x 480 (Classic Zuma)");
    add_custom_menu_item(hcanvas, MF_STRING | (g_canvas_w == 800 && g_canvas_h == 600 ? MF_CHECKED : MF_UNCHECKED),
                ID_MENU_CANVAS_800_600, "   &800 x 600 (SVGA)");
    add_custom_menu_item(hcanvas, MF_STRING | (g_canvas_w == 1200 && g_canvas_h == 675 ? MF_CHECKED : MF_UNCHECKED),
                ID_MENU_CANVAS_1200_675, "   &1200 x 675 (Zuma Compleluxe)");
    add_custom_menu_item(hcanvas, MF_STRING | (g_canvas_w == 1280 && g_canvas_h == 720 ? MF_CHECKED : MF_UNCHECKED),
                ID_MENU_CANVAS_1280_720, "   &1280 x 720 (HD 720p)");

    add_custom_menu_item(hcanvas, MF_STRING | (g_mode_element ? MF_CHECKED : MF_UNCHECKED), ID_MENU_CANVAS_ELEMENT, "&Element Mode...\tCtrl+E");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_SET_FROG,   "   Set &Frog Position...\tCtrl+P");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_ADD_COIN,   "   Add &Coin (Treasure Point)...\tCtrl+K");

    add_custom_menu_item(hcanvas, MF_STRING | (g_mode_curve ? MF_CHECKED : MF_UNCHECKED), ID_MENU_CANVAS_CURVE, "&Curve Pen Tool...\tCtrl+U");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CURVE_IMPORT_SVG, "   &Import Path...\tCtrl+Shift+I");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CURVE_EXPORT_SVG, "   &Export Path...\tCtrl+Shift+E");

    add_custom_menu_item(hcanvas, MF_STRING | (g_mode_overlay ? MF_CHECKED : MF_UNCHECKED), ID_MENU_CANVAS_OVERLAY, "&Overlay Mode...\tCtrl+Shift+O");
    add_custom_menu_item(hcanvas, MF_STRING, ID_OVERLAY_ADD_BGALPHA, "   Add &Background Alpha...\tCtrl+Shift+B");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_ADD_SPRITE, "   Add &Sprite Decoration...\tCtrl+Shift+S");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_ADD_CUTOUT, "   Add &Cutout Overlay...\tCtrl+Shift+C");
    add_custom_menu_item(hcanvas, MF_STRING, ID_OVERLAY_SET_VARIABLE, "   Set &Variable (Motion / Priority)...\tCtrl+J");
    add_custom_menu_item(hcanvas, MF_STRING, ID_OVERLAY_REPLACE_IMAGE, "   Replace Selected Overlay &Image...");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_CANVAS_MANAGE_VARIANTS, "   Manage Level Variants...");

    add_custom_menu_item(hcanvas, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_SELECT_ALL,   "Select &All\tCtrl+A");
    add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_INVERT_SEL,   "&Invert Selection\tCtrl+I");
        add_custom_menu_item(hcanvas, MF_STRING, ID_MENU_DESELECT_ALL, "&Deselect All\tCtrl+D");
    add_top_bar_menu_item(hmenu, hcanvas, "&Edit");

    /* Settings Menu */
    HMENU hsettings = CreatePopupMenu();
    add_custom_menu_item(hsettings, MF_STRING, ID_MENU_SETTINGS_PREFERENCES, "&Preferences...\tCtrl+,");
    add_custom_menu_item(hsettings, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hsettings, MF_STRING | (g_perf_direct_blit ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_SETTINGS_DIRECT_BLIT, "&Direct Blit (Hardware Optimization)");
    add_custom_menu_item(hsettings, MF_STRING | (g_perf_hud_cache ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_SETTINGS_HUD_CACHE, "&Offscreen HUD Surface Cache (60+ FPS)");
    add_custom_menu_item(hsettings, MF_STRING | (g_perf_smooth_scroll ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_SETTINGS_SMOOTH_SCROLL, "&Smooth Mouse Wheel Throttling");
    add_top_bar_menu_item(hmenu, hsettings, "&Settings");

    /* Help Menu */
    HMENU hhelp = CreatePopupMenu();
#if defined(__APPLE__)
    add_custom_menu_item(hhelp, MF_STRING, ID_MENU_HELP_SHORTCUTS, "&Keyboard Shortcuts...\tCmd+H");
#else
    add_custom_menu_item(hhelp, MF_STRING, ID_MENU_HELP_SHORTCUTS, "&Keyboard Shortcuts...\tCtrl+H");
#endif
    add_custom_menu_item(hhelp, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hhelp, MF_STRING, ID_MENU_HELP_CHECK_UPDATES, "&Check for Updates...");

    HMENU hauto = CreatePopupMenu();
    add_custom_menu_item(hauto, MF_STRING | (g_auto_update_mode == AUTO_UPDATE_OFF ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_HELP_AUTO_OFF, "&Off (Disabled)");
    add_custom_menu_item(hauto, MF_STRING | (g_auto_update_mode == AUTO_UPDATE_ASK ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_HELP_AUTO_ASK, "&Always Ask (Default)");
    add_custom_menu_item(hauto, MF_STRING | (g_auto_update_mode == AUTO_UPDATE_SILENT ? MF_CHECKED : MF_UNCHECKED),
                         ID_MENU_HELP_AUTO_SILENT, "&Update Automatically (Without Asking)");
    add_custom_menu_item(hhelp, MF_POPUP, (UINT_PTR)hauto, "Auto-&Update");

    add_custom_menu_item(hhelp, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hhelp, MF_STRING, ID_MENU_HELP_BUY_COFFEE, "&Buy Me a Coffee...");
    add_custom_menu_item(hhelp, MF_SEPARATOR, 0, NULL);
    add_custom_menu_item(hhelp, MF_STRING, ID_MENU_HELP_ABOUT, "&About ZuPather...");
    add_top_bar_menu_item(hmenu, hhelp, "&Help");

    SetMenu(hwnd, hmenu);
    apply_menu_bar_theme(hwnd);
}

static bool is_realtime_anim_active(void) {
    if (!g_has_canvas) return false;
    if (InterlockedCompareExchange(&g_bg_canvas_io_busy, 0, 0) > 0) return false;
    if (g_show_rolling_balls && g_path_count > 0) return true;
    if (!g_animate_media) return false;
    if (zupather_active_variant_is_space()) return true;
    if (g_show_coin && g_treasure_point_count > 0 && g_has_coin_img) return true;
    if (g_has_bg_image && g_canvas_img.is_animated) return true;
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].has_img && g_cutouts[i].img.is_animated && zupather_is_cutout_visible(i)) return true;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].has_img && g_sprites[i].img.is_animated && zupather_is_sprite_visible(i)) return true;
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].has_img && g_bg_alphas[i].img.is_animated && zupather_is_bgalpha_visible(i)) return true;
    }
    return false;
}

void hibernate_hidden_or_paused_media(bool animate_enabled, bool reset_to_frame0) {
    if (!animate_enabled && g_has_bg_image && g_canvas_img.is_animated) {
        image_hibernate_webp(&g_canvas_img, reset_to_frame0);
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].has_img && g_cutouts[i].img.is_animated &&
            (!animate_enabled || !zupather_is_cutout_visible(i))) {
            image_hibernate_webp(&g_cutouts[i].img, reset_to_frame0);
        }
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].has_img && g_sprites[i].img.is_animated &&
            (!animate_enabled || !zupather_is_sprite_visible(i))) {
            image_hibernate_webp(&g_sprites[i].img, reset_to_frame0);
        }
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].has_img && g_bg_alphas[i].img.is_animated &&
            (!animate_enabled || !zupather_is_bgalpha_visible(i))) {
            image_hibernate_webp(&g_bg_alphas[i].img, reset_to_frame0);
        }
    }
}

static bool step_realtime_animations(HWND hwnd, bool from_timer) {
    if (!g_has_canvas) return false;
    if (InterlockedCompareExchange(&g_bg_canvas_io_busy, 0, 0) > 0) return false;
    if (!is_realtime_anim_active()) {
        hibernate_hidden_or_paused_media(g_animate_media, !g_animate_media);
        return false;
    }

#if defined(_WIN32) && !defined(__APPLE__)
    static LARGE_INTEGER s_qpc_freq = {0};
    static LARGE_INTEGER s_last_preview_qpc = {0};
    static LARGE_INTEGER s_last_step_qpc = {0};
    static double        s_elapsed_frac_ms = 0.0;
    if (s_qpc_freq.QuadPart == 0) QueryPerformanceFrequency(&s_qpc_freq);
    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);
    if (from_timer && s_last_step_qpc.QuadPart != 0) {
        double since_ms = (double)(now_qpc.QuadPart - s_last_step_qpc.QuadPart) * 1000.0 / (double)s_qpc_freq.QuadPart;
        if (since_ms < 10.0) return false;
    }
    double dt_step_ms = 0.0;
    if (s_last_step_qpc.QuadPart != 0) {
        dt_step_ms = (double)(now_qpc.QuadPart - s_last_step_qpc.QuadPart) * 1000.0 / (double)s_qpc_freq.QuadPart;
        if (dt_step_ms < 0.0) dt_step_ms = 0.0;
        if (dt_step_ms > 100.0) dt_step_ms = 100.0;
    }
    s_last_step_qpc = now_qpc;
#else
    (void)from_timer;
    static DWORD s_last_preview_tick = 0;
    static DWORD s_last_step_tick = 0;
    DWORD now_step_ms = timeGetTime();
    DWORD dt_step_u32 = (s_last_step_tick != 0) ? (now_step_ms - s_last_step_tick) : 16u;
    if (dt_step_u32 > 100u) dt_step_u32 = 100u;
    s_last_step_tick = now_step_ms;
    double dt_step_ms = (double)dt_step_u32;
#endif

    bool redraw = false;
    if (g_show_rolling_balls && g_path_count > 0) {
#if defined(_WIN32) && !defined(__APPLE__)
        if (s_last_preview_qpc.QuadPart == 0) s_last_preview_qpc = now_qpc;
        double dt_ms = (double)(now_qpc.QuadPart - s_last_preview_qpc.QuadPart) * 1000.0 / (double)s_qpc_freq.QuadPart;
        s_last_preview_qpc = now_qpc;
        if (dt_ms < 0.0) dt_ms = 0.0;
        if (dt_ms > 100.0) dt_ms = 100.0;
        /* PopCap SexyAppFramework runs logic at 100 Hz (10 ms/tick); CurveDesc::mSpeed
         * is waypoints/tick => g_preview_ball_speed * 0.1 waypoints/ms. */
        g_preview_anim_distance += (float)(dt_ms * (double)g_preview_ball_speed * 0.1);
        s_elapsed_frac_ms += dt_ms;
        DWORD add_ms = (DWORD)floor(s_elapsed_frac_ms);
        if (add_ms > 0) {
            g_preview_elapsed_ms += add_ms;
            s_elapsed_frac_ms -= (double)add_ms;
        }
#else
        DWORD now_ms = now_step_ms;
        if (s_last_preview_tick == 0) s_last_preview_tick = now_ms;
        DWORD dt = now_ms - s_last_preview_tick;
        if (dt > 100) dt = 100;
        s_last_preview_tick = now_ms;
        g_preview_anim_distance += (float)dt * (g_preview_ball_speed * 0.1f);
        g_preview_elapsed_ms += dt;
#endif
        redraw = true;
    } else {
#if defined(_WIN32) && !defined(__APPLE__)
        s_last_preview_qpc.QuadPart = 0;
        s_elapsed_frac_ms = 0.0;
#else
        s_last_preview_tick = 0;
#endif
    }

    if (g_animate_media) {
        if (zupather_active_variant_is_space()) {
            if (!g_has_nebula_img) load_zuma_nebula_asset();
            if (zupather_space_engine_step_ms(dt_step_ms, g_canvas_w, g_canvas_h)) {
                redraw = true;
            }
        }
        if (g_show_coin && g_treasure_point_count > 0 && g_has_coin_img) {
            static double s_coin_frac_ms = 0.0;
            s_coin_frac_ms += dt_step_ms;
            DWORD add_coin_ms = (DWORD)floor(s_coin_frac_ms);
            if (add_coin_ms > 0) {
                DWORD old_cel = g_coin_anim_elapsed_ms / 40u;
                g_coin_anim_elapsed_ms += add_coin_ms;
                s_coin_frac_ms -= (double)add_coin_ms;
                if ((g_coin_anim_elapsed_ms / 40u) != old_cel) {
                    redraw = true;
                }
            }
        }
        if (g_has_bg_image && g_canvas_img.is_animated) {
            if (image_advance_animation(&g_canvas_img)) redraw = true;
        }
        for (int i = 0; i < g_cutout_count; ++i) {
            if (g_cutouts[i].has_img && g_cutouts[i].img.is_animated) {
                if (zupather_is_cutout_visible(i)) {
                    if (image_advance_animation(&g_cutouts[i].img)) {
                        g_cutouts[i].mask_dirty_light = true;
                        g_cutouts[i].mask_dirty_dark = true;
                        redraw = true;
                    }
                } else {
                    image_hibernate_webp(&g_cutouts[i].img, false);
                }
            }
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            if (g_sprites[i].has_img && g_sprites[i].img.is_animated) {
                if (zupather_is_sprite_visible(i)) {
                    if (image_advance_animation(&g_sprites[i].img)) redraw = true;
                } else {
                    image_hibernate_webp(&g_sprites[i].img, false);
                }
            }
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            if (g_bg_alphas[i].has_img && g_bg_alphas[i].img.is_animated) {
                if (zupather_is_bgalpha_visible(i)) {
                    if (image_advance_animation(&g_bg_alphas[i].img)) {
                        g_bg_alphas[i].mask_dirty_light = true;
                        g_bg_alphas[i].mask_dirty_dark = true;
                        redraw = true;
                    }
                } else {
                    image_hibernate_webp(&g_bg_alphas[i].img, false);
                }
            }
        }
    } else {
        hibernate_hidden_or_paused_media(false, true);
    }

    if (redraw) {
        RECT rc_c;
        GetClientRect(hwnd, &rc_c);
        int work_h = get_workspace_height(hwnd);
        RECT rc_ws = { 0, TOOLBAR_HEIGHT, rc_c.right, TOOLBAR_HEIGHT + work_h };
        InvalidateRect(hwnd, &rc_ws, FALSE);
    }
    return redraw;
}

static bool confirm_discard_unsaved_changes(HWND hwnd, const char *action_desc) {
    if (!undo_is_dirty()) return true;
    const char *cname = (g_canvas_name[0] != '\0') ? g_canvas_name : "Untitled";
    char msg[512];
    snprintf(msg, sizeof(msg),
             "Canvas '%s' has unsaved changes.\n\n"
             "Do you want to save your changes before %s?",
             cname, action_desc ? action_desc : "continuing");
    int choice = show_themed_choice_dialog(
        hwnd,
        "Unsaved Changes - ZuPather",
        "Save Unsaved Changes?",
        msg,
        "Save",
        "Discard",
        "Cancel"
    );
    if (choice == 1) {
        show_save_canvas_dialog(hwnd);
        return !undo_is_dirty();
    }
    if (choice == 2) {
        return true;
    }
    return false;
}

static void close_active_canvas_project(HWND hwnd) {
    if (!g_has_canvas) return;
    for (int p = 0; p < MAX_PATHS; ++p) {
        bezier_path_free(&g_paths[p]);
    }
    g_path_count = 0;
    g_active_path_idx = -1;
    g_active_node_idx = -1;
    zr_curve_params_init_defaults(&g_zr_staging_params);
    g_zr_staging_enabled = false;

    if (g_has_bg_image) {
        image_free(&g_canvas_img);
        g_has_bg_image = false;
    }
    for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
    g_cutout_count = 0;
    g_selected_cutout_idx = -1;
    g_hovered_cutout_idx = -1;

    for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
    g_sprite_count = 0;
    g_selected_sprite_idx = -1;
    g_hovered_sprite_idx = -1;

    for (int i = 0; i < g_bg_alpha_count; ++i) free_bgalpha(&g_bg_alphas[i]);
    g_bg_alpha_count = 0;
    g_selected_bgalpha_idx = -1;
    g_hovered_bgalpha_idx = -1;

    g_treasure_point_count = 0;
    g_hovered_coin_idx = -1;
    g_has_frog = false;
    g_frog_gx = DEFAULT_CANVAS_WIDTH / 2;
    g_frog_gy = DEFAULT_CANVAS_HEIGHT / 2;
    g_frog_selected = false;
    g_frog_hovered = false;

    g_canvas_name[0] = '\0';
    g_canvas_title[0] = '\0';
    g_canvas_folder[0] = '\0';
    g_canvas_w = DEFAULT_CANVAS_WIDTH;
    g_canvas_h = DEFAULT_CANVAS_HEIGHT;
    g_level_variant_count = 0;
    g_hidden_preview_var_count = 0;
    g_has_canvas = false;
    zupather_reset_all_subpixel_state();

    g_mode_canvas = false;
    g_mode_element = false;
    g_mode_curve = false;
    g_mode_overlay = false;
    g_show_rolling_balls = false;
    g_placing_frog = false;
    g_placing_coin = false;
    g_placing_cutout = false;
    g_placing_sprite = false;
    g_placing_bgalpha = false;
    g_placing_bgalpha_vector = false;
    g_adjusting_overlay_priority = false;
    g_is_dragging_opacity_slider = false;

    free_marquee_snapshot();
    free_pending_cutout();
    free_pending_sprite();
    free_pending_bgalpha();

    hide_all_map_attr_edits();
    hide_all_zr_diff_edits();
    if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
    if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
    if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
    if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
    if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
    g_hud_tool_tooltip.active = false;
    g_hud_map_attr_hover = MAP_ATTR_HOVER_NONE;

    undo_reset();
    invalidate_hud_cache();
    sync_level_preview_state();
    refresh_toolbar_buttons();
    update_window_title();
    update_status_bar();
    if (hwnd && IsWindow(hwnd)) {
        create_main_menu(hwnd);
        SetFocus(hwnd);
        InvalidateRect(hwnd, NULL, TRUE);
    }
}

static bool confirm_enable_zr_diff_if_needed(HWND hwnd) {
    bool *has_flag = NULL;
    get_active_zr_params(&has_flag, NULL);
    if (has_flag && *has_flag) return true;
    return show_zrdiff_warning_dialog(hwnd);
}

static void toggle_zr_diff_with_safeguard(HWND hwnd) {
    bool *has_flag = NULL;
    get_active_zr_params(&has_flag, NULL);
    if (has_flag && !(*has_flag)) {
        if (!show_zrdiff_warning_dialog(hwnd)) return;
    }
    toggle_zr_diff_enabled_active();
}

/* Toggle a boolean-gated Map Attribute row with optional right-box Edit auto-focus */
static void toggle_map_attr_edit_row(HWND hwnd, bool *p_flag, HWND h_edit, const char *init_text, bool focus_edit) {
    *p_flag = !(*p_flag);
    invalidate_hud_cache();
    InvalidateRect(hwnd, NULL, FALSE);
    if (!(*p_flag)) {
        if (h_edit) {
            if (GetFocus() == h_edit) SetFocus(hwnd);
            ShowWindow(h_edit, SW_HIDE);
        }
    } else if (h_edit) {
        if (init_text) SetWindowTextA(h_edit, init_text);
        if (focus_edit) {
            UpdateWindow(hwnd);
            ShowWindow(h_edit, SW_SHOW);
            SetFocus(h_edit);
            SendMessage(h_edit, EM_SETSEL, 0, -1);
        }
    }
}

/* Main Application Window Procedure */
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd_main = hwnd;
            if (!g_win_placement_loaded) {
                load_zuma_config();
            }
            init_fonts();
            image_subsystem_init();
            undo_redo_init();
            load_frog_sprite();
            create_main_menu(hwnd);
            create_toolbar_buttons(hwnd);

            InitCommonControls();
            g_hwnd_status = CreateWindowExA(
                0, STATUSCLASSNAME, NULL,
                WS_CHILD | WS_VISIBLE,
                0, 0, 0, 0,
                hwnd, (HMENU)ID_STATUSBAR, GetModuleHandle(NULL), NULL
            );
            if (g_hwnd_status) {
                g_orig_status_proc = (WNDPROC)SetWindowLongPtrA(
                    g_hwnd_status, GWLP_WNDPROC, (LONG_PTR)StatusBarSubclassProc
                );
            }
            apply_control_dark_mode(g_hwnd_status, g_current_theme == THEME_DARK);

            update_status_bar();
            apply_theme_preference(hwnd, g_theme_preference);
            s_hMenuCbtHook = SetWindowsHookExA(WH_CBT, MenuCbtHookProc, NULL, GetCurrentThreadId());
            SetTimer(hwnd, IDT_MEDIA_ANIMATION, 16, NULL);
            if (g_auto_update_mode != AUTO_UPDATE_OFF) {
                trigger_update_check(hwnd, false);
            }
            return 0;
        }

        case WM_APP_UPDATE_CHECK_DONE: {
            handle_update_check_result(hwnd, wParam, lParam);
            return 0;
        }

        case WM_DEFER_OPEN_CANVAS: {
            char *sel_folder = (char *)lParam;
            if (sel_folder) {
                if (g_has_canvas && !confirm_discard_unsaved_changes(hwnd, "opening another canvas")) {
                    free(sel_folder);
                    return 0;
                }
                show_opening_canvas_modal(hwnd, sel_folder);
                free(sel_folder);
            }
            return 0;
        }

        case WM_SETTINGCHANGE: {
            if (g_theme_preference == THEME_PREF_SYSTEM) {
                apply_theme_preference(hwnd, THEME_PREF_SYSTEM);
                create_main_menu(hwnd);
                InvalidateRect(hwnd, NULL, TRUE);
            }
            break;
        }

        case WM_TIMER: {
            if (wParam == IDT_MEDIA_ANIMATION) {
                step_realtime_animations(hwnd, true);
            }
            return 0;
        }

        case WM_UAHDRAWMENU: {
            UAHMENU *pUDMenu = (UAHMENU *)lParam;
            RECT rcWindow;
            GetWindowRect(hwnd, &rcWindow);
            MENUBARINFO mbi;
            memset(&mbi, 0, sizeof(mbi));
            mbi.cbSize = sizeof(mbi);
            GetMenuBarInfo(hwnd, OBJID_MENU, 0, &mbi);
            RECT rcBar = mbi.rcBar;
            OffsetRect(&rcBar, -rcWindow.left, -rcWindow.top);

            const ThemeColors *th = get_theme();
            HBRUSH br = CreateSolidBrush(th->bar_bg);
            FillRect(pUDMenu->hdc, &rcBar, br);
            DeleteObject(br);
            return 0;
        }

        case WM_UAHDRAWMENUITEM: {
            UAHDRAWMENUITEM *pUDMI = (UAHDRAWMENUITEM *)lParam;
            if (pUDMI) {
                char text[128] = {0};
                MENUITEMINFOA mii;
                memset(&mii, 0, sizeof(mii));
                mii.cbSize = sizeof(mii);
                mii.fMask = MIIM_STRING;
                mii.dwTypeData = text;
                mii.cch = sizeof(text);
                GetMenuItemInfoA(pUDMI->um.hmenu, pUDMI->umi.iPosition, TRUE, &mii);

                bool is_hot = (pUDMI->dis.itemState & ODS_HOTLIGHT) != 0;
                bool is_selected = (pUDMI->dis.itemState & ODS_SELECTED) != 0;
                const ThemeColors *th = get_theme();
                COLORREF bg_col;
                COLORREF text_col;
                if (g_current_theme == THEME_DARK) {
                    if (is_selected)      bg_col = RGB(55, 62, 76);
                    else if (is_hot)      bg_col = RGB(45, 50, 60);
                    else                  bg_col = th->bar_bg;

                    text_col = (is_hot || is_selected) ? th->text_accent_blue : th->text_primary;
                } else {
                    if (is_selected)      bg_col = RGB(200, 210, 225);
                    else if (is_hot)      bg_col = RGB(218, 222, 230);
                    else                  bg_col = th->bar_bg;

                    text_col = (is_hot || is_selected) ? th->text_accent_blue : th->text_primary;
                }

                HBRUSH br = CreateSolidBrush(bg_col);
                FillRect(pUDMI->um.hdc, &pUDMI->dis.rcItem, br);
                DeleteObject(br);

                SetBkMode(pUDMI->um.hdc, TRANSPARENT);
                SetTextColor(pUDMI->um.hdc, text_col);
                SelectObject(pUDMI->um.hdc, g_font_primary_regular ? g_font_primary_regular : GetStockObject(DEFAULT_GUI_FONT));
                DWORD draw_flags = DT_CENTER | DT_SINGLELINE | DT_VCENTER;
                if (pUDMI->dis.itemState & ODS_NOACCEL) {
                    draw_flags |= DT_HIDEPREFIX;
                }
                DrawTextA(pUDMI->um.hdc, text, -1, &pUDMI->dis.rcItem, draw_flags);
                return 0;
            }
            break;
        }

        case WM_UAHMEASUREMENUITEM: {
            UAHMEASUREMENUITEM *pMmi = (UAHMEASUREMENUITEM *)lParam;
            LRESULT lr = DefWindowProcA(hwnd, msg, wParam, lParam);
            if (pMmi) {
                pMmi->mis.itemWidth = (pMmi->mis.itemWidth * 5) / 4;
            }
            return lr;
        }

        case WM_NCPAINT:
        case WM_NCACTIVATE: {
            LRESULT lr = DefWindowProcA(hwnd, msg, wParam, lParam);
            const ThemeColors *th = get_theme();
            draw_menu_nc_bottom_line(hwnd, th->bar_bg);
            return lr;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_MOVE: {
            if (IsWindowVisible(hwnd)) {
                capture_main_window_placement(hwnd);
            }
            return 0;
        }

        case WM_SIZE: {
            if (IsWindowVisible(hwnd)) {
                capture_main_window_placement(hwnd);
            }
            RECT rc_client;
            GetClientRect(hwnd, &rc_client);
            int client_w = rc_client.right - rc_client.left;

            if (g_hwnd_toolbar_left) {
                MoveWindow(g_hwnd_toolbar_left, 0, 0, client_w, TOOLBAR_HEIGHT, TRUE);
                update_toolbar_buttons_layout();
            }

            if (g_hwnd_status) {
                SendMessage(g_hwnd_status, WM_SIZE, 0, 0);

                int parts[4];
                parts[0] = client_w - 285;
                parts[1] = parts[0] + 95;
                parts[2] = parts[1] + 95;
                parts[3] = -1;
                SendMessageA(g_hwnd_status, SB_SETPARTS, 4, (LPARAM)parts);
                update_status_bar();
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_MEASUREITEM: {
            LPMEASUREITEMSTRUCT mis = (LPMEASUREITEMSTRUCT)lParam;
            if (mis && mis->CtlType == ODT_MENU) {
                measure_custom_menu_item(mis, hwnd);
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
            if (dis->CtlID == ID_STATUSBAR) {
                return TRUE;
            }
            if (dis->CtlType == ODT_MENU) {
                draw_custom_menu_item(dis);
                return TRUE;
            }
            if (dis->CtlType == ODT_BUTTON) {
                draw_custom_button(dis);
                return TRUE;
            }
            break;
        }

        case WM_MENUCHAR: {
            LRESULT res = handle_custom_menuchar(wParam, lParam);
            if (res != 0) return res;
            break;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc_edit = (HDC)wParam;
            HWND hwnd_edit = (HWND)lParam;
            if (hwnd_edit == g_edit_w || hwnd_edit == g_edit_h || hwnd_edit == g_edit_prio ||
                hwnd_edit == g_edit_overlay_opacity || hwnd_edit == g_edit_clamp_dist ||
                hwnd_edit == g_edit_cv_w || hwnd_edit == g_edit_cv_h || hwnd_edit == g_edit_preview_ball_speed || hwnd_edit == g_edit_preview_title ||
                hwnd_edit == g_edit_map_skullrot || hwnd_edit == g_edit_dev_curvecolor ||
                hwnd_edit == g_edit_dev_bgcolor || hwnd_edit == g_edit_dev_huerot ||
                hwnd_edit == g_edit_dev_treasurefreq || hwnd_edit == g_edit_dev_partime ||
                get_zr_diff_edit_index(hwnd_edit) >= 0) {
                const ThemeColors *th = get_theme();
                COLORREF bg_col = (g_current_theme == THEME_DARK) ? RGB(36, 40, 48) : RGB(255, 255, 255);
                COLORREF text_col = (g_current_theme == THEME_DARK) ? RGB(225, 230, 240) : RGB(20, 24, 30);
                SetTextColor(hdc_edit, text_col);
                SetBkColor(hdc_edit, bg_col);
                static HBRUSH s_edit_brush_light = NULL;
                static HBRUSH s_edit_brush_dark = NULL;
                if (!s_edit_brush_light) s_edit_brush_light = CreateSolidBrush(RGB(255, 255, 255));
                if (!s_edit_brush_dark)  s_edit_brush_dark  = CreateSolidBrush(RGB(36, 40, 48));
                return (LRESULT)((g_current_theme == THEME_DARK) ? s_edit_brush_dark : s_edit_brush_light);
            }
            break;
        }

        case WM_ENTERMENULOOP:
        case WM_INITMENUPOPUP: {
            if (msg == WM_INITMENUPOPUP) {
                undo_redo_update_menu(hwnd);
            }
            HWND hMenuWnd = NULL;
            while ((hMenuWnd = FindWindowExA(NULL, hMenuWnd, "#32768", NULL)) != NULL) {
                apply_menu_dark_mode_to_hwnd(hMenuWnd);
            }
            break;
        }

        case WM_COMMAND: {
            int wmId = LOWORD(wParam);
            if (wmId >= ID_MENU_ACTION_HISTORY_BASE + 1 && wmId <= ID_MENU_ACTION_HISTORY_BASE + MAX_UNDO_STACK) {
                int target_idx = wmId - ID_MENU_ACTION_HISTORY_BASE;
                undo_jump_to_index(target_idx, hwnd);
                break;
            }
            if (wmId >= ID_MENU_VIEW_VAR_BASE && wmId < ID_MENU_VIEW_VAR_BASE + (MAX_LEVEL_VARIANTS * 2)) {
                char var_ids[MAX_LEVEL_VARIANTS * 2][64];
                int n_vars = zupather_collect_variant_ids(var_ids, MAX_LEVEL_VARIANTS * 2);
                int idx = wmId - ID_MENU_VIEW_VAR_BASE;
                if (idx >= 0 && idx < n_vars) {
                    if (_stricmp(g_active_edit_variant, var_ids[idx]) == 0) {
                        zupather_set_active_edit_variant("");
                    } else {
                        zupather_set_active_edit_variant(var_ids[idx]);
                    }
                    hibernate_hidden_or_paused_media(g_animate_media, false);
                    invalidate_hud_cache();
                    create_main_menu(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
                SetFocus(hwnd);
                break;
            }
            switch (wmId) {
                case ID_MENU_FILE_NEW:
                case ID_MENU_CANVAS_NEW:
                    show_new_canvas_dialog(hwnd);
                    break;

                case ID_MENU_FILE_OPEN:
                case ID_MENU_CANVAS_OPEN:
                    show_open_canvas_dialog(hwnd);
                    break;

                case ID_MENU_FILE_SAVE:
                case ID_MENU_CANVAS_SAVE:
                    show_save_canvas_dialog(hwnd);
                    break;

                case ID_MENU_FILE_CLOSE:
                    if (g_has_canvas && confirm_discard_unsaved_changes(hwnd, "closing this canvas")) {
                        close_active_canvas_project(hwnd);
                    }
                    break;

                case ID_MENU_EDIT_UNDO:
                    undo_perform(hwnd);
                    break;

                case ID_MENU_EDIT_REDO:
                    undo_redo_perform(hwnd);
                    break;

                case ID_BTN_MANAGE_LAYOUT:
                case ID_MENU_FILE_MANAGE_LAYOUT:
                    show_themed_notice_dialog(
                        hwnd,
                        "Layout Editor - Feature Disabled",
                        "Layout Editor Feature Not Ready",
                        "The visual Layout Editor is temporarily disabled because it is currently under development and not yet stable.\n\n"
                        "In the meantime, you can customize the UI layout manually by editing the 'properties\\layout.xml' file in your Zuma Deluxe folder.",
                        580, 270);
                    break;

                case ID_BTN_MANAGE_MAPS:
                case ID_MENU_FILE_MANAGE_LEVELS:
                    show_manage_levels_dialog(hwnd);
                    break;

                case ID_MENU_FILE_SPLASH:
                    show_splash_screen_dialog(hwnd);
                    break;

                case ID_MENU_SET_ZUMA_FOLDER:
                    handle_set_zuma_folder(hwnd);
                    break;

                case ID_MENU_CANVAS_CHANGE_IMG:
                    prompt_change_background_image(hwnd);
                    break;

                case ID_MENU_CANVAS_REMOVE_IMG:
                    if (g_has_bg_image) {
                        undo_ensure_baseline();
                        image_free(&g_canvas_img);
                        g_has_bg_image = false;
                        undo_snapshot_capture("Remove Background");
                        update_status_bar();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;

                case ID_MENU_CANVAS_MODE:
                case ID_BTN_CANVAS: {
                    toggle_canvas_mode(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_ELEMENT:
                case ID_BTN_ELEMENT: {
                    toggle_element_mode(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_SET_FROG:
                case ID_BTN_FROG: {
                    if (!g_has_canvas) {
                        show_new_canvas_dialog(hwnd);
                        break;
                    }
                    if (g_mode_canvas) {
                        g_mode_canvas = false;
                        if (g_btn_canvas) InvalidateRect(g_btn_canvas, NULL, TRUE);
                        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
                        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
                    }
                    if (!g_mode_element) {
                        g_mode_element = true;
                        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                        g_hud_element_guide_scroll_y = 0;
                        g_hud_element_tools_scroll_y = 0;
                        if (g_btn_element) InvalidateRect(g_btn_element, NULL, TRUE);
                    }
                    if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                    if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                    hide_all_zr_diff_edits();
                    if (g_placing_coin) {
                        g_placing_coin = false;
                        if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                    }
                    if (g_mode_curve) {
                        g_mode_curve = false;
                        if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
                    }
                    if (g_mode_overlay) {
                        g_mode_overlay = false;
                        g_hud_overlay_guide_scroll_y = 0;
                        g_hud_overlay_tools_scroll_y = 0;
                    }
                    if (g_placing_cutout) {
                        g_placing_cutout = false;
                        free_pending_cutout();
                    }
                    if (g_placing_sprite) {
                        g_placing_sprite = false;
                        free_pending_sprite();
                    }
                    if (g_placing_bgalpha) {
                        g_placing_bgalpha = false;
                        g_placing_bgalpha_vector = false;
                        free_pending_bgalpha();
                    }
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    load_frog_sprite();
                    g_placing_frog = !g_placing_frog;
                    if (g_placing_frog) {
                        g_frog_hovered = false;
                        POINT pt;
                        GetCursorPos(&pt);
                        ScreenToClient(hwnd, &pt);
                        g_mouse_screen_x = pt.x;
                        g_mouse_screen_y = pt.y;
                    }
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_MODE, g_mode_canvas ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_ELEMENT, g_mode_element ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_CURVE, g_mode_curve ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_OVERLAY, g_mode_overlay ? MF_CHECKED : MF_UNCHECKED);
                    }
                    if (g_btn_frog) RedrawWindow(g_btn_frog, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
                    refresh_toolbar_buttons();
                    InvalidateRect(hwnd, NULL, FALSE);
                    UpdateWindow(hwnd);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_ADD_COIN:
                case ID_BTN_COIN: {
                    if (!g_has_canvas) {
                        show_new_canvas_dialog(hwnd);
                        break;
                    }
                    if (g_mode_canvas) {
                        g_mode_canvas = false;
                        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
                        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
                    }
                    if (!g_mode_element) {
                        g_mode_element = true;
                        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                        g_hud_element_guide_scroll_y = 0;
                        g_hud_element_tools_scroll_y = 0;
                        if (g_btn_element) InvalidateRect(g_btn_element, NULL, TRUE);
                    }
                    if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                    if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                    hide_all_zr_diff_edits();
                    if (g_placing_frog) {
                        g_placing_frog = false;
                        if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                    }
                    if (g_mode_curve) {
                        g_mode_curve = false;
                    }
                    if (g_mode_overlay) {
                        g_mode_overlay = false;
                        g_hud_overlay_guide_scroll_y = 0;
                        g_hud_overlay_tools_scroll_y = 0;
                    }
                    if (g_placing_cutout) {
                        g_placing_cutout = false;
                        free_pending_cutout();
                    }
                    if (g_placing_sprite) {
                        g_placing_sprite = false;
                        free_pending_sprite();
                    }
                    if (g_placing_bgalpha) {
                        g_placing_bgalpha = false;
                        g_placing_bgalpha_vector = false;
                        free_pending_bgalpha();
                    }
                    load_coin_sprite();
                    if (g_placing_coin) {
                        bool was_picked = g_picked_up_coin;
                        g_picked_up_coin = false;
                        g_placing_coin = false;
                        if (was_picked) {
                            undo_snapshot_capture("Delete Coin");
                        }
                    } else {
                        g_placing_coin = true;
                        g_picked_up_coin = false;
                        g_hovered_coin_idx = -1;
                        POINT pt;
                        GetCursorPos(&pt);
                        ScreenToClient(hwnd, &pt);
                        g_mouse_screen_x = pt.x;
                        g_mouse_screen_y = pt.y;
                    }
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_MODE, g_mode_canvas ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_ELEMENT, g_mode_element ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_CURVE, g_mode_curve ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_OVERLAY, g_mode_overlay ? MF_CHECKED : MF_UNCHECKED);
                    }
                    if (g_btn_coin) RedrawWindow(g_btn_coin, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE);
                    refresh_toolbar_buttons();
                    InvalidateRect(hwnd, NULL, FALSE);
                    UpdateWindow(hwnd);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_CURVE:
                case ID_BTN_CURVE: {
                    if (!g_has_canvas) {
                        show_new_canvas_dialog(hwnd);
                        break;
                    }
                    if (g_mode_canvas) {
                        g_mode_canvas = false;
                        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
                        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
                    }
                    if (g_mode_element) {
                        g_mode_element = false;
                        g_placing_frog = false;
                        g_placing_coin = false;
                    }
                    if (g_placing_frog) {
                        g_placing_frog = false;
                        if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                    }
                    if (g_placing_coin) {
                        g_placing_coin = false;
                        if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                    }
                    if (g_mode_overlay) {
                        g_mode_overlay = false;
                        g_placing_cutout = false;
                        g_placing_sprite = false;
                        g_placing_bgalpha = false;
                        g_placing_bgalpha_vector = false;
                        free_pending_cutout();
                        free_pending_sprite();
                        free_pending_bgalpha();
                    }
                    if (g_placing_cutout) {
                        g_placing_cutout = false;
                    }
                    if (g_placing_sprite) {
                        g_placing_sprite = false;
                    }
                    g_mode_curve = !g_mode_curve;
                    if (g_mode_curve) {
                        g_frog_hovered = false;
                        g_hovered_coin_idx = -1;
                        g_hovered_cutout_idx = -1;
                        g_hovered_sprite_idx = -1;
                        g_hovered_bgalpha_idx = -1;
                        if (g_path_count == 0) {
                            g_path_count = 1;
                            g_active_path_idx = 0;
                            char name[64];
                            snprintf(name, sizeof(name), "%.60s", g_canvas_name[0] ? g_canvas_name : "curve");
                            bezier_path_init(&g_paths[0], name);
                        } else if (g_active_path_idx < 0) {
                            g_active_path_idx = 0;
                        }
                    } else {
                        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                        if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                        hide_all_zr_diff_edits();
                    }
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_MODE, g_mode_canvas ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_ELEMENT, g_mode_element ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_CURVE, g_mode_curve ? MF_CHECKED : MF_UNCHECKED);
                        CheckMenuItem(hmenu, ID_MENU_CANVAS_OVERLAY, g_mode_overlay ? MF_CHECKED : MF_UNCHECKED);
                    }
                    refresh_toolbar_buttons();
                    sync_level_preview_state();
                    InvalidateRect(hwnd, NULL, FALSE);
                    UpdateWindow(hwnd);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_LEVEL_PREVIEW:
                case ID_MENU_VIEW_ROLLING_BALLS: {
                    toggle_level_preview(hwnd);
                    invalidate_hud_cache();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_OVERLAY:
                case ID_BTN_OVERLAY: {
                    toggle_overlay_mode(hwnd);
                    break;
                }

                case ID_OVERLAY_ADD_BGALPHA: {
                    trigger_add_bgalpha(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_ADD_CUTOUT:
                case ID_BTN_CUTOUT: {
                    trigger_add_cutout(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_ADD_SPRITE:
                case ID_BTN_SPRITE: {
                    trigger_add_sprite(hwnd);
                    break;
                }

                case ID_OVERLAY_SET_VARIABLE: {
                    toggle_overlay_variable_mode(hwnd);
                    break;
                }

                case ID_OVERLAY_REPLACE_IMAGE: {
                    trigger_replace_selected_overlay_image(hwnd);
                    break;
                }

                case ID_MENU_CANVAS_MANAGE_VARIANTS: {
                    show_manage_variants_dialog(hwnd);
                    create_main_menu(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    break;
                }

                case ID_MENU_SELECT_ALL: {
                    handle_select_all(hwnd);
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_INVERT_SEL: {
                    handle_invert_selection(hwnd);
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_DESELECT_ALL: {
                    handle_deselect_all(hwnd);
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_CURVE_IMPORT_SVG: {
                    handle_import_path(hwnd);
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_CURVE_EXPORT_SVG: {
                    handle_export_path(hwnd);
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_100:
                    if (g_has_canvas) {
                        g_zoom = 1.0f;
                        update_status_bar();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    SetFocus(hwnd);
                    break;

                case ID_MENU_VIEW_RESET:
                    if (g_has_canvas) {
                        g_pan_x = 0.0f;
                        g_pan_y = 0.0f;
                        update_status_bar();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    SetFocus(hwnd);
                    break;

                case ID_MENU_VIEW_ZOOMIN: {
                    if (g_has_canvas) {
                        float new_zoom = g_zoom * 1.25f;
                        if (new_zoom <= 8.0f) {
                            g_zoom = new_zoom;
                            update_status_bar();
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_ZOOMOUT: {
                    if (g_has_canvas) {
                        float new_zoom = g_zoom / 1.25f;
                        if (new_zoom >= 0.25f) {
                            g_zoom = new_zoom;
                            update_status_bar();
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_FIT:
                    zoom_to_fit(hwnd);
                    SetFocus(hwnd);
                    break;

                case ID_MENU_VIEW_GRID: {
                    g_show_grid = !g_show_grid;
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_GRID, g_show_grid ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_3D_BALLS: {
                    g_3d_rolling_balls = !g_3d_rolling_balls;
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_3D_BALLS, g_3d_rolling_balls ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_COLORBLIND: {
                    if (!g_colorblind_mode) {
                        if (!show_colorblind_warning_dialog(hwnd)) {
                            break;
                        }
                    }
                    g_colorblind_mode = !g_colorblind_mode;
                    if (g_colorblind_mode) load_colorblind_symbols();
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_COLORBLIND, g_colorblind_mode ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_ANIMATE_MEDIA: {
                    g_animate_media = !g_animate_media;
                    if (!g_animate_media) hibernate_hidden_or_paused_media(false, true);
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_ANIMATE_MEDIA, g_animate_media ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_CURVE: {
                    g_show_curve = !g_show_curve;
                    if (!g_show_curve) zupather_deselect_hidden_objects();
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_CURVE, g_show_curve ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_SKULL: {
                    g_show_skull = !g_show_skull;
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_SKULL, g_show_skull ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_FROG: {
                    g_show_frog = !g_show_frog;
                    if (!g_show_frog) zupather_deselect_hidden_objects();
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_FROG, g_show_frog ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_COIN: {
                    g_show_coin = !g_show_coin;
                    if (!g_show_coin) zupather_deselect_hidden_objects();
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_COIN, g_show_coin ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_CUTOUT: {
                    g_show_cutout = !g_show_cutout;
                    if (!g_show_cutout) {
                        zupather_deselect_hidden_objects();
                        hibernate_hidden_or_paused_media(g_animate_media, false);
                    }
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_CUTOUT, g_show_cutout ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_SPRITE: {
                    g_show_sprite = !g_show_sprite;
                    if (!g_show_sprite) {
                        zupather_deselect_hidden_objects();
                        hibernate_hidden_or_paused_media(g_animate_media, false);
                    }
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_SPRITE, g_show_sprite ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_BGALPHA: {
                    g_show_bgalpha = !g_show_bgalpha;
                    if (!g_show_bgalpha) {
                        zupather_deselect_hidden_objects();
                        hibernate_hidden_or_paused_media(g_animate_media, false);
                    }
                    save_zuma_config();
                    invalidate_hud_cache();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_BGALPHA, g_show_bgalpha ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_VIEW_VAR_TOGGLE: {
                    zupather_set_active_edit_variant("");
                    zupather_set_all_variants_visible(true);
                    hibernate_hidden_or_paused_media(g_animate_media, false);
                    invalidate_hud_cache();
                    create_main_menu(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    SetFocus(hwnd);
                    break;
                }

                case ID_MENU_THEME_LIGHT:
                    apply_theme_preference(hwnd, THEME_PREF_LIGHT);
                    create_main_menu(hwnd);
                    SetFocus(hwnd);
                    break;

                case ID_MENU_THEME_DARK:
                    apply_theme_preference(hwnd, THEME_PREF_DARK);
                    create_main_menu(hwnd);
                    SetFocus(hwnd);
                    break;

                case ID_MENU_THEME_SYSTEM:
                    apply_theme_preference(hwnd, THEME_PREF_SYSTEM);
                    create_main_menu(hwnd);
                    SetFocus(hwnd);
                    break;

                case ID_MENU_THEME_TOGGLE:
                    apply_theme_preference(hwnd, (g_current_theme == THEME_LIGHT) ? THEME_PREF_DARK : THEME_PREF_LIGHT);
                    create_main_menu(hwnd);
                    SetFocus(hwnd);
                    break;

                case ID_MENU_SETTINGS_PREFERENCES:
                    show_settings_dialog(hwnd);
                    break;

                case ID_MENU_SETTINGS_DIRECT_BLIT: {
                    g_perf_direct_blit = !g_perf_direct_blit;
                    save_zuma_config();
                    invalidate_hud_cache();
                    create_main_menu(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    break;
                }

                case ID_MENU_SETTINGS_HUD_CACHE: {
                    g_perf_hud_cache = !g_perf_hud_cache;
                    save_zuma_config();
                    invalidate_hud_cache();
                    create_main_menu(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    break;
                }

                case ID_MENU_SETTINGS_SMOOTH_SCROLL: {
                    g_perf_smooth_scroll = !g_perf_smooth_scroll;
                    save_zuma_config();
                    create_main_menu(hwnd);
                    break;
                }

                case ID_MENU_HELP_SHORTCUTS:
                    show_keyboard_shortcuts_dialog(hwnd);
                    break;

                case ID_MENU_HELP_CHECK_UPDATES:
                    trigger_update_check(hwnd, true);
                    break;

                case ID_MENU_HELP_AUTO_OFF:
                    g_auto_update_mode = AUTO_UPDATE_OFF;
                    save_zuma_config();
                    create_main_menu(hwnd);
                    break;

                case ID_MENU_HELP_AUTO_ASK:
                    g_auto_update_mode = AUTO_UPDATE_ASK;
                    save_zuma_config();
                    create_main_menu(hwnd);
                    break;

                case ID_MENU_HELP_AUTO_SILENT:
                    g_auto_update_mode = AUTO_UPDATE_SILENT;
                    save_zuma_config();
                    create_main_menu(hwnd);
                    break;

                case ID_MENU_HELP_BUY_COFFEE:
                    ShellExecuteA(hwnd, "open", ZUPATHER_KOFI_URL, NULL, NULL, SW_SHOWNORMAL);
                    break;

                case ID_MENU_HELP_ABOUT:
                    show_about_dialog(hwnd);
                    break;

                case ID_EDIT_CV_W:
                case ID_EDIT_CV_H: {
                    static bool s_in_edit_sync = false;
                    if (HIWORD(wParam) == EN_CHANGE && !s_in_edit_sync && !g_in_canvas_edit_sync && g_has_canvas) {
                        char buf_w[32] = {0};
                        char buf_h[32] = {0};
                        if (g_edit_cv_w) GetWindowTextA(g_edit_cv_w, buf_w, sizeof(buf_w));
                        if (g_edit_cv_h) GetWindowTextA(g_edit_cv_h, buf_h, sizeof(buf_h));
                        int nw = atoi(buf_w);
                        int nh = atoi(buf_h);
                        if (nw >= 64 && nw <= 8192 && nh >= 64 && nh <= 8192) {
                            if (nw != g_canvas_w || nh != g_canvas_h) {
                                s_in_edit_sync = true;
                                g_in_canvas_edit_sync = true;
                                resize_canvas_with_transform(hwnd, nw, nh);
                                g_in_canvas_edit_sync = false;
                                s_in_edit_sync = false;
                            }
                        }
                    }
                    break;
                }

                case ID_BTN_CV_APPLY:
                case ID_BTN_CANVAS_APPLY: {
                    char buf_w[32] = {0};
                    char buf_h[32] = {0};
                    if (g_edit_cv_w) GetWindowTextA(g_edit_cv_w, buf_w, sizeof(buf_w));
                    if (g_edit_cv_h) GetWindowTextA(g_edit_cv_h, buf_h, sizeof(buf_h));
                    int nw = atoi(buf_w);
                    int nh = atoi(buf_h);
                    if (nw > 0 && nh > 0) {
                        undo_ensure_baseline();
                        resize_canvas_with_transform(hwnd, nw, nh);
                        undo_snapshot_capture("Resize Canvas");
                    }
                    SetFocus(hwnd);
                    break;
                }

                case ID_BTN_CV_PRESET_640:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 640, 480);
                    undo_snapshot_capture("Resize Canvas 640x480");
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_PRESET_800:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 800, 600);
                    undo_snapshot_capture("Resize Canvas 800x600");
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_PRESET_1200:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 1200, 675);
                    undo_snapshot_capture("Resize Canvas 1200x675");
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_PRESET_1280:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 1280, 720);
                    undo_snapshot_capture("Resize Canvas 1280x720");
                    SetFocus(hwnd);
                    break;

                case ID_BTN_CV_FIT_ORIG:
                    g_canvas_fit_mode = CANVAS_FIT_ORIGINAL;
                    InvalidateRect(hwnd, NULL, FALSE);
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_FIT_FIT:
                    g_canvas_fit_mode = CANVAS_FIT_FIT;
                    InvalidateRect(hwnd, NULL, FALSE);
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_FIT_FILL:
                    g_canvas_fit_mode = CANVAS_FIT_FILL;
                    InvalidateRect(hwnd, NULL, FALSE);
                    SetFocus(hwnd);
                    break;
                case ID_BTN_CV_FIT_STRETCH:
                    g_canvas_fit_mode = CANVAS_FIT_STRETCH;
                    InvalidateRect(hwnd, NULL, FALSE);
                    SetFocus(hwnd);
                    break;

                case ID_BTN_CV_ALIGN_TL: g_canvas_alignment = CANVAS_ALIGN_TOP_LEFT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_TC: g_canvas_alignment = CANVAS_ALIGN_TOP_CENTER; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_TR: g_canvas_alignment = CANVAS_ALIGN_TOP_RIGHT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_ML: g_canvas_alignment = CANVAS_ALIGN_MID_LEFT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_MC: g_canvas_alignment = CANVAS_ALIGN_CENTER; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_MR: g_canvas_alignment = CANVAS_ALIGN_MID_RIGHT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_BL: g_canvas_alignment = CANVAS_ALIGN_BOTTOM_LEFT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_BC: g_canvas_alignment = CANVAS_ALIGN_BOTTOM_CENTER; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;
                case ID_BTN_CV_ALIGN_BR: g_canvas_alignment = CANVAS_ALIGN_BOTTOM_RIGHT; InvalidateRect(hwnd, NULL, FALSE); SetFocus(hwnd); break;

                case ID_EDIT_PRIO: {
                    if (HIWORD(wParam) == EN_CHANGE && !g_in_prio_update) {
                        char buf[32] = {0};
                        GetWindowTextA(g_edit_prio, buf, sizeof(buf));
                        int val = atoi(buf);
                        if (val < 0) val = 0;
                        if (val > 20) {
                            val = 20;
                            show_edit_warning_popup(
                                hwnd,
                                "Maximum Priority Limit (Max 20)",
                                "ZuPather and ZuCompleluxe v0.7+ support up to 20 priority depth layers (0..20).\nValues above 20 exceed the engine's maximum priority limit and have been clamped to 20.",
                                "Priority values greater than 20",
                                "Integer values from 0 to 20",
                                "Max 20 priority layers supported."
                            );
                        }
                        if (g_mode_overlay) {
                            g_overlay_current_prio = val;
                            g_pending_cutout_pri = val;
                            g_pending_sprite_pri = val;
                            int sel_co = get_active_selected_cutout_idx();
                            int sel_sp = get_active_selected_sprite_idx();
                            if (sel_co >= 0 && sel_co < g_cutout_count) {
                                g_cutouts[sel_co].pri = val;
                            } else if (sel_sp >= 0 && sel_sp < g_sprite_count) {
                                g_sprites[sel_sp].pri = val;
                                sync_sprite_image_names();
                            }
                        } else {
                            g_var_prio_val = (uint8_t)val;
                            g_var_write_prio = true;
                            if (val > 4) { check_first_draw_clamp_warning(hwnd); }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_OVERLAY_OPACITY: {
                    WORD notif = HIWORD(wParam);
                    if (notif == EN_CHANGE && !g_in_opacity_update) {
                        char buf[32] = {0};
                        if (g_edit_overlay_opacity) GetWindowTextA(g_edit_overlay_opacity, buf, sizeof(buf));
                        if (buf[0] != '\0') {
                            int val = atoi(buf);
                            if (val < 0) val = 0;
                            if (val > 100) val = 100;
                            undo_ensure_baseline();
                            apply_selected_overlay_opacity((float)val / 100.0f, false);
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                    } else if (notif == EN_KILLFOCUS && !g_in_opacity_update) {
                        char buf[32] = {0};
                        if (g_edit_overlay_opacity) GetWindowTextA(g_edit_overlay_opacity, buf, sizeof(buf));
                        if (buf[0] != '\0') {
                            int val = atoi(buf);
                            if (val < 0) val = 0;
                            if (val > 100) val = 100;
                            undo_ensure_baseline();
                            apply_selected_overlay_opacity((float)val / 100.0f, true);
                            sync_overlay_opacity_edit_box((float)val / 100.0f);
                        } else {
                            int sel_sp = get_active_selected_sprite_idx();
                            float cur_op = g_placing_sprite ? g_pending_sprite_opacity : ((sel_sp >= 0) ? g_sprites[sel_sp].opacity : 1.0f);
                            sync_overlay_opacity_edit_box(cur_op);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    break;
                }

                case ID_EDIT_CLAMP_DIST: {
                    if (HIWORD(wParam) == EN_CHANGE && !g_in_clamp_dist_update) {
                        char buf[32] = {0};
                        if (g_edit_clamp_dist) GetWindowTextA(g_edit_clamp_dist, buf, sizeof(buf));
                        if (_stricmp(buf, "inf") == 0 || _stricmp(buf, "infinity") == 0) {
                            sync_active_clamp_span_value(1.0f);
                        } else {
                            char *endp = NULL;
                            double d = strtod(buf, &endp);
                            if (endp != buf && d >= 0.0) {
                                if (d < (double)CLAMP_MIN_DIST_PX) d = (double)CLAMP_MIN_DIST_PX;
                                float cv = pixel_spacing_to_clamp((float)d);
                                sync_active_clamp_span_value(cv);
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    } else if (HIWORD(wParam) == EN_KILLFOCUS) {
                        sync_clamp_dist_edit_box();
                        InvalidateRect(hwnd, NULL, FALSE);
                        check_first_draw_clamp_warning(hwnd);
                    }
                    break;
                }

                case ID_EDIT_PREVIEW_BALL_SPEED: {
                    if (HIWORD(wParam) == EN_CHANGE && !g_in_preview_ball_speed_update && g_has_canvas) {
                        char buf[32] = {0};
                        if (g_edit_preview_ball_speed) GetWindowTextA(g_edit_preview_ball_speed, buf, sizeof(buf));
                        char *endp = NULL;
                        double v = strtod(buf, &endp);
                        if (endp != buf && isfinite(v)) {
                            if (v < 0.0) v = 0.0;
                            if (v > 100.0) v = 100.0;
                            g_preview_ball_speed = (float)v;
                            invalidate_hud_cache();
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                    } else if (HIWORD(wParam) == EN_KILLFOCUS) {
                        sync_preview_ball_speed_edit_box();
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    break;
                }

                case ID_EDIT_PREVIEW_TITLE: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        static bool s_in_title_sync = false;
                        if (!s_in_title_sync && g_edit_preview_title) {
                            s_in_title_sync = true;
                            char buf[256] = {0};
                            GetWindowTextA(g_edit_preview_title, buf, sizeof(buf));
                            zupather_set_active_variant_dispname(buf);
                            s_in_title_sync = false;
                        }
                    }
                    break;
                }

                case ID_EDIT_MAP_SKULLROT: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_map_skullrot) GetWindowTextA(g_edit_map_skullrot, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_SKULLROT, true, NULL, (float)atof(buf), 0, false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_DEV_CURVECOLOR: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_dev_curvecolor) GetWindowTextA(g_edit_dev_curvecolor, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_CURVECOLOR, true, buf, 0.0f, 0, false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_DEV_BGCOLOR: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_dev_bgcolor) GetWindowTextA(g_edit_dev_bgcolor, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_BGCOLOR, true, buf, 0.0f, 0, false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_DEV_HUEROT: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_dev_huerot) GetWindowTextA(g_edit_dev_huerot, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_HUEROT, true, NULL, (float)atof(buf), 0, false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_DEV_TREASUREFREQ: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_dev_treasurefreq) GetWindowTextA(g_edit_dev_treasurefreq, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_TREASUREFRQ, true, NULL, 0.0f, atoi(buf), false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_EDIT_DEV_PARTIME: {
                    if (HIWORD(wParam) == EN_CHANGE && g_has_canvas && !g_in_map_attr_sync) {
                        char buf[32] = {0};
                        if (g_edit_dev_partime) GetWindowTextA(g_edit_dev_partime, buf, sizeof(buf));
                        zupather_set_active_variant_attr(EVF_PARTIME, true, NULL, 0.0f, atoi(buf), false);
                        invalidate_hud_cache();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    break;
                }

                case ID_MENU_CANVAS_640_480:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 640, 480);
                    undo_snapshot_capture("Resize Canvas 640x480");
                    SetFocus(hwnd);
                    break;

                case ID_MENU_CANVAS_800_600:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 800, 600);
                    undo_snapshot_capture("Resize Canvas 800x600");
                    SetFocus(hwnd);
                    break;

                case ID_MENU_CANVAS_1200_675:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 1200, 675);
                    undo_snapshot_capture("Resize Canvas 1200x675");
                    SetFocus(hwnd);
                    break;

                case ID_MENU_CANVAS_1280_720:
                    undo_ensure_baseline();
                    resize_canvas_with_transform(hwnd, 1280, 720);
                    undo_snapshot_capture("Resize Canvas 1280x720");
                    SetFocus(hwnd);
                    break;

                case ID_MENU_CANVAS_CUSTOM:
                    SetFocus(g_edit_w);
                    SendMessage(g_edit_w, EM_SETSEL, 0, -1);
                    break;

                case ID_MENU_FILE_EXIT:
                    SendMessageA(hwnd, WM_CLOSE, 0, 0);
                    break;

                default: {
                    int cmd_id = LOWORD(wParam);
                    if (cmd_id >= ID_EDIT_ZR_DIFF_BASE &&
                        cmd_id < ID_EDIT_ZR_DIFF_BASE + CLAY_CURVE_DIFF_ROW_COUNT) {
                        int idx = cmd_id - ID_EDIT_ZR_DIFF_BASE;
                        WORD notif = HIWORD(wParam);
                        if (notif == EN_CHANGE && !g_in_zr_diff_edit_update && g_has_canvas) {
                            char buf[32] = {0};
                            if (g_edit_zr_diff[idx]) GetWindowTextA(g_edit_zr_diff[idx], buf, sizeof(buf));
                            if (set_zr_diff_field_from_text(idx, buf, false)) {
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                            }
                        } else if (notif == EN_KILLFOCUS && !g_in_zr_diff_edit_update && g_has_canvas) {
                            char buf[32] = {0};
                            if (g_edit_zr_diff[idx]) GetWindowTextA(g_edit_zr_diff[idx], buf, sizeof(buf));
                            set_zr_diff_field_from_text(idx, buf, true);
                            sync_zr_diff_edit_box(idx);
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                    }
                    break;
                }
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int fwKeys = GET_KEYSTATE_WPARAM(wParam);
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);

            /* Allow Wheel / Shift+Wheel / Ctrl+Wheel over ZR Diff, Canvas Size, and Map Attribute value boxes before canvas zoom */
            if (g_mode_curve && g_has_canvas && !g_hud_mode_collapsed && g_curve_submode == CURVE_SUBMODE_DIFF) {
                POINT pt_hud;
                pt_hud.x = GET_X_LPARAM(lParam);
                pt_hud.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt_hud);

                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int w_h = get_workspace_height(hwnd);
                RECT rc_tr;
                get_top_right_hud_rect(c_w, w_h, &rc_tr);
                if (pt_hud.x >= rc_tr.left && pt_hud.x <= rc_tr.right &&
                    pt_hud.y >= rc_tr.top && pt_hud.y <= rc_tr.bottom) {
                    int rel_x = pt_hud.x - rc_tr.left;
                    int rel_y = pt_hud.y - rc_tr.top;
                    int content_y = rel_y + g_hud_attr_scroll_y;
                    ZupatherClayCurveDiffLayout diff_clay;
                    if (get_curve_diff_clay_layout(&diff_clay)) {
                        POINT pt_c = { rel_x, content_y };
                        bool *zr_en_ptr = NULL;
                        const ZrCurveParams *zr = get_active_zr_params(&zr_en_ptr, NULL);
                        for (int ridx = 0; ridx < CLAY_CURVE_DIFF_ROW_COUNT; ++ridx) {
                            if (PtInRect(&diff_clay.rc_row_val[ridx], pt_c)) {
                                if (ridx == 13 && zr && zr->skull_rotation < 0) {
                                    break; /* Auto mode: let wheel scroll panel normally */
                                }
                                if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                    step_zr_diff_field(ridx, (zDelta > 0 ? 1 : -1), (fwKeys & MK_SHIFT) != 0);
                                    sync_zr_diff_edit_box(ridx);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    update_status_bar();
                                }
                                return 0;
                            }
                        }
                    }
                }
            } else if (g_mode_canvas && g_has_canvas && !g_hud_canvas_collapsed) {
                POINT pt_hud;
                pt_hud.x = GET_X_LPARAM(lParam);
                pt_hud.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt_hud);

                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int w_h = get_workspace_height(hwnd);
                RECT rc_cv;
                get_top_right_canvas_hud_rect(c_w, w_h, &rc_cv);
                if (pt_hud.x >= rc_cv.left && pt_hud.x <= rc_cv.right &&
                    pt_hud.y >= rc_cv.top + 23 && pt_hud.y <= rc_cv.bottom) {
                    int rel_x = pt_hud.x - rc_cv.left;
                    int rel_y = pt_hud.y - rc_cv.top;
                    int tr_w = rc_cv.right - rc_cv.left;
                    int cv_off = CANVAS_HUD_TOOLS_TOP_Y - 26;
                    int csy = -g_hud_canvas_tools_scroll_y + cv_off;
                    int set_x0 = tr_w - 82;
                    int box_w = (set_x0 - 8 - 6 - 16) / 2;
                    RECT rc_w_box = { 8, 46 + csy, 8 + box_w, 70 + csy };
                    RECT rc_h_box = { 8 + box_w + 16, 46 + csy, 8 + box_w * 2 + 16, 70 + csy };
                    POINT pt_rel = { rel_x, rel_y };
                    if (PtInRect(&rc_w_box, pt_rel) || PtInRect(&rc_h_box, pt_rel)) {
                        step_canvas_dim_wheel(hwnd, PtInRect(&rc_h_box, pt_rel) != FALSE,
                                              zDelta > 0 ? 1 : -1, (fwKeys & MK_SHIFT) != 0, (fwKeys & MK_CONTROL) != 0);
                        return 0;
                    }
                }
            } else if (!g_mode_canvas && !g_mode_element && !g_mode_curve && !g_mode_overlay &&
                       g_has_canvas && !g_hud_preview_info_collapsed) {
                POINT pt_hud;
                pt_hud.x = GET_X_LPARAM(lParam);
                pt_hud.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt_hud);

                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int w_h = get_workspace_height(hwnd);
                RECT rc_pv;
                get_top_right_preview_hud_rect(c_w, w_h, &rc_pv);
                if (pt_hud.x >= rc_pv.left && pt_hud.x <= rc_pv.right &&
                    pt_hud.y >= rc_pv.top + 23 && pt_hud.y <= rc_pv.bottom) {
                    int rel_x = pt_hud.x - rc_pv.left;
                    int rel_y = pt_hud.y - rc_pv.top;
                    int tr_w = rc_pv.right - rc_pv.left;
                    int content_y = rel_y + g_hud_preview_info_scroll_y;
                    int box_y, skull_y, space_y, sep3_y, sum_y, sep4_y, dev_y, dev_items[8];
                    get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);

                    int fid = 0;
                    if (rel_x >= 6 && rel_x <= tr_w - 6 &&
                        content_y >= MAP_ATTR_BALLSPEED_Y - 2 && content_y <= MAP_ATTR_BALLSPEED_Y + 24) {
                        fid = ID_EDIT_PREVIEW_BALL_SPEED;
                    } else if (g_map_has_skullrot && rel_x >= tr_w - 72 && rel_x <= tr_w - 6 &&
                               content_y >= skull_y && content_y <= skull_y + 22) {
                        fid = ID_EDIT_MAP_SKULLROT;
                    } else if (g_dev_has_curvecolor && rel_x >= tr_w - 84 && rel_x <= tr_w - 6 &&
                               content_y >= dev_items[2] && content_y <= dev_items[2] + 22) {
                        fid = ID_EDIT_DEV_CURVECOLOR;
                    } else if (g_dev_has_bgcolor && rel_x >= tr_w - 84 && rel_x <= tr_w - 6 &&
                               content_y >= dev_items[3] && content_y <= dev_items[3] + 22) {
                        fid = ID_EDIT_DEV_BGCOLOR;
                    } else if (g_dev_has_huerot && rel_x >= tr_w - 72 && rel_x <= tr_w - 6 &&
                               content_y >= dev_items[5] && content_y <= dev_items[5] + 22) {
                        fid = ID_EDIT_DEV_HUEROT;
                    } else if (g_dev_has_treasurefreq && rel_x >= tr_w - 72 && rel_x <= tr_w - 6 &&
                               content_y >= dev_items[6] && content_y <= dev_items[6] + 22) {
                        fid = ID_EDIT_DEV_TREASUREFREQ;
                    } else if (g_dev_has_partime && rel_x >= tr_w - 72 && rel_x <= tr_w - 6 &&
                               content_y >= dev_items[7] && content_y <= dev_items[7] + 22) {
                        fid = ID_EDIT_DEV_PARTIME;
                    }
                    if (fid != 0 && step_map_attr_field_wheel(fid, zDelta > 0 ? 1 : -1,
                                                              (fwKeys & MK_SHIFT) != 0, (fwKeys & MK_CONTROL) != 0)) {
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
            }

            /* Intercept scroll wheel over Top-Right and Top-Left HUD panels */
            if (g_mode_curve && g_has_canvas && !(fwKeys & MK_CONTROL)) {
                POINT pt_hud;
                pt_hud.x = GET_X_LPARAM(lParam);
                pt_hud.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt_hud);

                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int w_h = get_workspace_height(hwnd);
                RECT rc_tr, rc_tl;
                get_top_right_hud_rect(c_w, w_h, &rc_tr);
                get_top_left_hud_rect(w_h, &rc_tl);

                if (pt_hud.x >= rc_tr.left && pt_hud.x <= rc_tr.right &&
                    pt_hud.y >= rc_tr.top && pt_hud.y <= rc_tr.bottom) {
                    int max_s = get_attr_hud_max_scroll(w_h);
                    if (max_s > 0) {
                        g_hud_attr_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_attr_scroll_y < 0) g_hud_attr_scroll_y = 0;
                        if (g_hud_attr_scroll_y > max_s) g_hud_attr_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                } else if (pt_hud.x >= rc_tl.left && pt_hud.x <= rc_tl.right &&
                           pt_hud.y >= rc_tl.top && pt_hud.y <= rc_tl.bottom) {
                    int max_s = get_guide_hud_max_scroll(w_h);
                    if (max_s > 0) {
                        g_hud_guide_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_guide_scroll_y < 0) g_hud_guide_scroll_y = 0;
                        if (g_hud_guide_scroll_y > max_s) g_hud_guide_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
            } else if (g_mode_overlay && g_has_canvas && !(fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                int w_h = get_workspace_height(hwnd);
                RECT rc_guide;
                get_top_left_overlay_guide_hud_rect(w_h, &rc_guide);
                if (pt.x >= rc_guide.left && pt.x <= rc_guide.right &&
                    pt.y >= rc_guide.top && pt.y <= rc_guide.bottom) {
                    int max_s = get_overlay_guide_hud_max_scroll(w_h);
                    if (max_s > 0) {
                        g_hud_overlay_guide_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_overlay_guide_scroll_y < 0) g_hud_overlay_guide_scroll_y = 0;
                        if (g_hud_overlay_guide_scroll_y > max_s) g_hud_overlay_guide_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                RECT rc_ov;
                get_top_right_overlay_hud_rect(c_w, w_h, &rc_ov);
                if (pt.x >= rc_ov.left && pt.x <= rc_ov.right &&
                    pt.y >= rc_ov.top && pt.y <= rc_ov.bottom) {
                    if (!g_hud_overlay_collapsed) {
                        int rel_x = pt.x - rc_ov.left;
                        int content_y = (pt.y - rc_ov.top) + g_hud_overlay_tools_scroll_y;
                        POINT pt_c = { rel_x, content_y };
                        ZupatherClayOverlayToolsLayout ov_clay;
                        get_overlay_tools_clay_layout(w_h, &ov_clay);

                        int sel_ba = get_active_selected_bgalpha_idx();
                        int sel_co = get_active_selected_cutout_idx();
                        int sel_sp = get_active_selected_sprite_idx();
                        bool has_co = (sel_co >= 0 && sel_co < g_cutout_count) || g_placing_cutout;
                        bool has_sp = (sel_sp >= 0 && sel_sp < g_sprite_count) || g_placing_sprite;

                        if (ov_clay.rc_vx_box.right > ov_clay.rc_vx_box.left && PtInRect(&ov_clay.rc_vx_box, pt_c) &&
                            sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                            LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                            undo_ensure_baseline();
                            ba->vx += (zDelta > 0 ? 1 : -1);
                            if (ba->vx < -99) ba->vx = -99;
                            if (ba->vx > 99) ba->vx = 99;
                            if (g_placing_bgalpha_vector) g_bgalpha_pending_vx = ba->vx;
                            undo_snapshot_capture("Adjust BgAlpha Velocity");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_vy_box.right > ov_clay.rc_vy_box.left && PtInRect(&ov_clay.rc_vy_box, pt_c) &&
                                   sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                            LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                            undo_ensure_baseline();
                            ba->vy += (zDelta > 0 ? 1 : -1);
                            if (ba->vy < -99) ba->vy = -99;
                            if (ba->vy > 99) ba->vy = 99;
                            if (g_placing_bgalpha_vector) g_bgalpha_pending_vy = ba->vy;
                            undo_snapshot_capture("Adjust BgAlpha Velocity");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_prio_edit.right > ov_clay.rc_prio_edit.left && PtInRect(&ov_clay.rc_prio_edit, pt_c) &&
                                   (sel_co >= 0 || sel_sp >= 0)) {
                            undo_ensure_baseline();
                            if (zDelta > 0) {
                                if (g_overlay_current_prio < 20) g_overlay_current_prio++;
                            } else if (g_overlay_current_prio > 0) {
                                g_overlay_current_prio--;
                            }
                            g_pending_cutout_pri = g_overlay_current_prio;
                            g_pending_sprite_pri = g_overlay_current_prio;
                            if (sel_co >= 0 && sel_co < g_cutout_count) {
                                g_cutouts[sel_co].pri = g_overlay_current_prio;
                            } else if (sel_sp >= 0 && sel_sp < g_sprite_count) {
                                g_sprites[sel_sp].pri = g_overlay_current_prio;
                                sync_sprite_image_names();
                            }
                            if (g_edit_prio) {
                                char buf[16];
                                snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                                g_in_prio_update = true;
                                SetWindowTextA(g_edit_prio, buf);
                                g_in_prio_update = false;
                            }
                            undo_snapshot_capture("Adjust Overlay Priority");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_blend_btn.right > ov_clay.rc_blend_btn.left && PtInRect(&ov_clay.rc_blend_btn, pt_c) &&
                                   (has_sp || has_co)) {
                            undo_ensure_baseline();
                            int cur = 0;
                            if (g_placing_sprite) cur = g_pending_sprite_blend_mode;
                            else if (g_placing_cutout) cur = g_pending_cutout_blend_mode;
                            else if (has_sp) cur = g_sprites[sel_sp].blend_mode;
                            else if (has_co) cur = g_cutouts[sel_co].blend_mode;

                            int next = (zDelta > 0) ? ((cur + 1) % BLEND_MODE_COUNT) : ((cur + BLEND_MODE_COUNT - 1) % BLEND_MODE_COUNT);
                            if (g_placing_sprite) {
                                g_pending_sprite_blend_mode = next;
                            } else if (g_placing_cutout) {
                                g_pending_cutout_blend_mode = next;
                            } else if (has_sp) {
                                g_sprites[sel_sp].blend_mode = next;
                                undo_snapshot_capture("Adjust Sprite Blend Mode");
                            } else {
                                g_cutouts[sel_co].blend_mode = next;
                                undo_snapshot_capture("Adjust Cutout Blend Mode");
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_opacity_slider.right > ov_clay.rc_opacity_slider.left && has_sp &&
                                   content_y >= ov_clay.rc_opacity_slider.top && content_y <= ov_clay.rc_opacity_slider.bottom &&
                                   rel_x >= ov_clay.rc_opacity_slider.left && rel_x <= ov_clay.rc_opacity_val.right) {
                            float cur_op = g_placing_sprite ? g_pending_sprite_opacity : g_sprites[sel_sp].opacity;
                            float step = (fwKeys & MK_SHIFT) ? 0.01f : 0.05f;
                            float next_op = cur_op + ((zDelta > 0) ? step : -step);
                            if (next_op < 0.0f) next_op = 0.0f;
                            if (next_op > 1.0f) next_op = 1.0f;
                            next_op = roundf(next_op * 100.0f) / 100.0f;
                            apply_selected_overlay_opacity(next_op, true);
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        }
                    }
                    int max_s = get_overlay_tools_hud_max_scroll(w_h);
                    if (max_s > 0) {
                        g_hud_overlay_tools_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_overlay_tools_scroll_y < 0) g_hud_overlay_tools_scroll_y = 0;
                        if (g_hud_overlay_tools_scroll_y > max_s) g_hud_overlay_tools_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                } else if (g_adjusting_overlay_priority && pt.y >= TOOLBAR_HEIGHT) {
                    if (zDelta > 0) {
                        if (g_pending_overlay_priority < 20) g_pending_overlay_priority++;
                    } else {
                        if (g_pending_overlay_priority > 0) g_pending_overlay_priority--;
                    }
                    g_overlay_current_prio = g_pending_overlay_priority;
                    if (g_editing_prio_type == 0 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_cutout_count) {
                        g_cutouts[g_editing_prio_idx].pri = g_pending_overlay_priority;
                    } else if (g_editing_prio_type == 1 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_sprite_count) {
                        g_sprites[g_editing_prio_idx].pri = g_pending_overlay_priority;
                    }
                    if (g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%d", g_pending_overlay_priority);
                        g_in_prio_update = true;
                        SetWindowTextA(g_edit_prio, buf);
                        g_in_prio_update = false;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else if (!g_placing_bgalpha && pt.y >= TOOLBAR_HEIGHT) {
                    if (zDelta > 0) {
                        if (g_overlay_current_prio < 20) g_overlay_current_prio++;
                    } else {
                        if (g_overlay_current_prio > 0) g_overlay_current_prio--;
                    }
                    g_pending_cutout_pri = g_overlay_current_prio;
                    g_pending_sprite_pri = g_overlay_current_prio;
                    if (g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                        g_in_prio_update = true;
                        SetWindowTextA(g_edit_prio, buf);
                        g_in_prio_update = false;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            } else if (g_mode_element && g_has_canvas && !(fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                int work_h = get_workspace_height(hwnd);
                RECT rc_guide;
                get_top_left_element_guide_hud_rect(work_h, &rc_guide);
                if (pt.x >= rc_guide.left && pt.x <= rc_guide.right &&
                    pt.y >= rc_guide.top && pt.y <= rc_guide.bottom) {
                    int max_s = get_element_guide_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_element_guide_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_element_guide_scroll_y < 0) g_hud_element_guide_scroll_y = 0;
                        if (g_hud_element_guide_scroll_y > max_s) g_hud_element_guide_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                RECT rc_el;
                get_top_right_element_hud_rect(c_w, work_h, &rc_el);
                if (pt.x >= rc_el.left && pt.x <= rc_el.right &&
                    pt.y >= rc_el.top && pt.y <= rc_el.bottom) {
                    int max_s = get_element_tools_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_element_tools_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_element_tools_scroll_y < 0) g_hud_element_tools_scroll_y = 0;
                        if (g_hud_element_tools_scroll_y > max_s) g_hud_element_tools_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
            } else if (g_mode_canvas && g_has_canvas && !(fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                int work_h = get_workspace_height(hwnd);
                RECT rc_guide;
                get_top_left_canvas_guide_hud_rect(work_h, &rc_guide);
                if (pt.x >= rc_guide.left && pt.x <= rc_guide.right &&
                    pt.y >= rc_guide.top && pt.y <= rc_guide.bottom) {
                    int max_s = get_canvas_guide_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_canvas_guide_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_canvas_guide_scroll_y < 0) g_hud_canvas_guide_scroll_y = 0;
                        if (g_hud_canvas_guide_scroll_y > max_s) g_hud_canvas_guide_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                RECT rc_cv;
                get_top_right_canvas_hud_rect(c_w, work_h, &rc_cv);
                if (pt.x >= rc_cv.left && pt.x <= rc_cv.right &&
                    pt.y >= rc_cv.top && pt.y <= rc_cv.bottom) {
                    int max_s = get_canvas_tools_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_canvas_tools_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_canvas_tools_scroll_y < 0) g_hud_canvas_tools_scroll_y = 0;
                        if (g_hud_canvas_tools_scroll_y > max_s) g_hud_canvas_tools_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
            } else if (!g_mode_canvas && !g_mode_element && !g_mode_curve && !g_mode_overlay && !(fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                int work_h = get_workspace_height(hwnd);
                RECT rc_guide;
                get_top_left_preview_guide_hud_rect(work_h, &rc_guide);
                if (pt.x >= rc_guide.left && pt.x <= rc_guide.right &&
                    pt.y >= rc_guide.top && pt.y <= rc_guide.bottom) {
                    int max_s = get_preview_guide_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_preview_guide_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_preview_guide_scroll_y < 0) g_hud_preview_guide_scroll_y = 0;
                        if (g_hud_preview_guide_scroll_y > max_s) g_hud_preview_guide_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                RECT rc_pv;
                get_top_right_preview_hud_rect(c_w, work_h, &rc_pv);
                if (pt.x >= rc_pv.left && pt.x <= rc_pv.right &&
                    pt.y >= rc_pv.top && pt.y <= rc_pv.bottom) {
                    int max_s = get_preview_hud_max_scroll(work_h);
                    if (max_s > 0) {
                        g_hud_preview_info_scroll_y -= (zDelta > 0 ? 30 : -30);
                        if (g_hud_preview_info_scroll_y < 0) g_hud_preview_info_scroll_y = 0;
                        if (g_hud_preview_info_scroll_y > max_s) g_hud_preview_info_scroll_y = max_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
            }

            /* In Curve Attribute Modes: scroll wheel anywhere in workspace adjusts active attribute */
            if (g_mode_curve && is_curve_span_brush_submode(g_curve_submode) && !(fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                if (pt.y >= TOOLBAR_HEIGHT) {
                    if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
                        uint8_t nv = g_var_prio_val;
                        if (zDelta > 0) {
                            if (nv < 20) nv++;
                        } else if (nv > 0) {
                            nv--;
                        }
                        sync_active_prio_span_value(nv);
                    } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                        float delta_c = (zDelta > 0) ? 0.05f : -0.05f;
                        float nv = fmaxf(-1.0f, fminf(1.0f, g_var_clamp_val + delta_c));
                        if (fabsf(nv) < 0.02f) nv = 0.0f;
                        sync_active_clamp_span_value(nv);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            if (g_has_canvas && (fwKeys & MK_CONTROL)) {
                POINT pt;
                pt.x = GET_X_LPARAM(lParam);
                pt.y = GET_Y_LPARAM(lParam);
                ScreenToClient(hwnd, &pt);

                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                float before_cx, before_cy;
                screen_to_canvas(client_w, work_h, pt.x, pt.y, &before_cx, &before_cy);

                float old_zoom = g_zoom;
                float zoom_factor = (zDelta > 0) ? 1.15f : (1.0f / 1.15f);
                float new_zoom = old_zoom * zoom_factor;

                if (new_zoom < 0.25f) new_zoom = 0.25f;
                if (new_zoom > 8.0f)  new_zoom = 8.0f;

                float scaled_w = (float)g_canvas_w * new_zoom;
                float scaled_h = (float)g_canvas_h * new_zoom;
                g_pan_x = (float)pt.x - ((float)client_w - scaled_w) * 0.5f - (before_cx * new_zoom);
                g_pan_y = (float)pt.y - (float)TOOLBAR_HEIGHT - ((float)work_h - scaled_h) * 0.5f - (before_cy * new_zoom);
                g_zoom = new_zoom;

                update_status_bar();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        }

        case WM_MBUTTONDOWN: {
            if (g_has_canvas) {
                g_is_panning = true;
                g_last_mouse_pos.x = GET_X_LPARAM(lParam);
                g_last_mouse_pos.y = GET_Y_LPARAM(lParam);
                SetCapture(hwnd);
            }
            return 0;
        }

        case WM_MBUTTONUP: {
            if (g_is_panning) {
                g_is_panning = false;
                ReleaseCapture();
            }
            return 0;
        }

        case WM_SETCURSOR: {
            if (g_mode_curve && g_has_canvas && g_mouse_screen_y >= TOOLBAR_HEIGHT && LOWORD(lParam) == HTCLIENT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_tr, rc_tl;
                get_top_right_hud_rect(client_w, work_h, &rc_tr);
                get_top_left_hud_rect(work_h, &rc_tl);

                if (g_is_dragging_attr_thumb || g_is_dragging_guide_thumb ||
                    g_is_dragging_attr_bg || g_is_dragging_guide_bg) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }

                if (g_mouse_screen_x >= rc_tr.left && g_mouse_screen_x <= rc_tr.right &&
                    g_mouse_screen_y >= rc_tr.top && g_mouse_screen_y <= rc_tr.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_attr_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tr_w = rc_tr.right - rc_tr.left;
                        int rel_x = g_mouse_screen_x - rc_tr.left;
                        int rel_y = g_mouse_screen_y - rc_tr.top;
                        if (rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (g_mouse_screen_x >= rc_tl.left && g_mouse_screen_x <= rc_tl.right &&
                    g_mouse_screen_y >= rc_tl.top && g_mouse_screen_y <= rc_tl.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tl_w = rc_tl.right - rc_tl.left;
                        int rel_x = g_mouse_screen_x - rc_tl.left;
                        int rel_y = g_mouse_screen_y - rc_tl.top;
                        if (rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (is_curve_span_brush_submode(g_curve_submode) && (g_var_hover_active || g_var_dragging)) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                if (g_curve_submode == CURVE_SUBMODE_DIFF) {
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                SetCursor(LoadCursor(NULL, IDC_CROSS));
                return TRUE;
            }
            if ((g_placing_frog || g_placing_coin || g_placing_cutout || g_placing_sprite || g_placing_bgalpha || g_placing_bgalpha_vector) && LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursor(NULL, IDC_CROSS));
                return TRUE;
            }
            if (g_mode_overlay && g_has_canvas && LOWORD(lParam) == HTCLIENT) {
                if (g_is_dragging_ov_guide_thumb || g_is_dragging_ov_guide_bg ||
                    g_is_dragging_ov_tools_thumb || g_is_dragging_ov_tools_bg ||
                    g_is_dragging_opacity_slider) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int w_h = get_workspace_height(hwnd);
                RECT rc_ov, rc_guide;
                get_top_right_overlay_hud_rect(c_w, w_h, &rc_ov);
                get_top_left_overlay_guide_hud_rect(w_h, &rc_guide);

                if (g_mouse_screen_x >= rc_guide.left && g_mouse_screen_x <= rc_guide.right &&
                    g_mouse_screen_y >= rc_guide.top && g_mouse_screen_y <= rc_guide.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_overlay_guide_scroll_geometry(w_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tl_w = rc_guide.right - rc_guide.left;
                        int rel_x = g_mouse_screen_x - rc_guide.left;
                        int rel_y = g_mouse_screen_y - rc_guide.top;
                        if (rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (g_mouse_screen_x >= rc_ov.left && g_mouse_screen_x <= rc_ov.right &&
                    g_mouse_screen_y >= rc_ov.top && g_mouse_screen_y <= rc_ov.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_overlay_tools_scroll_geometry(w_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tr_w = rc_ov.right - rc_ov.left;
                        int rel_x = g_mouse_screen_x - rc_ov.left;
                        int rel_y = g_mouse_screen_y - rc_ov.top;
                        if (rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    int tr_rel_x = g_mouse_screen_x - rc_ov.left;
                    int tr_content_y = (g_mouse_screen_y - rc_ov.top) + g_hud_overlay_tools_scroll_y;
                    if (!g_hud_overlay_collapsed) {
                        POINT pt_c = { tr_rel_x, tr_content_y };
                        ZupatherClayOverlayToolsLayout ov_clay;
                        get_overlay_tools_clay_layout(w_h, &ov_clay);

                        int sel_ba = get_active_selected_bgalpha_idx();
                        int sel_co = get_active_selected_cutout_idx();
                        int sel_sp = get_active_selected_sprite_idx();
                        bool has_t = (sel_ba >= 0) || (sel_co >= 0) || (sel_sp >= 0) ||
                                     g_placing_bgalpha || g_placing_cutout || g_placing_sprite;

                        if (ov_clay.rc_prio_edit.right > ov_clay.rc_prio_edit.left && PtInRect(&ov_clay.rc_prio_edit, pt_c)) {
                            SetCursor(LoadCursor(NULL, IDC_IBEAM));
                            return TRUE;
                        }
                        bool over_hand =
                            PtInRect(&ov_clay.rc_view_cutout, pt_c) ||
                            PtInRect(&ov_clay.rc_view_sprite, pt_c) ||
                            PtInRect(&ov_clay.rc_view_bgalpha, pt_c) ||
                            PtInRect(&ov_clay.rc_view_animate_media, pt_c) ||
                            (ov_clay.rc_var_toggle_btn.right > ov_clay.rc_var_toggle_btn.left && PtInRect(&ov_clay.rc_var_toggle_btn, pt_c)) ||
                            PtInRect(&ov_clay.rc_btn_bgalpha, pt_c) ||
                            PtInRect(&ov_clay.rc_btn_sprite, pt_c) ||
                            PtInRect(&ov_clay.rc_btn_cutout, pt_c) ||
                            (ov_clay.rc_btn_replace_img.right > ov_clay.rc_btn_replace_img.left && PtInRect(&ov_clay.rc_btn_replace_img, pt_c)) ||
                            (has_t && PtInRect(&ov_clay.rc_btn_variable, pt_c)) ||
                            (ov_clay.rc_vx_box.right > ov_clay.rc_vx_box.left && PtInRect(&ov_clay.rc_vx_box, pt_c)) ||
                            (ov_clay.rc_vy_box.right > ov_clay.rc_vy_box.left && PtInRect(&ov_clay.rc_vy_box, pt_c)) ||
                            (ov_clay.rc_blend_btn.right > ov_clay.rc_blend_btn.left && PtInRect(&ov_clay.rc_blend_btn, pt_c)) ||
                            (ov_clay.rc_opacity_slider.right > ov_clay.rc_opacity_slider.left &&
                             tr_content_y >= ov_clay.rc_opacity_slider.top && tr_content_y <= ov_clay.rc_opacity_slider.bottom &&
                             tr_rel_x >= ov_clay.rc_opacity_slider.left && tr_rel_x <= ov_clay.rc_opacity_val.right) ||
                            (ov_clay.rc_var_btn.right > ov_clay.rc_var_btn.left && PtInRect(&ov_clay.rc_var_btn, pt_c));
                        if (!over_hand) {
                            for (int vi = 0; vi < ov_clay.variant_row_count; ++vi) {
                                if (PtInRect(&ov_clay.rc_var_rows[vi], pt_c)) {
                                    over_hand = true;
                                    break;
                                }
                            }
                        }
                        SetCursor(LoadCursor(NULL, over_hand ? IDC_HAND : IDC_ARROW));
                        return TRUE;
                    }
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                if (g_hovered_cutout_idx != -1 || g_hovered_sprite_idx != -1 || g_hovered_bgalpha_idx != -1) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
            } else if (g_mode_element && g_has_canvas && LOWORD(lParam) == HTCLIENT) {
                if (g_is_dragging_el_guide_thumb || g_is_dragging_el_guide_bg ||
                    g_is_dragging_el_tools_thumb || g_is_dragging_el_tools_bg) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_el, rc_guide;
                get_top_right_element_hud_rect(c_w, work_h, &rc_el);
                get_top_left_element_guide_hud_rect(work_h, &rc_guide);

                if (g_mouse_screen_x >= rc_guide.left && g_mouse_screen_x <= rc_guide.right &&
                    g_mouse_screen_y >= rc_guide.top && g_mouse_screen_y <= rc_guide.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_element_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tl_w = rc_guide.right - rc_guide.left;
                        int rel_x = g_mouse_screen_x - rc_guide.left;
                        int rel_y = g_mouse_screen_y - rc_guide.top;
                        if (rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (g_mouse_screen_x >= rc_el.left && g_mouse_screen_x <= rc_el.right &&
                    g_mouse_screen_y >= rc_el.top && g_mouse_screen_y <= rc_el.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_element_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tr_w = rc_el.right - rc_el.left;
                        int rel_x = g_mouse_screen_x - rc_el.left;
                        int rel_y = g_mouse_screen_y - rc_el.top;
                        if (rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                if (g_frog_hovered || g_hovered_coin_idx != -1) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
            } else if (g_mode_canvas && g_has_canvas && LOWORD(lParam) == HTCLIENT) {
                if (g_is_dragging_cv_guide_thumb || g_is_dragging_cv_guide_bg ||
                    g_is_dragging_cv_tools_thumb || g_is_dragging_cv_tools_bg) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_cv, rc_guide;
                get_top_right_canvas_hud_rect(c_w, work_h, &rc_cv);
                get_top_left_canvas_guide_hud_rect(work_h, &rc_guide);

                if (g_mouse_screen_x >= rc_guide.left && g_mouse_screen_x <= rc_guide.right &&
                    g_mouse_screen_y >= rc_guide.top && g_mouse_screen_y <= rc_guide.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_canvas_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tl_w = rc_guide.right - rc_guide.left;
                        int rel_x = g_mouse_screen_x - rc_guide.left;
                        int rel_y = g_mouse_screen_y - rc_guide.top;
                        if (rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (g_mouse_screen_x >= rc_cv.left && g_mouse_screen_x <= rc_cv.right &&
                    g_mouse_screen_y >= rc_cv.top && g_mouse_screen_y <= rc_cv.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_canvas_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tr_w = rc_cv.right - rc_cv.left;
                        int rel_x = g_mouse_screen_x - rc_cv.left;
                        int rel_y = g_mouse_screen_y - rc_cv.top;
                        if (rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }

                CanvasHandleType ht = hit_test_canvas_handles(c_w, work_h, g_mouse_screen_x, g_mouse_screen_y);
                if (ht == CANVAS_HANDLE_TOP || ht == CANVAS_HANDLE_BOTTOM) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENS));
                    return TRUE;
                } else if (ht == CANVAS_HANDLE_LEFT || ht == CANVAS_HANDLE_RIGHT) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                    return TRUE;
                } else if (ht == CANVAS_HANDLE_TOP_LEFT || ht == CANVAS_HANDLE_BOTTOM_RIGHT) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENWSE));
                    return TRUE;
                } else if (ht == CANVAS_HANDLE_TOP_RIGHT || ht == CANVAS_HANDLE_BOTTOM_LEFT) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENESW));
                    return TRUE;
                } else if (ht == CANVAS_HANDLE_CENTER_MOVE) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    return TRUE;
                }
            } else if (!g_mode_canvas && !g_mode_element && !g_mode_curve && !g_mode_overlay && LOWORD(lParam) == HTCLIENT) {
                if (g_is_dragging_prev_guide_thumb || g_is_dragging_prev_guide_bg ||
                    g_is_dragging_prev_info_thumb || g_is_dragging_prev_info_bg) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                    return TRUE;
                }
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int c_w = rc_c.right - rc_c.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_pv, rc_guide;
                get_top_right_preview_hud_rect(c_w, work_h, &rc_pv);
                get_top_left_preview_guide_hud_rect(work_h, &rc_guide);

                if (g_mouse_screen_x >= rc_guide.left && g_mouse_screen_x <= rc_guide.right &&
                    g_mouse_screen_y >= rc_guide.top && g_mouse_screen_y <= rc_guide.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_preview_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tl_w = rc_guide.right - rc_guide.left;
                        int rel_x = g_mouse_screen_x - rc_guide.left;
                        int rel_y = g_mouse_screen_y - rc_guide.top;
                        if (rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
                if (g_mouse_screen_x >= rc_pv.left && g_mouse_screen_x <= rc_pv.right &&
                    g_mouse_screen_y >= rc_pv.top && g_mouse_screen_y <= rc_pv.bottom) {
                    int track_y, track_h, thumb_y, thumb_h;
                    if (get_preview_hud_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                        int tr_w = rc_pv.right - rc_pv.left;
                        int rel_x = g_mouse_screen_x - rc_pv.left;
                        int rel_y = g_mouse_screen_y - rc_pv.top;
                        if (rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                            SetCursor(LoadCursor(NULL, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                    return TRUE;
                }
            }
            break;
        }

        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);

            g_mouse_screen_x = mx;
            g_mouse_screen_y = my;

            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);

            if (g_is_dragging_guide_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_guide_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_guide_mouse_start_y;
                        int new_s = g_drag_guide_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_guide_scroll_y) {
                            g_hud_guide_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_guide_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_guide_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_guide_bg_mouse_start_y;
                    int new_s = g_drag_guide_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_guide_scroll_y) {
                        g_hud_guide_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_opacity_slider) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_ov;
                get_top_right_overlay_hud_rect(client_w, work_h, &rc_ov);
                ZupatherClayOverlayToolsLayout ov_clay;
                get_overlay_tools_clay_layout(work_h, &ov_clay);
                int sx0 = rc_ov.left + ov_clay.rc_opacity_slider.left + 6;
                int sx1 = rc_ov.left + ov_clay.rc_opacity_slider.right - 6;
                float ratio = (sx1 > sx0) ? ((float)(mx - sx0) / (float)(sx1 - sx0)) : 1.0f;
                ratio = fmaxf(0.0f, fminf(1.0f, ratio));
                float op = roundf(ratio * 100.0f) / 100.0f;
                apply_selected_overlay_opacity(op, false);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_is_dragging_clamp_slider) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_tr;
                get_top_right_hud_rect(client_w, work_h, &rc_tr);
                int rel_x = mx - rc_tr.left;
                int trk_x0 = CURVE_CLAMP_SLIDER_X0, trk_x1 = CURVE_CLAMP_SLIDER_X1;
                float ratio = (float)(rel_x - trk_x0) / (float)(trk_x1 - trk_x0);
                ratio = fmaxf(0.0f, fminf(1.0f, ratio));
                float cv = -1.0f + 2.0f * ratio;
                if (fabsf(cv) < 0.04f) cv = 0.0f;
                else if (cv > 0.96f) cv = 1.0f;
                else if (cv < -0.96f) cv = -1.0f;
                sync_active_clamp_span_value(cv);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_is_dragging_attr_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_attr_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_attr_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_attr_mouse_start_y;
                        int new_s = g_drag_attr_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_attr_scroll_y) {
                            g_hud_attr_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_attr_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_attr_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_attr_bg_mouse_start_y;
                    int new_s = g_drag_attr_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_attr_scroll_y) {
                        g_hud_attr_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_ov_guide_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_overlay_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_overlay_guide_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_ov_guide_mouse_start_y;
                        int new_s = g_drag_ov_guide_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_overlay_guide_scroll_y) {
                            g_hud_overlay_guide_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_ov_guide_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_overlay_guide_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_ov_guide_bg_mouse_start_y;
                    int new_s = g_drag_ov_guide_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_overlay_guide_scroll_y) {
                        g_hud_overlay_guide_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_ov_tools_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_overlay_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_overlay_tools_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_ov_tools_mouse_start_y;
                        int new_s = g_drag_ov_tools_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_overlay_tools_scroll_y) {
                            g_hud_overlay_tools_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_ov_tools_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_overlay_tools_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_ov_tools_bg_mouse_start_y;
                    int new_s = g_drag_ov_tools_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_overlay_tools_scroll_y) {
                        g_hud_overlay_tools_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_el_guide_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_element_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_element_guide_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_el_guide_mouse_start_y;
                        int new_s = g_drag_el_guide_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_element_guide_scroll_y) {
                            g_hud_element_guide_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_el_guide_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_element_guide_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_el_guide_bg_mouse_start_y;
                    int new_s = g_drag_el_guide_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_element_guide_scroll_y) {
                        g_hud_element_guide_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_el_tools_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_element_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_element_tools_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_el_tools_mouse_start_y;
                        int new_s = g_drag_el_tools_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_element_tools_scroll_y) {
                            g_hud_element_tools_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_el_tools_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_element_tools_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_el_tools_bg_mouse_start_y;
                    int new_s = g_drag_el_tools_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_element_tools_scroll_y) {
                        g_hud_element_tools_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (g_is_dragging_cv_guide_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_canvas_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_canvas_guide_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_cv_guide_mouse_start_y;
                        int new_s = g_drag_cv_guide_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_canvas_guide_scroll_y) {
                            g_hud_canvas_guide_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_cv_guide_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_canvas_guide_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_cv_guide_bg_mouse_start_y;
                    int new_s = g_drag_cv_guide_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_canvas_guide_scroll_y) {
                        g_hud_canvas_guide_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_cv_tools_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_canvas_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_canvas_tools_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_cv_tools_mouse_start_y;
                        int new_s = g_drag_cv_tools_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_canvas_tools_scroll_y) {
                            g_hud_canvas_tools_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_cv_tools_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_canvas_tools_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_cv_tools_bg_mouse_start_y;
                    int new_s = g_drag_cv_tools_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_canvas_tools_scroll_y) {
                        g_hud_canvas_tools_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (g_is_dragging_prev_guide_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_preview_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_preview_guide_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_prev_guide_mouse_start_y;
                        int new_s = g_drag_prev_guide_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_preview_guide_scroll_y) {
                            g_hud_preview_guide_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_prev_guide_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_preview_guide_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_prev_guide_bg_mouse_start_y;
                    int new_s = g_drag_prev_guide_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_preview_guide_scroll_y) {
                        g_hud_preview_guide_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            if (g_is_dragging_prev_info_thumb) {
                int work_h = get_workspace_height(hwnd);
                int track_y, track_h, thumb_y, thumb_h;
                if (get_preview_hud_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
                    int max_s = get_preview_hud_max_scroll(work_h);
                    int travel = track_h - thumb_h;
                    if (travel > 0 && max_s > 0) {
                        int dy = my - g_drag_prev_info_mouse_start_y;
                        int new_s = g_drag_prev_info_scroll_start + (int)roundf((float)dy * (float)max_s / (float)travel);
                        if (new_s < 0) new_s = 0;
                        if (new_s > max_s) new_s = max_s;
                        if (new_s != g_hud_preview_info_scroll_y) {
                            g_hud_preview_info_scroll_y = new_s;
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                }
                return 0;
            }
            if (g_is_dragging_prev_info_bg) {
                int work_h = get_workspace_height(hwnd);
                int max_s = get_preview_hud_max_scroll(work_h);
                if (max_s > 0) {
                    int dy = my - g_drag_prev_info_bg_mouse_start_y;
                    int new_s = g_drag_prev_info_bg_scroll_start - dy;
                    if (new_s < 0) new_s = 0;
                    if (new_s > max_s) new_s = max_s;
                    if (new_s != g_hud_preview_info_scroll_y) {
                        g_hud_preview_info_scroll_y = new_s;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (g_drag_canvas_handle != CANVAS_HANDLE_NONE && g_has_canvas) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                int dx_screen = mx - g_drag_start_mouse_sx;
                int dy_screen = my - g_drag_start_mouse_sy;
                if (s_drag_canvas_ctrl_pending) {
                    if (abs(dx_screen) < 3 && abs(dy_screen) < 3) {
                        return 0;
                    }
                    s_drag_canvas_ctrl_pending = false;
                }
                if (dx_screen != 0 || dy_screen != 0) {
                    s_drag_canvas_moved = true;
                }
                float zoom_val = (g_zoom > 0.01f ? g_zoom : 1.0f);
                float dx_canvas = (float)dx_screen / zoom_val;
                float dy_canvas = (float)dy_screen / zoom_val;

                bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                bool is_ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

                if (g_drag_canvas_handle == CANVAS_HANDLE_CENTER_MOVE) {
                    float move_dx = (float)dx_screen;
                    float move_dy = (float)dy_screen;
                    if (is_shift) {
                        snap_vector_45_deg(move_dx, move_dy, &move_dx, &move_dy);
                    }
                    g_pan_x = g_canvas_drag_snap.pan_x + move_dx;
                    g_pan_y = g_canvas_drag_snap.pan_y + move_dy;
                    float shift_x = -move_dx / zoom_val;
                    float shift_y = -move_dy / zoom_val;
                    apply_canvas_transform(g_drag_start_w, g_drag_start_h, g_drag_start_w, g_drag_start_h, shift_x, shift_y, false);
                } else {
                    float delta_w = 0.0f;
                    float delta_h = 0.0f;
                    bool has_horiz = false;
                    bool has_vert  = false;

                    /* 1. Base directional delta based on handle */
                    if (g_drag_canvas_handle == CANVAS_HANDLE_RIGHT ||
                        g_drag_canvas_handle == CANVAS_HANDLE_TOP_RIGHT ||
                        g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT) {
                        delta_w = dx_canvas;
                        has_horiz = true;
                    } else if (g_drag_canvas_handle == CANVAS_HANDLE_LEFT ||
                               g_drag_canvas_handle == CANVAS_HANDLE_TOP_LEFT ||
                               g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT) {
                        delta_w = -dx_canvas;
                        has_horiz = true;
                    }

                    if (g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM ||
                        g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT ||
                        g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT) {
                        delta_h = dy_canvas;
                        has_vert = true;
                    } else if (g_drag_canvas_handle == CANVAS_HANDLE_TOP ||
                               g_drag_canvas_handle == CANVAS_HANDLE_TOP_LEFT ||
                               g_drag_canvas_handle == CANVAS_HANDLE_TOP_RIGHT) {
                        delta_h = -dy_canvas;
                        has_vert = true;
                    }

                    /* 2. Aspect Ratio Lock (Shift) */
                    float aspect = (g_drag_start_w > 0 && g_drag_start_h > 0) ? 
                                   ((float)g_drag_start_w / (float)g_drag_start_h) : 1.0f;

                    if (is_shift) {
                        if (has_horiz && has_vert) {
                            if (fabsf(delta_w) >= fabsf(delta_h) * aspect) {
                                delta_h = delta_w / aspect;
                            } else {
                                delta_w = delta_h * aspect;
                            }
                        } else if (has_horiz && !has_vert) {
                            delta_h = delta_w / aspect;
                        } else if (!has_horiz && has_vert) {
                            delta_w = delta_h * aspect;
                        }
                    }

                    /* 3. Mirroring from Center (Ctrl) vs Anchor Side */
                    int new_w = g_drag_start_w;
                    int new_h = g_drag_start_h;
                    float shift_x = 0.0f;
                    float shift_y = 0.0f;
                    float new_pan_x = g_canvas_drag_snap.pan_x;
                    float new_pan_y = g_canvas_drag_snap.pan_y;

                    if (is_ctrl) {
                        /* Sisi sebaliknya ikut kena resize (mirroring dari center) */
                        new_w = g_drag_start_w + (int)roundf(delta_w * 2.0f);
                        new_h = g_drag_start_h + (int)roundf(delta_h * 2.0f);
                        if (new_w < 64) new_w = 64;
                        if (new_h < 64) new_h = 64;

                        new_pan_x = g_canvas_drag_snap.pan_x;
                        new_pan_y = g_canvas_drag_snap.pan_y;

                        shift_x = (float)(new_w - g_drag_start_w) * 0.5f;
                        shift_y = (float)(new_h - g_drag_start_h) * 0.5f;
                    } else {
                        /* Normal Anchor: sisi/sudut sebaliknya diam di layar */
                        new_w = g_drag_start_w + (int)roundf(delta_w);
                        new_h = g_drag_start_h + (int)roundf(delta_h);
                        if (new_w < 64) new_w = 64;
                        if (new_h < 64) new_h = 64;

                        int diff_w = new_w - g_drag_start_w;
                        int diff_h = new_h - g_drag_start_h;

                        /* Horizontal Pan & Shift */
                        if (g_drag_canvas_handle == CANVAS_HANDLE_RIGHT ||
                            g_drag_canvas_handle == CANVAS_HANDLE_TOP_RIGHT ||
                            g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT) {
                            new_pan_x = g_canvas_drag_snap.pan_x + (float)diff_w * 0.5f * g_zoom;
                            shift_x = 0.0f;
                        } else if (g_drag_canvas_handle == CANVAS_HANDLE_LEFT ||
                                   g_drag_canvas_handle == CANVAS_HANDLE_TOP_LEFT ||
                                   g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT) {
                            new_pan_x = g_canvas_drag_snap.pan_x - (float)diff_w * 0.5f * g_zoom;
                            shift_x = (float)diff_w;
                        } else {
                            new_pan_x = g_canvas_drag_snap.pan_x;
                            shift_x = (float)diff_w * 0.5f;
                        }

                        /* Vertical Pan & Shift */
                        if (g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM ||
                            g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_LEFT ||
                            g_drag_canvas_handle == CANVAS_HANDLE_BOTTOM_RIGHT) {
                            new_pan_y = g_canvas_drag_snap.pan_y + (float)diff_h * 0.5f * g_zoom;
                            shift_y = 0.0f;
                        } else if (g_drag_canvas_handle == CANVAS_HANDLE_TOP ||
                                   g_drag_canvas_handle == CANVAS_HANDLE_TOP_LEFT ||
                                   g_drag_canvas_handle == CANVAS_HANDLE_TOP_RIGHT) {
                            new_pan_y = g_canvas_drag_snap.pan_y - (float)diff_h * 0.5f * g_zoom;
                            shift_y = (float)diff_h;
                        } else {
                            new_pan_y = g_canvas_drag_snap.pan_y;
                            shift_y = (float)diff_h * 0.5f;
                        }
                    }

                    g_canvas_w = new_w;
                    g_canvas_h = new_h;
                    g_pan_x = new_pan_x;
                    g_pan_y = new_pan_y;
                    apply_canvas_transform(g_drag_start_w, g_drag_start_h, new_w, new_h, shift_x, shift_y, true);
                }

                if (g_edit_cv_w && g_edit_cv_h) {
                    g_in_canvas_edit_sync = true;
                    char buf_w[16], buf_h[16];
                    snprintf(buf_w, sizeof(buf_w), "%d", g_canvas_w);
                    snprintf(buf_h, sizeof(buf_h), "%d", g_canvas_h);
                    if (GetFocus() != g_edit_cv_w) SetWindowTextA(g_edit_cv_w, buf_w);
                    if (GetFocus() != g_edit_cv_h) SetWindowTextA(g_edit_cv_h, buf_h);
                    g_in_canvas_edit_sync = false;
                }

                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (g_mode_canvas && g_has_canvas) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                CanvasHandleType ht = hit_test_canvas_handles(client_w, work_h, mx, my);
                if (ht != g_hovered_canvas_handle) {
                    g_hovered_canvas_handle = ht;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }

            if (g_is_panning) {
                int dx = mx - g_last_mouse_pos.x;
                int dy = my - g_last_mouse_pos.y;
                g_pan_x += (float)dx;
                g_pan_y += (float)dy;
                g_last_mouse_pos.x = mx;
                g_last_mouse_pos.y = my;
                InvalidateRect(hwnd, NULL, FALSE);
            }

            RECT rc_client;
            GetClientRect(hwnd, &rc_client);
            int client_w = rc_client.right - rc_client.left;
            int work_h = get_workspace_height(hwnd);

            if (g_has_canvas) {
                screen_to_canvas(client_w, work_h, mx, my, &g_canvas_mouse_x, &g_canvas_mouse_y);
                g_mouse_inside_canvas = (g_canvas_mouse_x >= 0.0f && g_canvas_mouse_x <= (float)g_canvas_w &&
                                         g_canvas_mouse_y >= 0.0f && g_canvas_mouse_y <= (float)g_canvas_h);
            } else {
                g_canvas_mouse_x = -1.0f;
                g_canvas_mouse_y = -1.0f;
                g_mouse_inside_canvas = false;
            }

            if (g_obj_drag_state == OBJ_DRAG_MARQUEE && g_has_canvas) {
                g_obj_marquee_cur_x = mx;
                g_obj_marquee_cur_y = my;

                int dx = abs(mx - g_obj_marquee_start_x);
                int dy = abs(my - g_obj_marquee_start_y);
                if (dx >= 4 || dy >= 4) {
                    if (g_mode_canvas) {
                        int min_sx = g_obj_marquee_start_x < g_obj_marquee_cur_x ? g_obj_marquee_start_x : g_obj_marquee_cur_x;
                        int max_sx = g_obj_marquee_start_x > g_obj_marquee_cur_x ? g_obj_marquee_start_x : g_obj_marquee_cur_x;
                        int min_sy = g_obj_marquee_start_y < g_obj_marquee_cur_y ? g_obj_marquee_start_y : g_obj_marquee_cur_y;
                        int max_sy = g_obj_marquee_start_y > g_obj_marquee_cur_y ? g_obj_marquee_start_y : g_obj_marquee_cur_y;
                        update_canvas_handle_marquee_selection(min_sx, min_sy, max_sx, max_sy, client_w, work_h);
                    } else {
                        float cx1, cy1, cx2, cy2;
                        screen_to_canvas(client_w, work_h, g_obj_marquee_start_x, g_obj_marquee_start_y, &cx1, &cy1);
                        screen_to_canvas(client_w, work_h, g_obj_marquee_cur_x, g_obj_marquee_cur_y, &cx2, &cy2);
                        float min_x = cx1 < cx2 ? cx1 : cx2;
                        float max_x = cx1 > cx2 ? cx1 : cx2;
                        float min_y = cy1 < cy2 ? cy1 : cy2;
                        float max_y = cy1 > cy2 ? cy1 : cy2;

                        update_object_marquee_selection(min_x, min_y, max_x, max_y);
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (g_pen_drag_state != PEN_DRAG_NONE && g_has_canvas) {
                bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                bool is_alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;

                if (g_pen_drag_state == PEN_DRAG_NEW_HANDLE) {
                    if (g_drag_path_idx >= 0 && g_drag_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_drag_path_idx];
                        if (g_drag_node_idx >= 0 && g_drag_node_idx < bp->node_count) {
                            BezierNode *n = &bp->nodes[g_drag_node_idx];
                            float dx = g_canvas_mouse_x - n->x;
                            float dy = g_canvas_mouse_y - n->y;
                            if (is_shift) {
                                snap_vector_45_deg(dx, dy, &dx, &dy);
                            }
                            if (hypotf(dx, dy) > 2.0f) {
                                if (is_alt) {
                                    n->type = NODE_CUSP;
                                    n->hout_x = dx;
                                    n->hout_y = dy;
                                } else {
                                    n->type = NODE_SYMMETRIC;
                                    n->hout_x = dx;
                                    n->hout_y = dy;
                                    n->hin_x = -dx;
                                    n->hin_y = -dy;
                                }
                                path_cache_invalidate(bp);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                } else if (g_pen_drag_state == PEN_DRAG_ANCHOR || g_pen_drag_state == PEN_DRAG_INSERT_NODE) {
                    if (g_drag_path_idx >= 0 && g_drag_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_drag_path_idx];
                        if (g_drag_node_idx >= 0 && g_drag_node_idx < bp->node_count) {
                            BezierNode *n = &bp->nodes[g_drag_node_idx];
                            float delta_x = g_canvas_mouse_x - g_drag_mouse_start_cx;
                            float delta_y = g_canvas_mouse_y - g_drag_mouse_start_cy;
                            if (is_shift) {
                                snap_vector_45_deg(delta_x, delta_y, &delta_x, &delta_y);
                            }
                            float target_x = g_drag_anchor_start_x + delta_x;
                            float target_y = g_drag_anchor_start_y + delta_y;
                            float shift_x = target_x - n->x;
                            float shift_y = target_y - n->y;
                            n->x = target_x;
                            n->y = target_y;
                            path_cache_invalidate(bp);
                            for (int p = 0; p < g_path_count; ++p) {
                                BezierPath *cur_bp = &g_paths[p];
                                bool any_moved = false;
                                for (int i = 0; i < cur_bp->node_count; ++i) {
                                    if (p == g_drag_path_idx && i == g_drag_node_idx) continue;
                                    if (cur_bp->nodes[i].selected) {
                                        cur_bp->nodes[i].x += shift_x;
                                        cur_bp->nodes[i].y += shift_y;
                                        any_moved = true;
                                    }
                                }
                                if (any_moved) {
                                    path_cache_invalidate(cur_bp);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                } else if (g_pen_drag_state == PEN_DRAG_HANDLE_OUT) {
                    if (g_drag_path_idx >= 0 && g_drag_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_drag_path_idx];
                        if (g_drag_node_idx >= 0 && g_drag_node_idx < bp->node_count) {
                            BezierNode *n = &bp->nodes[g_drag_node_idx];
                            float dx = g_canvas_mouse_x - n->x;
                            float dy = g_canvas_mouse_y - n->y;
                            if (is_shift) {
                                snap_vector_45_deg(dx, dy, &dx, &dy);
                            }
                            n->hout_x = dx;
                            n->hout_y = dy;
                            if (is_alt) {
                                n->type = NODE_CUSP;
                            } else {
                                bezier_node_update_handles(n, true);
                            }
                            path_cache_invalidate(bp);
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                } else if (g_pen_drag_state == PEN_DRAG_HANDLE_IN) {
                    if (g_drag_path_idx >= 0 && g_drag_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_drag_path_idx];
                        if (g_drag_node_idx >= 0 && g_drag_node_idx < bp->node_count) {
                            BezierNode *n = &bp->nodes[g_drag_node_idx];
                            float dx = g_canvas_mouse_x - n->x;
                            float dy = g_canvas_mouse_y - n->y;
                            if (is_shift) {
                                snap_vector_45_deg(dx, dy, &dx, &dy);
                            }
                            n->hin_x = dx;
                            n->hin_y = dy;
                            if (is_alt) {
                                n->type = NODE_CUSP;
                            } else {
                                bezier_node_update_handles(n, false);
                            }
                            path_cache_invalidate(bp);
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                } else if (g_pen_drag_state == PEN_DRAG_MARQUEE) {
                    g_marquee_cur_x = mx;
                    g_marquee_cur_y = my;

                    int dx = abs(mx - g_marquee_start_x);
                    int dy = abs(my - g_marquee_start_y);
                    if (dx >= 4 || dy >= 4) {
                        float cx1, cy1, cx2, cy2;
                        screen_to_canvas(client_w, work_h, g_marquee_start_x, g_marquee_start_y, &cx1, &cy1);
                        screen_to_canvas(client_w, work_h, g_marquee_cur_x, g_marquee_cur_y, &cx2, &cy2);
                        float min_x = cx1 < cx2 ? cx1 : cx2;
                        float max_x = cx1 > cx2 ? cx1 : cx2;
                        float min_y = cy1 < cy2 ? cy1 : cy2;
                        float max_y = cy1 > cy2 ? cy1 : cy2;

                        for (int p = 0; p < g_path_count; ++p) {
                            BezierPath *bp = &g_paths[p];
                            for (int i = 0; i < bp->node_count; ++i) {
                                bool base = (g_marquee_snapshot[p] && i < g_marquee_snapshot_count[p]) ? g_marquee_snapshot[p][i] : false;
                                bool inside = (bp->nodes[i].x >= min_x && bp->nodes[i].x <= max_x &&
                                               bp->nodes[i].y >= min_y && bp->nodes[i].y <= max_y);
                                switch (g_marquee_mode) {
                                    case MARQUEE_MODE_REPLACE:
                                        bp->nodes[i].selected = inside;
                                        break;
                                    case MARQUEE_MODE_ADD:
                                        bp->nodes[i].selected = base || inside;
                                        break;
                                    case MARQUEE_MODE_SUBTRACT:
                                        bp->nodes[i].selected = base && !inside;
                                        break;
                                    case MARQUEE_MODE_TOGGLE:
                                        bp->nodes[i].selected = inside ? !base : base;
                                        break;
                                }
                            }
                        }

                        /* Maintain invariant: exactly 1 active path and active node */
                        bool active_still_valid = false;
                        if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                            if (g_active_node_idx >= 0 && g_active_node_idx < g_paths[g_active_path_idx].node_count) {
                                if (g_paths[g_active_path_idx].nodes[g_active_node_idx].selected) {
                                    active_still_valid = true;
                                }
                            }
                        }
                        if (!active_still_valid) {
                            int new_p = -1;
                            int new_n = -1;
                            if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                                for (int i = 0; i < g_paths[g_active_path_idx].node_count; ++i) {
                                    if (g_paths[g_active_path_idx].nodes[i].selected) {
                                        new_p = g_active_path_idx;
                                        new_n = i;
                                        break;
                                    }
                                }
                            }
                            if (new_p < 0) {
                                for (int p = 0; p < g_path_count; ++p) {
                                    for (int i = 0; i < g_paths[p].node_count; ++i) {
                                        if (g_paths[p].nodes[i].selected) {
                                            new_p = p;
                                            new_n = i;
                                            break;
                                        }
                                    }
                                    if (new_p >= 0) break;
                                }
                            }
                            g_active_path_idx = new_p;
                            g_active_node_idx = new_n;
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }

            if (g_placing_bgalpha_vector && g_has_canvas) {
                RECT rc_can;
                get_canvas_screen_rect(client_w, work_h, &rc_can);
                int anchor_sx = rc_can.left + (int)roundf((float)g_bgalpha_anchor_x * g_zoom);
                int anchor_sy = rc_can.top + (int)roundf((float)g_bgalpha_anchor_y * g_zoom);

                int dx = mx - anchor_sx;
                int dy = my - anchor_sy;
                float dist = sqrtf((float)(dx * dx + dy * dy));
                if (dist < 16.0f) {
                    g_bgalpha_pending_vx = 0;
                    g_bgalpha_pending_vy = 0;
                } else {
                    float deg = atan2f((float)dy, (float)dx) * 180.0f / 3.14159265f;
                    if (deg < 0.0f) deg += 360.0f;
                    if (deg >= 337.5f || deg < 22.5f) {
                        g_bgalpha_pending_vx = 1;  g_bgalpha_pending_vy = 0;  /* East */
                    } else if (deg >= 22.5f && deg < 67.5f) {
                        g_bgalpha_pending_vx = 1;  g_bgalpha_pending_vy = 1;  /* South-East */
                    } else if (deg >= 67.5f && deg < 112.5f) {
                        g_bgalpha_pending_vx = 0;  g_bgalpha_pending_vy = 1;  /* South */
                    } else if (deg >= 112.5f && deg < 157.5f) {
                        g_bgalpha_pending_vx = -1; g_bgalpha_pending_vy = 1;  /* South-West */
                    } else if (deg >= 157.5f && deg < 202.5f) {
                        g_bgalpha_pending_vx = -1; g_bgalpha_pending_vy = 0;  /* West */
                    } else if (deg >= 202.5f && deg < 247.5f) {
                        g_bgalpha_pending_vx = -1; g_bgalpha_pending_vy = -1; /* North-West */
                    } else if (deg >= 247.5f && deg < 292.5f) {
                        g_bgalpha_pending_vx = 0;  g_bgalpha_pending_vy = -1; /* North */
                    } else {
                        g_bgalpha_pending_vx = 1;  g_bgalpha_pending_vy = -1; /* North-East */
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }

            if (g_placing_frog || g_placing_coin || g_placing_cutout || g_placing_sprite || g_placing_bgalpha || g_placing_bgalpha_vector || g_adjusting_overlay_priority) {
                /* Ghost frog / coin / cutout / sprite / bgalpha / interactive adjustment tracks mouse smoothly */
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (g_mode_overlay) {
                /* In Overlay Mode: ONLY Overlays (Cutouts, Sprites, BackgroundAlphas) can be hovered and edited! */
                if (g_frog_hovered) {
                    g_frog_hovered = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_coin_idx != -1) {
                    g_hovered_coin_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                /* Check overlay hover (Cutout & Sprite equal Z-hierarchy by (pri, xml_order), then BgAlpha) */
                int top_co = -1, sel_co = -1;
                if (g_has_canvas && g_cutout_count > 0) {
                    for (int i = 0; i < g_cutout_count; i++) {
                        if (!zupather_is_cutout_visible(i)) continue;
                        int cw = g_cutouts[i].has_img ? g_cutouts[i].img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
                        int ch = g_cutouts[i].has_img ? g_cutouts[i].img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
                        if (g_canvas_mouse_x >= (float)g_cutouts[i].x &&
                            g_canvas_mouse_x <= (float)(g_cutouts[i].x + cw) &&
                            g_canvas_mouse_y >= (float)g_cutouts[i].y &&
                            g_canvas_mouse_y <= (float)(g_cutouts[i].y + ch)) {
                            if (top_co == -1 ||
                                overlay_compare_z(g_cutouts[i].pri, g_cutouts[i].xml_order, 0,
                                                  g_cutouts[top_co].pri, g_cutouts[top_co].xml_order, 0) >= 0) {
                                top_co = i;
                            }
                            if (g_cutouts[i].selected &&
                                (sel_co == -1 ||
                                 overlay_compare_z(g_cutouts[i].pri, g_cutouts[i].xml_order, 0,
                                                   g_cutouts[sel_co].pri, g_cutouts[sel_co].xml_order, 0) >= 0)) {
                                sel_co = i;
                            }
                        }
                    }
                }

                int top_sp = -1, sel_sp = -1;
                if (g_has_canvas && g_sprite_count > 0) {
                    for (int i = 0; i < g_sprite_count; i++) {
                        if (!zupather_is_sprite_visible(i)) continue;
                        int sw = g_sprites[i].has_img ? g_sprites[i].img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
                        int sh = g_sprites[i].has_img ? g_sprites[i].img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
                        if (g_canvas_mouse_x >= (float)g_sprites[i].x &&
                            g_canvas_mouse_x <= (float)(g_sprites[i].x + sw) &&
                            g_canvas_mouse_y >= (float)g_sprites[i].y &&
                            g_canvas_mouse_y <= (float)(g_sprites[i].y + sh)) {
                            if (top_sp == -1 ||
                                overlay_compare_z(g_sprites[i].pri, g_sprites[i].xml_order, 1,
                                                  g_sprites[top_sp].pri, g_sprites[top_sp].xml_order, 1) >= 0) {
                                top_sp = i;
                            }
                            if (g_sprites[i].selected &&
                                (sel_sp == -1 ||
                                 overlay_compare_z(g_sprites[i].pri, g_sprites[i].xml_order, 1,
                                                   g_sprites[sel_sp].pri, g_sprites[sel_sp].xml_order, 1) >= 0)) {
                                sel_sp = i;
                            }
                        }
                    }
                }

                int top_ba = -1, sel_ba = -1;
                if (g_has_canvas && g_bg_alpha_count > 0) {
                    for (int i = g_bg_alpha_count - 1; i >= 0; i--) {
                        if (!zupather_is_bgalpha_visible(i)) continue;
                        int bw = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
                        int bh = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
                        if (g_canvas_mouse_x >= (float)g_bg_alphas[i].x &&
                            g_canvas_mouse_x <= (float)(g_bg_alphas[i].x + bw) &&
                            g_canvas_mouse_y >= (float)g_bg_alphas[i].y &&
                            g_canvas_mouse_y <= (float)(g_bg_alphas[i].y + bh)) {
                            if (top_ba == -1) top_ba = i;
                            if (g_bg_alphas[i].selected && sel_ba == -1) sel_ba = i;
                        }
                    }
                }

                int new_co = -1, new_sp = -1, new_ba = -1;
                if (sel_co >= 0 && sel_sp >= 0) {
                    if (overlay_compare_z(g_cutouts[sel_co].pri, g_cutouts[sel_co].xml_order, 0,
                                          g_sprites[sel_sp].pri, g_sprites[sel_sp].xml_order, 1) >= 0) {
                        new_co = sel_co;
                    } else {
                        new_sp = sel_sp;
                    }
                } else if (sel_co >= 0) {
                    new_co = sel_co;
                } else if (sel_sp >= 0) {
                    new_sp = sel_sp;
                } else if (sel_ba >= 0) {
                    new_ba = sel_ba;
                } else if (top_co >= 0 && top_sp >= 0) {
                    if (overlay_compare_z(g_cutouts[top_co].pri, g_cutouts[top_co].xml_order, 0,
                                          g_sprites[top_sp].pri, g_sprites[top_sp].xml_order, 1) >= 0) {
                        new_co = top_co;
                    } else {
                        new_sp = top_sp;
                    }
                } else if (top_co >= 0) {
                    new_co = top_co;
                } else if (top_sp >= 0) {
                    new_sp = top_sp;
                } else if (top_ba >= 0) {
                    new_ba = top_ba;
                }

                bool hover_changed = false;
                if (new_co != g_hovered_cutout_idx) {
                    g_hovered_cutout_idx = new_co;
                    if (new_co >= 0 && get_selected_object_count() == 0) {
                        g_selected_cutout_idx = new_co;
                        g_overlay_active_tab = 0;
                    }
                    hover_changed = true;
                }
                if (new_sp != g_hovered_sprite_idx) {
                    g_hovered_sprite_idx = new_sp;
                    if (new_sp >= 0 && get_selected_object_count() == 0) {
                        g_selected_sprite_idx = new_sp;
                        g_overlay_active_tab = 1;
                    }
                    hover_changed = true;
                }
                if (new_ba != g_hovered_bgalpha_idx) {
                    g_hovered_bgalpha_idx = new_ba;
                    if (new_ba >= 0 && get_selected_object_count() == 0) {
                        g_selected_bgalpha_idx = new_ba;
                        g_overlay_active_tab = 2;
                    }
                    hover_changed = true;
                }
                if (hover_changed) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else if (g_mode_element) {
                /* In Element Mode: ONLY Frog and Coins can be hovered and edited! */
                if (g_hovered_cutout_idx != -1) {
                    g_hovered_cutout_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_sprite_idx != -1) {
                    g_hovered_sprite_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_bgalpha_idx != -1) {
                    g_hovered_bgalpha_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                /* Check frog hover (Element Mode only) */
                if (zupather_is_frog_visible() && g_has_canvas) {
                    int half_w = g_has_frog_img ? (g_frog_img.width / 2) : 54;
                    int half_h = g_has_frog_img ? (g_frog_img.height / 2) : 54;
                    int fgx = g_frog_gx, fgy = g_frog_gy;
                    zupather_get_effective_frog(&fgx, &fgy);
                    bool is_over = (g_canvas_mouse_x >= (float)(fgx - half_w) &&
                                    g_canvas_mouse_x <= (float)(fgx + half_w) &&
                                    g_canvas_mouse_y >= (float)(fgy - half_h) &&
                                    g_canvas_mouse_y <= (float)(fgy + half_h));
                    if (is_over != g_frog_hovered) {
                        g_frog_hovered = is_over;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                } else if (g_frog_hovered) {
                    g_frog_hovered = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                /* Check coins hover (Element Mode only) */
                if (g_has_canvas && g_show_coin && g_treasure_point_count > 0) {
                    int coin_w_raw = 36, coin_h_raw = 36;
                    zupather_get_coin_frame_dims(&coin_w_raw, &coin_h_raw, NULL, NULL);
                    int coin_half_w = coin_w_raw / 2;
                    int coin_half_h = coin_h_raw / 2;
                    int hit_idx = -1;
                    for (int i = g_treasure_point_count - 1; i >= 0; i--) {
                        if (!zupather_is_coin_visible(i)) continue;
                        if (g_canvas_mouse_x >= (float)(g_treasure_points[i].x - coin_half_w) &&
                            g_canvas_mouse_x <= (float)(g_treasure_points[i].x + coin_half_w) &&
                            g_canvas_mouse_y >= (float)(g_treasure_points[i].y - coin_half_h) &&
                            g_canvas_mouse_y <= (float)(g_treasure_points[i].y + coin_half_h)) {
                            hit_idx = i;
                            break;
                        }
                    }
                    if (hit_idx != g_hovered_coin_idx) {
                        g_hovered_coin_idx = hit_idx;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                } else if (g_hovered_coin_idx != -1) {
                    g_hovered_coin_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            } else {
                /* In Curve Mode or Default View-Only Mode: reset all hover states */
                if (g_frog_hovered) {
                    g_frog_hovered = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_coin_idx != -1) {
                    g_hovered_coin_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_cutout_idx != -1) {
                    g_hovered_cutout_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_sprite_idx != -1) {
                    g_hovered_sprite_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (g_hovered_bgalpha_idx != -1) {
                    g_hovered_bgalpha_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                /* Hit-test hover for Map Attribute HUD in Preview Mode */
                if (!g_mode_canvas && !g_mode_element && !g_mode_curve && !g_mode_overlay &&
                    !g_hud_preview_info_collapsed && g_has_canvas) {
                    RECT rc_pv;
                    RECT rc_c;
                    GetClientRect(hwnd, &rc_c);
                    int client_w = rc_c.right - rc_c.left;
                    int work_h = get_workspace_height(hwnd);
                    get_top_right_preview_hud_rect(client_w, work_h, &rc_pv);

                    if (mx >= rc_pv.left && mx <= rc_pv.right && my >= rc_pv.top && my <= rc_pv.bottom) {
                        int rel_x = mx - rc_pv.left;
                        int rel_y = my - rc_pv.top;
                        int tr_w = rc_pv.right - rc_pv.left;
                        int anchor_y = 0;
                        MapAttrHoverItem h_item = hit_test_map_attr_hover(rel_x, rel_y, tr_w, &anchor_y);
                        if (h_item != g_hud_map_attr_hover || anchor_y != g_hud_map_attr_hover_y) {
                            g_hud_map_attr_hover = h_item;
                            g_hud_map_attr_hover_y = anchor_y;
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                    } else if (g_hud_map_attr_hover != MAP_ATTR_HOVER_NONE) {
                        POINT pt_screen = { mx, my };
                        ClientToScreen(hwnd, &pt_screen);
                        HWND hwnd_pt = WindowFromPoint(pt_screen);
                        bool over_edit = (hwnd_pt == g_edit_preview_ball_speed ||
                                          hwnd_pt == g_edit_preview_title ||
                                          hwnd_pt == g_edit_map_skullrot ||
                                          hwnd_pt == g_edit_dev_curvecolor ||
                                          hwnd_pt == g_edit_dev_bgcolor ||
                                          hwnd_pt == g_edit_dev_huerot ||
                                          hwnd_pt == g_edit_dev_treasurefreq ||
                                          hwnd_pt == g_edit_dev_partime);
                        if (!over_edit) {
                            g_hud_map_attr_hover = MAP_ATTR_HOVER_NONE;
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                    }
                } else if (g_hud_map_attr_hover != MAP_ATTR_HOVER_NONE) {
                    g_hud_map_attr_hover = MAP_ATTR_HOVER_NONE;
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
            }

            /* Unified floating hover tooltips across ALL 5 right-side HUD panels (including Element & Overlay modes!) */
            if (!g_is_panning && !g_is_dragging_clamp_slider && !g_is_dragging_opacity_slider) {
                update_hud_tool_hover_at_client_pos(hwnd, mx, my);
            } else if (g_hud_tool_tooltip.active) {
                g_hud_tool_tooltip.active = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }

            if (g_mode_curve && g_has_canvas && g_show_curve) {
                bool prev_hover_active = g_var_hover_active;
                float prev_hx = g_var_hover_x;
                float prev_hy = g_var_hover_y;
                if (g_show_curve && is_curve_span_brush_submode(g_curve_submode)) {
                    if (g_var_dragging) {
                        if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count && g_paths[g_active_path_idx].node_count >= 2) {
                            BezierPath *bp = &g_paths[g_active_path_idx];
                            double dist_sq = 0.0;
                            double s = project_s_window(bp, g_canvas_mouse_x, g_canvas_mouse_y, g_var_drag_s_cur, 40.0, &dist_sq);
                            g_var_drag_s_cur = s;

                            if (bp->cache.count >= 2 && bp->cache.S && bp->cache.x && bp->cache.y) {
                                const PathCache *c = &bp->cache;
                                int i0 = 0;
                                while (i0 < c->count - 1 && c->S[i0 + 1] < s) i0++;
                                double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
                                if (t0 < 0.0) t0 = 0.0;
                                if (t0 > 1.0) t0 = 1.0;
                                g_var_hover_x = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
                                g_var_hover_y = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);
                            } else {
                                g_var_hover_x = g_canvas_mouse_x;
                                g_var_hover_y = g_canvas_mouse_y;
                            }
                            g_var_hover_active = true;
                            g_var_hover_s = s;
                            bezier_path_cache_attrs_ex(&bp->cache, s, &g_var_hover_tun, &g_var_hover_prio, &g_var_hover_clamp);
                        }
                    } else {
                        if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count && g_paths[g_active_path_idx].node_count >= 2) {
                            BezierPath *bp = &g_paths[g_active_path_idx];
                            double dist_sq = 0.0;
                            double s = project_s_window(bp, g_canvas_mouse_x, g_canvas_mouse_y, -1.0, 0.0, &dist_sq);
                            if (dist_sq <= 25.0 * 25.0) {
                                if (bp->cache.count >= 2 && bp->cache.S && bp->cache.x && bp->cache.y) {
                                    const PathCache *c = &bp->cache;
                                    int i0 = 0;
                                    while (i0 < c->count - 1 && c->S[i0 + 1] < s) i0++;
                                    double t0 = (c->S[i0 + 1] > c->S[i0]) ? (s - c->S[i0]) / (c->S[i0 + 1] - c->S[i0]) : 0.0;
                                    if (t0 < 0.0) t0 = 0.0;
                                    if (t0 > 1.0) t0 = 1.0;
                                    g_var_hover_x = (float)((1.0 - t0) * c->x[i0] + t0 * c->x[i0 + 1]);
                                    g_var_hover_y = (float)((1.0 - t0) * c->y[i0] + t0 * c->y[i0 + 1]);
                                } else {
                                    g_var_hover_x = g_canvas_mouse_x;
                                    g_var_hover_y = g_canvas_mouse_y;
                                }
                                g_var_hover_active = true;
                                g_var_hover_s = s;
                                bezier_path_cache_attrs_ex(&bp->cache, s, &g_var_hover_tun, &g_var_hover_prio, &g_var_hover_clamp);
                            } else {
                                g_var_hover_active = false;
                            }
                        } else {
                            g_var_hover_active = false;
                        }
                    }
                } else {
                    g_var_hover_active = false;
                }
                static DWORD s_last_curve_mm_paint = 0;
                DWORD now_mm = GetTickCount();
                bool hover_changed = (g_var_hover_active != prev_hover_active) ||
                                     (g_var_hover_active && (fabsf(g_var_hover_x - prev_hx) > 0.5f || fabsf(g_var_hover_y - prev_hy) > 0.5f));
                if (hover_changed || !g_perf_smooth_scroll || (now_mm - s_last_curve_mm_paint >= 8)) {
                    s_last_curve_mm_paint = now_mm;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }

            update_status_bar();
            return 0;
        }

        case WM_MOUSELEAVE: {
            g_var_hover_active = false;
            g_hovered_curve_seg_path = -1;
            g_hovered_curve_seg_idx  = -1;
            if (g_frog_hovered) {
                g_frog_hovered = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_hovered_coin_idx != -1) {
                g_hovered_coin_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_hovered_cutout_idx != -1) {
                g_hovered_cutout_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_hovered_sprite_idx != -1) {
                g_hovered_sprite_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_hovered_bgalpha_idx != -1) {
                g_hovered_bgalpha_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_hud_map_attr_hover != MAP_ATTR_HOVER_NONE) {
                g_hud_map_attr_hover = MAP_ATTR_HOVER_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
            }
            if (g_hud_tool_tooltip.active) {
                g_hud_tool_tooltip.active = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (g_placing_frog || g_placing_coin || g_placing_cutout || g_placing_sprite || g_placing_bgalpha || g_placing_bgalpha_vector || g_mode_curve) {
                g_mouse_screen_x = -1000;
                g_mouse_screen_y = -1000;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            int mx = GET_X_LPARAM(lParam);
            int my = GET_Y_LPARAM(lParam);

            /* Auto-recover if mouse capture or drag state was stuck from a missed WM_LBUTTONUP */
            if (g_pen_drag_state != PEN_DRAG_NONE || g_obj_drag_state != OBJ_DRAG_NONE) {
                if (GetCapture() == hwnd) ReleaseCapture();
                if (g_pen_drag_state == PEN_DRAG_MARQUEE) free_marquee_snapshot();
                g_pen_drag_state = PEN_DRAG_NONE;
                g_obj_drag_state = OBJ_DRAG_NONE;
                g_drag_path_idx = -1;
                g_drag_node_idx = -1;
            }

            if (g_has_canvas && my >= TOOLBAR_HEIGHT) {
                undo_ensure_baseline();
            }

            if (g_placing_frog && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                float cx, cy;
                screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                undo_ensure_baseline();
                zupather_set_effective_frog((int)roundf(cx), (int)roundf(cy));
                g_frog_has_subpixel = false;
                g_has_frog = true;
                g_placing_frog = false;
                g_frog_hovered = true;
                undo_snapshot_capture("Set Frog Position");

                if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (g_placing_coin && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (g_treasure_point_count < MAX_TREASURE_POINTS) {
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);

                    float cx, cy;
                    screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                    int coin_x = (int)roundf(cx);
                    int coin_y = (int)roundf(cy);
                    undo_ensure_baseline();
                    g_treasure_points[g_treasure_point_count].x = coin_x;
                    g_treasure_points[g_treasure_point_count].y = coin_y;
                    g_treasure_points[g_treasure_point_count].dist1 = 35;
                    snprintf(g_treasure_points[g_treasure_point_count].when_expr,
                             sizeof(g_treasure_points[g_treasure_point_count].when_expr), "%s", g_pending_coin_when);
                    g_pending_coin_when[0] = '\0';
                    g_hovered_coin_idx = g_treasure_point_count;
                    g_treasure_point_count++;
                    undo_snapshot_capture(g_picked_up_coin ? "Move Coin" : "Add Coin");
                }
                g_picked_up_coin = false;
                g_placing_coin = false;
                if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (g_placing_bgalpha && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (!g_placing_bgalpha_vector) {
                    /* Step 1: Click sets (X, Y) anchor and locks position, then activates vector selection */
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);

                    float cx, cy;
                    screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                    g_bgalpha_anchor_x = (int)roundf(cx);
                    g_bgalpha_anchor_y = (int)roundf(cy);
                    g_placing_bgalpha_vector = true;
                    g_bgalpha_pending_vx = 0;
                    g_bgalpha_pending_vy = 0;
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else {
                    /* Step 2: 2nd click confirms vector (vx, vy) and finalizes BackgroundAlpha */
                    if (g_bg_alpha_count < MAX_BG_ALPHAS) {
                        undo_ensure_baseline();
                        LevelBackgroundAlpha *ba = &g_bg_alphas[g_bg_alpha_count];
                        memset(ba, 0, sizeof(LevelBackgroundAlpha));
                        ba->x = g_bgalpha_anchor_x;
                        ba->y = g_bgalpha_anchor_y;
                        ba->vx = g_bgalpha_pending_vx;
                        ba->vy = g_bgalpha_pending_vy;
                        ba->pri = 0;
                        snprintf(ba->when_expr, sizeof(ba->when_expr), "%s", g_pending_bgalpha_when);
                        if (g_has_pending_bgalpha_img) {
                            ba->img = g_pending_bgalpha_img;
                            ba->has_img = true;
                            strncpy(ba->source_filepath, g_pending_bgalpha_filepath, sizeof(ba->source_filepath) - 1);
                            memset(&g_pending_bgalpha_img, 0, sizeof(CanvasImage));
                            g_has_pending_bgalpha_img = false;
                            g_pending_bgalpha_filepath[0] = '\0';
                        } else {
                            strncpy(ba->image_name, "quake", sizeof(ba->image_name) - 1);
                            if (g_canvas_folder[0] && resolve_bgalpha_image_in_folder(g_canvas_folder, ba->image_name, &ba->img)) {
                                ba->has_img = true;
                            }
                        }
                        bgalpha_generate_masks(ba);
                        g_hovered_bgalpha_idx = g_bg_alpha_count;
                        g_bg_alpha_count++;
                        sync_bgalpha_image_names();
                        deselect_all_objects();
                        g_bg_alphas[g_bg_alpha_count - 1].selected = true;
                        g_selected_bgalpha_idx = g_bg_alpha_count - 1;
                        undo_snapshot_capture(g_picked_up_bgalpha ? "Move Background Alpha" : "Add Background Alpha");
                    }
                    g_picked_up_bgalpha = false;
                    g_placing_bgalpha = false;
                    g_placing_bgalpha_vector = false;
                    free_pending_bgalpha();
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            if (g_placing_cutout && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (g_cutout_count < MAX_CUTOUTS) {
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);

                    float cx, cy;
                    screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                    int cut_x = (int)roundf(cx);
                    int cut_y = (int)roundf(cy);

                    undo_ensure_baseline();
                    LevelCutout *co = &g_cutouts[g_cutout_count];
                    memset(co, 0, sizeof(LevelCutout));
                    co->x = cut_x;
                    co->y = cut_y;
                    co->pri = g_overlay_current_prio;
                    co->xml_order = (g_picked_up_cutout && g_pending_cutout_xml_order >= 0)
                                    ? g_pending_cutout_xml_order : overlay_next_xml_order();
                    co->blend_mode = g_pending_cutout_blend_mode;
                    snprintf(co->when_expr, sizeof(co->when_expr), "%s", g_pending_cutout_when);
                    if (g_has_pending_cutout_img) {
                        co->img = g_pending_cutout_img;
                        co->has_img = true;
                        strncpy(co->source_filepath, g_pending_cutout_filepath, sizeof(co->source_filepath) - 1);
                        co->hbm_mask_light = g_pending_cutout_mask_light;
                        co->hdc_mask_light = g_pending_cutout_hdc_light;
                        co->hbm_mask_dark  = g_pending_cutout_mask_dark;
                        co->hdc_mask_dark  = g_pending_cutout_hdc_dark;
                        co->mask_light_bits = NULL;
                        co->mask_dark_bits  = NULL;
                        co->mask_w = 0;
                        co->mask_h = 0;
                        co->mask_dirty_light = false;
                        co->mask_dirty_dark  = false;

                        memset(&g_pending_cutout_img, 0, sizeof(CanvasImage));
                        g_has_pending_cutout_img = false;
                        g_pending_cutout_mask_light = NULL;
                        g_pending_cutout_hdc_light  = NULL;
                        g_pending_cutout_mask_dark  = NULL;
                        g_pending_cutout_hdc_dark   = NULL;
                        g_pending_cutout_filepath[0] = '\0';
                    } else {
                        strncpy(co->image_name, "tunnel", sizeof(co->image_name) - 1);
                        if (g_canvas_folder[0] && resolve_cutout_image_in_folder(g_canvas_folder, co->image_name, &co->img)) {
                            co->has_img = true;
                        }
                        cutout_generate_masks(co);
                    }
                    g_hovered_cutout_idx = g_cutout_count;
                    g_cutout_count++;
                    sync_cutout_image_names();
                    g_selected_cutout_idx = g_cutout_count - 1;
                    g_overlay_active_tab = 0;
                    undo_snapshot_capture(g_picked_up_cutout ? "Move Cutout" : "Add Cutout Overlay");
                }
                g_picked_up_cutout = false;
                g_placing_cutout = false;
                free_pending_cutout();
                if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (g_placing_sprite && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (g_sprite_count < MAX_SPRITES) {
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);

                    float cx, cy;
                    screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                    int spr_x = (int)roundf(cx);
                    int spr_y = (int)roundf(cy);

                    undo_ensure_baseline();
                    LevelSprite *sp = &g_sprites[g_sprite_count];
                    memset(sp, 0, sizeof(LevelSprite));
                    sp->x = spr_x;
                    sp->y = spr_y;
                    sp->pri = g_overlay_current_prio;
                    sp->xml_order = (g_picked_up_sprite && g_pending_sprite_xml_order >= 0)
                                    ? g_pending_sprite_xml_order : overlay_next_xml_order();
                    sp->blend_mode = g_pending_sprite_blend_mode;
                    sp->opacity = (g_pending_sprite_opacity < 0.0f) ? 0.0f
                                : ((g_pending_sprite_opacity > 1.0f) ? 1.0f : g_pending_sprite_opacity);
                    snprintf(sp->when_expr, sizeof(sp->when_expr), "%s", g_pending_sprite_when);
                    if (g_has_pending_sprite_img) {
                        sp->img = g_pending_sprite_img;
                        sp->has_img = true;
                        strncpy(sp->source_filepath, g_pending_sprite_filepath, sizeof(sp->source_filepath) - 1);

                        memset(&g_pending_sprite_img, 0, sizeof(CanvasImage));
                        g_has_pending_sprite_img = false;
                        g_pending_sprite_filepath[0] = '\0';
                    } else {
                        strncpy(sp->image_name, "sprite", sizeof(sp->image_name) - 1);
                        if (g_canvas_folder[0] && resolve_sprite_image_in_folder(g_canvas_folder, sp->image_name, &sp->img)) {
                            sp->has_img = true;
                        }
                    }
                    g_hovered_sprite_idx = g_sprite_count;
                    g_sprite_count++;
                    sync_sprite_image_names();
                    g_selected_sprite_idx = g_sprite_count - 1;
                    g_overlay_active_tab = 1;
                    undo_snapshot_capture(g_picked_up_sprite ? "Move Sprite" : "Add Sprite Decoration");
                }
                g_picked_up_sprite = false;
                g_placing_sprite = false;
                free_pending_sprite();
                if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            /* 1. Hit-test Top-Left Overlay Guide HUD & Top-Right Overlay Tools HUD when Overlay Mode is ON */
            if (g_mode_overlay && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                /* Hit-test Top-Left Overlay Guide HUD */
                RECT rc_guide;
                get_top_left_overlay_guide_hud_rect(work_h, &rc_guide);
                if (mx >= rc_guide.left && mx <= rc_guide.right && my >= rc_guide.top && my <= rc_guide.bottom) {
                    if (g_hud_overlay_guide_collapsed) {
                        g_hud_overlay_guide_collapsed = false;
                        g_hud_overlay_guide_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_guide.left;
                        int rel_y = my - rc_guide.top;
                        int tl_w = rc_guide.right - rc_guide.left;
                        if (rel_y <= 26 && rel_x >= tl_w - 24) {
                            g_hud_overlay_guide_collapsed = true;
                            g_hud_overlay_guide_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_overlay_guide_hud_max_scroll(work_h);
                            if (max_s > 0 && get_overlay_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_ov_guide_thumb = true;
                                    g_drag_ov_guide_mouse_start_y = my;
                                    g_drag_ov_guide_scroll_start = g_hud_overlay_guide_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_overlay_guide_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_ov_guide_thumb = true;
                                        g_drag_ov_guide_mouse_start_y = my;
                                        g_drag_ov_guide_scroll_start = g_hud_overlay_guide_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else if (max_s > 0) {
                                g_is_dragging_ov_guide_bg = true;
                                g_drag_ov_guide_bg_mouse_start_y = my;
                                g_drag_ov_guide_bg_scroll_start = g_hud_overlay_guide_scroll_y;
                                SetCapture(hwnd);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* Hit-test Top-Right Overlay Tools HUD */
                RECT rc_ov;
                get_top_right_overlay_hud_rect(client_w, work_h, &rc_ov);
                if (mx >= rc_ov.left && mx <= rc_ov.right && my >= rc_ov.top && my <= rc_ov.bottom) {
                    if (g_hud_overlay_collapsed) {
                        g_hud_overlay_collapsed = false;
                        g_hud_overlay_tools_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_ov.left;
                        int rel_y = my - rc_ov.top;
                        int tr_w = rc_ov.right - rc_ov.left;

                        if (rel_x >= tr_w - 24 && rel_y <= 24) {
                            /* Collapse button [^] */
                            g_hud_overlay_collapsed = true;
                            g_hud_overlay_tools_scroll_y = 0;
                            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_overlay_tools_hud_max_scroll(work_h);
                            if (max_s > 0 && get_overlay_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_ov_tools_thumb = true;
                                    g_drag_ov_tools_mouse_start_y = my;
                                    g_drag_ov_tools_scroll_start = g_hud_overlay_tools_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_overlay_tools_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_ov_tools_thumb = true;
                                        g_drag_ov_tools_mouse_start_y = my;
                                        g_drag_ov_tools_scroll_start = g_hud_overlay_tools_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else {
                                int content_y = rel_y + g_hud_overlay_tools_scroll_y;
                                POINT pt_c = { rel_x, content_y };
                                ZupatherClayOverlayToolsLayout ov_clay;
                                get_overlay_tools_clay_layout(work_h, &ov_clay);

                                bool hit_btn = false;
                                if (PtInRect(&ov_clay.rc_view_cutout, pt_c)) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_CUTOUT, 0), 0);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_view_sprite, pt_c)) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_SPRITE, 0), 0);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_view_bgalpha, pt_c)) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_BGALPHA, 0), 0);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_view_animate_media, pt_c)) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ANIMATE_MEDIA, 0), 0);
                                    return 0;
                                } else if (ov_clay.rc_var_toggle_btn.right > ov_clay.rc_var_toggle_btn.left && PtInRect(&ov_clay.rc_var_toggle_btn, pt_c)) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_VAR_TOGGLE, 0), 0);
                                    return 0;
                                }
                                for (int vi = 0; vi < ov_clay.variant_row_count; ++vi) {
                                    if (PtInRect(&ov_clay.rc_var_rows[vi], pt_c)) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_VAR_BASE + vi, 0), 0);
                                        return 0;
                                    }
                                }
                                if (PtInRect(&ov_clay.rc_btn_bgalpha, pt_c)) {
                                    hit_btn = true;
                                    trigger_add_bgalpha(hwnd);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_btn_sprite, pt_c)) {
                                    hit_btn = true;
                                    trigger_add_sprite(hwnd);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_btn_cutout, pt_c)) {
                                    hit_btn = true;
                                    trigger_add_cutout(hwnd);
                                    return 0;
                                } else if (ov_clay.rc_btn_replace_img.right > ov_clay.rc_btn_replace_img.left && PtInRect(&ov_clay.rc_btn_replace_img, pt_c)) {
                                    hit_btn = true;
                                    trigger_replace_selected_overlay_image(hwnd);
                                    return 0;
                                } else if (PtInRect(&ov_clay.rc_btn_variable, pt_c)) {
                                    hit_btn = true;
                                    toggle_overlay_variable_mode(hwnd);
                                    return 0;
                                } else if (ov_clay.rc_prio_edit.right > ov_clay.rc_prio_edit.left && PtInRect(&ov_clay.rc_prio_edit, pt_c)) {
                                    hit_btn = true;
                                    if (g_edit_prio && IsWindowVisible(g_edit_prio)) {
                                        SetFocus(g_edit_prio);
                                        SendMessage(g_edit_prio, EM_SETSEL, 0, -1);
                                    }
                                    return 0;
                                } else if (ov_clay.rc_vx_box.right > ov_clay.rc_vx_box.left && PtInRect(&ov_clay.rc_vx_box, pt_c)) {
                                    int sel_ba = get_active_selected_bgalpha_idx();
                                    if (g_mode_overlay && sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                                        LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                                        hit_btn = true;
                                        undo_ensure_baseline();
                                        if (ba->vx == 0) ba->vx = 1;
                                        else if (ba->vx == 1) ba->vx = -1;
                                        else ba->vx = 0;
                                        if (g_placing_bgalpha_vector) g_bgalpha_pending_vx = ba->vx;
                                        undo_snapshot_capture("Adjust BgAlpha Velocity");
                                        InvalidateRect(hwnd, NULL, FALSE);
                                        update_status_bar();
                                        return 0;
                                    }
                                } else if (ov_clay.rc_vy_box.right > ov_clay.rc_vy_box.left && PtInRect(&ov_clay.rc_vy_box, pt_c)) {
                                    int sel_ba = get_active_selected_bgalpha_idx();
                                    if (g_mode_overlay && sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                                        LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                                        hit_btn = true;
                                        undo_ensure_baseline();
                                        if (ba->vy == 0) ba->vy = 1;
                                        else if (ba->vy == 1) ba->vy = -1;
                                        else ba->vy = 0;
                                        if (g_placing_bgalpha_vector) g_bgalpha_pending_vy = ba->vy;
                                        undo_snapshot_capture("Adjust BgAlpha Velocity");
                                        InvalidateRect(hwnd, NULL, FALSE);
                                        update_status_bar();
                                        return 0;
                                    }
                                } else if (ov_clay.rc_blend_btn.right > ov_clay.rc_blend_btn.left && PtInRect(&ov_clay.rc_blend_btn, pt_c)) {
                                    hit_btn = true;
                                    POINT pt = { rc_ov.left + ov_clay.rc_blend_btn.left, rc_ov.top + (ov_clay.rc_blend_btn.bottom - g_hud_overlay_tools_scroll_y) };
                                    ClientToScreen(hwnd, &pt);
                                    show_blend_mode_popup_menu(hwnd, pt.x, pt.y, false);
                                    return 0;
                                } else if (ov_clay.rc_opacity_val.right > ov_clay.rc_opacity_val.left && PtInRect(&ov_clay.rc_opacity_val, pt_c)) {
                                    hit_btn = true;
                                    if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
                                        SetFocus(g_edit_overlay_opacity);
                                        SendMessage(g_edit_overlay_opacity, EM_SETSEL, 0, -1);
                                    }
                                    return 0;
                                } else if (ov_clay.rc_opacity_slider.right > ov_clay.rc_opacity_slider.left &&
                                           content_y >= ov_clay.rc_opacity_slider.top && content_y <= ov_clay.rc_opacity_slider.bottom &&
                                           rel_x >= ov_clay.rc_opacity_slider.left && rel_x <= ov_clay.rc_opacity_slider.right) {
                                    hit_btn = true;
                                    int sx0 = ov_clay.rc_opacity_slider.left + 6;
                                    int sx1 = ov_clay.rc_opacity_slider.right - 6;
                                    float ratio = (sx1 > sx0) ? ((float)(rel_x - sx0) / (float)(sx1 - sx0)) : 1.0f;
                                    ratio = fmaxf(0.0f, fminf(1.0f, ratio));
                                    float op = roundf(ratio * 100.0f) / 100.0f;
                                    undo_ensure_baseline();
                                    apply_selected_overlay_opacity(op, false);
                                    g_is_dragging_opacity_slider = true;
                                    SetCapture(hwnd);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    update_status_bar();
                                    return 0;
                                } else if (ov_clay.rc_var_btn.right > ov_clay.rc_var_btn.left && PtInRect(&ov_clay.rc_var_btn, pt_c)) {
                                    hit_btn = true;
                                    POINT pt = { rc_ov.left + ov_clay.rc_var_btn.left, rc_ov.top + (ov_clay.rc_var_btn.bottom - g_hud_overlay_tools_scroll_y) };
                                    ClientToScreen(hwnd, &pt);
                                    show_element_variant_popup_menu(hwnd, pt.x, pt.y);
                                    return 0;
                                }

                                if (!hit_btn && max_s > 0) {
                                    g_is_dragging_ov_tools_bg = true;
                                    g_drag_ov_tools_bg_mouse_start_y = my;
                                    g_drag_ov_tools_bg_scroll_start = g_hud_overlay_tools_scroll_y;
                                    SetCapture(hwnd);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            /* 1b. Hit-test Top-Left Element Guide HUD & Top-Right Element Tools HUD when Element Mode is ON */
            if (g_mode_element && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                /* Hit-test Top-Left Element Guide HUD */
                RECT rc_guide;
                get_top_left_element_guide_hud_rect(work_h, &rc_guide);
                if (mx >= rc_guide.left && mx <= rc_guide.right && my >= rc_guide.top && my <= rc_guide.bottom) {
                    if (g_hud_element_guide_collapsed) {
                        g_hud_element_guide_collapsed = false;
                        g_hud_element_guide_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_guide.left;
                        int rel_y = my - rc_guide.top;
                        int tl_w = rc_guide.right - rc_guide.left;
                        if (rel_y <= 26 && rel_x >= tl_w - 24) {
                            g_hud_element_guide_collapsed = true;
                            g_hud_element_guide_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_element_guide_hud_max_scroll(work_h);
                            if (max_s > 0 && get_element_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_el_guide_thumb = true;
                                    g_drag_el_guide_mouse_start_y = my;
                                    g_drag_el_guide_scroll_start = g_hud_element_guide_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_element_guide_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_el_guide_thumb = true;
                                        g_drag_el_guide_mouse_start_y = my;
                                        g_drag_el_guide_scroll_start = g_hud_element_guide_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else if (max_s > 0) {
                                g_is_dragging_el_guide_bg = true;
                                g_drag_el_guide_bg_mouse_start_y = my;
                                g_drag_el_guide_bg_scroll_start = g_hud_element_guide_scroll_y;
                                SetCapture(hwnd);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* Hit-test Top-Right Element Tools HUD */
                RECT rc_el;
                get_top_right_element_hud_rect(client_w, work_h, &rc_el);
                if (mx >= rc_el.left && mx <= rc_el.right && my >= rc_el.top && my <= rc_el.bottom) {
                    if (g_hud_element_collapsed) {
                        g_hud_element_collapsed = false;
                        g_hud_element_tools_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_el.left;
                        int rel_y = my - rc_el.top;
                        int tr_w = rc_el.right - rc_el.left;

                        if (rel_x >= tr_w - 24 && rel_y <= 24) {
                            /* Collapse button [^] */
                            g_hud_element_collapsed = true;
                            g_hud_element_tools_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_element_tools_hud_max_scroll(work_h);
                            if (max_s > 0 && get_element_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_el_tools_thumb = true;
                                    g_drag_el_tools_mouse_start_y = my;
                                    g_drag_el_tools_scroll_start = g_hud_element_tools_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_element_tools_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_el_tools_thumb = true;
                                        g_drag_el_tools_mouse_start_y = my;
                                        g_drag_el_tools_scroll_start = g_hud_element_tools_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else {
                                int content_y = rel_y + g_hud_element_tools_scroll_y;
                                bool hit_btn = false;
                                if (rel_x >= 6 && rel_x <= tr_w - 8) {
                                    int vy0 = ELEMENT_HUD_VIEWS_HDR_Y + 18;
                                    if (content_y >= vy0 && content_y < vy0 + ELEMENT_HUD_VIEW_ROW_H) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_FROG, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + ELEMENT_HUD_VIEW_ROW_H && content_y < vy0 + ELEMENT_HUD_VIEW_ROW_H * 2) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_COIN, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + ELEMENT_HUD_VIEW_ROW_H * 2 && content_y < vy0 + ELEMENT_HUD_VIEW_ROW_H * 3) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ANIMATE_MEDIA, 0), 0);
                                        return 0;
                                    }
                                }
                                int top_y = ELEMENT_HUD_TOOLS_TOP_Y;
                                int mid_l = tr_w / 2 - 3;
                                int mid_r = tr_w / 2 + 3;
                                if (content_y >= top_y && content_y <= top_y + 22) {
                                    /* Row 1: Left: [+ Frog], Right: [+ Coin] */
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_FROG, BN_CLICKED), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_COIN, BN_CLICKED), 0);
                                        return 0;
                                    }
                                }

                                if (!hit_btn && max_s > 0) {
                                    g_is_dragging_el_tools_bg = true;
                                    g_drag_el_tools_bg_mouse_start_y = my;
                                    g_drag_el_tools_bg_scroll_start = g_hud_element_tools_scroll_y;
                                    SetCapture(hwnd);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            /* Hit-test Top-Left Preview Guide HUD & Top-Right Canvas Info HUD when in Preview Mode (all edit modes OFF) */
            if (!g_mode_canvas && !g_mode_element && !g_mode_curve && !g_mode_overlay && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                /* Hit-test Top-Left Preview Guide HUD */
                RECT rc_guide;
                get_top_left_preview_guide_hud_rect(work_h, &rc_guide);
                if (mx >= rc_guide.left && mx <= rc_guide.right && my >= rc_guide.top && my <= rc_guide.bottom) {
                    if (g_hud_preview_guide_collapsed) {
                        g_hud_preview_guide_collapsed = false;
                        g_hud_preview_guide_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_guide.left;
                        int rel_y = my - rc_guide.top;
                        int tl_w = rc_guide.right - rc_guide.left;
                        if (rel_y <= 26 && rel_x >= tl_w - 24) {
                            g_hud_preview_guide_collapsed = true;
                            g_hud_preview_guide_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_preview_guide_hud_max_scroll(work_h);
                            if (max_s > 0 && get_preview_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_prev_guide_thumb = true;
                                    g_drag_prev_guide_mouse_start_y = my;
                                    g_drag_prev_guide_scroll_start = g_hud_preview_guide_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_preview_guide_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_prev_guide_thumb = true;
                                        g_drag_prev_guide_mouse_start_y = my;
                                        g_drag_prev_guide_scroll_start = g_hud_preview_guide_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else if (max_s > 0) {
                                g_is_dragging_prev_guide_bg = true;
                                g_drag_prev_guide_bg_mouse_start_y = my;
                                g_drag_prev_guide_bg_scroll_start = g_hud_preview_guide_scroll_y;
                                SetCapture(hwnd);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* Hit-test Top-Right Map Attribute HUD */
                RECT rc_pv;
                get_top_right_preview_hud_rect(client_w, work_h, &rc_pv);
                if (mx >= rc_pv.left && mx <= rc_pv.right && my >= rc_pv.top && my <= rc_pv.bottom) {
                    if (g_hud_preview_info_collapsed) {
                        g_hud_preview_info_collapsed = false;
                        g_hud_preview_info_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_pv.left;
                        int rel_y = my - rc_pv.top;
                        int tr_w = rc_pv.right - rc_pv.left;
                        if (rel_y <= 26 && rel_x >= tr_w - 24) {
                            g_hud_preview_info_collapsed = true;
                            g_hud_preview_info_scroll_y = 0;
                            hide_all_map_attr_edits();
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_preview_hud_max_scroll(work_h);
                            if (max_s > 0 && get_preview_hud_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_prev_info_thumb = true;
                                    g_drag_prev_info_mouse_start_y = my;
                                    g_drag_prev_info_scroll_start = g_hud_preview_info_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_preview_info_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_prev_info_thumb = true;
                                        g_drag_prev_info_mouse_start_y = my;
                                        g_drag_prev_info_scroll_start = g_hud_preview_info_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else {
                                MapAttrHitTarget hit = hit_test_map_attr_hud(rel_x, rel_y, tr_w);
                                bool hit_btn = false;

                                if (hit != MAP_ATTR_HIT_NONE) {
                                    hit_btn = true;
                                    switch (hit) {
                                        case MAP_ATTR_HIT_VIEW_GRID:
                                            SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_GRID, 0), 0);
                                            return 0;
                                        case MAP_ATTR_HIT_VIEW_ROLLING_BALLS:
                                            SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ROLLING_BALLS, 0), 0);
                                            return 0;
                                        case MAP_ATTR_HIT_VIEW_3D_BALLS:
                                            SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_3D_BALLS, 0), 0);
                                            return 0;
                                        case MAP_ATTR_HIT_VIEW_COLORBLIND:
                                            SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_COLORBLIND, 0), 0);
                                            return 0;
                                        case MAP_ATTR_HIT_VIEW_ANIMATE_MEDIA:
                                            SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ANIMATE_MEDIA, 0), 0);
                                            return 0;

                                        case MAP_ATTR_HIT_CHECK_SKULLROT: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_skullrot;
                                            bool clicked_box = (rel_x >= tr_w - 70);
                                            if (clicked_box && on) {
                                                if (g_edit_map_skullrot) { SetFocus(g_edit_map_skullrot); SendMessage(g_edit_map_skullrot, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_SKULLROT, next, NULL, eff.skullrot, 0, false);
                                                undo_snapshot_capture(next ? "Enable Skull Rotation" : "Disable Skull Rotation");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_map_skullrot) { SetFocus(g_edit_map_skullrot); SendMessage(g_edit_map_skullrot, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_SPACE: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            if (!eff.is_space) {
                                                const char *space_warn =
                                                    "Enabling space=\"true\" converts this level into a procedural scrolling nebula arena in Zuma Deluxe.\r\n\r\n"
                                                    "CRITICAL: The following attributes and visual layers will be IGNORED or overridden by the Zuma game engine:\r\n\r\n"
                                                    " * Background Graphic (image): Completely ignored. Zuma replaces it with a procedural field of 1,000 stars and a scrolling nebula (nebula1).\r\n"
                                                    " * Background Color (bgcolor): Ignored. Zuma forces the cosmic space void.\r\n"
                                                    " * Hue Rotation (huerot): Ignored for background rendering.\r\n"
                                                    " * BackgroundAlpha Cutouts: Static atmospheric and earthquake layers will not render against the space starfield.\r\n"
                                                    " * Cutout Layers: May float awkwardly over dynamic space particles.\r\n"
                                                    " * Sprite Layers: Ignored or may float awkwardly over dynamic space particles.\r\n\r\n"
                                                    "Do you want to enable Scrolling Nebula (space) mode?";
                                                int res = show_themed_choice_dialog_ex(hwnd, "Space Mode Warning", "Procedural Scrolling Nebula Activated", space_warn, "Enable Space", "Cancel", NULL, 600, 420);
                                                if (res == 1) {
                                                    undo_ensure_baseline();
                                                    zupather_set_active_variant_attr(EVF_SPACE, true, NULL, 0.0f, 0, true);
                                                    undo_snapshot_capture("Enable Space Mode");
                                                }
                                            } else {
                                                undo_ensure_baseline();
                                                zupather_set_active_variant_attr(EVF_SPACE, false, NULL, 0.0f, 0, false);
                                                undo_snapshot_capture("Disable Space Mode");
                                            }
                                            sync_all_map_attr_edits_from_state_force(true);
                                            invalidate_hud_cache();
                                            InvalidateRect(hwnd, NULL, FALSE);
                                            update_status_bar();
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_DRAWCURVE: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            undo_ensure_baseline();
                                            zupather_set_active_variant_attr(EVF_DRAWCURVE, !eff.has_drawcurve, NULL, 0.0f, 0, !eff.has_drawcurve);
                                            undo_snapshot_capture("Toggle drawcurve");
                                            invalidate_hud_cache();
                                            InvalidateRect(hwnd, NULL, FALSE);
                                            update_status_bar();
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_DRAWTUNNELS: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            undo_ensure_baseline();
                                            zupather_set_active_variant_attr(EVF_DRAWTUNNELS, !eff.has_drawtunnels, NULL, 0.0f, 0, !eff.has_drawtunnels);
                                            undo_snapshot_capture("Toggle drawtunnels");
                                            invalidate_hud_cache();
                                            InvalidateRect(hwnd, NULL, FALSE);
                                            update_status_bar();
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_CURVECOLOR: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_curvecolor;
                                            bool clicked_box = (rel_x >= tr_w - 82);
                                            if (clicked_box && on) {
                                                if (g_edit_dev_curvecolor) { SetFocus(g_edit_dev_curvecolor); SendMessage(g_edit_dev_curvecolor, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_CURVECOLOR, next, eff.curvecolor, 0.0f, 0, false);
                                                undo_snapshot_capture("Toggle curvecolor");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_dev_curvecolor) { SetFocus(g_edit_dev_curvecolor); SendMessage(g_edit_dev_curvecolor, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_BGCOLOR: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_bgcolor;
                                            bool clicked_box = (rel_x >= tr_w - 82);
                                            if (clicked_box && on) {
                                                if (g_edit_dev_bgcolor) { SetFocus(g_edit_dev_bgcolor); SendMessage(g_edit_dev_bgcolor, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_BGCOLOR, next, eff.bgcolor, 0.0f, 0, false);
                                                undo_snapshot_capture("Toggle bgcolor");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_dev_bgcolor) { SetFocus(g_edit_dev_bgcolor); SendMessage(g_edit_dev_bgcolor, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_DESTROYALL: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            undo_ensure_baseline();
                                            zupather_set_active_variant_attr(EVF_DESTROYALL, !eff.has_destroyall, NULL, 0.0f, 0, !eff.has_destroyall);
                                            undo_snapshot_capture("Toggle destroyall");
                                            invalidate_hud_cache();
                                            InvalidateRect(hwnd, NULL, FALSE);
                                            update_status_bar();
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_HUEROT: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_huerot;
                                            bool clicked_box = (rel_x >= tr_w - 70);
                                            if (clicked_box && on) {
                                                if (g_edit_dev_huerot) { SetFocus(g_edit_dev_huerot); SendMessage(g_edit_dev_huerot, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_HUEROT, next, NULL, eff.huerot, 0, false);
                                                undo_snapshot_capture("Toggle huerot");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_dev_huerot) { SetFocus(g_edit_dev_huerot); SendMessage(g_edit_dev_huerot, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_TREASUREFREQ: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_treasurefreq;
                                            bool clicked_box = (rel_x >= tr_w - 70);
                                            if (clicked_box && on) {
                                                if (g_edit_dev_treasurefreq) { SetFocus(g_edit_dev_treasurefreq); SendMessage(g_edit_dev_treasurefreq, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_TREASUREFRQ, next, NULL, 0.0f, eff.treasurefreq, false);
                                                undo_snapshot_capture("Toggle treasurefreq");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_dev_treasurefreq) { SetFocus(g_edit_dev_treasurefreq); SendMessage(g_edit_dev_treasurefreq, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        case MAP_ATTR_HIT_CHECK_PARTIME: {
                                            ZpEffectiveMapAttrs eff; zupather_get_effective_map_attrs(&eff);
                                            bool on = eff.has_partime;
                                            bool clicked_box = (rel_x >= tr_w - 70);
                                            if (clicked_box && on) {
                                                if (g_edit_dev_partime) { SetFocus(g_edit_dev_partime); SendMessage(g_edit_dev_partime, EM_SETSEL, 0, -1); }
                                            } else {
                                                undo_ensure_baseline();
                                                bool next = clicked_box ? true : !on;
                                                zupather_set_active_variant_attr(EVF_PARTIME, next, NULL, 0.0f, eff.partime, false);
                                                undo_snapshot_capture("Toggle partime");
                                                sync_all_map_attr_edits_from_state_force(true);
                                                invalidate_hud_cache();
                                                if (next && g_edit_dev_partime) { SetFocus(g_edit_dev_partime); SendMessage(g_edit_dev_partime, EM_SETSEL, 0, -1); }
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                            }
                                            return 0;
                                        }

                                        default:
                                            break;
                                    }
                                }

                                if (!hit_btn && max_s > 0) {
                                    g_is_dragging_prev_info_bg = true;
                                    g_drag_prev_info_bg_mouse_start_y = my;
                                    g_drag_prev_info_bg_scroll_start = g_hud_preview_info_scroll_y;
                                    SetCapture(hwnd);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            /* 1b2. Hit-test Top-Left Canvas Guide HUD & Top-Right Canvas Tools HUD when Canvas Mode is ON */
            if (g_mode_canvas && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                /* Hit-test Top-Left Canvas Guide HUD */
                RECT rc_guide;
                get_top_left_canvas_guide_hud_rect(work_h, &rc_guide);
                if (mx >= rc_guide.left && mx <= rc_guide.right && my >= rc_guide.top && my <= rc_guide.bottom) {
                    if (g_hud_canvas_guide_collapsed) {
                        g_hud_canvas_guide_collapsed = false;
                        g_hud_canvas_guide_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_guide.left;
                        int rel_y = my - rc_guide.top;
                        int tl_w = rc_guide.right - rc_guide.left;
                        if (rel_y <= 26 && rel_x >= tl_w - 24) {
                            g_hud_canvas_guide_collapsed = true;
                            g_hud_canvas_guide_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_canvas_guide_hud_max_scroll(work_h);
                            if (max_s > 0 && get_canvas_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_cv_guide_thumb = true;
                                    g_drag_cv_guide_mouse_start_y = my;
                                    g_drag_cv_guide_scroll_start = g_hud_canvas_guide_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_canvas_guide_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_cv_guide_thumb = true;
                                        g_drag_cv_guide_mouse_start_y = my;
                                        g_drag_cv_guide_scroll_start = g_hud_canvas_guide_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else if (max_s > 0) {
                                g_is_dragging_cv_guide_bg = true;
                                g_drag_cv_guide_bg_mouse_start_y = my;
                                g_drag_cv_guide_bg_scroll_start = g_hud_canvas_guide_scroll_y;
                                SetCapture(hwnd);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* Hit-test Top-Right Canvas Tools HUD */
                RECT rc_cv;
                get_top_right_canvas_hud_rect(client_w, work_h, &rc_cv);
                if (mx >= rc_cv.left && mx <= rc_cv.right && my >= rc_cv.top && my <= rc_cv.bottom) {
                    if (g_hud_canvas_collapsed) {
                        g_hud_canvas_collapsed = false;
                        g_hud_canvas_tools_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_cv.left;
                        int rel_y = my - rc_cv.top;
                        int tr_w = rc_cv.right - rc_cv.left;
                        if (rel_y <= 26 && rel_x >= tr_w - 24) {
                            g_hud_canvas_collapsed = true;
                            g_hud_canvas_tools_scroll_y = 0;
                            if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
                            if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_canvas_tools_hud_max_scroll(work_h);
                            if (max_s > 0 && get_canvas_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_cv_tools_thumb = true;
                                    g_drag_cv_tools_mouse_start_y = my;
                                    g_drag_cv_tools_scroll_start = g_hud_canvas_tools_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_canvas_tools_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_cv_tools_thumb = true;
                                        g_drag_cv_tools_mouse_start_y = my;
                                        g_drag_cv_tools_scroll_start = g_hud_canvas_tools_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else {
                                int content_y = rel_y + g_hud_canvas_tools_scroll_y;
                                bool hit_btn = false;

                                /* Views Category Checkboxes */
                                if (rel_x >= 6 && rel_x <= tr_w - 8) {
                                    int vy0 = CANVAS_HUD_VIEWS_HDR_Y + 18;
                                    if (content_y >= vy0 && content_y < vy0 + CANVAS_HUD_VIEW_ROW_H) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_GRID, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + CANVAS_HUD_VIEW_ROW_H && content_y < vy0 + CANVAS_HUD_VIEW_ROW_H * 2) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ANIMATE_MEDIA, 0), 0);
                                        return 0;
                                    }
                                }

                                int cv_cy = content_y - (CANVAS_HUD_TOOLS_TOP_Y - 26);
                                int mid_l = tr_w / 2 - 3;
                                int mid_r = tr_w / 2 + 3;

                                /* Set Button */
                                if (cv_cy >= 46 && cv_cy <= 70 && rel_x >= tr_w - 82 && rel_x <= tr_w - 8) {
                                    hit_btn = true;
                                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_APPLY, BN_CLICKED), 0);
                                    return 0;
                                }

                                /* Presets */
                                if (cv_cy >= 76 && cv_cy <= 98) {
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_PRESET_640, BN_CLICKED), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_PRESET_800, BN_CLICKED), 0);
                                        return 0;
                                    }
                                } else if (cv_cy >= 102 && cv_cy <= 124) {
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_PRESET_1200, BN_CLICKED), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_PRESET_1280, BN_CLICKED), 0);
                                        return 0;
                                    }
                                }

                                /* Background Image Buttons */
                                if (cv_cy >= 150 && cv_cy <= 172) {
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_CANVAS_CHANGE_IMG, 0), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_CANVAS_REMOVE_IMG, 0), 0);
                                        return 0;
                                    }
                                }

                                /* Fit Modes */
                                if (cv_cy >= 198 && cv_cy <= 220) {
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_FIT_ORIG, BN_CLICKED), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_FIT_FIT, BN_CLICKED), 0);
                                        return 0;
                                    }
                                } else if (cv_cy >= 224 && cv_cy <= 246) {
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_FIT_FILL, BN_CLICKED), 0);
                                        return 0;
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CV_FIT_STRETCH, BN_CLICKED), 0);
                                        return 0;
                                    }
                                }

                                /* Image Alignment 3x3 Grid */
                                if (cv_cy >= 274 && cv_cy <= 354) {
                                    int a_gap = 6;
                                    int a_start_x = 8;
                                    int a_btn_w = (tr_w - 16 - a_gap * 2) / 3;
                                    int col = -1;
                                    for (int c = 0; c < 3; ++c) {
                                        int ax0 = a_start_x + c * (a_btn_w + a_gap);
                                        int ax1 = (c == 2) ? (tr_w - 8) : (ax0 + a_btn_w);
                                        if (rel_x >= ax0 && rel_x <= ax1) { col = c; break; }
                                    }

                                    int row = -1;
                                    if (cv_cy >= 274 && cv_cy <= 298) row = 0;
                                    else if (cv_cy >= 302 && cv_cy <= 326) row = 1;
                                    else if (cv_cy >= 330 && cv_cy <= 354) row = 2;

                                    if (col >= 0 && row >= 0) {
                                        hit_btn = true;
                                        int btn_id = ID_BTN_CV_ALIGN_TL + (row * 3 + col);
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(btn_id, BN_CLICKED), 0);
                                        return 0;
                                    }
                                }

                                /* Affect Transform Checkbox Rows */
                                if (rel_x >= 8 && rel_x <= tr_w - 8) {
                                    if (cv_cy >= 406 && cv_cy <= 428) {
                                        hit_btn = true;
                                        g_cv_affect_element = !g_cv_affect_element;
                                        InvalidateRect(hwnd, NULL, FALSE);
                                        update_status_bar();
                                        return 0;
                                    } else if (cv_cy >= 432 && cv_cy <= 454) {
                                        hit_btn = true;
                                        g_cv_affect_curve = !g_cv_affect_curve;
                                        InvalidateRect(hwnd, NULL, FALSE);
                                        update_status_bar();
                                        return 0;
                                    } else if (cv_cy >= 458 && cv_cy <= 480) {
                                        hit_btn = true;
                                        g_cv_affect_overlay = !g_cv_affect_overlay;
                                        InvalidateRect(hwnd, NULL, FALSE);
                                        update_status_bar();
                                        return 0;
                                    }
                                }

                                if (!hit_btn && max_s > 0) {
                                    g_is_dragging_cv_tools_bg = true;
                                    g_drag_cv_tools_bg_mouse_start_y = my;
                                    g_drag_cv_tools_bg_scroll_start = g_hud_canvas_tools_scroll_y;
                                    SetCapture(hwnd);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* Hit-test Canvas Handles (8 arrow handles + Center Move) */
                bool is_ctrl_cv  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool is_shift_cv = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                bool is_alt_cv   = (GetKeyState(VK_MENU) & 0x8000) != 0;
                bool is_select_modifier_cv = is_ctrl_cv || (is_alt_cv && is_shift_cv);

                if (!is_select_modifier_cv) {
                    CanvasHandleType ht = hit_test_canvas_handles(client_w, work_h, mx, my);
                    if (ht != CANVAS_HANDLE_NONE) {
                        if (!g_canvas_handle_selected[ht]) {
                            deselect_all_canvas_handles();
                            g_canvas_handle_selected[ht] = true;
                        }
                        g_drag_canvas_handle = ht;
                        g_drag_start_w = g_canvas_w;
                        g_drag_start_h = g_canvas_h;
                        g_drag_start_mouse_sx = mx;
                        g_drag_start_mouse_sy = my;
                        s_drag_canvas_ctrl_pending = false;
                        s_drag_canvas_moved = false;

                        undo_ensure_baseline();
                        snapshot_canvas_drag_state();
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    } else if (is_any_canvas_handle_selected()) {
                        deselect_all_canvas_handles();
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                }
            }

            /* 1c. Adjusting BackgroundAlpha Vector confirmation on canvas click */
            if (g_placing_bgalpha_vector && g_editing_bgalpha_idx >= 0 && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (g_editing_bgalpha_idx >= 0 && g_editing_bgalpha_idx < g_bg_alpha_count) {
                    LevelBackgroundAlpha *ba = &g_bg_alphas[g_editing_bgalpha_idx];
                    ba->vx = g_bgalpha_pending_vx;
                    ba->vy = g_bgalpha_pending_vy;
                }
                g_placing_bgalpha_vector = false;
                g_editing_bgalpha_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            /* 1d. Adjusting Overlay Priority confirmation on canvas click */
            if (g_adjusting_overlay_priority && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                confirm_overlay_priority_adjustment(hwnd);
                return 0;
            }

            /* 1e. Overlay Mode: Ctrl + Alt + LMB Deep Selection / Cycle Overlapping Layers */
            if (g_mode_overlay && g_has_canvas && my >= TOOLBAR_HEIGHT &&
                (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                float cx, cy;
                screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);
                cycle_overlay_selection_at(hwnd, cx, cy);
                return 0;
            }

            /* 2. Selection Mode (Ctrl / Alt+Shift / Ctrl+Shift / Ctrl+Alt+Shift + LMB / Drag) or Pick-Up existing Objects */
            bool is_ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool is_alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
            bool is_select_modifier = is_ctrl || (is_alt && is_shift);

            if ((g_mode_overlay || g_mode_element || g_mode_canvas) && g_has_canvas && my >= TOOLBAR_HEIGHT && is_select_modifier) {
                MarqueeSelectMode mode = MARQUEE_MODE_REPLACE;
                if (is_ctrl && is_alt && is_shift)       mode = MARQUEE_MODE_TOGGLE;
                else if (!is_ctrl && is_alt && is_shift) mode = MARQUEE_MODE_SUBTRACT;
                else if (is_ctrl && is_shift && !is_alt) mode = MARQUEE_MODE_ADD;
                else if (is_ctrl && !is_shift && !is_alt) mode = MARQUEE_MODE_REPLACE;

                if (g_mode_canvas) {
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);

                    CanvasHandleType ht = hit_test_canvas_handles(client_w, work_h, mx, my);
                    if (ht != CANVAS_HANDLE_NONE) {
                        snapshot_canvas_handle_selection();
                        if (mode == MARQUEE_MODE_REPLACE) {
                            deselect_all_canvas_handles();
                            g_canvas_handle_selected[ht] = true;
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_canvas_handle_selected[ht] = true;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_canvas_handle_selected[ht] = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_canvas_handle_selected[ht] = !g_snap_canvas_handle_selected[ht];
                        }
                        if (is_ctrl && !is_alt) {
                            g_drag_canvas_handle = ht;
                            g_drag_start_w = g_canvas_w;
                            g_drag_start_h = g_canvas_h;
                            g_drag_start_mouse_sx = mx;
                            g_drag_start_mouse_sy = my;
                            s_drag_canvas_ctrl_pending = true;
                            s_drag_canvas_moved = false;
                            undo_ensure_baseline();
                            snapshot_canvas_drag_state();
                            SetCapture(hwnd);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }

                    snapshot_canvas_handle_selection();
                    g_obj_drag_state = OBJ_DRAG_MARQUEE;
                    g_obj_marquee_start_x = mx;
                    g_obj_marquee_start_y = my;
                    g_obj_marquee_cur_x   = mx;
                    g_obj_marquee_cur_y   = my;
                    g_obj_marquee_mode    = mode;

                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                snapshot_object_selection();
                g_obj_drag_state = OBJ_DRAG_MARQUEE;
                g_obj_marquee_start_x = mx;
                g_obj_marquee_start_y = my;
                g_obj_marquee_cur_x   = mx;
                g_obj_marquee_cur_y   = my;
                g_obj_marquee_mode    = mode;

                if (g_mode_overlay) {
                    if (g_hovered_cutout_idx >= 0 && g_hovered_cutout_idx < g_cutout_count && zupather_is_cutout_visible(g_hovered_cutout_idx)) {
                        int idx = g_hovered_cutout_idx;
                        if (mode == MARQUEE_MODE_REPLACE) {
                            bool was_already_sel = g_cutouts[idx].selected && (get_selected_object_count() == 1);
                            deselect_all_objects();
                            g_cutouts[idx].selected = true;
                            g_selected_cutout_idx = idx;
                            g_overlay_active_tab = 0;
                            g_overlay_current_prio = g_cutouts[idx].pri;
                            if (g_edit_prio) {
                                char buf[16];
                                snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                                g_in_prio_update = true;
                                SetWindowTextA(g_edit_prio, buf);
                                g_in_prio_update = false;
                            }
                            if (was_already_sel && is_ctrl && !is_shift && !is_alt) {
                                start_overlay_priority_adjustment(hwnd, 0, idx);
                            }
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_cutouts[idx].selected = true;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_cutouts[idx].selected = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_cutouts[idx].selected = !g_snap_cutout_selected[idx];
                        }
                    } else if (g_hovered_sprite_idx >= 0 && g_hovered_sprite_idx < g_sprite_count && zupather_is_sprite_visible(g_hovered_sprite_idx)) {
                        int idx = g_hovered_sprite_idx;
                        if (mode == MARQUEE_MODE_REPLACE) {
                            bool was_already_sel = g_sprites[idx].selected && (get_selected_object_count() == 1);
                            deselect_all_objects();
                            g_sprites[idx].selected = true;
                            g_selected_sprite_idx = idx;
                            g_overlay_active_tab = 1;
                            g_overlay_current_prio = g_sprites[idx].pri;
                            if (g_edit_prio) {
                                char buf[16];
                                snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                                g_in_prio_update = true;
                                SetWindowTextA(g_edit_prio, buf);
                                g_in_prio_update = false;
                            }
                            {
                                float opv = g_sprites[idx].opacity;
                                if (opv < 0.0f) opv = 0.0f;
                                if (opv > 1.0f) opv = 1.0f;
                                g_pending_sprite_opacity = opv;
                            }
                            if (was_already_sel && is_ctrl && !is_shift && !is_alt) {
                                start_overlay_priority_adjustment(hwnd, 1, idx);
                            }
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_sprites[idx].selected = true;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_sprites[idx].selected = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_sprites[idx].selected = !g_snap_sprite_selected[idx];
                        }
                    } else if (g_hovered_bgalpha_idx >= 0 && g_hovered_bgalpha_idx < g_bg_alpha_count && zupather_is_bgalpha_visible(g_hovered_bgalpha_idx)) {
                        int idx = g_hovered_bgalpha_idx;
                        if (mode == MARQUEE_MODE_REPLACE) {
                            bool was_already_sel = g_bg_alphas[idx].selected && (get_selected_object_count() == 1);
                            deselect_all_objects();
                            g_bg_alphas[idx].selected = true;
                            g_selected_bgalpha_idx = idx;
                            g_overlay_active_tab = 2;
                            if (was_already_sel && is_ctrl && !is_shift && !is_alt) {
                                LevelBackgroundAlpha *ba = &g_bg_alphas[idx];
                                int img_w = ba->has_img ? ba->img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
                                int img_h = ba->has_img ? ba->img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
                                g_bgalpha_anchor_x = ba->x + img_w / 2;
                                g_bgalpha_anchor_y = ba->y + img_h / 2;
                                g_bgalpha_pending_vx = ba->vx;
                                g_bgalpha_pending_vy = ba->vy;
                                g_placing_bgalpha = false;
                                g_placing_bgalpha_vector = true;
                                g_editing_bgalpha_idx = idx;
                            }
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_bg_alphas[idx].selected = true;
                            g_selected_bgalpha_idx = idx;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_bg_alphas[idx].selected = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_bg_alphas[idx].selected = !g_snap_bgalpha_selected[idx];
                            if (g_bg_alphas[idx].selected) g_selected_bgalpha_idx = idx;
                        }
                    }
                } else if (g_mode_element) {
                    /* Element Mode: Frog & Coins */
                    if (g_frog_hovered && zupather_is_frog_visible()) {
                        if (mode == MARQUEE_MODE_REPLACE) {
                            deselect_all_objects();
                            g_frog_selected = true;
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_frog_selected = true;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_frog_selected = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_frog_selected = !g_snap_frog_selected;
                        }
                    } else if (g_hovered_coin_idx >= 0 && g_hovered_coin_idx < g_treasure_point_count && zupather_is_coin_visible(g_hovered_coin_idx)) {
                        int idx = g_hovered_coin_idx;
                        if (mode == MARQUEE_MODE_REPLACE) {
                            deselect_all_objects();
                            g_treasure_points[idx].selected = true;
                        } else if (mode == MARQUEE_MODE_ADD) {
                            g_treasure_points[idx].selected = true;
                        } else if (mode == MARQUEE_MODE_SUBTRACT) {
                            g_treasure_points[idx].selected = false;
                        } else if (mode == MARQUEE_MODE_TOGGLE) {
                            g_treasure_points[idx].selected = !g_snap_coin_selected[idx];
                        }
                    }
                }
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            /* Regular Left-Click: Pick-Up hovered Cutout, Sprite (by unified Z-order), or BackgroundAlpha */
            if (g_mode_overlay && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                /* Cutout */
                if (g_hovered_cutout_idx >= 0 && g_hovered_cutout_idx < g_cutout_count && zupather_is_cutout_visible(g_hovered_cutout_idx)) {
                    int idx = g_hovered_cutout_idx;
                    int orig_xml_order = g_cutouts[idx].xml_order;
                    undo_ensure_baseline();
                    free_pending_cutout();
                    g_overlay_current_prio = g_cutouts[idx].pri;
                    g_pending_cutout_pri = g_overlay_current_prio;
                    g_pending_sprite_pri = g_overlay_current_prio;
                    g_pending_cutout_blend_mode = g_cutouts[idx].blend_mode;
                    g_pending_cutout_xml_order = orig_xml_order;
                    snprintf(g_pending_cutout_when, sizeof(g_pending_cutout_when), "%s", g_cutouts[idx].when_expr);
                    if (g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                        g_in_prio_update = true;
                        SetWindowTextA(g_edit_prio, buf);
                        g_in_prio_update = false;
                    }
                    if (g_cutouts[idx].has_img) {
                        g_pending_cutout_img = g_cutouts[idx].img;
                        g_has_pending_cutout_img = true;
                        strncpy(g_pending_cutout_filepath, g_cutouts[idx].source_filepath, sizeof(g_pending_cutout_filepath) - 1);
                        g_pending_cutout_mask_light = g_cutouts[idx].hbm_mask_light;
                        g_pending_cutout_hdc_light  = g_cutouts[idx].hdc_mask_light;
                        g_pending_cutout_mask_dark  = g_cutouts[idx].hbm_mask_dark;
                        g_pending_cutout_hdc_dark   = g_cutouts[idx].hdc_mask_dark;

                        memset(&g_cutouts[idx].img, 0, sizeof(CanvasImage));
                        g_cutouts[idx].has_img = false;
                        g_cutouts[idx].hbm_mask_light = NULL;
                        g_cutouts[idx].hdc_mask_light = NULL;
                        g_cutouts[idx].hbm_mask_dark  = NULL;
                        g_cutouts[idx].hdc_mask_dark  = NULL;
                        g_cutouts[idx].mask_light_bits = NULL;
                        g_cutouts[idx].mask_dark_bits  = NULL;
                        g_cutouts[idx].mask_w = 0;
                        g_cutouts[idx].mask_h = 0;
                        g_cutouts[idx].mask_dirty_light = false;
                        g_cutouts[idx].mask_dirty_dark  = false;
                    }
                    free_cutout(&g_cutouts[idx]);
                    for (int i = idx; i < g_cutout_count - 1; i++) {
                        g_cutouts[i] = g_cutouts[i + 1];
                    }
                    g_cutout_count--;
                    g_hovered_cutout_idx = -1;
                    sync_cutout_image_names();
                    g_placing_cutout = true;
                    g_picked_up_cutout = true;
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                /* Sprite */
                if (g_hovered_sprite_idx >= 0 && g_hovered_sprite_idx < g_sprite_count && zupather_is_sprite_visible(g_hovered_sprite_idx)) {
                    int idx = g_hovered_sprite_idx;
                    int orig_xml_order = g_sprites[idx].xml_order;
                    undo_ensure_baseline();
                    free_pending_sprite();
                    g_overlay_current_prio = g_sprites[idx].pri;
                    g_pending_cutout_pri = g_overlay_current_prio;
                    g_pending_sprite_pri = g_overlay_current_prio;
                    g_pending_sprite_blend_mode = g_sprites[idx].blend_mode;
                    g_pending_sprite_opacity = g_sprites[idx].opacity;
                    g_pending_sprite_xml_order = orig_xml_order;
                    snprintf(g_pending_sprite_when, sizeof(g_pending_sprite_when), "%s", g_sprites[idx].when_expr);
                    if (g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                        g_in_prio_update = true;
                        SetWindowTextA(g_edit_prio, buf);
                        g_in_prio_update = false;
                    }
                    if (g_pending_sprite_opacity < 0.0f) g_pending_sprite_opacity = 0.0f;
                    if (g_pending_sprite_opacity > 1.0f) g_pending_sprite_opacity = 1.0f;
                    if (g_sprites[idx].has_img) {
                        g_pending_sprite_img = g_sprites[idx].img;
                        g_has_pending_sprite_img = true;
                        strncpy(g_pending_sprite_filepath, g_sprites[idx].source_filepath, sizeof(g_pending_sprite_filepath) - 1);

                        memset(&g_sprites[idx].img, 0, sizeof(CanvasImage));
                        g_sprites[idx].has_img = false;
                    }
                    free_sprite(&g_sprites[idx]);
                    for (int i = idx; i < g_sprite_count - 1; i++) {
                        g_sprites[i] = g_sprites[i + 1];
                    }
                    g_sprite_count--;
                    g_hovered_sprite_idx = -1;
                    sync_sprite_image_names();
                    g_placing_sprite = true;
                    g_picked_up_sprite = true;
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                /* Priority 3: BackgroundAlpha (Bottom-most overlay layer, no Priority) */
                if (g_hovered_bgalpha_idx >= 0 && g_hovered_bgalpha_idx < g_bg_alpha_count && zupather_is_bgalpha_visible(g_hovered_bgalpha_idx)) {
                    int idx = g_hovered_bgalpha_idx;
                    undo_ensure_baseline();
                    free_pending_bgalpha();
                    snprintf(g_pending_bgalpha_when, sizeof(g_pending_bgalpha_when), "%s", g_bg_alphas[idx].when_expr);
                    /* BackgroundAlpha has no Priority, do not change priority */
                    if (g_bg_alphas[idx].has_img) {
                        g_pending_bgalpha_img = g_bg_alphas[idx].img;
                        g_has_pending_bgalpha_img = true;
                        strncpy(g_pending_bgalpha_filepath, g_bg_alphas[idx].source_filepath, sizeof(g_pending_bgalpha_filepath) - 1);

                        memset(&g_bg_alphas[idx].img, 0, sizeof(CanvasImage));
                        g_bg_alphas[idx].has_img = false;
                    }
                    free_bgalpha(&g_bg_alphas[idx]);
                    for (int i = idx; i < g_bg_alpha_count - 1; i++) {
                        g_bg_alphas[i] = g_bg_alphas[i + 1];
                    }
                    g_bg_alpha_count--;
                    g_hovered_bgalpha_idx = -1;
                    sync_bgalpha_image_names();
                    g_placing_bgalpha = true;
                    g_placing_bgalpha_vector = false;
                    g_picked_up_bgalpha = true;
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                /* Click on empty canvas in Overlay Mode: deselect all objects */
                if (!g_placing_cutout && !g_placing_sprite && !g_placing_bgalpha && !g_placing_bgalpha_vector) {
                    deselect_all_objects();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
            } else if (g_mode_element && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                if (g_frog_hovered && zupather_is_frog_visible()) {
                    undo_ensure_baseline();
                    g_placing_frog = true;
                    g_frog_hovered = false;
                    if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                if (g_hovered_coin_idx >= 0 && g_hovered_coin_idx < g_treasure_point_count && zupather_is_coin_visible(g_hovered_coin_idx)) {
                    undo_ensure_baseline();
                    snprintf(g_pending_coin_when, sizeof(g_pending_coin_when), "%s", g_treasure_points[g_hovered_coin_idx].when_expr);
                    for (int i = g_hovered_coin_idx; i < g_treasure_point_count - 1; i++) {
                        g_treasure_points[i] = g_treasure_points[i + 1];
                    }
                    g_treasure_point_count--;
                    g_hovered_coin_idx = -1;
                    g_placing_coin = true;
                    g_picked_up_coin = true;
                    if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                /* Click on empty canvas in Element Mode: deselect all objects */
                if (!g_placing_frog && !g_placing_coin) {
                    deselect_all_objects();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
            }

            if (g_mode_curve && g_has_canvas && my >= TOOLBAR_HEIGHT) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);

                RECT rc_tr, rc_tl;
                get_top_right_hud_rect(client_w, work_h, &rc_tr);
                get_top_left_hud_rect(work_h, &rc_tl);

                /* 1. Hit-test Top-Right HUD (Curve Attribute) */
                if (mx >= rc_tr.left && mx <= rc_tr.right && my >= rc_tr.top && my <= rc_tr.bottom) {
                    if (g_hud_mode_collapsed) {
                        g_hud_mode_collapsed = false;
                        g_hud_attr_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_tr.left;
                        int rel_y = my - rc_tr.top;
                        int tr_w = rc_tr.right - rc_tr.left;
                        if (rel_x >= tr_w - 24 && rel_y <= 22) {
                            g_hud_mode_collapsed = true;
                            g_hud_attr_scroll_y = 0;
                            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                            if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                            hide_all_zr_diff_edits();
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_attr_hud_max_scroll(work_h);
                            if (max_s > 0 && get_attr_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tr_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_attr_thumb = true;
                                    g_drag_attr_mouse_start_y = my;
                                    g_drag_attr_scroll_start = g_hud_attr_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_attr_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_attr_thumb = true;
                                        g_drag_attr_mouse_start_y = my;
                                        g_drag_attr_scroll_start = g_hud_attr_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else {
                                int content_y = rel_y + g_hud_attr_scroll_y;
                                bool hit_btn = false;

                                /* Views Category Checkboxes */
                                if (rel_x >= 6 && rel_x <= tr_w - 8) {
                                    int vy0 = CURVE_HUD_VIEWS_HDR_Y + 18;
                                    if (content_y >= vy0 && content_y < vy0 + CURVE_HUD_VIEW_ROW_H) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_CURVE, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + CURVE_HUD_VIEW_ROW_H && content_y < vy0 + CURVE_HUD_VIEW_ROW_H * 2) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_SKULL, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + CURVE_HUD_VIEW_ROW_H * 2 && content_y < vy0 + CURVE_HUD_VIEW_ROW_H * 3) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_ROLLING_BALLS, 0), 0);
                                        return 0;
                                    } else if (content_y >= vy0 + CURVE_HUD_VIEW_ROW_H * 3 && content_y < vy0 + CURVE_HUD_VIEW_ROW_H * 4) {
                                        SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_VIEW_3D_BALLS, 0), 0);
                                        return 0;
                                    }
                                }

                                int top_y = CURVE_HUD_TOOLS_TOP_Y;
                                int mid_l = tr_w / 2 - 3;
                                int mid_r = tr_w / 2 + 3;
                                int sw_w  = (tr_w - 16) / CURVE_SUBMODE_COUNT;

                                if (content_y >= top_y && content_y <= top_y + 22) {
                                    /* Row 1: Import Path / Export Path */
                                    if (rel_x >= 8 && rel_x <= mid_l) {
                                        hit_btn = true;
                                        handle_import_svg_path(hwnd);
                                    } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        handle_export_svg_path(hwnd);
                                    }
                                } else if (content_y >= top_y + 26 && content_y <= top_y + 48) {
                                    /* Row 2: Segmented Switch Pill (Draw | Prio | Tunnel | Clump | Diff) */
                                    int tab = -1;
                                    for (int m = 0; m < CURVE_SUBMODE_COUNT; ++m) {
                                        int tx0 = 8 + sw_w * m;
                                        int tx1 = (m == CURVE_SUBMODE_COUNT - 1) ? (tr_w - 8) : (8 + sw_w * (m + 1));
                                        if (rel_x >= tx0 && rel_x <= tx1) { tab = m; break; }
                                    }
                                    if (tab >= 0 && tab < CURVE_SUBMODE_COUNT) {
                                        hit_btn = true;
                                        g_curve_submode = (CurveSubMode)tab;
                                        g_hud_guide_scroll_y = 0;
                                        g_hud_attr_scroll_y = 0;
                                        if (g_curve_submode != CURVE_SUBMODE_PRIORITY && g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                                        if (g_curve_submode != CURVE_SUBMODE_CLAMP && g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                                        if (g_curve_submode != CURVE_SUBMODE_DIFF) hide_all_zr_diff_edits();
                                        invalidate_hud_cache();
                                    }
                                } else if (g_curve_submode == CURVE_SUBMODE_PRIORITY && content_y >= top_y + 52 && content_y <= top_y + 74) {
                                    int pm_x0 = 144;
                                    int pm_w = (tr_w - 8 - pm_x0 - 6) / 2;
                                    if (rel_x >= 82 && rel_x <= 138) {
                                        hit_btn = true;
                                        if (g_edit_prio) {
                                            SetFocus(g_edit_prio);
                                            SendMessage(g_edit_prio, EM_SETSEL, 0, -1);
                                        }
                                    } else if (rel_x >= pm_x0 && rel_x <= pm_x0 + pm_w) {
                                        hit_btn = true;
                                        uint8_t nv = (g_var_prio_val > 0) ? (uint8_t)(g_var_prio_val - 1) : 0;
                                        sync_active_prio_span_value(nv);
                                    } else if (rel_x >= pm_x0 + pm_w + 6 && rel_x <= tr_w - 8) {
                                        hit_btn = true;
                                        uint8_t nv = (g_var_prio_val < 20) ? (uint8_t)(g_var_prio_val + 1) : 20;
                                        sync_active_prio_span_value(nv);
                                    }
                                } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL && content_y >= top_y + 52 && content_y <= top_y + 74) {
                                    hit_btn = true;
                                    g_var_tunnel_val = (g_var_tunnel_val == 1) ? 0 : 1;
                                    g_var_write_tunnel = true;
                                } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                                    if (content_y >= top_y + 50 && content_y <= top_y + 70) {
                                        /* Clamping Slider Click / Drag Start */
                                        hit_btn = true;
                                        int trk_x0 = CURVE_CLAMP_SLIDER_X0, trk_x1 = CURVE_CLAMP_SLIDER_X1;
                                        float ratio = (float)(rel_x - trk_x0) / (float)(trk_x1 - trk_x0);
                                        ratio = fmaxf(0.0f, fminf(1.0f, ratio));
                                        float cv = -1.0f + 2.0f * ratio;
                                        if (fabsf(cv) < 0.04f) cv = 0.0f;
                                        else if (cv > 0.96f) cv = 1.0f;
                                        else if (cv < -0.96f) cv = -1.0f;
                                        sync_active_clamp_span_value(cv);
                                        g_is_dragging_clamp_slider = true;
                                        SetCapture(hwnd);
                                    } else if (content_y >= top_y + 74 && content_y <= top_y + 94) {
                                        /* Dist (px) Edit Box Hit */
                                        if (rel_x >= 78 && rel_x <= 142) {
                                            hit_btn = true;
                                            if (g_edit_clamp_dist) {
                                                SetFocus(g_edit_clamp_dist);
                                                SendMessage(g_edit_clamp_dist, EM_SETSEL, 0, -1);
                                            }
                                        }
                                    } else if (content_y >= top_y + 100 && content_y <= top_y + 120) {
                                        /* 3 Preset Shortcut Buttons [-1] [0] [+1] */
                                        int pre_w = (tr_w - 16 - 12) / 3;
                                        if (rel_x >= 8 && rel_x <= 8 + pre_w) {
                                            hit_btn = true;
                                            sync_active_clamp_span_value(-1.0f);
                                            check_first_draw_clamp_warning(hwnd);
                                        } else if (rel_x >= 8 + pre_w + 6 && rel_x <= 8 + pre_w * 2 + 6) {
                                            hit_btn = true;
                                            sync_active_clamp_span_value(0.0f);
                                        } else if (rel_x >= 8 + pre_w * 2 + 12 && rel_x <= tr_w - 8) {
                                            hit_btn = true;
                                            sync_active_clamp_span_value(1.0f);
                                            check_first_draw_clamp_warning(hwnd);
                                        }
                                    }
                                } else if (g_curve_submode == CURVE_SUBMODE_DIFF) {
                                    ZupatherClayCurveDiffLayout diff_clay;
                                    if (get_curve_diff_clay_layout(&diff_clay)) {
                                        POINT pt_c = { rel_x, content_y };
                                        bool is_sh = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                                        if (PtInRect(&diff_clay.rc_enable_row, pt_c)) {
                                            hit_btn = true;
                                            toggle_zr_diff_with_safeguard(hwnd);
                                        } else {
                                            bool handled = false;
                                            for (int k = 0; k < 4; ++k) {
                                                if (PtInRect(&diff_clay.rc_presets[k], pt_c)) {
                                                    hit_btn = true;
                                                    handled = true;
                                                    if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                        apply_zr_diff_preset_active((ZrDiffPreset)k);
                                                    }
                                                    break;
                                                }
                                            }
                                            if (!handled) {
                                                bool *zr_en_ptr = NULL;
                                                ZrCurveParams *zr = get_active_zr_params(&zr_en_ptr, NULL);
                                                if (PtInRect(&diff_clay.rc_row_lbl[13], pt_c)) {
                                                    hit_btn = true;
                                                    handled = true;
                                                    if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                        toggle_zr_skull_rot_fixed_active();
                                                        sync_zr_diff_edit_box(13);
                                                    }
                                                } else if (PtInRect(&diff_clay.rc_row_val[13], pt_c)) {
                                                    hit_btn = true;
                                                    handled = true;
                                                    if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                        if (zr && zr->skull_rotation < 0) {
                                                            toggle_zr_skull_rot_fixed_active();
                                                        }
                                                        sync_zr_diff_edit_box(13);
                                                        InvalidateRect(hwnd, NULL, FALSE);
                                                        UpdateWindow(hwnd);
                                                        if (g_edit_zr_diff[13]) {
                                                            SetFocus(g_edit_zr_diff[13]);
                                                            SendMessage(g_edit_zr_diff[13], EM_SETSEL, 0, -1);
                                                        }
                                                    }
                                                } else if (PtInRect(&diff_clay.rc_row_val[12], pt_c)) {
                                                    hit_btn = true;
                                                    handled = true;
                                                    if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                        step_zr_diff_field(12, is_sh ? -1 : 1, false);
                                                    }
                                                } else {
                                                    for (int ridx = 0; ridx < 12; ++ridx) {
                                                        if (PtInRect(&diff_clay.rc_row_val[ridx], pt_c)) {
                                                            hit_btn = true;
                                                            handled = true;
                                                            if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                                if (zr_en_ptr) *zr_en_ptr = true;
                                                                sync_zr_diff_edit_box(ridx);
                                                                InvalidateRect(hwnd, NULL, FALSE);
                                                                UpdateWindow(hwnd);
                                                                if (g_edit_zr_diff[ridx]) {
                                                                    SetFocus(g_edit_zr_diff[ridx]);
                                                                    SendMessage(g_edit_zr_diff[ridx], EM_SETSEL, 0, -1);
                                                                }
                                                            }
                                                            break;
                                                        }
                                                    }
                                                }
                                            }
                                            if (!handled) {
                                                for (int f = 0; f < CLAY_CURVE_DIFF_FLAG_COUNT; ++f) {
                                                    if (PtInRect(&diff_clay.rc_flags[f], pt_c)) {
                                                        hit_btn = true;
                                                        handled = true;
                                                        if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                            toggle_zr_diff_flag_active(f);
                                                        }
                                                        break;
                                                    }
                                                }
                                            }
                                            if (!handled && g_path_count > 1 &&
                                                diff_clay.rc_btn_sync.right > diff_clay.rc_btn_sync.left &&
                                                PtInRect(&diff_clay.rc_btn_sync, pt_c)) {
                                                hit_btn = true;
                                                if (confirm_enable_zr_diff_if_needed(hwnd)) {
                                                    sync_zr_diff_to_all_paths();
                                                }
                                            }
                                        }
                                    }
                                }

                                if (!hit_btn && max_s > 0) {
                                    g_is_dragging_attr_bg = true;
                                    g_drag_attr_bg_mouse_start_y = my;
                                    g_drag_attr_bg_scroll_start = g_hud_attr_scroll_y;
                                    SetCapture(hwnd);
                                }
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }

                /* 2. Hit-test Top-Left HUD (Guide) */
                if (mx >= rc_tl.left && mx <= rc_tl.right && my >= rc_tl.top && my <= rc_tl.bottom) {
                    if (g_hud_shortcuts_collapsed) {
                        g_hud_shortcuts_collapsed = false;
                        g_hud_guide_scroll_y = 0;
                    } else {
                        int rel_x = mx - rc_tl.left;
                        int rel_y = my - rc_tl.top;
                        int tl_w = rc_tl.right - rc_tl.left;
                        if (rel_y <= 26 && rel_x >= tl_w - 24) {
                            g_hud_shortcuts_collapsed = true;
                            g_hud_guide_scroll_y = 0;
                        } else {
                            int track_y, track_h, thumb_y, thumb_h;
                            int max_s = get_guide_hud_max_scroll(work_h);
                            if (max_s > 0 && get_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h) &&
                                rel_x >= tl_w - 12 && rel_y >= track_y && rel_y <= track_y + track_h) {
                                if (rel_y >= thumb_y && rel_y <= thumb_y + thumb_h) {
                                    g_is_dragging_guide_thumb = true;
                                    g_drag_guide_mouse_start_y = my;
                                    g_drag_guide_scroll_start = g_hud_guide_scroll_y;
                                    SetCapture(hwnd);
                                } else {
                                    int travel = track_h - thumb_h;
                                    if (travel > 0) {
                                        float ratio = (float)(rel_y - track_y - thumb_h / 2) / (float)travel;
                                        if (ratio < 0.0f) ratio = 0.0f;
                                        if (ratio > 1.0f) ratio = 1.0f;
                                        g_hud_guide_scroll_y = (int)roundf(ratio * (float)max_s);
                                        g_is_dragging_guide_thumb = true;
                                        g_drag_guide_mouse_start_y = my;
                                        g_drag_guide_scroll_start = g_hud_guide_scroll_y;
                                        SetCapture(hwnd);
                                    }
                                }
                            } else if (max_s > 0) {
                                g_is_dragging_guide_bg = true;
                                g_drag_guide_bg_mouse_start_y = my;
                                g_drag_guide_bg_scroll_start = g_hud_guide_scroll_y;
                                SetCapture(hwnd);
                            }
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3. In Attribute Modes (Priority, Tunnel, Clamp): Click & Drag to Author Attribute Spans */
                if (!g_show_curve) {
                    return 0;
                }
                if (g_curve_submode != CURVE_SUBMODE_DRAW) {
                    if (g_path_count > 0) {
                        float cx, cy;
                        screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);

                        bool is_ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                        if (is_ctrl || g_curve_submode == CURVE_SUBMODE_DIFF) {
                            /* Switch Active Path under cursor (Ctrl + LMB in span brush modes, or plain LMB in Diff mode) */
                            int best_p = -1;
                            double min_screen_dist = 1e18;
                            const double max_screen_hit = 32.0; /* Generous 32px screen threshold */

                            RECT rc_canvas;
                            get_canvas_screen_rect(client_w, work_h, &rc_canvas);

                            /* 1. Test anchor/handle nodes across all paths first */
                            int hit_p = -1, hit_n = -1, hit_type = -1;
                            if (hit_test_bezier(mx, my, &rc_canvas, &hit_p, &hit_n, &hit_type)) {
                                if (hit_p >= 0 && hit_p < g_path_count) {
                                    best_p = hit_p;
                                    min_screen_dist = 0.0;
                                }
                            }

                            /* 2. Test entire path curve polyline for all paths */
                            for (int p = 0; p < g_path_count; ++p) {
                                if (g_paths[p].node_count >= 2) {
                                    double d2 = 0.0;
                                    project_s_window(&g_paths[p], cx, cy, -1.0, 0.0, &d2);
                                    double scr_dist = sqrt(d2) * (double)g_zoom;
                                    if (scr_dist <= max_screen_hit && scr_dist < min_screen_dist) {
                                        min_screen_dist = scr_dist;
                                        best_p = p;
                                    }
                                } else if (g_paths[p].node_count == 1) {
                                    int nx = rc_canvas.left + (int)roundf(g_paths[p].nodes[0].x * g_zoom);
                                    int ny = rc_canvas.top + (int)roundf(g_paths[p].nodes[0].y * g_zoom);
                                    double scr_dist = hypot((double)(mx - nx), (double)(my - ny));
                                    if (scr_dist <= max_screen_hit && scr_dist < min_screen_dist) {
                                        min_screen_dist = scr_dist;
                                        best_p = p;
                                    }
                                }
                            }

                            if (best_p >= 0) {
                                g_active_path_idx = best_p;
                                g_active_node_idx = -1;
                                invalidate_hud_cache();
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                            }
                            return 0; /* Never paint attribute spans when Ctrl held or in Diff mode */
                        }

                        int target_p = g_active_path_idx;
                        double best_dist_sq = 1e18;
                        double best_s = 0.0;
                        if (target_p < 0 || target_p >= g_path_count || g_paths[target_p].node_count < 2) {
                            for (int p = 0; p < g_path_count; ++p) {
                                if (g_paths[p].node_count >= 2) {
                                    double d2 = 0.0;
                                    double s = project_s_window(&g_paths[p], cx, cy, -1.0, 0.0, &d2);
                                    if (d2 < best_dist_sq) {
                                        best_dist_sq = d2;
                                        best_s = s;
                                        target_p = p;
                                    }
                                }
                            }
                        } else {
                            best_s = project_s_window(&g_paths[target_p], cx, cy, -1.0, 0.0, &best_dist_sq);
                        }

                        if (target_p >= 0 && target_p < g_path_count && best_dist_sq <= 25.0 * 25.0) {
                            g_active_path_idx = target_p;
                            g_var_dragging = true;
                            g_var_drag_s_start = best_s;
                            g_var_drag_s_cur = best_s;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                RECT rc_canvas;
                get_canvas_screen_rect(client_w, work_h, &rc_canvas);

                float cx, cy;
                screen_to_canvas(client_w, work_h, mx, my, &cx, &cy);

                bool is_ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool is_alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
                bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

                int hit_p = -1, hit_n = -1, hit_type = -1;
                bool hit = hit_test_bezier(mx, my, &rc_canvas, &hit_p, &hit_n, &hit_type);

                bool is_select_op = is_ctrl || (is_alt && is_shift);

                if (is_select_op) {
                    /* Selection Operations: Replace (Ctrl), Add (Ctrl+Shift), Deselect (Alt+Shift), Toggle (Ctrl+Alt+Shift).
                     * Anchor hits only: Ctrl+LMB drags anchors cleanly and never pulls Bezier handles. */
                    if (hit && hit_type == 0) {
                        if (is_ctrl && is_alt && is_shift) {
                            /* 1. Toggle Selection (Ctrl + Alt + Shift): Invert state */
                            g_paths[hit_p].nodes[hit_n].selected = !g_paths[hit_p].nodes[hit_n].selected;
                            if (g_paths[hit_p].nodes[hit_n].selected) {
                                g_active_path_idx = hit_p;
                                g_active_node_idx = hit_n;
                            } else if (g_active_path_idx == hit_p && g_active_node_idx == hit_n) {
                                g_active_node_idx = -1;
                                for (int j = 0; j < g_paths[hit_p].node_count; ++j) {
                                    if (g_paths[hit_p].nodes[j].selected) {
                                        g_active_node_idx = j;
                                        break;
                                    }
                                }
                            }
                        } else if (!is_ctrl && is_alt && is_shift) {
                            /* 2. Deselect (Alt + Shift): Remove from selection */
                            g_paths[hit_p].nodes[hit_n].selected = false;
                            if (g_active_path_idx == hit_p && g_active_node_idx == hit_n) {
                                g_active_node_idx = -1;
                                for (int j = 0; j < g_paths[hit_p].node_count; ++j) {
                                    if (g_paths[hit_p].nodes[j].selected) {
                                        g_active_node_idx = j;
                                        break;
                                    }
                                }
                            }
                        } else if (is_ctrl && is_shift && !is_alt) {
                            /* 3. Multiple Selection Add (Ctrl + Shift): Add without clearing existing */
                            g_paths[hit_p].nodes[hit_n].selected = true;
                            g_active_path_idx = hit_p;
                            g_active_node_idx = hit_n;
                            undo_ensure_baseline();
                            g_pen_drag_state = PEN_DRAG_ANCHOR;
                            g_drag_path_idx = hit_p;
                            g_drag_node_idx = hit_n;
                            g_drag_anchor_start_x = g_paths[hit_p].nodes[hit_n].x;
                            g_drag_anchor_start_y = g_paths[hit_p].nodes[hit_n].y;
                            g_drag_mouse_start_cx = cx;
                            g_drag_mouse_start_cy = cy;
                            SetCapture(hwnd);
                        } else if (is_ctrl && !is_shift && !is_alt) {
                            /* 4. Single Selection / Replace (Ctrl): Clear previous, select this node, prepare to drag */
                            if (!g_paths[hit_p].nodes[hit_n].selected) {
                                for (int p = 0; p < g_path_count; ++p) {
                                    for (int i = 0; i < g_paths[p].node_count; ++i) {
                                        g_paths[p].nodes[i].selected = false;
                                    }
                                }
                                g_paths[hit_p].nodes[hit_n].selected = true;
                            }
                            g_active_path_idx = hit_p;
                            g_active_node_idx = hit_n;
                            undo_ensure_baseline();
                            g_pen_drag_state = PEN_DRAG_ANCHOR;
                            g_drag_path_idx = hit_p;
                            g_drag_node_idx = hit_n;
                            g_drag_anchor_start_x = g_paths[hit_p].nodes[hit_n].x;
                            g_drag_anchor_start_y = g_paths[hit_p].nodes[hit_n].y;
                            g_drag_mouse_start_cx = cx;
                            g_drag_mouse_start_cy = cy;
                            SetCapture(hwnd);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    } else {
                        /* If holding Ctrl + Alt without Shift, clicking on curve segment splits & inserts node */
                        if (is_ctrl && is_alt && !is_shift) {
                            int seg_p = -1, seg_idx = -1;
                            float seg_t = 0.0f, seg_cx = 0.0f, seg_cy = 0.0f;
                            if (hit_test_bezier_segment(mx, my, &rc_canvas, 8.0f, &seg_p, &seg_idx, &seg_t, &seg_cx, &seg_cy)) {
                                undo_ensure_baseline();
                                BezierPath *bp = &g_paths[seg_p];
                                if (bezier_path_split_segment(bp, seg_idx, seg_t)) {
                                    int new_node_idx = seg_idx + 1;
                                    g_active_path_idx = seg_p;
                                    g_active_node_idx = new_node_idx;
                                    for (int p = 0; p < g_path_count; ++p) {
                                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                                            g_paths[p].nodes[i].selected = (p == seg_p && i == new_node_idx);
                                        }
                                    }
                                    g_pen_drag_state = PEN_DRAG_INSERT_NODE;
                                    g_drag_path_idx = seg_p;
                                    g_drag_node_idx = new_node_idx;
                                    g_drag_anchor_start_x = bp->nodes[new_node_idx].x;
                                    g_drag_anchor_start_y = bp->nodes[new_node_idx].y;
                                    g_drag_mouse_start_cx = cx;
                                    g_drag_mouse_start_cy = cy;
                                    SetCapture(hwnd);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    update_status_bar();
                                    return 0;
                                }
                            }
                        }

                        /* Click/Drag empty area: Start Marquee Drag with modifier mode */
                        g_pen_drag_state = PEN_DRAG_MARQUEE;
                        g_marquee_start_x = mx;
                        g_marquee_start_y = my;
                        g_marquee_cur_x = mx;
                        g_marquee_cur_y = my;

                        if (is_ctrl && is_alt && is_shift) {
                            g_marquee_mode = MARQUEE_MODE_TOGGLE;
                        } else if (!is_ctrl && is_alt && is_shift) {
                            g_marquee_mode = MARQUEE_MODE_SUBTRACT;
                        } else if (is_ctrl && is_shift && !is_alt) {
                            g_marquee_mode = MARQUEE_MODE_ADD;
                        } else {
                            g_marquee_mode = MARQUEE_MODE_REPLACE;
                        }

                        free_marquee_snapshot();
                        for (int p = 0; p < g_path_count; ++p) {
                            int cnt = g_paths[p].node_count;
                            g_marquee_snapshot_count[p] = cnt;
                            if (cnt > 0) {
                                g_marquee_snapshot[p] = (bool *)malloc(cnt * sizeof(bool));
                                for (int i = 0; i < cnt; ++i) {
                                    g_marquee_snapshot[p][i] = g_paths[p].nodes[i].selected;
                                }
                            } else {
                                g_marquee_snapshot[p] = NULL;
                            }
                        }
                        SetCapture(hwnd);
                        return 0;
                    }
                } else {
                    /* WITHOUT SELECTION MODIFIERS: Pure Pen Tool Drawing Mode */

                    /* If clicking directly on an already-exposed handle: allow dragging the handle */
                    if (hit && (hit_type == 1 || hit_type == 2)) {
                        undo_ensure_baseline();
                        if (hit_type == 1) {
                            g_pen_drag_state = PEN_DRAG_HANDLE_OUT;
                            g_drag_path_idx = hit_p;
                            g_drag_node_idx = hit_n;
                            g_active_path_idx = hit_p;
                            g_active_node_idx = hit_n;
                            if (is_alt) g_paths[hit_p].nodes[hit_n].type = NODE_CUSP;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        } else {
                            g_pen_drag_state = PEN_DRAG_HANDLE_IN;
                            g_drag_path_idx = hit_p;
                            g_drag_node_idx = hit_n;
                            g_active_path_idx = hit_p;
                            g_active_node_idx = hit_n;
                            if (is_alt) g_paths[hit_p].nodes[hit_n].type = NODE_CUSP;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }

                    /* If Alt is held on an anchor: convert corner / pull handles */
                    if (is_alt && hit && hit_type == 0) {
                        undo_ensure_baseline();
                        bezier_path_make_corner_node(&g_paths[hit_p], hit_n);
                        g_pen_drag_state = PEN_DRAG_NEW_HANDLE;
                        g_drag_path_idx = hit_p;
                        g_drag_node_idx = hit_n;
                        g_active_path_idx = hit_p;
                        g_active_node_idx = hit_n;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = (p == hit_p && i == hit_n);
                            }
                        }
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }


                    /* Special Condition: MUST hold Alt (Alt+LMB) to insert a new node on an existing curve segment.
                       Normal Left Click is strictly reserved for drawing curves without disturbance! */
                    if (is_alt && !hit) {
                        int seg_p = -1, seg_idx = -1;
                        float seg_t = 0.0f, seg_cx = 0.0f, seg_cy = 0.0f;
                        if (hit_test_bezier_segment(mx, my, &rc_canvas, 8.0f, &seg_p, &seg_idx, &seg_t, &seg_cx, &seg_cy)) {
                            undo_ensure_baseline();
                            BezierPath *bp = &g_paths[seg_p];
                            if (bezier_path_split_segment(bp, seg_idx, seg_t)) {
                                int new_node_idx = seg_idx + 1;
                                g_active_path_idx = seg_p;
                                g_active_node_idx = new_node_idx;
                                for (int p = 0; p < g_path_count; ++p) {
                                    for (int i = 0; i < g_paths[p].node_count; ++i) {
                                        g_paths[p].nodes[i].selected = (p == seg_p && i == new_node_idx);
                                    }
                                }
                                g_pen_drag_state = PEN_DRAG_INSERT_NODE;
                                g_drag_path_idx = seg_p;
                                g_drag_node_idx = new_node_idx;
                                g_drag_anchor_start_x = bp->nodes[new_node_idx].x;
                                g_drag_anchor_start_y = bp->nodes[new_node_idx].y;
                                g_drag_mouse_start_cx = cx;
                                g_drag_mouse_start_cy = cy;
                                SetCapture(hwnd);
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                                return 0;
                            }
                        }
                    }

                    /* Regular Left Click: Continue selected active path OR create a new path */
                    if (g_active_path_idx < 0 || g_active_path_idx >= g_path_count) {
                        compact_empty_paths();
                        if (g_path_count >= 10) {
                            show_path_limit_warning(hwnd);
                            return 0;
                        }
                        if (g_path_count >= 3) {
                            if (!show_extra_paths_warning_dialog(hwnd, g_path_count + 1)) {
                                return 0;
                            }
                        }
                        /* No path selected -> start new path */
                        if (g_path_count < MAX_PATHS) {
                            g_active_path_idx = g_path_count++;
                            const char *base = g_canvas_name[0] ? g_canvas_name : "curve";
                            char name[64];
                            if (g_path_count == 1) {
                                snprintf(name, sizeof(name), "%.60s", base);
                            } else {
                                if (g_path_count == 2) {
                                    snprintf(g_paths[0].name, sizeof(g_paths[0].name), "%s-1", base);
                                }
                                snprintf(name, sizeof(name), "%s-%d", base, g_path_count);
                            }
                            bezier_path_init(&g_paths[g_active_path_idx], name);
                            if (g_active_path_idx == 0 && g_zr_staging_enabled) {
                                g_paths[0].has_zr_params = true;
                                g_paths[0].zr_params = g_zr_staging_params;
                                g_zr_staging_enabled = false;
                            }
                        } else {
                            return 0;
                        }
                    }

                        BezierPath *active_bp = &g_paths[g_active_path_idx];
                        for (int i = 0; i < active_bp->node_count; ++i) {
                            active_bp->nodes[i].selected = false;
                        }

                        float place_x = cx;
                        float place_y = cy;
                        if (is_shift && active_bp->node_count > 0) {
                            const BezierNode *prev = &active_bp->nodes[active_bp->node_count - 1];
                            float dx = cx - prev->x;
                            float dy = cy - prev->y;
                            float sdx, sdy;
                            snap_vector_45_deg(dx, dy, &sdx, &sdy);
                            place_x = prev->x + sdx;
                            place_y = prev->y + sdy;
                        }

                        undo_ensure_baseline();
                        BezierNode new_node;
                        memset(&new_node, 0, sizeof(BezierNode));
                        new_node.x = place_x;
                        new_node.y = place_y;
                        new_node.type = NODE_CORNER;
                        new_node.selected = true;

                        bezier_path_add_node(active_bp, &new_node);
                        g_pen_drag_state = PEN_DRAG_NEW_HANDLE;
                        g_drag_path_idx = g_active_path_idx;
                        g_drag_node_idx = active_bp->node_count - 1;
                        g_active_node_idx = active_bp->node_count - 1;
                        SetCapture(hwnd);

                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
                return 0;
            }

        case WM_LBUTTONUP: {
            if (g_is_dragging_opacity_slider) {
                g_is_dragging_opacity_slider = false;
                ReleaseCapture();
                undo_snapshot_capture("Change Sprite Opacity");
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_is_dragging_clamp_slider) {
                g_is_dragging_clamp_slider = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                check_first_draw_clamp_warning(hwnd);
                return 0;
            }
            if (g_is_dragging_guide_thumb || g_is_dragging_guide_bg ||
                g_is_dragging_attr_thumb || g_is_dragging_attr_bg ||
                g_is_dragging_ov_guide_thumb || g_is_dragging_ov_guide_bg ||
                g_is_dragging_ov_tools_thumb || g_is_dragging_ov_tools_bg ||
                g_is_dragging_el_guide_thumb || g_is_dragging_el_guide_bg ||
                g_is_dragging_el_tools_thumb || g_is_dragging_el_tools_bg ||
                g_is_dragging_cv_guide_thumb || g_is_dragging_cv_guide_bg ||
                g_is_dragging_cv_tools_thumb || g_is_dragging_cv_tools_bg ||
                g_is_dragging_prev_guide_thumb || g_is_dragging_prev_guide_bg ||
                g_is_dragging_prev_info_thumb || g_is_dragging_prev_info_bg) {
                g_is_dragging_guide_thumb = false;
                g_is_dragging_guide_bg = false;
                g_is_dragging_attr_thumb = false;
                g_is_dragging_attr_bg = false;
                g_is_dragging_ov_guide_thumb = false;
                g_is_dragging_ov_guide_bg = false;
                g_is_dragging_ov_tools_thumb = false;
                g_is_dragging_ov_tools_bg = false;
                g_is_dragging_el_guide_thumb = false;
                g_is_dragging_el_guide_bg = false;
                g_is_dragging_el_tools_thumb = false;
                g_is_dragging_el_tools_bg = false;
                g_is_dragging_cv_guide_thumb = false;
                g_is_dragging_cv_guide_bg = false;
                g_is_dragging_cv_tools_thumb = false;
                g_is_dragging_cv_tools_bg = false;
                g_is_dragging_prev_guide_thumb = false;
                g_is_dragging_prev_guide_bg = false;
                g_is_dragging_prev_info_thumb = false;
                g_is_dragging_prev_info_bg = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (g_drag_canvas_handle != CANVAS_HANDLE_NONE) {
                bool was_move = (g_drag_canvas_handle == CANVAS_HANDLE_CENTER_MOVE);
                bool did_move = s_drag_canvas_moved;
                g_drag_canvas_handle = CANVAS_HANDLE_NONE;
                s_drag_canvas_ctrl_pending = false;
                s_drag_canvas_moved = false;
                ReleaseCapture();
                if (did_move) {
                    if (g_edit_cv_w && g_edit_cv_h) {
                        g_in_canvas_edit_sync = true;
                        char buf_w[16], buf_h[16];
                        snprintf(buf_w, sizeof(buf_w), "%d", g_canvas_w);
                        snprintf(buf_h, sizeof(buf_h), "%d", g_canvas_h);
                        SetWindowTextA(g_edit_cv_w, buf_w);
                        SetWindowTextA(g_edit_cv_h, buf_h);
                        g_in_canvas_edit_sync = false;
                    }
                    undo_snapshot_capture(was_move ? "Move Canvas" : "Resize Canvas");
                }
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_mode_curve && is_curve_span_brush_submode(g_curve_submode) && g_var_dragging) {
                g_var_dragging = false;
                ReleaseCapture();
                if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                    BezierPath *bp = &g_paths[g_active_path_idx];
                    double s_a = g_var_drag_s_start;
                    double s_b = g_var_drag_s_cur;
                    if (fabs(s_b - s_a) >= 0.25) {
                        if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
                            if (g_var_prio_val > 4 && !show_priority_warning_dialog(hwnd)) {
                                sync_active_prio_span_value(0);
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                                return 0;
                            }
                            bezier_path_add_span_from_s_ex(
                                bp, s_a, s_b,
                                false, 0,
                                true, (uint8_t)g_var_prio_val,
                                false, 0.0f
                            );
                            undo_snapshot_capture("Set Curve Priority");
                        } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
                            bezier_path_add_span_from_s_ex(
                                bp, s_a, s_b,
                                true, (uint8_t)g_var_tunnel_val,
                                false, 0,
                                false, 0.0f
                            );
                            undo_snapshot_capture("Set Curve Tunnel");
                        } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                            bool allowed = true;
                            if (g_var_clamp_val >= 0.995f) allowed = show_teleport_warning_dialog(hwnd);
                            else if (g_var_clamp_val <= -0.995f) allowed = show_clump_trap_warning_dialog(hwnd);
                            else if (clamp_to_pixel_spacing(g_var_clamp_val) >= 40.6f) allowed = show_clump_loose_warning_dialog(hwnd);
                            if (!allowed) {
                                sync_active_clamp_span_value(0.0f);
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                                return 0;
                            }
                            bezier_path_add_span_from_s_ex(
                                bp, s_a, s_b,
                                false, 0,
                                false, 0,
                                true, g_var_clamp_val
                            );
                            undo_snapshot_capture("Set Curve Clumping");
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_obj_drag_state == OBJ_DRAG_MARQUEE) {
                int mx = GET_X_LPARAM(lParam);
                int my = GET_Y_LPARAM(lParam);
                int dx = abs(mx - g_obj_marquee_start_x);
                int dy = abs(my - g_obj_marquee_start_y);
                if (dx < 4 && dy < 4) {
                    if (g_obj_marquee_mode == MARQUEE_MODE_REPLACE) {
                        bool hit_any = false;
                        if (g_mode_overlay) {
                            if (g_hovered_cutout_idx >= 0 || g_hovered_sprite_idx >= 0 || g_hovered_bgalpha_idx >= 0) hit_any = true;
                        } else if (g_mode_element) {
                            if (g_frog_hovered || g_hovered_coin_idx >= 0) hit_any = true;
                        } else if (g_mode_canvas) {
                            RECT rc_client;
                            GetClientRect(hwnd, &rc_client);
                            int client_w = rc_client.right - rc_client.left;
                            int work_h = get_workspace_height(hwnd);
                            if (hit_test_canvas_handles(client_w, work_h, mx, my) != CANVAS_HANDLE_NONE) hit_any = true;
                        }
                        if (!hit_any) {
                            if (g_mode_canvas) deselect_all_canvas_handles();
                            else deselect_all_objects();
                        }
                    }
                }
                ReleaseCapture();
                g_obj_drag_state = OBJ_DRAG_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_pen_drag_state == PEN_DRAG_MARQUEE) {
                int mx = GET_X_LPARAM(lParam);
                int my = GET_Y_LPARAM(lParam);
                int dx = abs(mx - g_marquee_start_x);
                int dy = abs(my - g_marquee_start_y);
                if (dx < 4 && dy < 4) {
                    if (g_marquee_mode == MARQUEE_MODE_REPLACE) {
                        /* Single Ctrl-Click without dragging in empty space: deselect all paths & nodes */
                        g_active_path_idx = -1;
                        g_active_node_idx = -1;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                    }
                }
                free_marquee_snapshot();
                ReleaseCapture();
                g_pen_drag_state = PEN_DRAG_NONE;
                g_drag_path_idx = -1;
                g_drag_node_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_pen_drag_state != PEN_DRAG_NONE) {
                bool was_new_node = (g_pen_drag_state == PEN_DRAG_NEW_HANDLE);
                bool was_insert   = (g_pen_drag_state == PEN_DRAG_INSERT_NODE);
                if ((g_pen_drag_state == PEN_DRAG_ANCHOR || g_pen_drag_state == PEN_DRAG_INSERT_NODE ||
                     g_pen_drag_state == PEN_DRAG_HANDLE_OUT || g_pen_drag_state == PEN_DRAG_HANDLE_IN) &&
                    g_drag_path_idx >= 0 && g_drag_path_idx < g_path_count) {
                    bezier_path_prune_collapsed_spans(&g_paths[g_drag_path_idx]);
                }
                ReleaseCapture();
                g_pen_drag_state = PEN_DRAG_NONE;
                g_drag_path_idx = -1;
                g_drag_node_idx = -1;
                const char *action_title = was_insert ? "Insert Curve Node" : (was_new_node ? "Add Curve Node" : "Edit Curve Node");
                undo_snapshot_capture(action_title);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            break;
        }

        case WM_LBUTTONDBLCLK: {
            if (g_mode_curve && g_has_canvas && g_show_curve) {
                RECT rc_client;
                GetClientRect(hwnd, &rc_client);
                int client_w = rc_client.right - rc_client.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_canvas;
                get_canvas_screen_rect(client_w, work_h, &rc_canvas);

                int hit_p = -1, hit_n = -1, hit_type = -1;
                if (hit_test_bezier(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &rc_canvas, &hit_p, &hit_n, &hit_type) && hit_type == 0) {
                    BezierNode *n = &g_paths[hit_p].nodes[hit_n];
                    if (hypotf(n->hin_x, n->hin_y) > 0.5f || hypotf(n->hout_x, n->hout_y) > 0.5f) {
                        /* Has handles: Convert to Sharp Corner (retract handles) */
                        bezier_path_make_corner_node(&g_paths[hit_p], hit_n);
                    } else {
                        /* Sharp corner: Convert to Auto Smooth with collinear tangent */
                        bezier_path_smooth_node(&g_paths[hit_p], hit_n);
                    }
                    path_cache_invalidate(&g_paths[hit_p]);
                    g_active_path_idx = hit_p;
                    g_active_node_idx = hit_n;
                    undo_snapshot_capture("Toggle Node Smooth");
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }
            break;
        }

        case WM_RBUTTONDOWN: {
            /* Check if right-clicking on Overlay Tools HUD for Vx/Vy reverse cycling */
            if (g_mode_overlay && g_has_canvas && !g_hud_overlay_collapsed) {
                RECT rc_c;
                GetClientRect(hwnd, &rc_c);
                int client_w = rc_c.right - rc_c.left;
                int work_h = get_workspace_height(hwnd);
                RECT rc_ov;
                get_top_right_overlay_hud_rect(client_w, work_h, &rc_ov);
                int r_mx = GET_X_LPARAM(lParam);
                int r_my = GET_Y_LPARAM(lParam);
                if (r_mx >= rc_ov.left && r_mx <= rc_ov.right && r_my >= rc_ov.top && r_my <= rc_ov.bottom) {
                    if (!g_hud_overlay_collapsed) {
                        int rel_x = r_mx - rc_ov.left;
                        int content_y = (r_my - rc_ov.top) + g_hud_overlay_tools_scroll_y;
                        POINT pt_c = { rel_x, content_y };
                        ZupatherClayOverlayToolsLayout ov_clay;
                        get_overlay_tools_clay_layout(work_h, &ov_clay);

                        int sel_ba = get_active_selected_bgalpha_idx();
                        int sel_co = get_active_selected_cutout_idx();
                        int sel_sp = get_active_selected_sprite_idx();
                        bool has_co = (sel_co >= 0 && sel_co < g_cutout_count) || g_placing_cutout;
                        bool has_sp = (sel_sp >= 0 && sel_sp < g_sprite_count) || g_placing_sprite;

                        if (ov_clay.rc_vx_box.right > ov_clay.rc_vx_box.left && PtInRect(&ov_clay.rc_vx_box, pt_c) &&
                            sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                            LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                            /* Reverse cycle Vx: 0 -> -1 -> 1 -> 0 */
                            undo_ensure_baseline();
                            if (ba->vx == 0) ba->vx = -1;
                            else if (ba->vx == -1) ba->vx = 1;
                            else ba->vx = 0;
                            if (g_placing_bgalpha_vector) g_bgalpha_pending_vx = ba->vx;
                            undo_snapshot_capture("Adjust BgAlpha Velocity");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_vy_box.right > ov_clay.rc_vy_box.left && PtInRect(&ov_clay.rc_vy_box, pt_c) &&
                                   sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
                            LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
                            /* Reverse cycle Vy: 0 -> -1 -> 1 -> 0 */
                            undo_ensure_baseline();
                            if (ba->vy == 0) ba->vy = -1;
                            else if (ba->vy == -1) ba->vy = 1;
                            else ba->vy = 0;
                            if (g_placing_bgalpha_vector) g_bgalpha_pending_vy = ba->vy;
                            undo_snapshot_capture("Adjust BgAlpha Velocity");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (ov_clay.rc_blend_btn.right > ov_clay.rc_blend_btn.left && PtInRect(&ov_clay.rc_blend_btn, pt_c) &&
                                   (has_sp || has_co)) {
                            undo_ensure_baseline();
                            int cur = 0;
                            if (g_placing_sprite) cur = g_pending_sprite_blend_mode;
                            else if (g_placing_cutout) cur = g_pending_cutout_blend_mode;
                            else if (has_sp) cur = g_sprites[sel_sp].blend_mode;
                            else if (has_co) cur = g_cutouts[sel_co].blend_mode;

                            int prev = (cur + BLEND_MODE_COUNT - 1) % BLEND_MODE_COUNT;
                            if (g_placing_sprite) {
                                g_pending_sprite_blend_mode = prev;
                            } else if (g_placing_cutout) {
                                g_pending_cutout_blend_mode = prev;
                            } else if (has_sp) {
                                g_sprites[sel_sp].blend_mode = prev;
                                undo_snapshot_capture("Adjust Sprite Blend Mode");
                            } else {
                                g_cutouts[sel_co].blend_mode = prev;
                                undo_snapshot_capture("Adjust Cutout Blend Mode");
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        }
                    }
                    return 0;
                }
            }

            /* 0. If mouse drag or pen drag is active, right-click cancels drag and releases capture immediately */
            if (g_pen_drag_state != PEN_DRAG_NONE || g_obj_drag_state != OBJ_DRAG_NONE) {
                if (GetCapture() == hwnd) ReleaseCapture();
                if (g_pen_drag_state == PEN_DRAG_MARQUEE) free_marquee_snapshot();
                g_pen_drag_state = PEN_DRAG_NONE;
                g_obj_drag_state = OBJ_DRAG_NONE;
                g_drag_path_idx = -1;
                g_drag_node_idx = -1;
                if (g_mode_curve && g_curve_submode == CURVE_SUBMODE_DRAW && g_active_path_idx >= 0) {
                    if (g_active_path_idx < g_path_count && g_paths[g_active_path_idx].node_count == 0) {
                        compact_empty_paths();
                    }
                    g_active_path_idx = -1;
                    g_active_node_idx = -1;
                    for (int p = 0; p < g_path_count; ++p) {
                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                            g_paths[p].nodes[i].selected = false;
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            /* 1. If currently adjusting BackgroundAlpha Motion, right-click MUST ONLY CANCEL motion adjustment!
                  NEVER delete the BackgroundAlpha or anything else! */
            if (g_placing_bgalpha_vector && g_editing_bgalpha_idx >= 0) {
                g_placing_bgalpha_vector = false;
                g_editing_bgalpha_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            /* 1b. If currently adjusting Overlay Priority, right-click MUST ONLY CANCEL priority adjustment!
                  NEVER delete the Cutout or Sprite item! */
            if (g_adjusting_overlay_priority) {
                cancel_overlay_priority_adjustment(hwnd);
                return 0;
            }

            /* 2. If placing a new object / vector, right-click cancels placement */
            if (g_placing_frog || g_placing_coin || g_placing_cutout || g_placing_sprite || g_placing_bgalpha || g_placing_bgalpha_vector) {
                bool was_picked_cutout  = g_picked_up_cutout;
                bool was_picked_sprite  = g_picked_up_sprite;
                bool was_picked_bgalpha = g_picked_up_bgalpha;
                bool was_picked_coin    = g_picked_up_coin;

                g_picked_up_cutout  = false;
                g_picked_up_sprite  = false;
                g_picked_up_bgalpha = false;
                g_picked_up_coin    = false;

                g_placing_frog = false;
                g_placing_coin = false;
                g_placing_cutout = false;
                g_placing_sprite = false;
                g_placing_bgalpha = false;
                g_placing_bgalpha_vector = false;
                g_editing_bgalpha_idx = -1;
                free_pending_cutout();
                free_pending_sprite();
                free_pending_bgalpha();

                if (was_picked_cutout) {
                    undo_snapshot_capture("Delete Cutout");
                } else if (was_picked_sprite) {
                    undo_snapshot_capture("Delete Sprite");
                } else if (was_picked_bgalpha) {
                    undo_snapshot_capture("Delete Background Alpha");
                } else if (was_picked_coin) {
                    undo_snapshot_capture("Delete Coin");
                }

                if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (g_mode_curve && g_has_canvas && g_show_curve) {
                if (g_curve_submode == CURVE_SUBMODE_DIFF) {
                    return 0;
                }
                if (is_curve_span_brush_submode(g_curve_submode)) {
                    bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (is_shift) {
                        /* Shift + RMB: Remove attribute span at cursor */
                        RECT rc_client;
                        GetClientRect(hwnd, &rc_client);
                        int client_w = rc_client.right - rc_client.left;
                        int work_h = get_workspace_height(hwnd);
                        float cx, cy;
                        screen_to_canvas(client_w, work_h, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &cx, &cy);
                        if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                            BezierPath *active_bp = &g_paths[g_active_path_idx];
                            double dist_sq = 0.0;
                            double s_hit = project_s_window(active_bp, cx, cy, -1.0, 0.0, &dist_sq);
                            if (dist_sq <= 15.0 * 15.0) {
                                for (int sp_idx = active_bp->span_count - 1; sp_idx >= 0; --sp_idx) {
                                    if (active_bp->cache.baked_spans && sp_idx < active_bp->cache.baked_span_count) {
                                        BakedSpan *b = &active_bp->cache.baked_spans[sp_idx];
                                        if (b->active && s_hit >= b->s_c && s_hit < b->s_d) {
                                            bool match = false;
                                            if (g_curve_submode == CURVE_SUBMODE_PRIORITY && b->has_prio) {
                                                match = true;
                                                active_bp->spans[sp_idx].has_prio = false;
                                                active_bp->spans[sp_idx].priority = 0;
                                            } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL && b->has_tunnel) {
                                                match = true;
                                                active_bp->spans[sp_idx].has_tunnel = false;
                                                active_bp->spans[sp_idx].in_tunnel = 0;
                                            } else if (g_curve_submode == CURVE_SUBMODE_CLAMP && b->has_clamp) {
                                                match = true;
                                                active_bp->spans[sp_idx].has_clamp = false;
                                                active_bp->spans[sp_idx].clamp_val = 0.0f;
                                            }

                                            if (match) {
                                                if (!active_bp->spans[sp_idx].has_prio &&
                                                    !active_bp->spans[sp_idx].has_tunnel &&
                                                    !active_bp->spans[sp_idx].has_clamp) {
                                                    bezier_path_remove_span(active_bp, sp_idx);
                                                } else {
                                                    path_cache_invalidate(active_bp);
                                                }
                                                path_cache_update(active_bp);
                                                undo_snapshot_capture("Remove Curve Span");
                                                InvalidateRect(hwnd, NULL, FALSE);
                                                update_status_bar();
                                                return 0;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        return 0;
                    }

                    /* Plain RMB Click: Quick Reset / Toggle */
                    if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
                        g_var_tunnel_val = (g_var_tunnel_val == 1) ? 0 : 1;
                        g_var_write_tunnel = true;
                    } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                        g_var_clamp_val = 0.0f; /* Reset to Normal (32px) */
                        g_var_write_clamp = true;
                        sync_clamp_dist_edit_box();
                    } else if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
                        g_var_prio_val = 0; /* Reset to Baseline */
                        g_var_write_prio = true;
                        if (g_edit_prio) {
                            g_in_prio_update = true;
                            SetWindowTextA(g_edit_prio, "0");
                            g_in_prio_update = false;
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else if (g_curve_submode == CURVE_SUBMODE_DRAW) {
                    RECT rc_client;
                    GetClientRect(hwnd, &rc_client);
                    int client_w = rc_client.right - rc_client.left;
                    int work_h = get_workspace_height(hwnd);
                    RECT rc_canvas;
                    get_canvas_screen_rect(client_w, work_h, &rc_canvas);

                    bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (is_shift) {
                        /* Shift + RMB: Delete clicked path directly */
                        int hit_p = -1, hit_n = -1, hit_type = -1;
                        if (hit_test_bezier(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &rc_canvas, &hit_p, &hit_n, &hit_type)) {
                            /* Hit anchor or handle of hit_p */
                        } else {
                            /* Test proximity to curve geometry */
                            float cx, cy;
                            screen_to_canvas(client_w, work_h, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &cx, &cy);
                            for (int p = 0; p < g_path_count; ++p) {
                                double dist_sq = 0.0;
                                project_s_window(&g_paths[p], cx, cy, -1.0, 0.0, &dist_sq);
                                float max_d = 20.0f / g_zoom;
                                if (dist_sq <= (double)(max_d * max_d)) {
                                    hit_p = p;
                                    break;
                                }
                            }
                        }
                        if (hit_p >= 0 && hit_p < g_path_count) {
                            undo_ensure_baseline();
                            bezier_path_free(&g_paths[hit_p]);
                            memset(&g_paths[hit_p], 0, sizeof(BezierPath));
                            compact_empty_paths();
                            undo_snapshot_capture("Delete Curve Path");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        }
                        return 0;
                    }

                    /* Plain RMB Click in Draw Mode:
                       If a curve is currently being drawn (active path), RMB finishes and finalizes
                       drawing the curve, cleanly detaching prospective rubber-band preview so that
                       the next LMB click starts a brand new curve. */
                    if (g_active_path_idx >= 0) {
                        if (GetCapture() == hwnd) ReleaseCapture();
                        g_pen_drag_state = PEN_DRAG_NONE;
                        g_drag_path_idx = -1;
                        g_drag_node_idx = -1;
                        if (g_active_path_idx < g_path_count && g_paths[g_active_path_idx].node_count == 0) {
                            compact_empty_paths();
                        }
                        g_active_path_idx = -1;
                        g_active_node_idx = -1;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }

                    /* No active curve being drawn: RMB inspects handles/anchors for quick editing */
                    int hit_p = -1, hit_n = -1, hit_type = -1;
                    if (hit_test_bezier(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), &rc_canvas, &hit_p, &hit_n, &hit_type)) {
                        BezierPath *bp = &g_paths[hit_p];
                        if (hit_type == 0) {
                            /* RMB on Anchor: Quick delete node */
                            undo_ensure_baseline();
                            bezier_path_remove_node(bp, hit_n);
                            bezier_path_prune_collapsed_spans(bp);
                            if (bp->node_count == 0) {
                                compact_empty_paths();
                            } else if (g_active_node_idx == hit_n) {
                                g_active_node_idx = (hit_n < bp->node_count) ? hit_n : bp->node_count - 1;
                            }
                            undo_snapshot_capture("Delete Curve Node");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (hit_type == 1) {
                            /* RMB on Outgoing handle: Retract hout */
                            undo_ensure_baseline();
                            bp->nodes[hit_n].hout_x = 0.0f;
                            bp->nodes[hit_n].hout_y = 0.0f;
                            bp->nodes[hit_n].type = NODE_CUSP;
                            path_cache_invalidate(bp);
                            undo_snapshot_capture("Retract Handle");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        } else if (hit_type == 2) {
                            /* RMB on Incoming handle: Retract hin */
                            undo_ensure_baseline();
                            bp->nodes[hit_n].hin_x = 0.0f;
                            bp->nodes[hit_n].hin_y = 0.0f;
                            bp->nodes[hit_n].type = NODE_CUSP;
                            path_cache_invalidate(bp);
                            undo_snapshot_capture("Retract Handle");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                            return 0;
                        }
                    } else {
                        /* RMB on Empty Canvas: Finish/deselect current path */
                        g_active_path_idx = -1;
                        g_active_node_idx = -1;
                        g_pen_drag_state = PEN_DRAG_NONE;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
            }
            if (g_mode_element && g_frog_hovered && zupather_is_frog_visible()) {
                /* Frog is permanent in ZuPather and cannot be deleted, only repositioned */
                g_frog_selected = false;
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_mode_element && g_hovered_coin_idx >= 0 && g_hovered_coin_idx < g_treasure_point_count && zupather_is_coin_visible(g_hovered_coin_idx)) {
                undo_ensure_baseline();
                for (int i = g_hovered_coin_idx; i < g_treasure_point_count - 1; i++) {
                    g_treasure_points[i] = g_treasure_points[i + 1];
                }
                g_treasure_point_count--;
                g_hovered_coin_idx = -1;
                undo_snapshot_capture("Delete Coin");
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_mode_overlay && ((g_hovered_cutout_idx >= 0 && zupather_is_cutout_visible(g_hovered_cutout_idx)) ||
                                   (g_hovered_sprite_idx >= 0 && zupather_is_sprite_visible(g_hovered_sprite_idx)) ||
                                   (g_hovered_bgalpha_idx >= 0 && zupather_is_bgalpha_visible(g_hovered_bgalpha_idx)))) {
                bool is_shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (is_shift) {
                    /* Shift + RMB: Context Menu with Replace Image, Edit when, and Delete */
                    deselect_all_objects();
                    if (g_hovered_cutout_idx >= 0) {
                        g_cutouts[g_hovered_cutout_idx].selected = true;
                        g_selected_cutout_idx = g_hovered_cutout_idx;
                        g_overlay_active_tab = 0;
                    } else if (g_hovered_sprite_idx >= 0) {
                        g_sprites[g_hovered_sprite_idx].selected = true;
                        g_selected_sprite_idx = g_hovered_sprite_idx;
                        g_overlay_active_tab = 1;
                    } else if (g_hovered_bgalpha_idx >= 0) {
                        g_bg_alphas[g_hovered_bgalpha_idx].selected = true;
                        g_selected_bgalpha_idx = g_hovered_bgalpha_idx;
                        g_overlay_active_tab = 2;
                    }
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    POINT sp;
                    GetCursorPos(&sp);
                    HMENU hPop = CreatePopupMenu();
                    AppendMenuA(hPop, MF_STRING, ID_OVERLAY_REPLACE_IMAGE, "Replace Image...");
                    AppendMenuA(hPop, MF_SEPARATOR, 0, NULL);
                    AppendMenuA(hPop, MF_STRING, 9999, "Delete Overlay");
                    int rcmd = TrackPopupMenu(hPop, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON, sp.x, sp.y, 0, hwnd, NULL);
                    DestroyMenu(hPop);
                    if (rcmd == ID_OVERLAY_REPLACE_IMAGE) {
                        trigger_replace_selected_overlay_image(hwnd);
                        return 0;
                    } else if (rcmd != 9999) {
                        return 0;
                    }
                }
            }
            if (g_mode_overlay && g_hovered_cutout_idx >= 0 && g_hovered_cutout_idx < g_cutout_count && zupather_is_cutout_visible(g_hovered_cutout_idx)) {
                int idx = g_hovered_cutout_idx;
                undo_ensure_baseline();
                free_cutout(&g_cutouts[idx]);
                for (int i = idx; i < g_cutout_count - 1; i++) {
                    g_cutouts[i] = g_cutouts[i + 1];
                }
                g_cutout_count--;
                g_hovered_cutout_idx = -1;
                sync_cutout_image_names();
                if (g_selected_cutout_idx >= g_cutout_count) {
                    g_selected_cutout_idx = g_cutout_count - 1;
                    if (g_selected_cutout_idx < 0) g_selected_cutout_idx = 0;
                }
                undo_snapshot_capture("Delete Cutout");
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_mode_overlay && g_hovered_sprite_idx >= 0 && g_hovered_sprite_idx < g_sprite_count && zupather_is_sprite_visible(g_hovered_sprite_idx)) {
                int idx = g_hovered_sprite_idx;
                undo_ensure_baseline();
                free_sprite(&g_sprites[idx]);
                for (int i = idx; i < g_sprite_count - 1; i++) {
                    g_sprites[i] = g_sprites[i + 1];
                }
                g_sprite_count--;
                g_hovered_sprite_idx = -1;
                sync_sprite_image_names();
                if (g_selected_sprite_idx >= g_sprite_count) {
                    g_selected_sprite_idx = g_sprite_count - 1;
                    if (g_selected_sprite_idx < 0) g_selected_sprite_idx = 0;
                }
                undo_snapshot_capture("Delete Sprite");
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            if (g_mode_overlay && g_hovered_bgalpha_idx >= 0 && g_hovered_bgalpha_idx < g_bg_alpha_count && zupather_is_bgalpha_visible(g_hovered_bgalpha_idx)) {
                int idx = g_hovered_bgalpha_idx;
                undo_ensure_baseline();
                free_bgalpha(&g_bg_alphas[idx]);
                for (int i = idx; i < g_bg_alpha_count - 1; i++) {
                    g_bg_alphas[i] = g_bg_alphas[i + 1];
                }
                g_bg_alpha_count--;
                g_hovered_bgalpha_idx = -1;
                sync_bgalpha_image_names();
                undo_snapshot_capture("Delete Background Alpha");
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            return 0;
        }

        case WM_CANCELMODE:
        case WM_KILLFOCUS:
        case WM_CAPTURECHANGED: {
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            g_is_dragging_guide_thumb = false;
            g_is_dragging_guide_bg = false;
            g_is_dragging_ov_guide_thumb = false;
            g_is_dragging_ov_guide_bg = false;
            g_is_dragging_attr_thumb = false;
            g_is_dragging_attr_bg = false;
            g_is_dragging_ov_tools_thumb = false;
            g_is_dragging_ov_tools_bg = false;
            g_is_dragging_el_guide_thumb = false;
            g_is_dragging_el_guide_bg = false;
            g_is_dragging_el_tools_thumb = false;
            g_is_dragging_el_tools_bg = false;
            g_is_dragging_cv_guide_thumb = false;
            g_is_dragging_cv_guide_bg = false;
            g_is_dragging_cv_tools_thumb = false;
            g_is_dragging_cv_tools_bg = false;
            g_is_dragging_prev_guide_thumb = false;
            g_is_dragging_prev_guide_bg = false;
            g_is_dragging_prev_info_thumb = false;
            g_is_dragging_prev_info_bg = false;
            g_is_dragging_opacity_slider = false;
            g_is_dragging_clamp_slider = false;
            g_drag_canvas_handle = CANVAS_HANDLE_NONE;
            s_drag_canvas_ctrl_pending = false;
            s_drag_canvas_moved = false;
            g_is_panning = false;
            g_var_dragging = false;
            if (g_pen_drag_state == PEN_DRAG_MARQUEE) {
                free_marquee_snapshot();
            }
            g_pen_drag_state = PEN_DRAG_NONE;
            g_obj_drag_state = OBJ_DRAG_NONE;
            g_drag_path_idx = -1;
            g_drag_node_idx = -1;
            InvalidateRect(hwnd, NULL, FALSE);
            update_status_bar();
            return 0;
        }

        case WM_SYSKEYDOWN: {
            if (wParam == VK_MENU && g_mode_curve) {
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            break;
        }

        case WM_SYSKEYUP: {
            if (wParam == VK_MENU && g_mode_curve) {
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            break;
        }

        case WM_KEYUP: {
            if ((wParam == VK_SHIFT || wParam == VK_MENU || wParam == VK_CONTROL) && g_mode_curve) {
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }
            break;
        }

        case WM_KEYDOWN: {
            bool ctrl_down  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt_down   = (GetKeyState(VK_MENU) & 0x8000) != 0;

            if (ctrl_down && !shift_down && !alt_down) {
                if (wParam == VK_OEM_COMMA || wParam == ',') {
                    show_settings_dialog(hwnd);
                    return 0;
                }
                if (wParam == 'Z' || wParam == 'z') {
                    undo_perform(hwnd);
                    return 0;
                }
                if (wParam == 'Y' || wParam == 'y') {
                    undo_redo_perform(hwnd);
                    return 0;
                }
                if (wParam == 'B' || wParam == 'b') {
                    prompt_change_background_image(hwnd);
                    return 0;
                }
                if (wParam == 'H' || wParam == 'h') {
                    show_keyboard_shortcuts_dialog(hwnd);
                    return 0;
                }
            }
            if (ctrl_down && shift_down && !alt_down) {
                if (wParam == 'M' || wParam == 'm') {
                    show_manage_levels_dialog(hwnd);
                    return 0;
                }
                if (wParam == 'R' || wParam == 'r') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_CANVAS_REMOVE_IMG, 0), 0);
                    return 0;
                }
            }

            if (wParam == VK_ESCAPE) {
                if (g_pen_drag_state != PEN_DRAG_NONE || g_obj_drag_state != OBJ_DRAG_NONE) {
                    if (GetCapture() == hwnd) ReleaseCapture();
                    if (g_pen_drag_state == PEN_DRAG_MARQUEE) free_marquee_snapshot();
                    g_pen_drag_state = PEN_DRAG_NONE;
                    g_obj_drag_state = OBJ_DRAG_NONE;
                    g_drag_path_idx = -1;
                    g_drag_node_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                if (g_mode_curve) {
                    /* Cancel prospective curve rubber-band by deselecting active path and nodes */
                    if (g_active_path_idx >= 0 || g_active_node_idx >= 0) {
                        g_active_path_idx = -1;
                        g_active_node_idx = -1;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
                if (g_adjusting_overlay_priority) {
                    cancel_overlay_priority_adjustment(hwnd);
                    return 0;
                }
                if (g_mode_canvas && is_any_canvas_handle_selected()) {
                    deselect_all_canvas_handles();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                if (g_placing_frog || g_placing_coin || g_placing_cutout || g_placing_sprite || g_placing_bgalpha || g_placing_bgalpha_vector) {
                    bool was_picked_cutout  = g_picked_up_cutout;
                    bool was_picked_sprite  = g_picked_up_sprite;
                    bool was_picked_bgalpha = g_picked_up_bgalpha;
                    bool was_picked_coin    = g_picked_up_coin;

                    g_picked_up_cutout  = false;
                    g_picked_up_sprite  = false;
                    g_picked_up_bgalpha = false;
                    g_picked_up_coin    = false;

                    g_placing_frog = false;
                    g_placing_coin = false;
                    g_placing_cutout = false;
                    g_placing_sprite = false;
                    g_placing_bgalpha = false;
                    g_placing_bgalpha_vector = false;
                    g_editing_bgalpha_idx = -1;
                    free_pending_cutout();
                    free_pending_sprite();
                    free_pending_bgalpha();

                    if (was_picked_cutout) {
                        undo_snapshot_capture("Delete Cutout");
                    } else if (was_picked_sprite) {
                        undo_snapshot_capture("Delete Sprite");
                    } else if (was_picked_bgalpha) {
                        undo_snapshot_capture("Delete Background Alpha");
                    } else if (was_picked_coin) {
                        undo_snapshot_capture("Delete Coin");
                    }

                    if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
                    if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
                    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
                return 0;
            }

            if (wParam == VK_RETURN) {
                if (g_mode_curve && g_curve_submode == CURVE_SUBMODE_DRAW) {
                    /* Finish drawing active curve, detach prospective rubber band */
                    if (g_active_path_idx >= 0) {
                        g_active_path_idx = -1;
                        g_active_node_idx = -1;
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
            }

            if (!ctrl_down && !alt_down && !shift_down && wParam == VK_F1) {
                /* Global toggle for Guide panel collapse / expand */
                if (g_mode_canvas) {
                    g_hud_canvas_guide_collapsed = !g_hud_canvas_guide_collapsed;
                    g_hud_canvas_guide_scroll_y = 0;
                } else if (g_mode_overlay) {
                    g_hud_overlay_guide_collapsed = !g_hud_overlay_guide_collapsed;
                    g_hud_overlay_guide_scroll_y = 0;
                } else if (g_mode_element) {
                    g_hud_element_guide_collapsed = !g_hud_element_guide_collapsed;
                    g_hud_element_guide_scroll_y = 0;
                } else if (g_mode_curve) {
                    g_hud_shortcuts_collapsed = !g_hud_shortcuts_collapsed;
                    g_hud_guide_scroll_y = 0;
                } else {
                    g_hud_preview_guide_collapsed = !g_hud_preview_guide_collapsed;
                    g_hud_preview_guide_scroll_y = 0;
                }
                invalidate_hud_cache();
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (!ctrl_down && !alt_down && !shift_down && wParam == VK_F2) {
                if (g_mode_canvas) {
                    /* Global toggle for Canvas Tools panel collapse / expand */
                    g_hud_canvas_collapsed = !g_hud_canvas_collapsed;
                    g_hud_canvas_tools_scroll_y = 0;
                    if (g_hud_canvas_collapsed) {
                        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
                        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
                    }
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else if (g_mode_curve) {
                    /* Global toggle for Curve Attribute panel collapse / expand */
                    g_hud_mode_collapsed = !g_hud_mode_collapsed;
                    g_hud_attr_scroll_y = 0;
                    if (g_hud_mode_collapsed && g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                    if (g_hud_mode_collapsed && g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
                    if (g_hud_mode_collapsed) hide_all_zr_diff_edits();
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else if (g_mode_overlay) {
                    /* Global toggle for Overlay Tools panel collapse / expand */
                    g_hud_overlay_collapsed = !g_hud_overlay_collapsed;
                    g_hud_overlay_tools_scroll_y = 0;
                    if (g_hud_overlay_collapsed && g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else if (g_mode_element) {
                    /* Global toggle for Element Tools panel collapse / expand */
                    g_hud_element_collapsed = !g_hud_element_collapsed;
                    g_hud_element_tools_scroll_y = 0;
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                } else {
                    /* Preview Mode: Map Attribute HUD */
                    g_hud_preview_info_collapsed = !g_hud_preview_info_collapsed;
                    g_hud_preview_info_scroll_y = 0;
                    if (g_hud_preview_info_collapsed) {
                        hide_all_map_attr_edits();
                    }
                    invalidate_hud_cache();
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
            }

            if (g_mode_curve && !ctrl_down && !alt_down && wParam == VK_TAB) {
                /* Cycle through 5 submodes: Draw (0) -> Priority (1) -> Tunnel (2) -> Clump (3) -> Diff (4) -> Draw (0) */
                g_curve_submode = (CurveSubMode)((g_curve_submode + 1) % CURVE_SUBMODE_COUNT);
                g_hud_guide_scroll_y = 0;
                g_hud_attr_scroll_y = 0;
                if (g_curve_submode != CURVE_SUBMODE_PRIORITY && g_edit_prio) {
                    ShowWindow(g_edit_prio, SW_HIDE);
                }
                if (g_curve_submode != CURVE_SUBMODE_CLAMP && g_edit_clamp_dist) {
                    ShowWindow(g_edit_clamp_dist, SW_HIDE);
                }
                if (g_curve_submode != CURVE_SUBMODE_DIFF) {
                    hide_all_zr_diff_edits();
                }
                invalidate_hud_cache();
                InvalidateRect(hwnd, NULL, FALSE);
                update_status_bar();
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'I' || wParam == 'i')) {
                handle_import_svg_path(hwnd);
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'E' || wParam == 'e')) {
                handle_export_svg_path(hwnd);
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'O' || wParam == 'o')) {
                toggle_overlay_mode(hwnd);
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'B' || wParam == 'b')) {
                trigger_add_bgalpha(hwnd);
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'S' || wParam == 's')) {
                trigger_add_sprite(hwnd);
                return 0;
            }

            if (ctrl_down && shift_down && !alt_down && (wParam == 'C' || wParam == 'c')) {
                trigger_add_cutout(hwnd);
                return 0;
            }

            if (ctrl_down && !shift_down && !alt_down && (wParam == 'M' || wParam == 'm')) {
                SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CANVAS, BN_CLICKED), 0);
                return 0;
            }

            if (ctrl_down && !shift_down && !alt_down && (wParam == 'E' || wParam == 'e')) {
                SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_ELEMENT, BN_CLICKED), 0);
                return 0;
            }

            if (ctrl_down && !shift_down && !alt_down && (wParam == 'L' || wParam == 'l')) {
                toggle_level_preview(hwnd);
                return 0;
            }

            if (g_mode_curve) {
                if (is_curve_span_brush_submode(g_curve_submode)) {
                    if (!ctrl_down && !shift_down && (wParam == 'U' || wParam == 'u')) {
                        g_var_tunnel_val = (g_var_tunnel_val == 1) ? 0 : 1;
                        g_var_write_tunnel = true;
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                    if (!ctrl_down && (wParam == VK_OEM_PLUS || wParam == VK_ADD || wParam == '=')) {
                        if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                            float nv = fminf(1.0f, g_var_clamp_val + 0.05f);
                            if (fabsf(nv) < 0.02f) nv = 0.0f;
                            sync_active_clamp_span_value(nv);
                        } else {
                            uint8_t nv = (g_var_prio_val < 20) ? (uint8_t)(g_var_prio_val + 1) : 20;
                            sync_active_prio_span_value(nv);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                    if (!ctrl_down && (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT || wParam == '-')) {
                        if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                            float nv = fmaxf(-1.0f, g_var_clamp_val - 0.05f);
                            if (fabsf(nv) < 0.02f) nv = 0.0f;
                            sync_active_clamp_span_value(nv);
                        } else {
                            uint8_t nv = (g_var_prio_val > 0) ? (uint8_t)(g_var_prio_val - 1) : 0;
                            sync_active_prio_span_value(nv);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                    /* Attribute Modes lock all bezier geometry modifications */
                    return 0;
                }
                if (g_curve_submode != CURVE_SUBMODE_DRAW) {
                    /* Diff mode also locks Bezier geometry modifications */
                    return 0;
                }
                if (wParam == VK_DELETE) {
                    undo_ensure_baseline();
                    if (shift_down || ctrl_down) {
                        /* Delete entire path(s) that contain selected node(s), or active path */
                        bool deleted_any = false;
                        for (int p = 0; p < g_path_count; ++p) {
                            bool path_has_selected = false;
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                if (g_paths[p].nodes[i].selected) {
                                    path_has_selected = true;
                                    break;
                                }
                            }
                            if (path_has_selected) {
                                bezier_path_free(&g_paths[p]);
                                memset(&g_paths[p], 0, sizeof(BezierPath));
                                deleted_any = true;
                            }
                        }
                        if (!deleted_any && g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                            /* Fallback: delete active path if no individual node was selected */
                            bezier_path_free(&g_paths[g_active_path_idx]);
                            memset(&g_paths[g_active_path_idx], 0, sizeof(BezierPath));
                            deleted_any = true;
                        }
                        g_active_node_idx = -1;
                        compact_empty_paths();
                        if (deleted_any) {
                            undo_snapshot_capture("Delete Curve Path");
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }

                    /* Regular Delete: Delete individual selected node(s) without destroying the path */
                    bool any_node_deleted = false;
                    for (int p = 0; p < g_path_count; ++p) {
                        BezierPath *bp = &g_paths[p];
                        bool path_changed = false;
                        for (int i = bp->node_count - 1; i >= 0; --i) {
                            if (bp->nodes[i].selected) {
                                bezier_path_remove_node(bp, i);
                                path_changed = true;
                                any_node_deleted = true;
                            }
                        }
                        if (path_changed) {
                            bezier_path_prune_collapsed_spans(bp);
                        }
                    }
                    g_active_node_idx = -1;
                    compact_empty_paths();
                    if (any_node_deleted) {
                        undo_snapshot_capture("Delete Curve Node");
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
                    undo_ensure_baseline();
                    /* Nudge coordinates: 1 pixel per keypress */
                    float dx = 0.0f;
                    float dy = 0.0f;
                    if (wParam == VK_LEFT)  dx = -1.0f;
                    if (wParam == VK_RIGHT) dx =  1.0f;
                    if (wParam == VK_UP)    dy = -1.0f;
                    if (wParam == VK_DOWN)  dy =  1.0f;

                    if (shift_down) {
                        /* Shift + Arrow Keys: Nudge entire selected path(s) by 1px */
                        bool any_nudged = false;
                        for (int p = 0; p < g_path_count; ++p) {
                            bool path_has_selected = (p == g_active_path_idx);
                            if (!path_has_selected) {
                                for (int i = 0; i < g_paths[p].node_count; ++i) {
                                    if (g_paths[p].nodes[i].selected) {
                                        path_has_selected = true;
                                        break;
                                    }
                                }
                            }
                            if (path_has_selected) {
                                BezierPath *bp = &g_paths[p];
                                for (int i = 0; i < bp->node_count; ++i) {
                                    bp->nodes[i].x += dx;
                                    bp->nodes[i].y += dy;
                                }
                                path_cache_invalidate(bp);
                                any_nudged = true;
                            }
                        }
                        if (any_nudged) {
                            undo_snapshot_capture("Nudge Curve Path");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                        return 0;
                    } else {
                        /* Arrow Keys alone: Nudge selected anchor point(s) by 1px */
                        int nudge_cnt = 0;
                        for (int p = 0; p < g_path_count; ++p) {
                            BezierPath *bp = &g_paths[p];
                            bool path_changed = false;
                            for (int i = 0; i < bp->node_count; ++i) {
                                if (bp->nodes[i].selected) {
                                    bp->nodes[i].x += dx;
                                    bp->nodes[i].y += dy;
                                    path_changed = true;
                                    nudge_cnt++;
                                }
                            }
                            if (path_changed) {
                                bezier_path_prune_collapsed_spans(bp);
                                path_cache_invalidate(bp);
                            }
                        }
                        /* Fallback: if no node was marked selected, nudge active node */
                        if (nudge_cnt == 0 && g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                            BezierPath *bp = &g_paths[g_active_path_idx];
                            if (g_active_node_idx >= 0 && g_active_node_idx < bp->node_count) {
                                bp->nodes[g_active_node_idx].x += dx;
                                bp->nodes[g_active_node_idx].y += dy;
                                bp->nodes[g_active_node_idx].selected = true;
                                bezier_path_prune_collapsed_spans(bp);
                                path_cache_invalidate(bp);
                                nudge_cnt++;
                            }
                        }
                        if (nudge_cnt > 0) {
                            undo_snapshot_capture("Nudge Curve Node");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        }
                        return 0;
                    }
                }
                if (!ctrl_down && (wParam == 'C' || wParam == 'c')) {
                    undo_ensure_baseline();
                    /* Convert selected nodes to Sharp Corner (retract handles) */
                    int cnt = 0;
                    for (int p = 0; p < g_path_count; ++p) {
                        bool path_changed = false;
                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                            if (g_paths[p].nodes[i].selected) {
                                bezier_path_make_corner_node(&g_paths[p], i);
                                path_changed = true;
                                cnt++;
                            }
                        }
                        if (path_changed) {
                            path_cache_invalidate(&g_paths[p]);
                        }
                    }
                    if (cnt == 0 && g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_active_path_idx];
                        if (g_active_node_idx >= 0 && g_active_node_idx < bp->node_count) {
                            bezier_path_make_corner_node(bp, g_active_node_idx);
                            bp->nodes[g_active_node_idx].selected = true;
                            path_cache_invalidate(bp);
                            cnt++;
                        }
                    }
                    if (cnt > 0) {
                        undo_snapshot_capture("Corner Node");
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    return 0;
                }
                if (!ctrl_down && (wParam == 'S' || wParam == 's')) {
                    undo_ensure_baseline();
                    /* Convert selected nodes to Auto Smooth with collinear tangent */
                    int cnt = 0;
                    for (int p = 0; p < g_path_count; ++p) {
                        bool path_changed = false;
                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                            if (g_paths[p].nodes[i].selected) {
                                bezier_path_smooth_node(&g_paths[p], i);
                                path_changed = true;
                                cnt++;
                            }
                        }
                        if (path_changed) {
                            path_cache_invalidate(&g_paths[p]);
                        }
                    }
                    if (cnt == 0 && g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_active_path_idx];
                        if (g_active_node_idx >= 0 && g_active_node_idx < bp->node_count) {
                            bezier_path_smooth_node(bp, g_active_node_idx);
                            bp->nodes[g_active_node_idx].selected = true;
                            path_cache_invalidate(bp);
                            cnt++;
                        }
                    }
                    if (cnt > 0) {
                        undo_snapshot_capture("Smooth Node");
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    return 0;
                }
                if (!ctrl_down && (wParam == 'R' || wParam == 'r')) {
                    undo_ensure_baseline();
                    /* Reverse active path direction and swap handles */
                    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                        bezier_path_reverse(&g_paths[g_active_path_idx]);
                        undo_snapshot_capture("Reverse Path");
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    return 0;
                }
                if (!ctrl_down && (wParam == 'X' || wParam == 'x')) {
                    /* Split active path at selected interior node */
                    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count && g_path_count < MAX_PATHS) {
                        if (g_path_count >= 10) {
                            show_path_limit_warning(hwnd);
                            break;
                        }
                        if (g_path_count >= 3) {
                            if (!show_extra_paths_warning_dialog(hwnd, g_path_count + 1)) {
                                break;
                            }
                        }
                        BezierPath *bp = &g_paths[g_active_path_idx];
                        int split_idx = -1;
                        for (int i = 1; i < bp->node_count - 1; ++i) {
                            if (bp->nodes[i].selected) {
                                split_idx = i;
                                break;
                            }
                        }
                        if (split_idx > 0) {
                            compact_empty_paths();
                            if (g_path_count >= 10) {
                                show_path_limit_warning(hwnd);
                                return 0;
                            }
                            undo_ensure_baseline();
                            BezierPath *new_path = &g_paths[g_path_count];
                            const char *base = g_canvas_name[0] ? g_canvas_name : "curve";
                            char new_name[64];
                            snprintf(new_name, sizeof(new_name), "%.50s-%d", base, g_path_count + 1);
                            bezier_path_init(new_path, new_name);
                            if (bezier_path_split_at_node(bp, split_idx, new_path)) {
                                g_path_count++;
                                g_active_path_idx = g_path_count - 1;
                                g_active_node_idx = 0;
                                undo_snapshot_capture("Split Path");
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                            } else {
                                bezier_path_free(new_path);
                            }
                        }
                    }
                    return 0;
                }
                if (!ctrl_down && (wParam == 'J' || wParam == 'j')) {
                    /* Join two selected track endpoints with auto flow alignment */
                    struct { int p; int n; } sel_ends[2];
                    int sel_cnt = 0;
                    for (int p = 0; p < g_path_count && sel_cnt < 2; ++p) {
                        for (int i = 0; i < g_paths[p].node_count && sel_cnt < 2; ++i) {
                            if (g_paths[p].nodes[i].selected) {
                                if (i == 0 || i == g_paths[p].node_count - 1) {
                                    sel_ends[sel_cnt].p = p;
                                    sel_ends[sel_cnt].n = i;
                                    sel_cnt++;
                                }
                            }
                        }
                    }
                    if (sel_cnt == 2) {
                        undo_ensure_baseline();
                        if (sel_ends[0].p == sel_ends[1].p) {
                            /* Same path: close loop */
                            BezierPath *bp = &g_paths[sel_ends[0].p];
                            bezier_path_join_paths(bp, sel_ends[0].n, NULL, sel_ends[1].n);
                            undo_snapshot_capture("Join Paths");
                            InvalidateRect(hwnd, NULL, FALSE);
                            update_status_bar();
                        } else {
                            /* Two different paths: merge path_b into path_a */
                            int p_a = sel_ends[0].p;
                            int p_b = sel_ends[1].p;
                            BezierPath *path_a = &g_paths[p_a];
                            BezierPath *path_b = &g_paths[p_b];
                            if (bezier_path_join_paths(path_a, sel_ends[0].n, path_b, sel_ends[1].n)) {
                                bezier_path_free(path_b);
                                memset(path_b, 0, sizeof(BezierPath));
                                compact_empty_paths();
                                g_active_path_idx = p_a;
                                g_active_node_idx = path_a->node_count - 1;
                                undo_snapshot_capture("Join Paths");
                                InvalidateRect(hwnd, NULL, FALSE);
                                update_status_bar();
                            }
                        }
                    }
                    return 0;
                }
                if (wParam == VK_INSERT) {
                    /* Subdivide segment between selected node and PREVIOUS node on path at midpoint (t = 0.5) */
                    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
                        BezierPath *bp = &g_paths[g_active_path_idx];
                        if (bp->node_count >= 2) {
                            int sel_k = g_active_node_idx;
                            if (sel_k < 0 || sel_k >= bp->node_count || !bp->nodes[sel_k].selected) {
                                sel_k = -1;
                                for (int i = 0; i < bp->node_count; ++i) {
                                    if (bp->nodes[i].selected) {
                                        sel_k = i;
                                        break;
                                    }
                                }
                            }
                            if (sel_k < 0) {
                                /* If no node explicitly selected, default to the last node on the path */
                                sel_k = bp->node_count - 1;
                            }

                            int target_seg = -1;
                            if (sel_k > 0) {
                                /* Divide between selected node (sel_k) and previous node on path (sel_k - 1) */
                                target_seg = sel_k - 1;
                            } else if (sel_k == 0 && bp->is_closed) {
                                /* In closed loop, node before node 0 is the last node */
                                target_seg = bp->node_count - 1;
                            }

                            if (target_seg >= 0) {
                                undo_ensure_baseline();
                                if (bezier_path_split_segment(bp, target_seg, 0.5f)) {
                                    int new_node_idx = target_seg + 1;
                                    g_active_node_idx = new_node_idx;
                                    for (int p = 0; p < g_path_count; ++p) {
                                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                                            g_paths[p].nodes[i].selected = (p == g_active_path_idx && i == new_node_idx);
                                        }
                                    }
                                    undo_snapshot_capture("Insert Curve Node");
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    update_status_bar();
                                }
                            }
                        }
                    }
                    return 0;
                }
                if (!ctrl_down && (wParam == VK_OEM_4 || wParam == VK_OEM_6)) {
                    /* Cycle active track with '[' and ']' */
                    if (g_path_count > 0) {
                        if (wParam == VK_OEM_4) {
                            g_active_path_idx = (g_active_path_idx - 1 + g_path_count) % g_path_count;
                        } else {
                            g_active_path_idx = (g_active_path_idx + 1) % g_path_count;
                        }
                        g_active_node_idx = -1; /* Single active track, no active nodes initially */
                        for (int p = 0; p < g_path_count; ++p) {
                            for (int i = 0; i < g_paths[p].node_count; ++i) {
                                g_paths[p].nodes[i].selected = false;
                            }
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                    }
                    return 0;
                }
                if (!ctrl_down && !shift_down && (wParam == 'N' || wParam == 'n')) {
                    compact_empty_paths();
                    if (g_path_count >= 10) {
                        show_path_limit_warning(hwnd);
                        return 0;
                    }
                    /* Finish active track and prepare to start new track */
                    g_active_path_idx = -1;
                    g_active_node_idx = -1;
                    g_pen_drag_state = PEN_DRAG_NONE;
                    for (int p = 0; p < g_path_count; ++p) {
                        for (int i = 0; i < g_paths[p].node_count; ++i) {
                            g_paths[p].nodes[i].selected = false;
                        }
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                    return 0;
                }
                if (wParam == VK_SHIFT) {
                    InvalidateRect(hwnd, NULL, FALSE);
                    update_status_bar();
                }
            } else if (g_mode_canvas && g_has_canvas) {
                if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
                    if (is_any_canvas_handle_selected()) {
                        undo_ensure_baseline();
                        int old_w = g_canvas_w;
                        int old_h = g_canvas_h;
                        snapshot_canvas_drag_state();

                        int ndx = 0, ndy = 0;
                        if (wParam == VK_LEFT)  ndx = -1;
                        if (wParam == VK_RIGHT) ndx =  1;
                        if (wParam == VK_UP)    ndy = -1;
                        if (wParam == VK_DOWN)  ndy =  1;

                        float zoom = (g_zoom > 0.01f) ? g_zoom : 1.0f;

                        bool sel_r = g_canvas_handle_selected[CANVAS_HANDLE_RIGHT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_TOP_RIGHT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_RIGHT];
                        bool sel_l = g_canvas_handle_selected[CANVAS_HANDLE_LEFT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_TOP_LEFT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_LEFT];
                        bool sel_b = g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_LEFT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_BOTTOM_RIGHT];
                        bool sel_t = g_canvas_handle_selected[CANVAS_HANDLE_TOP] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_TOP_LEFT] ||
                                     g_canvas_handle_selected[CANVAS_HANDLE_TOP_RIGHT];
                        bool sel_c = g_canvas_handle_selected[CANVAS_HANDLE_CENTER_MOVE];

                        int delta_w = 0, delta_h = 0;
                        float pan_dx = 0.0f, pan_dy = 0.0f;
                        float shift_x = 0.0f, shift_y = 0.0f;

                        /* Width resizing / horizontal movement */
                        if (sel_r && !sel_l) {
                            delta_w += ndx;
                        } else if (sel_l && !sel_r) {
                            delta_w -= ndx;
                        } else if (sel_r && sel_l) {
                            /* Both edges selected: moving canvas horizontally */
                            pan_dx += (float)ndx * zoom;
                            shift_x += (float)(-ndx);
                        }

                        /* Height resizing / vertical movement */
                        if (sel_b && !sel_t) {
                            delta_h += ndy;
                        } else if (sel_t && !sel_b) {
                            delta_h -= ndy;
                        } else if (sel_b && sel_t) {
                            /* Both edges selected: moving canvas vertically */
                            pan_dy += (float)ndy * zoom;
                            shift_y += (float)(-ndy);
                        }

                        /* Center move handle */
                        if (sel_c) {
                            pan_dx += (float)ndx * zoom;
                            pan_dy += (float)ndy * zoom;
                            shift_x += (float)(-ndx);
                            shift_y += (float)(-ndy);
                        }

                        int new_w = g_canvas_w;
                        int new_h = g_canvas_h;
                        if (delta_w != 0 || delta_h != 0) {
                            new_w = g_canvas_w + delta_w;
                            new_h = g_canvas_h + delta_h;
                            if (new_w < 64) new_w = 64;
                            if (new_h < 64) new_h = 64;

                            int actual_dw = new_w - g_canvas_w;
                            int actual_dh = new_h - g_canvas_h;

                            if (sel_r && !sel_l) {
                                pan_dx += (float)actual_dw * 0.5f * zoom;
                            } else if (sel_l && !sel_r) {
                                pan_dx -= (float)actual_dw * 0.5f * zoom;
                                shift_x += (float)actual_dw;
                            }

                            if (sel_b && !sel_t) {
                                pan_dy += (float)actual_dh * 0.5f * zoom;
                            } else if (sel_t && !sel_b) {
                                pan_dy -= (float)actual_dh * 0.5f * zoom;
                                shift_y += (float)actual_dh;
                            }

                            g_canvas_w = new_w;
                            g_canvas_h = new_h;
                        }

                        g_pan_x += pan_dx;
                        g_pan_y += pan_dy;

                        bool is_resize = (old_w != new_w || old_h != new_h);
                        apply_canvas_transform(old_w, old_h, new_w, new_h, shift_x, shift_y, is_resize);
                        undo_snapshot_capture(is_resize ? "Nudge Canvas Resize" : "Nudge Canvas Move");

                        if (g_edit_cv_w && g_edit_cv_h) {
                            g_in_canvas_edit_sync = true;
                            char buf_w[16], buf_h[16];
                            snprintf(buf_w, sizeof(buf_w), "%d", g_canvas_w);
                            snprintf(buf_h, sizeof(buf_h), "%d", g_canvas_h);
                            if (GetFocus() != g_edit_cv_w) SetWindowTextA(g_edit_cv_w, buf_w);
                            if (GetFocus() != g_edit_cv_h) SetWindowTextA(g_edit_cv_h, buf_h);
                            g_in_canvas_edit_sync = false;
                        }
                        if (g_edit_w && g_edit_h) {
                            char buf_w[16], buf_h[16];
                            snprintf(buf_w, sizeof(buf_w), "%d", g_canvas_w);
                            snprintf(buf_h, sizeof(buf_h), "%d", g_canvas_h);
                            if (GetFocus() != g_edit_w) SetWindowTextA(g_edit_w, buf_w);
                            if (GetFocus() != g_edit_h) SetWindowTextA(g_edit_h, buf_h);
                        }

                        update_window_title();
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }
            } else if (g_mode_overlay || g_mode_element) {
                /* Non-Curve Modes: Overlay Mode and Element Mode */
                if (wParam == VK_DELETE) {
                    int sel_count = get_selected_object_count();
                    if (sel_count > 0) {
                        undo_ensure_baseline();
                        bool any_deleted = false;
                        if (g_mode_overlay) {
                            bool co_deleted = false;
                            for (int i = g_cutout_count - 1; i >= 0; --i) {
                                if (g_cutouts[i].selected) {
                                    free_cutout(&g_cutouts[i]);
                                    for (int j = i; j < g_cutout_count - 1; ++j) {
                                        g_cutouts[j] = g_cutouts[j + 1];
                                    }
                                    g_cutout_count--;
                                    co_deleted = true;
                                    any_deleted = true;
                                }
                            }
                            if (co_deleted) {
                                sync_cutout_image_names();
                                if (g_selected_cutout_idx >= g_cutout_count) {
                                    g_selected_cutout_idx = g_cutout_count - 1;
                                    if (g_selected_cutout_idx < 0) g_selected_cutout_idx = 0;
                                }
                            }

                            bool sp_deleted = false;
                            for (int i = g_sprite_count - 1; i >= 0; --i) {
                                if (g_sprites[i].selected) {
                                    free_sprite(&g_sprites[i]);
                                    for (int j = i; j < g_sprite_count - 1; ++j) {
                                        g_sprites[j] = g_sprites[j + 1];
                                    }
                                    g_sprite_count--;
                                    sp_deleted = true;
                                    any_deleted = true;
                                }
                            }
                            if (sp_deleted) {
                                sync_sprite_image_names();
                                if (g_selected_sprite_idx >= g_sprite_count) {
                                    g_selected_sprite_idx = g_sprite_count - 1;
                                    if (g_selected_sprite_idx < 0) g_selected_sprite_idx = 0;
                                }
                            }

                            bool ba_deleted = false;
                            for (int i = g_bg_alpha_count - 1; i >= 0; --i) {
                                if (g_bg_alphas[i].selected) {
                                    free_bgalpha(&g_bg_alphas[i]);
                                    for (int j = i; j < g_bg_alpha_count - 1; ++j) {
                                        g_bg_alphas[j] = g_bg_alphas[j + 1];
                                    }
                                    g_bg_alpha_count--;
                                    ba_deleted = true;
                                    any_deleted = true;
                                }
                            }
                            if (ba_deleted) {
                                sync_bgalpha_image_names();
                                if (g_selected_bgalpha_idx >= g_bg_alpha_count) {
                                    g_selected_bgalpha_idx = g_bg_alpha_count - 1;
                                    if (g_selected_bgalpha_idx < 0) g_selected_bgalpha_idx = 0;
                                }
                            }
                        } else if (g_mode_element) {
                            /* Element Mode: Coins (Frog cannot be deleted, only repositioned) */
                            for (int i = g_treasure_point_count - 1; i >= 0; --i) {
                                if (g_treasure_points[i].selected) {
                                    for (int j = i; j < g_treasure_point_count - 1; ++j) {
                                        g_treasure_points[j] = g_treasure_points[j + 1];
                                    }
                                    g_treasure_point_count--;
                                    any_deleted = true;
                                }
                            }
                        }
                        if (any_deleted) {
                            undo_snapshot_capture("Delete Objects");
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }

                if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
                    int sel_count = get_selected_object_count();
                    if (sel_count > 0) {
                        undo_ensure_baseline();
                        int dx = 0, dy = 0;
                        if (wParam == VK_LEFT)  dx = -1;
                        if (wParam == VK_RIGHT) dx =  1;
                        if (wParam == VK_UP)    dy = -1;
                        if (wParam == VK_DOWN)  dy =  1;

                        if (g_mode_overlay) {
                            for (int i = 0; i < g_cutout_count; ++i) {
                                if (g_cutouts[i].selected) {
                                    g_cutouts[i].x += dx;
                                    g_cutouts[i].y += dy;
                                }
                            }
                            for (int i = 0; i < g_sprite_count; ++i) {
                                if (g_sprites[i].selected) {
                                    g_sprites[i].x += dx;
                                    g_sprites[i].y += dy;
                                }
                            }
                            for (int i = 0; i < g_bg_alpha_count; ++i) {
                                if (g_bg_alphas[i].selected) {
                                    g_bg_alphas[i].x += dx;
                                    g_bg_alphas[i].y += dy;
                                }
                            }
                        } else if (g_mode_element) {
                            /* Element Mode: Frog & Coins */
                            if (g_frog_selected && g_has_frog) {
                                int fgx = g_frog_gx, fgy = g_frog_gy;
                                zupather_get_effective_frog(&fgx, &fgy);
                                zupather_set_effective_frog(fgx + dx, fgy + dy);
                            }
                            for (int i = 0; i < g_treasure_point_count; ++i) {
                                if (g_treasure_points[i].selected) {
                                    g_treasure_points[i].x += dx;
                                    g_treasure_points[i].y += dy;
                                }
                            }
                        }
                        undo_snapshot_capture("Move Object");
                        InvalidateRect(hwnd, NULL, FALSE);
                        update_status_bar();
                        return 0;
                    }
                }

                if (g_mode_overlay && GetFocus() != g_edit_prio) {
                    if (ctrl_down && !shift_down && (wParam == 'J' || wParam == 'j')) {
                        toggle_overlay_variable_mode(hwnd);
                        return 0;
                    }
                    if (!ctrl_down && (wParam == VK_OEM_4 || wParam == VK_OEM_6)) {
                        overlay_shift_selected_z_order(hwnd, (wParam == VK_OEM_4) ? -1 : 1);
                        return 0;
                    }
                }
            }

            if (ctrl_down) {
                if (wParam == 'U' || wParam == 'u') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_CURVE, BN_CLICKED), 0);
                    return 0;
                }
                else if (wParam == 'A' || wParam == 'a') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_SELECT_ALL, 0), 0);
                    return 0;
                }
                else if (wParam == 'I' || wParam == 'i') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_INVERT_SEL, 0), 0);
                    return 0;
                }
                else if (wParam == 'D' || wParam == 'd') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_DESELECT_ALL, 0), 0);
                    return 0;
                }
                else if (wParam == 'P' || wParam == 'p') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_FROG, BN_CLICKED), 0);
                    return 0;
                }
                else if (wParam == 'K' || wParam == 'k') {
                    SendMessage(hwnd, WM_COMMAND, MAKEWPARAM(ID_BTN_COIN, BN_CLICKED), 0);
                    return 0;
                }
                else if (wParam == '1') {
                    if (g_has_canvas) {
                        g_zoom = 1.0f;
                        update_status_bar();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                else if (wParam == 'R' || wParam == 'r') {
                    if (g_has_canvas) {
                        g_pan_x = 0.0f;
                        g_pan_y = 0.0f;
                        update_status_bar();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                else if (wParam == '0') {
                    zoom_to_fit(hwnd);
                    return 0;
                }
                else if (wParam == 'T' || wParam == 't') {
                    apply_theme(hwnd, (g_current_theme == THEME_LIGHT) ? THEME_DARK : THEME_LIGHT);
                    return 0;
                }
                else if (wParam == 'G' || wParam == 'g') {
                    g_show_grid = !g_show_grid;
                    save_zuma_config();
                    HMENU hmenu = GetMenu(hwnd);
                    if (hmenu) {
                        CheckMenuItem(hmenu, ID_MENU_VIEW_GRID, g_show_grid ? MF_CHECKED : MF_UNCHECKED);
                        DrawMenuBar(hwnd);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                else if (!shift_down && (wParam == 'N' || wParam == 'n')) {
                    show_new_canvas_dialog(hwnd);
                    return 0;
                }
                else if (!shift_down && (wParam == 'O' || wParam == 'o')) {
                    show_open_canvas_dialog(hwnd);
                    return 0;
                }
                else if (!shift_down && (wParam == 'S' || wParam == 's')) {
                    show_save_canvas_dialog(hwnd);
                    return 0;
                }
                else if (!shift_down && (wParam == 'Q' || wParam == 'q')) {
                    if (g_has_canvas && confirm_discard_unsaved_changes(hwnd, "closing this canvas")) {
                        close_active_canvas_project(hwnd);
                    }
                    return 0;
                }
                else if (wParam == VK_OEM_PLUS || wParam == VK_ADD || wParam == '=') {
                    if (g_has_canvas) {
                        float new_zoom = g_zoom * 1.25f;
                        if (new_zoom <= 8.0f) {
                            g_zoom = new_zoom;
                            update_status_bar();
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                    return 0;
                }
                else if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT || wParam == '-') {
                    if (g_has_canvas) {
                        float new_zoom = g_zoom / 1.25f;
                        if (new_zoom >= 0.25f) {
                            g_zoom = new_zoom;
                            update_status_bar();
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                    }
                    return 0;
                }
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);

            RECT rc_client;
            GetClientRect(hwnd, &rc_client);
            int client_w = rc_client.right - rc_client.left;
            int client_h = rc_client.bottom - rc_client.top;

            render_scene(hwnd, hdc, client_w, client_h);

            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CLOSE:
            if (!confirm_discard_unsaved_changes(hwnd, "exiting ZuPather")) {
                return 0;
            }
            capture_main_window_placement(hwnd);
            save_zuma_config();
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            capture_main_window_placement(hwnd);
            save_zuma_config();
            if (s_hMenuCbtHook) {
                UnhookWindowsHookEx(s_hMenuCbtHook);
                s_hMenuCbtHook = NULL;
            }
            if (s_menu_bar_brush) {
                DeleteObject(s_menu_bar_brush);
                s_menu_bar_brush = NULL;
            }
            free_marquee_snapshot();
            free_pending_cutout();
            free_pending_sprite();
            free_pending_bgalpha();
            for (int i = 0; i < g_bg_alpha_count; ++i) {
                free_bgalpha(&g_bg_alphas[i]);
            }
            g_bg_alpha_count = 0;
            if (g_default_bgalpha_hdc_light) { DeleteDC(g_default_bgalpha_hdc_light); g_default_bgalpha_hdc_light = NULL; }
            if (g_default_bgalpha_mask_light) { DeleteObject(g_default_bgalpha_mask_light); g_default_bgalpha_mask_light = NULL; }
            if (g_default_bgalpha_hdc_dark) { DeleteDC(g_default_bgalpha_hdc_dark); g_default_bgalpha_hdc_dark = NULL; }
            if (g_default_bgalpha_mask_dark) { DeleteObject(g_default_bgalpha_mask_dark); g_default_bgalpha_mask_dark = NULL; }
            if (g_has_default_bgalpha_img) {
                image_free(&g_default_bgalpha_img);
                g_has_default_bgalpha_img = false;
            }
            for (int i = 0; i < g_cutout_count; ++i) {
                free_cutout(&g_cutouts[i]);
            }
            g_cutout_count = 0;
            if (g_default_cutout_hdc_light) { DeleteDC(g_default_cutout_hdc_light); g_default_cutout_hdc_light = NULL; }
            if (g_default_cutout_mask_light) { DeleteObject(g_default_cutout_mask_light); g_default_cutout_mask_light = NULL; }
            if (g_default_cutout_hdc_dark) { DeleteDC(g_default_cutout_hdc_dark); g_default_cutout_hdc_dark = NULL; }
            if (g_default_cutout_mask_dark) { DeleteObject(g_default_cutout_mask_dark); g_default_cutout_mask_dark = NULL; }
            if (g_has_default_cutout_img) {
                image_free(&g_default_cutout_img);
                g_has_default_cutout_img = false;
            }
            for (int i = 0; i < g_sprite_count; ++i) {
                free_sprite(&g_sprites[i]);
            }
            g_sprite_count = 0;
            if (g_has_default_sprite_img) {
                image_free(&g_default_sprite_img);
                g_has_default_sprite_img = false;
            }
            if (g_has_bg_image) {
                image_free(&g_canvas_img);
                g_has_bg_image = false;
            }
            if (g_has_frog_img) {
                image_free(&g_frog_img);
                g_has_frog_img = false;
            }
            if (g_has_coin_img) {
                image_free(&g_coin_img);
                g_has_coin_img = false;
            }
            if (s_hMenuCbtHook) {
                UnhookWindowsHookEx(s_hMenuCbtHook);
                s_hMenuCbtHook = NULL;
            }
            if (s_menu_bar_brush) {
                DeleteObject(s_menu_bar_brush);
                s_menu_bar_brush = NULL;
            }
            KillTimer(hwnd, IDT_MEDIA_ANIMATION);
            image_subsystem_shutdown();
            destroy_fonts();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static inline void dispatch_app_msg(HWND hwnd, HACCEL hAccel, MSG *pmsg) {
    if (pmsg->message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
        char cls[32] = {0};
        HWND f = GetFocus();
        if (f) GetClassNameA(f, cls, sizeof(cls));
        bool is_edit = (_stricmp(cls, "Edit") == 0);
        if (!is_edit) {
            if ((pmsg->wParam == 'Z' || pmsg->wParam == 'z') && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                SendMessageA(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_EDIT_UNDO, 0), 0);
                return;
            } else if (pmsg->wParam == 'Y' || pmsg->wParam == 'y') {
                SendMessageA(hwnd, WM_COMMAND, MAKEWPARAM(ID_MENU_EDIT_REDO, 0), 0);
                return;
            }
        }
    }
    if (!hAccel || !TranslateAcceleratorA(hwnd, hAccel, pmsg)) {
        TranslateMessage(pmsg);
        DispatchMessage(pmsg);
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;

#if defined(_WIN32) && !defined(__APPLE__)
    if (lpCmdLine) {
        const char *cr = strstr(lpCmdLine, "--crash-report");
        if (cr) {
            cr += strlen("--crash-report");
            while (*cr == ' ' || *cr == '\t') cr++;
            char log_path[MAX_PATH] = {0};
            if (*cr == '"') {
                cr++;
                const char *endq = strchr(cr, '"');
                size_t n = endq ? (size_t)(endq - cr) : strlen(cr);
                if (n >= sizeof(log_path)) n = sizeof(log_path) - 1;
                memcpy(log_path, cr, n);
            } else {
                const char *endw = cr;
                while (*endw && *endw != ' ' && *endw != '\t') endw++;
                size_t n = (size_t)(endw - cr);
                if (n >= sizeof(log_path)) n = sizeof(log_path) - 1;
                memcpy(log_path, cr, n);
            }
            if (log_path[0]) {
                load_zuma_config();
                zupather_show_crash_report_from_file(log_path);
                return 0;
            }
        }
    }
    /* Clean up residual auto-updater files if this run is from an update */
    {
        char cleanup_path[MAX_PATH] = {0};
        if (GetModuleFileNameA(NULL, cleanup_path, sizeof(cleanup_path))) {
            char target_clean[MAX_PATH + 16] = {0};
            snprintf(target_clean, sizeof(target_clean), "%s.old", cleanup_path);
            DeleteFileA(target_clean);

            char *last_sep = strrchr(cleanup_path, '\\');
            if (!last_sep) last_sep = strrchr(cleanup_path, '/');
            if (last_sep) {
                *last_sep = '\0';
                snprintf(target_clean, sizeof(target_clean), "%s\\ZuPather_update.zip", cleanup_path);
                DeleteFileA(target_clean);
                snprintf(target_clean, sizeof(target_clean), "%s\\ZuPather_new.exe", cleanup_path);
                DeleteFileA(target_clean);
                snprintf(target_clean, sizeof(target_clean), "%s\\zupather_updater.bat", cleanup_path);
                DeleteFileA(target_clean);
            }
        }
    }
#elif defined(__linux__)
    /* Clean up residual atomic self-update backups if this run followed an AppImage update */
    {
        char cleanup_path[4096] = {0};
        const char *appimage_env = getenv("APPIMAGE");
        if (appimage_env && appimage_env[0]) {
            char *rp = realpath(appimage_env, NULL);
            if (rp) {
                snprintf(cleanup_path, sizeof(cleanup_path), "%s", rp);
                free(rp);
            } else {
                snprintf(cleanup_path, sizeof(cleanup_path), "%s", appimage_env);
            }
        } else {
            GetModuleFileNameA(NULL, cleanup_path, sizeof(cleanup_path));
        }
        if (cleanup_path[0]) {
            char target_clean[4096 + 64] = {0};
            int n = snprintf(target_clean, sizeof(target_clean), "%s.old", cleanup_path);
            if (n > 0 && (size_t)n < sizeof(target_clean)) unlink(target_clean);

            char *last_sep = strrchr(cleanup_path, '/');
            if (last_sep) {
                *last_sep = '\0';
                n = snprintf(target_clean, sizeof(target_clean), "%s/ZuPather_new.AppImage", cleanup_path);
                if (n > 0 && (size_t)n < sizeof(target_clean)) unlink(target_clean);
                n = snprintf(target_clean, sizeof(target_clean), "%s/ZuPather_dl.tmp", cleanup_path);
                if (n > 0 && (size_t)n < sizeof(target_clean)) unlink(target_clean);
                n = snprintf(target_clean, sizeof(target_clean), "%s/ZuPather_dl.tar.gz", cleanup_path);
                if (n > 0 && (size_t)n < sizeof(target_clean)) unlink(target_clean);
            }
        }
    }
#endif

    init_error_handler();

    timeBeginPeriod(1);

    /* Resolve absolute path to assets\media\ZUpather.ico next to executable */
    char full_ico_path[MAX_PATH];
    GetModuleFileNameA(NULL, full_ico_path, MAX_PATH);
    char *p_slash = strrchr(full_ico_path, '\\');
    if (p_slash) {
        strcpy(p_slash + 1, "assets\\media\\ZUpather.ico");
    } else {
        strcpy(full_ico_path, "assets\\media\\ZUpather.ico");
    }

    /* Load directly from file first to guarantee latest modified icon without system caching */
    HICON h_ico_big = (HICON)LoadImageA(NULL, full_ico_path, IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
    if (!h_ico_big) {
        h_ico_big = (HICON)LoadImageA(hInstance, MAKEINTRESOURCEA(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    }
    HICON h_ico_small = (HICON)LoadImageA(NULL, full_ico_path, IMAGE_ICON, 16, 16, LR_LOADFROMFILE);
    if (!h_ico_small) {
        h_ico_small = (HICON)LoadImageA(hInstance, MAKEINTRESOURCEA(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    }

    WNDCLASSEXA wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(WNDCLASSEXA);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = "ZuPatherMainWindow";
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon         = h_ico_big;
    wc.hIconSm       = h_ico_small;
    wc.hbrBackground = NULL;
    RegisterClassExA(&wc);

    load_zuma_config();

    RECT rc_work = { 0, 0, 1024, 768 };
    int vscr_x = 0, vscr_y = 0, vscr_w = 1024, vscr_h = 768;
#if defined(_WIN32) && !defined(__APPLE__)
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &rc_work, 0)) {
        rc_work.left = 0; rc_work.top = 0;
        rc_work.right = GetSystemMetrics(SM_CXSCREEN);
        rc_work.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    vscr_x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    vscr_y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    vscr_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    vscr_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vscr_w <= 0 || vscr_h <= 0) {
        vscr_x = rc_work.left; vscr_y = rc_work.top;
        vscr_w = rc_work.right - rc_work.left;
        vscr_h = rc_work.bottom - rc_work.top;
    }
#else
    rc_work.left = 0; rc_work.top = 0;
    rc_work.right = GetSystemMetrics(SM_CXSCREEN);
    rc_work.bottom = GetSystemMetrics(SM_CYSCREEN);
    if (rc_work.right < 640) rc_work.right = 1024;
    if (rc_work.bottom < 480) rc_work.bottom = 768;
    vscr_x = rc_work.left; vscr_y = rc_work.top;
    vscr_w = rc_work.right - rc_work.left;
    vscr_h = rc_work.bottom - rc_work.top;
#endif
    int work_w = rc_work.right - rc_work.left;
    int work_h = rc_work.bottom - rc_work.top;

    int initial_w = 980;
    int initial_h = 720;
    if (work_w > 120 && initial_w > work_w) initial_w = work_w;
    if (work_h > 120 && initial_h > work_h) initial_h = work_h;
    int initial_x = rc_work.left + (work_w - initial_w) / 2;
    int initial_y = rc_work.top + (work_h - initial_h) / 2;

    if (g_win_placement_loaded) {
        int cw = g_win_normal_w;
        int ch = g_win_normal_h;
        if (cw < 640) cw = 640;
        if (ch < 480) ch = 480;
        if (cw > vscr_w) cw = vscr_w;
        if (ch > vscr_h) ch = vscr_h;
        int cx = g_win_normal_x;
        int cy = g_win_normal_y;
        /* Keep restored window reachable inside the visible virtual desktop */
        bool on_screen = (cx + cw > vscr_x + 64) && (cx < vscr_x + vscr_w - 64) &&
                         (cy + 40 > vscr_y) && (cy < vscr_y + vscr_h - 40);
        if (!on_screen) {
            cx = rc_work.left + (work_w - cw) / 2;
            cy = rc_work.top + (work_h - ch) / 2;
        }
        initial_x = cx;
        initial_y = cy;
        initial_w = cw;
        initial_h = ch;
    } else {
        g_win_normal_x = initial_x;
        g_win_normal_y = initial_y;
        g_win_normal_w = initial_w;
        g_win_normal_h = initial_h;
        g_win_maximized = false;
        g_win_placement_loaded = true;
    }

    HWND hwnd = CreateWindowA(
        "ZuPatherMainWindow",
        "ZuPather",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        initial_x, initial_y,
        initial_w, initial_h,
        NULL, NULL, hInstance, NULL
    );

    if (!hwnd) return 1;

    if (h_ico_big) SendMessageA(hwnd, WM_SETICON, ICON_BIG, (LPARAM)h_ico_big);
    if (h_ico_small) SendMessageA(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)h_ico_small);

    int show_cmd = g_win_maximized ? SW_SHOWMAXIMIZED : nCmdShow;
    ShowWindow(hwnd, show_cmd);
    UpdateWindow(hwnd);

    /* If command line argument provided, open that canvas folder directly; otherwise show splash */
    bool opened_from_cmd = false;
    if (lpCmdLine && lpCmdLine[0]) {
        char cmd[MAX_PATH];
        strncpy(cmd, lpCmdLine, sizeof(cmd) - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        char *p = cmd;
        while (*p == ' ' || *p == '"') p++;
        char *end = p + strlen(p) - 1;
        while (end > p && (*end == ' ' || *end == '"' || *end == '\r' || *end == '\n')) {
            *end = '\0';
            end--;
        }
        if (p[0] != '\0') {
            opened_from_cmd = execute_open_canvas_folder(hwnd, p);
        }
    }
    if (!opened_from_cmd) {
        show_splash_screen_dialog(hwnd);
    }
    undo_ensure_baseline();

    HACCEL hAccel = create_app_accelerators();

    MSG msg;
#if defined(_WIN32) && !defined(__APPLE__)
    LARGE_INTEGER qpc_freq = {0}, next_frame_qpc = {0};
    QueryPerformanceFrequency(&qpc_freq);
    LONGLONG frame_ticks = (LONGLONG)((double)qpc_freq.QuadPart / 60.0);
    if (frame_ticks < 1) frame_ticks = 1;

    for (;;) {
        if (is_realtime_anim_active() && !IsIconic(hwnd)) {
            bool quit = false;
            while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    quit = true;
                    break;
                }
                dispatch_app_msg(hwnd, hAccel, &msg);
            }
            if (quit) break;

            LARGE_INTEGER now_qpc;
            QueryPerformanceCounter(&now_qpc);
            if (next_frame_qpc.QuadPart == 0) {
                next_frame_qpc = now_qpc;
            }
            if (now_qpc.QuadPart >= next_frame_qpc.QuadPart) {
                if (step_realtime_animations(hwnd, false)) {
                    UpdateWindow(hwnd);
                }
                next_frame_qpc.QuadPart += frame_ticks;
                if (now_qpc.QuadPart - next_frame_qpc.QuadPart > (qpc_freq.QuadPart / 10LL)) {
                    next_frame_qpc.QuadPart = now_qpc.QuadPart + frame_ticks;
                }
            } else {
                double rem_ms = (double)(next_frame_qpc.QuadPart - now_qpc.QuadPart) * 1000.0 / (double)qpc_freq.QuadPart;
                DWORD wait_ms = (rem_ms >= 1.5) ? (DWORD)(rem_ms - 0.5) : 0;
                if (wait_ms > 15) wait_ms = 15;
                if (wait_ms > 0) {
                    MsgWaitForMultipleObjectsEx(0, NULL, wait_ms, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                } else {
                    Sleep(1);
                }
            }
        } else {
            next_frame_qpc.QuadPart = 0;
            BOOL gm = GetMessage(&msg, NULL, 0, 0);
            if (gm <= 0) break;
            dispatch_app_msg(hwnd, hAccel, &msg);
        }
    }
#else
    while (GetMessage(&msg, NULL, 0, 0)) {
        dispatch_app_msg(hwnd, hAccel, &msg);
    }
#endif

    if (hAccel) {
        DestroyAcceleratorTable(hAccel);
    }

    timeEndPeriod(1);
    return (int)msg.wParam;
}
