#define CLAY_IMPLEMENTATION
#include "clay.h"
#include "zupather_clay.h"
#include "../zupather_state.h"
#include <stdio.h>

/* Static 4 MB buffer for Clay Layout Arena - zero dynamic allocations */
static uint8_t s_clay_arena_memory[4 * 1024 * 1024];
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
