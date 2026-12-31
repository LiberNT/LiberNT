/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic and high-volume stress test for LiberPy core, dictionary, and UI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define WIN32_LEAN_AND_MEAN
#include "base/ctf/liberpy/dict.c"
#include "base/ctf/liberpy/core.c"
#include "base/ctf/liberpy/ui.c"

static pthread_mutex_t MockMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t CsMutex;
static int CsMutexInit;

static const char *DictPath;
static const BYTE *InjectedData;
static SIZE_T InjectedSize;
static DWORD MockLastError = ERROR_FILE_NOT_FOUND;
static int FailCreateMapping;
static int FailMapView;

typedef struct _MOCK_HANDLE
{
    int IsMapping;
    int Fd;
    const BYTE *Data;
    SIZE_T Size;
    int OwnsMmap;
} MOCK_HANDLE;

typedef struct _VIEW_REC
{
    const void *Ptr;
    SIZE_T Size;
    int OwnsMmap;
    struct _VIEW_REC *Next;
} VIEW_REC;

static VIEW_REC *ViewList;
static long OpenHandles;
static long OpenViews;
static long OpenWindows;
static long OpenFonts;
static uint64_t TotalChecks;
static uint64_t TotalFailures;

#define CHECK(expr) do { \
    __atomic_fetch_add(&TotalChecks, 1, __ATOMIC_RELAXED); \
    if (!(expr)) { \
        uint64_t Failed = __atomic_fetch_add(&TotalFailures, 1, __ATOMIC_RELAXED); \
        if (Failed < 25) \
            fprintf(stderr, "%d: check failed: %s\n", __LINE__, #expr); \
    } \
} while (0)

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock)
{
    (void)Lock;
    pthread_mutex_lock(&MockMutex);
    if (!CsMutexInit)
    {
        pthread_mutexattr_t Attr;
        pthread_mutexattr_init(&Attr);
        pthread_mutexattr_settype(&Attr, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&CsMutex, &Attr);
        pthread_mutexattr_destroy(&Attr);
        CsMutexInit = 1;
    }
    pthread_mutex_unlock(&MockMutex);
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock)
{
    (void)Lock;
    pthread_mutex_lock(&MockMutex);
    if (CsMutexInit)
    {
        pthread_mutex_destroy(&CsMutex);
        CsMutexInit = 0;
    }
    pthread_mutex_unlock(&MockMutex);
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock)
{
    (void)Lock;
    pthread_mutex_lock(&CsMutex);
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock)
{
    (void)Lock;
    pthread_mutex_unlock(&CsMutex);
}

DWORD WINAPI GetLastError(VOID)
{
    return MockLastError;
}

HANDLE WINAPI GetCurrentProcess(VOID)
{
    return (HANDLE)(ULONG_PTR)-1;
}

BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64)
{
    (void)Process;
    if (!Wow64)
        return FALSE;
    *Wow64 = FALSE;
    return TRUE;
}

UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Size)
{
    if (Size < 4)
        return 0;
    Path[0] = L's';
    Path[1] = L'y';
    Path[2] = L's';
    Path[3] = UNICODE_NULL;
    return 3;
}

