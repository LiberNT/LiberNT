/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Values of the layers of a program in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <pseh/pseh2.h>
#include <wine/test.h>

#define LAYERS_KEY      L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers"
#define PROGRAM         L"C:\\LiberNT layer test\\missing.exe"
#define FROM_USER       1
#define FROM_MACHINE    2
#define FILL            0xcccc

typedef BOOL (WINAPI *GET_LAYERS)(LPCWSTR, LPWSTR, LPDWORD, DWORD);
typedef BOOL (WINAPI *SET_LAYERS)(LPCWSTR, LPCWSTR, BOOL);
typedef BOOL (WINAPI *SET_LAYER_STATE)(LPCWSTR, LPCWSTR, DWORD, BOOL, BOOL);

static GET_LAYERS GetLayers;
static SET_LAYERS SetLayers;
static SET_LAYER_STATE SetLayerState;

static BOOL Store(HKEY Root, DWORD Type, const VOID *Data, DWORD Size)
{
    HKEY Key;
    LSTATUS Status = RegCreateKeyExW(Root, LAYERS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);

    if (Status == ERROR_SUCCESS)
    {
        Status = Data ? RegSetValueExW(Key, PROGRAM, 0, Type, Data, Size) : RegDeleteValueW(Key, PROGRAM);
        RegCloseKey(Key);
    }
    return Status == ERROR_SUCCESS || Status == ERROR_FILE_NOT_FOUND;
}

static BOOL StoreText(HKEY Root, PCWSTR Text) { return Store(Root, REG_SZ, Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR)); }
static BOOL Remove(HKEY Root) { return Store(Root, 0, NULL, 0); }

static BOOL Holds(PCWSTR Expected)
{
    WCHAR Text[512] = L"";
    DWORD Size = sizeof(Text);
    LSTATUS Status = RegGetValueW(HKEY_CURRENT_USER, LAYERS_KEY, PROGRAM, RRF_RT_REG_SZ, NULL, Text, &Size);

    return Expected ? Status == ERROR_SUCCESS && !wcscmp(Text, Expected) : Status == ERROR_FILE_NOT_FOUND;
}

static VOID CheckGet(ULONG Line, DWORD Flags, DWORD Room, BOOL Expected, DWORD ExpectedSize, PCWSTR ExpectedText)
{
    WCHAR Buffer[600];
    DWORD Size = Room;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;
    BOOL Result = FALSE;

    for (Index = 0; Index < _countof(Buffer); ++Index)
        Buffer[Index] = FILL;
    Result = GetLayers(PROGRAM, Buffer, &Size, Flags);
    ok_(__FILE__, Line)(Result == Expected && Size == ExpectedSize, "Room %lu: result %d, size %lu\n", Room, Result, Size);
    if (Expected)
        ok_(__FILE__, Line)(!wcscmp(Buffer, ExpectedText), "Text %S\n", Buffer);
    for (Index = Room / sizeof(WCHAR); Index < _countof(Buffer) && Buffer[Index] == FILL; ++Index)
        ;
    ok_(__FILE__, Line)(Index == _countof(Buffer), "Room %lu: written at %lu\n", Room, Index);

    Size = 0;
    _SEH2_TRY
    {
        Result = GetLayers(PROGRAM, NULL, &Size, Flags);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS && Result == (ExpectedSize != 0) && Size == ExpectedSize,
                        "No buffer: status 0x%lx, result %d, size %lu\n", Status, Result, Size);
}

#define CHECK_GET(Flags, Room, Expected, ExpectedSize, ExpectedText) \
    CheckGet(__LINE__, Flags, Room, Expected, ExpectedSize, ExpectedText)

static VOID TestGet(VOID)
{
    WCHAR Long[301];
    ULONG n;

    Remove(HKEY_CURRENT_USER);
    CHECK_GET(FROM_USER, 100, FALSE, 0, NULL);
    ok(StoreText(HKEY_CURRENT_USER, L"RUNASADMIN WINXPSP3"), "Cannot store the value of the user\n");
    CHECK_GET(FROM_USER, 100, TRUE, 40, L"RUNASADMIN WINXPSP3");
    CHECK_GET(FROM_USER, 40, TRUE, 40, L"RUNASADMIN WINXPSP3");
    CHECK_GET(FROM_USER, 38, FALSE, 40, NULL);
    CHECK_GET(FROM_USER, 20, FALSE, 40, NULL);

    if (StoreText(HKEY_LOCAL_MACHINE, L"WINXPSP3 WINXPSP2"))
    {
        CHECK_GET(FROM_USER | FROM_MACHINE, 76, TRUE, 76, L"WINXPSP3 WINXPSP2 RUNASADMIN WINXPSP3");
        CHECK_GET(FROM_USER | FROM_MACHINE, 74, FALSE, 76, NULL);
        CHECK_GET(FROM_USER | FROM_MACHINE, 38, FALSE, 76, NULL);
        CHECK_GET(FROM_USER | FROM_MACHINE, 36, FALSE, 76, NULL);
        Remove(HKEY_CURRENT_USER);
        CHECK_GET(FROM_USER | FROM_MACHINE, 36, TRUE, 36, L"WINXPSP3 WINXPSP2");
        CHECK_GET(FROM_USER | FROM_MACHINE, 100, TRUE, 36, L"WINXPSP3 WINXPSP2");
        Remove(HKEY_LOCAL_MACHINE);
    }
    else
    {
        skip("The key of the machine cannot be written\n");
    }

    Store(HKEY_CURRENT_USER, REG_SZ, L"TEST", 4 * sizeof(WCHAR));
    CHECK_GET(FROM_USER, 100, TRUE, 10, L"TEST");
    CHECK_GET(FROM_USER, 8, FALSE, 10, NULL);
    Store(HKEY_CURRENT_USER, REG_MULTI_SZ, L"TEST\0", 6 * sizeof(WCHAR));
    CHECK_GET(FROM_USER, 100, FALSE, 0, NULL);
    for (n = 0; n < 300; ++n)
        Long[n] = L'A';
    Long[300] = UNICODE_NULL;
    StoreText(HKEY_CURRENT_USER, Long);
    CHECK_GET(FROM_USER, 700, TRUE, 602, Long);
    Remove(HKEY_CURRENT_USER);
}

