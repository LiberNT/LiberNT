/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files, item lists, streams and the shell around a link, which only exist in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "shelllinkhost.h"

/* The files. A folder and a drive are files with an attribute */
struct HOST_FILE
{
    WCHAR Path[MAX_PATH];
    DWORD Attributes;
    DWORD Error;
    BYTE *Data;
    ULONG Size;
};

static HOST_FILE HostFiles[32];
static UINT HostFileCount;
static DWORD HostMissingError = ERROR_FILE_NOT_FOUND;
static thread_local DWORD HostLastError, HostThreadMode;
static UINT HostProcessModeChanges;
static void (*HostProbeHook)(PCWSTR Path);

/* A folder is also found with a backslash behind it */
static HOST_FILE *HostFind(PCWSTR Path)
{
    size_t Length = wcslen(Path);

    if (Length > 3 && Path[Length - 1] == L'\\')
        Length--;
    for (UINT i = 0; i < HostFileCount; i++)
    {
        if (HostFiles[i].Path[0] && wcslen(HostFiles[i].Path) == Length && !_wcsnicmp(HostFiles[i].Path, Path, Length))
            return &HostFiles[i];
    }
    return NULL;
}

static HOST_FILE *HostAdd(PCWSTR Path, DWORD Attributes = FILE_ATTRIBUTE_ARCHIVE, DWORD Error = 0)
{
    HOST_FILE *File = HostFind(Path);

    for (UINT i = 0; i < HostFileCount && !File; i++)
        File = HostFiles[i].Path[0] ? NULL : &HostFiles[i];
    if (!File)
        File = &HostFiles[HostFileCount++];
    assert(HostFileCount <= _countof(HostFiles));
    wcscpy(File->Path, Path);
    File->Attributes = Attributes;
    File->Error = Error;
    return File;
}

static void HostRemove(PCWSTR Path)
{
    HOST_FILE *File = HostFind(Path);

    if (!File)
        return;
    free(File->Data);
    memset(File, 0, sizeof(*File));
}

static void HostReset()
{
    for (UINT i = 0; i < HostFileCount; i++)
        free(HostFiles[i].Data);
    memset(HostFiles, 0, sizeof(HostFiles));
    HostFileCount = 0;
    HostMissingError = ERROR_FILE_NOT_FOUND;
    HostAdd(L"C:\\", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\Windows", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\Windows\\System32", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\Windows\\System32\\cmd.exe");
    HostAdd(L"C:\\data", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\data\\a.txt");
    HostAdd(L"C:\\data\\b.txt");
    HostAdd(L"C:\\links", FILE_ATTRIBUTE_DIRECTORY);
}

/* A stream over memory. One of a file has put its bytes into the file when it is gone */
static UINT HostStreams;

class HostStream : public IStream
{
public:
    LONG References = 1;
    BYTE *Data = NULL;
    ULONG Size = 0, Position = 0;
    ULONG ReadBudget = ~0U, WriteBudget = ~0U;
    BOOL NoStat = FALSE;
    HOST_FILE *File = NULL;

    HostStream() { HostStreams++; }
    ~HostStream()
    {
        HostStreams--;
        Commit(0);
        free(Data);
    }

    void Put(const void *Bytes, ULONG Count) { Write(Bytes, Count, NULL); }
    void PutWord(UINT Value) { WORD Word = (WORD)Value; Put(&Word, sizeof(Word)); }
    void PutLong(DWORD Value) { Put(&Value, sizeof(Value)); }

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Left = --References;

        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP Read(void *Buffer, ULONG Count, ULONG *Done) override
    {
        ULONG Part = min(Count, Size - Position);

        if (Count > ReadBudget)
            return STG_E_READFAULT;
        ReadBudget -= ReadBudget == ~0U ? 0 : Count;
        if (Part)
            memcpy(Buffer, Data + Position, Part);
        Position += Part;
        if (Done)
            *Done = Part;
        return Part == Count ? S_OK : S_FALSE;
    }
    STDMETHODIMP Write(const void *Buffer, ULONG Count, ULONG *Done) override
    {
        if (Count > WriteBudget)
            return STG_E_MEDIUMFULL;
        WriteBudget -= WriteBudget == ~0U ? 0 : Count;
        if (Position + Count > Size)
        {
            Data = (BYTE *)realloc(Data, Position + Count);
            Size = Position + Count;
        }
        if (Count)
            memcpy(Data + Position, Buffer, Count);
        Position += Count;
        if (Done)
            *Done = Count;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *New) override
    {
        Position = (ULONG)(Move.QuadPart + (Origin == STREAM_SEEK_CUR ? Position : Origin == STREAM_SEEK_END ? Size : 0));
        if (New)
            New->QuadPart = Position;
        return S_OK;
    }
    STDMETHODIMP SetSize(ULARGE_INTEGER NewSize) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *Target, ULARGE_INTEGER Count, ULARGE_INTEGER *Read, ULARGE_INTEGER *Written) override
    {
        const ULONG Part = (ULONG)min(Count.QuadPart, (ULONGLONG)(Size - Position));
        ULONG Done = 0;
        HRESULT hr = Target->Write(Data + Position, Part, &Done);

        Position += Part;
        if (Read)
            Read->QuadPart = Part;
        if (Written)
            Written->QuadPart = Done;
        return hr;
    }
    STDMETHODIMP Commit(DWORD Flags) override
    {
        if (File)
        {
            free(File->Data);
            File->Data = (BYTE *)malloc(Size + 1);
            memcpy(File->Data, Data, Size);
            File->Size = Size;
        }
        return S_OK;
    }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *Info, DWORD Flags) override
    {
        if (NoStat)
            return E_NOTIMPL;
        memset(Info, 0, sizeof(*Info));
        Info->cbSize.QuadPart = Size;
        return S_OK;
    }
    STDMETHODIMP Clone(IStream **Stream) override { return E_NOTIMPL; }
};

/* An item has its name after a type. The first one is a drive, a share or a folder that is no file */
#define HOST_VIRTUAL 0x1f
#define HOST_ROOT 0x2f
#define HOST_NAME 0x32

struct HOST_ITEM
{
    USHORT Size;
    BYTE Type;
    BYTE Reserved;
    WCHAR Name[1];
};

static ULONG HostListSize(PCUIDLIST_RELATIVE List)
{
    ULONG Size = sizeof(USHORT);

    for (; List->mkid.cb; List = (PCUIDLIST_RELATIVE)((const BYTE *)List + List->mkid.cb))
        Size += List->mkid.cb;
    return Size;
}

