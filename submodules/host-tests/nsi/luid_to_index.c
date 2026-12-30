/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that NSI LUID-to-index lookups query one interface without building a full NDIS row
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/nsi/nsi_reactos.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    return flags & HEAP_ZERO_MEMORY ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, PVOID p)
{
    free(p);
    return TRUE;
}

static unsigned FullGets, EntryLookups, Depth, DeviceOpens, RegistryReads;

DWORD getInterfaceEntryByIndex(DWORD index, MIB_IFROW *row)
{
    EntryLookups++;
    if (index != 7)
        return 1;
    row->dwIndex = 7;
    row->dwType = MIB_IF_TYPE_LOOPBACK;
    return 0;
}

NTSTATUS NTAPI NtOpenFile(PHANDLE file, ACCESS_MASK access, POBJECT_ATTRIBUTES attributes, PIO_STATUS_BLOCK iosb,
                          ULONG share, ULONG options)
{
    DeviceOpens++;
    return STATUS_UNSUCCESSFUL;
}

LSTATUS WINAPI RegGetValueW(HKEY key, PCWSTR path, PCWSTR value, DWORD flags, DWORD *type, void *data, DWORD *size)
{
    RegistryReads++;
    return ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY key, PCWSTR path, DWORD options, REGSAM access, HKEY *result)
{
    RegistryReads++;
    return ERROR_FILE_NOT_FOUND;
}

int WINAPI MultiByteToWideChar(UINT codepage, DWORD flags, PCSTR source, int bytes, PWSTR output, int capacity)
{
    assert(bytes == -1 && !*source && capacity > 0);
    output[0] = 0;
    return 1;
}

void enterInterfaceSnapshot(void)
{
    FullGets++;
    Depth++;
}

void leaveInterfaceSnapshot(void)
{
    assert(Depth == 1);
    Depth--;
}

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

    HOST_CHECK(LuidToIndex(make_luid(7, MIB_IF_TYPE_LOOPBACK), &Index) == ERROR_SUCCESS && Index == 7);
    HOST_CHECK(LuidToIndex(make_luid(7, 71), &Index) == ERROR_FILE_NOT_FOUND);
    HOST_CHECK(LuidToIndex(make_luid(5, 6), &Index) == ERROR_FILE_NOT_FOUND);
    HOST_CHECK(EntryLookups == 3);
    HOST_CHECK(FullGets == 0);
    HOST_CHECK(DeviceOpens == 0 && RegistryReads == 0);

    memset(&params, 0, sizeof(params));
    params.module = &NPI_MS_NDIS_MODULEID;
    params.table = NSI_NDIS_IFINFO_TABLE;
    params.key = &(NET_LUID){ .Value = make_luid(7, MIB_IF_TYPE_LOOPBACK).Value };
    params.key_size = sizeof(NET_LUID);
    params.param_type = NSI_PARAM_TYPE_STATIC;
    params.data = &Type;
    params.data_size = sizeof(Type);
    params.data_offset = FIELD_OFFSET(struct nsi_ndis_ifinfo_static, type);
    HOST_CHECK(nsi_reactos_get_parameter(&params) == ERROR_SUCCESS && Type == MIB_IF_TYPE_LOOPBACK);
    HOST_CHECK(FullGets == 1 && Depth == 0);
    puts("LUID to index resolves one interface without a full NDIS row");
    return HOST_CHECK_DONE();
}
