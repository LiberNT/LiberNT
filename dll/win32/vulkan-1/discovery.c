/*
 * PROJECT:     LiberNT Vulkan loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Where drivers and layers are registered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "vulkan_private.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strsafe.h>
#include <d3dkmthk.h>

#define VK_REGISTRY_VALUE_MAX 0x10000

BOOL vk_is_elevated(void)
{
    union
    {
        TOKEN_MANDATORY_LABEL Label;
        BYTE Bytes[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    } Info;
    BOOL Elevated = FALSE;
    HANDLE Token;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenIntegrityLevel, &Info, sizeof(Info), &Size))
    {
        Elevated = *GetSidSubAuthority(Info.Label.Label.Sid, *GetSidSubAuthorityCount(Info.Label.Label.Sid) - 1) >=
                   SECURITY_MANDATORY_HIGH_RID;
    }
    CloseHandle(Token);
    return Elevated;
}

/* Whoever sets the environment of an elevated process must not choose what it loads. */
WCHAR *vk_environment(const WCHAR *Name)
{
    DWORD Size = GetEnvironmentVariableW(Name, NULL, 0);
    WCHAR *Value;

    if (Size < 2 || vk_is_elevated())
        return NULL;
    Value = vk_alloc(Size * sizeof(WCHAR));
    if (Value && GetEnvironmentVariableW(Name, Value, Size) != Size - 1)
    {
        vk_free(Value);
        Value = NULL;
    }
    return Value;
}

BOOL vk_environment_matches(const char *Name, const char *Value)
{
    DWORD Size = GetEnvironmentVariableA(Name, NULL, 0);
    BOOL Matches;
    char *Text;

    if (!Size)
        return FALSE;
    if (!Value)
        return TRUE;
    Text = vk_alloc(Size);
    if (!Text)
        return FALSE;
    Matches = GetEnvironmentVariableA(Name, Text, Size) < Size && !strcmp(Text, Value);
    vk_free(Text);
    return Matches;
}

static int __cdecl vk_compare_paths(const void *First, const void *Second)
{
    return _wcsicmp(*(WCHAR *const *)First, *(WCHAR *const *)Second);
}

static void vk_enumerate_folder(const WCHAR *Folder, vk_manifest_callback Callback, void *Context)
{
    const SIZE_T Chars = wcslen(Folder) + MAX_PATH + 2;
    WCHAR **Paths = NULL, **Grown, *Path;
    ULONG Count = 0, i;
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    Path = vk_alloc(Chars * sizeof(WCHAR));
    if (!Path)
        return;
    StringCchPrintfW(Path, Chars, L"%s\\*.json", Folder);
    Find = FindFirstFileW(Path, &Data);
    vk_free(Path);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        Path = vk_alloc(Chars * sizeof(WCHAR));
        Grown = vk_alloc((Count + 1) * sizeof(*Grown));
        if (!Path || !Grown)
        {
            vk_free(Path);
            vk_free(Grown);
            break;
        }
        StringCchPrintfW(Path, Chars, L"%s\\%s", Folder, Data.cFileName);
        if (Count)
            memcpy(Grown, Paths, Count * sizeof(*Paths));
        vk_free(Paths);
        Paths = Grown;
        Paths[Count++] = Path;
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);

    if (Count)
        qsort(Paths, Count, sizeof(*Paths), vk_compare_paths);
    for (i = 0; i < Count; i++)
    {
        Callback(Paths[i], Context);
        vk_free(Paths[i]);
    }
    vk_free(Paths);
}

void vk_enumerate_path_list(const WCHAR *List, vk_manifest_callback Callback, void *Context)
{
    const WCHAR *End;
    DWORD Attributes;
    SIZE_T Length;
    WCHAR *Path;

    for (; *List; List = *End ? End + 1 : End)
    {
        End = wcschr(List, L';');
        if (!End)
            End = List + wcslen(List);
        Length = End - List;
        while (Length && (List[Length - 1] == L'\\' || List[Length - 1] == L'/'))
            Length--;
        if (!Length)
            continue;
        Path = vk_alloc((Length + 1) * sizeof(WCHAR));
        if (!Path)
            return;
        memcpy(Path, List, Length * sizeof(WCHAR));
        Attributes = GetFileAttributesW(Path);
        if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY))
            vk_enumerate_folder(Path, Callback, Context);
        else
            Callback(Path, Context);
        vk_free(Path);
    }
}

