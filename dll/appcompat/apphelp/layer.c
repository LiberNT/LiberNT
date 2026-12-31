/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Registry layer manipulation functions
 * COPYRIGHT:   Copyright 2015-2019 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include <stdlib.h>
#include "strsafe.h"
#include <ntndk.h>
#include "apphelp.h"

#ifndef REG_SZ
#define REG_SZ                  1
#endif

#define GPLK_USER               1
#define GPLK_MACHINE            2

#define MAX_LAYER_LENGTH        256
#define MAX_LAYER_VALUE         0x400
#define MAX_LAYER_KEY           384
#define MIN_MEDIA_PATH          8
#define MAX_MEDIA_FILES         9

#define APPCOMPAT_KEY           L"\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags"
#define LAYERS_KEY              APPCOMPAT_KEY L"\\Layers"
#define MACHINE_KEY             L"\\Registry\\Machine"
#define MEDIA_NAME              L"SIGN.MEDIA="
#define LAYER_SPACES            L" \t"
#define LAYER_ENDS              L" \t<"
#define LAYER_FLAGS             L"!#$~^@"
#define LAYER_NAME_REFUSED      L" \t<>"

typedef struct _PROGRAM_NAME
{
    UNICODE_STRING String;
    WCHAR Buffer[MAX_PATH];
} PROGRAM_NAME, *PPROGRAM_NAME;

typedef struct _LAYER_FLAG
{
    WCHAR Character;
    DWORD Flag;
} LAYER_FLAG;

static const LAYER_FLAG LayerFlags[] =
{
    { L'!', 0x02 }, { L'#', 0x01 }, { L'$', 0x04 }, { L'~', 0x08 }, { L'^', 0x10 }, { L'@', 0x20 }
};

#define VALID_LAYER_FLAGS       0x3f

static ACCESS_MASK g_QueryFlag = 0xffffffff;

ACCESS_MASK Wow64QueryFlag(void)
{
    if (g_QueryFlag == 0xffffffff)
    {
        ULONG_PTR Wow64Peb = 0;
        NTSTATUS Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessWow64Information, &Wow64Peb, sizeof(Wow64Peb), NULL);

        g_QueryFlag = (NT_SUCCESS(Status) && Wow64Peb != 0) ? KEY_WOW64_64KEY : 0;
    }
    return g_QueryFlag;
}

static UINT SdbpGetDriveType(_In_ PCWSTR Path)
{
    WCHAR Root[] = { Path[0], L':', L'\\', UNICODE_NULL };

    return GetDriveTypeW(Root);
}

static BOOL SdbpIsPathOnRemovableMedia(_In_ PCWSTR Path)
{
    UINT Type;

    if (wcslen(Path) < MIN_MEDIA_PATH || Path[1] != L':' ||
        RtlUpcaseUnicodeChar(Path[0]) == RtlUpcaseUnicodeChar(SharedUserData->NtSystemRoot[0]))
    {
        return FALSE;
    }
    Type = SdbpGetDriveType(Path);
    return Type == DRIVE_REMOVABLE || Type == DRIVE_REMOTE || Type == DRIVE_CDROM;
}

static BOOL SdbpGetMediaSignature(_Inout_ PWSTR Path, _Out_ PDWORD Signature)
{
    PWSTR Separator = wcsrchr(Path, L'\\');
    WIN32_FIND_DATAW FindData;
    HANDLE Search;
    ULONG Files = 0;

    *Signature = 0;
    if (!Separator || FAILED(StringCchCopyW(Separator + 1, MAX_PATH - (Separator + 1 - Path), L"*")))
        return FALSE;

    Search = FindFirstFileW(Path, &FindData);
    if (Search == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if (!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && FindData.nFileSizeLow)
        {
            *Signature = _rotl(*Signature, 1) ^ FindData.nFileSizeLow;
            ++Files;
        }
    } while (Files < MAX_MEDIA_FILES && FindNextFileW(Search, &FindData));
    FindClose(Search);
    return TRUE;
}

static BOOL SdbpGetLongName(_In_ PCWSTR Path, _Out_writes_(MAX_PATH) PWSTR Name)
{
    DWORD Length;

    if (!wcschr(Path, L'~') || wcsstr(Path, MEDIA_NAME))
        return SUCCEEDED(StringCchCopyW(Name, MAX_PATH, Path));

    Length = GetLongPathNameW(Path, Name, MAX_PATH);
    return Length != 0 && Length < MAX_PATH;
}

