#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include "../common/win32_posix_shim.h"

#ifndef THEME_DARK
#define THEME_DARK 1
#endif
extern int g_current_theme;

/* =========================================================================
 * 1. Window Class Registry & Menu Structure
 * ========================================================================= */
typedef struct {
    char    className[64];
    WNDPROC lpfnWndProc;
    HICON   hIcon;
    HICON   hIconSm;
} ZP_ClassEntry;

static ZP_ClassEntry g_class_table[32];
static int           g_class_count = 0;

typedef struct {
    UINT     flags;
    UINT_PTR id;
    char     text[128];
    char     shortcut[64];
    HMENU    subMenu;
} ZP_MenuItem;

struct ZP_HMENU__ {
    ZP_MenuItem *items;
    int          count;
    int          capacity;
};

/* =========================================================================
 * 2. Internal HWND Definition
 * ========================================================================= */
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
    HMENU       hMenu;
    int         idCtrl;

    /* Top-level Cocoa binding */
    NSWindow   *nsWindow;
    NSView     *nsView;
    NSView     *menuBarView;
    HDC         hdcMem;
    HBITMAP     hbmpMem;

    /* Control specific state */
    int         checkState;
    char      **listItems;
    ULONG_PTR  *itemDatas;
    int         listCount;
    int         listCap;
    int         selIndex;
    int         topIndex;
    int         itemHeight;
    int         hoverIndex;

    /* Status bar parts */
    int         statusPartCount;
    int         statusRightEdges[16];
    char        statusTexts[16][128];

    /* Single-line Edit state */
    int         editCursor;

    /* Window properties (SetPropA / GetPropA / RemovePropA) */
    char        propNames[16][48];
    HANDLE      propValues[16];
    int         propCount;
    id          winDelegate;
};

/* Global Window Management */
static HWND g_main_hwnd = NULL;
static HWND g_focus_hwnd = NULL;
static HWND g_capture_hwnd = NULL;
static POINT g_cursor_pos = { 0, 0 };
static HACCEL g_active_accel = NULL;
static BOOL s_has_pending_key_msg = FALSE;
static MSG s_pending_key_msg;
static BOOL s_key_down[256];
static NSEventModifierFlags s_active_mods = 0;
static BOOL s_in_refresh_menu = FALSE;

#define ZP_MACOS_MENUBAR_H 26

static NSEventModifierFlags zp_macos_relevant_mods(NSEventModifierFlags f) {
    return f & (NSEventModifierFlagShift | NSEventModifierFlagControl |
                NSEventModifierFlagOption | NSEventModifierFlagCommand);
}

static void zp_macos_reset_input_state(void) {
    memset(s_key_down, 0, sizeof(s_key_down));
    s_active_mods = 0;
}

#define ZP_MAX_VALID_HWNDS 512
static HWND g_valid_hwnds[ZP_MAX_VALID_HWNDS];
static int  g_valid_hwnd_count = 0;

static void zp_register_hwnd(HWND h) {
    if (!h) return;
    for (int i = 0; i < g_valid_hwnd_count; ++i) {
        if (g_valid_hwnds[i] == h) return;
    }
    if (g_valid_hwnd_count < ZP_MAX_VALID_HWNDS) {
        g_valid_hwnds[g_valid_hwnd_count++] = h;
    }
}

static void zp_unregister_hwnd(HWND h) {
    if (!h) return;
    for (int i = 0; i < g_valid_hwnd_count; ++i) {
        if (g_valid_hwnds[i] == h) {
            g_valid_hwnds[i] = g_valid_hwnds[--g_valid_hwnd_count];
            return;
        }
    }
}

static BOOL zp_is_valid_hwnd(HWND h) {
    if (!h) return FALSE;
    for (int i = 0; i < g_valid_hwnd_count; ++i) {
        if (g_valid_hwnds[i] == h) return TRUE;
    }
    return FALSE;
}

typedef struct {
    HWND     hwnd;
    UINT_PTR id;
    NSTimer *timer;
} ZP_MacTimer;

#define ZP_MAX_MAC_TIMERS 64
static ZP_MacTimer g_mac_timers[ZP_MAX_MAC_TIMERS];

static void zp_purge_timers_for_hwnd(HWND hWnd) {
    for (int i = 0; i < ZP_MAX_MAC_TIMERS; ++i) {
        if (g_mac_timers[i].timer && (!hWnd || g_mac_timers[i].hwnd == hWnd)) {
            NSTimer *t = g_mac_timers[i].timer;
            g_mac_timers[i].hwnd = NULL;
            g_mac_timers[i].id = 0;
            g_mac_timers[i].timer = nil;
            [t invalidate];
            [t release];
        }
    }
}

static CGFloat zp_primary_screen_height(void) {
    NSArray<NSScreen *> *screens = [NSScreen screens];
    if (screens.count > 0) return screens[0].frame.size.height;
    NSScreen *mainScr = [NSScreen mainScreen];
    return mainScr ? mainScr.frame.size.height : 1080.0;
}

static POINT zp_macos_screen_cursor_pos(void) {
    NSPoint loc = [NSEvent mouseLocation];
    CGFloat sh = zp_primary_screen_height();
    POINT pt;
    pt.x = (LONG)loc.x;
    pt.y = (LONG)(sh - loc.y);
    return pt;
}

static void zp_macos_window_content_origin_screen(HWND hWnd, int *out_x, int *out_y) {
    int ox = 0, oy = 0;
    HWND cur = hWnd;
    while (cur && !cur->nsWindow && cur->parent) {
        ox += cur->x;
        oy += cur->y;
        cur = cur->parent;
    }
    if (cur && cur->nsWindow) {
        NSView *cv = cur->nsView ? cur->nsView : [cur->nsWindow contentView];
        NSRect winRect = cv ? [cv convertRect:cv.bounds toView:nil] : [cur->nsWindow frame];
        NSRect r = cv ? [cur->nsWindow convertRectToScreen:winRect] : winRect;
        CGFloat sh = zp_primary_screen_height();
        ox += (int)r.origin.x;
        oy += (int)(sh - (r.origin.y + r.size.height));
    } else if (cur) {
        ox += cur->x;
        oy += cur->y;
    }
    if (out_x) *out_x = ox;
    if (out_y) *out_y = oy;
}

static void zp_macos_apply_window_appearance(NSWindow *win) {
    if (!win) return;
    if (@available(macOS 10.14, *)) {
        BOOL dark = (g_current_theme == THEME_DARK);
        NSAppearanceName name = dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
        NSAppearance *app = [NSAppearance appearanceNamed:name];
        if (app) [win setAppearance:app];
    }
}

static void zp_macos_clean_menu_title(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && src[i] != '\t' && j + 1 < cap; ++i) {
        if (src[i] == '&') {
            if (src[i + 1] == '&') {
                dst[j++] = '&';
                i++;
            }
            continue;
        }
        dst[j++] = src[i];
    }
    while (j > 0 && dst[j - 1] == ' ') j--;
    dst[j] = '\0';
}

static void zp_macos_sync_listbox_top(HWND lb) {
    if (!lb || lb->selIndex < 0) return;
    int ih = (lb->itemHeight > 0) ? lb->itemHeight : 18;
    int vis = (lb->h - 4) / ih;
    if (vis < 1) vis = 1;
    if (lb->selIndex < lb->topIndex) lb->topIndex = lb->selIndex;
    else if (lb->selIndex >= lb->topIndex + vis) lb->topIndex = lb->selIndex - vis + 1;
    int maxTop = lb->listCount - vis;
    if (maxTop < 0) maxTop = 0;
    if (lb->topIndex > maxTop) lb->topIndex = maxTop;
    if (lb->topIndex < 0) lb->topIndex = 0;
}

#ifndef VK_OEM_PERIOD
#define VK_OEM_PERIOD 0xBE
#endif

static NSMenu* build_nsmenu_from_zp(HMENU hMenu, HWND hwndTarget);

static int zp_macos_vk_from_event(NSEvent *event) {
    unsigned short keyCode = event.keyCode;
    switch (keyCode) {
        /* Letters (hardware ANSI key codes, independent of Option/dead keys) */
        case kVK_ANSI_A: return 'A';
        case kVK_ANSI_B: return 'B';
        case kVK_ANSI_C: return 'C';
        case kVK_ANSI_D: return 'D';
        case kVK_ANSI_E: return 'E';
        case kVK_ANSI_F: return 'F';
        case kVK_ANSI_G: return 'G';
        case kVK_ANSI_H: return 'H';
        case kVK_ANSI_I: return 'I';
        case kVK_ANSI_J: return 'J';
        case kVK_ANSI_K: return 'K';
        case kVK_ANSI_L: return 'L';
        case kVK_ANSI_M: return 'M';
        case kVK_ANSI_N: return 'N';
        case kVK_ANSI_O: return 'O';
        case kVK_ANSI_P: return 'P';
        case kVK_ANSI_Q: return 'Q';
        case kVK_ANSI_R: return 'R';
        case kVK_ANSI_S: return 'S';
        case kVK_ANSI_T: return 'T';
        case kVK_ANSI_U: return 'U';
        case kVK_ANSI_V: return 'V';
        case kVK_ANSI_W: return 'W';
        case kVK_ANSI_X: return 'X';
        case kVK_ANSI_Y: return 'Y';
        case kVK_ANSI_Z: return 'Z';

        /* Top-row digits */
        case kVK_ANSI_0: return '0';
        case kVK_ANSI_1: return '1';
        case kVK_ANSI_2: return '2';
        case kVK_ANSI_3: return '3';
        case kVK_ANSI_4: return '4';
        case kVK_ANSI_5: return '5';
        case kVK_ANSI_6: return '6';
        case kVK_ANSI_7: return '7';
        case kVK_ANSI_8: return '8';
        case kVK_ANSI_9: return '9';

        /* Numpad */
        case kVK_ANSI_Keypad0: return '0';
        case kVK_ANSI_Keypad1: return '1';
        case kVK_ANSI_Keypad2: return '2';
        case kVK_ANSI_Keypad3: return '3';
        case kVK_ANSI_Keypad4: return '4';
        case kVK_ANSI_Keypad5: return '5';
        case kVK_ANSI_Keypad6: return '6';
        case kVK_ANSI_Keypad7: return '7';
        case kVK_ANSI_Keypad8: return '8';
        case kVK_ANSI_Keypad9: return '9';
        case kVK_ANSI_KeypadPlus:  return VK_ADD;
        case kVK_ANSI_KeypadMinus: return VK_SUBTRACT;
        case kVK_ANSI_KeypadEnter: return VK_RETURN;

        /* Editing & navigation */
        case kVK_Delete:        return VK_BACK;
        case kVK_ForwardDelete: return VK_DELETE;
        case kVK_Tab:           return VK_TAB;
        case kVK_Return:        return VK_RETURN;
        case kVK_Escape:        return VK_ESCAPE;
        case kVK_Space:         return VK_SPACE;
        case kVK_LeftArrow:     return VK_LEFT;
        case kVK_RightArrow:    return VK_RIGHT;
        case kVK_UpArrow:       return VK_UP;
        case kVK_DownArrow:     return VK_DOWN;
        case kVK_Home:          return VK_HOME;
        case kVK_End:           return VK_END;
        case kVK_PageUp:        return VK_PRIOR;
        case kVK_PageDown:      return VK_NEXT;
        case kVK_Help:          return VK_INSERT;

        /* Function keys */
        case kVK_F1:  return VK_F1;
        case kVK_F2:  return VK_F2;
        case kVK_F3:  return VK_F3;
        case kVK_F4:  return VK_F4;
        case kVK_F5:  return VK_F5;
        case kVK_F6:  return VK_F6;
        case kVK_F7:  return VK_F7;
        case kVK_F8:  return VK_F8;
        case kVK_F9:  return VK_F9;
        case kVK_F10: return VK_F10;
        case kVK_F11: return VK_F11;
        case kVK_F12: return VK_F12;

        /* Punctuation / OEM */
        case kVK_ANSI_Equal:        return VK_OEM_PLUS;
        case kVK_ANSI_Minus:        return VK_OEM_MINUS;
        case kVK_ANSI_Comma:        return VK_OEM_COMMA;
        case kVK_ANSI_Period:       return VK_OEM_PERIOD;
        case kVK_ANSI_LeftBracket:  return VK_OEM_4;
        case kVK_ANSI_RightBracket: return VK_OEM_6;
        case kVK_ANSI_Slash:        return VK_OEM_2;
        case kVK_ANSI_Backslash:    return VK_OEM_5;
        case kVK_ANSI_Grave:        return VK_OEM_3;
        case kVK_ANSI_Semicolon:    return VK_OEM_1;
        case kVK_ANSI_Quote:        return VK_OEM_7;
        default: break;
    }
    NSString *chars = event.charactersIgnoringModifiers;
    if (chars.length > 0) {
        unichar ch = [chars characterAtIndex:0];
        if (ch >= 'a' && ch <= 'z') return 'A' + (int)(ch - 'a');
        if (ch >= 'A' && ch <= 'Z') return (int)ch;
        if (ch >= '0' && ch <= '9') return (int)ch;
        if (ch == ',') return VK_OEM_COMMA;
        if (ch == '.') return VK_OEM_PERIOD;
        if (ch == '+' || ch == '=') return VK_OEM_PLUS;
        if (ch == '-' || ch == '_') return VK_OEM_MINUS;
        if (ch == '[') return VK_OEM_4;
        if (ch == ']') return VK_OEM_6;
        if (ch == ';') return VK_OEM_1;
        if (ch == '/') return VK_OEM_2;
        if (ch == '`') return VK_OEM_3;
        if (ch == '\\') return VK_OEM_5;
        if (ch == '\'') return VK_OEM_7;
    }
    return 0;
}

static WPARAM zp_macos_mouse_wparam(NSEvent *event, BOOL includeLBtn) {
    NSEventModifierFlags mods = zp_macos_relevant_mods(event.modifierFlags);
    s_active_mods = mods;
    NSUInteger btns = [NSEvent pressedMouseButtons];
    WPARAM wp = 0;
    if (includeLBtn || (btns & 1)) wp |= MK_LBUTTON;
    if (btns & 2) wp |= MK_RBUTTON;
    if (mods & NSEventModifierFlagShift) wp |= MK_SHIFT;
    if (mods & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) wp |= MK_CONTROL;
    return wp;
}

#ifndef SS_NOTIFY
#define SS_NOTIFY 0x00000100L
#endif

static HWND zp_macos_hit_test_child_tree(HWND parent, int local_x, int local_y,
                                         BOOL requireEnabled, int *out_lx, int *out_ly) {
    if (!parent) return NULL;
    for (int i = parent->childCount - 1; i >= 0; --i) {
        HWND c = parent->children[i];
        if (!c || !c->visible) continue;
        if (requireEnabled && !c->enabled) continue;
        if (c->w <= 0 || c->h <= 0) continue;
        if (local_x < c->x || local_x >= c->x + c->w ||
            local_y < c->y || local_y >= c->y + c->h) {
            continue;
        }
        int cx = local_x - c->x;
        int cy = local_y - c->y;
        int sub_x = cx, sub_y = cy;
        HWND deep = zp_macos_hit_test_child_tree(c, cx, cy, requireEnabled, &sub_x, &sub_y);
        if (deep) {
            if (out_lx) *out_lx = sub_x;
            if (out_ly) *out_ly = sub_y;
            return deep;
        }
        if (strcasecmp(c->className, "Static") == 0 && !(c->style & SS_NOTIFY)) {
            continue;
        }
        if (out_lx) *out_lx = cx;
        if (out_ly) *out_ly = cy;
        return c;
    }
    return NULL;
}

static BOOL zp_macos_clear_listbox_hover(HWND parent, HWND except) {
    if (!parent) return FALSE;
    BOOL changed = FALSE;
    for (int i = 0; i < parent->childCount; ++i) {
        HWND c = parent->children[i];
        if (!c) continue;
        if (strcasecmp(c->className, "ListBox") == 0 && c != except && c->hoverIndex != -1) {
            c->hoverIndex = -1;
            changed = TRUE;
        }
        if (c->childCount > 0 && zp_macos_clear_listbox_hover(c, except)) {
            changed = TRUE;
        }
    }
    return changed;
}

/* In-window Menu Bar View (matches ZuCompleluxe / ZuLauncher visual parity) */
@interface ZPMenuBarView : NSView {
@public
    HWND hwndOwner;
    int  hoverIdx;
    int  activeIdx;
    NSTrackingArea *trackingArea;
}
@end

@implementation ZPMenuBarView

- (BOOL)isFlipped {
    return YES;
}

- (void)dealloc {
    if (trackingArea) {
        [self removeTrackingArea:trackingArea];
        [trackingArea release];
        trackingArea = nil;
    }
    [super dealloc];
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (trackingArea) {
        [self removeTrackingArea:trackingArea];
        [trackingArea release];
        trackingArea = nil;
    }
    NSTrackingAreaOptions opts = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                 NSTrackingActiveAlways | NSTrackingInVisibleRect;
    trackingArea = [[NSTrackingArea alloc] initWithRect:self.bounds options:opts owner:self userInfo:nil];
    [self addTrackingArea:trackingArea];
}

- (NSDictionary *)tabTextAttributes {
    BOOL dark = (g_current_theme == THEME_DARK);
    NSColor *fg = dark ? [NSColor colorWithCalibratedRed:226/255.0 green:232/255.0 blue:240/255.0 alpha:1.0]
                       : [NSColor colorWithCalibratedRed:30/255.0 green:36/255.0 blue:48/255.0 alpha:1.0];
    NSFont *font;
    if (@available(macOS 10.11, *)) {
        font = [NSFont systemFontOfSize:12.5 weight:NSFontWeightMedium];
    } else {
        font = [NSFont systemFontOfSize:12.5];
    }
    return @{ NSFontAttributeName: font, NSForegroundColorAttributeName: fg };
}

