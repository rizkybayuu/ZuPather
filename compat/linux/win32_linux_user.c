#if defined(__linux__)

#include "../common/win32_posix_shim.h"

#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <cairo.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

extern cairo_surface_t *zp_linux_get_hdc_surface(HDC hdc);
extern HBITMAP zp_linux_create_rgb24_dib(int cx, int cy);
extern HBITMAP zp_linux_create_rgb24_dib_scaled(int cx, int cy, double scale);
extern void zp_linux_hdc_set_base_scale(HDC hdc, double scale);
extern void zp_linux_hdc_push_origin(HDC hdc, int dx, int dy, int clip_w, int clip_h);
extern void zp_linux_hdc_pop_origin(HDC hdc);
extern int g_current_theme;

#ifndef SS_NOTIFY
#define SS_NOTIFY 0x00000100L
#endif
#ifndef ODA_DRAWENTIRE
#define ODA_DRAWENTIRE 0x0001
#endif

#ifndef THEME_DARK
#define THEME_DARK 1
#endif

#ifndef WM_XBUTTONDOWN
#define WM_XBUTTONDOWN 0x020B
#endif
#ifndef WM_XBUTTONUP
#define WM_XBUTTONUP   0x020C
#endif

#ifndef MK_SHIFT
#define MK_SHIFT   0x0004
#endif
#ifndef VK_LBUTTON
#define VK_LBUTTON 0x01
#endif
#ifndef VK_RBUTTON
#define VK_RBUTTON 0x02
#endif
#ifndef VK_MBUTTON
#define VK_MBUTTON 0x04
#endif
#ifndef VK_PRIOR
#define VK_PRIOR 0x21
#endif
#ifndef VK_NEXT
#define VK_NEXT 0x22
#endif
#ifndef VK_END
#define VK_END 0x23
#endif
#ifndef VK_HOME
#define VK_HOME 0x24
#endif
#ifndef VK_OEM_PERIOD
#define VK_OEM_PERIOD 0xBE
#endif
#ifndef VK_F12
#define VK_F12 0x7B
#endif
#ifndef SIZE_RESTORED
#define SIZE_RESTORED 0
#endif
#ifndef SIZE_MAXIMIZED
#define SIZE_MAXIMIZED 2
#endif
#ifndef EM_LIMITTEXT
#define EM_LIMITTEXT 0x00C5
#endif
#ifndef LB_DELETESTRING
#define LB_DELETESTRING 0x0182
#endif
#ifndef LB_GETTOPINDEX
#define LB_GETTOPINDEX 0x018E
#endif
#ifndef LB_SETTOPINDEX
#define LB_SETTOPINDEX 0x0197
#endif
#ifndef TME_CANCEL
#define TME_CANCEL 0x80000000
#endif
#ifndef MF_DISABLED
#define MF_DISABLED 0x00000002L
#endif
#ifndef MFS_CHECKED
#define MFS_CHECKED 0x00000008L
#endif
#ifndef INT_PTR
typedef intptr_t INT_PTR;
#endif
#ifndef MK_CONTROL
#define MK_CONTROL 0x0008
#endif

/* =========================================================================
 * 1. Window Class Registry, Menu & Thread-Safe MSG Queue
 * ========================================================================= */
typedef struct {
    char    className[64];
    WNDPROC lpfnWndProc;
    HICON   hIcon;
    HICON   hIconSm;
} ZP_ClassEntry;

#define ZP_MAX_CLASSES 64
static ZP_ClassEntry g_class_table[ZP_MAX_CLASSES];
static int           g_class_count = 0;

typedef struct {
    UINT     flags;
    UINT_PTR id;
    char     text[128];
    HMENU    subMenu;
} ZP_MenuItem;

struct ZP_HMENU__ {
    ZP_MenuItem *items;
    int          count;
    int          capacity;
};

struct ZP_HACCEL__ {
    ACCEL *accels;
    int    count;
};

struct ZP_HWND__ {
    char        className[64];
    char        windowText[512];
    DWORD       style;
    DWORD       exStyle;
    int         x, y, w, h;
    HWND        parent;
    HWND       *children;
    int         childCount;
    int         childCap;
    WNDPROC     wndProc;
    LONG_PTR    userData;
    HFONT       font;
    BOOL        visible;
    BOOL        enabled;
    BOOL        destroyed;
    BOOL        isTopLevel;
    BOOL        initialSizeSent;
    BOOL        hasReceivedFocus;
    DWORD       createTick;
    HMENU       hMenu;
    int         idCtrl;

    /* GTK3 widgets for top-level windows */
    GtkWidget  *gtkWin;
    GtkWidget  *gtkVBox;
    GtkWidget  *gtkMenuBar;
    GtkWidget  *gtkArea;
    int         menuBarH;
    int         clientW;
    int         clientH;
    int         physW;
    int         physH;
    int         winState; /* 0=normal, 1=minimized, 2=maximized */
    BOOL        configuredOnce;
    BOOL        hasNormalRect;
    int         normalX;
    int         normalY;
    int         normalW;
    int         normalH;

    /* Cairo DIB backbuffer */
    HDC         hdcMem;
    HBITMAP     hbmpMem;

    /* Control specific state */
    int         checkState;
    char      **listItems;
    ULONG_PTR  *itemDatas;
    int         listCount;
    int         listCap;
    int         selIndex;
    int         hoverIndex;
    int         topIndex;
    int         listItemH;
    int         comboDropH;
    BOOL        lbScrollDragging;
    int         lbScrollDragStartY;
    int         lbScrollDragStartTop;

    /* Status bar parts */
    int         statusPartCount;
    int         statusRightEdges[16];
    char        statusTexts[16][128];

    /* Single-line Edit state */
    int         editCursor;
    int         editSelStart;
    int         editSelEnd;
    int         editLimit;

    /* Window properties */
    char        propNames[16][48];
    HANDLE      propValues[16];
    int         propCount;
};

/* Global Window & Input Management */
#define ZP_MAX_HANDLES 1024
static HWND     g_all_hwnds[ZP_MAX_HANDLES];
static int      g_all_hwnd_count = 0;

static HWND     g_main_hwnd = NULL;
static HWND     g_focus_hwnd = NULL;
static HWND     g_capture_hwnd = NULL;
static HWND     g_pressed_btn = NULL;
static HWND     g_hover_child = NULL;
static POINT    g_cursor_pos = { 0, 0 };
static POINT    g_cursor_screen_pos = { 0, 0 };
static HACCEL   g_active_accel = NULL;
static DWORD    g_last_error = 0;
static HCURSOR  g_current_cursor = NULL;
static GdkCursor *g_gdk_cursor = NULL;

/* Live modifier/key states */
static uint8_t  g_vk_down[256] = { 0 };
static BOOL     g_mouse_down[3] = { FALSE, FALSE, FALSE };
static BOOL     g_mod_shift = FALSE;
static BOOL     g_mod_ctrl  = FALSE;
static BOOL     g_mod_alt   = FALSE;
static BOOL     g_dispatch_mod_active = FALSE;
static BOOL     g_dispatch_mod_ctrl   = FALSE;
static BOOL     g_dispatch_mod_shift  = FALSE;
static BOOL     g_dispatch_mod_alt    = FALSE;

/* Mouse tracking */
static HWND     g_track_hover_hwnd = NULL;
static int      g_active_popup_menu_depth = 0;

/* Thread-safe Win32 MSG queue */
#define ZP_MSG_QUEUE_CAP 512
typedef struct {
    MSG             q[ZP_MSG_QUEUE_CAP];
    uint8_t         modFlags[ZP_MSG_QUEUE_CAP];
    int             head;
    int             tail;
    int             count;
    BOOL            quitRequested;
    int             quitCode;
    pthread_mutex_t lock;
    BOOL            lockInited;
} ZP_MsgQueue;

static ZP_MsgQueue g_msgq = {
    .modFlags = {0},
    .head = 0, .tail = 0, .count = 0,
    .quitRequested = FALSE, .quitCode = 0,
    .lock = PTHREAD_MUTEX_INITIALIZER, .lockInited = TRUE
};

static pthread_mutex_t g_hwnd_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_main_thread;
static BOOL      g_main_thread_set = FALSE;

static BOOL g_gtk_inited = FALSE;
static BOOL ensure_gtk(void) {
    if (!g_main_thread_set) {
        g_main_thread = pthread_self();
        g_main_thread_set = TRUE;
    }
    if (!g_gtk_inited) {
        int argc = 0;
        char **argv = NULL;
        g_gtk_inited = gtk_init_check(&argc, &argv);
    }
    return g_gtk_inited;
}

static void register_hwnd(HWND h) {
    if (!h) return;
    pthread_mutex_lock(&g_hwnd_lock);
    if (g_all_hwnd_count < ZP_MAX_HANDLES) {
        g_all_hwnds[g_all_hwnd_count++] = h;
    }
    pthread_mutex_unlock(&g_hwnd_lock);
}

static void unregister_hwnd(HWND h) {
    pthread_mutex_lock(&g_hwnd_lock);
    for (int i = 0; i < g_all_hwnd_count; ++i) {
        if (g_all_hwnds[i] == h) {
            g_all_hwnds[i] = g_all_hwnds[--g_all_hwnd_count];
            break;
        }
    }
    pthread_mutex_unlock(&g_hwnd_lock);
}

static BOOL is_valid_hwnd(HWND h) {
    if (!h) return FALSE;
    pthread_mutex_lock(&g_hwnd_lock);
    BOOL valid = FALSE;
    for (int i = 0; i < g_all_hwnd_count; ++i) {
        if (g_all_hwnds[i] == h && !h->destroyed) {
            valid = TRUE;
            break;
        }
    }
    pthread_mutex_unlock(&g_hwnd_lock);
    return valid;
}

static HWND get_top_level_hwnd(HWND h) {
    int guard = 0;
    while (h && guard++ < 64) {
        if (!is_valid_hwnd(h)) return NULL;
        if (h->isTopLevel || !h->parent) return h;
        h = h->parent;
    }
    return (h && is_valid_hwnd(h)) ? h : NULL;
}

static inline BOOL is_on_main_thread(void) {
    return (!g_main_thread_set || pthread_equal(pthread_self(), g_main_thread));
}

static gboolean idle_queue_redraw_cb(gpointer data) {
    HWND h = (HWND)data;
    if (h && is_valid_hwnd(h)) {
        HWND top = get_top_level_hwnd(h);
        if (top && is_valid_hwnd(top) && top->gtkArea && GTK_IS_WIDGET(top->gtkArea)) {
            gtk_widget_queue_draw(top->gtkArea);
        }
    }
    return G_SOURCE_REMOVE;
}

static gboolean idle_sync_title_cb(gpointer data) {
    HWND h = (HWND)data;
    if (h && is_valid_hwnd(h)) {
        if (h->gtkWin && GTK_IS_WINDOW(h->gtkWin)) {
            gtk_window_set_title(GTK_WINDOW(h->gtkWin), h->windowText);
        }
        HWND top = get_top_level_hwnd(h);
        if (top && is_valid_hwnd(top) && top->gtkArea && GTK_IS_WIDGET(top->gtkArea)) {
            gtk_widget_queue_draw(top->gtkArea);
        }
    }
    return G_SOURCE_REMOVE;
}

static gboolean idle_destroy_widget_cb(gpointer data) {
    GtkWidget *w = (GtkWidget *)data;
    if (w && GTK_IS_WIDGET(w)) {
        gtk_widget_destroy(w);
    }
    if (w && G_IS_OBJECT(w)) {
        g_object_unref(w);
    }
    return G_SOURCE_REMOVE;
}

static gboolean idle_free_hwnd_cb(gpointer data) {
    free(data);
    return G_SOURCE_REMOVE;
}

static void queue_redraw_hwnd(HWND h) {
    if (!h || !is_valid_hwnd(h) || h->destroyed) return;
    if (!is_on_main_thread()) {
        g_idle_add(idle_queue_redraw_cb, (gpointer)h);
        return;
    }
    HWND top = get_top_level_hwnd(h);
    if (top && is_valid_hwnd(top) && !top->destroyed && top->gtkArea && GTK_IS_WIDGET(top->gtkArea)) {
        gtk_widget_queue_draw(top->gtkArea);
    }
}

static void dismiss_active_borderless_popups(HWND clickedOwner) {
    HWND snap[ZP_MAX_HANDLES];
    int n = 0;
    pthread_mutex_lock(&g_hwnd_lock);
    for (int i = 0; i < g_all_hwnd_count && n < ZP_MAX_HANDLES; ++i) {
        HWND h = g_all_hwnds[i];
        if (!h || h->destroyed || !h->isTopLevel || !h->visible || h == clickedOwner) continue;
        if ((h->style & WS_POPUP) && !(h->style & WS_CAPTION) &&
            !(h->exStyle & (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW))) {
            snap[n++] = h;
        }
    }
    pthread_mutex_unlock(&g_hwnd_lock);
    for (int i = 0; i < n; ++i) {
        if (is_valid_hwnd(snap[i]) && snap[i]->visible) {
            SendMessageA(snap[i], WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), (LPARAM)clickedOwner);
        }
    }
}

static void push_msg_ex(const MSG *m, uint8_t mod_flags) {
    if (!m) return;
    pthread_mutex_lock(&g_msgq.lock);
    if (g_msgq.count < ZP_MSG_QUEUE_CAP) {
        g_msgq.q[g_msgq.tail] = *m;
        g_msgq.modFlags[g_msgq.tail] = mod_flags;
        g_msgq.tail = (g_msgq.tail + 1) % ZP_MSG_QUEUE_CAP;
        g_msgq.count++;
    }
    pthread_mutex_unlock(&g_msgq.lock);
    g_main_context_wakeup(NULL);
}

static void push_msg(const MSG *m) {
    push_msg_ex(m, 0);
}

static BOOL has_queued_msgs(void) {
    pthread_mutex_lock(&g_msgq.lock);
    BOOL has = (g_msgq.count > 0 || g_msgq.quitRequested);
    pthread_mutex_unlock(&g_msgq.lock);
    return has;
}

static unsigned int g_timer_tick_seq = 0;

static BOOL pop_or_peek_msg(LPMSG lpMsg, HWND hWndFilter, UINT minF, UINT maxF, BOOL removeMsg) {
    pthread_mutex_lock(&g_msgq.lock);
    if (g_msgq.count == 0) {
        pthread_mutex_unlock(&g_msgq.lock);
        return FALSE;
    }
    int foundIdx = -1;
    uint8_t foundFlags = 0;
    for (int k = 0; k < g_msgq.count; ++k) {
        int idx = (g_msgq.head + k) % ZP_MSG_QUEUE_CAP;
        MSG *cand = &g_msgq.q[idx];
        if (hWndFilter && cand->hwnd != hWndFilter) continue;
        if ((minF || maxF) && (cand->message < minF || cand->message > maxF)) continue;
        foundIdx = k;
        foundFlags = g_msgq.modFlags[idx];
        if (lpMsg) *lpMsg = *cand;
        break;
    }
    if (foundIdx < 0) {
        pthread_mutex_unlock(&g_msgq.lock);
        return FALSE;
    }
    if (removeMsg) {
        if (foundFlags & 0x01u) {
            g_dispatch_mod_active = TRUE;
            g_dispatch_mod_ctrl   = (foundFlags & 0x02u) != 0;
            g_dispatch_mod_shift  = (foundFlags & 0x04u) != 0;
            g_dispatch_mod_alt    = (foundFlags & 0x08u) != 0;
        } else {
            g_dispatch_mod_active = FALSE;
        }
        for (int k = foundIdx; k > 0; --k) {
            int dst = (g_msgq.head + k) % ZP_MSG_QUEUE_CAP;
            int src = (g_msgq.head + k - 1) % ZP_MSG_QUEUE_CAP;
            g_msgq.q[dst] = g_msgq.q[src];
            g_msgq.modFlags[dst] = g_msgq.modFlags[src];
        }
        g_msgq.head = (g_msgq.head + 1) % ZP_MSG_QUEUE_CAP;
        g_msgq.count--;
    }
    pthread_mutex_unlock(&g_msgq.lock);
    return TRUE;
}

static void purge_msgs_for_hwnd(HWND h) {
    if (!h) return;
    pthread_mutex_lock(&g_msgq.lock);
    MSG tmp[ZP_MSG_QUEUE_CAP];
    uint8_t tmpFlags[ZP_MSG_QUEUE_CAP];
    int n = 0;
    for (int k = 0; k < g_msgq.count; ++k) {
        int idx = (g_msgq.head + k) % ZP_MSG_QUEUE_CAP;
        if (g_msgq.q[idx].hwnd != h) {
            tmp[n] = g_msgq.q[idx];
            tmpFlags[n] = g_msgq.modFlags[idx];
            n++;
        }
    }
    for (int i = 0; i < n; ++i) {
        g_msgq.q[i] = tmp[i];
        g_msgq.modFlags[i] = tmpFlags[i];
    }
    g_msgq.head = 0;
    g_msgq.tail = n % ZP_MSG_QUEUE_CAP;
    g_msgq.count = n;
    pthread_mutex_unlock(&g_msgq.lock);
}

static void sync_modifiers_from_gdk(GdkModifierType state) {
    g_mod_shift   = (state & GDK_SHIFT_MASK) != 0;
    g_mod_ctrl    = (state & GDK_CONTROL_MASK) != 0;
    g_mod_alt     = (state & GDK_MOD1_MASK) != 0;
    g_mouse_down[0] = (state & GDK_BUTTON1_MASK) != 0;
    g_mouse_down[1] = (state & GDK_BUTTON3_MASK) != 0;
    g_mouse_down[2] = (state & GDK_BUTTON2_MASK) != 0;
}

static WPARAM mk_flags_from_state(GdkModifierType state) {
    WPARAM w = 0;
    if (state & GDK_BUTTON1_MASK) w |= MK_LBUTTON;
    if (state & GDK_BUTTON3_MASK) w |= MK_RBUTTON;
    if (state & GDK_BUTTON2_MASK) w |= MK_MBUTTON;
    if (state & GDK_SHIFT_MASK)   w |= MK_SHIFT;
    if (state & GDK_CONTROL_MASK) w |= MK_CONTROL;
    return w;
}

static int vk_from_gdk_keyval(guint kv) {
    if (kv >= GDK_KEY_a && kv <= GDK_KEY_z) return 'A' + (int)(kv - GDK_KEY_a);
    if (kv >= GDK_KEY_A && kv <= GDK_KEY_Z) return 'A' + (int)(kv - GDK_KEY_A);
    if (kv >= GDK_KEY_0 && kv <= GDK_KEY_9) return '0' + (int)(kv - GDK_KEY_0);
    if (kv >= GDK_KEY_KP_0 && kv <= GDK_KEY_KP_9) return '0' + (int)(kv - GDK_KEY_KP_0);
    if (kv >= GDK_KEY_F1 && kv <= GDK_KEY_F12) return VK_F1 + (int)(kv - GDK_KEY_F1);
    if (kv >= GDK_KEY_KP_F1 && kv <= GDK_KEY_KP_F4) return VK_F1 + (int)(kv - GDK_KEY_KP_F1);

    switch (kv) {
        case GDK_KEY_BackSpace:    return VK_BACK;
        case GDK_KEY_Tab:
        case GDK_KEY_ISO_Left_Tab: return VK_TAB;
        case GDK_KEY_Return:
        case GDK_KEY_ISO_Enter:
        case GDK_KEY_KP_Enter:     return VK_RETURN;
        case GDK_KEY_Escape:       return VK_ESCAPE;
        case GDK_KEY_space:        return VK_SPACE;
        case GDK_KEY_Delete:
        case GDK_KEY_KP_Delete:    return VK_DELETE;
        case GDK_KEY_Insert:
        case GDK_KEY_KP_Insert:    return VK_INSERT;
        case GDK_KEY_Left:
        case GDK_KEY_KP_Left:      return VK_LEFT;
        case GDK_KEY_Up:
        case GDK_KEY_KP_Up:        return VK_UP;
        case GDK_KEY_Right:
        case GDK_KEY_KP_Right:     return VK_RIGHT;
        case GDK_KEY_Down:
        case GDK_KEY_KP_Down:      return VK_DOWN;
        case GDK_KEY_Home:
        case GDK_KEY_KP_Home:      return VK_HOME;
        case GDK_KEY_End:
        case GDK_KEY_KP_End:       return VK_END;
        case GDK_KEY_Page_Up:
        case GDK_KEY_KP_Page_Up:   return VK_PRIOR;
        case GDK_KEY_Page_Down:
        case GDK_KEY_KP_Page_Down: return VK_NEXT;
        case GDK_KEY_Shift_L:
        case GDK_KEY_Shift_R:      return VK_SHIFT;
        case GDK_KEY_Control_L:
        case GDK_KEY_Control_R:    return VK_CONTROL;
        case GDK_KEY_Alt_L:
        case GDK_KEY_Alt_R:        return VK_MENU;
        case GDK_KEY_plus:
        case GDK_KEY_equal:        return VK_OEM_PLUS;
        case GDK_KEY_KP_Add:       return VK_ADD;
        case GDK_KEY_minus:
        case GDK_KEY_underscore:   return VK_OEM_MINUS;
        case GDK_KEY_KP_Subtract:  return VK_SUBTRACT;
        case GDK_KEY_exclam:       return '1';
        case GDK_KEY_at:           return '2';
        case GDK_KEY_numbersign:   return '3';
        case GDK_KEY_dollar:       return '4';
        case GDK_KEY_percent:      return '5';
        case GDK_KEY_asciicircum:  return '6';
        case GDK_KEY_ampersand:    return '7';
        case GDK_KEY_asterisk:     return '8';
        case GDK_KEY_parenleft:    return '9';
        case GDK_KEY_parenright:   return '0';
        case GDK_KEY_comma:        return VK_OEM_COMMA;
        case GDK_KEY_period:
        case GDK_KEY_KP_Decimal:   return VK_OEM_PERIOD;
        case GDK_KEY_bracketleft:  return VK_OEM_4;
        case GDK_KEY_bracketright: return VK_OEM_6;
        default: return 0;
    }
}

static const char* gdk_cursor_name_from_idc(HCURSOR hCur) {
    intptr_t id = (intptr_t)hCur;
    if (id == (intptr_t)IDC_IBEAM)    return "text";
    if (id == (intptr_t)IDC_WAIT)     return "wait";
    if (id == (intptr_t)IDC_CROSS)    return "crosshair";
    if (id == (intptr_t)IDC_SIZEALL)  return "move";
    if (id == (intptr_t)IDC_SIZENWSE) return "nwse-resize";
    if (id == (intptr_t)IDC_SIZENESW) return "nesw-resize";
    if (id == (intptr_t)IDC_SIZEWE)   return "ew-resize";
    if (id == (intptr_t)IDC_SIZENS)   return "ns-resize";
    if (id == (intptr_t)IDC_HAND)     return "pointer";
    return "default";
}

static void apply_cursor_to_hwnd(HWND hwnd, HCURSOR hCur) {
    HWND top = get_top_level_hwnd(hwnd);
    if (!top || !top->gtkArea || !gtk_widget_get_realized(top->gtkArea)) return;
    GdkWindow *gw = gtk_widget_get_window(top->gtkArea);
    if (!gw) return;
    static HCURSOR g_last_applied_cursor = (HCURSOR)(intptr_t)-1;
    static GdkWindow *g_last_cursor_gw = NULL;
    if (gw == g_last_cursor_gw && hCur == g_last_applied_cursor) return;
    GdkDisplay *disp = gdk_window_get_display(gw);
    if (!disp) return;
    if (g_gdk_cursor) {
        g_object_unref(g_gdk_cursor);
        g_gdk_cursor = NULL;
    }
    g_gdk_cursor = gdk_cursor_new_from_name(disp, gdk_cursor_name_from_idc(hCur));
    gdk_window_set_cursor(gw, g_gdk_cursor);
    g_last_cursor_gw = gw;
    g_last_applied_cursor = hCur;
}

/* Ensure memDC matches logical client area size scaled to physical pixels */
static double g_ui_scale = 0.0;

static double get_ui_scale(void) {
    if (g_ui_scale > 0.1) return g_ui_scale;
    const char *envScale = getenv("ZUPATHER_UI_SCALE");
    if (envScale && envScale[0]) {
        double v = atof(envScale);
        if (v >= 0.75 && v <= 3.0) {
            g_ui_scale = v;
            return g_ui_scale;
        }
    }
    double sc = 1.0;
    if (g_gtk_inited) {
        GtkSettings *s = gtk_settings_get_default();
        if (s) {
            gint xft_dpi = 0;
            g_object_get(s, "gtk-xft-dpi", &xft_dpi, NULL);
            if (xft_dpi > 0) {
                sc = (double)xft_dpi / (96.0 * 1024.0);
            }
        }
    }
    if (sc < 1.0) sc = 1.0;
    if (sc > 3.0) sc = 3.0;
    if (fabs(sc - 1.0) < 0.03) sc = 1.0;

    g_ui_scale = sc;
    return g_ui_scale;
}

