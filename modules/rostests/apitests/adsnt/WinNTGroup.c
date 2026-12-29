/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that WinNT:// paths open the local computer's groups and users and change a group's members
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <iads.h>
#include <adshlp.h>
#include <adserr.h>
#include <lm.h>
#include <sddl.h>
#include <stdio.h>

static BOOL
LookupName(PCWSTR SidString, WCHAR *Name, DWORD Size)
{
    WCHAR Domain[256];
    DWORD DomainSize = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    PSID Sid;
    BOOL Ret;

    if (!ConvertStringSidToSidW(SidString, &Sid))
        return FALSE;
    Ret = LookupAccountSidW(NULL, Sid, Name, &Size, Domain, &DomainSize, &Use);
    LocalFree(Sid);
    return Ret;
}

START_TEST(WinNTGroup)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Group[256], GroupPath[512], UserPath[512];
    DWORD Size = ARRAYSIZE(Computer);
    USER_INFO_0 *Users = NULL;
    DWORD Read = 0, Total = 0;
    IADsGroup *AdsGroup = NULL;
    IADs *Ads = NULL;
    VARIANT_BOOL Member;
    BSTR Text, Path;
    HRESULT hr;

    ok(GetComputerNameW(Computer, &Size), "GetComputerNameW failed: %lu\n", GetLastError());
    ok(LookupName(L"S-1-5-32-559", Group, ARRAYSIZE(Group)), "No Performance Log Users group: %lu\n", GetLastError());
    ok(NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, (LPBYTE *)&Users, MAX_PREFERRED_LENGTH, &Read, &Total, NULL) == NERR_Success &&
       Read != 0, "No user to add\n");
    if (!Read)
        return;

    _snwprintf(GroupPath, ARRAYSIZE(GroupPath) - 1, L"WinNT://%s/%s,group", Computer, Group);
    GroupPath[ARRAYSIZE(GroupPath) - 1] = 0;
    _snwprintf(UserPath, ARRAYSIZE(UserPath) - 1, L"WinNT://%s/%s", Computer, Users[0].usri0_name);
    UserPath[ARRAYSIZE(UserPath) - 1] = 0;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    hr = ADsGetObject(GroupPath, &IID_IADsGroup, (void **)&AdsGroup);
    ok(hr == S_OK, "ADsGetObject(%ls) returned %08lx\n", GroupPath, hr);
    if (SUCCEEDED(hr))
    {
        ok(IADsGroup_get_Name(AdsGroup, &Text) == S_OK && !wcscmp(Text, Group), "Name is %ls\n", Text);
        SysFreeString(Text);
        ok(IADsGroup_get_Class(AdsGroup, &Text) == S_OK && !wcscmp(Text, L"Group"), "Class is %ls\n", Text);
        SysFreeString(Text);

        Path = SysAllocString(UserPath);
        Member = VARIANT_TRUE;
        ok(IADsGroup_IsMember(AdsGroup, Path, &Member) == S_OK && Member == VARIANT_FALSE, "%ls is already a member\n", UserPath);
        hr = IADsGroup_Add(AdsGroup, Path);
        ok(hr == S_OK, "Add(%ls) returned %08lx\n", UserPath, hr);
        ok(IADsGroup_IsMember(AdsGroup, Path, &Member) == S_OK && Member == VARIANT_TRUE, "%ls was not added\n", UserPath);
        hr = IADsGroup_Add(AdsGroup, Path);
        ok(hr == HRESULT_FROM_WIN32(ERROR_MEMBER_IN_ALIAS), "Adding twice returned %08lx\n", hr);
        hr = IADsGroup_Remove(AdsGroup, Path);
        ok(hr == S_OK, "Remove(%ls) returned %08lx\n", UserPath, hr);
        ok(IADsGroup_IsMember(AdsGroup, Path, &Member) == S_OK && Member == VARIANT_FALSE, "%ls was not removed\n", UserPath);
        SysFreeString(Path);
        IADsGroup_Release(AdsGroup);
    }

    hr = ADsGetObject(UserPath, &IID_IADs, (void **)&Ads);
    ok(hr == S_OK, "ADsGetObject(%ls) returned %08lx\n", UserPath, hr);
    if (SUCCEEDED(hr))
    {
        ok(IADs_get_Class(Ads, &Text) == S_OK && !wcscmp(Text, L"User"), "Class is %ls\n", Text);
        SysFreeString(Text);
        IADs_Release(Ads);
    }

    CoUninitialize();
    NetApiBufferFree(Users);
}