static BOOL SdbpGetProgramName(_In_opt_ PCWSTR Path, _Out_ PPROGRAM_NAME Name)
{
    WCHAR MediaPath[MAX_PATH];
    DWORD Signature;

    if (!Path || !*Path)
    {
        SHIM_ERR("Invalid argument\n");
        return FALSE;
    }
    if (!SdbpGetLongName(Path, Name->Buffer))
    {
        SHIM_ERR("No long name for \"%S\"\n", Path);
        return FALSE;
    }

    /* TODO: names of temporary internet files */
    if (SdbpIsPathOnRemovableMedia(Name->Buffer))
    {
        CopyMemory(MediaPath, Name->Buffer, sizeof(MediaPath));
        if (!SdbpGetMediaSignature(Name->Buffer, &Signature) ||
            FAILED(StringCchPrintfW(Name->Buffer, _countof(Name->Buffer), MEDIA_NAME L"%X %s", Signature, MediaPath + 3)))
        {
            SHIM_ERR("No media name for \"%S\"\n", Path);
            return FALSE;
        }
    }
    RtlInitUnicodeString(&Name->String, Name->Buffer);
    return TRUE;
}

static NTSTATUS SdbpGetKeyName(_In_ BOOL Machine, _In_ PCWSTR SubKey, _Inout_ PUNICODE_STRING Name)
{
    UNICODE_STRING User;
    NTSTATUS Status;

    if (Machine)
    {
        Status = RtlAppendUnicodeToString(Name, MACHINE_KEY);
    }
    else
    {
        Status = RtlFormatCurrentUserKeyPath(&User);
        if (NT_SUCCESS(Status))
        {
            Status = RtlAppendUnicodeStringToString(Name, &User);
            RtlFreeUnicodeString(&User);
        }
    }
    return NT_SUCCESS(Status) ? RtlAppendUnicodeToString(Name, SubKey) : Status;
}

static NTSTATUS SdbpOpenKey(
    _In_ BOOL Machine,
    _In_ PCWSTR SubKey,
    _In_ ACCESS_MASK Access,
    _In_ BOOL Create,
    _Out_ PHANDLE Key)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(&Name, OBJ_CASE_INSENSITIVE);
    WCHAR Buffer[MAX_LAYER_KEY];
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    Status = SdbpGetKeyName(Machine, SubKey, &Name);
    if (NT_SUCCESS(Status))
    {
        Access |= Wow64QueryFlag();
        if (Create)
            Status = NtCreateKey(Key, Access, &Attributes, 0, NULL, 0, NULL);
        else
            Status = NtOpenKey(Key, Access, &Attributes);
    }

    if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND)
        SHIM_INFO("No key \"%wZ\"\n", &Name);
    else if (!NT_SUCCESS(Status))
        SHIM_ERR("Unable to open key \"%wZ\": 0x%lx\n", &Name, Status);
    return Status;
}

static NTSTATUS SdbpCreateLayersKey(_In_ BOOL Machine, _Out_ PHANDLE Key)
{
    NTSTATUS Status = SdbpOpenKey(Machine, LAYERS_KEY, KEY_SET_VALUE, TRUE, Key);
    HANDLE Parent;

    if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
        return Status;

    Status = SdbpOpenKey(Machine, APPCOMPAT_KEY, KEY_CREATE_SUB_KEY, TRUE, &Parent);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = SdbpOpenKey(Machine, LAYERS_KEY, KEY_SET_VALUE, TRUE, Key);
    NtClose(Parent);
    return Status;
}

