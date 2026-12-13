/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for FindFirst/FindNext/FindClosePrinterChangeNotification
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

#define SIGNAL_LIMIT 5000
#define TABLE_DWORD 1
#define TABLE_STRING 2
#define TABLE_DEVMODE 3
#define TABLE_SECURITYDESCRIPTOR 5

static WCHAR FormName[] = L"LiberNT notification form";

static HANDLE
OpenServer(void)
{
    PRINTER_DEFAULTSW Defaults = { NULL, NULL, SERVER_ALL_ACCESS };
    HANDLE Server = NULL;

    ok(OpenPrinterW(NULL, &Server, &Defaults), "OpenPrinterW failed with error %lu\n", GetLastError());
    return Server;
}

static void
AddTestForm(HANDLE Server)
{
    FORM_INFO_1W Form = { FORM_USER, FormName, { 100000, 200000 }, { 0, 0, 100000, 200000 } };

    ok(AddFormW(Server, 1, (PBYTE)&Form), "AddFormW failed with error %lu\n", GetLastError());
}

static void
SetTestForm(HANDLE Server)
{
    FORM_INFO_1W Form = { FORM_USER, FormName, { 110000, 210000 }, { 0, 0, 110000, 210000 } };

    ok(SetFormW(Server, FormName, 1, (PBYTE)&Form), "SetFormW failed with error %lu\n", GetLastError());
}

static void
DeleteTestForm(HANDLE Server)
{
    ok(DeleteFormW(Server, FormName), "DeleteFormW failed with error %lu\n", GetLastError());
}

static DWORD
NextChange(HANDLE Change)
{
    DWORD Flags = 0xDEADBEEF;

    ok_dec(WaitForSingleObject(Change, SIGNAL_LIMIT), WAIT_OBJECT_0);
    ok(FindNextPrinterChangeNotification(Change, &Flags, NULL, NULL), "FindNextPrinterChangeNotification failed with error %lu\n", GetLastError());
    return Flags;
}

static void
TestParameters(HANDLE Server)
{
    PRINTER_NOTIFY_OPTIONS Options = { 0 };
    HANDLE Change;
    DWORD Flags;

    SetLastError(0xDEADBEEF);
    Change = FindFirstPrinterChangeNotification(NULL, PRINTER_CHANGE_FORM, 0, NULL);
    ok_ptr(Change, INVALID_HANDLE_VALUE);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    Change = FindFirstPrinterChangeNotification(Server, 0, 0, NULL);
    ok_ptr(Change, INVALID_HANDLE_VALUE);
    ok_err(ERROR_INVALID_PARAMETER);

    Options.Version = 1;
    SetLastError(0xDEADBEEF);
    Change = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_FORM, 0, &Options);
    ok(Change != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());
    ok_int(FindClosePrinterChangeNotification(Change), TRUE);

    Flags = 0xDEADBEEF;
    SetLastError(0xDEADBEEF);
    ok_int(FindNextPrinterChangeNotification(NULL, &Flags, NULL, NULL), FALSE);
    ok_err(ERROR_INVALID_HANDLE);
    ok_hex(Flags, 0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(FindNextPrinterChangeNotification(INVALID_HANDLE_VALUE, &Flags, NULL, NULL), FALSE);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    ok_int(FindClosePrinterChangeNotification(NULL), FALSE);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    ok_int(FindClosePrinterChangeNotification(INVALID_HANDLE_VALUE), FALSE);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    ok_int(FreePrinterNotifyInfo(NULL), FALSE);
    ok_err(ERROR_INVALID_PARAMETER);
}

static void
TestServerForms(void)
{
    HANDLE Server = OpenServer();
    DWORD Needed = 0, Returned = 0;
    BYTE Buffer[512];

    AddTestForm(Server);

    SetLastError(0xDEADBEEF);
    ok_int(GetFormW(Server, FormName, 1, Buffer, sizeof(Buffer), &Needed), FALSE);
    ok_err(ERROR_INVALID_HANDLE);

    SetLastError(0xDEADBEEF);
    ok_int(EnumFormsW(Server, 1, NULL, 0, &Needed, &Returned), FALSE);
    ok_err(ERROR_INSUFFICIENT_BUFFER);

    DeleteTestForm(Server);
    ok_int(ClosePrinter(Server), TRUE);
}

