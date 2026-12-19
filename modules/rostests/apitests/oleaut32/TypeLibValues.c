/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default values of parameters in a saved type library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>

#ifdef _WIN64
#define TEST_SYSKIND SYS_WIN64
#else
#define TEST_SYSKIND SYS_WIN32
#endif

#define HEADER_VARFLAGS 5
#define HEADER_TYPES 8
#define HEADER_DWORDS 21
#define HEADER_HAS_HELP_DLL 0x100
#define SEGMENT_DWORDS 4
#define SEGMENT_VALUES 11
#define NO_SEGMENT 0xffffffff

typedef struct
{
    VARTYPE Type;
    ULONGLONG Data;
    ULONG Size;
    ULONG Length;
    UCHAR Bytes[24];
} VALUE_TEST;

static const VALUE_TEST Tests[] =
{
    { VT_I2, 0x1234, 2 },
    { VT_I4, 0x1234567, 4 },
    { VT_I4, 0x12345678, 4, 8, { 0x03, 0, 0x78, 0x56, 0x34, 0x12, 0x57, 0x57 } },
    { VT_I4, 0xffffffff, 4, 8, { 0x03, 0, 0xff, 0xff, 0xff, 0xff, 0x57, 0x57 } },
    { VT_R4, 0x3fc00000, 4, 8, { 0x04, 0, 0, 0, 0xc0, 0x3f, 0x57, 0x57 } },
    { VT_R4, 0, 4 },
    { VT_R8, 0x3ff8000000000001, 8, 12, { 0x05, 0, 1, 0, 0, 0, 0, 0, 0xf8, 0x3f, 0x57, 0x57 } },
    { VT_R8, 0, 8, 12, { 0x05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x57, 0x57 } },
    { VT_CY, 0x123456789a, 8, 12, { 0x06, 0, 0x9a, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0x57, 0x57 } },
    { VT_DATE, 0x40e0000000000000, 8, 12, { 0x07, 0, 0, 0, 0, 0, 0, 0, 0xe0, 0x40, 0x57, 0x57 } },
    { VT_DISPATCH, 0, sizeof(PVOID) },
    { VT_ERROR, 0x80020004, 4, 8, { 0x0a, 0, 0x04, 0, 0x02, 0x80, 0x57, 0x57 } },
    { VT_ERROR, 5, 4 },
    { VT_BOOL, 0xffff, 2 },
    { VT_BOOL, 0, 2 },
    { VT_UNKNOWN, 0, sizeof(PVOID) },
    { VT_DECIMAL, 0x123456789a, 8, 16, { 0x0e, 0, 2, 0, 0x44, 0x33, 0x22, 0x11, 0x9a, 0x78, 0x56, 0x34, 0x12, 0, 0, 0 } },
    { VT_I1, 0x81, 1 },
    { VT_UI1, 0x81, 1 },
    { VT_UI2, 0x8123, 2 },
    { VT_UI4, 0x81234567, 4, 8, { 0x13, 0, 0x67, 0x45, 0x23, 0x81, 0x57, 0x57 } },
    { VT_I8, 0x123456789a, 8, 12, { 0x14, 0, 0x9a, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0x57, 0x57 } },
    { VT_I8, 5, 8, 12, { 0x14, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0x57, 0x57 } },
    { VT_UI8, 0x8000000000000001, 8, 12, { 0x15, 0, 1, 0, 0, 0, 0, 0, 0, 0x80, 0x57, 0x57 } },
};

static const VARTYPE BadTypes[] = { VT_EMPTY, VT_NULL };

static void
MakeValue(const VALUE_TEST *Test, VARIANT *Value)
{
    ZeroMemory(Value, sizeof(*Value));
    if (Test->Type == VT_DECIMAL)
    {
        V_DECIMAL(Value).scale = 2;
        V_DECIMAL(Value).Hi32 = 0x11223344;
        V_DECIMAL(Value).Lo64 = Test->Data;
    }
    else
    {
        CopyMemory(&V_I8(Value), &Test->Data, sizeof(Test->Data));
    }
    V_VT(Value) = Test->Type;
}