static void ensure_hwnd_memdc(HWND hwnd, int w, int h) {
    if (!hwnd) return;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    double sc = get_ui_scale();
    int pw = (int)lround((double)w * sc);
    int ph = (int)lround((double)h * sc);
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;
    if (hwnd->hdcMem && hwnd->clientW == w && hwnd->clientH == h &&
        hwnd->physW == pw && hwnd->physH == ph) {
        return;
    }

    if (hwnd->hbmpMem) { DeleteObject(hwnd->hbmpMem); hwnd->hbmpMem = NULL; }
    if (hwnd->hdcMem)  { DeleteDC(hwnd->hdcMem); hwnd->hdcMem = NULL; }

    hwnd->clientW = w;
    hwnd->clientH = h;
    hwnd->physW = pw;
    hwnd->physH = ph;
    hwnd->hdcMem = CreateCompatibleDC(NULL);
    hwnd->hbmpMem = zp_linux_create_rgb24_dib_scaled(w, h, sc);
    SelectObject(hwnd->hdcMem, hwnd->hbmpMem);
    zp_linux_hdc_set_base_scale(hwnd->hdcMem, sc);
}

/* =========================================================================
 * 2. Menu Helpers (GtkMenuBar & GtkMenu Popups)
 * ========================================================================= */
static void sanitize_menu_label(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < cap; ++i) {
        if (src[i] == '&') {
            if (src[i + 1] == '&') {
                dst[j++] = '&';
                i++;
            }
            continue; /* Strip single Win32 mnemonic '&' cleanly, preserve literal '&&' */
        }
        if (src[i] == '\t') {
            /* Keep shortcut hint spaced cleanly */
            if (j + 4 < cap) {
                dst[j++] = ' '; dst[j++] = ' '; dst[j++] = ' ';
            }
            continue;
        }
        dst[j++] = src[i];
    }
    dst[j] = '\0';
}

typedef struct {
    HWND     target;
    UINT_PTR id;
    BOOL     isPopup;
    UINT_PTR *popupResult;
    BOOL     *popupDone;
} ZP_MenuCallbackData;

static void on_gtk_menu_item_activate(GtkMenuItem *mi, gpointer user_data) {
    (void)mi;
    ZP_MenuCallbackData *cb = (ZP_MenuCallbackData*)user_data;
    if (!cb) return;
    if (cb->isPopup) {
        if (cb->popupResult) *cb->popupResult = cb->id;
        if (cb->popupDone)   *cb->popupDone = TRUE;
    } else if (cb->target && is_valid_hwnd(cb->target)) {
        dismiss_active_borderless_popups(cb->target);
        SendMessageA(cb->target, WM_COMMAND, MAKEWPARAM((UINT)cb->id, 0), 0);
        if (cb->target->enabled && cb->target->gtkArea && GTK_IS_WIDGET(cb->target->gtkArea) && gtk_widget_get_can_focus(cb->target->gtkArea)) {
            gtk_widget_grab_focus(cb->target->gtkArea);
        }
        queue_redraw_hwnd(cb->target);
    }
}

static GtkWidget* build_gtk_menu_recursive(HMENU hMenu, HWND hwndTarget, BOOL isPopup,
                                           UINT_PTR *popupResult, BOOL *popupDone, GSList **allocList) {
    if (!hMenu) return NULL;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    GtkWidget *menu = gtk_menu_new();
    for (int i = 0; i < m->count; ++i) {
        ZP_MenuItem *it = &m->items[i];
        if (it->flags & MF_SEPARATOR) {
            GtkWidget *sep = gtk_separator_menu_item_new();
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), sep);
            gtk_widget_show(sep);
        } else if (it->flags & MF_POPUP) {
            char label[128];
            sanitize_menu_label(it->text, label, sizeof(label));
            GtkWidget *mi = gtk_menu_item_new_with_label(label);
            if (it->subMenu) {
                GtkWidget *sub = build_gtk_menu_recursive(it->subMenu, hwndTarget, isPopup, popupResult, popupDone, allocList);
                gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), sub);
            }
            gtk_widget_set_sensitive(mi, (it->flags & MF_GRAYED) ? FALSE : TRUE);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
            gtk_widget_show(mi);
        } else {
            char label[128];
            sanitize_menu_label(it->text, label, sizeof(label));
            GtkWidget *mi;
            if (it->flags & MF_CHECKED) {
                mi = gtk_check_menu_item_new_with_label(label);
                gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mi), TRUE);
            } else {
                mi = gtk_menu_item_new_with_label(label);
            }
            gtk_widget_set_sensitive(mi, (it->flags & MF_GRAYED) ? FALSE : TRUE);
            ZP_MenuCallbackData *cb = (ZP_MenuCallbackData*)calloc(1, sizeof(ZP_MenuCallbackData));
            cb->target = hwndTarget;
            cb->id = it->id;
            cb->isPopup = isPopup;
            cb->popupResult = popupResult;
            cb->popupDone = popupDone;
            if (allocList) {
                *allocList = g_slist_prepend(*allocList, cb);
                g_signal_connect(mi, "activate", G_CALLBACK(on_gtk_menu_item_activate), cb);
            } else {
                g_signal_connect_data(mi, "activate", G_CALLBACK(on_gtk_menu_item_activate), cb, (GClosureNotify)free, 0);
            }
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
            gtk_widget_show(mi);
        }
    }
    return menu;
}

static void on_menubar_shell_deactivate(GtkMenuShell *ms, gpointer user_data) {
    (void)ms;
    HWND hwnd = (HWND)user_data;
    if (hwnd && is_valid_hwnd(hwnd) && hwnd->enabled &&
        hwnd->gtkWin && GTK_IS_WINDOW(hwnd->gtkWin) && gtk_window_is_active(GTK_WINDOW(hwnd->gtkWin)) &&
        hwnd->gtkArea && GTK_IS_WIDGET(hwnd->gtkArea) && gtk_widget_get_can_focus(hwnd->gtkArea)) {
        gtk_widget_grab_focus(hwnd->gtkArea);
    }
}

static void rebuild_gtk_menubar(HWND hwnd);
static gboolean idle_rebuild_menubar_cb(gpointer data) {
    HWND hwnd = (HWND)data;
    if (hwnd && is_valid_hwnd(hwnd)) {
        rebuild_gtk_menubar(hwnd);
    }
    return G_SOURCE_REMOVE;
}

static void rebuild_gtk_menubar(HWND hwnd) {
    if (!hwnd || !is_valid_hwnd(hwnd)) return;
    if (g_main_thread_set && !pthread_equal(pthread_self(), g_main_thread)) {
        g_idle_add(idle_rebuild_menubar_cb, (gpointer)hwnd);
        return;
    }
    if (!hwnd->gtkVBox || !GTK_IS_BOX(hwnd->gtkVBox)) return;
    if (hwnd->gtkMenuBar) {
        gtk_container_remove(GTK_CONTAINER(hwnd->gtkVBox), hwnd->gtkMenuBar);
        hwnd->gtkMenuBar = NULL;
    }
    if (!hwnd->hMenu) {
        hwnd->menuBarH = 0;
        return;
    }
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hwnd->hMenu;
    GtkWidget *bar = gtk_menu_bar_new();
    for (int i = 0; i < m->count; ++i) {
        ZP_MenuItem *it = &m->items[i];
        char label[128];
        sanitize_menu_label(it->text, label, sizeof(label));
        GtkWidget *mi = gtk_menu_item_new_with_label(label);
        if ((it->flags & MF_POPUP) && it->subMenu) {
            GtkWidget *sub = build_gtk_menu_recursive(it->subMenu, hwnd, FALSE, NULL, NULL, NULL);
            if (sub) {
                g_signal_connect(sub, "deactivate", G_CALLBACK(on_menubar_shell_deactivate), hwnd);
            }
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), sub);
        } else {
            ZP_MenuCallbackData *cb = (ZP_MenuCallbackData*)calloc(1, sizeof(ZP_MenuCallbackData));
            cb->target = hwnd;
            cb->id = it->id;
            cb->isPopup = FALSE;
            g_signal_connect_data(mi, "activate", G_CALLBACK(on_gtk_menu_item_activate), cb, (GClosureNotify)free, 0);
        }
        gtk_menu_shell_append(GTK_MENU_SHELL(bar), mi);
        gtk_widget_show(mi);
    }
    g_signal_connect(bar, "deactivate", G_CALLBACK(on_menubar_shell_deactivate), hwnd);
    gtk_box_pack_start(GTK_BOX(hwnd->gtkVBox), bar, FALSE, FALSE, 0);
    gtk_box_reorder_child(GTK_BOX(hwnd->gtkVBox), bar, 0);
    gtk_widget_show(bar);
    hwnd->gtkMenuBar = bar;
    if (hwnd->gtkArea && GTK_IS_WIDGET(hwnd->gtkArea) && gtk_widget_get_realized(hwnd->gtkArea)) {
        gtk_widget_grab_focus(hwnd->gtkArea);
    }

    double sc = get_ui_scale();
    static GtkCssProvider *s_menu_css = NULL;
    if (!s_menu_css) {
        s_menu_css = gtk_css_provider_new();
        int px = (int)lround(13.0 * sc);
        if (px < 12) px = 12;
        int padV = (int)lround(3.0 * sc);
        int padH = (int)lround(8.0 * sc);
        char css[768];
        snprintf(css, sizeof(css),
                 "menubar, menubar > menuitem, menubar > menuitem > label { "
                 "font-family: \"Atkinson Hyperlegible\", sans-serif; font-size: %dpx; } "
                 "menubar { padding: 0 2px; min-height: 0; } "
                 "menubar > menuitem { padding: %dpx %dpx; min-height: 0; } "
                 "menu, menu menuitem, menu menuitem label, menu menuitem accelerator { "
                 "font-family: \"Atkinson Hyperlegible\", sans-serif; font-size: %dpx; } "
                 "menu menuitem { padding: %dpx %dpx; }",
                 px, padV, padH, px, padV, padH);
        gtk_css_provider_load_from_data(s_menu_css, css, -1, NULL);
        GdkScreen *scr = gdk_screen_get_default();
        if (scr) {
            gtk_style_context_add_provider_for_screen(
                scr, GTK_STYLE_PROVIDER(s_menu_css), GTK_STYLE_PROVIDER_PRIORITY_USER);
        }
    }

    GtkRequisition min_req, nat_req;
    gtk_widget_get_preferred_size(bar, &min_req, &nat_req);
    hwnd->menuBarH = nat_req.height > 0 ? nat_req.height : 24;
}

/* =========================================================================
 * 3. Built-in Control Procs, Recursive Paint/Hit-Test & GTK3 Signals
 * ========================================================================= */
static void get_child_offset_in_top(HWND h, int *out_x, int *out_y) {
    int ox = 0, oy = 0;
    while (h && !h->isTopLevel && h->parent) {
        ox += h->x;
        oy += h->y;
        h = h->parent;
    }
    if (out_x) *out_x = ox;
    if (out_y) *out_y = oy;
}

static BOOL is_descendant_or_self(HWND h, HWND root) {
    while (h) {
        if (h == root) return TRUE;
        if (h->isTopLevel) break;
        h = h->parent;
    }
    return FALSE;
}

static LRESULT CALLBACK zp_builtin_button_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case BM_SETCHECK:
            hwnd->checkState = (wParam != 0) ? 1 : 0;
            if (hwnd->userData) *(bool*)hwnd->userData = (wParam != 0);
            queue_redraw_hwnd(hwnd);
            return 0;
        case BM_GETCHECK:
            if (hwnd->userData) return (*(bool*)hwnd->userData) ? BST_CHECKED : BST_UNCHECKED;
            return hwnd->checkState ? BST_CHECKED : BST_UNCHECKED;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            if ((hwnd->style & 0x0FL) == BS_OWNERDRAW) {
                DRAWITEMSTRUCT dis;
                memset(&dis, 0, sizeof(dis));
                dis.CtlType = ODT_BUTTON;
                dis.CtlID = (UINT)hwnd->idCtrl;
                dis.hwndItem = hwnd;
                dis.hDC = hdc;
                dis.rcItem = rc;
                dis.itemAction = ODA_DRAWENTIRE;
                dis.itemState = ((hwnd == g_focus_hwnd) ? ODS_FOCUS : 0)
                              | ((hwnd == g_pressed_btn) ? ODS_SELECTED : 0)
                              | (!hwnd->enabled ? ODS_DISABLED : 0);
                HWND target = hwnd->parent ? hwnd->parent : get_top_level_hwnd(hwnd);
                SendMessageA(target, WM_DRAWITEM, (WPARAM)hwnd->idCtrl, (LPARAM)&dis);
            } else if ((hwnd->style & 0x0F) == BS_AUTOCHECKBOX || (hwnd->style & 0x0F) == BS_CHECKBOX) {
                bool is_dark = (g_current_theme == THEME_DARK);
                bool is_checked = hwnd->userData ? (*(bool*)hwnd->userData) : (hwnd->checkState != 0);
                int box_dim = 14;
                int box_x = 1;
                int box_y = (hwnd->h - box_dim) / 2;
                RECT rcBox = { box_x, box_y, box_x + box_dim, box_y + box_dim };

                COLORREF bd_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
                COLORREF bg_col = is_checked
                    ? (is_dark ? RGB(20, 85, 160) : RGB(0, 120, 215))
                    : (is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255));

                HBRUSH bg_br = CreateSolidBrush(bg_col);
                FillRect(hdc, &rcBox, bg_br);
                DeleteObject(bg_br);

                HPEN pen = CreatePen(PS_SOLID, 1, bd_col);
                HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, rcBox.left, rcBox.top, rcBox.right, rcBox.bottom);
                SelectObject(hdc, old_br);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);

                if (is_checked) {
                    HPEN chk_pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                    HPEN old_cp = (HPEN)SelectObject(hdc, chk_pen);
                    MoveToEx(hdc, box_x + 3, box_y + 7, NULL);
                    LineTo(hdc, box_x + 6, box_y + 11);
                    LineTo(hdc, box_x + 11, box_y + 3);
                    SelectObject(hdc, old_cp);
                    DeleteObject(chk_pen);
                }

                RECT rcText = rc;
                rcText.left = box_x + box_dim + 7;
                SetTextColor(hdc, is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45));
                SetBkMode(hdc, TRANSPARENT);
                HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
                DrawTextA(hdc, hwnd->windowText, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                if (old_f) SelectObject(hdc, old_f);
            } else {
                bool is_dark = (g_current_theme == THEME_DARK);
                bool is_pressed = (hwnd == g_pressed_btn);
                HBRUSH br = CreateSolidBrush(is_pressed
                    ? (is_dark ? RGB(68, 76, 92) : RGB(205, 214, 226))
                    : (is_dark ? RGB(52, 57, 68) : RGB(228, 232, 238)));
                FillRect(hdc, &rc, br);
                DeleteObject(br);
                HPEN pen = CreatePen(PS_SOLID, 1, is_pressed
                    ? (is_dark ? RGB(88, 155, 245) : RGB(0, 120, 215))
                    : (is_dark ? RGB(82, 90, 106) : RGB(170, 178, 190)));
                HPEN old_p = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_b = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
                SelectObject(hdc, old_b);
                SelectObject(hdc, old_p);
                DeleteObject(pen);
                SetTextColor(hdc, is_dark ? RGB(236, 240, 248) : RGB(25, 28, 34));
                SetBkMode(hdc, TRANSPARENT);
                RECT rcT = rc;
                if (is_pressed) { rcT.left += 1; rcT.top += 1; }
                HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
                DrawTextA(hdc, hwnd->windowText, -1, &rcT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                if (old_f) SelectObject(hdc, old_f);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK zp_builtin_static_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            bool is_dark = (g_current_theme == THEME_DARK);
            SetTextColor(hdc, is_dark ? 0x00D0D0D0 : 0x00242830);
            SetBkMode(hdc, TRANSPARENT);
            if (hwnd->parent) {
                SendMessageA(hwnd->parent, WM_CTLCOLORSTATIC, (WPARAM)hdc, (LPARAM)hwnd);
                SetBkMode(hdc, TRANSPARENT);
            }
            UINT fmt = DT_NOPREFIX;
            if (hwnd->style & SS_CENTER) fmt |= DT_CENTER;
            else if (hwnd->style & SS_RIGHT) fmt |= DT_RIGHT;
            else fmt |= DT_LEFT;
            if (strchr(hwnd->windowText, '\n')) fmt |= DT_WORDBREAK;
            else if (hwnd->style & SS_CENTERIMAGE) fmt |= DT_VCENTER | DT_SINGLELINE;
            else fmt |= DT_VCENTER | DT_SINGLELINE;
            HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
            DrawTextA(hdc, hwnd->windowText, -1, &rc, fmt);
            if (old_f) SelectObject(hdc, old_f);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK zp_builtin_edit_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case EM_SETSEL:
            hwnd->editSelStart = (int)wParam;
            hwnd->editSelEnd = (int)lParam;
            return 0;
        case EM_LIMITTEXT:
            hwnd->editLimit = (int)wParam;
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            bool is_dark = (g_current_theme == THEME_DARK);
            bool focused = (hwnd == g_focus_hwnd);
            bool has_border = ((hwnd->style & WS_BORDER) || (hwnd->exStyle & WS_EX_CLIENTEDGE)) ? true : false;
            COLORREF bg_col = is_dark ? (has_border ? RGB(36, 40, 48) : RGB(32, 36, 44)) : RGB(255, 255, 255);
            COLORREF bd_col = focused
                ? (is_dark ? RGB(82, 152, 242) : RGB(0, 120, 215))
                : (is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194));
            COLORREF txt_col = is_dark ? RGB(220, 225, 235) : RGB(20, 24, 32);

            HBRUSH br = CreateSolidBrush(bg_col);
            FillRect(hdc, &rc, br);
            DeleteObject(br);

            if (has_border) {
                HPEN pen = CreatePen(PS_SOLID, 1, bd_col);
                HPEN old_pen = (HPEN)SelectObject(hdc, pen);
                HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
                SelectObject(hdc, old_br);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);
            }

            SetTextColor(hdc, txt_col);
            SetBkMode(hdc, TRANSPARENT);
            RECT rcTxt = rc;
            int padX = (hwnd->w <= 52 && ((hwnd->style & 0x03L) == ES_CENTER)) ? 2 : 7;
            rcTxt.left += padX;
            rcTxt.right -= padX;
            UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
            if ((hwnd->style & 0x03L) == ES_CENTER) fmt |= DT_CENTER;
            else if ((hwnd->style & 0x03L) == ES_RIGHT) fmt |= DT_RIGHT;
            else fmt |= DT_LEFT;

            HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
            DrawTextA(hdc, hwnd->windowText, -1, &rcTxt, fmt);

            if (focused && !(hwnd->style & ES_READONLY)) {
                SIZE sz = {0, 0};
                GetTextExtentPoint32A(hdc, hwnd->windowText, (int)strlen(hwnd->windowText), &sz);
                int cx = ((hwnd->style & 0x03L) == ES_CENTER)
                    ? ((rcTxt.left + rcTxt.right + sz.cx) / 2 + 1)
                    : (((hwnd->style & 0x03L) == ES_RIGHT) ? (rcTxt.right - 1) : (rcTxt.left + sz.cx + 1));
                if (cx > rcTxt.right) cx = rcTxt.right;
                if (cx < rcTxt.left) cx = rcTxt.left;
                HPEN cpen = CreatePen(PS_SOLID, 1, txt_col);
                HPEN op = (HPEN)SelectObject(hdc, cpen);
                int cy_mid = (rc.top + rc.bottom) / 2;
                int c_top = cy_mid - 7;
                int c_bot = cy_mid + 7;
                if (c_top < rc.top + 3) c_top = rc.top + 3;
                if (c_bot > rc.bottom - 3) c_bot = rc.bottom - 3;
                MoveToEx(hdc, cx, c_top, NULL);
                LineTo(hdc, cx, c_bot);
                SelectObject(hdc, op);
                DeleteObject(cpen);
            }
            if (old_f) SelectObject(hdc, old_f);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void zp_lb_metrics(HWND hwnd, int *outItemH, int *outMaxVis, int *outMaxTop, BOOL *outHasScroll) {
    int itemH = (hwnd->listItemH > 0) ? hwnd->listItemH : 20;
    int innerH = hwnd->h - 4;
    if (innerH < itemH) innerH = itemH;
    int maxVis = innerH / itemH;
    if (maxVis < 1) maxVis = 1;
    int maxTop = hwnd->listCount - maxVis;
    if (maxTop < 0) maxTop = 0;
    if (hwnd->topIndex < 0) hwnd->topIndex = 0;
    if (hwnd->topIndex > maxTop) hwnd->topIndex = maxTop;
    if (outItemH) *outItemH = itemH;
    if (outMaxVis) *outMaxVis = maxVis;
    if (outMaxTop) *outMaxTop = maxTop;
    if (outHasScroll) *outHasScroll = (hwnd->listCount > maxVis);
}

static void zp_lb_thumb_rect(HWND hwnd, int maxVis, int maxTop, int *outTrackX, int *outTrackY, int *outTrackH, int *outThumbY, int *outThumbH) {
    int tx = hwnd->w - 13;
    int ty = 3;
    int th = hwnd->h - 6;
    if (th < 16) th = 16;
    int thumbH = (hwnd->listCount > 0) ? (int)lround((double)th * (double)maxVis / (double)hwnd->listCount) : th;
    if (thumbH < 22) thumbH = 22;
    if (thumbH > th) thumbH = th;
    int scrollSpan = th - thumbH;
    int thumbY = ty;
    if (maxTop > 0 && scrollSpan > 0) {
        thumbY = ty + (int)lround((double)hwnd->topIndex * (double)scrollSpan / (double)maxTop);
    }
    if (thumbY < ty) thumbY = ty;
    if (thumbY + thumbH > ty + th) thumbY = ty + th - thumbH;
    if (outTrackX) *outTrackX = tx;
    if (outTrackY) *outTrackY = ty;
    if (outTrackH) *outTrackH = th;
    if (outThumbY) *outThumbY = thumbY;
    if (outThumbH) *outThumbH = thumbH;
}

static void zp_lb_ensure_visible(HWND hwnd, int idx) {
    if (!hwnd || idx < 0 || idx >= hwnd->listCount) return;
    int maxVis = 1, maxTop = 0;
    zp_lb_metrics(hwnd, NULL, &maxVis, &maxTop, NULL);
    if (idx < hwnd->topIndex) {
        hwnd->topIndex = idx;
    } else if (idx >= hwnd->topIndex + maxVis) {
        hwnd->topIndex = idx - maxVis + 1;
    }
    if (hwnd->topIndex < 0) hwnd->topIndex = 0;
    if (hwnd->topIndex > maxTop) hwnd->topIndex = maxTop;
}

