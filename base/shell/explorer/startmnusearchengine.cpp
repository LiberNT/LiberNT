/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Asynchronous start menu search corpus scanner
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "precomp.h"
#include "startmnusearchengine.h"

#include <propkey.h>
#include <propsys.h>

#define SM2_SEARCH_MAX_RESULTS 100
#define SM2_SEARCH_PROGRESS_MS 1000

SM2SEARCHITEMDATA::SM2SEARCHITEMDATA() :
    Pidl(NULL), NameHash(0), Category(SM2_SEARCH_CATEGORY_PROGRAM)
{
}

SM2SEARCHITEMDATA::~SM2SEARCHITEMDATA()
{
    if (Pidl)
        ILFree(Pidl);
}

SM2SEARCHITEMDATA::SM2SEARCHITEMDATA(const SM2SEARCHITEMDATA &Other) :
    Name(Other.Name), Path(Other.Path), TargetPath(Other.TargetPath),
    Keywords(Other.Keywords), Pidl(NULL), NameHash(Other.NameHash),
    Category(Other.Category)
{
    if (Other.Pidl)
        Pidl = ILClone(Other.Pidl);
}

SM2SEARCHITEMDATA::SM2SEARCHITEMDATA(SM2SEARCHITEMDATA &&Other) noexcept :
    Name(Other.Name), Path(Other.Path), TargetPath(Other.TargetPath),
    Keywords(Other.Keywords), Pidl(Other.Pidl), NameHash(Other.NameHash),
    Category(Other.Category)
{
    Other.Pidl = NULL;
    Other.NameHash = 0;
}

SM2SEARCHITEMDATA &
SM2SEARCHITEMDATA::operator=(const SM2SEARCHITEMDATA &Other)
{
    if (this == &Other)
        return *this;

    if (Pidl)
        ILFree(Pidl);
    Name = Other.Name;
    Path = Other.Path;
    TargetPath = Other.TargetPath;
    Keywords = Other.Keywords;
    NameHash = Other.NameHash;
    Category = Other.Category;
    Pidl = Other.Pidl ? ILClone(Other.Pidl) : NULL;
    return *this;
}

SM2SEARCHITEMDATA &
SM2SEARCHITEMDATA::operator=(SM2SEARCHITEMDATA &&Other) noexcept
{
    if (this == &Other)
        return *this;

    if (Pidl)
        ILFree(Pidl);
    Name = Other.Name;
    Path = Other.Path;
    TargetPath = Other.TargetPath;
    Keywords = Other.Keywords;
    NameHash = Other.NameHash;
    Category = Other.Category;
    Pidl = Other.Pidl;
    Other.Pidl = NULL;
    Other.NameHash = 0;
    return *this;
}

static VOID
SM2CopyScanItems(SM2SEARCHITEMARRAY &Dest, const SM2SEARCHITEMARRAY &Src)
{
    Dest.SetCount(0);
    for (SIZE_T i = 0; i < Src.GetCount(); i++)
        Dest.Add(Src[i]);
}


CSM2SearchEngine::CSM2SearchEngine() :
    m_NotifyWindow(NULL), m_WakeEvent(NULL), m_ExitEvent(NULL), m_Thread(NULL),
    m_RequestId(0), m_CompletedRequestId(0), m_ScanGeneration(0), m_Exit(0),
    m_ScanRequested(FALSE), m_FinalResults(FALSE)
{
    InitializeCriticalSection(&m_Lock);
    SM2SearchRankInitialize(&m_Ranks);
}

CSM2SearchEngine::~CSM2SearchEngine()
{
    Shutdown();
    DeleteCriticalSection(&m_Lock);
}

BOOL
CSM2SearchEngine::Initialize(HWND NotifyWindow)
{
    DWORD ThreadId;

    if (m_Thread)
        return TRUE;

    m_NotifyWindow = NotifyWindow;
    SM2SearchRankLoad(&m_Ranks, HKEY_CURRENT_USER, SM2_KEY);
    InterlockedExchange(&m_ScanGeneration, 1);
    m_ScanRequested = TRUE;
    m_WakeEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    m_ExitEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!m_WakeEvent || !m_ExitEvent)
        return FALSE;
    m_Thread = CreateThread(NULL, 0, StaticThreadMain, this, 0, &ThreadId);
    if (!m_Thread)
        return FALSE;
    SetEvent(m_WakeEvent);
    return TRUE;
}

