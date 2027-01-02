/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Repository objects, store and decoupled provider transport
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <wbemcli.h>
#include <wbemprov.h>
#include <stdio.h>

typedef struct _WMI_QUERY WMI_QUERY;

typedef struct _WMI_BUFFER
{
    BYTE *Data;
    SIZE_T Size;
    SIZE_T Capacity;
    BOOL Failed;
} WMI_BUFFER;

typedef struct _WMI_READER
{
    const BYTE *Data;
    SIZE_T Size;
    SIZE_T Offset;
    BOOL Failed;
} WMI_READER;

void WmiBufferFree(WMI_BUFFER *Buffer);
void WmiBufferPut(WMI_BUFFER *Buffer, const void *Data, SIZE_T Size);
void WmiBufferPutUlong(WMI_BUFFER *Buffer, ULONG Value);
void WmiBufferPutString(WMI_BUFFER *Buffer, const WCHAR *Text);
BOOL WmiReaderGet(WMI_READER *Reader, void *Data, SIZE_T Size);
ULONG WmiReaderGetUlong(WMI_READER *Reader);
WCHAR *WmiReaderGetString(WMI_READER *Reader);

/* Objects */
HRESULT WmiObjectCreateClass(IWbemClassObject **Object);
BOOL WmiObjectIsOurs(IWbemClassObject *Object);
void WmiObjectInheritQualifiers(IWbemClassObject *Object, const WCHAR *Name);
LONG WmiObjectGenus(IWbemClassObject *Object);
const WCHAR *WmiObjectClassName(IWbemClassObject *Object);
const WCHAR *WmiObjectSuperclass(IWbemClassObject *Object);
BOOL WmiObjectDerivesFrom(IWbemClassObject *Object, const WCHAR *Class);
void WmiObjectSetLocation(IWbemClassObject *Object, const WCHAR *Server, const WCHAR *Namespace);
HRESULT WmiObjectRelativePath(IWbemClassObject *Object, WCHAR **Path);
HRESULT WmiObjectGetClassQualifier(IWbemClassObject *Object, const WCHAR *Name, VARIANT *Value);
HRESULT WmiObjectSerialize(IWbemClassObject *Object, WMI_BUFFER *Buffer);
HRESULT WmiObjectDeserialize(WMI_READER *Reader, IWbemClassObject **Object);
BOOL WmiObjectMatches(IWbemClassObject *Object, const WMI_QUERY *Query);
HRESULT WmiInstanceFromClass(IWbemClassObject *Class, IWbemClassObject **Instance);

HRESULT WmiObjectImport(IWbemClassObject *Source, IWbemClassObject **Result);
HRESULT WmiObjectGetMarshal(IWbemClassObject *Object, void **Result);
HRESULT WmiObjectProxyCreate(void **Object, REFIID Iid);
BSTR WmiBuiltinMethodName(IWbemClassObject *Object, ULONG Index);
static const CLSID CLSID_WmiObjectProxy = { 0x4590f812, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };

/* Paths */
typedef struct _WMI_PATH
{
    WCHAR *Namespace;
    WCHAR *Class;
    ULONG KeyCount;
    WCHAR **KeyNames;
    VARIANT *KeyValues;
    BOOL Singleton;
} WMI_PATH;

HRESULT WmiParsePath(const WCHAR *Text, WMI_PATH *Path);
void WmiFreePath(WMI_PATH *Path);
BOOL WmiPathMatchesInstance(const WMI_PATH *Path, IWbemClassObject *Instance);

/* Queries: SELECT * | properties FROM class [WHERE condition] */
HRESULT WmiParseQuery(const WCHAR *Text, WMI_QUERY **Query);
/* The same with WITHIN seconds before the condition */
HRESULT WmiParseEventQuery(const WCHAR *Text, WMI_QUERY **Query);
BOOL WmiQueryInterval(const WMI_QUERY *Query, double *Seconds);
const WCHAR *WmiQueryTarget(const WMI_QUERY *Query);
const WCHAR *WmiQueryClass(const WMI_QUERY *Query);
void WmiFreeQuery(WMI_QUERY *Query);

/* Store */
BOOL WmiRepoIsBuiltinNamespace(const WCHAR *Namespace);
BOOL WmiRepoNamespaceExists(const WCHAR *Namespace);
HRESULT WmiRepoCreateNamespace(const WCHAR *Parent, const WCHAR *Name);
HRESULT WmiRepoDeleteNamespace(const WCHAR *Parent, const WCHAR *Name);
HRESULT WmiRepoEnumNamespaces(const WCHAR *Parent, ULONG *Count, WCHAR ***Names);
HRESULT WmiRepoGetClass(const WCHAR *Namespace, const WCHAR *Class, IWbemClassObject **Object);
HRESULT WmiRepoPutClass(const WCHAR *Namespace, IWbemClassObject *Class, LONG Flags);
HRESULT WmiRepoDeleteClass(const WCHAR *Namespace, const WCHAR *Class);
HRESULT WmiRepoEnumClasses(const WCHAR *Namespace, const WCHAR *Superclass, BOOL Deep, ULONG *Count,
                           IWbemClassObject ***Classes);
