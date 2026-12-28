/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debug exception the AMD engine gives back to its guest carries no error code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#ifndef SVM_SOURCE
#define SVM_SOURCE "../../../ntos/hypervisor/amd64/amd/svm.c"
#endif
#ifndef VMCB_SOURCE
#define VMCB_SOURCE "../../../ntos/hypervisor/amd64/amd/vmcb.c"
#endif
#include SVM_SOURCE
#include VMCB_SOURCE

/* The engine routes printf to the debugger */
#undef printf
int printf(const char *Format, ...);

unsigned long HostAssertFailures;

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }
uint64_t tsc_freq = 1000000000;

/* Exit codes 0x40 to 0x5F are the exceptions 0 to 31 (AMD APM volume 2, VMEXIT_EXCP0) */
#define EXIT_EXCEPTION 0x40

static unsigned long Checks, Failures;
static int Injections, InjectedVector, InjectedErrcodeValid;
static uint32_t InjectedErrcode;
static struct vm Vm;
static struct vcpu Vcpu;
static struct vlapic *Vlapic = (struct vlapic *)(ULONG_PTR)0x1000;
static struct vmcb Vmcb __attribute__((aligned(4096)));
static struct svm_softc Softc;
static struct svm_vcpu SvmVcpu;

#define CHECK(c) \
    do { Checks++; if (!(c)) { Failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

void HostStep(void) {}
ULONG64 HostRdtsc(void) { return 0; }

struct vlapic *vm_lapic(struct vcpu *vcpu) { CHECK(vcpu == &Vcpu); return Vlapic; }
void vlapic_set_cr8(struct vlapic *vlapic, uint64_t val) { CHECK(vlapic == Vlapic); (void)val; }

int vm_inject_exception(struct vcpu *vcpu, int vector, int errcode_valid, uint32_t errcode, int restart_instruction)
{
    CHECK(vcpu == &Vcpu);
    CHECK(restart_instruction == 0);
    Injections++;
    InjectedVector = vector;
    InjectedErrcodeValid = errcode_valid;
    InjectedErrcode = errcode;
    return 0;
}

static void Exit(uint64_t Code, uint64_t Info1)
{
    struct vm_exit Exit;

    memset(&Vmcb, 0, sizeof(Vmcb));
    memset(&Exit, 0, sizeof(Exit));
    Vmcb.ctrl.exitcode = Code;
    Vmcb.ctrl.exitinfo1 = Info1;
    Vmcb.state.rip = 0x401000;
    Injections = InjectedVector = InjectedErrcodeValid = 0;
    InjectedErrcode = 0;
    svm_vmexit(&Softc, &SvmVcpu, &Exit);
}

int main(void)
{
    Vm.LocalApic = TRUE;
    Vcpu.vm = &Vm;
    Softc.vm = &Vm;
    SvmVcpu.sc = &Softc;
    SvmVcpu.vcpu = &Vcpu;
    SvmVcpu.vmcb = &Vmcb;

    /* A debug exception that is not a single step the owner asked for goes back to the guest as it came */
    Exit(EXIT_EXCEPTION + IDT_DB, 0x55AA);
    CHECK(Injections == 1);
    CHECK(InjectedVector == IDT_DB);
    CHECK(InjectedErrcodeValid == 0);

    /* A general protection fault goes back with its error code */
    Exit(EXIT_EXCEPTION + IDT_GP, 0x18);
    CHECK(Injections == 1);
    CHECK(InjectedVector == IDT_GP);
    CHECK(InjectedErrcodeValid == 1);
    CHECK(InjectedErrcode == 0x18);

    /* A device-not-available fault has no error code either */
    Exit(EXIT_EXCEPTION + IDT_UD, 0x55AA);
    CHECK(Injections == 1);
    CHECK(InjectedVector == IDT_UD);
    CHECK(InjectedErrcodeValid == 0);

    CHECK(HostAssertFailures == 0);
    printf("svm debug exit: %lu checks, %lu failures\n", Checks, Failures);
    return Failures != 0;
}
