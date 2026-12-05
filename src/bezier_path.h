#ifndef BEZIER_PATH_H
#define BEZIER_PATH_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include <math.h>

#ifndef INFINITY
#define INFINITY (__builtin_inff())
#endif

#define CLAMP_MIN_DIST_PX 0.0f

/* Map clump value [-1.0 .. +1.0] to ball center-to-center pixel spacing:
 *   c <= -0.995 -> 0.0 px (Ball Trap / Practical Length = Inf [Testing])
 *   c =  0.0    -> 32.0 px (standard Zuma ball diameter)
 *   c >= +0.995 -> INFINITY (Teleport / Gaps = Inf)
 */
static inline float clamp_to_pixel_spacing(float c) {
    if (c >= 0.995f) return INFINITY;
    if (c <= -0.995f) return 0.0f;
    float d = 32.0f * (1.0f + c) / (1.0f - c);
    return (d < 0.0f) ? 0.0f : d;
}

/* Inverse mapping: pixel spacing D -> slider clump value [-1.0 .. +1.0] */
static inline float pixel_spacing_to_clamp(float d) {
    if (!isfinite(d) || d >= 12608.0f) return 1.0f;
    if (d <= 0.001f) return -1.0f;
    float c = (d - 32.0f) / (d + 32.0f);
    if (c < -0.994f) c = -0.994f;
    if (c > 0.994f) c = 0.994f;
    if (fabsf(c) < 0.001f) c = 0.0f;
    return c;
}

#ifndef _WIN32
#include <strings.h>
#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Node constraint type for vector editing */
typedef enum {
    NODE_CORNER = 0,    /* Sharp corner / no active handles */
    NODE_SMOOTH,        /* Collinear handles, independent lengths */
    NODE_SYMMETRIC,     /* Collinear handles, strictly equal lengths */
    NODE_CUSP           /* Independent / broken handles (Alt-drag) */
} BezierNodeType;

/* Single anchor node with unique monotonic ID (attributes removed) */
typedef struct {
    uint32_t id;            /* Monotonic stable node identifier */
    float x, y;             /* Anchor position in canvas world coordinates */
    float hin_x, hin_y;     /* Incoming handle offset relative to anchor (0,0 = inactive) */
    float hout_x, hout_y;   /* Outgoing handle offset relative to anchor (0,0 = inactive) */
    BezierNodeType type;    /* Handle constraint rule */
    bool selected;          /* UI selection state */
} BezierNode;

/* Attribute span defined parametrically along curve arc length */
typedef struct {
    uint32_t node_c_id;     /* Anchor ID for start reference */
    float off_c;            /* Distance forward from anchor C, >= 0 */
    uint32_t node_d_id;     /* Anchor ID for end reference */
    float off_d;            /* Distance backward from anchor D, >= 0 */
    uint8_t in_tunnel;      /* 0 or 1 */
    uint8_t priority;       /* 0 (underpass) or 1 (overpass) */
    float clamp_val;        /* [-1.0f .. 1.0f], default 0.0f */
    bool has_tunnel;        /* True if this span sets in_tunnel */
    bool has_prio;          /* True if this span sets priority */
    bool has_clamp;         /* True if this span sets clamp_val */
} CurveSpan;

/* Baked span cache for instantaneous O(1) sampling */
typedef struct {
    double s_c;
    double s_d;
    uint8_t tunnel;
    uint8_t prio;
    float clamp_val;
    bool has_tunnel;
    bool has_prio;
    bool has_clamp;
    bool active;            /* True if valid and width > 0 */
} BakedSpan;

/* Resampled point ready for runtime game engine or .dat serialization */
typedef struct {
    float x, y;
    float arc_s;            /* Arc-length position s along the continuous curve */
    bool in_tunnel;
    uint8_t priority;
    float clamp_val;
    bool is_teleport_bridge; /* True if step from (i-1) to (i) jumped across a teleport portal */
} ResampledPathPoint;

/* Single unified high-resolution path cache (tolerance 0.05 px) */
typedef struct {
    float *x;
    float *y;
    double *S;              /* Cumulative chord length at each vertex */
    int count;
    int capacity;
    double total_length;

    /* Anchor arc-length coordinates */
    double *node_s;         /* Arc-length position s of each anchor node */
    int node_count;

    /* Pre-baked span boundaries */
    BakedSpan *baked_spans;
    int baked_span_count;
    int baked_span_capacity;

    /* Pre-baked resampled waypoints for 60 FPS Level Preview & .dat export */
    ResampledPathPoint *resampled_pts;
    int resampled_count;

    bool is_dirty;
    bool resampled_dirty;
} PathCache;

