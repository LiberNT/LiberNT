/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two displays that ask for the hardware pointer at the same time both get it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#if defined(__x86_64__) && defined(__linux__)
#define SINGLE_STEP
#include <signal.h>
#include <ucontext.h>
#endif
#include "drivers/directx/dxgkrnl/display.c"
#define DxgkpGetDriverCaps DriverCapsOfAdapter
#include "drivers/directx/dxgkrnl/adapter.c"
#undef DxgkpGetDriverCaps
#include <hostrt.h>

LIST_ENTRY DxgkAdapterGlobalListHead;
KSPIN_LOCK DxgkAdapterGlobalListLock;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static NTSTATUS CapsStatus;
static ULONG Color, Queries, Width, Height;
static BOOLEAN OtherAsks, ChangeInQuery, OtherAsksAfterChange;

ULONG DxgkVidPnGetSourceOrientation(PDXGKRNL_ADAPTER Target, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return 0; }

static NTSTATUS Ask(ULONG Source, PVIDEO_POINTER_CAPABILITIES Caps)
{
    ULONG_PTR Returned;

    RtlZeroMemory(Caps, sizeof(*Caps));
    return DxgkpPointerControl(&Adapter, Source, IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES, Caps, 0, sizeof(*Caps), &Returned);
}

/* The second display asks while the first one waits for the answer of the driver */
NTSTATUS DxgkpGetDriverCaps(PDXGKRNL_ADAPTER Queried, PDXGK_DRIVERCAPS Caps)
{
    VIDEO_POINTER_CAPABILITIES Other;
    KIRQL Irql;

    Queries++;
    if (OtherAsks)
    {
        OtherAsks = FALSE;
        HOST_CHECK_MSG(Ask(1, &Other) == STATUS_SUCCESS, "the second display is told that there is no hardware pointer");
        HOST_CHECK_MSG(Other.MaxWidth == 64 && Other.MaxHeight == 48, "the second display is told a pointer of %ux%u",
                       (unsigned)Other.MaxWidth, (unsigned)Other.MaxHeight);
    }
    /* The answer of the driver itself is always one size */
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    RtlZeroMemory(Caps, DXGKP_DRIVERCAPS_QUERY_SIZE);
    Caps->PointerCaps.Color = Color;
    Caps->MaxPointerWidth = Width;
    Caps->MaxPointerHeight = Height;
    KeLowerIrql(Irql);
    if (ChangeInQuery)
    {
        DXGKARGCB_NOTIFYCURSORSUPPORTCHANGE Change = { &Adapter, 0 };

        /* The answer above is from before the change */
        ChangeInQuery = FALSE;
        Width = 128;
        Height = 96;
        HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
        if (OtherAsksAfterChange)
            HOST_CHECK(Ask(1, &Other) == STATUS_SUCCESS && Other.MaxWidth == 128 && Other.MaxHeight == 96);
    }
    return CapsStatus;
}

static NTSTATUS APIENTRY SetShape(HANDLE Device, const DXGKARG_SETPOINTERSHAPE *Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY SetPosition(HANDLE Device, const DXGKARG_SETPOINTERPOSITION *Args) { return STATUS_SUCCESS; }

static VOID Start(NTSTATUS Status, ULONG HasColor)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.MiniportContext = &Miniport;
    Adapter.VidPnCommitted = TRUE;
    Adapter.NumberOfVideoPresentSources = 2;
    CapsStatus = Status;
    Color = HasColor;
    Queries = 0;
    Width = 64;
    Height = 48;
    OtherAsks = FALSE;
}

static VOID TestShapeSize(VOID)
{
    VIDEO_POINTER_ATTRIBUTES Shape = { 0 };
    ULONG_PTR Returned;

    Start(STATUS_SUCCESS, 1);
    Shape.Flags = VIDEO_MODE_COLOR_POINTER;
    Shape.Width = 128;
    Shape.Height = 96;
    Shape.WidthInBytes = 128 * sizeof(ULONG);
    HOST_CHECK(DxgkpPointerControl(&Adapter, 0, IOCTL_VIDEO_SET_POINTER_ATTR, &Shape, sizeof(Shape), 0, &Returned) == STATUS_INVALID_PARAMETER);
}

/* The driver says that its pointer has changed: the next question asks it again, the one after that does not */
static VOID TestSupportChange(VOID)
{
    DXGKARGCB_NOTIFYCURSORSUPPORTCHANGE Change = { &Adapter, 0 };
    VIDEO_POINTER_CAPABILITIES Caps;

    Start(STATUS_SUCCESS, 1);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);

    Width = 128;
    Height = 96;
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);
    Change.VidPnSourceId = 2;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Queries == 1);

    Change.VidPnSourceId = 0;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Queries == 2);
    HOST_CHECK_MSG(Caps.MaxWidth == 128 && Caps.MaxHeight == 96, "the pointer is still %ux%u", (unsigned)Caps.MaxWidth, (unsigned)Caps.MaxHeight);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 128 && Caps.MaxHeight == 96 && Queries == 2);

    Color = 0;
    HOST_CHECK(DxgkCbNotifyCursorSupportChange(&Change) == STATUS_SUCCESS);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED && Ask(1, &Caps) == STATUS_NOT_SUPPORTED && Queries == 3);
}

