/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An array indexed by an enumeration has the bounds its enumerators give
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/dbghelp/dwarf.c"
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Name) struct unused_channel
#include "dll/win32/dbghelp/storage.c"
#include <hostcheck.h>

static struct module Module;
static dwarf2_parse_module_context_t ModuleContext;
static dwarf2_parse_context_t UnitContext;
static int ArrayStart;
static DWORD ArrayCount;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line,
                const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    return malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Block, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    return realloc(Block, Bytes);
}

struct symt_basic *symt_get_basic(enum BasicType Type, unsigned Size)
{
    static struct symt_basic Basic[32];

    Basic[Type].symt.tag = SymTagBaseType;
    Basic[Type].bt = Type;
    Basic[Type].size = Size;
    return &Basic[Type];
}

struct symt_enum *symt_new_enum(struct module *Owner, const char *Name, struct symt *BaseType)
{
    struct symt_enum *Enum = calloc(1, sizeof(*Enum));

    (void)Owner; (void)Name;
    Enum->symt.tag = SymTagEnum;
    Enum->base_type = BaseType;
    vector_init(&Enum->vchildren, sizeof(struct symt *), 0);
    return Enum;
}

BOOL symt_add_enum_element(struct module *Owner, struct symt_enum *Enum, const char *Name, const VARIANT *Value)
{
    struct symt_data *Element = calloc(1, sizeof(*Element));
    VARIANT Stored;

    (void)Name;
    /* Only the member the type names has a value */
    memset(&Stored, 0xa5, sizeof(Stored));
    V_VT(&Stored) = V_VT(Value);
    switch (V_VT(Value))
    {
    case VT_I2: V_I2(&Stored) = V_I2(Value); break;
    case VT_I4: V_I4(&Stored) = V_I4(Value); break;
    case VT_I8: V_I8(&Stored) = V_I8(Value); break;
    case VT_UI1: V_UI1(&Stored) = V_UI1(Value); break;
    case VT_UI2: V_UI2(&Stored) = V_UI2(Value); break;
    case VT_UI4: V_UI4(&Stored) = V_UI4(Value); break;
    }
    Element->symt.tag = SymTagData;
    Element->u.value = Stored;
    *(struct symt **)vector_add(&Enum->vchildren, &Owner->pool) = &Element->symt;
    return TRUE;
}

struct symt_array *symt_new_array(struct module *Owner, int Start, DWORD Count, struct symt *Base, struct symt *Index)
{
    struct symt_array *Array = calloc(1, sizeof(*Array));

    (void)Owner;
    ArrayStart = Start;
    ArrayCount = Count;
    Array->symt.tag = SymTagArrayType;
    Array->base_type = Base;
    Array->index_type = Index;
    return Array;
}

static dwarf2_abbrev_entry_attr_t ValueAttribute = { DW_AT_const_value, DW_FORM_sdata, NULL };
static dwarf2_abbrev_entry_attr_t NameAttribute = { DW_AT_name, DW_FORM_string, &ValueAttribute };
static dwarf2_abbrev_entry_attr_t CountAttribute = { DW_AT_count, DW_FORM_sdata, NULL };
static const dwarf2_abbrev_entry_t ArrayAbbrev = { .tag = DW_TAG_array_type, .have_child = 1 };
static const dwarf2_abbrev_entry_t EnumAbbrev = { .tag = DW_TAG_enumeration_type, .have_child = 1 };
static const dwarf2_abbrev_entry_t EnumeratorAbbrev = { .tag = DW_TAG_enumerator, .attrs = &NameAttribute };
static const dwarf2_abbrev_entry_t RangeAbbrev = { .tag = DW_TAG_subrange_type, .attrs = &CountAttribute };
static const dwarf2_abbrev_entry_t OtherAbbrev = { .tag = DW_TAG_variable };

static dwarf2_debug_info_t *NewEntry(const dwarf2_abbrev_entry_t *Abbrev, dwarf2_debug_info_t *Parent)
{
    dwarf2_debug_info_t *Entry = calloc(1, sizeof(*Entry));

    Entry->abbrev = Abbrev;
    Entry->unit_ctx = &UnitContext;
    Entry->parent = Parent;
    vector_init(&Entry->children, sizeof(dwarf2_debug_info_t *), 16);
    if (Parent)
        *(dwarf2_debug_info_t **)vector_add(&Parent->children, &Module.pool) = Entry;
    return Entry;
}

static const unsigned char *Signed(LONG64 Value)
{
    unsigned char *Data = calloc(1, 16);
    ULONG Index;

    for (Index = 0; Index < 9; Index++, Value >>= 7)
        Data[Index] = (unsigned char)((Value & 0x7f) | 0x80);
    Data[Index] = (unsigned char)(Value & 0x7f);
    return Data;
}

static VOID CheckEnum(const LONG64 *Values, ULONG Count, int Start, DWORD Elements)
{
    dwarf2_debug_info_t *Array = NewEntry(&ArrayAbbrev, NULL), *Enum = NewEntry(&EnumAbbrev, Array), *Enumerator;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        Enumerator = NewEntry(&EnumeratorAbbrev, Enum);
        Enumerator->data = calloc(2, sizeof(*Enumerator->data));
        Enumerator->data[0] = (const unsigned char *)"name";
        Enumerator->data[1] = Signed(Values[Index]);
    }
    ArrayStart = 0x55555555;
    ArrayCount = 0x55555555;
    HOST_CHECK(dwarf2_parse_array_type(Array) != NULL);
    HOST_CHECK_MSG(ArrayStart == Start && ArrayCount == Elements, "starts at %d with %u elements, expected %d with %u", ArrayStart,
                   ArrayCount, Start, Elements);
}

int main(void)
{
    static const LONG64 FromZero[] = { 0, 1, 2 }, FromTwo[] = { 5, 2, 3 }, Negative[] = { -2, 0, 4 }, Wide[] = { 70000, 70009 }, One[] = { 7 };
    dwarf2_debug_info_t *Array, *Range;

    ModuleContext.module = &Module;
    UnitContext.module_ctx = &ModuleContext;

    CheckEnum(FromZero, ARRAY_SIZE(FromZero), 0, 3);
    CheckEnum(FromTwo, ARRAY_SIZE(FromTwo), 2, 4);
    CheckEnum(Negative, ARRAY_SIZE(Negative), -2, 7);
    CheckEnum(Wide, ARRAY_SIZE(Wide), 70000, 10);
    CheckEnum(One, ARRAY_SIZE(One), 7, 1);
    CheckEnum(NULL, 0, 0, 0);

    Array = NewEntry(&ArrayAbbrev, NULL);
    Range = NewEntry(&RangeAbbrev, Array);
    Range->data = calloc(1, sizeof(*Range->data));
    Range->data[0] = Signed(12);
    HOST_CHECK(dwarf2_parse_array_type(Array) != NULL);
    HOST_CHECK(ArrayStart == 0 && ArrayCount == 12);

    Array = NewEntry(&ArrayAbbrev, NULL);
    NewEntry(&OtherAbbrev, Array);
    HOST_CHECK(dwarf2_parse_array_type(Array) != NULL);
    HOST_CHECK_MSG(ArrayStart == 0 && ArrayCount == 0, "no index type: starts at %d with %u elements", ArrayStart, ArrayCount);
    return HOST_CHECK_DONE();
}
