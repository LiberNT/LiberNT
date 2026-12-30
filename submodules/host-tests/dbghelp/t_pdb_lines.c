/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Line lookups in a PDB file give every line asked for and return their memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dbghelp/pdb.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Name) struct unused_channel
#include "dll/win32/dbghelp/storage.c"
#include <hostcheck.h>

#define BLOCK_SIZE 0x1000
#define STREAMS 7
#define STREAM_NAMES 4
#define STREAM_FIRST_UNIT 5
#define IMAGE_BASE 0x140000000ull
#define SECTION_RVA 0x1000

typedef struct _FILE_LINES
{
    unsigned File;
    unsigned Lines;
    unsigned Offset;
} FILE_LINES;

static union
{
    struct PDB_DS_TOC Header;
    unsigned Data[1 + STREAMS];
} Toc;
static unsigned char Blocks[STREAMS][BLOCK_SIZE];
static uint32_t BlockNumbers[STREAMS];
static struct module Module;
static struct pdb_reader Reader;
static IMAGE_SECTION_HEADER Section;
static int Allocations;
static unsigned FileOffsets[3];
static const char *FileNames[3] = { "first.c", "second.inc", "third.c" };
static const char *ObjectNames[2] = { "a.obj", "b.obj" };
static char LongName[400];
static DWORD LastError;

