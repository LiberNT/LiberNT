/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disk mode-page users require the declared and transferred bytes they touch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/disk/disk.h"
#include <hostrt.h>
#include <string.h>

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
    FUNCTIONAL_DEVICE_EXTENSION FdoExtension;
    STORAGE_ADAPTER_DESCRIPTOR AdapterDescriptor;
} TEST_DEVICE;

static UCHAR ModeSenseResponse[MODE_DATA_SIZE];
static ULONG ModeSenseLength;
static ULONG ModeSenseCalls;
static UCHAR LastModeSensePage;
static ULONG ModeSelectCalls;
static ULONG ModeSelectBufferLength;
static BOOLEAN ModeSelectWriteToDevice;
static UCHAR ModeSelectBytes[64];
static ULONG PoolRedzoneCorruptions;

typedef struct _TEST_POOL_HEADER {
    ULONG Magic;
    SIZE_T Size;
} TEST_POOL_HEADER, *PTEST_POOL_HEADER;

#define TEST_POOL_MAGIC 0x4d504b44
#define TEST_POOL_REDZONE_SIZE 32
#define TEST_POOL_REDZONE_BYTE 0xc3

PVOID
NTAPI
ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PTEST_POOL_HEADER Header;
    PUCHAR User;
    SIZE_T TotalSize;

    (void)PoolType;
    (void)Tag;
    TotalSize = sizeof(*Header) + NumberOfBytes + TEST_POOL_REDZONE_SIZE;
    Header = malloc(TotalSize ? TotalSize : 1);
    if (!Header)
        return NULL;
    Header->Magic = TEST_POOL_MAGIC;
    Header->Size = NumberOfBytes;
    User = (PUCHAR)(Header + 1);
    memset(User, 0xa5, NumberOfBytes);
    memset(User + NumberOfBytes, TEST_POOL_REDZONE_BYTE, TEST_POOL_REDZONE_SIZE);
    HostPoolAllocations++;
    return User;
}

VOID
NTAPI
ExFreePool(PVOID P)
{
    PTEST_POOL_HEADER Header;
    PUCHAR Redzone;
    ULONG Index;

    if (!P)
        HostFail("ExFreePool(NULL)");
    Header = ((PTEST_POOL_HEADER)P) - 1;
    if (Header->Magic != TEST_POOL_MAGIC)
        HostFail("pool header magic corruption for %p", P);
    Redzone = (PUCHAR)P + Header->Size;
    for (Index = 0; Index < TEST_POOL_REDZONE_SIZE; Index++)
    {
        if (Redzone[Index] != TEST_POOL_REDZONE_BYTE)
        {
            PoolRedzoneCorruptions++;
            break;
        }
    }
    Header->Magic = 0;
    HostPoolFrees++;
    free(Header);
}

VOID
NTAPI
ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    (void)Tag;
    ExFreePool(P);
}

ULONG
NTAPI
__wrap_ClassModeSense(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_reads_bytes_(Length) PCHAR ModeSenseBuffer,
    _In_ ULONG Length,
    _In_ UCHAR PageMode
    )
{
    ULONG CopyLength;

    (void)DeviceObject;
    ModeSenseCalls++;
    LastModeSensePage = PageMode;
    CopyLength = ModeSenseLength;
    if (CopyLength > Length)
        CopyLength = Length;
    RtlCopyMemory(ModeSenseBuffer, ModeSenseResponse, CopyLength);
    return ModeSenseLength;
}

NTSTATUS
NTAPI
__wrap_ClassSendSrbSynchronous(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PSCSI_REQUEST_BLOCK Srb,
    _In_reads_bytes_opt_(BufferLength) PVOID BufferAddress,
    _In_ ULONG BufferLength,
    _In_ BOOLEAN WriteToDevice
    )
{
    ULONG CopyLength;

    (void)DeviceObject;
    (void)Srb;
    ModeSelectCalls++;
    ModeSelectBufferLength = BufferLength;
    ModeSelectWriteToDevice = WriteToDevice;
    CopyLength = BufferLength;
    if (CopyLength > sizeof(ModeSelectBytes))
        CopyLength = sizeof(ModeSelectBytes);
    RtlCopyMemory(ModeSelectBytes, BufferAddress, CopyLength);
    return STATUS_SUCCESS;
}