static PIDLIST_ABSOLUTE HostAppend(PIDLIST_ABSOLUTE List, BYTE Type, PCWSTR Name, size_t Length)
{
    const ULONG Old = List ? HostListSize(List) - sizeof(USHORT) : 0;
    const ULONG Size = (ULONG)(FIELD_OFFSET(HOST_ITEM, Name) + (Length + 1) * sizeof(WCHAR));
    BYTE *Data = (BYTE *)realloc(List, Old + Size + sizeof(USHORT));
    HOST_ITEM *Item = (HOST_ITEM *)(Data + Old);

    memset(Item, 0, Size + sizeof(USHORT));
    Item->Size = (USHORT)Size;
    Item->Type = Type;
    memcpy(Item->Name, Name, Length * sizeof(WCHAR));
    return (PIDLIST_ABSOLUTE)Data;
}

static size_t HostRootLength(PCWSTR Path)
{
    PCWSTR End;

    if (Path[0] && Path[1] == L':')
        return Path[2] == L'\\' ? 3 : 2;
    if (Path[0] != L'\\' || Path[1] != L'\\')
        return 0;
    End = wcschr(Path + 2, L'\\');
    End = End ? wcschr(End + 1, L'\\') : NULL;
    return End ? End - Path + 1 : wcslen(Path);
}

static PIDLIST_ABSOLUTE HostList(PCWSTR Path)
{
    PIDLIST_ABSOLUTE List;
    size_t Length = HostRootLength(Path);

    if (!Length)
        return NULL;
    List = HostAppend(NULL, HOST_ROOT, Path, Path[Length - 1] == L'\\' ? Length - 1 : Length);
    for (Path += Length; *Path; Path += Length + (Path[Length] != 0))
    {
        for (Length = 0; Path[Length] && Path[Length] != L'\\'; Length++)
            ;
        List = HostAppend(List, HOST_NAME, Path, Length);
    }
    return List;
}

static void HostPath(PCIDLIST_ABSOLUTE List, WCHAR *Path, size_t Count)
{
    const HOST_ITEM *Item = (const HOST_ITEM *)List;

    Path[0] = 0;
    if (!List || !Item->Size || Item->Type == HOST_VIRTUAL)
        return;
    for (; Item->Size; Item = (const HOST_ITEM *)((const BYTE *)Item + Item->Size))
    {
        if (Item->Type != HOST_ROOT)
            StringCchCatW(Path, Count, L"\\");
        StringCchCatW(Path, Count, Item->Name);
    }
    if (wcslen(Path) == 2 && Path[1] == L':')
        wcscat(Path, L"\\");
}

/* What the link asked the shell for */
static UINT HostExecutes, HostMessages, HostSelections, HostNotifies, HostMenuItems;
static WCHAR HostFile[MAX_PATH], HostVerb[64], HostArguments[0x10010], HostDirectory[0x10010], HostLink[MAX_PATH], HostMessage[1024];
static SHELLEXECUTEINFOW HostExecute;
static WCHAR HostSelected[MAX_PATH], HostNotified[MAX_PATH];
static LONG HostNotifyEvent;
static struct { UINT Position, Id, State; WCHAR Text[64]; } HostMenu[8];
static BOOL HostExecuteResult = TRUE;
static WCHAR HostInstaller[MAX_PATH];
static DWORD HostInstallerError;
static WCHAR HostDrivers[MAX_PATH] = L"System disk";
static UINT HostIcons, HostIconCalls, HostObjects, HostDrops;
static BOOL HostNoSmallIcon, HostNoObject;

static void HostCopy(WCHAR *Target, size_t Count, PCWSTR Source) { StringCchCopyW(Target, Count, Source ? Source : L"(none)"); }

template<class Base>
class HostObject : public Base
{
public:
    LONG References = 1;

    HostObject() { HostObjects++; }
    virtual ~HostObject() { HostObjects--; }
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Left = --References;

        if (!Left)
            delete this;
        return Left;
    }
};

class HostTargetIcon : public HostObject<IExtractIconW>
{
public:
    STDMETHODIMP GetIconLocation(UINT Flags, LPWSTR File, UINT Count, INT *Index, UINT *Result) override
    {
        HOST_CHECK(Flags & GIL_FORSHORTCUT);
        StringCchCopyW(File, Count, L"C:\\target.ico");
        *Index = 7;
        *Result = GIL_PERCLASS;
        return S_OK;
    }
    STDMETHODIMP Extract(LPCWSTR File, UINT Index, HICON *Large, HICON *Small, UINT Sizes) override
    {
        HostIconCalls++;
        return S_OK;
    }
};

class HostTargetDrop : public HostObject<IDropTarget>
{
public:
    STDMETHODIMP DragEnter(IDataObject *, DWORD, POINTL, DWORD *Effect) override { *Effect = DROPEFFECT_COPY; return S_OK; }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD *Effect) override { *Effect = DROPEFFECT_MOVE; return S_OK; }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject *, DWORD, POINTL, DWORD *Effect) override { HostDrops++; *Effect = DROPEFFECT_LINK; return S_OK; }
};

class HostTargetImage : public HostObject<IExtractImage>
{
public:
    STDMETHODIMP GetLocation(LPWSTR Path, DWORD Count, DWORD *, const SIZE *, DWORD, DWORD *) override
    {
        return StringCchCopyW(Path, Count, L"image");
    }
    STDMETHODIMP Extract(HBITMAP *Bitmap) override { *Bitmap = (HBITMAP)5; return S_OK; }
};

class HostStore : public HostObject<IPropertyStore>
{
public:
    PROPERTYKEY Keys[16];
    PROPVARIANT Values[16];
    DWORD Count = 0;

    ~HostStore()
    {
        for (DWORD i = 0; i < Count; i++)
            PropVariantClear(&Values[i]);
    }
    STDMETHODIMP GetCount(DWORD *Number) override { *Number = Count; return S_OK; }
    STDMETHODIMP GetAt(DWORD Index, PROPERTYKEY *Key) override
    {
        if (Index >= Count)
            return E_INVALIDARG;
        *Key = Keys[Index];
        return S_OK;
    }
    static void Copy(REFPROPVARIANT Value, PROPVARIANT *Target)
    {
        *Target = Value;
        if (Value.vt == VT_LPWSTR)
            SHStrDupW(Value.pwszVal, &Target->pwszVal);
    }
    STDMETHODIMP GetValue(REFPROPERTYKEY Key, PROPVARIANT *Value) override
    {
        PropVariantInit(Value);
        for (DWORD i = 0; i < Count; i++)
        {
            if (IsEqualPropertyKey(Keys[i], Key))
                Copy(Values[i], Value);
        }
        return S_OK;
    }
    STDMETHODIMP SetValue(REFPROPERTYKEY Key, REFPROPVARIANT Value) override
    {
        DWORD i;

        for (i = 0; i < Count && !IsEqualPropertyKey(Keys[i], Key); i++)
            ;
        if (i == _countof(Keys))
            return E_OUTOFMEMORY;
        if (i < Count)
            PropVariantClear(&Values[i]);
        else
            Count++;
        Keys[i] = Key;
        Copy(Value, &Values[i]);
        return S_OK;
    }
    STDMETHODIMP Commit() override { return S_OK; }
};

