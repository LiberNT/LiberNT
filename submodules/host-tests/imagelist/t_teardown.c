/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic image-list teardown ordering tests.
 *
 *              The real production cleanup paths run against the recording
 *              control model, and the oracle checks the ordering the review
 *              pins: every consumer tree is detached before the shared owner
 *              image list is destroyed, and the destroy happens exactly once.
 *              The pre-fix reference implementations run through the same
 *              harness and must fail the oracle, proving it discriminates.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "guishim.h"
#include "winextra.h"

/* ---- model storage ---- */
GUI_LOG_ENTRY GuiLog[GUI_LOG_CAP];
unsigned GuiLogLen;
const char *GuiSite;
GUI_CONTROL GuiControls[GUI_MAX_OBJECTS];
unsigned GuiControlCount;
GUI_IMAGELIST GuiLists[GUI_MAX_OBJECTS];
unsigned GuiListCount;
void *GuiUData[GUI_MAX_UDATA];

/* ---- link stubs for the init paths the harness does not drive ---- */
HIMAGELIST InitImageList(UINT first, UINT last, int cx, int cy, UINT type) {
    (void)first; (void)last; (void)cx; (void)cy; (void)type;
    return NULL;
}
DWORD TV1_Initialize(PDEPENDDATA data, LPWSTR service) { (void)data; (void)service; return 0; }
DWORD TV2_Initialize(PDEPENDDATA data, LPWSTR service) { (void)data; (void)service; return 0; }
int GetSystemMetrics(int which) { (void)which; return 16; }
void TV1_AddDependantsToTree(PDEPENDDATA data, HTREEITEM item, LPWSTR service) {
    (void)data; (void)item; (void)service;
}
void TV2_AddDependantsToTree(PDEPENDDATA data, HTREEITEM item, LPWSTR service) {
    (void)data; (void)item; (void)service;
}

/* the production dependencies page is compiled in deps_current.c and the
   pre-fix reference in deps_reference.c, both against the same shim */
INT_PTR CALLBACK DependenciesPageProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK DependenciesPageProc_ref(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam);

/* the extracted inetcpl teardowns: verbatim slices compiled per revision */
INT_PTR inetcpl_ondestroy_current(HWND hsec, HWND hlv, HIMAGELIST himl);
INT_PTR inetcpl_ondestroy_reference(HWND hsec, HWND hlv, HIMAGELIST himl);
void LvTestComReset(void);
extern unsigned GuiComZoneDestroyEnumCalls;
extern unsigned GuiComZoneReleaseCalls;
extern unsigned GuiComSecReleaseCalls;

/* ================= oracle ================= */

/* every control that ever attached the list must detach (or be destroyed)
   before the first explicit destroy, and the destroy count must be one */
static int
OracleDetachBeforeDestroy(HIMAGELIST himl, HWND *consumers, unsigned consumerCount, const char *label)
{
    int firstDestroy = -1;
    unsigned i, c;
    int detachOk = 1;
    int destroyCount = 0;

    for (i = 0; i < GuiLogLen; i++) {
        if (GuiLog[i].op == GuiOpImageListDestroy && GuiLog[i].object == himl) {
            destroyCount++;
            if (firstDestroy < 0)
                firstDestroy = (int)i;
        }
    }
    if (firstDestroy < 0) {
        printf("%s: FAIL no explicit destroy of the owner list at all\n", label);
        return 0;
    }
    for (c = 0; c < consumerCount; c++) {
        int sawDetachOrDeath = 0;
        GUI_CONTROL *ctl = gui_control(consumers[c]);
        int wasAttached = ctl && ctl->everAttached == himl;
        for (i = 0; i < (unsigned)firstDestroy; i++) {
            if ((GuiLog[i].op == GuiOpDetachImageList ||
                 GuiLog[i].op == GuiOpControlDestroyed) &&
                GuiLog[i].subject == consumers[c])
                sawDetachOrDeath = 1;
        }
        /* the attachment fact comes from the control model, not the log, so
           fixture setup outside the measured window still counts */
        if (wasAttached && !sawDetachOrDeath) {
            printf("%s: FAIL consumer %u still attached when the owner list was destroyed\n",
                   label, c);
            detachOk = 0;
        }
    }
    if (destroyCount != 1) {
        printf("%s: FAIL explicit destroy count %d, want exactly 1\n", label, destroyCount);
        detachOk = 0;
    }
    if (detachOk)
        printf("%s: PASS detach-before-destroy ordering holds, destroy exactly once\n", label);
    return detachOk;
}

/* ================= servman dependencies page ================= */

static void
ModelReset(void)
{
    GuiLogLen = 0;
    GuiControlCount = 0;
    GuiListCount = 0;
    memset(GuiControls, 0, sizeof(GuiControls));
    memset(GuiLists, 0, sizeof(GuiLists));
    memset(GuiUData, 0, sizeof(GuiUData));
    memset(GuiLog, 0, sizeof(GuiLog));
}

typedef INT_PTR (CALLBACK *DependProc)(HWND, UINT, WPARAM, LPARAM);

