#include "undo_redo.h"
#include "zupather_state.h"
#include "image_loader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Forward declarations of external helper routines */
extern void sync_canvas_title_everywhere(const char *new_title, HWND sender_hwnd);
extern void sync_all_map_attr_edits_from_state(void);
extern void update_window_title(void);
extern void update_status_bar(void);
extern void load_frog_sprite(void);
extern void load_coin_sprite(void);
extern void free_cutout(LevelCutout *co);
extern void free_sprite(LevelSprite *sp);
extern void free_bgalpha(LevelBackgroundAlpha *ba);
extern void cutout_generate_masks(LevelCutout *co);
extern void bgalpha_generate_masks(LevelBackgroundAlpha *ba);
extern bool resolve_cutout_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
extern bool resolve_sprite_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
extern bool resolve_bgalpha_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
extern void sync_cutout_image_names(void);
extern void sync_sprite_image_names(void);
extern void sync_bgalpha_image_names(void);
extern HWND g_hwnd_main;

/* Snapshot data structures in RAM (zero disk cache) */
typedef struct {
    char        name[64];
    int         node_count;
    BezierNode *nodes;
    int         span_count;
    CurveSpan  *spans;
    bool        is_closed;
    int         skullrot;
    bool        has_zr_params;
    ZrCurveParams zr_params;
    uint32_t    next_node_id;
} UndoPathSnapshot;

typedef struct {
    int  x;
    int  y;
    int  w;
    int  h;
    int  pri;
    int  xml_order;
    int  blend_mode;
    char image_name[128];
    char source_filepath[MAX_PATH];
    char when_expr[128];
    bool selected;
    float fx, fy, fw, fh;
    bool has_subpixel_pos, has_subpixel_size;
} UndoCutoutSnapshot;

typedef struct {
    int   x;
    int   y;
    int   w;
    int   h;
    int   pri;
    int   xml_order;
    int   blend_mode;
    float opacity;
    char  image_name[128];
    char  source_filepath[MAX_PATH];
    char  when_expr[128];
    bool  selected;
    float fx, fy, fw, fh;
    bool  has_subpixel_pos, has_subpixel_size;
} UndoSpriteSnapshot;

typedef struct {
    int  x;
    int  y;
    int  w;
    int  h;
    int  pri;
    int  vx;
    int  vy;
    char image_name[128];
    char source_filepath[MAX_PATH];
    char when_expr[128];
    bool selected;
    float fx, fy, fw, fh;
    bool has_subpixel_pos, has_subpixel_size;
} UndoBgAlphaSnapshot;

typedef struct {
    char action_name[64];
    uint64_t serial;

    /* Canvas Configuration */
    bool has_canvas;
    char canvas_name[128];
    char canvas_title[128];
    int  canvas_w;
    int  canvas_h;
    char canvas_folder[MAX_PATH];
    int  level_difficulty;
    bool map_has_skullrot;
    float map_skullrot;
    bool map_is_space;
    int  curve_submode;

    /* Background image descriptor */
    bool has_bg_image;
    char bg_filepath[MAX_PATH];
    char bg_filename[MAX_PATH];
    char bg_display_name[64];

    /* Frog Element */
    bool  has_frog;
    int   frog_gx;
    int   frog_gy;
    float frog_fx;
    float frog_fy;
    bool  frog_has_subpixel;
    bool  frog_selected;

    /* Coins (Treasure Points) */
    int  treasure_point_count;
    TreasurePoint *treasure_points;

    /* Overlays */
    int  cutout_count;
    UndoCutoutSnapshot *cutouts;
    int  sprite_count;
    UndoSpriteSnapshot *sprites;
    int  bg_alpha_count;
    UndoBgAlphaSnapshot *bg_alphas;
    int  selected_cutout_idx;
    int  selected_sprite_idx;
    int  selected_bgalpha_idx;
    int  overlay_active_tab;
    int  overlay_current_prio;
    int  level_variant_count;
    LevelVariantDef *level_variants;
    int  extravar_rule_count;
    LevelExtraVarRule *extravar_rules;
    char active_edit_variant[64];

    /* Bezier Paths */
    int  path_count;
    int  active_path_idx;
    int  active_node_idx;
    UndoPathSnapshot paths[MAX_PATHS];
} UndoMemorySnapshot;

static UndoMemorySnapshot s_stack[MAX_UNDO_STACK];
static int  s_undo_count = 0;
static int  s_current_idx = -1;
static bool s_is_performing_undo_redo = false;
static uint64_t s_next_serial = 1;
static uint64_t s_saved_serial = 0;
static bool     s_manual_dirty = false;

/* Helper to free dynamically allocated buffers in a snapshot */
static void free_snapshot_memory(UndoMemorySnapshot *snap) {
    if (!snap) return;
    for (int p = 0; p < snap->path_count; ++p) {
        if (snap->paths[p].nodes) {
            free(snap->paths[p].nodes);
            snap->paths[p].nodes = NULL;
        }
        if (snap->paths[p].spans) {
            free(snap->paths[p].spans);
            snap->paths[p].spans = NULL;
        }
    }
    snap->path_count = 0;
    free(snap->treasure_points); snap->treasure_points = NULL; snap->treasure_point_count = 0;
    free(snap->cutouts);         snap->cutouts = NULL;         snap->cutout_count = 0;
    free(snap->sprites);         snap->sprites = NULL;         snap->sprite_count = 0;
    free(snap->bg_alphas);       snap->bg_alphas = NULL;       snap->bg_alpha_count = 0;
    free(snap->level_variants);  snap->level_variants = NULL;  snap->level_variant_count = 0;
    free(snap->extravar_rules);  snap->extravar_rules = NULL;  snap->extravar_rule_count = 0;
}

