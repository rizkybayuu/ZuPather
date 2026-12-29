#include "bezier_path.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
#include "compat/common/win32_posix_shim.h"
#endif

static void zp_fmt_c_float(char *out, size_t out_sz, double val, int prec) {
    if (!out || out_sz == 0) return;
    char fmt[16];
    snprintf(fmt, sizeof(fmt), "%%.%df", prec);
    snprintf(out, out_sz, fmt, val);
    for (char *c = out; *c; ++c) {
        if (*c == ',') *c = '.';
    }
    char *dot = strchr(out, '.');
    if (dot) {
        char *end = out + strlen(out) - 1;
        while (end > dot + 1 && *end == '0') {
            *end-- = '\0';
        }
    }
    if (strcmp(out, "-0.0") == 0) {
        snprintf(out, out_sz, "0.0");
    }
}

static bool zp_parse_c_double(const char *s, double *out) {
    if (!s || !out) return false;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s) return false;
    char buf[64];
    size_t i = 0;
    while (s[i] && !isspace((unsigned char)s[i]) && i + 1 < sizeof(buf)) {
        buf[i] = (s[i] == ',') ? '.' : s[i];
        i++;
    }
    buf[i] = '\0';
    char *endp = NULL;
    double v = strtod(buf, &endp);
    if (endp == buf || *endp != '\0') return false;
    *out = v;
    return true;
}

static bool zp_atomic_replace_file(const char *tmp_filepath, const char *out_filepath) {
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
    if (!MoveFileExA(tmp_filepath, out_filepath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        remove(tmp_filepath);
        return false;
    }
    return true;
#else
    remove(out_filepath);
    if (rename(tmp_filepath, out_filepath) != 0) {
        remove(tmp_filepath);
        return false;
    }
    return true;
#endif
}

void zr_curve_params_set_powerup_tier(ZrCurveParams *p, int tier) {
    if (!p) return;
    static const int k_basic4[4] = { 0, 1, 2, 3 };
    static const int k_std7[7]   = { 0, 1, 2, 3, 7, 8, 9 };
    p->num_powerups = 14;
    for (int i = 0; i < 14; ++i) {
        p->powerup_freq[i] = 0;
        p->powerup_max_num[i] = 100000000;
    }
    if (tier <= 0) return;
    if (tier == 1) {
        for (int i = 0; i < 4; ++i) {
            int idx = k_basic4[i];
            p->powerup_freq[idx] = 100;
            p->powerup_max_num[idx] = 100000000;
        }
        return;
    }
    for (int i = 0; i < 7; ++i) {
        int idx = k_std7[i];
        p->powerup_freq[idx] = 100;
        p->powerup_max_num[idx] = 100000000;
    }
    if (tier == 2) {
        p->powerup_max_num[7] = 2;
        p->powerup_max_num[8] = 1;
    }
}

int zr_curve_params_get_powerup_tier(const ZrCurveParams *p) {
    if (!p) return 0;
    bool any_on = false;
    bool basic_mask = true;
    bool std7_mask = true;
    for (int i = 0; i < 14; ++i) {
        bool on = (p->powerup_freq[i] > 0);
        if (on) any_on = true;
        bool in_basic4 = (i >= 0 && i <= 3);
        bool in_std7   = ((i >= 0 && i <= 3) || (i >= 7 && i <= 9));
        if (on != in_basic4) basic_mask = false;
        if (on != in_std7)   std7_mask = false;
    }
    if (!any_on) return 0;
    if (basic_mask) return 1;
    if (std7_mask) {
        return (p->powerup_max_num[7] <= 5 || p->powerup_max_num[8] <= 5) ? 2 : 3;
    }
    return -1;
}

void zr_curve_params_apply_preset(ZrCurveParams *p, ZrDiffPreset preset) {
    if (!p) return;
    int32_t saved_rot = p->skull_rotation;
    int32_t saved_last_rot = (p->last_skull_rotation >= 0 && p->last_skull_rotation < 360)
                           ? p->last_skull_rotation
                           : ((saved_rot >= 0) ? (((saved_rot % 360) + 360) % 360) : 180);
    uint8_t saved_sv  = p->small_ver;
    memset(p, 0, sizeof(*p));
    p->unk_54 = 0;
    p->accel_rate = 0.0f;
    p->max_speed = 100.0f;
    p->skull_rotation = saved_rot;
    p->last_skull_rotation = saved_last_rot;
    p->small_ver = saved_sv;
    p->draw_curve = 1;
    p->draw_tunnels = 1;
    p->destroy_all = 1; /* Binary 1 = must clear remaining balls after ZUMA! (retail 202/202); 0 = auto-explode */
    p->draw_pit = 1;
    p->die_at_end = 1;

    switch (preset) {
        case ZR_DIFF_PRESET_EASY:
            p->speed = 0.50f;
            p->num_colors = 4;
            p->score_target = 1250;
            p->ball_repeat = 45;
            p->max_single = 2;
            p->max_clump_size = 6;
            p->start_distance = 65;
            p->danger_distance = 200;
            p->zuma_back = 300;
            p->zuma_slow = 1100;
            p->slow_factor = 4.0f;
            p->global_powerup_freq = 600;
            zr_curve_params_set_powerup_tier(p, 1);
            break;
        case ZR_DIFF_PRESET_HARD:
            p->speed = 0.90f;
            p->num_colors = 6;
            p->score_target = 4650;
            p->ball_repeat = 35;
            p->max_single = 8;
            p->max_clump_size = 3;
            p->start_distance = 55;
            p->danger_distance = 200;
            p->zuma_back = 550;
            p->zuma_slow = 1000;
            p->slow_factor = 3.4f;
            p->global_powerup_freq = 650;
            zr_curve_params_set_powerup_tier(p, 3);
            break;
        case ZR_DIFF_PRESET_IRON:
            p->speed = 0.90f;
            p->num_colors = 6;
            p->score_target = 5000;
            p->ball_repeat = 35;
            p->max_single = 10;
            p->max_clump_size = 3;
            p->start_distance = 55;
            p->danger_distance = 150;
            p->zuma_back = 300;
            p->zuma_slow = 1100;
            p->slow_factor = 3.5f;
            p->global_powerup_freq = 600;
            zr_curve_params_set_powerup_tier(p, 3);
            break;
        case ZR_DIFF_PRESET_NORMAL:
        default:
            p->speed = 0.85f;
            p->num_colors = 5;
            p->score_target = 4600;
            p->ball_repeat = 39;
            p->max_single = 7;
            p->max_clump_size = 4;
            p->start_distance = 55;
            p->danger_distance = 200;
            p->zuma_back = 450;
            p->zuma_slow = 1100;
            p->slow_factor = 3.8f;
            p->global_powerup_freq = 550;
            zr_curve_params_set_powerup_tier(p, 2);
            break;
    }
}

ZrDiffPreset zr_curve_params_detect_preset(const ZrCurveParams *p) {
    if (!p) return ZR_DIFF_PRESET_CUSTOM;
    static const ZrDiffPreset presets[4] = {
        ZR_DIFF_PRESET_EASY, ZR_DIFF_PRESET_NORMAL, ZR_DIFF_PRESET_HARD, ZR_DIFF_PRESET_IRON
    };
    int tier = zr_curve_params_get_powerup_tier(p);
    for (int i = 0; i < 4; ++i) {
        ZrCurveParams ref;
        ref.skull_rotation = p->skull_rotation;
        ref.last_skull_rotation = p->last_skull_rotation;
        ref.small_ver = p->small_ver;
        zr_curve_params_apply_preset(&ref, presets[i]);
        if (fabsf(p->speed - ref.speed) < 0.005f &&
            p->num_colors == ref.num_colors &&
            p->score_target == ref.score_target &&
            p->ball_repeat == ref.ball_repeat &&
            p->max_single == ref.max_single &&
            p->max_clump_size == ref.max_clump_size &&
            p->start_distance == ref.start_distance &&
            p->danger_distance == ref.danger_distance &&
            p->zuma_back == ref.zuma_back &&
            p->zuma_slow == ref.zuma_slow &&
            fabsf(p->slow_factor - ref.slow_factor) < 0.01f &&
            p->global_powerup_freq == ref.global_powerup_freq &&
            tier == zr_curve_params_get_powerup_tier(&ref)) {
            return presets[i];
        }
    }
    return ZR_DIFF_PRESET_CUSTOM;
}

void zr_curve_params_init_defaults(ZrCurveParams *p) {
    if (!p) return;
    p->skull_rotation = -1;
    p->last_skull_rotation = 180;
    p->small_ver = 0;
    zr_curve_params_apply_preset(p, ZR_DIFF_PRESET_NORMAL);
}

/* Initialize empty Bezier path */
/* Initialize empty PathCache */
void path_cache_init(PathCache *cache) {
    if (!cache) return;
    cache->x = NULL;
    cache->y = NULL;
    cache->S = NULL;
    cache->count = 0;
    cache->capacity = 0;
    cache->total_length = 0.0;
    cache->node_s = NULL;
    cache->node_count = 0;
    cache->baked_spans = NULL;
    cache->baked_span_count = 0;
    cache->baked_span_capacity = 0;
    cache->resampled_pts = NULL;
    cache->resampled_count = 0;
    cache->is_dirty = true;
    cache->resampled_dirty = true;
}

/* Free PathCache memory */
void path_cache_free(PathCache *cache) {
    if (!cache) return;
    if (cache->x) free(cache->x);
    if (cache->y) free(cache->y);
    if (cache->S) free(cache->S);
    if (cache->node_s) free(cache->node_s);
    if (cache->baked_spans) free(cache->baked_spans);
    if (cache->resampled_pts) free(cache->resampled_pts);
    cache->x = NULL;
    cache->y = NULL;
    cache->S = NULL;
    cache->node_s = NULL;
    cache->baked_spans = NULL;
    cache->resampled_pts = NULL;
    cache->count = 0;
    cache->capacity = 0;
    cache->total_length = 0.0;
    cache->node_count = 0;
    cache->baked_span_count = 0;
    cache->baked_span_capacity = 0;
    cache->resampled_count = 0;
    cache->is_dirty = true;
    cache->resampled_dirty = true;
}

/* Invalidate cache on geometry changes */
extern char g_active_skin_curve_name[64];
extern bool g_active_skin_curve_dirty;
extern char g_active_edit_variant[64];
void path_cache_invalidate(BezierPath *path) {
    if (!path) return;
    path->cache.is_dirty = true;
    path->cache.resampled_dirty = true;
    if (g_active_edit_variant[0] && g_active_skin_curve_name[0] &&
        path->name[0] && _stricmp(path->name, g_active_skin_curve_name) == 0) {
        g_active_skin_curve_dirty = true;
    }
}

/* Initialize empty Bezier path */
void bezier_path_init(BezierPath *path, const char *name) {
    if (!path) return;
    memset(path, 0, sizeof(BezierPath));
    if (name && name[0]) {
        snprintf(path->name, sizeof(path->name), "%s", name);
    } else {
        snprintf(path->name, sizeof(path->name), "curve");
    }
    path->next_node_id = 1;
    path->skullrot = -1;
    path->has_zr_params = false;
    zr_curve_params_init_defaults(&path->zr_params);
    path->spans = NULL;
    path->span_count = 0;
    path->span_capacity = 0;
    path_cache_init(&path->cache);
}

/* Free path memory */
void bezier_path_free(BezierPath *path) {
    if (!path) return;
    if (path->nodes) {
        free(path->nodes);
        path->nodes = NULL;
    }
    if (path->spans) {
        free(path->spans);
        path->spans = NULL;
    }
    path->node_count = 0;
    path->node_capacity = 0;
    path->span_count = 0;
    path->span_capacity = 0;
    path_cache_free(&path->cache);
}

/* Clear nodes without deallocating buffer */
void bezier_path_clear(BezierPath *path) {
    if (!path) return;
    path->node_count = 0;
    path->span_count = 0;
    path->skullrot = -1;
    path->has_zr_params = false;
    zr_curve_params_init_defaults(&path->zr_params);
    path_cache_invalidate(path);
}

/* Find node index by stable monotonic ID */
int bezier_path_find_node_by_id(const BezierPath *path, uint32_t id) {
    if (!path || id == 0) return -1;
    for (int i = 0; i < path->node_count; ++i) {
        if (path->nodes[i].id == id) return i;
    }
    return -1;
}

/* Add node to end of path */
bool bezier_path_add_node(BezierPath *path, const BezierNode *node) {
    if (!path || !node) return false;
    if (path->node_count >= path->node_capacity) {
        int new_cap = path->node_capacity == 0 ? 16 : path->node_capacity * 2;
        while (new_cap <= path->node_count) {
            new_cap *= 2;
        }
        BezierNode *new_arr = (BezierNode*)realloc(path->nodes, new_cap * sizeof(BezierNode));
        if (!new_arr) return false;
        path->nodes = new_arr;
        path->node_capacity = new_cap;
    }
    BezierNode n = *node;
    if (n.id == 0) {
        n.id = path->next_node_id++;
    } else if (n.id >= path->next_node_id) {
        path->next_node_id = n.id + 1;
    }
    path->nodes[path->node_count++] = n;
    path_cache_invalidate(path);
    return true;
}

/* Insert node at specified index */
bool bezier_path_insert_node(BezierPath *path, int index, const BezierNode *node) {
    if (!path || !node || index < 0 || index > path->node_count) return false;
    if (path->node_count >= path->node_capacity) {
        int new_cap = path->node_capacity == 0 ? 16 : path->node_capacity * 2;
        while (new_cap <= path->node_count) {
            new_cap *= 2;
        }
        BezierNode *new_arr = (BezierNode*)realloc(path->nodes, new_cap * sizeof(BezierNode));
        if (!new_arr) return false;
        path->nodes = new_arr;
        path->node_capacity = new_cap;
    }
    for (int i = path->node_count; i > index; --i) {
        path->nodes[i] = path->nodes[i - 1];
    }
    BezierNode n = *node;
    if (n.id == 0) {
        n.id = path->next_node_id++;
    } else if (n.id >= path->next_node_id) {
        path->next_node_id = n.id + 1;
    }
    path->nodes[index] = n;
    path->node_count++;
    path_cache_invalidate(path);
    return true;
}

/* Remove node at index with symmetrical re-anchoring of attribute spans */
bool bezier_path_remove_node(BezierPath *path, int index) {
    if (!path || index < 0 || index >= path->node_count) return false;

    /* Ensure cache is up-to-date to read node_s arc lengths before deletion */
    if (path->node_count >= 2) {
        path_cache_update(path);
    }

    uint32_t del_id = path->nodes[index].id;
    double del_s = (path->cache.node_s && index < path->cache.node_count) ? path->cache.node_s[index] : 0.0;

    /* Symmetrical Re-Anchoring: Spans referencing del_id are preserved */
    for (int s = 0; s < path->span_count; ++s) {
        CurveSpan *sp = &path->spans[s];
        if (sp->node_c_id == del_id) {
            if (index > 0) {
                uint32_t prev_id = path->nodes[index - 1].id;
                double prev_s = path->cache.node_s ? path->cache.node_s[index - 1] : 0.0;
                double seg_len = del_s - prev_s;
                sp->node_c_id = prev_id;
                sp->off_c += (float)seg_len;
            } else if (path->node_count > 1) {
                uint32_t next_id = path->nodes[1].id;
                double next_s = path->cache.node_s ? path->cache.node_s[1] : 0.0;
                double seg_len = next_s - del_s;
                sp->node_c_id = next_id;
                sp->off_c = (float)fmax(0.0, (double)sp->off_c - seg_len);
            }
        }
        if (sp->node_d_id == del_id) {
            if (index + 1 < path->node_count) {
                uint32_t next_id = path->nodes[index + 1].id;
                double next_s = path->cache.node_s ? path->cache.node_s[index + 1] : 0.0;
                double seg_len = next_s - del_s;
                sp->node_d_id = next_id;
                sp->off_d += (float)seg_len;
            } else if (index > 0) {
                uint32_t prev_id = path->nodes[index - 1].id;
                double prev_s = path->cache.node_s ? path->cache.node_s[index - 1] : 0.0;
                double seg_len = del_s - prev_s;
                sp->node_d_id = prev_id;
                sp->off_d = (float)fmax(0.0, (double)sp->off_d - seg_len);
            }
        }
    }

    for (int i = index; i < path->node_count - 1; ++i) {
        path->nodes[i] = path->nodes[i + 1];
    }
    path->node_count--;
    path_cache_invalidate(path);
    return true;
}

/* Split bezier segment seg_idx at parameter t using De Casteljau subdivision */
bool bezier_path_split_segment(BezierPath *path, int seg_idx, float t) {
    if (!path || seg_idx < 0) return false;
    int max_seg = path->is_closed ? path->node_count : (path->node_count - 1);
    if (seg_idx >= max_seg) return false;
    if (t <= 0.001f || t >= 0.999f) return false;

    /* Record existing spans before splitting */
    path_cache_update(path);
    int num_spans = path->span_count;
    typedef struct {
        double s_c, s_d;
        uint8_t tun, prio;
        bool has_tun, has_prio;
        bool has_clamp;
        float clamp_val;
    } TempSpan;
    TempSpan *saved = NULL;
    if (num_spans > 0 && path->cache.baked_spans) {
        saved = (TempSpan*)malloc(num_spans * sizeof(TempSpan));
        if (saved) {
            for (int k = 0; k < num_spans; ++k) {
                BakedSpan *b = &path->cache.baked_spans[k];
                saved[k].s_c = b->s_c;
                saved[k].s_d = b->s_d;
                saved[k].tun = b->tunnel;
                saved[k].prio = b->prio;
                saved[k].has_tun = b->has_tunnel;
                saved[k].has_prio = b->has_prio;
                saved[k].has_clamp = b->has_clamp;
                saved[k].clamp_val = b->clamp_val;
            }
        }
    }

    bool is_closing_seg = (path->is_closed && seg_idx == path->node_count - 1);
    BezierNode *n0 = &path->nodes[seg_idx];
    BezierNode *n1 = is_closing_seg ? &path->nodes[0] : &path->nodes[seg_idx + 1];

    float p0x = n0->x;
    float p0y = n0->y;
    float p1x = n0->x + n0->hout_x;
    float p1y = n0->y + n0->hout_y;
    float p2x = n1->x + n1->hin_x;
    float p2y = n1->y + n1->hin_y;
    float p3x = n1->x;
    float p3y = n1->y;

    float it = 1.0f - t;
    float p01_x = it * p0x + t * p1x;
    float p01_y = it * p0y + t * p1y;
    float p12_x = it * p1x + t * p2x;
    float p12_y = it * p1y + t * p2y;
    float p23_x = it * p2x + t * p3x;
    float p23_y = it * p2y + t * p3y;

    float p012_x = it * p01_x + t * p12_x;
    float p012_y = it * p01_y + t * p12_y;
    float p123_x = it * p12_x + t * p23_x;
    float p123_y = it * p12_y + t * p23_y;

    float split_x = it * p012_x + t * p123_x;
    float split_y = it * p012_y + t * p123_y;

    /* Update n0 outgoing handle */
    n0->hout_x = p01_x - p0x;
    n0->hout_y = p01_y - p0y;

    /* New split node */
    BezierNode new_node;
    memset(&new_node, 0, sizeof(BezierNode));
    new_node.x = split_x;
    new_node.y = split_y;
    new_node.hin_x = p012_x - split_x;
    new_node.hin_y = p012_y - split_y;
    new_node.hout_x = p123_x - split_x;
    new_node.hout_y = p123_y - split_y;
    new_node.type = NODE_SMOOTH;

    /* Insert new node into path at index seg_idx + 1 */
    if (!bezier_path_insert_node(path, seg_idx + 1, &new_node)) {
        if (saved) free(saved);
        return false;
    }

    /* Update succeeding node incoming handle */
    if (is_closing_seg) {
        path->nodes[0].hin_x = p23_x - p3x;
        path->nodes[0].hin_y = p23_y - p3y;
    } else {
        path->nodes[seg_idx + 2].hin_x = p23_x - p3x;
        path->nodes[seg_idx + 2].hin_y = p23_y - p3y;
    }

    /* Reconstruct spans partitioned across new segments */
    path->span_count = 0;
    path_cache_invalidate(path);
    path_cache_update(path);
    if (saved) {
        for (int k = 0; k < num_spans; ++k) {
            if (saved[k].s_d > saved[k].s_c + 0.5) {
                bezier_path_add_span_from_s_ex(
                    path, saved[k].s_c, saved[k].s_d,
                    saved[k].has_tun, saved[k].tun,
                    saved[k].has_prio, saved[k].prio,
                    saved[k].has_clamp, saved[k].clamp_val
                );
            }
        }
        free(saved);
    }

    path_cache_invalidate(path);
    return true;
}

/* Reverse track node order, swap handles, and transpose attribute spans */
bool bezier_path_reverse(BezierPath *path) {
    if (!path || path->node_count < 2) return false;

    path_cache_update(path);
    double total_L = path->cache.total_length;

    /* 1. Record existing spans before reversing */
    int num_spans = path->span_count;
    typedef struct {
        double s_c, s_d;
        uint8_t tun, prio;
        bool has_tun, has_prio;
        bool has_clamp;
        float clamp_val;
    } TempSpan;
    TempSpan *saved = NULL;
    if (num_spans > 0 && path->cache.baked_spans) {
        saved = (TempSpan*)malloc(num_spans * sizeof(TempSpan));
        if (saved) {
            for (int k = 0; k < num_spans; ++k) {
                BakedSpan *b = &path->cache.baked_spans[k];
                saved[k].s_c = b->s_c;
                saved[k].s_d = b->s_d;
                saved[k].tun = b->tunnel;
                saved[k].prio = b->prio;
                saved[k].has_tun = b->has_tunnel;
                saved[k].has_prio = b->has_prio;
                saved[k].has_clamp = b->has_clamp;
                saved[k].clamp_val = b->clamp_val;
            }
        }
    }

    /* 2. Reverse nodes order: 0 <-> N-1 */
    int n = path->node_count;
    for (int i = 0; i < n / 2; ++i) {
        BezierNode tmp = path->nodes[i];
        path->nodes[i] = path->nodes[n - 1 - i];
        path->nodes[n - 1 - i] = tmp;
    }

    /* 3. For every node, swap hin and hout */
    for (int i = 0; i < n; ++i) {
        BezierNode *nd = &path->nodes[i];
        float tmp_x = nd->hin_x;
        float tmp_y = nd->hin_y;
        nd->hin_x = nd->hout_x;
        nd->hin_y = nd->hout_y;
        nd->hout_x = tmp_x;
        nd->hout_y = tmp_y;
    }

    /* 4. Invalidate and update cache to get new polyline & node_s */
    path_cache_invalidate(path);
    path_cache_update(path);

    /* 5. Re-map spans in reversed coordinates: s'_c = L - s_d, s'_d = L - s_c */
    path->span_count = 0;
    if (saved) {
        for (int k = 0; k < num_spans; ++k) {
            double rev_sc = total_L - saved[k].s_d;
            double rev_sd = total_L - saved[k].s_c;
            if (rev_sd > rev_sc + 0.5) {
                bezier_path_add_span_from_s_ex(
                    path, rev_sc, rev_sd,
                    saved[k].has_tun, saved[k].tun,
                    saved[k].has_prio, saved[k].prio,
                    saved[k].has_clamp, saved[k].clamp_val
                );
            }
        }
        free(saved);
    }

    path_cache_invalidate(path);
    path_cache_update(path);
    return true;
}

/* Split path at interior node into two separate continuous paths */
bool bezier_path_split_at_node(BezierPath *orig_path, int split_node_idx, BezierPath *out_new_path) {
    if (!orig_path || !out_new_path) return false;
    if (split_node_idx <= 0 || split_node_idx >= orig_path->node_count - 1) return false;

    path_cache_update(orig_path);
    double s_split = orig_path->cache.node_s[split_node_idx];

    /* 1. Record existing spans */
    int num_spans = orig_path->span_count;
    typedef struct {
        double s_c, s_d;
        uint8_t tun, prio;
        bool has_tun, has_prio;
        bool has_clamp;
        float clamp_val;
    } TempSpan;
    TempSpan *saved = NULL;
    if (num_spans > 0 && orig_path->cache.baked_spans) {
        saved = (TempSpan*)malloc(num_spans * sizeof(TempSpan));
        if (saved) {
            for (int k = 0; k < num_spans; ++k) {
                BakedSpan *b = &orig_path->cache.baked_spans[k];
                saved[k].s_c = b->s_c;
                saved[k].s_d = b->s_d;
                saved[k].tun = b->tunnel;
                saved[k].prio = b->prio;
                saved[k].has_tun = b->has_tunnel;
                saved[k].has_prio = b->has_prio;
                saved[k].has_clamp = b->has_clamp;
                saved[k].clamp_val = b->clamp_val;
            }
        }
    }

    /* 2. Initialize new path */
    char new_name[64];
    snprintf(new_name, sizeof(new_name), "%.50s-split", orig_path->name[0] ? orig_path->name : "track");
    bezier_path_init(out_new_path, new_name);
    out_new_path->has_zr_params = orig_path->has_zr_params;
    out_new_path->zr_params = orig_path->zr_params;
    out_new_path->skullrot = orig_path->skullrot;

    /* 3. Copy nodes from split_node_idx to end into out_new_path */
    int num_tail_nodes = orig_path->node_count - split_node_idx;
    for (int i = 0; i < num_tail_nodes; ++i) {
        BezierNode nd = orig_path->nodes[split_node_idx + i];
        if (i == 0) {
            nd.hin_x = 0.0f;
            nd.hin_y = 0.0f;
        }
        bezier_path_add_node(out_new_path, &nd);
    }

    /* 4. Truncate orig_path to split_node_idx */
    orig_path->node_count = split_node_idx + 1;
    orig_path->nodes[split_node_idx].hout_x = 0.0f;
    orig_path->nodes[split_node_idx].hout_y = 0.0f;

    /* 5. Invalidate and update caches */
    path_cache_invalidate(orig_path);
    path_cache_update(orig_path);
    path_cache_invalidate(out_new_path);
    path_cache_update(out_new_path);

    /* 6. Partition spans */
    orig_path->span_count = 0;
    out_new_path->span_count = 0;
    if (saved) {
        for (int k = 0; k < num_spans; ++k) {
            /* Portion on orig_path */
            if (saved[k].s_c < s_split) {
                double seg_sc = saved[k].s_c;
                double seg_sd = saved[k].s_d < s_split ? saved[k].s_d : s_split;
                if (seg_sd > seg_sc + 0.5) {
                    bezier_path_add_span_from_s_ex(
                        orig_path, seg_sc, seg_sd,
                        saved[k].has_tun, saved[k].tun,
                        saved[k].has_prio, saved[k].prio,
                        saved[k].has_clamp, saved[k].clamp_val
                    );
                }
            }
            /* Portion on out_new_path */
            if (saved[k].s_d > s_split) {
                double seg_sc = (saved[k].s_c > s_split ? saved[k].s_c : s_split) - s_split;
                double seg_sd = saved[k].s_d - s_split;
                if (seg_sd > seg_sc + 0.5) {
                    bezier_path_add_span_from_s_ex(
                        out_new_path, seg_sc, seg_sd,
                        saved[k].has_tun, saved[k].tun,
                        saved[k].has_prio, saved[k].prio,
                        saved[k].has_clamp, saved[k].clamp_val
                    );
                }
            }
        }
        free(saved);
    }

    path_cache_invalidate(orig_path);
    path_cache_update(orig_path);
    path_cache_invalidate(out_new_path);
    path_cache_update(out_new_path);
    return true;
}

/* Join two endpoints of paths, auto-aligning flow direction */
bool bezier_path_join_paths(BezierPath *path_a, int endpoint_a, BezierPath *path_b, int endpoint_b) {
    if (!path_a || path_a->node_count < 1) return false;

    /* Subcase 1: Closing loop on the same path */
    if (path_a == path_b) {
        int n = path_a->node_count;
        if ((endpoint_a == 0 && endpoint_b == n - 1) || (endpoint_a == n - 1 && endpoint_b == 0)) {
            path_a->is_closed = true;
            path_cache_invalidate(path_a);
            path_cache_update(path_a);
            return true;
        }
        return false;
    }

    if (!path_b || path_b->node_count < 1) return false;

    /* Subcase 2: Joining two different paths.
     * We want path_a to end at endpoint_a (so endpoint_a must be at index path_a->node_count - 1),
     * and path_b to start at endpoint_b (so endpoint_b must be at index 0).
     */
    if (endpoint_a == 0) {
        bezier_path_reverse(path_a);
    }
    if (endpoint_b != 0) {
        bezier_path_reverse(path_b);
    }

    path_cache_update(path_a);
    path_cache_update(path_b);
    double len_a = path_a->cache.total_length;

    /* Record spans of path_b */
    int num_spans_b = path_b->span_count;
    typedef struct {
        double s_c, s_d;
        uint8_t tun, prio;
        bool has_tun, has_prio;
        bool has_clamp;
        float clamp_val;
    } TempSpan;
    TempSpan *saved_b = NULL;
    if (num_spans_b > 0 && path_b->cache.baked_spans) {
        saved_b = (TempSpan*)malloc(num_spans_b * sizeof(TempSpan));
        if (saved_b) {
            for (int k = 0; k < num_spans_b; ++k) {
                BakedSpan *b = &path_b->cache.baked_spans[k];
                saved_b[k].s_c = b->s_c;
                saved_b[k].s_d = b->s_d;
                saved_b[k].tun = b->tunnel;
                saved_b[k].prio = b->prio;
                saved_b[k].has_tun = b->has_tunnel;
                saved_b[k].has_prio = b->has_prio;
                saved_b[k].has_clamp = b->has_clamp;
                saved_b[k].clamp_val = b->clamp_val;
            }
        }
    }

    /* Merge or append nodes of path_b into path_a */
    BezierNode *last_a = &path_a->nodes[path_a->node_count - 1];
    BezierNode *first_b = &path_b->nodes[0];
    float dist = hypotf(last_a->x - first_b->x, last_a->y - first_b->y);

    int start_copy_idx = 0;
    if (dist <= 2.0f) {
        /* Merge overlapping endpoint */
        last_a->hout_x = first_b->hout_x;
        last_a->hout_y = first_b->hout_y;
        start_copy_idx = 1;
    }

    for (int i = start_copy_idx; i < path_b->node_count; ++i) {
        bezier_path_add_node(path_a, &path_b->nodes[i]);
    }

    path_cache_invalidate(path_a);
    path_cache_update(path_a);

    /* Append spans of path_b shifted by len_a */
    if (saved_b) {
        for (int k = 0; k < num_spans_b; ++k) {
            double shifted_sc = saved_b[k].s_c + len_a;
            double shifted_sd = saved_b[k].s_d + len_a;
            bezier_path_add_span_from_s_ex(
                path_a, shifted_sc, shifted_sd,
                saved_b[k].has_tun, saved_b[k].tun,
                saved_b[k].has_prio, saved_b[k].prio,
                saved_b[k].has_clamp, saved_b[k].clamp_val
            );
        }
        free(saved_b);
    }

    /* Preserve Zuma's Revenge metadata if target did not already have one */
    if (!path_a->has_zr_params && path_b->has_zr_params) {
        path_a->has_zr_params = true;
        path_a->zr_params = path_b->zr_params;
        path_a->skullrot = path_b->skullrot;
    }

    /* Clear path_b */
    bezier_path_clear(path_b);
    return true;
}

/* Span Management Operations */
bool bezier_path_add_span(BezierPath *path, const CurveSpan *span) {
    if (!path || !span) return false;
    if (path->span_count >= path->span_capacity) {
        int new_cap = path->span_capacity == 0 ? 8 : path->span_capacity * 2;
        while (new_cap <= path->span_count) {
            new_cap *= 2;
        }
        CurveSpan *new_arr = (CurveSpan*)realloc(path->spans, new_cap * sizeof(CurveSpan));
        if (!new_arr) return false;
        path->spans = new_arr;
        path->span_capacity = new_cap;
    }
    path->spans[path->span_count++] = *span;
    path_cache_invalidate(path);
    return true;
}

bool bezier_path_remove_span(BezierPath *path, int index) {
    if (!path || index < 0 || index >= path->span_count) return false;
    for (int i = index; i < path->span_count - 1; ++i) {
        path->spans[i] = path->spans[i + 1];
    }
    path->span_count--;
    path_cache_invalidate(path);
    return true;
}

void bezier_path_clear_spans(BezierPath *path) {
    if (!path) return;
    path->span_count = 0;
    path_cache_invalidate(path);
}

/* Permanently prune spans that have collapsed (w <= 0.0) or whose anchors were deleted */
void bezier_path_prune_collapsed_spans(BezierPath *path) {
    if (!path || path->span_count == 0) return;
    if (path->node_count < 2) {
        path->span_count = 0;
        path_cache_invalidate(path);
        return;
    }
    path_cache_update(path);

    int write_idx = 0;
    for (int i = 0; i < path->span_count; ++i) {
        bool keep = false;
        if (i < path->cache.baked_span_count) {
            keep = path->cache.baked_spans[i].active;
        }
        if (keep) {
            if (write_idx != i) {
                path->spans[write_idx] = path->spans[i];
            }
            write_idx++;
        }
    }
    if (write_idx != path->span_count) {
        path->span_count = write_idx;
        path_cache_invalidate(path);
        path_cache_update(path);
    }
}

static bool add_single_segment_span(
    BezierPath *path,
    uint32_t node_a_id,
    uint32_t node_b_id,
    double seg_len,
    float off_c,
    float off_d,
    bool has_tunnel,
    uint8_t in_tunnel,
    bool has_prio,
    uint8_t priority,
    bool has_clamp,
    float clamp_val
) {
    if ((double)off_c + (double)off_d >= seg_len - 0.5) return false;

    double sc_new = (double)off_c;
    double sd_new = seg_len - (double)off_d;

    /* Inspect existing spans on the exact same segment (A, B) and same attribute layer */
    for (int i = 0; i < path->span_count; ) {
        CurveSpan *sp = &path->spans[i];
        bool same_seg = (sp->node_c_id == node_a_id && sp->node_d_id == node_b_id);
        bool same_layer = (has_tunnel && sp->has_tunnel) ||
                          (has_prio   && sp->has_prio)   ||
                          (has_clamp  && sp->has_clamp);
        if (!same_seg || !same_layer) {
            i++;
            continue;
        }

        double sc_old = (double)sp->off_c;
        double sd_old = seg_len - (double)sp->off_d;

        /* No overlap */
        if (sd_new <= sc_old + 0.5 || sc_new >= sd_old - 0.5) {
            i++;
            continue;
        }

        /* Case 1: New span completely covers old span -> remove old layer/span */
        if (sc_new <= sc_old + 0.5 && sd_new >= sd_old - 0.5) {
            if (has_tunnel) sp->has_tunnel = false;
            if (has_prio)   sp->has_prio   = false;
            if (has_clamp)  sp->has_clamp  = false;
            if (!sp->has_tunnel && !sp->has_prio && !sp->has_clamp) {
                bezier_path_remove_span(path, i);
                continue;
            }
            i++;
            continue;
        }

        /* Case 2: New span trims the LEFT side of old span (near A) -> update old off_c from A */
        if (sc_new <= sc_old + 0.5 && sd_new > sc_old + 0.5 && sd_new < sd_old - 0.5) {
            sp->off_c = (float)sd_new;
            i++;
            continue;
        }

        /* Case 3: New span trims the RIGHT side of old span (near B) -> update old off_d from B */
        if (sc_new > sc_old + 0.5 && sc_new < sd_old - 0.5 && sd_new >= sd_old - 0.5) {
            sp->off_d = (float)(seg_len - sc_new);
            i++;
            continue;
        }

        /* Case 4: New span is strictly inside old span (Child CD inside Parent AB).
         * Keep Parent AB intact underneath so if A and B shrink past CD's threshold,
         * CD collapses and dissolves back into Parent AB! */
        i++;
    }

    /* If baseline value is brushed over the entire segment with no parent underneath, no span needed */
    bool is_baseline_only = (!has_tunnel || in_tunnel == 0) &&
                            (!has_prio   || priority == 0) &&
                            (!has_clamp  || fabsf(clamp_val) < 0.005f);
    if (is_baseline_only && off_c <= 0.5f && off_d <= 0.5f) {
        path_cache_invalidate(path);
        return true;
    }

    CurveSpan span;
    memset(&span, 0, sizeof(CurveSpan));
    span.node_c_id = node_a_id;
    span.off_c = off_c;
    span.node_d_id = node_b_id;
    span.off_d = off_d;
    span.in_tunnel = in_tunnel;
    span.priority = priority;
    span.clamp_val = clamp_val;
    span.has_tunnel = has_tunnel;
    span.has_prio = has_prio;
    span.has_clamp = has_clamp;

    return bezier_path_add_span(path, &span);
}

/* Add attribute span by arc-length interval [s_start, s_end] partitioned per Bezier segment AB */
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
) {
    if (!path || path->node_count < 2) return false;
    if (!has_tunnel && !has_prio && !has_clamp) return false;

    path_cache_update(path);
    if (!path->cache.node_s || path->cache.node_count < path->node_count) return false;

    if (s_start > s_end) {
        double tmp = s_start; s_start = s_end; s_end = tmp;
    }
    s_start = fmax(0.0, s_start);
    s_end = fmin(path->cache.total_length, s_end);
    if (s_end - s_start < 1.0) return false;

    /* Teleport spans (clamp_val >= 0.995f) bridge directly from entrance segment to exit segment as a single span */
    if (has_clamp && clamp_val >= 0.995f && !has_tunnel && !has_prio) {
        int ic = 0;
        int id = path->node_count - 1;
        for (int k = 0; k < path->node_count; ++k) {
            if (path->cache.node_s[k] <= s_start + 1e-4) ic = k;
            else break;
        }
        for (int k = path->node_count - 1; k >= 0; --k) {
            if (path->cache.node_s[k] >= s_end - 1e-4) id = k;
            else break;
        }
        if (id <= ic && ic + 1 < path->node_count) id = ic + 1;
        double off_c = s_start - path->cache.node_s[ic];
        double off_d = path->cache.node_s[id] - s_end;
        if (off_c < 0.0) off_c = 0.0;
        if (off_d < 0.0) off_d = 0.0;

        CurveSpan sp;
        memset(&sp, 0, sizeof(CurveSpan));
        sp.node_c_id = path->nodes[ic].id;
        sp.off_c = (float)off_c;
        sp.node_d_id = path->nodes[id].id;
        sp.off_d = (float)off_d;
        sp.has_clamp = true;
        sp.clamp_val = 1.0f;
        bool ok = bezier_path_add_span(path, &sp);
        if (ok) {
            path_cache_invalidate(path);
            path_cache_update(path);
        }
        return ok;
    }

    bool any_added = false;
    int num_segs = path->is_closed ? path->node_count : (path->node_count - 1);

    for (int k = 0; k < num_segs; ++k) {
        int idx_a = k;
        int idx_b = (k + 1 < path->node_count) ? (k + 1) : 0;
        double s_a = path->cache.node_s[idx_a];
        double s_b = (k + 1 < path->node_count) ? path->cache.node_s[idx_b] : path->cache.total_length;
        double seg_len = s_b - s_a;
        if (seg_len < 0.05) continue;

        double clip_c = fmax(s_start, s_a);
        double clip_d = fmin(s_end, s_b);
        if (clip_d - clip_c < 0.05) continue;

        double off_c = clip_c - s_a;
        double off_d = s_b - clip_d;
        if (off_c <= 0.1) off_c = 0.0;
        if (off_d <= 0.1) off_d = 0.0;

        if (add_single_segment_span(
                path,
                path->nodes[idx_a].id,
                path->nodes[idx_b].id,
                seg_len,
                (float)off_c,
                (float)off_d,
                has_tunnel, in_tunnel,
                has_prio, priority,
                has_clamp, clamp_val)) {
            any_added = true;
        }
    }

    if (any_added) {
        path_cache_invalidate(path);
        path_cache_update(path);
    }

    return any_added;
}

