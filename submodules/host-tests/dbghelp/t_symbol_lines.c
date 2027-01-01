/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     All lines of the functions of a module are enumerated and a long file name stays inside its field
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wctype.h>
#include "dll/win32/dbghelp/symbol.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Name) struct unused_channel
#include "dll/win32/dbghelp/storage.c"
#include <hostcheck.h>

unsigned dbghelp_options = SYMOPT_LOAD_LINES;

static struct module Module;
static char Names[3][400] = { "first.c", "second.c" };
static DWORD LastError;
static int Allocations;
static unsigned Reported, RefusedLine, LongNames;

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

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
    Allocations--;
    free(Block);
    return TRUE;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Length = 0;

    (void)CodePage; (void)Flags; (void)SourceLength;
    do
    {
        if (Target && Length < TargetLength)
            Target[Length] = Source[Length];
    } while (Source[Length++]);
    return Length;
}

BOOL module_init_pair(struct module_pair *Pair, HANDLE Process, DWORD64 Address)
{
    (void)Process; (void)Address;
    Pair->requested = Pair->effective = &Module;
    return TRUE;
}

const char *source_get(const struct module *Owner, unsigned Index)
{
    (void)Owner;
    return Names[Index];
}

static void AddFunction(const char *Name, unsigned File, unsigned Lines)
{
    struct symt_function *Function = calloc(1, sizeof(*Function));
    struct line_info *Line;
    unsigned i;

    Function->symt.tag = SymTagFunction;
    Function->hash_elt.name = Name;
    vector_init(&Function->vlines, sizeof(struct line_info), 0);
    Line = vector_add(&Function->vlines, &Module.pool);
    memset(Line, 0, sizeof(*Line));
    Line->is_source_file = 1;
    Line->u.source_file = File;
    for (i = 0; i < Lines; i++)
    {
        Line = vector_add(&Function->vlines, &Module.pool);
        memset(Line, 0, sizeof(*Line));
        Line->line_number = (File + 1) * 100 + i;
        Line->u.address = 0x1000 * (File + 1) + i;
    }
    hash_table_add(&Module.ht_symbols, &Function->hash_elt);
}

static BOOL CALLBACK Report(PSRCCODEINFO Information, PVOID Context)
{
    unsigned File = Information->LineNumber / 100 - 1;

    HOST_CHECK(Context == &Reported);
    HOST_CHECK_MSG(File < 3 && !strcmp(Information->FileName, Names[File]), "line %u: file '%.20s'",
                   Information->LineNumber, Information->FileName);
    HOST_CHECK(Information->Address == 0x1000 * (File + 1) + Information->LineNumber % 100);
    LongNames += File == 2;
    return ++Reported != RefusedLine;
}

static void Enumerate(const char *File, unsigned Refused, unsigned Expected)
{
    BOOL Result;

    Reported = 0;
    RefusedLine = Refused;
    LastError = 1;
    Allocations = 0;
    Result = SymEnumLines(NULL, 0x10000, NULL, File, Report, &Reported);
    HOST_CHECK_MSG(Result == TRUE, "file %s: result %d", File ? File : "-", Result);
    HOST_CHECK_MSG(Reported == Expected, "file %s refused %u: %u lines, expected %u", File ? File : "-", Refused, Reported,
                   Expected);
    HOST_CHECK_MSG(LastError == (Refused ? ERROR_CANCELLED : ERROR_SUCCESS), "file %s refused %u: error %u",
                   File ? File : "-", Refused, LastError);
    HOST_CHECK_MSG(Allocations == 0, "file %s: %d blocks not freed", File ? File : "-", Allocations);
}

int main(void)
{
    hash_table_init(&Module.pool, &Module.ht_symbols, 4);
    AddFunction("one", 0, 3);
    AddFunction("two", 1, 4);
    AddFunction("three", 2, 5);

    strcpy(Names[2], "third.c");
    Enumerate(NULL, 0, 12);
    Enumerate("first.c", 0, 3);
    Enumerate("*.c", 0, 12);
    Enumerate("none.c", 0, 0);
    Enumerate(NULL, 1, 12);
    Enumerate(NULL, 7, 12);
    Enumerate("second.c", 2, 4);

    memset(Names[2], 'l', MAX_PATH);
    Names[2][MAX_PATH] = 0;
    LongNames = 0;
    Enumerate(NULL, 0, 12);
    HOST_CHECK(LongNames == 5);
    Names[2][MAX_PATH] = 'l';
    LongNames = 0;
    Enumerate(NULL, 0, 7);
    HOST_CHECK(LongNames == 0);
    memset(Names[2], 'l', sizeof(Names[2]) - 1);
    Enumerate(NULL, 0, 7);
    return HOST_CHECK_DONE();
}
