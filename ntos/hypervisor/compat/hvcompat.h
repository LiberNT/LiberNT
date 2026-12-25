/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FreeBSD kernel primitives used by the bhyve engine, on top of the NT kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntoskrnl.h>
#undef DPRINT
#undef DPRINT1
#define NDEBUG
#include <debug.h>

#define _KERNEL 1

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef uint8_t u_int8_t;
typedef uint16_t u_int16_t;
typedef uint32_t u_int32_t;
typedef uint64_t u_int64_t;
typedef uint64_t uintmax_t;
typedef uint64_t u_long;
typedef unsigned int u_int;
typedef unsigned short u_short;
typedef unsigned char u_char;
typedef uint64_t vm_paddr_t;
typedef uint64_t vm_offset_t;
typedef uint64_t vm_ooffset_t;
typedef uint64_t vm_size_t;
typedef int64_t register_t;
typedef int vm_prot_t;
typedef int64_t sbintime_t;
typedef _Bool bool;
#define true 1
#define false 0

#ifndef __packed
#define __packed __attribute__((packed))
#endif
#ifndef __aligned
#define __aligned(x) __attribute__((aligned(x)))
#endif
#define __unused __attribute__((unused))
#define __diagused __attribute__((unused))
#define __dead2 __attribute__((noreturn))
#define __offsetof(type, field) offsetof(type, field)
#define __predict_true(x) __builtin_expect(!!(x), 1)
#define __predict_false(x) __builtin_expect(!!(x), 0)
#define __DECONST(type, var) ((type)(uintptr_t)(const void *)(var))
#define __FBSDID(x)
#define __BIT(x) (1ULL << (x))
#define nitems(x) (sizeof(x) / sizeof((x)[0]))
#define roundup2(x, y) (((x) + ((y) - 1)) & ~((__typeof__(x))(y) - 1))
#define rounddown2(x, y) ((x) & ~((__typeof__(x))(y) - 1))
#define trunc_page(x) ((x) & ~(uint64_t)(PAGE_SIZE - 1))
#define round_page(x) (((x) + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1))
#define PAGE_MASK (PAGE_SIZE - 1)
#define powerof2(x) ((((x) - 1) & (x)) == 0)
#ifndef CTASSERT
#define CTASSERT(x) _Static_assert(x, #x)
#endif
#define NBBY 8

#undef ENOENT
#undef E2BIG
#undef ENOMEM
#undef EFAULT
#undef EBUSY
#undef EEXIST
#undef ENODEV
#undef EINVAL
#undef ENOSPC
#undef ENXIO
#undef ENOTSUP
#undef EOPNOTSUPP
#undef EALREADY
#define ENOENT 2
#define E2BIG 7
#define ENOMEM 12
#define EFAULT 14
#define EBUSY 16
#define EEXIST 17
#define ENODEV 19
#define EINVAL 22
#define ENOSPC 28
#define ENXIO 6
#define ENOTSUP 45
#define EOPNOTSUPP 45
#define EALREADY 37

#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define VM_PROT_NONE 0
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#define VM_PROT_EXECUTE 4
#define VM_PROT_RW (VM_PROT_READ | VM_PROT_WRITE)
#define VM_PROT_ALL (VM_PROT_RW | VM_PROT_EXECUTE)

#define SYSCTL_DECL(x)
#define SYSCTL_NODE(...) int HV_UNIQUE(hv_unused_node_) __attribute__((unused))
#define HV_UNIQUE_(a, b) a##b
#define HV_UNIQUE__(a, b) HV_UNIQUE_(a, b)
#define HV_UNIQUE(a) HV_UNIQUE__(a, __LINE__)
#define SYSCTL_INT(...) extern int hv_unused_declaration
#define SYSCTL_UINT(...) extern int hv_unused_declaration
#define SYSCTL_ULONG(...) extern int hv_unused_declaration
#define TUNABLE_INT_FETCH(name, var) ((void)0)
#define SDT_PROVIDER_DECLARE(x) struct hv_sdt_unused
#define SDT_PROBE_DEFINE3(...) struct hv_sdt_unused
#define SDT_PROBE_DEFINE4(...) struct hv_sdt_unused
#define SDT_PROBE_DEFINE5(...) struct hv_sdt_unused
#define SDT_PROBE3(...) ((void)0)
#define SDT_PROBE4(...) ((void)0)
#define SDT_PROBE5(...) ((void)0)
#define MALLOC_DEFINE(type, name, desc) __unused int type##_unused

