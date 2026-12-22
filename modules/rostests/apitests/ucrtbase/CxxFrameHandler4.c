/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for __CxxFrameHandler4 with hand-written exception tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <windows.h>
#include <string.h>

#ifdef _M_AMD64

#define CXX_EXCEPTION 0xE06D7363
#define CXX_MAGIC 0x19930520
#define THROWN 0x1234
#define FRAME_SIZE 0x38
#define CATCH_OBJECT 0x28

/* int Function(void) { try { Object Local; Callee(); } catch (Type Value) { Caught(); return Value; } return -1; } */
typedef struct _IMAGE
{
    BYTE Function[0x40], Catch[0x20], Destructor[0x10], Handler[0x10];
    RUNTIME_FUNCTION Table[2];
    BYTE Pad[0x20 - 2 * sizeof(RUNTIME_FUNCTION)];
    BYTE FunctionUnwind[0x10], CatchUnwind[0x10];
    BYTE Descriptor[0x10], UnwindMap[0x10], TryMap[0x10], CatchMap[0x20], IpMap[0x10];
    struct { PVOID Table, Spare; CHAR Name[8]; } Type, IntType;
    struct { ULONG Attributes, Unwind, Compatible, Types; } Throw;
    struct { ULONG Count, Type; } Types;
    struct { ULONG Properties, Type; LONG Displacement[3]; ULONG Size, Copy; } Catchable;
} IMAGE, *PIMAGE;

#define RVA(Field) ((ULONG)FIELD_OFFSET(IMAGE, Field))

typedef struct _COUNTS
{
    ULONG Destroyed, Caught, Order;
    ULONG_PTR Frame;
} COUNTS;

static PVOID Handler;
static PIMAGE Outer, Inner;
static COUNTS OuterCounts, InnerCounts;
static ULONG Order;
static int Thrown;

static VOID WINAPI DestroyOuter(PVOID Object, ULONG_PTR Frame) { OuterCounts.Destroyed++; OuterCounts.Order = ++Order; OuterCounts.Frame = Frame; }
static VOID WINAPI DestroyInner(PVOID Object, ULONG_PTR Frame) { InnerCounts.Destroyed++; InnerCounts.Order = ++Order; InnerCounts.Frame = Frame; }
static VOID WINAPI CatchOuter(VOID) { OuterCounts.Caught++; }
static VOID WINAPI CatchInner(VOID) { InnerCounts.Caught++; }
static VOID WINAPI ReturnOnly(VOID) { }

static VOID WINAPI
Throw(VOID)
{
    ULONG_PTR Parameters[4] = { CXX_MAGIC, (ULONG_PTR)&Thrown, (ULONG_PTR)&Outer->Throw, (ULONG_PTR)Outer };

    Thrown = THROWN;
    RaiseException(CXX_EXCEPTION, EXCEPTION_NONCONTINUABLE, 4, Parameters);
}

static VOID WINAPI
CallInner(VOID)
{
    ((int (WINAPI *)(VOID))Inner->Function)();
}

static VOID
Put(PBYTE Code, ULONG Offset, PVOID Target)
{
    memcpy(Code + Offset, &Target, sizeof(Target));
}

static VOID
PutRva(PBYTE Data, ULONG Offset, ULONG Rva)
{
    memcpy(Data + Offset, &Rva, sizeof(Rva));
}

