/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A failed request of a thread that turned hard errors off is completed without asking anybody
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioerrlog.c"
#include <hostrt.h>

static ETHREAD Requester;
static DEVICE_OBJECT Device;
static ULONG Asked, Completed;
static ULONG Answer;

NTSTATUS NTAPI ExRaiseHardError(NTSTATUS ErrorStatus, ULONG NumberOfParameters, ULONG UnicodeStringParameterMask,
                                PULONG_PTR Parameters, ULONG ValidResponseOptions, PULONG Response)
{
    (void)ErrorStatus; (void)NumberOfParameters; (void)UnicodeStringParameterMask; (void)Parameters; (void)ValidResponseOptions;
    HOST_CHECK(Completed == 0);
    Asked++;
    *Response = Answer;
    return STATUS_SUCCESS;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    HOST_CHECK(!NT_SUCCESS(Irp->IoStatus.Status) && Irp->IoStatus.Information == 0);
    Completed++;
}

static VOID Raise(PETHREAD Thread, BOOLEAN RequesterOff, BOOLEAN WorkerOff, ULONG Expected)
{
    struct
    {
        IRP Irp;
        IO_STACK_LOCATION Stack;
    } Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.StackCount = Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack;
    Request.Irp.Tail.Overlay.Thread = Thread;
    Request.Irp.IoStatus.Status = STATUS_MEDIA_WRITE_PROTECTED;
    Requester.HardErrorsAreDisabled = RequesterOff;
    PsGetCurrentThread()->HardErrorsAreDisabled = WorkerOff;
    Asked = Completed = 0;

    IoRaiseHardError(&Request.Irp, NULL, &Device);

    HOST_CHECK_MSG(Asked == Expected, "requester off %u, worker off %u: asked %u times, expected %u",
                   RequesterOff, WorkerOff, (unsigned)Asked, (unsigned)Expected);
    HOST_CHECK(Completed == 1);
    PsGetCurrentThread()->HardErrorsAreDisabled = FALSE;
}

int main(void)
{
    static const ULONG Answers[] = { ResponseCancel, ResponseTryAgain, ResponseContinue };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Answers); i++)
    {
        Answer = Answers[i];
        Raise(&Requester, FALSE, FALSE, 1);
        Raise(&Requester, FALSE, TRUE, 0);
        Raise(&Requester, TRUE, FALSE, 0);
        Raise(&Requester, TRUE, TRUE, 0);
        Raise(NULL, FALSE, FALSE, 1);
        Raise(NULL, FALSE, TRUE, 0);
    }
    return HOST_CHECK_DONE();
}
