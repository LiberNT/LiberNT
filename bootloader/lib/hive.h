/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Registry hives held in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RG_BASE_SIZE 0x1000
#define RG_NONE      0xFFFFFFFFUL

typedef struct _RG_BASE
{
    ULONG Signature;
    ULONG Sequence1;
    ULONG Sequence2;
    ULONG TimeStamp[2];
    ULONG Major;
    ULONG Minor;
    ULONG Type;
    ULONG Format;
    ULONG RootCell;
    ULONG Length;
    ULONG Cluster;
    UCHAR Names[0x1CC];
    ULONG CheckSum;
    UCHAR Reserved[0xDF8];
    ULONG BootType;
    ULONG BootRecover;
} RG_BASE, *PRG_BASE;

C_ASSERT(FIELD_OFFSET(RG_BASE, RootCell) == 0x24);
C_ASSERT(FIELD_OFFSET(RG_BASE, CheckSum) == 0x1FC);
C_ASSERT(FIELD_OFFSET(RG_BASE, BootType) == 0xFF8);
C_ASSERT(sizeof(RG_BASE) == RG_BASE_SIZE);

typedef struct _RG_HIVE
{
    PRG_BASE Base;
    PUCHAR Bins;
    ULONG Length;
} RG_HIVE, *PRG_HIVE;

typedef struct _RG_VALUE
{
    PUCHAR Data;
    ULONG Length;
    ULONG Type;
} RG_VALUE, *PRG_VALUE;

BOOLEAN
RgOpen(
    _Out_ PRG_HIVE Hive,
    _Inout_updates_bytes_(Size) PVOID Image,
    _In_ ULONG Size);

BOOLEAN
RgMeasureLog(
    _In_reads_bytes_(Size) const VOID* Image,
    _In_ ULONG Size,
    _In_reads_bytes_(LogSize) const VOID* Log,
    _In_ ULONG LogSize,
    _Out_ PULONG NewSize);

BOOLEAN
RgReplayLog(
    _Inout_updates_bytes_(Size) PVOID Image,
    _In_ ULONG Size,
    _In_reads_bytes_(LogSize) const VOID* Log,
    _In_ ULONG LogSize);

ULONG
RgFindKey(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name);

ULONG
RgKeyAt(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ ULONG Index);

ULONG
RgKeyName(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _Out_writes_z_(Chars) PWSTR Name,
    _In_ ULONG Chars);

BOOLEAN
RgFindValue(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_ PRG_VALUE Value);

BOOLEAN
RgDeleteKey(
    _In_ PRG_HIVE Hive,
    _In_ ULONG Parent,
    _In_ ULONG Key);

VOID
RgSeal(
    _In_ PRG_HIVE Hive);