/* Capture current application state into a snapshot */
static void capture_current_state(UndoMemorySnapshot *snap, const char *action_name) {
    zupather_sync_subpixel_state();
    memset(snap, 0, sizeof(UndoMemorySnapshot));
    strncpy(snap->action_name, action_name ? action_name : "Action", sizeof(snap->action_name) - 1);
    snap->serial = s_next_serial++;

    /* 1. Canvas settings */
    snap->has_canvas = g_has_canvas;
    strncpy(snap->canvas_name, g_canvas_name, sizeof(snap->canvas_name) - 1);
    strncpy(snap->canvas_title, g_canvas_title, sizeof(snap->canvas_title) - 1);
    snap->canvas_w = g_canvas_w;
    snap->canvas_h = g_canvas_h;
    strncpy(snap->canvas_folder, g_canvas_folder, sizeof(snap->canvas_folder) - 1);
    snap->level_difficulty = (int)g_level_difficulty;
    snap->map_has_skullrot = g_map_has_skullrot;
    snap->map_skullrot = g_map_skullrot;
    snap->map_is_space = g_map_is_space;
    snap->curve_submode = (int)g_curve_submode;

    /* 2. Background image */
    snap->has_bg_image = g_has_bg_image;
    if (g_has_bg_image) {
        strncpy(snap->bg_filepath, g_canvas_img.filepath, sizeof(snap->bg_filepath) - 1);
        strncpy(snap->bg_filename, g_canvas_img.filename, sizeof(snap->bg_filename) - 1);
        strncpy(snap->bg_display_name, g_canvas_img.display_name, sizeof(snap->bg_display_name) - 1);
    }

    /* 3. Frog Element */
    snap->has_frog = g_has_frog;
    snap->frog_gx  = g_frog_gx;
    snap->frog_gy  = g_frog_gy;
    snap->frog_fx  = g_frog_fx;
    snap->frog_fy  = g_frog_fy;
    snap->frog_has_subpixel = g_frog_has_subpixel;
    snap->frog_selected = g_frog_selected;

    /* 4. Coins (Treasure Points) */
    snap->treasure_point_count = g_treasure_point_count;
    if (g_treasure_point_count > 0) {
        int n = g_treasure_point_count < MAX_TREASURE_POINTS ? g_treasure_point_count : MAX_TREASURE_POINTS;
        snap->treasure_points = (TreasurePoint *)calloc((size_t)n, sizeof(TreasurePoint));
        if (snap->treasure_points) {
            snap->treasure_point_count = n;
            for (int i = 0; i < n; ++i) snap->treasure_points[i] = g_treasure_points[i];
        } else {
            snap->treasure_point_count = 0;
        }
    }

    /* 5. Cutouts */
    snap->cutout_count = 0;
    if (g_cutout_count > 0) {
        int n = g_cutout_count < MAX_CUTOUTS ? g_cutout_count : MAX_CUTOUTS;
        snap->cutouts = (UndoCutoutSnapshot *)calloc((size_t)n, sizeof(UndoCutoutSnapshot));
        if (snap->cutouts) snap->cutout_count = n;
    }
    for (int i = 0; i < snap->cutout_count; ++i) {
        snap->cutouts[i].x = g_cutouts[i].x;
        snap->cutouts[i].y = g_cutouts[i].y;
        snap->cutouts[i].w = g_cutouts[i].has_img ? g_cutouts[i].img.width : 0;
        snap->cutouts[i].h = g_cutouts[i].has_img ? g_cutouts[i].img.height : 0;
        snap->cutouts[i].fx = g_cutouts[i].fx;
        snap->cutouts[i].fy = g_cutouts[i].fy;
        snap->cutouts[i].fw = g_cutouts[i].fw;
        snap->cutouts[i].fh = g_cutouts[i].fh;
        snap->cutouts[i].has_subpixel_pos = g_cutouts[i].has_subpixel_pos;
        snap->cutouts[i].has_subpixel_size = g_cutouts[i].has_subpixel_size;
        snap->cutouts[i].pri = g_cutouts[i].pri;
        snap->cutouts[i].xml_order = g_cutouts[i].xml_order;
        snap->cutouts[i].blend_mode = g_cutouts[i].blend_mode;
        snap->cutouts[i].selected = g_cutouts[i].selected;
        strncpy(snap->cutouts[i].image_name, g_cutouts[i].image_name, sizeof(snap->cutouts[i].image_name) - 1);
        strncpy(snap->cutouts[i].source_filepath, g_cutouts[i].source_filepath, sizeof(snap->cutouts[i].source_filepath) - 1);
        strncpy(snap->cutouts[i].when_expr, g_cutouts[i].when_expr, sizeof(snap->cutouts[i].when_expr) - 1);
    }

    /* 6. Sprites */
    snap->sprite_count = 0;
    if (g_sprite_count > 0) {
        int n = g_sprite_count < MAX_SPRITES ? g_sprite_count : MAX_SPRITES;
        snap->sprites = (UndoSpriteSnapshot *)calloc((size_t)n, sizeof(UndoSpriteSnapshot));
        if (snap->sprites) snap->sprite_count = n;
    }
    for (int i = 0; i < snap->sprite_count; ++i) {
        snap->sprites[i].x = g_sprites[i].x;
        snap->sprites[i].y = g_sprites[i].y;
        snap->sprites[i].w = g_sprites[i].has_img ? g_sprites[i].img.width : 0;
        snap->sprites[i].h = g_sprites[i].has_img ? g_sprites[i].img.height : 0;
        snap->sprites[i].fx = g_sprites[i].fx;
        snap->sprites[i].fy = g_sprites[i].fy;
        snap->sprites[i].fw = g_sprites[i].fw;
        snap->sprites[i].fh = g_sprites[i].fh;
        snap->sprites[i].has_subpixel_pos = g_sprites[i].has_subpixel_pos;
        snap->sprites[i].has_subpixel_size = g_sprites[i].has_subpixel_size;
        snap->sprites[i].pri = g_sprites[i].pri;
        snap->sprites[i].xml_order = g_sprites[i].xml_order;
        snap->sprites[i].blend_mode = g_sprites[i].blend_mode;
        snap->sprites[i].opacity = g_sprites[i].opacity;
        snap->sprites[i].selected = g_sprites[i].selected;
        strncpy(snap->sprites[i].image_name, g_sprites[i].image_name, sizeof(snap->sprites[i].image_name) - 1);
        strncpy(snap->sprites[i].source_filepath, g_sprites[i].source_filepath, sizeof(snap->sprites[i].source_filepath) - 1);
        strncpy(snap->sprites[i].when_expr, g_sprites[i].when_expr, sizeof(snap->sprites[i].when_expr) - 1);
    }

    /* 7. Background Alphas */
    snap->bg_alpha_count = 0;
    if (g_bg_alpha_count > 0) {
        int n = g_bg_alpha_count < MAX_BG_ALPHAS ? g_bg_alpha_count : MAX_BG_ALPHAS;
        snap->bg_alphas = (UndoBgAlphaSnapshot *)calloc((size_t)n, sizeof(UndoBgAlphaSnapshot));
        if (snap->bg_alphas) snap->bg_alpha_count = n;
    }
    for (int i = 0; i < snap->bg_alpha_count; ++i) {
        snap->bg_alphas[i].x = g_bg_alphas[i].x;
        snap->bg_alphas[i].y = g_bg_alphas[i].y;
        snap->bg_alphas[i].w = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.width : 0;
        snap->bg_alphas[i].h = g_bg_alphas[i].has_img ? g_bg_alphas[i].img.height : 0;
        snap->bg_alphas[i].fx = g_bg_alphas[i].fx;
        snap->bg_alphas[i].fy = g_bg_alphas[i].fy;
        snap->bg_alphas[i].fw = g_bg_alphas[i].fw;
        snap->bg_alphas[i].fh = g_bg_alphas[i].fh;
        snap->bg_alphas[i].has_subpixel_pos = g_bg_alphas[i].has_subpixel_pos;
        snap->bg_alphas[i].has_subpixel_size = g_bg_alphas[i].has_subpixel_size;
        snap->bg_alphas[i].pri = g_bg_alphas[i].pri;
        snap->bg_alphas[i].vx = g_bg_alphas[i].vx;
        snap->bg_alphas[i].vy = g_bg_alphas[i].vy;
        snap->bg_alphas[i].selected = g_bg_alphas[i].selected;
        strncpy(snap->bg_alphas[i].image_name, g_bg_alphas[i].image_name, sizeof(snap->bg_alphas[i].image_name) - 1);
        strncpy(snap->bg_alphas[i].source_filepath, g_bg_alphas[i].source_filepath, sizeof(snap->bg_alphas[i].source_filepath) - 1);
        strncpy(snap->bg_alphas[i].when_expr, g_bg_alphas[i].when_expr, sizeof(snap->bg_alphas[i].when_expr) - 1);
    }

    /* Overlay Editor State */
    snap->selected_cutout_idx  = g_selected_cutout_idx;
    snap->selected_sprite_idx  = g_selected_sprite_idx;
    snap->selected_bgalpha_idx = g_selected_bgalpha_idx;
    snap->overlay_active_tab   = g_overlay_active_tab;
    snap->overlay_current_prio = g_overlay_current_prio;
    snap->level_variant_count = 0;
    if (g_level_variant_count > 0) {
        int n = g_level_variant_count < MAX_LEVEL_VARIANTS ? g_level_variant_count : MAX_LEVEL_VARIANTS;
        snap->level_variants = (LevelVariantDef *)calloc((size_t)n, sizeof(LevelVariantDef));
        if (snap->level_variants) {
            snap->level_variant_count = n;
            for (int i = 0; i < n; ++i) snap->level_variants[i] = g_level_variants[i];
        }
    }
    snap->extravar_rule_count = 0;
    if (g_extravar_rule_count > 0) {
        int n = g_extravar_rule_count < MAX_EXTRAVAR_RULES ? g_extravar_rule_count : MAX_EXTRAVAR_RULES;
        snap->extravar_rules = (LevelExtraVarRule *)calloc((size_t)n, sizeof(LevelExtraVarRule));
        if (snap->extravar_rules) {
            snap->extravar_rule_count = n;
            for (int i = 0; i < n; ++i) snap->extravar_rules[i] = g_extravar_rules[i];
        }
    }
    strncpy(snap->active_edit_variant, g_active_edit_variant, sizeof(snap->active_edit_variant) - 1);

    /* 8. Bezier Paths and Nodes (Deep Copy) */
    snap->path_count = g_path_count;
    snap->active_path_idx = g_active_path_idx;
    snap->active_node_idx = g_active_node_idx;
    for (int p = 0; p < g_path_count && p < MAX_PATHS; ++p) {
        const BezierPath *bp = &g_paths[p];
        UndoPathSnapshot *ups = &snap->paths[p];
        strncpy(ups->name, bp->name, sizeof(ups->name) - 1);
        ups->is_closed = bp->is_closed;
        ups->skullrot = bp->skullrot;
        ups->has_zr_params = bp->has_zr_params;
        ups->zr_params = bp->zr_params;
        ups->next_node_id = bp->next_node_id;

        ups->node_count = bp->node_count;
        if (bp->node_count > 0 && bp->nodes) {
            ups->nodes = (BezierNode*)malloc(bp->node_count * sizeof(BezierNode));
            if (ups->nodes) {
                memcpy(ups->nodes, bp->nodes, bp->node_count * sizeof(BezierNode));
            } else {
                ups->node_count = 0;
            }
        } else {
            ups->nodes = NULL;
        }

        ups->span_count = bp->span_count;
        if (bp->span_count > 0 && bp->spans) {
            ups->spans = (CurveSpan*)malloc(bp->span_count * sizeof(CurveSpan));
            if (ups->spans) {
                memcpy(ups->spans, bp->spans, bp->span_count * sizeof(CurveSpan));
            } else {
                ups->span_count = 0;
            }
        } else {
            ups->spans = NULL;
        }
    }
}

