#ifndef ZUPATHER_CLAY_H
#define ZUPATHER_CLAY_H

#if defined(_WIN32) && !defined(__APPLE__)
#include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
#include "compat/common/win32_posix_shim.h"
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
    RECT rc_lbl_link_mode;
    RECT rc_combo_link_mode;
    RECT rc_lbl_zl_mod;
    RECT rc_combo_zl_mod;
    RECT rc_txt_zl_info;

    /* Card 4: Views & Layer Visibility */
    RECT rc_card_views;
    RECT rc_chk_show_curve;
    RECT rc_chk_show_skull;
    RECT rc_chk_show_frog;
    RECT rc_chk_show_coin;
    RECT rc_chk_show_cutout;
    RECT rc_chk_show_sprite;
    RECT rc_chk_show_bgalpha;
    RECT rc_chk_rolling_balls;
    RECT rc_chk_3d_balls;
    RECT rc_chk_colorblind;
    RECT rc_chk_animate_media;

    /* Card 5: Notifications & Safeguards */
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

    int  cards_total_height;
    int  dialog_width;
    int  dialog_height;
} ZupatherClaySettingsLayout;

bool zupather_clay_layout_settings(
    int width,
    int top_offset,
    bool zulauncher_detected,
    bool is_zl_mode,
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
    RECT rc_card[6];
    RECT rc_card_hdr[6];
    RECT rc_card_title[6];
    RECT rc_card_sep[6];
    RECT rc_card_body[6];
    RECT rc_row_bg[6][16];
    RECT rc_row_lbl[6][16];
    RECT rc_row_badge[6][16];
    RECT rc_footer_bar;
    RECT rc_footer_hint;
    RECT rc_btn_close;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayShortcutsLayout;

bool zupather_clay_layout_shortcuts(
    int width,
    int top_offset,
    const int card_row_counts[6],
    const int badge_widths[6][16],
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

/* Declarative Overlay Tools HUD Layout via Clay */
#define CLAY_OV_MAX_VAR_ROWS 64

typedef struct {
    RECT rc_header;
    RECT rc_title;
    RECT rc_hint;
    RECT rc_chev;
    RECT rc_views_hdr;
    RECT rc_view_cutout;
    RECT rc_view_sprite;
    RECT rc_view_bgalpha;
    RECT rc_view_animate_media;
    RECT rc_var_toggle_btn;
    int  variant_row_count;
    RECT rc_var_rows[CLAY_OV_MAX_VAR_ROWS];
    RECT rc_views_sep;
    RECT rc_btn_bgalpha;
    RECT rc_btn_sprite;
    RECT rc_btn_cutout;
    RECT rc_btn_replace_img;
    RECT rc_btn_variable;
    RECT rc_prio_lbl;
    RECT rc_prio_edit;
    RECT rc_vx_lbl;
    RECT rc_vx_box;
    RECT rc_vy_lbl;
    RECT rc_vy_box;
    RECT rc_blend_lbl;
    RECT rc_blend_btn;
    RECT rc_opacity_lbl;
    RECT rc_opacity_slider;
    RECT rc_opacity_val;
    RECT rc_var_lbl;
    RECT rc_var_btn;
    int  content_height;
    int  panel_width;
    int  panel_height;
} ZupatherClayOverlayToolsLayout;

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
);

/* Declarative Curve Tools: ZR Path Difficulty Submode Layout via Clay */
#define CLAY_CURVE_DIFF_ROW_COUNT  14
#define CLAY_CURVE_DIFF_FLAG_COUNT 3

typedef struct {
    RECT rc_enable_row;
    RECT rc_enable_chk;
    RECT rc_enable_badge;
    RECT rc_sub_note;
    RECT rc_track_lbl;
    RECT rc_track_val;
    RECT rc_preset_hdr;
    RECT rc_presets[4];
    RECT rc_sep_attr;
    RECT rc_attr_hdr;
    RECT rc_row_full[CLAY_CURVE_DIFF_ROW_COUNT];
    RECT rc_row_lbl[CLAY_CURVE_DIFF_ROW_COUNT];
    RECT rc_row_val[CLAY_CURVE_DIFF_ROW_COUNT];
    RECT rc_sep_flags;
    RECT rc_flags_hdr;
    RECT rc_flags[CLAY_CURVE_DIFF_FLAG_COUNT];
    RECT rc_btn_sync;
    int  content_height;
} ZupatherClayCurveDiffLayout;

bool zupather_clay_layout_curve_diff(
    int width,
    int top_y,
    int sub_note_h,
    bool has_sync_btn,
    ZupatherClayCurveDiffLayout *out_layout
);

/* Declarative New Canvas Modal Layout via Clay */
typedef struct {
    RECT rc_title;
    RECT rc_subtitle;
    RECT rc_lbl_name;
    RECT rc_edit_name;
    RECT rc_lbl_title;
    RECT rc_edit_title;
    RECT rc_lbl_dim;
    RECT rc_edit_w;
    RECT rc_lbl_x;
    RECT rc_edit_h;
    RECT rc_lbl_img;
    RECT rc_edit_img;
    RECT rc_btn_browse;
    RECT rc_btn_clear;
    RECT rc_btn_create;
    RECT rc_btn_cancel;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayNewCanvasLayout;

bool zupather_clay_layout_new_canvas(
    int width,
    ZupatherClayNewCanvasLayout *out_layout
);

/* Declarative Open Canvas Modal Layout via Clay */
typedef struct {
    RECT rc_title;
    RECT rc_subtitle;
    RECT rc_lbl_list;
    RECT rc_list;
    RECT rc_lbl_details;
    RECT rc_card;
    RECT rc_btn_select;
    RECT rc_btn_rename;
    RECT rc_btn_delete;
    RECT rc_btn_refresh;
    RECT rc_btn_cancel;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayOpenCanvasLayout;

bool zupather_clay_layout_open_canvas(
    int width,
    int height,
    ZupatherClayOpenCanvasLayout *out_layout
);

/* Declarative Save / Open Progress Modal Layout via Clay */
typedef struct {
    RECT rc_title;
    RECT rc_status;
    RECT rc_bar;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayProgressLayout;

bool zupather_clay_layout_progress_modal(
    int width,
    ZupatherClayProgressLayout *out_layout
);

/* Declarative Manage Level Variants Modal Layout via Clay */
typedef struct {
    RECT rc_hdr;
    RECT rc_sub;
    RECT rc_list;
    RECT rc_lbl_id;
    RECT rc_edit_id;
    RECT rc_lbl_disp;
    RECT rc_edit_disp;
    RECT rc_lbl_leveldisp;
    RECT rc_edit_leveldisp;
    RECT rc_btn_add;
    RECT rc_btn_del;
    RECT rc_btn_close;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayManageVariantsLayout;

bool zupather_clay_layout_manage_variants(
    int width,
    ZupatherClayManageVariantsLayout *out_layout
);

/* Declarative Confirm / Multi-Choice Modal Layout via Clay */
typedef struct {
    RECT rc_badge;
    RECT rc_header;
    RECT rc_body;
    RECT rc_chk_session;
    RECT rc_chk_perm;
    RECT rc_btn1;
    RECT rc_btn2;
    RECT rc_btn3;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayConfirmLayout;

bool zupather_clay_layout_confirm(
    int width,
    int hdr_h,
    int body_h,
    bool show_checkboxes,
    bool has_btn3,
    int btn_w,
    int btn_h,
    ZupatherClayConfirmLayout *out_layout
);

/* Declarative Save Canvas Modal Layout via Clay */
typedef struct {
    RECT rc_title;
    RECT rc_ram;
    RECT rc_subtitle;
    RECT rc_strip;
    RECT rc_detail;
    RECT rc_lbl_name;
    RECT rc_edit_name;
    RECT rc_lbl_title;
    RECT rc_edit_title;
    RECT rc_dim;
    RECT rc_lbl_opt;
    RECT rc_chk_orig;
    RECT rc_lbl_orig_ext;
    RECT rc_combo_fmt;
    RECT rc_lbl_diff;
    RECT rc_combo_diff;
    RECT rc_lbl_prog;
    RECT rc_lbl_prog_val;
    RECT rc_btn_save;
    RECT rc_btn_cancel;
    int  dialog_width;
    int  dialog_height;
} ZupatherClaySaveCanvasLayout;

bool zupather_clay_layout_save_canvas(
    int width,
    ZupatherClaySaveCanvasLayout *out_layout
);

/* Declarative Rename Modal Layout via Clay (Canvas, Zuma Map, Rename & Export) */
typedef struct {
    RECT rc_title;
    RECT rc_subtitle;
    RECT rc_cur_id_lbl;
    RECT rc_cur_id_val;
    RECT rc_lbl1;
    RECT rc_edit1;
    RECT rc_lbl2;
    RECT rc_edit2;
    RECT rc_note;
    RECT rc_btn_ok;
    RECT rc_btn_cancel;
    int  dialog_width;
    int  dialog_height;
} ZupatherClayRenameLayout;

bool zupather_clay_layout_rename_dialog(
    int width,
    bool has_cur_id_row,
    bool has_second_field,
    bool has_note,
    int ok_btn_w,
    int cancel_btn_w,
    int btn_h,
    ZupatherClayRenameLayout *out_layout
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