UINT WINAPI GetSystemWindowsDirectoryW(LPWSTR Path, UINT Size)
{
    if (Size < 4)
        return 0;
    Path[0] = L'w';
    Path[1] = L'i';
    Path[2] = L'n';
    Path[3] = UNICODE_NULL;
    return 3;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attr,
                          DWORD Mode, DWORD Flags, HANDLE Template)
{
    (void)Name; (void)Access; (void)Share; (void)Attr; (void)Mode; (void)Flags; (void)Template;
    pthread_mutex_lock(&MockMutex);
    if (InjectedData)
    {
        MOCK_HANDLE *Handle = (MOCK_HANDLE *)calloc(1, sizeof(*Handle));
        if (!Handle)
        {
            MockLastError = ERROR_OUTOFMEMORY;
            pthread_mutex_unlock(&MockMutex);
            return INVALID_HANDLE_VALUE;
        }
        Handle->Fd = -1;
        Handle->Data = InjectedData;
        Handle->Size = InjectedSize;
        __atomic_fetch_add(&OpenHandles, 1, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&MockMutex);
        return (HANDLE)Handle;
    }
    if (DictPath && DictPath[0])
    {
        int Fd = open(DictPath, O_RDONLY);
        struct stat StatBuf;
        MOCK_HANDLE *Handle;
        if (Fd < 0)
        {
            MockLastError = (errno == EACCES) ? ERROR_ACCESS_DENIED : ERROR_FILE_NOT_FOUND;
            pthread_mutex_unlock(&MockMutex);
            return INVALID_HANDLE_VALUE;
        }
        if (fstat(Fd, &StatBuf) != 0)
        {
            close(Fd);
            MockLastError = ERROR_READ_FAULT;
            pthread_mutex_unlock(&MockMutex);
            return INVALID_HANDLE_VALUE;
        }
        Handle = (MOCK_HANDLE *)calloc(1, sizeof(*Handle));
        if (!Handle)
        {
            close(Fd);
            MockLastError = ERROR_OUTOFMEMORY;
            pthread_mutex_unlock(&MockMutex);
            return INVALID_HANDLE_VALUE;
        }
        Handle->Fd = Fd;
        Handle->Size = (SIZE_T)StatBuf.st_size;
        Handle->OwnsMmap = 1;
        __atomic_fetch_add(&OpenHandles, 1, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&MockMutex);
        return (HANDLE)Handle;
    }
    MockLastError = ERROR_FILE_NOT_FOUND;
    pthread_mutex_unlock(&MockMutex);
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI GetFileSizeEx(HANDLE File, PLARGE_INTEGER Size)
{
    MOCK_HANDLE *Handle = (MOCK_HANDLE *)File;
    if (!Handle || !Size)
        return FALSE;
    Size->QuadPart = (LONGLONG)Handle->Size;
    return TRUE;
}

HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Attr, DWORD Protect,
                                 DWORD High, DWORD Low, LPCWSTR Name)
{
    MOCK_HANDLE *Source = (MOCK_HANDLE *)File;
    MOCK_HANDLE *Mapping;
    (void)Attr; (void)Protect; (void)High; (void)Low; (void)Name;
    if (!Source || FailCreateMapping)
    {
        MockLastError = ERROR_OUTOFMEMORY;
        return NULL;
    }
    Mapping = (MOCK_HANDLE *)calloc(1, sizeof(*Mapping));
    if (!Mapping)
    {
        MockLastError = ERROR_OUTOFMEMORY;
        return NULL;
    }
    Mapping->IsMapping = 1;
    Mapping->Fd = Source->Fd;
    Mapping->Data = Source->Data;
    Mapping->Size = Source->Size;
    Mapping->OwnsMmap = Source->OwnsMmap;
    __atomic_fetch_add(&OpenHandles, 1, __ATOMIC_RELAXED);
    return (HANDLE)Mapping;
}

LPVOID WINAPI MapViewOfFile(HANDLE Mapping, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    MOCK_HANDLE *Map = (MOCK_HANDLE *)Mapping;
    void *Ptr;
    VIEW_REC *Rec;
    (void)Access; (void)High; (void)Low; (void)Size;
    if (!Map || FailMapView)
    {
        MockLastError = ERROR_OUTOFMEMORY;
        return NULL;
    }
    if (Map->OwnsMmap)
    {
        if (Map->Size == 0)
            return NULL;
        Ptr = mmap(NULL, Map->Size, PROT_READ, MAP_PRIVATE, Map->Fd, 0);
        if (Ptr == MAP_FAILED)
        {
            MockLastError = ERROR_OUTOFMEMORY;
            return NULL;
        }
    }
    else
    {
        Ptr = (void *)Map->Data;
    }
    Rec = (VIEW_REC *)malloc(sizeof(*Rec));
    if (!Rec)
    {
        if (Map->OwnsMmap)
            munmap(Ptr, Map->Size);
        MockLastError = ERROR_OUTOFMEMORY;
        return NULL;
    }
    Rec->Ptr = Ptr;
    Rec->Size = Map->Size;
    Rec->OwnsMmap = Map->OwnsMmap;
    pthread_mutex_lock(&MockMutex);
    Rec->Next = ViewList;
    ViewList = Rec;
    pthread_mutex_unlock(&MockMutex);
    __atomic_fetch_add(&OpenViews, 1, __ATOMIC_RELAXED);
    return Ptr;
}

