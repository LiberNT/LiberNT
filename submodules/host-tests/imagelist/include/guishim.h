/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 GUI primitives for image-list teardown host tests.
 *
 *              A recording control model: controls and image lists live in
 *              model tables, every control message and image-list call is
 *              appended to a global ordered log, and the control side of
 *              comctl32 is modelled faithfully for the teardown semantics
 *              under test — a non-share-styled list view destroys the image
 *              list attached to it when the control itself is destroyed,
 *              a tree view never does.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#ifndef IMAGELIST_HOSTTEST_GUISHIM_H
#define IMAGELIST_HOSTTEST_GUISHIM_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ---- base types ---- */
typedef int32_t  LONG;
typedef int32_t  BOOL;
typedef uint32_t DWORD;
typedef uint64_t ULONG_PTR;
typedef ULONG_PTR UINT_PTR;
typedef ULONG_PTR DWORD_PTR;
typedef int32_t  INT;
typedef uint32_t UINT;
typedef void    *PVOID;
typedef void    *LPVOID;
typedef void    *HANDLE;
typedef HANDLE   HWND;
typedef HANDLE   HIMAGELIST;
typedef HANDLE   HINSTANCE;
typedef HANDLE   HFONT;
typedef HANDLE   HICON;
typedef HANDLE   HBITMAP;
typedef HANDLE   HMENU;
typedef HANDLE   HBRUSH;
typedef HANDLE   HDC;
typedef HANDLE   HTREEITEM;
typedef uintptr_t WPARAM;
typedef intptr_t  LPARAM;
typedef intptr_t  LRESULT;
typedef uint32_t  DWORD32;
typedef int32_t   LONG32;
typedef uint16_t  WORD;
typedef uint8_t   BYTE;
typedef BYTE     *PBYTE;
typedef LONG     *PLONG;
typedef DWORD    *PDWORD;
typedef char      CHAR;
typedef char     *LPSTR;
typedef const char *LPCSTR;
typedef uint16_t  WCHAR;
typedef WCHAR    *LPWSTR;
typedef WCHAR    *PWSTR;
typedef const WCHAR *LPCWSTR;
typedef const WCHAR *PCWSTR;
typedef WCHAR     TCHAR;
typedef LPWSTR    LPTSTR;
typedef LPCWSTR   LPCTSTR;
typedef int32_t   INT_PTR;
typedef int32_t   errno_t;
#define WINAPI  __attribute__((unused))
#define CALLBACK
#define APIENTRY
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void*)0)
#endif
#define DECLSPEC_IMPORT
#define WINUSERAPI
#define WINCOMMCTRLAPI
#define FIELD_OFFSET(t, f) ((DWORD)(uintptr_t)&(((t *)0)->f))
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define _countof(a) ARRAYSIZE(a)
#define LOWORD(l) ((WORD)((uintptr_t)(l) & 0xffff))
#define HIWORD(l) ((WORD)(((uintptr_t)(l) >> 16) & 0xffff))
#define MAKEINTRESOURCEW(i) ((LPWSTR)(uintptr_t)(i))
#define UNICODE_NULL 0

#define ERROR_SUCCESS 0
#define ERROR_INVALID_PARAMETER 87
#define GENERIC_WRITE 0x40000000
#define GENERIC_READ  0x80000000
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define HEAP_ZERO_MEMORY 8

/* ---- messages and control constants used by the teardown paths ---- */
#define WM_DESTROY   0x0002
#define WM_COMMAND   0x0111
#define WM_NOTIFY    0x004E
#define WM_INITDIALOG 0x0110
#define WM_NCDESTROY 0x0082
#define TVM_FIRST        0x1100
#define TVM_SETIMAGELIST (TVM_FIRST + 9)
#define TVM_GETIMAGELIST (TVM_FIRST + 8)
#define TVM_GETNEXTITEM  (TVM_FIRST + 10)
#define TVM_DELETEITEM   (TVM_FIRST + 1)
#define TVM_GETITEMW     (TVM_FIRST + 62)
#define TVSIL_NORMAL 0
#define TVGN_FIRSTVISIBLE 5
#define TVGN_NEXT        1
#define TVGN_NEXTVISIBLE 6
#define TVGN_CHILD       4
#define LVM_FIRST        0x1000
#define LVM_SETIMAGELIST (LVM_FIRST + 3)
#define LVM_GETIMAGELIST (LVM_FIRST + 2)
#define LVSIL_NORMAL 0
#define LVS_SHAREIMAGELISTS 0x0040