/* The pointer changes while the driver answers: that answer is not the last one, also when another display has the new one already */
static VOID TestChangeInQuery(BOOLEAN Other)
{
    VIDEO_POINTER_CAPABILITIES Caps;
    ULONG Asked;

    Start(STATUS_SUCCESS, 1);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    ChangeInQuery = TRUE;
    OtherAsksAfterChange = Other;
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && !ChangeInQuery);

    Asked = Queries;
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Caps.MaxWidth == 128 && Caps.MaxHeight == 96, "other display %u: the pointer stays %ux%u", Other,
                   (unsigned)Caps.MaxWidth, (unsigned)Caps.MaxHeight);
    HOST_CHECK(Queries <= Asked + 1);
    Asked = Queries;
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 128 && Caps.MaxHeight == 96 && Queries == Asked);
}

#ifdef SINGLE_STEP
#define TRAP_FLAG 0x100ULL

typedef struct _POINTER_SIZE
{
    ULONG Width;
    ULONG Height;
} POINTER_SIZE;

static POINTER_SIZE Next;
static ULONG Step, ChangeStep, OtherWrong;
static BOOLEAN Changed;

static BOOLEAN Told(ULONG Source, POINTER_SIZE Size)
{
    VIDEO_POINTER_CAPABILITIES Caps;

    return Ask(Source, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == Size.Width && Caps.MaxHeight == Size.Height;
}

static VOID SetSize(POINTER_SIZE Size)
{
    DXGKARGCB_NOTIFYCURSORSUPPORTCHANGE Change = { &Adapter, 0 };

    Width = Size.Width;
    Height = Size.Height;
    if (DxgkCbNotifyCursorSupportChange(&Change) != STATUS_SUCCESS)
        HostFail("the change notice is refused");
}

/* After ChangeStep instructions of the first display the pointer changes and the second display asks. Nothing else runs at DISPATCH_LEVEL */
static VOID Interrupt(int Signal, siginfo_t *Info, void *Context)
{
    if (++Step < ChangeStep || KeGetCurrentIrql() >= DISPATCH_LEVEL)
        return;
    ((ucontext_t *)Context)->uc_mcontext.gregs[REG_EFL] &= ~TRAP_FLAG;
    Changed = TRUE;
    SetSize(Next);
    if (!Told(1, Next))
        OtherWrong++;
}

static NTSTATUS Interrupted(ULONG IoControlCode, PVOID Buffer, ULONG InputLength, ULONG OutputLength)
{
    ULONG_PTR Returned;
    NTSTATUS Status;

    Step = 0;
    __builtin_ia32_writeeflags_u64(__builtin_ia32_readeflags_u64() | TRAP_FLAG);
    Status = DxgkpPointerControl(&Adapter, 0, IoControlCode, Buffer, InputLength, OutputLength, &Returned);
    __builtin_ia32_writeeflags_u64(__builtin_ia32_readeflags_u64() & ~TRAP_FLAG);
    return Status;
}

/* The first display is told the old size or the new one, wherever the change comes in between */
static VOID TestChangeAtEveryStep(BOOLEAN Known, POINTER_SIZE Before, POINTER_SIZE After)
{
    VIDEO_POINTER_CAPABILITIES Caps;
    ULONG Mixed = 0, MixedWidth = 0, MixedHeight = 0, LaterWrong = 0;
    NTSTATUS Status;

    Next = After;
    OtherWrong = 0;
    for (ChangeStep = 1, Changed = TRUE; Changed; ChangeStep++)
    {
        Changed = FALSE;
        SetSize(Before);
        if (Known && !Told(1, Before))
            OtherWrong++;
        Status = Interrupted(IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES, &Caps, 0, sizeof(Caps));
        if (Status != STATUS_SUCCESS || !((Caps.MaxWidth == Before.Width && Caps.MaxHeight == Before.Height) ||
                                          (Changed && Caps.MaxWidth == After.Width && Caps.MaxHeight == After.Height)))
        {
            Mixed++;
            MixedWidth = Caps.MaxWidth;
            MixedHeight = Caps.MaxHeight;
        }
        if (Changed && (!Told(0, After) || !Told(1, After)))
            LaterWrong++;
    }
    HOST_CHECK(ChangeStep > 100);
    HOST_CHECK_MSG(Mixed == 0, "known %u: %ux%u changes to %ux%u, and %u times the answer is wrong, like %ux%u", Known, (unsigned)Before.Width,
                   (unsigned)Before.Height, (unsigned)After.Width, (unsigned)After.Height, (unsigned)Mixed, (unsigned)MixedWidth, (unsigned)MixedHeight);
    HOST_CHECK_MSG(OtherWrong == 0, "the second display is told a wrong size %u times", (unsigned)OtherWrong);
    HOST_CHECK_MSG(LaterWrong == 0, "a later answer is wrong %u times", (unsigned)LaterWrong);
}

/* A shape that neither size allows is refused, wherever the change comes in between */
static VOID TestShapeAtEveryStep(POINTER_SIZE Before, POINTER_SIZE After)
{
    static union { VIDEO_POINTER_ATTRIBUTES Attributes; UCHAR Bytes[sizeof(VIDEO_POINTER_ATTRIBUTES) + 128 * 96 * sizeof(ULONG)]; } Shape;
    ULONG Accepted = 0;

    Next = After;
    OtherWrong = 0;
    for (ChangeStep = 1, Changed = TRUE; Changed; ChangeStep++)
    {
        Changed = FALSE;
        SetSize(Before);
        if (!Told(1, Before))
            OtherWrong++;
        Shape.Attributes.Flags = VIDEO_MODE_COLOR_POINTER;
        Shape.Attributes.Width = 128;
        Shape.Attributes.Height = 96;
        Shape.Attributes.WidthInBytes = 128 * sizeof(ULONG);
        if (Interrupted(IOCTL_VIDEO_SET_POINTER_ATTR, &Shape, sizeof(Shape), 0) != STATUS_INVALID_PARAMETER)
            Accepted++;
    }
    HOST_CHECK(ChangeStep > 100 && OtherWrong == 0);
    HOST_CHECK_MSG(Accepted == 0, "%ux%u changes to %ux%u, and a shape of 128x96 is accepted %u times", (unsigned)Before.Width,
                   (unsigned)Before.Height, (unsigned)After.Width, (unsigned)After.Height, (unsigned)Accepted);
}

static VOID TestInterruptedDisplay(VOID)
{
    static const POINTER_SIZE Small = { 64, 48 }, Large = { 128, 96 }, Tall = { 64, 96 }, Wide = { 128, 48 };
    struct sigaction Action = { 0 };
    ULONG Known;

    Action.sa_sigaction = Interrupt;
    Action.sa_flags = SA_SIGINFO;
    sigemptyset(&Action.sa_mask);
    HOST_CHECK(sigaction(SIGTRAP, &Action, NULL) == 0);

    Start(STATUS_SUCCESS, 1);
    ExInitializeRundownProtection(&Adapter.ReverseCallbackRundownRef);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &Adapter.GlobalAdapterListEntry);
    KeInitializeMutex(&Adapter.MiniportCallbackMutex, 0);
    Adapter.MiniportCallbacksValid = TRUE;
    for (Known = 0; Known <= 1; Known++)
    {
        TestChangeAtEveryStep((BOOLEAN)Known, Small, Large);
        TestChangeAtEveryStep((BOOLEAN)Known, Large, Small);
    }
    TestShapeAtEveryStep(Tall, Wide);
    TestShapeAtEveryStep(Wide, Tall);
}
#endif