static VOID ResetFake(VOID)
{
    RtlZeroMemory(ModeSenseResponse, sizeof(ModeSenseResponse));
    ModeSenseLength = 0;
    ModeSenseCalls = 0;
    LastModeSensePage = 0;
    ModeSelectCalls = 0;
    ModeSelectBufferLength = 0;
    ModeSelectWriteToDevice = FALSE;
    RtlZeroMemory(ModeSelectBytes, sizeof(ModeSelectBytes));
    PoolRedzoneCorruptions = 0;
}

static VOID SetupDevice(TEST_DEVICE *Test)
{
    RtlZeroMemory(Test, sizeof(*Test));
    Test->Device.DeviceExtension = &Test->FdoExtension;
    Test->FdoExtension.DeviceObject = &Test->Device;
    Test->FdoExtension.CommonExtension.DeviceObject = &Test->Device;
    Test->FdoExtension.AdapterDescriptor = &Test->AdapterDescriptor;
    Test->FdoExtension.DiskGeometry.BytesPerSector = 512;
    Test->FdoExtension.TimeOutValue = 10;
    Test->AdapterDescriptor.SrbType = SRB_TYPE_SCSI_REQUEST_BLOCK;
}

static UCHAR *ModePageAt(ULONG Offset)
{
    return ModeSenseResponse + Offset;
}

static VOID BuildCachingResponse(ULONG PageOffset, UCHAR DeclaredLength)
{
    PUCHAR Page;
    ULONG Index;

    RtlZeroMemory(ModeSenseResponse, sizeof(ModeSenseResponse));
    ModeSenseLength = MODE_DATA_SIZE;
    ModeSenseResponse[0] = (UCHAR)(ModeSenseLength - 1);
    ModeSenseResponse[3] = (UCHAR)(PageOffset - sizeof(MODE_PARAMETER_HEADER));
    Page = ModePageAt(PageOffset);
    Page[0] = MODE_PAGE_CACHING;
    Page[1] = DeclaredLength;
    if (PageOffset + 2 < sizeof(ModeSenseResponse))
        Page[2] = 0x06;
    if (PageOffset + 3 < sizeof(ModeSenseResponse))
        Page[3] = 0x00;
    for (Index = 4; Index < 12; Index++)
    {
        if (PageOffset + Index < sizeof(ModeSenseResponse))
            Page[Index] = (UCHAR)(0x10 + Index);
    }
}

static VOID BuildInfoExceptionsResponse(ULONG PageOffset, UCHAR DeclaredLength)
{
    PUCHAR Page;
    ULONG Index;

    RtlZeroMemory(ModeSenseResponse, sizeof(ModeSenseResponse));
    ModeSenseLength = MODE_DATA_SIZE;
    ModeSenseResponse[0] = (UCHAR)(ModeSenseLength - 1);
    ModeSenseResponse[3] = (UCHAR)(PageOffset - sizeof(MODE_PARAMETER_HEADER));
    Page = ModePageAt(PageOffset);
    Page[0] = MODE_PAGE_FAULT_REPORTING;
    Page[1] = DeclaredLength;
    for (Index = 2; Index < 12; Index++)
    {
        if (PageOffset + Index < sizeof(ModeSenseResponse))
            Page[Index] = (UCHAR)(0x40 + Index);
    }
}

static VOID FillCacheInput(PDISK_CACHE_INFORMATION CacheInfo)
{
    RtlZeroMemory(CacheInfo, sizeof(*CacheInfo));
    CacheInfo->ParametersSavable = TRUE;
    CacheInfo->ReadCacheEnabled = TRUE;
    CacheInfo->WriteCacheEnabled = TRUE;
    CacheInfo->ReadRetentionPriority = EqualPriority;
    CacheInfo->WriteRetentionPriority = EqualPriority;
    CacheInfo->DisablePrefetchTransferLength = 0x0102;
    CacheInfo->PrefetchScalar = TRUE;
    CacheInfo->ScalarPrefetch.Minimum = 0x0304;
    CacheInfo->ScalarPrefetch.Maximum = 0x0506;
    CacheInfo->ScalarPrefetch.MaximumBlocks = 0x0708;
}

