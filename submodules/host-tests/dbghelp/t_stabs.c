/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Types, names and nesting read from stabs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include "dll/win32/dbghelp/stabs.c"
#include "dbghelphost.h"

unsigned dbghelp_options = SYMOPT_LOAD_LINES;

DWORD WINAPI SymGetOptions(void)
{
    return dbghelp_options;
}

BOOL module_init_pair(struct module_pair *Pair, HANDLE Process, DWORD64 Address)
{
    (void)Pair; (void)Process; (void)Address;
    return FALSE;
}

#define MAX_STABS 512

static struct cpu Cpu = { .word_size = sizeof(ULONG_PTR), .frame_regno = CV_REG_EBP };
static struct process Process;
static struct module Module;
static struct stab_nlist Stabs[MAX_STABS];
static unsigned StabCount;
static char Strings[0x40000];
static unsigned StringSize;

static void Reset(void)
{
    memset(&Module, 0, sizeof(Module));
    Module.process = &Process;
    Module.type = DMT_PE;
    Module.cpu = &Cpu;
    pool_init(&Module.pool, 65536);
    vector_init(&Module.vsymt, sizeof(symref_t), 0);
    vector_init(&Module.vcustom_symt, sizeof(symref_t), 0);
    hash_table_init(&Module.pool, &Module.ht_symbols, 64);
    hash_table_init(&Module.pool, &Module.ht_types, 64);
    wine_rb_init(&Module.sources_offsets_tree, source_rb_compare);
    Module.top = symt_new_module(&Module);
    StabCount = 0;
    Strings[0] = 0;
    StringSize = 1;
}

static void Add(unsigned char Type, const char *String, unsigned Value)
{
    unsigned Length = strlen(String) + 1;

    Stabs[StabCount].n_strx = Length == 1 ? 0 : StringSize;
    Stabs[StabCount].n_type = Type;
    Stabs[StabCount].n_other = 0;
    Stabs[StabCount].n_desc = 1;
    Stabs[StabCount].n_value = Value;
    StabCount++;
    if (Length > 1)
    {
        memcpy(Strings + StringSize, String, Length);
        StringSize += Length;
    }
}

static BOOL ParseSize(unsigned Size)
{
    char *StabCopy = malloc(StabCount * sizeof(Stabs[0]));
    char *StringCopy = malloc(Size);
    BOOL Parsed;

    memcpy(StabCopy, Stabs, StabCount * sizeof(Stabs[0]));
    memcpy(StringCopy, Strings, Size);
    Parsed = stabs_parse(&Module, 0x400000, StabCopy, StabCount, sizeof(Stabs[0]), StringCopy, Size, NULL, NULL);
    free(StabCopy);
    free(StringCopy);
    return Parsed;
}

static BOOL Parse(void)
{
    return ParseSize(StringSize);
}

static struct symt_udt *FindStruct(const char *Name)
{
    struct hash_table_iter Iterator;
    struct symt_ht *Symbol;
    void *Entry;

    hash_table_iter_init(&Module.ht_types, &Iterator, Name);
    while ((Entry = hash_table_iter_up(&Iterator)))
    {
        Symbol = CONTAINING_RECORD(Entry, struct symt_ht, hash_elt);
        if (Symbol->symt.tag == SymTagUDT && !strcmp(Symbol->hash_elt.name, Name))
            return (struct symt_udt *)Symbol;
    }
    return NULL;
}

static struct symt_data *Member(struct symt_udt *Struct, unsigned Index)
{
    return *(struct symt_data **)vector_at(&Struct->vchildren, Index);
}

static void AddBasics(void)
{
    Add(N_SO, "test.c", 0);
    Add(N_LSYM, "int:t(0,1)=r(0,1);-2147483648;2147483647;", 0);
}

static void CheckPair(void)
{
    struct symt_udt *Struct = FindStruct("pair");

    HOST_CHECK(Struct != NULL);
    if (!Struct)
        return;
    HOST_CHECK(Struct->size == 8);
    HOST_CHECK(vector_length(&Struct->vchildren) == 2);
    HOST_CHECK(!strcmp(Member(Struct, 0)->hash_elt.name, "a"));
    HOST_CHECK(!strcmp(Member(Struct, 1)->hash_elt.name, "b"));
    HOST_CHECK(Member(Struct, 1)->u.member.offset == 32);
}

