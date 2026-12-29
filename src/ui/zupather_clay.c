#define CLAY_IMPLEMENTATION
#include "clay.h"
#include "zupather_clay.h"
#include "../zupather_state.h"
#include <stdio.h>

/* Static 8 MB buffer for Clay Layout Arena - zero dynamic allocations */
static uint8_t s_clay_arena_memory[8 * 1024 * 1024];
static bool s_clay_initialized = false;
static HDC s_measure_dc = NULL;

static inline RECT zpc_clay_get_rect(Clay_ElementId id) {
    Clay_ElementData d = Clay_GetElementData(id);
    if (d.found) {
        RECT r = {
            (int)d.boundingBox.x,
            (int)d.boundingBox.y,
            (int)(d.boundingBox.x + d.boundingBox.width),
            (int)(d.boundingBox.y + d.boundingBox.height)
        };
        return r;
    }
    RECT empty = {0, 0, 0, 0};
    return empty;
}

static inline RECT zpc_clay_get_rect_def(Clay_ElementId id, int def_x, int def_y, int def_w, int def_h) {
    Clay_ElementData d = Clay_GetElementData(id);
    if (d.found) {
        RECT r = {
            (int)d.boundingBox.x,
            (int)d.boundingBox.y,
            (int)(d.boundingBox.x + d.boundingBox.width),
            (int)(d.boundingBox.y + d.boundingBox.height)
        };
        return r;
    }
    RECT def_r = { def_x, def_y, def_x + def_w, def_y + def_h };
    return def_r;
}

static void zupather_clay_error_handler(Clay_ErrorData errorData) {
    char buf[512];
    snprintf(buf, sizeof(buf), "[Clay Error] %.*s\n", (int)errorData.errorText.length, errorData.errorText.chars);
    OutputDebugStringA(buf);
}

Clay_Dimensions zupather_clay_measure_text(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData) {
    HDC hdc = (HDC)userData;
    bool release_dc = false;
    if (!hdc) {
        if (!s_measure_dc) {
            s_measure_dc = CreateCompatibleDC(NULL);
        }
        hdc = s_measure_dc;
    }
    if (!hdc) {
        hdc = GetDC(NULL);
        release_dc = true;
    }

    HFONT font = g_font_primary_regular;
    if (config->fontId == CLAY_FONT_PRIMARY_BOLD) font = g_font_primary_bold;
    else if (config->fontId == CLAY_FONT_TITLE_BOLD) font = g_font_title_bold;
    else if (config->fontId == CLAY_FONT_MONO_REGULAR) font = g_font_mono_regular;
    else if (config->fontId == CLAY_FONT_MONO_BOLD) font = g_font_mono_bold;

    if (!font) font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    HFONT old_font = (HFONT)SelectObject(hdc, font);
    RECT rc = {0, 0, 0, 0};
    DrawTextA(hdc, text.chars, text.length, &rc, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(hdc, old_font);

    if (release_dc) {
        ReleaseDC(NULL, hdc);
    }

    Clay_Dimensions dim;
    dim.width = (float)(rc.right - rc.left);
    dim.height = (float)(rc.bottom - rc.top);
    return dim;
}

bool zupather_clay_init(void) {
    if (s_clay_initialized) return true;

    uint64_t minMemory = Clay_MinMemorySize();
    if (minMemory > sizeof(s_clay_arena_memory)) {
        OutputDebugStringA("[Clay] Memory arena size too small for Clay_MinMemorySize!\n");
        return false;
    }

    Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(sizeof(s_clay_arena_memory), s_clay_arena_memory);
    Clay_Dimensions initialDim = { 640.0f, 480.0f };
    Clay_ErrorHandler errHandler = { zupather_clay_error_handler, NULL };
    Clay_Initialize(arena, initialDim, errHandler);
    Clay_SetMeasureTextFunction(zupather_clay_measure_text, NULL);

    s_clay_initialized = true;
    return true;
}

void zupather_clay_set_dimensions(int width, int height) {
    if (!s_clay_initialized) zupather_clay_init();
    Clay_SetLayoutDimensions((Clay_Dimensions){ (float)width, (float)height });
}

void zupather_clay_set_pointer_state(int mouse_x, int mouse_y, bool is_down) {
    if (!s_clay_initialized) zupather_clay_init();
    Clay_SetPointerState((Clay_Vector2){ (float)mouse_x, (float)mouse_y }, is_down);
}

void zupather_clay_render_gdi(HDC hdc, Clay_RenderCommandArray commands) {
    if (!hdc || commands.length <= 0) return;

    for (int i = 0; i < commands.length; ++i) {
        Clay_RenderCommand *cmd = &commands.internalArray[i];
        RECT rc = {
            (int)cmd->boundingBox.x,
            (int)cmd->boundingBox.y,
            (int)(cmd->boundingBox.x + cmd->boundingBox.width),
            (int)(cmd->boundingBox.y + cmd->boundingBox.height)
        };

        switch (cmd->commandType) {
            case CLAY_RENDER_COMMAND_TYPE_RECTANGLE: {
                COLORREF col = RGB((BYTE)cmd->renderData.rectangle.backgroundColor.r,
                                   (BYTE)cmd->renderData.rectangle.backgroundColor.g,
                                   (BYTE)cmd->renderData.rectangle.backgroundColor.b);
                HBRUSH br = CreateSolidBrush(col);
                if (cmd->renderData.rectangle.cornerRadius.topLeft > 0.0f) {
                    HPEN null_pen = (HPEN)GetStockObject(NULL_PEN);
                    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
                    HPEN old_pen = (HPEN)SelectObject(hdc, null_pen);
                    int r = (int)(cmd->renderData.rectangle.cornerRadius.topLeft * 2.0f);
                    RoundRect(hdc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, r, r);
                    SelectObject(hdc, old_br);
                    SelectObject(hdc, old_pen);
                } else {
                    FillRect(hdc, &rc, br);
                }
                DeleteObject(br);
                break;
            }

            case CLAY_RENDER_COMMAND_TYPE_BORDER: {
                COLORREF col = RGB((BYTE)cmd->renderData.border.color.r,
                                   (BYTE)cmd->renderData.border.color.g,
                                   (BYTE)cmd->renderData.border.color.b);
                int pen_w = (int)cmd->renderData.border.width.top;
                if (pen_w < 1) pen_w = 1;
                HPEN pen = CreatePen(PS_SOLID, pen_w, col);
                HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));

                if (cmd->renderData.border.cornerRadius.topLeft > 0.0f) {
                    int r = (int)(cmd->renderData.border.cornerRadius.topLeft * 2.0f);
                    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, r, r);
                } else {
                    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
                }
                SelectObject(hdc, old_br);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);
                break;
            }

            case CLAY_RENDER_COMMAND_TYPE_TEXT: {
                COLORREF text_col = RGB((BYTE)cmd->renderData.text.textColor.r,
                                        (BYTE)cmd->renderData.text.textColor.g,
                                        (BYTE)cmd->renderData.text.textColor.b);
                HFONT font = g_font_primary_regular;
                if (cmd->renderData.text.fontId == CLAY_FONT_PRIMARY_BOLD) font = g_font_primary_bold;
                else if (cmd->renderData.text.fontId == CLAY_FONT_TITLE_BOLD) font = g_font_title_bold;
                else if (cmd->renderData.text.fontId == CLAY_FONT_MONO_REGULAR) font = g_font_mono_regular;
                else if (cmd->renderData.text.fontId == CLAY_FONT_MONO_BOLD) font = g_font_mono_bold;

                if (!font) font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, text_col);
                HFONT old_f = (HFONT)SelectObject(hdc, font);
                DrawTextA(hdc, cmd->renderData.text.stringContents.chars,
                          cmd->renderData.text.stringContents.length,
                          &rc, DT_LEFT | DT_TOP | DT_NOPREFIX);
                SelectObject(hdc, old_f);
                break;
            }

            case CLAY_RENDER_COMMAND_TYPE_SCISSOR_START: {
                HRGN rgn = CreateRectRgn(rc.left, rc.top, rc.right, rc.bottom);
                SelectClipRgn(hdc, rgn);
                DeleteObject(rgn);
                break;
            }

            case CLAY_RENDER_COMMAND_TYPE_SCISSOR_END: {
                SelectClipRgn(hdc, NULL);
                break;
            }

            case CLAY_RENDER_COMMAND_TYPE_CUSTOM: {
                uintptr_t custom_id = (uintptr_t)cmd->renderData.custom.customData;
                if (custom_id == CLAY_CUSTOM_ICON_WARN) {
                    /* 40x40 Warning Icon: Golden yellow circle with '!' */
                    HBRUSH br = CreateSolidBrush(RGB(50, 40, 15));
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(234, 179, 8));
                    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
                    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                    Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
                    SelectObject(hdc, old_br);
                    SelectObject(hdc, old_pen);
                    DeleteObject(br);
                    DeleteObject(pen);

                    HFONT f = g_font_title_bold ? g_font_title_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                    HFONT old_f = (HFONT)SelectObject(hdc, f);
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, RGB(250, 204, 21));
                    DrawTextA(hdc, "!", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    SelectObject(hdc, old_f);
                } else if (custom_id == CLAY_CUSTOM_ICON_INFO) {
                    /* 40x40 Info Icon: Blue circle with 'i' */
                    HBRUSH br = CreateSolidBrush(RGB(15, 35, 60));
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(59, 130, 246));
                    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
                    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                    Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
                    SelectObject(hdc, old_br);
                    SelectObject(hdc, old_pen);
                    DeleteObject(br);
                    DeleteObject(pen);

                    HFONT f = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                    HFONT old_f = (HFONT)SelectObject(hdc, f);
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, RGB(96, 165, 250));
                    DrawTextA(hdc, "i", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    SelectObject(hdc, old_f);
                } else if (custom_id == CLAY_CUSTOM_ICON_SUCCESS) {
                    /* 40x40 Success Icon: Green circle with checkmark */
                    HBRUSH br = CreateSolidBrush(RGB(15, 45, 25));
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(34, 197, 94));
                    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
                    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                    Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
                    SelectObject(hdc, old_br);
                    SelectObject(hdc, old_pen);
                    DeleteObject(br);
                    DeleteObject(pen);

                    HFONT f = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                    HFONT old_f = (HFONT)SelectObject(hdc, f);
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, RGB(74, 222, 128));
                    DrawTextA(hdc, "OK", 2, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    SelectObject(hdc, old_f);
                } else if (custom_id == CLAY_CUSTOM_ICON_ERROR) {
                    /* 40x40 Error Icon: Red circle with 'X' */
                    HBRUSH br = CreateSolidBrush(RGB(50, 18, 18));
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(239, 68, 68));
                    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
                    HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                    Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
                    SelectObject(hdc, old_br);
                    SelectObject(hdc, old_pen);
                    DeleteObject(br);
                    DeleteObject(pen);

                    HFONT f = g_font_primary_bold ? g_font_primary_bold : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
                    HFONT old_f = (HFONT)SelectObject(hdc, f);
                    SetBkMode(hdc, TRANSPARENT);
                    SetTextColor(hdc, RGB(248, 113, 113));
                    DrawTextA(hdc, "X", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    SelectObject(hdc, old_f);
                }
                break;
            }

            default:
                break;
        }
    }
}