static LRESULT CALLBACK zp_builtin_listbox_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case LB_SETITEMHEIGHT:
            if (lParam > 0) hwnd->listItemH = (int)lParam;
            return 0;
        case LB_ADDSTRING: {
            if (!lParam) return LB_ERR;
            const char *str = (const char*)lParam;
            if (hwnd->listCount >= hwnd->listCap) {
                int newCap = hwnd->listCap == 0 ? 16 : hwnd->listCap * 2;
                hwnd->listItems = (char**)realloc(hwnd->listItems, (size_t)newCap * sizeof(char*));
                hwnd->itemDatas = (ULONG_PTR*)realloc(hwnd->itemDatas, (size_t)newCap * sizeof(ULONG_PTR));
                hwnd->listCap = newCap;
            }
            hwnd->listItems[hwnd->listCount] = strdup(str);
            hwnd->itemDatas[hwnd->listCount] = 0;
            queue_redraw_hwnd(hwnd);
            return hwnd->listCount++;
        }
        case LB_RESETCONTENT:
            for (int i = 0; i < hwnd->listCount; ++i) free(hwnd->listItems[i]);
            hwnd->listCount = 0;
            hwnd->selIndex = LB_ERR;
            hwnd->hoverIndex = -1;
            hwnd->topIndex = 0;
            queue_redraw_hwnd(hwnd);
            return 0;
        case LB_SETCURSEL: {
            int idx = (int)wParam;
            if (idx < -1 || idx >= hwnd->listCount) idx = LB_ERR;
            hwnd->selIndex = idx;
            if (idx >= 0) zp_lb_ensure_visible(hwnd, idx);
            queue_redraw_hwnd(hwnd);
            return (idx >= 0) ? idx : LB_ERR;
        }
        case LB_GETCURSEL:
            return (hwnd->selIndex >= 0 && hwnd->selIndex < hwnd->listCount) ? hwnd->selIndex : LB_ERR;
        case LB_GETCOUNT:
            return hwnd->listCount;
        case LB_GETTEXT: {
            int idx = (int)wParam;
            char *outBuf = (char*)lParam;
            if (idx < 0 || idx >= hwnd->listCount || !outBuf) return LB_ERR;
            strcpy(outBuf, hwnd->listItems[idx] ? hwnd->listItems[idx] : "");
            return (LRESULT)strlen(outBuf);
        }
        case LB_GETTEXTLEN: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return LB_ERR;
            return (LRESULT)strlen(hwnd->listItems[idx] ? hwnd->listItems[idx] : "");
        }
        case LB_SETITEMDATA: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return LB_ERR;
            hwnd->itemDatas[idx] = (ULONG_PTR)lParam;
            return TRUE;
        }
        case LB_GETITEMDATA: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return LB_ERR;
            return (LRESULT)hwnd->itemDatas[idx];
        }
        case LB_DELETESTRING: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return LB_ERR;
            free(hwnd->listItems[idx]);
            for (int j = idx; j < hwnd->listCount - 1; ++j) {
                hwnd->listItems[j] = hwnd->listItems[j + 1];
                hwnd->itemDatas[j] = hwnd->itemDatas[j + 1];
            }
            hwnd->listCount--;
            if (hwnd->selIndex >= hwnd->listCount) hwnd->selIndex = hwnd->listCount - 1;
            if (hwnd->hoverIndex >= hwnd->listCount) hwnd->hoverIndex = -1;
            zp_lb_metrics(hwnd, NULL, NULL, NULL, NULL);
            queue_redraw_hwnd(hwnd);
            return hwnd->listCount;
        }
        case LB_GETTOPINDEX: {
            zp_lb_metrics(hwnd, NULL, NULL, NULL, NULL);
            return hwnd->topIndex;
        }
        case LB_SETTOPINDEX: {
            int idx = (int)wParam;
            int maxTop = 0;
            zp_lb_metrics(hwnd, NULL, NULL, &maxTop, NULL);
            if (idx < 0) idx = 0;
            if (idx > maxTop) idx = maxTop;
            hwnd->topIndex = idx;
            queue_redraw_hwnd(hwnd);
            return 0;
        }
        case LB_ITEMFROMPOINT: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            int itemH = 20, maxVis = 1;
            BOOL hasScroll = FALSE;
            zp_lb_metrics(hwnd, &itemH, &maxVis, NULL, &hasScroll);
            int itemRight = hasScroll ? (hwnd->w - 14) : (hwnd->w - 2);
            int listBottom = 2 + maxVis * itemH;
            if (x < 2 || x >= itemRight || y < 2 || y >= listBottom) {
                return MAKEWPARAM(0, 1);
            }
            int idx = hwnd->topIndex + ((y - 2) / itemH);
            if (idx < 0 || idx >= hwnd->listCount) return MAKEWPARAM(0, 1);
            return MAKEWPARAM(idx, 0);
        }
        case LB_GETITEMRECT: {
            int idx = (int)wParam;
            RECT *prc = (RECT *)lParam;
            if (!prc || idx < 0 || idx >= hwnd->listCount) return LB_ERR;
            int itemH = 20;
            BOOL hasScroll = FALSE;
            zp_lb_metrics(hwnd, &itemH, NULL, NULL, &hasScroll);
            int rel = idx - hwnd->topIndex;
            prc->left = 2;
            prc->right = hasScroll ? (hwnd->w - 14) : (hwnd->w - 2);
            prc->top = 2 + rel * itemH;
            prc->bottom = prc->top + itemH;
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int maxTop = 0;
            zp_lb_metrics(hwnd, NULL, NULL, &maxTop, NULL);
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            hwnd->topIndex += (zDelta > 0) ? -2 : 2;
            if (hwnd->topIndex < 0) hwnd->topIndex = 0;
            if (hwnd->topIndex > maxTop) hwnd->topIndex = maxTop;
            queue_redraw_hwnd(hwnd);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            bool is_dark = (g_current_theme == THEME_DARK);
            BOOL isFocused = (hwnd == g_focus_hwnd);
            HBRUSH bgBr = CreateSolidBrush(is_dark ? RGB(20, 23, 29) : RGB(255, 255, 255));
            FillRect(hdc, &rc, bgBr);
            DeleteObject(bgBr);

            COLORREF borderCol = isFocused
                ? (is_dark ? RGB(75, 145, 230) : RGB(24, 102, 206))
                : (is_dark ? RGB(58, 66, 80) : RGB(180, 188, 200));
            HPEN borderPen = CreatePen(PS_SOLID, 1, borderCol);
            HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
            HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBrush);
            DeleteObject(borderPen);

            int itemH = 20, maxVis = 1, maxTop = 0;
            BOOL hasScroll = FALSE;
            zp_lb_metrics(hwnd, &itemH, &maxVis, &maxTop, &hasScroll);
            int itemRight = hasScroll ? (hwnd->w - 14) : (hwnd->w - 2);
            int curY = 2;
            int maxDraw = maxVis;
            HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
            for (int p = hwnd->topIndex; p < hwnd->listCount && (p - hwnd->topIndex) < maxDraw; ++p) {
                RECT rcItem = { 2, curY, itemRight, curY + itemH };
                if ((hwnd->style & LBS_OWNERDRAWFIXED) && hwnd->parent) {
                    DRAWITEMSTRUCT dis;
                    memset(&dis, 0, sizeof(dis));
                    dis.CtlType = ODT_LISTBOX;
                    dis.CtlID = (UINT)hwnd->idCtrl;
                    dis.itemID = (UINT)p;
                    dis.itemAction = ODA_DRAWENTIRE;
                    dis.itemState = ((p == hwnd->selIndex) ? ODS_SELECTED : 0) |
                                    ((p == hwnd->selIndex && isFocused) ? ODS_FOCUS : 0) |
                                    ((p == hwnd->hoverIndex) ? ODS_HOTLIGHT : 0);
                    dis.hwndItem = hwnd;
                    dis.hDC = hdc;
                    dis.rcItem = rcItem;
                    dis.itemData = (p < hwnd->listCount) ? hwnd->itemDatas[p] : 0;
                    SendMessageA(hwnd->parent, WM_DRAWITEM, (WPARAM)hwnd->idCtrl, (LPARAM)&dis);
                } else {
                    BOOL isSel = (p == hwnd->selIndex);
                    BOOL isHot = (p == hwnd->hoverIndex);
                    COLORREF rowBg;
                    COLORREF rowTxt;
                    if (isSel) {
                        rowBg = isFocused
                            ? (is_dark ? RGB(32, 98, 184) : RGB(22, 102, 206))
                            : (is_dark ? RGB(32, 56, 88) : RGB(196, 222, 252));
                        rowTxt = (isFocused || is_dark) ? RGB(255, 255, 255) : RGB(12, 42, 94);
                    } else if (isHot) {
                        rowBg = is_dark ? RGB(36, 44, 58) : RGB(232, 241, 252);
                        rowTxt = is_dark ? RGB(235, 240, 248) : RGB(20, 28, 40);
                    } else {
                        rowBg = (p & 1)
                            ? (is_dark ? RGB(24, 28, 35) : RGB(247, 249, 252))
                            : (is_dark ? RGB(20, 23, 29) : RGB(255, 255, 255));
                        rowTxt = is_dark ? RGB(220, 224, 234) : RGB(30, 34, 42);
                    }
                    HBRUSH selBr = CreateSolidBrush(rowBg);
                    FillRect(hdc, &rcItem, selBr);
                    DeleteObject(selBr);
                    if (isSel) {
                        RECT rcBar = { rcItem.left, rcItem.top, rcItem.left + (isFocused ? 4 : 3), rcItem.bottom };
                        HBRUSH barBr = CreateSolidBrush(is_dark ? RGB(105, 188, 255) : RGB(10, 68, 152));
                        FillRect(hdc, &rcBar, barBr);
                        DeleteObject(barBr);
                        COLORREF frameCol = isFocused
                            ? (is_dark ? RGB(115, 192, 255) : RGB(12, 74, 158))
                            : (is_dark ? RGB(74, 124, 188) : RGB(95, 152, 224));
                        HBRUSH frBr = CreateSolidBrush(frameCol);
                        FrameRect(hdc, &rcItem, frBr);
                        DeleteObject(frBr);
                    }
                    SetTextColor(hdc, rowTxt);
                    SetBkMode(hdc, TRANSPARENT);
                    RECT rcText = rcItem;
                    rcText.left += 10;
                    rcText.right -= 6;
                    DrawTextA(hdc, hwnd->listItems[p] ? hwnd->listItems[p] : "", -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
                curY += itemH;
            }
            if (old_f) SelectObject(hdc, old_f);

            /* Vertical Scrollbar when content exceeds visible rows */
            if (hasScroll) {
                int tx = 0, ty = 0, th = 0, thumbY = 0, thumbH = 0;
                zp_lb_thumb_rect(hwnd, maxVis, maxTop, &tx, &ty, &th, &thumbY, &thumbH);
                RECT rcTrack = { tx - 1, 2, hwnd->w - 1, hwnd->h - 2 };
                HBRUSH trBr = CreateSolidBrush(is_dark ? RGB(26, 30, 38) : RGB(240, 243, 248));
                FillRect(hdc, &rcTrack, trBr);
                DeleteObject(trBr);

                COLORREF thCol = hwnd->lbScrollDragging
                    ? (is_dark ? RGB(97, 175, 239) : RGB(24, 90, 175))
                    : (is_dark ? RGB(72, 82, 98) : RGB(175, 184, 198));
                HBRUSH thBr = CreateSolidBrush(thCol);
                HPEN thPen = CreatePen(PS_SOLID, 1, thCol);
                HBRUSH oldB = (HBRUSH)SelectObject(hdc, thBr);
                HPEN oldP = (HPEN)SelectObject(hdc, thPen);
                RoundRect(hdc, tx + 1, thumbY, tx + 9, thumbY + thumbH, 4, 4);
                SelectObject(hdc, oldB);
                SelectObject(hdc, oldP);
                DeleteObject(thBr);
                DeleteObject(thPen);
            }

            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK zp_builtin_combobox_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case CB_ADDSTRING: {
            if (!lParam) return CB_ERR;
            const char *str = (const char*)lParam;
            if (hwnd->listCount >= hwnd->listCap) {
                int newCap = hwnd->listCap == 0 ? 16 : hwnd->listCap * 2;
                hwnd->listItems = (char**)realloc(hwnd->listItems, (size_t)newCap * sizeof(char*));
                hwnd->itemDatas = (ULONG_PTR*)realloc(hwnd->itemDatas, (size_t)newCap * sizeof(ULONG_PTR));
                hwnd->listCap = newCap;
            }
            hwnd->listItems[hwnd->listCount] = strdup(str);
            hwnd->itemDatas[hwnd->listCount] = 0;
            queue_redraw_hwnd(hwnd);
            return hwnd->listCount++;
        }
        case CB_RESETCONTENT:
            for (int i = 0; i < hwnd->listCount; ++i) free(hwnd->listItems[i]);
            hwnd->listCount = 0;
            hwnd->selIndex = CB_ERR;
            hwnd->windowText[0] = '\0';
            queue_redraw_hwnd(hwnd);
            return 0;
        case CB_SETCURSEL: {
            int idx = (int)wParam;
            if (idx < -1 || idx >= hwnd->listCount) idx = CB_ERR;
            hwnd->selIndex = idx;
            if (idx >= 0 && idx < hwnd->listCount && hwnd->listItems[idx]) {
                strncpy(hwnd->windowText, hwnd->listItems[idx], sizeof(hwnd->windowText) - 1);
                hwnd->windowText[sizeof(hwnd->windowText) - 1] = '\0';
            }
            queue_redraw_hwnd(hwnd);
            return (idx >= 0) ? idx : CB_ERR;
        }
        case CB_GETCURSEL:
            return (hwnd->selIndex >= 0 && hwnd->selIndex < hwnd->listCount) ? hwnd->selIndex : CB_ERR;
        case CB_GETCOUNT:
            return hwnd->listCount;
        case CB_GETLBTEXT: {
            int idx = (int)wParam;
            char *outBuf = (char*)lParam;
            if (idx < 0 || idx >= hwnd->listCount || !outBuf) return CB_ERR;
            strcpy(outBuf, hwnd->listItems[idx] ? hwnd->listItems[idx] : "");
            return (LRESULT)strlen(outBuf);
        }
        case CB_GETLBTEXTLEN: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return CB_ERR;
            return (LRESULT)strlen(hwnd->listItems[idx] ? hwnd->listItems[idx] : "");
        }
        case CB_SETITEMDATA: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return CB_ERR;
            hwnd->itemDatas[idx] = (ULONG_PTR)lParam;
            return TRUE;
        }
        case CB_GETITEMDATA: {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hwnd->listCount) return CB_ERR;
            return (LRESULT)hwnd->itemDatas[idx];
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF bd_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
            COLORREF txt_col = is_dark ? RGB(222, 226, 235) : RGB(32, 36, 44);
            COLORREF arrow_col = is_dark ? RGB(160, 168, 182) : RGB(85, 92, 105);

            HBRUSH bgBr = CreateSolidBrush(bg_col);
            FillRect(hdc, &rc, bgBr);
            DeleteObject(bgBr);

            HPEN borderPen = CreatePen(PS_SOLID, 1, bd_col);
            HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
            HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBrush);
            DeleteObject(borderPen);

            int btn_w = 16;
            HPEN sep_pen = CreatePen(PS_SOLID, 1, bd_col);
            oldPen = (HPEN)SelectObject(hdc, sep_pen);
            MoveToEx(hdc, rc.right - btn_w, rc.top + 3, NULL);
            LineTo(hdc, rc.right - btn_w, rc.bottom - 3);
            SelectObject(hdc, oldPen);
            DeleteObject(sep_pen);

            SetTextColor(hdc, txt_col);
            SetBkMode(hdc, TRANSPARENT);
            RECT rcText = rc;
            rcText.left += 6;
            rcText.right -= btn_w + 4;
            const char *cbTxt = (hwnd->selIndex >= 0 && hwnd->selIndex < hwnd->listCount && hwnd->listItems[hwnd->selIndex])
                                ? hwnd->listItems[hwnd->selIndex] : hwnd->windowText;
            HFONT old_f = hwnd->font ? (HFONT)SelectObject(hdc, hwnd->font) : NULL;
            DrawTextA(hdc, cbTxt, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (old_f) SelectObject(hdc, old_f);

            int arrow_cx = rc.right - btn_w / 2;
            int arrow_cy = (rc.bottom + rc.top) / 2;
            POINT pts[3];
            pts[0].x = arrow_cx - 3; pts[0].y = arrow_cy - 2;
            pts[1].x = arrow_cx + 3; pts[1].y = arrow_cy - 2;
            pts[2].x = arrow_cx;     pts[2].y = arrow_cy + 2;

            HBRUSH ar_br = CreateSolidBrush(arrow_col);
            HPEN ar_pen = CreatePen(PS_SOLID, 1, arrow_col);
            oldPen = (HPEN)SelectObject(hdc, ar_pen);
            oldBrush = (HBRUSH)SelectObject(hdc, ar_br);
            Polygon(hdc, pts, 3);
            SelectObject(hdc, oldBrush);
            SelectObject(hdc, oldPen);
            DeleteObject(ar_br);
            DeleteObject(ar_pen);

            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void dock_statusbar_to_parent(HWND hwnd) {
    if (!hwnd || !hwnd->parent) return;
    RECT prc;
    GetClientRect(hwnd->parent, &prc);
    int sh = 24;
    hwnd->x = 0;
    hwnd->y = (prc.bottom > sh) ? (prc.bottom - sh) : 0;
    hwnd->w = prc.right;
    hwnd->h = sh;
}

static LRESULT CALLBACK zp_builtin_statusbar_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            dock_statusbar_to_parent(hwnd);
            return 0;
        case SB_SETPARTS: {
            int count = (int)wParam;
            if (count > 16) count = 16;
            if (count < 0) count = 0;
            hwnd->statusPartCount = count;
            int *edges = (int*)lParam;
            if (edges) {
                for (int i = 0; i < count; ++i) hwnd->statusRightEdges[i] = edges[i];
            }
            return TRUE;
        }
        case SB_SETTEXTA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 16 && lParam) {
                strncpy(hwnd->statusTexts[part], (const char*)lParam, 127);
                hwnd->statusTexts[part][127] = '\0';
            }
            queue_redraw_hwnd(hwnd);
            return TRUE;
        }
        case SB_SETTEXTW: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 16 && lParam) {
                WideCharToMultiByte(CP_UTF8, 0, (LPCWSTR)lParam, -1, hwnd->statusTexts[part], 128, NULL, NULL);
            }
            queue_redraw_hwnd(hwnd);
            return TRUE;
        }
        case SB_GETTEXTA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 16 && lParam) {
                strcpy((char*)lParam, hwnd->statusTexts[part]);
                return (LRESULT)strlen(hwnd->statusTexts[part]);
            }
            return 0;
        }
        case SB_GETTEXTLENGTHA: {
            int part = (int)(wParam & 0xFF);
            if (part >= 0 && part < 16) return (LRESULT)strlen(hwnd->statusTexts[part]);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (!hdc) return 0;
            RECT rc = { 0, 0, hwnd->w, hwnd->h };
            HBRUSH br = CreateSolidBrush(0x00202020);
            FillRect(hdc, &rc, br);
            DeleteObject(br);
            SetTextColor(hdc, 0x00B0B0B0);
            SetBkMode(hdc, TRANSPARENT);
            int cur_x = 8;
            for (int p = 0; p < hwnd->statusPartCount; ++p) {
                RECT rcPart = rc;
                rcPart.left = cur_x;
                rcPart.right = hwnd->statusRightEdges[p] > 0 ? hwnd->statusRightEdges[p] : rc.right;
                DrawTextA(hdc, hwnd->statusTexts[p], -1, &rcPart, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                cur_x = rcPart.right + 8;
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

static void paint_child_tree(HWND parent, HDC hdc) {
    if (!parent || !hdc) return;
    for (int i = 0; i < parent->childCount; ++i) {
        HWND child = parent->children[i];
        if (!child || !child->visible || child->destroyed) continue;
        if (child->w <= 0 || child->h <= 0) continue;

        zp_linux_hdc_push_origin(hdc, child->x, child->y, child->w, child->h);
        if (child->wndProc) {
            child->wndProc(child, WM_ERASEBKGND, (WPARAM)hdc, 0);
            child->wndProc(child, WM_PAINT, 0, 0);
        }
        if (child->childCount > 0) {
            paint_child_tree(child, hdc);
        }
        zp_linux_hdc_pop_origin(hdc);
    }
}

static HWND hit_test_child_tree(HWND parent, int local_x, int local_y, int *out_lx, int *out_ly) {
    if (!parent) return NULL;
    for (int i = parent->childCount - 1; i >= 0; --i) {
        HWND c = parent->children[i];
        if (!c || !c->visible || c->destroyed) continue;
        if (c->w <= 0 || c->h <= 0) continue;
        if (local_x < c->x || local_x >= c->x + c->w ||
            local_y < c->y || local_y >= c->y + c->h) {
            continue;
        }
        int cx = local_x - c->x;
        int cy = local_y - c->y;
        int sub_x = cx, sub_y = cy;
        HWND deep = hit_test_child_tree(c, cx, cy, &sub_x, &sub_y);
        if (deep) {
            if (out_lx) *out_lx = sub_x;
            if (out_ly) *out_ly = sub_y;
            return deep;
        }
        if (c->wndProc == zp_builtin_static_proc && !(c->style & SS_NOTIFY)) {
            continue; /* Static labels pass clicks through like Win32 HTTRANSPARENT */
        }
        if (out_lx) *out_lx = cx;
        if (out_ly) *out_ly = cy;
        return c;
    }
    return NULL;
}

static gboolean on_area_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data) {
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd)) return FALSE;

    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);
    double sc = get_ui_scale();
    int w = (int)lround((double)(alloc.width > 0 ? alloc.width : 1) / sc);
    int h = (int)lround((double)(alloc.height > 0 ? alloc.height : 1) / sc);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (hwnd->clientW != w || hwnd->clientH != h || !hwnd->hdcMem) {
        ensure_hwnd_memdc(hwnd, w, h);
    }
    zp_linux_hdc_set_base_scale(hwnd->hdcMem, sc);

    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    if (hdc) {
        if (hwnd->wndProc) {
            hwnd->wndProc(hwnd, WM_ERASEBKGND, (WPARAM)hdc, 0);
            hwnd->wndProc(hwnd, WM_PAINT, 0, 0);
        }
        paint_child_tree(hwnd, hdc);
        EndPaint(hwnd, &ps);
    }

    cairo_surface_t *surf = zp_linux_get_hdc_surface(hwnd->hdcMem);
    if (surf) {
        cairo_surface_flush(surf);
        cairo_save(cr);
        if (sc > 1.01) cairo_scale(cr, sc, sc);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_surface(cr, surf, 0.0, 0.0);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    return TRUE;
}

static void on_area_size_allocate(GtkWidget *widget, GtkAllocation *alloc, gpointer user_data) {
    (void)widget;
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd) || !alloc) return;
    double sc = get_ui_scale();
    int new_w = (int)lround((double)(alloc->width > 0 ? alloc->width : 1) / sc);
    int new_h = (int)lround((double)(alloc->height > 0 ? alloc->height : 1) / sc);
    if (new_w < 1) new_w = 1;
    if (new_h < 1) new_h = 1;
    BOOL changed = (hwnd->clientW != new_w || hwnd->clientH != new_h);
    ensure_hwnd_memdc(hwnd, new_w, new_h);
    if (hwnd->gtkWin && GTK_IS_WINDOW(hwnd->gtkWin)) {
        int wx = 0, wy = 0, ww = 0, wh = 0;
        gtk_window_get_position(GTK_WINDOW(hwnd->gtkWin), &wx, &wy);
        gtk_window_get_size(GTK_WINDOW(hwnd->gtkWin), &ww, &wh);
        hwnd->x = (int)lround((double)wx / sc);
        hwnd->y = (int)lround((double)wy / sc);
        hwnd->w = (int)lround((double)ww / sc);
        hwnd->h = (int)lround((double)wh / sc);
    }
    if ((changed || !hwnd->initialSizeSent) && hwnd->wndProc) {
        hwnd->initialSizeSent = TRUE;
        WPARAM sizeType = (hwnd->winState == 2) ? SIZE_MAXIMIZED : SIZE_RESTORED;
        hwnd->wndProc(hwnd, WM_SIZE, sizeType, MAKELPARAM(new_w, new_h));
        queue_redraw_hwnd(hwnd);
    }
}

static gboolean on_win_state_event(GtkWidget *widget, GdkEventWindowState *ev, gpointer user_data) {
    (void)widget;
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd) || !ev) return FALSE;
    int prevState = hwnd->winState;
    if (ev->new_window_state & GDK_WINDOW_STATE_ICONIFIED) hwnd->winState = 1;
    else if (ev->new_window_state & GDK_WINDOW_STATE_MAXIMIZED) hwnd->winState = 2;
    else hwnd->winState = 0;
    if (prevState != hwnd->winState && hwnd->wndProc && hwnd->winState != 1) {
        int cw = hwnd->clientW > 0 ? hwnd->clientW : hwnd->w;
        int ch = hwnd->clientH > 0 ? hwnd->clientH : hwnd->h;
        hwnd->wndProc(hwnd, WM_SIZE, (hwnd->winState == 2) ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(cw, ch));
    }
    return FALSE;
}

static gboolean on_win_configure_event(GtkWidget *widget, GdkEventConfigure *ev, gpointer user_data) {
    (void)ev;
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd) || !widget || !GTK_IS_WINDOW(widget)) return FALSE;
    double sc = get_ui_scale();
    int wx = 0, wy = 0, ww = 0, wh = 0;
    gtk_window_get_position(GTK_WINDOW(widget), &wx, &wy);
    gtk_window_get_size(GTK_WINDOW(widget), &ww, &wh);
    int oldX = hwnd->x;
    int oldY = hwnd->y;
    hwnd->x = (int)lround((double)wx / sc);
    hwnd->y = (int)lround((double)wy / sc);
    hwnd->w = (int)lround((double)ww / sc);
    hwnd->h = (int)lround((double)wh / sc);
    hwnd->configuredOnce = TRUE;
    if (hwnd->winState == 0 && hwnd->w > 0 && hwnd->h > 0) {
        hwnd->normalX = hwnd->x;
        hwnd->normalY = hwnd->y;
        hwnd->normalW = hwnd->w;
        hwnd->normalH = hwnd->h;
        hwnd->hasNormalRect = TRUE;
    }
    if ((hwnd->x != oldX || hwnd->y != oldY) && hwnd->wndProc) {
        hwnd->wndProc(hwnd, WM_MOVE, 0, MAKELPARAM(hwnd->x, hwnd->y));
    }
    return FALSE;
}

static gboolean on_win_delete_event(GtkWidget *widget, GdkEvent *ev, gpointer user_data) {
    (void)widget; (void)ev;
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd)) return TRUE;
    if (!hwnd->enabled || g_active_popup_menu_depth > 0) return TRUE;
    if (hwnd->wndProc) {
        hwnd->wndProc(hwnd, WM_CLOSE, 0, 0);
    } else {
        DestroyWindow(hwnd);
    }
    return TRUE; /* WndProc decides whether DestroyWindow runs */
}

/* ComboBox popup callback state */
typedef struct {
    int  selected;
    BOOL done;
} ZP_ComboPopupState;

static void on_combo_item_activate(GtkMenuItem *mi, gpointer user_data) {
    ZP_ComboPopupState *st = (ZP_ComboPopupState*)user_data;
    st->selected = (int)(intptr_t)g_object_get_data(G_OBJECT(mi), "zp-idx");
    st->done = TRUE;
}

