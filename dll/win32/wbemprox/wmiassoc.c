/*
 * PROJECT:     LiberNT WMI provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ASSOCIATORS OF and REFERENCES OF queries and the association classes they walk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#include "windef.h"
#include "winbase.h"
#include "wbemcli.h"

#include "wbemprox_private.h"

typedef struct _WMI_ASSOCIATION
{
    const WCHAR *Class;
    const WCHAR *Roles[2];
    const WCHAR *Ends[2][2];
} WMI_ASSOCIATION;

typedef struct _WMI_ASSOCIATION_FILTER
{
    const WCHAR *AssocClass;
    const WCHAR *ResultClass;
    const WCHAR *Role;
    const WCHAR *ResultRole;
} WMI_ASSOCIATION_FILTER;

typedef struct _WMI_SERVICE_ENTRY
{
    const WMI_SERVICE *Service;
    BOOL Driver;
} WMI_SERVICE_ENTRY;

static const WMI_ASSOCIATION WmiAssociations[] =
{
    { L"Win32_DependentService", { L"Antecedent", L"Dependent" },
      { { L"Win32_Service", L"Win32_SystemDriver" }, { L"Win32_Service", L"Win32_SystemDriver" } } },
    { L"Win32_DiskDriveToDiskPartition", { L"Antecedent", L"Dependent" },
      { { L"Win32_DiskDrive" }, { L"Win32_DiskPartition" } } },
    { L"Win32_LogicalDiskToPartition", { L"Antecedent", L"Dependent" },
      { { L"Win32_DiskPartition" }, { L"Win32_LogicalDisk" } } },
    { L"Win32_NetworkAdapterSetting", { L"Element", L"Setting" },
      { { L"Win32_NetworkAdapter" }, { L"Win32_NetworkAdapterConfiguration" } } },
    { L"Win32_USBControllerDevice", { L"Antecedent", L"Dependent" },
      { { L"Win32_USBController" }, { L"Win32_PnPEntity" } } },
};

static BOOL
WmiFilterAllows(const WCHAR *Wanted, const WCHAR *Name)
{
    return !Wanted || (Name && !_wcsicmp(Wanted, Name));
}

static BOOL
WmiClassAllowed(const WCHAR *Wanted, const WCHAR *Class)
{
    return !Wanted || (Class && WmiIsKindOf(WBEMPROX_NAMESPACE_CIMV2, Class, Wanted));
}

static BOOL
WmiEndHasClass(const WMI_ASSOCIATION *Association, ULONG End, const WCHAR *Class)
{
    assert(End < 2);
    return WmiClassAllowed(Class, Association->Ends[End][0]) || WmiClassAllowed(Class, Association->Ends[End][1]);
}

static HRESULT
WmiReadFilter(const struct view *View, WMI_ASSOCIATION_FILTER *Filter)
{
    const struct keyword *Keyword;
    const WCHAR **Target;

    memset(Filter, 0, sizeof(*Filter));
    for (Keyword = View->keywordlist; Keyword; Keyword = Keyword->next)
    {
        if (!_wcsicmp(Keyword->name, L"ClassDefsOnly") || !_wcsicmp(Keyword->name, L"SchemaOnly") ||
            !_wcsicmp(Keyword->name, L"RequiredQualifier"))
        {
            /* TODO: class definitions as results and qualifier filters */
            return WBEM_E_NOT_SUPPORTED;
        }
        if (!_wcsicmp(Keyword->name, L"ResultClass"))
            Target = &Filter->ResultClass;
        else if (!_wcsicmp(Keyword->name, L"Role"))
            Target = &Filter->Role;
        else if (View->type == VIEW_TYPE_ASSOCIATORS && !_wcsicmp(Keyword->name, L"AssocClass"))
            Target = &Filter->AssocClass;
        else if (View->type == VIEW_TYPE_ASSOCIATORS && !_wcsicmp(Keyword->name, L"ResultRole"))
            Target = &Filter->ResultRole;
        else
            return WBEM_E_INVALID_QUERY;
        if (!Keyword->value)
            return WBEM_E_INVALID_QUERY;
        *Target = Keyword->value;
    }
    if (View->type == VIEW_TYPE_REFERENCES)
    {
        Filter->AssocClass = Filter->ResultClass;
        Filter->ResultClass = NULL;
    }
    return S_OK;
}

static const WCHAR *
WmiRelativePath(const WCHAR *Path)
{
    const WCHAR *Colon;

    if (Path[0] != '\\' || Path[1] != '\\' || !(Colon = wcschr(Path, ':')))
        return Path;
    return Colon + 1;
}

