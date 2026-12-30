#include <ntifs.h>
#include <ndk/ketypes.h>
#include <ndk/pstypes.h>
#include <internal/alpha/ke.h>
#include <internal/alpha/interrupt-control.h>
#include <reactos/alpha/pseh.h>
#include "seh.h"
#include "service.h"

#define KI_ALPHA_MAX_SERVICE_ARGUMENTS 31

typedef ULONG_PTR (NTAPI *PKI_ALPHA_REGISTER_SERVICE)(
    ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);

typedef struct _ALPHA_ZW_FRAME
{
    AlphaPsehRegistration Registration;
    struct _ALPHA_ZW_FRAME *Previous;
    PKTHREAD Thread;
    KPROCESSOR_MODE OldMode;
    UCHAR Entered;
} ALPHA_ZW_FRAME;

ALPHA_STATIC_ASSERT(sizeof(ALPHA_ZW_FRAME) <= 80, "Alpha Zw frame budget");

typedef struct _ALPHA_ZW_SLOT
{
    PKTHREAD Thread;
    ALPHA_ZW_FRAME *Head;
} ALPHA_ZW_SLOT;

static ALPHA_ZW_SLOT ZwSlots[512];
static volatile LONG ZwSlotLock;

extern DECLSPEC_NORETURN VOID KiAlphaTrapFailure(VOID);
extern NTSTATUS NTAPI KiAlphaCopyMemoryProtected(PVOID Dst, const VOID *Src, SIZE_T Bytes);
extern ULONG_PTR NTAPI KiAlphaInvokeSystemService(PVOID Routine, const ULONG_PTR *Arguments);
extern VOID NTAPI KiDeliverApc(KPROCESSOR_MODE DeliveryMode, PKEXCEPTION_FRAME ExceptionFrame, PKTRAP_FRAME TrapFrame);
extern PVOID KeUserApcDispatcher;
extern PVOID KeRaiseUserExceptionDispatcher;

static int UserSpan(ULONG_PTR Address, SIZE_T Bytes)
{
    const ULONG_PTR Low = 0x10000, High = UINT64_C(1) << 42;
    return Address >= Low && Address < High && Bytes <= High - Address;
}

static int UserCodeAddress(ULONG_PTR Address)
{
    return Address >= 0x10000 && Address < (UINT64_C(1) << 42) && !(Address & 3);
}

static int KernelSpan(ULONG_PTR Address, SIZE_T Bytes)
{
    const ULONG_PTR Base = UINT64_C(0xfffffc0000000000);
    return Address >= Base && Bytes <= UINTPTR_MAX - Address;
}

NTSTATUS NTAPI KiAlphaCopyFromUser(PVOID Dst, const VOID *UserSrc, SIZE_T Bytes)
{
    if (!Dst || !UserSrc || !KernelSpan((ULONG_PTR)Dst, Bytes) || !UserSpan((ULONG_PTR)UserSrc, Bytes))
        return STATUS_ACCESS_VIOLATION;
    if (!Bytes) return STATUS_SUCCESS;
    return KiAlphaCopyMemoryProtected(Dst, UserSrc, Bytes);
}

NTSTATUS NTAPI KiAlphaCopyToUser(PVOID UserDst, const VOID *Src, SIZE_T Bytes)
{
    if (!UserDst || !Src || !UserSpan((ULONG_PTR)UserDst, Bytes) || !KernelSpan((ULONG_PTR)Src, Bytes))
        return STATUS_ACCESS_VIOLATION;
    if (!Bytes) return STATUS_SUCCESS;
    return KiAlphaCopyMemoryProtected(UserDst, Src, Bytes);
}

static ALPHA_ZW_SLOT *FindZwSlot(PKTHREAD Thread, int Allocate)
{
    ALPHA_ZW_SLOT *FreeSlot = NULL;
    unsigned Index;
    for (Index = 0; Index < RTL_NUMBER_OF(ZwSlots); ++Index)
    {
        ALPHA_ZW_SLOT *Slot = ZwSlots + Index;
        if (Slot->Thread == Thread) return Slot;
        if (!FreeSlot && Allocate)
        {
            if (!Slot->Thread) FreeSlot = Slot;
            else if (Slot->Thread->State == Terminated && !Slot->Thread->Running)
            {
                Slot->Thread = NULL;
                Slot->Head = NULL;
                FreeSlot = Slot;
            }
        }
    }
    if (FreeSlot && Allocate)
    {
        FreeSlot->Thread = Thread;
        FreeSlot->Head = NULL;
    }
    return FreeSlot;
}