static void on_combo_menu_deactivate(GtkMenuShell *ms, gpointer user_data) {
    (void)ms;
    ZP_ComboPopupState *st = (ZP_ComboPopupState*)user_data;
    st->done = TRUE;
}

static void popup_combobox_menu(HWND hwndOwner, HWND child, GdkEvent *triggerEvent) {
    ensure_gtk();
    GtkWidget *menu = gtk_menu_new();
    ZP_ComboPopupState st = { -1, FALSE };
    for (int i = 0; i < child->listCount; ++i) {
        const char *txt = child->listItems[i] ? child->listItems[i] : "";
        GtkWidget *mi = gtk_menu_item_new_with_label(txt);
        g_object_set_data(G_OBJECT(mi), "zp-idx", (gpointer)(intptr_t)i);
        g_signal_connect(mi, "activate", G_CALLBACK(on_combo_item_activate), &st);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
        gtk_widget_show(mi);
    }
    g_signal_connect(menu, "deactivate", G_CALLBACK(on_combo_menu_deactivate), &st);

    if (hwndOwner && hwndOwner->gtkArea && gtk_widget_get_realized(hwndOwner->gtkArea)) {
        GdkWindow *gw = gtk_widget_get_window(hwndOwner->gtkArea);
        int ax = 0, ay = 0;
        get_child_offset_in_top(child, &ax, &ay);
        double sc = get_ui_scale();
        GdkRectangle rect = {
            (int)lround((double)ax * sc),
            (int)lround((double)ay * sc),
            (int)lround((double)(child->w > 1 ? child->w : 100) * sc),
            (int)lround((double)(child->h > 1 ? child->h : 24) * sc)
        };
        gtk_menu_popup_at_rect(GTK_MENU(menu), gw, &rect, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, triggerEvent);
    } else {
        gtk_menu_popup_at_pointer(GTK_MENU(menu), triggerEvent);
    }

    g_active_popup_menu_depth++;
    while (!st.done) {
        if (!gtk_widget_get_visible(menu) && !gtk_widget_get_mapped(menu)) break;
        g_main_context_iteration(NULL, TRUE);
    }
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    gtk_widget_destroy(menu);
    if (hwndOwner && is_valid_hwnd(hwndOwner) && hwndOwner->enabled &&
        hwndOwner->gtkArea && GTK_IS_WIDGET(hwndOwner->gtkArea) && gtk_widget_get_can_focus(hwndOwner->gtkArea)) {
        gtk_widget_grab_focus(hwndOwner->gtkArea);
    }

    if (st.selected >= 0 && st.selected < child->listCount) {
        child->selIndex = st.selected;
        strncpy(child->windowText, child->listItems[st.selected] ? child->listItems[st.selected] : "", sizeof(child->windowText) - 1);
        child->windowText[sizeof(child->windowText) - 1] = '\0';
        HWND notifyTarget = child->parent ? child->parent : hwndOwner;
        SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(child->idCtrl, CBN_SELCHANGE), (LPARAM)child);
        queue_redraw_hwnd(hwndOwner);
    }
}

static gboolean on_win_focus_in(GtkWidget *widget, GdkEventFocus *ev, gpointer user_data) {
    (void)widget; (void)ev;
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd)) return FALSE;
    hwnd->hasReceivedFocus = TRUE;
    SendMessageA(hwnd, WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 0), 0);
    return FALSE;
}

static gboolean on_win_focus_out(GtkWidget *widget, GdkEventFocus *ev, gpointer user_data) {
    (void)widget; (void)ev;
    g_pressed_btn = NULL;
    g_mouse_down[0] = g_mouse_down[1] = g_mouse_down[2] = FALSE;
    g_mod_shift = FALSE;
    g_mod_ctrl = FALSE;
    g_mod_alt = FALSE;
    memset(g_vk_down, 0, sizeof(g_vk_down));
    HWND hwnd = (HWND)user_data;
    if (!hwnd || !is_valid_hwnd(hwnd)) return FALSE;
    BOOL isBorderlessPopup = ((hwnd->style & WS_POPUP) && !(hwnd->style & WS_CAPTION)) ? TRUE : FALSE;
    if (isBorderlessPopup && (GetTickCount() - hwnd->createTick < 250)) {
        return FALSE;
    }
    if (hwnd->hasReceivedFocus) {
        SendMessageA(hwnd, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0);
    }
    return FALSE;
}

static void get_top_client_origin(HWND top, int *ox, int *oy);

static void zp_sync_cursor_pos(HWND hwndOwner, int px, int py, double sc) {
    g_cursor_pos.x = (LONG)px;
    g_cursor_pos.y = (LONG)py;
    int ox = 0, oy = 0;
    get_top_client_origin(hwndOwner, &ox, &oy);
    g_cursor_screen_pos.x = (LONG)lround((double)ox + (double)px * sc);
    g_cursor_screen_pos.y = (LONG)lround((double)oy + (double)py * sc);
}

static gboolean on_area_button_press(GtkWidget *widget, GdkEventButton *ev, gpointer user_data) {
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;
    dismiss_active_borderless_popups(hwndOwner);
    if (!hwndOwner->enabled) return TRUE;
    gtk_widget_grab_focus(widget);

    sync_modifiers_from_gdk(ev->state);
    if (ev->button == 1) g_mouse_down[0] = TRUE;
    if (ev->button == 3) g_mouse_down[1] = TRUE;
    if (ev->button == 2) g_mouse_down[2] = TRUE;

    double sc = get_ui_scale();
    int px = (int)lround(ev->x / sc);
    int py = (int)lround(ev->y / sc);
    zp_sync_cursor_pos(hwndOwner, px, py, sc);

    LPARAM lp = MAKELPARAM(px, py);
    WPARAM wp = mk_flags_from_state(ev->state);
    if (ev->button == 1) wp |= MK_LBUTTON;
    if (ev->button == 3) wp |= MK_RBUTTON;
    if (ev->button == 2) wp |= MK_MBUTTON;

    if (ev->button == 1 && ev->type == GDK_BUTTON_PRESS) {
        if (g_capture_hwnd && get_top_level_hwnd(g_capture_hwnd) == hwndOwner && is_valid_hwnd(g_capture_hwnd)) {
            int ox = 0, oy = 0;
            get_child_offset_in_top(g_capture_hwnd, &ox, &oy);
            SendMessageA(g_capture_hwnd, WM_LBUTTONDOWN, wp, MAKELPARAM(px - ox, py - oy));
            queue_redraw_hwnd(hwndOwner);
            return TRUE;
        }
        int lx = px, ly = py;
        HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
        if (hit) {
            if (!hit->enabled) {
                return TRUE;
            }
            SetFocus(hit);
            if (strcasecmp(hit->className, "Button") == 0) {
                if ((hit->style & 0x0FL) != BS_OWNERDRAW && hit->wndProc && hit->wndProc != zp_builtin_button_proc) {
                    SendMessageA(hit, WM_LBUTTONDOWN, wp, MAKELPARAM(lx, ly));
                } else {
                    g_pressed_btn = hit;
                }
            } else if (strcasecmp(hit->className, "ListBox") == 0) {
                int itemH = 20, maxVis = 1, maxTop = 0;
                BOOL hasScroll = FALSE;
                zp_lb_metrics(hit, &itemH, &maxVis, &maxTop, &hasScroll);
                if (hasScroll && lx >= hit->w - 14) {
                    int tx = 0, ty = 0, th = 0, thumbY = 0, thumbH = 0;
                    zp_lb_thumb_rect(hit, maxVis, maxTop, &tx, &ty, &th, &thumbY, &thumbH);
                    if (ly < thumbY || ly > thumbY + thumbH) {
                        int span = th - thumbH;
                        float pct = (span > 0) ? ((float)(ly - ty - thumbH / 2) / (float)span) : 0.0f;
                        if (pct < 0.0f) pct = 0.0f;
                        if (pct > 1.0f) pct = 1.0f;
                        hit->topIndex = (int)lround((double)pct * (double)maxTop);
                        if (hit->topIndex < 0) hit->topIndex = 0;
                        if (hit->topIndex > maxTop) hit->topIndex = maxTop;
                    }
                    hit->lbScrollDragging = TRUE;
                    hit->lbScrollDragStartY = ly;
                    hit->lbScrollDragStartTop = hit->topIndex;
                    SetCapture(hit);
                } else {
                    int clickedIdx = hit->topIndex + (ly - 2) / itemH;
                    if (ly >= 2 && ly < 2 + maxVis * itemH && clickedIdx >= 0 && clickedIdx < hit->listCount) {
                        hit->selIndex = clickedIdx;
                        HWND notifyTarget = hit->parent ? hit->parent : hwndOwner;
                        SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(hit->idCtrl, LBN_SELCHANGE), (LPARAM)hit);
                    }
                    if (hit->wndProc && hit->wndProc != zp_builtin_listbox_proc) {
                        SendMessageA(hit, WM_LBUTTONDOWN, wp, MAKELPARAM(lx, ly));
                    }
                }
            } else if (strcasecmp(hit->className, "ComboBox") == 0) {
                popup_combobox_menu(hwndOwner, hit, (GdkEvent*)ev);
            } else if (hit->wndProc) {
                SendMessageA(hit, WM_LBUTTONDOWN, wp, MAKELPARAM(lx, ly));
            }
            queue_redraw_hwnd(hwndOwner);
            return TRUE;
        }
        SetFocus(hwndOwner);
        SendMessageA(hwndOwner, WM_LBUTTONDOWN, wp, lp);
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }

    if (ev->button == 1 && ev->type == GDK_2BUTTON_PRESS) {
        int lx = px, ly = py;
        HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
        if (hit && hit->enabled) {
            if (strcasecmp(hit->className, "ListBox") == 0) {
                int itemH = 20, maxVis = 1;
                BOOL hasScroll = FALSE;
                zp_lb_metrics(hit, &itemH, &maxVis, NULL, &hasScroll);
                if (!(hasScroll && lx >= hit->w - 14) && ly >= 2 && ly < 2 + maxVis * itemH) {
                    int clickedIdx = hit->topIndex + (ly - 2) / itemH;
                    if (clickedIdx >= 0 && clickedIdx < hit->listCount) {
                        hit->selIndex = clickedIdx;
                        HWND notifyTarget = hit->parent ? hit->parent : hwndOwner;
                        SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(hit->idCtrl, 2 /* LBN_DBLCLK */), (LPARAM)hit);
                    }
                }
            } else {
                SendMessageA(hit, WM_LBUTTONDBLCLK, wp, MAKELPARAM(lx, ly));
            }
        } else {
            SendMessageA(hwndOwner, WM_LBUTTONDBLCLK, wp, lp);
        }
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }
    if (ev->button == 3 && ev->type == GDK_BUTTON_PRESS) {
        int lx = px, ly = py;
        HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
        HWND tgt = (hit && hit->enabled) ? hit : hwndOwner;
        LPARAM tlp = (tgt != hwndOwner) ? MAKELPARAM(lx, ly) : lp;
        SendMessageA(tgt, WM_RBUTTONDOWN, wp, tlp);
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }
    if (ev->button == 2 && ev->type == GDK_BUTTON_PRESS) {
        SendMessageA(hwndOwner, WM_MBUTTONDOWN, wp, lp);
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_area_button_release(GtkWidget *widget, GdkEventButton *ev, gpointer user_data) {
    (void)widget;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;

    sync_modifiers_from_gdk(ev->state);
    if (ev->button == 1) g_mouse_down[0] = FALSE;
    if (ev->button == 3) g_mouse_down[1] = FALSE;
    if (ev->button == 2) g_mouse_down[2] = FALSE;

    double sc = get_ui_scale();
    int px = (int)lround(ev->x / sc);
    int py = (int)lround(ev->y / sc);
    zp_sync_cursor_pos(hwndOwner, px, py, sc);

    LPARAM lp = MAKELPARAM(px, py);
    WPARAM wp = mk_flags_from_state(ev->state);
    if (ev->button == 1) wp &= ~(WPARAM)MK_LBUTTON;
    if (ev->button == 3) wp &= ~(WPARAM)MK_RBUTTON;
    if (ev->button == 2) wp &= ~(WPARAM)MK_MBUTTON;

    if (ev->button == 1 && g_capture_hwnd && is_valid_hwnd(g_capture_hwnd) && g_capture_hwnd->lbScrollDragging) {
        g_capture_hwnd->lbScrollDragging = FALSE;
        ReleaseCapture();
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }

    if (ev->button == 1 && g_pressed_btn) {
        HWND btn = g_pressed_btn;
        g_pressed_btn = NULL;
        if (is_valid_hwnd(btn) && btn->visible && btn->enabled &&
            get_top_level_hwnd(btn) == hwndOwner) {
            int ax = 0, ay = 0;
            get_child_offset_in_top(btn, &ax, &ay);
            if (px >= ax && px < ax + btn->w && py >= ay && py < ay + btn->h) {
                DWORD btnType = (btn->style & 0x0FL);
                if (btnType != BS_OWNERDRAW && (btnType == BS_AUTOCHECKBOX || btnType == BS_CHECKBOX)) {
                    if (btn->userData) {
                        bool *pVal = (bool*)btn->userData;
                        *pVal = !(*pVal);
                    }
                    btn->checkState = !btn->checkState;
                }
                HWND notifyTarget = btn->parent ? btn->parent : hwndOwner;
                SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(btn->idCtrl, BN_CLICKED), (LPARAM)btn);
            }
        }
        queue_redraw_hwnd(hwndOwner);
        return TRUE;
    }

    HWND target = hwndOwner;
    if (g_capture_hwnd && get_top_level_hwnd(g_capture_hwnd) == hwndOwner && is_valid_hwnd(g_capture_hwnd)) {
        int ox = 0, oy = 0;
        get_child_offset_in_top(g_capture_hwnd, &ox, &oy);
        target = g_capture_hwnd;
        lp = MAKELPARAM(px - ox, py - oy);
    } else {
        int lx = px, ly = py;
        HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
        if (hit && hit->wndProc) {
            target = hit;
            lp = MAKELPARAM(lx, ly);
        }
    }

    if (ev->button == 1)      SendMessageA(target, WM_LBUTTONUP, wp, lp);
    else if (ev->button == 3) SendMessageA(target, WM_RBUTTONUP, wp, lp);
    else if (ev->button == 2) SendMessageA(target, WM_MBUTTONUP, wp, lp);

    queue_redraw_hwnd(hwndOwner);
    return TRUE;
}

static gboolean on_area_motion(GtkWidget *widget, GdkEventMotion *ev, gpointer user_data) {
    (void)widget;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;

    sync_modifiers_from_gdk(ev->state);
    double sc = get_ui_scale();
    int px = (int)lround(ev->x / sc);
    int py = (int)lround(ev->y / sc);
    zp_sync_cursor_pos(hwndOwner, px, py, sc);
    WPARAM wp = mk_flags_from_state(ev->state);

    HWND target = hwndOwner;
    LPARAM lp = MAKELPARAM(px, py);
    BOOL hoverChanged = FALSE;

    if (g_capture_hwnd && get_top_level_hwnd(g_capture_hwnd) == hwndOwner && is_valid_hwnd(g_capture_hwnd)) {
        int ox = 0, oy = 0;
        get_child_offset_in_top(g_capture_hwnd, &ox, &oy);
        int capLx = px - ox;
        int capLy = py - oy;
        if (g_capture_hwnd->lbScrollDragging) {
            int maxVis = 1, maxTop = 0, th = 0, thumbH = 0;
            zp_lb_metrics(g_capture_hwnd, NULL, &maxVis, &maxTop, NULL);
            zp_lb_thumb_rect(g_capture_hwnd, maxVis, maxTop, NULL, NULL, &th, NULL, &thumbH);
            int span = th - thumbH;
            int newTop = g_capture_hwnd->lbScrollDragStartTop;
            if (span > 0 && maxTop > 0) {
                int dy = capLy - g_capture_hwnd->lbScrollDragStartY;
                newTop = g_capture_hwnd->lbScrollDragStartTop + (int)lround((double)dy * (double)maxTop / (double)span);
            }
            if (newTop < 0) newTop = 0;
            if (newTop > maxTop) newTop = maxTop;
            if (g_capture_hwnd->topIndex != newTop) {
                g_capture_hwnd->topIndex = newTop;
            }
            queue_redraw_hwnd(hwndOwner);
            return TRUE;
        }
        target = g_capture_hwnd;
        lp = MAKELPARAM(capLx, capLy);
    } else {
        int lx = px, ly = py;
        HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
        if (hit != g_hover_child) {
            if (g_hover_child && is_valid_hwnd(g_hover_child)) {
                if (strcasecmp(g_hover_child->className, "ListBox") == 0) {
                    g_hover_child->hoverIndex = -1;
                }
                if (g_track_hover_hwnd == g_hover_child) {
                    g_track_hover_hwnd = NULL;
                    SendMessageA(g_hover_child, WM_MOUSELEAVE, 0, 0);
                }
            }
            g_hover_child = hit;
            hoverChanged = TRUE;
        }
        if (hit) {
            if (strcasecmp(hit->className, "ListBox") == 0) {
                int itemH = 20, maxVis = 1;
                BOOL hasScroll = FALSE;
                zp_lb_metrics(hit, &itemH, &maxVis, NULL, &hasScroll);
                int nh = -1;
                if (!(hasScroll && lx >= hit->w - 14) && ly >= 2 && ly < 2 + maxVis * itemH) {
                    int idx = hit->topIndex + (ly - 2) / itemH;
                    if (idx >= 0 && idx < hit->listCount) nh = idx;
                }
                if (hit->hoverIndex != nh) {
                    hit->hoverIndex = nh;
                    hoverChanged = TRUE;
                }
            }
            target = hit;
            lp = MAKELPARAM(lx, ly);
        }
    }

    SendMessageA(target, WM_MOUSEMOVE, wp, lp);
    LRESULT r1 = 0, r2 = 0;
    if (target != hwndOwner && target->wndProc) {
        r1 = SendMessageA(target, WM_SETCURSOR, (WPARAM)target, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    }
    if (!r1 && hwndOwner->wndProc) {
        r2 = SendMessageA(hwndOwner, WM_SETCURSOR, (WPARAM)target, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    }
    if (!r1 && !r2) {
        if (target && target->enabled && strcasecmp(target->className, "Edit") == 0) {
            SetCursor(LoadCursor(NULL, IDC_IBEAM));
        } else {
            SetCursor(LoadCursor(NULL, IDC_ARROW));
        }
    }
    if (hoverChanged) {
        queue_redraw_hwnd(hwndOwner);
    }
    return TRUE;
}

static gboolean on_area_leave(GtkWidget *widget, GdkEventCrossing *ev, gpointer user_data) {
    (void)widget; (void)ev;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner)) return FALSE;
    if (g_hover_child && get_top_level_hwnd(g_hover_child) == hwndOwner && is_valid_hwnd(g_hover_child)) {
        if (strcasecmp(g_hover_child->className, "ListBox") == 0) {
            g_hover_child->hoverIndex = -1;
        }
        if (g_track_hover_hwnd == g_hover_child) {
            g_track_hover_hwnd = NULL;
            SendMessageA(g_hover_child, WM_MOUSELEAVE, 0, 0);
        }
        g_hover_child = NULL;
    }
    if (g_track_hover_hwnd == hwndOwner) {
        g_track_hover_hwnd = NULL;
        SendMessageA(hwndOwner, WM_MOUSELEAVE, 0, 0);
    }
    queue_redraw_hwnd(hwndOwner);
    return FALSE;
}

static gboolean on_area_scroll(GtkWidget *widget, GdkEventScroll *ev, gpointer user_data) {
    (void)widget;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;

    sync_modifiers_from_gdk(ev->state);
    double sc = get_ui_scale();
    int px = (int)lround(ev->x / sc);
    int py = (int)lround(ev->y / sc);
    zp_sync_cursor_pos(hwndOwner, px, py, sc);

    static guint32 s_last_smooth_time = 0;
    static double s_smooth_accum_y = 0.0;
    int delta = 0;
    if (ev->direction == GDK_SCROLL_SMOOTH) {
        if ((ev->time - s_last_smooth_time > 300) ||
            (s_smooth_accum_y > 0.0 && ev->delta_y < 0.0) ||
            (s_smooth_accum_y < 0.0 && ev->delta_y > 0.0)) {
            s_smooth_accum_y = 0.0;
        }
        s_last_smooth_time = ev->time;
        s_smooth_accum_y += ev->delta_y;
        if (fabs(s_smooth_accum_y) >= 1.0) {
            int steps = (int)trunc(s_smooth_accum_y);
            s_smooth_accum_y -= (double)steps;
            delta = -steps * 120;
        }
        if (delta == 0) return TRUE;
    } else if (ev->direction == GDK_SCROLL_UP || ev->direction == GDK_SCROLL_DOWN) {
        if (ev->time == s_last_smooth_time) return TRUE;
        delta = (ev->direction == GDK_SCROLL_UP) ? 120 : -120;
    } else {
        return FALSE;
    }

    WPARAM wp = MAKEWPARAM((WORD)mk_flags_from_state(ev->state), (WORD)(short)delta);
    POINT ptScr = { px, py };
    ClientToScreen(hwndOwner, &ptScr);
    LPARAM lpWheel = MAKELPARAM(ptScr.x, ptScr.y);

    int lx = px, ly = py;
    HWND hit = hit_test_child_tree(hwndOwner, px, py, &lx, &ly);
    while (hit && hit != hwndOwner) {
        if (hit->enabled && hit->wndProc &&
            hit->wndProc != zp_builtin_button_proc &&
            hit->wndProc != zp_builtin_static_proc &&
            hit->wndProc != zp_builtin_edit_proc &&
            hit->wndProc != zp_builtin_combobox_proc) {
            hit->wndProc(hit, WM_MOUSEWHEEL, wp, lpWheel);
            queue_redraw_hwnd(hwndOwner);
            return TRUE;
        }
        hit = hit->parent;
    }

    SendMessageA(hwndOwner, WM_MOUSEWHEEL, wp, lpWheel);
    return TRUE;
}

static void edit_insert_str(HWND hwndOwner, HWND ed, const char *str) {
    if (!ed || !str || !str[0]) return;
    if (!ed->enabled || (ed->style & ES_READONLY)) return;
    for (size_t i = 0; str[i]; ++i) {
        unsigned char c = (unsigned char)str[i];
        if (c < 32) continue;
        if ((ed->style & ES_NUMBER) && (c < '0' || c > '9')) continue;
        size_t curLen = strlen(ed->windowText);
        if (ed->editLimit > 0 && (int)curLen >= ed->editLimit) break;
        if (curLen + 1 >= sizeof(ed->windowText)) break;
        ed->windowText[curLen] = (char)c;
        ed->windowText[curLen + 1] = '\0';
        if (ed->wndProc) {
            ed->wndProc(ed, WM_CHAR, (WPARAM)c, 0);
        }
    }
    HWND notifyTarget = ed->parent ? ed->parent : hwndOwner;
    if (notifyTarget) {
        SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(ed->idCtrl, EN_CHANGE), (LPARAM)ed);
    }
}