- (int)hitTestTabAtPoint:(NSPoint)p outOriginX:(CGFloat *)outX outWidth:(CGFloat *)outW {
    if (!hwndOwner || !hwndOwner->hMenu) return -1;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__ *)hwndOwner->hMenu;
    NSDictionary *attrs = [self tabTextAttributes];
    CGFloat x = 6.0;
    for (int i = 0; i < m->count; ++i) {
        char clean[128];
        zp_macos_clean_menu_title(m->items[i].text, clean, sizeof(clean));
        NSString *title = [NSString stringWithUTF8String:clean];
        if (!title) title = @"";
        NSSize sz = [title sizeWithAttributes:attrs];
        CGFloat w = ceil(sz.width) + 20.0;
        if (p.x >= x && p.x < x + w && p.y >= 0 && p.y <= self.bounds.size.height) {
            if (outX) *outX = x;
            if (outW) *outW = w;
            return i;
        }
        x += w + 2.0;
    }
    return -1;
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    BOOL dark = (g_current_theme == THEME_DARK);
    NSColor *bg = dark ? [NSColor colorWithCalibratedRed:32/255.0 green:35/255.0 blue:42/255.0 alpha:1.0]
                       : [NSColor colorWithCalibratedRed:243/255.0 green:245/255.0 blue:248/255.0 alpha:1.0];
    NSColor *bd = dark ? [NSColor colorWithCalibratedRed:52/255.0 green:58/255.0 blue:70/255.0 alpha:1.0]
                       : [NSColor colorWithCalibratedRed:208/255.0 green:215/255.0 blue:226/255.0 alpha:1.0];
    NSColor *hoverBg = dark ? [NSColor colorWithCalibratedRed:46/255.0 green:52/255.0 blue:64/255.0 alpha:1.0]
                            : [NSColor colorWithCalibratedRed:228/255.0 green:233/255.0 blue:242/255.0 alpha:1.0];
    NSColor *activeBg = dark ? [NSColor colorWithCalibratedRed:52/255.0 green:61/255.0 blue:78/255.0 alpha:1.0]
                             : [NSColor colorWithCalibratedRed:220/255.0 green:230/255.0 blue:246/255.0 alpha:1.0];
    NSColor *activeBd = dark ? [NSColor colorWithCalibratedRed:96/255.0 green:165/255.0 blue:250/255.0 alpha:1.0]
                             : [NSColor colorWithCalibratedRed:59/255.0 green:130/255.0 blue:246/255.0 alpha:1.0];

    [bg setFill];
    NSRectFill(self.bounds);

    [bd setFill];
    NSRectFill(NSMakeRect(0, self.bounds.size.height - 1.0, self.bounds.size.width, 1.0));

    if (!hwndOwner || !hwndOwner->hMenu) return;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__ *)hwndOwner->hMenu;
    NSDictionary *attrs = [self tabTextAttributes];
    CGFloat x = 6.0;
    for (int i = 0; i < m->count; ++i) {
        char clean[128];
        zp_macos_clean_menu_title(m->items[i].text, clean, sizeof(clean));
        NSString *title = [NSString stringWithUTF8String:clean];
        if (!title) title = @"";
        NSSize sz = [title sizeWithAttributes:attrs];
        CGFloat w = ceil(sz.width) + 20.0;
        NSRect tabRect = NSMakeRect(x, 2.0, w, ZP_MACOS_MENUBAR_H - 5.0);

        if (i == activeIdx) {
            NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:tabRect xRadius:4.0 yRadius:4.0];
            [activeBg setFill];
            [path fill];
            [activeBd setStroke];
            [path setLineWidth:1.0];
            [path stroke];
        } else if (i == hoverIdx) {
            NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:tabRect xRadius:4.0 yRadius:4.0];
            [hoverBg setFill];
            [path fill];
        }

        CGFloat ty = tabRect.origin.y + (tabRect.size.height - sz.height) * 0.5;
        [title drawAtPoint:NSMakePoint(x + 10.0, ty) withAttributes:attrs];
        x += w + 2.0;
    }
}

- (void)mouseMoved:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    int idx = [self hitTestTabAtPoint:p outOriginX:NULL outWidth:NULL];
    if (idx != hoverIdx) {
        hoverIdx = idx;
        [self setNeedsDisplay:YES];
    }
}

- (void)mouseExited:(NSEvent *)event {
    (void)event;
    if (hoverIdx != -1) {
        hoverIdx = -1;
        [self setNeedsDisplay:YES];
    }
}

- (void)mouseDown:(NSEvent *)event {
    if (!hwndOwner || !hwndOwner->hMenu) return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    CGFloat tabX = 0;
    int idx = [self hitTestTabAtPoint:p outOriginX:&tabX outWidth:NULL];
    if (idx < 0) return;

    struct ZP_HMENU__ *m = (struct ZP_HMENU__ *)hwndOwner->hMenu;
    if (idx >= m->count || !m->items[idx].subMenu) return;

    activeIdx = idx;
    [self setNeedsDisplay:YES];

    NSMenu *sub = build_nsmenu_from_zp(m->items[idx].subMenu, hwndOwner);
    if (sub) {
        [sub popUpMenuPositioningItem:nil
                           atLocation:NSMakePoint(tabX, ZP_MACOS_MENUBAR_H)
                               inView:self];
        [sub release];
    }

    activeIdx = -1;
    hoverIdx = -1;
    [self setNeedsDisplay:YES];
    if (hwndOwner && zp_is_valid_hwnd(hwndOwner) && hwndOwner->nsWindow && hwndOwner->nsView) {
        [hwndOwner->nsWindow makeFirstResponder:hwndOwner->nsView];
    }
}

@end

@interface ZPContainerView : NSView {
@public
    NSView *menuBarView;
    NSView *clientView;
}
@end

@implementation ZPContainerView

- (BOOL)isFlipped {
    return YES;
}

- (void)resizeSubviewsWithOldSize:(NSSize)oldSize {
    (void)oldSize;
    CGFloat w = self.bounds.size.width;
    CGFloat h = self.bounds.size.height;
    CGFloat mbH = menuBarView ? ZP_MACOS_MENUBAR_H : 0.0;
    if (menuBarView) {
        [menuBarView setFrame:NSMakeRect(0, 0, w, mbH)];
    }
    if (clientView) {
        CGFloat ch = h - mbH;
        if (ch < 1.0) ch = 1.0;
        [clientView setFrame:NSMakeRect(0, mbH, w, ch)];
    }
}

@end

/* Cocoa Application View Wrapper */
@interface ZPContentView : NSView <NSTextInputClient> {
@public
    HWND hwndOwner;
}
- (void)ensureBackingStore;
- (void)updateWindowSize;
@end

@implementation ZPContentView

static int s_active_cb_selected_index = -1;

- (void)onComboBoxMenuItemSelected:(NSMenuItem *)sender {
    s_active_cb_selected_index = (int)[sender tag];
}

- (BOOL)isFlipped {
    return YES; /* Top-down coordinates */
}

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (void)resizeWithOldSuperviewSize:(NSSize)oldSize {
    [super resizeWithOldSuperviewSize:oldSize];
    [self updateWindowSize];
}

- (void)viewDidEndLiveResize {
    [super viewDidEndLiveResize];
    [self updateWindowSize];
}

- (void)ensureBackingStore {
    if (!hwndOwner) return;
    NSSize sz = self.bounds.size;
    int new_w = (int)sz.width;
    int new_h = (int)sz.height;
    if (new_w <= 0 || new_h <= 0) return;
    if (new_w == hwndOwner->w && new_h == hwndOwner->h && hwndOwner->hdcMem) return;

    hwndOwner->w = new_w;
    hwndOwner->h = new_h;

    if (hwndOwner->hbmpMem) { DeleteObject(hwndOwner->hbmpMem); hwndOwner->hbmpMem = NULL; }
    if (hwndOwner->hdcMem)  { DeleteDC(hwndOwner->hdcMem); hwndOwner->hdcMem = NULL; }

    hwndOwner->hdcMem = CreateCompatibleDC(NULL);
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = new_w;
    bmi.bmiHeader.biHeight = -new_h; /* Top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    hwndOwner->hbmpMem = CreateDIBSection(hwndOwner->hdcMem, &bmi, 0, &bits, NULL, 0);
    SelectObject(hwndOwner->hdcMem, hwndOwner->hbmpMem);
}

- (void)updateWindowSize {
    if (!hwndOwner) return;
    [self ensureBackingStore];
    if (hwndOwner->wndProc && hwndOwner->w > 0 && hwndOwner->h > 0) {
        hwndOwner->wndProc(hwndOwner, WM_SIZE, SIZE_RESTORED, MAKELPARAM(hwndOwner->w, hwndOwner->h));
    }
    [self setNeedsDisplay:YES];
}

static void zp_macos_paint_child_tree(HWND parent, HDC hdc) {
    if (!parent || !hdc) return;
    for (int i = 0; i < parent->childCount; ++i) {
        HWND child = parent->children[i];
        if (!child || !child->visible || child->w <= 0 || child->h <= 0) continue;

        zp_macos_hdc_push_origin(hdc, child->x, child->y, child->w, child->h);
        RECT rcChild = { 0, 0, child->w, child->h };

        if (strcasecmp(child->className, "Button") == 0) {
            DWORD btype = child->style & 0x0FL;
            if (btype == BS_OWNERDRAW) {
                DRAWITEMSTRUCT dis;
                memset(&dis, 0, sizeof(dis));
                dis.CtlType = ODT_BUTTON;
                dis.CtlID = (UINT)child->idCtrl;
                dis.hwndItem = child;
                dis.hDC = hdc;
                dis.rcItem = rcChild;
                dis.itemAction = ODA_DRAWENTIRE;
                dis.itemState = (child == g_focus_hwnd) ? ODS_FOCUS : 0;
                SendMessageA(parent, WM_DRAWITEM, (WPARAM)child->idCtrl, (LPARAM)&dis);
            } else if (btype == BS_AUTOCHECKBOX || btype == BS_CHECKBOX) {
                bool is_dark = (g_current_theme == THEME_DARK);
                bool is_checked = child->userData ? (*(bool*)child->userData) : (child->checkState != 0);
                int box_dim = 14;
                int box_x = 1;
                int box_y = (child->h - box_dim) / 2;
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

                RECT rcText = rcChild;
                rcText.left = box_x + box_dim + 7;
                SetTextColor(hdc, is_dark ? RGB(225, 230, 240) : RGB(30, 35, 45));
                SetBkMode(hdc, TRANSPARENT);
                HFONT old_f = child->font ? (HFONT)SelectObject(hdc, child->font) : NULL;
                DrawTextA(hdc, child->windowText, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                if (old_f) SelectObject(hdc, old_f);
            } else {
                HBRUSH br = CreateSolidBrush(0x00333333);
                FillRect(hdc, &rcChild, br);
                DeleteObject(br);
                SetTextColor(hdc, 0x00FFFFFF);
                SetBkMode(hdc, TRANSPARENT);
                DrawTextA(hdc, child->windowText, -1, &rcChild, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        } else if (strcasecmp(child->className, "Static") == 0) {
            SetTextColor(hdc, 0x00D0D0D0);
            SetBkMode(hdc, TRANSPARENT);
            DrawTextA(hdc, child->windowText, -1, &rcChild, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else if (strcasecmp(child->className, "Edit") == 0) {
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF bd_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
            COLORREF txt_col = is_dark ? RGB(220, 225, 235) : RGB(20, 24, 32);

            HBRUSH br = CreateSolidBrush(bg_col);
            FillRect(hdc, &rcChild, br);
            DeleteObject(br);

            HPEN pen = CreatePen(PS_SOLID, 1, bd_col);
            HPEN old_pen = (HPEN)SelectObject(hdc, pen);
            HBRUSH old_br = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rcChild.left, rcChild.top, rcChild.right, rcChild.bottom);
            SelectObject(hdc, old_br);
            SelectObject(hdc, old_pen);
            DeleteObject(pen);

            SetTextColor(hdc, txt_col);
            SetBkMode(hdc, TRANSPARENT);
            RECT rcTxt = rcChild;
            rcTxt.left += 4;
            rcTxt.right -= 4;
            UINT fmt = (child->style & ES_CENTER) ? (DT_CENTER | DT_VCENTER | DT_SINGLELINE) : (DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            HFONT old_f = child->font ? (HFONT)SelectObject(hdc, child->font) : NULL;
            DrawTextA(hdc, child->windowText, -1, &rcTxt, fmt);
            if (old_f) SelectObject(hdc, old_f);
        } else if (strcasecmp(child->className, STATUSCLASSNAME) == 0) {
            HBRUSH br = CreateSolidBrush(0x00202020);
            FillRect(hdc, &rcChild, br);
            DeleteObject(br);
            SetTextColor(hdc, 0x00B0B0B0);
            SetBkMode(hdc, TRANSPARENT);
            int cur_x = rcChild.left + 8;
            for (int p = 0; p < child->statusPartCount; ++p) {
                RECT rcPart = rcChild;
                rcPart.left = cur_x;
                rcPart.right = child->statusRightEdges[p] > 0 ? (rcChild.left + child->statusRightEdges[p]) : rcChild.right;
                DrawTextA(hdc, child->statusTexts[p], -1, &rcPart, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                cur_x = rcPart.right + 8;
            }
        } else if (strcasecmp(child->className, "ListBox") == 0) {
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = is_dark ? RGB(27, 30, 36) : RGB(255, 255, 255);
            COLORREF bd_col = is_dark ? RGB(68, 76, 90) : RGB(180, 188, 200);
            HBRUSH bgBr = CreateSolidBrush(bg_col);
            FillRect(hdc, &rcChild, bgBr);
            DeleteObject(bgBr);
            HPEN borderPen = CreatePen(PS_SOLID, 1, bd_col);
            HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
            HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rcChild.left, rcChild.top, rcChild.right, rcChild.bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBrush);
            DeleteObject(borderPen);

            int itemH = (child->itemHeight > 0) ? child->itemHeight : 18;
            int curY = rcChild.top + 2;
            int maxItems = (rcChild.bottom - rcChild.top - 4) / itemH;
            if (maxItems < 0) maxItems = 0;
            for (int p = child->topIndex; p < child->listCount && (p - child->topIndex) < maxItems; ++p) {
                RECT rcItem = { rcChild.left + 2, curY, rcChild.right - 2, curY + itemH };
                if (child->style & LBS_OWNERDRAWFIXED) {
                    DRAWITEMSTRUCT dis;
                    memset(&dis, 0, sizeof(dis));
                    dis.CtlType = ODT_LISTBOX;
                    dis.CtlID = (UINT)child->idCtrl;
                    dis.itemID = (UINT)p;
                    dis.itemAction = ODA_DRAWENTIRE;
                    dis.hwndItem = child;
                    dis.hDC = hdc;
                    dis.rcItem = rcItem;
                    dis.itemData = child->itemDatas ? child->itemDatas[p] : 0;
                    dis.itemState = 0;
                    if (p == child->selIndex) dis.itemState |= ODS_SELECTED;
                    if (child == g_focus_hwnd) dis.itemState |= ODS_FOCUS;
                    if (p == child->hoverIndex) dis.itemState |= ODS_HOTLIGHT;
                    SendMessageA(parent, WM_DRAWITEM, (WPARAM)child->idCtrl, (LPARAM)&dis);
                } else {
                    if (p == child->selIndex) {
                        HBRUSH selBr = CreateSolidBrush(is_dark ? RGB(20, 85, 160) : RGB(0, 120, 215));
                        FillRect(hdc, &rcItem, selBr);
                        DeleteObject(selBr);
                        SetTextColor(hdc, RGB(255, 255, 255));
                    } else if (p == child->hoverIndex) {
                        HBRUSH hovBr = CreateSolidBrush(is_dark ? RGB(42, 48, 58) : RGB(232, 240, 252));
                        FillRect(hdc, &rcItem, hovBr);
                        DeleteObject(hovBr);
                        SetTextColor(hdc, is_dark ? RGB(225, 230, 240) : RGB(25, 30, 40));
                    } else {
                        SetTextColor(hdc, is_dark ? RGB(220, 224, 232) : RGB(30, 34, 42));
                    }
                    SetBkMode(hdc, TRANSPARENT);
                    RECT rcText = rcItem;
                    rcText.left += 4;
                    HFONT old_f = child->font ? (HFONT)SelectObject(hdc, child->font) : NULL;
                    DrawTextA(hdc, child->listItems[p] ? child->listItems[p] : "", -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    if (old_f) SelectObject(hdc, old_f);
                }
                curY += itemH;
            }
        } else if (strcasecmp(child->className, "ComboBox") == 0) {
            bool is_dark = (g_current_theme == THEME_DARK);
            COLORREF bg_col = is_dark ? RGB(36, 40, 48) : RGB(255, 255, 255);
            COLORREF bd_col = is_dark ? RGB(70, 78, 92) : RGB(175, 182, 194);
            COLORREF txt_col = is_dark ? RGB(222, 226, 235) : RGB(32, 36, 44);
            COLORREF arrow_col = is_dark ? RGB(160, 168, 182) : RGB(85, 92, 105);

            HBRUSH bgBr = CreateSolidBrush(bg_col);
            FillRect(hdc, &rcChild, bgBr);
            DeleteObject(bgBr);

            HPEN borderPen = CreatePen(PS_SOLID, 1, bd_col);
            HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
            HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, rcChild.left, rcChild.top, rcChild.right, rcChild.bottom);
            SelectObject(hdc, oldPen);
            SelectObject(hdc, oldBrush);
            DeleteObject(borderPen);

            int btn_w = 16;
            HPEN sep_pen = CreatePen(PS_SOLID, 1, bd_col);
            oldPen = (HPEN)SelectObject(hdc, sep_pen);
            MoveToEx(hdc, rcChild.right - btn_w, rcChild.top + 3, NULL);
            LineTo(hdc, rcChild.right - btn_w, rcChild.bottom - 3);
            SelectObject(hdc, oldPen);
            DeleteObject(sep_pen);

            SetTextColor(hdc, txt_col);
            SetBkMode(hdc, TRANSPARENT);
            RECT rcText = rcChild;
            rcText.left += 6;
            rcText.right -= btn_w + 4;
            const char *cbTxt = (child->selIndex >= 0 && child->selIndex < child->listCount && child->listItems[child->selIndex])
                                ? child->listItems[child->selIndex] : child->windowText;
            HFONT old_f = child->font ? (HFONT)SelectObject(hdc, child->font) : NULL;
            DrawTextA(hdc, cbTxt, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (old_f) SelectObject(hdc, old_f);

            int arrow_cx = rcChild.right - btn_w / 2;
            int arrow_cy = (rcChild.bottom + rcChild.top) / 2;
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
        } else if (child->wndProc) {
            child->wndProc(child, WM_ERASEBKGND, (WPARAM)hdc, 0);
            child->wndProc(child, WM_PAINT, (WPARAM)hdc, 0);
        }

        if (child->childCount > 0) {
            zp_macos_paint_child_tree(child, hdc);
        }
        zp_macos_hdc_pop_origin(hdc);
    }
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    if (!hwndOwner || !zp_is_valid_hwnd(hwndOwner)) return;
    if (!hwndOwner->hdcMem) {
        [self ensureBackingStore];
    }

    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwndOwner, &ps);
    if (hdc) {
        if (hwndOwner->wndProc) {
            hwndOwner->wndProc(hwndOwner, WM_ERASEBKGND, (WPARAM)hdc, 0);
            hwndOwner->wndProc(hwndOwner, WM_PAINT, (WPARAM)hdc, 0);
        }
        zp_macos_paint_child_tree(hwndOwner, hdc);
        EndPaint(hwndOwner, &ps);
    }

    /* Blit memDC to Cocoa NSGraphicsContext */
    if (hwndOwner->hdcMem) {
        CGImageRef img = zp_macos_create_hdc_image(hwndOwner->hdcMem);
        if (img) {
            CGContextRef dstCtx = (CGContextRef)[[NSGraphicsContext currentContext] CGContext];
            CGContextSaveGState(dstCtx);
            CGContextSetBlendMode(dstCtx, kCGBlendModeCopy);
            CGContextTranslateCTM(dstCtx, 0, self.bounds.size.height);
            CGContextScaleCTM(dstCtx, 1.0f, -1.0f);
            CGContextDrawImage(dstCtx, CGRectMake(0, 0, self.bounds.size.width, self.bounds.size.height), img);
            CGContextRestoreGState(dstCtx);
            CGImageRelease(img);
        }
    }
}

