/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the gdi32 exports that have no documentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPORT(n) ((void *)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), n))

static void TestHandles(void)
{
    HGDIOBJ (WINAPI *FixUp)(HGDIOBJ) = EXPORT("GdiFixUpHandle");
    BOOL (WINAPI *Validate)(HGDIOBJ) = EXPORT("GdiValidateHandle");
    BOOL (WINAPI *IsScreen)(HDC) = EXPORT("GdiIsScreenDC");
    HFONT (WINAPI *GetFont)(HDC) = EXPORT("GetHFONT");
    HPEN Pen = CreatePen(PS_SOLID, 1, RGB(1, 2, 3));
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);

    ok(FixUp && Validate && IsScreen && GetFont, "an export is missing\n");
    if (FixUp && Validate && IsScreen && GetFont)
    {
        SetLastError(0xbeef);
        ok(FixUp((HGDIOBJ)(ULONG_PTR)LOWORD(Pen)) == Pen, "the full handle was not found\n");
        ok(FixUp(Pen) == NULL, "a full handle was accepted\n");
        ok(FixUp((HGDIOBJ)0xfffe) == (HGDIOBJ)0xfffe, "an unused index changed\n");
        ok_int(Validate(Pen), TRUE);
        ok_int(Validate((HGDIOBJ)(ULONG_PTR)LOWORD(Pen)), FALSE);
        ok_int(Validate((HGDIOBJ)0x12345678), FALSE);
        ok_int(IsScreen(Screen), TRUE);
        ok_int(IsScreen(Memory), FALSE);
        ok_int(IsScreen((HDC)Pen), FALSE);
        ok(GetFont(Memory) == GetCurrentObject(Memory, OBJ_FONT), "another font\n");
        ok(GetFont((HDC)Pen) == NULL, "a pen has a font\n");
        ok(GetLastError() == 0xbeef, "error %lu\n", GetLastError());
    }
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    DeleteObject(Pen);
}

static void TestBitmapSize(void)
{
    static const struct
    {
        BITMAPINFOHEADER Header;
        DWORD Size;
    } Tests[] =
    {
        { { sizeof(BITMAPINFOHEADER), 10, 10, 1, 24, BI_RGB }, 0x140 },
        { { sizeof(BITMAPINFOHEADER), 10, -10, 1, 24, BI_RGB }, 0x140 },
        { { sizeof(BITMAPINFOHEADER), 10, 10, 1, 1, BI_RGB }, 0x28 },
        { { sizeof(BITMAPINFOHEADER), 10, 10, 1, 8, BI_RLE8, 55 }, 55 },
        { { sizeof(BITMAPINFOHEADER), 10, 10, 1, 32, BI_BITFIELDS }, 0x190 },
        { { sizeof(BITMAPINFOHEADER), 10, 10, 1, 24, BI_RGB, 7 }, 0x140 },
        { { sizeof(BITMAPINFOHEADER), 10, 10, 0, 24, BI_RGB }, 0 },
    };
    static const BITMAPCOREHEADER Core = { sizeof(BITMAPCOREHEADER), 10, 10, 1, 24 };
    DWORD (WINAPI *BitsSize)(const void *) = EXPORT("GdiGetBitmapBitsSize");
    UINT i;

    ok(BitsSize != NULL, "GdiGetBitmapBitsSize is missing\n");
    if (!BitsSize)
        return;
    for (i = 0; i < _countof(Tests); i++)
        ok(BitsSize(&Tests[i].Header) == Tests[i].Size, "%u: size %lu, expected %lu\n", i, BitsSize(&Tests[i].Header),
           Tests[i].Size);
    ok_long(BitsSize(&Core), 0x140);
}