bool bezier_path_add_span_from_s(
    BezierPath *path,
    double s_start,
    double s_end,
    bool has_tunnel,
    uint8_t in_tunnel,
    bool has_prio,
    uint8_t priority
) {
    return bezier_path_add_span_from_s_ex(path, s_start, s_end, has_tunnel, in_tunnel, has_prio, priority, false, 0.0f);
}

/* Maintain handle symmetry & collinearity constraint */
void bezier_node_update_handles(BezierNode *node, bool out_was_dragged) {
    if (!node) return;
    if (node->type == NODE_CORNER || node->type == NODE_CUSP) {
        return;
    }

    if (node->type == NODE_SYMMETRIC) {
        if (out_was_dragged) {
            node->hin_x = -node->hout_x;
            node->hin_y = -node->hout_y;
        } else {
            node->hout_x = -node->hin_x;
            node->hout_y = -node->hin_y;
        }
    } else if (node->type == NODE_SMOOTH) {
        if (out_was_dragged) {
            float len_out = hypotf(node->hout_x, node->hout_y);
            float len_in  = hypotf(node->hin_x,  node->hin_y);
            if (len_out > 1e-6f && len_in > 1e-6f) {
                node->hin_x = -(node->hout_x / len_out) * len_in;
                node->hin_y = -(node->hout_y / len_out) * len_in;
            } else if (len_out > 1e-6f) {
                node->hin_x = -node->hout_x;
                node->hin_y = -node->hout_y;
            }
        } else {
            float len_in  = hypotf(node->hin_x,  node->hin_y);
            float len_out = hypotf(node->hout_x, node->hout_y);
            if (len_in > 1e-6f && len_out > 1e-6f) {
                node->hout_x = -(node->hin_x / len_in) * len_out;
                node->hout_y = -(node->hin_y / len_in) * len_out;
            } else if (len_in > 1e-6f) {
                node->hout_x = -node->hin_x;
                node->hout_y = -node->hin_y;
            }
        }
    }
}

/* Convert node to sharp corner (retract handles to zero) */
void bezier_node_make_corner(BezierNode *node) {
    if (!node) return;
    node->hin_x = 0.0f;
    node->hin_y = 0.0f;
    node->hout_x = 0.0f;
    node->hout_y = 0.0f;
    node->type = NODE_CORNER;
}

/* Convert node to sharp corner (retract handles) and invalidate cache */
void bezier_path_make_corner_node(BezierPath *path, int index) {
    if (!path || index < 0 || index >= path->node_count) return;
    bezier_node_make_corner(&path->nodes[index]);
    path_cache_invalidate(path);
}

/* Convert node to smooth with automatic collinear handles derived from adjacent neighbors */
void bezier_path_smooth_node(BezierPath *path, int index) {
    if (!path || index < 0 || index >= path->node_count) return;
    BezierNode *node = &path->nodes[index];
    if (path->node_count < 2) {
        bezier_node_make_corner(node);
        path_cache_invalidate(path);
        return;
    }

    float tx = 0.0f, ty = 0.0f;
    if (path->is_closed) {
        int prev_idx = (index - 1 + path->node_count) % path->node_count;
        int next_idx = (index + 1) % path->node_count;
        tx = (path->nodes[next_idx].x - path->nodes[prev_idx].x) / 6.0f;
        ty = (path->nodes[next_idx].y - path->nodes[prev_idx].y) / 6.0f;
        node->hout_x = tx;
        node->hout_y = ty;
        node->hin_x  = -tx;
        node->hin_y  = -ty;
        node->type   = NODE_SMOOTH;
    } else {
        if (index == 0) {
            tx = (path->nodes[1].x - node->x) / 6.0f;
            ty = (path->nodes[1].y - node->y) / 6.0f;
            node->hout_x = tx;
            node->hout_y = ty;
            node->hin_x  = 0.0f;
            node->hin_y  = 0.0f;
            node->type   = NODE_SMOOTH;
        } else if (index == path->node_count - 1) {
            tx = (node->x - path->nodes[index - 1].x) / 6.0f;
            ty = (node->y - path->nodes[index - 1].y) / 6.0f;
            node->hin_x  = -tx;
            node->hin_y  = -ty;
            node->hout_x = 0.0f;
            node->hout_y = 0.0f;
            node->type   = NODE_SMOOTH;
        } else {
            tx = (path->nodes[index + 1].x - path->nodes[index - 1].x) / 6.0f;
            ty = (path->nodes[index + 1].y - path->nodes[index - 1].y) / 6.0f;
            node->hout_x = tx;
            node->hout_y = ty;
            node->hin_x  = -tx;
            node->hin_y  = -ty;
            node->type   = NODE_SMOOTH;
        }
    }
    path_cache_invalidate(path);
}

/* Convert 4 Catmull-Rom waypoints to Cubic Bezier control handles */
void catmull_rom_to_bezier(
    float p0x, float p0y,
    float p1x, float p1y,
    float p2x, float p2y,
    float p3x, float p3y,
    float alpha,
    float *out_b1x, float *out_b1y,
    float *out_b2x, float *out_b2y
) {
    if (alpha <= 1e-4f) {
        /* Standard Uniform Catmull-Rom (alpha = 0.0) -> exact 1/6 tangent */
        *out_b1x = p1x + (p2x - p0x) / 6.0f;
        *out_b1y = p1y + (p2y - p0y) / 6.0f;
        *out_b2x = p2x - (p3x - p1x) / 6.0f;
        *out_b2y = p2y - (p3y - p1y) / 6.0f;
        return;
    }

    /* Parameterized Catmull-Rom (Centripetal alpha=0.5, Chordal alpha=1.0)
       Using numerically stable difference formulation to avoid catastrophic cancellation:
       B1 = P1 + [a1^2*(P2 - P1) + a2^2*(P1 - P0)] / [3*a1*(a1 + a2)]
       B2 = P2 - [a3^2*(P2 - P1) + a2^2*(P3 - P2)] / [3*a3*(a3 + a2)] */
    double d1 = hypot((double)(p1x - p0x), (double)(p1y - p0y));
    double d2 = hypot((double)(p2x - p1x), (double)(p2y - p1y));
    double d3 = hypot((double)(p3x - p2x), (double)(p3y - p2y));

    if (d1 < 1e-6) d1 = 1e-6;
    if (d2 < 1e-6) d2 = 1e-6;
    if (d3 < 1e-6) d3 = 1e-6;

    double a1 = pow(d1, (double)alpha);
    double a2 = pow(d2, (double)alpha);
    double a3 = pow(d3, (double)alpha);

    double k1 = 3.0 * a1 * (a1 + a2);
    double k2 = 3.0 * a3 * (a3 + a2);

    *out_b1x = (float)((double)p1x + (a1 * a1 * (double)(p2x - p1x) + a2 * a2 * (double)(p1x - p0x)) / k1);
    *out_b1y = (float)((double)p1y + (a1 * a1 * (double)(p2y - p1y) + a2 * a2 * (double)(p1y - p0y)) / k1);
    *out_b2x = (float)((double)p2x - (a3 * a3 * (double)(p2x - p1x) + a2 * a2 * (double)(p3x - p2x)) / k2);
    *out_b2y = (float)((double)p2y - (a3 * a3 * (double)(p2y - p1y) + a2 * a2 * (double)(p3y - p2y)) / k2);
}

/* Internal polyline dynamic buffer */
typedef struct {
    float *x;
    float *y;
    int count;
    int capacity;
} PolylineBuffer;

static void polyline_init(PolylineBuffer *buf) {
    buf->x = NULL;
    buf->y = NULL;
    buf->count = 0;
    buf->capacity = 0;
}

static void polyline_free(PolylineBuffer *buf) {
    if (buf->x) free(buf->x);
    if (buf->y) free(buf->y);
    buf->count = 0;
    buf->capacity = 0;
}

static void polyline_append(PolylineBuffer *buf, float x, float y) {
    if (buf->count >= buf->capacity) {
        int new_cap = buf->capacity == 0 ? 256 : buf->capacity * 2;
        float *nx = (float*)realloc(buf->x, new_cap * sizeof(float));
        float *ny = (float*)realloc(buf->y, new_cap * sizeof(float));
        if (!nx || !ny) {
            if (nx) buf->x = nx;
            if (ny) buf->y = ny;
            return;
        }
        buf->x = nx;
        buf->y = ny;
        buf->capacity = new_cap;
    }
    buf->x[buf->count] = x;
    buf->y[buf->count] = y;
    buf->count++;
}

/* De Casteljau adaptive subdivision with loop degenerate-chord guard */
static void subdivide_cubic_bezier(
    float p0x, float p0y,
    float p1x, float p1y,
    float p2x, float p2y,
    float p3x, float p3y,
    float tol_sq, int depth,
    PolylineBuffer *buf
) {
    if (depth > 12) {
        polyline_append(buf, p3x, p3y);
        return;
    }

    float ux = p3x - p0x;
    float uy = p3y - p0y;
    float chord_len_sq = ux * ux + uy * uy;
    float d1_sq, d2_sq;

    if (chord_len_sq <= 1e-4f) {
        d1_sq = (p1x - p0x) * (p1x - p0x) + (p1y - p0y) * (p1y - p0y);
        d2_sq = (p2x - p0x) * (p2x - p0x) + (p2y - p0y) * (p2y - p0y);
    } else {
        float c1 = (p1x - p0x) * uy - (p1y - p0y) * ux;
        float c2 = (p2x - p0x) * uy - (p2y - p0y) * ux;
        d1_sq = (c1 * c1) / chord_len_sq;
        d2_sq = (c2 * c2) / chord_len_sq;
    }

    if (d1_sq <= tol_sq && d2_sq <= tol_sq) {
        polyline_append(buf, p3x, p3y);
        return;
    }

    float l0x = p0x, l0y = p0y;
    float l1x = (p0x + p1x) * 0.5f, l1y = (p0y + p1y) * 0.5f;
    float m_x = (p1x + p2x) * 0.5f, m_y = (p1y + p2y) * 0.5f;
    float r2x = (p2x + p3x) * 0.5f, r2y = (p2y + p3y) * 0.5f;
    float r3x = p3x, r3y = p3y;

    float l2x = (l1x + m_x) * 0.5f, l2y = (l1y + m_y) * 0.5f;
    float r1x = (m_x + r2x) * 0.5f, r1y = (m_y + r2y) * 0.5f;
    float l3x = (l2x + r1x) * 0.5f, l3y = (l2y + r1y) * 0.5f;

    subdivide_cubic_bezier(l0x, l0y, l1x, l1y, l2x, l2y, l3x, l3y, tol_sq, depth + 1, buf);
    subdivide_cubic_bezier(l3x, l3y, r1x, r1y, r2x, r2y, r3x, r3y, tol_sq, depth + 1, buf);
}

/* Instantaneous Attribute Query: Half-open interval [s_c, s_d) with Painter's Algorithm across independent layers */
static inline void attrs_at(const BakedSpan *b, int n, double s, uint8_t *out_tunnel, uint8_t *out_prio, float *out_clamp) {
    if (out_tunnel) *out_tunnel = 0;
    if (out_prio)   *out_prio   = 0;    /* Default baseline: tunnel=0 (hittable), priority=0 (surface layer) */
    if (out_clamp)  *out_clamp  = 0.0f; /* Default baseline: clamp=0.0f (32px standard Zuma spacing) */
    for (int k = 0; k < n; ++k) {
        if (b[k].active && s >= (b[k].s_c - 1e-4) && s < (b[k].s_d - 1e-5)) {
            if (b[k].has_tunnel && out_tunnel) *out_tunnel = b[k].tunnel;
            if (b[k].has_prio   && out_prio)   *out_prio   = b[k].prio;
            if (b[k].has_clamp  && out_clamp)  *out_clamp  = b[k].clamp_val;
        }
    }
}

/* Public API to evaluate attributes directly from baked cache */
void bezier_path_cache_attrs_at(const PathCache *cache, double s, uint8_t *out_tunnel, uint8_t *out_priority) {
    uint8_t t = 0, p = 0;
    float cl = 0.0f;
    if (cache && cache->baked_spans) {
        attrs_at(cache->baked_spans, cache->baked_span_count, s, &t, &p, &cl);
    }
    if (out_tunnel) *out_tunnel = t;
    if (out_priority) *out_priority = p;
}

void bezier_path_cache_attrs_ex(const PathCache *cache, double s, uint8_t *out_tunnel, uint8_t *out_priority, float *out_clamp) {
    uint8_t t = 0, p = 0;
    float cl = 0.0f;
    if (cache && cache->baked_spans) {
        attrs_at(cache->baked_spans, cache->baked_span_count, s, &t, &p, &cl);
    }
    if (out_tunnel) *out_tunnel = t;
    if (out_priority) *out_priority = p;
    if (out_clamp) *out_clamp = cl;
}

/* Public API for attribute evaluation (ensures cache is updated if dirty) */
void bezier_path_attrs_at(BezierPath *path, double s, uint8_t *out_tunnel, uint8_t *out_priority) {
    if (!path) {
        if (out_tunnel) *out_tunnel = 0;
        if (out_priority) *out_priority = 0;
        return;
    }
    if (path->cache.is_dirty) {
        path_cache_update(path);
    }
    bezier_path_cache_attrs_at(&path->cache, s, out_tunnel, out_priority);
}

