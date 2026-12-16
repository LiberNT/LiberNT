/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DirectMusic UART stream plays a package event without taking its spin lock twice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/backpln/portcls/private.hpp"
#define private public
#define protected public
#include "drivers/wdm/audio/backpln/portcls/miniport_dmus.cpp"
#undef private
#undef protected
#include <hostrt.h>
#include <setjmp.h>

static jmp_buf Stuck;
static int TakenTwice, Returned;
static BYTE Played[64];
static ULONG PlayedLength;

/* The processor that holds a spin lock would spin on it for ever */
extern "C" VOID FASTCALL KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (*SpinLock)
    {
        TakenTwice++;
        longjmp(Stuck, 1);
    }
    *SpinLock = 1;
}

class Allocator : public IAllocatorMXF
{
public:
    STDMETHODIMP QueryInterface(REFIID InterfaceId, PVOID *Interface) { return STATUS_UNSUCCESSFUL; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    IMP_IAllocatorMXF;
};

STDMETHODIMP_(NTSTATUS) Allocator::PutMessage(PDMUS_KERNEL_EVENT Event) { Returned++; return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Allocator::SetState(KSSTATE State) { return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Allocator::ConnectOutput(PMXF Sink) { return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Allocator::DisconnectOutput(PMXF Sink) { return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Allocator::GetMessage(PDMUS_KERNEL_EVENT *Event) { return STATUS_UNSUCCESSFUL; }
STDMETHODIMP_(USHORT) Allocator::GetBufferSize() { return 0; }
STDMETHODIMP_(NTSTATUS) Allocator::GetBuffer(PBYTE *Buffer) { return STATUS_UNSUCCESSFUL; }
STDMETHODIMP_(NTSTATUS) Allocator::PutBuffer(PBYTE Buffer) { return STATUS_SUCCESS; }

/* The port takes every byte the stream hands to its synchronized write */
class Port : public IInterruptSync
{
public:
    STDMETHODIMP QueryInterface(REFIID InterfaceId, PVOID *Interface) { return STATUS_UNSUCCESSFUL; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    IMP_IInterruptSync;
};

STDMETHODIMP_(NTSTATUS) Port::CallSynchronizedRoutine(PINTERRUPTSYNCROUTINE Routine, PVOID DynamicContext)
{
    PSYNCWRITECONTEXT Context = static_cast<PSYNCWRITECONTEXT>(DynamicContext);

    RtlCopyMemory(Played + PlayedLength, Context->BufferAddress, Context->Length);
    PlayedLength += Context->Length;
    *Context->BytesRead = Context->Length;
    return STATUS_SUCCESS;
}
STDMETHODIMP_(PKINTERRUPT) Port::GetKInterrupt() { return NULL; }
STDMETHODIMP_(NTSTATUS) Port::Connect() { return STATUS_SUCCESS; }
STDMETHODIMP_(VOID) Port::Disconnect() {}
STDMETHODIMP_(NTSTATUS) Port::RegisterServiceRoutine(PINTERRUPTSYNCROUTINE Routine, PVOID Context, BOOLEAN First) { return STATUS_SUCCESS; }

static void Short(PDMUS_KERNEL_EVENT Event, BYTE A, BYTE B, BYTE C, PDMUS_KERNEL_EVENT Next)
{
    RtlZeroMemory(Event, sizeof(*Event));
    Event->cbEvent = 3;
    Event->uData.abData[0] = A;
    Event->uData.abData[1] = B;
    Event->uData.abData[2] = C;
    Event->pNextEvt = Next;
}

int main()
{
    static const BYTE Expected[] = { 0x90, 0x3C, 0x7F, 0xB0, 0x07, 0x64, 0x90, 0x40, 0x7F, 0x80, 0x40, 0x00 };
    static Allocator FreePool;
    static Port Hardware;
    alignas(16) static UCHAR MiniportStorage[sizeof(CMiniportDMusUART)], StreamStorage[sizeof(CMiniportDMusUARTStream)];
    CMiniportDMusUART *Miniport = reinterpret_cast<CMiniportDMusUART *>(MiniportStorage);
    CMiniportDMusUARTStream *Stream = ::new (static_cast<void *>(StreamStorage)) CMiniportDMusUARTStream;
    DMUS_KERNEL_EVENT First, Package, Last, Inner1, Inner2;

    Short(&Inner2, 0x80, 0x40, 0x00, NULL);
    Short(&Inner1, 0x90, 0x40, 0x7F, &Inner2);
    Short(&Last, 0xB0, 0x07, 0x64, NULL);
    RtlZeroMemory(&Package, sizeof(Package));
    Package.cbEvent = 2 * sizeof(PBYTE);
    SET_PACKAGE_EVT(&Package);
    Package.uData.pPackageEvt = &Inner1;
    Package.pNextEvt = &Last;
    Short(&First, 0x90, 0x3C, 0x7F, &Package);

    Miniport->m_UseIRQ = TRUE;
    Miniport->m_pInterruptSync = &Hardware;
    Stream->m_pMiniport = Miniport;
    Stream->m_AllocatorMXF = &FreePool;
    Stream->m_DMKEvtQueue = &First;
    KeInitializeSpinLock(&Stream->m_DpcSpinLock);
    HostIrql = DISPATCH_LEVEL;
    if (!setjmp(Stuck))
        Stream->ConsumeEvents();

    HOST_CHECK_MSG(!TakenTwice, "the stream took its spin lock again while it held it");
    HOST_CHECK_MSG(PlayedLength == sizeof(Expected) && !memcmp(Played, Expected, sizeof(Expected)),
                   "%u bytes of the queue and of the package were played", (unsigned)PlayedLength);
    HOST_CHECK_MSG(Returned == 5 && !Stream->m_DMKEvtQueue, "%d of 5 events went back to the allocator", Returned);
    return HOST_CHECK_DONE();
}
