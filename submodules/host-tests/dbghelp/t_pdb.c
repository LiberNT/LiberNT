/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sizes, names and indexes the PDB reader takes from a program database
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include "dll/win32/dbghelp/pdb.c"
#include "dbghelphost.h"

#define BLOCK_SIZE 0x200
#define FILE_BLOCKS 64
#define TOC_LIST_BLOCK 1
#define TOC_BLOCK 2
#define FIRST_STREAM_BLOCK 8

unsigned dbghelp_options;

BOOL module_init_pair(struct module_pair *Pair, HANDLE Process, DWORD64 Address)
{
    (void)Pair; (void)Process; (void)Address;
    return FALSE;
}

static BYTE File[BLOCK_SIZE * FILE_BLOCKS];
static struct cpu Cpu = { .word_size = sizeof(ULONG_PTR), .frame_regno = CV_REG_EBP };
static struct process Process;
static struct module Module;
static IMAGE_SECTION_HEADER Section;
static struct pdb_reader Reader;

BOOL WINAPI ReadFile(HANDLE Handle, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    DWORD64 Offset = ((DWORD64)Overlapped->OffsetHigh << 32) | Overlapped->Offset;
    DWORD Available = Offset < sizeof(File) ? sizeof(File) - Offset : 0;

    (void)Handle;
    *Read = min(Size, Available);
    if (*Read)
        memmove(Buffer, File + Offset, *Read);
    return TRUE;
}

BOOL WINAPI GetFileSizeEx(HANDLE Handle, PLARGE_INTEGER Size)
{
    (void)Handle;
    Size->QuadPart = sizeof(File);
    return TRUE;
}

struct stream
{
    const void *Data;
    ULONG Size;
};

static struct PDB_DS_HEADER *Header(void)
{
    return (struct PDB_DS_HEADER *)File;
}

static ULONG *Toc(void)
{
    return (ULONG *)(File + TOC_BLOCK * BLOCK_SIZE);
}

static void Build(const struct stream *Streams, ULONG Count)
{
    ULONG Index, Block, Used = 0, Next = FIRST_STREAM_BLOCK, *Blocks = Toc() + 1 + Count;

    memset(File, 0, sizeof(File));
    memcpy(Header()->signature, PDB_DS_IDENT, sizeof(PDB_DS_IDENT));
    Header()->block_size = BLOCK_SIZE;
    Header()->num_blocks = FILE_BLOCKS;
    Header()->toc_block = TOC_LIST_BLOCK;
    *(ULONG *)(File + TOC_LIST_BLOCK * BLOCK_SIZE) = TOC_BLOCK;
    Toc()[0] = Count;
    for (Index = 0; Index < Count; Index++)
    {
        Toc()[1 + Index] = Streams[Index].Size;
        for (Block = 0; Block * BLOCK_SIZE < Streams[Index].Size; Block++)
        {
            Blocks[Used++] = Next;
            memcpy(File + Next * BLOCK_SIZE, (const BYTE *)Streams[Index].Data + Block * BLOCK_SIZE,
                   min(BLOCK_SIZE, Streams[Index].Size - Block * BLOCK_SIZE));
            Next += 2;
        }
    }
    Header()->toc_size = (1 + Count + Used) * sizeof(ULONG);
}

static enum pdb_result Open(void)
{
    memset(&Module, 0, sizeof(Module));
    Module.process = &Process;
    Module.type = DMT_PE;
    Module.cpu = &Cpu;
    Module.module.BaseOfImage = 0x400000;
    pool_init(&Module.pool, 65536);
    vector_init(&Module.vsymt, sizeof(symref_t), 0);
    vector_init(&Module.vcustom_symt, sizeof(symref_t), 0);
    hash_table_init(&Module.pool, &Module.ht_symbols, 64);
    hash_table_init(&Module.pool, &Module.ht_types, 64);
    wine_rb_init(&Module.sources_offsets_tree, source_rb_compare);
    Module.top = symt_new_module(&Module);
    Section.VirtualAddress = 0x1000;
    Section.Misc.VirtualSize = 0x1000;
    return pdb_reader_init(&Reader, &Module, NULL, &Section, 1);
}

static BYTE Pattern[3 * BLOCK_SIZE + 17];

static struct
{
    unsigned Version, TimeDateStamp, Age;
    GUID Guid;
    unsigned NameSize;
    char Names[8];
    unsigned Present, Count, BitWords, Bits, DeletedWords;
    struct
    {
        unsigned Name, Stream;
    } Entries[2];
} Root;

static void BuildDefault(void)
{
    struct stream Streams[4];
    ULONG Index;

    for (Index = 0; Index < sizeof(Pattern); Index++)
        Pattern[Index] = (BYTE)(Index * 7 + 1);
    memset(&Root, 0, sizeof(Root));
    Root.Version = 20000404;
    Root.NameSize = sizeof(Root.Names);
    memcpy(Root.Names, "one\0two", 8);
    Root.Present = 2;
    Root.Count = 2;
    Root.BitWords = 1;
    Root.Bits = 3;
    Root.Entries[0].Name = 0;
    Root.Entries[0].Stream = 2;
    Root.Entries[1].Name = 4;
    Root.Entries[1].Stream = 3;
    Streams[0].Data = NULL;
    Streams[0].Size = 0;
    Streams[1].Data = &Root;
    Streams[1].Size = sizeof(Root);
    Streams[2].Data = Pattern;
    Streams[2].Size = sizeof(Pattern);
    Streams[3].Data = Pattern;
    Streams[3].Size = 5;
    Build(Streams, ARRAYSIZE(Streams));
}

