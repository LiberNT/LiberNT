/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for CShellLink
 * PROGRAMMER:      Andreas Maier
 */

#include "shelltest.h"

#define NDEBUG
#include <debug.h>
#include <stdio.h>
#include <shellutils.h>

/* Test IShellLink::SetPath with environment-variables, existing, non-existing, ...*/
typedef struct
{
    PCWSTR pathIn;
    HRESULT hrSetPath;

    /* Test 1 - hrGetPathX = IShellLink::GetPath(pathOutX, ... , flagsX); */
    PCWSTR pathOut1;
    DWORD flags1;
    HRESULT hrGetPath1;
    BOOL expandPathOut1;

    /* Test 2 */
    PCWSTR pathOut2;
    DWORD flags2;
    HRESULT hrGetPath2;
    BOOL expandPathOut2;
} TEST_SHELL_LINK_DEF;

static TEST_SHELL_LINK_DEF linkTestList_WS03[] =
{
    {
        L"%comspec%",                                                 S_OK,
        L"%comspec%",                                 SLGP_SHORTPATH, S_OK, TRUE,
        L"%comspec%",                                 SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%anyvar%",                                                  E_INVALIDARG,
        L"",                                          SLGP_SHORTPATH, S_FALSE, FALSE,
        L"",                                          SLGP_RAWPATH,   S_FALSE, FALSE
    },
    {
        L"%anyvar%%comspec%",                                         S_OK,
        L"c:\\%anyvar%%comspec%",                     SLGP_SHORTPATH, S_OK, TRUE,
        L"%anyvar%%comspec%",                         SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%temp%",                                                    S_OK,
        L"%temp%",                                    SLGP_SHORTPATH, S_OK, TRUE,
        L"%temp%",                                    SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%shell%",                                                   S_OK,
        L"%systemroot%\\system32\\%shell%",           SLGP_SHORTPATH, S_OK, TRUE,
        L"%shell%",                                   SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"u:\\anypath\\%anyvar%",                                     S_OK,
        L"u:\\anypath\\%anyvar%",                     SLGP_SHORTPATH, S_OK, TRUE,
        L"u:\\anypath\\%anyvar%",                     SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"c:\\temp",                                                  S_OK,
        L"c:\\temp",                                  SLGP_SHORTPATH, S_OK, FALSE,
        L"c:\\temp",                                  SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"cmd.exe",                                                   S_OK,
        L"%comspec%",                                 SLGP_SHORTPATH, S_OK, TRUE,
        L"%comspec%",                                 SLGP_RAWPATH,   S_OK, TRUE
    },
    {
        L"%systemroot%\\non-existent-file",                           S_OK,
        L"%systemroot%\\non-existent-file",           SLGP_SHORTPATH, S_OK, TRUE,
        L"%systemroot%\\non-existent-file",           SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"c:\\non-existent-path\\non-existent-file",                  S_OK,
        L"c:\\non-existent-path\\non-existent-file",  SLGP_SHORTPATH, S_OK, FALSE,
        L"c:\\non-existent-path\\non-existent-file",  SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"non-existent-file",                                         E_INVALIDARG,
        L"",                                          SLGP_SHORTPATH, S_FALSE, FALSE,
        L"",                                          SLGP_RAWPATH,   S_FALSE, FALSE
    },
};

