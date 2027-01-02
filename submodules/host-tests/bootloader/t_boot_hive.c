/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The boot loader reads, repairs and edits registry hives and orders the boot drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include "../../../bootloader/lib/hive.c"
#include "../../../bootloader/winload/drivers.c"

#define IMAGE_BYTES (4096 + 0x40000)

static int Checks, Failures, FailAfter = -1;
static uint8_t* Image;
static uint32_t Next;

#define ok(Condition, ...) do { Checks++; if (!(Condition)) { Failures++; printf("%d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

PVOID FwAllocate(SIZE_T Size) { return FailAfter >= 0 && FailAfter-- == 0 ? NULL : malloc(Size); }
VOID FwFree(PVOID Memory) { ASSERT(Memory != NULL); free(Memory); }
PVOID MmHeapAllocate(SIZE_T Size) { return FwAllocate(Size); }

/* A hive writer that shares no code with the loader: offsets are written out by hand */
static uint8_t* At(uint32_t Cell) { return Image + 4096 + Cell + 4; }
static void P16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void P32(uint8_t* p, uint32_t v) { P16(p, v); P16(p + 2, v >> 16); }
static uint32_t G16(const uint8_t* p) { return p[0] | p[1] << 8; }
static uint32_t G32(const uint8_t* p) { return G16(p) | G16(p + 2) << 16; }

static uint32_t Cell(uint32_t Bytes)
{
    uint32_t Size = (Bytes + 4 + 7) & ~7u, Here = Next;
    P32(Image + 4096 + Here, 0u - Size);
    Next += Size;
    return Here;
}

static uint32_t Key(uint32_t Parent, const char* Name, uint32_t Security)
{
    uint32_t n = (uint32_t)strlen(Name), c = Cell(0x4C + n);
    uint8_t* k = At(c);
    memcpy(k, "nk", 2); P16(k + 2, 0x20); P32(k + 0x10, Parent);
    P32(k + 0x1C, ~0u); P32(k + 0x20, ~0u); P32(k + 0x28, ~0u); P32(k + 0x2C, Security); P32(k + 0x30, ~0u);
    P16(k + 0x48, n); memcpy(k + 0x4C, Name, n);
    return c;
}

static uint32_t Value(const char* Name, uint32_t Type, const void* Data, uint32_t Length)
{
    uint32_t n = (uint32_t)strlen(Name), c = Cell(0x14 + n), d = 0, i;
    uint8_t* v;
    if (Length > 16344)
    {
        uint32_t Count = (Length + 16343) / 16344, List;
        d = Cell(8); memcpy(At(d), "db", 2); P16(At(d) + 2, Count); List = Cell(4 * Count); P32(At(d) + 4, List);
        for (i = 0; i < Count; i++)
        {
            uint32_t Part = Length - i * 16344 < 16344 ? Length - i * 16344 : 16344, s = Cell(Part);
            memcpy(At(s), (const uint8_t*)Data + i * 16344, Part); P32(At(List) + 4 * i, s);
        }
    }
    else if (Length > 4) { d = Cell(Length); memcpy(At(d), Data, Length); }
    v = At(c); memcpy(v, "vk", 2); P16(v + 2, n); P32(v + 4, Length <= 4 ? Length | 0x80000000u : Length);
    if (Length <= 4) memcpy(v + 8, Data, Length); else P32(v + 8, d);
    P32(v + 0xC, Type); P16(v + 0x10, 1); memcpy(v + 0x14, Name, n);
    return c;
}

static void SetValues(uint32_t k, uint32_t Count, const uint32_t* Cells)
{
    uint32_t i, l = Cell(4 * Count);
    for (i = 0; i < Count; i++) P32(At(l) + 4 * i, Cells[i]);
    P32(At(k) + 0x24, Count); P32(At(k) + 0x28, l);
}

static uint32_t Leaf(const char* Kind, uint32_t Count, const uint32_t* Cells)
{
    uint32_t Step = Kind[1] == 'i' ? 4 : 8, i, l = Cell(4 + Step * Count);
    memcpy(At(l), Kind, 2); P16(At(l) + 2, Count);
    for (i = 0; i < Count; i++)
    {
        const uint8_t* k = At(Cells[i]);
        uint32_t Hash = 0, j;
        P32(At(l) + 4 + Step * i, Cells[i]);
        for (j = 0; Kind[1] == 'h' && j < G16(k + 0x48); j++) Hash = Hash * 37 + (uint32_t)toupper(k[0x4C + j]);
        if (Kind[1] == 'h') P32(At(l) + 8 + 8 * i, Hash);
        if (Kind[1] == 'f') memcpy(At(l) + 8 + 8 * i, k + 0x4C, G16(k + 0x48) < 4 ? G16(k + 0x48) : 4);
    }
    return l;
}

