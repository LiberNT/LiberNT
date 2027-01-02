/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to device registers in memory, for x86 drivers that import it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/*
 * A device sees every access once, at the width of its register. Processors
 * hold writes back, so a write ends with a barrier: it has left the processor
 * by the time the driver goes on.
 */
#define EX_DEVICE_REGISTER_ACCESS(Suffix, Type)                                                      \
    Type NTAPI READ_REGISTER_##Suffix(_In_ volatile Type *Register)                                  \
    {                                                                                                \
        return *Register;                                                                            \
    }                                                                                                \
                                                                                                     \
    VOID NTAPI WRITE_REGISTER_##Suffix(_In_ volatile Type *Register, _In_ Type Value)                \
    {                                                                                                \
        *Register = Value;                                                                           \
        KeMemoryBarrier();                                                                           \
    }                                                                                                \
                                                                                                     \
    VOID NTAPI READ_REGISTER_BUFFER_##Suffix(_In_ volatile Type *Register, _Out_ Type *Buffer,       \
                                             _In_ ULONG Count)                                       \
    {                                                                                                \
        for (; Count != 0; Count--)                                                                  \
            *Buffer++ = *Register++;                                                                 \
    }                                                                                                \
                                                                                                     \
    VOID NTAPI WRITE_REGISTER_BUFFER_##Suffix(_In_ volatile Type *Register, _In_ Type *Buffer,       \
                                              _In_ ULONG Count)                                      \
    {                                                                                                \
        for (; Count != 0; Count--)                                                                  \
            *Register++ = *Buffer++;                                                                 \
        KeMemoryBarrier();                                                                           \
    }

EX_DEVICE_REGISTER_ACCESS(UCHAR, UCHAR)
EX_DEVICE_REGISTER_ACCESS(USHORT, USHORT)
EX_DEVICE_REGISTER_ACCESS(ULONG, ULONG)