static TEST_SHELL_LINK_DEF linkTestList_Vista[] =
{
    {
        L"%comspec%",                                                 S_OK,
        L"%comspec%",                                 SLGP_SHORTPATH, S_OK, TRUE,
        L"%comspec%",                                 SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%anyvar%",                                                  S_OK,
        L"%USERPROFILE%\\Desktop\\%anyvar%",          SLGP_SHORTPATH, S_OK, TRUE,
        L"%USERPROFILE%\\Desktop\\%anyvar%",          SLGP_RAWPATH,   S_OK, TRUE
    },
    {
        L"%anyvar%%comspec%",                                         E_INVALIDARG,
        L"",                                          SLGP_SHORTPATH, S_FALSE, TRUE,
        L"%anyvar%%comspec%",                         SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%temp%",                                                    S_OK,
        L"%temp%",                                    SLGP_SHORTPATH, S_OK, TRUE,
        L"%temp%",                                    SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"%shell%",                                                   S_OK,
        L"%systemroot%\\system32\\%shell%",           SLGP_SHORTPATH, S_OK, TRUE,
        L"%shell%",                                   SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"u:\\anypath\\%anyvar%",                                     S_OK,
        L"u:\\anypath\\%anyvar%",                     SLGP_SHORTPATH, S_OK, TRUE,
        L"u:\\anypath\\%anyvar%",                     SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"c:\\temp",                                                  S_OK,
        L"c:\\temp",                                  SLGP_SHORTPATH, S_OK, FALSE,
        L"c:\\temp",                                  SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"cmd.exe",                                                   S_OK,
        L"%comspec%",                                 SLGP_SHORTPATH, S_OK,  TRUE,
        L"%comspec%",                                 SLGP_RAWPATH,   S_OK,  TRUE
    },
    {
        L"%systemroot%\\non-existent-file",                           S_OK,
        L"%systemroot%\\non-existent-file",           SLGP_SHORTPATH, S_OK, TRUE,
        L"%systemroot%\\non-existent-file",           SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"c:\\non-existent-path\\non-existent-file",                  S_OK,
        L"c:\\non-existent-path\\non-existent-file",  SLGP_SHORTPATH, S_OK, FALSE,
        L"c:\\non-existent-path\\non-existent-file",  SLGP_RAWPATH,   S_OK, FALSE
    },
    {
        L"non-existent-file",                                         S_OK,
        L"%USERPROFILE%\\Desktop\\non-existent-file", SLGP_SHORTPATH, S_OK, TRUE,
        L"%USERPROFILE%\\Desktop\\non-existent-file", SLGP_RAWPATH,   S_OK, TRUE
    },
};

static
VOID
test_checklinkpath(UINT i, TEST_SHELL_LINK_DEF* testDef)
{
static WCHAR evVar[MAX_PATH];

    HRESULT hr, expectedHr;
    WCHAR wPathOut[MAX_PATH];
    BOOL expandPathOut;
    PCWSTR expectedPathOut;
    CComPtr<IShellLinkW> psl;
    UINT i1;
    DWORD flags;

    hr = CoCreateInstance(CLSID_ShellLink,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellLinkW, &psl));
    ok(hr == S_OK, "CoCreateInstance, hr = 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellLink\n");
        return;
    }

    hr = psl->SetPath(testDef->pathIn);
    ok(hr == testDef->hrSetPath, "IShellLink::SetPath(%d), got hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrSetPath);

    expectedPathOut = NULL;
    for (i1 = 0; i1 <= 1; i1++)
    {
        if (i1 == 0) /* Usually SLGP_SHORTPATH */
        {
            flags = testDef->flags1;
            expandPathOut = testDef->expandPathOut1;
            expectedPathOut = testDef->pathOut1;
            expectedHr = testDef->hrGetPath1;
        }
        else // if (i1 == 1) /* Usually SLGP_RAWPATH */
        {
            flags = testDef->flags2;
            expandPathOut = testDef->expandPathOut2;
            expectedPathOut = testDef->pathOut2;
            expectedHr = testDef->hrGetPath2;
        }

        /* Patch some variables */
        if (expandPathOut)
        {
            ExpandEnvironmentStringsW(expectedPathOut, evVar, _countof(evVar));
            DPRINT("** %S **\n",evVar);
            expectedPathOut = evVar;
        }

        hr = psl->GetPath(wPathOut, _countof(wPathOut), NULL, flags);
        ok(hr == expectedHr,
           "IShellLink::GetPath(%d), flags 0x%lx, got hr = 0x%lx, expected 0x%lx\n",
            i, flags, hr, expectedHr);
        ok(_wcsicmp(wPathOut, expectedPathOut) == 0,
           "IShellLink::GetPath(%d), flags 0x%lx, in %S, got %S, expected %S\n",
           i, flags, testDef->pathIn, wPathOut, expectedPathOut);
    }
}

