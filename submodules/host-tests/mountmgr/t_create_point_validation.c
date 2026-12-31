/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_MOUNTMGR_CREATE_POINT input validation accepts exactly what Windows 11 accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/mman.h>
#include <unistd.h>

#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>

#define WORKER_REACHED ((NTSTATUS)0xD15EA5E0L)
#define SMALL_LEN 128
#define SMALL_SYM 8
#define SMALL_DEV 64
#define GUARD_SIZE ((SIZE_T)sysconf(_SC_PAGESIZE))

static const WCHAR SymPayload[] = L"\\??\\MmcpHostZ:";
static const WCHAR DevPayload[] = L"\\Device\\MmcpHostNonexistent";
#define SYM_BYTES ((USHORT)(sizeof(SymPayload) - sizeof(WCHAR)))
#define DEV_BYTES ((USHORT)(sizeof(DevPayload) - sizeof(WCHAR)))

static ULONG WorkerCalls;
static USHORT WorkerSymLength, WorkerDevLength;
static WCHAR WorkerSymFirst, WorkerDevFirst;

NTSTATUS
MountMgrCreatePointWorker(
    IN PDEVICE_EXTENSION DeviceExtension,
    IN PUNICODE_STRING SymbolicLinkName,
    IN PUNICODE_STRING DeviceName)
{
    WorkerCalls++;
    WorkerSymLength = SymbolicLinkName->Length;
    WorkerDevLength = DeviceName->Length;
    WorkerSymFirst = SymbolicLinkName->Length ? SymbolicLinkName->Buffer[0] : 0xFFFF;
    WorkerDevFirst = DeviceName->Length ? DeviceName->Buffer[0] : 0xFFFF;
    return WORKER_REACHED;
}

/*
 * Runs one input through MountMgrCreatePoint. Buffer layout: symlink payload at 8,
 * device payload at 64; the caller then overrides the header fields. The buffer is
 * end-aligned to a guard page so that a read beyond InputLength crashes the test.
 */
static NTSTATUS Run(UCHAR *Buffer, ULONG InputLength,
                    USHORT SymOffset, USHORT SymLength, USHORT DevOffset, USHORT DevLength)
{
    static DEVICE_EXTENSION Extension;
    PMOUNTMGR_CREATE_POINT_INPUT Point = (PMOUNTMGR_CREATE_POINT_INPUT)Buffer;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Point->SymbolicLinkNameOffset = SymOffset;
    Point->SymbolicLinkNameLength = SymLength;
    Point->DeviceNameOffset = DevOffset;
    Point->DeviceNameLength = DevLength;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = 0;
    Status = MountMgrCreatePoint(&Extension, Irp);
    free(Irp);
    return Status;
}

/* Fills an end-aligned input inside the guarded span and returns the buffer start */
static UCHAR *GuardedInput(UCHAR *End, ULONG InputLength)
{
    UCHAR *Buffer = End - InputLength;
    ULONG i;

    for (i = 0; i < InputLength; i += 2)
    {
        Buffer[i] = 'X';
        Buffer[i + 1] = 0;
    }
    if (SMALL_SYM + SYM_BYTES <= InputLength)
        memcpy(Buffer + SMALL_SYM, SymPayload, SYM_BYTES);
    if (SMALL_DEV + DEV_BYTES <= InputLength)
        memcpy(Buffer + SMALL_DEV, DevPayload, DEV_BYTES);
    return Buffer;
}

