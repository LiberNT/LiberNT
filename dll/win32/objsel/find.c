/*
 * PROJECT:     LiberNT Object Picker
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds accounts, on a thread of its own because a server may have to answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "picker.h"

#ifndef SECURITY_LOCAL_ACCOUNT_RID
#define SECURITY_LOCAL_ACCOUNT_RID 0x00000071L
#endif
#ifndef SECURITY_LOCAL_ACCOUNT_AND_ADMIN_RID
#define SECURITY_LOCAL_ACCOUNT_AND_ADMIN_RID 0x00000072L
#endif
#ifndef SECURITY_AUTHENTICATION_AUTHORITY
#define SECURITY_AUTHENTICATION_AUTHORITY { 0, 0, 0, 0, 0, 18 }
#endif
#ifndef SECURITY_AUTHENTICATION_AUTHORITY_ASSERTED_RID
#define SECURITY_AUTHENTICATION_AUTHORITY_ASSERTED_RID 0x00000001L
#endif
#ifndef SECURITY_AUTHENTICATION_SERVICE_ASSERTED_RID
#define SECURITY_AUTHENTICATION_SERVICE_ASSERTED_RID 0x00000002L
#endif

#define FILTER(Flag) ((Flag) & ~0x80000000)

struct _PICKER_JOB {
    CRITICAL_SECTION Lock;
    LONG References;
    HWND Window;                /* NULL once nobody waits any more */
    UINT Message;
    PICKER_PLACE Place;
    UINT Count;
    PICKER_QUESTION Questions[ANYSIZE_ARRAY];
};

static const struct {
    SID_IDENTIFIER_AUTHORITY Authority;
    BYTE Count;
    DWORD Parts[2];
    ULONG Filter;
} WellKnown[] = {
    { { SECURITY_WORLD_SID_AUTHORITY }, 1, { SECURITY_WORLD_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_WORLD) },
    { { SECURITY_LOCAL_SID_AUTHORITY }, 1, { SECURITY_LOCAL_LOGON_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_LOCAL_LOGON) },
    { { SECURITY_CREATOR_SID_AUTHORITY }, 1, { SECURITY_CREATOR_OWNER_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_CREATOR_OWNER) },
    { { SECURITY_CREATOR_SID_AUTHORITY }, 1, { SECURITY_CREATOR_GROUP_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_CREATOR_GROUP) },
    { { SECURITY_CREATOR_SID_AUTHORITY }, 1, { SECURITY_CREATOR_OWNER_RIGHTS_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_OWNER_RIGHTS) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_DIALUP_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_DIALUP) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_NETWORK_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_NETWORK) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_BATCH_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_BATCH) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_INTERACTIVE_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_INTERACTIVE) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_SERVICE_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_SERVICE) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_ANONYMOUS_LOGON_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_ANONYMOUS) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_AUTHENTICATED_USER_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_AUTHENTICATED_USER) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_TERMINAL_SERVER_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_TERMINAL_SERVER) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_REMOTE_LOGON_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_REMOTE_LOGON) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_IUSER_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_INTERNET_USER) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_LOCAL_SYSTEM_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_SYSTEM) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_LOCAL_SERVICE_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_LOCAL_SERVICE) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_NETWORK_SERVICE_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_NETWORK_SERVICE) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_LOCAL_ACCOUNT_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_LOCAL_ACCOUNTS) },
    { { SECURITY_NT_AUTHORITY }, 1, { SECURITY_LOCAL_ACCOUNT_AND_ADMIN_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_LOCAL_ACCOUNTS) },
    { { SECURITY_NT_AUTHORITY }, 2, { SECURITY_CRED_TYPE_BASE_RID, SECURITY_CRED_TYPE_THIS_ORG_CERT_RID }, FILTER(DSOP_DOWNLEVEL_FILTER_THIS_ORG_CERT) },
    { { SECURITY_APP_PACKAGE_AUTHORITY }, 2, { SECURITY_APP_PACKAGE_BASE_RID, SECURITY_BUILTIN_PACKAGE_ANY_PACKAGE },
      FILTER(DSOP_DOWNLEVEL_FILTER_ALL_APP_PACKAGES) },
    { { SECURITY_AUTHENTICATION_AUTHORITY }, 1, { SECURITY_AUTHENTICATION_AUTHORITY_ASSERTED_RID }, 0 },
    { { SECURITY_AUTHENTICATION_AUTHORITY }, 1, { SECURITY_AUTHENTICATION_SERVICE_ASSERTED_RID }, 0 },
};

