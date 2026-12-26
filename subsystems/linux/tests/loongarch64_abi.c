/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise LoongArch64 Linux syscalls and signal return with the compositor runtime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../lxwayland/lxrt.h"
#include <asm/unistd.h>
#include <asm/signal.h>
#include <asm/siginfo.h>
#include <asm/sigcontext.h>
#include <asm/ucontext.h>
#include <asm/ptrace.h>
#include <linux/sched.h>

_Static_assert(sizeof(struct sigaction) == 24, "rt_sigaction");
_Static_assert(offsetof(struct ucontext, uc_mcontext) == 176, "mcontext");
_Static_assert(offsetof(struct sigcontext, sc_extcontext) == 272, "extcontext");
_Static_assert(sizeof(struct user_pt_regs) == 360, "NT_PRSTATUS");
_Static_assert(sizeof(struct user_fp_state) == 272, "NT_PRFPREG");

static unsigned char SignalStack[MINSIGSTKSZ] __attribute__((aligned(16)));
static volatile int Delivered;

static void
Handler(int Signal, siginfo_t *Info, struct ucontext *Context)
{
    struct sigcontext *Machine = &Context->uc_mcontext;
    struct sctx_info *Ext = (struct sctx_info *)Machine->sc_extcontext;

    if (Signal != SIGUSR1 || Info->si_signo != Signal ||
        (uintptr_t)Info < (uintptr_t)SignalStack ||
        (uintptr_t)Context != (uintptr_t)Info + sizeof(*Info) ||
        (uintptr_t)Ext + sizeof(*Ext) > (uintptr_t)SignalStack + sizeof(SignalStack) ||
        Context->uc_stack.ss_sp != SignalStack || Machine->sc_regs[0] != 0 ||
        !Machine->sc_regs[3] || (Machine->sc_regs[3] & 15U) || !Machine->sc_pc || (Machine->sc_pc & 3U))
        return;
    if (Machine->sc_flags & SC_USED_FP)
    {
        if (Ext->magic == FPU_CTX_MAGIC)
        {
            if (Ext->size != sizeof(*Ext) + sizeof(struct fpu_context))
                return;
        }
        else if (Ext->magic != LSX_CTX_MAGIC && Ext->magic != LASX_CTX_MAGIC)
            return;
    }
    Machine->sc_regs[4] = 1234;
    Delivered++;
}

int
LxMain(void)
{
    stack_t Stack = { .ss_sp = SignalStack, .ss_size = sizeof(SignalStack) };
    struct sigaction Action = { .sa_handler = (__sighandler_t)Handler, .sa_flags = SA_SIGINFO | SA_ONSTACK };
    long Pid = LxSyscall(__NR_getpid, 0, 0, 0, 0, 0, 0);
    long Tid = LxSyscall(__NR_gettid, 0, 0, 0, 0, 0, 0);
    long Map, Child, ParentTp, Tp;
    int Status = -1;
    int Index;

    if (Pid <= 0 || Tid <= 0)
        return 1;
    Map = LxSyscall(__NR_mmap, 0, 4096, LX_PROT_READ | LX_PROT_WRITE, LX_MAP_PRIVATE | LX_MAP_ANONYMOUS, -1, 0);
    if (Map <= 0 || ((uintptr_t)Map & 4095U))
        return 2;
    *(volatile long *)Map = Tid;
    if (*(volatile long *)Map != Tid || LxSyscall(__NR_munmap, Map, 4096, 0, 0, 0, 0))
        return 3;
    if (LxSyscall(__NR_sigaltstack, (long)&Stack, 0, 0, 0, 0, 0))
        return 4;
    if (LxSyscall(__NR_rt_sigaction, SIGUSR1, (long)&Action, 0, sizeof(sigset_t), 0, 0))
        return 5;
    for (Index = 1; Index <= 2; Index++)
    {
        if (LxSyscall(__NR_tgkill, Pid, Tid, SIGUSR1, 0, 0, 0) != 1234 || Delivered != Index)
            return 6;
    }
    __asm__ volatile("move %0, $tp" : "=r"(ParentTp));
    Child = LxSyscall(__NR_clone, CLONE_VM | CLONE_VFORK | CLONE_SETTLS | SIGCHLD, 0, 0, 0, (long)SignalStack, 0);
    __asm__ volatile("move %0, $tp" : "=r"(Tp));
    if (Child == 0)
        LxExit(Tp == (long)SignalStack ? 0 : 1);
    if (Child < 0 || ParentTp != Tp)
        return 7;
    if (LxSyscall(__NR_wait4, Child, (long)&Status, 0, 0, 0, 0) != Child || Status != 0)
        return 8;
    LxLog("LoongArch64 Linux ABI: ok");
    return 0;
}
