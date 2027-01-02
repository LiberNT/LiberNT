/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that the installed fonts are listed in the registry and offered by DirectWrite
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite.h>

#define MAX_FONTS 512

static WCHAR Files[MAX_FONTS][MAX_PATH];
static WCHAR Names[MAX_FONTS][128];
static ULONG Listed;

static void ReadList(void)
{
    WCHAR Name[256], Data[MAX_PATH];
    DWORD NameLength, Size, Type;
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    while (Listed < MAX_FONTS)
    {
        NameLength = ARRAYSIZE(Name);
        Size = sizeof(Data) - sizeof(WCHAR);
        ZeroMemory(Data, sizeof(Data));
        Error = RegEnumValueW(Key, Listed, Name, &NameLength, NULL, &Type, (BYTE *)Data, &Size);
        if (Error == ERROR_NO_MORE_ITEMS)
            break;
        ok(Error == ERROR_SUCCESS && Type == REG_SZ, "value %lu: error %ld, type %lu\n", Listed, Error, Type);
        lstrcpynW(Files[Listed], Data, MAX_PATH);
        lstrcpynW(Names[Listed], Name, ARRAYSIZE(Names[0]));
        Listed++;
    }
    RegCloseKey(Key);
}

static const WCHAR *FindFile(const WCHAR *File)
{
    ULONG i;

    for (i = 0; i < Listed; i++)
    {
        if (!lstrcmpiW(Files[i], File))
            return Names[i];
    }
    return NULL;
}

static void TestFolder(const WCHAR *Pattern)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Found;
    HANDLE Find;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, Pattern);
    Find = FindFirstFileW(Path, &Found);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        const WCHAR *Name;

        /* Windows does not list the font of its window controls */
        if (!lstrcmpiW(Found.cFileName, L"marlett.ttf"))
            continue;
        Name = FindFile(Found.cFileName);
        ok(Name != NULL, "%ls is not listed\n", Found.cFileName);
        if (Name)
        {
            const WCHAR *Suffix = wcsrchr(Name, L'(');

            ok(Suffix && (!lstrcmpW(Suffix, L"(TrueType)") || !lstrcmpW(Suffix, L"(OpenType)")), "%ls is listed as %ls\n",
               Found.cFileName, Name);
        }
    } while (FindNextFileW(Find, &Found));
    FindClose(Find);
}

static void TestCollection(void)
{
    static const WCHAR *const Families[] = { L"Tahoma", L"Arial", L"Courier New" };
    IDWriteFontCollection *Collection;
    IDWriteFactory *Factory;
    UINT32 Index;
    BOOL Exists;
    HRESULT hr;
    ULONG i;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory_GetSystemFontCollection(Factory, &Collection, FALSE);
    ok(hr == S_OK, "GetSystemFontCollection %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontCollection_GetFontFamilyCount(Collection) > 0, "the system has no font families\n");
        for (i = 0; i < ARRAYSIZE(Families); i++)
        {
            Exists = FALSE;
            hr = IDWriteFontCollection_FindFamilyName(Collection, Families[i], &Index, &Exists);
            ok(hr == S_OK && Exists, "%ls: %08lx, exists %d\n", Families[i], hr, Exists);
        }
        IDWriteFontCollection_Release(Collection);
    }
    IDWriteFactory_Release(Factory);
}

START_TEST(SystemFontList)
{
    ReadList();
    ok(Listed > 0, "no fonts are listed\n");
    TestFolder(L"\\Fonts\\*.ttf");
    TestFolder(L"\\Fonts\\*.otf");
    TestFolder(L"\\Fonts\\*.ttc");
    TestCollection();
}