static VOID CheckState(ULONG Line, PCWSTR Before, PCWSTR Layer, DWORD Flags, BOOL Enable, BOOL Expected, PCWSTR After)
{
    BOOL Result;

    if (Before)
        StoreText(HKEY_CURRENT_USER, Before);
    else
        Remove(HKEY_CURRENT_USER);
    Result = SetLayerState(PROGRAM, Layer, Flags, FALSE, Enable);
    ok_(__FILE__, Line)(Result == Expected, "Result %d\n", Result);
    ok_(__FILE__, Line)(Holds(After), "Wrong value\n");
}

#define CHECK_STATE(Before, Layer, Flags, Enable, Expected, After) \
    CheckState(__LINE__, Before, Layer, Flags, Enable, Expected, After)

static VOID TestState(VOID)
{
    WCHAR Old[300], New[310];
    ULONG Length, i;

    CHECK_STATE(NULL, L"TEST<", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST>", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST\tTEST2", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"$TEST", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"~TEST", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST", 0x3f, TRUE, TRUE, L"!#$~^@ TEST");
    CHECK_STATE(L"@$ TEST", L"TEST2", 0x20, FALSE, TRUE, L"$ TEST");
    CHECK_STATE(L"!# TEST", L"TEST", 0, FALSE, TRUE, NULL);
    CHECK_STATE(L"# ONE<a b> TWO<c>", L"NEW", 0, TRUE, TRUE, L"# NEW ONE<a b> TWO<c>");
    CHECK_STATE(L"ONE<a b> TWO<c>", L"ONE", 0, FALSE, TRUE, L"TWO<c>");
    CHECK_STATE(L"TWO ONE<a b", L"NEW", 0, TRUE, TRUE, L"NEW TWO");

    for (Length = 249; Length <= 256; ++Length)
    {
        BOOL Fits = Length <= 250;

        for (i = 0; i < Length; ++i)
            Old[i] = L'A' + i % 26;
        Old[Length] = UNICODE_NULL;
        wcscpy(New, L"TEST ");
        wcscat(New, Old);
        CheckState(__LINE__, Old, L"TEST", 0, TRUE, Fits, Fits ? New : Old);
    }
    Remove(HKEY_CURRENT_USER);
}

static VOID TestPath(VOID)
{
    WCHAR Path[600];
    ULONG Length, i;

    ok_int(SetLayers(PROGRAM, NULL, FALSE), TRUE);
    ok_int(SetLayers(PROGRAM, L"TEST", FALSE), TRUE);
    ok(Holds(L"TEST"), "A missing program has no layers\n");
    ok_int(SetLayers(PROGRAM, NULL, FALSE), TRUE);
    ok(Holds(NULL), "The layers are still there\n");

    for (Length = 258; Length <= 600 - 1; Length += (Length == 260 ? 339 : 1))
    {
        BOOL Fits = Length < MAX_PATH, Result;

        wcscpy(Path, L"C:\\");
        for (i = 3; i < Length; ++i)
            Path[i] = L'a';
        Path[Length] = UNICODE_NULL;
        Result = SetLayers(Path, L"TEST", FALSE);
        ok(Result == Fits, "Path of %lu characters: %d\n", Length, Result);
        if (Result)
            SetLayers(Path, NULL, FALSE);
    }
}

START_TEST(LayerValues)
{
    HMODULE Library = LoadLibraryW(L"apphelp.dll");

    GetLayers = (GET_LAYERS)GetProcAddress(Library, "SdbGetPermLayerKeys");
    SetLayers = (SET_LAYERS)GetProcAddress(Library, "SdbSetPermLayerKeys");
    SetLayerState = (SET_LAYER_STATE)GetProcAddress(Library, "SetPermLayerState");
    if (!GetLayers || !SetLayers || !SetLayerState)
    {
        skip("The functions are missing\n");
        return;
    }
    TestGet();
    TestState();
    TestPath();
}