VOID
CSM2SearchEngine::Shutdown()
{
    if (m_Thread)
    {
        InterlockedExchange(&m_Exit, 1);
        SetEvent(m_ExitEvent);
        SetEvent(m_WakeEvent);
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
        m_Thread = NULL;
    }
    if (m_WakeEvent)
    {
        CloseHandle(m_WakeEvent);
        m_WakeEvent = NULL;
    }
    if (m_ExitEvent)
    {
        CloseHandle(m_ExitEvent);
        m_ExitEvent = NULL;
    }
}

LONG
CSM2SearchEngine::CurrentRequestId()
{
    return InterlockedCompareExchange(&m_RequestId, 0, 0);
}

LONG
CSM2SearchEngine::CurrentScanGeneration()
{
    return InterlockedCompareExchange(&m_ScanGeneration, 0, 0);
}

UINT
CSM2SearchEngine::RequestSearch(PCWSTR Query)
{
    UINT RequestId;

    EnterCriticalSection(&m_Lock);
    RequestId = (UINT)InterlockedIncrement(&m_RequestId);
    m_PendingQuery = Query ? Query : L"";
    LeaveCriticalSection(&m_Lock);
    SetEvent(m_WakeEvent);
    return RequestId;
}

UINT
CSM2SearchEngine::CancelSearch()
{
    UINT RequestId;

    EnterCriticalSection(&m_Lock);
    RequestId = (UINT)InterlockedIncrement(&m_RequestId);
    m_PendingQuery.Empty();
    m_PublishedResults.SetCount(0);
    m_CompletedRequestId = (LONG)RequestId;
    m_FinalResults = TRUE;
    LeaveCriticalSection(&m_Lock);
    return RequestId;
}

VOID
CSM2SearchEngine::InvalidateCorpus()
{
    InterlockedIncrement(&m_ScanGeneration);
    EnterCriticalSection(&m_Lock);
    m_ScanRequested = TRUE;
    LeaveCriticalSection(&m_Lock);
    SetEvent(m_WakeEvent);
}

VOID
CSM2SearchEngine::NoteLaunch(PCWSTR Name)
{
    ULONG Hash = SM2SearchHashName(Name);

    if (!Hash)
        return;
    EnterCriticalSection(&m_Lock);
    SM2SearchRankAdd(&m_Ranks, Hash);
    SM2SearchRankSave(&m_Ranks, HKEY_CURRENT_USER, SM2_KEY);
    LeaveCriticalSection(&m_Lock);
}

BOOL
CSM2SearchEngine::TakeResults(UINT RequestId,
                              SM2SEARCHITEMARRAY &Results,
                              BOOL *Final)
{
    BOOL Available = FALSE;

    Results.SetCount(0);
    EnterCriticalSection(&m_Lock);
    if (m_CompletedRequestId == (LONG)RequestId)
    {
        SM2CopyScanItems(Results, m_PublishedResults);
        Available = TRUE;
        if (Final)
            *Final = m_FinalResults;
    }
    LeaveCriticalSection(&m_Lock);
    return Available;
}

ULONG
CSM2SearchEngine::LookupRank(ULONG Hash)
{
    ULONG Rank;

    EnterCriticalSection(&m_Lock);
    Rank = SM2SearchRankLookup(&m_Ranks, Hash);
    LeaveCriticalSection(&m_Lock);
    return Rank;
}

VOID
CSM2SearchEngine::PublishResults(UINT RequestId,
                                 SM2SEARCHITEMARRAY &Results,
                                 BOOL Final)
{
    BOOL Publish = FALSE;

    EnterCriticalSection(&m_Lock);
    if (CurrentRequestId() == (LONG)RequestId)
    {
        SM2CopyScanItems(m_PublishedResults, Results);
        m_CompletedRequestId = (LONG)RequestId;
        m_FinalResults = Final;
        Publish = TRUE;
    }
    LeaveCriticalSection(&m_Lock);

    if (Publish && m_NotifyWindow)
        PostMessageW(m_NotifyWindow, SM2M_SEARCHCOMPLETE, (WPARAM)RequestId, (LPARAM)Final);
}