void vk_enumerate_registry(HKEY Root, const WCHAR *KeyName, vk_manifest_callback Callback, void *Context)
{
    DWORD Index, NameChars, MaxChars, Type, Data, DataSize;
    WCHAR *Name;
    LONG Status;
    HKEY Key;

    if (RegOpenKeyExW(Root, KeyName, 0, KEY_READ, &Key))
        return;
    if (!RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &MaxChars, NULL, NULL, NULL) &&
        (Name = vk_alloc((MaxChars + 1) * sizeof(WCHAR))) != NULL)
    {
        for (Index = 0;; Index++)
        {
            NameChars = MaxChars + 1;
            DataSize = sizeof(Data);
            Status = RegEnumValueW(Key, Index, Name, &NameChars, NULL, &Type, (BYTE *)&Data, &DataSize);
            if (Status == ERROR_MORE_DATA)
                continue;
            if (Status)
                break;
            if (Type == REG_DWORD && DataSize == sizeof(Data) && !Data)
                Callback(Name, Context);
        }
        vk_free(Name);
    }
    RegCloseKey(Key);
}

static WCHAR *vk_query_adapter_value(D3DKMT_HANDLE Adapter, const WCHAR *ValueName, ULONG ValueType)
{
    D3DKMT_QUERYADAPTERINFO Query;
    D3DDDI_QUERYREGISTRY_INFO *Info;
    UINT Size = sizeof(*Info);
    WCHAR *Value = NULL;
    ULONG Chars;

    for (;;)
    {
        Info = vk_alloc(Size);
        if (!Info)
            return NULL;
        Info->QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
        Info->QueryFlags.TranslatePath = 1;
        Info->ValueType = ValueType;
        if (FAILED(StringCchCopyW(Info->ValueName, ARRAYSIZE(Info->ValueName), ValueName)))
            break;

        ZeroMemory(&Query, sizeof(Query));
        Query.hAdapter = Adapter;
        Query.Type = KMTQAITYPE_QUERYREGISTRY;
        Query.pPrivateDriverData = Info;
        Query.PrivateDriverDataSize = Size;
        if (D3DKMTQueryAdapterInfo(&Query) < 0)
            break;

        if (Info->Status == D3DDDI_QUERYREGISTRY_STATUS_BUFFER_OVERFLOW &&
            Size == sizeof(*Info) && Info->OutputValueSize < VK_REGISTRY_VALUE_MAX)
        {
            Size = FIELD_OFFSET(D3DDDI_QUERYREGISTRY_INFO, OutputString) + Info->OutputValueSize;
            if (Size < sizeof(*Info))
                Size = sizeof(*Info);
            vk_free(Info);
            continue;
        }

        if (Info->Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS)
        {
            Chars = Info->OutputValueSize / sizeof(WCHAR);
            Value = vk_alloc((Chars + 2) * sizeof(WCHAR));
            if (Value)
                memcpy(Value, Info->OutputString, Chars * sizeof(WCHAR));
        }
        break;
    }

    vk_free(Info);
    return Value;
}

static BOOL vk_is_bridge_or_software(const WCHAR *Path)
{
    static const WCHAR *const Names[] = { L"d3d12vk.dll", L"softgpud3d12.dll", L"d3d10warp.dll" };
    const WCHAR *Base = Path;
    ULONG i;

    for (; *Path; Path++)
    {
        if (*Path == L'\\' || *Path == L'/')
            Base = Path + 1;
    }
    for (i = 0; i < ARRAYSIZE(Names) && _wcsicmp(Base, Names[i]); i++) ;
    return !*Base || i < ARRAYSIZE(Names);
}

