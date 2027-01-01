/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPICA OS layer of the ACPICA host tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "hostosl.h"

/* Single-threaded OSL: tables live in host memory, whose addresses serve as physical addresses */
static ACPI_TABLE_RSDP Rsdp;
static struct { ACPI_TABLE_HEADER Header; UINT64 Entries[2]; } __attribute__((packed)) Xsdt;
static ACPI_TABLE_FADT Fadt;

ACPI_STATUS AcpiOsInitialize(void) { return AE_OK; }
ACPI_STATUS AcpiOsTerminate(void) { return AE_OK; }
ACPI_PHYSICAL_ADDRESS AcpiOsGetRootPointer(void) { return (ACPI_PHYSICAL_ADDRESS)(uintptr_t)&Rsdp; }
ACPI_STATUS AcpiOsPredefinedOverride(const ACPI_PREDEFINED_NAMES *Init, ACPI_STRING *New) { *New = NULL; return AE_OK; }
ACPI_STATUS AcpiOsTableOverride(ACPI_TABLE_HEADER *Existing, ACPI_TABLE_HEADER **New) { *New = NULL; return AE_OK; }
ACPI_STATUS AcpiOsPhysicalTableOverride(ACPI_TABLE_HEADER *Existing, ACPI_PHYSICAL_ADDRESS *Address, UINT32 *Length)
{
    *Address = 0;
    return AE_OK;
}
ACPI_STATUS AcpiOsCreateLock(ACPI_SPINLOCK *Lock)
{
    pthread_mutex_t *Mutex = malloc(sizeof(*Mutex));
    if (!Mutex)
        return AE_NO_MEMORY;
    pthread_mutex_init(Mutex, NULL);
    *Lock = Mutex;
    return AE_OK;
}
void AcpiOsDeleteLock(ACPI_SPINLOCK Lock) { pthread_mutex_destroy(Lock); free(Lock); }
ACPI_CPU_FLAGS AcpiOsAcquireLock(ACPI_SPINLOCK Lock) { pthread_mutex_lock(Lock); return 0; }
void AcpiOsReleaseLock(ACPI_SPINLOCK Lock, ACPI_CPU_FLAGS Flags) { pthread_mutex_unlock(Lock); }

typedef struct { pthread_mutex_t Mutex; pthread_cond_t Cond; UINT32 Units; } HOST_SEMAPHORE;
void (*HostOslWaitHook)(ACPI_SEMAPHORE Handle);

ACPI_STATUS AcpiOsCreateSemaphore(UINT32 Max, UINT32 Initial, ACPI_SEMAPHORE *Handle)
{
    HOST_SEMAPHORE *Sem = malloc(sizeof(*Sem));
    if (!Sem)
        return AE_NO_MEMORY;
    pthread_mutex_init(&Sem->Mutex, NULL);
    pthread_cond_init(&Sem->Cond, NULL);
    Sem->Units = Initial;
    *Handle = Sem;
    return AE_OK;
}
ACPI_STATUS AcpiOsDeleteSemaphore(ACPI_SEMAPHORE Handle)
{
    HOST_SEMAPHORE *Sem = Handle;
    pthread_cond_destroy(&Sem->Cond);
    pthread_mutex_destroy(&Sem->Mutex);
    free(Sem);
    return AE_OK;
}
ACPI_STATUS AcpiOsWaitSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units, UINT16 Timeout)
{
    HOST_SEMAPHORE *Sem = Handle;

    pthread_mutex_lock(&Sem->Mutex);
    while (Sem->Units < Units)
    {
        if (Timeout != ACPI_WAIT_FOREVER)
        {
            pthread_mutex_unlock(&Sem->Mutex);
            return AE_TIME;
        }
        if (HostOslWaitHook)
            HostOslWaitHook(Handle);
        pthread_cond_wait(&Sem->Cond, &Sem->Mutex);
    }
    Sem->Units -= Units;
    pthread_mutex_unlock(&Sem->Mutex);
    return AE_OK;
}
ACPI_STATUS AcpiOsSignalSemaphore(ACPI_SEMAPHORE Handle, UINT32 Units)
{
    HOST_SEMAPHORE *Sem = Handle;

    pthread_mutex_lock(&Sem->Mutex);
    Sem->Units += Units;
    pthread_cond_broadcast(&Sem->Cond);
    pthread_mutex_unlock(&Sem->Mutex);
    return AE_OK;
}
#if (ACPI_MUTEX_TYPE != ACPI_BINARY_SEMAPHORE)
ACPI_STATUS AcpiOsCreateMutex(ACPI_MUTEX *Handle) { return AcpiOsCreateSemaphore(1, 1, (ACPI_SEMAPHORE *)Handle); }
void AcpiOsDeleteMutex(ACPI_MUTEX Handle) { AcpiOsDeleteSemaphore((ACPI_SEMAPHORE)Handle); }
ACPI_STATUS AcpiOsAcquireMutex(ACPI_MUTEX Handle, UINT16 Timeout) { return AcpiOsWaitSemaphore((ACPI_SEMAPHORE)Handle, 1, Timeout); }
void AcpiOsReleaseMutex(ACPI_MUTEX Handle) { AcpiOsSignalSemaphore((ACPI_SEMAPHORE)Handle, 1); }
#endif