BOOL WINAPI UnmapViewOfFile(LPCVOID View)
{
    VIEW_REC **Link;
    pthread_mutex_lock(&MockMutex);
    for (Link = &ViewList; *Link; Link = &(*Link)->Next)
    {
        if ((*Link)->Ptr == View)
        {
            VIEW_REC *Rec = *Link;
            *Link = Rec->Next;
            if (Rec->OwnsMmap)
                munmap((void *)Rec->Ptr, Rec->Size);
            free(Rec);
            __atomic_fetch_sub(&OpenViews, 1, __ATOMIC_RELAXED);
            pthread_mutex_unlock(&MockMutex);
            return TRUE;
        }
    }
    pthread_mutex_unlock(&MockMutex);
    return FALSE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    MOCK_HANDLE *Mock = (MOCK_HANDLE *)Handle;
    if (!Mock)
        return FALSE;
    if (!Mock->IsMapping && Mock->Fd >= 0)
        close(Mock->Fd);
    free(Mock);
    __atomic_fetch_sub(&OpenHandles, 1, __ATOMIC_RELAXED);
    return TRUE;
}

static __thread RECT TlsWorkArea = { 0, 0, 1920, 1080 };
static __thread INT TlsDpi = 96;
static __thread INT TlsPosX, TlsPosY, TlsWidth, TlsHeight;
static __thread BOOL TlsVisible;
static __thread HWND TlsHwnds[16];
static __thread LONG_PTR TlsWinLongs[16];
static __thread UINT TlsClickCount, TlsLastClickIndex;

static int FindHwndSlot(HWND Window)
{
    int i;
    if (!Window)
        return -1;
    for (i = 0; i < 16; ++i)
    {
        if (TlsHwnds[i] == Window)
            return i;
    }
    return -1;
}