static void
TestForms(HANDLE Server)
{
    PPRINTER_NOTIFY_INFO Info;
    HANDLE Change;
    DWORD Flags;

    Change = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_ADD_FORM | PRINTER_CHANGE_DELETE_FORM, 0, NULL);
    ok(Change != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());
    if (Change == INVALID_HANDLE_VALUE)
        return;

    ok_dec(WaitForSingleObject(Change, 0), WAIT_TIMEOUT);

    AddTestForm(Server);
    ok_dec(WaitForSingleObject(Change, SIGNAL_LIMIT), WAIT_OBJECT_0);
    ok_dec(WaitForSingleObject(Change, 0), WAIT_OBJECT_0);
    ok_hex(NextChange(Change), PRINTER_CHANGE_ADD_FORM);
    ok_dec(WaitForSingleObject(Change, 0), WAIT_TIMEOUT);

    Info = (PPRINTER_NOTIFY_INFO)(ULONG_PTR)0xDEADBEEF;
    Flags = 0xDEADBEEF;
    ok_int(FindNextPrinterChangeNotification(Change, &Flags, NULL, (PVOID *)&Info), TRUE);
    ok_hex(Flags, 0);
    ok_ptr(Info, NULL);

    SetTestForm(Server);
    ok_dec(WaitForSingleObject(Change, 0), WAIT_TIMEOUT);

    DeleteTestForm(Server);
    ok_hex(NextChange(Change), PRINTER_CHANGE_DELETE_FORM);

    AddTestForm(Server);
    DeleteTestForm(Server);
    ok_hex(NextChange(Change), PRINTER_CHANGE_ADD_FORM | PRINTER_CHANGE_DELETE_FORM);

    ok_int(FindNextPrinterChangeNotification(Change, NULL, NULL, NULL), TRUE);

    ok_int(FindClosePrinterChangeNotification(Change), TRUE);
    SetLastError(0xDEADBEEF);
    ok_int(FindClosePrinterChangeNotification(Change), FALSE);
    ok_err(ERROR_INVALID_HANDLE);
}

static void
TestFilter(HANDLE Server)
{
    HANDLE Other = OpenServer();
    HANDLE Added, Deleted, Second;

    Added = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_ADD_FORM, 0, NULL);
    ok(Added != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());

    SetLastError(0xDEADBEEF);
    Second = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_DELETE_FORM, 0, NULL);
    ok_ptr(Second, INVALID_HANDLE_VALUE);
    ok_err(ERROR_ALREADY_WAITING);

    Deleted = FindFirstPrinterChangeNotification(Other, PRINTER_CHANGE_DELETE_FORM, 0, NULL);
    ok(Deleted != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());

    AddTestForm(Server);
    ok_hex(NextChange(Added), PRINTER_CHANGE_ADD_FORM);
    ok_dec(WaitForSingleObject(Deleted, 0), WAIT_TIMEOUT);

    DeleteTestForm(Server);
    ok_hex(NextChange(Deleted), PRINTER_CHANGE_DELETE_FORM);
    ok_dec(WaitForSingleObject(Added, 0), WAIT_TIMEOUT);

    ok_int(FindClosePrinterChangeNotification(Added), TRUE);
    Added = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_ADD_FORM, 0, NULL);
    ok(Added != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());
    ok_int(FindClosePrinterChangeNotification(Added), TRUE);

    ok_int(ClosePrinter(Other), TRUE);
    SetLastError(0xDEADBEEF);
    ok_int(FindClosePrinterChangeNotification(Deleted), FALSE);
    ok_err(ERROR_INVALID_HANDLE);
}

static PPRINTER_NOTIFY_INFO_DATA
FindField(PPRINTER_NOTIFY_INFO Info, WORD Type, WORD Field)
{
    DWORD Index;

    for (Index = 0; Info && Index < Info->Count; Index++)
    {
        if (Info->aData[Index].Type == Type && Info->aData[Index].Field == Field)
            return &Info->aData[Index];
    }

    return NULL;
}

static void
TraceInfo(PPRINTER_NOTIFY_INFO Info)
{
    PPRINTER_NOTIFY_INFO_DATA Data;
    DWORD Index;

    trace("version %lu, flags %lx, count %lu\n", Info->Version, Info->Flags, Info->Count);
    for (Index = 0; Index < Info->Count; Index++)
    {
        Data = &Info->aData[Index];
        trace("  type %u field %x reserved %lx id %lu data %lx %lx\n", Data->Type, Data->Field, Data->Reserved, Data->Id, Data->NotifyData.adwData[0], Data->NotifyData.adwData[1]);
    }
}