#ifndef ACPI_USE_LOCAL_CACHE
ACPI_STATUS AcpiOsCreateCache(char *Name, UINT16 ObjectSize, UINT16 MaxDepth, ACPI_CACHE_T **Cache)
{
    UINT16 *Size = malloc(sizeof(*Size));
    if (!Size)
        return AE_NO_MEMORY;
    *Size = ObjectSize;
    *Cache = (ACPI_CACHE_T *)Size;
    return AE_OK;
}
ACPI_STATUS AcpiOsDeleteCache(ACPI_CACHE_T *Cache) { free(Cache); return AE_OK; }
ACPI_STATUS AcpiOsPurgeCache(ACPI_CACHE_T *Cache) { return AE_OK; }
void *AcpiOsAcquireObject(ACPI_CACHE_T *Cache) { return calloc(1, *(UINT16 *)Cache); }
ACPI_STATUS AcpiOsReleaseObject(ACPI_CACHE_T *Cache, void *Object) { free(Object); return AE_OK; }
#endif

void *AcpiOsAllocate(ACPI_SIZE Size) { return malloc(Size); }
void AcpiOsFree(void *Memory) { free(Memory); }
void *AcpiOsMapMemory(ACPI_PHYSICAL_ADDRESS Where, ACPI_SIZE Length) { return (void *)(uintptr_t)Where; }
void *AcpiOsMapOperationRegion(ACPI_PHYSICAL_ADDRESS Where, ACPI_SIZE Length) { return (void *)(uintptr_t)Where; }
void AcpiOsUnmapMemory(void *LogicalAddress, ACPI_SIZE Size) { }
ACPI_STATUS AcpiOsGetPhysicalAddress(void *LogicalAddress, ACPI_PHYSICAL_ADDRESS *PhysicalAddress)
{
    *PhysicalAddress = (ACPI_PHYSICAL_ADDRESS)(uintptr_t)LogicalAddress;
    return AE_OK;
}
ACPI_STATUS AcpiOsInstallInterruptHandler(UINT32 Level, ACPI_OSD_HANDLER Handler, void *Context) { return AE_OK; }
ACPI_STATUS AcpiOsRemoveInterruptHandler(UINT32 Level, ACPI_OSD_HANDLER Handler) { return AE_OK; }
ACPI_THREAD_ID AcpiOsGetThreadId(void) { return (ACPI_THREAD_ID)(uintptr_t)pthread_self(); }
/* Work runs only when the test drains the queue, as a worker thread would once the interpreter lets go */
static struct { ACPI_OSD_EXEC_CALLBACK Function; void *Context; } Queued[64];
static UINT32 QueuedHead, QueuedTail;
static pthread_mutex_t QueuedLock = PTHREAD_MUTEX_INITIALIZER;
void (*HostOslExecuteHook)(ACPI_OSD_EXEC_CALLBACK Function, void *Context);

ACPI_STATUS AcpiOsExecute(ACPI_EXECUTE_TYPE Type, ACPI_OSD_EXEC_CALLBACK Function, void *Context)
{
    if (HostOslExecuteHook)
    {
        HostOslExecuteHook(Function, Context);
        return AE_OK;
    }
    pthread_mutex_lock(&QueuedLock);
    if (QueuedTail - QueuedHead >= ACPI_ARRAY_LENGTH(Queued))
    {
        pthread_mutex_unlock(&QueuedLock);
        return AE_NO_MEMORY;
    }
    Queued[QueuedTail % ACPI_ARRAY_LENGTH(Queued)].Function = Function;
    Queued[QueuedTail % ACPI_ARRAY_LENGTH(Queued)].Context = Context;
    QueuedTail++;
    pthread_mutex_unlock(&QueuedLock);
    return AE_OK;
}