HRESULT WmiRepoPutInstance(const WCHAR *Namespace, IWbemClassObject *Instance, LONG Flags, WCHAR **RelativePath);
HRESULT WmiRepoGetInstance(const WCHAR *Namespace, const WMI_PATH *Path, IWbemClassObject **Instance);
HRESULT WmiRepoDeleteInstance(const WCHAR *Namespace, const WMI_PATH *Path);
HRESULT WmiRepoEnumInstances(const WCHAR *Namespace, const WCHAR *Class, BOOL Deep, ULONG *Count,
                             IWbemClassObject ***Instances);
HRESULT WmiRepoSystemClass(const WCHAR *Namespace, const WCHAR *Class, IWbemClassObject **Object);
void WmiPlaceObject(IWbemClassObject *Object, const WCHAR *Namespace);
HRESULT WmiAppendObject(ULONG *Count, IWbemClassObject ***Objects, IWbemClassObject *Object);
HRESULT WmiDeliver(IWbemObjectSink *Sink, HRESULT Status, ULONG Count, IWbemClassObject **Objects);
void WmiFreeObjects(ULONG Count, IWbemClassObject **Objects);
WCHAR *WmiFullNamespace(const WCHAR *Namespace);

/* Services */
typedef struct _WMI_SECURITY
{
    IClientSecurity IClientSecurity_iface;
    IUnknown *Outer;
} WMI_SECURITY;

void WmiSecurityInitialize(WMI_SECURITY *Security, IUnknown *Outer);

HRESULT WmiRepoServicesCreate(const WCHAR *Namespace, IWbemServices **Services);
HRESULT WmiEnumCreate(ULONG Count, IWbemClassObject **Objects, IEnumWbemClassObject **Enum);
HRESULT WmiCallResultCreate(HRESULT Status, IWbemClassObject *Object, const WCHAR *Path, IWbemCallResult **Result);
HRESULT WmiBuiltinNamespaceEnum(const WCHAR *Namespace, const WCHAR *Operation, const WCHAR *Text, LONG Flags,
                                IEnumWbemClassObject **Enum, BOOL *Handled);
HRESULT WmiBuiltinNamespaceHook(const WCHAR *Namespace, const WCHAR *Operation, const WCHAR *Path,
                                IWbemClassObject *Object, LONG Flags, IWbemClassObject **Result, BOOL *Handled);

/* Instance events */
typedef struct _WMI_WATCH WMI_WATCH;
typedef HRESULT (*WMI_WATCH_ENUMERATE)(ULONG_PTR Context, const WCHAR *Class, IEnumWbemClassObject **Enum);

HRESULT WmiCheckInstanceEventQuery(const WCHAR *Text);
HRESULT WmiCheckEventQuery(IWbemServices *Services, const WCHAR *Language, const WCHAR *Text);
HRESULT WmiWatchCreate(const WCHAR *Namespace, const WCHAR *Text, WMI_WATCH_ENUMERATE Enumerate, ULONG_PTR Context,
                       IWbemObjectSink *Sink, WMI_WATCH **Watch);
BOOL WmiWatchReportsTo(const WMI_WATCH *Watch, const IWbemObjectSink *Sink);
void WmiWatchClose(WMI_WATCH *Watch);
HRESULT WmiEventEnumCreate(const WCHAR *Namespace, const WCHAR *Text, WMI_WATCH_ENUMERATE Enumerate,
                           ULONG_PTR Context, IEnumWbemClassObject **Enum);

/* Decoupled providers */
HRESULT WmiDecoupledRegistrarCreate(void **Object, REFIID Iid);
HRESULT WmiDecoupledEventProviderCreate(void **Object, REFIID Iid);
HRESULT WmiProviderEnumerate(const WCHAR *Namespace, IWbemClassObject *Class, ULONG *Count,
                             IWbemClassObject ***Instances);
HRESULT WmiProviderGetObject(const WCHAR *Namespace, IWbemClassObject *Class, const WCHAR *Path,
                             IWbemClassObject **Instance);
HRESULT WmiProviderExecMethod(const WCHAR *Namespace, IWbemClassObject *Class, const WCHAR *Path,
                              const WCHAR *Method, IWbemClassObject *InParams, IWbemClassObject **OutParams);
BOOL WmiClassIsDynamic(IWbemClassObject *Class);