int main(void)
{
    VIDEO_POINTER_CAPABILITIES Caps;

    Miniport.InitData.s.DxgkDdiSetPointerShape = SetShape;
    Miniport.InitData.s.DxgkDdiSetPointerPosition = SetPosition;

    Start(STATUS_SUCCESS, 1);
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Caps.MaxHeight == 48 && Queries == 1);
    HOST_CHECK(Ask(1, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64 && Queries == 1);

    Start(STATUS_SUCCESS, 0);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED && Queries == 1);
    HOST_CHECK(Ask(1, &Caps) == STATUS_NOT_SUPPORTED && Queries == 1);

    Start(STATUS_UNSUCCESSFUL, 1);
    HOST_CHECK(Ask(0, &Caps) == STATUS_NOT_SUPPORTED);

    Start(STATUS_SUCCESS, 1);
    OtherAsks = TRUE;
    HOST_CHECK(Ask(0, &Caps) == STATUS_SUCCESS && Caps.MaxWidth == 64);
    HOST_CHECK(!OtherAsks && Ask(1, &Caps) == STATUS_SUCCESS);
    TestShapeSize();
    TestSupportChange();
    TestChangeInQuery(FALSE);
    TestChangeInQuery(TRUE);
#ifdef SINGLE_STEP
    TestInterruptedDisplay();
#endif
    return HOST_CHECK_DONE();
}