static PIMAGE
CreateImage(PVOID Callee, PVOID Destroy, PVOID Caught, PCSTR TypeName)
{
    static const BYTE Function[] =
    {
        0x48, 0x83, 0xEC, FRAME_SIZE,                           /* 00 sub rsp, FRAME_SIZE */
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,                     /* 04 mov rax, Callee */
        0xFF, 0xD0,                                             /* 0e call rax */
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,         /* 10 nop */
        0xB8, 0xFF, 0xFF, 0xFF, 0xFF,                           /* 18 mov eax, -1 */
        0x48, 0x83, 0xC4, FRAME_SIZE, 0xC3,                     /* 1d add rsp, FRAME_SIZE; ret */
        0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
        0x8B, 0x44, 0x24, CATCH_OBJECT,                         /* 28 mov eax, [rsp + CATCH_OBJECT] */
        0x48, 0x83, 0xC4, FRAME_SIZE, 0xC3,                     /* 2c add rsp, FRAME_SIZE; ret */
    };
    static const BYTE Catch[] =
    {
        0x48, 0x83, 0xEC, 0x28,                                 /* sub rsp, 28h */
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0,         /* mov rax, Caught; call rax */
        0x31, 0xC0, 0x48, 0x83, 0xC4, 0x28, 0xC3,               /* xor eax, eax; add rsp, 28h; ret */
    };
    static const BYTE Jump[] = { 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0 };
    /* Version 1 with an exception and unwind handler, a 4 byte prologue and one stack allocation */
    static const BYTE FunctionUnwind[] = { 0x19, 4, 1, 0, 4, 0x02 | ((FRAME_SIZE - 8) / 8) << 4, 0, 0 };
    static const BYTE CatchUnwind[] = { 0x01, 4, 1, 0, 4, 0x42, 0, 0 };
    /* Three states: 0 the try block, 1 the local object, 2 the catch block. Numbers are doubled. */
    static const BYTE UnwindMap[] = { 3 << 1, 0x08, 0x0E, 0, 0, 0, 0, 0x38 };
    static const BYTE TryMap[] = { 1 << 1, 0 << 1, 1 << 1, 2 << 1 };
    /* A type, the offset of the caught object and one address to continue at */
    static const BYTE CatchMap[] = { 1 << 1, 0x16, 0, 0, 0, 0, CATCH_OBJECT << 1, 0, 0, 0, 0, 0x28 << 1 };
    static const BYTE IpMap[] = { 3 << 1, 0 << 1, 0 << 1, 0x04 << 1, 2 << 1, 0x14 << 1, 0 << 1 };
    PIMAGE Image = VirtualAlloc(NULL, sizeof(*Image), MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);

    if (!Image)
        return NULL;
    memcpy(Image->Function, Function, sizeof(Function));
    Put(Image->Function, 6, Callee);
    memcpy(Image->Catch, Catch, sizeof(Catch));
    Put(Image->Catch, 6, Caught);
    memcpy(Image->Destructor, Jump, sizeof(Jump));
    Put(Image->Destructor, 2, Destroy);
    memcpy(Image->Handler, Jump, sizeof(Jump));
    Put(Image->Handler, 2, Handler);

    Image->Table[0].BeginAddress = RVA(Function);
    Image->Table[0].EndAddress = RVA(Function) + sizeof(Function);
    Image->Table[0].UnwindData = RVA(FunctionUnwind);
    Image->Table[1].BeginAddress = RVA(Catch);
    Image->Table[1].EndAddress = RVA(Catch) + sizeof(Catch);
    Image->Table[1].UnwindData = RVA(CatchUnwind);
    memcpy(Image->FunctionUnwind, FunctionUnwind, sizeof(FunctionUnwind));
    PutRva(Image->FunctionUnwind, 8, RVA(Handler));
    PutRva(Image->FunctionUnwind, 12, RVA(Descriptor));
    memcpy(Image->CatchUnwind, CatchUnwind, sizeof(CatchUnwind));

    /* An unwind map, a try map and only C++ exceptions */
    Image->Descriptor[0] = 0x38;
    PutRva(Image->Descriptor, 1, RVA(UnwindMap));
    PutRva(Image->Descriptor, 5, RVA(TryMap));
    PutRva(Image->Descriptor, 9, RVA(IpMap));
    memcpy(Image->UnwindMap, UnwindMap, sizeof(UnwindMap));
    PutRva(Image->UnwindMap, 3, RVA(Destructor));
    memcpy(Image->TryMap, TryMap, sizeof(TryMap));
    PutRva(Image->TryMap, 4, RVA(CatchMap));
    memcpy(Image->CatchMap, CatchMap, sizeof(CatchMap));
    PutRva(Image->CatchMap, 2, RVA(Type));
    PutRva(Image->CatchMap, 7, RVA(Catch));
    memcpy(Image->IpMap, IpMap, sizeof(IpMap));

    strcpy(Image->Type.Name, TypeName);
    strcpy(Image->IntType.Name, ".H");
    Image->Throw.Types = RVA(Types);
    Image->Types.Count = 1;
    Image->Types.Type = RVA(Catchable);
    Image->Catchable.Properties = 1;
    Image->Catchable.Type = RVA(IntType);
    Image->Catchable.Displacement[1] = -1;
    Image->Catchable.Size = sizeof(int);
    ok(RtlAddFunctionTable(Image->Table, ARRAYSIZE(Image->Table), (ULONG_PTR)Image), "RtlAddFunctionTable failed\n");
    return Image;
}

