#ifndef ZUPATHER_STATE_H
#define ZUPATHER_STATE_H

#if defined(_WIN32) && !defined(__APPLE__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#elif defined(__APPLE__) || defined(__linux__)
#include "compat/common/win32_posix_shim.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef _MSC_VER
#define MAYBE_UNUSED
#define strncasecmp _strnicmp
#define strcasecmp  _stricmp
#else
#define MAYBE_UNUSED __attribute__((unused))
#ifndef _WIN32
#include <strings.h>
#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#endif
#endif

#include "image_loader.h"
#include "bezier_path.h"
#include "svg_path.h"
#include "level_progression.h"

/* Undocumented UAH (User32 Aero Hooks) Window Messages & Structures for Dark Menu Bar */
#ifndef WM_UAHDRAWMENU
#define WM_UAHDRAWMENU        0x0091
#endif
#ifndef WM_UAHDRAWMENUITEM
#define WM_UAHDRAWMENUITEM    0x0092
#endif
#ifndef WM_UAHMEASUREMENUITEM
#define WM_UAHMEASUREMENUITEM 0x0094
#endif

typedef union tagUAHMENUITEMMETRICS {
    struct {
        DWORD cx;
        DWORD cy;
    } rgsizeBar[2];
    struct {
        DWORD cx;
        DWORD cy;
    } rgsizePopup[4];
} UAHMENUITEMMETRICS;

typedef struct tagUAHMENUPOPUPMETRICS {
    DWORD rgcx[4];
    DWORD fUpdateMaxWidths : 2;
} UAHMENUPOPUPMETRICS;

typedef struct tagUAHMENU {
    HMENU hmenu;
    HDC hdc;
    DWORD dwFlags;
} UAHMENU;

typedef struct tagUAHMENUITEM {
    int iPosition;
    UAHMENUITEMMETRICS umim;
    UAHMENUPOPUPMETRICS umpm;
} UAHMENUITEM;

typedef struct tagUAHDRAWMENUITEM {
    DRAWITEMSTRUCT dis;
    UAHMENU um;
    UAHMENUITEM umi;
} UAHDRAWMENUITEM;

typedef struct tagUAHMEASUREMENUITEM {
    MEASUREITEMSTRUCT mis;
    UAHMENU um;
    UAHMENUITEM umi;
} UAHMEASUREMENUITEM;

typedef enum {
    AppMode_Default = 0,
    AppMode_AllowDark = 1,
    AppMode_ForceDark = 2,
    AppMode_ForceLight = 3,
    AppMode_Max = 4
} PreferredAppMode;

typedef PreferredAppMode(WINAPI *pfnSetPreferredAppMode)(PreferredAppMode appMode);
typedef void(WINAPI *pfnFlushMenuThemes)(void);

#define DEFAULT_CANVAS_WIDTH   640
#define DEFAULT_CANVAS_HEIGHT  480
#define TOOLBAR_HEIGHT         40

/* Command & Control IDs */
#define ID_STATUSBAR              101
#define ID_MENU_FILE_NEW          201
#define ID_MENU_FILE_OPEN         202
#define ID_MENU_FILE_SAVE         203
#define ID_MENU_FILE_CLOSE        209
#define ID_MENU_FILE_EXIT         204
#define ID_MENU_SET_ZUMA_FOLDER   205
#define ID_MENU_FILE_MANAGE_LEVELS 206
#define ID_MENU_FILE_MANAGE_LAYOUT 208
#define ID_MENU_FILE_SPLASH       207
#define ID_MENU_EDIT_UNDO         210
#define ID_MENU_EDIT_REDO         211
#define ID_MENU_ACTION_HISTORY_BASE 7000
#define ID_MENU_ACTION_HISTORY_MAX  (ID_MENU_ACTION_HISTORY_BASE + 256)
#define ID_MENU_SETTINGS_PREFERENCES     340
#define ID_MENU_SETTINGS_DIRECT_BLIT    341
#define ID_MENU_SETTINGS_HUD_CACHE      342
#define ID_MENU_SETTINGS_SMOOTH_SCROLL  343
#define ID_MENU_HELP_CHECK_UPDATES      346
#define ID_MENU_HELP_AUTO_OFF           347
#define ID_MENU_HELP_AUTO_ASK           348
#define ID_MENU_HELP_AUTO_SILENT        349
#define ID_MENU_HELP_BUY_COFFEE         350
#define ID_MENU_HELP_ABOUT              351
#define ID_MENU_HELP_SHORTCUTS          352

#ifndef WM_APP
#define WM_APP                          0x8000
#endif
#define WM_APP_UPDATE_CHECK_DONE        (WM_APP + 101)
#define ID_MENU_VIEW_ZOOMIN       301
#define ID_MENU_VIEW_ZOOMOUT      302
#define ID_MENU_VIEW_100          303
#define ID_MENU_VIEW_RESET        304
#define ID_MENU_VIEW_FIT          305
#define ID_MENU_VIEW_GRID         306
#define ID_MENU_VIEW_CURVE        353
#define ID_MENU_VIEW_SKULL        354
#define ID_MENU_VIEW_CUTOUT       355
#define ID_MENU_VIEW_SPRITE       356
#define ID_MENU_VIEW_VAR_TOGGLE   357
#define ID_MENU_VIEW_FROG         359
#define ID_MENU_VIEW_COIN         360
#define ID_MENU_VIEW_BGALPHA      361
#define ID_MENU_VIEW_ROLLING_BALLS 362
#define ID_MENU_VIEW_ANIMATE_MEDIA 363
#define ID_MENU_VIEW_COLORBLIND   364
#define ID_MENU_VIEW_3D_BALLS     365
#define ID_MENU_THEME_LIGHT       307
#define ID_MENU_THEME_DARK        308
#define ID_MENU_THEME_TOGGLE      309
#define ID_MENU_THEME_SYSTEM      345

#define ID_MENU_CANVAS_NEW        310
#define ID_MENU_CANVAS_OPEN       311
#define ID_MENU_CANVAS_SAVE       312
#define ID_MENU_CANVAS_CHANGE_IMG 313
#define ID_MENU_CANVAS_REMOVE_IMG 314
#define ID_MENU_CANVAS_640_480    315
#define ID_MENU_CANVAS_800_600    316
#define ID_MENU_CANVAS_1200_675   317
#define ID_MENU_CANVAS_1024_768   ID_MENU_CANVAS_1200_675
#define ID_MENU_CANVAS_1280_720   318
#define ID_MENU_CANVAS_CUSTOM     319
#define ID_MENU_CANVAS_SET_FROG   320
#define ID_MENU_CANVAS_ADD_COIN   321
#define ID_MENU_CANVAS_CURVE      322
#define ID_MENU_CURVE_SELECT_ALL  323
#define ID_MENU_CURVE_INVERT_SEL  324
#define ID_MENU_CURVE_IMPORT_SVG  325
#define ID_MENU_CURVE_EXPORT_SVG  326
#define ID_MENU_CANVAS_ADD_CUTOUT 327
#define ID_MENU_CANVAS_ADD_SPRITE 328
#define ID_MENU_CANVAS_OVERLAY    329
#define ID_OVERLAY_ADD_BGALPHA    330
#define ID_MENU_CANVAS_ELEMENT    331
#define ID_MENU_DESELECT_ALL      332
#define ID_OVERLAY_SET_VARIABLE   333
#define ID_MENU_CANVAS_MODE       334
#define ID_MENU_LEVEL_PREVIEW     335
#define ID_OVERLAY_REPLACE_IMAGE  337
#define ID_MENU_CANVAS_MANAGE_VARIANTS 339
#define ID_MENU_SELECT_ALL        ID_MENU_CURVE_SELECT_ALL
#define ID_MENU_INVERT_SEL        ID_MENU_CURVE_INVERT_SEL

#define ID_BTN_FROG               401
#define ID_BTN_COIN               402
#define ID_BTN_CURVE              403
#define ID_BTN_OVERLAY            404
#define ID_BTN_CUTOUT             405
#define ID_BTN_SPRITE             406
#define ID_BTN_ELEMENT            407
#define ID_BTN_CANVAS             408
#define ID_BTN_MANAGE_MAPS        409
#define ID_BTN_MANAGE_LAYOUT      410
#define ID_EDIT_CANVAS_W          411
#define ID_EDIT_CANVAS_H          412
#define ID_BTN_CANVAS_APPLY       413
#define ID_EDIT_PRIO              414
#define ID_EDIT_CLAMP_DIST        445