HCURSOR WINAPI LoadCursorW(HINSTANCE Instance, PCWSTR Name) { (void)Instance; (void)Name; return NULL; }
ATOM WINAPI RegisterClassExW(const WNDCLASSEXW *Class) { (void)Class; return 1; }
BOOL WINAPI UnregisterClassW(PCWSTR Name, HINSTANCE Instance) { (void)Name; (void)Instance; return TRUE; }
HFONT WINAPI CreateFontIndirectW(const LOGFONTW *Font)
{
    (void)Font;
    __atomic_fetch_add(&OpenFonts, 1, __ATOMIC_RELAXED);
    return (HFONT)(uintptr_t)0x200;
}
BOOL WINAPI DeleteObject(HGDIOBJ Object)
{
    if (Object)
        __atomic_fetch_sub(&OpenFonts, 1, __ATOMIC_RELAXED);
    return TRUE;
}
HDC WINAPI GetDC(HWND Window) { (void)Window; return (HDC)(uintptr_t)0x300; }
INT WINAPI ReleaseDC(HWND Window, HDC Dc) { (void)Window; (void)Dc; return 1; }
HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { (void)Dc; return Object; }
HGDIOBJ WINAPI GetStockObject(INT Id) { (void)Id; return NULL; }
INT WINAPI GetSystemMetrics(INT Index)
{
    return (Index == SM_CXSCREEN)
        ? (TlsWorkArea.right - TlsWorkArea.left)
        : (TlsWorkArea.bottom - TlsWorkArea.top);
}
BOOL WINAPI GetTextExtentPoint32W(HDC Dc, PCWSTR Text, INT Length, SIZE *Size)
{
    INT Scale = TlsDpi / 96;
    INT i;
    (void)Dc;
    if (Scale < 1)
        Scale = 1;
    Size->cx = 0;
    Size->cy = 20 * Scale;
    for (i = 0; i < Length; ++i)
        Size->cx += (Text[i] < 0x80 ? 8 : 16) * Scale;
    return TRUE;
}
BOOL WINAPI IsWindow(HWND Window) { return FindHwndSlot(Window) >= 0; }
HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR ClassName, LPCWSTR WindowName, DWORD Style,
                            INT X, INT Y, INT W, INT H, HWND Parent, HMENU Menu, HINSTANCE Inst, LPVOID Param)
{
    int i;
    (void)ExStyle; (void)ClassName; (void)WindowName; (void)Style;
    (void)X; (void)Y; (void)W; (void)H; (void)Parent; (void)Menu; (void)Inst; (void)Param;
    for (i = 0; i < 16; ++i)
    {
        if (!TlsHwnds[i])
        {
            TlsHwnds[i] = (HWND)(uintptr_t)(0x1000 + (uintptr_t)(i + 1) * 0x100);
            TlsWinLongs[i] = 0;
            __atomic_fetch_add(&OpenWindows, 1, __ATOMIC_RELAXED);
            return TlsHwnds[i];
        }
    }
    return NULL;
}
BOOL WINAPI DestroyWindow(HWND Window)
{
    int Slot = FindHwndSlot(Window);
    if (Slot >= 0)
    {
        TlsHwnds[Slot] = NULL;
        TlsWinLongs[Slot] = 0;
        __atomic_fetch_sub(&OpenWindows, 1, __ATOMIC_RELAXED);
        TlsVisible = FALSE;
    }
    return TRUE;
}
LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    int Slot = FindHwndSlot(Window);
    LONG_PTR Old;
    (void)Index;
    if (Slot < 0)
        return 0;
    Old = TlsWinLongs[Slot];
    TlsWinLongs[Slot] = Value;
    return Old;
}
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    int Slot = FindHwndSlot(Window);
    (void)Index;
    return (Slot >= 0) ? TlsWinLongs[Slot] : 0;
}
BOOL WINAPI GetClientRect(HWND Window, LPRECT Rect)
{
    (void)Window;
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = TlsWidth;
    Rect->bottom = TlsHeight;
    return TRUE;
}
BOOL WINAPI PtInRect(const RECT *Rect, POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right &&
           Point.y >= Rect->top && Point.y < Rect->bottom;
}
HMONITOR WINAPI MonitorFromPoint(POINT Point, DWORD Flags)
{
    (void)Point; (void)Flags;
    return (HMONITOR)(uintptr_t)0x400;
}
BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, MONITORINFO *Info)
{
    (void)Monitor;
    Info->rcWork = TlsWorkArea;
    Info->rcMonitor = TlsWorkArea;
    return TRUE;
}
BOOL WINAPI SetWindowPos(HWND Window, HWND After, INT X, INT Y, INT Cx, INT Cy, UINT Flags)
{
    (void)Window; (void)After;
    TlsPosX = X;
    TlsPosY = Y;
    TlsWidth = Cx;
    TlsHeight = Cy;
    TlsVisible = (Flags & SWP_SHOWWINDOW) != 0;
    return TRUE;
}
BOOL WINAPI ShowWindow(HWND Window, INT How)
{
    (void)Window;
    TlsVisible = (How != SW_HIDE);
    return TRUE;
}
BOOL WINAPI InvalidateRect(HWND Window, const RECT *Rect, BOOL Erase) { (void)Window; (void)Rect; (void)Erase; return TRUE; }
BOOL WINAPI UpdateWindow(HWND Window) { (void)Window; return TRUE; }
LRESULT WINAPI DefWindowProcW(HWND Window, UINT Msg, WPARAM WParam, LPARAM LParam)
{
    (void)Window; (void)Msg; (void)WParam; (void)LParam;
    return 0;
}

static VOID OnUiClick(PVOID UserData, UINT Index)
{
    (void)UserData;
    ++TlsClickCount;
    TlsLastClickIndex = Index;
}

static uint64_t NextRng(uint64_t *State)
{
    uint64_t x = *State;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *State = x;
    return x;
}

static VOID SendKey(PLIBERPY_CORE Core, UINT Vk, BOOL Shift, BOOL Ctrl, BOOL Alt, BOOL Up, PLIBERPY_KEY_RESULT Res)
{
    LIBERPY_KEY_EVENT Event;
    ZeroMemory(&Event, sizeof(Event));
    Event.uVKey = Vk;
    Event.bKeyUp = Up;
    Event.bShift = Shift;
    Event.bCtrl = Ctrl;
    Event.bAlt = Alt;
    LiberPyCoreProcessKey(Core, &Event, Res);
}

static const PCSTR PinyinCorpus[] = {
    "nihao", "zhongguo", "zhongwen", "shurufa", "shijie", "jishiben", "pinyin",
    "wo", "ni", "shi", "xian", "xi'an", "nh", "zg", "zw", "srf",
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
    "zzzzqqqqvvvxxx", "ni'hao'shi'jie'zhong'guo", "lv", "nv"
};