static
VOID
TestShellLink(void)
{
    UINT i, TestListCnt;
    TEST_SHELL_LINK_DEF* Test;

    /* Needed for test */
    SetEnvironmentVariableW(L"shell", L"cmd.exe");

    if (GetNTVersion() <= _WIN32_WINNT_WS03)
    {
        Test = linkTestList_WS03;
        TestListCnt = _countof(linkTestList_WS03);
    }
    else
    {
        Test = linkTestList_Vista;
        TestListCnt = _countof(linkTestList_Vista);
    }

    for (i = 0; i < TestListCnt; ++i)
    {
        DPRINT("IShellLink-Test(%d): %S\n", i, Test[i].pathIn);
        test_checklinkpath(i, &Test[i]);
    }

    SetEnvironmentVariableW(L"shell",NULL);
}

static
VOID
TestDescription(void)
{
    HRESULT hr;
    CComPtr<IShellLinkW> psl;
    WCHAR buffer[64];
    PCWSTR testDescription = L"This is a test description";

    /* Test SetDescription */
    hr = CoCreateInstance(CLSID_ShellLink,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellLinkW, &psl));
    ok(hr == S_OK, "CoCreateInstance, hr = 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellLink\n");
        return;
    }

    memset(buffer, 0x55, sizeof(buffer));
    hr = psl->GetDescription(buffer, RTL_NUMBER_OF(buffer));
    ok(hr == S_OK, "IShellLink::GetDescription returned hr = 0x%lx\n", hr);
    ok(buffer[0] == 0, "buffer[0] = %x\n", buffer[0]);
    ok(buffer[1] == 0x5555, "buffer[1] = %x\n", buffer[1]);

    hr = psl->SetDescription(testDescription);
    ok(hr == S_OK, "IShellLink::SetDescription returned hr = 0x%lx\n", hr);

    memset(buffer, 0x55, sizeof(buffer));
    hr = psl->GetDescription(buffer, RTL_NUMBER_OF(buffer));
    ok(hr == S_OK, "IShellLink::GetDescription returned hr = 0x%lx\n", hr);
    ok(buffer[wcslen(testDescription)] == 0, "buffer[n] = %x\n", buffer[wcslen(testDescription)]);
    ok(buffer[wcslen(testDescription) + 1] == 0x5555, "buffer[n+1] = %x\n", buffer[wcslen(testDescription) + 1]);
    ok(!wcscmp(buffer, testDescription), "buffer = '%ls'\n", buffer);

    hr = psl->SetDescription(NULL);
    ok(hr == S_OK, "IShellLink::SetDescription returned hr = 0x%lx\n", hr);

    memset(buffer, 0x55, sizeof(buffer));
    hr = psl->GetDescription(buffer, RTL_NUMBER_OF(buffer));
    ok(hr == S_OK, "IShellLink::GetDescription returned hr = 0x%lx\n", hr);
    ok(buffer[0] == 0, "buffer[0] = %x\n", buffer[0]);
    ok(buffer[1] == 0x5555, "buffer[1] = %x\n", buffer[1]);
}


/* Test IShellLink::Get/SetIconLocation and IExtractIcon::GetIconLocation */
typedef struct
{
    PCWSTR FilePath;

    /* Expected results */
    HRESULT hrDefIcon;  // Return value for GIL_DEFAULTICON
    HRESULT hrForShrt;  // Return value for GIL_FORSHORTCUT
    /* Return values for GIL_FORSHELL */
    HRESULT hrForShell;
    PCWSTR  IconPath;
    UINT    Flags;
} TEST_SHELL_ICON;

