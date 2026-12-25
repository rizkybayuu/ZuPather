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
        NSView *cv = [cur->nsWindow contentView];
        NSRect r = cv ? [cur->nsWindow convertRectToScreen:cv.frame] : [cur->nsWindow frame];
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

static int zp_macos_vk_from_event(NSEvent *event) {
    unsigned short keyCode = event.keyCode;
    switch (keyCode) {
        case 51:  return VK_BACK;
        case 117: return VK_DELETE;
        case 48:  return VK_TAB;
        case 36:
        case 76:  return VK_RETURN;
        case 53:  return VK_ESCAPE;
        case 49:  return VK_SPACE;
        case 123: return VK_LEFT;
        case 124: return VK_RIGHT;
        case 126: return VK_UP;
        case 125: return VK_DOWN;
        case 114: return VK_INSERT;
        case 122: return VK_F1;
        case 120: return VK_F2;
        case 24:  return VK_OEM_PLUS;
        case 27:  return VK_OEM_MINUS;
        case 43:  return VK_OEM_COMMA;
        case 47:  return VK_OEM_PERIOD;
        case 33:  return VK_OEM_4;
        case 30:  return VK_OEM_6;
        default:  break;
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
    }
    return 0;
}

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

    /* Hit-test child controls */
    for (int i = hwndOwner->childCount - 1; i >= 0; --i) {
        HWND child = hwndOwner->children[i];
        if (child && child->visible && child->enabled) {
            if (p.x >= child->x && p.x < child->x + child->w &&
                p.y >= child->y && p.y < child->y + child->h) {
                SetFocus(child);
                if (strcasecmp(child->className, "Button") == 0 || (child->style & BS_OWNERDRAW)) {
                    if (child->style & BS_AUTOCHECKBOX) {
                        if (child->userData) {
                            bool *pVal = (bool*)child->userData;
                            *pVal = !(*pVal);
                        }
                        child->checkState = !child->checkState;
                    }
                    SendMessageA(hwndOwner, WM_COMMAND, MAKEWPARAM(child->idCtrl, BN_CLICKED), (LPARAM)child);
                } else if (strcasecmp(child->className, "ListBox") == 0) {
                    int itemHeight = (child->itemHeight > 0) ? child->itemHeight : 18;
                    int clickedIdx = child->topIndex + (int)(p.y - child->y - 2) / itemHeight;
                    if (clickedIdx >= 0 && clickedIdx < child->listCount) {
                        child->selIndex = clickedIdx;
                        zp_macos_sync_listbox_top(child);
                        SendMessageA(hwndOwner, WM_COMMAND, MAKEWPARAM(child->idCtrl, LBN_SELCHANGE), (LPARAM)child);
                        if (event.clickCount >= 2 && zp_is_valid_hwnd(hwndOwner)) {
                            SendMessageA(hwndOwner, WM_COMMAND, MAKEWPARAM(child->idCtrl, LBN_DBLCLK), (LPARAM)child);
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
                    }
                    NSPoint menuPoint = NSMakePoint(child->x, child->y + child->h);
                    s_active_cb_selected_index = -1;
                    [cbMenu popUpMenuPositioningItem:(child->selIndex >= 0 && child->selIndex < child->listCount) ? [cbMenu itemAtIndex:child->selIndex] : nil
                                                                     atLocation:menuPoint
                                                                         inView:self];
                    if (s_active_cb_selected_index >= 0) {
                        child->selIndex = s_active_cb_selected_index;
                        if (child->selIndex >= 0 && child->selIndex < child->listCount && child->listItems[child->selIndex]) {
                            strncpy(child->windowText, child->listItems[child->selIndex], sizeof(child->windowText) - 1);
                            child->windowText[sizeof(child->windowText) - 1] = '\0';
                        }
                        SendMessageA(hwndOwner, WM_COMMAND, MAKEWPARAM(child->idCtrl, CBN_SELCHANGE), (LPARAM)child);
                    }
                } else if (child->wndProc) {
                    LPARAM lp = MAKELPARAM((int)(p.x - child->x), (int)(p.y - child->y));
                    child->wndProc(child, WM_LBUTTONDOWN, 0, lp);
                }
                [self setNeedsDisplay:YES];
                return;
            }
        }
    }

    SetFocus(hwndOwner);
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_LBUTTONDOWN, 0, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_LBUTTONUP, 0, lp);
    [self setNeedsDisplay:YES];
}