PWSTR
TextCopy(PCWSTR Text)
{
    SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    PWSTR Copy = HeapAlloc(GetProcessHeap(), 0, Size);

    if (Copy != NULL)
        memcpy(Copy, Text, Size);
    return Copy;
}

VOID
AccountFree(PPICKER_ACCOUNT Account)
{
    HeapFree(GetProcessHeap(), 0, Account->Name);
    HeapFree(GetProcessHeap(), 0, Account->Folder);
    HeapFree(GetProcessHeap(), 0, Account->Description);
    HeapFree(GetProcessHeap(), 0, Account);
}

VOID
AccountsFree(PLIST_ENTRY List)
{
    while (!IsListEmpty(List))
        AccountFree(CONTAINING_RECORD(RemoveHeadList(List), PICKER_ACCOUNT, Entry));
}

static PPICKER_ACCOUNT
AccountCreate(ULONG Kind, PCWSTR Name, PCWSTR Folder, PCWSTR Description, PSID Sid)
{
    PPICKER_ACCOUNT Account = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Account));

    if (Account == NULL)
        return NULL;
    Account->Kind = Kind;
    Account->Name = TextCopy(Name);
    Account->Folder = TextCopy(Folder);
    Account->Description = Description != NULL ? TextCopy(Description) : NULL;
    if (Account->Name == NULL || Account->Folder == NULL || (Description != NULL && Account->Description == NULL) ||
        (Sid != NULL && !CopySid(sizeof(Account->Sid), Account->Sid, Sid)))
    {
        AccountFree(Account);
        return NULL;
    }
    return Account;
}

PPICKER_ACCOUNT
AccountCopy(const PICKER_ACCOUNT *Account)
{
    return AccountCreate(Account->Kind, Account->Name, Account->Folder, Account->Description,
                         Account->Sid[0] != 0 ? (PSID)Account->Sid : NULL);
}

static VOID
AddFound(PPICKER_QUESTION Question, ULONG Kind, PCWSTR Name, PCWSTR Folder, PCWSTR Description, PSID Sid)
{
    PPICKER_ACCOUNT Account = AccountCreate(Kind, Name, Folder, Description, Sid), Other;
    PLIST_ENTRY Next;

    if (Account == NULL)
    {
        Question->Error = ERROR_NOT_ENOUGH_MEMORY;
        return;
    }
    for (Next = Question->Found.Flink; Next != &Question->Found; Next = Next->Flink)
    {
        Other = CONTAINING_RECORD(Next, PICKER_ACCOUNT, Entry);
        if (CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, Name, -1, Other->Name, -1) == CSTR_LESS_THAN)
            break;
    }
    InsertTailList(Next, &Account->Entry);
}

static BOOL
SameText(PCWSTR First, PCWSTR Second, INT Length)
{
    return CompareStringOrdinal(First, Length, Second, Length, TRUE) == CSTR_EQUAL;
}