static int
Run(PVOID OuterCallee)
{
    memset(&OuterCounts, 0, sizeof(OuterCounts));
    memset(&InnerCounts, 0, sizeof(InnerCounts));
    Order = 0;
    Put(Outer->Function, 6, OuterCallee);
    FlushInstructionCache(GetCurrentProcess(), Outer, sizeof(*Outer));
    return ((int (WINAPI *)(VOID))Outer->Function)();
}

static DWORD WINAPI
Cases(PVOID Context)
{
    int Result = Run(ReturnOnly);

    ok_int(Result, -1);
    ok_long(OuterCounts.Destroyed, 0);
    ok_long(OuterCounts.Caught, 0);

    Result = Run(Throw);
    ok_int(Result, THROWN);
    ok_long(OuterCounts.Destroyed, 1);
    ok_long(OuterCounts.Caught, 1);

    /* The inner function catches another type: its object is destroyed first and the outer function catches. */
    Result = Run(CallInner);
    ok_int(Result, THROWN);
    ok_long(InnerCounts.Destroyed, 1);
    ok_long(InnerCounts.Caught, 0);
    ok_long(InnerCounts.Order, 1);
    ok_long(OuterCounts.Destroyed, 1);
    ok_long(OuterCounts.Caught, 1);
    ok_long(OuterCounts.Order, 2);
    ok(InnerCounts.Frame < OuterCounts.Frame, "frames %#Ix and %#Ix\n", InnerCounts.Frame, OuterCounts.Frame);
    return 0;
}

/* A handler that does not work leads to further exceptions, without end. */
static LONG WINAPI
StopAtOther(PEXCEPTION_POINTERS Pointers)
{
    if (Pointers->ExceptionRecord->ExceptionCode != CXX_EXCEPTION)
        TerminateProcess(GetCurrentProcess(), Pointers->ExceptionRecord->ExceptionCode);
    return EXCEPTION_CONTINUE_SEARCH;
}

static VOID
Child(VOID)
{
    HANDLE Thread;

    AddVectoredExceptionHandler(TRUE, StopAtOther);
    Outer = CreateImage(Throw, DestroyOuter, CatchOuter, ".H");
    Inner = CreateImage(Throw, DestroyInner, CatchInner, ".M");
    ok(Outer && Inner, "no memory for the functions\n");
    if (!Outer || !Inner)
        return;
    Cases(NULL);
    Thread = CreateThread(NULL, 0, Cases, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}
#endif

START_TEST(CxxFrameHandler4)
{
#ifdef _M_AMD64
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Path[MAX_PATH], Command[MAX_PATH + 40];
    char **Arguments;
    DWORD ExitCode = ~0u;
    BOOL Started;

    Handler = GetProcAddress(GetModuleHandleA("ucrtbase.dll"), "__CxxFrameHandler4");
    ok(Handler != NULL, "ucrtbase does not export __CxxFrameHandler4\n");
    if (!Handler)
        return;
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Child();
        return;
    }

    /* A handler that does not work ends the process. */
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" CxxFrameHandler4 child", Path);
    Started = CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Started, "CreateProcess failed: %lu\n", GetLastError());
    if (!Started)
        return;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "the functions ended with %#lx\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
#else
    skip("Only x64 has this handler\n");
#endif
}