static BOOL vk_adapter_has_native_dx12(D3DKMT_HANDLE Adapter)
{
    D3DKMT_UMDFILENAMEINFO Name;
    D3DKMT_QUERYADAPTERINFO Query;

    ZeroMemory(&Name, sizeof(Name));
    ZeroMemory(&Query, sizeof(Query));
    Name.Version = KMTUMDVERSION_DX12;
    Query.hAdapter = Adapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Name;
    Query.PrivateDriverDataSize = sizeof(Name);
    if (D3DKMTQueryAdapterInfo(&Query) < 0)
        return FALSE;
    Name.UmdFileName[ARRAYSIZE(Name.UmdFileName) - 1] = UNICODE_NULL;
    return !vk_is_bridge_or_software(Name.UmdFileName);
}

static BOOL vk_is_wow64_process(void)
{
    BOOL Wow64;

    return IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64;
}

static BOOL vk_walk_adapters(const WCHAR *ValueName, BOOL Software, vk_manifest_callback Callback, void *Context)
{
    D3DKMT_ENUMADAPTERS2 Enumeration;
    D3DKMT_ADAPTERINFO *Adapters;
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_ADAPTERTYPE Type;
    D3DKMT_CLOSEADAPTER Close;
    WCHAR Wow64Name[64], *Value, *Path;
    BOOL Found = FALSE;
    ULONG i;

    if (ValueName && vk_is_wow64_process())
    {
        if (FAILED(StringCchPrintfW(Wow64Name, ARRAYSIZE(Wow64Name), L"%sWow", ValueName)))
            return FALSE;
        ValueName = Wow64Name;
    }

    ZeroMemory(&Enumeration, sizeof(Enumeration));
    if (D3DKMTEnumAdapters2(&Enumeration) < 0 || !Enumeration.NumAdapters)
        return FALSE;
    Adapters = vk_alloc(Enumeration.NumAdapters * sizeof(*Adapters));
    if (!Adapters)
        return FALSE;
    Enumeration.pAdapters = Adapters;
    if (D3DKMTEnumAdapters2(&Enumeration) < 0)
    {
        vk_free(Adapters);
        return FALSE;
    }

    for (i = 0; i < Enumeration.NumAdapters; i++)
    {
        ZeroMemory(&Type, sizeof(Type));
        ZeroMemory(&Query, sizeof(Query));
        Query.hAdapter = Adapters[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0 && (Software ? Type.SoftwareDevice : !Type.SoftwareDevice && Type.RenderSupported))
        {
            if (ValueName)
            {
                Value = vk_query_adapter_value(Adapters[i].hAdapter, ValueName, REG_MULTI_SZ);
                if (!Value)
                    Value = vk_query_adapter_value(Adapters[i].hAdapter, ValueName, REG_SZ);
                for (Path = Value; Path && *Path; Path += wcslen(Path) + 1)
                    Callback(Path, Context);
                vk_free(Value);
            }
            else if (vk_adapter_has_native_dx12(Adapters[i].hAdapter))
            {
                Found = TRUE;
            }
        }
        Close.hAdapter = Adapters[i].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    vk_free(Adapters);
    return Found;
}

void vk_enumerate_adapters(const WCHAR *ValueName, BOOL Software, vk_manifest_callback Callback, void *Context)
{
    vk_walk_adapters(ValueName, Software, Callback, Context);
}

BOOL vk_has_native_dx12_adapter(void)
{
    return vk_walk_adapters(NULL, FALSE, NULL, NULL);
}

static BOOL vk_glob_matches(const char *Pattern, SIZE_T Length, const char *Name)
{
    for (; Length; Pattern++, Length--, Name++)
    {
        if (*Pattern == '*')
        {
            do
            {
                if (vk_glob_matches(Pattern + 1, Length - 1, Name))
                    return TRUE;
            } while (*Name++);
            return FALSE;
        }
        if (!*Name || _strnicmp(Pattern, Name, 1))
            return FALSE;
    }
    return !*Name;
}

BOOL vk_filter_matches(const WCHAR *Filter, const char *Name, BOOL Implicit)
{
    char Pattern[256];
    const WCHAR *End;
    int Length;

    if (!Filter)
        return FALSE;
    for (; *Filter; Filter = *End ? End + 1 : End)
    {
        End = wcschr(Filter, L',');
        if (!End)
            End = Filter + wcslen(Filter);
        Length = End > Filter ? WideCharToMultiByte(CP_UTF8, 0, Filter, End - Filter, Pattern, sizeof(Pattern) - 1, NULL, NULL) : 0;
        if (Length <= 0)
            continue;
        Pattern[Length] = 0;
        if (!_stricmp(Pattern, "~all~") || !_stricmp(Pattern, Implicit ? "~implicit~" : "~explicit~") ||
            vk_glob_matches(Pattern, Length, Name))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Vulkan is variant 0; other variants are other interfaces. */
BOOL vk_manifest_version(const struct vk_json *Object, uint32_t *Version)
{
    const char *Text = vk_json_string(Object, "api_version");
    unsigned int Parts[4] = { 0 };
    int Count;

    if (!Text)
        return FALSE;
    Count = sscanf(Text, "%u.%u.%u.%u", &Parts[0], &Parts[1], &Parts[2], &Parts[3]);
    if (Count == 4)
    {
        if (Parts[0])
            return FALSE;
        memmove(Parts, Parts + 1, 3 * sizeof(*Parts));
    }
    if (Count < 2)
        return FALSE;
    *Version = VK_MAKE_API_VERSION(0, Parts[0], Parts[1], Parts[2]);
    return TRUE;
}

BOOL vk_manifest_library(const struct vk_json *Object, const WCHAR *ManifestPath, WCHAR *Library, DWORD LibraryChars)
{
    const char *Architecture = vk_json_string(Object, "library_arch");
    const char *Text = vk_json_string(Object, "library_path");
    const WCHAR *Slash, *Other;
    WCHAR Path[MAX_PATH];

    if (Architecture && strcmp(Architecture, sizeof(void *) == 8 ? "64" : "32"))
        return FALSE;
    if (!Text || !*Text || !MultiByteToWideChar(CP_UTF8, 0, Text, -1, Path, ARRAYSIZE(Path)))
        return FALSE;
    if (!wcspbrk(Path, L"\\/") || Path[0] == L'\\' || Path[0] == L'/' || Path[1] == L':')
        return SUCCEEDED(StringCchCopyW(Library, LibraryChars, Path));

    Slash = wcsrchr(ManifestPath, L'\\');
    Other = wcsrchr(ManifestPath, L'/');
    if (!Slash || (Other && Other > Slash))
        Slash = Other;
    return Slash && SUCCEEDED(StringCchCopyNW(Library, LibraryChars, ManifestPath, Slash - ManifestPath + 1)) &&
           SUCCEEDED(StringCchCatW(Library, LibraryChars, Path));
}

BOOL vk_has_name(const struct vk_names *Names, const char *Name)
{
    ULONG i;

    for (i = 0; i < Names->Count && strcmp(Names->Properties[i].extensionName, Name); i++) ;
    return i < Names->Count;
}

BOOL vk_add_name(struct vk_names *Names, const char *Name, uint32_t Version)
{
    VkExtensionProperties *Grown;

    if (vk_has_name(Names, Name))
        return TRUE;
    Grown = vk_alloc((Names->Count + 1) * sizeof(*Grown));
    if (!Grown)
        return FALSE;
    if (Names->Count)
        memcpy(Grown, Names->Properties, Names->Count * sizeof(*Grown));
    vk_free(Names->Properties);
    Names->Properties = Grown;
    StringCchCopyA(Grown[Names->Count].extensionName, VK_MAX_EXTENSION_NAME_SIZE, Name);
    Grown[Names->Count++].specVersion = Version;
    return TRUE;
}

VkResult vk_return_names(const struct vk_names *Names, uint32_t *Count, VkExtensionProperties *Properties)
{
    if (!Properties)
    {
        *Count = Names->Count;
        return VK_SUCCESS;
    }
    if (*Count > Names->Count)
        *Count = Names->Count;
    if (*Count)
        memcpy(Properties, Names->Properties, *Count * sizeof(*Properties));
    return *Count < Names->Count ? VK_INCOMPLETE : VK_SUCCESS;
}