- (void)mouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mwp = zp_macos_mouse_wparam(event, YES);

    /* Recursive hit-test across nested child containers (e.g. toolbar scroll) */
    int sub_x = 0, sub_y = 0;
    HWND child = zp_macos_hit_test_child_tree(hwndOwner, (int)p.x, (int)p.y, TRUE, &sub_x, &sub_y);
    if (child) {
        HWND notifyTarget = (child->parent && zp_is_valid_hwnd(child->parent)) ? child->parent : hwndOwner;
        SetFocus(child);
        if (strcasecmp(child->className, "Button") == 0 || (child->style & BS_OWNERDRAW)) {
            if (child->style & BS_AUTOCHECKBOX) {
                if (child->userData) {
                    bool *pVal = (bool*)child->userData;
                    *pVal = !(*pVal);
                }
                child->checkState = !child->checkState;
            }
            SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(child->idCtrl, BN_CLICKED), (LPARAM)child);
        } else if (strcasecmp(child->className, "ListBox") == 0) {
            int itemHeight = (child->itemHeight > 0) ? child->itemHeight : 18;
            int clickedIdx = child->topIndex + (sub_y - 2) / itemHeight;
            if (clickedIdx >= 0 && clickedIdx < child->listCount) {
                child->selIndex = clickedIdx;
                zp_macos_sync_listbox_top(child);
                SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(child->idCtrl, LBN_SELCHANGE), (LPARAM)child);
                if (event.clickCount >= 2 && zp_is_valid_hwnd(notifyTarget)) {
                    SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(child->idCtrl, LBN_DBLCLK), (LPARAM)child);
                }
            }
        } else if (strcasecmp(child->className, "ComboBox") == 0) {
            NSMenu *cbMenu = [[NSMenu alloc] initWithTitle:@"ComboBoxMenu"];
            for (int itemIdx = 0; itemIdx < child->listCount; ++itemIdx) {
                NSString *titleStr = [NSString stringWithUTF8String:child->listItems[itemIdx] ? child->listItems[itemIdx] : ""];
                NSMenuItem *mi = [[NSMenuItem alloc] initWithTitle:titleStr action:@selector(onComboBoxMenuItemSelected:) keyEquivalent:@""];
                [mi setTarget:self];
                mi.tag = itemIdx;
                if (itemIdx == child->selIndex) [mi setState:NSControlStateValueOn];
                [cbMenu addItem:mi];
                [mi release];
            }
            int ox = (int)p.x - sub_x;
            int oy = (int)p.y - sub_y;
            NSPoint menuPoint = NSMakePoint(ox, oy + child->h);
            s_active_cb_selected_index = -1;
            [cbMenu popUpMenuPositioningItem:(child->selIndex >= 0 && child->selIndex < child->listCount) ? [cbMenu itemAtIndex:child->selIndex] : nil
                                                                 atLocation:menuPoint
                                                                     inView:self];
            [cbMenu release];
            if (s_active_cb_selected_index >= 0) {
                child->selIndex = s_active_cb_selected_index;
                if (child->selIndex >= 0 && child->selIndex < child->listCount && child->listItems[child->selIndex]) {
                    strncpy(child->windowText, child->listItems[child->selIndex], sizeof(child->windowText) - 1);
                    child->windowText[sizeof(child->windowText) - 1] = '\0';
                }
                SendMessageA(notifyTarget, WM_COMMAND, MAKEWPARAM(child->idCtrl, CBN_SELCHANGE), (LPARAM)child);
            }
        } else if (child->wndProc) {
            LPARAM lp = MAKELPARAM(sub_x, sub_y);
            child->wndProc(child, WM_LBUTTONDOWN, mwp, lp);
        }
        [self setNeedsDisplay:YES];
        return;
    }

    SetFocus(hwndOwner);
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_LBUTTONDOWN, mwp, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mwp = zp_macos_mouse_wparam(event, NO) & ~((WPARAM)MK_LBUTTON);
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_LBUTTONUP, mwp, lp);
    [self setNeedsDisplay:YES];
}

- (void)rightMouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mwp = zp_macos_mouse_wparam(event, NO) | MK_RBUTTON;
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_RBUTTONDOWN, mwp, lp);
    [self setNeedsDisplay:YES];
}

- (void)rightMouseUp:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mwp = zp_macos_mouse_wparam(event, NO) & ~((WPARAM)MK_RBUTTON);
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_RBUTTONUP, mwp, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseMoved:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mwp = zp_macos_mouse_wparam(event, NO);

    int sub_x = 0, sub_y = 0;
    HWND hit = zp_macos_hit_test_child_tree(hwndOwner, (int)p.x, (int)p.y, FALSE, &sub_x, &sub_y);
    HWND hoverLb = (hit && strcasecmp(hit->className, "ListBox") == 0) ? hit : NULL;
    BOOL hoverChanged = zp_macos_clear_listbox_hover(hwndOwner, hoverLb);
    if (hoverLb) {
        int ih = (hoverLb->itemHeight > 0) ? hoverLb->itemHeight : 18;
        int idx = hoverLb->topIndex + (sub_y - 2) / ih;
        int newHover = (idx >= 0 && idx < hoverLb->listCount) ? idx : -1;
        if (hoverLb->hoverIndex != newHover) {
            hoverLb->hoverIndex = newHover;
            hoverChanged = TRUE;
        }
    }
    if (hoverChanged) [self setNeedsDisplay:YES];

    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_MOUSEMOVE, mwp, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseDragged:(NSEvent *)event {
    [self mouseMoved:event];
}

- (void)scrollWheel:(NSEvent *)event {
    if (!hwndOwner) return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    WPARAM mkeys = zp_macos_mouse_wparam(event, NO);

    double rawDelta = event.hasPreciseScrollingDeltas ? (event.scrollingDeltaY * 4.0) : (event.scrollingDeltaY * 40.0);
    int delta = (int)rawDelta;
    if (delta == 0 && event.scrollingDeltaY != 0.0) {
        delta = (event.scrollingDeltaY > 0.0) ? 120 : -120;
    }
    WPARAM wp = MAKEWPARAM(LOWORD(mkeys), (WORD)(short)delta);

    int sub_x = 0, sub_y = 0;
    HWND child = zp_macos_hit_test_child_tree(hwndOwner, (int)p.x, (int)p.y, TRUE, &sub_x, &sub_y);
    if (child) {
        if (strcasecmp(child->className, "ListBox") == 0) {
            int ih = (child->itemHeight > 0) ? child->itemHeight : 18;
            int vis = (child->h - 4) / ih;
            if (vis < 1) vis = 1;
            int maxTop = child->listCount - vis;
            if (maxTop < 0) maxTop = 0;
            int step = (delta > 0) ? -1 : 1;
            child->topIndex += step;
            if (child->topIndex < 0) child->topIndex = 0;
            if (child->topIndex > maxTop) child->topIndex = maxTop;
            [self setNeedsDisplay:YES];
            return;
        }
        if (child->wndProc) {
            LPARAM clp = MAKELPARAM((int)g_cursor_pos.x, (int)g_cursor_pos.y);
            child->wndProc(child, WM_MOUSEWHEEL, wp, clp);
            [self setNeedsDisplay:YES];
            return;
        }
    }

    LPARAM lp = MAKELPARAM((int)g_cursor_pos.x, (int)g_cursor_pos.y);
    SendMessageA(hwndOwner, WM_MOUSEWHEEL, wp, lp);
    [self setNeedsDisplay:YES];
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
    if (!hwndOwner || !self.window || (![self.window isKeyWindow] && ![self.window isMainWindow])) return NO;
    NSEventModifierFlags mods = zp_macos_relevant_mods(event.modifierFlags);
    s_active_mods = mods;
    if (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption)) {
        [self keyDown:event];
        return YES;
    }
    return [super performKeyEquivalent:event];
}

- (void)keyDown:(NSEvent *)event {
    if (!hwndOwner) return;
    s_active_mods = zp_macos_relevant_mods(event.modifierFlags);
    int vk = zp_macos_vk_from_event(event);
    if (vk >= 0 && vk < 256) s_key_down[vk] = YES;

    BOOL hasCtrlCmd = (s_active_mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0;
    BOOL hasAlt = (s_active_mods & NSEventModifierFlagOption) != 0;
    BOOL hasModifier = hasCtrlCmd || hasAlt;

    /* Live typing & clipboard shortcuts for focused Edit child controls */
    if (g_focus_hwnd && zp_is_valid_hwnd(g_focus_hwnd) &&
        strcasecmp(g_focus_hwnd->className, "Edit") == 0) {
        HWND editParent = (g_focus_hwnd->parent && zp_is_valid_hwnd(g_focus_hwnd->parent)) ? g_focus_hwnd->parent : hwndOwner;
        if (hasCtrlCmd && !hasAlt) {
            if (vk == 'C' || vk == 'X') {
                NSPasteboard *pb = [NSPasteboard generalPasteboard];
                [pb clearContents];
                NSString *txt = [NSString stringWithUTF8String:g_focus_hwnd->windowText];
                if (txt) [pb setString:txt forType:NSPasteboardTypeString];
                if (vk == 'X' && g_focus_hwnd->enabled && !(g_focus_hwnd->style & ES_READONLY)) {
                    g_focus_hwnd->windowText[0] = '\0';
                    SendMessageA(editParent, WM_COMMAND,
                                 MAKEWPARAM(g_focus_hwnd->idCtrl, EN_CHANGE),
                                 (LPARAM)g_focus_hwnd);
                }
                [self setNeedsDisplay:YES];
                return;
            }
            if (vk == 'V' && g_focus_hwnd->enabled && !(g_focus_hwnd->style & ES_READONLY)) {
                NSPasteboard *pb = [NSPasteboard generalPasteboard];
                NSString *clip = [pb stringForType:NSPasteboardTypeString];
                if (clip && clip.length > 0) {
                    const char *utf8 = [clip UTF8String];
                    if (utf8) {
                        size_t len = strlen(g_focus_hwnd->windowText);
                        BOOL changed = FALSE;
                        for (size_t i = 0; utf8[i] && len + 1 < sizeof(g_focus_hwnd->windowText); ++i) {
                            unsigned char ch = (unsigned char)utf8[i];
                            if (ch < 32 || ch == 127) continue;
                            if ((g_focus_hwnd->style & ES_NUMBER) && (ch < '0' || ch > '9')) continue;
                            g_focus_hwnd->windowText[len++] = (char)ch;
                            changed = TRUE;
                        }
                        g_focus_hwnd->windowText[len] = '\0';
                        if (changed) {
                            SendMessageA(editParent, WM_COMMAND,
                                         MAKEWPARAM(g_focus_hwnd->idCtrl, EN_CHANGE),
                                         (LPARAM)g_focus_hwnd);
                        }
                    }
                }
                [self setNeedsDisplay:YES];
                return;
            }
            if (vk == 'A') {
                /* Keep focus inside Edit without firing canvas Select All */
                [self setNeedsDisplay:YES];
                return;
            }
        } else if (!hasModifier && vk != VK_RETURN && vk != VK_ESCAPE && vk != VK_TAB) {
            if (g_focus_hwnd->enabled && !(g_focus_hwnd->style & ES_READONLY)) {
                if (vk == VK_BACK) {
                    size_t len = strlen(g_focus_hwnd->windowText);
                    if (len > 0) {
                        while (len > 0 && ((unsigned char)g_focus_hwnd->windowText[len - 1] & 0xC0) == 0x80) {
                            len--;
                        }
                        if (len > 0) len--;
                        g_focus_hwnd->windowText[len] = '\0';
                        if (g_focus_hwnd->wndProc) {
                            g_focus_hwnd->wndProc(g_focus_hwnd, WM_CHAR, (WPARAM)'\b', 0);
                        }
                        SendMessageA(editParent, WM_COMMAND,
                                     MAKEWPARAM(g_focus_hwnd->idCtrl, EN_CHANGE),
                                     (LPARAM)g_focus_hwnd);
                    }
                    [self setNeedsDisplay:YES];
                    return;
                }
                NSString *chars = event.characters;
                if (chars.length > 0) {
                    unichar c = [chars characterAtIndex:0];
                    if (c >= 32 && c < 127) {
                        if (!(g_focus_hwnd->style & ES_NUMBER) || (c >= '0' && c <= '9')) {
                            size_t len = strlen(g_focus_hwnd->windowText);
                            if (len + 1 < sizeof(g_focus_hwnd->windowText)) {
                                g_focus_hwnd->windowText[len] = (char)c;
                                g_focus_hwnd->windowText[len + 1] = '\0';
                                if (g_focus_hwnd->wndProc) {
                                    g_focus_hwnd->wndProc(g_focus_hwnd, WM_CHAR, (WPARAM)c, 0);
                                }
                                SendMessageA(editParent, WM_COMMAND,
                                             MAKEWPARAM(g_focus_hwnd->idCtrl, EN_CHANGE),
                                             (LPARAM)g_focus_hwnd);
                            }
                        }
                    }
                    [self setNeedsDisplay:YES];
                    return;
                }
            }
        }
    }

    /* MacBook Delete (keyCode 51) deletes canvas nodes when unmodified & not editing text */
    if (vk == VK_BACK && !hasModifier) {
        vk = VK_DELETE;
        s_key_down[VK_DELETE] = YES;
    }

    if (vk != 0) {
        memset(&s_pending_key_msg, 0, sizeof(s_pending_key_msg));
        s_pending_key_msg.hwnd = hwndOwner;
        s_pending_key_msg.message = WM_KEYDOWN;
        s_pending_key_msg.wParam = (WPARAM)vk;
        s_pending_key_msg.lParam = 0;
        s_pending_key_msg.time = (DWORD)([event timestamp] * 1000.0);
        s_has_pending_key_msg = TRUE;
    }

    if (!hasModifier) {
        NSString *chars = event.characters;
        if (chars.length > 0) {
            unichar c = [chars characterAtIndex:0];
            SendMessageA(hwndOwner, WM_CHAR, (WPARAM)c, 0);
        }
    }

    [self setNeedsDisplay:YES];
}

- (void)keyUp:(NSEvent *)event {
    s_active_mods = zp_macos_relevant_mods(event.modifierFlags);
    int vk = zp_macos_vk_from_event(event);
    if (vk >= 0 && vk < 256) s_key_down[vk] = NO;
    if (vk == VK_BACK) s_key_down[VK_DELETE] = NO;
    if (hwndOwner && zp_is_valid_hwnd(hwndOwner) && vk != 0) {
        SendMessageA(hwndOwner, WM_KEYUP, (WPARAM)vk, 0);
        [self setNeedsDisplay:YES];
    }
}

- (void)flagsChanged:(NSEvent *)event {
    s_active_mods = zp_macos_relevant_mods(event.modifierFlags);
    s_key_down[VK_SHIFT]   = (s_active_mods & NSEventModifierFlagShift) != 0;
    s_key_down[VK_CONTROL] = (s_active_mods & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) != 0;
    s_key_down[VK_MENU]    = (s_active_mods & NSEventModifierFlagOption) != 0;
}

/* NSTextInputClient Stubs */
- (void)insertText:(id)string replacementRange:(NSRange)replacementRange {}
- (void)doCommandBySelector:(SEL)selector {}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selectedRange replacementRange:(NSRange)replacementRange {}
- (void)unmarkText {}
- (NSRange)selectedRange { return NSMakeRange(NSNotFound, 0); }
- (NSRange)markedRange { return NSMakeRange(NSNotFound, 0); }
- (BOOL)hasMarkedText { return NO; }
- (nullable NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(nullable NSRangePointer)actualRange { return nil; }
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText { return @[]; }
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(nullable NSRangePointer)actualRange { return NSZeroRect; }
- (NSUInteger)characterIndexForPoint:(NSPoint)point { return 0; }

@end

@interface ZPWindow : NSWindow
@end

@implementation ZPWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return ([self styleMask] & NSWindowStyleMaskTitled) != 0; }
@end

@interface ZPWindowDelegate : NSObject <NSWindowDelegate> {
@public
    HWND hwndOwner;
}
@end

@implementation ZPWindowDelegate
- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    if (hwndOwner && zp_is_valid_hwnd(hwndOwner)) {
        SendMessageA(hwndOwner, WM_CLOSE, 0, 0);
    }
    return NO;
}
- (void)windowDidResize:(NSNotification *)notification {
    (void)notification;
    if (hwndOwner && zp_is_valid_hwnd(hwndOwner) && hwndOwner->nsView) {
        [(ZPContentView *)hwndOwner->nsView updateWindowSize];
        int ox = 0, oy = 0;
        zp_macos_window_content_origin_screen(hwndOwner, &ox, &oy);
        hwndOwner->x = ox;
        hwndOwner->y = oy;
    }
}
- (void)windowDidMove:(NSNotification *)notification {
    (void)notification;
    if (hwndOwner && zp_is_valid_hwnd(hwndOwner)) {
        int ox = 0, oy = 0;
        zp_macos_window_content_origin_screen(hwndOwner, &ox, &oy);
        hwndOwner->x = ox;
        hwndOwner->y = oy;
    }
}
- (void)windowDidResignKey:(NSNotification *)notification {
    (void)notification;
    zp_macos_reset_input_state();
}
@end

