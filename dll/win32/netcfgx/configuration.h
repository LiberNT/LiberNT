/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration object and the components that belong to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _CONFIGURATION CONFIGURATION;

typedef enum _COMPONENT_TEXT
{
    TextInstance,
    TextId,
    TextDisplayName,
    TextHelp,
    TextBindName,
    TextService,
    TextNotifyObject,
    TextUpperRange,
    TextLowerRange,
    TextFilterMedia,
    TextBindings,
    TextDeviceId,
    TextDriverKey,
    TextCount
} COMPONENT_TEXT;

/* A component lives as long as its configuration, and a reference to it is one to the configuration */
typedef struct _COMPONENT
{
    INetCfgComponent Component;
    INetCfgComponentBindings Bindings;
    INetCfgComponentPrivate Private;
    CONFIGURATION *Configuration;
    struct _COMPONENT *Next;
    BOOL Present;
    BOOL Reached;
    GUID ClassGuid;
    GUID InstanceGuid;
    PWSTR Texts[TextCount];
    DWORD Characteristics;
    DEVINST Device;
    INetCfgComponentControl *Control;
    INetCfgComponentPropertyUi *PropertyUi;

    /* The notify object of TCP/IP reports a change with ((INetCfgComponentImpl *)Component)->pItem->bChanged */
    struct _COMPONENT *pItem;
    BOOL bChanged;
} COMPONENT, INetCfgComponentImpl;

struct _CONFIGURATION
{
    INetCfg Configuration;
    INetCfgLock Lock;
    INetCfgPnpReconfigCallback Reconfiguration;
    LONG References;
    BOOL Initialized;
    PWSTR LockHolder;
    COMPONENT *Components;
};

/* Windows uses at most 4 components on a path, so this only ends a search that goes on for ever */
#define MAX_BINDING_DEPTH 16

/* From the owner down to the adapter */
typedef struct _BINDING_PATH
{
    struct _BINDING_PATH *Next;
    ULONG Depth;
    COMPONENT *Components[MAX_BINDING_DEPTH];
} BINDING_PATH;

/* componentlist.c */
BOOL IsComponentClass(_In_ const GUID *ClassGuid);
BOOL IsAdapterClass(_In_ const GUID *ClassGuid);
COMPONENT *NextComponent(_In_opt_ COMPONENT *Component, _In_opt_ const GUID *ClassGuid);
COMPONENT *FindComponent(_In_ const CONFIGURATION *Configuration, _In_opt_ const GUID *ClassGuid, _In_ PCWSTR ComponentId);
COMPONENT *FromInterface(_In_ const CONFIGURATION *Configuration, _In_ const INetCfgComponent *Interface);
HRESULT ReadComponents(_Inout_ CONFIGURATION *Configuration);
VOID FreeComponents(_Inout_ CONFIGURATION *Configuration);

/* component.c */
HRESULT CopyText(_In_opt_ PCWSTR Text, _Out_ LPWSTR *Copy);
VOID InitializeComponent(_Out_ COMPONENT *Component, _In_ CONFIGURATION *Configuration, _In_ const GUID *ClassGuid);
HRESULT CheckComponent(_In_ const COMPONENT *Component);
VOID ReleaseNotifyObject(_Inout_ COMPONENT *Component);

/* componentbindings.c */
extern INetCfgComponentBindingsVtbl BindingsFunctions;
BOOL FindSharedName(_In_opt_ PCWSTR Names, _In_opt_ PCWSTR Range, _Out_opt_ PCWSTR *Shared, _Out_opt_ SIZE_T *SharedLength);

/* bindingpath.c */
BOOL FindBinding(_In_ const COMPONENT *Upper, _In_ const COMPONENT *Lower, _Out_opt_ PCWSTR *Name, _Out_opt_ SIZE_T *Length);
HRESULT CreatePathEnumerator(_In_ COMPONENT *Component, _In_ DWORD Flags, _Out_ IEnumNetCfgBindingPath **Enumerator);

/* bindinginterface.c */
HRESULT CreateInterfaceEnumerator(_In_ CONFIGURATION *Configuration, _In_ const BINDING_PATH *Path,
                                  _Out_ IEnumNetCfgBindingInterface **Enumerator);

/* componentenum.c */
HRESULT CreateComponentEnumerator(_In_ CONFIGURATION *Configuration, _In_opt_ const GUID *ClassGuid,
                                  _Out_ IEnumNetCfgComponent **Enumerator);
