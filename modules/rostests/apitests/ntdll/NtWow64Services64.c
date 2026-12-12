/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the WoW64 64-bit memory and process services
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *NTWOW64_ALLOCATE_VIRTUAL_MEMORY64)(
    HANDLE ProcessHandle,
    ULONG64 *BaseAddress,
    ULONG64 ZeroBits,
    ULONG64 *RegionSize,
    ULONG AllocationType,
    ULONG Protect);
typedef NTSTATUS (NTAPI *NTWOW64_QUERY_INFORMATION_PROCESS64)(
    HANDLE ProcessHandle,
    PROCESSINFOCLASS ProcessInformationClass,
    PVOID ProcessInformation,
    ULONG ProcessInformationLength,
    PULONG ReturnLength);
typedef NTSTATUS (NTAPI *NTWOW64_READ_VIRTUAL_MEMORY64)(
    HANDLE ProcessHandle,
    ULONG64 BaseAddress,
    PVOID Buffer,
    ULONG64 NumberOfBytesToRead,
    ULONG64 *NumberOfBytesRead);
typedef NTSTATUS (NTAPI *NTWOW64_WRITE_VIRTUAL_MEMORY64)(
    HANDLE ProcessHandle,
    ULONG64 BaseAddress,
    const VOID *Buffer,
    ULONG64 NumberOfBytesToWrite,
    ULONG64 *NumberOfBytesWritten);
typedef NTSTATUS (NTAPI *NTWOW64_CALL_FUNCTION64)(
    ULONG Wow64Function,
    ULONG Flags,
    ULONG InputBufferLength,
    PVOID InputBuffer,
    ULONG OutputBufferLength,
    PVOID OutputBuffer,
    PULONG ReturnLength);

#define Wow64Function64Nop             0
#define Wow64FunctionTurboThunkControl 2

typedef struct _WOW64_PROCESS_BASIC_INFORMATION64
{
    NTSTATUS ExitStatus;
    ULONG Reserved0;
    ULONG64 PebBaseAddress;
    ULONG64 AffinityMask;
    LONG BasePriority;
    ULONG Reserved1;
    ULONG64 UniqueProcessId;
    ULONG64 InheritedFromUniqueProcessId;
} WOW64_PROCESS_BASIC_INFORMATION64;

C_ASSERT(sizeof(WOW64_PROCESS_BASIC_INFORMATION64) == 0x30);

#ifdef _M_IX86
static BOOLEAN GetWow64Services(
    NTWOW64_ALLOCATE_VIRTUAL_MEMORY64 *AllocateVirtualMemory64,
    NTWOW64_QUERY_INFORMATION_PROCESS64 *QueryInformationProcess64,
    NTWOW64_READ_VIRTUAL_MEMORY64 *ReadVirtualMemory64,
    NTWOW64_WRITE_VIRTUAL_MEMORY64 *WriteVirtualMemory64)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    BOOLEAN Present = TRUE;

    ok(Ntdll != NULL, "ntdll.dll is not loaded\n");
    if (!Ntdll) return FALSE;

    *AllocateVirtualMemory64 = (NTWOW64_ALLOCATE_VIRTUAL_MEMORY64)GetProcAddress(Ntdll, "NtWow64AllocateVirtualMemory64");
    *QueryInformationProcess64 = (NTWOW64_QUERY_INFORMATION_PROCESS64)GetProcAddress(Ntdll, "NtWow64QueryInformationProcess64");
    *ReadVirtualMemory64 = (NTWOW64_READ_VIRTUAL_MEMORY64)GetProcAddress(Ntdll, "NtWow64ReadVirtualMemory64");
    *WriteVirtualMemory64 = (NTWOW64_WRITE_VIRTUAL_MEMORY64)GetProcAddress(Ntdll, "NtWow64WriteVirtualMemory64");

    if (!*AllocateVirtualMemory64)
    {
        ok(FALSE, "NtWow64AllocateVirtualMemory64 is not exported\n");
        Present = FALSE;
    }
    if (!*QueryInformationProcess64)
    {
        ok(FALSE, "NtWow64QueryInformationProcess64 is not exported\n");
        Present = FALSE;
    }
    if (!*ReadVirtualMemory64)
    {
        ok(FALSE, "NtWow64ReadVirtualMemory64 is not exported\n");
        Present = FALSE;
    }
    if (!*WriteVirtualMemory64)
    {
        ok(FALSE, "NtWow64WriteVirtualMemory64 is not exported\n");
        Present = FALSE;
    }
    return Present;
}