@interface ZPAppDelegate : NSObject <NSApplicationDelegate>
- (void)onMenuItemTriggered:(NSMenuItem*)sender;
- (void)onQuitMenuItem:(id)sender;
@end

@implementation ZPAppDelegate
- (void)onMenuItemTriggered:(NSMenuItem*)sender {
    if (g_main_hwnd && zp_is_valid_hwnd(g_main_hwnd)) {
        SendMessageA(g_main_hwnd, WM_COMMAND, MAKEWPARAM((int)sender.tag, 0), 0);
    }
}
- (void)onQuitMenuItem:(id)sender {
    (void)sender;
    if (g_main_hwnd && zp_is_valid_hwnd(g_main_hwnd)) {
        SendMessageA(g_main_hwnd, WM_CLOSE, 0, 0);
    } else {
        [NSApp terminate:nil];
    }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return NO;
}
- (void)applicationDidResignActive:(NSNotification *)notification {
    (void)notification;
    zp_macos_reset_input_state();
}
@end

static ZPAppDelegate *s_app_delegate = nil;
static BOOL s_quit_posted = FALSE;

/* =========================================================================
 * 3. User32 Functions Implementation
 * ========================================================================= */
static void ensure_nsapp(void) {
    static BOOL s_inited = NO;
    if (!s_inited) {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        if (!s_app_delegate) {
            s_app_delegate = [[ZPAppDelegate alloc] init];
            [NSApp setDelegate:s_app_delegate];
        }
        [NSApp finishLaunching];
        s_inited = YES;
    }
}

ATOM RegisterClassExA(const WNDCLASSEXA *lpwcx) {
    if (!lpwcx || !lpwcx->lpszClassName) return 0;
    for (int i = 0; i < g_class_count; ++i) {
        if (strcasecmp(g_class_table[i].className, lpwcx->lpszClassName) == 0) {
            g_class_table[i].lpfnWndProc = lpwcx->lpfnWndProc;
            return (ATOM)(i + 1);
        }
    }
    if (g_class_count < 32) {
        int idx = g_class_count++;
        strncpy(g_class_table[idx].className, lpwcx->lpszClassName, 63);
        g_class_table[idx].lpfnWndProc = lpwcx->lpfnWndProc;
        g_class_table[idx].hIcon = lpwcx->hIcon;
        g_class_table[idx].hIconSm = lpwcx->hIconSm;
        return (ATOM)(idx + 1);
    }
    return 1;
}

HWND CreateWindowExA(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName,
                      DWORD dwStyle, int X, int Y, int nWidth, int nHeight,
                      HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam) {
    (void)hInstance;
    ensure_nsapp();

    HWND hwnd = (HWND)calloc(1, sizeof(struct ZP_HWND__));
    if (!hwnd) return NULL;

    strncpy(hwnd->className, lpClassName ? lpClassName : "", sizeof(hwnd->className) - 1);
    strncpy(hwnd->windowText, lpWindowName ? lpWindowName : "", sizeof(hwnd->windowText) - 1);
    hwnd->exStyle = dwExStyle;
    hwnd->style   = dwStyle;
    hwnd->x = X; hwnd->y = Y; hwnd->w = nWidth; hwnd->h = nHeight;
    hwnd->parent  = hWndParent;
    hwnd->hMenu   = hMenu;
    hwnd->idCtrl  = (int)(intptr_t)hMenu;
    hwnd->visible = (dwStyle & WS_VISIBLE) ? TRUE : FALSE;
    hwnd->enabled = (dwStyle & WS_DISABLED) ? FALSE : TRUE;
    hwnd->itemHeight = 18;
    hwnd->hoverIndex = -1;
    hwnd->selIndex = -1;
    zp_register_hwnd(hwnd);

    /* Lookup registered class procedure */
    for (int i = 0; i < g_class_count; ++i) {
        if (strcasecmp(g_class_table[i].className, hwnd->className) == 0) {
            hwnd->wndProc = g_class_table[i].lpfnWndProc;
            break;
        }
    }

    CREATESTRUCTA cs;
    memset(&cs, 0, sizeof(cs));
    cs.lpCreateParams = lpParam;
    cs.hInstance      = hInstance;
    cs.hMenu          = hMenu;
    cs.hwndParent     = hWndParent;
    cs.cy             = nHeight;
    cs.cx             = nWidth;
    cs.y              = Y;
    cs.x              = X;
    cs.style          = (LONG)dwStyle;
    cs.lpszName       = lpWindowName;
    cs.lpszClass      = lpClassName;
    cs.dwExStyle      = dwExStyle;

    if (hWndParent && (dwStyle & WS_CHILD)) {
        /* Virtual Child Window */
        if (strcasecmp(hwnd->className, "ComboBox") == 0 && hwnd->h > 32) {
            hwnd->h = 24;
        }
        if (hWndParent->childCount >= hWndParent->childCap) {
            int newCap = hWndParent->childCap == 0 ? 8 : hWndParent->childCap * 2;
            hWndParent->children = (HWND*)realloc(hWndParent->children, (size_t)newCap * sizeof(HWND));
            hWndParent->childCap = newCap;
        }
        hWndParent->children[hWndParent->childCount++] = hwnd;
        if (strcasecmp(hwnd->className, "ListBox") == 0 && (dwStyle & LBS_OWNERDRAWFIXED)) {
            MEASUREITEMSTRUCT mis;
            memset(&mis, 0, sizeof(mis));
            mis.CtlType = ODT_LISTBOX;
            mis.CtlID = (UINT)hwnd->idCtrl;
            mis.itemHeight = 18;
            SendMessageA(hWndParent, WM_MEASUREITEM, (WPARAM)hwnd->idCtrl, (LPARAM)&mis);
            if (mis.itemHeight > 0 && mis.itemHeight < 256) {
                hwnd->itemHeight = (int)mis.itemHeight;
            }
        }
        if (hwnd->wndProc) {
            hwnd->wndProc(hwnd, WM_CREATE, 0, (LPARAM)&cs);
        }
        return hwnd;
    }

    /* Top-Level Window (Main Window or Modal Window) */
    CGFloat sh = zp_primary_screen_height();
    int winW = nWidth > 0 ? nWidth : 980;
    int winH = nHeight > 0 ? nHeight : 720;
    CGFloat cocoaY = sh - (CGFloat)((Y > 0 ? Y : 100) + winH);
    if (cocoaY < 0.0) cocoaY = 100.0;
    NSRect frame = NSMakeRect(X > 0 ? X : 100, cocoaY, winW, winH);
    NSWindowStyleMask mask;
    if ((dwStyle & WS_POPUP) && !(dwStyle & WS_CAPTION)) {
        mask = NSWindowStyleMaskBorderless;
    } else {
        mask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable;
        if (dwStyle & WS_MINIMIZEBOX) mask |= NSWindowStyleMaskMiniaturizable;
        if (dwStyle & WS_THICKFRAME)  mask |= NSWindowStyleMaskResizable;
    }

    ZPWindow *win = [[ZPWindow alloc] initWithContentRect:frame
                                                styleMask:mask
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    [win setHasShadow:YES];
    [win setReleasedWhenClosed:NO];
    [win setTitle:[NSString stringWithUTF8String:hwnd->windowText]];
    [win setAcceptsMouseMovedEvents:YES];
    zp_macos_apply_window_appearance(win);

    ZPWindowDelegate *del = [[ZPWindowDelegate alloc] init];
    del->hwndOwner = hwnd;
    [win setDelegate:del];
    hwnd->winDelegate = del;

    ZPContentView *view = [[ZPContentView alloc] initWithFrame:NSMakeRect(0, 0, winW, winH)];
    view->hwndOwner = hwnd;
    [win setContentView:view];

    hwnd->nsWindow = win;
    hwnd->nsView = view;
    if (!g_main_hwnd) g_main_hwnd = hwnd;

    /* Create client memDC without firing premature WM_SIZE */
    [view ensureBackingStore];

    /* Trigger WM_CREATE */
    if (hwnd->wndProc) {
        hwnd->wndProc(hwnd, WM_CREATE, 0, (LPARAM)&cs);
    }
    /* Now fire initial WM_SIZE so controls created in WM_CREATE lay out cleanly */
    if (hwnd->wndProc) {
        hwnd->wndProc(hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(hwnd->w, hwnd->h));
    }

    if (hwnd->visible) {
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        [view setNeedsDisplay:YES];
        [view displayIfNeeded];
    }

    return hwnd;
}

static void zp_macos_restore_owner_focus(HWND parentHint, HWND closingHwnd) {
    HWND target = (parentHint && zp_is_valid_hwnd(parentHint)) ? parentHint : g_main_hwnd;
    while (target && !target->nsWindow && target->parent && zp_is_valid_hwnd(target->parent)) {
        target = target->parent;
    }
    if (target && target != closingHwnd && zp_is_valid_hwnd(target) && target->nsWindow && target->visible) {
        [target->nsWindow makeKeyAndOrderFront:nil];
        if (target->nsView) {
            [target->nsWindow makeFirstResponder:target->nsView];
        }
        SetFocus(target);
    }
}

BOOL DestroyWindow(HWND hWnd) {
    if (!zp_is_valid_hwnd(hWnd)) return FALSE;
    BOOL wasTopLevel = (hWnd->nsWindow != nil);
    HWND savedParent = hWnd->parent;
    zp_purge_timers_for_hwnd(hWnd);
    for (int i = 0; i < hWnd->childCount; ++i) {
        HWND c = hWnd->children[i];
        if (c && zp_is_valid_hwnd(c)) {
            zp_purge_timers_for_hwnd(c);
            zp_unregister_hwnd(c);
        }
    }
    if (g_focus_hwnd == hWnd || (g_focus_hwnd && g_focus_hwnd->parent == hWnd)) {
        g_focus_hwnd = NULL;
    }
    if (g_capture_hwnd == hWnd || (g_capture_hwnd && g_capture_hwnd->parent == hWnd)) {
        g_capture_hwnd = NULL;
    }
    if (hWnd->wndProc) {
        hWnd->wndProc(hWnd, WM_DESTROY, 0, 0);
    }
    zp_unregister_hwnd(hWnd);
    if (hWnd->menuBarView) {
        ((ZPMenuBarView *)hWnd->menuBarView)->hwndOwner = NULL;
    }
    if (hWnd->nsView) {
        ((ZPContentView *)hWnd->nsView)->hwndOwner = NULL;
    }
    if (hWnd->nsWindow) {
        [hWnd->nsWindow setDelegate:nil];
        [hWnd->nsWindow orderOut:nil];
        [hWnd->nsWindow close];
        [hWnd->nsWindow release];
        hWnd->nsWindow = nil;
    }
    if (hWnd->winDelegate) {
        ((ZPWindowDelegate *)hWnd->winDelegate)->hwndOwner = NULL;
        [hWnd->winDelegate release];
        hWnd->winDelegate = nil;
    }
    if (hWnd->menuBarView) {
        [hWnd->menuBarView release];
        hWnd->menuBarView = nil;
    }
    if (hWnd->nsView) {
        [hWnd->nsView release];
        hWnd->nsView = nil;
    }
    if (hWnd->hdcMem) DeleteDC(hWnd->hdcMem);
    if (hWnd->hbmpMem) DeleteObject(hWnd->hbmpMem);
    if (hWnd->children) free(hWnd->children);
    if (hWnd->listItems) {
        for (int i = 0; i < hWnd->listCount; ++i) {
            if (hWnd->listItems[i]) free(hWnd->listItems[i]);
        }
        free(hWnd->listItems);
        hWnd->listItems = NULL;
    }
    if (hWnd->itemDatas) {
        free(hWnd->itemDatas);
        hWnd->itemDatas = NULL;
    }
    if (hWnd == g_main_hwnd) g_main_hwnd = NULL;
    free(hWnd);
    if (wasTopLevel) {
        zp_macos_restore_owner_focus(savedParent, hWnd);
    }
    return TRUE;
}

BOOL ShowWindow(HWND hWnd, int nCmdShow) {
    if (!zp_is_valid_hwnd(hWnd)) return FALSE;
    BOOL was = hWnd->visible;
    hWnd->visible = (nCmdShow != SW_HIDE);
    if (hWnd->nsWindow) {
        if (hWnd->visible) {
            [hWnd->nsWindow makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            if (nCmdShow == SW_SHOWMAXIMIZED && ![hWnd->nsWindow isZoomed]) {
                [hWnd->nsWindow zoom:nil];
            }
        } else {
            [hWnd->nsWindow orderOut:nil];
            zp_macos_restore_owner_focus(hWnd->parent, hWnd);
        }
    }
    if (hWnd->nsView) {
        [hWnd->nsView setNeedsDisplay:YES];
        if (hWnd->visible) [hWnd->nsView displayIfNeeded];
    }
    return was;
}

BOOL UpdateWindow(HWND hWnd) {
    if (hWnd && hWnd->nsView) {
        [hWnd->nsView setNeedsDisplay:YES];
        [hWnd->nsView displayIfNeeded];
    }
    return TRUE;
}

BOOL InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase) {
    (void)lpRect; (void)bErase;
    if (!hWnd) return FALSE;
    HWND top = hWnd;
    while (!top->nsWindow && top->parent) top = top->parent;
    if (top->nsView) {
        [top->nsView setNeedsDisplay:YES];
    }
    return TRUE;
}

BOOL GetClientRect(HWND hWnd, LPRECT lpRect) {
    if (!hWnd || !lpRect) return FALSE;
    lpRect->left = 0;
    lpRect->top = 0;
    lpRect->right = hWnd->w;
    lpRect->bottom = hWnd->h;
    return TRUE;
}

BOOL GetWindowRect(HWND hWnd, LPRECT lpRect) {
    if (!hWnd || !lpRect) return FALSE;
    lpRect->left = hWnd->x;
    lpRect->top = hWnd->y;
    lpRect->right = hWnd->x + hWnd->w;
    lpRect->bottom = hWnd->y + hWnd->h;
    return TRUE;
}

BOOL ScreenToClient(HWND hWnd, LPPOINT lpPoint) {
    if (!zp_is_valid_hwnd(hWnd) || !lpPoint) return FALSE;
    int ox = 0, oy = 0;
    zp_macos_window_content_origin_screen(hWnd, &ox, &oy);
    lpPoint->x -= ox;
    lpPoint->y -= oy;
    return TRUE;
}

BOOL ClientToScreen(HWND hWnd, LPPOINT lpPoint) {
    if (!zp_is_valid_hwnd(hWnd) || !lpPoint) return FALSE;
    int ox = 0, oy = 0;
    zp_macos_window_content_origin_screen(hWnd, &ox, &oy);
    lpPoint->x += ox;
    lpPoint->y += oy;
    return TRUE;
}

BOOL MoveWindow(HWND hWnd, int X, int Y, int nWidth, int nHeight, BOOL bRepaint) {
    if (!zp_is_valid_hwnd(hWnd)) return FALSE;
    if (!hWnd->nsWindow && strcasecmp(hWnd->className, "ComboBox") == 0 && nHeight > 32) {
        nHeight = 24;
    }
    BOOL sizeChanged = (hWnd->w != nWidth || hWnd->h != nHeight);
    hWnd->x = X; hWnd->y = Y; hWnd->w = nWidth; hWnd->h = nHeight;
    if (hWnd->nsWindow) {
        CGFloat sh = zp_primary_screen_height();
        int mbH = hWnd->menuBarView ? ZP_MACOS_MENUBAR_H : 0;
        NSRect content = NSMakeRect(X, sh - (CGFloat)(Y + nHeight + mbH), nWidth, nHeight + mbH);
        NSRect winFrame = [hWnd->nsWindow frameRectForContentRect:content];
        [hWnd->nsWindow setFrame:winFrame display:bRepaint];
    } else {
        if (sizeChanged && hWnd->wndProc) {
            hWnd->wndProc(hWnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(nWidth, nHeight));
        }
        if (bRepaint) {
            InvalidateRect(hWnd, NULL, FALSE);
        }
    }
    return TRUE;
}

BOOL SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags) {
    (void)hWndInsertAfter;
    if (!zp_is_valid_hwnd(hWnd)) return FALSE;
    int newX = (uFlags & SWP_NOMOVE) ? hWnd->x : X;
    int newY = (uFlags & SWP_NOMOVE) ? hWnd->y : Y;
    int newW = (uFlags & SWP_NOSIZE) ? hWnd->w : cx;
    int newH = (uFlags & SWP_NOSIZE) ? hWnd->h : cy;
    BOOL ok = MoveWindow(hWnd, newX, newY, newW, newH, !(uFlags & SWP_NOREDRAW));
    if (uFlags & SWP_SHOWWINDOW) {
        ShowWindow(hWnd, SW_SHOW);
    } else if (uFlags & SWP_HIDEWINDOW) {
        ShowWindow(hWnd, SW_HIDE);
    }
    return ok;
}