static VOID
FindWellKnown(const PICKER_PLACE *Place, PPICKER_QUESTION Question)
{
    WCHAR Name[UNLEN + 1], Domain[UNLEN + 1];
    INT Length = Question->Name != NULL ? (INT)wcslen(Question->Name) : 0;
    BYTE Buffer[SECURITY_MAX_SID_SIZE];
    DWORD NameLength, DomainLength;
    SID_NAME_USE Use;
    UINT Index, Part;

    for (Index = 0; Index < _countof(WellKnown); Index++)
    {
        if (!(Place->Filter & (WellKnown[Index].Filter | FILTER(DSOP_DOWNLEVEL_FILTER_ALL_WELLKNOWN_SIDS))))
            continue;
        InitializeSid(Buffer, (PSID_IDENTIFIER_AUTHORITY)&WellKnown[Index].Authority, WellKnown[Index].Count);
        for (Part = 0; Part < WellKnown[Index].Count; Part++)
            *GetSidSubAuthority(Buffer, Part) = WellKnown[Index].Parts[Part];
        NameLength = _countof(Name);
        DomainLength = _countof(Domain);
        if (!LookupAccountSidW(NULL, Buffer, Name, &NameLength, Domain, &DomainLength, &Use))
            continue;
        if (Question->Name == NULL || (wcslen(Name) >= (SIZE_T)Length && SameText(Name, Question->Name, Length)))
            AddFound(Question, PICK_WELL_KNOWN, Name, L"", NULL, Buffer);
    }
}

static PWSTR
AskDescription(const PICKER_PLACE *Place, ULONG Kind, PCWSTR Name)
{
    PUSER_INFO_1 User = NULL;
    PLOCALGROUP_INFO_1 Group = NULL;
    PGROUP_INFO_1 Global = NULL;
    PWSTR Description = NULL;

    if (Kind == PICK_USERS && NetUserGetInfo(Place->Server, Name, 1, (PBYTE *)&User) == NERR_Success)
        Description = TextCopy(User->usri1_comment != NULL ? User->usri1_comment : L"");
    if (Kind == PICK_GROUPS && NetLocalGroupGetInfo(Place->Server, Name, 1, (PBYTE *)&Group) == NERR_Success)
        Description = TextCopy(Group->lgrpi1_comment != NULL ? Group->lgrpi1_comment : L"");
    else if (Kind == PICK_GROUPS && NetGroupGetInfo(Place->Server, Name, 1, (PBYTE *)&Global) == NERR_Success)
        Description = TextCopy(Global->grpi1_comment != NULL ? Global->grpi1_comment : L"");
    if (User != NULL)
        NetApiBufferFree(User);
    if (Group != NULL)
        NetApiBufferFree(Group);
    if (Global != NULL)
        NetApiBufferFree(Global);
    return Description != NULL ? Description : TextCopy(L"");
}

static VOID
FindNamed(const PICKER_PLACE *Place, PPICKER_QUESTION Question)
{
    WCHAR Name[UNLEN + 1], Domain[UNLEN + 1];
    DWORD NameLength = _countof(Name), DomainLength = _countof(Domain), SidLength;
    PCWSTR Asked = Question->Name, Separator = wcschr(Question->Name, L'\\');
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    BOOL Foreign = FALSE;
    SID_NAME_USE Use;
    PWSTR Description;
    ULONG Kind;

    if (Separator != NULL)
    {
        Foreign = wcslen(Place->Name) != (SIZE_T)(Separator - Asked) || !SameText(Asked, Place->Name, (INT)(Separator - Asked));
        if (!Foreign)
            Asked = Separator + 1;
    }
    SidLength = sizeof(Sid);
    if (!LookupAccountNameW(Place->Server, Asked, Sid, &SidLength, Domain, &DomainLength, &Use))
    {
        if (GetLastError() != ERROR_NONE_MAPPED)
            Question->Error = GetLastError();
        else if (Foreign)
            Question->Error = ERROR_NO_SUCH_DOMAIN;
        return;
    }
    if (Foreign && (*GetSidSubAuthorityCount(Sid) < 2 || *GetSidSubAuthority(Sid, 0) == SECURITY_BUILTIN_DOMAIN_RID))
    {
        Question->Error = ERROR_NO_SUCH_DOMAIN;
        return;
    }
    if (Use == SidTypeUser && (Place->Filter & FILTER(DSOP_DOWNLEVEL_FILTER_USERS)))
        Kind = PICK_USERS;
    else if (Use == SidTypeAlias && (Place->Filter & FILTER(DSOP_DOWNLEVEL_FILTER_LOCAL_GROUPS)))
        Kind = PICK_GROUPS;
    else if (Use == SidTypeGroup && (Place->Filter & FILTER(DSOP_DOWNLEVEL_FILTER_GLOBAL_GROUPS)))
        Kind = PICK_GROUPS;
    else
        return;
    if (!(Question->Kinds & Kind))
        return;
    if (*GetSidSubAuthority(Sid, 0) == SECURITY_BUILTIN_DOMAIN_RID)
    {
        if (Place->Filter & FILTER(DSOP_DOWNLEVEL_FILTER_EXCLUDE_BUILTIN_GROUPS))
            return;
        Domain[0] = UNICODE_NULL;
    }
    DomainLength = _countof(Domain);
    if (!LookupAccountSidW(Place->Server, Sid, Name, &NameLength, Domain, &DomainLength, &Use))
    {
        Question->Error = GetLastError();
        return;
    }
    Description = AskDescription(Place, Kind, Name);
    AddFound(Question, Kind, Name, Foreign ? Domain : Place->Name, Description, Sid);
    HeapFree(GetProcessHeap(), 0, Description);
}