static HRESULT
WmiRunQuery(enum wbm_namespace Namespace, const WCHAR *Text, struct query **Result)
{
    struct query *Query;
    HRESULT hr;

    *Result = NULL;
    if (!(Query = create_query(Namespace)))
        return E_OUTOFMEMORY;
    Query->view = NULL;
    hr = parse_query(Namespace, Text, &Query->view, &Query->mem);
    if (hr == S_OK)
        hr = execute_view(Query->view);
    if (hr == S_OK)
        *Result = Query;
    else
        release_query(Query);
    return hr;
}

static HRESULT
WmiReadAll(enum wbm_namespace Namespace, const WCHAR *Class, struct query **Result)
{
    static const WCHAR Format[] = L"SELECT * FROM %s";
    SIZE_T Length = ARRAY_SIZE(Format) + wcslen(Class);
    WCHAR *Text;
    HRESULT hr;

    *Result = NULL;
    if (!(Text = malloc(Length * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    swprintf(Text, Length, Format, Class);
    hr = WmiRunQuery(Namespace, Text, Result);
    free(Text);
    return hr;
}

static HRESULT
WmiFindObject(enum wbm_namespace Namespace, const struct path *Path, struct query **Result)
{
    WCHAR *Text;
    HRESULT hr;

    *Result = NULL;
    if (!(Text = query_from_path(Path)))
        return E_OUTOFMEMORY;
    hr = WmiRunQuery(Namespace, Text, Result);
    free(Text);
    return hr;
}

static HRESULT
WmiAppendObject(struct view *View, const WCHAR *Reference, const WCHAR *Class)
{
    struct query *Query = NULL;
    struct path *Path;
    HRESULT hr;

    if ((hr = parse_path(Reference, &Path)) != S_OK)
        return hr;
    if (WmiClassAllowed(Class, Path->class))
    {
        hr = WmiFindObject(View->ns, Path, &Query);
        if (hr == S_OK && Query->view->result_count)
            hr = WmiAppendViewRow(View, Query->view, 0);
        if (Query)
            release_query(Query);
    }
    free_path(Path);
    return hr;
}

static BOOL
WmiReadReference(const struct view *View, UINT Row, const WCHAR *Role, VARIANT *Value)
{
    VariantInit(Value);
    if (get_propval(View, Row, Role, Value, NULL, NULL) != S_OK)
        return FALSE;
    if (V_VT(Value) == VT_BSTR && V_BSTR(Value))
        return TRUE;
    VariantClear(Value);
    return FALSE;
}

static HRESULT
WmiWalkRow(struct view *View, const WMI_ASSOCIATION *Association, const WMI_ASSOCIATION_FILTER *Filter,
           const WCHAR *Object, const struct query *Rows, UINT Row)
{
    VARIANT Ends[2];
    BOOL Present[2], Matches;
    HRESULT hr = S_OK;
    ULONG End;

    for (End = 0; End < 2; End++)
        Present[End] = WmiReadReference(Rows->view, Row, Association->Roles[End], &Ends[End]);
    for (End = 0; End < 2 && hr == S_OK && Present[0] && Present[1]; End++)
    {
        Matches = WmiFilterAllows(Filter->Role, Association->Roles[End]) &&
                  WmiFilterAllows(Filter->ResultRole, Association->Roles[!End]) &&
                  !_wcsicmp(WmiRelativePath(V_BSTR(&Ends[End])), Object);
        if (!Matches)
            continue;
        if (View->type == VIEW_TYPE_REFERENCES)
        {
            hr = WmiAppendViewRow(View, Rows->view, Row);
            break;
        }
        hr = WmiAppendObject(View, V_BSTR(&Ends[!End]), Filter->ResultClass);
    }
    VariantClear(&Ends[0]);
    VariantClear(&Ends[1]);
    return hr;
}

static BOOL
WmiAssociationApplies(const WMI_ASSOCIATION *Association, const WMI_ASSOCIATION_FILTER *Filter, const WCHAR *Class)
{
    ULONG End;

    if (!WmiClassAllowed(Filter->AssocClass, Association->Class))
        return FALSE;
    for (End = 0; End < 2; End++)
    {
        if (WmiEndHasClass(Association, End, Class) && WmiEndHasClass(Association, !End, Filter->ResultClass) &&
            WmiFilterAllows(Filter->Role, Association->Roles[End]) &&
            WmiFilterAllows(Filter->ResultRole, Association->Roles[!End]))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static HRESULT
WmiWalkAssociations(struct view *View, const WMI_ASSOCIATION_FILTER *Filter, const WCHAR *Class, const WCHAR *Object)
{
    struct query *Rows;
    HRESULT hr = S_OK;
    ULONG Index;
    UINT Row;

    for (Index = 0; Index < ARRAY_SIZE(WmiAssociations) && hr == S_OK; Index++)
    {
        if (!WmiAssociationApplies(&WmiAssociations[Index], Filter, Class))
            continue;
        hr = WmiReadAll(View->ns, WmiAssociations[Index].Class, &Rows);
        for (Row = 0; hr == S_OK && Row < Rows->view->result_count; Row++)
            hr = WmiWalkRow(View, &WmiAssociations[Index], Filter, Object, Rows, Row);
        if (Rows)
            release_query(Rows);
    }
    return hr;
}

HRESULT
WmiExecuteAssociation(struct view *View)
{
    WMI_ASSOCIATION_FILTER Filter;
    struct query *Target = NULL;
    struct table *Table;
    struct path *Path;
    VARIANT Object;
    HRESULT hr;

    assert(View->type == VIEW_TYPE_ASSOCIATORS || View->type == VIEW_TYPE_REFERENCES);
    assert(!View->table_count);
    assert(!View->result_count);
    if ((hr = WmiReadFilter(View, &Filter)) != S_OK || (hr = parse_path(View->path, &Path)) != S_OK)
        return hr;
    if (!(Table = create_table(View->ns, Path->class)))
        hr = WBEM_E_INVALID_CLASS;
    else
        release_table(Table);
    if (hr != S_OK || (!Path->filter && !Path->singleton))
    {
        free_path(Path);
        return hr;
    }
    hr = WmiFindObject(View->ns, Path, &Target);
    if (hr == S_OK && !Target->view->result_count)
        hr = WBEM_E_NOT_FOUND;
    if (hr == S_OK && View->ns == WBEMPROX_NAMESPACE_CIMV2 &&
        WmiReadReference(Target->view, 0, L"__RELPATH", &Object))
    {
        hr = WmiWalkAssociations(View, &Filter, Path->class, V_BSTR(&Object));
        VariantClear(&Object);
    }
    if (Target)
        release_query(Target);
    free_path(Path);
    return hr;
}

void
WmiFreePairs(WMI_PAIR *Pairs, ULONG Count)
{
    ULONG Index;

    assert(Pairs || !Count);
    for (Index = 0; Index < Count; Index++)
    {
        free(Pairs[Index].First);
        free(Pairs[Index].Second);
    }
    free(Pairs);
}

static WCHAR *
WmiServicePath(const WMI_SERVICE_ENTRY *Entry)
{
    static const WCHAR Format[] = L"\\\\%s\\ROOT\\CIMV2:%s.Name=\"%s\"";
    const WCHAR *Class = Entry->Driver ? L"Win32_SystemDriver" : L"Win32_Service";
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], *Path;
    DWORD Size = ARRAY_SIZE(Computer);
    SIZE_T Length;

    if (!GetComputerNameW(Computer, &Size))
        return NULL;
    Length = ARRAY_SIZE(Format) + wcslen(Computer) + wcslen(Class) + wcslen(Entry->Service->Name);
    if ((Path = malloc(Length * sizeof(WCHAR))))
        swprintf(Path, Length, Format, Computer, Class, Entry->Service->Name);
    return Path;
}

static BOOL
WmiFindService(WMI_SERVICE *const Services[2], const ULONG Counts[2], const WCHAR *Name, WMI_SERVICE_ENTRY *Entry)
{
    ULONG Kind, Index;

    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Index = 0; Index < Counts[Kind]; Index++)
        {
            if (_wcsicmp(Services[Kind][Index].Name, Name))
                continue;
            Entry->Driver = Kind != 0;
            Entry->Service = &Services[Kind][Index];
            return TRUE;
        }
    }
    return FALSE;
}

static ULONG
WmiCountDependencies(const WMI_SERVICE *Services, ULONG Count)
{
    ULONG Index, Total = 0;
    const WCHAR *Name;

    for (Index = 0; Index < Count; Index++)
    {
        for (Name = Services[Index].Dependencies; Name && *Name; Name += wcslen(Name) + 1)
            Total++;
    }
    return Total;
}

static BOOL
WmiPairService(WMI_SERVICE *const Services[2], const ULONG Counts[2], const WMI_SERVICE_ENTRY *Dependent,
               WMI_PAIR *Pairs, ULONG *Count, ULONG Total)
{
    WMI_SERVICE_ENTRY Antecedent;
    const WCHAR *Name;
    WMI_PAIR *Pair;

    for (Name = Dependent->Service->Dependencies; Name && *Name; Name += wcslen(Name) + 1)
    {
        if (!WmiFindService(Services, Counts, Name, &Antecedent))
            continue;
        assert(*Count < Total);
        Pair = &Pairs[(*Count)++];
        Pair->First = WmiServicePath(&Antecedent);
        Pair->Second = WmiServicePath(Dependent);
        if (!Pair->First || !Pair->Second)
            return FALSE;
    }
    return TRUE;
}

WMI_PAIR *
WmiListServiceDependencies(ULONG *Count)
{
    WMI_SERVICE_ENTRY Dependent;
    ULONG Counts[2], Kind, Total;
    WMI_SERVICE *Services[2];
    WMI_PAIR *Pairs = NULL;
    BOOL Complete = FALSE;

    *Count = 0;
    Services[0] = WmiListServices(FALSE, &Counts[0]);
    Services[1] = WmiListServices(TRUE, &Counts[1]);
    if (Services[0] && Services[1])
    {
        Total = WmiCountDependencies(Services[0], Counts[0]) + WmiCountDependencies(Services[1], Counts[1]);
        Pairs = calloc(Total + 1, sizeof(*Pairs));
        Complete = Pairs != NULL;
        for (Kind = 0; Kind < 2; Kind++)
        {
            Dependent.Driver = Kind != 0;
            for (Dependent.Service = Services[Kind];
                 Complete && Dependent.Service < Services[Kind] + Counts[Kind];
                 Dependent.Service++)
            {
                Complete = WmiPairService(Services, Counts, &Dependent, Pairs, Count, Total);
            }
        }
    }
    WmiFreeServices(Services[0], Counts[0]);
    WmiFreeServices(Services[1], Counts[1]);
    if (Complete)
        return Pairs;
    WmiFreePairs(Pairs, *Count);
    *Count = 0;
    return NULL;
}

static WCHAR *
WmiCopyPath(const struct query *Query, UINT Row)
{
    VARIANT Value;
    WCHAR *Path;

    if (!WmiReadReference(Query->view, Row, L"__PATH", &Value))
        return NULL;
    Path = wcsdup(V_BSTR(&Value));
    VariantClear(&Value);
    return Path;
}

static BOOL
WmiSameIndex(const struct query *First, UINT FirstRow, const struct query *Second, UINT SecondRow)
{
    VARIANT Values[2];
    BOOL Same = FALSE;

    VariantInit(&Values[0]);
    VariantInit(&Values[1]);
    if (get_propval(First->view, FirstRow, L"Index", &Values[0], NULL, NULL) == S_OK &&
        get_propval(Second->view, SecondRow, L"Index", &Values[1], NULL, NULL) == S_OK)
    {
        assert(V_VT(&Values[0]) == VT_I4);
        assert(V_VT(&Values[1]) == VT_I4);
        Same = V_I4(&Values[0]) == V_I4(&Values[1]);
    }
    VariantClear(&Values[0]);
    VariantClear(&Values[1]);
    return Same;
}

static WMI_PAIR *
WmiPairAdapters(const struct query *Adapters, const struct query *Settings, ULONG *Count)
{
    WMI_PAIR *Pairs = calloc(Adapters->view->result_count + 1, sizeof(*Pairs)), *Pair;
    UINT Adapter, Setting;

    for (Adapter = 0; Pairs && Adapter < Adapters->view->result_count; Adapter++)
    {
        for (Setting = 0; Setting < Settings->view->result_count; Setting++)
        {
            if (WmiSameIndex(Adapters, Adapter, Settings, Setting))
                break;
        }
        if (Setting == Settings->view->result_count)
            continue;
        assert(*Count <= Adapter);
        Pair = &Pairs[(*Count)++];
        Pair->First = WmiCopyPath(Adapters, Adapter);
        Pair->Second = WmiCopyPath(Settings, Setting);
        if (!Pair->First || !Pair->Second)
        {
            WmiFreePairs(Pairs, *Count);
            Pairs = NULL;
            *Count = 0;
        }
    }
    return Pairs;
}

WMI_PAIR *
WmiListAdapterSettings(ULONG *Count)
{
    struct query *Adapters = NULL, *Settings = NULL;
    WMI_PAIR *Pairs = NULL;

    *Count = 0;
    if (WmiReadAll(WBEMPROX_NAMESPACE_CIMV2, L"Win32_NetworkAdapter", &Adapters) == S_OK &&
        WmiReadAll(WBEMPROX_NAMESPACE_CIMV2, L"Win32_NetworkAdapterConfiguration", &Settings) == S_OK)
    {
        Pairs = WmiPairAdapters(Adapters, Settings, Count);
    }
    if (Adapters)
        release_query(Adapters);
    if (Settings)
        release_query(Settings);
    return Pairs;
}