void bezier_path_attrs_ex(BezierPath *path, double s, uint8_t *out_tunnel, uint8_t *out_priority, float *out_clamp) {
    if (!path) {
        if (out_tunnel) *out_tunnel = 0;
        if (out_priority) *out_priority = 0;
        if (out_clamp) *out_clamp = 0.0f;
        return;
    }
    if (path->cache.is_dirty) {
        path_cache_update(path);
    }
    bezier_path_cache_attrs_ex(&path->cache, s, out_tunnel, out_priority, out_clamp);
}

/* Locality window projection for Variable Mode 1D dragging */
double project_s_window(
    BezierPath *path,
    float px, float py,
    double s_prev,
    double window_px,
    double *out_dist_sq
) {
    if (!path) return 0.0;
    if (path->cache.is_dirty || path->cache.count < 2) {
        if (!path_cache_update(path)) return 0.0;
    }

    const PathCache *c = &path->cache;
    int n = c->count;
    if (n < 2) return 0.0;

    int i_start = 0;
    int i_end = n - 2;

    bool use_window = (s_prev >= 0.0 && window_px > 0.0);
    if (use_window) {
        double s_min = s_prev - window_px;
        double s_max = s_prev + window_px;
        int low = 0, high = n - 1;
        while (low < high) {
            int mid = (low + high) / 2;
            if (c->S[mid] < s_min) low = mid + 1;
            else high = mid;
        }
        i_start = (low > 0) ? low - 1 : 0;

        low = 0; high = n - 1;
        while (low < high) {
            int mid = (low + high + 1) / 2;
            if (c->S[mid] > s_max) high = mid - 1;
            else low = mid;
        }
        i_end = (low < n - 2) ? low : n - 2;
    }

    double best_s = 0.0;
    double best_d2 = 1e18;

    for (int i = i_start; i <= i_end; ++i) {
        double x0 = c->x[i],     y0 = c->y[i];
        double x1 = c->x[i + 1], y1 = c->y[i + 1];
        double vx = x1 - x0,     vy = y1 - y0;
        double seg_len_sq = vx * vx + vy * vy;
        double s0 = c->S[i];
        double s1 = c->S[i + 1];

        double wx = (double)px - x0;
        double wy = (double)py - y0;
        double t = (seg_len_sq > 1e-12) ? ((wx * vx + wy * vy) / seg_len_sq) : 0.0;
        if (t < 0.0) t = 0.0;
        if (t > 1.0) t = 1.0;

        double proj_x = x0 + t * vx;
        double proj_y = y0 + t * vy;
        double d2 = ((double)px - proj_x) * ((double)px - proj_x) +
                    ((double)py - proj_y) * ((double)py - proj_y);

        if (d2 < best_d2 - 1e-6) {
            best_d2 = d2;
            best_s = s0 + t * (s1 - s0);
        } else if (fabs(d2 - best_d2) <= 1e-6) {
            double cand_s = s0 + t * (s1 - s0);
            if (cand_s < best_s) {
                best_s = cand_s;
            }
        }
    }

    /* Fallback to global search if window search diverged beyond 40 px */
    if (use_window && best_d2 > 40.0 * 40.0) {
        return project_s_window(path, px, py, -1.0, 0.0, out_dist_sq);
    }

    if (out_dist_sq) *out_dist_sq = best_d2;
    return best_s;
}

/* Update PathCache polyline, cumulative chord S, and node_s[] at 0.05 px tolerance */
bool path_cache_update(BezierPath *path) {
    if (!path) return false;
    if (!path->cache.is_dirty && path->cache.count >= 2) return true;
    if (path->node_count < 2) {
        path->cache.count = 0;
        path->cache.total_length = 0.0;
        path->cache.baked_span_count = 0;
        if (path->cache.resampled_pts) free(path->cache.resampled_pts);
        path->cache.resampled_pts = NULL;
        path->cache.resampled_count = 0;
        path->cache.is_dirty = false;
        return false;
    }

    /* Ensure node IDs are assigned */
    for (int i = 0; i < path->node_count; ++i) {
        if (path->nodes[i].id == 0) {
            path->nodes[i].id = path->next_node_id++;
        }
    }

    PolylineBuffer poly;
    polyline_init(&poly);

    int *node_v_idx = (int*)malloc(path->node_count * sizeof(int));
    if (!node_v_idx) {
        polyline_free(&poly);
        return false;
    }

    /* Append first anchor */
    const BezierNode *first_node = &path->nodes[0];
    polyline_append(&poly, first_node->x, first_node->y);
    node_v_idx[0] = 0;

    float tol_sq = 0.05f * 0.05f;
    int num_segs = path->is_closed ? path->node_count : path->node_count - 1;
    for (int i = 0; i < num_segs; ++i) {
        const BezierNode *n0 = &path->nodes[i];
        const BezierNode *n1 = (i + 1 < path->node_count) ? &path->nodes[i + 1] : &path->nodes[0];

        float p0x = n0->x;
        float p0y = n0->y;
        float p1x = n0->x + n0->hout_x;
        float p1y = n0->y + n0->hout_y;
        float p2x = n1->x + n1->hin_x;
        float p2y = n1->y + n1->hin_y;
        float p3x = n1->x;
        float p3y = n1->y;

        subdivide_cubic_bezier(
            p0x, p0y, p1x, p1y, p2x, p2y, p3x, p3y,
            tol_sq, 0, &poly
        );

        if (i + 1 < path->node_count) {
            node_v_idx[i + 1] = poly.count - 1;
        }
    }

    if (poly.count < 2) {
        free(node_v_idx);
        polyline_free(&poly);
        return false;
    }

    PathCache *c = &path->cache;
    if (c->capacity < poly.count) {
        free(c->x);
        free(c->y);
        free(c->S);
        c->x = (float*)malloc(poly.count * sizeof(float));
        c->y = (float*)malloc(poly.count * sizeof(float));
        c->S = (double*)malloc(poly.count * sizeof(double));
        c->capacity = poly.count;
    }

    if (!c->x || !c->y || !c->S) {
        free(node_v_idx);
        polyline_free(&poly);
        return false;
    }

    c->count = poly.count;
    memcpy(c->x, poly.x, poly.count * sizeof(float));
    memcpy(c->y, poly.y, poly.count * sizeof(float));

    /* Calculate cumulative chord length S */
    c->S[0] = 0.0;
    for (int i = 1; i < poly.count; ++i) {
        double dx = (double)(poly.x[i] - poly.x[i - 1]);
        double dy = (double)(poly.y[i] - poly.y[i - 1]);
        c->S[i] = c->S[i - 1] + hypot(dx, dy);
    }
    c->total_length = c->S[poly.count - 1];

    /* Update node_s positions */
    if (c->node_count != path->node_count) {
        free(c->node_s);
        c->node_s = (double*)malloc(path->node_count * sizeof(double));
        c->node_count = path->node_count;
    }
    if (c->node_s) {
        for (int i = 0; i < path->node_count; ++i) {
            c->node_s[i] = c->S[node_v_idx[i]];
        }
    }

    /* Bake Spans */
    if (c->baked_span_capacity < path->span_count) {
        free(c->baked_spans);
        int bcap = path->span_count > 0 ? path->span_count : 1;
        c->baked_spans = (BakedSpan*)malloc(bcap * sizeof(BakedSpan));
        c->baked_span_capacity = bcap;
    }
    c->baked_span_count = path->span_count;

    for (int k = 0; k < path->span_count; ++k) {
        const CurveSpan *sp = &path->spans[k];
        BakedSpan *b = &c->baked_spans[k];
        int ic = bezier_path_find_node_by_id(path, sp->node_c_id);
        int id = bezier_path_find_node_by_id(path, sp->node_d_id);
        if (ic >= 0 && id >= 0 && c->node_s) {
            double base_sc = c->node_s[ic];
            double base_sd = c->node_s[id];
            if (path->is_closed && id == 0 && ic == path->node_count - 1) {
                base_sd = c->total_length;
            }
            double sc = base_sc + (double)sp->off_c;
            double sd = base_sd - (double)sp->off_d;
            double w = sd - sc;
            if (w <= 0.0) {
                b->active = false; /* Non-destructive temporary collapse */
            } else {
                b->active = true;
                b->s_c = sc;
                b->s_d = sd;
                b->tunnel = sp->in_tunnel;
                b->prio = sp->priority;
                b->clamp_val = sp->clamp_val;
                b->has_tunnel = sp->has_tunnel;
                b->has_prio = sp->has_prio;
                b->has_clamp = sp->has_clamp;
            }
        } else {
            b->active = false;
        }
    }

    free(node_v_idx);
    polyline_free(&poly);
    c->is_dirty = false;

    /* Mark resampled waypoints dirty; rebuilt lazily when Level Preview or export requests them */
    if (c->resampled_pts) {
        free(c->resampled_pts);
        c->resampled_pts = NULL;
        c->resampled_count = 0;
    }
    c->resampled_dirty = true;

    return true;
}

bool path_cache_ensure_resampled(BezierPath *path) {
    if (!path || path->node_count < 2) return false;
    if (path->cache.is_dirty || path->cache.count < 2) {
        if (!path_cache_update(path)) return false;
    }
    PathCache *c = &path->cache;
    if (c->resampled_dirty || !c->resampled_pts) {
        if (c->resampled_pts) {
            free(c->resampled_pts);
            c->resampled_pts = NULL;
            c->resampled_count = 0;
        }
        c->resampled_pts = bezier_path_resample(path, 1.0, 0.05, &c->resampled_count);
        c->resampled_dirty = false;
    }
    return (c->resampled_pts != NULL && c->resampled_count >= 2);
}