- (void)rightMouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_RBUTTONDOWN, 0, lp);
    [self setNeedsDisplay:YES];
}

- (void)rightMouseUp:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_RBUTTONUP, 0, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseMoved:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();
    for (int i = 0; i < hwndOwner->childCount; ++i) {
        HWND child = hwndOwner->children[i];
        if (!child || !child->visible || strcasecmp(child->className, "ListBox") != 0) continue;
        int newHover = -1;
        if (p.x >= child->x && p.x < child->x + child->w &&
            p.y >= child->y && p.y < child->y + child->h) {
            int ih = (child->itemHeight > 0) ? child->itemHeight : 18;
            int idx = child->topIndex + (int)(p.y - child->y - 2) / ih;
            if (idx >= 0 && idx < child->listCount) newHover = idx;
        }
        if (child->hoverIndex != newHover) {
            child->hoverIndex = newHover;
            [self setNeedsDisplay:YES];
        }
    }
    LPARAM lp = MAKELPARAM((int)p.x, (int)p.y);
    SendMessageA(hwndOwner, WM_MOUSEMOVE, 0, lp);
    [self setNeedsDisplay:YES];
}

- (void)mouseDragged:(NSEvent *)event {
    [self mouseMoved:event];
}

- (void)scrollWheel:(NSEvent *)event {
    if (!hwndOwner) return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    g_cursor_pos = zp_macos_screen_cursor_pos();

    double rawDelta = event.hasPreciseScrollingDeltas ? (event.scrollingDeltaY * 4.0) : (event.scrollingDeltaY * 40.0);
    int delta = (int)rawDelta;
    if (delta == 0 && event.scrollingDeltaY != 0.0) {
        delta = (event.scrollingDeltaY > 0.0) ? 120 : -120;
    }
    WPARAM wp = MAKEWPARAM(0, (WORD)(short)delta);

    for (int i = hwndOwner->childCount - 1; i >= 0; --i) {
        HWND child = hwndOwner->children[i];
        if (child && child->visible && child->enabled) {
            if (p.x >= child->x && p.x < child->x + child->w &&
                p.y >= child->y && p.y < child->y + child->h) {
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
        }
    }

    LPARAM lp = MAKELPARAM((int)g_cursor_pos.x, (int)g_cursor_pos.y);
    SendMessageA(hwndOwner, WM_MOUSEWHEEL, wp, lp);
    [self setNeedsDisplay:YES];
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
    if (!hwndOwner || !self.window || ![self.window isKeyWindow]) return NO;
    NSEventModifierFlags mods = event.modifierFlags;
    if (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) {
        [self keyDown:event];
        return YES;
    }
    return [super performKeyEquivalent:event];
}

- (void)keyDown:(NSEvent *)event {
    if (!hwndOwner) return;
    int vk = zp_macos_vk_from_event(event);
    NSEventModifierFlags mods = event.modifierFlags;
    BOOL hasModifier = (mods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0;

    /* Live typing & backspace for focused Edit child controls */
    if (!hasModifier && g_focus_hwnd && g_focus_hwnd->parent == hwndOwner &&
        strcasecmp(g_focus_hwnd->className, "Edit") == 0) {
        if (vk != VK_RETURN && vk != VK_ESCAPE && vk != VK_TAB) {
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
                        SendMessageA(hwndOwner, WM_COMMAND,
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
                                SendMessageA(hwndOwner, WM_COMMAND,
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

    /* MacBook Delete (keyCode 51) deletes canvas nodes when not editing text */
    if (vk == VK_BACK) {
        vk = VK_DELETE;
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

BOOL DestroyWindow(HWND hWnd) {
    if (!zp_is_valid_hwnd(hWnd)) return FALSE;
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
    BOOL sizeChanged = (hWnd->w != nWidth || hWnd->h != nHeight);
    hWnd->x = X; hWnd->y = Y; hWnd->w = nWidth; hWnd->h = nHeight;
    if (hWnd->nsWindow) {
        CGFloat sh = zp_primary_screen_height();
        NSRect content = NSMakeRect(X, sh - (CGFloat)(Y + nHeight), nWidth, nHeight);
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

        BOOL handled = NO;
        if ([event type] == NSEventTypeKeyDown &&
            ([event modifierFlags] & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) {
            NSWindow *kw = [NSApp keyWindow];
            if (kw && [[kw contentView] isKindOfClass:[ZPContentView class]]) {
                handled = [(ZPContentView *)[kw contentView] performKeyEquivalent:event];
            }
        }
        if (!handled) {
            [NSApp sendEvent:event];
        }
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
            [NSApp sendEvent:event];
            [NSApp updateWindows];
        }

        if (lpMsg) {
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
    CGEventFlags flags = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
    if (vKey == VK_CONTROL) {
        if ((flags & kCGEventFlagMaskControl) || (flags & kCGEventFlagMaskCommand)) {
            return (SHORT)0x8000;
        }
    } else if (vKey == VK_SHIFT) {
        if (flags & kCGEventFlagMaskShift) return (SHORT)0x8000;
    } else if (vKey == VK_MENU) {
        if (flags & kCGEventFlagMaskAlternate) return (SHORT)0x8000;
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
    strncpy(it->text, lpNewItem ? lpNewItem : "", 127);
    if (uFlags & MF_POPUP) {
        it->subMenu = (HMENU)uIDNewItem;
    }
    return TRUE;
}

BOOL EnableMenuItem(HMENU hMenu, UINT uIDEnableItem, UINT uEnable) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if (m->items[i].id == uIDEnableItem) {
            m->items[i].flags = (m->items[i].flags & ~MF_GRAYED) | (uEnable & MF_GRAYED);
            return TRUE;
        }
    }
    return FALSE;
}

BOOL CheckMenuItem(HMENU hMenu, UINT uIDCheckItem, UINT uCheck) {
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if (m->items[i].id == uIDCheckItem) {
            m->items[i].flags = (m->items[i].flags & ~MF_CHECKED) | (uCheck & MF_CHECKED);
            return TRUE;
        }
    }
    return FALSE;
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
            NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title
                                                          action:@selector(onMenuItemTriggered:)
                                                   keyEquivalent:@""];
            item.tag = (NSInteger)it->id;
            [item setTarget:[NSApp delegate]];
            [item setEnabled:(it->flags & MF_GRAYED) ? NO : YES];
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
    if (!hMenu) return FALSE;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    if (uPosition < (UINT)m->count) {
        m->items[uPosition].flags = uFlags;
        m->items[uPosition].id = uIDNewItem;
        strncpy(m->items[uPosition].text, lpNewItem ? lpNewItem : "", 127);
        return TRUE;
    }
    return FALSE;
}

UINT GetMenuState(HMENU hMenu, UINT uId, UINT uFlags) {
    (void)uFlags;
    if (!hMenu) return (UINT)-1;
    struct ZP_HMENU__ *m = (struct ZP_HMENU__*)hMenu;
    for (int i = 0; i < m->count; ++i) {
        if (m->items[i].id == uId) return m->items[i].flags;
    }
    return 0;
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
    if (w && [w.contentView isKindOfClass:[ZPContentView class]]) {
        ZPContentView *cv = (ZPContentView*)w.contentView;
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
#define ZP_MACOS_VERSION_STR "v0.6.2"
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
