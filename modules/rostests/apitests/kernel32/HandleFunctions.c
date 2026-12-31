/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and errors of the handle, tape, power and debugger functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPECT(Call, Result, Error) \
    do { ULONG_PTR Got; DWORD Last; SetLastError(0xdeadbeef); Got = (ULONG_PTR)(Call); Last = GetLastError(); \
         ok(Got == (ULONG_PTR)(Result), "%s: result %Ix, expected %Ix\n", \
            #Call, (size_t)Got, (size_t)(ULONG_PTR)(Result)); \
         ok(Last == (DWORD)(Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

#define KEPT 0xdeadbeef

static void
TestHandles(void)
{
    HANDLE Self = GetCurrentProcess(), Event = CreateEventW(NULL, FALSE, FALSE, NULL), Copy, Standard;
    DWORD Flags;

    EXPECT(GetHandleInformation(Event, &Flags), TRUE, KEPT);
    ok(Flags == 0, "flags %lx\n", Flags);
    EXPECT(GetHandleInformation((HANDLE)0x1234568, &Flags), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(GetHandleInformation(NULL, &Flags), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetHandleInformation(Event, 0, 0), TRUE, KEPT);
    EXPECT(SetHandleInformation(Event, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT), TRUE, KEPT);
    ok(GetHandleInformation(Event, &Flags) && Flags == HANDLE_FLAG_INHERIT, "flags %lx\n", Flags);
    EXPECT(SetHandleInformation(Event, HANDLE_FLAG_PROTECT_FROM_CLOSE, HANDLE_FLAG_PROTECT_FROM_CLOSE | HANDLE_FLAG_INHERIT), TRUE, KEPT);
    ok(GetHandleInformation(Event, &Flags) && Flags == 3, "flags %lx\n", Flags);
    EXPECT(CloseHandle(Event), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetHandleInformation(Event, 0xffffffff, 0), TRUE, KEPT);
    ok(GetHandleInformation(Event, &Flags) && Flags == 0, "flags %lx\n", Flags);
    EXPECT(SetHandleInformation(Event, 4, 4), TRUE, KEPT);
    ok(GetHandleInformation(Event, &Flags) && Flags == 0, "flags %lx\n", Flags);
    EXPECT(SetHandleInformation((HANDLE)0x1234568, 1, 1), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(SetHandleInformation((HANDLE)0x1234568, 0, 0), FALSE, ERROR_INVALID_HANDLE);

    Copy = (HANDLE)0x55;
    EXPECT(DuplicateHandle(Self, (HANDLE)0x1234568, Self, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS), FALSE, ERROR_INVALID_HANDLE);
    ok(Copy == NULL, "copy %p\n", Copy);
    EXPECT(DuplicateHandle(Self, NULL, Self, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(DuplicateHandle((HANDLE)0x1234568, Event, Self, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(DuplicateHandle(Self, Event, Self, &Copy, 0, TRUE, DUPLICATE_SAME_ACCESS), TRUE, KEPT);
    ok(GetHandleInformation(Copy, &Flags) && Flags == HANDLE_FLAG_INHERIT, "flags %lx\n", Flags);
    EXPECT(DuplicateHandle(Self, Event, Self, NULL, 0, FALSE, DUPLICATE_SAME_ACCESS), TRUE, KEPT);
    EXPECT(DuplicateHandle(Self, Copy, NULL, NULL, 0, FALSE, DUPLICATE_CLOSE_SOURCE), TRUE, KEPT);
    EXPECT(CloseHandle(Copy), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(CloseHandle(NULL), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(CloseHandle(Event), TRUE, KEPT);
    EXPECT(SetHandleCount(77), 77, KEPT);

    Standard = GetStdHandle(STD_ERROR_HANDLE);
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    SetStdHandle(STD_ERROR_HANDLE, Event);
    EXPECT(SetHandleInformation((HANDLE)(LONG_PTR)(LONG)STD_ERROR_HANDLE, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT), TRUE, KEPT);
    EXPECT(GetHandleInformation((HANDLE)(LONG_PTR)(LONG)STD_ERROR_HANDLE, &Flags), TRUE, KEPT);
    ok(Flags == HANDLE_FLAG_INHERIT, "flags %lx\n", Flags);
    EXPECT(DuplicateHandle(Self, (HANDLE)(LONG_PTR)(LONG)STD_ERROR_HANDLE, Self, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS), TRUE, KEPT);
    CloseHandle(Copy);
    EXPECT(CloseHandle((HANDLE)(LONG_PTR)(LONG)STD_ERROR_HANDLE), TRUE, KEPT);
    EXPECT(GetHandleInformation(Event, &Flags), FALSE, ERROR_INVALID_HANDLE);
    SetStdHandle(STD_ERROR_HANDLE, Standard);
}

static void
TestTape(void)
{
    HANDLE Bad = (HANDLE)0x1234568, File;
    UCHAR Info[64];
    DWORD Size, a = 1, b = 2, c = 3;

    File = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    EXPECT(PrepareTape(Bad, TAPE_LOAD, FALSE), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(GetTapeStatus(Bad), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(EraseTape(Bad, TAPE_ERASE_LONG, FALSE), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(CreateTapePartition(Bad, 0, 1, 1), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(WriteTapemark(Bad, TAPE_FILEMARKS, 1, FALSE), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(SetTapePosition(Bad, TAPE_REWIND, 0, 0, 0, FALSE), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(GetTapePosition(Bad, TAPE_ABSOLUTE_POSITION, &a, &b, &c), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    trace("position %lu %lu %lu\n", a, b, c);
    EXPECT(GetTapeStatus(File), ERROR_INVALID_FUNCTION, ERROR_INVALID_FUNCTION);
    EXPECT(PrepareTape(File, TAPE_LOAD, FALSE), ERROR_INVALID_FUNCTION, ERROR_INVALID_FUNCTION);

    Size = 1;
    EXPECT(GetTapeParameters(Bad, GET_TAPE_MEDIA_INFORMATION, &Size, Info), ERROR_MORE_DATA, KEPT);
    ok(Size == sizeof(TAPE_GET_MEDIA_PARAMETERS), "size %lu\n", Size);
    Size = 1;
    EXPECT(GetTapeParameters(Bad, GET_TAPE_DRIVE_INFORMATION, &Size, Info), ERROR_MORE_DATA, KEPT);
    ok(Size == sizeof(TAPE_GET_DRIVE_PARAMETERS), "size %lu\n", Size);
    EXPECT(GetTapeParameters(Bad, GET_TAPE_DRIVE_INFORMATION, &Size, Info), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(GetTapeParameters(Bad, 2, &Size, Info), ERROR_INVALID_FUNCTION, KEPT);
    EXPECT(SetTapeParameters(Bad, SET_TAPE_DRIVE_INFORMATION, Info), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(SetTapeParameters(Bad, SET_TAPE_MEDIA_INFORMATION, Info), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(SetTapeParameters(Bad, 2, Info), ERROR_INVALID_FUNCTION, KEPT);
    CloseHandle(File);
}

static void
TestPower(void)
{
    SYSTEM_POWER_STATUS Status;
    HANDLE File = CreateFileA("NUL", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    BOOL On = 5;

    EXPECT(GetSystemPowerStatus(&Status), TRUE, KEPT);
    trace("AC %u, battery %u, percent %u, flag %u, life %lx, full %lx\n", Status.ACLineStatus, Status.BatteryFlag,
          Status.BatteryLifePercent, Status.SystemStatusFlag, Status.BatteryLifeTime, Status.BatteryFullLifeTime);
    EXPECT(IsSystemResumeAutomatic(), FALSE, KEPT);
    EXPECT(GetDevicePowerState((HANDLE)0x1234568, &On), FALSE, ERROR_INVALID_HANDLE);
    ok(On == 5, "on %d\n", On);
    EXPECT(GetDevicePowerState(File, &On), FALSE, ERROR_INVALID_FUNCTION);
    ok(On == 5, "on %d\n", On);
    EXPECT(RequestWakeupLatency(LT_DONT_CARE), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(RequestWakeupLatency(3), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(RequestDeviceWakeup(File), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(RequestDeviceWakeup(NULL), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(CancelDeviceWakeupRequest(File), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(SetMessageWaitingIndicator(File, 1), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(SetMessageWaitingIndicator(NULL, 1), FALSE, ERROR_INVALID_FUNCTION);
    EXPECT(SetThreadExecutionState(ES_CONTINUOUS), ES_CONTINUOUS, KEPT);
    EXPECT(SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED), ES_CONTINUOUS, KEPT);
    EXPECT(SetThreadExecutionState(ES_CONTINUOUS), ES_CONTINUOUS | ES_SYSTEM_REQUIRED, KEPT);
    EXPECT(SetThreadExecutionState(0x100), 0, ERROR_INVALID_PARAMETER);
    EXPECT(PowerSetRequest((HANDLE)0x1234568, PowerRequestSystemRequired), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(PowerClearRequest((HANDLE)0x1234568, PowerRequestSystemRequired), FALSE, ERROR_INVALID_HANDLE);
    CloseHandle(File);
    File = CreateFileA("\\\\.\\PhysicalDrive0", FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("no disk, error %lu\n", GetLastError());
        return;
    }
    EXPECT(GetDevicePowerState(File, &On), TRUE, KEPT);
    ok(On == TRUE, "on %d\n", On);
    CloseHandle(File);
}

static LONG WINAPI
CountOutput(PEXCEPTION_POINTERS Pointers)
{
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;
    static ULONG Order;

    if (Record->ExceptionCode == (DWORD)DBG_PRINTEXCEPTION_WIDE_C)
    {
        ok(Order == 0 && Record->NumberParameters == 4, "order %lu, %lu parameters\n", Order, Record->NumberParameters);
        ok(Record->ExceptionInformation[0] == 3 && !wcscmp((PWSTR)Record->ExceptionInformation[1], L"ab"),
           "length %Iu\n", (size_t)Record->ExceptionInformation[0]);
        ok(Record->ExceptionInformation[2] == 3 && !strcmp((PSTR)Record->ExceptionInformation[3], "ab"), "length %Iu\n",
           (size_t)Record->ExceptionInformation[2]);
        Order = 1;
    }
    else if (Record->ExceptionCode == (DWORD)DBG_PRINTEXCEPTION_C)
    {
        ok(Record->NumberParameters == 2 && Record->ExceptionInformation[0] == 3 &&
           !strcmp((PSTR)Record->ExceptionInformation[1], Order == 1 ? "ab" : "cd"), "order %lu, length %Iu\n",
           Order, (size_t)Record->ExceptionInformation[0]);
        Order++;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void
TestDebugger(void)
{
    HANDLE Bad = (HANDLE)0x1234568;
    PVOID Handler;
    DEBUG_EVENT Event;
    BOOL Present = 5;

    EXPECT(IsDebuggerPresent(), FALSE, KEPT);
    EXPECT(CheckRemoteDebuggerPresent(GetCurrentProcess(), &Present), TRUE, KEPT);
    ok(Present == FALSE, "present %d\n", Present);
    EXPECT(CheckRemoteDebuggerPresent(NULL, &Present), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CheckRemoteDebuggerPresent(GetCurrentProcess(), NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(CheckRemoteDebuggerPresent(Bad, &Present), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(DebugBreakProcess(Bad), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(DebugActiveProcess(0x7ffffff0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(DebugActiveProcessStop(0x7ffffff0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(DebugActiveProcess(GetCurrentProcessId()), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(DebugSetProcessKillOnExit(TRUE), TRUE, KEPT);
    EXPECT(WaitForDebugEvent(&Event, 0), FALSE, ERROR_SEM_TIMEOUT);
    EXPECT(WaitForDebugEventEx(&Event, 0), FALSE, ERROR_SEM_TIMEOUT);
    EXPECT(ContinueDebugEvent(1, 2, DBG_CONTINUE), FALSE, ERROR_INVALID_PARAMETER);

    Handler = AddVectoredExceptionHandler(1, CountOutput);
    SetLastError(0xdeadbeef);
    OutputDebugStringW(L"ab");
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    OutputDebugStringA("cd");
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    RemoveVectoredExceptionHandler(Handler);
    OutputDebugStringA(NULL);
    OutputDebugStringW(NULL);
}

START_TEST(HandleFunctions)
{
    TestHandles();
    TestTape();
    TestPower();
    TestDebugger();
}
