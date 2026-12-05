#if defined(_WIN32) && !defined(__APPLE__) && defined(__GNUC__) && !defined(_WIN64)
/*
 * Windows XP SP3 compatibility shim for Vista+ kernel32 primitives imported
 * by modern prebuilt static archives (libwebp.a / libzstd.a).
 * On Vista+, resolves and delegates directly to kernel32 exports.
 * On Windows XP, falls back to InitializeCriticalSectionAndSpinCount and a
 * zero-handle-leak stack-allocated intrusive waiter list for CONDITION_VARIABLE.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct {
    PVOID Ptr;
} XP_CONDITION_VARIABLE;

typedef struct XP_WaiterNode {
    HANDLE ev;
    struct XP_WaiterNode *next;
    volatile LONG woken;
} XP_WaiterNode;

typedef BOOL (WINAPI *PFN_InitializeCriticalSectionEx)(LPCRITICAL_SECTION, DWORD, DWORD);
typedef VOID (WINAPI *PFN_InitializeConditionVariable)(XP_CONDITION_VARIABLE *);
typedef BOOL (WINAPI *PFN_SleepConditionVariableCS)(XP_CONDITION_VARIABLE *, LPCRITICAL_SECTION, DWORD);
typedef VOID (WINAPI *PFN_WakeConditionVariable)(XP_CONDITION_VARIABLE *);
typedef VOID (WINAPI *PFN_WakeAllConditionVariable)(XP_CONDITION_VARIABLE *);

static volatile LONG g_xp_init_state = 0; /* 0=uninit, 1=initing, 2=ready */
static CRITICAL_SECTION g_xp_cv_lock;
static PFN_InitializeCriticalSectionEx pfn_InitializeCriticalSectionEx = NULL;
static PFN_InitializeConditionVariable pfn_InitializeConditionVariable = NULL;
static PFN_SleepConditionVariableCS    pfn_SleepConditionVariableCS    = NULL;
static PFN_WakeConditionVariable       pfn_WakeConditionVariable       = NULL;
static PFN_WakeAllConditionVariable    pfn_WakeAllConditionVariable    = NULL;

static void xp_ensure_init(void) {
    if (InterlockedCompareExchange(&g_xp_init_state, 2, 2) == 2) return;
    while (InterlockedCompareExchange(&g_xp_init_state, 1, 0) != 0) {
        if (InterlockedCompareExchange(&g_xp_init_state, 2, 2) == 2) return;
        Sleep(0);
    }
    InitializeCriticalSection(&g_xp_cv_lock);
    HMODULE hK32 = GetModuleHandleA("kernel32.dll");
    if (hK32) {
        pfn_InitializeCriticalSectionEx = (PFN_InitializeCriticalSectionEx)(void*)GetProcAddress(hK32, "InitializeCriticalSectionEx");
        pfn_InitializeConditionVariable = (PFN_InitializeConditionVariable)(void*)GetProcAddress(hK32, "InitializeConditionVariable");
        pfn_SleepConditionVariableCS    = (PFN_SleepConditionVariableCS)(void*)GetProcAddress(hK32, "SleepConditionVariableCS");
        pfn_WakeConditionVariable       = (PFN_WakeConditionVariable)(void*)GetProcAddress(hK32, "WakeConditionVariable");
        pfn_WakeAllConditionVariable    = (PFN_WakeAllConditionVariable)(void*)GetProcAddress(hK32, "WakeAllConditionVariable");
    }
    InterlockedExchange(&g_xp_init_state, 2);
}

static BOOL WINAPI xp_InitializeCriticalSectionEx(LPCRITICAL_SECTION cs, DWORD spin, DWORD flags) {
    xp_ensure_init();
    if (pfn_InitializeCriticalSectionEx) {
        return pfn_InitializeCriticalSectionEx(cs, spin, flags);
    }
    return InitializeCriticalSectionAndSpinCount(cs, spin);
}

