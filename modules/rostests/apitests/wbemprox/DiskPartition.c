/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the properties of Win32_DiskPartition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static
void
GetText(IWbemClassObject *Object, const WCHAR *Name, CIMTYPE Expected, WCHAR *Text)
{
    CIMTYPE Type = 0;
    VARIANT Value;
    HRESULT hr;

    Text[0] = 0;
    VariantInit(&Value);
    hr = WmiGet(Object, Name, &Value, &Type, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Name, hr);
    ok(Type == Expected, "%ls has type %ld\n", Name, Type);
    ok(V_VT(&Value) == VT_BSTR, "%ls has variant type %d\n", Name, V_VT(&Value));
    if (V_VT(&Value) == VT_BSTR)
        lstrcpynW(Text, V_BSTR(&Value), MAX_PATH);
    VariantClear(&Value);
}

START_TEST(DiskPartition)
{
    WCHAR Id[MAX_PATH], Text[MAX_PATH], Kind[MAX_PATH], Size[MAX_PATH], Blocks[MAX_PATH], Block[MAX_PATH];
    IEnumWbemClassObject *Partitions = NULL;
    IWbemServices *Services;
    IWbemClassObject *Partition;
    ULONG Count, Total = 0;
    BSTR Language, Query;
    HRESULT hr;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok(Services != NULL, "WmiConnect returned 0x%08lx\n", hr);
    if (!Services)
        return;
    Language = SysAllocString(L"WQL");
    Query = SysAllocString(L"SELECT * FROM Win32_DiskPartition");
    ok_hex(IWbemServices_ExecQuery(Services, Language, Query, WBEM_FLAG_FORWARD_ONLY, NULL, &Partitions), S_OK);
    while (Partitions && IEnumWbemClassObject_Next(Partitions, WBEM_INFINITE, 1, &Partition, &Count) == S_OK)
    {
        Total++;
        GetText(Partition, L"DeviceID", CIM_STRING, Id);
        ok(!wcsncmp(Id, L"Disk #", 6), "DeviceID is '%ls'\n", Id);
        GetText(Partition, L"Caption", CIM_STRING, Text);
        ok(!wcscmp(Text, Id), "Caption is '%ls', expected '%ls'\n", Text, Id);
        GetText(Partition, L"Name", CIM_STRING, Text);
        ok(!wcscmp(Text, Id), "Name is '%ls', expected '%ls'\n", Text, Id);
        GetText(Partition, L"Type", CIM_STRING, Kind);
        GetText(Partition, L"Description", CIM_STRING, Text);
        ok(!wcscmp(Text, Kind), "Description is '%ls', expected '%ls'\n", Text, Kind);
        GetText(Partition, L"Size", CIM_UINT64, Size);
        GetText(Partition, L"BlockSize", CIM_UINT64, Block);
        GetText(Partition, L"NumberOfBlocks", CIM_UINT64, Blocks);
        ok(_wcstoui64(Block, NULL, 10) >= 512, "BlockSize is '%ls'\n", Block);
        ok(_wcstoui64(Block, NULL, 10) * _wcstoui64(Blocks, NULL, 10) == _wcstoui64(Size, NULL, 10),
           "%ls blocks of %ls, size %ls\n", Blocks, Block, Size);
        IWbemClassObject_Release(Partition);
    }
    ok(Total != 0, "No partitions\n");
    if (Partitions)
        IEnumWbemClassObject_Release(Partitions);
    SysFreeString(Language);
    SysFreeString(Query);
    IWbemServices_Release(Services);
}