BOOL IsWindow(HWND hWnd) {
    return zp_is_valid_hwnd(hWnd);
}

LRESULT DefWindowProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    (void)wParam; (void)lParam;
    if (Msg == WM_CLOSE) {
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
    if (!hWnd || !zp_is_valid_hwnd(hWnd)) return 0;

    /* Handle internal control messages */
    if (strcasecmp(hWnd->className, "Button") == 0) {
        if (Msg == BM_SETCHECK) {
            hWnd->checkState = (int)wParam;
            return 0;
        } else if (Msg == BM_GETCHECK) {
            return hWnd->checkState;
        }
    } else if (strcasecmp(hWnd->className, STATUSCLASSNAME) == 0) {
        if (Msg == SB_SETPARTS) {
            int count = (int)wParam;
            if (count > 16) count = 16;
            hWnd->statusPartCount = count;
            int *edges = (int*)lParam;
            if (edges) {
                for (int i = 0; i < count; ++i) hWnd->statusRightEdges[i] = edges[i];
            }
            return TRUE;
        } else if (Msg == SB_SETTEXTA) {
            int part = (int)LOWORD(wParam);
            if (part >= 0 && part < 16 && lParam) {
                strncpy(hWnd->statusTexts[part], (const char*)lParam, 127);
                hWnd->statusTexts[part][127] = '\0';
            }
            return TRUE;
        }
    } else if (strcasecmp(hWnd->className, "ListBox") == 0) {
        if (Msg == LB_ADDSTRING) {
            if (!lParam) return LB_ERR;
            const char *str = (const char*)lParam;
            if (hWnd->listCount >= hWnd->listCap) {
                int newCap = hWnd->listCap == 0 ? 16 : hWnd->listCap * 2;
                hWnd->listItems = (char**)realloc(hWnd->listItems, (size_t)newCap * sizeof(char*));
                hWnd->itemDatas = (ULONG_PTR*)realloc(hWnd->itemDatas, (size_t)newCap * sizeof(ULONG_PTR));
                hWnd->listCap = newCap;
            }
            hWnd->listItems[hWnd->listCount] = strdup(str);
            hWnd->itemDatas[hWnd->listCount] = 0;
            int idx = hWnd->listCount++;
            return idx;
        } else if (Msg == LB_RESETCONTENT) {
            for (int i = 0; i < hWnd->listCount; ++i) {
                if (hWnd->listItems[i]) free(hWnd->listItems[i]);
            }
            hWnd->listCount = 0;
            hWnd->selIndex = LB_ERR;
            hWnd->topIndex = 0;
            hWnd->hoverIndex = -1;
            return 0;
        } else if (Msg == LB_SETCURSEL) {
            int idx = (int)wParam;
            if (idx < -1 || idx >= hWnd->listCount) idx = LB_ERR;
            hWnd->selIndex = idx;
            zp_macos_sync_listbox_top(hWnd);
            return (idx >= 0) ? idx : LB_ERR;
        } else if (Msg == LB_GETCURSEL) {
            return (hWnd->selIndex >= 0 && hWnd->selIndex < hWnd->listCount) ? hWnd->selIndex : LB_ERR;
        } else if (Msg == LB_GETCOUNT) {
            return hWnd->listCount;
        } else if (Msg == LB_GETTEXT) {
            int idx = (int)wParam;
            char *outBuf = (char*)lParam;
            if (idx < 0 || idx >= hWnd->listCount || !outBuf) return LB_ERR;
            strcpy(outBuf, hWnd->listItems[idx] ? hWnd->listItems[idx] : "");
            return (LRESULT)strlen(outBuf);
        } else if (Msg == LB_GETTEXTLEN) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return LB_ERR;
            return (LRESULT)strlen(hWnd->listItems[idx] ? hWnd->listItems[idx] : "");
        } else if (Msg == LB_SETITEMDATA) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return LB_ERR;
            hWnd->itemDatas[idx] = (ULONG_PTR)lParam;
            return TRUE;
        } else if (Msg == LB_GETITEMDATA) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return LB_ERR;
            return (LRESULT)hWnd->itemDatas[idx];
        } else if (Msg == LB_SETITEMHEIGHT) {
            int ih = (int)LOWORD(lParam);
            if (ih < 8) ih = 8;
            hWnd->itemHeight = ih;
            return 0;
        } else if (Msg == LB_GETTOPINDEX) {
            return hWnd->topIndex;
        } else if (Msg == LB_SETTOPINDEX) {
            int idx = (int)wParam;
            if (idx < 0) idx = 0;
            int ih = (hWnd->itemHeight > 0) ? hWnd->itemHeight : 18;
            int vis = (hWnd->h - 4) / ih;
            if (vis < 1) vis = 1;
            int maxTop = hWnd->listCount - vis;
            if (maxTop < 0) maxTop = 0;
            if (idx > maxTop) idx = maxTop;
            hWnd->topIndex = idx;
            return 0;
        } else if (Msg == LB_ITEMFROMPOINT) {
            int y = (short)HIWORD(lParam);
            int itemHeight = (hWnd->itemHeight > 0) ? hWnd->itemHeight : 18;
            int idx = hWnd->topIndex + (y / itemHeight);
            if (idx < 0 || idx >= hWnd->listCount) return MAKEWPARAM(0, 1);
            return MAKEWPARAM(idx, 0);
        }
    } else if (strcasecmp(hWnd->className, "ComboBox") == 0) {
        if (Msg == CB_ADDSTRING) {
            if (!lParam) return CB_ERR;
            const char *str = (const char*)lParam;
            if (hWnd->listCount >= hWnd->listCap) {
                int newCap = hWnd->listCap == 0 ? 16 : hWnd->listCap * 2;
                hWnd->listItems = (char**)realloc(hWnd->listItems, (size_t)newCap * sizeof(char*));
                hWnd->itemDatas = (ULONG_PTR*)realloc(hWnd->itemDatas, (size_t)newCap * sizeof(ULONG_PTR));
                hWnd->listCap = newCap;
            }
            hWnd->listItems[hWnd->listCount] = strdup(str);
            hWnd->itemDatas[hWnd->listCount] = 0;
            int idx = hWnd->listCount++;
            return idx;
        } else if (Msg == CB_RESETCONTENT) {
            for (int i = 0; i < hWnd->listCount; ++i) {
                if (hWnd->listItems[i]) free(hWnd->listItems[i]);
            }
            hWnd->listCount = 0;
            hWnd->selIndex = CB_ERR;
            return 0;
        } else if (Msg == CB_SETCURSEL) {
            int idx = (int)wParam;
            if (idx < -1 || idx >= hWnd->listCount) idx = CB_ERR;
            hWnd->selIndex = idx;
            if (idx >= 0 && idx < hWnd->listCount && hWnd->listItems[idx]) {
                strncpy(hWnd->windowText, hWnd->listItems[idx], sizeof(hWnd->windowText) - 1);
                hWnd->windowText[sizeof(hWnd->windowText) - 1] = '\0';
            }
            return (idx >= 0) ? idx : CB_ERR;
        } else if (Msg == CB_GETCURSEL) {
            return (hWnd->selIndex >= 0 && hWnd->selIndex < hWnd->listCount) ? hWnd->selIndex : CB_ERR;
        } else if (Msg == CB_GETCOUNT) {
            return hWnd->listCount;
        } else if (Msg == CB_GETLBTEXT) {
            int idx = (int)wParam;
            char *outBuf = (char*)lParam;
            if (idx < 0 || idx >= hWnd->listCount || !outBuf) return CB_ERR;
            strcpy(outBuf, hWnd->listItems[idx] ? hWnd->listItems[idx] : "");
            return (LRESULT)strlen(outBuf);
        } else if (Msg == CB_GETLBTEXTLEN) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return CB_ERR;
            return (LRESULT)strlen(hWnd->listItems[idx] ? hWnd->listItems[idx] : "");
        } else if (Msg == CB_SETITEMDATA) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return CB_ERR;
            hWnd->itemDatas[idx] = (ULONG_PTR)lParam;
            return TRUE;
        } else if (Msg == CB_GETITEMDATA) {
            int idx = (int)wParam;
            if (idx < 0 || idx >= hWnd->listCount) return CB_ERR;
            return (LRESULT)hWnd->itemDatas[idx];
        }
    }

    if (hWnd->wndProc) return hWnd->wndProc(hWnd, Msg, wParam, lParam);
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

BOOL PostMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    SendMessageA(hWnd, Msg, wParam, lParam);
    return TRUE;
}

void PostQuitMessage(int nExitCode) {
    (void)nExitCode;
    s_quit_posted = TRUE;
    [NSApp stop:nil];
}

static ZPContentView* zp_macos_content_view_for_window(NSWindow *w) {
    if (!w) return nil;
    NSView *cv = [w contentView];
    if ([cv isKindOfClass:[ZPContentView class]]) return (ZPContentView *)cv;
    for (NSView *sub in [cv subviews]) {
        if ([sub isKindOfClass:[ZPContentView class]]) return (ZPContentView *)sub;
    }
    return nil;
}

static void zp_macos_dispatch_cocoa_event(NSEvent *event) {
    NSEventType type = [event type];
    if (type == NSEventTypeKeyDown || type == NSEventTypeKeyUp || type == NSEventTypeFlagsChanged ||
        type == NSEventTypeLeftMouseDown || type == NSEventTypeLeftMouseUp ||
        type == NSEventTypeRightMouseDown || type == NSEventTypeRightMouseUp ||
        type == NSEventTypeMouseMoved || type == NSEventTypeLeftMouseDragged ||
        type == NSEventTypeScrollWheel) {
        s_active_mods = zp_macos_relevant_mods([event modifierFlags]);
    }
    BOOL handled = NO;
    if (type == NSEventTypeKeyDown) {
        NSEventModifierFlags mods = s_active_mods;
        BOOL cmdOnlyQ = ((mods & NSEventModifierFlagCommand) != 0) &&
                        ((mods & (NSEventModifierFlagControl | NSEventModifierFlagShift | NSEventModifierFlagOption)) == 0) &&
                        (zp_macos_vk_from_event(event) == 'Q');
        if (cmdOnlyQ) {
            if (g_main_hwnd && zp_is_valid_hwnd(g_main_hwnd)) {
                SendMessageA(g_main_hwnd, WM_CLOSE, 0, 0);
            }
            handled = YES;
        } else if (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption)) {
            NSWindow *kw = [NSApp keyWindow];
            if (!kw) kw = [NSApp mainWindow];
            if (!kw && g_main_hwnd && zp_is_valid_hwnd(g_main_hwnd)) kw = g_main_hwnd->nsWindow;
            ZPContentView *cv = zp_macos_content_view_for_window(kw);
            if (cv) {
                handled = [cv performKeyEquivalent:event];
            }
        }
    }
    if (!handled) {
        [NSApp sendEvent:event];
    }
}

BOOL GetMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax) {
    (void)hWnd; (void)wMsgFilterMin; (void)wMsgFilterMax;
    ensure_nsapp();
    if (s_quit_posted) {
        if (lpMsg) {
            memset(lpMsg, 0, sizeof(MSG));
            lpMsg->message = WM_QUIT;
        }
        return FALSE;
    }

    @autoreleasepool {
        [NSApp updateWindows];
        s_has_pending_key_msg = FALSE;
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate distantFuture]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
        if (!event || s_quit_posted) {
            if (lpMsg) {
                memset(lpMsg, 0, sizeof(MSG));
                lpMsg->message = WM_QUIT;
            }
            return FALSE;
        }

        zp_macos_dispatch_cocoa_event(event);
        [NSApp updateWindows];

        if (lpMsg) {
            if (s_has_pending_key_msg) {
                *lpMsg = s_pending_key_msg;
                s_has_pending_key_msg = FALSE;
            } else {
                memset(lpMsg, 0, sizeof(MSG));
                lpMsg->time = (DWORD)([event timestamp] * 1000.0);
            }
        } else {
            s_has_pending_key_msg = FALSE;
        }
    }
    return !s_quit_posted;
}

BOOL PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    (void)hWnd; (void)wMsgFilterMin; (void)wMsgFilterMax;
    ensure_nsapp();
    if (s_quit_posted) {
        if (lpMsg) {
            memset(lpMsg, 0, sizeof(MSG));
            lpMsg->message = WM_QUIT;
        }
        return TRUE;
    }

    @autoreleasepool {
        [NSApp updateWindows];
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate distantPast]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:(wRemoveMsg & PM_REMOVE) ? YES : NO];
        if (!event) return FALSE;

        if (wRemoveMsg & PM_REMOVE) {
            s_has_pending_key_msg = FALSE;
            zp_macos_dispatch_cocoa_event(event);
            [NSApp updateWindows];
            if (lpMsg) {
                if (s_has_pending_key_msg) {
                    *lpMsg = s_pending_key_msg;
                    s_has_pending_key_msg = FALSE;
                } else {
                    memset(lpMsg, 0, sizeof(MSG));
                    lpMsg->time = (DWORD)([event timestamp] * 1000.0);
                }
            } else {
                s_has_pending_key_msg = FALSE;
            }
        } else if (lpMsg) {
            memset(lpMsg, 0, sizeof(MSG));
            lpMsg->time = (DWORD)([event timestamp] * 1000.0);
        }
    }
    return TRUE;
}

BOOL TranslateMessage(const MSG *lpMsg) {
    (void)lpMsg;
    return TRUE;
}

LRESULT DispatchMessageA(const MSG *lpMsg) {
    if (lpMsg && lpMsg->hwnd && lpMsg->message != 0) {
        LRESULT res = SendMessageA(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
        if (lpMsg->hwnd->nsView) {
            [lpMsg->hwnd->nsView setNeedsDisplay:YES];
        }
        return res;
    }
    return 0;
}

HDC GetDC(HWND hWnd) {
    if (!hWnd) return CreateCompatibleDC(NULL);
    HWND top = hWnd;
    while (!top->nsWindow && top->parent) top = top->parent;
    return top->hdcMem ? top->hdcMem : CreateCompatibleDC(NULL);
}

HDC GetWindowDC(HWND hWnd) {
    return GetDC(hWnd);
}

int ReleaseDC(HWND hWnd, HDC hDC) {
    (void)hWnd; (void)hDC;
    return 1;
}

HDC BeginPaint(HWND hWnd, LPPAINTSTRUCT lpPaint) {
    if (!hWnd || !lpPaint) return NULL;
    memset(lpPaint, 0, sizeof(PAINTSTRUCT));
    GetClientRect(hWnd, &lpPaint->rcPaint);
    lpPaint->hdc = GetDC(hWnd);
    return lpPaint->hdc;
}

BOOL EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint) {
    (void)hWnd; (void)lpPaint;
    return TRUE;
}

LONG_PTR SetWindowLongPtrA(HWND hWnd, int nIndex, LONG_PTR dwNewLong) {
    if (!hWnd) return 0;
    if (nIndex == GWLP_USERDATA) {
        LONG_PTR old = hWnd->userData;
        hWnd->userData = dwNewLong;
        return old;
    }
    if (nIndex == GWLP_WNDPROC) {
        WNDPROC old = hWnd->wndProc;
        hWnd->wndProc = (WNDPROC)dwNewLong;
        return (LONG_PTR)old;
    }
    return 0;
}

LONG_PTR GetWindowLongPtrA(HWND hWnd, int nIndex) {
    if (!hWnd) return 0;
    if (nIndex == GWLP_USERDATA) return hWnd->userData;
    if (nIndex == GWLP_WNDPROC) return (LONG_PTR)hWnd->wndProc;
    return 0;
}

BOOL SetWindowTextA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd) return FALSE;
    strncpy(hWnd->windowText, lpString ? lpString : "", sizeof(hWnd->windowText) - 1);
    if (hWnd->nsWindow) {
        [hWnd->nsWindow setTitle:[NSString stringWithUTF8String:hWnd->windowText]];
    }
    return TRUE;
}

int GetWindowTextA(HWND hWnd, LPSTR lpString, int nMaxCount) {
    if (!hWnd || !lpString || nMaxCount <= 0) return 0;
    strncpy(lpString, hWnd->windowText, (size_t)nMaxCount - 1);
    lpString[nMaxCount - 1] = '\0';
    return (int)strlen(lpString);
}