/* ========================================================================= */
/* Declarative Modal Dialog Layout (Calculated via Clay Layout Engine)       */
/* ========================================================================= */
bool zupather_clay_layout_modal(
    int width,
    int hdr_h,
    int body_h,
    bool show_checkboxes,
    bool has_cancel,
    int btn_w,
    int btn_h,
    ZupatherClayModalLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 560;
    if (btn_w <= 0) btn_w = 92;
    if (btn_h <= 0) btn_h = 28;
    if (hdr_h < 24) hdr_h = 24;

    int icon_d = 36;
    int icon_y = 20;
    int icon_x = 22;
    int text_x = icon_x + icon_d + 16;
    int text_r = width - 20;
    int text_w = text_r - text_x;
    if (text_w < 120) text_w = 120;

    int content_bottom = icon_y + hdr_h + 8 + body_h;
    if (content_bottom < icon_y + icon_d) content_bottom = icon_y + icon_d;

    int btn_y = show_checkboxes ? (content_bottom + 14 + 20 + 4 + 20 + 20) : (content_bottom + 20);
    int total_h = btn_y + btn_h + 20;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, total_h);

    Clay_BeginLayout();

    CLAY(CLAY_ID("ModalRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIXED((float)total_h) },
            .padding = { 20, 20, 20, 20 }
        }
    }) {
        CLAY(CLAY_ID("ModalContentRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 16
            }
        }) {
            CLAY(CLAY_ID("ModalBadge"), {
                .layout = {
                    .sizing = { CLAY_SIZING_FIXED((float)icon_d), CLAY_SIZING_FIXED((float)icon_d) }
                }
            }) {}

            CLAY(CLAY_ID("ModalTextColumn"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() }
                }
            }) {
                CLAY(CLAY_ID("ModalHeader"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)hdr_h) }
                    }
                }) {}
                CLAY(CLAY_ID("ModalGapHdrBody"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(8) }
                    }
                }) {}
                CLAY(CLAY_ID("ModalBody"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)body_h) }
                    }
                }) {}
                if (show_checkboxes) {
                    CLAY(CLAY_ID("ModalGapBodyChk"), {
                        .layout = {
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(14) }
                        }
                    }) {}
                    CLAY(CLAY_ID("ModalChkSession"), {
                        .layout = {
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }
                        }
                    }) {}
                    CLAY(CLAY_ID("ModalGapChkInner"), {
                        .layout = {
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) }
                        }
                    }) {}
                    CLAY(CLAY_ID("ModalChkPerm"), {
                        .layout = {
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }
                        }
                    }) {}
                }
            }
        }

        CLAY(CLAY_ID("ModalGapContentButtons"), {
            .layout = {
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }
            }
        }) {}

        CLAY(CLAY_ID("ModalButtonRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)btn_h) },
                .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 10
            }
        }) {
            if (has_cancel) {
                CLAY(CLAY_ID("ModalBtnPrimary"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) }
                    }
                }) {}
                CLAY(CLAY_ID("ModalBtnCancel"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) }
                    }
                }) {}
            } else {
                CLAY(CLAY_ID("ModalBtnPrimary"), {
                    .layout = {
                        .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) }
                    }
                }) {}
            }
        }
    }

    Clay_EndLayout(0);

    /* Retrieve exact bounding boxes from Clay layout */
    Clay_ElementData badgeData = Clay_GetElementData(CLAY_ID("ModalBadge"));
    if (badgeData.found) {
        out_layout->rc_badge = (RECT){
            (int)badgeData.boundingBox.x,
            (int)badgeData.boundingBox.y,
            (int)(badgeData.boundingBox.x + badgeData.boundingBox.width),
            (int)(badgeData.boundingBox.y + badgeData.boundingBox.height)
        };
    } else {
        out_layout->rc_badge = (RECT){ icon_x, icon_y, icon_x + icon_d, icon_y + icon_d };
    }

    Clay_ElementData hdrData = Clay_GetElementData(CLAY_ID("ModalHeader"));
    if (hdrData.found) {
        out_layout->rc_header = (RECT){
            (int)hdrData.boundingBox.x,
            (int)hdrData.boundingBox.y,
            (int)(hdrData.boundingBox.x + hdrData.boundingBox.width),
            (int)(hdrData.boundingBox.y + hdrData.boundingBox.height)
        };
    } else {
        out_layout->rc_header = (RECT){ text_x, icon_y + 2, text_r, icon_y + 2 + hdr_h };
    }

    Clay_ElementData bodyData = Clay_GetElementData(CLAY_ID("ModalBody"));
    if (bodyData.found) {
        out_layout->rc_body = (RECT){
            (int)bodyData.boundingBox.x,
            (int)bodyData.boundingBox.y,
            (int)(bodyData.boundingBox.x + bodyData.boundingBox.width),
            (int)(bodyData.boundingBox.y + bodyData.boundingBox.height)
        };
    } else {
        int body_y = icon_y + hdr_h + 8;
        out_layout->rc_body = (RECT){ text_x, body_y, text_r, body_y + body_h };
    }

    if (show_checkboxes) {
        Clay_ElementData chkSessData = Clay_GetElementData(CLAY_ID("ModalChkSession"));
        if (chkSessData.found) {
            out_layout->rc_chk_session = (RECT){
                (int)chkSessData.boundingBox.x,
                (int)chkSessData.boundingBox.y,
                (int)(chkSessData.boundingBox.x + chkSessData.boundingBox.width),
                (int)(chkSessData.boundingBox.y + chkSessData.boundingBox.height)
            };
        }
        Clay_ElementData chkPermData = Clay_GetElementData(CLAY_ID("ModalChkPerm"));
        if (chkPermData.found) {
            out_layout->rc_chk_perm = (RECT){
                (int)chkPermData.boundingBox.x,
                (int)chkPermData.boundingBox.y,
                (int)(chkPermData.boundingBox.x + chkPermData.boundingBox.width),
                (int)(chkPermData.boundingBox.y + chkPermData.boundingBox.height)
            };
        }
    }

    Clay_ElementData btnPrimaryData = Clay_GetElementData(CLAY_ID("ModalBtnPrimary"));
    if (btnPrimaryData.found) {
        out_layout->rc_btn_primary = (RECT){
            (int)btnPrimaryData.boundingBox.x,
            (int)btnPrimaryData.boundingBox.y,
            (int)(btnPrimaryData.boundingBox.x + btnPrimaryData.boundingBox.width),
            (int)(btnPrimaryData.boundingBox.y + btnPrimaryData.boundingBox.height)
        };
    } else {
        int btn_y = total_h - 20 - btn_h;
        int btn_x = width - 20 - btn_w;
        if (has_cancel) btn_x -= (btn_w + 10);
        out_layout->rc_btn_primary = (RECT){ btn_x, btn_y, btn_x + btn_w, btn_y + btn_h };
    }

    if (has_cancel) {
        Clay_ElementData btnCancelData = Clay_GetElementData(CLAY_ID("ModalBtnCancel"));
        if (btnCancelData.found) {
            out_layout->rc_btn_cancel = (RECT){
                (int)btnCancelData.boundingBox.x,
                (int)btnCancelData.boundingBox.y,
                (int)(btnCancelData.boundingBox.x + btnCancelData.boundingBox.width),
                (int)(btnCancelData.boundingBox.y + btnCancelData.boundingBox.height)
            };
        } else {
            int btn_y = total_h - 20 - btn_h;
            int btn_x = width - 20 - btn_w;
            out_layout->rc_btn_cancel = (RECT){ btn_x, btn_y, btn_x + btn_w, btn_y + btn_h };
        }
    }

    out_layout->dialog_width = width;
    out_layout->dialog_height = total_h;
    return true;
}

