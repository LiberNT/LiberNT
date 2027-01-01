/*
 * PROJECT:     LiberNT Kernel-Mode Driver Framework
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SPB class-extension client binding record
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include <ntddk.h>
#include "wdf.h"
#include <fxldr.h>

#define WDFCX_STRING2(_Text) #_Text
#define WDFCX_STRING(_Text) WDFCX_STRING2(_Text)
#ifdef __USER_LABEL_PREFIX__
#define WDFCX_SYMBOL_PREFIX WDFCX_STRING(__USER_LABEL_PREFIX__)
#elif defined(_M_IX86)
#define WDFCX_SYMBOL_PREFIX "_"
#else
#define WDFCX_SYMBOL_PREFIX ""
#endif

#pragma section(".kmdfclassbind$b", read, write)
#if !defined(__ELF__)
#pragma comment(linker, "/include:" WDFCX_SYMBOL_PREFIX "_SPBCx_BIND_INFO")
#endif

PVOID SpbDriverGlobals;
PVOID SpbFunctions[13];

DATA_SEG(".kmdfclassbind$b")
WDF_CLASS_BIND_INFO _SPBCx_BIND_INFO =
{
    sizeof(WDF_CLASS_BIND_INFO),
    L"SPBCx",
    {1, 0, 0},
    (VOID (NTAPI **)(VOID))SpbFunctions,
    RTL_NUMBER_OF(SpbFunctions),
    &SpbDriverGlobals,
    NULL,
    NULL,
    NULL
};