static void
CheckBytes(const VALUE_TEST *Test, PCWSTR Path)
{
    static UCHAR File[0x4000];
    CHAR Text[3 * 64 + 1] = "";
    ULONG Index, Offset, Length, Count;
    const ULONG *Header = (const ULONG *)File, *Segment;
    HANDLE Handle;
    DWORD Read = 0;
    BOOL Success;

    Handle = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "cannot open the library: %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    Success = ReadFile(Handle, File, sizeof(File), &Read, NULL);
    ok(Success, "cannot read the library: %lu\n", GetLastError());
    CloseHandle(Handle);
    if (!Success)
        return;
    Count = Read / sizeof(ULONG);
    ok(Count >= HEADER_DWORDS, "the library has %lu bytes\n", Read);
    if (Count < HEADER_DWORDS)
        return;
    Index = HEADER_DWORDS + ((Header[HEADER_VARFLAGS] & HEADER_HAS_HELP_DLL) ? 1 : 0);
    Success = Index <= Count && Header[HEADER_TYPES] <= Count - Index &&
              Count - Index - Header[HEADER_TYPES] >= (SEGMENT_VALUES + 1) * SEGMENT_DWORDS;
    ok(Success, "%lu types, the library has %lu bytes\n", Header[HEADER_TYPES], Read);
    if (!Success)
        return;
    Segment = &Header[Index + Header[HEADER_TYPES] + SEGMENT_VALUES * SEGMENT_DWORDS];
    Offset = Segment[0];
    if (Offset == NO_SEGMENT)
    {
        ok(Test->Length == 0, "type %u: no values, expected %lu bytes\n", Test->Type, Test->Length);
        return;
    }
    Length = Segment[1];
    Success = Offset <= Read && Length <= Read - Offset;
    ok(Success, "values at 0x%lx, length 0x%lx, the library has 0x%lx bytes\n", Offset, Length, Read);
    if (!Success)
        return;
    for (Index = 0; Index < min(Length, 64); Index++)
        sprintf(Text + 3 * Index, "%02x ", File[Offset + Index]);
    ok(Length == Test->Length && !memcmp(&File[Offset], Test->Bytes, Length), "type %u: %lu bytes: %s\n", Test->Type, Length, Text);
}

static void
CheckLoaded(const VALUE_TEST *Test, PCWSTR Path)
{
    ITypeLib *Library = NULL;
    ITypeInfo *Info = NULL;
    FUNCDESC *Function = NULL;
    VARIANT Expected, *Value;
    HRESULT hr;

    hr = LoadTypeLibEx(Path, REGKIND_NONE, &Library);
    ok(hr == S_OK, "type %u: LoadTypeLibEx returned 0x%lx\n", Test->Type, hr);
    if (hr != S_OK)
        return;
    hr = ITypeLib_GetTypeInfo(Library, 0, &Info);
    ok(hr == S_OK, "type %u: GetTypeInfo returned 0x%lx\n", Test->Type, hr);
    if (hr == S_OK)
    {
        hr = ITypeInfo_GetFuncDesc(Info, 0, &Function);
        ok(hr == S_OK, "type %u: GetFuncDesc returned 0x%lx\n", Test->Type, hr);
    }
    if (hr == S_OK)
    {
        PARAMDESC *Parameter = &Function->lprgelemdescParam[0].paramdesc;

        ok(Parameter->wParamFlags == (PARAMFLAG_FIN | PARAMFLAG_FOPT | PARAMFLAG_FHASDEFAULT), "type %u: flags 0x%x\n", Test->Type,
           Parameter->wParamFlags);
        if (Parameter->wParamFlags & PARAMFLAG_FHASDEFAULT)
        {
            MakeValue(Test, &Expected);
            Value = &Parameter->pparamdescex->varDefaultValue;
            ok(V_VT(Value) == Test->Type, "type %u: loaded type %u\n", Test->Type, V_VT(Value));
            if (Test->Type == VT_DECIMAL)
                ok(!memcmp(&V_DECIMAL(Value).scale, &V_DECIMAL(&Expected).scale, sizeof(DECIMAL) - sizeof(USHORT)),
                   "decimal %u %u 0x%lx 0x%I64x\n", V_DECIMAL(Value).scale, V_DECIMAL(Value).sign, V_DECIMAL(Value).Hi32,
                   V_DECIMAL(Value).Lo64);
            else
                ok(!memcmp(&V_I8(Value), &V_I8(&Expected), Test->Size), "type %u: 0x%I64x, expected 0x%I64x\n", Test->Type, V_I8(Value), V_I8(&Expected));
        }
        ITypeInfo_ReleaseFuncDesc(Info, Function);
    }
    if (Info)
        ITypeInfo_Release(Info);
    ITypeLib_Release(Library);
}

