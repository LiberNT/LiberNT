/*
 * PROJECT:     LiberNT Loongson I2C controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Execute controller-initiated I2C sequences on LS7A byte registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lsi2c.h"

#define LS_PRESCALE_LOW  0
#define LS_PRESCALE_HIGH 1
#define LS_CONTROL       2
#define LS_DATA          3
#define LS_COMMAND       4
#define LS_STATUS        4
#define LS_ENABLE        0x80
#define LS_IRQ_ENABLE    0x40
#define LS_MASTER        0x20
#define LS_START         0x80
#define LS_STOP          0x40
#define LS_READ          0x20
#define LS_WRITE         0x10
#define LS_LAST          0x08
#define LS_CLEAR         0x01
#define LS_NACK          0x80
#define LS_BUSY          0x40
#define LS_LOST          0x20
#define LS_PENDING       0x02
#define LS_DONE          0x01
#define LS_PCLK          50000000UL
#define LS_TIMEOUT_100NS 10000000ULL

NTSTATUS
LsI2cConfigure(PUCHAR Descriptor, ULONG Length, PLSI2C_TARGET Target)
{
    PPNP_SERIAL_BUS_DESCRIPTOR Bus = (PPNP_SERIAL_BUS_DESCRIPTOR)Descriptor;
    ULONG Speed, Divisor;

    if (!Descriptor || Length < 18 || Bus->Length < 15 || Bus->Length > Length - 3 ||
        Bus->TypeDataLength < 6 || Bus->TypeDataLength > Bus->Length - 9)
        return STATUS_INVALID_PARAMETER;
    if (Bus->Tag != SERIAL_BUS_DESCRIPTOR || Bus->SerialBusType != SERIAL_BUS_I2C_DESCRIPTOR_TYPE ||
        (Bus->GeneralFlags & 1) || Bus->TypeSpecificFlags || Descriptor[17] ||
        Descriptor[16] < 8 || Descriptor[16] >= 0x78)
        return STATUS_NOT_SUPPORTED;
    RtlCopyMemory(&Speed, Descriptor + 12, sizeof(Speed));
    if (!Speed || Speed > 400000)
        return STATUS_NOT_SUPPORTED;
    Divisor = (LS_PCLK / 5 + Speed - 1) / Speed;
    if (Divisor > 65536)
        return STATUS_NOT_SUPPORTED;
    Target->Prescaler = (USHORT)(Divisor - 1);
    Target->Address = Descriptor[16];
    return STATUS_SUCCESS;
}

static NTSTATUS
LsI2cCommand(PUCHAR Base, UCHAR Command, ULONGLONG Deadline)
{
    LARGE_INTEGER Delay;
    ULONG Poll = 0;
    UCHAR Status;

    Delay.QuadPart = -10000;
    WRITE_REGISTER_UCHAR(Base + LS_COMMAND, Command);
    for (;;)
    {
        Status = READ_REGISTER_UCHAR(Base + LS_STATUS);
        if (Command == LS_STOP ? !(Status & (LS_BUSY | LS_PENDING)) :
            (Status & (LS_PENDING | LS_DONE)) == LS_DONE)
            break;
        if (KeQueryInterruptTime() >= Deadline)
            return STATUS_IO_TIMEOUT;
        if (++Poll <= 50)
            KeStallExecutionProcessor(1);
        else
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
    if (Status & LS_DONE)
        WRITE_REGISTER_UCHAR(Base + LS_COMMAND, LS_CLEAR);
    if (Status & LS_LOST)
        return STATUS_DEVICE_BUSY;
    if ((Command & LS_WRITE) && (Status & LS_NACK))
        return (Command & LS_START) ? STATUS_NO_SUCH_DEVICE : STATUS_IO_DEVICE_ERROR;
    return STATUS_SUCCESS;
}

NTSTATUS
LsI2cExecute(PLSI2C_CONTROLLER Controller, PLSI2C_TARGET Target, PLSI2C_TRANSFER Transfers,
             ULONG Count, PSIZE_T Completed)
{
    PUCHAR Base = Controller->Base;
    ULONG Index;
    SIZE_T Bytes = 0, Position;
    UCHAR Control, Low, High, Disabled;
    ULONGLONG Deadline;
    NTSTATUS Status = STATUS_SUCCESS, Stop;

    *Completed = 0;
    if (!Base || Controller->Faulted)
        return STATUS_DEVICE_NOT_READY;
    if (!Count)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < Count; Index++)
    {
        if (!Transfers[Index].Data || !Transfers[Index].Length || Transfers[Index].Length > PAGE_SIZE - Bytes)
            return STATUS_INVALID_PARAMETER;
        Bytes += Transfers[Index].Length;
    }
    Control = READ_REGISTER_UCHAR(Base + LS_CONTROL);
    if ((Control & LS_IRQ_ENABLE) || (READ_REGISTER_UCHAR(Base + LS_STATUS) & (LS_BUSY | LS_PENDING)))
        return STATUS_DEVICE_BUSY;
    Low = READ_REGISTER_UCHAR(Base + LS_PRESCALE_LOW);
    High = READ_REGISTER_UCHAR(Base + LS_PRESCALE_HIGH);
    Disabled = Control & ~LS_ENABLE;
    WRITE_REGISTER_UCHAR(Base + LS_CONTROL, Disabled);
    WRITE_REGISTER_UCHAR(Base + LS_PRESCALE_LOW, (UCHAR)Target->Prescaler);
    WRITE_REGISTER_UCHAR(Base + LS_PRESCALE_HIGH, (UCHAR)(Target->Prescaler >> 8));
    WRITE_REGISTER_UCHAR(Base + LS_CONTROL, Disabled | LS_MASTER | LS_ENABLE);
    WRITE_REGISTER_UCHAR(Base + LS_COMMAND, LS_CLEAR);
    Deadline = KeQueryInterruptTime() + LS_TIMEOUT_100NS;
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        PLSI2C_TRANSFER Part = &Transfers[Index];
        WRITE_REGISTER_UCHAR(Base + LS_DATA, (UCHAR)((Target->Address << 1) | Part->Read));
        Status = LsI2cCommand(Base, LS_START | LS_WRITE, Deadline);
        for (Position = 0; Position < Part->Length && NT_SUCCESS(Status); Position++)
        {
            if (Part->Read)
            {
                UCHAR Command = Position + 1 == Part->Length ? LS_READ | LS_LAST : LS_READ;
                Status = LsI2cCommand(Base, Command, Deadline);
                if (NT_SUCCESS(Status))
                    Part->Data[Position] = READ_REGISTER_UCHAR(Base + LS_DATA);
            }
            else
            {
                WRITE_REGISTER_UCHAR(Base + LS_DATA, Part->Data[Position]);
                Status = LsI2cCommand(Base, LS_WRITE, Deadline);
            }
            if (NT_SUCCESS(Status))
                (*Completed)++;
        }
    }
    if (Status != STATUS_DEVICE_BUSY && Status != STATUS_IO_TIMEOUT)
    {
        Stop = LsI2cCommand(Base, LS_STOP, Deadline);
        if (!NT_SUCCESS(Stop))
            Status = Stop;
    }
    Controller->Faulted = Status == STATUS_IO_TIMEOUT;
    WRITE_REGISTER_UCHAR(Base + LS_CONTROL, Disabled);
    WRITE_REGISTER_UCHAR(Base + LS_PRESCALE_LOW, Low);
    WRITE_REGISTER_UCHAR(Base + LS_PRESCALE_HIGH, High);
    WRITE_REGISTER_UCHAR(Base + LS_CONTROL, Control);
    return Status;
}