/* ========================================================================= */
/* Declarative Settings Layout (Calculated via Clay Layout Engine)           */
/* ========================================================================= */
bool zupather_clay_layout_settings(
    int width,
    int top_offset,
    bool zulauncher_detected,
    bool is_zl_mode,
    ZupatherClaySettingsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 544;
    int est_total_h = 1400;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, est_total_h);

    int pad_top = 12 + top_offset;
    int pad_bottom = 16;
    int pad_side = 18;

    Clay_BeginLayout();

    CLAY(CLAY_ID("SettingsRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_GROW() },
            .padding = { (float)pad_side, (float)pad_side, (float)pad_top, (float)pad_bottom },
            .childGap = 10
        }
    }) {
        /* Header Banner */
        CLAY(CLAY_ID("SettingsHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(36) },
                .childGap = 2
            }
        }) {
            CLAY(CLAY_ID("SettingsHeaderTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("SettingsHeaderSub"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
            }) {}
        }

        /* Card 1: Performance & GPU Acceleration */
        CLAY(CLAY_ID("SettingsCardPerf"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 37, 10 },
                .childGap = 6
            }
        }) {
            CLAY(CLAY_ID("SettingsItemPerf1"), {
                .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() }, .childGap = 1 }
            }) {
                CLAY(CLAY_ID("SettingsChkDirectBlit"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsDescDirectBlit"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .padding = { 22, 0, 0, 0 } } }) {}
            }
            CLAY(CLAY_ID("SettingsItemPerf2"), {
                .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() }, .childGap = 1 }
            }) {
                CLAY(CLAY_ID("SettingsChkHudCache"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsDescHudCache"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .padding = { 22, 0, 0, 0 } } }) {}
            }
            CLAY(CLAY_ID("SettingsItemPerf3"), {
                .layout = { .layoutDirection = CLAY_TOP_TO_BOTTOM, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() }, .childGap = 1 }
            }) {
                CLAY(CLAY_ID("SettingsChkSmoothScroll"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsDescSmoothScroll"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .padding = { 22, 0, 0, 0 } } }) {}
            }
        }

        /* Card 2: Action History */
        CLAY(CLAY_ID("SettingsCardHist"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 39, 10 },
                .childGap = 6
            }
        }) {
            CLAY(CLAY_ID("SettingsHistRow"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .childGap = 8,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("SettingsLblUndoLimit"), { .layout = { .sizing = { CLAY_SIZING_FIXED(136), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsEditUndoLimit"), { .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsUnitUndoLimit"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
            }
            CLAY(CLAY_ID("SettingsDescUndoLimit"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
        }

        /* Card 3: Workspace & Environment */
        CLAY(CLAY_ID("SettingsCardWork"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 39, 10 },
                .childGap = 6
            }
        }) {
            CLAY(CLAY_ID("SettingsWorkRow1"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .childGap = 6,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("SettingsLblTheme"), { .layout = { .sizing = { CLAY_SIZING_FIXED(52), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsComboTheme"), { .layout = { .sizing = { CLAY_SIZING_FIXED(150), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsGapWorkRow1"), { .layout = { .sizing = { CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsLblAutoUpdate"), { .layout = { .sizing = { CLAY_SIZING_FIXED(88), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsComboAutoUpdate"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
            }
            CLAY(CLAY_ID("SettingsChkUseZumaAssets"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
            if (zulauncher_detected) {
                CLAY(CLAY_ID("SettingsWorkRowLinkMode"), {
                    .layout = {
                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                        .childGap = 8,
                        .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                    }
                }) {
                    CLAY(CLAY_ID("SettingsLblLinkMode"), { .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(24) } } }) {}
                    CLAY(CLAY_ID("SettingsComboLinkMode"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
                }
                if (is_zl_mode) {
                    CLAY(CLAY_ID("SettingsWorkRowZlMod"), {
                        .layout = {
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                            .childGap = 8,
                            .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                        }
                    }) {
                        CLAY(CLAY_ID("SettingsLblZlMod"), { .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(24) } } }) {}
                        CLAY(CLAY_ID("SettingsComboZlMod"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
                    }
                    CLAY(CLAY_ID("SettingsTxtZlInfo"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                    }) {}
                } else {
                    CLAY(CLAY_ID("SettingsWorkRow4"), {
                        .layout = {
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                            .childGap = 8,
                            .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                        }
                    }) {
                        CLAY(CLAY_ID("SettingsLblZumaDir"), { .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(24) } } }) {}
                        CLAY(CLAY_ID("SettingsTxtZumaDir"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
                        CLAY(CLAY_ID("SettingsBtnChangeZuma"), { .layout = { .sizing = { CLAY_SIZING_FIXED(80), CLAY_SIZING_FIXED(24) } } }) {}
                    }
                }
            } else {
                CLAY(CLAY_ID("SettingsWorkRow4"), {
                    .layout = {
                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                        .childGap = 8,
                        .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                    }
                }) {
                    CLAY(CLAY_ID("SettingsLblZumaDir"), { .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(24) } } }) {}
                    CLAY(CLAY_ID("SettingsTxtZumaDir"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
                    CLAY(CLAY_ID("SettingsBtnChangeZuma"), { .layout = { .sizing = { CLAY_SIZING_FIXED(80), CLAY_SIZING_FIXED(24) } } }) {}
                }
            }
        }

        /* Card 4: Views & Layer Visibility (6x2 Symmetrical Grid) */
        CLAY(CLAY_ID("SettingsCardViews"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 39, 10 },
                .childGap = 5
            }
        }) {
            CLAY(CLAY_ID("SettingsViewRow1"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChkShowGrid"),     { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkRollingBalls"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
            CLAY(CLAY_ID("SettingsViewRow2"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChk3DBalls"),      { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkColorblind"),   { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
            CLAY(CLAY_ID("SettingsViewRow3"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChkShowCurve"),    { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkShowSkull"),    { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
            CLAY(CLAY_ID("SettingsViewRow4"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChkShowFrog"),     { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkShowCoin"),     { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
            CLAY(CLAY_ID("SettingsViewRow5"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChkShowCutout"),   { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkShowSprite"),   { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
            CLAY(CLAY_ID("SettingsViewRow6"), {
                .layout = { .layoutDirection = CLAY_LEFT_TO_RIGHT, .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) }, .childGap = 12 }
            }) {
                CLAY(CLAY_ID("SettingsChkShowBgAlpha"),  { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
                CLAY(CLAY_ID("SettingsChkAnimateMedia"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } } }) {}
            }
        }

        /* Card 5: Notifications & Safeguards (100% Symmetrical 10px:10px:10px layout) */
        CLAY(CLAY_ID("SettingsCardSafe"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 39, 10 },
                .childGap = 10
            }
        }) {
            CLAY(CLAY_ID("SettingsSafeRow1"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .childGap = 8,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("SettingsSafeLabel"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(98), CLAY_SIZING_FIXED(24) } }
                }) {}
                CLAY(CLAY_ID("SettingsSafeCombo"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } }
                }) {}
            }
            CLAY(CLAY_ID("SettingsSafeRow2"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .childGap = 12,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("SettingsSafeChkSess"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(155), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("SettingsSafeChkPerm"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(155), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("SettingsSafeBtnResetAll"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } }
                }) {}
            }
        }

        /* Bottom Action Buttons */
        CLAY(CLAY_ID("SettingsBottomButtons"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) },
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("SettingsBtnResetDefaults"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(114), CLAY_SIZING_FIXED(28) } }
            }) {}
            CLAY(CLAY_ID("SettingsGapBottomSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
            }) {}
            CLAY(CLAY_ID("SettingsBtnCancel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(90), CLAY_SIZING_FIXED(28) } }
            }) {}
            CLAY(CLAY_ID("SettingsGapBottomButtons"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(28) } }
            }) {}
            CLAY(CLAY_ID("SettingsBtnSave"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(110), CLAY_SIZING_FIXED(28) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))

    out_layout->rc_header_title = GET_RECT("SettingsHeaderTitle");
    out_layout->rc_header_sub = GET_RECT("SettingsHeaderSub");

    out_layout->rc_card_perf = GET_RECT("SettingsCardPerf");
    out_layout->rc_chk_direct_blit = GET_RECT("SettingsChkDirectBlit");
    out_layout->rc_desc_direct_blit = GET_RECT("SettingsDescDirectBlit");
    out_layout->rc_chk_hud_cache = GET_RECT("SettingsChkHudCache");
    out_layout->rc_desc_hud_cache = GET_RECT("SettingsDescHudCache");
    out_layout->rc_chk_smooth_scroll = GET_RECT("SettingsChkSmoothScroll");
    out_layout->rc_desc_smooth_scroll = GET_RECT("SettingsDescSmoothScroll");

    out_layout->rc_card_history = GET_RECT("SettingsCardHist");
    out_layout->rc_lbl_undo_limit = GET_RECT("SettingsLblUndoLimit");
    out_layout->rc_edit_undo_limit = GET_RECT("SettingsEditUndoLimit");
    out_layout->rc_unit_undo_limit = GET_RECT("SettingsUnitUndoLimit");
    out_layout->rc_desc_undo_limit = GET_RECT("SettingsDescUndoLimit");

    out_layout->rc_card_workspace = GET_RECT("SettingsCardWork");
    out_layout->rc_lbl_theme = GET_RECT("SettingsLblTheme");
    out_layout->rc_combo_theme = GET_RECT("SettingsComboTheme");
    out_layout->rc_lbl_auto_update = GET_RECT("SettingsLblAutoUpdate");
    out_layout->rc_combo_auto_update = GET_RECT("SettingsComboAutoUpdate");
    out_layout->rc_chk_show_grid = GET_RECT("SettingsChkShowGrid");
    out_layout->rc_chk_use_zuma_assets = GET_RECT("SettingsChkUseZumaAssets");
    if (zulauncher_detected) {
        out_layout->rc_lbl_link_mode = GET_RECT("SettingsLblLinkMode");
        out_layout->rc_combo_link_mode = GET_RECT("SettingsComboLinkMode");
        if (is_zl_mode) {
            out_layout->rc_lbl_zl_mod = GET_RECT("SettingsLblZlMod");
            out_layout->rc_combo_zl_mod = GET_RECT("SettingsComboZlMod");
            out_layout->rc_txt_zl_info = GET_RECT("SettingsTxtZlInfo");
        } else {
            out_layout->rc_lbl_zuma_dir = GET_RECT("SettingsLblZumaDir");
            out_layout->rc_txt_zuma_dir = GET_RECT("SettingsTxtZumaDir");
            out_layout->rc_btn_change_zuma = GET_RECT("SettingsBtnChangeZuma");
        }
    } else {
        out_layout->rc_lbl_zuma_dir = GET_RECT("SettingsLblZumaDir");
        out_layout->rc_txt_zuma_dir = GET_RECT("SettingsTxtZumaDir");
        out_layout->rc_btn_change_zuma = GET_RECT("SettingsBtnChangeZuma");
    }

    out_layout->rc_card_views = GET_RECT("SettingsCardViews");
    out_layout->rc_chk_show_grid = GET_RECT("SettingsChkShowGrid");
    out_layout->rc_chk_rolling_balls = GET_RECT("SettingsChkRollingBalls");
    out_layout->rc_chk_3d_balls = GET_RECT("SettingsChk3DBalls");
    out_layout->rc_chk_show_curve = GET_RECT("SettingsChkShowCurve");
    out_layout->rc_chk_show_skull = GET_RECT("SettingsChkShowSkull");
    out_layout->rc_chk_show_frog = GET_RECT("SettingsChkShowFrog");
    out_layout->rc_chk_show_coin = GET_RECT("SettingsChkShowCoin");
    out_layout->rc_chk_show_cutout = GET_RECT("SettingsChkShowCutout");
    out_layout->rc_chk_show_sprite = GET_RECT("SettingsChkShowSprite");
    out_layout->rc_chk_show_bgalpha = GET_RECT("SettingsChkShowBgAlpha");
    out_layout->rc_chk_colorblind = GET_RECT("SettingsChkColorblind");
    out_layout->rc_chk_animate_media = GET_RECT("SettingsChkAnimateMedia");

    out_layout->rc_card_safeguards = GET_RECT("SettingsCardSafe");
    out_layout->rc_safeguard_label = GET_RECT("SettingsSafeLabel");
    out_layout->rc_safeguard_combo = GET_RECT("SettingsSafeCombo");
    out_layout->rc_safeguard_chk_session = GET_RECT("SettingsSafeChkSess");
    out_layout->rc_safeguard_chk_perm = GET_RECT("SettingsSafeChkPerm");
    out_layout->rc_safeguard_btn_reset_all = GET_RECT("SettingsSafeBtnResetAll");

    out_layout->rc_btn_reset_defaults = GET_RECT("SettingsBtnResetDefaults");
    out_layout->rc_btn_cancel = GET_RECT("SettingsBtnCancel");
    out_layout->rc_btn_save = GET_RECT("SettingsBtnSave");

    #undef GET_RECT

    out_layout->cards_total_height = (out_layout->rc_card_safeguards.bottom - out_layout->rc_card_perf.top) + 16;
    out_layout->dialog_width = width;
    out_layout->dialog_height = out_layout->rc_btn_save.bottom + pad_bottom;
    return true;
}

/* ========================================================================= */
/* Declarative Update Status Layout (Calculated via Clay Layout Engine)       */
/* ========================================================================= */
bool zupather_clay_layout_update_status(
    int width,
    bool has_progress,
    ZupatherClayUpdateStatusLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 420;
    int total_h = has_progress ? 98 : 76;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, total_h);

    Clay_BeginLayout();

    CLAY(CLAY_ID("UpdateStatusRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIXED((float)total_h) },
            .padding = { 16, 18, 14, 14 }
        }
    }) {
        CLAY(CLAY_ID("UpdateStatusTopRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(44) },
                .childGap = 14,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("UpdateStatusBadge"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_FIXED(32) } }
            }) {}
            CLAY(CLAY_ID("UpdateStatusTextCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 2
                }
            }) {
                CLAY(CLAY_ID("UpdateStatusTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("UpdateStatusMsg"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
            }
        }
        if (has_progress) {
            CLAY(CLAY_ID("UpdateStatusGapPbar"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(8) } }
            }) {}
            CLAY(CLAY_ID("UpdateStatusPbarRow"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) },
                    .childGap = 14
                }
            }) {
                CLAY(CLAY_ID("UpdateStatusPbarSpacer"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("UpdateStatusPbar"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
            }
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_str, def_x, def_y, def_w, def_h) zpc_clay_get_rect_def(CLAY_ID(id_str), (def_x), (def_y), (def_w), (def_h))

    out_layout->rc_badge = GET_RECT("UpdateStatusBadge", 16, 20, 32, 32);
    out_layout->rc_title = GET_RECT("UpdateStatusTitle", 62, 15, width - 80, 20);
    out_layout->rc_msg = GET_RECT("UpdateStatusMsg", 62, 37, width - 80, 20);
    if (has_progress) {
        out_layout->rc_pbar = GET_RECT("UpdateStatusPbar", 62, 66, width - 80, 18);
    }

    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = total_h;
    return true;
}


/* ========================================================================= */
/* Declarative Map Manager Dialog Layout via Clay                            */
/* ========================================================================= */
bool zupather_clay_layout_map_manager(
    int width,
    int height,
    int top_offset,
    ZupatherClayMapManagerLayout *out_layout
) {
    if (!out_layout) return false;
    if (width <= 0) width = 760;
    if (height <= 0) height = 550;

    if (!s_clay_initialized) zupather_clay_init();

    Clay_SetLayoutDimensions((Clay_Dimensions){ (float)width, (float)height });
    Clay_BeginLayout();

    CLAY(CLAY_ID("MapManagerRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
            .padding = { 24, 24, (uint16_t)(16 + top_offset), 24 },
            .childGap = 12
        }
    }) {
        /* Header Banner: Title (24px) + Subtitle (20px) */
        CLAY(CLAY_ID("MapManagerHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 2
            }
        }) {
            CLAY(CLAY_ID("MapManagerTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } }
            }) {}
            CLAY(CLAY_ID("MapManagerSub"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
        }

        /* Top Card: Zuma Folder Configuration (h = 76) */
        CLAY(CLAY_ID("MapManagerCardFolder"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(76) },
                .padding = { 16, 16, 10, 10 },
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            /* Left side: Label (18px) + Status (20px) + Hint (18px) */
            CLAY(CLAY_ID("MapManagerFolderTextStack"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 0
                }
            }) {
                CLAY(CLAY_ID("MapManagerFolderLabel"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("MapManagerFolderStatus"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("MapManagerFolderHint"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
            }
            CLAY(CLAY_ID("MapManagerBtnSetFolder"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(164), CLAY_SIZING_FIXED(34) } }
            }) {}
        }

        /* Two Split Columns: Zuma Maps (Left) & Canvas Projects (Right) */
        CLAY(CLAY_ID("MapManagerColumnsRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
                .childGap = 20
            }
        }) {
            /* Left Column: Zuma Maps */
            CLAY(CLAY_ID("MapManagerColLeft"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
                    .childGap = 8
                }
            }) {
                CLAY(CLAY_ID("MapManagerHdrZuma"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("MapManagerListZuma"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() } }
                }) {}
                CLAY(CLAY_ID("MapManagerBtnImport"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(32) } }
                }) {}
            }

            /* Right Column: Canvas Projects */
            CLAY(CLAY_ID("MapManagerColRight"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
                    .childGap = 8
                }
            }) {
                CLAY(CLAY_ID("MapManagerHdrCanvas"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
                CLAY(CLAY_ID("MapManagerListCanvas"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() } }
                }) {}
                CLAY(CLAY_ID("MapManagerBtnExport"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(32) } }
                }) {}
            }
        }

        /* Footer Row: Close Button right-aligned */
        CLAY(CLAY_ID("MapManagerFooterRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(32) },
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("MapManagerFooterSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(32) } }
            }) {}
            CLAY(CLAY_ID("MapManagerBtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(116), CLAY_SIZING_FIXED(32) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_MM_RECT(id_str) zpc_clay_get_rect(CLAY_ID(id_str))

    out_layout->rc_header_title = GET_MM_RECT("MapManagerTitle");
    out_layout->rc_header_sub = GET_MM_RECT("MapManagerSub");
    out_layout->rc_card_folder = GET_MM_RECT("MapManagerCardFolder");
    out_layout->rc_folder_label = GET_MM_RECT("MapManagerFolderLabel");
    out_layout->rc_folder_status = GET_MM_RECT("MapManagerFolderStatus");
    out_layout->rc_folder_hint = GET_MM_RECT("MapManagerFolderHint");
    out_layout->rc_btn_set_folder = GET_MM_RECT("MapManagerBtnSetFolder");
    out_layout->rc_hdr_zuma = GET_MM_RECT("MapManagerHdrZuma");
    out_layout->rc_list_zuma = GET_MM_RECT("MapManagerListZuma");
    out_layout->rc_btn_import = GET_MM_RECT("MapManagerBtnImport");
    out_layout->rc_hdr_canvas = GET_MM_RECT("MapManagerHdrCanvas");
    out_layout->rc_list_canvas = GET_MM_RECT("MapManagerListCanvas");
    out_layout->rc_btn_export = GET_MM_RECT("MapManagerBtnExport");
    out_layout->rc_btn_close = GET_MM_RECT("MapManagerBtnClose");
    out_layout->dialog_width = width;
    out_layout->dialog_height = height;

    #undef GET_MM_RECT
    return true;
}

/* ========================================================================= */
/* Declarative About Modal Layout via Clay                                   */
/* ========================================================================= */
bool zupather_clay_layout_about(
    int width,
    int top_offset,
    ZupatherClayAboutLayout *out_layout
) {
    if (!out_layout) return false;
    if (width <= 0) width = 580;

    if (!s_clay_initialized) zupather_clay_init();

    Clay_SetLayoutDimensions((Clay_Dimensions){ (float)width, 420.0f });
    Clay_BeginLayout();

    CLAY(CLAY_ID("AboutRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
            .padding = { 18, 18, (uint16_t)(16 + top_offset), 16 },
            .childGap = 10
        }
    }) {
        /* Header identity: Icon (48x48) + Text Stack (Title 22px, Subtitle 18px, Version 18px) */
        CLAY(CLAY_ID("AboutHeaderRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(58) },
                .childGap = 12,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("AboutIcon"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(48), CLAY_SIZING_FIXED(48) } }
            }) {}
            CLAY(CLAY_ID("AboutHeaderStack"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 1
                }
            }) {
                CLAY(CLAY_ID("AboutTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                }) {}
                CLAY(CLAY_ID("AboutSubtitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("AboutVersion"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
            }
        }

        /* 2-Line Summary Description (34px) */
        CLAY(CLAY_ID("AboutDesc"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(34) } }
        }) {}

        /* Software Information Card (Card with 7 rows, 19px per row) */
        CLAY(CLAY_ID("AboutCardInfo"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .padding = { 12, 12, 34, 8 },
                .childGap = 1
            }
        }) {
            #define DECLARE_ABOUT_ROW(n) \
                CLAY(CLAY_ID("AboutInfoRow" #n), { \
                    .layout = { \
                        .layoutDirection = CLAY_LEFT_TO_RIGHT, \
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(19) }, \
                        .childGap = 4, \
                        .childAlignment = { .y = CLAY_ALIGN_Y_CENTER } \
                    } \
                }) { \
                    CLAY(CLAY_ID("AboutInfoLbl" #n), { \
                        .layout = { .sizing = { CLAY_SIZING_FIXED(116), CLAY_SIZING_FIXED(19) } } \
                    }) {} \
                    CLAY(CLAY_ID("AboutInfoVal" #n), { \
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(19) } } \
                    }) {} \
                }

            DECLARE_ABOUT_ROW(0)
            DECLARE_ABOUT_ROW(1)
            DECLARE_ABOUT_ROW(2)
            DECLARE_ABOUT_ROW(3)
            DECLARE_ABOUT_ROW(4)
            DECLARE_ABOUT_ROW(5)
            DECLARE_ABOUT_ROW(6)
            DECLARE_ABOUT_ROW(7)

            #undef DECLARE_ABOUT_ROW
        }

        /* Bottom Action Buttons: Check for Updates + Coffee + GitHub + GitLab + Close */
        CLAY(CLAY_ID("AboutBottomButtons"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) },
                .childGap = 8,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("AboutBtnCheckUpdates"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(134), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnBuyCoffee"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(134), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnGitHub"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(72), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnGitLab"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(72), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(72), CLAY_SIZING_FIXED(30) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_AB_RECT(id_str) zpc_clay_get_rect(CLAY_ID(id_str))

    out_layout->rc_icon = GET_AB_RECT("AboutIcon");
    out_layout->rc_title = GET_AB_RECT("AboutTitle");
    out_layout->rc_subtitle = GET_AB_RECT("AboutSubtitle");
    out_layout->rc_version = GET_AB_RECT("AboutVersion");
    out_layout->rc_desc = GET_AB_RECT("AboutDesc");
    out_layout->rc_card_info = GET_AB_RECT("AboutCardInfo");

    #define GET_ABOUT_ROW(n) do { \
        out_layout->rc_info_row_lbl[n] = GET_AB_RECT("AboutInfoLbl" #n); \
        out_layout->rc_info_row_val[n] = GET_AB_RECT("AboutInfoVal" #n); \
    } while(0)

    GET_ABOUT_ROW(0);
    GET_ABOUT_ROW(1);
    GET_ABOUT_ROW(2);
    GET_ABOUT_ROW(3);
    GET_ABOUT_ROW(4);
    GET_ABOUT_ROW(5);
    GET_ABOUT_ROW(6);
    GET_ABOUT_ROW(7);

    #undef GET_ABOUT_ROW

    out_layout->rc_btn_check_updates = GET_AB_RECT("AboutBtnCheckUpdates");
    out_layout->rc_btn_buy_coffee = GET_AB_RECT("AboutBtnBuyCoffee");
    out_layout->rc_btn_github = GET_AB_RECT("AboutBtnGitHub");
    out_layout->rc_btn_gitlab = GET_AB_RECT("AboutBtnGitLab");
    out_layout->rc_btn_close = GET_AB_RECT("AboutBtnClose");

    out_layout->dialog_width = width;
    out_layout->dialog_height = out_layout->rc_btn_close.bottom + 16;

    #undef GET_AB_RECT
    return true;
}

/* ========================================================================= */
/* Declarative Keyboard Shortcuts Modal Layout via Clay                      */
/* ========================================================================= */
bool zupather_clay_layout_shortcuts(
    int width,
    int top_offset,
    const int card_row_counts[6],
    const int badge_widths[6][16],
    ZupatherClayShortcutsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));
    if (width <= 0) width = 1120;
    if (top_offset < 0) top_offset = 0;

    /* Compute uniform badge width across all 6 cards to eliminate staircase zig-zag */
    float uniform_bw = 104.0f;
    if (badge_widths) {
        for (int c = 0; c < 6; ++c) {
            int cnt = card_row_counts ? card_row_counts[c] : 0;
            if (cnt > 16) cnt = 16;
            for (int r = 0; r < cnt; ++r) {
                if ((float)badge_widths[c][r] > uniform_bw) {
                    uniform_bw = (float)badge_widths[c][r];
                }
            }
        }
    }

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 1000);

    Clay_BeginLayout();

    CLAY(CLAY_ID("ShortcutsRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
            .padding = { 16, 16, (uint16_t)(14 + top_offset), 14 },
            .childGap = 10
        }
    }) {
        /* Header identity: Title (22px) + Subtitle (16px) */
        CLAY(CLAY_ID("ShortcutsHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(40) },
                .childGap = 2
            }
        }) {
            CLAY(CLAY_ID("ShortcutsTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("ShortcutsSubtitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
            }) {}
        }

        /* Body container: 2 Symmetrical Rows of 3 Cards (Top Row & Bottom Row) */
        CLAY(CLAY_ID("ShortcutsBody"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 10
            }
        }) {
            /* 1. Top Row: Card 0 (General), Card 2 (Curve), Card 4 (Views & Layers) */
            CLAY(CLAY_ID("ShortcutsRowTop"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 12
                }
            }) {
                static const int top_ids[3] = { 0, 2, 4 };
                for (int pair_idx = 0; pair_idx < 3; ++pair_idx) {
                    int c = top_ids[pair_idx];
                    CLAY(CLAY_IDI("ShortcutsCard", c), {
                        .layout = {
                            .layoutDirection = CLAY_TOP_TO_BOTTOM,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                            .padding = { 10, 10, 8, 8 },
                            .childGap = 1
                        }
                    }) {
                        CLAY(CLAY_IDI("ShortcutsCardHdr", c), {
                            .layout = {
                                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) },
                                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                            }
                        }) {
                            CLAY(CLAY_IDI("ShortcutsCardTitle", c), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                            }) {}
                        }

                        CLAY(CLAY_IDI("ShortcutsCardSep", c), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) } }
                        }) {}

                        CLAY(CLAY_IDI("ShortcutsCardBody", c), {
                            .layout = {
                                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                                .childGap = 1
                            }
                        }) {
                            int cnt = card_row_counts ? card_row_counts[c] : 0;
                            if (cnt > 16) cnt = 16;
                            for (int r = 0; r < cnt; ++r) {
                                int key_idx = c * 16 + r;
                                CLAY(CLAY_IDI("ShortcutsRowBg", key_idx), {
                                    .layout = {
                                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) },
                                        .padding = { 6, 6, 1, 1 },
                                        .childGap = 6,
                                        .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                                    }
                                }) {
                                    CLAY(CLAY_IDI("ShortcutsRowLbl", key_idx), {
                                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                                    }) {}
                                    CLAY(CLAY_IDI("ShortcutsRowBadge", key_idx), {
                                        .layout = { .sizing = { CLAY_SIZING_FIXED(uniform_bw), CLAY_SIZING_FIXED(18) } }
                                    }) {}
                                }
                            }
                        }
                    }
                }
            }

            /* 2. Bottom Row: Card 1 (Viewport), Card 3 (Overlays & Elements), Card 5 (Variants) */
            CLAY(CLAY_ID("ShortcutsRowBottom"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 12
                }
            }) {
                static const int bot_ids[3] = { 1, 3, 5 };
                for (int pair_idx = 0; pair_idx < 3; ++pair_idx) {
                    int c = bot_ids[pair_idx];
                    CLAY(CLAY_IDI("ShortcutsCard", c), {
                        .layout = {
                            .layoutDirection = CLAY_TOP_TO_BOTTOM,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                            .padding = { 10, 10, 8, 8 },
                            .childGap = 1
                        }
                    }) {
                        CLAY(CLAY_IDI("ShortcutsCardHdr", c), {
                            .layout = {
                                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) },
                                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                            }
                        }) {
                            CLAY(CLAY_IDI("ShortcutsCardTitle", c), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                            }) {}
                        }

                        CLAY(CLAY_IDI("ShortcutsCardSep", c), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) } }
                        }) {}

                        CLAY(CLAY_IDI("ShortcutsCardBody", c), {
                            .layout = {
                                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                                .childGap = 1
                            }
                        }) {
                            int cnt = card_row_counts ? card_row_counts[c] : 0;
                            if (cnt > 16) cnt = 16;
                            for (int r = 0; r < cnt; ++r) {
                                int key_idx = c * 16 + r;
                                CLAY(CLAY_IDI("ShortcutsRowBg", key_idx), {
                                    .layout = {
                                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) },
                                        .padding = { 6, 6, 1, 1 },
                                        .childGap = 6,
                                        .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                                    }
                                }) {
                                    CLAY(CLAY_IDI("ShortcutsRowLbl", key_idx), {
                                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                                    }) {}
                                    CLAY(CLAY_IDI("ShortcutsRowBadge", key_idx), {
                                        .layout = { .sizing = { CLAY_SIZING_FIXED(uniform_bw), CLAY_SIZING_FIXED(18) } }
                                    }) {}
                                }
                            }
                        }
                    }
                }
            }
        }

        /* Footer Bar */
        CLAY(CLAY_ID("ShortcutsFooterBar"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) },
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 12
            }
        }) {
            CLAY(CLAY_ID("ShortcutsFooterHint"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
            CLAY(CLAY_ID("ShortcutsBtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(96), CLAY_SIZING_FIXED(28) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    /* Retrieve exact bounding boxes from Clay layout */
    #define GET_SC_RECT(id) zpc_clay_get_rect(id)

    out_layout->rc_header = GET_SC_RECT(CLAY_ID("ShortcutsHeader"));
    out_layout->rc_title = GET_SC_RECT(CLAY_ID("ShortcutsTitle"));
    out_layout->rc_subtitle = GET_SC_RECT(CLAY_ID("ShortcutsSubtitle"));

    for (int c = 0; c < 6; ++c) {
        out_layout->rc_card[c] = GET_SC_RECT(CLAY_IDI("ShortcutsCard", c));
        out_layout->rc_card_hdr[c] = GET_SC_RECT(CLAY_IDI("ShortcutsCardHdr", c));
        out_layout->rc_card_title[c] = GET_SC_RECT(CLAY_IDI("ShortcutsCardTitle", c));
        out_layout->rc_card_sep[c] = GET_SC_RECT(CLAY_IDI("ShortcutsCardSep", c));
        out_layout->rc_card_body[c] = GET_SC_RECT(CLAY_IDI("ShortcutsCardBody", c));

        int cnt = card_row_counts ? card_row_counts[c] : 0;
        if (cnt > 16) cnt = 16;
        for (int r = 0; r < cnt; ++r) {
            int key_idx = c * 16 + r;
            out_layout->rc_row_bg[c][r] = GET_SC_RECT(CLAY_IDI("ShortcutsRowBg", key_idx));
            out_layout->rc_row_lbl[c][r] = GET_SC_RECT(CLAY_IDI("ShortcutsRowLbl", key_idx));
            out_layout->rc_row_badge[c][r] = GET_SC_RECT(CLAY_IDI("ShortcutsRowBadge", key_idx));
        }
    }

    out_layout->rc_col_left = (RECT){ out_layout->rc_card[0].left, out_layout->rc_card[0].top, out_layout->rc_card[0].right, out_layout->rc_card[1].bottom };
    out_layout->rc_col_right = (RECT){ out_layout->rc_card[2].left, out_layout->rc_card[2].top, out_layout->rc_card[2].right, out_layout->rc_card[3].bottom };

    out_layout->rc_footer_bar = GET_SC_RECT(CLAY_ID("ShortcutsFooterBar"));
    out_layout->rc_footer_hint = GET_SC_RECT(CLAY_ID("ShortcutsFooterHint"));
    out_layout->rc_btn_close = GET_SC_RECT(CLAY_ID("ShortcutsBtnClose"));
    out_layout->dialog_width = width;
    out_layout->dialog_height = out_layout->rc_footer_bar.bottom + 14;

    #undef GET_SC_RECT
    return true;
}

/* ========================================================================= */
/* Declarative Guide HUD Layout via Clay                                     */
/* ========================================================================= */
bool zupather_clay_layout_guide(
    int width,
    int content_h,
    int work_h,
    bool is_collapsed,
    ZupatherClayGuideLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 330;
    int p_width = is_collapsed ? 135 : width;
    int header_h = 24;
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;

    int p_height = is_collapsed ? 26 : ((content_h > max_avail_h) ? max_avail_h : content_h);
    if (p_height < 26) p_height = 26;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(p_width, p_height);

    Clay_BeginLayout();

    CLAY(CLAY_ID("GuideRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)p_width), CLAY_SIZING_FIXED((float)p_height) },
            .padding = { 0, 0, 0, 0 }
        }
    }) {
        CLAY(CLAY_ID("GuideHeader"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)header_h) },
                .padding = { 8, 8, 4, 4 },
                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 6
            }
        }) {
            CLAY(CLAY_ID("GuideTitle"), {
                .layout = {
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) }
                }
            }) {}

            CLAY(CLAY_ID("GuideHint"), {
                .layout = {
                    .sizing = { CLAY_SIZING_FIT(), CLAY_SIZING_FIXED(14) }
                }
            }) {}

            CLAY(CLAY_ID("GuideChevron"), {
                .layout = {
                    .sizing = { CLAY_SIZING_FIXED(10), CLAY_SIZING_FIXED(10) }
                }
            }) {}
        }

        if (!is_collapsed) {
            CLAY(CLAY_ID("GuideSeparator"), {
                .layout = {
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) }
                }
            }) {}

            float content_layout_h = (float)(p_height - header_h - 1);
            if (content_layout_h < 0) content_layout_h = 0;
            CLAY(CLAY_ID("GuideContent"), {
                .layout = {
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(content_layout_h) },
                    .padding = { 10, 10, 4, 8 }
                }
            }) {}
        }
    }

    Clay_EndLayout(0);

    /* Retrieve exact bounding boxes from Clay layout */
    out_layout->panel_width = p_width;
    out_layout->panel_height = p_height;

    Clay_ElementData rootData = Clay_GetElementData(CLAY_ID("GuideRoot"));
    if (rootData.found) {
        out_layout->rc_panel = (RECT){
            (int)rootData.boundingBox.x,
            (int)rootData.boundingBox.y,
            (int)(rootData.boundingBox.x + rootData.boundingBox.width),
            (int)(rootData.boundingBox.y + rootData.boundingBox.height)
        };
    } else {
        out_layout->rc_panel = (RECT){ 0, 0, p_width, p_height };
    }

    Clay_ElementData hdrData = Clay_GetElementData(CLAY_ID("GuideHeader"));
    if (hdrData.found) {
        out_layout->rc_header = (RECT){
            (int)hdrData.boundingBox.x,
            (int)hdrData.boundingBox.y,
            (int)(hdrData.boundingBox.x + hdrData.boundingBox.width),
            (int)(hdrData.boundingBox.y + hdrData.boundingBox.height)
        };
    } else {
        out_layout->rc_header = (RECT){ 0, 0, p_width, header_h };
    }

    Clay_ElementData titleData = Clay_GetElementData(CLAY_ID("GuideTitle"));
    if (titleData.found) {
        out_layout->rc_title = (RECT){
            (int)titleData.boundingBox.x,
            (int)titleData.boundingBox.y,
            (int)(titleData.boundingBox.x + titleData.boundingBox.width),
            (int)(titleData.boundingBox.y + titleData.boundingBox.height)
        };
    } else {
        out_layout->rc_title = (RECT){ 8, 4, p_width - 80, 20 };
    }

    Clay_ElementData hintData = Clay_GetElementData(CLAY_ID("GuideHint"));
    if (hintData.found) {
        out_layout->rc_hint = (RECT){
            (int)hintData.boundingBox.x,
            (int)hintData.boundingBox.y,
            (int)(hintData.boundingBox.x + hintData.boundingBox.width),
            (int)(hintData.boundingBox.y + hintData.boundingBox.height)
        };
    } else {
        out_layout->rc_hint = (RECT){ p_width - 90, 5, p_width - 22, 19 };
    }

    Clay_ElementData chevData = Clay_GetElementData(CLAY_ID("GuideChevron"));
    if (chevData.found) {
        out_layout->rc_chev = (RECT){
            (int)chevData.boundingBox.x,
            (int)chevData.boundingBox.y,
            (int)(chevData.boundingBox.x + chevData.boundingBox.width),
            (int)(chevData.boundingBox.y + chevData.boundingBox.height)
        };
    } else {
        out_layout->rc_chev = (RECT){ p_width - 18, 7, p_width - 8, 17 };
    }

    Clay_ElementData sepData = Clay_GetElementData(CLAY_ID("GuideSeparator"));
    if (sepData.found) {
        out_layout->rc_sep = (RECT){
            (int)sepData.boundingBox.x,
            (int)sepData.boundingBox.y,
            (int)(sepData.boundingBox.x + sepData.boundingBox.width),
            (int)(sepData.boundingBox.y + sepData.boundingBox.height)
        };
    } else {
        out_layout->rc_sep = (RECT){ 1, header_h, p_width - 1, header_h + 1 };
    }

    Clay_ElementData contentData = Clay_GetElementData(CLAY_ID("GuideContent"));
    if (contentData.found) {
        out_layout->rc_content = (RECT){
            (int)contentData.boundingBox.x,
            (int)contentData.boundingBox.y,
            (int)(contentData.boundingBox.x + contentData.boundingBox.width),
            (int)(contentData.boundingBox.y + contentData.boundingBox.height)
        };
    } else {
        out_layout->rc_content = (RECT){ 0, header_h + 1, p_width, p_height };
    }

    return true;
}