static VOID CheckCachingVariant(ULONG PageOffset, UCHAR DeclaredLength, PCSTR Name)
{
    TEST_DEVICE Test;
    DISK_CACHE_INFORMATION CacheInfo;
    NTSTATUS Status;

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(PageOffset, DeclaredLength);
    RtlZeroMemory(&CacheInfo, sizeof(CacheInfo));
    Status = DiskGetCacheInformation(&Test.FdoExtension, &CacheInfo);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s cache get status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(ModeSenseCalls == 1 && LastModeSensePage == MODE_PAGE_CACHING,
                   "%s cache mode-sense calls %lu page 0x%x", Name, (unsigned long)ModeSenseCalls, LastModeSensePage);
    HOST_CHECK_MSG(CacheInfo.WriteCacheEnabled == TRUE && CacheInfo.ReadCacheEnabled == TRUE,
                   "%s cache enables read %u write %u", Name, CacheInfo.ReadCacheEnabled, CacheInfo.WriteCacheEnabled);
    HOST_CHECK_MSG(CacheInfo.PrefetchScalar == TRUE, "%s cache scalar %u", Name, CacheInfo.PrefetchScalar);
    HOST_CHECK_MSG(CacheInfo.DisablePrefetchTransferLength == 0x1415,
                   "%s cache disable prefetch 0x%x", Name, CacheInfo.DisablePrefetchTransferLength);
    HOST_CHECK_MSG(CacheInfo.ScalarPrefetch.Minimum == 0x1617,
                   "%s cache minimum 0x%x", Name, CacheInfo.ScalarPrefetch.Minimum);
    HOST_CHECK_MSG(CacheInfo.ScalarPrefetch.Maximum == 0x1819,
                   "%s cache maximum 0x%x", Name, CacheInfo.ScalarPrefetch.Maximum);
    HOST_CHECK_MSG(CacheInfo.ScalarPrefetch.MaximumBlocks == 0x1a1b,
                   "%s cache ceiling 0x%x", Name, CacheInfo.ScalarPrefetch.MaximumBlocks);

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(PageOffset, DeclaredLength);
    FillCacheInput(&CacheInfo);
    Status = DiskSetCacheInformation(&Test.FdoExtension, &CacheInfo);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s cache set status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(ModeSelectCalls == 1, "%s cache mode-select calls %lu", Name, (unsigned long)ModeSelectCalls);
    HOST_CHECK_MSG(ModeSelectWriteToDevice == TRUE, "%s cache write direction %u", Name, ModeSelectWriteToDevice);
    HOST_CHECK_MSG(ModeSelectBufferLength == (ULONG)DeclaredLength + 2 + sizeof(MODE_PARAMETER_HEADER) + sizeof(MODE_PARAMETER_BLOCK),
                   "%s cache select length %lu", Name, (unsigned long)ModeSelectBufferLength);
    HOST_CHECK_MSG(ModeSelectBytes[12] == MODE_PAGE_CACHING && ModeSelectBytes[13] == DeclaredLength,
                   "%s cache selected page 0x%x length %u", Name, ModeSelectBytes[12], ModeSelectBytes[13]);
    HOST_CHECK_MSG((ModeSelectBytes[14] & 0x06) == 0x06,
                   "%s cache selected flags 0x%x", Name, ModeSelectBytes[14]);
    HOST_CHECK_MSG(ModeSelectBytes[16] == 0x01 && ModeSelectBytes[17] == 0x02,
                   "%s cache selected disable prefetch %02x%02x", Name, ModeSelectBytes[16], ModeSelectBytes[17]);
    HOST_CHECK_MSG(ModeSelectBytes[22] == 0x07 && ModeSelectBytes[23] == 0x08,
                   "%s cache selected ceiling %02x%02x", Name, ModeSelectBytes[22], ModeSelectBytes[23]);
}

static VOID CheckFullCachingPage(VOID)
{
    CheckCachingVariant(180, 10, "full-minimum");
    CheckCachingVariant(170, 18, "full-standard");
}

static VOID CheckShortCachingPage(VOID)
{
    TEST_DEVICE Test;
    DISK_CACHE_INFORMATION CacheInfo;
    NTSTATUS Status;

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(180, 8);
    RtlZeroMemory(&CacheInfo, sizeof(CacheInfo));
    Status = DiskGetCacheInformation(&Test.FdoExtension, &CacheInfo);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "short cache get status 0x%lx", (unsigned long)Status);

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(180, 8);
    FillCacheInput(&CacheInfo);
    Status = DiskSetCacheInformation(&Test.FdoExtension, &CacheInfo);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "short cache set status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(ModeSelectCalls == 0, "short cache mode-select calls %lu", (unsigned long)ModeSelectCalls);
}

