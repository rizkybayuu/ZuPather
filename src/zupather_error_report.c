/* zupather_error_report.c - Clay Hybrid Diagnostic Console Crash Reporter
 *
 * Parity with ZuCompleluxe's zumaerrorreport.c:
 * Adaptive Dark/Light 656x540 Clay dialog with syntax-highlighted diagnostic
 * console, 2-axis 6px scrollbars, Copy Report, Open Log Folder, and pre-filled
 * GitHub/GitLab New Issue links targeting rizkybayuu/ZuPather.
 * Works natively on both Windows (WinXP SP3 -> Win11) and Linux (GTK3/Cairo).
 */

#include "zupather_error_report.h"
#include "zupather_state.h"
#include "ui/clay.h"

#if defined(__linux__) || defined(__APPLE__)
#include <unistd.h>
#include <sys/stat.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZER_CLIENT_W        656
#define ZER_CLIENT_H        540
#define ZER_MAX_LINES       256
#define ZER_LINE_CAP        512
#define ZER_LINE_H          16
#define IDT_ZER_COPIED      9501

#define ZER_GITHUB_NEW_ISSUE_URL "https://github.com/rizkybayuu/ZuPather/issues/new"
#define ZER_GITLAB_NEW_ISSUE_URL "https://gitlab.com/rizkybayuu/ZuPather/-/issues/new"
#define ZER_EDITION_LABEL        "ZuPather " ZUPATHER_VERSION_STR

enum {
    ZER_FONT_NORMAL = 0,
    ZER_FONT_BOLD,
    ZER_FONT_TITLE,
    ZER_FONT_MONO,
    ZER_FONT_MONO_BOLD,
    ZER_FONT_SMALL_BOLD,
    ZER_FONT_COUNT
};

typedef struct {
    COLORREF bg;
    COLORREF hdr_bg;
    COLORREF border;
    COLORREF text_pri;
    COLORREF text_sec;
    COLORREF text_dim;
    COLORREF error;
    COLORREF success;
    COLORREF badge_bg;
    COLORREF badge_bd;
    COLORREF badge_fg;
    COLORREF btn_def_bg;
    COLORREF btn_hov_bg;
    COLORREF btn_down_bg;
    COLORREF btn_def_bd;
    COLORREF btn_hov_bd;
    COLORREF btn_pri_bd;
    COLORREF btn_pri_hov_bd;
    COLORREF btn_txt;
    COLORREF con_bg;
    COLORREF con_bd;
    COLORREF con_red;
    COLORREF con_green;
    COLORREF con_amber;
    COLORREF con_blue;
    COLORREF con_sec;
    COLORREF sb_track;
    COLORREF sb_thumb;
    COLORREF sb_thumb_hov;
} ZpErrPal;

static uint8_t     *s_zer_arena      = NULL;
static Clay_Context *s_zer_clay_ctx  = NULL;
static HFONT        s_zer_fonts[ZER_FONT_COUNT] = { NULL };
static HDC          s_zer_measure_dc = NULL;
static BOOL         s_zer_dark       = FALSE;
static HWND         s_zer_hwnd       = NULL;
static bool         s_zer_copied     = false;
static bool         s_zer_done       = false;

static char         s_zer_title[160]        = "Fatal Application Error";
static char         s_zer_summary[320]      = "ZuPather encountered an unexpected error.";
static char         s_zer_loc[160]          = "ZuPather";
static char         s_zer_log_path[MAX_PATH]= "error.txt";
static char         s_zer_report[16384];
static char       (*s_zer_lines)[ZER_LINE_CAP] = NULL;
static int          s_zer_line_cnt   = 0;

static int          s_zer_scroll_l   = 0;
static int          s_zer_max_l      = 0;
static int          s_zer_vis_l      = 10;
static int          s_zer_scroll_x   = 0;
static int          s_zer_max_x      = 0;
static int          s_zer_view_w     = 300;
static bool         s_zer_drag_v     = false;
static bool         s_zer_drag_h     = false;
static bool         s_zer_drag_pan   = false;
static bool         s_zer_pan_moved  = false;
static bool         s_zer_mouse_down = false;
static int          s_zer_pan_lx     = 0;
static int          s_zer_pan_ly     = 0;
static int          s_zer_pan_accy   = 0;
static int          s_zer_drag_pt    = 0;
static int          s_zer_drag_val   = 0;
static int          s_zer_mx         = -1;
static int          s_zer_my         = -1;

static RECT         s_rc_console     = {0};
static RECT         s_rc_v_track     = {0};
static RECT         s_rc_v_thumb     = {0};
static RECT         s_rc_h_track     = {0};
static RECT         s_rc_h_thumb     = {0};
static RECT         s_rc_btn_copy    = {0};
static RECT         s_rc_btn_folder  = {0};
static RECT         s_rc_btn_github  = {0};
static RECT         s_rc_btn_gitlab  = {0};
static RECT         s_rc_btn_close   = {0};

static bool zer_pt_in_rc(const RECT *rc, int x, int y) {
    return (x >= rc->left && x < rc->right && y >= rc->top && y < rc->bottom);
}

static BOOL zer_detect_dark_mode(void) {
    if (g_theme_preference == THEME_PREF_DARK) return TRUE;
    if (g_theme_preference == THEME_PREF_LIGHT) return FALSE;
#if defined(_WIN32) && !defined(__APPLE__)
    HKEY hKey = NULL;
    DWORD val = 1, sz = sizeof(val);
    if (RegOpenKeyExA(HKEY_CURRENT_USER,
                      "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        if (RegQueryValueExA(hKey, "AppsUseLightTheme", NULL, NULL, (LPBYTE)&val, &sz) == ERROR_SUCCESS) {
            RegCloseKey(hKey);
            return (val == 0) ? TRUE : FALSE;
        }
        RegCloseKey(hKey);
    }
#elif defined(__APPLE__)
    if (zp_macos_is_system_dark_mode()) return TRUE;
#elif defined(__linux__)
    const char *gtk = getenv("GTK_THEME");
    if (gtk && (strstr(gtk, "dark") || strstr(gtk, "Dark"))) return TRUE;
#endif
    return (g_current_theme == THEME_DARK) ? TRUE : FALSE;
}

static void zer_get_palette(BOOL dark, ZpErrPal *p) {
    if (dark) {
        p->bg             = RGB(32,  32,  36);
        p->hdr_bg         = RGB(38,  38,  44);
        p->border         = RGB(65,  65,  72);
        p->text_pri       = RGB(235, 235, 240);
        p->text_sec       = RGB(160, 160, 168);
        p->text_dim       = RGB(130, 130, 138);
        p->error          = RGB(248, 113, 113);
        p->success        = RGB(74,  222, 128);
        p->badge_bg       = RGB(45,  25,  25);
        p->badge_bd       = RGB(160, 45,  45);
        p->badge_fg       = RGB(239, 68,  68);
        p->btn_def_bg     = RGB(45,  45,  48);
        p->btn_hov_bg     = RGB(55,  55,  60);
        p->btn_down_bg    = RGB(35,  35,  38);
        p->btn_def_bd     = RGB(75,  75,  82);
        p->btn_hov_bd     = RGB(100, 100, 108);
        p->btn_pri_bd     = RGB(0,   120, 215);
        p->btn_pri_hov_bd = RGB(30,  144, 255);
        p->btn_txt        = RGB(240, 240, 245);
        p->con_bg         = RGB(18,  20,  25);
        p->con_bd         = RGB(42,  48,  60);
        p->con_red        = RGB(224, 108, 117);
        p->con_green      = RGB(152, 195, 121);
        p->con_amber      = RGB(229, 192, 123);
        p->con_blue       = RGB(97,  175, 239);
        p->con_sec        = RGB(160, 168, 182);
        p->sb_track       = RGB(25,  28,  35);
        p->sb_thumb       = RGB(65,  75,  90);
        p->sb_thumb_hov   = RGB(95,  105, 125);
    } else {
        p->bg             = RGB(240, 240, 240);
        p->hdr_bg         = RGB(255, 255, 255);
        p->border         = RGB(180, 180, 185);
        p->text_pri       = RGB(20,  20,  20);
        p->text_sec       = RGB(105, 105, 112);
        p->text_dim       = RGB(130, 130, 135);
        p->error          = RGB(220, 38,  38);
        p->success        = RGB(22,  128, 61);
        p->badge_bg       = RGB(254, 242, 242);
        p->badge_bd       = RGB(239, 68,  68);
        p->badge_fg       = RGB(220, 38,  38);
        p->btn_def_bg     = RGB(240, 240, 243);
        p->btn_hov_bg     = RGB(229, 231, 236);
        p->btn_down_bg    = RGB(204, 206, 212);
        p->btn_def_bd     = RGB(180, 180, 185);
        p->btn_hov_bd     = RGB(160, 160, 165);
        p->btn_pri_bd     = RGB(0,   102, 204);
        p->btn_pri_hov_bd = RGB(0,   102, 204);
        p->btn_txt        = RGB(20,  20,  25);
        p->con_bg         = RGB(244, 246, 250);
        p->con_bd         = RGB(218, 222, 230);
        p->con_red        = RGB(185, 45,  40);
        p->con_green      = RGB(22,  125, 50);
        p->con_amber      = RGB(175, 110, 10);
        p->con_blue       = RGB(24,  90,  175);
        p->con_sec        = RGB(85,  92,  105);
        p->sb_track       = RGB(232, 236, 242);
        p->sb_thumb       = RGB(175, 182, 195);
        p->sb_thumb_hov   = RGB(140, 148, 160);
    }
}

