/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Read and write a HID report with fewer fields than its descriptor names usages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <hidsdi.h>

#define REPORT_LENGTH 4
#define FIRST_VALUE 0x30

/* What hidparse.sys makes of a descriptor, as hid.dll gets it */
#pragma pack(push, 1)
typedef struct
{
    USHORT UsagePage;
    UCHAR ReportId, StartBit;
    USHORT BitSize, ReportCount, StartByte, TotalBits;
    ULONG BitField;
    USHORT EndByte, LinkCollection, LinkUsagePage, LinkUsage;
    ULONG Flags, Padding[8];
    USHORT UsageMin, UsageMax, StringMin, StringMax, DesignatorMin, DesignatorMax, DataIndexMin, DataIndexMax, NullValue, Unknown;
    LONG LogicalMin, LogicalMax, PhysicalMin, PhysicalMax, Units, UnitsExp;
} FIELD;

static struct
{
    CHAR Magic[8];
    USHORT Usage, UsagePage, Unknown[2];
    USHORT InputStart, InputCount, InputEnd, InputLength;
    USHORT OutputStart, OutputCount, OutputEnd, OutputLength;
    USHORT FeatureStart, FeatureCount, FeatureEnd, FeatureLength;
    USHORT CapsSize, Nodes;
    FIELD Fields[2];
    USHORT Node[8];
} Data;
#pragma pack(pop)

static PHIDP_PREPARSED_DATA Prep = (PHIDP_PREPARSED_DATA)&Data;
static PUCHAR Report;
static DWORD Exception;

/* 8 buttons in the second byte, and two values behind them. More of both may be named. */
static void
Describe(USHORT Buttons, USHORT Values)
{
    ZeroMemory(&Data, sizeof(Data));
    CopyMemory(Data.Magic, "HidP KDR", 8);
    Data.Usage = 5;
    Data.UsagePage = HID_USAGE_PAGE_GENERIC;
    Data.InputCount = Data.InputEnd = Data.OutputStart = Data.OutputEnd = Data.FeatureStart = Data.FeatureEnd = 2;
    Data.InputLength = REPORT_LENGTH;
    Data.CapsSize = sizeof(Data.Fields);
    Data.Nodes = 1;
    Data.Node[0] = 5;
    Data.Node[1] = HID_USAGE_PAGE_GENERIC;
    Data.Node[6] = 1;

    Data.Fields[0].UsagePage = HID_USAGE_PAGE_BUTTON;
    Data.Fields[0].BitSize = 1;
    Data.Fields[0].ReportCount = Data.Fields[0].TotalBits = 8;
    Data.Fields[0].StartByte = 1;
    Data.Fields[0].EndByte = 2;
    Data.Fields[0].BitField = 2;
    Data.Fields[0].Flags = 0x1c;
    Data.Fields[0].UsageMin = 1;
    Data.Fields[0].UsageMax = Buttons;
    Data.Fields[0].DataIndexMax = Buttons - 1;

    Data.Fields[1].UsagePage = HID_USAGE_PAGE_GENERIC;
    Data.Fields[1].BitSize = 8;
    Data.Fields[1].ReportCount = 2;
    Data.Fields[1].TotalBits = 16;
    Data.Fields[1].StartByte = 2;
    Data.Fields[1].EndByte = 4;
    Data.Fields[1].BitField = 2;
    Data.Fields[1].Flags = 0x18;
    Data.Fields[1].UsageMin = FIRST_VALUE;
    Data.Fields[1].UsageMax = FIRST_VALUE + Values - 1;
    Data.Fields[1].DataIndexMin = Buttons;
    Data.Fields[1].DataIndexMax = Buttons + Values - 1;
    Data.Fields[1].LogicalMax = 255;
}

static void
Fill(UCHAR Buttons, UCHAR First, UCHAR Second)
{
    Report[0] = 0;
    Report[1] = Buttons;
    Report[2] = First;
    Report[3] = Second;
}