static void SetKeys(uint32_t k, const char* Kind, uint32_t Count, const uint32_t* Cells)
{
    uint32_t Leaves[64], n = 0, i;
    P32(At(k) + 0x14, Count);
    if (strcmp(Kind, "ri")) { P32(At(k) + 0x1C, Leaf(Kind, Count, Cells)); return; }
    for (i = 0; i < Count; i += 7) Leaves[n++] = Leaf("lh", Count - i < 7 ? Count - i : 7, Cells + i);
    P32(At(k) + 0x1C, Leaf("ri", n, Leaves));
}

static uint32_t Sum(const uint8_t* b)
{
    uint32_t s = 0, i;
    for (i = 0; i < 508; i += 4) s ^= G32(b + i);
    return s == 0 ? 1 : s == ~0u ? ~1u : s;
}

static void Seal(void) { P32(Image + 0x1FC, Sum(Image)); }

static void Start(void)
{
    memset(Image, 0, IMAGE_BYTES);
    Next = 0x20;
}

static uint32_t Finish(uint32_t Root)
{
    uint32_t Length = (Next + 8 + 4095) & ~4095u;
    memcpy(Image + 4096, "hbin", 4); P32(Image + 4096 + 8, Length);
    P32(Image + 4096 + Next, Length - Next);
    memcpy(Image, "regf", 4); P32(Image + 4, 9); P32(Image + 8, 9); P32(Image + 0x14, 1); P32(Image + 0x18, 5);
    P32(Image + 0x20, 1); P32(Image + 0x24, Root); P32(Image + 0x28, Length); P32(Image + 0x2C, 1);
    Seal();
    return 4096 + Length;
}

static PCWSTR W(const char* Text)
{
    static WCHAR Buffers[8][300];
    static int Turn;
    PWSTR Out = Buffers[Turn++ % 8];
    int i;
    for (i = 0; (Out[i] = (UCHAR)Text[i]) != 0; i++);
    return Out;
}

static struct { uint32_t Root, Many, Plain, Twin, Security, Small, Large, Big, SmallData, LargeData, List, PlainList; } S;
static uint8_t Blob[40000];

static uint32_t Sample(void)
{
    uint32_t c[90], v[5], i;
    char Name[32];

    Start();
    S.Security = Cell(0x14 + 20); memcpy(At(S.Security), "sk", 2);
    P32(At(S.Security) + 4, S.Security); P32(At(S.Security) + 8, S.Security); P32(At(S.Security) + 0x10, 20);
    S.Root = Key(~0u, "Root", S.Security);
    S.Many = Key(S.Root, "Many", S.Security);
    S.Plain = Key(S.Root, "Plain", S.Security);
    S.Twin = Key(S.Plain, "Twin", S.Security);
    P32(At(S.Security) + 0xC, 4 + 90);
    for (i = 0; i < 90; i++) { snprintf(Name, sizeof(Name), "Key %02u", i); c[i] = Key(S.Many, Name, S.Security); }
    SetKeys(S.Many, "ri", 90, c);
    c[0] = S.Many; c[1] = S.Plain; SetKeys(S.Root, "lf", 2, c); S.List = G32(At(S.Root) + 0x1C);
    c[0] = S.Twin; SetKeys(S.Plain, "li", 1, c); S.PlainList = G32(At(S.Plain) + 0x1C);
    for (i = 0; i < sizeof(Blob); i++) Blob[i] = (uint8_t)(i * 7 + (i >> 8));
    v[0] = S.Small = Value("Small", REG_DWORD, Blob, 4);
    v[1] = S.Large = Value("Large", REG_BINARY, Blob, 5000); S.LargeData = G32(At(S.Large) + 8);
    v[2] = S.Big = Value("Big", REG_BINARY, Blob, 40000);
    v[3] = Value("", REG_SZ, "a\0b\0c\0\0", 8);
    v[4] = Value("Empty", REG_SZ, Blob, 0); P32(At(v[4]) + 4, 0); P32(At(v[4]) + 8, ~0u);
    SetValues(S.Twin, 5, v);
    return Finish(S.Root);
}

