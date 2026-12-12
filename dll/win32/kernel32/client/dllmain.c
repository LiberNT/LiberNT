/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and end of kernel32 in a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

PBASE_STATIC_SERVER_DATA BaseStaticServerData;
BOOLEAN BaseRunningInServerProcess;
HMODULE kernel32_handle;

/* The manifest a DLL has for its own imports */
static
NTSTATUS
NTAPI
BasepProbeForDllManifest(
    _In_ PVOID Module,
    _In_ PCWSTR Path,
    _Out_ PVOID *Context)
{
    LDR_RESOURCE_INFO Info = { (ULONG_PTR)RT_MANIFEST, (ULONG_PTR)ISOLATIONAWARE_MANIFEST_RESOURCE_ID, 0 };
    ACTCTXW Request = { sizeof(Request), ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID, Path };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    HANDLE Created;
    NTSTATUS Status;

    Status = LdrFindResource_U(Module, &Info, RESOURCE_DATA_LEVEL, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;

    Request.lpResourceName = (PCWSTR)ISOLATIONAWARE_MANIFEST_RESOURCE_ID;
    Request.hModule = Module;
    Created = CreateActCtxW(&Request);
    if (Created == INVALID_HANDLE_VALUE)
        return NtCurrentTeb()->LastStatusValue;
    *Context = Created;
    return STATUS_SUCCESS;
}

/* The pool resumes the thread once its own data is ready */
static
NTSTATUS
NTAPI
BaseCreateThreadPoolThread(
    _In_ PTHREAD_START_ROUTINE Function,
    _In_ PVOID Parameter,
    _Out_ PHANDLE ThreadHandle)
{
    HANDLE Worker = CreateThread(NULL, 0, Function, Parameter, CREATE_SUSPENDED, NULL);

    *ThreadHandle = Worker;
    if (Worker)
        return STATUS_SUCCESS;
    return NtCurrentTeb()->LastStatusValue;
}

static
NTSTATUS
NTAPI
BaseExitThreadPoolThread(
    _In_ NTSTATUS ExitStatus)
{
    ExitThread(ExitStatus);
}

static
NTSTATUS
BasepConnectToServer(
    _Out_writes_(Count) PWSTR ObjectDirectory,
    _In_ ULONG Count)
{
    BASESRV_API_CONNECTINFO ConnectInfo = { 0 };
    ULONG Size = sizeof(ConnectInfo);
    PPEB Peb = NtCurrentPeb();
    NTSTATUS Status;

    if (Peb->SessionId)
        Status = RtlStringCchPrintfW(ObjectDirectory, Count, L"\\Sessions\\%lu\\Windows", Peb->SessionId);
    else
        Status = RtlStringCchCopyW(ObjectDirectory, Count, L"\\Windows");
    ASSERT(NT_SUCCESS(Status));

    Status = CsrClientConnectToServer(ObjectDirectory, BASESRV_SERVERDLL_INDEX, &ConnectInfo, &Size,
                                      &BaseRunningInServerProcess);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Peb->ReadOnlyStaticServerData != NULL);
    BaseStaticServerData = Peb->ReadOnlyStaticServerData[BASESRV_SERVERDLL_INDEX];
    ASSERT(BaseStaticServerData != NULL);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
BasepRegenerateActCtxWithLanguage(IN HANDLE ActCtx,
                                  IN LANGID LanguageId,
                                  OUT PHANDLE NewActCtx)
{
    ACTIVATION_CONTEXT_QUERY_INDEX QueryIndex = { 1, 0 };
    ACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION *Info;
    ACTCTXW Context;
    PVOID Result;
    PCWSTR Extension;
    ULONG ResourceName = 0;
    SIZE_T Size = 0;
    NTSTATUS Status;

    if (!NewActCtx) return STATUS_INVALID_PARAMETER;
    *NewActCtx = NULL;
    if (ActCtx == INVALID_HANDLE_VALUE) return STATUS_INVALID_PARAMETER;

    Status = RtlQueryInformationActivationContext(0,
                                                  ActCtx,
                                                  &QueryIndex,
                                                  AssemblyDetailedInformationInActivationContext,
                                                  NULL,
                                                  0,
                                                  &Size);
    if (Status != STATUS_BUFFER_TOO_SMALL) return Status;

    Info = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!Info) return STATUS_NO_MEMORY;

    Status = RtlQueryInformationActivationContext(0,
                                                  ActCtx,
                                                  &QueryIndex,
                                                  AssemblyDetailedInformationInActivationContext,
                                                  Info,
                                                  Size,
                                                  &Size);
    if (!NT_SUCCESS(Status)) goto Quit;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.cbSize = sizeof(Context);
    if (ActCtx == (HANDLE)(LONG_PTR)-4)
    {
        Context.dwFlags |= ACTCTX_FLAG_SOURCE_IS_ASSEMBLYREF;
        Context.lpSource = Info->lpAssemblyEncodedAssemblyIdentity;
    }
    else
    {
        Context.lpSource = Info->lpAssemblyManifestPath;
        if (Context.lpSource)
        {
            Extension = wcsrchr(Context.lpSource, L'.');
            if (!Extension || _wcsicmp(Extension, L".Manifest"))
            {
                ResourceName = 0;
                Status = RtlQueryInformationActivationContext(0,
                                                              ActCtx,
                                                              NULL,
                                                              ActivationContextManifestResourceName,
                                                              &ResourceName,
                                                              sizeof(ResourceName),
                                                              &Size);
                if (!NT_SUCCESS(Status)) goto Quit;
                if (ResourceName)
                {
                    Context.dwFlags |= ACTCTX_FLAG_RESOURCE_NAME_VALID;
                    Context.lpResourceName = MAKEINTRESOURCEW(ResourceName);
                }
            }
        }
    }

    Context.dwFlags |= ACTCTX_FLAG_LANGID_VALID;
    Context.wLangId = LanguageId;
    Status = RtlCreateActivationContext(0, (PVOID)&Context, 0, NULL, NULL, &Result);
    if (NT_SUCCESS(Status)) *NewActCtx = Result;

Quit:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
    return Status;
}