static LONG CALLBACK
OnException(PEXCEPTION_POINTERS Pointers)
{
    Exception = Pointers->ExceptionRecord->ExceptionCode;
    ExitThread(0);
    return EXCEPTION_CONTINUE_SEARCH;
}

#define CHECK_REPORT(b, f, s) \
    ok(Report[1] == (b) && Report[2] == (f) && Report[3] == (s), "%lu buttons: the report is %02x %02x %02x\n", Buttons, Report[1], Report[2], Report[3])

static DWORD CALLBACK
ReadButtons(PVOID Parameter)
{
    ULONG Buttons = PtrToUlong(Parameter), Length, i;
    USAGE_AND_PAGE Both[32];
    USAGE Usages[32];
    NTSTATUS Status;

    Fill(0xff, 0xff, 0xff);
    Length = _countof(Usages);
    Status = HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, Usages, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS, "%lu buttons: HidP_GetUsages returned %08lx\n", Buttons, Status);
    ok(Length == 8, "%lu buttons: HidP_GetUsages found %lu\n", Buttons, Length);
    for (i = 0; i < min(Length, 8); i++)
        ok(Usages[i] == i + 1, "%lu buttons: usage %lu is %u\n", Buttons, i, Usages[i]);

    Length = _countof(Both);
    Status = HidP_GetUsagesEx(HidP_Input, 0, Both, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS, "%lu buttons: HidP_GetUsagesEx returned %08lx\n", Buttons, Status);
    ok(Length == 8, "%lu buttons: HidP_GetUsagesEx found %lu\n", Buttons, Length);

    ok(HidP_MaxUsageListLength(HidP_Input, HID_USAGE_PAGE_BUTTON, Prep) == 8, "%lu buttons: another list length\n", Buttons);
    return 1;
}

static DWORD CALLBACK
ReadData(PVOID Parameter)
{
    ULONG Buttons = PtrToUlong(Parameter), Length, i;
    HIDP_DATA List[32];
    NTSTATUS Status;

    Fill(0xff, 0x12, 0x34);
    Length = _countof(List);
    Status = HidP_GetData(HidP_Input, List, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS, "%lu buttons: HidP_GetData returned %08lx\n", Buttons, Status);
    ok(Length == 10, "%lu buttons: HidP_GetData found %lu\n", Buttons, Length);
    if (Length == 10)
    {
        for (i = 0; i < 8; i++)
            ok(List[i].DataIndex == i && List[i].On, "%lu buttons: item %lu has index %u\n", Buttons, i, List[i].DataIndex);
        ok(List[8].DataIndex == Buttons && List[8].RawValue == 0x12, "%lu buttons: index %u, value %lx\n", Buttons, List[8].DataIndex, List[8].RawValue);
        ok(List[9].DataIndex == Buttons + 1 && List[9].RawValue == 0x34, "%lu buttons: index %u, value %lx\n", Buttons, List[9].DataIndex, List[9].RawValue);
    }
    ok(HidP_MaxDataListLength(HidP_Input, Prep) == 10, "%lu buttons: another list length\n", Buttons);
    return 1;
}

