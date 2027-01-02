#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define ALPHA_KD_UNAVAILABLE(Name, Parameters) \
    NTSTATUS NTAPI Name Parameters { return STATUS_NOT_SUPPORTED; }

ALPHA_KD_UNAVAILABLE(KdpSysReadMsr, (ULONG Msr, PULONGLONG MsrValue))
ALPHA_KD_UNAVAILABLE(KdpSysWriteMsr, (ULONG Msr, PULONGLONG MsrValue))
ALPHA_KD_UNAVAILABLE(KdpSysReadIoSpace, (INTERFACE_TYPE InterfaceType, ULONG BusNumber, ULONG AddressSpace, ULONG64 IoAddress, PVOID DataValue, ULONG DataSize, PULONG ActualDataSize))
ALPHA_KD_UNAVAILABLE(KdpSysWriteIoSpace, (INTERFACE_TYPE InterfaceType, ULONG BusNumber, ULONG AddressSpace, ULONG64 IoAddress, PVOID DataValue, ULONG DataSize, PULONG ActualDataSize))
ALPHA_KD_UNAVAILABLE(KdpSysCheckLowMemory, (ULONG Flags))

VOID
NTAPI
KdpGetStateChange(
    _Inout_ PDBGKD_MANIPULATE_STATE64 State,
    _Inout_ PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Context);
}

VOID
NTAPI
KdpSetContextState(
    _Inout_ PDBGKD_ANY_WAIT_STATE_CHANGE WaitStateChange,
    _Inout_ PCONTEXT Context)
{
    UNREFERENCED_PARAMETER(WaitStateChange);
    UNREFERENCED_PARAMETER(Context);
}

NTSTATUS
NTAPI
KdpAllowDisable(VOID)
{
    return STATUS_SUCCESS;
}

KCONTINUE_STATUS
NTAPI
KxSwitchKdProcessor(
    _In_ ULONG ProcessorIndex)
{
    UNREFERENCED_PARAMETER(ProcessorIndex);
    return ContinueError;
}

ULONG
NTAPI
DebugService(
    _In_ ULONG Service,
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ PVOID Argument3,
    _In_ PVOID Argument4)
{
    BOOLEAN Handled = FALSE;

    switch (Service)
    {
        case BREAKPOINT_PRINT:
            if (Argument1 && (ULONG_PTR)Argument2)
            {
                CHAR Buf[256];
                SIZE_T Len = (ULONG_PTR)Argument2;
                if (Len >= sizeof(Buf)) Len = sizeof(Buf) - 1;
                RtlCopyMemory(Buf, Argument1, Len);
                Buf[Len] = '\0';
                HalDisplayString(Buf);
            }
            return (ULONG)KdpPrint((ULONG)(ULONG_PTR)Argument3,
                                   (ULONG)(ULONG_PTR)Argument4,
                                   (PCHAR)Argument1,
                                   (USHORT)(ULONG_PTR)Argument2,
                                   KernelMode,
                                   NULL,
                                   NULL,
                                   &Handled);

        case BREAKPOINT_PROMPT:
            return (ULONG)KdpPrompt((PCHAR)Argument1,
                                    (USHORT)(ULONG_PTR)Argument2,
                                    (PCHAR)Argument3,
                                    (USHORT)(ULONG_PTR)Argument4,
                                    KernelMode,
                                    NULL,
                                    NULL);

        default:
            break;
    }

    return (ULONG)STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
DebugService2(
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ ULONG Service)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Service);
}
