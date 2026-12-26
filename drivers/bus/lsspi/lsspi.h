/*
 * PROJECT:     LiberNT Loongson SPI controller
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Controller state and SPI transaction interface
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#pragma once

#include <ntddk.h>
#include <reshub.h>

typedef struct _LSSPI_CONTROLLER
{
    PUCHAR Base;
    ULONG InputClockHz;
    ULONG ChipSelectMask;
    BOOLEAN Faulted;
} LSSPI_CONTROLLER, *PLSSPI_CONTROLLER;

typedef struct _LSSPI_TARGET
{
    UCHAR Select;
    UCHAR Control;
    UCHAR Extension;
} LSSPI_TARGET, *PLSSPI_TARGET;

typedef struct _LSSPI_TRANSFER
{
    PUCHAR Data;
    SIZE_T Length;
    BOOLEAN Read;
} LSSPI_TRANSFER, *PLSSPI_TRANSFER;

NTSTATUS
LsSpiConfigure(PLSSPI_CONTROLLER Controller, PUCHAR Descriptor, ULONG Length, PLSSPI_TARGET Target);

NTSTATUS
LsSpiExecute(PLSSPI_CONTROLLER Controller, PLSSPI_TARGET Target, PLSSPI_TRANSFER Transfers,
             ULONG Count, PSIZE_T Completed);
