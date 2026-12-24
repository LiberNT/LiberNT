/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the data objects exported by msvcp60, which programs built with Visual C++ 6 import
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

typedef void *(__thiscall *PCTYPE_CTOR)(void *This);
typedef void *(__thiscall *PCTYPE_CTOR_TABLE)(void *This, const short *Table, int Delete, size_t Refs);
typedef void *(__thiscall *PCTYPE_CTOR_LOCINFO)(void *This, const void *Locinfo, size_t Refs);
typedef void (__thiscall *PCTYPE_DTOR)(void *This);
typedef void *(__thiscall *PLOCINFO_CTOR)(void *This, const char *Name);
typedef const short *(__cdecl *PCLASSIC_TABLE)(void);

typedef union _OBJECT
{
    ULONG_PTR Align;
    BYTE Bytes[1024];
} OBJECT;

typedef struct _DATA_EXPORT
{
    const char *Name;
    ULONG Size;
    BYTE Value[16];
} DATA_EXPORT;

static const DATA_EXPORT Constants[] =
{
    { "?intl@?$moneypunct@D$00@std@@2_NB", 1, { 1 } },
    { "?intl@?$moneypunct@D$0A@@std@@2_NB", 1, { 0 } },
    { "?intl@?$moneypunct@G$00@std@@2_NB", 1, { 1 } },
    { "?intl@?$moneypunct@G$0A@@std@@2_NB", 1, { 0 } },
    { "?nothrow@std@@3Unothrow_t@1@B", 1, { 0 } },
    { "_FRteps", 4, { 0x00, 0x00, 0x80, 0x39 } },
    { "_FXbig", 4, { 0x00, 0x00, 0x00, 0x41 } },
    { "_LRteps", 8, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x3e } },
    { "_LXbig", 8, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x40 } },
    { "_Rteps", 8, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x3e } },
    { "_Xbig", 8, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x40 } },
};

static const BYTE LogConstants[16] = { 0xca, 0xab, 0x79, 0xcf, 0xd1, 0xf7, 0xb7, 0x3e, 0xcd, 0x3b, 0x7f, 0x66, 0x9e, 0xa0, 0xf6, 0x3f };

static const char *IdNames[] =
{
    "?id@?$messages@D@std@@2V0locale@2@A",
    "?id@?$messages@G@std@@2V0locale@2@A",
    "?id@?$money_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_get@GV?$istreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@GV?$ostreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$moneypunct@D$00@std@@2V0locale@2@A",
    "?id@?$moneypunct@D$0A@@std@@2V0locale@2@A",
    "?id@?$moneypunct@G$00@std@@2V0locale@2@A",
    "?id@?$moneypunct@G$0A@@std@@2V0locale@2@A",
    "?id@?$time_get@GV?$istreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
};

static void *GetExport(HMODULE Module, const char *Name32, const char *Name64)
{
    const char *Name = sizeof(void *) == 8 ? Name64 : Name32;
    void *Address = (void *)GetProcAddress(Module, Name);

    ok(Address != NULL, "%s is not exported\n", Name);
    return Address;
}

static const short *GetObjectTable(const OBJECT *Object)
{
    return *(const short *const *)(Object->Bytes + (sizeof(void *) == 8 ? 24 : 16));
}