/* Restore state from a memory snapshot */
static void restore_state(const UndoMemorySnapshot *snap, HWND hwnd_main) {
    if (!snap) return;

    /* 0. Release capture and cancel any in-progress interactive drags/modes */
    if (hwnd_main && GetCapture() == hwnd_main) ReleaseCapture();
    g_pen_drag_state = PEN_DRAG_NONE;
    g_obj_drag_state = OBJ_DRAG_NONE;
    g_var_dragging = false;
    g_drag_canvas_handle = CANVAS_HANDLE_NONE;
    g_adjusting_overlay_priority = false;
    g_placing_bgalpha_vector = false;
    g_editing_bgalpha_idx = -1;
    g_editing_prio_idx = -1;
    g_hovered_cutout_idx = -1;
    g_hovered_sprite_idx = -1;
    g_hovered_bgalpha_idx = -1;
    g_hovered_coin_idx = -1;
    g_frog_hovered = false;

    /* Clean up any in-progress placements or pick-ups */
    g_placing_frog = false;
    g_placing_coin = false;
    g_placing_cutout = false;
    g_placing_sprite = false;
    g_placing_bgalpha = false;
    g_picked_up_cutout = false;
    g_picked_up_sprite = false;
    g_picked_up_bgalpha = false;
    g_picked_up_coin = false;
    free_pending_cutout();
    free_pending_sprite();
    free_pending_bgalpha();
    if (g_btn_frog && IsWindow(g_btn_frog)) InvalidateRect(g_btn_frog, NULL, TRUE);
    if (g_btn_coin && IsWindow(g_btn_coin)) InvalidateRect(g_btn_coin, NULL, TRUE);
    if (g_btn_overlay && IsWindow(g_btn_overlay)) InvalidateRect(g_btn_overlay, NULL, TRUE);

    /* 1. Restore Canvas Settings */
    g_has_canvas = snap->has_canvas;
    strncpy(g_canvas_name, snap->canvas_name, sizeof(g_canvas_name) - 1);
    strncpy(g_canvas_title, snap->canvas_title, sizeof(g_canvas_title) - 1);
    if (snap->has_canvas && snap->canvas_w > 0 && snap->canvas_h > 0) {
        set_canvas_size(hwnd_main, snap->canvas_w, snap->canvas_h);
    } else {
        g_canvas_w = snap->canvas_w;
        g_canvas_h = snap->canvas_h;
    }
    strncpy(g_canvas_folder, snap->canvas_folder, sizeof(g_canvas_folder) - 1);
    g_level_difficulty = (LevelDifficulty)snap->level_difficulty;
    g_map_has_skullrot = snap->map_has_skullrot;
    g_map_skullrot = snap->map_skullrot;
    g_map_is_space = snap->map_is_space;
    g_curve_submode = (CurveSubMode)snap->curve_submode;

    /* 2. Restore Background Image */
    if (snap->has_bg_image && snap->bg_filepath[0] != '\0') {
        if (!g_has_bg_image || strcmp(g_canvas_img.filepath, snap->bg_filepath) != 0) {
            if (g_has_bg_image) {
                image_free(&g_canvas_img);
                g_has_bg_image = false;
            }
            if (image_load_from_file(snap->bg_filepath, &g_canvas_img)) {
                g_has_bg_image = true;
                strncpy(g_canvas_img.filepath, snap->bg_filepath, sizeof(g_canvas_img.filepath) - 1);
                strncpy(g_canvas_img.filename, snap->bg_filename, sizeof(g_canvas_img.filename) - 1);
                strncpy(g_canvas_img.display_name, snap->bg_display_name, sizeof(g_canvas_img.display_name) - 1);
            }
        }
    } else {
        if (g_has_bg_image) {
            image_free(&g_canvas_img);
            g_has_bg_image = false;
        }
    }

    /* 3. Restore Frog Element */
    g_has_frog = snap->has_frog;
    g_frog_gx  = snap->frog_gx;
    g_frog_gy  = snap->frog_gy;
    g_frog_fx  = snap->frog_has_subpixel ? snap->frog_fx : (float)snap->frog_gx;
    g_frog_fy  = snap->frog_has_subpixel ? snap->frog_fy : (float)snap->frog_gy;
    g_frog_sync_gx = g_frog_gx;
    g_frog_sync_gy = g_frog_gy;
    g_frog_has_subpixel = true;
    g_frog_selected = snap->frog_selected;
    if (g_has_frog && !g_has_frog_img) {
        load_frog_sprite();
    }

    /* 4. Restore Coins */
    g_treasure_point_count = snap->treasure_point_count;
    for (int i = 0; snap->treasure_points && i < snap->treasure_point_count && i < MAX_TREASURE_POINTS; ++i) {
        g_treasure_points[i] = snap->treasure_points[i];
    }
    if (g_treasure_point_count > 0 && !g_has_coin_img) {
        load_coin_sprite();
    }

    /* 5. Restore Cutouts */
    for (int i = 0; i < g_cutout_count; ++i) free_cutout(&g_cutouts[i]);
    g_cutout_count = snap->cutout_count;
    for (int i = 0; snap->cutouts && i < snap->cutout_count && i < MAX_CUTOUTS; ++i) {
        LevelCutout *co = &g_cutouts[i];
        memset(co, 0, sizeof(LevelCutout));
        co->x = snap->cutouts[i].x;
        co->y = snap->cutouts[i].y;
        co->pri = snap->cutouts[i].pri;
        co->xml_order = snap->cutouts[i].xml_order;
        co->blend_mode = snap->cutouts[i].blend_mode;
        co->selected = snap->cutouts[i].selected;
        strncpy(co->image_name, snap->cutouts[i].image_name, sizeof(co->image_name) - 1);
        strncpy(co->source_filepath, snap->cutouts[i].source_filepath, sizeof(co->source_filepath) - 1);
        strncpy(co->when_expr, snap->cutouts[i].when_expr, sizeof(co->when_expr) - 1);
        if (co->source_filepath[0] && GetFileAttributesA(co->source_filepath) != INVALID_FILE_ATTRIBUTES) {
            if (image_load_from_file(co->source_filepath, &co->img)) co->has_img = true;
        } else if (g_canvas_folder[0]) {
            resolve_cutout_image_in_folder(g_canvas_folder, co->image_name, &co->img);
        }
        if (co->has_img && snap->cutouts[i].w > 0 && snap->cutouts[i].h > 0) {
            if (co->img.width != snap->cutouts[i].w || co->img.height != snap->cutouts[i].h) {
                image_resize_in_place(&co->img, snap->cutouts[i].w, snap->cutouts[i].h);
            }
        }
        co->fx = snap->cutouts[i].has_subpixel_pos ? snap->cutouts[i].fx : (float)co->x;
        co->fy = snap->cutouts[i].has_subpixel_pos ? snap->cutouts[i].fy : (float)co->y;
        co->sync_x = co->x;
        co->sync_y = co->y;
        co->has_subpixel_pos = true;
        if (co->has_img) {
            co->fw = snap->cutouts[i].has_subpixel_size ? snap->cutouts[i].fw : (float)co->img.width;
            co->fh = snap->cutouts[i].has_subpixel_size ? snap->cutouts[i].fh : (float)co->img.height;
            co->sync_w = co->img.width;
            co->sync_h = co->img.height;
            co->has_subpixel_size = true;
        }
        cutout_generate_masks(co);
    }

    /* 6. Restore Sprites */
    for (int i = 0; i < g_sprite_count; ++i) free_sprite(&g_sprites[i]);
    g_sprite_count = snap->sprite_count;
    for (int i = 0; snap->sprites && i < snap->sprite_count && i < MAX_SPRITES; ++i) {
        LevelSprite *sp = &g_sprites[i];
        memset(sp, 0, sizeof(LevelSprite));
        sp->x = snap->sprites[i].x;
        sp->y = snap->sprites[i].y;
        sp->pri = snap->sprites[i].pri;
        sp->xml_order = snap->sprites[i].xml_order;
        sp->blend_mode = snap->sprites[i].blend_mode;
        sp->opacity = snap->sprites[i].opacity;
        sp->selected = snap->sprites[i].selected;
        strncpy(sp->image_name, snap->sprites[i].image_name, sizeof(sp->image_name) - 1);
        strncpy(sp->source_filepath, snap->sprites[i].source_filepath, sizeof(sp->source_filepath) - 1);
        strncpy(sp->when_expr, snap->sprites[i].when_expr, sizeof(sp->when_expr) - 1);
        if (sp->source_filepath[0] && GetFileAttributesA(sp->source_filepath) != INVALID_FILE_ATTRIBUTES) {
            if (image_load_from_file(sp->source_filepath, &sp->img)) sp->has_img = true;
        } else if (g_canvas_folder[0]) {
            resolve_sprite_image_in_folder(g_canvas_folder, sp->image_name, &sp->img);
        }
        if (sp->has_img && snap->sprites[i].w > 0 && snap->sprites[i].h > 0) {
            if (sp->img.width != snap->sprites[i].w || sp->img.height != snap->sprites[i].h) {
                image_resize_in_place(&sp->img, snap->sprites[i].w, snap->sprites[i].h);
            }
        }
        sp->fx = snap->sprites[i].has_subpixel_pos ? snap->sprites[i].fx : (float)sp->x;
        sp->fy = snap->sprites[i].has_subpixel_pos ? snap->sprites[i].fy : (float)sp->y;
        sp->sync_x = sp->x;
        sp->sync_y = sp->y;
        sp->has_subpixel_pos = true;
        if (sp->has_img) {
            sp->fw = snap->sprites[i].has_subpixel_size ? snap->sprites[i].fw : (float)sp->img.width;
            sp->fh = snap->sprites[i].has_subpixel_size ? snap->sprites[i].fh : (float)sp->img.height;
            sp->sync_w = sp->img.width;
            sp->sync_h = sp->img.height;
            sp->has_subpixel_size = true;
        }
    }

    /* 7. Restore Background Alphas */
    for (int i = 0; i < g_bg_alpha_count; ++i) free_bgalpha(&g_bg_alphas[i]);
    g_bg_alpha_count = snap->bg_alpha_count;
    for (int i = 0; snap->bg_alphas && i < snap->bg_alpha_count && i < MAX_BG_ALPHAS; ++i) {
        LevelBackgroundAlpha *ba = &g_bg_alphas[i];
        memset(ba, 0, sizeof(LevelBackgroundAlpha));
        ba->x = snap->bg_alphas[i].x;
        ba->y = snap->bg_alphas[i].y;
        ba->pri = snap->bg_alphas[i].pri;
        ba->vx = snap->bg_alphas[i].vx;
        ba->vy = snap->bg_alphas[i].vy;
        ba->selected = snap->bg_alphas[i].selected;
        strncpy(ba->image_name, snap->bg_alphas[i].image_name, sizeof(ba->image_name) - 1);
        strncpy(ba->source_filepath, snap->bg_alphas[i].source_filepath, sizeof(ba->source_filepath) - 1);
        strncpy(ba->when_expr, snap->bg_alphas[i].when_expr, sizeof(ba->when_expr) - 1);
        if (ba->source_filepath[0] && GetFileAttributesA(ba->source_filepath) != INVALID_FILE_ATTRIBUTES) {
            if (image_load_from_file(ba->source_filepath, &ba->img)) ba->has_img = true;
        } else if (g_canvas_folder[0]) {
            resolve_bgalpha_image_in_folder(g_canvas_folder, ba->image_name, &ba->img);
        }
        if (ba->has_img && snap->bg_alphas[i].w > 0 && snap->bg_alphas[i].h > 0) {
            if (ba->img.width != snap->bg_alphas[i].w || ba->img.height != snap->bg_alphas[i].h) {
                image_resize_in_place(&ba->img, snap->bg_alphas[i].w, snap->bg_alphas[i].h);
            }
        }
        ba->fx = snap->bg_alphas[i].has_subpixel_pos ? snap->bg_alphas[i].fx : (float)ba->x;
        ba->fy = snap->bg_alphas[i].has_subpixel_pos ? snap->bg_alphas[i].fy : (float)ba->y;
        ba->sync_x = ba->x;
        ba->sync_y = ba->y;
        ba->has_subpixel_pos = true;
        if (ba->has_img) {
            ba->fw = snap->bg_alphas[i].has_subpixel_size ? snap->bg_alphas[i].fw : (float)ba->img.width;
            ba->fh = snap->bg_alphas[i].has_subpixel_size ? snap->bg_alphas[i].fh : (float)ba->img.height;
            ba->sync_w = ba->img.width;
            ba->sync_h = ba->img.height;
            ba->has_subpixel_size = true;
        }
        bgalpha_generate_masks(ba);
    }

    /* Restore & Synchronize Overlay Editor State */
    sync_cutout_image_names();
    sync_sprite_image_names();
    sync_bgalpha_image_names();

    g_overlay_active_tab = snap->overlay_active_tab;
    g_overlay_current_prio = snap->overlay_current_prio;
    g_level_variant_count = 0;
    if (snap->level_variants && snap->level_variant_count > 0) {
        int n = snap->level_variant_count < MAX_LEVEL_VARIANTS ? snap->level_variant_count : MAX_LEVEL_VARIANTS;
        for (int i = 0; i < n; ++i) g_level_variants[i] = snap->level_variants[i];
        g_level_variant_count = n;
    }
    g_extravar_rule_count = 0;
    if (snap->extravar_rules && snap->extravar_rule_count > 0) {
        int n = snap->extravar_rule_count < MAX_EXTRAVAR_RULES ? snap->extravar_rule_count : MAX_EXTRAVAR_RULES;
        for (int i = 0; i < n; ++i) g_extravar_rules[i] = snap->extravar_rules[i];
        g_extravar_rule_count = n;
    }
    strncpy(g_active_edit_variant, snap->active_edit_variant, sizeof(g_active_edit_variant) - 1);
    g_active_edit_variant[sizeof(g_active_edit_variant) - 1] = '\0';
    g_selected_cutout_idx = (snap->cutout_count > 0 && snap->selected_cutout_idx >= 0 && snap->selected_cutout_idx < snap->cutout_count) ? snap->selected_cutout_idx : (snap->cutout_count > 0 ? 0 : -1);
    g_selected_sprite_idx = (snap->sprite_count > 0 && snap->selected_sprite_idx >= 0 && snap->selected_sprite_idx < snap->sprite_count) ? snap->selected_sprite_idx : (snap->sprite_count > 0 ? 0 : -1);
    g_selected_bgalpha_idx = (snap->bg_alpha_count > 0 && snap->selected_bgalpha_idx >= 0 && snap->selected_bgalpha_idx < snap->bg_alpha_count) ? snap->selected_bgalpha_idx : (snap->bg_alpha_count > 0 ? 0 : -1);

    if (g_edit_prio && IsWindow(g_edit_prio)) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
        g_in_prio_update = true;
        SetWindowTextA(g_edit_prio, buf);
        g_in_prio_update = false;
    }

    /* 8. Restore Bezier Paths and Nodes */
    for (int p = 0; p < g_path_count; ++p) {
        bezier_path_free(&g_paths[p]);
        memset(&g_paths[p], 0, sizeof(BezierPath));
    }
    g_path_count = snap->path_count;
    g_active_path_idx = snap->active_path_idx;
    g_active_node_idx = snap->active_node_idx;
    if (g_active_path_idx >= g_path_count) {
        g_active_path_idx = g_path_count - 1;
    }
    if (g_active_path_idx >= 0 && g_active_path_idx < g_path_count) {
        if (g_active_node_idx >= g_paths[g_active_path_idx].node_count) {
            g_active_node_idx = g_paths[g_active_path_idx].node_count - 1;
        }
    } else {
        g_active_path_idx = -1;
        g_active_node_idx = -1;
    }

    for (int p = 0; p < snap->path_count && p < MAX_PATHS; ++p) {
        const UndoPathSnapshot *src = &snap->paths[p];
        BezierPath *dst = &g_paths[p];
        bezier_path_init(dst, src->name);
        dst->is_closed = src->is_closed;
        dst->skullrot = src->skullrot;
        dst->has_zr_params = src->has_zr_params;
        dst->zr_params = src->zr_params;
        dst->next_node_id = src->next_node_id;

        if (src->node_count > 0 && src->nodes) {
            dst->nodes = (BezierNode*)malloc(src->node_count * sizeof(BezierNode));
            if (dst->nodes) {
                memcpy(dst->nodes, src->nodes, src->node_count * sizeof(BezierNode));
                dst->node_count = src->node_count;
                dst->node_capacity = src->node_count;
            }
        }
        if (src->span_count > 0 && src->spans) {
            dst->spans = (CurveSpan*)malloc(src->span_count * sizeof(CurveSpan));
            if (dst->spans) {
                memcpy(dst->spans, src->spans, src->span_count * sizeof(CurveSpan));
                dst->span_count = src->span_count;
                dst->span_capacity = src->span_count;
            }
        }
        path_cache_invalidate(dst);
        path_cache_update(dst);
    }

    /* 8b. Refresh active variant preview (bg / space / frog / curve) */
    zupather_refresh_active_variant_preview();

    /* 9. Synchronize Global UI Controls */
    sync_canvas_title_everywhere(g_canvas_title, NULL);
    sync_all_map_attr_edits_from_state();
    update_window_title();
    update_status_bar();

    if (hwnd_main && IsWindow(hwnd_main)) {
        InvalidateRect(hwnd_main, NULL, FALSE);
        UpdateWindow(hwnd_main);
    }
}