static BOOL
SM2ResolveCommandPath(PCWSTR Query, PWSTR Path, DWORD cchPath)
{
    WCHAR File[MAX_PATH];
    WCHAR Key[MAX_PATH + 64];
    DWORD cb = cchPath * sizeof(WCHAR);
    DWORD Attributes;

    if (!Query || !Query[0] || StrPBrkW(Query, L"\\/:*?\"<>| \t") ||
        FAILED(StringCchCopyW(File, _countof(File), Query)))
    {
        return FALSE;
    }
    if (!*PathFindExtensionW(File) &&
        FAILED(StringCchCatW(File, _countof(File), L".exe")))
    {
        return FALSE;
    }
    if (lstrcmpiW(PathFindExtensionW(File), L".exe"))
        return FALSE;

    Path[0] = UNICODE_NULL;
    if (SUCCEEDED(StringCchPrintfW(Key, _countof(Key),
                                   L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%s", File)) &&
        SHGetValueW(HKEY_LOCAL_MACHINE, Key, NULL, NULL, Path, &cb) == ERROR_SUCCESS &&
        cb >= sizeof(WCHAR))
    {
        Path[cchPath - 1] = UNICODE_NULL;
        PathUnquoteSpacesW(Path);
    }
    else
    {
        DWORD Length = SearchPathW(NULL, File, NULL, cchPath, Path, NULL);
        if (!Length || Length >= cchPath)
            return FALSE;
    }

    Attributes = GetFileAttributesW(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL
SM2NormalizeCommandPath(PCWSTR Path, CStringW &Normalized)
{
    WCHAR Expanded[MAX_PATH];
    WCHAR Full[MAX_PATH];
    PCWSTR UsePath = Path;
    DWORD Length;

    Length = ExpandEnvironmentStringsW(Path, Expanded, _countof(Expanded));
    if (Length && Length <= _countof(Expanded))
        UsePath = Expanded;
    Length = GetFullPathNameW(UsePath, _countof(Full), Full, NULL);
    if (Length && Length < _countof(Full))
        Normalized = Full;
    else
        Normalized = UsePath;
    return !Normalized.IsEmpty();
}

static BOOL
SM2CreateCommandItem(PCWSTR Query, SM2SEARCHITEMDATA &Item)
{
    WCHAR Path[MAX_PATH];

    if (!SM2ResolveCommandPath(Query, Path, _countof(Path)))
        return FALSE;

    Item.Path = Path;
    if (!SM2NormalizeCommandPath(Path, Item.TargetPath))
        Item.TargetPath = Path;
    Item.Name = PathFindFileNameW(Path);
    PathRemoveExtensionW(Item.Name.GetBuffer());
    Item.Name.ReleaseBuffer();
    Item.Category = SM2_SEARCH_CATEGORY_PROGRAM;
    Item.NameHash = SM2SearchHashName(Item.Name);
    return !Item.Name.IsEmpty();
}

static BOOL
SM2SameCommandTarget(const SM2SEARCHITEMDATA &Item, PCWSTR CommandPath)
{
    PCWSTR Target = Item.TargetPath.IsEmpty() ? (PCWSTR)Item.Path : (PCWSTR)Item.TargetPath;

    return !lstrcmpiW(PathFindFileNameW(Target), PathFindFileNameW(CommandPath));
}

VOID
CSM2SearchEngine::BuildResults(PCWSTR Query, UINT RequestId,
                               const SM2SEARCHITEMARRAY &Items,
                               SM2SEARCHITEMARRAY &Results)
{
    CAtlArray<SM2SEARCHCORPUSITEM> Corpus;
    CAtlArray<SM2SEARCHRESULT> Ranked;
    SM2SEARCHITEMDATA Command;
    BOOL HasCommand = FALSE;
    SIZE_T Count;
    SIZE_T i;

    Results.SetCount(0);
    if (!Query || !*Query)
        return;

    HasCommand = SM2CreateCommandItem(Query, Command);
    for (i = 0; i < Items.GetCount(); i++)
    {
        SM2SEARCHCORPUSITEM CorpusItem;

        if (CurrentRequestId() != (LONG)RequestId)
            return;
        CorpusItem.Name = Items[i].Name;
        CorpusItem.Keywords = Items[i].Keywords;
        CorpusItem.UsageRank = LookupRank(Items[i].NameHash);
        CorpusItem.Category = Items[i].Category;
        Corpus.Add(CorpusItem);
    }

    if (!Ranked.SetCount(Corpus.GetCount()))
        return;
    Count = Corpus.GetCount() ? SM2SearchBuildRankedResults(Query, Corpus.GetData(), Corpus.GetCount(),
                                                             Ranked.GetData(), Ranked.GetCount()) : 0;
    if (HasCommand)
        Results.Add(Command);

    for (i = 0; i < Count && Results.GetCount() < SM2_SEARCH_MAX_RESULTS; i++)
    {
        const SM2SEARCHITEMDATA &Item = Items[Ranked[i].Index];

        if (HasCommand && SM2SameCommandTarget(Item, Command.TargetPath))
            continue;
        Results.Add(Item);
    }
}

BOOL
CSM2SearchEngine::ScanCancelled(LONG Generation)
{
    return InterlockedCompareExchange(&m_Exit, 0, 0) != 0 ||
           CurrentScanGeneration() != Generation;
}

VOID
CSM2SearchEngine::MaybePublishProgress(const SM2SEARCHITEMARRAY &Items,
                                       PCWSTR Query, UINT RequestId, DWORD *LastRefresh)
{
    DWORD Now = GetTickCount();
    SM2SEARCHITEMARRAY Results;

    CStringW LatestQuery;
    UINT LatestRequestId;

    (void)Query;
    (void)RequestId;
    if (Now - *LastRefresh < SM2_SEARCH_PROGRESS_MS)
        return;
    *LastRefresh = Now;

    EnterCriticalSection(&m_Lock);
    LatestQuery = m_PendingQuery;
    LeaveCriticalSection(&m_Lock);
    LatestRequestId = (UINT)CurrentRequestId();
    if (!LatestRequestId || LatestQuery.IsEmpty())
        return;

    BuildResults(LatestQuery, LatestRequestId, Items, Results);
    PublishResults(LatestRequestId, Results, FALSE);
}

static CStringW
SM2ShellItemText(IShellItem *ShellItem, SIGDN NameForm)
{
    PWSTR Text = NULL;
    CStringW Result;

    if (SUCCEEDED(ShellItem->GetDisplayName(NameForm, &Text)) && Text)
    {
        Result = Text;
        CoTaskMemFree(Text);
    }
    return Result;
}

static VOID
SM2RemoveLinkExtension(CStringW &Name)
{
    LPWSTR Extension = PathFindExtensionW(Name);

    if (!lstrcmpiW(Extension, L".lnk") || !lstrcmpiW(Extension, L".url"))
    {
        PathRemoveExtensionW(Name.GetBuffer());
        Name.ReleaseBuffer();
    }
}

static VOID
SM2AppendKeyword(CStringW &Keywords, PCWSTR Keyword)
{
    if (!Keyword || !*Keyword)
        return;
    if (!Keywords.IsEmpty())
        Keywords += L';';
    Keywords += Keyword;
}

static VOID
SM2ReadKeywords(IShellItem *ShellItem, CStringW &Keywords)
{
    CComPtr<IShellItem2> ShellItem2;
    PROPVARIANT Value;
    HRESULT hr;
    ULONG i;

    if (FAILED(ShellItem->QueryInterface(IID_PPV_ARG(IShellItem2, &ShellItem2))) || !ShellItem2)
        return;
    PropVariantInit(&Value);
    hr = ShellItem2->GetProperty(PKEY_Keywords, &Value);
    if (FAILED(hr) || Value.vt == VT_EMPTY)
    {
        PropVariantClear(&Value);
        PropVariantInit(&Value);
        hr = ShellItem2->GetProperty(PKEY_HighKeywords, &Value);
    }
    if (SUCCEEDED(hr))
    {
        if (Value.vt == VT_LPWSTR)
            SM2AppendKeyword(Keywords, Value.pwszVal);
        else if (Value.vt == VT_BSTR)
            SM2AppendKeyword(Keywords, Value.bstrVal);
        else if (Value.vt == (VT_VECTOR | VT_LPWSTR))
        {
            for (i = 0; i < Value.calpwstr.cElems; i++)
                SM2AppendKeyword(Keywords, Value.calpwstr.pElems[i]);
        }
        else if (Value.vt == (VT_VECTOR | VT_BSTR))
        {
            for (i = 0; i < Value.cabstr.cElems; i++)
                SM2AppendKeyword(Keywords, Value.cabstr.pElems[i]);
        }
    }
    PropVariantClear(&Value);
}

static VOID
SM2ReadLinkTarget(PCWSTR Path, CStringW &TargetPath)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> Persist;
    WCHAR Target[MAX_PATH] = L"";

    if (lstrcmpiW(PathFindExtensionW(Path), L".lnk") != 0 ||
        FAILED(Link.CoCreateInstance(CLSID_ShellLink, IID_IShellLinkW)) ||
        FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &Persist))) ||
        FAILED(Persist->Load(Path, STGM_READ)) ||
        FAILED(Link->GetPath(Target, _countof(Target), NULL, 0)) ||
        !Target[0])
    {
        return;
    }
    SM2NormalizeCommandPath(Target, TargetPath);
}

