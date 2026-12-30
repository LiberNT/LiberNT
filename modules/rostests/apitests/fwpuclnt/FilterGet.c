/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for FwpmFilterGetByKey0 and FwpmFilterGetById0
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <rpc.h>
#include <fwpmu.h>
#include <pseh/pseh2.h>

static const GUID ProviderKey = { 0x6c1b0e61, 0x3f0d, 0x4a2e, { 0x9d, 0x31, 0x5e, 0x2a, 0x01, 0x00, 0x00, 0x01 } };
static const GUID SubLayerKey = { 0x6c1b0e61, 0x3f0d, 0x4a2e, { 0x9d, 0x31, 0x5e, 0x2a, 0x01, 0x00, 0x00, 0x02 } };
static const GUID Filter1Key = { 0x6c1b0e61, 0x3f0d, 0x4a2e, { 0x9d, 0x31, 0x5e, 0x2a, 0x01, 0x00, 0x00, 0x10 } };
static const GUID Filter2Key = { 0x6c1b0e61, 0x3f0d, 0x4a2e, { 0x9d, 0x31, 0x5e, 0x2a, 0x01, 0x00, 0x00, 0x11 } };
static const GUID Filter3Key = { 0x6c1b0e61, 0x3f0d, 0x4a2e, { 0x9d, 0x31, 0x5e, 0x2a, 0x01, 0x00, 0x00, 0x12 } };

static VOID AddObjects(HANDLE Engine, UINT64 *Ids)
{
    static BYTE ProviderData[2049] = { 0xaa, 0xbb, 0xcc, 0xdd };
    FWPM_FILTER_CONDITION0 Conditions[3];
    FWP_RANGE0 Ports = { 0 };
    FWPM_PROVIDER0 Provider = { 0 };
    FWPM_SUBLAYER0 SubLayer = { 0 };
    FWPM_FILTER0 Filter;
    UINT64 Weight = 0x1234;

    Provider.providerKey = ProviderKey;
    Provider.displayData.name = L"LiberNT filter query provider";
    ok(FwpmProviderAdd0(Engine, &Provider, NULL) == ERROR_SUCCESS, "provider\n");
    SubLayer.subLayerKey = SubLayerKey;
    SubLayer.displayData.name = L"LiberNT filter query sublayer";
    SubLayer.providerKey = (GUID *)&ProviderKey;
    SubLayer.weight = 0x100;
    ok(FwpmSubLayerAdd0(Engine, &SubLayer, NULL) == ERROR_SUCCESS, "sublayer\n");

    Conditions[0].fieldKey = FWPM_CONDITION_IP_REMOTE_PORT;
    Conditions[0].matchType = FWP_MATCH_EQUAL;
    Conditions[0].conditionValue.type = FWP_UINT16;
    Conditions[0].conditionValue.uint16 = 1234;
    Conditions[1].fieldKey = FWPM_CONDITION_IP_PROTOCOL;
    Conditions[1].matchType = FWP_MATCH_EQUAL;
    Conditions[1].conditionValue.type = FWP_UINT8;
    Conditions[1].conditionValue.uint8 = IPPROTO_TCP;
    Ports.valueLow.type = Ports.valueHigh.type = FWP_UINT16;
    Ports.valueLow.uint16 = 2000;
    Ports.valueHigh.uint16 = 4000;
    Conditions[2].fieldKey = FWPM_CONDITION_IP_LOCAL_PORT;
    Conditions[2].matchType = FWP_MATCH_RANGE;
    Conditions[2].conditionValue.type = FWP_RANGE_TYPE;
    Conditions[2].conditionValue.rangeValue = &Ports;
    ProviderData[sizeof(ProviderData) - 1] = 0xfe;

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.filterKey = Filter1Key;
    Filter.displayData.name = L"F1";
    Filter.displayData.description = L"first";
    Filter.providerKey = (GUID *)&ProviderKey;
    Filter.providerData.size = sizeof(ProviderData);
    Filter.providerData.data = ProviderData;
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Filter.subLayerKey = SubLayerKey;
    Filter.weight.type = FWP_UINT8;
    Filter.weight.uint8 = 5;
    Filter.numFilterConditions = 1;
    Filter.filterCondition = Conditions;
    Filter.action.type = FWP_ACTION_BLOCK;
    ok(FwpmFilterAdd0(Engine, &Filter, NULL, &Ids[0]) == ERROR_SUCCESS, "filter 1\n");

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.filterKey = Filter2Key;
    Filter.displayData.name = L"F2";
    Filter.providerKey = (GUID *)&ProviderKey;
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Filter.subLayerKey = SubLayerKey;
    Filter.weight.type = FWP_EMPTY;
    Filter.action.type = FWP_ACTION_PERMIT;
    ok(FwpmFilterAdd0(Engine, &Filter, NULL, &Ids[1]) == ERROR_SUCCESS, "filter 2\n");

    ZeroMemory(&Filter, sizeof(Filter));
    Filter.filterKey = Filter3Key;
    Filter.displayData.name = L"F3";
    Filter.providerKey = (GUID *)&ProviderKey;
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Filter.subLayerKey = SubLayerKey;
    Filter.weight.type = FWP_UINT64;
    Filter.weight.uint64 = &Weight;
    Filter.flags = FWPM_FILTER_FLAG_CLEAR_ACTION_RIGHT;
    Filter.numFilterConditions = ARRAYSIZE(Conditions);
    Filter.filterCondition = Conditions;
    Filter.action.type = FWP_ACTION_BLOCK;
    ok(FwpmFilterAdd0(Engine, &Filter, NULL, &Ids[2]) == ERROR_SUCCESS, "filter 3\n");
}

