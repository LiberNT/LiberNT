/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A reusable port closed before EndDocPort must accept the next document.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>

typedef void *HANDLE;
typedef int BOOL;
typedef struct
{
    HANDLE hPrinter;
    BOOL bStartedDoc;
    int PortType;
} LOCALMON_PORT, *PLOCALMON_PORT;

#define WINAPI
#define TRUE 1
#define FALSE 0
#define PortType_FILE 1
#define TRACE(...) ((void)0)
#define SetLastError(e) ((void)0)
#define EnterCriticalSection(s) abort()
#define LeaveCriticalSection(s) abort()
#define RemoveEntryList(e) abort()
#define DllFreeSplMem(p) abort()

static int PrinterCloses, PortCloses;
static void ClosePrinter(HANDLE printer) { if (printer) ++PrinterCloses; }
static void _ClosePortHandles(PLOCALMON_PORT port) { if (port) ++PortCloses; }

#include "close_port.inc"

int
main(void)
{
    LOCALMON_PORT port = { &PrinterCloses, TRUE, 0 };
    if (!LocalmonClosePort(&port) || port.hPrinter || port.bStartedDoc)
        return EXIT_FAILURE;
    return PrinterCloses == 1 && PortCloses == 1 ? EXIT_SUCCESS : EXIT_FAILURE;
}