static BOOL
SM2AcceptScanName(PCWSTR Name, UINT Category)
{
    PCWSTR Extension;

    if (!Name || !*Name)
        return FALSE;
    if (Category == SM2_SEARCH_CATEGORY_SETTING)
        return TRUE;
    Extension = PathFindExtensionW(Name);
    return !lstrcmpiW(Extension, L".lnk") || !lstrcmpiW(Extension, L".url") ||
           !*Extension;
}

static BOOL
SM2ScanItemExists(const SM2SEARCHITEMARRAY &Items,
                  const SM2SEARCHITEMDATA &NewItem)
{
    SIZE_T i;

    for (i = 0; i < Items.GetCount(); i++)
    {
        PCWSTR OldIdentity;
        PCWSTR NewIdentity;

        if (Items[i].Category != NewItem.Category ||
            Items[i].Name.CompareNoCase(NewItem.Name) != 0)
        {
            continue;
        }
        if (NewItem.Category == SM2_SEARCH_CATEGORY_SETTING)
            return TRUE;
        OldIdentity = Items[i].TargetPath.IsEmpty() ? (PCWSTR)Items[i].Path : (PCWSTR)Items[i].TargetPath;
        NewIdentity = NewItem.TargetPath.IsEmpty() ? (PCWSTR)NewItem.Path : (PCWSTR)NewItem.TargetPath;
        if (!lstrcmpiW(OldIdentity, NewIdentity))
            return TRUE;
    }
    return FALSE;
}

