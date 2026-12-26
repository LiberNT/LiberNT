/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for the std::locale::id objects exported by msvcp140
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

typedef size_t (__fastcall *PLOCALE_ID_OPERATOR)(void *This, void *Unused);

static const char *FacetIdNames[] =
{
    "?id@?$messages@D@std@@2V0locale@2@A",
    "?id@?$messages@G@std@@2V0locale@2@A",
    "?id@?$messages@_W@std@@2V0locale@2@A",
    "?id@?$moneypunct@D$0A@@std@@2V0locale@2@A",
    "?id@?$moneypunct@D$00@std@@2V0locale@2@A",
    "?id@?$moneypunct@_W$0A@@std@@2V0locale@2@A",
    "?id@?$moneypunct@_W$00@std@@2V0locale@2@A",
    "?id@?$money_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_get@_WV?$istreambuf_iterator@_WU?$char_traits@_W@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@_WV?$ostreambuf_iterator@_WU?$char_traits@_W@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_get@GV?$istreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$money_put@GV?$ostreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
    "?id@?$moneypunct@G$00@std@@2V0locale@2@A",
    "?id@?$moneypunct@G$0A@@std@@2V0locale@2@A",
    "?id@?$time_get@GV?$istreambuf_iterator@GU?$char_traits@G@std@@@std@@@std@@2V0locale@2@A",
};

static const char NumpunctIdName[] = "?id@?$numpunct@D@std@@2V0locale@2@A";

static BOOL IsWritableData(HMODULE Module, const void *Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!VirtualQuery(Address, &Info, sizeof(Info)))
        return FALSE;
    if (Info.AllocationBase != (PVOID)Module)
        return FALSE;
    return (Info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0;
}

static size_t *GetLocaleId(HMODULE Module, const char *Name)
{
    size_t *Id = (size_t *)GetProcAddress(Module, Name);
    BOOL Writable;

    ok(Id != NULL, "%s is not exported\n", Name);
    if (!Id)
        return NULL;

    Writable = IsWritableData(Module, Id);
    ok(Writable, "%s is not writable data of the module\n", Name);
    return Writable ? Id : NULL;
}

START_TEST(LocaleIds)
{
    HMODULE Module;
    PLOCALE_ID_OPERATOR IdOperator;
    size_t *NumpunctId;
    size_t *FacetIds[ARRAYSIZE(FacetIdNames)];
    size_t Values[ARRAYSIZE(FacetIdNames)];
    size_t NumpunctValue;
    ULONG i, j;

    Module = LoadLibraryW(L"msvcp140.dll");
    ok(Module != NULL, "LoadLibraryW(msvcp140.dll) failed, error %lu\n", GetLastError());
    if (!Module)
        return;

    IdOperator = (PLOCALE_ID_OPERATOR)GetProcAddress(Module,
        sizeof(void *) == 8 ? "??Bid@locale@std@@QEAA_KXZ" : "??Bid@locale@std@@QAEIXZ");
    ok(IdOperator != NULL, "locale::id::operator size_t is not exported\n");

    NumpunctId = GetLocaleId(Module, NumpunctIdName);
    for (i = 0; i < ARRAYSIZE(FacetIdNames); i++)
        FacetIds[i] = GetLocaleId(Module, FacetIdNames[i]);

    if (!IdOperator || !NumpunctId)
    {
        FreeLibrary(Module);
        return;
    }

    NumpunctValue = IdOperator(NumpunctId, NULL);
    ok(NumpunctValue != 0, "numpunct<char>::id is 0\n");

    for (i = 0; i < ARRAYSIZE(FacetIdNames); i++)
    {
        Values[i] = 0;
        if (!FacetIds[i])
            continue;

        Values[i] = IdOperator(FacetIds[i], NULL);
        ok(Values[i] != 0, "%s: id is 0\n", FacetIdNames[i]);
        ok(*FacetIds[i] == Values[i], "%s: stored %Iu, returned %Iu\n", FacetIdNames[i], *FacetIds[i], Values[i]);
        ok(IdOperator(FacetIds[i], NULL) == Values[i], "%s: id changed on the second call\n", FacetIdNames[i]);
        ok(Values[i] != NumpunctValue, "%s: id %Iu is the numpunct<char> id\n", FacetIdNames[i], Values[i]);
    }

    for (i = 0; i < ARRAYSIZE(FacetIdNames); i++)
    {
        for (j = i + 1; j < ARRAYSIZE(FacetIdNames); j++)
        {
            if (Values[i] && Values[j])
                ok(Values[i] != Values[j], "%s and %s share id %Iu\n", FacetIdNames[i], FacetIdNames[j], Values[i]);
        }
    }

    FreeLibrary(Module);
}
