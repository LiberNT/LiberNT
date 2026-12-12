# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that NSI LUID-to-index lookups query one interface without building a full NDIS row
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "dll/win32/nsi/nsi_reactos.c").read_text()
first = source.index("DWORD nsi_reactos_get_parameter(")
get_parameter = source[first:source.index("struct nsi_notification\n{", first)]

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BYTE;
typedef uint32_t UINT, DWORD, ULONG;
typedef uintptr_t UINT_PTR;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_OUTOFMEMORY 14
#define ERROR_INVALID_PARAMETER 87
#define HEAP_ZERO_MEMORY 8
#define NSI_PARAM_TYPE_RW 0
#define NSI_PARAM_TYPE_DYNAMIC 1
#define NSI_PARAM_TYPE_STATIC 2
#define NSI_NDIS_IFINFO_TABLE 0
#define NSI_NDIS_INDEX_LUID_TABLE 2
#define FIELD_OFFSET(t, f) ((long)offsetof(t, f))
#define GetProcessHeap() NULL
#define HeapAlloc(h, f, n) calloc(1, (n))
#define HeapFree(h, f, p) free(p)
typedef union { uint64_t Value; struct { uint64_t Reserved:24, NetLuidIndex:24, IfType:16; } Info; } NET_LUID;
typedef struct { int Type; } NPI_MODULEID;
typedef struct { DWORD dwIndex, dwType; } MIB_IFROW;
static const NPI_MODULEID NPI_MS_NDIS_MODULEID = { 1 }, NPI_MS_IPV4_MODULEID = { 2 };
struct nsi_ndis_ifinfo_rw { BYTE pad[64]; };
struct nsi_ndis_ifinfo_dynamic { BYTE pad[64]; };
struct nsi_ndis_ifinfo_static { UINT if_index; BYTE descr[516]; UINT type; BYTE rest[64]; };
struct nsi_table { const NPI_MODULEID *module; UINT table; UINT sizes[4]; void *enumerate, *get; };
struct nsi_get_parameter_ex
{
    void *unknown[2];
    const NPI_MODULEID *module;
    UINT_PTR table;
    UINT first_arg, unknown2;
    const void *key;
    UINT key_size;
    UINT_PTR param_type;
    void *data;
    UINT data_size, data_offset;
};
struct nsi_get_all_parameters_ex
{
    void *unknown[2];
    const NPI_MODULEID *module;
    UINT_PTR table;
    UINT first_arg, unknown2;
    const void *key;
    UINT key_size;
    void *rw_data;
    UINT rw_size;
    void *dynamic_data;
    UINT dynamic_size;
    void *static_data;
    UINT static_size;
};
static const struct nsi_table Tables[] =
{
    { &NPI_MS_NDIS_MODULEID, NSI_NDIS_IFINFO_TABLE,
      { sizeof(NET_LUID), sizeof(struct nsi_ndis_ifinfo_rw), sizeof(struct nsi_ndis_ifinfo_dynamic),
        sizeof(struct nsi_ndis_ifinfo_static) } },
    { &NPI_MS_NDIS_MODULEID, NSI_NDIS_INDEX_LUID_TABLE, { sizeof(UINT), 0, 0, sizeof(NET_LUID) } },
};
static unsigned FullGets, EntryLookups;
static BOOL module_equal(const NPI_MODULEID *left, const NPI_MODULEID *right)
{
    return left->Type == right->Type;
}
static const struct nsi_table *find_table(const NPI_MODULEID *module, UINT table)
{
    unsigned i;

    for (i = 0; i < sizeof(Tables) / sizeof(Tables[0]); i++)
        if (Tables[i].table == table && module_equal(Tables[i].module, module)) return &Tables[i];
    return NULL;
}
static NET_LUID make_luid(UINT index, UINT type)
{
    NET_LUID luid;

    luid.Value = 0;
    luid.Info.NetLuidIndex = index;
    luid.Info.IfType = type;
    return luid;
}
static DWORD getInterfaceEntryByIndex(DWORD index, MIB_IFROW *row)
{
    EntryLookups++;
    if (index != 7)
        return 1;
    row->dwIndex = 7;
    row->dwType = 6;
    return 0;
}
static DWORD nsi_reactos_get_all(struct nsi_get_all_parameters_ex *params)
{
    const NET_LUID *luid = params->key;
    MIB_IFROW row;

    FullGets++;
    memset(&row, 0, sizeof(row));
    if (getInterfaceEntryByIndex(luid->Info.NetLuidIndex, &row) ||
        make_luid(luid->Info.NetLuidIndex, row.dwType).Value != luid->Value)
        return ERROR_FILE_NOT_FOUND;
    if (params->static_size)
    {
        struct nsi_ndis_ifinfo_static *stat = params->static_data;

        stat->if_index = luid->Info.NetLuidIndex;
        stat->type = row.dwType;
    }
    return ERROR_SUCCESS;
}
""" + get_parameter + r"""
static DWORD LuidToIndex(NET_LUID Luid, UINT *Index)
{
    struct nsi_get_parameter_ex params;

    memset(&params, 0, sizeof(params));
    params.module = &NPI_MS_NDIS_MODULEID;
    params.table = NSI_NDIS_IFINFO_TABLE;
    params.key = &Luid;
    params.key_size = sizeof(Luid);
    params.param_type = NSI_PARAM_TYPE_STATIC;
    params.data = Index;
    params.data_size = sizeof(*Index);
    params.data_offset = FIELD_OFFSET(struct nsi_ndis_ifinfo_static, if_index);
    return nsi_reactos_get_parameter(&params);
}

int main(void)
{
    struct nsi_get_parameter_ex params;
    UINT Index = 0, Type = 0;

    assert(LuidToIndex(make_luid(7, 6), &Index) == ERROR_SUCCESS && Index == 7);
    assert(LuidToIndex(make_luid(7, 71), &Index) == ERROR_FILE_NOT_FOUND);
    assert(LuidToIndex(make_luid(5, 6), &Index) == ERROR_FILE_NOT_FOUND);
    assert(EntryLookups == 3);
    assert(FullGets == 0);

    memset(&params, 0, sizeof(params));
    params.module = &NPI_MS_NDIS_MODULEID;
    params.table = NSI_NDIS_IFINFO_TABLE;
    params.key = &(NET_LUID){ .Value = make_luid(7, 6).Value };
    params.key_size = sizeof(NET_LUID);
    params.param_type = NSI_PARAM_TYPE_STATIC;
    params.data = &Type;
    params.data_size = sizeof(Type);
    params.data_offset = FIELD_OFFSET(struct nsi_ndis_ifinfo_static, type);
    assert(nsi_reactos_get_parameter(&params) == ERROR_SUCCESS && Type == 6);
    assert(FullGets == 1);
    puts("LUID to index resolves one interface without a full NDIS row");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "luid-to-index"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-missing-field-initializers",
                    "-Wno-sign-compare", "-x", "c", "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