static void Test_ClassicTable(HMODULE Module)
{
    static const short Own[256];
    static OBJECT First, Second, Third, Fourth, Locinfo;
    PCTYPE_CTOR Ctor = GetExport(Module, "??_F?$ctype@D@std@@QAEXXZ", "??_F?$ctype@D@std@@QEAAXXZ");
    PCTYPE_CTOR_TABLE CtorTable = GetExport(Module, "??0?$ctype@D@std@@QAE@PBF_NI@Z", "??0?$ctype@D@std@@QEAA@PEBF_N_K@Z");
    PCTYPE_CTOR_LOCINFO CtorLocinfo = GetExport(Module, "??0?$ctype@D@std@@QAE@ABV_Locinfo@1@I@Z", "??0?$ctype@D@std@@QEAA@AEBV_Locinfo@1@_K@Z");
    PCTYPE_DTOR Dtor = GetExport(Module, "??1?$ctype@D@std@@UAE@XZ", "??1?$ctype@D@std@@UEAA@XZ");
    PLOCINFO_CTOR LocinfoCtor = GetExport(Module, "??0_Locinfo@std@@QAE@PBD@Z", "??0_Locinfo@std@@QEAA@PEBD@Z");
    PCLASSIC_TABLE ClassicTable = GetExport(Module, "?classic_table@?$ctype@D@std@@KAPBFXZ", "?classic_table@?$ctype@D@std@@KAPEBFXZ");
    const short **Table = GetExport(Module, "?_Cltab@?$ctype@D@std@@0PBFB", "?_Cltab@?$ctype@D@std@@0PEBFEB");
    const short *Shared;

    if (!Ctor || !CtorTable || !CtorLocinfo || !Dtor || !LocinfoCtor || !ClassicTable || !Table)
    {
        skip("The classic table cannot be tested\n");
        return;
    }

    ok(*Table == NULL, "The table is %p before any ctype object\n", *Table);

    CtorTable(&First, Own, FALSE, 0);
    ok(GetObjectTable(&First) == Own, "The object uses %p instead of the table it was given\n", GetObjectTable(&First));
    Shared = *Table;
    ok(Shared != NULL && Shared != Own, "The shared table is %p after the first object, its own is %p\n", Shared, Own);
    if (!Shared)
        return;
    ok(ClassicTable() == Shared, "classic_table returned %p, not %p\n", ClassicTable(), Shared);
    ok((Shared['a'] & 0xffff) == 0x82, "'a' is 0x%x\n", Shared['a']);
    ok((Shared['A'] & 0xffff) == 0x81, "'A' is 0x%x\n", Shared['A']);
    ok((Shared['0'] & 0xffff) == 0x84, "'0' is 0x%x\n", Shared['0']);
    ok((Shared[' '] & 0xffff) == 0x48, "' ' is 0x%x\n", Shared[' ']);

    Ctor(&Second);
    ok(GetObjectTable(&Second) == Shared, "The default object uses %p, not %p\n", GetObjectTable(&Second), Shared);
    Ctor(&Third);
    ok(GetObjectTable(&Third) == Shared, "The next default object uses %p, not %p\n", GetObjectTable(&Third), Shared);
    ok(*Table == Shared, "The shared table changed from %p to %p\n", Shared, *Table);

    LocinfoCtor(&Locinfo, "C");
    CtorLocinfo(&Fourth, &Locinfo, 0);
    ok(GetObjectTable(&Fourth) != NULL && GetObjectTable(&Fourth) != Shared, "The locale object uses %p\n", GetObjectTable(&Fourth));
    ok(*Table == Shared, "The shared table changed from %p to %p\n", Shared, *Table);

    Dtor(&Fourth);
    Dtor(&Third);
    Dtor(&Second);
    Dtor(&First);
    ok(*Table == Shared, "The shared table changed from %p to %p\n", Shared, *Table);
    ok((Shared['a'] & 0xffff) == 0x82, "'a' is 0x%x after the objects are gone\n", Shared['a']);
}

START_TEST(DataExports)
{
    HMODULE Module;
    const BYTE *Address;
    ULONG i;

    Module = LoadLibraryW(L"msvcp60.dll");
    ok(Module != NULL, "LoadLibraryW(msvcp60.dll) failed, error %lu\n", GetLastError());
    if (!Module)
        return;

    for (i = 0; i < ARRAYSIZE(Constants); i++)
    {
        Address = (const BYTE *)GetProcAddress(Module, Constants[i].Name);
        ok(Address != NULL, "%s is not exported\n", Constants[i].Name);
        if (Address)
            ok(!memcmp(Address, Constants[i].Value, Constants[i].Size), "%s has another value\n", Constants[i].Name);
    }

    Address = GetExport(Module, "?_Cl@?5???$log@N@std@@YA?AV?$complex@N@1@ABV21@@Z@4NB", "?_Cl@?5???$log@N@std@@YA?AV?$complex@N@1@AEBV21@@Z@4NB");
    if (Address)
        ok(!memcmp(Address, LogConstants, sizeof(LogConstants)), "The constants of log have another value\n");

    for (i = 0; i < ARRAYSIZE(IdNames); i++)
    {
        MEMORY_BASIC_INFORMATION Info;

        Address = (const BYTE *)GetProcAddress(Module, IdNames[i]);
        ok(Address != NULL, "%s is not exported\n", IdNames[i]);
        if (!Address)
            continue;
        ok(VirtualQuery(Address, &Info, sizeof(Info)) && (Info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)), "%s is not writable\n", IdNames[i]);
        ok(*(const ULONG *)Address == 0, "%s is %lu before its first use\n", IdNames[i], *(const ULONG *)Address);
    }

    Test_ClassicTable(Module);
    FreeLibrary(Module);
}