static VOID RunContinuousPinyin(uint64_t TargetKeys)
{
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    uint64_t Keys = 0, Commits = 0, Index = 0;

    LiberPyCoreInit(&Core, NULL);
    while (Keys < TargetKeys)
    {
        PCSTR Word = PinyinCorpus[Index++ % _countof(PinyinCorpus)];
        size_t i;
        for (i = 0; Word[i] && Keys < TargetKeys; ++i)
        {
            UINT Vk = (Word[i] == '\'') ? VK_OEM_7 : (UINT)(BYTE)(Word[i] - 'a' + 'A');
            SendKey(&Core, Vk, FALSE, FALSE, FALSE, FALSE, &Res);
            ++Keys;
        }
        if (Keys < TargetKeys)
        {
            UINT CommitVk = (Index % 3 == 0) ? VK_SPACE : ((Index % 3 == 1) ? '1' : VK_RETURN);
            SendKey(&Core, CommitVk, FALSE, FALSE, FALSE, FALSE, &Res);
            if (Res.uActions & LIBERPY_ACTION_COMMIT_TEXT)
                ++Commits;
            ++Keys;
        }
        if (Core.bComposing && Keys < TargetKeys)
        {
            SendKey(&Core, VK_RETURN, FALSE, FALSE, FALSE, FALSE, &Res);
            ++Keys;
        }
    }
    CHECK(Keys >= TargetKeys && Commits > 0);
}

static VOID RunModeSwitching(uint64_t TargetToggles)
{
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    uint64_t i;

    LiberPyCoreInit(&Core, NULL);
    for (i = 0; i < TargetToggles; ++i)
    {
        BOOL Prev = Core.bChineseMode;
        if ((i & 3) == 0)
        {
            SendKey(&Core, VK_SHIFT, TRUE, FALSE, FALSE, FALSE, &Res);
            SendKey(&Core, VK_SHIFT, FALSE, FALSE, FALSE, TRUE, &Res);
            CHECK(Core.bChineseMode == !Prev);
        }
        else if ((i & 3) == 1)
        {
            SendKey(&Core, VK_SHIFT, TRUE, FALSE, FALSE, FALSE, &Res);
            SendKey(&Core, 'A', TRUE, FALSE, FALSE, FALSE, &Res);
            SendKey(&Core, VK_SHIFT, FALSE, FALSE, FALSE, TRUE, &Res);
            CHECK(Core.bChineseMode == Prev);
            LiberPyCoreToggleChineseMode(&Core, TRUE, &Res);
            CHECK(Core.bChineseMode == !Prev);
        }
        else if ((i & 3) == 2 && Prev)
        {
            SendKey(&Core, 'N', FALSE, FALSE, FALSE, FALSE, &Res);
            SendKey(&Core, 'I', FALSE, FALSE, FALSE, FALSE, &Res);
            LiberPyCoreToggleChineseMode(&Core, TRUE, &Res);
            CHECK(!Core.bChineseMode && !Core.bComposing);
        }
        else
        {
            LiberPyCoreToggleChineseMode(&Core, FALSE, &Res);
            CHECK(Core.bChineseMode == !Prev);
        }
    }
}

static VOID RunComposeAndCancel(uint64_t TargetCycles)
{
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    uint64_t i;

    LiberPyCoreInit(&Core, NULL);
    for (i = 0; i < TargetCycles; ++i)
    {
        SendKey(&Core, 'Z', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'H', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'O', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'N', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'G', FALSE, FALSE, FALSE, FALSE, &Res);
        CHECK(Core.bComposing && Core.uPinyinLen == 5);
        if ((i & 1) == 0)
        {
            SendKey(&Core, VK_ESCAPE, FALSE, FALSE, FALSE, FALSE, &Res);
        }
        else
        {
            int k;
            for (k = 0; k < 5; ++k)
                SendKey(&Core, VK_BACK, FALSE, FALSE, FALSE, FALSE, &Res);
        }
        CHECK(!Core.bComposing && Core.uPinyinLen == 0);
    }
}

