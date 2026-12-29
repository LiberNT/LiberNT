
#include <syscalls.inc>

#ifdef _M_ARM

    .text
    .set SyscallId, 0x1000

#define SVC_(name, argcount) STUB_U name, argcount

#include <w32ksvc32.h>

#elif SYSCALLS_ARM64_STUBS || defined(_M_RISCV64) || defined(_M_LOONGARCH64)

    .text
    .set SyscallId, 0x1000

#define SVC_(name, argcount) STUB_U name, argcount

#include <w32ksvc64.h>

#elif defined(_M_PPC)

    .text
    .set SyscallId, 0x1000

#define SVC_(name, argcount) STUB_U name, argcount

#include <w32ksvc32.h>

#else

.code

SyscallId = HEX(1000)
#define SVC_(name, argcount) STUB_U name, argcount

#ifdef _M_AMD64
#include <w32ksvc64.h>
#else
#include <w32ksvc32.h>
#endif

#if !SYSCALLS_ARM64_STUBS
    END
#endif
#endif
