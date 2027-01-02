/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 dialog/tree-view declarations the servman dependencies
 *              page compiles against in the host test. Only what
 *              propsheet_depends.c consumes; the control behavior itself is
 *              in guishim.h.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#ifndef IMAGELIST_HOSTTEST_WINEXTRA_H
#define IMAGELIST_HOSTTEST_WINEXTRA_H

#include "guishim.h"

typedef intptr_t INT_PTR2;
typedef INT_PTR INT_PTR32;
typedef uintptr_t UINT_PTR32;
typedef long LONG_PTR;
typedef unsigned long ULONG_PTR32;
typedef LONG_PTR LRESULT2;

/* comctl32 tree-view item types */
typedef struct _TVITEMW {
    UINT mask;
    HTREEITEM hItem;
    UINT state;
    UINT stateMask;
    LPWSTR pszText;
    int cchTextMax;
    int iImage;
    int iSelectedImage;
    int cChildren;
    LPARAM lParam;
} TVITEMW, *LPTVITEMW;
typedef TVITEMW TV_ITEM;
typedef struct _TVINSERTSTRUCTW {
    HTREEITEM hParent;
    HTREEITEM hInsertAfter;
    TVITEMW item;
} TVINSERTSTRUCTW, *LPTVINSERTSTRUCTW;
typedef TVINSERTSTRUCTW TV_INSERTSTRUCT;
typedef struct _NMTREEVIEWW {
    struct { HWND hwndFrom; UINT_PTR idFrom; UINT code; } hdr;
    UINT action;
    TVITEMW itemOld;
    TVITEMW itemNew;
    struct { int x; int y; } ptDrag;
} NMTREEVIEWW, *LPNMTREEVIEWW;

#define TVIF_TEXT 0x0001
#define TVIF_IMAGE 0x0002
#define TVIF_PARAM 0x0004
#define TVIF_STATE 0x0008
#define TVIF_HANDLE 0x0010
#define TVIF_SELECTEDIMAGE 0x0020
#define TVIF_CHILDREN 0x0040
#define TVI_ROOT ((HTREEITEM)(uintptr_t)-0x10000)
#define TVGN_CARET 9

#define TreeView_InsertItem(hwnd, pins) \
    ((HTREEITEM)(uintptr_t)SendMessageW((hwnd), TVM_FIRST + 50, 0, (LPARAM)(pins)))
#define TreeView_GetItem(hwnd, pitem) \
    ((BOOL)SendMessageW((hwnd), TVM_GETITEMW, 0, (LPARAM)(pitem)))
#define TreeView_GetChild(hwnd, hitem) ((HTREEITEM)0)
#define TreeView_DeleteItem(hwnd, hitem) ((BOOL)0)

/* service constants used by the image selection */
#define SERVICE_WIN32_OWN_PROCESS 0x10
#define SERVICE_WIN32_SHARE_PROCESS 0x20
#define SERVICE_KERNEL_DRIVER 0x1
#define SERVICE_FILE_SYSTEM_DRIVER 0x2
#define IMAGE_UNKNOWN 0
#define IMAGE_SERVICE 1
#define IMAGE_DRIVER 2
#define IDI_NODEPENDS 100
#define IDI_DRIVER 101
#define IMAGE_ICON 1
#define SM_CXSMICON 49

/* property sheet glue */
typedef struct _PROPSHEETPAGEW {
    DWORD dwSize;
    DWORD dwFlags;
    HINSTANCE hInstance;
    LPWSTR pszTemplate;
    HICON hIcon;
    LPWSTR pszTitle;
    void *pfnDlgProc;
    LPARAM lParam;
    void *pfnCallback;
    UINT *pcRefParent;
} PROPSHEETPAGEW, *LPPROPSHEETPAGE;
#define GWLP_USERDATA (-21)
#define DWLP_USER 0x0

static inline LONG_PTR GetWindowLongPtrW(HWND hwnd, int index);
static inline LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value);
#define GetWindowLongPtr GetWindowLongPtrW
#define SetWindowLongPtr SetWindowLongPtrW

