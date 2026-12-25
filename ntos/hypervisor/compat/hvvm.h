/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Virtual machine and virtual processor objects shared with the bhyve engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct vlapic;
struct vm;

enum vcpu_state
{
    VCPU_IDLE,
    VCPU_FROZEN,
    VCPU_RUNNING,
    VCPU_SLEEPING
};

typedef struct _HV_CPUID_RESULT
{
    ULONG Function;
    ULONG Index;
    ULONG Registers[4];
    ULONG Mask[4];
} HV_CPUID_RESULT, *PHV_CPUID_RESULT;

struct vcpu
{
    struct mtx mtx;
    enum vcpu_state state;
    int vcpuid;
    int hostcpu;
    volatile int reqidle;
    struct vm *vm;
    void *cookie;
    struct vlapic *vlapic;
    enum x2apic_state x2apic_state;
    uint64_t exitintinfo;
    int nmi_pending;
    int extint_pending;
    int ExtIntVector;
    int exception_pending;
    int exc_vector;
    int exc_errcode_valid;
    uint32_t exc_errcode;
    volatile uint64_t guest_xcr0;
    volatile LONG64 KnownCr4;
    uint64_t SpecCtrl;
    uint64_t HostSpecCtrl;
    struct vm_exit exitinfo;
    cpuset_t exitinfo_cpuset;
    uint64_t nextrip;
    uint64_t tsc_offset;
    volatile LONG64 TscAdjust;
    ULONG64 RunCycles;
    PVOID GuestFpu;
    PVOID HostFpu;
    volatile LONG Claimed;
    KEVENT WakeEvent;
    ULONG ApicId;
    volatile LONG Events;
    volatile LONG SipiVector;
    volatile LONG EoiMask[8];
    LONG InterruptWindow;
    BOOLEAN Deleted;
    BOOLEAN WaitForSipi;
    BOOLEAN Halted;
    BOOLEAN DeepHalt;
    BOOLEAN FpuLoaded;
    BOOLEAN DebugRegisters;
    volatile int HaltInGuest;
    volatile LONG Polling;
    ULONG64 HaltLimit;
    PEX_TIMER SleepTimer;
    ULONG64 TimerDeadline;
};

#define HV_EVENT_INIT 1
#define HV_EVENT_SIPI 2
#define HV_EVENT_CANCEL 4

#define HV_WINDOW_CLOSED 0
#define HV_WINDOW_REQUESTED 1
#define HV_WINDOW_OPEN 2

#define vcpu_lock(v) mtx_lock_spin(&(v)->mtx)
#define vcpu_unlock(v) mtx_unlock_spin(&(v)->mtx)

struct vm_eventinfo
{
    cpuset_t *rptr;
    volatile int *sptr;
    volatile int *iptr;
};

typedef void (*vm_rendezvous_func_t)(struct vcpu *vcpu, void *arg);

#define HV_MAXIMUM_VPS 64
#define HV_APIC_TIMER_FREQUENCY (128 * 1024 * 1024)
#define HV_LARGE_PAGE_SHIFT 21
#define HV_LARGE_PAGE_SIZE (1ULL << HV_LARGE_PAGE_SHIFT)

#define HV_ACCESS_READ 1
#define HV_ACCESS_WRITE 2
#define HV_ACCESS_EXECUTE 4

typedef struct _HV_GPA_RANGE
{
    ULONG64 Gpa;
    ULONG64 Size;
    ULONG_PTR Address;
    ULONG64 DeviceAddress;
    ULONG Access;
    ULONG ChunkCount;
    PMDL Chunks[ANYSIZE_ARRAY];
} HV_GPA_RANGE, *PHV_GPA_RANGE;

#define HV_MAXIMUM_RANGES 512

typedef struct _HV_PCI_DEVICE HV_PCI_DEVICE, *PHV_PCI_DEVICE;