static void
CheckValue(const VALUE_TEST *Test, HRESULT AddStatus, PCWSTR Path)
{
    ICreateTypeLib2 *Library = NULL;
    ICreateTypeInfo *Create = NULL;
    PARAMDESCEX Default;
    ELEMDESC Parameter;
    FUNCDESC Function;
    HRESULT hr;

    hr = CreateTypeLib2(TEST_SYSKIND, Path, &Library);
    ok(hr == S_OK, "CreateTypeLib2 returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    hr = ICreateTypeLib2_CreateTypeInfo(Library, (LPOLESTR)L"ITest", TKIND_INTERFACE, &Create);
    ok(hr == S_OK, "CreateTypeInfo returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        ZeroMemory(&Function, sizeof(Function));
        ZeroMemory(&Parameter, sizeof(Parameter));
        Default.cBytes = sizeof(Default);
        MakeValue(Test, &Default.varDefaultValue);
        Parameter.tdesc.vt = VT_VARIANT;
        Parameter.paramdesc.wParamFlags = PARAMFLAG_FIN | PARAMFLAG_FOPT | PARAMFLAG_FHASDEFAULT;
        Parameter.paramdesc.pparamdescex = &Default;
        Function.memid = 0x60010000;
        Function.funckind = FUNC_PUREVIRTUAL;
        Function.invkind = INVOKE_FUNC;
        Function.callconv = CC_STDCALL;
        Function.elemdescFunc.tdesc.vt = VT_HRESULT;
        Function.cParams = 1;
        Function.lprgelemdescParam = &Parameter;
        hr = ICreateTypeInfo_AddFuncDesc(Create, 0, &Function);
        ok(hr == AddStatus, "type %u: AddFuncDesc returned 0x%lx\n", Test->Type, hr);
        ICreateTypeInfo_Release(Create);
    }
    if (hr == S_OK)
    {
        hr = ICreateTypeLib2_SaveAllChanges(Library);
        ok(hr == S_OK, "type %u: SaveAllChanges returned 0x%lx\n", Test->Type, hr);
    }
    ICreateTypeLib2_Release(Library);
    if (hr == S_OK)
    {
        CheckBytes(Test, Path);
        CheckLoaded(Test, Path);
    }
}

START_TEST(TypeLibValues)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    ULONG Index, Length;

    Length = GetTempPathW(RTL_NUMBER_OF(Folder), Folder);
    ok(Length != 0 && Length < RTL_NUMBER_OF(Folder), "no folder for the library: %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= RTL_NUMBER_OF(Folder))
        return;
    Length = GetTempFileNameW(Folder, L"tlv", 0, Path);
    ok(Length != 0, "no name for the library: %lu\n", GetLastError());
    if (Length == 0)
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
        CheckValue(&Tests[Index], S_OK, Path);
    for (Index = 0; Index < RTL_NUMBER_OF(BadTypes); Index++)
    {
        VALUE_TEST Test = { BadTypes[Index] };

        CheckValue(&Test, DISP_E_BADVARTYPE, Path);
    }
    ok(DeleteFileW(Path), "the library stays: %lu\n", GetLastError());
}