static void PopZwFrame(PKTHREAD Thread)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    ALPHA_ZW_SLOT *Slot;
    ALPHA_ZW_FRAME *Frame;
    KPROCESSOR_MODE OldMode;
    while (__atomic_exchange_n(&ZwSlotLock, 1, __ATOMIC_ACQUIRE) != 0)
        __asm__ __volatile__("mb" ::: "memory");
    Slot = Thread ? FindZwSlot(Thread, 0) : NULL;
    Frame = Slot ? Slot->Head : NULL;
    if (!Slot || !Frame || !Frame->Entered || Frame->Thread != Thread)
    {
        __atomic_store_n(&ZwSlotLock, 0, __ATOMIC_RELEASE);
        KiAlphaTrapFailure();
    }
    OldMode = Frame->OldMode;
    Frame->Entered = 0;
    Slot->Head = Frame->Previous;
    if (!Slot->Head) Slot->Thread = NULL;
    __atomic_store_n(&ZwSlotLock, 0, __ATOMIC_RELEASE);
    if (!KiAlphaLeaveZwMode(Thread, OldMode))
        KiAlphaTrapFailure();
    (void)KiAlphaRestoreInterrupts(Prior);
}

long KiAlphaZwCleanup(struct _EXCEPTION_POINTERS *Information, int Unwind)
{
    UNREFERENCED_PARAMETER(Information);
    if (Unwind) PopZwFrame(KeGetCurrentThread());
    return 0;
}

VOID NTAPI KiAlphaZwEnter(ALPHA_ZW_FRAME *Frame, ULONG_PTR FrameBase, ULONG_PTR Begin, ULONG_PTR End)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KI_ALPHA_INTERRUPT_STATE Prior;
    ALPHA_ZW_SLOT *Slot;
    if (!Thread || !Frame) KiAlphaTrapFailure();
    RtlZeroMemory(Frame, sizeof(*Frame));
    Frame->Registration.Frame = FrameBase;
    Frame->Registration.Begin = Begin;
    Frame->Registration.End = End;
    Frame->Registration.Callback = (uintptr_t)KiAlphaZwCleanup;
    Frame->Registration.Target = 0;
    Frame->Thread = Thread;
    Prior = KiAlphaSaveAndDisableInterrupts();
    while (__atomic_exchange_n(&ZwSlotLock, 1, __ATOMIC_ACQUIRE) != 0)
        __asm__ __volatile__("mb" ::: "memory");
    Slot = FindZwSlot(Thread, 1);
    if (!Slot || !KiAlphaEnterZwMode(Thread, &Frame->OldMode))
    {
        __atomic_store_n(&ZwSlotLock, 0, __ATOMIC_RELEASE);
        KiAlphaTrapFailure();
    }
    if (Frame->OldMode == UserMode)
        Slot->Head = NULL;
    Frame->Previous = Slot->Head;
    Frame->Entered = 1;
    Slot->Head = Frame;
    __atomic_store_n(&ZwSlotLock, 0, __ATOMIC_RELEASE);
    (void)KiAlphaRestoreInterrupts(Prior);
    if (KiAlphaGetSehEnvironment() && !AlphaPsehPush(&Frame->Registration))
        KiAlphaTrapFailure();
}

VOID NTAPI KiAlphaZwLeave(ALPHA_ZW_FRAME *Frame)
{
    if (!Frame) KiAlphaTrapFailure();
    if (Frame->Registration.Active) AlphaPsehFinish(&Frame->Registration, 0);
    else PopZwFrame(KeGetCurrentThread());
}

static void KiAlphaDeliverUserApcs(PKTRAP_FRAME Frame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    while (Thread && Frame)
    {
        KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
        BOOLEAN Pending = Thread->ApcState.UserApcPending;
        (void)KiAlphaRestoreInterrupts(Prior);
        if (!Pending) break;
        {
            KIRQL OldIrql;
            KeRaiseIrql(APC_LEVEL, &OldIrql);
            KiDeliverApc(UserMode, NULL, Frame);
            KeLowerIrql(PASSIVE_LEVEL);
        }
    }
}

static DECLSPEC_NOINLINE ULONG_PTR KiAlphaDispatchStackService(
    const KTRAP_FRAME *Frame, PVOID Routine, ULONG Count)
{
    ULONG_PTR Arguments[32] = {0};
    NTSTATUS Status;
    if (Frame->Context.IntSp & 15)
        return (ULONG_PTR)(LONG_PTR)STATUS_DATATYPE_MISALIGNMENT;
    Arguments[0] = Frame->Context.IntA0;
    Arguments[1] = Frame->Context.IntA1;
    Arguments[2] = Frame->Context.IntA2;
    Arguments[3] = Frame->Context.IntA3;
    Arguments[4] = Frame->Context.IntA4;
    Arguments[5] = Frame->Context.IntA5;
    Status = KiAlphaCopyFromUser(&Arguments[6], (const VOID *)(ULONG_PTR)Frame->Context.IntSp,
        (Count - 6) * sizeof(ULONG_PTR));
    if (!NT_SUCCESS(Status))
        return (ULONG_PTR)(LONG_PTR)Status;
    return KiAlphaInvokeSystemService(Routine, Arguments);
}