static void Reading(void)
{
    RG_HIVE Hive;
    RG_VALUE V;
    WCHAR Name[16];
    uint32_t Size = Sample(), i, Missing = 0;
    char Text[32];

    P32(At(S.Many) + 0x18, 3); P32(At(S.Many) + 0x20, 0x1234);
    ok(RgOpen(&Hive, Image, Size), "a sound hive is refused");
    ok(G32(At(S.Many) + 0x18) == 0 && G32(At(S.Many) + 0x20) == ~0u, "volatile keys are still listed");
    ok(RgFindKey(&Hive, S.Root, W("pLAIN")) == S.Plain, "a key is not found by a name in other case");
    ok(RgFindKey(&Hive, S.Plain, W("Twin")) == S.Twin, "a key in a plain leaf");
    ok(RgFindKey(&Hive, S.Root, W("Plai")) == RG_NONE && RgFindKey(&Hive, S.Root, W("Plain2")) == RG_NONE, "part of a name matches");
    ok(RgFindKey(&Hive, RG_NONE, W("Plain")) == RG_NONE, "a key below no key");
    for (i = 0; i < 90; i++)
    {
        snprintf(Text, sizeof(Text), "Key %02u", i);
        Missing += RgFindKey(&Hive, S.Many, W(Text)) == RG_NONE || RgKeyAt(&Hive, S.Many, i) != RgFindKey(&Hive, S.Many, W(Text));
    }
    ok(Missing == 0, "%u of 90 keys behind an index root are missing", Missing);
    ok(RgKeyAt(&Hive, S.Many, 90) == RG_NONE, "a key after the last");
    ok(RgKeyName(&Hive, S.Plain, Name, 16) == 5 && Name[4] == 'n' && Name[5] == 0, "the name of a key");
    ok(RgKeyName(&Hive, S.Plain, Name, 5) == 0 && Name[0] == 0, "a name that does not fit");
    ok(RgFindValue(&Hive, S.Twin, W("small"), &V) && V.Type == REG_DWORD && V.Length == 4 && !memcmp(V.Data, Blob, 4), "a small value");
    ok(RgFindValue(&Hive, S.Twin, W("Large"), &V) && V.Length == 5000 && !memcmp(V.Data, Blob, 5000), "a value in its own cell");
    ok(RgFindValue(&Hive, S.Twin, W(""), &V) && V.Type == REG_SZ && V.Length == 8, "the unnamed value");
    ok(!RgFindValue(&Hive, S.Twin, W("Big"), &V) && !V.Data, "the list of a big value is returned as its data");
    ok(!RgFindValue(&Hive, S.Twin, W("Empty"), &V) && !RgFindValue(&Hive, S.Twin, W("None"), &V), "a value without data");
    ok(!RgFindValue(&Hive, S.Plain, W("Small"), &V) && !RgFindValue(&Hive, RG_NONE, W("Small"), &V), "a value of another key");
}

static int Refused(uint32_t Size)
{
    RG_HIVE Hive;
    uint8_t* Copy = malloc(Size);
    int Result;
    Seal();
    memcpy(Copy, Image, Size);
    Result = !RgOpen(&Hive, Copy, Size) && !Hive.Base;
    free(Copy);
    return Result;
}

