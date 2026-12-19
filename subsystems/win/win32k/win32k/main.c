/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session driver entry: the system service table and the Win32 callouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/ketypes.h>
#include <ndk/kefuncs.h>
#include <ndk/pstypes.h>
#include <ndk/psfuncs.h>
#include <windef.h>
#include <winerror.h>

#include "../include/w32kbase.h"
#include "../include/w32kfull.h"
#include "w32kparams.h"

#define NDEBUG
#include <debug.h>

#define W32KSVC_DECLARE_STUB(Name, Args)
#define W32KSVC_DECLARE_BASE(Name, Args) ULONG_PTR NTAPI Nt##Name(W32K_PARAMS_##Args);
#define W32KSVC_DECLARE_FULL(Name, Args) W32KSVC_DECLARE_BASE(Name, Args)
#define W32KSVC_DECLARE_DXG(Name, Args) W32KSVC_DECLARE_BASE(Name, Args)
#define W32KSVC(Name, Args, Provider, Failure, Kind) W32KSVC_DECLARE_##Provider(Name, Args)
#include "../include/w32ksvc.h"
#undef W32KSVC

#define W32K_DEFINE_STUBS(Args) \
    ULONG_PTR NTAPI W32kLASTERRORStub##Args(W32K_PARAMS_##Args) \
    { \
        W32K_UNUSED_##Args \
        W32kSetLastError(ERROR_CALL_NOT_IMPLEMENTED); \
        return 0; \
    } \
    ULONG_PTR NTAPI W32kSTATUSStub##Args(W32K_PARAMS_##Args) \
    { \
        W32K_UNUSED_##Args \
        return (ULONG_PTR)(LONG_PTR)STATUS_NOT_IMPLEMENTED; \
    }
W32K_FOR_EACH_ARITY(W32K_DEFINE_STUBS)

enum
{
#define W32KSVC(Name, Args, Provider, Failure, Kind) W32kService##Name,
#include "../include/w32ksvc.h"
#undef W32KSVC
    W32kServiceCount
};

#define W32KSVC_TARGET_STUB(Name, Args, Kind) W32k##Kind##Stub##Args
#define W32KSVC_TARGET_BASE(Name, Args, Kind) Nt##Name
#define W32KSVC_TARGET_FULL(Name, Args, Kind) Nt##Name
#define W32KSVC_TARGET_DXG(Name, Args, Kind) Nt##Name

static ULONG_PTR W32kServiceTable[W32kServiceCount] =
{
#define W32KSVC(Name, Args, Provider, Failure, Kind) (ULONG_PTR)W32KSVC_TARGET_##Provider(Name, Args, Kind),
#include "../include/w32ksvc.h"
#undef W32KSVC
};

static UCHAR W32kArgumentTable[2 * W32kServiceCount] =
{
#define W32KSVC(Name, Args, Provider, Failure, Kind) (UCHAR)((Args) * sizeof(ULONG_PTR)),
#include "../include/w32ksvc.h"
#undef W32KSVC
#define W32KSVC(Name, Args, Provider, Failure, Kind) SERVICE_FAILURE_##Failure,
#include "../include/w32ksvc.h"
#undef W32KSVC
};

static const PCSTR W32kServiceNames[W32kServiceCount] =
{
#define W32KSVC(Name, Args, Provider, Failure, Kind) "Nt" #Name,
#include "../include/w32ksvc.h"
#undef W32KSVC
};

#define W32KSVC(Name, Args, Provider, Failure, Kind) C_ASSERT((Args) * sizeof(ULONG_PTR) <= MAXUCHAR);
#include "../include/w32ksvc.h"
#undef W32KSVC

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WIN32_CALLOUTS_FPNS Callouts;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    Status = W32kBaseInitialize();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32k: the base driver failed to start: 0x%08lx\n", Status);
        return Status;
    }

    Status = W32kFullInitialize();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32k: the full driver failed to start: 0x%08lx\n", Status);
        return Status;
    }

    W32kBaseSetServiceTable(W32kServiceTable, W32kArgumentTable, W32kServiceNames, W32kServiceCount);

    if (!KeAddSystemServiceTable(W32kServiceTable, NULL, W32kServiceCount, W32kArgumentTable, 1))
        return STATUS_UNSUCCESSFUL;

    W32kBaseGetCallouts(&Callouts);
    PsEstablishWin32Callouts(&Callouts);
    return STATUS_SUCCESS;
}