VOID
CSM2SearchEngine::AddScanItem(IShellItem *ShellItem, UINT Category,
                              SM2SEARCHITEMARRAY &Items,
                              PCWSTR Query, UINT RequestId, DWORD *LastRefresh)
{
    SM2SEARCHITEMDATA Item;
    PIDLIST_ABSOLUTE Pidl = NULL;

    Item.Name = SM2ShellItemText(ShellItem, SIGDN_PARENTRELATIVEEDITING);
    if (Item.Name.IsEmpty())
        Item.Name = SM2ShellItemText(ShellItem, SIGDN_NORMALDISPLAY);
    if (!SM2AcceptScanName(Item.Name, Category))
        return;
    SM2RemoveLinkExtension(Item.Name);
    Item.Path = SM2ShellItemText(ShellItem, SIGDN_DESKTOPABSOLUTEPARSING);
    if (FAILED(SHGetIDListFromObject(ShellItem, &Pidl)))
        Pidl = NULL;
    Item.Pidl = Pidl;
    Item.Category = Category;
    Item.NameHash = SM2SearchHashName(Item.Name);
    SM2ReadKeywords(ShellItem, Item.Keywords);
    SM2ReadLinkTarget(Item.Path, Item.TargetPath);

    if (!Item.Name.IsEmpty() && !SM2ScanItemExists(Items, Item))
    {
        Items.Add(Item);
        MaybePublishProgress(Items, Query, RequestId, LastRefresh);
    }
}