static void Refusing(void)
{
    uint32_t Size, i;
    RG_HIVE Hive;

#define BROKEN(Text, Change) do { Size = Sample(); Change; ok(Refused(Size), "accepted: " Text); } while (0)
    Size = Sample(); ok(!Refused(Size), "the sample itself is refused");
    BROKEN("no signature", Image[0] = 'x');
    BROKEN("longer than the file", P32(Image + 0x28, Size));
    BROKEN("a length that is no multiple of a page", P32(Image + 0x28, Size - 4096 - 512));
    BROKEN("a log as the hive", P32(Image + 0x1C, 1));
    BROKEN("a root key outside", P32(Image + 0x24, 0x7FFFFFF8));
    BROKEN("a root key inside a cell", P32(Image + 0x24, S.Root + 8));
    BROKEN("a bin without a signature", Image[4096] = 0);
    BROKEN("a bin at another place", P32(Image + 4096 + 4, 4096));
    BROKEN("a bin of no size", P32(Image + 4096 + 8, 0));
    BROKEN("a cell of no size", P32(Image + 4096 + S.Large, 0));
    BROKEN("a cell that leaves its bin", P32(Image + 4096 + S.Large, 0x80000008u));
    BROKEN("a free cell as a key", P32(Image + 4096 + S.Plain, 0u - G32(Image + 4096 + S.Plain)));
    BROKEN("a key without a signature", At(S.Plain)[0] = 0);
    BROKEN("a name longer than its cell", P16(At(S.Plain) + 0x48, 200));
    BROKEN("a key without a name", P16(At(S.Plain) + 0x48, 0));
    BROKEN("a key with another parent", P32(At(S.Plain) + 0x10, S.Many));
    BROKEN("a key below itself", P32(At(S.PlainList) + 4, S.Plain));
    BROKEN("a key listed twice", P32(At(S.List) + 12, S.Many));
    BROKEN("a list with more keys than its cell holds", P16(At(S.List) + 2, 40); P32(At(S.Root) + 0x14, 40));
    BROKEN("a count that is not the list's", P32(At(S.Many) + 0x14, 89));
    BROKEN("a list of an unknown kind", At(S.List)[1] = 'z');
    BROKEN("a value without a signature", At(S.Small)[0] = 0);
    BROKEN("five bytes in a small value", P32(At(S.Small) + 4, 0x80000005u));
    BROKEN("a value longer than its cell", P32(At(S.Large) + 4, 9000));
    BROKEN("two values with the same data", P32(At(S.Small) + 4, 100); P32(At(S.Small) + 8, S.LargeData));
    BROKEN("a big value with too few parts", P32(At(S.Big) + 4, 60000));
    BROKEN("a big value that uses one part twice", P32(At(G32(At(G32(At(S.Big) + 8)) + 4)) + 4, G32(At(G32(At(G32(At(S.Big) + 8)) + 4)))));
    BROKEN("a big value with a short last part", P32(At(S.Big) + 4, 3 * 16344));
    BROKEN("too many values", P32(At(S.Twin) + 0x24, 0x40000000));
    Size = Sample(); At(S.Security)[0] = 'x';
    ok(!Refused(Size), "damaged security data keeps the system from booting");

    Size = Sample(); Image[0x40] ^= 1;
    ok(!RgOpen(&Hive, Image, Size), "accepted: a wrong checksum");
    Sample();
    for (i = 0, Size = 0; i <= 4096; i += 512) Size += RgOpen(&Hive, Image, i);
    ok(Size == 0, "accepted: a file without a bin");
    Size = Sample(); FailAfter = 0;
    ok(!RgOpen(&Hive, Image, Size), "opened without memory");
    FailAfter = -1;
}

/* The list ends with the last byte of the hive, so one entry more is read from behind it */
static void Edge(void)
{
    uint32_t c[10], Root, List, i, Extra;
    char Name[8];
    for (Extra = 0; Extra <= 1; Extra++)
    {
        Start(); Root = Key(~0u, "r", ~0u);
        for (i = 0; i < 10; i++) { snprintf(Name, sizeof(Name), "%u", i); c[i] = Key(Root, Name, ~0u); }
        P32(Image + 4096 + Next, 4096 - 48 - Next); Next = 4096 - 48;
        List = Leaf("li", 10, c); P16(At(List) + 2, 10 + Extra); P32(At(Root) + 0x14, 10 + Extra); P32(At(Root) + 0x1C, List);
        ASSERT(Next == 4096); Next = 4096 - 8; Finish(Root);
        P32(Image + 4096 + List, 0u - 48); P32(Image + 4096 + 4088, c[8]); P32(Image + 4096 + 4092, c[9]); Seal();
        ok(Refused(8192) == (int)Extra, "a list of %u keys at the end of the hive", 10 + Extra);
    }
}

static void Deep(void)
{
    uint32_t k[600], n, Depth;
    RG_HIVE Hive;
    for (Depth = 512; Depth <= 513; Depth++)
    {
        Start(); k[0] = Key(~0u, "r", ~0u);
        for (n = 1; n < Depth; n++) { k[n] = Key(k[n - 1], "k", ~0u); SetKeys(k[n - 1], "lh", 1, &k[n]); }
        ok(RgOpen(&Hive, Image, Finish(k[0])) == (Depth == 512), "%u levels of keys", Depth);
    }
}