static inline int polyline_find_idx(const PathCache *c, double s) {
    int lo = 0;
    int hi = c->count - 2;
    while (lo < hi) {
        int mid = lo + ((hi - lo) >> 1);
        if (c->S[mid + 1] < s) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static void polyline_point_at_s(const PathCache *c, double s, float *out_x, float *out_y) {
    if (!c || c->count <= 0) {
        if (out_x) *out_x = 0.0f;
        if (out_y) *out_y = 0.0f;
        return;
    }
    if (s <= 0.0 || c->count == 1) {
        if (out_x) *out_x = c->x[0];
        if (out_y) *out_y = c->y[0];
        return;
    }
    if (s >= c->total_length) {
        if (out_x) *out_x = c->x[c->count - 1];
        if (out_y) *out_y = c->y[c->count - 1];
        return;
    }
    int idx = polyline_find_idx(c, s);
    if (idx >= c->count - 1) {
        if (out_x) *out_x = c->x[c->count - 1];
        if (out_y) *out_y = c->y[c->count - 1];
        return;
    }
    double s0 = c->S[idx];
    double s1 = c->S[idx + 1];
    double seg = s1 - s0;
    double t = (seg > 1e-9) ? ((s - s0) / seg) : 0.0;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    if (out_x) *out_x = (float)((1.0 - t) * (double)c->x[idx] + t * (double)c->x[idx + 1]);
    if (out_y) *out_y = (float)((1.0 - t) * (double)c->y[idx] + t * (double)c->y[idx + 1]);
}

static void polyline_tangent_at_s(const PathCache *c, double s, double *out_tx, double *out_ty) {
    float x0 = 0.0f, y0 = 0.0f;
    float x1 = 0.0f, y1 = 0.0f;
    double s_prev = (s > 0.5) ? (s - 0.5) : 0.0;
    double s_next = (s + 0.5 < c->total_length) ? (s + 0.5) : c->total_length;
    polyline_point_at_s(c, s_prev, &x0, &y0);
    polyline_point_at_s(c, s_next, &x1, &y1);
    double dx = (double)(x1 - x0);
    double dy = (double)(y1 - y0);
    double len = hypot(dx, dy);
    if (len > 1e-4) {
        if (out_tx) *out_tx = dx / len;
        if (out_ty) *out_ty = dy / len;
    } else {
        if (out_tx) *out_tx = 1.0;
        if (out_ty) *out_ty = 0.0;
    }
}

bool bezier_path_has_zero_clump_trap(const BezierPath *path) {
    if (!path) return false;
    for (int k = 0; k < path->span_count; ++k) {
        if (path->spans[k].has_clamp && path->spans[k].clamp_val <= -0.995f) {
            return true;
        }
    }
    if (path->cache.baked_spans) {
        for (int k = 0; k < path->cache.baked_span_count; ++k) {
            const BakedSpan *b = &path->cache.baked_spans[k];
            if (b->active && b->has_clamp && b->clamp_val <= -0.995f) {
                return true;
            }
        }
    }
    if (path->cache.resampled_pts) {
        for (int i = 0; i < path->cache.resampled_count; ++i) {
            if (path->cache.resampled_pts[i].clamp_val <= -0.995f) return true;
        }
    }
    return false;
}

bool bezier_path_has_teleport(const BezierPath *path) {
    if (!path) return false;
    for (int k = 0; k < path->span_count; ++k) {
        if (path->spans[k].has_clamp && path->spans[k].clamp_val >= 0.995f) {
            return true;
        }
    }
    if (path->cache.baked_spans) {
        for (int k = 0; k < path->cache.baked_span_count; ++k) {
            const BakedSpan *b = &path->cache.baked_spans[k];
            if (b->active && b->has_clamp && b->clamp_val >= 0.995f) {
                return true;
            }
        }
    }
    if (path->cache.resampled_pts) {
        for (int i = 0; i < path->cache.resampled_count; ++i) {
            if (path->cache.resampled_pts[i].is_teleport_bridge || path->cache.resampled_pts[i].clamp_val >= 0.995f) return true;
        }
    }
    return false;
}

bool bezier_path_has_extended_loose(const BezierPath *path) {
    if (!path) return false;
    for (int k = 0; k < path->span_count; ++k) {
        if (path->spans[k].has_clamp && path->spans[k].clamp_val < 0.995f) {
            float sp = clamp_to_pixel_spacing(path->spans[k].clamp_val);
            if (sp >= 40.6f) return true;
        }
    }
    if (path->cache.baked_spans) {
        for (int k = 0; k < path->cache.baked_span_count; ++k) {
            const BakedSpan *b = &path->cache.baked_spans[k];
            if (b->active && b->has_clamp && b->clamp_val < 0.995f) {
                float sp = clamp_to_pixel_spacing(b->clamp_val);
                if (sp >= 40.6f) return true;
            }
        }
    }
    if (path->cache.resampled_pts) {
        for (int i = 0; i < path->cache.resampled_count; ++i) {
            if (path->cache.resampled_pts[i].clamp_val > 0.0f && path->cache.resampled_pts[i].clamp_val < 0.995f) {
                float sp = clamp_to_pixel_spacing(path->cache.resampled_pts[i].clamp_val);
                if (sp >= 40.6f) return true;
            }
        }
    }
    return false;
}

bool bezier_path_has_full_path_teleport(const BezierPath *path) {
    if (!path || path->node_count < 2 || path->cache.total_length < 1.0) return false;
    const PathCache *c = &path->cache;
    if (!c->baked_spans || c->baked_span_count == 0) return false;
    const int num_samples = 20;
    for (int i = 0; i < num_samples; ++i) {
        double s = c->total_length * ((double)i + 0.5) / (double)num_samples;
        float cl = 0.0f;
        attrs_at(c->baked_spans, c->baked_span_count, s, NULL, NULL, &cl);
        if (cl < 0.995f) {
            return false;
        }
    }
    return true;
}

/* Resample Bezier curve at uniform arc-length distance or dynamic clumping density */
ResampledPathPoint* bezier_path_resample(
    BezierPath *path,
    double step_size,
    double flatten_tolerance,
    int *out_point_count
) {
    (void)flatten_tolerance;
    if (out_point_count) *out_point_count = 0;
    if (!path || path->node_count < 2) return NULL;
    if (step_size <= 0.001) step_size = 1.0;

    if (path->cache.is_dirty || path->cache.count < 2) {
        if (!path_cache_update(path)) return NULL;
    }

    PathCache *c = &path->cache;
    double total_length = c->total_length;
    int res_cap = (int)floor(total_length / 0.0625) + 512;
    if (res_cap < 512) res_cap = 512;
    ResampledPathPoint *resampled = (ResampledPathPoint*)malloc(res_cap * sizeof(ResampledPathPoint));
    if (!resampled) return NULL;

    int res_count = 0;
    int cur_poly_idx = 0;
    double cur_target_s = 0.0;
    bool just_teleported = false;

    while (cur_target_s <= total_length) {
        if (res_count >= res_cap - 8) {
            res_cap *= 2;
            ResampledPathPoint *nb = (ResampledPathPoint*)realloc(resampled, res_cap * sizeof(ResampledPathPoint));
            if (!nb) {
                free(resampled);
                return NULL;
            }
            resampled = nb;
        }

        while (cur_poly_idx < c->count - 1 && c->S[cur_poly_idx + 1] < cur_target_s) {
            cur_poly_idx++;
        }

        if (cur_poly_idx >= c->count - 1) {
            break;
        }

        double s0 = c->S[cur_poly_idx];
        double s1 = c->S[cur_poly_idx + 1];
        double seg_len = s1 - s0;
        double t = (seg_len > 1e-9) ? ((cur_target_s - s0) / seg_len) : 0.0;
        if (t < 0.0) t = 0.0;
        if (t > 1.0) t = 1.0;

        float rx = (float)((1.0 - t) * (double)c->x[cur_poly_idx] + t * (double)c->x[cur_poly_idx + 1]);
        float ry = (float)((1.0 - t) * (double)c->y[cur_poly_idx] + t * (double)c->y[cur_poly_idx + 1]);

        uint8_t tun = 0, prio = 0;
        float cl = 0.0f;
        double attr_s = (cur_target_s >= total_length - 1e-4) ? fmax(0.0, total_length - 1e-3) : cur_target_s;
        attrs_at(c->baked_spans, c->baked_span_count, attr_s, &tun, &prio, &cl);
        if (cl >= 0.995f && cur_target_s > 1e-3 && !just_teleported) {
            uint8_t in_tun = 0, in_prio = 0;
            attrs_at(c->baked_spans, c->baked_span_count, cur_target_s - 1e-3, &in_tun, &in_prio, NULL);
            if (tun == 0 && in_tun != 0) tun = in_tun;
            if (prio == 0 && in_prio != 0) prio = in_prio;
        }

        resampled[res_count].x = rx;
        resampled[res_count].y = ry;
        resampled[res_count].arc_s = (float)cur_target_s;
        resampled[res_count].in_tunnel = (tun != 0);
        resampled[res_count].priority = prio;
        resampled[res_count].clamp_val = cl;
        resampled[res_count].is_teleport_bridge = just_teleported;
        just_teleported = false;
        res_count++;

        /* Teleport Check (cl >= 0.995f) */
        if (cl >= 0.995f && cur_target_s < total_length) {
            /* Find effective teleport exit according to Painter's Algorithm attrs_at */
            double probe_s = cur_target_s;
            const double probe_step = 0.5;
            while (probe_s < total_length) {
                double next_probe = probe_s + probe_step;
                if (next_probe > total_length) next_probe = total_length;
                if (c->baked_spans) {
                    for (int k = 0; k < c->baked_span_count; ++k) {
                        if (c->baked_spans[k].active && c->baked_spans[k].has_clamp) {
                            double sc = c->baked_spans[k].s_c + 1e-4;
                            if (sc > probe_s + 1e-5 && sc < next_probe) next_probe = sc;
                            double sd = c->baked_spans[k].s_d + 1e-4;
                            if (sd > probe_s + 1e-5 && sd < next_probe) next_probe = sd;
                        }
                    }
                }
                float probe_cl = 0.0f;
                attrs_at(c->baked_spans, c->baked_span_count, next_probe, NULL, NULL, &probe_cl);
                probe_s = next_probe;
                if (probe_cl < 0.995f) break;
            }
            if (probe_s > cur_target_s + 1e-4) {
                just_teleported = true;
                cur_target_s = probe_s;
                continue;
            }
        }

        float spacing = clamp_to_pixel_spacing(cl);
        if (!isfinite(spacing) || spacing > 10000.0f) {
            /* If still infinite or huge, advance 1.0 px to avoid hanging */
            cur_target_s += 1.0;
            continue;
        }
        if (cl <= -0.995f || spacing <= 0.001f) {
            /* 0 px Ball Trap in live UI: step 1.0 px along curve to keep UI fast & lightweight without eating MBs of cache */
            cur_target_s += 1.0;
            continue;
        }
        double local_step = step_size * ((double)spacing / 32.0);
        if (local_step < 0.015625) local_step = 0.015625; /* 0.5 px / 32 = 0.015625 px min step */
        double next_target_s = cur_target_s + local_step;
        /* Snap to all active span boundaries (clamp, prio, tunnel) so attributes do not drift across waypoints */
        if (c->baked_spans) {
            for (int k = 0; k < c->baked_span_count; ++k) {
                if (c->baked_spans[k].active &&
                    (c->baked_spans[k].has_clamp || c->baked_spans[k].has_prio || c->baked_spans[k].has_tunnel)) {
                    double sc = c->baked_spans[k].s_c;
                    if (sc > cur_target_s + 1e-4 && sc < next_target_s) {
                        next_target_s = sc;
                    }
                    double sd = c->baked_spans[k].s_d;
                    if (sd > cur_target_s + 1e-4 && sd < next_target_s) {
                        next_target_s = sd;
                    }
                }
            }
        }
        if (next_target_s <= cur_target_s + 1e-6) next_target_s = cur_target_s + 0.01;
        cur_target_s = next_target_s;
    }

    /* Guarantee endpoint is included without jump */
    if (res_count > 0) {
        int last_idx = c->count - 1;
        float last_x = c->x[last_idx];
        float last_y = c->y[last_idx];
        double end_dist = hypot((double)(last_x - resampled[res_count - 1].x),
                                (double)(last_y - resampled[res_count - 1].y));
        if (end_dist > 0.05) {
            if (res_count >= res_cap) {
                res_cap += 16;
                ResampledPathPoint *nb = (ResampledPathPoint*)realloc(resampled, res_cap * sizeof(ResampledPathPoint));
                if (nb) resampled = nb;
            }
            if (res_count < res_cap) {
                uint8_t tun = 0, prio = 0;
                float cl = 0.0f;
                attrs_at(c->baked_spans, c->baked_span_count, fmax(0.0, total_length - 1e-3), &tun, &prio, &cl);

                resampled[res_count].x = last_x;
                resampled[res_count].y = last_y;
                resampled[res_count].arc_s = (float)total_length;
                resampled[res_count].in_tunnel = (tun != 0);
                resampled[res_count].priority = prio;
                resampled[res_count].clamp_val = cl;
                resampled[res_count].is_teleport_bridge = just_teleported;
                res_count++;
            }
        }
    }

    if (out_point_count) *out_point_count = res_count;
    return resampled;
}

/* Export path to official Zuma Deluxe CURV (.dat) binary file atomically */
bool bezier_path_export_dat(BezierPath *path, const char *out_filepath) {
    if (!path || path->node_count < 2 || !out_filepath) return false;

    /* Prune any permanently collapsed spans before export */
    bezier_path_prune_collapsed_spans(path);

    int res_count = 0;
    ResampledPathPoint *pts = bezier_path_resample(path, 1.0, 0.05, &res_count);
    if (!pts || res_count < 2) {
        if (pts) free(pts);
        return false;
    }

    /* Encode primary CURV Version 2 delta body (100% compatible with unpatched Zuma Vanilla,
     * where standard ball diameter/spacing is 0x20 = 32.0 px at 1.00 px/waypoint, Tight Clump is < 32.0 px,
     * and Loose Clump is > 32.0 px).
     *
     * In CURV Version 2 deltas (read by Zuma Vanilla):
     *   1. Teleport spans (clump >= 0.995f / Gaps = Inf) follow the ACTUAL curved Bezier trajectory
     *      along path->cache at CURV v2's maximum loose step (1.27 px/axis = ~40.6 - 57.5 px ball spacing)
     *      with real in_tunnel & priority flags from the curve, NEVER a straight Euclidean chord or fake tunnel!
     *   2. Ball Trap spans (clump <= -0.995f / 0.0 px Spacing) emit a budgeted block of stationary waypoints
     *      (16,384 total waypoints budgeted per path, safe against Zuma's 1024-ball DrawBuckets limit) with a
     *      0.01 px tangent nudge every 512 steps to maintain ball orientation, trapping balls for ~5.5+ minutes.
     *   3. At EOF (ignored by Zuma Vanilla's CurveData::Load), an optional 'ZPV1' unconstrained float32 trailer
     *      preserves true 1-step portal jumps (Gaps = Inf) and exact ball trap blocks for ZuCompleluxe (zumadisplay.dll)
     *      and lossless ZuPather re-import.
     */
    typedef struct {
        int8_t dx;
        int8_t dy;
        uint8_t in_tunnel;
        uint8_t priority;
    } DatDelta;

    typedef struct {
        float x;
        float y;
        uint8_t in_tunnel;
        uint8_t priority;
    } Zpv1Point;

    int trap_count = 0;
    if (pts[0].clamp_val <= -0.995f) trap_count++;
    for (int i = 1; i < res_count; ++i) {
        if (pts[i].clamp_val <= -0.995f && pts[i - 1].clamp_val > -0.995f) {
            trap_count++;
        }
    }
    int trap_budget_per_span = (trap_count > 0) ? (16384 / trap_count) : 0;

    int delta_cap = res_count + 16384 + 2048;
    DatDelta *deltas = (DatDelta*)malloc((size_t)delta_cap * sizeof(DatDelta));
    if (!deltas) {
        free(pts);
        return false;
    }
    int delta_count = 0;
    bool needs_zpv1 = false;

    int zpv1_cap = res_count + 16384 + 2048;
    Zpv1Point *zpv1_pts = (Zpv1Point*)malloc((size_t)zpv1_cap * sizeof(Zpv1Point));
    if (!zpv1_pts) {
        free(deltas);
        free(pts);
        return false;
    }
    int zpv1_count = 0;

    // Add first point to ZPV1
    zpv1_pts[0].x = pts[0].x;
    zpv1_pts[0].y = pts[0].y;
    zpv1_pts[0].in_tunnel = pts[0].in_tunnel ? 1 : 0;
    zpv1_pts[0].priority = pts[0].priority;
    zpv1_count = 1;

    double dec_x = (double)pts[0].x;
    double dec_y = (double)pts[0].y;

    for (int i = 1; i < res_count; ++i) {
        bool is_tp = pts[i].is_teleport_bridge;
        bool entering_trap = (i == 1 && pts[0].clamp_val <= -0.995f) ||
                             (pts[i].clamp_val <= -0.995f && pts[i - 1].clamp_val > -0.995f);

        if (entering_trap && trap_budget_per_span > 0) {
            needs_zpv1 = true;
            double tx = 1.0, ty = 0.0;
            polyline_tangent_at_s(&path->cache, (double)pts[i - 1].arc_s, &tx, &ty);
            for (int k = 0; k < trap_budget_per_span; ++k) {
                if (delta_count >= delta_cap - 8) {
                    delta_cap *= 2;
                    DatDelta *nd = (DatDelta*)realloc(deltas, (size_t)delta_cap * sizeof(DatDelta));
                    if (!nd) { free(zpv1_pts); free(deltas); free(pts); return false; }
                    deltas = nd;
                }
                if (zpv1_count >= zpv1_cap - 8) {
                    zpv1_cap *= 2;
                    Zpv1Point *nz = (Zpv1Point*)realloc(zpv1_pts, (size_t)zpv1_cap * sizeof(Zpv1Point));
                    if (!nz) { free(zpv1_pts); free(deltas); free(pts); return false; }
                    zpv1_pts = nz;
                }
                int idx = 0;
                int idy = 0;
                if (k > 0 && (k % 512 == 0)) {
                    idx = (int)round(tx * 1.0);
                    idy = (int)round(ty * 1.0);
                    if (idx == 0 && idy == 0) idx = 1;
                } else if (k > 0 && (k % 512 == 1)) {
                    idx = -(int)round(tx * 1.0);
                    idy = -(int)round(ty * 1.0);
                    if (idx == 0 && idy == 0) idx = -1;
                }
                deltas[delta_count].dx = (int8_t)idx;
                deltas[delta_count].dy = (int8_t)idy;
                deltas[delta_count].in_tunnel = pts[i - 1].in_tunnel ? 1 : 0;
                deltas[delta_count].priority = pts[i - 1].priority;
                delta_count++;

                dec_x += (double)idx * 0.01;
                dec_y += (double)idy * 0.01;

                zpv1_pts[zpv1_count].x = (float)dec_x;
                zpv1_pts[zpv1_count].y = (float)dec_y;
                zpv1_pts[zpv1_count].in_tunnel = pts[i - 1].in_tunnel ? 1 : 0;
                zpv1_pts[zpv1_count].priority = pts[i - 1].priority;
                zpv1_count++;
            }
        }

        if (is_tp) {
            needs_zpv1 = true;
            if (zpv1_count > 0) {
                zpv1_pts[zpv1_count - 1].in_tunnel |= ZPV1_FLAG_TELEPORT;
            }
            // In ZPV1, add the single jump waypoint (Gaps = Inf) with genuine tunnel state
            if (zpv1_count >= zpv1_cap - 8) {
                zpv1_cap *= 2;
                Zpv1Point *nz = (Zpv1Point*)realloc(zpv1_pts, (size_t)zpv1_cap * sizeof(Zpv1Point));
                if (!nz) { free(zpv1_pts); free(deltas); free(pts); return false; }
                zpv1_pts = nz;
            }
            zpv1_pts[zpv1_count].x = pts[i].x;
            zpv1_pts[zpv1_count].y = pts[i].y;
            zpv1_pts[zpv1_count].in_tunnel = pts[i].in_tunnel ? 1 : 0;
            zpv1_pts[zpv1_count].priority = pts[i].priority;
            zpv1_count++;

            // In CURV Version 2 (Zuma Vanilla), walk the REAL curve geometry along path->cache
            // at max loose step (~1.25 px per axis) with genuine curve attributes
            double s_cur = (double)pts[i - 1].arc_s;
            double s_end = (double)pts[i].arc_s;
            while (s_cur < s_end - 0.1) {
                double next_s = s_cur + 1.25;
                if (next_s > s_end) next_s = s_end;
                s_cur = next_s;

                float cur_x = 0.0f, cur_y = 0.0f;
                polyline_point_at_s(&path->cache, s_cur, &cur_x, &cur_y);
                uint8_t cur_tun = 0, cur_prio = 0;
                attrs_at(path->cache.baked_spans, path->cache.baked_span_count, s_cur, &cur_tun, &cur_prio, NULL);

                int idx = (int)round(((double)cur_x - dec_x) * 100.0);
                int idy = (int)round(((double)cur_y - dec_y) * 100.0);
                if (idx < -127) idx = -127;
                if (idx > 127)  idx = 127;
                if (idy < -127) idy = -127;
                if (idy > 127)  idy = 127;
                if (idx == 0 && idy == 0) continue;

                if (delta_count >= delta_cap - 8) {
                    delta_cap *= 2;
                    DatDelta *nd = (DatDelta*)realloc(deltas, (size_t)delta_cap * sizeof(DatDelta));
                    if (!nd) { free(zpv1_pts); free(deltas); free(pts); return false; }
                    deltas = nd;
                }
                deltas[delta_count].dx = (int8_t)idx;
                deltas[delta_count].dy = (int8_t)idy;
                deltas[delta_count].in_tunnel = cur_tun ? 1 : 0;
                deltas[delta_count].priority = cur_prio;
                delta_count++;

                dec_x += (double)idx * 0.01;
                dec_y += (double)idy * 0.01;
            }
            continue;
        }

        double ideal_x = (double)pts[i].x;
        double ideal_y = (double)pts[i].y;
        uint8_t target_tunnel = pts[i].in_tunnel ? 1 : 0;
        uint8_t target_prio = pts[i].priority;

        // Add to ZPV1
        if (zpv1_count >= zpv1_cap - 8) {
            zpv1_cap *= 2;
            Zpv1Point *nz = (Zpv1Point*)realloc(zpv1_pts, (size_t)zpv1_cap * sizeof(Zpv1Point));
            if (!nz) { free(zpv1_pts); free(deltas); free(pts); return false; }
            zpv1_pts = nz;
        }
        zpv1_pts[zpv1_count].x = pts[i].x;
        zpv1_pts[zpv1_count].y = pts[i].y;
        zpv1_pts[zpv1_count].in_tunnel = target_tunnel;
        zpv1_pts[zpv1_count].priority = target_prio;
        zpv1_count++;

        bool entered_catchup = false;
        while (fabs(ideal_x - dec_x) > 1.27 || fabs(ideal_y - dec_y) > 1.27) {
            entered_catchup = true;
            needs_zpv1 = true;
            if (delta_count >= delta_cap - 8) {
                delta_cap *= 2;
                DatDelta *nd = (DatDelta*)realloc(deltas, (size_t)delta_cap * sizeof(DatDelta));
                if (!nd) {
                    free(zpv1_pts);
                    free(deltas);
                    free(pts);
                    return false;
                }
                deltas = nd;
            }

            double rem_x = ideal_x - dec_x;
            double rem_y = ideal_y - dec_y;
            double max_rem = fmax(fabs(rem_x), fabs(rem_y));
            double scale = 1.27 / max_rem;
            int idx = (int)round((rem_x * scale) * 100.0);
            int idy = (int)round((rem_y * scale) * 100.0);
            if (idx < -127) idx = -127;
            if (idx > 127)  idx = 127;
            if (idy < -127) idy = -127;
            if (idy > 127)  idy = 127;
            if (idx == 0 && idy == 0) break;

            deltas[delta_count].dx = (int8_t)idx;
            deltas[delta_count].dy = (int8_t)idy;
            deltas[delta_count].in_tunnel = target_tunnel;
            deltas[delta_count].priority = target_prio;
            delta_count++;

            dec_x += (double)idx * 0.01;
            dec_y += (double)idy * 0.01;
        }

        /* Inside a continuous Loose span (> 32 px) that exceeded V2's 1.27 px axis cap,
         * carry the sub-step residual forward along the curve instead of emitting a tiny stub
         * waypoint (which would double waypoint density and turn Loose into Tight Clump in Vanilla). */
        if (entered_catchup && pts[i].clamp_val > 0.0f &&
            (i + 1 < res_count) && !pts[i + 1].is_teleport_bridge && pts[i + 1].clamp_val > 0.0f) {
            continue;
        }

        if (delta_count >= delta_cap - 8) {
            delta_cap *= 2;
            DatDelta *nd = (DatDelta*)realloc(deltas, (size_t)delta_cap * sizeof(DatDelta));
            if (!nd) {
                free(zpv1_pts);
                free(deltas);
                free(pts);
                return false;
            }
            deltas = nd;
        }

        int idx = (int)round((ideal_x - dec_x) * 100.0);
        int idy = (int)round((ideal_y - dec_y) * 100.0);
        if (idx < -127) idx = -127;
        if (idx > 127)  idx = 127;
        if (idy < -127) idy = -127;
        if (idy > 127)  idy = 127;

        deltas[delta_count].dx = (int8_t)idx;
        deltas[delta_count].dy = (int8_t)idy;
        deltas[delta_count].in_tunnel = target_tunnel;
        deltas[delta_count].priority = target_prio;
        delta_count++;

        dec_x += (double)idx * 0.01;
        dec_y += (double)idy * 0.01;
    }

    char tmp_filepath[1024];
    snprintf(tmp_filepath, sizeof(tmp_filepath), "%s.tmp", out_filepath);

    FILE *f = fopen(tmp_filepath, "wb");
    if (!f) {
        if (zpv1_pts) free(zpv1_pts);
        free(deltas);
        free(pts);
        return false;
    }

    /* 1. Header (Always Version 2 primary container for 100% Zuma Vanilla safety) */
    fwrite("CURV", 1, 4, f);
    uint32_t version = 2;
    fwrite(&version, 4, 1, f);
    uint32_t edit_type = 1;
    fwrite(&edit_type, 4, 1, f);

    /* 2. Control Points Payload: 4 bytes count + (count * 10 bytes) */
    uint32_t cp_count = (uint32_t)path->node_count;
    uint32_t edit_buf_size = 4 + (cp_count * 10);
    fwrite(&edit_buf_size, 4, 1, f);
    fwrite(&cp_count, 4, 1, f);

    for (int i = 0; i < path->node_count; ++i) {
        int32_t cx = (int32_t)roundf(path->nodes[i].x);
        int32_t cy = (int32_t)roundf(path->nodes[i].y);
        uint8_t c_tunnel = 0, c_prio = 0;
        if (path->cache.node_s) {
            double s_probe = (i == path->node_count - 1 && path->cache.node_s[i] > 1e-4)
                           ? (path->cache.node_s[i] - 1e-6)
                           : (path->cache.node_s[i] + 1e-6);
            attrs_at(path->cache.baked_spans, path->cache.baked_span_count, s_probe, &c_tunnel, &c_prio, NULL);
        }
        fwrite(&cx, 4, 1, f);
        fwrite(&cy, 4, 1, f);
        fwrite(&c_tunnel, 1, 1, f);
        fwrite(&c_prio, 1, 1, f);
    }

    /* 3. Primary Version 2 Delta Stream */
    uint32_t total_v2_points = (uint32_t)(1 + delta_count);
    fwrite(&total_v2_points, 4, 1, f);

    float first_x = pts[0].x;
    float first_y = pts[0].y;
    uint8_t first_tunnel = pts[0].in_tunnel ? 1 : 0;
    uint8_t first_prio = pts[0].priority;
    fwrite(&first_x, 4, 1, f);
    fwrite(&first_y, 4, 1, f);
    fwrite(&first_tunnel, 1, 1, f);
    fwrite(&first_prio, 1, 1, f);

    for (int i = 0; i < delta_count; ++i) {
        fwrite(&deltas[i].dx, 1, 1, f);
        fwrite(&deltas[i].dy, 1, 1, f);
        fwrite(&deltas[i].in_tunnel, 1, 1, f);
        fwrite(&deltas[i].priority, 1, 1, f);
    }
    free(deltas);

    /* 4. Optional 'ZPV1' Unconstrained Float32 Trailer at EOF (ignored by Zuma Vanilla,
     *    read by ZuCompleluxe zumadisplay.dll & ZuPather importer) */
    if (needs_zpv1) {
        fwrite("ZPV1", 1, 4, f);
        uint32_t zpv1_cnt = (uint32_t)zpv1_count;
        fwrite(&zpv1_cnt, 4, 1, f);
        for (int i = 0; i < zpv1_count; ++i) {
            float px = zpv1_pts[i].x;
            float py = zpv1_pts[i].y;
            uint8_t tun = zpv1_pts[i].in_tunnel;
            uint8_t prio = zpv1_pts[i].priority;
            fwrite(&px, 4, 1, f);
            fwrite(&py, 4, 1, f);
            fwrite(&tun, 1, 1, f);
            fwrite(&prio, 1, 1, f);
        }
    }
    free(zpv1_pts);
    free(pts);

    if (ferror(f) || fclose(f) != 0) {
        remove(tmp_filepath);
        return false;
    }

    return zp_atomic_replace_file(tmp_filepath, out_filepath);
}

const char* dat_import_error_to_string(DatImportError err) {
    switch (err) {
        case DAT_ERR_OK: return "Success";
        case DAT_ERR_INVALID_PARAM: return "Invalid input arguments.";
        case DAT_ERR_FILE_NOT_FOUND: return "Could not open file (file not found or access denied).";
        case DAT_ERR_INVALID_MAGIC: return "Invalid binary signature (expected 'CURV'). Not a valid Zuma path file.";
        case DAT_ERR_UNSUPPORTED_VERSION: return "Unsupported CURV format version (expected Zuma Deluxe v1-v2 or Zuma's Revenge v3-v15).";
        case DAT_ERR_INVALID_EDIT_TYPE: return "Unsupported CURV edit type (expected type 1).";
        case DAT_ERR_INVALID_CP_COUNT: return "Corrupted curve header: invalid control point count or buffer size mismatch.";
        case DAT_ERR_READ_CP_FAILED: return "Unexpected end of file while reading curve data.";
        case DAT_ERR_ALLOC_FAILED: return "Memory allocation failure while importing curve.";
        default: return "Unknown Zuma path import error.";
    }
}

/* Fit a cubic Bezier segment between pt_x/pt_y at k0 and k1 using least-squares,
 * with trapezoidal arc-length weighting (to eliminate clump/loose density bias)
 * and 6-iteration Newton-Raphson parameter refinement (Schneider's algorithm)
 * to accurately recover asymmetric handle lengths. */
static void fit_bezier_segment_points(
    const float *pt_x, const float *pt_y, const double *pt_s,
    uint32_t k0, uint32_t k1,
    float *out_h1x, float *out_h1y,
    float *out_h2x, float *out_h2y,
    double *out_max_err, uint32_t *out_split_k
) {
    uint32_t seg_len = (k1 >= k0) ? (k1 - k0 + 1) : 0;
    float P0x = pt_x[k0];
    float P0y = pt_y[k0];
    float P3x = pt_x[k1];
    float P3y = pt_y[k1];

    if (seg_len <= 2) {
        if (out_h1x) *out_h1x = (P3x - P0x) / 3.0f;
        if (out_h1y) *out_h1y = (P3y - P0y) / 3.0f;
        if (out_h2x) *out_h2x = -(P3x - P0x) / 3.0f;
        if (out_h2y) *out_h2y = -(P3y - P0y) / 3.0f;
        if (out_max_err) *out_max_err = 0.0;
        if (out_split_k) *out_split_k = k0;
        return;
    }

    double tot_s = pt_s[k1] - pt_s[k0];
    if (tot_s < 1e-6) {
        if (out_h1x) *out_h1x = 0.0f;
        if (out_h1y) *out_h1y = 0.0f;
        if (out_h2x) *out_h2x = 0.0f;
        if (out_h2y) *out_h2y = 0.0f;
        if (out_max_err) *out_max_err = 0.0;
        if (out_split_k) *out_split_k = k0;
        return;
    }

    for (uint32_t m = 1; m < seg_len; ++m) {
        uint32_t idx = k0 + m;
        double step = hypot((double)(pt_x[idx] - pt_x[idx - 1]), (double)(pt_y[idx] - pt_y[idx - 1]));
        if (step > 36.0) {
            if (out_h1x) *out_h1x = (P3x - P0x) / 3.0f;
            if (out_h1y) *out_h1y = (P3y - P0y) / 3.0f;
            if (out_h2x) *out_h2x = -(P3x - P0x) / 3.0f;
            if (out_h2y) *out_h2y = -(P3y - P0y) / 3.0f;
            if (out_max_err) *out_max_err = 0.0;
            if (out_split_k) *out_split_k = k0;
            return;
        }
    }

    uint32_t interior_count = (seg_len > 2) ? (seg_len - 2) : 0;
    double *t_arr = (double*)malloc(interior_count * sizeof(double));
    double *w_arr = (double*)malloc(interior_count * sizeof(double));
    if (!t_arr || !w_arr) {
        free(t_arr); free(w_arr);
        if (out_h1x) *out_h1x = (P3x - P0x) / 3.0f;
        if (out_h1y) *out_h1y = (P3y - P0y) / 3.0f;
        if (out_h2x) *out_h2x = -(P3x - P0x) / 3.0f;
        if (out_h2y) *out_h2y = -(P3y - P0y) / 3.0f;
        if (out_max_err) *out_max_err = 0.0;
        if (out_split_k) *out_split_k = k0;
        return;
    }

    for (uint32_t m = 0; m < interior_count; ++m) {
        uint32_t idx = k0 + 1 + m;
        double t = (pt_s[idx] - pt_s[k0]) / tot_s;
        if (t < 1e-4) t = 1e-4;
        if (t > 1.0 - 1e-4) t = 1.0 - 1e-4;
        t_arr[m] = t;

        /* Trapezoidal arc-length weight to eliminate clump/loose point density distortion */
        double ds = 0.5 * (pt_s[idx + 1] - pt_s[idx - 1]);
        w_arr[m] = (ds > 1e-4) ? ds : 1e-4;
    }

    double b1x = (double)P0x + (double)(P3x - P0x) / 3.0;
    double b1y = (double)P0y + (double)(P3y - P0y) / 3.0;
    double b2x = (double)P3x - (double)(P3x - P0x) / 3.0;
    double b2y = (double)P3y - (double)(P3y - P0y) / 3.0;
    double chord = hypot((double)(P3x - P0x), (double)(P3y - P0y));
    double max_h_len = (tot_s > chord ? tot_s : chord) * 1.5 + 10.0;

    for (int iter = 0; iter < 6; iter++) {
        double a11 = 0.0, a12 = 0.0, a22 = 0.0;
        double bx1 = 0.0, bx2 = 0.0, by1 = 0.0, by2 = 0.0;
        for (uint32_t m = 0; m < interior_count; ++m) {
            uint32_t idx = k0 + 1 + m;
            double t = t_arr[m];
            double w = w_arr[m];
            double u = 1.0 - t;
            double c1 = 3.0 * u * u * t;
            double c2 = 3.0 * u * t * t;
            double c0 = u * u * u;
            double c3 = t * t * t;
            double rx = (double)pt_x[idx] - c0 * (double)P0x - c3 * (double)P3x;
            double ry = (double)pt_y[idx] - c0 * (double)P0y - c3 * (double)P3y;
            a11 += w * c1 * c1;
            a12 += w * c1 * c2;
            a22 += w * c2 * c2;
            bx1 += w * c1 * rx;
            bx2 += w * c2 * rx;
            by1 += w * c1 * ry;
            by2 += w * c2 * ry;
        }

        double det = a11 * a22 - a12 * a12;
        if (fabs(det) < 1e-9) break;

        double nb1x = (a22 * bx1 - a12 * bx2) / det;
        double nb2x = (a11 * bx2 - a12 * bx1) / det;
        double nb1y = (a22 * by1 - a12 * by2) / det;
        double nb2y = (a11 * by2 - a12 * by1) / det;

        double h1 = hypot(nb1x - (double)P0x, nb1y - (double)P0y);
        double h2 = hypot(nb2x - (double)P3x, nb2y - (double)P3y);
        if (h1 <= max_h_len && h2 <= max_h_len) {
            b1x = nb1x; b1y = nb1y;
            b2x = nb2x; b2y = nb2y;
        } else {
            break;
        }

        /* Newton-Raphson parameter refinement (Schneider's algorithm) */
        if (iter < 5) {
            for (uint32_t m = 0; m < interior_count; ++m) {
                uint32_t idx = k0 + 1 + m;
                double t = t_arr[m];
                double u = 1.0 - t;

                double qx = u*u*u*(double)P0x + 3.0*u*u*t*b1x + 3.0*u*t*t*b2x + t*t*t*(double)P3x;
                double qy = u*u*u*(double)P0y + 3.0*u*u*t*b1y + 3.0*u*t*t*b2y + t*t*t*(double)P3y;

                double d1x = 3.0*u*u*(b1x - (double)P0x) + 6.0*u*t*(b2x - b1x) + 3.0*t*t*((double)P3x - b2x);
                double d1y = 3.0*u*u*(b1y - (double)P0y) + 6.0*u*t*(b2y - b1y) + 3.0*t*t*((double)P3y - b2y);

                double d2x = 6.0*u*(b2x - 2.0*b1x + (double)P0x) + 6.0*t*((double)P3x - 2.0*b2x + b1x);
                double d2y = 6.0*u*(b2y - 2.0*b1y + (double)P0y) + 6.0*t*((double)P3y - 2.0*b2y + b1y);

                double dx = qx - (double)pt_x[idx];
                double dy = qy - (double)pt_y[idx];

                double num = dx * d1x + dy * d1y;
                double den = (d1x * d1x + d1y * d1y) + (dx * d2x + dy * d2y);
                if (fabs(den) > 1e-9) {
                    double dt = num / den;
                    if (dt > 0.15) dt = 0.15;
                    if (dt < -0.15) dt = -0.15;
                    double nt = t - dt;
                    double min_t = (m > 0) ? (t_arr[m - 1] + 1e-5) : 1e-4;
                    double max_t = 1.0 - 1e-4;
                    if (nt < min_t) nt = min_t;
                    if (nt > max_t) nt = max_t;
                    t_arr[m] = nt;
                }
            }
        }
    }

    if (out_h1x) *out_h1x = (float)(b1x - (double)P0x);
    if (out_h1y) *out_h1y = (float)(b1y - (double)P0y);
    if (out_h2x) *out_h2x = (float)(b2x - (double)P3x);
    if (out_h2y) *out_h2y = (float)(b2y - (double)P3y);

    if (out_max_err) {
        double max_err = 0.0;
        uint32_t split_k = k0;
        for (uint32_t m = 0; m < interior_count; ++m) {
            uint32_t idx = k0 + 1 + m;
            double t = t_arr[m];
            double u = 1.0 - t;
            double qx = u*u*u*(double)P0x + 3.0*u*u*t*b1x + 3.0*u*t*t*b2x + t*t*t*(double)P3x;
            double qy = u*u*u*(double)P0y + 3.0*u*u*t*b1y + 3.0*u*t*t*b2y + t*t*t*(double)P3y;
            double err = hypot(qx - (double)pt_x[idx], qy - (double)pt_y[idx]);
            if (err > max_err) {
                max_err = err;
                split_k = idx;
            }
        }
        *out_max_err = max_err;
        if (out_split_k) *out_split_k = split_k;
    }

    free(t_arr);
    free(w_arr);
}

/* Helper comparison for qsort */
static int compare_uint32_asc(const void *a, const void *b) {
    uint32_t va = *(const uint32_t*)a;
    uint32_t vb = *(const uint32_t*)b;
    return (va > vb) - (va < vb);
}

/* Extract optimal Bezier anchor node indices from raw trajectory points when
 * PopCap control point metadata is missing or custom (e.g. mods, ZGR, third-party editors). */
static uint32_t* extract_adaptive_control_points(
    const float *pt_x, const float *pt_y,
    const uint8_t *pt_tunnel, const uint8_t *pt_prio,
    const double *pt_s, uint32_t pt_count,
    uint32_t *out_cp_count
) {
    if (!pt_x || !pt_y || !pt_s || pt_count < 2 || !out_cp_count) return NULL;

    uint32_t max_nodes = 256;
    uint32_t *node_arr = (uint32_t*)malloc(max_nodes * sizeof(uint32_t));
    if (!node_arr) return NULL;

    uint32_t count = 0;
    node_arr[count++] = 0;

    double last_s = 0.0;
    const double step_target = 65.0; /* target ~65 px spacing */

    for (uint32_t i = 1; i + 1 < pt_count; ++i) {
        bool add = false;
        if (pt_tunnel && pt_tunnel[i] != pt_tunnel[i - 1]) add = true;
        if (pt_prio && pt_prio[i] != pt_prio[i - 1]) add = true;
        if (pt_s[i] - last_s >= step_target) add = true;
        if (!add && i >= 8 && i + 8 < pt_count) {
            double v1x = (double)pt_x[i] - (double)pt_x[i - 8];
            double v1y = (double)pt_y[i] - (double)pt_y[i - 8];
            double v2x = (double)pt_x[i + 8] - (double)pt_x[i];
            double v2y = (double)pt_y[i + 8] - (double)pt_y[i];
            double l1 = hypot(v1x, v1y);
            double l2 = hypot(v2x, v2y);
            if (l1 > 1.0 && l2 > 1.0) {
                double dot = (v1x * v2x + v1y * v2y) / (l1 * l2);
                if (dot < 0.60) {
                    add = true;
                }
            }
        }

        if (add) {
            if (count + 2 >= max_nodes) {
                max_nodes *= 2;
                uint32_t *tmp = (uint32_t*)realloc(node_arr, max_nodes * sizeof(uint32_t));
                if (!tmp) break;
                node_arr = tmp;
            }
            node_arr[count++] = i;
            last_s = pt_s[i];
        }
    }

    node_arr[count++] = pt_count - 1;

    /* Sort and remove duplicate indices */
    qsort(node_arr, count, sizeof(uint32_t), compare_uint32_asc);
    uint32_t unique_count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (i == 0 || node_arr[i] != node_arr[unique_count - 1]) {
            node_arr[unique_count++] = node_arr[i];
        }
    }
    count = unique_count;

    /* Adaptive recursive error refinement: split segments where deviation > 1.0 px */
    const double error_tolerance = 1.0;
    for (int iter = 0; iter < 120; ++iter) {
        double worst_err = 0.0;
        uint32_t worst_split = 0;
        uint32_t insert_pos = 0;

        for (uint32_t i = 0; i + 1 < count; ++i) {
            uint32_t k0 = node_arr[i];
            uint32_t k1 = node_arr[i + 1];
            if (k1 - k0 <= 4) continue;

            double seg_err = 0.0;
            uint32_t split_k = 0;
            fit_bezier_segment_points(pt_x, pt_y, pt_s, k0, k1, NULL, NULL, NULL, NULL, &seg_err, &split_k);
            if (seg_err > worst_err && split_k > k0 && split_k < k1) {
                worst_err = seg_err;
                worst_split = split_k;
                insert_pos = i + 1;
            }
        }

        if (worst_err <= error_tolerance || worst_split == 0 || count >= 200) {
            break;
        }

        bool exists = false;
        for (uint32_t i = 0; i < count; ++i) {
            if (node_arr[i] == worst_split) { exists = true; break; }
        }
        if (exists) break;

        if (count + 1 >= max_nodes) {
            max_nodes += 64;
            uint32_t *tmp = (uint32_t*)realloc(node_arr, max_nodes * sizeof(uint32_t));
            if (!tmp) break;
            node_arr = tmp;
        }
        for (uint32_t j = count; j > insert_pos; --j) {
            node_arr[j] = node_arr[j - 1];
        }
        node_arr[insert_pos] = worst_split;
        count++;
    }

    *out_cp_count = count;
    return node_arr;
}

static inline bool is_tp_jump_at(
    uint32_t idx, uint32_t i0,
    const float *pt_x, const float *pt_y,
    bool explicit_tp_flags, const uint8_t *pt_tp
) {
    if (idx <= i0) return false;
    if (explicit_tp_flags) return (pt_tp && pt_tp[idx] != 0);
    return hypot((double)(pt_x[idx] - pt_x[idx - 1]), (double)(pt_y[idx] - pt_y[idx - 1])) > 36.0;
}

/* Extract contiguous Tunnel, Priority, Clump/Loose/Trap, and (for legacy curves) Teleport spans
 * across point range [i0 .. i1] using pre-projected Bezier arc-length coordinates bez_pt_s[]. */
static void extract_spans_from_trajectory_range(
    BezierPath *path,
    const float *pt_x, const float *pt_y,
    const uint8_t *pt_tunnel, const uint8_t *pt_priority,
    const double *bez_pt_s,
    uint32_t i0, uint32_t i1,
    bool direct_step_clump,
    bool explicit_tp_flags,
    const uint8_t *pt_tp
) {
    if (!path || !pt_x || !pt_y || !pt_tunnel || !pt_priority || !bez_pt_s || i1 <= i0) return;

    /* 1. Contiguous Tunnel runs */
    uint32_t t_start = i0;
    bool in_t = false;
    for (uint32_t i = i0; i <= i1; ++i) {
        bool jumped = is_tp_jump_at(i, i0, pt_x, pt_y, explicit_tp_flags, pt_tp);
        if (jumped && in_t) {
            double s_start = bez_pt_s[t_start];
            double s_end   = bez_pt_s[i - 1];
            if (s_end > s_start + 0.5) {
                bezier_path_add_span_from_s(path, s_start, s_end, true, 1, false, 0);
            }
            in_t = false;
        }
        if (pt_tunnel[i] != 0 && !in_t) {
            in_t = true;
            t_start = i;
        } else if (pt_tunnel[i] == 0 && in_t) {
            in_t = false;
            double s_start = bez_pt_s[t_start];
            double s_end   = bez_pt_s[i];
            if (s_end > s_start + 0.5) {
                bezier_path_add_span_from_s(path, s_start, s_end, true, 1, false, 0);
            }
        }
    }
    if (in_t) {
        double s_start = bez_pt_s[t_start];
        double s_end   = bez_pt_s[i1];
        if (s_end > s_start + 0.5) {
            bezier_path_add_span_from_s(path, s_start, s_end, true, 1, false, 0);
        }
    }

    /* 2. Contiguous Priority runs */
    uint32_t p_start = i0;
    uint8_t cur_prio = 0;
    bool in_p = false;
    for (uint32_t i = i0; i <= i1; ++i) {
        bool jumped = is_tp_jump_at(i, i0, pt_x, pt_y, explicit_tp_flags, pt_tp);
        if (jumped && in_p) {
            double s_start = bez_pt_s[p_start];
            double s_end   = bez_pt_s[i - 1];
            if (s_end > s_start + 0.5) {
                bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
            }
            in_p = false;
        }
        uint8_t p = pt_priority[i];
        if (p != 0 && (!in_p || p != cur_prio)) {
            if (in_p) {
                double s_start = bez_pt_s[p_start];
                double s_end   = bez_pt_s[i];
                if (s_end > s_start + 0.5) {
                    bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
                }
            }
            in_p = true;
            p_start = i;
            cur_prio = p;
        } else if (p == 0 && in_p) {
            in_p = false;
            double s_start = bez_pt_s[p_start];
            double s_end   = bez_pt_s[i];
            if (s_end > s_start + 0.5) {
                bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
            }
        }
    }
    if (in_p) {
        double s_start = bez_pt_s[p_start];
        double s_end   = bez_pt_s[i1];
        if (s_end > s_start + 0.5) {
            bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
        }
    }

    /* 3. Clump / Loose / Ball Trap & Teleport spans */
    uint32_t seg_n = i1 - i0 + 1;
    float *pt_cl = (float*)calloc(seg_n, sizeof(float));
    if (!pt_cl) {
        return;
    }

    for (uint32_t i = i0 + 1; i <= i1; ++i) {
        bool is_jump = is_tp_jump_at(i, i0, pt_x, pt_y, explicit_tp_flags, pt_tp);
        double step = hypot((double)(pt_x[i] - pt_x[i - 1]), (double)(pt_y[i] - pt_y[i - 1]));
        if (is_jump) {
            double s_start = bez_pt_s[i - 1];
            double s_end   = bez_pt_s[i];
            if (s_end > s_start + 1.0) {
                bezier_path_add_span_from_s_ex(path, s_start, s_end, false, 0, false, 0, true, 1.0f);
            }
            pt_cl[i - i0] = 0.0f;
        } else if (step <= 0.02) {
            pt_cl[i - i0] = -1.0f;
        } else if (direct_step_clump) {
            if (step > 1.005 || step < 0.995) {
                float cl = pixel_spacing_to_clamp((float)(step * 32.0));
                pt_cl[i - i0] = roundf(cl * 1000.0f) / 1000.0f;
            }
        } else {
            uint32_t w0 = (i >= i0 + 3) ? (i - 2) : (i0 + 1);
            uint32_t w1 = (i + 2 <= i1) ? (i + 2) : i1;
            double sum_s = 0.0;
            uint32_t cnt_s = 0;
            for (uint32_t w = w0; w <= w1; ++w) {
                if (!is_tp_jump_at(w, i0, pt_x, pt_y, explicit_tp_flags, pt_tp)) {
                    sum_s += hypot((double)(pt_x[w] - pt_x[w - 1]), (double)(pt_y[w] - pt_y[w - 1]));
                    cnt_s++;
                }
            }
            double avg_step = (cnt_s > 0) ? (sum_s / (double)cnt_s) : step;
            if (avg_step > 1.01 || avg_step < 0.99) {
                float cl = pixel_spacing_to_clamp((float)(avg_step * 32.0));
                pt_cl[i - i0] = roundf(cl * 1000.0f) / 1000.0f;
            }
        }
    }

    uint32_t c_start = i0;
    float cur_cl = 0.0f;
    double accum_cl = 0.0;
    uint32_t accum_cnt = 0;
    for (uint32_t i = i0 + 1; i <= i1 + 1; ++i) {
        bool jumped = (i <= i1) ? is_tp_jump_at(i, i0, pt_x, pt_y, explicit_tp_flags, pt_tp) : false;
        float cl = (i <= i1 && !jumped) ? pt_cl[i - i0] : 0.0f;
        bool same_run = false;
        if (!jumped && i <= i1) {
            if (fabsf(cur_cl) <= 0.0005f && fabsf(cl) <= 0.0005f) {
                same_run = true;
            } else if (fabsf(cur_cl) > 0.0005f && fabsf(cl) > 0.0005f &&
                       (cur_cl * cl > 0.0f) && fabsf(cl - cur_cl) <= 0.01f) {
                same_run = true;
            }
        }

        if (!same_run) {
            if (fabsf(cur_cl) > 0.0005f && accum_cnt >= 3) {
                float final_cl = roundf((float)(accum_cl / (double)accum_cnt) * 1000.0f) / 1000.0f;
                uint32_t end_idx = i - 1;
                double s_start = bez_pt_s[c_start];
                double s_end   = bez_pt_s[end_idx];
                if (final_cl <= -0.995f && accum_cnt >= 16 && s_end < s_start + 2.0) {
                    double max_len = path->cache.total_length;
                    double mid = 0.5 * (s_start + s_end);
                    s_start = fmax(0.0, mid - 1.0);
                    s_end   = fmin(max_len, s_start + 2.0);
                }
                if (s_end > s_start + 0.5 && fabsf(final_cl) >= 0.005f) {
                    bezier_path_add_span_from_s_ex(path, s_start, s_end, false, 0, false, 0, true, final_cl);
                }
            }
            c_start = jumped ? i : (i - 1);
            cur_cl = (i <= i1) ? pt_cl[i - i0] : 0.0f;
            accum_cl = (double)cur_cl;
            accum_cnt = 1;
        } else if (i <= i1 && fabsf(cl) > 0.001f) {
            accum_cl += (double)cl;
            accum_cnt++;
            cur_cl = (float)(accum_cl / (double)accum_cnt);
        }
    }

    free(pt_cl);
}

/* Project discrete trajectory points [k_start .. k_end] onto PathCache polyline range [s_min .. s_max] */
static void project_points_to_cache_range(
    const PathCache *c,
    const float *pt_x, const float *pt_y,
    uint32_t k_start, uint32_t k_end,
    double s_min, double s_max,
    bool explicit_tp_flags, const uint8_t *pt_tp,
    double *bez_pt_s
) {
    if (!c || c->count < 2 || k_end <= k_start) return;

    int lo = 0, hi = c->count - 2;
    while (lo < hi) {
        int mid = lo + (hi - lo + 1) / 2;
        if (c->S[mid] <= s_min + 1e-6) lo = mid;
        else hi = mid - 1;
    }
    int m_start = lo;

    lo = m_start; hi = c->count - 2;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (c->S[mid + 1] >= s_max - 1e-6) hi = mid;
        else lo = mid + 1;
    }
    int m_end = lo;

    int cur_hint_m = m_start;
    for (uint32_t i = k_start; i <= k_end; i++) {
        double ptx = (double)pt_x[i], pty = (double)pt_y[i];
        bool is_jump = (i > k_start) && (explicit_tp_flags
            ? (pt_tp && pt_tp[i] != 0)
            : (hypot((double)(pt_x[i] - pt_x[i - 1]), (double)(pt_y[i] - pt_y[i - 1])) > 36.0));
        double best_d2 = 1e30;
        double best_s = s_min;
        int best_m = cur_hint_m;

        if (i > k_start && !is_jump) {
            double step_d = hypot((double)(pt_x[i] - pt_x[i - 1]), (double)(pt_y[i] - pt_y[i - 1]));
            double win_hi = bez_pt_s[i - 1] + step_d * 2.0 + 10.0;
            int w0 = (cur_hint_m > m_start) ? (cur_hint_m - 1) : m_start;
            for (int m = w0; m <= m_end; ++m) {
                if (m > w0 && c->S[m] > win_hi) break;
                double x0 = c->x[m], y0 = c->y[m];
                double x1 = c->x[m + 1], y1 = c->y[m + 1];
                double vx = x1 - x0, vy = y1 - y0;
                double seg_len_sq = vx * vx + vy * vy;
                double t = (seg_len_sq > 1e-12) ? (((ptx - x0) * vx + (pty - y0) * vy) / seg_len_sq) : 0.0;
                if (t < 0.0) t = 0.0;
                if (t > 1.0) t = 1.0;
                double px = x0 + t * vx, py = y0 + t * vy;
                double d2 = (ptx - px) * (ptx - px) + (pty - py) * (pty - py);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best_s = c->S[m] + t * (c->S[m + 1] - c->S[m]);
                    best_m = m;
                }
            }
        }

        if (best_d2 > 4.0) {
            best_d2 = 1e30;
            for (int m = m_start; m <= m_end; ++m) {
                double x0 = c->x[m], y0 = c->y[m];
                double x1 = c->x[m + 1], y1 = c->y[m + 1];
                double vx = x1 - x0, vy = y1 - y0;
                double seg_len_sq = vx * vx + vy * vy;
                double t = (seg_len_sq > 1e-12) ? (((ptx - x0) * vx + (pty - y0) * vy) / seg_len_sq) : 0.0;
                if (t < 0.0) t = 0.0;
                if (t > 1.0) t = 1.0;
                double px = x0 + t * vx, py = y0 + t * vy;
                double d2 = (ptx - px) * (ptx - px) + (pty - py) * (pty - py);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best_s = c->S[m] + t * (c->S[m + 1] - c->S[m]);
                    best_m = m;
                }
            }
        }

        if (best_s < s_min) best_s = s_min;
        if (best_s > s_max) best_s = s_max;
        bez_pt_s[i] = best_s;
        cur_hint_m = best_m;
    }
}

