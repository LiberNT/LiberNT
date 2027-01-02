/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test long names of file types, classes and verbs, and how a field is copied out of a text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>

EXTERN_C INT WINAPI Shell_GetCachedImageIndexW(PCWSTR File, INT Index, UINT Flags);

#define CLASSES L"Software\\Classes\\"

typedef DWORD (WINAPI *PARSE_FIELD)(PCWSTR Text, INT Field, PWSTR Buffer, INT Size);

static PWSTR Repeat(PWSTR Buffer, PCWSTR Start, WCHAR Filler, UINT Length)
{
    UINT Index = (UINT)wcslen(Start);

    wcscpy(Buffer, Start);
    while (Index < Length)
        Buffer[Index++] = Filler;
    Buffer[Index] = UNICODE_NULL;
    return Buffer;
}

static void SetClass(PCWSTR Name, PCWSTR SubKey, PCWSTR Value)
{
    WCHAR Key[600];

    StringCchPrintfW(Key, _countof(Key), CLASSES L"%s%s", Name, SubKey);
    ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, NULL, Value[0] == L'%' ? REG_EXPAND_SZ : REG_SZ, Value,
                            (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
}

static void DropClass(PCWSTR Name)
{
    WCHAR Key[600];

    StringCchPrintfW(Key, _countof(Key), CLASSES L"%s", Name);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
}

static void TestParseField(void)
{
    static const struct
    {
        PCWSTR Text;
        INT Field, Size;
        PCWSTR Expected;
    } Tests[] =
    {
        { L"ab,cd", 1, 8, L"ab" },
        { L"ab,cd", 2, 8, L"cd" },
        { L"x.dll,-1234", 2, 6, L"-1234" },
        { L"x.dll,-1234", 2, 5, L"-123" },
        { L"abcdef", 1, 4, L"abc" },
        { L"abcdef", 1, 1, L"" },
    };
    PARSE_FIELD ParseField = (PARSE_FIELD)GetProcAddress(GetModuleHandleW(L"shell32.dll"), (PCSTR)58);
    WCHAR Buffer[16];

    if (!ParseField)
    {
        skip("no ParseField\n");
        return;
    }
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        for (UINT j = 0; j < _countof(Buffer); j++)
            Buffer[j] = 0x2e2e;
        ok_int(ParseField(Tests[i].Text, Tests[i].Field, Buffer, Tests[i].Size) != 0, TRUE);
        ok(!wcsncmp(Buffer, Tests[i].Expected, wcslen(Tests[i].Expected) + 1), "%u: wrong field\n", i);
        ok(Buffer[Tests[i].Size] == 0x2e2e, "%u: wrote behind the buffer\n", i);
    }
}

static void TestIcon(PCWSTR Type, PCWSTR Class, PCWSTR Icon, int Index)
{
    WCHAR File[MAX_PATH];
    SHFILEINFOW Info = {};

    SetClass(Type, L"", Class);
    SetClass(Class, L"\\DefaultIcon", Icon);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    StringCchPrintfW(File, _countof(File), L"a%s", Type);
    ok(SHGetFileInfoW(File, FILE_ATTRIBUTE_NORMAL, &Info, sizeof(Info), SHGFI_USEFILEATTRIBUTES | SHGFI_ICONLOCATION) != 0,
       "%u, %u: no icon\n", (UINT)wcslen(Type), (UINT)wcslen(Class));

    /* The answer is the file or a place in the system image list */
    if (Info.szDisplayName[0])
    {
        ok(!_wcsicmp(PathFindFileNameW(Info.szDisplayName), L"user32.dll"), "%u, %u: %S\n", (UINT)wcslen(Type),
           (UINT)wcslen(Class), Info.szDisplayName);
    }
    else
    {
        ExpandEnvironmentStringsW(Icon, File, _countof(File));
        PathParseIconLocationW(File);
        Index = Shell_GetCachedImageIndexW(File, Index, 0);
    }
    ok(Info.iIcon == Index, "%u, %u: index %d and not %d\n", (UINT)wcslen(Type), (UINT)wcslen(Class), Info.iIcon, Index);
    DropClass(Type);
    DropClass(Class);
}

static void TestIcons(void)
{
    WCHAR Name[256];

    TestIcon(L".lnticon1", L"lnticon", L"%SystemRoot%\\System32\\user32.dll,-103", -103);
    TestIcon(L".lnticon2", L"lnticon", L"C:\\Windows\\System32\\user32.dll,-1234", -1234);
    TestIcon(L".lnticon3", L"lnticon", L"C:\\Windows\\System32\\user32.dll,-31234", -31234);
    TestIcon(L".lnticon4", Repeat(Name, L"lnticon", 'c', 130), L"C:\\Windows\\System32\\user32.dll,-104", -104);
    TestIcon(L".lnticon5", Repeat(Name, L"lnticon", 'c', 250), L"C:\\Windows\\System32\\user32.dll,-104", -104);

    SetClass(L".lnticoneeeeeeeeeee", L"", L"lntother");
    SetClass(L"lntother", L"\\DefaultIcon", L"C:\\Windows\\System32\\imageres.dll,-2");
    TestIcon(Repeat(Name, L".lnticon", 'e', 40), L"lnticon", L"C:\\Windows\\System32\\user32.dll,-105", -105);
    DropClass(L".lnticoneeeeeeeeeee");
    DropClass(L"lntother");
}

static BOOL Execute(PCWSTR Verb, HKEY Class, DWORD *Exit)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    BOOL Done;

    Info.fMask = SEE_MASK_CLASSKEY | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    Info.lpVerb = Verb;
    Info.lpFile = L"C:\\";
    Info.hkeyClass = Class;
    Done = ShellExecuteExW(&Info);
    if (Info.hProcess)
    {
        WaitForSingleObject(Info.hProcess, 10000);
        GetExitCodeProcess(Info.hProcess, Exit);
        CloseHandle(Info.hProcess);
    }
    return Done;
}

static void TestVerbs(void)
{
    static const UINT Lengths[] = { 4, 200, 245, 246, 250 };
    WCHAR Verb[1001], SubKey[300];
    DWORD Exit;
    HKEY Class;

    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        StringCchPrintfW(SubKey, _countof(SubKey), L"\\shell\\%s\\command", Repeat(Verb, L"v", 'v', Lengths[i]));
        SetClass(L"lntverb", SubKey, L"cmd.exe /c exit 7");
        ok_long(RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASSES L"lntverb", 0, KEY_READ, &Class), ERROR_SUCCESS);
        Exit = 0;
        ok(Execute(Verb, Class, &Exit), "verb of %u: error %lu\n", Lengths[i], GetLastError());
        ok(Exit == 7, "verb of %u: exit code %lu\n", Lengths[i], Exit);
        SetLastError(ERROR_SUCCESS);
        ok(!Execute(Repeat(Verb, L"w", 'w', Lengths[i]), Class, &Exit), "verb of %u: was run\n", Lengths[i]);
        ok_long(GetLastError(), ERROR_NO_ASSOCIATION);
        SetLastError(ERROR_SUCCESS);
        ok(!Execute(Repeat(Verb, L"v", 'v', 1000), Class, &Exit), "verb of 1000 was run\n");
        ok_long(GetLastError(), ERROR_NO_ASSOCIATION);
        RegCloseKey(Class);
        DropClass(L"lntverb");
    }
}

START_TEST(ClassRegistryLimits)
{
    ok_hr(CoInitialize(NULL), S_OK);
    TestParseField();
    TestIcons();
    TestVerbs();
    CoUninitialize();
}
