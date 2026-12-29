#include "zupather_state.h"
#include "zupather_error_report.h"
#include "dialog_modals.h"
#include "svg_path.h"
#include "undo_redo.h"
#if !defined(_WIN32)
#include <sys/stat.h>
#endif

/* Global State Variable Definitions */
/* Font Handles */
HFONT g_font_primary_regular = NULL;
HFONT g_font_primary_bold    = NULL;
HFONT g_font_title_bold      = NULL;
HFONT g_font_mono_regular    = NULL;
HFONT g_font_mono_bold       = NULL;


const ThemeColors g_theme_light = {
    .workspace_bg           = RGB(142, 146, 155), /* Neutral gray workspace */
    .canvas_bg              = RGB(255, 255, 255), /* Pure white canvas sheet */
    .canvas_border          = RGB(40, 44, 52),    /* Crisp outline */
    .canvas_grid_major      = RGB(216, 222, 232),
    .canvas_grid_minor      = RGB(236, 240, 246),
    .workspace_grid_major   = RGB(156, 160, 170),
    .workspace_grid_minor   = RGB(149, 153, 162),
    .canvas_crosshair       = RGB(180, 185, 195),
    .bar_bg                 = RGB(238, 240, 244),
    .bar_border             = RGB(180, 185, 195),
    .btn_bg                 = RGB(255, 255, 255),
    .btn_bg_pressed         = RGB(218, 222, 230),
    .btn_border             = RGB(175, 182, 194),
    .btn_text               = RGB(32, 36, 44),
    .text_primary           = RGB(32, 36, 44),
    .text_secondary         = RGB(85, 92, 105),
    .text_accent_blue       = RGB(24, 90, 175),
    .text_accent_green      = RGB(22, 125, 50),
    .text_accent_red        = RGB(185, 45, 40),
    .text_dim               = RGB(115, 122, 135)
};

const ThemeColors g_theme_dark = {
    .workspace_bg           = RGB(28, 31, 37),    /* Neutral charcoal workspace */
    .canvas_bg              = RGB(42, 46, 54),    /* Dark slate canvas sheet */
    .canvas_border          = RGB(90, 96, 110),   /* Neutral border */
    .canvas_grid_major      = RGB(60, 66, 78),
    .canvas_grid_minor      = RGB(50, 55, 65),
    .workspace_grid_major   = RGB(40, 44, 54),
    .workspace_grid_minor   = RGB(34, 37, 45),
    .canvas_crosshair       = RGB(92, 100, 116),
    .bar_bg                 = RGB(22, 24, 28),
    .bar_border             = RGB(44, 48, 56),
    .btn_bg                 = RGB(36, 40, 48),
    .btn_bg_pressed         = RGB(20, 22, 27),
    .btn_border             = RGB(62, 69, 82),
    .btn_text               = RGB(222, 226, 235),
    .text_primary           = RGB(222, 226, 235),
    .text_secondary         = RGB(160, 168, 182),
    .text_accent_blue       = RGB(97, 175, 239),
    .text_accent_green      = RGB(152, 195, 121),
    .text_accent_red        = RGB(224, 108, 117),
    .text_dim               = RGB(110, 118, 132)
};

/* Active Application State */
AppThemePreference g_theme_preference = THEME_PREF_SYSTEM;
AppTheme g_current_theme = THEME_LIGHT;
AutoUpdateMode g_auto_update_mode = AUTO_UPDATE_ASK; /* Default: Always Ask */

/* Main Window Placement Persistence ([Window] in canvas/zupathconf.inf) */
bool g_win_placement_loaded = false;
int  g_win_normal_x = 0;
int  g_win_normal_y = 0;
int  g_win_normal_w = 980;
int  g_win_normal_h = 720;
bool g_win_maximized = false;

/* Canvas State (Initial launch has NO canvas) */
bool        g_has_canvas       = false;
volatile LONG g_bg_canvas_io_busy = 0;
char        g_canvas_name[128]  = "";
char        g_canvas_title[128] = "";
int         g_canvas_w          = DEFAULT_CANVAS_WIDTH;
int         g_canvas_h         = DEFAULT_CANVAS_HEIGHT;
bool        g_in_canvas_edit_sync = false;
CanvasDragSnapshot g_canvas_drag_snap;
bool        g_has_frog         = false;
int         g_frog_gx          = DEFAULT_CANVAS_WIDTH / 2;
int         g_frog_gy          = DEFAULT_CANVAS_HEIGHT / 2;
float       g_frog_fx          = (float)(DEFAULT_CANVAS_WIDTH / 2);
float       g_frog_fy          = (float)(DEFAULT_CANVAS_HEIGHT / 2);
int         g_frog_sync_gx     = DEFAULT_CANVAS_WIDTH / 2;
int         g_frog_sync_gy     = DEFAULT_CANVAS_HEIGHT / 2;
bool        g_frog_has_subpixel = false;
bool        g_placing_frog     = false;
bool        g_frog_hovered     = false;
bool        g_frog_selected    = false;
int         g_mouse_screen_x   = -1000;
int         g_mouse_screen_y   = -1000;
CanvasImage g_frog_img;
bool        g_has_frog_img     = false;
CanvasImage g_canvas_img;
bool        g_has_bg_image     = false;

TreasurePoint g_treasure_points[MAX_TREASURE_POINTS];
int           g_treasure_point_count = 0;
bool          g_placing_coin         = false;
bool          g_picked_up_coin       = false;
int           g_hovered_coin_idx     = -1;
CanvasImage   g_coin_img;
bool          g_has_coin_img         = false;
int           g_coin_rows            = 1;
int           g_coin_cols            = 1;

/* BackgroundAlpha elements state */
LevelBackgroundAlpha g_bg_alphas[MAX_BG_ALPHAS];
int           g_bg_alpha_count          = 0;
bool          g_placing_bgalpha         = false;
bool          g_picked_up_bgalpha       = false;
bool          g_placing_bgalpha_vector  = false;
int           g_hovered_bgalpha_idx     = -1;
int           g_selected_bgalpha_idx    = 0;
int           g_editing_bgalpha_idx     = -1;
int           g_bgalpha_anchor_x        = 0;
int           g_bgalpha_anchor_y        = 0;
int           g_bgalpha_pending_vx      = 0;
int           g_bgalpha_pending_vy      = 0;
CanvasImage   g_default_bgalpha_img;
bool          g_has_default_bgalpha_img = false;
HBITMAP       g_default_bgalpha_mask_light = NULL;
HDC           g_default_bgalpha_hdc_light  = NULL;
HBITMAP       g_default_bgalpha_mask_dark  = NULL;
HDC           g_default_bgalpha_hdc_dark   = NULL;
CanvasImage   g_pending_bgalpha_img;
bool          g_has_pending_bgalpha_img = false;
char          g_pending_bgalpha_filepath[MAX_PATH] = "";

/* Cutouts elements state */
LevelCutout   g_cutouts[MAX_CUTOUTS];
int           g_cutout_count            = 0;
bool          g_placing_cutout          = false;
bool          g_picked_up_cutout        = false;
int           g_hovered_cutout_idx      = -1;
int           g_selected_cutout_idx     = 0;
int           g_pending_cutout_pri      = 1;
CanvasImage   g_default_cutout_img;
bool          g_has_default_cutout_img  = false;
HBITMAP       g_default_cutout_mask_light = NULL;
HDC           g_default_cutout_hdc_light  = NULL;
HBITMAP       g_default_cutout_mask_dark  = NULL;
HDC           g_default_cutout_hdc_dark   = NULL;

/* Pending custom Cutout being placed */
CanvasImage   g_pending_cutout_img;
bool          g_has_pending_cutout_img    = false;
char          g_pending_cutout_filepath[MAX_PATH] = "";
int           g_pending_cutout_blend_mode = 0;
int           g_pending_cutout_xml_order  = -1;
HBITMAP       g_pending_cutout_mask_light = NULL;
HDC           g_pending_cutout_hdc_light  = NULL;
HBITMAP       g_pending_cutout_mask_dark  = NULL;
HDC           g_pending_cutout_hdc_dark   = NULL;

/* Sprites elements state */
LevelSprite   g_sprites[MAX_SPRITES];
int           g_sprite_count            = 0;
bool          g_placing_sprite          = false;
bool          g_picked_up_sprite        = false;
int           g_hovered_sprite_idx      = -1;
int           g_selected_sprite_idx     = 0;
int           g_pending_sprite_pri      = 1;
int           g_pending_sprite_blend_mode = 0;
float         g_pending_sprite_opacity    = 1.0f;
int           g_pending_sprite_xml_order  = -1;
CanvasImage   g_default_sprite_img;
bool          g_has_default_sprite_img  = false;

/* Pending custom Sprite being placed */
CanvasImage   g_pending_sprite_img;
bool          g_has_pending_sprite_img    = false;
char          g_pending_sprite_filepath[MAX_PATH] = "";
char          g_pending_cutout_when[128]  = "";
char          g_pending_sprite_when[128]  = "";
char          g_pending_bgalpha_when[128] = "";
char          g_pending_coin_when[128]    = "";

/* Level Variant Metadata & Preview Filter (ZuCompleluxe v0.8.3+ ExtraVar / ExtraSkin) */
LevelVariantDef   g_level_variants[MAX_LEVEL_VARIANTS];
int               g_level_variant_count       = 0;
LevelExtraVarRule g_extravar_rules[MAX_EXTRAVAR_RULES];
int               g_extravar_rule_count       = 0;
char              g_hidden_preview_vars[MAX_LEVEL_VARIANTS * 2][64];
int               g_hidden_preview_var_count  = 0;
char              g_active_edit_variant[64]   = "";
CanvasImage       g_variant_bg_override_img;
bool              g_has_variant_bg_override   = false;
char              g_variant_bg_override_stem[128] = "";
char              g_active_skin_curve_name[64] = "";
bool              g_active_skin_curve_dirty   = false;

/* Canvas Mode State */
bool          g_mode_canvas             = false;
CanvasFitMode g_canvas_fit_mode         = CANVAS_FIT_ORIGINAL;
CanvasAlignment g_canvas_alignment      = CANVAS_ALIGN_TOP_LEFT;
bool          g_hud_canvas_collapsed    = false;
bool          g_hud_canvas_guide_collapsed = false;
bool          g_cv_affect_element       = false;
bool          g_cv_affect_curve         = false;
bool          g_cv_affect_overlay       = false;

/* Preview Mode & Level Preview Simulation State */
bool          g_hud_preview_guide_collapsed = false;
bool          g_hud_preview_info_collapsed  = false;
bool          g_level_preview_active        = false;
bool          g_level_preview_stored_state  = false;
float         g_preview_anim_distance       = 0.0f;
float         g_preview_ball_speed          = 1.0f;
DWORD         g_preview_elapsed_ms          = 0;
DWORD         g_coin_anim_elapsed_ms        = 0;
bool          g_in_preview_ball_speed_update = false;
MapAttrHoverItem g_hud_map_attr_hover       = MAP_ATTR_HOVER_NONE;
int           g_hud_map_attr_hover_y        = 0;
HudHoverTooltip g_hud_tool_tooltip          = { 0 };

/* Overlay Mode Toolbar & Canvas State */
bool          g_mode_element            = false; /* Element Mode (Frog & Coins) */
bool          g_mode_overlay            = false;
int           g_overlay_current_prio    = 1; /* Default 1, min 0, max 99 */
HWND          g_btn_overlay             = NULL;
char          g_canvas_folder[MAX_PATH] = "";

/* Element HUDs State */
bool          g_hud_element_collapsed       = false; /* Top-Right Element Tools HUD (F2) */
bool          g_hud_element_guide_collapsed = false; /* Top-Left Element Guide HUD (F1) */

/* Overlay HUDs State */
bool          g_hud_overlay_collapsed       = false; /* Top-Right Tools HUD (F2) */
bool          g_hud_overlay_guide_collapsed = false; /* Top-Left Guide HUD (F1) */
int           g_overlay_active_tab          = 0; /* 0 = Cutout, 1 = Sprite, 2 = BgAlpha */
bool          g_adjusting_overlay_priority  = false;
int           g_editing_prio_type           = 0; /* 0 = Cutout, 1 = Sprite */
int           g_editing_prio_idx            = -1;
int           g_orig_overlay_priority       = 0;
int           g_pending_overlay_priority    = 0;

BezierPath   g_paths[MAX_PATHS];
int          g_path_count           = 0;
int          g_active_path_idx      = -1;
int          g_active_node_idx      = -1;
bool         g_mode_curve           = false;

CurveSubMode g_curve_submode           = CURVE_SUBMODE_DRAW;
bool         g_hud_mode_collapsed      = false;
bool         g_hud_shortcuts_collapsed = false;

/* Variable / Attribute Mode Attributes & Dragging State */
bool         g_var_write_tunnel        = true;
uint8_t      g_var_tunnel_val          = 0; /* Default 0 (false / hittable) */
bool         g_var_write_prio          = true;
uint8_t      g_var_prio_val            = 0; /* Default 0 (surface / baseline) */
bool         g_var_write_clamp         = true;
float        g_var_clamp_val           = 0.0f; /* Default 0.0 (32px standard Zuma spacing) */
bool         g_var_dragging            = false;
double       g_var_drag_s_start        = 0.0;
double       g_var_drag_s_cur          = 0.0;
bool         g_var_hover_active        = false;
double       g_var_hover_s             = 0.0;
float        g_var_hover_x             = 0.0f;
float        g_var_hover_y             = 0.0f;
uint8_t      g_var_hover_tun           = 0;
uint8_t      g_var_hover_prio          = 1;
float        g_var_hover_clamp         = 0.0f;
bool         g_is_dragging_clamp_slider= false;

ZrCurveParams g_zr_staging_params;
bool          g_zr_staging_enabled = false;

static void ensure_zr_staging_initialized(void) {
    static bool s_inited = false;
    if (!s_inited) {
        zr_curve_params_init_defaults(&g_zr_staging_params);
        s_inited = true;
    }
}

ZrCurveParams *get_active_zr_params(bool **out_has_flag, int *out_path_idx) {
    ensure_zr_staging_initialized();
    if (g_path_count > 0) {
        int idx = (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) ? g_active_path_idx : 0;
        if (out_has_flag) *out_has_flag = &g_paths[idx].has_zr_params;
        if (out_path_idx) *out_path_idx = idx;
        return &g_paths[idx].zr_params;
    }
    if (out_has_flag) *out_has_flag = &g_zr_staging_enabled;
    if (out_path_idx) *out_path_idx = -1;
    return &g_zr_staging_params;
}

void toggle_zr_diff_enabled_active(void) {
    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return;
    undo_ensure_baseline();
    *has_flag = !(*has_flag);
    if (pidx >= 0 && pidx < g_path_count) {
        g_paths[pidx].skullrot = (*has_flag) ? (int)zr_skull_rot_to_zp(p->skull_rotation) : -1;
        undo_snapshot_capture("Toggle ZR Path Difficulty");
    }
}

void toggle_zr_skull_rot_fixed_active(void) {
    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return;
    undo_ensure_baseline();
    *has_flag = true;
    if (p->skull_rotation < 0) {
        p->skull_rotation = (p->last_skull_rotation >= 0 && p->last_skull_rotation < 360)
                          ? p->last_skull_rotation
                          : 180;
    } else {
        p->last_skull_rotation = ((p->skull_rotation % 360) + 360) % 360;
        p->skull_rotation = -1;
    }
    if (pidx >= 0 && pidx < g_path_count) {
        g_paths[pidx].skullrot = (int)zr_skull_rot_to_zp(p->skull_rotation);
        undo_snapshot_capture("Toggle ZR Skull Angle Auto/Fixed");
    }
}

void apply_zr_diff_preset_active(ZrDiffPreset preset) {
    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return;
    undo_ensure_baseline();
    *has_flag = true;
    zr_curve_params_apply_preset(p, preset);
    if (pidx >= 0 && pidx < g_path_count) {
        g_paths[pidx].skullrot = (int)zr_skull_rot_to_zp(p->skull_rotation);
        undo_snapshot_capture("Apply ZR Difficulty Preset");
    }
}

void step_zr_diff_field(int field_idx, int dir, bool shift_held) {
    if (dir == 0) return;
    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return;
    undo_ensure_baseline();
    *has_flag = true;
    bool ctrl_held = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    int s = (dir > 0) ? 1 : -1;
    switch (field_idx) {
        case 0: { /* Ball Speed */
            float step = ctrl_held ? 1.00f : (shift_held ? 0.25f : 0.05f);
            float v = roundf((p->speed + s * step) * 100.0f) / 100.0f;
            if (v < 0.01f) v = 0.01f;
            if (v > 999.00f) v = 999.00f;
            p->speed = v;
            break;
        }
        case 1: { /* Ball Colors (ZumasRevenge.exe CurveMgr+0x15c is fixed int[6], main.pak has 6 colors) */
            int v = p->num_colors + s;
            if (v < 1) v = 1;
            if (v > 6) v = 6;
            p->num_colors = v;
            break;
        }
        case 2: { /* Zuma Score */
            int step = ctrl_held ? 2500 : (shift_held ? 500 : 100);
            int v = p->score_target + s * step;
            if (v < 0) v = 0;
            if (v > 9999999) v = 9999999;
            p->score_target = v;
            break;
        }
        case 3: { /* Color Repeat % */
            int step = ctrl_held ? 25 : (shift_held ? 10 : 2);
            int v = p->ball_repeat + s * step;
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            p->ball_repeat = v;
            break;
        }
        case 4: { /* Max Single */
            int step = ctrl_held ? 25 : (shift_held ? 5 : 1);
            int v = p->max_single + s * step;
            if (v < 0) v = 0;
            if (v > 9999) v = 9999;
            p->max_single = v;
            break;
        }
        case 5: { /* Max Clump */
            int step = ctrl_held ? 25 : (shift_held ? 5 : 1);
            int v = p->max_clump_size + s * step;
            if (v < 1) v = 1;
            if (v > 9999) v = 9999;
            p->max_clump_size = v;
            break;
        }
        case 6: { /* Start Fill % */
            int step = ctrl_held ? 25 : (shift_held ? 10 : 5);
            int v = p->start_distance + s * step;
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            p->start_distance = v;
            break;
        }
        case 7: { /* Danger Dist */
            int step = ctrl_held ? 500 : (shift_held ? 100 : 20);
            int v = p->danger_distance + s * step;
            if (v < -9999) v = -9999;
            if (v > 99999) v = 99999;
            p->danger_distance = v;
            break;
        }
        case 8: { /* Zuma Back */
            int step = ctrl_held ? 1000 : (shift_held ? 200 : 50);
            int v = p->zuma_back + s * step;
            if (v < 0) v = 0;
            if (v > 99999) v = 99999;
            p->zuma_back = v;
            break;
        }
        case 9: { /* Zuma Slow */
            int step = ctrl_held ? 1000 : (shift_held ? 200 : 50);
            int v = p->zuma_slow + s * step;
            if (v < 0) v = 0;
            if (v > 999999) v = 999999;
            p->zuma_slow = v;
            break;
        }
        case 10: { /* Slow Factor */
            float step = ctrl_held ? 5.00f : (shift_held ? 1.00f : 0.25f);
            float v = roundf((p->slow_factor + s * step) * 100.0f) / 100.0f;
            if (v < 0.05f) v = 0.05f;
            if (v > 999.00f) v = 999.00f;
            p->slow_factor = v;
            break;
        }
        case 11: { /* Global Powerup Freq */
            int step = ctrl_held ? 1000 : (shift_held ? 250 : 50);
            int v = p->global_powerup_freq + s * step;
            if (v < 0) v = 0;
            if (v > 999999) v = 999999;
            p->global_powerup_freq = v;
            break;
        }
        case 12: { /* Powerup Tier */
            int cur_tier = zr_curve_params_get_powerup_tier(p);
            int tier = (cur_tier < 0) ? ((s > 0) ? 1 : 0) : (cur_tier + s);
            if (tier < 0) tier = 0;
            if (tier > 3) tier = 3;
            zr_curve_params_set_powerup_tier(p, tier);
            break;
        }
        case 13: { /* Skull Angle (Fixed 0..359 ZR deg; Auto -1 is toggled via checkbox) */
            int step = ctrl_held ? 45 : (shift_held ? 15 : 1);
            int base = (p->skull_rotation < 0)
                     ? ((p->last_skull_rotation >= 0 && p->last_skull_rotation < 360) ? p->last_skull_rotation : 180)
                     : p->skull_rotation;
            int v = ((base + s * step) % 360 + 360) % 360;
            p->skull_rotation = v;
            p->last_skull_rotation = v;
            break;
        }
        default:
            break;
    }
    if (pidx >= 0 && pidx < g_path_count) {
        g_paths[pidx].skullrot = (int)zr_skull_rot_to_zp(p->skull_rotation);
        undo_snapshot_capture("Edit ZR Path Difficulty");
    }
}

void toggle_zr_diff_flag_active(int flag_idx) {
    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return;
    undo_ensure_baseline();
    *has_flag = true;
    p->draw_curve = 1;
    p->draw_tunnels = 1;
    switch (flag_idx) {
        case 0: p->destroy_all = p->destroy_all ? 0 : 1; break; /* Checked = Auto-Destroy (0) */
        case 1: p->draw_pit    = p->draw_pit    ? 0 : 1; break; /* Checked = Hide Skull Pit (0) */
        case 2: p->die_at_end  = p->die_at_end  ? 0 : 1; break; /* Checked = Invincible (0) */
        default: break;
    }
    if (pidx >= 0) {
        undo_snapshot_capture("Toggle ZR Difficulty Flag");
    }
}

void sync_zr_diff_to_all_paths(void) {
    if (g_path_count <= 1) return;
    bool *src_has = NULL;
    int src_idx = -1;
    const ZrCurveParams *src = get_active_zr_params(&src_has, &src_idx);
    if (!src) return;
    undo_ensure_baseline();
    if (src_has) *src_has = true;
    for (int i = 0; i < g_path_count; ++i) {
        int32_t rot = g_paths[i].zr_params.skull_rotation;
        int32_t last_rot = g_paths[i].zr_params.last_skull_rotation;
        g_paths[i].zr_params = *src;
        g_paths[i].zr_params.skull_rotation = rot;
        g_paths[i].zr_params.last_skull_rotation = last_rot;
        g_paths[i].has_zr_params = true;
        g_paths[i].skullrot = (int)zr_skull_rot_to_zp(rot);
    }
    undo_snapshot_capture("Sync ZR Difficulty to All Curves");
}

void format_zr_diff_field_value(const ZrCurveParams *zr, int field_idx, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!zr) return;
    static const char *pow_names[4] = { "Off", "Basic 4", "Std 7", "Heroic 7" };
    switch (field_idx) {
        case 0:  snprintf(out, out_sz, "%.2f", zr->speed); break;
        case 1:  snprintf(out, out_sz, "%d", (int)zr->num_colors); break;
        case 2:  snprintf(out, out_sz, "%d", (int)zr->score_target); break;
        case 3:  snprintf(out, out_sz, "%d", (int)zr->ball_repeat); break;
        case 4:  snprintf(out, out_sz, "%d", (int)zr->max_single); break;
        case 5:  snprintf(out, out_sz, "%d", (int)zr->max_clump_size); break;
        case 6:  snprintf(out, out_sz, "%d", (int)zr->start_distance); break;
        case 7:  snprintf(out, out_sz, "%d", (int)zr->danger_distance); break;
        case 8:  snprintf(out, out_sz, "%d", (int)zr->zuma_back); break;
        case 9:  snprintf(out, out_sz, "%d", (int)zr->zuma_slow); break;
        case 10: snprintf(out, out_sz, "%.2f", zr->slow_factor); break;
        case 11: snprintf(out, out_sz, "%d", (int)zr->global_powerup_freq); break;
        case 12: {
            int t = zr_curve_params_get_powerup_tier(zr);
            snprintf(out, out_sz, "%s", (t >= 0 && t <= 3) ? pow_names[t] : "Custom");
            break;
        }
        case 13:
            if (zr->skull_rotation < 0) snprintf(out, out_sz, "Auto");
            else snprintf(out, out_sz, "%d", (int)zr->skull_rotation);
            break;
        default:
            break;
    }
}

bool set_zr_diff_field_from_text(int field_idx, const char *text, bool capture_undo) {
    if (!text || field_idx == 12 || field_idx < 0 || field_idx > 13) return false;
    while (*text == ' ' || *text == '\t') text++;
    if (*text == '\0') return false;
    if ((text[0] == '-' || text[0] == '+' || text[0] == '.') && text[1] == '\0') return false;
    if (text[0] == '-' && text[1] == '.' && text[2] == '\0') return false;

    bool is_float = (field_idx == 0 || field_idx == 10);
    double fval = 0.0;
    long ival = 0;
    if (is_float) {
        char buf[64];
        size_t n = 0;
        while (text[n] && n + 1 < sizeof(buf)) {
            buf[n] = (text[n] == ',') ? '.' : text[n];
            n++;
        }
        buf[n] = '\0';
        char *endp = NULL;
        fval = strtod(buf, &endp);
        if (endp == buf || !isfinite(fval)) return false;
        while (*endp == ' ' || *endp == '\t') endp++;
        if (*endp != '\0') return false;
    } else {
        char *endp = NULL;
        ival = strtol(text, &endp, 10);
        if (endp == text) return false;
        while (*endp == ' ' || *endp == '\t') endp++;
        if (*endp != '\0') return false;
    }

    bool *has_flag = NULL;
    int pidx = -1;
    ZrCurveParams *p = get_active_zr_params(&has_flag, &pidx);
    if (!p || !has_flag) return false;
    undo_ensure_baseline();
    *has_flag = true;

    switch (field_idx) {
        case 0: {
            float v = (float)fval;
            if (v < 0.01f) v = 0.01f;
            if (v > 999.00f) v = 999.00f;
            p->speed = v;
            break;
        }
        case 1:  p->num_colors = (int32_t)(ival < 1 ? 1 : (ival > 6 ? 6 : ival)); break;
        case 2:  p->score_target = (int32_t)(ival < 0 ? 0 : (ival > 9999999 ? 9999999 : ival)); break;
        case 3:  p->ball_repeat = (int32_t)(ival < 0 ? 0 : (ival > 100 ? 100 : ival)); break;
        case 4:  p->max_single = (int32_t)(ival < 0 ? 0 : (ival > 9999 ? 9999 : ival)); break;
        case 5:  p->max_clump_size = (int32_t)(ival < 1 ? 1 : (ival > 9999 ? 9999 : ival)); break;
        case 6:  p->start_distance = (int32_t)(ival < 0 ? 0 : (ival > 100 ? 100 : ival)); break;
        case 7:  p->danger_distance = (int32_t)(ival < -9999 ? -9999 : (ival > 99999 ? 99999 : ival)); break;
        case 8:  p->zuma_back = (int32_t)(ival < 0 ? 0 : (ival > 99999 ? 99999 : ival)); break;
        case 9:  p->zuma_slow = (int32_t)(ival < 0 ? 0 : (ival > 999999 ? 999999 : ival)); break;
        case 10: {
            float v = (float)fval;
            if (v < 0.05f) v = 0.05f;
            if (v > 999.00f) v = 999.00f;
            p->slow_factor = v;
            break;
        }
        case 11: p->global_powerup_freq = (int32_t)(ival < 0 ? 0 : (ival > 999999 ? 999999 : ival)); break;
        case 13: {
            int v = ((int)(ival % 360) + 360) % 360;
            p->skull_rotation = v;
            p->last_skull_rotation = v;
            if (pidx >= 0 && pidx < g_path_count) {
                g_paths[pidx].skullrot = (int)zr_skull_rot_to_zp(v);
            }
            break;
        }
        default: break;
    }
    if (capture_undo && pidx >= 0 && pidx < g_path_count) {
        undo_snapshot_capture("Edit ZR Path Difficulty");
    }
    return true;
}

int          g_hovered_curve_seg_path  = -1;
int          g_hovered_curve_seg_idx   = -1;
float        g_hovered_curve_seg_t     = 0.0f;
float        g_hovered_curve_seg_cx    = 0.0f;
float        g_hovered_curve_seg_cy    = 0.0f;

PenDragState g_pen_drag_state       = PEN_DRAG_NONE;
int          g_drag_path_idx        = -1;
int          g_drag_node_idx        = -1;
float        g_drag_anchor_start_x  = 0.0f;
float        g_drag_anchor_start_y  = 0.0f;
float        g_drag_mouse_start_cx  = 0.0f;
float        g_drag_mouse_start_cy  = 0.0f;
int          g_marquee_start_x      = 0;
int          g_marquee_start_y      = 0;
int          g_marquee_cur_x        = 0;
int          g_marquee_cur_y        = 0;

MarqueeSelectMode g_marquee_mode = MARQUEE_MODE_REPLACE;
bool *g_marquee_snapshot[MAX_PATHS] = {0};
int   g_marquee_snapshot_count[MAX_PATHS] = {0};

ObjDragState      g_obj_drag_state      = OBJ_DRAG_NONE;
int               g_obj_marquee_start_x = 0;
int               g_obj_marquee_start_y = 0;
int               g_obj_marquee_cur_x   = 0;
int               g_obj_marquee_cur_y   = 0;
MarqueeSelectMode g_obj_marquee_mode    = MARQUEE_MODE_REPLACE;

bool g_snap_frog_selected = false;
bool g_snap_coin_selected[MAX_TREASURE_POINTS] = {0};
bool g_snap_cutout_selected[MAX_CUTOUTS] = {0};
bool g_snap_sprite_selected[MAX_SPRITES] = {0};
bool g_snap_bgalpha_selected[MAX_BG_ALPHAS] = {0};

/* Window & Control Handles */
HWND g_hwnd_main          = NULL;
HWND g_hwnd_toolbar_left  = NULL;
HWND g_hwnd_toolbar_right = NULL;
HWND g_hwnd_status        = NULL;
HMENU g_hmenu_action_history = NULL;
HWND g_btn_frog           = NULL;
HWND g_btn_coin           = NULL;
HWND g_btn_canvas         = NULL;
HWND g_btn_manage_maps    = NULL;
HWND g_btn_manage_layout  = NULL;
HWND g_btn_element        = NULL;
HWND g_btn_curve          = NULL;
HWND g_edit_w             = NULL;
HWND g_edit_h             = NULL;
HWND g_btn_apply_size     = NULL;
HWND g_edit_cv_w          = NULL;
HWND g_edit_cv_h          = NULL;
HWND g_edit_prio          = NULL;
bool g_in_prio_update     = false;
HWND g_edit_overlay_opacity = NULL;
bool g_in_opacity_update    = false;
bool g_is_dragging_opacity_slider = false;
HWND g_edit_clamp_dist    = NULL;
bool g_in_clamp_dist_update = false;

void sync_clamp_dist_edit_box(void) {
    if (!g_edit_clamp_dist || !IsWindow(g_edit_clamp_dist)) return;
    char buf[32];
    if (g_var_clamp_val >= 0.995f) {
        snprintf(buf, sizeof(buf), "Inf");
    } else {
        float d = clamp_to_pixel_spacing(g_var_clamp_val);
        snprintf(buf, sizeof(buf), "%.1f", d);
    }
    char cur_txt[32] = {0};
    GetWindowTextA(g_edit_clamp_dist, cur_txt, sizeof(cur_txt));
    if (strcmp(cur_txt, buf) != 0) {
        g_in_clamp_dist_update = true;
        SetWindowTextA(g_edit_clamp_dist, buf);
        g_in_clamp_dist_update = false;
    }
}

void sync_active_clamp_span_value(float new_val) {
    g_var_clamp_val = new_val;
    g_var_write_clamp = true;
    sync_clamp_dist_edit_box();
}

void sync_active_prio_span_value(uint8_t new_val) {
    g_var_prio_val = new_val;
    g_var_write_prio = true;
    if (g_edit_prio) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%u", g_var_prio_val);
        g_in_prio_update = true;
        SetWindowTextA(g_edit_prio, buf);
        g_in_prio_update = false;
    }
}

bool canvas_has_zero_clump_trap(void) {
    if (g_path_count > 0 && g_var_clamp_val <= -0.995f) return true;
    for (int p = 0; p < g_path_count; ++p) {
        if (bezier_path_has_zero_clump_trap(&g_paths[p])) return true;
    }
    return false;
}

bool canvas_has_full_path_teleport(void) {
    for (int p = 0; p < g_path_count; ++p) {
        if (bezier_path_has_full_path_teleport(&g_paths[p])) return true;
    }
    return false;
}

bool canvas_has_teleport(void) {
    if (g_path_count > 0 && g_var_clamp_val >= 0.995f) return true;
    for (int p = 0; p < g_path_count; ++p) {
        if (bezier_path_has_teleport(&g_paths[p])) return true;
    }
    return false;
}

bool canvas_has_extended_loose(void) {
    if (g_path_count > 0 && g_var_clamp_val < 0.995f && clamp_to_pixel_spacing(g_var_clamp_val) >= 40.6f) return true;
    for (int p = 0; p < g_path_count; ++p) {
        if (bezier_path_has_extended_loose(&g_paths[p])) return true;
    }
    return false;
}

bool bezier_path_has_extra_priority(const BezierPath *path) {
    if (!path) return false;
    for (int i = 0; i < path->span_count; ++i) {
        if (path->spans[i].priority > 4) return true;
    }
    return false;
}

bool canvas_has_extra_priority(void) {
    if (g_path_count > 0 && g_var_prio_val > 4) return true;
    for (int p = 0; p < g_path_count; ++p) {
        if (bezier_path_has_extra_priority(&g_paths[p])) return true;
    }
    return false;
}

/* Toolbar Scroll & Dragging State */
int  g_tb_scroll_x              = 0;
bool g_is_dragging_thumb        = false;
int  g_drag_thumb_mouse_start_x = 0;
int  g_drag_thumb_scroll_start  = 0;
bool g_is_dragging_tb_bg        = false;
int  g_drag_bg_mouse_start_x    = 0;
int  g_drag_bg_scroll_start     = 0;

/* Floating HUD Scroll & Dragging State (Guide & Curve Attribute) */
int  g_hud_guide_scroll_y          = 0;
bool g_is_dragging_guide_thumb     = false;
int  g_drag_guide_mouse_start_y    = 0;
int  g_drag_guide_scroll_start     = 0;
bool g_is_dragging_guide_bg        = false;
int  g_drag_guide_bg_mouse_start_y = 0;
int  g_drag_guide_bg_scroll_start  = 0;

int  g_hud_attr_scroll_y           = 0;
bool g_is_dragging_attr_thumb      = false;
int  g_drag_attr_mouse_start_y     = 0;
int  g_drag_attr_scroll_start      = 0;
bool g_is_dragging_attr_bg         = false;
int  g_drag_attr_bg_mouse_start_y  = 0;
int  g_drag_attr_bg_scroll_start   = 0;

int  g_hud_overlay_guide_scroll_y          = 0;
bool g_is_dragging_ov_guide_thumb          = false;
int  g_drag_ov_guide_mouse_start_y         = 0;
int  g_drag_ov_guide_scroll_start          = 0;
bool g_is_dragging_ov_guide_bg             = false;
int  g_drag_ov_guide_bg_mouse_start_y      = 0;
int  g_drag_ov_guide_bg_scroll_start       = 0;

int  g_hud_overlay_tools_scroll_y          = 0;
bool g_is_dragging_ov_tools_thumb          = false;
int  g_drag_ov_tools_mouse_start_y         = 0;
int  g_drag_ov_tools_scroll_start          = 0;
bool g_is_dragging_ov_tools_bg             = false;
int  g_drag_ov_tools_bg_mouse_start_y      = 0;
int  g_drag_ov_tools_bg_scroll_start       = 0;

/* Element Mode Floating HUD Scroll & Dragging State */
int  g_hud_element_guide_scroll_y          = 0;
bool g_is_dragging_el_guide_thumb          = false;
int  g_drag_el_guide_mouse_start_y         = 0;
int  g_drag_el_guide_scroll_start          = 0;
bool g_is_dragging_el_guide_bg             = false;
int  g_drag_el_guide_bg_mouse_start_y      = 0;
int  g_drag_el_guide_bg_scroll_start       = 0;

int  g_hud_element_tools_scroll_y          = 0;
bool g_is_dragging_el_tools_thumb          = false;
int  g_drag_el_tools_mouse_start_y         = 0;
int  g_drag_el_tools_scroll_start          = 0;
bool g_is_dragging_el_tools_bg             = false;
int  g_drag_el_tools_bg_mouse_start_y      = 0;
int  g_drag_el_tools_bg_scroll_start       = 0;

/* Canvas Mode Floating HUD Scroll & Dragging State */
int  g_hud_canvas_guide_scroll_y          = 0;
bool g_is_dragging_cv_guide_thumb          = false;
int  g_drag_cv_guide_mouse_start_y         = 0;
int  g_drag_cv_guide_scroll_start          = 0;
bool g_is_dragging_cv_guide_bg             = false;
int  g_drag_cv_guide_bg_mouse_start_y      = 0;
int  g_drag_cv_guide_bg_scroll_start       = 0;

int  g_hud_canvas_tools_scroll_y          = 0;
bool g_is_dragging_cv_tools_thumb          = false;
int  g_drag_cv_tools_mouse_start_y         = 0;
int  g_drag_cv_tools_scroll_start          = 0;
bool g_is_dragging_cv_tools_bg             = false;
int  g_drag_cv_tools_bg_mouse_start_y      = 0;
int  g_drag_cv_tools_bg_scroll_start       = 0;

/* Preview Mode Floating HUD Scroll & Dragging State */
int  g_hud_preview_guide_scroll_y          = 0;
bool g_is_dragging_prev_guide_thumb        = false;
int  g_drag_prev_guide_mouse_start_y       = 0;
int  g_drag_prev_guide_scroll_start        = 0;
bool g_is_dragging_prev_guide_bg           = false;
int  g_drag_prev_guide_bg_mouse_start_y    = 0;
int  g_drag_prev_guide_bg_scroll_start     = 0;

int  g_hud_preview_info_scroll_y           = 0;
bool g_is_dragging_prev_info_thumb         = false;
int  g_drag_prev_info_mouse_start_y        = 0;
int  g_drag_prev_info_scroll_start         = 0;
bool g_is_dragging_prev_info_bg            = false;
int  g_drag_prev_info_bg_mouse_start_y     = 0;
int  g_drag_prev_info_bg_scroll_start      = 0;

/* Persistent Shared Selection & Scroll State ([UIState] in canvas/zupathconf.inf) */
char g_ui_open_canvas_sel[128]   = "";
int  g_ui_open_canvas_scroll     = 0;
char g_ui_mapmgr_zuma_sel[128]   = "";
int  g_ui_mapmgr_zuma_scroll     = 0;
char g_ui_mapmgr_canvas_sel[128] = "";
int  g_ui_mapmgr_canvas_scroll   = 0;
int  g_ui_mapmgr_focused_pane    = 0;
char g_ui_save_asset_sel[64]     = "";
int  g_ui_save_asset_scroll_x    = 0;
char g_ui_variants_sel[64]       = "";
int  g_ui_variants_scroll        = 0;
int  g_ui_settings_safeguard_idx = 0;
int  g_ui_settings_scroll_y      = 0;

/* Level Preview Assets (Adaptive Rolling Balls & Skull; 6 default, up to 256 from Zuma folder) */
int         g_preview_ball_color_count                = DEFAULT_PREVIEW_BALL_COLORS;
CanvasImage g_ball_imgs[MAX_PREVIEW_BALL_COLORS];
bool        g_has_ball_imgs[MAX_PREVIEW_BALL_COLORS]  = { false };
int         g_ball_rows[MAX_PREVIEW_BALL_COLORS]      = { 1 };
int         g_ball_cb_indices[MAX_PREVIEW_BALL_COLORS] = { 0 };
CanvasImage g_skull_img;
bool        g_has_skull_img                           = false;
bool        g_luxor_pyramid_mode                      = false;
CanvasImage g_luxor_hole_img;
bool        g_has_luxor_hole_img                      = false;
CanvasImage g_luxor_hole_rot_img;
bool        g_has_luxor_hole_rot_img                  = false;
int         g_luxor_hole_rot_rows                     = 19;
CanvasImage g_luxor_pitcover_imgs[16];
bool        g_has_luxor_pitcover_imgs[16]             = { false };
CanvasImage g_nebula_img;
bool        g_has_nebula_img                          = false;
bool        g_in_map_attr_sync                        = false;
CanvasImage g_cb_symbol_imgs[COLORBLIND_SYMBOL_COUNT];
bool        g_has_cb_symbol_imgs[COLORBLIND_SYMBOL_COUNT] = { false };
HWND        g_edit_preview_title                   = NULL;

/* Map / Graphics Attributes */
bool  g_map_has_skullrot        = false;
float g_map_skullrot            = 0.0f;
bool  g_map_is_space            = false;
char  g_map_custom_dir[128]     = "";

/* Developer Attributes (Testing Kit) */
bool  g_dev_has_drawcurve       = false;
bool  g_dev_drawcurve           = false;
bool  g_dev_has_drawtunnels     = false;
bool  g_dev_drawtunnels         = false;
bool  g_dev_has_curvecolor      = false;
char  g_dev_curvecolor[32]      = "0x00FF00";
bool  g_dev_has_bgcolor         = false;
char  g_dev_bgcolor[32]         = "0x000000";
bool  g_dev_has_destroyall      = false;
bool  g_dev_destroyall          = false;
bool  g_dev_has_huerot          = false;
float g_dev_huerot              = 0.0f;
bool  g_dev_has_treasurefreq    = false;
int   g_dev_treasurefreq        = 1000;
bool  g_dev_has_partime         = false;
int   g_dev_partime             = 300;

HWND  g_edit_preview_ball_speed = NULL;
HWND  g_edit_map_skullrot       = NULL;
HWND  g_edit_dev_curvecolor     = NULL;
HWND  g_edit_dev_bgcolor        = NULL;
HWND  g_edit_dev_huerot         = NULL;
HWND  g_edit_dev_treasurefreq   = NULL;
HWND  g_edit_dev_partime        = NULL;
HWND  g_edit_zr_diff[14]        = {0};
bool  g_in_zr_diff_edit_update  = false;

void reset_map_and_dev_attributes(void) {
    g_map_has_skullrot = false;
    g_map_skullrot = 0.0f;
    g_map_is_space = false;
    g_map_custom_dir[0] = '\0';
    g_dev_has_drawcurve = false;
    g_dev_drawcurve = false;
    g_dev_has_drawtunnels = false;
    g_dev_drawtunnels = false;
    g_dev_has_curvecolor = false;
    snprintf(g_dev_curvecolor, sizeof(g_dev_curvecolor), "0x00FF00");
    g_dev_has_bgcolor = false;
    snprintf(g_dev_bgcolor, sizeof(g_dev_bgcolor), "0x000000");
    g_dev_has_destroyall = false;
    g_dev_destroyall = false;
    g_dev_has_huerot = false;
    g_dev_huerot = 0.0f;
    g_dev_has_treasurefreq = false;
    g_dev_treasurefreq = 1000;
    g_dev_has_partime = false;
    g_dev_partime = 300;
    zr_curve_params_init_defaults(&g_zr_staging_params);
    g_zr_staging_enabled = false;
    zupather_reset_variants_state();
}

CanvasHandleType g_hovered_canvas_handle = CANVAS_HANDLE_NONE;
CanvasHandleType g_drag_canvas_handle    = CANVAS_HANDLE_NONE;
int              g_drag_start_w          = 0;
int              g_drag_start_h          = 0;
int              g_drag_start_mouse_sx   = 0;
int              g_drag_start_mouse_sy   = 0;
float            g_drag_start_radius     = 0.0f;

bool g_canvas_handle_selected[10] = { false };
bool g_snap_canvas_handle_selected[10] = { false };

HWND    g_active_modal_dlg = NULL;
/* Viewport & Navigation State */
/* Performance & History Preferences */
bool g_perf_direct_blit = true;
bool g_perf_hud_cache = true;
bool g_perf_smooth_scroll = true;
int  g_undo_limit = 64;

bool  g_show_grid          = true;
bool  g_show_curve         = true;
bool  g_show_skull         = true;
bool  g_show_frog          = true;
bool  g_show_coin          = true;
bool  g_show_cutout        = true;
bool  g_show_sprite        = true;
bool  g_show_bgalpha       = true;
bool  g_show_rolling_balls = false;
bool  g_3d_rolling_balls   = false;
bool  g_animate_media      = true;
bool  g_colorblind_mode    = false;
float g_zoom           = 1.0f;
float g_pan_x          = 0.0f;
float g_pan_y          = 0.0f;
bool  g_is_panning     = false;
POINT g_last_mouse_pos = {0, 0};

float g_canvas_mouse_x       = -1.0f;
float g_canvas_mouse_y       = -1.0f;
bool  g_mouse_inside_canvas  = false;

void free_marquee_snapshot(void) {
    for (int p = 0; p < MAX_PATHS; ++p) {
        if (g_marquee_snapshot[p]) {
            free(g_marquee_snapshot[p]);
            g_marquee_snapshot[p] = NULL;
        }
        g_marquee_snapshot_count[p] = 0;
    }
}

void deselect_all_objects(void) {
    g_frog_selected = false;
    for (int i = 0; i < g_treasure_point_count; ++i) g_treasure_points[i].selected = false;
    for (int i = 0; i < g_cutout_count; ++i) g_cutouts[i].selected = false;
    for (int i = 0; i < g_sprite_count; ++i) g_sprites[i].selected = false;
    for (int i = 0; i < g_bg_alpha_count; ++i) g_bg_alphas[i].selected = false;
    if (g_editing_bgalpha_idx >= 0) {
        g_editing_bgalpha_idx = -1;
        if (!g_placing_bgalpha) g_placing_bgalpha_vector = false;
    }
    if (g_adjusting_overlay_priority) {
        g_adjusting_overlay_priority = false;
        g_editing_prio_idx = -1;
    }
}

int get_active_selected_bgalpha_idx(void) {
    if (!g_mode_overlay) return -1;
    if (g_selected_bgalpha_idx >= 0 && g_selected_bgalpha_idx < g_bg_alpha_count &&
        g_bg_alphas[g_selected_bgalpha_idx].selected && zupather_is_bgalpha_visible(g_selected_bgalpha_idx)) {
        return g_selected_bgalpha_idx;
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].selected && zupather_is_bgalpha_visible(i)) {
            g_selected_bgalpha_idx = i;
            return i;
        }
    }
    return -1;
}

int get_active_selected_cutout_idx(void) {
    if (!g_mode_overlay) return -1;
    if (g_selected_cutout_idx >= 0 && g_selected_cutout_idx < g_cutout_count &&
        g_cutouts[g_selected_cutout_idx].selected && zupather_is_cutout_visible(g_selected_cutout_idx)) {
        return g_selected_cutout_idx;
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].selected && zupather_is_cutout_visible(i)) {
            g_selected_cutout_idx = i;
            return i;
        }
    }
    return -1;
}

int get_active_selected_sprite_idx(void) {
    if (!g_mode_overlay) return -1;
    if (g_selected_sprite_idx >= 0 && g_selected_sprite_idx < g_sprite_count &&
        g_sprites[g_selected_sprite_idx].selected && zupather_is_sprite_visible(g_selected_sprite_idx)) {
        return g_selected_sprite_idx;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].selected && zupather_is_sprite_visible(i)) {
            g_selected_sprite_idx = i;
            return i;
        }
    }
    return -1;
}

void start_overlay_priority_adjustment(HWND hwnd, int type, int idx) {
    if (!g_mode_overlay) return;
    if (type == 0 && (idx < 0 || idx >= g_cutout_count)) return;
    if (type == 1 && (idx < 0 || idx >= g_sprite_count)) return;

    if (g_placing_bgalpha_vector) {
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
    }

    g_hovered_cutout_idx = -1;
    g_hovered_sprite_idx = -1;
    g_hovered_bgalpha_idx = -1;

    g_adjusting_overlay_priority = true;
    g_editing_prio_type = type;
    g_editing_prio_idx = idx;

    if (type == 0) {
        g_orig_overlay_priority = g_cutouts[idx].pri;
        g_pending_overlay_priority = g_cutouts[idx].pri;
        g_overlay_active_tab = 0;
        g_selected_cutout_idx = idx;
    } else {
        g_orig_overlay_priority = g_sprites[idx].pri;
        g_pending_overlay_priority = g_sprites[idx].pri;
        g_overlay_active_tab = 1;
        g_selected_sprite_idx = idx;
    }
    g_overlay_current_prio = g_pending_overlay_priority;

    if (g_edit_prio) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", g_pending_overlay_priority);
        g_in_prio_update = true;
        SetWindowTextA(g_edit_prio, buf);
        g_in_prio_update = false;
    }
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void confirm_overlay_priority_adjustment(HWND hwnd) {
    if (!g_adjusting_overlay_priority) return;
    bool changed = (g_pending_overlay_priority != g_orig_overlay_priority);
    if (changed) {
        undo_ensure_baseline();
    }
    if (g_editing_prio_type == 0 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_cutout_count) {
        g_cutouts[g_editing_prio_idx].pri = g_pending_overlay_priority;
    } else if (g_editing_prio_type == 1 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_sprite_count) {
        g_sprites[g_editing_prio_idx].pri = g_pending_overlay_priority;
    }
    g_overlay_current_prio = g_pending_overlay_priority;
    g_adjusting_overlay_priority = false;
    g_editing_prio_idx = -1;
    g_hovered_cutout_idx = -1;
    g_hovered_sprite_idx = -1;
    g_hovered_bgalpha_idx = -1;
    if (changed) {
        undo_snapshot_capture("Adjust Overlay Priority");
    }
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

typedef struct {
    int type; /* 0 = Cutout, 1 = Sprite, 2 = BgAlpha */
    int idx;
} OverlayHitItem;

bool cycle_overlay_selection_at(HWND hwnd, float cx, float cy) {
    if (!g_mode_overlay || !g_has_canvas) return false;

    OverlayHitItem hits[MAX_CUTOUTS + MAX_SPRITES + MAX_BG_ALPHAS];
    int hit_count = 0;

    /* 1. Check Cutouts */
    for (int i = g_cutout_count - 1; i >= 0; --i) {
        int cw = g_cutouts[i].has_img ? g_cutouts[i].img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 160);
        int ch = g_cutouts[i].has_img ? g_cutouts[i].img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 140);
        if (cx >= (float)g_cutouts[i].x && cx <= (float)(g_cutouts[i].x + cw) &&
            cy >= (float)g_cutouts[i].y && cy <= (float)(g_cutouts[i].y + ch)) {
            hits[hit_count].type = 0;
            hits[hit_count].idx = i;
            hit_count++;
        }
    }

    /* 2. Check Sprites (equal hierarchy with Cutout: sorted together below by (pri, xml_order)) */
    for (int i = g_sprite_count - 1; i >= 0; --i) {
        int sw = g_sprites[i].has_img ? g_sprites[i].img.width : (g_has_default_sprite_img ? g_default_sprite_img.width : 120);
        int sh = g_sprites[i].has_img ? g_sprites[i].img.height : (g_has_default_sprite_img ? g_default_sprite_img.height : 120);
        if (cx >= (float)g_sprites[i].x && cx <= (float)(g_sprites[i].x + sw) &&
            cy >= (float)g_sprites[i].y && cy <= (float)(g_sprites[i].y + sh)) {
            hits[hit_count].type = 1;
            hits[hit_count].idx = i;
            hit_count++;
        }
    }

    /* Sort Cutout & Sprite hits descending by visual Z-order (highest (pri, xml_order) first) */
    int overlay_hit_count = hit_count;
    for (int a = 0; a < overlay_hit_count - 1; ++a) {
        for (int b = a + 1; b < overlay_hit_count; ++b) {
            int pa = (hits[a].type == 0) ? g_cutouts[hits[a].idx].pri : g_sprites[hits[a].idx].pri;
            int oa = (hits[a].type == 0) ? g_cutouts[hits[a].idx].xml_order : g_sprites[hits[a].idx].xml_order;
            int pb = (hits[b].type == 0) ? g_cutouts[hits[b].idx].pri : g_sprites[hits[b].idx].pri;
            int ob = (hits[b].type == 0) ? g_cutouts[hits[b].idx].xml_order : g_sprites[hits[b].idx].xml_order;
            if (overlay_compare_z(pa, oa, hits[a].type, pb, ob, hits[b].type) < 0) {
                OverlayHitItem tmp = hits[a];
                hits[a] = hits[b];
                hits[b] = tmp;
            }
        }
    }

    /* 3. Check Background Alphas in top-to-bottom visual rendering order */
    for (int i = g_bg_alpha_count - 1; i >= 0; --i) {
        int bw = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
        int bh = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
        if (cx >= (float)g_bg_alphas[i].x && cx <= (float)(g_bg_alphas[i].x + bw) &&
            cy >= (float)g_bg_alphas[i].y && cy <= (float)(g_bg_alphas[i].y + bh)) {
            hits[hit_count].type = 2;
            hits[hit_count].idx = i;
            hit_count++;
        }
    }

    if (hit_count == 0) {
        deselect_all_objects();
        if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return false;
    }

    /* Find currently selected item among hits under cursor */
    int cur_hit_idx = -1;
    for (int h = 0; h < hit_count; ++h) {
        bool is_sel = false;
        if (hits[h].type == 0 && g_cutouts[hits[h].idx].selected) is_sel = true;
        else if (hits[h].type == 1 && g_sprites[hits[h].idx].selected) is_sel = true;
        else if (hits[h].type == 2 && g_bg_alphas[hits[h].idx].selected) is_sel = true;
        if (is_sel) {
            cur_hit_idx = h;
            break;
        }
    }

    /* Select topmost (layer 5) if none selected, or cycle to next layer underneath (wraps to top) */
    int target_h = (cur_hit_idx == -1) ? 0 : ((cur_hit_idx + 1) % hit_count);

    deselect_all_objects();

    int t = hits[target_h].type;
    int idx = hits[target_h].idx;

    if (t == 0) {
        g_cutouts[idx].selected = true;
        g_selected_cutout_idx = idx;
        g_overlay_active_tab = 0;
        g_overlay_current_prio = g_cutouts[idx].pri;
        g_hovered_cutout_idx = idx;
        g_hovered_sprite_idx = -1;
        g_hovered_bgalpha_idx = -1;
    } else if (t == 1) {
        g_sprites[idx].selected = true;
        g_selected_sprite_idx = idx;
        g_overlay_active_tab = 1;
        g_overlay_current_prio = g_sprites[idx].pri;
        g_hovered_sprite_idx = idx;
        g_hovered_cutout_idx = -1;
        g_hovered_bgalpha_idx = -1;
    } else if (t == 2) {
        g_bg_alphas[idx].selected = true;
        g_selected_bgalpha_idx = idx;
        g_overlay_active_tab = 2;
        g_overlay_current_prio = g_bg_alphas[idx].pri;
        g_hovered_bgalpha_idx = idx;
        g_hovered_cutout_idx = -1;
        g_hovered_sprite_idx = -1;
    }

    if (g_edit_prio && IsWindow(g_edit_prio)) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
        g_in_prio_update = true;
        SetWindowTextA(g_edit_prio, buf);
        g_in_prio_update = false;
    }

    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    return true;
}

void cancel_overlay_priority_adjustment(HWND hwnd) {
    if (!g_adjusting_overlay_priority) return;
    if (g_editing_prio_type == 0 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_cutout_count) {
        g_cutouts[g_editing_prio_idx].pri = g_orig_overlay_priority;
    } else if (g_editing_prio_type == 1 && g_editing_prio_idx >= 0 && g_editing_prio_idx < g_sprite_count) {
        g_sprites[g_editing_prio_idx].pri = g_orig_overlay_priority;
    }
    g_overlay_current_prio = g_orig_overlay_priority;
    if (g_edit_prio) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", g_orig_overlay_priority);
        g_in_prio_update = true;
        SetWindowTextA(g_edit_prio, buf);
        g_in_prio_update = false;
    }
    g_adjusting_overlay_priority = false;
    g_editing_prio_idx = -1;
    g_hovered_cutout_idx = -1;
    g_hovered_sprite_idx = -1;
    g_hovered_bgalpha_idx = -1;
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void toggle_overlay_variable_mode(HWND hwnd) {
    if (!g_mode_overlay) return;

    if (g_adjusting_overlay_priority) {
        confirm_overlay_priority_adjustment(hwnd);
        return;
    }

    if (g_placing_bgalpha_vector) {
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return;
    }

    int sel_ba = get_active_selected_bgalpha_idx();
    int sel_co = get_active_selected_cutout_idx();
    int sel_sp = get_active_selected_sprite_idx();

    if (sel_ba < 0 && sel_co < 0 && sel_sp < 0) {
        if (g_overlay_active_tab == 2 && g_bg_alpha_count == 1) {
            deselect_all_objects();
            g_bg_alphas[0].selected = true;
            g_selected_bgalpha_idx = 0;
            sel_ba = 0;
        } else if (g_overlay_active_tab == 0 && g_cutout_count == 1) {
            deselect_all_objects();
            g_cutouts[0].selected = true;
            g_selected_cutout_idx = 0;
            sel_co = 0;
        } else if (g_overlay_active_tab == 1 && g_sprite_count == 1) {
            deselect_all_objects();
            g_sprites[0].selected = true;
            g_selected_sprite_idx = 0;
            sel_sp = 0;
        } else if (g_bg_alpha_count == 1 && g_cutout_count == 0 && g_sprite_count == 0) {
            deselect_all_objects();
            g_bg_alphas[0].selected = true;
            g_selected_bgalpha_idx = 0;
            sel_ba = 0;
        } else if (g_cutout_count == 1 && g_bg_alpha_count == 0 && g_sprite_count == 0) {
            deselect_all_objects();
            g_cutouts[0].selected = true;
            g_selected_cutout_idx = 0;
            sel_co = 0;
        } else if (g_sprite_count == 1 && g_bg_alpha_count == 0 && g_cutout_count == 0) {
            deselect_all_objects();
            g_sprites[0].selected = true;
            g_selected_sprite_idx = 0;
            sel_sp = 0;
        }
    }

    if (sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
        g_editing_bgalpha_idx = sel_ba;
        LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba];
        int img_w = ba->has_img ? ba->img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 160);
        int img_h = ba->has_img ? ba->img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 140);
        g_bgalpha_anchor_x = ba->x + img_w / 2;
        g_bgalpha_anchor_y = ba->y + img_h / 2;
        g_bgalpha_pending_vx = ba->vx;
        g_bgalpha_pending_vy = ba->vy;
        g_placing_bgalpha = false;
        g_placing_bgalpha_vector = true;
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
    } else if (sel_co >= 0 && sel_co < g_cutout_count) {
        start_overlay_priority_adjustment(hwnd, 0, sel_co);
    } else if (sel_sp >= 0 && sel_sp < g_sprite_count) {
        start_overlay_priority_adjustment(hwnd, 1, sel_sp);
    }
}

int get_selected_object_count(void) {
    int cnt = 0;
    if (g_mode_overlay) {
        for (int i = 0; i < g_cutout_count; ++i) if (g_cutouts[i].selected) cnt++;
        for (int i = 0; i < g_sprite_count; ++i) if (g_sprites[i].selected) cnt++;
        for (int i = 0; i < g_bg_alpha_count; ++i) if (g_bg_alphas[i].selected) cnt++;
    } else if (!g_mode_curve) {
        if (g_has_frog && g_frog_selected) cnt++;
        for (int i = 0; i < g_treasure_point_count; ++i) if (g_treasure_points[i].selected) cnt++;
    }
    return cnt;
}

void snapshot_object_selection(void) {
    g_snap_frog_selected = g_frog_selected;
    for (int i = 0; i < g_treasure_point_count; ++i) g_snap_coin_selected[i] = g_treasure_points[i].selected;
    for (int i = 0; i < g_cutout_count; ++i) g_snap_cutout_selected[i] = g_cutouts[i].selected;
    for (int i = 0; i < g_sprite_count; ++i) g_snap_sprite_selected[i] = g_sprites[i].selected;
    for (int i = 0; i < g_bg_alpha_count; ++i) g_snap_bgalpha_selected[i] = g_bg_alphas[i].selected;
}

#if defined(_WIN32) && !defined(__APPLE__)
static void zp_get_os_version(DWORD *out_maj, DWORD *out_min, DWORD *out_bld) {
    static volatile LONG s_init = 0;
    static DWORD s_maj = 5, s_min = 1, s_bld = 2600;
    if (InterlockedCompareExchange(&s_init, 1, 0) == 0) {
        HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
        if (hNtdll) {
            typedef struct {
                ULONG dwOSVersionInfoSize;
                ULONG dwMajorVersion;
                ULONG dwMinorVersion;
                ULONG dwBuildNumber;
                ULONG dwPlatformId;
                WCHAR szCSDVersion[128];
            } ZP_RTL_OSVERSIONINFOW;
            typedef LONG (WINAPI *PFN_RtlGetVersion)(ZP_RTL_OSVERSIONINFOW *);
            PFN_RtlGetVersion pRtlGetVersion = (PFN_RtlGetVersion)(void *)GetProcAddress(hNtdll, "RtlGetVersion");
            if (pRtlGetVersion) {
                ZP_RTL_OSVERSIONINFOW vi;
                memset(&vi, 0, sizeof(vi));
                vi.dwOSVersionInfoSize = sizeof(vi);
                if (pRtlGetVersion(&vi) == 0) {
                    s_maj = vi.dwMajorVersion;
                    s_min = vi.dwMinorVersion;
                    s_bld = vi.dwBuildNumber;
                }
            }
        }
        InterlockedExchange(&s_init, 2);
    } else {
        while (InterlockedCompareExchange(&s_init, 2, 2) != 2) Sleep(0);
    }
    if (out_maj) *out_maj = s_maj;
    if (out_min) *out_min = s_min;
    if (out_bld) *out_bld = s_bld;
}
#endif

bool zp_is_win10_dark_mode_supported(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    DWORD maj = 0, min = 0, bld = 0;
    zp_get_os_version(&maj, &min, &bld);
    (void)min;
    return (maj > 10 || (maj == 10 && bld >= 18362));
#else
    return false;
#endif
}

bool zp_is_winxp_or_older(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    DWORD maj = 0, min = 0, bld = 0;
    zp_get_os_version(&maj, &min, &bld);
    (void)min;
    (void)bld;
    return (maj < 6);
#else
    return false;
#endif
}

bool is_system_dark_mode(void) {
#if defined(_WIN32) && !defined(__APPLE__)
    if (!zp_is_win10_dark_mode_supported()) return false;
    HKEY hKey;
    DWORD value = 1;
    DWORD size = sizeof(value);
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        RegQueryValueExA(hKey, "AppsUseLightTheme", NULL, NULL, (LPBYTE)&value, &size);
        RegCloseKey(hKey);
    }
    return (value == 0);
#elif defined(__APPLE__)
    return zp_macos_is_system_dark_mode() != FALSE;
#elif defined(__linux__)
    const char *gtk_env = getenv("GTK_THEME");
    if (gtk_env && gtk_env[0]) {
        for (const char *p = gtk_env; *p; ++p) {
            if (_strnicmp(p, "dark", 4) == 0) return true;
        }
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        char cfg[1024];
        snprintf(cfg, sizeof(cfg), "%s/.config/gtk-3.0/settings.ini", home);
        FILE *fg = fopen(cfg, "r");
        if (fg) {
            char line[512];
            while (fgets(line, sizeof(line), fg)) {
                if (strstr(line, "gtk-application-prefer-dark-theme")) {
                    char *eq = strchr(line, '=');
                    if (eq) {
                        eq++;
                        while (*eq == ' ' || *eq == '\t') eq++;
                        if (*eq == '1' || _strnicmp(eq, "true", 4) == 0) {
                            fclose(fg);
                            return true;
                        }
                    }
                } else if (strstr(line, "gtk-theme-name")) {
                    for (const char *p = line; *p; ++p) {
                        if (_strnicmp(p, "dark", 4) == 0) {
                            fclose(fg);
                            return true;
                        }
                    }
                }
            }
            fclose(fg);
        }
        snprintf(cfg, sizeof(cfg), "%s/.config/kdeglobals", home);
        FILE *fk = fopen(cfg, "r");
        if (fk) {
            char line[512];
            bool in_win_colors = false;
            while (fgets(line, sizeof(line), fk)) {
                if (line[0] == '[') {
                    in_win_colors = (strncmp(line, "[Colors:Window]", 15) == 0);
                    continue;
                }
                if (strstr(line, "ColorScheme")) {
                    for (const char *p = line; *p; ++p) {
                        if (_strnicmp(p, "dark", 4) == 0) {
                            fclose(fk);
                            return true;
                        }
                    }
                }
                if (in_win_colors && strncmp(line, "BackgroundNormal=", 17) == 0) {
                    int r = 255, g = 255, b = 255;
                    if (sscanf(line + 17, "%d,%d,%d", &r, &g, &b) == 3) {
                        fclose(fk);
                        int lum = (r * 299 + g * 587 + b * 114) / 1000;
                        return (lum < 128);
                    }
                }
            }
            fclose(fk);
        }
    }
    return false;
#else
    return false;
#endif
}

const ThemeColors *get_theme(void) {
    return (g_current_theme == THEME_DARK) ? &g_theme_dark : &g_theme_light;
}

void draw_menu_nc_bottom_line(HWND hWnd, COLORREF bg_color) {
    if (!hWnd || !IsWindow(hWnd)) return;
    MENUBARINFO mbi;
    memset(&mbi, 0, sizeof(mbi));
    mbi.cbSize = sizeof(mbi);
    if (!GetMenuBarInfo(hWnd, OBJID_MENU, 0, &mbi)) return;
    if (IsRectEmpty(&mbi.rcBar)) return;

    RECT rcWindow = { 0 };
    GetWindowRect(hWnd, &rcWindow);

    RECT rcClient = { 0 };
    GetClientRect(hWnd, &rcClient);
    MapWindowPoints(hWnd, NULL, (POINT*)&rcClient, 2);

    RECT rcBar = mbi.rcBar;
    OffsetRect(&rcBar, -rcWindow.left, -rcWindow.top);
    OffsetRect(&rcClient, -rcWindow.left, -rcWindow.top);

    HMENU hmenu = GetMenu(hWnd);
    int count = hmenu ? GetMenuItemCount(hmenu) : 0;

    HDC hdc = GetWindowDC(hWnd);
    if (!hdc) return;

    HBRUSH br = CreateSolidBrush(bg_color);
    if (br) {
        if (count > 0) {
            MENUBARINFO mbi_first;
            memset(&mbi_first, 0, sizeof(mbi_first));
            mbi_first.cbSize = sizeof(mbi_first);
            if (GetMenuBarInfo(hWnd, OBJID_MENU, 1, &mbi_first)) {
                RECT rcFirst = mbi_first.rcBar;
                OffsetRect(&rcFirst, -rcWindow.left, -rcWindow.top);
                if (rcFirst.left > rcBar.left) {
                    RECT rcLeft = { rcBar.left, rcBar.top, rcFirst.left, rcBar.bottom };
                    FillRect(hdc, &rcLeft, br);
                }
            }

            MENUBARINFO mbi_last;
            memset(&mbi_last, 0, sizeof(mbi_last));
            mbi_last.cbSize = sizeof(mbi_last);
            if (GetMenuBarInfo(hWnd, OBJID_MENU, count, &mbi_last)) {
                RECT rcLast = mbi_last.rcBar;
                OffsetRect(&rcLast, -rcWindow.left, -rcWindow.top);
                if (rcLast.right < rcBar.right) {
                    RECT rcRight = { rcLast.right, rcBar.top, rcBar.right, rcBar.bottom };
                    FillRect(hdc, &rcRight, br);
                }
            }
        }

        if (rcClient.top > rcBar.top) {
            RECT rcBottom = { rcClient.left, rcClient.top - 1, rcClient.right, rcClient.top };
            if (rcBar.bottom < rcClient.top) {
                rcBottom.top = rcBar.bottom;
            }
            FillRect(hdc, &rcBottom, br);
        }
        DeleteObject(br);
    }

    ReleaseDC(hWnd, hdc);
}

#if defined(_WIN32) && !defined(__APPLE__)
HRESULT zp_dwm_set_window_attribute(HWND hwnd, DWORD attr, LPCVOID val, DWORD cb) {
    typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    static PFN_DwmSetWindowAttribute s_fn = NULL;
    static bool s_init = false;
    if (!s_init) {
        s_init = true;
        HMODULE h = GetModuleHandleA("dwmapi.dll");
        if (!h) h = LoadLibraryA("dwmapi.dll");
        if (h) s_fn = (PFN_DwmSetWindowAttribute)(void*)GetProcAddress(h, "DwmSetWindowAttribute");
    }
    if (s_fn) return s_fn(hwnd, attr, val, cb);
    return E_NOTIMPL;
}

HRESULT zp_set_window_theme(HWND hwnd, LPCWSTR subApp, LPCWSTR subId) {
    typedef HRESULT (WINAPI *PFN_SetWindowTheme)(HWND, LPCWSTR, LPCWSTR);
    static PFN_SetWindowTheme s_fn = NULL;
    static bool s_init = false;
    if (!s_init) {
        s_init = true;
        HMODULE h = GetModuleHandleA("uxtheme.dll");
        if (!h) h = LoadLibraryA("uxtheme.dll");
        if (h) s_fn = (PFN_SetWindowTheme)(void*)GetProcAddress(h, "SetWindowTheme");
    }
    if (s_fn) return s_fn(hwnd, subApp, subId);
    return E_NOTIMPL;
}

void update_window_theme_attributes(HWND hwnd, bool is_dark) {
    BOOL dwm_dark = is_dark ? TRUE : FALSE;
    zp_dwm_set_window_attribute(hwnd, 20, &dwm_dark, sizeof(dwm_dark));
    zp_dwm_set_window_attribute(hwnd, 19, &dwm_dark, sizeof(dwm_dark));

    HMODULE hUxTheme = GetModuleHandleA("uxtheme.dll");
    if (!hUxTheme) hUxTheme = LoadLibraryA("uxtheme.dll");
    if (hUxTheme) {
        typedef BOOL (WINAPI *pfnAllowDarkModeForWindow)(HWND, BOOL);
        pfnAllowDarkModeForWindow pAllowDarkModeForWindow = (pfnAllowDarkModeForWindow)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
        if (pAllowDarkModeForWindow) {
            pAllowDarkModeForWindow(hwnd, dwm_dark);
        }

        pfnSetPreferredAppMode pSetPreferredAppMode = (pfnSetPreferredAppMode)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135));
        pfnFlushMenuThemes pFlushMenuThemes = (pfnFlushMenuThemes)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(136));
        if (pSetPreferredAppMode) {
            pSetPreferredAppMode(is_dark ? AppMode_ForceDark : AppMode_ForceLight);
        }
        if (pFlushMenuThemes) {
            pFlushMenuThemes();
        }
    }

    DrawMenuBar(hwnd);
}

void apply_control_dark_mode(HWND hwnd_ctrl, bool is_dark) {
    if (!hwnd_ctrl) return;
    BOOL dwm_dark = is_dark ? TRUE : FALSE;
    zp_dwm_set_window_attribute(hwnd_ctrl, 20, &dwm_dark, sizeof(dwm_dark));
    zp_dwm_set_window_attribute(hwnd_ctrl, 19, &dwm_dark, sizeof(dwm_dark));

    HMODULE hUxTheme = GetModuleHandleA("uxtheme.dll");
    if (!hUxTheme) hUxTheme = LoadLibraryA("uxtheme.dll");
    if (hUxTheme) {
        typedef BOOL (WINAPI *pfnAllowDarkModeForWindow)(HWND, BOOL);
        pfnAllowDarkModeForWindow pAllowDarkModeForWindow = (pfnAllowDarkModeForWindow)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
        if (pAllowDarkModeForWindow) {
            pAllowDarkModeForWindow(hwnd_ctrl, is_dark ? TRUE : FALSE);
        }
    }
    zp_set_window_theme(hwnd_ctrl, is_dark ? L"DarkMode_Explorer" : L"Explorer", NULL);

    /* Recursively theme internal child windows of ComboBoxes (ComboLBox dropdown and Edit controls) */
    COMBOBOXINFO cbi = { sizeof(COMBOBOXINFO) };
    if (GetComboBoxInfo(hwnd_ctrl, &cbi)) {
        if (cbi.hwndList && cbi.hwndList != hwnd_ctrl) {
            zp_dwm_set_window_attribute(cbi.hwndList, 20, &dwm_dark, sizeof(dwm_dark));
            zp_dwm_set_window_attribute(cbi.hwndList, 19, &dwm_dark, sizeof(dwm_dark));
            if (hUxTheme) {
                typedef BOOL (WINAPI *pfnAllowDarkModeForWindow)(HWND, BOOL);
                pfnAllowDarkModeForWindow pAllowDarkModeForWindow = (pfnAllowDarkModeForWindow)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
                if (pAllowDarkModeForWindow) {
                    pAllowDarkModeForWindow(cbi.hwndList, is_dark ? TRUE : FALSE);
                }
            }
            zp_set_window_theme(cbi.hwndList, is_dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
        }
        if (cbi.hwndItem && cbi.hwndItem != hwnd_ctrl) {
            zp_dwm_set_window_attribute(cbi.hwndItem, 20, &dwm_dark, sizeof(dwm_dark));
            zp_dwm_set_window_attribute(cbi.hwndItem, 19, &dwm_dark, sizeof(dwm_dark));
            if (hUxTheme) {
                typedef BOOL (WINAPI *pfnAllowDarkModeForWindow)(HWND, BOOL);
                pfnAllowDarkModeForWindow pAllowDarkModeForWindow = (pfnAllowDarkModeForWindow)(void*)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
                if (pAllowDarkModeForWindow) {
                    pAllowDarkModeForWindow(cbi.hwndItem, is_dark ? TRUE : FALSE);
                }
            }
            zp_set_window_theme(cbi.hwndItem, is_dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
        }
    }
}
#else
HRESULT zp_dwm_set_window_attribute(HWND hwnd, DWORD attr, LPCVOID val, DWORD cb) {
    (void)hwnd; (void)attr; (void)val; (void)cb;
    return 0;
}
HRESULT zp_set_window_theme(HWND hwnd, LPCWSTR subApp, LPCWSTR subId) {
    (void)hwnd; (void)subApp; (void)subId;
    return 0;
}
void update_window_theme_attributes(HWND hwnd, bool is_dark) {
    (void)hwnd; (void)is_dark;
    DrawMenuBar(hwnd);
}
void apply_control_dark_mode(HWND hwnd_ctrl, bool is_dark) {
    (void)hwnd_ctrl; (void)is_dark;
}
#endif

static bool zp_dir_exists(const char *path) {
    if (!path || !path[0]) return false;
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static bool zp_file_exists_plain(const char *path) {
    if (!path || !path[0]) return false;
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static void zp_trim_trailing_slashes(char *path) {
    if (!path) return;
    size_t len = strlen(path);
    while (len > 1 && (path[len - 1] == '\\' || path[len - 1] == '/')) {
        path[--len] = '\0';
    }
}

static void zp_parent_dir(const char *in_path, char *out_parent, size_t max_len) {
    if (!out_parent || max_len == 0) return;
    out_parent[0] = '\0';
    if (!in_path || !in_path[0]) return;
    strncpy(out_parent, in_path, max_len - 1);
    out_parent[max_len - 1] = '\0';
    zp_trim_trailing_slashes(out_parent);
    char *p1 = strrchr(out_parent, '\\');
    char *p2 = strrchr(out_parent, '/');
    char *ps = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (ps) {
        if (ps == out_parent) *(ps + 1) = '\0';
        else *ps = '\0';
    } else {
        out_parent[0] = '\0';
    }
}

static bool is_valid_zl_root(const char *dir) {
    if (!dir || !dir[0]) return false;
    char tmp[MAX_PATH];
    snprintf(tmp, sizeof(tmp), "%s/extras/mods", dir);
    if (zp_dir_exists(tmp)) return true;
    snprintf(tmp, sizeof(tmp), "%s/extras/zulauncher.ini", dir);
    return zp_file_exists_plain(tmp);
}

static void zp_refresh_zulauncher_patch_from_ini(void) {
    if (!g_zulauncher_detected || !g_zulauncher_root[0]) return;
    const char *env_patch = getenv("ZULAUNCHER_PATCH");
    if (env_patch && env_patch[0]) {
        strncpy(g_zulauncher_patch, env_patch, sizeof(g_zulauncher_patch) - 1);
        g_zulauncher_patch[sizeof(g_zulauncher_patch) - 1] = '\0';
        return;
    }
    char ini_path[MAX_PATH];
    snprintf(ini_path, sizeof(ini_path), "%s/extras/zulauncher.ini", g_zulauncher_root);
    if (zp_file_exists_plain(ini_path)) {
        char buf[128] = {0};
        GetPrivateProfileStringA("ZuLauncher", "SelectedPatch", "", buf, sizeof(buf), ini_path);
        strncpy(g_zulauncher_patch, buf, sizeof(g_zulauncher_patch) - 1);
        g_zulauncher_patch[sizeof(g_zulauncher_patch) - 1] = '\0';
    }
}

void zp_detect_zulauncher_host(void) {
    g_zulauncher_detected = false;
    g_zulauncher_root[0] = '\0';

    /* Priority 1: ZULAUNCHER_ROOT environment variable */
    const char *env_root = getenv("ZULAUNCHER_ROOT");
    if (env_root && env_root[0]) {
        char cand[MAX_PATH];
        strncpy(cand, env_root, sizeof(cand) - 1);
        cand[sizeof(cand) - 1] = '\0';
        zp_trim_trailing_slashes(cand);
        if (is_valid_zl_root(cand)) {
            strncpy(g_zulauncher_root, cand, sizeof(g_zulauncher_root) - 1);
            g_zulauncher_root[sizeof(g_zulauncher_root) - 1] = '\0';
            g_zulauncher_detected = true;
        }
    }

    /* Priority 2: climb up from executable directory up to 4 levels */
    if (!g_zulauncher_detected) {
        char cur[MAX_PATH] = {0};
        GetModuleFileNameA(NULL, cur, sizeof(cur));
        zp_parent_dir(cur, cur, sizeof(cur));
        for (int depth = 0; depth < 5 && cur[0]; ++depth) {
            if (is_valid_zl_root(cur)) {
                strncpy(g_zulauncher_root, cur, sizeof(g_zulauncher_root) - 1);
                g_zulauncher_root[sizeof(g_zulauncher_root) - 1] = '\0';
                g_zulauncher_detected = true;
                break;
            }
            char next[MAX_PATH] = {0};
            zp_parent_dir(cur, next, sizeof(next));
            if (!next[0] || _stricmp(next, cur) == 0) break;
            strncpy(cur, next, sizeof(cur) - 1);
            cur[sizeof(cur) - 1] = '\0';
        }
    }

    if (g_zulauncher_detected) {
        zp_refresh_zulauncher_patch_from_ini();
    } else {
        g_zulauncher_patch[0] = '\0';
    }
}

static int compare_mod_names_qsort(const void *a, const void *b) {
    return _stricmp((const char *)a, (const char *)b);
}

int zp_list_zulauncher_mods(char out_names[][128], int max_items) {
    if (!out_names || max_items <= 0 || !g_zulauncher_detected || !g_zulauncher_root[0]) return 0;
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s/extras/mods/*", g_zulauncher_root);
    WIN32_FIND_DATAA fd;
    memset(&fd, 0, sizeof(fd));
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int count = 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (count >= max_items) break;
        strncpy(out_names[count], fd.cFileName, 127);
        out_names[count][127] = '\0';
        count++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (count > 1) {
        qsort(out_names, (size_t)count, 128, compare_mod_names_qsort);
    }
    return count;
}

void zp_apply_zuma_link_state(void) {
    g_zuma_root_dir[0] = '\0';
    g_zuma_levels_dir[0] = '\0';
    g_has_zuma_dir = false;

    if (g_zulauncher_detected) {
        zp_refresh_zulauncher_patch_from_ini();
    }

    if (g_zulauncher_detected && g_zuma_link_mode == ZUMA_LINK_ZULAUNCHER) {
        bool used_mod = false;
        if (g_zulauncher_mod[0]) {
            char mod_dir[MAX_PATH];
            snprintf(mod_dir, sizeof(mod_dir), "%s/extras/mods/%s", g_zulauncher_root, g_zulauncher_mod);
            if (zp_dir_exists(mod_dir)) {
                strncpy(g_zuma_root_dir, mod_dir, sizeof(g_zuma_root_dir) - 1);
                g_zuma_root_dir[sizeof(g_zuma_root_dir) - 1] = '\0';
                char mod_xml[MAX_PATH];
                snprintf(mod_xml, sizeof(mod_xml), "%s/levels/levels.xml", mod_dir);
                if (zp_file_exists_plain(mod_xml)) {
                    snprintf(g_zuma_levels_dir, sizeof(g_zuma_levels_dir), "%s/levels", mod_dir);
                    g_has_zuma_dir = true;
                } else {
                    char base_xml[MAX_PATH];
                    snprintf(base_xml, sizeof(base_xml), "%s/levels/levels.xml", g_zulauncher_root);
                    if (zp_file_exists_plain(base_xml)) {
                        snprintf(g_zuma_levels_dir, sizeof(g_zuma_levels_dir), "%s/levels", g_zulauncher_root);
                        g_has_zuma_dir = true;
                    }
                }
                used_mod = true;
            }
        }
        if (!used_mod) {
            g_zulauncher_mod[0] = '\0';
            strncpy(g_zuma_root_dir, g_zulauncher_root, sizeof(g_zuma_root_dir) - 1);
            g_zuma_root_dir[sizeof(g_zuma_root_dir) - 1] = '\0';
            snprintf(g_zuma_levels_dir, sizeof(g_zuma_levels_dir), "%s/levels", g_zulauncher_root);
            char base_xml[MAX_PATH];
            snprintf(base_xml, sizeof(base_xml), "%s/levels.xml", g_zuma_levels_dir);
            g_has_zuma_dir = zp_file_exists_plain(base_xml);
        }
    } else {
        g_zuma_link_mode = ZUMA_LINK_EXTERNAL;
        if (g_zuma_ext_levels_dir[0]) {
            strncpy(g_zuma_levels_dir, g_zuma_ext_levels_dir, sizeof(g_zuma_levels_dir) - 1);
            g_zuma_levels_dir[sizeof(g_zuma_levels_dir) - 1] = '\0';
            char xml_check[MAX_PATH];
            snprintf(xml_check, sizeof(xml_check), "%s/levels.xml", g_zuma_levels_dir);
            g_has_zuma_dir = zp_file_exists_plain(xml_check);
        }
        if (g_zuma_ext_root_dir[0]) {
            strncpy(g_zuma_root_dir, g_zuma_ext_root_dir, sizeof(g_zuma_root_dir) - 1);
            g_zuma_root_dir[sizeof(g_zuma_root_dir) - 1] = '\0';
        } else if (g_zuma_ext_levels_dir[0]) {
            zp_parent_dir(g_zuma_ext_levels_dir, g_zuma_root_dir, sizeof(g_zuma_root_dir));
        }
    }
}

static void add_unique_root(char out_roots[][MAX_PATH], int *count, int max_roots, const char *path) {
    if (!path || !path[0] || *count >= max_roots) return;
    char norm[MAX_PATH];
    strncpy(norm, path, sizeof(norm) - 1);
    norm[sizeof(norm) - 1] = '\0';
    zp_trim_trailing_slashes(norm);
    if (!norm[0]) return;
    for (int i = 0; i < *count; ++i) {
        if (_stricmp(out_roots[i], norm) == 0) return;
    }
    strncpy(out_roots[*count], norm, MAX_PATH - 1);
    out_roots[*count][MAX_PATH - 1] = '\0';
    (*count)++;
}

int zp_get_zuma_search_roots(char out_roots[][MAX_PATH], int max_roots) {
    if (!out_roots || max_roots <= 0) return 0;
    int count = 0;
    if (g_zulauncher_detected && g_zuma_link_mode == ZUMA_LINK_ZULAUNCHER) {
        if (g_zulauncher_mod[0]) {
            char mod_dir[MAX_PATH];
            snprintf(mod_dir, sizeof(mod_dir), "%s/extras/mods/%s", g_zulauncher_root, g_zulauncher_mod);
            if (zp_dir_exists(mod_dir)) {
                add_unique_root(out_roots, &count, max_roots, mod_dir);
            }
        }
        if (g_zulauncher_patch[0]) {
            char patch_dir[MAX_PATH];
            snprintf(patch_dir, sizeof(patch_dir), "%s/extras/patch/%s", g_zulauncher_root, g_zulauncher_patch);
            if (zp_dir_exists(patch_dir)) {
                add_unique_root(out_roots, &count, max_roots, patch_dir);
            }
        }
        add_unique_root(out_roots, &count, max_roots, g_zulauncher_root);
    } else {
        if (g_zuma_root_dir[0]) {
            add_unique_root(out_roots, &count, max_roots, g_zuma_root_dir);
        }
        if (g_zuma_levels_dir[0]) {
            char parent[MAX_PATH];
            zp_parent_dir(g_zuma_levels_dir, parent, sizeof(parent));
            if (parent[0]) add_unique_root(out_roots, &count, max_roots, parent);
        }
    }
    return count;
}

int zp_get_zuma_sub_dirs(const char *subdir_name, char out_dirs[][MAX_PATH], int max_dirs) {
    if (!subdir_name || !out_dirs || max_dirs <= 0) return 0;
    char roots[6][MAX_PATH];
    int nr = zp_get_zuma_search_roots(roots, 6);
    int count = 0;
    for (int i = 0; i < nr && count < max_dirs; ++i) {
        char cand[MAX_PATH];
        snprintf(cand, sizeof(cand), "%s/%s", roots[i], subdir_name);
        if (zp_dir_exists(cand)) {
            strncpy(out_dirs[count], cand, MAX_PATH - 1);
            out_dirs[count][MAX_PATH - 1] = '\0';
            count++;
        }
    }
    return count;
}

void zp_format_active_zuma_summary(char *out_buf, size_t max_len) {
    if (!out_buf || max_len == 0) return;
    if (g_zulauncher_detected && g_zuma_link_mode == ZUMA_LINK_ZULAUNCHER) {
        const char *mname = g_zulauncher_mod[0] ? g_zulauncher_mod : "Vanilla Base";
        if (g_zulauncher_patch[0]) {
            snprintf(out_buf, max_len, "Active: %s (+ Patch: %s)", mname, g_zulauncher_patch);
        } else {
            snprintf(out_buf, max_len, "Active: %s", mname);
        }
    } else if (g_zuma_levels_dir[0]) {
        snprintf(out_buf, max_len, "%s", g_zuma_levels_dir);
    } else {
        snprintf(out_buf, max_len, "(No Zuma folder configured)");
    }
}

static bool get_zuma_sub_dir(const char *subdir_name, char *out_dir, size_t max_len) {
    if (!subdir_name || !out_dir || max_len == 0) return false;
    char dirs[4][MAX_PATH];
    int nd = zp_get_zuma_sub_dirs(subdir_name, dirs, 4);
    if (nd > 0) {
        strncpy(out_dir, dirs[0], max_len - 1);
        out_dir[max_len - 1] = '\0';
        return true;
    }

    char candidate[MAX_PATH];
    if (g_zuma_root_dir[0] != '\0') {
        snprintf(candidate, sizeof(candidate), "%s/%s", g_zuma_root_dir, subdir_name);
        if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) {
            strncpy(out_dir, candidate, max_len - 1);
            out_dir[max_len - 1] = '\0';
            return true;
        }
    }

    if (g_zuma_levels_dir[0] != '\0') {
        snprintf(candidate, sizeof(candidate), "%s/../%s", g_zuma_levels_dir, subdir_name);
        if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) {
            strncpy(out_dir, candidate, max_len - 1);
            out_dir[max_len - 1] = '\0';
            return true;
        }

        snprintf(candidate, sizeof(candidate), "%s/%s", g_zuma_levels_dir, subdir_name);
        if (GetFileAttributesA(candidate) != INVALID_FILE_ATTRIBUTES) {
            strncpy(out_dir, candidate, max_len - 1);
            out_dir[max_len - 1] = '\0';
            return true;
        }
    }

    return false;
}

bool get_zuma_images_dir(char *out_dir, size_t max_len) {
    return get_zuma_sub_dir("images", out_dir, max_len);
}

bool get_zuma_properties_dir(char *out_dir, size_t max_len) {
    return get_zuma_sub_dir("properties", out_dir, max_len);
}

bool load_zuma_game_image_with_alpha(const char *images_dir, const char *base_name, const char *alpha_name, CanvasImage *out_img) {
    if (!images_dir || !base_name || !out_img) return false;

    static const char *exts[] = { "gif", "png", "jpg", "jpeg", "bmp" };
    char base_path[MAX_PATH] = {0};
    bool base_found = false;

    for (int e = 0; e < 5; ++e) {
        snprintf(base_path, sizeof(base_path), "%s\\%s.%s", images_dir, base_name, exts[e]);
        if (GetFileAttributesA(base_path) != INVALID_FILE_ATTRIBUTES) {
            base_found = true;
            break;
        }
    }

    if (!base_found) {
        char lower_name[64];
        strncpy(lower_name, base_name, sizeof(lower_name) - 1);
        lower_name[sizeof(lower_name) - 1] = '\0';
        for (char *c = lower_name; *c; ++c) *c = (char)tolower((unsigned char)*c);
        for (int e = 0; e < 5; ++e) {
            snprintf(base_path, sizeof(base_path), "%s\\%s.%s", images_dir, lower_name, exts[e]);
            if (GetFileAttributesA(base_path) != INVALID_FILE_ATTRIBUTES) {
                base_found = true;
                break;
            }
        }
    }

    if (!base_found) return false;

    if (!image_load_from_file(base_path, out_img)) {
        return false;
    }

    /* Build ordered unique alpha search directories: images_dir first,
     * then imagescustomres -> images -> cached_images across all Zuma search roots. */
    char alpha_dirs[20][MAX_PATH];
    int n_alpha_dirs = 0;
    {
        strncpy(alpha_dirs[n_alpha_dirs], images_dir, MAX_PATH - 1);
        alpha_dirs[n_alpha_dirs][MAX_PATH - 1] = '\0';
        n_alpha_dirs++;

        char roots[6][MAX_PATH];
        int nr = zp_get_zuma_search_roots(roots, 6);
        static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
        for (int r = 0; r < nr && n_alpha_dirs < 20; ++r) {
            for (int s = 0; s < 3 && n_alpha_dirs < 20; ++s) {
                char cand[MAX_PATH];
                snprintf(cand, sizeof(cand), "%s\\%s", roots[r], k_sub[s]);
                if (!zp_dir_exists(cand)) continue;
                bool dup = false;
                for (int k = 0; k < n_alpha_dirs; ++k) {
                    if (zupather_paths_equal(alpha_dirs[k], cand)) { dup = true; break; }
                }
                if (!dup) {
                    strncpy(alpha_dirs[n_alpha_dirs], cand, MAX_PATH - 1);
                    alpha_dirs[n_alpha_dirs][MAX_PATH - 1] = '\0';
                    n_alpha_dirs++;
                }
            }
        }
    }

    char lower_base[96];
    strncpy(lower_base, base_name, sizeof(lower_base) - 1);
    lower_base[sizeof(lower_base) - 1] = '\0';
    for (char *c = lower_base; *c; ++c) *c = (char)tolower((unsigned char)*c);

    char alpha_path[MAX_PATH] = {0};
    bool alpha_found = false;
    bool used_shared_alpha = false;

    /* Detect native RGBA transparency BEFORE searching fallback directories so a mod's
     * RGBA PNG (e.g. Zuma Luxor Enhanced hole.png / pitcover.png) NEVER pulls Vanilla _Hole.gif. */
    bool has_native_alpha = (!out_img->is_opaque);
    if (has_native_alpha && out_img->bits && out_img->width > 0 && out_img->height > 0) {
        const uint32_t *chk = (const uint32_t *)out_img->bits;
        size_t npx = (size_t)out_img->width * (size_t)out_img->height;
        bool found_trans = false;
        for (size_t i = 0; i < npx; ++i) {
            if ((chk[i] >> 24) < 255u) { found_trans = true; break; }
        }
        if (!found_trans) has_native_alpha = false;
    }
    int scan_limit = has_native_alpha ? 1 : n_alpha_dirs;

    /* 1. Per-file _<base_name>.* (restricted to images_dir when native RGBA alpha is present) */
    for (int d = 0; d < scan_limit && !alpha_found; ++d) {
        for (int e = 0; e < 5 && !alpha_found; ++e) {
            snprintf(alpha_path, sizeof(alpha_path), "%s\\_%s.%s", alpha_dirs[d], base_name, exts[e]);
            if (GetFileAttributesA(alpha_path) != INVALID_FILE_ATTRIBUTES) {
                alpha_found = true;
            }
        }
        if (!alpha_found && strcmp(lower_base, base_name) != 0) {
            for (int e = 0; e < 5 && !alpha_found; ++e) {
                snprintf(alpha_path, sizeof(alpha_path), "%s\\_%s.%s", alpha_dirs[d], lower_base, exts[e]);
                if (GetFileAttributesA(alpha_path) != INVALID_FILE_ATTRIBUTES) {
                    alpha_found = true;
                }
            }
        }
    }

    /* 2. Shared alpha mask (e.g. _ballalpha) */
    CanvasImage mask_img;
    memset(&mask_img, 0, sizeof(CanvasImage));
    bool mask_loaded = false;
    if (alpha_found) {
        mask_loaded = image_load_from_file(alpha_path, &mask_img);
    } else if (alpha_name && alpha_name[0]) {
        char lower_alpha[96];
        strncpy(lower_alpha, alpha_name, sizeof(lower_alpha) - 1);
        lower_alpha[sizeof(lower_alpha) - 1] = '\0';
        for (char *c = lower_alpha; *c; ++c) *c = (char)tolower((unsigned char)*c);

        /* For native RGBA PNGs (e.g. Zuma Luxor Enhanced), only apply shared mask if exact width match inside images_dir */
        char fallback_alpha_path[MAX_PATH] = {0};
        for (int d = 0; d < scan_limit && !mask_loaded; ++d) {
            for (int pass = 0; pass < 2 && !mask_loaded; ++pass) {
                const char *an = (pass == 0) ? alpha_name : lower_alpha;
                if (pass == 1 && strcmp(lower_alpha, alpha_name) == 0) continue;
                for (int e = 0; e < 5 && !mask_loaded; ++e) {
                    char cand[MAX_PATH];
                    snprintf(cand, sizeof(cand), "%s\\%s.%s", alpha_dirs[d], an, exts[e]);
                    if (GetFileAttributesA(cand) == INVALID_FILE_ATTRIBUTES) continue;
                    CanvasImage tmp_m;
                    memset(&tmp_m, 0, sizeof(tmp_m));
                    if (!image_load_from_file(cand, &tmp_m)) continue;
                    if (tmp_m.width == out_img->width) {
                        mask_img = tmp_m;
                        mask_loaded = true;
                        alpha_found = true;
                        used_shared_alpha = true;
                        strncpy(alpha_path, cand, sizeof(alpha_path) - 1);
                        break;
                    }
                    if (!has_native_alpha && !fallback_alpha_path[0]) {
                        strncpy(fallback_alpha_path, cand, sizeof(fallback_alpha_path) - 1);
                    }
                    image_free(&tmp_m);
                }
            }
        }
        if (!mask_loaded && !has_native_alpha && fallback_alpha_path[0]) {
            if (image_load_from_file(fallback_alpha_path, &mask_img)) {
                mask_loaded = true;
                alpha_found = true;
                used_shared_alpha = true;
                strncpy(alpha_path, fallback_alpha_path, sizeof(alpha_path) - 1);
            }
        }
    }

    if (mask_loaded) {
        int bw = out_img->width;
        int bh = out_img->height;
        int mw = mask_img.width;
        int mh = mask_img.height;
        if (bw > 0 && bh > 0 && mw > 0 && mh > 0 && out_img->bits && mask_img.bits) {
            uint32_t *dst_bits = (uint32_t *)out_img->bits;
            const uint32_t *src_mask = (const uint32_t *)mask_img.bits;
            bool need_scale = (mw != bw);
            int cell_h = need_scale
                ? ((mw == mh) ? bw : (int)round((double)mh * (double)bw / (double)mw))
                : mh;
            if (cell_h < 1) cell_h = 1;
            bool any_transparent = false;

            for (int y = 0; y < bh; ++y) {
                for (int x = 0; x < bw; ++x) {
                    uint32_t lum = 255u;
                    if (!need_scale) {
                        int my = y % mh;
                        int mx = x % mw;
                        uint32_t m_px = src_mask[my * mw + mx];
                        uint8_t mb = (uint8_t)(m_px & 0xFF);
                        uint8_t mg = (uint8_t)((m_px >> 8) & 0xFF);
                        uint8_t mr = (uint8_t)((m_px >> 16) & 0xFF);
                        uint8_t ma = (uint8_t)((m_px >> 24) & 0xFF);
                        lum = (uint32_t)((mr * 299 + mg * 587 + mb * 114 + 500) / 1000);
                        if (lum > 255u) lum = 255u;
                        if (ma < 255u) lum = (lum * ma + 127u) / 255u;
                    } else {
                        /* Bilinear sample scaled mask cell (bw x cell_h) -> (mw x mh) */
                        int cy = y % cell_h;
                        float fx = ((float)x + 0.5f) * (float)mw / (float)bw - 0.5f;
                        float fy = ((float)cy + 0.5f) * (float)mh / (float)cell_h - 0.5f;
                        if (fx < 0.0f) fx = 0.0f;
                        if (fy < 0.0f) fy = 0.0f;
                        int x0 = (int)fx; if (x0 >= mw) x0 = mw - 1;
                        int y0 = (int)fy; if (y0 >= mh) y0 = mh - 1;
                        int x1 = (x0 + 1 < mw) ? (x0 + 1) : x0;
                        int y1 = (y0 + 1 < mh) ? (y0 + 1) : y0;
                        float tx = fx - (float)x0; if (tx < 0.0f) tx = 0.0f; if (tx > 1.0f) tx = 1.0f;
                        float ty = fy - (float)y0; if (ty < 0.0f) ty = 0.0f; if (ty > 1.0f) ty = 1.0f;
                        uint32_t p00 = src_mask[y0 * mw + x0];
                        uint32_t p10 = src_mask[y0 * mw + x1];
                        uint32_t p01 = src_mask[y1 * mw + x0];
                        uint32_t p11 = src_mask[y1 * mw + x1];
                        float l00 = ((float)((p00 >> 16) & 0xFF) * 0.299f + (float)((p00 >> 8) & 0xFF) * 0.587f + (float)(p00 & 0xFF) * 0.114f) * ((float)((p00 >> 24) & 0xFF) / 255.0f);
                        float l10 = ((float)((p10 >> 16) & 0xFF) * 0.299f + (float)((p10 >> 8) & 0xFF) * 0.587f + (float)(p10 & 0xFF) * 0.114f) * ((float)((p10 >> 24) & 0xFF) / 255.0f);
                        float l01 = ((float)((p01 >> 16) & 0xFF) * 0.299f + (float)((p01 >> 8) & 0xFF) * 0.587f + (float)(p01 & 0xFF) * 0.114f) * ((float)((p01 >> 24) & 0xFF) / 255.0f);
                        float l11 = ((float)((p11 >> 16) & 0xFF) * 0.299f + (float)((p11 >> 8) & 0xFF) * 0.587f + (float)(p11 & 0xFF) * 0.114f) * ((float)((p11 >> 24) & 0xFF) / 255.0f);
                        float top = l00 + (l10 - l00) * tx;
                        float bot = l01 + (l11 - l01) * tx;
                        int lv = (int)(top + (bot - top) * ty + 0.5f);
                        if (lv < 0) lv = 0; if (lv > 255) lv = 255;
                        lum = (uint32_t)lv;
                    }

                    uint32_t d_px = dst_bits[y * bw + x];
                    uint8_t db = (uint8_t)(d_px & 0xFF);
                    uint8_t dg = (uint8_t)((d_px >> 8) & 0xFF);
                    uint8_t dr = (uint8_t)((d_px >> 16) & 0xFF);
                    uint8_t da = (uint8_t)((d_px >> 24) & 0xFF);

                    uint32_t final_a = (da < 255u) ? ((lum * da + 127u) / 255u) : lum;
                    if (final_a > 255u) final_a = 255u;
                    if (final_a < 255u) any_transparent = true;

                    /* out_img->bits is premultiplied BGRA; scale by lum (not final_a) to avoid double premultiply */
                    uint8_t out_b = (uint8_t)(((uint32_t)db * lum + 127u) / 255u);
                    uint8_t out_g = (uint8_t)(((uint32_t)dg * lum + 127u) / 255u);
                    uint8_t out_r = (uint8_t)(((uint32_t)dr * lum + 127u) / 255u);

                    dst_bits[y * bw + x] = ((uint32_t)final_a << 24) | ((uint32_t)out_r << 16) | ((uint32_t)out_g << 8) | out_b;
                }
            }

            if (any_transparent) {
                out_img->is_opaque = false;
            }
            if (out_img->orig_bits) {
                memcpy(out_img->orig_bits, out_img->bits, (size_t)bw * bh * 4);
            }
            if (out_img->first_frame_bits) {
                memcpy(out_img->first_frame_bits, out_img->bits, (size_t)bw * bh * 4);
            }
        }
        image_free(&mask_img);
    }

    (void)used_shared_alpha;
    return true;
}

typedef struct {
    char stem[96];
    char custom_dir[MAX_PATH];
    int  rows;
} PreviewBallCandidate;

static bool ends_with_ci(const char *s, const char *suffix) {
    size_t sl = strlen(s);
    size_t sufl = strlen(suffix);
    if (sl < sufl) return false;
    return _stricmp(s + (sl - sufl), suffix) == 0;
}

static bool is_ball_image_stem(const char *stem) {
    if (!stem || strlen(stem) < 7) return false;
    if (_strnicmp(stem, "baBall", 6) != 0) return false;
    if (_stricmp(stem, "baBallShadow") == 0) return false;
    if (ends_with_ci(stem, "_alpha") || ends_with_ci(stem, "ballalpha") ||
        ends_with_ci(stem, "_mask") || ends_with_ci(stem, "_shadow")) {
        return false;
    }
    return true;
}

static void normalize_ball_stem_and_subdir(const char *raw_path, char *out_stem, size_t stem_sz, char *out_subdir, size_t sub_sz) {
    if (out_stem && stem_sz > 0) out_stem[0] = '\0';
    if (out_subdir && sub_sz > 0) out_subdir[0] = '\0';
    if (!raw_path || !raw_path[0]) return;

    const char *p1 = strrchr(raw_path, '\\');
    const char *p2 = strrchr(raw_path, '/');
    const char *slash = (p1 && p2) ? ((p1 > p2) ? p1 : p2) : (p1 ? p1 : p2);
    const char *fname = slash ? (slash + 1) : raw_path;

    if (slash && out_subdir && sub_sz > 0) {
        size_t dlen = (size_t)(slash - raw_path);
        if (dlen >= sub_sz) dlen = sub_sz - 1;
        memcpy(out_subdir, raw_path, dlen);
        out_subdir[dlen] = '\0';
        for (size_t i = 0; i < dlen; ++i) {
            if (out_subdir[i] == '/') out_subdir[i] = '\\';
        }
    }

    if (out_stem && stem_sz > 0) {
        strncpy(out_stem, fname, stem_sz - 1);
        out_stem[stem_sz - 1] = '\0';
        char *dot = strrchr(out_stem, '.');
        if (dot && (
            _stricmp(dot, ".gif") == 0 || _stricmp(dot, ".png") == 0 ||
            _stricmp(dot, ".jpg") == 0 || _stricmp(dot, ".jpeg") == 0 ||
            _stricmp(dot, ".bmp") == 0)) {
            *dot = '\0';
        }
    }
}

static bool is_extra_color_ball_stem(const char *stem) {
    static const char *const s_extra[6] = {
        "baBallOrange", "baBallNavy", "baBallCyan", "baBallBlack", "baBallCream", "baBallBrown"
    };
    if (!stem) return false;
    for (int i = 0; i < 6; ++i) {
        if (_stricmp(stem, s_extra[i]) == 0) return true;
    }
    return false;
}

static void add_ball_candidate(PreviewBallCandidate *cands, int *cand_count, const char *stem,
                               const char *custom_dir, int rows, bool allow_override) {
    if (!cands || !cand_count || !is_ball_image_stem(stem)) return;
    for (int i = 0; i < *cand_count; ++i) {
        if (_stricmp(cands[i].stem, stem) == 0) {
            if (allow_override) {
                if (rows > 0) cands[i].rows = rows;
                if (custom_dir && custom_dir[0]) {
                    strncpy(cands[i].custom_dir, custom_dir, MAX_PATH - 1);
                    cands[i].custom_dir[MAX_PATH - 1] = '\0';
                }
            } else {
                if (cands[i].rows <= 1 && rows > 0) cands[i].rows = rows;
                if (cands[i].custom_dir[0] == '\0' && custom_dir && custom_dir[0]) {
                    strncpy(cands[i].custom_dir, custom_dir, MAX_PATH - 1);
                    cands[i].custom_dir[MAX_PATH - 1] = '\0';
                }
            }
            return;
        }
    }
    if (*cand_count >= MAX_PREVIEW_BALL_COLORS) return;
    PreviewBallCandidate *c = &cands[*cand_count];
    memset(c, 0, sizeof(*c));
    strncpy(c->stem, stem, sizeof(c->stem) - 1);
    if (custom_dir && custom_dir[0]) {
        strncpy(c->custom_dir, custom_dir, sizeof(c->custom_dir) - 1);
    }
    c->rows = (rows > 0) ? rows : 1;
    (*cand_count)++;
}

static bool extract_xml_tag_attr(const char *tag_start, const char *tag_end, const char *attr_name, char *out, size_t out_sz) {
    if (!tag_start || !tag_end || !attr_name || !out || out_sz == 0) return false;
    out[0] = '\0';
    size_t alen = strlen(attr_name);
    const char *p = tag_start;
    while (p < tag_end) {
        while (p < tag_end && isspace((unsigned char)*p)) p++;
        if (p >= tag_end) break;
        const char *name_s = p;
        while (p < tag_end && !isspace((unsigned char)*p) && *p != '=' && *p != '>' && *p != '/') p++;
        size_t nlen = (size_t)(p - name_s);
        while (p < tag_end && isspace((unsigned char)*p)) p++;
        if (p < tag_end && *p == '=') {
            p++;
            while (p < tag_end && isspace((unsigned char)*p)) p++;
            char q = 0;
            const char *val_s = p;
            const char *val_e = p;
            if (p < tag_end && (*p == '\"' || *p == '\'')) {
                q = *p++;
                val_s = p;
                while (p < tag_end && *p != q) p++;
                val_e = p;
                if (p < tag_end && *p == q) p++;
            } else {
                while (p < tag_end && !isspace((unsigned char)*p) && *p != '>' && *p != '/') p++;
                val_e = p;
            }
            if (nlen == alen && _strnicmp(name_s, attr_name, alen) == 0) {
                size_t vlen = (size_t)(val_e - val_s);
                if (vlen >= out_sz) vlen = out_sz - 1;
                memcpy(out, val_s, vlen);
                out[vlen] = '\0';
                return true;
            }
        } else if (p < tag_end) {
            p++;
        }
    }
    return false;
}

static void resolve_zuma_rel_dir(const char *rel_dir, char *out_dir, size_t out_sz) {
    if (!out_dir || out_sz == 0) return;
    out_dir[0] = '\0';
    if (!rel_dir || !rel_dir[0]) return;
    char clean_rel[MAX_PATH];
    strncpy(clean_rel, rel_dir, sizeof(clean_rel) - 1);
    clean_rel[sizeof(clean_rel) - 1] = '\0';
    size_t clen = strlen(clean_rel);
    while (clen > 0 && (clean_rel[clen - 1] == '\\' || clean_rel[clen - 1] == '/')) {
        clean_rel[--clen] = '\0';
    }
    if (clean_rel[0] == '\0') return;
    if (get_zuma_sub_dir(clean_rel, out_dir, out_sz)) return;
}

static bool zp_check_single_sidecar_ini(const char *ini_path, const char *token, bool *out_found) {
    if (out_found) *out_found = false;
    FILE *f = fopen(ini_path, "r");
    if (!f) return true;

    char tok_stem[128];
    strncpy(tok_stem, token, sizeof(tok_stem) - 1);
    tok_stem[sizeof(tok_stem) - 1] = '\0';
    size_t tl = strlen(tok_stem);
    if (tl > 4 && _stricmp(tok_stem + tl - 4, ".dll") == 0) {
        tok_stem[tl - 4] = '\0';
    }

    char line[512];
    bool in_sidecars = false;
    bool result = true;
    while (fgets(line, sizeof(line), f)) {
        char *s = line;
        while (*s && isspace((unsigned char)*s)) s++;
        if (*s == '\0' || *s == ';' || *s == '#') continue;
        if (*s == '[') {
            char *rb = strchr(s + 1, ']');
            if (rb) {
                *rb = '\0';
                in_sidecars = (_stricmp(s + 1, "Sidecars") == 0);
            } else {
                in_sidecars = false;
            }
            continue;
        }
        if (!in_sidecars) continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k_end = eq - 1;
        while (k_end >= s && isspace((unsigned char)*k_end)) *k_end-- = '\0';
        char key_stem[128];
        strncpy(key_stem, s, sizeof(key_stem) - 1);
        key_stem[sizeof(key_stem) - 1] = '\0';
        size_t kl = strlen(key_stem);
        if (kl > 4 && _stricmp(key_stem + kl - 4, ".dll") == 0) {
            key_stem[kl - 4] = '\0';
        }
        if (_stricmp(key_stem, tok_stem) == 0) {
            char *val = eq + 1;
            while (*val && isspace((unsigned char)*val)) val++;
            char *v_end = val + strlen(val);
            while (v_end > val && (isspace((unsigned char)v_end[-1]) || v_end[-1] == '\r' || v_end[-1] == '\n')) {
                *--v_end = '\0';
            }
            if (out_found) *out_found = true;
            if (_stricmp(val, "0") == 0 || _stricmp(val, "false") == 0 ||
                _stricmp(val, "off") == 0 || _stricmp(val, "no") == 0) {
                result = false;
            } else {
                result = true;
            }
            break;
        }
    }
    fclose(f);
    return result;
}

static bool zp_file_exists_any_sep(const char *path, bool want_dir) {
    if (!path || !path[0]) return false;
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    bool is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return want_dir ? is_dir : !is_dir;
}

bool zp_is_zuma_module_enabled(const char *root_dir, const char *requires_list) {
    if (!requires_list || !requires_list[0]) return true;
    const char *p = requires_list;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == ';')) p++;
        if (!*p) break;
        const char *ts = p;
        while (*p && !isspace((unsigned char)*p) && *p != ',' && *p != ';') p++;
        size_t tlen = (size_t)(p - ts);
        if (tlen == 0) continue;
        char tok[128];
        if (tlen >= sizeof(tok)) tlen = sizeof(tok) - 1;
        memcpy(tok, ts, tlen);
        tok[tlen] = '\0';

        if (!root_dir || !root_dir[0]) continue;

        char ini_path[MAX_PATH];
        bool found_key = false;
        snprintf(ini_path, sizeof(ini_path), "%s/properties/zucomplexconf.ini", root_dir);
        bool en = zp_check_single_sidecar_ini(ini_path, tok, &found_key);
        if (!found_key) {
            snprintf(ini_path, sizeof(ini_path), "%s/properties/zucomplexconf.inf", root_dir);
            en = zp_check_single_sidecar_ini(ini_path, tok, &found_key);
        }
        if (found_key) {
            if (!en) return false;
            continue;
        }

        char mod_dir[MAX_PATH];
        snprintf(mod_dir, sizeof(mod_dir), "%s/modules", root_dir);
        if (zp_file_exists_any_sep(mod_dir, true)) {
            char dll_p[MAX_PATH];
            snprintf(dll_p, sizeof(dll_p), "%s/modules/%s", root_dir, tok);
            bool has_dll = zp_file_exists_any_sep(dll_p, false);
            if (!has_dll) {
                size_t tl = strlen(tok);
                if (tl <= 4 || _stricmp(tok + tl - 4, ".dll") != 0) {
                    snprintf(dll_p, sizeof(dll_p), "%s/modules/%s.dll", root_dir, tok);
                    has_dll = zp_file_exists_any_sep(dll_p, false);
                }
            }
            if (!has_dll) return false;
        }
    }
    return true;
}

static bool zp_is_zuma_module_enabled_any(char roots[][MAX_PATH], int nr, const char *requires_list) {
    if (!requires_list || !requires_list[0]) return true;
    if (!roots || nr <= 0) return true;
    const char *p = requires_list;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == ';')) p++;
        if (!*p) break;
        const char *ts = p;
        while (*p && !isspace((unsigned char)*p) && *p != ',' && *p != ';') p++;
        size_t tlen = (size_t)(p - ts);
        if (tlen == 0) continue;
        char tok[128];
        if (tlen >= sizeof(tok)) tlen = sizeof(tok) - 1;
        memcpy(tok, ts, tlen);
        tok[tlen] = '\0';

        bool any_explicit = false;
        bool explicit_en = true;
        bool any_modules_dir = false;
        bool found_dll = false;
        for (int r = 0; r < nr; ++r) {
            if (!roots[r][0]) continue;
            char ini_path[MAX_PATH];
            bool found_key = false;
            snprintf(ini_path, sizeof(ini_path), "%s/properties/zucomplexconf.ini", roots[r]);
            bool en = zp_check_single_sidecar_ini(ini_path, tok, &found_key);
            if (!found_key) {
                snprintf(ini_path, sizeof(ini_path), "%s/properties/zucomplexconf.inf", roots[r]);
                en = zp_check_single_sidecar_ini(ini_path, tok, &found_key);
            }
            if (found_key) {
                any_explicit = true;
                if (!en) {
                    return false;
                }
                explicit_en = true;
            }
            char mod_dir[MAX_PATH];
            snprintf(mod_dir, sizeof(mod_dir), "%s/modules", roots[r]);
            if (zp_file_exists_any_sep(mod_dir, true)) {
                any_modules_dir = true;
                char dll_p[MAX_PATH];
                snprintf(dll_p, sizeof(dll_p), "%s/modules/%s", roots[r], tok);
                bool has_dll = zp_file_exists_any_sep(dll_p, false);
                if (!has_dll) {
                    size_t tl = strlen(tok);
                    if (tl <= 4 || _stricmp(tok + tl - 4, ".dll") != 0) {
                        snprintf(dll_p, sizeof(dll_p), "%s/modules/%s.dll", roots[r], tok);
                        has_dll = zp_file_exists_any_sep(dll_p, false);
                    }
                }
                if (has_dll) found_dll = true;
            }
            if (!found_dll) {
                char direct_p[MAX_PATH];
                snprintf(direct_p, sizeof(direct_p), "%s/%s", roots[r], tok);
                if (zp_file_exists_any_sep(direct_p, false)) found_dll = true;
            }
        }
        if (any_explicit) {
            if (!explicit_en) return false;
            continue;
        }
        if (any_modules_dir && !found_dll) {
            return false;
        }
    }
    return true;
}

bool zp_find_resource_manifest_image(
    const char *root_dir,
    const char *name,
    char *out_path, size_t max_path_len,
    char *out_alpha, size_t max_alpha_len,
    char *out_subdir, size_t max_subdir_len,
    int *out_cols, int *out_rows
) {
    if (!name || name[0] == '\0') return false;
    static const char *const k_manifests[2] = {
        "properties/resources_extra.xml",
        "properties/resources.xml"
    };
    for (int m = 0; m < 2; ++m) {
        char full_path[MAX_PATH];
        if (root_dir && root_dir[0]) {
            snprintf(full_path, sizeof(full_path), "%s/%s", root_dir, k_manifests[m]);
        } else {
            snprintf(full_path, sizeof(full_path), "%s", k_manifests[m]);
        }
        FILE *fp = fopen(full_path, "rb");
        if (!fp) continue;
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz <= 0 || sz > 10 * 1024 * 1024) { fclose(fp); continue; }
        char *buf = (char *)malloc((size_t)sz + 1);
        if (!buf) { fclose(fp); continue; }
        size_t rd = fread(buf, 1, (size_t)sz, fp);
        buf[rd] = '\0';
        fclose(fp);

        char cur_idprefix[64] = "IMAGE_";
        char cur_subdir[MAX_PATH] = {0};
        bool res_enabled = true;
        const char *p = buf;
        while (*p) {
            const char *lt = strchr(p, '<');
            if (!lt) break;
            if (strncmp(lt, "<!--", 4) == 0) {
                const char *ce = strstr(lt + 4, "-->");
                p = ce ? (ce + 3) : (lt + 4);
                continue;
            }
            const char *gt = strchr(lt + 1, '>');
            if (!gt) break;

            if (_strnicmp(lt, "</Resources", 11) == 0) {
                res_enabled = true;
                cur_idprefix[0] = '\0';
                strcpy(cur_idprefix, "IMAGE_");
                cur_subdir[0] = '\0';
                p = gt + 1;
                continue;
            }
            if (_strnicmp(lt, "<Resources", 10) == 0 && (isspace((unsigned char)lt[10]) || lt[10] == '/' || lt[10] == '>')) {
                char req[256] = {0};
                extract_xml_tag_attr(lt + 10, gt, "requires", req, sizeof(req));
                res_enabled = zp_is_zuma_module_enabled(root_dir, req);
                strcpy(cur_idprefix, "IMAGE_");
                cur_subdir[0] = '\0';
                p = gt + 1;
                continue;
            }
            if (!res_enabled) {
                p = gt + 1;
                continue;
            }
            if (_strnicmp(lt, "<SetDefaults", 12) == 0 && (isspace((unsigned char)lt[12]) || lt[12] == '/' || lt[12] == '>')) {
                char pre[64] = {0}, dpath[MAX_PATH] = {0};
                if (extract_xml_tag_attr(lt + 12, gt, "idprefix", pre, sizeof(pre))) {
                    strncpy(cur_idprefix, pre, sizeof(cur_idprefix) - 1);
                    cur_idprefix[sizeof(cur_idprefix) - 1] = '\0';
                }
                if (extract_xml_tag_attr(lt + 12, gt, "path", dpath, sizeof(dpath))) {
                    strncpy(cur_subdir, dpath, sizeof(cur_subdir) - 1);
                    cur_subdir[sizeof(cur_subdir) - 1] = '\0';
                }
                p = gt + 1;
                continue;
            }
            if (_strnicmp(lt, "<Image", 6) == 0 && (isspace((unsigned char)lt[6]) || lt[6] == '/' || lt[6] == '>')) {
                char req[256] = {0};
                if (extract_xml_tag_attr(lt + 6, gt, "requires", req, sizeof(req)) &&
                    !zp_is_zuma_module_enabled(root_dir, req)) {
                    p = gt + 1;
                    continue;
                }
                char id_str[128] = {0}, path_str[MAX_PATH] = {0}, alpha_str[MAX_PATH] = {0};
                char cols_str[32] = {0}, rows_str[32] = {0};
                extract_xml_tag_attr(lt + 6, gt, "id", id_str, sizeof(id_str));
                extract_xml_tag_attr(lt + 6, gt, "path", path_str, sizeof(path_str));
                if (!extract_xml_tag_attr(lt + 6, gt, "alphaimage", alpha_str, sizeof(alpha_str))) {
                    if (!extract_xml_tag_attr(lt + 6, gt, "alphapath", alpha_str, sizeof(alpha_str))) {
                        extract_xml_tag_attr(lt + 6, gt, "alphagrid", alpha_str, sizeof(alpha_str));
                    }
                }
                int cols = 1, rows = 1;
                if (extract_xml_tag_attr(lt + 6, gt, "cols", cols_str, sizeof(cols_str))) {
                    int cv = atoi(cols_str);
                    if (cv > 0) cols = cv;
                }
                if (extract_xml_tag_attr(lt + 6, gt, "rows", rows_str, sizeof(rows_str))) {
                    int rv = atoi(rows_str);
                    if (rv > 0) rows = rv;
                }

                bool match = false;
                if (_stricmp(path_str, name) == 0) match = true;
                if (_stricmp(id_str, name) == 0) match = true;
                char prefixed_id[192];
                snprintf(prefixed_id, sizeof(prefixed_id), "%s%s", cur_idprefix, name);
                if (_stricmp(id_str, prefixed_id) == 0) match = true;
                if (_strnicmp(name, "IMAGE_", 6) == 0 && _stricmp(id_str, name + 6) == 0) match = true;

                if (match) {
                    if (out_path && max_path_len > 0) {
                        strncpy(out_path, path_str[0] ? path_str : name, max_path_len - 1);
                        out_path[max_path_len - 1] = '\0';
                    }
                    if (out_alpha && max_alpha_len > 0) {
                        strncpy(out_alpha, alpha_str, max_alpha_len - 1);
                        out_alpha[max_alpha_len - 1] = '\0';
                    }
                    if (out_subdir && max_subdir_len > 0) {
                        strncpy(out_subdir, cur_subdir, max_subdir_len - 1);
                        out_subdir[max_subdir_len - 1] = '\0';
                    }
                    if (out_cols) *out_cols = (cols > 0) ? cols : 1;
                    if (out_rows) *out_rows = (rows > 0) ? rows : 1;
                    free(buf);
                    return true;
                }
            }
            p = gt + 1;
        }
        free(buf);
    }
    return false;
}

static int parse_ball_candidates_from_xml(const char *xml_path,
                                          char all_roots[][MAX_PATH], int all_nr,
                                          bool is_extra_override,
                                          PreviewBallCandidate *cands, int *cand_count) {
    FILE *f = fopen(xml_path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 10 * 1024 * 1024) { fclose(f); return 0; }

    char *buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return 0; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = '\0';
    fclose(f);

    int touched = 0;
    char cur_def_path[MAX_PATH] = {0};
    bool res_enabled = true;
    const char *p = buf;
    while (*p) {
        const char *lt = strchr(p, '<');
        if (!lt) break;
        if (strncmp(lt, "<!--", 4) == 0) {
            const char *ce = strstr(lt + 4, "-->");
            p = ce ? (ce + 3) : (lt + 4);
            continue;
        }
        const char *gt = strchr(lt + 1, '>');
        if (!gt) break;

        if (_strnicmp(lt, "</Resources", 11) == 0) {
            res_enabled = true;
            cur_def_path[0] = '\0';
            p = gt + 1;
            continue;
        }
        if (_strnicmp(lt, "<Resources", 10) == 0 && (isspace((unsigned char)lt[10]) || lt[10] == '/' || lt[10] == '>')) {
            char req[256] = {0};
            extract_xml_tag_attr(lt + 10, gt, "requires", req, sizeof(req));
            res_enabled = zp_is_zuma_module_enabled_any(all_roots, all_nr, req);
            cur_def_path[0] = '\0';
            p = gt + 1;
            continue;
        }
        if (!res_enabled) {
            p = gt + 1;
            continue;
        }

        if (_strnicmp(lt, "<SetDefaults", 12) == 0 && (isspace((unsigned char)lt[12]) || lt[12] == '/' || lt[12] == '>')) {
            char dpath[MAX_PATH];
            if (extract_xml_tag_attr(lt + 12, gt, "path", dpath, sizeof(dpath))) {
                resolve_zuma_rel_dir(dpath, cur_def_path, sizeof(cur_def_path));
            }
        } else if (_strnicmp(lt, "<Image", 6) == 0 && (isspace((unsigned char)lt[6]) || lt[6] == '/' || lt[6] == '>')) {
            char req[256] = {0};
            if (extract_xml_tag_attr(lt + 6, gt, "requires", req, sizeof(req)) &&
                !zp_is_zuma_module_enabled_any(all_roots, all_nr, req)) {
                p = gt + 1;
                continue;
            }
            char raw_path[MAX_PATH];
            if (extract_xml_tag_attr(lt + 6, gt, "path", raw_path, sizeof(raw_path))) {
                char stem[96], rel_sub[MAX_PATH], dir_buf[MAX_PATH];
                normalize_ball_stem_and_subdir(raw_path, stem, sizeof(stem), rel_sub, sizeof(rel_sub));
                if (is_ball_image_stem(stem)) {
                    dir_buf[0] = '\0';
                    if (rel_sub[0]) {
                        resolve_zuma_rel_dir(rel_sub, dir_buf, sizeof(dir_buf));
                    } else if (cur_def_path[0]) {
                        strncpy(dir_buf, cur_def_path, sizeof(dir_buf) - 1);
                        dir_buf[sizeof(dir_buf) - 1] = '\0';
                    }
                    int rows = 1;
                    char rows_str[32];
                    if (extract_xml_tag_attr(lt + 6, gt, "rows", rows_str, sizeof(rows_str))) {
                        int rv = atoi(rows_str);
                        if (rv > 0) rows = rv;
                    }
                    add_ball_candidate(cands, cand_count, stem, dir_buf, rows, is_extra_override);
                    touched++;
                }
            }
        }
        p = gt + 1;
    }

    free(buf);
    return touched;
}

static int canonical_ball_rank(const char *stem) {
    static const char *s_canon[DEFAULT_PREVIEW_BALL_COLORS] = {
        "baBallBlue", "baBallYellow", "baBallRed", "baBallGreen", "baBallPurple", "baBallWhite"
    };
    for (int i = 0; i < DEFAULT_PREVIEW_BALL_COLORS; ++i) {
        if (_stricmp(stem, s_canon[i]) == 0) return i;
    }
    return DEFAULT_PREVIEW_BALL_COLORS;
}

static int compare_natural_ci(const char *a, const char *b) {
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            unsigned long na = 0, nb = 0;
            const char *sa = a, *sb = b;
            while (isdigit((unsigned char)*a)) { na = na * 10 + (unsigned long)(*a - '0'); a++; }
            while (isdigit((unsigned char)*b)) { nb = nb * 10 + (unsigned long)(*b - '0'); b++; }
            if (na != nb) return (na < nb) ? -1 : 1;
            if ((a - sa) != (b - sb)) return ((a - sa) < (b - sb)) ? -1 : 1;
        } else {
            int ca = tolower((unsigned char)*a);
            int cb = tolower((unsigned char)*b);
            if (ca != cb) return (ca < cb) ? -1 : 1;
            a++; b++;
        }
    }
    if (*a == *b) return 0;
    return (*a == '\0') ? -1 : 1;
}

static int compare_ball_candidates_qsort(const void *pa, const void *pb) {
    const PreviewBallCandidate *a = (const PreviewBallCandidate *)pa;
    const PreviewBallCandidate *b = (const PreviewBallCandidate *)pb;
    int ra = canonical_ball_rank(a->stem);
    int rb = canonical_ball_rank(b->stem);
    if (ra != rb) return (ra < rb) ? -1 : 1;
    return compare_natural_ci(a->stem, b->stem);
}

static void scan_ball_dir_candidates(const char *dir_path, PreviewBallCandidate *extra, int *extra_count,
                                     const PreviewBallCandidate *existing, int existing_count) {
    if (!dir_path || !dir_path[0] || !extra || !extra_count) return;
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s\\baBall*.*", dir_path);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const char *dot = strrchr(fd.cFileName, '.');
        if (!dot) continue;
        if (_stricmp(dot, ".gif") != 0 && _stricmp(dot, ".png") != 0 &&
            _stricmp(dot, ".jpg") != 0 && _stricmp(dot, ".jpeg") != 0 &&
            _stricmp(dot, ".bmp") != 0) {
            continue;
        }
        char stem[96];
        normalize_ball_stem_and_subdir(fd.cFileName, stem, sizeof(stem), NULL, 0);
        if (!is_ball_image_stem(stem)) continue;

        bool known = false;
        for (int i = 0; i < existing_count; ++i) {
            if (_stricmp(existing[i].stem, stem) == 0) { known = true; break; }
        }
        if (known) continue;

        add_ball_candidate(extra, extra_count, stem, dir_path, 1, false);
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

static void zp_free_luxor_pyramid_assets(void);

void reload_all_game_assets(void) {
    if (g_has_frog_img) {
        image_free(&g_frog_img);
        g_has_frog_img = false;
    }
    if (g_has_coin_img) {
        image_free(&g_coin_img);
        g_has_coin_img = false;
    }
    g_coin_rows = 1;
    g_coin_cols = 1;
    if (g_has_skull_img) {
        image_free(&g_skull_img);
        g_has_skull_img = false;
    }
    zp_free_luxor_pyramid_assets();
    if (g_has_nebula_img) {
        image_free(&g_nebula_img);
        g_has_nebula_img = false;
    }
    for (int i = 0; i < MAX_PREVIEW_BALL_COLORS; ++i) {
        if (g_has_ball_imgs[i]) {
            image_free(&g_ball_imgs[i]);
            g_has_ball_imgs[i] = false;
        }
        g_ball_rows[i] = 1;
        g_ball_cb_indices[i] = i % COLORBLIND_SYMBOL_COUNT;
    }
    free_colorblind_symbols();
    free_3d_rolling_ball_cache();
    g_preview_ball_color_count = DEFAULT_PREVIEW_BALL_COLORS;

    load_frog_sprite();
    load_coin_sprite();
    load_level_preview_assets();
    load_colorblind_symbols();
}

void zupather_get_coin_frame_dims(int *out_w, int *out_h, int *out_rows, int *out_cols) {
    if (!g_has_coin_img || g_coin_img.width <= 0 || g_coin_img.height <= 0) {
        if (out_w) *out_w = 36;
        if (out_h) *out_h = 36;
        if (out_rows) *out_rows = 1;
        if (out_cols) *out_cols = 1;
        return;
    }
    int cols = (g_coin_cols > 0) ? g_coin_cols : 1;
    int cell_w = g_coin_img.width / cols;
    if (cell_w <= 0) cell_w = g_coin_img.width;
    int rows = (g_coin_rows > 1)
        ? g_coin_rows
        : ((g_coin_img.height > cell_w && cell_w > 0) ? (g_coin_img.height / cell_w) : 1);
    if (rows <= 0) rows = 1;
    int cell_h = g_coin_img.height / rows;
    if (cell_h <= 0) cell_h = g_coin_img.height;
    if (out_w) *out_w = cell_w;
    if (out_h) *out_h = cell_h;
    if (out_rows) *out_rows = rows;
    if (out_cols) *out_cols = cols;
}

void load_frog_sprite(void) {
    if (g_has_frog_img) return;

    /* 1. If enabled, attempt loading from linked Zuma roots (Mod -> Patch -> Vanilla; customres -> images -> cached_images) */
    if (g_use_zuma_assets) {
        static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
        char roots[6][MAX_PATH];
        int nr = zp_get_zuma_search_roots(roots, 6);
        for (int r = 0; r < nr; ++r) {
            for (int s = 0; s < 3; ++s) {
                char dir[MAX_PATH];
                snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                if (!zp_dir_exists(dir)) continue;
                if (load_zuma_game_image_with_alpha(dir, "SMALLFROGonPAD", "_SMALLFROGonPAD", &g_frog_img) ||
                    load_zuma_game_image_with_alpha(dir, "smallfrogonpad", "_smallfrogonpad", &g_frog_img)) {
                    g_has_frog_img = true;
                    return;
                }
            }
        }
    }

    /* 2. Try embedded resource (IDR_SPRITE_FROG) */
    if (image_load_from_resource(IDR_SPRITE_FROG, &g_frog_img)) {
        g_has_frog_img = true;
        return;
    }

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    char frog_path[MAX_PATH];
    snprintf(frog_path, sizeof(frog_path), "%sassets\\media\\SMALLFROGonPAD.png", exe_dir);

    if (image_load_from_file(frog_path, &g_frog_img)) {
        g_has_frog_img = true;
        return;
    }

    if (image_load_from_file("assets\\media\\SMALLFROGonPAD.png", &g_frog_img)) {
        g_has_frog_img = true;
        return;
    }
}

static bool try_load_coin_in_dir(const char *dir, const char *path_stem, const char *alpha_stem, CanvasImage *out_img) {
    if (!dir || !dir[0] || !out_img) return false;
    if (path_stem && path_stem[0]) {
        if (load_zuma_game_image_with_alpha(dir, path_stem, alpha_stem && alpha_stem[0] ? alpha_stem : "_COIN", out_img)) {
            return true;
        }
    }
    return load_zuma_game_image_with_alpha(dir, "COIN", "_COIN", out_img) ||
           load_zuma_game_image_with_alpha(dir, "coin", "_coin", out_img);
}

static void finalize_coin_grid_dims(int manifest_cols, int manifest_rows) {
    int cols = (manifest_cols > 0) ? manifest_cols : 1;
    int cell_w = (cols > 0 && g_coin_img.width > 0) ? (g_coin_img.width / cols) : g_coin_img.width;
    int rows = (manifest_rows > 1)
        ? manifest_rows
        : ((cell_w > 0 && g_coin_img.height > cell_w) ? (g_coin_img.height / cell_w) : 1);
    if (rows <= 0) rows = 1;
    g_coin_cols = cols;
    g_coin_rows = rows;
}

void load_coin_sprite(void) {
    if (g_has_coin_img) return;

    /* 1. If enabled, query dual-manifest (resources_extra.xml -> resources.xml) across all search roots (Mod -> Patch -> Vanilla) */
    if (g_use_zuma_assets) {
        char roots[6][MAX_PATH];
        int nr = zp_get_zuma_search_roots(roots, 6);

        char m_path[MAX_PATH] = {0};
        char m_alpha[MAX_PATH] = {0};
        char m_subdir[MAX_PATH] = {0};
        int m_cols = 1, m_rows = 1;
        bool has_manifest = false;
        for (int r = 0; r < nr && !has_manifest; ++r) {
            has_manifest = zp_find_resource_manifest_image(
                roots[r], "COIN",
                m_path, sizeof(m_path),
                m_alpha, sizeof(m_alpha),
                m_subdir, sizeof(m_subdir),
                &m_cols, &m_rows
            );
        }
        char path_stem[96] = {0};
        char path_sub[MAX_PATH] = {0};
        if (has_manifest && m_path[0]) {
            normalize_ball_stem_and_subdir(m_path, path_stem, sizeof(path_stem), path_sub, sizeof(path_sub));
        }

        const char *rel_sub = path_sub[0] ? path_sub : (m_subdir[0] ? m_subdir : "");
        static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
        for (int r = 0; r < nr; ++r) {
            char dir[MAX_PATH];
            /* imagescustomres */
            snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[0]);
            if (zp_dir_exists(dir) && try_load_coin_in_dir(dir, path_stem, m_alpha, &g_coin_img)) {
                g_has_coin_img = true;
                finalize_coin_grid_dims(m_cols, m_rows);
                return;
            }
            /* manifest subdir */
            if (rel_sub[0]) {
                snprintf(dir, sizeof(dir), "%s/%s", roots[r], rel_sub);
                if (zp_dir_exists(dir) && try_load_coin_in_dir(dir, path_stem, m_alpha, &g_coin_img)) {
                    g_has_coin_img = true;
                    finalize_coin_grid_dims(m_cols, m_rows);
                    return;
                }
            }
            /* images, cached_images */
            for (int s = 1; s < 3; ++s) {
                snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                if (zp_dir_exists(dir) && try_load_coin_in_dir(dir, path_stem, m_alpha, &g_coin_img)) {
                    g_has_coin_img = true;
                    finalize_coin_grid_dims(m_cols, m_rows);
                    return;
                }
            }
        }
    }

    /* 2. Try embedded resource (IDR_SPRITE_COIN) */
    if (image_load_from_resource(IDR_SPRITE_COIN, &g_coin_img)) {
        g_has_coin_img = true;
        finalize_coin_grid_dims(1, 1);
        return;
    }

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    char coin_path[MAX_PATH];
    snprintf(coin_path, sizeof(coin_path), "%sassets\\media\\COIN.png", exe_dir);

    if (image_load_from_file(coin_path, &g_coin_img)) {
        g_has_coin_img = true;
        finalize_coin_grid_dims(1, 1);
        return;
    }

    if (image_load_from_file("assets\\media\\COIN.png", &g_coin_img)) {
        g_has_coin_img = true;
        finalize_coin_grid_dims(1, 1);
        return;
    }
}

void free_cutout(LevelCutout *co) {
    if (!co) return;
    if (co->has_img) {
        image_free(&co->img);
        co->has_img = false;
    }
    if (co->hdc_mask_light) { DeleteDC(co->hdc_mask_light); co->hdc_mask_light = NULL; }
    if (co->hbm_mask_light) { DeleteObject(co->hbm_mask_light); co->hbm_mask_light = NULL; }
    if (co->hdc_mask_dark)  { DeleteDC(co->hdc_mask_dark);  co->hdc_mask_dark = NULL; }
    if (co->hbm_mask_dark)  { DeleteObject(co->hbm_mask_dark);  co->hbm_mask_dark = NULL; }
    co->mask_light_bits = NULL;
    co->mask_dark_bits = NULL;
    co->mask_w = 0;
    co->mask_h = 0;
    co->mask_dirty_light = false;
    co->mask_dirty_dark = false;
}

void free_sprite(LevelSprite *sp) {
    if (!sp) return;
    if (sp->has_img) {
        image_free(&sp->img);
        sp->has_img = false;
    }
}

void free_bgalpha(LevelBackgroundAlpha *ba) {
    if (!ba) return;
    if (ba->hdc_mask_light) { DeleteDC(ba->hdc_mask_light); ba->hdc_mask_light = NULL; }
    if (ba->hbm_mask_light) { DeleteObject(ba->hbm_mask_light); ba->hbm_mask_light = NULL; }
    if (ba->hdc_mask_dark)  { DeleteDC(ba->hdc_mask_dark);  ba->hdc_mask_dark = NULL; }
    if (ba->hbm_mask_dark)  { DeleteObject(ba->hbm_mask_dark);  ba->hbm_mask_dark = NULL; }
    ba->mask_light_bits = NULL;
    ba->mask_dark_bits = NULL;
    ba->mask_w = 0;
    ba->mask_h = 0;
    ba->mask_dirty_light = false;
    ba->mask_dirty_dark = false;
    if (ba->has_img) {
        image_free(&ba->img);
        ba->has_img = false;
    }
}

static bool zp_is_auto_indexed_name(const char *name, const char *prefix) {
    if (!name || !name[0]) return true;
    if (!prefix || !prefix[0]) return false;
    size_t plen = strlen(prefix);
    if (_strnicmp(name, prefix, plen) != 0) return false;
    const char *tail = name + plen;
    if (!*tail) return true;
    for (const char *p = tail; *p; ++p) {
        if (!isdigit((unsigned char)*p)) return false;
    }
    return true;
}

static bool zp_files_identical_bytes(const char *path_a, const char *path_b) {
    if (!path_a || !path_a[0] || !path_b || !path_b[0]) return false;
    FILE *fa = fopen(path_a, "rb");
    FILE *fb = fopen(path_b, "rb");
    if (!fa || !fb) {
        if (fa) fclose(fa);
        if (fb) fclose(fb);
        return false;
    }
    fseek(fa, 0, SEEK_END);
    long sza = ftell(fa);
    fseek(fb, 0, SEEK_END);
    long szb = ftell(fb);
    if (sza <= 0 || sza != szb) {
        fclose(fa);
        fclose(fb);
        return false;
    }
    rewind(fa);
    rewind(fb);
    uint8_t bufa[16384];
    uint8_t bufb[16384];
    bool same = true;
    size_t n1, n2;
    while ((n1 = fread(bufa, 1, sizeof(bufa), fa)) > 0) {
        n2 = fread(bufb, 1, n1, fb);
        if (n1 != n2 || memcmp(bufa, bufb, n1) != 0) {
            same = false;
            break;
        }
    }
    fclose(fa);
    fclose(fb);
    return same;
}

static bool zp_same_unresized_source(
    const char *path_a, const CanvasImage *img_a, bool has_a,
    const char *path_b, const CanvasImage *img_b, bool has_b
) {
    if (has_a && has_b && img_a && img_b &&
        (img_a->width != img_b->width || img_a->height != img_b->height || img_a->frame_count != img_b->frame_count)) {
        return false;
    }
    bool ra = (has_a && img_a && (img_a->orig_bits || img_a->webp_ctx) &&
               (img_a->width != img_a->orig_width || img_a->height != img_a->orig_height));
    bool rb = (has_b && img_b && (img_b->orig_bits || img_b->webp_ctx) &&
               (img_b->width != img_b->orig_width || img_b->height != img_b->orig_height));
    if (ra || rb) return false;

    if (path_a && path_a[0] && path_b && path_b[0]) {
        if (zupather_paths_equal(path_a, path_b)) return true;
        if (zp_files_identical_bytes(path_a, path_b)) return true;
    }
    if (has_a && has_b && img_a && img_b && img_a->bits && img_b->bits &&
        img_a->frame_count <= 1 && img_b->frame_count <= 1 &&
        img_a->width > 0 && img_a->height > 0) {
        size_t bytes = (size_t)img_a->width * (size_t)img_a->height * 4;
        if (memcmp(img_a->bits, img_b->bits, bytes) == 0) return true;
    }
    return false;
}

static bool zp_cutout_name_used_elsewhere(int self_idx, const char *cand) {
    for (int j = 0; j < g_cutout_count; ++j) {
        if (j != self_idx && g_cutouts[j].image_name[0] && _stricmp(g_cutouts[j].image_name, cand) == 0) {
            return true;
        }
    }
    return false;
}

static bool zp_sprite_name_used_elsewhere(int self_idx, const char *cand) {
    for (int j = 0; j < g_sprite_count; ++j) {
        if (j != self_idx && g_sprites[j].image_name[0] && _stricmp(g_sprites[j].image_name, cand) == 0) {
            return true;
        }
    }
    return false;
}

static bool zp_bgalpha_name_used_elsewhere(int self_idx, const char *cand) {
    for (int j = 0; j < g_bg_alpha_count; ++j) {
        if (j != self_idx && g_bg_alphas[j].image_name[0] && _stricmp(g_bg_alphas[j].image_name, cand) == 0) {
            return true;
        }
    }
    return false;
}

static void zp_extract_local_stem_from_custom(const char *raw_path, const char *fallback, bool strip_underscore, char *out, size_t out_sz) {
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!raw_path || !raw_path[0]) {
        snprintf(out, out_sz, "%s", (fallback && fallback[0]) ? fallback : "asset");
        return;
    }
    const char *p1 = strrchr(raw_path, '/');
    const char *p2 = strrchr(raw_path, '\\');
    const char *bn = (p1 && p2) ? (p1 > p2 ? p1 + 1 : p2 + 1)
                   : (p1 ? p1 + 1 : (p2 ? p2 + 1 : raw_path));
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
    size_t d = 0;
    for (size_t i = 0; raw[i] && d + 1 < out_sz; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (isalnum(c) || c == '_' || c == '-') out[d++] = (char)c;
        else out[d++] = '_';
    }
    out[d] = '\0';
    if (!out[0]) {
        snprintf(out, out_sz, "%s", (fallback && fallback[0]) ? fallback : "asset");
    }
}

void sync_cutout_image_names(void) {
    /* 0. Localize any resolved external custom paths into unique bare local names */
    char orig_custom[MAX_CUTOUTS][128];
    memset(orig_custom, 0, sizeof(orig_custom));
    for (int i = 0; i < g_cutout_count; ++i) {
        if (!zupather_is_custom_asset_path(g_cutouts[i].image_name)) continue;
        const char *pi = g_cutouts[i].source_filepath[0] ? g_cutouts[i].source_filepath : g_cutouts[i].img.filepath;
        bool has_media = (g_cutouts[i].has_img && g_cutouts[i].img.hbm) ||
                         (pi[0] && GetFileAttributesA(pi) != INVALID_FILE_ATTRIBUTES);
        if (!has_media) continue;
        snprintf(orig_custom[i], sizeof(orig_custom[i]), "%s", g_cutouts[i].image_name);

        bool matched = false;
        for (int j = 0; j < i; ++j) {
            if (orig_custom[j][0] && _stricmp(orig_custom[j], orig_custom[i]) == 0 &&
                !zupather_is_custom_asset_path(g_cutouts[j].image_name)) {
                snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", g_cutouts[j].image_name);
                matched = true;
                break;
            }
            if (!g_cutouts[j].image_name[0] || zupather_is_custom_asset_path(g_cutouts[j].image_name)) continue;
            const char *pj = g_cutouts[j].source_filepath[0] ? g_cutouts[j].source_filepath : g_cutouts[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_cutouts[i].img, g_cutouts[i].has_img, pj, &g_cutouts[j].img, g_cutouts[j].has_img)) {
                snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", g_cutouts[j].image_name);
                matched = true;
                break;
            }
        }
        if (matched) continue;

        char base_stem[128];
        zp_extract_local_stem_from_custom(orig_custom[i], "tunnel", true, base_stem, sizeof(base_stem));
        char cand[128];
        snprintf(cand, sizeof(cand), "%s", base_stem);
        int suf = 2;
        while (zp_cutout_name_used_elsewhere(i, cand)) {
            snprintf(cand, sizeof(cand), "%s%d", base_stem, suf++);
        }
        snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", cand);
    }

    /* 1. Unify already-named auto-indexed cutouts if their underlying image bytes/pixels match */
    for (int i = 0; i < g_cutout_count; ++i) {
        if (!g_cutouts[i].image_name[0] || zupather_is_custom_asset_path(g_cutouts[i].image_name)) continue;
        if (!zp_is_auto_indexed_name(g_cutouts[i].image_name, "tunnel")) continue;
        const char *pi = g_cutouts[i].source_filepath[0] ? g_cutouts[i].source_filepath : g_cutouts[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_cutouts[j].image_name[0] || zupather_is_custom_asset_path(g_cutouts[j].image_name)) continue;
            if (_stricmp(g_cutouts[i].image_name, g_cutouts[j].image_name) == 0) break;
            const char *pj = g_cutouts[j].source_filepath[0] ? g_cutouts[j].source_filepath : g_cutouts[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_cutouts[i].img, g_cutouts[i].has_img, pj, &g_cutouts[j].img, g_cutouts[j].has_img)) {
                snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", g_cutouts[j].image_name);
                break;
            }
        }
    }

    /* 2. Reuse existing name from earlier cutout sharing same unresized source file */
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].image_name[0]) continue;
        const char *pi = g_cutouts[i].source_filepath[0] ? g_cutouts[i].source_filepath : g_cutouts[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_cutouts[j].image_name[0]) continue;
            const char *pj = g_cutouts[j].source_filepath[0] ? g_cutouts[j].source_filepath : g_cutouts[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_cutouts[i].img, g_cutouts[i].has_img, pj, &g_cutouts[j].img, g_cutouts[j].has_img)) {
                snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", g_cutouts[j].image_name);
                break;
            }
        }
    }

    /* 2. Count unique unnamed groups + existing named count */
    int unique_total = 0;
    for (int i = 0; i < g_cutout_count; ++i) {
        const char *pi = g_cutouts[i].source_filepath[0] ? g_cutouts[i].source_filepath : g_cutouts[i].img.filepath;
        bool dup = false;
        for (int j = 0; j < i; ++j) {
            if (g_cutouts[i].image_name[0] && g_cutouts[j].image_name[0] &&
                _stricmp(g_cutouts[i].image_name, g_cutouts[j].image_name) == 0) {
                dup = true; break;
            }
            const char *pj = g_cutouts[j].source_filepath[0] ? g_cutouts[j].source_filepath : g_cutouts[j].img.filepath;
            if (!g_cutouts[i].image_name[0] && !g_cutouts[j].image_name[0] &&
                zp_same_unresized_source(pi, &g_cutouts[i].img, g_cutouts[i].has_img, pj, &g_cutouts[j].img, g_cutouts[j].has_img)) {
                dup = true; break;
            }
        }
        if (!dup) unique_total++;
    }

    int seq = 1;
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].image_name[0]) continue;
        const char *pi = g_cutouts[i].source_filepath[0] ? g_cutouts[i].source_filepath : g_cutouts[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_cutouts[j].image_name[0]) continue;
            const char *pj = g_cutouts[j].source_filepath[0] ? g_cutouts[j].source_filepath : g_cutouts[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_cutouts[i].img, g_cutouts[i].has_img, pj, &g_cutouts[j].img, g_cutouts[j].has_img)) {
                snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", g_cutouts[j].image_name);
                break;
            }
        }
        if (g_cutouts[i].image_name[0]) continue;
        char cand[128];
        if (unique_total <= 1 && !zp_cutout_name_used_elsewhere(i, "tunnel")) {
            snprintf(cand, sizeof(cand), "tunnel");
        } else {
            do {
                snprintf(cand, sizeof(cand), "tunnel%d", seq++);
            } while (zp_cutout_name_used_elsewhere(i, cand));
        }
        snprintf(g_cutouts[i].image_name, sizeof(g_cutouts[i].image_name), "%s", cand);
    }
}

void sync_sprite_image_names(void) {
    /* 0. Localize any resolved external custom paths into unique bare local names */
    char orig_custom[MAX_SPRITES][128];
    memset(orig_custom, 0, sizeof(orig_custom));
    for (int i = 0; i < g_sprite_count; ++i) {
        if (!zupather_is_custom_asset_path(g_sprites[i].image_name)) continue;
        const char *pi = g_sprites[i].source_filepath[0] ? g_sprites[i].source_filepath : g_sprites[i].img.filepath;
        bool has_media = (g_sprites[i].has_img && g_sprites[i].img.hbm) ||
                         (pi[0] && GetFileAttributesA(pi) != INVALID_FILE_ATTRIBUTES);
        if (!has_media) continue;
        snprintf(orig_custom[i], sizeof(orig_custom[i]), "%s", g_sprites[i].image_name);
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);

        bool matched = false;
        for (int j = 0; j < i; ++j) {
            if (orig_custom[j][0] && _stricmp(orig_custom[j], orig_custom[i]) == 0 &&
                !zupather_is_custom_asset_path(g_sprites[j].image_name)) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                matched = true;
                break;
            }
            bool is_ov_j = (overlay_effective_pri(g_sprites[j].pri) >= 10);
            if (is_ov_i != is_ov_j) continue;
            if (!g_sprites[j].image_name[0] || zupather_is_custom_asset_path(g_sprites[j].image_name)) continue;
            const char *pj = g_sprites[j].source_filepath[0] ? g_sprites[j].source_filepath : g_sprites[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_sprites[i].img, g_sprites[i].has_img, pj, &g_sprites[j].img, g_sprites[j].has_img)) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                matched = true;
                break;
            }
        }
        if (matched) continue;

        if (is_ov_i) {
            /* Overlays (pri >= 10) always use clean standardized overlay / overlay1..N naming */
            g_sprites[i].image_name[0] = '\0';
        } else {
            char base_stem[128];
            zp_extract_local_stem_from_custom(orig_custom[i], "sprite", true, base_stem, sizeof(base_stem));
            char cand[128];
            snprintf(cand, sizeof(cand), "%s", base_stem);
            int suf = 2;
            while (zp_sprite_name_used_elsewhere(i, cand)) {
                snprintf(cand, sizeof(cand), "%s%d", base_stem, suf++);
            }
            snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", cand);
        }
    }

    /* 1. Clear auto-indexed names from the wrong pri category (pri >= 10 must be overlay*, pri < 10 must be sprite*) */
    for (int i = 0; i < g_sprite_count; ++i) {
        if (!g_sprites[i].image_name[0] || zupather_is_custom_asset_path(g_sprites[i].image_name)) continue;
        bool is_ov = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        if (is_ov && zp_is_auto_indexed_name(g_sprites[i].image_name, "sprite")) {
            g_sprites[i].image_name[0] = '\0';
        } else if (!is_ov && zp_is_auto_indexed_name(g_sprites[i].image_name, "overlay")) {
            g_sprites[i].image_name[0] = '\0';
        }
    }

    /* 1b. Unify already-named auto-indexed sprites/overlays if underlying image bytes/pixels match */
    for (int i = 0; i < g_sprite_count; ++i) {
        if (!g_sprites[i].image_name[0] || zupather_is_custom_asset_path(g_sprites[i].image_name)) continue;
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        if (!zp_is_auto_indexed_name(g_sprites[i].image_name, is_ov_i ? "overlay" : "sprite")) continue;
        const char *pi = g_sprites[i].source_filepath[0] ? g_sprites[i].source_filepath : g_sprites[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_sprites[j].image_name[0] || zupather_is_custom_asset_path(g_sprites[j].image_name)) continue;
            bool is_ov_j = (overlay_effective_pri(g_sprites[j].pri) >= 10);
            if (is_ov_i != is_ov_j) continue;
            if (_stricmp(g_sprites[i].image_name, g_sprites[j].image_name) == 0) break;
            const char *pj = g_sprites[j].source_filepath[0] ? g_sprites[j].source_filepath : g_sprites[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_sprites[i].img, g_sprites[i].has_img, pj, &g_sprites[j].img, g_sprites[j].has_img)) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                break;
            }
        }
    }

    /* 2. Reuse existing name from earlier sprite in same category with identical unresized source file */
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].image_name[0]) continue;
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        const char *pi = g_sprites[i].source_filepath[0] ? g_sprites[i].source_filepath : g_sprites[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_sprites[j].image_name[0]) continue;
            bool is_ov_j = (overlay_effective_pri(g_sprites[j].pri) >= 10);
            if (is_ov_i != is_ov_j) continue;
            const char *pj = g_sprites[j].source_filepath[0] ? g_sprites[j].source_filepath : g_sprites[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_sprites[i].img, g_sprites[i].has_img, pj, &g_sprites[j].img, g_sprites[j].has_img)) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                break;
            }
        }
    }

    /* 2b. Re-normalize auto-indexed overlay names (overlay when 1 unique, overlay1/overlay2/... when > 1) */
    char prev_auto_ov_name[MAX_SPRITES][128];
    memset(prev_auto_ov_name, 0, sizeof(prev_auto_ov_name));
    for (int i = 0; i < g_sprite_count; ++i) {
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        if (is_ov_i && g_sprites[i].image_name[0] && !zupather_is_custom_asset_path(g_sprites[i].image_name) &&
            zp_is_auto_indexed_name(g_sprites[i].image_name, "overlay")) {
            snprintf(prev_auto_ov_name[i], sizeof(prev_auto_ov_name[i]), "%s", g_sprites[i].image_name);
            g_sprites[i].image_name[0] = '\0';
        }
    }

    /* 3. Count unique local overlay/sprite assets across groups */
    int unique_sprite_total = 0;
    int unique_overlay_total = 0;
    for (int i = 0; i < g_sprite_count; ++i) {
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        const char *pi = g_sprites[i].source_filepath[0] ? g_sprites[i].source_filepath : g_sprites[i].img.filepath;
        bool dup = false;
        for (int j = 0; j < i; ++j) {
            bool is_ov_j = (overlay_effective_pri(g_sprites[j].pri) >= 10);
            if (is_ov_i != is_ov_j) continue;
            if (g_sprites[i].image_name[0] && g_sprites[j].image_name[0] &&
                _stricmp(g_sprites[i].image_name, g_sprites[j].image_name) == 0) {
                dup = true; break;
            }
            if (is_ov_i && prev_auto_ov_name[i][0] && prev_auto_ov_name[j][0] &&
                _stricmp(prev_auto_ov_name[i], prev_auto_ov_name[j]) == 0) {
                dup = true; break;
            }
            const char *pj = g_sprites[j].source_filepath[0] ? g_sprites[j].source_filepath : g_sprites[j].img.filepath;
            if (!g_sprites[i].image_name[0] && !g_sprites[j].image_name[0] &&
                zp_same_unresized_source(pi, &g_sprites[i].img, g_sprites[i].has_img, pj, &g_sprites[j].img, g_sprites[j].has_img)) {
                dup = true; break;
            }
        }
        if (!dup) {
            if (is_ov_i) unique_overlay_total++;
            else unique_sprite_total++;
        }
    }

    /* 4. Assign auto-names for remaining unnamed entries while deduplicating shared source files */
    int cur_s = 1;
    int cur_o = 1;
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].image_name[0]) continue;
        bool is_ov_i = (overlay_effective_pri(g_sprites[i].pri) >= 10);
        const char *pi = g_sprites[i].source_filepath[0] ? g_sprites[i].source_filepath : g_sprites[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_sprites[j].image_name[0]) continue;
            bool is_ov_j = (overlay_effective_pri(g_sprites[j].pri) >= 10);
            if (is_ov_i != is_ov_j) continue;
            if (is_ov_i && prev_auto_ov_name[i][0] && prev_auto_ov_name[j][0] &&
                _stricmp(prev_auto_ov_name[i], prev_auto_ov_name[j]) == 0) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                break;
            }
            const char *pj = g_sprites[j].source_filepath[0] ? g_sprites[j].source_filepath : g_sprites[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_sprites[i].img, g_sprites[i].has_img, pj, &g_sprites[j].img, g_sprites[j].has_img)) {
                snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", g_sprites[j].image_name);
                break;
            }
        }
        if (g_sprites[i].image_name[0]) continue;

        char cand[128];
        if (is_ov_i) {
            if (unique_overlay_total <= 1 && !zp_sprite_name_used_elsewhere(i, "overlay")) {
                snprintf(cand, sizeof(cand), "overlay");
            } else {
                do {
                    snprintf(cand, sizeof(cand), "overlay%d", cur_o++);
                } while (zp_sprite_name_used_elsewhere(i, cand));
            }
        } else {
            if (unique_sprite_total <= 1 && !zp_sprite_name_used_elsewhere(i, "sprite")) {
                snprintf(cand, sizeof(cand), "sprite");
            } else {
                do {
                    snprintf(cand, sizeof(cand), "sprite%d", cur_s++);
                } while (zp_sprite_name_used_elsewhere(i, cand));
            }
        }
        snprintf(g_sprites[i].image_name, sizeof(g_sprites[i].image_name), "%s", cand);
    }
}

void sync_bgalpha_image_names(void) {
    /* 0. Localize any resolved external custom paths into unique bare local names */
    char orig_custom[MAX_BG_ALPHAS][128];
    memset(orig_custom, 0, sizeof(orig_custom));
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (!zupather_is_custom_asset_path(g_bg_alphas[i].image_name)) continue;
        const char *pi = g_bg_alphas[i].source_filepath[0] ? g_bg_alphas[i].source_filepath : g_bg_alphas[i].img.filepath;
        bool has_media = (g_bg_alphas[i].has_img && g_bg_alphas[i].img.hbm) ||
                         (pi[0] && GetFileAttributesA(pi) != INVALID_FILE_ATTRIBUTES);
        if (!has_media) continue;
        snprintf(orig_custom[i], sizeof(orig_custom[i]), "%s", g_bg_alphas[i].image_name);

        bool matched = false;
        for (int j = 0; j < i; ++j) {
            if (orig_custom[j][0] && _stricmp(orig_custom[j], orig_custom[i]) == 0 &&
                !zupather_is_custom_asset_path(g_bg_alphas[j].image_name)) {
                snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", g_bg_alphas[j].image_name);
                matched = true;
                break;
            }
            if (!g_bg_alphas[j].image_name[0] || zupather_is_custom_asset_path(g_bg_alphas[j].image_name)) continue;
            const char *pj = g_bg_alphas[j].source_filepath[0] ? g_bg_alphas[j].source_filepath : g_bg_alphas[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_bg_alphas[i].img, g_bg_alphas[i].has_img, pj, &g_bg_alphas[j].img, g_bg_alphas[j].has_img)) {
                snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", g_bg_alphas[j].image_name);
                matched = true;
                break;
            }
        }
        if (matched) continue;

        char base_stem[128];
        zp_extract_local_stem_from_custom(orig_custom[i], "quake", true, base_stem, sizeof(base_stem));
        char cand[128];
        snprintf(cand, sizeof(cand), "%s", base_stem);
        int suf = 2;
        while (zp_bgalpha_name_used_elsewhere(i, cand)) {
            snprintf(cand, sizeof(cand), "%s%d", base_stem, suf++);
        }
        snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", cand);
    }

    /* 1. Unify already-named auto-indexed bgalphas if underlying image bytes/pixels match */
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (!g_bg_alphas[i].image_name[0] || zupather_is_custom_asset_path(g_bg_alphas[i].image_name)) continue;
        if (!zp_is_auto_indexed_name(g_bg_alphas[i].image_name, "quake")) continue;
        const char *pi = g_bg_alphas[i].source_filepath[0] ? g_bg_alphas[i].source_filepath : g_bg_alphas[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_bg_alphas[j].image_name[0] || zupather_is_custom_asset_path(g_bg_alphas[j].image_name)) continue;
            if (_stricmp(g_bg_alphas[i].image_name, g_bg_alphas[j].image_name) == 0) break;
            const char *pj = g_bg_alphas[j].source_filepath[0] ? g_bg_alphas[j].source_filepath : g_bg_alphas[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_bg_alphas[i].img, g_bg_alphas[i].has_img, pj, &g_bg_alphas[j].img, g_bg_alphas[j].has_img)) {
                snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", g_bg_alphas[j].image_name);
                break;
            }
        }
    }

    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].image_name[0]) continue;
        const char *pi = g_bg_alphas[i].source_filepath[0] ? g_bg_alphas[i].source_filepath : g_bg_alphas[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_bg_alphas[j].image_name[0]) continue;
            const char *pj = g_bg_alphas[j].source_filepath[0] ? g_bg_alphas[j].source_filepath : g_bg_alphas[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_bg_alphas[i].img, g_bg_alphas[i].has_img, pj, &g_bg_alphas[j].img, g_bg_alphas[j].has_img)) {
                snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", g_bg_alphas[j].image_name);
                break;
            }
        }
    }

    int unique_total = 0;
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        const char *pi = g_bg_alphas[i].source_filepath[0] ? g_bg_alphas[i].source_filepath : g_bg_alphas[i].img.filepath;
        bool dup = false;
        for (int j = 0; j < i; ++j) {
            if (g_bg_alphas[i].image_name[0] && g_bg_alphas[j].image_name[0] &&
                _stricmp(g_bg_alphas[i].image_name, g_bg_alphas[j].image_name) == 0) {
                dup = true; break;
            }
            const char *pj = g_bg_alphas[j].source_filepath[0] ? g_bg_alphas[j].source_filepath : g_bg_alphas[j].img.filepath;
            if (!g_bg_alphas[i].image_name[0] && !g_bg_alphas[j].image_name[0] &&
                zp_same_unresized_source(pi, &g_bg_alphas[i].img, g_bg_alphas[i].has_img, pj, &g_bg_alphas[j].img, g_bg_alphas[j].has_img)) {
                dup = true; break;
            }
        }
        if (!dup) unique_total++;
    }

    int seq = 1;
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (g_bg_alphas[i].image_name[0]) continue;
        const char *pi = g_bg_alphas[i].source_filepath[0] ? g_bg_alphas[i].source_filepath : g_bg_alphas[i].img.filepath;
        for (int j = 0; j < i; ++j) {
            if (!g_bg_alphas[j].image_name[0]) continue;
            const char *pj = g_bg_alphas[j].source_filepath[0] ? g_bg_alphas[j].source_filepath : g_bg_alphas[j].img.filepath;
            if (zp_same_unresized_source(pi, &g_bg_alphas[i].img, g_bg_alphas[i].has_img, pj, &g_bg_alphas[j].img, g_bg_alphas[j].has_img)) {
                snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", g_bg_alphas[j].image_name);
                break;
            }
        }
        if (g_bg_alphas[i].image_name[0]) continue;
        char cand[128];
        if (unique_total <= 1 && !zp_bgalpha_name_used_elsewhere(i, "quake")) {
            snprintf(cand, sizeof(cand), "quake");
        } else {
            do {
                snprintf(cand, sizeof(cand), "quake%d", seq++);
            } while (zp_bgalpha_name_used_elsewhere(i, cand));
        }
        snprintf(g_bg_alphas[i].image_name, sizeof(g_bg_alphas[i].image_name), "%s", cand);
    }
}

void free_pending_cutout(void) {
    if (g_has_pending_cutout_img) {
        image_free(&g_pending_cutout_img);
        g_has_pending_cutout_img = false;
    }
    if (g_pending_cutout_hdc_light)  { DeleteDC(g_pending_cutout_hdc_light); g_pending_cutout_hdc_light = NULL; }
    if (g_pending_cutout_mask_light) { DeleteObject(g_pending_cutout_mask_light); g_pending_cutout_mask_light = NULL; }
    if (g_pending_cutout_hdc_dark)   { DeleteDC(g_pending_cutout_hdc_dark); g_pending_cutout_hdc_dark = NULL; }
    if (g_pending_cutout_mask_dark)  { DeleteObject(g_pending_cutout_mask_dark); g_pending_cutout_mask_dark = NULL; }
    g_pending_cutout_filepath[0] = '\0';
    g_pending_cutout_blend_mode = 0;
    g_pending_cutout_xml_order = -1;
    g_pending_cutout_when[0] = '\0';
}

void free_pending_sprite(void) {
    if (g_has_pending_sprite_img) {
        image_free(&g_pending_sprite_img);
        g_has_pending_sprite_img = false;
    }
    g_pending_sprite_filepath[0] = '\0';
    g_pending_sprite_blend_mode = 0;
    g_pending_sprite_opacity = 1.0f;
    g_pending_sprite_xml_order = -1;
    g_pending_sprite_when[0] = '\0';
}

int overlay_effective_pri(int raw_pri) {
    if (raw_pri < 0) return 1;
    return (raw_pri > 20) ? 20 : raw_pri;
}

int overlay_next_xml_order(void) {
    int max_ord = -1;
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].xml_order > max_ord) max_ord = g_cutouts[i].xml_order;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].xml_order > max_ord) max_ord = g_sprites[i].xml_order;
    }
    return max_ord + 1;
}

int overlay_compare_z(int pri_a, int ord_a, int type_a, int pri_b, int ord_b, int type_b) {
    int pa = overlay_effective_pri(pri_a);
    int pb = overlay_effective_pri(pri_b);
    if (pa != pb) return (pa < pb) ? -1 : 1;
    if (ord_a != ord_b) return (ord_a < ord_b) ? -1 : 1;
    if (type_a != type_b) return (type_a < type_b) ? -1 : 1;
    return 0;
}

bool overlay_cutout_covers_sprite(const LevelCutout *co, const LevelSprite *sp) {
    if (!co || !sp) return false;
    int co_pri = overlay_effective_pri(co->pri);
    int sp_pri = overlay_effective_pri(sp->pri);
    if (co_pri > sp_pri) return true;
    if (co_pri == sp_pri && co->xml_order > sp->xml_order) return true;
    return false;
}

bool overlay_shift_selected_z_order(HWND hwnd, int delta) {
    if (!g_mode_overlay || !g_has_canvas || delta == 0) return false;

    int sel_type = -1, sel_idx = -1, sel_count = 0;
    for (int i = 0; i < g_cutout_count; ++i) {
        if (g_cutouts[i].selected) { sel_type = 0; sel_idx = i; sel_count++; }
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (g_sprites[i].selected) { sel_type = 1; sel_idx = i; sel_count++; }
    }
    if (sel_count == 0) {
        if (g_hovered_cutout_idx >= 0 && g_hovered_cutout_idx < g_cutout_count) {
            sel_type = 0; sel_idx = g_hovered_cutout_idx; sel_count = 1;
        } else if (g_hovered_sprite_idx >= 0 && g_hovered_sprite_idx < g_sprite_count) {
            sel_type = 1; sel_idx = g_hovered_sprite_idx; sel_count = 1;
        }
    }
    if (sel_count != 1 || sel_type < 0) return false;

    typedef struct {
        int type;
        int idx;
        int pri;
        int xml_order;
    } OverlayOrderItem;

    OverlayOrderItem items[MAX_CUTOUTS + MAX_SPRITES];
    int n = 0;
    for (int i = 0; i < g_cutout_count; ++i) {
        items[n].type = 0;
        items[n].idx = i;
        items[n].pri = g_cutouts[i].pri;
        items[n].xml_order = g_cutouts[i].xml_order;
        n++;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        items[n].type = 1;
        items[n].idx = i;
        items[n].pri = g_sprites[i].pri;
        items[n].xml_order = g_sprites[i].xml_order;
        n++;
    }
    if (n < 2) return false;

    /* First normalize xml_order cleanly to 0..n-1 preserving current XML declaration order */
    for (int a = 0; a < n - 1; ++a) {
        for (int b = a + 1; b < n; ++b) {
            if (items[a].xml_order > items[b].xml_order ||
                (items[a].xml_order == items[b].xml_order &&
                 (items[a].type > items[b].type || (items[a].type == items[b].type && items[a].idx > items[b].idx)))) {
                OverlayOrderItem tmp = items[a];
                items[a] = items[b];
                items[b] = tmp;
            }
        }
    }
    for (int i = 0; i < n; ++i) {
        items[i].xml_order = i;
        if (items[i].type == 0) g_cutouts[items[i].idx].xml_order = i;
        else g_sprites[items[i].idx].xml_order = i;
    }

    /* Now sort ascending by visual Z-order (pri, xml_order) */
    for (int a = 0; a < n - 1; ++a) {
        for (int b = a + 1; b < n; ++b) {
            if (overlay_compare_z(items[a].pri, items[a].xml_order, items[a].type,
                                  items[b].pri, items[b].xml_order, items[b].type) > 0) {
                OverlayOrderItem tmp = items[a];
                items[a] = items[b];
                items[b] = tmp;
            }
        }
    }

    int pos = -1;
    for (int i = 0; i < n; ++i) {
        if (items[i].type == sel_type && items[i].idx == sel_idx) {
            pos = i;
            break;
        }
    }
    if (pos < 0) return false;

    int step = (delta < 0) ? -1 : 1;
    int target_pri = overlay_effective_pri(items[pos].pri);
    int nbr = pos + step;
    while (nbr >= 0 && nbr < n && overlay_effective_pri(items[nbr].pri) != target_pri) {
        nbr += step;
    }
    if (nbr < 0 || nbr >= n) {
        char status_msg[128];
        snprintf(status_msg, sizeof(status_msg),
                 (step < 0) ? "Already at back of Priority %d." : "Already at front of Priority %d.",
                 target_pri);
        if (g_hwnd_status) {
            SetWindowTextA(g_hwnd_status, status_msg);
        }
        return false;
    }

    undo_ensure_baseline();
    int ord_a = items[pos].xml_order;
    int ord_b = items[nbr].xml_order;
    if (items[pos].type == 0) g_cutouts[items[pos].idx].xml_order = ord_b;
    else g_sprites[items[pos].idx].xml_order = ord_b;
    if (items[nbr].type == 0) g_cutouts[items[nbr].idx].xml_order = ord_a;
    else g_sprites[items[nbr].idx].xml_order = ord_a;

    undo_snapshot_capture((step < 0) ? "Send Overlay Backward" : "Bring Overlay Forward");
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    return true;
}

void free_pending_bgalpha(void) {
    if (g_has_pending_bgalpha_img) {
        image_free(&g_pending_bgalpha_img);
        g_has_pending_bgalpha_img = false;
    }
    g_pending_bgalpha_filepath[0] = '\0';
}

void generate_cutout_masks_internal(
    HBITMAP src_hbm, int w, int h,
    HBITMAP *out_hbm_light, HDC *out_hdc_light,
    HBITMAP *out_hbm_dark, HDC *out_hdc_dark
) {
    if (!src_hbm || w <= 0 || h <= 0) return;

    HDC hdc_screen = GetDC(NULL);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* Top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    size_t num_pixels = (size_t)w * (size_t)h;
    uint32_t *src_pixels = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));
    uint32_t *dst_light = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));
    uint32_t *dst_dark = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));

    if (!src_pixels || !dst_light || !dst_dark) {
        if (src_pixels) free(src_pixels);
        if (dst_light) free(dst_light);
        if (dst_dark) free(dst_dark);
        ReleaseDC(NULL, hdc_screen);
        return;
    }

    GetDIBits(hdc_screen, src_hbm, 0, h, src_pixels, &bmi, DIB_RGB_COLORS);

    for (size_t i = 0; i < num_pixels; ++i) {
        uint32_t px = src_pixels[i];
        BYTE b = px & 0xFF;
        BYTE g = (px >> 8) & 0xFF;
        BYTE r = (px >> 16) & 0xFF;
        BYTE a = (px >> 24) & 0xFF;

        if (a == 0) {
            dst_light[i] = 0;
            dst_dark[i] = 0;
            continue;
        }

        int lum = (r * 299 + g * 587 + b * 114) / 1000;
        if (lum <= 15) {
            /* Black color becomes 100% transparent / removed */
            dst_light[i] = 0;
            dst_dark[i] = 0;
        } else {
            /* Whiteness factor: 1.0 for pure white (lum=240..255), 0.0 for black (lum<=15) */
            float k = (float)(lum - 15) / 225.0f;
            if (k > 1.0f) k = 1.0f;
            /* 25% opacity (alpha=64) for pure white */
            BYTE out_a = (BYTE)roundf(64.0f * k * ((float)a / 255.0f));
            if (out_a == 0) {
                dst_light[i] = 0;
                dst_dark[i] = 0;
            } else {
                /* Light Mode: transformed to Black with 25% opacity (PBGRA premultiplied) */
                dst_light[i] = ((uint32_t)out_a << 24);
                /* Dark Mode: transformed to White with 25% opacity (PBGRA premultiplied) */
                dst_dark[i] = ((uint32_t)out_a << 24) | ((uint32_t)out_a << 16) | ((uint32_t)out_a << 8) | out_a;
            }
        }
    }

    void *bits_light = NULL;
    *out_hbm_light = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, &bits_light, NULL, 0);
    if (*out_hbm_light && bits_light) {
        memcpy(bits_light, dst_light, num_pixels * sizeof(uint32_t));
        *out_hdc_light = CreateCompatibleDC(hdc_screen);
        SelectObject(*out_hdc_light, *out_hbm_light);
    }

    void *bits_dark = NULL;
    *out_hbm_dark = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, &bits_dark, NULL, 0);
    if (*out_hbm_dark && bits_dark) {
        memcpy(bits_dark, dst_dark, num_pixels * sizeof(uint32_t));
        *out_hdc_dark = CreateCompatibleDC(hdc_screen);
        SelectObject(*out_hdc_dark, *out_hbm_dark);
    }

    free(src_pixels);
    free(dst_light);
    free(dst_dark);
    ReleaseDC(NULL, hdc_screen);
}

HDC cutout_ensure_active_mask(LevelCutout *co, bool is_dark) {
    if (!co) return NULL;
    if (!co->has_img || !co->img.bits) {
        return is_dark ? g_default_cutout_hdc_dark : g_default_cutout_hdc_light;
    }

    int w = co->img.width;
    int h = co->img.height;
    if (w <= 0 || h <= 0) {
        return is_dark ? g_default_cutout_hdc_dark : g_default_cutout_hdc_light;
    }

    HDC     *p_hdc   = is_dark ? &co->hdc_mask_dark   : &co->hdc_mask_light;
    HBITMAP *p_hbm   = is_dark ? &co->hbm_mask_dark   : &co->hbm_mask_light;
    void   **p_bits  = is_dark ? &co->mask_dark_bits  : &co->mask_light_bits;
    bool    *p_dirty = is_dark ? &co->mask_dirty_dark : &co->mask_dirty_light;

    if (*p_hdc && !(*p_dirty) && (co->mask_w == 0 || (co->mask_w == w && co->mask_h == h))) {
        return *p_hdc;
    }

    bool size_changed = (co->mask_w != 0 && (co->mask_w != w || co->mask_h != h));
    if (size_changed) {
        if (co->hdc_mask_light) { DeleteDC(co->hdc_mask_light); co->hdc_mask_light = NULL; }
        if (co->hbm_mask_light) { DeleteObject(co->hbm_mask_light); co->hbm_mask_light = NULL; }
        if (co->hdc_mask_dark)  { DeleteDC(co->hdc_mask_dark);  co->hdc_mask_dark = NULL; }
        if (co->hbm_mask_dark)  { DeleteObject(co->hbm_mask_dark);  co->hbm_mask_dark = NULL; }
        co->mask_light_bits = NULL;
        co->mask_dark_bits = NULL;
        co->mask_dirty_light = true;
        co->mask_dirty_dark = true;
    }

    if (!(*p_hdc) || !(*p_bits)) {
        if (*p_hdc) { DeleteDC(*p_hdc); *p_hdc = NULL; }
        if (*p_hbm) { DeleteObject(*p_hbm); *p_hbm = NULL; }
        *p_bits = NULL;

        HDC hdc_screen = GetDC(NULL);
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        *p_hbm = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, p_bits, NULL, 0);
        if (*p_hbm && *p_bits) {
            *p_hdc = CreateCompatibleDC(hdc_screen);
            SelectObject(*p_hdc, *p_hbm);
        }
        ReleaseDC(NULL, hdc_screen);
        if (!(*p_hdc) || !(*p_bits)) {
            return is_dark ? g_default_cutout_hdc_dark : g_default_cutout_hdc_light;
        }
    }

    co->mask_w = w;
    co->mask_h = h;

    static uint8_t s_cutout_k64[256];
    static bool s_k64_init = false;
    if (!s_k64_init) {
        for (int lum = 0; lum < 256; ++lum) {
            if (lum <= 15) s_cutout_k64[lum] = 0;
            else if (lum >= 240) s_cutout_k64[lum] = 64;
            else s_cutout_k64[lum] = (uint8_t)(((lum - 15) * 64 + 112) / 225);
        }
        s_k64_init = true;
    }

    const uint32_t *src = (const uint32_t *)co->img.bits;
    uint32_t *dst = (uint32_t *)(*p_bits);
    size_t num_pixels = (size_t)w * (size_t)h;

    if (is_dark) {
        for (size_t i = 0; i < num_pixels; ++i) {
            uint32_t px = src[i];
            uint32_t a = px >> 24;
            if (a == 0) {
                dst[i] = 0;
                continue;
            }
            uint32_t b = px & 0xFFu;
            uint32_t g = (px >> 8) & 0xFFu;
            uint32_t r = (px >> 16) & 0xFFu;
            uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8;
            uint32_t out_a = ((uint32_t)s_cutout_k64[lum] * a + 128u) >> 8;
            dst[i] = out_a ? ((out_a << 24) | (out_a << 16) | (out_a << 8) | out_a) : 0u;
        }
    } else {
        for (size_t i = 0; i < num_pixels; ++i) {
            uint32_t px = src[i];
            uint32_t a = px >> 24;
            if (a == 0) {
                dst[i] = 0;
                continue;
            }
            uint32_t b = px & 0xFFu;
            uint32_t g = (px >> 8) & 0xFFu;
            uint32_t r = (px >> 16) & 0xFFu;
            uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8;
            uint32_t out_a = ((uint32_t)s_cutout_k64[lum] * a + 128u) >> 8;
            dst[i] = (out_a << 24);
        }
    }

    *p_dirty = false;
    return *p_hdc;
}

void cutout_generate_masks(LevelCutout *co) {
    if (!co) return;
    if (co->has_img && co->img.bits && co->img.width > 0 && co->img.height > 0) {
        co->mask_dirty_light = true;
        co->mask_dirty_dark = true;
        cutout_ensure_active_mask(co, g_current_theme == THEME_DARK);
        return;
    }

    if (co->hdc_mask_light) { DeleteDC(co->hdc_mask_light); co->hdc_mask_light = NULL; }
    if (co->hbm_mask_light) { DeleteObject(co->hbm_mask_light); co->hbm_mask_light = NULL; }
    if (co->hdc_mask_dark)  { DeleteDC(co->hdc_mask_dark);  co->hdc_mask_dark = NULL; }
    if (co->hbm_mask_dark)  { DeleteObject(co->hbm_mask_dark);  co->hbm_mask_dark = NULL; }
    co->mask_light_bits = NULL;
    co->mask_dark_bits = NULL;
    co->mask_w = 0;
    co->mask_h = 0;
    co->mask_dirty_light = false;
    co->mask_dirty_dark = false;

    HBITMAP src_hbm = co->has_img ? co->img.hbm : (g_has_default_cutout_img ? g_default_cutout_img.hbm : NULL);
    int w = co->has_img ? co->img.width : (g_has_default_cutout_img ? g_default_cutout_img.width : 0);
    int h = co->has_img ? co->img.height : (g_has_default_cutout_img ? g_default_cutout_img.height : 0);

    generate_cutout_masks_internal(src_hbm, w, h,
                                   &co->hbm_mask_light, &co->hdc_mask_light,
                                   &co->hbm_mask_dark, &co->hdc_mask_dark);
}

void generate_bgalpha_masks_internal(
    HBITMAP src_hbm, int w, int h,
    HBITMAP *out_hbm_light, HDC *out_hdc_light,
    HBITMAP *out_hbm_dark, HDC *out_hdc_dark
) {
    if (!src_hbm || w <= 0 || h <= 0) return;

    HDC hdc_screen = GetDC(NULL);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* Top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    size_t num_pixels = (size_t)w * (size_t)h;
    uint32_t *src_pixels = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));
    uint32_t *dst_light = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));
    uint32_t *dst_dark = (uint32_t *)malloc(num_pixels * sizeof(uint32_t));

    if (!src_pixels || !dst_light || !dst_dark) {
        if (src_pixels) free(src_pixels);
        if (dst_light) free(dst_light);
        if (dst_dark) free(dst_dark);
        ReleaseDC(NULL, hdc_screen);
        return;
    }

    GetDIBits(hdc_screen, src_hbm, 0, h, src_pixels, &bmi, DIB_RGB_COLORS);

    for (size_t i = 0; i < num_pixels; ++i) {
        uint32_t px = src_pixels[i];
        BYTE b = px & 0xFF;
        BYTE g = (px >> 8) & 0xFF;
        BYTE r = (px >> 16) & 0xFF;
        BYTE a = (px >> 24) & 0xFF;

        if (a == 0) {
            dst_light[i] = 0;
            dst_dark[i] = 0;
            continue;
        }

        /* 25% opacity Red = roundf(255 * 0.25) = 64 (0x40) */
        int lum = (r * 299 + g * 587 + b * 114) / 1000;
        float factor = (float)a / 255.0f;
        if (a == 255 && lum < 250) {
            factor = (float)lum / 255.0f;
        }
        BYTE out_a = (BYTE)roundf(64.0f * factor);
        if (out_a == 0) {
            dst_light[i] = 0;
            dst_dark[i] = 0;
        } else {
            /* Red with 25% opacity in both modes (PBGRA premultiplied: A=out_a, R=out_a, G=0, B=0) */
            uint32_t red_px = ((uint32_t)out_a << 24) | ((uint32_t)out_a << 16);
            dst_light[i] = red_px;
            dst_dark[i]  = red_px;
        }
    }

    void *bits_light = NULL;
    *out_hbm_light = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, &bits_light, NULL, 0);
    if (*out_hbm_light && bits_light) {
        memcpy(bits_light, dst_light, num_pixels * sizeof(uint32_t));
        *out_hdc_light = CreateCompatibleDC(hdc_screen);
        SelectObject(*out_hdc_light, *out_hbm_light);
    }

    void *bits_dark = NULL;
    *out_hbm_dark = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, &bits_dark, NULL, 0);
    if (*out_hbm_dark && bits_dark) {
        memcpy(bits_dark, dst_dark, num_pixels * sizeof(uint32_t));
        *out_hdc_dark = CreateCompatibleDC(hdc_screen);
        SelectObject(*out_hdc_dark, *out_hbm_dark);
    }

    free(src_pixels);
    free(dst_light);
    free(dst_dark);
    ReleaseDC(NULL, hdc_screen);
}

HDC bgalpha_ensure_active_mask(LevelBackgroundAlpha *ba, bool is_dark) {
    if (!ba) return NULL;
    if (!ba->has_img || !ba->img.bits) {
        return is_dark ? g_default_bgalpha_hdc_dark : g_default_bgalpha_hdc_light;
    }

    int w = ba->img.width;
    int h = ba->img.height;
    if (w <= 0 || h <= 0) {
        return is_dark ? g_default_bgalpha_hdc_dark : g_default_bgalpha_hdc_light;
    }

    HDC     *p_hdc   = is_dark ? &ba->hdc_mask_dark   : &ba->hdc_mask_light;
    HBITMAP *p_hbm   = is_dark ? &ba->hbm_mask_dark   : &ba->hbm_mask_light;
    void   **p_bits  = is_dark ? &ba->mask_dark_bits  : &ba->mask_light_bits;
    bool    *p_dirty = is_dark ? &ba->mask_dirty_dark : &ba->mask_dirty_light;

    if (*p_hdc && !(*p_dirty) && (ba->mask_w == 0 || (ba->mask_w == w && ba->mask_h == h))) {
        return *p_hdc;
    }

    bool size_changed = (ba->mask_w != 0 && (ba->mask_w != w || ba->mask_h != h));
    if (size_changed) {
        if (ba->hdc_mask_light) { DeleteDC(ba->hdc_mask_light); ba->hdc_mask_light = NULL; }
        if (ba->hbm_mask_light) { DeleteObject(ba->hbm_mask_light); ba->hbm_mask_light = NULL; }
        if (ba->hdc_mask_dark)  { DeleteDC(ba->hdc_mask_dark);  ba->hdc_mask_dark = NULL; }
        if (ba->hbm_mask_dark)  { DeleteObject(ba->hbm_mask_dark);  ba->hbm_mask_dark = NULL; }
        ba->mask_light_bits = NULL;
        ba->mask_dark_bits = NULL;
        ba->mask_dirty_light = true;
        ba->mask_dirty_dark = true;
    }

    if (!(*p_hdc) || !(*p_bits)) {
        if (*p_hdc) { DeleteDC(*p_hdc); *p_hdc = NULL; }
        if (*p_hbm) { DeleteObject(*p_hbm); *p_hbm = NULL; }
        *p_bits = NULL;

        HDC hdc_screen = GetDC(NULL);
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        *p_hbm = CreateDIBSection(hdc_screen, &bmi, DIB_RGB_COLORS, p_bits, NULL, 0);
        if (*p_hbm && *p_bits) {
            *p_hdc = CreateCompatibleDC(hdc_screen);
            SelectObject(*p_hdc, *p_hbm);
        }
        ReleaseDC(NULL, hdc_screen);
        if (!(*p_hdc) || !(*p_bits)) {
            return is_dark ? g_default_bgalpha_hdc_dark : g_default_bgalpha_hdc_light;
        }
    }

    ba->mask_w = w;
    ba->mask_h = h;

    const uint32_t *src = (const uint32_t *)ba->img.bits;
    uint32_t *dst = (uint32_t *)(*p_bits);
    size_t num_pixels = (size_t)w * (size_t)h;

    for (size_t i = 0; i < num_pixels; ++i) {
        uint32_t px = src[i];
        uint32_t a = px >> 24;
        if (a == 0) {
            dst[i] = 0;
            continue;
        }
        uint32_t factor255 = a;
        if (a == 255u) {
            uint32_t b = px & 0xFFu;
            uint32_t g = (px >> 8) & 0xFFu;
            uint32_t r = (px >> 16) & 0xFFu;
            uint32_t lum = (r * 77u + g * 150u + b * 29u) >> 8;
            if (lum < 250u) factor255 = lum;
        }
        uint32_t out_a = (factor255 * 64u + 128u) >> 8;
        dst[i] = (out_a == 0u) ? 0u : ((out_a << 24) | (out_a << 16));
    }

    *p_dirty = false;
    return *p_hdc;
}

void bgalpha_generate_masks(LevelBackgroundAlpha *ba) {
    if (!ba) return;
    if (ba->has_img && ba->img.bits && ba->img.width > 0 && ba->img.height > 0) {
        ba->mask_dirty_light = true;
        ba->mask_dirty_dark = true;
        bgalpha_ensure_active_mask(ba, g_current_theme == THEME_DARK);
        return;
    }

    if (ba->hdc_mask_light) { DeleteDC(ba->hdc_mask_light); ba->hdc_mask_light = NULL; }
    if (ba->hbm_mask_light) { DeleteObject(ba->hbm_mask_light); ba->hbm_mask_light = NULL; }
    if (ba->hdc_mask_dark)  { DeleteDC(ba->hdc_mask_dark);  ba->hdc_mask_dark = NULL; }
    if (ba->hbm_mask_dark)  { DeleteObject(ba->hbm_mask_dark);  ba->hbm_mask_dark = NULL; }
    ba->mask_light_bits = NULL;
    ba->mask_dark_bits = NULL;
    ba->mask_w = 0;
    ba->mask_h = 0;
    ba->mask_dirty_light = false;
    ba->mask_dirty_dark = false;

    HBITMAP src_hbm = ba->has_img ? ba->img.hbm : (g_has_default_bgalpha_img ? g_default_bgalpha_img.hbm : NULL);
    int w = ba->has_img ? ba->img.width : (g_has_default_bgalpha_img ? g_default_bgalpha_img.width : 0);
    int h = ba->has_img ? ba->img.height : (g_has_default_bgalpha_img ? g_default_bgalpha_img.height : 0);

    generate_bgalpha_masks_internal(src_hbm, w, h,
                                    &ba->hbm_mask_light, &ba->hdc_mask_light,
                                    &ba->hbm_mask_dark, &ba->hdc_mask_dark);
}

static bool file_exists_regular(const char *path) {
    if (!path || !path[0]) return false;
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

void load_default_cutout_sprite(void) {
    static bool s_attempted = false;
    if (s_attempted || g_has_default_cutout_img) return;
    s_attempted = true;

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    char cutout_path[MAX_PATH];
    snprintf(cutout_path, sizeof(cutout_path), "%sassets\\media\\CUTOUT.png", exe_dir);

    bool loaded = false;
    if (file_exists_regular(cutout_path)) {
        loaded = image_load_from_file(cutout_path, &g_default_cutout_img);
    } else if (file_exists_regular("assets\\media\\CUTOUT.png")) {
        loaded = image_load_from_file("assets\\media\\CUTOUT.png", &g_default_cutout_img);
    }

    if (loaded) {
        g_has_default_cutout_img = true;
        generate_cutout_masks_internal(
            g_default_cutout_img.hbm, g_default_cutout_img.width, g_default_cutout_img.height,
            &g_default_cutout_mask_light, &g_default_cutout_hdc_light,
            &g_default_cutout_mask_dark, &g_default_cutout_hdc_dark
        );
    }
}

void load_default_sprite_sprite(void) {
    static bool s_attempted = false;
    if (s_attempted || g_has_default_sprite_img) return;
    s_attempted = true;

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    char sprite_path[MAX_PATH];
    snprintf(sprite_path, sizeof(sprite_path), "%sassets\\media\\SPRITE.png", exe_dir);

    if (file_exists_regular(sprite_path)) {
        if (image_load_from_file(sprite_path, &g_default_sprite_img)) {
            g_has_default_sprite_img = true;
            return;
        }
    }
    if (file_exists_regular("assets\\media\\SPRITE.png")) {
        if (image_load_from_file("assets\\media\\SPRITE.png", &g_default_sprite_img)) {
            g_has_default_sprite_img = true;
            return;
        }
    }
}

void load_default_bgalpha_sprite(void) {
    static bool s_attempted = false;
    if (s_attempted || g_has_default_bgalpha_img) return;
    s_attempted = true;

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    char bgalpha_path[MAX_PATH];
    snprintf(bgalpha_path, sizeof(bgalpha_path), "%sassets\\media\\BGALPHA.png", exe_dir);

    bool loaded = false;
    if (file_exists_regular(bgalpha_path)) {
        if (image_load_from_file(bgalpha_path, &g_default_bgalpha_img)) {
            g_has_default_bgalpha_img = true;
            loaded = true;
        }
    } else if (file_exists_regular("assets\\media\\BGALPHA.png")) {
        if (image_load_from_file("assets\\media\\BGALPHA.png", &g_default_bgalpha_img)) {
            g_has_default_bgalpha_img = true;
            loaded = true;
        }
    }
    if (loaded && g_default_bgalpha_img.hbm && !g_default_bgalpha_hdc_light) {
        generate_bgalpha_masks_internal(
            g_default_bgalpha_img.hbm, g_default_bgalpha_img.width, g_default_bgalpha_img.height,
            &g_default_bgalpha_mask_light, &g_default_bgalpha_hdc_light,
            &g_default_bgalpha_mask_dark, &g_default_bgalpha_hdc_dark
        );
    }
}

static bool try_load_zuma_skull(const char *images_dir) {
    if (!images_dir || !images_dir[0] || g_has_skull_img) return g_has_skull_img;

    if (load_zuma_game_image_with_alpha(images_dir, "SKULL", "_SKULL", &g_skull_img) ||
        load_zuma_game_image_with_alpha(images_dir, "skull", "_skull", &g_skull_img)) {
        g_has_skull_img = true;
        return true;
    }

    bool has_hole = load_zuma_game_image_with_alpha(images_dir, "Hole", "_Hole", &g_skull_img) ||
                    load_zuma_game_image_with_alpha(images_dir, "hole", "_hole", &g_skull_img);
    CanvasImage pitcover_img;
    memset(&pitcover_img, 0, sizeof(CanvasImage));
    bool has_cover = load_zuma_game_image_with_alpha(images_dir, "pitcover", "_pitcover", &pitcover_img) ||
                     load_zuma_game_image_with_alpha(images_dir, "PitCover", "_PitCover", &pitcover_img);

    if (has_hole && has_cover) {
        int w = g_skull_img.width;
        int h = g_skull_img.height;
        int pw = pitcover_img.width;
        int ph = (pitcover_img.height > pitcover_img.width && pitcover_img.width > 0) ? pitcover_img.width : pitcover_img.height;
        if (w > 0 && h > 0 && pw > 0 && ph > 0 && g_skull_img.bits && pitcover_img.bits) {
            uint32_t *hole_bits = (uint32_t*)g_skull_img.bits;
            const uint32_t *pit_bits = (const uint32_t*)pitcover_img.bits;
            int min_w = (w < pw) ? w : pw;
            int min_h = (h < ph) ? h : ph;
            for (int y = 0; y < min_h; ++y) {
                for (int x = 0; x < min_w; ++x) {
                    uint32_t p_px = pit_bits[y * pw + x];
                    uint8_t pa = (uint8_t)(p_px >> 24);
                    if (pa == 0) continue;
                    uint32_t h_px = hole_bits[y * w + x];
                    if (pa == 255) {
                        hole_bits[y * w + x] = p_px;
                    } else {
                        uint8_t inv_a = 255 - pa;
                        uint8_t pb = (uint8_t)(p_px & 0xFF);
                        uint8_t pg = (uint8_t)((p_px >> 8) & 0xFF);
                        uint8_t pr = (uint8_t)((p_px >> 16) & 0xFF);
                        uint8_t hb = (uint8_t)(h_px & 0xFF);
                        uint8_t hg = (uint8_t)((h_px >> 8) & 0xFF);
                        uint8_t hr = (uint8_t)((h_px >> 16) & 0xFF);
                        uint8_t ha = (uint8_t)(h_px >> 24);
                        uint8_t out_b = (uint8_t)(pb + ((hb * inv_a + 127) / 255));
                        uint8_t out_g = (uint8_t)(pg + ((hg * inv_a + 127) / 255));
                        uint8_t out_r = (uint8_t)(pr + ((hr * inv_a + 127) / 255));
                        uint8_t out_a = (uint8_t)(pa + ((ha * inv_a + 127) / 255));
                        hole_bits[y * w + x] = ((uint32_t)out_a << 24) | ((uint32_t)out_r << 16) | ((uint32_t)out_g << 8) | out_b;
                    }
                }
            }
            if (g_skull_img.orig_bits) memcpy(g_skull_img.orig_bits, g_skull_img.bits, (size_t)w * h * 4);
            if (g_skull_img.first_frame_bits) memcpy(g_skull_img.first_frame_bits, g_skull_img.bits, (size_t)w * h * 4);
        }
        image_free(&pitcover_img);
        g_has_skull_img = true;
        return true;
    } else if (has_cover) {
        int pw = pitcover_img.width;
        int ph = (pitcover_img.height > pitcover_img.width && pitcover_img.width > 0) ? pitcover_img.width : pitcover_img.height;
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = pw;
        bmi.bmiHeader.biHeight = -ph;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void *nbits = NULL;
        HDC sdc = GetDC(NULL);
        HDC mdc = CreateCompatibleDC(sdc);
        HBITMAP nhbm = CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0);
        SelectObject(mdc, nhbm);
        ReleaseDC(NULL, sdc);
        if (nhbm && nbits) {
            memcpy(nbits, pitcover_img.bits, (size_t)pw * ph * 4);
            g_skull_img = pitcover_img;
            g_skull_img.hbm = nhbm;
            g_skull_img.hdc_mem = mdc;
            g_skull_img.bits = nbits;
            g_skull_img.width = pw;
            g_skull_img.height = ph;
            g_skull_img.orig_width = pw;
            g_skull_img.orig_height = ph;
            g_skull_img.orig_bits = malloc((size_t)pw * ph * 4);
            if (g_skull_img.orig_bits) memcpy(g_skull_img.orig_bits, nbits, (size_t)pw * ph * 4);
            g_skull_img.first_frame_bits = malloc((size_t)pw * ph * 4);
            if (g_skull_img.first_frame_bits) memcpy(g_skull_img.first_frame_bits, nbits, (size_t)pw * ph * 4);
            if (pitcover_img.hbm) DeleteObject(pitcover_img.hbm);
            if (pitcover_img.hdc_mem) DeleteDC(pitcover_img.hdc_mem);
            if (pitcover_img.orig_bits) free(pitcover_img.orig_bits);
            if (pitcover_img.first_frame_bits) free(pitcover_img.first_frame_bits);
            g_has_skull_img = true;
        } else {
            if (mdc) DeleteDC(mdc);
            if (nhbm) DeleteObject(nhbm);
            g_skull_img = pitcover_img;
            g_has_skull_img = true;
        }
        return true;
    } else if (has_hole) {
        g_has_skull_img = true;
        return true;
    }

    return false;
}

static bool try_load_zuma_ball_in_dir(const char *dir, const char *stem, CanvasImage *out_img) {
    if (!dir || !dir[0] || !stem || !stem[0] || !out_img) return false;
    return load_zuma_game_image_with_alpha(dir, stem, "_ballalpha", out_img);
}

static int resolve_ball_cb_index_from_stem(const char *stem, int fallback_idx) {
    if (stem && stem[0]) {
        if (strstr(stem, "Blue")   || strstr(stem, "blue"))   return 0;
        if (strstr(stem, "Yellow") || strstr(stem, "yellow")) return 1;
        if (strstr(stem, "Red")    || strstr(stem, "red"))    return 2;
        if (strstr(stem, "Green")  || strstr(stem, "green"))  return 3;
        if (strstr(stem, "Purple") || strstr(stem, "purple")) return 4;
        if (strstr(stem, "White")  || strstr(stem, "white"))  return 5;
        if (strstr(stem, "Orange") || strstr(stem, "orange")) return 6;
        if (strstr(stem, "Navy")   || strstr(stem, "navy"))   return 7;
        if (strstr(stem, "Cyan")   || strstr(stem, "cyan"))   return 8;
        if (strstr(stem, "Black")  || strstr(stem, "black"))  return 9;
        if (strstr(stem, "Cream")  || strstr(stem, "cream"))  return 10;
        if (strstr(stem, "Brown")  || strstr(stem, "brown"))  return 11;
    }
    return ((fallback_idx % COLORBLIND_SYMBOL_COUNT) + COLORBLIND_SYMBOL_COUNT) % COLORBLIND_SYMBOL_COUNT;
}

static char s_nebula_search_sig[MAX_PATH * 2] = "";
static bool s_nebula_attempted = false;

static void zp_build_nebula_sig(char *out, size_t cap) {
    snprintf(out, cap, "%d|%s|%s|%s|%s",
             (int)g_zuma_link_mode, g_zulauncher_mod, g_zulauncher_patch,
             g_zuma_root_dir, g_zuma_levels_dir);
}

static void zp_free_luxor_pyramid_assets(void) {
    if (g_has_luxor_hole_img) {
        image_free(&g_luxor_hole_img);
        g_has_luxor_hole_img = false;
    }
    if (g_has_luxor_hole_rot_img) {
        image_free(&g_luxor_hole_rot_img);
        g_has_luxor_hole_rot_img = false;
    }
    g_luxor_hole_rot_rows = 19;
    for (int i = 0; i < 16; ++i) {
        if (g_has_luxor_pitcover_imgs[i]) {
            image_free(&g_luxor_pitcover_imgs[i]);
            g_has_luxor_pitcover_imgs[i] = false;
        }
    }
    g_luxor_pyramid_mode = false;
}

static bool zp_crop_frame0_canvas_image(CanvasImage *src, int frame_h, CanvasImage *dst) {
    if (!src || !dst || !src->bits || src->width <= 0 || src->height <= 0 || frame_h <= 0) return false;
    if (frame_h > src->height) frame_h = src->height;
    int w = src->width;
    int h = frame_h;
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *nbits = NULL;
    HDC sdc = GetDC(NULL);
    HDC mdc = CreateCompatibleDC(sdc);
    HBITMAP nhbm = CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0);
    if (nhbm) SelectObject(mdc, nhbm);
    ReleaseDC(NULL, sdc);
    if (!nhbm || !nbits) {
        if (mdc) DeleteDC(mdc);
        if (nhbm) DeleteObject(nhbm);
        return false;
    }
    memcpy(nbits, src->bits, (size_t)w * (size_t)h * 4u);
    memset(dst, 0, sizeof(*dst));
    dst->hbm = nhbm;
    dst->hdc_mem = mdc;
    dst->bits = nbits;
    dst->width = w;
    dst->height = h;
    dst->orig_width = w;
    dst->orig_height = h;
    dst->is_opaque = src->is_opaque;
    dst->orig_bits = malloc((size_t)w * (size_t)h * 4u);
    if (dst->orig_bits) memcpy(dst->orig_bits, nbits, (size_t)w * (size_t)h * 4u);
    dst->first_frame_bits = malloc((size_t)w * (size_t)h * 4u);
    if (dst->first_frame_bits) memcpy(dst->first_frame_bits, nbits, (size_t)w * (size_t)h * 4u);
    return true;
}

static bool zp_file_exists_any_ext_ci(const char *dir, const char *stem) {
    static const char *const k_exts[5] = { "png", "gif", "jpg", "jpeg", "bmp" };
    char cand[MAX_PATH];
    for (int e = 0; e < 5; ++e) {
        snprintf(cand, sizeof(cand), "%s\\%s.%s", dir, stem, k_exts[e]);
        if (GetFileAttributesA(cand) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}

static void zp_try_load_luxor_pyramid_assets(char roots[][MAX_PATH], int nr, char scan_dirs[][MAX_PATH], int n_scan) {
    bool has_luxor_dll = false;
    for (int r = 0; r < nr; ++r) {
        char p1[MAX_PATH], p2[MAX_PATH];
        snprintf(p1, sizeof(p1), "%s/modules/zumaluxorport.dll", roots[r]);
        snprintf(p2, sizeof(p2), "%s/zumaluxorport.dll", roots[r]);
        if (zp_file_exists_any_sep(p1, false) || zp_file_exists_any_sep(p2, false)) {
            has_luxor_dll = true;
            break;
        }
    }
    bool is_luxor = has_luxor_dll && zp_is_zuma_module_enabled_any(roots, nr, "zumaluxorport.dll");
    if (!is_luxor) {
        for (int d = 0; d < n_scan; ++d) {
            if (zp_file_exists_any_ext_ci(scan_dirs[d], "hole_rot") ||
                zp_file_exists_any_ext_ci(scan_dirs[d], "pitcover_t")) {
                is_luxor = true;
                break;
            }
        }
    }
    if (!is_luxor) {
        g_luxor_pyramid_mode = false;
        return;
    }

    /* 1. hole.png (upright base shadow fallback) */
    for (int d = 0; d < n_scan && !g_has_luxor_hole_img; ++d) {
        if (load_zuma_game_image_with_alpha(scan_dirs[d], "hole", "_hole", &g_luxor_hole_img) ||
            load_zuma_game_image_with_alpha(scan_dirs[d], "Hole", "_Hole", &g_luxor_hole_img)) {
            g_has_luxor_hole_img = true;
        }
    }
    /* 2. hole_rot.png (19-frame fixed-sun shadow strip, 136x2584 -> 136x136/cel) */
    for (int d = 0; d < n_scan && !g_has_luxor_hole_rot_img; ++d) {
        if (load_zuma_game_image_with_alpha(scan_dirs[d], "hole_rot", NULL, &g_luxor_hole_rot_img)) {
            int w = g_luxor_hole_rot_img.width;
            int h = g_luxor_hole_rot_img.height;
            g_luxor_hole_rot_rows = (w > 0 && h >= w * 19) ? 19 : ((w > 0 && h > w) ? (h / w) : 1);
            if (g_luxor_hole_rot_rows < 1) g_luxor_hole_rot_rows = 1;
            g_has_luxor_hole_rot_img = true;
        }
    }
    /* 3. pitcover.png (slot 1 = B) & 14 directional variants pitcover_<tag>.png (slots 2..15) */
    static const char *const k_tags[16] = {
        NULL, NULL, "l", "bl", "r", "br", "lr", "blr",
        "t", "tb", "tl", "tbl", "tr", "tbr", "tlr", "tblr"
    };
    for (int d = 0; d < n_scan && !g_has_luxor_pitcover_imgs[1]; ++d) {
        CanvasImage full;
        memset(&full, 0, sizeof(full));
        if (load_zuma_game_image_with_alpha(scan_dirs[d], "pitcover", "_pitcover", &full) ||
            load_zuma_game_image_with_alpha(scan_dirs[d], "PitCover", "_PitCover", &full)) {
            int fh = (full.height > full.width && full.width > 0) ? full.width : full.height;
            if (zp_crop_frame0_canvas_image(&full, fh, &g_luxor_pitcover_imgs[1])) {
                g_has_luxor_pitcover_imgs[1] = true;
            }
            image_free(&full);
        }
    }
    for (int m = 2; m < 16; ++m) {
        char stem[32];
        snprintf(stem, sizeof(stem), "pitcover_%s", k_tags[m]);
        for (int d = 0; d < n_scan && !g_has_luxor_pitcover_imgs[m]; ++d) {
            CanvasImage full;
            memset(&full, 0, sizeof(full));
            if (load_zuma_game_image_with_alpha(scan_dirs[d], stem, NULL, &full)) {
                int fh = (full.height > full.width && full.width > 0) ? full.width : full.height;
                if (zp_crop_frame0_canvas_image(&full, fh, &g_luxor_pitcover_imgs[m])) {
                    g_has_luxor_pitcover_imgs[m] = true;
                }
                image_free(&full);
            }
        }
    }
    g_luxor_pyramid_mode = (g_has_luxor_pitcover_imgs[1] || g_has_luxor_hole_img || g_has_luxor_hole_rot_img);
}

static void zp_free_nebula_unused_placeholder(void) { }

void load_zuma_nebula_asset(void) {
    char sig[MAX_PATH * 2];
    zp_build_nebula_sig(sig, sizeof(sig));
    if (s_nebula_attempted && strcmp(sig, s_nebula_search_sig) == 0) {
        return;
    }
    if (g_has_nebula_img) {
        image_free(&g_nebula_img);
        g_has_nebula_img = false;
    }
    snprintf(s_nebula_search_sig, sizeof(s_nebula_search_sig), "%s", sig);
    s_nebula_attempted = true;

    /* Collect unique candidate Zuma root directories (regardless of g_use_zuma_assets) */
    char roots[10][MAX_PATH];
    int nr = 0;
    {
        char sr[6][MAX_PATH];
        int nsr = zp_get_zuma_search_roots(sr, 6);
        for (int i = 0; i < nsr && nr < 10; ++i) {
            bool dup = false;
            for (int k = 0; k < nr; ++k) if (zupather_paths_equal(roots[k], sr[i])) { dup = true; break; }
            if (!dup) snprintf(roots[nr++], MAX_PATH, "%s", sr[i]);
        }
        if (g_zuma_root_dir[0] && nr < 10) {
            bool dup = false;
            for (int k = 0; k < nr; ++k) if (zupather_paths_equal(roots[k], g_zuma_root_dir)) { dup = true; break; }
            if (!dup) snprintf(roots[nr++], MAX_PATH, "%s", g_zuma_root_dir);
        }
        if (g_zuma_levels_dir[0] && nr < 10) {
            char parent[MAX_PATH];
            zp_parent_dir(g_zuma_levels_dir, parent, sizeof(parent));
            if (parent[0]) {
                bool dup = false;
                for (int k = 0; k < nr; ++k) if (zupather_paths_equal(roots[k], parent)) { dup = true; break; }
                if (!dup) snprintf(roots[nr++], MAX_PATH, "%s", parent);
            }
        }
        /* Auto-detect parent Zuma dir when running inside extras/tools/ZuPather/ */
        char exe_dir[MAX_PATH] = {0};
        GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
        char *p1 = strrchr(exe_dir, '\\');
        char *p2 = strrchr(exe_dir, '/');
        char *ls = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
        if (ls) *ls = '\0';
        char walk[MAX_PATH];
        snprintf(walk, sizeof(walk), "%s", exe_dir);
        for (int up = 0; up < 4 && walk[0] && nr < 10; ++up) {
            if (zp_dir_exists(walk)) {
                char probe_img[MAX_PATH], probe_cr[MAX_PATH];
                snprintf(probe_img, sizeof(probe_img), "%s/images", walk);
                snprintf(probe_cr, sizeof(probe_cr), "%s/imagescustomres", walk);
                if (zp_dir_exists(probe_cr) || zp_dir_exists(probe_img)) {
                    bool dup = false;
                    for (int k = 0; k < nr; ++k) if (zupather_paths_equal(roots[k], walk)) { dup = true; break; }
                    if (!dup) snprintf(roots[nr++], MAX_PATH, "%s", walk);
                }
            }
            char up_dir[MAX_PATH];
            zp_parent_dir(walk, up_dir, sizeof(up_dir));
            if (!up_dir[0] || strcmp(up_dir, walk) == 0) break;
            snprintf(walk, sizeof(walk), "%s", up_dir);
        }
    }

    static const char *const k_subs[3] = { "imagescustomres", "images", "cached_images" };
    static const char *const k_exts[6] = { "jpg", "png", "jpeg", "webp", "gif", "bmp" };
    for (int r = 0; r < nr; ++r) {
        for (int s = 0; s < 3; ++s) {
            for (int e = 0; e < 6; ++e) {
                char cand[MAX_PATH];
                snprintf(cand, sizeof(cand), "%s/%s/nebula1.%s", roots[r], k_subs[s], k_exts[e]);
                if (GetFileAttributesA(cand) != INVALID_FILE_ATTRIBUTES) {
                    CanvasImage img;
                    memset(&img, 0, sizeof(img));
                    if (image_load_from_file(cand, &img)) {
                        g_nebula_img = img;
                        g_has_nebula_img = true;
                        return;
                    }
                }
            }
        }
    }
}

/* Exact PopCap Zuma.exe space starfield & scroll state (0x004126B0, 0x004120D0, 0x00412190, 0x00412270) */
static ZpSpaceStar s_space_stars[ZP_SPACE_STAR_COUNT];
static bool        s_space_init       = false;
static int         s_space_w          = 0;
static int         s_space_h          = 0;
static uint32_t    s_space_update_cnt = 0;
static double      s_space_acc_ms     = 0.0;
static uint32_t    s_space_rng        = 0x2F6E2B1Du;

static uint32_t zp_space_rand(void) {
    s_space_rng = s_space_rng * 214013u + 2531011u;
    return (s_space_rng >> 16) & 0x7FFFu;
}

static void zp_space_spawn_star(ZpSpaceStar *st, int cw, int y_val) {
    st->x = (float)(zp_space_rand() % (uint32_t)(cw > 0 ? cw : 640));
    st->y = (float)y_val;
    switch (zp_space_rand() % 3u) {
        case 0:  st->vy = 0.2f; st->color = 0xFF404040u; break;
        case 1:  st->vy = 0.6f; st->color = 0xFF909090u; break;
        default: st->vy = 0.9f; st->color = 0xFFFFFFFFu; break;
    }
}

void zupather_space_engine_init(int cw, int ch) {
    if (cw <= 0) cw = 640;
    if (ch <= 0) ch = 480;
    s_space_rng = 0x2F6E2B1Du;
    s_space_w = cw;
    s_space_h = ch;
    s_space_update_cnt = 0;
    s_space_acc_ms = 0.0;
    for (int i = 0; i < ZP_SPACE_STAR_COUNT; ++i) {
        int y0 = (int)(zp_space_rand() % (uint32_t)ch);
        zp_space_spawn_star(&s_space_stars[i], cw, y0);
    }
    s_space_init = true;
}

bool zupather_space_engine_step_ms(double dt_ms, int cw, int ch) {
    if (cw <= 0) cw = 640;
    if (ch <= 0) ch = 480;
    if (!s_space_init || s_space_w != cw || s_space_h != ch) {
        zupather_space_engine_init(cw, ch);
    }
    if (dt_ms < 0.0) dt_ms = 0.0;
    if (dt_ms > 200.0) dt_ms = 200.0;
    s_space_acc_ms += dt_ms;
    bool stepped = false;
    float y_scale = (float)ch / 480.0f;
    float fch = (float)ch;
    while (s_space_acc_ms >= 10.0) {
        s_space_acc_ms -= 10.0;
        s_space_update_cnt++;
        for (int i = 0; i < ZP_SPACE_STAR_COUNT; ++i) {
            s_space_stars[i].y += s_space_stars[i].vy * y_scale;
            if (s_space_stars[i].y >= fch) {
                zp_space_spawn_star(&s_space_stars[i], cw, 0);
            }
        }
        stepped = true;
    }
    return stepped;
}

const ZpSpaceStar *zupather_space_get_stars(int *out_count, int *out_w, int *out_h, uint32_t *out_update_cnt) {
    if (!s_space_init) {
        zupather_space_engine_init(g_canvas_w > 0 ? g_canvas_w : 640, g_canvas_h > 0 ? g_canvas_h : 480);
    }
    if (out_count) *out_count = ZP_SPACE_STAR_COUNT;
    if (out_w) *out_w = s_space_w;
    if (out_h) *out_h = s_space_h;
    if (out_update_cnt) *out_update_cnt = s_space_update_cnt;
    return s_space_stars;
}

void load_level_preview_assets(void) {
    static bool s_prev_loaded = false;
    static bool s_prev_use_zuma = false;
    static ZumaLinkMode s_prev_link_mode = ZUMA_LINK_EXTERNAL;
    static char s_prev_zl_mod[128] = {0};
    static char s_prev_zl_patch[128] = {0};
    static char s_prev_root[MAX_PATH] = {0};
    static char s_prev_levels[MAX_PATH] = {0};

    if (s_prev_loaded && (
        s_prev_use_zuma != g_use_zuma_assets ||
        s_prev_link_mode != g_zuma_link_mode ||
        _stricmp(s_prev_zl_mod, g_zulauncher_mod) != 0 ||
        _stricmp(s_prev_zl_patch, g_zulauncher_patch) != 0 ||
        _stricmp(s_prev_root, g_zuma_root_dir) != 0 ||
        _stricmp(s_prev_levels, g_zuma_levels_dir) != 0)) {
        for (int i = 0; i < MAX_PREVIEW_BALL_COLORS; ++i) {
            if (g_has_ball_imgs[i]) {
                image_free(&g_ball_imgs[i]);
                g_has_ball_imgs[i] = false;
            }
            g_ball_rows[i] = 1;
            g_ball_cb_indices[i] = i % COLORBLIND_SYMBOL_COUNT;
        }
        if (g_has_skull_img) {
            image_free(&g_skull_img);
            g_has_skull_img = false;
        }
        zp_free_luxor_pyramid_assets();
        if (g_has_nebula_img) {
            image_free(&g_nebula_img);
            g_has_nebula_img = false;
        }
        s_nebula_attempted = false;
        s_nebula_search_sig[0] = '\0';
        free_3d_rolling_ball_cache();
        g_preview_ball_color_count = DEFAULT_PREVIEW_BALL_COLORS;
    }

    s_prev_loaded = true;
    s_prev_use_zuma = g_use_zuma_assets;
    s_prev_link_mode = g_zuma_link_mode;
    strncpy(s_prev_zl_mod, g_zulauncher_mod, sizeof(s_prev_zl_mod) - 1);
    s_prev_zl_mod[sizeof(s_prev_zl_mod) - 1] = '\0';
    strncpy(s_prev_zl_patch, g_zulauncher_patch, sizeof(s_prev_zl_patch) - 1);
    s_prev_zl_patch[sizeof(s_prev_zl_patch) - 1] = '\0';
    strncpy(s_prev_root, g_zuma_root_dir, sizeof(s_prev_root) - 1);
    s_prev_root[sizeof(s_prev_root) - 1] = '\0';
    strncpy(s_prev_levels, g_zuma_levels_dir, sizeof(s_prev_levels) - 1);
    s_prev_levels[sizeof(s_prev_levels) - 1] = '\0';

    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (last_slash) *(last_slash + 1) = '\0';

    static const char *s_default_balls[DEFAULT_PREVIEW_BALL_COLORS] = {
        "baBallBlue",
        "baBallYellow",
        "baBallRed",
        "baBallGreen",
        "baBallPurple",
        "baBallWhite"
    };

    int loaded_count = 0;
    for (int i = 0; i < MAX_PREVIEW_BALL_COLORS; ++i) {
        if (g_has_ball_imgs[i]) loaded_count++;
        else g_ball_rows[i] = 1;
    }

    /* 1. If enabled and Zuma folder is linked, dynamically discover all baBall* assets */
    if (g_use_zuma_assets && loaded_count == 0 && (g_zuma_root_dir[0] != '\0' || g_zuma_levels_dir[0] != '\0')) {
        PreviewBallCandidate *cands = (PreviewBallCandidate*)calloc(MAX_PREVIEW_BALL_COLORS, sizeof(PreviewBallCandidate));
        PreviewBallCandidate *dir_extra = (PreviewBallCandidate*)calloc(MAX_PREVIEW_BALL_COLORS, sizeof(PreviewBallCandidate));
        if (cands && dir_extra) {
            int cand_count = 0;
            int extra_count = 0;

            char roots[6][MAX_PATH];
            int nr = zp_get_zuma_search_roots(roots, 6);

            /* Pass 1: base resources.xml across search roots (Mod -> Patch -> Vanilla) */
            for (int r = 0; r < nr; ++r) {
                char res_xml[MAX_PATH];
                snprintf(res_xml, sizeof(res_xml), "%s/properties/resources.xml", roots[r]);
                if (zp_file_exists_plain(res_xml)) {
                    parse_ball_candidates_from_xml(res_xml, roots, nr, false, cands, &cand_count);
                }
            }

            /* Pass 2: highest-priority resources_extra.xml that declares balls wins exclusively */
            bool has_extra_manifest_balls = false;
            for (int r = 0; r < nr; ++r) {
                char res_xml[MAX_PATH];
                snprintf(res_xml, sizeof(res_xml), "%s/properties/resources_extra.xml", roots[r]);
                if (zp_file_exists_plain(res_xml)) {
                    int touched = parse_ball_candidates_from_xml(res_xml, roots, nr, true, cands, &cand_count);
                    if (touched > 0) {
                        has_extra_manifest_balls = true;
                        break;
                    }
                }
            }

            bool allow_extra_colors = zp_is_zuma_module_enabled_any(roots, nr, "zumaextracolor.dll");

            static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
            char scan_dirs[18][MAX_PATH];
            int n_scan = 0;
            for (int r = 0; r < nr; ++r) {
                for (int s = 0; s < 3; ++s) {
                    char dir[MAX_PATH];
                    snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                    if (zp_dir_exists(dir) && n_scan < 18) {
                        strncpy(scan_dirs[n_scan], dir, MAX_PATH - 1);
                        scan_dirs[n_scan][MAX_PATH - 1] = '\0';
                        n_scan++;
                    }
                }
            }

            /* Pass 3: legacy directory-scan fallback ONLY when no resources_extra.xml declared balls;
             * NEVER scan cached_images/ so leftover cached balls from other mods cannot leak in. */
            if (!has_extra_manifest_balls) {
                int scan_roots = (nr >= 2) ? 2 : nr;
                for (int r = 0; r < scan_roots; ++r) {
                    for (int s = 0; s < 2; ++s) {
                        char dir[MAX_PATH];
                        snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                        if (zp_dir_exists(dir)) {
                            scan_ball_dir_candidates(dir, dir_extra, &extra_count, cands, cand_count);
                        }
                    }
                }
                if (extra_count > 1) {
                    qsort(dir_extra, (size_t)extra_count, sizeof(PreviewBallCandidate), compare_ball_candidates_qsort);
                }
                for (int i = 0; i < extra_count && cand_count < MAX_PREVIEW_BALL_COLORS; ++i) {
                    if (!allow_extra_colors && is_extra_color_ball_stem(dir_extra[i].stem)) continue;
                    add_ball_candidate(cands, &cand_count, dir_extra[i].stem, dir_extra[i].custom_dir, dir_extra[i].rows, false);
                }
            }

            for (int i = 0; i < cand_count && loaded_count < MAX_PREVIEW_BALL_COLORS; ++i) {
                CanvasImage tmp;
                memset(&tmp, 0, sizeof(tmp));
                bool ok = false;
                if (cands[i].custom_dir[0] && try_load_zuma_ball_in_dir(cands[i].custom_dir, cands[i].stem, &tmp)) {
                    ok = true;
                }
                for (int d = 0; d < n_scan && !ok; ++d) {
                    if (cands[i].custom_dir[0] && _stricmp(cands[i].custom_dir, scan_dirs[d]) == 0) continue;
                    if (try_load_zuma_ball_in_dir(scan_dirs[d], cands[i].stem, &tmp)) {
                        ok = true;
                    }
                }
                if (ok) {
                    g_ball_imgs[loaded_count] = tmp;
                    g_has_ball_imgs[loaded_count] = true;
                    int rows = cands[i].rows;
                    if (rows <= 1 && tmp.height > tmp.width && tmp.width > 0) {
                        rows = tmp.height / tmp.width;
                    }
                    g_ball_rows[loaded_count] = (rows > 0) ? rows : 1;
                    g_ball_cb_indices[loaded_count] = resolve_ball_cb_index_from_stem(cands[i].stem, loaded_count);
                    loaded_count++;
                }
            }

            if (loaded_count > 0) {
                g_preview_ball_color_count = loaded_count;
            }

            for (int d = 0; d < n_scan && !g_has_skull_img; ++d) {
                try_load_zuma_skull(scan_dirs[d]);
            }
            if (!g_luxor_pyramid_mode) {
                zp_try_load_luxor_pyramid_assets(roots, nr, scan_dirs, n_scan);
            }
        }
        if (cands) free(cands);
        if (dir_extra) free(dir_extra);
    }

    /* 2. Default / fallback to original 6 Zuma colors when Zuma folder isn't active or had 0 balls */
    if (loaded_count == 0) {
        g_preview_ball_color_count = DEFAULT_PREVIEW_BALL_COLORS;
        for (int i = 0; i < DEFAULT_PREVIEW_BALL_COLORS; ++i) {
            if (!g_has_ball_imgs[i]) {
                if (image_load_from_resource(IDR_SPRITE_BALL_BASE + i, &g_ball_imgs[i])) {
                    g_has_ball_imgs[i] = true;
                    g_ball_rows[i] = (g_ball_imgs[i].height > g_ball_imgs[i].width && g_ball_imgs[i].width > 0) ? (g_ball_imgs[i].height / g_ball_imgs[i].width) : 1;
                    g_ball_cb_indices[i] = resolve_ball_cb_index_from_stem(s_default_balls[i], i);
                    continue;
                }

                char path_buf[MAX_PATH];
                snprintf(path_buf, sizeof(path_buf), "%sassets\\media\\%s.png", exe_dir, s_default_balls[i]);
                if (image_load_from_file(path_buf, &g_ball_imgs[i])) {
                    g_has_ball_imgs[i] = true;
                } else {
                    snprintf(path_buf, sizeof(path_buf), "assets\\media\\%s.png", s_default_balls[i]);
                    if (image_load_from_file(path_buf, &g_ball_imgs[i])) {
                        g_has_ball_imgs[i] = true;
                    }
                }
                if (g_has_ball_imgs[i]) {
                    g_ball_rows[i] = (g_ball_imgs[i].height > g_ball_imgs[i].width && g_ball_imgs[i].width > 0) ? (g_ball_imgs[i].height / g_ball_imgs[i].width) : 1;
                    g_ball_cb_indices[i] = resolve_ball_cb_index_from_stem(s_default_balls[i], i);
                }
            }
        }
    }

    /* 3. Fallback for skull */
    if (!g_has_skull_img) {
        if (image_load_from_resource(IDR_SPRITE_SKULL, &g_skull_img)) {
            g_has_skull_img = true;
        } else {
            char skull_path[MAX_PATH];
            snprintf(skull_path, sizeof(skull_path), "%sassets\\media\\SKULL.png", exe_dir);
            if (image_load_from_file(skull_path, &g_skull_img)) {
                g_has_skull_img = true;
            } else if (image_load_from_file("assets\\media\\SKULL.png", &g_skull_img)) {
                g_has_skull_img = true;
            }
        }
    }
}

void enter_preview_mode(HWND hwnd) {
    g_mode_canvas = false;
    g_mode_element = false;
    g_mode_curve = false;
    g_mode_overlay = false;
    g_placing_frog = false;
    g_placing_coin = false;
    g_placing_cutout = false;
    g_placing_sprite = false;
    g_placing_bgalpha = false;
    g_placing_bgalpha_vector = false;
    g_picked_up_cutout = false;
    g_picked_up_sprite = false;
    g_picked_up_bgalpha = false;
    g_picked_up_coin = false;
    g_adjusting_overlay_priority = false;

    if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
    if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
    if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
    if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);

    deselect_all_objects();
    deselect_all_canvas_handles();

    HMENU hmenu = GetMenu(hwnd);
    if (hmenu) {
        CheckMenuItem(hmenu, ID_MENU_CANVAS_MODE, MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_ELEMENT, MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_CURVE, MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_OVERLAY, MF_UNCHECKED);
    }
    refresh_toolbar_buttons();
    sync_level_preview_state();
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void sync_level_preview_state(void) {
    g_level_preview_active = g_show_rolling_balls;
    g_level_preview_stored_state = g_show_rolling_balls;
}

void toggle_level_preview(HWND hwnd) {
    if (!g_has_canvas) return;
    g_show_rolling_balls = !g_show_rolling_balls;
    sync_level_preview_state();
    if (g_show_rolling_balls) {
        g_preview_anim_distance = 0.0f;
        g_preview_elapsed_ms = 0;
        load_level_preview_assets();
    }
    HMENU hmenu = hwnd ? GetMenu(hwnd) : NULL;
    if (hmenu) {
        CheckMenuItem(hmenu, ID_MENU_LEVEL_PREVIEW, g_show_rolling_balls ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_VIEW_ROLLING_BALLS, g_show_rolling_balls ? MF_CHECKED : MF_UNCHECKED);
    }
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void set_canvas_title_sanitized(const char *raw_title) {
    if (!raw_title) return;
    char clean[MAX_PATH] = {0};
    int j = 0;
    for (int i = 0; raw_title[i] != '\0' && j < 63; ++i) {
        char ch = raw_title[i];
        if (ch == '"' || ch == '<' || ch == '>' || ch == '&') continue;
        clean[j++] = ch;
    }
    clean[j] = '\0';

    char *start = clean;
    while (*start == ' ' || *start == '\t') start++;
    char *end = start + strlen(start);
    while (end > start && (*(end - 1) == ' ' || *(end - 1) == '\t')) end--;
    *end = '\0';

    if (start[0] == '\0') {
        if (g_canvas_name[0] != '\0') {
            snprintf(g_canvas_title, sizeof(g_canvas_title), "%s", g_canvas_name);
        } else {
            snprintf(g_canvas_title, sizeof(g_canvas_title), "Level");
        }
    } else {
        snprintf(g_canvas_title, sizeof(g_canvas_title), "%s", start);
    }
}

void sync_canvas_title_everywhere(const char *new_title, HWND sender_hwnd) {
    static bool s_in_title_sync = false;
    if (s_in_title_sync) return;
    s_in_title_sync = true;

    set_canvas_title_sanitized(new_title);

    /* 1. Sync to HUD Map Attribute edit box (Level Title - active skin aware) */
    if (g_edit_preview_title && IsWindow(g_edit_preview_title) && sender_hwnd != g_edit_preview_title) {
        char want_hud[128] = {0};
        zupather_get_active_variant_dispname(want_hud, sizeof(want_hud));
        char cur_hud[256] = {0};
        GetWindowTextA(g_edit_preview_title, cur_hud, sizeof(cur_hud));
        if (strcmp(cur_hud, want_hud) != 0) {
            bool prev_sync = g_in_map_attr_sync;
            g_in_map_attr_sync = true;
            SetWindowTextA(g_edit_preview_title, want_hud);
            g_in_map_attr_sync = prev_sync;
        }
    }

    /* 2. Sync to Save Canvas dialog if open (Canvas Title) */
    sync_save_dialog_title_if_open(g_canvas_title, sender_hwnd);

    /* 3. Update Window Title and Status Bar */
    update_window_title();
    update_status_bar();

    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        InvalidateRect(g_hwnd_main, NULL, FALSE);
    }

    s_in_title_sync = false;
}

static void zp_split_rel_dir_base(const char *raw_name, char *out_dir, size_t dir_sz, char *out_base, size_t base_sz) {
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
        if (out_base && base_sz > 0) {
            snprintf(out_base, base_sz, "%s", bn);
        }
    } else {
        const char *bn = (norm[0] == '_') ? (norm + 1) : norm;
        if (out_base && base_sz > 0) {
            snprintf(out_base, base_sz, "%s", bn);
        }
    }
}

static bool zp_resolve_overlay_in_folder_ex(const char *folder, const char *image_name, bool prefer_underscore, const char *const *exts, int ext_count, CanvasImage *out_img) {
    if (!folder || !folder[0] || !image_name || !image_name[0] || !out_img) return false;

    char rel_dir[160] = {0}, base_name[128] = {0};
    zp_split_rel_dir_base(image_name, rel_dir, sizeof(rel_dir), base_name, sizeof(base_name));
    if (!base_name[0]) return false;

    const char *prefixes[2];
    if (prefer_underscore) { prefixes[0] = "_"; prefixes[1] = ""; }
    else                   { prefixes[0] = "";  prefixes[1] = "_"; }

    char path[MAX_PATH];
    for (int p = 0; p < 2; ++p) {
        if (exts) {
            for (int e = 0; e < ext_count; ++e) {
                snprintf(path, sizeof(path), "%s/%s%s%s.%s", folder, rel_dir, prefixes[p], base_name, exts[e]);
                if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
                    if (image_load_from_file(path, out_img)) return true;
                }
            }
        }
        /* Direct extension already present in image_name */
        if (strchr(base_name, '.') != NULL) {
            snprintf(path, sizeof(path), "%s/%s%s%s", folder, rel_dir, prefixes[p], base_name);
            if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
                if (image_load_from_file(path, out_img)) return true;
            }
        }
    }

    if (zupather_is_custom_asset_path(image_name) && g_has_zuma_dir && g_zuma_levels_dir[0]) {
        char folder_clean[MAX_PATH];
        snprintf(folder_clean, sizeof(folder_clean), "%s", folder);
        size_t flen = strlen(folder_clean);
        while (flen > 0 && (folder_clean[flen - 1] == '/' || folder_clean[flen - 1] == '\\')) {
            folder_clean[--flen] = '\0';
        }
        const char *f_p1 = strrchr(folder_clean, '\\');
        const char *f_p2 = strrchr(folder_clean, '/');
        const char *folder_base = (f_p2 && (!f_p1 || f_p2 > f_p1)) ? (f_p2 + 1)
                                : (f_p1 ? (f_p1 + 1) : folder_clean);
        const char *base_ctx = (g_map_custom_dir[0]) ? g_map_custom_dir
                             : ((folder_base && folder_base[0]) ? folder_base : g_canvas_name);
        if (zupather_resolve_zuma_custom_path(g_zuma_levels_dir, base_ctx, image_name, prefer_underscore, exts, ext_count, path, sizeof(path))) {
            if (image_load_from_file(path, out_img)) return true;
        }
    }
    return false;
}

bool resolve_cutout_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img) {
    static const char *const kExts[] = {"webp", "gif", "png", "jpg", "jpeg", "bmp"};
    return zp_resolve_overlay_in_folder_ex(folder, image_name, true, kExts, 6, out_img);
}

bool resolve_sprite_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img) {
    static const char *const kExts[] = {"webp", "png", "jpg", "jpeg", "gif", "bmp"};
    return zp_resolve_overlay_in_folder_ex(folder, image_name, false, kExts, 6, out_img);
}

bool resolve_bgalpha_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img) {
    static const char *const kExts[] = {"webp", "png", "jpg", "jpeg", "gif", "bmp"};
    return zp_resolve_overlay_in_folder_ex(folder, image_name, true, kExts, 6, out_img);
}

void toggle_overlay_mode(HWND hwnd) {
    if (!g_has_canvas) return;
    g_mode_overlay = !g_mode_overlay;
    if (g_mode_overlay) {
        if (g_mode_canvas) {
            g_mode_canvas = false;
            if (g_btn_canvas) InvalidateRect(g_btn_canvas, NULL, TRUE);
            if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
            if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
        }
        g_mode_curve = false;
        g_mode_element = false;
        g_placing_frog = false;
        g_placing_coin = false;
        g_frog_hovered = false;
        g_hovered_coin_idx = -1;
        g_hud_overlay_guide_scroll_y = 0;
        g_hud_overlay_tools_scroll_y = 0;
        if (g_btn_canvas)  InvalidateRect(g_btn_canvas, NULL, TRUE);
        if (g_btn_element) InvalidateRect(g_btn_element, NULL, TRUE);
        if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
    } else {
        g_placing_cutout = false;
        g_placing_sprite = false;
        g_placing_bgalpha = false;
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
        g_hovered_cutout_idx = -1;
        g_hovered_sprite_idx = -1;
        g_hovered_bgalpha_idx = -1;
        g_hud_overlay_guide_scroll_y = 0;
        g_hud_overlay_tools_scroll_y = 0;
        free_pending_cutout();
        free_pending_sprite();
        free_pending_bgalpha();
        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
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
}

void trigger_add_cutout(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }
    if (g_placing_cutout) {
        bool was_picked = g_picked_up_cutout;
        g_picked_up_cutout = false;
        g_placing_cutout = false;
        free_pending_cutout();
        if (was_picked) {
            undo_snapshot_capture("Delete Cutout");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return;
    }

    char filepath[MAX_PATH] = {0};
    OPENFILENAMEA ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
    ofn.lpstrFile   = filepath;
    ofn.nMaxFile    = sizeof(filepath);
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    ofn.lpstrTitle  = "Select Cutout Image (Overlay Mask)";

    if (!GetOpenFileNameA(&ofn)) {
        return;
    }

    CanvasImage temp_img;
    memset(&temp_img, 0, sizeof(temp_img));
    if (!image_load_from_file(filepath, &temp_img)) {
        show_themed_notice_dialog(
            hwnd,
            "Load Failed - ZuPather",
            "Cutout Media Error",
            "Failed to load selected media as cutout overlay.\n\nPlease ensure the file format is supported and not corrupted.",
            480, 240
        );
        return;
    }

    if (temp_img.is_video) {
        show_video_load_warning(hwnd);
    } else {
        char ext[16] = {0};
        image_get_extension(filepath, ext, sizeof(ext));
        if (_stricmp(ext, "webp") == 0) {
            show_webp_patch_warning(hwnd);
        }
    }

    if (g_placing_frog) {
        g_placing_frog = false;
        if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
    }
    if (g_placing_coin) {
        g_placing_coin = false;
        if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
    }
    if (g_mode_curve) {
        g_mode_curve = false;
        if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
    }
    if (g_placing_sprite) {
        g_placing_sprite = false;
        free_pending_sprite();
    }
    if (g_placing_bgalpha) {
        g_placing_bgalpha = false;
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
        free_pending_bgalpha();
    }

    g_mode_overlay = true;

    free_pending_cutout();
    g_pending_cutout_img = temp_img;
    g_has_pending_cutout_img = true;
    strncpy(g_pending_cutout_filepath, filepath, sizeof(g_pending_cutout_filepath) - 1);

    generate_cutout_masks_internal(
        g_pending_cutout_img.hbm, g_pending_cutout_img.width, g_pending_cutout_img.height,
        &g_pending_cutout_mask_light, &g_pending_cutout_hdc_light,
        &g_pending_cutout_mask_dark, &g_pending_cutout_hdc_dark
    );

    g_placing_cutout = true;
    g_picked_up_cutout = false;
    g_hovered_cutout_idx = -1;

    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    g_mouse_screen_x = pt.x;
    g_mouse_screen_y = pt.y;

    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    SetFocus(hwnd);
}

void trigger_add_sprite(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }
    if (g_placing_sprite) {
        bool was_picked = g_picked_up_sprite;
        g_picked_up_sprite = false;
        g_placing_sprite = false;
        free_pending_sprite();
        if (was_picked) {
            undo_snapshot_capture("Delete Sprite");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return;
    }

    char filepath[MAX_PATH] = {0};
    OPENFILENAMEA ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
    ofn.lpstrFile   = filepath;
    ofn.nMaxFile    = sizeof(filepath);
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    ofn.lpstrTitle  = "Select Sprite Image (Decoration)";

    if (!GetOpenFileNameA(&ofn)) {
        return;
    }

    CanvasImage temp_img;
    memset(&temp_img, 0, sizeof(temp_img));
    if (!image_load_from_file(filepath, &temp_img)) {
        show_themed_notice_dialog(
            hwnd,
            "Load Failed - ZuPather",
            "Sprite Media Error",
            "Failed to load selected media as sprite overlay.\n\nPlease ensure the file format is supported and not corrupted.",
            480, 240
        );
        return;
    }

    if (temp_img.is_video) {
        show_video_load_warning(hwnd);
    } else {
        char ext[16] = {0};
        image_get_extension(filepath, ext, sizeof(ext));
        if (_stricmp(ext, "webp") == 0) {
            show_webp_patch_warning(hwnd);
        }
    }

    if (g_placing_frog) {
        g_placing_frog = false;
        if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
    }
    if (g_placing_coin) {
        g_placing_coin = false;
        if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
    }
    if (g_mode_curve) {
        g_mode_curve = false;
        if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
    }
    if (g_placing_cutout) {
        g_placing_cutout = false;
        free_pending_cutout();
    }
    if (g_placing_bgalpha) {
        g_placing_bgalpha = false;
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
        free_pending_bgalpha();
    }

    g_mode_overlay = true;

    free_pending_sprite();
    g_pending_sprite_img = temp_img;
    g_has_pending_sprite_img = true;
    strncpy(g_pending_sprite_filepath, filepath, sizeof(g_pending_sprite_filepath) - 1);

    g_placing_sprite = true;
    g_picked_up_sprite = false;
    g_hovered_sprite_idx = -1;

    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    g_mouse_screen_x = pt.x;
    g_mouse_screen_y = pt.y;

    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    SetFocus(hwnd);
}

void trigger_add_bgalpha(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }
    if (g_placing_bgalpha) {
        bool was_picked = g_picked_up_bgalpha;
        g_picked_up_bgalpha = false;
        g_placing_bgalpha = false;
        g_placing_bgalpha_vector = false;
        g_editing_bgalpha_idx = -1;
        free_pending_bgalpha();
        if (was_picked) {
            undo_snapshot_capture("Delete Background Alpha");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return;
    }

    char filepath[MAX_PATH] = {0};
    OPENFILENAMEA ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
    ofn.lpstrFile   = filepath;
    ofn.nMaxFile    = sizeof(filepath);
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    ofn.lpstrTitle  = "Select BackgroundAlpha Image (Level Transition)";

    if (!GetOpenFileNameA(&ofn)) {
        return;
    }

    CanvasImage temp_img;
    memset(&temp_img, 0, sizeof(temp_img));
    if (!image_load_from_file(filepath, &temp_img)) {
        show_themed_notice_dialog(
            hwnd,
            "Load Failed - ZuPather",
            "BackgroundAlpha Media Error",
            "Failed to load selected media as BackgroundAlpha overlay.\n\nPlease ensure the file format is supported and not corrupted.",
            480, 240
        );
        return;
    }

    if (temp_img.is_video) {
        show_video_load_warning(hwnd);
    } else {
        char ext[16] = {0};
        image_get_extension(filepath, ext, sizeof(ext));
        if (_stricmp(ext, "webp") == 0) {
            show_webp_patch_warning(hwnd);
        }
    }

    if (g_placing_frog) {
        g_placing_frog = false;
        if (g_btn_frog) InvalidateRect(g_btn_frog, NULL, TRUE);
    }
    if (g_placing_coin) {
        g_placing_coin = false;
        if (g_btn_coin) InvalidateRect(g_btn_coin, NULL, TRUE);
    }
    if (g_mode_curve) {
        g_mode_curve = false;
        if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
    }
    if (g_placing_cutout) {
        g_placing_cutout = false;
        free_pending_cutout();
    }
    if (g_placing_sprite) {
        g_placing_sprite = false;
        free_pending_sprite();
    }

    g_mode_overlay = true;

    free_pending_bgalpha();
    g_pending_bgalpha_img = temp_img;
    g_has_pending_bgalpha_img = true;
    strncpy(g_pending_bgalpha_filepath, filepath, sizeof(g_pending_bgalpha_filepath) - 1);

    g_placing_bgalpha = true;
    g_picked_up_bgalpha = false;
    g_placing_bgalpha_vector = false;
    g_editing_bgalpha_idx = -1;
    g_hovered_bgalpha_idx = -1;
    g_bgalpha_pending_vx = 0;
    g_bgalpha_pending_vy = 0;

    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hwnd, &pt);
    g_mouse_screen_x = pt.x;
    g_mouse_screen_y = pt.y;

    if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    SetFocus(hwnd);
}

bool trigger_replace_selected_overlay_image(HWND hwnd) {
    if (!g_has_canvas || !g_mode_overlay) return false;
    int sel_ba = get_active_selected_bgalpha_idx();
    int sel_co = get_active_selected_cutout_idx();
    int sel_sp = get_active_selected_sprite_idx();

    int target_kind = -1; /* 0 = Cutout, 1 = Sprite, 2 = BgAlpha */
    int target_idx  = -1;
    if (sel_sp >= 0 && sel_sp < g_sprite_count && (g_overlay_active_tab == 1 || (sel_co < 0 && sel_ba < 0))) {
        target_kind = 1; target_idx = sel_sp;
    } else if (sel_co >= 0 && sel_co < g_cutout_count && (g_overlay_active_tab == 0 || (sel_sp < 0 && sel_ba < 0))) {
        target_kind = 0; target_idx = sel_co;
    } else if (sel_ba >= 0 && sel_ba < g_bg_alpha_count) {
        target_kind = 2; target_idx = sel_ba;
    } else if (sel_co >= 0) {
        target_kind = 0; target_idx = sel_co;
    } else if (sel_sp >= 0) {
        target_kind = 1; target_idx = sel_sp;
    }

    if (target_kind < 0 || target_idx < 0) {
        show_themed_notice_dialog(hwnd, "Replace Overlay Image - ZuPather", "No Overlay Selected",
                                  "Select a Cutout, Sprite, or BackgroundAlpha overlay first to replace its image.", 440, 0);
        return false;
    }

    char filepath[MAX_PATH] = {0};
    OPENFILENAMEA ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = ZUPATHER_MEDIA_FILTER;
    ofn.lpstrFile   = filepath;
    ofn.nMaxFile    = sizeof(filepath);
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (target_kind == 0)      ofn.lpstrTitle = "Replace Cutout Image";
    else if (target_kind == 1) ofn.lpstrTitle = "Replace Sprite Image";
    else                       ofn.lpstrTitle = "Replace BackgroundAlpha Image";

    if (!GetOpenFileNameA(&ofn)) {
        return false;
    }

    CanvasImage temp_img;
    memset(&temp_img, 0, sizeof(temp_img));
    if (!image_load_from_file(filepath, &temp_img)) {
        show_themed_notice_dialog(
            hwnd,
            "Load Failed - ZuPather",
            "Replace Overlay Media Error",
            "Failed to load selected media.\n\nPlease ensure the file format is supported and not corrupted.",
            480, 240
        );
        return false;
    }

    if (temp_img.is_video) {
        show_video_load_warning(hwnd);
    } else {
        char ext[16] = {0};
        image_get_extension(filepath, ext, sizeof(ext));
        if (_stricmp(ext, "webp") == 0) {
            show_webp_patch_warning(hwnd);
        }
    }

    undo_ensure_baseline();
    if (target_kind == 0) {
        LevelCutout *co = &g_cutouts[target_idx];
        free_cutout(co);
        co->img = temp_img;
        co->has_img = true;
        snprintf(co->source_filepath, sizeof(co->source_filepath), "%s", filepath);
        co->image_name[0] = '\0';
        generate_cutout_masks_internal(
            co->img.hbm, co->img.width, co->img.height,
            &co->hbm_mask_light, &co->hdc_mask_light,
            &co->hbm_mask_dark, &co->hdc_mask_dark
        );
        sync_cutout_image_names();
        undo_snapshot_capture("Replace Cutout Image");
    } else if (target_kind == 1) {
        LevelSprite *sp = &g_sprites[target_idx];
        free_sprite(sp);
        sp->img = temp_img;
        sp->has_img = true;
        snprintf(sp->source_filepath, sizeof(sp->source_filepath), "%s", filepath);
        sp->image_name[0] = '\0';
        sync_sprite_image_names();
        undo_snapshot_capture("Replace Sprite Image");
    } else {
        LevelBackgroundAlpha *ba = &g_bg_alphas[target_idx];
        free_bgalpha(ba);
        ba->img = temp_img;
        ba->has_img = true;
        snprintf(ba->source_filepath, sizeof(ba->source_filepath), "%s", filepath);
        ba->image_name[0] = '\0';
        ba->mask_dirty_light = true;
        ba->mask_dirty_dark = true;
        sync_bgalpha_image_names();
        undo_snapshot_capture("Replace BackgroundAlpha Image");
    }

    invalidate_hud_cache();
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
    SetFocus(hwnd);
    return true;
}

static HANDLE s_hfont_mem[4] = {NULL, NULL, NULL, NULL};

static void load_embedded_font_res(int res_id, int slot) {
    HRSRC hRes = FindResourceA(NULL, MAKEINTRESOURCEA(res_id), (LPCSTR)RT_RCDATA);
    if (!hRes) return;
    HGLOBAL hMem = LoadResource(NULL, hRes);
    if (!hMem) return;
    DWORD sz = SizeofResource(NULL, hRes);
    const void *ptr = LockResource(hMem);
    if (!ptr || sz == 0) return;
    DWORD num_fonts = 0;
    HANDLE h = AddFontMemResourceEx((PVOID)ptr, sz, NULL, &num_fonts);
    if (h) {
        s_hfont_mem[slot] = h;
    }
}

void init_fonts(void) {
    /* 1. Register process-private embedded fonts directly from RAM (100% portable) */
    load_embedded_font_res(IDR_FONT_ATKINSON_REGULAR, 0);
    load_embedded_font_res(IDR_FONT_ATKINSON_BOLD, 1);
    load_embedded_font_res(IDR_FONT_JETBRAINS_REGULAR, 2);
    load_embedded_font_res(IDR_FONT_JETBRAINS_BOLD, 3);

    g_font_primary_regular = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, FONT_PRIMARY_NAME);
    g_font_primary_bold = CreateFontA(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, FONT_PRIMARY_NAME);
    g_font_title_bold = CreateFontA(-18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, FONT_PRIMARY_NAME);
    g_font_mono_regular = CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, FONT_SECONDARY_NAME);
    g_font_mono_bold = CreateFontA(-12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, FONT_SECONDARY_NAME);

    if (!g_font_primary_regular) g_font_primary_regular = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (!g_font_primary_bold)    g_font_primary_bold    = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (!g_font_title_bold)      g_font_title_bold      = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (!g_font_mono_regular)    g_font_mono_regular    = (HFONT)GetStockObject(SYSTEM_FIXED_FONT);
    if (!g_font_mono_bold)       g_font_mono_bold       = (HFONT)GetStockObject(SYSTEM_FIXED_FONT);
}

void destroy_fonts(void) {
    if (g_font_primary_regular) DeleteObject(g_font_primary_regular);
    if (g_font_primary_bold)    DeleteObject(g_font_primary_bold);
    if (g_font_title_bold)      DeleteObject(g_font_title_bold);
    if (g_font_mono_regular)    DeleteObject(g_font_mono_regular);
    if (g_font_mono_bold)       DeleteObject(g_font_mono_bold);

    for (int i = 0; i < 4; ++i) {
        if (s_hfont_mem[i]) {
            RemoveFontMemResourceEx(s_hfont_mem[i]);
            s_hfont_mem[i] = NULL;
        }
    }
}

int get_workspace_height(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int client_h = rc.bottom - rc.top;
    int status_h = 24;
    if (g_hwnd_status) {
        RECT rcs;
        GetWindowRect(g_hwnd_status, &rcs);
        status_h = rcs.bottom - rcs.top;
    }
    int work_h = client_h - TOOLBAR_HEIGHT - status_h;
    return work_h > 0 ? work_h : 0;
}

void get_canvas_screen_rect(int client_w, int work_h, RECT *out_rc) {
    if (!g_has_canvas) {
        SetRect(out_rc, 0, 0, 0, 0);
        return;
    }
    float scaled_w = (float)g_canvas_w * g_zoom;
    float scaled_h = (float)g_canvas_h * g_zoom;

    float center_x = (float)client_w * 0.5f + g_pan_x;
    float center_y = (float)TOOLBAR_HEIGHT + (float)work_h * 0.5f + g_pan_y;

    out_rc->left   = (int)roundf(center_x - scaled_w * 0.5f);
    out_rc->top    = (int)roundf(center_y - scaled_h * 0.5f);
    out_rc->right  = (int)roundf(center_x + scaled_w * 0.5f);
    out_rc->bottom = (int)roundf(center_y + scaled_h * 0.5f);
}

void screen_to_canvas(int client_w, int work_h, int sx, int sy, float *out_cx, float *out_cy) {
    if (!g_has_canvas) {
        *out_cx = -1.0f;
        *out_cy = -1.0f;
        return;
    }
    RECT rc;
    get_canvas_screen_rect(client_w, work_h, &rc);
    *out_cx = ((float)sx - (float)rc.left) / g_zoom;
    *out_cy = ((float)sy - (float)rc.top) / g_zoom;
}

static void sb_set_pane_if_changed(int pane, char *cache, size_t cap, const char *text) {
    if (!text) text = "";
    if (strcmp(cache, text) != 0) {
        snprintf(cache, cap, "%s", text);
        SendMessageA(g_hwnd_status, SB_SETTEXTA, (WPARAM)pane | SBT_OWNERDRAW | SBT_NOBORDERS, (LPARAM)cache);
    }
}

void update_status_bar(void) {
    if (!g_hwnd_status) return;

    static HWND s_prev_sb_hwnd = NULL;
    static char s_prev_sb0[256] = {0};
    static char s_prev_sb1[64]  = {0};
    static char s_prev_sb2[64]  = {0};
    static char s_prev_sb3[64]  = {0};
    if (s_prev_sb_hwnd != g_hwnd_status) {
        s_prev_sb_hwnd = g_hwnd_status;
        s_prev_sb0[0] = '\0';
        s_prev_sb1[0] = '\0';
        s_prev_sb2[0] = '\0';
        s_prev_sb3[0] = '\0';
    }

    if (!g_has_canvas) {
        sb_set_pane_if_changed(0, s_prev_sb0, sizeof(s_prev_sb0), "No active canvas | Ctrl+N: New Canvas | Ctrl+O: Open Canvas | Ctrl+Shift+M: Map Manager");
        sb_set_pane_if_changed(1, s_prev_sb1, sizeof(s_prev_sb1), "---");
        sb_set_pane_if_changed(2, s_prev_sb2, sizeof(s_prev_sb2), "X: ---");
        sb_set_pane_if_changed(3, s_prev_sb3, sizeof(s_prev_sb3), "Y: ---");
        return;
    }

    static char buf_info[256];
    if (g_mode_curve) {
        const char *sub_name = "Draw Mode";
        if (g_curve_submode == CURVE_SUBMODE_PRIORITY) sub_name = "Priority Mode";
        else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) sub_name = "Tunnel Mode";
        else if (g_curve_submode == CURVE_SUBMODE_CLAMP) sub_name = "Clump Mode";
        else if (g_curve_submode == CURVE_SUBMODE_DIFF) sub_name = "ZR Difficulty (Zuma's Revenge Only)";
        int sel_node_cnt = 0;
        for (int p = 0; p < g_path_count; ++p) {
            for (int i = 0; i < g_paths[p].node_count; ++i) {
                if (g_paths[p].nodes[i].selected) sel_node_cnt++;
            }
        }
        if (g_curve_submode == CURVE_SUBMODE_DRAW && g_hovered_curve_seg_path >= 0 && g_hovered_curve_seg_path < g_path_count) {
            snprintf(buf_info, sizeof(buf_info),
                     "Curve [Draw Mode] | Path #%d (Segment %d-%d) | Alt+LMB: Insert Node Between Points | Drag: Adjust",
                     g_hovered_curve_seg_path + 1, g_hovered_curve_seg_idx + 1, g_hovered_curve_seg_idx + 2);
        } else if (sel_node_cnt > 0) {
            snprintf(buf_info, sizeof(buf_info),
                     "Curve [%s] | %d Selected Node%s | Delete: Remove | Arrows: Nudge 1px | Ctrl+D: Deselect",
                     sub_name, sel_node_cnt, sel_node_cnt > 1 ? "s" : "");
        } else if (g_curve_submode == CURVE_SUBMODE_DIFF) {
            bool *zr_en = NULL;
            int pidx = -1;
            const ZrCurveParams *zr = get_active_zr_params(&zr_en, &pidx);
            const char *pname = (pidx >= 0 && pidx < MAX_PATHS) ? g_paths[pidx].name : "No Curve Yet";
            snprintf(buf_info, sizeof(buf_info),
                     "Curve [%.48s] | %s [%.32s] | %s | Spd %.2f | %dc | %d",
                     sub_name,
                     (pidx >= 0 && pidx < MAX_PATHS) ? "Path" : "Staging",
                     pname,
                     (zr_en && *zr_en) ? "Enabled" : "Optional",
                     zr->speed, zr->num_colors, zr->score_target);
        } else if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
            if (g_curve_submode == CURVE_SUBMODE_DRAW) {
                snprintf(buf_info, sizeof(buf_info),
                         "Curve [%s] | Path #%d [%s]: %d nodes | LMB: Continue Path | RMB: Finish Curve | Ctrl+Click: Select Point",
                         sub_name, g_active_path_idx + 1, g_paths[g_active_path_idx].name, g_paths[g_active_path_idx].node_count);
            } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
                float sp_px = clamp_to_pixel_spacing(g_var_clamp_val);
                if (g_var_clamp_val >= 0.995f) {
                    bool full_tp = (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) &&
                                   bezier_path_has_full_path_teleport(&g_paths[g_active_path_idx]);
                    if (full_tp) {
                        snprintf(buf_info, sizeof(buf_info),
                                 "Curve [Clump Mode] | Value: +1.00 (Teleport) | WARNING: Full-Path Teleport (Instant Loss [Testing])");
                    } else {
                        snprintf(buf_info, sizeof(buf_info),
                                 "Curve [Clump Mode] | Value: +1.00 (Teleport / Gaps: Inf) [ZuCompleluxe v0.6.2+ | Vanilla & v0.6.1.4: Max Loose]");
                    }
                } else if (g_var_clamp_val <= -0.995f) {
                    snprintf(buf_info, sizeof(buf_info),
                             "Curve [Clump Mode] | Value: -1.00 (0.0 px - Ball Trap | Len: Inf [Testing]) | LMB Drag: Paint Trap Span");
                } else if (sp_px > 40.7f) {
                    snprintf(buf_info, sizeof(buf_info),
                             "Curve [Clump Mode] | Value: %+.2f (Spacing: %.1f px) [ZuCompleluxe v0.6.2+ Exact | Vanilla Cap: ~41-57 px]",
                             g_var_clamp_val, sp_px);
                } else {
                    snprintf(buf_info, sizeof(buf_info),
                             "Curve [Clump Mode] | Value: %+.2f (Spacing: %.1f px) | LMB Drag: Paint Clump Span",
                             g_var_clamp_val, sp_px);
                }
            } else {
                snprintf(buf_info, sizeof(buf_info),
                         "Curve [%s] | Path #%d [%s]: %d nodes | LMB: Paint Attribute Span | Ctrl+Click: Select Point",
                         sub_name, g_active_path_idx + 1, g_paths[g_active_path_idx].name, g_paths[g_active_path_idx].node_count);
            }
        } else {
            snprintf(buf_info, sizeof(buf_info),
                     "Curve [%s] | No active path | LMB: New Path #%d",
                     sub_name, g_path_count + 1);
        }
    } else if (g_placing_frog) {
        if (g_mouse_inside_canvas) {
            snprintf(buf_info, sizeof(buf_info), "Set Frog Position: [gx=%d, gy=%d] | LMB: Confirm | Esc: Cancel",
                     (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y));
        } else {
            snprintf(buf_info, sizeof(buf_info), "Set Frog Position: Hover cursor over desired position | LMB: Confirm | Esc: Cancel");
        }
    } else if (g_placing_coin) {
        if (g_mouse_inside_canvas) {
            snprintf(buf_info, sizeof(buf_info), "Add Coin (Treasure Point #%d): [x=%d, y=%d] | LMB: Place | Esc: Cancel",
                     g_treasure_point_count + 1, (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y));
        } else {
            snprintf(buf_info, sizeof(buf_info), "Add Coin (Treasure Point #%d): Hover cursor over desired position | LMB: Place | Esc: Cancel",
                     g_treasure_point_count + 1);
        }
    } else if (g_placing_bgalpha_vector && g_editing_bgalpha_idx >= 0) {
        snprintf(buf_info, sizeof(buf_info), "Adjust Motion: Aim cursor around donut to set Vx/Vy [%d, %d] | LMB: Confirm | RMB / Esc: Cancel",
                 g_bgalpha_pending_vx, g_bgalpha_pending_vy);
    } else if (g_placing_bgalpha) {
        if (g_placing_bgalpha_vector) {
            snprintf(buf_info, sizeof(buf_info), "BackgroundAlpha Step 2: Aim cursor around donut to set Vx/Vy [%d, %d] | LMB: Confirm | RMB / Esc: Cancel",
                     g_bgalpha_pending_vx, g_bgalpha_pending_vy);
        } else if (g_mouse_inside_canvas) {
            snprintf(buf_info, sizeof(buf_info), "BackgroundAlpha Step 1: Anchor [x=%d, y=%d] | LMB: Anchor | Esc: Cancel",
                     (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y));
        } else {
            snprintf(buf_info, sizeof(buf_info), "BackgroundAlpha Step 1: Hover cursor over desired position | LMB: Anchor | Esc: Cancel");
        }
    } else if (g_placing_cutout) {
        if (g_mouse_inside_canvas) {
            snprintf(buf_info, sizeof(buf_info), "Place Cutout (Tunnel #%d): [x=%d, y=%d] | Pri: %d (Wheel: Pri) | LMB: Confirm | Esc: Cancel",
                     g_cutout_count + 1, (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y), g_overlay_current_prio);
        } else {
            snprintf(buf_info, sizeof(buf_info), "Place Cutout (Tunnel #%d): Hover cursor over desired position | Pri: %d (Wheel: Pri) | LMB: Confirm | Esc: Cancel",
                     g_cutout_count + 1, g_overlay_current_prio);
        }
    } else if (g_placing_sprite) {
        if (g_mouse_inside_canvas) {
            snprintf(buf_info, sizeof(buf_info), "Place Sprite (Sprite #%d): [x=%d, y=%d] | Pri: %d (Wheel: Pri) | LMB: Confirm | Esc: Cancel",
                     g_sprite_count + 1, (int)roundf(g_canvas_mouse_x), (int)roundf(g_canvas_mouse_y), g_overlay_current_prio);
        } else {
            snprintf(buf_info, sizeof(buf_info), "Place Sprite (Sprite #%d): Hover cursor over desired position | Pri: %d (Wheel: Pri) | LMB: Confirm | Esc: Cancel",
                     g_sprite_count + 1, g_overlay_current_prio);
        }
    } else if (g_frog_hovered && g_mode_element) {
        int _sfgx = g_frog_gx, _sfgy = g_frog_gy; zupather_get_effective_frog(&_sfgx, &_sfgy);
    snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Frog: [gx=%d, gy=%d] (LMB: Reposition / Follow cursor)",
                 g_canvas_name, _sfgx, _sfgy);
    } else if (g_mode_element && g_hovered_coin_idx >= 0 && g_hovered_coin_idx < g_treasure_point_count) {
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Coin #%d: [x=%d, y=%d] (LMB: Reposition / Follow cursor | RMB: Delete)",
                 g_canvas_name, g_hovered_coin_idx + 1,
                 g_treasure_points[g_hovered_coin_idx].x, g_treasure_points[g_hovered_coin_idx].y);
    } else if (g_mode_overlay && g_hovered_bgalpha_idx >= 0 && g_hovered_bgalpha_idx < g_bg_alpha_count) {
        LevelBackgroundAlpha *ba = &g_bg_alphas[g_hovered_bgalpha_idx];
        const char *b_id = ba->image_name[0] ? ba->image_name : ((g_bg_alpha_count == 1) ? "bgalpha" : "bgalpha1");
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | BgAlpha ID: %s (#%d) | Vx: %d, Vy: %d | [x=%d, y=%d] (LMB: Move | RMB: Delete)",
                 g_canvas_name, b_id, g_hovered_bgalpha_idx + 1,
                 ba->vx, ba->vy, ba->x, ba->y);
    } else if (g_mode_overlay && g_hovered_cutout_idx >= 0 && g_hovered_cutout_idx < g_cutout_count) {
        LevelCutout *co = &g_cutouts[g_hovered_cutout_idx];
        const char *c_id = co->image_name[0] ? co->image_name : ((g_cutout_count == 1) ? "tunnel" : "tunnel1");
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Cutout ID: %s (#%d) | Priority: %d | [x=%d, y=%d] (LMB: Move | RMB: Delete)",
                 g_canvas_name, c_id, g_hovered_cutout_idx + 1,
                 co->pri, co->x, co->y);
    } else if (g_mode_overlay && g_hovered_sprite_idx >= 0 && g_hovered_sprite_idx < g_sprite_count) {
        LevelSprite *sp = &g_sprites[g_hovered_sprite_idx];
        const char *s_id = sp->image_name[0] ? sp->image_name : ((g_sprite_count == 1) ? "sprite" : "sprite1");
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Sprite ID: %s (#%d) | Priority: %d | [x=%d, y=%d] (LMB: Move | RMB: Delete)",
                 g_canvas_name, s_id, g_hovered_sprite_idx + 1,
                 sp->pri, sp->x, sp->y);
    } else if (g_mode_canvas && is_any_canvas_handle_selected()) {
        int sel_cnt = get_selected_canvas_handle_count();
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | %d Selected Handle%s | Arrows: Nudge 1px | Ctrl+D: Deselect | Esc: Cancel",
                 g_canvas_name, sel_cnt, sel_cnt > 1 ? "s" : "");
    } else if (get_selected_object_count() > 0) {
        int sel_cnt = get_selected_object_count();
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | %d Selected Object%s | Delete: Remove | Arrows: Nudge 1px | Ctrl+D: Deselect",
                 g_canvas_name, sel_cnt, sel_cnt > 1 ? "s" : "");
    } else if (g_mode_element) {
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Element Mode | Ctrl+P: Frog (%s) | Ctrl+K: Add Coin (%d placed) | Ctrl+E: Exit",
                 g_canvas_name, g_has_frog ? "Set" : "Not Set", g_treasure_point_count);
    } else if (g_mode_overlay) {
        snprintf(buf_info, sizeof(buf_info), "Canvas: %s | Overlay Mode | Cutouts: %d | Sprites: %d | BgAlpha: %d | Pri: %d | Ctrl+Shift+O: Exit",
                 g_canvas_name, g_cutout_count, g_sprite_count, g_bg_alpha_count, g_overlay_current_prio);
    } else {
        if (g_hud_map_attr_hover != MAP_ATTR_HOVER_NONE) {
            const char *h_status = get_map_attr_hover_status(g_hud_map_attr_hover);
            snprintf(buf_info, sizeof(buf_info), "Canvas: %s | %s", g_canvas_name, h_status ? h_status : "");
        } else if (g_show_rolling_balls) {
            snprintf(buf_info, sizeof(buf_info), "Canvas: %s (%dx%d) | Preview Mode | Rolling Balls: ON (Ctrl+L to hide) | 1: Canvas | 2: Curve | 3: Element | 4: Overlay",
                     g_canvas_name, g_canvas_w, g_canvas_h);
        } else {
            snprintf(buf_info, sizeof(buf_info), "Canvas: %s (%dx%d) | Preview Mode | 1: Canvas | 2: Curve | 3: Element | 4: Overlay | Ctrl+L: Rolling Balls",
                     g_canvas_name, g_canvas_w, g_canvas_h);
        }
    }

    if (g_active_edit_variant[0]) {
        char disp_buf[128] = {0};
        zupather_get_active_variant_dispname(disp_buf, sizeof(disp_buf));
        char skin_prefix[192];
        snprintf(skin_prefix, sizeof(skin_prefix), "[Skin: %s | %s] ", g_active_edit_variant, disp_buf[0] ? disp_buf : g_active_edit_variant);
        size_t plen = strlen(skin_prefix);
        size_t blen = strlen(buf_info);
        if (plen + blen < sizeof(buf_info)) {
            memmove(buf_info + plen, buf_info, blen + 1);
            memcpy(buf_info, skin_prefix, plen);
        } else {
            char merged[384];
            snprintf(merged, sizeof(merged), "%s%s", skin_prefix, buf_info);
            snprintf(buf_info, sizeof(buf_info), "%s", merged);
        }
    }

    static char buf_zoom[64];
    snprintf(buf_zoom, sizeof(buf_zoom), "Zoom: %d%%", (int)roundf(g_zoom * 100.0f));

    static char buf_x[64];
    static char buf_y[64];
    snprintf(buf_x, sizeof(buf_x), "X: %.1f px", g_canvas_mouse_x);
    snprintf(buf_y, sizeof(buf_y), "Y: %.1f px", g_canvas_mouse_y);

    sb_set_pane_if_changed(0, s_prev_sb0, sizeof(s_prev_sb0), buf_info);
    sb_set_pane_if_changed(1, s_prev_sb1, sizeof(s_prev_sb1), buf_zoom);
    sb_set_pane_if_changed(2, s_prev_sb2, sizeof(s_prev_sb2), buf_x);
    sb_set_pane_if_changed(3, s_prev_sb3, sizeof(s_prev_sb3), buf_y);
}

void zoom_to_fit(HWND hwnd) {
    if (!g_has_canvas) return;
    RECT rc;
    GetClientRect(hwnd, &rc);
    int client_w = rc.right - rc.left;
    int work_h = get_workspace_height(hwnd);

    int pad_x = 40;
    int pad_y = 40;
    int avail_w = client_w - pad_x;
    int avail_h = work_h - pad_y;
    if (avail_w < 50) avail_w = 50;
    if (avail_h < 50) avail_h = 50;

    float zx = (float)avail_w / (float)g_canvas_w;
    float zy = (float)avail_h / (float)g_canvas_h;
    float fit_zoom = (zx < zy) ? zx : zy;

    if (fit_zoom > 4.0f)  fit_zoom = 4.0f;
    if (fit_zoom < 0.25f) fit_zoom = 0.25f;

    g_zoom = fit_zoom;
    g_pan_x = 0.0f;
    g_pan_y = 0.0f;

    update_status_bar();
    InvalidateRect(hwnd, NULL, FALSE);
}

void set_canvas_size(HWND hwnd, int new_w, int new_h) {
    if (new_w <= 0 || new_h <= 0) return;
    g_canvas_w = new_w;
    g_canvas_h = new_h;
    g_has_canvas = true;

    if (g_canvas_name[0] == '\0') {
        strncpy(g_canvas_name, "Untitled Canvas", sizeof(g_canvas_name) - 1);
    }
    if (g_canvas_title[0] == '\0') {
        strncpy(g_canvas_title, g_canvas_name, sizeof(g_canvas_title) - 1);
    }
    update_window_title();

    if (g_edit_w && g_edit_h) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", g_canvas_w);
        SetWindowTextA(g_edit_w, buf);
        snprintf(buf, sizeof(buf), "%d", g_canvas_h);
        SetWindowTextA(g_edit_h, buf);
    }
    if (g_edit_cv_w && g_edit_cv_h) {
        g_in_canvas_edit_sync = true;
        char buf[32];
        if (GetFocus() != g_edit_cv_w) {
            snprintf(buf, sizeof(buf), "%d", g_canvas_w);
            SetWindowTextA(g_edit_cv_w, buf);
        }
        if (GetFocus() != g_edit_cv_h) {
            snprintf(buf, sizeof(buf), "%d", g_canvas_h);
            SetWindowTextA(g_edit_cv_h, buf);
        }
        g_in_canvas_edit_sync = false;
    }

    /* Update Menu checkmarks */
    HMENU hmenu = GetMenu(hwnd);
    if (hmenu) {
        CheckMenuItem(hmenu, ID_MENU_CANVAS_640_480,  (g_canvas_w == 640 && g_canvas_h == 480)   ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_800_600,  (g_canvas_w == 800 && g_canvas_h == 600)   ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_1200_675, (g_canvas_w == 1200 && g_canvas_h == 675) ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem(hmenu, ID_MENU_CANVAS_1280_720, (g_canvas_w == 1280 && g_canvas_h == 720)  ? MF_CHECKED : MF_UNCHECKED);
    }

    update_status_bar();
    InvalidateRect(hwnd, NULL, FALSE);
}

/* 45-degree angle snapping helper (Affinity / Illustrator style) */
void snap_vector_45_deg(float dx, float dy, float *out_dx, float *out_dy) {
    double len = hypot((double)dx, (double)dy);
    if (len < 1e-4) {
        *out_dx = dx;
        *out_dy = dy;
        return;
    }
    double angle = atan2((double)dy, (double)dx);
    const double SNAP_STEP = 3.14159265358979323846 / 4.0; /* 45 degrees */
    int step_idx = (int)round(angle / SNAP_STEP);
    step_idx = ((step_idx % 8) + 8) % 8;

    switch (step_idx) {
        case 0: /* 0 deg: East (+X, horizontal right) */
            *out_dx = (float)len;
            *out_dy = 0.0f;
            break;
        case 1: /* 45 deg: South-East (+X, +Y) */
            *out_dx = (float)(len * 0.7071067811865475);
            *out_dy = (float)(len * 0.7071067811865475);
            break;
        case 2: /* 90 deg: South (+Y, vertical down) */
            *out_dx = 0.0f;
            *out_dy = (float)len;
            break;
        case 3: /* 135 deg: South-West (-X, +Y) */
            *out_dx = (float)(-len * 0.7071067811865475);
            *out_dy = (float)(len * 0.7071067811865475);
            break;
        case 4: /* 180 deg: West (-X, horizontal left) */
            *out_dx = (float)(-len);
            *out_dy = 0.0f;
            break;
        case 5: /* 225 deg: North-West (-X, -Y) */
            *out_dx = (float)(-len * 0.7071067811865475);
            *out_dy = (float)(-len * 0.7071067811865475);
            break;
        case 6: /* 270 deg: North (-Y, vertical up) */
            *out_dx = 0.0f;
            *out_dy = (float)(-len);
            break;
        case 7: /* 315 deg: North-East (+X, -Y) */
            *out_dx = (float)(len * 0.7071067811865475);
            *out_dy = (float)(-len * 0.7071067811865475);
            break;
        default:
            *out_dx = dx;
            *out_dy = dy;
            break;
    }
}

/* Unified Selection Handlers (Canvas Mode, Curve Mode, Element Mode, Overlay Mode) */
void handle_select_all(HWND hwnd) {
    if (!g_has_canvas) return;
    if (g_mode_canvas) {
        select_all_canvas_handles();
    } else if (g_mode_curve) {
        if (g_show_curve) {
            for (int p = 0; p < g_path_count; ++p) {
                for (int i = 0; i < g_paths[p].node_count; ++i) {
                    g_paths[p].nodes[i].selected = true;
                }
            }
            if (g_active_path_idx < 0 && g_path_count > 0) {
                g_active_path_idx = 0;
            }
        }
    } else if (g_mode_element) {
        if (zupather_is_frog_visible()) g_frog_selected = true;
        for (int i = 0; i < g_treasure_point_count; ++i) {
            if (zupather_is_coin_visible(i)) g_treasure_points[i].selected = true;
        }
    } else if (g_mode_overlay) {
        for (int i = 0; i < g_cutout_count; ++i) {
            if (zupather_is_cutout_visible(i)) g_cutouts[i].selected = true;
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            if (zupather_is_sprite_visible(i)) g_sprites[i].selected = true;
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            if (zupather_is_bgalpha_visible(i)) g_bg_alphas[i].selected = true;
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void handle_invert_selection(HWND hwnd) {
    if (!g_has_canvas) return;
    if (g_mode_canvas) {
        invert_canvas_handle_selection();
    } else if (g_mode_curve) {
        if (g_show_curve) {
            int first_sel_path = -1;
            for (int p = 0; p < g_path_count; ++p) {
                for (int i = 0; i < g_paths[p].node_count; ++i) {
                    g_paths[p].nodes[i].selected = !g_paths[p].nodes[i].selected;
                    if (g_paths[p].nodes[i].selected && first_sel_path < 0) {
                        first_sel_path = p;
                    }
                }
            }
            if (first_sel_path >= 0) {
                g_active_path_idx = first_sel_path;
            }
        }
    } else if (g_mode_element) {
        if (zupather_is_frog_visible()) g_frog_selected = !g_frog_selected;
        else g_frog_selected = false;
        for (int i = 0; i < g_treasure_point_count; ++i) {
            g_treasure_points[i].selected = zupather_is_coin_visible(i) ? !g_treasure_points[i].selected : false;
        }
    } else if (g_mode_overlay) {
        for (int i = 0; i < g_cutout_count; ++i) {
            g_cutouts[i].selected = zupather_is_cutout_visible(i) ? !g_cutouts[i].selected : false;
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            g_sprites[i].selected = zupather_is_sprite_visible(i) ? !g_sprites[i].selected : false;
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            g_bg_alphas[i].selected = zupather_is_bgalpha_visible(i) ? !g_bg_alphas[i].selected : false;
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void handle_deselect_all(HWND hwnd) {
    if (!g_has_canvas) return;
    if (g_mode_canvas) {
        deselect_all_canvas_handles();
    } else if (g_mode_curve) {
        g_active_node_idx = -1;
        if (g_pen_drag_state == PEN_DRAG_MARQUEE) {
            free_marquee_snapshot();
        }
        g_pen_drag_state = PEN_DRAG_NONE;
        for (int p = 0; p < g_path_count; ++p) {
            for (int i = 0; i < g_paths[p].node_count; ++i) {
                g_paths[p].nodes[i].selected = false;
            }
        }
    }
    deselect_all_objects();
    InvalidateRect(hwnd, NULL, FALSE);
    update_status_bar();
}

void deselect_all_canvas_handles(void) {
    for (int i = 1; i <= 9; ++i) {
        g_canvas_handle_selected[i] = false;
    }
}

void select_all_canvas_handles(void) {
    for (int i = 1; i <= 9; ++i) {
        g_canvas_handle_selected[i] = true;
    }
}

void invert_canvas_handle_selection(void) {
    for (int i = 1; i <= 9; ++i) {
        g_canvas_handle_selected[i] = !g_canvas_handle_selected[i];
    }
}

bool is_any_canvas_handle_selected(void) {
    for (int i = 1; i <= 9; ++i) {
        if (g_canvas_handle_selected[i]) return true;
    }
    return false;
}

int get_selected_canvas_handle_count(void) {
    int cnt = 0;
    for (int i = 1; i <= 9; ++i) {
        if (g_canvas_handle_selected[i]) cnt++;
    }
    return cnt;
}

void snapshot_canvas_handle_selection(void) {
    for (int i = 1; i <= 9; ++i) {
        g_snap_canvas_handle_selected[i] = g_canvas_handle_selected[i];
    }
}

void get_canvas_handle_screen_point(int client_w, int work_h, CanvasHandleType ht, int *out_x, int *out_y) {
    RECT rc;
    get_canvas_screen_rect(client_w, work_h, &rc);
    int cx = (rc.left + rc.right) / 2;
    int cy = (rc.top + rc.bottom) / 2;
    int hx = cx, hy = cy;

    switch (ht) {
        case CANVAS_HANDLE_TOP:          hx = cx; hy = rc.top - 8; break;
        case CANVAS_HANDLE_BOTTOM:       hx = cx; hy = rc.bottom + 8; break;
        case CANVAS_HANDLE_LEFT:         hx = rc.left - 8; hy = cy; break;
        case CANVAS_HANDLE_RIGHT:        hx = rc.right + 8; hy = cy; break;
        case CANVAS_HANDLE_TOP_LEFT:     hx = rc.left - 8; hy = rc.top - 8; break;
        case CANVAS_HANDLE_TOP_RIGHT:    hx = rc.right + 8; hy = rc.top - 8; break;
        case CANVAS_HANDLE_BOTTOM_LEFT:  hx = rc.left - 8; hy = rc.bottom + 8; break;
        case CANVAS_HANDLE_BOTTOM_RIGHT: hx = rc.right + 8; hy = rc.bottom + 8; break;
        case CANVAS_HANDLE_CENTER_MOVE:  hx = cx; hy = cy; break;
        default: break;
    }

    if (out_x) *out_x = hx;
    if (out_y) *out_y = hy;
}

void update_canvas_handle_marquee_selection(int min_sx, int min_sy, int max_sx, int max_sy, int client_w, int work_h) {
    for (int ht = 1; ht <= 9; ++ht) {
        int hx = 0, hy = 0;
        get_canvas_handle_screen_point(client_w, work_h, (CanvasHandleType)ht, &hx, &hy);

        int r = 8;
        bool inside = !(hx + r < min_sx || hx - r > max_sx || hy + r < min_sy || hy - r > max_sy);
        bool base = g_snap_canvas_handle_selected[ht];

        switch (g_obj_marquee_mode) {
            case MARQUEE_MODE_REPLACE:  g_canvas_handle_selected[ht] = inside; break;
            case MARQUEE_MODE_ADD:      g_canvas_handle_selected[ht] = base || inside; break;
            case MARQUEE_MODE_SUBTRACT: g_canvas_handle_selected[ht] = base && !inside; break;
            case MARQUEE_MODE_TOGGLE:   g_canvas_handle_selected[ht] = inside ? !base : base; break;
        }
    }
}


void shift_all_canvas_objects(int dx, int dy) {
    if (dx == 0 && dy == 0) return;

    /* 1. Frog */
    if (g_has_frog) {
        g_frog_gx += dx;
        g_frog_gy += dy;
    }

    /* 2. Coins (Treasure Points) */
    for (int i = 0; i < g_treasure_point_count; ++i) {
        g_treasure_points[i].x += dx;
        g_treasure_points[i].y += dy;
    }

    /* 3. Cutouts */
    for (int i = 0; i < g_cutout_count; ++i) {
        g_cutouts[i].x += dx;
        g_cutouts[i].y += dy;
    }

    /* 4. Sprites */
    for (int i = 0; i < g_sprite_count; ++i) {
        g_sprites[i].x += dx;
        g_sprites[i].y += dy;
    }

    /* 5. BackgroundAlphas */
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        g_bg_alphas[i].x += dx;
        g_bg_alphas[i].y += dy;
    }

    /* 6. Vector Curves */
    for (int p = 0; p < g_path_count; ++p) {
        for (int n = 0; n < g_paths[p].node_count; ++n) {
            BezierNode *nd = &g_paths[p].nodes[n];
            nd->x += (float)dx;
            nd->y += (float)dy;
        }
        path_cache_invalidate(&g_paths[p]);
    }
}

void zupather_sync_subpixel_state(void) {
    if (!g_frog_has_subpixel) {
        g_frog_fx = (float)g_frog_gx;
        g_frog_fy = (float)g_frog_gy;
        g_frog_sync_gx = g_frog_gx;
        g_frog_sync_gy = g_frog_gy;
        g_frog_has_subpixel = true;
    } else {
        if (g_frog_sync_gx != g_frog_gx) {
            g_frog_fx = (float)g_frog_gx;
            g_frog_sync_gx = g_frog_gx;
        }
        if (g_frog_sync_gy != g_frog_gy) {
            g_frog_fy = (float)g_frog_gy;
            g_frog_sync_gy = g_frog_gy;
        }
    }

    for (int i = 0; i < g_treasure_point_count; ++i) {
        TreasurePoint *tp = &g_treasure_points[i];
        if (!tp->has_subpixel) {
            tp->fx = (float)tp->x;
            tp->fy = (float)tp->y;
            tp->sync_x = tp->x;
            tp->sync_y = tp->y;
            tp->has_subpixel = true;
        } else {
            if (tp->sync_x != tp->x) {
                tp->fx = (float)tp->x;
                tp->sync_x = tp->x;
            }
            if (tp->sync_y != tp->y) {
                tp->fy = (float)tp->y;
                tp->sync_y = tp->y;
            }
        }
    }

    for (int i = 0; i < g_cutout_count; ++i) {
        LevelCutout *co = &g_cutouts[i];
        if (!co->has_subpixel_pos) {
            co->fx = (float)co->x;
            co->fy = (float)co->y;
            co->sync_x = co->x;
            co->sync_y = co->y;
            co->has_subpixel_pos = true;
        } else {
            if (co->sync_x != co->x) { co->fx = (float)co->x; co->sync_x = co->x; }
            if (co->sync_y != co->y) { co->fy = (float)co->y; co->sync_y = co->y; }
        }
        if (co->has_img && co->img.width > 0 && co->img.height > 0) {
            if (!co->has_subpixel_size) {
                co->fw = (float)co->img.width;
                co->fh = (float)co->img.height;
                co->sync_w = co->img.width;
                co->sync_h = co->img.height;
                co->has_subpixel_size = true;
            } else {
                if (co->sync_w != co->img.width)  { co->fw = (float)co->img.width;  co->sync_w = co->img.width; }
                if (co->sync_h != co->img.height) { co->fh = (float)co->img.height; co->sync_h = co->img.height; }
            }
        }
    }

    for (int i = 0; i < g_sprite_count; ++i) {
        LevelSprite *sp = &g_sprites[i];
        if (!sp->has_subpixel_pos) {
            sp->fx = (float)sp->x;
            sp->fy = (float)sp->y;
            sp->sync_x = sp->x;
            sp->sync_y = sp->y;
            sp->has_subpixel_pos = true;
        } else {
            if (sp->sync_x != sp->x) { sp->fx = (float)sp->x; sp->sync_x = sp->x; }
            if (sp->sync_y != sp->y) { sp->fy = (float)sp->y; sp->sync_y = sp->y; }
        }
        if (sp->has_img && sp->img.width > 0 && sp->img.height > 0) {
            if (!sp->has_subpixel_size) {
                sp->fw = (float)sp->img.width;
                sp->fh = (float)sp->img.height;
                sp->sync_w = sp->img.width;
                sp->sync_h = sp->img.height;
                sp->has_subpixel_size = true;
            } else {
                if (sp->sync_w != sp->img.width)  { sp->fw = (float)sp->img.width;  sp->sync_w = sp->img.width; }
                if (sp->sync_h != sp->img.height) { sp->fh = (float)sp->img.height; sp->sync_h = sp->img.height; }
            }
        }
    }

    for (int i = 0; i < g_bg_alpha_count; ++i) {
        LevelBackgroundAlpha *ba = &g_bg_alphas[i];
        if (!ba->has_subpixel_pos) {
            ba->fx = (float)ba->x;
            ba->fy = (float)ba->y;
            ba->sync_x = ba->x;
            ba->sync_y = ba->y;
            ba->has_subpixel_pos = true;
        } else {
            if (ba->sync_x != ba->x) { ba->fx = (float)ba->x; ba->sync_x = ba->x; }
            if (ba->sync_y != ba->y) { ba->fy = (float)ba->y; ba->sync_y = ba->y; }
        }
        if (ba->has_img && ba->img.width > 0 && ba->img.height > 0) {
            if (!ba->has_subpixel_size) {
                ba->fw = (float)ba->img.width;
                ba->fh = (float)ba->img.height;
                ba->sync_w = ba->img.width;
                ba->sync_h = ba->img.height;
                ba->has_subpixel_size = true;
            } else {
                if (ba->sync_w != ba->img.width)  { ba->fw = (float)ba->img.width;  ba->sync_w = ba->img.width; }
                if (ba->sync_h != ba->img.height) { ba->fh = (float)ba->img.height; ba->sync_h = ba->img.height; }
            }
        }
    }
}

void zupather_reset_all_subpixel_state(void) {
    g_frog_has_subpixel = false;
    for (int i = 0; i < MAX_TREASURE_POINTS; ++i) {
        g_treasure_points[i].has_subpixel = false;
    }
    for (int i = 0; i < MAX_CUTOUTS; ++i) {
        g_cutouts[i].has_subpixel_pos = false;
        g_cutouts[i].has_subpixel_size = false;
    }
    for (int i = 0; i < MAX_SPRITES; ++i) {
        g_sprites[i].has_subpixel_pos = false;
        g_sprites[i].has_subpixel_size = false;
    }
    for (int i = 0; i < MAX_BG_ALPHAS; ++i) {
        g_bg_alphas[i].has_subpixel_pos = false;
        g_bg_alphas[i].has_subpixel_size = false;
    }
    zupather_sync_subpixel_state();
}

void snapshot_canvas_drag_state(void) {
    zupather_sync_subpixel_state();
    g_canvas_drag_snap.canvas_w = g_canvas_w;
    g_canvas_drag_snap.canvas_h = g_canvas_h;
    g_canvas_drag_snap.frog_x = g_frog_fx;
    g_canvas_drag_snap.frog_y = g_frog_fy;
    for (int i = 0; i < g_treasure_point_count; ++i) {
        g_canvas_drag_snap.coin_x[i] = g_treasure_points[i].fx;
        g_canvas_drag_snap.coin_y[i] = g_treasure_points[i].fy;
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        g_canvas_drag_snap.cutout_x[i] = g_cutouts[i].fx;
        g_canvas_drag_snap.cutout_y[i] = g_cutouts[i].fy;
        g_canvas_drag_snap.cutout_w[i] = g_cutouts[i].has_img ? g_cutouts[i].fw : 0.0f;
        g_canvas_drag_snap.cutout_h[i] = g_cutouts[i].has_img ? g_cutouts[i].fh : 0.0f;
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        g_canvas_drag_snap.sprite_x[i] = g_sprites[i].fx;
        g_canvas_drag_snap.sprite_y[i] = g_sprites[i].fy;
        g_canvas_drag_snap.sprite_w[i] = g_sprites[i].has_img ? g_sprites[i].fw : 0.0f;
        g_canvas_drag_snap.sprite_h[i] = g_sprites[i].has_img ? g_sprites[i].fh : 0.0f;
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        g_canvas_drag_snap.bgalpha_x[i] = g_bg_alphas[i].fx;
        g_canvas_drag_snap.bgalpha_y[i] = g_bg_alphas[i].fy;
        g_canvas_drag_snap.bgalpha_w[i] = g_bg_alphas[i].has_img ? g_bg_alphas[i].fw : 0.0f;
        g_canvas_drag_snap.bgalpha_h[i] = g_bg_alphas[i].has_img ? g_bg_alphas[i].fh : 0.0f;
    }
    g_canvas_drag_snap.pan_x = g_pan_x;
    g_canvas_drag_snap.pan_y = g_pan_y;
    int pc = g_path_count;
    if (pc > MAX_PATHS) pc = MAX_PATHS;
    g_canvas_drag_snap.path_count = pc;
    for (int p = 0; p < pc; ++p) {
        path_cache_update(&g_paths[p]);
        int nc = g_paths[p].node_count;
        if (nc > MAX_BEZIER_NODES) nc = MAX_BEZIER_NODES;
        g_canvas_drag_snap.paths[p].node_count = nc;
        for (int n = 0; n < nc; ++n) {
            g_canvas_drag_snap.paths[p].node_x[n] = g_paths[p].nodes[n].x;
            g_canvas_drag_snap.paths[p].node_y[n] = g_paths[p].nodes[n].y;
            g_canvas_drag_snap.paths[p].hin_x[n] = g_paths[p].nodes[n].hin_x;
            g_canvas_drag_snap.paths[p].hin_y[n] = g_paths[p].nodes[n].hin_y;
            g_canvas_drag_snap.paths[p].hout_x[n] = g_paths[p].nodes[n].hout_x;
            g_canvas_drag_snap.paths[p].hout_y[n] = g_paths[p].nodes[n].hout_y;
            if (g_paths[p].cache.node_s) {
                g_canvas_drag_snap.paths[p].node_s[n] = g_paths[p].cache.node_s[n];
            } else {
                g_canvas_drag_snap.paths[p].node_s[n] = 0.0;
            }
        }
        int sc = g_paths[p].span_count;
        if (sc > 256) sc = 256;
        g_canvas_drag_snap.paths[p].span_count = sc;
        for (int s = 0; s < sc; ++s) {
            g_canvas_drag_snap.paths[p].span_off_c[s] = g_paths[p].spans[s].off_c;
            g_canvas_drag_snap.paths[p].span_off_d[s] = g_paths[p].spans[s].off_d;
        }
    }
}

void apply_canvas_transform(int old_w, int old_h, int new_w, int new_h, float unchk_shift_x, float unchk_shift_y, bool is_resize) {
    float sx = 1.0f, sy = 1.0f;
    if (is_resize && old_w > 0 && old_h > 0) {
        sx = (float)new_w / (float)old_w;
        sy = (float)new_h / (float)old_h;
    }

    /* 1. Elements (Frog & Coins) */
    if (g_cv_affect_element) {
        if (g_has_frog) {
            g_frog_fx = g_canvas_drag_snap.frog_x * sx;
            g_frog_fy = g_canvas_drag_snap.frog_y * sy;
            g_frog_gx = (int)roundf(g_frog_fx);
            g_frog_gy = (int)roundf(g_frog_fy);
            g_frog_sync_gx = g_frog_gx;
            g_frog_sync_gy = g_frog_gy;
            g_frog_has_subpixel = true;
        }
        for (int i = 0; i < g_treasure_point_count; ++i) {
            g_treasure_points[i].fx = g_canvas_drag_snap.coin_x[i] * sx;
            g_treasure_points[i].fy = g_canvas_drag_snap.coin_y[i] * sy;
            g_treasure_points[i].x = (int)roundf(g_treasure_points[i].fx);
            g_treasure_points[i].y = (int)roundf(g_treasure_points[i].fy);
            g_treasure_points[i].sync_x = g_treasure_points[i].x;
            g_treasure_points[i].sync_y = g_treasure_points[i].y;
            g_treasure_points[i].has_subpixel = true;
        }
    } else {
        if (g_has_frog) {
            g_frog_fx = g_canvas_drag_snap.frog_x + unchk_shift_x;
            g_frog_fy = g_canvas_drag_snap.frog_y + unchk_shift_y;
            g_frog_gx = (int)roundf(g_frog_fx);
            g_frog_gy = (int)roundf(g_frog_fy);
            g_frog_sync_gx = g_frog_gx;
            g_frog_sync_gy = g_frog_gy;
            g_frog_has_subpixel = true;
        }
        for (int i = 0; i < g_treasure_point_count; ++i) {
            g_treasure_points[i].fx = g_canvas_drag_snap.coin_x[i] + unchk_shift_x;
            g_treasure_points[i].fy = g_canvas_drag_snap.coin_y[i] + unchk_shift_y;
            g_treasure_points[i].x = (int)roundf(g_treasure_points[i].fx);
            g_treasure_points[i].y = (int)roundf(g_treasure_points[i].fy);
            g_treasure_points[i].sync_x = g_treasure_points[i].x;
            g_treasure_points[i].sync_y = g_treasure_points[i].y;
            g_treasure_points[i].has_subpixel = true;
        }
    }

    /* 2. Curves (Paths, Handles, Attributes) */
    if (g_cv_affect_curve) {
        for (int p = 0; p < g_path_count && p < g_canvas_drag_snap.path_count; ++p) {
            for (int n = 0; n < g_paths[p].node_count && n < g_canvas_drag_snap.paths[p].node_count; ++n) {
                g_paths[p].nodes[n].x = g_canvas_drag_snap.paths[p].node_x[n] * sx;
                g_paths[p].nodes[n].y = g_canvas_drag_snap.paths[p].node_y[n] * sy;
                g_paths[p].nodes[n].hin_x = g_canvas_drag_snap.paths[p].hin_x[n] * sx;
                g_paths[p].nodes[n].hin_y = g_canvas_drag_snap.paths[p].hin_y[n] * sy;
                g_paths[p].nodes[n].hout_x = g_canvas_drag_snap.paths[p].hout_x[n] * sx;
                g_paths[p].nodes[n].hout_y = g_canvas_drag_snap.paths[p].hout_y[n] * sy;
            }
            path_cache_invalidate(&g_paths[p]);

            if (is_resize && g_paths[p].span_count > 0 && g_canvas_drag_snap.paths[p].span_count > 0) {
                path_cache_update(&g_paths[p]);
                for (int s = 0; s < g_paths[p].span_count && s < g_canvas_drag_snap.paths[p].span_count; ++s) {
                    uint32_t cid = g_paths[p].spans[s].node_c_id;
                    uint32_t did = g_paths[p].spans[s].node_d_id;
                    int ic = bezier_path_find_node_by_id(&g_paths[p], cid);
                    int id = bezier_path_find_node_by_id(&g_paths[p], did);
                    if (ic >= 0 && id >= 0 && ic < g_canvas_drag_snap.paths[p].node_count && id < g_canvas_drag_snap.paths[p].node_count) {
                        double ds_old = g_canvas_drag_snap.paths[p].node_s[id] - g_canvas_drag_snap.paths[p].node_s[ic];
                        double ds_new = 0.0;
                        if (g_paths[p].cache.node_s) {
                            ds_new = g_paths[p].cache.node_s[id] - g_paths[p].cache.node_s[ic];
                        }
                        if (ds_old > 1e-4 && ds_new > 1e-4) {
                            float r = (float)(ds_new / ds_old);
                            g_paths[p].spans[s].off_c = g_canvas_drag_snap.paths[p].span_off_c[s] * r;
                            g_paths[p].spans[s].off_d = g_canvas_drag_snap.paths[p].span_off_d[s] * r;
                        }
                    }
                }
                path_cache_invalidate(&g_paths[p]);
            }
        }
    } else {
        for (int p = 0; p < g_path_count && p < g_canvas_drag_snap.path_count; ++p) {
            for (int n = 0; n < g_paths[p].node_count && n < g_canvas_drag_snap.paths[p].node_count; ++n) {
                g_paths[p].nodes[n].x = g_canvas_drag_snap.paths[p].node_x[n] + unchk_shift_x;
                g_paths[p].nodes[n].y = g_canvas_drag_snap.paths[p].node_y[n] + unchk_shift_y;
                g_paths[p].nodes[n].hin_x = g_canvas_drag_snap.paths[p].hin_x[n];
                g_paths[p].nodes[n].hin_y = g_canvas_drag_snap.paths[p].hin_y[n];
                g_paths[p].nodes[n].hout_x = g_canvas_drag_snap.paths[p].hout_x[n];
                g_paths[p].nodes[n].hout_y = g_canvas_drag_snap.paths[p].hout_y[n];
            }
            for (int s = 0; s < g_paths[p].span_count && s < g_canvas_drag_snap.paths[p].span_count; ++s) {
                g_paths[p].spans[s].off_c = g_canvas_drag_snap.paths[p].span_off_c[s];
                g_paths[p].spans[s].off_d = g_canvas_drag_snap.paths[p].span_off_d[s];
            }
            path_cache_invalidate(&g_paths[p]);
        }
    }

    /* 3. Overlays (Cutouts, Sprites, BackgroundAlphas) */
    if (g_cv_affect_overlay) {
        for (int i = 0; i < g_cutout_count; ++i) {
            g_cutouts[i].fx = g_canvas_drag_snap.cutout_x[i] * sx;
            g_cutouts[i].fy = g_canvas_drag_snap.cutout_y[i] * sy;
            g_cutouts[i].x = (int)roundf(g_cutouts[i].fx);
            g_cutouts[i].y = (int)roundf(g_cutouts[i].fy);
            g_cutouts[i].sync_x = g_cutouts[i].x;
            g_cutouts[i].sync_y = g_cutouts[i].y;
            g_cutouts[i].has_subpixel_pos = true;
            if (is_resize && g_cutouts[i].has_img && g_canvas_drag_snap.cutout_w[i] > 0.0f && g_canvas_drag_snap.cutout_h[i] > 0.0f) {
                float nfw = g_canvas_drag_snap.cutout_w[i] * sx;
                float nfh = g_canvas_drag_snap.cutout_h[i] * sy;
                if (nfw < 1.0f) nfw = 1.0f;
                if (nfh < 1.0f) nfh = 1.0f;
                int nw = (int)roundf(nfw);
                int nh = (int)roundf(nfh);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_cutouts[i].fw = nfw;
                g_cutouts[i].fh = nfh;
                if (g_cutouts[i].img.width != nw || g_cutouts[i].img.height != nh) {
                    image_resize_in_place(&g_cutouts[i].img, nw, nh);
                    cutout_generate_masks(&g_cutouts[i]);
                }
                g_cutouts[i].sync_w = g_cutouts[i].img.width;
                g_cutouts[i].sync_h = g_cutouts[i].img.height;
                g_cutouts[i].has_subpixel_size = true;
            }
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            g_sprites[i].fx = g_canvas_drag_snap.sprite_x[i] * sx;
            g_sprites[i].fy = g_canvas_drag_snap.sprite_y[i] * sy;
            g_sprites[i].x = (int)roundf(g_sprites[i].fx);
            g_sprites[i].y = (int)roundf(g_sprites[i].fy);
            g_sprites[i].sync_x = g_sprites[i].x;
            g_sprites[i].sync_y = g_sprites[i].y;
            g_sprites[i].has_subpixel_pos = true;
            if (is_resize && g_sprites[i].has_img && g_canvas_drag_snap.sprite_w[i] > 0.0f && g_canvas_drag_snap.sprite_h[i] > 0.0f) {
                float nfw = g_canvas_drag_snap.sprite_w[i] * sx;
                float nfh = g_canvas_drag_snap.sprite_h[i] * sy;
                if (nfw < 1.0f) nfw = 1.0f;
                if (nfh < 1.0f) nfh = 1.0f;
                int nw = (int)roundf(nfw);
                int nh = (int)roundf(nfh);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_sprites[i].fw = nfw;
                g_sprites[i].fh = nfh;
                if (g_sprites[i].img.width != nw || g_sprites[i].img.height != nh) {
                    image_resize_in_place(&g_sprites[i].img, nw, nh);
                }
                g_sprites[i].sync_w = g_sprites[i].img.width;
                g_sprites[i].sync_h = g_sprites[i].img.height;
                g_sprites[i].has_subpixel_size = true;
            }
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            g_bg_alphas[i].fx = g_canvas_drag_snap.bgalpha_x[i] * sx;
            g_bg_alphas[i].fy = g_canvas_drag_snap.bgalpha_y[i] * sy;
            g_bg_alphas[i].x = (int)roundf(g_bg_alphas[i].fx);
            g_bg_alphas[i].y = (int)roundf(g_bg_alphas[i].fy);
            g_bg_alphas[i].sync_x = g_bg_alphas[i].x;
            g_bg_alphas[i].sync_y = g_bg_alphas[i].y;
            g_bg_alphas[i].has_subpixel_pos = true;
            if (is_resize && g_bg_alphas[i].has_img && g_canvas_drag_snap.bgalpha_w[i] > 0.0f && g_canvas_drag_snap.bgalpha_h[i] > 0.0f) {
                float nfw = g_canvas_drag_snap.bgalpha_w[i] * sx;
                float nfh = g_canvas_drag_snap.bgalpha_h[i] * sy;
                if (nfw < 1.0f) nfw = 1.0f;
                if (nfh < 1.0f) nfh = 1.0f;
                int nw = (int)roundf(nfw);
                int nh = (int)roundf(nfh);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_bg_alphas[i].fw = nfw;
                g_bg_alphas[i].fh = nfh;
                if (g_bg_alphas[i].img.width != nw || g_bg_alphas[i].img.height != nh) {
                    image_resize_in_place(&g_bg_alphas[i].img, nw, nh);
                    bgalpha_generate_masks(&g_bg_alphas[i]);
                }
                g_bg_alphas[i].sync_w = g_bg_alphas[i].img.width;
                g_bg_alphas[i].sync_h = g_bg_alphas[i].img.height;
                g_bg_alphas[i].has_subpixel_size = true;
            }
        }
    } else {
        for (int i = 0; i < g_cutout_count; ++i) {
            g_cutouts[i].fx = g_canvas_drag_snap.cutout_x[i] + unchk_shift_x;
            g_cutouts[i].fy = g_canvas_drag_snap.cutout_y[i] + unchk_shift_y;
            g_cutouts[i].x = (int)roundf(g_cutouts[i].fx);
            g_cutouts[i].y = (int)roundf(g_cutouts[i].fy);
            g_cutouts[i].sync_x = g_cutouts[i].x;
            g_cutouts[i].sync_y = g_cutouts[i].y;
            g_cutouts[i].has_subpixel_pos = true;
            if (is_resize && g_cutouts[i].has_img && g_canvas_drag_snap.cutout_w[i] > 0.0f && g_canvas_drag_snap.cutout_h[i] > 0.0f) {
                int nw = (int)roundf(g_canvas_drag_snap.cutout_w[i]);
                int nh = (int)roundf(g_canvas_drag_snap.cutout_h[i]);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_cutouts[i].fw = g_canvas_drag_snap.cutout_w[i];
                g_cutouts[i].fh = g_canvas_drag_snap.cutout_h[i];
                if (g_cutouts[i].img.width != nw || g_cutouts[i].img.height != nh) {
                    image_resize_in_place(&g_cutouts[i].img, nw, nh);
                    cutout_generate_masks(&g_cutouts[i]);
                }
                g_cutouts[i].sync_w = g_cutouts[i].img.width;
                g_cutouts[i].sync_h = g_cutouts[i].img.height;
                g_cutouts[i].has_subpixel_size = true;
            }
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            g_sprites[i].fx = g_canvas_drag_snap.sprite_x[i] + unchk_shift_x;
            g_sprites[i].fy = g_canvas_drag_snap.sprite_y[i] + unchk_shift_y;
            g_sprites[i].x = (int)roundf(g_sprites[i].fx);
            g_sprites[i].y = (int)roundf(g_sprites[i].fy);
            g_sprites[i].sync_x = g_sprites[i].x;
            g_sprites[i].sync_y = g_sprites[i].y;
            g_sprites[i].has_subpixel_pos = true;
            if (is_resize && g_sprites[i].has_img && g_canvas_drag_snap.sprite_w[i] > 0.0f && g_canvas_drag_snap.sprite_h[i] > 0.0f) {
                int nw = (int)roundf(g_canvas_drag_snap.sprite_w[i]);
                int nh = (int)roundf(g_canvas_drag_snap.sprite_h[i]);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_sprites[i].fw = g_canvas_drag_snap.sprite_w[i];
                g_sprites[i].fh = g_canvas_drag_snap.sprite_h[i];
                if (g_sprites[i].img.width != nw || g_sprites[i].img.height != nh) {
                    image_resize_in_place(&g_sprites[i].img, nw, nh);
                }
                g_sprites[i].sync_w = g_sprites[i].img.width;
                g_sprites[i].sync_h = g_sprites[i].img.height;
                g_sprites[i].has_subpixel_size = true;
            }
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            g_bg_alphas[i].fx = g_canvas_drag_snap.bgalpha_x[i] + unchk_shift_x;
            g_bg_alphas[i].fy = g_canvas_drag_snap.bgalpha_y[i] + unchk_shift_y;
            g_bg_alphas[i].x = (int)roundf(g_bg_alphas[i].fx);
            g_bg_alphas[i].y = (int)roundf(g_bg_alphas[i].fy);
            g_bg_alphas[i].sync_x = g_bg_alphas[i].x;
            g_bg_alphas[i].sync_y = g_bg_alphas[i].y;
            g_bg_alphas[i].has_subpixel_pos = true;
            if (is_resize && g_bg_alphas[i].has_img && g_canvas_drag_snap.bgalpha_w[i] > 0.0f && g_canvas_drag_snap.bgalpha_h[i] > 0.0f) {
                int nw = (int)roundf(g_canvas_drag_snap.bgalpha_w[i]);
                int nh = (int)roundf(g_canvas_drag_snap.bgalpha_h[i]);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                g_bg_alphas[i].fw = g_canvas_drag_snap.bgalpha_w[i];
                g_bg_alphas[i].fh = g_canvas_drag_snap.bgalpha_h[i];
                if (g_bg_alphas[i].img.width != nw || g_bg_alphas[i].img.height != nh) {
                    image_resize_in_place(&g_bg_alphas[i].img, nw, nh);
                    bgalpha_generate_masks(&g_bg_alphas[i]);
                }
                g_bg_alphas[i].sync_w = g_bg_alphas[i].img.width;
                g_bg_alphas[i].sync_h = g_bg_alphas[i].img.height;
                g_bg_alphas[i].has_subpixel_size = true;
            }
        }
    }
}

void apply_canvas_drag_shift(float shift_x, float shift_y) {
    apply_canvas_transform(g_canvas_w, g_canvas_h, g_canvas_w, g_canvas_h, shift_x, shift_y, false);
}

void resize_canvas_with_transform(HWND hwnd, int new_w, int new_h) {
    if (new_w <= 0 || new_h <= 0) return;
    int old_w = g_canvas_w;
    int old_h = g_canvas_h;
    if (old_w == new_w && old_h == new_h) return;

    snapshot_canvas_drag_state();
    set_canvas_size(hwnd, new_w, new_h);
    apply_canvas_transform(old_w, old_h, new_w, new_h, 0.0f, 0.0f, true);
    InvalidateRect(hwnd, NULL, FALSE);
}

void toggle_canvas_mode(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }

    g_mode_canvas = !g_mode_canvas;
    if (g_mode_canvas) {
        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
        if (g_mode_element) {
            g_mode_element = false;
            g_placing_frog = false;
            g_placing_coin = false;
            if (g_btn_element) InvalidateRect(g_btn_element, NULL, TRUE);
        }
        if (g_mode_curve) {
            g_mode_curve = false;
            if (g_btn_curve) InvalidateRect(g_btn_curve, NULL, TRUE);
        }
        if (g_mode_overlay) {
            g_mode_overlay = false;
            g_placing_cutout = false;
            g_placing_sprite = false;
            g_placing_bgalpha = false;
            g_placing_bgalpha_vector = false;
            g_editing_bgalpha_idx = -1;
            free_pending_cutout();
            free_pending_sprite();
            free_pending_bgalpha();
            if (g_btn_overlay) InvalidateRect(g_btn_overlay, NULL, TRUE);
        }
        deselect_all_objects();
        deselect_all_canvas_handles();
        g_hud_canvas_guide_scroll_y = 0;
        g_hud_canvas_tools_scroll_y = 0;
        g_hovered_canvas_handle = CANVAS_HANDLE_NONE;
        g_drag_canvas_handle = CANVAS_HANDLE_NONE;
    } else {
        deselect_all_canvas_handles();
        g_hovered_canvas_handle = CANVAS_HANDLE_NONE;
        g_drag_canvas_handle = CANVAS_HANDLE_NONE;
        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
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
}

void toggle_element_mode(HWND hwnd) {
    if (!g_has_canvas) {
        show_new_canvas_dialog(hwnd);
        return;
    }

    g_mode_element = !g_mode_element;
    if (g_mode_element) {
        if (g_mode_canvas) {
            g_mode_canvas = false;
            if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
            if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);
        }
        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
        if (g_mode_curve) {
            g_mode_curve = false;
        }
        if (g_mode_overlay) {
            g_mode_overlay = false;
            g_placing_cutout = false;
            g_placing_sprite = false;
            g_placing_bgalpha = false;
            g_placing_bgalpha_vector = false;
            g_editing_bgalpha_idx = -1;
            g_hud_overlay_guide_scroll_y = 0;
            g_hud_overlay_tools_scroll_y = 0;
            free_pending_cutout();
            free_pending_sprite();
            free_pending_bgalpha();
            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
            if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
        }
        g_hud_element_guide_scroll_y = 0;
        g_hud_element_tools_scroll_y = 0;
    } else {
        g_placing_frog = false;
        g_placing_coin = false;
        deselect_all_objects();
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
}

void update_window_title(void) {
    if (!g_hwnd_main) return;
    if (!g_has_canvas) {
        SetWindowTextA(g_hwnd_main, "ZuPather");
        return;
    }
    const char *dirty_suffix = undo_is_dirty() ? " *" : "";
    char title_buf[320];
    if (g_active_edit_variant[0]) {
        char active_disp[128] = {0};
        zupather_get_active_variant_dispname(active_disp, sizeof(active_disp));
        const char *short_lbl = g_active_edit_variant;
        for (int i = 0; i < g_level_variant_count; ++i) {
            if (_stricmp(g_level_variants[i].id, g_active_edit_variant) == 0 && g_level_variants[i].dispname[0]) {
                short_lbl = g_level_variants[i].dispname;
                break;
            }
        }
        snprintf(title_buf, sizeof(title_buf), "ZuPather - [%s (%s) - Skin: %s]%s",
                 g_canvas_name, active_disp[0] ? active_disp : g_canvas_name, short_lbl, dirty_suffix);
    } else if (g_canvas_title[0] && _stricmp(g_canvas_title, g_canvas_name) != 0) {
        snprintf(title_buf, sizeof(title_buf), "ZuPather - [%s (%s)]%s", g_canvas_name, g_canvas_title, dirty_suffix);
    } else {
        snprintf(title_buf, sizeof(title_buf), "ZuPather - [%s]%s", g_canvas_name, dirty_suffix);
    }
    SetWindowTextA(g_hwnd_main, title_buf);
}

static SaveProgressFn g_save_progress_fn = NULL;

void set_save_progress_handler(SaveProgressFn fn) {
    g_save_progress_fn = fn;
}

void update_save_progress(const char *status_msg, int pct) {
    if (g_save_progress_fn) {
        g_save_progress_fn(status_msg, pct);
    }
}

static OpenProgressFn g_open_progress_fn = NULL;

void set_open_progress_handler(OpenProgressFn fn) {
    g_open_progress_fn = fn;
}

void update_open_progress(const char *status_msg, int pct) {
    if (g_open_progress_fn) {
        g_open_progress_fn(status_msg, pct);
    }
}

/* Zuma Deluxe & User Preferences Configuration */
char g_zuma_levels_dir[MAX_PATH] = {0};
char g_zuma_root_dir[MAX_PATH] = {0};
bool g_has_zuma_dir = false;
bool g_use_zuma_assets = true;

bool g_zulauncher_detected = false;
char g_zulauncher_root[MAX_PATH] = {0};
ZumaLinkMode g_zuma_link_mode = ZUMA_LINK_EXTERNAL;
char g_zulauncher_mod[128] = {0};
char g_zulauncher_patch[128] = {0};
char g_zuma_ext_levels_dir[MAX_PATH] = {0};
char g_zuma_ext_root_dir[MAX_PATH] = {0};

void capture_main_window_placement(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
#if defined(_WIN32) && !defined(__APPLE__)
    WINDOWPLACEMENT wp;
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd, &wp)) return;
    if (IsIconic(hwnd)) {
        g_win_maximized = ((wp.flags & WPF_RESTORETOMAXIMIZED) != 0);
        if (!g_win_placement_loaded) {
            int rw = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
            int rh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
            if (rw >= 640 && rh >= 480) {
                g_win_normal_x = wp.rcNormalPosition.left;
                g_win_normal_y = wp.rcNormalPosition.top;
                g_win_normal_w = rw;
                g_win_normal_h = rh;
                g_win_placement_loaded = true;
            }
        }
    } else if (IsZoomed(hwnd)) {
        g_win_maximized = true;
        if (!g_win_placement_loaded) {
            int dx = 0, dy = 0;
            HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (hm) {
                MONITORINFO mi;
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoA(hm, &mi)) {
                    dx = mi.rcWork.left - mi.rcMonitor.left;
                    dy = mi.rcWork.top - mi.rcMonitor.top;
                }
            }
            int rw = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
            int rh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
            if (rw >= 640 && rh >= 480) {
                g_win_normal_x = wp.rcNormalPosition.left + dx;
                g_win_normal_y = wp.rcNormalPosition.top + dy;
                g_win_normal_w = rw;
                g_win_normal_h = rh;
                g_win_placement_loaded = true;
            }
        }
    } else {
        RECT rc;
        if (GetWindowRect(hwnd, &rc)) {
            int rw = rc.right - rc.left;
            int rh = rc.bottom - rc.top;
            if (rw >= 640 && rh >= 480) {
                g_win_normal_x = rc.left;
                g_win_normal_y = rc.top;
                g_win_normal_w = rw;
                g_win_normal_h = rh;
                g_win_maximized = false;
                g_win_placement_loaded = true;
            }
        }
    }
#else
    if (IsZoomed(hwnd)) {
        g_win_maximized = true;
    } else if (!IsIconic(hwnd)) {
        RECT rc;
        if (GetWindowRect(hwnd, &rc)) {
            int rw = rc.right - rc.left;
            int rh = rc.bottom - rc.top;
            if (rw >= 640 && rh >= 480) {
                g_win_normal_x = rc.left;
                g_win_normal_y = rc.top;
                g_win_normal_w = rw;
                g_win_normal_h = rh;
                g_win_maximized = false;
                g_win_placement_loaded = true;
            }
        }
    }
#endif
}

static void get_zupather_config_path(char *out_path, size_t max_len) {
    if (!out_path || max_len == 0) return;
    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *s = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (s) *(s + 1) = '\0';
    char canvas_dir[MAX_PATH] = {0};
    snprintf(canvas_dir, sizeof(canvas_dir), "%scanvas", exe_dir);
    CreateDirectoryA(canvas_dir, NULL);
    snprintf(out_path, max_len, "%scanvas\\zupathconf.inf", exe_dir);
}

void load_zuma_config(void) {
    char ini_path[MAX_PATH] = {0};
    get_zupather_config_path(ini_path, sizeof(ini_path));

    zp_detect_zulauncher_host();

    char buf[MAX_PATH] = {0};
    GetPrivateProfileStringA("Zuma", "ExternalLevelsDir", "", buf, sizeof(buf), ini_path);
    if (buf[0] == '\0') {
        GetPrivateProfileStringA("Zuma", "LevelsDir", "", buf, sizeof(buf), ini_path);
    }
    g_zuma_ext_levels_dir[0] = '\0';
    g_zuma_ext_root_dir[0] = '\0';
    if (buf[0] != '\0') {
        char xml_check[MAX_PATH];
        snprintf(xml_check, sizeof(xml_check), "%s/levels.xml", buf);
        if (zp_file_exists_plain(xml_check)) {
            strncpy(g_zuma_ext_levels_dir, buf, sizeof(g_zuma_ext_levels_dir) - 1);
            g_zuma_ext_levels_dir[sizeof(g_zuma_ext_levels_dir) - 1] = '\0';
            char rbuf[MAX_PATH] = {0};
            GetPrivateProfileStringA("Zuma", "ExternalRootDir", "", rbuf, sizeof(rbuf), ini_path);
            if (rbuf[0] == '\0') {
                GetPrivateProfileStringA("Zuma", "RootDir", "", rbuf, sizeof(rbuf), ini_path);
            }
            if (rbuf[0] != '\0') {
                strncpy(g_zuma_ext_root_dir, rbuf, sizeof(g_zuma_ext_root_dir) - 1);
                g_zuma_ext_root_dir[sizeof(g_zuma_ext_root_dir) - 1] = '\0';
            } else {
                zp_parent_dir(g_zuma_ext_levels_dir, g_zuma_ext_root_dir, sizeof(g_zuma_ext_root_dir));
            }
        }
    }

    char mode_buf[32] = {0};
    char mod_buf[128] = {0};
    GetPrivateProfileStringA("Zuma", "LinkMode", "", mode_buf, sizeof(mode_buf), ini_path);
    GetPrivateProfileStringA("Zuma", "ZuLauncherMod", "", mod_buf, sizeof(mod_buf), ini_path);

    if (g_zulauncher_detected) {
        if (mode_buf[0] == '\0') {
            g_zuma_link_mode = ZUMA_LINK_ZULAUNCHER;
            const char *env_mod = getenv("ZULAUNCHER_MOD");
            if (env_mod) {
                strncpy(g_zulauncher_mod, env_mod, sizeof(g_zulauncher_mod) - 1);
                g_zulauncher_mod[sizeof(g_zulauncher_mod) - 1] = '\0';
            } else {
                char zl_ini[MAX_PATH];
                snprintf(zl_ini, sizeof(zl_ini), "%s/extras/zulauncher.ini", g_zulauncher_root);
                if (zp_file_exists_plain(zl_ini)) {
                    GetPrivateProfileStringA("ZuLauncher", "SelectedMod", "", g_zulauncher_mod, sizeof(g_zulauncher_mod), zl_ini);
                }
            }
        } else if (_stricmp(mode_buf, "zulauncher") == 0) {
            g_zuma_link_mode = ZUMA_LINK_ZULAUNCHER;
            strncpy(g_zulauncher_mod, mod_buf, sizeof(g_zulauncher_mod) - 1);
            g_zulauncher_mod[sizeof(g_zulauncher_mod) - 1] = '\0';
            if (g_zulauncher_mod[0]) {
                char mod_dir[MAX_PATH];
                snprintf(mod_dir, sizeof(mod_dir), "%s/extras/mods/%s", g_zulauncher_root, g_zulauncher_mod);
                if (!zp_dir_exists(mod_dir)) {
                    char zl_ini[MAX_PATH];
                    snprintf(zl_ini, sizeof(zl_ini), "%s/extras/zulauncher.ini", g_zulauncher_root);
                    g_zulauncher_mod[0] = '\0';
                    if (zp_file_exists_plain(zl_ini)) {
                        GetPrivateProfileStringA("ZuLauncher", "SelectedMod", "", g_zulauncher_mod, sizeof(g_zulauncher_mod), zl_ini);
                    }
                }
            }
        } else {
            g_zuma_link_mode = ZUMA_LINK_EXTERNAL;
            strncpy(g_zulauncher_mod, mod_buf, sizeof(g_zulauncher_mod) - 1);
            g_zulauncher_mod[sizeof(g_zulauncher_mod) - 1] = '\0';
        }
    } else {
        g_zuma_link_mode = ZUMA_LINK_EXTERNAL;
    }

    zp_apply_zuma_link_state();

    /* Load Theme Preference (Default: Use System Default) */
    char theme_buf[32] = {0};
    GetPrivateProfileStringA("Preferences", "Theme", "system", theme_buf, sizeof(theme_buf), ini_path);
    if (_stricmp(theme_buf, "light") == 0 || strcmp(theme_buf, "0") == 0) {
        g_theme_preference = THEME_PREF_LIGHT;
        g_current_theme = THEME_LIGHT;
    } else if (_stricmp(theme_buf, "dark") == 0 || strcmp(theme_buf, "1") == 0) {
        g_theme_preference = THEME_PREF_DARK;
        g_current_theme = THEME_DARK;
    } else {
        g_theme_preference = THEME_PREF_SYSTEM;
        g_current_theme = is_system_dark_mode() ? THEME_DARK : THEME_LIGHT;
    }

    /* Load Grid Mode toggle */
    /* Load Performance & Undo preferences */
    int blit_val = GetPrivateProfileIntA("Preferences", "PerformanceDirectBlit", -1, ini_path);
    if (blit_val != -1) g_perf_direct_blit = (blit_val != 0);

    int cache_val = GetPrivateProfileIntA("Preferences", "PerformanceHudCache", -1, ini_path);
    if (cache_val != -1) g_perf_hud_cache = (cache_val != 0);

    int smooth_val = GetPrivateProfileIntA("Preferences", "PerformanceSmoothScroll", -1, ini_path);
    if (smooth_val != -1) g_perf_smooth_scroll = (smooth_val != 0);

    int hist_val = GetPrivateProfileIntA("Preferences", "ActionHistoryLimit", -1, ini_path);
    if (hist_val >= 10 && hist_val <= 256) g_undo_limit = hist_val;

    /* Load Grid & Layer Visibility toggles */
    int grid_val = GetPrivateProfileIntA("Preferences", "Grid", -1, ini_path);
    if (grid_val == 0) {
        g_show_grid = false;
    } else if (grid_val == 1) {
        g_show_grid = true;
    }
    int curve_val  = GetPrivateProfileIntA("Preferences", "ShowCurve",  1, ini_path);
    int skull_val  = GetPrivateProfileIntA("Preferences", "ShowSkull",  1, ini_path);
    int frog_val   = GetPrivateProfileIntA("Preferences", "ShowFrog",   1, ini_path);
    int coin_val   = GetPrivateProfileIntA("Preferences", "ShowCoin",   1, ini_path);
    int cutout_val = GetPrivateProfileIntA("Preferences", "ShowCutout", 1, ini_path);
    int sprite_val = GetPrivateProfileIntA("Preferences", "ShowSprite", 1, ini_path);
    int bgalpha_val= GetPrivateProfileIntA("Preferences", "ShowBgAlpha",1, ini_path);
    int anim_val   = GetPrivateProfileIntA("Preferences", "AnimateMedia",1, ini_path);
    int cb_val     = GetPrivateProfileIntA("Preferences", "ColorblindMode",0, ini_path);
    int b3d_val    = GetPrivateProfileIntA("Preferences", "RollingBalls3D",0, ini_path);
    g_show_curve   = (curve_val != 0);
    g_show_skull   = (skull_val != 0);
    g_show_frog    = (frog_val != 0);
    g_show_coin    = (coin_val != 0);
    g_show_cutout  = (cutout_val != 0);
    g_show_sprite  = (sprite_val != 0);
    g_show_bgalpha = (bgalpha_val != 0);
    g_animate_media = (anim_val != 0);
    g_colorblind_mode = (cb_val != 0);
    g_3d_rolling_balls = (b3d_val != 0);
    g_show_rolling_balls = false;

    /* Load Use Zuma Assets preference (default 1 / checked) */
    int assets_val = GetPrivateProfileIntA("Preferences", "UseZumaAssets", 1, ini_path);
    g_use_zuma_assets = (assets_val != 0);

    /* Load Auto-Update Mode (0=Off, 1=Ask [Default], 2=Silent) */
    int auto_upd_val = GetPrivateProfileIntA("Preferences", "AutoUpdateMode", (int)AUTO_UPDATE_ASK, ini_path);
    if (auto_upd_val >= (int)AUTO_UPDATE_OFF && auto_upd_val <= (int)AUTO_UPDATE_SILENT) {
        g_auto_update_mode = (AutoUpdateMode)auto_upd_val;
    } else {
        g_auto_update_mode = AUTO_UPDATE_ASK;
    }

    /* Load Dismissed Warning Prompts */
    g_suppress_warn_teleport_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressTeleport", 0, ini_path) != 0);
    g_suppress_warn_clump_trap_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressClumpTrap", 0, ini_path) != 0);
    g_suppress_warn_clump_loose_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressClumpLoose", 0, ini_path) != 0);
    g_suppress_warn_extra_paths_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressExtraPaths", 0, ini_path) != 0);
    g_suppress_warn_path_limit_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressPathLimit", 0, ini_path) != 0);
    g_suppress_warn_webp_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressWebp", 0, ini_path) != 0);
    g_suppress_warn_extreme_curve_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressExtremeCurve", 0, ini_path) != 0);
    g_suppress_warn_priority_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressPriority", 0, ini_path) != 0);
    g_suppress_warn_extravar_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressExtraVar", 0, ini_path) != 0);
    g_suppress_warn_colorblind_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressColorblind", 0, ini_path) != 0);
    g_suppress_warn_zrdiff_perm = (GetPrivateProfileIntA("DismissedWarnings", "SuppressZrDiff", 0, ini_path) != 0);

    /* Load saved Main Window Placement */
    if (GetPrivateProfileIntA("Window", "HasPlacement", 0, ini_path) == 1) {
        char sx[32] = {0}, sy[32] = {0}, sw[32] = {0}, sh[32] = {0};
        GetPrivateProfileStringA("Window", "NormalX", "0", sx, sizeof(sx), ini_path);
        GetPrivateProfileStringA("Window", "NormalY", "0", sy, sizeof(sy), ini_path);
        GetPrivateProfileStringA("Window", "NormalW", "980", sw, sizeof(sw), ini_path);
        GetPrivateProfileStringA("Window", "NormalH", "720", sh, sizeof(sh), ini_path);
        int wx = (int)strtol(sx, NULL, 10);
        int wy = (int)strtol(sy, NULL, 10);
        int ww = (int)strtol(sw, NULL, 10);
        int wh = (int)strtol(sh, NULL, 10);
        if (ww >= 640 && ww <= 16384 && wh >= 480 && wh <= 16384) {
            g_win_normal_x = wx;
            g_win_normal_y = wy;
            g_win_normal_w = ww;
            g_win_normal_h = wh;
            g_win_maximized = (GetPrivateProfileIntA("Window", "Maximized", 0, ini_path) != 0);
            g_win_placement_loaded = true;
        }
    }

    /* Load persistent UI selection & scroll states ([UIState]) */
    GetPrivateProfileStringA("UIState", "OpenCanvasSelected", "", g_ui_open_canvas_sel, sizeof(g_ui_open_canvas_sel), ini_path);
    g_ui_open_canvas_scroll = (int)GetPrivateProfileIntA("UIState", "OpenCanvasScrollTop", 0, ini_path);
    if (g_ui_open_canvas_scroll < 0) g_ui_open_canvas_scroll = 0;

    GetPrivateProfileStringA("UIState", "MapMgrZumaSelected", "", g_ui_mapmgr_zuma_sel, sizeof(g_ui_mapmgr_zuma_sel), ini_path);
    g_ui_mapmgr_zuma_scroll = (int)GetPrivateProfileIntA("UIState", "MapMgrZumaScrollTop", 0, ini_path);
    if (g_ui_mapmgr_zuma_scroll < 0) g_ui_mapmgr_zuma_scroll = 0;

    GetPrivateProfileStringA("UIState", "MapMgrCanvasSelected", "", g_ui_mapmgr_canvas_sel, sizeof(g_ui_mapmgr_canvas_sel), ini_path);
    g_ui_mapmgr_canvas_scroll = (int)GetPrivateProfileIntA("UIState", "MapMgrCanvasScrollTop", 0, ini_path);
    if (g_ui_mapmgr_canvas_scroll < 0) g_ui_mapmgr_canvas_scroll = 0;

    g_ui_mapmgr_focused_pane = (int)GetPrivateProfileIntA("UIState", "MapMgrFocusedPane", 0, ini_path);
    if (g_ui_mapmgr_focused_pane != 1) g_ui_mapmgr_focused_pane = 0;

    GetPrivateProfileStringA("UIState", "SaveCanvasAssetSelected", "", g_ui_save_asset_sel, sizeof(g_ui_save_asset_sel), ini_path);
    g_ui_save_asset_scroll_x = (int)GetPrivateProfileIntA("UIState", "SaveCanvasAssetScrollX", 0, ini_path);
    if (g_ui_save_asset_scroll_x < 0) g_ui_save_asset_scroll_x = 0;

    GetPrivateProfileStringA("UIState", "VariantsSelected", "", g_ui_variants_sel, sizeof(g_ui_variants_sel), ini_path);
    g_ui_variants_scroll = (int)GetPrivateProfileIntA("UIState", "VariantsScrollTop", 0, ini_path);
    if (g_ui_variants_scroll < 0) g_ui_variants_scroll = 0;

    g_ui_settings_safeguard_idx = (int)GetPrivateProfileIntA("UIState", "SettingsSafeguardIdx", 0, ini_path);
    if (g_ui_settings_safeguard_idx < 0 || g_ui_settings_safeguard_idx >= 11) g_ui_settings_safeguard_idx = 0;
    g_ui_settings_scroll_y = (int)GetPrivateProfileIntA("UIState", "SettingsScrollY", 0, ini_path);
    if (g_ui_settings_scroll_y < 0) g_ui_settings_scroll_y = 0;

    int hv = 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudGuideScrollY", 0, ini_path);        g_hud_guide_scroll_y         = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudAttrScrollY", 0, ini_path);         g_hud_attr_scroll_y          = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudOverlayGuideScrollY", 0, ini_path); g_hud_overlay_guide_scroll_y = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudOverlayToolsScrollY", 0, ini_path); g_hud_overlay_tools_scroll_y = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudElementGuideScrollY", 0, ini_path); g_hud_element_guide_scroll_y = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudElementToolsScrollY", 0, ini_path); g_hud_element_tools_scroll_y = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudCanvasGuideScrollY", 0, ini_path);  g_hud_canvas_guide_scroll_y  = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudCanvasToolsScrollY", 0, ini_path);  g_hud_canvas_tools_scroll_y  = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudPreviewGuideScrollY", 0, ini_path); g_hud_preview_guide_scroll_y = (hv > 0) ? hv : 0;
    hv = (int)GetPrivateProfileIntA("UIState", "HudPreviewInfoScrollY", 0, ini_path);  g_hud_preview_info_scroll_y  = (hv > 0) ? hv : 0;
}

void save_zuma_config(void) {
    char ini_path[MAX_PATH] = {0};
    get_zupather_config_path(ini_path, sizeof(ini_path));

    WritePrivateProfileStringA("Zuma", "LevelsDir", g_zuma_levels_dir, ini_path);
    WritePrivateProfileStringA("Zuma", "RootDir", g_zuma_root_dir, ini_path);
    WritePrivateProfileStringA("Zuma", "ExternalLevelsDir", g_zuma_ext_levels_dir, ini_path);
    WritePrivateProfileStringA("Zuma", "ExternalRootDir", g_zuma_ext_root_dir, ini_path);
    WritePrivateProfileStringA("Zuma", "LinkMode",
                               g_zuma_link_mode == ZUMA_LINK_ZULAUNCHER ? "zulauncher" : "external",
                               ini_path);
    WritePrivateProfileStringA("Zuma", "ZuLauncherMod", g_zulauncher_mod, ini_path);
    const char *pref_str = "system";
    if (g_theme_preference == THEME_PREF_DARK) pref_str = "dark";
    else if (g_theme_preference == THEME_PREF_LIGHT) pref_str = "light";
    WritePrivateProfileStringA("Preferences", "Theme", pref_str, ini_path);
    WritePrivateProfileStringA("Preferences", "Grid", g_show_grid ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowCurve", g_show_curve ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowSkull", g_show_skull ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowFrog", g_show_frog ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowCoin", g_show_coin ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowCutout", g_show_cutout ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowSprite", g_show_sprite ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ShowBgAlpha", g_show_bgalpha ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "AnimateMedia", g_animate_media ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "ColorblindMode", g_colorblind_mode ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "RollingBalls3D", g_3d_rolling_balls ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "UseZumaAssets", g_use_zuma_assets ? "1" : "0", ini_path);
    char auto_upd_buf[16];
    snprintf(auto_upd_buf, sizeof(auto_upd_buf), "%d", (int)g_auto_update_mode);
    WritePrivateProfileStringA("Preferences", "AutoUpdateMode", auto_upd_buf, ini_path);
    char num_buf[32];
    WritePrivateProfileStringA("Preferences", "PerformanceDirectBlit", g_perf_direct_blit ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "PerformanceHudCache", g_perf_hud_cache ? "1" : "0", ini_path);
    WritePrivateProfileStringA("Preferences", "PerformanceSmoothScroll", g_perf_smooth_scroll ? "1" : "0", ini_path);
    snprintf(num_buf, sizeof(num_buf), "%d", g_undo_limit);
    WritePrivateProfileStringA("Preferences", "ActionHistoryLimit", num_buf, ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressTeleport", g_suppress_warn_teleport_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressClumpTrap", g_suppress_warn_clump_trap_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressClumpLoose", g_suppress_warn_clump_loose_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressExtraPaths", g_suppress_warn_extra_paths_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressPathLimit", g_suppress_warn_path_limit_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressWebp", g_suppress_warn_webp_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressExtremeCurve", g_suppress_warn_extreme_curve_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressPriority", g_suppress_warn_priority_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressExtraVar", g_suppress_warn_extravar_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressColorblind", g_suppress_warn_colorblind_perm ? "1" : "0", ini_path);
    WritePrivateProfileStringA("DismissedWarnings", "SuppressZrDiff", g_suppress_warn_zrdiff_perm ? "1" : "0", ini_path);
    if (g_win_placement_loaded) {
        char wbuf[32];
        WritePrivateProfileStringA("Window", "HasPlacement", "1", ini_path);
        snprintf(wbuf, sizeof(wbuf), "%d", g_win_normal_x);
        WritePrivateProfileStringA("Window", "NormalX", wbuf, ini_path);
        snprintf(wbuf, sizeof(wbuf), "%d", g_win_normal_y);
        WritePrivateProfileStringA("Window", "NormalY", wbuf, ini_path);
        snprintf(wbuf, sizeof(wbuf), "%d", g_win_normal_w);
        WritePrivateProfileStringA("Window", "NormalW", wbuf, ini_path);
        snprintf(wbuf, sizeof(wbuf), "%d", g_win_normal_h);
        WritePrivateProfileStringA("Window", "NormalH", wbuf, ini_path);
        WritePrivateProfileStringA("Window", "Maximized", g_win_maximized ? "1" : "0", ini_path);
    }
    char ubuf[32];
    WritePrivateProfileStringA("UIState", "OpenCanvasSelected", g_ui_open_canvas_sel, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_open_canvas_scroll);   WritePrivateProfileStringA("UIState", "OpenCanvasScrollTop", ubuf, ini_path);
    WritePrivateProfileStringA("UIState", "MapMgrZumaSelected", g_ui_mapmgr_zuma_sel, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_mapmgr_zuma_scroll);   WritePrivateProfileStringA("UIState", "MapMgrZumaScrollTop", ubuf, ini_path);
    WritePrivateProfileStringA("UIState", "MapMgrCanvasSelected", g_ui_mapmgr_canvas_sel, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_mapmgr_canvas_scroll); WritePrivateProfileStringA("UIState", "MapMgrCanvasScrollTop", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_mapmgr_focused_pane);  WritePrivateProfileStringA("UIState", "MapMgrFocusedPane", ubuf, ini_path);
    WritePrivateProfileStringA("UIState", "SaveCanvasAssetSelected", g_ui_save_asset_sel, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_save_asset_scroll_x);  WritePrivateProfileStringA("UIState", "SaveCanvasAssetScrollX", ubuf, ini_path);
    WritePrivateProfileStringA("UIState", "VariantsSelected", g_ui_variants_sel, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_variants_scroll);      WritePrivateProfileStringA("UIState", "VariantsScrollTop", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_settings_safeguard_idx); WritePrivateProfileStringA("UIState", "SettingsSafeguardIdx", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_ui_settings_scroll_y);      WritePrivateProfileStringA("UIState", "SettingsScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_guide_scroll_y);         WritePrivateProfileStringA("UIState", "HudGuideScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_attr_scroll_y);          WritePrivateProfileStringA("UIState", "HudAttrScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_overlay_guide_scroll_y); WritePrivateProfileStringA("UIState", "HudOverlayGuideScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_overlay_tools_scroll_y); WritePrivateProfileStringA("UIState", "HudOverlayToolsScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_element_guide_scroll_y); WritePrivateProfileStringA("UIState", "HudElementGuideScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_element_tools_scroll_y); WritePrivateProfileStringA("UIState", "HudElementToolsScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_canvas_guide_scroll_y);  WritePrivateProfileStringA("UIState", "HudCanvasGuideScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_canvas_tools_scroll_y);  WritePrivateProfileStringA("UIState", "HudCanvasToolsScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_preview_guide_scroll_y); WritePrivateProfileStringA("UIState", "HudPreviewGuideScrollY", ubuf, ini_path);
    snprintf(ubuf, sizeof(ubuf), "%d", g_hud_preview_info_scroll_y);  WritePrivateProfileStringA("UIState", "HudPreviewInfoScrollY", ubuf, ini_path);
    WritePrivateProfileStringA(NULL, NULL, NULL, ini_path); /* Flush cache to disk */
}

/* Splash Screen State & Assets */
CanvasImage g_splash_img = {0};
bool g_has_splash_img = false;

RECT g_splash_rc_github = {0};
RECT g_splash_rc_gitlab = {0};
RECT g_splash_rc_new = {0};
RECT g_splash_rc_open = {0};
RECT g_splash_rc_map = {0};
int g_splash_hover_item = 0;

void load_splash_image(void) {
    if (g_has_splash_img && g_splash_img.hbm) return;

    /* 1. Try loading from compiled-in executable resource (101) */
    if (image_load_from_resource(101, &g_splash_img)) {
        g_has_splash_img = true;
        return;
    }

    /* 2. Fallback to file assets/media/ZuSPLASHscreen.jpg */
    char exe_dir[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *p1 = strrchr(exe_dir, '\\');
    char *p2 = strrchr(exe_dir, '/');
    char *s = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
    if (s) *(s + 1) = '\0';

    char splash_path[MAX_PATH];
    snprintf(splash_path, sizeof(splash_path), "%sassets\\media\\ZuSPLASHscreen.jpg", exe_dir);
    if (image_load_from_file(splash_path, &g_splash_img)) {
        g_has_splash_img = true;
        return;
    }

    if (image_load_from_file("assets\\media\\ZuSPLASHscreen.jpg", &g_splash_img)) {
        g_has_splash_img = true;
        return;
    }
}

void free_splash_image(void) {
    if (g_has_splash_img) {
        image_free(&g_splash_img);
        g_has_splash_img = false;
    }
}

void draw_github_svg_logo(HDC hdc, int dest_x, int dest_y, int dest_size, COLORREF color) {
    static const float s_gh_segs[25][6] = {
        { 5.370f, 0.000f, 0.000f, 5.370f, 0.000f, 12.000f },
        { 0.000f, 17.310f, 3.435f, 21.795f, 8.205f, 23.385f },
        { 8.805f, 23.490f, 9.030f, 23.130f, 9.030f, 22.815f },
        { 9.030f, 22.530f, 9.015f, 21.585f, 9.015f, 20.580f },
        { 6.000f, 21.135f, 5.220f, 19.845f, 4.980f, 19.170f },
        { 4.845f, 18.825f, 4.260f, 17.760f, 3.750f, 17.475f },
        { 3.330f, 17.250f, 2.730f, 16.695f, 3.735f, 16.680f },
        { 4.680f, 16.665f, 5.355f, 17.550f, 5.580f, 17.910f },
        { 6.660f, 19.725f, 8.385f, 19.215f, 9.075f, 18.900f },
        { 9.180f, 18.120f, 9.495f, 17.595f, 9.840f, 17.295f },
        { 7.170f, 16.995f, 4.380f, 15.960f, 4.380f, 11.370f },
        { 4.380f, 10.065f, 4.845f, 8.985f, 5.610f, 8.145f },
        { 5.490f, 7.845f, 5.070f, 6.615f, 5.730f, 4.965f },
        { 5.730f, 4.965f, 6.735f, 4.650f, 9.030f, 6.195f },
        { 9.990f, 5.925f, 11.010f, 5.790f, 12.030f, 5.790f },
        { 13.050f, 5.790f, 14.070f, 5.925f, 15.030f, 6.195f },
        { 17.325f, 4.635f, 18.330f, 4.965f, 18.330f, 4.965f },
        { 18.990f, 6.615f, 18.570f, 7.845f, 18.450f, 8.145f },
        { 19.215f, 8.985f, 19.680f, 10.065f, 19.680f, 11.370f },
        { 19.680f, 15.975f, 16.875f, 16.995f, 14.205f, 17.295f },
        { 14.640f, 17.670f, 15.015f, 18.390f, 15.015f, 19.515f },
        { 15.015f, 21.120f, 15.000f, 22.410f, 15.000f, 22.815f },
        { 15.000f, 23.130f, 15.225f, 23.505f, 15.825f, 23.385f },
        { 20.695f, 21.752f, 24.000f, 17.165f, 24.000f, 12.000f },
        { 24.000f, 5.370f, 18.630f, 0.000f, 12.000f, 0.000f }
    };

    float scale = (float)dest_size / 24.0f;
    HBRUSH br = CreateSolidBrush(color);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));

    BeginPath(hdc);
    MoveToEx(hdc, (int)roundf(dest_x + 12.0f * scale), (int)roundf(dest_y + 0.0f * scale), NULL);

    for (int i = 0; i < 25; ++i) {
        POINT pts[3];
        pts[0].x = (int)roundf(dest_x + s_gh_segs[i][0] * scale);
        pts[0].y = (int)roundf(dest_y + s_gh_segs[i][1] * scale);
        pts[1].x = (int)roundf(dest_x + s_gh_segs[i][2] * scale);
        pts[1].y = (int)roundf(dest_y + s_gh_segs[i][3] * scale);
        pts[2].x = (int)roundf(dest_x + s_gh_segs[i][4] * scale);
        pts[2].y = (int)roundf(dest_y + s_gh_segs[i][5] * scale);
        PolyBezierTo(hdc, pts, 3);
    }

    CloseFigure(hdc);
    EndPath(hdc);

    SetPolyFillMode(hdc, WINDING);
    FillPath(hdc);

    SelectObject(hdc, old_pen);
    SelectObject(hdc, old_br);
    DeleteObject(br);
}

void draw_gitlab_svg_logo(HDC hdc, int dest_x, int dest_y, int dest_size, COLORREF color) {
    static const float s_gl_pts[11][2] = {
        { 12.00f, 22.80f },
        {  0.65f, 14.55f },
        {  0.55f, 13.75f },
        {  4.05f,  2.15f },
        {  4.65f,  2.15f },
        {  7.85f, 10.45f },
        { 16.15f, 10.45f },
        { 19.35f,  2.15f },
        { 19.95f,  2.15f },
        { 23.45f, 13.75f },
        { 23.35f, 14.55f }
    };

    float scale = (float)dest_size / 24.0f;
    POINT pts[11];
    for (int i = 0; i < 11; ++i) {
        pts[i].x = (int)roundf(dest_x + s_gl_pts[i][0] * scale);
        pts[i].y = (int)roundf(dest_y + s_gl_pts[i][1] * scale);
    }

    HBRUSH br = CreateSolidBrush(color);
    HBRUSH old_br = (HBRUSH)SelectObject(hdc, br);
    HPEN old_pen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));

    SetPolyFillMode(hdc, WINDING);
    Polygon(hdc, pts, 11);

    SelectObject(hdc, old_pen);
    SelectObject(hdc, old_br);
    DeleteObject(br);
}





/* ============================================================================
 * Application Error Logging & Crash Handling Implementation
 * ============================================================================ */
static bool s_error_log_session_active = false;

static void get_error_log_path(char *out_path, size_t max_len) {
    char exe_path[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe_path, MAX_PATH);
    char *p_slash = strrchr(exe_path, '\\');
    if (!p_slash) p_slash = strrchr(exe_path, '/');
    if (p_slash) {
        *p_slash = '\0';
        snprintf(out_path, max_len, "%s\\error.txt", exe_path);
    } else {
        snprintf(out_path, max_len, "error.txt");
    }
}

static FILE* open_session_error_log(void) {
    char log_path[MAX_PATH];
    get_error_log_path(log_path, sizeof(log_path));

    const char *mode = s_error_log_session_active ? "a" : "w";
    FILE *f = fopen(log_path, mode);
    if (!f) return NULL;

    if (!s_error_log_session_active) {
        s_error_log_session_active = true;
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(f, "=======================================================\n");
        fprintf(f, " ZuPather Error & Crash Diagnostic Log\n");
        fprintf(f, " Session Started : %04d-%02d-%02d %02d:%02d:%02d\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        fprintf(f, " Version         : %s\n", ZUPATHER_VERSION_STR);
#if defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__)
        fprintf(f, " Architecture    : 64-bit (x64)\n");
#else
        fprintf(f, " Architecture    : 32-bit (x86)\n");
#endif
        fprintf(f, " File Location   : %s\n", log_path);
        fprintf(f, "=======================================================\n\n");
    }
    return f;
}

void log_app_error(const char *category, const char *fmt, ...) {
    FILE *f = open_session_error_log();
    if (!f) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "[%04d-%02d-%02d %02d:%02d:%02d] [%s] ",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
            category ? category : "ERROR");

    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);
    fprintf(f, "\n");
    fflush(f);
    fclose(f);
}



#if defined(_WIN32) && !defined(__APPLE__)
void init_error_handler(void) {
    zupather_install_windows_crash_handler();
}
#elif defined(__APPLE__) || defined(__linux__)
void init_error_handler(void) {
    zp_macos_install_crash_handler();
}
#endif

/* Dismissed Warning Prompts Implementation */
bool g_suppress_warn_teleport_session = false;
bool g_suppress_warn_teleport_perm = false;
bool g_suppress_warn_clump_trap_session = false;
bool g_suppress_warn_clump_trap_perm = false;
bool g_suppress_warn_clump_loose_session = false;
bool g_suppress_warn_clump_loose_perm = false;
bool g_suppress_warn_extra_paths_session = false;
bool g_suppress_warn_extra_paths_perm = false;
bool g_suppress_warn_path_limit_session = false;
bool g_suppress_warn_path_limit_perm = false;
bool g_suppress_warn_webp_session = false;
bool g_suppress_warn_webp_perm = false;
bool g_suppress_warn_extreme_curve_session = false;
bool g_suppress_warn_extreme_curve_perm = false;
bool g_suppress_warn_priority_session = false;
bool g_suppress_warn_priority_perm = false;
bool g_suppress_warn_extravar_session = false;
bool g_suppress_warn_extravar_perm = false;
bool g_suppress_warn_colorblind_session = false;
bool g_suppress_warn_colorblind_perm = false;
bool g_suppress_warn_zrdiff_session = false;
bool g_suppress_warn_zrdiff_perm = false;

bool is_warning_suppressed_teleport(void) { return g_suppress_warn_teleport_session || g_suppress_warn_teleport_perm; }
bool is_warning_suppressed_clump_trap(void) { return g_suppress_warn_clump_trap_session || g_suppress_warn_clump_trap_perm; }
bool is_warning_suppressed_clump_loose(void) { return g_suppress_warn_clump_loose_session || g_suppress_warn_clump_loose_perm; }
bool is_warning_suppressed_extra_paths(void) { return g_suppress_warn_extra_paths_session || g_suppress_warn_extra_paths_perm; }
bool is_warning_suppressed_path_limit(void) { return g_suppress_warn_path_limit_session || g_suppress_warn_path_limit_perm; }
bool is_warning_suppressed_webp(void) { return g_suppress_warn_webp_session || g_suppress_warn_webp_perm; }
bool is_warning_suppressed_extreme_curve(void) { return g_suppress_warn_extreme_curve_session || g_suppress_warn_extreme_curve_perm; }
bool is_warning_suppressed_priority(void) { return g_suppress_warn_priority_session || g_suppress_warn_priority_perm; }
bool is_warning_suppressed_extravar(void) { return g_suppress_warn_extravar_session || g_suppress_warn_extravar_perm; }
bool is_warning_suppressed_colorblind(void) { return g_suppress_warn_colorblind_session || g_suppress_warn_colorblind_perm; }
bool is_warning_suppressed_zrdiff(void) { return g_suppress_warn_zrdiff_session || g_suppress_warn_zrdiff_perm; }

void reset_session_warnings(void) {
    g_suppress_warn_teleport_session = false;
    g_suppress_warn_clump_trap_session = false;
    g_suppress_warn_clump_loose_session = false;
    g_suppress_warn_extra_paths_session = false;
    g_suppress_warn_path_limit_session = false;
    g_suppress_warn_webp_session = false;
    g_suppress_warn_extreme_curve_session = false;
    g_suppress_warn_priority_session = false;
    g_suppress_warn_extravar_session = false;
    g_suppress_warn_colorblind_session = false;
    g_suppress_warn_zrdiff_session = false;
}

void reset_all_warnings(void) {
    reset_session_warnings();
    g_suppress_warn_teleport_perm = false;
    g_suppress_warn_clump_trap_perm = false;
    g_suppress_warn_clump_loose_perm = false;
    g_suppress_warn_extra_paths_perm = false;
    g_suppress_warn_path_limit_perm = false;
    g_suppress_warn_webp_perm = false;
    g_suppress_warn_extreme_curve_perm = false;
    g_suppress_warn_priority_perm = false;
    g_suppress_warn_extravar_perm = false;
    g_suppress_warn_colorblind_perm = false;
    g_suppress_warn_zrdiff_perm = false;
    char ini_path[MAX_PATH] = {0};
    get_zupather_config_path(ini_path, sizeof(ini_path));
    WritePrivateProfileStringA("DismissedWarnings", NULL, NULL, ini_path);
    WritePrivateProfileStringA(NULL, NULL, NULL, ini_path);
}

/* ============================================================================
 * ZuCompleluxe v0.8.1+ ExtraSkin Conditional Evaluator & Variant Helpers
 * (100% parity with modules/zumaextraskin.dll ZEV_MatchWhen)
 * ============================================================================ */
static void zp_trim_copy(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    dst[0] = '\0';
    if (!src) return;
    while (*src && (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n')) src++;
    size_t len = strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t' || src[len - 1] == '\r' || src[len - 1] == '\n')) len--;
    if (len >= dst_sz) len = dst_sz - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool zupather_is_var_default(const char *var_id) {
    char tmp[64];
    zp_trim_copy(var_id, tmp, sizeof(tmp));
    if (!tmp[0]) return true;
    return (_stricmp(tmp, "default") == 0 || _stricmp(tmp, "none") == 0);
}

static bool zupather_is_when_always(const char *expr_tok) {
    char tmp[64];
    zp_trim_copy(expr_tok, tmp, sizeof(tmp));
    if (!tmp[0]) return true;
    return (_stricmp(tmp, "default") == 0 ||
            _stricmp(tmp, "none") == 0 ||
            _stricmp(tmp, "all") == 0);
}

bool zupather_match_when(const char *when_expr, const char *active_var) {
    if (!when_expr || !when_expr[0]) return true;
    char expr_buf[128];
    zp_trim_copy(when_expr, expr_buf, sizeof(expr_buf));
    if (!expr_buf[0]) return true;

    char act_buf[64];
    if (zupather_is_var_default(active_var)) {
        act_buf[0] = '\0';
    } else {
        zp_trim_copy(active_var, act_buf, sizeof(act_buf));
    }

    int has_pos = 0;
    int pos_matched = 0;
    int neg_failed = 0;

    char *p = expr_buf;
    while (*p) {
        while (*p && (*p == ',' || *p == '|' || *p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != ',' && *p != '|') p++;
        char saved = *p;
        *p = '\0';

        char tok[64];
        zp_trim_copy(start, tok, sizeof(tok));
        if (tok[0]) {
            if (tok[0] == '!') {
                char ntok[64];
                zp_trim_copy(tok + 1, ntok, sizeof(ntok));
                if (!zupather_is_when_always(ntok) && act_buf[0] && _stricmp(ntok, act_buf) == 0) {
                    neg_failed = 1;
                }
            } else {
                has_pos = 1;
                if (zupather_is_when_always(tok)) {
                    pos_matched = 1;
                } else if (act_buf[0] && _stricmp(tok, act_buf) == 0) {
                    pos_matched = 1;
                }
            }
        }
        if (saved) p++;
        else break;
    }

    if (neg_failed) return false;
    if (has_pos) return (pos_matched != 0);
    return true;
}

int zupather_find_or_add_variant(const char *id, const char *dispname, const char *thumbnail, const char *image) {
    char clean_id[64];
    zp_trim_copy(id, clean_id, sizeof(clean_id));
    if (!clean_id[0] || zupather_is_when_always(clean_id)) return -1;

    for (int i = 0; i < g_level_variant_count; ++i) {
        if (_stricmp(g_level_variants[i].id, clean_id) == 0) {
            if (dispname && dispname[0]) {
                strncpy(g_level_variants[i].dispname, dispname, sizeof(g_level_variants[i].dispname) - 1);
                g_level_variants[i].dispname[sizeof(g_level_variants[i].dispname) - 1] = '\0';
            }
            if (thumbnail && thumbnail[0]) {
                strncpy(g_level_variants[i].thumbnail, thumbnail, sizeof(g_level_variants[i].thumbnail) - 1);
                g_level_variants[i].thumbnail[sizeof(g_level_variants[i].thumbnail) - 1] = '\0';
            }
            if (image && image[0]) {
                strncpy(g_level_variants[i].image, image, sizeof(g_level_variants[i].image) - 1);
                g_level_variants[i].image[sizeof(g_level_variants[i].image) - 1] = '\0';
            }
            return i;
        }
    }
    if (g_level_variant_count >= MAX_LEVEL_VARIANTS) return -1;
    LevelVariantDef *v = &g_level_variants[g_level_variant_count++];
    memset(v, 0, sizeof(*v));
    snprintf(v->id, sizeof(v->id), "%s", clean_id);
    if (dispname && dispname[0]) {
        snprintf(v->dispname, sizeof(v->dispname), "%s", dispname);
    } else {
        snprintf(v->dispname, sizeof(v->dispname), "%s", clean_id);
        if (v->dispname[0] >= 'a' && v->dispname[0] <= 'z') v->dispname[0] -= ('a' - 'A');
    }
    if (thumbnail && thumbnail[0]) snprintf(v->thumbnail, sizeof(v->thumbnail), "%s", thumbnail);
    if (image && image[0]) snprintf(v->image, sizeof(v->image), "%s", image);
    return g_level_variant_count - 1;
}

void zupather_register_variants_from_when(const char *when_expr) {
    if (!when_expr || !when_expr[0]) return;
    char buf[128];
    zp_trim_copy(when_expr, buf, sizeof(buf));
    char *p = buf;
    while (*p) {
        while (*p && (*p == ',' || *p == '|' || *p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != ',' && *p != '|') p++;
        char saved = *p;
        *p = '\0';
        char tok[64];
        zp_trim_copy(start, tok, sizeof(tok));
        const char *id = (tok[0] == '!') ? (tok + 1) : tok;
        zupather_find_or_add_variant(id, NULL, NULL, NULL);
        if (saved) p++;
        else break;
    }
}

void zupather_parse_vars_attr(const char *vars_attr) {
    if (!vars_attr || !vars_attr[0]) return;
    char buf[512];
    zp_trim_copy(vars_attr, buf, sizeof(buf));
    char *p = buf;
    while (*p) {
        while (*p && (*p == ';' || *p == ',' || *p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        char *semi = strchr(p, ';');
        char *comma = strchr(p, ',');
        char *sep = NULL;
        if (semi && comma) sep = (semi < comma) ? semi : comma;
        else sep = semi ? semi : comma;
        if (sep) *sep = '\0';

        char entry[256];
        zp_trim_copy(p, entry, sizeof(entry));
        if (entry[0]) {
            char *f1 = entry;
            char *c1 = strchr(f1, ':');
            char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
            char *c3 = c2 ? strchr(c2 + 1, ':') : NULL;
            if (c1) *c1 = '\0';
            if (c2) *c2 = '\0';
            if (c3) *c3 = '\0';
            zupather_find_or_add_variant(f1, c1 ? (c1 + 1) : NULL, c2 ? (c2 + 1) : NULL, c3 ? (c3 + 1) : NULL);
        }
        if (sep) p = sep + 1;
        else break;
    }
}

bool zupather_variant_exists(const char *var_id) {
    if (!var_id || !var_id[0]) return false;
    char clean[64];
    zp_trim_copy(var_id, clean, sizeof(clean));
    if (!clean[0]) return false;
    for (int i = 0; i < g_level_variant_count; ++i) {
        if (_stricmp(g_level_variants[i].id, clean) == 0) {
            return true;
        }
    }
    return false;
}

void zupather_prune_variant_from_when(char *when_expr, size_t cap, const char *removed_id) {
    if (!when_expr || cap == 0 || !when_expr[0] || !removed_id || !removed_id[0]) return;
    char target[64];
    zp_trim_copy(removed_id, target, sizeof(target));
    if (!target[0]) return;

    char buf[128];
    zp_trim_copy(when_expr, buf, sizeof(buf));
    char rebuilt[128];
    rebuilt[0] = '\0';
    size_t rlen = 0;

    char *p = buf;
    while (*p) {
        while (*p && (*p == ',' || *p == '|' || *p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != ',' && *p != '|') p++;
        char saved = *p;
        *p = '\0';

        char tok[64], clean[64];
        zp_trim_copy(start, tok, sizeof(tok));
        if (tok[0]) {
            const char *raw_id = (tok[0] == '!') ? (tok + 1) : tok;
            zp_trim_copy(raw_id, clean, sizeof(clean));
            if (!(clean[0] && _stricmp(clean, target) == 0)) {
                char kept[68];
                if (tok[0] == '!') snprintf(kept, sizeof(kept), "!%s", clean);
                else snprintf(kept, sizeof(kept), "%s", clean);
                size_t klen = strlen(kept);
                if (kept[0] && rlen + klen + 2 < sizeof(rebuilt)) {
                    if (rlen > 0) rebuilt[rlen++] = ',';
                    memcpy(rebuilt + rlen, kept, klen);
                    rlen += klen;
                    rebuilt[rlen] = '\0';
                }
            }
        }
        if (saved) p++;
        else break;
    }
    snprintf(when_expr, cap, "%s", rebuilt);
}

bool zupather_remove_variant_at(int idx) {
    if (idx < 0 || idx >= g_level_variant_count) return false;
    char removed_id[64];
    snprintf(removed_id, sizeof(removed_id), "%s", g_level_variants[idx].id);

    for (int i = idx; i < g_level_variant_count - 1; ++i) {
        g_level_variants[i] = g_level_variants[i + 1];
    }
    if (g_level_variant_count > 0) {
        memset(&g_level_variants[g_level_variant_count - 1], 0, sizeof(LevelVariantDef));
        g_level_variant_count--;
    }

    if (removed_id[0]) {
        zupather_set_variant_visible(removed_id, true);
        for (int i = 0; i < g_cutout_count; ++i) {
            zupather_prune_variant_from_when(g_cutouts[i].when_expr, sizeof(g_cutouts[i].when_expr), removed_id);
        }
        for (int i = 0; i < g_sprite_count; ++i) {
            zupather_prune_variant_from_when(g_sprites[i].when_expr, sizeof(g_sprites[i].when_expr), removed_id);
        }
        for (int i = 0; i < g_bg_alpha_count; ++i) {
            zupather_prune_variant_from_when(g_bg_alphas[i].when_expr, sizeof(g_bg_alphas[i].when_expr), removed_id);
        }
        for (int i = 0; i < g_treasure_point_count; ++i) {
            zupather_prune_variant_from_when(g_treasure_points[i].when_expr, sizeof(g_treasure_points[i].when_expr), removed_id);
        }
        zupather_prune_variant_from_when(g_pending_cutout_when, sizeof(g_pending_cutout_when), removed_id);
        zupather_prune_variant_from_when(g_pending_sprite_when, sizeof(g_pending_sprite_when), removed_id);
        zupather_prune_variant_from_when(g_pending_bgalpha_when, sizeof(g_pending_bgalpha_when), removed_id);
        zupather_prune_variant_from_when(g_pending_coin_when, sizeof(g_pending_coin_when), removed_id);
    }
    return true;
}

int zupather_collect_variant_ids(char out_ids[][64], int max_ids) {
    int cnt = 0;
    if (!out_ids || max_ids <= 0) return 0;

    for (int i = 0; i < g_level_variant_count && cnt < max_ids; ++i) {
        if (g_level_variants[i].id[0]) {
            snprintf(out_ids[cnt++], 64, "%s", g_level_variants[i].id);
        }
    }
    return cnt;
}

bool zupather_is_variant_visible(const char *var_id) {
    if (!var_id || !var_id[0]) return true;
    char clean[64];
    zp_trim_copy(var_id, clean, sizeof(clean));
    if (!clean[0]) return true;
    for (int i = 0; i < g_hidden_preview_var_count; ++i) {
        if (_stricmp(g_hidden_preview_vars[i], clean) == 0) {
            return false;
        }
    }
    return true;
}

void zupather_set_variant_visible(const char *var_id, bool visible) {
    if (!var_id || !var_id[0]) return;
    char clean[64];
    zp_trim_copy(var_id, clean, sizeof(clean));
    if (!clean[0]) return;

    int found = -1;
    for (int i = 0; i < g_hidden_preview_var_count; ++i) {
        if (_stricmp(g_hidden_preview_vars[i], clean) == 0) {
            found = i;
            break;
        }
    }
    if (visible) {
        if (found >= 0) {
            for (int j = found; j < g_hidden_preview_var_count - 1; ++j) {
                snprintf(g_hidden_preview_vars[j], 64, "%s", g_hidden_preview_vars[j + 1]);
            }
            g_hidden_preview_var_count--;
        }
    } else {
        if (found < 0 && g_hidden_preview_var_count < (MAX_LEVEL_VARIANTS * 2)) {
            snprintf(g_hidden_preview_vars[g_hidden_preview_var_count++], 64, "%s", clean);
        }
    }
    zupather_deselect_hidden_objects();
}

void zupather_toggle_variant_visible(const char *var_id) {
    zupather_set_variant_visible(var_id, !zupather_is_variant_visible(var_id));
}

void zupather_set_all_variants_visible(bool visible) {
    g_hidden_preview_var_count = 0;
    if (!visible) {
        char var_ids[MAX_LEVEL_VARIANTS * 2][64];
        int n_vars = zupather_collect_variant_ids(var_ids, MAX_LEVEL_VARIANTS * 2);
        for (int i = 0; i < n_vars && g_hidden_preview_var_count < (MAX_LEVEL_VARIANTS * 2); ++i) {
            snprintf(g_hidden_preview_vars[g_hidden_preview_var_count++], 64, "%s", var_ids[i]);
        }
    }
    zupather_deselect_hidden_objects();
}

bool zupather_variants_toggle_should_show(void) {
    char var_ids[MAX_LEVEL_VARIANTS * 2][64];
    int n_vars = zupather_collect_variant_ids(var_ids, MAX_LEVEL_VARIANTS * 2);
    if (n_vars <= 0) return false;
    int shown = 0;
    for (int i = 0; i < n_vars; ++i) {
        if (zupather_is_variant_visible(var_ids[i])) shown++;
    }
    int hidden = n_vars - shown;
    return (hidden > shown);
}

bool zupather_toggle_all_variants_visible(void) {
    bool target = zupather_variants_toggle_should_show();
    zupather_set_all_variants_visible(target);
    return target;
}

bool zupather_should_render_when(const char *when_expr) {
    if (!when_expr || !when_expr[0]) return true;
    char expr_buf[128];
    zp_trim_copy(when_expr, expr_buf, sizeof(expr_buf));
    if (!expr_buf[0]) return true;

    /* When actively previewing/editing a single skin, filter strictly to that skin! */
    if (g_active_edit_variant[0]) {
        return zupather_match_when(expr_buf, g_active_edit_variant);
    }

    char var_ids[MAX_LEVEL_VARIANTS * 2][64];
    int n_vars = zupather_collect_variant_ids(var_ids, MAX_LEVEL_VARIANTS * 2);
    if (n_vars <= 0) {
        return zupather_match_when(expr_buf, "");
    }

    int enabled_count = 0;
    for (int i = 0; i < n_vars; ++i) {
        if (zupather_is_variant_visible(var_ids[i])) {
            enabled_count++;
            if (zupather_match_when(expr_buf, var_ids[i])) {
                return true;
            }
        }
    }
    if (enabled_count == 0) {
        return false;
    }
    return false;
}

bool zupather_is_frog_visible(void) {
    return g_has_frog && g_show_frog;
}

bool zupather_is_coin_visible(int idx) {
    if (idx < 0 || idx >= g_treasure_point_count) return false;
    if (!g_show_coin) return false;
    return zupather_should_render_when(g_treasure_points[idx].when_expr);
}

bool zupather_is_cutout_visible(int idx) {
    if (idx < 0 || idx >= g_cutout_count) return false;
    if (!g_show_cutout) return false;
    return zupather_should_render_when(g_cutouts[idx].when_expr);
}

bool zupather_is_sprite_visible(int idx) {
    if (idx < 0 || idx >= g_sprite_count) return false;
    if (!g_show_sprite) return false;
    return zupather_should_render_when(g_sprites[idx].when_expr);
}

bool zupather_is_bgalpha_visible(int idx) {
    if (idx < 0 || idx >= g_bg_alpha_count) return false;
    if (!g_show_bgalpha) return false;
    return zupather_should_render_when(g_bg_alphas[idx].when_expr);
}

void zupather_deselect_hidden_objects(void) {
    if (!zupather_is_frog_visible()) {
        g_frog_selected = false;
        g_frog_hovered = false;
    }
    for (int i = 0; i < g_treasure_point_count; ++i) {
        if (!zupather_is_coin_visible(i)) {
            g_treasure_points[i].selected = false;
            if (g_hovered_coin_idx == i) g_hovered_coin_idx = -1;
        }
    }
    for (int i = 0; i < g_cutout_count; ++i) {
        if (!zupather_is_cutout_visible(i)) {
            g_cutouts[i].selected = false;
            if (g_hovered_cutout_idx == i) g_hovered_cutout_idx = -1;
            if (g_selected_cutout_idx == i) g_selected_cutout_idx = -1;
        }
    }
    for (int i = 0; i < g_sprite_count; ++i) {
        if (!zupather_is_sprite_visible(i)) {
            g_sprites[i].selected = false;
            if (g_hovered_sprite_idx == i) g_hovered_sprite_idx = -1;
            if (g_selected_sprite_idx == i) g_selected_sprite_idx = -1;
        }
    }
    for (int i = 0; i < g_bg_alpha_count; ++i) {
        if (!zupather_is_bgalpha_visible(i)) {
            g_bg_alphas[i].selected = false;
            if (g_hovered_bgalpha_idx == i) g_hovered_bgalpha_idx = -1;
            if (g_selected_bgalpha_idx == i) g_selected_bgalpha_idx = -1;
            if (g_editing_bgalpha_idx == i) {
                g_editing_bgalpha_idx = -1;
                if (!g_placing_bgalpha) g_placing_bgalpha_vector = false;
            }
        }
    }
    if (!g_show_curve) {
        g_hovered_curve_seg_path = -1;
        g_hovered_curve_seg_idx = -1;
        g_var_hover_active = false;
        for (int p = 0; p < g_path_count; ++p) {
            for (int n = 0; n < g_paths[p].node_count; ++n) {
                g_paths[p].nodes[n].selected = false;
            }
        }
    }
}

void sync_overlay_opacity_edit_box(float opacity_01) {
    if (!g_edit_overlay_opacity || !IsWindow(g_edit_overlay_opacity)) return;
    if (opacity_01 < 0.0f) opacity_01 = 0.0f;
    if (opacity_01 > 1.0f) opacity_01 = 1.0f;
    int pct = (int)roundf(opacity_01 * 100.0f);
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", pct);
    char cur[16] = {0};
    GetWindowTextA(g_edit_overlay_opacity, cur, sizeof(cur));
    if (strcmp(cur, buf) != 0) {
        g_in_opacity_update = true;
        SetWindowTextA(g_edit_overlay_opacity, buf);
        g_in_opacity_update = false;
    }
}

void apply_selected_overlay_opacity(float opacity_01, bool capture_undo) {
    if (opacity_01 < 0.0f) opacity_01 = 0.0f;
    if (opacity_01 > 1.0f) opacity_01 = 1.0f;
    g_pending_sprite_opacity = opacity_01;
    bool changed_sprite = false;
    if (g_mode_overlay && !g_placing_sprite) {
        int sel_sp = get_active_selected_sprite_idx();
        if (sel_sp >= 0 && sel_sp < g_sprite_count && zupather_is_sprite_visible(sel_sp)) {
            if (fabsf(g_sprites[sel_sp].opacity - opacity_01) > 0.0005f) {
                g_sprites[sel_sp].opacity = opacity_01;
                changed_sprite = true;
            }
        }
    }
    if (g_edit_overlay_opacity && GetFocus() != g_edit_overlay_opacity) {
        sync_overlay_opacity_edit_box(opacity_01);
    }
    if (capture_undo && changed_sprite) {
        undo_snapshot_capture("Change Sprite Opacity");
    } else if (changed_sprite) {
        undo_mark_dirty();
    }
}

/* Colorblind Symbol Pre-baking (ZuCompleluxe v0.7.3+ algorithm) */
typedef struct {
    float   outline_a;
    uint8_t sh_r, sh_g, sh_b;
    float   sh_a;
    uint8_t core_r, core_g, core_b;
} ZpCbEmblemStyle;

static const ZpCbEmblemStyle k_zp_cb_palette[COLORBLIND_SYMBOL_COUNT] = {
    { 0.94f,   0,  36, 120, 0.50f, 232, 248, 255 }, /*  0 Blue   */
    { 0.96f, 138,  86,   0, 0.72f, 255, 254, 226 }, /*  1 Yellow */
    { 0.94f, 130,  10,  14, 0.50f, 255, 234, 234 }, /*  2 Red    */
    { 0.95f,   0,  86,  20, 0.62f, 232, 255, 238 }, /*  3 Green  */
    { 0.94f,  88,  10, 120, 0.55f, 250, 234, 255 }, /*  4 Purple */
    { 0.96f,  46,  56,  72, 0.68f, 255, 255, 255 }, /*  5 White  */
    { 0.95f, 140,  46,   0, 0.64f, 255, 244, 224 }, /*  6 Orange */
    { 0.78f,   4,  18,  72, 0.30f, 226, 242, 255 }, /*  7 Navy   */
    { 0.95f,   0,  82, 104, 0.64f, 228, 255, 255 }, /*  8 Cyan   */
    { 0.75f,  10,  12,  16, 0.25f, 255, 255, 255 }, /*  9 Black  */
    { 0.96f, 122,  84,  26, 0.70f, 255, 252, 236 }, /* 10 Cream  */
    { 0.94f,  84,  38,   6, 0.52f, 255, 242, 220 }  /* 11 Brown  */
};

static uint8_t zp_cb_clamp_u8(float v) {
    int iv = (int)(v + 0.5f);
    if (iv < 0) return 0;
    if (iv > 255) return 255;
    return (uint8_t)iv;
}

static float zp_cb_clamp_01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

void free_colorblind_symbols(void) {
    for (int i = 0; i < COLORBLIND_SYMBOL_COUNT; ++i) {
        if (g_has_cb_symbol_imgs[i]) {
            image_free(&g_cb_symbol_imgs[i]);
            g_has_cb_symbol_imgs[i] = false;
        }
    }
}

int get_preview_ball_cb_index(int color_idx) {
    if (color_idx >= 0 && color_idx < g_preview_ball_color_count && color_idx < MAX_PREVIEW_BALL_COLORS) {
        int mapped = g_ball_cb_indices[color_idx];
        if (mapped >= 0 && mapped < COLORBLIND_SYMBOL_COUNT) return mapped;
    }
    return ((color_idx % COLORBLIND_SYMBOL_COUNT) + COLORBLIND_SYMBOL_COUNT) % COLORBLIND_SYMBOL_COUNT;
}

void load_colorblind_symbols(void) {
    free_colorblind_symbols();

    CanvasImage raw_sym;
    memset(&raw_sym, 0, sizeof(raw_sym));
    bool loaded = false;

    if (g_use_zuma_assets) {
        static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
        char roots[6][MAX_PATH];
        int nr = zp_get_zuma_search_roots(roots, 6);
        static const char *exts[4] = { ".png", ".jpg", ".webp", ".gif" };
        for (int r = 0; r < nr && !loaded; ++r) {
            for (int s = 0; s < 3 && !loaded; ++s) {
                char dir[MAX_PATH];
                snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                if (!zp_dir_exists(dir)) continue;
                for (int e = 0; e < 4 && !loaded; ++e) {
                    char pbuf[MAX_PATH];
                    snprintf(pbuf, sizeof(pbuf), "%s/_baSymbol%s", dir, exts[e]);
                    if (zp_file_exists_plain(pbuf)) {
                        if (image_load_from_file(pbuf, &raw_sym)) {
                            loaded = true;
                        }
                    }
                }
            }
        }
    }
    if (!loaded && image_load_from_resource(IDR_SPRITE_COLORBLIND_SYM, &raw_sym)) {
        loaded = true;
    }
    if (!loaded) {
        char exe_dir[MAX_PATH] = {0};
        GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
        char *p1 = strrchr(exe_dir, '\\');
        char *p2 = strrchr(exe_dir, '/');
        char *last_slash = (p2 && (!p1 || p2 > p1)) ? p2 : p1;
        if (last_slash) *(last_slash + 1) = '\0';
        char s_path[MAX_PATH];
        snprintf(s_path, sizeof(s_path), "%sassets\\media\\_baSymbol.jpg", exe_dir);
        if (image_load_from_file(s_path, &raw_sym) || image_load_from_file("assets\\media\\_baSymbol.jpg", &raw_sym)) {
            loaded = true;
        }
    }
    if (!loaded || !raw_sym.bits || raw_sym.width < COLORBLIND_SYMBOL_COUNT || raw_sym.height <= 0) {
        image_free(&raw_sym);
        return;
    }

    int cw = raw_sym.width / COLORBLIND_SYMBOL_COUNT;
    int ch = raw_sym.height;
    if (cw <= 0 || ch <= 0 || cw > 32 || ch > 32) {
        image_free(&raw_sym);
        return;
    }

    const uint32_t *bits = (const uint32_t *)raw_sym.bits;
    uint32_t min_a = 255u, max_a = 0u;
    size_t total_px = (size_t)raw_sym.width * (size_t)raw_sym.height;
    for (size_t i = 0; i < total_px; ++i) {
        uint32_t a = (bits[i] >> 24) & 0xFFu;
        if (a < min_a) min_a = a;
        if (a > max_a) max_a = a;
    }
    bool use_alpha = (min_a < 250u && max_a > 20u);

    float mask_m[32 * 32], rim_m[32 * 32], sh_blur[32 * 32], tmp[32 * 32], kern[15];
    int small_cell = (cw < 24);
    int rad = small_cell ? 1 : 2;
    int blur_rad = small_cell ? 3 : 6;
    float blur_sig = small_cell ? 1.15f : 2.35f;
    float cx = ((float)(cw - 1)) * 0.5f;
    float cy = ((float)(ch - 1)) * 0.5f;
    float r_in  = small_cell ? 5.5f : 12.8f;
    float r_out = small_cell ? 7.3f : 15.6f;

    float wsum = 0.0f;
    float bdenom = 2.0f * blur_sig * blur_sig;
    for (int k = -blur_rad; k <= blur_rad; ++k) {
        float w = expf(-((float)(k * k)) / bdenom);
        kern[k + blur_rad] = w;
        wsum += w;
    }
    for (int k = 0; k <= 2 * blur_rad; ++k) kern[k] /= wsum;

    HDC sdc = GetDC(NULL);
    for (int c = 0; c < COLORBLIND_SYMBOL_COUNT; ++c) {
        int x0 = c * cw;
        for (int ly = 0; ly < ch; ++ly) {
            const uint32_t *row = bits + (size_t)ly * (size_t)raw_sym.width + x0;
            for (int lx = 0; lx < cw; ++lx) {
                uint32_t px = row[lx];
                uint32_t raw;
                if (use_alpha) {
                    raw = (px >> 24) & 0xFFu;
                } else {
                    uint32_t r = (px >> 16) & 0xFFu;
                    uint32_t g = (px >>  8) & 0xFFu;
                    uint32_t b =  px        & 0xFFu;
                    raw = r;
                    if (g > raw) raw = g;
                    if (b > raw) raw = b;
                }
                mask_m[ly * cw + lx] = (raw <= 16u) ? 0.0f : zp_cb_clamp_01((float)(raw - 16u) / (255.0f - 16.0f));
            }
        }
        for (int ly = 0; ly < ch; ++ly) {
            for (int lx = 0; lx < cw; ++lx) {
                float best = 0.0f;
                for (int dy = -rad; dy <= rad; ++dy) {
                    int ny = ly + dy;
                    if (ny < 0 || ny >= ch) continue;
                    for (int dx = -rad; dx <= rad; ++dx) {
                        int nx = lx + dx;
                        if (nx < 0 || nx >= cw) continue;
                        float d = sqrtf((float)(dx * dx + dy * dy));
                        float w = !small_cell ? ((d <= 1.05f) ? 1.0f : (d < 1.65f ? (1.65f - d) / 0.60f : 0.0f))
                                              : ((d <= 1.05f) ? 0.78f : (d < 1.48f ? 0.30f : 0.0f));
                        if (w <= 0.0f) continue;
                        float v = mask_m[ny * cw + nx] * w;
                        if (v > best) best = v;
                    }
                }
                rim_m[ly * cw + lx] = best;
            }
        }
        for (int ly = 0; ly < ch; ++ly) {
            for (int lx = 0; lx < cw; ++lx) {
                float acc = 0.0f;
                for (int k = -blur_rad; k <= blur_rad; ++k) {
                    int nx = lx + k;
                    if (nx >= 0 && nx < cw) acc += mask_m[ly * cw + nx] * kern[k + blur_rad];
                }
                tmp[ly * cw + lx] = acc;
            }
        }
        for (int ly = 0; ly < ch; ++ly) {
            for (int lx = 0; lx < cw; ++lx) {
                float acc = 0.0f;
                for (int k = -blur_rad; k <= blur_rad; ++k) {
                    int ny = ly + k;
                    if (ny >= 0 && ny < ch) acc += tmp[ny * cw + lx] * kern[k + blur_rad];
                }
                sh_blur[ly * cw + lx] = acc;
            }
        }

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = cw;
        bmi.bmiHeader.biHeight = -ch;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void *nbits = NULL;
        HDC mdc = CreateCompatibleDC(sdc);
        HBITMAP nhbm = CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0);
        if (!mdc || !nhbm || !nbits) {
            if (nhbm) DeleteObject(nhbm);
            if (mdc) DeleteDC(mdc);
            continue;
        }
        SelectObject(mdc, nhbm);
        uint32_t *dst_px = (uint32_t *)nbits;
        const ZpCbEmblemStyle *st = &k_zp_cb_palette[c];
        for (int ly = 0; ly < ch; ++ly) {
            for (int lx = 0; lx < cw; ++lx) {
                int idx = ly * cw + lx;
                float dx = (float)lx - cx;
                float dy = (float)ly - cy;
                float r  = sqrtf(dx * dx + dy * dy);
                float edge = (r <= r_in) ? 1.0f : (r >= r_out ? 0.0f : (r_out - r) / (r_out - r_in));
                float a_sh   = zp_cb_clamp_01(sh_blur[idx] * st->sh_a * 1.45f * edge);
                float a_outl = zp_cb_clamp_01(rim_m[idx] * st->outline_a);
                float a_core = zp_cb_clamp_01(mask_m[idx]);
                float om_outl = 1.0f - a_outl;
                float a1      = a_outl + a_sh * om_outl;
                float k_sh    = a_sh * om_outl;
                float om_core = 1.0f - a_core;
                float a_final = a_core + a1 * om_core;
                if (a_final < 0.004f) {
                    dst_px[idx] = 0x00000000u;
                } else {
                    float r_pre = ((float)st->core_r * a_core + (float)st->sh_r * k_sh * om_core);
                    float g_pre = ((float)st->core_g * a_core + (float)st->sh_g * k_sh * om_core);
                    float b_pre = ((float)st->core_b * a_core + (float)st->sh_b * k_sh * om_core);
                    dst_px[idx] = ((uint32_t)zp_cb_clamp_u8(a_final * 255.0f) << 24) |
                                  ((uint32_t)zp_cb_clamp_u8(r_pre) << 16) |
                                  ((uint32_t)zp_cb_clamp_u8(g_pre) <<  8) |
                                  ((uint32_t)zp_cb_clamp_u8(b_pre));
                }
            }
        }
        g_cb_symbol_imgs[c].hbm = nhbm;
        g_cb_symbol_imgs[c].hdc_mem = mdc;
        g_cb_symbol_imgs[c].bits = nbits;
        g_cb_symbol_imgs[c].width = cw;
        g_cb_symbol_imgs[c].height = ch;
        g_cb_symbol_imgs[c].orig_width = cw;
        g_cb_symbol_imgs[c].orig_height = ch;
        g_cb_symbol_imgs[c].is_opaque = false;
        g_has_cb_symbol_imgs[c] = true;
    }
    if (sdc) ReleaseDC(NULL, sdc);
    image_free(&raw_sym);
}

static CanvasImage g_ball_shadow_img;
static bool        g_has_ball_shadow_img = false;
static CanvasImage g_ball_3d_fallback_imgs[MAX_PREVIEW_BALL_COLORS];
static bool        g_has_ball_3d_fallback_imgs[MAX_PREVIEW_BALL_COLORS] = { false };

void free_3d_rolling_ball_cache(void) {
    if (g_has_ball_shadow_img) {
        image_free(&g_ball_shadow_img);
        g_has_ball_shadow_img = false;
    }
    for (int i = 0; i < MAX_PREVIEW_BALL_COLORS; ++i) {
        if (g_has_ball_3d_fallback_imgs[i]) {
            image_free(&g_ball_3d_fallback_imgs[i]);
            g_has_ball_3d_fallback_imgs[i] = false;
        }
    }
}

const CanvasImage *get_3d_ball_shadow_img(void) {
    if (g_has_ball_shadow_img && g_ball_shadow_img.bits && g_ball_shadow_img.hbm) {
        return &g_ball_shadow_img;
    }

    if (g_use_zuma_assets) {
        static const char *const k_sub[3] = { "imagescustomres", "images", "cached_images" };
        char roots[6][MAX_PATH];
        int nr = zp_get_zuma_search_roots(roots, 6);
        static const char *exts[4] = { ".gif", ".png", ".jpg", ".webp" };
        for (int r = 0; r < nr && !g_has_ball_shadow_img; ++r) {
            for (int s = 0; s < 3 && !g_has_ball_shadow_img; ++s) {
                char dir[MAX_PATH];
                snprintf(dir, sizeof(dir), "%s/%s", roots[r], k_sub[s]);
                if (!zp_dir_exists(dir)) continue;
                for (int e = 0; e < 4 && !g_has_ball_shadow_img; ++e) {
                    char pbuf[MAX_PATH];
                    snprintf(pbuf, sizeof(pbuf), "%s/_ballalpha%s", dir, exts[e]);
                    if (!zp_file_exists_plain(pbuf)) continue;
                    CanvasImage alpha_img;
                    memset(&alpha_img, 0, sizeof(alpha_img));
                    if (image_load_from_file(pbuf, &alpha_img) && alpha_img.bits && alpha_img.width > 0 && alpha_img.height > 0) {
                        int sw = alpha_img.width;
                        int sh = alpha_img.height;
                        BITMAPINFO bmi;
                        memset(&bmi, 0, sizeof(bmi));
                        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth = sw;
                        bmi.bmiHeader.biHeight = -sh;
                        bmi.bmiHeader.biPlanes = 1;
                        bmi.bmiHeader.biBitCount = 32;
                        bmi.bmiHeader.biCompression = BI_RGB;
                        void *nbits = NULL;
                        HDC sdc = GetDC(NULL);
                        HDC mdc = CreateCompatibleDC(sdc);
                        HBITMAP nhbm = mdc ? CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0) : NULL;
                        if (mdc && nhbm && nbits) {
                            SelectObject(mdc, nhbm);
                            const uint32_t *src = (const uint32_t *)alpha_img.bits;
                            uint32_t *dst = (uint32_t *)nbits;
                            int total = sw * sh;
                            for (int idx = 0; idx < total; ++idx) {
                                uint32_t px = src[idx];
                                uint32_t luma = ((px >> 16) & 0xFFu);
                                uint32_t a = (luma * 96u + 127u) / 255u;
                                dst[idx] = (a << 24); /* Black premul PBGRA (R=G=B=0) */
                            }
                            memset(&g_ball_shadow_img, 0, sizeof(g_ball_shadow_img));
                            g_ball_shadow_img.hbm = nhbm;
                            g_ball_shadow_img.hdc_mem = mdc;
                            g_ball_shadow_img.bits = nbits;
                            g_ball_shadow_img.width = sw;
                            g_ball_shadow_img.height = sh;
                            g_ball_shadow_img.orig_width = sw;
                            g_ball_shadow_img.orig_height = sh;
                            g_has_ball_shadow_img = true;
                        } else {
                            if (nhbm) DeleteObject(nhbm);
                            if (mdc) DeleteDC(mdc);
                        }
                        if (sdc) ReleaseDC(NULL, sdc);
                        image_free(&alpha_img);
                    }
                }
            }
        }
    }

    if (!g_has_ball_shadow_img) {
        /* Procedural 32x32 IMAGE_BALL_SHADOW silhouette (alpha 0x60 = 96 matching Zuma.exe) */
        const int sw = 32, sh = 32;
        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = sw;
        bmi.bmiHeader.biHeight = -sh;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void *nbits = NULL;
        HDC sdc = GetDC(NULL);
        HDC mdc = CreateCompatibleDC(sdc);
        HBITMAP nhbm = mdc ? CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0) : NULL;
        if (mdc && nhbm && nbits) {
            SelectObject(mdc, nhbm);
            uint32_t *dst = (uint32_t *)nbits;
            float cx = 15.5f, cy = 15.5f;
            float rad = 15.2f;
            for (int y = 0; y < sh; ++y) {
                for (int x = 0; x < sw; ++x) {
                    float dx = ((float)x - cx) / rad;
                    float dy = ((float)y - cy) / rad;
                    float dist = sqrtf(dx * dx + dy * dy);
                    float edge = (dist >= 1.0f) ? 0.0f : (dist <= 0.80f ? 1.0f : (1.0f - dist) / 0.20f);
                    uint32_t a = zp_cb_clamp_u8(edge * 96.0f);
                    dst[y * sw + x] = (a << 24);
                }
            }
            memset(&g_ball_shadow_img, 0, sizeof(g_ball_shadow_img));
            g_ball_shadow_img.hbm = nhbm;
            g_ball_shadow_img.hdc_mem = mdc;
            g_ball_shadow_img.bits = nbits;
            g_ball_shadow_img.width = sw;
            g_ball_shadow_img.height = sh;
            g_ball_shadow_img.orig_width = sw;
            g_ball_shadow_img.orig_height = sh;
            g_has_ball_shadow_img = true;
        } else {
            if (nhbm) DeleteObject(nhbm);
            if (mdc) DeleteDC(mdc);
        }
        if (sdc) ReleaseDC(NULL, sdc);
    }

    return g_has_ball_shadow_img ? &g_ball_shadow_img : NULL;
}

const CanvasImage *get_3d_rolling_ball_strip(int color_idx, int *out_rows) {
    if (out_rows) *out_rows = 1;
    if (color_idx < 0 || color_idx >= g_preview_ball_color_count || color_idx >= MAX_PREVIEW_BALL_COLORS) {
        return NULL;
    }
    if (!g_has_ball_imgs[color_idx] || !g_ball_imgs[color_idx].bits ||
        g_ball_imgs[color_idx].width <= 0 || g_ball_imgs[color_idx].height <= 0) {
        return NULL;
    }

    const CanvasImage *src_img = &g_ball_imgs[color_idx];
    int native_rows = (g_ball_rows[color_idx] > 1)
        ? g_ball_rows[color_idx]
        : ((src_img->height > src_img->width && src_img->width > 0) ? (src_img->height / src_img->width) : 1);
    if (native_rows > 1) {
        if (out_rows) *out_rows = native_rows;
        return src_img;
    }

    if (g_has_ball_3d_fallback_imgs[color_idx] && g_ball_3d_fallback_imgs[color_idx].bits) {
        if (out_rows) *out_rows = 50;
        return &g_ball_3d_fallback_imgs[color_idx];
    }

    /* Synthesize a 50-row rolling sphere strip for standalone single-frame fallback PNGs */
    const int n_rows = 50;
    int bw = src_img->width;
    int bh = src_img->height;
    int strip_h = bh * n_rows;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bw;
    bmi.bmiHeader.biHeight = -strip_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *nbits = NULL;
    HDC sdc = GetDC(NULL);
    HDC mdc = CreateCompatibleDC(sdc);
    HBITMAP nhbm = mdc ? CreateDIBSection(mdc, &bmi, DIB_RGB_COLORS, &nbits, NULL, 0) : NULL;
    if (!mdc || !nhbm || !nbits) {
        if (nhbm) DeleteObject(nhbm);
        if (mdc) DeleteDC(mdc);
        if (sdc) ReleaseDC(NULL, sdc);
        return src_img;
    }
    SelectObject(mdc, nhbm);

    const uint32_t *src_px = (const uint32_t *)src_img->bits;
    uint32_t *dst_px = (uint32_t *)nbits;
    float cx = (float)(bw - 1) * 0.5f;
    float cy = (float)(bh - 1) * 0.5f;
    float rad = ((float)((bw < bh) ? bw : bh)) * 0.47f;
    if (rad < 2.0f) rad = 2.0f;

    for (int r_idx = 0; r_idx < n_rows; ++r_idx) {
        float roll_ang = (float)r_idx * (2.0f * 3.14159265f / (float)n_rows);
        float cr = cosf(roll_ang);
        float sr = sinf(roll_ang);
        uint32_t *row_dst = dst_px + (size_t)r_idx * (size_t)bh * (size_t)bw;

        for (int y = 0; y < bh; ++y) {
            float ny = ((float)y - cy) / rad;
            for (int x = 0; x < bw; ++x) {
                uint32_t spx = src_px[y * bw + x];
                uint32_t a = (spx >> 24) & 0xFFu;
                if (a == 0u) {
                    row_dst[y * bw + x] = 0u;
                    continue;
                }
                float nx = ((float)x - cx) / rad;
                float r2 = nx * nx + ny * ny;
                if (r2 >= 1.0f) {
                    row_dst[y * bw + x] = spx;
                    continue;
                }

                float nz = sqrtf(1.0f - r2);
                /* Rotate surface normal around X-axis so surface texture rolls toward +Y (path tangent) */
                float ry = ny * cr - nz * sr;
                float rz = ny * sr + nz * cr;
                float lat = atan2f(ry, rz);
                float lon = atan2f(nx, hypotf(ry, rz));
                float swirl = 0.60f * sinf(3.0f * lat + 1.5f * sinf(2.0f * lon))
                            + 0.40f * cosf(4.0f * lat - 1.5f * lon + 0.7f * (float)color_idx);
                float mod = 1.0f + 0.14f * swirl;

                /* Un-premultiply, apply rolling band modulation, re-premultiply (preserves source PNG lighting) */
                float inv_a = 255.0f / (float)a;
                float pr = ((float)((spx >> 16) & 0xFFu)) * inv_a * mod;
                float pg = ((float)((spx >>  8) & 0xFFu)) * inv_a * mod;
                float pb = ((float)( spx        & 0xFFu)) * inv_a * mod;

                float af = (float)a / 255.0f;
                uint32_t or_u = zp_cb_clamp_u8(zp_cb_clamp_01(pr / 255.0f) * 255.0f * af);
                uint32_t og_u = zp_cb_clamp_u8(zp_cb_clamp_01(pg / 255.0f) * 255.0f * af);
                uint32_t ob_u = zp_cb_clamp_u8(zp_cb_clamp_01(pb / 255.0f) * 255.0f * af);
                row_dst[y * bw + x] = (a << 24) | (or_u << 16) | (og_u << 8) | ob_u;
            }
        }
    }

    if (sdc) ReleaseDC(NULL, sdc);
    memset(&g_ball_3d_fallback_imgs[color_idx], 0, sizeof(CanvasImage));
    g_ball_3d_fallback_imgs[color_idx].hbm = nhbm;
    g_ball_3d_fallback_imgs[color_idx].hdc_mem = mdc;
    g_ball_3d_fallback_imgs[color_idx].bits = nbits;
    g_ball_3d_fallback_imgs[color_idx].width = bw;
    g_ball_3d_fallback_imgs[color_idx].height = strip_h;
    g_ball_3d_fallback_imgs[color_idx].orig_width = bw;
    g_ball_3d_fallback_imgs[color_idx].orig_height = strip_h;
    g_has_ball_3d_fallback_imgs[color_idx] = true;
    if (out_rows) *out_rows = n_rows;
    return &g_ball_3d_fallback_imgs[color_idx];
}

bool zupather_is_custom_asset_path(const char *path) {
    if (!path || !path[0]) return false;
    if (strchr(path, '/') || strchr(path, '\\') || strchr(path, '@')) return true;
    if (path[0] == '.' && (path[1] == '.' || path[1] == '/' || path[1] == '\\')) return true;
    return false;
}

static void zp_norm_cmp_path(const char *src, char *dst, size_t cap) {
    if (!src || !dst || cap == 0) return;
    size_t d = 0;
    bool prev_slash = false;
    for (size_t i = 0; src[i] != '\0' && d + 1 < cap; ++i) {
        char c = (src[i] == '\\') ? '/' : src[i];
        if (c == '/') {
            if (prev_slash) continue;
            prev_slash = true;
        } else {
            prev_slash = false;
        }
        dst[d++] = c;
    }
    dst[d] = '\0';
}

bool zupather_paths_equal(const char *a, const char *b) {
    if (!a || !a[0] || !b || !b[0]) return false;
    char na[MAX_PATH * 2], nb[MAX_PATH * 2];
    zp_norm_cmp_path(a, na, sizeof(na));
    zp_norm_cmp_path(b, nb, sizeof(nb));
#if defined(_WIN32) || defined(__APPLE__)
    if (_stricmp(na, nb) == 0) return true;
#else
    if (strcmp(na, nb) == 0) return true;
#endif
#if !defined(_WIN32)
    struct stat sa, sb;
    if (stat(na, &sa) == 0 && stat(nb, &sb) == 0 &&
        sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino && sa.st_ino != 0) {
        return true;
    }
#endif
    return false;
}

static void zp_norm_slashes_copy(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    while (src[i] && i + 1 < cap) {
        dst[i] = (src[i] == '\\') ? '/' : src[i];
        i++;
    }
    dst[i] = '\0';
}

static const char *zp_strip_drive_and_slashes(const char *s) {
    if (!s) return "";
    if (((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) && s[1] == ':') s += 2;
    while (*s == '/') s++;
    return s;
}

static bool zp_has_known_zuma_root_prefix(const char *s) {
    return (_strnicmp(s, "levels/", 7) == 0 ||
            _strnicmp(s, "images/", 7) == 0 ||
            _strnicmp(s, "imagescustomres/", 16) == 0 ||
            _strnicmp(s, "transitions/", 12) == 0 ||
            _strnicmp(s, "music/", 6) == 0 ||
            _strnicmp(s, "sounds/", 7) == 0);
}

static bool zp_canonicalize_rel_posix(const char *in_path, char *out, size_t cap, bool trailing_slash) {
    if (!out || cap == 0) return false;
    out[0] = '\0';
    if (!in_path || !in_path[0]) return false;

    char work[512];
    zp_norm_slashes_copy(in_path, work, sizeof(work));
    const char *p = zp_strip_drive_and_slashes(work);
    char work2[512];
    snprintf(work2, sizeof(work2), "%s", p);

    char *segs[64];
    int top = 0;
    char *cur = work2;
    while (*cur) {
        while (*cur == '/') cur++;
        if (!*cur) break;
        char *slash = strchr(cur, '/');
        if (slash) *slash = '\0';

        if (strcmp(cur, ".") == 0 || cur[0] == '\0') {
        } else if (strcmp(cur, "..") == 0) {
            if (top > 0) top--;
        } else if (top == 0 && strlen(cur) >= 2 && isalpha((unsigned char)cur[0]) && cur[1] == ':') {
        } else if (top < 64) {
            segs[top++] = cur;
        }
        if (!slash) break;
        cur = slash + 1;
    }
    if (top == 0) return false;

    size_t pos = 0;
    for (int i = 0; i < top; ++i) {
        size_t sl = strlen(segs[i]);
        if (i > 0) {
            if (pos + 1 >= cap) return false;
            out[pos++] = '/';
        }
        if (pos + sl >= cap) return false;
        memcpy(out + pos, segs[i], sl);
        pos += sl;
    }
    if (trailing_slash) {
        if (pos + 1 >= cap) return false;
        out[pos++] = '/';
    }
    out[pos] = '\0';
    return pos > 0;
}

static bool zp_probe_file_stem(
    const char *zuma_root,
    const char *rel_stem,
    bool prefer_underscore,
    const char *const *exts,
    int ext_count,
    char *out_abs,
    size_t out_sz
) {
    if (!zuma_root || !zuma_root[0] || !rel_stem || !rel_stem[0] || !out_abs || out_sz == 0) return false;

    char rel_dir[256] = {0}, base_name[128] = {0};
    zp_split_rel_dir_base(rel_stem, rel_dir, sizeof(rel_dir), base_name, sizeof(base_name));
    if (!base_name[0]) return false;

    const char *prefixes[2];
    if (prefer_underscore) { prefixes[0] = "_"; prefixes[1] = ""; }
    else                   { prefixes[0] = "";  prefixes[1] = "_"; }

    char cand[MAX_PATH];
    for (int p = 0; p < 2; ++p) {
        if (exts) {
            for (int e = 0; e < ext_count; ++e) {
                snprintf(cand, sizeof(cand), "%s/%s%s%s.%s", zuma_root, rel_dir, prefixes[p], base_name, exts[e]);
                DWORD attr = GetFileAttributesA(cand);
                if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    snprintf(out_abs, out_sz, "%s", cand);
                    return true;
                }
            }
        }
        snprintf(cand, sizeof(cand), "%s/%s%s%s", zuma_root, rel_dir, prefixes[p], base_name);
        DWORD attr = GetFileAttributesA(cand);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            snprintf(out_abs, out_sz, "%s", cand);
            return true;
        }
    }
    return false;
}

bool zupather_resolve_zuma_custom_path(
    const char *zuma_levels_dir,
    const char *base_dir_or_id,
    const char *raw_path,
    bool prefer_underscore,
    const char *const *exts,
    int ext_count,
    char *out_abs,
    size_t out_sz
) {
    if (out_abs && out_sz > 0) out_abs[0] = '\0';
    if (!zuma_levels_dir || !zuma_levels_dir[0] || !raw_path || !raw_path[0]) return false;

    /* Compute Zuma root as parent directory of zuma_levels_dir */
    char zuma_root[MAX_PATH];
    zp_norm_slashes_copy(zuma_levels_dir, zuma_root, sizeof(zuma_root));
    size_t zlen = strlen(zuma_root);
    while (zlen > 0 && zuma_root[zlen - 1] == '/') zuma_root[--zlen] = '\0';
    char *last_sl = strrchr(zuma_root, '/');
    if (last_sl) *last_sl = '\0';

    char norm_raw[256];
    zp_norm_slashes_copy(raw_path, norm_raw, sizeof(norm_raw));

    /* 1. Root-anchored (/..., @/..., or X:...) */
    if (norm_raw[0] == '/' || (norm_raw[0] == '@' && norm_raw[1] == '/') ||
        (isalpha((unsigned char)norm_raw[0]) && norm_raw[1] == ':')) {
        const char *sub = (norm_raw[0] == '/') ? (norm_raw + 1)
                        : ((norm_raw[0] == '@') ? (norm_raw + 2) : (norm_raw + 2));
        char rel[512];
        if (zp_canonicalize_rel_posix(sub, rel, sizeof(rel), false)) {
            if (zp_probe_file_stem(zuma_root, rel, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
        }
        return false;
    }

    /* Resolve active base directory under zuma_root (e.g. "levels/spiral/") */
    char base[512] = "levels/";
    if (base_dir_or_id && base_dir_or_id[0]) {
        char norm_base[256];
        zp_norm_slashes_copy(base_dir_or_id, norm_base, sizeof(norm_base));
        if (norm_base[0] == '/') {
            zp_canonicalize_rel_posix(norm_base + 1, base, sizeof(base), true);
        } else if (norm_base[0] == '@' && norm_base[1] == '/') {
            zp_canonicalize_rel_posix(norm_base + 2, base, sizeof(base), true);
        } else if (zp_has_known_zuma_root_prefix(norm_base)) {
            zp_canonicalize_rel_posix(norm_base, base, sizeof(base), true);
        } else {
            char jlev[320], c_lev[512] = {0}, c_root[512] = {0};
            snprintf(jlev, sizeof(jlev), "levels/%s", norm_base);
            zp_canonicalize_rel_posix(jlev, c_lev, sizeof(c_lev), true);
            zp_canonicalize_rel_posix(norm_base, c_root, sizeof(c_root), true);
            char chk[MAX_PATH];
            snprintf(chk, sizeof(chk), "%s/%s", zuma_root, c_lev);
            DWORD attr = GetFileAttributesA(chk);
            if (c_lev[0] && (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))) {
                snprintf(base, sizeof(base), "%s", c_lev);
            } else if (c_root[0]) {
                snprintf(chk, sizeof(chk), "%s/%s", zuma_root, c_root);
                attr = GetFileAttributesA(chk);
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    snprintf(base, sizeof(base), "%s", c_root);
                } else if (c_lev[0]) {
                    snprintf(base, sizeof(base), "%s", c_lev);
                }
            }
        }
    }

    /* 2. Explicit relative traversal (./ or ../) */
    if (_strnicmp(norm_raw, "./", 2) == 0 || _strnicmp(norm_raw, "../", 3) == 0 ||
        strcmp(norm_raw, ".") == 0 || strcmp(norm_raw, "..") == 0) {
        char joined[768], rel[512];
        snprintf(joined, sizeof(joined), "%s%s", base, norm_raw);
        if (zp_canonicalize_rel_posix(joined, rel, sizeof(rel), false)) {
            if (zp_probe_file_stem(zuma_root, rel, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
        }
        return false;
    }

    /* 3. Known root game asset directory prefixes */
    if (zp_has_known_zuma_root_prefix(norm_raw)) {
        char rel[512];
        if (zp_canonicalize_rel_posix(norm_raw, rel, sizeof(rel), false)) {
            if (zp_probe_file_stem(zuma_root, rel, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
        }
        return false;
    }

    /* 4. Bare filename without slash: probe inside base */
    if (!strchr(norm_raw, '/')) {
        char joined[768], rel[512];
        snprintf(joined, sizeof(joined), "%s%s", base, norm_raw);
        if (zp_canonicalize_rel_posix(joined, rel, sizeof(rel), false)) {
            if (zp_probe_file_stem(zuma_root, rel, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
        }
        return false;
    }

    /* 5. Subpath with '/': probe base-relative first, then root-relative */
    char joined[768], cand_rel[512] = {0}, cand_root[512] = {0};
    snprintf(joined, sizeof(joined), "%s%s", base, norm_raw);
    zp_canonicalize_rel_posix(joined, cand_rel, sizeof(cand_rel), false);
    zp_canonicalize_rel_posix(norm_raw, cand_root, sizeof(cand_root), false);
    if (cand_rel[0] && zp_probe_file_stem(zuma_root, cand_rel, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
    if (cand_root[0] && zp_probe_file_stem(zuma_root, cand_root, prefer_underscore, exts, ext_count, out_abs, out_sz)) return true;
    return false;
}

static bool zp_parse_bool_ev(const char *s, uint8_t *out) {
    if (!s || !out) return false;
    char tmp[16];
    zp_trim_copy(s, tmp, sizeof(tmp));
    if (!tmp[0]) return false;
    if (_stricmp(tmp, "true") == 0 || _stricmp(tmp, "1") == 0 || _stricmp(tmp, "yes") == 0 || _stricmp(tmp, "on") == 0) {
        *out = 1;
        return true;
    }
    if (_stricmp(tmp, "false") == 0 || _stricmp(tmp, "0") == 0 || _stricmp(tmp, "no") == 0 || _stricmp(tmp, "off") == 0) {
        *out = 0;
        return true;
    }
    return false;
}

static bool zp_extract_attr_loose(const char *tag, const char *attr_name, char *out, size_t cap) {
    if (!tag || !attr_name || !out || cap == 0) return false;
    out[0] = '\0';
    size_t nlen = strlen(attr_name);
    const char *p = tag;
    while (*p) {
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '/') {
            if (*p == '>') return false;
            p++;
        }
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p || *p == '>' || (*p == '/' && p[1] == '>')) return false;
        if (_strnicmp(p, attr_name, nlen) == 0 && (p[nlen] == '=' || p[nlen] == ' ' || p[nlen] == '\t')) {
            const char *eq = p + nlen;
            while (*eq == ' ' || *eq == '\t') eq++;
            if (*eq == '=') {
                eq++;
                while (*eq == ' ' || *eq == '\t') eq++;
                char quote = (*eq == '"' || *eq == '\'') ? *eq++ : 0;
                size_t k = 0;
                if (quote) {
                    while (*eq && *eq != quote && k + 1 < cap) out[k++] = *eq++;
                } else {
                    while (*eq && *eq != ' ' && *eq != '\t' && *eq != '\r' && *eq != '\n' && *eq != '>' && *eq != '/' && k + 1 < cap) out[k++] = *eq++;
                }
                out[k] = '\0';
                return true;
            }
        }
        p++;
    }
    return false;
}

static void zp_parse_frog_pair_ev(const char *val, int32_t *ox, int32_t *oy, uint32_t *oflags) {
    if (!val || !ox || !oy || !oflags) return;
    const char *comma = strchr(val, ',');
    if (comma) {
        *ox = (int32_t)atoi(val);
        *oy = (int32_t)atoi(comma + 1);
        *oflags |= (EVF_X | EVF_Y);
    }
}

void zupather_apply_generic_kv_to_variant(LevelVariantDef *v, const char *name, const char *val, int idx_hint) {
    if (!v || !name || !name[0] || !val) return;
    if (_stricmp(name, "dispname") == 0 || _stricmp(name, "leveldispname") == 0) {
        zp_trim_copy(val, v->leveldispname, sizeof(v->leveldispname));
        v->ov_flags |= EVF_DISPNAME;
    } else if (_stricmp(name, "image") == 0) {
        zp_trim_copy(val, v->image, sizeof(v->image));
        v->ov_flags |= EVF_IMAGE;
    } else if (_stricmp(name, "dir") == 0) {
        zp_trim_copy(val, v->dir, sizeof(v->dir));
        v->ov_flags |= EVF_DIR;
    } else if (_stricmp(name, "frog") == 0) {
        zp_parse_frog_pair_ev(val, &v->gx, &v->gy, &v->ov_flags);
    } else if (_stricmp(name, "gx") == 0) {
        v->gx = (int32_t)atoi(val);
        v->ov_flags |= EVF_X;
    } else if (_stricmp(name, "gy") == 0) {
        v->gy = (int32_t)atoi(val);
        v->ov_flags |= EVF_Y;
    } else if (_stricmp(name, "bgcolor") == 0) {
        zp_trim_copy(val, v->bgcolor_str, sizeof(v->bgcolor_str));
        v->ov_flags |= EVF_BGCOLOR;
    } else if (_stricmp(name, "curvecolor") == 0) {
        zp_trim_copy(val, v->curvecolor_str, sizeof(v->curvecolor_str));
        v->ov_flags |= EVF_CURVECOLOR;
    } else if (_stricmp(name, "firespeed") == 0) {
        v->firespeed = (float)atof(val);
        v->ov_flags |= EVF_FIRESPEED;
    } else if (_stricmp(name, "reloaddelay") == 0) {
        v->reloaddelay = (int32_t)atoi(val);
        v->ov_flags |= EVF_RELOADDELAY;
    } else if (_stricmp(name, "difficulty") == 0) {
        v->difficulty = (int32_t)atoi(val);
        v->ov_flags |= EVF_DIFFICULTY;
    } else if (_stricmp(name, "huerot") == 0) {
        v->huerot = (int32_t)atoi(val);
        v->ov_flags |= EVF_HUEROT;
    } else if (_stricmp(name, "treasurefreq") == 0) {
        v->treasurefreq = (int32_t)atoi(val);
        v->ov_flags |= EVF_TREASUREFRQ;
    } else if (_stricmp(name, "partime") == 0) {
        v->partime = (int32_t)atoi(val);
        v->ov_flags |= EVF_PARTIME;
    } else if (_stricmp(name, "space") == 0) {
        if (zp_parse_bool_ev(val, &v->space)) v->ov_flags |= EVF_SPACE;
    } else if (_stricmp(name, "drawcurve") == 0) {
        if (zp_parse_bool_ev(val, &v->drawcurve)) v->ov_flags |= EVF_DRAWCURVE;
    } else if (_stricmp(name, "drawtunnels") == 0) {
        if (zp_parse_bool_ev(val, &v->drawtunnels)) v->ov_flags |= EVF_DRAWTUNNELS;
    } else if (_stricmp(name, "destroyall") == 0) {
        if (zp_parse_bool_ev(val, &v->destroyall)) v->ov_flags |= EVF_DESTROYALL;
    } else if (_strnicmp(name, "skullrot", 8) == 0) {
        int32_t rot = (int32_t)atoi(val);
        int ci = (name[8] == '\0') ? idx_hint : atoi(name + 8);
        if (ci >= 1 && ci <= ZP_MAX_VAR_CURVES) {
            v->skullrot[ci - 1] = rot;
            v->has_skullrot[ci - 1] = 1;
            v->ov_flags |= EVF_SKULLROT;
        } else if (name[8] == '\0') {
            for (int i = 0; i < ZP_MAX_VAR_CURVES; ++i) {
                v->skullrot[i] = rot;
                v->has_skullrot[i] = 1;
            }
            v->ov_flags |= EVF_SKULLROT;
        }
    } else if (_strnicmp(name, "curve", 5) == 0) {
        int ci = (name[5] == '\0') ? ((idx_hint >= 1 && idx_hint <= ZP_MAX_VAR_CURVES) ? idx_hint : 1) : atoi(name + 5);
        if (ci >= 1 && ci <= ZP_MAX_VAR_CURVES) {
            zp_trim_copy(val, v->curves[ci - 1], sizeof(v->curves[0]));
            v->ov_flags |= EVF_CURVE;
        }
    }
}

void zupather_parse_variant_tag_shorthands(LevelVariantDef *v, const char *tag_text) {
    if (!v || !tag_text) return;
    static const char *const k_shorthands[] = {
        "leveldispname", "dir", "frog", "gx", "gy",
        "curve", "curve2", "curve3", "curve4", "curve5",
        "curve6", "curve7", "curve8", "curve9", "curve10",
        "curve11", "curve12", "curve13", "curve14", "curve15", "curve16",
        "skullrot", "skullrot1", "skullrot2", "skullrot3", "skullrot4", "skullrot5",
        "skullrot6", "skullrot7", "skullrot8", "skullrot9", "skullrot10",
        "drawcurve", "drawtunnels", "destroyall",
        "curvecolor", "bgcolor", "firespeed", "reloaddelay",
        "difficulty", "huerot", "treasurefreq", "partime", "space"
    };
    char tmp[128];
    for (size_t i = 0; i < sizeof(k_shorthands) / sizeof(k_shorthands[0]); ++i) {
        if (zp_extract_attr_loose(tag_text, k_shorthands[i], tmp, sizeof(tmp)) && tmp[0]) {
            zupather_apply_generic_kv_to_variant(v, k_shorthands[i], tmp, 0);
        }
    }
}

void zupather_add_extravar_rule(const LevelExtraVarRule *r) {
    if (!r || g_extravar_rule_count >= MAX_EXTRAVAR_RULES) return;
    g_extravar_rules[g_extravar_rule_count++] = *r;
    if (r->when_expr[0]) zupather_register_variants_from_when(r->when_expr);
}

static void zp_apply_generic_to_resolved(ZpResolvedVariant *ov, const char *name, const char *val, int idx_hint) {
    if (!ov || !name || !name[0] || !val) return;
    if (_stricmp(name, "dispname") == 0 || _stricmp(name, "leveldispname") == 0) {
        zp_trim_copy(val, ov->dispname, sizeof(ov->dispname));
        ov->flags |= EVF_DISPNAME;
    } else if (_stricmp(name, "image") == 0) {
        zp_trim_copy(val, ov->image, sizeof(ov->image));
        ov->flags |= EVF_IMAGE;
    } else if (_stricmp(name, "dir") == 0) {
        zp_trim_copy(val, ov->dir, sizeof(ov->dir));
        ov->flags |= EVF_DIR;
    } else if (_stricmp(name, "frog") == 0) {
        zp_parse_frog_pair_ev(val, &ov->gx, &ov->gy, &ov->flags);
    } else if (_stricmp(name, "gx") == 0) {
        ov->gx = (int32_t)atoi(val);
        ov->flags |= EVF_X;
    } else if (_stricmp(name, "gy") == 0) {
        ov->gy = (int32_t)atoi(val);
        ov->flags |= EVF_Y;
    } else if (_stricmp(name, "bgcolor") == 0) {
        zp_trim_copy(val, ov->bgcolor_str, sizeof(ov->bgcolor_str));
        ov->flags |= EVF_BGCOLOR;
    } else if (_stricmp(name, "curvecolor") == 0) {
        zp_trim_copy(val, ov->curvecolor_str, sizeof(ov->curvecolor_str));
        ov->flags |= EVF_CURVECOLOR;
    } else if (_stricmp(name, "firespeed") == 0) {
        ov->firespeed = (float)atof(val);
        ov->flags |= EVF_FIRESPEED;
    } else if (_stricmp(name, "reloaddelay") == 0) {
        ov->reloaddelay = (int32_t)atoi(val);
        ov->flags |= EVF_RELOADDELAY;
    } else if (_stricmp(name, "difficulty") == 0) {
        ov->difficulty = (int32_t)atoi(val);
        ov->flags |= EVF_DIFFICULTY;
    } else if (_stricmp(name, "huerot") == 0) {
        ov->huerot = (int32_t)atoi(val);
        ov->flags |= EVF_HUEROT;
    } else if (_stricmp(name, "treasurefreq") == 0) {
        ov->treasurefreq = (int32_t)atoi(val);
        ov->flags |= EVF_TREASUREFRQ;
    } else if (_stricmp(name, "partime") == 0) {
        ov->partime = (int32_t)atoi(val);
        ov->flags |= EVF_PARTIME;
    } else if (_stricmp(name, "space") == 0) {
        if (zp_parse_bool_ev(val, &ov->space)) ov->flags |= EVF_SPACE;
    } else if (_stricmp(name, "drawcurve") == 0) {
        if (zp_parse_bool_ev(val, &ov->drawcurve)) ov->flags |= EVF_DRAWCURVE;
    } else if (_stricmp(name, "drawtunnels") == 0) {
        if (zp_parse_bool_ev(val, &ov->drawtunnels)) ov->flags |= EVF_DRAWTUNNELS;
    } else if (_stricmp(name, "destroyall") == 0) {
        if (zp_parse_bool_ev(val, &ov->destroyall)) ov->flags |= EVF_DESTROYALL;
    } else if (_strnicmp(name, "skullrot", 8) == 0) {
        int32_t rot = (int32_t)atoi(val);
        int ci = (name[8] == '\0') ? idx_hint : atoi(name + 8);
        if (ci >= 1 && ci <= ZP_MAX_VAR_CURVES) {
            ov->skullrot[ci - 1] = rot;
            ov->has_skullrot[ci - 1] = 1;
            ov->flags |= EVF_SKULLROT;
        } else if (name[8] == '\0') {
            for (int i = 0; i < ZP_MAX_VAR_CURVES; ++i) {
                ov->skullrot[i] = rot;
                ov->has_skullrot[i] = 1;
            }
            ov->flags |= EVF_SKULLROT;
        }
    } else if (_strnicmp(name, "curve", 5) == 0) {
        int ci = (name[5] == '\0') ? ((idx_hint >= 1 && idx_hint <= ZP_MAX_VAR_CURVES) ? idx_hint : 1) : atoi(name + 5);
        if (ci >= 1 && ci <= ZP_MAX_VAR_CURVES) {
            zp_trim_copy(val, ov->curves[ci - 1], sizeof(ov->curves[0]));
            ov->flags |= EVF_CURVE;
        }
    }
}

void zupather_resolve_variant_overrides(const char *var_id, ZpResolvedVariant *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->gx = g_frog_gx;
    out->gy = g_frog_gy;
    if (g_canvas_title[0]) snprintf(out->dispname, sizeof(out->dispname), "%s", g_canvas_title);
    if (g_map_custom_dir[0]) snprintf(out->dir, sizeof(out->dir), "%s", g_map_custom_dir);
    out->space = g_map_is_space ? 1 : 0;
    if (g_dev_has_bgcolor && g_dev_bgcolor[0]) snprintf(out->bgcolor_str, sizeof(out->bgcolor_str), "%s", g_dev_bgcolor);
    if (g_dev_has_curvecolor && g_dev_curvecolor[0]) snprintf(out->curvecolor_str, sizeof(out->curvecolor_str), "%s", g_dev_curvecolor);
    if (g_dev_has_drawcurve) out->drawcurve = g_dev_drawcurve ? 1 : 0;
    if (g_dev_has_drawtunnels) out->drawtunnels = g_dev_drawtunnels ? 1 : 0;
    if (g_dev_has_destroyall) out->destroyall = g_dev_destroyall ? 1 : 0;

    if (!var_id || !var_id[0]) return;

    /* Layer 1: Conditional child rules (top-to-bottom; later rule wins) */
    for (int i = 0; i < g_extravar_rule_count; ++i) {
        const LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->when_expr[0] && !zupather_match_when(r->when_expr, var_id)) continue;
        switch (r->kind) {
            case EVR_FROG:
                if (r->flags & EVF_X) { out->gx = r->x; out->flags |= EVF_X; }
                if (r->flags & EVF_Y) { out->gy = r->y; out->flags |= EVF_Y; }
                break;
            case EVR_DISPNAME:
                if (r->flags & EVF_DISPNAME) { snprintf(out->dispname, sizeof(out->dispname), "%s", r->str_val); out->flags |= EVF_DISPNAME; }
                break;
            case EVR_IMAGE:
                if (r->flags & EVF_IMAGE) { snprintf(out->image, sizeof(out->image), "%s", r->str_val); out->flags |= EVF_IMAGE; }
                break;
            case EVR_DIR:
                if (r->flags & EVF_DIR) { snprintf(out->dir, sizeof(out->dir), "%s", r->str_val); out->flags |= EVF_DIR; }
                break;
            case EVR_CURVE: {
                int ci = (r->index >= 1 && r->index <= ZP_MAX_VAR_CURVES) ? r->index : 1;
                if ((r->flags & EVF_CURVE) && r->str_val[0]) {
                    snprintf(out->curves[ci - 1], sizeof(out->curves[0]), "%s", r->str_val);
                    out->flags |= EVF_CURVE;
                }
                if (r->flags & EVF_SKULLROT) {
                    out->skullrot[ci - 1] = r->skullrot;
                    out->has_skullrot[ci - 1] = 1;
                    out->flags |= EVF_SKULLROT;
                }
                break;
            }
            case EVR_SKULLROT:
                if (r->flags & EVF_SKULLROT) {
                    if (r->index >= 1 && r->index <= ZP_MAX_VAR_CURVES) {
                        out->skullrot[r->index - 1] = r->skullrot;
                        out->has_skullrot[r->index - 1] = 1;
                    } else {
                        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
                            out->skullrot[c] = r->skullrot;
                            out->has_skullrot[c] = 1;
                        }
                    }
                    out->flags |= EVF_SKULLROT;
                }
                break;
            case EVR_CURVESTYLE:
                if (r->flags & EVF_DRAWCURVE)   { out->drawcurve = r->drawcurve; out->flags |= EVF_DRAWCURVE; }
                if (r->flags & EVF_DRAWTUNNELS) { out->drawtunnels = r->drawtunnels; out->flags |= EVF_DRAWTUNNELS; }
                if (r->flags & EVF_DESTROYALL)  { out->destroyall = r->destroyall; out->flags |= EVF_DESTROYALL; }
                if (r->flags & EVF_CURVECOLOR)  { snprintf(out->curvecolor_str, sizeof(out->curvecolor_str), "%s", r->curvecolor_str); out->flags |= EVF_CURVECOLOR; }
                if (r->flags & EVF_BGCOLOR)     { snprintf(out->bgcolor_str, sizeof(out->bgcolor_str), "%s", r->bgcolor_str); out->flags |= EVF_BGCOLOR; }
                break;
            case EVR_GENERIC:
                zp_apply_generic_to_resolved(out, r->name, r->str_val, (int)r->index);
                break;
            default: break;
        }
    }

    /* Layer 2: Explicit <Variant id="..." ... /> shorthand overrides (highest priority) */
    for (int i = 0; i < g_level_variant_count; ++i) {
        const LevelVariantDef *v = &g_level_variants[i];
        if (_stricmp(v->id, var_id) != 0) continue;
        if (v->image[0]) { snprintf(out->image, sizeof(out->image), "%s", v->image); out->flags |= EVF_IMAGE; }
        if (v->ov_flags & EVF_DISPNAME)    { snprintf(out->dispname, sizeof(out->dispname), "%s", v->leveldispname); out->flags |= EVF_DISPNAME; }
        if (v->ov_flags & EVF_DIR)         { snprintf(out->dir, sizeof(out->dir), "%s", v->dir); out->flags |= EVF_DIR; }
        if (v->ov_flags & EVF_X)           { out->gx = v->gx; out->flags |= EVF_X; }
        if (v->ov_flags & EVF_Y)           { out->gy = v->gy; out->flags |= EVF_Y; }
        if (v->ov_flags & EVF_DRAWCURVE)   { out->drawcurve = v->drawcurve; out->flags |= EVF_DRAWCURVE; }
        if (v->ov_flags & EVF_DRAWTUNNELS) { out->drawtunnels = v->drawtunnels; out->flags |= EVF_DRAWTUNNELS; }
        if (v->ov_flags & EVF_DESTROYALL)  { out->destroyall = v->destroyall; out->flags |= EVF_DESTROYALL; }
        if (v->ov_flags & EVF_CURVECOLOR)  { snprintf(out->curvecolor_str, sizeof(out->curvecolor_str), "%s", v->curvecolor_str); out->flags |= EVF_CURVECOLOR; }
        if (v->ov_flags & EVF_BGCOLOR)     { snprintf(out->bgcolor_str, sizeof(out->bgcolor_str), "%s", v->bgcolor_str); out->flags |= EVF_BGCOLOR; }
        if (v->ov_flags & EVF_FIRESPEED)   { out->firespeed = v->firespeed; out->flags |= EVF_FIRESPEED; }
        if (v->ov_flags & EVF_RELOADDELAY) { out->reloaddelay = v->reloaddelay; out->flags |= EVF_RELOADDELAY; }
        if (v->ov_flags & EVF_DIFFICULTY)  { out->difficulty = v->difficulty; out->flags |= EVF_DIFFICULTY; }
        if (v->ov_flags & EVF_HUEROT)      { out->huerot = v->huerot; out->flags |= EVF_HUEROT; }
        if (v->ov_flags & EVF_TREASUREFRQ) { out->treasurefreq = v->treasurefreq; out->flags |= EVF_TREASUREFRQ; }
        if (v->ov_flags & EVF_PARTIME)     { out->partime = v->partime; out->flags |= EVF_PARTIME; }
        if (v->ov_flags & EVF_SPACE)       { out->space = v->space; out->flags |= EVF_SPACE; }
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            if (v->curves[c][0]) { snprintf(out->curves[c], sizeof(out->curves[0]), "%s", v->curves[c]); out->flags |= EVF_CURVE; }
            if (v->has_skullrot[c]) { out->skullrot[c] = v->skullrot[c]; out->has_skullrot[c] = 1; out->flags |= EVF_SKULLROT; }
        }
        break;
    }
}

void zupather_clear_variant_bg_override(void) {
    if (g_has_variant_bg_override) {
        image_free(&g_variant_bg_override_img);
        memset(&g_variant_bg_override_img, 0, sizeof(g_variant_bg_override_img));
        g_has_variant_bg_override = false;
    }
    g_variant_bg_override_stem[0] = '\0';
}

static bool zp_find_variant_image_file(const char *stem, char *out_path, size_t out_sz) {
    if (!stem || !stem[0] || !out_path || out_sz == 0) return false;
    out_path[0] = '\0';
    static const char *const kExts[] = { "png", "jpg", "jpeg", "webp", "gif", "bmp" };
    if (g_canvas_folder[0] && !zupather_is_custom_asset_path(stem)) {
        for (int e = 0; e < 6; ++e) {
            snprintf(out_path, out_sz, "%s\\%s.%s", g_canvas_folder, stem, kExts[e]);
            if (GetFileAttributesA(out_path) != INVALID_FILE_ATTRIBUTES) return true;
        }
        snprintf(out_path, out_sz, "%s\\%s", g_canvas_folder, stem);
        if (GetFileAttributesA(out_path) != INVALID_FILE_ATTRIBUTES) return true;
    }
    if (g_has_zuma_dir && g_zuma_levels_dir[0]) {
        const char *base_ctx = g_map_custom_dir[0] ? g_map_custom_dir : g_canvas_name;
        if (zupather_resolve_zuma_custom_path(g_zuma_levels_dir, base_ctx, stem, false, kExts, 6, out_path, out_sz)) {
            return true;
        }
    }
    out_path[0] = '\0';
    return false;
}

void zupather_flush_active_skin_curve(void) {
    if (!g_active_skin_curve_dirty || !g_canvas_folder[0] || g_path_count < 1) return;
    const char *cname = g_active_skin_curve_name[0] ? g_active_skin_curve_name : g_canvas_name;
    if (!cname || !cname[0]) return;
    char dat_path[MAX_PATH];
    snprintf(dat_path, sizeof(dat_path), "%s\\%s.dat", g_canvas_folder, cname);
    if (g_paths[0].node_count >= 2) {
        bezier_path_export_dat(&g_paths[0], dat_path);
    }
    g_active_skin_curve_dirty = false;
}

void zupather_refresh_active_variant_preview(void) {
    if (!g_active_edit_variant[0]) {
        zupather_clear_variant_bg_override();
        /* Restore base curve if a skin curve was loaded */
        if (g_canvas_folder[0] && g_canvas_name[0] && g_active_skin_curve_name[0] &&
            _stricmp(g_active_skin_curve_name, g_canvas_name) != 0) {
            char base_dat[MAX_PATH];
            snprintf(base_dat, sizeof(base_dat), "%s\\%s.dat", g_canvas_folder, g_canvas_name);
            if (GetFileAttributesA(base_dat) != INVALID_FILE_ATTRIBUTES) {
                BezierPath np;
                bezier_path_init(&np, g_canvas_name);
                if (bezier_path_import_dat(&np, base_dat, 0.0f)) {
                    if (g_path_count >= 1) bezier_path_free(&g_paths[0]);
                    else g_path_count = 1;
                    g_paths[0] = np;
                    path_cache_invalidate(&g_paths[0]);
                    path_cache_update(&g_paths[0]);
                    snprintf(g_active_skin_curve_name, sizeof(g_active_skin_curve_name), "%s", g_canvas_name);
                    g_active_skin_curve_dirty = false;
                } else {
                    bezier_path_free(&np);
                }
            }
        }
        return;
    }

    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(g_active_edit_variant, &rv);

    /* 1. Background image override */
    const char *want_img = ((rv.flags & EVF_IMAGE) && rv.image[0]) ? rv.image : "";
    if (!want_img[0] || ((rv.flags & EVF_SPACE) && rv.space)) {
        zupather_clear_variant_bg_override();
    } else {
        /* Skip reload if already cached for this stem */
        if (!(g_has_variant_bg_override && _stricmp(g_variant_bg_override_stem, want_img) == 0)) {
            zupather_clear_variant_bg_override();
            char img_path[MAX_PATH];
            if (zp_find_variant_image_file(want_img, img_path, sizeof(img_path))) {
                CanvasImage loaded;
                memset(&loaded, 0, sizeof(loaded));
                if (image_load_from_file(img_path, &loaded)) {
                    g_variant_bg_override_img = loaded;
                    g_has_variant_bg_override = true;
                    snprintf(g_variant_bg_override_stem, sizeof(g_variant_bg_override_stem), "%s", want_img);
                }
            }
        }
    }

    /* 2. Curve .dat override for slot 1 */
    const char *want_curve = ((rv.flags & EVF_CURVE) && rv.curves[0][0]) ? rv.curves[0] : g_canvas_name;
    const char *cur_curve = g_active_skin_curve_name[0] ? g_active_skin_curve_name : g_canvas_name;
    if (g_canvas_folder[0] && want_curve && want_curve[0] && _stricmp(want_curve, cur_curve) != 0) {
        char dat_path[MAX_PATH];
        snprintf(dat_path, sizeof(dat_path), "%s\\%s.dat", g_canvas_folder, want_curve);
        if (GetFileAttributesA(dat_path) != INVALID_FILE_ATTRIBUTES) {
            BezierPath np;
            bezier_path_init(&np, want_curve);
            if (bezier_path_import_dat(&np, dat_path, 0.0f)) {
                if (g_path_count >= 1) bezier_path_free(&g_paths[0]);
                else g_path_count = 1;
                g_paths[0] = np;
                path_cache_invalidate(&g_paths[0]);
                path_cache_update(&g_paths[0]);
                snprintf(g_active_skin_curve_name, sizeof(g_active_skin_curve_name), "%s", want_curve);
                g_active_skin_curve_dirty = false;
            } else {
                bezier_path_free(&np);
            }
        }
    }
}

extern void sync_all_map_attr_edits_from_state_force(bool force);

void zupather_set_active_edit_variant(const char *var_id) {
    char clean[64];
    zp_trim_copy(var_id ? var_id : "", clean, sizeof(clean));
    if (_stricmp(clean, "all") == 0) clean[0] = '\0';
    if (_stricmp(clean, g_active_edit_variant) == 0) return;
    /* Persist edited skin curve before leaving it */
    zupather_flush_active_skin_curve();
    snprintf(g_active_edit_variant, sizeof(g_active_edit_variant), "%s", clean);
    zupather_refresh_active_variant_preview();
    /* Ensure nebula texture loaded when entering a space skin */
    if (zupather_active_variant_is_space()) {
        load_zuma_nebula_asset();
    }
    zupather_deselect_hidden_objects();
    sync_all_map_attr_edits_from_state_force(true);
    update_window_title();
    invalidate_hud_cache();
}

static void zp_sanitize_dispname_buf(const char *raw, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!raw) return;
    size_t j = 0;
    for (size_t i = 0; raw[i] != '\0' && j + 1 < cap && j < 63; ++i) {
        char ch = raw[i];
        if (ch == '"' || ch == '<' || ch == '>' || ch == '&') continue;
        out[j++] = ch;
    }
    out[j] = '\0';
    char *s = out;
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (*(e - 1) == ' ' || *(e - 1) == '\t')) e--;
    *e = '\0';
    if (s != out) memmove(out, s, (size_t)(e - s) + 1);
}

static void zp_remove_extravar_rule_at(int idx) {
    if (idx < 0 || idx >= g_extravar_rule_count) return;
    for (int i = idx; i < g_extravar_rule_count - 1; ++i) {
        g_extravar_rules[i] = g_extravar_rules[i + 1];
    }
    g_extravar_rule_count--;
    memset(&g_extravar_rules[g_extravar_rule_count], 0, sizeof(LevelExtraVarRule));
}

static const char *zp_evf_to_var_name(uint32_t evf_flag) {
    switch (evf_flag) {
        case EVF_SPACE:       return "space";
        case EVF_DRAWCURVE:   return "drawcurve";
        case EVF_DRAWTUNNELS: return "drawtunnels";
        case EVF_CURVECOLOR:  return "curvecolor";
        case EVF_BGCOLOR:     return "bgcolor";
        case EVF_DESTROYALL:  return "destroyall";
        case EVF_HUEROT:      return "huerot";
        case EVF_TREASUREFRQ: return "treasurefreq";
        case EVF_PARTIME:     return "partime";
        default:              return "";
    }
}

void zupather_get_effective_map_attrs_for(const char *var_id, ZpEffectiveMapAttrs *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    snprintf(out->dispname, sizeof(out->dispname), "%s", g_canvas_title[0] ? g_canvas_title : g_canvas_name);
    out->has_skullrot = g_map_has_skullrot;
    out->skullrot = g_map_skullrot;
    out->is_space = g_map_is_space;
    out->has_drawcurve = g_dev_has_drawcurve;
    out->drawcurve = g_dev_drawcurve;
    out->has_drawtunnels = g_dev_has_drawtunnels;
    out->drawtunnels = g_dev_drawtunnels;
    out->has_curvecolor = g_dev_has_curvecolor;
    snprintf(out->curvecolor, sizeof(out->curvecolor), "%s", g_dev_curvecolor[0] ? g_dev_curvecolor : "0x00FF00");
    out->has_bgcolor = g_dev_has_bgcolor;
    snprintf(out->bgcolor, sizeof(out->bgcolor), "%s", g_dev_bgcolor[0] ? g_dev_bgcolor : "0x000000");
    out->has_destroyall = g_dev_has_destroyall;
    out->destroyall = g_dev_destroyall;
    out->has_huerot = g_dev_has_huerot;
    out->huerot = g_dev_huerot;
    out->has_treasurefreq = g_dev_has_treasurefreq;
    out->treasurefreq = g_dev_treasurefreq;
    out->has_partime = g_dev_has_partime;
    out->partime = g_dev_partime;
    out->is_skin_mode = (var_id && var_id[0] != '\0');

    if (!out->is_skin_mode) return;

    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(var_id, &rv);
    if ((rv.flags & EVF_DISPNAME) && rv.dispname[0]) {
        snprintf(out->dispname, sizeof(out->dispname), "%s", rv.dispname);
    }
    if (rv.flags & EVF_SKULLROT) {
        out->has_skullrot = true;
        out->skullrot = (float)(rv.has_skullrot[0] ? rv.skullrot[0] : 0);
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            if (rv.has_skullrot[c]) { out->skullrot = (float)rv.skullrot[c]; break; }
        }
    }
    if (rv.flags & EVF_SPACE)       out->is_space = (rv.space != 0);
    if (rv.flags & EVF_DRAWCURVE)   { out->has_drawcurve = (rv.drawcurve != 0); out->drawcurve = (rv.drawcurve != 0); }
    if (rv.flags & EVF_DRAWTUNNELS) { out->has_drawtunnels = (rv.drawtunnels != 0); out->drawtunnels = (rv.drawtunnels != 0); }
    if (rv.flags & EVF_CURVECOLOR)  { out->has_curvecolor = (rv.curvecolor_str[0] != '\0'); if (rv.curvecolor_str[0]) snprintf(out->curvecolor, sizeof(out->curvecolor), "%s", rv.curvecolor_str); }
    if (rv.flags & EVF_BGCOLOR)     { out->has_bgcolor = (rv.bgcolor_str[0] != '\0'); if (rv.bgcolor_str[0]) snprintf(out->bgcolor, sizeof(out->bgcolor), "%s", rv.bgcolor_str); }
    if (rv.flags & EVF_DESTROYALL)  { out->has_destroyall = (rv.destroyall != 0); out->destroyall = (rv.destroyall != 0); }
    if (rv.flags & EVF_HUEROT)      { out->has_huerot = true; out->huerot = (float)rv.huerot; }
    if (rv.flags & EVF_TREASUREFRQ) { out->has_treasurefreq = (rv.treasurefreq > 0); out->treasurefreq = rv.treasurefreq; }
    if (rv.flags & EVF_PARTIME)     { out->has_partime = (rv.partime > 0); out->partime = rv.partime; }
}

void zupather_get_effective_map_attrs(ZpEffectiveMapAttrs *out) {
    zupather_get_effective_map_attrs_for(g_active_edit_variant, out);
}

void zupather_set_variant_dispname_by_id(const char *var_id, const char *raw_title) {
    if (!var_id || !var_id[0]) {
        set_canvas_title_sanitized(raw_title);
        return;
    }
    char clean[128] = {0};
    zp_sanitize_dispname_buf(raw_title, clean, sizeof(clean));

    /* If variant shorthand already carries EVF_DISPNAME, update or clear it */
    for (int i = 0; i < g_level_variant_count; ++i) {
        if (_stricmp(g_level_variants[i].id, var_id) == 0) {
            if (g_level_variants[i].ov_flags & EVF_DISPNAME) {
                if (clean[0]) {
                    snprintf(g_level_variants[i].leveldispname, sizeof(g_level_variants[i].leveldispname), "%s", clean);
                } else {
                    g_level_variants[i].leveldispname[0] = '\0';
                    g_level_variants[i].ov_flags &= ~EVF_DISPNAME;
                }
                return;
            }
            break;
        }
    }
    /* Otherwise update single-skin <DispName when="<var_id>" /> rule */
    for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
        LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->kind == EVR_DISPNAME && _stricmp(r->when_expr, var_id) == 0) {
            if (clean[0]) {
                snprintf(r->str_val, sizeof(r->str_val), "%s", clean);
                r->flags |= EVF_DISPNAME;
            } else {
                zp_remove_extravar_rule_at(i);
            }
            return;
        }
    }
    if (!clean[0]) return;
    if (g_extravar_rule_count < MAX_EXTRAVAR_RULES) {
        LevelExtraVarRule r;
        memset(&r, 0, sizeof(r));
        r.kind = EVR_DISPNAME;
        r.flags = EVF_DISPNAME;
        snprintf(r.str_val, sizeof(r.str_val), "%s", clean);
        snprintf(r.when_expr, sizeof(r.when_expr), "%s", var_id);
        g_extravar_rules[g_extravar_rule_count++] = r;
    }
}

void zupather_set_active_variant_dispname(const char *raw_title) {
    if (!g_active_edit_variant[0]) {
        sync_canvas_title_everywhere(raw_title, g_edit_preview_title);
        return;
    }
    zupather_set_variant_dispname_by_id(g_active_edit_variant, raw_title);
    update_window_title();
    update_status_bar();
    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        invalidate_hud_cache();
        InvalidateRect(g_hwnd_main, NULL, FALSE);
    }
}

void zupather_set_active_variant_attr(uint32_t evf_flag, bool enabled, const char *str_val, float fval, int ival, bool bval) {
    if (!g_active_edit_variant[0]) {
        switch (evf_flag) {
            case EVF_SKULLROT:
                g_map_has_skullrot = enabled;
                if (enabled) g_map_skullrot = fval;
                break;
            case EVF_SPACE:
                g_map_is_space = enabled ? bval : false;
                if (g_map_is_space) { load_zuma_nebula_asset(); zupather_space_engine_init(g_canvas_w, g_canvas_h); }
                break;
            case EVF_DRAWCURVE:
                g_dev_has_drawcurve = enabled;
                g_dev_drawcurve = enabled ? bval : false;
                break;
            case EVF_DRAWTUNNELS:
                g_dev_has_drawtunnels = enabled;
                g_dev_drawtunnels = enabled ? bval : false;
                break;
            case EVF_CURVECOLOR:
                g_dev_has_curvecolor = enabled;
                if (str_val) snprintf(g_dev_curvecolor, sizeof(g_dev_curvecolor), "%s", str_val);
                break;
            case EVF_BGCOLOR:
                g_dev_has_bgcolor = enabled;
                if (str_val) snprintf(g_dev_bgcolor, sizeof(g_dev_bgcolor), "%s", str_val);
                break;
            case EVF_DESTROYALL:
                g_dev_has_destroyall = enabled;
                g_dev_destroyall = enabled ? bval : false;
                break;
            case EVF_HUEROT:
                g_dev_has_huerot = enabled;
                g_dev_huerot = fval;
                break;
            case EVF_TREASUREFRQ:
                g_dev_has_treasurefreq = enabled;
                g_dev_treasurefreq = ival;
                break;
            case EVF_PARTIME:
                g_dev_has_partime = enabled;
                g_dev_partime = ival;
                break;
            default: break;
        }
        return;
    }

    const char *vid = g_active_edit_variant;
    bool base_on = false;
    switch (evf_flag) {
        case EVF_SKULLROT:    base_on = g_map_has_skullrot; break;
        case EVF_SPACE:       base_on = g_map_is_space; break;
        case EVF_DRAWCURVE:   base_on = g_dev_has_drawcurve && g_dev_drawcurve; break;
        case EVF_DRAWTUNNELS: base_on = g_dev_has_drawtunnels && g_dev_drawtunnels; break;
        case EVF_CURVECOLOR:  base_on = g_dev_has_curvecolor; break;
        case EVF_BGCOLOR:     base_on = g_dev_has_bgcolor; break;
        case EVF_DESTROYALL:  base_on = g_dev_has_destroyall && g_dev_destroyall; break;
        case EVF_HUEROT:      base_on = g_dev_has_huerot; break;
        case EVF_TREASUREFRQ: base_on = g_dev_has_treasurefreq; break;
        case EVF_PARTIME:     base_on = g_dev_has_partime; break;
        default: return;
    }

    /* 1. Update existing <Variant> shorthand if present */
    for (int i = 0; i < g_level_variant_count; ++i) {
        LevelVariantDef *v = &g_level_variants[i];
        if (_stricmp(v->id, vid) != 0) continue;
        if (v->ov_flags & evf_flag) {
            if (!enabled && !base_on) {
                v->ov_flags &= ~evf_flag;
                if (evf_flag == EVF_SKULLROT) memset(v->has_skullrot, 0, sizeof(v->has_skullrot));
                return;
            }
            switch (evf_flag) {
                case EVF_SKULLROT:
                    for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) { v->skullrot[c] = (int32_t)lroundf(fval); v->has_skullrot[c] = 1; }
                    break;
                case EVF_SPACE:       v->space = (enabled && bval) ? 1 : 0; if (v->space) { load_zuma_nebula_asset(); zupather_space_engine_init(g_canvas_w, g_canvas_h); } break;
                case EVF_DRAWCURVE:   v->drawcurve = (enabled && bval) ? 1 : 0; break;
                case EVF_DRAWTUNNELS: v->drawtunnels = (enabled && bval) ? 1 : 0; break;
                case EVF_CURVECOLOR:  snprintf(v->curvecolor_str, sizeof(v->curvecolor_str), "%s", enabled && str_val ? str_val : ""); break;
                case EVF_BGCOLOR:     snprintf(v->bgcolor_str, sizeof(v->bgcolor_str), "%s", enabled && str_val ? str_val : ""); break;
                case EVF_DESTROYALL:  v->destroyall = (enabled && bval) ? 1 : 0; break;
                case EVF_HUEROT:      v->huerot = fval; break;
                case EVF_TREASUREFRQ: v->treasurefreq = ival; break;
                case EVF_PARTIME:     v->partime = ival; break;
                default: break;
            }
            return;
        }
        break;
    }

    /* 2. Remove or update single-skin rule */
    if (evf_flag == EVF_SKULLROT) {
        for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
            LevelExtraVarRule *r = &g_extravar_rules[i];
            if (r->kind == EVR_SKULLROT && _stricmp(r->when_expr, vid) == 0) {
                if (!enabled && !base_on) { zp_remove_extravar_rule_at(i); return; }
                r->skullrot = (int32_t)lroundf(fval);
                r->flags |= EVF_SKULLROT;
                return;
            }
        }
        if (enabled && g_extravar_rule_count < MAX_EXTRAVAR_RULES) {
            LevelExtraVarRule r;
            memset(&r, 0, sizeof(r));
            r.kind = EVR_SKULLROT;
            r.flags = EVF_SKULLROT;
            r.skullrot = (int32_t)lroundf(fval);
            snprintf(r.when_expr, sizeof(r.when_expr), "%s", vid);
            g_extravar_rules[g_extravar_rule_count++] = r;
        }
        return;
    }

    const char *vname = zp_evf_to_var_name(evf_flag);
    if (!vname[0]) return;
    char val_buf[64] = {0};
    switch (evf_flag) {
        case EVF_SPACE:
        case EVF_DRAWCURVE:
        case EVF_DRAWTUNNELS:
        case EVF_DESTROYALL:
            snprintf(val_buf, sizeof(val_buf), "%s", (enabled && bval) ? "true" : "false");
            break;
        case EVF_CURVECOLOR:
        case EVF_BGCOLOR:
            snprintf(val_buf, sizeof(val_buf), "%s", (enabled && str_val) ? str_val : "");
            break;
        case EVF_HUEROT:
            format_xml_float(val_buf, sizeof(val_buf), (double)fval);
            break;
        case EVF_TREASUREFRQ:
        case EVF_PARTIME:
            snprintf(val_buf, sizeof(val_buf), "%d", ival);
            break;
        default: break;
    }

    /* Update matching EVR_CURVESTYLE rule for curve flags if one exists for this single skin */
    if (evf_flag == EVF_DRAWCURVE || evf_flag == EVF_DRAWTUNNELS || evf_flag == EVF_DESTROYALL || evf_flag == EVF_CURVECOLOR) {
        for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
            LevelExtraVarRule *r = &g_extravar_rules[i];
            if (r->kind == EVR_CURVESTYLE && _stricmp(r->when_expr, vid) == 0 && (r->flags & evf_flag)) {
                if (!enabled && !base_on) {
                    r->flags &= ~evf_flag;
                    if (r->flags == 0) zp_remove_extravar_rule_at(i);
                    return;
                }
                if (evf_flag == EVF_DRAWCURVE)   r->drawcurve = (enabled && bval) ? 1 : 0;
                if (evf_flag == EVF_DRAWTUNNELS) r->drawtunnels = (enabled && bval) ? 1 : 0;
                if (evf_flag == EVF_DESTROYALL)  r->destroyall = (enabled && bval) ? 1 : 0;
                if (evf_flag == EVF_CURVECOLOR)  snprintf(r->curvecolor_str, sizeof(r->curvecolor_str), "%s", val_buf);
                return;
            }
        }
    }

    /* Update matching EVR_GENERIC <Var name="<vname>" when="<vid>" /> rule */
    for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
        LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->kind == EVR_GENERIC && _stricmp(r->name, vname) == 0 && _stricmp(r->when_expr, vid) == 0) {
            if (!enabled && !base_on) { zp_remove_extravar_rule_at(i); return; }
            snprintf(r->str_val, sizeof(r->str_val), "%s", val_buf);
            if (evf_flag == EVF_SPACE && enabled && bval) { load_zuma_nebula_asset(); zupather_space_engine_init(g_canvas_w, g_canvas_h); }
            return;
        }
    }

    if (!enabled && !base_on) return;
    if (g_extravar_rule_count < MAX_EXTRAVAR_RULES) {
        LevelExtraVarRule r;
        memset(&r, 0, sizeof(r));
        r.kind = EVR_GENERIC;
        snprintf(r.name, sizeof(r.name), "%s", vname);
        snprintf(r.str_val, sizeof(r.str_val), "%s", val_buf);
        snprintf(r.when_expr, sizeof(r.when_expr), "%s", vid);
        g_extravar_rules[g_extravar_rule_count++] = r;
        if (evf_flag == EVF_SPACE && enabled && bval) { load_zuma_nebula_asset(); zupather_space_engine_init(g_canvas_w, g_canvas_h); }
    }
}

void zupather_get_effective_frog(int *out_gx, int *out_gy) {
    int gx = g_frog_gx, gy = g_frog_gy;
    if (g_active_edit_variant[0]) {
        ZpResolvedVariant rv;
        zupather_resolve_variant_overrides(g_active_edit_variant, &rv);
        if (rv.flags & EVF_X) gx = rv.gx;
        if (rv.flags & EVF_Y) gy = rv.gy;
    }
    if (out_gx) *out_gx = gx;
    if (out_gy) *out_gy = gy;
}

void zupather_set_effective_frog(int gx, int gy) {
    if (!g_active_edit_variant[0]) {
        g_frog_gx = gx;
        g_frog_gy = gy;
        return;
    }
    /* If active variant has shorthand frog override, update it */
    for (int i = 0; i < g_level_variant_count; ++i) {
        if (_stricmp(g_level_variants[i].id, g_active_edit_variant) == 0) {
            if (g_level_variants[i].ov_flags & (EVF_X | EVF_Y)) {
                g_level_variants[i].gx = gx;
                g_level_variants[i].gy = gy;
                g_level_variants[i].ov_flags |= (EVF_X | EVF_Y);
                return;
            }
            break;
        }
    }
    /* Otherwise update single-skin <Frog when="<active>" /> rule if present */
    for (int i = g_extravar_rule_count - 1; i >= 0; --i) {
        LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->kind == EVR_FROG && _stricmp(r->when_expr, g_active_edit_variant) == 0) {
            r->x = gx;
            r->y = gy;
            r->flags |= (EVF_X | EVF_Y);
            return;
        }
    }
    /* Otherwise append a dedicated <Frog x="" y="" when="<active>" /> rule */
    if (g_extravar_rule_count < MAX_EXTRAVAR_RULES) {
        LevelExtraVarRule r;
        memset(&r, 0, sizeof(r));
        r.kind = EVR_FROG;
        r.x = gx;
        r.y = gy;
        r.flags = (EVF_X | EVF_Y);
        snprintf(r.when_expr, sizeof(r.when_expr), "%s", g_active_edit_variant);
        g_extravar_rules[g_extravar_rule_count++] = r;
    }
}

bool zupather_has_extravar_features(void) {
    if (g_level_variant_count > 0 || g_extravar_rule_count > 0) return true;
    for (int i = 0; i < g_cutout_count; ++i) if (g_cutouts[i].when_expr[0]) return true;
    for (int i = 0; i < g_sprite_count; ++i) if (g_sprites[i].when_expr[0]) return true;
    for (int i = 0; i < g_bg_alpha_count; ++i) if (g_bg_alphas[i].when_expr[0]) return true;
    for (int i = 0; i < g_treasure_point_count; ++i) if (g_treasure_points[i].when_expr[0]) return true;
    return false;
}

bool zupather_active_variant_is_space(void) {
    if (!g_active_edit_variant[0]) return g_map_is_space;
    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(g_active_edit_variant, &rv);
    return (rv.flags & EVF_SPACE) ? (rv.space != 0) : g_map_is_space;
}

void zupather_get_active_variant_bgcolor(char *out_buf, size_t cap) {
    if (!out_buf || cap == 0) return;
    out_buf[0] = '\0';
    if (!g_active_edit_variant[0]) {
        if (g_dev_has_bgcolor && g_dev_bgcolor[0]) snprintf(out_buf, cap, "%s", g_dev_bgcolor);
        return;
    }
    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(g_active_edit_variant, &rv);
    if ((rv.flags & EVF_BGCOLOR) && rv.bgcolor_str[0]) snprintf(out_buf, cap, "%s", rv.bgcolor_str);
    else if (g_dev_has_bgcolor && g_dev_bgcolor[0]) snprintf(out_buf, cap, "%s", g_dev_bgcolor);
}

void zupather_get_active_variant_dispname(char *out_buf, size_t cap) {
    if (!out_buf || cap == 0) return;
    out_buf[0] = '\0';
    if (!g_active_edit_variant[0]) {
        snprintf(out_buf, cap, "%s", g_canvas_title[0] ? g_canvas_title : g_canvas_name);
        return;
    }
    ZpResolvedVariant rv;
    zupather_resolve_variant_overrides(g_active_edit_variant, &rv);
    snprintf(out_buf, cap, "%s", rv.dispname[0] ? rv.dispname : (g_canvas_title[0] ? g_canvas_title : g_canvas_name));
}

static void zp_push_unique_str128(char out[][128], int *cnt, int max_cnt, const char *s) {
    if (!s || !s[0] || *cnt >= max_cnt) return;
    for (int i = 0; i < *cnt; ++i) {
        if (_stricmp(out[i], s) == 0) return;
    }
    snprintf(out[(*cnt)++], 128, "%s", s);
}

int zupather_collect_variant_curve_names(char out_curves[][128], int max_curves) {
    int cnt = 0;
    if (!out_curves || max_curves <= 0) return 0;
    for (int v = 0; v < g_level_variant_count; ++v) {
        for (int c = 0; c < ZP_MAX_VAR_CURVES; ++c) {
            if (g_level_variants[v].curves[c][0]) {
                zp_push_unique_str128(out_curves, &cnt, max_curves, g_level_variants[v].curves[c]);
            }
        }
    }
    for (int i = 0; i < g_extravar_rule_count; ++i) {
        const LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->kind == EVR_CURVE && (r->flags & EVF_CURVE) && r->str_val[0]) {
            zp_push_unique_str128(out_curves, &cnt, max_curves, r->str_val);
        } else if (r->kind == EVR_GENERIC && _strnicmp(r->name, "curve", 5) == 0 && _stricmp(r->name, "curvecolor") != 0 && r->str_val[0]) {
            zp_push_unique_str128(out_curves, &cnt, max_curves, r->str_val);
        }
    }
    return cnt;
}

int zupather_collect_variant_image_names(char out_imgs[][128], int max_imgs) {
    int cnt = 0;
    if (!out_imgs || max_imgs <= 0) return 0;
    for (int v = 0; v < g_level_variant_count; ++v) {
        if (g_level_variants[v].image[0]) zp_push_unique_str128(out_imgs, &cnt, max_imgs, g_level_variants[v].image);
        if (g_level_variants[v].thumbnail[0]) zp_push_unique_str128(out_imgs, &cnt, max_imgs, g_level_variants[v].thumbnail);
    }
    for (int i = 0; i < g_extravar_rule_count; ++i) {
        const LevelExtraVarRule *r = &g_extravar_rules[i];
        if (r->kind == EVR_IMAGE && (r->flags & EVF_IMAGE) && r->str_val[0]) {
            zp_push_unique_str128(out_imgs, &cnt, max_imgs, r->str_val);
        } else if (r->kind == EVR_GENERIC && _stricmp(r->name, "image") == 0 && r->str_val[0]) {
            zp_push_unique_str128(out_imgs, &cnt, max_imgs, r->str_val);
        }
    }
    return cnt;
}

void zupather_reset_variants_state(void) {
    zupather_clear_variant_bg_override();
    memset(g_level_variants, 0, sizeof(g_level_variants));
    g_level_variant_count = 0;
    memset(g_extravar_rules, 0, sizeof(g_extravar_rules));
    g_extravar_rule_count = 0;
    memset(g_hidden_preview_vars, 0, sizeof(g_hidden_preview_vars));
    g_hidden_preview_var_count = 0;
    g_active_edit_variant[0] = '\0';
    g_active_skin_curve_name[0] = '\0';
    g_active_skin_curve_dirty = false;
    g_pending_cutout_when[0] = '\0';
    g_pending_sprite_when[0] = '\0';
    g_pending_bgalpha_when[0] = '\0';
    g_pending_coin_when[0] = '\0';
}