static void ValidTypes(void)
{
    Reset();
    AddBasics();
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    HOST_CHECK(Parse());
    CheckPair();
}

static void InheritedName(unsigned Length)
{
    static const char Prefix[] = "__inherited_class_";
    char Name[4096], Stab[8192];
    struct symt_udt *Struct;

    memset(Name, 'n', Length);
    Name[Length] = 0;
    Reset();
    AddBasics();
    snprintf(Stab, sizeof(Stab), "%s:T(0,3)=s4a:(0,1),0,32;;", Name);
    Add(N_LSYM, Stab, 0);
    Add(N_LSYM, "derived:T(0,4)=s8!1,020,(0,3);b:(0,1),32,32;;", 0);
    HOST_CHECK(Parse());
    Struct = FindStruct("derived");
    HOST_CHECK(Struct != NULL && vector_length(&Struct->vchildren) == 2);
    if (!Struct || vector_length(&Struct->vchildren) != 2)
        return;
    HOST_CHECK(strlen(Member(Struct, 0)->hash_elt.name) == sizeof(Prefix) - 1 + Length);
    HOST_CHECK(!strncmp(Member(Struct, 0)->hash_elt.name, Prefix, sizeof(Prefix) - 1));
    HOST_CHECK(!strcmp(Member(Struct, 0)->hash_elt.name + sizeof(Prefix) - 1, Name));
}

static void TypeNumber(const char *Number)
{
    static const char *const Forms[] = { "x:t%s=*(0,1)", "x:T%s=s4a:(0,1),0,32;;", "x:t%s=r(0,1);0;127;", "x:G%s", "x:t(0,7)=*%s" };
    char Stab[256];
    unsigned Index;

    for (Index = 0; Index < ARRAYSIZE(Forms); Index++)
    {
        Reset();
        AddBasics();
        snprintf(Stab, sizeof(Stab), Forms[Index], Number);
        Add(N_GSYM, Stab, 0x1000);
        Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
        HOST_CHECK(Parse());
        CheckPair();
    }
}

static void NameLengthCase(unsigned Length, BOOL Kept)
{
    char *Stab = malloc(Length + 16);
    struct hash_table_iter Iterator;
    unsigned Found = 0;
    void *Entry;

    memset(Stab, 'n', Length);
    strcpy(Stab + Length, ":G(0,1)");
    Reset();
    AddBasics();
    Add(N_GSYM, Stab, 0x1000);
    HOST_CHECK(Parse());
    Stab[Length] = 0;
    hash_table_iter_init(&Module.ht_symbols, &Iterator, Stab);
    while ((Entry = hash_table_iter_up(&Iterator)))
        Found += !strcmp(CONTAINING_RECORD(Entry, struct symt_ht, hash_elt)->hash_elt.name, Stab);
    HOST_CHECK_MSG(Found == (Kept ? 1 : 0), "name of %u characters found %u times", Length, Found);
    free(Stab);
}

static void CopyName(unsigned Length)
{
    char *Target = malloc(16), Source[64];
    BOOL Fits;

    memset(Source, 'c', sizeof(Source));
    strcpy(Source + Length, ":t1");
    Fits = stab_strcpy(Target, 16, Source);
    HOST_CHECK(!!Fits == (Length < 16));
    HOST_CHECK(strlen(Target) == min(Length, 15));
    free(Target);
}

static void Nesting(unsigned Depth)
{
    char Name[32];
    unsigned Index;

    Reset();
    AddBasics();
    for (Index = 0; Index < Depth; Index++)
    {
        snprintf(Name, sizeof(Name), "level%u.h", Index);
        Add(N_BINCL, Name, Index);
    }
    for (Index = 0; Index < Depth; Index++)
        Add(N_EINCL, "", 0);
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    HOST_CHECK(Parse());
    CheckPair();
}