/* ---- ordered operation log ---- */
#define GUI_LOG_CAP 2048
typedef enum _GUI_OP {
    GuiOpDetachImageList,   /* control detached from its list (SetImageList NULL) */
    GuiOpAttachImageList,
    GuiOpImageListDestroy,  /* explicit ImageList_Destroy call */
    GuiOpControlDestroyed,  /* DestroyWindow or control teardown */
    GuiOpControlAutoDestroyList, /* control-side destruction of an owned list */
    GuiOpHeapFree
} GUI_OP;
typedef struct _GUI_LOG_ENTRY {
    GUI_OP op;
    HANDLE object;      /* imagelist for list ops, control for control ops */
    HANDLE subject;     /* control involved, if any */
    const char *site;   /* test-driven label */
} GUI_LOG_ENTRY;
extern GUI_LOG_ENTRY GuiLog[GUI_LOG_CAP];
extern unsigned GuiLogLen;
extern const char *GuiSite;
static inline void gui_log(GUI_OP op, HANDLE object, HANDLE subject) {
    if (GuiLogLen < GUI_LOG_CAP) {
        GuiLog[GuiLogLen].op = op;
        GuiLog[GuiLogLen].object = object;
        GuiLog[GuiLogLen].subject = subject;
        GuiLog[GuiLogLen].site = GuiSite;
        GuiLogLen++;
    }
}

/* ---- control model ---- */
#define GUI_MAX_OBJECTS 64
typedef enum _GUI_CTL_TYPE { GuiCtlTree, GuiCtlList } GUI_CTL_TYPE;
typedef struct _GUI_CONTROL {
    HANDLE hwnd;
    GUI_CTL_TYPE type;
    DWORD style;
    HIMAGELIST attached;
    HIMAGELIST everAttached;
    int destroyed;
} GUI_CONTROL;
typedef struct _GUI_IMAGELIST {
    HIMAGELIST himl;
    int destroyCount;
} GUI_IMAGELIST;
extern GUI_CONTROL GuiControls[GUI_MAX_OBJECTS];
extern unsigned GuiControlCount;
extern GUI_IMAGELIST GuiLists[GUI_MAX_OBJECTS];
extern unsigned GuiListCount;

static inline GUI_CONTROL *gui_control(HWND hwnd) {
    unsigned i;
    for (i = 0; i < GuiControlCount; i++)
        if (GuiControls[i].hwnd == hwnd) return &GuiControls[i];
    return NULL;
}
static inline GUI_IMAGELIST *gui_list(HIMAGELIST himl) {
    unsigned i;
    for (i = 0; i < GuiListCount; i++)
        if (GuiLists[i].himl == himl) return &GuiLists[i];
    return NULL;
}

/* test-side object creation */
static inline HWND gui_create_control(GUI_CTL_TYPE type, DWORD style) {
    GUI_CONTROL *c = &GuiControls[GuiControlCount++];
    memset(c, 0, sizeof(*c));
    c->hwnd = (HANDLE)(uintptr_t)(0xC000 + GuiControlCount);
    c->type = type;
    c->style = style;
    return c->hwnd;
}
static inline HIMAGELIST ImageList_Create(int cx, int cy, UINT flags, int initial, int grow) {
    GUI_IMAGELIST *l = &GuiLists[GuiListCount++];
    (void)cx; (void)cy; (void)flags; (void)initial; (void)grow;
    l->himl = (HANDLE)(uintptr_t)(0xE000 + GuiListCount);
    l->destroyCount = 0;
    return l->himl;
}

/* the control-side comctl32 semantics under test: a non-share-styled list
   view owns the attached image list and destroys it with the control;
   tree views never own theirs */
