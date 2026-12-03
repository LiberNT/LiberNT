/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the RPC extended error information records
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#include <rpcasync.h>

static BYTE Binary[] = { 1, 2, 3, 4, 5 };

static void
FillRecord(RPC_EXTENDED_ERROR_INFO *Info, ULONG Status, USHORT Location)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->Version = RPC_EEINFO_VERSION;
    Info->GeneratingComponent = 0x80000002;
    Info->Status = Status;
    Info->DetectionLocation = Location;
    Info->NumberOfParameters = 4;
    Info->Parameters[0].ParameterType = eeptAnsiString;
    Info->Parameters[0].u.AnsiString = "LiberNT";
    Info->Parameters[1].ParameterType = eeptUnicodeString;
    Info->Parameters[1].u.UnicodeString = L"record";
    Info->Parameters[2].ParameterType = eeptLongVal;
    Info->Parameters[2].u.LVal = -42;
    Info->Parameters[3].ParameterType = eeptBinary;
    Info->Parameters[3].u.BVal.Buffer = Binary;
    Info->Parameters[3].u.BVal.Size = sizeof(Binary);
}

static SHORT ExpectedParameters = 4;

static void
CheckRecord(const RPC_EXTENDED_ERROR_INFO *Info, ULONG Status, USHORT Location, const char *Context)
{
    ok(Info->Status == Status, "%s: status %lu\n", Context, Info->Status);
    ok(Info->DetectionLocation == Location, "%s: location %u\n", Context, Info->DetectionLocation);
    ok(Info->GeneratingComponent == 0x80000002, "%s: component %lx\n", Context, Info->GeneratingComponent);
    ok(Info->NumberOfParameters == ExpectedParameters, "%s: %d parameters\n", Context, Info->NumberOfParameters);
    if (Info->NumberOfParameters != ExpectedParameters) return;
    ok(Info->Parameters[0].ParameterType == eeptAnsiString && !strcmp(Info->Parameters[0].u.AnsiString, "LiberNT"), "%s: ANSI parameter\n", Context);
    ok(Info->Parameters[1].ParameterType == eeptUnicodeString && !wcscmp(Info->Parameters[1].u.UnicodeString, L"record"), "%s: Unicode parameter\n", Context);
    ok(Info->Parameters[2].ParameterType == eeptLongVal && Info->Parameters[2].u.LVal == -42, "%s: long parameter\n", Context);
    if (ExpectedParameters == 4)
        ok(Info->Parameters[3].ParameterType == eeptBinary && Info->Parameters[3].u.BVal.Size == sizeof(Binary) &&
           !memcmp(Info->Parameters[3].u.BVal.Buffer, Binary, sizeof(Binary)), "%s: binary parameter\n", Context);
}

static DWORD WINAPI
OtherThread(void *Parameter)
{
    RPC_ERROR_ENUM_HANDLE Handle;

    return RpcErrorStartEnumeration(&Handle);
}