static COLORREF zer_log_line_color(const char *s, const ZpErrPal *th) {
    if (!s) return th->con_sec;
    if (strstr(s, "FATAL") || strstr(s, "EXCEPTION") || strstr(s, "SIG") ||
        strstr(s, "[ERROR]") || strstr(s, "Access Violation") || strstr(s, "Faulting")) {
        return th->con_red;
    }
    if (strstr(s, "[OK]") || strstr(s, "[SUCCESS]") || strstr(s, "Version")) {
        return th->con_green;
    }
    if (strstr(s, "Registers") || strstr(s, "Stack Backtrace") || strstr(s, "RVA:") ||
        strstr(s, "Time:") || strstr(s, "Session Crashed") || strstr(s, "Signal")) {
        return th->con_amber;
    }
    if (strstr(s, "ZuPather") || strstr(s, "Application State") ||
        strstr(s, "Active Canvas") || strstr(s, "Mode:") || strstr(s, "Architecture")) {
        return th->con_blue;
    }
    return th->con_sec;
}

static void zer_split_lines(const char *report) {
    if (!s_zer_lines) {
        s_zer_lines = (char (*)[ZER_LINE_CAP])calloc(ZER_MAX_LINES, sizeof(*s_zer_lines));
    }
    s_zer_line_cnt = 0;
    if (!s_zer_lines || !report) return;
    const char *p = report;
    while (*p && s_zer_line_cnt < ZER_MAX_LINES) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && p[len - 1] == '\r') len--;
        if (len >= ZER_LINE_CAP) len = ZER_LINE_CAP - 1;
        memcpy(s_zer_lines[s_zer_line_cnt], p, len);
        s_zer_lines[s_zer_line_cnt][len] = '\0';
        s_zer_line_cnt++;
        if (!nl) break;
        p = nl + 1;
    }
}

#if defined(_WIN32) && !defined(__APPLE__)
static void zer_to_crlf(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    if (!src || !dst || cap < 2) return;
    for (size_t i = 0; src[i] && j + 3 < cap; ++i) {
        if (src[i] == '\n' && (i == 0 || src[i - 1] != '\r')) {
            dst[j++] = '\r';
            dst[j++] = '\n';
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}
#endif

static size_t zer_url_encoded_char_len(unsigned char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == ' ') {
        return 1u;
    }
    return 3u;
}

static size_t zer_url_encoded_len(const char *s) {
    size_t total = 0u;
    if (!s) return 0u;
    for (size_t i = 0u; s[i]; ++i) {
        total += zer_url_encoded_char_len((unsigned char)s[i]);
    }
    return total;
}

static void zer_url_encode(const char *src, char *dst, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    if (!src || !dst || cap < 4) return;
    for (size_t i = 0; src[i] && j + 4 < cap; ++i) {
        unsigned char c = (unsigned char)src[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            dst[j++] = (char)c;
        } else if (c == ' ') {
            dst[j++] = '+';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[(c >> 4) & 0xF];
            dst[j++] = hex[c & 0xF];
        }
    }
    dst[j] = '\0';
}

static void zer_copy_to_clipboard(HWND hwnd, const char *text) {
    if (!text) return;
#if defined(_WIN32) && !defined(__APPLE__)
    char *crlf = (char *)malloc(24576);
    const char *use = text;
    if (crlf) {
        zer_to_crlf(text, crlf, 24576);
        use = crlf;
    }
    size_t len = strlen(use);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len + 1);
    if (hMem) {
        void *ptr = GlobalLock(hMem);
        if (ptr) {
            memcpy(ptr, use, len + 1);
            GlobalUnlock(hMem);
            if (OpenClipboard(hwnd)) {
                EmptyClipboard();
                if (!SetClipboardData(CF_TEXT, hMem)) {
                    GlobalFree(hMem);
                }
                CloseClipboard();
                if (crlf) free(crlf);
                return;
            }
        }
        GlobalFree(hMem);
    }
    if (crlf) free(crlf);
#elif defined(__APPLE__)
    (void)hwnd;
    zp_macos_set_clipboard_text(text);
#else
    (void)hwnd;
    extern BOOL zp_linux_set_clipboard_text(const char *text);
    zp_linux_set_clipboard_text(text);
#endif
}

static void zer_open_log_folder(void) {
    char dir[MAX_PATH] = {0};
    snprintf(dir, sizeof(dir), "%s", s_zer_log_path[0] ? s_zer_log_path : ".");
    char *s1 = strrchr(dir, '\\');
    char *s2 = strrchr(dir, '/');
    char *s = (s1 && s2) ? ((s1 > s2) ? s1 : s2) : (s1 ? s1 : s2);
    if (s) {
        *s = '\0';
        if (!dir[0]) snprintf(dir, sizeof(dir), "/");
    } else {
        snprintf(dir, sizeof(dir), ".");
    }
    ShellExecuteA(NULL, "open", dir, NULL, NULL, SW_SHOWNORMAL);
}

static bool zer_open_issue_url(HWND hwnd, bool is_github) {
    size_t max_url_bytes = 7600u;
#if defined(_WIN32) && !defined(__APPLE__)
    typedef DWORD (WINAPI *PFN_GetVersion)(void);
    HMODULE hk = GetModuleHandleA("kernel32.dll");
    PFN_GetVersion pGV = hk ? (PFN_GetVersion)(uintptr_t)GetProcAddress(hk, "GetVersion") : NULL;
    if (pGV) {
        DWORD os_maj = (DWORD)(pGV() & 0xFFu);
        if (os_maj < 6u) max_url_bytes = 2000u;
    }
    const char *plat = "Windows";
#elif defined(__APPLE__)
    const char *plat = "macOS";
#elif defined(__linux__)
    const char *plat = "Linux";
#else
    const char *plat = "Desktop";
#endif

    const char *base_url = is_github ? ZER_GITHUB_NEW_ISSUE_URL : ZER_GITLAB_NEW_ISSUE_URL;
    const char *q_prefix = is_github ? "?title=" : "?issue[title]=";
    const char *q_mid    = is_github ? "&body="  : "&issue[description]=";

    char raw_title[256];
    snprintf(raw_title, sizeof(raw_title), "[Crash Report] %s (%s)",
             s_zer_title[0] ? s_zer_title : "Fatal Error", ZER_EDITION_LABEL);

    char enc_title[768];
    zer_url_encode(raw_title, enc_title, sizeof(enc_title));

    char md_head[768];
    snprintf(md_head, sizeof(md_head),
             "### Environment\n"
             "- **Version**: %s\n"
             "- **Platform**: %s\n"
             "- **Location**: `%s`\n\n"
             "### Summary\n%s\n\n"
             "### Crash Log (`error.txt`)\n```\n",
             ZER_EDITION_LABEL, plat,
             s_zer_loc[0] ? s_zer_loc : "Unknown",
             s_zer_summary);
    const char *md_tail = "\n```\n";

    size_t url_fixed = strlen(base_url) + strlen(q_prefix) + strlen(enc_title) + strlen(q_mid)
                     + zer_url_encoded_len(md_head) + zer_url_encoded_len(md_tail);
    size_t avail_enc = (max_url_bytes > url_fixed) ? (max_url_bytes - url_fixed) : 0u;

    const char *trunc_notice = "\n... (truncated due to URL limit - full error.txt copied to clipboard)";
    size_t raw_len = strlen(s_zer_report);
    bool was_truncated = false;

    if (zer_url_encoded_len(s_zer_report) > avail_enc) {
        was_truncated = true;
        size_t notice_enc = zer_url_encoded_len(trunc_notice);
        size_t report_budget = (avail_enc > notice_enc) ? (avail_enc - notice_enc) : 0u;
        size_t enc = 0u;
        raw_len = 0u;
        while (s_zer_report[raw_len]) {
            size_t cl = zer_url_encoded_char_len((unsigned char)s_zer_report[raw_len]);
            if (enc + cl > report_budget) break;
            enc += cl;
            raw_len++;
        }
        while (raw_len > 0u && ((unsigned char)s_zer_report[raw_len] & 0xC0u) == 0x80u) {
            raw_len--;
        }
        size_t search_start = (raw_len > 120u) ? (raw_len - 120u) : 0u;
        for (size_t k = raw_len; k > search_start; --k) {
            if (s_zer_report[k - 1u] == '\n') {
                raw_len = k - 1u;
                break;
            }
        }
    }

    size_t head_len = strlen(md_head);
    size_t notice_len = was_truncated ? strlen(trunc_notice) : 0u;
    size_t tail_len = strlen(md_tail);
    size_t raw_desc_cap = head_len + raw_len + notice_len + tail_len + 1u;
    size_t enc_desc_cap = max_url_bytes + 512u;
    size_t url_cap = strlen(base_url) + strlen(q_prefix) + strlen(enc_title) + strlen(q_mid) + enc_desc_cap + 64u;

    char *raw_desc = (char *)malloc(raw_desc_cap);
    char *enc_desc = (char *)malloc(enc_desc_cap);
    char *url      = (char *)malloc(url_cap);
    if (!raw_desc || !enc_desc || !url) {
        free(raw_desc);
        free(enc_desc);
        free(url);
        return false;
    }

    snprintf(raw_desc, raw_desc_cap, "%s%.*s%s%s",
             md_head,
             (int)raw_len, s_zer_report,
             was_truncated ? trunc_notice : "",
             md_tail);

    zer_url_encode(raw_desc, enc_desc, enc_desc_cap);
    snprintf(url, url_cap, "%s%s%s%s%s",
             base_url, q_prefix, enc_title, q_mid, enc_desc);

    if (was_truncated && hwnd) {
        zer_copy_to_clipboard(hwnd, s_zer_report);
    }

    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);

    free(raw_desc);
    free(enc_desc);
    free(url);
    return was_truncated;
}