static DWORD CALLBACK
WriteButtons(PVOID Parameter)
{
    ULONG Buttons = PtrToUlong(Parameter), Length;
    const BOOL Outside = Buttons > 24;
    HIDP_DATA Item;
    USAGE Usage[2];
    NTSTATUS Status;

    Fill(0, 0, 0);
    Usage[0] = 8;
    Length = 1;
    Status = HidP_SetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, Usage, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS && Length == 1, "%lu buttons: HidP_SetUsages returned %08lx and %lu\n", Buttons, Status, Length);
    CHECK_REPORT(0x80, 0, 0);

    if (!Outside)
        return 1;

    /* The last button has no place in the report */
    Fill(0, 0, 0);
    Usage[0] = 1;
    Usage[1] = (USAGE)Buttons;
    Length = 2;
    Status = HidP_SetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, Usage, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_INVALID_REPORT_LENGTH, "%lu buttons: HidP_SetUsages returned %08lx\n", Buttons, Status);
    ok(Length == 1, "%lu buttons: HidP_SetUsages set %lu\n", Buttons, Length);
    CHECK_REPORT(1, 0, 0);

    Fill(0xff, 0xff, 0xff);
    Usage[0] = (USAGE)Buttons;
    Length = 1;
    Status = HidP_UnsetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, Usage, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_INVALID_REPORT_LENGTH && Length == 0, "%lu buttons: HidP_UnsetUsages returned %08lx and %lu\n", Buttons, Status, Length);
    CHECK_REPORT(0xff, 0xff, 0xff);

    Fill(0, 0, 0);
    ZeroMemory(&Item, sizeof(Item));
    Item.DataIndex = (USHORT)(Buttons - 1);
    Item.On = TRUE;
    Length = 1;
    Status = HidP_SetData(HidP_Input, &Item, &Length, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_INVALID_REPORT_LENGTH && Length == 0, "%lu buttons: HidP_SetData returned %08lx and %lu\n", Buttons, Status, Length);
    CHECK_REPORT(0, 0, 0);
    return 1;
}

static DWORD CALLBACK
UseValues(PVOID Parameter)
{
    ULONG Buttons = PtrToUlong(Parameter), Value = 0;
    NTSTATUS Status;

    Fill(0, 0x12, 0x34);
    Status = HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, FIRST_VALUE + 1, &Value, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS && Value == 0x34, "%lu buttons: HidP_GetUsageValue returned %08lx and %lx\n", Buttons, Status, Value);
    Status = HidP_SetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, FIRST_VALUE, 0x56, Prep, (PCHAR)Report, REPORT_LENGTH);
    ok(Status == HIDP_STATUS_SUCCESS, "%lu buttons: HidP_SetUsageValue returned %08lx\n", Buttons, Status);
    CHECK_REPORT(0, 0x56, 0x34);

    /* The last value has no place in the report */
    if (Data.Fields[1].UsageMax > FIRST_VALUE + 2)
    {
        Status = HidP_SetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, Data.Fields[1].UsageMax, 0x78, Prep, (PCHAR)Report, REPORT_LENGTH);
        ok(Status == HIDP_STATUS_SUCCESS, "%lu buttons: HidP_SetUsageValue returned %08lx\n", Buttons, Status);
        CHECK_REPORT(0, 0x56, 0x34);
    }
    return 1;
}

START_TEST(ReportFields)
{
    static const struct { PCSTR Name; LPTHREAD_START_ROUTINE Routine; } Tests[] =
    {
        { "reading buttons", ReadButtons }, { "reading data", ReadData }, { "writing buttons", WriteButtons }, { "values", UseValues }
    };
    static const USHORT Buttons[] = { 8, 24, 64, 4000 };
    SYSTEM_INFO System;
    PVOID Handler;
    ULONG i, k;
    DWORD Old;
    PUCHAR Pages;

    /* Nothing can be read or written behind the report */
    GetSystemInfo(&System);
    Pages = VirtualAlloc(NULL, 2 * System.dwPageSize, MEM_COMMIT, PAGE_READWRITE);
    VirtualProtect(Pages + System.dwPageSize, System.dwPageSize, PAGE_NOACCESS, &Old);
    Report = Pages + System.dwPageSize - REPORT_LENGTH;

    for (i = 0; i < _countof(Buttons); i++)
    {
        Describe(Buttons[i], Buttons[i] == 8 ? 2 : 4);
        for (k = 0; k < _countof(Tests); k++)
        {
            HANDLE Thread;

            Exception = 0;
            Handler = AddVectoredExceptionHandler(1, OnException);
            Thread = CreateThread(NULL, 0, Tests[k].Routine, UlongToPtr(Buttons[i]), 0, NULL);
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
            RemoveVectoredExceptionHandler(Handler);
            ok(!Exception, "%u buttons, %s: exception %08lx\n", Buttons[i], Tests[k].Name, Exception);
        }
    }
    VirtualFree(Pages, 0, MEM_RELEASE);
}