static void
CheckString(PPRINTER_NOTIFY_INFO Info, WORD Type, WORD Field, DWORD Id, PCWSTR Expected)
{
    PPRINTER_NOTIFY_INFO_DATA Data = FindField(Info, Type, Field);

    ok(Data != NULL, "Type %u field %u is missing\n", Type, Field);
    if (!Data)
        return;

    if (Type == JOB_NOTIFY_TYPE)
        ok_dec(Data->Id, Id);
    ok_dec(Data->Reserved, TABLE_STRING);
    ok_dec(Data->NotifyData.Data.cbBuf, (wcslen(Expected) + 1) * sizeof(WCHAR));
    ok_wstr((PWSTR)Data->NotifyData.Data.pBuf, Expected);
}

static PPRINTER_NOTIFY_INFO
NextInfo(HANDLE Change, PVOID Options, DWORD Expected)
{
    PPRINTER_NOTIFY_INFO Info = NULL;
    DWORD Flags = 0xDEADBEEF;

    if (Expected)
        ok_dec(WaitForSingleObject(Change, SIGNAL_LIMIT), WAIT_OBJECT_0);
    ok(FindNextPrinterChangeNotification(Change, &Flags, Options, (PVOID *)&Info), "FindNextPrinterChangeNotification failed with error %lu\n", GetLastError());
    ok(Expected ? (Flags & Expected) == Expected : Flags == 0, "Flags %lx do not contain %lx\n", Flags, Expected);
    ok(Info != NULL, "No information returned\n");
    if (Info)
        TraceInfo(Info);
    return Info;
}

static void
TestServerRefresh(HANDLE Server)
{
    WORD Fields[] = { PRINTER_NOTIFY_FIELD_PRINTER_NAME };
    PRINTER_NOTIFY_OPTIONS_TYPE Type = { PRINTER_NOTIFY_TYPE, 0, 0, 0, _countof(Fields), Fields };
    PRINTER_NOTIFY_OPTIONS Options = { 2, 0, 1, &Type };
    PRINTER_NOTIFY_OPTIONS Refresh = { 2, PRINTER_NOTIFY_OPTIONS_REFRESH, 0, NULL };
    PPRINTER_NOTIFY_INFO Info = NULL;
    DWORD Needed, Returned, Flags = 0xDEADBEEF;
    HANDLE Change;

    Change = FindFirstPrinterChangeNotification(Server, PRINTER_CHANGE_FORM, 0, &Options);
    ok(Change != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());

    AddTestForm(Server);
    ok_dec(WaitForSingleObject(Change, SIGNAL_LIMIT), WAIT_OBJECT_0);
    ok_int(FindNextPrinterChangeNotification(Change, &Flags, &Refresh, (PVOID *)&Info), TRUE);
    ok_hex(Flags, PRINTER_CHANGE_ADD_FORM);
    ok_dec(WaitForSingleObject(Change, 0), WAIT_TIMEOUT);
    ok(Info != NULL, "No information returned\n");
    if (Info)
    {
        TraceInfo(Info);
        ok_hex(Info->Flags, 0);
        ok_int(FindField(Info, PRINTER_NOTIFY_TYPE, PRINTER_NOTIFY_FIELD_PRINTER_NAME) != NULL, EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, 4, NULL, 0, &Needed, &Returned) == FALSE);
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }

    Info = (PPRINTER_NOTIFY_INFO)(ULONG_PTR)0xDEADBEEF;
    ok_int(FindNextPrinterChangeNotification(Change, &Flags, NULL, (PVOID *)&Info), TRUE);
    ok_hex(Flags, 0);
    ok_ptr(Info, NULL);

    SetTestForm(Server);
    ok_hex(NextChange(Change), PRINTER_CHANGE_SET_FORM);

    DeleteTestForm(Server);
    ok_int(FindClosePrinterChangeNotification(Change), TRUE);
}

