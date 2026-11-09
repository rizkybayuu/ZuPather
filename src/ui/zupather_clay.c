#define CLAY_IMPLEMENTATION
#include "clay.h"
#include "zupather_clay.h"
#include "../zupather_state.h"
#include <stdio.h>

/* Static 8 MB buffer for Clay Layout Arena - zero dynamic allocations */
static uint8_t s_clay_arena_memory[8 * 1024 * 1024];
static bool s_clay_initialized = false;
static HDC s_measure_dc = NULL;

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
    ZupatherClaySettingsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));

    if (width <= 0) width = 528;
    int est_total_h = 750;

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
                CLAY(CLAY_ID("SettingsLblUndoLimit"), { .layout = { .sizing = { CLAY_SIZING_FIXED(154), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsEditUndoLimit"), { .layout = { .sizing = { CLAY_SIZING_FIXED(64), CLAY_SIZING_FIXED(24) } } }) {}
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
                CLAY(CLAY_ID("SettingsComboTheme"), { .layout = { .sizing = { CLAY_SIZING_FIXED(138), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsGapWorkRow1"), { .layout = { .sizing = { CLAY_SIZING_FIXED(14), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsLblAutoUpdate"), { .layout = { .sizing = { CLAY_SIZING_FIXED(88), CLAY_SIZING_FIXED(24) } } }) {}
                CLAY(CLAY_ID("SettingsComboAutoUpdate"), { .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(24) } } }) {}
            }
            CLAY(CLAY_ID("SettingsChkShowGrid"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
            CLAY(CLAY_ID("SettingsChkUseZumaAssets"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(20) } }
            }) {}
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

        /* Card 4: Notifications & Safeguards (100% Symmetrical 10px:10px:10px layout) */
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

    #define GET_RECT(id_literal) ({ \
        Clay_ElementData _d = Clay_GetElementData(CLAY_ID(id_literal)); \
        RECT _r = {0,0,0,0}; \
        if (_d.found) { \
            _r = (RECT){ (int)_d.boundingBox.x, (int)_d.boundingBox.y, (int)(_d.boundingBox.x + _d.boundingBox.width), (int)(_d.boundingBox.y + _d.boundingBox.height) }; \
        } \
        _r; \
    })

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
    out_layout->rc_lbl_zuma_dir = GET_RECT("SettingsLblZumaDir");
    out_layout->rc_txt_zuma_dir = GET_RECT("SettingsTxtZumaDir");
    out_layout->rc_btn_change_zuma = GET_RECT("SettingsBtnChangeZuma");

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
            .padding = { 16, 20, 16, 16 }
        }
    }) {
        CLAY(CLAY_ID("UpdateStatusTopRow"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(40) },
                .childGap = 16
            }
        }) {
            CLAY(CLAY_ID("UpdateStatusBadge"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(32), CLAY_SIZING_FIXED(32) } }
            }) {}
            CLAY(CLAY_ID("UpdateStatusTextCol"), {
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() }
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
            CLAY(CLAY_ID("UpdateStatusPbar"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(18) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_RECT(id_str, def_x, def_y, def_w, def_h) ({ \
        Clay_ElementData d = Clay_GetElementData(CLAY_ID(id_str)); \
        RECT _r; \
        if (d.found) { \
            _r = (RECT){ (int)d.boundingBox.x, (int)d.boundingBox.y, (int)(d.boundingBox.x + d.boundingBox.width), (int)(d.boundingBox.y + d.boundingBox.height) }; \
        } else { \
            _r = (RECT){ (def_x), (def_y), (def_x) + (def_w), (def_y) + (def_h) }; \
        } \
        _r; \
    })

    out_layout->rc_badge = GET_RECT("UpdateStatusBadge", 16, (has_progress ? 16 : 20), 32, 32);
    out_layout->rc_title = GET_RECT("UpdateStatusTitle", 58, (has_progress ? 14 : 18), width - 78, 20);
    out_layout->rc_msg = GET_RECT("UpdateStatusMsg", 58, (has_progress ? 36 : 40), width - 78, 20);
    if (has_progress) {
        out_layout->rc_pbar = GET_RECT("UpdateStatusPbar", 58, 62, width - 78, 18);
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

    #define GET_MM_RECT(id_str) ({ \
        Clay_ElementData d = Clay_GetElementData(CLAY_ID(id_str)); \
        RECT _r = {0}; \
        if (d.found) { \
            _r = (RECT){ (int)d.boundingBox.x, (int)d.boundingBox.y, (int)(d.boundingBox.x + d.boundingBox.width), (int)(d.boundingBox.y + d.boundingBox.height) }; \
        } \
        _r; \
    })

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
    if (width <= 0) width = 520;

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

        /* Bottom Action Buttons: Check for Updates + Coffee + GitHub + Close */
        CLAY(CLAY_ID("AboutBottomButtons"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) },
                .childGap = 8,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("AboutBtnCheckUpdates"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(136), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnBuyCoffee"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(136), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnSpacer"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnGitHub"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(91), CLAY_SIZING_FIXED(30) } }
            }) {}
            CLAY(CLAY_ID("AboutBtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(91), CLAY_SIZING_FIXED(30) } }
            }) {}
        }
    }

    Clay_EndLayout(0);

    #define GET_AB_RECT(id_str) ({ \
        Clay_ElementData d = Clay_GetElementData(CLAY_ID(id_str)); \
        RECT _r = {0}; \
        if (d.found) { \
            _r = (RECT){ (int)d.boundingBox.x, (int)d.boundingBox.y, (int)(d.boundingBox.x + d.boundingBox.width), (int)(d.boundingBox.y + d.boundingBox.height) }; \
        } \
        _r; \
    })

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
    const int card_row_counts[4],
    const int badge_widths[4][16],
    ZupatherClayShortcutsLayout *out_layout
) {
    if (!out_layout) return false;
    memset(out_layout, 0, sizeof(*out_layout));
    if (width <= 0) width = 900;
    if (top_offset < 0) top_offset = 0;

    /* Compute uniform badge width across all cards to eliminate staircase zig-zag */
    float uniform_bw = 120.0f;
    if (badge_widths) {
        for (int c = 0; c < 4; ++c) {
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
            .padding = { 18, 18, (uint16_t)(16 + top_offset), 16 },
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

        /* Body container: 2 Symmetrical Rows (Top Row & Bottom Row) */
        CLAY(CLAY_ID("ShortcutsBody"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                .childGap = 10
            }
        }) {
            /* 1. Top Row: Card 0 (General & Canvas) and Card 2 (Curve Path Mode) */
            CLAY(CLAY_ID("ShortcutsRowTop"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 14
                }
            }) {
                for (int pair_idx = 0; pair_idx < 2; ++pair_idx) {
                    int c = (pair_idx == 0) ? 0 : 2;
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
                                        .childGap = 8,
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

            /* 2. Bottom Row: Card 1 (Viewport & Selection) and Card 3 (Overlays, Elements & Layout) */
            CLAY(CLAY_ID("ShortcutsRowBottom"), {
                .layout = {
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .sizing = { CLAY_SIZING_GROW(), CLAY_SIZING_FIT() },
                    .childGap = 14
                }
            }) {
                for (int pair_idx = 0; pair_idx < 2; ++pair_idx) {
                    int c = (pair_idx == 0) ? 1 : 3;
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
                                        .childGap = 8,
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
    #define GET_SC_RECT(id) ({ \
        Clay_ElementData d = Clay_GetElementData(id); \
        RECT _r = {0}; \
        if (d.found) { \
            _r = (RECT){ (int)d.boundingBox.x, (int)d.boundingBox.y, (int)(d.boundingBox.x + d.boundingBox.width), (int)(d.boundingBox.y + d.boundingBox.height) }; \
        } \
        _r; \
    })

    out_layout->rc_header = GET_SC_RECT(CLAY_ID("ShortcutsHeader"));
    out_layout->rc_title = GET_SC_RECT(CLAY_ID("ShortcutsTitle"));
    out_layout->rc_subtitle = GET_SC_RECT(CLAY_ID("ShortcutsSubtitle"));

    for (int c = 0; c < 4; ++c) {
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
    out_layout->dialog_height = out_layout->rc_footer_bar.bottom + 16;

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