/* ========================================================================= */
/* Public API Implementation                                                 */
/* ========================================================================= */

void undo_redo_init(void) {
    undo_reset();
}

void undo_set_history_limit(int limit) {
    if (limit < 10) limit = 10;
    if (limit > MAX_UNDO_STACK) limit = MAX_UNDO_STACK;
    g_undo_limit = limit;
    while (s_undo_count > limit) {
        free_snapshot_memory(&s_stack[0]);
        memmove(&s_stack[0], &s_stack[1], (s_undo_count - 1) * sizeof(UndoMemorySnapshot));
        s_undo_count--;
        if (s_current_idx > 0) s_current_idx--;
    }
    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        undo_redo_update_menu(g_hwnd_main);
    }
}

void undo_reset(void) {
    for (int i = 0; i < s_undo_count; ++i) {
        free_snapshot_memory(&s_stack[i]);
    }
    s_undo_count = 0;
    s_current_idx = -1;
    s_saved_serial = 0;
    s_manual_dirty = false;
    g_picked_up_cutout = false;
    g_picked_up_sprite = false;
    g_picked_up_bgalpha = false;
    g_picked_up_coin = false;

    update_window_title();
    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        undo_redo_update_menu(g_hwnd_main);
    }
}

bool undo_is_dirty(void) {
    if (!g_has_canvas) return false;
    if (s_manual_dirty) return true;
    if (s_current_idx >= 0 && s_current_idx < s_undo_count) {
        return (s_saved_serial == 0 || s_stack[s_current_idx].serial != s_saved_serial);
    }
    return false;
}