static void
TestPrinterFields(void)
{
    static const BYTE Tables[PRINTER_NOTIFY_FIELD_OBJECT_GUID + 1] =
    {
        TABLE_STRING, TABLE_STRING, TABLE_STRING, TABLE_STRING, TABLE_STRING, TABLE_STRING, TABLE_STRING,
        TABLE_DEVMODE,
        TABLE_STRING, TABLE_STRING, TABLE_STRING, TABLE_STRING,
        TABLE_SECURITYDESCRIPTOR,
        TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD,
        TABLE_STRING,
        TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD, TABLE_DWORD,
        TABLE_STRING
    };
    WORD Fields[_countof(Tables)];
    PRINTER_NOTIFY_OPTIONS_TYPE Type = { PRINTER_NOTIFY_TYPE, 0, 0, 0, _countof(Fields), Fields };
    PRINTER_NOTIFY_OPTIONS Options = { 2, 0, 1, &Type };
    PRINTER_NOTIFY_OPTIONS Refresh = { 2, PRINTER_NOTIFY_OPTIONS_REFRESH, 0, NULL };
    WCHAR PrinterName[MAX_PATH];
    DWORD Index, cchName = _countof(PrinterName);
    PPRINTER_NOTIFY_INFO Info;
    HANDLE Printer, Change;

    if (!GetDefaultPrinterW(PrinterName, &cchName))
    {
        skip("No default printer\n");
        return;
    }

    for (Index = 0; Index < _countof(Fields); Index++)
        Fields[Index] = (WORD)Index;

    ok(OpenPrinterW(PrinterName, &Printer, NULL), "OpenPrinterW failed with error %lu\n", GetLastError());
    Change = FindFirstPrinterChangeNotification(Printer, 0, 0, &Options);
    ok(Change != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());

    Info = NextInfo(Change, &Refresh, 0);
    ok_dec(Info ? Info->Count : 0, _countof(Fields));
    for (Index = 0; Info && Index < Info->Count; Index++)
    {
        ok_dec(Info->aData[Index].Type, PRINTER_NOTIFY_TYPE);
        ok_dec(Info->aData[Index].Field, Index);
        ok_dec(Info->aData[Index].Reserved, Tables[Index]);
        if (Tables[Index] == TABLE_STRING)
            ok_dec(Info->aData[Index].NotifyData.Data.cbBuf, (wcslen(Info->aData[Index].NotifyData.Data.pBuf) + 1) * sizeof(WCHAR));
    }
    if (Info)
        ok_int(FreePrinterNotifyInfo(Info), TRUE);

    ok_int(FindClosePrinterChangeNotification(Change), TRUE);
    ok_int(ClosePrinter(Printer), TRUE);
}

static void
TestJob(HANDLE Printer, HANDLE Document, DWORD Id, HANDLE Change, PPRINTER_NOTIFY_OPTIONS Refresh)
{
    union
    {
        JOB_INFO_1W Info;
        BYTE Buffer[2048];
    } Job;
    PPRINTER_NOTIFY_INFO_DATA Data;
    PPRINTER_NOTIFY_INFO Info;
    DWORD Needed;

    Info = NextInfo(Change, NULL, PRINTER_CHANGE_ADD_JOB);
    if (Info)
    {
        CheckString(Info, JOB_NOTIFY_TYPE, JOB_NOTIFY_FIELD_DOCUMENT, Id, L"Test document");
        Data = FindField(Info, PRINTER_NOTIFY_TYPE, PRINTER_NOTIFY_FIELD_CJOBS);
        ok_dec(Data ? Data->NotifyData.adwData[0] : 0, 1);
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }

    ok(GetJobW(Printer, Id, 1, Job.Buffer, sizeof(Job), &Needed), "GetJobW failed with error %lu\n", GetLastError());
    Job.Info.pDocument = L"Renamed document";
    Job.Info.Position = JOB_POSITION_UNSPECIFIED;
    ok(SetJobW(Printer, Id, 1, Job.Buffer, 0), "SetJobW failed with error %lu\n", GetLastError());
    Info = NextInfo(Change, NULL, PRINTER_CHANGE_SET_JOB);
    if (Info)
    {
        ok_dec(Info->Count, 1);
        CheckString(Info, JOB_NOTIFY_TYPE, JOB_NOTIFY_FIELD_DOCUMENT, Id, L"Renamed document");
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }

    Info = NextInfo(Change, Refresh, 0);
    if (Info)
    {
        ok_dec(Info->Count, 5);
        CheckString(Info, JOB_NOTIFY_TYPE, JOB_NOTIFY_FIELD_DOCUMENT, Id, L"Renamed document");
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }

    ok(AbortPrinter(Document), "AbortPrinter failed with error %lu\n", GetLastError());
    Info = NextInfo(Change, NULL, PRINTER_CHANGE_DELETE_JOB);
    if (Info)
    {
        Data = FindField(Info, PRINTER_NOTIFY_TYPE, PRINTER_NOTIFY_FIELD_CJOBS);
        ok_dec(Data ? Data->NotifyData.adwData[0] : MAXDWORD, 0);
        Data = FindField(Info, JOB_NOTIFY_TYPE, JOB_NOTIFY_FIELD_STATUS);
        ok(Data && (Data->NotifyData.adwData[0] & JOB_STATUS_DELETED), "The job is not marked as deleted\n");
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }
}