static BOOL
JobWanted(PPICKER_JOB Job)
{
    BOOL Wanted;

    EnterCriticalSection(&Job->Lock);
    Wanted = Job->Window != NULL;
    LeaveCriticalSection(&Job->Lock);
    return Wanted;
}

static VOID
FindUsers(PPICKER_JOB Job, PPICKER_QUESTION Question)
{
    DWORD Read, Total, Resume = 0, Index;
    NET_API_STATUS Status;
    PUSER_INFO_1 Users;

    do
    {
        Users = NULL;
        Read = 0;
        Status = NetUserEnum(Job->Place.Server, 1, FILTER_NORMAL_ACCOUNT, (PBYTE *)&Users, MAX_PREFERRED_LENGTH, &Read, &Total, &Resume);
        for (Index = 0; Users != NULL && Index < Read; Index++)
            AddFound(Question, PICK_USERS, Users[Index].usri1_name, Job->Place.Name, Users[Index].usri1_comment, NULL);
        if (Users != NULL)
            NetApiBufferFree(Users);
    } while (Status == ERROR_MORE_DATA && Read != 0 && JobWanted(Job));
    if (Status != NERR_Success && Status != ERROR_MORE_DATA)
        Question->Error = Status;
}

static VOID
FindGroups(PPICKER_JOB Job, PPICKER_QUESTION Question)
{
    PLOCALGROUP_INFO_1 Groups;
    DWORD Read, Total, Index;
    NET_API_STATUS Status;
    DWORD_PTR Resume = 0;

    do
    {
        Groups = NULL;
        Read = 0;
        Status = NetLocalGroupEnum(Job->Place.Server, 1, (PBYTE *)&Groups, MAX_PREFERRED_LENGTH, &Read, &Total, &Resume);
        for (Index = 0; Groups != NULL && Index < Read; Index++)
            AddFound(Question, PICK_GROUPS, Groups[Index].lgrpi1_name, Job->Place.Name, Groups[Index].lgrpi1_comment, NULL);
        if (Groups != NULL)
            NetApiBufferFree(Groups);
    } while (Status == ERROR_MORE_DATA && Read != 0 && JobWanted(Job));
    if (Status != NERR_Success && Status != ERROR_MORE_DATA)
        Question->Error = Status;
}