void undo_mark_saved(void) {
    s_manual_dirty = false;
    if (s_current_idx >= 0 && s_current_idx < s_undo_count) {
        s_saved_serial = s_stack[s_current_idx].serial;
    } else if (g_has_canvas) {
        undo_ensure_baseline();
        if (s_current_idx >= 0 && s_current_idx < s_undo_count) {
            s_saved_serial = s_stack[s_current_idx].serial;
        }
    }
    update_window_title();
}

void undo_mark_dirty(void) {
    if (!g_has_canvas) return;
    if (!s_manual_dirty) {
        s_manual_dirty = true;
        update_window_title();
    }
}

void undo_ensure_baseline(void) {
    if (s_is_performing_undo_redo) return;
    if (s_undo_count == 0 && g_has_canvas) {
        capture_current_state(&s_stack[0], "Initial State");
        s_undo_count = 1;
        s_current_idx = 0;
        if (s_saved_serial == 0) {
            s_saved_serial = s_stack[0].serial;
        }
        update_window_title();
        if (g_hwnd_main && IsWindow(g_hwnd_main)) {
            undo_redo_update_menu(g_hwnd_main);
        }
    }
}

void undo_snapshot_capture(const char *action_name) {
    if (s_is_performing_undo_redo) return;

    /* Ensure baseline state 0 exists first */
    undo_ensure_baseline();

    /* If we rolled back with undo and then made a new edit, discard forward redo history */
    if (s_current_idx < s_undo_count - 1) {
        for (int i = s_current_idx + 1; i < s_undo_count; ++i) {
            free_snapshot_memory(&s_stack[i]);
        }
        s_undo_count = s_current_idx + 1;
    }

    int eff_limit = g_undo_limit;
    if (eff_limit < 10) eff_limit = 10;
    if (eff_limit > MAX_UNDO_STACK) eff_limit = MAX_UNDO_STACK;

    /* If stack reached capacity, slide oldest snapshot out */
    if (s_undo_count >= eff_limit) {
        free_snapshot_memory(&s_stack[0]);
        memmove(&s_stack[0], &s_stack[1], (s_undo_count - 1) * sizeof(UndoMemorySnapshot));
        s_undo_count = eff_limit - 1;
        s_current_idx = eff_limit - 2;
    }

    /* Record new snapshot */
    capture_current_state(&s_stack[s_undo_count], action_name);
    s_current_idx = s_undo_count;
    s_undo_count++;
    s_manual_dirty = false;

    update_window_title();
    if (g_hwnd_main && IsWindow(g_hwnd_main)) {
        undo_redo_update_menu(g_hwnd_main);
    }
}