static PCWSTR HostText(UINT Id)
{
    switch (Id)
    {
        case IDS_OPEN_VERB: return L"Open";
        case IDS_OPENFILELOCATION: return L"Open file location";
        case IDS_RUNAS_VERB: return L"Run as administrator";
        case IDS_SHORTCUT_INFOTIP_LOCATION: return L"%s in %s";
        default: return L"";
    }
}

static struct { PCWSTR Name, Value; } const HostVariables[] =
{
    { L"%SystemRoot%", L"C:\\Windows" },
    { L"%Data%", L"C:\\data" },
    { L"%Links%", L"C:\\links" },
    { L"%Long%", L"C:\\0123456789012345678901234567890123456789012345678901234567890123456789"
                 L"0123456789012345678901234567890123456789012345678901234567890123456789"
                 L"0123456789012345678901234567890123456789012345678901234567890123456789"
                 L"0123456789012345678901234567890123456789012345678901234567890123456789" },
};

class HostModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};

static HostModule HostAtlModule;

extern "C"
{
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
WINBASEAPI LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size);
}
WINBASEAPI LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
WINBASEAPI BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size) { return malloc(Size); }
static BOOL HostNoMemory;
LPVOID WINAPI CoTaskMemRealloc(LPVOID Memory, SIZE_T Size) { return HostNoMemory ? NULL : realloc(Memory, Size); }
VOID WINAPI CoTaskMemFree(LPVOID Memory) { free(Memory); }
LPVOID WINAPI SHAlloc(SIZE_T Size) { return malloc(Size); }
VOID WINAPI SHFree(LPVOID Memory) { free(Memory); }
VOID WINAPI ILFree(LPITEMIDLIST List) { free(List); }

/* The data block list asks for the size of its memory */
WINBASEAPI HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size)
{
    SIZE_T *Memory = (SIZE_T *)calloc(1, Size + 2 * sizeof(SIZE_T));

    *Memory = Size;
    return Memory + 2;
}
WINBASEAPI HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    if (Memory)
        free((SIZE_T *)Memory - 2);
    return NULL;
}
WINBASEAPI SIZE_T WINAPI LocalSize(HLOCAL Memory) { return *((SIZE_T *)Memory - 2); }
WINBASEAPI HLOCAL WINAPI LocalReAlloc(HLOCAL Memory, SIZE_T Size, UINT Flags)
{
    HLOCAL New = LocalAlloc(Flags, Size);

    memcpy(New, Memory, min(Size, LocalSize(Memory)));
    LocalFree(Memory);
    return New;
}

WINBASEAPI DWORD WINAPI GetLastError(VOID) { return HostLastError; }
WINBASEAPI VOID WINAPI RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Arguments) { abort(); }
WINBASEAPI VOID WINAPI OutputDebugStringA(LPCSTR Text) { }
int __cdecl ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                        const int Line, const char *Format, ...) { return 1; }
unsigned char __cdecl __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *Text, int Length) { return ""; }
const char *wine_dbgstr_an(const char *Text, int Length) { return ""; }
const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }
void pdump(LPCITEMIDLIST List) { }

WINBASEAPI DWORD WINAPI GetThreadErrorMode(VOID) { return HostThreadMode; }
WINBASEAPI BOOL WINAPI SetThreadErrorMode(DWORD Mode, LPDWORD Old)
{
    if (Old)
        *Old = HostThreadMode;
    HostThreadMode = Mode;
    HostLastError = 0;
    return TRUE;
}

WINBASEAPI UINT WINAPI GetErrorMode(VOID) { return 0; }
WINBASEAPI UINT WINAPI SetErrorMode(UINT Mode) { HostProcessModeChanges++; return 0; }

/* The code page has every character up to 0xff and shows the others as question marks */
int WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Wide, int WideCount, LPSTR Text, int Count, LPCSTR Default, LPBOOL Used)
{
    const int Needed = WideCount < 0 ? (int)wcslen(Wide) + 1 : WideCount;

    if (Used)
        *Used = FALSE;
    for (int i = 0; i < Needed; i++)
    {
        if (Used && Wide[i] > 0xff)
            *Used = TRUE;
        if (Count && i < Count)
            Text[i] = Wide[i] > 0xff ? '?' : (CHAR)Wide[i];
    }
    if (Count && Needed > Count)
    {
        HostLastError = ERROR_INSUFFICIENT_BUFFER;
        return 0;
    }
    return Needed;
}
int WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, int TextCount, LPWSTR Wide, int Count)
{
    const int Needed = TextCount < 0 ? (int)strlen(Text) + 1 : TextCount;

    for (int i = 0; Count && i < min(Needed, Count); i++)
        Wide[i] = (BYTE)Text[i];
    if (Count && Needed > Count)
    {
        HostLastError = ERROR_INSUFFICIENT_BUFFER;
        return 0;
    }
    return Needed;
}
INT WINAPI SHUnicodeToAnsi(LPCWSTR Wide, LPSTR Text, INT Count)
{
    INT i;

    for (i = 0; i < Count - 1 && Wide[i]; i++)
        Text[i] = Wide[i] > 0xff ? '?' : (CHAR)Wide[i];
    Text[i] = 0;
    return Wide[i] ? 0 : i + 1;
}
DWORD WINAPI SHAnsiToUnicode(LPCSTR Text, LPWSTR Wide, INT Count)
{
    INT i;

    for (i = 0; i < Count - 1 && Text[i]; i++)
        Wide[i] = (BYTE)Text[i];
    Wide[i] = 0;
    return Text[i] ? 0 : i + 1;
}
HRESULT WINAPI SHStrDupW(LPCWSTR Source, LPWSTR *Target)
{
    if (!Source)
    {
        *Target = NULL;
        return E_INVALIDARG;
    }
    *Target = (LPWSTR)malloc((wcslen(Source) + 1) * sizeof(WCHAR));
    wcscpy(*Target, Source);
    return S_OK;
}
HRESULT WINAPI SHStrDupA(LPCSTR Source, LPWSTR *Target)
{
    *Target = (LPWSTR)malloc((strlen(Source) + 1) * sizeof(WCHAR));
    SHAnsiToUnicode(Source, *Target, (INT)strlen(Source) + 1);
    return S_OK;
}
int WINAPI lstrlenW(LPCWSTR Text) { return Text ? (int)wcslen(Text) : 0; }
int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return _wcsicmp(First ? First : L"", Second ? Second : L""); }
LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Count)
{
    if (Count > 0)
        StringCchCopyW(Target, Count, Source);
    return Target;
}
HRESULT WINAPI SHLoadIndirectString(LPCWSTR Source, LPWSTR Target, UINT Count, void **Reserved)
{
    /* No module of the tests has a string */
    if (Source[0] == L'@')
    {
        Target[0] = 0;
        return E_FAIL;
    }
    StringCchCopyW(Target, Count, Source);
    return S_OK;
}
WINBASEAPI DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Count)
{
    static thread_local WCHAR Text[0x20000];
    size_t Length = 0, i;

    while (*Source)
    {
        for (i = 0; i < _countof(HostVariables) && _wcsnicmp(Source, HostVariables[i].Name, wcslen(HostVariables[i].Name)); i++)
            ;
        if (i == _countof(HostVariables))
        {
            Text[Length++] = *Source++;
            continue;
        }
        wcscpy(Text + Length, HostVariables[i].Value);
        Length += wcslen(HostVariables[i].Value);
        Source += wcslen(HostVariables[i].Name);
    }
    Text[Length++] = 0;
    if (Length <= Count)
        memcpy(Target, Text, Length * sizeof(WCHAR));
    return (DWORD)Length;
}
DWORD WINAPI SHExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Count)
{
    return ExpandEnvironmentStringsW(Source, Target, Count);
}
BOOL WINAPI PathUnExpandEnvStringsW(LPCWSTR Path, LPWSTR Target, UINT Count)
{
    for (size_t i = 0; i < _countof(HostVariables); i++)
    {
        const size_t Length = wcslen(HostVariables[i].Value);

        if (!_wcsnicmp(Path, HostVariables[i].Value, Length) &&
            wcslen(HostVariables[i].Name) + wcslen(Path + Length) < Count)
        {
            wcscpy(Target, HostVariables[i].Name);
            wcscat(Target, Path + Length);
            return TRUE;
        }
    }
    return FALSE;
}

