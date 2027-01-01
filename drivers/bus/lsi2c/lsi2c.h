/*
 * PROJECT:     LiberNT Loongson I2C controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Controller state and I2C transaction interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <reshub.h>

typedef struct _LSI2C_CONTROLLER
{
    PUCHAR Base;
    BOOLEAN Faulted;
} LSI2C_CONTROLLER, *PLSI2C_CONTROLLER;

typedef struct _LSI2C_TARGET
{
    USHORT Prescaler;
    UCHAR Address;
} LSI2C_TARGET, *PLSI2C_TARGET;

typedef struct _LSI2C_TRANSFER
{
    PUCHAR Data;
    SIZE_T Length;
    BOOLEAN Read;
} LSI2C_TRANSFER, *PLSI2C_TRANSFER;

NTSTATUS
LsI2cConfigure(PUCHAR Descriptor, ULONG Length, PLSI2C_TARGET Target);

NTSTATUS
LsI2cExecute(PLSI2C_CONTROLLER Controller, PLSI2C_TARGET Target, PLSI2C_TRANSFER Transfers,
             ULONG Count, PSIZE_T Completed);