static VOID TestLocalReadWrite64(
    HANDLE Process,
    NTWOW64_READ_VIRTUAL_MEMORY64 ReadVirtualMemory64,
    NTWOW64_WRITE_VIRTUAL_MEMORY64 WriteVirtualMemory64)
{
    ULONG64 Source = 0x1122334455667788ULL;
    ULONG64 Destination = 0;
    ULONG64 Transferred = 0;
    NTSTATUS Status;

    Status = ReadVirtualMemory64(Process, (ULONG64)(ULONG_PTR)&Source,
                                 &Destination, sizeof(Source), &Transferred);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Transferred == sizeof(Source), "read length is 0x%I64x\n", Transferred);
    ok(Destination == Source, "read data is 0x%I64x\n", Destination);

    Destination = 0;
    Transferred = 0;
    Status = WriteVirtualMemory64(Process, (ULONG64)(ULONG_PTR)&Destination,
                                  &Source, sizeof(Source), &Transferred);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Transferred == sizeof(Source), "write length is 0x%I64x\n", Transferred);
    ok(Destination == Source, "written data is 0x%I64x\n", Destination);
}

static VOID TestPseudoHandleBehavior(
    NTWOW64_ALLOCATE_VIRTUAL_MEMORY64 AllocateVirtualMemory64,
    NTWOW64_QUERY_INFORMATION_PROCESS64 QueryInformationProcess64,
    NTWOW64_READ_VIRTUAL_MEMORY64 ReadVirtualMemory64,
    NTWOW64_WRITE_VIRTUAL_MEMORY64 WriteVirtualMemory64)
{
    ULONG64 Source = 0x1122334455667788ULL;
    ULONG64 Destination = 0;
    ULONG64 Transferred = 0;
    ULONG64 Base = 0;
    ULONG64 Size = PAGE_SIZE;
    WOW64_PROCESS_BASIC_INFORMATION64 Info;
    NTSTATUS Status;

    Status = ReadVirtualMemory64(GetCurrentProcess(), (ULONG64)(ULONG_PTR)&Source,
                                 &Destination, sizeof(Source), &Transferred);
    ok_hex(Status, STATUS_INVALID_HANDLE);

    Status = WriteVirtualMemory64(GetCurrentProcess(), (ULONG64)(ULONG_PTR)&Destination,
                                  &Source, sizeof(Source), &Transferred);
    ok_hex(Status, STATUS_INVALID_HANDLE);

    memset(&Info, 0xcc, sizeof(Info));
    Status = QueryInformationProcess64(GetCurrentProcess(), ProcessBasicInformation,
                                       &Info, sizeof(Info), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Info.UniqueProcessId == GetCurrentProcessId(),
       "pseudo-handle process id is 0x%I64x instead of 0x%lx\n",
       Info.UniqueProcessId, GetCurrentProcessId());

    Status = AllocateVirtualMemory64(GetCurrentProcess(), &Base, 0, &Size,
                                     MEM_RESERVE, PAGE_READWRITE);
    ok_hex(Status, STATUS_INVALID_HANDLE);
    if (NT_SUCCESS(Status) && Base)
    {
        PVOID FreeBase = (PVOID)(ULONG_PTR)Base;
        SIZE_T FreeSize = 0;

        NtFreeVirtualMemory(NtCurrentProcess(), &FreeBase, &FreeSize, MEM_RELEASE);
    }
}