static
BOOL
BasepInitializeProcess(
    _In_ HMODULE Module)
{
    WCHAR ObjectDirectory[sizeof("\\Sessions\\4294967295\\Windows")];
    NTSTATUS Status;

    kernel32_handle = Module;
    LdrDisableThreadCalloutsForDll(Module);
    LdrSetDllManifestProber(BasepProbeForDllManifest,
                            BasepRegenerateActCtxWithLanguage,
                            ReleaseActCtx);
    RtlSetThreadPoolStartFunc(BaseCreateThreadPoolThread, BaseExitThreadPoolThread);
    RtlSetUnhandledExceptionFilter((PRTLP_UNHANDLED_EXCEPTION_FILTER)UnhandledExceptionFilter);

    Status = BasepConnectToServer(ObjectDirectory, RTL_NUMBER_OF(ObjectDirectory));
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("No connection to the base server: %lx\n", Status);
        NtTerminateProcess(NtCurrentProcess(), Status);
        return FALSE;
    }

    RtlInitUnicodeString(&BaseWindowsDirectory, BaseStaticServerData->WindowsDirectory.Buffer);
    RtlInitUnicodeString(&BaseWindowsSystemDirectory, BaseStaticServerData->WindowsSystemDirectory.Buffer);
    InitCommandLines();
    BasepInheritDllDirectory();
    InitializeListHead(&BasepAppCertDllsList);
    Status = RtlInitializeCriticalSection(&gcsAppCert);
    if (!NT_SUCCESS(Status))
        return FALSE;

    return ConDllInitialize(DLL_PROCESS_ATTACH, ObjectDirectory);
}

BOOL
WINAPI
DllMain(
    HINSTANCE hinstDLL,
    DWORD fdwReason,
    LPVOID lpvReserved)
{
    static BOOLEAN Initialized;

    switch (fdwReason)
    {
        case DLL_PROCESS_ATTACH:
            Initialized = BasepInitializeProcess(hinstDLL) != FALSE;
            return Initialized;

            case DLL_PROCESS_DETACH:
            if (Initialized)
                ConDllInitialize(fdwReason, NULL);
            break;
    }
    return TRUE;
}
