/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ownership tests for input method list deletion loops
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_list.h"
#include "layout_list.h"
#include "locale_list.h"


/*
 * The harness quarantines freed nodes instead of releasing them and overwrites
 * them with a poison pattern, so a loop update that reads the next pointer
 * through a freed node picks up a non-canonical address and faults instead of
 * silently continuing.
 */
#define POISON_BYTE 0xFE

static int FreeCount;
static void *AllocPtr[64];
static size_t AllocSize[64];
static int AllocCount;

static void *TestMalloc(size_t size)
{
    void *ptr = malloc(size);

    if (ptr && AllocCount < 64)
    {
        AllocPtr[AllocCount] = ptr;
        AllocSize[AllocCount] = size;
        AllocCount++;
    }
    return ptr;
}

static void TestFree(void *ptr)
{
    int i;

    if (!ptr)
        return;

    FreeCount++;
    /* poison exactly the allocation, then quarantine it so nothing can
     * reuse the memory: a use-after-free read picks up the poison */
    for (i = 0; i < AllocCount; i++)
    {
        if (AllocPtr[i] == ptr)
        {
            memset(ptr, POISON_BYTE, AllocSize[i]);
            return;
        }
    }
}

static int UnloadCalls;
static ULONG UnloadFailOnHkl;
static HKL NextLoadedHkl;

static BOOL WINAPI TestUnloadKeyboardLayout(HKL hkl)
{
    UnloadCalls++;
    if (HandleToUlong(hkl) == UnloadFailOnHkl)
        return FALSE;
    return TRUE;
}

static HKL WINAPI TestActivateKeyboardLayout(HKL hkl, UINT flags)
{
    (void)flags;
    return hkl;
}

static HKL WINAPI TestLoadKeyboardLayoutW(LPCWSTR pwszKLID, UINT flags)
{
    HKL hkl;
    (void)pwszKLID;
    (void)flags;
    hkl = NextLoadedHkl;
    NextLoadedHkl = (HKL)(ULONG_PTR)(HandleToUlong(NextLoadedHkl) + 1);
    return hkl;
}

static BOOL WINAPI TestSystemParametersInfoW(UINT action, UINT param, PVOID pv, UINT winini)
{
    (void)action;
    (void)param;
    (void)winini;
    if (pv)
        *(HKL *)pv = (HKL)0x04090409;
    return TRUE;
}

static BOOL WINAPI TestBroadcastSystemMessageW(DWORD flags, DWORD *recipients, UINT message,
                                               WPARAM wparam, LPARAM lparam)
{
    (void)flags;
    (void)recipients;
    (void)message;
    (void)wparam;
    (void)lparam;
    return TRUE;
}

static int WINAPI TestGetLocaleInfoW(LCID locale, LCTYPE type, LPWSTR data, int len)
{
    (void)locale;
    (void)type;
    (void)data;
    (void)len;
    return 0;
}

static LSTATUS APIENTRY TestRegOpenKeyExW(HKEY key, LPCWSTR sub, DWORD opts, REGSAM access, PHKEY out)
{
    (void)key;
    (void)sub;
    (void)opts;
    (void)access;
    *out = (HKEY)0x100;
    return ERROR_SUCCESS;
}

static LSTATUS APIENTRY TestRegCreateKeyW(HKEY key, LPCWSTR sub, PHKEY out)
{
    static int NextFakeKey = 0x200;
    (void)key;
    (void)sub;
    *out = (HKEY)(LONG_PTR)NextFakeKey++;
    return ERROR_SUCCESS;
}

static LSTATUS APIENTRY TestRegDeleteKeyW(HKEY key, LPCWSTR sub)
{
    (void)key;
    (void)sub;
    return ERROR_SUCCESS;
}