/* Reconstruct multi-segment warp curve (e.g. Zuma's Revenge warp .dat or ZumaCurveEditor .txt)
 * by fitting cubic Bezier splines independently within each continuous sub-segment and linking
 * boundaries with NODE_CUSP zero-handle teleport bridges. */
static bool reconstruct_warp_segmented_bezier(
    BezierPath *path,
    const float *pt_x, const float *pt_y,
    const uint8_t *pt_tunnel, const uint8_t *pt_priority,
    const uint8_t *pt_tp, uint32_t pt_count,
    bool has_popcap_cp, uint32_t cp_count,
    const int32_t *raw_x, const int32_t *raw_y, const uint8_t *raw_flags,
    bool direct_step_clump
) {
    if (!path || !pt_x || !pt_y || !pt_tp || pt_count < 2) return false;

    uint32_t seg_count = 1;
    for (uint32_t i = 1; i < pt_count; ++i) {
        if (pt_tp[i] != 0) seg_count++;
    }

    uint32_t *seg_s0 = (uint32_t*)malloc(seg_count * sizeof(uint32_t));
    uint32_t *seg_s1 = (uint32_t*)malloc(seg_count * sizeof(uint32_t));
    int *seg_n_start = (int*)malloc(seg_count * sizeof(int));
    int *seg_n_end   = (int*)malloc(seg_count * sizeof(int));
    if (!seg_s0 || !seg_s1 || !seg_n_start || !seg_n_end) {
        free(seg_s0); free(seg_s1); free(seg_n_start); free(seg_n_end);
        return false;
    }

    uint32_t si = 0;
    seg_s0[0] = 0;
    for (uint32_t i = 1; i < pt_count; ++i) {
        if (pt_tp[i] != 0) {
            seg_s1[si++] = i - 1;
            seg_s0[si] = i;
        }
    }
    seg_s1[si] = pt_count - 1;

    /* Check if PopCap control points cleanly partition at warp flag (0x02) boundaries */
    uint32_t *cp_slice_start = (uint32_t*)calloc(seg_count, sizeof(uint32_t));
    uint32_t *cp_slice_end   = (uint32_t*)calloc(seg_count, sizeof(uint32_t));
    bool use_popcap_slices = false;
    if (has_popcap_cp && raw_x && raw_y && raw_flags && cp_count >= seg_count * 2 && cp_slice_start && cp_slice_end) {
        uint32_t split_hits = 0;
        for (uint32_t k = 0; k + 1 < cp_count; ++k) {
            if ((raw_flags[k] & 0x02u) != 0) split_hits++;
        }
        if (split_hits == seg_count - 1) {
            uint32_t s_cur = 0;
            cp_slice_start[0] = 0;
            for (uint32_t k = 0; k + 1 < cp_count; ++k) {
                if ((raw_flags[k] & 0x02u) != 0) {
                    cp_slice_end[s_cur++] = k;
                    cp_slice_start[s_cur] = k + 1;
                }
            }
            cp_slice_end[s_cur] = cp_count - 1;
            use_popcap_slices = true;
            for (uint32_t s = 0; s < seg_count; ++s) {
                if (cp_slice_end[s] <= cp_slice_start[s]) {
                    use_popcap_slices = false;
                    break;
                }
            }
        }
    }

    double *local_s = (double*)malloc(pt_count * sizeof(double));
    if (!local_s) {
        free(cp_slice_start); free(cp_slice_end);
        free(seg_s0); free(seg_s1); free(seg_n_start); free(seg_n_end);
        return false;
    }

    for (uint32_t s = 0; s < seg_count; ++s) {
        uint32_t n0 = seg_s0[s];
        uint32_t n1 = seg_s1[s];
        uint32_t seg_n = n1 - n0 + 1;

        local_s[n0] = 0.0;
        for (uint32_t k = n0 + 1; k <= n1; ++k) {
            local_s[k] = local_s[k - 1] + hypot((double)(pt_x[k] - pt_x[k - 1]), (double)(pt_y[k] - pt_y[k - 1]));
        }

        if (seg_n < 2) {
            BezierNode nd;
            memset(&nd, 0, sizeof(nd));
            nd.x = pt_x[n0];
            nd.y = pt_y[n0];
            nd.type = NODE_CUSP;
            if (s > 0) {
                BezierNode *prev = &path->nodes[seg_n_end[s - 1]];
                if (hypot((double)(nd.x - prev->x), (double)(nd.y - prev->y)) < 0.5) nd.x += 0.5f;
            }
            seg_n_start[s] = path->node_count;
            bezier_path_add_node(path, &nd);
            nd.x += 0.5f;
            seg_n_end[s] = path->node_count;
            bezier_path_add_node(path, &nd);
            continue;
        }

        uint32_t *seg_cp_idx = NULL;
        uint32_t m = 0;

        if (use_popcap_slices) {
            uint32_t c0 = cp_slice_start[s];
            uint32_t c1 = cp_slice_end[s];
            uint32_t cand_m = c1 - c0 + 1;
            uint32_t *cand_idx = (uint32_t*)malloc(cand_m * sizeof(uint32_t));
            bool ok_slice = (cand_idx != NULL);
            if (ok_slice) {
                cand_idx[0] = n0;
                cand_idx[cand_m - 1] = n1;
                double d2_start = (double)(pt_x[n0] - (float)raw_x[c0]) * (double)(pt_x[n0] - (float)raw_x[c0]) +
                                  (double)(pt_y[n0] - (float)raw_y[c0]) * (double)(pt_y[n0] - (float)raw_y[c0]);
                double d2_end   = (double)(pt_x[n1] - (float)raw_x[c1]) * (double)(pt_x[n1] - (float)raw_x[c1]) +
                                  (double)(pt_y[n1] - (float)raw_y[c1]) * (double)(pt_y[n1] - (float)raw_y[c1]);
                if (d2_start > 256.0 || d2_end > 256.0) ok_slice = false;
                uint32_t cur_start = n0;
                for (uint32_t i = 1; i + 1 < cand_m && ok_slice; ++i) {
                    float cx = (float)raw_x[c0 + i];
                    float cy = (float)raw_y[c0 + i];
                    uint32_t best_k = cur_start;
                    double best_d2 = 1e18;
                    for (uint32_t k = cur_start; k <= n1; ++k) {
                        double d2 = (double)(pt_x[k] - cx) * (double)(pt_x[k] - cx) +
                                    (double)(pt_y[k] - cy) * (double)(pt_y[k] - cy);
                        if (d2 < best_d2) {
                            best_d2 = d2;
                            best_k = k;
                        } else if (best_d2 <= 16.0 && d2 > best_d2 + 36.0) {
                            break;
                        }
                    }
                    if (best_d2 <= 25.0) {
                        cand_idx[i] = best_k;
                        cur_start = best_k;
                    } else {
                        ok_slice = false;
                    }
                }
            }
            if (ok_slice) {
                seg_cp_idx = cand_idx;
                m = cand_m;
            } else if (cand_idx) {
                free(cand_idx);
            }
        }

        if (!seg_cp_idx) {
            uint32_t *rel_idx = extract_adaptive_control_points(
                &pt_x[n0], &pt_y[n0], &pt_tunnel[n0], &pt_priority[n0],
                &local_s[n0], seg_n, &m
            );
            if (rel_idx && m >= 2) {
                for (uint32_t i = 0; i < m; ++i) rel_idx[i] += n0;
                seg_cp_idx = rel_idx;
            } else {
                if (rel_idx) free(rel_idx);
                seg_cp_idx = (uint32_t*)malloc(2 * sizeof(uint32_t));
                if (seg_cp_idx) {
                    seg_cp_idx[0] = n0;
                    seg_cp_idx[1] = n1;
                    m = 2;
                }
            }
        }

        if (!seg_cp_idx || m < 2) {
            if (seg_cp_idx) free(seg_cp_idx);
            continue;
        }

        int base_node_idx = path->node_count;
        seg_n_start[s] = base_node_idx;
        for (uint32_t i = 0; i < m; ++i) {
            BezierNode nd;
            memset(&nd, 0, sizeof(nd));
            uint32_t k = seg_cp_idx[i];
            nd.x = pt_x[k];
            nd.y = pt_y[k];
            if (s > 0 && i == 0) {
                const BezierNode *prev_end = &path->nodes[seg_n_end[s - 1]];
                if (hypot((double)(nd.x - prev_end->x), (double)(nd.y - prev_end->y)) < 0.5) {
                    nd.x += 0.5f;
                }
            }
            nd.type = (i == 0 || i == m - 1) ? NODE_CORNER : NODE_SMOOTH;
            bezier_path_add_node(path, &nd);
        }
        seg_n_end[s] = path->node_count - 1;

        /* Chord-weighted tangent initialization within segment */
        for (uint32_t i = 0; i < m; ++i) {
            BezierNode *cur = &path->nodes[base_node_idx + (int)i];
            float p1x = cur->x, p1y = cur->y;
            float p0x = (i > 0) ? path->nodes[base_node_idx + (int)i - 1].x : p1x;
            float p0y = (i > 0) ? path->nodes[base_node_idx + (int)i - 1].y : p1y;
            float p2x = (i + 1 < m) ? path->nodes[base_node_idx + (int)i + 1].x : p1x;
            float p2y = (i + 1 < m) ? path->nodes[base_node_idx + (int)i + 1].y : p1y;
            double d_prev = hypot((double)(p1x - p0x), (double)(p1y - p0y));
            double d_next = hypot((double)(p2x - p1x), (double)(p2y - p1y));
            double tx = 0.0, ty = 0.0;
            if (i == 0 && d_next > 1e-4) {
                tx = (p2x - p1x) / d_next;
                ty = (p2y - p1y) / d_next;
            } else if (i == m - 1 && d_prev > 1e-4) {
                tx = (p1x - p0x) / d_prev;
                ty = (p1y - p0y) / d_prev;
            } else {
                double v0x = (d_prev > 1e-4) ? (p1x - p0x) / d_prev : 0.0;
                double v0y = (d_prev > 1e-4) ? (p1y - p0y) / d_prev : 0.0;
                double v1x = (d_next > 1e-4) ? (p2x - p1x) / d_next : 0.0;
                double v1y = (d_next > 1e-4) ? (p2y - p1y) / d_next : 0.0;
                tx = v0x + v1x;
                ty = v0y + v1y;
                double tlen = hypot(tx, ty);
                if (tlen > 1e-4) { tx /= tlen; ty /= tlen; }
                else if (d_next > 1e-4) { tx = (p2x - p1x) / d_next; ty = (p2y - p1y) / d_next; }
            }
            if (i + 1 < m) { cur->hout_x = (float)(tx * (d_next / 3.0)); cur->hout_y = (float)(ty * (d_next / 3.0)); }
            if (i > 0)     { cur->hin_x  = (float)(-tx * (d_prev / 3.0)); cur->hin_y = (float)(-ty * (d_prev / 3.0)); }
        }

        /* Least-squares Bezier handle refinement within segment */
        for (uint32_t i = 0; i + 1 < m; ++i) {
            uint32_t k0 = seg_cp_idx[i];
            uint32_t k1 = seg_cp_idx[i + 1];
            if (k1 > k0 + 2) {
                float h1x = 0.0f, h1y = 0.0f, h2x = 0.0f, h2y = 0.0f;
                fit_bezier_segment_points(pt_x, pt_y, local_s, k0, k1, &h1x, &h1y, &h2x, &h2y, NULL, NULL);
                path->nodes[base_node_idx + (int)i].hout_x = h1x;
                path->nodes[base_node_idx + (int)i].hout_y = h1y;
                path->nodes[base_node_idx + (int)i + 1].hin_x = h2x;
                path->nodes[base_node_idx + (int)i + 1].hin_y = h2y;
            }
        }

        /* Set node constraint types and ensure zero handles across warp bridges */
        for (uint32_t i = 1; i + 1 < m; ++i) {
            BezierNode *nd = &path->nodes[base_node_idx + (int)i];
            float len_in = hypotf(nd->hin_x, nd->hin_y);
            float len_out = hypotf(nd->hout_x, nd->hout_y);
            if (len_in > 0.1f && len_out > 0.1f) {
                float dot = (-nd->hin_x * nd->hout_x + -nd->hin_y * nd->hout_y) / (len_in * len_out);
                nd->type = (dot > 0.92f) ? NODE_SMOOTH : NODE_CORNER;
            } else {
                nd->type = NODE_CORNER;
            }
        }
        if (s > 0) {
            path->nodes[seg_n_start[s]].type = NODE_CUSP;
            path->nodes[seg_n_start[s]].hin_x = 0.0f;
            path->nodes[seg_n_start[s]].hin_y = 0.0f;
        } else {
            path->nodes[seg_n_start[s]].type = NODE_CORNER;
        }
        if (s + 1 < seg_count) {
            path->nodes[seg_n_end[s]].type = NODE_CUSP;
            path->nodes[seg_n_end[s]].hout_x = 0.0f;
            path->nodes[seg_n_end[s]].hout_y = 0.0f;
        } else {
            path->nodes[seg_n_end[s]].type = NODE_CORNER;
        }

        free(seg_cp_idx);
    }

    path_cache_update(path);

    if (path->cache.node_s && path->cache.count >= 2) {
        double *bez_pt_s = (double*)calloc(pt_count, sizeof(double));
        if (bez_pt_s) {
            for (uint32_t s = 0; s < seg_count; ++s) {
                uint32_t n0 = seg_s0[s];
                uint32_t n1 = seg_s1[s];
                if (n1 > n0) {
                    double s_min = path->cache.node_s[seg_n_start[s]];
                    double s_max = path->cache.node_s[seg_n_end[s]];
                    project_points_to_cache_range(&path->cache, pt_x, pt_y, n0, n1, s_min, s_max, true, pt_tp, bez_pt_s);
                    for (uint32_t k = n0 + 1; k <= n1; ++k) {
                        if (bez_pt_s[k] < bez_pt_s[k - 1]) bez_pt_s[k] = bez_pt_s[k - 1];
                    }
                    extract_spans_from_trajectory_range(
                        path, pt_x, pt_y, pt_tunnel, pt_priority, bez_pt_s,
                        n0, n1, direct_step_clump, true, pt_tp
                    );
                }
            }
            free(bez_pt_s);
        }
    }

    /* Emit node-anchored Teleport spans across every warp boundary */
    for (uint32_t s = 0; s + 1 < seg_count; ++s) {
        CurveSpan tp;
        memset(&tp, 0, sizeof(tp));
        tp.node_c_id = path->nodes[seg_n_end[s]].id;
        tp.off_c = 0.0f;
        tp.node_d_id = path->nodes[seg_n_start[s + 1]].id;
        tp.off_d = 0.0f;
        tp.has_clamp = true;
        tp.clamp_val = 1.0f;
        bezier_path_add_span(path, &tp);
    }

    free(local_s);
    free(cp_slice_start);
    free(cp_slice_end);
    free(seg_s0);
    free(seg_s1);
    free(seg_n_start);
    free(seg_n_end);
    return true;
}