static void CheckLocalGroup(BSTR Name, LPCWSTR Description)
{
    LOCALGROUP_INFO_1 *Info = NULL;
    NET_API_STATUS Status = NetLocalGroupGetInfo(NULL, Name, 1, (BYTE **)&Info);

    if (Description)
    {
        ok(Status == NERR_Success, "NetLocalGroupGetInfo returned %lu\n", Status);
        if (Status == NERR_Success)
            ok(Info->lgrpi1_comment && !wcscmp(Info->lgrpi1_comment, Description),
               "Expected description %ls, got %ls\n", Description, Info->lgrpi1_comment);
    }
    else
        ok(Status == NERR_GroupNotFound, "Uncommitted group lookup returned %lu\n", Status);
    NetApiBufferFree(Info);
}

START_TEST(WinNTGroupCreate)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Path[64], GuidText[40];
    DWORD Size = ARRAYSIZE(Computer);
    GUID Guid;
    IADsContainer *Container = NULL;
    IDispatch *Dispatch = NULL;
    IADsGroup *Group = NULL;
    BSTR Class = NULL, Name = NULL, Description = NULL, Property = NULL;
    VARIANT Value;
    HRESULT hr;
    BOOL Created = FALSE;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr)) return;
    if (!GetComputerNameW(Computer, &Size) || FAILED(CoCreateGuid(&Guid)) ||
        !StringFromGUID2(&Guid, GuidText, ARRAYSIZE(GuidText)))
    {
        ok(FALSE, "Could not get the computer or generate a unique group name\n");
        goto done;
    }
    _snwprintf(Path, ARRAYSIZE(Path), L"WinNT://%ls,computer", Computer);
    hr = ADsGetObject(Path, &IID_IADsContainer, (void **)&Container);
    ok(hr == S_OK, "ADsGetObject returned %#lx\n", hr);
    if (FAILED(hr)) goto done;

    Class = SysAllocString(L"group");
    Name = SysAllocString(GuidText);
    Description = SysAllocString(L"Local group created through ADSI");
    Property = SysAllocString(L"Description");
    ok(Class && Name && Description && Property, "Could not allocate test strings\n");
    if (!Class || !Name || !Description || !Property) goto done;

    hr = IADsContainer_Create(Container, Class, Name, &Dispatch);
    ok(hr == S_OK && Dispatch, "Create returned %#lx, object %p\n", hr, Dispatch);
    if (FAILED(hr) || !Dispatch) goto done;
    IDispatch_Release(Dispatch);
    Dispatch = NULL;
    CheckLocalGroup(Name, NULL);

    hr = IADsContainer_Create(Container, Class, Name, &Dispatch);
    ok(hr == S_OK && Dispatch, "Second Create returned %#lx, object %p\n", hr, Dispatch);
    if (FAILED(hr) || !Dispatch) goto done;
    hr = IDispatch_QueryInterface(Dispatch, &IID_IADsGroup, (void **)&Group);
    ok(hr == S_OK && Group, "QueryInterface(IADsGroup) returned %#lx\n", hr);
    if (FAILED(hr) || !Group) goto done;
    {
        BSTR Sid = SysAllocString(L"WinNT://S-1-5-32-545");
        VARIANT_BOOL Member = VARIANT_TRUE;
        hr = IADsGroup_IsMember(Group, Sid, &Member);
        ok(hr == S_OK && Member == VARIANT_FALSE, "IsMember before SetInfo returned %#lx, %d\n", hr, Member);
        hr = IADsGroup_Add(Group, Sid);
        ok(hr == HRESULT_FROM_WIN32(NERR_GroupNotFound), "Add before SetInfo returned %#lx\n", hr);
        hr = IADsGroup_Remove(Group, Sid);
        ok(hr == HRESULT_FROM_WIN32(NERR_GroupNotFound), "Remove before SetInfo returned %#lx\n", hr);
        hr = IADsGroup_GetInfo(Group);
        ok(hr == E_ADS_OBJECT_UNBOUND, "GetInfo before SetInfo returned %#lx\n", hr);
        SysFreeString(Sid);
    }
    VariantInit(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = Description;
    hr = IADsGroup_Put(Group, Property, Value);
    ok(hr == S_OK, "Put(Description) returned %#lx\n", hr);
    CheckLocalGroup(Name, NULL);
    {
        BSTR Read = NULL;
        hr = IADsGroup_get_Description(Group, &Read);
        ok(hr == S_OK && Read && !wcscmp(Read, Description), "Pending description returned %#lx\n", hr);
        SysFreeString(Read);
    }
    hr = IADsGroup_SetInfo(Group);
    ok(hr == S_OK, "SetInfo returned %#lx\n", hr);
    if (FAILED(hr)) goto done;
    Created = TRUE;
    CheckLocalGroup(Name, Description);
    hr = IADsGroup_SetInfo(Group);
    ok(hr == S_OK, "Repeating SetInfo returned %#lx\n", hr);
    CheckLocalGroup(Name, Description);

    hr = IADsGroup_put_Description(Group, Name);
    ok(hr == S_OK, "put_Description returned %#lx\n", hr);
    CheckLocalGroup(Name, Description);
    hr = IADsGroup_SetInfo(Group);
    ok(hr == S_OK, "SetInfo after changing the description returned %#lx\n", hr);
    CheckLocalGroup(Name, Name);

    hr = IADsGroup_put_Description(Group, Description);
    ok(hr == S_OK, "put_Description before GetInfo returned %#lx\n", hr);
    hr = IADsGroup_GetInfo(Group);
    ok(hr == S_OK, "Refreshing the group returned %#lx\n", hr);
    {
        BSTR Read = NULL;
        hr = IADsGroup_get_Description(Group, &Read);
        ok(hr == S_OK && Read && !wcscmp(Read, Name), "GetInfo did not restore the committed description, hr %#lx\n", hr);
        SysFreeString(Read);
    }
    {
        IDispatch *Duplicate = NULL;
        IADsGroup *Other = NULL;
        hr = IADsContainer_Create(Container, Class, Name, &Duplicate);
        ok(hr == S_OK && Duplicate, "Create for an existing name returned %#lx\n", hr);
        if (SUCCEEDED(hr) && Duplicate)
        {
            hr = IDispatch_QueryInterface(Duplicate, &IID_IADsGroup, (void **)&Other);
            ok(hr == S_OK, "Duplicate QueryInterface returned %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                BSTR Read = NULL;
                hr = IADsGroup_get_Description(Other, &Read);
                ok(hr == E_ADS_OBJECT_UNBOUND && !Read, "Unbound description returned %#lx, %p\n", hr, Read);
                SysFreeString(Read);
                hr = IADsGroup_SetInfo(Other);
                ok(hr == HRESULT_FROM_WIN32(ERROR_ALIAS_EXISTS), "Committing the duplicate returned %#lx\n", hr);
                CheckLocalGroup(Name, Name);
                IADsGroup_Release(Other);
            }
            IDispatch_Release(Duplicate);
        }
    }

done:
    if (Created)
    {
        NET_API_STATUS Status = NetLocalGroupDel(NULL, Name);
        ok(Status == NERR_Success, "Deleting the test group returned %lu\n", Status);
    }
    if (Group) IADsGroup_Release(Group);
    if (Dispatch) IDispatch_Release(Dispatch);
    if (Container) IADsContainer_Release(Container);
    SysFreeString(Property);
    SysFreeString(Description);
    SysFreeString(Name);
    SysFreeString(Class);
    CoUninitialize();
}