static gboolean on_win_key_press(GtkWidget *widget, GdkEventKey *ev, gpointer user_data) {
    (void)widget;
    if (g_active_popup_menu_depth > 0) return FALSE;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;
    if (!hwndOwner->enabled) return TRUE;

    /* Deduplicate when connected on both area and win (different GdkWindow, identical event timestamp+hwcode) */
    static guint32    s_last_ev_time = 0;
    static guint16    s_last_ev_hwcode = 0;
    static HWND       s_last_ev_hwnd = NULL;
    static GdkWindow *s_last_ev_gdkw = NULL;
    if (ev->time == s_last_ev_time && ev->hardware_keycode == s_last_ev_hwcode &&
        hwndOwner == s_last_ev_hwnd && ev->window != s_last_ev_gdkw) {
        return TRUE;
    }
    s_last_ev_time = ev->time;
    s_last_ev_hwcode = ev->hardware_keycode;
    s_last_ev_hwnd = hwndOwner;
    s_last_ev_gdkw = ev->window;

    sync_modifiers_from_gdk(ev->state);
    int vk = vk_from_gdk_keyval(ev->keyval);
    if (vk == 0) {
        GdkDisplay *dpy = gdk_display_get_default();
        if (dpy) {
            GdkKeymap *km = gdk_keymap_get_for_display(dpy);
            guint base_kv = 0;
            if (km && gdk_keymap_translate_keyboard_state(km, ev->hardware_keycode, (GdkModifierType)0, 0, &base_kv, NULL, NULL, NULL)) {
                vk = vk_from_gdk_keyval(base_kv);
            }
        }
    }
    if (vk > 0 && vk < 256) g_vk_down[vk] = 1;
    if (vk == VK_SHIFT)   g_mod_shift = TRUE;
    if (vk == VK_CONTROL) g_mod_ctrl = TRUE;
    if (vk == VK_MENU)    g_mod_alt = TRUE;

    BOOL hasModifier = g_mod_ctrl || g_mod_alt;
    BOOL isFnKey = (vk >= VK_F1 && vk <= VK_F12);

    if (!isFnKey && g_focus_hwnd && is_valid_hwnd(g_focus_hwnd) &&
        g_focus_hwnd->visible && g_focus_hwnd->enabled &&
        is_descendant_or_self(g_focus_hwnd, hwndOwner) &&
        strcasecmp(g_focus_hwnd->className, "ListBox") == 0) {
        HWND lb = g_focus_hwnd;
        HWND notifyTarget = lb->parent ? lb->parent : hwndOwner;
        if (lb->listCount > 0 && !hasModifier) {
            int maxVis = 1;
            zp_lb_metrics(lb, NULL, &maxVis, NULL, NULL);
            int cur = lb->selIndex;
            int nextSel = cur;
            if (vk == VK_UP)        nextSel = (cur > 0) ? cur - 1 : 0;
            else if (vk == VK_DOWN)  nextSel = (cur < lb->listCount - 1) ? cur + 1 : lb->listCount - 1;
            else if (vk == VK_PRIOR) nextSel = (cur >= 0 ? cur : 0) - maxVis;
            else if (vk == VK_NEXT)  nextSel = (cur >= 0 ? cur : 0) + maxVis;
            else if (vk == VK_HOME)  nextSel = 0;
            else if (vk == VK_END)   nextSel = lb->listCount - 1;
            if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_END) {
                if (nextSel < 0) nextSel = 0;
                if (nextSel >= lb->listCount) nextSel = lb->listCount - 1;
                SendMessageA(lb, LB_SETCURSEL, (WPARAM)nextSel, 0);
                SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(lb->idCtrl, LBN_SELCHANGE), (LPARAM)lb);
                queue_redraw_hwnd(hwndOwner);
                return TRUE;
            }
            if (vk == VK_RETURN && cur >= 0 && cur < lb->listCount) {
                SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(lb->idCtrl, 2 /* LBN_DBLCLK */), (LPARAM)lb);
                queue_redraw_hwnd(hwndOwner);
                return TRUE;
            }
        }
    }

    /* Live typing, backspace & Ctrl+V/A/C for focused visible Edit child controls (nested at any depth) */
    if (!isFnKey && g_focus_hwnd && is_valid_hwnd(g_focus_hwnd) &&
        g_focus_hwnd->visible && g_focus_hwnd->enabled &&
        is_descendant_or_self(g_focus_hwnd, hwndOwner) &&
        strcasecmp(g_focus_hwnd->className, "Edit") == 0) {
        HWND ed = g_focus_hwnd;
        HWND notifyTarget = ed->parent ? ed->parent : hwndOwner;
        if (g_mod_ctrl && !g_mod_alt && !g_mod_shift && (vk == 'V' || vk == 'v')) {
            GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
            if (cb) {
                gchar *txt = gtk_clipboard_wait_for_text(cb);
                if (txt) {
                    edit_insert_str(hwndOwner, ed, txt);
                    g_free(txt);
                    queue_redraw_hwnd(hwndOwner);
                }
            }
            return TRUE;
        }
        if (g_mod_ctrl && !g_mod_alt && !g_mod_shift && (vk == 'C' || vk == 'c')) {
            GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
            if (cb) gtk_clipboard_set_text(cb, ed->windowText, -1);
            return TRUE;
        }
        if (g_mod_ctrl && !g_mod_alt && !g_mod_shift && (vk == 'A' || vk == 'a')) {
            ed->editSelStart = 0;
            ed->editSelEnd = (int)strlen(ed->windowText);
            return TRUE;
        }
        if (!hasModifier && (vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_TAB)) {
            if (ed->wndProc && ed->wndProc != zp_builtin_edit_proc) {
                ed->wndProc(ed, WM_KEYDOWN, (WPARAM)vk, 0);
                queue_redraw_hwnd(hwndOwner);
                if (vk != VK_ESCAPE) return TRUE;
            }
        }
        if (!hasModifier && vk != VK_RETURN && vk != VK_ESCAPE && vk != VK_TAB) {
            if (ed->enabled && !(ed->style & ES_READONLY)) {
                if (vk == VK_BACK) {
                    size_t len = strlen(ed->windowText);
                    if (len > 0) {
                        while (len > 0 && ((unsigned char)ed->windowText[len - 1] & 0xC0) == 0x80) len--;
                        if (len > 0) len--;
                        ed->windowText[len] = '\0';
                        if (ed->wndProc) ed->wndProc(ed, WM_CHAR, (WPARAM)'\b', 0);
                        SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(ed->idCtrl, EN_CHANGE), (LPARAM)ed);
                    }
                    queue_redraw_hwnd(hwndOwner);
                    return TRUE;
                }
                guint32 uc = gdk_keyval_to_unicode(ev->keyval);
                if (uc >= 32 && uc < 127) {
                    char tmp[2] = { (char)uc, '\0' };
                    edit_insert_str(hwndOwner, ed, tmp);
                    queue_redraw_hwnd(hwndOwner);
                    return TRUE;
                }
            }
        }
    }

    if (vk != 0) {
        MSG m;
        memset(&m, 0, sizeof(m));
        m.hwnd = hwndOwner;
        m.message = WM_KEYDOWN;
        m.wParam = (WPARAM)vk;
        m.lParam = 0;
        m.time = ev->time;
        uint8_t mflags = 0x01u;
        if (g_mod_ctrl)  mflags |= 0x02u;
        if (g_mod_shift) mflags |= 0x04u;
        if (g_mod_alt)   mflags |= 0x08u;
        push_msg_ex(&m, mflags);
    }

    if (!hasModifier) {
        guint32 uc = gdk_keyval_to_unicode(ev->keyval);
        if (uc >= 32 && uc < 0x110000) {
            SendMessageA(hwndOwner, WM_CHAR, (WPARAM)uc, 0);
        } else if (vk == VK_RETURN) {
            SendMessageA(hwndOwner, WM_CHAR, (WPARAM)'\r', 0);
        } else if (vk == VK_BACK) {
            SendMessageA(hwndOwner, WM_CHAR, (WPARAM)'\b', 0);
        } else if (vk == VK_ESCAPE) {
            SendMessageA(hwndOwner, WM_CHAR, (WPARAM)27, 0);
        }
    }

    queue_redraw_hwnd(hwndOwner);
    return TRUE;
}

static gboolean on_win_key_release(GtkWidget *widget, GdkEventKey *ev, gpointer user_data) {
    (void)widget;
    HWND hwndOwner = (HWND)user_data;
    if (!hwndOwner || !is_valid_hwnd(hwndOwner) || !ev) return FALSE;

    sync_modifiers_from_gdk(ev->state);
    int vk = vk_from_gdk_keyval(ev->keyval);
    if (vk > 0 && vk < 256) g_vk_down[vk] = 0;
    if (vk == VK_SHIFT)   g_mod_shift = FALSE;
    if (vk == VK_CONTROL) g_mod_ctrl = FALSE;
    if (vk == VK_MENU)    g_mod_alt = FALSE;

    if (vk != 0) {
        SendMessageA(hwndOwner, WM_KEYUP, (WPARAM)vk, 0);
    }
    return FALSE;
}

/* =========================================================================
 * 4. Window Creation, Destruction & Properties
 * ========================================================================= */
ATOM RegisterClassExA(const WNDCLASSEXA *lpwcx) {
    if (!lpwcx || !lpwcx->lpszClassName) return 0;
    for (int i = 0; i < g_class_count; ++i) {
        if (strcasecmp(g_class_table[i].className, lpwcx->lpszClassName) == 0) {
            g_class_table[i].lpfnWndProc = lpwcx->lpfnWndProc;
            g_class_table[i].hIcon = lpwcx->hIcon;
            g_class_table[i].hIconSm = lpwcx->hIconSm;
            return (ATOM)(i + 1);
        }
    }
    if (g_class_count < ZP_MAX_CLASSES) {
        int idx = g_class_count++;
        strncpy(g_class_table[idx].className, lpwcx->lpszClassName, 63);
        g_class_table[idx].className[63] = '\0';
        g_class_table[idx].lpfnWndProc = lpwcx->lpfnWndProc;
        g_class_table[idx].hIcon = lpwcx->hIcon;
        g_class_table[idx].hIconSm = lpwcx->hIconSm;
        return (ATOM)(idx + 1);
    }
    return 0;
}

ATOM RegisterClassA(const WNDCLASSA *wc) {
    if (!wc || !wc->lpszClassName) return 0;
    WNDCLASSEXA ex;
    memset(&ex, 0, sizeof(ex));
    ex.cbSize = sizeof(ex);
    ex.style = wc->style;
    ex.lpfnWndProc = wc->lpfnWndProc;
    ex.hInstance = wc->hInstance;
    ex.hIcon = wc->hIcon;
    ex.hCursor = wc->hCursor;
    ex.hbrBackground = wc->hbrBackground;
    ex.lpszMenuName = wc->lpszMenuName;
    ex.lpszClassName = wc->lpszClassName;
    return RegisterClassExA(&ex);
}

HWND CreateWindowExA(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName,
                     DWORD dwStyle, int X, int Y, int nWidth, int nHeight,
                     HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam) {
    ensure_gtk();

    HWND hwnd = (HWND)calloc(1, sizeof(struct ZP_HWND__));
    if (!hwnd) return NULL;

    strncpy(hwnd->className, lpClassName ? lpClassName : "", sizeof(hwnd->className) - 1);
    strncpy(hwnd->windowText, lpWindowName ? lpWindowName : "", sizeof(hwnd->windowText) - 1);
    hwnd->exStyle = dwExStyle;
    hwnd->style = dwStyle;
    BOOL isChild = (hWndParent && (dwStyle & WS_CHILD)) ? TRUE : FALSE;
    if (isChild) {
        hwnd->x = (X == (int)CW_USEDEFAULT) ? 0 : X;
        hwnd->y = (Y == (int)CW_USEDEFAULT) ? 0 : Y;
        hwnd->w = (nWidth == (int)CW_USEDEFAULT || nWidth < 0) ? 0 : nWidth;
        hwnd->h = (nHeight == (int)CW_USEDEFAULT || nHeight < 0) ? 0 : nHeight;
        if (strcasecmp(hwnd->className, "ComboBox") == 0 && hwnd->h > 32) {
            hwnd->comboDropH = hwnd->h;
            hwnd->h = 24;
        }
    } else {
        hwnd->x = (X == (int)CW_USEDEFAULT) ? 100 : X;
        hwnd->y = (Y == (int)CW_USEDEFAULT) ? 100 : Y;
        hwnd->w = (nWidth == (int)CW_USEDEFAULT || nWidth <= 0) ? 980 : nWidth;
        hwnd->h = (nHeight == (int)CW_USEDEFAULT || nHeight <= 0) ? 720 : nHeight;
    }
    hwnd->parent = hWndParent;
    hwnd->hMenu = hMenu;
    hwnd->idCtrl = (int)(intptr_t)hMenu;
    hwnd->visible = (dwStyle & WS_VISIBLE) ? TRUE : FALSE;
    hwnd->enabled = (dwStyle & WS_DISABLED) ? FALSE : TRUE;
    hwnd->selIndex = -1;
    hwnd->hoverIndex = -1;
    hwnd->listItemH = 20;

    HICON classIcon = NULL;
    for (int i = 0; i < g_class_count; ++i) {
        if (strcasecmp(g_class_table[i].className, hwnd->className) == 0) {
            hwnd->wndProc = g_class_table[i].lpfnWndProc;
            classIcon = g_class_table[i].hIcon ? g_class_table[i].hIcon : g_class_table[i].hIconSm;
            break;
        }
    }
    if (!hwnd->wndProc) {
        if (strcasecmp(hwnd->className, "Button") == 0)            hwnd->wndProc = zp_builtin_button_proc;
        else if (strcasecmp(hwnd->className, "Static") == 0)       hwnd->wndProc = zp_builtin_static_proc;
        else if (strcasecmp(hwnd->className, "Edit") == 0)         hwnd->wndProc = zp_builtin_edit_proc;
        else if (strcasecmp(hwnd->className, "ListBox") == 0)      hwnd->wndProc = zp_builtin_listbox_proc;
        else if (strcasecmp(hwnd->className, "ComboBox") == 0)     hwnd->wndProc = zp_builtin_combobox_proc;
        else if (strcasecmp(hwnd->className, STATUSCLASSNAME) == 0) hwnd->wndProc = zp_builtin_statusbar_proc;
    }

    CREATESTRUCTA cs;
    memset(&cs, 0, sizeof(cs));
    cs.lpCreateParams = lpParam;
    cs.hInstance = hInstance;
    cs.hMenu = hMenu;
    cs.hwndParent = hWndParent;
    cs.cy = hwnd->h;
    cs.cx = hwnd->w;
    cs.y = hwnd->y;
    cs.x = hwnd->x;
    cs.style = (LONG)dwStyle;
    cs.lpszName = lpWindowName;
    cs.lpszClass = lpClassName;
    cs.dwExStyle = dwExStyle;

    register_hwnd(hwnd);

    if (strcasecmp(hwnd->className, "tooltips_class32") == 0) {
        hwnd->visible = FALSE;
        return hwnd;
    }

    if (isChild) {
        if (strcasecmp(hwnd->className, STATUSCLASSNAME) == 0 && hwnd->w == 0 && hwnd->h == 0) {
            dock_statusbar_to_parent(hwnd);
        }
        if (hWndParent->childCount >= hWndParent->childCap) {
            int newCap = hWndParent->childCap == 0 ? 8 : hWndParent->childCap * 2;
            hWndParent->children = (HWND*)realloc(hWndParent->children, (size_t)newCap * sizeof(HWND));
            hWndParent->childCap = newCap;
        }
        hWndParent->children[hWndParent->childCount++] = hwnd;
        if (strcasecmp(hwnd->className, "ListBox") == 0 && (dwStyle & LBS_OWNERDRAWFIXED) && hWndParent->wndProc) {
            MEASUREITEMSTRUCT mis;
            memset(&mis, 0, sizeof(mis));
            mis.CtlType = ODT_LISTBOX;
            mis.CtlID = (UINT)hwnd->idCtrl;
            mis.itemHeight = (UINT)hwnd->listItemH;
            SendMessageA(hWndParent, WM_MEASUREITEM, (WPARAM)hwnd->idCtrl, (LPARAM)&mis);
            if (mis.itemHeight > 0) hwnd->listItemH = (int)mis.itemHeight;
        }
        if (hwnd->wndProc) {
            hwnd->wndProc(hwnd, WM_CREATE, 0, (LPARAM)&cs);
        }
        queue_redraw_hwnd(hWndParent);
        return hwnd;
    }

    /* Top-Level GTK Window */
    hwnd->isTopLevel = TRUE;
    hwnd->createTick = GetTickCount();
    GtkSettings *gtkSettings = gtk_settings_get_default();
    if (gtkSettings) {
        g_object_set(gtkSettings, "gtk-application-prefer-dark-theme",
                     (g_current_theme == THEME_DARK) ? TRUE : FALSE, NULL);
    }
    double sc = get_ui_scale();
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), hwnd->windowText);
    gtk_window_set_default_size(GTK_WINDOW(win),
                                (int)lround((double)hwnd->w * sc),
                                (int)lround((double)hwnd->h * sc));
    BOOL isBorderlessPopup = ((dwStyle & WS_POPUP) && !(dwStyle & WS_CAPTION)) ? TRUE : FALSE;
    BOOL isNoActivateTool  = ((dwExStyle & (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) != 0) ? TRUE : FALSE;
    if (isBorderlessPopup) {
        gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
        gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
        gtk_window_set_accept_focus(GTK_WINDOW(win), isNoActivateTool ? FALSE : TRUE);
    }
    if (X != (int)CW_USEDEFAULT && Y != (int)CW_USEDEFAULT) {
        gtk_window_move(GTK_WINDOW(win), (int)lround((double)hwnd->x * sc), (int)lround((double)hwnd->y * sc));
    }
    if (hWndParent) {
        HWND topParent = is_valid_hwnd(hWndParent) ? get_top_level_hwnd(hWndParent) : NULL;
        if (!topParent && g_main_hwnd && is_valid_hwnd(g_main_hwnd)) {
            topParent = g_main_hwnd;
        }
        if (topParent && is_valid_hwnd(topParent) && topParent->gtkWin && GTK_IS_WINDOW(topParent->gtkWin)) {
            gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(topParent->gtkWin));
            if (X == (int)CW_USEDEFAULT || Y == (int)CW_USEDEFAULT) {
                gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER_ON_PARENT);
            }
            gtk_window_set_type_hint(GTK_WINDOW(win),
                isNoActivateTool ? GDK_WINDOW_TYPE_HINT_UTILITY : GDK_WINDOW_TYPE_HINT_DIALOG);
            gtk_window_set_skip_taskbar_hint(GTK_WINDOW(win), TRUE);
        }
    }
    BOOL resizable = (dwStyle & WS_THICKFRAME) || !(dwStyle & WS_DLGFRAME);
    if ((dwExStyle & WS_EX_DLGMODALFRAME) && !(dwStyle & WS_THICKFRAME)) resizable = FALSE;
    if (isBorderlessPopup) resizable = FALSE;
    if (strcasecmp(hwnd->className, "ZuPatherMainWindow") == 0) resizable = TRUE;
    gtk_window_set_resizable(GTK_WINDOW(win), resizable);

    if (classIcon) {
        SendMessageA(hwnd, WM_SETICON, ICON_BIG, (LPARAM)classIcon);
    }

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_hexpand(area, TRUE);
    gtk_widget_set_vexpand(area, TRUE);
    if (!resizable) {
        int reqW = (int)lround((double)hwnd->w * sc);
        int reqH = (int)lround((double)hwnd->h * sc);
        gtk_widget_set_size_request(area, reqW > 1 ? reqW : 1, reqH > 1 ? reqH : 1);
    }
    gtk_widget_set_can_focus(area, TRUE);
    gtk_widget_add_events(win, GDK_FOCUS_CHANGE_MASK | GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK);
    gtk_widget_add_events(area,
        GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
        GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK |
        GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK |
        GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK | GDK_STRUCTURE_MASK);
    gtk_box_pack_end(GTK_BOX(vbox), area, TRUE, TRUE, 0);

    hwnd->gtkWin  = win;
    hwnd->gtkVBox = vbox;
    hwnd->gtkArea = area;
    if (!g_main_hwnd) g_main_hwnd = hwnd;

    g_signal_connect(area, "draw", G_CALLBACK(on_area_draw), hwnd);
    g_signal_connect(area, "size-allocate", G_CALLBACK(on_area_size_allocate), hwnd);
    g_signal_connect(area, "button-press-event", G_CALLBACK(on_area_button_press), hwnd);
    g_signal_connect(area, "button-release-event", G_CALLBACK(on_area_button_release), hwnd);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(on_area_motion), hwnd);
    g_signal_connect(area, "leave-notify-event", G_CALLBACK(on_area_leave), hwnd);
    g_signal_connect(area, "scroll-event", G_CALLBACK(on_area_scroll), hwnd);
    g_signal_connect(area, "key-press-event", G_CALLBACK(on_win_key_press), hwnd);
    g_signal_connect(area, "key-release-event", G_CALLBACK(on_win_key_release), hwnd);
    g_signal_connect(win,  "focus-in-event", G_CALLBACK(on_win_focus_in), hwnd);
    g_signal_connect(win,  "focus-out-event", G_CALLBACK(on_win_focus_out), hwnd);
    g_signal_connect(win,  "key-press-event", G_CALLBACK(on_win_key_press), hwnd);
    g_signal_connect(win,  "key-release-event", G_CALLBACK(on_win_key_release), hwnd);
    g_signal_connect(win,  "delete-event", G_CALLBACK(on_win_delete_event), hwnd);
    g_signal_connect(win,  "window-state-event", G_CALLBACK(on_win_state_event), hwnd);
    g_signal_connect(win,  "configure-event", G_CALLBACK(on_win_configure_event), hwnd);

    ensure_hwnd_memdc(hwnd, hwnd->w, hwnd->h);

    if (hMenu) rebuild_gtk_menubar(hwnd);

    if (hwnd->wndProc) {
        hwnd->wndProc(hwnd, WM_CREATE, 0, (LPARAM)&cs);
    }

    if (hwnd->visible) {
        gtk_widget_show_all(win);
        if (X != (int)CW_USEDEFAULT && Y != (int)CW_USEDEFAULT) {
            gtk_window_move(GTK_WINDOW(win), (int)lround((double)hwnd->x * sc), (int)lround((double)hwnd->y * sc));
        }
        if (!isNoActivateTool) {
            gtk_window_present(GTK_WINDOW(win));
            gtk_widget_grab_focus(area);
        }
    }

    return hwnd;
}

static void cleanup_timers_for_hwnd(HWND hWnd);

BOOL DestroyWindow(HWND hWnd) {
    if (!hWnd || !is_valid_hwnd(hWnd) || hWnd->destroyed) return FALSE;
    BOOL wasTopLevel = hWnd->isTopLevel;
    hWnd->destroyed = TRUE;

    cleanup_timers_for_hwnd(hWnd);

    if (wasTopLevel) {
        g_mouse_down[0] = g_mouse_down[1] = g_mouse_down[2] = FALSE;
        g_pressed_btn = NULL;
        g_capture_hwnd = NULL;
    }

    if (g_focus_hwnd == hWnd || is_descendant_or_self(g_focus_hwnd, hWnd)) g_focus_hwnd = NULL;
    if (g_capture_hwnd == hWnd || is_descendant_or_self(g_capture_hwnd, hWnd)) g_capture_hwnd = NULL;
    if (g_pressed_btn == hWnd || is_descendant_or_self(g_pressed_btn, hWnd)) g_pressed_btn = NULL;
    if (g_hover_child == hWnd || is_descendant_or_self(g_hover_child, hWnd)) g_hover_child = NULL;
    if (g_track_hover_hwnd == hWnd || is_descendant_or_self(g_track_hover_hwnd, hWnd)) g_track_hover_hwnd = NULL;

    /* Detach from parent child list if child */
    if (hWnd->parent && is_valid_hwnd(hWnd->parent)) {
        HWND p = hWnd->parent;
        for (int i = 0; i < p->childCount; ++i) {
            if (p->children[i] == hWnd) {
                for (int j = i; j < p->childCount - 1; ++j) p->children[j] = p->children[j + 1];
                p->childCount--;
                break;
            }
        }
    }

    /* Send WM_DESTROY safely */
    if (hWnd->wndProc) {
        hWnd->wndProc(hWnd, WM_DESTROY, 0, 0);
    }

    for (int i = hWnd->childCount - 1; i >= 0; --i) {
        if (hWnd->children[i]) {
            hWnd->children[i]->parent = NULL;
            DestroyWindow(hWnd->children[i]);
        }
    }
    if (hWnd->children) { free(hWnd->children); hWnd->children = NULL; }
    hWnd->childCount = 0;

    if (hWnd->listItems) {
        for (int i = 0; i < hWnd->listCount; ++i) free(hWnd->listItems[i]);
        free(hWnd->listItems);
    }
    if (hWnd->itemDatas) free(hWnd->itemDatas);

    if (hWnd->hbmpMem) { DeleteObject(hWnd->hbmpMem); hWnd->hbmpMem = NULL; }
    if (hWnd->hdcMem)  { DeleteDC(hWnd->hdcMem); hWnd->hdcMem = NULL; }

    GtkWidget *win = hWnd->gtkWin;
    GtkWidget *area = hWnd->gtkArea;
    if (area && G_IS_OBJECT(area)) {
        g_signal_handlers_disconnect_by_data(area, hWnd);
    }
    if (win && G_IS_OBJECT(win)) {
        g_signal_handlers_disconnect_by_data(win, hWnd);
    }
    hWnd->gtkWin = NULL;
    hWnd->gtkVBox = NULL;
    hWnd->gtkMenuBar = NULL;
    hWnd->gtkArea = NULL;

    if (win && GTK_IS_WIDGET(win)) {
        if (is_on_main_thread()) {
            gtk_widget_hide(win);
            g_object_ref(win);
            g_idle_add(idle_destroy_widget_cb, win);
        } else {
            g_object_ref(win);
            g_idle_add(idle_destroy_widget_cb, win);
        }
    }

    purge_msgs_for_hwnd(hWnd);
    if (wasTopLevel && hWnd->parent && is_valid_hwnd(hWnd->parent)) {
        HWND topP = get_top_level_hwnd(hWnd->parent);
        if (topP && topP != hWnd && topP->gtkArea && GTK_IS_WIDGET(topP->gtkArea) && is_on_main_thread()) {
            gtk_widget_grab_focus(topP->gtkArea);
        }
    }
    if (g_main_hwnd == hWnd) g_main_hwnd = NULL;
    unregister_hwnd(hWnd);
    if (g_main_thread_set) {
        g_idle_add(idle_free_hwnd_cb, hWnd);
    } else {
        free(hWnd);
    }

    if (wasTopLevel) {
        MSG wake = {0};
        wake.message = WM_NULL;
        push_msg(&wake);
    }
    return TRUE;
}

static void get_top_client_origin(HWND top, int *ox, int *oy);

typedef struct {
    HWND hwnd;
    int  cmd;
} ZP_IdleShowWin;