/* Reconstruct single continuous Bezier path (supports Zuma Deluxe v1/v2 + ZPV1, single-segment ZR v3-v15, and .txt) */
static bool reconstruct_single_bezier_from_trajectory(
    BezierPath *path,
    const char *in_filepath,
    float *pt_x, float *pt_y, uint8_t *pt_tunnel, uint8_t *pt_priority, double *pt_s, uint8_t *pt_tp, uint32_t pt_count,
    float *v2_x, float *v2_y, uint8_t *v2_tunnel, uint8_t *v2_priority, double *v2_s, uint32_t v2_count,
    bool has_popcap_cp, uint32_t cp_count, const int32_t *raw_x, const int32_t *raw_y,
    bool zpv1_loaded, bool explicit_tp_flags, bool direct_step_clump
) {
    bool use_v2_geom = (zpv1_loaded && v2_x && v2_y && v2_s && v2_count > 1);
    float *geom_x = use_v2_geom ? v2_x : pt_x;
    float *geom_y = use_v2_geom ? v2_y : pt_y;
    uint8_t *geom_tunnel = use_v2_geom ? v2_tunnel : pt_tunnel;
    uint8_t *geom_priority = use_v2_geom ? v2_priority : pt_priority;
    double *geom_s = use_v2_geom ? v2_s : pt_s;
    uint32_t geom_count = use_v2_geom ? v2_count : pt_count;

    uint32_t *geom_cp_idx = NULL;
    bool *geom_cp_matched = NULL;
    if (has_popcap_cp && cp_count >= 2 && raw_x && raw_y) {
        geom_cp_idx = (uint32_t*)malloc(cp_count * sizeof(uint32_t));
        geom_cp_matched = (bool*)calloc(cp_count, sizeof(bool));
        if (geom_cp_idx && geom_cp_matched) {
            geom_cp_idx[0] = 0;
            geom_cp_matched[0] = true;
            geom_cp_idx[cp_count - 1] = geom_count - 1;
            geom_cp_matched[cp_count - 1] = true;
            uint32_t cur_start = 0;
            for (uint32_t i = 1; i + 1 < cp_count; ++i) {
                float cx = (float)raw_x[i];
                float cy = (float)raw_y[i];
                uint32_t best_k = cur_start;
                double best_d2 = 1e18;
                for (uint32_t k = cur_start; k < geom_count; ++k) {
                    double d2 = (double)(geom_x[k] - cx) * (double)(geom_x[k] - cx) +
                                (double)(geom_y[k] - cy) * (double)(geom_y[k] - cy);
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_k = k;
                    } else if (best_d2 <= 16.0 && d2 > best_d2 + 36.0) {
                        break;
                    }
                }
                if (best_d2 <= 25.0) {
                    geom_cp_idx[i] = best_k;
                    geom_cp_matched[i] = true;
                    if (best_k + 1 < geom_count) cur_start = best_k;
                } else {
                    geom_cp_idx[i] = cur_start;
                    geom_cp_matched[i] = false;
                }
            }
        }
    } else {
        geom_cp_idx = extract_adaptive_control_points(geom_x, geom_y, geom_tunnel, geom_priority, geom_s, geom_count, &cp_count);
        if (geom_cp_idx && cp_count >= 2) {
            geom_cp_matched = (bool*)calloc(cp_count, sizeof(bool));
            if (geom_cp_matched) {
                for (uint32_t i = 0; i < cp_count; ++i) geom_cp_matched[i] = true;
            }
        }
    }

    if (geom_cp_idx && geom_cp_matched && cp_count >= 2) {
        for (uint32_t i = 0; i < cp_count; ++i) {
            BezierNode node;
            memset(&node, 0, sizeof(BezierNode));
            uint32_t k = geom_cp_idx[i];
            if (geom_cp_matched[i] && k < geom_count) {
                node.x = geom_x[k];
                node.y = geom_y[k];
            } else if (has_popcap_cp && raw_x && raw_y) {
                node.x = (float)raw_x[i];
                node.y = (float)raw_y[i];
            } else if (k < geom_count) {
                node.x = geom_x[k];
                node.y = geom_y[k];
            }
            node.type = (i == 0 || i == cp_count - 1) ? NODE_CORNER : NODE_SMOOTH;
            bezier_path_add_node(path, &node);
        }

        for (uint32_t i = 0; i < cp_count; ++i) {
            float p1x = path->nodes[i].x, p1y = path->nodes[i].y;
            float p0x = (i > 0) ? path->nodes[i - 1].x : p1x;
            float p0y = (i > 0) ? path->nodes[i - 1].y : p1y;
            float p2x = (i + 1 < cp_count) ? path->nodes[i + 1].x : p1x;
            float p2y = (i + 1 < cp_count) ? path->nodes[i + 1].y : p1y;

            double d_prev = hypot((double)(p1x - p0x), (double)(p1y - p0y));
            double d_next = hypot((double)(p2x - p1x), (double)(p2y - p1y));
            double tx = 0.0, ty = 0.0;
            if (i == 0) {
                if (d_next > 1e-4) { tx = (p2x - p1x) / d_next; ty = (p2y - p1y) / d_next; }
            } else if (i == cp_count - 1) {
                if (d_prev > 1e-4) { tx = (p1x - p0x) / d_prev; ty = (p1y - p0y) / d_prev; }
            } else {
                double v0x = (d_prev > 1e-4) ? (p1x - p0x) / d_prev : 0.0;
                double v0y = (d_prev > 1e-4) ? (p1y - p0y) / d_prev : 0.0;
                double v1x = (d_next > 1e-4) ? (p2x - p1x) / d_next : 0.0;
                double v1y = (d_next > 1e-4) ? (p2y - p1y) / d_next : 0.0;
                tx = v0x + v1x;
                ty = v0y + v1y;
                double tlen = hypot(tx, ty);
                if (tlen > 1e-4) { tx /= tlen; ty /= tlen; }
                else if (d_next > 1e-4) { tx = (p2x - p1x) / d_next; ty = (p2y - p1y) / d_next; }
            }

            if (i + 1 < cp_count) {
                path->nodes[i].hout_x = (float)(tx * (d_next / 3.0));
                path->nodes[i].hout_y = (float)(ty * (d_next / 3.0));
            }
            if (i > 0) {
                path->nodes[i].hin_x = (float)(-tx * (d_prev / 3.0));
                path->nodes[i].hin_y = (float)(-ty * (d_prev / 3.0));
            }
        }

        for (uint32_t i = 0; i + 1 < cp_count; ++i) {
            if (geom_cp_matched[i] && geom_cp_matched[i + 1]) {
                uint32_t k0 = geom_cp_idx[i];
                uint32_t k1 = geom_cp_idx[i + 1];
                if (k1 > k0 + 2) {
                    bool has_jump = false;
                    if (!use_v2_geom) {
                        for (uint32_t m = k0 + 1; m <= k1; ++m) {
                            bool is_jump = explicit_tp_flags ? (pt_tp && pt_tp[m] != 0) : (hypot((double)(geom_x[m] - geom_x[m - 1]), (double)(geom_y[m] - geom_y[m - 1])) > 36.0);
                            if (is_jump) { has_jump = true; break; }
                        }
                    }
                    if (!has_jump) {
                        float h1x = 0.0f, h1y = 0.0f, h2x = 0.0f, h2y = 0.0f;
                        fit_bezier_segment_points(geom_x, geom_y, geom_s, k0, k1, &h1x, &h1y, &h2x, &h2y, NULL, NULL);
                        path->nodes[i].hout_x = h1x;
                        path->nodes[i].hout_y = h1y;
                        path->nodes[i + 1].hin_x = h2x;
                        path->nodes[i + 1].hin_y = h2y;
                        continue;
                    }
                }
            }

            if (geom_cp_matched[i]) {
                uint32_t k0 = geom_cp_idx[i];
                uint32_t k_end = k0;
                while (k_end + 1 < geom_count) {
                    bool is_jump = use_v2_geom ? false : (explicit_tp_flags ? (pt_tp && pt_tp[k_end + 1] != 0) : (hypot((double)(geom_x[k_end + 1] - geom_x[k_end]), (double)(geom_y[k_end + 1] - geom_y[k_end])) > 36.0));
                    if (is_jump) break;
                    k_end++;
                    if (geom_cp_matched[i + 1] && k_end >= geom_cp_idx[i + 1]) break;
                }
                if (k_end >= k0 + 4) {
                    float h1x = 0.0f, h1y = 0.0f;
                    fit_bezier_segment_points(geom_x, geom_y, geom_s, k0, k_end, &h1x, &h1y, NULL, NULL, NULL, NULL);
                    path->nodes[i].hout_x = h1x;
                    path->nodes[i].hout_y = h1y;
                }
            }
            if (geom_cp_matched[i + 1]) {
                uint32_t k1 = geom_cp_idx[i + 1];
                uint32_t k_start = k1;
                while (k_start > 0) {
                    bool is_jump = use_v2_geom ? false : (explicit_tp_flags ? (pt_tp && pt_tp[k_start] != 0) : (hypot((double)(geom_x[k_start] - geom_x[k_start - 1]), (double)(geom_y[k_start] - geom_y[k_start - 1])) > 36.0));
                    if (is_jump) break;
                    k_start--;
                    if (geom_cp_matched[i] && k_start <= geom_cp_idx[i]) break;
                }
                if (k1 >= k_start + 4) {
                    float h2x = 0.0f, h2y = 0.0f;
                    fit_bezier_segment_points(geom_x, geom_y, geom_s, k_start, k1, NULL, NULL, &h2x, &h2y, NULL, NULL);
                    path->nodes[i + 1].hin_x = h2x;
                    path->nodes[i + 1].hin_y = h2y;
                }
            }
        }

        /* Tier 1: Companion .zupath Ground-Truth Alignment */
        bool adopted_zupath = false;
        if (in_filepath && in_filepath[0]) {
            char cand_zupath[1024];
            cand_zupath[0] = '\0';
            bool found_zp = false;

            strncpy(cand_zupath, in_filepath, sizeof(cand_zupath) - 10);
            cand_zupath[sizeof(cand_zupath) - 10] = '\0';
            char *dot = strrchr(cand_zupath, '.');
            if (dot) strcpy(dot, ".zupath");

            FILE *tz = fopen(cand_zupath, "rb");
            if (tz) {
                fclose(tz);
                found_zp = true;
            } else {
                const char *slash1 = strrchr(in_filepath, '/');
                const char *slash2 = strrchr(in_filepath, '\\');
                const char *slash = (slash1 > slash2) ? slash1 : slash2;
                const char *base = slash ? (slash + 1) : in_filepath;
                char bname[256];
                strncpy(bname, base, sizeof(bname) - 1);
                bname[sizeof(bname) - 1] = '\0';
                char *bdot = strrchr(bname, '.');
                if (bdot) *bdot = '\0';
                char *bdot2 = strrchr(bname, '.');
                if (bdot2 && (_stricmp(bdot2, ".dat") == 0)) *bdot2 = '\0';

                snprintf(cand_zupath, sizeof(cand_zupath), "canvas/%s/%s.zupath", bname, bname);
                tz = fopen(cand_zupath, "rb");
                if (!tz) {
                    snprintf(cand_zupath, sizeof(cand_zupath), "canvas/%s.zupath", bname);
                    tz = fopen(cand_zupath, "rb");
                }
#ifdef _WIN32
                if (!tz) {
                    char exe_dir[1024];
                    DWORD elen = GetModuleFileNameA(NULL, exe_dir, sizeof(exe_dir));
                    if (elen > 0 && elen < sizeof(exe_dir)) {
                        char *es1 = strrchr(exe_dir, '/');
                        char *es2 = strrchr(exe_dir, '\\');
                        char *es = (es1 > es2) ? es1 : es2;
                        if (es) {
                            *es = '\0';
                            snprintf(cand_zupath, sizeof(cand_zupath), "%s/canvas/%s/%s.zupath", exe_dir, bname, bname);
                            tz = fopen(cand_zupath, "rb");
                            if (!tz) {
                                snprintf(cand_zupath, sizeof(cand_zupath), "%s/canvas/%s.zupath", exe_dir, bname);
                                tz = fopen(cand_zupath, "rb");
                            }
                        }
                    }
                }
#endif
                if (tz) {
                    fclose(tz);
                    found_zp = true;
                }
            }

            if (found_zp) {
                BezierPath *zp_arr = NULL;
                int zp_cnt = 0;
                if (bezier_path_load_zupath(&zp_arr, &zp_cnt, cand_zupath) && zp_cnt > 0) {
                    for (int c_idx = 0; c_idx < zp_cnt; ++c_idx) {
                        if (zp_arr[c_idx].node_count == (int)cp_count) {
                            bool all_match = true;
                            for (uint32_t i = 0; i < cp_count; ++i) {
                                float dx = path->nodes[i].x - zp_arr[c_idx].nodes[i].x;
                                float dy = path->nodes[i].y - zp_arr[c_idx].nodes[i].y;
                                if (dx * dx + dy * dy > 9.0f) { all_match = false; break; }
                            }
                            if (all_match) {
                                for (uint32_t i = 0; i < cp_count; ++i) {
                                    path->nodes[i].x      = zp_arr[c_idx].nodes[i].x;
                                    path->nodes[i].y      = zp_arr[c_idx].nodes[i].y;
                                    path->nodes[i].hin_x  = zp_arr[c_idx].nodes[i].hin_x;
                                    path->nodes[i].hin_y  = zp_arr[c_idx].nodes[i].hin_y;
                                    path->nodes[i].hout_x = zp_arr[c_idx].nodes[i].hout_x;
                                    path->nodes[i].hout_y = zp_arr[c_idx].nodes[i].hout_y;
                                    path->nodes[i].type   = zp_arr[c_idx].nodes[i].type;
                                }
                                adopted_zupath = true;
                                break;
                            }
                        }
                    }
                    for (int p = 0; p < zp_cnt; ++p) bezier_path_free(&zp_arr[p]);
                    free(zp_arr);
                }
            }
        }

        if (!adopted_zupath) {
            for (uint32_t i = 1; i + 1 < cp_count; ++i) {
                if (!geom_cp_matched[i - 1] || !geom_cp_matched[i] || !geom_cp_matched[i + 1]) continue;
                float len_in = hypotf(path->nodes[i].hin_x, path->nodes[i].hin_y);
                float len_out = hypotf(path->nodes[i].hout_x, path->nodes[i].hout_y);
                if (len_in > 0.1f && len_out > 0.1f) {
                    float dot = (-path->nodes[i].hin_x * path->nodes[i].hout_x + -path->nodes[i].hin_y * path->nodes[i].hout_y) / (len_in * len_out);
                    path->nodes[i].type = (dot > 0.92f) ? NODE_SMOOTH : NODE_CORNER;
                } else {
                    path->nodes[i].type = NODE_CORNER;
                }
            }
            path->nodes[0].type = NODE_CORNER;
            path->nodes[cp_count - 1].type = NODE_CORNER;
        }
    }

    path_cache_update(path);

    uint32_t *cp_idx = NULL;
    bool *cp_matched = NULL;
    if (!use_v2_geom) {
        cp_idx = geom_cp_idx;
        cp_matched = geom_cp_matched;
        geom_cp_idx = NULL;
        geom_cp_matched = NULL;
    } else if (cp_count >= 2 && path->node_count >= (int)cp_count) {
        cp_idx = (uint32_t*)malloc(cp_count * sizeof(uint32_t));
        cp_matched = (bool*)calloc(cp_count, sizeof(bool));
        if (cp_idx && cp_matched) {
            cp_idx[0] = 0;
            cp_matched[0] = true;
            cp_idx[cp_count - 1] = pt_count - 1;
            cp_matched[cp_count - 1] = true;
            uint32_t cur_start = 0;
            for (uint32_t i = 1; i + 1 < cp_count; ++i) {
                float cx = path->nodes[i].x;
                float cy = path->nodes[i].y;
                uint32_t best_k = cur_start;
                double best_d2 = 1e18;
                for (uint32_t k = cur_start; k < pt_count; ++k) {
                    double d2 = (double)(pt_x[k] - cx) * (double)(pt_x[k] - cx) +
                                (double)(pt_y[k] - cy) * (double)(pt_y[k] - cy);
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_k = k;
                    } else if (best_d2 <= 16.0 && d2 > best_d2 + 36.0) {
                        break;
                    }
                }
                if (best_d2 <= 25.0) {
                    cp_idx[i] = best_k;
                    cp_matched[i] = true;
                    if (best_k + 1 < pt_count) cur_start = best_k;
                } else {
                    cp_idx[i] = cur_start;
                    cp_matched[i] = false;
                }
            }
        }
    }
    if (geom_cp_idx) free(geom_cp_idx);
    if (geom_cp_matched) free(geom_cp_matched);

    if (cp_idx && cp_matched && path->cache.node_s && path->cache.count >= 2 &&
        path->cache.node_count >= (int)cp_count && path->cache.total_length > 1.0 && pt_s && pt_count > 1) {
        double *bez_pt_s = (double*)calloc(pt_count, sizeof(double));
        if (bez_pt_s) {
            PathCache *c = &path->cache;
            double *seg_s0 = c->node_s;

            uint32_t n_start = 0;
            while (n_start < cp_count && !cp_matched[n_start]) n_start++;
            while (n_start < cp_count - 1) {
                uint32_t n_end = n_start + 1;
                while (n_end < cp_count && !cp_matched[n_end]) n_end++;
                if (n_end >= cp_count) break;
                project_points_to_cache_range(
                    c, pt_x, pt_y, cp_idx[n_start], cp_idx[n_end],
                    seg_s0[n_start], seg_s0[n_end], explicit_tp_flags, pt_tp, bez_pt_s
                );
                n_start = n_end;
            }

            if (cp_count > 0 && cp_matched[0] && cp_idx[0] > 0) {
                for (uint32_t i = 0; i < cp_idx[0]; i++) bez_pt_s[i] = bez_pt_s[cp_idx[0]];
            }
            if (cp_count > 0 && cp_matched[cp_count - 1] && cp_idx[cp_count - 1] < pt_count) {
                for (uint32_t i = cp_idx[cp_count - 1]; i < pt_count; i++) bez_pt_s[i] = seg_s0[cp_count - 1];
            }

            for (uint32_t i = 1; i < pt_count; i++) {
                bool is_jump = explicit_tp_flags
                    ? (pt_tp && pt_tp[i] != 0)
                    : (hypot((double)(pt_x[i] - pt_x[i - 1]), (double)(pt_y[i] - pt_y[i - 1])) > 36.0);
                if (!is_jump && bez_pt_s[i] < bez_pt_s[i - 1]) {
                    bez_pt_s[i] = bez_pt_s[i - 1];
                }
            }

            extract_spans_from_trajectory_range(
                path, pt_x, pt_y, pt_tunnel, pt_priority, bez_pt_s,
                0, pt_count - 1, direct_step_clump, explicit_tp_flags, pt_tp
            );
            free(bez_pt_s);
        }
    }

    if (cp_idx) free(cp_idx);
    if (cp_matched) free(cp_matched);
    return true;
}

/* Import official Zuma Deluxe (v1..v2) or Zuma's Revenge (v3..v15) CURV (.dat) binary file into BezierPath.
 * Supports PopCap control points, ZPV1 trailers, Zuma's Revenge CurveDesc & warps, and ZumaCurveEditor .dat files. */