#define KASSERT(exp, msg) ASSERT(exp)
#define MPASS(exp) ASSERT(exp)
#define __assert_unreachable() panic("unreachable")
#define maybe_yield() ((void)0)
#define BT2FREQ(bt) (((uint64_t)0x8000000000000000ULL + ((bt)->frac >> 2)) / ((bt)->frac >> 1))

DECLSPEC_NORETURN void HvpPanic(const char *Function, int Line);
#define panic(...) HvpPanic(__func__, __LINE__)
#define printf(...) DPRINT1(__VA_ARGS__)

void *HvpMemcpy(void *To, const void *From, size_t Length);
void *HvpMemset(void *To, int Value, size_t Length);
int HvpMemcmp(const void *First, const void *Second, size_t Length);
#undef memcpy
#undef memset
#undef memcmp
#undef bcopy
#undef bzero
#define memcpy HvpMemcpy
#define memset HvpMemset
#define memcmp HvpMemcmp
#define bcopy(from, to, len) HvpMemcpy((to), (from), (len))
#define bzero(to, len) HvpMemset((to), 0, (len))

#define M_WAITOK 1
#define M_NOWAIT 2
#define M_ZERO 4
#define M_VMX_TAG 'pvyH'
void *HvpAllocate(size_t Size);
void HvpFree(void *Pointer);
#undef malloc
#undef free
#define malloc(size, type, flags) HvpAllocate(size)
#define malloc_aligned(size, align, type, flags) HvpAllocate(size)
#define free(pointer, type) HvpFree(pointer)
#define kmem_malloc(size, flags) HvpAllocate(size)
#define kmem_free(pointer, size) HvpFree((void *)(pointer))
#define contigmalloc(size, type, flags, low, high, align, boundary) HvpAllocateContiguous(size)
#define contigfree(pointer, size, type) HvpFreeContiguous(pointer)
void *HvpAllocateContiguous(size_t Size);
void HvpFreeContiguous(void *Pointer);

#define vtophys(va) ((uint64_t)MmGetPhysicalAddress((void *)(uintptr_t)(va)).QuadPart)
#define pmap_kextract(va) vtophys(va)

#define HV_CPUSET_WORDS ((KE_MAXIMUM_PROCESSORS + 63) / 64)
#define MAXCPU KE_MAXIMUM_PROCESSORS
#define NOCPU (-1)
#define mp_maxid ((int)KeQueryMaximumProcessorCountEx(ALL_PROCESSOR_GROUPS) - 1)
#define curcpu ((int)KeGetCurrentProcessorNumberEx(NULL))

typedef struct _cpuset { volatile int64_t Bits[HV_CPUSET_WORDS]; } cpuset_t;
#define CPU_SETSIZE (HV_CPUSET_WORDS * 64)
#define HV_CPU_WORD(set, cpu) ((set)->Bits[(unsigned)(cpu) / 64])
#define HV_CPU_BIT(cpu) (1ULL << ((unsigned)(cpu) % 64))
#define CPU_ISSET(cpu, set) ((HV_CPU_WORD(set, cpu) & HV_CPU_BIT(cpu)) != 0)
#define CPU_SET(cpu, set) ((void)(HV_CPU_WORD(set, cpu) |= HV_CPU_BIT(cpu)))
#define CPU_CLR(cpu, set) ((void)(HV_CPU_WORD(set, cpu) &= ~HV_CPU_BIT(cpu)))
#define CPU_SET_ATOMIC(cpu, set) ((void)InterlockedOr64(&HV_CPU_WORD(set, cpu), (int64_t)HV_CPU_BIT(cpu)))
#define CPU_CLR_ATOMIC(cpu, set) ((void)InterlockedAnd64(&HV_CPU_WORD(set, cpu), (int64_t)~HV_CPU_BIT(cpu)))
#define HV_CPU_EACH(i) for (unsigned i = 0; i < HV_CPUSET_WORDS; i++)
static __inline void HvpCpuZero(volatile cpuset_t *Set) { HV_CPU_EACH(i) Set->Bits[i] = 0; }
static __inline void HvpCpuCopy(const volatile cpuset_t *From, volatile cpuset_t *To) { HV_CPU_EACH(i) To->Bits[i] = From->Bits[i]; }
static __inline int HvpCpuEmpty(const volatile cpuset_t *Set) { HV_CPU_EACH(i) if (Set->Bits[i]) return 0; return 1; }
static __inline int HvpCpuCompare(const volatile cpuset_t *A, const volatile cpuset_t *B) { HV_CPU_EACH(i) if (A->Bits[i] != B->Bits[i]) return 1; return 0; }
static __inline void HvpCpuAnd(volatile cpuset_t *To, const volatile cpuset_t *A, const volatile cpuset_t *B) { HV_CPU_EACH(i) To->Bits[i] = A->Bits[i] & B->Bits[i]; }
static __inline int HvpCpuFirst(const volatile cpuset_t *Set) { HV_CPU_EACH(i) if (Set->Bits[i]) return (int)(i * 64) + __builtin_ctzll((uint64_t)Set->Bits[i]) + 1; return 0; }
#define CPU_ZERO(set) HvpCpuZero(set)
#define CPU_COPY(from, to) HvpCpuCopy((from), (to))
#define CPU_EMPTY(set) HvpCpuEmpty(set)
#define CPU_CMP(a, b) HvpCpuCompare((a), (b))
#define CPU_AND(to, a, b) HvpCpuAnd((to), (a), (b))
#define CPU_FFS(set) HvpCpuFirst(set)
#define CPU_SETOF(cpu, set) do { HvpCpuZero(set); CPU_SET(cpu, set); } while (0)
#define CPU_FOREACH_ISSET(cpu, set) for ((cpu) = 0; (cpu) < CPU_SETSIZE; (cpu)++) if (CPU_ISSET((cpu), (set)))

