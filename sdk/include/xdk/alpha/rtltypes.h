/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared Alpha64 function records and opaque unwind pointer declarations
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <reactos/alpha/runtime.h>

typedef AlphaRuntimeFunction RUNTIME_FUNCTION, *PRUNTIME_FUNCTION;
#ifndef _NTIMAGE_
typedef AlphaRuntimeFunction IMAGE_ALPHA64_RUNTIME_FUNCTION_ENTRY, *PIMAGE_ALPHA64_RUNTIME_FUNCTION_ENTRY;
#endif
typedef AlphaRuntimeFunction IMAGE_AXP64_RUNTIME_FUNCTION_ENTRY, *PIMAGE_AXP64_RUNTIME_FUNCTION_ENTRY;
typedef AlphaRuntimeFunction IMAGE_RUNTIME_FUNCTION_ENTRY, *PIMAGE_RUNTIME_FUNCTION_ENTRY;
#define _IMAGE_RUNTIME_FUNCTION_ENTRY_DEFINED

typedef PRUNTIME_FUNCTION (NTAPI GET_RUNTIME_FUNCTION_CALLBACK)(
    _In_ DWORD64 ControlPc,
    _In_opt_ PVOID Context);
typedef GET_RUNTIME_FUNCTION_CALLBACK *PGET_RUNTIME_FUNCTION_CALLBACK;
typedef struct _UNWIND_HISTORY_TABLE UNWIND_HISTORY_TABLE, *PUNWIND_HISTORY_TABLE;
typedef struct _KNONVOLATILE_CONTEXT_POINTERS KNONVOLATILE_CONTEXT_POINTERS, *PKNONVOLATILE_CONTEXT_POINTERS;

typedef struct _DISPATCHER_CONTEXT
{
    uint64_t ControlPc;
    uint64_t ImageBase;
    PRUNTIME_FUNCTION FunctionEntry;
    uint64_t EstablisherFrame;
    uint64_t TargetPc;
    PCONTEXT ContextRecord;
    void *LanguageHandler;
    void *HandlerData;
    struct _UNWIND_HISTORY_TABLE *HistoryTable;
    uint32_t ScopeIndex;
    uint8_t ControlPcIsUnwound;
    uint8_t Reserved[3];
    uint8_t *NonVolatileRegisters;
} DISPATCHER_CONTEXT, *PDISPATCHER_CONTEXT;

struct _EXCEPTION_POINTERS;
typedef long (*PEXCEPTION_FILTER)(struct _EXCEPTION_POINTERS *ExceptionPointers, void *EstablisherFrame);
typedef void (*PTERMINATION_HANDLER)(unsigned char AbnormalTermination, void *EstablisherFrame);

typedef struct _SCOPE_TABLE_ALPHA64
{
    uint32_t Count;
    struct
    {
        uint32_t BeginAddress;
        uint32_t EndAddress;
        uint32_t HandlerAddress;
        uint32_t JumpTarget;
    } ScopeRecord[1];
} SCOPE_TABLE, *PSCOPE_TABLE;

#ifndef EXCEPTION_READ_FAULT
#define EXCEPTION_READ_FAULT    0
#define EXCEPTION_WRITE_FAULT   1
#define EXCEPTION_EXECUTE_FAULT 8
#endif