/* ========================================================================= */
/* Declarative New Canvas Modal Layout via Clay                              */
/* ========================================================================= */
bool zupather_clay_layout_new_canvas(
    int width,
    ZupatherClayNewCanvasLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 460;
    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 900);

    Clay_BeginLayout();

    CLAY(CLAY_ID("NewCanvasRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = CLAY_PADDING_ALL(20),
            .childGap = 12
        }
    }) {
        CLAY(CLAY_ID("NewCanvasHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("NewCanvasTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("NewCanvasSub"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
        }

        CLAY(CLAY_ID("NewCanvasRow1"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 12
            }
        }) {
            CLAY(CLAY_ID("NewCanvasColName"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 5
                }
            }) {
                CLAY(CLAY_ID("NewCanvasLblName"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasEditName"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
            }

            CLAY(CLAY_ID("NewCanvasColTitle"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 5
                }
            }) {
                CLAY(CLAY_ID("NewCanvasLblTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasEditTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("NewCanvasRowDim"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 5
            }
        }) {
            CLAY(CLAY_ID("NewCanvasLblDim"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("NewCanvasDimInputs"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) },
                    .childGap = 8,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("NewCanvasEditW"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(110), CLAY_SIZING_FIXED(28) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasLblX"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(28) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasEditH"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(110), CLAY_SIZING_FIXED(28) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("NewCanvasRowImg"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 5
            }
        }) {
            CLAY(CLAY_ID("NewCanvasLblImg"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("NewCanvasImgInputs"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) },
                    .childGap = 8,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("NewCanvasEditImg"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasBtnBrowse"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(84), CLAY_SIZING_FIXED(28) } }
                }) {}
                CLAY(CLAY_ID("NewCanvasBtnClear"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(60), CLAY_SIZING_FIXED(28) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("NewCanvasFooter"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .padding = { 0, 0, 6, 0 },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("NewCanvasFooterSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) } }
            }) {}
            CLAY(CLAY_ID("NewCanvasBtnCreate"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(132), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("NewCanvasBtnCancel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(30) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("NewCanvasRoot");
    out_layout->rc_title      = GET_RECT("NewCanvasTitle");
    out_layout->rc_subtitle   = GET_RECT("NewCanvasSub");
    out_layout->rc_lbl_name   = GET_RECT("NewCanvasLblName");
    out_layout->rc_edit_name  = GET_RECT("NewCanvasEditName");
    out_layout->rc_lbl_title  = GET_RECT("NewCanvasLblTitle");
    out_layout->rc_edit_title = GET_RECT("NewCanvasEditTitle");
    out_layout->rc_lbl_dim    = GET_RECT("NewCanvasLblDim");
    out_layout->rc_edit_w     = GET_RECT("NewCanvasEditW");
    out_layout->rc_lbl_x      = GET_RECT("NewCanvasLblX");
    out_layout->rc_edit_h     = GET_RECT("NewCanvasEditH");
    out_layout->rc_lbl_img    = GET_RECT("NewCanvasLblImg");
    out_layout->rc_edit_img   = GET_RECT("NewCanvasEditImg");
    out_layout->rc_btn_browse = GET_RECT("NewCanvasBtnBrowse");
    out_layout->rc_btn_clear  = GET_RECT("NewCanvasBtnClear");
    out_layout->rc_btn_create = GET_RECT("NewCanvasBtnCreate");
    out_layout->rc_btn_cancel = GET_RECT("NewCanvasBtnCancel");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_btn_cancel.bottom + 20);
    return true;
}

/* ========================================================================= */
/* Declarative Open Canvas Modal Layout via Clay                             */
/* ========================================================================= */
bool zupather_clay_layout_open_canvas(
    int width,
    int height,
    ZupatherClayOpenCanvasLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 680;
    if (height <= 0) height = 420;
    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, height);

    Clay_BeginLayout();

    CLAY(CLAY_ID("OpenCanvasRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIXED((float)height) },
            .padding = CLAY_PADDING_ALL(20),
            .childGap = 12
        }
    }) {
        CLAY(CLAY_ID("OpenCanvasHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("OpenCanvasTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasSub"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
        }

        CLAY(CLAY_ID("OpenCanvasBody"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
                .childGap = 14
            }
        }) {
            CLAY(CLAY_ID("OpenCanvasLeftCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_FIXED(310), CLAY_SIZING_GROW() },
                    .childGap = 6
                }
            }) {
                CLAY(CLAY_ID("OpenCanvasLblList"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("OpenCanvasList"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() } }
                }) {}
            }

            CLAY(CLAY_ID("OpenCanvasRightCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() },
                    .childGap = 6
                }
            }) {
                CLAY(CLAY_ID("OpenCanvasLblDetails"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("OpenCanvasCard"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_GROW() } }
                }) {}
            }
        }

        CLAY(CLAY_ID("OpenCanvasFooter"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("OpenCanvasBtnSelect"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(144), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasBtnRename"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(84), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasBtnDelete"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(84), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasBtnRefresh"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(84), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) } }
            }) {}
            CLAY(CLAY_ID("OpenCanvasBtnCancel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(86), CLAY_SIZING_FIXED(30) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    out_layout->rc_title       = GET_RECT("OpenCanvasTitle");
    out_layout->rc_subtitle    = GET_RECT("OpenCanvasSub");
    out_layout->rc_lbl_list    = GET_RECT("OpenCanvasLblList");
    out_layout->rc_list        = GET_RECT("OpenCanvasList");
    out_layout->rc_lbl_details = GET_RECT("OpenCanvasLblDetails");
    out_layout->rc_card        = GET_RECT("OpenCanvasCard");
    out_layout->rc_btn_select  = GET_RECT("OpenCanvasBtnSelect");
    out_layout->rc_btn_rename  = GET_RECT("OpenCanvasBtnRename");
    out_layout->rc_btn_delete  = GET_RECT("OpenCanvasBtnDelete");
    out_layout->rc_btn_refresh = GET_RECT("OpenCanvasBtnRefresh");
    out_layout->rc_btn_cancel  = GET_RECT("OpenCanvasBtnCancel");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = height;
    return true;
}

/* ========================================================================= */
/* Declarative Progress Modal Layout via Clay                                */
/* ========================================================================= */
bool zupather_clay_layout_progress_modal(
    int width,
    ZupatherClayProgressLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 448;
    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 400);

    Clay_BeginLayout();

    CLAY(CLAY_ID("ProgressRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = CLAY_PADDING_ALL(20),
            .childGap = 8
        }
    }) {
        CLAY(CLAY_ID("ProgressTitle"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
        }) {}
        CLAY(CLAY_ID("ProgressStatus"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) } }
        }) {}
        CLAY(CLAY_ID("ProgressBar"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
        }) {}
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("ProgressRoot");
    out_layout->rc_title  = GET_RECT("ProgressTitle");
    out_layout->rc_status = GET_RECT("ProgressStatus");
    out_layout->rc_bar    = GET_RECT("ProgressBar");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_bar.bottom + 20);
    return true;
}

/* ========================================================================= */
/* Declarative Manage Level Variants Modal Layout via Clay                   */
/* ========================================================================= */
bool zupather_clay_layout_manage_variants(
    int width,
    ZupatherClayManageVariantsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 540;
    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 760);

    Clay_BeginLayout();

    CLAY(CLAY_ID("ManageVarRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = CLAY_PADDING_ALL(20),
            .childGap = 10
        }
    }) {
        CLAY(CLAY_ID("ManageVarHeader"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("ManageVarHdr"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("ManageVarSub"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(32) } }
            }) {}
        }

        CLAY(CLAY_ID("ManageVarList"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(148) } }
        }) {}

        CLAY(CLAY_ID("ManageVarFormRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_BOTTOM }
            }
        }) {
            CLAY(CLAY_ID("ManageVarColId"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_FIXED(150), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("ManageVarLblId"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
                }) {}
                CLAY(CLAY_ID("ManageVarEditId"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
            }

            CLAY(CLAY_ID("ManageVarColDisp"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("ManageVarLblDisp"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
                }) {}
                CLAY(CLAY_ID("ManageVarEditDisp"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("ManageVarFormRow2"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_BOTTOM }
            }
        }) {
            CLAY(CLAY_ID("ManageVarColLevelDisp"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("ManageVarLblLevelDisp"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
                }) {}
                CLAY(CLAY_ID("ManageVarEditLevelDisp"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) } }
                }) {}
            }

            CLAY(CLAY_ID("ManageVarBtnAdd"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(104), CLAY_SIZING_FIXED(28) } }
            }) {}
        }

        CLAY(CLAY_ID("ManageVarFooter"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .padding = { 0, 0, 4, 0 },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("ManageVarBtnDel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(136), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("ManageVarSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(1) } }
            }) {}
            CLAY(CLAY_ID("ManageVarBtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(94), CLAY_SIZING_FIXED(30) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("ManageVarRoot");
    out_layout->rc_hdr            = GET_RECT("ManageVarHdr");
    out_layout->rc_sub            = GET_RECT("ManageVarSub");
    out_layout->rc_list           = GET_RECT("ManageVarList");
    out_layout->rc_lbl_id         = GET_RECT("ManageVarLblId");
    out_layout->rc_edit_id        = GET_RECT("ManageVarEditId");
    out_layout->rc_lbl_disp       = GET_RECT("ManageVarLblDisp");
    out_layout->rc_edit_disp      = GET_RECT("ManageVarEditDisp");
    out_layout->rc_lbl_leveldisp  = GET_RECT("ManageVarLblLevelDisp");
    out_layout->rc_edit_leveldisp = GET_RECT("ManageVarEditLevelDisp");
    out_layout->rc_btn_add        = GET_RECT("ManageVarBtnAdd");
    out_layout->rc_btn_del        = GET_RECT("ManageVarBtnDel");
    out_layout->rc_btn_close      = GET_RECT("ManageVarBtnClose");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_btn_close.bottom + 20);
    return true;
}

