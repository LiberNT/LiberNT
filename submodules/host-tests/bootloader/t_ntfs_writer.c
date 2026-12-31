/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The NTFS writer of the boot loader leaves a sound volume behind, whatever happens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../bootloader/lib/ntfsvol.c"
#include "../../../bootloader/lib/ntfstree.c"
#include "../../../bootloader/lib/ntfsdata.c"
#include "../../../bootloader/lib/ntfssecurity.c"
#include "../../../bootloader/lib/ntfsbl.c"
#include "../../../bootloader/lib/ntfsformat.c"

#include <stdio.h>

#define MODEL_FILES 700

static int Checks, Failures;
static long Allocations, AllocationsLeft = -1;
static long WritesLeft = -1;
static PUCHAR Disk;
static ULONGLONG DiskSize;
static DK_DEVICE Device;

#define ok(Condition, ...) \
    do { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            if (Failures < 40) { printf("%d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } \
        } \
    } while (0)

/* ---- The firmware ---- */

BOOLEAN DkRead(PDK_DEVICE From, ULONGLONG Offset, ULONG Length, PVOID Buffer)
{
    if (Offset > From->Length || Length > From->Length - Offset)
        return FALSE;
    memcpy(Buffer, From->Memory + Offset, Length);
    return TRUE;
}

BOOLEAN DkWrite(PDK_DEVICE To, ULONGLONG Offset, ULONG Length, const VOID* Buffer)
{
    if (Offset > To->Length || Length > To->Length - Offset || WritesLeft == 0)
        return FALSE;
    if (WritesLeft > 0)
        WritesLeft--;
    memcpy(To->Memory + Offset, Buffer, Length);
    return TRUE;
}

BOOLEAN DkFlush(PDK_DEVICE To)
{
    (void)To;
    return WritesLeft != 0;
}

BOOLEAN FwGetTime(PTIME_FIELDS Time)
{
    TIME_FIELDS Now = {2026, 12, 30, 12, 0, 0, 0, 3};

    *Time = Now;
    return TRUE;
}

PVOID FwAllocate(SIZE_T Size)
{
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    Allocations++;
    return malloc(Size ? Size : 1);
}

VOID FwFree(PVOID Memory)
{
    assert(Memory);
    Allocations--;
    free(Memory);
}

PVOID FwAllocatePages(SIZE_T Size)
{
    assert(Size);
    return FwAllocate(Size);
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    (void)Size;
    FwFree(Memory);
}

/* ---- A checker that shares nothing with the writer ---- */

typedef struct { uint64_t Lcn, Count; } RUN;
typedef struct { uint8_t* Data; uint64_t Size, Valid; int Resident; } STREAM;

static uint32_t Records;
static uint8_t* Mft;
static uint8_t* Owned;
static uint32_t* NamesFound;
static uint64_t Clusters;
static int Problems, Quiet, Interrupted;

#define bad(...) do { if (Problems++ < 8 && !Quiet) { printf("  volume: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t Le(const uint8_t* p, int n)
{
    uint64_t v = 0;

    while (n--)
        v = v << 8 | p[n];
    return v;
}

static int Fix(uint8_t* b, uint32_t n, const char* magic)
{
    uint32_t t = Le(b + 4, 2), c = Le(b + 6, 2), i;

    if (memcmp(b, magic, 4) || c != n / 512 + 1 || t + c * 2 > 510)
        return 0;
    for (i = 1; i < c; i++)
    {
        if (memcmp(b + i * 512 - 2, b + t, 2))
            return 0;
        memcpy(b + i * 512 - 2, b + t + i * 2, 2);
    }
    return 1;
}

static uint8_t* Record(uint64_t n)
{
    return Mft + n * 1024;
}

static uint8_t* NextAttr(uint8_t* r, uint8_t* a)
{
    a = a ? a + Le(a + 4, 4) : r + Le(r + 0x14, 2);
    if (a + 4 > r + 1024 || Le(a, 4) == 0xFFFFFFFF)
        return NULL;
    if (a + 24 > r + 1024 || Le(a + 4, 4) < 24 || a + Le(a + 4, 4) > r + 1024)
    {
        bad("record %u: broken attribute at %td", (unsigned)Le(r + 0x2C, 4), a - r);
        return NULL;
    }
    return a;
}

static int NameIs(const uint8_t* p, uint32_t n, const char* s)
{
    uint32_t i;

    for (i = 0; i < n; i++)
    {
        if (!s[i] || Le(p + i * 2, 2) != (uint8_t)s[i])
            return 0;
    }
    return !s[i];
}

/* Appends one attribute record to the stream and claims its clusters */
static int AddPart(uint8_t* a, STREAM* s, uint64_t* vcn, uint32_t owner, int claim)
{
    uint8_t* p;
    uint64_t lcn = 0, count, step, i, first = *vcn, cap;
    int n, w;

    if (!a[8])
    {
        s->Resident = 1;
        s->Size = s->Valid = Le(a + 16, 4);
        s->Data = malloc(s->Size + 1);
        memcpy(s->Data, a + Le(a + 20, 2), s->Size);
        return 1;
    }
    if (Le(a + 16, 8) != *vcn)
    {
        bad("record %u type %x: part starts at %llu, not %llu", owner, (unsigned)Le(a, 4),
            (unsigned long long)Le(a + 16, 8), (unsigned long long)*vcn);
        return 0;
    }
    if (*vcn == 0)
    {
        cap = Le(a + 40, 8);
        s->Size = Le(a + 48, 8);
        s->Valid = Le(a + 56, 8);
        if (s->Valid > s->Size || s->Size > cap || cap % 4096)
            bad("record %u type %x: sizes %llu %llu %llu", owner, (unsigned)Le(a, 4), (unsigned long long)cap,
                (unsigned long long)s->Size, (unsigned long long)s->Valid);
        s->Data = calloc(1, cap + 1);
    }
    for (p = a + Le(a + 32, 2); *p; p += 1 + n + w)
    {
        n = *p & 15;
        w = *p >> 4;
        count = Le(p + 1, n);
        step = Le(p + 1 + n, w);
        if (w && w < 8 && step >> (w * 8 - 1))
            step |= ~0ULL << (w * 8);
        lcn += step;
        for (i = 0; w && i < count; i++)
        {
            if (lcn + i >= Clusters)
            {
                bad("record %u: cluster %llu is outside the volume", owner, (unsigned long long)(lcn + i));
                return 0;
            }
            if (claim && Owned[lcn + i]++)
                bad("record %u type %x: cluster %llu has two owners", owner, (unsigned)Le(a, 4),
                    (unsigned long long)(lcn + i));
            memcpy(s->Data + (*vcn + i) * 4096, Disk + (lcn + i) * 4096, 4096);
        }
        *vcn += count;
    }
    if (Le(a + 24, 8) + 1 != *vcn || (*vcn == first && first))
        bad("record %u type %x: last cluster does not match the runs", owner, (unsigned)Le(a, 4));
    return 1;
}

static int LoadStream(uint32_t n, uint32_t type, const char* name, STREAM* s, int claim)
{
    uint8_t* a = NULL;
    uint8_t* r = Record(n);
    uint8_t* e;
    uint64_t vcn = 0;
    STREAM list = {0};
    uint32_t o;

    memset(s, 0, sizeof(*s));
    while ((a = NextAttr(r, a)) && Le(a, 4) != 0x20)
        ;
    if (!a)
    {
        while ((a = NextAttr(r, a)))
        {
            if (Le(a, 4) == type && NameIs(a + Le(a + 10, 2), a[9], name))
                return AddPart(a, s, &vcn, n, claim);
        }
        return 0;
    }
    AddPart(a, &list, &vcn, n, 0);
    vcn = 0;
    for (o = 0; o < list.Size; o += Le(e + 4, 2))
    {
        uint32_t home;

        e = list.Data + o;
        home = Le(e + 16, 6);
        if (Le(e, 4) != type || !NameIs(e + e[7], e[6], name))
            continue;
        if (home != n && (home >= Records || Le(Record(home) + 0x20, 6) != n ||
                          Le(Record(home) + 0x10, 2) != Le(e + 22, 2)))
        {
            bad("record %u: list points to record %u", n, home);
            continue;
        }
        a = NULL;
        while ((a = NextAttr(Record(home), a)))
        {
            if (Le(a, 4) == type && Le(a + 14, 2) == Le(e + 24, 2) && NameIs(a + Le(a + 10, 2), a[9], name))
                break;
        }
        if (!a || (a[8] && Le(a + 16, 8) != Le(e + 8, 8)) || !AddPart(a, s, &vcn, n, claim))
            bad("record %u: listed attribute %x is not in record %u", n, type, home);
    }
    free(list.Data);
    return s->Data != NULL;
}

static uint32_t Up(uint32_t c)
{
    static WCHAR Table[65536];

    if (!Table['a'])
        NvFillUpCase(Table);
    return Table[c];
}

static int CompareEntry(uint32_t rule, const uint8_t* x, const uint8_t* y)
{
    uint32_t i, n;

    if (rule == 1)
    {
        n = x[0x50] < y[0x50] ? x[0x50] : y[0x50];
        for (i = 0; i < n; i++)
        {
            uint32_t p = Up(Le(x + 0x52 + i * 2, 2)), q = Up(Le(y + 0x52 + i * 2, 2));

            if (p != q)
                return p < q ? -1 : 1;
        }
        return x[0x50] - y[0x50];
    }
    for (i = 0; i < Le(x + 10, 2); i += 4)
    {
        if (Le(x + 16 + i, 4) != Le(y + 16 + i, 4))
            return Le(x + 16 + i, 4) < Le(y + 16 + i, 4) ? -1 : 1;
    }
    return 0;
}

static const uint8_t* Before;
static uint32_t Entries, LeafDepth;

static void CheckName(uint32_t directory, const uint8_t* e)
{
    uint64_t ref = Le(e, 8);
    uint32_t n = ref & 0xFFFFFFFF;
    uint8_t* a = NULL;
    uint8_t* r;
    uint8_t* v;
    STREAM data;

    if (n >= Records || !(Le(Record(n) + 22, 2) & 1) || Le(Record(n) + 16, 2) != ref >> 48)
    {
        bad("directory %u: entry points to dead record %u", directory, n);
        return;
    }
    r = Record(n);
    /* Names may live in extension records, so look through every record of the file */
    for (uint32_t k = 0; k < Records; k++)
    {
        if (k != n && !(Le(Record(k) + 0x20, 6) == n && n && (Le(Record(k) + 22, 2) & 1)))
            continue;
        a = NULL;
        while ((a = NextAttr(Record(k), a)))
        {
            v = a + Le(a + 20, 2);
            if (Le(a, 4) == 0x30 && Le(v, 6) == directory && !memcmp(v + 0x40, e + 0x50, 2 + e[0x50] * 2))
                goto Found;
        }
        if (k == n && Le(r + 0x14, 2) && 0)
            break;
    }
    bad("directory %u: record %u does not have the name of its entry", directory, n);
    return;

Found:
    NamesFound[n]++;
    if (((Le(r + 22, 2) & 2) != 0) != ((Le(e + 0x48, 4) & 0x10000000) != 0))
        bad("directory %u: entry of record %u has the wrong kind", directory, n);
    if (n >= 24 && !(Le(r + 22, 2) & 2) && LoadStream(n, 0x80, "", &data, 0))
    {
        if (Le(e + 0x40, 8) != data.Size && !Interrupted)
            bad("directory %u: entry of record %u says %llu bytes, not %llu", directory, n,
                (unsigned long long)Le(e + 0x40, 8), (unsigned long long)data.Size);
        free(data.Data);
    }
}

static void CheckNode(uint32_t n, uint32_t rule, uint8_t* head, uint32_t room, STREAM* blocks, STREAM* bits,
                      uint8_t* used, uint32_t depth, int root)
{
    uint32_t o = Le(head, 4), end = Le(head + 4, 4), real = 0;
    uint8_t* e;

    if (end > room || o < 16)
    {
        bad("index of %u: node is %u of %u bytes", n, end, room);
        return;
    }
    for (;; o += Le(e + 8, 2))
    {
        e = head + o;
        if (o + 16 > end || Le(e + 8, 2) < 16 || o + Le(e + 8, 2) > end)
        {
            bad("index of %u: broken entry", n);
            return;
        }
        if (Le(e + 12, 2) & 1)
        {
            uint64_t vcn = Le(e + Le(e + 8, 2) - 8, 8);
            uint8_t* b = blocks->Data + vcn * 4096;

            if (depth > 20 || vcn >= blocks->Size / 4096 || !(bits->Data[vcn / 8] >> (vcn % 8) & 1) || used[vcn]++)
                bad("index of %u: block %llu is out of range, free or used twice", n, (unsigned long long)vcn);
            else if (!Fix(b, 4096, "INDX") || Le(b + 16, 8) != vcn)
                bad("index of %u: block %llu is damaged", n, (unsigned long long)vcn);
            else
                CheckNode(n, rule, b + 24, 4096 - 24, blocks, bits, used, depth + 1, 0);
        }
        else if (LeafDepth == 0)
            LeafDepth = depth + 1;
        else if (LeafDepth != depth + 1)
            bad("index of %u: leaves at depth %u and %u", n, LeafDepth - 1, depth);
        if (Le(e + 12, 2) & 2)
            break;
        real++;
        Entries++;
        if (Before && CompareEntry(rule, Before, e) >= 0)
            bad("index of %u: entries out of order", n);
        Before = e;
        if (rule == 1)
            CheckName(n, e);
    }
    if (o + Le(e + 8, 2) != end)
        bad("index of %u: bytes after the last entry", n);
    if (!real && !root && !(Le(e + 12, 2) & 1))
        bad("index of %u: empty leaf", n);
}

static uint32_t CheckIndex(uint32_t n, const char* name)
{
    STREAM root, blocks = {0}, bits = {0};
    uint8_t* used;
    uint32_t i;

    if (!LoadStream(n, 0x90, name, &root, 0) || !root.Resident)
    {
        bad("record %u has no index %s", n, name);
        return 0;
    }
    LoadStream(n, 0xA0, name, &blocks, 0);
    LoadStream(n, 0xB0, name, &bits, 0);
    if (!blocks.Data != !bits.Data || (bits.Data && bits.Size * 8 < blocks.Size / 4096))
        bad("record %u: index blocks and their bitmap do not match", n);
    used = calloc(1, blocks.Size / 4096 + 1);
    Before = NULL;
    Entries = 0;
    LeafDepth = 0;
    CheckNode(n, Le(root.Data + 4, 4), root.Data + 16, root.Size - 16, &blocks, &bits, used, 0, 1);
    for (i = 0; i < blocks.Size / 4096; i++)
    {
        if ((bits.Data[i / 8] >> (i % 8) & 1) != used[i])
            bad("record %u: index block %u is marked but not used", n, i);
    }
    Before = NULL;
    free(used);
    free(root.Data);
    free(blocks.Data);
    free(bits.Data);
    return Entries;
}

/* Lost clusters, lost records and an old size in a folder are the only traces an interrupted write may leave */
static int CheckVolume(int allowlost)
{
    uint8_t* r = calloc(1, 1024);
    uint8_t* a = NULL;
    STREAM mft = {0}, bitmap, bits, sds;
    uint64_t vcn = 0, i;
    uint32_t n, reparse = 0;

    Problems = 0;
    Interrupted = allowlost;
    Clusters = Le(Disk + 0x28, 8) / 8;
    memcpy(r, Disk + Le(Disk + 0x30, 8) * 4096, 1024);
    Owned = calloc(1, Clusters);
    if (memcmp(Disk, Disk + DiskSize - 512, 512))
        bad("the boot sector and its copy differ");
    if (!Fix(r, 1024, "FILE"))
    {
        bad("no MFT");
        goto Done;
    }
    while ((a = NextAttr(r, a)) && Le(a, 4) != 0x80)
        ;
    AddPart(a, &mft, &vcn, 0, 0);
    Mft = mft.Data;
    Records = vcn * 4;
    if (memcmp(Mft, Disk + Le(Disk + 0x38, 8) * 4096, 4096))
        bad("the MFT mirror differs");
    for (n = 0; n < Records; n++)
    {
        if (!Fix(Record(n), 1024, "FILE"))
            bad("record %u is damaged", n);
        if (Le(Record(n) + 0x2C, 4) != n)
            bad("record %u says it is %u", n, (unsigned)Le(Record(n) + 0x2C, 4));
    }
    /* Later parts of the MFT are described in its extension records */
    {
        STREAM whole;

        if (LoadStream(0, 0x80, "", &whole, 0))
        {
            for (n = Records; n < whole.Size / 1024; n++)
            {
                if (!Fix(whole.Data + n * 1024, 1024, "FILE"))
                    bad("record %u is damaged", n);
            }
            memcpy(whole.Data, Mft, Records * 1024ull);
            Records = whole.Size / 1024;
            free(mft.Data);
            Mft = whole.Data;
        }
    }
    NamesFound = calloc(4, Records);
    LoadStream(0, 0xB0, "", &bits, 0);
    LoadStream(6, 0x80, "", &bitmap, 0);
    if (bitmap.Size * 8 < Clusters || bits.Size * 8 < Records)
    {
        bad("the bitmaps are too short");
        goto Broken;
    }

    for (n = 0; n < Records; n++)
    {
        uint8_t* q = Record(n);
        int inuse = Le(q + 22, 2) & 1, marked = bits.Data[n / 8] >> (n % 8) & 1;
        uint32_t last = 0, instances[64] = {0}, count = 0, k;

        if (inuse && !marked)
            bad("record %u is in use and not marked", n);
        if (!inuse && marked && !allowlost)
            bad("record %u is marked and not in use", n);
        if (!inuse)
            continue;
        a = NULL;
        while ((a = NextAttr(q, a)))
        {
            if (Le(a, 4) < last)
                bad("record %u: attributes out of order", n);
            last = Le(a, 4);
            for (k = 0; k < count; k++)
            {
                if (instances[k] == Le(a + 14, 2))
                    bad("record %u: attribute number used twice", n);
            }
            if (count < 64)
                instances[count++] = Le(a + 14, 2);
            if (Le(a + 14, 2) >= Le(q + 0x28, 2))
                bad("record %u: next attribute number too low", n);
            if (a[8])
            {
                STREAM part = {0};
                uint64_t from = Le(a + 16, 8);
                uint32_t owner = Le(q + 0x20, 6) ? Le(q + 0x20, 6) : n;

                part.Data = calloc(1, (Le(a + 24, 8) + 2) * 4096);
                if (from == 0)
                {
                    free(part.Data);
                    part.Data = NULL;
                }
                AddPart(a, &part, &from, owner, 1);
                free(part.Data);
                if (Le(q + 0x20, 6) && !(Le(Record(owner) + 22, 2) & 1) && !allowlost)
                    bad("record %u belongs to dead record %u", n, owner);
            }
            if (Le(a, 4) == 0xC0)
                reparse++;
        }
    }
    for (i = 0; i < Clusters; i++)
    {
        int marked = bitmap.Data[i / 8] >> (i % 8) & 1;

        if (Owned[i] && !marked)
            bad("cluster %llu is in use and not marked", (unsigned long long)i);
        if (!Owned[i] && marked && !allowlost)
            bad("cluster %llu is marked and not in use", (unsigned long long)i);
    }
    for (n = 0; n < Records; n++)
    {
        if ((Le(Record(n) + 22, 2) & 3) == 3 && !Le(Record(n) + 0x20, 6))
            CheckIndex(n, "$I30");
    }
    for (n = 0; n < Records; n++)
    {
        if ((Le(Record(n) + 22, 2) & 1) && !Le(Record(n) + 0x20, 6) && !allowlost &&
            NamesFound[n] != Le(Record(n) + 18, 2))
        {
            bad("record %u has %u links and %u entries", n, (unsigned)Le(Record(n) + 18, 2), NamesFound[n]);
        }
    }
    n = CheckIndex(9, "$SII");
    if (n != CheckIndex(9, "$SDH"))
        bad("the two security indexes differ");
    if (CheckIndex(26, "$R") != reparse && !allowlost)
        bad("the reparse index does not match the %u reparse points", reparse);
    LoadStream(9, 0x80, "$SDS", &sds, 0);
    for (i = 0; i < sds.Size; i++)
    {
        if (!(i & 0x40000) && i + 0x40000 < sds.Size && sds.Data[i] != sds.Data[i + 0x40000])
        {
            bad("the copy of the security descriptors differs");
            break;
        }
    }
    free(sds.Data);
Broken:
    free(bits.Data);
    free(bitmap.Data);
    free(NamesFound);
    free(Mft);
Done:
    free(Owned);
    free(r);
    return Problems;
}

/* ---- Cases ---- */

static uint32_t Seed;

static uint32_t Random(uint32_t Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Limit;
}

static void NewDisk(ULONGLONG Size)
{
    static const WCHAR Label[] = {'T', 'E', 'S', 'T', 0};
    NTSTATUS Status;

    free(Disk);
    Disk = malloc(Size);
    memset(Disk, 0xCC, Size);
    DiskSize = Size;
    Device.Memory = Disk;
    Device.Length = Size;
    Device.BlockSize = 512;
    Status = NtfsBlFormatMemory(Disk, Size, 2048, Label);
    ok(Status == STATUS_SUCCESS, "format gives %x", Status);
    Status = NtfsBlMount(&Device);
    ok(Status == STATUS_SUCCESS, "mount gives %x", Status);
}

static void CloseDisk(const char* Name)
{
    ok(NT_SUCCESS(NtfsBlUnmount()), "%s: unmount", Name);
    ok(CheckVolume(0) == 0, "%s: the volume has %d problems", Name, Problems);
    ok(Allocations == 0, "%s: %ld blocks leaked", Name, Allocations);
    if (getenv("NTFS_SAVE"))
    {
        char Path[600];
        FILE* f;

        snprintf(Path, sizeof(Path), "%s/%s.img", getenv("NTFS_SAVE"), Name);
        f = fopen(Path, "wb");
        fwrite(Disk, 1, DiskSize, f);
        fclose(f);
    }
}

static void Fill(uint8_t* Buffer, uint32_t Size, uint32_t Key)
{
    uint32_t i;

    for (i = 0; i < Size; i++)
        Buffer[i] = (uint8_t)((i * 31 + (i >> 9) * 7) ^ Key);
}

static int Holds(const char* Path, uint32_t Size, uint32_t Key)
{
    uint8_t* Want = malloc(Size + 1);
    uint8_t* Have = malloc(Size + 1);
    ULONGLONG Length = ~0ULL;
    ULONG Read = 0;
    PVOID File;
    int Same;

    Fill(Want, Size, Key);
    Same = NT_SUCCESS(NtfsBlOpenFile(Path, &File, &Length, NULL));
    if (Same)
    {
        Same = Length == Size && NT_SUCCESS(NtfsBlReadFileAt(File, 0, Have, Size + 1, &Read)) && Read == Size &&
               !memcmp(Want, Have, Size);
        NtfsBlCloseFile(File);
    }
    free(Want);
    free(Have);
    return Same;
}

static NTSTATUS Put(const char* Path, uint32_t Size, uint32_t Key)
{
    uint8_t* Data = malloc(Size + 1);
    NTSTATUS Status;

    Fill(Data, Size, Key);
    Status = NtfsBlWriteFile(Path, Data, Size);
    free(Data);
    return Status;
}

static void CheckSpace(const char* Path, ULONG Space)
{
    PNV_FILE File;
    PNV_ATTR Name = NULL;

    if (NT_SUCCESS(NvLookup(NvMounted, Path, &File)))
        Name = NvFindAttr(File, NV_TYPE_NAME, NULL);
    ok(Name && Name->Value[NV_NAME_SPACE] == Space, "%s has the wrong kind of name", Path);
    NvCloseFile(File);
}

/* The hash of the first descriptor as Windows writes it on every volume it formats */
static void CheckSecurity(void)
{
    static const UCHAR First[4] = {0, 1, 0, 0};
    PNV_FILE File;
    PNV_TREE Tree = NULL;
    PUCHAR Entry = NULL;

    if (NT_SUCCESS(NvOpenFile(NvMounted, NV_RECORD_SECURE, &File)) && NT_SUCCESS(NvTreeOpen(File, "$SII", &Tree)))
        Entry = NvTreeFind(Tree, First, 4, TRUE);
    ok(Entry && NvGet(Entry + NvGet(Entry, 2), 4) == 0x32FEC6CB, "hash of a security descriptor");
    NvTreeClose(Tree);
    NvCloseFile(File);
}

static void Basics(void)
{
    static const uint32_t Sizes[] = {0, 1, 511, 512, 513, 700, 1024, 4095, 4096, 4097, 65536, 3000001};
    ULONGLONG Free, After, Size;
    ULONG Cluster, i, Read;
    BOOLEAN Directory;
    char Path[64];
    PVOID File;
    NTSTATUS Status;

    NewDisk(32 << 20);
    ok(NT_SUCCESS(NtfsBlQuerySpace(&Free, &Cluster)) && Cluster == 4096 && Free > 20 << 20, "space %llu",
       (unsigned long long)Free);
    for (i = 0; i < sizeof(Sizes) / sizeof(Sizes[0]); i++)
    {
        snprintf(Path, sizeof(Path), "Windows/System32/size %u.bin", Sizes[i]);
        Status = Put(Path, Sizes[i], i);
        ok(Status == STATUS_SUCCESS, "%s: %x", Path, Status);
        ok(Holds(Path, Sizes[i], i), "%s has other contents", Path);
    }
    Status = Put("windows\\SYSTEM32\\SIZE 4096.BIN", 100, 99);
    ok(Status == STATUS_SUCCESS && Holds("Windows/System32/size 4096.bin", 100, 99), "other case: %x", Status);

    Status = NtfsBlOpenFile("Windows", &File, &Size, &Directory);
    ok(Status == STATUS_SUCCESS && Directory && Size == 0, "open a folder: %x", Status);
    ok(NtfsBlReadFileAt(File, 0, Path, 4, &Read) == STATUS_FILE_IS_A_DIRECTORY, "read a folder");
    NtfsBlCloseFile(File);
    ok(NtfsBlOpenFile("Windows/none", &File, NULL, NULL) == STATUS_NOT_FOUND, "missing file");
    ok(NtfsBlOpenFile("none/none", &File, NULL, NULL) == STATUS_NOT_FOUND, "missing folder");
    ok(NtfsBlWriteFile("Windows", "x", 1) == STATUS_FILE_IS_A_DIRECTORY, "write a folder");
    ok(NtfsBlCreateDirectory("Windows") == STATUS_SUCCESS, "make a folder again");
    ok(NtfsBlCreateDirectory("Windows/System32/size 1.bin") == STATUS_NOT_A_DIRECTORY, "folder over a file");
    ok(NtfsBlWriteFile("Windows/System32/size 1.bin/x", "x", 1) == STATUS_NOT_A_DIRECTORY, "file in a file");
    ok(NtfsBlDeleteFile("Windows", TRUE) == STATUS_DIRECTORY_NOT_EMPTY, "delete a full folder");
    ok(NtfsBlDeleteFile("Windows", FALSE) == STATUS_FILE_IS_A_DIRECTORY, "delete a folder as a file");
    ok(NtfsBlDeleteFile("Windows/System32/size 1.bin", TRUE) == STATUS_NOT_A_DIRECTORY, "delete a file as a folder");
    ok(NtfsBlDeleteFile("$MFT", FALSE) == STATUS_ACCESS_DENIED, "delete the MFT");
    ok(NtfsBlWriteFile("$Bitmap", "x", 1) == STATUS_ACCESS_DENIED, "write the bitmap");
    ok(NtfsBlWriteFile("a//b", "x", 1) == STATUS_OBJECT_NAME_INVALID, "empty name");
    ok(NtfsBlWriteFile("a\xC3", "x", 1) == STATUS_OBJECT_NAME_INVALID, "broken UTF-8");
    ok(NtfsBlWriteFile("a:b", "x", 1) == STATUS_OBJECT_NAME_INVALID, "stream name");
    ok(NtfsBlWriteFile("", "x", 1) == STATUS_OBJECT_NAME_INVALID, "no name");
    ok(Put("\xC3\xA9t\xC3\xA9 \xF0\x9F\x98\x80.txt", 5000, 5) == STATUS_SUCCESS, "UTF-8 name");
    ok(Holds("\xC3\x89T\xC3\x89 \xF0\x9F\x98\x80.TXT", 5000, 5), "UTF-8 name in another case");

    /* A name without an 8.3 companion belongs in the POSIX space; chkdsk objects to every other */
    CheckSpace("Windows/System32/size 1.bin", NV_SPACE_POSIX);
    CheckSpace("Windows", NV_SPACE_POSIX);
    CheckSpace("$MFT", NV_SPACE_BOTH);
    CheckSecurity();

    ok(NtfsBlSetDirty(TRUE) == STATUS_SUCCESS, "dirty");
    ok(NtfsBlMount(&Device) == STATUS_SUCCESS, "mount a dirty volume");
    ok(NtfsBlSetDirty(FALSE) == STATUS_SUCCESS, "clean");
    for (i = 0; i < sizeof(Sizes) / sizeof(Sizes[0]); i++)
    {
        snprintf(Path, sizeof(Path), "Windows/System32/size %u.bin", Sizes[i]);
        ok(Sizes[i] == 4096 || Holds(Path, Sizes[i], i), "%s after a mount", Path);
        ok(NtfsBlDeleteFile(Path, FALSE) == STATUS_SUCCESS, "delete %s", Path);
    }
    ok(NtfsBlDeleteFile("\xC3\xA9t\xC3\xA9 \xF0\x9F\x98\x80.txt", FALSE) == STATUS_SUCCESS, "delete");
    ok(NtfsBlDeleteFile("Windows/System32", TRUE) == STATUS_SUCCESS, "delete System32");
    ok(NtfsBlDeleteFile("Windows", TRUE) == STATUS_SUCCESS, "delete Windows");
    ok(NT_SUCCESS(NtfsBlQuerySpace(&After, &Cluster)) && After == Free, "%llu bytes are gone",
       (unsigned long long)(Free - After));
    CloseDisk("basics");
}

static void ManyNames(void)
{
    char Path[300];
    uint32_t i, n = 6000, Missing = 0, Wrong = 0;
    ULONGLONG Free, After;
    ULONG Cluster;

    NewDisk(64 << 20);
    NtfsBlCreateDirectory("d");
    NtfsBlQuerySpace(&Free, &Cluster);
    for (i = 0; i < n; i++)
    {
        uint32_t k = (i * 2654435761u) >> 8;

        snprintf(Path, sizeof(Path), "d/%08x%.*s.x", k, (int)(k % 90),
                 "a long name takes more of an index block than a short one, so nodes differ in how many they hold");
        Wrong += Put(Path, i % 700, i) != STATUS_SUCCESS;
    }
    ok(Wrong == 0, "%u files were not written", Wrong);
    for (i = 0; i < n; i++)
    {
        uint32_t k = (i * 2654435761u) >> 8;

        snprintf(Path, sizeof(Path), "d/%08x%.*s.x", k, (int)(k % 90),
                 "a long name takes more of an index block than a short one, so nodes differ in how many they hold");
        Missing += !Holds(Path, i % 700, i);
    }
    ok(Missing == 0, "%u files are missing", Missing);
    CloseDisk("names");
    ok(NT_SUCCESS(NtfsBlMount(&Device)), "mount");
    for (i = 0; i < n; i++)
    {
        uint32_t k = (((i * 7919) % n) * 2654435761u) >> 8;

        snprintf(Path, sizeof(Path), "d/%08x%.*s.x", k, (int)(k % 90),
                 "a long name takes more of an index block than a short one, so nodes differ in how many they hold");
        Wrong += NtfsBlDeleteFile(Path, FALSE) != STATUS_SUCCESS;
        if (i == n / 2)
        {
            NtfsBlUnmount();
            ok(CheckVolume(0) == 0, "half deleted: %d problems", Problems);
            NtfsBlMount(&Device);
        }
    }
    ok(Wrong == 0, "%u files were not deleted", Wrong);
    ok(NtfsBlDeleteFile("d", TRUE) == STATUS_SUCCESS, "the folder is not empty");
    NtfsBlQuerySpace(&After, &Cluster);
    ok(After <= Free, "more space than before");
    CloseDisk("unnamed");
}

/* Every second cluster is taken, so files, folders and the MFT itself need long run lists */
static void Fragments(void)
{
    ULONGLONG Free;
    ULONG Cluster, i, Wrong = 0;
    char Path[64];

    NewDisk(48 << 20);
    for (i = 0; i < 4800; i++)
    {
        snprintf(Path, sizeof(Path), "f/%u/%u", i % 50, i);
        Wrong += Put(Path, 4096, i) != STATUS_SUCCESS;
    }
    NtfsBlQuerySpace(&Free, &Cluster);
    Wrong += Put("rest", (uint32_t)(Free - (1 << 20)), 7) != STATUS_SUCCESS;
    for (i = 0; i < 4800; i += 2)
    {
        snprintf(Path, sizeof(Path), "f/%u/%u", i % 50, i);
        Wrong += NtfsBlDeleteFile(Path, FALSE) != STATUS_SUCCESS;
    }
    ok(Wrong == 0, "%u operations failed", Wrong);
    ok(Put("pieces", 9000000, 3) == STATUS_SUCCESS, "a file in pieces");
    ok(Holds("pieces", 9000000, 3), "the pieces are wrong");
    NtfsBlUnmount();
    ok(CheckVolume(0) == 0, "pieces: %d problems", Problems);
    NtfsBlMount(&Device);
    ok(Holds("pieces", 9000000, 3), "the pieces are wrong after a mount");
    ok(Put("pieces", 8000000, 4) == STATUS_SUCCESS && Holds("pieces", 8000000, 4), "new contents in pieces");
    ok(Put("pieces", 10, 5) == STATUS_SUCCESS && Holds("pieces", 10, 5), "back to one record");
    CloseDisk("fragments");
}

static void Full(void)
{
    ULONGLONG Free, After;
    ULONG Cluster, i;
    char Path[64];
    NTSTATUS Status = STATUS_SUCCESS;

    NewDisk(16 << 20);
    ok(Put("keep", 300000, 1) == STATUS_SUCCESS, "keep");
    NtfsBlQuerySpace(&Free, &Cluster);
    ok(Put("big", (uint32_t)Free + 4096, 2) == STATUS_DISK_FULL, "larger than the volume");
    ok(Put("keep", (uint32_t)Free + 900000, 2) == STATUS_DISK_FULL, "larger than the volume, over a file");
    ok(Put("keep", 300000, 1) == STATUS_SUCCESS, "keep again");
    for (i = 0; NT_SUCCESS(Status) && i < 100000; i++)
    {
        snprintf(Path, sizeof(Path), "folder %u/file %u", i / 40, i);
        Status = Put(Path, 100 + i % 5000, i);
    }
    ok(Status == STATUS_DISK_FULL, "filling ends with %x after %u", Status, i);
    ok(Holds("keep", 300000, 1), "the other file changed");
    NtfsBlQuerySpace(&After, &Cluster);
    ok(After < 1 << 20, "%llu bytes left", (unsigned long long)After);
    CloseDisk("full");
}

static void Workload(uint32_t First, uint32_t Steps)
{
    static struct { char Path[128]; uint32_t Size, Key; int There; } Model[MODEL_FILES];
    uint32_t i, k, Bad = 0, Step;

    Seed = First;
    NewDisk(24 << 20);
    for (i = 0; i < MODEL_FILES; i++)
    {
        Model[i].There = 0;
        snprintf(Model[i].Path, sizeof(Model[i].Path), "%s%c/%0*u%s", i % 3 ? "" : "deep/", 'a' + (int)(i % 5),
                 1 + (int)(i * 7 % 60), i, i % 2 ? ".Dll" : " and more");
    }
    for (Step = 0; Step < Steps; Step++)
    {
        k = Random(MODEL_FILES);
        if (Random(100) < 60)
        {
            uint32_t Size = Random(4) ? Random(1500) : Random(60000), Key = Random(256);

            Bad += Put(Model[k].Path, Size, Key) != STATUS_SUCCESS;
            Model[k].Size = Size;
            Model[k].Key = Key;
            Model[k].There = 1;
        }
        else
        {
            Bad += NtfsBlDeleteFile(Model[k].Path, FALSE) != (Model[k].There ? STATUS_SUCCESS : STATUS_NOT_FOUND);
            Model[k].There = 0;
        }
        if (Step % 997 == 0)
            NtfsBlMount(&Device);
    }
    ok(Bad == 0, "seed %u: %u steps went wrong", First, Bad);
    for (i = 0; i < MODEL_FILES; i++)
    {
        PVOID File;

        if (Model[i].There)
            Bad += !Holds(Model[i].Path, Model[i].Size, Model[i].Key);
        else if (NT_SUCCESS(NtfsBlOpenFile(Model[i].Path, &File, NULL, NULL)))
            Bad++;
    }
    ok(Bad == 0, "seed %u: %u files are wrong", First, Bad);
    CloseDisk("workload");
}

static void Streaming(void)
{
    uint8_t* Data = malloc(5000000);
    uint8_t* Back = malloc(5000000);
    ULONG Read, i;
    PVOID File;

    NewDisk(32 << 20);
    Fill(Data, 5000000, 9);
    ok(NtfsBlWriteFile("image", NULL, 0) == STATUS_SUCCESS && NT_SUCCESS(NtfsBlOpenFile("image", &File, NULL, NULL)),
       "an empty file");
    for (i = 0; i < 5; i++)
        ok(NtfsBlWriteFileAt(File, i * 1000000, Data + i * 1000000, 1000000) == STATUS_SUCCESS, "chunk %u", i);
    ok(NtfsBlWriteFileAt(File, 6000000, "end", 3) == STATUS_SUCCESS, "past the end");
    ok(NtfsBlReadFileAt(File, 0, Back, 5000000, &Read) == STATUS_SUCCESS && !memcmp(Data, Back, 5000000), "contents");
    ok(NtfsBlReadFileAt(File, 5000000, Back, 2000000, &Read) == STATUS_SUCCESS && Read == 1000003 && !Back[0] &&
       !Back[999999] && !memcmp(Back + 1000000, "end", 3), "the gap is not empty");
    ok(NtfsBlReadFileAt(File, 7000000, Back, 1, &Read) == STATUS_SUCCESS && Read == 0, "after the end");
    NtfsBlCloseFile(File);
    CloseDisk("streaming");
    free(Data);
    free(Back);
}

static PNV_FILE Look(const char* Path)
{
    PNV_FILE File;

    ok(NT_SUCCESS(NvLookup(NvMounted, Path, &File)), "%s is not there", Path);
    return File;
}

static uint64_t FreeNow(void)
{
    ULONGLONG Free = 0;
    ULONG Cluster;

    NtfsBlQuerySpace(&Free, &Cluster);
    return Free;
}

/* Gives a file one more name, the way another system leaves hard links and 8.3 names behind */
static void AddName(const char* Path, const char* Folder, const char* Name, ULONG Space)
{
    PNV_FILE File = Look(Path), Parent = Look(Folder);
    NV_PATH Key;
    PNV_ATTR Attr;
    PNV_TREE Tree;
    ULONG Length;

    Key.Cursor = Name;
    NvNextName(&Key);
    Length = NV_NAME_FIXED + Key.Chars * 2;
    NvPut(Key.Key, 8, NV_REFERENCE(Parent->Number, Parent->Sequence));
    Key.Key[NV_NAME_SPACE] = (UCHAR)Space;
    NvDescribe(File, Key.Key);
    if (Space == NV_SPACE_SHORT)
        NvFindAttr(File, NV_TYPE_NAME, NULL)->Value[NV_NAME_SPACE] = NV_SPACE_LONG;
    Attr = NvAddAttr(File, NV_TYPE_NAME, NULL, Key.Key, Length);
    Attr->Indexed = TRUE;
    File->Links++;
    ok(NT_SUCCESS(NvStoreFile(File)), "store the name %s", Name);
    ok(NT_SUCCESS(NvTreeOpen(Parent, "$I30", &Tree)), "open %s", Folder);
    if (Space == NV_SPACE_SHORT)
    {
        Attr = NvFindAttr(File, NV_TYPE_NAME, NULL);
        NvTreeFind(Tree, Attr->Value, Attr->ValueLength, TRUE)[0x10 + NV_NAME_SPACE] = NV_SPACE_LONG;
        NvTreeTouch(Tree);
    }
    ok(NT_SUCCESS(NvTreeInsert(Tree, NV_REFERENCE(File->Number, File->Sequence), Key.Key, Length, NULL, 0)) &&
       NT_SUCCESS(NvTreeCommit(Tree)), "insert %s", Name);
    NvTreeClose(Tree);
    NvCloseFile(Parent);
    NvCloseFile(File);
}

static void Links(void)
{
    uint64_t Free;
    PVOID File;

    NewDisk(16 << 20);
    NtfsBlCreateDirectory("a");
    NtfsBlCreateDirectory("b");
    Free = FreeNow();
    ok(Put("a/first name.txt", 9000, 1) == STATUS_SUCCESS, "write");
    AddName("a/first name.txt", "b", "second name.txt", NV_SPACE_LONG);
    AddName("a/first name.txt", "a", "FIRSTN~1.TXT", NV_SPACE_SHORT);
    ok(Holds("a/firstn~1.txt", 9000, 1) && Holds("b/second name.txt", 9000, 1), "the other names");
    ok(Put("b/second name.txt", 12000, 2) == STATUS_SUCCESS && Holds("a/first name.txt", 12000, 2), "write by a link");
    NtfsBlUnmount();
    ok(CheckVolume(0) == 0, "links: %d problems", Problems);
    NtfsBlMount(&Device);
    ok(NtfsBlDeleteFile("a/FIRSTN~1.TXT", FALSE) == STATUS_SUCCESS, "delete by the short name");
    ok(NtfsBlOpenFile("a/first name.txt", &File, NULL, NULL) == STATUS_NOT_FOUND, "the long name is still there");
    ok(Holds("b/second name.txt", 12000, 2), "the last name lost its contents");
    ok(CheckVolume(0) == 0, "one link left: %d problems", Problems);
    ok(NtfsBlDeleteFile("a", TRUE) == STATUS_SUCCESS, "the folder is not empty");
    ok(NtfsBlDeleteFile("b/second name.txt", FALSE) == STATUS_SUCCESS, "delete the last name");
    ok(NtfsBlDeleteFile("b", TRUE) == STATUS_SUCCESS && FreeNow() == Free, "clusters are gone");
    CloseDisk("links");
}

static void Backed(void)
{
    UCHAR Pointer[NV_WOF_WIM_BYTES] = {0};
    UCHAR Plain[9000], Back[9001], Stream[9008];
    PNV_FILE File;
    PNV_ATTR Attr;
    ULONG Read, i;
    uint64_t Free;
    PVOID Handle;
    char Path[32];

    NewDisk(16 << 20);
    NtfsBlCreateDirectory("w");
    Free = FreeNow();
    NvPut(Pointer, 4, NV_WOF_TAG);
    NvPut(Pointer + 4, 2, sizeof(Pointer) - 8);
    NvPut(Pointer + 8, 4, 1);
    NvPut(Pointer + 12, 4, NV_WOF_WIM);
    for (i = 0; i < 300; i++)
    {
        snprintf(Path, sizeof(Path), "w/%u.dll", i);
        ok(NtfsBlCreateWimFile(Path, FILE_ATTRIBUTE_READONLY | 0x4000, i * 5000, i ? Pointer : NULL,
                               i ? sizeof(Pointer) : 0) == STATUS_SUCCESS, "make %s", Path);
    }
    ok(NtfsBlCreateWimFile("w/1.dll", 0, 5, Pointer, sizeof(Pointer)) == STATUS_OBJECT_NAME_COLLISION, "make it again");
    ok(NtfsBlCreateWimFile("none/1.dll", 0, 5, Pointer, sizeof(Pointer)) == STATUS_NOT_FOUND, "no folder");
    File = Look("w/7.dll");
    ok(NvGet(NvFindAttr(File, NV_TYPE_STANDARD, NULL)->Value + NV_STANDARD_FLAGS, 4) == 0x621, "attributes");
    NvCloseFile(File);
    ok(NT_SUCCESS(NtfsBlOpenFile("w/7.dll", &Handle, NULL, NULL)) &&
       !NT_SUCCESS(NtfsBlReadFileAt(Handle, 0, Back, 10, &Read)) &&
       NtfsBlWriteFileAt(Handle, 0, "x", 1) == STATUS_NOT_SUPPORTED, "contents out of nowhere");
    NtfsBlCloseFile(Handle);
    NtfsBlUnmount();
    ok(CheckVolume(0) == 0, "backed: %d problems", Problems);
    NtfsBlMount(&Device);
    ok(Put("w/7.dll", 7777, 7) == STATUS_SUCCESS && Holds("w/7.dll", 7777, 7), "new contents for a backed file");
    File = Look("w/7.dll");
    ok(!NvFindAttr(File, NV_TYPE_REPARSE, NULL) &&
       NvGet(NvFindAttr(File, NV_TYPE_STANDARD, NULL)->Value + NV_STANDARD_FLAGS, 4) == 0x21, "still backed");
    NvCloseFile(File);

    /* The file provider: chunk offsets, then the chunks, which are stored plainly when they do not shrink */
    Fill(Plain, sizeof(Plain), 3);
    NvPut(Stream, 4, 4096);
    NvPut(Stream + 4, 4, 8192);
    memcpy(Stream + 8, Plain, sizeof(Plain));
    ok(NtfsBlCreateWimFile("w/file provider", 0, sizeof(Plain), Pointer, sizeof(Pointer)) == STATUS_SUCCESS, "make");
    File = Look("w/file provider");
    Attr = NvFindAttr(File, NV_TYPE_REPARSE, NULL);
    NvPut(Attr->Value + 12, 4, NV_WOF_FILE);
    NvPut(Attr->Value + 16, 4, 1);
    NvPut(Attr->Value + 20, 4, 0);
    Attr = NvAddAttr(File, NV_TYPE_DATA, NV_WOF_STREAM, NULL, 0);
    ok(NT_SUCCESS(NvWriteAttr(File, Attr, 0, Stream, sizeof(Stream))) && NT_SUCCESS(NvStoreFile(File)), "stream");
    NvCloseFile(File);
    ok(Holds("w/file provider", sizeof(Plain), 3), "contents of the file provider");
    NtfsBlUnmount();
    ok(CheckVolume(0) == 0, "file provider: %d problems", Problems);
    NtfsBlMount(&Device);
    ok(Put("w/file provider", 5, 1) == STATUS_SUCCESS && Holds("w/file provider", 5, 1), "over the file provider");
    ok(NtfsBlDeleteFile("w/file provider", FALSE) == STATUS_SUCCESS, "delete");
    for (i = 0; i < 300; i++)
    {
        snprintf(Path, sizeof(Path), "w/%u.dll", i);
        ok(NtfsBlDeleteFile(Path, FALSE) == STATUS_SUCCESS, "delete %s", Path);
    }
    ok(NtfsBlDeleteFile("w", TRUE) == STATUS_SUCCESS, "the folder is not empty");
    /* The file table keeps the 300 records it grew by */
    ok(FreeNow() + 300 * 1024 + 8 * 4096 >= Free, "%llu clusters are gone", (unsigned long long)(Free - FreeNow()) / 4096);
    CloseDisk("backed");
}

/* A compressed file as another system writes it: one packed unit, one plain unit, one empty unit */
static void Compressed(void)
{
    static const UCHAR Packed[] = {0x03, 0xB0, 0x02, 'a', 0xFC, 0x0F, 0x00, 0x00, 0x00, 0x00};
    UCHAR* Plain = malloc(196608);
    UCHAR* Back = malloc(196608);
    PNV_FILE File;
    PNV_ATTR Data;
    NV_RUNS Runs = {0};
    ULONG Read;
    uint64_t Free;
    PVOID Handle;

    NewDisk(16 << 20);
    NtfsBlCreateDirectory("c");
    Free = FreeNow();
    ok(NtfsBlWriteFile("c/f", NULL, 0) == STATUS_SUCCESS, "make");
    memset(Plain, 0, 196608);
    memset(Plain, 'a', 4096);
    Fill(Plain + 65536, 65536, 5);
    File = Look("c/f");
    Data = NvFindAttr(File, NV_TYPE_DATA, NULL);
    NvFree(Data->Value);
    Data->Value = NULL;
    Data->Resident = FALSE;
    Data->Flags = 1;
    Data->Unit = 4;
    Data->DataSize = Data->ValidSize = 196000;
    ok(NT_SUCCESS(NvClaimClusters(NvMounted, 17, 0, &Runs)) && Runs.Count == 1, "claim");
    memcpy(Disk + Runs.Run[0].Lcn * 4096, Packed, sizeof(Packed));
    memcpy(Disk + (Runs.Run[0].Lcn + 1) * 4096, Plain + 65536, 65536);
    NvAppendRun(&Data->Runs, Runs.Run[0].Lcn, 1);
    NvAppendRun(&Data->Runs, NV_HOLE, 15);
    NvAppendRun(&Data->Runs, Runs.Run[0].Lcn + 1, 16);
    NvAppendRun(&Data->Runs, NV_HOLE, 16);
    NvClearRuns(&Runs);
    ok(NT_SUCCESS(NvStoreFile(File)) && NT_SUCCESS(NvSyncNames(File)), "store");
    NvCloseFile(File);
    NtfsBlUnmount();
    ok(CheckVolume(0) == 0, "compressed: %d problems", Problems);
    NtfsBlMount(&Device);
    ok(NT_SUCCESS(NtfsBlOpenFile("c/f", &Handle, NULL, NULL)) &&
       NT_SUCCESS(NtfsBlReadFileAt(Handle, 0, Back, 196608, &Read)) && Read == 196000 && !memcmp(Plain, Back, Read),
       "compressed contents");
    ok(NT_SUCCESS(NtfsBlReadFileAt(Handle, 4000, Back, 70000, &Read)) && !memcmp(Plain + 4000, Back, 70000), "a part");
    ok(NtfsBlWriteFileAt(Handle, 0, "x", 1) == STATUS_NOT_SUPPORTED, "write into a compressed file");
    NtfsBlCloseFile(Handle);
    ok(Put("c/f", 100000, 6) == STATUS_SUCCESS && Holds("c/f", 100000, 6), "new contents");
    ok(NtfsBlDeleteFile("c/f", FALSE) == STATUS_SUCCESS && FreeNow() == Free, "clusters are gone");
    CloseDisk("compressed");
    free(Plain);
    free(Back);
}

static uint8_t* LogArea(void)
{
    uint8_t* r = Disk + Le(Disk + 0x30, 8) * 4096 + 2 * 1024;
    uint8_t* a = r + Le(r + 0x14, 2);

    while (Le(a, 4) != 0x80)
        a += Le(a + 4, 4);
    a += Le(a + 32, 2);
    return Disk + Le(a + 1 + (*a & 15), *a >> 4) * 4096;
}

static void PutRestart(uint8_t* Page, uint64_t Lsn, uint32_t Client, uint32_t Flags)
{
    memset(Page, 0, 4096);
    memcpy(Page, "RSTR", 4);
    NvPut(Page + 0x10, 4, 4096);
    NvPut(Page + 0x14, 4, 4096);
    NvPut(Page + 0x18, 2, 0x30);
    NvPut(Page + 0x30, 8, Lsn);
    NvPut(Page + 0x3C, 2, Client);
    NvPut(Page + 0x3E, 2, Flags);
}

static void Journal(void)
{
    uint8_t* Copy = malloc(16 << 20);
    uint8_t* Log;

    NewDisk(16 << 20);
    ok(Put("a", 100, 1) == STATUS_SUCCESS, "blank log");
    NtfsBlUnmount();
    Log = LogArea();
    ok(Le(Log, 4) == 0xFFFFFFFF, "the log is not where it should be");

    PutRestart(Log, 10, 0, 0);
    PutRestart(Log + 4096, 9, 0xFFFF, 2);
    memcpy(Copy, Disk, 16 << 20);
    NtfsBlMount(&Device);
    ok(Holds("a", 100, 1), "a volume with a pending log can be read");
    ok(Put("b", 100, 1) == STATUS_VOLUME_DIRTY, "write behind a pending log");
    ok(Put("a", 100, 2) == STATUS_VOLUME_DIRTY, "overwrite behind a pending log");
    ok(NtfsBlDeleteFile("a", FALSE) == STATUS_VOLUME_DIRTY, "delete behind a pending log");
    ok(NtfsBlSetDirty(TRUE) == STATUS_VOLUME_DIRTY, "mark behind a pending log");
    NtfsBlUnmount();
    ok(!memcmp(Copy, Disk, 16 << 20), "a refused write changed the volume");

    PutRestart(Log, 10, 0, 2);
    NtfsBlMount(&Device);
    ok(Put("b", 100, 3) == STATUS_SUCCESS && Holds("b", 100, 3), "write after a clean stop");
    ok(Le(Log, 8) == ~0ULL && Le(Log + 4096, 8) == ~0ULL, "the old log is still there");
    memset(Log, 0, 4096);
    NtfsBlMount(&Device);
    ok(Put("c", 100, 3) == STATUS_VOLUME_DIRTY, "a log that makes no sense");
    memset(Log, 0xFF, 4096);
    CloseDisk("journal");
    free(Copy);
}

/* Cuts the power after every single write of an update */
static void PowerCut(void)
{
    uint8_t* Start;
    uint32_t Cut, Torn = 0, Broken = 0, Damaged = 0, Leaks = 0;
    int Finished = 0;

    NewDisk(12 << 20);
    for (Cut = 0; Cut < 150; Cut++)
    {
        char Path[64];

        snprintf(Path, sizeof(Path), "s/some other file %u", Cut);
        Put(Path, Cut * 20, Cut);
    }
    ok(Put("s/target", 20000, 1) == STATUS_SUCCESS, "target");
    NtfsBlUnmount();
    Start = malloc(DiskSize);
    memcpy(Start, Disk, DiskSize);

    for (Cut = 0; !Finished && Cut < 400; Cut++)
    {
        memcpy(Disk, Start, DiskSize);
        NtfsBlMount(&Device);
        WritesLeft = Cut;
        Finished = NT_SUCCESS(Put("s/target", 30000, 2)) && NT_SUCCESS(Put("s/new", 5000, 3)) &&
                   NT_SUCCESS(NtfsBlDeleteFile("s/some other file 70", FALSE));
        NtfsBlUnmount();
        WritesLeft = -1;
        Leaks += Allocations != 0;
        Damaged += CheckVolume(1) != 0;
        NtfsBlMount(&Device);
        Torn += !Holds("s/target", 20000, 1) && !Holds("s/target", 30000, 2);
        Broken += !Holds("s/some other file 60", 1200, 60);
        NtfsBlUnmount();
    }
    ok(Finished && Cut > 10, "%u writes", Cut);
    ok(Torn == 0, "%u cuts leave neither the old nor the new contents", Torn);
    ok(Broken == 0, "%u cuts lose another file", Broken);
    ok(Damaged == 0, "%u cuts leave a damaged volume", Damaged);
    ok(Leaks == 0, "%u cuts leak memory", Leaks);
    memcpy(Disk, Start, DiskSize);
    free(Start);
    CloseDisk("powercut");
}

static void NoMemory(void)
{
    uint8_t* Start;
    uint32_t Cut, Broken = 0, Leaks = 0;
    int Finished = 0;
    char Path[64];

    NewDisk(12 << 20);
    for (Cut = 0; Cut < 60; Cut++)
    {
        snprintf(Path, sizeof(Path), "s/some other file %u", Cut);
        Put(Path, Cut * 20, Cut);
    }
    NtfsBlUnmount();
    Start = malloc(DiskSize);
    memcpy(Start, Disk, DiskSize);
    for (Cut = 0; !Finished && Cut < 3000; Cut++)
    {
        memcpy(Disk, Start, DiskSize);
        AllocationsLeft = Cut;
        Finished = NT_SUCCESS(NtfsBlMount(&Device)) && NT_SUCCESS(Put("s/some other file 30", 30000, 2)) &&
                   NT_SUCCESS(Put("t/new", 100, 3)) && NT_SUCCESS(NtfsBlDeleteFile("s/some other file 7", FALSE));
        NtfsBlUnmount();
        AllocationsLeft = -1;
        Leaks += Allocations != 0;
        Quiet = 1;
        Broken += CheckVolume(1) != 0;
        Quiet = 0;
    }
    ok(Finished && Cut > 20, "%u allocations", Cut);
    ok(Broken == 0, "%u failures leave a damaged volume", Broken);
    ok(Leaks == 0, "%u failures leak memory", Leaks);
    memcpy(Disk, Start, DiskSize);
    free(Start);
    CloseDisk("nomemory");
}

/* A damaged volume may give any error, but the writer has to come back */
static void Damage(void)
{
    uint8_t* Start;
    uint32_t i, k, Leaks = 0;
    char Path[64];

    NewDisk(12 << 20);
    for (i = 0; i < 300; i++)
    {
        snprintf(Path, sizeof(Path), "s/file %u", i);
        Put(Path, i * 30, i);
    }
    NtfsBlUnmount();
    Start = malloc(DiskSize);
    memcpy(Start, Disk, DiskSize);
    Seed = 77;
    for (i = 0; i < 4000; i++)
    {
        uint64_t Area = Random(3) ? Le(Start + 0x30, 8) * 4096 + Random(330) * 1024 : Random(DiskSize / 4096) * 4096ull;

        for (k = 0; k < 1 + Random(4); k++)
            Disk[Area + (Random(2) ? Random(1024) : Random(200))] = (uint8_t)Random(256);
        if (NT_SUCCESS(NtfsBlMount(&Device)))
        {
            uint8_t Buffer[64];
            ULONG Read;

            Put("s/file 12", 9000, 1);
            Put("u/v", 100, 1);
            NtfsBlReadFile("s/file 200", Buffer, sizeof(Buffer), &Read);
            NtfsBlDeleteFile("s/file 100", FALSE);
        }
        NtfsBlUnmount();
        Leaks += Allocations != 0;
        Allocations = 0;
        memcpy(Disk, Start, DiskSize);
    }
    ok(Leaks == 0, "%u damaged volumes leak memory", Leaks);
    free(Start);
    CloseDisk("damage");
}

int main(void)
{
    uint32_t i;

    setvbuf(stdout, NULL, _IONBF, 0);
    Basics();
    Streaming();
    ManyNames();
    Fragments();
    Full();
    Journal();
    Links();
    Backed();
    Compressed();
    for (i = 1; i <= 6; i++)
        Workload(i, 6000);
    PowerCut();
    NoMemory();
    Damage();
    free(Disk);
    printf("ntfs_writer: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
