/*
 * PROJECT:     LiberNT boot loader tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the freestanding LoongArch64 SDK on UEFI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include "firmware.h"
#include <loongarch64/uart.h>

C_ASSERT(PAGE_SHIFT == EFI_PAGE_SHIFT);
C_ASSERT(PAGE_SIZE == EFI_PAGE_SIZE);
C_ASSERT(sizeof(MMPTE) == 8);
C_ASSERT(sizeof(PMMPDE) == sizeof(PVOID));
C_ASSERT(sizeof(PKEXCEPTION_FRAME) == sizeof(PVOID));
C_ASSERT(sizeof(PKCALLOUT_FRAME) == sizeof(PVOID));
C_ASSERT(sizeof(MM_SYSTEM_RANGE_START) == sizeof(PVOID));
C_ASSERT(sizeof(MM_HIGHEST_USER_ADDRESS) == sizeof(PVOID));
C_ASSERT(__builtin_types_compatible_p(__typeof__(&MM_HIGHEST_USER_ADDRESS), PVOID *));
C_ASSERT(sizeof(MM_USER_PROBE_ADDRESS) == sizeof(ULONG_PTR));
C_ASSERT(sizeof(LDT_ENTRY) == 8);
C_ASSERT(sizeof(CONTEXT) == 0x520);
C_ASSERT(__alignof(CONTEXT) == 16);
C_ASSERT(CONTEXT_FULL == 0x800007);
C_ASSERT(FIELD_OFFSET(CONTEXT, ContextFlags) == 0);
C_ASSERT(FIELD_OFFSET(CONTEXT, R0) == 0x08);
C_ASSERT(FIELD_OFFSET(CONTEXT, Ra) == 0x10);
C_ASSERT(FIELD_OFFSET(CONTEXT, Tp) == 0x18);
C_ASSERT(FIELD_OFFSET(CONTEXT, Sp) == 0x20);
C_ASSERT(FIELD_OFFSET(CONTEXT, A0) == 0x28);
C_ASSERT(FIELD_OFFSET(CONTEXT, A1) == 0x30);
C_ASSERT(FIELD_OFFSET(CONTEXT, A2) == 0x38);
C_ASSERT(FIELD_OFFSET(CONTEXT, A3) == 0x40);
C_ASSERT(FIELD_OFFSET(CONTEXT, A4) == 0x48);
C_ASSERT(FIELD_OFFSET(CONTEXT, A5) == 0x50);
C_ASSERT(FIELD_OFFSET(CONTEXT, A6) == 0x58);
C_ASSERT(FIELD_OFFSET(CONTEXT, A7) == 0x60);
C_ASSERT(FIELD_OFFSET(CONTEXT, T0) == 0x68);
C_ASSERT(FIELD_OFFSET(CONTEXT, T1) == 0x70);
C_ASSERT(FIELD_OFFSET(CONTEXT, T2) == 0x78);
C_ASSERT(FIELD_OFFSET(CONTEXT, T3) == 0x80);
C_ASSERT(FIELD_OFFSET(CONTEXT, T4) == 0x88);
C_ASSERT(FIELD_OFFSET(CONTEXT, T5) == 0x90);
C_ASSERT(FIELD_OFFSET(CONTEXT, T6) == 0x98);
C_ASSERT(FIELD_OFFSET(CONTEXT, T7) == 0xA0);
C_ASSERT(FIELD_OFFSET(CONTEXT, T8) == 0xA8);
C_ASSERT(FIELD_OFFSET(CONTEXT, X0) == 0xB0);
C_ASSERT(FIELD_OFFSET(CONTEXT, Fp) == 0xB8);
C_ASSERT(FIELD_OFFSET(CONTEXT, S0) == 0xC0);
C_ASSERT(FIELD_OFFSET(CONTEXT, S1) == 0xC8);
C_ASSERT(FIELD_OFFSET(CONTEXT, S2) == 0xD0);
C_ASSERT(FIELD_OFFSET(CONTEXT, S3) == 0xD8);
C_ASSERT(FIELD_OFFSET(CONTEXT, S4) == 0xE0);
C_ASSERT(FIELD_OFFSET(CONTEXT, S5) == 0xE8);
C_ASSERT(FIELD_OFFSET(CONTEXT, S6) == 0xF0);
C_ASSERT(FIELD_OFFSET(CONTEXT, S7) == 0xF8);
C_ASSERT(FIELD_OFFSET(CONTEXT, S8) == 0x100);
C_ASSERT(FIELD_OFFSET(CONTEXT, Pc) == 0x108);
C_ASSERT(FIELD_OFFSET(CONTEXT, F) == 0x110);
C_ASSERT(FIELD_OFFSET(CONTEXT, F[31]) == 0x208);
C_ASSERT(FIELD_OFFSET(CONTEXT, Fcc) == 0x510);
C_ASSERT(FIELD_OFFSET(CONTEXT, Fcsr) == 0x518);
C_ASSERT(sizeof(KNONVOLATILE_CONTEXT_POINTERS) == 0x98);
C_ASSERT(FIELD_OFFSET(KNONVOLATILE_CONTEXT_POINTERS, Ra) == 0x50);
C_ASSERT(FIELD_OFFSET(KNONVOLATILE_CONTEXT_POINTERS, F24) == 0x58);
C_ASSERT(sizeof(RUNTIME_FUNCTION) == 8);
C_ASSERT(FIELD_OFFSET(RUNTIME_FUNCTION, UnwindData) == 4);

#define CHECK(Condition) do { if (!(Condition)) return __LINE__; } while (0)

static ULONG
TestSerial(VOID)
{
    UCHAR Registers[8] = {0};
    SERIAL_PORT_REDIRECTION_TABLE Table = {0};

    Table.Header.Length = sizeof(Table);
    Table.Header.Signature = SPCR_SIGNATURE;
    Table.BaseAddress.AccessSize = 1;
    Table.BaseAddress.BitWidth = 32;
    CHECK(!La64SerialPort(&Table));
    Table.BaseAddress.Address.QuadPart = (ULONG_PTR)Registers;
    CHECK(La64SerialPort(&Table) == Registers);
    Table.Header.Length--;
    CHECK(!La64SerialPort(&Table));
    Table.Header.Length++;
    Table.InterfaceType = 3;
    CHECK(!La64SerialPort(&Table));
    Table.InterfaceType = 0;
    Table.BaseAddress.AddressSpaceID = 1;
    CHECK(!La64SerialPort(&Table));
    Table.BaseAddress.AddressSpaceID = 0;
    Table.BaseAddress.AccessSize = 3;
    CHECK(!La64SerialPort(&Table));
    Table.BaseAddress.AccessSize = 1;
    Table.BaseAddress.Address.QuadPart = -1;
    CHECK(!La64SerialPort(&Table));
    CHECK(!La64SerialWrite(NULL, 'A'));
    Registers[LINE_STATUS_REGISTER] = SERIAL_LSR_THRE;
    Registers[LINE_CONTROL_REGISTER] = SERIAL_LCR_DLAB;
    CHECK(!La64SerialWrite(Registers, 'A'));
    CHECK(Registers[TRANSMIT_HOLDING_REGISTER] == 0);
    Registers[LINE_CONTROL_REGISTER] = 0;
    CHECK(La64SerialWrite(Registers, 'B'));
    CHECK(Registers[TRANSMIT_HOLDING_REGISTER] == 'B');
    return 0;
}

static ULONG
TestBits(VOID)
{
    volatile ULONG64 Input = 0x8000000000400200ULL;
    ULONG Index;

    CHECK(BitScanForward64(&Index, Input) && Index == 9);
    CHECK(BitScanReverse64(&Index, Input) && Index == 63);
    CHECK(__ull_rshift(Input, 0) == Input);
    CHECK(__ull_rshift(Input, 32) == 0x80000000ULL);
    CHECK(__ull_rshift(Input, 63) == 1);
    CHECK(__ull_rshift(Input, 64) == Input);
    CHECK(__ull_rshift(Input, 127) == 1);
    CHECK(__ull_rshift(Input, -1) == 1);
    CHECK(BitScanForward(&Index, (ULONG)Input) && Index == 9);
    CHECK(BitScanReverse(&Index, (ULONG)Input) && Index == 22);
    Input = 0;
    CHECK(!BitScanForward64(&Index, Input));
    CHECK(!BitScanReverse64(&Index, Input));
    Input = 0x123456789ABCDEF0ULL;
    CHECK(_byteswap_ushort((USHORT)Input) == 0xF0DE);
    CHECK(_byteswap_ulong((ULONG)Input) == 0xF0DEBC9AUL);
    CHECK(_byteswap_uint64(Input) == 0xF0DEBC9A78563412ULL);
    return 0;
}

static ULONG
TestInterlocked(VOID)
{
    volatile LONG Count = 2;
    volatile LONG64 Wide = 0x100000000LL;
    LONG First, Second;
    PVOID volatile Pointer = &First;

    CHECK(InterlockedExchangeAdd(&Count, 3) == 2);
    CHECK(Count == 5);
    CHECK(InterlockedAdd(&Count, -1) == 4);
    CHECK(Count == 4);
    CHECK(InterlockedIncrement64(&Wide) == 0x100000001LL);
    CHECK(InterlockedExchangeAdd64(&Wide, -2) == 0x100000001LL);
    CHECK(Wide == 0xFFFFFFFFLL);
    CHECK(InterlockedCompareExchange64(&Wide, 0, 1) == 0xFFFFFFFFLL);
    CHECK(Wide == 0xFFFFFFFFLL);
    CHECK(InterlockedCompareExchange64(&Wide, -5, 0xFFFFFFFFLL) == 0xFFFFFFFFLL);
    CHECK(Wide == -5);
    CHECK(InterlockedAdd64(&Wide, 0x100000005LL) == 0x100000000LL);
    CHECK(!InterlockedBitTestAndSet64(&Wide, 63));
    CHECK((ULONG64)Wide == 0x8000000100000000ULL);
    CHECK(InterlockedBitTestAndReset64(&Wide, 63));
    CHECK(Wide == 0x100000000LL);
    CHECK(InterlockedCompareExchangePointer(&Pointer, NULL, &Second) == &First);
    CHECK(Pointer == &First);
    CHECK(InterlockedExchangePointer(&Pointer, &Second) == &First);
    CHECK(Pointer == &Second);
    return 0;
}

static ULONG
TestAccess(VOID)
{
    volatile UCHAR Byte;
    volatile USHORT Half;
    volatile ULONG Word;
    volatile ULONG64 Wide;
    volatile ULONG Bank[4] = {1, 2, 3, 4};
    ULONG Buffer[2] = {0, 0};

    WriteUCharRelease(&Byte, 0x81);
    CHECK((ULONG_PTR)MM_LOWEST_USER_ADDRESS == 0x10000);
    CHECK(ReadUCharAcquire(&Byte) == 0x81);
    WriteUShortRelease(&Half, 0x8001);
    CHECK(ReadUShortAcquire(&Half) == 0x8001);
    WriteULongRelease(&Word, 0x80000001UL);
    CHECK(ReadULongAcquire(&Word) == 0x80000001UL);
    WriteULong64Release(&Wide, 0xFEDCBA9876543210ULL);
    CHECK(ReadULong64Acquire(&Wide) == 0xFEDCBA9876543210ULL);
    KeMemoryBarrierWithoutFence();
    MemoryBarrier();
    _InstructionSynchronizationBarrier();
    MEMORY_BARRIER();
    WRITE_REGISTER_NOFENCE_UCHAR(&Byte, 0xFF);
    CHECK(READ_REGISTER_UCHAR(&Byte) == 0xFF);
    WRITE_REGISTER_USHORT(&Half, 0xFEDC);
    CHECK(READ_REGISTER_NOFENCE_USHORT(&Half) == 0xFEDC);
    WRITE_REGISTER_ULONG64(&Wide, 0x12345678ABCDEF00ULL);
    CHECK(READ_REGISTER_ULONG64(&Wide) == 0x12345678ABCDEF00ULL);
    READ_REGISTER_BUFFER_ULONG(Bank + 1, Buffer, 0);
    CHECK(!Buffer[0] && !Buffer[1]);
    READ_REGISTER_BUFFER_ULONG(Bank + 1, Buffer, 2);
    CHECK(Buffer[0] == 2 && Buffer[1] == 3);
    Buffer[0] = 8;
    Buffer[1] = 9;
    WRITE_REGISTER_BUFFER_ULONG(Bank + 1, Buffer, 0);
    CHECK(Bank[1] == 2 && Bank[2] == 3);
    WRITE_REGISTER_BUFFER_ULONG(Bank + 1, Buffer, 2);
    CHECK(Bank[0] == 1 && Bank[1] == 8 && Bank[2] == 9 && Bank[3] == 4);
    return 0;
}

EFI_STATUS
EFIAPI
EfiMain(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System)
{
    EFI_LOADED_IMAGE_PROTOCOL *Image;
    EFI_STATUS Status = BlCheckImage(Handle, System, &Image);
    ULONG Failure;

    if (EFI_ERROR(Status))
        return Status;
    Failure = TestSerial();
    if (!Failure)
    {
        BlPrint(System, L"LA64 serial access passed\r\n");
        Failure = TestBits();
    }
    if (!Failure)
    {
        BlPrint(System, L"LA64 bit operations passed\r\n");
        Failure = TestInterlocked();
    }
    if (!Failure)
    {
        BlPrint(System, L"LA64 interlocked operations passed\r\n");
        Failure = TestAccess();
    }
    if (Failure)
    {
        BlPrint(System, L"LA64 ERROR SDK test line=");
        BlPrintHex(System, Failure);
        BlPrint(System, L"\r\n");
        return EFI_ABORTED;
    }
    BlPrint(System, L"LA64 memory access passed\r\n");
    return EFI_SUCCESS;
}