int main(void)
{
    UCHAR *Span, *End, *Buffer;
    NTSTATUS Status;
    ULONG BaseCalls;

    Span = mmap(NULL, 2 * GUARD_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Span == MAP_FAILED)
        HostFail("no guard span");
    if (mprotect(Span + GUARD_SIZE, GUARD_SIZE, PROT_NONE))
        HostFail("no guard page");
    End = Span + GUARD_SIZE;

    /* valid input, tight end-aligned length: the device name ends exactly at the guard page */
    Buffer = GuardedInput(End, SMALL_DEV + DEV_BYTES);
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_DEV + DEV_BYTES, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == WORKER_REACHED, "valid input rejected with 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(WorkerCalls == 1, "the worker ran %u times for a valid input", (int)WorkerCalls);
    HOST_CHECK(WorkerSymLength == SYM_BYTES && WorkerDevLength == DEV_BYTES);
    HOST_CHECK(WorkerSymFirst == L'\\' && WorkerDevFirst == L'\\');

    /* slack input, same content: also accepted */
    Buffer = GuardedInput(End, SMALL_LEN);
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK(Status == WORKER_REACHED && WorkerCalls == 1);

    /* input shorter than the header */
    Buffer = GuardedInput(End, SMALL_LEN);
    WorkerCalls = 0;
    Status = Run(Buffer, sizeof(MOUNTMGR_CREATE_POINT_INPUT) - 1, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a short input gave 0x%08x", (unsigned)Status);
    HOST_CHECK(!WorkerCalls);

    /* the strings reach beyond the input */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_DEV + DEV_BYTES - 2, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && !WorkerCalls);

    /* a zero-length name still bounds-checks its offset */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_DEV + DEV_BYTES, SMALL_SYM, SYM_BYTES, SMALL_LEN, 0);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && !WorkerCalls);

    /* a zero-length device name inside the input reaches the worker */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_DEV + DEV_BYTES, SMALL_SYM, SYM_BYTES, SMALL_DEV, 0);
    HOST_CHECK_MSG(Status == WORKER_REACHED, "an empty device name gave 0x%08x", (unsigned)Status);
    HOST_CHECK(WorkerCalls == 1 && !WorkerDevLength);

    /* a zero-length symbolic link name is invalid (fails unfixed: the worker used to run) */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, 0, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "an empty link name gave 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!WorkerCalls, "the worker ran with an empty link name");

    /* the shortest possible link name, one character, reaches the worker */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, 2, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == WORKER_REACHED, "a one-character link name gave 0x%08x", (unsigned)Status);
    HOST_CHECK(WorkerCalls == 1 && WorkerSymLength == 2);

    /* a link whose first character is NUL is invalid (fails unfixed: the worker used to run) */
    Buffer[SMALL_SYM] = 0;
    Buffer[SMALL_SYM + 1] = 0;
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a NUL-led link name gave 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!WorkerCalls, "the worker ran with a NUL-led link name");

    /* a NUL later in the link name is fine */
    memcpy(Buffer + SMALL_SYM, SymPayload, SYM_BYTES);
    Buffer[SMALL_SYM + 4] = 0;
    Buffer[SMALL_SYM + 5] = 0;
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == WORKER_REACHED, "a link name with a NUL inside gave 0x%08x", (unsigned)Status);
    memcpy(Buffer + SMALL_SYM, SymPayload, SYM_BYTES);

    /* the link at offset zero reads the zero header field as a leading NUL: invalid (fails unfixed) */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, 0, SYM_BYTES, SMALL_DEV, DEV_BYTES);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a link at offset zero gave 0x%08x", (unsigned)Status);
    HOST_CHECK(!WorkerCalls);

    /* an odd link length stays invalid: the terminator would overwrite the last byte */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, SYM_BYTES - 1, SMALL_DEV, DEV_BYTES);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER && !WorkerCalls);

    /* an odd device name length is not the validation's business */
    WorkerCalls = 0;
    Status = Run(Buffer, SMALL_LEN, SMALL_SYM, SYM_BYTES, SMALL_DEV, DEV_BYTES - 1);
    HOST_CHECK_MSG(Status == WORKER_REACHED, "an odd device name length gave 0x%08x", (unsigned)Status);
    HOST_CHECK(WorkerCalls == 1 && WorkerDevLength == DEV_BYTES - 1);

    /* the longest accepted link name, in bounds */
    {
        static UCHAR Big[33000];
        ULONG i;

        for (i = 0; i < sizeof(Big); i += 2)
        {
            Big[i] = 'X';
            Big[i + 1] = 0;
        }
        memcpy(Big + SMALL_SYM, SymPayload, SYM_BYTES);
        memcpy(Big + 32800, DevPayload, 4);

        WorkerCalls = 0;
        Status = Run(Big, sizeof(Big), SMALL_SYM, MAXSHORT - 1, 32800, 4);
        HOST_CHECK_MSG(Status == WORKER_REACHED, "a MAXSHORT-1 link name gave 0x%08x", (unsigned)Status);
        HOST_CHECK(WorkerCalls == 1 && WorkerSymLength == MAXSHORT - 1);

        /* and the first length past it stays rejected: later arithmetic adds to the length in 16 bits */
        WorkerCalls = 0;
        Status = Run(Big, sizeof(Big), SMALL_SYM, MAXSHORT + 1, 32800, 4);
        HOST_CHECK(Status == STATUS_INVALID_PARAMETER && !WorkerCalls);
    }

    return HOST_CHECK_DONE();
}