#define ID_EDIT_CV_W              415
#define ID_EDIT_CV_H              416
#define ID_BTN_CV_APPLY           417
#define ID_BTN_CV_PRESET_640      418
#define ID_BTN_CV_PRESET_800      419
#define ID_BTN_CV_PRESET_1200     420
#define ID_BTN_CV_PRESET_1024     ID_BTN_CV_PRESET_1200
#define ID_BTN_CV_PRESET_1280     421
#define ID_BTN_CV_FIT_ORIG        422
#define ID_BTN_CV_FIT_FIT         423
#define ID_BTN_CV_FIT_FILL        424
#define ID_BTN_CV_FIT_STRETCH     425
#define ID_BTN_CV_ALIGN_TL        426
#define ID_BTN_CV_ALIGN_TC        427
#define ID_BTN_CV_ALIGN_TR        428
#define ID_BTN_CV_ALIGN_ML        429
#define ID_BTN_CV_ALIGN_MC        430
#define ID_BTN_CV_ALIGN_MR        431
#define ID_BTN_CV_ALIGN_BL        432
#define ID_BTN_CV_ALIGN_BC        433
#define ID_BTN_CV_ALIGN_BR        434
#define ID_EDIT_PREVIEW_TITLE     435
#define ID_EDIT_MAP_SKULLROT      436
#define ID_EDIT_DEV_CURVECOLOR    437
#define ID_EDIT_DEV_BGCOLOR       438
#define ID_EDIT_DEV_HUEROT        439
#define ID_EDIT_DEV_TREASUREFREQ  440
#define ID_EDIT_DEV_PARTIME       441
#define ID_EDIT_PREVIEW_BALL_SPEED 442
#define ID_EDIT_OVERLAY_OPACITY   446
#define ID_EDIT_ZR_DIFF_BASE      460
#define ID_BLEND_MODE_BASE        2100
#define ID_ELEM_VAR_BASE          2200
#define ID_MENU_VIEW_VAR_BASE     2300
#define ID_MENU_VIEW_ACTIVE_SKIN_BASE 2400

/* New Canvas Modal Control IDs */
#define ID_DLG_EDIT_NAME          501
#define ID_DLG_EDIT_TITLE         509
#define ID_DLG_EDIT_W             502
#define ID_DLG_EDIT_H             503
#define ID_DLG_EDIT_IMGPATH       504
#define ID_DLG_BTN_BROWSE         505
#define ID_DLG_BTN_CLEAR_IMG      506
#define ID_DLG_BTN_CREATE         507
#define ID_DLG_BTN_CANCEL         508

/* Save Canvas Modal Control IDs */
#define ID_SAVE_EDIT_NAME         520
#define ID_SAVE_EDIT_TITLE        528
#define ID_SAVE_CHK_ORIG          521
#define ID_SAVE_COMBO_FORMAT      522
#define ID_SAVE_CHK_RESIZE        525
#define ID_SAVE_BTN_SAVE          526
#define ID_SAVE_BTN_CANCEL        527
#define ID_SAVE_LBL_ORIG_EXT      529
#define ID_SAVE_COMBO_DIFF        530
#define ID_SAVE_LBL_PROG_ID       531
#define IDT_MEDIA_ANIMATION       1001

/* Open Canvas Modal Control IDs */
#define ID_OPEN_LIST_FOLDERS      540
#define ID_OPEN_BTN_SELECT        541
#define ID_OPEN_BTN_RENAME        542
#define ID_OPEN_BTN_DELETE        543
#define ID_OPEN_BTN_REFRESH       544
#define ID_OPEN_BTN_CANCEL        545

/* Settings / Preferences Modal Control IDs */
#define ID_SETTINGS_CHK_DIRECT_BLIT     5801
#define ID_SETTINGS_CHK_HUD_CACHE       5802
#define ID_SETTINGS_CHK_SMOOTH_SCROLL   5803
#define ID_SETTINGS_EDIT_UNDO_LIMIT     5804
#define ID_SETTINGS_BTN_UNDO_DEC        5824
#define ID_SETTINGS_BTN_UNDO_INC        5825
#define ID_SETTINGS_BTN_UNDO_32         5805
#define ID_SETTINGS_BTN_UNDO_64         5806
#define ID_SETTINGS_BTN_UNDO_128        5807
#define ID_SETTINGS_BTN_UNDO_256        5808
#define ID_SETTINGS_COMBO_THEME         5809
#define ID_SETTINGS_CHK_SHOW_GRID       5811
#define ID_SETTINGS_BTN_SAVE            5812
#define ID_SETTINGS_BTN_CANCEL          5813
#define ID_SETTINGS_BTN_RESET           5814
#define ID_SETTINGS_BTN_CHANGE_ZUMA     5815
#define ID_SETTINGS_CHK_USE_ZUMA_ASSETS 5816
#define ID_SETTINGS_COMBO_AUTO_UPDATE   5817
#define ID_SETTINGS_BTN_RESET_SESSION_WARN 5818
#define ID_SETTINGS_BTN_RESET_ALL_WARN     5819
#define ID_SETTINGS_COMBO_SAFEGUARD_RULE   5820
#define ID_SETTINGS_CHK_MUTE_SESSION       5821
#define ID_SETTINGS_CHK_MUTE_PERM          5822
#define ID_SETTINGS_CHK_SHOW_CURVE         5840
#define ID_SETTINGS_CHK_SHOW_SKULL         5841
#define ID_SETTINGS_CHK_SHOW_FROG          5842
#define ID_SETTINGS_CHK_SHOW_COIN          5843
#define ID_SETTINGS_CHK_SHOW_CUTOUT        5844
#define ID_SETTINGS_CHK_SHOW_SPRITE        5845
#define ID_SETTINGS_CHK_SHOW_BGALPHA       5846
#define ID_SETTINGS_CHK_ROLLING_BALLS      5847
#define ID_SETTINGS_CHK_COLORBLIND         5848
#define ID_SETTINGS_CHK_ANIMATE_MEDIA      5849
#define ID_SETTINGS_CHK_3D_BALLS           5850
#define ID_SETTINGS_COMBO_LINK_MODE        5851
#define ID_SETTINGS_COMBO_ZL_MOD           5852

/* About ZuPather Modal Control IDs */
#define ID_ABOUT_BTN_CHECK_UPDATES      5831
#define ID_ABOUT_BTN_BUY_COFFEE         5832
#define ID_ABOUT_BTN_GITHUB             5833
#define ID_ABOUT_BTN_CLOSE              5834
#define ID_ABOUT_BTN_GITLAB             5835

/* Rename Canvas Modal Control IDs */
#define ID_RENAME_EDIT_NAME       550
#define ID_RENAME_EDIT_TITLE      553
#define ID_RENAME_BTN_OK          551
#define ID_RENAME_BTN_CANCEL      552

/* Manage Levels Modal Control IDs */
#define ID_MANAGE_BTN_SET_FOLDER   4801
#define ID_MANAGE_LIST_ZUMA_LEVELS 4802
#define ID_MANAGE_BTN_IMPORT       4803
#define ID_MANAGE_LIST_CANVASES    4804
#define ID_MANAGE_BTN_EXPORT       4805
#define ID_MANAGE_BTN_CLOSE        4806
#define ID_MANAGE_BTN_REFRESH      4807

/* Manage Levels Context Menus & Sub-Modals */
#define ID_ZUMA_CTX_RENAME         4811
#define ID_ZUMA_CTX_DELETE         4812
#define ID_CANVAS_CTX_OPEN         4821
#define ID_CANVAS_CTX_RENAME       4822
#define ID_CANVAS_CTX_DELETE       4823
#define ID_RENAME_ZUMA_EDIT_ID     4831
#define ID_RENAME_ZUMA_BTN_OK      4832
#define ID_RENAME_ZUMA_BTN_CANCEL  4833
#define ID_RENAME_EXP_EDIT_NAME    4841
#define ID_RENAME_EXP_BTN_OK       4842
#define ID_RENAME_EXP_BTN_CANCEL   4843

#define RIGHT_PANEL_WIDTH         254
#define TOOLBAR_NEEDED_WIDTH      620
#define ZUPATHER_VERSION_STR      "v0.7.1"
#define ZUPATHER_GITHUB_REPO_URL  "https://github.com/rizkybayuu/ZuPather"
#define ZUPATHER_GITHUB_API_URL   "https://api.github.com/repos/rizkybayuu/ZuPather/releases/latest"
#define ZUPATHER_GITLAB_REPO_URL  "https://gitlab.com/rizkybayuu/ZuPather"
#define ZUPATHER_GITLAB_API_URL   "https://gitlab.com/api/v4/projects/rizkybayuu%2FZuPather/releases?per_page=5"
#define ZUPATHER_KOFI_URL         "https://ko-fi.com/rizkybayuu_/tip"

/* Auto-Update Mode */
typedef enum {
    AUTO_UPDATE_OFF    = 0,
    AUTO_UPDATE_ASK    = 1,
    AUTO_UPDATE_SILENT = 2
} AutoUpdateMode;

extern AutoUpdateMode g_auto_update_mode;

/* Embedded Resource IDs */
#define IDR_SPLASH_JPG              101
#define IDR_GITHUB_SVG              102
#define IDR_FONT_ATKINSON_REGULAR   103
#define IDR_FONT_ATKINSON_BOLD      104
#define IDR_FONT_JETBRAINS_REGULAR  105
#define IDR_FONT_JETBRAINS_BOLD     106
#define IDR_SPRITE_FROG             107
#define IDR_SPRITE_COIN             108
#define IDR_SPRITE_SKULL            109
#define IDR_SPRITE_BALL_BASE        110
#define IDR_SPRITE_COLORBLIND_SYM   122

/* Font Face Names */
#define FONT_PRIMARY_NAME   "Atkinson Hyperlegible"
#define FONT_SECONDARY_NAME "JetBrains Mono"

/* Menu Item Typography & Owner-Draw Structure */
typedef struct MenuItemVisual {
    char name[128];
    char shortcut[64];
    UINT id;
    HMENU hsubmenu;
    bool is_separator;
    bool is_bold;
    bool is_top_bar;
} MenuItemVisual;

