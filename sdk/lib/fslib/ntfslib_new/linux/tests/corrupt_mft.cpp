/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify corrupt $MFT mount failure status and recovery after format
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <ntfs_linux.h>
#include <ntfsformat.h>
#include <ntfslib_new_internal.h>

static NTSTATUS
ImageWrite(_In_ PVOID Context,
           _In_ ULONGLONG Offset,
           _In_ ULONG Length,
           _In_ const void* Buffer)
{
    int Fd = *static_cast<int*>(Context);
    ssize_t Written = pwrite(Fd, Buffer, Length, static_cast<off_t>(Offset));
    return Written == static_cast<ssize_t>(Length) ? STATUS_SUCCESS : STATUS_END_OF_FILE;
}

static PVOID
ImageAlloc(_In_ PVOID Context, _In_ ULONG Length)
{
    (void)Context;
    return malloc(Length);
}

static void
ImageFree(_In_ PVOID Context, _In_ PVOID Buffer)
{
    (void)Context;
    free(Buffer);
}

int main()
{
    const ULONG SectorBytes = 512;
    const ULONGLONG TotalSectors = 16384;
    const ULONGLONG ImageBytes = TotalSectors * SectorBytes;
    FILE* Image = tmpfile();
    if (!Image)
        return 1;

    int Fd = fileno(Image);
    char Path[64];
    BootSector Boot;
    std::memset(&Boot, 0, sizeof(Boot));
    Boot.JumpInstruction[0] = 0xEB;
    Boot.JumpInstruction[1] = 0x52;
    Boot.JumpInstruction[2] = 0x90;
    std::memcpy(Boot.OEM_ID, "NTFS    ", 8);
    Boot.BytesPerSector = SectorBytes;
    Boot.SectorsPerCluster = 8;
    Boot.MediaDescriptor = 0xF8;
    Boot.SectorsInVolume = TotalSectors - 1;
    Boot.MFTLCN = 4;
    Boot.MFTMirrLCN = 2;
    Boot.ClustersPerFileRecord = -10;
    Boot.ClustersPerIndexRecord = -12;
    Boot.EndSector = 0xAA55;

    snprintf(Path, sizeof(Path), "/proc/self/fd/%d", Fd);
    if (ftruncate(Fd, static_cast<off_t>(ImageBytes)) != 0 ||
        pwrite(Fd, &Boot, sizeof(Boot), 0) != static_cast<ssize_t>(sizeof(Boot)))
    {
        fclose(Image);
        return 1;
    }

    if (!NT_SUCCESS(NtfsDiskInitializeLinux(Path, nullptr)))
    {
        fclose(Image);
        return 1;
    }

    PNtfsVolume Volume = reinterpret_cast<PNtfsVolume>(1);
    NTSTATUS Status = NtfsProbePartitionAndOpenVolume(SectorBytes, &Volume);
    NtfsDiskCloseLinux();
    if (Status != STATUS_DISK_CORRUPT_ERROR || Volume != NULL)
    {
        fprintf(stderr, "Expected STATUS_DISK_CORRUPT_ERROR (0x%08x), got 0x%08x (Volume=%p)\n",
                (unsigned)STATUS_DISK_CORRUPT_ERROR, (unsigned)Status, (void*)Volume);
        fclose(Image);
        return 1;
    }

    NtfsFormatParameters Params;
    std::memset(&Params, 0, sizeof(Params));
    Params.TotalSectors = TotalSectors;
    Params.BytesPerSector = SectorBytes;
    Params.SectorsPerCluster = 8;
    Params.MediaDescriptor = 0xF8;
    Params.QuickFormat = TRUE;
    Params.IoContext = &Fd;
    Params.Write = ImageWrite;
    Params.Allocate = ImageAlloc;
    Params.Free = ImageFree;

    Status = NtfsVolumeFormat(&Params);
    if (!NT_SUCCESS(Status))
    {
        fprintf(stderr, "NtfsVolumeFormat failed: 0x%08x\n", (unsigned)Status);
        fclose(Image);
        return 1;
    }

    if (!NT_SUCCESS(NtfsDiskInitializeLinux(Path, nullptr)))
    {
        fclose(Image);
        return 1;
    }

    Volume = NULL;
    Status = NtfsProbePartitionAndOpenVolume(SectorBytes, &Volume);
    if (!NT_SUCCESS(Status) || !Volume)
    {
        fprintf(stderr, "Open after format failed: 0x%08x\n", (unsigned)Status);
        NtfsDiskCloseLinux();
        fclose(Image);
        return 1;
    }

    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
    fclose(Image);
    return 0;
}