VOID
CSM2SearchEngine::CollectScanFolder(IShellItem *Folder, BOOL Recursive, BOOL IncludeFolders,
                                    UINT Category, SM2SEARCHITEMARRAY &Items,
                                    LONG Generation, PCWSTR Query, UINT RequestId,
                                    DWORD *LastRefresh)
{
    CComPtr<IEnumShellItems> EnumItems;
    HRESULT hr;

    if (!Folder || ScanCancelled(Generation))
        return;
    hr = Folder->BindToHandler(NULL, BHID_EnumItems, IID_PPV_ARG(IEnumShellItems, &EnumItems));
    if (FAILED(hr) || !EnumItems)
        return;

    for (;;)
    {
        CComPtr<IShellItem> Child;
        SFGAOF Attributes = 0;

        if (ScanCancelled(Generation))
            break;
        hr = EnumItems->Next(1, &Child, NULL);
        if (hr != S_OK || !Child)
            break;
        if (FAILED(Child->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM | SFGAO_LINK | SFGAO_HIDDEN,
                                        &Attributes)))
        {
            continue;
        }
        if (Attributes & SFGAO_HIDDEN)
            continue;
        if ((Attributes & (SFGAO_FOLDER | SFGAO_STREAM | SFGAO_LINK)) == SFGAO_FOLDER)
        {
            if (Recursive)
                CollectScanFolder(Child, Recursive, IncludeFolders, Category, Items,
                                  Generation, Query, RequestId, LastRefresh);
            if (!IncludeFolders)
                continue;
        }
        if (ScanCancelled(Generation))
            break;
        AddScanItem(Child, Category, Items, Query, RequestId, LastRefresh);
    }
}

VOID
CSM2SearchEngine::ScanCorpus(SM2SEARCHITEMARRAY &Items, LONG Generation,
                             PCWSTR Query, UINT RequestId)
{
    static const KNOWNFOLDERID *ProgramFolders[] =
    {
        &FOLDERID_StartMenu,
        &FOLDERID_CommonStartMenu,
        &FOLDERID_Games
    };
    static const KNOWNFOLDERID *SettingsFolders[] =
    {
        &FOLDERID_ControlPanelFolder,
        &FOLDERID_AdminTools,
        &FOLDERID_CommonAdminTools
    };
    DWORD LastRefresh = GetTickCount() - SM2_SEARCH_PROGRESS_MS;
    BOOL NoCommon = SHRestricted(REST_NOCOMMONGROUPS) != 0;
    SIZE_T i;

    for (i = 0; i < _countof(ProgramFolders) && !ScanCancelled(Generation); i++)
    {
        CComPtr<IShellItem> Folder;

        if (NoCommon && ProgramFolders[i] == &FOLDERID_CommonStartMenu)
            continue;
        HRESULT FolderHr = SHGetKnownFolderItem(*ProgramFolders[i], KF_FLAG_DEFAULT, NULL,
                                                IID_PPV_ARG(IShellItem, &Folder));
        if (SUCCEEDED(FolderHr))
        {
            CollectScanFolder(Folder, TRUE, FALSE, SM2_SEARCH_CATEGORY_PROGRAM, Items,
                              Generation, Query, RequestId, &LastRefresh);
        }
    }

    for (i = 0; i < _countof(SettingsFolders) && !ScanCancelled(Generation); i++)
    {
        CComPtr<IShellItem> Folder;
        BOOL IncludeFolders = SettingsFolders[i] == &FOLDERID_ControlPanelFolder;

        if (NoCommon && SettingsFolders[i] == &FOLDERID_CommonAdminTools)
            continue;
        HRESULT FolderHr = SHGetKnownFolderItem(*SettingsFolders[i], KF_FLAG_DEFAULT, NULL,
                                                IID_PPV_ARG(IShellItem, &Folder));
        if (SUCCEEDED(FolderHr))
        {
            CollectScanFolder(Folder, !IncludeFolders, IncludeFolders,
                              SM2_SEARCH_CATEGORY_SETTING, Items,
                              Generation, Query, RequestId, &LastRefresh);
        }
    }

    if (!ScanCancelled(Generation))
    {
        CComPtr<IShellItem> Folder;
        HKEY ShellFolderKey;

        if (RegOpenKeyExW(HKEY_CLASSES_ROOT,
                          L"CLSID\\{ED7BA470-8E54-465E-825C-99712043E01C}\\ShellFolder",
                          0, KEY_READ, &ShellFolderKey) == ERROR_SUCCESS)
        {
            RegCloseKey(ShellFolderKey);
            if (SUCCEEDED(SHCreateItemFromParsingName(L"shell:::{ED7BA470-8E54-465E-825C-99712043E01C}",
                                                      NULL, IID_PPV_ARG(IShellItem, &Folder))))
            {
                CollectScanFolder(Folder, FALSE, FALSE, SM2_SEARCH_CATEGORY_SETTING, Items,
                                  Generation, Query, RequestId, &LastRefresh);
            }
        }
    }
}

