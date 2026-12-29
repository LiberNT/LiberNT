/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     On-disk 4Kn NTFS formatter artifact checks for USA stride, sector tails and index record sizing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "ntfsformat.h"

static unsigned Checks;
static unsigned Failures;

#define CHECK(expr)                                                            \
    do                                                                         \
    {                                                                          \
        Checks++;                                                              \
        if (!(expr))                                                           \
        {                                                                      \
            Failures++;                                                        \
            fprintf(stderr, "%s:%d: check failed: %s\n",                       \
                    __FILE__, __LINE__, #expr);                                \
        }                                                                      \
    } while (0)

struct SparseImage
{
    static const size_t PageSize = 4096;
    std::map<ULONGLONG, std::vector<UCHAR>> Pages;

    void Write(ULONGLONG Offset, ULONG Length, const void *Buffer)
    {
        const UCHAR *Src = static_cast<const UCHAR *>(Buffer);
        ULONG Done = 0;

        while (Done < Length)
        {
            ULONGLONG Pos = Offset + Done;
            ULONGLONG Page = Pos / PageSize;
            size_t InPage = static_cast<size_t>(Pos % PageSize);
            size_t Chunk = PageSize - InPage;
            if (Chunk > Length - Done)
                Chunk = Length - Done;
            auto &Buf = Pages[Page];
            if (Buf.empty())
                Buf.assign(PageSize, 0);
            memcpy(Buf.data() + InPage, Src + Done, Chunk);
            Done += static_cast<ULONG>(Chunk);
        }
    }

    void Read(ULONGLONG Offset, ULONG Length, void *Buffer) const
    {
        UCHAR *Dst = static_cast<UCHAR *>(Buffer);
        ULONG Done = 0;

        while (Done < Length)
        {
            ULONGLONG Pos = Offset + Done;
            ULONGLONG Page = Pos / PageSize;
            size_t InPage = static_cast<size_t>(Pos % PageSize);
            size_t Chunk = PageSize - InPage;
            if (Chunk > Length - Done)
                Chunk = Length - Done;
            auto It = Pages.find(Page);
            if (It == Pages.end())
                memset(Dst + Done, 0, Chunk);
            else
                memcpy(Dst + Done, It->second.data() + InPage, Chunk);
            Done += static_cast<ULONG>(Chunk);
        }
    }
};

static NTSTATUS
ImageWrite(void *Context, ULONGLONG Offset, ULONG Length, const void *Buffer)
{
    static_cast<SparseImage *>(Context)->Write(Offset, Length, Buffer);
    return STATUS_SUCCESS;
}

static void *
ImageAlloc(void *Context, ULONG Length)
{
    (void)Context;
    return malloc(Length);
}

static void
ImageFree(void *Context, void *Buffer)
{
    (void)Context;
    free(Buffer);
}

static USHORT ReadU16(const UCHAR *Buf, size_t Off)
{
    USHORT Val;
    memcpy(&Val, Buf + Off, sizeof(Val));
    return Val;
}

static ULONG ReadU32(const UCHAR *Buf, size_t Off)
{
    ULONG Val;
    memcpy(&Val, Buf + Off, sizeof(Val));
    return Val;
}

static ULONGLONG ReadU64(const UCHAR *Buf, size_t Off)
{
    ULONGLONG Val;
    memcpy(&Val, Buf + Off, sizeof(Val));
    return Val;
}

static void CheckUsa(const UCHAR *Rec, ULONG RecSize, const char *Magic)
{
    const ULONG ExpectedCount = RecSize / 512 + 1;
    USHORT UsaOff = ReadU16(Rec, 4);
    USHORT UsaCnt = ReadU16(Rec, 6);
    USHORT Usn;
    ULONG i;

    CHECK(memcmp(Rec, Magic, 4) == 0);
    CHECK(UsaCnt == ExpectedCount);
    if (UsaOff + ExpectedCount * sizeof(USHORT) > RecSize || UsaCnt != ExpectedCount)
        return;

    Usn = ReadU16(Rec, UsaOff);
    CHECK(Usn != 0);
    for (i = 1; i < UsaCnt; i++)
        CHECK(ReadU16(Rec, static_cast<size_t>(i) * 512 - 2) == Usn);
}

static void CheckFormattedGeometry(ULONG BytesPerSector,
                                   ULONG SectorsPerCluster,
                                   ULONGLONG SizeBytes,
                                   ULONG ExpectedMftSize,
                                   UCHAR ExpectedClusPerIndexRec)
{
    SparseImage Image;
    NtfsFormatParameters Params;
    UCHAR Boot[4096];
    std::vector<UCHAR> Rec;
    std::vector<UCHAR> Indx(4096);
    ULONGLONG MftLcn;
    ULONGLONG ClusterSize;
    ULONGLONG MftOffset;
    USHORT AttrOff;
    BOOLEAN FoundIndexRoot = FALSE;
    BOOLEAN FoundIndx = FALSE;

    memset(&Params, 0, sizeof(Params));
    Params.TotalSectors = SizeBytes / BytesPerSector;
    Params.BytesPerSector = BytesPerSector;
    Params.SectorsPerCluster = SectorsPerCluster;
    Params.SectorsPerTrack = 63;
    Params.NumberOfHeads = 255;
    Params.MediaDescriptor = 0xF8;
    Params.QuickFormat = TRUE;
    Params.IoContext = &Image;
    Params.Write = ImageWrite;
    Params.Allocate = ImageAlloc;
    Params.Free = ImageFree;

    CHECK(NtfsVolumeFormat(&Params) == STATUS_SUCCESS);

    Image.Read(0, BytesPerSector, Boot);
    CHECK(ReadU16(Boot, 11) == BytesPerSector);
    CHECK(Boot[13] == SectorsPerCluster);

    ClusterSize = static_cast<ULONGLONG>(BytesPerSector) * SectorsPerCluster;
    MftLcn = ReadU64(Boot, 48);
    MftOffset = MftLcn * ClusterSize;

    Rec.resize(ExpectedMftSize);
    Image.Read(MftOffset, ExpectedMftSize, Rec.data());
    CheckUsa(Rec.data(), ExpectedMftSize, "FILE");

    Image.Read(MftOffset + 5ULL * ExpectedMftSize, ExpectedMftSize, Rec.data());
    CheckUsa(Rec.data(), ExpectedMftSize, "FILE");

    AttrOff = ReadU16(Rec.data(), 20);
    while (AttrOff + 8 <= ExpectedMftSize)
    {
        ULONG Type = ReadU32(Rec.data(), AttrOff);
        ULONG Len = ReadU32(Rec.data(), AttrOff + 4);
        if (Type == 0xFFFFFFFF || Len == 0 || AttrOff + Len > ExpectedMftSize)
            break;
        if (Type == 0x90)
        {
            USHORT ValOff = ReadU16(Rec.data(), AttrOff + 20);
            if (AttrOff + ValOff + 13 <= ExpectedMftSize)
            {
                FoundIndexRoot = TRUE;
                CHECK(ReadU32(Rec.data(), AttrOff + ValOff + 8) == 4096);
                CHECK(Rec[AttrOff + ValOff + 12] == ExpectedClusPerIndexRec);
            }
        }
        AttrOff = static_cast<USHORT>(AttrOff + Len);
    }
    CHECK(FoundIndexRoot);

    for (const auto &Entry : Image.Pages)
    {
        if (Entry.second.size() >= 4096 && memcmp(Entry.second.data(), "INDX", 4) == 0)
        {
            FoundIndx = TRUE;
            memcpy(Indx.data(), Entry.second.data(), 4096);
            CheckUsa(Indx.data(), 4096, "INDX");
            break;
        }
    }
    CHECK(FoundIndx);
}

static void CheckUnsupportedSectorSize(void)
{
    SparseImage Image;
    NtfsFormatParameters Params;

    memset(&Params, 0, sizeof(Params));
    Params.TotalSectors = (128ULL * 1024 * 1024) / 2048;
    Params.BytesPerSector = 2048;
    Params.SectorsPerCluster = 2;
    Params.SectorsPerTrack = 63;
    Params.NumberOfHeads = 255;
    Params.MediaDescriptor = 0xF8;
    Params.QuickFormat = TRUE;
    Params.IoContext = &Image;
    Params.Write = ImageWrite;
    Params.Allocate = ImageAlloc;
    Params.Free = ImageFree;

    CHECK(NtfsVolumeFormat(&Params) == static_cast<NTSTATUS>(0xC000000D));
    CHECK(Image.Pages.empty());
}

int main(void)
{
    CheckUnsupportedSectorSize();
    CheckFormattedGeometry(4096, 1, 256ULL * 1024 * 1024, 4096, 1);
    CheckFormattedGeometry(4096, 8, 256ULL * 1024 * 1024, 4096, 8);
    CheckFormattedGeometry(512, 8, 128ULL * 1024 * 1024, 1024, 1);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