static DWORD SdbpReadLayers(
    _In_ PPROGRAM_NAME Program,
    _In_ BOOL Machine,
    _Out_writes_bytes_opt_(Room) PWSTR Layers,
    _In_ DWORD Room)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        BYTE Bytes[MAX_LAYER_VALUE];
    } Value;
    WCHAR Last = UNICODE_NULL;
    ULONG Length;
    DWORD Size;
    HANDLE Key;
    NTSTATUS Status;

    if (!NT_SUCCESS(SdbpOpenKey(Machine, LAYERS_KEY, KEY_QUERY_VALUE, FALSE, &Key)))
        return 0;
    Status = NtQueryValueKey(Key, &Program->String, KeyValuePartialInformation, &Value, sizeof(Value), &Length);
    NtClose(Key);
    if (!NT_SUCCESS(Status) || Value.Information.Type != REG_SZ)
    {
        SHIM_INFO("No layers for \"%wZ\": 0x%lx\n", &Program->String, Status);
        return 0;
    }

    Size = Value.Information.DataLength;
    if (Size >= sizeof(Last))
        CopyMemory(&Last, Value.Information.Data + Size - sizeof(Last), sizeof(Last));
    if (Size < sizeof(Last) || Last != UNICODE_NULL)
        Size += sizeof(Last);
    if (Layers && Size <= Room)
    {
        ZeroMemory(Layers, Room);
        CopyMemory(Layers, Value.Information.Data, Value.Information.DataLength);
    }
    return Size;
}

static BOOL SdbpDeleteLayers(_In_ PPROGRAM_NAME Program, _In_ BOOL Machine)
{
    HANDLE Key;
    NTSTATUS Status = SdbpOpenKey(Machine, LAYERS_KEY, KEY_SET_VALUE, FALSE, &Key);

    if (NT_SUCCESS(Status))
    {
        Status = NtDeleteValueKey(Key, &Program->String);
        NtClose(Key);
    }
    return NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_NOT_FOUND;
}

BOOL SdbDeletePermLayerKeys(PCWSTR wszPath, BOOL bMachine)
{
    PROGRAM_NAME Program;

    return SdbpGetProgramName(wszPath, &Program) && SdbpDeleteLayers(&Program, bMachine);
}

