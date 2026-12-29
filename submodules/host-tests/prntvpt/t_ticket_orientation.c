/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Orientation of a print ticket made from the printer defaults
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/prntvpt/ticket.c"
#include <hostcheck.h>

static DEVMODEW PrinterDefaults;
static DWORD LastError;
static unsigned int PrinterReads;

DWORD WINAPI GetLastError(void)
{
    return LastError;
}

BOOL WINAPI GetPrinterW(HANDLE printer, DWORD level, LPBYTE buffer, DWORD size, LPDWORD needed)
{
    PRINTER_INFO_2W *info = (PRINTER_INFO_2W *)buffer;

    HOST_CHECK(level == 2);
    if (!needed)
    {
        LastError = RPC_X_NULL_REF_POINTER;
        return FALSE;
    }
    *needed = sizeof(*info);
    if (size < sizeof(*info))
    {
        LastError = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    memset(info, 0, sizeof(*info));
    info->pDevMode = &PrinterDefaults;
    PrinterReads++;
    return TRUE;
}

static void test_orientation(const char *name, DWORD fields, short value, int expected)
{
    struct prn_provider provider = { 0 };
    struct ticket ticket;
    HRESULT hr;

    memset(&PrinterDefaults, 0, sizeof(PrinterDefaults));
    PrinterDefaults.dmSize = sizeof(PrinterDefaults);
    PrinterDefaults.dmFields = fields;
    PrinterDefaults.dmOrientation = value;
    memset(&ticket, 0xcc, sizeof(ticket));
    PrinterReads = 0;
    LastError = ERROR_SUCCESS;

    hr = initialize_ticket(&provider, &ticket);
    HOST_CHECK_MSG(hr == S_OK, "%s: got %#x", name, (unsigned int)hr);
    HOST_CHECK_MSG(PrinterReads == 1, "%s: printer read %u times", name, PrinterReads);
    HOST_CHECK_MSG(ticket.page.orientation == expected, "%s: got %d, expected %d", name,
                   ticket.page.orientation, expected);
    printf("%s: orientation %d\n", name, ticket.page.orientation);
}

int main(void)
{
    test_orientation("no DM_ORIENTATION, unused value landscape", 0, DMORIENT_LANDSCAPE, DMORIENT_PORTRAIT);
    test_orientation("explicit portrait", DM_ORIENTATION, DMORIENT_PORTRAIT, DMORIENT_PORTRAIT);
    test_orientation("explicit landscape", DM_ORIENTATION, DMORIENT_LANDSCAPE, DMORIENT_LANDSCAPE);
    return HOST_CHECK_DONE();
}