static void ValidFile(void)
{
    struct pdb_reader_whole_stream Whole;
    struct pdb_reader_walker Walker;
    BYTE Buffer[sizeof(Pattern)];
    unsigned Stream = 0;

    BuildDefault();
    HOST_CHECK(Open() == R_PDB_SUCCESS);
    HOST_CHECK(pdb_reader_alloc_and_load_whole_stream(&Reader, 2, &Whole) == R_PDB_SUCCESS);
    HOST_CHECK(!memcmp(Whole.data, Pattern, sizeof(Pattern)));
    pdb_reader_dispose_whole_stream(&Reader, &Whole);
    HOST_CHECK(pdb_reader_walker_init(&Reader, 2, &Walker) == R_PDB_SUCCESS);
    HOST_CHECK(Walker.last == sizeof(Pattern));
    HOST_CHECK(pdb_reader_internal_read_advance(&Reader, &Walker, Buffer, sizeof(Buffer)) == R_PDB_SUCCESS);
    HOST_CHECK(!memcmp(Buffer, Pattern, sizeof(Pattern)));
    HOST_CHECK(pdb_reader_get_stream_index_from_name(&Reader, "two", &Stream) == R_PDB_SUCCESS && Stream == 3);
    HOST_CHECK(pdb_reader_get_stream_index_from_name(&Reader, "one", &Stream) == R_PDB_SUCCESS && Stream == 2);
}

static void EmptyBlocks(void)
{
    BuildDefault();
    Header()->block_size = 0;
    HOST_CHECK(Open() == R_PDB_INVALID_PDB_FILE);
}

static void StreamSize(ULONG Size, enum pdb_result Expected)
{
    struct pdb_reader_whole_stream Whole;
    enum pdb_result Result;

    BuildDefault();
    Toc()[1 + 3] = Size;
    HOST_CHECK(Open() == R_PDB_SUCCESS);
    Result = pdb_reader_alloc_and_load_whole_stream(&Reader, 3, &Whole);
    HOST_CHECK_MSG(Result == Expected, "stream of %#lx bytes: result %d, expected %d", (unsigned long)Size, Result, Expected);
}

static void StreamNames(ULONG Name, ULONG Stream)
{
    unsigned Index;

    BuildDefault();
    Root.Entries[1].Name = Name;
    Root.Entries[1].Stream = Stream;
    memcpy(File + FIRST_STREAM_BLOCK * BLOCK_SIZE, &Root, sizeof(Root));
    HOST_CHECK(Open() == R_PDB_SUCCESS);
    HOST_CHECK(pdb_reader_get_stream_index_from_name(&Reader, "two", &Index) == R_PDB_INVALID_PDB_FILE);
}

static void DescendingBuckets(void)
{
    struct
    {
        DBI_HASH_HEADER Header;
        DBI_HASH_RECORD Records[2];
        BYTE Bitmap[DBI_BITMAP_HASH_SIZE];
        ULONG Offsets[2];
    } Hash;
    struct stream Streams[3];
    static BYTE Data[2 * BLOCK_SIZE];

    memset(&Hash, 0, sizeof(Hash));
    Hash.Header.signature = 0xFFFFFFFF;
    Hash.Header.version = 0xEFFE0000 + 19990810;
    Hash.Header.hash_records_size = sizeof(Hash.Records);
    Hash.Bitmap[0] = 3;
    Hash.Offsets[0] = 12;
    memset(Data, 0, sizeof(Data));
    memcpy(Data, &Hash, sizeof(Hash));
    memset(Streams, 0, sizeof(Streams));
    Streams[2].Data = Data;
    Streams[2].Size = sizeof(Hash);
    Build(Streams, ARRAYSIZE(Streams));
    HOST_CHECK(Open() == R_PDB_SUCCESS);
    Reader.dbi_header.global_hash_stream = 2;
    HOST_CHECK(pdb_reader_load_DBI_hash_table(&Reader) == R_PDB_INVALID_PDB_FILE);
}

static void PastLastCompiland(void)
{
    struct pdb_compiland Compiland;
    symref_t Symref;

    BuildDefault();
    HOST_CHECK(Open() == R_PDB_SUCCESS);
    memset(&Compiland, 0, sizeof(Compiland));
    Reader.compilands = &Compiland;
    Reader.num_compilands = 1;
    HOST_CHECK(pdb_reader_ensure_compiland_symbol_present(&Reader, 1, 4, &Symref) == R_PDB_INVALID_PDB_FILE);
}

int main(void)
{
    static const ULONG Empty[] = { 0xFFFFFFFE, 0xFFFFFF01, 0xFFFFFE00 };
    static const ULONG Large[] = { 0xFFFFFC00, 0x80000000 };
    ULONG Index;

    HOST_CHECK_CASE(ValidFile());
    HOST_CHECK_CASE(EmptyBlocks());
    for (Index = 0; Index < ARRAYSIZE(Empty); Index++)
        HOST_CHECK_CASE(StreamSize(Empty[Index], R_PDB_NOT_FOUND));
    for (Index = 0; Index < ARRAYSIZE(Large); Index++)
        HOST_CHECK_CASE(StreamSize(Large[Index], R_PDB_OUT_OF_MEMORY));
    HOST_CHECK_CASE(StreamNames(4, 4));
    HOST_CHECK_CASE(StreamNames(4, 0x100000));
    HOST_CHECK_CASE(StreamNames(4, 0xFFFFFFFF));
    HOST_CHECK_CASE(StreamNames(8, 3));
    HOST_CHECK_CASE(StreamNames(0x10000000, 3));
    HOST_CHECK_CASE(DescendingBuckets());
    HOST_CHECK_CASE(PastLastCompiland());
    return HOST_CHECK_DONE();
}