#define atomic_load_long(p) (*(volatile int64_t *)(p))
#define atomic_load_acq_long(p) ReadAcquire64((volatile LONG64 *)(p))
#define atomic_load_acq_int(p) ReadAcquire((volatile LONG *)(p))
#define atomic_load_acq_32(p) ((uint32_t)ReadAcquire((volatile LONG *)(p)))
#define atomic_store_rel_32(p, v) WriteRelease((volatile LONG *)(p), (LONG)(v))
#define atomic_set_int(p, v) ((void)InterlockedOr((volatile LONG *)(p), (LONG)(v)))
#define atomic_clear_int(p, v) ((void)InterlockedAnd((volatile LONG *)(p), ~(LONG)(v)))
#define atomic_add_int(p, v) ((void)InterlockedExchangeAdd((volatile LONG *)(p), (LONG)(v)))
#define atomic_set_long(p, v) ((void)InterlockedOr64((volatile LONG64 *)(p), (LONG64)(v)))
#define atomic_readandclear_long(p) ((uint64_t)InterlockedExchange64((volatile LONG64 *)(p), 0))
#define atomic_cmpset_long(p, o, n) (InterlockedCompareExchange64((volatile LONG64 *)(p), (LONG64)(n), (LONG64)(o)) == (LONG64)(o))
#define atomic_cmpset_64 atomic_cmpset_long
#define atomic_cmpset_32(p, o, n) (InterlockedCompareExchange((volatile LONG *)(p), (LONG)(n), (LONG)(o)) == (LONG)(o))

/* KeMemoryBarrier uses SSE2 instructions, which these files are built without */
static __inline void HvpMemoryBarrier(void) { LONG Barrier = 0; InterlockedOr(&Barrier, 0); }

struct mtx { KSPIN_LOCK Lock; KIRQL OldIrql; PVOID volatile Owner; };
#define MTX_SPIN 0
#define MTX_DEF 0
static __inline void mtx_init(struct mtx *m, const char *n, const char *t, int f) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(t); UNREFERENCED_PARAMETER(f); KeInitializeSpinLock(&m->Lock); m->Owner = NULL; }
static __inline void mtx_destroy(struct mtx *m) { ASSERT(m->Owner == NULL); UNREFERENCED_PARAMETER(m); }
static __inline void mtx_lock_spin(struct mtx *m) { KIRQL Irql; KeAcquireSpinLock(&m->Lock, &Irql); m->OldIrql = Irql; m->Owner = KeGetCurrentPrcb(); }
static __inline void mtx_unlock_spin(struct mtx *m) { KIRQL Irql = m->OldIrql; m->Owner = NULL; KeReleaseSpinLock(&m->Lock, Irql); }
#define mtx_owned(m) ((m)->Owner == KeGetCurrentPrcb())

void critical_enter(void);
void critical_exit(void);
static __inline int flsl(int64_t v) { return v ? 64 - __builtin_clzll((uint64_t)v) : 0; }
static __inline int fls(int v) { return v ? 32 - __builtin_clz((unsigned)v) : 0; }
static __inline int ffs(int v) { return __builtin_ffs(v); }