/* window user-data model, dialog-sized */
#define GUI_MAX_UDATA 64
extern void *GuiUData[GUI_MAX_UDATA];

static inline int gui_hwnd_index(HWND hwnd) {
    return (int)((uintptr_t)hwnd & 0xff);
}
static inline LONG_PTR GetWindowLongPtrW(HWND hwnd, int index) {
    if (index == GWLP_USERDATA)
        return (LONG_PTR)(uintptr_t)GuiUData[gui_hwnd_index(hwnd)];
    return 0;
}
static inline LONG_PTR SetWindowLongPtrW(HWND hwnd, int index, LONG_PTR value) {
    LONG_PTR old = 0;
    if (index == GWLP_USERDATA) {
        old = (LONG_PTR)(uintptr_t)GuiUData[gui_hwnd_index(hwnd)];
        GuiUData[gui_hwnd_index(hwnd)] = (void *)(uintptr_t)value;
    }
    return old;
}

/* strsafe/wcrt subset */
static inline size_t gui_wcslen(const WCHAR *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
#define wcslen gui_wcslen
#define StringCchCopyW(dst, cch, src) gui_strcpyw((dst), (cch), (src))
static inline int gui_strcpyw(WCHAR *dst, size_t cch, const WCHAR *src) {
    size_t i = 0;
    if (!cch) return 0;
    while (i + 1 < cch && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
    return 0;
}

/* servman internal types the page compiles against — shapes taken verbatim
   from the production precomp.h */
typedef struct _MAIN_WND_INFO *PMAIN_WND_INFO;
typedef struct _ENUM_SERVICE_STATUS_PROCESSW {
    LPWSTR lpServiceName;
    LPWSTR lpDisplayName;
    struct {
        DWORD dwServiceType;
        DWORD dwCurrentState;
        DWORD dwControlsAccepted;
        DWORD dwWin32ExitCode;
        DWORD dwServiceSpecificExitCode;
        DWORD dwCheckPoint;
        DWORD dwWaitHint;
        DWORD dwProcessId;
        DWORD dwServiceFlags;
    } ServiceStatusProcess;
} ENUM_SERVICE_STATUS_PROCESS;
#define TVE_EXPAND 2
#define IDC_DEPEND_TREE1 800
#define IDC_DEPEND_TREE2 801
typedef struct _SERVICEPROPSHEET
{
    PMAIN_WND_INFO Info;
    ENUM_SERVICE_STATUS_PROCESS *pService;
} SERVICEPROPSHEET, *PSERVICEPROPSHEET;
typedef struct _DEPENDDATA
{
    PSERVICEPROPSHEET pDlgInfo;
    HIMAGELIST hDependsImageList;
    HWND hDependsWnd;
    HWND hDependsTreeView1;
    HWND hDependsTreeView2;
} DEPENDDATA, *PDEPENDDATA;

/* notify types */
typedef struct _NMHDR {
    HWND hwndFrom;
    UINT_PTR idFrom;
    UINT code;
} NMHDR, *LPNMHDR;
#define TVN_ITEMEXPANDINGW (0 - 405)
#define TVN_ITEMEXPANDING TVN_ITEMEXPANDINGW
typedef NMTREEVIEWW NMTREEVIEW;
typedef LPNMTREEVIEWW LPNMTREEVIEW;
typedef struct _SERVICEINFO_S { LPWSTR lpServiceName; } SERVICEINFO_WIRE;
#define lpServiceName lpServiceName

/* externs referenced by the init path; the harness drives only WM_DESTROY,
   so these are link-time stubs in the harness */
HIMAGELIST InitImageList(UINT first, UINT last, int cx, int cy, UINT type);
DWORD TV1_Initialize(PDEPENDDATA data, LPWSTR service);
DWORD TV2_Initialize(PDEPENDDATA data, LPWSTR service);
int GetSystemMetrics(int which);

#endif /* IMAGELIST_HOSTTEST_WINEXTRA_H */
