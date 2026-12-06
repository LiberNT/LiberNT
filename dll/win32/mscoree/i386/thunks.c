/*
 * PROJECT:     LiberNT .NET Framework shim
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forward the stdcall shim exports with their stack left untouched
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../shim.h"

__asm__(".text\n"
        ".globl _MscoreeThunkCommon\n"
        "_MscoreeThunkCommon:\n"
        "\tpushl %eax\n"
        "\tcall _MscoreeResolve@4\n"
        "\tjmp *%eax\n");

#define MSCOREE_EXPORT(Name, Ordinal, StackBytes, Kind) \
    __asm__(".globl _" #Name "@" #StackBytes "\n" \
            "_" #Name "@" #StackBytes ":\n" \
            "\tmovl $" #Ordinal ", %eax\n" \
            "\tjmp _MscoreeThunkCommon\n");
#include "../exports.h"
#undef MSCOREE_EXPORT

#define MSCOREE_STACK_SIZES(X) X(0) X(4) X(8) X(12) X(16) X(20) X(24) X(28) X(32) X(44)

#define MSCOREE_FALLBACKS(Bytes) \
    __asm__(".globl _MscoreeFail" #Bytes "\n" \
            "_MscoreeFail" #Bytes ":\n" \
            "\tmovl $0x80131700, %eax\n" \
            "\tret $" #Bytes "\n" \
            ".globl _MscoreeZero" #Bytes "\n" \
            "_MscoreeZero" #Bytes ":\n" \
            "\txorl %eax, %eax\n" \
            "\txorl %edx, %edx\n" \
            "\tret $" #Bytes "\n"); \
    VOID MscoreeFail##Bytes(VOID); \
    VOID MscoreeZero##Bytes(VOID);
MSCOREE_STACK_SIZES(MSCOREE_FALLBACKS)
#undef MSCOREE_FALLBACKS

C_ASSERT((LONG)CLR_E_SHIM_RUNTIMELOAD == (LONG)0x80131700);

PVOID MscoreeArchFallback(MSCOREE_KIND Kind, USHORT StackBytes)
{
    ASSERT(Kind == MSCOREE_KIND_ERROR || Kind == MSCOREE_KIND_ZERO);

    switch (StackBytes)
    {
#define MSCOREE_CASE(Bytes) \
        case Bytes: \
            return Kind == MSCOREE_KIND_ZERO ? (PVOID)MscoreeZero##Bytes : (PVOID)MscoreeFail##Bytes;
        MSCOREE_STACK_SIZES(MSCOREE_CASE)
#undef MSCOREE_CASE
    }
    ASSERT(FALSE);
    return (PVOID)MscoreeFail0;
}