static TEST_SHELL_ICON ShIconTests[] =
{
    /* Executable with icons */
    {L"%SystemRoot%\\system32\\cmd.exe", S_FALSE, E_INVALIDARG,
     S_OK, L"%SystemRoot%\\system32\\cmd.exe", GIL_NOTFILENAME | GIL_PERINSTANCE},

    /* Executable without icon */
    {L"%SystemRoot%\\system32\\autochk.exe", S_FALSE, E_INVALIDARG,
     S_OK, L"%SystemRoot%\\system32\\autochk.exe", GIL_NOTFILENAME | GIL_PERINSTANCE},

    /* Existing file */
    {L"%SystemRoot%\\system32\\shell32.dll", S_FALSE, E_INVALIDARG,
     S_OK, L"*", GIL_NOTFILENAME | GIL_PERCLASS},

    /* Non-existing files */
    {L"%SystemRoot%\\non-existent-file.sdf", S_FALSE, E_INVALIDARG,
     S_OK, L"*", GIL_NOTFILENAME | GIL_PERCLASS},
    {L"c:\\non-existent-path\\non-existent-file.sdf", S_FALSE, E_INVALIDARG,
     S_OK, L"*", GIL_NOTFILENAME | GIL_PERCLASS},
};

static
VOID
test_iconlocation(UINT i, TEST_SHELL_ICON* testDef)
{
    HRESULT hr;
    CComPtr<IShellLinkW> psl;
    CComPtr<IExtractIconW> pei;
    INT iIcon;
    UINT wFlags;
    PCWSTR pszExplorer = L"%SystemRoot%\\explorer.exe";
    WCHAR szPath[MAX_PATH];
    WCHAR szPath2[MAX_PATH];

    hr = CoCreateInstance(CLSID_ShellLink,
                          NULL,
                          CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(IShellLinkW, &psl));
    ok(hr == S_OK, "CoCreateInstance, hr = 0x%lx\n", hr);
    if (FAILED(hr))
    {
        skip("Could not instantiate CShellLink\n");
        return;
    }

    /* Set the path to a file */
    ExpandEnvironmentStringsW(testDef->FilePath, szPath, _countof(szPath));
    hr = psl->SetPath(szPath);
    ok(hr == S_OK, "IShellLink::SetPath failed, hr = 0x%lx\n", hr);

    /*
     * This test shows that this does not imply that the icon is automatically
     * set and be retrieved naively by a call to IShellLink::GetIconLocation.
     */
    iIcon = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = psl->GetIconLocation(szPath, _countof(szPath), &iIcon);
    ok(hr == S_OK, "IShellLink::GetIconLocation(%d) failed, hr = 0x%lx\n", i, hr);
    ok(*szPath == L'\0', "IShellLink::GetIconLocation(%d) returned '%S'\n", i, szPath);
    ok(iIcon == 0, "IShellLink::GetIconLocation(%d) returned %d, expected %d\n", i, iIcon, 0);

    /* Try to grab the IExtractIconW interface */
    hr = psl->QueryInterface(IID_PPV_ARG(IExtractIconW, &pei));
    ok(hr == S_OK, "IShellLink::QueryInterface(IExtractIconW)(%d) failed, hr = 0x%lx\n", i, hr);
    if (!pei)
    {
        win_skip("No IExtractIconW interface\n");
        return;
    }

    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_DEFAULTICON, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrDefIcon, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrDefIcon);
    ok(*szPath == L'\0', "IExtractIcon::GetIconLocation(%d) returned '%S'\n", i, szPath);
    // ok(iIcon == 0, "IExtractIcon::GetIconLocation(%d) returned %d\n", i, iIcon);

    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_FORSHORTCUT, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrForShrt, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrForShrt);
    // Here, both szPath and iIcon are untouched...

    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_FORSHELL, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrForShell, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrForShell);
    ok(wFlags == testDef->Flags, "IExtractIcon::GetIconLocation(%d) returned wFlags = 0x%x, expected 0x%x\n", i, wFlags, testDef->Flags);
    /*
     * Actually, even if wFlags specifies GIL_NOTFILENAME, a correct file name is returned
     * for executables only (at least...), otherwise we can get an asterix '*'.
     */
    ExpandEnvironmentStringsW(testDef->IconPath, szPath2, _countof(szPath2));
    ok(_wcsicmp(szPath2, szPath) == 0, "IExtractIcon::GetIconLocation(%d) returned '%S', expected '%S'\n", i, szPath, szPath2);

    // ok(*szPath == L'\0', "IExtractIcon::GetIconLocation returned '%S'\n", szPath);
    // ok(iIcon == 0, "IExtractIcon::GetIconLocation returned %d\n", iIcon);
    // ok(FALSE, "hr = 0x%lx, szPath = '%S', iIcon = %d, wFlags = %d\n", hr, szPath, iIcon, wFlags);


    /*
     * Now we test what happens when we explicitly set an icon to the shortcut.
     * Note that actually, SetIconLocation() does not verify whether the file
     * really exists.
     */
    hr = psl->SetIconLocation(pszExplorer, 1);
    ok(hr == S_OK, "IShellLink::SetIconLocation(%d) failed, hr = 0x%lx\n", i, hr);

    /*
     * First, we call IShellLink::GetIconLocation. We retrieve
     * exactly what we specified with SetIconLocation.
     */
    iIcon = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = psl->GetIconLocation(szPath, _countof(szPath), &iIcon);
    ok(hr == S_OK, "IShellLink::GetIconLocation(%d) failed, hr = 0x%lx\n", i, hr);
    ok(wcscmp(szPath, pszExplorer) == 0, "IShellLink::GetIconLocation(%d) returned '%S', expected '%S'\n", i, szPath, pszExplorer);
    ok(iIcon == 1, "IShellLink::GetIconLocation(%d) returned %d, expected %d\n", i, iIcon, 1);

    /*
     * Now we test what happens with IExtractIcon::GetIconLocation.
     * We see that it retrieves the icon of the shortcut's underlying file.
     */
    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_DEFAULTICON, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrDefIcon, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrDefIcon);
    ok(*szPath == L'\0', "IExtractIcon::GetIconLocation(%d) returned '%S'\n", i, szPath);
    // ok(iIcon == 0, "IExtractIcon::GetIconLocation(%d) returned %d\n", i, iIcon);

    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_FORSHORTCUT, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrForShrt, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrForShrt);
    // Here, both szPath and iIcon are untouched...

    iIcon = wFlags = 0xdeadbeef;
    wcscpy(szPath, L"garbage");
    hr = pei->GetIconLocation(GIL_FORSHELL, szPath, _countof(szPath), &iIcon, &wFlags);
    ok(hr == testDef->hrForShell, "IExtractIcon::GetIconLocation(%d) returned hr = 0x%lx, expected 0x%lx\n", i, hr, testDef->hrForShell);
    ok(wFlags == testDef->Flags, "IExtractIcon::GetIconLocation(%d) returned wFlags = 0x%x, expected 0x%x\n", i, wFlags, testDef->Flags);
    /*
     * Actually, even if wFlags specifies GIL_NOTFILENAME, a correct file name is returned
     * for executables only (at least...), otherwise we can get an asterix '*'.
     */
    ExpandEnvironmentStringsW(testDef->IconPath, szPath2, _countof(szPath2));
    ok(_wcsicmp(szPath2, szPath) == 0, "IExtractIcon::GetIconLocation(%d) returned '%S', expected '%S'\n", i, szPath, szPath2);

    // ok(*szPath == L'\0', "IExtractIcon::GetIconLocation returned '%S'\n", szPath);
    // ok(iIcon == 0, "IExtractIcon::GetIconLocation returned %d\n", iIcon);
    // ok(FALSE, "hr = 0x%lx, szPath = '%S', iIcon = %d, wFlags = %d\n", hr, szPath, iIcon, wFlags);
}