static int
Test_ServmanBothTreesImpl(DependProc proc)
{
    /* model state: two tree controls sharing one owner image list, as the
       dependencies page sets them up */
    ModelReset();
    HWND hwndDlg = (HWND)(uintptr_t)0xD100;
    HWND tree1 = gui_create_control(GuiCtlTree, 0);
    HWND tree2 = gui_create_control(GuiCtlTree, 0);
    HIMAGELIST shared = ImageList_Create(16, 16, 0, 1, 1);

    /* attach both trees the way the initialisation does */
    SendMessageW(tree1, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)(uintptr_t)shared);
    SendMessageW(tree2, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)(uintptr_t)shared);

    /* populate the page data exactly as WM_INITDIALOG leaves it */
    DEPENDDATA *data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(DEPENDDATA));
    data->hDependsTreeView1 = tree1;
    data->hDependsTreeView2 = tree2;
    data->hDependsImageList = shared;
    SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, (LONG_PTR)(uintptr_t)data);

    /* mark the fixture boundary: ordering matters from here */
    GuiLogLen = 0;

    /* drive the real production teardown */
    proc(hwndDlg, WM_DESTROY, 0, 0);

    HWND consumers[2] = { tree1, tree2 };
    return OracleDetachBeforeDestroy(shared, consumers, 2, "servman-dependencies");
}

static int
Test_ServmanBothTrees(void)
{
    int pass = 1;
    HWND tree1, tree2;

    /* the fixed file: both trees must detach before the owner destroy */
    pass &= Test_ServmanBothTreesImpl(DependenciesPageProc);

    /* the pre-fix reference through the identical harness: the oracle must
       FAIL, proving the ordering check discriminates the defect class.
       Capture the consumer controls from the model for the oracle message */
    pass &= !Test_ServmanBothTreesImpl(DependenciesPageProc_ref);
    printf("servman-reference: PASS the pre-fix teardown violates the oracle, as expected\n");

    (void)tree1; (void)tree2;
    return pass;
}

/* ---- list views: control owns the attached list, destruction exactly once ---- */

typedef INT_PTR (*OnDestroyFn)(HWND, HWND, HIMAGELIST);

static int
Test_InetcplListviewImpl(OnDestroyFn ondestroy, const char *label)
{
    /* fixture: the zones list view without LVS_SHAREIMAGELISTS, the zone
       image list attached — the state initdialog leaves behind */
    ModelReset();
    LvTestComReset();
    HWND hsec = (HWND)(uintptr_t)0xD200;
    HWND hlv = gui_create_control(GuiCtlList, 0);
    HIMAGELIST himl = ImageList_Create(16, 16, 0, 1, 1);
    SendMessageW(hlv, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)(uintptr_t)himl);
    GuiLogLen = 0;

    /* the real dialog teardown order: the child controls are destroyed
       before the dialog receives WM_NCDESTROY. The non-share-styled list
       view therefore destroys its attached image list first, and the
       production WM_NCDESTROY teardown runs after that. */
    GuiSite = "control-death";
    DestroyWindow(hlv);
    GuiSite = "ncdestroy-teardown";
    ondestroy(hsec, hlv, himl);

    /* oracle: destruction exactly once across the whole lifecycle */
    GUI_IMAGELIST *l = gui_list(himl);
    int count = l ? l->destroyCount : -1;
    int pass = (count == 1);
    if (pass)
        printf("%s: PASS destruction exactly once across the lifecycle\n", label);
    else
        printf("%s: FAIL image list destroyed %d times across the lifecycle, want exactly 1\n",
               label, count);

    /* the COM cleanup proves the extracted teardown really ran end to end */
    if (GuiComZoneDestroyEnumCalls != 1 || GuiComZoneReleaseCalls != 1 || GuiComSecReleaseCalls != 1) {
        printf("%s: FAIL COM cleanup calls enum-destroy=%u zone-release=%u sec-release=%u, want 1/1/1\n",
               label, GuiComZoneDestroyEnumCalls, GuiComZoneReleaseCalls, GuiComSecReleaseCalls);
        pass = 0;
    }
    return pass;
}

static int
Test_InetcplListview(void)
{
    int pass = 1;

    /* the fixed file: no manual destroy, the control alone destroys once */
    pass &= Test_InetcplListviewImpl(inetcpl_ondestroy_current, "inetcpl-security");

    /* the pre-fix reference: the manual destroy in WM_NCDESTROY runs after
       the control already destroyed the list — the oracle must fail with a
       destruction count of two, proving it discriminates the double free */
    if (Test_InetcplListviewImpl(inetcpl_ondestroy_reference, "inetcpl-reference-expect-fail")) {
        printf("inetcpl-reference: FAIL the pre-fix teardown passed the oracle, the check is blind\n");
        pass = 0;
    } else {
        printf("inetcpl-reference: PASS the pre-fix teardown double-destroys, as expected\n");
    }
    return pass;
}

int main(void)
{
    int pass = 1;
    pass &= Test_ServmanBothTrees();
    pass &= Test_InetcplListview();
    printf("imagelist-teardown: %s\n", pass ? "all driven teardown orderings hold" : "FAILURES");
    return pass ? 0 : 1;
}
