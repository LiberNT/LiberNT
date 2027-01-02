/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that a process generator takes a fresh kernel seed whenever RNGSeedVersion changes
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "sdk/lib/csprng/csprng.c"
#include <hostcheck.h>
#include <string.h>

static ULONG Opens, Closes, Reads;
static BOOLEAN DenyOpen, FailRead, BumpDuringRead;
static UCHAR KernelByte;
static HANDLE NextHandle = (HANDLE)0x44, StaleHandle;
static DEVICE_TYPE StaleType;

static ULONGLONG *SeedVersion(VOID)
{
    return (ULONGLONG *)&((KUSER_SHARED_DATA *)HostSharedUserPage)->RNGSeedVersion;
}

VOID NTAPI RtlAcquireSRWLockExclusive(PRTL_SRWLOCK Lock)
{
    HOST_CHECK(Lock->Ptr == NULL);
    Lock->Ptr = Lock;
}

VOID NTAPI RtlReleaseSRWLockExclusive(PRTL_SRWLOCK Lock)
{
    HOST_CHECK(Lock->Ptr == Lock);
    Lock->Ptr = NULL;
}

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb, ULONG Share, ULONG Options)
{
    if (DenyOpen)
        return STATUS_ACCESS_DENIED;
    ++Opens;
    *Handle = NextHandle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    HOST_CHECK(Handle == NextHandle);
    ++Closes;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    HOST_CHECK(Code == IOCTL_KSEC_RANDOM_FILL_BUFFER);
    HOST_CHECK(Handle == NextHandle && Opens > Closes);
    ++Reads;
    if (FailRead)
        return STATUS_INSUFFICIENT_RESOURCES;
    memset(Output, KernelByte, OutputLength);
    if (BumpDuringRead)
    {
        BumpDuringRead = FALSE;
        ++*SeedVersion();
    }
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = OutputLength;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Info, ULONG Length, FS_INFORMATION_CLASS Class)
{
    PFILE_FS_DEVICE_INFORMATION Device = Info;

    HOST_CHECK(Class == FileFsDeviceInformation && Length == sizeof(*Device));
    if (Handle == StaleHandle && StaleType == 0)
        return STATUS_INVALID_HANDLE;
    Device->DeviceType = Handle == StaleHandle ? StaleType : FILE_DEVICE_KSEC;
    Device->Characteristics = 0;
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = sizeof(*Device);
    return STATUS_SUCCESS;
}

static void Draw(UCHAR Bytes[32])
{
    memset(Bytes, 0, 32);
    HOST_CHECK(RosCsprngFill(Bytes, 32));
}

static void Template(void)
{
    UCHAR Bytes[32];

    *SeedVersion() = 7;
    KernelByte = 0x11;
    RosCsprngProcessAttach();
    Draw(Bytes);
}

static void TestVersion(void)
{
    UCHAR First[32], Second[32];
    ULONG i;

    Template();
    Draw(First);
    Draw(Second);
    HOST_CHECK(memcmp(First, Second, 32) != 0);
    HOST_CHECK(Reads == 1);

    ++*SeedVersion();
    Draw(First);
    HOST_CHECK(Reads == 2);
    for (i = 0; i < 10; i++)
        Draw(Second);
    HOST_CHECK(Reads == 2);

    *SeedVersion() += 0x100000000ULL;
    Draw(First);
    HOST_CHECK(Reads == 3);
}

static void TestCopies(void)
{
    UCHAR Saved[CSPRNG_SEED_SIZE], First[32], Second[32], Third[32];
    ULONGLONG Version;

    Template();
    memcpy(Saved, CsprngSeed, sizeof(Saved));
    Version = *SeedVersion();

    KernelByte = 0x22;
    *SeedVersion() = Version + 1;
    Draw(First);

    memcpy(CsprngSeed, Saved, sizeof(Saved));
    KernelByte = 0x33;
    *SeedVersion() = Version + 2;
    Draw(Second);
    HOST_CHECK(memcmp(First, Second, 32) != 0);

    /* The old state still counts when the kernel repeats a seed */
    *SeedVersion() = Version + 3;
    Draw(Third);
    HOST_CHECK(memcmp(Second, Third, 32) != 0);
}

static void TestSandbox(void)
{
    UCHAR Bytes[32];

    Template();
    DenyOpen = TRUE;
    ++*SeedVersion();
    Draw(Bytes);
    HOST_CHECK(Reads == 2);
}

static void TestFailure(void)
{
    UCHAR First[32], Second[32];

    Template();
    FailRead = TRUE;
    ++*SeedVersion();
    Draw(First);
    Draw(Second);
    HOST_CHECK(memcmp(First, Second, 32) != 0);
    HOST_CHECK(Reads == 3);
    FailRead = FALSE;
    Draw(First);
    HOST_CHECK(Reads == 4);
    Draw(First);
    HOST_CHECK(Reads == 4);
}

static void TestRace(void)
{
    UCHAR Bytes[32];

    Template();
    BumpDuringRead = TRUE;
    ++*SeedVersion();
    Draw(Bytes);
    HOST_CHECK(Reads == 2);
    Draw(Bytes);
    HOST_CHECK(Reads == 3);
    Draw(Bytes);
    HOST_CHECK(Reads == 3);
}

static void TestDetach(void)
{
    UCHAR Bytes[32];

    /* A module that never attaches keeps no handle */
    Draw(Bytes);
    HOST_CHECK(Opens == 1 && Closes == 1);

    Template();
    HOST_CHECK(Opens == 2 && Closes == 1);
    RosCsprngProcessDetach();
    HOST_CHECK(Opens == 2 && Closes == 2);
}

/* The sandbox closed the kept handle; type 0 leaves the value free, any other names a foreign object */
static void Lose(DEVICE_TYPE Type)
{
    StaleHandle = NextHandle;
    StaleType = Type;
    NextHandle = (HANDLE)((ULONG_PTR)NextHandle + 4);
}

static void TestStale(void)
{
    static const DEVICE_TYPE Types[] = { 0, FILE_DEVICE_DISK, FILE_DEVICE_NAMED_PIPE };
    UCHAR Bytes[32];
    ULONG i;

    Template();
    for (i = 0; i < sizeof(Types) / sizeof(Types[0]); i++)
    {
        Lose(Types[i]);
        ++*SeedVersion();
        Draw(Bytes);
        HOST_CHECK(Reads == 2 + i && Opens == 2 + i && Closes == 0);
        HOST_CHECK(CsprngDevice == NextHandle);
    }

    /* A process that may no longer open the device goes on with its old state */
    Lose(FILE_DEVICE_DISK);
    DenyOpen = TRUE;
    ++*SeedVersion();
    Draw(Bytes);
    HOST_CHECK(Reads == 4 && CsprngDevice == NULL);
    RosCsprngProcessDetach();
    HOST_CHECK(Closes == 0);
}

static void TestStaleDetach(void)
{
    Template();
    Lose(FILE_DEVICE_DISK);
    RosCsprngProcessDetach();
    HOST_CHECK(Closes == 0 && CsprngDevice == NULL);
}

int main(int argc, char **argv)
{
    static const struct { const char *Name; void (*Run)(void); } Cases[] =
    {
        { "version", TestVersion }, { "copies", TestCopies }, { "sandbox", TestSandbox },
        { "failure", TestFailure }, { "race", TestRace }, { "detach", TestDetach },
        { "stale", TestStale }, { "stale_detach", TestStaleDetach },
    };
    unsigned i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
        if (argc > 1 && !strcmp(argv[1], Cases[i].Name))
            Cases[i].Run();
    return HOST_CHECK_DONE();
}