static void zer_ensure_fonts(void) {
    if (s_zer_fonts[ZER_FONT_NORMAL]) return;
    const char *ui_face = "Atkinson Hyperlegible";
    const char *mono_face = "JetBrains Mono";
#if defined(_WIN32) && !defined(__APPLE__)
    ui_face = "Segoe UI";
    if (zp_is_winxp_or_older()) ui_face = "Tahoma";
#endif
    s_zer_fonts[ZER_FONT_NORMAL] = CreateFontA(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    s_zer_fonts[ZER_FONT_BOLD] = CreateFontA(
        -12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    s_zer_fonts[ZER_FONT_TITLE] = CreateFontA(
        -15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    s_zer_fonts[ZER_FONT_MONO] = CreateFontA(
        -12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, mono_face);
    s_zer_fonts[ZER_FONT_MONO_BOLD] = CreateFontA(
        -12, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, mono_face);
    s_zer_fonts[ZER_FONT_SMALL_BOLD] = CreateFontA(
        -11, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
}

static void zer_destroy_resources(void) {
    for (int i = 0; i < ZER_FONT_COUNT; ++i) {
        if (s_zer_fonts[i]) {
            DeleteObject(s_zer_fonts[i]);
            s_zer_fonts[i] = NULL;
        }
    }
    if (s_zer_measure_dc) {
        DeleteDC(s_zer_measure_dc);
        s_zer_measure_dc = NULL;
    }
    if (s_zer_clay_ctx) {
        if (Clay_GetCurrentContext() == s_zer_clay_ctx) {
            Clay_SetCurrentContext(NULL);
        }
        s_zer_clay_ctx = NULL;
    }
    if (s_zer_arena) {
        free(s_zer_arena);
        s_zer_arena = NULL;
    }
    if (s_zer_lines) {
        free(s_zer_lines);
        s_zer_lines = NULL;
        s_zer_line_cnt = 0;
    }
}

static inline Clay_Color zer_clay_col(COLORREF col, uint8_t a) {
    return (Clay_Color){ (float)GetRValue(col), (float)GetGValue(col), (float)GetBValue(col), (float)a };
}

static inline Clay_String zer_clay_str(const char *s) {
    Clay_String str;
    str.isStaticallyAllocated = false;
    str.chars = (s != NULL) ? s : "";
    str.length = (s != NULL) ? (int32_t)strlen(s) : 0;
    return str;
}

static inline RECT zer_clay_rect(Clay_ElementId id, int dx, int dy, int dw, int dh) {
    Clay_ElementData d = Clay_GetElementData(id);
    if (d.found) {
        RECT r = {
            (int)(d.boundingBox.x + 0.5f),
            (int)(d.boundingBox.y + 0.5f),
            (int)(d.boundingBox.x + d.boundingBox.width + 0.5f),
            (int)(d.boundingBox.y + d.boundingBox.height + 0.5f)
        };
        return r;
    }
    RECT r = { dx, dy, dx + dw, dy + dh };
    return r;
}

static void zer_clay_err(Clay_ErrorData err) { (void)err; }

static Clay_Dimensions zer_measure_text(Clay_StringSlice text, Clay_TextElementConfig *cfg, void *ud) {
    (void)ud;
    zer_ensure_fonts();
    if (!s_zer_measure_dc) s_zer_measure_dc = CreateCompatibleDC(NULL);
    bool rel = false;
    HDC hdc = s_zer_measure_dc;
    if (!hdc) { hdc = GetDC(NULL); rel = true; }

    uint16_t fid = (cfg && cfg->fontId < ZER_FONT_COUNT) ? cfg->fontId : ZER_FONT_NORMAL;
    HFONT f = s_zer_fonts[fid] ? s_zer_fonts[fid] : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    HFONT oldF = (HFONT)SelectObject(hdc, f);
    RECT rc = { 0, 0, 0, 0 };
    if (text.length > 0 && text.chars) {
        DrawTextA(hdc, text.chars, (int)text.length, &rc, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
    } else {
        DrawTextA(hdc, " ", 1, &rc, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
        rc.right = rc.left;
    }
    SelectObject(hdc, oldF);
    if (rel) ReleaseDC(NULL, hdc);
    return (Clay_Dimensions){ (float)(rc.right - rc.left), (float)(rc.bottom - rc.top) };
}

static void zer_ensure_clay(void) {
    if (!s_zer_clay_ctx) {
        uint32_t minMem = Clay_MinMemorySize();
        size_t cap = (size_t)minMem + 512u * 1024u;
        s_zer_arena = (uint8_t *)malloc(cap);
        if (!s_zer_arena) return;
        memset(s_zer_arena, 0, cap);
        Clay_Arena arena = Clay_CreateArenaWithCapacityAndMemory(cap, s_zer_arena);
        Clay_ErrorHandler eh = { zer_clay_err, NULL };
        s_zer_clay_ctx = Clay_Initialize(arena, (Clay_Dimensions){ (float)ZER_CLIENT_W, (float)ZER_CLIENT_H }, eh);
    }
    if (s_zer_clay_ctx) {
        Clay_SetCurrentContext(s_zer_clay_ctx);
        Clay_SetMeasureTextFunction(zer_measure_text, NULL);
    }
}

static void zer_render_clay_gdi(HDC hdc, Clay_RenderCommandArray cmds) {
    if (!hdc || cmds.length <= 0) return;
    for (int32_t i = 0; i < cmds.length; ++i) {
        Clay_RenderCommand *cmd = &cmds.internalArray[i];
        RECT rc = {
            (int)(cmd->boundingBox.x + 0.5f),
            (int)(cmd->boundingBox.y + 0.5f),
            (int)(cmd->boundingBox.x + cmd->boundingBox.width + 0.5f),
            (int)(cmd->boundingBox.y + cmd->boundingBox.height + 0.5f)
        };
        switch (cmd->commandType) {
        case CLAY_RENDER_COMMAND_TYPE_RECTANGLE: {
            if (cmd->renderData.rectangle.backgroundColor.a <= 0.5f) break;
            COLORREF col = RGB((BYTE)cmd->renderData.rectangle.backgroundColor.r,
                               (BYTE)cmd->renderData.rectangle.backgroundColor.g,
                               (BYTE)cmd->renderData.rectangle.backgroundColor.b);
            HBRUSH hBr = CreateSolidBrush(col);
            float rad = cmd->renderData.rectangle.cornerRadius.topLeft;
            if (rad > 0.0f) {
                HBRUSH oldBr = (HBRUSH)SelectObject(hdc, hBr);
                HPEN oldPen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
                int d = (int)(rad * 2.0f + 0.5f);
                RoundRect(hdc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, d, d);
                SelectObject(hdc, oldBr);
                SelectObject(hdc, oldPen);
            } else {
                FillRect(hdc, &rc, hBr);
            }
            DeleteObject(hBr);
            break;
        }
        case CLAY_RENDER_COMMAND_TYPE_BORDER: {
            COLORREF col = RGB((BYTE)cmd->renderData.border.color.r,
                               (BYTE)cmd->renderData.border.color.g,
                               (BYTE)cmd->renderData.border.color.b);
            int penW = (int)cmd->renderData.border.width.top;
            if (penW < 1) penW = 1;
            HPEN hPen = CreatePen(PS_SOLID, penW, col);
            HPEN oldPen = (HPEN)SelectObject(hdc, hPen);
            HBRUSH oldBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            float rad = cmd->renderData.border.cornerRadius.topLeft;
            if (rad > 0.0f) {
                int d = (int)(rad * 2.0f + 0.5f);
                RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, d, d);
            } else {
                Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            }
            SelectObject(hdc, oldBr);
            SelectObject(hdc, oldPen);
            DeleteObject(hPen);
            break;
        }
        case CLAY_RENDER_COMMAND_TYPE_TEXT: {
            COLORREF col = RGB((BYTE)cmd->renderData.text.textColor.r,
                               (BYTE)cmd->renderData.text.textColor.g,
                               (BYTE)cmd->renderData.text.textColor.b);
            uint16_t fid = (cmd->renderData.text.fontId < ZER_FONT_COUNT) ? cmd->renderData.text.fontId : ZER_FONT_NORMAL;
            HFONT font = s_zer_fonts[fid] ? s_zer_fonts[fid] : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, col);
            HFONT oldFont = (HFONT)SelectObject(hdc, font);
            DrawTextA(hdc, cmd->renderData.text.stringContents.chars,
                      (int)cmd->renderData.text.stringContents.length,
                      &rc, DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE | DT_NOCLIP);
            SelectObject(hdc, oldFont);
            break;
        }
        case CLAY_RENDER_COMMAND_TYPE_SCISSOR_START: {
            HRGN rgn = CreateRectRgn(rc.left, rc.top, rc.right, rc.bottom);
            SelectClipRgn(hdc, rgn);
            DeleteObject(rgn);
            break;
        }
        case CLAY_RENDER_COMMAND_TYPE_SCISSOR_END:
            SelectClipRgn(hdc, NULL);
            break;
        default:
            break;
        }
    }
}

static void zer_draw_btn(HDC hdc, const RECT *rc, const char *label,
                         bool primary, bool hovered, bool down, const ZpErrPal *th) {
    COLORREF bg = (down && hovered) ? th->btn_down_bg : (hovered ? th->btn_hov_bg : th->btn_def_bg);
    COLORREF bd = primary
        ? ((hovered && !down) ? th->btn_pri_hov_bd : th->btn_pri_bd)
        : (hovered ? th->btn_hov_bd : th->btn_def_bd);
    COLORREF fg = (strcmp(label, "Copied!") == 0) ? th->success : th->btn_txt;

    HBRUSH hBr = CreateSolidBrush(bg);
    HPEN hPen = CreatePen(PS_SOLID, 1, bd);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, hBr);
    HPEN oldPen = (HPEN)SelectObject(hdc, hPen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, 8, 8);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(hBr);
    DeleteObject(hPen);

    HFONT hf = s_zer_fonts[ZER_FONT_BOLD] ? s_zer_fonts[ZER_FONT_BOLD] : s_zer_fonts[ZER_FONT_NORMAL];
    HFONT oldF = (HFONT)SelectObject(hdc, hf);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    RECT tr = *rc;
    DrawTextA(hdc, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oldF);
}

static void zer_declare_group_title(int idx, const char *title, const ZpErrPal *th) {
    CLAY(CLAY_IDI("ZPER_GroupTitle", idx), {
        .layout = { .padding = { .left = 4, .right = 4 } },
        .backgroundColor = zer_clay_col(th->bg, 255),
        .floating = {
            .attachTo = CLAY_ATTACH_TO_PARENT,
            .attachPoints = { .element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP },
            .offset = { 10.0f, -8.0f },
            .zIndex = 2,
            .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH
        }
    }) {
        CLAY_TEXT(zer_clay_str(title), CLAY_TEXT_CONFIG({
            .fontId = ZER_FONT_BOLD, .fontSize = 12,
            .textColor = zer_clay_col(th->text_pri, 255), .wrapMode = CLAY_TEXT_WRAP_NONE
        }));
    }
}

static void zer_declare_kv_row(const char *label, const char *value,
                               COLORREF colSec, COLORREF colVal, uint16_t valFont) {
    CLAY_AUTO_ID({
        .layout = {
            .layoutDirection = CLAY_LEFT_TO_RIGHT,
            .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) },
            .childGap = 6,
            .childAlignment = { .y = CLAY_ALIGN_Y_TOP }
        }
    }) {
        CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_FIXED(66.0f), CLAY_SIZING_FIT(0) } } }) {
            CLAY_TEXT(zer_clay_str(label), CLAY_TEXT_CONFIG({
                .fontId = ZER_FONT_NORMAL, .fontSize = 12,
                .textColor = zer_clay_col(colSec, 255), .wrapMode = CLAY_TEXT_WRAP_NONE
            }));
        }
        CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) } } }) {
            CLAY_TEXT(zer_clay_str(value), CLAY_TEXT_CONFIG({
                .fontId = valFont, .fontSize = 12,
                .textColor = zer_clay_col(colVal, 255), .wrapMode = CLAY_TEXT_WRAP_WORDS
            }));
        }
    }
}