bool undo_can_undo(void) {
    return (s_current_idx > 0);
}

bool undo_can_redo(void) {
    return (s_current_idx >= 0 && s_current_idx < s_undo_count - 1);
}

const char *undo_get_undo_name(void) {
    if (undo_can_undo()) {
        return s_stack[s_current_idx].action_name;
    }
    return NULL;
}

const char *undo_get_redo_name(void) {
    if (undo_can_redo()) {
        return s_stack[s_current_idx + 1].action_name;
    }
    return NULL;
}

bool undo_perform(HWND hwnd_main) {
    if (!undo_can_undo()) return false;

    s_is_performing_undo_redo = true;
    s_current_idx--;
    s_manual_dirty = false;
    restore_state(&s_stack[s_current_idx], hwnd_main);
    s_is_performing_undo_redo = false;

    update_window_title();
    undo_redo_update_menu(hwnd_main);
    return true;
}

bool undo_redo_perform(HWND hwnd_main) {
    if (!undo_can_redo()) return false;

    s_is_performing_undo_redo = true;
    s_current_idx++;
    s_manual_dirty = false;
    restore_state(&s_stack[s_current_idx], hwnd_main);
    s_is_performing_undo_redo = false;

    update_window_title();
    undo_redo_update_menu(hwnd_main);
    return true;
}

