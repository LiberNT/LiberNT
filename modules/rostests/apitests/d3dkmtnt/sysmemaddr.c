/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which system memory addresses an allocation accepts as its backing
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

typedef NTSTATUS (APIENTRY *PFN_KMT1)(PVOID);
typedef NTSTATUS (NTAPI *PFN_QUERY_SYSTEM)(ULONG, PVOID, ULONG, PULONG);
typedef NTSTATUS (NTAPI *PFN_ADJUST_PRIVILEGE)(ULONG, BOOLEAN, BOOLEAN, PBOOLEAN);

typedef struct _HANDLE_ENTRY_EX
{
    PVOID Object;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR HandleValue;
    ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex;
    USHORT ObjectTypeIndex;
    ULONG HandleAttributes;
    ULONG Reserved;
} HANDLE_ENTRY_EX;

typedef struct _HANDLE_INFORMATION_EX
{
    ULONG_PTR NumberOfHandles;
    ULONG_PTR Reserved;
    HANDLE_ENTRY_EX Handles[1];
} HANDLE_INFORMATION_EX;

#define SYSTEM_EXTENDED_HANDLE_INFORMATION 64
#define SE_DEBUG_PRIVILEGE_VALUE 20

static PFN_KMT1
SysMemWin32u(
    _In_ PCSTR Name)
{
    return (PFN_KMT1)GetProcAddress(LoadLibraryA("win32u.dll"), Name);
}