/* ========================================================================= */
/* Declarative Confirm / Multi-Choice Modal Layout via Clay                  */
/* ========================================================================= */
bool zupather_clay_layout_confirm(
    int width,
    int hdr_h,
    int body_h,
    bool show_checkboxes,
    bool has_btn3,
    int btn_w,
    int btn_h,
    ZupatherClayConfirmLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = has_btn3 ? 580 : 560;
    if (btn_w <= 0) btn_w = 100;
    if (btn_h <= 0) btn_h = 28;
    if (hdr_h < 26) hdr_h = 26;
    if (body_h < 18) body_h = 18;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 900);

    Clay_BeginLayout();

    CLAY(CLAY_ID("ConfirmRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = CLAY_PADDING_ALL(20)
        }
    }) {
        CLAY(CLAY_ID("ConfirmContentRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 16
            }
        }) {
            CLAY(CLAY_ID("ConfirmBadge"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(38), CLAY_SIZING_FIXED(38) } }
            }) {}

            CLAY(CLAY_ID("ConfirmTextCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) }
                }
            }) {
                CLAY(CLAY_ID("ConfirmHeader"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)hdr_h) } }
                }) {}
                CLAY(CLAY_ID("ConfirmGapHB"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(8) } }
                }) {}
                CLAY(CLAY_ID("ConfirmBody"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)body_h) } }
                }) {}
                if (show_checkboxes) {
                    CLAY(CLAY_ID("ConfirmGapBChk"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(14) } }
                    }) {}
                    CLAY(CLAY_ID("ConfirmChkSession"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}
                    CLAY(CLAY_ID("ConfirmGapChkIn"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) } }
                    }) {}
                    CLAY(CLAY_ID("ConfirmChkPerm"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}
                }
            }
        }

        CLAY(CLAY_ID("ConfirmGapBtns"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
        }) {}

        CLAY(CLAY_ID("ConfirmBtnRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)btn_h) },
                .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 10
            }
        }) {
            CLAY(CLAY_ID("ConfirmBtn1"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) } }
            }) {}
            CLAY(CLAY_ID("ConfirmBtn2"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) } }
            }) {}
            if (has_btn3) {
                CLAY(CLAY_ID("ConfirmBtn3"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED((float)btn_w), CLAY_SIZING_FIXED((float)btn_h) } }
                }) {}
            }
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("ConfirmRoot");
    out_layout->rc_badge  = GET_RECT("ConfirmBadge");
    out_layout->rc_header = GET_RECT("ConfirmHeader");
    out_layout->rc_body   = GET_RECT("ConfirmBody");
    if (show_checkboxes) {
        out_layout->rc_chk_session = GET_RECT("ConfirmChkSession");
        out_layout->rc_chk_perm    = GET_RECT("ConfirmChkPerm");
    }
    out_layout->rc_btn1 = GET_RECT("ConfirmBtn1");
    out_layout->rc_btn2 = GET_RECT("ConfirmBtn2");
    if (has_btn3) {
        out_layout->rc_btn3 = GET_RECT("ConfirmBtn3");
    }
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_btn1.bottom + 20);
    return true;
}