static MenuItemVisual s_history_visuals[MAX_UNDO_STACK + 4];

void undo_redo_populate_history_menu(HMENU hhistory) {
    if (!hhistory) return;

    /* 1. Clear all existing items in the submenu */
    while (GetMenuItemCount(hhistory) > 0) {
        DeleteMenu(hhistory, 0, MF_BYPOSITION);
    }

    /* 2. If no actions yet (only initial baseline state 0 or empty) */
    if (s_undo_count <= 1) {
        MenuItemVisual *v = &s_history_visuals[0];
        memset(v, 0, sizeof(*v));
        strncpy(v->name, "(No Action History)", sizeof(v->name) - 1);
        v->shortcut[0] = '\0';
        v->is_bold = false;
        v->is_separator = false;
        AppendMenuA(hhistory, MF_OWNERDRAW | MF_GRAYED, 0, (LPCSTR)v);
        return;
    }

    /* 3. Populate all actions from 1 to s_undo_count - 1 */
    int total_actions = s_undo_count - 1;
    for (int i = 1; i <= total_actions; ++i) {
        bool is_current_marker = (s_current_idx < s_undo_count - 1 && i == s_current_idx + 1);

        MenuItemVisual *v = &s_history_visuals[i];
        memset(v, 0, sizeof(*v));
        snprintf(v->name, sizeof(v->name), "%d. %s",
                 i,
                 s_stack[i].action_name[0] ? s_stack[i].action_name : "Action");
        v->shortcut[0] = '\0'; /* Removed Undo and Redo text on the right side */
        v->id = ID_MENU_ACTION_HISTORY_BASE + i;
        v->is_bold = is_current_marker; /* Distinct bold styling for checked current state */
        v->is_separator = false;
        v->hsubmenu = NULL;

        UINT flags = MF_OWNERDRAW;
        if (is_current_marker) {
            flags |= MF_CHECKED;
        } else {
            flags |= MF_UNCHECKED;
        }

        AppendMenuA(hhistory, flags, (UINT_PTR)v->id, (LPCSTR)v);
    }
}