static void Deleting(void)
{
    RG_HIVE Hive;
    uint32_t Size = Sample(), References, Size2;

    ok(RgOpen(&Hive, Image, Size), "open");
    ok(!RgDeleteKey(&Hive, S.Root, S.Plain), "a key that has keys was deleted");
    ok(!RgDeleteKey(&Hive, S.Root, S.Twin), "a key was deleted from another key");
    ok(!RgDeleteKey(&Hive, S.Plain, S.Twin), "a key with a big value was deleted");
    P32(At(S.Big) + 4, 0x80000004u);
    References = G32(At(S.Security) + 0xC); P32(At(S.Security) + 0xC, 1);
    ok(!RgDeleteKey(&Hive, S.Plain, S.Twin), "the last user of a security descriptor was deleted");
    P32(At(S.Security) + 0xC, References); Size2 = G32(At(S.Twin) + 0x28);
    ok(RgDeleteKey(&Hive, S.Plain, S.Twin), "delete the only key");
    ok(G32(At(S.Plain) + 0x14) == 0 && G32(At(S.Plain) + 0x1C) == ~0u, "the parent still lists it");
    ok(G32(At(S.Security) + 0xC) == References - 1, "the security descriptor counts it");
    ok((int32_t)G32(Image + 4096 + S.Twin) > 0 && (int32_t)G32(Image + 4096 + S.LargeData) > 0 &&
       (int32_t)G32(Image + 4096 + S.PlainList) > 0 && (int32_t)G32(Image + 4096 + Size2) > 0, "its cells are still in use");
    ok(RgDeleteKey(&Hive, S.Root, S.Plain) && RgFindKey(&Hive, S.Root, W("Many")) == S.Many, "delete one of two");
    RgSeal(&Hive);
    ok(G32(Image + 4) == 10 && G32(Image + 8) == 10 && G32(Image + 0x1FC) == Sum(Image), "the sealed header");
    ok(RgOpen(&Hive, Image, Size) && RgFindKey(&Hive, S.Root, W("Plain")) == RG_NONE, "the hive after it");
}

static void Marvin(const uint8_t* p, uint32_t n, uint8_t* Out)
{
    uint32_t lo = 0x7A4E55C5, hi = 0x82EF4D88, i;
#define ROT(v, b) ((v) << (b) | (v) >> (32 - (b)))
    for (i = 0; i <= n + 4; i += 4)
    {
        lo += i < n ? G32(p + i) : i == n ? 0x80 : 0;
        hi ^= lo; lo = ROT(lo, 20); lo += hi; hi = ROT(hi, 9); hi ^= lo; lo = ROT(lo, 27); lo += hi; hi = ROT(hi, 19);
    }
    P32(Out, lo); P32(Out + 4, hi);
}

static uint32_t LogStart(uint8_t* Log, uint32_t Sequence)
{
    memcpy(Log, Image, 512); P32(Log + 4, Sequence); P32(Log + 8, Sequence); P32(Log + 0x1C, 6); P32(Log + 0x1FC, Sum(Log));
    return 512;
}

static uint32_t LogEntry(uint8_t* Log, uint32_t Sequence, uint32_t Length, uint32_t Where, const uint8_t* Page)
{
    uint32_t Size = (40 + 8 + 4096 + 511) & ~511u;
    memset(Log, 0, Size); memcpy(Log, "HvLE", 4); P32(Log + 4, Size); P32(Log + 12, Sequence); P32(Log + 16, Length);
    P32(Log + 20, 1); P32(Log + 40, Where); P32(Log + 44, 4096); memcpy(Log + 48, Page, 4096);
    Marvin(Log + 40, Size - 40, Log + 24); Marvin(Log, 32, Log + 32);
    return Size;
}