/* Theme Definition */
typedef enum {
    THEME_LIGHT = 0,
    THEME_DARK  = 1
} AppTheme;

typedef enum {
    THEME_PREF_LIGHT  = 0,
    THEME_PREF_DARK   = 1,
    THEME_PREF_SYSTEM = 2
} AppThemePreference;

typedef struct {
    COLORREF workspace_bg;
    COLORREF canvas_bg;
    COLORREF canvas_border;
    COLORREF canvas_grid_major;
    COLORREF canvas_grid_minor;
    COLORREF workspace_grid_major;
    COLORREF workspace_grid_minor;
    COLORREF canvas_crosshair;
    COLORREF bar_bg;
    COLORREF bar_border;
    COLORREF btn_bg;
    COLORREF btn_bg_pressed;
    COLORREF btn_border;
    COLORREF btn_text;
    COLORREF text_primary;
    COLORREF text_secondary;
    COLORREF text_accent_blue;
    COLORREF text_accent_green;
    COLORREF text_accent_red;
    COLORREF text_dim;
} ThemeColors;
/* Treasure Points (Coins) State */
#define MAX_TREASURE_POINTS 128
typedef struct {
    int x;
    int y;
    int dist1;
    char when_expr[128];
    bool selected;
    float fx;
    float fy;
    int sync_x;
    int sync_y;
    bool has_subpixel;
} TreasurePoint;

/* Cutout, Sprite, and BackgroundAlpha Overlay Elements State */
#define MAX_CUTOUTS 128
#define MAX_SPRITES 128
#define MAX_BG_ALPHAS 128
#define MAX_LEVEL_VARIANTS 64
#define MAX_EXTRAVAR_RULES 256
#define ZP_MAX_VAR_CURVES  16

/* ExtraVar v0.8.3+ Rule Kinds & Bit Flags (100% parity with zumaextraskin.dll) */
typedef enum {
    EVR_FROG       = 1,
    EVR_DISPNAME   = 2,
    EVR_IMAGE      = 3,
    EVR_DIR        = 4,
    EVR_CURVE      = 5,
    EVR_SKULLROT   = 6,
    EVR_CURVESTYLE = 7,
    EVR_GENERIC    = 8
} ExtraVarRuleKind;

enum {
    EVF_X           = 1u << 0,
    EVF_Y           = 1u << 1,
    EVF_DISPNAME    = 1u << 2,
    EVF_IMAGE       = 1u << 3,
    EVF_DIR         = 1u << 4,
    EVF_CURVE       = 1u << 5,
    EVF_SKULLROT    = 1u << 6,
    EVF_DRAWCURVE   = 1u << 7,
    EVF_DRAWTUNNELS = 1u << 8,
    EVF_DESTROYALL  = 1u << 9,
    EVF_CURVECOLOR  = 1u << 10,
    EVF_BGCOLOR     = 1u << 11,
    EVF_FIRESPEED   = 1u << 12,
    EVF_RELOADDELAY = 1u << 13,
    EVF_DIFFICULTY  = 1u << 14,
    EVF_HUEROT      = 1u << 15,
    EVF_TREASUREFRQ = 1u << 16,
    EVF_PARTIME     = 1u << 17,
    EVF_SPACE       = 1u << 18
};

typedef struct {
    uint8_t  kind;
    uint8_t  index;             /* 0 = all (for skullrot/curvestyle), 1..16 = curve index */
    uint32_t flags;
    char     when_expr[128];
    char     name[32];          /* for <Var name="..." /> */
    char     str_val[128];
    int32_t  x, y;
    int32_t  skullrot;
    uint8_t  drawcurve, drawtunnels, destroyall, space;
    char     curvecolor_str[32];
    char     bgcolor_str[32];
    float    firespeed;
    int32_t  reloaddelay, difficulty, huerot, treasurefreq, partime;
} LevelExtraVarRule;

typedef struct {
    char id[64];
    char dispname[64];
    char thumbnail[128];
    char image[128];
    /* Full ExtraVar v0.8.3+ shorthand overrides on <Variant ... /> */
    char     leveldispname[64];
    char     dir[128];
    char     curves[ZP_MAX_VAR_CURVES][64];
    int32_t  gx, gy;
    int32_t  skullrot[ZP_MAX_VAR_CURVES];
    uint8_t  has_skullrot[ZP_MAX_VAR_CURVES];
    uint8_t  drawcurve, drawtunnels, destroyall, space;
    char     curvecolor_str[32];
    char     bgcolor_str[32];
    float    firespeed;
    int32_t  reloaddelay, difficulty, huerot, treasurefreq, partime;
    uint32_t ov_flags;
} LevelVariantDef;

typedef struct {
    char     dispname[64];
    char     image[128];
    char     dir[128];
    char     curves[ZP_MAX_VAR_CURVES][64];
    int32_t  gx, gy;
    int32_t  skullrot[ZP_MAX_VAR_CURVES];
    uint8_t  has_skullrot[ZP_MAX_VAR_CURVES];
    uint8_t  drawcurve, drawtunnels, destroyall, space;
    char     curvecolor_str[32];
    char     bgcolor_str[32];
    float    firespeed;
    int32_t  reloaddelay, difficulty, huerot, treasurefreq, partime;
    uint32_t flags;
} ZpResolvedVariant;

typedef struct {
    int x;                          /* Top-Left X coordinate on canvas */
    int y;                          /* Top-Left Y coordinate on canvas */
    int pri;                        /* Layer priority (unused for Zuma BackgroundAlpha) */
    int vx;                         /* Horizontal animation velocity (-1, 0, 1) */
    int vy;                         /* Vertical animation velocity (-1, 0, 1) */
    char image_name[128];           /* Image basename or relative path (e.g. "bgalpha", "../shared/quake") */
    char source_filepath[MAX_PATH]; /* Original source image file on disk */
    char when_expr[128];            /* ZuCompleluxe v0.8.1+ ExtraVar conditional expression */
    CanvasImage img;                /* Loaded image asset */
    bool has_img;
    HBITMAP hbm_mask_light;         /* 12.5% black mask */
    HDC     hdc_mask_light;
    HBITMAP hbm_mask_dark;          /* 12.5% white mask */
    HDC     hdc_mask_dark;
    void   *mask_light_bits;        /* Direct DIB pixel pointer for in-place mask updates */
    void   *mask_dark_bits;
    int     mask_w;
    int     mask_h;
    bool    mask_dirty_light;
    bool    mask_dirty_dark;
    bool selected;
    float fx, fy, fw, fh;
    int   sync_x, sync_y, sync_w, sync_h;
    bool  has_subpixel_pos, has_subpixel_size;
} LevelBackgroundAlpha;

typedef struct {
    int x;                          /* Top-Left X coordinate on canvas */
    int y;                          /* Top-Left Y coordinate on canvas */
    int pri;                        /* Rendering layer priority (default 1, min 0, max 99) */
    int xml_order;                  /* Unified XML declaration order shared across Cutout & Sprite */
    char image_name[128];           /* Image basename or relative path (e.g. "tunnel01", "../shared/tunnel") */
    char source_filepath[MAX_PATH]; /* Original source image file on disk */
    char when_expr[128];            /* ZuCompleluxe v0.8.1+ ExtraVar conditional expression */
    CanvasImage img;                /* Loaded image asset */
    bool has_img;
    HBITMAP hbm_mask_light;         /* Transformed mask: White transparent, Black 25% black */
    HDC     hdc_mask_light;
    HBITMAP hbm_mask_dark;          /* Transformed mask: White transparent, Black 25% white */
    HDC     hdc_mask_dark;
    void   *mask_light_bits;        /* Direct DIB pixel pointer for in-place mask updates */
    void   *mask_dark_bits;
    int     mask_w;
    int     mask_h;
    bool    mask_dirty_light;
    bool    mask_dirty_dark;
    int     blend_mode;             /* Zuma Deluxe / ZuCompleluxe Blend Mode (0..32, default 0 Normal) */
    bool selected;
    float fx, fy, fw, fh;
    int   sync_x, sync_y, sync_w, sync_h;
    bool  has_subpixel_pos, has_subpixel_size;
} LevelCutout;

typedef struct {
    int x;                          /* Top-Left X coordinate on canvas */
    int y;                          /* Top-Left Y coordinate on canvas */
    int pri;                        /* Rendering layer priority (default 1, min 0, max 99) */
    int xml_order;                  /* Unified XML declaration order shared across Cutout & Sprite */
    char image_name[128];           /* Image basename or relative path (e.g. "sprite01", "../spiral/overlay1") */
    char source_filepath[MAX_PATH]; /* Original source image file on disk */
    char when_expr[128];            /* ZuCompleluxe v0.8.1+ ExtraVar conditional expression */
    CanvasImage img;                /* Loaded image asset */
    bool has_img;
    int  blend_mode;                /* Zuma Deluxe / ZuCompleluxe Blend Mode (0..32, default 0 Normal) */
    float opacity;                  /* Overlay opacity [0.0f .. 1.0f] (<0.0f treated as 1.0f opaque) */
    bool selected;
    float fx, fy, fw, fh;
    int   sync_x, sync_y, sync_w, sync_h;
    bool  has_subpixel_pos, has_subpixel_size;
} LevelSprite;