static Clay_RenderCommandArray zer_build_layout(int w, int h, const ZpErrPal *th) {
    zer_ensure_clay();
    Clay_SetLayoutDimensions((Clay_Dimensions){ (float)w, (float)h });
    Clay_BeginLayout();

    CLAY(CLAY_ID("ZPER_Root"), {
        .layout = {
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .sizing = { CLAY_SIZING_FIXED((float)w), CLAY_SIZING_FIXED((float)h) },
            .padding = { .left = 16, .right = 16, .top = 12, .bottom = 14 },
            .childGap = 12
        },
        .backgroundColor = zer_clay_col(th->bg, 255)
    }) {
        CLAY(CLAY_ID("ZPER_HdrBanner"), {
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) },
                .padding = { .left = 12, .right = 12, .top = 9, .bottom = 9 },
                .childGap = 10,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            },
            .backgroundColor = zer_clay_col(th->hdr_bg, 255),
            .border = { .width = CLAY_BORDER_OUTSIDE(1), .color = zer_clay_col(th->border, 255) }
        }) {
            CLAY(CLAY_ID("ZPER_IconCircle"), {
                .layout = {
                    .sizing = { CLAY_SIZING_FIXED(28), CLAY_SIZING_FIXED(28) },
                    .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER }
                },
                .backgroundColor = zer_clay_col(th->error, 255),
                .cornerRadius = CLAY_CORNER_RADIUS(14)
            }) {
                CLAY_TEXT(CLAY_STRING("!"), CLAY_TEXT_CONFIG({
                    .fontId = ZER_FONT_TITLE, .fontSize = 15,
                    .textColor = (Clay_Color){ 255, 255, 255, 255 }, .wrapMode = CLAY_TEXT_WRAP_NONE
                }));
            }

            CLAY_AUTO_ID({
                .layout = {
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) },
                    .childGap = 2
                }
            }) {
                CLAY_TEXT(CLAY_STRING("ZuPather - Fatal Error"), CLAY_TEXT_CONFIG({
                    .fontId = ZER_FONT_TITLE, .fontSize = 15,
                    .textColor = zer_clay_col(th->text_pri, 255), .wrapMode = CLAY_TEXT_WRAP_NONE
                }));
                CLAY_TEXT(CLAY_STRING("Crash diagnostic report saved to error.txt. Copy or file an issue below."), CLAY_TEXT_CONFIG({
                    .fontId = ZER_FONT_NORMAL, .fontSize = 12,
                    .textColor = zer_clay_col(th->text_sec, 255), .wrapMode = CLAY_TEXT_WRAP_WORDS
                }));
            }

            CLAY(CLAY_ID("ZPER_EditionPill"), {
                .layout = {
                    .sizing = { CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(22) },
                    .padding = { .left = 7, .right = 7 },
                    .childAlignment = { .x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER }
                },
                .backgroundColor = zer_clay_col(th->badge_bg, 255),
                .cornerRadius = CLAY_CORNER_RADIUS(4),
                .border = { .width = CLAY_BORDER_OUTSIDE(1), .color = zer_clay_col(th->badge_bd, 255) }
            }) {
                CLAY_TEXT(zer_clay_str(ZER_EDITION_LABEL), CLAY_TEXT_CONFIG({
                    .fontId = ZER_FONT_SMALL_BOLD, .fontSize = 11,
                    .textColor = zer_clay_col(th->badge_fg, 255), .wrapMode = CLAY_TEXT_WRAP_NONE
                }));
            }
        }

        CLAY(CLAY_ID("ZPER_GroupSummary"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0) },
                .padding = { .left = 14, .right = 14, .top = 14, .bottom = 10 },
                .childGap = 3
            },
            .backgroundColor = zer_clay_col(th->bg, 255),
            .border = { .width = CLAY_BORDER_OUTSIDE(1), .color = zer_clay_col(th->border, 255) }
        }) {
            zer_declare_group_title(0, "Crash & Fault Summary", th);
            zer_declare_kv_row("Error:",     s_zer_title,    th->text_sec, th->error,    ZER_FONT_BOLD);
            zer_declare_kv_row("Summary:",   s_zer_summary,  th->text_sec, th->text_pri, ZER_FONT_NORMAL);
            zer_declare_kv_row("Location:",  s_zer_loc,      th->text_sec, th->text_sec, ZER_FONT_NORMAL);
            zer_declare_kv_row("Saved Log:", s_zer_log_path, th->text_sec, th->text_sec, ZER_FONT_NORMAL);
        }

        CLAY(CLAY_ID("ZPER_GroupDiag"), {
            .layout = {
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) },
                .padding = { .left = 12, .right = 12, .top = 14, .bottom = 10 }
            },
            .backgroundColor = zer_clay_col(th->bg, 255),
            .border = { .width = CLAY_BORDER_OUTSIDE(1), .color = zer_clay_col(th->border, 255) }
        }) {
            zer_declare_group_title(1, "Diagnostic Console (error.txt)", th);
            CLAY(CLAY_ID("ZPER_ConsoleFrame"), {
                .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0) } },
                .backgroundColor = zer_clay_col(th->con_bg, 255),
                .cornerRadius = CLAY_CORNER_RADIUS(4),
                .border = { .width = CLAY_BORDER_OUTSIDE(1), .color = zer_clay_col(th->con_bd, 255) }
            }) {}
        }

        CLAY_AUTO_ID({
            .layout = {
                .layoutDirection = CLAY_LEFT_TO_RIGHT,
                .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(26) },
                .childGap = 8,
                .childAlignment = { .y = CLAY_ALIGN_Y_CENTER }
            }
        }) {
            CLAY(CLAY_ID("ZPER_BtnCopy"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(96), CLAY_SIZING_FIXED(26) } }
            }) {}
            CLAY(CLAY_ID("ZPER_BtnFolder"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(96), CLAY_SIZING_FIXED(26) } }
            }) {}
            CLAY(CLAY_ID("ZPER_BtnGitHub"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(128), CLAY_SIZING_FIXED(26) } }
            }) {}
            CLAY(CLAY_ID("ZPER_BtnGitLab"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(126), CLAY_SIZING_FIXED(26) } }
            }) {}
            CLAY_AUTO_ID({ .layout = { .sizing = { CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1) } } }) {}
            CLAY(CLAY_ID("ZPER_BtnClose"), {
                .layout = { .sizing = { CLAY_SIZING_FIXED(70), CLAY_SIZING_FIXED(26) } }
            }) {}
        }
    }
    return Clay_EndLayout(0.016f);
}