static void Replaying(void)
{
    uint8_t* Log = calloc(1, 65536), *Bin = calloc(1, 4096), *Page = malloc(4096), *Wanted, *Work, *Copy;
    uint32_t Size = Sample(), Length = Size - 4096, End, Where, Need, One;
    RG_HIVE Hive;
    RG_VALUE V;

    Where = S.Small & ~4095u;
    P32(Image + 4, 10); Seal();
    memcpy(Bin, "hbin", 4); P32(Bin + 4, Length); P32(Bin + 8, 4096); P32(Bin + 32, 4096 - 32);
    memcpy(Page, Image + 4096 + Where, 4096); Page[S.Small - Where + 4 + 8] ^= 0x55;

    End = LogStart(Log, 9);
    End += LogEntry(Log + End, 9, Length, Where, Page); One = End;
    End += LogEntry(Log + End, 10, Length + 4096, Length, Bin);
    ok(RgMeasureLog(Image, Size, Log, End, &Need) && Need == Size + 4096, "the grown size is %u", Need);
    if (Need != Size + 4096)
        return;
    ok(!RgReplayLog(Image, Size, Log, End), "replayed into a buffer that is too small");

    Wanted = calloc(1, Need); memcpy(Wanted, Image, Size); memcpy(Wanted + 4096 + Where, Page, 4096); memcpy(Wanted + Size, Bin, 4096);
    Work = calloc(1, Need); memcpy(Work, Image, Size);
    ok(RgReplayLog(Work, Need, Log, End), "replay");
    ok(!memcmp(Work + 4096, Wanted + 4096, Need - 4096), "the replayed bins");
    ok(G32(Work + 4) == 10 && G32(Work + 8) == 10 && G32(Work + 0x28) == Length + 4096, "the replayed header");
    ok(RgOpen(&Hive, Work, Need) && RgFindValue(&Hive, S.Twin, W("Small"), &V) && V.Data[0] == (Blob[0] ^ 0x55), "the replayed hive");

    memset(Work, 0, Need); memcpy(Work, Image, Size); Work[0x30] ^= 1;
    ok(RgReplayLog(Work, Need, Log, End) && G32(Work + 0x24) == S.Root, "a damaged header is taken from the log");

    Log[One + 100] ^= 1;
    ok(RgMeasureLog(Image, Size, Log, End, &Need) && Need == Size, "an entry with a wrong hash counts");
    Log[One + 100] ^= 1; Log[One + 33] ^= 1;
    ok(RgMeasureLog(Image, Size, Log, End, &Need) && Need == Size, "an entry with a wrong header hash counts");
    LogEntry(Log + One, 11, Length + 4096, Length, Bin);
    ok(RgMeasureLog(Image, Size, Log, End, &Need) && Need == Size, "an entry after a gap counts");
    LogEntry(Log + One, 10, Length, Length, Bin); Copy = malloc(Size); memcpy(Copy, Image, Size);
    ok(RgReplayLog(Copy, Size, Log, End) && G32(Copy + 4) == 9, "a page behind the end of the hive counts");
    free(Copy); End = LogStart(Log, 9); End += LogEntry(Log + End, 9, Length + 4096, Length, Bin);
    End += LogEntry(Log + End, 10, Length, Where, Page);
    ok(RgMeasureLog(Image, Size, Log, End, &Need) && Need == Size + 4096, "a hive that shrinks again needs %u", Need);
    memcpy(Work, Image, Size); ok(RgReplayLog(Work, Need, Log, End) && G32(Work + 0x28) == Length, "the shrunk hive");
    One = LogStart(Log, 8); One += LogEntry(Log + One, 8, Length, 0, Bin); One += LogEntry(Log + One, 9, Length, Where, Page);
    memcpy(Work, Image, Size);
    ok(RgReplayLog(Work, Size, Log, One) && !memcmp(Work + 4096, Wanted + 4096, Size - 4096), "an entry older than the hive is not skipped");
    End = LogStart(Log, 9); End += LogEntry(Log + End, 9, Length, Where, Page); One = End;
    ok(!RgMeasureLog(Image, Size, Log, 512, &Need), "a log without entries counts");
    P32(Image + 8, 12); P32(Image + 4, 12); Seal();
    ok(!RgMeasureLog(Image, Size, Log, One, &Need), "entries older than the hive count");
    Log[8] ^= 1;
    ok(!RgMeasureLog(Image, Size, Log, End, &Need), "a log with a damaged header counts");
    free(Log); free(Bin); free(Page); free(Wanted); free(Work);
}

static uint32_t Random(uint32_t* State) { *State = *State * 1103515245u + 12345; return *State >> 8; }

static uint32_t Visit(PRG_HIVE Hive, ULONG At, ULONG Depth)
{
    WCHAR Name[256];
    RG_VALUE V;
    ULONG Child, i, j, Total = RgKeyName(Hive, At, Name, 256);
    if (RgFindValue(Hive, At, W("Large"), &V)) for (j = 0; j < V.Length; j++) Total += V.Data[j];
    for (i = 0; (Child = RgKeyAt(Hive, At, i)) != RG_NONE; i++) { ASSERT(Depth < 600); Total += Visit(Hive, Child, Depth + 1); }
    return Total;
}