bool undo_jump_to_index(int target_idx, HWND hwnd_main) {
    if (target_idx < 0 || target_idx >= s_undo_count) return false;
    if (target_idx == s_current_idx) return true;

    s_is_performing_undo_redo = true;
    s_current_idx = target_idx;
    s_manual_dirty = false;
    restore_state(&s_stack[s_current_idx], hwnd_main);
    s_is_performing_undo_redo = false;

    update_window_title();
    undo_redo_update_menu(hwnd_main);
    return true;
}

void undo_redo_update_menu(HWND hwnd_main) {
    if (!hwnd_main || !IsWindow(hwnd_main)) return;
    HMENU hmenu = GetMenu(hwnd_main);
    if (!hmenu) return;

    UINT u_flags = undo_can_undo() ? MF_ENABLED : MF_GRAYED;
    UINT r_flags = undo_can_redo() ? MF_ENABLED : MF_GRAYED;

    /* Update on root menu bar */
    EnableMenuItem(hmenu, ID_MENU_EDIT_UNDO, MF_BYCOMMAND | u_flags);
    EnableMenuItem(hmenu, ID_MENU_EDIT_REDO, MF_BYCOMMAND | r_flags);

    /* Search through all popups to guarantee submenus are updated */
    int count = GetMenuItemCount(hmenu);
    for (int i = 0; i < count; ++i) {
        HMENU sub = GetSubMenu(hmenu, i);
        if (sub) {
            EnableMenuItem(sub, ID_MENU_EDIT_UNDO, MF_BYCOMMAND | u_flags);
            EnableMenuItem(sub, ID_MENU_EDIT_REDO, MF_BYCOMMAND | r_flags);
        }
    }

    /* Refresh Action History Submenu if active */
    if (g_hmenu_action_history && IsMenu(g_hmenu_action_history)) {
        undo_redo_populate_history_menu(g_hmenu_action_history);
    }

    DrawMenuBar(hwnd_main);
}
