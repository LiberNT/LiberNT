/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A minidump keeps the modules it has collected when its module list cannot grow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dbghelp/minidump.c"
#include <hostcheck.h>

static BOOL FailGrowth;
static ULONG Growths;

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Block, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    Growths++;
    if (FailGrowth)
        return NULL;
    return realloc(Block, Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Destination, LPCWSTR Source, INT Count)
{
    INT Index;

    for (Index = 0; Index + 1 < Count && Source[Index]; Index++)
        Destination[Index] = Source[Index];
    if (Count > 0)
        Destination[Index] = 0;
    return Destination;
}

static BOOL SameName(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right)
    {
        Left++;
        Right++;
    }
    return *Left == *Right;
}

static VOID ModuleName(ULONG Index, WCHAR *Name)
{
    static const char Prefix[] = "C:\\test\\module";
    ULONG Length = 0, Digit;

    for (Digit = 0; Prefix[Digit]; Digit++)
        Name[Length++] = (UCHAR)Prefix[Digit];
    if (Index >= 10)
        Name[Length++] = (WCHAR)(L'0' + Index / 10);
    Name[Length++] = (WCHAR)(L'0' + Index % 10);
    Name[Length] = 0;
}

static BOOL Add(struct dump_context *Context, ULONG Index)
{
    WCHAR Name[MAX_PATH];

    ModuleName(Index, Name);
    return add_module(Context, Name, 0x10000000 + (DWORD64)Index * 0x100000, 0x1000, Index, Index, FALSE,
                      ModuleWriteModule | ModuleWriteCvRecord);
}

static VOID CheckModules(struct dump_context *Context, ULONG Count)
{
    WCHAR Name[MAX_PATH];
    ULONG Index;

    HOST_CHECK_MSG(Context->num_modules == Count, "%u modules, expected %lu", Context->num_modules, Count);
    HOST_CHECK(Context->modules != NULL);
    if (Context->modules == NULL || Context->num_modules != Count)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        ModuleName(Index, Name);
        HOST_CHECK_MSG(SameName(Context->modules[Index].name, Name), "module %lu has another name", Index);
        HOST_CHECK(Context->modules[Index].base == 0x10000000 + (DWORD64)Index * 0x100000);
        HOST_CHECK(Context->modules[Index].timestamp == Index);
        HOST_CHECK(Context->modules[Index].cv_record == NULL && Context->modules[Index].cv_size == 0);
    }
}

int main(void)
{
    struct dump_context Context;
    ULONG Index;
    BOOL Added;

    memset(&Context, 0, sizeof(Context));
    for (Index = 0; Index < 32; Index++)
        HOST_CHECK(Add(&Context, Index));
    HOST_CHECK(Growths == 0);
    HOST_CHECK(Context.alloc_modules == 32);
    CheckModules(&Context, 32);

    FailGrowth = TRUE;
    Added = Add(&Context, 32);
    HOST_CHECK(!Added);
    HOST_CHECK(Growths == 1);
    HOST_CHECK_MSG(Context.alloc_modules == 32, "the list holds %u modules after a failed growth", Context.alloc_modules);
    CheckModules(&Context, 32);

    FailGrowth = FALSE;
    HOST_CHECK(Add(&Context, 32));
    HOST_CHECK(Growths == 2);
    HOST_CHECK(Context.alloc_modules == 64);
    CheckModules(&Context, 33);

    free_modules(&Context);
    HOST_CHECK(Context.modules == NULL && Context.num_modules == 0 && Context.alloc_modules == 0);
    return HOST_CHECK_DONE();
}