static BOOL CheckLayout(FWPM_FILTER0 **Result, UINT64 Id)
{
    FWPM_FILTER0 *Filter = *Result;
    BOOL Valid;

    if (!Filter)
        return FALSE;
    /* Check the fixed fields before following any of the returned pointers. */
    Valid = Filter->filterId == Id && IsEqualGUID(&Filter->layerKey, &FWPM_LAYER_ALE_AUTH_CONNECT_V4);
    ok(Valid, "Unexpected filter layout for ID %I64u, got ID %I64u\n", Id, Filter->filterId);
    if (!Valid)
        FwpmFreeMemory0((void **)Result);
    return Valid;
}

static VOID CheckCommon(const FWPM_FILTER0 *Filter, const GUID *Key, PCWSTR Name, UINT64 Id)
{
    ok(IsEqualGUID(&Filter->filterKey, Key), "%ls: key\n", Name);
    ok(Filter->displayData.name && !wcscmp(Filter->displayData.name, Name), "%ls: name %ls\n", Name,
       Filter->displayData.name);
    ok(Filter->providerKey && IsEqualGUID(Filter->providerKey, &ProviderKey), "%ls: provider %p\n", Name,
       Filter->providerKey);
    ok(IsEqualGUID(&Filter->layerKey, &FWPM_LAYER_ALE_AUTH_CONNECT_V4), "%ls: layer\n", Name);
    ok(IsEqualGUID(&Filter->subLayerKey, &SubLayerKey), "%ls: sublayer\n", Name);
    ok(Filter->effectiveWeight.type == FWP_UINT64 && Filter->effectiveWeight.uint64 != NULL, "%ls: effective weight %u\n",
       Name, Filter->effectiveWeight.type);
    ok(Filter->filterId == Id, "%ls: id %I64u, %I64u expected\n", Name, Filter->filterId, Id);
    ok(Filter->rawContext == 0 && Filter->reserved == NULL, "%ls: context\n", Name);
}