DWORD
CSM2SearchEngine::ThreadMain()
{
    HANDLE Events[2];
    HRESULT ComResult;

    Events[0] = m_WakeEvent;
    Events[1] = m_ExitEvent;
    ComResult = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    for (;;)
    {
        BOOL ScanNeeded;
        LONG Generation;
        UINT RequestId;
        CStringW Query;
        CStringW ProgressQuery;
        UINT ProgressRequestId;

        if (WaitForMultipleObjects(_countof(Events), Events, FALSE, INFINITE) != WAIT_OBJECT_0 ||
            InterlockedCompareExchange(&m_Exit, 0, 0))
        {
            break;
        }

        for (;;)
        {
            SM2SEARCHITEMARRAY Results;

            EnterCriticalSection(&m_Lock);
            ScanNeeded = m_ScanRequested;
            if (ScanNeeded)
                m_ScanRequested = FALSE;
            Generation = CurrentScanGeneration();
            ProgressRequestId = (UINT)CurrentRequestId();
            ProgressQuery = m_PendingQuery;
            LeaveCriticalSection(&m_Lock);

            if (ScanNeeded)
            {
                SM2SEARCHITEMARRAY Scanned;

                ScanCorpus(Scanned, Generation, ProgressQuery, ProgressRequestId);
                EnterCriticalSection(&m_Lock);
                if (!InterlockedCompareExchange(&m_Exit, 0, 0) &&
                    CurrentScanGeneration() == Generation)
                    SM2CopyScanItems(m_Corpus, Scanned);
                LeaveCriticalSection(&m_Lock);
                if (ScanCancelled(Generation))
                    continue;
            }

            EnterCriticalSection(&m_Lock);
            RequestId = (UINT)CurrentRequestId();
            Query = m_PendingQuery;
            LeaveCriticalSection(&m_Lock);

            BuildResults(Query, RequestId, m_Corpus, Results);
            PublishResults(RequestId, Results, TRUE);

            EnterCriticalSection(&m_Lock);
            ScanNeeded = m_ScanRequested;
            LeaveCriticalSection(&m_Lock);
            if (!ScanNeeded || InterlockedCompareExchange(&m_Exit, 0, 0))
                break;
        }
    }

    if (SUCCEEDED(ComResult))
        CoUninitialize();
    return 0;
}

DWORD WINAPI
CSM2SearchEngine::StaticThreadMain(LPVOID Parameter)
{
    return ((CSM2SearchEngine *)Parameter)->ThreadMain();
}