/* Paths */
int WINAPI PathGetDriveNumberW(LPCWSTR Path)
{
    return Path[0] && Path[1] == L':' && towupper(Path[0]) >= L'A' && towupper(Path[0]) <= L'Z' ? towupper(Path[0]) - L'A' : -1;
}
BOOL WINAPI PathIsUNCW(LPCWSTR Path) { return Path[0] == L'\\' && Path[1] == L'\\'; }
static int HostSlashes(PCWSTR Path)
{
    int Count = 0;

    for (; *Path; Path++)
        Count += *Path == L'\\';
    return Count;
}
BOOL WINAPI PathIsUNCServerW(LPCWSTR Path) { return PathIsUNCW(Path) && HostSlashes(Path) == 2; }
BOOL WINAPI PathIsUNCServerShareW(LPCWSTR Path) { return PathIsUNCW(Path) && HostSlashes(Path) == 3; }
BOOL WINAPI PathIsRelativeW(LPCWSTR Path) { return !Path || !*Path || (Path[0] != L'\\' && Path[1] != L':'); }
BOOL WINAPI PathIsFileSpecW(LPCWSTR Path) { return !wcschr(Path, L'\\') && !wcschr(Path, L':'); }
LPWSTR WINAPI PathSkipRootW(LPCWSTR Path) { return HostRootLength(Path) ? (LPWSTR)Path + HostRootLength(Path) : NULL; }
LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path)
{
    LPCWSTR Name = Path;

    for (; *Path; Path++)
    {
        if ((*Path == L'\\' || *Path == L':') && Path[1] && Path[1] != L'\\')
            Name = Path + 1;
    }
    return (LPWSTR)Name;
}
LPWSTR WINAPI PathFindExtensionW(LPCWSTR Path)
{
    LPCWSTR Dot = wcsrchr(PathFindFileNameW(Path), L'.');

    return (LPWSTR)(Dot ? Dot : Path + wcslen(Path));
}
BOOL WINAPI PathRemoveFileSpecW(LPWSTR Path)
{
    const size_t Root = HostRootLength(Path);
    size_t Length = wcslen(Path);

    while (Length > Root && Path[Length - 1] != L'\\')
        Length--;
    if (Length > Root)
        Length--;
    Path[Length] = 0;
    return TRUE;
}
LPWSTR WINAPI PathRemoveBackslashW(LPWSTR Path)
{
    size_t Length = wcslen(Path);

    if (Length && Path[Length - 1] == L'\\' && !(Length == 3 && Path[1] == L':'))
        Path[--Length] = 0;
    return Path + Length;
}
LPWSTR WINAPI PathAddBackslashW(LPWSTR Path)
{
    const size_t Length = wcslen(Path);

    if (Length >= MAX_PATH - 1)
        return NULL;
    if (Length && Path[Length - 1] != L'\\')
        wcscat(Path, L"\\");
    return Path + wcslen(Path);
}
static PCWSTR HostCombine(PCWSTR Folder, PCWSTR File)
{
    static thread_local WCHAR Text[0x20000];
    WCHAR *Dots, *Up;

    Text[0] = 0;
    if (Folder && PathIsRelativeW(File))
    {
        wcscpy(Text, Folder);
        if (*Folder && Folder[wcslen(Folder) - 1] != L'\\')
            wcscat(Text, L"\\");
    }
    wcscat(Text, File);
    while ((Dots = wcsstr(Text, L"\\.\\")))
        memmove(Dots, Dots + 2, (wcslen(Dots + 2) + 1) * sizeof(WCHAR));
    while ((Dots = wcsstr(Text, L"\\..\\")))
    {
        for (Up = Dots; Up > Text && Up[-1] != L'\\' && Up[-1] != L':'; Up--)
            ;
        memmove(Up > Text && Up[-1] == L':' ? Up : Up - 1, Dots + 3, (wcslen(Dots + 3) + 1) * sizeof(WCHAR));
    }
    return Text;
}
LPWSTR WINAPI PathCombineW(LPWSTR Target, LPCWSTR Folder, LPCWSTR File)
{
    PCWSTR Text = HostCombine(Folder, File);

    Target[0] = 0;
    return wcslen(Text) < MAX_PATH ? wcscpy(Target, Text) : NULL;
}
BOOL WINAPI PathAppendW(LPWSTR Path, LPCWSTR More) { return PathCombineW(Path, Path, *More == L'\\' ? More + 1 : More) != NULL; }
BOOL WINAPI PathUnquoteSpacesW(LPWSTR Path)
{
    const size_t Length = wcslen(Path);

    if (Length < 2 || Path[0] != L'"' || Path[Length - 1] != L'"')
        return FALSE;
    memmove(Path, Path + 1, (Length - 2) * sizeof(WCHAR));
    Path[Length - 2] = 0;
    return TRUE;
}
BOOL WINAPI PathRelativePathToW(LPWSTR Target, LPCWSTR From, DWORD FromAttributes, LPCWSTR To, DWORD ToAttributes)
{
    size_t Common = 0, i;
    WCHAR Text[2048] = L"";
    int Up = 0;

    for (i = 0; From[i] && towupper(From[i]) == towupper(To[i]); i++)
    {
        if (From[i] == L'\\')
            Common = i + 1;
    }
    Target[0] = 0;
    if (!Common)
        return FALSE;
    for (i = Common; From[i]; i++)
        Up += From[i] == L'\\';
    if (!Up)
        wcscpy(Text, L".\\");
    while (Up--)
        wcscat(Text, L"..\\");
    wcscat(Text, To + Common);
    if (wcslen(Text) >= MAX_PATH)
        return FALSE;
    wcscpy(Target, Text);
    return TRUE;
}
BOOL WINAPI PathFileExistsW(LPCWSTR Path);
int WINAPI PathResolveW(LPWSTR Path, LPCWSTR *Folders, UINT Flags)
{
    static const PCWSTR System[] = { L"C:\\Windows\\System32", NULL };
    const PCWSTR *const Lists[] = { Folders, System };
    WCHAR Text[2 * MAX_PATH];

    for (UINT i = 0; i < _countof(Lists) && *Path && PathIsFileSpecW(Path); i++)
    {
        for (UINT k = 0; Lists[i] && Lists[i][k] && PathIsFileSpecW(Path); k++)
        {
            _snwprintf(Text, _countof(Text), L"%s\\%s%s", Lists[i][k], Path, wcschr(Path, L'.') ? L"" : L".exe");
            if (HostFind(Text))
                wcscpy(Path, Text);
        }
    }
    return !(Flags & PRF_VERIFYEXISTS) || PathFileExistsW(Path);
}
WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Count, LPWSTR Target, LPWSTR *Name)
{
    PCWSTR Text = HostCombine(L"C:\\current", Path);

    if (wcslen(Text) >= Count)
        return (DWORD)wcslen(Text) + 1;
    wcscpy(Target, Text);
    if (Name)
        *Name = PathFindFileNameW(Target);
    return (DWORD)wcslen(Target);
}
WINBASEAPI DWORD WINAPI GetShortPathNameW(LPCWSTR Path, LPWSTR Target, DWORD Count)
{
    if (!HostFind(Path))
        return 0;
    if (wcslen(Path) >= Count)
        return (DWORD)wcslen(Path) + 1;
    wcscpy(Target, Path);
    return (DWORD)wcslen(Path);
}

