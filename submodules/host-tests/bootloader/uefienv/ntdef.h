/*
 * PROJECT:     LiberNT boot loader host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Native test environment for the UEFI headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <guiddef.h>

typedef void VOID, *PVOID;
#define FALSE 0
#define TRUE 1
#define FORCEINLINE __forceinline
#define IN
#define OUT
#define OPTIONAL
#define CONST const
#define _In_
#define EFIAPI
