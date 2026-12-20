/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional-output handling of RtlUnicodeStringPrintfEx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wdm.h>
#include <ntstrsafe.h>
#include <hostrt.h>
#include <pseh/pseh2.h>

#define CALL_PRINTFEX(Status, Destination, Remaining, Flags, ...) \
    do \
    { \
        Status = STATUS_UNSUCCESSFUL; \
        _SEH2_TRY \
        { \
            Status = RtlUnicodeStringPrintfEx(Destination, Remaining, Flags, __VA_ARGS__); \
        } \
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) \
        { \
            Status = _SEH2_GetExceptionCode(); \
        } \
        _SEH2_END; \
    } while (0)

static VOID InitEmptyString(PUNICODE_STRING String, PWSTR Buffer, USHORT MaximumLength)
{
    String->Length = 0;
    String->MaximumLength = MaximumLength;
    String->Buffer = Buffer;
}

static VOID TestNullRemainingString(VOID)
{
    WCHAR Buffer[12];
    UNICODE_STRING Destination;
    NTSTATUS Status;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));

    CALL_PRINTFEX(Status, &Destination, NULL, STRSAFE_IGNORE_NULLS, L"%d %d", 1, 2);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(RtlCompareMemory(Buffer, L"1 2", sizeof(L"1 2")) == sizeof(L"1 2"));
    HOST_CHECK(Destination.Length == 3 * sizeof(WCHAR));
    HOST_CHECK(Destination.MaximumLength == sizeof(Buffer));

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));

    CALL_PRINTFEX(Status, &Destination, NULL, STRSAFE_IGNORE_NULLS, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(Buffer[0] == L'\0');
}

static VOID TestNullDestinationString(VOID)
{
    UNICODE_STRING Remaining;
    UNICODE_STRING Initial;
    NTSTATUS Status;

    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    CALL_PRINTFEX(Status, NULL, &Remaining, STRSAFE_IGNORE_NULLS, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Remaining.Buffer == NULL);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == 0);

    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    Initial = Remaining;
    CALL_PRINTFEX(Status, NULL, &Remaining, STRSAFE_IGNORE_NULLS, L"x");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(RtlCompareMemory(&Remaining, &Initial, sizeof(Remaining)) == sizeof(Remaining));
}

static VOID TestRemainingStringResult(VOID)
{
    WCHAR Buffer[12];
    UNICODE_STRING Destination;
    UNICODE_STRING Remaining;
    NTSTATUS Status;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    RtlZeroMemory(&Remaining, sizeof(Remaining));
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));

    CALL_PRINTFEX(Status, &Destination, &Remaining, 0, L"12345");
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 5 * sizeof(WCHAR));
    HOST_CHECK(Remaining.Buffer == Buffer + 5);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == 7 * sizeof(WCHAR));

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    RtlZeroMemory(&Remaining, sizeof(Remaining));
    InitEmptyString(&Destination, Buffer, 4 * sizeof(WCHAR));

    CALL_PRINTFEX(Status, &Destination, &Remaining, 0, L"12345678");
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 4 * sizeof(WCHAR));
    HOST_CHECK(Remaining.Buffer == Buffer + 4);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == 0);
}

static VOID TestInvalidInput(VOID)
{
    WCHAR Buffer[4];
    UNICODE_STRING Destination;
    UNICODE_STRING Remaining;
    UNICODE_STRING InitialRemaining;
    NTSTATUS Status;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    Destination.Length = 1;
    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    InitialRemaining = Remaining;

    CALL_PRINTFEX(Status, &Destination, &Remaining, 0, L"x");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 1);
    HOST_CHECK(RtlCompareMemory(&Remaining, &InitialRemaining, sizeof(Remaining)) == sizeof(Remaining));

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    InitialRemaining = Remaining;

    CALL_PRINTFEX(Status, &Destination, &Remaining, 0, NULL);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(RtlCompareMemory(&Remaining, &InitialRemaining, sizeof(Remaining)) == sizeof(Remaining));
}

static BOOLEAN BytesAre(const VOID *Buffer, UCHAR Value, SIZE_T Length)
{
    const UCHAR *Bytes = Buffer;
    SIZE_T Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Bytes[Index] != Value)
            return FALSE;
    }

    return TRUE;
}

static VOID TestUnknownFlag(VOID)
{
    WCHAR Buffer[4];
    UNICODE_STRING Destination;
    UNICODE_STRING Remaining;
    UNICODE_STRING InitialRemaining;
    NTSTATUS Status;
    ULONG Flags = 0x80000000u | STRSAFE_FILL_ON_FAILURE | 0x41;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    Destination.Length = 1;
    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    InitialRemaining = Remaining;

    CALL_PRINTFEX(Status, &Destination, &Remaining, Flags, L"x");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 1);
    HOST_CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));
    HOST_CHECK(RtlCompareMemory(&Remaining, &InitialRemaining, sizeof(Remaining)) == sizeof(Remaining));

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    Destination.Length = 2 * sizeof(WCHAR);
    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    InitialRemaining = Remaining;

    CALL_PRINTFEX(Status, &Destination, &Remaining, Flags, L"x");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(BytesAre(Buffer, 0x41, sizeof(Buffer)));
    HOST_CHECK(RtlCompareMemory(&Remaining, &InitialRemaining, sizeof(Remaining)) == sizeof(Remaining));

    RtlFillMemory(Buffer, sizeof(Buffer), 0xAA);
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    Destination.Length = 2 * sizeof(WCHAR);
    RtlFillMemory(&Remaining, sizeof(Remaining), 0xAA);
    InitialRemaining = Remaining;

    CALL_PRINTFEX(Status, &Destination, &Remaining, 0x80000000u, L"x");
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(BytesAre(Buffer, 0xAA, sizeof(Buffer)));
    HOST_CHECK(RtlCompareMemory(&Remaining, &InitialRemaining, sizeof(Remaining)) == sizeof(Remaining));
}

static VOID TestFailureFlags(VOID)
{
    WCHAR Buffer[4];
    UNICODE_STRING Destination;
    UNICODE_STRING Remaining;
    NTSTATUS Status;

    RtlZeroMemory(&Remaining, sizeof(Remaining));
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    CALL_PRINTFEX(Status, &Destination, &Remaining, STRSAFE_ZERO_LENGTH_ON_FAILURE, L"12345678");
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(Remaining.Buffer == Buffer);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == sizeof(Buffer));

    RtlZeroMemory(&Remaining, sizeof(Remaining));
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    CALL_PRINTFEX(Status, &Destination, &Remaining, STRSAFE_FILL_ON_FAILURE | 0x41, L"12345678");
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(Remaining.Buffer == Buffer);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == sizeof(Buffer));
    HOST_CHECK(BytesAre(Buffer, 0x41, sizeof(Buffer)));

    RtlZeroMemory(&Remaining, sizeof(Remaining));
    InitEmptyString(&Destination, Buffer, sizeof(Buffer));
    CALL_PRINTFEX(Status, &Destination, &Remaining, STRSAFE_NO_TRUNCATION, L"12345678");
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "Status=0x%08lx", (unsigned long)Status);
    HOST_CHECK(Destination.Length == 0);
    HOST_CHECK(Remaining.Buffer == Buffer);
    HOST_CHECK(Remaining.Length == 0);
    HOST_CHECK(Remaining.MaximumLength == sizeof(Buffer));
}

int main(void)
{
    TestNullRemainingString();
    TestNullDestinationString();
    TestRemainingStringResult();
    TestInvalidInput();
    TestUnknownFlag();
    TestFailureFlags();
    return HOST_CHECK_DONE();
}
