/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Add and remove the publishers and logs of a manifest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "manifest.h"
#include "xml.h"
#include <sddl.h>

#define FIRST_CHANNEL_ID 16

#define APPLICATION_ACCESS \
    L"O:BAG:SYD:(A;;0x2;;;S-1-15-2-1)" \
    L"(A;;0x2;;;S-1-15-3-1024-3153509613-960666767-3724611135-2725662640-12138253-543910227-1950414635-4190290187)" \
    L"(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x7;;;SO)(A;;0x3;;;IU)(A;;0x3;;;SU)(A;;0x3;;;S-1-5-3)(A;;0x3;;;S-1-5-33)" \
    L"(A;;0x1;;;S-1-5-32-573)"
#define SYSTEM_ACCESS \
    L"O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x3;;;BO)(A;;0x5;;;SO)(A;;0x1;;;IU)(A;;0x3;;;SU)(A;;0x1;;;S-1-5-3)" \
    L"(A;;0x2;;;S-1-5-33)(A;;0x1;;;S-1-5-32-573)"

typedef struct _MANIFEST
{
    ULONG Count;
    PMANIFEST_PROVIDER Providers;
    BOOL BadImport;
} MANIFEST, *PMANIFEST;

static PWSTR
TakeText(IXMLDOMNode *Node, PCWSTR Path)
{
    const BSTR Text = SelectText(Node, Path);
    PWSTR Copy = NULL;

    if (Text != NULL && *Text != UNICODE_NULL)
        Copy = _wcsdup(Text);
    SysFreeString(Text);
    return Copy;
}

static BOOL
ReadFlag(IXMLDOMNode *Node, PCWSTR Path, PBOOL Present, PBOOL Value)
{
    const PWSTR Text = TakeText(Node, Path);
    BOOL Valid = TRUE;

    *Present = Text != NULL;
    *Value = Text != NULL && (_wcsicmp(Text, L"true") == 0 || wcscmp(Text, L"1") == 0);
    if (Text != NULL && !*Value)
        Valid = _wcsicmp(Text, L"false") == 0 || wcscmp(Text, L"0") == 0;
    free(Text);
    return Valid;
}

static BOOL
ReadName(IXMLDOMNode *Node, PCWSTR Path, const PCWSTR *Names, ULONG Count, PBOOL Present, PDWORD Value)
{
    const PWSTR Text = TakeText(Node, Path);
    ULONG i = 0;

    *Present = Text != NULL;
    *Value = 0;
    if (Text == NULL)
        return TRUE;
    while (i < Count && _wcsicmp(Text, Names[i]) != 0)
        i++;
    free(Text);
    if (i == Count)
        return FALSE;
    *Value = i;
    return TRUE;
}

static BOOL
ReadNumber(IXMLDOMNode *Node, PCWSTR Path, PBOOL Present, PULONGLONG Value)
{
    const PWSTR Text = TakeText(Node, Path);
    PWSTR End = Text;

    *Present = Text != NULL;
    *Value = 0;
    if (Text == NULL)
        return TRUE;
    *Value = _wcstoui64(Text, &End, 0);
    *Present = End != Text && *End == UNICODE_NULL;
    free(Text);
    return *Present;
}

static DWORD
ReadPublishing(IXMLDOMNode *Node, PCHANNEL Channel)
{
    static const PCWSTR Paths[NumberCountOf] =
    {
        L"c:logging/c:maxSize", L"c:publishing/c:bufferSize", L"c:publishing/c:minBuffers", L"c:publishing/c:maxBuffers",
        L"c:publishing/c:latency", L"c:publishing/c:fileMax", L"c:publishing/c:level", L"c:publishing/c:keywords"
    };
    static const PCWSTR Clocks[] = { L"SystemTime", L"QPC" };
    ULONG i;

    if (!ReadFlag(Node, L"c:logging/c:retention", &Channel->HasRetention, &Channel->Retention) ||
        !ReadFlag(Node, L"c:logging/c:autoBackup", &Channel->HasAutoBackup, &Channel->AutoBackup) ||
        !ReadName(Node, L"c:publishing/c:clockType", Clocks, ARRAYSIZE(Clocks), &Channel->HasClock, &Channel->Clock))
        return ERROR_INVALID_DATA;
    for (i = 0; i < NumberCountOf; i++)
    {
        if (!ReadNumber(Node, Paths[i], &Channel->HasNumber[i], &Channel->Numbers[i]))
            return ERROR_INVALID_PARAMETER;
    }
    if (Channel->HasNumber[NumberFileMax] && Channel->Numbers[NumberFileMax] != 1 &&
        (Channel->Type == EvtChannelTypeAdmin || Channel->Type == EvtChannelTypeOperational))
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

static DWORD
ReadAccess(IXMLDOMNode *Node, PCHANNEL Channel)
{
    PSECURITY_DESCRIPTOR Descriptor;

    Channel->Access = TakeText(Node, L"@access");
    if (Channel->Access == NULL)
        Channel->Access = _wcsdup(Channel->Isolation == EvtChannelIsolationTypeSystem ? SYSTEM_ACCESS : APPLICATION_ACCESS);
    if (Channel->Access == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Channel->Access, SDDL_REVISION_1, &Descriptor, NULL))
        return ERROR_INVALID_PARAMETER;
    LocalFree(Descriptor);
    return ERROR_SUCCESS;
}