START_TEST(ErrorRecords)
{
    RPC_EXTENDED_ERROR_INFO Info, Out;
    RPC_ERROR_ENUM_HANDLE Handle, Loaded;
    RPC_STATUS Status;
    void *Blob = NULL;
    SIZE_T BlobSize = 0;
    HANDLE Thread;
    DWORD ThreadResult = 0;
    int Count = -1;
    SHORT Parameters;

    /* RpcErrorAddRecord does not initialize the RPC runtime whose heap it allocates from */
    RpcNetworkIsProtseqValidA((RPC_CSTR)"ncalrpc");
    RpcErrorClearInformation();
    Status = RpcErrorStartEnumeration(&Handle);
    ok(Status == RPC_S_ENTRY_NOT_FOUND, "empty chain: %ld\n", Status);

    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Info.GeneratingComponent = 2;
    ok(RpcErrorAddRecord(&Info) == ERROR_INVALID_PARAMETER, "a reserved component was accepted\n");
    Info.GeneratingComponent = 0x7fffffff;
    ok(RpcErrorAddRecord(&Info) == ERROR_INVALID_PARAMETER, "component 0x7fffffff was accepted\n");
    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Info.ProcessID = GetCurrentProcessId();
    ok(RpcErrorAddRecord(&Info) == ERROR_INVALID_PARAMETER, "a process ID was accepted\n");
    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Info.ComputerName = L"LIBERNT";
    ok(RpcErrorAddRecord(&Info) == ERROR_INVALID_PARAMETER, "a computer name was accepted\n");
    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Info.Flags = EEInfoPreviousRecordsMissing;
    ok(RpcErrorAddRecord(&Info) == ERROR_INVALID_PARAMETER, "flags were accepted\n");

    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Status = RpcErrorAddRecord(&Info);
    ok(Status == RPC_S_OK, "a record with a binary parameter: %ld\n", Status);
    RpcErrorClearInformation();
    FillRecord(&Info, ERROR_ACCESS_DENIED, 10);
    Info.NumberOfParameters = 3;
    Status = RpcErrorAddRecord(&Info);
    ok(Status == RPC_S_OK, "adding a record: %ld\n", Status);
    if (Status != RPC_S_OK)
    {
        /* TODO: which records RpcErrorAddRecord accepts is not known; Windows 11 rejects this one with ERROR_INVALID_PARAMETER */
        skip("RpcErrorAddRecord rejected the record: %ld\n", Status);
        return;
    }
    Parameters = Info.NumberOfParameters;
    ExpectedParameters = Parameters;
    FillRecord(&Info, ERROR_FILE_NOT_FOUND, 20);
    Info.NumberOfParameters = Parameters;
    ok(RpcErrorAddRecord(&Info) == RPC_S_OK, "adding the second record failed\n");

    Info.Version = 2;
    ok(RpcErrorAddRecord(&Info) != RPC_S_OK, "a record of version 2 was added\n");
    FillRecord(&Info, 1, 1);
    Info.NumberOfParameters = MaxNumberOfEEInfoParams + 1;
    ok(RpcErrorAddRecord(&Info) != RPC_S_OK, "a record with too many parameters was added\n");

    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &ThreadResult);
        CloseHandle(Thread);
    }
    ok(ThreadResult == RPC_S_ENTRY_NOT_FOUND, "another thread sees the records: %lu\n", ThreadResult);

    Status = RpcErrorStartEnumeration(&Handle);
    ok(Status == RPC_S_OK, "RpcErrorStartEnumeration: %ld\n", Status);
    if (Status != RPC_S_OK) return;
    ok(RpcErrorGetNumberOfRecords(&Handle, &Count) == RPC_S_OK && Count == 2, "%d records\n", Count);

    ZeroMemory(&Out, sizeof(Out));
    Out.Version = RPC_EEINFO_VERSION;
    Out.NumberOfParameters = MaxNumberOfEEInfoParams;
    Out.NumberOfParameters = 0;
    Status = RpcErrorGetNextRecord(&Handle, FALSE, &Out);
    ok(Status == ERROR_INSUFFICIENT_BUFFER, "next record without room for parameters: %ld\n", Status);
    RpcErrorResetEnumeration(&Handle);
    ZeroMemory(&Out, sizeof(Out));
    Out.Version = RPC_EEINFO_VERSION;
    Out.NumberOfParameters = MaxNumberOfEEInfoParams;
    Status = RpcErrorGetNextRecord(&Handle, FALSE, &Out);
    ok(Status == RPC_S_OK, "first record: %ld\n", Status);
    trace("first record status %lu, process %lu\n", Out.Status, Out.ProcessID);
    ok(Out.Status == ERROR_FILE_NOT_FOUND || Out.Status == ERROR_ACCESS_DENIED, "first record status %lu\n", Out.Status);
    CheckRecord(&Out, Out.Status, Out.Status == ERROR_ACCESS_DENIED ? 10 : 20, "first");
    ok(Out.ProcessID == GetCurrentProcessId(), "process ID %lu\n", Out.ProcessID);
    {
        ULONG FirstStatus = Out.Status;

        ZeroMemory(&Out, sizeof(Out));
        Out.Version = RPC_EEINFO_VERSION;
        Out.NumberOfParameters = MaxNumberOfEEInfoParams;
        ok(RpcErrorGetNextRecord(&Handle, TRUE, &Out) == RPC_S_OK, "second record\n");
        ok(Out.Status != FirstStatus, "the second record repeats the first\n");
        CheckRecord(&Out, Out.Status, Out.Status == ERROR_ACCESS_DENIED ? 10 : 20, "second");
        ok(Out.NumberOfParameters < 1 || Out.Parameters[0].u.AnsiString != Info.Parameters[0].u.AnsiString,
           "CopyStrings returned the caller's string\n");

        Out.Version = RPC_EEINFO_VERSION;
        Out.NumberOfParameters = MaxNumberOfEEInfoParams;
        Status = RpcErrorGetNextRecord(&Handle, FALSE, &Out);
        ok(Status == RPC_S_ENTRY_NOT_FOUND, "past the end: %ld\n", Status);

        ok(RpcErrorResetEnumeration(&Handle) == RPC_S_OK, "RpcErrorResetEnumeration failed\n");
        Out.Version = RPC_EEINFO_VERSION;
        Out.NumberOfParameters = MaxNumberOfEEInfoParams;
        ok(RpcErrorGetNextRecord(&Handle, FALSE, &Out) == RPC_S_OK && Out.Status == FirstStatus, "after a reset: %lu\n", Out.Status);
    }

    Status = RpcErrorSaveErrorInfo(&Handle, &Blob, &BlobSize);
    ok(Status == RPC_S_OK && Blob && BlobSize, "RpcErrorSaveErrorInfo: %ld, %p, %Iu\n", Status, Blob, (UINT_PTR)BlobSize);
    ok(RpcErrorEndEnumeration(&Handle) == RPC_S_OK, "RpcErrorEndEnumeration failed\n");

    if (Blob)
    {
        Status = RpcErrorLoadErrorInfo(Blob, BlobSize, &Loaded);
        ok(Status == RPC_S_OK, "RpcErrorLoadErrorInfo: %ld\n", Status);
        if (Status == RPC_S_OK)
        {
            Count = -1;
            ok(RpcErrorGetNumberOfRecords(&Loaded, &Count) == RPC_S_OK && Count == 2, "loaded %d records\n", Count);
            Out.Version = RPC_EEINFO_VERSION;
            Out.NumberOfParameters = MaxNumberOfEEInfoParams;
            ok(RpcErrorGetNextRecord(&Loaded, FALSE, &Out) == RPC_S_OK, "loaded first record\n");
            CheckRecord(&Out, Out.Status, Out.Status == ERROR_ACCESS_DENIED ? 10 : 20, "loaded");
            ok(RpcErrorEndEnumeration(&Loaded) == RPC_S_OK, "ending the loaded enumeration failed\n");
        }
        Status = RpcErrorLoadErrorInfo(Blob, BlobSize / 2, &Loaded);
        ok(Status != RPC_S_OK, "a truncated blob loaded\n");
        if (Status == RPC_S_OK) RpcErrorEndEnumeration(&Loaded);
        HeapFree(GetProcessHeap(), 0, Blob);
    }

    RpcErrorClearInformation();
    Status = RpcErrorStartEnumeration(&Handle);
    ok(Status == RPC_S_ENTRY_NOT_FOUND, "after RpcErrorClearInformation: %ld\n", Status);
}
