/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 memory-mapped register access
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

FORCEINLINE
VOID
REGISTER_FENCE(VOID)
{
    __asm__ __volatile__("dbar 0" ::: "memory");
}

#define DEFINE_REGISTER_ACCESS(Type)                                          \
    FORCEINLINE Type READ_REGISTER_NOFENCE_##Type(_In_ volatile Type *Reg)    \
    {                                                                         \
        return *Reg;                                                          \
    }                                                                         \
    FORCEINLINE VOID WRITE_REGISTER_NOFENCE_##Type(_Out_ volatile Type *Reg,  \
                                                   _In_ Type Value)           \
    {                                                                         \
        *Reg = Value;                                                         \
    }                                                                         \
    FORCEINLINE VOID READ_REGISTER_NOFENCE_BUFFER_##Type(                     \
        _In_reads_(Count) volatile Type *Reg,                                 \
        _Out_writes_all_(Count) Type *Buffer,                                 \
        _In_ ULONG Count)                                                     \
    {                                                                         \
        for (ULONG Index = 0; Index < Count; ++Index)                         \
            Buffer[Index] = Reg[Index];                                       \
    }                                                                         \
    FORCEINLINE VOID WRITE_REGISTER_NOFENCE_BUFFER_##Type(                    \
        _Out_writes_(Count) volatile Type *Reg,                               \
        _In_reads_(Count) Type *Buffer,                                       \
        _In_ ULONG Count)                                                     \
    {                                                                         \
        for (ULONG Index = 0; Index < Count; ++Index)                         \
            Reg[Index] = Buffer[Index];                                       \
    }                                                                         \
    FORCEINLINE Type READ_REGISTER_##Type(_In_ volatile Type *Reg)            \
    {                                                                         \
        REGISTER_FENCE();                                                     \
        return READ_REGISTER_NOFENCE_##Type(Reg);                             \
    }                                                                         \
    FORCEINLINE VOID WRITE_REGISTER_##Type(_Out_ volatile Type *Reg,          \
                                           _In_ Type Value)                   \
    {                                                                         \
        REGISTER_FENCE();                                                     \
        WRITE_REGISTER_NOFENCE_##Type(Reg, Value);                            \
    }                                                                         \
    FORCEINLINE VOID READ_REGISTER_BUFFER_##Type(                             \
        _In_reads_(Count) volatile Type *Reg,                                 \
        _Out_writes_all_(Count) Type *Buffer,                                 \
        _In_ ULONG Count)                                                     \
    {                                                                         \
        REGISTER_FENCE();                                                     \
        READ_REGISTER_NOFENCE_BUFFER_##Type(Reg, Buffer, Count);              \
    }                                                                         \
    FORCEINLINE VOID WRITE_REGISTER_BUFFER_##Type(                            \
        _Out_writes_(Count) volatile Type *Reg,                               \
        _In_reads_(Count) Type *Buffer,                                       \
        _In_ ULONG Count)                                                     \
    {                                                                         \
        REGISTER_FENCE();                                                     \
        WRITE_REGISTER_NOFENCE_BUFFER_##Type(Reg, Buffer, Count);             \
    }

DEFINE_REGISTER_ACCESS(UCHAR)
DEFINE_REGISTER_ACCESS(USHORT)
DEFINE_REGISTER_ACCESS(ULONG)
DEFINE_REGISTER_ACCESS(ULONG64)

#undef DEFINE_REGISTER_ACCESS