/* Zuma's Revenge CURV embedded CurveDesc metadata (version 7..15) */
typedef struct {
    int32_t start_distance;
    int32_t unk_54;
    int32_t ball_repeat;
    int32_t max_single;
    int32_t num_colors;
    float   speed;
    int32_t danger_distance;
    float   accel_rate;
    float   max_speed;
    int32_t score_target;
    int32_t skull_rotation;
    int32_t last_skull_rotation; /* Memory-only UI helper (0..359) restored when toggling Fixed ON */
    int32_t zuma_back;
    int32_t zuma_slow;
    float   slow_factor;
    int32_t max_clump_size;
    int32_t num_powerups;
    int32_t powerup_freq[14];
    int32_t powerup_max_num[14];
    int32_t global_powerup_freq;
    uint8_t draw_curve;     /* Byte 0 (+0x110, v>=7): 1 in 202/202 retail .dat */
    uint8_t draw_tunnels;   /* Byte 1 (+0x10c, v>=7): 1 in 202/202 retail .dat */
    uint8_t destroy_all;    /* Byte 2 (+0x10d, v>=7): 1 = Must clear all balls after ZUMA! (retail 202/202); 0 = Auto-explode on ZUMA! */
    uint8_t draw_pit;       /* Byte 3 (+0x10e, v>8):  1 = Draw skull pit (retail 198/202); 0 = Hide skull (City4-2, Coast10-2) */
    uint8_t die_at_end;     /* Byte 4 (+0x10f, v>9):  1 = Lose life at skull pit (retail 202/202); 0 = Invincible */
    uint8_t small_ver;      /* Header byte at offset 8 (CurveData+0x111, v>=8): 0 or 1 in retail .dat */
} ZrCurveParams;

typedef enum {
    ZR_DIFF_PRESET_CUSTOM = -1,
    ZR_DIFF_PRESET_EASY   = 0,
    ZR_DIFF_PRESET_NORMAL = 1,
    ZR_DIFF_PRESET_HARD   = 2,
    ZR_DIFF_PRESET_IRON   = 3
} ZrDiffPreset;

void zr_curve_params_init_defaults(ZrCurveParams *p);
void zr_curve_params_set_powerup_tier(ZrCurveParams *p, int tier);
int  zr_curve_params_get_powerup_tier(const ZrCurveParams *p);
void zr_curve_params_apply_preset(ZrCurveParams *p, ZrDiffPreset preset);
ZrDiffPreset zr_curve_params_detect_preset(const ZrCurveParams *p);

/* Convert between Zuma's Revenge CurveDesc skull_rotation (CCW + 180 deg offset; 180 = upright, -1 = auto)
 * and ZuPather / Zuma Deluxe skullrot (CW degrees from upright; 0 = upright, -1 = auto). */
static inline int32_t zr_skull_rot_to_zp(int32_t zr_deg) {
    if (zr_deg < 0) return -1;
    int m = ((int)(zr_deg % 360) + 360) % 360;
    return (int32_t)((180 - m + 360) % 360);
}

static inline int32_t zp_skull_rot_to_zr(int32_t zp_deg) {
    if (zp_deg < 0) return -1;
    int m = ((int)(zp_deg % 360) + 360) % 360;
    return (int32_t)((180 - m + 360) % 360);
}

/* Complete Bezier path definition */
typedef struct {
    char name[64];          /* Curve identifier (e.g. "coaster", "curve2") */
    BezierNode *nodes;
    int node_count;
    int node_capacity;
    bool is_closed;
    int skullrot;           /* Skull rotation in degrees (-1 = auto from path end tangent) */

    /* Optional Zuma's Revenge CURV metadata (preserved across import/export/undo/.zupath) */
    bool has_zr_params;
    ZrCurveParams zr_params;

    /* Monotonic ID generator for nodes */
    uint32_t next_node_id;

    /* Dynamic Attribute Spans (Painter's Algorithm Precedence) */
    CurveSpan *spans;
    int span_count;
    int span_capacity;

    /* Unified High-Resolution Polyline Cache */
    PathCache cache;
} BezierPath;

/* Path management functions */
void bezier_path_init(BezierPath *path, const char *name);
void bezier_path_free(BezierPath *path);
void bezier_path_clear(BezierPath *path);
bool bezier_path_add_node(BezierPath *path, const BezierNode *node);
bool bezier_path_insert_node(BezierPath *path, int index, const BezierNode *node);
bool bezier_path_remove_node(BezierPath *path, int index);
bool bezier_path_split_segment(BezierPath *path, int seg_idx, float t);
int  bezier_path_find_node_by_id(const BezierPath *path, uint32_t id);

/* Track transformation and topology operations */
bool bezier_path_reverse(BezierPath *path);
bool bezier_path_split_at_node(BezierPath *orig_path, int split_node_idx, BezierPath *out_new_path);
bool bezier_path_join_paths(BezierPath *path_a, int endpoint_a, BezierPath *path_b, int endpoint_b);

/* Span management functions */
bool bezier_path_add_span(BezierPath *path, const CurveSpan *span);
bool bezier_path_remove_span(BezierPath *path, int index);
void bezier_path_clear_spans(BezierPath *path);
void bezier_path_prune_collapsed_spans(BezierPath *path);
bool bezier_path_add_span_from_s(
    BezierPath *path,
    double s_start,
    double s_end,
    bool has_tunnel,
    uint8_t in_tunnel,
    bool has_prio,
    uint8_t priority
);
bool bezier_path_add_span_from_s_ex(
    BezierPath *path,
    double s_start,
    double s_end,
    bool has_tunnel,
    uint8_t in_tunnel,
    bool has_prio,
    uint8_t priority,
    bool has_clamp,
    float clamp_val
);