void HostOslRunQueued(void)
{
    for (;;)
    {
        ACPI_OSD_EXEC_CALLBACK Function;
        void *Context;

        pthread_mutex_lock(&QueuedLock);
        if (QueuedHead == QueuedTail)
        {
            pthread_mutex_unlock(&QueuedLock);
            return;
        }
        Function = Queued[QueuedHead % ACPI_ARRAY_LENGTH(Queued)].Function;
        Context = Queued[QueuedHead % ACPI_ARRAY_LENGTH(Queued)].Context;
        QueuedHead++;
        pthread_mutex_unlock(&QueuedLock);
        Function(Context);
    }
}
void AcpiOsWaitEventsComplete(void) { }
void AcpiOsSleep(UINT64 Milliseconds) { }
void AcpiOsStall(UINT32 Microseconds) { }
ACPI_STATUS AcpiOsReadPort(ACPI_IO_ADDRESS Address, UINT32 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWritePort(ACPI_IO_ADDRESS Address, UINT32 Value, UINT32 Width) { return AE_OK; }
ACPI_STATUS AcpiOsReadMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWriteMemory(ACPI_PHYSICAL_ADDRESS Address, UINT64 Value, UINT32 Width) { return AE_OK; }
ACPI_STATUS AcpiOsReadPciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 *Value, UINT32 Width) { *Value = 0; return AE_OK; }
ACPI_STATUS AcpiOsWritePciConfiguration(ACPI_PCI_ID *PciId, UINT32 Reg, UINT64 Value, UINT32 Width) { return AE_OK; }
UINT64 AcpiOsGetTimer(void) { static UINT64 Ticks; return Ticks += 10; }
ACPI_STATUS AcpiOsSignal(UINT32 Function, void *Info) { return AE_OK; }
ACPI_STATUS AcpiOsEnterSleep(UINT8 SleepState, UINT32 RegaValue, UINT32 RegbValue) { return AE_OK; }
void ACPI_INTERNAL_VAR_XFACE AcpiOsPrintf(const char *Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    vprintf(Format, Args);
    va_end(Args);
}
void AcpiOsVprintf(const char *Format, va_list Args) { vprintf(Format, Args); }

static void Checksum(UINT8 *Table, UINT32 Length, UINT8 *Field)
{
    UINT8 Sum = 0;
    UINT32 Index;

    *Field = 0;
    for (Index = 0; Index < Length; Index++)
        Sum += Table[Index];
    *Field = (UINT8)-Sum;
}

static void Header(ACPI_TABLE_HEADER *Table, const char *Signature, UINT32 Length, UINT8 Revision)
{
    memcpy(Table->Signature, Signature, ACPI_NAMESEG_SIZE);
    Table->Length = Length;
    Table->Revision = Revision;
    memcpy(Table->OemId, "LIBNT ", ACPI_OEM_ID_SIZE);
    memcpy(Table->OemTableId, "LIBNTOSL", ACPI_OEM_TABLE_ID_SIZE);
    Checksum((UINT8 *)Table, Length, &Table->Checksum);
}

void HostOslBuildTables(void *Dsdt, void *Table)
{
    Fadt.Header.Length = sizeof(Fadt);
    Fadt.Flags = ACPI_FADT_HW_REDUCED;
    Fadt.MinorRevision = 1;
    Fadt.XDsdt = (UINT64)(uintptr_t)Dsdt;
    Header(&Fadt.Header, ACPI_SIG_FADT, sizeof(Fadt), 6);

    Xsdt.Entries[0] = (UINT64)(uintptr_t)&Fadt;
    Xsdt.Entries[1] = (UINT64)(uintptr_t)Table;
    Header(&Xsdt.Header, ACPI_SIG_XSDT, Table != NULL ? sizeof(Xsdt) : sizeof(Xsdt) - sizeof(Xsdt.Entries[1]), 1);

    memcpy(Rsdp.Signature, ACPI_SIG_RSDP, sizeof(Rsdp.Signature));
    memcpy(Rsdp.OemId, "LIBNT ", ACPI_OEM_ID_SIZE);
    Rsdp.Revision = 2;
    Rsdp.Length = sizeof(Rsdp);
    Rsdp.XsdtPhysicalAddress = (UINT64)(uintptr_t)&Xsdt;
    Checksum((UINT8 *)&Rsdp, ACPI_RSDP_CHECKSUM_LENGTH, &Rsdp.Checksum);
    Checksum((UINT8 *)&Rsdp, ACPI_RSDP_XCHECKSUM_LENGTH, &Rsdp.ExtendedChecksum);
}