static DWORD
ReportValue(IXMLDOMNode *Node, PCWSTR Path, UINT Id, const MANIFEST_PROVIDER *Provider, const CHANNEL *Channel)
{
    const PWSTR Text = TakeText(Node, Path);

    PrintMessage(Id, Provider->Guid, Channel->Name, Text != NULL ? Text : L"");
    free(Text);
    return ERROR_INVALID_DATA;
}

static DWORD
ReadType(IXMLDOMNode *Node, const MANIFEST_PROVIDER *Provider, PCHANNEL Channel)
{
    static const PCWSTR Types[] = { L"Admin", L"Operational", L"Analytic", L"Debug" };
    BOOL Present;

    if (ReadName(Node, L"@type", Types, ARRAYSIZE(Types), &Present, &Channel->Type) && Present)
        return ERROR_SUCCESS;
    if (Present)
        return ReportValue(Node, L"@type", IDS_BAD_TYPE, Provider, Channel);
    PrintMessage(IDS_NO_TYPE, Provider->Guid, Channel->Name);
    return ERROR_INVALID_DATA;
}

static DWORD
ReadOwnChannel(IXMLDOMNode *Node, const MANIFEST_PROVIDER *Provider, PCHANNEL Channel)
{
    static const PCWSTR Isolations[] = { L"Application", L"System", L"Custom" };
    BOOL Present;
    DWORD Error;

    Error = ReadType(Node, Provider, Channel);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!ReadName(Node, L"@isolation", Isolations, ARRAYSIZE(Isolations), &Present, &Channel->Isolation))
        return ReportValue(Node, L"@isolation", IDS_BAD_ISOLATION, Provider, Channel);
    if (!ReadFlag(Node, L"@enabled", &Present, &Channel->Enabled))
        return ERROR_INVALID_DATA;
    if (wcslen(Channel->Name) > 255 || wcspbrk(Channel->Name, L"\\:*?\"<>|") != NULL)
        return ERROR_EVT_INVALID_CHANNEL_PATH;
    Error = ReadPublishing(Node, Channel);
    return Error == ERROR_SUCCESS ? ReadAccess(Node, Channel) : Error;
}

static DWORD
GetKnownId(PCWSTR Name)
{
    if (_wcsicmp(Name, L"System") == 0)
        return 8;
    if (_wcsicmp(Name, L"Application") == 0)
        return 9;
    return _wcsicmp(Name, L"Security") == 0 ? 10 : 0;
}

static BOOL
IsIdUsed(const MANIFEST_PROVIDER *Provider, DWORD Id)
{
    ULONG i;

    for (i = 0; i < Provider->ChannelCount - 1; i++)
    {
        if (Provider->Channels[i].Id == Id)
            return TRUE;
    }
    return FALSE;
}

static VOID
ReadId(IXMLDOMNode *Node, const MANIFEST_PROVIDER *Provider, PCHANNEL Channel, PDWORD NextId)
{
    const PWSTR Value = TakeText(Node, L"@value");

    Channel->Id = Channel->Imported ? GetKnownId(Channel->Name) : 0;
    if (Value != NULL)
        Channel->Id = wcstoul(Value, NULL, 10);
    else if (Channel->Id == 0)
    {
        while (IsIdUsed(Provider, *NextId))
            ++*NextId;
        Channel->Id = (*NextId)++;
    }
    free(Value);
}