/* Vector Curve Path State */
#define MAX_PATHS 16
/* Curve Sub-modes: Draw (Geometry), Priority, Tunnel (Unhittable), Clamp (Rolling density / Teleport), Diff (ZR Path Difficulty) */
typedef enum {
    CURVE_SUBMODE_DRAW = 0,
    CURVE_SUBMODE_PRIORITY = 1,
    CURVE_SUBMODE_TUNNEL = 2,
    CURVE_SUBMODE_CLAMP = 3,
    CURVE_SUBMODE_DIFF = 4,
    CURVE_SUBMODE_COUNT = 5,
    CURVE_SUBMODE_VARIABLE = 1 /* Legacy alias */
} CurveSubMode;

static inline bool is_curve_span_brush_submode(CurveSubMode m) {
    return m == CURVE_SUBMODE_PRIORITY || m == CURVE_SUBMODE_TUNNEL || m == CURVE_SUBMODE_CLAMP;
}

typedef enum {
    PEN_DRAG_NONE = 0,
    PEN_DRAG_NEW_HANDLE,       /* Creating new node, dragging outgoing handle */
    PEN_DRAG_ANCHOR,           /* Moving anchor */
    PEN_DRAG_HANDLE_IN,        /* Dragging incoming handle */
    PEN_DRAG_HANDLE_OUT,       /* Dragging outgoing handle */
    PEN_DRAG_MARQUEE,          /* Shift+drag marquee box */
    PEN_DRAG_INSERT_NODE       /* Inserting node on curve segment, optional immediate drag */
} PenDragState;

/* Marquee Selection Modes & Snapshot */
typedef enum {
    MARQUEE_MODE_REPLACE = 0,   /* Ctrl: replace selection */
    MARQUEE_MODE_ADD,           /* Ctrl + Shift: add to selection */
    MARQUEE_MODE_SUBTRACT,      /* Alt + Shift: deselect / subtract from selection */
    MARQUEE_MODE_TOGGLE         /* Ctrl + Alt + Shift: toggle / invert selection */
} MarqueeSelectMode;

/* Canvas Objects Selection & Dragging State */
typedef enum {
    OBJ_DRAG_NONE = 0,
    OBJ_DRAG_MARQUEE
} ObjDragState;

/* Canvas Mode Interactive Handles */
typedef enum {
    CANVAS_HANDLE_NONE = 0,
    CANVAS_HANDLE_TOP,
    CANVAS_HANDLE_BOTTOM,
    CANVAS_HANDLE_LEFT,
    CANVAS_HANDLE_RIGHT,
    CANVAS_HANDLE_TOP_LEFT,
    CANVAS_HANDLE_TOP_RIGHT,
    CANVAS_HANDLE_BOTTOM_LEFT,
    CANVAS_HANDLE_BOTTOM_RIGHT,
    CANVAS_HANDLE_CENTER_MOVE,
    CANVAS_HANDLE_CENTER_DONUT
} CanvasHandleType;


/* Global State Variables (Declared extern) */
extern HFONT g_font_primary_regular;
extern HFONT g_font_primary_bold;
extern HFONT g_font_title_bold;
extern HFONT g_font_mono_regular;
extern HFONT g_font_mono_bold;

extern const ThemeColors g_theme_light;
extern const ThemeColors g_theme_dark;
extern AppThemePreference g_theme_preference;
extern AppTheme           g_current_theme;
extern HMENU g_hmenu_action_history;

extern bool        g_has_canvas;
extern volatile LONG g_bg_canvas_io_busy;
extern char        g_canvas_name[128];
extern char        g_canvas_title[128];
extern int         g_canvas_w;
extern int         g_canvas_h;
extern bool        g_in_canvas_edit_sync;
extern bool        g_has_frog;
extern int         g_frog_gx;
extern int         g_frog_gy;
extern float       g_frog_fx;
extern float       g_frog_fy;
extern int         g_frog_sync_gx;
extern int         g_frog_sync_gy;
extern bool        g_frog_has_subpixel;
extern bool        g_placing_frog;
extern bool        g_frog_hovered;
extern bool        g_frog_selected;
extern int         g_mouse_screen_x;
extern int         g_mouse_screen_y;
extern CanvasImage g_frog_img;
extern bool        g_has_frog_img;
extern CanvasImage g_canvas_img;
extern bool        g_has_bg_image;

extern TreasurePoint g_treasure_points[MAX_TREASURE_POINTS];
extern int           g_treasure_point_count;
extern bool          g_placing_coin;
extern bool          g_picked_up_coin;
extern int           g_hovered_coin_idx;
extern CanvasImage   g_coin_img;
extern bool          g_has_coin_img;
extern int           g_coin_rows;
extern int           g_coin_cols;

extern LevelBackgroundAlpha g_bg_alphas[MAX_BG_ALPHAS];
extern int           g_bg_alpha_count;
extern bool          g_placing_bgalpha;
extern bool          g_picked_up_bgalpha;
extern bool          g_placing_bgalpha_vector;
extern int           g_hovered_bgalpha_idx;
extern int           g_selected_bgalpha_idx;
extern int           g_editing_bgalpha_idx;
extern int           g_bgalpha_anchor_x;
extern int           g_bgalpha_anchor_y;
extern int           g_bgalpha_pending_vx;
extern int           g_bgalpha_pending_vy;
extern CanvasImage   g_default_bgalpha_img;
extern bool          g_has_default_bgalpha_img;
extern HBITMAP       g_default_bgalpha_mask_light;
extern HDC           g_default_bgalpha_hdc_light;
extern HBITMAP       g_default_bgalpha_mask_dark;
extern HDC           g_default_bgalpha_hdc_dark;
extern CanvasImage   g_pending_bgalpha_img;
extern bool          g_has_pending_bgalpha_img;
extern char          g_pending_bgalpha_filepath[MAX_PATH];

extern LevelCutout   g_cutouts[MAX_CUTOUTS];
extern int           g_cutout_count;
extern bool          g_placing_cutout;
extern bool          g_picked_up_cutout;
extern int           g_hovered_cutout_idx;
extern int           g_selected_cutout_idx;
extern int           g_pending_cutout_pri;
extern CanvasImage   g_default_cutout_img;
extern bool          g_has_default_cutout_img;
extern HBITMAP       g_default_cutout_mask_light;
extern HDC           g_default_cutout_hdc_light;
extern HBITMAP       g_default_cutout_mask_dark;
extern HDC           g_default_cutout_hdc_dark;
extern CanvasImage   g_pending_cutout_img;
extern bool          g_has_pending_cutout_img;
extern char          g_pending_cutout_filepath[MAX_PATH];
extern int           g_pending_cutout_blend_mode;
extern int           g_pending_cutout_xml_order;
extern HBITMAP       g_pending_cutout_mask_light;
extern HDC           g_pending_cutout_hdc_light;
extern HBITMAP       g_pending_cutout_mask_dark;
extern HDC           g_pending_cutout_hdc_dark;

extern LevelSprite   g_sprites[MAX_SPRITES];
extern int           g_sprite_count;
extern bool          g_placing_sprite;
extern bool          g_picked_up_sprite;
extern int           g_hovered_sprite_idx;
extern int           g_selected_sprite_idx;
extern int           g_pending_sprite_pri;
extern int           g_pending_sprite_blend_mode;
extern float         g_pending_sprite_opacity;
extern int           g_pending_sprite_xml_order;
extern CanvasImage   g_default_sprite_img;
extern bool          g_has_default_sprite_img;
extern CanvasImage   g_pending_sprite_img;
extern bool          g_has_pending_sprite_img;
extern char          g_pending_sprite_filepath[MAX_PATH];
extern char          g_pending_cutout_when[128];
extern char          g_pending_sprite_when[128];
extern char          g_pending_bgalpha_when[128];
extern char          g_pending_coin_when[128];

/* Async Deferred Modal Dispatch Messages */
#define WM_DEFER_OPEN_CANVAS (WM_USER + 105)

/* Level Variant Metadata & Preview Filter (ZuCompleluxe v0.8.3+ ExtraVar / ExtraSkin) */
extern LevelVariantDef   g_level_variants[MAX_LEVEL_VARIANTS];
extern int               g_level_variant_count;
extern LevelExtraVarRule g_extravar_rules[MAX_EXTRAVAR_RULES];
extern int               g_extravar_rule_count;
extern char              g_hidden_preview_vars[MAX_LEVEL_VARIANTS * 2][64];
extern int               g_hidden_preview_var_count;
extern char              g_active_edit_variant[64];
extern CanvasImage       g_variant_bg_override_img;
extern bool              g_has_variant_bg_override;
extern char              g_variant_bg_override_stem[128];
extern char              g_active_skin_curve_name[64];
extern bool              g_active_skin_curve_dirty;

typedef struct {
    char  dispname[128];
    bool  has_skullrot;
    float skullrot;
    bool  is_space;
    bool  has_drawcurve;
    bool  drawcurve;
    bool  has_drawtunnels;
    bool  drawtunnels;
    bool  has_curvecolor;
    char  curvecolor[32];
    bool  has_bgcolor;
    char  bgcolor[32];
    bool  has_destroyall;
    bool  destroyall;
    bool  has_huerot;
    float huerot;
    bool  has_treasurefreq;
    int   treasurefreq;
    bool  has_partime;
    int   partime;
    bool  is_skin_mode;
} ZpEffectiveMapAttrs;