WINBASEAPI DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    const HOST_FILE *File = HostFind(Path);

    if (HostProbeHook)
        HostProbeHook(Path);
    HostLastError = File ? File->Error : HostMissingError;
    return HostLastError ? INVALID_FILE_ATTRIBUTES : File->Attributes;
}
WINBASEAPI BOOL WINAPI GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS Level, LPVOID Data)
{
    WIN32_FILE_ATTRIBUTE_DATA *Info = (WIN32_FILE_ATTRIBUTE_DATA *)Data;
    const HOST_FILE *File = HostFind(Path);

    HostLastError = File ? File->Error : HostMissingError;
    if (HostLastError)
        return FALSE;
    memset(Info, 0, sizeof(*Info));
    Info->dwFileAttributes = File->Attributes;
    Info->ftLastWriteTime.dwLowDateTime = 0x1234;
    Info->nFileSizeLow = 0x55;
    return TRUE;
}
WINBASEAPI HANDLE WINAPI FindFirstFileW(LPCWSTR Path, LPWIN32_FIND_DATAW Data)
{
    memset(Data, 0, sizeof(*Data));
    if (!GetFileAttributesExW(Path, GetFileExInfoStandard, Data))
        return INVALID_HANDLE_VALUE;
    Data->nFileSizeHigh = 0;
    Data->nFileSizeLow = 0x55;
    StringCchCopyW(Data->cFileName, _countof(Data->cFileName), PathFindFileNameW(Path));
    return (HANDLE)1;
}
WINBASEAPI BOOL WINAPI FindClose(HANDLE Handle) { return TRUE; }
BOOL WINAPI PathFileExistsW(LPCWSTR Path) { return HostFind(Path) && !HostFind(Path)->Error; }
BOOL WINAPI PathIsDirectoryW(LPCWSTR Path) { return PathFileExistsW(Path) && (HostFind(Path)->Attributes & FILE_ATTRIBUTE_DIRECTORY); }
WINBASEAPI BOOL WINAPI DeleteFileW(LPCWSTR Path) { HostRemove(Path); return TRUE; }
/* A file is open for the copy, so it cannot be its own target */
WINBASEAPI BOOL WINAPI CopyFileW(LPCWSTR From, LPCWSTR To, BOOL Keep)
{
    const HOST_FILE *Source = HostFind(From);
    HOST_FILE *Target = HostFind(To);

    if (!Source || Source->Error || Source == Target || (Target && (Keep || Target->Error)))
        return FALSE;
    Target = Target ? Target : HostAdd(To, Source->Attributes);
    free(Target->Data);
    Target->Data = (BYTE *)malloc(Source->Size + 1);
    memcpy(Target->Data, Source->Data, Source->Size);
    Target->Size = Source->Size;
    return TRUE;
}
WINBASEAPI UINT WINAPI GetDriveTypeW(LPCWSTR Root) { return Root && Root[0] == L'A' ? DRIVE_REMOVABLE : DRIVE_FIXED; }
WINBASEAPI BOOL WINAPI GetVolumeInformationW(LPCWSTR Root, LPWSTR Label, DWORD Count, LPDWORD Serial, LPDWORD Longest,
                                             LPDWORD Flags, LPWSTR System, DWORD SystemCount)
{
    if (Label && wcslen(HostDrivers) >= Count)
        return FALSE;
    if (Label)
        wcscpy(Label, HostDrivers);
    if (Serial)
        *Serial = 0xcafe1234;
    return TRUE;
}
WINBASEAPI BOOL WINAPI FileTimeToSystemTime(const FILETIME *Time, LPSYSTEMTIME Parts) { return FALSE; }
int WINAPI GetDateFormatW(LCID, DWORD, const SYSTEMTIME *, LPCWSTR, LPWSTR, int) { return 0; }

LPSTREAM WINAPI SHCreateMemStream(const BYTE *Data, UINT Size)
{
    HostStream *Stream = new HostStream;

    if (Size)
        Stream->Put(Data, Size);
    Stream->Position = 0;
    return Stream;
}
HRESULT WINAPI SHCreateStreamOnFileW(LPCWSTR Path, DWORD Mode, IStream **Stream)
{
    HOST_FILE *File = HostFind(Path);
    HostStream *New;

    *Stream = NULL;
    if (File && File->Error)
        return HRESULT_FROM_WIN32(File->Error);
    if (!File && !(Mode & STGM_CREATE))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (!File)
        File = HostAdd(Path);
    New = new HostStream;
    if (Mode & STGM_CREATE)
    {
        New->File = File;
        New->WriteBudget = HostMissingError == ERROR_DISK_FULL ? 100 : ~0U;
    }
    else if (File->Size)
    {
        New->Put(File->Data, File->Size);
        New->Position = 0;
    }
    *Stream = New;
    return S_OK;
}