static
VOID
TestIconLocation(void)
{
    UINT i;

    for (i = 0; i < _countof(ShIconTests); ++i)
    {
        test_iconlocation(i, &ShIconTests[i]);
    }
}


START_TEST(CShellLink)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    TestShellLink();
    TestDescription();
    TestIconLocation();

    CoUninitialize();
}

static void CheckShortcutCaption(IShellFolder *folder, PCUITEMID_CHILD child)
{
    CComPtr<IContextMenu> menu;
    HRESULT result = folder->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL,
                                           reinterpret_cast<void **>(&menu));
    ok(SUCCEEDED(result) && menu, "Could not obtain context menu: %#lx\n", result);
    if (FAILED(result) || !menu)
        return;

    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "Could not create popup menu\n");
    if (!popup)
        return;

    result = menu->QueryContextMenu(popup, 0, 1, 0x7fff, CMF_NORMAL);
    ok(SUCCEEDED(result), "QueryContextMenu failed: %#lx\n", result);
    if (SUCCEEDED(result))
    {
        UINT matches = 0, shortcut = 0, key = 0;
        const INT count = GetMenuItemCount(popup);
        for (INT index = 0; index < count; ++index)
        {
            WCHAR caption[64];
            INT length = GetMenuStringW(popup, index, caption, _countof(caption), MF_BYPOSITION);
            if (!length)
                continue;

            WCHAR *marker = wcschr(caption, L'&');
            WCHAR mnemonic = marker ? marker[1] : 0;
            if (marker)
                memmove(marker, marker + 1, (caption + length - marker) * sizeof(*marker));

            if (!_wcsicmp(caption, L"Create shortcut") || !_wcsicmp(caption, L"Create Link"))
            {
                ++matches;
                shortcut = !_wcsicmp(caption, L"Create shortcut");
                key = mnemonic;
            }
        }
        ok(matches == 1, "Expected one shortcut entry, got %u\n", matches);
        ok(shortcut, "Expected the Create shortcut caption\n");
        ok(key == L's' || key == L'S', "Expected S for Create shortcut, got %#x\n", key);
    }
    DestroyMenu(popup);
}

