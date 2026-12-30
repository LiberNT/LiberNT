/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The structures a driver shares with the WDF loader, and the switches of the loader's messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/wdfldr/wdfloader.h"
#include <hostrt.h>
#include <stdarg.h>

#define CHECK_OFFSET(Type, Field, Offset) \
    HOST_CHECK_MSG(FIELD_OFFSET(Type, Field) == (Offset), #Type "." #Field " is at 0x%lx", (long)FIELD_OFFSET(Type, Field))
#define CHECK_SIZE(Type, Size) \
    HOST_CHECK_MSG(sizeof(Type) == (Size), #Type " has 0x%lx bytes", (long)sizeof(Type))

WDFLDR_DIAGS WdfLdrDiags;
WDF_LDR_GLOBALS WdfLdrGlobals;
static ULONG Lines;

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    return 0;
}

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    HOST_CHECK(va_arg(Arguments, int) == 42);
    va_end(Arguments);
    Lines++;
    return 0;
}

static VOID CheckInterfaces(VOID)
{
    CHECK_SIZE(WDF_INTERFACE_HEADER, 0x10);
    CHECK_OFFSET(WDF_INTERFACE_HEADER, InterfaceType, 0);
    CHECK_OFFSET(WDF_INTERFACE_HEADER, InterfaceSize, 8);

    CHECK_SIZE(WDF_LOADER_INTERFACE, 0x30);
    CHECK_OFFSET(WDF_LOADER_INTERFACE, RegisterLibrary, 0x10);
    CHECK_OFFSET(WDF_LOADER_INTERFACE, VersionBind, 0x18);
    CHECK_OFFSET(WDF_LOADER_INTERFACE, VersionUnbind, 0x20);
    CHECK_OFFSET(WDF_LOADER_INTERFACE, DiagnosticsValueByNameAsULONG, 0x28);

    CHECK_SIZE(WDF_LOADER_INTERFACE_DIAGNOSTIC, 0x18);
    CHECK_OFFSET(WDF_LOADER_INTERFACE_DIAGNOSTIC, DiagnosticsValueByNameAsULONG, 0x10);

    CHECK_SIZE(WDF_LOADER_INTERFACE_CLASS_BIND, 0x20);
    CHECK_OFFSET(WDF_LOADER_INTERFACE_CLASS_BIND, ClassBind, 0x10);
    CHECK_OFFSET(WDF_LOADER_INTERFACE_CLASS_BIND, ClassUnbind, 0x18);
}

static VOID CheckClassBindInfo(VOID)
{
    CHECK_SIZE(WDF_CLASS_VERSION, 0xC);
    CHECK_OFFSET(WDF_CLASS_VERSION, Major, 0);
    CHECK_OFFSET(WDF_CLASS_VERSION, Minor, 4);
    CHECK_OFFSET(WDF_CLASS_VERSION, Build, 8);

    CHECK_SIZE(WDF_CLASS_BIND_INFO, 0x50);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, Size, 0);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, ClassName, 8);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, Version, 0x10);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, FunctionTable, 0x20);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, FunctionTableCount, 0x28);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, ClassBindInfo, 0x30);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, ClientBindClass, 0x38);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, ClientUnbindClass, 0x40);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO, ClassModule, 0x48);

    CHECK_SIZE(WDF_CLASS_BIND_INFO2, 0x78);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, V1, 0);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, MinimumVersionRequired, 0x50);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, ClientVersionHigherThanFramework, 0x58);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, FuncCountPtr, 0x60);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, StructCountPtr, 0x68);
    CHECK_OFFSET(WDF_CLASS_BIND_INFO2, StructTable, 0x70);
}

static VOID CheckLibraryInfo(VOID)
{
    CHECK_SIZE(WDF_CLASS_LIBRARY_INFO, 0x30);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, Size, 0);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, Version, 4);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, ClassLibraryInitialize, 0x10);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, ClassLibraryDeinitialize, 0x18);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, ClassLibraryBindClient, 0x20);
    CHECK_OFFSET(WDF_CLASS_LIBRARY_INFO, ClassLibraryUnbindClient, 0x28);

    CHECK_SIZE(WDF_BIND_INFO, 0x30);
    CHECK_OFFSET(WDF_BIND_INFO, Module, 0x28);
}

static ULONG PrintedLines(ULONG Flags, ULONG Kind)
{
    WdfLdrDiags.DiagFlags = Flags;
    Lines = 0;
    if (Kind == 0)
        __DBGPRINT(("%d\n", 42));
    else if (Kind == 1)
        DPRINT_VERBOSE(("%d\n", 42));
    else
        DPRINT_ERROR(("%d\n", 42));
    return Lines;
}

static VOID CheckMessages(VOID)
{
    ULONG Kind;

    for (Kind = 0; Kind < 3; Kind++)
        HOST_CHECK_MSG(PrintedLines(0, Kind) == 0, "message kind %u is printed with all switches off", Kind);

    HOST_CHECK(PrintedLines(DIAGFLAG_ENABLED, 0) == 1);
    HOST_CHECK(PrintedLines(DIAGFLAG_VERBOSE_LOGGING, 1) == 1);
    HOST_CHECK(PrintedLines(DIAGFLAG_ENABLED, 1) == 0);
    HOST_CHECK_MSG(PrintedLines(DIAGFLAG_ENABLED, 2) == 1, "an error is not printed with DbgPrintOn");
}

int main(void)
{
    CheckInterfaces();
    CheckClassBindInfo();
    CheckLibraryInfo();
    CheckMessages();
    return HOST_CHECK_DONE();
}