/* Accounts outside the local computer's own database are named by their domain */
START_TEST(WinNTMembers)
{
    static const PCWSTR Accounts[] =
    {
        L"WinNT://NT SERVICE/EventLog",
        L"WinNT://nt service/eventlog",
        L"WinNT://NT AUTHORITY/LOCAL SERVICE",
        L"WinNT://NT AUTHORITY/Authenticated Users",
    };
    static const PCWSTR Missing[] =
    {
        L"NT SERVICE/LiberNTNoSuchService",
        L"NT AUTHORITY/LiberNTNoSuchAccount",
        L"LiberNTNoDom/LiberNTNoSuchAccount",
        NULL, /* an account of the local computer */
    };
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Text[256], GroupName[40];
    LOCALGROUP_INFO_0 Info = { GroupName };
    DWORD Size = ARRAYSIZE(Computer);
    IADsGroup *Group = NULL;
    VARIANT_BOOL Member;
    NET_API_STATUS Status;
    HRESULT hr;
    GUID Guid;
    BSTR Path;
    int i;

    ok(GetComputerNameW(Computer, &Size), "GetComputerNameW failed: %lu\n", GetLastError());
    hr = CoCreateGuid(&Guid);
    ok(hr == S_OK, "CoCreateGuid returned %08lx\n", hr);
    StringFromGUID2(&Guid, GroupName, ARRAYSIZE(GroupName));
    Status = NetLocalGroupAdd(NULL, 0, (LPBYTE)&Info, NULL);
    ok(Status == NERR_Success, "NetLocalGroupAdd returned %lu\n", Status);
    if (Status != NERR_Success)
        return;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %08lx\n", hr);
    _snwprintf(Text, ARRAYSIZE(Text), L"WinNT://%s/%s,group", Computer, GroupName);
    hr = ADsGetObject(Text, &IID_IADsGroup, (void **)&Group);
    ok(hr == S_OK, "ADsGetObject returned %08lx\n", hr);
    for (i = 0; Group && i < ARRAYSIZE(Accounts); i++)
    {
        winetest_push_context("%ls", Accounts[i]);
        Path = SysAllocString(Accounts[i]);
        Member = VARIANT_TRUE;
        hr = IADsGroup_IsMember(Group, Path, &Member);
        ok(hr == S_OK && Member == VARIANT_FALSE, "IsMember before Add returned %08lx, %d\n", hr, Member);
        hr = IADsGroup_Add(Group, Path);
        ok(hr == S_OK, "Add returned %08lx\n", hr);
        hr = IADsGroup_IsMember(Group, Path, &Member);
        ok(hr == S_OK && Member == VARIANT_TRUE, "IsMember after Add returned %08lx, %d\n", hr, Member);
        hr = IADsGroup_Add(Group, Path);
        ok(hr == HRESULT_FROM_WIN32(ERROR_MEMBER_IN_ALIAS), "Adding twice returned %08lx\n", hr);
        hr = IADsGroup_Remove(Group, Path);
        ok(hr == S_OK, "Remove returned %08lx\n", hr);
        hr = IADsGroup_IsMember(Group, Path, &Member);
        ok(hr == S_OK && Member == VARIANT_FALSE, "IsMember after Remove returned %08lx, %d\n", hr, Member);
        SysFreeString(Path);
        winetest_pop_context();
    }
    for (i = 0; Group && i < ARRAYSIZE(Missing); i++)
    {
        _snwprintf(Text, ARRAYSIZE(Text), L"WinNT://%s", Missing[i] ? Missing[i] : L"");
        if (!Missing[i])
            _snwprintf(Text, ARRAYSIZE(Text), L"WinNT://%s/LiberNTNoSuchAccount", Computer);
        winetest_push_context("missing %d", i);
        Path = SysAllocString(Text);
        hr = IADsGroup_Add(Group, Path);
        ok(hr == HRESULT_FROM_WIN32(ERROR_NO_SUCH_MEMBER), "Add returned %08lx\n", hr);
        hr = IADsGroup_Remove(Group, Path);
        ok(hr == HRESULT_FROM_WIN32(ERROR_NO_SUCH_MEMBER), "Remove returned %08lx\n", hr);
        Member = VARIANT_TRUE;
        hr = IADsGroup_IsMember(Group, Path, &Member);
        ok(hr == S_OK && Member == VARIANT_FALSE, "IsMember returned %08lx, %d\n", hr, Member);
        SysFreeString(Path);
        winetest_pop_context();
    }
    Status = NetLocalGroupDel(NULL, GroupName);
    ok(Status == NERR_Success, "NetLocalGroupDel returned %lu\n", Status);
    if (Group)
    {
        Path = SysAllocString(L"WinNT://NT AUTHORITY/LiberNTNoSuchAccount");
        Member = VARIANT_TRUE;
        hr = IADsGroup_IsMember(Group, Path, &Member);
        ok(hr == S_OK && Member == VARIANT_FALSE, "IsMember of a deleted group returned %08lx, %d\n", hr, Member);
        SysFreeString(Path);
    }
    if (Group)
        IADsGroup_Release(Group);
    CoUninitialize();
}