static void Damaging(void)
{
    static volatile uint32_t Sink;
    uint32_t Size = Sample(), Opened = 0, i, j, State;
    uint8_t* Sound = malloc(Size), *Copy;
    RG_HIVE Hive;
    memcpy(Sound, Image, Size);
    for (i = 0; i < 6000; i++)
    {
        State = i * 7919 + 1; Copy = malloc(Size); memcpy(Copy, Sound, Size);
        for (j = 0; j <= i % 5; j++)
        {
            uint32_t Where = 4096 + Random(&State) % (Next - 32);
            if (i & 1) P32(Copy + (Where & ~3u), i & 2 ? Random(&State) % Size : Random(&State) << 12); else Copy[Where] ^= 1 << Random(&State) % 8;
        }
        if (RgOpen(&Hive, Copy, Size))
        {
            Opened++; Sink += Visit(&Hive, S.Root, 0);
            RgDeleteKey(&Hive, S.Plain, S.Twin); RgDeleteKey(&Hive, S.Root, S.Plain);
        }
        free(Copy);
    }
    ok(Opened != 0 && Opened != 6000, "%u of 6000 damaged hives opened", Opened);
    free(Sound);
}

static uint32_t Services[40], ServiceCount, Set;

static void Service(const char* Name, uint32_t Type, uint32_t StartType, const char* Group, int Tag, const char* Needs, const char* NeedsGroup, int Flags, const char* Path)
{
    uint32_t v[8], n = 0, k = Key(Services[39], Name, ~0u), Number;
    uint8_t Text[200];
#define TEXT(ValueName, Kind, From) do { uint32_t z = 0; const char* q = From; for (; *q; q++, z += 2) P16(Text + z, *q == ';' ? 0 : *q); P32(Text + z, 0); v[n++] = Value(ValueName, Kind, Text, z + 4); } while (0)
    v[n++] = Value("Type", REG_DWORD, &Type, 4); v[n++] = Value("Start", REG_DWORD, &StartType, 4);
    if (Group) TEXT("Group", REG_SZ, Group);
    if (Tag) { Number = (uint32_t)Tag; v[n++] = Value("Tag", REG_DWORD, &Number, 4); }
    if (Needs) TEXT("DependOnService", REG_MULTI_SZ, Needs);
    if (NeedsGroup) TEXT("DependOnGroup", REG_MULTI_SZ, NeedsGroup);
    if (Flags) { Number = (uint32_t)Flags; v[n++] = Value("BootFlags", REG_DWORD, &Number, 4); }
    if (Path) TEXT("ImagePath", REG_EXPAND_SZ, Path);
    SetValues(k, n, v); Services[ServiceCount++] = k;
}

static uint32_t DriverSample(uint32_t Default)
{
    uint32_t Root, Control, Order, Tags, Select, k[4], v[2], n = 0;
    uint32_t TagList[4] = {3, 7, 5, 6};
    uint8_t Text[200];

    Start(); ServiceCount = 0;
    Root = Key(~0u, "Root", ~0u); Set = Key(Root, "ControlSet002", ~0u); Select = Key(Root, "Select", ~0u);
    Control = Key(Set, "Control", ~0u); Services[39] = Key(Set, "Services", ~0u);
    Order = Key(Control, "ServiceGroupOrder", ~0u); Tags = Key(Control, "GroupOrderList", ~0u);
    k[0] = Set; k[1] = Select; SetKeys(Root, "lh", 2, k);
    k[0] = Control; k[1] = Services[39]; SetKeys(Set, "lh", 2, k);
    k[0] = Tags; k[1] = Order; SetKeys(Control, "lh", 2, k);
    v[0] = Value("Default", REG_DWORD, &Default, 4); SetValues(Select, 1, v);
    TEXT("List", REG_MULTI_SZ, "First;Second;Third"); SetValues(Order, 1, v);
    v[0] = Value("second", REG_BINARY, TagList, 16); SetValues(Tags, 1, v);

    Service("a-late", 1, 0, NULL, 0, NULL, NULL, 0, NULL);
    Service("b-other", 1, 0, "Unlisted", 0, NULL, NULL, 0, NULL);
    Service("c-third", 1, 0, "third", 0, NULL, NULL, 0, "\\SystemRoot\\x.sys");
    Service("d-tag9", 1, 0, "Second", 9, NULL, NULL, 0, NULL);
    Service("e-none", 1, 0, "Second", 0, NULL, NULL, 0, NULL);
    Service("f-tag5", 1, 0, "Second", 5, NULL, NULL, 0, NULL);
    Service("g-tag7", 1, 0, "Second", 7, NULL, NULL, 0, NULL);
    Service("h-first", 2, 0, "First", 0, "I-NEEDED;absent", NULL, 0, NULL);
    Service("i-needed", 8, 0, NULL, 0, "h-first", NULL, 0, NULL);
    Service("j-system", 1, 1, "First", 0, NULL, NULL, 0, NULL);
    Service("k-usb", 1, 3, "First", 0, NULL, "Third", 4, NULL);
    Service("l-program", 16, 0, "First", 0, NULL, NULL, 4, NULL);
    Service("m-files", 2, 3, "Third", 0, NULL, NULL, 0, NULL);
    Service("n-tag6", 1, 0, "Second", 6, NULL, NULL, 0, NULL);
    Service("o-usb3", 1, 3, "First", 0, NULL, NULL, 16, NULL);
    SetKeys(Services[39], "ri", ServiceCount, Services);
    return Finish(Root);
}