START_TEST(DesktopShortcutCaption)
{
    if (GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("Properties menu text requires US English\n");
        return;
    }

    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(result), "Could not initialize COM: %#lx\n", result);
    if (FAILED(result))
        return;

    WCHAR directory[MAX_PATH], file[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    BOOL created = length && length < _countof(directory) && GetTempFileNameW(directory, L"lnk", 0, file);
    ok(created, "Could not create a temporary file\n");
    if (created)
    {
        CComHeapPtr<ITEMIDLIST> absolute;
        result = SHParseDisplayName(file, NULL, &absolute, 0, NULL);
        ok(SUCCEEDED(result) && absolute, "Could not parse the temporary file path: %#lx\n", result);
        if (SUCCEEDED(result) && absolute)
        {
            CComPtr<IShellFolder> parent;
            PCUITEMID_CHILD child;
            result = SHBindToParent(absolute, IID_PPV_ARG(IShellFolder, &parent), &child);
            ok(SUCCEEDED(result) && parent, "Could not bind to the temporary folder: %#lx\n", result);
            if (SUCCEEDED(result) && parent)
                CheckShortcutCaption(parent, child);
        }
        ok(DeleteFileW(file), "Could not remove the temporary file\n");
    }

    CoUninitialize();
}

START_TEST(CShellLinkExecuteProcessHandle)
{
    HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(result), "Could not initialize COM: %#lx\n", result);
    if (FAILED(result))
        return;

    WCHAR directory[MAX_PATH], file[MAX_PATH], linkFile[MAX_PATH], comspec[MAX_PATH];
    DWORD length = GetTempPathW(_countof(directory), directory);
    BOOL created = length && length < _countof(directory) && GetTempFileNameW(directory, L"lnk", 0, file);
    ok(created, "Could not create a temporary file\n");
    if (created)
    {
        lstrcpyW(linkFile, file);
        PathRenameExtensionW(linkFile, L".lnk");
        ok(ExpandEnvironmentStringsW(L"%ComSpec%", comspec, _countof(comspec)) != 0, "Could not expand %%ComSpec%%\n");

        CComPtr<IShellLinkW> link;
        result = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &link));
        ok(SUCCEEDED(result) && link, "Could not create IShellLinkW: %#lx\n", result);
        if (SUCCEEDED(result) && link)
        {
            result = link->SetPath(comspec);
            ok(SUCCEEDED(result), "SetPath failed: %#lx\n", result);
            WCHAR arguments[MAX_PATH + 32];
            wsprintfW(arguments, L"/c echo done>\"%s.done\"", linkFile);
            result = link->SetArguments(arguments);
            ok(SUCCEEDED(result), "SetArguments failed: %#lx\n", result);

            CComPtr<IPersistFile> persist;
            result = link->QueryInterface(IID_PPV_ARG(IPersistFile, &persist));
            ok(SUCCEEDED(result) && persist, "Could not get IPersistFile: %#lx\n", result);
            if (SUCCEEDED(result) && persist)
            {
                result = persist->Save(linkFile, TRUE);
                ok(SUCCEEDED(result), "Save failed: %#lx\n", result);

                WCHAR marker[MAX_PATH + 8];
                wsprintfW(marker, L"%s.done", linkFile);
                SHELLEXECUTEINFOW sei = { sizeof(sei) };
                sei.fMask = SEE_MASK_NOCLOSEPROCESS;
                sei.lpFile = linkFile;
                sei.nShow = SW_HIDE;
                BOOL executed = ShellExecuteExW(&sei);
                ok(executed, "ShellExecuteExW failed: %lu\n", GetLastError());
                if (executed)
                {
                    ok(sei.hProcess != NULL, "hProcess is NULL\n");
                    int waited = 0;
                    while (GetFileAttributesW(marker) == INVALID_FILE_ATTRIBUTES && waited++ < 100)
                        Sleep(100);
                    ok(GetFileAttributesW(marker) != INVALID_FILE_ATTRIBUTES, "The link target did not run\n");
                    if (sei.hProcess)
                        CloseHandle(sei.hProcess);
                }
                DeleteFileW(marker);
            }
        }
        DeleteFileW(linkFile);
        ok(DeleteFileW(file), "Could not remove the temporary file\n");
    }

    CoUninitialize();
}