static void zer_paint_console(HDC mem, const RECT *rc_console_box, const ZpErrPal *th) {
    int log_view_left  = rc_console_box->left + 8;
    int log_view_right = rc_console_box->right - 14;
    int view_w = log_view_right - log_view_left;
    if (view_w < 16) view_w = 16;
    s_zer_view_w = view_w;

    HFONT oldF = (HFONT)SelectObject(mem, s_zer_fonts[ZER_FONT_MONO] ? s_zer_fonts[ZER_FONT_MONO] : (HFONT)GetStockObject(DEFAULT_GUI_FONT));
    int max_line_w = 0;
    for (int i = 0; i < s_zer_line_cnt; ++i) {
        const char *l = s_zer_lines[i];
        int llen = (int)strlen(l);
        if (llen <= 0) continue;
        SIZE sz = { 0, 0 };
        if (GetTextExtentPoint32A(mem, l, llen, &sz) && sz.cx > max_line_w) {
            max_line_w = sz.cx;
        }
    }

    s_zer_max_x = (max_line_w > view_w) ? (max_line_w - view_w + 10) : 0;
    if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
    if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;

    RECT rc_log_inner = {
        log_view_left,
        rc_console_box->top + 6,
        log_view_right,
        rc_console_box->bottom - 15
    };
    int max_vis = (rc_log_inner.bottom - rc_log_inner.top) / ZER_LINE_H;
    if (max_vis < 1) max_vis = 1;
    s_zer_vis_l = max_vis;

    s_zer_max_l = s_zer_line_cnt - max_vis;
    if (s_zer_max_l < 0) s_zer_max_l = 0;
    if (s_zer_scroll_l > s_zer_max_l) s_zer_scroll_l = s_zer_max_l;
    if (s_zer_scroll_l < 0) s_zer_scroll_l = 0;

    HRGN clip = CreateRectRgn(rc_log_inner.left, rc_log_inner.top, rc_log_inner.right, rc_log_inner.bottom);
    SelectClipRgn(mem, clip);
    SetBkMode(mem, TRANSPARENT);
    int draw_y = rc_log_inner.top;
    for (int i = s_zer_scroll_l; i < s_zer_line_cnt && i < s_zer_scroll_l + max_vis; ++i) {
        const char *l = s_zer_lines[i];
        SetTextColor(mem, zer_log_line_color(l, th));
        RECT rc_l = { rc_log_inner.left - s_zer_scroll_x, draw_y, rc_log_inner.right + 4096, draw_y + ZER_LINE_H };
        DrawTextA(mem, l, -1, &rc_l, DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE | DT_NOCLIP);
        draw_y += ZER_LINE_H;
    }
    SelectClipRgn(mem, NULL);
    DeleteObject(clip);
    SelectObject(mem, oldF);

    int tx = rc_console_box->right - 10;
    int ty = rc_console_box->top + 4;
    int tw = 6;
    int th_px = rc_console_box->bottom - rc_console_box->top - 16;
    if (th_px < 20) th_px = 20;
    s_rc_v_track = (RECT){ tx, ty, tx + tw, ty + th_px };

    HBRUSH br_tr = CreateSolidBrush(th->sb_track);
    FillRect(mem, &s_rc_v_track, br_tr);

    {
        float vratio = (s_zer_line_cnt > max_vis && s_zer_line_cnt > 0) ? ((float)max_vis / (float)s_zer_line_cnt) : 1.0f;
        int thumb_h = (int)(th_px * vratio);
        if (thumb_h < 24) thumb_h = 24;
        if (thumb_h > th_px) thumb_h = th_px;
        int thumb_y = ty;
        if (s_zer_max_l > 0) {
            thumb_y += (int)((float)s_zer_scroll_l / (float)s_zer_max_l * (th_px - thumb_h));
        }
        s_rc_v_thumb = (RECT){ tx, thumb_y, tx + tw, thumb_y + thumb_h };
        bool vhov = s_zer_drag_v || zer_pt_in_rc(&s_rc_v_thumb, s_zer_mx, s_zer_my);
        HBRUSH br_th = CreateSolidBrush(vhov ? th->sb_thumb_hov : th->sb_thumb);
        HBRUSH obr = (HBRUSH)SelectObject(mem, br_th);
        HPEN open = (HPEN)SelectObject(mem, GetStockObject(NULL_PEN));
        RoundRect(mem, s_rc_v_thumb.left, s_rc_v_thumb.top, s_rc_v_thumb.right, s_rc_v_thumb.bottom, 4, 4);
        SelectObject(mem, obr);
        SelectObject(mem, open);
        DeleteObject(br_th);
    }

    int hx = rc_console_box->left + 4;
    int hy = rc_console_box->bottom - 10;
    int hw = (rc_console_box->right - 14) - hx;
    int hh = 6;
    if (hw > 30) {
        s_rc_h_track = (RECT){ hx, hy, hx + hw, hy + hh };
        FillRect(mem, &s_rc_h_track, br_tr);

        int total_cw = view_w + s_zer_max_x;
        float hratio = (total_cw > 0) ? ((float)view_w / (float)total_cw) : 1.0f;
        int thumb_w = (int)(hw * hratio);
        if (thumb_w < 28) thumb_w = 28;
        if (thumb_w > hw) thumb_w = hw;
        int thumb_x = hx;
        if (s_zer_max_x > 0) {
            thumb_x += (int)((float)s_zer_scroll_x / (float)s_zer_max_x * (hw - thumb_w));
        }
        s_rc_h_thumb = (RECT){ thumb_x, hy, thumb_x + thumb_w, hy + hh };
        bool hhov = s_zer_drag_h || zer_pt_in_rc(&s_rc_h_thumb, s_zer_mx, s_zer_my);
        HBRUSH br_hth = CreateSolidBrush(hhov ? th->sb_thumb_hov : th->sb_thumb);
        HBRUSH obr = (HBRUSH)SelectObject(mem, br_hth);
        HPEN open = (HPEN)SelectObject(mem, GetStockObject(NULL_PEN));
        RoundRect(mem, s_rc_h_thumb.left, s_rc_h_thumb.top, s_rc_h_thumb.right, s_rc_h_thumb.bottom, 4, 4);
        SelectObject(mem, obr);
        SelectObject(mem, open);
        DeleteObject(br_hth);

        RECT corner = { tx, hy, tx + tw, hy + hh };
        FillRect(mem, &corner, br_tr);
    }
    DeleteObject(br_tr);
}