/* Item lists */
UINT WINAPI ILGetSize(LPCITEMIDLIST List) { return List ? HostListSize(List) : 0; }
LPITEMIDLIST WINAPI ILGetNext(LPCITEMIDLIST List) { return List && List->mkid.cb ? (LPITEMIDLIST)((BYTE *)List + List->mkid.cb) : NULL; }
LPITEMIDLIST WINAPI ILClone(LPCITEMIDLIST List)
{
    LPITEMIDLIST Copy;

    if (!List)
        return NULL;
    Copy = (LPITEMIDLIST)malloc(HostListSize(List));
    memcpy(Copy, List, HostListSize(List));
    return Copy;
}
LPITEMIDLIST WINAPI ILCombine(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    const ULONG Size = HostListSize(First) - sizeof(USHORT);
    BYTE *Data = (BYTE *)malloc(Size + HostListSize(Second));

    memcpy(Data, First, Size);
    memcpy(Data + Size, Second, HostListSize(Second));
    return (LPITEMIDLIST)Data;
}
BOOL WINAPI ILIsEqual(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    return HostListSize(First) == HostListSize(Second) && !memcmp(First, Second, HostListSize(First));
}
BOOL WINAPI ILRemoveLastID(LPITEMIDLIST List)
{
    LPITEMIDLIST Last = List;

    if (!List || !List->mkid.cb)
        return FALSE;
    while (ILGetNext(Last)->mkid.cb)
        Last = ILGetNext(Last);
    Last->mkid.cb = 0;
    return TRUE;
}
BOOL WINAPI _ILIsDesktop(LPCITEMIDLIST List) { return !List || !List->mkid.cb; }
HRESULT WINAPI ILSaveToStream(IStream *Stream, LPCITEMIDLIST List)
{
    const USHORT Size = (USHORT)HostListSize(List);
    HRESULT hr = Stream->Write(&Size, sizeof(Size), NULL);

    return FAILED(hr) ? hr : Stream->Write(List, Size, NULL);
}
HRESULT WINAPI ILLoadFromStream(IStream *Stream, LPITEMIDLIST *List)
{
    USHORT Size = 0;
    ULONG Read = 0, Offset = 0;
    BYTE *Data;
    HRESULT hr = Stream->Read(&Size, sizeof(Size), &Read);

    free(*List);
    *List = NULL;
    if (FAILED(hr))
        return hr;
    if (Read != sizeof(Size) || Size < sizeof(USHORT))
        return E_FAIL;
    Data = (BYTE *)calloc(1, Size + sizeof(USHORT));
    hr = Stream->Read(Data, Size, &Read);
    while (SUCCEEDED(hr) && Offset + sizeof(USHORT) <= Size && *(USHORT *)(Data + Offset))
        Offset += *(USHORT *)(Data + Offset);
    if (FAILED(hr) || Read != Size || Offset + sizeof(USHORT) > Size)
    {
        free(Data);
        return FAILED(hr) ? hr : E_FAIL;
    }
    *List = (LPITEMIDLIST)Data;
    return S_OK;
}
BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST List, LPWSTR Path)
{
    HostPath(List, Path, MAX_PATH);
    return *Path != 0;
}
HRESULT WINAPI SHILCreateFromPathW(LPCWSTR Path, LPITEMIDLIST *List, DWORD *Attributes)
{
    *List = NULL;
    if (!*Path)
    {
        *List = (LPITEMIDLIST)calloc(1, sizeof(USHORT));
        return S_OK;
    }
    if (!HostFind(Path) || HostFind(Path)->Error)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    *List = HostList(Path);
    return *List ? S_OK : E_FAIL;
}
LPITEMIDLIST WINAPI ILCreateFromPathW(LPCWSTR Path)
{
    LPITEMIDLIST List;

    return SUCCEEDED(SHILCreateFromPathW(Path, &List, NULL)) ? List : NULL;
}
LPITEMIDLIST WINAPI SHSimpleIDListFromPathW(LPCWSTR Path) { return HostList(Path); }
LPITEMIDLIST WINAPI SHCloneSpecialIDList(HWND Window, int Folder, BOOL Create)
{
    return Folder == CSIDL_PERSONAL ? HostList(L"C:\\data") : NULL;
}
HRESULT WINAPI SHGetFolderPathW(HWND Window, int Folder, HANDLE Token, DWORD Flags, LPWSTR Path)
{
    wcscpy(Path, (Folder & 0xff) == CSIDL_DESKTOPDIRECTORY ? L"C:\\desktop" : L"C:\\data");
    return S_OK;
}
HRESULT WINAPI SHGetKnownFolderPath(REFKNOWNFOLDERID Folder, DWORD Flags, HANDLE Token, PWSTR *Path) { return SHStrDupW(L"C:\\data", Path); }
HRESULT WINAPI SHGetNameFromIDList(PCIDLIST_ABSOLUTE List, SIGDN Form, PWSTR *Name)
{
    WCHAR Path[MAX_PATH];

    HostPath(List, Path, MAX_PATH);
    return SHStrDupW(Form == SIGDN_NORMALDISPLAY ? PathFindFileNameW(Path) : Path, Name);
}
BOOL WINAPI ILGetDisplayNameExW(LPSHELLFOLDER Folder, LPCITEMIDLIST Item, LPWSTR Path, DWORD Type) { return FALSE; }
HRESULT WINAPI CLSIDFromString(LPCOLESTR Text, LPCLSID ClassId)
{
    unsigned int Part[11];
    CHAR Ansi[64];

    memset(ClassId, 0, sizeof(*ClassId));
    SHUnicodeToAnsi(Text, Ansi, _countof(Ansi));
    if (strlen(Ansi) != 38 || Ansi[37] != '}' ||
        sscanf(Ansi, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &Part[0], &Part[1], &Part[2], &Part[3], &Part[4],
               &Part[5], &Part[6], &Part[7], &Part[8], &Part[9], &Part[10]) != 11)
    {
        return CO_E_CLASSSTRING;
    }
    ClassId->Data1 = Part[0];
    ClassId->Data2 = (USHORT)Part[1];
    ClassId->Data3 = (USHORT)Part[2];
    for (int i = 0; i < 8; i++)
        ClassId->Data4[i] = (BYTE)Part[3 + i];
    return S_OK;
}