static void
TestPrinter(void)
{
    WORD PrinterFields[] = { PRINTER_NOTIFY_FIELD_PRINTER_NAME, PRINTER_NOTIFY_FIELD_STATUS, PRINTER_NOTIFY_FIELD_CJOBS };
    WORD JobFields[] = { JOB_NOTIFY_FIELD_DOCUMENT, JOB_NOTIFY_FIELD_STATUS };
    PRINTER_NOTIFY_OPTIONS_TYPE Types[] =
    {
        { PRINTER_NOTIFY_TYPE, 0, 0, 0, _countof(PrinterFields), PrinterFields },
        { JOB_NOTIFY_TYPE, 0, 0, 0, _countof(JobFields), JobFields },
    };
    PRINTER_NOTIFY_OPTIONS Options = { 2, 0, _countof(Types), Types };
    PRINTER_NOTIFY_OPTIONS Refresh = { 2, PRINTER_NOTIFY_OPTIONS_REFRESH, 0, NULL };
    DOC_INFO_1W DocInfo = { L"Test document", NULL, NULL };
    WCHAR PrinterName[MAX_PATH];
    DWORD Id, cchName = _countof(PrinterName);
    PPRINTER_NOTIFY_INFO Info;
    HANDLE Printer, Document, Change;

    if (!GetDefaultPrinterW(PrinterName, &cchName))
    {
        skip("No default printer\n");
        return;
    }

    ok(OpenPrinterW(PrinterName, &Printer, NULL), "OpenPrinterW failed with error %lu\n", GetLastError());

    Change = FindFirstPrinterChangeNotification(Printer, PRINTER_CHANGE_JOB, 0, &Options);
    ok(Change != INVALID_HANDLE_VALUE, "FindFirstPrinterChangeNotification failed with error %lu\n", GetLastError());
    ok_dec(WaitForSingleObject(Change, 0), WAIT_TIMEOUT);

    Info = NextInfo(Change, &Refresh, 0);
    if (Info)
    {
        ok_dec(Info->Version, 2);
        ok_hex(Info->Flags, 0);
        ok_dec(Info->Count, _countof(PrinterFields));
        CheckString(Info, PRINTER_NOTIFY_TYPE, PRINTER_NOTIFY_FIELD_PRINTER_NAME, 0, PrinterName);
        ok_int(FreePrinterNotifyInfo(Info), TRUE);
    }

    ok(OpenPrinterW(PrinterName, &Document, NULL), "OpenPrinterW failed with error %lu\n", GetLastError());
    SetLastError(0xDEADBEEF);
    Id = StartDocPrinterW(Document, 1, (PBYTE)&DocInfo);
    if (Id)
    {
        TestJob(Printer, Document, Id, Change, &Refresh);
    }
    else
    {
        ok_err(ERROR_INVALID_DATA);
        skip("The system does not accept jobs\n");
    }
    ok_int(ClosePrinter(Document), TRUE);

    ok_int(FindClosePrinterChangeNotification(Change), TRUE);
    ok_int(ClosePrinter(Printer), TRUE);
}

START_TEST(ChangeNotification)
{
    HANDLE Server = OpenServer();

    if (!Server)
        return;

    DeleteFormW(Server, FormName);

    TestParameters(Server);
    TestServerForms();
    TestForms(Server);
    TestFilter(Server);
    TestServerRefresh(Server);
    TestPrinterFields();
    TestPrinter();

    ok_int(ClosePrinter(Server), TRUE);
}