static VOID TestQueryInformationProcess64(
    HANDLE Process,
    NTWOW64_QUERY_INFORMATION_PROCESS64 QueryInformationProcess64)
{
    WOW64_PROCESS_BASIC_INFORMATION64 Info;
    ULONG Length = 0;
    NTSTATUS Status;

    memset(&Info, 0xcc, sizeof(Info));
    Status = QueryInformationProcess64(Process, ProcessBasicInformation,
                                       &Info, sizeof(Info), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Length == sizeof(Info), "process info length is %lu\n", Length);
    ok(Info.PebBaseAddress != 0, "the native PEB address is zero\n");
    ok(Info.UniqueProcessId == GetCurrentProcessId(),
       "process id is 0x%I64x instead of 0x%lx\n", Info.UniqueProcessId, GetCurrentProcessId());
}

static VOID TestAllocateReadWrite64(
    HANDLE Process,
    NTWOW64_ALLOCATE_VIRTUAL_MEMORY64 AllocateVirtualMemory64,
    NTWOW64_READ_VIRTUAL_MEMORY64 ReadVirtualMemory64,
    NTWOW64_WRITE_VIRTUAL_MEMORY64 WriteVirtualMemory64)
{
    ULONG64 Base = 0;
    ULONG64 Size = PAGE_SIZE;
    ULONG64 Transferred = 0;
    ULONG64 First = 0x8899aabbccddeeffULL;
    ULONG64 Second = 0x0123456789abcdefULL;
    ULONG64 ReadBack = 0;
    NTSTATUS Status;

    Status = AllocateVirtualMemory64(Process, &Base, 0x3fffffff, &Size,
                                     MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    ok(Base != 0, "the allocation base is zero\n");
    ok(Base < 0x40000000, "the zero-bits allocation is at 0x%I64x\n", Base);
    ok(Size == PAGE_SIZE, "the allocation size is 0x%I64x\n", Size);
    if (!Base || Base >= 0x40000000) return;

    *(volatile ULONG64 *)(ULONG_PTR)Base = First;
    Status = ReadVirtualMemory64(Process, Base, &ReadBack, sizeof(ReadBack), &Transferred);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Transferred == sizeof(ReadBack), "allocated read length is 0x%I64x\n", Transferred);
    ok(ReadBack == First, "allocated read data is 0x%I64x\n", ReadBack);

    Transferred = 0;
    Status = WriteVirtualMemory64(Process, Base, &Second, sizeof(Second), &Transferred);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Transferred == sizeof(Second), "allocated write length is 0x%I64x\n", Transferred);
    ok(*(volatile ULONG64 *)(ULONG_PTR)Base == Second,
       "allocated written data is 0x%I64x\n", *(volatile ULONG64 *)(ULONG_PTR)Base);

    {
        PVOID FreeBase = (PVOID)(ULONG_PTR)Base;
        SIZE_T FreeSize = 0;

        Status = NtFreeVirtualMemory(NtCurrentProcess(), &FreeBase, &FreeSize, MEM_RELEASE);
        ok_hex(Status, STATUS_SUCCESS);
    }
}

static BOOLEAN GetWow64ServiceNumber(
    PCSTR Name,
    PULONG Number)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    FARPROC Procedure;
    const BYTE *Code;

    Procedure = (FARPROC)GetProcAddress(Ntdll, Name);
    if (!Procedure)
    {
        ok(FALSE, "%s is not exported\n", Name);
        return FALSE;
    }

    Code = (const BYTE *)Procedure;
    if (Code[0] != 0xb8)
    {
        ok(FALSE, "%s does not begin with a syscall-number immediate\n", Name);
        return FALSE;
    }
    memcpy(Number, Code + 1, sizeof(*Number));
    return TRUE;
}