int GetWindowTextLengthA(HWND hWnd) {
    if (!hWnd) return 0;
    return (int)strlen(hWnd->windowText);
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

HWND SetFocus(HWND hWnd) {
    HWND old = g_focus_hwnd;
    g_focus_hwnd = hWnd;
    return old;
}

HWND GetFocus(void) {
    return g_focus_hwnd;
}

HWND SetCapture(HWND hWnd) {
    HWND old = g_capture_hwnd;
    g_capture_hwnd = hWnd;
    return old;
}

BOOL ReleaseCapture(void) {
    g_capture_hwnd = NULL;
    return TRUE;
}

HWND GetCapture(void) {
    return g_capture_hwnd;
}

BOOL EnableWindow(HWND hWnd, BOOL bEnable) {
    if (!hWnd) return FALSE;
    BOOL old = hWnd->enabled;
    hWnd->enabled = bEnable;
    return old;
}

BOOL IsWindowEnabled(HWND hWnd) {
    return hWnd ? hWnd->enabled : FALSE;
}

BOOL IsWindowVisible(HWND hWnd) {
    return hWnd ? hWnd->visible : FALSE;
}

HWND GetParent(HWND hWnd) {
    return hWnd ? hWnd->parent : NULL;
}

HWND GetAncestor(HWND hWnd, UINT gaFlags) {
    (void)gaFlags;
    HWND top = hWnd;
    while (top && !top->nsWindow && top->parent) top = top->parent;
    return top;
}

HWND GetDlgItem(HWND hDlg, int nIDDlgItem) {
    if (!hDlg) return NULL;
    for (int i = 0; i < hDlg->childCount; ++i) {
        if (hDlg->children[i] && hDlg->children[i]->idCtrl == nIDDlgItem) {
            return hDlg->children[i];
        }
    }
    return NULL;
}

int GetDlgCtrlID(HWND hWnd) {
    return hWnd ? hWnd->idCtrl : 0;
}

UINT IsDlgButtonChecked(HWND hDlg, int nIDButton) {
    HWND btn = GetDlgItem(hDlg, nIDButton);
    return btn ? (UINT)btn->checkState : 0;
}

UINT_PTR SetTimer(HWND hWnd, UINT_PTR nIDEvent, UINT uElapse, void *lpTimerFunc) {
    if (!hWnd || !zp_is_valid_hwnd(hWnd)) return 0;
    UINT_PTR effId = nIDEvent ? nIDEvent : 1;
    KillTimer(hWnd, effId);
    int slot = -1;
    for (int i = 0; i < ZP_MAX_MAC_TIMERS; ++i) {
        if (!g_mac_timers[i].timer) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return 0;
    NSTimeInterval interval = (uElapse < 1) ? 0.001 : ((NSTimeInterval)uElapse / 1000.0);
    NSTimer *timer = [[NSTimer scheduledTimerWithTimeInterval:interval
                                                     repeats:YES
                                                       block:^(NSTimer * _Nonnull t) {
        (void)t;
        if (!zp_is_valid_hwnd(hWnd)) return;
        if (lpTimerFunc) {
            typedef void (*ZP_TimerProc)(HWND, UINT, UINT_PTR, DWORD);
            ((ZP_TimerProc)lpTimerFunc)(hWnd, WM_TIMER, effId, GetTickCount());
        } else if (hWnd->wndProc) {
            hWnd->wndProc(hWnd, WM_TIMER, (WPARAM)effId, 0);
        }
        if (zp_is_valid_hwnd(hWnd) && hWnd->nsView) {
            [hWnd->nsView setNeedsDisplay:YES];
        }
    }] retain];
    g_mac_timers[slot].hwnd = hWnd;
    g_mac_timers[slot].id = effId;
    g_mac_timers[slot].timer = timer;
    return effId;
}

BOOL KillTimer(HWND hWnd, UINT_PTR uIDEvent) {
    BOOL found = FALSE;
    for (int i = 0; i < ZP_MAX_MAC_TIMERS; ++i) {
        if (g_mac_timers[i].timer && g_mac_timers[i].hwnd == hWnd && g_mac_timers[i].id == uIDEvent) {
            NSTimer *t = g_mac_timers[i].timer;
            g_mac_timers[i].hwnd = NULL;
            g_mac_timers[i].id = 0;
            g_mac_timers[i].timer = nil;
            [t invalidate];
            [t release];
            found = TRUE;
        }
    }
    return found;
}

BOOL TrackMouseEvent(LPTRACKMOUSEEVENT lpEventTrack) {
    (void)lpEventTrack;
    return TRUE;
}

HCURSOR SetCursor(HCURSOR hCursor) {
    (void)hCursor;
    return NULL;
}

HCURSOR LoadCursor(HINSTANCE hInstance, LPCSTR lpCursorName) {
    (void)hInstance; (void)lpCursorName;
    return (HCURSOR)0x1;
}

HICON LoadImageA(HINSTANCE hInst, LPCSTR name, UINT type, int cx, int cy, UINT fuLoad) {
    (void)hInst; (void)name; (void)type; (void)cx; (void)cy; (void)fuLoad;
    return (HICON)0x1;
}

BOOL GetCursorPos(LPPOINT lpPoint) {
    if (!lpPoint) return FALSE;
    g_cursor_pos = zp_macos_screen_cursor_pos();
    *lpPoint = g_cursor_pos;
    return TRUE;
}

SHORT GetAsyncKeyState(int vKey) {
    NSEventModifierFlags mods = s_active_mods | zp_macos_relevant_mods([NSEvent modifierFlags]);
    NSUInteger btns = [NSEvent pressedMouseButtons];
    if (vKey == VK_LBUTTON) return (btns & 1) ? (SHORT)0x8000 : 0;
    if (vKey == VK_RBUTTON) return (btns & 2) ? (SHORT)0x8000 : 0;
    if (vKey == VK_MBUTTON) return (btns & 4) ? (SHORT)0x8000 : 0;
    if (vKey == VK_CONTROL || vKey == VK_LCONTROL || vKey == VK_RCONTROL) {
        if (mods & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) {
            return (SHORT)0x8000;
        }
        return 0;
    }
    if (vKey == VK_SHIFT || vKey == VK_LSHIFT || vKey == VK_RSHIFT) {
        return (mods & NSEventModifierFlagShift) ? (SHORT)0x8000 : 0;
    }
    if (vKey == VK_MENU || vKey == VK_LMENU || vKey == VK_RMENU) {
        return (mods & NSEventModifierFlagOption) ? (SHORT)0x8000 : 0;
    }
    if (vKey >= 0 && vKey < 256) {
        return s_key_down[vKey] ? (SHORT)0x8000 : 0;
    }
    return 0;
}

SHORT GetKeyState(int vKey) {
    return GetAsyncKeyState(vKey);
}

int GetSystemMetrics(int nIndex) {
    NSScreen *screen = [NSScreen mainScreen];
    NSRect r = screen ? screen.frame : NSMakeRect(0, 0, 1920, 1080);
    if (nIndex == SM_CXSCREEN) return (int)r.size.width;
    if (nIndex == SM_CYSCREEN) return (int)r.size.height;
    return 0;
}

BOOL AdjustWindowRectEx(LPRECT lpRect, DWORD dwStyle, BOOL bMenu, DWORD dwExStyle) {
    (void)dwStyle; (void)bMenu; (void)dwExStyle;
    if (lpRect) {
        lpRect->top -= 28;
    }
    return TRUE;
}

/* =========================================================================
 * 4. Menu Management & Native macOS Menu Bar
 * ========================================================================= */
HMENU CreateMenu(void) {
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)calloc(1, sizeof(struct ZP_HMENU__));
    return (HMENU)m;
}

HMENU CreatePopupMenu(void) {
    return CreateMenu();
}

BOOL DestroyMenu(HMENU hMenu) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (m->items) free(m->items);
    free(m);
    return TRUE;
}

static void zp_macos_fill_menu_item_text(ZP_MenuItem *it, UINT uFlags, LPCSTR lpNewItem) {
    it->text[0] = '\0';
    it->shortcut[0] = '\0';
    if (!lpNewItem) return;
    if (uFlags & MF_OWNERDRAW) {
        /* Matches MenuItemVisual { char name[128]; char shortcut[64]; ... } */
        strncpy(it->text, lpNewItem, sizeof(it->text) - 1);
        it->text[sizeof(it->text) - 1] = '\0';
        strncpy(it->shortcut, lpNewItem + 128, sizeof(it->shortcut) - 1);
        it->shortcut[sizeof(it->shortcut) - 1] = '\0';
    } else {
        const char *tab = strchr(lpNewItem, '\t');
        if (tab) {
            size_t nlen = (size_t)(tab - lpNewItem);
            if (nlen >= sizeof(it->text)) nlen = sizeof(it->text) - 1;
            memcpy(it->text, lpNewItem, nlen);
            it->text[nlen] = '\0';
            strncpy(it->shortcut, tab + 1, sizeof(it->shortcut) - 1);
            it->shortcut[sizeof(it->shortcut) - 1] = '\0';
        } else {
            strncpy(it->text, lpNewItem, sizeof(it->text) - 1);
            it->text[sizeof(it->text) - 1] = '\0';
        }
    }
}

static BOOL zp_macos_menu_contains(HMENU root, HMENU target) {
    if (!root || !target) return FALSE;
    if (root == target) return TRUE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)root;
    for (int i = 0; i < m->count; ++i) {
        if (m->items[i].subMenu && zp_macos_menu_contains(m->items[i].subMenu, target)) {
            return TRUE;
        }
    }
    return FALSE;
}

static void zp_macos_refresh_menu_if_bound(HMENU hMenu) {
    if (s_in_refresh_menu || !hMenu || !g_main_hwnd || !zp_is_valid_hwnd(g_main_hwnd)) return;
    if (g_main_hwnd->hMenu && zp_macos_menu_contains(g_main_hwnd->hMenu, hMenu)) {
        s_in_refresh_menu = TRUE;
        SetMenu(g_main_hwnd, g_main_hwnd->hMenu);
        s_in_refresh_menu = FALSE;
    }
}

static ZP_MenuItem* zp_macos_find_menu_item(HMENU hMenu, UINT uId, BOOL byPos) {
    if (!hMenu) return NULL;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (byPos) {
        return (uId < (UINT)m->count) ? &m->items[uId] : NULL;
    }
    for (int i = 0; i < m->count; ++i) {
        if (!(m->items[i].flags & MF_POPUP) && m->items[i].id == uId) {
            return &m->items[i];
        }
        if (m->items[i].subMenu) {
            ZP_MenuItem *sub = zp_macos_find_menu_item(m->items[i].subMenu, uId, FALSE);
            if (sub) return sub;
        }
    }
    return NULL;
}

static void zp_macos_parse_shortcut(const char *shortcut, NSString **outKey, NSEventModifierFlags *outMask) {
    if (outKey) *outKey = @"";
    if (outMask) *outMask = 0;
    if (!shortcut || !shortcut[0]) return;

    BOOL hasCtrl = NO, hasShift = NO, hasAlt = NO, hasCmd = NO;
    char keyBuf[32];
    keyBuf[0] = '\0';

    const char *p = shortcut;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (strcmp(p, "+") == 0) {
            strcpy(keyBuf, "+");
            break;
        }
        const char *plus = strchr(p, '+');
        char tok[32];
        size_t len = plus ? (size_t)(plus - p) : strlen(p);
        if (len >= sizeof(tok)) len = sizeof(tok) - 1;
        memcpy(tok, p, len);
        tok[len] = '\0';
        while (len > 0 && tok[len - 1] == ' ') tok[--len] = '\0';

        if (strcasecmp(tok, "Ctrl") == 0 || strcasecmp(tok, "Control") == 0) {
            hasCtrl = YES;
        } else if (strcasecmp(tok, "Shift") == 0) {
            hasShift = YES;
        } else if (strcasecmp(tok, "Alt") == 0 || strcasecmp(tok, "Opt") == 0 || strcasecmp(tok, "Option") == 0) {
            hasAlt = YES;
        } else if (strcasecmp(tok, "Cmd") == 0 || strcasecmp(tok, "Command") == 0) {
            hasCmd = YES;
        } else {
            strncpy(keyBuf, tok, sizeof(keyBuf) - 1);
            keyBuf[sizeof(keyBuf) - 1] = '\0';
        }
        if (!plus) break;
        p = plus + 1;
    }

    if (!keyBuf[0]) return;
    if (hasAlt && strcasecmp(keyBuf, "F4") == 0) return;

    if (strlen(keyBuf) == 1) {
        unsigned char c = (unsigned char)keyBuf[0];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)('a' + (c - 'A'));
        NSEventModifierFlags mask = 0;
        /* Keep Ctrl+Q (Close Canvas) on Control so Cmd+Q remains Quit ZuPather */
        if (hasCtrl && !hasShift && !hasAlt && !hasCmd && c == 'q') {
            mask = NSEventModifierFlagControl;
        } else {
            if (hasCtrl || hasCmd) mask |= NSEventModifierFlagCommand;
            if (hasShift) mask |= NSEventModifierFlagShift;
            if (hasAlt)   mask |= NSEventModifierFlagOption;
        }
        if (outKey) *outKey = [NSString stringWithFormat:@"%c", (char)c];
        if (outMask) *outMask = mask;
    }
}

BOOL AppendMenuA(HMENU hMenu, UINT uFlags, UINT_PTR uIDNewItem, LPCSTR lpNewItem) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (m->count >= m->capacity) {
        int newCap = m->capacity == 0 ? 8 : m->capacity * 2;
        m->items = (ZP_MenuItem*)realloc(m->items, (size_t)newCap * sizeof(ZP_MenuItem));
        m->capacity = newCap;
    }
    ZP_MenuItem *it = &m->items[m->count++];
    memset(it, 0, sizeof(ZP_MenuItem));
    it->flags = uFlags;
    it->id = uIDNewItem;
    zp_macos_fill_menu_item_text(it, uFlags, lpNewItem);
    if (uFlags & MF_POPUP) {
        it->subMenu = (HMENU)uIDNewItem;
    }
    return TRUE;
}

BOOL EnableMenuItem(HMENU hMenu, UINT uIDEnableItem, UINT uEnable) {
    ZP_MenuItem *it = zp_macos_find_menu_item(hMenu, uIDEnableItem, (uEnable & MF_BYPOSITION) != 0);
    if (!it) return FALSE;
    UINT mask = MF_GRAYED | MF_DISABLED;
    it->flags = (it->flags & ~mask) | (uEnable & mask);
    zp_macos_refresh_menu_if_bound(hMenu);
    return TRUE;
}

BOOL CheckMenuItem(HMENU hMenu, UINT uIDCheckItem, UINT uCheck) {
    ZP_MenuItem *it = zp_macos_find_menu_item(hMenu, uIDCheckItem, (uCheck & MF_BYPOSITION) != 0);
    if (!it) return FALSE;
    it->flags = (it->flags & ~MF_CHECKED) | (uCheck & MF_CHECKED);
    zp_macos_refresh_menu_if_bound(hMenu);
    return TRUE;
}

HMENU GetSubMenu(HMENU hMenu, int nPos) {
    if (!hMenu) return NULL;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (nPos >= 0 && nPos < m->count) {
        return m->items[nPos].subMenu;
    }
    return NULL;
}

HMENU GetMenu(HWND hWnd) {
    return hWnd ? hWnd->hMenu : NULL;
}

#define ZP_ID_MENU_HELP_ABOUT 351

static NSMenu* build_nsmenu_from_zp(HMENU hMenu, HWND hwndTarget) {
    if (!hMenu) return nil;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    NSMenu *nsMenu = [[NSMenu alloc] initWithTitle:@""];
    [nsMenu setAutoenablesItems:NO];

    for (int i = 0; i < m->count; ++i) {
        ZP_MenuItem *it = &m->items[i];
        if (it->flags & MF_SEPARATOR) {
            [nsMenu addItem:[NSMenuItem separatorItem]];
        } else if (it->flags & MF_POPUP) {
            char clean[128];
            zp_macos_clean_menu_title(it->text, clean, sizeof(clean));
            NSString *title = [NSString stringWithUTF8String:clean];
            if (!title) title = @"";
            NSMenuItem *subItem = [[NSMenuItem alloc] initWithTitle:title
                                                             action:nil
                                                      keyEquivalent:@""];
            if (it->subMenu) {
                NSMenu *sub = build_nsmenu_from_zp(it->subMenu, hwndTarget);
                if (sub) {
                    [sub setTitle:title];
                    [subItem setSubmenu:sub];
                    [sub release];
                }
            }
            [nsMenu addItem:subItem];
            [subItem release];
        } else {
            char clean[128];
            zp_macos_clean_menu_title(it->text, clean, sizeof(clean));
            NSString *title = [NSString stringWithUTF8String:clean];
            if (!title) title = @"";
            NSString *keyEq = @"";
            NSEventModifierFlags keyMask = 0;
            zp_macos_parse_shortcut(it->shortcut, &keyEq, &keyMask);
            NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title
                                                          action:@selector(onMenuItemTriggered:)
                                                   keyEquivalent:keyEq];
            if (keyEq.length > 0) {
                [item setKeyEquivalentModifierMask:keyMask];
            }
            item.tag = (NSInteger)it->id;
            [item setTarget:[NSApp delegate]];
            [item setEnabled:(it->flags & (MF_GRAYED | MF_DISABLED)) ? NO : YES];
            [item setState:(it->flags & MF_CHECKED) ? NSControlStateValueOn : NSControlStateValueOff];
            [nsMenu addItem:item];
            [item release];
        }
    }
    return nsMenu;
}

