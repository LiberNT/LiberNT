/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The entry of a handle table, and the callback that ExEnumHandleTable hands it to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _HANDLE_TABLE_ENTRY_INFO
{
    ULONG AuditMask;
} HANDLE_TABLE_ENTRY_INFO, *PHANDLE_TABLE_ENTRY_INFO;

#ifdef _WIN64

typedef union _HANDLE_TABLE_ENTRY
{
    volatile LONG64 VolatileLowValue;
    LONG64 LowValue;
    struct
    {
        volatile PHANDLE_TABLE_ENTRY_INFO InfoTable;
        union
        {
            LONG64 HighValue;
            union _HANDLE_TABLE_ENTRY *NextFreeHandleEntry;
        };
    };
    LONG64 RefCountField;
    struct
    {
        ULONG64 Unlocked : 1;
        ULONG64 RefCnt : 16;
        ULONG64 Attributes : 3;
        ULONG64 ObjectPointerBits : 44;
        ULONG GrantedAccessBits : 25;
        ULONG NoRightsUpgrade : 1;
        ULONG Spare1 : 6;
        ULONG Spare2;
    };
} HANDLE_TABLE_ENTRY, *PHANDLE_TABLE_ENTRY;

C_ASSERT(sizeof(HANDLE_TABLE_ENTRY) == 16);
C_ASSERT(FIELD_OFFSET(HANDLE_TABLE_ENTRY, HighValue) == 8);
C_ASSERT(FIELD_OFFSET(HANDLE_TABLE_ENTRY, Spare2) == 12);

#else

typedef union _HANDLE_TABLE_ENTRY
{
    volatile LONG VolatileLowValue;
    LONG LowValue;
    struct
    {
        volatile PHANDLE_TABLE_ENTRY_INFO InfoTable;
        union
        {
            LONG HighValue;
            union _HANDLE_TABLE_ENTRY *NextFreeHandleEntry;
        };
    };
    struct
    {
        ULONG Unlocked : 1;
        ULONG Attributes : 2;
        ULONG ObjectPointerBits : 29;
        ULONG GrantedAccessBits : 25;
        ULONG ProtectFromClose : 1;
        ULONG NoRightsUpgrade : 1;
        ULONG RefCnt : 5;
    };
} HANDLE_TABLE_ENTRY, *PHANDLE_TABLE_ENTRY;

C_ASSERT(sizeof(HANDLE_TABLE_ENTRY) == 8);

#endif

struct _HANDLE_TABLE;

/* The entry arrives locked, and the callback has to unlock it */
typedef BOOLEAN
(NTAPI *PEX_ENUM_HANDLE_CALLBACK)(
    _In_ struct _HANDLE_TABLE *HandleTable,
    _Inout_ PHANDLE_TABLE_ENTRY HandleTableEntry,
    _In_ HANDLE Handle,
    _In_opt_ PVOID Context);