struct vm
{
    void *cookie;
    struct vcpu *vcpu[HV_MAXIMUM_VPS];
    struct pmap pmap;
    PEPROCESS Process;
    EX_PUSH_LOCK MapLock;
    EX_SPIN_LOCK RangeLock;
    ULONG RangeCount;
    PHV_GPA_RANGE Ranges[HV_MAXIMUM_RANGES];
    ULONG64 LockedPages;
    ULONG ContiguousFailures;
    EX_PUSH_LOCK PciLock;
    LIST_ENTRY PciDevices;
    PIOMMU_DMA_DOMAIN DmaDomain;
    DMA_IOMMU_INTERFACE_EX Iommu;
    volatile int suspend;
    volatile cpuset_t active_cpus;
    volatile cpuset_t startup_cpus;
    cpuset_t rendezvous_req_cpus;
    uint16_t maxcpus;
    void *iommu;
    BOOLEAN LocalApic;
    volatile LONG64 TscFrozenAt;
    BOOLEAN Enlightened;
    ULONG64 GuestOsId;
    ULONG64 HypercallMsr;
    ULONG64 ReferenceTscMsr;
    ULONG64 ReferenceScale;
    LONG64 ReferenceOffset;
    ULONG CpuidResultCount;
    PHV_CPUID_RESULT CpuidResults;
    ULONG CpuidExitCount;
    PULONG CpuidExits;
    ULONG ProcessorCount;
    ULONG64 ExtendedVmExits;
    ULONG64 ExceptionExitBitmap;
    ULONG64 MsrExitBitmap;
};

int64_t HvpTimeLeft(struct vcpu *vcpu);
bool HvpHaltInPlace(struct vcpu *vcpu);
bool HvpPollHalt(struct vcpu *vcpu, bool InterruptsEnabled);
void HvpArmTimer(struct vcpu *vcpu, ULONG64 Deadline, ULONG64 Cycles);
bool HvpCpuidExits(struct vcpu *vcpu, uint32_t leaf);
bool HvpLocalApicMsrAllowed(struct vcpu *vcpu);
int HvpMapApicAccessPage(struct vm *vm, void *page);
void HvpQueueEvent(struct vcpu *vcpu, LONG event);
int vmx_hv_msr(void *vcpui, u_int num, uint64_t *val, bool write);
int svm_hv_msr(void *vcpui, u_int num, uint64_t *val, bool write);
void HvpResetLocalApic(struct vcpu *vcpu);
void HvpGetLocalApicState(struct vcpu *vcpu, void *page);
void HvpSetLocalApicState(struct vcpu *vcpu, const void *page);
void HvpCalculateDestination(struct vm *vm, uint32_t dest, bool phys, cpuset_t *set);
int HvpSetApicBase(struct vcpu *vcpu, uint64_t value);
bool HvpGpaIsMapped(struct vm *vm, uint64_t gpa);
NTSTATUS HvpInitializeGuestMemory(struct vm *vm);
void HvpFreeGuestMemory(struct vm *vm);
NTSTATUS HvpMapGpaRange(struct vm *vm, ULONG_PTR Address, ULONG64 Gpa, ULONG64 Size, ULONG Access);
NTSTATUS HvpMapDeviceRange(struct vm *vm, ULONG64 DeviceAddress, ULONG64 Gpa, ULONG64 Size, ULONG Access);
NTSTATUS HvpUnmapGpaRange(struct vm *vm, ULONG64 Gpa, ULONG64 Size);
NTSTATUS HvpResolveGuestFault(struct vm *vm, ULONG64 Gpa, ULONG Access);
void HvpFlushGuestMappings(struct vm *vm);
NTSTATUS HvpAttachGuestMemory(struct vm *vm);
struct _HV_PCI_BAR;
void HvpUnmapDeviceRanges(struct vm *vm, const struct _HV_PCI_BAR *Bars, ULONG Count);
BOOLEAN HvpPciTranslateView(struct vm *vm, ULONG_PTR Address, ULONG64 Size, ULONG64 *Physical);
void HvpPciDeleteAll(struct vm *vm);
ULONG HvpReadSetting(PCWSTR Name);
void *vm_gpa_hold(struct vcpu *vcpu, uint64_t gpa, size_t len, int prot, void **cookie);
void vm_gpa_release(void *cookie);
int vm_map_mmio(struct vm *vm, uint64_t gpa, size_t len, uint64_t hpa);
int vm_unmap_mmio(struct vm *vm, uint64_t gpa, size_t len);
int vcpu_set_state(struct vcpu *vcpu, enum vcpu_state state, bool from_idle);
enum vcpu_state vcpu_get_state(struct vcpu *vcpu, int *hostcpu);
void vcpu_notify_event(struct vcpu *vcpu);
bool HvpNotifyFromInterrupt(struct vcpu *vcpu);
int vcpu_debugged(struct vcpu *vcpu);
int vm_smp_rendezvous(struct vcpu *vcpu, cpuset_t dest, vm_rendezvous_func_t func, void *arg);
cpuset_t vm_active_cpus(struct vm *vm);
uint16_t vm_get_maxcpus(struct vm *vm);
int vm_suspend(struct vm *vm, enum vm_suspend_how how);
void HvpSignalApicEoi(struct vcpu *vcpu, int vector);