bool bezier_path_import_dat_full(BezierPath *path, const char *in_filepath, float alpha, bool *out_is_zr, DatImportError *out_error) {
    float *v2_x = NULL;
    float *v2_y = NULL;
    uint8_t *v2_tunnel = NULL;
    uint8_t *v2_priority = NULL;
    double *v2_s = NULL;
    uint32_t v2_count = 0;
    if (out_is_zr) *out_is_zr = false;
    if (out_error) *out_error = DAT_ERR_OK;
    if (!path || !in_filepath) {
        if (out_error) *out_error = DAT_ERR_INVALID_PARAM;
        return false;
    }
    FILE *f = fopen(in_filepath, "rb");
    if (!f) {
        if (out_error) *out_error = DAT_ERR_FILE_NOT_FOUND;
        return false;
    }

    char magic[5] = {0};
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "CURV", 4) != 0) {
        fclose(f);
        if (out_error) *out_error = DAT_ERR_INVALID_MAGIC;
        return false;
    }

    uint32_t version = 0;
    if (fread(&version, 4, 1, f) != 1) {
        fclose(f);
        if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
        return false;
    }
    if (version == 0 || version > 15) {
        fclose(f);
        if (out_error) *out_error = DAT_ERR_UNSUPPORTED_VERSION;
        return false;
    }

    bool is_zr = (version >= 3);
    if (out_is_zr) *out_is_zr = is_zr;

    ZrCurveParams zr;
    zr_curve_params_init_defaults(&zr);
    bool has_zr = false;

    bool small_version = false;
    bool has_tunnels = true;
    if (version <= 2) {
        small_version = false;
        has_tunnels = true;
    } else {
        if (version >= 8) {
            uint8_t sv = 0;
            if (fread(&sv, 1, 1, f) != 1) {
                fclose(f);
                if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                return false;
            }
            zr.small_ver = sv;
        }
        if (version >= 7) {
            if (fread(&zr.start_distance, 4, 1, f) != 1 ||
                fread(&zr.unk_54, 4, 1, f) != 1 ||
                fread(&zr.ball_repeat, 4, 1, f) != 1 ||
                fread(&zr.max_single, 4, 1, f) != 1 ||
                fread(&zr.num_colors, 4, 1, f) != 1) {
                fclose(f);
                if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                return false;
            }
            if (version <= 10) {
                uint8_t skip8[8];
                if (fread(skip8, 1, 8, f) != 8) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            }
            if (fread(&zr.speed, 4, 1, f) != 1 ||
                fread(&zr.danger_distance, 4, 1, f) != 1 ||
                fread(&zr.accel_rate, 4, 1, f) != 1 ||
                fread(&zr.max_speed, 4, 1, f) != 1 ||
                fread(&zr.score_target, 4, 1, f) != 1 ||
                fread(&zr.skull_rotation, 4, 1, f) != 1 ||
                fread(&zr.zuma_back, 4, 1, f) != 1 ||
                fread(&zr.zuma_slow, 4, 1, f) != 1) {
                fclose(f);
                if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                return false;
            }
            if (version >= 13) {
                if (fread(&zr.slow_factor, 4, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            } else {
                zr.slow_factor = 4.0f;
            }
            if (version >= 14) {
                if (fread(&zr.max_clump_size, 4, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            } else {
                zr.max_clump_size = 10;
            }
            int32_t npow = 0;
            if (fread(&npow, 4, 1, f) != 1 || npow < 0 || npow > 256) {
                fclose(f);
                if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                return false;
            }
            for (int pi = 0; pi < 14; ++pi) {
                zr.powerup_freq[pi] = 0;
                zr.powerup_max_num[pi] = 100000000;
            }
            zr.num_powerups = (npow <= 14) ? npow : 14;
            for (int32_t pi = 0; pi < npow; ++pi) {
                int32_t pf = 0, pm = 100000000;
                if (fread(&pf, 4, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
                if (version >= 12) {
                    if (fread(&pm, 4, 1, f) != 1) {
                        fclose(f);
                        if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                        return false;
                    }
                }
                if (pi < 14) {
                    zr.powerup_freq[pi] = pf;
                    zr.powerup_max_num[pi] = pm;
                }
            }
            if (version >= 12) {
                if (fread(&zr.global_powerup_freq, 4, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            } else {
                zr.global_powerup_freq = 0;
            }
            if (fread(&zr.draw_curve, 1, 1, f) != 1 ||
                fread(&zr.draw_tunnels, 1, 1, f) != 1 ||
                fread(&zr.destroy_all, 1, 1, f) != 1) {
                fclose(f);
                if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                return false;
            }
            if (version > 8) {
                if (fread(&zr.draw_pit, 1, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            }
            if (version > 9) {
                if (fread(&zr.die_at_end, 1, 1, f) != 1) {
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            }
            has_zr = true;
        }

        uint8_t b_small = 0, b_tunnels = 0;
        if (fread(&b_small, 1, 1, f) != 1 || fread(&b_tunnels, 1, 1, f) != 1) {
            fclose(f);
            if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
            return false;
        }
        small_version = (b_small != 0);
        has_tunnels = (b_tunnels != 0);
    }

    uint32_t edit_type = 0, edit_size = 0;
    uint8_t *edit_buf = NULL;
    if (!small_version) {
        if (fread(&edit_type, 4, 1, f) != 1 || fread(&edit_size, 4, 1, f) != 1) {
            fclose(f);
            if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
            return false;
        }
        if (edit_size > 16u * 1024u * 1024u) {
            fclose(f);
            if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
            return false;
        }
        if (edit_size > 0) {
            edit_buf = (uint8_t*)malloc(edit_size);
            if (edit_buf) {
                if (fread(edit_buf, 1, edit_size, f) != edit_size) {
                    free(edit_buf);
                    fclose(f);
                    if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
                    return false;
                }
            } else {
                fseek(f, (long)edit_size, SEEK_CUR);
            }
        }
    }

    bool has_popcap_cp = false;
    uint32_t cp_count = 0;
    int32_t *raw_x = NULL;
    int32_t *raw_y = NULL;
    uint8_t *raw_t = NULL;
    uint8_t *raw_p = NULL;
    uint8_t *raw_flags = NULL;

    if (edit_type == 1 && edit_buf && edit_size >= 4) {
        memcpy(&cp_count, edit_buf, 4);
        if (cp_count >= 2 && cp_count <= 65536u && (uint64_t)edit_size == 4ULL + (uint64_t)cp_count * 10ULL) {
            raw_x = (int32_t*)malloc(cp_count * sizeof(int32_t));
            raw_y = (int32_t*)malloc(cp_count * sizeof(int32_t));
            raw_t = (uint8_t*)malloc(cp_count * sizeof(uint8_t));
            raw_p = (uint8_t*)malloc(cp_count * sizeof(uint8_t));
            raw_flags = (uint8_t*)malloc(cp_count * sizeof(uint8_t));
            if (raw_x && raw_y && raw_t && raw_p && raw_flags) {
                const uint8_t *ptr = edit_buf + 4;
                for (uint32_t i = 0; i < cp_count; ++i) {
                    memcpy(&raw_x[i], ptr, 4); ptr += 4;
                    memcpy(&raw_y[i], ptr, 4); ptr += 4;
                    uint8_t f1 = *ptr++;
                    raw_flags[i] = f1;
                    raw_t[i] = (uint8_t)(f1 & 0x01u);
                    raw_p[i] = *ptr++;
                }
                has_popcap_cp = true;
            } else {
                free(raw_x); raw_x = NULL;
                free(raw_y); raw_y = NULL;
                free(raw_t); raw_t = NULL;
                free(raw_p); raw_p = NULL;
                free(raw_flags); raw_flags = NULL;
            }
        }
    }
    if (edit_buf) {
        free(edit_buf);
        edit_buf = NULL;
    }

    uint32_t pt_count = 0;
    bool has_points = (fread(&pt_count, 4, 1, f) == 1 && pt_count > 1 && pt_count <= 500000u);
    float *pt_x = NULL;
    float *pt_y = NULL;
    uint8_t *pt_tunnel = NULL;
    uint8_t *pt_priority = NULL;
    double *pt_s = NULL;
    uint8_t *pt_tp = NULL;
    bool zpv1_loaded = false;
    bool explicit_tp_flags = false;

    if (has_points) {
        pt_x = (float*)malloc(pt_count * sizeof(float));
        pt_y = (float*)malloc(pt_count * sizeof(float));
        pt_tunnel = (uint8_t*)malloc(pt_count * sizeof(uint8_t));
        pt_priority = (uint8_t*)malloc(pt_count * sizeof(uint8_t));
        pt_s = (double*)malloc(pt_count * sizeof(double));
        pt_tp = (uint8_t*)calloc(pt_count, sizeof(uint8_t));

        if (!pt_x || !pt_y || !pt_tunnel || !pt_priority || !pt_s || !pt_tp) {
            has_points = false;
            free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
            pt_x = NULL; pt_y = NULL; pt_tunnel = NULL; pt_priority = NULL; pt_s = NULL; pt_tp = NULL;
        } else if (version == 1) {
            bool ok = true;
            for (uint32_t i = 0; i < pt_count; ++i) {
                float px, py;
                uint8_t pt_t = 0, pt_p = 0;
                if (fread(&px, 4, 1, f) != 1 || fread(&py, 4, 1, f) != 1) { ok = false; break; }
                if (has_tunnels) {
                    if (fread(&pt_t, 1, 1, f) != 1 || fread(&pt_p, 1, 1, f) != 1) { ok = false; break; }
                }
                pt_x[i] = px; pt_y[i] = py; pt_tunnel[i] = pt_t; pt_priority[i] = pt_p;
                pt_s[i] = (i == 0) ? 0.0 : (pt_s[i - 1] + hypot((double)(pt_x[i] - pt_x[i - 1]), (double)(pt_y[i] - pt_y[i - 1])));
            }
            if (!ok) has_points = false;
        } else if (version >= 4) {
            explicit_tp_flags = true;
            double cur_x = 0.0, cur_y = 0.0;
            bool ok = true;
            for (uint32_t i = 0; i < pt_count; ++i) {
                uint8_t fl = 0, pr = 0;
                if (fread(&fl, 1, 1, f) != 1) { ok = false; break; }
                if (has_tunnels || version >= 15) {
                    if (fread(&pr, 1, 1, f) != 1) { ok = false; break; }
                }
                bool is_kf = ((fl & 0x02u) != 0);
                if (is_kf) {
                    float fx = 0.0f, fy = 0.0f;
                    if (fread(&fx, 4, 1, f) != 1 || fread(&fy, 4, 1, f) != 1) { ok = false; break; }
                    cur_x = (double)fx;
                    cur_y = (double)fy;
                    pt_tp[i] = (i > 0) ? 1 : 0;
                } else {
                    int8_t dx = 0, dy = 0;
                    if (fread(&dx, 1, 1, f) != 1 || fread(&dy, 1, 1, f) != 1) { ok = false; break; }
                    cur_x += (double)dx * 0.01;
                    cur_y += (double)dy * 0.01;
                    pt_tp[i] = 0;
                }
                pt_x[i] = (float)cur_x;
                pt_y[i] = (float)cur_y;
                pt_tunnel[i] = (uint8_t)(fl & 0x01u);
                pt_priority[i] = pr;
                if (i == 0) {
                    pt_s[0] = 0.0;
                } else if (pt_tp[i] != 0) {
                    pt_s[i] = pt_s[i - 1];
                } else {
                    pt_s[i] = pt_s[i - 1] + hypot(cur_x - (double)pt_x[i - 1], cur_y - (double)pt_y[i - 1]);
                }
            }
            if (!ok) has_points = false;
        } else {
            /* version == 2 or 3 */
            float first_x = 0.0f, first_y = 0.0f;
            uint8_t first_t = 0, first_p = 0;
            bool ok_first = (fread(&first_x, 4, 1, f) == 1 && fread(&first_y, 4, 1, f) == 1);
            if (ok_first && has_tunnels) {
                if (fread(&first_t, 1, 1, f) != 1 || fread(&first_p, 1, 1, f) != 1) ok_first = false;
            }
            if (ok_first) {
                pt_x[0] = first_x; pt_y[0] = first_y;
                pt_tunnel[0] = first_t; pt_priority[0] = first_p;
                pt_s[0] = 0.0;
                double cur_x = (double)first_x, cur_y = (double)first_y;
                bool ok = true;
                for (uint32_t i = 1; i < pt_count; ++i) {
                    int8_t dx = 0, dy = 0;
                    uint8_t pt_t = 0, pt_p = 0;
                    if (fread(&dx, 1, 1, f) != 1 || fread(&dy, 1, 1, f) != 1) { ok = false; break; }
                    if (has_tunnels) {
                        if (fread(&pt_t, 1, 1, f) != 1 || fread(&pt_p, 1, 1, f) != 1) { ok = false; break; }
                    }
                    cur_x += (double)dx * 0.01;
                    cur_y += (double)dy * 0.01;
                    pt_x[i] = (float)cur_x; pt_y[i] = (float)cur_y;
                    pt_tunnel[i] = pt_t; pt_priority[i] = pt_p;
                    pt_s[i] = pt_s[i - 1] + hypot((double)dx * 0.01, (double)dy * 0.01);
                }
                if (!ok) {
                    has_points = false;
                } else if (version == 2 && has_tunnels) {
                    char zpv1_magic[4];
                    uint32_t zpv1_count = 0;
                    if (fread(zpv1_magic, 1, 4, f) == 4 && memcmp(zpv1_magic, "ZPV1", 4) == 0 &&
                        fread(&zpv1_count, 4, 1, f) == 1 && zpv1_count >= 2 && zpv1_count <= 500000) {
                        float *zx = (float*)malloc((size_t)zpv1_count * sizeof(float));
                        float *zy = (float*)malloc((size_t)zpv1_count * sizeof(float));
                        uint8_t *zt = (uint8_t*)malloc((size_t)zpv1_count * sizeof(uint8_t));
                        uint8_t *zp = (uint8_t*)malloc((size_t)zpv1_count * sizeof(uint8_t));
                        double *zs = (double*)malloc((size_t)zpv1_count * sizeof(double));
                        uint8_t *ztp = (uint8_t*)calloc((size_t)zpv1_count, sizeof(uint8_t));
                        bool zok = (zx && zy && zt && zp && zs && ztp);
                        if (zok) {
                            for (uint32_t i = 0; i < zpv1_count; ++i) {
                                if (fread(&zx[i], 4, 1, f) != 1 || fread(&zy[i], 4, 1, f) != 1 ||
                                    fread(&zt[i], 1, 1, f) != 1 || fread(&zp[i], 1, 1, f) != 1) {
                                    zok = false; break;
                                }
                                if ((zt[i] & ZPV1_FLAG_TELEPORT) != 0 && (i + 1 < zpv1_count)) ztp[i + 1] = 1;
                                zt[i] = zt[i] & 0x7F;
                                zs[i] = (i == 0) ? 0.0 : (zs[i - 1] + hypot((double)(zx[i] - zx[i - 1]), (double)(zy[i] - zy[i - 1])));
                            }
                        }
                        if (zok) {
                            v2_x = pt_x; v2_y = pt_y; v2_tunnel = pt_tunnel; v2_priority = pt_priority; v2_s = pt_s; v2_count = pt_count;
                            pt_x = zx; pt_y = zy; pt_tunnel = zt; pt_priority = zp; pt_s = zs; pt_count = zpv1_count;
                            zpv1_loaded = true;
                            explicit_tp_flags = true;
                            free(pt_tp);
                            pt_tp = ztp;
                        } else {
                            free(zx); free(zy); free(zt); free(zp); free(zs); free(ztp);
                        }
                    }
                }
            } else {
                has_points = false;
            }
        }

        if (!has_points) {
            free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
            pt_x = NULL; pt_y = NULL; pt_tunnel = NULL; pt_priority = NULL; pt_s = NULL; pt_tp = NULL;
        }
    }
    fclose(f);

    if (!has_popcap_cp && !has_points) {
        free(raw_x); free(raw_y); free(raw_t); free(raw_p); free(raw_flags);
        if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
        return false;
    }

    bezier_path_clear(path);
    zr.last_skull_rotation = (zr.skull_rotation >= 0) ? (((zr.skull_rotation % 360) + 360) % 360) : 180;
    path->has_zr_params = has_zr;
    path->zr_params = zr;
    if (has_zr) path->skullrot = (int)zr_skull_rot_to_zp(zr.skull_rotation);

    if (has_points) {
        bool has_warps = false;
        if (explicit_tp_flags && !zpv1_loaded && pt_tp) {
            for (uint32_t i = 1; i < pt_count; ++i) {
                if (pt_tp[i] != 0) { has_warps = true; break; }
            }
        }
        bool direct_clump = (version == 1 || zpv1_loaded);
        if (has_warps) {
            reconstruct_warp_segmented_bezier(
                path, pt_x, pt_y, pt_tunnel, pt_priority, pt_tp, pt_count,
                has_popcap_cp, cp_count, raw_x, raw_y, raw_flags, direct_clump
            );
        } else {
            reconstruct_single_bezier_from_trajectory(
                path, in_filepath,
                pt_x, pt_y, pt_tunnel, pt_priority, pt_s, pt_tp, pt_count,
                v2_x, v2_y, v2_tunnel, v2_priority, v2_s, v2_count,
                has_popcap_cp, cp_count, raw_x, raw_y,
                zpv1_loaded, explicit_tp_flags, direct_clump
            );
        }

        free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
        free(v2_x); free(v2_y); free(v2_tunnel); free(v2_priority); free(v2_s);
    } else {
        /* Fallback when no discrete trajectory points are present: Catmull-Rom from control points */
        for (uint32_t i = 0; i < cp_count; ++i) {
            BezierNode node;
            memset(&node, 0, sizeof(BezierNode));
            node.x = (float)raw_x[i];
            node.y = (float)raw_y[i];
            node.type = (i == 0 || i == cp_count - 1) ? NODE_CORNER : NODE_SMOOTH;
            bezier_path_add_node(path, &node);
        }
        for (uint32_t i = 0; i + 1 < cp_count; ++i) {
            float p0x = (i > 0) ? (float)raw_x[i - 1] : (float)raw_x[0];
            float p0y = (i > 0) ? (float)raw_y[i - 1] : (float)raw_y[0];
            float p1x = (float)raw_x[i];
            float p1y = (float)raw_y[i];
            float p2x = (float)raw_x[i + 1];
            float p2y = (float)raw_y[i + 1];
            float p3x = (i + 2 < cp_count) ? (float)raw_x[i + 2] : (float)raw_x[cp_count - 1];
            float p3y = (i + 2 < cp_count) ? (float)raw_y[i + 2] : (float)raw_y[cp_count - 1];

            float b1x, b1y, b2x, b2y;
            catmull_rom_to_bezier(p0x, p0y, p1x, p1y, p2x, p2y, p3x, p3y, alpha, &b1x, &b1y, &b2x, &b2y);
            path->nodes[i].hout_x = b1x - p1x;
            path->nodes[i].hout_y = b1y - p1y;
            path->nodes[i + 1].hin_x = b2x - p2x;
            path->nodes[i + 1].hin_y = b2y - p2y;
        }
        path_cache_update(path);

        uint32_t t_start = 0;
        bool in_t_run = false;
        for (uint32_t i = 0; i < cp_count; ++i) {
            if (raw_t[i] != 0 && !in_t_run) {
                in_t_run = true; t_start = i;
            } else if (raw_t[i] == 0 && in_t_run) {
                in_t_run = false;
                double s_start = path->cache.node_s ? path->cache.node_s[t_start] : 0.0;
                double s_end   = path->cache.node_s ? path->cache.node_s[i] : 0.0;
                bezier_path_add_span_from_s(path, s_start, s_end, true, 1, false, 0);
            }
        }
        if (in_t_run) {
            double s_start = path->cache.node_s ? path->cache.node_s[t_start] : 0.0;
            bezier_path_add_span_from_s(path, s_start, path->cache.total_length, true, 1, false, 0);
        }

        uint32_t p_start = 0;
        uint8_t cur_prio = 0;
        bool in_p_run = false;
        for (uint32_t i = 0; i < cp_count; ++i) {
            uint8_t p = raw_p[i];
            if (p != 0 && (!in_p_run || p != cur_prio)) {
                if (in_p_run) {
                    double s_start = path->cache.node_s ? path->cache.node_s[p_start] : 0.0;
                    double s_end   = path->cache.node_s ? path->cache.node_s[i] : 0.0;
                    bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
                }
                in_p_run = true; p_start = i; cur_prio = p;
            } else if (p == 0 && in_p_run) {
                in_p_run = false;
                double s_start = path->cache.node_s ? path->cache.node_s[p_start] : 0.0;
                double s_end   = path->cache.node_s ? path->cache.node_s[i] : 0.0;
                bezier_path_add_span_from_s(path, s_start, s_end, false, 0, true, cur_prio);
            }
        }
        if (in_p_run) {
            double s_start = path->cache.node_s ? path->cache.node_s[p_start] : 0.0;
            bezier_path_add_span_from_s(path, s_start, path->cache.total_length, false, 0, true, cur_prio);
        }
    }

    free(raw_x); free(raw_y); free(raw_t); free(raw_p); free(raw_flags);

    path_cache_invalidate(path);
    path_cache_update(path);
    return true;
}

bool bezier_path_import_dat_ex(BezierPath *path, const char *in_filepath, float alpha, DatImportError *out_error) {
    return bezier_path_import_dat_full(path, in_filepath, alpha, NULL, out_error);
}

/* Backward compatible wrapper */
bool bezier_path_import_dat(BezierPath *path, const char *in_filepath, float alpha) {
    return bezier_path_import_dat_full(path, in_filepath, alpha, NULL, NULL);
}

/* ============================================================================
 * Zuma's Revenge CURV v15 (.dat) & ZumaCurveEditor (.txt) Export / Import
 * ============================================================================ */

typedef struct {
    bool    is_keyframe;
    float   x, y;
    int8_t  dx, dy;
    uint8_t in_tunnel;
    uint8_t priority;
} ZpEncodedWaypoint;

typedef struct {
    ZpEncodedWaypoint *items;
    int count;
    int cap;
} ZpEncodedWaypointVec;

static bool zp_wp_vec_push(ZpEncodedWaypointVec *v, const ZpEncodedWaypoint *w) {
    if (v->count >= v->cap) {
        int ncap = (v->cap == 0) ? 1024 : v->cap * 2;
        ZpEncodedWaypoint *na = (ZpEncodedWaypoint*)realloc(v->items, (size_t)ncap * sizeof(ZpEncodedWaypoint));
        if (!na) return false;
        v->items = na;
        v->cap = ncap;
    }
    v->items[v->count++] = *w;
    return true;
}

/* Encode one or more BezierPath tracks into a unified Zuma's Revenge / ZCE waypoint stream
 * (where both internal Teleport spans and multi-track boundaries emit native keyframe jumps). */
static bool zp_encode_paths_for_zr(BezierPath *paths, int path_count, ZpEncodedWaypointVec *out_vec) {
    if (!paths || path_count <= 0 || !out_vec) return false;
    memset(out_vec, 0, sizeof(*out_vec));

    int total_traps = 0;
    for (int p = 0; p < path_count; ++p) {
        if (paths[p].node_count < 2) continue;
        bezier_path_prune_collapsed_spans(&paths[p]);
        int rc = 0;
        ResampledPathPoint *pts = bezier_path_resample(&paths[p], 1.0, 0.05, &rc);
        if (pts && rc >= 2) {
            if (pts[0].clamp_val <= -0.995f) total_traps++;
            for (int i = 1; i < rc; ++i) {
                if (pts[i].clamp_val <= -0.995f && pts[i - 1].clamp_val > -0.995f) total_traps++;
            }
        }
        free(pts);
    }
    int trap_budget_per_span = (total_traps > 0) ? (16384 / total_traps) : 0;

    for (int p = 0; p < path_count; ++p) {
        if (paths[p].node_count < 2) continue;
        int res_count = 0;
        ResampledPathPoint *pts = bezier_path_resample(&paths[p], 1.0, 0.05, &res_count);
        if (!pts || res_count < 2) {
            free(pts);
            free(out_vec->items);
            memset(out_vec, 0, sizeof(*out_vec));
            return false;
        }

        /* Start of path p (and chained warp target if p > 0) is an absolute keyframe */
        ZpEncodedWaypoint kf0 = { true, pts[0].x, pts[0].y, 0, 0, pts[0].in_tunnel ? 1 : 0, pts[0].priority };
        if (!zp_wp_vec_push(out_vec, &kf0)) {
            free(pts); free(out_vec->items); memset(out_vec, 0, sizeof(*out_vec)); return false;
        }
        double dec_x = (double)pts[0].x;
        double dec_y = (double)pts[0].y;

        for (int i = 1; i < res_count; ++i) {
            bool entering_trap = (i == 1 && pts[0].clamp_val <= -0.995f) ||
                                 (pts[i].clamp_val <= -0.995f && pts[i - 1].clamp_val > -0.995f);
            if (entering_trap && trap_budget_per_span > 0) {
                double tx = 1.0, ty = 0.0;
                polyline_tangent_at_s(&paths[p].cache, (double)pts[i - 1].arc_s, &tx, &ty);
                for (int k = 0; k < trap_budget_per_span; ++k) {
                    int idx = 0, idy = 0;
                    if (k > 0 && (k % 512 == 0)) {
                        idx = (int)round(tx * 1.0); idy = (int)round(ty * 1.0);
                        if (idx == 0 && idy == 0) idx = 1;
                    } else if (k > 0 && (k % 512 == 1)) {
                        idx = -(int)round(tx * 1.0); idy = -(int)round(ty * 1.0);
                        if (idx == 0 && idy == 0) idx = -1;
                    }
                    ZpEncodedWaypoint tw = { false, 0, 0, (int8_t)idx, (int8_t)idy, pts[i - 1].in_tunnel ? 1 : 0, pts[i - 1].priority };
                    if (!zp_wp_vec_push(out_vec, &tw)) {
                        free(pts); free(out_vec->items); memset(out_vec, 0, sizeof(*out_vec)); return false;
                    }
                    dec_x += (double)idx * 0.01;
                    dec_y += (double)idy * 0.01;
                }
            }

            if (pts[i].is_teleport_bridge) {
                ZpEncodedWaypoint kf = { true, pts[i].x, pts[i].y, 0, 0, pts[i].in_tunnel ? 1 : 0, pts[i].priority };
                if (!zp_wp_vec_push(out_vec, &kf)) {
                    free(pts); free(out_vec->items); memset(out_vec, 0, sizeof(*out_vec)); return false;
                }
                dec_x = (double)pts[i].x;
                dec_y = (double)pts[i].y;
                continue;
            }

            double ideal_x = (double)pts[i].x;
            double ideal_y = (double)pts[i].y;
            uint8_t target_tunnel = pts[i].in_tunnel ? 1 : 0;
            uint8_t target_prio = pts[i].priority;

            bool entered_catchup = false;
            while (fabs(ideal_x - dec_x) > 1.27 || fabs(ideal_y - dec_y) > 1.27) {
                entered_catchup = true;
                double rem_x = ideal_x - dec_x;
                double rem_y = ideal_y - dec_y;
                double max_rem = fmax(fabs(rem_x), fabs(rem_y));
                double scale = 1.27 / max_rem;
                int idx = (int)round((rem_x * scale) * 100.0);
                int idy = (int)round((rem_y * scale) * 100.0);
                if (idx < -127) idx = -127;
                if (idx > 127)  idx = 127;
                if (idy < -127) idy = -127;
                if (idy > 127)  idy = 127;
                if (idx == 0 && idy == 0) break;

                ZpEncodedWaypoint dw = { false, 0, 0, (int8_t)idx, (int8_t)idy, target_tunnel, target_prio };
                if (!zp_wp_vec_push(out_vec, &dw)) {
                    free(pts); free(out_vec->items); memset(out_vec, 0, sizeof(*out_vec)); return false;
                }
                dec_x += (double)idx * 0.01;
                dec_y += (double)idy * 0.01;
            }

            if (entered_catchup && pts[i].clamp_val > 0.0f &&
                (i + 1 < res_count) && !pts[i + 1].is_teleport_bridge && pts[i + 1].clamp_val > 0.0f) {
                continue;
            }

            int idx = (int)round((ideal_x - dec_x) * 100.0);
            int idy = (int)round((ideal_y - dec_y) * 100.0);
            if (idx < -127) idx = -127;
            if (idx > 127)  idx = 127;
            if (idy < -127) idy = -127;
            if (idy > 127)  idy = 127;

            ZpEncodedWaypoint dw = { false, 0, 0, (int8_t)idx, (int8_t)idy, target_tunnel, target_prio };
            if (!zp_wp_vec_push(out_vec, &dw)) {
                free(pts); free(out_vec->items); memset(out_vec, 0, sizeof(*out_vec)); return false;
            }
            dec_x += (double)idx * 0.01;
            dec_y += (double)idy * 0.01;
        }
        free(pts);
    }
    return (out_vec->count >= 2);
}

bool bezier_paths_export_zr_dat_chained(BezierPath *paths, int path_count, const char *out_filepath) {
    if (!paths || path_count <= 0 || !out_filepath) return false;

    ZpEncodedWaypointVec vec;
    if (!zp_encode_paths_for_zr(paths, path_count, &vec)) return false;

    char tmp_filepath[1024];
    snprintf(tmp_filepath, sizeof(tmp_filepath), "%s.tmp", out_filepath);
    FILE *f = fopen(tmp_filepath, "wb");
    if (!f) {
        free(vec.items);
        return false;
    }

    ZrCurveParams zr = paths[0].zr_params;
    if (!paths[0].has_zr_params) {
        zr_curve_params_init_defaults(&zr);
        if (paths[0].zr_params.speed > 0.0f) zr.speed = paths[0].zr_params.speed;
    }
    const BezierPath *end_bp = &paths[path_count - 1];
    if (end_bp->has_zr_params) {
        zr.skull_rotation = (end_bp->zr_params.skull_rotation >= 0)
            ? (((end_bp->zr_params.skull_rotation % 360) + 360) % 360)
            : -1;
    } else if (end_bp->skullrot >= 0) {
        zr.skull_rotation = zp_skull_rot_to_zr((int32_t)end_bp->skullrot);
    } else {
        zr.skull_rotation = -1;
    }
    if (zr.num_powerups <= 0 || zr.num_powerups > 14) zr.num_powerups = 14;

    /* 1. CURV v15 Header + CurveDesc */
    fwrite("CURV", 1, 4, f);
    uint32_t version = 15;
    fwrite(&version, 4, 1, f);
    fwrite(&zr.small_ver, 1, 1, f);

    fwrite(&zr.start_distance, 4, 1, f);
    fwrite(&zr.unk_54, 4, 1, f);
    fwrite(&zr.ball_repeat, 4, 1, f);
    fwrite(&zr.max_single, 4, 1, f);
    fwrite(&zr.num_colors, 4, 1, f);
    fwrite(&zr.speed, 4, 1, f);
    fwrite(&zr.danger_distance, 4, 1, f);
    fwrite(&zr.accel_rate, 4, 1, f);
    fwrite(&zr.max_speed, 4, 1, f);
    fwrite(&zr.score_target, 4, 1, f);
    fwrite(&zr.skull_rotation, 4, 1, f);
    fwrite(&zr.zuma_back, 4, 1, f);
    fwrite(&zr.zuma_slow, 4, 1, f);
    fwrite(&zr.slow_factor, 4, 1, f);
    fwrite(&zr.max_clump_size, 4, 1, f);
    int32_t npow = 14;
    fwrite(&npow, 4, 1, f);
    for (int i = 0; i < 14; ++i) {
        int32_t pf = zr.powerup_freq[i];
        int32_t pm = zr.powerup_max_num[i];
        if (i == 4 || i == 5 || i == 6 || i == 10 || i == 11 || i == 12) pf = 0;
        fwrite(&pf, 4, 1, f);
        fwrite(&pm, 4, 1, f);
    }
    fwrite(&zr.global_powerup_freq, 4, 1, f);
    fwrite(&zr.draw_curve, 1, 1, f);
    fwrite(&zr.draw_tunnels, 1, 1, f);
    fwrite(&zr.destroy_all, 1, 1, f);
    fwrite(&zr.draw_pit, 1, 1, f);
    fwrite(&zr.die_at_end, 1, 1, f);

    uint8_t no_edit = 0;
    uint8_t has_tunnels = 1; /* Required by ZumaCurveEditor & valid in ZumasRevenge.exe */
    fwrite(&no_edit, 1, 1, f);
    fwrite(&has_tunnels, 1, 1, f);

    /* 2. PopCap Control Points Payload (edit_ver=1, edit_size = 4 + total_cp*10) */
    uint32_t total_cp = 0;
    for (int p = 0; p < path_count; ++p) {
        if (paths[p].node_count >= 2) total_cp += (uint32_t)paths[p].node_count;
    }
    uint32_t edit_ver = 1;
    uint32_t edit_size = 4 + total_cp * 10u;
    fwrite(&edit_ver, 4, 1, f);
    fwrite(&edit_size, 4, 1, f);
    fwrite(&total_cp, 4, 1, f);

    for (int p = 0; p < path_count; ++p) {
        if (paths[p].node_count < 2) continue;
        for (int i = 0; i < paths[p].node_count; ++i) {
            int32_t cx = (int32_t)roundf(paths[p].nodes[i].x);
            int32_t cy = (int32_t)roundf(paths[p].nodes[i].y);
            uint8_t c_tun = 0, c_prio = 0;
            float c_clamp = 0.0f;
            if (paths[p].cache.node_s) {
                double s_probe = (i == paths[p].node_count - 1 && paths[p].cache.node_s[i] > 1e-4)
                               ? (paths[p].cache.node_s[i] - 1e-6)
                               : (paths[p].cache.node_s[i] + 1e-6);
                attrs_at(paths[p].cache.baked_spans, paths[p].cache.baked_span_count, s_probe, &c_tun, &c_prio, &c_clamp);
            }
            uint8_t f1 = 0x04u | (c_tun ? 0x01u : 0x00u);
            if ((p + 1 < path_count && i == paths[p].node_count - 1) ||
                (i + 1 < paths[p].node_count && c_clamp >= 0.995f)) {
                f1 |= 0x02u;
            }
            fwrite(&cx, 4, 1, f);
            fwrite(&cy, 4, 1, f);
            fwrite(&f1, 1, 1, f);
            fwrite(&c_prio, 1, 1, f);
        }
    }

    /* 3. Zuma's Revenge CURV v15 Waypoint Stream (NO trailing bytes after wp_count) */
    uint32_t wp_count = (uint32_t)vec.count;
    fwrite(&wp_count, 4, 1, f);
    for (int i = 0; i < vec.count; ++i) {
        const ZpEncodedWaypoint *w = &vec.items[i];
        uint8_t fl = (w->in_tunnel ? 0x01u : 0x00u) | (w->is_keyframe ? 0x02u : 0x00u);
        fwrite(&fl, 1, 1, f);
        fwrite(&w->priority, 1, 1, f);
        if (w->is_keyframe) {
            fwrite(&w->x, 4, 1, f);
            fwrite(&w->y, 4, 1, f);
        } else {
            fwrite(&w->dx, 1, 1, f);
            fwrite(&w->dy, 1, 1, f);
        }
    }

    free(vec.items);
    if (ferror(f) || fclose(f) != 0) {
        remove(tmp_filepath);
        return false;
    }
    return zp_atomic_replace_file(tmp_filepath, out_filepath);
}

bool bezier_path_export_zr_dat(BezierPath *path, const char *out_filepath) {
    return bezier_paths_export_zr_dat_chained(path, 1, out_filepath);
}

bool bezier_paths_export_zce_txt(BezierPath *paths, int path_count, const char *out_filepath, bool as_zr) {
    if (!paths || path_count <= 0 || !out_filepath) return false;

    for (int p = 0; p < path_count; ++p) {
        if (paths[p].has_zr_params || bezier_path_has_teleport(&paths[p])) {
            as_zr = true;
            break;
        }
    }
    if (path_count > 1) as_zr = true;

    ZpEncodedWaypointVec vec;
    if (!zp_encode_paths_for_zr(paths, path_count, &vec)) return false;

    char tmp_filepath[1024];
    snprintf(tmp_filepath, sizeof(tmp_filepath), "%s.tmp", out_filepath);
    FILE *f = fopen(tmp_filepath, "w");
    if (!f) {
        free(vec.items);
        return false;
    }

    fprintf(f, "#Zuma Curve Editor\n");
    fprintf(f, "#Generated by ZuPather\n");

    if (as_zr) {
        ZrCurveParams zr = paths[0].zr_params;
        if (!paths[0].has_zr_params) {
            zr_curve_params_init_defaults(&zr);
            if (paths[0].zr_params.speed > 0.0f) zr.speed = paths[0].zr_params.speed;
        }
        const BezierPath *end_bp = &paths[path_count - 1];
        if (end_bp->has_zr_params) {
            zr.skull_rotation = (end_bp->zr_params.skull_rotation >= 0)
                ? (((end_bp->zr_params.skull_rotation % 360) + 360) % 360)
                : -1;
        } else if (end_bp->skullrot >= 0) {
            zr.skull_rotation = zp_skull_rot_to_zr((int32_t)end_bp->skullrot);
        } else {
            zr.skull_rotation = -1;
        }
        char buf_spd[64], buf_sf[64];
        zp_fmt_c_float(buf_spd, sizeof(buf_spd), (double)zr.speed, 4);
        zp_fmt_c_float(buf_sf, sizeof(buf_sf), (double)zr.slow_factor, 4);

        fprintf(f, "zr\n");
        fprintf(f, "z%d\n", (int)zr.start_distance);
        fprintf(f, "z%d\n", (int)zr.ball_repeat);
        fprintf(f, "z%d\n", (int)zr.max_single);
        fprintf(f, "z%d\n", (int)zr.num_colors);
        fprintf(f, "z%s\n", buf_spd);
        fprintf(f, "z%d\n", (int)zr.danger_distance);
        fprintf(f, "z%d\n", (int)zr.score_target);
        fprintf(f, "z%d\n", (int)zr.skull_rotation);
        fprintf(f, "z%d\n", (int)zr.zuma_back);
        fprintf(f, "z%d\n", (int)zr.zuma_slow);
        fprintf(f, "z%s\n", buf_sf);
        fprintf(f, "z%d\n", (int)zr.max_clump_size);
        fprintf(f, "z%s\n", (zr.destroy_all == 0) ? "True" : "False");
        fprintf(f, "z%s\n", (zr.draw_pit == 0) ? "True" : "False");
        fprintf(f, "z%s\n", (zr.die_at_end == 0) ? "True" : "False");
    } else {
        fprintf(f, "zd\n");
    }

    for (int i = 0; i < vec.count; ++i) {
        const ZpEncodedWaypoint *w = &vec.items[i];
        if (w->is_keyframe) {
            if (i > 0) fprintf(f, "=======\n");
            char bx[64], by[64];
            zp_fmt_c_float(bx, sizeof(bx), (double)w->x, 4);
            zp_fmt_c_float(by, sizeof(by), (double)w->y, 4);
            fprintf(f, "%s %s %d %d\n", bx, by, (int)w->in_tunnel, (int)w->priority);
        } else {
            fprintf(f, "%d %d %d %d\n", (int)w->dx, (int)w->dy, (int)w->in_tunnel, (int)w->priority);
        }
    }

    free(vec.items);
    if (ferror(f) || fclose(f) != 0) {
        remove(tmp_filepath);
        return false;
    }
    return zp_atomic_replace_file(tmp_filepath, out_filepath);
}

bool bezier_path_import_zce_txt(BezierPath *path, const char *in_filepath, float alpha, bool *out_is_zr, DatImportError *out_error) {
    (void)alpha;
    if (out_is_zr) *out_is_zr = false;
    if (out_error) *out_error = DAT_ERR_OK;
    if (!path || !in_filepath) {
        if (out_error) *out_error = DAT_ERR_INVALID_PARAM;
        return false;
    }
    FILE *f = fopen(in_filepath, "r");
    if (!f) {
        if (out_error) *out_error = DAT_ERR_FILE_NOT_FOUND;
        return false;
    }

    ZrCurveParams zr;
    zr_curve_params_init_defaults(&zr);
    bool is_zr = false;
    int zr_meta_idx = -1;

    int cap = 1024;
    uint32_t pt_count = 0;
    float *pt_x = (float*)malloc((size_t)cap * sizeof(float));
    float *pt_y = (float*)malloc((size_t)cap * sizeof(float));
    uint8_t *pt_tunnel = (uint8_t*)malloc((size_t)cap * sizeof(uint8_t));
    uint8_t *pt_priority = (uint8_t*)malloc((size_t)cap * sizeof(uint8_t));
    double *pt_s = (double*)malloc((size_t)cap * sizeof(double));
    uint8_t *pt_tp = (uint8_t*)calloc((size_t)cap, sizeof(uint8_t));
    if (!pt_x || !pt_y || !pt_tunnel || !pt_priority || !pt_s || !pt_tp) {
        fclose(f);
        free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
        if (out_error) *out_error = DAT_ERR_ALLOC_FAILED;
        return false;
    }

    char line[512];
    bool next_is_warp = true;
    double cur_x = 0.0, cur_y = 0.0;

    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' || isspace((unsigned char)line[len - 1]))) {
            line[--len] = '\0';
        }
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#') continue;

        if (zr_meta_idx >= 0 && zr_meta_idx < 15 && (*p == 'z' || *p == 'Z')) {
            const char *v = p + 1;
            double dv = 0.0;
            switch (zr_meta_idx) {
                case 0:  zr.start_distance  = atoi(v); break;
                case 1:  zr.ball_repeat     = atoi(v); break;
                case 2:  zr.max_single      = atoi(v); break;
                case 3:  zr.num_colors      = atoi(v); break;
                case 4:  if (zp_parse_c_double(v, &dv)) zr.speed = (float)dv; break;
                case 5:  zr.danger_distance = atoi(v); break;
                case 6:  zr.score_target    = atoi(v); break;
                case 7:  zr.skull_rotation  = atoi(v); break;
                case 8:  zr.zuma_back       = atoi(v); break;
                case 9:  zr.zuma_slow       = atoi(v); break;
                case 10: if (zp_parse_c_double(v, &dv)) zr.slow_factor = (float)dv; break;
                case 11: zr.max_clump_size  = atoi(v); break;
                case 12: zr.destroy_all     = (_stricmp(v, "true") == 0) ? 0 : 1; break;
                case 13: zr.draw_pit        = (_stricmp(v, "true") == 0) ? 0 : 1; break;
                case 14: zr.die_at_end      = (_stricmp(v, "true") == 0) ? 0 : 1; break;
            }
            zr_meta_idx++;
            continue;
        }
        zr_meta_idx = -1;

        if (_stricmp(p, "zr") == 0) {
            is_zr = true;
            zr_meta_idx = 0;
            continue;
        }
        if (_stricmp(p, "zd") == 0) {
            is_zr = false;
            continue;
        }
        if (strncmp(p, "=======", 7) == 0) {
            next_is_warp = true;
            is_zr = true;
            continue;
        }

        char t0[64], t1[64], t2[32], t3[32], extra[16];
        int nt = sscanf(p, "%63s %63s %31s %31s %15s", t0, t1, t2, t3, extra);
        if (nt != 4) continue;

        double v0 = 0.0, v1 = 0.0;
        if (!zp_parse_c_double(t0, &v0) || !zp_parse_c_double(t1, &v1)) {
            fclose(f);
            free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
            if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
            return false;
        }
        int tun = atoi(t2) > 0 ? 1 : 0;
        int prio = atoi(t3);
        if (prio < 0) prio = 0;
        if (prio > 255) prio = 255;

        if ((int)pt_count >= cap) {
            cap *= 2;
            float *nx = (float*)realloc(pt_x, (size_t)cap * sizeof(float));
            float *ny = (float*)realloc(pt_y, (size_t)cap * sizeof(float));
            uint8_t *ntn = (uint8_t*)realloc(pt_tunnel, (size_t)cap * sizeof(uint8_t));
            uint8_t *npr = (uint8_t*)realloc(pt_priority, (size_t)cap * sizeof(uint8_t));
            double *ns = (double*)realloc(pt_s, (size_t)cap * sizeof(double));
            uint8_t *ntp = (uint8_t*)realloc(pt_tp, (size_t)cap * sizeof(uint8_t));
            if (!nx || !ny || !ntn || !npr || !ns || !ntp) {
                fclose(f);
                free(nx ? nx : pt_x); free(ny ? ny : pt_y); free(ntn ? ntn : pt_tunnel);
                free(npr ? npr : pt_priority); free(ns ? ns : pt_s); free(ntp ? ntp : pt_tp);
                if (out_error) *out_error = DAT_ERR_ALLOC_FAILED;
                return false;
            }
            pt_x = nx; pt_y = ny; pt_tunnel = ntn; pt_priority = npr; pt_s = ns; pt_tp = ntp;
        }

        if (pt_count == 0 || next_is_warp) {
            cur_x = v0;
            cur_y = v1;
            pt_tp[pt_count] = (pt_count > 0 && next_is_warp) ? 1 : 0;
            next_is_warp = false;
        } else {
            cur_x += v0 * 0.01;
            cur_y += v1 * 0.01;
            pt_tp[pt_count] = 0;
        }

        pt_x[pt_count] = (float)cur_x;
        pt_y[pt_count] = (float)cur_y;
        pt_tunnel[pt_count] = (uint8_t)tun;
        pt_priority[pt_count] = (uint8_t)prio;
        pt_s[pt_count] = (pt_count == 0) ? 0.0 : ((pt_tp[pt_count] != 0)
            ? pt_s[pt_count - 1]
            : (pt_s[pt_count - 1] + hypot(cur_x - (double)pt_x[pt_count - 1], cur_y - (double)pt_y[pt_count - 1])));
        pt_count++;
    }
    fclose(f);

    if (pt_count < 2) {
        free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
        if (out_error) *out_error = DAT_ERR_READ_CP_FAILED;
        return false;
    }

    if (out_is_zr) *out_is_zr = is_zr;
    bezier_path_clear(path);
    zr.last_skull_rotation = (zr.skull_rotation >= 0) ? (((zr.skull_rotation % 360) + 360) % 360) : 180;
    path->has_zr_params = is_zr;
    path->zr_params = zr;
    if (is_zr) path->skullrot = (int)zr_skull_rot_to_zp(zr.skull_rotation);

    bool has_warps = false;
    for (uint32_t i = 1; i < pt_count; ++i) {
        if (pt_tp[i] != 0) { has_warps = true; break; }
    }
    if (has_warps) {
        reconstruct_warp_segmented_bezier(
            path, pt_x, pt_y, pt_tunnel, pt_priority, pt_tp, pt_count,
            false, 0, NULL, NULL, NULL, false
        );
    } else {
        reconstruct_single_bezier_from_trajectory(
            path, NULL,
            pt_x, pt_y, pt_tunnel, pt_priority, pt_s, pt_tp, pt_count,
            NULL, NULL, NULL, NULL, NULL, 0,
            false, 0, NULL, NULL,
            false, true, false
        );
    }

    free(pt_x); free(pt_y); free(pt_tunnel); free(pt_priority); free(pt_s); free(pt_tp);
    path_cache_invalidate(path);
    path_cache_update(path);
    return (path->node_count >= 2);
}

/* Save ZuPather sidecar format (.zupath) atomically via temp file */
bool bezier_path_save_zupath(const BezierPath *paths, int path_count, const char *out_filepath) {
    if (!out_filepath) return false;

    char tmp_filepath[1024];
    snprintf(tmp_filepath, sizeof(tmp_filepath), "%s.tmp", out_filepath);

    if (!paths || path_count <= 0) {
        remove(out_filepath);
        remove(tmp_filepath);
        return true;
    }

    FILE *f = fopen(tmp_filepath, "w");
    if (!f) return false;

    fprintf(f, "# ZuPather Vector Path Metadata (Standard C locale with '.' decimal required)\n");
    fprintf(f, "ZUPATH 1.1\n");
    fprintf(f, "PATH_COUNT %d\n\n", path_count);

    for (int p = 0; p < path_count; ++p) {
        const BezierPath *bp = &paths[p];

        char safe_name[64];
        strncpy(safe_name, bp->name[0] ? bp->name : "curve", sizeof(safe_name) - 1);
        safe_name[sizeof(safe_name) - 1] = '\0';
        for (char *c = safe_name; *c; ++c) {
            if (*c == ' ' || *c == '\t' || *c == '\r' || *c == '\n') *c = '_';
        }

        fprintf(f, "PATH %s CLOSED %d NODE_COUNT %d SPAN_COUNT %d\n",
                safe_name, bp->is_closed ? 1 : 0, bp->node_count, bp->span_count);

        if (bp->skullrot != -1) {
            fprintf(f, "SKULLROT %d\n", bp->skullrot);
        }

        if (bp->has_zr_params) {
            const ZrCurveParams *zp = &bp->zr_params;
            char f_spd[32], f_acc[32], f_maxs[32], f_slow[32];
            zp_fmt_c_float(f_spd, sizeof(f_spd), zp->speed, 6);
            zp_fmt_c_float(f_acc, sizeof(f_acc), zp->accel_rate, 6);
            zp_fmt_c_float(f_maxs, sizeof(f_maxs), zp->max_speed, 6);
            zp_fmt_c_float(f_slow, sizeof(f_slow), zp->slow_factor, 6);
            fprintf(f, "ZR_META %d %d %d %d %d %s %d %s %s %d %d %d %d %s %d %d %d %u %u %u %u %u %u\n",
                    (int)zp->start_distance, (int)zp->unk_54, (int)zp->ball_repeat,
                    (int)zp->max_single, (int)zp->num_colors, f_spd,
                    (int)zp->danger_distance, f_acc, f_maxs,
                    (int)zp->score_target, (int)zp->skull_rotation, (int)zp->zuma_back,
                    (int)zp->zuma_slow, f_slow, (int)zp->max_clump_size,
                    (int)zp->num_powerups, (int)zp->global_powerup_freq,
                    (unsigned)zp->draw_curve, (unsigned)zp->draw_tunnels,
                    (unsigned)zp->destroy_all, (unsigned)zp->draw_pit,
                    (unsigned)zp->die_at_end, (unsigned)zp->small_ver);
            fprintf(f, "ZR_POW");
            for (int pi = 0; pi < 14; ++pi) {
                fprintf(f, " %d %d", (int)zp->powerup_freq[pi], (int)zp->powerup_max_num[pi]);
            }
            fprintf(f, "\n");
        }

        for (int i = 0; i < bp->node_count; ++i) {
            const BezierNode *n = &bp->nodes[i];
            const char *type_str = "corner";
            if (n->type == NODE_SMOOTH) type_str = "smooth";
            else if (n->type == NODE_SYMMETRIC) type_str = "symmetric";
            else if (n->type == NODE_CUSP) type_str = "cusp";

            fprintf(f, "NODE %.3f %.3f %.3f %.3f %.3f %.3f %s\n",
                    n->x, n->y, n->hin_x, n->hin_y, n->hout_x, n->hout_y,
                    type_str);
        }

        for (int i = 0; i < bp->span_count; ++i) {
            const CurveSpan *sp = &bp->spans[i];
            int idx_c = bezier_path_find_node_by_id(bp, sp->node_c_id);
            int idx_d = bezier_path_find_node_by_id(bp, sp->node_d_id);
            fprintf(f, "SPAN %d %.3f %d %.3f %d %d %d %d %d %.3f\n",
                    idx_c, sp->off_c, idx_d, sp->off_d,
                    (int)sp->in_tunnel, (int)sp->priority,
                    sp->has_tunnel ? 1 : 0, sp->has_prio ? 1 : 0,
                    sp->has_clamp ? 1 : 0, sp->clamp_val);
        }

        fprintf(f, "ENDPATH\n\n");
    }

    if (ferror(f) || fclose(f) != 0) {
        remove(tmp_filepath);
        return false;
    }

    return zp_atomic_replace_file(tmp_filepath, out_filepath);
}

/* Load ZuPather sidecar format (.zupath) */
bool bezier_path_load_zupath(BezierPath **out_paths, int *out_path_count, const char *in_filepath) {
    if (out_path_count) *out_path_count = 0;
    if (out_paths) *out_paths = NULL;
    if (!in_filepath) return false;

    FILE *f = fopen(in_filepath, "r");
    if (!f) return false;

    char line[1024];
    int capacity = 4;
    int count = 0;
    BezierPath *paths = (BezierPath*)malloc(capacity * sizeof(BezierPath));
    if (!paths) {
        fclose(f);
        return false;
    }

    BezierPath *cur_path = NULL;
    bool version_verified = false;

    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || *p == '\0') continue;

        if (!version_verified) {
            if (strncmp(p, "ZUPATH 1.", 9) != 0) {
                fclose(f);
                free(paths);
                return false;
            }
            version_verified = true;
            continue;
        }

        if (strncmp(p, "PATH ", 5) == 0) {
            char name[64] = "curve";
            int is_closed = 0;
            int n_count = 0;
            int s_count = 0;
            sscanf(p + 5, "%63s CLOSED %d NODE_COUNT %d SPAN_COUNT %d", name, &is_closed, &n_count, &s_count);

            if (count >= capacity) {
                int new_cap = capacity * 2;
                BezierPath *new_paths = (BezierPath*)realloc(paths, new_cap * sizeof(BezierPath));
                if (!new_paths) {
                    for (int i = 0; i < count; ++i) bezier_path_free(&paths[i]);
                    free(paths);
                    fclose(f);
                    return false;
                }
                paths = new_paths;
                capacity = new_cap;
            }
            cur_path = &paths[count++];
            bezier_path_init(cur_path, name);
            cur_path->is_closed = (is_closed != 0);
        } else if (strncmp(p, "SKULLROT ", 9) == 0 && cur_path) {
            int sr = -1;
            if (sscanf(p + 9, "%d", &sr) == 1) {
                cur_path->skullrot = sr;
            }
        } else if (strncmp(p, "ZR_META ", 8) == 0 && cur_path) {
            int sd = 0, u54 = 0, br = 0, ms = 0, nc = 0, dd = 0, st = 0, sr = 0;
            int zb = 0, zs = 0, mcs = 0, np = 0, gpf = 0;
            unsigned dp = 1, dc = 1, da = 0, de = 0, f10 = 0, sv_u = 0;
            char s_spd[64] = "0.5", s_acc[64] = "0", s_maxs[64] = "100", s_slow[64] = "4";
            int n_meta = sscanf(p + 8,
                "%d %d %d %d %d %63s %d %63s %63s %d %d %d %d %63s %d %d %d %u %u %u %u %u %u",
                &sd, &u54, &br, &ms, &nc, s_spd, &dd, s_acc, s_maxs,
                &st, &sr, &zb, &zs, s_slow, &mcs, &np, &gpf,
                &dp, &dc, &da, &de, &f10, &sv_u);
            if (n_meta >= 22) {
                double dv = 0.0;
                if (!cur_path->has_zr_params) {
                    zr_curve_params_init_defaults(&cur_path->zr_params);
                    cur_path->has_zr_params = true;
                }
                ZrCurveParams *zp = &cur_path->zr_params;
                zp->start_distance = (int32_t)sd;
                zp->unk_54 = (int32_t)u54;
                zp->ball_repeat = (int32_t)br;
                zp->max_single = (int32_t)ms;
                zp->num_colors = (int32_t)nc;
                if (zp_parse_c_double(s_spd, &dv)) zp->speed = (float)dv;
                zp->danger_distance = (int32_t)dd;
                if (zp_parse_c_double(s_acc, &dv)) zp->accel_rate = (float)dv;
                if (zp_parse_c_double(s_maxs, &dv)) zp->max_speed = (float)dv;
                zp->score_target = (int32_t)st;
                zp->skull_rotation = (int32_t)sr;
                zp->last_skull_rotation = (zp->skull_rotation >= 0) ? (((zp->skull_rotation % 360) + 360) % 360) : 180;
                cur_path->skullrot = (int)zr_skull_rot_to_zp(zp->skull_rotation);
                zp->zuma_back = (int32_t)zb;
                zp->zuma_slow = (int32_t)zs;
                if (zp_parse_c_double(s_slow, &dv)) zp->slow_factor = (float)dv;
                zp->max_clump_size = (int32_t)mcs;
                zp->num_powerups = (int32_t)np;
                zp->global_powerup_freq = (int32_t)gpf;
                zp->draw_curve = (uint8_t)dp;
                zp->draw_tunnels = (uint8_t)dc;
                zp->destroy_all = (uint8_t)da;
                zp->draw_pit = (uint8_t)de;
                zp->die_at_end = (uint8_t)f10;
                zp->small_ver = (n_meta >= 23) ? (uint8_t)sv_u : 0;
            }
        } else if (strncmp(p, "ZR_POW ", 7) == 0 && cur_path) {
            if (!cur_path->has_zr_params) {
                zr_curve_params_init_defaults(&cur_path->zr_params);
                cur_path->has_zr_params = true;
            }
            const char *q = p + 7;
            for (int pi = 0; pi < 14; ++pi) {
                char *end1 = NULL, *end2 = NULL;
                long v1 = strtol(q, &end1, 10);
                if (end1 == q) break;
                long v2 = strtol(end1, &end2, 10);
                if (end2 == end1) break;
                cur_path->zr_params.powerup_freq[pi] = (int32_t)v1;
                cur_path->zr_params.powerup_max_num[pi] = (int32_t)v2;
                q = end2;
            }
        } else if (strncmp(p, "NODE ", 5) == 0 && cur_path) {
            float x, y, hin_x, hin_y, hout_x, hout_y;
            char type_str[32] = "corner";
            int legacy_tun = 0, legacy_prio = 0;

            int parsed = sscanf(p + 5, "%f %f %f %f %f %f %31s %d %d",
                                &x, &y, &hin_x, &hin_y, &hout_x, &hout_y,
                                type_str, &legacy_tun, &legacy_prio);
            if (parsed >= 6) {
                BezierNode node;
                memset(&node, 0, sizeof(BezierNode));
                node.x = x;
                node.y = y;
                node.hin_x = hin_x;
                node.hin_y = hin_y;
                node.hout_x = hout_x;
                node.hout_y = hout_y;

                if (strcmp(type_str, "smooth") == 0) node.type = NODE_SMOOTH;
                else if (strcmp(type_str, "symmetric") == 0) node.type = NODE_SYMMETRIC;
                else if (strcmp(type_str, "cusp") == 0) node.type = NODE_CUSP;
                else node.type = NODE_CORNER;

                bezier_path_add_node(cur_path, &node);
            }
        } else if (strncmp(p, "SPAN ", 5) == 0 && cur_path) {
            int idx_c = 0, idx_d = 0;
            float off_c = 0.0f, off_d = 0.0f;
            int tun = 0, prio = 0, has_tun = 1, has_p = 1, has_cl = 0;
            float cl_val = 0.0f;
            int n_parsed = sscanf(p + 5, "%d %f %d %f %d %d %d %d %d %f",
                                  &idx_c, &off_c, &idx_d, &off_d, &tun, &prio, &has_tun, &has_p, &has_cl, &cl_val);
            if (n_parsed >= 6) {
                if (idx_c >= 0 && idx_c < cur_path->node_count &&
                    idx_d >= 0 && idx_d < cur_path->node_count) {
                    CurveSpan sp;
                    memset(&sp, 0, sizeof(CurveSpan));
                    sp.node_c_id = cur_path->nodes[idx_c].id;
                    sp.off_c = off_c;
                    sp.node_d_id = cur_path->nodes[idx_d].id;
                    sp.off_d = off_d;
                    sp.in_tunnel = (uint8_t)tun;
                    sp.priority = (uint8_t)prio;
                    sp.has_tunnel = (has_tun != 0);
                    sp.has_prio = (has_p != 0);
                    if (n_parsed >= 10) {
                        sp.has_clamp = (has_cl != 0);
                        sp.clamp_val = cl_val;
                    }
                    bezier_path_add_span(cur_path, &sp);
                }
            }
        } else if (strncmp(p, "ENDPATH", 7) == 0) {
            if (cur_path) {
                path_cache_update(cur_path);
            }
            cur_path = NULL;
        }
    }

    fclose(f);

    if (count == 0) {
        free(paths);
        return false;
    }

    if (out_paths) *out_paths = paths;
    if (out_path_count) *out_path_count = count;
    return true;
}