static gboolean idle_show_window_cb(gpointer data) {
    ZP_IdleShowWin *req = (ZP_IdleShowWin*)data;
    if (req) {
        if (req->hwnd && is_valid_hwnd(req->hwnd)) {
            ShowWindow(req->hwnd, req->cmd);
        }
        free(req);
    }
    return G_SOURCE_REMOVE;
}

BOOL ShowWindow(HWND hWnd, int nCmdShow) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    BOOL prev = hWnd->visible;
    hWnd->visible = (nCmdShow != SW_HIDE);
    if (nCmdShow == SW_HIDE && g_focus_hwnd && is_valid_hwnd(g_focus_hwnd) && is_descendant_or_self(g_focus_hwnd, hWnd)) {
        HWND top = get_top_level_hwnd(hWnd);
        g_focus_hwnd = (hWnd == top) ? NULL : top;
    }
    if (g_main_thread_set && !pthread_equal(pthread_self(), g_main_thread)) {
        ZP_IdleShowWin *req = (ZP_IdleShowWin*)calloc(1, sizeof(ZP_IdleShowWin));
        if (req) {
            req->hwnd = hWnd;
            req->cmd = nCmdShow;
            g_idle_add(idle_show_window_cb, req);
        }
        queue_redraw_hwnd(hWnd);
        return prev;
    }
    if (hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin)) {
        if (nCmdShow == SW_HIDE) {
            gtk_widget_hide(hWnd->gtkWin);
        } else {
            double sc = get_ui_scale();
            BOOL wantMax = (nCmdShow == SW_SHOWMAXIMIZED || nCmdShow == SW_MAXIMIZE);
            BOOL wantMin = (nCmdShow == SW_MINIMIZE || nCmdShow == SW_SHOWMINIMIZED);
            if (wantMax) {
                hWnd->winState = 2;
                gtk_window_maximize(GTK_WINDOW(hWnd->gtkWin));
            } else if (wantMin) {
                hWnd->winState = 1;
                gtk_window_iconify(GTK_WINDOW(hWnd->gtkWin));
            } else if (nCmdShow == SW_RESTORE) {
                hWnd->winState = 0;
                gtk_window_unmaximize(GTK_WINDOW(hWnd->gtkWin));
                gtk_window_deiconify(GTK_WINDOW(hWnd->gtkWin));
            }
            gtk_widget_show_all(hWnd->gtkWin);
            if (!wantMax && !wantMin && hWnd->x != (int)CW_USEDEFAULT && hWnd->y != (int)CW_USEDEFAULT) {
                gtk_window_move(GTK_WINDOW(hWnd->gtkWin),
                                (int)lround((double)hWnd->x * sc),
                                (int)lround((double)hWnd->y * sc));
            }
            if (nCmdShow != SW_SHOWNOACTIVATE) {
                gtk_window_present(GTK_WINDOW(hWnd->gtkWin));
                if (hWnd->gtkArea) gtk_widget_grab_focus(hWnd->gtkArea);
            }
            if (hWnd->isTopLevel && strcasecmp(hWnd->className, "ZuPatherMainWindow") == 0) {
                int last_oy = -999999;
                int min_iters = wantMax ? 8 : 5;
                for (int it = 0; it < 20; ++it) {
                    while (g_main_context_pending(NULL)) {
                        g_main_context_iteration(NULL, FALSE);
                    }
                    GdkDisplay *dpy = gdk_display_get_default();
                    if (dpy) gdk_display_flush(dpy);
                    int ox = 0, oy = 0;
                    get_top_client_origin(hWnd, &ox, &oy);
                    if (hWnd->configuredOnce && it >= min_iters &&
                        (!wantMax || hWnd->winState == 2) && oy == last_oy) {
                        break;
                    }
                    last_oy = oy;
                    usleep(10000);
                }
            }
            if (hWnd->isTopLevel && !hWnd->initialSizeSent && hWnd->wndProc) {
                hWnd->initialSizeSent = TRUE;
                int cw = hWnd->clientW > 0 ? hWnd->clientW : hWnd->w;
                int ch = hWnd->clientH > 0 ? hWnd->clientH : hWnd->h;
                hWnd->wndProc(hWnd, WM_SIZE, (hWnd->winState == 2) ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(cw, ch));
            }
        }
    }
    queue_redraw_hwnd(hWnd);
    return prev;
}

BOOL UpdateWindow(HWND hWnd) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    queue_redraw_hwnd(hWnd);
    if (!g_main_thread_set || !pthread_equal(pthread_self(), g_main_thread)) {
        return TRUE;
    }
    static int s_in_update = 0;
    if (s_in_update) return TRUE;
    s_in_update = 1;
    {
        unsigned int start_ticks = g_timer_tick_seq;
        while (g_main_context_pending(NULL)) {
            g_main_context_iteration(NULL, FALSE);
            if ((g_timer_tick_seq - start_ticks) >= 2u && has_queued_msgs()) {
                break;
            }
        }
    }
    s_in_update = 0;
    return TRUE;
}

BOOL InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase) {
    (void)lpRect; (void)bErase;
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    queue_redraw_hwnd(hWnd);
    return TRUE;
}

BOOL RedrawWindow(HWND hWnd, const RECT *lprcUpdate, HRGN hrgnUpdate, UINT flags) {
    (void)lprcUpdate; (void)hrgnUpdate; (void)flags;
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    queue_redraw_hwnd(hWnd);
    return TRUE;
}

BOOL GetClientRect(HWND hWnd, LPRECT lpRect) {
    if (!hWnd || !lpRect) return FALSE;
    lpRect->left = 0;
    lpRect->top = 0;
    if (hWnd->isTopLevel && hWnd->clientW > 0 && hWnd->clientH > 0) {
        lpRect->right = hWnd->clientW;
        lpRect->bottom = hWnd->clientH;
    } else {
        lpRect->right = hWnd->w;
        lpRect->bottom = hWnd->h;
    }
    return TRUE;
}

static void get_top_client_origin(HWND top, int *ox, int *oy) {
    int x = 0, y = 0;
    if (top) {
        if (top->gtkArea && gtk_widget_get_realized(top->gtkArea)) {
            GdkWindow *gw = gtk_widget_get_window(top->gtkArea);
            if (gw) {
                gdk_window_get_origin(gw, &x, &y);
                if (ox) *ox = x;
                if (oy) *oy = y;
                return;
            }
        }
        if (top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) {
            gtk_window_get_position(GTK_WINDOW(top->gtkWin), &x, &y);
            y += top->menuBarH;
        } else {
            x = top->x;
            y = top->y + top->menuBarH;
        }
    }
    if (ox) *ox = x;
    if (oy) *oy = y;
}

BOOL GetWindowRect(HWND hWnd, LPRECT lpRect) {
    if (!hWnd || !lpRect) return FALSE;
    double sc = get_ui_scale();
    if (hWnd->isTopLevel && hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin)) {
        if (!hWnd->configuredOnce) {
            lpRect->left = hWnd->x;
            lpRect->top = hWnd->y;
            lpRect->right = lpRect->left + hWnd->w;
            lpRect->bottom = lpRect->top + hWnd->h;
            return TRUE;
        }
        int wx = (int)lround((double)hWnd->x * sc), wy = (int)lround((double)hWnd->y * sc);
        int ww = (int)lround((double)hWnd->w * sc), wh = (int)lround((double)hWnd->h * sc);
        gtk_window_get_position(GTK_WINDOW(hWnd->gtkWin), &wx, &wy);
        gtk_window_get_size(GTK_WINDOW(hWnd->gtkWin), &ww, &wh);
        lpRect->left = (LONG)lround((double)wx / sc);
        lpRect->top = (LONG)lround((double)wy / sc);
        lpRect->right = lpRect->left + (LONG)lround((double)ww / sc);
        lpRect->bottom = lpRect->top + (LONG)lround((double)wh / sc);
        return TRUE;
    }
    int ax = 0, ay = 0, ox = 0, oy = 0;
    get_child_offset_in_top(hWnd, &ax, &ay);
    get_top_client_origin(get_top_level_hwnd(hWnd), &ox, &oy);
    lpRect->left = (LONG)lround((double)ox / sc) + ax;
    lpRect->top = (LONG)lround((double)oy / sc) + ay;
    lpRect->right = lpRect->left + hWnd->w;
    lpRect->bottom = lpRect->top + hWnd->h;
    return TRUE;
}

BOOL ScreenToClient(HWND hWnd, LPPOINT lpPoint) {
    if (!hWnd || !lpPoint) return FALSE;
    double sc = get_ui_scale();
    int ox = 0, oy = 0;
    get_top_client_origin(get_top_level_hwnd(hWnd), &ox, &oy);
    int ox_l = (int)lround((double)ox / sc);
    int oy_l = (int)lround((double)oy / sc);
    int ax = 0, ay = 0;
    if (!hWnd->isTopLevel) get_child_offset_in_top(hWnd, &ax, &ay);
    lpPoint->x = lpPoint->x - ox_l - ax;
    lpPoint->y = lpPoint->y - oy_l - ay;
    return TRUE;
}

BOOL ClientToScreen(HWND hWnd, LPPOINT lpPoint) {
    if (!hWnd || !lpPoint) return FALSE;
    double sc = get_ui_scale();
    int ox = 0, oy = 0;
    get_top_client_origin(get_top_level_hwnd(hWnd), &ox, &oy);
    int ox_l = (int)lround((double)ox / sc);
    int oy_l = (int)lround((double)oy / sc);
    int ax = 0, ay = 0;
    if (!hWnd->isTopLevel) get_child_offset_in_top(hWnd, &ax, &ay);
    lpPoint->x = ox_l + ax + lpPoint->x;
    lpPoint->y = oy_l + ay + lpPoint->y;
    return TRUE;
}

BOOL MoveWindow(HWND hWnd, int X, int Y, int nWidth, int nHeight, BOOL bRepaint) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    double sc = get_ui_scale();
    int oldW = hWnd->w, oldH = hWnd->h;
    hWnd->x = X; hWnd->y = Y; hWnd->w = nWidth; hWnd->h = nHeight;
    if (hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin)) {
        int sx = (int)lround((double)X * sc);
        int sy = (int)lround((double)Y * sc);
        int sw = (int)lround((double)nWidth * sc);
        int sh = (int)lround((double)nHeight * sc);
        gtk_window_move(GTK_WINDOW(hWnd->gtkWin), sx, sy);
        if (hWnd->gtkArea && !gtk_window_get_resizable(GTK_WINDOW(hWnd->gtkWin))) {
            gtk_widget_set_size_request(hWnd->gtkArea, sw > 1 ? sw : 1, sh > 1 ? sh : 1);
        }
        gtk_window_resize(GTK_WINDOW(hWnd->gtkWin), sw > 1 ? sw : 1, sh > 1 ? sh : 1);
    } else if (!hWnd->isTopLevel && (oldW != hWnd->w || oldH != hWnd->h)) {
        SendMessageA(hWnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(hWnd->w, hWnd->h));
    }
    if (bRepaint) queue_redraw_hwnd(hWnd);
    return TRUE;
}

BOOL SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags) {
    (void)hWndInsertAfter;
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    double sc = get_ui_scale();
    int oldW = hWnd->w, oldH = hWnd->h;
    if (!(uFlags & SWP_NOMOVE)) { hWnd->x = X; hWnd->y = Y; }
    if (!(uFlags & SWP_NOSIZE)) { hWnd->w = cx; hWnd->h = cy; }
    if (uFlags & SWP_SHOWWINDOW) ShowWindow(hWnd, SW_SHOW);
    if (uFlags & SWP_HIDEWINDOW) ShowWindow(hWnd, SW_HIDE);
    if (hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin)) {
        if (!(uFlags & SWP_NOMOVE)) {
            gtk_window_move(GTK_WINDOW(hWnd->gtkWin),
                            (int)lround((double)hWnd->x * sc),
                            (int)lround((double)hWnd->y * sc));
        }
        if (!(uFlags & SWP_NOSIZE)) {
            int sw = (int)lround((double)hWnd->w * sc);
            int sh = (int)lround((double)hWnd->h * sc);
            if (hWnd->gtkArea && !gtk_window_get_resizable(GTK_WINDOW(hWnd->gtkWin))) {
                gtk_widget_set_size_request(hWnd->gtkArea, sw > 1 ? sw : 1, sh > 1 ? sh : 1);
            }
            gtk_window_resize(GTK_WINDOW(hWnd->gtkWin), sw > 1 ? sw : 1, sh > 1 ? sh : 1);
        }
    } else if (!hWnd->isTopLevel && !(uFlags & SWP_NOSIZE) && (oldW != hWnd->w || oldH != hWnd->h)) {
        SendMessageA(hWnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(hWnd->w, hWnd->h));
    }
    queue_redraw_hwnd(hWnd);
    return TRUE;
}

HDWP BeginDeferWindowPos(int nNumWindows) { (void)nNumWindows; return (HDWP)1; }
HDWP DeferWindowPos(HDWP hWinPosInfo, HWND hWnd, HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags) {
    SetWindowPos(hWnd, hWndInsertAfter, x, y, cx, cy, uFlags);
    return hWinPosInfo;
}
BOOL EndDeferWindowPos(HDWP hWinPosInfo) { (void)hWinPosInfo; return TRUE; }

BOOL IsWindow(HWND hWnd)   { return is_valid_hwnd(hWnd); }
BOOL IsZoomed(HWND hWnd)   { return (is_valid_hwnd(hWnd) && hWnd->winState == 2) ? TRUE : FALSE; }
BOOL IsIconic(HWND hWnd)   { return (is_valid_hwnd(hWnd) && hWnd->winState == 1) ? TRUE : FALSE; }

HWND WindowFromPoint(POINT Point) {
    (void)Point;
    return g_main_hwnd;
}

HWND GetDesktopWindow(void) { return NULL; }

LRESULT DefWindowProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    (void)wParam; (void)lParam;
    if (Msg == WM_CLOSE && hWnd) {
        DestroyWindow(hWnd);
        return 0;
    }
    return 0;
}

LRESULT CallWindowProcA(WNDPROC lpPrevWndFunc, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (lpPrevWndFunc) return lpPrevWndFunc(hWnd, Msg, wParam, lParam);
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

LRESULT SendMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (!hWnd || !is_valid_hwnd(hWnd) || hWnd->destroyed) return 0;

    if (Msg == WM_SETTEXT) {
        const char *s = (const char*)lParam;
        strncpy(hWnd->windowText, s ? s : "", sizeof(hWnd->windowText) - 1);
        hWnd->windowText[sizeof(hWnd->windowText) - 1] = '\0';
        if (is_on_main_thread()) {
            if (hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin)) {
                gtk_window_set_title(GTK_WINDOW(hWnd->gtkWin), hWnd->windowText);
            }
            queue_redraw_hwnd(hWnd);
        } else {
            g_idle_add(idle_sync_title_cb, (gpointer)hWnd);
        }
        return TRUE;
    } else if (Msg == WM_GETTEXT) {
        int maxC = (int)wParam;
        char *buf = (char*)lParam;
        if (!buf || maxC <= 0) return 0;
        strncpy(buf, hWnd->windowText, (size_t)maxC - 1);
        buf[maxC - 1] = '\0';
        return (LRESULT)strlen(buf);
    } else if (Msg == WM_GETTEXTLENGTH) {
        return (LRESULT)strlen(hWnd->windowText);
    } else if (Msg == WM_SETFONT) {
        hWnd->font = (HFONT)wParam;
        if (lParam) queue_redraw_hwnd(hWnd);
        return 0;
    } else if (Msg == WM_GETFONT) {
        return (LRESULT)hWnd->font;
    } else if (Msg == WM_SETICON) {
        HICON ico = (HICON)lParam;
        if (hWnd->gtkWin && GTK_IS_WINDOW(hWnd->gtkWin) && ico) {
            extern GdkPixbuf *gdk_pixbuf_new_from_file(const char *, GError **) __attribute__((weak));
            (void)gdk_pixbuf_new_from_file;
            /* Icon loaded as GdkPixbuf* packed inside LoadImageA if from file */
            if (G_IS_OBJECT(ico) && GDK_IS_PIXBUF(ico)) {
                gtk_window_set_icon(GTK_WINDOW(hWnd->gtkWin), GDK_PIXBUF(ico));
            }
        }
        return 0;
    }

    if (hWnd->wndProc) return hWnd->wndProc(hWnd, Msg, wParam, lParam);
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

BOOL PostMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    MSG m;
    memset(&m, 0, sizeof(m));
    m.hwnd = hWnd;
    m.message = Msg;
    m.wParam = wParam;
    m.lParam = lParam;
    m.time = GetTickCount();
    push_msg(&m);
    return TRUE;
}

void PostQuitMessage(int nExitCode) {
    pthread_mutex_lock(&g_msgq.lock);
    g_msgq.quitRequested = TRUE;
    g_msgq.quitCode = nExitCode;
    pthread_mutex_unlock(&g_msgq.lock);
    g_main_context_wakeup(NULL);
}

BOOL GetMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax) {
    ensure_gtk();
    for (;;) {
        if (pop_or_peek_msg(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, TRUE)) {
            if (lpMsg && lpMsg->message == WM_QUIT) return FALSE;
            return TRUE;
        }
        pthread_mutex_lock(&g_msgq.lock);
        BOOL q = g_msgq.quitRequested;
        int qcode = g_msgq.quitCode;
        if (q) g_msgq.quitRequested = FALSE;
        pthread_mutex_unlock(&g_msgq.lock);
        if (q) {
            if (lpMsg) {
                memset(lpMsg, 0, sizeof(MSG));
                lpMsg->message = WM_QUIT;
                lpMsg->wParam = (WPARAM)qcode;
            }
            return FALSE;
        }
        g_main_context_iteration(NULL, TRUE);
    }
}

BOOL PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    ensure_gtk();
    {
        unsigned int start_ticks = g_timer_tick_seq;
        while (g_main_context_pending(NULL)) {
            g_main_context_iteration(NULL, FALSE);
            if ((g_timer_tick_seq - start_ticks) >= 2u && has_queued_msgs()) {
                break;
            }
        }
    }
    BOOL rem = (wRemoveMsg & PM_REMOVE) != 0;
    if (pop_or_peek_msg(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, rem)) {
        return TRUE;
    }
    pthread_mutex_lock(&g_msgq.lock);
    BOOL q = g_msgq.quitRequested;
    int qcode = g_msgq.quitCode;
    if (q && rem) g_msgq.quitRequested = FALSE;
    pthread_mutex_unlock(&g_msgq.lock);
    if (q) {
        if (lpMsg) {
            memset(lpMsg, 0, sizeof(MSG));
            lpMsg->message = WM_QUIT;
            lpMsg->wParam = (WPARAM)qcode;
        }
        return TRUE;
    }
    return FALSE;
}

BOOL TranslateMessage(const MSG *lpMsg) {
    (void)lpMsg;
    return TRUE;
}

LRESULT DispatchMessageA(const MSG *lpMsg) {
    if (lpMsg && lpMsg->hwnd && lpMsg->message != 0 && is_valid_hwnd(lpMsg->hwnd)) {
        LRESULT res = SendMessageA(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
        g_dispatch_mod_active = FALSE;
        return res;
    }
    g_dispatch_mod_active = FALSE;
    return 0;
}

HDC GetDC(HWND hWnd) {
    HWND top = get_top_level_hwnd(hWnd);
    if (top && top->hdcMem) return top->hdcMem;
    return CreateCompatibleDC(NULL);
}

HDC GetWindowDC(HWND hWnd) { return GetDC(hWnd); }

int ReleaseDC(HWND hWnd, HDC hDC) {
    HWND top = get_top_level_hwnd(hWnd);
    if (!top || hDC != top->hdcMem) {
        if (hDC) DeleteDC(hDC);
    }
    return 1;
}

HDC BeginPaint(HWND hWnd, LPPAINTSTRUCT lpPaint) {
    if (lpPaint) {
        memset(lpPaint, 0, sizeof(PAINTSTRUCT));
        GetClientRect(hWnd, &lpPaint->rcPaint);
    }
    HDC hdc = GetDC(hWnd);
    if (lpPaint) lpPaint->hdc = hdc;
    return hdc;
}

BOOL EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint) {
    (void)hWnd; (void)lpPaint;
    return TRUE;
}

LONG_PTR SetWindowLongPtrA(HWND hWnd, int nIndex, LONG_PTR dwNewLong) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return 0;
    LONG_PTR old = 0;
    if (nIndex == GWLP_WNDPROC) {
        old = (LONG_PTR)hWnd->wndProc;
        hWnd->wndProc = (WNDPROC)dwNewLong;
    } else if (nIndex == GWLP_USERDATA) {
        old = hWnd->userData;
        hWnd->userData = dwNewLong;
    }
    return old;
}

LONG_PTR GetWindowLongPtrA(HWND hWnd, int nIndex) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return 0;
    if (nIndex == GWLP_WNDPROC) return (LONG_PTR)hWnd->wndProc;
    if (nIndex == GWLP_USERDATA) return hWnd->userData;
    return 0;
}

BOOL SetWindowTextA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    return (BOOL)SendMessageA(hWnd, WM_SETTEXT, 0, (LPARAM)(lpString ? lpString : ""));
}

int GetWindowTextA(HWND hWnd, LPSTR lpString, int nMaxCount) {
    if (!hWnd || !lpString || nMaxCount <= 0) return 0;
    strncpy(lpString, hWnd->windowText, (size_t)nMaxCount - 1);
    lpString[nMaxCount - 1] = '\0';
    return (int)strlen(lpString);
}

int GetWindowTextW(HWND hWnd, LPWSTR lpString, int nMaxCount) {
    if (!hWnd || !lpString || nMaxCount <= 0) return 0;
    return MultiByteToWideChar(CP_UTF8, 0, hWnd->windowText, -1, lpString, nMaxCount);
}

int GetWindowTextLengthA(HWND hWnd) {
    return hWnd ? (int)strlen(hWnd->windowText) : 0;
}

int GetClassNameA(HWND hWnd, LPSTR lpClassName, int nMaxCount) {
    if (!hWnd || !lpClassName || nMaxCount <= 0) return 0;
    strncpy(lpClassName, hWnd->className, (size_t)nMaxCount - 1);
    lpClassName[nMaxCount - 1] = '\0';
    return (int)strlen(lpClassName);
}

DWORD GetWindowThreadProcessId(HWND hWnd, LPDWORD lpdwProcessId) {
    (void)hWnd;
    if (lpdwProcessId) *lpdwProcessId = (DWORD)getpid();
    return (DWORD)getpid();
}

HMODULE GetModuleHandleA(LPCSTR lpModuleName) { (void)lpModuleName; return (HMODULE)1; }
HMODULE LoadLibraryA(LPCSTR lpLibFileName)    { (void)lpLibFileName; return NULL; }
FARPROC GetProcAddress(HMODULE hModule, LPCSTR lpProcName) { (void)hModule; (void)lpProcName; return NULL; }

BOOL SetPropA(HWND hWnd, LPCSTR lpString, HANDLE hData) {
    if (!hWnd || !lpString) return FALSE;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) {
            hWnd->propValues[i] = hData;
            return TRUE;
        }
    }
    if (hWnd->propCount < 16) {
        int idx = hWnd->propCount++;
        strncpy(hWnd->propNames[idx], lpString, 47);
        hWnd->propNames[idx][47] = '\0';
        hWnd->propValues[idx] = hData;
        return TRUE;
    }
    return FALSE;
}

HANDLE GetPropA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd || !lpString) return NULL;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) return hWnd->propValues[i];
    }
    return NULL;
}

HANDLE RemovePropA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd || !lpString) return NULL;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) {
            HANDLE val = hWnd->propValues[i];
            for (int j = i; j < hWnd->propCount - 1; ++j) {
                strcpy(hWnd->propNames[j], hWnd->propNames[j + 1]);
                hWnd->propValues[j] = hWnd->propValues[j + 1];
            }
            hWnd->propCount--;
            return val;
        }
    }
    return NULL;
}

HWND FindWindowExA(HWND hWndParent, HWND hWndChildAfter, LPCSTR lpszClass, LPCSTR lpszWindow) {
    if (!hWndParent) return NULL;
    BOOL passed = (hWndChildAfter == NULL);
    for (int i = 0; i < hWndParent->childCount; ++i) {
        HWND c = hWndParent->children[i];
        if (!passed) {
            if (c == hWndChildAfter) passed = TRUE;
            continue;
        }
        if (lpszClass && strcasecmp(c->className, lpszClass) != 0) continue;
        if (lpszWindow && strcmp(c->windowText, lpszWindow) != 0) continue;
        return c;
    }
    return NULL;
}

HWND SetFocus(HWND hWnd) {
    HWND prev = g_focus_hwnd;
    g_focus_hwnd = hWnd;
    if (is_on_main_thread() && hWnd && hWnd->isTopLevel && hWnd->gtkArea && GTK_IS_WIDGET(hWnd->gtkArea)) {
        gtk_widget_grab_focus(hWnd->gtkArea);
    }
    queue_redraw_hwnd(hWnd ? hWnd : prev);
    return prev;
}
HWND GetFocus(void) { return g_focus_hwnd; }

