/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The text of an object holds every value whole and leaves no memory behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <initguid.h>
#include <stdlib.h>
#include <windef.h>

static LONG Blocks;

static WCHAR *CountedCopy(const WCHAR *Text)
{
    SIZE_T Length = 0;
    WCHAR *Copy;

    while (Text[Length])
        Length++;
    Copy = malloc((Length + 1) * sizeof(*Copy));
    memcpy(Copy, Text, (Length + 1) * sizeof(*Copy));
    Blocks++;
    return Copy;
}

static void CountedFree(void *Block)
{
    if (Block)
        Blocks--;
    free(Block);
}

#define _wcsdup CountedCopy
#define free CountedFree
#include "dll/win32/wbemprox/wmiobject.c"
#undef free
#include <hostcheck.h>

BSTR WINAPI SysAllocString(const OLECHAR *Text)
{
    WCHAR *Copy = CountedCopy(Text);

    Blocks--;
    return Copy;
}

void WINAPI SysFreeString(BSTR Text)
{
    free(Text);
}

HRESULT WINAPI VariantChangeType(VARIANTARG *Target, const VARIANTARG *Source, USHORT Flags, VARTYPE Type)
{
    V_VT(Target) = VT_BSTR;
    V_BSTR(Target) = SysAllocString(V_BSTR(Source));
    return S_OK;
}

HRESULT WINAPI VariantClear(VARIANTARG *Value)
{
    SysFreeString(V_BSTR(Value));
    return S_OK;
}

void WINAPI VariantInit(VARIANTARG *Value)
{
    V_VT(Value) = VT_EMPTY;
}

int main(void)
{
    WMI_OBJECT Object = { .IWbemClassObject_iface = { &WmiObjectVtbl }, .Refs = 1, .Genus = WBEM_GENUS_CLASS, .Class = L"Sample" };
    static const WCHAR Head[] = L"instance of Sample\n{\n\tName = \"";
    static const WCHAR Tail[] = L"\";\n};\n";
    WMI_PROPERTY Property = { .Name = L"Name", .Type = CIM_STRING };
    WCHAR Value[700];
    BSTR Text = NULL;
    HRESULT Status;
    ULONG Index;

    Status = IWbemClassObject_GetObjectText(&Object.IWbemClassObject_iface, 0, NULL);
    HOST_CHECK_MSG(Status == WBEM_E_INVALID_PARAMETER, "result %#x", (unsigned)Status);
    HOST_CHECK_MSG(Blocks == 0, "%d blocks are left after a refused call", (int)Blocks);

    Blocks = 0;
    Status = IWbemClassObject_GetObjectText(&Object.IWbemClassObject_iface, 0, &Text);
    HOST_CHECK_MSG(Status == S_OK, "result %#x", (unsigned)Status);
    HOST_CHECK_MSG(Text && !wcscmp(Text, L"class Sample\n{\n};\n"), "the class has another text");
    HOST_CHECK_MSG(Blocks == 0, "%d blocks are left after the text was made", (int)Blocks);
    SysFreeString(Text);

    for (Index = 0; Index < ARRAYSIZE(Value) - 1; Index++)
        Value[Index] = L'k';
    Value[Index] = 0;
    V_VT(&Property.Value) = VT_BSTR;
    V_BSTR(&Property.Value) = Value;
    Object.Genus = WBEM_GENUS_INSTANCE;
    Object.PropertyCount = 1;
    Object.Properties = &Property;
    Text = NULL;
    Status = IWbemClassObject_GetObjectText(&Object.IWbemClassObject_iface, 0, &Text);
    HOST_CHECK_MSG(Status == S_OK, "result %#x", (unsigned)Status);
    HOST_CHECK_MSG(Text && !wcsncmp(Text, Head, ARRAYSIZE(Head) - 1), "the instance has another start");
    HOST_CHECK_MSG(Text && wcslen(Text) == ARRAYSIZE(Head) + ARRAYSIZE(Value) + ARRAYSIZE(Tail) - 3,
                   "the text of a long value has %u characters", Text ? (unsigned)wcslen(Text) : 0);
    HOST_CHECK_MSG(Text && wcsstr(Text, Tail), "the long value does not end");
    HOST_CHECK_MSG(Blocks == 0, "%d blocks are left after the text was made", (int)Blocks);
    SysFreeString(Text);
    return HOST_CHECK_DONE();
}