static VOID RunPagingAndUi(uint64_t TargetOps)
{
    static const RECT WorkAreas[4] = {
        { 0, 0, 1024, 768 },
        { 0, 0, 1920, 1080 },
        { 0, 0, 3840, 2160 },
        { -1920, 0, 0, 1080 }
    };
    static const INT Dpis[4] = { 96, 120, 144, 192 };
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    LIBERPY_CAND_UI Ui;
    LIBERPY_CAND_SNAPSHOT Snap;
    LIBERPY_PAGE Page;
    uint64_t Ops = 0;

    LiberPyCoreInit(&Core, NULL);
    LiberPyUiInit(&Ui, NULL, OnUiClick, &Ui);
    while (Ops < TargetOps)
    {
        SendKey(&Core, 'N', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'I', FALSE, FALSE, FALSE, FALSE, &Res);
        CHECK(Core.bComposing && Core.uCandCount > LIBERPY_PAGE_SIZE);

        SendKey(&Core, VK_OEM_PLUS, FALSE, FALSE, FALSE, FALSE, &Res); ++Ops;
        CHECK(Core.uPageStart == LIBERPY_PAGE_SIZE);
        SendKey(&Core, VK_OEM_MINUS, FALSE, FALSE, FALSE, FALSE, &Res); ++Ops;
        CHECK(Core.uPageStart == 0);

        if ((Ops % 20) < 4)
        {
            int m = (int)((Ops / 20) & 3);
            RECT Anchor;
            TlsWorkArea = WorkAreas[m];
            TlsDpi = Dpis[m];
            Anchor.left = TlsWorkArea.right - 20;
            Anchor.top = TlsWorkArea.bottom - 20;
            Anchor.right = TlsWorkArea.right - 5;
            Anchor.bottom = TlsWorkArea.bottom - 5;
            LiberPyCoreMakeSnapshot(&Core, &Snap);
            CHECK(LiberPyUiUpdate(&Ui, &Snap, &Anchor, TRUE, NULL));
            CHECK(TlsPosX >= TlsWorkArea.left && TlsPosX + TlsWidth <= TlsWorkArea.right);
            CHECK(TlsPosY >= TlsWorkArea.top && TlsPosY + TlsHeight <= TlsWorkArea.bottom);
            LayoutCandidatePage((HDC)(uintptr_t)0x300, &Ui, &Snap, TlsWidth, &Page);
            if (Page.Count >= 2)
            {
                INT Mx = (Page.Items[1].Bounds.left + Page.Items[1].Bounds.right) / 2;
                INT My = (Page.Items[1].Bounds.top + Page.Items[1].Bounds.bottom) / 2;
                UINT Prev = TlsClickCount;
                CandWndProc(Ui.hwndCand, WM_LBUTTONUP, 0, MAKELPARAM(Mx, My));
                CHECK(TlsClickCount == Prev + 1 && TlsLastClickIndex == Snap.uPageStart + 1);
                LiberPyCoreSelectCandidate(&Core, TlsLastClickIndex, &Res);
                ++Ops;
                continue;
            }
        }
        SendKey(&Core, (UINT)('1' + (Ops % 3)), FALSE, FALSE, FALSE, FALSE, &Res);
        CHECK((Res.uActions & LIBERPY_ACTION_COMMIT_TEXT) != 0 && !Core.bComposing);
        ++Ops;
    }
    LiberPyUiDestroy(&Ui);
    CHECK(__atomic_load_n(&OpenWindows, __ATOMIC_RELAXED) == 0);
    CHECK(__atomic_load_n(&OpenFonts, __ATOMIC_RELAXED) == 0);
}

