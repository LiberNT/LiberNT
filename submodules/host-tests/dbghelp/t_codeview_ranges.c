/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ranges of a CodeView local variable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include "dll/win32/dbghelp/msc.c"
#include "dbghelphost.h"

unsigned dbghelp_options;

DWORD WINAPI SymGetOptions(void)
{
    return dbghelp_options;
}

static const unsigned short Kinds[] =
{
    S_DEFRANGE, S_DEFRANGE_SUBFIELD, S_DEFRANGE_REGISTER, S_DEFRANGE_FRAMEPOINTER_REL,
    S_DEFRANGE_SUBFIELD_REGISTER, S_DEFRANGE_REGISTER_REL, S_DEFRANGE_FRAMEPOINTER_REL_FULL_SCOPE
};
static const unsigned Sizes[] =
{
    sizeof(((union codeview_symbol *)0)->defrange_v3),
    sizeof(((union codeview_symbol *)0)->defrange_subfield_v3),
    sizeof(((union codeview_symbol *)0)->defrange_register_v3),
    sizeof(((union codeview_symbol *)0)->defrange_frameptrrel_v3),
    sizeof(((union codeview_symbol *)0)->defrange_subfield_register_v3),
    sizeof(((union codeview_symbol *)0)->defrange_registerrel_v3),
    sizeof(((union codeview_symbol *)0)->defrange_frameptr_relfullscope_v3)
};

static struct cpu Cpu = { .word_size = sizeof(ULONG_PTR), .frame_regno = CV_REG_EBP };
static struct process Process;
static struct module Module;
static struct msc_debug_info Debug;
static IMAGE_SECTION_HEADER Section;

static void Reset(void)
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
    Debug.module = &Module;
    Debug.nsect = 1;
    Debug.sectp = &Section;
}

static unsigned Append(BYTE *Stream, unsigned Offset, unsigned short Id, unsigned Size)
{
    union codeview_symbol *Symbol = (union codeview_symbol *)(Stream + Offset);

    Symbol->generic.len = Size - sizeof(Symbol->generic.len);
    Symbol->generic.id = Id;
    return Offset + Size;
}

static struct symt_data *ReadLocal(const BYTE *Stream, unsigned Size)
{
    struct hash_table_iter Iterator;
    struct symt_function *Function;
    struct symt_ht *Symbol;
    void *Entry;
    unsigned Index;

    HOST_CHECK(codeview_snarf(&Debug, Stream, sizeof(DWORD), Size, NULL, "a.c"));
    hash_table_iter_init(&Module.ht_symbols, &Iterator, "f");
    while ((Entry = hash_table_iter_up(&Iterator)))
    {
        Symbol = CONTAINING_RECORD(Entry, struct symt_ht, hash_elt);
        if (Symbol->symt.tag != SymTagFunction)
            continue;
        Function = (struct symt_function *)Symbol;
        for (Index = 0; Index < vector_length(&Function->vchildren); Index++)
        {
            struct symt *Child = SYMT_SYMREF_TO_PTR(*(symref_t *)vector_at(&Function->vchildren, Index));

            if (Child->tag == SymTagData)
                return (struct symt_data *)Child;
        }
    }
    return NULL;
}

/* A function with one local variable, followed by Records range records of one kind with Gaps gaps each */
static void Ranges(unsigned Kind, unsigned RecordSize, unsigned Gaps, unsigned Records, unsigned Cut, unsigned Expected)
{
    unsigned FunctionSize = (FIELD_OFFSET(union codeview_symbol, proc_v3.name) + 2 + 3) & ~3;
    unsigned LocalSize = (FIELD_OFFSET(union codeview_symbol, local_v3.name) + 2 + 3) & ~3;
    unsigned RangeSize = RecordSize + Gaps * sizeof(struct cv_addr_gap);
    BYTE *Stream = calloc(1, sizeof(DWORD) + FunctionSize + LocalSize + Records * RangeSize + 4), *Copy;
    const struct cv_local_info *Info;
    struct symt_data *Local;
    union codeview_symbol *Symbol;
    unsigned Offset = sizeof(DWORD), Record, Gap, Count = 0, Size;

    Reset();
    Symbol = (union codeview_symbol *)(Stream + Offset);
    Offset = Append(Stream, Offset, S_GPROC32, FunctionSize);
    Symbol->proc_v3.proc_len = 0x100;
    Symbol->proc_v3.segment = 1;
    memcpy(Symbol->proc_v3.name, "f", 2);
    Symbol = (union codeview_symbol *)(Stream + Offset);
    Offset = Append(Stream, Offset, S_LOCAL, LocalSize);
    memcpy(Symbol->local_v3.name, "x", 2);
    for (Record = 0; Record < Records; Record++)
    {
        for (Gap = 0; Gap < Gaps; Gap++)
            ((struct cv_addr_gap *)(Stream + Offset + RecordSize))[Gap].cbRange = Gap + 1;
        Offset = Append(Stream, Offset, Kinds[Kind], RangeSize);
    }
    if (Cut)
        Size = Offset - Cut;
    else
        Size = Append(Stream, Offset, S_END, 4);
    Copy = malloc(Size);
    memcpy(Copy, Stream, Size);

    Local = ReadLocal(Copy, Size);
    HOST_CHECK(Local != NULL);
    if (Local)
    {
        HOST_CHECK(Local->u.var.kind == loc_cv_local_range);
        Info = (const struct cv_local_info *)Local->u.var.offset;
        while (Local->u.var.kind == loc_cv_local_range && *(const DWORD *)Info && Count <= Records)
        {
            HOST_CHECK(Info->kind == Kinds[Kind] && Info->ngaps == Gaps);
            for (Gap = 0; Gap < Info->ngaps && Gap < Gaps; Gap++)
                HOST_CHECK(Info->gaps[Gap].cbRange == Gap + 1);
            Info = (const struct cv_local_info *)((const char *)(Info + 1) + Info->ngaps * sizeof(struct cv_addr_gap));
            Count++;
        }
        HOST_CHECK_MSG(Count == Expected, "kind %#x, %u bytes: %u ranges, expected %u", Kinds[Kind], RangeSize, Count, Expected);
    }
    free(Copy);
    free(Stream);
}

int main(void)
{
    unsigned Kind, Size;

    for (Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
    {
        BOOL HasGaps = Kinds[Kind] != S_DEFRANGE_FRAMEPOINTER_REL_FULL_SCOPE;

        HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind], 0, 1, 0, 1));
        HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind], 0, 2, 0, 2));
        if (HasGaps)
        {
            HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind], 3, 1, 0, 1));
            HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind], 3, 2, 0, 2));
            HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind] + 2, 0, 1, 0, 0));
            HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind] + 2, 3, 1, 0, 0));
        }
        for (Size = 4; Size < Sizes[Kind]; Size += 4)
            HOST_CHECK_CASE(Ranges(Kind, Size, 0, 1, 0, 0));
        HOST_CHECK_CASE(Ranges(Kind, Sizes[Kind], 0, 1, 4, 0));
    }
    return HOST_CHECK_DONE();
}