HWND SetCapture(HWND hWnd) {
    HWND prev = g_capture_hwnd;
    g_capture_hwnd = hWnd;
    return prev;
}
BOOL ReleaseCapture(void) { g_capture_hwnd = NULL; return TRUE; }
HWND GetCapture(void)     { return g_capture_hwnd; }

BOOL EnableWindow(HWND hWnd, BOOL bEnable) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    BOOL prev = hWnd->enabled;
    hWnd->enabled = bEnable;
    if (is_on_main_thread() && hWnd->gtkWin && GTK_IS_WIDGET(hWnd->gtkWin)) {
        gtk_widget_set_sensitive(hWnd->gtkWin, bEnable ? TRUE : FALSE);
    }
    queue_redraw_hwnd(hWnd);
    return !prev;
}
BOOL IsWindowEnabled(HWND hWnd) { return hWnd ? hWnd->enabled : FALSE; }
BOOL IsWindowVisible(HWND hWnd) { return hWnd ? hWnd->visible : FALSE; }
HWND GetParent(HWND hWnd)       { return hWnd ? hWnd->parent : NULL; }

HWND GetAncestor(HWND hWnd, UINT gaFlags) {
    (void)gaFlags;
    return get_top_level_hwnd(hWnd);
}

HWND GetDlgItem(HWND hDlg, int nIDDlgItem) {
    if (!hDlg) return NULL;
    for (int i = 0; i < hDlg->childCount; ++i) {
        if (hDlg->children[i] && hDlg->children[i]->idCtrl == nIDDlgItem) return hDlg->children[i];
    }
    return NULL;
}
int GetDlgCtrlID(HWND hWnd) { return hWnd ? hWnd->idCtrl : 0; }

UINT IsDlgButtonChecked(HWND hDlg, int nIDButton) {
    HWND ctrl = GetDlgItem(hDlg, nIDButton);
    if (!ctrl) return 0;
    return (UINT)SendMessageA(ctrl, BM_GETCHECK, 0, 0);
}

BOOL CheckDlgButton(HWND hDlg, int nIDButton, UINT uCheck) {
    HWND ctrl = GetDlgItem(hDlg, nIDButton);
    if (!ctrl) return FALSE;
    SendMessageA(ctrl, BM_SETCHECK, (WPARAM)uCheck, 0);
    queue_redraw_hwnd(hDlg);
    return TRUE;
}

BOOL GetComboBoxInfo(HWND hwndCombo, PCOMBOBOXINFO pcbi) {
    if (!hwndCombo || !pcbi) return FALSE;
    memset(pcbi, 0, sizeof(COMBOBOXINFO));
    pcbi->cbSize = sizeof(COMBOBOXINFO);
    pcbi->hwndCombo = hwndCombo;
    pcbi->hwndList = hwndCombo;
    GetClientRect(hwndCombo, &pcbi->rcItem);
    return TRUE;
}

HRESULT SetWindowTheme(HWND hwnd, LPCWSTR pszSubAppName, LPCWSTR pszSubIdList) {
    (void)hwnd; (void)pszSubAppName; (void)pszSubIdList;
    return S_OK;
}

HRESULT DwmSetWindowAttribute(HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute) {
    (void)hwnd; (void)cbAttribute;
    if ((dwAttribute == 20 || dwAttribute == 19) && pvAttribute) {
        ensure_gtk();
        GtkSettings *s = gtk_settings_get_default();
        if (s) {
            g_object_set(s, "gtk-application-prefer-dark-theme",
                         (*(const BOOL*)pvAttribute) ? TRUE : FALSE, NULL);
        }
    }
    return S_OK;
}

void InitCommonControls(void) {}

BOOL SetForegroundWindow(HWND hWnd) {
    if (!hWnd || !is_valid_hwnd(hWnd)) return FALSE;
    HWND top = get_top_level_hwnd(hWnd);
    if (top && top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) {
        gtk_window_present(GTK_WINDOW(top->gtkWin));
    }
    return TRUE;
}

/* =========================================================================
 * 5. Timers, Input, Display & Monitor Info
 * ========================================================================= */
typedef struct {
    HWND     hwnd;
    UINT_PTR id;
    guint    glibId;
    void    *timerFunc;
    BOOL     active;
} ZP_TimerEntry;

#define ZP_MAX_TIMERS 64
static ZP_TimerEntry g_timers[ZP_MAX_TIMERS];

static gboolean on_gtk_timer(gpointer user_data) {
    ZP_TimerEntry *t = (ZP_TimerEntry*)user_data;
    if (!t || !t->active) return G_SOURCE_REMOVE;
    g_timer_tick_seq++;
    if (t->hwnd && !is_valid_hwnd(t->hwnd)) {
        t->active = FALSE;
        t->glibId = 0;
        return G_SOURCE_REMOVE;
    }
    if (t->timerFunc) {
        typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
        ((TIMERPROC)t->timerFunc)(t->hwnd, WM_TIMER, t->id, GetTickCount());
    } else if (t->hwnd) {
        SendMessageA(t->hwnd, WM_TIMER, (WPARAM)t->id, 0);
    }
    return t->active ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

UINT_PTR SetTimer(HWND hWnd, UINT_PTR nIDEvent, UINT uElapse, void *lpTimerFunc) {
    ensure_gtk();
    KillTimer(hWnd, nIDEvent);
    for (int i = 0; i < ZP_MAX_TIMERS; ++i) {
        if (!g_timers[i].active) {
            g_timers[i].hwnd = hWnd;
            g_timers[i].id = nIDEvent;
            g_timers[i].timerFunc = lpTimerFunc;
            g_timers[i].active = TRUE;
            guint ms = uElapse > 0 ? uElapse : 10;
            g_timers[i].glibId = g_timeout_add(ms, on_gtk_timer, &g_timers[i]);
            return nIDEvent;
        }
    }
    return 0;
}

BOOL KillTimer(HWND hWnd, UINT_PTR uIDEvent) {
    for (int i = 0; i < ZP_MAX_TIMERS; ++i) {
        if (g_timers[i].active && g_timers[i].hwnd == hWnd && g_timers[i].id == uIDEvent) {
            g_timers[i].active = FALSE;
            if (g_timers[i].glibId > 0) {
                g_source_remove(g_timers[i].glibId);
                g_timers[i].glibId = 0;
            }
            return TRUE;
        }
    }
    return FALSE;
}

static void cleanup_timers_for_hwnd(HWND hWnd) {
    if (!hWnd) return;
    for (int i = 0; i < ZP_MAX_TIMERS; ++i) {
        if (g_timers[i].active && g_timers[i].hwnd == hWnd) {
            g_timers[i].active = FALSE;
            if (g_timers[i].glibId > 0) {
                g_source_remove(g_timers[i].glibId);
                g_timers[i].glibId = 0;
            }
        }
    }
}

BOOL TrackMouseEvent(LPTRACKMOUSEEVENT lpEventTrack) {
    if (!lpEventTrack) return FALSE;
    if (lpEventTrack->dwFlags & TME_CANCEL) {
        if (g_track_hover_hwnd == lpEventTrack->hwndTrack) g_track_hover_hwnd = NULL;
    } else {
        g_track_hover_hwnd = lpEventTrack->hwndTrack;
    }
    return TRUE;
}

HCURSOR SetCursor(HCURSOR hCursor) {
    HCURSOR prev = g_current_cursor;
    g_current_cursor = hCursor;
    HWND target = g_focus_hwnd ? g_focus_hwnd : g_main_hwnd;
    if (target) apply_cursor_to_hwnd(target, hCursor);
    return prev;
}

HCURSOR LoadCursor(HINSTANCE hInstance, LPCSTR lpCursorName) {
    (void)hInstance;
    return (HCURSOR)lpCursorName;
}

HICON LoadImageA(HINSTANCE hInst, LPCSTR name, UINT type, int cx, int cy, UINT fuLoad) {
    (void)hInst; (void)cx; (void)cy; (void)fuLoad;
    if (type == IMAGE_ICON && name && ((uintptr_t)name > 0xFFFF)) {
        ensure_gtk();
        char norm[1024];
        size_t i = 0;
        for (; name[i] && i + 1 < sizeof(norm); ++i) {
            norm[i] = (name[i] == '\\') ? '/' : name[i];
        }
        norm[i] = '\0';
        GError *err = NULL;
        GdkPixbuf *pb = gdk_pixbuf_new_from_file(norm, &err);
        if (err) { g_error_free(err); err = NULL; }
        if (!pb) {
            const char *appdir = getenv("APPDIR");
            char exe_dir[1024] = ".";
            ssize_t elen = readlink("/proc/self/exe", exe_dir, sizeof(exe_dir) - 1);
            if (elen > 0) {
                exe_dir[elen] = '\0';
                char *sl = strrchr(exe_dir, '/');
                if (sl) *sl = '\0';
            }
            char fallbacks[5][1280];
            int nfb = 0;
            if (appdir && appdir[0]) {
                snprintf(fallbacks[nfb++], 1280, "%s/zupather.png", appdir);
                snprintf(fallbacks[nfb++], 1280, "%s/usr/share/zupather/assets/media/ZUpather.ico", appdir);
            }
            snprintf(fallbacks[nfb++], 1280, "%s/../share/zupather/assets/media/ZUpather.ico", exe_dir);
            snprintf(fallbacks[nfb++], 1280, "%s/assets/media/ZUpather.ico", exe_dir);
            snprintf(fallbacks[nfb++], 1280, "assets/media/ZUpather.ico");
            for (int k = 0; k < nfb && !pb; ++k) {
                pb = gdk_pixbuf_new_from_file(fallbacks[k], &err);
                if (err) { g_error_free(err); err = NULL; }
            }
        }
        return (HICON)pb;
    }
    return NULL;
}

BOOL GetCursorPos(LPPOINT lpPoint) {
    if (!lpPoint) return FALSE;
    double sc = get_ui_scale();
    if (g_cursor_screen_pos.x == 0 && g_cursor_screen_pos.y == 0 && g_gtk_inited) {
        GdkDisplay *disp = gdk_display_get_default();
        GdkSeat *seat = disp ? gdk_display_get_default_seat(disp) : NULL;
        GdkDevice *ptr = seat ? gdk_seat_get_pointer(seat) : NULL;
        if (ptr) {
            int rx = 0, ry = 0;
            gdk_device_get_position(ptr, NULL, &rx, &ry);
            lpPoint->x = (LONG)lround((double)rx / sc);
            lpPoint->y = (LONG)lround((double)ry / sc);
            return TRUE;
        }
    }
    lpPoint->x = (LONG)lround((double)g_cursor_screen_pos.x / sc);
    lpPoint->y = (LONG)lround((double)g_cursor_screen_pos.y / sc);
    return TRUE;
}

SHORT GetAsyncKeyState(int vKey) {
    if (vKey == VK_LBUTTON) return g_mouse_down[0] ? (SHORT)0x8000 : 0;
    if (vKey == VK_RBUTTON) return g_mouse_down[1] ? (SHORT)0x8000 : 0;
    if (vKey == VK_MBUTTON) return g_mouse_down[2] ? (SHORT)0x8000 : 0;
    if (vKey == VK_SHIFT)   return (g_dispatch_mod_active ? g_dispatch_mod_shift : g_mod_shift) ? (SHORT)0x8000 : 0;
    if (vKey == VK_CONTROL) return (g_dispatch_mod_active ? g_dispatch_mod_ctrl  : g_mod_ctrl)  ? (SHORT)0x8000 : 0;
    if (vKey == VK_MENU)    return (g_dispatch_mod_active ? g_dispatch_mod_alt   : g_mod_alt)   ? (SHORT)0x8000 : 0;
    if (vKey >= 0 && vKey < 256) return g_vk_down[vKey] ? (SHORT)0x8000 : 0;
    return 0;
}

SHORT GetKeyState(int vKey) {
    return GetAsyncKeyState(vKey);
}

int GetSystemMetrics(int nIndex) {
    ensure_gtk();
    double sc = get_ui_scale();
    GdkDisplay *disp = gdk_display_get_default();
    GdkMonitor *mon = disp ? gdk_display_get_primary_monitor(disp) : NULL;
    if (!mon && disp && gdk_display_get_n_monitors(disp) > 0) {
        mon = gdk_display_get_monitor(disp, 0);
    }
    GdkRectangle geo = { 0, 0, 1920, 1080 };
    if (mon) gdk_monitor_get_geometry(mon, &geo);
    if (nIndex == SM_CXSCREEN) return (int)lround((double)geo.width / sc);
    if (nIndex == SM_CYSCREEN) return (int)lround((double)geo.height / sc);
    return 0;
}

BOOL AdjustWindowRectEx(LPRECT lpRect, DWORD dwStyle, BOOL bMenu, DWORD dwExStyle) {
    (void)lpRect; (void)dwStyle; (void)bMenu; (void)dwExStyle;
    return TRUE;
}

HMONITOR MonitorFromPoint(POINT pt, DWORD dwFlags) {
    (void)pt; (void)dwFlags;
    return (HMONITOR)1;
}

HMONITOR MonitorFromWindow(HWND hwnd, DWORD dwFlags) {
    (void)hwnd; (void)dwFlags;
    return (HMONITOR)1;
}

BOOL GetMonitorInfoA(HMONITOR hMonitor, LPMONITORINFO lpmi) {
    (void)hMonitor;
    if (!lpmi || lpmi->cbSize < sizeof(MONITORINFO)) return FALSE;
    ensure_gtk();
    double sc = get_ui_scale();
    GdkDisplay *disp = gdk_display_get_default();
    GdkMonitor *mon = disp ? gdk_display_get_primary_monitor(disp) : NULL;
    if (!mon && disp && gdk_display_get_n_monitors(disp) > 0) {
        mon = gdk_display_get_monitor(disp, 0);
    }
    GdkRectangle geo = { 0, 0, 1920, 1080 };
    GdkRectangle work = { 0, 0, 1920, 1040 };
    if (mon) {
        gdk_monitor_get_geometry(mon, &geo);
        gdk_monitor_get_workarea(mon, &work);
    }
    lpmi->rcMonitor.left   = (LONG)lround((double)geo.x / sc);
    lpmi->rcMonitor.top    = (LONG)lround((double)geo.y / sc);
    lpmi->rcMonitor.right  = (LONG)lround((double)(geo.x + geo.width) / sc);
    lpmi->rcMonitor.bottom = (LONG)lround((double)(geo.y + geo.height) / sc);
    lpmi->rcWork.left      = (LONG)lround((double)work.x / sc);
    lpmi->rcWork.top       = (LONG)lround((double)work.y / sc);
    lpmi->rcWork.right     = (LONG)lround((double)(work.x + work.width) / sc);
    lpmi->rcWork.bottom    = (LONG)lround((double)(work.y + work.height) / sc);
    lpmi->dwFlags = MONITORINFOF_PRIMARY;
    return TRUE;
}

UINT timeBeginPeriod(UINT uPeriod) { (void)uPeriod; return 0; }
UINT timeEndPeriod(UINT uPeriod)   { (void)uPeriod; return 0; }

DWORD GetTickCount(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL));
}

DWORD timeGetTime(void) { return GetTickCount(); }

void GetLocalTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    time_t now = time(NULL);
    struct tm tm_buf;
    struct tm *t = localtime_r(&now, &tm_buf);
    if (!t) return;
    struct timeval tv;
    gettimeofday(&tv, NULL);
    lpSystemTime->wYear         = (WORD)(t->tm_year + 1900);
    lpSystemTime->wMonth        = (WORD)(t->tm_mon + 1);
    lpSystemTime->wDayOfWeek    = (WORD)t->tm_wday;
    lpSystemTime->wDay          = (WORD)t->tm_mday;
    lpSystemTime->wHour         = (WORD)t->tm_hour;
    lpSystemTime->wMinute       = (WORD)t->tm_min;
    lpSystemTime->wSecond       = (WORD)t->tm_sec;
    lpSystemTime->wMilliseconds = (WORD)(tv.tv_usec / 1000);
}

/* =========================================================================
 * 6. Menus & Accelerators
 * ========================================================================= */
HMENU CreateMenu(void)      { return (HMENU)calloc(1, sizeof(struct ZP_HMENU__)); }
HMENU CreatePopupMenu(void) { return CreateMenu(); }

BOOL DestroyMenu(HMENU hMenu) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (m->items) free(m->items);
    free(m);
    return TRUE;
}

BOOL IsMenu(HMENU hMenu) { return hMenu != NULL; }

BOOL AppendMenuA(HMENU hMenu, UINT uFlags, UINT_PTR uIDNewItem, LPCSTR lpNewItem) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (m->count >= m->capacity) {
        int newCap = m->capacity == 0 ? 16 : m->capacity * 2;
        m->items = (ZP_MenuItem*)realloc(m->items, (size_t)newCap * sizeof(ZP_MenuItem));
        m->capacity = newCap;
    }
    ZP_MenuItem *it = &m->items[m->count++];
    memset(it, 0, sizeof(*it));
    it->flags = uFlags;
    it->id = uIDNewItem;
    if (uFlags & MF_POPUP) it->subMenu = (HMENU)uIDNewItem;
    if (lpNewItem) {
        strncpy(it->text, lpNewItem, sizeof(it->text) - 1);
        it->text[sizeof(it->text) - 1] = '\0';
    }
    return TRUE;
}

BOOL EnableMenuItem(HMENU hMenu, UINT uIDEnableItem, UINT uEnable) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((uEnable & MF_BYPOSITION) ? (i == (int)uIDEnableItem) : (m->items[i].id == uIDEnableItem)) {
            if (uEnable & (MF_GRAYED | MF_DISABLED)) m->items[i].flags |= MF_GRAYED;
            else m->items[i].flags &= ~MF_GRAYED;
            return TRUE;
        }
        if ((m->items[i].flags & MF_POPUP) && m->items[i].subMenu) {
            if (EnableMenuItem(m->items[i].subMenu, uIDEnableItem, uEnable & ~MF_BYPOSITION)) return TRUE;
        }
    }
    return FALSE;
}

BOOL CheckMenuItem(HMENU hMenu, UINT uIDCheckItem, UINT uCheck) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((uCheck & MF_BYPOSITION) ? (i == (int)uIDCheckItem) : (m->items[i].id == uIDCheckItem)) {
            if (uCheck & MF_CHECKED) m->items[i].flags |= MF_CHECKED;
            else m->items[i].flags &= ~MF_CHECKED;
            return TRUE;
        }
        if ((m->items[i].flags & MF_POPUP) && m->items[i].subMenu) {
            if (CheckMenuItem(m->items[i].subMenu, uIDCheckItem, uCheck & ~MF_BYPOSITION)) return TRUE;
        }
    }
    return FALSE;
}

HMENU GetSubMenu(HMENU hMenu, int nPos) {
    if (!hMenu) return NULL;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (nPos >= 0 && nPos < m->count) return m->items[nPos].subMenu;
    return NULL;
}

HMENU GetMenu(HWND hWnd) { return hWnd ? hWnd->hMenu : NULL; }

BOOL SetMenu(HWND hWnd, HMENU hMenu) {
    if (!hWnd) return FALSE;
    hWnd->hMenu = hMenu;
    rebuild_gtk_menubar(hWnd);
    return TRUE;
}

BOOL DrawMenuBar(HWND hWnd) {
    if (hWnd && hWnd->hMenu) rebuild_gtk_menubar(hWnd);
    return TRUE;
}

static void on_popup_deactivate(GtkMenuShell *ms, gpointer user_data) {
    (void)ms;
    BOOL *done = (BOOL*)user_data;
    *done = TRUE;
}

BOOL TrackPopupMenu(HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *prcRect) {
    (void)nReserved; (void)prcRect;
    if (!hMenu || !hWnd) return FALSE;
    ensure_gtk();

    UINT_PTR selectedId = 0;
    BOOL done = FALSE;
    GSList *allocs = NULL;
    GtkWidget *popup = build_gtk_menu_recursive(hMenu, hWnd, TRUE, &selectedId, &done, &allocs);
    if (!popup) return FALSE;

    g_signal_connect(popup, "deactivate", G_CALLBACK(on_popup_deactivate), &done);

    HWND top = get_top_level_hwnd(hWnd);
    GdkEvent *trig = gtk_get_current_event();
    if (top && top->gtkArea && gtk_widget_get_realized(top->gtkArea)) {
        POINT pt = { x, y };
        ScreenToClient(top, &pt);
        double sc = get_ui_scale();
        GdkWindow *gw = gtk_widget_get_window(top->gtkArea);
        GdkRectangle rect = {
            (int)lround((double)pt.x * sc),
            (int)lround((double)pt.y * sc),
            1, 1
        };
        gtk_menu_popup_at_rect(GTK_MENU(popup), gw, &rect, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, trig);
    } else {
        gtk_menu_popup_at_pointer(GTK_MENU(popup), trig);
    }
    if (trig) gdk_event_free(trig);

    g_active_popup_menu_depth++;
    while (g_main_context_pending(NULL) && !done) {
        g_main_context_iteration(NULL, FALSE);
    }
    while (!done) {
        if (!gtk_widget_get_visible(popup) && !gtk_widget_get_mapped(popup)) break;
        g_main_context_iteration(NULL, TRUE);
    }
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    gtk_widget_destroy(popup);
    g_slist_free_full(allocs, free);
    if (top && is_valid_hwnd(top) && top->enabled &&
        top->gtkArea && GTK_IS_WIDGET(top->gtkArea) && gtk_widget_get_can_focus(top->gtkArea)) {
        gtk_widget_grab_focus(top->gtkArea);
    }

    if (uFlags & TPM_RETURNCMD) {
        return (BOOL)(INT_PTR)selectedId;
    }
    if (selectedId != 0 && !(uFlags & TPM_NONOTIFY)) {
        SendMessageA(hWnd, WM_COMMAND, MAKEWPARAM((UINT)selectedId, 0), 0);
        queue_redraw_hwnd(hWnd);
    }
    return TRUE;
}

int GetMenuItemCount(HMENU hMenu) {
    return hMenu ? ((struct ZP_HMENU__*)hMenu)->count : 0;
}

UINT GetMenuItemID(HMENU hMenu, int nPos) {
    if (!hMenu) return (UINT)-1;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (nPos >= 0 && nPos < m->count) return (UINT)m->items[nPos].id;
    return (UINT)-1;
}

int GetMenuStringA(HMENU hMenu, UINT uIDItem, LPSTR lpString, int cchMax, UINT flags) {
    if (!hMenu || !lpString || cchMax <= 0) return 0;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((flags & MF_BYPOSITION) ? (i == (int)uIDItem) : (m->items[i].id == uIDItem)) {
            strncpy(lpString, m->items[i].text, (size_t)cchMax - 1);
            lpString[cchMax - 1] = '\0';
            return (int)strlen(lpString);
        }
    }
    return 0;
}

BOOL DeleteMenu(HMENU hMenu, UINT uPosition, UINT uFlags) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((uFlags & MF_BYPOSITION) ? (i == (int)uPosition) : (m->items[i].id == uPosition)) {
            for (int j = i; j < m->count - 1; ++j) m->items[j] = m->items[j + 1];
            m->count--;
            return TRUE;
        }
    }
    return FALSE;
}

BOOL RemoveMenu(HMENU hMenu, UINT uPosition, UINT uFlags) {
    return DeleteMenu(hMenu, uPosition, uFlags);
}

BOOL InsertMenuA(HMENU hMenu, UINT uPosition, UINT uFlags, UINT_PTR uIDNewItem, LPCSTR lpNewItem) {
    (void)uPosition;
    return AppendMenuA(hMenu, uFlags, uIDNewItem, lpNewItem);
}

BOOL ModifyMenuA(HMENU hMenu, UINT uPosition, UINT uFlags, UINT_PTR uIDNewItem, LPCSTR lpNewItem) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((uFlags & MF_BYPOSITION) ? (i == (int)uPosition) : (m->items[i].id == uPosition)) {
            m->items[i].id = uIDNewItem;
            if (lpNewItem) {
                strncpy(m->items[i].text, lpNewItem, sizeof(m->items[i].text) - 1);
                m->items[i].text[sizeof(m->items[i].text) - 1] = '\0';
            }
            return TRUE;
        }
    }
    return FALSE;
}

UINT GetMenuState(HMENU hMenu, UINT uId, UINT uFlags) {
    if (!hMenu) return (UINT)-1;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if ((uFlags & MF_BYPOSITION) ? (i == (int)uId) : (m->items[i].id == uId)) {
            return m->items[i].flags;
        }
    }
    return (UINT)-1;
}

BOOL GetMenuItemInfoA(HMENU hMenu, UINT item, BOOL fByPosition, LPMENUITEMINFOA lpmii) {
    if (!hMenu || !lpmii) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    int idx = -1;
    if (fByPosition) {
        if ((int)item >= 0 && (int)item < m->count) idx = (int)item;
    } else {
        for (int i = 0; i < m->count; ++i) {
            if (m->items[i].id == item) { idx = i; break; }
        }
    }
    if (idx < 0) return FALSE;
    ZP_MenuItem *it = &m->items[idx];
    if (lpmii->fMask & MIIM_ID)      lpmii->wID = (UINT)it->id;
    if (lpmii->fMask & MIIM_SUBMENU) lpmii->hSubMenu = it->subMenu;
    if (lpmii->fMask & MIIM_STATE)   lpmii->fState = (it->flags & MF_CHECKED) ? MFS_CHECKED : 0;
    if ((lpmii->fMask & MIIM_STRING) && lpmii->dwTypeData && lpmii->cch > 0) {
        strncpy(lpmii->dwTypeData, it->text, lpmii->cch - 1);
        lpmii->dwTypeData[lpmii->cch - 1] = '\0';
    }
    return TRUE;
}