static VOID TestWow64ServiceOrder(VOID)
{
    ULONG NativeNumber = 0, QueryNumber = 0, AllocateNumber = 0;
    ULONG ReadNumber = 0, WriteNumber = 0, ProcessorFeatureNumber = 0;
    BOOLEAN Present = TRUE;

    Present = GetWow64ServiceNumber("NtWow64GetNativeSystemInformation", &NativeNumber) && Present;
    Present = GetWow64ServiceNumber("NtWow64QueryInformationProcess64", &QueryNumber) && Present;
    Present = GetWow64ServiceNumber("NtWow64AllocateVirtualMemory64", &AllocateNumber) && Present;
    Present = GetWow64ServiceNumber("NtWow64ReadVirtualMemory64", &ReadNumber) && Present;
    Present = GetWow64ServiceNumber("NtWow64WriteVirtualMemory64", &WriteNumber) && Present;
    Present = GetWow64ServiceNumber("NtWow64IsProcessorFeaturePresent", &ProcessorFeatureNumber) && Present;
    if (!Present) return;

    ok(QueryNumber == NativeNumber + 1,
       "NtWow64QueryInformationProcess64 number is 0x%lx after NtWow64GetNativeSystemInformation 0x%lx\n",
       QueryNumber, NativeNumber);
    ok(AllocateNumber == QueryNumber + 1,
       "NtWow64AllocateVirtualMemory64 number is 0x%lx after NtWow64QueryInformationProcess64 0x%lx\n",
       AllocateNumber, QueryNumber);
    ok(ReadNumber == AllocateNumber + 1,
       "NtWow64ReadVirtualMemory64 number is 0x%lx after NtWow64AllocateVirtualMemory64 0x%lx\n",
       ReadNumber, AllocateNumber);
    ok(WriteNumber == ReadNumber + 1,
       "NtWow64WriteVirtualMemory64 number is 0x%lx after NtWow64ReadVirtualMemory64 0x%lx\n",
       WriteNumber, ReadNumber);
    ok(ProcessorFeatureNumber == WriteNumber + 2,
       "NtWow64IsProcessorFeaturePresent number is 0x%lx after NtWow64WriteVirtualMemory64 0x%lx\n",
       ProcessorFeatureNumber, WriteNumber);
}

/* Windows 11 x64 black-box reference: NtWow64CallFunction64 with function 0
 * ignores all arguments; function 2 validates its exact input shape, maps
 * input value 0 to success and 1 to STATUS_NOT_SUPPORTED; function values
 * above 4 are not implemented. */
static VOID TestCallFunction64(VOID)
{
    NTWOW64_CALL_FUNCTION64 CallFunction64;
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    ULONG Input = 0, ReturnLength = 0, OutputBuffer = 0;
    NTSTATUS Status;

    CallFunction64 = (NTWOW64_CALL_FUNCTION64)GetProcAddress(Ntdll, "NtWow64CallFunction64");
    if (!CallFunction64)
    {
        ok(FALSE, "NtWow64CallFunction64 is not exported\n");
        return;
    }

    Status = CallFunction64(Wow64Function64Nop, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Status = CallFunction64(Wow64Function64Nop, 1, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Input = 0;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Input = 1;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_NOT_SUPPORTED);

    Input = 2;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Input = 0;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input) - 1, &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input) + 1, &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_ACCESS_VIOLATION);

    Status = CallFunction64(Wow64FunctionTurboThunkControl, 1, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    OutputBuffer = 0;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input,
                            sizeof(OutputBuffer), &OutputBuffer, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    ReturnLength = 0xdeadbeef;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input,
                            0, NULL, &ReturnLength);
    ok_hex(Status, STATUS_SUCCESS);
    ok(ReturnLength == 0, "turbo thunk control return length is 0x%lx\n", ReturnLength);

    Status = CallFunction64(5, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_NOT_IMPLEMENTED);

    Status = CallFunction64(0x11223344, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_NOT_IMPLEMENTED);

    /* Windows 11 x64 black-box reference: RtlWow64CallFunction64 forwards every
     * argument shape to NtWow64CallFunction64 unchanged and returns the same status. */
    CallFunction64 = (NTWOW64_CALL_FUNCTION64)GetProcAddress(Ntdll, "RtlWow64CallFunction64");
    if (!CallFunction64)
    {
        ok(FALSE, "RtlWow64CallFunction64 is not exported\n");
        return;
    }

    Status = CallFunction64(Wow64Function64Nop, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Input = 0;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    Input = 1;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_NOT_SUPPORTED);

    Input = 2;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, sizeof(Input), &Input, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Input = 0;
    Status = CallFunction64(Wow64FunctionTurboThunkControl, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Status = CallFunction64(5, 0, 0, NULL, 0, NULL, NULL);
    ok_hex(Status, STATUS_NOT_IMPLEMENTED);
}

