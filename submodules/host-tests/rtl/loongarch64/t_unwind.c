/*
 * PROJECT:     LiberNT RTL host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Check partial LoongArch64 prologues, epilogues and bounded stack reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <loongarch64/unwind.c>
#include <loongarch64/lookup.c>
#define PAGE_SIZE 4096
#include <loongarch64/dispatch.h>
#include <usercontext.h>
#define _In_
#define _In_opt_
#define ANSI_NULL 0
typedef const char *PCSTR;
typedef USHORT *PUSHORT;
#include <peexport.h>
#include <exports.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Failed at %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

static _Alignas(16) ULONG Image[128];
static _Alignas(16) ULONG64 Stack[128];
static RUNTIME_FUNCTION Entry = {0x100, 4};
static ULONG_PTR Low, High;
static ULONG_PTR Base;
static _Alignas(16) UCHAR Module[1024];
static ULONG DynamicCalls;

static void
TestDispatcherExport(void)
{
    PIMAGE_EXPORT_DIRECTORY Exports = (PIMAGE_EXPORT_DIRECTORY)(Module + 64);
    PULONG Names = (PULONG)(Module + 128);
    PUSHORT Ordinals = (PUSHORT)(Module + 144);
    PULONG Functions = (PULONG)(Module + 160);
    const char Dispatcher[] = "KiUserExceptionDispatcher";

    Exports->Base = 7;
    Exports->NumberOfFunctions = 2;
    Exports->NumberOfNames = 2;
    Exports->AddressOfNames = 128;
    Exports->AddressOfNameOrdinals = 144;
    Exports->AddressOfFunctions = 160;
    Names[0] = 192;
    Names[1] = 224;
    Ordinals[0] = 1;
    Ordinals[1] = 0;
    Functions[0] = 512;
    Functions[1] = 516;
    memcpy(Module + Names[0], Dispatcher, sizeof(Dispatcher));
    memcpy(Module + Names[1], "NtContinue", sizeof("NtContinue"));
    Exports->AddressOfNameOrdinals = 145;
    memmove(Module + 145, Ordinals, 2 * sizeof(*Ordinals));
    Exports->AddressOfNames = 130;
    Exports->AddressOfFunctions = 162;
    memmove(Module + 130, Names, 2 * sizeof(*Names));
    memmove(Module + 162, Functions, 2 * sizeof(*Functions));
    CHECK(PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0) == 516);
    CHECK(PeExportRva(Module, sizeof(Module), Exports, 256, NULL, 7) == 512);
    CHECK(KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    Exports->AddressOfNameOrdinals = 144;
    memmove(Ordinals, Module + 145, 2 * sizeof(*Ordinals));
    memmove(Names, Module + 130, 2 * sizeof(*Names));
    memmove(Functions, Module + 162, 2 * sizeof(*Functions));
    Exports->AddressOfNames = 128;
    Exports->AddressOfFunctions = 160;
    CHECK(KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, sizeof(*Exports) - 1));
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, MAXULONG));
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 65, 256));
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 160));
    Names[1] = 63;
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    Names[1] = 224;
    Exports->AddressOfNameOrdinals = 318;
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    Exports->AddressOfNameOrdinals = 144;
    Exports->AddressOfFunctions = 316;
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    Exports->AddressOfFunctions = 160;
    Exports->AddressOfNames = 60;
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    Exports->AddressOfNames = 128;
    CHECK(PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0) == 516);
    CHECK(PeExportRva(Module, sizeof(Module), Exports, 256, "NtContinue", 0) == 512);
    CHECK(PeExportRva(Module, sizeof(Module), Exports, 256, NULL, 8) == 516);
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, NULL, 6));
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, NULL, 9));
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, "Missing", 0));
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, sizeof(*Exports) - 1, Dispatcher, 0));
    Functions[1] = sizeof(Module);
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0));
    Functions[1] = 516;
    Ordinals[0] = 2;
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0));
    Ordinals[0] = 1;
    Names[0] = sizeof(Module) - 1;
    Module[Names[0]] = 'K';
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0));
    Names[0] = 192;
    Exports->NumberOfNames = MAXULONG;
    CHECK(!KiProbeExportWindow(Module, sizeof(Module), 64, 256));
    CHECK(!PeExportRva(Module, sizeof(Module), Exports, 256, Dispatcher, 0));
    memset(Module, 0, sizeof(Module));
}

static void
TestCatchScope(void)
{
    RTL_LA_TABLE Table = {Base, sizeof(Image), &Entry, 1};
    RTL_LA_RECORD Record;
    ULONG *Data = &Image[4];
    ULONG Pc = Entry.BeginAddress + 8;
    ULONG Landing = Pc + 16;

    Image[1] = 12 | (1 << 20) | (1 << 27);
    Image[2] = 0xe3e3e3e4;
    Image[3] = 0x180;
    Data[0] = 1;
    Data[1] = Pc;
    Data[2] = Pc + 8;
    Data[3] = 1;
    Data[4] = Landing;
    CHECK(RtlpLaFindFunction(&Table, Base + Pc, &Record) == &Entry);
    CHECK(Record.Handler + 1 == Data);
    CHECK(RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc) == Base + Landing);
    CHECK(RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc + 4) == Base + Landing);
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc - 4));
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc + 8));
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc + 1));
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base - 1));
    Data[0] = MAXULONG;
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    Data[0] = 1;
    Data[2] = Entry.BeginAddress + Record.Length * 4 + 4;
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    Data[2] = Pc;
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    Data[2] = Pc + 8;
    Data[3] = 0x180;
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    Data[3] = 1;
    const ULONG Invalid[] = {0, 4, Landing + 2, Entry.BeginAddress + Record.Length * 4, MAXULONG};
    for (ULONG i = 0; i < RTL_NUMBER_OF(Invalid); ++i)
    {
        Data[4] = Invalid[i];
        CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    }
    Record.Handler = &Image[RTL_NUMBER_OF(Image) - 1];
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    Record.Handler = NULL;
    CHECK(!RtlpLaCatchTarget(&Table, &Entry, &Record, Base + Pc));
    memset(Image, 0, sizeof(Image));
}

static void
TestScalarContext(void)
{
    CONTEXT Frame, Copy;

    memset(&Frame, 0xa5, sizeof(Frame));
    Frame.ContextFlags = CONTEXT_FULL;
    memset(&Copy, 0xcc, sizeof(Copy));
    KiLaCopyScalarContext(&Copy, &Frame);
    CHECK(Copy.ContextFlags == CONTEXT_FULL);
    for (ULONG i = sizeof(ULONG); i < sizeof(Copy); ++i)
    {
        BOOLEAN Saved = (i >= 8 && i < 0x210) || (i >= 0x510 && i < 0x51c);
        CHECK(((PUCHAR)&Copy)[i] == (Saved ? 0xa5 : 0));
        CHECK(((PUCHAR)&Frame)[i] == 0xa5);
    }
}

static void
TestContinuation(void)
{
    const ULONG_PTR Bottom = 0x10000, Top = (1ULL << 47) - Bottom;
    CONTEXT Target = {.ContextFlags = CONTEXT_FULL, .Sp = Top, .Pc = Bottom};

    CHECK(KiLaValidateUserContext(&Target, Bottom, Top - 1) == STATUS_SUCCESS);
    Target.ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    Target.Pc = Top - 4;
    Target.Sp = Bottom;
    CHECK(KiLaValidateUserContext(&Target, Bottom, Top - 1) == STATUS_SUCCESS);
    Target.ContextFlags |= CONTEXT_LSX;
    CHECK(!NT_SUCCESS(KiLaValidateUserContext(&Target, Bottom, Top - 1)));
    Target.ContextFlags = CONTEXT_FULL | CONTEXT_LASX;
    CHECK(!NT_SUCCESS(KiLaValidateUserContext(&Target, Bottom, Top - 1)));
    Target.ContextFlags = CONTEXT_INTEGER;
    CHECK(!NT_SUCCESS(KiLaValidateUserContext(&Target, Bottom, Top - 1)));
    Target.ContextFlags = CONTEXT_FULL;
    const ULONG_PTR InvalidPc[] = {0, Bottom - 4, Bottom + 2, Top, MAXULONG_PTR - 3};
    for (ULONG i = 0; i < RTL_NUMBER_OF(InvalidPc); ++i)
    {
        Target.Pc = InvalidPc[i];
        CHECK(!NT_SUCCESS(KiLaValidateUserContext(&Target, Bottom, Top - 1)));
    }
    Target.Pc = Bottom;
    const ULONG_PTR InvalidSp[] = {0, Bottom - 16, Bottom + 8, Top + 16, MAXULONG_PTR - 15};
    for (ULONG i = 0; i < RTL_NUMBER_OF(InvalidSp); ++i)
    {
        Target.Sp = InvalidSp[i];
        CHECK(!NT_SUCCESS(KiLaValidateUserContext(&Target, Bottom, Top - 1)));
    }
}

PVOID
RtlPcToFileHeader(PVOID Pc, PVOID *BaseAddress)
{
    *BaseAddress = (ULONG_PTR)Pc - (ULONG_PTR)Module < sizeof(Module) ? Module : NULL;
    return *BaseAddress;
}

PIMAGE_NT_HEADERS
RtlImageNtHeader(PVOID BaseAddress)
{
    CHECK(BaseAddress == Module);
    return (PIMAGE_NT_HEADERS)(Module + sizeof(IMAGE_DOS_HEADER));
}

PRUNTIME_FUNCTION NTAPI
RtlpLookupDynamicFunctionEntry(DWORD64 Pc, PDWORD64 ImageBase, PUNWIND_HISTORY_TABLE History)
{
    CHECK(!History);
    ++DynamicCalls;
    if (Pc != Base + Entry.BeginAddress)
        return NULL;
    *ImageBase = Base;
    return &Entry;
}

static void
TestImageLookup(void)
{
    PIMAGE_NT_HEADERS Nt = RtlImageNtHeader(Module);
    PIMAGE_OPTIONAL_HEADER Optional = &Nt->OptionalHeader;
    PIMAGE_DATA_DIRECTORY Directory = &Optional->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    ULONG_PTR Address = (ULONG_PTR)Module, Found = 0;
    PRUNTIME_FUNCTION Function = (PRUNTIME_FUNCTION)(Module + 0x200);
    ULONG Length = 0;

    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_LOONGARCH64;
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(*Optional);
    Optional->Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Optional->SizeOfImage = sizeof(Module);
    Optional->NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Directory->VirtualAddress = 0x200;
    Directory->Size = sizeof(*Function);
    *Function = (RUNTIME_FUNCTION){0x300, 0x210};
    *(PULONG)(Module + 0x210) = 8 | (1 << 27);
    *(PULONG)(Module + 0x214) = 0xe3e3e3e4;

    CHECK(RtlLookupFunctionTable(Address + 0x3ff, &Found, &Length) == Function);
    CHECK(Found == Address && Length == sizeof(*Function));
    Found = 0;
    CHECK(RtlLookupFunctionEntry(Address + 0x31c, &Found, NULL) == Function);
    CHECK(Found == Address && !DynamicCalls);
    Found = 0x1234;
    CHECK(!RtlLookupFunctionEntry(Address + 0x320, &Found, NULL));
    CHECK(Found == 0x1234 && DynamicCalls == 1);
    CHECK(!RtlLookupFunctionTable(Base + Entry.BeginAddress, &Found, &Length));
    CHECK(Found == 0x1234 && DynamicCalls == 1);
    CHECK(RtlLookupFunctionEntry(Base + Entry.BeginAddress, &Found, NULL) == &Entry);
    CHECK(Found == Base && DynamicCalls == 2);
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    CHECK(!RtlLookupFunctionTable(Address, &Found, &Length));
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_LOONGARCH64;
    Nt->FileHeader.SizeOfOptionalHeader = FIELD_OFFSET(IMAGE_OPTIONAL_HEADER, DataDirectory);
    CHECK(!RtlLookupFunctionTable(Address, &Found, &Length));
    Nt->FileHeader.SizeOfOptionalHeader = sizeof(*Optional);
    Optional->NumberOfRvaAndSizes = IMAGE_DIRECTORY_ENTRY_EXCEPTION;
    CHECK(!RtlLookupFunctionTable(Address, &Found, &Length));
    Optional->NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Optional->SizeOfImage = 0x302;
    CHECK(!RtlLookupFunctionEntry(Address + 0x300, &Found, NULL));
    CHECK(DynamicCalls == 3);
}

static void
TestLookup(void)
{
    const ULONG TableRva = 0x80;
    const ULONG Bytes = 3 * sizeof(RUNTIME_FUNCTION);
    PRUNTIME_FUNCTION Table;
    RTL_LA_TABLE View;
    RTL_LA_RECORD Record;

    memset(Image, 0, sizeof(Image));
    CHECK(!RtlpLaOpenTable(Base, sizeof(Image), 0, Bytes, &View));
    CHECK(!RtlpLaOpenTable(Base, sizeof(Image), TableRva, 0, &View));
    CHECK(!RtlpLaOpenTable(Base, sizeof(Image), TableRva, Bytes - 1, &View));
    CHECK(!RtlpLaOpenTable(Base, sizeof(Image), TableRva + 2, Bytes, &View));
    CHECK(!RtlpLaOpenTable(Base, sizeof(Image), sizeof(Image) - Bytes + 4, Bytes, &View));
    CHECK(!RtlpLaOpenTable(MAXULONG_PTR - 15, sizeof(Image), TableRva, Bytes, &View));
    CHECK(RtlpLaOpenTable(Base, sizeof(Image), TableRva, Bytes, &View));
    Table = View.Functions;
    CHECK((ULONG_PTR)Table == Base + TableRva && View.Count == 3);
    Table[0] = (RUNTIME_FUNCTION){0x100, 4};
    Table[1] = (RUNTIME_FUNCTION){0x120, 12};
    Table[2] = (RUNTIME_FUNCTION){0x140, 32};
    Image[1] = 4 | (1 << 27);
    Image[2] = 0xe3e3e3e4;
    Image[3] = 8 | (1 << 20);
    Image[4] = (1 << 16) | 1;
    Image[5] = 7;
    Image[6] = 0xe3e3e3e4;
    Image[7] = 0x1fc;
    Image[8] = 48 | (1 << 21) | (1 << 27);
    Image[9] = 0xe3e3e3e4;
    CHECK(!RtlpLaFindFunction(&View, Base - 1, &Record));
    CHECK(!RtlpLaFindFunction(&View, Base + 0xff, &Record));
    CHECK(RtlpLaFindFunction(&View, Base + 0x100, &Record) == Table);
    CHECK(RtlpLaFindFunction(&View, Base + 0x10f, &Record) == Table);
    CHECK(!Record.Handler);
    CHECK(!RtlpLaFindFunction(&View, Base + 0x110, &Record));
    CHECK(!RtlpLaFindFunction(&View, Base + 0x11f, &Record));
    CHECK(RtlpLaFindFunction(&View, Base + 0x120, &Record) == Table + 1);
    CHECK(Record.Handler == Image + 7 && *Record.Handler == 0x1fc);
    CHECK(RtlpLaFindFunction(&View, Base + 0x13f, &Record) == Table + 1);
    CHECK(RtlpLaFindFunction(&View, Base + 0x140, &Record) == Table + 2);
    CHECK(!Record.Handler);
    CHECK(RtlpLaFindFunction(&View, Base + sizeof(Image) - 1, &Record) == Table + 2);
    CHECK(!RtlpLaFindFunction(&View, Base + sizeof(Image), &Record));
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100000100ULL, &Record));
    Image[7] = sizeof(Image);
    CHECK(!RtlpLaFindFunction(&View, Base + 0x120, &Record));
    Image[7] = 0x1fc;
    Image[4] |= 1 << 24;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x120, &Record));
    Image[8]++;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x140, &Record));
    Image[1] |= 1 << 18;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100, &Record));
    Table[0].UnwindData = sizeof(Image) - 4;
    Image[127] = 1;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100, &Record));
    Image[127] |= 1 << 27;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100, &Record));
    Table[0].UnwindData -= 4;
    Image[126] = 1 | (1 << 20) | (1 << 27);
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100, &Record));
    Table[0].UnwindData = MAXULONG - 3;
    CHECK(!RtlpLaFindFunction(&View, Base + 0x100, &Record));
}

static void
TestScopes(void)
{
    const UCHAR Codes[] = {0xd0, 0, 1, 1, 0xe4, 0xe3, 0xe3, 0xe3};
    KNONVOLATILE_CONTEXT_POINTERS Pointers;
    PEXCEPTION_ROUTINE Handler;
    CONTEXT Context;
    PVOID Data;
    ULONG64 Frame;
    BOOLEAN MachineFrame;
    NTSTATUS Status;

    Image[1] = 6 | (1 << 20) | (1 << 22) | (2 << 27);
    Image[2] = 3;
    memcpy(&Image[3], Codes, sizeof(Codes));
    Image[5] = 0x180;
    Image[6] = 0x400;
    CHECK(RtlpGetFunctionEndAddress(Base, &Entry) == Entry.BeginAddress + 24);
    Stack[1] = 0xabcc;
    for (ULONG Position = 0; Position < 6; ++Position)
    {
        BOOLEAN Saved = Position >= 2 && Position <= 3;
        BOOLEAN Body = Position == 2;

        memset(&Pointers, 0, sizeof(Pointers));
        Context = (CONTEXT){.ContextFlags = CONTEXT_FULL, .Sp = Low, .Ra = 0x1234};
        Context.Pc = Base + Entry.BeginAddress + 4ULL * Position;
        if (Position == 0 || Position == 5)
            Context.Sp += 16;
        Data = Image;
        MachineFrame = TRUE;
        Handler = NULL;
        Frame = 0;
        Status = RtlVirtualUnwind2(1, Base, Context.Pc, &Entry, &Context, &MachineFrame,
                                   &Data, &Frame, &Pointers, &Low, &High, &Handler, 0);
        CHECK(Status == STATUS_SUCCESS && !MachineFrame);
        CHECK(Context.Pc == (Saved ? Stack[1] : 0x1234));
        CHECK(Context.Ra == Context.Pc);
        CHECK(Context.Sp == Low + 16 && Frame == Context.Sp);
        CHECK(Context.ContextFlags == (CONTEXT_FULL | CONTEXT_UNWOUND_TO_CALL));
        CHECK(Pointers.Ra == (Saved ? Stack + 1 : NULL));
        CHECK((ULONG_PTR)Handler == (Body ? Base + 0x180 : 0));
        CHECK(Data == (Body ? Image + 6 : NULL));
    }
}

static void
TestSingleEpilogue(void)
{
    const UCHAR Codes[] = {0xd0, 0, 1, 1, 0xe4, 1, 0xe4, 0xe3};
    KNONVOLATILE_CONTEXT_POINTERS Pointers = {0};
    CONTEXT Context = {.Sp = Low, .Ra = 0x3210};
    ULONG64 Frame = 0;
    PVOID Data = NULL;
    PEXCEPTION_ROUTINE Handler;

    Image[1] = 8 | (1 << 20) | (1 << 21) | (5 << 22) | (2 << 27);
    memcpy(&Image[2], Codes, sizeof(Codes));
    Image[4] = 0x180;
    Stack[1] = 0x4560;
    Handler = RtlVirtualUnwind(1, Base, Base + 0x114, &Entry, &Context, &Data, &Frame, &Pointers);
    CHECK((ULONG_PTR)Handler == Base + 0x180 && Data == Image + 5);
    CHECK(Context.Pc == Stack[1] && Pointers.Ra == Stack + 1 && Frame == Low + 16);
    Context = (CONTEXT){.Sp = Low, .Ra = 0x3210};
    Pointers.Ra = NULL;
    Handler = RtlVirtualUnwind(1, Base, Base + 0x118, &Entry, &Context, &Data, &Frame, &Pointers);
    CHECK(!Handler && !Data && !Pointers.Ra);
    CHECK(Context.Pc == 0x3210 && Context.Sp == Low + 16 && Frame == Context.Sp);
    Context.Pc = Base + 0x11c;
    Handler = RtlVirtualUnwind(1, Base, Context.Pc, &Entry, &Context, &Data, &Frame, &Pointers);
    CHECK(!Handler && !Data && !Pointers.Ra);
    CHECK(Context.Pc == 0x3210 && Context.Sp == Low + 16 && Frame == Context.Sp);
}

static void
TestRegisterSaves(void)
{
    const UCHAR Codes[] = {0xe2, 0, 4, 0xdc, 0x70, 1, 0xd0, 21, 2, 0xd0, 30, 3, 0xc0, 32, 0xe4, 0xe3};
    KNONVOLATILE_CONTEXT_POINTERS Pointers = {0};
    CONTEXT Context = {.Sp = Low, .Fp = Low + 32, .Ra = 0x1010};
    PVOID Data = Image;
    ULONG64 Frame = 0;
    PEXCEPTION_ROUTINE Handler;

    Image[1] = 8;
    Image[2] = 4 << 16;
    memcpy(&Image[3], Codes, sizeof(Codes));
    Stack[1] = 0x3131;
    Stack[2] = 0x2220;
    Stack[3] = 0x8888;
    Handler = RtlVirtualUnwind(0, Base, Base + 0x114, &Entry, &Context, &Data, &Frame, &Pointers);
    CHECK(!Handler && !Data);
    CHECK(Context.Sp == Low + 512 && Frame == Context.Sp);
    CHECK(Context.Pc == 0x1010 && Context.F[31] == Stack[1]);
    CHECK(Context.Fp == Stack[2] && Context.S8 == Stack[3]);
    CHECK(Pointers.F31 == Stack + 1 && Pointers.Fp == Stack + 2 && Pointers.S8 == Stack + 3);
    CHECK(!Pointers.Ra && !Pointers.S7 && !Pointers.F30);
}

static NTSTATUS
Unwind(PCONTEXT Context, PRUNTIME_FUNCTION Function, ULONG_PTR Limit)
{
    return RtlVirtualUnwind2(0, Base, Base + 0x110, Function, Context, NULL,
                             NULL, NULL, NULL, &Low, &Limit, NULL, 0);
}

static void
TestBounds(void)
{
    const UCHAR Truncated[] = {0xe3, 0xe3, 0xd0, 0};
    const UCHAR Load[] = {0xd0, 0, 2, 0xe4};
    const UCHAR Large[] = {0xe0, 0, 1, 0, 0xe4, 0xe3, 0xe3, 0xe3};
    CONTEXT Initial = {.Sp = Low, .Ra = 0x1000};
    CONTEXT Context = Initial;

    CHECK(Unwind(&Context, NULL, High) == STATUS_SUCCESS);
    CHECK(Context.Pc == Context.Ra && Context.Sp == Low);
    Context = Initial;
    Image[1] = 8 | (1 << 27);
    memcpy(&Image[2], Truncated, sizeof(Truncated));
    CHECK(!NT_SUCCESS(Unwind(&Context, &Entry, High)));
    memcpy(&Image[2], Load, sizeof(Load));
    CHECK(Unwind(&Context, &Entry, Low + 16) == STATUS_BAD_STACK);
    Image[1] = 8 | (2 << 27);
    memcpy(&Image[2], Large, sizeof(Large));
    CHECK(Unwind(&Context, &Entry, High) == STATUS_BAD_STACK);
    CHECK(Context.ContextFlags == Initial.ContextFlags && Context.Pc == Initial.Pc);
    CHECK(Context.Sp == Initial.Sp && Context.Ra == Initial.Ra);
    CHECK(Unwind(&Context, &Entry, Low + 4096) == STATUS_SUCCESS);
    CHECK(Context.Sp == Low + 4096);
    Context = Initial;
    Image[1] |= 1 << 18;
    CHECK(RtlpGetFunctionEndAddress(Base, &Entry) == Entry.BeginAddress);
    CHECK(!NT_SUCCESS(Unwind(&Context, &Entry, High)));
    Image[1] = 6 | (1 << 22) | (1 << 27);
    Image[2] = 2 | (4 << 22);
    Image[3] = 0xe3e3e3e4;
    CHECK(!NT_SUCCESS(Unwind(&Context, &Entry, High)));
    CHECK(Context.Sp == Low && Context.Pc == 0);
    RUNTIME_FUNCTION Invalid = {0x100, 0};
    CHECK(RtlpGetFunctionEndAddress(Base, &Invalid) == Invalid.BeginAddress);
    Invalid.UnwindData = 1;
    CHECK(RtlpGetFunctionEndAddress(Base, &Invalid) == Invalid.BeginAddress);
}

int
main(void)
{
    Base = (ULONG_PTR)Image;
    Low = (ULONG_PTR)Stack;
    High = Low + sizeof(Stack);
    TestDispatcherExport();
    TestCatchScope();
    TestLookup();
    TestImageLookup();
    TestScalarContext();
    TestContinuation();
    TestScopes();
    TestSingleEpilogue();
    TestRegisterSaves();
    TestBounds();
    return 0;
}