static __inline struct vm *vcpu_vm(struct vcpu *vcpu) { return vcpu->vm; }
static __inline int vcpu_vcpuid(struct vcpu *vcpu) { return vcpu->vcpuid; }
static __inline const char *vm_name(struct vm *vm) { UNREFERENCED_PARAMETER(vm); return "vm"; }
static __inline struct vcpu *vm_vcpu(struct vm *vm, int vcpuid) { return vm->vcpu[vcpuid]; }
static __inline int vcpu_is_running(struct vcpu *vcpu, int *hostcpu) { return vcpu_get_state(vcpu, hostcpu) == VCPU_RUNNING; }
static __inline int vcpu_rendezvous_pending(struct vcpu *vcpu, struct vm_eventinfo *info) { return CPU_ISSET(vcpu->vcpuid, info->rptr); }
static __inline int vcpu_suspended(struct vm_eventinfo *info) { return *info->sptr; }
static __inline int vcpu_reqidle(struct vm_eventinfo *info) { return *info->iptr; }
int vcpu_should_yield(struct vcpu *vcpu);

#define VCPU_CTR0(vm, vcpuid, format) ((void)0)
#define VCPU_CTR1(vm, vcpuid, format, p1) ((void)0)
#define VCPU_CTR2(vm, vcpuid, format, p1, p2) ((void)0)
#define VCPU_CTR3(vm, vcpuid, format, p1, p2, p3) ((void)0)
#define VCPU_CTR4(vm, vcpuid, format, p1, p2, p3, p4) ((void)0)
#define VM_CTR0(vm, format) ((void)0)
#define VM_CTR1(vm, format, p1) ((void)0)
#define VM_CTR2(vm, format, p1, p2) ((void)0)
#define VM_CTR3(vm, format, p1, p2, p3) ((void)0)
#define VM_CTR4(vm, format, p1, p2, p3, p4) ((void)0)

#define VMM_STAT(type, desc) int HV_UNIQUE(hv_unused_stat_) __attribute__((unused))
#define VMM_STAT_INTEL(type, desc) int HV_UNIQUE(hv_unused_stat_) __attribute__((unused))
#define VMM_STAT_AMD(type, desc) int HV_UNIQUE(hv_unused_stat_) __attribute__((unused))
#define VMM_STAT_ARRAY(type, nelems, desc) int HV_UNIQUE(hv_unused_stat_) __attribute__((unused))
#define VMM_STAT_FUNC(type, desc, func) int HV_UNIQUE(hv_unused_stat_) __attribute__((unused))
#define vmm_stat_incr(vcpu, type, x) ((void)0)
#define vmm_stat_set(vcpu, type, x) ((void)0)
#define vmm_stat_array_incr(vcpu, type, index, x) ((void)0)