/* The shell */
HRESULT SHELL_GetUIObjectOfAbsoluteItem(HWND Window, PCIDLIST_ABSOLUTE Item, REFIID Interface, void **Object)
{
    *Object = NULL;
    if (!Item)
        return E_INVALIDARG;
    if (HostNoObject)
        return E_NOINTERFACE;
    if (IsEqualIID(Interface, IID_IExtractIconW))
        *Object = static_cast<IExtractIconW *>(new HostTargetIcon);
    else if (IsEqualIID(Interface, IID_IDropTarget))
        *Object = static_cast<IDropTarget *>(new HostTargetDrop);
    else if (IsEqualIID(Interface, IID_IExtractImage))
        *Object = static_cast<IExtractImage *>(new HostTargetImage);
    return *Object ? S_OK : E_NOINTERFACE;
}
BOOL WINAPI ShellExecuteExW(LPSHELLEXECUTEINFOW Info)
{
    HostExecutes++;
    HostExecute = *Info;
    if ((Info->fMask & SEE_MASK_INVOKEIDLIST) == SEE_MASK_INVOKEIDLIST)
        HostPath((PCIDLIST_ABSOLUTE)Info->lpIDList, HostFile, MAX_PATH);
    else
        HostCopy(HostFile, _countof(HostFile), Info->lpFile);
    HostCopy(HostVerb, _countof(HostVerb), Info->lpVerb);
    HostCopy(HostArguments, _countof(HostArguments), Info->lpParameters);
    HostCopy(HostDirectory, _countof(HostDirectory), Info->lpDirectory);
    HostCopy(HostLink, _countof(HostLink), Info->lpClass);
    HostLastError = HostExecuteResult ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION;
    return HostExecuteResult;
}
HRESULT WINAPI SHOpenFolderAndSelectItems(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, DWORD Flags)
{
    HostSelections++;
    HostPath(Folder, HostSelected, MAX_PATH);
    return S_OK;
}
int WINAPI MessageBoxW(HWND Window, LPCWSTR Text, LPCWSTR Title, UINT Type)
{
    HostMessages++;
    HostCopy(HostMessage, _countof(HostMessage), Text);
    return IDOK;
}
WINBASEAPI DWORD WINAPI FormatMessageW(DWORD Flags, LPCVOID Source, DWORD Id, DWORD Language, LPWSTR Text, DWORD Count, va_list *Arguments)
{
    wcscpy(Text, L"Not there.");
    return (DWORD)wcslen(Text);
}
VOID WINAPI SHChangeNotify(LONG Event, UINT Flags, LPCVOID First, LPCVOID Second)
{
    HostNotifies++;
    HostNotifyEvent = Event;
    HostCopy(HostNotified, _countof(HostNotified), (PCWSTR)First);
}
BOOL WINAPI InsertMenuItemW(HMENU Menu, UINT Position, BOOL ByPosition, LPCMENUITEMINFOW Item)
{
    HostMenu[HostMenuItems].Position = Position;
    HostMenu[HostMenuItems].Id = Item->wID;
    HostMenu[HostMenuItems].State = Item->fState;
    HostCopy(HostMenu[HostMenuItems].Text, _countof(HostMenu[0].Text), Item->dwTypeData);
    HostMenuItems++;
    return TRUE;
}
HMONITOR WINAPI MonitorFromPoint(POINT Point, DWORD Flags) { return (HMONITOR)(ULONG_PTR)(0x100 + Point.x); }
UINT WINAPI PrivateExtractIconsW(LPCWSTR File, int Index, int Width, int Height, HICON *Icons, UINT *Ids, UINT Count, UINT Flags)
{
    if (HostNoSmallIcon && Width < 32)
        return 0;
    HostIcons++;
    *Icons = (HICON)(ULONG_PTR)Width;
    return 1;
}
BOOL WINAPI DestroyIcon(HICON Icon) { HostIcons--; return TRUE; }
UINT WINAPI DragQueryFileW(HDROP Drop, UINT Index, LPWSTR Name, UINT Count)
{
    if (Index == ~0U)
        return 1;
    if (Name)
        HostCopy(Name, Count, (PCWSTR)Drop);
    return (UINT)wcslen((PCWSTR)Drop);
}
VOID WINAPI ReleaseStgMedium(LPSTGMEDIUM Medium) { }
DWORD WINAPI CommandLineFromMsiDescriptor(WCHAR *Descriptor, WCHAR *Path, DWORD *Count)
{
    const BOOL Fits = Path && *Count > wcslen(HostInstaller);

    if (HostInstallerError)
        return HostInstallerError;
    if (Fits)
        wcscpy(Path, HostInstaller);
    *Count = (DWORD)wcslen(HostInstaller);
    return Fits || !Path ? ERROR_SUCCESS : ERROR_MORE_DATA;
}

/* Property bags */
HRESULT WINAPI SHPropertyBag_ReadInt(IPropertyBag *Bag, LPCWSTR Name, int *Value)
{
    PROPVARIANT Variant;
    HRESULT hr;

    PropVariantInit(&Variant);
    hr = Bag->Read(Name, (VARIANT *)&Variant, NULL);
    if (FAILED(hr) || Variant.vt != VT_I4)
        return E_FAIL;
    *Value = Variant.lVal;
    return S_OK;
}
HRESULT WINAPI SHPropertyBag_ReadStr(IPropertyBag *Bag, LPCWSTR Name, LPWSTR Value, int Count)
{
    PROPVARIANT Variant;
    HRESULT hr;

    Value[0] = 0;
    PropVariantInit(&Variant);
    hr = Bag->Read(Name, (VARIANT *)&Variant, NULL);
    if (FAILED(hr) || Variant.vt != VT_BSTR)
        return E_FAIL;
    HostCopy(Value, Count, (PCWSTR)Variant.pwszVal);
    return S_OK;
}

/* Properties: a type, a count and the characters, or a type and the number */
HRESULT WINAPI PSCreateMemoryPropertyStore(REFIID Interface, void **Object)
{
    *Object = static_cast<IPropertyStore *>(new HostStore);
    return S_OK;
}
HRESULT WINAPI PropVariantClear(PROPVARIANT *Value)
{
    if (Value->vt == VT_LPWSTR)
        free(Value->pwszVal);
    PropVariantInit(Value);
    return S_OK;
}
HRESULT WINAPI StgSerializePropVariant(const PROPVARIANT *Value, SERIALIZEDPROPERTYVALUE **Data, ULONG *Size)
{
    DWORD *Parts;
    ULONG Length;

    if (Value->vt != VT_LPWSTR && Value->vt != VT_UI4)
        return E_NOTIMPL;
    Length = Value->vt == VT_LPWSTR ? (ULONG)wcslen(Value->pwszVal) + 1 : 0;
    *Size = 2 * sizeof(DWORD) + Length * sizeof(WCHAR);
    Parts = (DWORD *)malloc(*Size);
    Parts[0] = Value->vt;
    Parts[1] = Length ? Length : Value->ulVal;
    if (Length)
        memcpy(Parts + 2, Value->pwszVal, Length * sizeof(WCHAR));
    *Data = (SERIALIZEDPROPERTYVALUE *)Parts;
    return S_OK;
}
HRESULT WINAPI StgDeserializePropVariant(const SERIALIZEDPROPERTYVALUE *Data, ULONG Size, PROPVARIANT *Value)
{
    DWORD Parts[2];

    PropVariantInit(Value);
    if (Size < sizeof(Parts))
        return E_INVALIDARG;
    memcpy(Parts, Data, sizeof(Parts));
    if (Parts[0] == VT_UI4)
    {
        Value->vt = VT_UI4;
        Value->ulVal = Parts[1];
        return S_OK;
    }
    if (Parts[0] != VT_LPWSTR || !Parts[1] || Parts[1] > (Size - sizeof(Parts)) / sizeof(WCHAR))
        return E_INVALIDARG;
    Value->vt = VT_LPWSTR;
    Value->pwszVal = (PWSTR)malloc(Parts[1] * sizeof(WCHAR));
    memcpy(Value->pwszVal, (const BYTE *)Data + sizeof(Parts), Parts[1] * sizeof(WCHAR));
    Value->pwszVal[Parts[1] - 1] = 0;
    return S_OK;
}