static void CheckLinkExecution(PCWSTR LinkFile, PCSTR Name, ULONG Mask, PCWSTR ClassName, HKEY ClassKey, DWORD Expected)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    DWORD ExitCode = 0;

    Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Mask;
    Info.lpFile = LinkFile;
    Info.lpClass = ClassName;
    Info.hkeyClass = ClassKey;
    Info.nShow = SW_HIDE;
    ok(ShellExecuteExW(&Info), "%s: ShellExecuteExW failed: %lu\n", Name, GetLastError());
    ok(Info.hProcess != NULL, "%s: no process handle\n", Name);
    if (!Info.hProcess)
        return;
    ok_long(WaitForSingleObject(Info.hProcess, INFINITE), WAIT_OBJECT_0);
    ok(GetExitCodeProcess(Info.hProcess, &ExitCode), "%s: GetExitCodeProcess failed: %lu\n", Name, GetLastError());
    ok(ExitCode == Expected, "%s: exit code %lu, expected %lu\n", Name, ExitCode, Expected);
    CloseHandle(Info.hProcess);
}

static void CheckNoCommand(PCWSTR LinkFile, PCSTR Name, ULONG Mask, PCWSTR ClassName, HKEY ClassKey)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };

    Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Mask;
    Info.lpFile = LinkFile;
    Info.lpClass = ClassName;
    Info.hkeyClass = ClassKey;
    Info.nShow = SW_HIDE;
    SetLastError(0xdeadbeef);
    ok(!ShellExecuteExW(&Info), "%s: ShellExecuteExW succeeded\n", Name);
    ok(GetLastError() == ERROR_NO_ASSOCIATION, "%s: error %lu\n", Name, GetLastError());
    ok(Info.hInstApp == (HINSTANCE)SE_ERR_NOASSOC, "%s: hInstApp %p\n", Name, Info.hInstApp);
    ok(Info.hProcess == NULL, "%s: got a process handle\n", Name);
    if (Info.hProcess)
        CloseHandle(Info.hProcess);
}