BOOL SetMenu(HWND hWnd, HMENU hMenu) {
    if (!hWnd) return FALSE;
    hWnd->hMenu = hMenu;

    if (hWnd->nsWindow && hWnd->nsView && (hWnd->style & WS_CAPTION)) {
        if (!hWnd->menuBarView) {
            NSView *client = hWnd->nsView;
            NSRect curFrame = [hWnd->nsWindow contentView].frame;
            CGFloat cw = curFrame.size.width;
            CGFloat ch = curFrame.size.height;
            ZPContainerView *container = [[ZPContainerView alloc] initWithFrame:NSMakeRect(0, 0, cw, ch)];
            ZPMenuBarView *bar = [[ZPMenuBarView alloc] initWithFrame:NSMakeRect(0, 0, cw, ZP_MACOS_MENUBAR_H)];
            bar->hwndOwner = hWnd;
            bar->hoverIdx = -1;
            bar->activeIdx = -1;
            container->menuBarView = bar;
            container->clientView = client;
            [client retain];
            [hWnd->nsWindow setContentView:container];
            [container addSubview:bar];
            [client setFrame:NSMakeRect(0, ZP_MACOS_MENUBAR_H, cw, MAX(1.0, ch - ZP_MACOS_MENUBAR_H))];
            [container addSubview:client];
            [client release];
            [container release];
            hWnd->menuBarView = bar;
            [(ZPContentView *)client updateWindowSize];
            [hWnd->nsWindow makeFirstResponder:client];
        } else {
            ((ZPMenuBarView *)hWnd->menuBarView)->hwndOwner = hWnd;
            [hWnd->menuBarView setNeedsDisplay:YES];
        }
    }

    NSMenu *appleMenu = build_nsmenu_from_zp(hMenu, hWnd);
    if (appleMenu) {
        NSMenuItem *appItem = [[NSMenuItem alloc] initWithTitle:@"ZuPather" action:nil keyEquivalent:@""];
        NSMenu *appSub = [[NSMenu alloc] initWithTitle:@"ZuPather"];
        [appSub setAutoenablesItems:NO];

        NSMenuItem *aboutItem = [[NSMenuItem alloc] initWithTitle:@"About ZuPather..."
                                                           action:@selector(onMenuItemTriggered:)
                                                    keyEquivalent:@""];
        aboutItem.tag = ZP_ID_MENU_HELP_ABOUT;
        [aboutItem setTarget:[NSApp delegate]];
        [appSub addItem:aboutItem];
        [aboutItem release];

        [appSub addItem:[NSMenuItem separatorItem]];

        NSMenuItem *hideItem = [[NSMenuItem alloc] initWithTitle:@"Hide ZuPather"
                                                          action:@selector(hide:)
                                                   keyEquivalent:@""];
        [hideItem setTarget:NSApp];
        [appSub addItem:hideItem];
        [hideItem release];

        NSMenuItem *hideOthers = [[NSMenuItem alloc] initWithTitle:@"Hide Others"
                                                            action:@selector(hideOtherApplications:)
                                                     keyEquivalent:@""];
        [hideOthers setTarget:NSApp];
        [appSub addItem:hideOthers];
        [hideOthers release];

        NSMenuItem *showAll = [[NSMenuItem alloc] initWithTitle:@"Show All"
                                                         action:@selector(unhideAllApplications:)
                                                  keyEquivalent:@""];
        [showAll setTarget:NSApp];
        [appSub addItem:showAll];
        [showAll release];

        [appSub addItem:[NSMenuItem separatorItem]];

        NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:@"Quit ZuPather"
                                                          action:@selector(onQuitMenuItem:)
                                                   keyEquivalent:@"q"];
        [quitItem setTarget:[NSApp delegate]];
        [appSub addItem:quitItem];
        [quitItem release];

        [appItem setSubmenu:appSub];
        [appSub release];
        [appleMenu insertItem:appItem atIndex:0];
        [appItem release];

        [NSApp setMainMenu:appleMenu];
        [appleMenu release];
    }
    return TRUE;
}

BOOL DrawMenuBar(HWND hWnd) {
    if (hWnd && hWnd->hMenu) {
        SetMenu(hWnd, hWnd->hMenu);
    }
    return TRUE;
}

BOOL TrackPopupMenu(HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *prcRect) {
    (void)uFlags; (void)nReserved; (void)prcRect;
    if (!hMenu || !hWnd || !hWnd->nsView) return FALSE;
    NSMenu *popup = build_nsmenu_from_zp(hMenu, hWnd);
    if (popup) {
        NSPoint pt = NSMakePoint(x, y);
        [popup popUpMenuPositioningItem:nil atLocation:pt inView:hWnd->nsView];
        return TRUE;
    }
    return FALSE;
}

int GetMenuItemCount(HMENU hMenu) {
    if (!hMenu) return 0;
    return ((struct ZP_HMENU__*)hMenu)->count;
}

UINT GetMenuItemID(HMENU hMenu, int nPos) {
    if (!hMenu) return (UINT)-1;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (nPos >= 0 && nPos < m->count) {
        return (UINT)m->items[nPos].id;
    }
    return (UINT)-1;
}

int GetMenuStringA(HMENU hMenu, UINT uIDItem, LPSTR lpString, int cchMax, UINT flags) {
    (void)flags;
    if (!hMenu || !lpString || cchMax <= 0) return 0;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if (m->items[i].id == uIDItem) {
            strncpy(lpString, m->items[i].text, (size_t)cchMax - 1);
            lpString[cchMax - 1] = '\0';
            return (int)strlen(lpString);
        }
    }
    return 0;
}

BOOL DeleteMenu(HMENU hMenu, UINT uPosition, UINT uFlags) {
    (void)uFlags;
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (uPosition < (UINT)m->count) {
        for (int i = (int)uPosition; i < m->count - 1; ++i) {
            m->items[i] = m->items[i + 1];
        }
        m->count--;
        return TRUE;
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
    ZP_MenuItem *it = zp_macos_find_menu_item(hMenu, uPosition, (uFlags & MF_BYPOSITION) != 0);
    if (!it) return FALSE;
    it->flags = uFlags & ~(MF_BYPOSITION | MF_BYCOMMAND);
    it->id = uIDNewItem;
    if (uFlags & MF_POPUP) {
        it->subMenu = (HMENU)uIDNewItem;
    }
    zp_macos_fill_menu_item_text(it, uFlags, lpNewItem);
    zp_macos_refresh_menu_if_bound(hMenu);
    return TRUE;
}

UINT GetMenuState(HMENU hMenu, UINT uId, UINT uFlags) {
    ZP_MenuItem *it = zp_macos_find_menu_item(hMenu, uId, (uFlags & MF_BYPOSITION) != 0);
    return it ? it->flags : (UINT)-1;
}

/* =========================================================================
 * 5. Accelerators, Hooks & Multimedia Timers
 * ========================================================================= */
struct ZP_HACCEL__ {
    ACCEL *accels;
    int    count;
};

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
    if (!lpMsg || lpMsg->message != WM_KEYDOWN) return 0;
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
            if (target->nsView) [target->nsView setNeedsDisplay:YES];
            return 1;
        }
    }
    return 0;
}

BOOL DestroyAcceleratorTable(HACCEL hAccel) {
    if (!hAccel) return FALSE;
    if (g_active_accel == hAccel) g_active_accel = NULL;
    struct ZP_HACCEL__ *h = (struct ZP_HACCEL__*)hAccel;
    if (h->accels) free(h->accels);
    free(h);
    return TRUE;
}

HHOOK SetWindowsHookExA(int idHook, HOOKPROC lpfn, HINSTANCE hmod, DWORD dwThreadId) {
    (void)idHook; (void)lpfn; (void)hmod; (void)dwThreadId;
    return (HHOOK)0x1;
}

BOOL UnhookWindowsHookEx(HHOOK hhk) {
    (void)hhk;
    return TRUE;
}

LRESULT CallNextHookEx(HHOOK hhk, int nCode, WPARAM wParam, LPARAM lParam) {
    (void)hhk; (void)nCode; (void)wParam; (void)lParam;
    return 0;
}

UINT timeBeginPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

UINT timeEndPeriod(UINT uPeriod) {
    (void)uPeriod;
    return 0;
}

/* =========================================================================
 * 6. Common Dialogs & Clipboard
 * ========================================================================= */
int MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    (void)hWnd;
    ensure_nsapp();

    NSAlert *alert = [[NSAlert alloc] init];
    [alert setMessageText:[NSString stringWithUTF8String:lpCaption ? lpCaption : "Alert"]];
    [alert setInformativeText:[NSString stringWithUTF8String:lpText ? lpText : ""]];

    if (uType & MB_ICONERROR) {
        [alert setAlertStyle:NSAlertStyleCritical];
    } else if (uType & MB_ICONWARNING) {
        [alert setAlertStyle:NSAlertStyleWarning];
    } else {
        [alert setAlertStyle:NSAlertStyleInformational];
    }

    [alert addButtonWithTitle:@"OK"];
    [alert runModal];
    return 1;
}

static NSArray<NSString*>* zp_parse_ofn_pattern_exts(const char *pattern, BOOL *out_allow_all) {
    if (out_allow_all) *out_allow_all = NO;
    if (!pattern || !pattern[0]) {
        if (out_allow_all) *out_allow_all = YES;
        return nil;
    }
    NSMutableArray<NSString*> *exts = [NSMutableArray array];
    const char *p = pattern;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ';') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ';') p++;
        size_t len = (size_t)(p - start);
        while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) len--;
        if (len == 0) continue;
        if ((len == 3 && strncmp(start, "*.*", 3) == 0) || (len == 1 && start[0] == '*')) {
            if (out_allow_all) *out_allow_all = YES;
            return nil;
        }
        const char *dot = NULL;
        for (size_t i = 0; i < len; ++i) {
            if (start[i] == '.') dot = start + i;
        }
        if (dot && (size_t)(dot - start + 1) < len) {
            const char *extStart = dot + 1;
            size_t extLen = len - (size_t)(extStart - start);
            BOOL wildcard = NO;
            for (size_t i = 0; i < extLen; ++i) {
                if (extStart[i] == '*' || extStart[i] == '?') wildcard = YES;
            }
            if (!wildcard && extLen > 0) {
                NSString *ext = [[[NSString alloc] initWithBytes:extStart
                                                          length:extLen
                                                        encoding:NSUTF8StringEncoding] autorelease];
                if (ext && ext.length > 0) {
                    NSString *lower = [ext lowercaseString];
                    if (![exts containsObject:lower]) [exts addObject:lower];
                }
            }
        }
    }
    if (exts.count == 0) {
        if (out_allow_all) *out_allow_all = YES;
        return nil;
    }
    return exts;
}

static NSArray<NSString*>* zp_parse_ofn_filter_exts(LPCSTR filter, DWORD filterIndex) {
    if (!filter || !filter[0]) return nil;
    DWORD target = (filterIndex >= 1) ? filterIndex : 1;
    DWORD cur = 0;
    const char *p = filter;
    while (*p) {
        p += strlen(p) + 1; /* skip label */
        if (!*p) break;
        const char *pattern = p;
        p += strlen(p) + 1; /* advance past pattern */
        cur++;
        if (cur == target) {
            BOOL allowAll = NO;
            return zp_parse_ofn_pattern_exts(pattern, &allowAll);
        }
    }
    return nil;
}

static DWORD zp_find_ofn_filter_index_for_path(LPCSTR filter, const char *path, DWORD fallback) {
    if (!filter || !filter[0] || !path || !path[0]) return fallback;
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    const char *dot = strrchr(base, '.');
    if (!dot || !dot[1]) return fallback;
    NSString *chosenExt = [[NSString stringWithUTF8String:(dot + 1)] lowercaseString];
    if (!chosenExt) return fallback;

    DWORD idx = 0;
    DWORD wildcardIdx = 0;
    const char *p = filter;
    while (*p) {
        p += strlen(p) + 1;
        if (!*p) break;
        const char *pattern = p;
        p += strlen(p) + 1;
        idx++;
        BOOL allowAll = NO;
        NSArray<NSString*> *exts = zp_parse_ofn_pattern_exts(pattern, &allowAll);
        if (allowAll && wildcardIdx == 0) wildcardIdx = idx;
        if (exts && [exts containsObject:chosenExt]) return idx;
    }
    return wildcardIdx ? wildcardIdx : fallback;
}

static void zp_apply_ofn_filters_to_panel(NSSavePanel *panel, LPOPENFILENAMEA ofn) {
    if (!panel || !ofn || !ofn->lpstrFilter || !ofn->lpstrFilter[0]) return;
    NSArray<NSString*> *exts = zp_parse_ofn_filter_exts(ofn->lpstrFilter, ofn->nFilterIndex);
    if (exts && exts.count > 0) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [panel setAllowedFileTypes:exts];
#pragma clang diagnostic pop
        [panel setAllowsOtherFileTypes:YES];
    }
}

