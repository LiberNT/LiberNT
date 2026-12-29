/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 chapter 12 embedded controller interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>

#define EC_BURST_BYTES 32u

typedef struct _EC_HOST
{
    int (*Read)(void *Context, int Command, uint8_t *Value);
    int (*Write)(void *Context, int Command, uint8_t Value);
    int (*Pause)(void *Context, unsigned Attempt);
} EC_HOST;

typedef struct _EC_CONTROLLER
{
    const EC_HOST *Host;
    void *Context;
} EC_CONTROLLER;

int EcTransfer(const EC_CONTROLLER *Controller, uint8_t Address, unsigned Length, int Write, uint8_t *Bytes);
int EcQuery(const EC_CONTROLLER *Controller, uint8_t *Query);