BOOL GetMenuBarInfo(HWND hwnd, LONG idObject, LONG idItem, PMENUBARINFO pmbi) {
    (void)hwnd; (void)idObject; (void)idItem;
    if (!pmbi) return FALSE;
    memset(pmbi, 0, sizeof(MENUBARINFO));
    pmbi->cbSize = sizeof(MENUBARINFO);
    return TRUE;
}

HACCEL CreateAcceleratorTableA(LPACCEL paccel, int cAccel) {
    if (!paccel || cAccel <= 0) return NULL;
    struct ZP_HACCEL__ *h = (struct ZP_HACCEL__*)malloc(sizeof(struct ZP_HACCEL__));
    h->count = cAccel;
    h->accels = (ACCEL*)malloc((size_t)cAccel * sizeof(ACCEL));
    memcpy(h->accels, paccel, (size_t)cAccel * sizeof(ACCEL));
    g_active_accel = (HACCEL)h;
    return (HACCEL)h;
}

int TranslateAcceleratorA(HWND hWnd, HACCEL hAccTable, LPMSG lpMsg) {
    if (!lpMsg || (lpMsg->message != WM_KEYDOWN && lpMsg->message != WM_SYSKEYDOWN)) return 0;
    struct ZP_HACCEL__ *h = (struct ZP_HACCEL__*)(hAccTable ? hAccTable : g_active_accel);
    if (!h || !h->accels || h->count <= 0) return 0;
    HWND target = hWnd ? hWnd : lpMsg->hwnd;
    if (!target) return 0;

    BOOL ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    BOOL shift = (GetKeyState(VK_SHIFT)   & 0x8000) != 0;
    BOOL alt   = (GetKeyState(VK_MENU)    & 0x8000) != 0;
    WORD key   = (WORD)lpMsg->wParam;

    for (int i = 0; i < h->count; ++i) {
        const ACCEL *a = &h->accels[i];
        BOOL needCtrl  = (a->fVirt & FCONTROL) != 0;
        BOOL needShift = (a->fVirt & FSHIFT) != 0;
        BOOL needAlt   = (a->fVirt & FALT) != 0;
        if (needCtrl != ctrl || needShift != shift || needAlt != alt) continue;

        WORD accKey = a->key;
        if (accKey >= 'a' && accKey <= 'z') accKey = (WORD)('A' + (accKey - 'a'));
        WORD msgKey = key;
        if (msgKey >= 'a' && msgKey <= 'z') msgKey = (WORD)('A' + (msgKey - 'a'));

        if (accKey == msgKey) {
            SendMessageA(target, WM_COMMAND, MAKEWPARAM(a->cmd, 1), 0);
            g_dispatch_mod_active = FALSE;
            queue_redraw_hwnd(target);
            return 1;
        }
    }
    return 0;
}

BOOL DestroyAcceleratorTable(HACCEL hAccel) {
    if (!hAccel) return FALSE;
    if (g_active_accel == hAccel) g_active_accel = NULL;
    struct ZP_HACCEL__ *h = (struct ZP_HACCEL__*)hAccel;
    free(h->accels);
    free(h);
    return TRUE;
}

HHOOK SetWindowsHookExA(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId) {
    (void)idHook; (void)lpfn; (void)hmod; (void)dwThreadId;
    return (HHOOK)0x1;
}
BOOL UnhookWindowsHookEx(HHOOK hhk) { (void)hhk; return TRUE; }
LRESULT CallNextHookEx(HHOOK hhk, int nCode, WPARAM wParam, LPARAM lParam) {
    (void)hhk; (void)nCode; (void)wParam; (void)lParam;
    return 0;
}

/* =========================================================================
 * 7. Common Dialogs, Clipboard, Shell & Threading
 * ========================================================================= */
int MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    ensure_gtk();
    HWND candOwner = (hWnd && is_valid_hwnd(hWnd)) ? hWnd : ((g_main_hwnd && is_valid_hwnd(g_main_hwnd)) ? g_main_hwnd : NULL);
    HWND top = get_top_level_hwnd(candOwner);
    GtkWindow *parent = (top && top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) ? GTK_WINDOW(top->gtkWin) : NULL;

    GtkMessageType mtype = GTK_MESSAGE_INFO;
    if (uType & MB_ICONERROR)        mtype = GTK_MESSAGE_ERROR;
    else if (uType & MB_ICONWARNING) mtype = GTK_MESSAGE_WARNING;

    GtkButtonsType btype = GTK_BUTTONS_OK;
    if ((uType & 0x0F) == 0x04)      btype = GTK_BUTTONS_YES_NO;      /* MB_YESNO */
    else if ((uType & 0x0F) == 0x01) btype = GTK_BUTTONS_OK_CANCEL;   /* MB_OKCANCEL */

    GtkWidget *dlg = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                            mtype, btype, "%s", lpCaption ? lpCaption : "ZuPather");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", lpText ? lpText : "");
    BOOL wasEnabled = (top && is_valid_hwnd(top)) ? top->enabled : FALSE;
    if (top && is_valid_hwnd(top)) top->enabled = FALSE;
    g_active_popup_menu_depth++;
    gint resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    gtk_widget_destroy(dlg);
    if (top && is_valid_hwnd(top)) {
        top->enabled = wasEnabled;
        if (top->enabled && top->gtkArea && GTK_IS_WIDGET(top->gtkArea) && gtk_widget_get_can_focus(top->gtkArea)) {
            gtk_widget_grab_focus(top->gtkArea);
        }
    }

    if (resp == GTK_RESPONSE_YES) return 6; /* IDYES */
    if (resp == GTK_RESPONSE_NO)  return 7; /* IDNO */
    if (resp == GTK_RESPONSE_CANCEL) return 2; /* IDCANCEL */
    return 1; /* IDOK */
}

static void add_filters_from_win32_spec(GtkFileChooser *chooser, LPCSTR lpstrFilter, DWORD initFilterIndex) {
    if (!lpstrFilter) return;
    const char *p = lpstrFilter;
    int idx = 1;
    while (*p) {
        const char *label = p;
        p += strlen(label) + 1;
        if (!*p) break;
        const char *pats = p;
        p += strlen(pats) + 1;

        GtkFileFilter *flt = gtk_file_filter_new();
        gtk_file_filter_set_name(flt, label);
        g_object_set_data(G_OBJECT(flt), "zp-filter-idx", (gpointer)(intptr_t)idx);

        char first_ext[32] = {0};
        char copy[512];
        strncpy(copy, pats, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char *saveptr = NULL;
        for (char *tok = strtok_r(copy, ";", &saveptr); tok; tok = strtok_r(NULL, ";", &saveptr)) {
            while (*tok == ' ') tok++;
            if (*tok) {
                gtk_file_filter_add_pattern(flt, tok);
                if (!first_ext[0]) {
                    const char *dot = strrchr(tok, '.');
                    if (dot && dot[1] && dot[1] != '*' && !strchr(dot + 1, '*')) {
                        snprintf(first_ext, sizeof(first_ext), "%s", dot + 1);
                    }
                }
            }
        }
        g_object_set_data_full(G_OBJECT(flt), "zp-filter-ext", strdup(first_ext), free);
        gtk_file_chooser_add_filter(chooser, flt);
        if (initFilterIndex >= 1 && (DWORD)idx == initFilterIndex) {
            gtk_file_chooser_set_filter(chooser, flt);
        }
        idx++;
    }
}

BOOL GetOpenFileNameA(LPOPENFILENAMEA ofn) {
    if (!ofn || !ofn->lpstrFile || ofn->nMaxFile == 0) return FALSE;
    ensure_gtk();
    HWND candOwner = (ofn->hwndOwner && is_valid_hwnd(ofn->hwndOwner))
        ? ofn->hwndOwner
        : ((g_main_hwnd && is_valid_hwnd(g_main_hwnd)) ? g_main_hwnd : NULL);
    HWND top = get_top_level_hwnd(candOwner);
    GtkWindow *parent = (top && is_valid_hwnd(top) && top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) ? GTK_WINDOW(top->gtkWin) : NULL;

    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        ofn->lpstrTitle ? ofn->lpstrTitle : "Open File",
        parent, GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Open", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    if (parent) gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    add_filters_from_win32_spec(GTK_FILE_CHOOSER(dlg), ofn->lpstrFilter, ofn->nFilterIndex);

    BOOL ok = FALSE;
    BOOL wasEnabled = (top && is_valid_hwnd(top)) ? top->enabled : FALSE;
    if (top && is_valid_hwnd(top)) top->enabled = FALSE;
    g_active_popup_menu_depth++;
    gint dlg_resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    if (dlg_resp == GTK_RESPONSE_ACCEPT) {
        GtkFileFilter *sel_flt = gtk_file_chooser_get_filter(GTK_FILE_CHOOSER(dlg));
        if (sel_flt) {
            int fidx = (int)(intptr_t)g_object_get_data(G_OBJECT(sel_flt), "zp-filter-idx");
            if (fidx > 0) ofn->nFilterIndex = (DWORD)fidx;
        }
        gchar *fname = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (fname) {
            strncpy(ofn->lpstrFile, fname, ofn->nMaxFile - 1);
            ofn->lpstrFile[ofn->nMaxFile - 1] = '\0';
            g_free(fname);
            ok = TRUE;
        }
    }
    gtk_widget_destroy(dlg);
    if (top && is_valid_hwnd(top)) {
        top->enabled = wasEnabled;
        if (top->enabled && top->gtkArea && GTK_IS_WIDGET(top->gtkArea) && gtk_widget_get_can_focus(top->gtkArea)) {
            gtk_widget_grab_focus(top->gtkArea);
        }
    }
    return ok;
}

BOOL GetSaveFileNameA(LPOPENFILENAMEA ofn) {
    if (!ofn || !ofn->lpstrFile || ofn->nMaxFile == 0) return FALSE;
    ensure_gtk();
    HWND candOwner = (ofn->hwndOwner && is_valid_hwnd(ofn->hwndOwner))
        ? ofn->hwndOwner
        : ((g_main_hwnd && is_valid_hwnd(g_main_hwnd)) ? g_main_hwnd : NULL);
    HWND top = get_top_level_hwnd(candOwner);
    GtkWindow *parent = (top && is_valid_hwnd(top) && top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) ? GTK_WINDOW(top->gtkWin) : NULL;

    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        ofn->lpstrTitle ? ofn->lpstrTitle : "Save File",
        parent, GTK_FILE_CHOOSER_ACTION_SAVE,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Save", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    if (parent) gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg), (ofn->Flags & OFN_OVERWRITEPROMPT) != 0);
    add_filters_from_win32_spec(GTK_FILE_CHOOSER(dlg), ofn->lpstrFilter, ofn->nFilterIndex);
    if (ofn->lpstrFile[0]) {
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg), ofn->lpstrFile);
    }

    BOOL ok = FALSE;
    BOOL wasEnabled = (top && is_valid_hwnd(top)) ? top->enabled : FALSE;
    if (top && is_valid_hwnd(top)) top->enabled = FALSE;
    g_active_popup_menu_depth++;
    gint dlg_resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    if (dlg_resp == GTK_RESPONSE_ACCEPT) {
        GtkFileFilter *sel_flt = gtk_file_chooser_get_filter(GTK_FILE_CHOOSER(dlg));
        const char *flt_ext = NULL;
        if (sel_flt) {
            int fidx = (int)(intptr_t)g_object_get_data(G_OBJECT(sel_flt), "zp-filter-idx");
            if (fidx > 0) ofn->nFilterIndex = (DWORD)fidx;
            flt_ext = (const char *)g_object_get_data(G_OBJECT(sel_flt), "zp-filter-ext");
        }
        gchar *fname = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (fname) {
            const char *base = strrchr(fname, '/');
            base = base ? base + 1 : fname;
            const char *dot = strrchr(base, '.');
            const char *def_ext = (flt_ext && flt_ext[0]) ? flt_ext : (ofn->lpstrDefExt && ofn->lpstrDefExt[0] ? ofn->lpstrDefExt : NULL);
            if (!dot && def_ext) {
                snprintf(ofn->lpstrFile, ofn->nMaxFile, "%s.%s", fname, def_ext);
            } else {
                strncpy(ofn->lpstrFile, fname, ofn->nMaxFile - 1);
                ofn->lpstrFile[ofn->nMaxFile - 1] = '\0';
            }
            g_free(fname);
            ok = TRUE;
        }
    }
    gtk_widget_destroy(dlg);
    if (top && is_valid_hwnd(top)) {
        top->enabled = wasEnabled;
        if (top->enabled && top->gtkArea && GTK_IS_WIDGET(top->gtkArea) && gtk_widget_get_can_focus(top->gtkArea)) {
            gtk_widget_grab_focus(top->gtkArea);
        }
    }
    return ok;
}

BOOL zp_macos_pick_folder(HWND hwndParent, char *out_path, size_t max_len) {
    if (!out_path || max_len == 0) return FALSE;
    ensure_gtk();
    HWND candOwner = (hwndParent && is_valid_hwnd(hwndParent))
        ? hwndParent
        : ((g_main_hwnd && is_valid_hwnd(g_main_hwnd)) ? g_main_hwnd : NULL);
    HWND top = get_top_level_hwnd(candOwner);
    GtkWindow *parent = (top && is_valid_hwnd(top) && top->gtkWin && GTK_IS_WINDOW(top->gtkWin)) ? GTK_WINDOW(top->gtkWin) : NULL;

    GtkWidget *dlg = gtk_file_chooser_dialog_new(
        "Select Directory",
        parent,
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Select", GTK_RESPONSE_ACCEPT,
        NULL
    );
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    if (parent) gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);

    BOOL picked = FALSE;
    BOOL wasEnabled = (top && is_valid_hwnd(top)) ? top->enabled : FALSE;
    if (top && is_valid_hwnd(top)) top->enabled = FALSE;
    g_active_popup_menu_depth++;
    gint dlg_resp = gtk_dialog_run(GTK_DIALOG(dlg));
    if (g_active_popup_menu_depth > 0) g_active_popup_menu_depth--;
    if (dlg_resp == GTK_RESPONSE_ACCEPT) {
        char *folder = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (folder) {
            strncpy(out_path, folder, max_len - 1);
            out_path[max_len - 1] = '\0';
            g_free(folder);
            picked = TRUE;
        }
    }
    gtk_widget_destroy(dlg);
    if (top && is_valid_hwnd(top)) {
        top->enabled = wasEnabled;
        if (top->enabled && top->gtkArea && GTK_IS_WIDGET(top->gtkArea) && gtk_widget_get_can_focus(top->gtkArea)) {
            gtk_widget_grab_focus(top->gtkArea);
        }
    }
    return picked;
}

static char *g_clipboard_buf = NULL;

BOOL OpenClipboard(HWND hWndNewOwner) {
    (void)hWndNewOwner;
    ensure_gtk();
    return TRUE;
}

BOOL CloseClipboard(void) { return TRUE; }

BOOL zp_linux_set_clipboard_text(const char *text) {
    if (!text) return FALSE;
    ensure_gtk();
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!cb) return FALSE;
    gtk_clipboard_set_text(cb, text, -1);
    gtk_clipboard_store(cb);
    return TRUE;
}

HANDLE GetClipboardData(UINT uFormat) {
    (void)uFormat;
    ensure_gtk();
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!cb) return NULL;
    gchar *txt = gtk_clipboard_wait_for_text(cb);
    if (!txt) return NULL;
    if (g_clipboard_buf) { free(g_clipboard_buf); g_clipboard_buf = NULL; }
    g_clipboard_buf = strdup(txt);
    g_free(txt);
    return (HANDLE)g_clipboard_buf;
}

BOOL ShellExecuteA(HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile, LPCSTR lpParameters, LPCSTR lpDirectory, INT nShowCmd) {
    (void)hwnd; (void)lpOperation; (void)lpParameters; (void)lpDirectory; (void)nShowCmd;
    if (!lpFile || !lpFile[0]) return FALSE;
    gchar *argv[] = { "xdg-open", (gchar*)lpFile, NULL };
    return g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL) ? TRUE : FALSE;
}

typedef struct {
    LPTHREAD_START_ROUTINE fn;
    LPVOID                 arg;
} ZP_ThreadStartArgs;

typedef struct {
    pthread_t              thread;
    BOOL                   joined;
} ZP_ThreadHandle;

static void* zp_posix_thread_entry(void *arg) {
    ZP_ThreadStartArgs *sa = (ZP_ThreadStartArgs*)arg;
    LPTHREAD_START_ROUTINE fn = sa ? sa->fn : NULL;
    LPVOID param = sa ? sa->arg : NULL;
    free(sa);
    DWORD ret = fn ? fn(param) : 0;
    return (void*)(intptr_t)ret;
}

HANDLE CreateThread(void *lpThreadAttributes, size_t dwStackSize, LPTHREAD_START_ROUTINE lpStartAddress,
                    LPVOID lpParameter, DWORD dwCreationFlags, LPDWORD lpThreadId) {
    (void)lpThreadAttributes; (void)dwStackSize; (void)dwCreationFlags;
    if (!lpStartAddress) return NULL;
    ZP_ThreadStartArgs *sa = (ZP_ThreadStartArgs*)calloc(1, sizeof(ZP_ThreadStartArgs));
    ZP_ThreadHandle *th = (ZP_ThreadHandle*)calloc(1, sizeof(ZP_ThreadHandle));
    if (!sa || !th) {
        free(sa);
        free(th);
        return NULL;
    }
    sa->fn = lpStartAddress;
    sa->arg = lpParameter;
    if (pthread_create(&th->thread, NULL, zp_posix_thread_entry, sa) != 0) {
        free(sa);
        free(th);
        return NULL;
    }
    if (lpThreadId) *lpThreadId = (DWORD)(uintptr_t)th->thread;
    return (HANDLE)th;
}

DWORD WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    (void)dwMilliseconds;
    ZP_ThreadHandle *th = (ZP_ThreadHandle*)hHandle;
    if (th && !th->joined) {
        pthread_join(th->thread, NULL);
        th->joined = TRUE;
    }
    return 0;
}

BOOL CloseHandle(HANDLE hObject) {
    ZP_ThreadHandle *th = (ZP_ThreadHandle*)hObject;
    if (th) {
        if (!th->joined) pthread_detach(th->thread);
        free(th);
    }
    return TRUE;
}

HRESULT CoInitialize(LPVOID pvReserved) { (void)pvReserved; return S_OK; }
HRESULT CoInitializeEx(LPVOID pvReserved, DWORD dwCoInit) { (void)pvReserved; (void)dwCoInit; return S_OK; }
void CoUninitialize(void) {}

DWORD GetLastError(void) { return g_last_error; }
void SetLastError(DWORD dwErrCode) { g_last_error = dwErrCode; }
DWORD GetCurrentThreadId(void) { return (DWORD)(uintptr_t)pthread_self(); }

int WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar,
                        LPSTR lpMultiByteStr, int cbMultiByte, LPCCH lpDefaultChar, LPBOOL lpUsedDefaultChar) {
    (void)CodePage; (void)dwFlags; (void)lpDefaultChar; (void)lpUsedDefaultChar;
    if (!lpWideCharStr) return 0;
    int len = (cchWideChar < 0) ? (int)wcslen(lpWideCharStr) + 1 : cchWideChar;
    if (!lpMultiByteStr || cbMultiByte == 0) return len * 4;
    int written = 0;
    for (int i = 0; i < len && written < cbMultiByte; ++i) {
        uint32_t wc = (uint32_t)lpWideCharStr[i];
        if (wc < 0x80) {
            lpMultiByteStr[written++] = (char)wc;
        } else if (wc < 0x800 && written + 2 <= cbMultiByte) {
            lpMultiByteStr[written++] = (char)(0xC0 | (wc >> 6));
            lpMultiByteStr[written++] = (char)(0x80 | (wc & 0x3F));
        } else if (written + 3 <= cbMultiByte) {
            lpMultiByteStr[written++] = (char)(0xE0 | (wc >> 12));
            lpMultiByteStr[written++] = (char)(0x80 | ((wc >> 6) & 0x3F));
            lpMultiByteStr[written++] = (char)(0x80 | (wc & 0x3F));
        }
        if (cchWideChar < 0 && wc == 0) break;
    }
    return written;
}

int MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, int cbMultiByte,
                        LPWSTR lpWideCharStr, int cchWideChar) {
    (void)CodePage; (void)dwFlags;
    if (!lpMultiByteStr) return 0;
    int len = (cbMultiByte < 0) ? (int)strlen(lpMultiByteStr) + 1 : cbMultiByte;
    if (!lpWideCharStr || cchWideChar == 0) return len;
    int written = 0;
    const unsigned char *s = (const unsigned char*)lpMultiByteStr;
    for (int i = 0; i < len && written < cchWideChar; ) {
        unsigned char c = s[i];
        uint32_t cp = c;
        int adv = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < len) {
            cp = ((uint32_t)(c & 0x1F) << 6) | (s[i + 1] & 0x3F);
            adv = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < len) {
            cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F);
            adv = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < len) {
            cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(s[i + 1] & 0x3F) << 12) |
                 ((uint32_t)(s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F);
            adv = 4;
        }
        lpWideCharStr[written++] = (wchar_t)cp;
        i += adv;
        if (cbMultiByte < 0 && c == 0) break;
    }
    return written;
}

/* =========================================================================
 * 8. Linux Desktop Launcher Integration & Entry Point (main -> WinMain)
 * ========================================================================= */
static void zp_linux_mkdir_p(const char *dir) {
    if (!dir || !dir[0]) return;
    char tmp[1280];
    snprintf(tmp, sizeof(tmp), "%s", dir);
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static void zp_linux_copy_bin(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return; }
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
    fclose(in);
    fclose(out);
}

static void zp_linux_install_desktop_shortcut(void) {
    const char *home = getenv("HOME");
    const char *appimage = getenv("APPIMAGE");
    const char *appdir = getenv("APPDIR");
    if (!home || !home[0] || !appimage || !appimage[0]) return;
    if (strncmp(appimage, "/tmp/", 5) == 0) return; /* Do not register temp test runs */
    if (access(appimage, X_OK) != 0) return;

    char dir_path[1024];
    snprintf(dir_path, sizeof(dir_path), "%s", appimage);
    char *sl = strrchr(dir_path, '/');
    if (sl) *sl = '\0';
    else strcpy(dir_path, ".");

    char app_dir[1152], icon_dir[1152], desk_file[1280], inst_ico[1280];
    snprintf(app_dir, sizeof(app_dir), "%s/.local/share/applications", home);
    snprintf(icon_dir, sizeof(icon_dir), "%s/.local/share/icons/hicolor/256x256/apps", home);
    zp_linux_mkdir_p(app_dir);
    zp_linux_mkdir_p(icon_dir);

    snprintf(inst_ico, sizeof(inst_ico), "%s/zupather.png", icon_dir);
    if (appdir && appdir[0]) {
        char src_ico[1280];
        snprintf(src_ico, sizeof(src_ico), "%s/zupather.png", appdir);
        struct stat st;
        if (stat(src_ico, &st) == 0 && S_ISREG(st.st_mode)) {
            zp_linux_copy_bin(src_ico, inst_ico);
        }
    }

    int fuse_ok = (access("/dev/fuse", R_OK | W_OK) == 0);
    struct stat ico_st;
    bool has_ico = (stat(inst_ico, &ico_st) == 0 && S_ISREG(ico_st.st_mode));
    snprintf(desk_file, sizeof(desk_file), "%s/zupather.desktop", app_dir);
    FILE *df = fopen(desk_file, "w");
    if (df) {
        fprintf(df,
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=ZuPather\n"
                "Comment=High-Precision Vector Path Editor & Level Asset Composer for Zuma Deluxe / ZuCompleluxe\n"
                "Exec=%s\"%s\"\n"
                "Path=%s\n"
                "Icon=%s\n"
                "Terminal=false\n"
                "Categories=Graphics;2DGraphics;VectorGraphics;Development;\n"
                "StartupNotify=true\n",
                fuse_ok ? "" : "env APPIMAGE_EXTRACT_AND_RUN=1 ",
                appimage,
                dir_path,
                has_ico ? inst_ico : "applications-graphics");
        fclose(df);
        chmod(desk_file, 0755);
    }
}

extern int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow);
extern void load_zuma_config(void);
extern bool zupather_show_crash_report_from_file(const char *log_path);

int main(int argc, char **argv) {
    g_gtk_inited = gtk_init_check(&argc, &argv);
    if (argc >= 3 && strcmp(argv[1], "--crash-report") == 0) {
        load_zuma_config();
        zupather_show_crash_report_from_file(argv[2]);
        return 0;
    }
    zp_linux_install_desktop_shortcut();
    return WinMain(NULL, NULL, (LPSTR)"", SW_SHOWNORMAL);
}

#endif /* __linux__ */
