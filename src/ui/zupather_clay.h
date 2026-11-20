#ifndef ZUPATHER_CLAY_H
#define ZUPATHER_CLAY_H

#if defined(_WIN32) && !defined(__APPLE__)
#include <windows.h>
#elif defined(__APPLE__)
#include "../compat/win32_macos_shim.h"
#endif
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

/* Declarative Settings / Preferences Dialog Layout via Clay */
typedef struct {
    /* Header */
    RECT rc_header_title;
    RECT rc_header_sub;

    /* Card 1: Performance & GPU Acceleration */
    RECT rc_card_perf;
    RECT rc_chk_direct_blit;
    RECT rc_desc_direct_blit;
    RECT rc_chk_hud_cache;
    RECT rc_desc_hud_cache;
    RECT rc_chk_smooth_scroll;
    RECT rc_desc_smooth_scroll;

    /* Card 2: Action History */
    RECT rc_card_history;
    RECT rc_lbl_undo_limit;
    RECT rc_btn_undo_dec;
    RECT rc_edit_undo_limit;
    RECT rc_btn_undo_inc;
    RECT rc_unit_undo_limit;
    RECT rc_desc_undo_limit;

    /* Card 3: Workspace & Environment */
    RECT rc_card_workspace;
    RECT rc_lbl_theme;
    RECT rc_combo_theme;
    RECT rc_lbl_auto_update;
    RECT rc_combo_auto_update;
    RECT rc_chk_show_grid;
    RECT rc_chk_use_zuma_assets;
    RECT rc_lbl_zuma_dir;
    RECT rc_txt_zuma_dir;
    RECT rc_btn_change_zuma;

    /* Card 4: Notifications & Safeguards */
    RECT rc_card_safeguards;
    RECT rc_safeguard_label;
    RECT rc_safeguard_combo;
    RECT rc_safeguard_chk_session;
    RECT rc_safeguard_chk_perm;
    RECT rc_safeguard_btn_reset_all;

    /* Bottom Action Buttons */
    RECT rc_btn_reset_defaults;
    RECT rc_btn_cancel;
    RECT rc_btn_save;

    int  dialog_width;
    int  dialog_height;
} ZupatherClaySettingsLayout;

bool zupather_clay_layout_settings(
    int width,
    int top_offset,
    ZupatherClaySettingsLayout *out_layout
);

/* Declarative Update Status Dialog Layout via Clay */
typedef struct {
    RECT rc_badge;
    RECT rc_title;
    RECT rc_msg;
    RECT rc_pbar;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayUpdateStatusLayout;

bool zupather_clay_layout_update_status(
    int width,
    bool has_progress,
    ZupatherClayUpdateStatusLayout *out_layout
);

/* Declarative Map Manager Dialog Layout via Clay */
typedef struct {
    RECT rc_header_title;
    RECT rc_header_sub;
    RECT rc_card_folder;
    RECT rc_folder_label;
    RECT rc_folder_status;
    RECT rc_folder_hint;
    RECT rc_btn_set_folder;
    RECT rc_hdr_zuma;
    RECT rc_list_zuma;
    RECT rc_btn_import;
    RECT rc_hdr_canvas;
    RECT rc_list_canvas;
    RECT rc_btn_export;
    RECT rc_btn_close;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayMapManagerLayout;

bool zupather_clay_layout_map_manager(
    int width,
    int height,
    int top_offset,
    ZupatherClayMapManagerLayout *out_layout
);

/* Declarative About Modal Layout via Clay */
typedef struct {
    RECT rc_icon;
    RECT rc_title;
    RECT rc_subtitle;
    RECT rc_version;
    RECT rc_desc;
    RECT rc_card_info;
    RECT rc_info_row_lbl[8];
    RECT rc_info_row_val[8];
    RECT rc_btn_check_updates;
    RECT rc_btn_buy_coffee;
    RECT rc_btn_github;
    RECT rc_btn_gitlab;
    RECT rc_btn_close;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayAboutLayout;

bool zupather_clay_layout_about(
    int width,
    int top_offset,
    ZupatherClayAboutLayout *out_layout
);

/* Declarative Keyboard Shortcuts Modal Layout via Clay */
typedef struct {
    RECT rc_header;
    RECT rc_title;
    RECT rc_subtitle;
    RECT rc_col_left;
    RECT rc_col_right;
    RECT rc_card[4];
    RECT rc_card_hdr[4];
    RECT rc_card_title[4];
    RECT rc_card_sep[4];
    RECT rc_card_body[4];
    RECT rc_row_bg[4][16];
    RECT rc_row_lbl[4][16];
    RECT rc_row_badge[4][16];
    RECT rc_footer_bar;
    RECT rc_footer_hint;
    RECT rc_btn_close;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayShortcutsLayout;

bool zupather_clay_layout_shortcuts(
    int width,
    int top_offset,
    const int card_row_counts[4],
    const int badge_widths[4][16],
    ZupatherClayShortcutsLayout *out_layout
);

/* Declarative Guide HUD Layout via Clay */
typedef struct {
    RECT rc_panel;
    RECT rc_header;
    RECT rc_title;
    RECT rc_hint;
    RECT rc_chev;
    RECT rc_sep;
    RECT rc_content;
    int  panel_width;
    int  panel_height;
} ZupatherClayGuideLayout;

bool zupather_clay_layout_guide(
    int width,
    int content_h,
    int work_h,
    bool is_collapsed,
    ZupatherClayGuideLayout *out_layout
);

/* Universal Sharp Vector Chevron / Triangle Renderer */
typedef enum {
    CHEVRON_DOWN = 0,
    CHEVRON_UP,
    CHEVRON_RIGHT,
    CHEVRON_LEFT
} ChevronDirection;

void draw_ui_chevron_triangle(HDC hdc, RECT rc, ChevronDirection dir, COLORREF color);

/* GDI Rendering Backend */
void zupather_clay_render_gdi(HDC hdc, Clay_RenderCommandArray commands);

/* Text Measurement Callback */
Clay_Dimensions zupather_clay_measure_text(Clay_StringSlice text, Clay_TextElementConfig *config, void *userData);

#ifdef __cplusplus
}
#endif

#endif /* ZUPATHER_CLAY_H */