static LRESULT CALLBACK ZP_CrashWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE:
        s_zer_dark = zer_detect_dark_mode();
        update_window_theme_attributes(hwnd, s_zer_dark ? true : false);
        zer_ensure_fonts();
        return 0;

#ifdef WM_GETMINMAXINFO
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lParam;
        mmi->ptMinTrackSize.x = 540;
        mmi->ptMinTrackSize.y = 420;
        return 0;
    }
#endif

    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_TIMER:
        if (wParam == IDT_ZER_COPIED) {
            KillTimer(hwnd, IDT_ZER_COPIED);
            s_zer_copied = false;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        break;

    case WM_MOUSEMOVE: {
        s_zer_mx = (int)(short)LOWORD(lParam);
        s_zer_my = (int)(short)HIWORD(lParam);
        if (s_zer_drag_v && s_zer_max_l > 0) {
            int span = (s_rc_v_track.bottom - s_rc_v_track.top) - (s_rc_v_thumb.bottom - s_rc_v_thumb.top);
            if (span > 0) {
                s_zer_scroll_l = s_zer_drag_val + ((s_zer_my - s_zer_drag_pt) * s_zer_max_l) / span;
                if (s_zer_scroll_l < 0) s_zer_scroll_l = 0;
                if (s_zer_scroll_l > s_zer_max_l) s_zer_scroll_l = s_zer_max_l;
            }
        } else if (s_zer_drag_h && s_zer_max_x > 0) {
            int span = (s_rc_h_track.right - s_rc_h_track.left) - (s_rc_h_thumb.right - s_rc_h_thumb.left);
            if (span > 0) {
                s_zer_scroll_x = s_zer_drag_val + ((s_zer_mx - s_zer_drag_pt) * s_zer_max_x) / span;
                if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;
                if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
            }
        } else if (s_zer_drag_pan) {
            int dx = s_zer_mx - s_zer_pan_lx;
            int dy = s_zer_my - s_zer_pan_ly;
            if (dx != 0 || dy != 0) s_zer_pan_moved = true;
            if (s_zer_max_x > 0 && dx != 0) {
                s_zer_scroll_x -= dx;
                if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;
                if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
            }
            if (s_zer_max_l > 0 && dy != 0) {
                s_zer_pan_accy += dy;
                while (s_zer_pan_accy >= ZER_LINE_H) {
                    if (s_zer_scroll_l > 0) s_zer_scroll_l--;
                    s_zer_pan_accy -= ZER_LINE_H;
                }
                while (s_zer_pan_accy <= -ZER_LINE_H) {
                    if (s_zer_scroll_l < s_zer_max_l) s_zer_scroll_l++;
                    s_zer_pan_accy += ZER_LINE_H;
                }
            }
            s_zer_pan_lx = s_zer_mx;
            s_zer_pan_ly = s_zer_my;
        }
        bool over_btn = zer_pt_in_rc(&s_rc_btn_copy, s_zer_mx, s_zer_my)
                     || zer_pt_in_rc(&s_rc_btn_folder, s_zer_mx, s_zer_my)
                     || zer_pt_in_rc(&s_rc_btn_github, s_zer_mx, s_zer_my)
                     || zer_pt_in_rc(&s_rc_btn_gitlab, s_zer_mx, s_zer_my)
                     || zer_pt_in_rc(&s_rc_btn_close, s_zer_mx, s_zer_my);
        SetCursor(LoadCursorA(NULL, over_btn ? IDC_HAND : IDC_ARROW));
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        int x = (int)(short)LOWORD(lParam);
        int y = (int)(short)HIWORD(lParam);
        s_zer_mx = x; s_zer_my = y;
        s_zer_mouse_down = true;
        SetFocus(hwnd);
        if (zer_pt_in_rc(&s_rc_v_thumb, x, y) && s_zer_max_l > 0) {
            s_zer_drag_v = true;
            s_zer_drag_pt = y;
            s_zer_drag_val = s_zer_scroll_l;
            SetCapture(hwnd);
        } else if (zer_pt_in_rc(&s_rc_v_track, x, y) && s_zer_max_l > 0) {
            if (y < s_rc_v_thumb.top) s_zer_scroll_l -= s_zer_vis_l;
            else if (y > s_rc_v_thumb.bottom) s_zer_scroll_l += s_zer_vis_l;
            if (s_zer_scroll_l < 0) s_zer_scroll_l = 0;
            if (s_zer_scroll_l > s_zer_max_l) s_zer_scroll_l = s_zer_max_l;
        } else if (zer_pt_in_rc(&s_rc_h_thumb, x, y) && s_zer_max_x > 0) {
            s_zer_drag_h = true;
            s_zer_drag_pt = x;
            s_zer_drag_val = s_zer_scroll_x;
            SetCapture(hwnd);
        } else if (zer_pt_in_rc(&s_rc_h_track, x, y) && s_zer_max_x > 0) {
            if (x < s_rc_h_thumb.left) s_zer_scroll_x -= 120;
            else if (x > s_rc_h_thumb.right) s_zer_scroll_x += 120;
            if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;
            if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
        } else if (zer_pt_in_rc(&s_rc_console, x, y)) {
            s_zer_drag_pan = true;
            s_zer_pan_moved = false;
            s_zer_pan_lx = x;
            s_zer_pan_ly = y;
            s_zer_pan_accy = 0;
            SetCapture(hwnd);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_LBUTTONUP: {
        int x = (int)(short)LOWORD(lParam);
        int y = (int)(short)HIWORD(lParam);
        bool was_drag = s_zer_drag_v || s_zer_drag_h || s_zer_pan_moved;
        s_zer_drag_v = false;
        s_zer_drag_h = false;
        s_zer_drag_pan = false;
        s_zer_pan_moved = false;
        s_zer_mouse_down = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        if (!was_drag) {
            if (zer_pt_in_rc(&s_rc_btn_copy, x, y)) {
                zer_copy_to_clipboard(hwnd, s_zer_report);
                s_zer_copied = true;
                SetTimer(hwnd, IDT_ZER_COPIED, 2000, NULL);
            } else if (zer_pt_in_rc(&s_rc_btn_folder, x, y)) {
                zer_open_log_folder();
            } else if (zer_pt_in_rc(&s_rc_btn_github, x, y)) {
                if (zer_open_issue_url(hwnd, true)) {
                    s_zer_copied = true;
                    SetTimer(hwnd, IDT_ZER_COPIED, 2000, NULL);
                }
            } else if (zer_pt_in_rc(&s_rc_btn_gitlab, x, y)) {
                if (zer_open_issue_url(hwnd, false)) {
                    s_zer_copied = true;
                    SetTimer(hwnd, IDT_ZER_COPIED, 2000, NULL);
                }
            } else if (zer_pt_in_rc(&s_rc_btn_close, x, y)) {
                s_zer_done = true;
                DestroyWindow(hwnd);
                return 0;
            }
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int steps = (delta > 0) ? -3 : 3;
        if (GetKeyState(VK_SHIFT) & 0x8000) {
            s_zer_scroll_x += steps * 24;
            if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;
            if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
        } else {
            s_zer_scroll_l += steps;
            if (s_zer_scroll_l < 0) s_zer_scroll_l = 0;
            if (s_zer_scroll_l > s_zer_max_l) s_zer_scroll_l = s_zer_max_l;
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case 0x020E: { /* WM_MOUSEHWHEEL */
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        s_zer_scroll_x += (delta > 0) ? 48 : -48;
        if (s_zer_scroll_x < 0) s_zer_scroll_x = 0;
        if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_KEYDOWN:
        switch (wParam) {
        case VK_ESCAPE:
        case VK_RETURN:
            s_zer_done = true;
            DestroyWindow(hwnd);
            return 0;
        case VK_UP:    if (s_zer_scroll_l > 0) s_zer_scroll_l--; break;
        case VK_DOWN:  if (s_zer_scroll_l < s_zer_max_l) s_zer_scroll_l++; break;
        case VK_LEFT:  s_zer_scroll_x = (s_zer_scroll_x > 48) ? (s_zer_scroll_x - 48) : 0; break;
        case VK_RIGHT: s_zer_scroll_x += 48; if (s_zer_scroll_x > s_zer_max_x) s_zer_scroll_x = s_zer_max_x; break;
#ifdef VK_PRIOR
        case VK_PRIOR: s_zer_scroll_l = (s_zer_scroll_l > s_zer_vis_l) ? (s_zer_scroll_l - s_zer_vis_l) : 0; break;
#endif
#ifdef VK_NEXT
        case VK_NEXT:  s_zer_scroll_l += s_zer_vis_l; if (s_zer_scroll_l > s_zer_max_l) s_zer_scroll_l = s_zer_max_l; break;
#endif
#ifdef VK_HOME
        case VK_HOME:  s_zer_scroll_l = 0; s_zer_scroll_x = 0; break;
#endif
#ifdef VK_END
        case VK_END:   s_zer_scroll_l = s_zer_max_l; break;
#endif
        default: return 0;
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdcWindow = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) { EndPaint(hwnd, &ps); return 0; }

        HDC hdc = CreateCompatibleDC(hdcWindow);
        HBITMAP hbm = CreateCompatibleBitmap(hdcWindow, w, h);
        HBITMAP oldBm = (HBITMAP)SelectObject(hdc, hbm);

        ZpErrPal th;
        zer_get_palette(s_zer_dark, &th);

        HBRUSH hBrBg = CreateSolidBrush(th.bg);
        FillRect(hdc, &rc, hBrBg);
        DeleteObject(hBrBg);

        Clay_RenderCommandArray cmds = zer_build_layout(w, h, &th);
        zer_render_clay_gdi(hdc, cmds);

        s_rc_console    = zer_clay_rect(CLAY_ID("ZPER_ConsoleFrame"), 28, 224, w - 56, h - 278);
        s_rc_btn_copy   = zer_clay_rect(CLAY_ID("ZPER_BtnCopy"),      16, h - 40, 96, 26);
        s_rc_btn_folder = zer_clay_rect(CLAY_ID("ZPER_BtnFolder"),   120, h - 40, 96, 26);
        s_rc_btn_github = zer_clay_rect(CLAY_ID("ZPER_BtnGitHub"),   224, h - 40, 128, 26);
        s_rc_btn_gitlab = zer_clay_rect(CLAY_ID("ZPER_BtnGitLab"),   360, h - 40, 126, 26);
        s_rc_btn_close  = zer_clay_rect(CLAY_ID("ZPER_BtnClose"),    w - 86, h - 40, 70, 26);

        zer_paint_console(hdc, &s_rc_console, &th);

        zer_draw_btn(hdc, &s_rc_btn_copy, s_zer_copied ? "Copied!" : "Copy Report", false,
                     zer_pt_in_rc(&s_rc_btn_copy, s_zer_mx, s_zer_my), s_zer_mouse_down, &th);
        zer_draw_btn(hdc, &s_rc_btn_folder, "Open Folder", false,
                     zer_pt_in_rc(&s_rc_btn_folder, s_zer_mx, s_zer_my), s_zer_mouse_down, &th);
        zer_draw_btn(hdc, &s_rc_btn_github, "Report GitHub", true,
                     zer_pt_in_rc(&s_rc_btn_github, s_zer_mx, s_zer_my), s_zer_mouse_down, &th);
        zer_draw_btn(hdc, &s_rc_btn_gitlab, "Report GitLab", true,
                     zer_pt_in_rc(&s_rc_btn_gitlab, s_zer_mx, s_zer_my), s_zer_mouse_down, &th);
        zer_draw_btn(hdc, &s_rc_btn_close, "Close", false,
                     zer_pt_in_rc(&s_rc_btn_close, s_zer_mx, s_zer_my), s_zer_mouse_down, &th);

        BitBlt(hdcWindow, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
        SelectObject(hdc, oldBm);
        DeleteObject(hbm);
        DeleteDC(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CLOSE:
        s_zer_done = true;
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        s_zer_done = true;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, uMsg, wParam, lParam);
}

#if defined(_WIN32) && !defined(__APPLE__)
static BOOL CALLBACK zer_hide_app_wnd_cb(HWND hwnd, LPARAM lp) {
    (void)lp;
    if (IsWindowVisible(hwnd)) {
        ShowWindow(hwnd, SW_HIDE);
    }
    return TRUE;
}
#endif

void zupather_show_crash_report_ui(
    const char *title,
    const char *summary,
    const char *module_loc,
    const char *log_path,
    const char *report_text
) {
    snprintf(s_zer_title, sizeof(s_zer_title), "%s", (title && title[0]) ? title : "Fatal Error");
    snprintf(s_zer_summary, sizeof(s_zer_summary), "%s", (summary && summary[0]) ? summary : "ZuPather encountered an unexpected fatal error.");
    snprintf(s_zer_loc, sizeof(s_zer_loc), "%s", (module_loc && module_loc[0]) ? module_loc : "ZuPather");
    snprintf(s_zer_log_path, sizeof(s_zer_log_path), "%s", (log_path && log_path[0]) ? log_path : "error.txt");
    snprintf(s_zer_report, sizeof(s_zer_report), "%s", (report_text && report_text[0]) ? report_text : "No diagnostic details available.");

    zer_split_lines(s_zer_report);
    s_zer_scroll_l = 0;
    s_zer_scroll_x = 0;
    s_zer_copied = false;
    s_zer_done = false;

    Clay_Context *prev_ctx = Clay_GetCurrentContext();

#if defined(_WIN32) && !defined(__APPLE__)
    ReleaseCapture();
    ClipCursor(NULL);
    ShowCursor(TRUE);
    EnumThreadWindows(GetCurrentThreadId(), zer_hide_app_wnd_cb, 0);
    {
        MSG qm;
        while (PeekMessageA(&qm, NULL, WM_QUIT, WM_QUIT, PM_REMOVE)) {}
    }
#else
    ReleaseCapture();
#endif

    HINSTANCE hinst = GetModuleHandleA(NULL);
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = ZP_CrashWndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hIcon = LoadIconA(hinst, MAKEINTRESOURCEA(1));
    wc.lpszClassName = "ZuPatherCrashReportClayWnd";
    RegisterClassA(&wc);

    RECT adj = { 0, 0, ZER_CLIENT_W, ZER_CLIENT_H };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    AdjustWindowRectEx(&adj, style, FALSE, 0);
    int winW = adj.right - adj.left;
    int winH = adj.bottom - adj.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    s_zer_hwnd = CreateWindowExA(
        0, "ZuPatherCrashReportClayWnd", "ZuPather - Fatal Error",
        style | WS_VISIBLE, sx, sy, winW, winH,
        NULL, NULL, hinst, NULL);

    if (s_zer_hwnd) {
        ShowWindow(s_zer_hwnd, SW_SHOWNORMAL);
        UpdateWindow(s_zer_hwnd);
        SetForegroundWindow(s_zer_hwnd);
        MSG msg;
        while (!s_zer_done && GetMessageA(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }

    zer_destroy_resources();
    if (prev_ctx) {
        Clay_SetCurrentContext(prev_ctx);
    }
}

bool zupather_show_crash_report_from_file(const char *log_path) {
    if (!log_path || !log_path[0]) return false;
    FILE *fp = fopen(log_path, "rb");
    if (!fp) return false;
    char buf[16384];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    if (n == 0) return false;

    char title[160] = "Fatal Crash";
    char summary[320] = "ZuPather terminated unexpectedly. See diagnostic log below.";
    char loc[160] = "ZuPather";

    const char *p_sig = strstr(buf, "Signal");
    const char *p_exc = strstr(buf, "Exception Code");
    if (p_sig) {
        const char *c = strchr(p_sig, ':');
        if (c) {
            c++;
            while (*c == ' ') c++;
            const char *nl = strpbrk(c, "\r\n");
            size_t len = nl ? (size_t)(nl - c) : strlen(c);
            if (len >= sizeof(title)) len = sizeof(title) - 1;
            memcpy(title, c, len);
            title[len] = '\0';
            snprintf(summary, sizeof(summary), "Process terminated with %s.", title);
        }
    } else if (p_exc) {
        const char *c = strchr(p_exc, ':');
        if (c) {
            c++;
            while (*c == ' ') c++;
            const char *nl = strpbrk(c, "\r\n");
            size_t len = nl ? (size_t)(nl - c) : strlen(c);
            if (len >= sizeof(title)) len = sizeof(title) - 1;
            memcpy(title, c, len);
            title[len] = '\0';
            snprintf(summary, sizeof(summary), "Unhandled Windows exception: %s.", title);
        }
    }
    const char *p_fault = strstr(buf, "Faulting Instruction Address:");
    if (p_fault) {
        const char *c = p_fault + strlen("Faulting Instruction Address:");
        while (*c == ' ') c++;
        const char *nl = strpbrk(c, "\r\n");
        size_t len = nl ? (size_t)(nl - c) : strlen(c);
        if (len >= sizeof(loc)) len = sizeof(loc) - 1;
        memcpy(loc, c, len);
        loc[len] = '\0';
    } else {
        const char *p_ver = strstr(buf, "Version");
        if (p_ver) snprintf(loc, sizeof(loc), "ZuPather " ZUPATHER_VERSION_STR);
    }

    zupather_show_crash_report_ui(title, summary, loc, log_path, buf);
    return true;
}

#if defined(_WIN32) && !defined(__APPLE__)
static volatile LONG s_zp_crash_once = 0;

static void zp_get_error_txt_path(char *out_path, size_t max_len) {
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

static const char *zp_exc_label(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:         return "Access Violation";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "Array Bounds Exceeded";
        case EXCEPTION_DATATYPE_MISALIGNMENT:    return "Datatype Misalignment";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "Float Divide by Zero";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "Integer Divide by Zero";
        case EXCEPTION_ILLEGAL_INSTRUCTION:      return "Illegal Instruction";
        case EXCEPTION_IN_PAGE_ERROR:            return "In-Page Error";
        case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "Noncontinuable Exception";
        case EXCEPTION_PRIV_INSTRUCTION:         return "Privileged Instruction";
        case EXCEPTION_STACK_OVERFLOW:           return "Stack Overflow";
        default:                                 return "Unhandled Exception";
    }
}

static LONG WINAPI zp_crash_exception_filter(EXCEPTION_POINTERS *ep) {
    if (InterlockedCompareExchange(&s_zp_crash_once, 1, 0) != 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    char log_path[MAX_PATH] = {0};
    zp_get_error_txt_path(log_path, sizeof(log_path));

    DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0;
    void *addr = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionAddress : NULL;
    const char *ename = zp_exc_label(code);

    char title[160];
    snprintf(title, sizeof(title), "%s (0x%08lX)", ename, (unsigned long)code);

    char mod_loc[160];
    HMODULE h_mod = GetModuleHandleA(NULL);
    ULONG_PTR mod_base = (ULONG_PTR)h_mod;
    if (h_mod && (ULONG_PTR)addr >= mod_base) {
        snprintf(mod_loc, sizeof(mod_loc), "ZuPather.exe+0x%lX (0x%p)",
                 (unsigned long)((ULONG_PTR)addr - mod_base), addr);
    } else {
        snprintf(mod_loc, sizeof(mod_loc), "0x%p", addr);
    }

    char summary[320];
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord && ep->ExceptionRecord->NumberParameters >= 2) {
        ULONG_PTR access_type = ep->ExceptionRecord->ExceptionInformation[0];
        ULONG_PTR target_addr = ep->ExceptionRecord->ExceptionInformation[1];
        const char *op = (access_type == 0) ? "read" : (access_type == 1 ? "write" : "execute");
        snprintf(summary, sizeof(summary), "Attempted to %s memory address 0x%p at %s.", op, (void*)target_addr, mod_loc);
    } else {
        snprintf(summary, sizeof(summary), "%s at %s.", ename, mod_loc);
    }

    SYSTEMTIME st;
    GetLocalTime(&st);

    char report[16384];
    size_t pos = 0;
    pos += (size_t)snprintf(report + pos, sizeof(report) - pos,
        "=======================================================\n"
        " ZuPather Crash Diagnostic Log\n"
        " Time            : %04d-%02d-%02d %02d:%02d:%02d\n"
        " Version         : %s\n"
#if defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__)
        " Architecture    : 64-bit (x64)\n"
#else
        " Architecture    : 32-bit (x86)\n"
#endif
        " Exception Code  : 0x%08lX (%s)\n"
        " Faulting Addr   : %s\n"
        " Summary         : %s\n"
        "=======================================================\n\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
        ZUPATHER_VERSION_STR, (unsigned long)code, ename, mod_loc, summary);

    if (ep && ep->ContextRecord && pos + 512 < sizeof(report)) {
        CONTEXT *ctx = ep->ContextRecord;
#if defined(_WIN64)
        pos += (size_t)snprintf(report + pos, sizeof(report) - pos,
            "CPU Registers (x64):\n"
            "  RAX=0x%016llX  RBX=0x%016llX  RCX=0x%016llX  RDX=0x%016llX\n"
            "  RSI=0x%016llX  RDI=0x%016llX  RBP=0x%016llX  RSP=0x%016llX\n"
            "  RIP=0x%016llX  EFLAGS=0x%08X\n\n",
            (unsigned long long)ctx->Rax, (unsigned long long)ctx->Rbx,
            (unsigned long long)ctx->Rcx, (unsigned long long)ctx->Rdx,
            (unsigned long long)ctx->Rsi, (unsigned long long)ctx->Rdi,
            (unsigned long long)ctx->Rbp, (unsigned long long)ctx->Rsp,
            (unsigned long long)ctx->Rip, (unsigned int)ctx->EFlags);
#else
        pos += (size_t)snprintf(report + pos, sizeof(report) - pos,
            "CPU Registers (x86):\n"
            "  EAX=0x%08lX  EBX=0x%08lX  ECX=0x%08lX  EDX=0x%08lX\n"
            "  ESI=0x%08lX  EDI=0x%08lX  EBP=0x%08lX  ESP=0x%08lX\n"
            "  EIP=0x%08lX  EFLAGS=0x%08lX\n\n",
            (unsigned long)ctx->Eax, (unsigned long)ctx->Ebx,
            (unsigned long)ctx->Ecx, (unsigned long)ctx->Edx,
            (unsigned long)ctx->Esi, (unsigned long)ctx->Edi,
            (unsigned long)ctx->Ebp, (unsigned long)ctx->Esp,
            (unsigned long)ctx->Eip, (unsigned long)ctx->EFlags);
#endif
    }

    void *stack_addrs[32];
    WORD captured = 0;
    typedef USHORT (WINAPI *PFN_RtlCaptureStackBackTrace)(ULONG, ULONG, PVOID *, PULONG);
    HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
    if (hNtdll) {
        PFN_RtlCaptureStackBackTrace pfnCapture = (PFN_RtlCaptureStackBackTrace)(void*)GetProcAddress(hNtdll, "RtlCaptureStackBackTrace");
        if (pfnCapture) {
            captured = pfnCapture(0, 32, stack_addrs, NULL);
        }
    }
    if (captured > 0 && pos + 256 < sizeof(report)) {
        pos += (size_t)snprintf(report + pos, sizeof(report) - pos, "Stack Backtrace (%u frames):\n", captured);
        for (WORD i = 0; i < captured && pos + 64 < sizeof(report); ++i) {
            pos += (size_t)snprintf(report + pos, sizeof(report) - pos, "  [%02u] 0x%p\n", i, stack_addrs[i]);
        }
        pos += (size_t)snprintf(report + pos, sizeof(report) - pos, "\n");
    }

    if (pos + 512 < sizeof(report)) {
        snprintf(report + pos, sizeof(report) - pos,
            "Application State at Time of Crash:\n"
            "  Active Canvas Name  : %s\n"
            "  Active Canvas Title : %s\n"
            "  Canvas Dimensions   : %d x %d\n"
            "  Paths Count         : %d\n"
            "  Cutouts Count       : %d\n"
            "  Sprites Count       : %d\n"
            "  BG Alphas Count     : %d\n"
            "  Mode: Canvas=%s, Overlay=%s, Element=%s, Curve=%s\n"
            "  Zoom Level          : %.2f%% | Pan: (%.1f, %.1f)\n",
            g_canvas_name[0] ? g_canvas_name : "(none)",
            g_canvas_title[0] ? g_canvas_title : "(none)",
            g_canvas_w, g_canvas_h,
            g_path_count, g_cutout_count, g_sprite_count, g_bg_alpha_count,
            g_mode_canvas ? "true" : "false",
            g_mode_overlay ? "true" : "false",
            g_mode_element ? "true" : "false",
            g_mode_curve ? "true" : "false",
            g_zoom * 100.0f, g_pan_x, g_pan_y);
    }

    FILE *f = fopen(log_path, "wb");
    if (f) {
        fwrite(report, 1, strlen(report), f);
        fclose(f);
    }

    zupather_show_crash_report_ui(title, summary, mod_loc, log_path, report);
    ExitProcess(1);
    return EXCEPTION_EXECUTE_HANDLER;
}

void zupather_install_windows_crash_handler(void) {
    SetUnhandledExceptionFilter(zp_crash_exception_filter);
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (hK32) {
        typedef BOOL (WINAPI *PFN_GetPolicy)(LPDWORD);
        typedef BOOL (WINAPI *PFN_SetPolicy)(DWORD);
        PFN_GetPolicy pGet = (PFN_GetPolicy)(void*)GetProcAddress(hK32, "GetProcessUserModeExceptionPolicy");
        PFN_SetPolicy pSet = (PFN_SetPolicy)(void*)GetProcAddress(hK32, "SetProcessUserModeExceptionPolicy");
        if (pGet && pSet) {
            DWORD flags = 0;
            if (pGet(&flags)) {
                /* Clear PROCESS_CALLBACK_FILTER_ENABLED (0x1) so WOW64 WndProc crashes reach
                   SetUnhandledExceptionFilter without catching handled third-party exceptions. */
                pSet(flags & ~1UL);
            }
        }
    }
}
#endif
