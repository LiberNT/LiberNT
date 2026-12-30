/*
 * PROJECT:     LiberNT Data Driven Disk Cleaner
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The cleanup handler that takes what it deletes from its registry key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dataclen.h"

#define DDEVCF_DOSUBDIRS           0x00000001
#define DDEVCF_REMOVEAFTERCLEAN    0x00000002
#define DDEVCF_REMOVEREADONLY      0x00000004
#define DDEVCF_REMOVESYSTEM        0x00000008
#define DDEVCF_REMOVEHIDDEN        0x00000010
#define DDEVCF_DONTSHOWIFZERO      0x00000020
#define DDEVCF_REMOVEDIRS          0x00000040
#define DDEVCF_RUNIFOUTOFDISKSPACE 0x00000080
#define DDEVCF_REMOVEPARENTDIR     0x00000100
/* Not documented: Windows 11 answers S_FALSE to a caller that is not elevated */
#define DDEVCF_NEEDS_ELEVATION     0x00000200

#define TICKS_PER_DAY 864000000000ULL
#define REPORT_INTERVAL 100

typedef struct _CLEANER
{
    IEmptyVolumeCache Interface;
    LONG References;
    PWSTR Folders;
    PWSTR Files;
    DWORD Flags;
    ULONGLONG Newest;
    IEmptyVolumeCacheCallBack *Callback;
    DWORD LastReport;
    BOOL Purge;
    BOOL Purged;
    ULONGLONG Used;
    ULONGLONG Freed;
} CLEANER, *PCLEANER;

static PCLEANER
CleanerFromInterface(IEmptyVolumeCache *This)
{
    return CONTAINING_RECORD(This, CLEANER, Interface);
}

static PVOID
Allocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

static VOID
Free(PVOID Memory)
{
    if (Memory)
        HeapFree(GetProcessHeap(), 0, Memory);
}

static PWSTR
JoinPath(PCWSTR Folder, PCWSTR Name)
{
    SIZE_T Length = wcslen(Folder), Size = Length + wcslen(Name) + 2;
    PWSTR Path = Allocate(Size * sizeof(WCHAR));

    if (!Path)
        return NULL;
    StringCchCopyW(Path, Size, Folder);
    if (Length && Path[Length - 1] != L'\\')
        StringCchCatW(Path, Size, L"\\");
    StringCchCatW(Path, Size, Name);
    return Path;
}

static BOOL
ReportScan(PCLEANER Cleaner, DWORD Flags)
{
    DWORD Now = GetTickCount();

    if (!Cleaner->Callback || (!Flags && Now - Cleaner->LastReport < REPORT_INTERVAL))
        return TRUE;
    Cleaner->LastReport = Now;
    return IEmptyVolumeCacheCallBack_ScanProgress(Cleaner->Callback, Cleaner->Used, Flags, NULL) != E_ABORT;
}

static BOOL
ReportPurge(PCLEANER Cleaner, DWORD Flags)
{
    ULONGLONG Left = Cleaner->Used > Cleaner->Freed ? Cleaner->Used - Cleaner->Freed : 0;

    if (!Cleaner->Callback)
        return TRUE;
    return IEmptyVolumeCacheCallBack_PurgeProgress(Cleaner->Callback, Cleaner->Freed, Left, Flags, NULL) != E_ABORT;
}

static BOOL
IsEverything(PCWSTR Pattern)
{
    return !wcscmp(Pattern, L"*") || !wcscmp(Pattern, L"*.*");
}

static BOOL
MatchesList(PCLEANER Cleaner, PCWSTR Name)
{
    PCWSTR Pattern;

    for (Pattern = Cleaner->Files; *Pattern; Pattern += wcslen(Pattern) + 1)
        if (IsEverything(Pattern) || PathMatchSpecW(Name, Pattern))
            return TRUE;
    return FALSE;
}

static BOOL
ListHasEverything(PCLEANER Cleaner)
{
    PCWSTR Pattern;

    for (Pattern = Cleaner->Files; *Pattern; Pattern += wcslen(Pattern) + 1)
        if (IsEverything(Pattern))
            return TRUE;
    return FALSE;
}

static ULONGLONG
Later(const FILETIME *First, const FILETIME *Second)
{
    const FILETIME *Time = CompareFileTime(First, Second) > 0 ? First : Second;

    return ((ULONGLONG)Time->dwHighDateTime << 32) | Time->dwLowDateTime;
}

