/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PrintMessageV compiles with a non-pointer struct va_list and formats variadic arguments
 * COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>
 */

#include <hostcrt.h>
#define WIN32_NO_STATUS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <tchar.h>
#define _INC_WINDOWS
#include <winsock2.h>
#include <iphlpapi.h>
#include <arp_msg.h>

/* Force va_list to be a non-pointer struct (as on AArch64/Alpha) so that
 * restoring "va_list args = NULL;" in PrintMessageV fails compilation on all hosts. */
typedef struct
{
    va_list inner;
    int started;
} struct_va_list;

#undef va_list
#undef va_start
#undef va_end
#define va_list struct_va_list
#define va_start(ap, last) do { __builtin_va_start((ap).inner, last); (ap).started = 1; } while (0)
#define va_end(ap) do { __builtin_va_end((ap).inner); (ap).started = 0; } while (0)

static DWORD TestFormatMessage(DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId,
                               LPTSTR lpBuffer, DWORD nSize, struct_va_list *Arguments);
static int TestPrintf(const char *fmt, ...);

#undef FormatMessage
#define FormatMessage TestFormatMessage
#undef _tprintf
#define _tprintf TestPrintf
#ifndef _stprintf
#define _stprintf sprintf
#endif
#ifndef _putts
#define _putts puts
#endif
#define main arp_main
#include "base/applications/network/arp/arp.c"
#undef main
#undef _tprintf
#undef FormatMessage
#undef va_end
#undef va_start
#undef va_list

#include <hostcheck.h>

static int g_FailFormat;
static int g_PrintCalls;
static int g_FreeCalls;
static int g_VaStartedAtFormat;
static char g_LastOutput[128];
static void *g_LastAllocated;

HMODULE WINAPI GetModuleHandleW(LPCWSTR lpModuleName)
{
    (void)lpModuleName;
    return (HMODULE)(ULONG_PTR)1;
}

HLOCAL WINAPI LocalFree(HLOCAL hMem)
{
    if (hMem == g_LastAllocated)
        g_FreeCalls++;
    free(hMem);
    return NULL;
}

DWORD WINAPI GetIpNetTable(PMIB_IPNETTABLE pIpNetTable, PULONG pdwSize, BOOL bOrder)
{
    (void)pIpNetTable; (void)pdwSize; (void)bOrder;
    return ERROR_NO_DATA;
}

DWORD WINAPI GetIpAddrTable(PMIB_IPADDRTABLE pIpAddrTable, PULONG pdwSize, BOOL bOrder)
{
    (void)pIpAddrTable; (void)pdwSize; (void)bOrder;
    return ERROR_NO_DATA;
}

DWORD WINAPI SetIpNetEntry(PMIB_IPNETROW pArpEntry)
{
    (void)pArpEntry;
    return ERROR_GEN_FAILURE;
}

DWORD WINAPI DeleteIpNetEntry(PMIB_IPNETROW pArpEntry)
{
    (void)pArpEntry;
    return ERROR_GEN_FAILURE;
}

DWORD WINAPI FlushIpNetTable(DWORD dwIfIndex)
{
    (void)dwIfIndex;
    return ERROR_GEN_FAILURE;
}

ULONG WSAAPI inet_addr(const char *cp)
{
    (void)cp;
    return INADDR_NONE;
}

char *WSAAPI inet_ntoa(struct in_addr in)
{
    (void)in;
    return "0.0.0.0";
}

static DWORD TestFormatMessage(
    DWORD dwFlags,
    LPCVOID lpSource,
    DWORD dwMessageId,
    DWORD dwLanguageId,
    LPTSTR lpBuffer,
    DWORD nSize,
    struct_va_list *Arguments)
{
    (void)dwFlags;
    (void)lpSource;
    (void)dwLanguageId;
    (void)nSize;
    if (!Arguments)
        return 0;
    g_VaStartedAtFormat = Arguments->started;
    if (g_FailFormat)
        return 0;
    const char *host = __builtin_va_arg(Arguments->inner, const char *);
    int val = __builtin_va_arg(Arguments->inner, int);
    char *buf = malloc(128);
    int len = snprintf(buf, 128, "msg=%u host=%s val=%d", (unsigned)dwMessageId, host, val);
    g_LastAllocated = buf;
    *(char **)lpBuffer = buf;
    return (DWORD)len;
}

static int TestPrintf(const char *fmt, ...)
{
    __builtin_va_list ap;
    g_PrintCalls++;
    __builtin_va_start(ap, fmt);
    vsnprintf(g_LastOutput, sizeof(g_LastOutput), fmt, ap);
    __builtin_va_end(ap);
    return 0;
}

int main(void)
{
    g_FailFormat = 0;
    g_PrintCalls = 0;
    g_FreeCalls = 0;
    g_VaStartedAtFormat = 0;
    g_LastOutput[0] = '\0';
    g_LastAllocated = NULL;

    PrintMessageV(42, "10.0.2.2", 52);
    HOST_CHECK_MSG(g_VaStartedAtFormat == 1, "va_start initialized struct va_list before FormatMessage");
    HOST_CHECK_MSG(g_PrintCalls == 1, "PrintMessageV printed formatted message");
    HOST_CHECK_MSG(strcmp(g_LastOutput, "msg=42 host=10.0.2.2 val=52") == 0,
                   "PrintMessageV forwarded variadic arguments accurately");
    HOST_CHECK_MSG(g_FreeCalls == 1, "PrintMessageV freed allocated message buffer");

    g_FailFormat = 1;
    g_PrintCalls = 0;
    g_FreeCalls = 0;
    g_VaStartedAtFormat = 0;
    PrintMessageV(99, "ignored", 0);
    HOST_CHECK_MSG(g_VaStartedAtFormat == 1, "va_start ran on failed FormatMessage path");
    HOST_CHECK_MSG(g_PrintCalls == 0, "failed FormatMessage does not print");
    HOST_CHECK_MSG(g_FreeCalls == 0, "failed FormatMessage does not free");

    return HOST_CHECK_DONE();
}