static VOID
JobRelease(PPICKER_JOB Job)
{
    UINT Index;

    if (InterlockedDecrement(&Job->References) != 0)
        return;
    for (Index = 0; Index < Job->Count; Index++)
    {
        AccountsFree(&Job->Questions[Index].Found);
        HeapFree(GetProcessHeap(), 0, Job->Questions[Index].Name);
    }
    HeapFree(GetProcessHeap(), 0, Job->Place.Server);
    HeapFree(GetProcessHeap(), 0, Job->Place.Name);
    DeleteCriticalSection(&Job->Lock);
    HeapFree(GetProcessHeap(), 0, Job);
}

static DWORD WINAPI
JobThread(PVOID Context)
{
    PPICKER_JOB Job = Context;
    PPICKER_QUESTION Question;
    UINT Index;

    for (Index = 0; Index < Job->Count && JobWanted(Job); Index++)
    {
        Question = &Job->Questions[Index];
        if (Question->Kinds & PICK_WELL_KNOWN)
            FindWellKnown(&Job->Place, Question);
        if (Question->Name != NULL)
        {
            if (Question->Kinds & (PICK_USERS | PICK_GROUPS))
                FindNamed(&Job->Place, Question);
            continue;
        }
        if (Question->Kinds & PICK_USERS)
            FindUsers(Job, Question);
        if ((Question->Kinds & PICK_GROUPS) && JobWanted(Job))
            FindGroups(Job, Question);
    }
    EnterCriticalSection(&Job->Lock);
    if (Job->Window != NULL)
        PostMessageW(Job->Window, Job->Message, (WPARAM)Job, 0);
    LeaveCriticalSection(&Job->Lock);
    JobRelease(Job);
    FreeLibraryAndExitThread(PickerInstance, 0);
}

PPICKER_JOB
JobStart(HWND Window, UINT Message, const PICKER_PLACE *Place, const PICKER_QUESTION *Questions, UINT Count)
{
    PPICKER_JOB Job = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(PICKER_JOB, Questions[Count]));
    BOOL Complete;
    HMODULE Module;
    HANDLE Thread;
    UINT Index;

    if (Job == NULL)
        return NULL;
    InitializeCriticalSection(&Job->Lock);
    Job->References = 1;
    Job->Window = Window;
    Job->Message = Message;
    Job->Count = Count;
    Job->Place.Filter = Place->Filter;
    Job->Place.Name = TextCopy(Place->Name);
    Job->Place.Server = Place->Server != NULL ? TextCopy(Place->Server) : NULL;
    Complete = Job->Place.Name != NULL && (Place->Server == NULL || Job->Place.Server != NULL);
    for (Index = 0; Index < Count; Index++)
    {
        InitializeListHead(&Job->Questions[Index].Found);
        Job->Questions[Index].Kinds = Questions[Index].Kinds;
        if (Questions[Index].Name != NULL)
        {
            Job->Questions[Index].Name = TextCopy(Questions[Index].Name);
            Complete = Complete && Job->Questions[Index].Name != NULL;
        }
    }
    if (Complete && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)JobThread, &Module))
    {
        InterlockedIncrement(&Job->References);
        Thread = CreateThread(NULL, 0, JobThread, Job, 0, NULL);
        if (Thread != NULL)
        {
            CloseHandle(Thread);
            return Job;
        }
        InterlockedDecrement(&Job->References);
        FreeLibrary(Module);
    }
    JobRelease(Job);
    return NULL;
}

PPICKER_QUESTION
JobAnswers(PPICKER_JOB Job)
{
    return Job->Questions;
}

VOID
JobClose(PPICKER_JOB Job)
{
    HWND Window = Job->Window;
    MSG Answer;

    ASSERT(Window != NULL);
    ASSERT(GetWindowThreadProcessId(Window, NULL) == GetCurrentThreadId());
    EnterCriticalSection(&Job->Lock);
    Job->Window = NULL;
    LeaveCriticalSection(&Job->Lock);
    /* an answer that is on its way would be taken for that of a later job at the same address */
    while (PeekMessageW(&Answer, Window, Job->Message, Job->Message, PM_REMOVE | PM_NOYIELD))
        ;
    JobRelease(Job);
}