/* Another run may use the same names, so only a directory and a key that this run created belong to it */
static BOOL CreateOwnDirectory(PCWSTR Parent, PWSTR Directory)
{
    for (UINT i = 0; i < 1000; i++)
    {
        wsprintfW(Directory, L"%sCShellLinkExecuteClass%u", Parent, i);
        if (CreateDirectoryW(Directory, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static HKEY CreateOwnClass(PWSTR ClassName, PWSTR ClassPath)
{
    for (UINT i = 0; i < 1000; i++)
    {
        DWORD Disposition;
        HKEY Key;

        wsprintfW(ClassName, L"CShellLinkExecuteClass%u", i);
        wsprintfW(ClassPath, L"Software\\Classes\\%s", ClassName);
        if (RegCreateKeyExW(HKEY_CURRENT_USER, ClassPath, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, &Disposition))
            return NULL;
        if (Disposition == REG_CREATED_NEW_KEY)
            return Key;
        RegCloseKey(Key);
    }
    return NULL;
}

START_TEST(CShellLinkExecuteClass)
{
    WCHAR ClassName[64], ClassPath[96];
    WCHAR Parent[MAX_PATH], LongParent[MAX_PATH], Directory[MAX_PATH], LinkFile[MAX_PATH];
    WCHAR ComSpec[MAX_PATH], Command[MAX_PATH * 3];
    BOOL OwnDirectory;
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    HKEY Key, LinkKey = NULL;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetEnvironmentVariableW(L"ComSpec", ComSpec, _countof(ComSpec));
    GetTempPathW(_countof(Parent), Parent);
    GetLongPathNameW(Parent, LongParent, _countof(LongParent));
    OwnDirectory = CreateOwnDirectory(LongParent, Directory);
    ok(OwnDirectory, "No directory created: %lu\n", GetLastError());
    Key = CreateOwnClass(ClassName, ClassPath);
    ok(Key != NULL, "No class key created\n");
    wsprintfW(LinkFile, L"%s\\link.lnk", Directory);
    wsprintfW(Command, L"\"%s\" /c if /i \"%%1\"==\"%s\" (exit 22) else (exit 33)", ComSpec, LinkFile);

    ok_hex(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link)), S_OK);
    ok_hex(Link ? Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File)) : E_FAIL, S_OK);
    if (File && Key && OwnDirectory)
    {
        ok_hex(Link->SetPath(ComSpec), S_OK);
        ok_hex(Link->SetArguments(L"/c exit 11"), S_OK);
        ok_hex(File->Save(LinkFile, TRUE), S_OK);
        ok_long(RegSetValueW(Key, L"shell\\open\\command", REG_SZ, Command, 0), ERROR_SUCCESS);

        CheckLinkExecution(LinkFile, "no class", 0, NULL, NULL, 11);
        CheckLinkExecution(LinkFile, "class name", SEE_MASK_CLASSNAME, ClassName, NULL, 22);
        CheckLinkExecution(LinkFile, "class key", SEE_MASK_CLASSKEY, NULL, Key, 22);

        ok_long(RegOpenKeyExW(HKEY_CLASSES_ROOT, L"lnkfile", 0, KEY_READ, &LinkKey), ERROR_SUCCESS);
        CheckNoCommand(LinkFile, "class name lnkfile", SEE_MASK_CLASSNAME, L"lnkfile", NULL);
        CheckNoCommand(LinkFile, "class key lnkfile", SEE_MASK_CLASSKEY, NULL, LinkKey);
        if (LinkKey)
            RegCloseKey(LinkKey);
        ok(DeleteFileW(LinkFile), "DeleteFileW failed: %lu\n", GetLastError());
    }
    if (Key)
    {
        RegCloseKey(Key);
        ok_long(SHDeleteKeyW(HKEY_CURRENT_USER, ClassPath), ERROR_SUCCESS);
    }
    File.Release();
    Link.Release();
    if (OwnDirectory)
        ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed: %lu\n", GetLastError());
    CoUninitialize();
}