START_TEST(FilterGet)
{
    FWPM_SESSION0 Session = { 0 };
    HANDLE Engine, Other;
    FWPM_FILTER0 *Filter;
    UINT64 Ids[3] = { 0 };
    DWORD Error;

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("the filter engine needs an administrator\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "FwpmEngineOpen0: %lx\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, NULL, &Other) == ERROR_SUCCESS, "second engine\n");
    AddObjects(Engine, Ids);

    Filter = NULL;
    _SEH2_TRY
    {
        Error = FwpmFilterGetByKey0(Engine, &Filter1Key, &Filter);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Error == ERROR_SUCCESS && Filter != NULL, "filter 1: %lx\n", Error);
    if (Error)
        goto cleanup;
    if (CheckLayout(&Filter, Ids[0]))
    {
        CheckCommon(Filter, &Filter1Key, L"F1", Ids[0]);
        ok(Filter->displayData.description && !wcscmp(Filter->displayData.description, L"first"), "F1: description\n");
        ok(Filter->flags == 0, "F1: flags %x\n", Filter->flags);
        ok(Filter->providerData.size == 2049 && Filter->providerData.data && Filter->providerData.data[0] == 0xaa &&
           Filter->providerData.data[3] == 0xdd && Filter->providerData.data[2048] == 0xfe,
           "F1: provider data %u\n", Filter->providerData.size);
        ok(Filter->weight.type == FWP_UINT8 && Filter->weight.uint8 == 5, "F1: weight %u\n", Filter->weight.type);
        ok(Filter->effectiveWeight.uint64 && (*Filter->effectiveWeight.uint64 >> 60) == 5, "F1: effective weight\n");
        ok(Filter->numFilterConditions == 1 && Filter->filterCondition != NULL, "F1: conditions %u\n",
           Filter->numFilterConditions);
        if (Filter->numFilterConditions == 1 && Filter->filterCondition)
        {
            ok(IsEqualGUID(&Filter->filterCondition[0].fieldKey, &FWPM_CONDITION_IP_REMOTE_PORT) &&
               Filter->filterCondition[0].matchType == FWP_MATCH_EQUAL &&
               Filter->filterCondition[0].conditionValue.type == FWP_UINT16 &&
               Filter->filterCondition[0].conditionValue.uint16 == 1234, "F1: condition\n");
        }
        ok(Filter->action.type == FWP_ACTION_BLOCK, "F1: action %x\n", Filter->action.type);
        FwpmFreeMemory0((void **)&Filter);
        ok(Filter == NULL, "freed filter %p\n", Filter);
    }

    Filter = NULL;
    Error = FwpmFilterGetById0(Engine, Ids[1], &Filter);
    ok(Error == ERROR_SUCCESS && Filter != NULL, "filter 2: %lx\n", Error);
    if (CheckLayout(&Filter, Ids[1]))
    {
        CheckCommon(Filter, &Filter2Key, L"F2", Ids[1]);
        ok(Filter->displayData.description == NULL, "F2: description %p\n", Filter->displayData.description);
        ok(Filter->providerData.size == 0 && Filter->providerData.data == NULL, "F2: provider data\n");
        ok(Filter->weight.type == FWP_EMPTY, "F2: weight %u\n", Filter->weight.type);
        ok(Filter->numFilterConditions == 0 && Filter->filterCondition == NULL, "F2: conditions\n");
        ok(Filter->action.type == FWP_ACTION_PERMIT, "F2: action %x\n", Filter->action.type);
        FwpmFreeMemory0((void **)&Filter);
    }

    Filter = NULL;
    Error = FwpmFilterGetByKey0(Other, &Filter3Key, &Filter);
    ok(Error == ERROR_SUCCESS && Filter != NULL, "filter 3 from another engine: %lx\n", Error);
    if (CheckLayout(&Filter, Ids[2]))
    {
        CheckCommon(Filter, &Filter3Key, L"F3", Ids[2]);
        ok(Filter->flags == FWPM_FILTER_FLAG_CLEAR_ACTION_RIGHT, "F3: flags %x\n", Filter->flags);
        ok(Filter->weight.type == FWP_UINT64 && Filter->weight.uint64 && *Filter->weight.uint64 == 0x1234,
           "F3: weight\n");
        ok(Filter->effectiveWeight.uint64 && *Filter->effectiveWeight.uint64 == 0x1234, "F3: effective weight\n");
        ok(Filter->numFilterConditions == 3 && Filter->filterCondition != NULL, "F3: conditions %u\n",
           Filter->numFilterConditions);
        if (Filter->numFilterConditions == 3 && Filter->filterCondition)
        {
            const FWPM_FILTER_CONDITION0 *Local = &Filter->filterCondition[2];
            const FWP_RANGE0 *Ports = Local->conditionValue.rangeValue;

            ok(Filter->filterCondition[0].conditionValue.type == FWP_UINT16 &&
               Filter->filterCondition[0].conditionValue.uint16 == 1234, "F3: first condition\n");
            ok(IsEqualGUID(&Filter->filterCondition[1].fieldKey, &FWPM_CONDITION_IP_PROTOCOL) &&
               Filter->filterCondition[1].conditionValue.type == FWP_UINT8 &&
               Filter->filterCondition[1].conditionValue.uint8 == IPPROTO_TCP, "F3: second condition\n");
            ok(IsEqualGUID(&Local->fieldKey, &FWPM_CONDITION_IP_LOCAL_PORT) && Local->matchType == FWP_MATCH_RANGE &&
               Local->conditionValue.type == FWP_RANGE_TYPE && Ports &&
               Ports->valueLow.type == FWP_UINT16 && Ports->valueLow.uint16 == 2000 &&
               Ports->valueHigh.type == FWP_UINT16 && Ports->valueHigh.uint16 == 4000, "F3: port range\n");
        }
        FwpmFreeMemory0((void **)&Filter);
    }

    Filter = (FWPM_FILTER0 *)0x77;
    ok(FwpmFilterGetByKey0(Engine, &SubLayerKey, &Filter) == FWP_E_FILTER_NOT_FOUND && Filter == NULL,
       "missing key: %p\n", Filter);
    Filter = (FWPM_FILTER0 *)0x77;
    ok(FwpmFilterGetById0(Engine, 0xffffffffffffull, &Filter) == FWP_E_FILTER_NOT_FOUND && Filter == NULL,
       "missing id: %p\n", Filter);

