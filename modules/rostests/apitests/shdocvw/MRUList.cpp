/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for MRU List
 * COPYRIGHT:   Copyright 2023 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <stdio.h>
#include <shlwapi_undoc.h>
#include <versionhelpers.h>
#include <strsafe.h>
#include <wine/test.h>
#include <pseh/pseh2.h>

#define SUBKEY0 L"Software\\MRUListTest"
#define SUBSUBKEY0 L"Software\\MRUListTest\\0"
#define TEXT0 L"This is a test."
#define TEXT1 L"ReactOS rocks!"
#define MY_COMPUTER L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"

static void MRUList_DataList_0(void)
{
    HRESULT hr;
    IMruDataList *pList = NULL;
    UINT iSlot1, iSlot2, iSlot3;
    DWORD cbText;
    WCHAR szText[MAX_PATH];

    hr = CoCreateInstance(CLSID_MruLongList, NULL, CLSCTX_INPROC_SERVER,
                          IID_IMruDataList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    if (pList == NULL)
    {
        skip("pList was NULL\n");
        return;
    }

    hr = pList->InitData(26, 0, HKEY_CURRENT_USER, SUBKEY0, NULL);
    ok_hex(hr, S_OK);

    cbText = (wcslen(TEXT0) + 1) * sizeof(WCHAR);
    hr = pList->AddData((BYTE*)TEXT0, cbText, &iSlot1);
    ok_hex(hr, S_OK);
    ok_int(iSlot1, 0);

    hr = pList->FindData((BYTE*)TEXT0, cbText, &iSlot2);
    ok_hex(hr, S_OK);
    ok_int(iSlot1, iSlot2);

    cbText = sizeof(szText);
    hr = pList->GetData(iSlot1, (BYTE*)szText, cbText);
    ok_hex(hr, S_OK);
    ok_wstr(szText, TEXT0);

    cbText = (wcslen(TEXT1) + 1) * sizeof(WCHAR);
    hr = pList->AddData((BYTE*)TEXT1, cbText, &iSlot3);
    ok_hex(hr, S_OK);
    ok_int(iSlot3, 1);

    pList->Release();
}

static INT MRUList_Check(LPCWSTR pszSubKey, LPCWSTR pszValueName, LPCVOID pvData, DWORD cbData)
{
    BYTE abData[512];
    LONG error;
    DWORD dwSize = cbData;

    error = SHGetValueW(HKEY_CURRENT_USER, pszSubKey, pszValueName, NULL, abData, &dwSize);
    if (error != ERROR_SUCCESS)
        return -999;

#if 0
    printf("dwSize: %ld\n", dwSize);
    for (DWORD i = 0; i < dwSize; ++i)
    {
        printf("%02X ", abData[i]);
    }
    printf("\n");
#endif

    if (dwSize != cbData)
        return +999;

    if (!pvData)
        return TRUE;

    return memcmp(abData, pvData, cbData) == 0;
}

static void MRUList_DataList_1(void)
{
    HRESULT hr;
    IMruDataList *pList = NULL;
    UINT iSlot;

    hr = CoCreateInstance(CLSID_MruLongList, NULL, CLSCTX_INPROC_SERVER,
                          IID_IMruDataList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    if (pList == NULL)
    {
        skip("pList was NULL\n");
        return;
    }

    hr = pList->InitData(26, 0, HKEY_CURRENT_USER, SUBKEY0, NULL);
    ok_hex(hr, S_OK);

    DWORD cbText = (wcslen(TEXT0) + 1) * sizeof(WCHAR);
    hr = pList->FindData((BYTE*)TEXT0, cbText, &iSlot);
    ok_hex(hr, S_OK);
    ok_int(iSlot, 1);

    hr = pList->Delete(iSlot);
    ok_hex(hr, S_OK);

    iSlot = 0xCAFE;
    cbText = (wcslen(TEXT0) + 1) * sizeof(WCHAR);
    hr = pList->FindData((BYTE*)TEXT0, cbText, &iSlot);
    ok_hex(hr, E_FAIL);
    ok_int(iSlot, 0xCAFE);

    pList->Release();
}

static void MRUList_DataList_2(void)
{
    HRESULT hr;
    IMruDataList *pList = NULL;

    hr = CoCreateInstance(CLSID_MruLongList, NULL, CLSCTX_INPROC_SERVER,
                          IID_IMruDataList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    if (pList == NULL)
    {
        skip("pList was NULL\n");
        return;
    }

    hr = pList->InitData(26, 0, HKEY_CURRENT_USER, SUBKEY0, NULL);
    ok_hex(hr, S_OK);

    WCHAR szText[MAX_PATH];
    DWORD cbText = sizeof(szText);
    StringCchCopyW(szText, _countof(szText), L"====");
    hr = pList->GetData(0, (BYTE*)szText, cbText);
    ok_hex(hr, S_OK);
    ok_wstr(szText, L"ABC");

    StringCchCopyW(szText, _countof(szText), L"====");
    cbText = sizeof(szText);
    hr = pList->GetData(1, (BYTE*)szText, cbText);
    ok_hex(hr, S_OK);
    ok_wstr(szText, L"XYZ");

    pList->Release();
}

static void MRUList_DataList(void)
{
    if (IsWindowsVistaOrGreater() && !IsWindows10OrGreater())
    {
        skip("Only Windows XP and 10+ have CLSID_MruLongList\n");
        return;
    }

    SHDeleteKeyW(HKEY_CURRENT_USER, SUBKEY0);

    LONG error;
    error = SHSetValueW(HKEY_CURRENT_USER, SUBKEY0, NULL, REG_SZ, L"", sizeof(UNICODE_NULL));
    ok_long(error, ERROR_SUCCESS);

    error = SHGetValueW(HKEY_CURRENT_USER, SUBKEY0, NULL, NULL, NULL, NULL);
    ok_long(error, ERROR_SUCCESS);

    MRUList_DataList_0();
    ok_int(MRUList_Check(SUBKEY0, L"MRUListEx", "\x01\x00\x00\x00\x00\x00\x00\x00\xFF\xFF\xFF\xFF", 12), TRUE);

    MRUList_DataList_1();
    ok_int(MRUList_Check(SUBKEY0, L"MRUListEx", "\x01\x00\x00\x00\xFF\xFF\xFF\xFF", 8), TRUE);

    error = SHDeleteValueW(HKEY_CURRENT_USER, SUBKEY0, L"MRUList");
    ok_long(error, ERROR_FILE_NOT_FOUND);
    error = SHDeleteValueW(HKEY_CURRENT_USER, SUBKEY0, L"MRUListEx");
    ok_long(error, ERROR_SUCCESS);

    error = SHSetValueW(HKEY_CURRENT_USER, SUBKEY0, L"MRUList", REG_SZ, L"ab", 3 * sizeof(WCHAR));
    ok_long(error, ERROR_SUCCESS);
    error = SHSetValueW(HKEY_CURRENT_USER, SUBKEY0, L"a", REG_BINARY, L"ABC", 4 * sizeof(WCHAR));
    ok_long(error, ERROR_SUCCESS);
    error = SHSetValueW(HKEY_CURRENT_USER, SUBKEY0, L"b", REG_BINARY, L"XYZ", 4 * sizeof(WCHAR));
    ok_long(error, ERROR_SUCCESS);

    MRUList_DataList_2();
    ok_int(MRUList_Check(SUBKEY0, L"MRUListEx", "\x00\x00\x00\x00\x01\x00\x00\x00\xFF\xFF\xFF\xFF", 12), TRUE);

    error = SHDeleteValueW(HKEY_CURRENT_USER, SUBKEY0, L"MRUList");
    ok_long(error, ERROR_FILE_NOT_FOUND);
    error = SHDeleteValueW(HKEY_CURRENT_USER, SUBKEY0, L"MRUListEx");
    ok_long(error, ERROR_SUCCESS);

    SHDeleteKeyW(HKEY_CURRENT_USER, SUBKEY0);
}

static void MRUList_PidlList_0(void)
{
    HRESULT hr;
    IMruPidlList *pList = NULL;

    hr = CoCreateInstance(CLSID_MruPidlList, NULL, CLSCTX_INPROC_SERVER,
                          IID_IMruPidlList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    if (pList == NULL)
    {
        skip("pList was NULL\n");
        return;
    }

    LONG error;

    error = SHGetValueW(HKEY_CURRENT_USER, SUBKEY0, NULL, NULL, NULL, NULL);
    ok_long(error, ERROR_FILE_NOT_FOUND);

    hr = pList->InitList(32, HKEY_CURRENT_USER, SUBKEY0);
    ok_hex(hr, S_OK);

    error = SHGetValueW(HKEY_CURRENT_USER, SUBKEY0, NULL, NULL, NULL, NULL);
    ok_long(error, ERROR_FILE_NOT_FOUND);

    LPITEMIDLIST pidl1 = (LPITEMIDLIST)CoTaskMemAlloc(sizeof(ITEMIDLIST)), pidl2 = NULL;
    INT nExtra = 0;
    ZeroMemory(pidl1, sizeof(ITEMIDLIST));
    ok_hex(SHParseDisplayName(MY_COMPUTER, NULL, &pidl2, 0, NULL), S_OK);

    UINT uNodeSlot1 = 0xDEADFACE;
    hr = pList->UsePidl(pidl1, &uNodeSlot1, &nExtra);
    ok_hex(hr, S_OK);
    ok_hex(uNodeSlot1, 1);

    // "NodeSlot" value
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlot", "\x01\x00\x00\x00", 4), TRUE);

    // "NodeSlots" value (Not "NodeSlot")
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlots", "\x02", 1), TRUE);

    UINT uNodeSlot2 = 0xDEADFACE;
    hr = pList->UsePidl(pidl2, &uNodeSlot2, &nExtra);
    ok_hex(hr, S_OK);
    ok_hex(uNodeSlot2, 2);

    // "0" value
    ok_int(MRUList_Check(SUBKEY0, L"0", NULL, 22), TRUE);

    // "MRUListEx" value
    ok_int(MRUList_Check(SUBKEY0, L"MRUListEx", "\x00\x00\x00\x00\xFF\xFF\xFF\xFF", 8), TRUE);

    // "NodeSlot" value
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlot", "\x01\x00\x00\x00", 4), TRUE);

    // "NodeSlots" value
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlots", "\x02\x02", 2), TRUE);

    // SUBSUBKEY0: "MRUListEx" value
    ok_int(MRUList_Check(SUBSUBKEY0, L"MRUListEx", "\xFF\xFF\xFF\xFF", 4), TRUE);

    // SUBSUBKEY0: "NodeSlot" value
    ok_int(MRUList_Check(SUBSUBKEY0, L"NodeSlot", "\x02\x00\x00\x00", 4), TRUE);

    // QueryPidl
    UINT anNodeSlot[2], cNodeSlots;
    FillMemory(anNodeSlot, sizeof(anNodeSlot), 0xCC);
    cNodeSlots = 0xDEAD;
    hr = pList->QueryPidl(pidl1, _countof(anNodeSlot), anNodeSlot, &cNodeSlots);
    ok_long(hr, S_OK);
    ok_int(anNodeSlot[0], 1);
    ok_int(anNodeSlot[1], 0xCCCCCCCC);
    ok_int(cNodeSlots, 1);

    hr = pList->PruneKids(pidl1);

    // "MRUListEx" value
    ok_int(MRUList_Check(SUBKEY0, L"MRUListEx", "\x00\x00\x00\x00\xFF\xFF\xFF\xFF", 8), TRUE);

    // "NodeSlot" value
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlot", "\x01\x00\x00\x00", 4), TRUE);

    // "NodeSlots" value
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlots", "\x02\x00", 2), TRUE);

    FillMemory(anNodeSlot, sizeof(anNodeSlot), 0xCC);
    cNodeSlots = 0xBEEF;
    hr = pList->QueryPidl(pidl1, 0, anNodeSlot, &cNodeSlots);
    ok_long(hr, E_FAIL);
    ok_int(anNodeSlot[0], 0xCCCCCCCC);
    ok_int(anNodeSlot[1], 0xCCCCCCCC);
    ok_int(cNodeSlots, 0);

    FillMemory(anNodeSlot, sizeof(anNodeSlot), 0xCC);
    cNodeSlots = 0xDEAD;
    hr = pList->QueryPidl(pidl1, _countof(anNodeSlot), anNodeSlot, &cNodeSlots);
    ok_long(hr, S_OK);
    ok_int(anNodeSlot[0], 1);
    ok_int(anNodeSlot[1], 0xCCCCCCCC);
    ok_int(cNodeSlots, 1);

    FillMemory(anNodeSlot, sizeof(anNodeSlot), 0xCC);
    cNodeSlots = 0xDEAD;
    hr = pList->QueryPidl(pidl2, _countof(anNodeSlot), anNodeSlot, &cNodeSlots);
    ok_long(hr, S_FALSE);
    ok_int(anNodeSlot[0], 1);
    ok_int(anNodeSlot[1], 0xCCCCCCCC);
    ok_int(cNodeSlots, 1);

    pList->Release();
    ILFree(pidl1);
    ILFree(pidl2);
}

static void MRUList_PidlSlots(IMruPidlList *pList, LPCITEMIDLIST pidl, HRESULT hrExpected,
                              UINT cExpected, UINT n0, UINT n1, UINT n2, INT nLine)
{
    UINT anSlots[4] = { 0xCC, 0xCC, 0xCC, 0xCC }, cSlots = 0xDEAD;
    HRESULT hr = pList->QueryPidl(pidl, _countof(anSlots), anSlots, &cSlots);

    ok_(__FILE__, nLine)(hr == hrExpected, "hr is 0x%lX\n", hr);
    ok_(__FILE__, nLine)(cSlots == cExpected, "cSlots is %u\n", cSlots);
    ok_(__FILE__, nLine)(anSlots[0] == n0 && anSlots[1] == n1 && anSlots[2] == n2 && anSlots[3] == 0xCC,
                         "Slots are %u, %u, %u, %u\n", anSlots[0], anSlots[1], anSlots[2], anSlots[3]);
}

static UINT MRUList_UsePidl(IMruPidlList *pList, LPCITEMIDLIST pidl)
{
    UINT nSlot = 0xDEAD;
    INT nExtra = 0;
    HRESULT hr = pList->UsePidl(pidl, &nSlot, &nExtra);
    ok_hex(hr, S_OK);
    return nSlot;
}

static void MRUList_PidlList_Tree(void)
{
    static const ITEMIDLIST Desktop = { };
    WCHAR szWindows[MAX_PATH], szSystem[MAX_PATH];
    WCHAR szPrograms[MAX_PATH];
    LPITEMIDLIST pidlComputer = NULL, pidlWindows = NULL, pidlSystem = NULL, pidlPrograms = NULL;
    UINT nSlot = 0xDEAD;
    INT nExtra = 0;
    IMruPidlList *pList = NULL;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_MruPidlList, NULL, CLSCTX_INPROC_SERVER, IID_IMruPidlList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    if (pList == NULL)
        return;

    GetWindowsDirectoryW(szWindows, _countof(szWindows));
    GetSystemDirectoryW(szSystem, _countof(szSystem));
    GetEnvironmentVariableW(L"ProgramFiles", szPrograms, _countof(szPrograms));
    ok_hex(SHParseDisplayName(szPrograms, NULL, &pidlPrograms, 0, NULL), S_OK);
    ok_hex(SHParseDisplayName(MY_COMPUTER, NULL, &pidlComputer, 0, NULL), S_OK);
    ok_hex(SHParseDisplayName(szWindows, NULL, &pidlWindows, 0, NULL), S_OK);
    ok_hex(SHParseDisplayName(szSystem, NULL, &pidlSystem, 0, NULL), S_OK);

    hr = pList->InitList(3, HKEY_CURRENT_USER, SUBKEY0);
    ok_hex(hr, S_OK);

    ok_int(MRUList_UsePidl(pList, &Desktop), 1);
    ok_int(MRUList_UsePidl(pList, pidlWindows), 2);
    MRUList_PidlSlots(pList, pidlWindows, S_OK, 2, 2, 1, 0xCC, __LINE__);
    MRUList_PidlSlots(pList, pidlSystem, S_FALSE, 2, 2, 1, 0xCC, __LINE__);
    MRUList_PidlSlots(pList, pidlComputer, S_FALSE, 1, 1, 0xCC, 0xCC, __LINE__);

    ok_int(MRUList_UsePidl(pList, pidlComputer), 3);
    ok_int(MRUList_UsePidl(pList, pidlWindows), 2);
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlots", "\x02\x02\x02", 3), TRUE);
    MRUList_PidlSlots(pList, pidlSystem, S_FALSE, 3, 2, 3, 1, __LINE__);
    pList->Release();

    pList = NULL;
    hr = CoCreateInstance(CLSID_MruPidlList, NULL, CLSCTX_INPROC_SERVER, IID_IMruPidlList, (LPVOID*)&pList);
    ok_hex(hr, S_OK);
    hr = pList->InitList(3, HKEY_CURRENT_USER, SUBKEY0);
    ok_hex(hr, S_OK);
    MRUList_PidlSlots(pList, pidlWindows, S_OK, 3, 2, 3, 1, __LINE__);

    // The list is full, and the only branch ends with the new folder itself
    hr = pList->UsePidl(pidlSystem, &nSlot, &nExtra);
    ok_hex(hr, E_FAIL);
    ok_int(nSlot, 0);
    MRUList_PidlSlots(pList, pidlSystem, S_FALSE, 3, 2, 3, 1, __LINE__);
    hr = pList->PruneKids(pidlWindows);
    ok_hex(hr, S_OK);

    // The folder unused for longest gives its slot to the new one
    ok_int(MRUList_UsePidl(pList, pidlPrograms), 2);
    MRUList_PidlSlots(pList, pidlPrograms, S_OK, 3, 2, 3, 1, __LINE__);
    MRUList_PidlSlots(pList, pidlWindows, S_FALSE, 2, 3, 1, 0xCC, __LINE__);

    hr = pList->PruneKids(pidlComputer);
    ok_hex(hr, S_OK);
    ok_int(MRUList_Check(SUBKEY0, L"NodeSlots", "\x02\x00\x02", 3), TRUE);
    MRUList_PidlSlots(pList, pidlSystem, S_FALSE, 2, 3, 1, 0xCC, __LINE__);
    ok_int(MRUList_UsePidl(pList, pidlSystem), 2);

    pList->Release();
    ILFree(pidlComputer);
    ILFree(pidlWindows);
    ILFree(pidlSystem);
    ILFree(pidlPrograms);
}

static void MRUList_PidlList(void)
{
    if (IsWindowsVistaOrGreater() && !IsWindows10OrGreater())
    {
        skip("Only Windows XP and 10+ have CLSID_MruPidlList\n");
        return;
    }

    SHDeleteKeyW(HKEY_CURRENT_USER, SUBKEY0);

    MRUList_PidlList_0();

    SHDeleteKeyW(HKEY_CURRENT_USER, SUBKEY0);

    MRUList_PidlList_Tree();

    SHDeleteKeyW(HKEY_CURRENT_USER, SUBKEY0);
}

START_TEST(MRUList)
{
    HRESULT hr = CoInitialize(NULL);
    ok_hex(hr, S_OK);

    MRUList_DataList();
    MRUList_PidlList();

    if (SUCCEEDED(hr))
        CoUninitialize();
}