#define ZP_SPACE_STAR_COUNT 1000
typedef struct {
    float    x;
    float    y;
    float    vy;
    uint32_t color;
} ZpSpaceStar;

extern bool              g_in_map_attr_sync;
extern CanvasImage       g_nebula_img;
extern bool              g_has_nebula_img;

void load_zuma_nebula_asset(void);
void zupather_space_engine_init(int cw, int ch);
bool zupather_space_engine_step_ms(double dt_ms, int cw, int ch);
const ZpSpaceStar *zupather_space_get_stars(int *out_count, int *out_w, int *out_h, uint32_t *out_update_cnt);

void zupather_get_effective_map_attrs_for(const char *var_id, ZpEffectiveMapAttrs *out);
void zupather_get_effective_map_attrs(ZpEffectiveMapAttrs *out);
void zupather_set_variant_dispname_by_id(const char *var_id, const char *raw_title);
void zupather_set_active_variant_dispname(const char *raw_title);
void zupather_set_active_variant_attr(uint32_t evf_flag, bool enabled, const char *str_val, float fval, int ival, bool bval);

bool zupather_is_var_default(const char *var_id);
bool zupather_match_when(const char *when_expr, const char *active_var);
int  zupather_find_or_add_variant(const char *id, const char *dispname, const char *thumbnail, const char *image);
bool zupather_variant_exists(const char *var_id);
void zupather_prune_variant_from_when(char *when_expr, size_t cap, const char *removed_id);
bool zupather_remove_variant_at(int idx);
void zupather_register_variants_from_when(const char *when_expr);
void zupather_parse_vars_attr(const char *vars_attr);
void zupather_apply_generic_kv_to_variant(LevelVariantDef *v, const char *name, const char *val, int idx_hint);
void zupather_parse_variant_tag_shorthands(LevelVariantDef *v, const char *tag_text);
void zupather_add_extravar_rule(const LevelExtraVarRule *r);
void zupather_resolve_variant_overrides(const char *var_id, ZpResolvedVariant *out);
void zupather_clear_variant_bg_override(void);
void zupather_refresh_active_variant_preview(void);
void zupather_flush_active_skin_curve(void);
void zupather_set_active_edit_variant(const char *var_id);
void zupather_get_effective_frog(int *out_gx, int *out_gy);
void zupather_set_effective_frog(int gx, int gy);
bool zupather_has_extravar_features(void);
bool zupather_active_variant_is_space(void);
void zupather_get_active_variant_bgcolor(char *out_buf, size_t cap);
void zupather_get_active_variant_dispname(char *out_buf, size_t cap);
int  zupather_collect_variant_curve_names(char out_curves[][128], int max_curves);
int  zupather_collect_variant_image_names(char out_imgs[][128], int max_imgs);
int  zupather_collect_variant_ids(char out_ids[][64], int max_ids);
bool zupather_is_variant_visible(const char *var_id);
void zupather_set_variant_visible(const char *var_id, bool visible);
void zupather_toggle_variant_visible(const char *var_id);
void zupather_set_all_variants_visible(bool visible);
bool zupather_variants_toggle_should_show(void);
bool zupather_toggle_all_variants_visible(void);
bool zupather_should_render_when(const char *when_expr);
void zupather_reset_variants_state(void);
bool zupather_is_frog_visible(void);
bool zupather_is_coin_visible(int idx);
bool zupather_is_cutout_visible(int idx);
bool zupather_is_sprite_visible(int idx);
bool zupather_is_bgalpha_visible(int idx);
void zupather_deselect_hidden_objects(void);
bool zupather_is_custom_asset_path(const char *path);
bool zupather_paths_equal(const char *a, const char *b);
bool zupather_resolve_zuma_custom_path(
    const char *zuma_levels_dir,
    const char *base_dir_or_id,
    const char *raw_path,
    bool prefer_underscore,
    const char *const *exts,
    int ext_count,
    char *out_abs,
    size_t out_sz
);

extern bool          g_mode_canvas;
extern CanvasFitMode g_canvas_fit_mode;
extern CanvasAlignment g_canvas_alignment;
extern bool          g_hud_canvas_collapsed;
extern bool          g_hud_canvas_guide_collapsed;
extern bool          g_cv_affect_element;
extern bool          g_cv_affect_curve;
extern bool          g_cv_affect_overlay;

extern bool          g_hud_preview_guide_collapsed;
extern bool          g_hud_preview_info_collapsed;
extern bool          g_level_preview_active;
extern bool          g_level_preview_stored_state;
extern float         g_preview_anim_distance;
extern float         g_preview_ball_speed;
extern DWORD         g_preview_elapsed_ms;
extern DWORD         g_coin_anim_elapsed_ms;
extern bool          g_in_preview_ball_speed_update;
void sync_level_preview_state(void);
void toggle_level_preview(HWND hwnd);

typedef enum {
    MAP_ATTR_HOVER_NONE = 0,
    MAP_ATTR_HOVER_BALL_SPEED,
    MAP_ATTR_HOVER_TITLE,
    MAP_ATTR_HOVER_SKULLROT,
    MAP_ATTR_HOVER_SPACE,
    MAP_ATTR_HOVER_FROG,
    MAP_ATTR_HOVER_COIN,
    MAP_ATTR_HOVER_TRACKS,
    MAP_ATTR_HOVER_CUTOUTS,
    MAP_ATTR_HOVER_SPRITES,
    MAP_ATTR_HOVER_CANVAS_SIZE,
    MAP_ATTR_HOVER_BACKGROUND,
    MAP_ATTR_HOVER_PROGRESSION,
    MAP_ATTR_HOVER_DRAWCURVE,
    MAP_ATTR_HOVER_DRAWTUNNELS,
    MAP_ATTR_HOVER_CURVECOLOR,
    MAP_ATTR_HOVER_BGCOLOR,
    MAP_ATTR_HOVER_DESTROYALL,
    MAP_ATTR_HOVER_HUEROT,
    MAP_ATTR_HOVER_TREASUREFREQ,
    MAP_ATTR_HOVER_PARTIME
} MapAttrHoverItem;

extern MapAttrHoverItem g_hud_map_attr_hover;
extern int              g_hud_map_attr_hover_y;
const char *get_map_attr_hover_status(MapAttrHoverItem item);

typedef struct {
    bool active;
    bool anchor_below;
    char title[96];
    char tag[96];
    char desc[384];
    int anchor_y;
    RECT panel_rc;
} HudHoverTooltip;
extern HudHoverTooltip g_hud_tool_tooltip;

extern bool          g_mode_element;
extern bool          g_mode_overlay;
extern int           g_overlay_current_prio;
extern HWND          g_btn_overlay;
extern char          g_canvas_folder[MAX_PATH];

extern bool          g_hud_element_collapsed;
extern bool          g_hud_element_guide_collapsed;
extern bool          g_hud_overlay_collapsed;
extern bool          g_hud_overlay_guide_collapsed;
extern int           g_overlay_active_tab;

extern bool          g_adjusting_overlay_priority;
extern int           g_editing_prio_type; /* 0 = Cutout, 1 = Sprite */
extern int           g_editing_prio_idx;
extern int           g_orig_overlay_priority;
extern int           g_pending_overlay_priority;

extern BezierPath   g_paths[MAX_PATHS];
extern int          g_path_count;
extern int          g_active_path_idx;
extern int          g_active_node_idx;
extern bool         g_mode_curve;
extern CurveSubMode g_curve_submode;
extern bool         g_hud_mode_collapsed;
extern bool         g_hud_shortcuts_collapsed;

extern bool         g_var_write_tunnel;
extern uint8_t      g_var_tunnel_val;
extern bool         g_var_write_prio;
extern uint8_t      g_var_prio_val;
extern bool         g_var_write_clamp;
extern float        g_var_clamp_val;
extern bool         g_var_dragging;
extern double       g_var_drag_s_start;
extern double       g_var_drag_s_cur;
extern bool         g_var_hover_active;
extern double       g_var_hover_s;
extern float        g_var_hover_x;
extern float        g_var_hover_y;
extern uint8_t      g_var_hover_tun;
extern uint8_t      g_var_hover_prio;
extern float        g_var_hover_clamp;
extern bool         g_is_dragging_clamp_slider;

/* Zuma's Revenge Path Difficulty Submode Staging & Helpers */
extern ZrCurveParams g_zr_staging_params;
extern bool          g_zr_staging_enabled;
ZrCurveParams *get_active_zr_params(bool **out_has_flag, int *out_path_idx);
void step_zr_diff_field(int field_idx, int dir, bool shift_held);
void apply_zr_diff_preset_active(ZrDiffPreset preset);
void toggle_zr_diff_enabled_active(void);
void toggle_zr_skull_rot_fixed_active(void);
void toggle_zr_diff_flag_active(int flag_idx);
void sync_zr_diff_to_all_paths(void);
bool set_zr_diff_field_from_text(int field_idx, const char *text, bool capture_undo);
void format_zr_diff_field_value(const ZrCurveParams *zr, int field_idx, char *out, size_t out_sz);

extern int          g_hovered_curve_seg_path;
extern int          g_hovered_curve_seg_idx;
extern float        g_hovered_curve_seg_t;
extern float        g_hovered_curve_seg_cx;
extern float        g_hovered_curve_seg_cy;

