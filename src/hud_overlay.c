#include "ui/zupather_clay.h"
#include "hud_overlay.h"
#include "undo_redo.h"
#include "dialog_modals.h"

/* High-Performance HUD Rendering Helpers */
static void blit_hud_surface(HDC dst_dc, int x, int y, int w, int h, HDC src_dc, BYTE alpha) {
    if (alpha >= 255 || g_perf_direct_blit) {
        BitBlt(dst_dc, x, y, w, h, src_dc, 0, 0, SRCCOPY);
    } else {
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alpha, 0 };
        GdiAlphaBlend(dst_dc, x, y, w, h, src_dc, 0, 0, w, h, bf);
    }
}

typedef struct {
    HDC dc;
    HBITMAP bm;
    HBITMAP old_bm;
    int w, h;
    int mode_id;
    int submode;
    bool collapsed;
    int scroll_y;
    bool is_dark;
    bool dragging_scroll;
    bool valid;
} HudGuideCache;

static HudGuideCache s_guide_cache = {0};

typedef struct {
    HDC      dc;
    HBITMAP  bm;
    HBITMAP  old_bm;
    int      w;
    int      h;
    uint64_t state_hash;
    bool     valid;
} HudPreviewTrCache;

static HudPreviewTrCache s_preview_tr_cache = {0};

static inline void fnv1a_mix_bytes(uint64_t *h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t v = *h;
    for (size_t i = 0; i < len; ++i) {
        v ^= (uint64_t)p[i];
        v *= 1099511628211ULL;
    }
    *h = v;
}

static inline void fnv1a_mix_str(uint64_t *h, const char *s) {
    uint64_t v = *h;
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            v ^= (uint64_t)(*p);
            v *= 1099511628211ULL;
        }
    }
    v ^= 0xFFULL;
    v *= 1099511628211ULL;
    *h = v;
}

static HDC hud_acquire_preview_tr_dc(HDC ref_dc, int w, int h) {
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (!s_preview_tr_cache.dc) {
        s_preview_tr_cache.dc = CreateCompatibleDC(ref_dc);
        if (!s_preview_tr_cache.dc) return NULL;
    }
    if (!s_preview_tr_cache.bm || s_preview_tr_cache.w != w || s_preview_tr_cache.h != h) {
        if (s_preview_tr_cache.bm) {
            SelectObject(s_preview_tr_cache.dc, s_preview_tr_cache.old_bm);
            DeleteObject(s_preview_tr_cache.bm);
            s_preview_tr_cache.bm = NULL;
        }
        s_preview_tr_cache.bm = CreateCompatibleBitmap(ref_dc, w, h);
        if (s_preview_tr_cache.bm) {
            s_preview_tr_cache.old_bm = (HBITMAP)SelectObject(s_preview_tr_cache.dc, s_preview_tr_cache.bm);
            s_preview_tr_cache.w = w;
            s_preview_tr_cache.h = h;
        }
        s_preview_tr_cache.valid = false;
    }
    if (s_preview_tr_cache.dc) {
        SelectClipRgn(s_preview_tr_cache.dc, NULL);
    }
    return s_preview_tr_cache.dc;
}

static void position_hud_edit_control(HWND hwnd_edit, bool is_enabled, int edit_x, int edit_y, int edit_w, int edit_h, int top_bound, int bot_bound);

static HDC hud_acquire_tr_dc(HDC ref_dc, int w, int h) {
    static HDC     s_tr_dc     = NULL;
    static HBITMAP s_tr_bm     = NULL;
    static HBITMAP s_tr_old_bm = NULL;
    static int     s_tr_cap_w  = 0;
    static int     s_tr_cap_h  = 0;

    if (w < 1) w = 1;
    if (h < 1) h = 1;

    if (!s_tr_dc) {
        s_tr_dc = CreateCompatibleDC(ref_dc);
        if (!s_tr_dc) return NULL;
    }
    if (!s_tr_bm || w > s_tr_cap_w || h > s_tr_cap_h) {
        if (s_tr_bm) {
            SelectObject(s_tr_dc, s_tr_old_bm);
            DeleteObject(s_tr_bm);
            s_tr_bm = NULL;
        }
        int new_w = (w > s_tr_cap_w) ? w : s_tr_cap_w;
        int new_h = (h > s_tr_cap_h) ? h : s_tr_cap_h;
        s_tr_bm = CreateCompatibleBitmap(ref_dc, new_w, new_h);
        if (s_tr_bm) {
            s_tr_old_bm = (HBITMAP)SelectObject(s_tr_dc, s_tr_bm);
            s_tr_cap_w = new_w;
            s_tr_cap_h = new_h;
        }
    }
    if (s_tr_dc) {
        SelectClipRgn(s_tr_dc, NULL);
    }
    return s_tr_dc;
}

static bool try_blit_guide_cache(HDC mem_dc, const RECT *rc_tl, BYTE alpha_tl,
                                 int mode_id, int submode, bool collapsed,
                                 int scroll_y, bool is_dark, bool dragging_scroll,
                                 HDC *out_dc) {
    int tl_w = rc_tl->right - rc_tl->left;
    int tl_h = rc_tl->bottom - rc_tl->top;
    if (g_perf_hud_cache && s_guide_cache.valid && s_guide_cache.dc != NULL &&
        s_guide_cache.w == tl_w && s_guide_cache.h == tl_h &&
        s_guide_cache.mode_id == mode_id && s_guide_cache.submode == submode &&
        s_guide_cache.collapsed == collapsed && s_guide_cache.scroll_y == scroll_y &&
        s_guide_cache.is_dark == is_dark && s_guide_cache.dragging_scroll == dragging_scroll) {
        blit_hud_surface(mem_dc, rc_tl->left, rc_tl->top, tl_w, tl_h, s_guide_cache.dc, alpha_tl);
        return true;
    }
    if (!s_guide_cache.dc) {
        s_guide_cache.dc = CreateCompatibleDC(mem_dc);
    }
    if (!s_guide_cache.bm || s_guide_cache.w != tl_w || s_guide_cache.h != tl_h) {
        if (s_guide_cache.bm) {
            SelectObject(s_guide_cache.dc, s_guide_cache.old_bm);
            DeleteObject(s_guide_cache.bm);
        }
        s_guide_cache.bm = CreateCompatibleBitmap(mem_dc, tl_w, tl_h);
        s_guide_cache.old_bm = (HBITMAP)SelectObject(s_guide_cache.dc, s_guide_cache.bm);
        s_guide_cache.w = tl_w;
        s_guide_cache.h = tl_h;
    }
    s_guide_cache.mode_id = mode_id;
    s_guide_cache.submode = submode;
    s_guide_cache.collapsed = collapsed;
    s_guide_cache.scroll_y = scroll_y;
    s_guide_cache.is_dark = is_dark;
    s_guide_cache.dragging_scroll = dragging_scroll;
    if (s_guide_cache.dc) {
        SelectClipRgn(s_guide_cache.dc, NULL);
    }
    s_guide_cache.valid = true;
    *out_dc = s_guide_cache.dc;
    return false;
}

static bool s_hud_cache_dirty = true;
void invalidate_hud_cache(void) {
    s_hud_cache_dirty = true;
    s_guide_cache.valid = false;
    s_preview_tr_cache.valid = false;
}


typedef struct {
    const char *key;
    const char *desc;
    bool is_primary;
} GuideRow;

static const GuideRow s_draw_guide[] = {
    /* Primary Navigation & Control Shortcuts (Highlighted at Top) */
    { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump/Diff)", true },
    { "Ctrl+Shift+I",    "Import curve path (.dat, .txt, .svg, .af)", true },
    { "Ctrl+Shift+E",    "Export curve paths (.dat, .txt, .svg, .ai)", true },
    { "F1",              "Toggle Guide panel",            true },
    { "F2",              "Toggle Curve Tools panel",      true },

    /* Secondary Tool & Geometry Actions */
    { "LMB",             "Add node / Drag tangent handles", false },
    { "Alt+LMB on Curve","Insert new node between points", false },
    { "Insert",          "Subdivide before node at midpoint", false },
    { "RMB",             "Finish curve / Start new track", false },
    { "Enter / Esc",     "Finish or cancel curve drawing", false },
    { "Ctrl + LMB",      "Select active node / Drag move", false },
    { "Ctrl + Drag",     "Marquee replace selection",     false },
    { "Ctrl+Shift+LMB",  "Add node to selection",         false },
    { "Ctrl+Shift+Drag", "Marquee add to selection",      false },
    { "Alt+Shift+LMB",   "Deselect clicked node",         false },
    { "Alt+Shift+Drag",  "Marquee deselect nodes",        false },
    { "Ctrl+Alt+Shift",  "Toggle select (click or drag)", false },
    { "Ctrl+A",          "Select all curve nodes",        false },
    { "Ctrl+I",          "Invert selection",              false },
    { "Ctrl+D",          "Deselect all curve nodes",      false },
    { "Alt + Drag",      "Break handle into sharp cusp",  false },
    { "S",               "Smooth handles (collinear)",    false },
    { "C",               "Sharp corner (retract handles)", false },
    { "Arrows",          "Nudge selected node(s) 1px",    false },
    { "Shift + Arrows",  "Nudge selected path 1px",       false },
    { "Delete",          "Delete selected anchor point(s)", false },
    { "Shift + Del",     "Delete path of selected node",  false },
    { "Shift + RMB",     "Delete clicked path directly",  false },
    { "RMB Anchor",      "Quick delete clicked anchor (idle)", false },
    { "RMB Handle",      "Quick retract clicked handle (idle)", false },
    { "X",               "Split track at interior node",  false },
    { "R",               "Reverse track flow direction",  false },
    { "J",               "Join 2 endpoints (auto-flow)",  false },
    { "[",               "Select previous track",         false },
    { "]",               "Select next track",             false },
    { "N",               "Finish track / Start new track", false }
};

static const GuideRow s_prio_guide[] = {
    /* Primary Navigation & Control Shortcuts (Highlighted at Top) */
    { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump/Diff)", true },
    { "Ctrl+Shift+I",    "Import curve path (.dat, .txt, .svg, .af)", true },
    { "Ctrl+Shift+E",    "Export curve paths (.dat, .txt, .svg, .ai)", true },
    { "F1",              "Toggle Guide panel",            true },
    { "F2",              "Toggle Curve Tools panel",      true },

    /* Priority Painting & Controls */
    { "LMB Drag",        "Paint Priority span on track",  false },
    { "Prio Box",        "Type exact layer value (0..20)", false },
    { "[-] / [+] Btns",  "Step Priority value down / up", false },
    { "Mouse Wheel",     "Scroll canvas: Priority +/-",   false },
    { "+ / - Keys",      "Step Priority value up / down", false },
    { "RMB Click",       "Quick reset Priority to 0",     false },
    { "Shift + RMB",     "Remove Priority attribute at cursor", false },
    { "Ctrl + LMB",      "Switch active path under cursor", false },
    { "Hover Track",     "Inspect Priority value badge",  false }
};

static const GuideRow s_tunnel_guide[] = {
    /* Primary Navigation & Control Shortcuts (Highlighted at Top) */
    { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump/Diff)", true },
    { "Ctrl+Shift+I",    "Import curve path (.dat, .txt, .svg, .af)", true },
    { "Ctrl+Shift+E",    "Export curve paths (.dat, .txt, .svg, .ai)", true },
    { "F1",              "Toggle Guide panel",            true },
    { "F2",              "Toggle Curve Tools panel",      true },

    /* Tunnel / Unhittable Controls */
    { "LMB Drag",        "Paint Tunnel / Unhittable span", false },
    { "Checkbox / U",    "Toggle Unhittable track state", false },
    { "RMB Click",       "Quick toggle Unhittable state", false },
    { "Shift + RMB",     "Remove Tunnel attribute at cursor", false },
    { "Ctrl + LMB",      "Switch active path under cursor", false },
    { "Hover Track",     "Inspect Unhittable tunnel badge", false }
};

static const GuideRow s_clamp_guide[] = {
    /* Primary Navigation & Control Shortcuts (Highlighted at Top) */
    { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump/Diff)", true },
    { "Ctrl+Shift+I",    "Import curve path (.dat, .txt, .svg, .af)", true },
    { "Ctrl+Shift+E",    "Export curve paths (.dat, .txt, .svg, .ai)", true },
    { "F1",              "Toggle Guide panel",            true },
    { "F2",              "Toggle Curve Tools panel",      true },

    /* Clump & Teleport Controls */
    { "LMB Drag",        "Paint Clump/Teleport span on track", false },
    { "Slider Drag",     "Adjust clump: -1 trap .. +1 teleport", false },
    { "Dist Box",        "Type exact ball spacing (0.0 px .. Inf)", false },
    { "[-1] Button",     "Instant Trap: -1.00 (0.0 px trap [Testing])", false },
    { "[0] Button",      "Instant Normal: 0.00 (32.0 px gap)", false },
    { "[1] Button",      "Instant Teleport: +1.00 (ZuCompleluxe v0.6.2+ & ZR)", false },
    { "Engine Support",  "ZD/ZR Clump native <=~40.6px; >=40.7px needs ZuCompleluxe", false },
    { "Mouse Wheel",     "Scroll canvas: Clump +/- 0.05", false },
    { "+ / - Keys",      "Step clump value up / down",    false },
    { "RMB Click",       "Quick reset Clump to Normal (0.00)", false },
    { "Shift + RMB",     "Remove Clump attribute at cursor", false },
    { "Ctrl + LMB",      "Switch active path under cursor", false },
    { "Hover Track",     "Inspect Clump & Spacing badge", false }
};

static const GuideRow s_diff_guide[] = {
    /* Primary Navigation & Control Shortcuts (Highlighted at Top) */
    { "Tab",             "Cycle Submode (Draw/Prio/Tunnel/Clump/Diff)", true },
    { "Ctrl+Shift+I",    "Import curve path (.dat, .txt, .svg, .af)", true },
    { "Ctrl+Shift+E",    "Export curve paths (.dat, .txt, .svg, .ai)", true },
    { "F1",              "Toggle Guide panel",            true },
    { "F2",              "Toggle Curve Tools panel",      true },

    /* Zuma's Revenge Path Difficulty Controls */
    { "Scope",           "ZR only; Clump <=~40.6px & Teleport (+1) native", false },
    { "* ZR Difficulty", "Toggle custom CurveDesc (shows Safeguard prompt)", false },
    { "Presets",         "Easy (Z1) / Normal (Adv) / Hard (Heroic) / Iron", false },
    { "Direct Edit",     "Type in field (or [ ] Skull Angle Auto/Fixed)", false },
    { "Mouse Wheel",     "Scroll over box to adjust (Shift=5x, Ctrl=10x)", false },
    { "ZR Flags",        "Pit, Die End, Destroy All, Curve, Tunnels (default OFF)", false },
    { "LMB on Curve",    "Click any curve track to inspect/edit its Diff", false },
    { "Sync All",        "Copy active curve's ZR difficulty to all paths", false }
};

static const GuideRow* get_active_curve_guide(int *out_count) {
    if (g_curve_submode == CURVE_SUBMODE_DRAW) {
        if (out_count) *out_count = (int)(sizeof(s_draw_guide) / sizeof(s_draw_guide[0]));
        return s_draw_guide;
    } else if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
        if (out_count) *out_count = (int)(sizeof(s_prio_guide) / sizeof(s_prio_guide[0]));
        return s_prio_guide;
    } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
        if (out_count) *out_count = (int)(sizeof(s_tunnel_guide) / sizeof(s_tunnel_guide[0]));
        return s_tunnel_guide;
    } else if (g_curve_submode == CURVE_SUBMODE_DIFF) {
        if (out_count) *out_count = (int)(sizeof(s_diff_guide) / sizeof(s_diff_guide[0]));
        return s_diff_guide;
    } else {
        if (out_count) *out_count = (int)(sizeof(s_clamp_guide) / sizeof(s_clamp_guide[0]));
        return s_clamp_guide;
    }
}

/* Restore Original Rich Workflow & Mode Guides */
static const char *g_overlay_guide_lines[] = {
    "Sub-Tools: Click [+ BgAlpha], [+ Sprite], or [+ Cutout]",
    "Mouse Wheel: Scroll up/down anywhere to adjust Priority (0..99)",
    "LMB (Left Click): Place at cursor (Locks X, Y, and Priority)",
    "LMB on Placed Item: Pick up & carry to reposition / change Pri",
    "RMB (Right Click): Delete hovered overlay item (or cancel)",
    "Selection & Multi-Select:",
    "  * Ctrl + LMB: Select item (Replace selection)",
    "  * Ctrl + Alt + LMB: Select underneath (cycle layers)",
    "  * Ctrl + Shift + LMB / Drag: Add to Multi-Select",
    "  * Alt + Shift + LMB / Drag: Subtract from Multi-Select",
    "  * Ctrl + Alt + Shift + LMB / Drag: Toggle Multi-Select",
    "  * Ctrl + A: Select All | Ctrl + I: Invert",
    "  * Ctrl + D: Deselect All",
    "  * Delete: Delete multi-selected items",
    "  * Arrow Keys: Nudge selected items by 1px",
    "  * [ / ]: Send Backward / Bring Forward (equal Pri layer order)",
    "Overlay Variable Adjustment:",
    "  * Ctrl+J: Set Motion (BgAlpha) / Set Pri (Cutout/Sprite)",
    "  1. BgAlpha: Aim donut for Vx/Vy [-1, 0, 1]",
    "  2. Cutout/Sprite: Scroll wheel to adjust Priority (0..99)",
    "  3. LMB confirms / RMB or Esc cancels adjustment",
    "F1: Guide | F2: Tools"
};

static const char *g_element_guide_lines[] = {
    "Element Tools:",
    "  * Click [Edit Frog] or press Ctrl+P to place / reposition Frog",
    "  * Click [+ Coin] or press Ctrl+K to add / place Treasure Point",
    "  * LMB on Placed Item: Pick up & carry to reposition",
    "  * RMB (Right Click): Delete hovered Coin / cancel carry (Frog cannot be deleted)",
    "Selection & Multi-Select:",
    "  * Ctrl + LMB: Select item (Replace selection)",
    "  * Ctrl + Shift + LMB / Drag: Add to Multi-Select",
    "  * Alt + Shift + LMB / Drag: Subtract from Multi-Select",
    "  * Ctrl + Alt + Shift + LMB / Drag: Toggle Multi-Select",
    "  * Ctrl + A: Select All | Ctrl + I: Invert",
    "  * Ctrl + D: Deselect All",
    "  * Delete: Delete multi-selected Coin(s) (Frog cannot be deleted)",
    "  * Arrow Keys: Nudge selected items by 1px",
    "Shortcuts: Ctrl+P (Frog) | Ctrl+K (Coin) | F1 (Guide) | F2 (Tools)"
};

static const char *g_canvas_guide_lines[] = {
    "Canvas Transformation & Controls:",
    "  * 8 Directional Arrow Pointers:",
    "    - Drag top, bottom, left, right edges to resize canvas.",
    "    - Drag 4 corners to resize width & height simultaneously.",
    "    - Top & Left resizes auto-shift scene objects (Zero Drift!).",
    "  * Center Move Cross Arrows (Center Anchor):",
    "    - Drag center 4-way cross to shift canvas frame over scene.",
    "    - Level objects stay pinned at world coordinates.",
    "  * Modifiers (Aspect Ratio & Symmetric Mirror):",
    "    - Shift + Drag Edge/Corner: Lock aspect ratio.",
    "    - Ctrl + Drag Edge/Corner: Mirror / symmetric resize.",
    "    - Ctrl + Shift + Drag: Mirror & lock aspect ratio.",
    "    - Shift + Drag Center: Snap movement to 45-degree axes.",
    "Background Image Placement & Sizing:",
    "  * Fit Modes (Image Behavior):",
    "    - Original: Background keeps raw original pixel size.",
    "    - Fit: Proportional scale to fit completely within canvas.",
    "    - Fill: Proportional scale to cover entire canvas (crops excess).",
    "    - Stretch: Scale non-proportionally to match canvas dimensions.",
    "  * Alignment (9 Anchor Points):",
    "    - Select Top-Left, Center, Bottom-Right, etc. to position background.",
    "Numeric Input & Presets:",
    "  * Enter exact W & H values in Canvas Tools HUD and click Set.",
    "  * Quick 1-click presets: 640x480, 800x600, 1200x675, 1280x720.",
    "Affect Transform Options (Synchronized Scaling):",
    "  * Include Element: Frog & Coins scale proportionally with canvas.",
    "  * Include Curve: Path anchor nodes, handles & attributes scale.",
    "  * Include Overlay: Cutouts, Sprites & Alpha masks resize & shift.",
    "F1: Guide | F2: Tools | Ctrl+M: Toggle Canvas Mode"
};

static const char *g_preview_guide_lines[] = {
    "Level Preview Shortcut: Press Ctrl+L to Play or Stop",
    "",
    "1. Project Setup (New / Open Canvas)",
    " - Create a new canvas (Ctrl+N) or open existing project (Ctrl+O).",
    " - Select your background artwork; ZuPather auto-creates the level directory.",
    " - Set display title (dispname) and unique level ID in the Canvas Info HUD.",
    "",
    "2. Canvas Mode (Ctrl+M)",
    " - Configure canvas resolution (640x480 Classic, 1200x675 Zuma Compleluxe, custom).",
    " - Position and scale artwork: Original, Fit, Fill, Stretch, or 9-point Anchor.",
    " - Drag corner and edge transformation handles for interactive canvas resizing.",
    "",
    "3. Curve Mode (Ctrl+U)",
    " - Design Zuma track curves using vector bezier paths (up to 10 paths).",
    "   * Draw Submode (Pen Tool):",
    "     - LMB: Place anchor nodes and drag tangent handles to curve the path.",
    "     - Alt + LMB on Curve: Insert new anchor node between existing points.",
    "     - Keys: C:Corner, S:Smooth, R:Reverse, X:Split, J:Join, Insert:Subdivide before node, N:New.",
    "     - Endpoints automatically spawn Zuma skull targets (merged if < 20px).",
    "   * Curve Submodes (Tab Toggle):",
    "     - Press Tab to cycle Draw -> Priority -> Tunnel -> Clump -> Diff (ZR).",
    "     - Adjust Priority/Clump with [+] and [-] keys; toggle Tunnel with [U].",
    "     - Diff edits optional Zuma's Revenge CurveDesc difficulty presets & stats.",
    "",
    "4. Element Mode (Ctrl+E)",
    " - Position interactive level gameplay elements:",
    "   * Frog Shooter: Set frog placement (gx, gy) rotation center via [Edit Frog] (Ctrl+P).",
    "   * Treasure Coins: Place bonus gold coins via [+ Coin] (Ctrl+K) along curves.",
    "   * Interactive coordinates badge displays exact placement offsets during drag.",
    "",
    "5. Overlay Mode (Ctrl+Shift+O)",
    " - Add multi-layer visual depth elements above or below curves:",
    "   * Cutouts: Tunnel alpha masks that cut out rolling ball trains (White = Mask, Black = Visible).",
    "   * Sprites: Decorative overlay PNGs with transparency placed above or below balls based on priority depth.",
    "   * BackgroundAlpha (bgAlpha): Background alpha elements with velocity vectors (vx, vy) for screen-quake stage transition events.",
    "   * Priority Tuning (Ctrl+J): Interactively adjust Z-order layering and motion vectors.",
    "",
    "6. Preview Mode & Level Simulation (Ctrl+L)",
    " - Baseline view with all edit modes toggled OFF.",
    " - Press Ctrl+L or click [Play Level Preview] on Canvas Info HUD.",
    " - Simulates adaptive-color ball waves at exact Zuma.exe rolling speed (adjustable via BallSpeed).",
    "",
    "Shortcuts: Ctrl+M:Canvas  Ctrl+U:Curve  Ctrl+E:Element  Ctrl+Shift+O:Overlay  F1:Guide  F2:Info"
};