static DWORD
ReadChannel(IXMLDOMNode *Node, PMANIFEST_PROVIDER Provider, PDWORD NextId)
{
    const PCHANNEL Channel = &Provider->Channels[Provider->ChannelCount++];
    BSTR Tag = NULL;
    ULONG i;

    if (IXMLDOMNode_get_baseName(Node, &Tag) != S_OK)
        return ERROR_NOT_ENOUGH_MEMORY;
    Channel->Imported = wcscmp(Tag, L"importChannel") == 0;
    SysFreeString(Tag);
    Channel->Name = TakeText(Node, L"@name");
    if (Channel->Name == NULL)
        return ERROR_INVALID_DATA;
    for (i = 0; i < Provider->ChannelCount - 1; i++)
    {
        if (_wcsicmp(Provider->Channels[i].Name, Channel->Name) == 0)
            return ERROR_ALREADY_EXISTS;
    }
    ReadId(Node, Provider, Channel, NextId);
    return Channel->Imported ? ERROR_SUCCESS : ReadOwnChannel(Node, Provider, Channel);
}

static DWORD
ReadChannels(IXMLDOMNode *Node, PMANIFEST_PROVIDER Provider)
{
    IXMLDOMNodeList *List = SelectNodes(Node, L"c:channels/c:channel | c:channels/c:importChannel");
    DWORD NextId = FIRST_CHANNEL_ID, Error = ERROR_SUCCESS;
    IXMLDOMNode *Item;
    LONG Count = 0;

    if (List == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    IXMLDOMNodeList_get_length(List, &Count);
    if (Count > 0)
    {
        Provider->Channels = calloc(Count, sizeof(*Provider->Channels));
        if (Provider->Channels == NULL)
            Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    while (Error == ERROR_SUCCESS && Provider->ChannelCount < (ULONG)Count && IXMLDOMNodeList_nextNode(List, &Item) == S_OK)
    {
        Error = ReadChannel(Item, Provider, &NextId);
        IXMLDOMNode_Release(Item);
    }
    IXMLDOMNodeList_Release(List);
    return Error;
}

static DWORD
ReadIdentity(IXMLDOMNode *Node, PMANIFEST_PROVIDER Provider)
{
    const PWSTR Text = TakeText(Node, L"@guid");
    HRESULT Result;
    GUID Guid;

    if (Text == NULL)
    {
        PrintMessage(IDS_NO_GUID);
        return ERROR_INVALID_DATA;
    }
    Result = CLSIDFromString(Text, &Guid);
    free(Text);
    if (FAILED(Result))
        return ERROR_INVALID_DATA;
    StringFromGUID2(&Guid, Provider->Guid, ARRAYSIZE(Provider->Guid));
    _wcslwr(Provider->Guid);
    Provider->Name = TakeText(Node, L"@name");
    if (Provider->Name != NULL)
        return ERROR_SUCCESS;
    PrintMessage(IDS_NO_NAME, Provider->Guid);
    return ERROR_INVALID_DATA;
}

static PWSTR
GetFileOption(const COMMAND_LINE *Line, OPTION_ID Id, IXMLDOMNode *Node, PCWSTR Path)
{
    return Line->Values[Id] != NULL ? _wcsdup(Line->Values[Id]) : TakeText(Node, Path);
}

static BOOL
HasTemplate(HMODULE Module, PCWSTR Guid)
{
    const HRSRC Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), L"WEVT_TEMPLATE");
    const BYTE *Data;
    DWORD Size, Offset;
    GUID Wanted;

    if (Resource == NULL || FAILED(CLSIDFromString(Guid, &Wanted)))
        return FALSE;
    Size = SizeofResource(Module, Resource);
    Data = LockResource(LoadResource(Module, Resource));
    if (Data == NULL)
        return FALSE;
    for (Offset = 0; Offset + sizeof(GUID) <= Size; Offset += sizeof(DWORD))
    {
        if (memcmp(Data + Offset, &Wanted, sizeof(GUID)) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOL
CheckResourceFile(const MANIFEST_PROVIDER *Provider)
{
    PVOID Redirection;
    WCHAR Full[MAX_PATH];
    HMODULE Module;
    BOOL Redirected, Found;
    DWORD Length;

    if (Provider->ResourceFile == NULL)
    {
        PrintMessage(IDS_NO_RESOURCE_NAME);
        return TRUE;
    }
    Length = ExpandEnvironmentStringsW(Provider->ResourceFile, Full, ARRAYSIZE(Full));
    if (Length == 0 || Length > ARRAYSIZE(Full))
        return FALSE;
    Redirected = Wow64DisableWow64FsRedirection(&Redirection);
    Module = LoadLibraryExW(Full, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (Redirected)
        Wow64RevertWow64FsRedirection(Redirection);
    if (Module == NULL)
    {
        PrintMessage(IDS_NO_RESOURCE_FILE, Provider->Name, Full);
        return FALSE;
    }
    Found = HasTemplate(Module, Provider->Guid);
    FreeLibrary(Module);
    if (!Found)
        PrintMessage(IDS_NOT_IN_RESOURCE, Provider->Name, Full);
    return Found;
}

static DWORD
CheckInstalled(const MANIFEST *Manifest, const MANIFEST_PROVIDER *Provider)
{
    WCHAR Other[39];
    ULONG i;

    if (FindOtherProvider(Provider->Name, Provider->Guid, Other))
    {
        PrintMessage(IDS_OTHER_GUID, Provider->Name, Other);
        return ERROR_EVT_CONFIGURATION_ERROR;
    }
    if (IsInstalled(Provider->Guid))
        PrintMessage(IDS_INSTALLED, Provider->Guid);
    for (i = 0; i < Manifest->Count - 1; i++)
    {
        if (_wcsicmp(Manifest->Providers[i].Name, Provider->Name) == 0 ||
            _wcsicmp(Manifest->Providers[i].Guid, Provider->Guid) == 0)
            return ERROR_EVT_CONFIGURATION_ERROR;
    }
    return ERROR_SUCCESS;
}

static DWORD
CheckOwners(IXMLDOMNode *Node, const MANIFEST_PROVIDER *Provider)
{
    IXMLDOMNodeList *List = SelectNodes(Node, L"c:channels/c:channel");
    WCHAR Other[39], Name[256];
    DWORD Error = ERROR_SUCCESS;
    IXMLDOMNode *Item;
    PWSTR Channel;

    if (List == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    while (Error == ERROR_SUCCESS && IXMLDOMNodeList_nextNode(List, &Item) == S_OK)
    {
        Channel = TakeText(Item, L"@name");
        if (Channel == NULL)
        {
            PrintMessage(IDS_NO_CHANNEL_NAME, Provider->Guid, Provider->Name);
            Error = ERROR_INVALID_DATA;
        }
        else if (FindOtherOwner(Channel, Provider->Guid, Other))
        {
            GetProviderName(Other, Name);
            PrintMessage(IDS_OTHER_OWNER, Channel, Name, Other);
            Error = ERROR_EVT_CONFIGURATION_ERROR;
        }
        free(Channel);
        IXMLDOMNode_Release(Item);
    }
    IXMLDOMNodeList_Release(List);
    return Error;
}

static BOOL
CheckImports(const MANIFEST_PROVIDER *Provider)
{
    BOOL Valid = TRUE;
    ULONG i;

    for (i = 0; i < Provider->ChannelCount; i++)
    {
        if (!Provider->Channels[i].Imported || FindChannel(Provider->Channels[i].Name) == ERROR_SUCCESS)
            continue;
        PrintMessage(IDS_BAD_IMPORT, Provider->Name, Provider->Channels[i].Name);
        Valid = FALSE;
    }
    if (!Valid)
        PrintMessage(IDS_NOT_ASSERTED);
    return Valid;
}

static DWORD
ReadProvider(const COMMAND_LINE *Line, BOOL Install, IXMLDOMNode *Node, PMANIFEST Manifest)
{
    const PMANIFEST_PROVIDER Provider = &Manifest->Providers[Manifest->Count++];
    DWORD Error;
    BOOL Found;

    Error = ReadIdentity(Node, Provider);
    if (Error != ERROR_SUCCESS || !Install)
        return Error;
    Provider->HelpLink = TakeText(Node, L"@helpLink");
    Provider->ResourceFile = GetFileOption(Line, OptionResourceFile, Node, L"@resourceFileName");
    Provider->MessageFile = GetFileOption(Line, OptionMessageFile, Node, L"@messageFileName");
    Provider->ParameterFile = GetFileOption(Line, OptionParameterFile, Node, L"@parameterFileName");
    Error = CheckInstalled(Manifest, Provider);
    if (Error == ERROR_SUCCESS)
        Error = CheckOwners(Node, Provider);
    if (Error != ERROR_SUCCESS)
        return Error;
    Found = CheckResourceFile(Provider);
    Error = ReadChannels(Node, Provider);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!CheckImports(Provider))
        Manifest->BadImport = TRUE;
    else if (!Found && Provider->ChannelCount != 0)
        PrintMessage(IDS_NOT_ACCESSIBLE, Provider->Name);
    return ERROR_SUCCESS;
}

static VOID
FreeManifest(PMANIFEST Manifest)
{
    PMANIFEST_PROVIDER Provider;
    ULONG i, j;

    for (i = 0; i < Manifest->Count; i++)
    {
        Provider = &Manifest->Providers[i];
        for (j = 0; j < Provider->ChannelCount; j++)
        {
            free(Provider->Channels[j].Name);
            free(Provider->Channels[j].Access);
        }
        free(Provider->Channels);
        free(Provider->Name);
        free(Provider->HelpLink);
        free(Provider->ResourceFile);
        free(Provider->MessageFile);
        free(Provider->ParameterFile);
    }
    free(Manifest->Providers);
}

static DWORD
ReadProviders(const COMMAND_LINE *Line, BOOL Install, IXMLDOMNode *Events, PMANIFEST Manifest)
{
    IXMLDOMNodeList *List = SelectNodes(Events, L"c:provider");
    DWORD Error = ERROR_SUCCESS;
    IXMLDOMNode *Item;
    LONG Count = 0;

    if (List == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    IXMLDOMNodeList_get_length(List, &Count);
    if (Count > 0)
    {
        Manifest->Providers = calloc(Count, sizeof(*Manifest->Providers));
        if (Manifest->Providers == NULL)
            Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    while (Error == ERROR_SUCCESS && Manifest->Count < (ULONG)Count && IXMLDOMNodeList_nextNode(List, &Item) == S_OK)
    {
        Error = ReadProvider(Line, Install, Item, Manifest);
        IXMLDOMNode_Release(Item);
    }
    IXMLDOMNodeList_Release(List);
    return Error;
}

static DWORD
ReadManifest(const COMMAND_LINE *Line, BOOL Install, PMANIFEST Manifest)
{
    const PCWSTR Path = Line->Arguments[0];
    IXMLDOMDocument2 *Document;
    IXMLDOMNode *Events;
    DWORD Error;

    Error = OpenXml(Path, &Document);
    if (Error == ERROR_SUCCESS)
    {
        Events = SelectNode((IXMLDOMNode *)Document, L"/c:instrumentationManifest/c:instrumentation/c:events | "
                                                     L"/a:assembly/a:instrumentation/c:events");
        if (Events != NULL)
        {
            Error = ReadProviders(Line, Install, Events, Manifest);
            if (Error != ERROR_SUCCESS)
                ReportSystem(Error);
            IXMLDOMNode_Release(Events);
        }
        else
            Error = Report(ERROR_NOT_FOUND, IDS_NO_EVENTS_NODE, Path);
    }
    if (Document != NULL)
        IXMLDOMDocument2_Release(Document);
    return Error;
}

static DWORD
RunManifest(const COMMAND_LINE *Line, BOOL Install)
{
    MANIFEST Manifest = { 0 };
    DWORD Error, Failure = ERROR_SUCCESS;
    ULONG i;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Error = ReadManifest(Line, Install, &Manifest);
    CoUninitialize();
    for (i = 0; Error == ERROR_SUCCESS && Failure == ERROR_SUCCESS && i < Manifest.Count; i++)
        Failure = Install ? RegisterProvider(&Manifest.Providers[i]) : UnregisterProvider(Manifest.Providers[i].Guid);
    if (Failure != ERROR_SUCCESS)
    {
        ReportSystem(Failure);
        Error = Failure;
    }
    else if (Error == ERROR_SUCCESS && Manifest.BadImport)
        Error = Report(ERROR_EVT_CHANNEL_NOT_FOUND, IDS_NOT_ENABLED, NULL);
    FreeManifest(&Manifest);
    return Error;
}

DWORD
InstallManifest(const COMMAND_LINE *Line)
{
    return RunManifest(Line, TRUE);
}

DWORD
UninstallManifest(const COMMAND_LINE *Line)
{
    return RunManifest(Line, FALSE);
}