cleanup:
    FwpmEngineClose0(Other);
    ok(FwpmEngineClose0(Engine) == ERROR_SUCCESS, "close\n");
}

START_TEST(FilterEnum)
{
    FWPM_FILTER_ENUM_TEMPLATE0 Template = { 0 };
    FWPM_SESSION0 Session = { 0 };
    FWPM_FILTER0 **Entries;
    UINT64 Ids[3] = { 0 };
    HANDLE Engine, Enum, Blocks = NULL;
    UINT32 Count, Index;
    DWORD Error;
    ULONG Found = 0;

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Error = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok(!Error, "open: %lx\n", Error);
    if (Error)
        return;
    AddObjects(Engine, Ids);
    Template.providerKey = (GUID *)&ProviderKey;
    Template.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
    Template.enumType = FWP_FILTER_ENUM_FULLY_CONTAINED;
    Template.actionMask = 0xffffffff;
    Error = FwpmFilterCreateEnumHandle0(Engine, &Template, &Enum);
    ok(!Error && Enum != NULL, "create: %lx\n", Error);
    if (Error || !Enum)
        goto cleanup;

    Template.actionMask = FWP_ACTION_BLOCK ^ FWP_ACTION_FLAG_TERMINATING;
    Error = FwpmFilterCreateEnumHandle0(Engine, &Template, &Blocks);
    ok(!Error && Blocks != NULL, "create block filter view: %lx\n", Error);
    ok(!FwpmFilterDeleteByKey0(Engine, &Filter2Key), "delete after snapshot\n");
    for (Index = 0; Index < 3; Index++)
    {
        Count = 0;
        Entries = NULL;
        Error = FwpmFilterEnum0(Engine, Enum, 1, &Entries, &Count);
        ok(!Error && Count == 1 && Entries && Entries[0], "page %u: %lx count %u\n", Index, Error, Count);
        if (!Error && Count == 1 && Entries && Entries[0])
        {
            FWPM_FILTER0 *Filter = Entries[0];
            UINT32 Which;

            for (Which = 0; Which < ARRAYSIZE(Ids); Which++)
                if (Filter->filterId == Ids[Which])
                    break;
            ok(Which < ARRAYSIZE(Ids), "unexpected ID %I64u\n", Filter->filterId);
            if (Which < ARRAYSIZE(Ids))
            {
                Found |= 1u << Which;
                ok(Filter->displayData.name && Filter->displayData.name[0] == L'F' &&
                   Filter->displayData.name[1] == L'1' + Which, "name for filter %u\n", Which);
                ok(IsEqualGUID(&Filter->subLayerKey, &SubLayerKey), "sublayer for filter %u\n", Which);
                ok(Filter->providerKey && IsEqualGUID(Filter->providerKey, &ProviderKey), "provider for filter %u\n", Which);
            }
        }
        if (Entries)
            FwpmFreeMemory0((void **)&Entries);
    }
    ok(Found == 7, "snapshot mask %lx\n", Found);
    Count = 1;
    Entries = NULL;
    Error = FwpmFilterEnum0(Engine, Enum, 4, &Entries, &Count);
    ok(!Error && !Count, "exhausted: %lx count %u\n", Error, Count);
    if (Entries)
        FwpmFreeMemory0((void **)&Entries);
    ok(!FwpmFilterDestroyEnumHandle0(Engine, Enum), "destroy\n");

    if (Blocks)
    {
        Entries = NULL;
        Count = 0;
        Error = FwpmFilterEnum0(Engine, Blocks, 10, &Entries, &Count);
        ok(!Error && Count == 2 && Entries, "block filters: %lx count %u\n", Error, Count);
        if (!Error && Count == 2 && Entries)
        {
            ok(Entries[0]->action.type == FWP_ACTION_BLOCK && Entries[1]->action.type == FWP_ACTION_BLOCK,
               "actions %x %x\n", Entries[0]->action.type, Entries[1]->action.type);
            ok(Entries[0]->filterId != Entries[1]->filterId, "duplicate filter\n");
        }
        if (Entries)
            FwpmFreeMemory0((void **)&Entries);
        ok(!FwpmFilterDestroyEnumHandle0(Engine, Blocks), "destroy second view\n");
    }
cleanup:
    ok(!FwpmEngineClose0(Engine), "close\n");
}
