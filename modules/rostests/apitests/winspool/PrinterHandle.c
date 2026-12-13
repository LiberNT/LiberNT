/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the forms and jobs of a printer handle and closing it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <rpc.h>

static WCHAR FormName[] = L"LiberNT handle test form";

static void
TestForms(HANDLE Printer)
{
    FORM_INFO_1W Form = { FORM_USER, FormName, { 100000, 200000 }, { 0, 0, 100000, 200000 } };
    union
    {
        FORM_INFO_1W Info;
        BYTE Buffer[512];
    } Current;
    DWORD Needed = 0;

    DeleteFormW(Printer, FormName);
    ok(AddFormW(Printer, 1, (PBYTE)&Form), "AddFormW failed with error %lu\n", GetLastError());

    SetLastError(0xDEADBEEF);
    ok_int(GetFormW(Printer, FormName, 1, NULL, 0, &Needed), FALSE);
    ok_err(ERROR_INSUFFICIENT_BUFFER);
    ok(Needed > sizeof(FORM_INFO_1W) && Needed <= sizeof(Current), "Needed %lu\n", Needed);

    ZeroMemory(&Current, sizeof(Current));
    ok(GetFormW(Printer, FormName, 1, Current.Buffer, sizeof(Current), &Needed), "GetFormW failed with error %lu\n", GetLastError());
    ok_long(Current.Info.Size.cx, 100000);
    ok_long(Current.Info.Size.cy, 200000);

    ok(DeleteFormW(Printer, FormName), "DeleteFormW failed with error %lu\n", GetLastError());
}

static void
TestSetJobLevels(HANDLE Printer)
{
    JOB_INFO_1W Job = { 0 };

    SetLastError(0xDEADBEEF);
    ok_int(SetJobW(Printer, 1, 0, (PBYTE)&Job, 0), FALSE);
    ok_err(RPC_S_INVALID_TAG);

    SetLastError(0xDEADBEEF);
    ok_int(SetJobW(Printer, 1, 1, NULL, 0), FALSE);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xDEADBEEF);
    ok_int(SetJobW(Printer, 1, 5, (PBYTE)&Job, 0), FALSE);
    ok_err(ERROR_INVALID_LEVEL);
}

static void
TestDeleteJob(HANDLE Printer, HANDLE Document, DWORD Id)
{
    DOC_INFO_1W DocInfo = { L"Second document", NULL, NULL };
    union
    {
        JOB_INFO_1W Info;
        BYTE Buffer[2048];
    } Job;
    DWORD Needed;

    ok(SetJobW(Printer, Id, 0, NULL, JOB_CONTROL_DELETE), "SetJobW failed with error %lu\n", GetLastError());

    ZeroMemory(&Job, sizeof(Job));
    ok(GetJobW(Printer, Id, 1, Job.Buffer, sizeof(Job), &Needed), "GetJobW failed with error %lu\n", GetLastError());
    ok(Job.Info.Status & JOB_STATUS_DELETING, "Job status %lx\n", Job.Info.Status);

    ok(AbortPrinter(Document), "AbortPrinter failed with error %lu\n", GetLastError());

    SetLastError(0xDEADBEEF);
    ok_int(GetJobW(Printer, Id, 1, Job.Buffer, sizeof(Job), &Needed), FALSE);
    ok_err(ERROR_INVALID_PARAMETER);

    ok(StartDocPrinterW(Document, 1, (PBYTE)&DocInfo) != 0, "StartDocPrinterW failed with error %lu\n", GetLastError());
    ok(AbortPrinter(Document), "AbortPrinter failed with error %lu\n", GetLastError());
}

START_TEST(PrinterHandle)
{
    DOC_INFO_1W DocInfo = { L"First document", NULL, NULL };
    WCHAR PrinterName[MAX_PATH];
    DWORD Id, cchName = _countof(PrinterName);
    HANDLE Printer, Document;

    if (!GetDefaultPrinterW(PrinterName, &cchName))
    {
        skip("No default printer\n");
        return;
    }

    ok(OpenPrinterW(PrinterName, &Printer, NULL), "OpenPrinterW failed with error %lu\n", GetLastError());
    ok(OpenPrinterW(PrinterName, &Document, NULL), "OpenPrinterW failed with error %lu\n", GetLastError());

    TestForms(Printer);
    TestSetJobLevels(Printer);

    SetLastError(0xDEADBEEF);
    Id = StartDocPrinterW(Document, 1, (PBYTE)&DocInfo);
    if (Id)
    {
        TestDeleteJob(Printer, Document, Id);
    }
    else
    {
        ok_err(ERROR_INVALID_DATA);
        skip("The system does not accept jobs\n");
    }

    SetLastError(0xDEADBEEF);
    ok_ptr(GetSpoolFileHandle(Document), INVALID_HANDLE_VALUE);
    ok_err(ERROR_SPL_NO_STARTDOC);

    SetLastError(0xDEADBEEF);
    ok_ptr(CommitSpoolData(Document, NULL, 0), INVALID_HANDLE_VALUE);
    ok_err(ERROR_INVALID_HANDLE);

    ok(ClosePrinter(Document), "ClosePrinter failed with error %lu\n", GetLastError());
    ok(ClosePrinter(Printer), "ClosePrinter failed with error %lu\n", GetLastError());
}