static VOID RunFocusAndContextCycles(uint64_t Switches, uint64_t ContextCycles)
{
    LIBERPY_CORE Cores[8];
    LIBERPY_CAND_UI Uis[8];
    LIBERPY_KEY_RESULT Res;
    LIBERPY_CAND_SNAPSHOT Snap;
    RECT Anchor = { 100, 200, 160, 220 };
    uint64_t Rng = 0x123456789ABCDEFULL;
    uint64_t i;
    int w, Current = 0;

    for (w = 0; w < 8; ++w)
    {
        LiberPyCoreInit(&Cores[w], NULL);
        LiberPyUiInit(&Uis[w], NULL, OnUiClick, &Uis[w]);
    }
    for (i = 0; i < Switches; ++i)
    {
        SendKey(&Cores[Current], 'N', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Cores[Current], 'I', FALSE, FALSE, FALSE, FALSE, &Res);
        LiberPyCoreMakeSnapshot(&Cores[Current], &Snap);
        LiberPyUiUpdate(&Uis[Current], &Snap, &Anchor, TRUE, NULL);
        LiberPyUiHide(&Uis[Current]);
        LiberPyCoreCancelShiftTap(&Cores[Current]);
        if ((i & 3) == 0)
            LiberPyCoreResetComposition(&Cores[Current]);
        Current = (int)(NextRng(&Rng) % 8);
        if (Cores[Current].bComposing)
            SendKey(&Cores[Current], VK_SPACE, FALSE, FALSE, FALSE, FALSE, &Res);
    }
    for (w = 0; w < 8; ++w)
        LiberPyUiDestroy(&Uis[w]);
    CHECK(__atomic_load_n(&OpenWindows, __ATOMIC_RELAXED) == 0);
    CHECK(__atomic_load_n(&OpenFonts, __ATOMIC_RELAXED) == 0);

    for (i = 0; i < ContextCycles; ++i)
    {
        LIBERPY_CORE Core;
        CHECK(LiberPyDictAcquire());
        LiberPyCoreInit(&Core, NULL);
        SendKey(&Core, 'Z', FALSE, FALSE, FALSE, FALSE, &Res);
        SendKey(&Core, 'G', FALSE, FALSE, FALSE, FALSE, &Res);
        if ((i & 1) == 0)
            SendKey(&Core, VK_SPACE, FALSE, FALSE, FALSE, FALSE, &Res);
        else
            LiberPyCoreResetComposition(&Core);
        LiberPyDictRelease();
    }
    CHECK(__atomic_load_n(&OpenHandles, __ATOMIC_RELAXED) == 0);
    CHECK(__atomic_load_n(&OpenViews, __ATOMIC_RELAXED) == 0);
}

typedef struct _WORKER_ARGS
{
    int ThreadIndex;
    uint64_t Iterations;
} WORKER_ARGS;

static void *ConcurrentWorker(void *Param)
{
    WORKER_ARGS *Args = (WORKER_ARGS *)Param;
    uint64_t Rng = 0x9E3779B97F4A7C15ULL ^ (uint64_t)(Args->ThreadIndex + 1) * 0xBF58476D1CE4E5B9ULL;
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    uint64_t i;

    for (i = 0; i < Args->Iterations; ++i)
    {
        if ((i % 25) == 0)
        {
            CHECK(LiberPyDictAcquire());
            LiberPyCoreInit(&Core, NULL);
        }
        PCSTR Word = PinyinCorpus[NextRng(&Rng) % _countof(PinyinCorpus)];
        size_t j;
        for (j = 0; Word[j]; ++j)
        {
            UINT Vk = (Word[j] == '\'') ? VK_OEM_7 : (UINT)(BYTE)(Word[j] - 'a' + 'A');
            SendKey(&Core, Vk, FALSE, FALSE, FALSE, FALSE, &Res);
        }
        if ((NextRng(&Rng) & 1) == 0)
            SendKey(&Core, VK_SPACE, FALSE, FALSE, FALSE, FALSE, &Res);
        else
            SendKey(&Core, VK_ESCAPE, FALSE, FALSE, FALSE, FALSE, &Res);
        if ((i % 25) == 24 || i + 1 == Args->Iterations)
            LiberPyDictRelease();
    }
    return NULL;
}

static VOID RunConcurrentThreads(int ThreadCount, uint64_t IterationsPerThread)
{
    pthread_t Threads[32];
    WORKER_ARGS Args[32];
    int t;

    if (ThreadCount > 32)
        ThreadCount = 32;
    for (t = 0; t < ThreadCount; ++t)
    {
        Args[t].ThreadIndex = t;
        Args[t].Iterations = IterationsPerThread;
        CHECK(pthread_create(&Threads[t], NULL, ConcurrentWorker, &Args[t]) == 0);
    }
    for (t = 0; t < ThreadCount; ++t)
        pthread_join(Threads[t], NULL);
    CHECK(__atomic_load_n(&OpenHandles, __ATOMIC_RELAXED) == 0);
    CHECK(__atomic_load_n(&OpenViews, __ATOMIC_RELAXED) == 0);
}