static VOID RunWow64ServiceTests(VOID)
{
    NTWOW64_ALLOCATE_VIRTUAL_MEMORY64 AllocateVirtualMemory64;
    NTWOW64_QUERY_INFORMATION_PROCESS64 QueryInformationProcess64;
    NTWOW64_READ_VIRTUAL_MEMORY64 ReadVirtualMemory64;
    NTWOW64_WRITE_VIRTUAL_MEMORY64 WriteVirtualMemory64;
    HANDLE Process;

    if (!GetWow64Services(&AllocateVirtualMemory64, &QueryInformationProcess64,
                          &ReadVirtualMemory64, &WriteVirtualMemory64))
        return;

    TestWow64ServiceOrder();

    Process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId());
    ok(Process != NULL, "failed to open the current process: %lu\n", GetLastError());
    if (!Process) return;

    TestLocalReadWrite64(Process, ReadVirtualMemory64, WriteVirtualMemory64);
    TestPseudoHandleBehavior(AllocateVirtualMemory64, QueryInformationProcess64,
                             ReadVirtualMemory64, WriteVirtualMemory64);
    TestQueryInformationProcess64(Process, QueryInformationProcess64);
    TestAllocateReadWrite64(Process, AllocateVirtualMemory64, ReadVirtualMemory64, WriteVirtualMemory64);
    TestCallFunction64();
    CloseHandle(Process);
}
#endif

START_TEST(NtWow64Services64)
{
#ifdef _M_IX86
    BOOL Wow64 = FALSE;

    if (!IsWow64Process(GetCurrentProcess(), &Wow64) || !Wow64)
    {
        skip("Requires an x86 process under WoW64\n");
        return;
    }
    RunWow64ServiceTests();
#elif defined(_WIN64)
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char Wow64Test[MAX_PATH], Command[MAX_PATH + 64];
    DWORD Wait, ExitCode;
    BOOL Created;
    UINT Length;

    Length = GetSystemWow64DirectoryA(Wow64Test, sizeof(Wow64Test));
    if (!Length || Length >= sizeof(Wow64Test) ||
        FAILED(StringCbCatA(Wow64Test, sizeof(Wow64Test), "\\ntdll_apitest.exe")) ||
        GetFileAttributesA(Wow64Test) == INVALID_FILE_ATTRIBUTES)
    {
        skip("No x86 ntdll_apitest in the WoW64 system directory\n");
        return;
    }
    ok(SUCCEEDED(StringCbPrintfA(Command, sizeof(Command), "\"%s\" NtWow64Services64", Wow64Test)),
       "Child command line is too long\n");
    Created = CreateProcessA(Wow64Test, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                             NULL, NULL, &Startup, &Process);
    ok(Created, "Cannot start the x86 test: %lu\n", GetLastError());
    if (!Created) return;
    Wait = WaitForSingleObject(Process.hProcess, 60000);
    ok_hex(Wait, WAIT_OBJECT_0);
    if (Wait == WAIT_OBJECT_0)
    {
        ExitCode = STILL_ACTIVE;
        ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "Cannot query the x86 test exit: %lu\n", GetLastError());
        ok(ExitCode == 0, "The x86 test reported %lu failures\n", ExitCode);
    }
    else
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 30000);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
#else
    skip("Requires an x86 build\n");
#endif
}