BOOL GetOpenFileNameA(LPOPENFILENAMEA ofn) {
    if (!ofn || !ofn->lpstrFile || ofn->nMaxFile == 0) return FALSE;
    ensure_nsapp();

    NSOpenPanel *panel = [NSOpenPanel openPanel];
    [panel setCanChooseFiles:YES];
    [panel setCanChooseDirectories:NO];
    [panel setAllowsMultipleSelection:NO];

    if (ofn->lpstrTitle && ofn->lpstrTitle[0]) {
        NSString *title = [NSString stringWithUTF8String:ofn->lpstrTitle];
        if (title) [panel setTitle:title];
    }
    if (ofn->lpstrInitialDir && ofn->lpstrInitialDir[0]) {
        NSString *dir = [NSString stringWithUTF8String:ofn->lpstrInitialDir];
        if (dir) [panel setDirectoryURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
    }
    zp_apply_ofn_filters_to_panel(panel, ofn);

    if ([panel runModal] == NSModalResponseOK) {
        NSURL *url = [panel URL];
        if (url && url.path) {
            const char *chosen = [url.path UTF8String];
            if (chosen) {
                strncpy(ofn->lpstrFile, chosen, ofn->nMaxFile - 1);
                ofn->lpstrFile[ofn->nMaxFile - 1] = '\0';
                ofn->nFilterIndex = zp_find_ofn_filter_index_for_path(ofn->lpstrFilter, chosen, ofn->nFilterIndex);
                return TRUE;
            }
        }
    }
    return FALSE;
}

BOOL GetSaveFileNameA(LPOPENFILENAMEA ofn) {
    if (!ofn || !ofn->lpstrFile || ofn->nMaxFile == 0) return FALSE;
    ensure_nsapp();

    NSSavePanel *panel = [NSSavePanel savePanel];
    if (ofn->lpstrTitle && ofn->lpstrTitle[0]) {
        NSString *title = [NSString stringWithUTF8String:ofn->lpstrTitle];
        if (title) [panel setTitle:title];
    }
    const char *initDir = (ofn->lpstrInitialDir && ofn->lpstrInitialDir[0]) ? ofn->lpstrInitialDir : NULL;
    const char *nameOnly = NULL;
    char dirBuf[1024] = {0};
    if (ofn->lpstrFile[0]) {
        const char *s1 = strrchr(ofn->lpstrFile, '/');
        const char *s2 = strrchr(ofn->lpstrFile, '\\');
        const char *sep = (s1 && s2) ? ((s1 > s2) ? s1 : s2) : (s1 ? s1 : s2);
        if (sep) {
            size_t dlen = (size_t)(sep - ofn->lpstrFile);
            if (!initDir && dlen > 0 && dlen < sizeof(dirBuf)) {
                memcpy(dirBuf, ofn->lpstrFile, dlen);
                dirBuf[dlen] = '\0';
                initDir = dirBuf;
            }
            nameOnly = sep + 1;
        } else {
            nameOnly = ofn->lpstrFile;
        }
    }
    if (initDir && initDir[0]) {
        NSString *dir = [NSString stringWithUTF8String:initDir];
        if (dir) [panel setDirectoryURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
    }
    if (nameOnly && nameOnly[0]) {
        NSString *name = [NSString stringWithUTF8String:nameOnly];
        if (name) [panel setNameFieldStringValue:name];
    }
    zp_apply_ofn_filters_to_panel(panel, ofn);

    if ([panel runModal] == NSModalResponseOK) {
        NSURL *url = [panel URL];
        if (url && url.path) {
            const char *chosen = [url.path UTF8String];
            if (chosen) {
                strncpy(ofn->lpstrFile, chosen, ofn->nMaxFile - 1);
                ofn->lpstrFile[ofn->nMaxFile - 1] = '\0';
                ofn->nFilterIndex = zp_find_ofn_filter_index_for_path(ofn->lpstrFilter, chosen, ofn->nFilterIndex);
                return TRUE;
            }
        }
    }
    return FALSE;
}

DWORD GetTickCount(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (DWORD)((tv.tv_sec * 1000) + (tv.tv_usec / 1000));
}

void GetLocalTime(LPSYSTEMTIME lpSystemTime) {
    if (!lpSystemTime) return;
    time_t t = time(NULL);
    struct tm tm_val;
    localtime_r(&t, &tm_val);

    lpSystemTime->wYear = (WORD)(tm_val.tm_year + 1900);
    lpSystemTime->wMonth = (WORD)(tm_val.tm_mon + 1);
    lpSystemTime->wDay = (WORD)tm_val.tm_mday;
    lpSystemTime->wDayOfWeek = (WORD)tm_val.tm_wday;
    lpSystemTime->wHour = (WORD)tm_val.tm_hour;
    lpSystemTime->wMinute = (WORD)tm_val.tm_min;
    lpSystemTime->wSecond = (WORD)tm_val.tm_sec;
    lpSystemTime->wMilliseconds = 0;
}

BOOL OpenClipboard(HWND hWndNewOwner) {
    (void)hWndNewOwner;
    return TRUE;
}

BOOL CloseClipboard(void) {
    return TRUE;
}

HANDLE GetClipboardData(UINT uFormat) {
    (void)uFormat;
    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    NSString *str = [pb stringForType:NSPasteboardTypeString];
    if (str) {
        return (HANDLE)[str UTF8String];
    }
    return NULL;
}

BOOL zp_macos_set_clipboard_text(const char *text) {
    if (!text) return FALSE;
    @autoreleasepool {
        NSPasteboard *pb = [NSPasteboard generalPasteboard];
        if (!pb) return FALSE;
        NSString *str = [NSString stringWithUTF8String:text];
        if (!str) return FALSE;
        [pb clearContents];
        return [pb setString:str forType:NSPasteboardTypeString] ? TRUE : FALSE;
    }
}

BOOL zp_macos_is_system_dark_mode(void) {
    @autoreleasepool {
        NSString *style = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
        if (style && [style caseInsensitiveCompare:@"Dark"] == NSOrderedSame) {
            return TRUE;
        }
        return FALSE;
    }
}

BOOL ShellExecuteA(HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile, LPCSTR lpParameters, LPCSTR lpDirectory, INT nShowCmd) {
    (void)hwnd; (void)lpOperation; (void)lpParameters; (void)lpDirectory; (void)nShowCmd;
    if (!lpFile) return FALSE;
    NSString *s = [NSString stringWithUTF8String:lpFile];
    NSURL *u = [NSURL URLWithString:s];
    if (!u || !u.scheme) {
        u = [NSURL fileURLWithPath:s];
    }
    return [[NSWorkspace sharedWorkspace] openURL:u];
}

/* =========================================================================
 * 7. Threading, Synchronization, COM & Miscellaneous Stubs
 * ========================================================================= */
#include <pthread.h>

typedef struct {
    LPTHREAD_START_ROUTINE start_routine;
    LPVOID param;
} ZP_THREAD_START_ARGS;

static void* zp_posix_thread_shim(void *arg) {
    ZP_THREAD_START_ARGS *args = (ZP_THREAD_START_ARGS*)arg;
    LPTHREAD_START_ROUTINE func = args->start_routine;
    LPVOID param = args->param;
    free(args);
    DWORD ret = func ? func(param) : 0;
    return (void*)(intptr_t)ret;
}

HANDLE CreateThread(void *lpThreadAttributes, size_t dwStackSize, LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter, DWORD dwCreationFlags, LPDWORD lpThreadId) {
    (void)lpThreadAttributes; (void)dwStackSize; (void)dwCreationFlags;
    ZP_THREAD_START_ARGS *args = (ZP_THREAD_START_ARGS*)malloc(sizeof(ZP_THREAD_START_ARGS));
    if (!args) return NULL;
    args->start_routine = lpStartAddress;
    args->param = lpParameter;

    pthread_t *pth = (pthread_t*)malloc(sizeof(pthread_t));
    if (!pth) { free(args); return NULL; }
    if (pthread_create(pth, NULL, zp_posix_thread_shim, args) != 0) {
        free(pth);
        free(args);
        return NULL;
    }
    if (lpThreadId) *lpThreadId = (DWORD)(uintptr_t)*pth;
    return (HANDLE)pth;
}

DWORD WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    if (!hHandle) return 0xFFFFFFFF;
    pthread_t *pth = (pthread_t*)hHandle;
    (void)dwMilliseconds;
    pthread_join(*pth, NULL);
    return 0;
}

BOOL CloseHandle(HANDLE hObject) {
    if (!hObject) return FALSE;
    free(hObject);
    return TRUE;
}

BOOL SetForegroundWindow(HWND hWnd) {
    (void)hWnd;
    [NSApp activateIgnoringOtherApps:YES];
    return TRUE;
}

HRESULT CoInitialize(LPVOID pvReserved) { (void)pvReserved; return S_OK; }
HRESULT CoInitializeEx(LPVOID pvReserved, DWORD dwCoInit) { (void)pvReserved; (void)dwCoInit; return S_OK; }
void CoUninitialize(void) {}

BOOL CheckDlgButton(HWND hDlg, int nIDButton, UINT uCheck) {
    HWND btn = GetDlgItem(hDlg, nIDButton);
    if (btn) {
        SendMessageA(btn, BM_SETCHECK, (WPARAM)uCheck, 0);
        return TRUE;
    }
    return FALSE;
}

BOOL GetComboBoxInfo(HWND hwndCombo, PCOMBOBOXINFO pcbi) {
    if (!pcbi) return FALSE;
    memset(pcbi, 0, sizeof(COMBOBOXINFO));
    pcbi->cbSize = sizeof(COMBOBOXINFO);
    pcbi->hwndCombo = hwndCombo;
    pcbi->hwndItem = hwndCombo;
    pcbi->hwndList = hwndCombo;
    return TRUE;
}

HRESULT SetWindowTheme(HWND hwnd, LPCWSTR pszSubAppName, LPCWSTR pszSubIdList) {
    (void)hwnd; (void)pszSubAppName; (void)pszSubIdList;
    return S_OK;
}

DWORD GetLastError(void) {
    return (DWORD)errno;
}

void SetLastError(DWORD dwErrCode) {
    errno = (int)dwErrCode;
}

HWND GetDesktopWindow(void) {
    return NULL;
}

/* =========================================================================
 * 7.5 Extended Windowing, GDI & Platform Implementation
 * ========================================================================= */

ATOM RegisterClassA(const WNDCLASSA *wc) {
    if (!wc) return 0;
    WNDCLASSEXA ex;
    memset(&ex, 0, sizeof(ex));
    ex.cbSize = sizeof(ex);
    ex.style = wc->style;
    ex.lpfnWndProc = wc->lpfnWndProc;
    ex.cbClsExtra = wc->cbClsExtra;
    ex.cbWndExtra = wc->cbWndExtra;
    ex.hInstance = wc->hInstance;
    ex.hIcon = wc->hIcon;
    ex.hCursor = wc->hCursor;
    ex.hbrBackground = wc->hbrBackground;
    ex.lpszMenuName = wc->lpszMenuName;
    ex.lpszClassName = wc->lpszClassName;
    return RegisterClassExA(&ex);
}

BOOL RedrawWindow(HWND hWnd, const RECT *lprcUpdate, HRGN hrgnUpdate, UINT flags) {
    (void)hrgnUpdate;
    if (!hWnd) return FALSE;
    if (flags & (RDW_INVALIDATE | RDW_ERASE)) {
        InvalidateRect(hWnd, lprcUpdate, (flags & RDW_ERASE) ? TRUE : FALSE);
    }
    if (flags & RDW_UPDATENOW) {
        UpdateWindow(hWnd);
    }
    return TRUE;
}

HDWP BeginDeferWindowPos(int nNumWindows) {
    (void)nNumWindows;
    return (HDWP)1;
}

HDWP DeferWindowPos(HDWP hWinPosInfo, HWND hWnd, HWND hWndInsertAfter, int x, int y, int cx, int cy, UINT uFlags) {
    SetWindowPos(hWnd, hWndInsertAfter, x, y, cx, cy, uFlags);
    return hWinPosInfo;
}

BOOL EndDeferWindowPos(HDWP hWinPosInfo) {
    (void)hWinPosInfo;
    return TRUE;
}

BOOL IsZoomed(HWND hWnd) {
    if (!hWnd || !hWnd->nsWindow) return FALSE;
    return [hWnd->nsWindow isZoomed] ? TRUE : FALSE;
}

BOOL IsIconic(HWND hWnd) {
    if (!hWnd || !hWnd->nsWindow) return FALSE;
    return [hWnd->nsWindow isMiniaturized] ? TRUE : FALSE;
}

HWND WindowFromPoint(POINT Point) {
    NSPoint p = NSMakePoint(Point.x, Point.y);
    NSInteger winNum = [NSWindow windowNumberAtPoint:p belowWindowWithWindowNumber:0];
    NSWindow *w = [NSApp windowWithWindowNumber:winNum];
    ZPContentView *cv = zp_macos_content_view_for_window(w);
    if (cv) {
        return cv->hwndOwner;
    }
    return NULL;
}

int GetWindowTextW(HWND hWnd, LPWSTR lpString, int nMaxCount) {
    if (!hWnd || !lpString || nMaxCount <= 0) return 0;
    char buf[1024];
    int len = GetWindowTextA(hWnd, buf, sizeof(buf));
    return MultiByteToWideChar(CP_UTF8, 0, buf, len, lpString, nMaxCount);
}

HMODULE GetModuleHandleA(LPCSTR lpModuleName) {
    (void)lpModuleName;
    return (HMODULE)0x400000;
}

HMODULE LoadLibraryA(LPCSTR lpLibFileName) {
    (void)lpLibFileName;
    return NULL;
}

FARPROC GetProcAddress(HMODULE hModule, LPCSTR lpProcName) {
    (void)hModule;
    (void)lpProcName;
    return NULL;
}

BOOL SetPropA(HWND hWnd, LPCSTR lpString, HANDLE hData) {
    if (!hWnd || !lpString) return FALSE;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) {
            hWnd->propValues[i] = hData;
            return TRUE;
        }
    }
    if (hWnd->propCount < 16) {
        strncpy(hWnd->propNames[hWnd->propCount], lpString, 47);
        hWnd->propNames[hWnd->propCount][47] = '\0';
        hWnd->propValues[hWnd->propCount] = hData;
        hWnd->propCount++;
        return TRUE;
    }
    return FALSE;
}

HANDLE GetPropA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd || !lpString) return NULL;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) {
            return hWnd->propValues[i];
        }
    }
    return NULL;
}

HANDLE RemovePropA(HWND hWnd, LPCSTR lpString) {
    if (!hWnd || !lpString) return NULL;
    for (int i = 0; i < hWnd->propCount; ++i) {
        if (strcmp(hWnd->propNames[i], lpString) == 0) {
            HANDLE val = hWnd->propValues[i];
            for (int j = i; j < hWnd->propCount - 1; ++j) {
                strncpy(hWnd->propNames[j], hWnd->propNames[j + 1], 48);
                hWnd->propValues[j] = hWnd->propValues[j + 1];
            }
            hWnd->propCount--;
            return val;
        }
    }
    return NULL;
}

HWND FindWindowExA(HWND hWndParent, HWND hWndChildAfter, LPCSTR lpszClass, LPCSTR lpszWindow) {
    (void)hWndChildAfter;
    if (!hWndParent) return NULL;
    for (int i = 0; i < hWndParent->childCount; ++i) {
        HWND c = hWndParent->children[i];
        if (!c) continue;
        BOOL matchClass = (!lpszClass || (c->className && strcmp(c->className, lpszClass) == 0));
        BOOL matchTitle = (!lpszWindow || (c->windowText && strcmp(c->windowText, lpszWindow) == 0));
        if (matchClass && matchTitle) return c;
    }
    return NULL;
}

BOOL IsMenu(HMENU hMenu) {
    return (hMenu != NULL);
}

BOOL GetMenuItemInfoA(HMENU hMenu, UINT item, BOOL fByPosition, LPMENUITEMINFOA lpmii) {
    if (!hMenu || !lpmii) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    ZP_MenuItem *found = NULL;
    if (fByPosition) {
        if (item < (UINT)m->count) found = &m->items[item];
    } else {
        for (int i = 0; i < m->count; ++i) {
            if (m->items[i].id == item) {
                found = &m->items[i];
                break;
            }
        }
    }
    if (!found) return FALSE;
    if (lpmii->fMask & MIIM_STATE) lpmii->fState = found->flags;
    if (lpmii->fMask & MIIM_ID) lpmii->wID = (UINT)found->id;
    if (lpmii->fMask & MIIM_SUBMENU) lpmii->hSubMenu = found->subMenu;
    if ((lpmii->fMask & MIIM_STRING) && lpmii->dwTypeData && lpmii->cch > 0) {
        strncpy(lpmii->dwTypeData, found->text, lpmii->cch - 1);
        lpmii->dwTypeData[lpmii->cch - 1] = '\0';
    }
    return TRUE;
}

BOOL GetMenuBarInfo(HWND hwnd, LONG idObject, LONG idItem, PMENUBARINFO pmbi) {
    (void)hwnd; (void)idObject; (void)idItem;
    if (!pmbi) return FALSE;
    memset(pmbi, 0, sizeof(*pmbi));
    pmbi->cbSize = sizeof(*pmbi);
    return TRUE;
}

DWORD timeGetTime(void) {
    return (DWORD)([[NSDate date] timeIntervalSince1970] * 1000.0);
}

DWORD GetCurrentThreadId(void) {
    return (DWORD)(uintptr_t)pthread_self();
}

void InitCommonControls(void) {
    /* No-op on macOS Cocoa */
}

HRESULT DwmSetWindowAttribute(HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute) {
    if (hwnd && zp_is_valid_hwnd(hwnd) && hwnd->nsWindow &&
        (dwAttribute == DWMWA_USE_IMMERSIVE_DARK_MODE ||
         dwAttribute == DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1)) {
        if (pvAttribute && cbAttribute >= sizeof(BOOL)) {
            BOOL wantDark = (*(const BOOL*)pvAttribute) ? TRUE : FALSE;
            if (@available(macOS 10.14, *)) {
                NSAppearanceName name = wantDark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
                NSAppearance *app = [NSAppearance appearanceNamed:name];
                if (app) [hwnd->nsWindow setAppearance:app];
            }
        } else {
            zp_macos_apply_window_appearance(hwnd->nsWindow);
        }
        if (hwnd->menuBarView) {
            [hwnd->menuBarView setNeedsDisplay:YES];
        }
    }
    return 0;
}

int WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar, LPSTR lpMultiByteStr, int cbMultiByte, LPCCH lpDefaultChar, LPBOOL lpUsedDefaultChar) {
    (void)CodePage; (void)dwFlags; (void)lpDefaultChar; (void)lpUsedDefaultChar;
    if (!lpWideCharStr) return 0;
    int srcLen = (cchWideChar < 0) ? (int)wcslen((const wchar_t*)lpWideCharStr) : cchWideChar;
    if (cbMultiByte <= 0 || !lpMultiByteStr) {
        return srcLen + ((cchWideChar < 0) ? 1 : 0);
    }
    int outLen = 0;
    for (int i = 0; i < srcLen && outLen < cbMultiByte - 1; ++i) {
        wchar_t wc = ((const wchar_t*)lpWideCharStr)[i];
        lpMultiByteStr[outLen++] = (wc < 128) ? (char)wc : '?';
    }
    if (cchWideChar < 0 && outLen < cbMultiByte) {
        lpMultiByteStr[outLen++] = '\0';
    } else if (outLen < cbMultiByte) {
        lpMultiByteStr[outLen] = '\0';
    }
    return outLen;
}

int MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, int cbMultiByte, LPWSTR lpWideCharStr, int cchWideChar) {
    (void)CodePage; (void)dwFlags;
    if (!lpMultiByteStr) return 0;
    int srcLen = (cbMultiByte < 0) ? (int)strlen(lpMultiByteStr) : cbMultiByte;
    if (cchWideChar <= 0 || !lpWideCharStr) {
        return srcLen + ((cbMultiByte < 0) ? 1 : 0);
    }
    int outLen = 0;
    for (int i = 0; i < srcLen && outLen < cchWideChar - 1; ++i) {
        ((wchar_t*)lpWideCharStr)[outLen++] = (unsigned char)lpMultiByteStr[i];
    }
    if (cbMultiByte < 0 && outLen < cchWideChar) {
        ((wchar_t*)lpWideCharStr)[outLen++] = 0;
    } else if (outLen < cchWideChar) {
        ((wchar_t*)lpWideCharStr)[outLen] = 0;
    }
    return outLen;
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
    NSScreen *mainScreen = [NSScreen mainScreen];
    NSRect frame = mainScreen ? [mainScreen frame] : NSMakeRect(0, 0, 1920, 1080);
    NSRect visibleFrame = mainScreen ? [mainScreen visibleFrame] : frame;

    lpmi->rcMonitor.left = (LONG)frame.origin.x;
    lpmi->rcMonitor.top = 0;
    lpmi->rcMonitor.right = (LONG)(frame.origin.x + frame.size.width);
    lpmi->rcMonitor.bottom = (LONG)frame.size.height;

    lpmi->rcWork.left = (LONG)visibleFrame.origin.x;
    lpmi->rcWork.top = (LONG)(frame.size.height - (visibleFrame.origin.y + visibleFrame.size.height));
    lpmi->rcWork.right = (LONG)(visibleFrame.origin.x + visibleFrame.size.width);
    lpmi->rcWork.bottom = (LONG)(lpmi->rcWork.top + visibleFrame.size.height);

    lpmi->dwFlags = MONITORINFOF_PRIMARY;
    return TRUE;
}

/* =========================================================================
 * 8. macOS Application Entry Point (main)
 * ========================================================================= */
extern int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow);
extern void load_zuma_config(void);
extern bool zupather_show_crash_report_from_file(const char *log_path);

#ifndef ZP_MACOS_VERSION_STR
#define ZP_MACOS_VERSION_STR "v0.7.2"
#endif

int main(int argc, char **argv) {
#if defined(__arm64__) || defined(__aarch64__)
    const char *arch_label = "arm64";
#else
    const char *arch_label = "x86_64";
#endif
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("ZuPather %s (macOS %s)\n", ZP_MACOS_VERSION_STR, arch_label);
            return 0;
        }
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("ZuPather %s (macOS %s)\n", ZP_MACOS_VERSION_STR, arch_label);
            printf("Usage: ZuPather [--version | -v] [--help | -h] [--crash-report <log_path>]\n");
            return 0;
        }
    }

    ensure_nsapp();

    if (argc >= 3 && strcmp(argv[1], "--crash-report") == 0) {
        load_zuma_config();
        zupather_show_crash_report_from_file(argv[2]);
        return 0;
    }

    return WinMain(NULL, NULL, (LPSTR)"", SW_SHOWNORMAL);
}

#endif /* __APPLE__ */