static void TestDcState(void)
{
    DWORD (WINAPI *LayoutWidth)(HDC, LONG, DWORD) = EXPORT("SetLayoutWidth");
    BOOL (WINAPI *WidthsFloat)(HDC, UINT, UINT, WORD *, ABCFLOAT *) = EXPORT("GetCharABCWidthsFloatI");
    void (WINAPI *SetError)(DWORD) = EXPORT("GdiSetLastError");
    BOOL (WINAPI *Release)(HDC) = EXPORT("GdiReleaseDC");
    HDC Dc = CreateCompatibleDC(NULL);
    WORD Glyphs[] = { 36, 37 };
    ABCFLOAT Floats[2];
    ABC Integers[2];
    UINT i;

    ok(LayoutWidth && WidthsFloat && SetError && Release, "an export is missing\n");
    if (LayoutWidth && WidthsFloat && SetError && Release)
    {
        ok_long(LayoutWidth(Dc, 100, LAYOUT_RTL), 0);
        ok_long(GetLayout(Dc), LAYOUT_RTL);
        ok_long(LayoutWidth(Dc, 100, 0), LAYOUT_RTL);

        SelectObject(Dc, GetStockObject(DEFAULT_GUI_FONT));
        if (GetCharABCWidthsI(Dc, 0, 2, Glyphs, Integers))
        {
            ok(WidthsFloat(Dc, 0, 2, Glyphs, Floats), "GetCharABCWidthsFloatI failed\n");
            for (i = 0; i < 2; i++)
                ok(Floats[i].abcfA == Integers[i].abcA && Floats[i].abcfB == Integers[i].abcB &&
                   Floats[i].abcfC == Integers[i].abcC, "%u: %f %f %f\n", i, Floats[i].abcfA, Floats[i].abcfB,
                   Floats[i].abcfC);
        }
        else
            skip("the font has no outlines\n");
        ok_int(WidthsFloat(Dc, 0, 2, Glyphs, NULL), FALSE);
        SetError(77);
        ok_long(GetLastError(), 77);
        ok_int(Release(Dc), TRUE);
    }
    DeleteDC(Dc);
}

static void TestEngineHelpers(void)
{
    HANDLE (WINAPI *LoadEngineModule)(const WCHAR *) = EXPORT("EngLoadModule");
    void *(WINAPI *Find)(HANDLE, INT, INT, ULONG *) = EXPORT("EngFindResource");
    BOOL (WINAPI *Free)(HANDLE) = EXPORT("EngFreeModule");
    INT (WINAPI *ToWide)(UINT, WCHAR *, INT, const char *, INT) = EXPORT("EngMultiByteToWideChar");
    INT (WINAPI *ToMulti)(UINT, const WCHAR *, INT, char *, INT) = EXPORT("EngWideCharToMultiByte");
    void (WINAPI *CodePage)(USHORT *, USHORT *) = EXPORT("EngGetCurrentCodePage");
    void (WINAPI *LocalTime)(USHORT *) = EXPORT("EngQueryLocalTime");
    USHORT Oem = 0, Ansi = 0, Time[9];
    SYSTEMTIME Before, After;
    WCHAR Path[MAX_PATH], Wide[4] = { 0 };
    char Multi[4] = "";
    HANDLE Module;
    ULONG Size;

    ok(LoadEngineModule && Find && Free && ToWide && ToMulti && CodePage && LocalTime, "an export is missing\n");
    if (!LoadEngineModule || !Find || !Free || !ToWide || !ToMulti || !CodePage || !LocalTime)
        return;

    GetSystemDirectoryW(Path, _countof(Path));
    wcscat(Path, L"\\user32.dll");
    Module = LoadEngineModule(Path);
    ok(Module != NULL, "EngLoadModule failed with %lu\n", GetLastError());
    Size = 0;
    ok(Find(Module, 1, (INT)(ULONG_PTR)RT_VERSION, &Size) != NULL, "the version was not found\n");
    ok(Size != 0, "the version is empty\n");
    Size = 1;
    ok(Find(Module, 0x7777, (INT)(ULONG_PTR)RT_VERSION, &Size) == NULL, "a missing resource was found\n");
    ok_long(Size, 0);
    ok(Free(Module), "EngFreeModule failed\n");
    SetLastError(0xbeef);
    ok(LoadEngineModule(L"C:\\missing\\missing.dll") == NULL, "a missing module was loaded\n");
    ok(GetLastError() == ERROR_MOD_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ||
       GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());

    ok_int(ToWide(1252, Wide, sizeof(Wide), "abc", 3), 3);
    ok(!wcscmp(Wide, L"abc"), "output %ls\n", Wide);
    ok_int(ToMulti(1252, L"abc", 3 * sizeof(WCHAR), Multi, sizeof(Multi)), 3);
    ok(!strcmp(Multi, "abc"), "output %s\n", Multi);
    CodePage(&Oem, &Ansi);
    ok_int(Oem, GetOEMCP());
    ok_int(Ansi, GetACP());

    memset(Time, 0xcc, sizeof(Time));
    GetLocalTime(&Before);
    LocalTime(Time);
    GetLocalTime(&After);
    if (Before.wMinute == After.wMinute)
        ok(Time[0] == Before.wYear && Time[1] == Before.wMonth && Time[2] == Before.wDay && Time[3] == Before.wHour &&
           Time[4] == Before.wMinute && Time[7] == Before.wDayOfWeek, "time %u-%u-%u %u:%u weekday %u\n", Time[0],
           Time[1], Time[2], Time[3], Time[4], Time[7]);
    ok(Time[8] == 0xcccc, "more than 16 bytes were written\n");
}