struct bintime { int64_t sec; uint64_t frac; };
#define SBT_1S ((sbintime_t)1 << 32)
#define SBT_1US (SBT_1S / 1000000)
void binuptime(struct bintime *bt);
sbintime_t sbinuptime(void);
static __inline void bintime_add(struct bintime *a, const struct bintime *b) { uint64_t u = a->frac; a->frac += b->frac; if (u > a->frac) a->sec++; a->sec += b->sec; }
static __inline void bintime_sub(struct bintime *a, const struct bintime *b) { uint64_t u = a->frac; a->frac -= b->frac; if (u < a->frac) a->sec--; a->sec -= b->sec; }
static __inline void bintime_mul(struct bintime *a, u_int x) { uint64_t p1 = (a->frac & 0xffffffffULL) * x, p2 = (a->frac >> 32) * x + (p1 >> 32); a->sec *= x; a->sec += (int64_t)(p2 >> 32); a->frac = (p2 << 32) | (p1 & 0xffffffffULL); }
#define bintime_cmp(a, b, cmp) (((a)->sec == (b)->sec) ? ((a)->frac cmp (b)->frac) : ((a)->sec cmp (b)->sec))
static __inline sbintime_t bttosbt(const struct bintime b) { return (b.sec << 32) + (int64_t)(b.frac >> 32); }
#define FREQ2BT(freq, bt) do { (bt)->sec = 0; (bt)->frac = ((uint64_t)0x8000000000000000ULL / (freq)) << 1; } while (0)

typedef void callout_func_t(void *);
/* Due at a time stamp counter value; the virtual processor that owns the timer looks at it and runs the function */
struct callout { callout_func_t *Function; void *Argument; volatile LONG Pending; volatile LONG Active; volatile LONG64 Deadline; };
void HvpRunCallout(struct callout *c);
void callout_init(struct callout *c, int mpsafe);
int callout_stop(struct callout *c);
void callout_drain(struct callout *c);
void callout_reset_sbt_curcpu(struct callout *c, sbintime_t sbt, sbintime_t pr, callout_func_t *f, void *arg, int flags);
#define callout_active(c) ((c)->Active != 0)
#define callout_pending(c) ((c)->Pending != 0)
#define callout_deactivate(c) ((void)InterlockedExchange(&(c)->Active, 0))

struct unrhdr;
struct trapframe;
struct unrhdr *new_unrhdr(int low, int high, void *mutex);
void delete_unrhdr(struct unrhdr *uh);
int alloc_unr(struct unrhdr *uh);
void free_unr(struct unrhdr *uh, u_int item);

void smp_rendezvous(void (*setup)(void *), void (*action)(void *), void (*teardown)(void *), void *arg);
void ipi_cpu(int cpu, u_int ipi);

struct pmap
{
    uint64_t *pm_pmltop;
    volatile int64_t pm_eptgen;
    cpuset_t pm_active;
};
typedef struct pmap *pmap_t;

#define rdmsr(msr) __readmsr(msr)
#define wrmsr(msr, value) __writemsr((msr), (value))
#define rcr0() __readcr0()
#define rcr2() __readcr2()
#define rcr3() __readcr3()
#define rcr4() __readcr4()
#define load_cr0(v) __writecr0(v)
#define load_cr2(v) __writecr2(v)
#define load_cr4(v) __writecr4(v)
#define rxcr(i) _xgetbv(i)
#define load_xcr(i, v) _xsetbv((i), (v))
/* High:Low / Divisor, for High < Divisor */
static __inline uint64_t HvpDivide128(uint64_t High, uint64_t Low, uint64_t Divisor) { uint64_t Quotient, Remainder; ASSERT(High < Divisor); __asm__("divq %4" : "=a"(Quotient), "=d"(Remainder) : "a"(Low), "d"(High), "r"(Divisor) : "cc"); return Quotient; }
#define rdtsc() __rdtsc()
#define rdr0() __readdr(0)
#define rdr1() __readdr(1)
#define rdr2() __readdr(2)
#define rdr3() __readdr(3)
#define rdr6() __readdr(6)
#define rdr7() __readdr(7)
#define load_dr0(v) __writedr(0, (v))
#define load_dr1(v) __writedr(1, (v))
#define load_dr2(v) __writedr(2, (v))
#define load_dr3(v) __writedr(3, (v))
#define load_dr6(v) __writedr(6, (v))
#define load_dr7(v) __writedr(7, (v))
#define disable_intr() _disable()
#define enable_intr() _enable()
#define read_rflags() __readeflags()
#define write_rflags(v) __writeeflags(v)
#define wbinvd() __wbinvd()
#define cpu_spinwait() YieldProcessor()