static VOID WINAPI xp_InitializeConditionVariable(XP_CONDITION_VARIABLE *cv) {
    xp_ensure_init();
    if (pfn_InitializeConditionVariable) {
        pfn_InitializeConditionVariable(cv);
        return;
    }
    if (cv) cv->Ptr = NULL;
}

static BOOL WINAPI xp_SleepConditionVariableCS(XP_CONDITION_VARIABLE *cv, LPCRITICAL_SECTION cs, DWORD ms) {
    xp_ensure_init();
    if (pfn_SleepConditionVariableCS) {
        return pfn_SleepConditionVariableCS(cv, cs, ms);
    }
    if (!cv || !cs) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!ev) return FALSE;

    XP_WaiterNode node;
    node.ev = ev;
    node.woken = 0;

    EnterCriticalSection(&g_xp_cv_lock);
    node.next = (XP_WaiterNode *)cv->Ptr;
    cv->Ptr = &node;
    LeaveCriticalSection(&g_xp_cv_lock);

    LeaveCriticalSection(cs);
    DWORD wr = WaitForSingleObject(ev, ms);

    EnterCriticalSection(&g_xp_cv_lock);
    if (!node.woken) {
        XP_WaiterNode **pp = (XP_WaiterNode **)&cv->Ptr;
        while (*pp) {
            if (*pp == &node) {
                *pp = node.next;
                break;
            }
            pp = &(*pp)->next;
        }
    }
    int was_woken = (int)node.woken;
    LeaveCriticalSection(&g_xp_cv_lock);

    CloseHandle(ev);
    EnterCriticalSection(cs);

    if (wr == WAIT_TIMEOUT && !was_woken) {
        SetLastError(ERROR_TIMEOUT);
        return FALSE;
    }
    return TRUE;
}

static VOID WINAPI xp_WakeConditionVariable(XP_CONDITION_VARIABLE *cv) {
    xp_ensure_init();
    if (pfn_WakeConditionVariable) {
        pfn_WakeConditionVariable(cv);
        return;
    }
    if (!cv) return;

    EnterCriticalSection(&g_xp_cv_lock);
    XP_WaiterNode *n = (XP_WaiterNode *)cv->Ptr;
    if (n) {
        cv->Ptr = n->next;
        n->next = NULL;
        n->woken = 1;
        SetEvent(n->ev);
    }
    LeaveCriticalSection(&g_xp_cv_lock);
}

static VOID WINAPI xp_WakeAllConditionVariable(XP_CONDITION_VARIABLE *cv) {
    xp_ensure_init();
    if (pfn_WakeAllConditionVariable) {
        pfn_WakeAllConditionVariable(cv);
        return;
    }
    if (!cv) return;

    EnterCriticalSection(&g_xp_cv_lock);
    XP_WaiterNode *n = (XP_WaiterNode *)cv->Ptr;
    cv->Ptr = NULL;
    while (n) {
        XP_WaiterNode *next = n->next;
        n->next = NULL;
        n->woken = 1;
        SetEvent(n->ev);
        n = next;
    }
    LeaveCriticalSection(&g_xp_cv_lock);
}

void * const __imp__InitializeCriticalSectionEx_ptr __asm__("__imp__InitializeCriticalSectionEx@12") = (void *)&xp_InitializeCriticalSectionEx;
void * const __imp__InitializeConditionVariable_ptr __asm__("__imp__InitializeConditionVariable@4") = (void *)&xp_InitializeConditionVariable;
void * const __imp__SleepConditionVariableCS_ptr    __asm__("__imp__SleepConditionVariableCS@12")    = (void *)&xp_SleepConditionVariableCS;
void * const __imp__WakeConditionVariable_ptr       __asm__("__imp__WakeConditionVariable@4")       = (void *)&xp_WakeConditionVariable;
void * const __imp__WakeAllConditionVariable_ptr    __asm__("__imp__WakeAllConditionVariable@4")    = (void *)&xp_WakeAllConditionVariable;

#else
/* Translation unit placeholder for non-32-bit-MinGW targets */
typedef int zp_win32_xp_compat_unused_t;
#endif