static PVOID
SysMemKernelObjectAddress(VOID)
{
    HMODULE Ntdll = GetModuleHandleA("ntdll.dll");
    PFN_QUERY_SYSTEM pQuery = (PFN_QUERY_SYSTEM)GetProcAddress(Ntdll, "NtQuerySystemInformation");
    PFN_ADJUST_PRIVILEGE pAdjust = (PFN_ADJUST_PRIVILEGE)GetProcAddress(Ntdll, "RtlAdjustPrivilege");
    HANDLE_INFORMATION_EX *Info = NULL;
    ULONG Size = 0x100000, Needed = 0;
    ULONG_PTR Index;
    HANDLE Process;
    BOOLEAN Was;
    PVOID Object = NULL;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (pQuery == NULL || pAdjust == NULL)
        return NULL;
    pAdjust(SE_DEBUG_PRIVILEGE_VALUE, TRUE, FALSE, &Was);
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &Process, 0, FALSE,
                         DUPLICATE_SAME_ACCESS))
        return NULL;
    for (;;)
    {
        Info = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Info == NULL)
            break;
        Status = pQuery(SYSTEM_EXTENDED_HANDLE_INFORMATION, Info, Size, &Needed);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Info);
        Info = NULL;
        Size = max(Size * 2, Needed + 0x10000);
    }
    if (Info != NULL && NT_SUCCESS(Status))
    {
        for (Index = 0; Index < Info->NumberOfHandles; ++Index)
        {
            if (Info->Handles[Index].UniqueProcessId == GetCurrentProcessId() &&
                Info->Handles[Index].HandleValue == (ULONG_PTR)Process)
            {
                Object = Info->Handles[Index].Object;
                break;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Info);
    CloseHandle(Process);
    return Object;
}

static NTSTATUS
SysMemCreate(
    _In_ PFN_KMT1 pCreate,
    _In_ D3DKMT_HANDLE hDevice,
    _In_ BOOLEAN ExistingHeap,
    _In_opt_ PVOID SystemMem,
    _Out_ D3DKMT_HANDLE *Allocation)
{
    D3DKMT_CREATESTANDARDALLOCATION Standard;
    D3DKMT_CREATEALLOCATION Create;
    D3DDDI_ALLOCATIONINFO2 Info;
    NTSTATUS Status;

    ZeroMemory(&Create, sizeof(Create));
    ZeroMemory(&Info, sizeof(Info));
    ZeroMemory(&Standard, sizeof(Standard));
    Info.pSystemMem = SystemMem;
    Create.hDevice = hDevice;
    Create.NumAllocations = 1;
    Create.pAllocationInfo2 = &Info;
    if (ExistingHeap)
    {
        Standard.Type = D3DKMT_STANDARDALLOCATIONTYPE_EXISTINGHEAP;
        Standard.ExistingHeapData.Size = 0x10000;
        Create.pStandardAllocation = &Standard;
        Create.Flags.ExistingSysMem = 1;
        Create.Flags.StandardAllocation = 1;
    }
    Status = pCreate(&Create);
    *Allocation = NT_SUCCESS(Status) ? Info.hAllocation : 0;
    return Status;
}

static VOID
SysMemDestroy(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE Allocation)
{
    PFN_KMT1 pDestroy = SysMemWin32u("NtGdiDdDDIDestroyAllocation");
    D3DKMT_DESTROYALLOCATION Destroy;

    if (pDestroy == NULL || Allocation == 0)
        return;
    ZeroMemory(&Destroy, sizeof(Destroy));
    Destroy.hDevice = hDevice;
    Destroy.phAllocationList = &Allocation;
    Destroy.AllocationCount = 1;
    pDestroy(&Destroy);
}

START_TEST(sysmemaddr)
{
    PFN_KMT1 pEnumAdapters2, pCreateDevice, pCreate;
    D3DKMT_ADAPTERINFO Adapters[16];
    D3DKMT_ENUMADAPTERS2 Enum;
    D3DKMT_HANDLE Allocation;
    PVOID UserMem, KernelObject, KernelPage;
    BOOLEAN UserAccepted = FALSE;
    NTSTATUS Status;
    UINT Adapter;
    BOOLEAN Heap;

    LoadLibraryA("gdi32.dll");
    pEnumAdapters2 = SysMemWin32u("NtGdiDdDDIEnumAdapters2");
    pCreateDevice = SysMemWin32u("NtGdiDdDDICreateDevice");
    pCreate = SysMemWin32u("NtGdiDdDDICreateAllocation");
    if (pEnumAdapters2 == NULL || pCreateDevice == NULL || pCreate == NULL)
    {
        skip("no D3DKMT system calls\n");
        return;
    }

    KernelObject = SysMemKernelObjectAddress();
    if (KernelObject == NULL)
    {
        skip("no kernel address to pass\n");
        return;
    }
    KernelPage = (PVOID)((ULONG_PTR)KernelObject & ~(ULONG_PTR)0xFFF);
    UserMem = VirtualAlloc(NULL, 0x100000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(UserMem != NULL, "VirtualAlloc failed %lu\n", GetLastError());
    if (UserMem == NULL)
        return;

    ZeroMemory(&Enum, sizeof(Enum));
    Enum.NumAdapters = ARRAYSIZE(Adapters);
    Enum.pAdapters = Adapters;
    if (!NT_SUCCESS(pEnumAdapters2(&Enum)) || Enum.NumAdapters == 0)
    {
        skip("no D3DKMT adapter\n");
        VirtualFree(UserMem, 0, MEM_RELEASE);
        return;
    }
    for (Adapter = 0; Adapter < Enum.NumAdapters; ++Adapter)
    {
        D3DKMT_CREATEDEVICE Device;

        ZeroMemory(&Device, sizeof(Device));
        Device.hAdapter = Adapters[Adapter].hAdapter;
        if (!NT_SUCCESS(pCreateDevice(&Device)))
            continue;

        for (Heap = 0; Heap < 2; ++Heap)
        {
            Status = SysMemCreate(pCreate, Device.hDevice, Heap, UserMem, &Allocation);
            if (NT_SUCCESS(Status))
            {
                UserAccepted = TRUE;
                SysMemDestroy(Device.hDevice, Allocation);
            }

            Status = SysMemCreate(pCreate, Device.hDevice, Heap, KernelPage, &Allocation);
            /* A hardware driver can refuse an allocation without its private data before the address matters */
            ok(Status == STATUS_INVALID_PARAMETER || (!Heap && !NT_SUCCESS(Status)), "adapter %u heap %u: kernel system memory 0x%08lx\n",
               Adapter, Heap, Status);
            if (NT_SUCCESS(Status))
                SysMemDestroy(Device.hDevice, Allocation);
        }
    }
    ok(UserAccepted, "no adapter accepted user system memory\n");
    VirtualFree(UserMem, 0, MEM_RELEASE);
}
