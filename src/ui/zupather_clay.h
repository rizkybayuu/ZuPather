#ifndef ZUPATHER_CLAY_H
#define ZUPATHER_CLAY_H

#include <windows.h>
#include <stdbool.h>
#include "clay.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Font Identifiers for Clay */
#define CLAY_FONT_PRIMARY_REGULAR  0
#define CLAY_FONT_PRIMARY_BOLD     1
#define CLAY_FONT_TITLE_BOLD       2
#define CLAY_FONT_MONO_REGULAR     3
#define CLAY_FONT_MONO_BOLD        4

/* Theme Color Helpers (converting Win32 COLORREF or RGBA to Clay_Color) */
static inline Clay_Color clay_color_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (Clay_Color) { .r = (float)r, .g = (float)g, .b = (float)b, .a = 255.0f };
}

static inline Clay_Color clay_color_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (Clay_Color) { .r = (float)r, .g = (float)g, .b = (float)b, .a = (float)a };
}

static inline Clay_Color clay_color_from_colorref(COLORREF cr) {
    return (Clay_Color) { .r = (float)GetRValue(cr), .g = (float)GetGValue(cr), .b = (float)GetBValue(cr), .a = 255.0f };
}

/* Custom Element Types for CLAY_RENDER_COMMAND_TYPE_CUSTOM */
#define CLAY_CUSTOM_ICON_WARN    1
#define CLAY_CUSTOM_ICON_INFO    2
#define CLAY_CUSTOM_ICON_ERROR   3
#define CLAY_CUSTOM_ICON_SUCCESS 4
#define CLAY_CUSTOM_PROGRESS_BAR 5

/* Initialization and Lifecycle */
bool zupather_clay_init(void);
void zupather_clay_set_dimensions(int width, int height);
void zupather_clay_set_pointer_state(int mouse_x, int mouse_y, bool is_down);

/* Declarative Modal Dialog Layout (calculated via Clay layout engine) */
typedef struct {
    RECT rc_badge;
    RECT rc_header;
    RECT rc_body;
    RECT rc_chk_session;
    RECT rc_chk_perm;
    RECT rc_btn_primary;
    RECT rc_btn_cancel;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayModalLayout;

bool zupather_clay_layout_modal(
    int width,
    int hdr_h,
    int body_h,
    bool show_checkboxes,
    bool has_cancel,
    int btn_w,
    int btn_h,
    ZupatherClayModalLayout *out_layout
);

/* GDI Rendering Backend */
void zupather_clay_render_gdi(HDC hdc, Clay_RenderCommandArray commands);

/* Text Measurement Callback */
Clay_Dimensions zupather_clay_measure_text(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData);

#ifdef __cplusplus
}
#endif

#endif /* ZUPATHER_CLAY_H */