extern PenDragState g_pen_drag_state;
extern int          g_drag_path_idx;
extern int          g_drag_node_idx;
extern float        g_drag_anchor_start_x;
extern float        g_drag_anchor_start_y;
extern float        g_drag_mouse_start_cx;
extern float        g_drag_mouse_start_cy;
extern int          g_marquee_start_x;
extern int          g_marquee_start_y;
extern int          g_marquee_cur_x;
extern int          g_marquee_cur_y;

extern MarqueeSelectMode g_marquee_mode;
extern bool        *g_marquee_snapshot[MAX_PATHS];
extern int          g_marquee_snapshot_count[MAX_PATHS];

extern ObjDragState      g_obj_drag_state;
extern int               g_obj_marquee_start_x;
extern int               g_obj_marquee_start_y;
extern int               g_obj_marquee_cur_x;
extern int               g_obj_marquee_cur_y;
extern MarqueeSelectMode g_obj_marquee_mode;

extern bool g_snap_frog_selected;
extern bool g_snap_coin_selected[MAX_TREASURE_POINTS];
extern bool g_snap_cutout_selected[MAX_CUTOUTS];
extern bool g_snap_sprite_selected[MAX_SPRITES];
extern bool g_snap_bgalpha_selected[MAX_BG_ALPHAS];

extern HWND g_hwnd_main;
extern HWND g_hwnd_toolbar_left;
extern HWND g_hwnd_toolbar_right;
extern HWND g_hwnd_status;
extern HWND g_btn_frog;
extern HWND g_btn_coin;
extern HWND g_btn_element;
extern HWND g_btn_curve;
extern HWND g_edit_w;
extern HWND g_edit_h;
extern HWND g_btn_apply_size;
extern HWND g_edit_prio;
extern bool g_in_prio_update;
extern HWND g_edit_overlay_opacity;
extern bool g_in_opacity_update;
extern bool g_is_dragging_opacity_slider;
void apply_selected_overlay_opacity(float opacity_01, bool capture_undo);
void sync_overlay_opacity_edit_box(float opacity_01);
extern HWND g_edit_clamp_dist;
extern bool g_in_clamp_dist_update;
void sync_clamp_dist_edit_box(void);
void sync_active_clamp_span_value(float new_val);
void sync_active_prio_span_value(uint8_t new_val);
bool canvas_has_zero_clump_trap(void);
bool canvas_has_teleport(void);
bool canvas_has_extended_loose(void);
bool canvas_has_full_path_teleport(void);
bool bezier_path_has_extra_priority(const BezierPath *path);
bool canvas_has_extra_priority(void);

extern int  g_tb_scroll_x;
extern bool g_is_dragging_thumb;
extern int  g_drag_thumb_mouse_start_x;
extern int  g_drag_thumb_scroll_start;
extern bool g_is_dragging_tb_bg;
extern int  g_drag_bg_mouse_start_x;
extern int  g_drag_bg_scroll_start;

extern int  g_hud_guide_scroll_y;
extern bool g_is_dragging_guide_thumb;
extern int  g_drag_guide_mouse_start_y;
extern int  g_drag_guide_scroll_start;
extern bool g_is_dragging_guide_bg;
extern int  g_drag_guide_bg_mouse_start_y;
extern int  g_drag_guide_bg_scroll_start;

extern int  g_hud_attr_scroll_y;
extern bool g_is_dragging_attr_thumb;
extern int  g_drag_attr_mouse_start_y;
extern int  g_drag_attr_scroll_start;
extern bool g_is_dragging_attr_bg;
extern int  g_drag_attr_bg_mouse_start_y;
extern int  g_drag_attr_bg_scroll_start;

extern int  g_hud_overlay_guide_scroll_y;
extern bool g_is_dragging_ov_guide_thumb;
extern int  g_drag_ov_guide_mouse_start_y;
extern int  g_drag_ov_guide_scroll_start;
extern bool g_is_dragging_ov_guide_bg;
extern int  g_drag_ov_guide_bg_mouse_start_y;
extern int  g_drag_ov_guide_bg_scroll_start;

extern int  g_hud_overlay_tools_scroll_y;
extern bool g_is_dragging_ov_tools_thumb;
extern int  g_drag_ov_tools_mouse_start_y;
extern int  g_drag_ov_tools_scroll_start;
extern bool g_is_dragging_ov_tools_bg;
extern int  g_drag_ov_tools_bg_mouse_start_y;
extern int  g_drag_ov_tools_bg_scroll_start;

extern int  g_hud_element_guide_scroll_y;
extern bool g_is_dragging_el_guide_thumb;
extern int  g_drag_el_guide_mouse_start_y;
extern int  g_drag_el_guide_scroll_start;
extern bool g_is_dragging_el_guide_bg;
extern int  g_drag_el_guide_bg_mouse_start_y;
extern int  g_drag_el_guide_bg_scroll_start;

extern int  g_hud_element_tools_scroll_y;
extern bool g_is_dragging_el_tools_thumb;
extern int  g_drag_el_tools_mouse_start_y;
extern int  g_drag_el_tools_scroll_start;
extern bool g_is_dragging_el_tools_bg;
extern int  g_drag_el_tools_bg_mouse_start_y;
extern int  g_drag_el_tools_bg_scroll_start;

extern int  g_hud_canvas_guide_scroll_y;
extern bool g_is_dragging_cv_guide_thumb;
extern int  g_drag_cv_guide_mouse_start_y;
extern int  g_drag_cv_guide_scroll_start;
extern bool g_is_dragging_cv_guide_bg;
extern int  g_drag_cv_guide_bg_mouse_start_y;
extern int  g_drag_cv_guide_bg_scroll_start;

extern int  g_hud_canvas_tools_scroll_y;
extern bool g_is_dragging_cv_tools_thumb;
extern int  g_drag_cv_tools_mouse_start_y;
extern int  g_drag_cv_tools_scroll_start;
extern bool g_is_dragging_cv_tools_bg;
extern int  g_drag_cv_tools_bg_mouse_start_y;
extern int  g_drag_cv_tools_bg_scroll_start;

extern int  g_hud_preview_guide_scroll_y;
extern bool g_is_dragging_prev_guide_thumb;
extern int  g_drag_prev_guide_mouse_start_y;
extern int  g_drag_prev_guide_scroll_start;
extern bool g_is_dragging_prev_guide_bg;
extern int  g_drag_prev_guide_bg_mouse_start_y;
extern int  g_drag_prev_guide_bg_scroll_start;

extern int  g_hud_preview_info_scroll_y;
extern bool g_is_dragging_prev_info_thumb;
extern int  g_drag_prev_info_mouse_start_y;
extern int  g_drag_prev_info_scroll_start;
extern bool g_is_dragging_prev_info_bg;
extern int  g_drag_prev_info_bg_mouse_start_y;
extern int  g_drag_prev_info_bg_scroll_start;

#define DEFAULT_PREVIEW_BALL_COLORS 6
#define MAX_PREVIEW_BALL_COLORS     256
#define LEVEL_PREVIEW_BALL_COLORS   g_preview_ball_color_count
extern int         g_preview_ball_color_count;
extern CanvasImage g_ball_imgs[MAX_PREVIEW_BALL_COLORS];
extern bool        g_has_ball_imgs[MAX_PREVIEW_BALL_COLORS];
extern int         g_ball_rows[MAX_PREVIEW_BALL_COLORS];
extern int         g_ball_cb_indices[MAX_PREVIEW_BALL_COLORS];
extern CanvasImage g_skull_img;
extern bool        g_has_skull_img;
extern bool        g_luxor_pyramid_mode;
extern CanvasImage g_luxor_hole_img;
extern bool        g_has_luxor_hole_img;
extern CanvasImage g_luxor_hole_rot_img;
extern bool        g_has_luxor_hole_rot_img;
extern int         g_luxor_hole_rot_rows;
extern CanvasImage g_luxor_pitcover_imgs[16];
extern bool        g_has_luxor_pitcover_imgs[16];
#define COLORBLIND_SYMBOL_COUNT 12
extern CanvasImage g_cb_symbol_imgs[COLORBLIND_SYMBOL_COUNT];
extern bool        g_has_cb_symbol_imgs[COLORBLIND_SYMBOL_COUNT];
void load_colorblind_symbols(void);
void free_colorblind_symbols(void);
int  get_preview_ball_cb_index(int color_idx);
const CanvasImage *get_3d_ball_shadow_img(void);
const CanvasImage *get_3d_rolling_ball_strip(int color_idx, int *out_rows);
void free_3d_rolling_ball_cache(void);

bool is_forbidden_zuma_level_id(const char *name);
void format_xml_float(char *out, size_t out_sz, double val);
bool render_zupather_level_thumbnail_to_file(const char *dest_jpg_path);
bool render_zupather_level_thumbnail_for_variant(const char *dest_jpg_path, const char *variant_id);
bool render_zupather_level_thumbnail_for_variant(const char *dest_jpg_path, const char *variant_id);

extern CanvasHandleType g_hovered_canvas_handle;
extern CanvasHandleType g_drag_canvas_handle;
extern int              g_drag_start_w;
extern int              g_drag_start_h;
extern int              g_drag_start_mouse_sx;
extern int              g_drag_start_mouse_sy;
extern float            g_drag_start_radius;

extern bool g_canvas_handle_selected[10];
extern bool g_snap_canvas_handle_selected[10];