static VOID RunRandomAndCorruptDict(uint64_t RandomGroups, uint64_t CorruptCount)
{
    static const UINT Vks[] = {
        'A', 'B', 'C', 'N', 'I', 'H', 'O', 'Z', 'G', 'X', 'Q', 'V',
        '1', '2', '9', VK_SPACE, VK_RETURN, VK_ESCAPE, VK_BACK,
        VK_OEM_7, VK_OEM_PLUS, VK_OEM_MINUS, VK_OEM_COMMA, VK_OEM_PERIOD,
        VK_SHIFT, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_TAB, 0, 0xFF
    };
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT Res;
    uint64_t Rng = 0xDEADBEEFCAFEBABEULL;
    uint64_t g, c;

    LiberPyCoreInit(&Core, NULL);
    for (g = 0; g < RandomGroups; ++g)
    {
        UINT Vk = Vks[NextRng(&Rng) % _countof(Vks)];
        uint64_t Bits = NextRng(&Rng);
        SendKey(&Core, Vk, (Bits & 1) != 0, (Bits & 2) != 0, (Bits & 4) != 0, (Bits & 8) != 0, &Res);
        CHECK(Core.uPinyinLen <= LIBERPY_MAX_PINYIN);
        CHECK(Core.uCandCount <= LIBERPY_MAX_CANDIDATES);
    }

    LiberPyDictShutdown();
    for (c = 0; c < CorruptCount; ++c)
    {
        BYTE Buf[256];
        SIZE_T Len = (SIZE_T)(NextRng(&Rng) % sizeof(Buf));
        SIZE_T b;
        WCHAR Display[LIBERPY_MAX_DISPLAY + 1];
        LIBERPY_CANDIDATE Cands[LIBERPY_MAX_CANDIDATES];
        UINT Count = 99;

        for (b = 0; b < Len; ++b)
            Buf[b] = (BYTE)NextRng(&Rng);
        if ((c % 4) == 0 && Len >= 32)
        {
            UINT32 *Hdr = (UINT32 *)Buf;
            Hdr[0] = LIBERPY_DICT_MAGIC;
            Hdr[1] = LIBERPY_DICT_VERSION;
        }
        InjectedData = Buf;
        InjectedSize = Len;
        FailCreateMapping = ((c % 17) == 0);
        FailMapView = ((c % 19) == 0);

        LiberPyDictInit();
        CHECK(LiberPyDictAcquire());
        LiberPyDictQuery("nihao", Display, _countof(Display), Cands, _countof(Cands), &Count);
        CHECK(Count <= _countof(Cands));
        LiberPyDictRelease();
        LiberPyDictShutdown();
    }
    InjectedData = NULL;
    InjectedSize = 0;
    FailCreateMapping = 0;
    FailMapView = 0;
    CHECK(__atomic_load_n(&OpenHandles, __ATOMIC_RELAXED) == 0);
    CHECK(__atomic_load_n(&OpenViews, __ATOMIC_RELAXED) == 0);
}

int main(int argc, char **argv)
{
    int Full = (getenv("LIBERPY_STRESS_FULL") != NULL);
    int i;

    for (i = 1; i < argc; ++i)
    {
        if (strcmp(argv[i], "--full") == 0)
            Full = 1;
        else if (strcmp(argv[i], "--dict") == 0 && i + 1 < argc)
            DictPath = argv[++i];
    }

    LiberPyDictInit();
    CHECK(LiberPyDictAcquire());
    RunContinuousPinyin(Full ? 1000000ULL : 10000ULL);
    RunModeSwitching(Full ? 100000ULL : 2000ULL);
    RunComposeAndCancel(Full ? 100000ULL : 2000ULL);
    RunPagingAndUi(Full ? 100000ULL : 2000ULL);
    LiberPyDictRelease();

    RunFocusAndContextCycles(Full ? 10000ULL : 500ULL, Full ? 100000ULL : 2000ULL);
    RunConcurrentThreads(Full ? 32 : 8, Full ? 20000ULL : 200ULL);
    RunRandomAndCorruptDict(Full ? 1000000ULL : 10000ULL, Full ? 2000ULL : 200ULL);

    printf("%llu checks, %llu failures (%s)\n",
           (unsigned long long)__atomic_load_n(&TotalChecks, __ATOMIC_RELAXED),
           (unsigned long long)__atomic_load_n(&TotalFailures, __ATOMIC_RELAXED),
           Full ? "full" : "quick");
    return __atomic_load_n(&TotalFailures, __ATOMIC_RELAXED) != 0;
}
