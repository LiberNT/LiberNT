/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RegWriteDisplaySettings returns the status of the registry writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int LONG, BOOL, NTSTATUS;
typedef unsigned int ULONG, DWORD;
typedef unsigned short WORD;
typedef void *HKEY, *PVOID;
typedef unsigned int *PULONG;
typedef const wchar_t *PCWSTR;
typedef struct { const wchar_t *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { LONG x, y; } POINTL;
typedef struct _DEVMODEW
{
    DWORD dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
    DWORD dmPanningWidth, dmPanningHeight, dmDisplayOrientation, dmDisplayFixedOutput;
    POINTL dmPosition;
} DEVMODEW, *PDEVMODEW;
#define NTAPI
#define STATUS_SUCCESS 0
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define REG_DWORD 4
#define NT_SUCCESS(s) ((s) >= 0)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define C_ASSERT(e) typedef char CAssert[(e) ? 1 : -1]
#define ERR(...)
static int Checks, Failures;
#define CHECK(c) do { Checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); Failures++; } } while (0)

#define VALUES 11
static const wchar_t *Name[VALUES];
static DWORD Value[VALUES];
static BOOL Present[VALUES];
static int Writes, FailAt;
static int BadRead;
static NTSTATUS BadStatus;
static ULONG BadSize;
static int Slot(PCWSTR Wanted)
{
    int i;
    for (i = 0; i < VALUES && Name[i]; i++)
        if (!wcscmp(Name[i], Wanted))
            return i;
    if (i == VALUES)
    {
        CHECK(!"a free value slot");
        exit(1);
    }
    Name[i] = Wanted;
    return i;
}
static NTSTATUS RegQueryValue(HKEY Key, PCWSTR Wanted, ULONG Type, PVOID Data, PULONG Size)
{
    int i = Slot(Wanted);
    CHECK(Type == REG_DWORD && *Size == sizeof(DWORD));
    if (i == BadRead && BadStatus)
    {
        *Size = 0;
        return BadStatus;
    }
    if (!Present[i])
    {
        *Size = 0;
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    *Size = i == BadRead ? BadSize : sizeof(DWORD);
    memcpy(Data, &Value[i], *Size);
    return STATUS_SUCCESS;
}
static BOOL RegReadDWORD(HKEY Key, PCWSTR Wanted, DWORD *Data)
{
    ULONG Size = sizeof(DWORD);
    return NT_SUCCESS(RegQueryValue(Key, Wanted, REG_DWORD, Data, &Size));
}
static NTSTATUS RegWriteDWORD(HKEY Key, PCWSTR Wanted, DWORD Data)
{
    int i = Slot(Wanted);
    if (++Writes == FailAt)
        return -1;
    Value[i] = Data;
    Present[i] = 1;
    return 0;
}
static void RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source) { String->Buffer = Source; }
static NTSTATUS ZwDeleteValueKey(HKEY Key, PUNICODE_STRING Wanted)
{
    Present[Slot(Wanted->Buffer)] = 0;
    return 0;
}
#include "display_settings_writer_code.h"

static void Reset(BOOL Stored, int Fail)
{
    int i;
    memset(Name, 0, sizeof(Name));
    for (i = 0; i < VALUES; i++)
    {
        Value[i] = 100 + i;
        Present[i] = Stored;
    }
    Writes = 0;
    FailAt = Fail;
    BadRead = -1;
    BadStatus = STATUS_SUCCESS;
    BadSize = sizeof(DWORD);
}

static void TestUnreadableValue(PDEVMODEW Mode, NTSTATUS Query, ULONG Size, NTSTATUS Expected)
{
    NTSTATUS Status;
    int Bad, i;

    for (Bad = 0; Bad < VALUES; Bad++)
    {
        Reset(1, 6);
        BadRead = Bad;
        BadStatus = Query;
        BadSize = Size;
        Status = RegWriteDisplaySettings(NULL, Mode);
        CHECK(Status == Expected);
        CHECK(Writes == 0);
        for (i = 0; i < VALUES; i++)
            CHECK(Present[i] && Value[i] == (DWORD)(100 + i));
    }
}

int main(void)
{
    DEVMODEW Mode = { 32, 1600, 768, 0, 60, 0, 0, 0, 0, { 0, 0 } };
    NTSTATUS Status;
    int i;

    Reset(1, 0);
    Status = RegWriteDisplaySettings(NULL, &Mode);
    CHECK(Status == 0);
    CHECK(Writes == VALUES);
    CHECK(Value[Slot(L"DefaultSettings.XResolution")] == 1600);
    CHECK(Value[Slot(L"DefaultSettings.YResolution")] == 768);

    Reset(1, 6);
    Status = RegWriteDisplaySettings(NULL, &Mode);
    CHECK(Status == -1);
    for (i = 0; i < VALUES; i++)
        CHECK(Name[i] && Present[i] && Value[i] == (DWORD)(100 + i));

    Reset(0, 4);
    Status = RegWriteDisplaySettings(NULL, &Mode);
    CHECK(Status == -1);
    for (i = 0; i < VALUES; i++)
        CHECK(Name[i] && !Present[i]);

    Reset(1, 1);
    Status = RegWriteDisplaySettings(NULL, &Mode);
    CHECK(Status == -1);
    CHECK(Writes == 1);
    for (i = 0; i < VALUES; i++)
        CHECK(Present[i] && Value[i] == (DWORD)(100 + i));

    TestUnreadableValue(&Mode, STATUS_INSUFFICIENT_RESOURCES, 0, STATUS_INSUFFICIENT_RESOURCES);
    TestUnreadableValue(&Mode, STATUS_OBJECT_TYPE_MISMATCH, 0, STATUS_OBJECT_TYPE_MISMATCH);
    TestUnreadableValue(&Mode, STATUS_SUCCESS, 1, STATUS_OBJECT_TYPE_MISMATCH);

    printf("display settings writer: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