static void TestData(void)
{
    DWORD *ProcessId = EXPORT("gW32PID"), *EditSize = EXPORT("LpkpEditControlSize");
    void **Table = EXPORT("pGdiSharedHandleTable"), **Memory = EXPORT("pGdiSharedMemory");

    ok(ProcessId && EditSize && Table && Memory, "an export is missing\n");
    if (!ProcessId || !EditSize || !Table || !Memory)
        return;
    ok_long(*ProcessId, GetCurrentProcessId());
    ok_long(*EditSize, 14);
    ok(*Table != NULL, "there is no handle table\n");
    ok(*Table == *Memory, "table %p, memory %p\n", *Table, *Memory);
}

static void TestKernelThunks(void)
{
    static const PCSTR Names[] = { "D3DKMTDDisplayEnum2", "D3DKMTNetDispStartMiracastDisplayDeviceEx", "D3DKMTQueryFeatureInterface" };
    static const PCSTR Absent[] = { "D3DKMTCancelPresents", "D3DKMTGetProcessList", "D3DKMTPinResources", "D3DKMTSetProperties" };
    HMODULE Full = LoadLibraryW(L"gdi32full.dll");
    UINT Index;

    ok(Full != NULL, "gdi32full.dll is not loaded\n");
    for (Index = 0; Full && Index < _countof(Absent); Index++)
        ok(GetProcAddress(Full, Absent[Index]) == NULL, "gdi32full.dll exports %s\n", Absent[Index]);
    for (Index = 0; Index < _countof(Names); Index++)
    {
        LONG (WINAPI *Thunk)(void *) = EXPORT(Names[Index]);
        LONG Status;

        if (!Thunk)
        {
            skip("%s has no host\n", Names[Index]);
            continue;
        }
        Status = Thunk(NULL);
        ok(Status < 0, "%s returned 0x%lx\n", Names[Index], Status);
    }
}

static DECLSPEC_NOINLINE ULONG_PTR StackDepth(void)
{
    volatile CHAR Local = 0;

    return (ULONG_PTR)&Local + Local;
}

/* A callee that takes off fewer arguments than the SDK library names moves the stack of a 32-bit caller */
static void TestArgumentSizes(void)
{
    LONG (WINAPI *Start)(void *, void *) = EXPORT("D3DKMTNetDispStartMiracastDisplayDevice");
    LONG (WINAPI *Start2)(void *, void *, void *) = EXPORT("D3DKMTNetDispStartMiracastDisplayDevice2");
    static BYTE Empty[3][4096];
    ULONG_PTR Before, After;

    ok(Start && Start2, "an export is missing\n");
    if (!Start || !Start2)
        return;
    Before = StackDepth();
    Start(Empty[0], Empty[1]);
    After = StackDepth();
    ok(Before == After, "the stack moved by %ld bytes\n", (LONG)(Before - After));
    Before = StackDepth();
    Start2(Empty[0], Empty[1], Empty[2]);
    After = StackDepth();
    ok(Before == After, "the stack moved by %ld bytes\n", (LONG)(Before - After));
}

START_TEST(PrivateGdiExports)
{
    TestKernelThunks();
    TestArgumentSizes();
    TestHandles();
    TestBitmapSize();
    TestDcState();
    TestEngineHelpers();
    TestData();
}