extern HWND g_btn_canvas;
extern HWND g_btn_manage_maps;
extern HWND g_btn_manage_layout;
extern HWND g_edit_cv_w;
extern HWND g_edit_cv_h;
extern HWND g_edit_preview_title;

/* Map / Graphics Attributes */
extern bool  g_map_has_skullrot;
extern float g_map_skullrot;
extern bool  g_map_is_space;
extern char  g_map_custom_dir[128];

/* Developer Attributes (Testing Kit) */
extern bool  g_dev_has_drawcurve;
extern bool  g_dev_drawcurve;
extern bool  g_dev_has_drawtunnels;
extern bool  g_dev_drawtunnels;
extern bool  g_dev_has_curvecolor;
extern char  g_dev_curvecolor[32];
extern bool  g_dev_has_bgcolor;
extern char  g_dev_bgcolor[32];
extern bool  g_dev_has_destroyall;
extern bool  g_dev_destroyall;
extern bool  g_dev_has_huerot;
extern float g_dev_huerot;
extern bool  g_dev_has_treasurefreq;
extern int   g_dev_treasurefreq;
extern bool  g_dev_has_partime;
extern int   g_dev_partime;

extern HWND  g_edit_preview_ball_speed;
extern HWND  g_edit_map_skullrot;
extern HWND  g_edit_dev_curvecolor;
extern HWND  g_edit_dev_bgcolor;
extern HWND  g_edit_dev_huerot;
extern HWND  g_edit_dev_treasurefreq;
extern HWND  g_edit_dev_partime;
extern HWND  g_edit_zr_diff[14];
extern bool  g_in_zr_diff_edit_update;

void reset_map_and_dev_attributes(void);

extern HWND g_active_modal_dlg;

/* Performance & History Preferences */
extern bool g_perf_direct_blit;
extern bool g_perf_hud_cache;
extern bool g_perf_smooth_scroll;
extern int  g_undo_limit;
void invalidate_hud_cache(void);

extern bool  g_show_grid;
extern bool  g_show_curve;
extern bool  g_show_skull;
extern bool  g_show_frog;
extern bool  g_show_coin;
extern bool  g_show_cutout;
extern bool  g_show_sprite;
extern bool  g_show_bgalpha;
extern bool  g_show_rolling_balls;
extern bool  g_3d_rolling_balls;
extern bool  g_animate_media;
extern bool  g_colorblind_mode;
extern float g_zoom;
extern float g_pan_x;
extern float g_pan_y;
extern bool  g_is_panning;
extern POINT g_last_mouse_pos;

extern float g_canvas_mouse_x;
extern float g_canvas_mouse_y;
extern bool  g_mouse_inside_canvas;

/* Functions in zupather_state.c */
bool zp_is_win10_dark_mode_supported(void);
bool zp_is_winxp_or_older(void);
bool is_system_dark_mode(void);
void apply_theme_preference(HWND hwnd, AppThemePreference pref);
const ThemeColors *get_theme(void);
void draw_menu_nc_bottom_line(HWND hWnd, COLORREF bg_color);
void update_window_theme_attributes(HWND hwnd, bool is_dark);
void apply_control_dark_mode(HWND hwnd_ctrl, bool is_dark);
void apply_theme(HWND hwnd, AppTheme new_theme);
void create_main_menu(HWND hwnd);
void load_frog_sprite(void);
void load_coin_sprite(void);
void free_cutout(LevelCutout *co);
void free_sprite(LevelSprite *sp);
void free_bgalpha(LevelBackgroundAlpha *ba);
void sync_cutout_image_names(void);
void sync_sprite_image_names(void);
void sync_bgalpha_image_names(void);
int  overlay_effective_pri(int raw_pri);
int  overlay_next_xml_order(void);
int  overlay_compare_z(int pri_a, int ord_a, int type_a, int pri_b, int ord_b, int type_b);
bool overlay_cutout_covers_sprite(const LevelCutout *co, const LevelSprite *sp);
bool overlay_shift_selected_z_order(HWND hwnd, int delta);
void free_pending_cutout(void);
void free_pending_sprite(void);
void free_pending_bgalpha(void);
bool trigger_replace_selected_overlay_image(HWND hwnd);
void generate_cutout_masks_internal(
    HBITMAP src_hbm, int w, int h,
    HBITMAP *out_hbm_light, HDC *out_hdc_light,
    HBITMAP *out_hbm_dark, HDC *out_hdc_dark
);
void cutout_generate_masks(LevelCutout *co);
HDC  cutout_ensure_active_mask(LevelCutout *co, bool is_dark);
void generate_bgalpha_masks_internal(
    HBITMAP src_hbm, int w, int h,
    HBITMAP *out_hbm_light, HDC *out_hdc_light,
    HBITMAP *out_hbm_dark, HDC *out_hdc_dark
);
void bgalpha_generate_masks(LevelBackgroundAlpha *ba);
HDC  bgalpha_ensure_active_mask(LevelBackgroundAlpha *ba, bool is_dark);
void load_default_cutout_sprite(void);
void load_default_sprite_sprite(void);
void load_default_bgalpha_sprite(void);
void load_level_preview_assets(void);
void enter_preview_mode(HWND hwnd);
void set_canvas_title_sanitized(const char *raw_title);
void sync_canvas_title_everywhere(const char *new_title, HWND sender_hwnd);
bool resolve_cutout_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
bool resolve_sprite_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
bool resolve_bgalpha_image_in_folder(const char *folder, const char *image_name, CanvasImage *out_img);
void toggle_overlay_mode(HWND hwnd);
void trigger_add_cutout(HWND hwnd);
void trigger_add_sprite(HWND hwnd);
void trigger_add_bgalpha(HWND hwnd);
void init_fonts(void);
void destroy_fonts(void);
int get_workspace_height(HWND hwnd);
void get_canvas_screen_rect(int client_w, int work_h, RECT *out_rc);
void screen_to_canvas(int client_w, int work_h, int sx, int sy, float *out_cx, float *out_cy);
void update_status_bar(void);
void zoom_to_fit(HWND hwnd);
void set_canvas_size(HWND hwnd, int new_w, int new_h);
void free_marquee_snapshot(void);
void deselect_all_objects(void);
int get_selected_object_count(void);
int get_active_selected_bgalpha_idx(void);
int get_active_selected_cutout_idx(void);
int get_active_selected_sprite_idx(void);
void start_overlay_priority_adjustment(HWND hwnd, int type, int idx);
void confirm_overlay_priority_adjustment(HWND hwnd);
void cancel_overlay_priority_adjustment(HWND hwnd);
void toggle_overlay_variable_mode(HWND hwnd);
bool cycle_overlay_selection_at(HWND hwnd, float cx, float cy);
void snapshot_object_selection(void);
void snap_vector_45_deg(float dx, float dy, float *out_dx, float *out_dy);
void handle_select_all(HWND hwnd);
void handle_invert_selection(HWND hwnd);
void handle_deselect_all(HWND hwnd);
void toggle_canvas_mode(HWND hwnd);
void shift_all_canvas_objects(int dx, int dy);
void deselect_all_canvas_handles(void);
void select_all_canvas_handles(void);
void invert_canvas_handle_selection(void);
bool is_any_canvas_handle_selected(void);
int get_selected_canvas_handle_count(void);
void snapshot_canvas_handle_selection(void);
void get_canvas_handle_screen_point(int client_w, int work_h, CanvasHandleType ht, int *out_x, int *out_y);
void update_canvas_handle_marquee_selection(int min_sx, int min_sy, int max_sx, int max_sy, int client_w, int work_h);

/* Zuma Deluxe / ZuCompleluxe 33 Sequential Affinity Blend Modes */
typedef enum {
    BLEND_MODE_NORMAL         = 0,
    BLEND_MODE_PIGMENT        = 1,
    BLEND_MODE_DARKEN         = 2,
    BLEND_MODE_MULTIPLY       = 3,
    BLEND_MODE_COLOR_BURN     = 4,
    BLEND_MODE_LINEAR_BURN    = 5,
    BLEND_MODE_DARKER_COLOR   = 6,
    BLEND_MODE_LIGHTEN        = 7,
    BLEND_MODE_SCREEN         = 8,
    BLEND_MODE_COLOR_DODGE    = 9,
    BLEND_MODE_ADD            = 10,
    BLEND_MODE_LIGHTER_COLOR  = 11,
    BLEND_MODE_OVERLAY        = 12,
    BLEND_MODE_SOFT_LIGHT     = 13,
    BLEND_MODE_HARD_LIGHT     = 14,
    BLEND_MODE_VIVID_LIGHT    = 15,
    BLEND_MODE_LINEAR_LIGHT   = 16,
    BLEND_MODE_PIN_LIGHT      = 17,
    BLEND_MODE_HARD_MIX       = 18,
    BLEND_MODE_DIFFERENCE     = 19,
    BLEND_MODE_EXCLUSION      = 20,
    BLEND_MODE_SUBTRACT       = 21,
    BLEND_MODE_DIVIDE         = 22,
    BLEND_MODE_HUE            = 23,
    BLEND_MODE_SATURATION     = 24,
    BLEND_MODE_COLOR          = 25,
    BLEND_MODE_LUMINOSITY     = 26,
    BLEND_MODE_AVERAGE        = 27,
    BLEND_MODE_NEGATION       = 28,
    BLEND_MODE_REFLECT        = 29,
    BLEND_MODE_GLOW           = 30,
    BLEND_MODE_CONTRAST_NEGATE= 31,
    BLEND_MODE_ERASE          = 32,
    BLEND_MODE_COUNT          = 33
} ZumaBlendMode;