struct region_descriptor { uint16_t rd_limit; uint64_t rd_base; } __packed;
static __inline void sgdt(struct region_descriptor *d) { __asm__ __volatile__("sgdt %0" : "=m"(*d)); }
static __inline void sidt(struct region_descriptor *d) { __asm__ __volatile__("sidt %0" : "=m"(*d)); }
static __inline void bare_lgdt(struct region_descriptor *d) { __asm__ __volatile__("lgdt %0" : : "m"(*d)); }
static __inline void lidt(struct region_descriptor *d) { __asm__ __volatile__("lidt %0" : : "m"(*d)); }
static __inline uint16_t sldt(void) { uint16_t s; __asm__ __volatile__("sldt %0" : "=r"(s)); return s; }
static __inline void lldt(uint16_t s) { __asm__ __volatile__("lldt %0" : : "r"(s)); }
static __inline void do_cpuid(u_int leaf, u_int *regs) { __cpuid((int *)regs, leaf); }
static __inline void cpuid_count(u_int leaf, u_int sub, u_int *regs) { __cpuidex((int *)regs, leaf, sub); }

#define PSL_C 0x00000001
#define PSL_PF 0x00000004
#define PSL_AF 0x00000010
#define PSL_Z 0x00000040
#define PSL_N 0x00000080
#define PSL_T 0x00000100
#define PSL_I 0x00000200
#define PSL_D 0x00000400
#define PSL_V 0x00000800
#define PSL_RF 0x00010000
#define PSL_VM 0x00020000
#define PSL_AC 0x00040000

#define IDT_DE 0
#define IDT_DB 1
#define IDT_NMI 2
#define IDT_BP 3
#define IDT_OF 4
#define IDT_BR 5
#define IDT_UD 6
#define IDT_NM 7
#define IDT_DF 8
#define IDT_TS 10
#define IDT_NP 11
#define IDT_SS 12
#define IDT_GP 13
#define IDT_PF 14
#define IDT_MF 16
#define IDT_AC 17
#define IDT_MC 18
#define IDT_XF 19

#define SDT_SYSLDT 2
#define SDT_SYSTSS 9
#define SDT_SYSBSY 11
#define SDT_MEMRO 16
#define SDT_MEMRW 18
#define SDT_MEMRWA 19

#define PGEX_P 0x01
#define PGEX_W 0x02
#define PGEX_U 0x04
#define PGEX_RSV 0x08
#define PGEX_I 0x10
#define PG_V 0x001
#define PG_RW 0x002
#define PG_U 0x004
#define PG_A 0x020
#define PG_M 0x040
#define PG_PS 0x080
#define DBREG_DR6_RESERVED1 0xffff0ff0
#define DBREG_DR6_BS 0x4000
#define DBREG_DR7_RESERVED1 0x0400

#define bootverbose 0

extern u_int cpu_feature2, cpu_stdext_feature, cpu_stdext_feature2, cpu_stdext_feature3, cpu_id, cpu_high, cpu_exthigh, amd_feature, amd_feature2;
/* EDX of CPUID leaf 7 subleaf 2, and the parts of it a guest gets */
extern u_int HvpStdextSubleaf2;
#define HV_CPUID_BHI_CTRL 0x00000010
/* CPUID Fn8000_0021_EAX: fast short REP STOSB, REPE CMPSB and REP SCASB, enhanced REP MOVSB; 0F 01/7 reclaimed; EPSF */
#define HV_CPUID_FAST_STRINGS 0x00088C00
#define HV_CPUID_OPCODE_0F017 0x00010000
#define HV_CPUID_EPSF 0x00040000
#define HV_SPEC_CTRL_BHI_DIS_S 0x00000400
extern uint64_t cpu_ia32_arch_caps;
extern uint64_t tsc_freq;
extern u_int vm_maxcpu;
extern int nmi_flush_l1d_sw;
extern int HvpCpuVendor;
#define vmm_is_intel() (HvpCpuVendor == 1)
#define vmm_is_svm() (HvpCpuVendor == 2)
void HvpInitializeProcessorFeatures(void);
void HvpStartClockCalibration(void);
uint32_t cpu_auxmsr(void);
extern u_int amd_extended_feature2;
int lapic_ipi_alloc(void);
void lapic_ipi_free(int vector);

#include "x86/specialreg.h"
#include "x86/apicreg.h"
#include "machine/vmm.h"
#include "hvvm.h"
#include "machine/vmm_instruction_emul.h"