static inline void gui_control_teardown_side_effects(GUI_CONTROL *c) {
    if (c->type == GuiCtlList && !(c->style & LVS_SHAREIMAGELISTS) && c->attached) {
        GUI_IMAGELIST *l = gui_list(c->attached);
        if (l) {
            l->destroyCount++;
            gui_log(GuiOpControlAutoDestroyList, c->attached, c->hwnd);
        }
        c->attached = NULL;
    }
}

static inline BOOL ImageList_Destroy(HIMAGELIST himl) {
    GUI_IMAGELIST *l = gui_list(himl);
    if (l) l->destroyCount++;
    gui_log(GuiOpImageListDestroy, himl, NULL);
    return TRUE;
}

static inline BOOL DestroyWindow(HWND hwnd) {
    GUI_CONTROL *c = gui_control(hwnd);
    if (c) {
        c->destroyed = 1;
        gui_control_teardown_side_effects(c);
    }
    gui_log(GuiOpControlDestroyed, hwnd, NULL);
    return TRUE;
}

/* SendMessageW shim: interprets the control messages the teardown paths use */
static inline LRESULT SendMessageW(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    GUI_CONTROL *c = gui_control(hwnd);
    if (!c) return 0;
    if (msg == TVM_SETIMAGELIST || msg == LVM_SETIMAGELIST) {
        HIMAGELIST old = c->attached;
        HIMAGELIST newl = (HIMAGELIST)(uintptr_t)lp;
        c->attached = newl;
        if (newl)
            c->everAttached = newl;
        gui_log(newl ? GuiOpAttachImageList : GuiOpDetachImageList, newl ? newl : old, hwnd);
        return (LRESULT)(uintptr_t)old;
    }
    if (msg == TVM_GETIMAGELIST || msg == LVM_GETIMAGELIST)
        return (LRESULT)(uintptr_t)c->attached;
    if (msg == TVM_GETNEXTITEM || msg == TVM_DELETEITEM || msg == TVM_GETITEMW)
        return 0; /* no items in the model: teardown walks end immediately */
    (void)wp;
    return 0;
}

/* the TreeView_/ListView_ macro layer of commctrl.h, reduced to the teardown use */
#define TreeView_SetImageList(hwnd, himl, which) \
    ((HIMAGELIST)(uintptr_t)SendMessageW((hwnd), TVM_SETIMAGELIST, (WPARAM)(which), (LPARAM)(uintptr_t)(himl)))
#define TreeView_GetImageList(hwnd, which) \
    ((HIMAGELIST)(uintptr_t)SendMessageW((hwnd), TVM_GETIMAGELIST, (WPARAM)(which), 0))
#define ListView_SetImageList(hwnd, himl, which) \
    ((HIMAGELIST)(uintptr_t)SendMessageW((hwnd), LVM_SETIMAGELIST, (WPARAM)(which), (LPARAM)(uintptr_t)(himl)))
#define TreeView_GetFirstVisible(hwnd) ((HTREEITEM)0)
#define TreeView_GetNextSibling(hwnd, item) ((HTREEITEM)0)

/* ---- heap ---- */
static inline HANDLE GetProcessHeap(void) { return (HANDLE)1; }
static inline LPVOID HeapAlloc(HANDLE h, DWORD f, size_t n) {
    (void)h; void *p = malloc(n); if (p && (f & HEAP_ZERO_MEMORY)) memset(p, 0, n); return p;
}
static inline BOOL HeapFree(HANDLE h, DWORD f, LPVOID p) {
    (void)h; (void)f;
    if (p) gui_log(GuiOpHeapFree, p, NULL);
    free(p);
    return TRUE;
}
typedef void VOID;
typedef uint32_t ULONG;
typedef ULONG *PULONG;
typedef int32_t HRESULT;
typedef uint32_t UCHAR32;
typedef unsigned short USHORT;
typedef void *PSECURITY_DESCRIPTOR;
typedef int BOOLEAN;
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#define ZeroMemory(d, n) memset((d), 0, (n))

#endif /* IMAGELIST_HOSTTEST_GUISHIM_H */