static int calculate_guide_table_content_height(const GuideRow *guide, int count, int panel_w) {
    int key_w = 104;
    int gap = 8;
    int desc_w = panel_w - (10 + key_w + gap) - 12;
    HDC hdc_screen = GetDC(NULL);
    HFONT old_f = NULL;
    if (hdc_screen) {
        old_f = (HFONT)SelectObject(hdc_screen, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
    }
    int total_h = 28; /* Header & top title bar */
    for (int i = 0; i < count; ++i) {
        int row_h = 20;
        if (hdc_screen) {
            HFONT target_font = guide[i].is_primary ? (g_font_primary_bold ? g_font_primary_bold : g_font_primary_regular) : g_font_primary_regular;
            SelectObject(hdc_screen, target_font ? target_font : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
            RECT rc_calc = { 0, 0, desc_w, 0 };
            DrawTextA(hdc_screen, guide[i].desc, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            int th = rc_calc.bottom - rc_calc.top;
            if (th + 6 > row_h) row_h = th + 6;
        }
        total_h += row_h;
        if (guide[i].is_primary && (i + 1 < count) && !guide[i + 1].is_primary) {
            total_h += 6; /* divider spacing between primary and secondary */
        }
    }
    if (hdc_screen) {
        if (old_f) SelectObject(hdc_screen, old_f);
        ReleaseDC(NULL, hdc_screen);
    }
    total_h += 8; /* Clean bottom margin with zero dead space */
    return total_h;
}

static void render_guide_table_rows(HDC dc, const GuideRow *guide, int count, int panel_w, int panel_h,
                                    int scroll_y, COLORREF panel_bg, bool is_dark, const ThemeColors *th) {
    (void)panel_h;
    int cur_y = 28 - scroll_y;
    int key_w = 104;
    int gap = 8;
    int key_x = 10;
    int desc_x = key_x + key_w + gap;
    int desc_w = panel_w - desc_x - 12;

    for (int i = 0; i < count; ++i) {
        RECT rc_calc = { 0, 0, desc_w, 0 };
        SelectObject(dc, guide[i].is_primary ? g_font_primary_bold : g_font_primary_regular);
        DrawTextA(dc, guide[i].desc, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int text_h = rc_calc.bottom - rc_calc.top;
        int row_h = (text_h + 6 > 20) ? (text_h + 6) : 20;

        if (guide[i].is_primary) {
            /* Distinct highlight background with subtle gold tint */
            RECT rc_row_bg = { 6, cur_y, panel_w - 6, cur_y + row_h - 2 };
            COLORREF bg_tint = is_dark ? RGB(45, 38, 18) : RGB(254, 247, 228);
            HBRUSH br_hl = CreateSolidBrush(bg_tint);
            FillRect(dc, &rc_row_bg, br_hl);
            DeleteObject(br_hl);

            /* Left vertical accent bar in pure gold */
            RECT rc_accent_bar = { 6, cur_y, 9, cur_y + row_h - 2 };
            COLORREF bar_col = is_dark ? RGB(255, 215, 0) : RGB(210, 130, 0);
            HBRUSH br_bar = CreateSolidBrush(bar_col);
            FillRect(dc, &rc_accent_bar, br_bar);
            DeleteObject(br_bar);

            /* Primary Key badge: Pure Golden Yellow */
            SelectObject(dc, g_font_mono_bold);
            COLORREF key_gold = is_dark ? RGB(255, 215, 0) : RGB(190, 110, 0);
            SetTextColor(dc, key_gold);
            RECT rc_badge = { key_x + 3, cur_y + 2, key_x + key_w, cur_y + row_h };
            DrawTextA(dc, guide[i].key, -1, &rc_badge, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX);

            /* Primary Description: Warm Gold font with multi-line word wrap */
            SelectObject(dc, g_font_primary_bold);
            COLORREF desc_gold = is_dark ? RGB(255, 235, 120) : RGB(140, 75, 0);
            SetTextColor(dc, desc_gold);
            RECT rc_desc = { desc_x, cur_y + 2, panel_w - 12, cur_y + row_h };
            DrawTextA(dc, guide[i].desc, -1, &rc_desc, DT_WORDBREAK | DT_TOP | DT_LEFT | DT_NOPREFIX);

            cur_y += row_h;

            /* Divider line separating primary navigation shortcuts from standard editing actions */
            if (i + 1 < count && !guide[i + 1].is_primary) {
                cur_y += 2;
                HPEN div_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(65, 55, 30) : RGB(215, 195, 150));
                HPEN old_div = (HPEN)SelectObject(dc, div_pen);
                MoveToEx(dc, 8, cur_y, NULL);
                LineTo(dc, panel_w - 8, cur_y);
                SelectObject(dc, old_div);
                DeleteObject(div_pen);
                cur_y += 4;
            }
        } else {
            /* Standard tool action row - clean solid row fill to prevent ghosting */
            RECT rc_row_bg = { 6, cur_y, panel_w - 6, cur_y + row_h };
            HBRUSH br_row_bg = CreateSolidBrush(panel_bg);
            FillRect(dc, &rc_row_bg, br_row_bg);
            DeleteObject(br_row_bg);

            SelectObject(dc, g_font_mono_bold);
            SetTextColor(dc, th->text_accent_blue);
            RECT rc_badge = { key_x, cur_y + 2, key_x + key_w, cur_y + row_h };
            DrawTextA(dc, guide[i].key, -1, &rc_badge, DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX);

            SelectObject(dc, g_font_primary_regular);
            SetTextColor(dc, th->text_primary);
            RECT rc_desc = { desc_x, cur_y + 2, panel_w - 12, cur_y + row_h };
            DrawTextA(dc, guide[i].desc, -1, &rc_desc, DT_WORDBREAK | DT_TOP | DT_LEFT | DT_NOPREFIX);

            cur_y += row_h;
        }
    }
}

static int calculate_text_guide_content_height(const char * const *lines, int num_lines, int panel_w) {
    int text_w = panel_w - 24;
    HDC hdc_screen = GetDC(NULL);
    HFONT old_f = NULL;
    if (hdc_screen) {
        old_f = (HFONT)SelectObject(hdc_screen, g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
    }

    int total_h = 28; /* Header (24px) + margin (4px) */
    for (int i = 0; i < num_lines; ++i) {
        const char *line = lines[i];
        if (!line || line[0] == '\0') {
            total_h += 8; /* Paragraph spacing for blank line */
            continue;
        }

        bool is_first = (i == 0);
        bool is_last = (i == num_lines - 1);
        bool is_num_header = (line[0] >= '1' && line[0] <= '9');
        bool is_special_header = (line[0] != ' ' && !is_last && !is_first);
        bool is_sub_header = (strstr(line, "Draw Submode") != NULL ||
                              strstr(line, "Attribute Submode") != NULL ||
                              strstr(line, "Frog Shooter:") != NULL ||
                              strstr(line, "Treasure Coins:") != NULL ||
                              strstr(line, "Cutouts:") != NULL ||
                              strstr(line, "Sprites:") != NULL ||
                              strstr(line, "BackgroundAlpha") != NULL ||
                              strstr(line, "Priority Tuning") != NULL);

        HFONT target_font = g_font_primary_regular;
        if (is_first && (strstr(line, "Shortcut:") != NULL || strstr(line, "Level Preview") != NULL)) {
            target_font = g_font_mono_bold;
        } else if (is_last && (strstr(line, "Shortcuts:") != NULL || strstr(line, "F1:") != NULL)) {
            target_font = g_font_mono_bold;
        } else if (is_num_header || is_special_header || is_sub_header) {
            target_font = g_font_primary_bold;
        }

        if (hdc_screen) {
            SelectObject(hdc_screen, target_font ? target_font : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
            RECT rc_calc = { 0, 0, text_w, 0 };
            DrawTextA(hdc_screen, line, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            int row_h = rc_calc.bottom - rc_calc.top;
            if (row_h < 16) row_h = 16;
            total_h += row_h + 3;
        } else {
            total_h += 19;
        }
    }

    if (hdc_screen) {
        if (old_f) SelectObject(hdc_screen, old_f);
        ReleaseDC(NULL, hdc_screen);
    }
    total_h += 8; /* Clean bottom margin with zero dead space */
    return total_h;
}

static void render_text_guide_lines(HDC dc, const char * const *lines, int num_lines,
                                    int panel_w, int panel_h, int scroll_y,
                                    bool is_dark, const ThemeColors *th) {
    (void)panel_h;
    int cur_y = 28 - scroll_y;
    int text_w = panel_w - 24;

    for (int i = 0; i < num_lines; ++i) {
        const char *line = lines[i];
        if (!line || line[0] == '\0') {
            cur_y += 8; /* Paragraph spacing */
            continue;
        }

        bool is_first = (i == 0);
        bool is_last = (i == num_lines - 1);
        bool is_num_header = (line[0] >= '1' && line[0] <= '9');
        bool is_special_header = (line[0] != ' ' && !is_last && !is_first);
        bool is_sub_header = (strstr(line, "Draw Submode") != NULL ||
                              strstr(line, "Attribute Submode") != NULL ||
                              strstr(line, "Frog Shooter:") != NULL ||
                              strstr(line, "Treasure Coins:") != NULL ||
                              strstr(line, "Cutouts:") != NULL ||
                              strstr(line, "Sprites:") != NULL ||
                              strstr(line, "BackgroundAlpha") != NULL ||
                              strstr(line, "Priority Tuning") != NULL);

        if (is_first && (strstr(line, "Shortcut:") != NULL || strstr(line, "Level Preview") != NULL)) {
            SelectObject(dc, g_font_mono_bold);
            SetTextColor(dc, is_dark ? RGB(255, 215, 0) : RGB(190, 110, 0));
        } else if (is_last && (strstr(line, "Shortcuts:") != NULL || strstr(line, "F1:") != NULL)) {
            SelectObject(dc, g_font_mono_bold);
            SetTextColor(dc, is_dark ? RGB(255, 200, 60) : RGB(190, 110, 0));
        } else if (is_num_header) {
            SelectObject(dc, g_font_primary_bold);
            SetTextColor(dc, th->text_accent_blue);
        } else if (is_sub_header) {
            SelectObject(dc, g_font_primary_bold);
            SetTextColor(dc, is_dark ? RGB(160, 205, 255) : RGB(25, 75, 160));
        } else if (is_special_header) {
            SelectObject(dc, g_font_primary_bold);
            SetTextColor(dc, th->text_accent_blue);
        } else {
            SelectObject(dc, g_font_primary_regular);
            SetTextColor(dc, th->text_primary);
        }

        RECT rc_calc = { 0, 0, text_w, 0 };
        DrawTextA(dc, line, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        int row_h = rc_calc.bottom - rc_calc.top;
        if (row_h < 16) row_h = 16;

        RECT rc_draw = { 10, cur_y, 10 + text_w, cur_y + row_h };
        DrawTextA(dc, line, -1, &rc_draw, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

        cur_y += row_h + 3;
    }
}

int get_guide_content_height(void) {
    if (g_hud_shortcuts_collapsed) return 26;

    int count = 0;
    const GuideRow *cur_guide = get_active_curve_guide(&count);
    return calculate_guide_table_content_height(cur_guide, count, GUIDE_HUD_EXPANDED_WIDTH);
}

int get_guide_hud_max_scroll(int work_h) {
    if (g_hud_shortcuts_collapsed) return 0;
    int content_h = get_guide_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_guide_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_guide_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_guide_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_guide_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

static void draw_hud_checkbox(HDC hdc, int x, int y, bool checked, bool dark_mode, COLORREF accent_col);
static void draw_hud_views_header(HDC hdc, int tr_w, int y, const ThemeColors *th);
static void draw_hud_view_checkbox_row(HDC hdc, int tr_w, int y, bool checked, const char *label, const char *shortcut, bool is_dark, const ThemeColors *th);
static void draw_hud_section_sep(HDC hdc, int tr_w, int y, bool is_dark);

static const char * const k_zr_diff_sub_note = "Optional (.dat/.txt) - Ignored in Zuma Deluxe";

bool get_curve_diff_clay_layout(ZupatherClayCurveDiffLayout *out_layout) {
    if (!out_layout) return false;
    int text_w = HUD_RIGHT_PANEL_W - 16;
    HFONT fnt = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    static HFONT s_cached_fnt = NULL;
    static int   s_cached_w   = 0;
    static int   s_cached_h   = 28;
    static bool  s_has_cache  = false;
    if (!s_has_cache || s_cached_fnt != fnt || s_cached_w != text_w) {
        int h = 18;
        HDC hdc_scr = GetDC(NULL);
        if (hdc_scr) {
            HFONT old_f = (HFONT)SelectObject(hdc_scr, fnt);
            RECT rc_calc = { 0, 0, text_w, 0 };
            DrawTextA(hdc_scr, k_zr_diff_sub_note, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            h = (rc_calc.bottom - rc_calc.top) + 2;
            if (h < 18) h = 18;
            SelectObject(hdc_scr, old_f);
            ReleaseDC(NULL, hdc_scr);
        }
        s_cached_fnt = fnt;
        s_cached_w   = text_w;
        s_cached_h   = h;
        s_has_cache  = true;
    }
    return zupather_clay_layout_curve_diff(
        HUD_RIGHT_PANEL_W, CURVE_DIFF_TOP_Y, s_cached_h, (g_path_count > 1), out_layout
    );
}

int get_attr_content_height(void) {
    if (g_hud_mode_collapsed) return 26;
    if (g_curve_submode == CURVE_SUBMODE_CLAMP) return CURVE_HUD_TOOLS_TOP_Y + 130;
    if (g_curve_submode == CURVE_SUBMODE_DIFF) {
        ZupatherClayCurveDiffLayout clay;
        if (get_curve_diff_clay_layout(&clay)) {
            return clay.content_height;
        }
        return CURVE_DIFF_TOP_Y + 560;
    }
    return CURVE_HUD_TOOLS_TOP_Y + 82;
}

int get_attr_hud_max_scroll(int work_h) {
    if (g_hud_mode_collapsed) return 0;
    int content_h = get_attr_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_attr_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_attr_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_attr_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 50) avail_h = 50;

    int track_y = 26;
    int track_h = avail_h - 32;
    if (track_h <= 15) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 20) thumb_h = 20;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_attr_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

/* Calculate Top-Right HUD bounding rect (Curve Attribute & Mode Switcher) */
void get_top_right_hud_rect(int client_w, int work_h, RECT *rc) {
    int tr_w = g_hud_mode_collapsed ? HUD_RIGHT_COLLAPSED_W : HUD_RIGHT_PANEL_W;
    int full_h = get_attr_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int tr_h = (full_h > max_avail_h) ? max_avail_h : full_h;

    rc->left = client_w - tr_w - 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + tr_w;
    rc->bottom = rc->top + tr_h;
}

/* Calculate Top-Left HUD bounding rect (Guide & Help Panel) */
void get_top_left_hud_rect(int work_h, RECT *rc) {
    int full_h = get_guide_content_height();
    ZupatherClayGuideLayout clay;
    zupather_clay_layout_guide(GUIDE_HUD_EXPANDED_WIDTH, full_h, work_h, g_hud_shortcuts_collapsed, &clay);

    rc->left = 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + clay.panel_width;
    rc->bottom = rc->top + clay.panel_height;
}

int get_overlay_guide_content_height(void) {
    if (g_hud_overlay_guide_collapsed) return 26;
    int num_lines = (int)(sizeof(g_overlay_guide_lines) / sizeof(g_overlay_guide_lines[0]));
    return calculate_text_guide_content_height(g_overlay_guide_lines, num_lines, GUIDE_HUD_EXPANDED_WIDTH);
}

int get_overlay_guide_hud_max_scroll(int work_h) {
    if (g_hud_overlay_guide_collapsed) return 0;
    int content_h = get_overlay_guide_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_overlay_guide_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_overlay_guide_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_overlay_guide_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_overlay_guide_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

/* Calculate Top-Left Overlay Guide HUD bounding rect */
void get_top_left_overlay_guide_hud_rect(int work_h, RECT *rc) {
    int full_h = get_overlay_guide_content_height();
    ZupatherClayGuideLayout clay;
    zupather_clay_layout_guide(GUIDE_HUD_EXPANDED_WIDTH, full_h, work_h, g_hud_overlay_guide_collapsed, &clay);

    rc->left = 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + clay.panel_width;
    rc->bottom = rc->top + clay.panel_height;
}

/* Zuma Deluxe / ZuCompleluxe 33 Affinity Blending Modes Specifications */
typedef struct {
    int id;
    const char *name;
    const char *xml_key;
    const char *category;
} ZumaBlendModeInfo;

static const ZumaBlendModeInfo g_zuma_blend_modes[BLEND_MODE_COUNT] = {
    { BLEND_MODE_NORMAL,          "Normal",              "normal",          "Normal" },
    { BLEND_MODE_PIGMENT,         "Pigment",             "pigment",         "Normal" },
    { BLEND_MODE_DARKEN,          "Darken",              "darken",          "Darken" },
    { BLEND_MODE_MULTIPLY,        "Multiply",            "multiply",        "Darken" },
    { BLEND_MODE_COLOR_BURN,      "Color Burn",          "color_burn",      "Darken" },
    { BLEND_MODE_LINEAR_BURN,     "Linear Burn",         "linear_burn",     "Darken" },
    { BLEND_MODE_DARKER_COLOR,    "Darker Color",        "darker_color",    "Darken" },
    { BLEND_MODE_LIGHTEN,         "Lighten",             "lighten",         "Lighten" },
    { BLEND_MODE_SCREEN,          "Screen",              "screen",          "Lighten" },
    { BLEND_MODE_COLOR_DODGE,     "Color Dodge",         "color_dodge",     "Lighten" },
    { BLEND_MODE_ADD,             "Add (Linear Dodge)",  "add",             "Lighten" },
    { BLEND_MODE_LIGHTER_COLOR,   "Lighter Color",       "lighter_color",   "Lighten" },
    { BLEND_MODE_OVERLAY,         "Overlay",             "overlay",         "Contrast" },
    { BLEND_MODE_SOFT_LIGHT,      "Soft Light",          "soft_light",      "Contrast" },
    { BLEND_MODE_HARD_LIGHT,      "Hard Light",          "hard_light",      "Contrast" },
    { BLEND_MODE_VIVID_LIGHT,     "Vivid Light",         "vivid_light",     "Contrast" },
    { BLEND_MODE_LINEAR_LIGHT,    "Linear Light",        "linear_light",    "Contrast" },
    { BLEND_MODE_PIN_LIGHT,       "Pin Light",           "pin_light",       "Contrast" },
    { BLEND_MODE_HARD_MIX,        "Hard Mix",            "hard_mix",        "Contrast" },
    { BLEND_MODE_DIFFERENCE,      "Difference",          "difference",      "Comparative" },
    { BLEND_MODE_EXCLUSION,       "Exclusion",           "exclusion",       "Comparative" },
    { BLEND_MODE_SUBTRACT,        "Subtract",            "subtract",        "Comparative" },
    { BLEND_MODE_DIVIDE,          "Divide",              "divide",          "Comparative" },
    { BLEND_MODE_HUE,             "Hue",                 "hue",             "Component (HSL)" },
    { BLEND_MODE_SATURATION,      "Saturation",          "saturation",      "Component (HSL)" },
    { BLEND_MODE_COLOR,           "Color",               "color",           "Component (HSL)" },
    { BLEND_MODE_LUMINOSITY,      "Luminosity",          "luminosity",      "Component (HSL)" },
    { BLEND_MODE_AVERAGE,         "Average",             "average",         "Affinity Specialized" },
    { BLEND_MODE_NEGATION,        "Negation",            "negation",        "Affinity Specialized" },
    { BLEND_MODE_REFLECT,         "Reflect",             "reflect",         "Affinity Specialized" },
    { BLEND_MODE_GLOW,            "Glow",                "glow",            "Affinity Specialized" },
    { BLEND_MODE_CONTRAST_NEGATE, "Contrast Negate",     "contrast_negate", "Affinity Specialized" },
    { BLEND_MODE_ERASE,           "Erase",               "erase",           "Utility & Masking" }
};

const char *get_zuma_blend_mode_name(int mode) {
    if (mode >= 0 && mode < BLEND_MODE_COUNT) {
        return g_zuma_blend_modes[mode].name;
    }
    return "Normal";
}

const char *get_zuma_blend_mode_xml_key(int mode) {
    if (mode >= 0 && mode < BLEND_MODE_COUNT) {
        return g_zuma_blend_modes[mode].xml_key;
    }
    return "normal";
}

const char *get_zuma_blend_mode_category(int mode) {
    if (mode >= 0 && mode < BLEND_MODE_COUNT) {
        return g_zuma_blend_modes[mode].category;
    }
    return "Normal";
}

int parse_zuma_blend_mode(const char *str) {
    if (!str || !str[0]) return 0;
    while (*str == ' ' || *str == '\t') str++;
    if (*str >= '0' && *str <= '9') {
        int v = atoi(str);
        if (v >= 0 && v < BLEND_MODE_COUNT) return v;
        return 0;
    }
    char norm[64] = {0};
    size_t o = 0;
    for (size_t i = 0; str[i] && o + 1 < sizeof(norm); ++i) {
        char c = str[i];
        if (c == '-' || c == '_' || c == ' ' || c == '\t') continue;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        norm[o++] = c;
    }
    norm[o] = '\0';

    if (strcmp(norm, "normal") == 0 || strcmp(norm, "none") == 0 ||
        strcmp(norm, "default") == 0 || strcmp(norm, "standard") == 0) return 0;
    if (strcmp(norm, "pigment") == 0) return 1;
    if (strcmp(norm, "darken") == 0 || strcmp(norm, "dark") == 0) return 2;
    if (strcmp(norm, "multiply") == 0 || strcmp(norm, "mult") == 0) return 3;
    if (strcmp(norm, "colorburn") == 0 || strcmp(norm, "burn") == 0) return 4;
    if (strcmp(norm, "linearburn") == 0) return 5;
    if (strcmp(norm, "darkercolor") == 0 || strcmp(norm, "darker") == 0) return 6;
    if (strcmp(norm, "lighten") == 0 || strcmp(norm, "light") == 0) return 7;
    if (strcmp(norm, "screen") == 0 || strcmp(norm, "scr") == 0) return 8;
    if (strcmp(norm, "colordodge") == 0 || strcmp(norm, "dodge") == 0) return 9;
    if (strcmp(norm, "add") == 0 || strcmp(norm, "additive") == 0 ||
        strcmp(norm, "lineardodge") == 0 || strcmp(norm, "plus") == 0) return 10;
    if (strcmp(norm, "lightercolor") == 0 || strcmp(norm, "lighter") == 0) return 11;
    if (strcmp(norm, "overlay") == 0) return 12;
    if (strcmp(norm, "softlight") == 0) return 13;
    if (strcmp(norm, "hardlight") == 0) return 14;
    if (strcmp(norm, "vividlight") == 0) return 15;
    if (strcmp(norm, "linearlight") == 0) return 16;
    if (strcmp(norm, "pinlight") == 0) return 17;
    if (strcmp(norm, "hardmix") == 0) return 18;
    if (strcmp(norm, "difference") == 0 || strcmp(norm, "diff") == 0 ||
        strcmp(norm, "invert") == 0 || strcmp(norm, "inversion") == 0) return 19;
    if (strcmp(norm, "exclusion") == 0 || strcmp(norm, "excl") == 0) return 20;
    if (strcmp(norm, "subtract") == 0 || strcmp(norm, "sub") == 0 ||
        strcmp(norm, "minus") == 0) return 21;
    if (strcmp(norm, "divide") == 0 || strcmp(norm, "div") == 0) return 22;
    if (strcmp(norm, "hue") == 0) return 23;
    if (strcmp(norm, "saturation") == 0 || strcmp(norm, "sat") == 0) return 24;
    if (strcmp(norm, "color") == 0 || strcmp(norm, "colour") == 0) return 25;
    if (strcmp(norm, "luminosity") == 0 || strcmp(norm, "lum") == 0 ||
        strcmp(norm, "luminance") == 0) return 26;
    if (strcmp(norm, "average") == 0 || strcmp(norm, "avg") == 0 ||
        strcmp(norm, "mean") == 0) return 27;
    if (strcmp(norm, "negation") == 0 || strcmp(norm, "negate") == 0) return 28;
    if (strcmp(norm, "reflect") == 0) return 29;
    if (strcmp(norm, "glow") == 0) return 30;
    if (strcmp(norm, "contrastnegate") == 0 || strcmp(norm, "contrastneg") == 0) return 31;
    if (strcmp(norm, "erase") == 0 || strcmp(norm, "eraser") == 0 ||
        strcmp(norm, "clear") == 0) return 32;

    return 0;
}

/* Blend & Variant Owner-Drawn Menu Visuals Pool (Atkinson Hyperlegible & Dark Theme) */
#define MAX_OVERLAY_POPUP_VISUALS 128
static int s_blend_visual_count = 0;
static MenuItemVisual s_blend_menu_visuals[MAX_OVERLAY_POPUP_VISUALS];

static MenuItemVisual* alloc_blend_menu_visual(const char *name, UINT id, HMENU hsub, bool is_sep, bool is_bold) {
    if (s_blend_visual_count >= MAX_OVERLAY_POPUP_VISUALS) return NULL;
    MenuItemVisual *v = &s_blend_menu_visuals[s_blend_visual_count++];
    memset(v, 0, sizeof(*v));
    v->id = id;
    v->hsubmenu = hsub;
    v->is_separator = is_sep;
    v->is_bold = is_bold;
    if (name) {
        strncpy(v->name, name, sizeof(v->name) - 1);
    }
    return v;
}

static void add_blend_custom_menu_item(HMENU hmenu, UINT flags, UINT_PTR id_or_sub, const char *text, bool is_bold) {
    bool is_sep = (flags & MF_SEPARATOR) != 0;
    bool is_sub = (flags & MF_POPUP) != 0;
    MenuItemVisual *v = alloc_blend_menu_visual(text, is_sub ? 0 : (UINT)id_or_sub, is_sub ? (HMENU)id_or_sub : NULL, is_sep, is_bold);
    UINT final_flags = (flags & ~(MF_STRING)) | MF_OWNERDRAW;
    AppendMenuA(hmenu, final_flags, id_or_sub, (LPCSTR)v);
}

void show_blend_mode_popup_menu(HWND hwnd, int screen_x, int screen_y, bool is_cutout) {
    if (is_cutout) return; /* Blend modes are strictly supported on <Sprite>, never on <Cutout> */
    int sel_sp = get_active_selected_sprite_idx();
    bool has_sp = (g_mode_overlay && ((sel_sp >= 0 && sel_sp < g_sprite_count) || g_placing_sprite));
    if (!has_sp) return;

    int cur_blend = g_placing_sprite ? g_pending_sprite_blend_mode : g_sprites[sel_sp].blend_mode;
    if (cur_blend < 0 || cur_blend >= BLEND_MODE_COUNT) cur_blend = 0;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    s_blend_visual_count = 0;

    HMENU hSubNormal   = CreatePopupMenu();
    HMENU hSubDarken   = CreatePopupMenu();
    HMENU hSubLighten  = CreatePopupMenu();
    HMENU hSubContrast = CreatePopupMenu();
    HMENU hSubComp     = CreatePopupMenu();
    HMENU hSubHSL      = CreatePopupMenu();
    HMENU hSubSpec     = CreatePopupMenu();
    HMENU hSubUtil     = CreatePopupMenu();

    for (int i = 0; i < BLEND_MODE_COUNT; ++i) {
        char item_str[64];
        snprintf(item_str, sizeof(item_str), "[%02d] %s", i, get_zuma_blend_mode_name(i));
        UINT flags = 0;
        if (i == cur_blend) flags |= MF_CHECKED;

        HMENU target_sub = NULL;
        if (i <= 1) target_sub = hSubNormal;
        else if (i <= 6) target_sub = hSubDarken;
        else if (i <= 11) target_sub = hSubLighten;
        else if (i <= 18) target_sub = hSubContrast;
        else if (i <= 22) target_sub = hSubComp;
        else if (i <= 26) target_sub = hSubHSL;
        else if (i <= 31) target_sub = hSubSpec;
        else target_sub = hSubUtil;

        add_blend_custom_menu_item(target_sub, flags, ID_BLEND_MODE_BASE + i, item_str, i == cur_blend);
        if (i == cur_blend) {
            CheckMenuItem(target_sub, ID_BLEND_MODE_BASE + i, MF_BYCOMMAND | MF_CHECKED);
        }
    }

    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubNormal,   "1. Normal Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubDarken,   "2. Darken Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubLighten,  "3. Lighten Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubContrast, "4. Contrast Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubComp,     "5. Comparative Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubHSL,      "6. Component (HSL) Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubSpec,     "7. Affinity Specialized Group", false);
    add_blend_custom_menu_item(hMenu, MF_POPUP, (UINT_PTR)hSubUtil,     "8. Utility && Masking Group", false);

    add_blend_custom_menu_item(hMenu, MF_SEPARATOR, 0, NULL, false);
    UINT rst_flags = (cur_blend == 0) ? MF_CHECKED : 0;
    add_blend_custom_menu_item(hMenu, rst_flags, ID_BLEND_MODE_BASE + 0, "Reset to Normal [00]", cur_blend == 0);
    if (cur_blend == 0) {
        CheckMenuItem(hMenu, ID_BLEND_MODE_BASE + 0, MF_BYCOMMAND | MF_CHECKED);
    }

    SetForegroundWindow(hwnd);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                            screen_x, screen_y, 0, hwnd, NULL);
    DestroyMenu(hMenu);

    if (cmd >= ID_BLEND_MODE_BASE && cmd < ID_BLEND_MODE_BASE + BLEND_MODE_COUNT) {
        int new_mode = cmd - ID_BLEND_MODE_BASE;
        undo_ensure_baseline();
        if (g_placing_sprite) {
            g_pending_sprite_blend_mode = new_mode;
        } else if (has_sp) {
            g_sprites[sel_sp].blend_mode = new_mode;
            undo_snapshot_capture("Change Sprite Blend Mode");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
    }
}

static bool zp_when_contains_variant(const char *when_expr, const char *var_id) {
    if (!when_expr || !when_expr[0] || !var_id || !var_id[0]) return false;
    const char *p = when_expr;
    while (*p) {
        while (*p && (*p == ',' || *p == '|' || *p == ' ' || *p == '\t')) p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ',' && *p != '|') p++;
        const char *end = p;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        size_t len = (size_t)(end - start);
        if (len > 0 && len < 64) {
            char tok[64];
            memcpy(tok, start, len);
            tok[len] = '\0';
            if (_stricmp(tok, var_id) == 0) return true;
        }
        if (*p) p++;
    }
    return false;
}

void show_element_variant_popup_menu(HWND hwnd, int screen_x, int screen_y) {
    if (!g_mode_overlay) return;
    int sel_ba = get_active_selected_bgalpha_idx();
    int sel_co = get_active_selected_cutout_idx();
    int sel_sp = get_active_selected_sprite_idx();
    bool has_sp = ((sel_sp >= 0 && sel_sp < g_sprite_count) || g_placing_sprite);
    bool has_co = ((sel_co >= 0 && sel_co < g_cutout_count) || g_placing_cutout);
    bool has_ba = ((sel_ba >= 0 && sel_ba < g_bg_alpha_count) || g_placing_bgalpha);
    if (!has_sp && !has_co && !has_ba) return;

    const char *cur_when = "";
    const char *elem_label = "Overlay";
    if (g_placing_sprite)       { cur_when = g_pending_sprite_when;  elem_label = "Sprite"; }
    else if (g_placing_cutout)  { cur_when = g_pending_cutout_when;  elem_label = "Cutout"; }
    else if (g_placing_bgalpha) { cur_when = g_pending_bgalpha_when; elem_label = "BackgroundAlpha"; }
    else if (has_sp && (g_overlay_active_tab == 1 || (!has_co && !has_ba))) {
        cur_when = g_sprites[sel_sp].when_expr;
        elem_label = "Sprite";
    } else if (has_co && (g_overlay_active_tab == 0 || !has_ba)) {
        cur_when = g_cutouts[sel_co].when_expr;
        elem_label = "Cutout";
    } else if (has_ba) {
        cur_when = g_bg_alphas[sel_ba].when_expr;
        elem_label = "BackgroundAlpha";
    }

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    s_blend_visual_count = 0;

    int max_items = g_level_variant_count;
    if (max_items > 48) max_items = 48;
    bool is_always = (!cur_when || !cur_when[0]);

    if (max_items > 0) {
        for (int i = 0; i < max_items; ++i) {
            const char *vid = g_level_variants[i].id;
            const char *vdisp = g_level_variants[i].dispname;
            bool is_sel = zp_when_contains_variant(cur_when, vid);
            char label[144];
            if (vdisp[0] && _stricmp(vdisp, vid) != 0) {
                snprintf(label, sizeof(label), "%s (%s)", vdisp, vid);
            } else {
                snprintf(label, sizeof(label), "%s", vid);
            }
            UINT flags = is_sel ? MF_CHECKED : 0;
            add_blend_custom_menu_item(hMenu, flags, ID_ELEM_VAR_BASE + 1 + i, label, is_sel);
            if (is_sel) {
                CheckMenuItem(hMenu, ID_ELEM_VAR_BASE + 1 + i, MF_BYCOMMAND | MF_CHECKED);
            }
        }
        add_blend_custom_menu_item(hMenu, MF_SEPARATOR, 0, NULL, false);
        add_blend_custom_menu_item(hMenu, is_always ? MF_CHECKED : 0, ID_ELEM_VAR_BASE, "Always (No Condition)", is_always);
        if (is_always) {
            CheckMenuItem(hMenu, ID_ELEM_VAR_BASE, MF_BYCOMMAND | MF_CHECKED);
        }
    } else {
        add_blend_custom_menu_item(hMenu, MF_GRAYED, 0, "(No Variants Defined)", false);
        if (!is_always) {
            add_blend_custom_menu_item(hMenu, 0, ID_ELEM_VAR_BASE, "Always (No Condition)", false);
        }
    }

    add_blend_custom_menu_item(hMenu, MF_SEPARATOR, 0, NULL, false);
    add_blend_custom_menu_item(hMenu, 0, ID_MENU_CANVAS_MANAGE_VARIANTS, "Manage Level Variants...", false);

    SetForegroundWindow(hwnd);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                             screen_x, screen_y, 0, hwnd, NULL);
    DestroyMenu(hMenu);

    const char *new_when = NULL;
    if (cmd == ID_ELEM_VAR_BASE) {
        new_when = "";
    } else if (cmd >= ID_ELEM_VAR_BASE + 1 && cmd < ID_ELEM_VAR_BASE + 1 + max_items) {
        new_when = g_level_variants[cmd - (ID_ELEM_VAR_BASE + 1)].id;
    } else if (cmd == ID_MENU_CANVAS_MANAGE_VARIANTS) {
        show_manage_variants_dialog(hwnd);
        create_main_menu(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
        return;
    }

    if (new_when != NULL) {
        undo_ensure_baseline();
        if (g_placing_sprite) {
            snprintf(g_pending_sprite_when, sizeof(g_pending_sprite_when), "%s", new_when);
        } else if (g_placing_cutout) {
            snprintf(g_pending_cutout_when, sizeof(g_pending_cutout_when), "%s", new_when);
        } else if (g_placing_bgalpha) {
            snprintf(g_pending_bgalpha_when, sizeof(g_pending_bgalpha_when), "%s", new_when);
        } else if (strcmp(elem_label, "Sprite") == 0 && sel_sp >= 0) {
            snprintf(g_sprites[sel_sp].when_expr, sizeof(g_sprites[sel_sp].when_expr), "%s", new_when);
            undo_snapshot_capture("Change Sprite Variant");
        } else if (strcmp(elem_label, "Cutout") == 0 && sel_co >= 0) {
            snprintf(g_cutouts[sel_co].when_expr, sizeof(g_cutouts[sel_co].when_expr), "%s", new_when);
            undo_snapshot_capture("Change Cutout Variant");
        } else if (sel_ba >= 0) {
            snprintf(g_bg_alphas[sel_ba].when_expr, sizeof(g_bg_alphas[sel_ba].when_expr), "%s", new_when);
            undo_snapshot_capture("Change BackgroundAlpha Variant");
        }
        InvalidateRect(hwnd, NULL, FALSE);
        update_status_bar();
    }
}

bool get_overlay_tools_clay_layout(int work_h, ZupatherClayOverlayToolsLayout *out_layout) {
    if (!out_layout) return false;
    int sel_ba = get_active_selected_bgalpha_idx();
    int sel_co = get_active_selected_cutout_idx();
    int sel_sp = get_active_selected_sprite_idx();
    bool has_ba_sel = (g_mode_overlay && sel_ba >= 0 && sel_ba < g_bg_alpha_count);
    bool has_co_sel = (g_mode_overlay && ((sel_co >= 0 && sel_co < g_cutout_count) || g_placing_cutout));
    bool has_sp_sel = (g_mode_overlay && ((sel_sp >= 0 && sel_sp < g_sprite_count) || g_placing_sprite));
    bool has_replace_ctrl = (g_mode_overlay && ((sel_co >= 0 && sel_co < g_cutout_count) ||
                                              (sel_sp >= 0 && sel_sp < g_sprite_count) ||
                                              (sel_ba >= 0 && sel_ba < g_bg_alpha_count)));
    bool has_prio_ctrl = (has_co_sel || has_sp_sel);
    bool has_ba_ctrl = (!has_prio_ctrl && has_ba_sel);
    bool has_blend_ctrl = has_sp_sel;
    bool has_var_ctrl = (has_sp_sel || has_co_sel || has_ba_sel || (g_mode_overlay && g_placing_bgalpha));
    char var_ids[CLAY_OV_MAX_VAR_ROWS][64];
    int n_vars = zupather_collect_variant_ids(var_ids, CLAY_OV_MAX_VAR_ROWS);
    return zupather_clay_layout_overlay_tools(
        HUD_RIGHT_PANEL_W, work_h, g_hud_overlay_collapsed,
        n_vars, has_replace_ctrl, has_ba_ctrl, has_prio_ctrl, has_blend_ctrl, has_var_ctrl,
        out_layout
    );
}

int get_overlay_tools_content_height(void) {
    ZupatherClayOverlayToolsLayout clay;
    if (!get_overlay_tools_clay_layout(9999, &clay)) {
        return g_hud_overlay_collapsed ? 26 : 180;
    }
    return clay.content_height;
}

int get_overlay_tools_hud_max_scroll(int work_h) {
    if (g_hud_overlay_collapsed) return 0;
    int content_h = get_overlay_tools_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_overlay_tools_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_overlay_tools_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_overlay_tools_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 50) avail_h = 50;

    int track_y = 26;
    int track_h = avail_h - 32;
    if (track_h <= 15) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 20) thumb_h = 20;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_overlay_tools_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

/* Calculate Top-Right Overlay Tools HUD bounding rect */
void get_top_right_overlay_hud_rect(int client_w, int work_h, RECT *rc) {
    int tr_w = g_hud_overlay_collapsed ? HUD_RIGHT_COLLAPSED_W : HUD_RIGHT_PANEL_W;
    int full_h = get_overlay_tools_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int tr_h = (full_h > max_avail_h) ? max_avail_h : full_h;

    rc->left = client_w - tr_w - 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + tr_w;
    rc->bottom = rc->top + tr_h;
}

/* Render Floating Workspace HUD Panels (50% opacity collapsed, 100% expanded) */
void render_curve_submode_huds(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    if (!g_mode_curve || !g_has_canvas) {
        if (!g_mode_overlay && g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
        hide_all_zr_diff_edits();
        return;
    }

    int max_guide_s = get_guide_hud_max_scroll(work_h);
    if (g_hud_guide_scroll_y > max_guide_s) g_hud_guide_scroll_y = max_guide_s;
    if (g_hud_guide_scroll_y < 0) g_hud_guide_scroll_y = 0;

    int max_attr_s = get_attr_hud_max_scroll(work_h);
    if (g_hud_attr_scroll_y > max_attr_s) g_hud_attr_scroll_y = max_attr_s;
    if (g_hud_attr_scroll_y < 0) g_hud_attr_scroll_y = 0;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    /* -------------------------------------------------------------
     * 1. Top-Right HUD: Mode Switcher (Draw Mode vs Variable Mode)
     * ------------------------------------------------------------- */
    RECT rc_tr;
    get_top_right_hud_rect(client_w, work_h, &rc_tr);
    int tr_w = rc_tr.right - rc_tr.left;
    int tr_h = rc_tr.bottom - rc_tr.top;

    HDC dc_tr = hud_acquire_tr_dc(mem_dc, tr_w, tr_h);
    if (!dc_tr) return;

    HBRUSH br_bg_tr = CreateSolidBrush(panel_bg);
    RECT rc_tr_local = { 0, 0, tr_w, tr_h };
    FillRect(dc_tr, &rc_tr_local, br_bg_tr);
    DeleteObject(br_bg_tr);

    HPEN pen_bdr_tr = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tr = (HPEN)SelectObject(dc_tr, pen_bdr_tr);
    SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tr, 0, 0, tr_w, tr_h);
    SelectObject(dc_tr, old_pen_tr);
    DeleteObject(pen_bdr_tr);

    SetBkMode(dc_tr, TRANSPARENT);

    if (g_hud_mode_collapsed) {
        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
        hide_all_zr_diff_edits();
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_t = { 8, 0, tr_w - 52, tr_h };
        DrawTextA(dc_tr, "[+] Curve Tools", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 52, 0, tr_w - 22, tr_h };
        DrawTextA(dc_tr, "[F2]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_chev = { tr_w - 20, 0, tr_w - 4, tr_h };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_title = { 8, 4, 126, 20 };
        DrawTextA(dc_tr, "Curve Tools", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 110, 4, tr_w - 22, 20 };
        DrawTextA(dc_tr, "[F2 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_chev = { tr_w - 20, 4, tr_w - 4, 20 };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Clip content area below header */
        HRGN clip_tr = CreateRectRgn(1, 23, tr_w - 1, tr_h - 1);
        SelectClipRgn(dc_tr, clip_tr);

        int sy = -g_hud_attr_scroll_y;

        /* Dedicated Top Views Category */
        draw_hud_views_header(dc_tr, tr_w, CURVE_HUD_VIEWS_HDR_Y + sy, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CURVE_HUD_VIEWS_HDR_Y + 18 + sy, g_show_curve, "Show Curve", "Ctrl+Shift+V", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CURVE_HUD_VIEWS_HDR_Y + 38 + sy, g_show_skull, "Show Skull", "Ctrl+Shift+K", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CURVE_HUD_VIEWS_HDR_Y + 58 + sy, g_show_rolling_balls, "Show Rolling Balls", "Ctrl+L", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CURVE_HUD_VIEWS_HDR_Y + 78 + sy, g_3d_rolling_balls, "3D Rolling Balls", "Ctrl+Shift+D", is_dark, th);
        draw_hud_section_sep(dc_tr, tr_w, CURVE_HUD_VIEWS_SEP_Y + sy, is_dark);

        int top_y = CURVE_HUD_TOOLS_TOP_Y;

        /* Row 1: Import Path & Export Path buttons */
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;
        RECT rc_btn_imp = { 8, top_y + sy, mid_l, top_y + 22 + sy };
        HBRUSH br_imp = CreateSolidBrush(is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        FillRect(dc_tr, &rc_btn_imp, br_imp);
        DeleteObject(br_imp);
        FrameRect(dc_tr, &rc_btn_imp, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        DrawTextA(dc_tr, "Import Path", -1, &rc_btn_imp, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        RECT rc_btn_exp = { mid_r, top_y + sy, tr_w - 8, top_y + 22 + sy };
        HBRUSH br_exp = CreateSolidBrush(is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        FillRect(dc_tr, &rc_btn_exp, br_exp);
        DeleteObject(br_exp);
        FrameRect(dc_tr, &rc_btn_exp, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        DrawTextA(dc_tr, "Export Path", -1, &rc_btn_exp, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Row 2: Segmented Switch Pill (Draw | Prio | Tunnel | Clump | Diff) */
        RECT rc_switch_box = { 8, top_y + 26 + sy, tr_w - 8, top_y + 48 + sy };
        int sw_w = (tr_w - 16) / CURVE_SUBMODE_COUNT;
        RECT rc_sw[CURVE_SUBMODE_COUNT];
        for (int m = 0; m < CURVE_SUBMODE_COUNT; ++m) {
            rc_sw[m].left   = 8 + sw_w * m;
            rc_sw[m].top    = top_y + 26 + sy;
            rc_sw[m].right  = (m == CURVE_SUBMODE_COUNT - 1) ? (tr_w - 8) : (8 + sw_w * (m + 1));
            rc_sw[m].bottom = top_y + 48 + sy;
        }
        const char *sw_labels[CURVE_SUBMODE_COUNT] = { "Draw", "Prio", "Tunnel", "Clump", "Diff" };

        for (int m = 0; m < CURVE_SUBMODE_COUNT; ++m) {
            bool is_active = ((int)g_curve_submode == m);
            HBRUSH br_sw = CreateSolidBrush(is_active ? th->text_accent_blue : (is_dark ? RGB(30, 35, 46) : RGB(230, 234, 242)));
            FillRect(dc_tr, &rc_sw[m], br_sw);
            DeleteObject(br_sw);

            SelectObject(dc_tr, is_active ? g_font_primary_bold : g_font_primary_regular);
            SetTextColor(dc_tr, is_active ? RGB(255, 255, 255) : th->text_secondary);
            DrawTextA(dc_tr, sw_labels[m], -1, &rc_sw[m], DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        FrameRect(dc_tr, &rc_switch_box, (HBRUSH)GetStockObject(BLACK_BRUSH));

        if (g_curve_submode != CURVE_SUBMODE_DIFF) {
            hide_all_zr_diff_edits();
        }
        if (g_curve_submode == CURVE_SUBMODE_DRAW) {
            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
            if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, is_dark ? RGB(160, 180, 210) : RGB(70, 90, 120));
            RECT rc_sub = { 8, top_y + 52 + sy, tr_w - 8, top_y + 74 + sy };
            DrawTextA(dc_tr, "Pen Tool: Geometry Active", -1, &rc_sub, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        } else if (g_curve_submode == CURVE_SUBMODE_PRIORITY) {
            /* Interactive Priority Controls */
            if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
            RECT rc_prio_lbl = { 10, top_y + 52 + sy, 76, top_y + 74 + sy };
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Priority:", -1, &rc_prio_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            RECT rc_prio_frame = { 82, top_y + 52 + sy, 138, top_y + 74 + sy };
            HBRUSH br_prio_bg = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            FillRect(dc_tr, &rc_prio_frame, br_prio_bg);
            DeleteObject(br_prio_bg);
            FrameRect(dc_tr, &rc_prio_frame, (HBRUSH)GetStockObject(BLACK_BRUSH));

            if (g_edit_prio) {
                int prio_x = rc_tr.left + 82;
                int prio_y = rc_tr.top + top_y + 52 + sy;
                int prio_w = 56;
                int prio_h = 22;
                position_hud_edit_control(g_edit_prio, true, prio_x, prio_y, prio_w, prio_h, rc_tr.top + 23, rc_tr.bottom);
                if (prio_y >= rc_tr.top + 23 && prio_y + prio_h <= rc_tr.bottom) {
                    if (!g_in_prio_update && GetFocus() != g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%u", g_var_prio_val);
                        char cur_txt[16] = {0};
                        GetWindowTextA(g_edit_prio, cur_txt, sizeof(cur_txt));
                        if (strcmp(cur_txt, buf) != 0) {
                            g_in_prio_update = true;
                            SetWindowTextA(g_edit_prio, buf);
                            g_in_prio_update = false;
                        }
                    }
                }
            }

            /* Quick [-] and [+] Buttons */
            int pm_x0 = 144;
            int pm_w = (tr_w - 8 - pm_x0 - 6) / 2;
            RECT rc_btn_minus = { pm_x0, top_y + 52 + sy, pm_x0 + pm_w, top_y + 74 + sy };
            RECT rc_btn_plus  = { pm_x0 + pm_w + 6, top_y + 52 + sy, tr_w - 8, top_y + 74 + sy };
            HBRUSH br_pm = CreateSolidBrush(is_dark ? RGB(45, 52, 68) : RGB(220, 226, 235));
            FillRect(dc_tr, &rc_btn_minus, br_pm);
            FillRect(dc_tr, &rc_btn_plus, br_pm);
            DeleteObject(br_pm);
            FrameRect(dc_tr, &rc_btn_minus, (HBRUSH)GetStockObject(BLACK_BRUSH));
            FrameRect(dc_tr, &rc_btn_plus, (HBRUSH)GetStockObject(BLACK_BRUSH));

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "-", -1, &rc_btn_minus, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            DrawTextA(dc_tr, "+", -1, &rc_btn_plus, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) {
            /* Interactive Tunnel (Unhittable) Controls */
            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
            if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
            bool is_unhittable = (g_var_tunnel_val == 1);
            RECT rc_box = { 10, top_y + 56 + sy, 24, top_y + 70 + sy };
            COLORREF box_bg = is_unhittable ? RGB(220, 90, 40) : (is_dark ? RGB(30, 35, 46) : RGB(255, 255, 255));
            HBRUSH br_box = CreateSolidBrush(box_bg);
            FillRect(dc_tr, &rc_box, br_box);
            DeleteObject(br_box);

            HPEN pen_box = CreatePen(PS_SOLID, 1, is_unhittable ? RGB(255, 140, 50) : (is_dark ? RGB(80, 95, 120) : RGB(160, 175, 195)));
            HPEN old_pen = (HPEN)SelectObject(dc_tr, pen_box);
            SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
            Rectangle(dc_tr, rc_box.left, rc_box.top, rc_box.right, rc_box.bottom);
            SelectObject(dc_tr, old_pen);
            DeleteObject(pen_box);

            if (is_unhittable) {
                HPEN chk_pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                HPEN prev_p = (HPEN)SelectObject(dc_tr, chk_pen);
                POINT pts[3] = {
                    { rc_box.left + 3, rc_box.top + 7 },
                    { rc_box.left + 6, rc_box.top + 10 },
                    { rc_box.left + 11, rc_box.top + 3 }
                };
                Polyline(dc_tr, pts, 3);
                SelectObject(dc_tr, prev_p);
                DeleteObject(chk_pen);
            }

            RECT rc_chk_lbl = { 28, top_y + 52 + sy, tr_w - 8, top_y + 74 + sy };
            SelectObject(dc_tr, is_unhittable ? g_font_primary_bold : g_font_primary_regular);
            SetTextColor(dc_tr, is_unhittable ? RGB(255, 140, 50) : th->text_primary);
            DrawTextA(dc_tr, "Unhittable Track (Tunnel)", -1, &rc_chk_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
            /* Interactive Clamping Controls */
            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);

            /* Row 3: Horizontal Slider Track */
            int trk_x0 = CURVE_CLAMP_SLIDER_X0, trk_x1 = CURVE_CLAMP_SLIDER_X1;
            int trk_y = top_y + 60 + sy;

            HPEN trk_pen = CreatePen(PS_SOLID, 3, is_dark ? RGB(50, 58, 75) : RGB(200, 208, 220));
            HPEN old_p = (HPEN)SelectObject(dc_tr, trk_pen);
            MoveToEx(dc_tr, trk_x0, trk_y, NULL);
            LineTo(dc_tr, trk_x1, trk_y);
            SelectObject(dc_tr, old_p);
            DeleteObject(trk_pen);

            /* Center Notch (0.00 Normal) */
            int mid_x = (trk_x0 + trk_x1) / 2;
            HPEN notch_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(100, 115, 140) : RGB(140, 150, 170));
            old_p = (HPEN)SelectObject(dc_tr, notch_pen);
            MoveToEx(dc_tr, mid_x, trk_y - 4, NULL);
            LineTo(dc_tr, mid_x, trk_y + 5);
            SelectObject(dc_tr, old_p);
            DeleteObject(notch_pen);

            /* Slider Thumb Knob */
            float ratio = (g_var_clamp_val + 1.0f) * 0.5f;
            if (ratio < 0.0f) ratio = 0.0f;
            if (ratio > 1.0f) ratio = 1.0f;
            int thumb_x = trk_x0 + (int)roundf(ratio * (float)(trk_x1 - trk_x0));

            COLORREF thumb_col;
            if (g_var_clamp_val >= 0.995f) thumb_col = RGB(255, 255, 255); /* White Portal */
            else if (g_var_clamp_val < -0.005f) thumb_col = RGB(255, 60, 60); /* Red Clump */
            else if (fabsf(g_var_clamp_val) < 0.005f) thumb_col = RGB(255, 215, 0); /* Yellow Normal */
            else thumb_col = RGB(255, 255, 255); /* White Loose */

            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 2, RGB(20, 25, 35));
            old_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_b = (HBRUSH)SelectObject(dc_tr, th_br);
            Ellipse(dc_tr, thumb_x - 6, trk_y - 6, thumb_x + 7, trk_y + 7);
            SelectObject(dc_tr, old_b);
            SelectObject(dc_tr, old_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);

            /* Row 4: Two-Way Synchronized Dist Edit Box & Status Tag */
            RECT rc_dist_lbl = { 10, top_y + 74 + sy, 76, top_y + 94 + sy };
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Dist (px):", -1, &rc_dist_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            RECT rc_dist_frame = { 78, top_y + 74 + sy, 142, top_y + 94 + sy };
            HBRUSH br_dist_bg = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            FillRect(dc_tr, &rc_dist_frame, br_dist_bg);
            DeleteObject(br_dist_bg);
            FrameRect(dc_tr, &rc_dist_frame, (HBRUSH)GetStockObject(BLACK_BRUSH));

            if (g_edit_clamp_dist) {
                int dist_x = rc_tr.left + 78;
                int dist_y = rc_tr.top + top_y + 74 + sy;
                int dist_w = 64;
                int dist_h = 20;
                position_hud_edit_control(g_edit_clamp_dist, true, dist_x, dist_y, dist_w, dist_h, rc_tr.top + 23, rc_tr.bottom);
                if (dist_y >= rc_tr.top + 23 && dist_y + dist_h <= rc_tr.bottom) {
                    if (!g_in_clamp_dist_update && GetFocus() != g_edit_clamp_dist) {
                        sync_clamp_dist_edit_box();
                    }
                }
            }

            const char *status_tag = "";
            COLORREF tag_col = thumb_col;
            if (g_var_clamp_val >= 0.995f) {
                status_tag = "Teleport";
                tag_col = RGB(255, 255, 255);
            } else if (g_var_clamp_val <= -0.995f) {
                status_tag = "(Trap 0px)";
                tag_col = RGB(255, 60, 60);
            } else if (fabsf(g_var_clamp_val) < 0.005f) {
                status_tag = "(Normal)";
                tag_col = RGB(255, 215, 0);
            } else if (g_var_clamp_val < -0.005f) {
                status_tag = "(Clump)";
                tag_col = RGB(255, 60, 60);
            } else {
                status_tag = "(Loose)";
                tag_col = RGB(255, 255, 255);
            }

            RECT rc_tag = { 148, top_y + 74 + sy, tr_w - 8, top_y + 94 + sy };
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, tag_col);
            DrawTextA(dc_tr, status_tag, -1, &rc_tag, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            /* Row 5: Preset Shortcut Buttons [-1] [0] [+1] */
            int pre_w = (tr_w - 16 - 12) / 3;
            RECT rc_presets[3] = {
                { 8,                   top_y + 100 + sy, 8 + pre_w,           top_y + 120 + sy },
                { 8 + pre_w + 6,       top_y + 100 + sy, 8 + pre_w * 2 + 6,   top_y + 120 + sy },
                { 8 + pre_w * 2 + 12,  top_y + 100 + sy, tr_w - 8,            top_y + 120 + sy }
            };
            const char *preset_labels[3] = { "[-1]", "[0]", "[+1]" };

            for (int k = 0; k < 3; ++k) {
                HBRUSH br_pre = CreateSolidBrush(is_dark ? RGB(38, 44, 56) : RGB(225, 230, 240));
                FillRect(dc_tr, &rc_presets[k], br_pre);
                DeleteObject(br_pre);
                FrameRect(dc_tr, &rc_presets[k], (HBRUSH)GetStockObject(BLACK_BRUSH));

                SelectObject(dc_tr, g_font_mono_bold);
                SetTextColor(dc_tr, th->text_primary);
                DrawTextA(dc_tr, preset_labels[k], -1, &rc_presets[k], DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }
        } else if (g_curve_submode == CURVE_SUBMODE_DIFF) {
            if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
            if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);

            ZupatherClayCurveDiffLayout clay;
            if (!get_curve_diff_clay_layout(&clay)) {
                SelectClipRgn(dc_tr, NULL);
                DeleteObject(clip_tr);
                return;
            }

            bool *zr_en_ptr = NULL;
            int active_pidx = -1;
            const ZrCurveParams *zr = get_active_zr_params(&zr_en_ptr, &active_pidx);
            bool zr_enabled = (zr_en_ptr && *zr_en_ptr);

            /* Unified ZR Path Difficulty Toggle Pill (Matches Scrolling Nebula styling) */
            COLORREF zr_accent = is_dark ? RGB(240, 185, 70) : RGB(205, 130, 15);
            draw_hud_checkbox(dc_tr, clay.rc_enable_chk.left, clay.rc_enable_chk.top + 4 + sy, zr_enabled, is_dark, zr_accent);

            RECT rc_badge = clay.rc_enable_badge;
            OffsetRect(&rc_badge, 0, sy);
            COLORREF bg_badge = is_dark ? (zr_enabled ? RGB(68, 52, 24) : RGB(38, 34, 28))
                                        : (zr_enabled ? RGB(255, 236, 175) : RGB(248, 242, 226));
            COLORREF bdr_badge = is_dark ? (zr_enabled ? RGB(240, 185, 70) : RGB(115, 92, 52))
                                         : (zr_enabled ? RGB(205, 145, 25) : RGB(185, 165, 120));
            HBRUSH br_bdg = CreateSolidBrush(bg_badge);
            HPEN pen_bdg = CreatePen(PS_SOLID, 1, bdr_badge);
            HBRUSH old_bb = (HBRUSH)SelectObject(dc_tr, br_bdg);
            HPEN old_bp = (HPEN)SelectObject(dc_tr, pen_bdg);
            RoundRect(dc_tr, rc_badge.left, rc_badge.top, rc_badge.right, rc_badge.bottom, 4, 4);
            SelectObject(dc_tr, old_bb);
            SelectObject(dc_tr, old_bp);
            DeleteObject(br_bdg);
            DeleteObject(pen_bdg);

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, is_dark ? (zr_enabled ? RGB(255, 225, 130) : RGB(195, 165, 105))
                                        : (zr_enabled ? RGB(130, 75, 0) : RGB(145, 100, 35)));
            DrawTextA(dc_tr, " * ZR Path Difficulty", -1, &rc_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            /* Word-wrapped optional note (dynamically sized by Clay so it never clips) */
            RECT rc_sub_note = clay.rc_sub_note;
            OffsetRect(&rc_sub_note, 0, sy);
            SelectObject(dc_tr, g_font_primary_regular);
            SetTextColor(dc_tr, th->text_secondary);
            DrawTextA(dc_tr, k_zr_diff_sub_note, -1, &rc_sub_note, DT_WORDBREAK | DT_LEFT | DT_TOP | DT_NOPREFIX);

            /* Active Curve indicator row */
            RECT rc_tlbl = clay.rc_track_lbl; OffsetRect(&rc_tlbl, 0, sy);
            RECT rc_tval = clay.rc_track_val; OffsetRect(&rc_tval, 0, sy);
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, "Active Curve:", -1, &rc_tlbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            char curve_tag[48];
            if (active_pidx >= 0 && active_pidx < MAX_PATHS) {
                snprintf(curve_tag, sizeof(curve_tag), "#%d: %.24s", active_pidx + 1, g_paths[active_pidx].name);
            } else {
                snprintf(curve_tag, sizeof(curve_tag), "Staging (0 paths)");
            }
            SelectObject(dc_tr, g_font_mono_bold);
            SetTextColor(dc_tr, zr_enabled ? th->text_primary : th->text_secondary);
            DrawTextA(dc_tr, curve_tag, -1, &rc_tval, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);

            /* Difficulty Presets Row */
            RECT rc_pre_hdr = clay.rc_preset_hdr; OffsetRect(&rc_pre_hdr, 0, sy);
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, "Presets (ZR Reference):", -1, &rc_pre_hdr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            ZrDiffPreset det_preset = zr_enabled ? zr_curve_params_detect_preset(zr) : ZR_DIFF_PRESET_CUSTOM;
            const char *p_names[4] = { "Easy", "Normal", "Hard", "Iron" };
            for (int k = 0; k < 4; ++k) {
                RECT rc_p = clay.rc_presets[k];
                OffsetRect(&rc_p, 0, sy);
                bool is_act = (zr_enabled && (int)det_preset == k);
                HBRUSH br_p = CreateSolidBrush(is_act ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236)));
                FillRect(dc_tr, &rc_p, br_p);
                DeleteObject(br_p);
                FrameRect(dc_tr, &rc_p, (HBRUSH)GetStockObject(BLACK_BRUSH));
                SelectObject(dc_tr, is_act ? g_font_primary_bold : g_font_primary_regular);
                SetTextColor(dc_tr, is_act ? RGB(255, 255, 255) : th->text_primary);
                DrawTextA(dc_tr, p_names[k], -1, &rc_p, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }

            draw_hud_section_sep(dc_tr, tr_w, (clay.rc_sep_attr.top + clay.rc_sep_attr.bottom) / 2 + sy, is_dark);

            RECT rc_attr_hdr = clay.rc_attr_hdr; OffsetRect(&rc_attr_hdr, 0, sy);
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, "CurveDesc Attributes:", -1, &rc_attr_hdr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            const char *row_labels[CLAY_CURVE_DIFF_ROW_COUNT] = {
                "Ball Speed:", "Ball Colors:", "Zuma Score:", "Color Repeat (%):",
                "Max Single:", "Max Clump:", "Start Fill (%):", "Danger Dist:",
                "Zuma Back:", "Zuma Slow:", "Slow Factor (x):", "Powerup Freq:",
                "Powerup Set:", "Skull Angle:"
            };
            char row_vals[CLAY_CURVE_DIFF_ROW_COUNT][32];
            for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
                format_zr_diff_field_value(zr, i, row_vals[i], sizeof(row_vals[i]));
            }

            HBRUSH br_input  = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            HBRUSH br_border = CreateSolidBrush(is_dark ? RGB(65, 75, 90) : RGB(180, 188, 200));
            for (int i = 0; i < CLAY_CURVE_DIFF_ROW_COUNT; ++i) {
                RECT rc_rlbl = clay.rc_row_lbl[i]; OffsetRect(&rc_rlbl, 0, sy);
                RECT rc_rv   = clay.rc_row_val[i]; OffsetRect(&rc_rv,   0, sy);

                if (i == 13) {
                    bool skull_fixed = (zr->skull_rotation >= 0);
                    draw_hud_checkbox(dc_tr, rc_rlbl.left, rc_rlbl.top + 4, skull_fixed, is_dark, th->text_accent_blue);
                    RECT rc_skl = { rc_rlbl.left + 18, rc_rlbl.top, rc_rlbl.right, rc_rlbl.bottom };
                    SelectObject(dc_tr, g_font_primary_bold);
                    SetTextColor(dc_tr, (zr_enabled && skull_fixed) ? th->text_primary : th->text_secondary);
                    DrawTextA(dc_tr, row_labels[i], -1, &rc_skl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

                    FillRect(dc_tr, &rc_rv, br_input);
                    FrameRect(dc_tr, &rc_rv, br_border);

                    bool show_edit = (zr_enabled && skull_fixed);
                    if (show_edit && g_edit_zr_diff[13]) {
                        if (!g_in_zr_diff_edit_update && GetFocus() != g_edit_zr_diff[13]) {
                            char cur_txt[32] = {0};
                            GetWindowTextA(g_edit_zr_diff[13], cur_txt, sizeof(cur_txt));
                            if (strcmp(cur_txt, row_vals[13]) != 0) {
                                g_in_zr_diff_edit_update = true;
                                SetWindowTextA(g_edit_zr_diff[13], row_vals[13]);
                                g_in_zr_diff_edit_update = false;
                            }
                        }
                        position_hud_edit_control(g_edit_zr_diff[13], true,
                            rc_tr.left + rc_rv.left + 1, rc_tr.top + rc_rv.top + 1,
                            (rc_rv.right - rc_rv.left) - 2, (rc_rv.bottom - rc_rv.top) - 2,
                            rc_tr.top + 23, rc_tr.bottom);
                    } else {
                        if (g_edit_zr_diff[13]) position_hud_edit_control(g_edit_zr_diff[13], false, 0, 0, 0, 0, 0, 0);
                        SelectObject(dc_tr, g_font_mono_regular);
                        SetTextColor(dc_tr, th->text_secondary);
                        DrawTextA(dc_tr, row_vals[13], -1, &rc_rv, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                    }
                } else {
                    SelectObject(dc_tr, g_font_primary_bold);
                    SetTextColor(dc_tr, zr_enabled ? th->text_primary : th->text_secondary);
                    DrawTextA(dc_tr, row_labels[i], -1, &rc_rlbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

                    FillRect(dc_tr, &rc_rv, br_input);
                    FrameRect(dc_tr, &rc_rv, br_border);

                    if (i != 12 && zr_enabled && g_edit_zr_diff[i]) {
                        if (!g_in_zr_diff_edit_update && GetFocus() != g_edit_zr_diff[i]) {
                            char cur_txt[32] = {0};
                            GetWindowTextA(g_edit_zr_diff[i], cur_txt, sizeof(cur_txt));
                            if (strcmp(cur_txt, row_vals[i]) != 0) {
                                g_in_zr_diff_edit_update = true;
                                SetWindowTextA(g_edit_zr_diff[i], row_vals[i]);
                                g_in_zr_diff_edit_update = false;
                            }
                        }
                        position_hud_edit_control(g_edit_zr_diff[i], true,
                            rc_tr.left + rc_rv.left + 1, rc_tr.top + rc_rv.top + 1,
                            (rc_rv.right - rc_rv.left) - 2, (rc_rv.bottom - rc_rv.top) - 2,
                            rc_tr.top + 23, rc_tr.bottom);
                    } else {
                        if (i != 12 && g_edit_zr_diff[i]) {
                            position_hud_edit_control(g_edit_zr_diff[i], false, 0, 0, 0, 0, 0, 0);
                        }
                        SelectObject(dc_tr, g_font_mono_bold);
                        SetTextColor(dc_tr, (i == 12 && zr_enabled) ? th->text_accent_blue : th->text_secondary);
                        DrawTextA(dc_tr, row_vals[i], -1, &rc_rv, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                    }
                }
            }
            DeleteObject(br_input);
            DeleteObject(br_border);

            draw_hud_section_sep(dc_tr, tr_w, (clay.rc_sep_flags.top + clay.rc_sep_flags.bottom) / 2 + sy, is_dark);

            RECT rc_flg_hdr = clay.rc_flags_hdr; OffsetRect(&rc_flg_hdr, 0, sy);
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, "ZR Engine Flags:", -1, &rc_flg_hdr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            /* Official PopCap ZumasRevenge.exe CurveData modifiers (default OFF = standard ZR behavior) */
            struct { const char *name; const char *hint; bool val; } flgs[CLAY_CURVE_DIFF_FLAG_COUNT] = {
                { "Auto-Destroy",   "(explode on ZUMA)",  zr->destroy_all == 0 },
                { "Hide Skull Pit", "(no skull pit)",     zr->draw_pit == 0 },
                { "Invincible",     "(no death at pit)",  zr->die_at_end == 0 }
            };
            for (int f = 0; f < CLAY_CURVE_DIFF_FLAG_COUNT; ++f) {
                RECT rc_f = clay.rc_flags[f];
                OffsetRect(&rc_f, 0, sy);
                draw_hud_checkbox(dc_tr, rc_f.left, rc_f.top + 3, flgs[f].val, is_dark, th->text_accent_blue);
                RECT rc_fl = { rc_f.left + 18, rc_f.top, rc_f.right - 92, rc_f.bottom };
                SelectObject(dc_tr, g_font_primary_bold);
                SetTextColor(dc_tr, (zr_enabled && flgs[f].val) ? th->text_primary : th->text_secondary);
                DrawTextA(dc_tr, flgs[f].name, -1, &rc_fl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

                RECT rc_fh = { rc_f.left + 104, rc_f.top, rc_f.right, rc_f.bottom };
                SelectObject(dc_tr, g_font_primary_regular);
                SetTextColor(dc_tr, th->text_secondary);
                DrawTextA(dc_tr, flgs[f].hint, -1, &rc_fh, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            }

            if (g_path_count > 1 && clay.rc_btn_sync.right > clay.rc_btn_sync.left) {
                RECT rc_sync = clay.rc_btn_sync;
                OffsetRect(&rc_sync, 0, sy);
                HBRUSH br_sync = CreateSolidBrush(is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
                FillRect(dc_tr, &rc_sync, br_sync);
                DeleteObject(br_sync);
                FrameRect(dc_tr, &rc_sync, (HBRUSH)GetStockObject(BLACK_BRUSH));
                SelectObject(dc_tr, g_font_primary_bold);
                SetTextColor(dc_tr, th->text_accent_blue);
                DrawTextA(dc_tr, "Sync Difficulty to All Curves", -1, &rc_sync, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }
        }

        SelectClipRgn(dc_tr, NULL);
        DeleteObject(clip_tr);

        /* Draw Vertical Scrollbar if overflowing */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_attr_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tr_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tr, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_attr_thumb || g_is_dragging_attr_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_attr_thumb || g_is_dragging_attr_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tr, th_br);
            RoundRect(dc_tr, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tr, old_th_b);
            SelectObject(dc_tr, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    BYTE alpha_tr = g_hud_mode_collapsed ? 128 : 255;
    blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, dc_tr, alpha_tr);

    /* -------------------------------------------------------------
     * 2. Top-Left HUD: Dynamic Shortcuts Cheat-Sheet
     * ------------------------------------------------------------- */
    RECT rc_tl;
    get_top_left_hud_rect(work_h, &rc_tl);
    int tl_w = rc_tl.right - rc_tl.left;
    int tl_h = rc_tl.bottom - rc_tl.top;

    BYTE alpha_tl = g_hud_shortcuts_collapsed ? 128 : 255;
    HDC dc_tl = NULL;
    if (try_blit_guide_cache(mem_dc, &rc_tl, alpha_tl, 1, (int)g_curve_submode,
                             g_hud_shortcuts_collapsed, g_hud_guide_scroll_y,
                             is_dark, (g_is_dragging_guide_thumb || g_is_dragging_guide_bg),
                             &dc_tl)) {
        return;
    }

    HBRUSH br_bg_tl = CreateSolidBrush(panel_bg);
    RECT rc_tl_local = { 0, 0, tl_w, tl_h };
    FillRect(dc_tl, &rc_tl_local, br_bg_tl);
    DeleteObject(br_bg_tl);

    HPEN pen_bdr_tl = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tl = (HPEN)SelectObject(dc_tl, pen_bdr_tl);
    SelectObject(dc_tl, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tl, 0, 0, tl_w, tl_h);
    SelectObject(dc_tl, old_pen_tl);
    DeleteObject(pen_bdr_tl);

    SetBkMode(dc_tl, TRANSPARENT);

    if (g_hud_shortcuts_collapsed) {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_accent_blue);
        RECT rc_t = { 8, 0, 75, tl_h };
        DrawTextA(dc_tl, "[?] Guide", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        /* Clear small keyboard shortcut hint */
        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { 76, 0, tl_w - 22, tl_h };
        DrawTextA(dc_tl, "[F1]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_chev = { tl_w - 20, 0, tl_w - 4, tl_h };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_title = { 8, 4, tl_w - 106, 22 };
        const char *hdr = "Guide: Draw Submode";
        if (g_curve_submode == CURVE_SUBMODE_PRIORITY) hdr = "Guide: Priority Submode";
        else if (g_curve_submode == CURVE_SUBMODE_TUNNEL) hdr = "Guide: Tunnel Submode";
        else if (g_curve_submode == CURVE_SUBMODE_CLAMP) hdr = "Guide: Clump Submode";
        else if (g_curve_submode == CURVE_SUBMODE_DIFF) hdr = "Guide: ZR Difficulty Submode";
        DrawTextA(dc_tl, hdr, -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        /* Clear small keyboard shortcut hint */
        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { tl_w - 104, 4, tl_w - 24, 22 };
        DrawTextA(dc_tl, "[F1 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_chev = { tl_w - 20, 4, tl_w - 4, 22 };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Separator line below title */
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tl, sep_pen);
        MoveToEx(dc_tl, 8, 24, NULL);
        LineTo(dc_tl, tl_w - 8, 24);
        SelectObject(dc_tl, old_sep);
        DeleteObject(sep_pen);

        /* Clip content area below separator */
        HRGN clip_tl = CreateRectRgn(1, 25, tl_w - 1, tl_h - 1);
        SelectClipRgn(dc_tl, clip_tl);

        int count = 0;
        const GuideRow *cur_guide = get_active_curve_guide(&count);
        render_guide_table_rows(dc_tl, cur_guide, count, tl_w, tl_h, g_hud_guide_scroll_y, panel_bg, is_dark, th);

        SelectClipRgn(dc_tl, NULL);
        DeleteObject(clip_tl);

        /* Draw Vertical Scrollbar if overflowing */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tl_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tl, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_guide_thumb || g_is_dragging_guide_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_guide_thumb || g_is_dragging_guide_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tl, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tl, th_br);
            RoundRect(dc_tl, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tl, old_th_b);
            SelectObject(dc_tl, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    blit_hud_surface(mem_dc, rc_tl.left, rc_tl.top, tl_w, tl_h, dc_tl, alpha_tl);
}

/* Render Top-Left Floating Overlay Guide HUD (Collapsible with F1) */
void render_overlay_guide_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    (void)client_w;
    if (!g_mode_overlay || !g_has_canvas) return;

    int max_guide_s = get_overlay_guide_hud_max_scroll(work_h);
    if (g_hud_overlay_guide_scroll_y > max_guide_s) g_hud_overlay_guide_scroll_y = max_guide_s;
    if (g_hud_overlay_guide_scroll_y < 0) g_hud_overlay_guide_scroll_y = 0;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tl;
    get_top_left_overlay_guide_hud_rect(work_h, &rc_tl);
    int tl_w = rc_tl.right - rc_tl.left;
    int tl_h = rc_tl.bottom - rc_tl.top;

    BYTE alpha_tl = g_hud_overlay_guide_collapsed ? 128 : 255;
    HDC dc_tl = NULL;
    if (try_blit_guide_cache(mem_dc, &rc_tl, alpha_tl, 2, 0,
                             g_hud_overlay_guide_collapsed, g_hud_overlay_guide_scroll_y,
                             is_dark, (g_is_dragging_ov_guide_thumb || g_is_dragging_ov_guide_bg),
                             &dc_tl)) {
        return;
    }

    HBRUSH br_bg_tl = CreateSolidBrush(panel_bg);
    RECT rc_tl_local = { 0, 0, tl_w, tl_h };
    FillRect(dc_tl, &rc_tl_local, br_bg_tl);
    DeleteObject(br_bg_tl);

    HPEN pen_bdr_tl = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tl = (HPEN)SelectObject(dc_tl, pen_bdr_tl);
    SelectObject(dc_tl, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tl, 0, 0, tl_w, tl_h);
    SelectObject(dc_tl, old_pen_tl);
    DeleteObject(pen_bdr_tl);

    SetBkMode(dc_tl, TRANSPARENT);

    if (g_hud_overlay_guide_collapsed) {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_accent_blue);
        RECT rc_t = { 8, 0, 75, tl_h };
        DrawTextA(dc_tl, "[?] Guide", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { 76, 0, tl_w - 22, tl_h };
        DrawTextA(dc_tl, "[F1]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_chev = { tl_w - 20, 0, tl_w - 4, tl_h };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_title = { 8, 4, 180, 22 };
        DrawTextA(dc_tl, "Guide: Overlay Mode", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { tl_w - 120, 4, tl_w - 24, 22 };
        DrawTextA(dc_tl, "[F1 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_chev = { tl_w - 20, 4, tl_w - 4, 22 };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Separator line below title */
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tl, sep_pen);
        MoveToEx(dc_tl, 8, 24, NULL);
        LineTo(dc_tl, tl_w - 8, 24);
        SelectObject(dc_tl, old_sep);
        DeleteObject(sep_pen);

        /* Clip content area below separator */
        HRGN clip_tl = CreateRectRgn(1, 25, tl_w - 1, tl_h - 1);
        SelectClipRgn(dc_tl, clip_tl);

        int num_lines = (int)(sizeof(g_overlay_guide_lines) / sizeof(g_overlay_guide_lines[0]));
        render_text_guide_lines(dc_tl, g_overlay_guide_lines, num_lines, tl_w, tl_h, g_hud_overlay_guide_scroll_y, is_dark, th);

        SelectClipRgn(dc_tl, NULL);
        DeleteObject(clip_tl);

        /* Draw Vertical Scrollbar ONLY IF content overflows */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_overlay_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tl_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tl, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_ov_guide_thumb || g_is_dragging_ov_guide_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_ov_guide_thumb || g_is_dragging_ov_guide_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tl, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tl, th_br);
            RoundRect(dc_tl, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tl, old_th_b);
            SelectObject(dc_tl, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    blit_hud_surface(mem_dc, rc_tl.left, rc_tl.top, tl_w, tl_h, dc_tl, alpha_tl);
}

/* Render Top-Right Floating Overlay Mode & Tools HUD (Collapsible with F2) */
void render_overlay_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    if (!g_mode_overlay || !g_has_canvas) return;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tr;
    get_top_right_overlay_hud_rect(client_w, work_h, &rc_tr);
    int tr_w = rc_tr.right - rc_tr.left;
    int tr_h = rc_tr.bottom - rc_tr.top;

    HDC dc_tr = hud_acquire_tr_dc(mem_dc, tr_w, tr_h);
    if (!dc_tr) return;

    HBRUSH br_bg_tr = CreateSolidBrush(panel_bg);
    RECT rc_tr_local = { 0, 0, tr_w, tr_h };
    FillRect(dc_tr, &rc_tr_local, br_bg_tr);
    DeleteObject(br_bg_tr);

    HPEN pen_bdr_tr = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tr = (HPEN)SelectObject(dc_tr, pen_bdr_tr);
    SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tr, 0, 0, tr_w, tr_h);
    SelectObject(dc_tr, old_pen_tr);
    DeleteObject(pen_bdr_tr);

    SetBkMode(dc_tr, TRANSPARENT);

    int max_ov_tools_s = get_overlay_tools_hud_max_scroll(work_h);
    if (g_hud_overlay_tools_scroll_y > max_ov_tools_s) g_hud_overlay_tools_scroll_y = max_ov_tools_s;
    if (g_hud_overlay_tools_scroll_y < 0) g_hud_overlay_tools_scroll_y = 0;

    ZupatherClayOverlayToolsLayout clay;
    get_overlay_tools_clay_layout(work_h, &clay);

    if (g_hud_overlay_collapsed) {
        if (g_edit_prio) ShowWindow(g_edit_prio, SW_HIDE);
        if (g_edit_overlay_opacity) ShowWindow(g_edit_overlay_opacity, SW_HIDE);
        if (g_edit_clamp_dist) ShowWindow(g_edit_clamp_dist, SW_HIDE);
        hide_all_zr_diff_edits();
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        DrawTextA(dc_tr, "[+] Overlay Tools", -1, &clay.rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        DrawTextA(dc_tr, "[F2]", -1, &clay.rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_primary);
        draw_ui_chevron_triangle(dc_tr, clay.rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        /* Header */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        DrawTextA(dc_tr, "Overlay Tools", -1, &clay.rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        DrawTextA(dc_tr, "[F2 to hide]", -1, &clay.rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        draw_ui_chevron_triangle(dc_tr, clay.rc_chev, CHEVRON_UP, th->text_secondary);

        /* Clip content area below header */
        int clip_top = (clay.rc_header.bottom > 0) ? (clay.rc_header.bottom - 1) : 23;
        HRGN clip_tr = CreateRectRgn(1, clip_top, tr_w - 1, tr_h - 1);
        SelectClipRgn(dc_tr, clip_tr);

        int sy = -g_hud_overlay_tools_scroll_y;

        /* Dedicated Top Views Category (+ Variant Toggles) */
        draw_hud_views_header(dc_tr, tr_w, clay.rc_views_hdr.top + sy, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, clay.rc_view_cutout.top + sy, g_show_cutout, "Show Cutout", "Ctrl+Shift+X", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, clay.rc_view_sprite.top + sy, g_show_sprite, "Show Sprite", "Ctrl+Shift+P", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, clay.rc_view_bgalpha.top + sy, g_show_bgalpha, "Show BgAlpha", "Ctrl+Shift+G", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, clay.rc_view_animate_media.top + sy, g_animate_media, "Animate WebP & Spritesheet", "Ctrl+Shift+A", is_dark, th);

        if (clay.variant_row_count > 0) {
            char var_ids[CLAY_OV_MAX_VAR_ROWS][64];
            int n_vars = zupather_collect_variant_ids(var_ids, CLAY_OV_MAX_VAR_ROWS);

            bool is_all_mode = (g_active_edit_variant[0] == '\0');
            RECT rc_vt = clay.rc_var_toggle_btn;
            OffsetRect(&rc_vt, 0, sy);
            HBRUSH br_vt = CreateSolidBrush(is_all_mode ? (is_dark ? RGB(30, 68, 112) : RGB(205, 228, 255))
                                                        : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236)));
            FillRect(dc_tr, &rc_vt, br_vt);
            DeleteObject(br_vt);
            FrameRect(dc_tr, &rc_vt, (HBRUSH)GetStockObject(BLACK_BRUSH));
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, is_all_mode ? th->text_accent_blue : th->text_secondary);
            DrawTextA(dc_tr, is_all_mode ? "Skin: All / Base [Active]" : "Reset to All / Base", -1, &rc_vt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            for (int vi = 0; vi < clay.variant_row_count && vi < n_vars; ++vi) {
                bool is_act = (g_active_edit_variant[0] && _stricmp(g_active_edit_variant, var_ids[vi]) == 0);
                const char *dn = var_ids[vi];
                for (int k = 0; k < g_level_variant_count; ++k) {
                    if (_stricmp(g_level_variants[k].id, var_ids[vi]) == 0 && g_level_variants[k].dispname[0]) {
                        dn = g_level_variants[k].dispname;
                        break;
                    }
                }
                char v_lbl[96];
                snprintf(v_lbl, sizeof(v_lbl), "%d: %s", vi + 1, dn);
                char v_key[16];
                if (vi < 9) snprintf(v_key, sizeof(v_key), "Alt+%d", vi + 1);
                else v_key[0] = '\0';
                draw_hud_view_checkbox_row(dc_tr, tr_w, clay.rc_var_rows[vi].top + sy,
                                           is_act ? true : (is_all_mode && zupather_is_variant_visible(var_ids[vi])),
                                           v_lbl, v_key, is_dark, th);
            }
        }

        draw_hud_section_sep(dc_tr, tr_w, clay.rc_views_sep.top + 2 + sy, is_dark);

        /* Row 1: [+ Background Alpha] */
        RECT rc_btn_bg = clay.rc_btn_bgalpha;
        OffsetRect(&rc_btn_bg, 0, sy);
        COLORREF bg_col_bg = g_placing_bgalpha ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        HBRUSH br_btn_bg = CreateSolidBrush(bg_col_bg);
        FillRect(dc_tr, &rc_btn_bg, br_btn_bg);
        DeleteObject(br_btn_bg);
        FrameRect(dc_tr, &rc_btn_bg, (HBRUSH)GetStockObject(BLACK_BRUSH));

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, g_placing_bgalpha ? RGB(255, 255, 255) : th->text_accent_blue);
        DrawTextA(dc_tr, "+ Background Alpha", -1, &rc_btn_bg, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Row 2: [+ Sprite] [+ Cutout] */
        RECT rc_btn_sp = clay.rc_btn_sprite;
        RECT rc_btn_co = clay.rc_btn_cutout;
        OffsetRect(&rc_btn_sp, 0, sy);
        OffsetRect(&rc_btn_co, 0, sy);

        COLORREF bg_col_sp = g_placing_sprite ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        HBRUSH br_btn_sp = CreateSolidBrush(bg_col_sp);
        FillRect(dc_tr, &rc_btn_sp, br_btn_sp);
        DeleteObject(br_btn_sp);
        FrameRect(dc_tr, &rc_btn_sp, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc_tr, g_placing_sprite ? RGB(255, 255, 255) : th->text_accent_blue);
        DrawTextA(dc_tr, "+ Sprite", -1, &rc_btn_sp, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        COLORREF bg_col_co = g_placing_cutout ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        HBRUSH br_btn_co = CreateSolidBrush(bg_col_co);
        FillRect(dc_tr, &rc_btn_co, br_btn_co);
        DeleteObject(br_btn_co);
        FrameRect(dc_tr, &rc_btn_co, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc_tr, g_placing_cutout ? RGB(255, 255, 255) : th->text_accent_blue);
        DrawTextA(dc_tr, "+ Cutout", -1, &rc_btn_co, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Optional Replace Image... button for Selected Cutout / Sprite / BgAlpha */
        if (clay.rc_btn_replace_img.right > clay.rc_btn_replace_img.left) {
            RECT rc_rep = clay.rc_btn_replace_img;
            OffsetRect(&rc_rep, 0, sy);
            HBRUSH br_rep = CreateSolidBrush(is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
            FillRect(dc_tr, &rc_rep, br_rep);
            DeleteObject(br_rep);
            FrameRect(dc_tr, &rc_rep, (HBRUSH)GetStockObject(BLACK_BRUSH));
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, "Replace Image...", -1, &rc_rep, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }

        /* Row 3: Dynamic Context Button + Priority / Vx Vy */
        RECT rc_btn_motion = clay.rc_btn_variable;
        OffsetRect(&rc_btn_motion, 0, sy);
        int sel_ba_idx = get_active_selected_bgalpha_idx();
        int sel_co_idx = get_active_selected_cutout_idx();
        int sel_sp_idx = get_active_selected_sprite_idx();
        bool has_sel_ba = (g_mode_overlay && sel_ba_idx >= 0 && sel_ba_idx < g_bg_alpha_count);
        bool has_sel_co = (g_mode_overlay && ((sel_co_idx >= 0 && sel_co_idx < g_cutout_count) || g_placing_cutout));
        bool has_sel_sp = (g_mode_overlay && ((sel_sp_idx >= 0 && sel_sp_idx < g_sprite_count) || g_placing_sprite));
        bool has_target = has_sel_ba || has_sel_co || has_sel_sp || g_placing_bgalpha;

        bool is_active_mode = (has_sel_ba && g_placing_bgalpha_vector) ||
                              ((has_sel_co || has_sel_sp) && g_adjusting_overlay_priority);

        const char *btn_text = "Set Variable";
        if (has_sel_ba || g_placing_bgalpha) {
            btn_text = "Set Motion";
        } else if (has_sel_co || has_sel_sp) {
            btn_text = "Set Priority";
        }

        COLORREF bg_col_motion;
        COLORREF text_col_motion;
        if (is_active_mode) {
            bg_col_motion = th->text_accent_blue;
            text_col_motion = RGB(255, 255, 255);
        } else if (has_target) {
            bg_col_motion = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
            text_col_motion = th->text_accent_blue;
        } else {
            bg_col_motion = is_dark ? RGB(26, 30, 40) : RGB(236, 239, 244);
            text_col_motion = is_dark ? RGB(90, 98, 112) : RGB(165, 172, 182);
        }

        HBRUSH br_btn_motion = CreateSolidBrush(bg_col_motion);
        FillRect(dc_tr, &rc_btn_motion, br_btn_motion);
        DeleteObject(br_btn_motion);

        HBRUSH br_border_disabled = CreateSolidBrush(is_dark ? RGB(45, 52, 66) : RGB(195, 202, 212));
        FrameRect(dc_tr, &rc_btn_motion, has_target ? (HBRUSH)GetStockObject(BLACK_BRUSH) : br_border_disabled);
        DeleteObject(br_border_disabled);

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, text_col_motion);
        DrawTextA(dc_tr, btn_text, -1, &rc_btn_motion, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        if (has_sel_co || has_sel_sp) {
            RECT rc_prio_lbl = clay.rc_prio_lbl;
            RECT rc_prio_frame = clay.rc_prio_edit;
            OffsetRect(&rc_prio_lbl, 0, sy);
            OffsetRect(&rc_prio_frame, 0, sy);

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Priority:", -1, &rc_prio_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            HBRUSH br_prio_bg = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            FillRect(dc_tr, &rc_prio_frame, br_prio_bg);
            DeleteObject(br_prio_bg);
            FrameRect(dc_tr, &rc_prio_frame, (HBRUSH)GetStockObject(BLACK_BRUSH));

            if (g_edit_prio) {
                int prio_x = rc_tr.left + rc_prio_frame.left;
                int prio_y = rc_tr.top + rc_prio_frame.top;
                int prio_w = rc_prio_frame.right - rc_prio_frame.left;
                int prio_h = rc_prio_frame.bottom - rc_prio_frame.top;
                position_hud_edit_control(g_edit_prio, true, prio_x, prio_y, prio_w, prio_h, rc_tr.top + clip_top, rc_tr.bottom);
                if (prio_y >= rc_tr.top + clip_top && prio_y + prio_h <= rc_tr.bottom) {
                    if (!g_in_prio_update && GetFocus() != g_edit_prio) {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%d", g_overlay_current_prio);
                        char cur_txt[16] = {0};
                        GetWindowTextA(g_edit_prio, cur_txt, sizeof(cur_txt));
                        if (strcmp(cur_txt, buf) != 0) {
                            g_in_prio_update = true;
                            SetWindowTextA(g_edit_prio, buf);
                            g_in_prio_update = false;
                        }
                    }
                }
            }

            /* Row 4: Blend Mode Label & Dropdown Button (Exclusive to <Sprite>) */
            if (has_sel_sp) {
                int cur_blend = g_placing_sprite ? g_pending_sprite_blend_mode : g_sprites[sel_sp_idx].blend_mode;
                if (cur_blend < 0 || cur_blend >= BLEND_MODE_COUNT) cur_blend = 0;
                const char *b_name = get_zuma_blend_mode_name(cur_blend);

                RECT rc_blend_lbl = clay.rc_blend_lbl;
                RECT rc_blend_btn = clay.rc_blend_btn;
                OffsetRect(&rc_blend_lbl, 0, sy);
                OffsetRect(&rc_blend_btn, 0, sy);

                SelectObject(dc_tr, g_font_primary_bold);
                SetTextColor(dc_tr, th->text_primary);
                DrawTextA(dc_tr, "Blend:", -1, &rc_blend_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

                COLORREF bg_btn_blend = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
                HBRUSH br_btn_blend = CreateSolidBrush(bg_btn_blend);
                FillRect(dc_tr, &rc_blend_btn, br_btn_blend);
                DeleteObject(br_btn_blend);
                FrameRect(dc_tr, &rc_blend_btn, (HBRUSH)GetStockObject(BLACK_BRUSH));

                RECT rc_b_txt = { rc_blend_btn.left + 6, rc_blend_btn.top, rc_blend_btn.right - 18, rc_blend_btn.bottom };
                SelectObject(dc_tr, g_font_primary_bold);
                SetTextColor(dc_tr, th->text_accent_blue);
                char b_txt[64];
                snprintf(b_txt, sizeof(b_txt), "%02d: %s", cur_blend, b_name);
                DrawTextA(dc_tr, b_txt, -1, &rc_b_txt, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);

                RECT rc_b_arr = { rc_blend_btn.right - 18, rc_blend_btn.top, rc_blend_btn.right - 4, rc_blend_btn.bottom };
                draw_ui_chevron_triangle(dc_tr, rc_b_arr, CHEVRON_DOWN, th->text_secondary);

                /* Row 5: Interactive Opacity Slider (0%..100%) (Exclusive to <Sprite>) */
                if (clay.rc_opacity_slider.right > clay.rc_opacity_slider.left) {
                    RECT rc_op_lbl    = clay.rc_opacity_lbl;
                    RECT rc_op_slider = clay.rc_opacity_slider;
                    RECT rc_op_val    = clay.rc_opacity_val;
                    OffsetRect(&rc_op_lbl, 0, sy);
                    OffsetRect(&rc_op_slider, 0, sy);
                    OffsetRect(&rc_op_val, 0, sy);

                    SelectObject(dc_tr, g_font_primary_bold);
                    SetTextColor(dc_tr, th->text_primary);
                    DrawTextA(dc_tr, "Opacity:", -1, &rc_op_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

                    float cur_op = g_placing_sprite ? g_pending_sprite_opacity : g_sprites[sel_sp_idx].opacity;
                    if (cur_op < 0.0f) cur_op = 0.0f;
                    if (cur_op > 1.0f) cur_op = 1.0f;

                    int sx0 = rc_op_slider.left + 6;
                    int sx1 = rc_op_slider.right - 6;
                    if (sx1 < sx0 + 4) sx1 = sx0 + 4;
                    int scy = (rc_op_slider.top + rc_op_slider.bottom) / 2;
                    int thumb_x = sx0 + (int)roundf(cur_op * (float)(sx1 - sx0));

                    HPEN trk_bg = CreatePen(PS_SOLID, 3, is_dark ? RGB(50, 58, 75) : RGB(200, 208, 220));
                    HPEN old_sp = (HPEN)SelectObject(dc_tr, trk_bg);
                    MoveToEx(dc_tr, sx0, scy, NULL);
                    LineTo(dc_tr, sx1, scy);
                    SelectObject(dc_tr, old_sp);
                    DeleteObject(trk_bg);

                    if (thumb_x > sx0) {
                        HPEN trk_act = CreatePen(PS_SOLID, 3, th->text_accent_blue);
                        old_sp = (HPEN)SelectObject(dc_tr, trk_act);
                        MoveToEx(dc_tr, sx0, scy, NULL);
                        LineTo(dc_tr, thumb_x, scy);
                        SelectObject(dc_tr, old_sp);
                        DeleteObject(trk_act);
                    }

                    HBRUSH th_br = CreateSolidBrush(is_dark ? RGB(230, 238, 255) : th->text_accent_blue);
                    HPEN th_pen = CreatePen(PS_SOLID, 1, RGB(20, 25, 35));
                    old_sp = (HPEN)SelectObject(dc_tr, th_pen);
                    HBRUSH old_sb = (HBRUSH)SelectObject(dc_tr, th_br);
                    Ellipse(dc_tr, thumb_x - 5, scy - 5, thumb_x + 6, scy + 6);
                    SelectObject(dc_tr, old_sb);
                    SelectObject(dc_tr, old_sp);
                    DeleteObject(th_br);
                    DeleteObject(th_pen);

                    int op_pct = (int)roundf(cur_op * 100.0f);
                    RECT rc_op_edit = { rc_op_val.left, rc_op_val.top + 1, rc_op_val.right - 14, rc_op_val.bottom - 1 };
                    RECT rc_op_pct  = { rc_op_val.right - 13, rc_op_val.top, rc_op_val.right, rc_op_val.bottom };
                    if (g_edit_overlay_opacity) {
                        HBRUSH br_op_bg = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
                        FillRect(dc_tr, &rc_op_edit, br_op_bg);
                        DeleteObject(br_op_bg);
                        FrameRect(dc_tr, &rc_op_edit, (HBRUSH)GetStockObject(BLACK_BRUSH));

                        int oe_x = rc_tr.left + rc_op_edit.left;
                        int oe_y = rc_tr.top + rc_op_edit.top;
                        int oe_w = rc_op_edit.right - rc_op_edit.left;
                        int oe_h = rc_op_edit.bottom - rc_op_edit.top;
                        position_hud_edit_control(g_edit_overlay_opacity, true, oe_x, oe_y, oe_w, oe_h, rc_tr.top + clip_top, rc_tr.bottom);
                        if (oe_y >= rc_tr.top + clip_top && oe_y + oe_h <= rc_tr.bottom) {
                            if (!g_in_opacity_update && GetFocus() != g_edit_overlay_opacity) {
                                sync_overlay_opacity_edit_box(cur_op);
                            }
                        }
                    } else {
                        char obuf[16];
                        snprintf(obuf, sizeof(obuf), "%d", op_pct);
                        SelectObject(dc_tr, g_font_mono_bold);
                        SetTextColor(dc_tr, th->text_primary);
                        DrawTextA(dc_tr, obuf, -1, &rc_op_edit, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
                    }
                    SelectObject(dc_tr, g_font_mono_bold);
                    SetTextColor(dc_tr, th->text_primary);
                    DrawTextA(dc_tr, "%", -1, &rc_op_pct, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
                } else if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
                    ShowWindow(g_edit_overlay_opacity, SW_HIDE);
                }
            } else if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
                ShowWindow(g_edit_overlay_opacity, SW_HIDE);
            }
        } else if (has_sel_ba) {
            if (g_edit_prio && IsWindowVisible(g_edit_prio)) {
                ShowWindow(g_edit_prio, SW_HIDE);
            }
            if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
                ShowWindow(g_edit_overlay_opacity, SW_HIDE);
            }
            LevelBackgroundAlpha *ba = &g_bg_alphas[sel_ba_idx];
            int cur_vx = g_placing_bgalpha_vector ? g_bgalpha_pending_vx : ba->vx;
            int cur_vy = g_placing_bgalpha_vector ? g_bgalpha_pending_vy : ba->vy;

            RECT rc_vx_lbl = clay.rc_vx_lbl; OffsetRect(&rc_vx_lbl, 0, sy);
            RECT rc_vx_box = clay.rc_vx_box; OffsetRect(&rc_vx_box, 0, sy);
            RECT rc_vy_lbl = clay.rc_vy_lbl; OffsetRect(&rc_vy_lbl, 0, sy);
            RECT rc_vy_box = clay.rc_vy_box; OffsetRect(&rc_vy_box, 0, sy);

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Vx:", -1, &rc_vx_lbl, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

            HBRUSH br_vx = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            FillRect(dc_tr, &rc_vx_box, br_vx);
            DeleteObject(br_vx);
            FrameRect(dc_tr, &rc_vx_box, (HBRUSH)GetStockObject(BLACK_BRUSH));

            char str_vx[16];
            snprintf(str_vx, sizeof(str_vx), "%d", cur_vx);
            SelectObject(dc_tr, g_font_mono_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, str_vx, -1, &rc_vx_box, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Vy:", -1, &rc_vy_lbl, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

            HBRUSH br_vy = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
            FillRect(dc_tr, &rc_vy_box, br_vy);
            DeleteObject(br_vy);
            FrameRect(dc_tr, &rc_vy_box, (HBRUSH)GetStockObject(BLACK_BRUSH));

            char str_vy[16];
            snprintf(str_vy, sizeof(str_vy), "%d", cur_vy);
            SelectObject(dc_tr, g_font_mono_bold);
            SetTextColor(dc_tr, th->text_accent_blue);
            DrawTextA(dc_tr, str_vy, -1, &rc_vy_box, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        } else {
            if (g_edit_prio && IsWindowVisible(g_edit_prio)) {
                ShowWindow(g_edit_prio, SW_HIDE);
            }
            if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
                ShowWindow(g_edit_overlay_opacity, SW_HIDE);
            }
        }

        /* Variant Selector Row (Appears ONLY when an overlay target is clicked/placing, matching Blend style) */
        if (has_target && clay.rc_var_btn.right > clay.rc_var_btn.left) {
            const char *cur_when = "";
            if (g_placing_sprite) cur_when = g_pending_sprite_when;
            else if (g_placing_cutout) cur_when = g_pending_cutout_when;
            else if (g_placing_bgalpha) cur_when = g_pending_bgalpha_when;
            else if (has_sel_sp) cur_when = g_sprites[sel_sp_idx].when_expr;
            else if (has_sel_co) cur_when = g_cutouts[sel_co_idx].when_expr;
            else if (has_sel_ba) cur_when = g_bg_alphas[sel_ba_idx].when_expr;

            RECT rc_var_lbl = clay.rc_var_lbl;
            RECT rc_var_btn = clay.rc_var_btn;
            OffsetRect(&rc_var_lbl, 0, sy);
            OffsetRect(&rc_var_btn, 0, sy);

            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, th->text_primary);
            DrawTextA(dc_tr, "Var:", -1, &rc_var_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            COLORREF bg_btn_var = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
            HBRUSH br_btn_var = CreateSolidBrush(bg_btn_var);
            FillRect(dc_tr, &rc_var_btn, br_btn_var);
            DeleteObject(br_btn_var);
            FrameRect(dc_tr, &rc_var_btn, (HBRUSH)GetStockObject(BLACK_BRUSH));

            RECT rc_v_txt = { rc_var_btn.left + 6, rc_var_btn.top, rc_var_btn.right - 18, rc_var_btn.bottom };
            SelectObject(dc_tr, g_font_primary_bold);
            SetTextColor(dc_tr, (cur_when && cur_when[0]) ? th->text_accent_blue : th->text_secondary);
            DrawTextA(dc_tr, (cur_when && cur_when[0]) ? cur_when : "Always", -1, &rc_v_txt,
                      DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);

            RECT rc_v_arr = { rc_var_btn.right - 18, rc_var_btn.top, rc_var_btn.right - 4, rc_var_btn.bottom };
            draw_ui_chevron_triangle(dc_tr, rc_v_arr, CHEVRON_DOWN, th->text_secondary);
        }

        SelectClipRgn(dc_tr, NULL);
        DeleteObject(clip_tr);

        /* Draw Vertical Scrollbar if overflowing (menabrak bagian bawah) */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_overlay_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tr_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tr, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_ov_tools_thumb || g_is_dragging_ov_tools_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_ov_tools_thumb || g_is_dragging_ov_tools_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tr, th_br);
            RoundRect(dc_tr, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tr, old_th_b);
            SelectObject(dc_tr, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    BYTE alpha_tr = g_hud_overlay_collapsed ? 128 : 255;
    blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, dc_tr, alpha_tr);
}

/* =========================================================================
 * ELEMENT MODE: TOP-LEFT GUIDE HUD & TOP-RIGHT TOOLS HUD
 * ========================================================================= */

int get_element_guide_content_height(void) {
    if (g_hud_element_guide_collapsed) return 26;
    int num_lines = (int)(sizeof(g_element_guide_lines) / sizeof(g_element_guide_lines[0]));
    return calculate_text_guide_content_height(g_element_guide_lines, num_lines, GUIDE_HUD_EXPANDED_WIDTH);
}

int get_element_guide_hud_max_scroll(int work_h) {
    if (g_hud_element_guide_collapsed) return 0;
    int content_h = get_element_guide_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_element_guide_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_element_guide_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_element_guide_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_element_guide_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_left_element_guide_hud_rect(int work_h, RECT *rc) {
    int full_h = get_element_guide_content_height();
    ZupatherClayGuideLayout clay;
    zupather_clay_layout_guide(GUIDE_HUD_EXPANDED_WIDTH, full_h, work_h, g_hud_element_guide_collapsed, &clay);

    rc->left = 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + clay.panel_width;
    rc->bottom = rc->top + clay.panel_height;
}

void render_element_guide_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    (void)client_w;
    if (!g_mode_element || !g_has_canvas) return;

    int max_guide_s = get_element_guide_hud_max_scroll(work_h);
    if (g_hud_element_guide_scroll_y > max_guide_s) g_hud_element_guide_scroll_y = max_guide_s;
    if (g_hud_element_guide_scroll_y < 0) g_hud_element_guide_scroll_y = 0;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tl;
    get_top_left_element_guide_hud_rect(work_h, &rc_tl);
    int tl_w = rc_tl.right - rc_tl.left;
    int tl_h = rc_tl.bottom - rc_tl.top;

    BYTE alpha_tl = g_hud_element_guide_collapsed ? 128 : 255;
    HDC dc_tl = NULL;
    if (try_blit_guide_cache(mem_dc, &rc_tl, alpha_tl, 3, 0,
                             g_hud_element_guide_collapsed, g_hud_element_guide_scroll_y,
                             is_dark, (g_is_dragging_el_guide_thumb || g_is_dragging_el_guide_bg),
                             &dc_tl)) {
        return;
    }

    HBRUSH br_bg_tl = CreateSolidBrush(panel_bg);
    RECT rc_tl_local = { 0, 0, tl_w, tl_h };
    FillRect(dc_tl, &rc_tl_local, br_bg_tl);
    DeleteObject(br_bg_tl);

    HPEN pen_bdr_tl = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tl = (HPEN)SelectObject(dc_tl, pen_bdr_tl);
    SelectObject(dc_tl, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tl, 0, 0, tl_w, tl_h);
    SelectObject(dc_tl, old_pen_tl);
    DeleteObject(pen_bdr_tl);

    SetBkMode(dc_tl, TRANSPARENT);

    if (g_hud_element_guide_collapsed) {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_accent_blue);
        RECT rc_t = { 8, 0, 75, tl_h };
        DrawTextA(dc_tl, "[?] Guide", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { 76, 0, tl_w - 22, tl_h };
        DrawTextA(dc_tl, "[F1]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_chev = { tl_w - 20, 0, tl_w - 4, tl_h };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_title = { 8, 4, 180, 22 };
        DrawTextA(dc_tl, "Guide: Element Mode", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { tl_w - 120, 4, tl_w - 24, 22 };
        DrawTextA(dc_tl, "[F1 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_chev = { tl_w - 20, 4, tl_w - 4, 22 };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Separator line below title */
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tl, sep_pen);
        MoveToEx(dc_tl, 8, 24, NULL);
        LineTo(dc_tl, tl_w - 8, 24);
        SelectObject(dc_tl, old_sep);
        DeleteObject(sep_pen);

        /* Clip content area below separator */
        HRGN clip_tl = CreateRectRgn(1, 25, tl_w - 1, tl_h - 1);
        SelectClipRgn(dc_tl, clip_tl);

        int num_lines = (int)(sizeof(g_element_guide_lines) / sizeof(g_element_guide_lines[0]));
        render_text_guide_lines(dc_tl, g_element_guide_lines, num_lines, tl_w, tl_h, g_hud_element_guide_scroll_y, is_dark, th);

        SelectClipRgn(dc_tl, NULL);
        DeleteObject(clip_tl);

        /* Draw Vertical Scrollbar ONLY IF content overflows */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_element_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tl_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tl, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_el_guide_thumb || g_is_dragging_el_guide_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_el_guide_thumb || g_is_dragging_el_guide_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tl, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tl, th_br);
            RoundRect(dc_tl, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tl, old_th_b);
            SelectObject(dc_tl, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    blit_hud_surface(mem_dc, rc_tl.left, rc_tl.top, tl_w, tl_h, dc_tl, alpha_tl);
}

int get_element_tools_content_height(void) {
    if (g_hud_element_collapsed) return 26;
    return ELEMENT_HUD_TOOLS_TOP_Y + 56;
}

int get_element_tools_hud_max_scroll(int work_h) {
    if (g_hud_element_collapsed) return 0;
    int content_h = get_element_tools_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_element_tools_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_element_tools_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_element_tools_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 50) avail_h = 50;

    int track_y = 26;
    int track_h = avail_h - 32;
    if (track_h <= 15) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 20) thumb_h = 20;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_element_tools_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_right_element_hud_rect(int client_w, int work_h, RECT *rc) {
    int tr_w = g_hud_element_collapsed ? HUD_RIGHT_COLLAPSED_W : HUD_RIGHT_PANEL_W;
    int full_h = get_element_tools_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int tr_h = (full_h > max_avail_h) ? max_avail_h : full_h;

    rc->left = client_w - tr_w - 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + tr_w;
    rc->bottom = rc->top + tr_h;
}

void render_element_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    if (!g_mode_element || !g_has_canvas) return;

    if (g_edit_prio && IsWindowVisible(g_edit_prio)) {
        ShowWindow(g_edit_prio, SW_HIDE);
    }
    if (g_edit_overlay_opacity && IsWindowVisible(g_edit_overlay_opacity)) {
        ShowWindow(g_edit_overlay_opacity, SW_HIDE);
    }
    if (g_edit_clamp_dist && IsWindowVisible(g_edit_clamp_dist)) {
        ShowWindow(g_edit_clamp_dist, SW_HIDE);
    }
    hide_all_zr_diff_edits();

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tr;
    get_top_right_element_hud_rect(client_w, work_h, &rc_tr);
    int tr_w = rc_tr.right - rc_tr.left;
    int tr_h = rc_tr.bottom - rc_tr.top;

    HDC dc_tr = hud_acquire_tr_dc(mem_dc, tr_w, tr_h);
    if (!dc_tr) return;

    HBRUSH br_bg_tr = CreateSolidBrush(panel_bg);
    RECT rc_tr_local = { 0, 0, tr_w, tr_h };
    FillRect(dc_tr, &rc_tr_local, br_bg_tr);
    DeleteObject(br_bg_tr);

    HPEN pen_bdr_tr = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tr = (HPEN)SelectObject(dc_tr, pen_bdr_tr);
    SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tr, 0, 0, tr_w, tr_h);
    SelectObject(dc_tr, old_pen_tr);
    DeleteObject(pen_bdr_tr);

    SetBkMode(dc_tr, TRANSPARENT);

    int max_el_tools_s = get_element_tools_hud_max_scroll(work_h);
    if (g_hud_element_tools_scroll_y > max_el_tools_s) g_hud_element_tools_scroll_y = max_el_tools_s;
    if (g_hud_element_tools_scroll_y < 0) g_hud_element_tools_scroll_y = 0;

    if (g_hud_element_collapsed) {
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_t = { 8, 0, tr_w - 52, tr_h };
        DrawTextA(dc_tr, "[+] Element Tools", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 52, 0, tr_w - 22, tr_h };
        DrawTextA(dc_tr, "[F2]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_chev = { tr_w - 20, 0, tr_w - 4, tr_h };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        /* Header */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_title = { 8, 4, 130, 20 };
        DrawTextA(dc_tr, "Element Tools", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 110, 4, tr_w - 22, 20 };
        DrawTextA(dc_tr, "[F2 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_chev = { tr_w - 20, 4, tr_w - 4, 20 };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Clip content area below header */
        HRGN clip_tr = CreateRectRgn(1, 23, tr_w - 1, tr_h - 1);
        SelectClipRgn(dc_tr, clip_tr);

        int sy = -g_hud_element_tools_scroll_y;

        /* Dedicated Top Views Category */
        draw_hud_views_header(dc_tr, tr_w, ELEMENT_HUD_VIEWS_HDR_Y + sy, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, ELEMENT_HUD_VIEWS_HDR_Y + 18 + sy, g_show_frog, "Show Frog", "Ctrl+Shift+F", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, ELEMENT_HUD_VIEWS_HDR_Y + 38 + sy, g_show_coin, "Show Coin", "Ctrl+Shift+T", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, ELEMENT_HUD_VIEWS_HDR_Y + 58 + sy, g_animate_media, "Animate WebP & Spritesheet", "Ctrl+Shift+A", is_dark, th);
        draw_hud_section_sep(dc_tr, tr_w, ELEMENT_HUD_VIEWS_SEP_Y + sy, is_dark);

        int top_y = ELEMENT_HUD_TOOLS_TOP_Y;
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;

        /* Row 1: Left: [+ Frog], Right: [+ Coin] */
        RECT rc_btn_fr = { 8, top_y + sy, mid_l, top_y + 22 + sy };
        RECT rc_btn_cn = { mid_r, top_y + sy, tr_w - 8, top_y + 22 + sy };

        COLORREF bg_col_fr = g_placing_frog ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        HBRUSH br_btn_fr = CreateSolidBrush(bg_col_fr);
        FillRect(dc_tr, &rc_btn_fr, br_btn_fr);
        DeleteObject(br_btn_fr);
        FrameRect(dc_tr, &rc_btn_fr, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, g_placing_frog ? RGB(255, 255, 255) : th->text_accent_blue);
        DrawTextA(dc_tr, "* Frog", -1, &rc_btn_fr, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        COLORREF bg_col_cn = g_placing_coin ? th->text_accent_blue : (is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236));
        HBRUSH br_btn_cn = CreateSolidBrush(bg_col_cn);
        FillRect(dc_tr, &rc_btn_cn, br_btn_cn);
        DeleteObject(br_btn_cn);
        FrameRect(dc_tr, &rc_btn_cn, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc_tr, g_placing_coin ? RGB(255, 255, 255) : th->text_accent_blue);
        DrawTextA(dc_tr, "+ Coin", -1, &rc_btn_cn, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Row 2: Status badges: Frog placed position & Coin count */
        RECT rc_stat_fr = { 8, top_y + 26 + sy, mid_l, top_y + 48 + sy };
        RECT rc_stat_cn = { mid_r, top_y + 26 + sy, tr_w - 8, top_y + 48 + sy };

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);

        char fr_txt[32];
        if (g_has_frog) {
            int _efx = g_frog_gx, _efy = g_frog_gy; zupather_get_effective_frog(&_efx, &_efy);
            snprintf(fr_txt, sizeof(fr_txt), "Frog: %d,%d", _efx, _efy);
        } else {
            snprintf(fr_txt, sizeof(fr_txt), "Frog: Not Set");
        }
        DrawTextA(dc_tr, fr_txt, -1, &rc_stat_fr, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        char cn_txt[32];
        snprintf(cn_txt, sizeof(cn_txt), "Coins: %d", g_treasure_point_count);
        DrawTextA(dc_tr, cn_txt, -1, &rc_stat_cn, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        SelectClipRgn(dc_tr, NULL);
        DeleteObject(clip_tr);

        /* Draw Vertical Scrollbar if overflowing (menabrak bagian bawah) */
        int track_y, track_h, thumb_y, thumb_h;
        if (get_element_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tr_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tr, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_el_tools_thumb || g_is_dragging_el_tools_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_el_tools_thumb || g_is_dragging_el_tools_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tr, th_br);
            RoundRect(dc_tr, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tr, old_th_b);
            SelectObject(dc_tr, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    BYTE alpha_tr = g_hud_element_collapsed ? 128 : 255;
    blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, dc_tr, alpha_tr);
}

/* ========================================================================= */
/* Canvas Mode HUD: Guide Panel (Top-Left) & Tools Panel (Top-Right)         */
/* ========================================================================= */

int get_canvas_guide_content_height(void) {
    if (g_hud_canvas_guide_collapsed) return 26;
    int num_lines = (int)(sizeof(g_canvas_guide_lines) / sizeof(g_canvas_guide_lines[0]));
    return calculate_text_guide_content_height(g_canvas_guide_lines, num_lines, GUIDE_HUD_EXPANDED_WIDTH);
}

int get_canvas_guide_hud_max_scroll(int work_h) {
    if (g_hud_canvas_guide_collapsed) return 0;
    int content_h = get_canvas_guide_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_canvas_guide_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_canvas_guide_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_canvas_guide_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_canvas_guide_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_left_canvas_guide_hud_rect(int work_h, RECT *rc) {
    int full_h = get_canvas_guide_content_height();
    ZupatherClayGuideLayout clay;
    zupather_clay_layout_guide(GUIDE_HUD_EXPANDED_WIDTH, full_h, work_h, g_hud_canvas_guide_collapsed, &clay);

    rc->left = 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + clay.panel_width;
    rc->bottom = rc->top + clay.panel_height;
}

void render_canvas_guide_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    (void)client_w;
    if (!g_mode_canvas || !g_has_canvas) return;

    int max_s = get_canvas_guide_hud_max_scroll(work_h);
    if (g_hud_canvas_guide_scroll_y > max_s) g_hud_canvas_guide_scroll_y = max_s;
    if (g_hud_canvas_guide_scroll_y < 0) g_hud_canvas_guide_scroll_y = 0;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tl;
    get_top_left_canvas_guide_hud_rect(work_h, &rc_tl);
    int tl_w = rc_tl.right - rc_tl.left;
    int tl_h = rc_tl.bottom - rc_tl.top;

    BYTE alpha_tl = g_hud_canvas_guide_collapsed ? 128 : 255;
    HDC dc_tl = NULL;
    if (try_blit_guide_cache(mem_dc, &rc_tl, alpha_tl, 4, 0,
                             g_hud_canvas_guide_collapsed, g_hud_canvas_guide_scroll_y,
                             is_dark, (g_is_dragging_cv_guide_thumb || g_is_dragging_cv_guide_bg),
                             &dc_tl)) {
        return;
    }

    HBRUSH br_bg_tl = CreateSolidBrush(panel_bg);
    RECT rc_tl_local = { 0, 0, tl_w, tl_h };
    FillRect(dc_tl, &rc_tl_local, br_bg_tl);
    DeleteObject(br_bg_tl);

    HPEN pen_bdr_tl = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tl = (HPEN)SelectObject(dc_tl, pen_bdr_tl);
    SelectObject(dc_tl, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tl, 0, 0, tl_w, tl_h);
    SelectObject(dc_tl, old_pen_tl);
    DeleteObject(pen_bdr_tl);

    SetBkMode(dc_tl, TRANSPARENT);

    if (g_hud_canvas_guide_collapsed) {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_accent_blue);
        RECT rc_t = { 8, 0, 75, tl_h };
        DrawTextA(dc_tl, "[?] Guide", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { 76, 0, tl_w - 22, tl_h };
        DrawTextA(dc_tl, "[F1]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_chev = { tl_w - 20, 0, tl_w - 4, tl_h };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_title = { 8, 4, 180, 22 };
        DrawTextA(dc_tl, "Guide: Canvas Mode", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { tl_w - 120, 4, tl_w - 24, 22 };
        DrawTextA(dc_tl, "[F1 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_chev = { tl_w - 20, 4, tl_w - 4, 22 };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Separator line below title */
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tl, sep_pen);
        MoveToEx(dc_tl, 8, 24, NULL);
        LineTo(dc_tl, tl_w - 8, 24);
        SelectObject(dc_tl, old_sep);
        DeleteObject(sep_pen);

        HRGN clip_tl = CreateRectRgn(1, 25, tl_w - 1, tl_h - 1);
        SelectClipRgn(dc_tl, clip_tl);

        int num_lines = (int)(sizeof(g_canvas_guide_lines) / sizeof(g_canvas_guide_lines[0]));
        render_text_guide_lines(dc_tl, g_canvas_guide_lines, num_lines, tl_w, tl_h, g_hud_canvas_guide_scroll_y, is_dark, th);

        SelectClipRgn(dc_tl, NULL);
        DeleteObject(clip_tl);

        int track_y, track_h, thumb_y, thumb_h;
        if (get_canvas_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tl_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tl, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_cv_guide_thumb || g_is_dragging_cv_guide_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_cv_guide_thumb || g_is_dragging_cv_guide_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tl, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tl, th_br);
            RoundRect(dc_tl, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tl, old_th_b);
            SelectObject(dc_tl, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    blit_hud_surface(mem_dc, rc_tl.left, rc_tl.top, tl_w, tl_h, dc_tl, alpha_tl);
}

int get_canvas_tools_content_height(void) {
    if (g_hud_canvas_collapsed) return 26;
    return 490 + (CANVAS_HUD_TOOLS_TOP_Y - 26); /* Accommodates Views + Affect Transform section */
}

int get_canvas_tools_hud_max_scroll(int work_h) {
    if (g_hud_canvas_collapsed) return 0;
    int content_h = get_canvas_tools_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_canvas_tools_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_canvas_tools_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_canvas_tools_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_canvas_tools_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_right_canvas_hud_rect(int client_w, int work_h, RECT *rc) {
    int tr_w = g_hud_canvas_collapsed ? HUD_RIGHT_COLLAPSED_W : HUD_RIGHT_PANEL_W;
    int full_h = get_canvas_tools_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int tr_h = (full_h > max_avail_h) ? max_avail_h : full_h;

    rc->left = client_w - tr_w - 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + tr_w;
    rc->bottom = rc->top + tr_h;
}

void render_canvas_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    RECT rc_tr;
    get_top_right_canvas_hud_rect(client_w, work_h, &rc_tr);
    int tr_w = rc_tr.right - rc_tr.left;
    int tr_h = rc_tr.bottom - rc_tr.top;

    HDC dc_tr = hud_acquire_tr_dc(mem_dc, tr_w, tr_h);
    if (!dc_tr) return;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    HBRUSH br_bg_tr = CreateSolidBrush(panel_bg);
    RECT rc_tr_local = { 0, 0, tr_w, tr_h };
    FillRect(dc_tr, &rc_tr_local, br_bg_tr);
    DeleteObject(br_bg_tr);

    HPEN pen_bdr_tr = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tr = (HPEN)SelectObject(dc_tr, pen_bdr_tr);
    SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tr, 0, 0, tr_w, tr_h);
    SelectObject(dc_tr, old_pen_tr);
    DeleteObject(pen_bdr_tr);

    SetBkMode(dc_tr, TRANSPARENT);

    if (g_hud_canvas_collapsed) {
        if (g_edit_cv_w) ShowWindow(g_edit_cv_w, SW_HIDE);
        if (g_edit_cv_h) ShowWindow(g_edit_cv_h, SW_HIDE);

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_t = { 8, 0, tr_w - 52, tr_h };
        DrawTextA(dc_tr, "[+] Canvas Tools", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 52, 0, tr_w - 22, tr_h };
        DrawTextA(dc_tr, "[F2]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_chev = { tr_w - 20, 0, tr_w - 4, tr_h };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_title = { 8, 4, 130, 20 };
        DrawTextA(dc_tr, "Canvas Tools", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 110, 4, tr_w - 22, 20 };
        DrawTextA(dc_tr, "[F2 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_chev = { tr_w - 20, 4, tr_w - 4, 20 };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_UP, th->text_secondary);

        HRGN clip_tr = CreateRectRgn(1, 23, tr_w - 1, tr_h - 1);
        SelectClipRgn(dc_tr, clip_tr);

        int max_s = get_canvas_tools_hud_max_scroll(work_h);
        if (g_hud_canvas_tools_scroll_y > max_s) g_hud_canvas_tools_scroll_y = max_s;
        if (g_hud_canvas_tools_scroll_y < 0) g_hud_canvas_tools_scroll_y = 0;

        int sy = -g_hud_canvas_tools_scroll_y;

        /* Dedicated Top Views Category */
        draw_hud_views_header(dc_tr, tr_w, CANVAS_HUD_VIEWS_HDR_Y + sy, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CANVAS_HUD_VIEWS_HDR_Y + 18 + sy, g_show_grid, "Show Grid", "Ctrl+G", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, CANVAS_HUD_VIEWS_HDR_Y + 38 + sy, g_animate_media, "Animate WebP & Spritesheet", "Ctrl+Shift+A", is_dark, th);
        draw_hud_section_sep(dc_tr, tr_w, CANVAS_HUD_VIEWS_SEP_Y + sy, is_dark);

        int cv_off = CANVAS_HUD_TOOLS_TOP_Y - 26;
        int csy = sy + cv_off;
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;

        /* Row 1: Section "Canvas Size" */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_sz = { 8, 26 + csy, tr_w - 8, 44 + csy };
        DrawTextA(dc_tr, "Canvas Size (W x H):", -1, &rc_lbl_sz, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        /* Size Input Boxes & Set Button */
        int set_x0 = tr_w - 82;
        int box_w = (set_x0 - 8 - 6 - 16) / 2;
        RECT rc_w_box = { 8, 46 + csy, 8 + box_w, 70 + csy };
        RECT rc_x_lbl = { 8 + box_w, 46 + csy, 8 + box_w + 16, 70 + csy };
        RECT rc_h_box = { 8 + box_w + 16, 46 + csy, 8 + box_w * 2 + 16, 70 + csy };
        RECT rc_btn_set = { set_x0, 46 + csy, tr_w - 8, 70 + csy };

        HBRUSH br_input = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
        FillRect(dc_tr, &rc_w_box, br_input);
        FillRect(dc_tr, &rc_h_box, br_input);
        DeleteObject(br_input);
        HBRUSH br_border = CreateSolidBrush(is_dark ? RGB(65, 75, 90) : RGB(180, 188, 200));
        FrameRect(dc_tr, &rc_w_box, br_border);
        FrameRect(dc_tr, &rc_h_box, br_border);
        DeleteObject(br_border);

        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, th->text_secondary);
        DrawTextA(dc_tr, "x", -1, &rc_x_lbl, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Set Button */
        COLORREF bg_set = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
        HBRUSH br_set = CreateSolidBrush(bg_set);
        FillRect(dc_tr, &rc_btn_set, br_set);
        DeleteObject(br_set);
        FrameRect(dc_tr, &rc_btn_set, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        DrawTextA(dc_tr, "Set", -1, &rc_btn_set, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Position Edit Controls for W and H */
        if (g_edit_cv_w && g_edit_cv_h) {
            int edit_w_x = rc_tr.left + rc_w_box.left;
            int edit_w_y = rc_tr.top + 46 + csy;
            int edit_w_w = rc_w_box.right - rc_w_box.left;
            int edit_w_h = 24;

            int edit_h_x = rc_tr.left + rc_h_box.left;
            int edit_h_y = rc_tr.top + 46 + csy;
            int edit_h_w = rc_h_box.right - rc_h_box.left;
            int edit_h_h = 24;

            position_hud_edit_control(g_edit_cv_w, true, edit_w_x, edit_w_y, edit_w_w, edit_w_h, rc_tr.top + 23, rc_tr.bottom);
            position_hud_edit_control(g_edit_cv_h, true, edit_h_x, edit_h_y, edit_h_w, edit_h_h, rc_tr.top + 23, rc_tr.bottom);
            if (edit_w_y >= rc_tr.top + 23 && edit_w_y + edit_w_h <= rc_tr.bottom) {
                if (GetFocus() != g_edit_cv_w) {
                    char cur_w[16] = {0};
                    GetWindowTextA(g_edit_cv_w, cur_w, sizeof(cur_w));
                    char exp_w[16];
                    snprintf(exp_w, sizeof(exp_w), "%d", g_canvas_w);
                    if (strcmp(cur_w, exp_w) != 0) {
                        g_in_canvas_edit_sync = true;
                        SetWindowTextA(g_edit_cv_w, exp_w);
                        g_in_canvas_edit_sync = false;
                    }
                }
                if (GetFocus() != g_edit_cv_h) {
                    char cur_h[16] = {0};
                    GetWindowTextA(g_edit_cv_h, cur_h, sizeof(cur_h));
                    char exp_h[16];
                    snprintf(exp_h, sizeof(exp_h), "%d", g_canvas_h);
                    if (strcmp(cur_h, exp_h) != 0) {
                        g_in_canvas_edit_sync = true;
                        SetWindowTextA(g_edit_cv_h, exp_h);
                        g_in_canvas_edit_sync = false;
                    }
                }
            }
        }

        /* Row 2: Presets (4 Pills) */
        RECT rc_pr_640  = { 8, 76 + csy, mid_l, 98 + csy };
        RECT rc_pr_800  = { mid_r, 76 + csy, tr_w - 8, 98 + csy };
        RECT rc_pr_1200 = { 8, 102 + csy, mid_l, 124 + csy };
        RECT rc_pr_1280 = { mid_r, 102 + csy, tr_w - 8, 124 + csy };

        RECT preset_rcs[4] = { rc_pr_640, rc_pr_800, rc_pr_1200, rc_pr_1280 };
        const char *preset_labels[4] = { "640 x 480", "800 x 600", "1200 x 675", "1280 x 720" };
        bool preset_active[4] = {
            (g_canvas_w == 640 && g_canvas_h == 480),
            (g_canvas_w == 800 && g_canvas_h == 600),
            (g_canvas_w == 1200 && g_canvas_h == 675),
            (g_canvas_w == 1280 && g_canvas_h == 720)
        };

        for (int p = 0; p < 4; ++p) {
            COLORREF bg_p = preset_active[p] ? th->text_accent_blue : (is_dark ? RGB(34, 39, 50) : RGB(225, 230, 240));
            HBRUSH br_p = CreateSolidBrush(bg_p);
            FillRect(dc_tr, &preset_rcs[p], br_p);
            DeleteObject(br_p);
            FrameRect(dc_tr, &preset_rcs[p], (HBRUSH)GetStockObject(BLACK_BRUSH));
            SelectObject(dc_tr, preset_active[p] ? g_font_primary_bold : g_font_primary_regular);
            SetTextColor(dc_tr, preset_active[p] ? RGB(255, 255, 255) : th->text_secondary);
            DrawTextA(dc_tr, preset_labels[p], -1, &preset_rcs[p], DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }

        /* Row 3: Section "Background Image" */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_bg = { 8, 130 + csy, tr_w - 8, 148 + csy };
        DrawTextA(dc_tr, "Background Image:", -1, &rc_lbl_bg, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_btn_bg_add = { 8, 150 + csy, mid_l, 172 + csy };
        RECT rc_btn_bg_rem = { mid_r, 150 + csy, tr_w - 8, 172 + csy };

        COLORREF bg_col_bga = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
        HBRUSH br_btn_bga = CreateSolidBrush(bg_col_bga);
        FillRect(dc_tr, &rc_btn_bg_add, br_btn_bga);
        DeleteObject(br_btn_bga);
        FrameRect(dc_tr, &rc_btn_bg_add, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc_tr, th->text_accent_blue);
        if (g_has_bg_image) {
            DrawTextA(dc_tr, "* Background", -1, &rc_btn_bg_add, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        } else {
            DrawTextA(dc_tr, "+ Background", -1, &rc_btn_bg_add, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }

        COLORREF bg_col_bgr = is_dark ? RGB(36, 42, 56) : RGB(220, 226, 236);
        HBRUSH br_btn_bgr = CreateSolidBrush(bg_col_bgr);
        FillRect(dc_tr, &rc_btn_bg_rem, br_btn_bgr);
        DeleteObject(br_btn_bgr);
        FrameRect(dc_tr, &rc_btn_bg_rem, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc_tr, g_has_bg_image ? (is_dark ? RGB(255, 110, 110) : RGB(210, 40, 40)) : th->text_secondary);
        DrawTextA(dc_tr, "- Background", -1, &rc_btn_bg_rem, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Row 4: Section "Image Fit Mode" */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_fit = { 8, 178 + csy, tr_w - 8, 196 + csy };
        DrawTextA(dc_tr, "Image Fit Behavior:", -1, &rc_lbl_fit, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_fit_orig = { 8, 198 + csy, mid_l, 220 + csy };
        RECT rc_fit_fit  = { mid_r, 198 + csy, tr_w - 8, 220 + csy };
        RECT rc_fit_fill = { 8, 224 + csy, mid_l, 246 + csy };
        RECT rc_fit_str  = { mid_r, 224 + csy, tr_w - 8, 246 + csy };

        RECT fit_rcs[4] = { rc_fit_orig, rc_fit_fit, rc_fit_fill, rc_fit_str };
        const char *fit_labels[4] = { "Original", "Fit (Letterbox)", "Fill (Cover)", "Stretch" };
        CanvasFitMode fit_modes[4] = { CANVAS_FIT_ORIGINAL, CANVAS_FIT_FIT, CANVAS_FIT_FILL, CANVAS_FIT_STRETCH };

        for (int f = 0; f < 4; ++f) {
            bool is_act = (g_canvas_fit_mode == fit_modes[f]);
            COLORREF bg_f = is_act ? th->text_accent_blue : (is_dark ? RGB(34, 39, 50) : RGB(225, 230, 240));
            HBRUSH br_f = CreateSolidBrush(bg_f);
            FillRect(dc_tr, &fit_rcs[f], br_f);
            DeleteObject(br_f);
            FrameRect(dc_tr, &fit_rcs[f], (HBRUSH)GetStockObject(BLACK_BRUSH));
            SelectObject(dc_tr, is_act ? g_font_primary_bold : g_font_primary_regular);
            SetTextColor(dc_tr, is_act ? RGB(255, 255, 255) : th->text_primary);
            DrawTextA(dc_tr, fit_labels[f], -1, &fit_rcs[f], DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }

        /* Row 5: Section "Image Alignment (3x3)" */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_ali = { 8, 252 + csy, tr_w - 8, 270 + csy };
        DrawTextA(dc_tr, "Image Alignment (Anchor):", -1, &rc_lbl_ali, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        const char *align_labels[9] = { "TL", "TC", "TR", "ML", "Center", "MR", "BL", "BC", "BR" };
        CanvasAlignment align_vals[9] = {
            CANVAS_ALIGN_TOP_LEFT,    CANVAS_ALIGN_TOP_CENTER,    CANVAS_ALIGN_TOP_RIGHT,
            CANVAS_ALIGN_MID_LEFT,    CANVAS_ALIGN_CENTER,        CANVAS_ALIGN_MID_RIGHT,
            CANVAS_ALIGN_BOTTOM_LEFT, CANVAS_ALIGN_BOTTOM_CENTER, CANVAS_ALIGN_BOTTOM_RIGHT
        };

        int a_gap = 6;
        int a_start_x = 8;
        int a_btn_w = (tr_w - 16 - a_gap * 2) / 3;
        int a_btn_h = 24;
        int a_start_y = 274 + csy;

        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                int idx = row * 3 + col;
                int ax = a_start_x + col * (a_btn_w + a_gap);
                int x_r = (col == 2) ? (tr_w - 8) : (ax + a_btn_w);
                int ay = a_start_y + row * (a_btn_h + 4);
                RECT rc_a = { ax, ay, x_r, ay + a_btn_h };

                bool is_act = (g_canvas_alignment == align_vals[idx]);
                COLORREF bg_a = is_act ? th->text_accent_blue : (is_dark ? RGB(34, 39, 50) : RGB(225, 230, 240));
                HBRUSH br_a = CreateSolidBrush(bg_a);
                FillRect(dc_tr, &rc_a, br_a);
                DeleteObject(br_a);
                FrameRect(dc_tr, &rc_a, (HBRUSH)GetStockObject(BLACK_BRUSH));

                SelectObject(dc_tr, is_act ? g_font_primary_bold : g_font_primary_regular);
                SetTextColor(dc_tr, is_act ? RGB(255, 255, 255) : th->text_primary);
                DrawTextA(dc_tr, align_labels[idx], -1, &rc_a, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            }
        }

        /* Current Alignment Summary badge */
        const char *cur_align_name = "Top-Left (Default)";
        switch (g_canvas_alignment) {
            case CANVAS_ALIGN_TOP_LEFT:      cur_align_name = "Top-Left (Default)"; break;
            case CANVAS_ALIGN_TOP_CENTER:    cur_align_name = "Top-Center"; break;
            case CANVAS_ALIGN_TOP_RIGHT:     cur_align_name = "Top-Right"; break;
            case CANVAS_ALIGN_MID_LEFT:      cur_align_name = "Middle-Left"; break;
            case CANVAS_ALIGN_CENTER:        cur_align_name = "Center / Middle"; break;
            case CANVAS_ALIGN_MID_RIGHT:     cur_align_name = "Middle-Right"; break;
            case CANVAS_ALIGN_BOTTOM_LEFT:   cur_align_name = "Bottom-Left"; break;
            case CANVAS_ALIGN_BOTTOM_CENTER: cur_align_name = "Bottom-Center"; break;
            case CANVAS_ALIGN_BOTTOM_RIGHT:  cur_align_name = "Bottom-Right"; break;
        }

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_cur_ali = { 8, 360 + csy, tr_w - 8, 378 + csy };
        char ali_txt[64];
        snprintf(ali_txt, sizeof(ali_txt), "Anchor: %s", cur_align_name);
        DrawTextA(dc_tr, ali_txt, -1, &rc_cur_ali, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Row 6: Section "Affect Transform" */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_aff = { 8, 384 + csy, tr_w - 8, 402 + csy };
        DrawTextA(dc_tr, "Affect Transform:", -1, &rc_lbl_aff, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        struct {
            const char *label;
            bool active;
            int y_top;
            int y_bottom;
        } aff_items[3] = {
            { "Include Element (Frog & Coin)", g_cv_affect_element, 406 + csy, 428 + csy },
            { "Include Curve (Paths & Attrs)", g_cv_affect_curve,   432 + csy, 454 + csy },
            { "Include Overlay (Cutout/Sprite)", g_cv_affect_overlay, 458 + csy, 480 + csy }
        };

        for (int i = 0; i < 3; ++i) {
            RECT rc_row = { 8, aff_items[i].y_top, tr_w - 8, aff_items[i].y_bottom };
            bool is_act = aff_items[i].active;

            COLORREF bg_row = is_act ? (is_dark ? RGB(30, 42, 60) : RGB(225, 235, 250))
                                     : (is_dark ? RGB(32, 36, 46) : RGB(236, 240, 246));
            COLORREF border_row = is_act ? th->text_accent_blue : th->btn_border;

            HBRUSH br_row = CreateSolidBrush(bg_row);
            HPEN pen_row = CreatePen(PS_SOLID, 1, border_row);
            HPEN old_p_r = (HPEN)SelectObject(dc_tr, pen_row);
            HBRUSH old_b_r = (HBRUSH)SelectObject(dc_tr, br_row);
            RoundRect(dc_tr, rc_row.left, rc_row.top, rc_row.right, rc_row.bottom, 4, 4);
            SelectObject(dc_tr, old_b_r);
            SelectObject(dc_tr, old_p_r);
            DeleteObject(br_row);
            DeleteObject(pen_row);

            /* Checkbox box (14x14) */
            int cb_x = rc_row.left + 6;
            int cb_y = rc_row.top + 4;
            RECT rc_cb = { cb_x, cb_y, cb_x + 14, cb_y + 14 };

            COLORREF cb_bg = is_act ? th->text_accent_blue : (is_dark ? RGB(20, 24, 32) : RGB(255, 255, 255));
            HBRUSH br_cb = CreateSolidBrush(cb_bg);
            FillRect(dc_tr, &rc_cb, br_cb);
            DeleteObject(br_cb);
            FrameRect(dc_tr, &rc_cb, (HBRUSH)GetStockObject(BLACK_BRUSH));

            if (is_act) {
                HPEN chk_p = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                HPEN old_chk_p = (HPEN)SelectObject(dc_tr, chk_p);
                MoveToEx(dc_tr, rc_cb.left + 3, rc_cb.top + 7, NULL);
                LineTo(dc_tr, rc_cb.left + 6, rc_cb.top + 11);
                LineTo(dc_tr, rc_cb.left + 11, rc_cb.top + 4);
                SelectObject(dc_tr, old_chk_p);
                DeleteObject(chk_p);
            }

            /* Label */
            SelectObject(dc_tr, is_act ? g_font_primary_bold : g_font_primary_regular);
            SetTextColor(dc_tr, is_act ? (is_dark ? RGB(220, 235, 255) : RGB(20, 50, 110)) : th->text_secondary);
            RECT rc_txt = { cb_x + 20, rc_row.top, rc_row.right - 4, rc_row.bottom };
            DrawTextA(dc_tr, aff_items[i].label, -1, &rc_txt, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        }

        SelectClipRgn(dc_tr, NULL);
        DeleteObject(clip_tr);

        int track_y, track_h, thumb_y, thumb_h;
        if (get_canvas_tools_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tr_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tr, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_cv_tools_thumb || g_is_dragging_cv_tools_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_cv_tools_thumb || g_is_dragging_cv_tools_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tr, th_br);
            RoundRect(dc_tr, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tr, old_th_b);
            SelectObject(dc_tr, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    BYTE alpha_tr = g_hud_canvas_collapsed ? 128 : 255;
    blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, dc_tr, alpha_tr);
}

/* ========================================================================= */
/* PREVIEW MODE FLOATING HUDS (Guide HUD & Canvas Info HUD)                  */
/* ========================================================================= */

int get_preview_guide_content_height(void) {
    if (g_hud_preview_guide_collapsed) return 26;
    int num_lines = (int)(sizeof(g_preview_guide_lines) / sizeof(g_preview_guide_lines[0]));
    return calculate_text_guide_content_height(g_preview_guide_lines, num_lines, GUIDE_HUD_EXPANDED_WIDTH);
}

int get_preview_guide_hud_max_scroll(int work_h) {
    if (g_hud_preview_guide_collapsed) return 0;
    int content_h = get_preview_guide_content_height();
    int max_avail_h = (work_h > 26) ? (work_h - 16) : 26;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_preview_guide_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_preview_guide_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_preview_guide_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 60) avail_h = 60;

    int track_y = 28;
    int track_h = avail_h - 34;
    if (track_h <= 20) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 25) thumb_h = 25;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_preview_guide_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_left_preview_guide_hud_rect(int work_h, RECT *rc) {
    int full_h = get_preview_guide_content_height();
    ZupatherClayGuideLayout clay;
    zupather_clay_layout_guide(GUIDE_HUD_EXPANDED_WIDTH, full_h, work_h, g_hud_preview_guide_collapsed, &clay);

    rc->left = 12;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->right = rc->left + clay.panel_width;
    rc->bottom = rc->top + clay.panel_height;
}

void render_preview_guide_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    (void)client_w;

    int max_s = get_preview_guide_hud_max_scroll(work_h);
    if (g_hud_preview_guide_scroll_y > max_s) g_hud_preview_guide_scroll_y = max_s;
    if (g_hud_preview_guide_scroll_y < 0) g_hud_preview_guide_scroll_y = 0;

    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tl;
    get_top_left_preview_guide_hud_rect(work_h, &rc_tl);
    int tl_w = rc_tl.right - rc_tl.left;
    int tl_h = rc_tl.bottom - rc_tl.top;

    BYTE alpha_tl = g_hud_preview_guide_collapsed ? 128 : 255;
    HDC dc_tl = NULL;
    if (try_blit_guide_cache(mem_dc, &rc_tl, alpha_tl, 5, 0,
                             g_hud_preview_guide_collapsed, g_hud_preview_guide_scroll_y,
                             is_dark, (g_is_dragging_prev_guide_thumb || g_is_dragging_prev_guide_bg),
                             &dc_tl)) {
        return;
    }

    HBRUSH br_bg_tl = CreateSolidBrush(panel_bg);
    RECT rc_tl_local = { 0, 0, tl_w, tl_h };
    FillRect(dc_tl, &rc_tl_local, br_bg_tl);
    DeleteObject(br_bg_tl);

    HPEN pen_bdr_tl = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tl = (HPEN)SelectObject(dc_tl, pen_bdr_tl);
    SelectObject(dc_tl, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tl, 0, 0, tl_w, tl_h);
    SelectObject(dc_tl, old_pen_tl);
    DeleteObject(pen_bdr_tl);

    SetBkMode(dc_tl, TRANSPARENT);

    if (g_hud_preview_guide_collapsed) {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_accent_blue);
        RECT rc_t = { 8, 0, 75, tl_h };
        DrawTextA(dc_tl, "[?] Guide", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { 76, 0, tl_w - 22, tl_h };
        DrawTextA(dc_tl, "[F1]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_chev = { tl_w - 20, 0, tl_w - 4, tl_h };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tl, g_font_primary_bold);
        SetTextColor(dc_tl, th->text_primary);
        RECT rc_title = { 8, 4, 180, 22 };
        DrawTextA(dc_tl, "Guide: ZuPather Workflow", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tl, g_font_mono_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_hint = { tl_w - 120, 4, tl_w - 24, 22 };
        DrawTextA(dc_tl, "[F1 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tl, g_font_primary_regular);
        SetTextColor(dc_tl, th->text_secondary);
        RECT rc_chev = { tl_w - 20, 4, tl_w - 4, 22 };
        draw_ui_chevron_triangle(dc_tl, rc_chev, CHEVRON_UP, th->text_secondary);

        /* Separator line below title */
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tl, sep_pen);
        MoveToEx(dc_tl, 8, 24, NULL);
        LineTo(dc_tl, tl_w - 8, 24);
        SelectObject(dc_tl, old_sep);
        DeleteObject(sep_pen);

        HRGN clip_tl = CreateRectRgn(1, 25, tl_w - 1, tl_h - 1);
        SelectClipRgn(dc_tl, clip_tl);

        int num_lines = (int)(sizeof(g_preview_guide_lines) / sizeof(g_preview_guide_lines[0]));
        render_text_guide_lines(dc_tl, g_preview_guide_lines, num_lines, tl_w, tl_h, g_hud_preview_guide_scroll_y, is_dark, th);

        SelectClipRgn(dc_tl, NULL);
        DeleteObject(clip_tl);

        int track_y, track_h, thumb_y, thumb_h;
        if (get_preview_guide_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tl_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tl, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_prev_guide_thumb || g_is_dragging_prev_guide_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_prev_guide_thumb || g_is_dragging_prev_guide_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tl, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tl, th_br);
            RoundRect(dc_tl, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tl, old_th_b);
            SelectObject(dc_tl, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    blit_hud_surface(mem_dc, rc_tl.left, rc_tl.top, tl_w, tl_h, dc_tl, alpha_tl);
}

#define PREVIEW_HUD_SPEED_OFFSET 28
#define PREVIEW_SPD_MAX          100.0f

/* Map Attribute HUD (Preview Mode) Geometry & Layout Calculation */
int get_preview_hud_title_box_y(void) {
    const char *loc = g_canvas_folder[0] ? g_canvas_folder : "Unsaved / In-Memory";
    HFONT fnt = g_font_primary_regular ? g_font_primary_regular : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    static char  s_cached_loc[MAX_PATH] = {0};
    static HFONT s_cached_font = NULL;
    static int   s_cached_loc_h = 18;
    static bool  s_has_cache = false;

    if (!s_has_cache || s_cached_font != fnt || strcmp(s_cached_loc, loc) != 0) {
        int text_w = HUD_RIGHT_PANEL_W - 16;
        int loc_h = 18;
        HDC hdc_screen = GetDC(NULL);
        if (hdc_screen) {
            HFONT old_f = (HFONT)SelectObject(hdc_screen, fnt);
            RECT rc = { 0, 0, text_w, 0 };
            DrawTextA(hdc_screen, loc, -1, &rc, DT_CALCRECT | DT_WORDBREAK);
            loc_h = rc.bottom - rc.top;
            if (loc_h < 18) loc_h = 18;
            SelectObject(hdc_screen, old_f);
            ReleaseDC(NULL, hdc_screen);
        }
        strncpy(s_cached_loc, loc, sizeof(s_cached_loc) - 1);
        s_cached_loc[sizeof(s_cached_loc) - 1] = '\0';
        s_cached_font = fnt;
        s_cached_loc_h = loc_h;
        s_has_cache = true;
    }
    return MAP_ATTR_BALLSPEED_Y + 94 + PREVIEW_HUD_SPEED_OFFSET + s_cached_loc_h;
}

void get_map_attr_hud_layout(
    int *out_box_y,
    int *out_skull_y,
    int *out_space_y,
    int *out_sep3_y,
    int *out_sum_y,
    int *out_sep4_y,
    int *out_dev_y,
    int out_dev_items_y[8],
    int *out_total_h
) {
    int box_y = get_preview_hud_title_box_y();
    int skull_y = box_y + 30;
    int space_y = skull_y + 26;
    int sep3_y = space_y + 28;
    int sum_y = sep3_y + 6;
    int cur_info_y = sum_y + 22;
    int info_end_y = cur_info_y + 8 * 20;
    int sep4_y = info_end_y + 4;
    int dev_y = sep4_y + 6;
    int cur_dev = dev_y + 34;

    int dev_items[8];
    dev_items[0] = cur_dev;         /* drawcurve */
    dev_items[1] = cur_dev + 24;    /* drawtunnels */
    dev_items[2] = cur_dev + 48;    /* curvecolor */
    dev_items[3] = cur_dev + 74;    /* bgcolor */
    dev_items[4] = cur_dev + 100;   /* destroyall */
    dev_items[5] = cur_dev + 124;   /* huerot */
    dev_items[6] = cur_dev + 150;   /* treasurefreq */
    dev_items[7] = cur_dev + 176;   /* partime */

    int total_h = dev_items[7] + 32;

    if (out_box_y) *out_box_y = box_y;
    if (out_skull_y) *out_skull_y = skull_y;
    if (out_space_y) *out_space_y = space_y;
    if (out_sep3_y) *out_sep3_y = sep3_y;
    if (out_sum_y) *out_sum_y = sum_y;
    if (out_sep4_y) *out_sep4_y = sep4_y;
    if (out_dev_y) *out_dev_y = dev_y;
    if (out_dev_items_y) {
        for (int i = 0; i < 8; ++i) out_dev_items_y[i] = dev_items[i];
    }
    if (out_total_h) *out_total_h = total_h;
}

int get_preview_hud_content_height(void) {
    if (g_hud_preview_info_collapsed) return 26;
    int total_h = 0;
    get_map_attr_hud_layout(NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &total_h);
    return total_h;
}

int get_preview_hud_max_scroll(int work_h) {
    if (g_hud_preview_info_collapsed) return 0;
    int content_h = get_preview_hud_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int max_s = content_h - max_avail_h;
    return max_s > 0 ? max_s : 0;
}

bool get_preview_hud_scroll_geometry(int work_h, int *out_track_y, int *out_track_h, int *out_thumb_y, int *out_thumb_h) {
    int max_s = get_preview_hud_max_scroll(work_h);
    if (max_s <= 0) return false;

    int content_h = get_preview_hud_content_height();
    int avail_h = work_h - 16;
    if (avail_h < 50) avail_h = 50;

    int track_y = 26;
    int track_h = avail_h - 32;
    if (track_h <= 15) return false;

    float vis_ratio = (float)avail_h / (float)content_h;
    int thumb_h = (int)roundf((float)track_h * vis_ratio);
    if (thumb_h < 20) thumb_h = 20;
    if (thumb_h > track_h) thumb_h = track_h;

    float scroll_ratio = (max_s > 0) ? ((float)g_hud_preview_info_scroll_y / (float)max_s) : 0.0f;
    if (scroll_ratio < 0.0f) scroll_ratio = 0.0f;
    if (scroll_ratio > 1.0f) scroll_ratio = 1.0f;

    int thumb_y = track_y + (int)roundf(scroll_ratio * (float)(track_h - thumb_h));

    if (out_track_y) *out_track_y = track_y;
    if (out_track_h) *out_track_h = track_h;
    if (out_thumb_y) *out_thumb_y = thumb_y;
    if (out_thumb_h) *out_thumb_h = thumb_h;
    return true;
}

void get_top_right_preview_hud_rect(int client_w, int work_h, RECT *rc) {
    int tr_w = g_hud_preview_info_collapsed ? HUD_RIGHT_COLLAPSED_W : HUD_RIGHT_PANEL_W;
    int full_h = get_preview_hud_content_height();
    int max_avail_h = work_h - 16;
    if (max_avail_h < 26) max_avail_h = 26;
    int tr_h = g_hud_preview_info_collapsed ? 26 : ((full_h > max_avail_h) ? max_avail_h : full_h);

    rc->right = client_w - 12;
    rc->left = rc->right - tr_w;
    rc->top = TOOLBAR_HEIGHT + 8;
    rc->bottom = rc->top + tr_h;
}

static void draw_hud_checkbox(HDC hdc, int x, int y, bool checked, bool dark_mode, COLORREF accent_col) {
    RECT rc = { x, y, x + 14, y + 14 };
    COLORREF bg_col = checked ? accent_col : (dark_mode ? RGB(32, 38, 48) : RGB(242, 245, 250));
    COLORREF bdr_col = checked ? accent_col : (dark_mode ? RGB(75, 85, 102) : RGB(175, 185, 198));

    HBRUSH br = CreateSolidBrush(bg_col);
    HPEN pen = CreatePen(PS_SOLID, 1, bdr_col);
    HBRUSH old_b = (HBRUSH)SelectObject(hdc, br);
    HPEN old_p = (HPEN)SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 3, 3);
    SelectObject(hdc, old_b);
    SelectObject(hdc, old_p);
    DeleteObject(br);
    DeleteObject(pen);

    if (checked) {
        HPEN check_pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
        HPEN old_cp = (HPEN)SelectObject(hdc, check_pen);
        MoveToEx(hdc, x + 3, y + 7, NULL);
        LineTo(hdc, x + 6, y + 10);
        LineTo(hdc, x + 11, y + 4);
        SelectObject(hdc, old_cp);
        DeleteObject(check_pen);
    }
}

static void draw_hud_views_header(HDC hdc, int tr_w, int y, const ThemeColors *th) {
    SelectObject(hdc, g_font_primary_bold);
    SetTextColor(hdc, th->text_accent_blue);
    RECT rc_hdr = { 8, y, tr_w - 8, y + 16 };
    DrawTextA(hdc, "Views:", -1, &rc_hdr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
}

static void draw_hud_view_checkbox_row(HDC hdc, int tr_w, int y, bool checked, const char *label, const char *shortcut, bool is_dark, const ThemeColors *th) {
    (void)shortcut;
    draw_hud_checkbox(hdc, 8, y + 3, checked, is_dark, th->text_accent_blue);

    SelectObject(hdc, checked ? g_font_primary_bold : g_font_primary_regular);
    SetTextColor(hdc, checked ? th->text_primary : th->text_secondary);
    RECT rc_lbl = { 26, y, tr_w - 8, y + 19 };
    DrawTextA(hdc, label, -1, &rc_lbl, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
}

static void draw_hud_section_sep(HDC hdc, int tr_w, int y, bool is_dark) {
    HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
    HPEN old_sep = (HPEN)SelectObject(hdc, sep_pen);
    MoveToEx(hdc, 8, y, NULL);
    LineTo(hdc, tr_w - 8, y);
    SelectObject(hdc, old_sep);
    DeleteObject(sep_pen);
}

static void position_hud_edit_control(HWND hwnd_edit, bool is_enabled, int edit_x, int edit_y, int edit_w, int edit_h, int top_bound, int bot_bound) {
    if (!hwnd_edit) return;
    bool should_show = is_enabled && (edit_y >= top_bound) && (edit_y + edit_h <= bot_bound);
    bool is_visible = (IsWindowVisible(hwnd_edit) != FALSE);
    if (should_show) {
        RECT cur_rc;
        GetWindowRect(hwnd_edit, &cur_rc);
        POINT pt = { cur_rc.left, cur_rc.top };
        HWND parent = GetParent(hwnd_edit);
        if (parent) ScreenToClient(parent, &pt);
        int cur_w = cur_rc.right - cur_rc.left;
        int cur_h = cur_rc.bottom - cur_rc.top;
        if (!is_visible || pt.x != edit_x || pt.y != edit_y || cur_w != edit_w || cur_h != edit_h) {
            SetWindowPos(hwnd_edit, HWND_TOP, edit_x, edit_y, edit_w, edit_h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
            InvalidateRect(hwnd_edit, NULL, FALSE);
        }
    } else {
        if (is_visible) {
            ShowWindow(hwnd_edit, SW_HIDE);
        }
    }
}

void sync_preview_ball_speed_edit_box(void) {
    s_preview_tr_cache.valid = false;
    if (!g_edit_preview_ball_speed) return;
    char buf[32];
    snprintf(buf, sizeof(buf), "%.2f", g_preview_ball_speed);
    g_in_preview_ball_speed_update = true;
    SetWindowTextA(g_edit_preview_ball_speed, buf);
    g_in_preview_ball_speed_update = false;
}

void step_preview_ball_speed_decade(int dir) {
    if (dir == 0) return;
    long long c = llround((double)g_preview_ball_speed * 100.0);
    if (c < 0) c = 0;
    if (c > 10000) c = 10000;

    long long next_c = c;
    if (dir > 0) {
        long long step = 1;
        while (step * 10 <= c && step < 1000) step *= 10;
        next_c = (c / step + 1) * step;
        if (next_c > 10000) next_c = 10000;
    } else {
        if (c <= 0) {
            next_c = 0;
        } else {
            long long step = 1;
            while (step * 10 < c && step < 1000) step *= 10;
            next_c = ((c - 1) / step) * step;
        }
    }

    g_preview_ball_speed = (float)((double)next_c / 100.0);
    sync_preview_ball_speed_edit_box();
}

static void step_hex_color_palette(char *hex_buf, size_t sz, int dir, bool shift_held) {
    if (!hex_buf || sz == 0 || dir == 0) return;
    static const uint32_t k_palette[24] = {
        0x000000u, 0x181828u, 0x333333u, 0x666666u, 0x999999u, 0xCCCCCCu, 0xFFFFFFu,
        0xFF0000u, 0xFF4400u, 0xFF8800u, 0xFFCC00u, 0xFFFF00u, 0xAAFF00u, 0x00FF00u,
        0x00FF66u, 0x00FFCCu, 0x00FFFFu, 0x00AAFFu, 0x0055FFu, 0x0000FFu, 0x6600FFu,
        0xAA00FFu, 0xFF00FFu, 0xFF0088u
    };
    const char *p = hex_buf;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    else if (p[0] == '#') p += 1;
    unsigned long rgb = strtoul(p, NULL, 16) & 0xFFFFFFul;
    int r = (int)((rgb >> 16) & 0xFFu);
    int g = (int)((rgb >> 8) & 0xFFu);
    int b = (int)(rgb & 0xFFu);

    int best_idx = 0;
    int best_dist = 0x7FFFFFFF;
    for (int i = 0; i < 24; ++i) {
        int pr = (int)((k_palette[i] >> 16) & 0xFFu);
        int pg = (int)((k_palette[i] >> 8) & 0xFFu);
        int pb = (int)(k_palette[i] & 0xFFu);
        int d = (r - pr) * (r - pr) + (g - pg) * (g - pg) + (b - pb) * (b - pb);
        if (d < best_dist) {
            best_dist = d;
            best_idx = i;
            if (d == 0) break;
        }
    }
    int step = shift_held ? 4 : 1;
    int next_idx = ((best_idx + (dir > 0 ? step : -step)) % 24 + 24) % 24;
    snprintf(hex_buf, sz, "0x%06X", (unsigned int)k_palette[next_idx]);
}

bool step_map_attr_field_wheel(int field_id, int dir, bool shift_held, bool ctrl_held) {
    if (dir == 0) return false;
    int s = (dir > 0) ? 1 : -1;
    switch (field_id) {
        case ID_EDIT_PREVIEW_BALL_SPEED: {
            int reps = shift_held ? 5 : 1;
            for (int i = 0; i < reps; ++i) {
                step_preview_ball_speed_decade(s);
            }
            return true;
        }
        case ID_EDIT_MAP_SKULLROT: {
            if (!g_map_has_skullrot) return false;
            float step = ctrl_held ? 45.0f : (shift_held ? 15.0f : 1.0f);
            float v = fmodf(fmodf(g_map_skullrot + (float)s * step, 360.0f) + 360.0f, 360.0f);
            g_map_skullrot = roundf(v * 10.0f) / 10.0f;
            if (g_map_skullrot >= 360.0f) g_map_skullrot = 0.0f;
            if (g_edit_map_skullrot) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%.1f", g_map_skullrot);
                SetWindowTextA(g_edit_map_skullrot, buf);
            }
            invalidate_hud_cache();
            return true;
        }
        case ID_EDIT_DEV_CURVECOLOR: {
            if (!g_dev_has_curvecolor) return false;
            step_hex_color_palette(g_dev_curvecolor, sizeof(g_dev_curvecolor), s, shift_held || ctrl_held);
            if (g_edit_dev_curvecolor) SetWindowTextA(g_edit_dev_curvecolor, g_dev_curvecolor);
            invalidate_hud_cache();
            return true;
        }
        case ID_EDIT_DEV_BGCOLOR: {
            if (!g_dev_has_bgcolor) return false;
            step_hex_color_palette(g_dev_bgcolor, sizeof(g_dev_bgcolor), s, shift_held || ctrl_held);
            if (g_edit_dev_bgcolor) SetWindowTextA(g_edit_dev_bgcolor, g_dev_bgcolor);
            invalidate_hud_cache();
            return true;
        }
        case ID_EDIT_DEV_HUEROT: {
            if (!g_dev_has_huerot) return false;
            float step = ctrl_held ? 45.0f : (shift_held ? 15.0f : 1.0f);
            float v = fmodf(fmodf(g_dev_huerot + (float)s * step, 360.0f) + 360.0f, 360.0f);
            g_dev_huerot = roundf(v * 10.0f) / 10.0f;
            if (g_dev_huerot >= 360.0f) g_dev_huerot = 0.0f;
            if (g_edit_dev_huerot) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%.1f", g_dev_huerot);
                SetWindowTextA(g_edit_dev_huerot, buf);
            }
            invalidate_hud_cache();
            return true;
        }
        case ID_EDIT_DEV_TREASUREFREQ: {
            if (!g_dev_has_treasurefreq) return false;
            int step = ctrl_held ? 1000 : (shift_held ? 250 : 50);
            int v = g_dev_treasurefreq + s * step;
            if (v < 0) v = 0;
            if (v > 999999) v = 999999;
            g_dev_treasurefreq = v;
            if (g_edit_dev_treasurefreq) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%d", g_dev_treasurefreq);
                SetWindowTextA(g_edit_dev_treasurefreq, buf);
            }
            invalidate_hud_cache();
            return true;
        }
        case ID_EDIT_DEV_PARTIME: {
            if (!g_dev_has_partime) return false;
            int step = ctrl_held ? 60 : (shift_held ? 30 : 5);
            int v = g_dev_partime + s * step;
            if (v < 0) v = 0;
            if (v > 99999) v = 99999;
            g_dev_partime = v;
            if (g_edit_dev_partime) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%d", g_dev_partime);
                SetWindowTextA(g_edit_dev_partime, buf);
            }
            invalidate_hud_cache();
            return true;
        }
        default:
            return false;
    }
}

void hide_all_map_attr_edits(void) {
    if (g_edit_preview_ball_speed) ShowWindow(g_edit_preview_ball_speed, SW_HIDE);
    if (g_edit_preview_title) ShowWindow(g_edit_preview_title, SW_HIDE);
    if (g_edit_map_skullrot) ShowWindow(g_edit_map_skullrot, SW_HIDE);
    if (g_edit_dev_curvecolor) ShowWindow(g_edit_dev_curvecolor, SW_HIDE);
    if (g_edit_dev_bgcolor) ShowWindow(g_edit_dev_bgcolor, SW_HIDE);
    if (g_edit_dev_huerot) ShowWindow(g_edit_dev_huerot, SW_HIDE);
    if (g_edit_dev_treasurefreq) ShowWindow(g_edit_dev_treasurefreq, SW_HIDE);
    if (g_edit_dev_partime) ShowWindow(g_edit_dev_partime, SW_HIDE);
}

void hide_all_zr_diff_edits(void) {
    for (int i = 0; i < 14; ++i) {
        if (g_edit_zr_diff[i] && IsWindowVisible(g_edit_zr_diff[i])) {
            ShowWindow(g_edit_zr_diff[i], SW_HIDE);
        }
    }
}

void sync_zr_diff_edit_box(int field_idx) {
    if (field_idx < 0 || field_idx >= 14 || field_idx == 12) return;
    HWND hwnd_edit = g_edit_zr_diff[field_idx];
    if (!hwnd_edit) return;
    bool *zr_en_ptr = NULL;
    const ZrCurveParams *zr = get_active_zr_params(&zr_en_ptr, NULL);
    if (!zr) return;
    char buf[32];
    format_zr_diff_field_value(zr, field_idx, buf, sizeof(buf));
    g_in_zr_diff_edit_update = true;
    SetWindowTextA(hwnd_edit, buf);
    g_in_zr_diff_edit_update = false;
}

void sync_all_zr_diff_edits_from_state(void) {
    for (int i = 0; i < 14; ++i) {
        if (i != 12 && g_edit_zr_diff[i] && GetFocus() != g_edit_zr_diff[i]) {
            sync_zr_diff_edit_box(i);
        }
    }
}

void sync_all_map_attr_edits_from_state_force(bool force) {
    ZpEffectiveMapAttrs eff;
    zupather_get_effective_map_attrs(&eff);
    bool prev_sync = g_in_map_attr_sync;
    g_in_map_attr_sync = true;
    if (g_edit_preview_ball_speed && (force || GetFocus() != g_edit_preview_ball_speed)) {
        sync_preview_ball_speed_edit_box();
    }
    if (g_edit_preview_title && (force || GetFocus() != g_edit_preview_title)) {
        SetWindowTextA(g_edit_preview_title, eff.dispname);
    }
    if (g_edit_map_skullrot && (force || GetFocus() != g_edit_map_skullrot)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.1f", eff.skullrot);
        SetWindowTextA(g_edit_map_skullrot, buf);
    }
    if (g_edit_dev_curvecolor && (force || GetFocus() != g_edit_dev_curvecolor)) {
        SetWindowTextA(g_edit_dev_curvecolor, eff.curvecolor);
    }
    if (g_edit_dev_bgcolor && (force || GetFocus() != g_edit_dev_bgcolor)) {
        SetWindowTextA(g_edit_dev_bgcolor, eff.bgcolor);
    }
    if (g_edit_dev_huerot && (force || GetFocus() != g_edit_dev_huerot)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.1f", eff.huerot);
        SetWindowTextA(g_edit_dev_huerot, buf);
    }
    if (g_edit_dev_treasurefreq && (force || GetFocus() != g_edit_dev_treasurefreq)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", eff.treasurefreq);
        SetWindowTextA(g_edit_dev_treasurefreq, buf);
    }
    if (g_edit_dev_partime && (force || GetFocus() != g_edit_dev_partime)) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", eff.partime);
        SetWindowTextA(g_edit_dev_partime, buf);
    }
    g_in_map_attr_sync = prev_sync;
}

void sync_all_map_attr_edits_from_state(void) {
    sync_all_map_attr_edits_from_state_force(false);
}

MapAttrHitTarget hit_test_map_attr_hud(int rel_x, int rel_y, int tr_w) {
    int content_y = rel_y + g_hud_preview_info_scroll_y;

    /* Dedicated Top Views Category Checkboxes */
    if (rel_x >= 6 && rel_x <= tr_w - 8) {
        int vy0 = MAP_ATTR_VIEWS_HDR_Y + 18;
        if (content_y >= vy0 && content_y < vy0 + MAP_ATTR_VIEW_ROW_H) return MAP_ATTR_HIT_VIEW_GRID;
        if (content_y >= vy0 + MAP_ATTR_VIEW_ROW_H && content_y < vy0 + MAP_ATTR_VIEW_ROW_H * 2) return MAP_ATTR_HIT_VIEW_ROLLING_BALLS;
        if (content_y >= vy0 + MAP_ATTR_VIEW_ROW_H * 2 && content_y < vy0 + MAP_ATTR_VIEW_ROW_H * 3) return MAP_ATTR_HIT_VIEW_3D_BALLS;
        if (content_y >= vy0 + MAP_ATTR_VIEW_ROW_H * 3 && content_y < vy0 + MAP_ATTR_VIEW_ROW_H * 4) return MAP_ATTR_HIT_VIEW_COLORBLIND;
        if (content_y >= vy0 + MAP_ATTR_VIEW_ROW_H * 4 && content_y < vy0 + MAP_ATTR_VIEW_ROW_H * 5) return MAP_ATTR_HIT_VIEW_ANIMATE_MEDIA;
    }

    int box_y, skull_y, space_y, sep3_y, sum_y, sep4_y, dev_y, dev_items[8];
    get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);

    /* Skull Rotation full row: { 6..tr_w - 8, skull_y..skull_y + 22 } */
    if (content_y >= skull_y && content_y <= skull_y + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_SKULLROT;
    }

    /* Space Checkbox or Pill: { 6..tr_w - 8, space_y..space_y + 24 } */
    if (content_y >= space_y && content_y <= space_y + 24 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_SPACE;
    }

    /* Developer Attributes Checkboxes (Full Row Hitbox matching Curve Tools) */
    /* drawcurve */
    if (content_y >= dev_items[0] && content_y <= dev_items[0] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_DRAWCURVE;
    }
    /* drawtunnels */
    if (content_y >= dev_items[1] && content_y <= dev_items[1] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_DRAWTUNNELS;
    }
    /* curvecolor */
    if (content_y >= dev_items[2] && content_y <= dev_items[2] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_CURVECOLOR;
    }
    /* bgcolor */
    if (content_y >= dev_items[3] && content_y <= dev_items[3] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_BGCOLOR;
    }
    /* destroyall */
    if (content_y >= dev_items[4] && content_y <= dev_items[4] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_DESTROYALL;
    }
    /* huerot */
    if (content_y >= dev_items[5] && content_y <= dev_items[5] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_HUEROT;
    }
    /* treasurefreq */
    if (content_y >= dev_items[6] && content_y <= dev_items[6] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_TREASUREFREQ;
    }
    /* partime */
    if (content_y >= dev_items[7] && content_y <= dev_items[7] + 22 && rel_x >= 6 && rel_x <= tr_w - 8) {
        return MAP_ATTR_HIT_CHECK_PARTIME;
    }

    return MAP_ATTR_HIT_NONE;
}

void render_preview_hud(HDC mem_dc, int client_w, int work_h, const ThemeColors *th) {
    RECT rc_tr;
    get_top_right_preview_hud_rect(client_w, work_h, &rc_tr);
    int tr_w = rc_tr.right - rc_tr.left;
    int tr_h = rc_tr.bottom - rc_tr.top;
    bool is_dark = (g_current_theme == THEME_DARK);
    BYTE alpha_tr = g_hud_preview_info_collapsed ? 128 : 255;

    int box_y = 0, skull_y = 0, space_y = 0, sep3_y = 0, sum_y = 0, sep4_y = 0, dev_y = 0, dev_items[8] = {0};
    char prog_id[64] = {0};
    {
        int eff_paths = (g_path_count > 0) ? g_path_count : 1;
        get_level_progression_id(eff_paths, g_level_difficulty, prog_id, sizeof(prog_id));
    }

    ZpEffectiveMapAttrs eff;
    zupather_get_effective_map_attrs(&eff);
    int eff_fgx = g_frog_gx, eff_fgy = g_frog_gy;
    zupather_get_effective_frog(&eff_fgx, &eff_fgy);
    int vis_coins = 0, vis_cutouts = 0, vis_sprites = 0;
    for (int i = 0; i < g_treasure_point_count; ++i) if (zupather_is_coin_visible(i)) vis_coins++;
    for (int i = 0; i < g_cutout_count; ++i) if (zupather_is_cutout_visible(i)) vis_cutouts++;
    for (int i = 0; i < g_sprite_count; ++i) if (zupather_is_sprite_visible(i)) vis_sprites++;
    const char *eff_bg_name = eff.is_space
        ? "nebula1 (Space)"
        : ((g_has_variant_bg_override && g_variant_bg_override_img.filename[0])
           ? g_variant_bg_override_img.filename
           : (g_canvas_img.filename[0] ? g_canvas_img.filename : "None"));

    uint64_t state_hash = 14695981039346656037ULL;
    bool thumb_drag = (g_is_dragging_prev_info_thumb || g_is_dragging_prev_info_bg);
    fnv1a_mix_bytes(&state_hash, &rc_tr, sizeof(rc_tr));
    fnv1a_mix_bytes(&state_hash, &is_dark, sizeof(is_dark));
    fnv1a_mix_bytes(&state_hash, &g_hud_preview_info_collapsed, sizeof(g_hud_preview_info_collapsed));
    fnv1a_mix_bytes(&state_hash, &g_hud_preview_info_scroll_y, sizeof(g_hud_preview_info_scroll_y));
    fnv1a_mix_bytes(&state_hash, &g_show_grid, sizeof(g_show_grid));
    fnv1a_mix_bytes(&state_hash, &g_show_rolling_balls, sizeof(g_show_rolling_balls));
    fnv1a_mix_bytes(&state_hash, &g_3d_rolling_balls, sizeof(g_3d_rolling_balls));
    fnv1a_mix_bytes(&state_hash, &g_colorblind_mode, sizeof(g_colorblind_mode));
    fnv1a_mix_bytes(&state_hash, &g_animate_media, sizeof(g_animate_media));
    fnv1a_mix_bytes(&state_hash, &g_level_preview_active, sizeof(g_level_preview_active));
    fnv1a_mix_bytes(&state_hash, &g_preview_ball_speed, sizeof(g_preview_ball_speed));
    fnv1a_mix_bytes(&state_hash, &eff, sizeof(eff));
    fnv1a_mix_bytes(&state_hash, &g_has_frog, sizeof(g_has_frog));
    fnv1a_mix_str(&state_hash, g_active_edit_variant);
    fnv1a_mix_bytes(&state_hash, &eff_fgx, sizeof(eff_fgx));
    fnv1a_mix_bytes(&state_hash, &eff_fgy, sizeof(eff_fgy));
    fnv1a_mix_bytes(&state_hash, &vis_coins, sizeof(vis_coins));
    fnv1a_mix_bytes(&state_hash, &g_treasure_point_count, sizeof(g_treasure_point_count));
    fnv1a_mix_bytes(&state_hash, &g_path_count, sizeof(g_path_count));
    fnv1a_mix_bytes(&state_hash, &vis_cutouts, sizeof(vis_cutouts));
    fnv1a_mix_bytes(&state_hash, &g_cutout_count, sizeof(g_cutout_count));
    fnv1a_mix_bytes(&state_hash, &vis_sprites, sizeof(vis_sprites));
    fnv1a_mix_bytes(&state_hash, &g_sprite_count, sizeof(g_sprite_count));
    fnv1a_mix_bytes(&state_hash, &g_canvas_w, sizeof(g_canvas_w));
    fnv1a_mix_bytes(&state_hash, &g_canvas_h, sizeof(g_canvas_h));
    fnv1a_mix_bytes(&state_hash, &g_level_difficulty, sizeof(g_level_difficulty));
    fnv1a_mix_bytes(&state_hash, &thumb_drag, sizeof(thumb_drag));
    fnv1a_mix_str(&state_hash, g_canvas_name);
    fnv1a_mix_str(&state_hash, g_canvas_folder);
    fnv1a_mix_str(&state_hash, eff.dispname);
    fnv1a_mix_str(&state_hash, eff_bg_name);
    fnv1a_mix_str(&state_hash, prog_id);

    bool need_edit_resync = false;
    if (!g_hud_preview_info_collapsed) {
        get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);
        int sy_chk = -g_hud_preview_info_scroll_y;
        int top_b = rc_tr.top + 23;
        int bot_b = rc_tr.bottom;
        if (g_edit_preview_ball_speed) {
            int ey = rc_tr.top + (MAP_ATTR_BALLSPEED_Y + 1) + sy_chk;
            bool should_vis = (ey >= top_b) && (ey + 20 <= bot_b);
            if ((IsWindowVisible(g_edit_preview_ball_speed) != FALSE) != should_vis) need_edit_resync = true;
        }
        if (g_edit_preview_title) {
            int ey = rc_tr.top + box_y + 1 + sy_chk;
            bool should_vis = (ey >= top_b) && (ey + 22 <= bot_b);
            if ((IsWindowVisible(g_edit_preview_title) != FALSE) != should_vis) need_edit_resync = true;
        }
    }

    if (g_perf_hud_cache && s_preview_tr_cache.valid && s_preview_tr_cache.dc &&
        s_preview_tr_cache.w == tr_w && s_preview_tr_cache.h == tr_h &&
        s_preview_tr_cache.state_hash == state_hash && !need_edit_resync) {
        blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, s_preview_tr_cache.dc, alpha_tr);
        return;
    }

    HDC dc_tr = hud_acquire_preview_tr_dc(mem_dc, tr_w, tr_h);
    if (!dc_tr) return;

    COLORREF panel_bg = is_dark ? RGB(22, 26, 36) : RGB(242, 245, 250);
    COLORREF panel_border = is_dark ? RGB(60, 70, 92) : RGB(190, 198, 212);

    RECT rc_tr_local = { 0, 0, tr_w, tr_h };
    HBRUSH br_bg_tr = CreateSolidBrush(panel_bg);
    FillRect(dc_tr, &rc_tr_local, br_bg_tr);
    DeleteObject(br_bg_tr);

    HPEN pen_bdr_tr = CreatePen(PS_SOLID, 1, panel_border);
    HPEN old_pen_tr = (HPEN)SelectObject(dc_tr, pen_bdr_tr);
    SelectObject(dc_tr, GetStockObject(NULL_BRUSH));
    Rectangle(dc_tr, 0, 0, tr_w, tr_h);
    SelectObject(dc_tr, old_pen_tr);
    DeleteObject(pen_bdr_tr);

    SetBkMode(dc_tr, TRANSPARENT);

    if (g_hud_preview_info_collapsed) {
        hide_all_map_attr_edits();

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_t = { 8, 0, tr_w - 52, tr_h };
        DrawTextA(dc_tr, "[+] Map Attribute", -1, &rc_t, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 52, 0, tr_w - 22, tr_h };
        DrawTextA(dc_tr, "[F2]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_chev = { tr_w - 20, 0, tr_w - 4, tr_h };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_DOWN, th->text_primary);
    } else {
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_title = { 8, 4, 130, 20 };
        DrawTextA(dc_tr, "Map Attribute", -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_hint = { tr_w - 110, 4, tr_w - 22, 20 };
        DrawTextA(dc_tr, "[F2 to hide]", -1, &rc_hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_chev = { tr_w - 20, 4, tr_w - 4, 20 };
        draw_ui_chevron_triangle(dc_tr, rc_chev, CHEVRON_UP, th->text_secondary);

        HRGN clip_tr = CreateRectRgn(1, 23, tr_w - 1, tr_h - 1);
        SelectClipRgn(dc_tr, clip_tr);

        int max_s = get_preview_hud_max_scroll(work_h);
        if (g_hud_preview_info_scroll_y > max_s) g_hud_preview_info_scroll_y = max_s;
        if (g_hud_preview_info_scroll_y < 0) g_hud_preview_info_scroll_y = 0;

        int sy = -g_hud_preview_info_scroll_y;

        /* Row 1: Dedicated Top Views Category */
        draw_hud_views_header(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + sy, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + 18 + sy, g_show_grid, "Show Grid", "Ctrl+G", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + 38 + sy, g_show_rolling_balls, "Show Rolling Balls", "Ctrl+L", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + 58 + sy, g_3d_rolling_balls, "3D Rolling Balls", "Ctrl+Shift+D", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + 78 + sy, g_colorblind_mode, "Colorblind Mode", "Ctrl+Shift+N", is_dark, th);
        draw_hud_view_checkbox_row(dc_tr, tr_w, MAP_ATTR_VIEWS_HDR_Y + 98 + sy, g_animate_media, "Animate WebP & Spritesheet", "Ctrl+Shift+A", is_dark, th);
        draw_hud_section_sep(dc_tr, tr_w, MAP_ATTR_VIEWS_SEP_Y + sy, is_dark);

        HBRUSH br_input = CreateSolidBrush(is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));
        HBRUSH br_border = CreateSolidBrush(is_dark ? RGB(65, 75, 90) : RGB(180, 188, 200));

        /* Row 2: BallSpeed Numeric Edit & Label (Zuma 100Hz Waypoint Speed, decade scroll) */
        int y_spd = MAP_ATTR_BALLSPEED_Y;
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_lbl_spd = { 8, y_spd + sy, 84, y_spd + 22 + sy };
        DrawTextA(dc_tr, "BallSpeed:", -1, &rc_lbl_spd, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_unit_spd = { 84, y_spd + sy, tr_w - 74, y_spd + 22 + sy };
        DrawTextA(dc_tr, "(Zuma 100Hz)", -1, &rc_unit_spd, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        RECT rc_spd_box = { tr_w - 70, y_spd + sy, tr_w - 8, y_spd + 22 + sy };
        FillRect(dc_tr, &rc_spd_box, br_input);
        FrameRect(dc_tr, &rc_spd_box, br_border);

        position_hud_edit_control(g_edit_preview_ball_speed, true,
            rc_tr.left + tr_w - 69, rc_tr.top + y_spd + 1 + sy, 60, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Separator 1 */
        int spd_off = PREVIEW_HUD_SPEED_OFFSET;
        HPEN sep_pen = CreatePen(PS_SOLID, 1, is_dark ? RGB(45, 52, 68) : RGB(218, 224, 235));
        HPEN old_sep = (HPEN)SelectObject(dc_tr, sep_pen);
        MoveToEx(dc_tr, 8, y_spd + spd_off + sy, NULL);
        LineTo(dc_tr, tr_w - 8, y_spd + spd_off + sy);

        /* Section: Canvas Name (ID) */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_name = { 8, y_spd + 6 + spd_off + sy, tr_w - 8, y_spd + 22 + spd_off + sy };
        DrawTextA(dc_tr, "Canvas Name (ID):", -1, &rc_lbl_name, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, th->text_primary);
        RECT rc_val_name = { 8, y_spd + 24 + spd_off + sy, tr_w - 8, y_spd + 42 + spd_off + sy };
        const char *name_str = g_canvas_name[0] ? g_canvas_name : "Unnamed";
        DrawTextA(dc_tr, name_str, -1, &rc_val_name, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        /* Section: Canvas Location (Path) */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_loc = { 8, y_spd + 46 + spd_off + sy, tr_w - 8, y_spd + 62 + spd_off + sy };
        DrawTextA(dc_tr, "Canvas Location (Path):", -1, &rc_lbl_loc, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        const char *loc_str = g_canvas_folder[0] ? g_canvas_folder : "Unsaved / In-Memory";
        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);

        RECT rc_calc = { 8, 0, tr_w - 8, 0 };
        DrawTextA(dc_tr, loc_str, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK);
        int loc_h = rc_calc.bottom - rc_calc.top;
        if (loc_h < 18) loc_h = 18;

        RECT rc_val_loc = { 8, y_spd + 64 + spd_off + sy, tr_w - 8, y_spd + 64 + spd_off + loc_h + sy };
        DrawTextA(dc_tr, loc_str, -1, &rc_val_loc, DT_WORDBREAK | DT_LEFT);

        int sep2_y = y_spd + 64 + spd_off + loc_h + 6;
        MoveToEx(dc_tr, 8, sep2_y + sy, NULL);
        LineTo(dc_tr, tr_w - 8, sep2_y + sy);

        if (!g_hud_preview_info_collapsed) {
            /* reuse already computed layout vars */
        }
        get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);

        /* Row 2: Level Title Section (dispname) - Full Width Realtime Edit (Per-Skin Aware) */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_title = { 8, sep2_y + 4 + sy, tr_w - 8, sep2_y + 22 + sy };
        char title_hdr[128];
        if (eff.is_skin_mode) {
            snprintf(title_hdr, sizeof(title_hdr), "Level Title (dispname) [%s]:", g_active_edit_variant);
        } else {
            snprintf(title_hdr, sizeof(title_hdr), "Level Title (dispname):");
        }
        DrawTextA(dc_tr, title_hdr, -1, &rc_lbl_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        RECT rc_title_box = { 8, box_y + sy, tr_w - 8, box_y + 24 + sy };
        FillRect(dc_tr, &rc_title_box, br_input);
        FrameRect(dc_tr, &rc_title_box, br_border);

        /* Position Title Edit Control */
        position_hud_edit_control(g_edit_preview_title, true,
            rc_tr.left + 9, rc_tr.top + box_y + 1 + sy, tr_w - 18, 22,
            rc_tr.top + 23, rc_tr.bottom);

        /* Row 3: Skull Rotation (skullrot) */
        draw_hud_checkbox(dc_tr, 8, skull_y + 3 + sy, eff.has_skullrot, is_dark, th->text_accent_blue);

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, eff.has_skullrot ? th->text_primary : th->text_secondary);
        RECT rc_lbl_skull = { 26, skull_y + 2 + sy, tr_w - 76, skull_y + 20 + sy };
        DrawTextA(dc_tr, "Skull Rotation:", -1, &rc_lbl_skull, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_skull_box = { tr_w - 70, skull_y + sy, tr_w - 8, skull_y + 22 + sy };
        FillRect(dc_tr, &rc_skull_box, br_input);
        FrameRect(dc_tr, &rc_skull_box, br_border);

        if (!eff.has_skullrot) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_sk_txt = { tr_w - 68, skull_y + 1 + sy, tr_w - 10, skull_y + 21 + sy };
            DrawTextA(dc_tr, "Auto", -1, &rc_sk_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_map_skullrot, eff.has_skullrot,
            rc_tr.left + tr_w - 69, rc_tr.top + skull_y + 1 + sy, 60, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Row 4: Space (Cosmic Arena) - Special Distinct Styling */
        COLORREF space_accent = is_dark ? RGB(180, 110, 255) : RGB(130, 45, 215);
        draw_hud_checkbox(dc_tr, 8, space_y + 3 + sy, eff.is_space, is_dark, space_accent);

        RECT rc_space_badge = { 26, space_y + sy, tr_w - 8, space_y + 22 + sy };
        COLORREF bg_space = is_dark ? (eff.is_space ? RGB(56, 32, 78) : RGB(34, 26, 46))
                                    : (eff.is_space ? RGB(232, 218, 255) : RGB(245, 240, 252));
        COLORREF bdr_space = is_dark ? (eff.is_space ? RGB(200, 140, 255) : RGB(100, 70, 140))
                                     : (eff.is_space ? RGB(150, 80, 230) : RGB(180, 160, 210));
        HBRUSH br_sp = CreateSolidBrush(bg_space);
        HPEN pen_sp = CreatePen(PS_SOLID, 1, bdr_space);
        HBRUSH old_sp_b = (HBRUSH)SelectObject(dc_tr, br_sp);
        HPEN old_sp_p = (HPEN)SelectObject(dc_tr, pen_sp);
        RoundRect(dc_tr, rc_space_badge.left, rc_space_badge.top, rc_space_badge.right, rc_space_badge.bottom, 4, 4);
        SelectObject(dc_tr, old_sp_b);
        SelectObject(dc_tr, old_sp_p);
        DeleteObject(br_sp);
        DeleteObject(pen_sp);

        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, is_dark ? (eff.is_space ? RGB(230, 195, 255) : RGB(190, 160, 230))
                                    : (eff.is_space ? RGB(100, 25, 175) : RGB(120, 60, 180)));
        DrawTextA(dc_tr, " * Scrolling Nebula (space)", -1, &rc_space_badge, DT_SINGLELINE | DT_CENTER | DT_VCENTER);

        /* Separator 3 */
        MoveToEx(dc_tr, 8, sep3_y + sy, NULL);
        LineTo(dc_tr, tr_w - 8, sep3_y + sy);

        /* Row 5: Level Summary & Objects Info */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, th->text_accent_blue);
        RECT rc_lbl_sum = { 8, sum_y + sy, tr_w - 8, sum_y + 18 + sy };
        DrawTextA(dc_tr, "Level Objects & Elements:", -1, &rc_lbl_sum, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

        struct {
            const char *label;
            char val[64];
        } info_items[8];

        if (g_has_frog) {
            snprintf(info_items[0].val, sizeof(info_items[0].val), "X: %d, Y: %d", eff_fgx, eff_fgy);
        } else {
            snprintf(info_items[0].val, sizeof(info_items[0].val), "Not Placed");
        }
        info_items[0].label = "Frog Center:";

        if (eff.is_skin_mode && vis_coins != g_treasure_point_count) {
            snprintf(info_items[1].val, sizeof(info_items[1].val), "%d / %d", vis_coins, g_treasure_point_count);
        } else {
            snprintf(info_items[1].val, sizeof(info_items[1].val), "%d", g_treasure_point_count);
        }
        info_items[1].label = "Treasure Coins:";

        snprintf(info_items[2].val, sizeof(info_items[2].val), "%d / 10 paths", g_path_count);
        info_items[2].label = "Curve Tracks:";

        if (eff.is_skin_mode && vis_cutouts != g_cutout_count) {
            snprintf(info_items[3].val, sizeof(info_items[3].val), "%d / %d tunnels", vis_cutouts, g_cutout_count);
        } else {
            snprintf(info_items[3].val, sizeof(info_items[3].val), "%d tunnels", g_cutout_count);
        }
        info_items[3].label = "Cutouts:";

        if (eff.is_skin_mode && vis_sprites != g_sprite_count) {
            snprintf(info_items[4].val, sizeof(info_items[4].val), "%d / %d objects", vis_sprites, g_sprite_count);
        } else {
            snprintf(info_items[4].val, sizeof(info_items[4].val), "%d objects", g_sprite_count);
        }
        info_items[4].label = "Sprites:";

        snprintf(info_items[5].val, sizeof(info_items[5].val), "%d x %d px", g_canvas_w, g_canvas_h);
        info_items[5].label = "Canvas Size:";

        snprintf(info_items[6].val, sizeof(info_items[6].val), "%s", eff_bg_name);
        info_items[6].label = "Background:";

        {
            char prog_id[64];
            int eff_paths = (g_path_count > 0) ? g_path_count : 1;
            get_level_progression_id(eff_paths, g_level_difficulty, prog_id, sizeof(prog_id));
            snprintf(info_items[7].val, sizeof(info_items[7].val), "%s", prog_id);
            info_items[7].label = "Progression:";
        }

        int cur_info_y = sum_y + 22 + sy;
        for (int i = 0; i < 8; ++i) {
            SelectObject(dc_tr, g_font_primary_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_k = { 10, cur_info_y, 115, cur_info_y + 18 };
            DrawTextA(dc_tr, info_items[i].label, -1, &rc_k, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            SelectObject(dc_tr, g_font_mono_bold);
            SetTextColor(dc_tr, th->text_primary);
            RECT rc_v = { 118, cur_info_y, tr_w - 10, cur_info_y + 18 };
            DrawTextA(dc_tr, info_items[i].val, -1, &rc_v, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_PATH_ELLIPSIS);

            cur_info_y += 20;
        }

        /* Separator 4 */
        MoveToEx(dc_tr, 8, sep4_y + sy, NULL);
        LineTo(dc_tr, tr_w - 8, sep4_y + sy);

        /* Section: Developer Attributes (Testing Kit) */
        SelectObject(dc_tr, g_font_primary_bold);
        SetTextColor(dc_tr, is_dark ? RGB(235, 160, 45) : RGB(195, 105, 15));
        RECT rc_lbl_dev = { 8, dev_y + sy, tr_w - 8, dev_y + 16 + sy };
        char dev_hdr[128];
        if (eff.is_skin_mode) {
            snprintf(dev_hdr, sizeof(dev_hdr), "Developer Attributes [%s]:", g_active_edit_variant);
        } else {
            snprintf(dev_hdr, sizeof(dev_hdr), "Developer Attributes (Testing Kit):");
        }
        DrawTextA(dc_tr, dev_hdr, -1, &rc_lbl_dev, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_sub_dev = { 8, dev_y + 16 + sy, tr_w - 8, dev_y + 30 + sy };
        DrawTextA(dc_tr, eff.is_skin_mode ? "Overrides saved only for this skin" : "Optional variables for testing in Zuma", -1, &rc_sub_dev, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        /* Dev Item 0: drawcurve */
        int y0 = dev_items[0] + sy;
        draw_hud_checkbox(dc_tr, 8, y0 + 3, eff.has_drawcurve, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_drawcurve ? th->text_primary : th->text_secondary);
        RECT rc_lbl_dc = { 26, y0 + 2, 110, y0 + 18 };
        DrawTextA(dc_tr, "drawcurve", -1, &rc_lbl_dc, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_sub_dc = { 112, y0 + 2, tr_w - 8, y0 + 18 };
        DrawTextA(dc_tr, "(draw curve rail)", -1, &rc_sub_dc, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        /* Dev Item 1: drawtunnels */
        int y1 = dev_items[1] + sy;
        draw_hud_checkbox(dc_tr, 8, y1 + 3, eff.has_drawtunnels, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_drawtunnels ? th->text_primary : th->text_secondary);
        RECT rc_lbl_dt = { 26, y1 + 2, 110, y1 + 18 };
        DrawTextA(dc_tr, "drawtunnels", -1, &rc_lbl_dt, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_sub_dt = { 112, y1 + 2, tr_w - 8, y1 + 18 };
        DrawTextA(dc_tr, "(draw tunnels)", -1, &rc_sub_dt, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        /* Dev Item 2: curvecolor */
        int y2 = dev_items[2] + sy;
        draw_hud_checkbox(dc_tr, 8, y2 + 3, eff.has_curvecolor, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_curvecolor ? th->text_primary : th->text_secondary);
        RECT rc_lbl_cc = { 26, y2 + 2, tr_w - 88, y2 + 18 };
        DrawTextA(dc_tr, "curvecolor:", -1, &rc_lbl_cc, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_cc_box = { tr_w - 82, y2, tr_w - 8, y2 + 22 };
        FillRect(dc_tr, &rc_cc_box, br_input);
        FrameRect(dc_tr, &rc_cc_box, br_border);
        if (!eff.has_curvecolor) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_cc_txt = { tr_w - 80, y2 + 1, tr_w - 10, y2 + 21 };
            DrawTextA(dc_tr, eff.curvecolor, -1, &rc_cc_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_dev_curvecolor, eff.has_curvecolor,
            rc_tr.left + tr_w - 81, rc_tr.top + y2 + 1, 72, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Dev Item 3: bgcolor */
        int y3 = dev_items[3] + sy;
        draw_hud_checkbox(dc_tr, 8, y3 + 3, eff.has_bgcolor, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_bgcolor ? th->text_primary : th->text_secondary);
        RECT rc_lbl_bg = { 26, y3 + 2, tr_w - 88, y3 + 18 };
        DrawTextA(dc_tr, "bgcolor:", -1, &rc_lbl_bg, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_bg_box = { tr_w - 82, y3, tr_w - 8, y3 + 22 };
        FillRect(dc_tr, &rc_bg_box, br_input);
        FrameRect(dc_tr, &rc_bg_box, br_border);
        if (!eff.has_bgcolor) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_bg_txt = { tr_w - 80, y3 + 1, tr_w - 10, y3 + 21 };
            DrawTextA(dc_tr, eff.bgcolor, -1, &rc_bg_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_dev_bgcolor, eff.has_bgcolor,
            rc_tr.left + tr_w - 81, rc_tr.top + y3 + 1, 72, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Dev Item 4: destroyall */
        int y4 = dev_items[4] + sy;
        draw_hud_checkbox(dc_tr, 8, y4 + 3, eff.has_destroyall, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_destroyall ? th->text_primary : th->text_secondary);
        RECT rc_lbl_da = { 26, y4 + 2, 110, y4 + 18 };
        DrawTextA(dc_tr, "destroyall", -1, &rc_lbl_da, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        SelectObject(dc_tr, g_font_primary_regular);
        SetTextColor(dc_tr, th->text_secondary);
        RECT rc_sub_da = { 112, y4 + 2, tr_w - 8, y4 + 18 };
        DrawTextA(dc_tr, "(explode on clear)", -1, &rc_sub_da, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        /* Dev Item 5: huerot */
        int y5 = dev_items[5] + sy;
        draw_hud_checkbox(dc_tr, 8, y5 + 3, eff.has_huerot, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_huerot ? th->text_primary : th->text_secondary);
        RECT rc_lbl_hr = { 26, y5 + 2, tr_w - 76, y5 + 18 };
        DrawTextA(dc_tr, "huerot (deg):", -1, &rc_lbl_hr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_hr_box = { tr_w - 70, y5, tr_w - 8, y5 + 22 };
        FillRect(dc_tr, &rc_hr_box, br_input);
        FrameRect(dc_tr, &rc_hr_box, br_border);
        if (!eff.has_huerot) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_hr_txt = { tr_w - 68, y5 + 1, tr_w - 10, y5 + 21 };
            char hr_buf[32];
            snprintf(hr_buf, sizeof(hr_buf), "%.1f", eff.huerot);
            DrawTextA(dc_tr, hr_buf, -1, &rc_hr_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_dev_huerot, eff.has_huerot,
            rc_tr.left + tr_w - 69, rc_tr.top + y5 + 1, 60, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Dev Item 6: treasurefreq */
        int y6 = dev_items[6] + sy;
        draw_hud_checkbox(dc_tr, 8, y6 + 3, eff.has_treasurefreq, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_treasurefreq ? th->text_primary : th->text_secondary);
        RECT rc_lbl_tf = { 26, y6 + 2, tr_w - 76, y6 + 18 };
        DrawTextA(dc_tr, "treasurefreq:", -1, &rc_lbl_tf, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_tf_box = { tr_w - 70, y6, tr_w - 8, y6 + 22 };
        FillRect(dc_tr, &rc_tf_box, br_input);
        FrameRect(dc_tr, &rc_tf_box, br_border);
        if (!eff.has_treasurefreq) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_tf_txt = { tr_w - 68, y6 + 1, tr_w - 10, y6 + 21 };
            char tf_buf[32];
            snprintf(tf_buf, sizeof(tf_buf), "%d", eff.treasurefreq);
            DrawTextA(dc_tr, tf_buf, -1, &rc_tf_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_dev_treasurefreq, eff.has_treasurefreq,
            rc_tr.left + tr_w - 69, rc_tr.top + y6 + 1, 60, 20,
            rc_tr.top + 23, rc_tr.bottom);

        /* Dev Item 7: partime */
        int y7 = dev_items[7] + sy;
        draw_hud_checkbox(dc_tr, 8, y7 + 3, eff.has_partime, is_dark, th->text_accent_blue);
        SelectObject(dc_tr, g_font_mono_bold);
        SetTextColor(dc_tr, eff.has_partime ? th->text_primary : th->text_secondary);
        RECT rc_lbl_pt = { 26, y7 + 2, tr_w - 76, y7 + 18 };
        DrawTextA(dc_tr, "partime (sec):", -1, &rc_lbl_pt, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        RECT rc_pt_box = { tr_w - 70, y7, tr_w - 8, y7 + 22 };
        FillRect(dc_tr, &rc_pt_box, br_input);
        FrameRect(dc_tr, &rc_pt_box, br_border);
        if (!eff.has_partime) {
            SelectObject(dc_tr, g_font_mono_regular);
            SetTextColor(dc_tr, th->text_secondary);
            RECT rc_pt_txt = { tr_w - 68, y7 + 1, tr_w - 10, y7 + 21 };
            char pt_buf[32];
            snprintf(pt_buf, sizeof(pt_buf), "%d", eff.partime);
            DrawTextA(dc_tr, pt_buf, -1, &rc_pt_txt, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        position_hud_edit_control(g_edit_dev_partime, eff.has_partime,
            rc_tr.left + tr_w - 69, rc_tr.top + y7 + 1, 60, 20,
            rc_tr.top + 23, rc_tr.bottom);

        DeleteObject(br_input);
        DeleteObject(br_border);
        SelectObject(dc_tr, old_sep);
        DeleteObject(sep_pen);

        SelectClipRgn(dc_tr, NULL);
        DeleteObject(clip_tr);

        int track_y, track_h, thumb_y, thumb_h;
        if (get_preview_hud_scroll_geometry(work_h, &track_y, &track_h, &thumb_y, &thumb_h)) {
            int track_x = tr_w - 6;
            int track_w = 3;
            COLORREF track_col = is_dark ? RGB(38, 44, 58) : RGB(218, 224, 235);
            HBRUSH tr_br = CreateSolidBrush(track_col);
            RECT rc_sb = { track_x, track_y, track_x + track_w, track_y + track_h };
            FillRect(dc_tr, &rc_sb, tr_br);
            DeleteObject(tr_br);

            COLORREF thumb_col;
            if (is_dark) {
                thumb_col = (g_is_dragging_prev_info_thumb || g_is_dragging_prev_info_bg) ? RGB(170, 178, 195) : RGB(90, 96, 110);
            } else {
                thumb_col = (g_is_dragging_prev_info_thumb || g_is_dragging_prev_info_bg) ? RGB(95, 102, 115) : RGB(175, 180, 190);
            }
            HBRUSH th_br = CreateSolidBrush(thumb_col);
            HPEN th_pen = CreatePen(PS_SOLID, 1, thumb_col);
            HPEN old_th_p = (HPEN)SelectObject(dc_tr, th_pen);
            HBRUSH old_th_b = (HBRUSH)SelectObject(dc_tr, th_br);
            RoundRect(dc_tr, track_x, thumb_y, track_x + track_w, thumb_y + thumb_h, 3, 3);
            SelectObject(dc_tr, old_th_b);
            SelectObject(dc_tr, old_th_p);
            DeleteObject(th_br);
            DeleteObject(th_pen);
        }
    }

    s_preview_tr_cache.state_hash = state_hash;
    s_preview_tr_cache.valid = true;
    blit_hud_surface(mem_dc, rc_tr.left, rc_tr.top, tr_w, tr_h, dc_tr, alpha_tr);
}

void get_map_attr_item_info(MapAttrHoverItem item, const char **out_title, const char **out_tag, const char **out_desc, const char **out_status) {
    switch (item) {
        case MAP_ATTR_HOVER_BALL_SPEED:
            if (out_title) *out_title = "BallSpeed (Rolling Balls)";
            if (out_tag)   *out_tag   = "speed | Wheel / Shift 5x";
            if (out_desc)  *out_desc  = "Adjusts live Show Rolling Balls speed using Zuma.exe's 100 Hz waypoint clock (e.g. 0.50 = Stage 1, 1.00 = 100 wp/s). Scroll MouseWheel over the box with decade scaling (hold Shift for 5x fast stepping) or type directly. Physical ball rolling matches ZuCompleluxe.";
            if (out_status)*out_status= "BallSpeed: Scroll MouseWheel for decade steps (Shift 5x) or type directly.";
            break;
        case MAP_ATTR_HOVER_TITLE:
            if (out_title) *out_title = "Level Title (dispname)";
            if (out_tag)   *out_tag   = "[Visual Display / UI]";
            if (out_desc)  *out_desc  = "Display name shown on the stage screen, level banner, and pause menu in Zuma Deluxe. Stored as dispname in levels.xml.";
            if (out_status)*out_status= "Level Title (dispname): Display name of the level in Zuma Deluxe UI.";
            break;
        case MAP_ATTR_HOVER_SKULLROT:
            if (out_title) *out_title = "Skull Rotation (skullrot)";
            if (out_tag)   *out_tag   = "Checkbox: Fixed vs Auto | Wheel: 1 / Shift: 15 / Ctrl: 45 deg";
            if (out_desc)  *out_desc  = "Zuma Deluxe skull pit angle (skullrot). Unchecked = Auto (follows incoming track tangent); Checked = fixed angle in degrees (0.0..359.9, type or scroll MouseWheel). Curves with ZR Path Difficulty enabled override this with their own ZR Skull Angle.";
            if (out_status)*out_status= "Skull Rotation (skullrot): Unchecked = Auto (track tangent); Checked = fixed degrees (Wheel 1 / Shift 15 / Ctrl 45).";
            break;
        case MAP_ATTR_HOVER_SPACE:
            if (out_title) *out_title = "Scrolling Nebula (space)";
            if (out_tag)   *out_tag   = "[Cosmic Mode - Warning]";
            if (out_desc)  *out_desc  = "Converts level to Zuma's procedural scrolling nebula background. Renders 1,000 real-time stars and drifting nebula clouds. WARNING: Static background, bgcolor, and static cutout layers will be bypassed!";
            if (out_status)*out_status= "Scrolling Nebula (space): Procedural 1,000 stars & scrolling nebula background (bypasses static background).";
            break;
        case MAP_ATTR_HOVER_FROG:
            if (out_title) *out_title = "Frog Shooter Center (gx, gy)";
            if (out_tag)   *out_tag   = "[Player Origin]";
            if (out_desc)  *out_desc  = "Coordinates of the rotating frog shooter placed on the canvas. Determines where the player aims and shoots balls.";
            if (out_status)*out_status= "Frog Center: Rotating frog shooter origin coordinates (gx, gy).";
            break;
        case MAP_ATTR_HOVER_COIN:
            if (out_title) *out_title = "Treasure Coins (<TreasurePoint>)";
            if (out_tag)   *out_tag   = "[Bonus Collectibles]";
            if (out_desc)  *out_desc  = "Spawn locations for bonus gold coins in Zuma Deluxe. Hit coins during gameplay for 500 bonus points and quick meter charge.";
            if (out_status)*out_status= "Treasure Coins: Bonus coin spawn locations for score and meter charge.";
            break;
        case MAP_ATTR_HOVER_TRACKS:
            if (out_title) *out_title = "Curve Tracks (curve, curve1..9)";
            if (out_tag)   *out_tag   = "[Ball Path Rails - 10 Tracks]";
            if (out_desc)  *out_desc  = "Defines the Bezier path rails traveled by ball chains. ZuPather supports 1 to 10 tracks per level (curve, curve1..curve9).";
            if (out_status)*out_status= "Curve Tracks: Bezier path rails traveled by ball chains (1 to 10 tracks, curve..curve9).";
            break;
        case MAP_ATTR_HOVER_CUTOUTS:
            if (out_title) *out_title = "Tunnels (<Cutout>)";
            if (out_tag)   *out_tag   = "[Visual Obstruction]";
            if (out_desc)  *out_desc  = "Tunnel overlays that balls roll beneath. Drawn with priority layering so balls pass invisibly underneath them.";
            if (out_status)*out_status= "Cutouts: Tunnel overlays where balls roll underneath.";
            break;
        case MAP_ATTR_HOVER_SPRITES:
            if (out_title) *out_title = "Sprites (<Sprite>)";
            if (out_tag)   *out_tag   = "[Decorative Graphic]";
            if (out_desc)  *out_desc  = "Static decorative backdrop objects placed above or below ball tracks using priority layering.";
            if (out_status)*out_status= "Sprites: Decorative objects placed in the level scene.";
            break;
        case MAP_ATTR_HOVER_CANVAS_SIZE:
            if (out_title) *out_title = "Canvas Dimensions";
            if (out_tag)   *out_tag   = "[Resolution]";
            if (out_desc)  *out_desc  = "Target resolution of the level map (standard 640x480 for Zuma Deluxe, or upscaled HD resolution).";
            if (out_status)*out_status= "Canvas Dimensions: Native resolution of this level layout.";
            break;
        case MAP_ATTR_HOVER_BACKGROUND:
            if (out_title) *out_title = "Background Graphic (image)";
            if (out_tag)   *out_tag   = "[Level Backdrop]";
            if (out_desc)  *out_desc  = "Primary backdrop image loaded from levels/<id>/<image> by Zuma Deluxe.";
            if (out_status)*out_status= "Background Graphic: Primary backdrop image for this level.";
            break;
        case MAP_ATTR_HOVER_PROGRESSION:
            if (out_title) *out_title = "Level Progression (<LevelProgression>)";
            if (out_tag)   *out_tag   = "[Speed & Difficulty Tuning]";
            if (out_desc)  *out_desc  = level_difficulty_get_description(g_level_difficulty);
            if (out_status)*out_status= "Level Progression: Speed, ball count, repeat, and difficulty progression curve.";
            break;
        case MAP_ATTR_HOVER_DRAWCURVE:
            if (out_title) *out_title = "Draw Curve (drawcurve)";
            if (out_tag)   *out_tag   = "[Developer Testing Kit]";
            if (out_desc)  *out_desc  = "When true, Zuma Deluxe renders debug lines along the curve track rails during gameplay.";
            if (out_status)*out_status= "drawcurve: Developer flag to draw debug rail lines along the track.";
            break;
        case MAP_ATTR_HOVER_DRAWTUNNELS:
            if (out_title) *out_title = "Draw Tunnels (drawtunnels)";
            if (out_tag)   *out_tag   = "[Developer Testing Kit]";
            if (out_desc)  *out_desc  = "When true, Zuma Deluxe renders debug wireframe outline boxes over all tunnel cutout areas.";
            if (out_status)*out_status= "drawtunnels: Developer flag to draw wireframe boxes over tunnel cutouts.";
            break;
        case MAP_ATTR_HOVER_CURVECOLOR:
            if (out_title) *out_title = "Curve Color (curvecolor)";
            if (out_tag)   *out_tag   = "Wheel: Cycle Palette | Shift: 4x";
            if (out_desc)  *out_desc  = "Hex color code (e.g. 0x00FF00) used by Zuma Deluxe to tint debug curve rail lines when drawcurve is active. Scroll MouseWheel to cycle colors (Shift for 4x) or type a hex code.";
            if (out_status)*out_status= "curvecolor: Scroll MouseWheel to cycle palette (Shift 4x) or type hex color.";
            break;
        case MAP_ATTR_HOVER_BGCOLOR:
            if (out_title) *out_title = "Background Color (bgcolor)";
            if (out_tag)   *out_tag   = "Wheel: Cycle Palette | Shift: 4x";
            if (out_desc)  *out_desc  = "Fallback solid hex color (e.g. 0x000000) filled behind the level graphics in Zuma Deluxe. Scroll MouseWheel to cycle colors (Shift for 4x) or type a hex code.";
            if (out_status)*out_status= "bgcolor: Scroll MouseWheel to cycle palette (Shift 4x) or type hex background color.";
            break;
        case MAP_ATTR_HOVER_DESTROYALL:
            if (out_title) *out_title = "Destroy All Balls (destroyall)";
            if (out_tag)   *out_tag   = "[Developer Testing Kit]";
            if (out_desc)  *out_desc  = "When true, all remaining balls instantly explode in a celebration blast upon level clear instead of rolling out.";
            if (out_status)*out_status= "destroyall: Explodes all balls instantly upon level clear.";
            break;
        case MAP_ATTR_HOVER_HUEROT:
            if (out_title) *out_title = "Hue Rotation (huerot)";
            if (out_tag)   *out_tag   = "Wheel: 1 | Shift: 15 | Ctrl: 45 deg";
            if (out_desc)  *out_desc  = "Rotates the color hue of the background graphic continuously in degrees during gameplay. Scroll MouseWheel (Shift 15 / Ctrl 45) or type directly.";
            if (out_status)*out_status= "huerot: Type or Scroll MouseWheel (Shift 15 / Ctrl 45 deg).";
            break;
        case MAP_ATTR_HOVER_TREASUREFREQ:
            if (out_title) *out_title = "Treasure Frequency (treasurefreq)";
            if (out_tag)   *out_tag   = "Wheel: 50 | Shift: 250 | Ctrl: 1000";
            if (out_desc)  *out_desc  = "Interval in game frames between coin / treasure spawns on the level's designated treasure points. Scroll MouseWheel (Shift 5x / Ctrl 20x) or type directly.";
            if (out_status)*out_status= "treasurefreq: Type or Scroll MouseWheel (50 / Shift 250 / Ctrl 1000 frames).";
            break;
        case MAP_ATTR_HOVER_PARTIME:
            if (out_title) *out_title = "Target Par Time (partime)";
            if (out_tag)   *out_tag   = "Wheel: 5 | Shift: 30 | Ctrl: 60 sec";
            if (out_desc)  *out_desc  = "Target completion time in seconds (e.g. 120 = 2 min). Beating the level under this time awards an 'Ace Time' bonus and achievements in Zuma Deluxe. Scroll MouseWheel (Shift 30s / Ctrl 60s) or type directly.";
            if (out_status)*out_status= "partime: Type or Scroll MouseWheel (5 / Shift 30 / Ctrl 60 sec).";
            break;
        default:
            if (out_title) *out_title = NULL;
            if (out_tag)   *out_tag   = NULL;
            if (out_desc)  *out_desc  = NULL;
            if (out_status)*out_status= NULL;
            break;
    }
}

const char *get_map_attr_hover_status(MapAttrHoverItem item) {
    const char *status = NULL;
    get_map_attr_item_info(item, NULL, NULL, NULL, &status);
    return status;
}

MapAttrHoverItem hit_test_map_attr_hover(int rel_x, int rel_y, int tr_w, int *out_anchor_y) {
    if (out_anchor_y) *out_anchor_y = rel_y;
    int content_y = rel_y + g_hud_preview_info_scroll_y;
    int sy = -g_hud_preview_info_scroll_y;

    if (rel_x < 6 || rel_x > tr_w - 6) return MAP_ATTR_HOVER_NONE;

    int box_y, skull_y, space_y, sep3_y, sum_y, sep4_y, dev_y, dev_items[8];
    get_map_attr_hud_layout(&box_y, &skull_y, &space_y, &sep3_y, &sum_y, &sep4_y, &dev_y, dev_items, NULL);

    /* BallSpeed (Rolling Balls): MAP_ATTR_BALLSPEED_Y - 2 .. + 24 */
    if (content_y >= MAP_ATTR_BALLSPEED_Y - 2 && content_y <= MAP_ATTR_BALLSPEED_Y + 24) {
        if (out_anchor_y) *out_anchor_y = MAP_ATTR_BALLSPEED_Y + 11 + sy;
        return MAP_ATTR_HOVER_BALL_SPEED;
    }

    /* Level Title: from (box_y - 20) to (box_y + 24) */
    if (content_y >= box_y - 20 && content_y <= box_y + 24) {
        if (out_anchor_y) *out_anchor_y = box_y + 12 + sy;
        return MAP_ATTR_HOVER_TITLE;
    }

    /* Skull Rotation: skull_y to skull_y + 22 */
    if (content_y >= skull_y && content_y <= skull_y + 22) {
        if (out_anchor_y) *out_anchor_y = skull_y + 11 + sy;
        return MAP_ATTR_HOVER_SKULLROT;
    }

    /* Space: space_y to space_y + 24 */
    if (content_y >= space_y && content_y <= space_y + 24) {
        if (out_anchor_y) *out_anchor_y = space_y + 12 + sy;
        return MAP_ATTR_HOVER_SPACE;
    }

    /* Summary items: sum_y + 22 onwards, 8 items of 20px each */
    int cur_info_y = sum_y + 22;
    for (int i = 0; i < 8; ++i) {
        if (content_y >= cur_info_y && content_y <= cur_info_y + 18) {
            if (out_anchor_y) *out_anchor_y = cur_info_y + 9 + sy;
            switch (i) {
                case 0: return MAP_ATTR_HOVER_FROG;
                case 1: return MAP_ATTR_HOVER_COIN;
                case 2: return MAP_ATTR_HOVER_TRACKS;
                case 3: return MAP_ATTR_HOVER_CUTOUTS;
                case 4: return MAP_ATTR_HOVER_SPRITES;
                case 5: return MAP_ATTR_HOVER_CANVAS_SIZE;
                case 6: return MAP_ATTR_HOVER_BACKGROUND;
                case 7: return MAP_ATTR_HOVER_PROGRESSION;
            }
        }
        cur_info_y += 20;
    }

    /* Dev items 0..7 */
    if (content_y >= dev_items[0] && content_y <= dev_items[0] + 20) {
        if (out_anchor_y) *out_anchor_y = dev_items[0] + 10 + sy;
        return MAP_ATTR_HOVER_DRAWCURVE;
    }
    if (content_y >= dev_items[1] && content_y <= dev_items[1] + 20) {
        if (out_anchor_y) *out_anchor_y = dev_items[1] + 10 + sy;
        return MAP_ATTR_HOVER_DRAWTUNNELS;
    }
    if (content_y >= dev_items[2] && content_y <= dev_items[2] + 22) {
        if (out_anchor_y) *out_anchor_y = dev_items[2] + 11 + sy;
        return MAP_ATTR_HOVER_CURVECOLOR;
    }
    if (content_y >= dev_items[3] && content_y <= dev_items[3] + 22) {
        if (out_anchor_y) *out_anchor_y = dev_items[3] + 11 + sy;
        return MAP_ATTR_HOVER_BGCOLOR;
    }
    if (content_y >= dev_items[4] && content_y <= dev_items[4] + 20) {
        if (out_anchor_y) *out_anchor_y = dev_items[4] + 10 + sy;
        return MAP_ATTR_HOVER_DESTROYALL;
    }
    if (content_y >= dev_items[5] && content_y <= dev_items[5] + 22) {
        if (out_anchor_y) *out_anchor_y = dev_items[5] + 11 + sy;
        return MAP_ATTR_HOVER_HUEROT;
    }
    if (content_y >= dev_items[6] && content_y <= dev_items[6] + 22) {
        if (out_anchor_y) *out_anchor_y = dev_items[6] + 11 + sy;
        return MAP_ATTR_HOVER_TREASUREFREQ;
    }
    if (content_y >= dev_items[7] && content_y <= dev_items[7] + 22) {
        if (out_anchor_y) *out_anchor_y = dev_items[7] + 11 + sy;
        return MAP_ATTR_HOVER_PARTIME;
    }

    return MAP_ATTR_HOVER_NONE;
}

void render_hud_floating_tooltip_ex(HDC mem_dc, const RECT *rc_anchor, int client_w, bool anchor_below, const ThemeColors *th,
                                    const char *title, const char *tag, const char *desc, int anchor_y) {
    if (!mem_dc || !rc_anchor || !th || !title || !desc) return;

    int card_w = 272;
    int card_pad = 10;
    HFONT old_f = (HFONT)SelectObject(mem_dc, g_font_primary_bold);

    /* Grow card_w dynamically for longer titles or mono shortcut tags */
    RECT rc_mw = { 0, 0, 1000, 100 };
    DrawTextA(mem_dc, title, -1, &rc_mw, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    int w_title = rc_mw.right - rc_mw.left;
    int w_tag = 0;
    bool has_tag = (tag && tag[0] != '\0');
    if (has_tag) {
        SelectObject(mem_dc, g_font_mono_bold);
        RECT rc_tw = { 0, 0, 1000, 100 };
        DrawTextA(mem_dc, tag, -1, &rc_tw, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        w_tag = rc_tw.right - rc_tw.left;
    }
    int needed = (w_title > w_tag) ? w_title : w_tag;
    if (needed + card_pad * 2 + 4 > card_w) card_w = needed + card_pad * 2 + 4;
    if (card_w > 316) card_w = 316;
    if (!anchor_below && rc_anchor->left > 290 && rc_anchor->left - card_w - 10 < 10) {
        card_w = rc_anchor->left - 20;
        if (card_w < 272) card_w = 272;
    }
    int text_w = card_w - (card_pad * 2);

    /* Measure tag height (wrapping if still wider than text_w) */
    int tag_h = 0;
    if (has_tag) {
        SelectObject(mem_dc, g_font_mono_bold);
        RECT rc_tc = { 0, 0, text_w, 1000 };
        DrawTextA(mem_dc, tag, -1, &rc_tc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        tag_h = rc_tc.bottom - rc_tc.top;
        if (tag_h < 14) tag_h = 14;
    }

    /* Measure description height */
    SelectObject(mem_dc, g_font_primary_regular);
    RECT rc_calc = { 0, 0, text_w, 1000 };
    DrawTextA(mem_dc, desc, -1, &rc_calc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    int desc_h = rc_calc.bottom - rc_calc.top;

    int card_h = card_pad + 18 + 4 + (has_tag ? (tag_h + 4) : 0) + desc_h + card_pad;

    int card_x = 10;
    int card_y = TOOLBAR_HEIGHT + 6;
    if (anchor_below) {
        card_x = rc_anchor->left;
        if (client_w > 0 && card_x + card_w > client_w - 10) {
            card_x = client_w - card_w - 10;
        }
        if (card_x < 10) card_x = 10;
        card_y = TOOLBAR_HEIGHT + 6;
    } else {
        /* Anchor position: left of the HUD panel */
        card_x = rc_anchor->left - card_w - 10;
        if (card_x < 10) card_x = 10;

        int screen_anchor_y = rc_anchor->top + anchor_y;
        card_y = screen_anchor_y - card_h / 2;
        int min_y = rc_anchor->top + 6;
        int max_y = rc_anchor->bottom - card_h - 6;
        if (card_y > max_y) card_y = max_y;
        if (card_y < min_y) card_y = min_y;
    }

    /* Render card background and border */
    bool is_dark = (g_current_theme == THEME_DARK);
    COLORREF bg_col = is_dark ? RGB(26, 30, 40) : RGB(255, 255, 255);
    COLORREF bdr_col = is_dark ? RGB(80, 95, 120) : RGB(175, 185, 205);

    HBRUSH br_bg = CreateSolidBrush(bg_col);
    HPEN pen_bdr = CreatePen(PS_SOLID, 1, bdr_col);
    HBRUSH old_b = (HBRUSH)SelectObject(mem_dc, br_bg);
    HPEN old_p = (HPEN)SelectObject(mem_dc, pen_bdr);

    RoundRect(mem_dc, card_x, card_y, card_x + card_w, card_y + card_h, 6, 6);

    SelectObject(mem_dc, old_b);
    SelectObject(mem_dc, old_p);
    DeleteObject(br_bg);
    DeleteObject(pen_bdr);

    /* Draw Title */
    SetBkMode(mem_dc, TRANSPARENT);
    SelectObject(mem_dc, g_font_primary_bold);
    SetTextColor(mem_dc, is_dark ? RGB(245, 185, 60) : RGB(180, 95, 15));
    RECT rc_title = { card_x + card_pad, card_y + card_pad, card_x + card_w - card_pad, card_y + card_pad + 18 };
    DrawTextA(mem_dc, title, -1, &rc_title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);

    int cur_y = card_y + card_pad + 20;

    /* Draw Tag if present */
    if (has_tag) {
        SelectObject(mem_dc, g_font_mono_bold);
        SetTextColor(mem_dc, th->text_accent_blue);
        RECT rc_tag = { card_x + card_pad, cur_y, card_x + card_w - card_pad, cur_y + tag_h };
        DrawTextA(mem_dc, tag, -1, &rc_tag, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
        cur_y += tag_h + 4;
    }

    /* Draw Description */
    SelectObject(mem_dc, g_font_primary_regular);
    SetTextColor(mem_dc, th->text_primary);
    RECT rc_desc = { card_x + card_pad, cur_y, card_x + card_w - card_pad, cur_y + desc_h };
    DrawTextA(mem_dc, desc, -1, &rc_desc, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);

    SelectObject(mem_dc, old_f);
}

void render_hud_floating_tooltip(HDC mem_dc, const RECT *rc_tr, const ThemeColors *th,
                                 const char *title, const char *tag, const char *desc, int anchor_y) {
    render_hud_floating_tooltip_ex(mem_dc, rc_tr, 0, false, th, title, tag, desc, anchor_y);
}

void render_map_attr_tooltip(HDC mem_dc, int client_w, int work_h, const ThemeColors *th, MapAttrHoverItem hover_item, int anchor_y) {
    if (hover_item == MAP_ATTR_HOVER_NONE) return;
    const char *title = NULL, *tag = NULL, *desc = NULL, *status = NULL;
    get_map_attr_item_info(hover_item, &title, &tag, &desc, &status);
    if (!title || !desc) return;

    RECT rc_tr;
    get_top_right_preview_hud_rect(client_w, work_h, &rc_tr);
    render_hud_floating_tooltip(mem_dc, &rc_tr, th, title, tag, desc, anchor_y);
}

void render_hud_tool_tooltip(HDC mem_dc, int client_w, const ThemeColors *th) {
    if (!g_hud_tool_tooltip.active) return;
    render_hud_floating_tooltip_ex(
        mem_dc,
        &g_hud_tool_tooltip.panel_rc,
        client_w,
        g_hud_tool_tooltip.anchor_below,
        th,
        g_hud_tool_tooltip.title,
        g_hud_tool_tooltip.tag,
        g_hud_tool_tooltip.desc,
        g_hud_tool_tooltip.anchor_y
    );
}

static bool hud_fill_tooltip(HudHoverTooltip *out, const RECT *panel_rc, int anchor_y,
                             const char *title, const char *tag, const char *desc) {
    if (!out || !panel_rc || !title || !desc) return false;
    memset(out, 0, sizeof(*out));
    out->active = true;
    out->panel_rc = *panel_rc;
    out->anchor_y = anchor_y;
    snprintf(out->title, sizeof(out->title), "%s", title);
    if (tag) snprintf(out->tag, sizeof(out->tag), "%s", tag);
    snprintf(out->desc, sizeof(out->desc), "%s", desc);
    return true;
}

bool hit_test_hud_tool_tooltip(int mx, int my, int client_w, int work_h, HudHoverTooltip *out_tip) {
    if (!out_tip) return false;
    memset(out_tip, 0, sizeof(*out_tip));

    RECT rc_tr = { 0 };
    bool is_collapsed = false;
    int scroll_y = 0;

    enum {
        HUD_KIND_PREVIEW = 0,
        HUD_KIND_CANVAS,
        HUD_KIND_CURVE,
        HUD_KIND_OVERLAY,
        HUD_KIND_ELEMENT
    } kind = HUD_KIND_PREVIEW;

    if (g_mode_canvas && g_has_canvas) {
        kind = HUD_KIND_CANVAS;
        get_top_right_canvas_hud_rect(client_w, work_h, &rc_tr);
        is_collapsed = g_hud_canvas_collapsed;
        scroll_y = g_hud_canvas_tools_scroll_y;
    } else if (g_mode_curve) {
        kind = HUD_KIND_CURVE;
        get_top_right_hud_rect(client_w, work_h, &rc_tr);
        is_collapsed = g_hud_mode_collapsed;
        scroll_y = g_hud_attr_scroll_y;
    } else if (g_mode_overlay && g_has_canvas) {
        kind = HUD_KIND_OVERLAY;
        get_top_right_overlay_hud_rect(client_w, work_h, &rc_tr);
        is_collapsed = g_hud_overlay_collapsed;
        scroll_y = g_hud_overlay_tools_scroll_y;
    } else if (g_mode_element && g_has_canvas) {
        kind = HUD_KIND_ELEMENT;
        get_top_right_element_hud_rect(client_w, work_h, &rc_tr);
        is_collapsed = g_hud_element_collapsed;
        scroll_y = g_hud_element_tools_scroll_y;
    } else {
        if (!g_has_canvas) return false;
        kind = HUD_KIND_PREVIEW;
        get_top_right_preview_hud_rect(client_w, work_h, &rc_tr);
        is_collapsed = g_hud_preview_info_collapsed;
        scroll_y = g_hud_preview_info_scroll_y;
    }

    if (mx < rc_tr.left || mx > rc_tr.right || my < rc_tr.top || my > rc_tr.bottom) {
        return false;
    }

    int rel_x = mx - rc_tr.left;
    int rel_y = my - rc_tr.top;
    int tr_w = rc_tr.right - rc_tr.left;

    /* Header toggle applies to all 5 HUD panels */
    if (rel_y >= 0 && rel_y <= 24) {
        return hud_fill_tooltip(
            out_tip, &rc_tr, 13,
            is_collapsed ? "Expand Tools Panel" : "Collapse Tools Panel",
            "Shortcut: F2",
            "Show or hide the right-side tools/attributes panel to free more canvas workspace."
        );
    }

    if (is_collapsed || rel_x < 4 || rel_x > tr_w - 6) return false;

    int content_y = rel_y + scroll_y;
    int sy = -scroll_y;

    if (kind == HUD_KIND_PREVIEW) {
        if (content_y >= MAP_ATTR_VIEWS_HDR_Y + 18 && content_y < MAP_ATTR_VIEWS_HDR_Y + 18 + MAP_ATTR_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, MAP_ATTR_VIEWS_HDR_Y + 27 + sy,
                                    "Show Grid", "Shortcut: Ctrl+G",
                                    "Toggle the canvas coordinate grid overlay to assist with precise placement.");
        } else if (content_y >= MAP_ATTR_VIEWS_HDR_Y + 38 && content_y < MAP_ATTR_VIEWS_HDR_Y + 38 + MAP_ATTR_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, MAP_ATTR_VIEWS_HDR_Y + 47 + sy,
                                    "Show Rolling Balls", "Shortcut: Ctrl+L",
                                    "Simulate spheres rolling along your curve paths at the configured ball speed.");
        } else if (content_y >= MAP_ATTR_VIEWS_HDR_Y + 58 && content_y < MAP_ATTR_VIEWS_HDR_Y + 58 + MAP_ATTR_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, MAP_ATTR_VIEWS_HDR_Y + 67 + sy,
                                    "3D Rolling Balls", "Shortcut: Ctrl+Shift+D",
                                    "Render spheres with 3D rolling cel animation, drop shadows, and tangent-aligned rotation & Colorblind symbols.");
        } else if (content_y >= MAP_ATTR_VIEWS_HDR_Y + 78 && content_y < MAP_ATTR_VIEWS_HDR_Y + 78 + MAP_ATTR_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, MAP_ATTR_VIEWS_HDR_Y + 87 + sy,
                                    "Colorblind Mode", "Shortcut: Ctrl+Shift+N",
                                    "Overlay distinct geometric symbols on rolling spheres for accessibility (supported in ZuCompleluxe v0.7.3+).");
        } else if (content_y >= MAP_ATTR_VIEWS_HDR_Y + 98 && content_y < MAP_ATTR_VIEWS_HDR_Y + 98 + MAP_ATTR_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, MAP_ATTR_VIEWS_HDR_Y + 107 + sy,
                                    "Animate WebP & Spritesheet", "Shortcut: Ctrl+Shift+A",
                                    "Play or pause animated WebP layers, videos, and frame spritesheets in the live viewport.");
        }
        return false;
    }

    if (kind == HUD_KIND_CANVAS) {
        if (content_y >= CANVAS_HUD_VIEWS_HDR_Y + 18 && content_y < CANVAS_HUD_VIEWS_HDR_Y + 18 + CANVAS_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CANVAS_HUD_VIEWS_HDR_Y + 27 + sy,
                                    "Show Grid", "Shortcut: Ctrl+G",
                                    "Toggle the canvas coordinate grid overlay.");
        } else if (content_y >= CANVAS_HUD_VIEWS_HDR_Y + 38 && content_y < CANVAS_HUD_VIEWS_HDR_Y + 38 + CANVAS_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CANVAS_HUD_VIEWS_HDR_Y + 47 + sy,
                                    "Animate WebP & Spritesheet", "Shortcut: Ctrl+Shift+A",
                                    "Play or pause animated WebP, video, and spritesheet media on the canvas.");
        }

        int cv_off = CANVAS_HUD_TOOLS_TOP_Y - 26;
        int cv_cy = content_y - cv_off;
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;

        if (cv_cy >= 46 && cv_cy <= 70) {
            if (rel_x >= tr_w - 82 && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, 58 + cv_off + sy,
                                        "Apply Canvas Size", "Shortcut: Enter",
                                        "Resize the level canvas to the entered Width x Height and optionally scale/shift linked layers.");
            }
            return hud_fill_tooltip(out_tip, &rc_tr, 58 + cv_off + sy,
                                    "Canvas Width x Height", "Wheel: 1 | Shift: 10 | Ctrl: 100 px",
                                    "Enter or Scroll MouseWheel to resize Width / Height (hold Shift for 10px, Ctrl for 100px; standard Zuma is 640x480).");
        } else if (cv_cy >= 76 && cv_cy <= 124 && rel_x >= 8 && rel_x <= tr_w - 8) {
            return hud_fill_tooltip(out_tip, &rc_tr, 100 + cv_off + sy,
                                    "Canvas Resolution Preset", "Shortcut: Click Preset",
                                    "Instantly apply a standard Zuma or widescreen resolution (640x480, 800x600, 1200x675, or 1280x720).");
        } else if (cv_cy >= 150 && cv_cy <= 172) {
            if (rel_x >= 8 && rel_x <= mid_l) {
                return hud_fill_tooltip(out_tip, &rc_tr, 161 + cv_off + sy,
                                        "Set / Change Background", "Shortcut: Ctrl+B",
                                        "Browse and load a static or animated image/video as the level background layer.");
            } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, 161 + cv_off + sy,
                                        "Remove Background Image", "Shortcut: Ctrl+Shift+R",
                                        "Clear the current background graphic from this canvas project.");
            }
        } else if (cv_cy >= 198 && cv_cy <= 246 && rel_x >= 8 && rel_x <= tr_w - 8) {
            return hud_fill_tooltip(out_tip, &rc_tr, 222 + cv_off + sy,
                                    "Image Fit Behavior", "Canvas Resize Mode",
                                    "Choose how the background image scales when resizing the canvas: Original, Fit (Letterbox), Fill (Cover), or Stretch.");
        } else if (cv_cy >= 274 && cv_cy <= 354 && rel_x >= 8 && rel_x <= tr_w - 8) {
            return hud_fill_tooltip(out_tip, &rc_tr, 314 + cv_off + sy,
                                    "Image Alignment Anchor (3x3)", "Anchor Grid",
                                    "Choose which corner or edge stays anchored when changing canvas dimensions or cropping.");
        } else if (cv_cy >= 406 && cv_cy <= 428) {
            return hud_fill_tooltip(out_tip, &rc_tr, 417 + cv_off + sy,
                                    "Affect Elements on Resize", "Transform Option",
                                    "Include the Frog shooter and Treasure Coin coordinates when resizing or shifting the canvas.");
        } else if (cv_cy >= 432 && cv_cy <= 454) {
            return hud_fill_tooltip(out_tip, &rc_tr, 443 + cv_off + sy,
                                    "Affect Curve Paths on Resize", "Transform Option",
                                    "Include Bezier curve control points and path waypoints when transforming the canvas.");
        } else if (cv_cy >= 458 && cv_cy <= 480) {
            return hud_fill_tooltip(out_tip, &rc_tr, 469 + cv_off + sy,
                                    "Affect Overlays on Resize", "Transform Option",
                                    "Include Sprite, Cutout, and BackgroundAlpha layers when transforming the canvas.");
        }
        return false;
    }

    if (kind == HUD_KIND_ELEMENT) {
        if (content_y >= ELEMENT_HUD_VIEWS_HDR_Y + 18 && content_y < ELEMENT_HUD_VIEWS_HDR_Y + 18 + ELEMENT_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, ELEMENT_HUD_VIEWS_HDR_Y + 27 + sy,
                                    "Show Frog", "Shortcut: Ctrl+Shift+F",
                                    "Toggle visibility of the rotating Frog shooter on the canvas.");
        } else if (content_y >= ELEMENT_HUD_VIEWS_HDR_Y + 38 && content_y < ELEMENT_HUD_VIEWS_HDR_Y + 38 + ELEMENT_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, ELEMENT_HUD_VIEWS_HDR_Y + 47 + sy,
                                    "Show Coin", "Shortcut: Ctrl+Shift+T",
                                    "Toggle visibility of TreasurePoint coin spawn markers on the canvas.");
        } else if (content_y >= ELEMENT_HUD_VIEWS_HDR_Y + 58 && content_y < ELEMENT_HUD_VIEWS_HDR_Y + 58 + ELEMENT_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, ELEMENT_HUD_VIEWS_HDR_Y + 67 + sy,
                                    "Animate WebP & Spritesheet", "Shortcut: Ctrl+Shift+A",
                                    "Play or pause animated WebP, video, and spritesheet layers while editing elements.");
        }

        int top_y = ELEMENT_HUD_TOOLS_TOP_Y;
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;
        if (content_y >= top_y && content_y <= top_y + 22) {
            if (rel_x >= 8 && rel_x <= mid_l) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 11 + sy,
                                        "Place / Move Frog Shooter", "Shortcut: Ctrl+P",
                                        "Enter Frog placement mode. Click the canvas to set or relocate the player shooter (gx, gy).");
            } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 11 + sy,
                                        "Add Treasure Coin", "Shortcut: Ctrl+K",
                                        "Enter TreasurePoint placement mode. Right-click a coin on canvas to edit its properties or Delete.");
            }
        } else if (content_y >= top_y + 26 && content_y <= top_y + 48) {
            if (rel_x >= 8 && rel_x <= mid_l) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Frog Position Status", "Coords: gx, gy",
                                        "Current frog shooter center coordinates. Drag directly on canvas in Element Mode to move.");
            } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Treasure Coins Count", "XML: <TreasurePoint>",
                                        "Number of bonus coin spawn points defined in this level.");
            }
        }
        return false;
    }

    if (kind == HUD_KIND_CURVE) {
        if (content_y >= CURVE_HUD_VIEWS_HDR_Y + 18 && content_y < CURVE_HUD_VIEWS_HDR_Y + 18 + CURVE_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CURVE_HUD_VIEWS_HDR_Y + 27 + sy,
                                    "Show Curve", "Shortcut: Ctrl+Shift+V",
                                    "Toggle visibility of Bezier curve spline lines and control handles.");
        } else if (content_y >= CURVE_HUD_VIEWS_HDR_Y + 38 && content_y < CURVE_HUD_VIEWS_HDR_Y + 38 + CURVE_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CURVE_HUD_VIEWS_HDR_Y + 47 + sy,
                                    "Show Skull", "Shortcut: Ctrl+Shift+K",
                                    "Toggle visibility of the danger skull pit marker at the end of each path.");
        } else if (content_y >= CURVE_HUD_VIEWS_HDR_Y + 58 && content_y < CURVE_HUD_VIEWS_HDR_Y + 58 + CURVE_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CURVE_HUD_VIEWS_HDR_Y + 67 + sy,
                                    "Show Rolling Balls", "Shortcut: Ctrl+L",
                                    "Simulate spheres rolling along your curve paths to inspect spacing and priority layers.");
        } else if (content_y >= CURVE_HUD_VIEWS_HDR_Y + 78 && content_y < CURVE_HUD_VIEWS_HDR_Y + 78 + CURVE_HUD_VIEW_ROW_H) {
            return hud_fill_tooltip(out_tip, &rc_tr, CURVE_HUD_VIEWS_HDR_Y + 87 + sy,
                                    "3D Rolling Balls", "Shortcut: Ctrl+Shift+D",
                                    "Render spheres with 3D rolling cel animation, drop shadows, and tangent-aligned rotation & Colorblind symbols.");
        }

        int top_y = CURVE_HUD_TOOLS_TOP_Y;
        int mid_l = tr_w / 2 - 3;
        int mid_r = tr_w / 2 + 3;
        int sw_w  = (tr_w - 16) / CURVE_SUBMODE_COUNT;

        if (content_y >= top_y && content_y <= top_y + 22) {
            if (rel_x >= 8 && rel_x <= mid_l) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 11 + sy,
                                        "Import Curve Path", "Shortcut: Ctrl+Shift+I",
                                        "Import curve paths from Zuma Deluxe / Zuma's Revenge (.dat), Zuma Curve Editor (.txt), SVG, Illustrator (.ai/.eps), PSD, or Affinity (.af).");
            } else if (rel_x >= mid_r && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 11 + sy,
                                        "Export Curve Path", "Shortcut: Ctrl+Shift+E",
                                        "Export curve path(s) to Zuma Deluxe (.dat), Zuma's Revenge (.dat), Zuma Curve Editor (.txt), SVG, or Illustrator (.ai).");
            }
        } else if (content_y >= top_y + 26 && content_y <= top_y + 48) {
            int tab = -1;
            for (int m = 0; m < CURVE_SUBMODE_COUNT; ++m) {
                int tx0 = 8 + sw_w * m;
                int tx1 = (m == CURVE_SUBMODE_COUNT - 1) ? (tr_w - 8) : (8 + sw_w * (m + 1));
                if (rel_x >= tx0 && rel_x <= tx1) { tab = m; break; }
            }

            if (tab == 0) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Draw Submode", "Shortcut: Tab / Middle-Click",
                                        "Add, move, and sculpt Bezier waypoints and tangent handles on the curve track.");
            } else if (tab == 1) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Priority Submode", "Shortcut: Tab / Middle-Click",
                                        "Paint layer Z-priority spans (0..99) so rolling balls pass over or underneath cutouts and bridges.");
            } else if (tab == 2) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Tunnel Submode", "Shortcut: Tab / Middle-Click",
                                        "Paint tunnel spans where balls become unhittable by player shots and disappear under roofs.");
            } else if (tab == 3) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "Clump Submode", "Shortcut: Tab / Middle-Click",
                                        "Paint clump/spacing compression (-1.00..0..+1.00) or instant teleport jumps along curve spans.");
            } else if (tab == 4) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 37 + sy,
                                        "ZR Difficulty Submode", "Zuma's Revenge Only",
                                        "Optional Zuma's Revenge CurveDesc difficulty presets & attributes for .dat/.txt export (ignored by Zuma Deluxe).");
            }
        } else if (g_curve_submode == CURVE_SUBMODE_PRIORITY && content_y >= top_y + 52 && content_y <= top_y + 74) {
            int pm_x0 = 144;
            int pm_w = (tr_w - 8 - pm_x0 - 6) / 2;
            if (rel_x >= 82 && rel_x <= 138) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 63 + sy,
                                        "Brush Priority Value", "Enter / Wheel +/-",
                                        "Set the priority index (0..99) painted onto curve segments. Higher values render in front of lower-priority cutouts.");
            } else if (rel_x >= pm_x0 && rel_x <= pm_x0 + pm_w) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 63 + sy,
                                        "Decrease Priority (-)", "Step: -1",
                                        "Decrement the active curve priority brush value by 1.");
            } else if (rel_x >= pm_x0 + pm_w + 6 && rel_x <= tr_w - 8) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 63 + sy,
                                        "Increase Priority (+)", "Step: +1",
                                        "Increment the active curve priority brush value by 1.");
            }
        } else if (g_curve_submode == CURVE_SUBMODE_TUNNEL && content_y >= top_y + 52 && content_y <= top_y + 74) {
            return hud_fill_tooltip(out_tip, &rc_tr, top_y + 63 + sy,
                                    "Unhittable Track (Tunnel)", "Brush Value: t=\"1\"",
                                    "Toggle whether painting marks curve segments as unhittable tunnel zones (1) or normal hittable track (0).");
        } else if (g_curve_submode == CURVE_SUBMODE_CLAMP) {
            if (content_y >= top_y + 50 && content_y <= top_y + 70) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 60 + sy,
                                        "Clump / Spacing Slider", "Range: -1.00 to +1.00",
                                        "Adjust ball spacing density (-1 = 0px trap, 0 = 32px normal, +1 = teleport warp). Full >= 40.7px loose requires ZuCompleluxe v0.6.2+; Vanilla ZD & ZR cap continuous loose spacing at ~40.6-57.5px.");
            } else if (content_y >= top_y + 74 && content_y <= top_y + 94 && rel_x >= 78 && rel_x <= 142) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 84 + sy,
                                        "Ball Spacing Dist (px)", "Enter / Wheel +/-",
                                        "Type spacing in px (0 = trap, 32 = normal, inf/+1 = teleport warp). Full >= 40.7px loose requires ZuCompleluxe v0.6.2+; ZR supports +1.00 warp & <=~40.6-57.5px.");
            } else if (content_y >= top_y + 100 && content_y <= top_y + 120) {
                return hud_fill_tooltip(out_tip, &rc_tr, top_y + 110 + sy,
                                        "Clump Quick Presets [-1 / 0 / +1]", "Preset Values",
                                        "Jump immediately to -1.00 (0px clump trap), 0.00 (normal spacing), or +1.00 (teleport jump).");
            }
        } else if (g_curve_submode == CURVE_SUBMODE_DIFF) {
            ZupatherClayCurveDiffLayout clay;
            if (!get_curve_diff_clay_layout(&clay)) return false;
            POINT pt_c = { rel_x, content_y };

            if (PtInRect(&clay.rc_enable_row, pt_c) || PtInRect(&clay.rc_sub_note, pt_c)) {
                return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_enable_row.top + clay.rc_enable_row.bottom) / 2 + sy,
                                        "Enable ZR Path Difficulty", "Safeguard + Optional Metadata",
                                        "Store custom Zuma's Revenge CurveDesc difficulty parameters in .zupath / ZR .dat / .txt. Shows a confirmation safeguard when enabling; completely ignored by Zuma Deluxe.");
            } else if (PtInRect(&clay.rc_presets[0], pt_c) || PtInRect(&clay.rc_presets[1], pt_c) ||
                       PtInRect(&clay.rc_presets[2], pt_c) || PtInRect(&clay.rc_presets[3], pt_c)) {
                return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_presets[0].top + clay.rc_presets[0].bottom) / 2 + sy,
                                        "ZR Difficulty Presets", "Easy / Normal / Hard / Iron",
                                        "Apply reference presets modeled from shipped Zuma's Revenge levels: Zone 1 (Easy), Adventure (Normal), Heroic Frog (Hard), or Iron Frog.");
            }
            for (int ridx = 0; ridx < CLAY_CURVE_DIFF_ROW_COUNT; ++ridx) {
                if (PtInRect(&clay.rc_row_full[ridx], pt_c)) {
                    static const char *t_titles[CLAY_CURVE_DIFF_ROW_COUNT] = {
                        "Ball Speed (speed)", "Color Count (num_colors)", "Zuma Bar Target (score_target)",
                        "Color Repeat % (ball_repeat)", "Max Single Balls (max_single)", "Max Clump Size (max_clump_size)",
                        "Initial Fill % (start_distance)", "Danger Threshold (danger_distance)",
                        "Zuma Backtrack (zuma_back)", "Zuma Slow Duration (zuma_slow)",
                        "Slow Speed Divisor (slow_factor)", "Global Powerup Period", "Active Powerup Profile",
                        "Skull Angle (skull_rotation)"
                    };
                    static const char *t_descs[CLAY_CURVE_DIFF_ROW_COUNT] = {
                        "Base forward rolling speed along the curve in Zuma's Revenge (0.50 Easy, ~0.70 Normal, 0.85 Hard).",
                        "Number of distinct ball colors spawning on this curve (1..6). ZumasRevenge.exe ships 6 ball sprites and uses a fixed int[6] array at CurveMgr+0x15c without clamping > 6.",
                        "Score needed on this track to hit 'ZUMA!' and stop spawning new balls.",
                        "Percentage chance for consecutive balls of the same color to spawn (higher = easier chains).",
                        "Maximum single-color balls allowed before forced grouping (higher = harder singles, e.g. Heroic 8).",
                        "Maximum chain clump size spawned in a burst (smaller clumps mean harder Heroic play).",
                        "Initial percent of the track length already filled when the round begins (start_distance).",
                        "Distance from the skull pit where warning drums and skull jaw animation activate (standard ZR: 200; negative values e.g. -100 in Boss 2 suppress danger warning).",
                        "Distance balls roll backward when reaching ZUMA! score target (usually 300..550).",
                        "Timer duration (centiseconds) during which balls roll slower after triggering ZUMA!.",
                        "Divisor applied to ball speed while Slow powerup or ZUMA slowdown is active.",
                        "Lower values spawn powerups more frequently (~550 Adventure, ~620 Heroic).",
                        "Powerup slots enabled in ZR CurveDesc: Basic 4 (Slow/Back/Acc/Bomb), Std 7 (+Cannon/Laser/ColorNuke, capped), Heroic 7 (unlimited).",
                        "Per-curve Zuma's Revenge skull pit angle. Unchecked = Auto (follows incoming track tangent); Checked = fixed 0..359 deg in ZR convention (180 = upright). Overrides ZD Map Attribute skullrot when ZR Diff is enabled."
                    };
                    const char *tip_tag = "Type value or Scroll Wheel | Shift 5x | Ctrl 20x";
                    if (ridx == 12) tip_tag = "Click or Scroll Wheel to cycle profile";
                    else if (ridx == 13) tip_tag = "Checkbox: Fixed vs Auto | Type or Scroll (Shift 15 / Ctrl 45)";
                    return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_row_full[ridx].top + clay.rc_row_full[ridx].bottom) / 2 + sy,
                                            t_titles[ridx], tip_tag, t_descs[ridx]);
                }
            }
            for (int f = 0; f < CLAY_CURVE_DIFF_FLAG_COUNT; ++f) {
                if (PtInRect(&clay.rc_flags[f], pt_c)) {
                    static const char *f_titles[CLAY_CURVE_DIFF_FLAG_COUNT] = {
                        "Auto-Destroy on ZUMA",
                        "Hide Skull Pit",
                        "Invincible (No Death)"
                    };
                    static const char *f_tags[CLAY_CURVE_DIFF_FLAG_COUNT] = {
                        "CURV +0x10d (mDestroyAll = 0) | Default: OFF",
                        "CURV +0x10e (mDrawPit = 0) | Default: OFF",
                        "CURV +0x10f (mDieAtEnd = 0) | Default: OFF"
                    };
                    static const char *f_descs[CLAY_CURVE_DIFF_FLAG_COUNT] = {
                        "When checked (mDestroyAll = 0), all remaining balls automatically explode on reaching ZUMA! instead of requiring the player to shoot them down (unchecked = standard 202/202 ZR behavior).",
                        "When checked (mDrawPit = 0), hides this curve's skull pit (used on shared-pit secondary curves like City4-2 and Coast10-2; unchecked = standard 198/202 ZR behavior).",
                        "When checked (mDieAtEnd = 0), balls entering the skull pit do not cost a life (unchecked = standard 202/202 ZR behavior)."
                    };
                    return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_flags[f].top + clay.rc_flags[f].bottom) / 2 + sy,
                                            f_titles[f], f_tags[f], f_descs[f]);
                }
            }
            if (g_path_count > 1 && clay.rc_btn_sync.right > clay.rc_btn_sync.left && PtInRect(&clay.rc_btn_sync, pt_c)) {
                return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_sync.top + clay.rc_btn_sync.bottom) / 2 + sy,
                                        "Sync ZR Difficulty to All Curves", "Multi-Track Helper",
                                        "Copy the current curve's ZR difficulty attributes and powerup profile onto all other tracks in this level.");
            }
        }
        return false;
    }

    if (kind == HUD_KIND_OVERLAY) {
        ZupatherClayOverlayToolsLayout clay;
        if (!get_overlay_tools_clay_layout(work_h, &clay)) return false;

        POINT pt_c = { rel_x, content_y };
        if (PtInRect(&clay.rc_view_cutout, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, clay.rc_view_cutout.top + 9 + sy,
                                    "Show Cutout", "Shortcut: Ctrl+Shift+X",
                                    "Toggle visibility of tunnel cutout masks on the canvas.");
        } else if (PtInRect(&clay.rc_view_sprite, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, clay.rc_view_sprite.top + 9 + sy,
                                    "Show Sprite", "Shortcut: Ctrl+Shift+P",
                                    "Toggle visibility of sprite and overlay layers (both pri < 10 and pri >= 10).");
        } else if (PtInRect(&clay.rc_view_bgalpha, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, clay.rc_view_bgalpha.top + 9 + sy,
                                    "Show BgAlpha", "Shortcut: Ctrl+Shift+G",
                                    "Toggle visibility of scrolling BackgroundAlpha atmospheric/water layers.");
        } else if (PtInRect(&clay.rc_view_animate_media, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, clay.rc_view_animate_media.top + 9 + sy,
                                    "Animate WebP & Spritesheet", "Shortcut: Ctrl+Shift+A",
                                    "Play or pause animated WebP, video, and frame spritesheet overlays.");
        } else if (clay.variant_row_count > 0 && PtInRect(&clay.rc_var_toggle_btn, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_var_toggle_btn.top + clay.rc_var_toggle_btn.bottom) / 2 + sy,
                                    "Show / Hide All Variants", "Shortcut: Alt+0",
                                    "Toggle preview visibility of all conditional level variants at once.");
        }
        for (int vi = 0; vi < clay.variant_row_count; ++vi) {
            if (PtInRect(&clay.rc_var_rows[vi], pt_c)) {
                char vtag[32];
                if (vi < 9) snprintf(vtag, sizeof(vtag), "Shortcut: Alt+%d", vi + 1);
                else snprintf(vtag, sizeof(vtag), "Click to Toggle");
                return hud_fill_tooltip(out_tip, &rc_tr, clay.rc_var_rows[vi].top + 9 + sy,
                                        "Preview Variant Filter", vtag,
                                        "Toggle preview filtering for this conditional level skin (elements matching when=\"...\").");
            }
        }
        if (PtInRect(&clay.rc_btn_bgalpha, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_bgalpha.top + clay.rc_btn_bgalpha.bottom) / 2 + sy,
                                    "Add Background Alpha", "Shortcut: Ctrl+Shift+B",
                                    "Place a scrolling BackgroundAlpha layer with configurable Vx/Vy velocity.");
        } else if (PtInRect(&clay.rc_btn_sprite, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_sprite.top + clay.rc_btn_sprite.bottom) / 2 + sy,
                                    "Add Sprite / Overlay", "Shortcut: Ctrl+Shift+S",
                                    "Place a sprite/overlay graphic (pri < 10 renders as sprite; pri >= 10 renders as foreground overlay).");
        } else if (PtInRect(&clay.rc_btn_cutout, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_cutout.top + clay.rc_btn_cutout.bottom) / 2 + sy,
                                    "Add Tunnel Cutout", "Shortcut: Ctrl+Shift+C",
                                    "Place a cutout mask graphic that covers rolling balls passing under curve tunnel zones.");
        } else if (clay.rc_btn_replace_img.right > clay.rc_btn_replace_img.left && PtInRect(&clay.rc_btn_replace_img, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_replace_img.top + clay.rc_btn_replace_img.bottom) / 2 + sy,
                                    "Replace Layer Image", "Replace Asset File",
                                    "Swap the image/WebP/video file used by the currently selected Cutout, Sprite, or BgAlpha layer.");
        } else if (PtInRect(&clay.rc_btn_variable, pt_c)) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_btn_variable.top + clay.rc_btn_variable.bottom) / 2 + sy,
                                    "Set Priority / Motion", "Shortcut: Ctrl+J",
                                    "Adjust render priority visually for Cutout/Sprite or set scrolling Vx/Vy motion arrow for BgAlpha.");
        } else if (clay.rc_prio_edit.right > clay.rc_prio_edit.left &&
                   (PtInRect(&clay.rc_prio_edit, pt_c) || PtInRect(&clay.rc_prio_lbl, pt_c))) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_prio_edit.top + clay.rc_prio_edit.bottom) / 2 + sy,
                                    "Layer Render Priority (pri)", "Range: 0..99 | Enter",
                                    "Z-order layer priority. Sprites with pri < 10 draw as 'sprite'; pri >= 10 draw as foreground 'overlay'.");
        } else if ((clay.rc_vx_box.right > clay.rc_vx_box.left && PtInRect(&clay.rc_vx_box, pt_c)) ||
                   (clay.rc_vy_box.right > clay.rc_vy_box.left && PtInRect(&clay.rc_vy_box, pt_c))) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_vx_box.top + clay.rc_vx_box.bottom) / 2 + sy,
                                    "Scroll Velocity (vx, vy)", "Click to Cycle (0/+1/-1)",
                                    "Set continuous scroll direction velocity along X and Y axes for the selected BackgroundAlpha layer.");
        } else if (clay.rc_blend_btn.right > clay.rc_blend_btn.left &&
                   (PtInRect(&clay.rc_blend_btn, pt_c) || PtInRect(&clay.rc_blend_lbl, pt_c))) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_blend_btn.top + clay.rc_blend_btn.bottom) / 2 + sy,
                                    "Affinity Blend Mode", "33 Blend Modes",
                                    "Select how this sprite blends over underlying layers (Normal, Multiply, Screen, Add, Overlay, Color Dodge, etc.).");
        } else if (clay.rc_opacity_slider.right > clay.rc_opacity_slider.left &&
                   (PtInRect(&clay.rc_opacity_slider, pt_c) || PtInRect(&clay.rc_opacity_val, pt_c) || PtInRect(&clay.rc_opacity_lbl, pt_c))) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_opacity_slider.top + clay.rc_opacity_slider.bottom) / 2 + sy,
                                    "Layer Opacity (0-100%)", "Drag / Type % / Wheel",
                                    "Drag the slider, click the number box to type 0-100%, or scroll Mouse Wheel over the box to set transparency.");
        } else if (clay.rc_var_btn.right > clay.rc_var_btn.left &&
                   (PtInRect(&clay.rc_var_btn, pt_c) || PtInRect(&clay.rc_var_lbl, pt_c))) {
            return hud_fill_tooltip(out_tip, &rc_tr, (clay.rc_var_btn.top + clay.rc_var_btn.bottom) / 2 + sy,
                                    "Conditional Variant (when)", "ZuCompleluxe ExtraSkin",
                                    "Assign a conditional when=\"...\" skin expression or manage level variants.");
        }
    }

    return false;
}