/* ========================================================================= */
/* Declarative Save Canvas Modal Layout via Clay                             */
/* ========================================================================= */
bool zupather_clay_layout_save_canvas(
    int width,
    ZupatherClaySaveCanvasLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 480;
    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 900);

    Clay_BeginLayout();

    CLAY(CLAY_ID("SaveCanvasRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = { 24, 24, 16, 22 }
        }
    }) {
        CLAY(CLAY_ID("SaveCanvasHdrRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                .childGap = 8
            }
        }) {
            CLAY(CLAY_ID("SaveCanvasTitle"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("SaveCanvasRam"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(196), CLAY_SIZING_FIXED(22) } }
            }) {}
        }

        CLAY(CLAY_ID("SaveCanvasSub"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasGapStrip"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasStrip"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(86) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasGapDetail"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasDetail"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasGapName"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(6) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasNameRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 16
            }
        }) {
            CLAY(CLAY_ID("SaveCanvasNameCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_FIXED(196), CLAY_SIZING_FIT(0) },
                    .childGap = 2
                }
            }) {
                CLAY(CLAY_ID("SaveCanvasLblName"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("SaveCanvasEditName"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
            }

            CLAY(CLAY_ID("SaveCanvasTitleCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 2
                }
            }) {
                CLAY(CLAY_ID("SaveCanvasLblTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("SaveCanvasEditTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("SaveCanvasGapDim"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(8) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasDim"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasGapOpt"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(6) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasOptCol"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("SaveCanvasLblOpt"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("SaveCanvasOptControls"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .childGap = 8,
                    .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
                }
            }) {
                CLAY(CLAY_ID("SaveCanvasChkOrig"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(160), CLAY_SIZING_FIXED(24) } }
                }) {}
                CLAY(CLAY_ID("SaveCanvasComboFmt"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(100), CLAY_SIZING_FIXED(24) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("SaveCanvasGapDiff"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(10) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasDiffRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 16
            }
        }) {
            CLAY(CLAY_ID("SaveCanvasDiffCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_FIXED(196), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("SaveCanvasLblDiff"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("SaveCanvasComboDiff"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
            }

            CLAY(CLAY_ID("SaveCanvasProgCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("SaveCanvasLblProg"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("SaveCanvasLblProgVal"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("SaveCanvasGapFooter"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
        }) {}

        CLAY(CLAY_ID("SaveCanvasFooter"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(28) },
                .childGap = 12,
                .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("SaveCanvasBtnSave"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(124), CLAY_SIZING_FIXED(28) } }
            }) {}
            CLAY(CLAY_ID("SaveCanvasBtnCancel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(84), CLAY_SIZING_FIXED(28) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("SaveCanvasRoot");
    out_layout->rc_title        = GET_RECT("SaveCanvasTitle");
    out_layout->rc_ram          = GET_RECT("SaveCanvasRam");
    out_layout->rc_subtitle     = GET_RECT("SaveCanvasSub");
    out_layout->rc_strip        = GET_RECT("SaveCanvasStrip");
    out_layout->rc_detail       = GET_RECT("SaveCanvasDetail");
    out_layout->rc_lbl_name     = GET_RECT("SaveCanvasLblName");
    out_layout->rc_edit_name    = GET_RECT("SaveCanvasEditName");
    out_layout->rc_lbl_title    = GET_RECT("SaveCanvasLblTitle");
    out_layout->rc_edit_title   = GET_RECT("SaveCanvasEditTitle");
    out_layout->rc_dim          = GET_RECT("SaveCanvasDim");
    out_layout->rc_lbl_opt      = GET_RECT("SaveCanvasLblOpt");
    out_layout->rc_chk_orig     = GET_RECT("SaveCanvasChkOrig");
    out_layout->rc_combo_fmt    = GET_RECT("SaveCanvasComboFmt");
    out_layout->rc_lbl_orig_ext = out_layout->rc_combo_fmt;
    out_layout->rc_lbl_orig_ext.right = out_layout->rc_lbl_orig_ext.left + 150;
    out_layout->rc_lbl_diff     = GET_RECT("SaveCanvasLblDiff");
    out_layout->rc_combo_diff   = GET_RECT("SaveCanvasComboDiff");
    out_layout->rc_lbl_prog     = GET_RECT("SaveCanvasLblProg");
    out_layout->rc_lbl_prog_val = GET_RECT("SaveCanvasLblProgVal");
    out_layout->rc_btn_save     = GET_RECT("SaveCanvasBtnSave");
    out_layout->rc_btn_cancel   = GET_RECT("SaveCanvasBtnCancel");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_btn_cancel.bottom + 22);
    return true;
}

/* ========================================================================= */
/* Declarative Rename Modal Layout via Clay                                  */
/* ========================================================================= */
bool zupather_clay_layout_rename_dialog(
    int width,
    bool has_cur_id_row,
    bool has_second_field,
    bool has_note,
    int ok_btn_w,
    int cancel_btn_w,
    int btn_h,
    ZupatherClayRenameLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 460;
    if (ok_btn_w <= 0) ok_btn_w = 100;
    if (cancel_btn_w <= 0) cancel_btn_w = 80;
    if (btn_h <= 0) btn_h = 28;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 900);

    Clay_BeginLayout();

    CLAY(CLAY_ID("RenameRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT(0) },
            .padding = { 24, 24, 16, 20 }
        }
    }) {
        CLAY(CLAY_ID("RenameTitle"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
        }) {}
        CLAY(CLAY_ID("RenameGapSub"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(2) } }
        }) {}
        CLAY(CLAY_ID("RenameSubtitle"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
        }) {}

        if (has_cur_id_row) {
            CLAY(CLAY_ID("RenameGapCur"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(6) } }
            }) {}
            CLAY(CLAY_ID("RenameCurRow"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) },
                    .childGap = 6
                }
            }) {
                CLAY(CLAY_ID("RenameCurLbl"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(106), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("RenameCurVal"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
            }
            CLAY(CLAY_ID("RenameGapCurField"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(10) } }
            }) {}
        } else {
            CLAY(CLAY_ID("RenameGapField"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(12) } }
            }) {}
        }

        CLAY(CLAY_ID("RenameField1Col"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("RenameLbl1"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("RenameEdit1"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
            }) {}
        }

        if (has_second_field) {
            CLAY(CLAY_ID("RenameGapF2"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(10) } }
            }) {}
            CLAY(CLAY_ID("RenameField2Col"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT(0) },
                    .childGap = 4
                }
            }) {
                CLAY(CLAY_ID("RenameLbl2"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                }) {}
                CLAY(CLAY_ID("RenameEdit2"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
            }
        }

        if (has_note) {
            CLAY(CLAY_ID("RenameGapNote"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(12) } }
            }) {}
            CLAY(CLAY_ID("RenameNote"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(38) } }
            }) {}
        }

        CLAY(CLAY_ID("RenameGapBtns"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
        }) {}

        CLAY(CLAY_ID("RenameFooter"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)btn_h) },
                .childGap = 10,
                .childAlignment = { .x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("RenameBtnOk"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED((float)ok_btn_w), CLAY_SIZING_FIXED((float)btn_h) } }
            }) {}
            CLAY(CLAY_ID("RenameBtnCancel"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED((float)cancel_btn_w), CLAY_SIZING_FIXED((float)btn_h) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("RenameRoot");
    out_layout->rc_title    = GET_RECT("RenameTitle");
    out_layout->rc_subtitle = GET_RECT("RenameSubtitle");
    if (has_cur_id_row) {
        out_layout->rc_cur_id_lbl = GET_RECT("RenameCurLbl");
        out_layout->rc_cur_id_val = GET_RECT("RenameCurVal");
    }
    out_layout->rc_lbl1     = GET_RECT("RenameLbl1");
    out_layout->rc_edit1    = GET_RECT("RenameEdit1");
    if (has_second_field) {
        out_layout->rc_lbl2  = GET_RECT("RenameLbl2");
        out_layout->rc_edit2 = GET_RECT("RenameEdit2");
    }
    if (has_note) {
        out_layout->rc_note  = GET_RECT("RenameNote");
    }
    out_layout->rc_btn_ok     = GET_RECT("RenameBtnOk");
    out_layout->rc_btn_cancel = GET_RECT("RenameBtnCancel");
    #undef GET_RECT

    out_layout->dialog_width = width;
    out_layout->dialog_height = (rc_root.bottom > 0) ? rc_root.bottom : (out_layout->rc_btn_cancel.bottom + 20);
    return true;
}

bool zupather_clay_layout_overlay_tools(
    int width,
    int work_h,
    bool is_collapsed,
    int variant_count,
    bool has_replace_ctrl,
    bool has_ba_ctrl,
    bool has_prio_ctrl,
    bool has_blend_ctrl,
    bool has_var_ctrl,
    ZupatherClayOverlayToolsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 268;
    int p_width = is_collapsed ? 180 : width;
    int n_vars = (variant_count < 0) ? 0 : (variant_count > CLAY_OV_MAX_VAR_ROWS ? CLAY_OV_MAX_VAR_ROWS : variant_count);

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(p_width, 2048);

    Clay_BeginLayout();

    CLAY(CLAY_ID("OvToolsRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)p_width), CLAY_SIZING_FIT() },
            .padding = { 0, 0, 0, is_collapsed ? 0 : 8 }
        }
    }) {
        if (is_collapsed) {
            CLAY(CLAY_ID("OvHeader"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) },
                    .padding = { 8, 4, 0, 0 },
                    .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                    .childGap = 2
                }
            }) {
                CLAY(CLAY_ID("OvTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(26) } }
                }) {}
                CLAY(CLAY_ID("OvHint"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(30), CLAY_SIZING_FIXED(26) } }
                }) {}
                CLAY(CLAY_ID("OvChev"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(26) } }
                }) {}
            }
        } else {
            CLAY(CLAY_ID("OvHeader"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) },
                    .padding = { 8, 4, 4, 4 },
                    .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                    .childGap = 2
                }
            }) {
                CLAY(CLAY_ID("OvTitle"), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
                }) {}
                CLAY(CLAY_ID("OvHint"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(88), CLAY_SIZING_FIXED(16) } }
                }) {}
                CLAY(CLAY_ID("OvChev"), {
                    .layout = { .sizing = { CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(16) } }
                }) {}
            }

            CLAY(CLAY_ID("OvBody"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .padding = { 8, 8, 2, 0 },
                    .childGap = 0
                }
            }) {
                CLAY(CLAY_ID("OvViewsGroup"), {
                    .layout = {
                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                        .childGap = 0
                    }
                }) {
                    /* Dedicated Top Views Category */
                    CLAY(CLAY_ID("OvViewsHdr"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
                    }) {}
                    CLAY(CLAY_ID("OvViewCutout"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}
                    CLAY(CLAY_ID("OvViewSprite"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}
                    CLAY(CLAY_ID("OvViewBgAlpha"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}
                    CLAY(CLAY_ID("OvViewAnimateMedia"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                    }) {}

                    if (n_vars > 0) {
                        CLAY(CLAY_ID("OvVarToggleGapTop"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) } }
                        }) {}
                        CLAY(CLAY_ID("OvVarToggleBtn"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                        }) {}
                        CLAY(CLAY_ID("OvVarToggleGapBot"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(4) } }
                        }) {}
                        for (int vi = 0; vi < n_vars; ++vi) {
                            CLAY(CLAY_IDI("OvVarItem", vi), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                            }) {}
                        }
                    }

                    CLAY(CLAY_ID("OvViewsSep"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(10) } }
                    }) {}
                }

                CLAY(CLAY_ID("OvToolsGroup"), {
                    .layout = {
                        .layoutDirection = CLAY_TOP_TO_BOTTOM,
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                        .childGap = 4
                    }
                }) {
                    /* Row 1: + Background Alpha */
                    CLAY(CLAY_ID("OvBtnBgAlpha"), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                    }) {}

                    /* Row 2: + Sprite | + Cutout */
                    CLAY(CLAY_ID("OvRow2"), {
                        .layout = {
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                            .childGap = 6
                        }
                    }) {
                        CLAY(CLAY_ID("OvBtnSprite"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                        }) {}
                        CLAY(CLAY_ID("OvBtnCutout"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                        }) {}
                    }

                    /* Optional Row: Replace Image... for Selected Cutout / Sprite / BgAlpha */
                    if (has_replace_ctrl) {
                        CLAY(CLAY_ID("OvBtnReplaceImg"), {
                            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                        }) {}
                    }

                    /* Row 3: Dynamic context button + Priority / Vx Vy controls */
                    CLAY(CLAY_ID("OvRow3"), {
                        .layout = {
                            .layoutDirection = CLAY_LEFT_TO_RIGHT,
                            .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                            .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                            .childGap = 6
                        }
                    }) {
                        CLAY(CLAY_ID("OvBtnVariable"), {
                            .layout = { .sizing = { CLAY_SIZING_FIXED(112), CLAY_SIZING_FIXED(22) } }
                        }) {}
                        if (has_prio_ctrl) {
                            CLAY(CLAY_ID("OvPrioLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvPrioEdit"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(22) } }
                            }) {}
                        } else if (has_ba_ctrl) {
                            CLAY(CLAY_ID("OvVxLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(24), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvVxBox"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvVyLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(24), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvVyBox"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                        }
                    }

                    /* Row 4 (Sprite only): Blend Mode popup button + Opacity 0..100% slider */
                    if (has_blend_ctrl) {
                        CLAY(CLAY_ID("OvRowBlend"), {
                            .layout = {
                                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                                .childGap = 6
                            }
                        }) {
                            CLAY(CLAY_ID("OvBlendLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvBlendBtn"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                        }

                        CLAY(CLAY_ID("OvRowOpacity"), {
                            .layout = {
                                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                                .childGap = 6
                            }
                        }) {
                            CLAY(CLAY_ID("OvOpacityLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvOpacitySlider"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvOpacityVal"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(22) } }
                            }) {}
                        }
                    }

                    /* Row 5 (Selected / placing overlay item only): Variant popup button */
                    if (has_var_ctrl) {
                        CLAY(CLAY_ID("OvRowVar"), {
                            .layout = {
                                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                                .childGap = 6
                            }
                        }) {
                            CLAY(CLAY_ID("OvVarLbl"), {
                                .layout = { .sizing = { CLAY_SIZING_FIXED(56), CLAY_SIZING_FIXED(22) } }
                            }) {}
                            CLAY(CLAY_ID("OvVarBtn"), {
                                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                            }) {}
                        }
                    }
                }
            }
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_literal) zpc_clay_get_rect(CLAY_ID(id_literal))
    RECT rc_root = GET_RECT("OvToolsRoot");
    out_layout->rc_header = GET_RECT("OvHeader");
    out_layout->rc_title  = GET_RECT("OvTitle");
    out_layout->rc_hint   = GET_RECT("OvHint");
    out_layout->rc_chev   = GET_RECT("OvChev");
    if (!is_collapsed) {
        out_layout->rc_views_hdr    = GET_RECT("OvViewsHdr");
        out_layout->rc_view_cutout        = GET_RECT("OvViewCutout");
        out_layout->rc_view_sprite        = GET_RECT("OvViewSprite");
        out_layout->rc_view_bgalpha       = GET_RECT("OvViewBgAlpha");
        out_layout->rc_view_animate_media = GET_RECT("OvViewAnimateMedia");
        out_layout->variant_row_count = n_vars;
        if (n_vars > 0) {
            out_layout->rc_var_toggle_btn = GET_RECT("OvVarToggleBtn");
            for (int vi = 0; vi < n_vars; ++vi) {
                out_layout->rc_var_rows[vi] = zpc_clay_get_rect(CLAY_IDI("OvVarItem", vi));
            }
        }
        out_layout->rc_views_sep    = GET_RECT("OvViewsSep");
        out_layout->rc_btn_bgalpha  = GET_RECT("OvBtnBgAlpha");
        out_layout->rc_btn_sprite   = GET_RECT("OvBtnSprite");
        out_layout->rc_btn_cutout   = GET_RECT("OvBtnCutout");
        if (has_replace_ctrl) {
            out_layout->rc_btn_replace_img = GET_RECT("OvBtnReplaceImg");
        }
        out_layout->rc_btn_variable = GET_RECT("OvBtnVariable");
        if (has_prio_ctrl) {
            out_layout->rc_prio_lbl  = GET_RECT("OvPrioLbl");
            out_layout->rc_prio_edit = GET_RECT("OvPrioEdit");
        } else if (has_ba_ctrl) {
            out_layout->rc_vx_lbl = GET_RECT("OvVxLbl");
            out_layout->rc_vx_box = GET_RECT("OvVxBox");
            out_layout->rc_vy_lbl = GET_RECT("OvVyLbl");
            out_layout->rc_vy_box = GET_RECT("OvVyBox");
        }
        if (has_blend_ctrl) {
            out_layout->rc_blend_lbl      = GET_RECT("OvBlendLbl");
            out_layout->rc_blend_btn      = GET_RECT("OvBlendBtn");
            out_layout->rc_opacity_lbl    = GET_RECT("OvOpacityLbl");
            out_layout->rc_opacity_slider = GET_RECT("OvOpacitySlider");
            out_layout->rc_opacity_val    = GET_RECT("OvOpacityVal");
        }
        if (has_var_ctrl) {
            out_layout->rc_var_lbl = GET_RECT("OvVarLbl");
            out_layout->rc_var_btn = GET_RECT("OvVarBtn");
        }
    }
    #undef GET_RECT

    int content_h = is_collapsed ? 26 : ((rc_root.bottom > 26) ? rc_root.bottom : 180);
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int p_height = is_collapsed ? 26 : ((content_h > max_avail_h) ? max_avail_h : content_h);
    if (p_height < 26) p_height = 26;

    out_layout->content_height = content_h;
    out_layout->panel_width    = p_width;
    out_layout->panel_height   = p_height;
    return true;
}