const char *get_zuma_blend_mode_name(int mode);
const char *get_zuma_blend_mode_xml_key(int mode);
const char *get_zuma_blend_mode_category(int mode);
int parse_zuma_blend_mode(const char *str);
void show_blend_mode_popup_menu(HWND hwnd, int screen_x, int screen_y, bool is_cutout);

#define MAX_BEZIER_NODES 1024

typedef struct {
    int canvas_w, canvas_h;
    float frog_x, frog_y;
    float coin_x[MAX_TREASURE_POINTS], coin_y[MAX_TREASURE_POINTS];
    float cutout_x[MAX_CUTOUTS], cutout_y[MAX_CUTOUTS];
    float cutout_w[MAX_CUTOUTS], cutout_h[MAX_CUTOUTS];
    float sprite_x[MAX_SPRITES], sprite_y[MAX_SPRITES];
    float sprite_w[MAX_SPRITES], sprite_h[MAX_SPRITES];
    float bgalpha_x[MAX_BG_ALPHAS], bgalpha_y[MAX_BG_ALPHAS];
    float bgalpha_w[MAX_BG_ALPHAS], bgalpha_h[MAX_BG_ALPHAS];
    float pan_x, pan_y;
    int path_count;
    struct {
        int node_count;
        float node_x[MAX_BEZIER_NODES];
        float node_y[MAX_BEZIER_NODES];
        float hin_x[MAX_BEZIER_NODES];
        float hin_y[MAX_BEZIER_NODES];
        float hout_x[MAX_BEZIER_NODES];
        float hout_y[MAX_BEZIER_NODES];
        double node_s[MAX_BEZIER_NODES];
        int span_count;
        float span_off_c[256];
        float span_off_d[256];
    } paths[MAX_PATHS];
} CanvasDragSnapshot;

extern CanvasDragSnapshot g_canvas_drag_snap;
void zupather_sync_subpixel_state(void);
void zupather_reset_all_subpixel_state(void);
void snapshot_canvas_drag_state(void);
void apply_canvas_drag_shift(float shift_x, float shift_y);
void apply_canvas_transform(int old_w, int old_h, int new_w, int new_h, float unchk_shift_x, float unchk_shift_y, bool is_resize);
void resize_canvas_with_transform(HWND hwnd, int new_w, int new_h);
void hibernate_hidden_or_paused_media(bool animate_enabled, bool reset_to_frame0);

void toggle_element_mode(HWND hwnd);
void refresh_toolbar_buttons(void);
void update_window_title(void);

/* Save & Open Progress Feedback System */
typedef void (*SaveProgressFn)(const char *status_msg, int pct);
void set_save_progress_handler(SaveProgressFn fn);
void update_save_progress(const char *status_msg, int pct);

typedef void (*OpenProgressFn)(const char *status_msg, int pct);
void set_open_progress_handler(OpenProgressFn fn);
void update_open_progress(const char *status_msg, int pct);

/* Zuma Deluxe Directory Configuration */
typedef enum {
    ZUMA_LINK_EXTERNAL = 0,
    ZUMA_LINK_ZULAUNCHER = 1
} ZumaLinkMode;

extern char g_zuma_levels_dir[MAX_PATH];
extern char g_zuma_root_dir[MAX_PATH];
extern bool g_has_zuma_dir;
extern bool g_use_zuma_assets;

extern bool g_zulauncher_detected;
extern char g_zulauncher_root[MAX_PATH];
extern ZumaLinkMode g_zuma_link_mode;
extern char g_zulauncher_mod[128];
extern char g_zulauncher_patch[128];
extern char g_zuma_ext_levels_dir[MAX_PATH];
extern char g_zuma_ext_root_dir[MAX_PATH];

void zp_detect_zulauncher_host(void);
void zp_apply_zuma_link_state(void);
int  zp_list_zulauncher_mods(char out_names[][128], int max_items);
int  zp_get_zuma_search_roots(char out_roots[][MAX_PATH], int max_roots);
int  zp_get_zuma_sub_dirs(const char *subdir_name, char out_dirs[][MAX_PATH], int max_dirs);
void zp_format_active_zuma_summary(char *out_buf, size_t max_len);

bool get_zuma_images_dir(char *out_dir, size_t max_len);
bool get_zuma_properties_dir(char *out_dir, size_t max_len);
bool zp_is_zuma_module_enabled(const char *root_dir, const char *requires_list);
bool zp_find_resource_manifest_image(
    const char *root_dir,
    const char *name,
    char *out_path, size_t max_path_len,
    char *out_alpha, size_t max_alpha_len,
    char *out_subdir, size_t max_subdir_len,
    int *out_cols, int *out_rows
);
void zupather_get_coin_frame_dims(int *out_w, int *out_h, int *out_rows, int *out_cols);
bool load_zuma_game_image_with_alpha(const char *images_dir, const char *base_name, const char *alpha_name, CanvasImage *out_img);
void reload_all_game_assets(void);

void load_zuma_config(void);
void save_zuma_config(void);
extern bool g_win_placement_loaded;
extern int  g_win_normal_x;
extern int  g_win_normal_y;
extern int  g_win_normal_w;
extern int  g_win_normal_h;
extern bool g_win_maximized;
void capture_main_window_placement(HWND hwnd);

/* Persistent Shared Selection & Scroll State ([UIState] in canvas/zupathconf.inf) */
extern char g_ui_open_canvas_sel[128];
extern int  g_ui_open_canvas_scroll;
extern char g_ui_mapmgr_zuma_sel[128];
extern int  g_ui_mapmgr_zuma_scroll;
extern char g_ui_mapmgr_canvas_sel[128];
extern int  g_ui_mapmgr_canvas_scroll;
extern int  g_ui_mapmgr_focused_pane;
extern char g_ui_save_asset_sel[64];
extern int  g_ui_save_asset_scroll_x;
extern char g_ui_variants_sel[64];
extern int  g_ui_variants_scroll;
extern int  g_ui_settings_safeguard_idx;
extern int  g_ui_settings_scroll_y;
HRESULT zp_dwm_set_window_attribute(HWND hwnd, DWORD attr, LPCVOID val, DWORD cb);
HRESULT zp_set_window_theme(HWND hwnd, LPCWSTR subApp, LPCWSTR subId);

/* Dismissed Warning Prompts (Session & Permanent) */
extern bool g_suppress_warn_teleport_session;
extern bool g_suppress_warn_teleport_perm;
extern bool g_suppress_warn_clump_trap_session;
extern bool g_suppress_warn_clump_trap_perm;
extern bool g_suppress_warn_clump_loose_session;
extern bool g_suppress_warn_clump_loose_perm;
extern bool g_suppress_warn_extra_paths_session;
extern bool g_suppress_warn_extra_paths_perm;
extern bool g_suppress_warn_path_limit_session;
extern bool g_suppress_warn_path_limit_perm;
extern bool g_suppress_warn_webp_session;
extern bool g_suppress_warn_webp_perm;
extern bool g_suppress_warn_extreme_curve_session;
extern bool g_suppress_warn_extreme_curve_perm;
extern bool g_suppress_warn_priority_session;
extern bool g_suppress_warn_priority_perm;
extern bool g_suppress_warn_extravar_session;
extern bool g_suppress_warn_extravar_perm;
extern bool g_suppress_warn_colorblind_session;
extern bool g_suppress_warn_colorblind_perm;
extern bool g_suppress_warn_zrdiff_session;
extern bool g_suppress_warn_zrdiff_perm;

bool is_warning_suppressed_teleport(void);
bool is_warning_suppressed_clump_trap(void);
bool is_warning_suppressed_clump_loose(void);
bool is_warning_suppressed_extra_paths(void);
bool is_warning_suppressed_path_limit(void);
bool is_warning_suppressed_webp(void);
bool is_warning_suppressed_extreme_curve(void);
bool is_warning_suppressed_priority(void);
bool is_warning_suppressed_extravar(void);
bool is_warning_suppressed_colorblind(void);
bool is_warning_suppressed_zrdiff(void);

void reset_session_warnings(void);
void reset_all_warnings(void);

/* Splash Screen State & Assets */
extern CanvasImage g_splash_img;
extern bool g_has_splash_img;
void load_splash_image(void);
void free_splash_image(void);
void draw_github_svg_logo(HDC hdc, int dest_x, int dest_y, int dest_size, COLORREF color);
void draw_gitlab_svg_logo(HDC hdc, int dest_x, int dest_y, int dest_size, COLORREF color);

/* Splash Screen Hit-testing (Shared for Workspace when !g_has_canvas) */
extern RECT g_splash_rc_github;
extern RECT g_splash_rc_gitlab;
extern RECT g_splash_rc_new;
extern RECT g_splash_rc_open;
extern RECT g_splash_rc_map;
extern int g_splash_hover_item; /* 0=none, 1=github, 2=new, 3=open, 4=map, 5=gitlab */

/* ============================================================================
 * Application Error Logging & Crash Handling
 * ============================================================================ */
void init_error_handler(void);
void log_app_error(const char *category, const char *fmt, ...);

#endif /* ZUPATHER_STATE_H */