static BOOL
MayRemove(PCLEANER Cleaner, DWORD Attributes, ULONGLONG LastUse)
{
    if ((Attributes & FILE_ATTRIBUTE_READONLY) && !(Cleaner->Flags & DDEVCF_REMOVEREADONLY))
        return FALSE;
    if ((Attributes & FILE_ATTRIBUTE_SYSTEM) && !(Cleaner->Flags & DDEVCF_REMOVESYSTEM))
        return FALSE;
    if ((Attributes & FILE_ATTRIBUTE_HIDDEN) && !(Cleaner->Flags & DDEVCF_REMOVEHIDDEN))
        return FALSE;
    return !Cleaner->Newest || LastUse <= Cleaner->Newest;
}

static BOOL
TakeFile(PCLEANER Cleaner, PCWSTR Path, const WIN32_FIND_DATAW *Data)
{
    ULONGLONG Size = ((ULONGLONG)Data->nFileSizeHigh << 32) | Data->nFileSizeLow;
    BOOL ReadOnly = (Data->dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;

    if (!Cleaner->Purge)
    {
        Cleaner->Used += Size;
        return ReportScan(Cleaner, 0);
    }
    if (ReadOnly)
        SetFileAttributesW(Path, Data->dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
    if (DeleteFileW(Path))
        Cleaner->Freed += Size;
    else if (ReadOnly)
        SetFileAttributesW(Path, Data->dwFileAttributes);
    return ReportPurge(Cleaner, 0);
}

static BOOL
Walk(PCLEANER Cleaner, PCWSTR Folder)
{
    WIN32_FIND_DATAW Data;
    BOOL Go = TRUE;
    HANDLE Find;
    PWSTR Path;

    Path = JoinPath(Folder, L"*");
    if (!Path)
        return TRUE;
    Find = FindFirstFileW(Path, &Data);
    Free(Path);
    if (Find == INVALID_HANDLE_VALUE)
        return TRUE;

    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;

        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            /* A link is never followed: what it points to belongs to someone else */
            if (!(Cleaner->Flags & DDEVCF_DOSUBDIRS) || (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                continue;
            Path = JoinPath(Folder, Data.cFileName);
            if (!Path)
                continue;
            Go = Walk(Cleaner, Path);
            /* Only a directory that is empty by now goes away, the call fails for any other */
            if (Go && Cleaner->Purge && (Cleaner->Flags & DDEVCF_REMOVEDIRS) && ListHasEverything(Cleaner) &&
                MayRemove(Cleaner, Data.dwFileAttributes, Later(&Data.ftCreationTime, &Data.ftLastWriteTime)))
            {
                RemoveDirectoryW(Path);
            }
            Free(Path);
        }
        else if (MatchesList(Cleaner, Data.cFileName) &&
                 MayRemove(Cleaner, Data.dwFileAttributes, Later(&Data.ftLastAccessTime, &Data.ftLastWriteTime)))
        {
            Path = JoinPath(Folder, Data.cFileName);
            if (!Path)
                continue;
            Go = TakeFile(Cleaner, Path, &Data);
            Free(Path);
        }
    } while (Go && FindNextFileW(Find, &Data));

    FindClose(Find);
    return Go;
}

static VOID
WalkFolders(PCLEANER Cleaner)
{
    PCWSTR Folder;

    if (!Cleaner->Folders || !Cleaner->Files)
        return;
    for (Folder = Cleaner->Folders; *Folder; Folder += wcslen(Folder) + 1)
    {
        if (!Walk(Cleaner, Folder))
            break;
        if (Cleaner->Purge && (Cleaner->Flags & DDEVCF_REMOVEPARENTDIR))
            RemoveDirectoryW(Folder);
    }
}

static DWORD
ReadNumber(HKEY Key, PCWSTR Name)
{
    DWORD Value, Size = sizeof(Value);

    if (RegGetValueW(Key, NULL, Name, RRF_RT_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS || Size != sizeof(Value))
        return 0;
    return Value;
}

/* Returns a list of strings that ends with an empty one. A plain string is split at the separators */
static PWSTR
ReadList(HKEY Key, PCWSTR Name, PCWSTR Separators, PDWORD Type)
{
    DWORD Size = 0;
    PWSTR Text, Expanded;

    if (RegQueryValueExW(Key, Name, NULL, Type, NULL, &Size) != ERROR_SUCCESS ||
        (*Type != REG_SZ && *Type != REG_EXPAND_SZ && *Type != REG_MULTI_SZ))
    {
        return NULL;
    }
    Text = Allocate(Size + 2 * sizeof(WCHAR));
    if (!Text || RegQueryValueExW(Key, Name, NULL, Type, (PBYTE)Text, &Size) != ERROR_SUCCESS)
    {
        Free(Text);
        return NULL;
    }
    if (*Type == REG_MULTI_SZ)
        return Text;

    Size = ExpandEnvironmentStringsW(Text, NULL, 0);
    Expanded = Allocate((Size + 1) * sizeof(WCHAR));
    if (Expanded && Size && ExpandEnvironmentStringsW(Text, Expanded, Size))
    {
        PWSTR Read = Expanded, Write = Expanded;

        /* No empty string may be left between two separators: it would end the list */
        for (; *Read; Read++)
        {
            if (!wcschr(Separators, *Read))
                *Write++ = *Read;
            else if (Write != Expanded && Write[-1])
                *Write++ = UNICODE_NULL;
        }
        *Write++ = UNICODE_NULL;
        *Write = UNICODE_NULL;
    }
    else
    {
        Free(Expanded);
        Expanded = NULL;
    }
    Free(Text);
    return Expanded;
}

/* Keeps the folders that are on the volume, and gives ?: its letter */
static PWSTR
SelectFolders(HKEY Key, PCWSTR List, WCHAR Drive)
{
    WCHAR Base[MAX_PATH] = L"";
    SIZE_T Size = 1, Used = 0;
    DWORD Csidl = ReadNumber(Key, L"CSIDL");
    PWSTR Folders;
    PCWSTR Item;

    if (Csidl && SHGetFolderPathW(NULL, Csidl, NULL, SHGFP_TYPE_CURRENT, Base) != S_OK)
        return NULL;
    for (Item = List; *Item; Item += wcslen(Item) + 1)
        Size += wcslen(Item) + _countof(Base) + 2;
    Folders = Allocate(Size * sizeof(WCHAR));
    if (!Folders)
        return NULL;

    for (Item = List; *Item; Item += wcslen(Item) + 1)
    {
        PWSTR Folder = Folders + Used;

        if (Base[0])
        {
            StringCchPrintfW(Folder, Size - Used, L"%s\\%s", Base, *Item == L'\\' ? Item + 1 : Item);
            PathRemoveBackslashW(Folder);
        }
        else
        {
            StringCchCopyW(Folder, Size - Used, Item);
        }
        if (Folder[0] == L'?' && Folder[1] == L':')
            Folder[0] = Drive;
        if (Folder[1] == L':' && Folder[2] == L'\\' && towupper(Folder[0]) == towupper(Drive))
            Used += wcslen(Folder) + 1;
        else
            *Folder = UNICODE_NULL;
    }
    Folders[Used] = UNICODE_NULL;
    if (Used)
        return Folders;
    Free(Folders);
    return NULL;
}

static BOOL
IsElevated(VOID)
{
    TOKEN_ELEVATION Elevation = { 0 };
    DWORD Size;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (!GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size))
        Elevation.TokenIsElevated = FALSE;
    CloseHandle(Token);
    return Elevation.TokenIsElevated != 0;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_QueryInterface(IEmptyVolumeCache *This, REFIID Iid, PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IEmptyVolumeCache))
    {
        *Object = This;
        IEmptyVolumeCache_AddRef(This);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Cleaner_AddRef(IEmptyVolumeCache *This)
{
    return InterlockedIncrement(&CleanerFromInterface(This)->References);
}

static ULONG STDMETHODCALLTYPE
Cleaner_Release(IEmptyVolumeCache *This)
{
    PCLEANER Cleaner = CleanerFromInterface(This);
    LONG References = InterlockedDecrement(&Cleaner->References);

    if (!References)
    {
        Free(Cleaner->Folders);
        Free(Cleaner->Files);
        Free(Cleaner);
        InterlockedDecrement(&ObjectCount);
    }
    return References;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_Initialize(IEmptyVolumeCache *This, HKEY Key, LPCWSTR Volume, LPWSTR *Name, LPWSTR *Description, DWORD *Flags)
{
    PCLEANER Cleaner = CleanerFromInterface(This);
    DWORD Mode, Type, Days;
    PWSTR List;

    if (!Volume || !Name || !Description || !Flags)
        return E_POINTER;
    Mode = *Flags;
    *Flags = 0;
    *Name = NULL;
    *Description = NULL;

    Free(Cleaner->Folders);
    Free(Cleaner->Files);
    Cleaner->Folders = NULL;
    Cleaner->Files = NULL;
    Cleaner->Newest = 0;
    Cleaner->Purged = FALSE;
    Cleaner->Used = Cleaner->Freed = 0;
    Cleaner->Flags = ReadNumber(Key, L"Flags");
    if (Cleaner->Flags & DDEVCF_DONTSHOWIFZERO)
        *Flags |= EVCF_DONTSHOWIFZERO;
    if (Mode & EVCF_SETTINGSMODE)
    {
        *Flags |= EVCF_SETTINGSMODE;
        return S_OK;
    }
    if ((Cleaner->Flags & DDEVCF_RUNIFOUTOFDISKSPACE) && !(Mode & EVCF_OUTOFDISKSPACE))
        return S_FALSE;
    if ((Cleaner->Flags & DDEVCF_NEEDS_ELEVATION) && !IsElevated())
        return S_FALSE;

    Days = ReadNumber(Key, L"LastAccess");
    if (Days)
    {
        FILETIME Now;

        GetSystemTimeAsFileTime(&Now);
        Cleaner->Newest = (((ULONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime) - Days * TICKS_PER_DAY;
    }

    List = ReadList(Key, L"Folder", L"|", &Type);
    if (List)
        Cleaner->Folders = SelectFolders(Key, List, Volume[0]);
    Free(List);
    if (!Cleaner->Folders)
        return S_FALSE;

    Cleaner->Files = ReadList(Key, L"FileList", L"|:", &Type);
    /* Windows 11 takes only the first string of a list */
    if (Cleaner->Files && Type == REG_MULTI_SZ && *Cleaner->Files)
        Cleaner->Files[wcslen(Cleaner->Files) + 1] = UNICODE_NULL;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_GetSpaceUsed(IEmptyVolumeCache *This, DWORDLONG *Used, IEmptyVolumeCacheCallBack *Callback)
{
    PCLEANER Cleaner = CleanerFromInterface(This);

    if (!Used)
        return E_POINTER;
    Cleaner->Callback = Callback;
    Cleaner->LastReport = GetTickCount();
    Cleaner->Purge = FALSE;
    Cleaner->Used = 0;
    WalkFolders(Cleaner);
    ReportScan(Cleaner, EVCCBF_LASTNOTIFICATION);
    Cleaner->Callback = NULL;
    *Used = Cleaner->Used;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_Purge(IEmptyVolumeCache *This, DWORDLONG ToFree, IEmptyVolumeCacheCallBack *Callback)
{
    PCLEANER Cleaner = CleanerFromInterface(This);

    Cleaner->Callback = Callback;
    Cleaner->Purge = TRUE;
    Cleaner->Freed = 0;
    WalkFolders(Cleaner);
    ReportPurge(Cleaner, EVCCBF_LASTNOTIFICATION);
    Cleaner->Callback = NULL;
    Cleaner->Purged = TRUE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_ShowProperties(IEmptyVolumeCache *This, HWND Window)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Cleaner_Deactivate(IEmptyVolumeCache *This, DWORD *Flags)
{
    PCLEANER Cleaner = CleanerFromInterface(This);

    if (!Flags)
        return E_POINTER;
    *Flags = Cleaner->Purged && (Cleaner->Flags & DDEVCF_REMOVEAFTERCLEAN) ? EVCF_REMOVEFROMLIST : 0;
    return S_OK;
}

static const IEmptyVolumeCacheVtbl CleanerVtbl =
{
    Cleaner_QueryInterface,
    Cleaner_AddRef,
    Cleaner_Release,
    Cleaner_Initialize,
    Cleaner_GetSpaceUsed,
    Cleaner_Purge,
    Cleaner_ShowProperties,
    Cleaner_Deactivate
};

HRESULT
CreateCleaner(UINT Context, REFIID Iid, PVOID *Object)
{
    PCLEANER Cleaner = Allocate(sizeof(*Cleaner));
    HRESULT hr;

    if (!Cleaner)
        return E_OUTOFMEMORY;
    Cleaner->Interface.lpVtbl = (IEmptyVolumeCacheVtbl *)&CleanerVtbl;
    Cleaner->References = 1;
    InterlockedIncrement(&ObjectCount);
    hr = IEmptyVolumeCache_QueryInterface(&Cleaner->Interface, Iid, Object);
    IEmptyVolumeCache_Release(&Cleaner->Interface);
    return hr;
}