/* Attribute evaluation */
void bezier_path_attrs_at(BezierPath *path, double s, uint8_t *out_tunnel, uint8_t *out_priority);
void bezier_path_cache_attrs_at(const PathCache *cache, double s, uint8_t *out_tunnel, uint8_t *out_priority);
void bezier_path_attrs_ex(BezierPath *path, double s, uint8_t *out_tunnel, uint8_t *out_priority, float *out_clamp);
void bezier_path_cache_attrs_ex(const PathCache *cache, double s, uint8_t *out_tunnel, uint8_t *out_priority, float *out_clamp);

/* Locality window projection for Variable Mode 1D drag */
double project_s_window(
    BezierPath *path,
    float px, float py,
    double s_prev,
    double window_px,
    double *out_dist_sq
);

/* Path cache operations */
void path_cache_init(PathCache *cache);
void path_cache_free(PathCache *cache);
void path_cache_invalidate(BezierPath *path);
bool path_cache_update(BezierPath *path);
bool path_cache_ensure_resampled(BezierPath *path);

/* Handle alignment & conversion helpers */
void bezier_node_update_handles(BezierNode *node, bool out_was_dragged);
void bezier_node_make_corner(BezierNode *node);
void bezier_path_make_corner_node(BezierPath *path, int index);
void bezier_path_smooth_node(BezierPath *path, int index);

/* Conversion between Catmull-Rom control points and Cubic Bezier handles */
/* alpha: 0.0 = Uniform (Zuma Deluxe default), 0.5 = Centripetal, 1.0 = Chordal */
void catmull_rom_to_bezier(
    float p0x, float p0y,
    float p1x, float p1y,
    float p2x, float p2y,
    float p3x, float p3y,
    float alpha,
    float *out_b1x, float *out_b1y,
    float *out_b2x, float *out_b2y
);

/* Curve flattening & 1.0 px arc-length resampling */
ResampledPathPoint* bezier_path_resample(
    BezierPath *path,
    double step_size,          /* 1.0 px for standard Zuma Deluxe engine */
    double flatten_tolerance,  /* 0.05 px for export, ~0.3 / zoom for preview */
    int *out_point_count
);

/* File I/O: Zuma Deluxe Binary CURV (.dat) */
typedef enum {
    DAT_ERR_OK = 0,
    DAT_ERR_INVALID_PARAM,
    DAT_ERR_FILE_NOT_FOUND,
    DAT_ERR_INVALID_MAGIC,          /* Not "CURV" magic */
    DAT_ERR_UNSUPPORTED_VERSION,    /* Version is not 1 or 2 */
    DAT_ERR_INVALID_EDIT_TYPE,      /* Edit type is not 1 */
    DAT_ERR_INVALID_CP_COUNT,       /* Control points < 2 or buffer size mismatch */
    DAT_ERR_READ_CP_FAILED,         /* Corrupted control points payload */
    DAT_ERR_ALLOC_FAILED
} DatImportError;

const char* dat_import_error_to_string(DatImportError err);

/* Extreme dynamics / testing checkers */
#define ZPV1_FLAG_TELEPORT 0x80

bool bezier_path_has_zero_clump_trap(const BezierPath *path);
bool bezier_path_has_full_path_teleport(const BezierPath *path);
bool bezier_path_has_teleport(const BezierPath *path);
bool bezier_path_has_extended_loose(const BezierPath *path);

bool bezier_path_export_dat(
    BezierPath *path,
    const char *out_filepath
);

bool bezier_path_export_zr_dat(
    BezierPath *path,
    const char *out_filepath
);

bool bezier_paths_export_zr_dat_chained(
    BezierPath *paths,
    int path_count,
    const char *out_filepath
);

bool bezier_path_import_dat_full(
    BezierPath *path,
    const char *in_filepath,
    float alpha, /* 0.0 = uniform */
    bool *out_is_zr,
    DatImportError *out_error
);

bool bezier_path_import_dat_ex(
    BezierPath *path,
    const char *in_filepath,
    float alpha, /* 0.0 = uniform */
    DatImportError *out_error
);

bool bezier_path_import_dat(
    BezierPath *path,
    const char *in_filepath,
    float alpha /* 0.0 = uniform */
);

/* File I/O: Zuma Curve Editor Text Path (.txt) */
bool bezier_path_import_zce_txt(
    BezierPath *path,
    const char *in_filepath,
    float alpha,
    bool *out_is_zr,
    DatImportError *out_error
);

bool bezier_paths_export_zce_txt(
    BezierPath *paths,
    int path_count,
    const char *out_filepath,
    bool as_zr
);

/* File I/O: ZuPather Sidecar (.zupath) */
bool bezier_path_save_zupath(
    const BezierPath *paths,
    int path_count,
    const char *out_filepath
);

bool bezier_path_load_zupath(
    BezierPath **out_paths,
    int *out_path_count,
    const char *in_filepath
);

#ifdef __cplusplus
}
#endif

#endif /* BEZIER_PATH_H */