static LSTATUS APIENTRY TestRegCloseKey(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

static LSTATUS APIENTRY TestRegQueryValueExW(HKEY key, LPCWSTR name, DWORD *res, DWORD *type,
                                             BYTE *data, DWORD *cb)
{
    (void)key;
    (void)name;
    (void)res;
    (void)type;
    (void)data;
    (void)cb;
    return ERROR_FILE_NOT_FOUND;
}

static WCHAR Preload[3][KL_NAMELENGTH];

static LSTATUS APIENTRY TestRegSetValueExW(HKEY key, LPCWSTR name, DWORD res, DWORD type,
                                           const BYTE *data, DWORD cb)
{
    if (name && name[0] >= L'1' && name[0] <= L'3' && !name[1] && type == REG_SZ && cb == sizeof(Preload[0]))
        memcpy(Preload[name[0] - L'1'], data, cb);
    return ERROR_SUCCESS;
}

static int WINAPI TestGetKeyboardLayoutList(int Count, HKL *Layouts)
{
    static const HKL Installed[] = { (HKL)0x08040804, (HKL)0x04090409, (HKL)0x04040404 };
    if (Count >= ARRAYSIZE(Installed))
        memcpy(Layouts, Installed, sizeof(Installed));
    return ARRAYSIZE(Installed);
}

LOCALE_LIST_NODE *LocaleList_GetByHkl(HKL hkl)
{
    static LOCALE_LIST_NODE Locales[3];
    LOCALE_LIST_NODE *Locale = &Locales[LOWORD(hkl) == 0x0409 ? 0 : LOWORD(hkl) == 0x0804 ? 1 : 2];
    Locale->dwId = LOWORD(hkl);
    return Locale;
}

BOOL WINAPI InstallLayoutOrTip(LPCWSTR psz, DWORD dwFlags)
{
    (void)psz;
    (void)dwFlags;
    return TRUE;
}

UINT WINAPI EnumEnabledLayoutOrTip(LPCWSTR pszUserReg, LPCWSTR pszSystemReg, LPCWSTR pszSoftwareReg,
                                   LAYOUTORTIPPROFILE *pLayoutOrTipProfile, UINT uBufLength)
{
    (void)pszUserReg;
    (void)pszSystemReg;
    (void)pszSoftwareReg;
    (void)pLayoutOrTipProfile;
    (void)uBufLength;
    return 0;
}

ITfInputProcessorProfiles *CreateProfiles(HMODULE *phMsctf)
{
    (void)phMsctf;
    return NULL;
}

VOID ReleaseProfiles(ITfInputProcessorProfiles *pProfiles, HMODULE hMsctf)
{
    (void)pProfiles;
    (void)hMsctf;
}

HINSTANCE hApplet;
BOOL g_bRebootNeeded;

#define malloc TestMalloc
#define free TestFree
#define UnloadKeyboardLayout TestUnloadKeyboardLayout
#define ActivateKeyboardLayout TestActivateKeyboardLayout
#define LoadKeyboardLayoutW TestLoadKeyboardLayoutW
#define SystemParametersInfoW TestSystemParametersInfoW
#define BroadcastSystemMessageW TestBroadcastSystemMessageW
#define GetLocaleInfoW TestGetLocaleInfoW
#define RegOpenKeyExW TestRegOpenKeyExW
#define RegCreateKeyW TestRegCreateKeyW
#define RegDeleteKeyW TestRegDeleteKeyW
#define RegCloseKey TestRegCloseKey
#define RegQueryValueExW TestRegQueryValueExW
#define RegSetValueExW TestRegSetValueExW
#define GetKeyboardLayoutList TestGetKeyboardLayoutList
#include "input_list.c"
#undef GetKeyboardLayoutList
#undef RegSetValueExW
#undef RegQueryValueExW
#undef RegCloseKey
#undef RegDeleteKeyW
#undef RegCreateKeyW
#undef RegOpenKeyExW
#undef GetLocaleInfoW
#undef BroadcastSystemMessageW
#undef SystemParametersInfoW
#undef LoadKeyboardLayoutW
#undef ActivateKeyboardLayout
#undef UnloadKeyboardLayout
#undef free
#undef malloc

static WCHAR LocaleName[] = L"TestLocale";
static WCHAR LayoutName[] = L"TestLayout";

static LOCALE_LIST_NODE *MakeLocale(DWORD id)
{
    LOCALE_LIST_NODE *node = malloc(sizeof(*node));
    memset(node, 0, sizeof(*node));
    node->pszName = LocaleName;
    node->dwId = id;
    return node;
}

static LAYOUT_LIST_NODE *MakeLayout(DWORD klid)
{
    LAYOUT_LIST_NODE *node = malloc(sizeof(*node));
    memset(node, 0, sizeof(*node));
    node->dwKLID = klid;
    node->pszName = LayoutName;
    node->bTip = FALSE;
    return node;
}

static INPUT_LIST_NODE *AppendTestNode(LOCALE_LIST_NODE *locale, LAYOUT_LIST_NODE *layout, ULONG hkl)
{
    INPUT_LIST_NODE *node = InputList_AppendNode();
    node->pLocale = locale;
    node->pLayout = layout;
    node->hkl = (HKL)(ULONG_PTR)hkl;
    node->pszIndicator = NULL;
    node->wFlags = 0;
    return node;
}

static void ResetHarness(void)
{
    FreeCount = 0;
    AllocCount = 0;
    UnloadCalls = 0;
    UnloadFailOnHkl = 0;
    NextLoadedHkl = (HKL)0x5000;
    _InputList = NULL;
}

static int CountNodes(void)
{
    INPUT_LIST_NODE *current;
    int count = 0;

    for (current = _InputList; current; current = current->pNext)
        count++;
    return count;
}

START_TEST(DeleteLoops)
{
    LOCALE_LIST_NODE *locale = MakeLocale(0x00000409);
    LAYOUT_LIST_NODE *layout = MakeLayout(0x00000409);
    INPUT_LIST_NODE *n1, *n2, *n3, *n4;
    BOOL result;

    /*
     * Four chained nodes; n2 is removed in the first loop (unload succeeds),
     * n3 survives it (unload fails) and goes through the retry loop. Before the
     * fix both loops read the next pointer through the freed node, which the
     * quarantined poison fill turns into a fault or a corrupted walk.
     */
    ResetHarness();
    n1 = AppendTestNode(locale, layout, 0x04090409);
    n2 = AppendTestNode(locale, layout, 0x040a040a);
    n3 = AppendTestNode(locale, layout, 0x040b040b);
    n4 = AppendTestNode(locale, layout, 0x040c040c);

    n2->wFlags |= INPUT_LIST_NODE_FLAG_DELETED;
    n3->wFlags |= INPUT_LIST_NODE_FLAG_DELETED;
    UnloadFailOnHkl = 0x040b040b;

    result = InputList_Process();

    ok(result == FALSE, "InputList_Process returned %d\n", result);
    ok(CountNodes() == 2, "two nodes must survive, got %d\n", CountNodes());
    ok(_InputList == n1, "head is n1: %p vs %p\n", _InputList, n1);
    ok(n1->pNext == n4, "n1 links to n4: %p vs %p\n", n1->pNext, n4);
    ok(n4->pNext == NULL, "n4 ends the list: %p\n", n4->pNext);
    ok(n4->pPrev == n1, "n4 prev is n1: %p vs %p\n", n4->pPrev, n1);
    ok(n1->pPrev == NULL, "n1 starts the list: %p\n", n1->pPrev);
    ok(UnloadCalls >= 3, "unload attempts happened: %d\n", UnloadCalls);
    ok(FreeCount == 2, "exactly two nodes released, got %d\n", FreeCount);
    ok(InputList_GetAliveCount() == 2, "alive count: %d\n", InputList_GetAliveCount());

    free(locale);
    free(layout);
}

START_TEST(InstalledLayouts)
{
    int i;

    ResetHarness();
    LayoutList_Create();
    InputList_Create();
    ok_int(CountNodes(), 3);
    if (CountNodes() == 3)
    {
        ok(LayoutList_IsCarrier(_InputList->pLayout), "Simplified Chinese carrier offered for addition\n");
        ok(!LayoutList_IsCarrier(_InputList->pNext->pLayout), "US layout hidden\n");
        ok(LayoutList_IsCarrier(_InputList->pNext->pNext->pLayout), "Traditional Chinese carrier offered for addition\n");
    }
    InputList_Process();
    ok_wstr(Preload[0], L"00000409");
    ok_wstr(Preload[1], L"00000804");
    ok_wstr(Preload[2], L"00000404");
    InputList_Destroy();
    LayoutList_Destroy();
    for (i = 0; i < AllocCount; ++i)
        free(AllocPtr[i]);
}