static void Drivers(void)
{
    static const struct { ULONG Flags; const char* Files; const char* Order; } Cases[] =
    {
        {0, NULL, "i-needed h-first g-tag7 f-tag5 n-tag6 d-tag9 e-none c-third b-other a-late "},
        {4, NULL, "i-needed h-first c-third k-usb g-tag7 f-tag5 n-tag6 d-tag9 e-none b-other a-late "},
        {0, "M-Files", "i-needed h-first g-tag7 f-tag5 n-tag6 d-tag9 e-none c-third m-files b-other a-late "},
    };
    uint32_t Size, i, n;
    RG_HIVE Hive;

    for (i = 0; i < 3; i++)
    {
        LIST_ENTRY Head = {&Head, &Head}, *Link;
        char Got[400] = "", Path[80];
        Size = DriverSample(2);
        ok(RgOpen(&Hive, Image, Size) && OslFindControlSet(&Hive) == Set, "the control set");
        ok(OslListBootDrivers(&Hive, Set, Cases[i].Flags, Cases[i].Files ? W(Cases[i].Files) : NULL, &Head), "list the drivers");
        while ((Link = Head.Flink) != &Head)
        {
            PBOOT_DRIVER_LIST_ENTRY Entry = (PBOOT_DRIVER_LIST_ENTRY)Link;
            const char* Prefix = "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\";
            size_t Skip = strlen(Prefix), Chars = Entry->RegistryPath.Length / 2, Same = 0, Used = strlen(Got);
            for (n = 0; n < Skip; n++) Same += Entry->RegistryPath.Buffer[n] == (UCHAR)Prefix[n];
            ok(Same == Skip && Entry->RegistryPath.Buffer[Chars] == 0, "a registry path");
            for (n = (uint32_t)Skip; n < Chars; n++) Got[Used++] = (char)Entry->RegistryPath.Buffer[n];
            Got[Used++] = ' '; Got[Used] = 0;
            for (n = 0; n <= Entry->FilePath.Length / 2u && n < 79; n++) Path[n] = (char)Entry->FilePath.Buffer[n];
            if (strstr(Got, "c-third ") && Used >= 8 && !strcmp(Got + Used - 8, "c-third ")) ok(!strcmp(Path, "\\SystemRoot\\x.sys"), "the path is %s", Path);
            if (Used >= 7 && !strcmp(Got + Used - 7, "a-late ")) ok(!strcmp(Path, "system32\\drivers\\a-late.sys"), "the path is %s", Path);
            Head.Flink = Link->Flink; Link->Flink->Blink = &Head;
            free(Entry->FilePath.Buffer); free(Entry->RegistryPath.Buffer); free(Entry);
        }
        ok(!strcmp(Got, Cases[i].Order), "case %u gives %s", i, Got);
    }

    Size = DriverSample(3);
    ok(RgOpen(&Hive, Image, Size) && OslFindControlSet(&Hive) == RG_NONE, "a control set that does not exist");
    {
        LIST_ENTRY Head = {&Head, &Head};
        FailAfter = 0;
        ok(RgFindKey(&Hive, Set, W("Services")) != RG_NONE && !OslListBootDrivers(&Hive, Set, 0, NULL, &Head) && Head.Flink == &Head, "listed without memory");
        FailAfter = -1;
        ok(!OslListBootDrivers(&Hive, RG_NONE, 0, NULL, &Head), "drivers of no control set");
    }
}

int main(void)
{
    Image = malloc(IMAGE_BYTES);
    Reading();
    Refusing();
    Edge();
    Deep();
    Deleting();
    Replaying();
    Damaging();
    Drivers();
    free(Image);
    printf("boot_hive: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