static void UnbalancedRecords(void)
{
    unsigned Index;

    Reset();
    Add(N_SLINE, "", 0);
    for (Index = 0; Index < 40; Index++)
        Add(N_EINCL, "", 0);
    Add(N_BINCL, "a.h", 1);
    AddBasics();
    Add(N_FUN, "f:F(0,1)", 0x1000);
    Add(N_RBRAC, "", 4);
    Add(N_LBRAC, "", 4);
    Add(N_RSYM, "noType", 0);
    Add(N_SO, "", 0);
    Add(N_SO, "other.c", 0);
    Add(N_LSYM, "int:t(0,1)=r(0,1);-2147483648;2147483647;", 0);
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    HOST_CHECK(Parse());
    CheckPair();
}

static void StringOffsets(void)
{
    Reset();
    AddBasics();
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    Add(N_UNDF, "", 0x80000000);
    Add(N_UNDF, "", 0);
    Add(N_GSYM, "lost:G(0,1)", 0);
    HOST_CHECK(Parse());
    CheckPair();

    Reset();
    AddBasics();
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    Add(N_GSYM, "unterminated:G(0,1)", 0);
    HOST_CHECK(ParseSize(StringSize - 1));
    CheckPair();
    Reset();
    AddBasics();
    Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
    Stabs[StabCount].n_strx = StringSize;
    Stabs[StabCount++].n_type = N_GSYM;
    HOST_CHECK(Parse());
    CheckPair();
}

static void CutStrings(void)
{
    static const char *const Full[] =
    {
        "pair:T(0,5)=s8a:(0,1),0,32;b:(0,1),32,32;;", "derived:T(0,6)=s8!1,020,(0,1);b:(0,1),32,32;;",
        "c:T(0,7)=s4m::(0,8)=##(0,1);:_ZN1c1mEv;2A.;;", "e:T(0,9)=ered:0,blue:1,;", "f:t(0,10)=xsfoo:",
        "a:t(0,11)=ar(0,1);0;3;(0,1)", "m:t(0,12)=#(0,1),(0,1),(0,1);", "p:T(0,13)=s4/0a:/1(0,1),0,32;;"
    };
    char Stab[128];
    unsigned Index, Length;

    for (Index = 0; Index < ARRAYSIZE(Full); Index++)
    {
        for (Length = 0; Length <= strlen(Full[Index]); Length++)
        {
            memcpy(Stab, Full[Index], Length);
            Stab[Length] = 0;
            Reset();
            AddBasics();
            Add(N_GSYM, Stab, 0x1000);
            Add(N_LSYM, "pair:T(0,2)=s8a:(0,1),0,32;b:(0,1),32,32;;", 0);
            HOST_CHECK(Parse());
            {
                char *Copy = strdup(Stab);

                stabs_parse_typedef(&Module, Copy, "cut");
                free(Copy);
            }
        }
    }
}

int main(void)
{
    static const char *const Numbers[] =
    {
        "(0,-5)", "(0,-2147483647)", "(-1,1)", "(-4,1)", "(5,1)", "(5119,1)", "(6000,1)", "(0,536870913)",
        "(0,1073741825)", "(0,2147483647)", "(0,", "(0", "("
    };
    static const unsigned Depths[] = { 1, 31, 32, 33, 100 };
    unsigned Index;

    HOST_CHECK_CASE(ValidTypes());
    HOST_CHECK_CASE(InheritedName(12));
    HOST_CHECK_CASE(InheritedName(237));
    HOST_CHECK_CASE(InheritedName(238));
    HOST_CHECK_CASE(InheritedName(3000));
    for (Index = 0; Index < ARRAYSIZE(Numbers); Index++)
        HOST_CHECK_CASE(TypeNumber(Numbers[Index]));
    HOST_CHECK_CASE(NameLengthCase(100, TRUE));
    HOST_CHECK_CASE(NameLengthCase(4095, TRUE));
    HOST_CHECK_CASE(NameLengthCase(4096, FALSE));
    HOST_CHECK_CASE(NameLengthCase(9000, FALSE));
    for (Index = 13; Index < 19; Index++)
        HOST_CHECK_CASE(CopyName(Index));
    for (Index = 0; Index < ARRAYSIZE(Depths); Index++)
        HOST_CHECK_CASE(Nesting(Depths[Index]));
    HOST_CHECK_CASE(UnbalancedRecords());
    HOST_CHECK_CASE(StringOffsets());
    HOST_CHECK_CASE(CutStrings());
    return HOST_CHECK_DONE();
}