static unsigned Reported;
static DWORD64 ReportedAddress[32];
static DWORD ReportedLine[32];
static char ReportedFile[32][32];
static unsigned RefusedLine;

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    Allocations++;
    return malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Block, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    return realloc(Block, Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    if (Block)
        Allocations--;
    free(Block);
    return TRUE;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

BOOL lineinfo_set_nameA(struct process *Process, struct lineinfo_t *Info, char *Name)
{
    (void)Process; (void)Info;
    snprintf(ReportedFile[0], sizeof(ReportedFile[0]), "%s", Name);
    return TRUE;
}

BOOL symt_match_stringAW(const char *Text, const WCHAR *Pattern, BOOL Case)
{
    (void)Case;
    return Pattern[0] == '?' || Text[0] == Pattern[0];
}

static enum pdb_result Fetch(struct pdb_reader *Pdb, unsigned Block, void **Buffer)
{
    (void)Pdb;
    *Buffer = Blocks[Block];
    return R_PDB_SUCCESS;
}

static void Add(unsigned Stream, const void *Data, unsigned Size)
{
    memcpy(Blocks[Stream] + Toc.Data[1 + Stream], Data, Size);
    Toc.Data[1 + Stream] += Size;
}

static void AddLines(unsigned Stream, unsigned Offset, unsigned Size, BOOL Columns, const FILE_LINES *Files, unsigned Count)
{
    struct CV_DebugSSubsectionHeader_t Subsection = { DEBUG_S_LINES, sizeof(struct CV_DebugSLinesHeader_t) };
    struct CV_DebugSLinesHeader_t Header = { Offset, 1, Columns ? CV_LINES_HAVE_COLUMNS : 0, Size };
    unsigned LineSize = sizeof(struct CV_Line_t) + (Columns ? sizeof(struct CV_Column_t) : 0);
    unsigned i, j;

    for (i = 0; i < Count; i++)
        Subsection.cbLen += sizeof(struct CV_DebugSLinesFileBlockHeader_t) + Files[i].Lines * LineSize;
    Add(Stream, &Subsection, sizeof(Subsection));
    Add(Stream, &Header, sizeof(Header));
    for (i = 0; i < Count; i++)
    {
        struct CV_DebugSLinesFileBlockHeader_t Block = { FileOffsets[Files[i].File], Files[i].Lines,
                                                         sizeof(Block) + Files[i].Lines * LineSize };

        Add(Stream, &Block, sizeof(Block));
        for (j = 0; j < Files[i].Lines; j++)
        {
            struct CV_Line_t Line = { .offset = Files[i].Offset + j * 4, .linenumStart = (Files[i].File + 1) * 100 + j };

            Add(Stream, &Line, sizeof(Line));
        }
        for (j = 0; Columns && j < Files[i].Lines; j++)
        {
            struct CV_Column_t Column = { 1, 2 };

            Add(Stream, &Column, sizeof(Column));
        }
    }
}

static void AddFiles(unsigned Stream)
{
    struct CV_DebugSSubsectionHeader_t Subsection = { DEBUG_S_FILECHKSMS, 3 * 8 };
    unsigned i, Name = 1;

    Add(Stream, &Subsection, sizeof(Subsection));
    for (i = 0; i < 3; i++)
    {
        unsigned Entry[2] = { Name, 0 };

        FileOffsets[i] = i * sizeof(Entry);
        Add(Stream, Entry, sizeof(Entry));
        Name += strlen(FileNames[i]) + 1;
    }
}

static void Build(BOOL Columns)
{
    static const FILE_LINES First[] = { { 0, 3, 0 }, { 1, 2, 12 }, { 2, 4, 20 } };
    static const FILE_LINES Second[] = { { 2, 2, 0 } };
    static char Names[] = "/names";
    PDB_SYMBOLS Dbi = { .signature = 0xffffffff, .version = 19990903 };
    PDB_STRING_TABLE Table = { 0 };
    PDB_SYMBOL_RANGE_EX Range[2] = { { .segment = 1, .size = 0x100, .index = 0 },
                                     { .segment = 1, .offset = 0x100, .size = 0x100, .index = 1 } };
    unsigned i, Version = 0xeffe0000 + 19970605;

    memset(&Toc, 0, sizeof(Toc));
    memset(Blocks, 0, sizeof(Blocks));
    memset(&Reader, 0, sizeof(Reader));
    Toc.Header.num_streams = STREAMS;
    Reader.streams = calloc(STREAMS, sizeof(Reader.streams[0]));
    for (i = 0; i < STREAMS; i++)
    {
        BlockNumbers[i] = i;
        Reader.streams[i].blocks = &BlockNumbers[i];
    }
    Reader.streams[STREAM_NAMES].name = Names;
    Reader.stream_names = Names;
    Reader.toc = &Toc.Header;
    Reader.block_size = BLOCK_SIZE;
    Reader.fetch = Fetch;
    Reader.module = &Module;
    Reader.sections = &Section;
    Reader.num_sections = 1;
    Module.module.BaseOfImage = IMAGE_BASE;
    Section.VirtualAddress = SECTION_RVA;
    Section.Misc.VirtualSize = 0x1000;

    Add(STREAM_NAMES, &Table, sizeof(Table));
    Add(STREAM_NAMES, "", 1);
    for (i = 0; i < 3; i++)
        Add(STREAM_NAMES, FileNames[i], strlen(FileNames[i]) + 1);

    AddFiles(STREAM_FIRST_UNIT);
    AddLines(STREAM_FIRST_UNIT, 0, 0x40, Columns, First, 3);
    AddLines(STREAM_FIRST_UNIT, 0x40, 0x40, Columns, Second, 1);
    AddFiles(STREAM_FIRST_UNIT + 1);
    AddLines(STREAM_FIRST_UNIT + 1, 0x100, 0x40, Columns, Second, 1);

    for (i = 0; i < 2; i++)
        Dbi.module_size += (sizeof(PDB_SYMBOL_FILE_EX) + strlen(ObjectNames[i]) + 1 + 1 + 3) & ~3;
    Dbi.sectcontrib_size = sizeof(Version) + sizeof(Range);
    Add(PDB_STREAM_DBI, &Dbi, sizeof(Dbi));
    Reader.num_compilands = 2;
    Reader.compilands = calloc(2, sizeof(Reader.compilands[0]));
    for (i = 0; i < 2; i++)
    {
        PDB_SYMBOL_FILE_EX Unit = { .stream = STREAM_FIRST_UNIT + i, .lineno2_size = Toc.Data[1 + STREAM_FIRST_UNIT + i] };

        Add(PDB_STREAM_DBI, &Unit, sizeof(Unit));
        Add(PDB_STREAM_DBI, ObjectNames[i], strlen(ObjectNames[i]) + 1);
        Add(PDB_STREAM_DBI, "", 1);
        Toc.Data[1 + PDB_STREAM_DBI] = (Toc.Data[1 + PDB_STREAM_DBI] + 3) & ~3;
        Reader.compilands[i].compiland_stream_id = Unit.stream;
        Reader.compilands[i].compiland_linetab2_size = Unit.lineno2_size;
    }
    Add(PDB_STREAM_DBI, &Version, sizeof(Version));
    Add(PDB_STREAM_DBI, Range, sizeof(Range));
    Allocations = 0;
}

static void Release(void)
{
    free(Reader.compilands);
    free(Reader.streams);
}

static BOOL CALLBACK Report(PSRCCODEINFO Information, PVOID Context)
{
    HOST_CHECK(Context == &Reported);
    if (Reported < 32)
    {
        ReportedAddress[Reported] = Information->Address;
        ReportedLine[Reported] = Information->LineNumber;
        snprintf(ReportedFile[Reported], sizeof(ReportedFile[0]), "%s", Information->FileName);
    }
    return ++Reported != RefusedLine;
}

static void CheckReport(unsigned Index, unsigned Offset, unsigned Line, const char *File)
{
    HOST_CHECK_MSG(ReportedAddress[Index] == IMAGE_BASE + SECTION_RVA + Offset, "line %u: address 0x%llx", Index,
                   (unsigned long long)ReportedAddress[Index]);
    HOST_CHECK_MSG(ReportedLine[Index] == Line, "line %u: number %u, expected %u", Index, ReportedLine[Index], Line);
    HOST_CHECK_MSG(!strcmp(ReportedFile[Index], File), "line %u: file '%s', expected '%s'", Index, ReportedFile[Index], File);
}

static void Enumerate(WCHAR Object, WCHAR File, unsigned Refused, unsigned Expected)
{
    WCHAR ObjectPattern[] = { Object, '#', 0 }, FilePattern[] = { File, '#', 0 };
    enum pdb_result Result;

    Reported = 0;
    RefusedLine = Refused;
    LastError = 0;
    memset(ReportedFile, 0, sizeof(ReportedFile));
    Result = pdb_method_enumerate_lines_internal(&Reader, ObjectPattern, FilePattern, Report, &Reported);
    HOST_CHECK_MSG(Result == R_PDB_SUCCESS, "object %c file %c: result %d", Object, File, Result);
    HOST_CHECK_MSG(Reported == Expected, "object %c file %c: %u lines, expected %u", Object, File, Reported, Expected);
    HOST_CHECK_MSG(LastError == (Refused ? ERROR_CANCELLED : 0), "object %c file %c: error %u", Object, File, LastError);
    HOST_CHECK_MSG(Allocations == 0, "object %c file %c: %d blocks not freed", Object, File, Allocations);
    Allocations = 0;
}

static void CheckEnumeration(void)
{
    Enumerate('?', '?', 0, 13);
    CheckReport(0, 0, 100, "first.c");
    CheckReport(4, 16, 201, "second.inc");
    CheckReport(8, 32, 303, "third.c");
    CheckReport(10, 0x44, 301, "third.c");
    CheckReport(12, 0x104, 301, "third.c");
    Enumerate('?', 'f', 0, 3);
    CheckReport(2, 8, 102, "first.c");
    Enumerate('?', 's', 0, 2);
    CheckReport(0, 12, 200, "second.inc");
    Enumerate('?', 't', 0, 8);
    CheckReport(0, 20, 300, "third.c");
    CheckReport(7, 0x104, 301, "third.c");
    Enumerate('?', 'x', 0, 0);
    Enumerate('a', '?', 0, 11);
    Enumerate('b', '?', 0, 2);
    CheckReport(0, 0x100, 300, "third.c");
    Enumerate('b', 'f', 0, 0);
    Enumerate('x', '?', 0, 0);
}

/* A line that the callback refuses does not end the enumeration */
static void CheckRefusedLine(void)
{
    Enumerate('?', '?', 1, 13);
    Enumerate('?', '?', 9, 13);
    Enumerate('?', 't', 5, 8);
}

/* A file name that does not fit ends the lines of its object file only */
static void CheckLongNames(void)
{
    FileNames[1] = LongName + sizeof(LongName) - 1 - MAX_PATH;
    Build(FALSE);
    Enumerate('?', '?', 0, 13);
    Release();

    FileNames[1] = LongName + sizeof(LongName) - 1 - MAX_PATH - 1;
    Build(FALSE);
    Enumerate('?', '?', 0, 5);
    CheckReport(2, 8, 102, "first.c");
    CheckReport(3, 0x100, 300, "third.c");
    Enumerate('?', 't', 0, 8);
    Release();
    FileNames[1] = "second.inc";

    ObjectNames[0] = LongName;
    Build(FALSE);
    Enumerate('?', '?', 0, 2);
    CheckReport(0, 0x100, 300, "third.c");
    Release();
    ObjectNames[0] = "a.obj";
}

static void CheckAddress(unsigned Offset, unsigned LineOffset, unsigned Line, const char *File)
{
    struct lineinfo_t Information = { 0 };
    enum pdb_result Result;

    memset(ReportedFile, 0, sizeof(ReportedFile));
    Result = pdb_reader_get_line_from_address_internal(&Reader, IMAGE_BASE + SECTION_RVA + Offset, &Information);
    HOST_CHECK_MSG(Result == R_PDB_SUCCESS, "offset 0x%x: result %d", Offset, Result);
    HOST_CHECK_MSG(Information.address == IMAGE_BASE + SECTION_RVA + LineOffset, "offset 0x%x: address 0x%llx", Offset,
                   (unsigned long long)Information.address);
    HOST_CHECK_MSG(Information.line_number == Line, "offset 0x%x: line %u, expected %u", Offset, Information.line_number, Line);
    HOST_CHECK_MSG(!strcmp(ReportedFile[0], File), "offset 0x%x: file '%s'", Offset, ReportedFile[0]);
    HOST_CHECK_MSG(Allocations == 0, "offset 0x%x: %d blocks not freed", Offset, Allocations);
    Allocations = 0;
}

static void CheckNeighbour(unsigned Offset, BOOL Forward, enum pdb_result Expected, unsigned Line)
{
    struct lineinfo_t Information = { .address = IMAGE_BASE + SECTION_RVA + Offset };
    enum pdb_result Result = pdb_reader_advance_line_info(&Reader, &Information, Forward);

    HOST_CHECK_MSG(Result == Expected, "offset 0x%x: result %d", Offset, Result);
    if (!Result)
        HOST_CHECK_MSG(Information.line_number == Line, "offset 0x%x: line %u, expected %u", Offset, Information.line_number, Line);
    HOST_CHECK_MSG(Allocations == 0, "offset 0x%x: %d blocks not freed", Offset, Allocations);
    Allocations = 0;
}

static void CheckDamagedCount(unsigned Count)
{
    struct CV_DebugSLinesFileBlockHeader_t *Block;
    struct lineinfo_t Information = { 0 };
    enum pdb_result Result;

    Block = (void *)(Blocks[STREAM_FIRST_UNIT + 1] + 2 * sizeof(struct CV_DebugSSubsectionHeader_t) + 3 * 8 +
                     sizeof(struct CV_DebugSLinesHeader_t));
    HOST_CHECK(Block->nLines == 2);
    Block->nLines = Count;
    Result = pdb_reader_get_line_from_address_internal(&Reader, IMAGE_BASE + SECTION_RVA + 0x13f, &Information);
    HOST_CHECK_MSG(Result != R_PDB_SUCCESS, "count 0x%x: a line was found", Count);
    HOST_CHECK_MSG(Allocations == 0, "count 0x%x: %d blocks not freed", Count, Allocations);
    Enumerate('?', 't', 0, 6);
    Block->nLines = 2;
}

int main(void)
{
    int Columns;

    memset(LongName, 'l', sizeof(LongName) - 1);
    for (Columns = 0; Columns < 2; Columns++)
    {
        Build(Columns);
        CheckAddress(0, 0, 100, "first.c");
        CheckAddress(5, 4, 101, "first.c");
        CheckAddress(0x45, 0x44, 301, "third.c");
        CheckAddress(0x100, 0x100, 300, "third.c");
        CheckNeighbour(0, TRUE, R_PDB_SUCCESS, 101);
        CheckNeighbour(8, FALSE, R_PDB_SUCCESS, 101);
        CheckNeighbour(0, FALSE, R_PDB_INVALID_ARGUMENT, 0);
        CheckEnumeration();
        CheckRefusedLine();
        CheckDamagedCount(4);
        CheckDamagedCount(0x20000001);
        CheckDamagedCount(0xffffffff);
        Release();
    }
    CheckLongNames();
    return HOST_CHECK_DONE();
}