bool zupather_clay_layout_curve_diff(
    int width,
    int top_y,
    int sub_note_h,
    bool has_sync_btn,
    ZupatherClayCurveDiffLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 268;
    if (top_y < 0) top_y = 0;
    if (sub_note_h < 16) sub_note_h = 16;

    if (!s_clay_initialized) {
        zupather_clay_init();
    }
    zupather_clay_set_dimensions(width, 4096);

    Clay_BeginLayout();

    CLAY(CLAY_ID("DiffRoot"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)width), CLAY_SIZING_FIT() },
            .padding = { 8, 8, (uint16_t)top_y, 10 },
            .childGap = 4
        }
    }) {
        CLAY(CLAY_ID("DiffEnableRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("DiffEnableChk"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(22) } }
            }) {}
            CLAY(CLAY_ID("DiffEnableBadge"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
        }

        CLAY(CLAY_ID("DiffSubNote"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED((float)sub_note_h) } }
        }) {}

        CLAY(CLAY_ID("DiffTrackRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) },
                .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                .childGap = 4
            }
        }) {
            CLAY(CLAY_ID("DiffTrackLbl"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(92), CLAY_SIZING_FIXED(18) } }
            }) {}
            CLAY(CLAY_ID("DiffTrackVal"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
        }

        CLAY(CLAY_ID("DiffPresetHdr"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
        }) {}

        CLAY(CLAY_ID("DiffPresetRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                .childGap = 4
            }
        }) {
            for (int k = 0; k < 4; ++k) {
                CLAY(CLAY_IDI("DiffPresetBtn", k), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                }) {}
            }
        }

        CLAY(CLAY_ID("DiffSepAttr"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(6) } }
        }) {}

        CLAY(CLAY_ID("DiffAttrHdr"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
        }) {}

        CLAY(CLAY_ID("DiffAttrGroup"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 2
            }
        }) {
            for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
                CLAY(CLAY_IDI("DiffRow", i), {
                    .layout = {
                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                        .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) },
                        .childAlignment = { .x = CLAY_ALIGN_X_LEFT, .y = CLAY_ALIGN_Y_CENTER },
                        .childGap = 4
                    }
                }) {
                    CLAY(CLAY_IDI("DiffLbl", i), {
                        .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
                    }) {}
                    CLAY(CLAY_IDI("DiffVal", i), {
                        .layout = { .sizing = { CLAY_SIZING_FIXED(72), CLAY_SIZING_FIXED(22) } }
                    }) {}
                }
            }
        }

        CLAY(CLAY_ID("DiffSepFlags"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(6) } }
        }) {}

        CLAY(CLAY_ID("DiffFlagsHdr"), {
            .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(16) } }
        }) {}

        CLAY(CLAY_ID("DiffFlagsCol"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 4
            }
        }) {
            for (int f = 0; f < CLAY_CURVE_DIFF_FLAG_COUNT; ++f) {
                CLAY(CLAY_IDI("DiffFlag", f), {
                    .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
                }) {}
            }
        }

        if (has_sync_btn) {
            CLAY(CLAY_ID("DiffBtnSync"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(22) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    RECT rc_root = zpc_clay_get_rect(CLAY_ID("DiffRoot"));
    out_layout->rc_enable_row   = zpc_clay_get_rect(CLAY_ID("DiffEnableRow"));
    out_layout->rc_enable_chk   = zpc_clay_get_rect(CLAY_ID("DiffEnableChk"));
    out_layout->rc_enable_badge = zpc_clay_get_rect(CLAY_ID("DiffEnableBadge"));
    out_layout->rc_sub_note     = zpc_clay_get_rect(CLAY_ID("DiffSubNote"));
    out_layout->rc_track_lbl    = zpc_clay_get_rect(CLAY_ID("DiffTrackLbl"));
    out_layout->rc_track_val    = zpc_clay_get_rect(CLAY_ID("DiffTrackVal"));
    out_layout->rc_preset_hdr   = zpc_clay_get_rect(CLAY_ID("DiffPresetHdr"));
    for (int k = 0; k < 4; ++k) {
        out_layout->rc_presets[k] = zpc_clay_get_rect(CLAY_IDI("DiffPresetBtn", k));
    }
    out_layout->rc_sep_attr = zpc_clay_get_rect(CLAY_ID("DiffSepAttr"));
    out_layout->rc_attr_hdr = zpc_clay_get_rect(CLAY_ID("DiffAttrHdr"));
    for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
        out_layout->rc_row_full[i] = zpc_clay_get_rect(CLAY_IDI("DiffRow", i));
        out_layout->rc_row_lbl[i]  = zpc_clay_get_rect(CLAY_IDI("DiffLbl", i));
        out_layout->rc_row_val[i]  = zpc_clay_get_rect(CLAY_IDI("DiffVal", i));
    }
    out_layout->rc_sep_flags = zpc_clay_get_rect(CLAY_ID("DiffSepFlags"));
    out_layout->rc_flags_hdr = zpc_clay_get_rect(CLAY_ID("DiffFlagsHdr"));
    for (int f = 0; f < CLAY_CURVE_DIFF_FLAG_COUNT; ++f) {
        out_layout->rc_flags[f] = zpc_clay_get_rect(CLAY_IDI("DiffFlag", f));
    }
    if (has_sync_btn) {
        out_layout->rc_btn_sync = zpc_clay_get_rect(CLAY_ID("DiffBtnSync"));
    }
    out_layout->content_height = (rc_root.bottom > top_y + 60) ? rc_root.bottom : (top_y + 520);
    return true;
}

/* ========================================================================= */
/* Universal Sharp Vector Chevron / Triangle Renderer                        */
/* ========================================================================= */
void draw_ui_chevron_triangle(HDC hdc, RECT rc, ChevronDirection dir, COLORREF color) {
    int cx = rc.left + (rc.right - rc.left) / 2;
    int cy = rc.top + (rc.bottom - rc.top) / 2;
    POINT pts[3];
    switch (dir) {
        case CHEVRON_DOWN:
            pts[0] = (POINT){ cx - 4, cy - 2 };
            pts[1] = (POINT){ cx + 4, cy - 2 };
            pts[2] = (POINT){ cx,     cy + 3 };
            break;
        case CHEVRON_UP:
            pts[0] = (POINT){ cx - 4, cy + 2 };
            pts[1] = (POINT){ cx + 4, cy + 2 };
            pts[2] = (POINT){ cx,     cy - 3 };
            break;
        case CHEVRON_RIGHT:
            pts[0] = (POINT){ cx - 2, cy - 4 };
            pts[1] = (POINT){ cx - 2, cy + 4 };
            pts[2] = (POINT){ cx + 3, cy     };
            break;
        case CHEVRON_LEFT:
            pts[0] = (POINT){ cx + 2, cy - 4 };
            pts[1] = (POINT){ cx + 2, cy + 4 };
            pts[2] = (POINT){ cx - 3, cy     };
            break;
    }
    HBRUSH br = CreateSolidBrush(color);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
    Polygon(hdc, pts, 3);
    SelectObject(hdc, old_pen);
    SelectObject(hdc, old_br);
    DeleteObject(br);
}