static VOID CheckTruncatedCachingPage(VOID)
{
    TEST_DEVICE Test;
    DISK_CACHE_INFORMATION CacheInfo;
    NTSTATUS Status;

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(182, 10);
    RtlZeroMemory(&CacheInfo, sizeof(CacheInfo));
    Status = DiskGetCacheInformation(&Test.FdoExtension, &CacheInfo);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "truncated cache get status 0x%lx", (unsigned long)Status);

    ResetFake();
    SetupDevice(&Test);
    BuildCachingResponse(182, 10);
    FillCacheInput(&CacheInfo);
    Status = DiskSetCacheInformation(&Test.FdoExtension, &CacheInfo);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "truncated cache set status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(ModeSelectCalls == 0, "truncated cache mode-select calls %lu", (unsigned long)ModeSelectCalls);
    HOST_CHECK_MSG(PoolRedzoneCorruptions == 0, "truncated cache redzone corruptions %lu", (unsigned long)PoolRedzoneCorruptions);
}

static VOID CheckInfoExceptionsPage(VOID)
{
    TEST_DEVICE Test;
    MODE_INFO_EXCEPTIONS PageData;
    NTSTATUS Status;

    ResetFake();
    SetupDevice(&Test);
    BuildInfoExceptionsResponse(180, 10);
    RtlZeroMemory(&PageData, sizeof(PageData));
    Status = DiskGetInfoExceptionInformation(&Test.FdoExtension, &PageData);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "full info get status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(ModeSenseCalls == 1 && LastModeSensePage == MODE_PAGE_FAULT_REPORTING,
                   "full info mode-sense calls %lu page 0x%x", (unsigned long)ModeSenseCalls, LastModeSensePage);
    HOST_CHECK_MSG(PageData.PageCode == MODE_PAGE_FAULT_REPORTING && PageData.PageLength == 10,
                   "full info copied page 0x%x length %u", PageData.PageCode, PageData.PageLength);
    HOST_CHECK_MSG(PageData.ReportCount[0] == 0x48 && PageData.ReportCount[3] == 0x4b,
                   "full info report count %02x %02x %02x %02x",
                   PageData.ReportCount[0], PageData.ReportCount[1], PageData.ReportCount[2], PageData.ReportCount[3]);

    ResetFake();
    SetupDevice(&Test);
    BuildInfoExceptionsResponse(180, 8);
    RtlZeroMemory(&PageData, sizeof(PageData));
    Status = DiskGetInfoExceptionInformation(&Test.FdoExtension, &PageData);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "short info get status 0x%lx", (unsigned long)Status);

    ResetFake();
    SetupDevice(&Test);
    BuildInfoExceptionsResponse(182, 10);
    RtlZeroMemory(&PageData, sizeof(PageData));
    Status = DiskGetInfoExceptionInformation(&Test.FdoExtension, &PageData);
    HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED, "truncated info get status 0x%lx", (unsigned long)Status);
}

static VOID CheckClassFindModePageBounds(VOID)
{
    UCHAR Raw[16];

    RtlZeroMemory(Raw, sizeof(Raw));
    Raw[4] = MODE_PAGE_CACHING;
    Raw[5] = 10;
    HOST_CHECK_MSG(ClassFindModePage((PCHAR)Raw, sizeof(Raw), MODE_PAGE_CACHING, TRUE) == Raw + 4,
                   "classfind full result %p expected %p",
                   ClassFindModePage((PCHAR)Raw, sizeof(Raw), MODE_PAGE_CACHING, TRUE), Raw + 4);
    HOST_CHECK_MSG(ClassFindModePage((PCHAR)Raw, sizeof(Raw) - 2, MODE_PAGE_CACHING, TRUE) == NULL,
                   "classfind truncated result %p",
                   ClassFindModePage((PCHAR)Raw, sizeof(Raw) - 2, MODE_PAGE_CACHING, TRUE));
}

int main(void)
{
    HOST_CHECK(sizeof(MODE_CACHING_PAGE) == 12);
    HOST_CHECK(sizeof(MODE_INFO_EXCEPTIONS) == 12);
    CheckClassFindModePageBounds();
    CheckFullCachingPage();
    CheckShortCachingPage();
    CheckTruncatedCachingPage();
    CheckInfoExceptionsPage();
    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: disk mode-page users require the declared and transferred bytes they touch");
        return CheckResult;
    }
}