/* String resources: sixteen of them in a block, each with its length */
static WCHAR HostBlock[1024];
static DWORD HostBlockSize;
WINBASEAPI HRSRC WINAPI FindResourceW(HMODULE Module, LPCWSTR Name, LPCWSTR Type)
{
    const UINT First = ((UINT)(ULONG_PTR)Name - 1) * 16;
    WCHAR *Next = HostBlock;

    for (UINT i = 0; i < 16; i++)
    {
        *Next = (WCHAR)wcslen(HostText(First + i));
        memcpy(Next + 1, HostText(First + i), *Next * sizeof(WCHAR));
        Next += *Next + 1;
    }
    HostBlockSize = (DWORD)((BYTE *)Next - (BYTE *)HostBlock);
    return (HRSRC)1;
}
WINBASEAPI HGLOBAL WINAPI LoadResource(HMODULE Module, HRSRC Resource) { return (HGLOBAL)1; }
WINBASEAPI LPVOID WINAPI LockResource(HGLOBAL Resource) { return HostBlock; }
WINBASEAPI DWORD WINAPI SizeofResource(HMODULE Module, HRSRC Resource) { return HostBlockSize; }
}

/* What an item says about itself. The one that is no file says what the test wants */
static SFGAOF HostVirtualAttributes = SFGAO_FOLDER;

DWORD SHGetAttributes(IShellFolder *Folder, LPCITEMIDLIST Item, DWORD Attributes)
{
    WCHAR Path[MAX_PATH];
    const HOST_FILE *File;

    if (((const HOST_ITEM *)Item)->Type == HOST_VIRTUAL)
        return HostVirtualAttributes & Attributes;
    HostPath((PCIDLIST_ABSOLUTE)Item, Path, _countof(Path));
    File = HostFind(Path);
    if (File && (File->Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return (SFGAO_FILESYSTEM | SFGAO_FOLDER) & Attributes;
    return (SFGAO_FILESYSTEM | SFGAO_STREAM | (_wcsicmp(PathFindExtensionW(Path), L".lnk") ? 0 : SFGAO_LINK)) & Attributes;
}

/* Links */
struct HOST_LINK
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IShellLinkA> LinkA;
    CComPtr<IPersistFile> File;
    CComPtr<IPersistStream> Stream;
    CComPtr<IShellLinkDataList> Data;

    HOST_LINK()
    {
        HOST_CHECK(ShellObjectCreator<CShellLink>(IID_PPV_ARG(IShellLinkW, &Link)) == S_OK);
        Link->QueryInterface(IID_PPV_ARG(IShellLinkA, &LinkA));
        Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
        Link->QueryInterface(IID_PPV_ARG(IPersistStream, &Stream));
        Link->QueryInterface(IID_PPV_ARG(IShellLinkDataList, &Data));
    }
};

/* The bytes of a link file: a header, and what the test puts after it */
static void HostPutHeader(HostStream *Stream, DWORD Flags, UINT ShowCommand = SW_SHOWNORMAL)
{
    SHELL_LINK_HEADER Header = {};

    Header.dwSize = sizeof(Header);
    Header.clsid = CLSID_ShellLink;
    Header.dwFlags = Flags;
    Header.nShowCommand = ShowCommand;
    Stream->Put(&Header, sizeof(Header));
}

static void HostPutString(HostStream *Stream, PCWSTR Text, UINT Count)
{
    Stream->PutWord(Count);
    Stream->Put(Text, Count * sizeof(WCHAR));
}

static void HostPutString(HostStream *Stream, PCWSTR Text) { HostPutString(Stream, Text, (UINT)wcslen(Text)); }

static void HostPutList(HostStream *Stream, PCWSTR Path)
{
    PIDLIST_ABSOLUTE List = HostList(Path);

    ILSaveToStream(Stream, List);
    ILFree(List);
}

static void HostPutPathBlock(HostStream *Stream, DWORD Signature, PCWSTR Path)
{
    EXP_SZ_LINK Block = {};

    Block.cbSize = sizeof(Block);
    Block.dwSignature = Signature;
    wcscpy(Block.szwTarget, Path);
    SHUnicodeToAnsi(Path, Block.szTarget, _countof(Block.szTarget));
    Stream->Put(&Block, sizeof(Block));
}

/* Makes the stream a file with that name */
static void HostPutFile(PCWSTR Path, HostStream *Stream)
{
    Stream->File = HostAdd(Path);
    Stream->Commit(0);
    Stream->File = NULL;
}

/* Link information with the path of a local file */
static void HostPutLocation(HostStream *Stream, PCWSTR Path)
{
    struct
    {
        SHELL_LINK_INFOA Info;
        SHELL_LINK_INFO_VOLUME_IDA Volume;
        CHAR Label[4], Path[MAX_PATH], Suffix[4];
    } Data = {};

    Data.Info.cbSize = sizeof(Data);
    Data.Info.cbHeaderSize = sizeof(Data.Info);
    Data.Info.dwFlags = SLI_VALID_LOCAL;
    Data.Info.cbVolumeIDOffset = (DWORD)((BYTE *)&Data.Volume - (BYTE *)&Data);
    Data.Info.cbLocalBasePathOffset = (DWORD)((BYTE *)Data.Path - (BYTE *)&Data);
    Data.Info.cbCommonPathSuffixOffset = (DWORD)((BYTE *)Data.Suffix - (BYTE *)&Data);
    Data.Volume.cbSize = sizeof(Data.Volume) + sizeof(Data.Label);
    Data.Volume.cbVolumeLabelOffset = sizeof(Data.Volume);
    SHUnicodeToAnsi(Path, Data.Path, _countof(Data.Path));
    Stream->Put(&Data, sizeof(Data));
}