BOOL WINAPI AllowPermLayer(PCWSTR Path)
{
    if (!Path || wcslen(Path) <= 2 || Path[1] != L':')
    {
        SHIM_INFO("Not a full path we can operate on.\n");
        return FALSE;
    }
    if (SdbpGetDriveType(Path) == DRIVE_REMOTE)
    {
        SHIM_INFO("\"%S\" is on a remote drive.\n", Path);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI SdbGetPermLayerKeys(PCWSTR wszPath, PWSTR pwszLayers, PDWORD pdwBytes, DWORD dwFlags)
{
    PROGRAM_NAME Program;
    DWORD Room, UserSize, Total = 0;
    PWSTR UserLayers = pwszLayers;

    if (!wszPath || !pdwBytes)
    {
        SHIM_ERR("NULL parameter passed for wszPath or pdwBytes.\n");
        return FALSE;
    }
    if (!SdbpGetProgramName(wszPath, &Program))
        return FALSE;

    Room = *pdwBytes;
    if (pwszLayers)
        ZeroMemory(pwszLayers, Room);
    if (dwFlags & GPLK_MACHINE)
        Total = SdbpReadLayers(&Program, TRUE, pwszLayers, Room);
    if (dwFlags & GPLK_USER)
    {
        if (Total > Room)
            UserLayers = NULL;
        else if (UserLayers)
            UserLayers += Total / sizeof(WCHAR);

        UserSize = SdbpReadLayers(&Program, FALSE, UserLayers, UserLayers ? Room - Total : 0);
        if (UserLayers && Total && UserSize && UserSize <= Room - Total)
            UserLayers[-1] = L' ';
        Total += UserSize;
    }

    *pdwBytes = Total;
    return Total != 0 && (!pwszLayers || Total <= Room);
}

BOOL WINAPI SdbSetPermLayerKeys(PCWSTR wszPath, PCWSTR wszLayers, BOOL bMachine)
{
    PROGRAM_NAME Program;
    HANDLE Key;
    NTSTATUS Status;

    if (!SdbpGetProgramName(wszPath, &Program))
        return FALSE;
    if (!wszLayers || !*wszLayers)
        return SdbpDeleteLayers(&Program, bMachine);

    Status = SdbpCreateLayersKey(bMachine, &Key);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = NtSetValueKey(Key, &Program.String, 0, REG_SZ, (PVOID)wszLayers, SdbpStrsize(wszLayers));
    if (!NT_SUCCESS(Status))
        SHIM_ERR("Failed to write the layers of \"%wZ\": 0x%lx\n", &Program.String, Status);
    NtClose(Key);
    return NT_SUCCESS(Status);
}

static DWORD SdbpReadLayerFlags(_Inout_ PCWSTR *Layers)
{
    DWORD Flags = 0;
    PCWSTR Text;

    for (Text = *Layers; *Text && wcschr(LAYER_FLAGS LAYER_SPACES, *Text); ++Text)
        for (ULONG n = 0; n < _countof(LayerFlags); ++n)
            if (LayerFlags[n].Character == *Text)
                Flags |= LayerFlags[n].Flag;
    *Layers = Text;
    return Flags;
}

static BOOL SdbpAppendLayer(_Inout_updates_(MAX_LAYER_LENGTH) PWSTR Layers, _In_reads_(Length) PCWSTR Layer, _In_ size_t Length)
{
    if (*Layers && FAILED(StringCchCatW(Layers, MAX_LAYER_LENGTH, L" ")))
        return FALSE;
    return SUCCEEDED(StringCchCatNW(Layers, MAX_LAYER_LENGTH, Layer, Length));
}

static BOOL SdbpAppendOtherLayers(_Inout_updates_(MAX_LAYER_LENGTH) PWSTR Layers, _In_ PCWSTR Old, _In_ PCWSTR Layer)
{
    size_t LayerLength = wcslen(Layer);
    PCWSTR Next;

    for (Old += wcsspn(Old, LAYER_SPACES); *Old; Old = Next + wcsspn(Next, LAYER_SPACES))
    {
        size_t Length = wcscspn(Old, LAYER_ENDS);

        Next = Old + Length;
        if (*Next == L'<')
        {
            Next = wcschr(Next, L'>');
            if (!Next)
                break;
            ++Next;
        }
        if (Length == LayerLength && !_wcsnicmp(Old, Layer, Length))
            continue;
        if (!SdbpAppendLayer(Layers, Old, Next - Old))
            return FALSE;
    }
    return TRUE;
}

BOOL WINAPI SetPermLayerState(PCWSTR wszPath, PCWSTR wszLayer, DWORD dwFlags, BOOL bMachine, BOOL bEnable)
{
    WCHAR OldValue[MAX_LAYER_LENGTH];
    WCHAR Layers[MAX_LAYER_LENGTH] = L"";
    WCHAR NewValue[MAX_LAYER_LENGTH] = L"";
    DWORD Size = sizeof(OldValue), Flags, FlagCount = 0;
    PCWSTR OldLayers = OldValue;

    if (!wszPath || !wszLayer || (dwFlags & ~VALID_LAYER_FLAGS))
    {
        SHIM_ERR("Invalid argument\n");
        return FALSE;
    }
    if (wcspbrk(wszLayer, LAYER_NAME_REFUSED) || (*wszLayer && wcschr(LAYER_FLAGS, *wszLayer)))
    {
        SHIM_ERR("Only one layer without flags can be passed in at a time.\n");
        return FALSE;
    }

    if (!SdbGetPermLayerKeys(wszPath, OldValue, &Size, bMachine ? GPLK_MACHINE : GPLK_USER))
    {
        if (Size != 0)
            return FALSE;
        OldValue[0] = UNICODE_NULL;
    }

    Flags = SdbpReadLayerFlags(&OldLayers);
    if (bEnable)
        Flags |= dwFlags;
    else
        Flags &= ~dwFlags;

    /* TODO: a new layer that names a system version replaces the one that is set */
    if (bEnable && *wszLayer && !SdbpAppendLayer(Layers, wszLayer, wcslen(wszLayer)))
        return FALSE;
    if (!SdbpAppendOtherLayers(Layers, OldLayers, wszLayer))
        return FALSE;

    if (*Layers)
    {
        for (ULONG n = 0; n < _countof(LayerFlags); ++n)
            if (Flags & LayerFlags[n].Flag)
                NewValue[FlagCount++] = LayerFlags[n].Character;
        if (!SdbpAppendLayer(NewValue, Layers, wcslen(Layers)))
            return FALSE;
    }

    /* TODO: tell the application compatibility cache about the change */
    return SdbSetPermLayerKeys(wszPath, NewValue, bMachine);
}