static DECLSPEC_NOINLINE ULONG_PTR KiAlphaDispatchSystemService(
    const KTHREAD *Thread, PKTRAP_FRAME Frame)
{
    ULONG64 Raw = Frame->Context.IntV0;
    ULONG Service, Table, Index, Bytes, Count;
    const KSERVICE_TABLE_DESCRIPTOR *Descriptor;
    ULONG_PTR Routine;
    if (Raw >> 32)
        return (ULONG_PTR)(LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    Service = (ULONG)Raw;
    Table = Service >> TABLE_OFFSET_BITS;
    Index = Service & SERVICE_NUMBER_MASK;
    if (Table >= SSDT_MAX_ENTRIES)
        return (ULONG_PTR)(LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    if (Table && !Thread->GuiThread)
    {
        extern NTSTATUS NTAPI PsConvertToGuiThread(VOID);
        NTSTATUS ConvStatus;
        if ((ULONG_PTR)Thread->StackBase - Thread->StackLimit >= 2 * KERNEL_STACK_SIZE)
            ((PKTHREAD)Thread)->LargeStack = TRUE;
        ConvStatus = PsConvertToGuiThread();
        if (!NT_SUCCESS(ConvStatus) && ConvStatus != STATUS_ALREADY_WIN32)
            return (ULONG_PTR)(LONG_PTR)ConvStatus;
    }
    if (Table == 1 && Thread->Teb != NULL)
    {
        extern VOID (NTAPI *KeGdiFlushUserBatch)(VOID);
        ULONG BatchCount = 0;
        if (KeGdiFlushUserBatch != NULL &&
            NT_SUCCESS(KiAlphaCopyFromUser(&BatchCount,
                &((PTEB)Thread->Teb)->GdiBatchCount, sizeof(BatchCount))) &&
            BatchCount != 0)
        {
            KeGdiFlushUserBatch();
        }
    }
    Descriptor = &(Thread->GuiThread ? KeServiceDescriptorTableShadow : KeServiceDescriptorTable)[Table];
    if (!Descriptor->Base || !Descriptor->Number || Index >= Descriptor->Limit)
        return (ULONG_PTR)(LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    Bytes = Descriptor->Number[Index];
    Routine = Descriptor->Base[Index];
    if ((Bytes & (sizeof(ULONG_PTR) - 1)) ||
        Bytes / sizeof(ULONG_PTR) > KI_ALPHA_MAX_SERVICE_ARGUMENTS ||
        Routine < UINT64_C(0xfffffc0000000000) || (Routine & 3))
        return (ULONG_PTR)(LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    Count = Bytes / sizeof(ULONG_PTR);
    if (Count <= 6)
    {
        return ((PKI_ALPHA_REGISTER_SERVICE)Routine)(
            Frame->Context.IntA0, Frame->Context.IntA1, Frame->Context.IntA2,
            Frame->Context.IntA3, Frame->Context.IntA4, Frame->Context.IntA5);
    }
    return KiAlphaDispatchStackService(Frame, (PVOID)Routine, Count);
}

int NTAPI KiAlphaSystemServiceHandler(PKTRAP_FRAME Frame, void *Context)
{
    PKTHREAD Thread = KeGetCurrentThread();
    ULONG_PTR Result;
    UNREFERENCED_PARAMETER(Context);
    if (!Thread || !Frame || !(Frame->Pal.Ps & 8) ||
        KeGetCurrentIrql() != PASSIVE_LEVEL || !KiAlphaServiceFrameActive(Thread, Frame))
        KiAlphaTrapFailure();
    ++KeGetCurrentPrcb()->KeSystemCalls;
    Result = KiAlphaDispatchSystemService(Thread, Frame);
    Frame->Context.IntV0 = Result;
    {
        extern VOID NTAPI KiAlphaDrainTimerRequest(VOID);
        extern NTSTATUS NTAPI NtYieldExecution(VOID);
        PKPRCB Prcb = KeGetCurrentPrcb();
        KiAlphaDrainTimerRequest();
        if (Prcb && (Prcb->QuantumEnd || Prcb->NextThread))
        {
            Prcb->QuantumEnd = FALSE;
            NtYieldExecution();
        }
    }
    if (Thread->ApcState.KernelApcPending && !Thread->SpecialApcDisable)
    {
        KIRQL OldIrql;
        KeRaiseIrql(APC_LEVEL, &OldIrql);
        KiDeliverApc(KernelMode, NULL, NULL);
        KeLowerIrql(OldIrql);
    }
    if (KeGetCurrentIrql() != PASSIVE_LEVEL ||
        Thread->ApcStateIndex != OriginalApcEnvironment ||
        Thread->CombinedApcDisable ||
        Thread->PreviousMode != UserMode ||
        !KiAlphaServiceFrameActive(Thread, Frame))
        KiAlphaTrapFailure();
    KiAlphaDeliverUserApcs(Frame);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL ||
        Thread->ApcStateIndex != OriginalApcEnvironment ||
        Thread->CombinedApcDisable ||
        Thread->PreviousMode != UserMode ||
        !KiAlphaServiceFrameActive(Thread, Frame))
        KiAlphaTrapFailure();
    return 1;
}

int NTAPI KiAlphaInstallSystemServiceHandler(void)
{
    return KiAlphaSetUserApcHook(KiAlphaDeliverUserApcs) &&
        KiAlphaSetServiceHandler(KiAlphaSystemServiceHandler, NULL);
}

NTSTATUS NTAPI KiAlphaInitializeUserApc(
    PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME Frame,
    PKNORMAL_ROUTINE NormalRoutine,
    PVOID NormalContext,
    PVOID SystemArgument1,
    PVOID SystemArgument2)
{
    CONTEXT Context = {0};
    ULONG_PTR Stack;
    NTSTATUS Status;
    if (ExceptionFrame || !Frame || !(Frame->Pal.Ps & 8))
        return STATUS_INVALID_PARAMETER;
    if (!UserCodeAddress((ULONG_PTR)NormalRoutine) ||
        !UserCodeAddress((ULONG_PTR)KeUserApcDispatcher) ||
        Frame->Context.IntSp < 0x10000 + sizeof(Context) ||
        Frame->Context.IntSp >= (UINT64_C(1) << 42))
        return STATUS_ACCESS_VIOLATION;
    Stack = (Frame->Context.IntSp - sizeof(Context)) & ~UINT64_C(15);
    Context.ContextFlags = CONTEXT_FULL;
    KeTrapFrameToContext(Frame, NULL, &Context);
    Status = KiAlphaCopyToUser((PVOID)Stack, &Context, sizeof(Context));
    if (!NT_SUCCESS(Status))
        return Status;
    Frame->Context.IntA0 = (ULONG_PTR)NormalContext;
    Frame->Context.IntA1 = (ULONG_PTR)SystemArgument1;
    Frame->Context.IntA2 = (ULONG_PTR)SystemArgument2;
    Frame->Context.IntA3 = (ULONG_PTR)NormalRoutine;
    Frame->Context.IntSp = Stack;
    Frame->Context.Fir = (ULONG_PTR)KeUserApcDispatcher;
    Frame->Context.IntT12 = (ULONG_PTR)KeUserApcDispatcher;
    Frame->Context.IntRa = 0;
    Frame->UserSp = Stack;
    Frame->Pal.Pc = (ULONG_PTR)KeUserApcDispatcher;
    return STATUS_SUCCESS;
}

VOID NTAPI KiInitializeUserApc(
    PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME Frame,
    PKNORMAL_ROUTINE NormalRoutine,
    PVOID NormalContext,
    PVOID SystemArgument1,
    PVOID SystemArgument2)
{
    if (!NT_SUCCESS(KiAlphaInitializeUserApc(ExceptionFrame, Frame, NormalRoutine,
        NormalContext, SystemArgument1, SystemArgument2)))
        KiAlphaTrapFailure();
}

NTSTATUS NTAPI KeRaiseUserException(NTSTATUS ExceptionCode)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME Frame = Thread ? Thread->TrapFrame : NULL;
    NTSTATUS Status;
    if (!Thread || !Thread->Teb || !Frame || !KiAlphaServiceFrameActive(Thread, Frame) ||
        !UserCodeAddress((ULONG_PTR)KeRaiseUserExceptionDispatcher))
        return STATUS_UNSUCCESSFUL;
    Status = KiAlphaCopyToUser(&((PTEB)Thread->Teb)->ExceptionCode,
        &ExceptionCode, sizeof(ExceptionCode));
    if (!NT_SUCCESS(Status))
        return Status;
    Frame->Context.Fir = (ULONG_PTR)KeRaiseUserExceptionDispatcher;
    Frame->Context.IntT12 = (ULONG_PTR)KeRaiseUserExceptionDispatcher;
    Frame->Pal.Pc = (ULONG_PTR)KeRaiseUserExceptionDispatcher;
    return ExceptionCode;
}
