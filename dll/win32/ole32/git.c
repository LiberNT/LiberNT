/*
 * Implementation of the StdGlobalInterfaceTable object
 *
 * The GlobalInterfaceTable (GIT) object is used to marshal interfaces between
 * threading apartments (contexts). When you want to pass an interface but not
 * as a parameter, it wouldn't get marshalled automatically, so you can use this
 * object to insert the interface into a table, and you get back a cookie.
 * Then when it's retrieved, it'll be unmarshalled into the right apartment.
 *
 * Copyright 2003 Mike Hearn <mike@theoretic.com>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <assert.h>
#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "objbase.h"
#include "ole2.h"
#include "winerror.h"
#include "ctxtcall.h"
#include "roapi.h"

#include "compobj_private.h" 

#include "wine/list.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ole);

/****************************************************************************
 * StdGlobalInterfaceTable definition
 *
 * This class implements IGlobalInterfaceTable and is a process-wide singleton
 * used for marshalling interfaces between threading apartments using cookies.
 */

/* An apartment with registered interfaces, which stay in the table until it ends */
typedef struct StdGITApartment
{
  UINT64 identifier;
  BOOL multi_threaded;
  IContextCallback *context;
  APARTMENT_SHUTDOWN_REGISTRATION_COOKIE registration;
  struct list entries;

  struct list entry;
} StdGITApartment;

/* Each entry in the linked list of GIT entries */
typedef struct StdGITEntry
{
  DWORD cookie;
  IID iid;         /* IID of the interface */
  IUnknown *object;
  BOOL free_threaded;
  IStream *stream; /* Holds the marshalled interface once another apartment asked for it */
  StdGITApartment *apartment;

  struct list entry;
} StdGITEntry;

/* Class data */
typedef struct StdGlobalInterfaceTableImpl
{
  IGlobalInterfaceTable IGlobalInterfaceTable_iface;

  struct list apartments;
  ULONG nextCookie;
  
} StdGlobalInterfaceTableImpl;

/* A call into the apartment an interface was registered in */
typedef struct StdGITCall
{
  StdGlobalInterfaceTableImpl *git;
  DWORD cookie;
  IContextCallback *context;
  IStream *stream;
} StdGITCall;

static IGlobalInterfaceTable *std_git;

static CRITICAL_SECTION git_section;
static CRITICAL_SECTION_DEBUG critsect_debug =
{
    0, 0, &git_section,
    { &critsect_debug.ProcessLocksList, &critsect_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": global interface table") }
};
static CRITICAL_SECTION git_section = { &critsect_debug, -1, 0, 0, 0, 0 };


static inline StdGlobalInterfaceTableImpl *impl_from_IGlobalInterfaceTable(IGlobalInterfaceTable *iface)
{
  return CONTAINING_RECORD(iface, StdGlobalInterfaceTableImpl, IGlobalInterfaceTable_iface);
}

/***
 * A helper function to traverse the list and find the entry that matches the cookie.
 * Returns NULL if not found. Must be called inside git_section critical section.
 */
static StdGITEntry* StdGlobalInterfaceTable_FindEntry(StdGlobalInterfaceTableImpl* This,
                DWORD cookie)
{
  StdGITApartment* apartment;
  StdGITEntry* e;

  TRACE("%p, %#lx.\n", This, cookie);

  LIST_FOR_EACH_ENTRY(apartment, &This->apartments, StdGITApartment, entry) {
    LIST_FOR_EACH_ENTRY(e, &apartment->entries, StdGITEntry, entry) {
      assert(e->apartment == apartment);
      if (e->cookie == cookie)
        return e;
    }
  }

  TRACE("Entry not found\n");
  return NULL;
}

static StdGITApartment *git_find_apartment(StdGlobalInterfaceTableImpl *git, UINT64 identifier)
{
  StdGITApartment *apartment;

  LIST_FOR_EACH_ENTRY(apartment, &git->apartments, StdGITApartment, entry)
    if (apartment->identifier == identifier)
      return apartment;
  return NULL;
}

static HRESULT git_release_stream(IStream *stream)
{
  HRESULT hr = CoReleaseMarshalData(stream);

  if (hr != S_OK)
    WARN("Failed to release marshal data, hr = %#lx\n", hr);
  IStream_Release(stream);
  return hr;
}

/* Frees an entry that left the table */
static HRESULT git_free_entry(StdGITEntry *entry)
{
  HRESULT hr = S_OK;

  assert(entry->object);
  if (entry->stream)
    hr = git_release_stream(entry->stream);
  IUnknown_Release(entry->object);
  free(entry);
  return hr;
}

/* Frees an apartment that left the table, with its entries */
static void git_free_apartment(StdGITApartment *apartment)
{
  StdGITEntry *entry, *next;

  LIST_FOR_EACH_ENTRY_SAFE(entry, next, &apartment->entries, StdGITEntry, entry)
  {
    list_remove(&entry->entry);
    git_free_entry(entry);
  }
  IContextCallback_Release(apartment->context);
  free(apartment);
}

static HRESULT WINAPI git_shutdown_QueryInterface(IApartmentShutdown *iface, REFIID riid, void **obj)
{
  if (IsEqualIID(riid, &IID_IUnknown) ||
      IsEqualIID(riid, &IID_IAgileObject) ||
      IsEqualIID(riid, &IID_IApartmentShutdown))
  {
    *obj = iface;
    return S_OK;
  }
  *obj = NULL;
  return E_NOINTERFACE;
}

static ULONG WINAPI git_shutdown_AddRef(IApartmentShutdown *iface)
{
  return 2;
}

static ULONG WINAPI git_shutdown_Release(IApartmentShutdown *iface)
{
  return 1;
}

static void WINAPI git_shutdown_OnUninitialize(IApartmentShutdown *iface, UINT64 identifier)
{
  StdGITApartment *apartment;

  EnterCriticalSection(&git_section);
  assert(std_git);
  apartment = git_find_apartment(impl_from_IGlobalInterfaceTable(std_git), identifier);
  if (apartment)
    list_remove(&apartment->entry);
  LeaveCriticalSection(&git_section);

  if (apartment)
    git_free_apartment(apartment);
}

static const IApartmentShutdownVtbl git_shutdown_vtbl =
{
  git_shutdown_QueryInterface,
  git_shutdown_AddRef,
  git_shutdown_Release,
  git_shutdown_OnUninitialize
};

static IApartmentShutdown git_shutdown = { &git_shutdown_vtbl };

static HRESULT WINAPI git_empty_callback(ComCallData *data)
{
  return S_OK;
}

static HRESULT git_call_context(IContextCallback *context, PFNCONTEXTCALL callback, StdGITCall *call)
{
  ComCallData data = { 0 };

  data.pUserDefined = call;
  return IContextCallback_ContextCallback(context, callback, &data, &IID_IContextCallback, 5, NULL);
}

/* Makes sure that the current apartment is in the table */
static HRESULT git_add_apartment(StdGlobalInterfaceTableImpl *git, UINT64 identifier)
{
  StdGITApartment *apartment;
  APTTYPEQUALIFIER qualifier;
  APTTYPE type;
  UINT64 registered;
  BOOL known;
  HRESULT hr;

  EnterCriticalSection(&git_section);
  known = git_find_apartment(git, identifier) != NULL;
  LeaveCriticalSection(&git_section);
  if (known)
    return S_OK;

  hr = CoGetApartmentType(&type, &qualifier);
  if (FAILED(hr))
    return hr;

  apartment = calloc(1, sizeof(*apartment));
  if (!apartment)
    return E_OUTOFMEMORY;
  list_init(&apartment->entries);
  apartment->identifier = identifier;
  apartment->multi_threaded = type == APTTYPE_MTA;

  hr = CoGetObjectContext(&IID_IContextCallback, (void **)&apartment->context);
  if (FAILED(hr))
  {
    free(apartment);
    return hr;
  }

  /* a callback inside the apartment makes it reachable for the calls of other apartments */
  hr = git_call_context(apartment->context, git_empty_callback, NULL);
  if (SUCCEEDED(hr))
    hr = RoRegisterForApartmentShutdown(&git_shutdown, &registered, &apartment->registration);
  if (FAILED(hr))
  {
    IContextCallback_Release(apartment->context);
    free(apartment);
    return hr;
  }
  assert(registered == identifier);

  EnterCriticalSection(&git_section);
  known = git_find_apartment(git, identifier) != NULL;
  if (!known)
    list_add_tail(&git->apartments, &apartment->entry);
  LeaveCriticalSection(&git_section);

  if (known)
  {
    RoUnregisterForApartmentShutdown(apartment->registration);
    git_free_apartment(apartment);
  }
  return S_OK;
}

static BOOL git_has_interface(IUnknown *object, REFIID riid)
{
  IUnknown *unk;

  if (FAILED(IUnknown_QueryInterface(object, riid, (void **)&unk)))
    return FALSE;
  IUnknown_Release(unk);
  return TRUE;
}

static BOOL git_is_free_threaded(IUnknown *object, REFIID riid)
{
  IMarshal *marshal;
  CLSID clsid;
  HRESULT hr;

  if (git_has_interface(object, &IID_IAgileObject))
    return TRUE;
  if (FAILED(IUnknown_QueryInterface(object, &IID_IMarshal, (void **)&marshal)))
    return FALSE;
  hr = IMarshal_GetUnmarshalClass(marshal, riid, object, MSHCTX_INPROC, NULL, MSHLFLAGS_TABLESTRONG, &clsid);
  IMarshal_Release(marshal);
  return SUCCEEDED(hr) && IsEqualCLSID(&clsid, &CLSID_InProcFreeMarshaler);
}

static HRESULT git_marshal_object(IUnknown *object, REFIID riid, IStream **ret)
{
  static const LARGE_INTEGER zero;
  IStream *stream;
  HRESULT hr;

  hr = CreateStreamOnHGlobal(0, TRUE, &stream);
  if (FAILED(hr))
    return hr;
  hr = CoMarshalInterface(stream, riid, object, MSHCTX_INPROC, NULL, MSHLFLAGS_TABLESTRONG);
  if (FAILED(hr))
  {
    IStream_Release(stream);
    return hr;
  }
  IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
  *ret = stream;
  return S_OK;
}

/* Runs in the apartment of the entry and returns a stream to unmarshal the interface from */
static HRESULT WINAPI git_marshal_callback(ComCallData *data)
{
  StdGITCall *call = data->pUserDefined;
  IStream *stream = NULL;
  StdGITEntry *entry;
  IUnknown *object;
  HRESULT hr;
  IID iid;

  EnterCriticalSection(&git_section);
  entry = StdGlobalInterfaceTable_FindEntry(call->git, call->cookie);
  if (!entry)
  {
    LeaveCriticalSection(&git_section);
    return E_INVALIDARG;
  }
  object = entry->object;
  IUnknown_AddRef(object);
  iid = entry->iid;
  LeaveCriticalSection(&git_section);

  hr = git_marshal_object(object, &iid, &stream);
  IUnknown_Release(object);
  if (FAILED(hr))
    return hr;

  EnterCriticalSection(&git_section);
  entry = StdGlobalInterfaceTable_FindEntry(call->git, call->cookie);
  if (entry)
  {
    if (!entry->stream)
    {
      entry->stream = stream;
      stream = NULL;
    }
    hr = IStream_Clone(entry->stream, &call->stream);
  }
  else
    hr = E_INVALIDARG;
  LeaveCriticalSection(&git_section);

  if (stream)
    git_release_stream(stream);
  return hr;
}

/* Runs in the apartment of the entry */
static HRESULT WINAPI git_revoke_callback(ComCallData *data)
{
  StdGITCall *call = data->pUserDefined;

  return IGlobalInterfaceTable_RevokeInterfaceFromGlobal(&call->git->IGlobalInterfaceTable_iface, call->cookie);
}

static void CALLBACK git_revoke_work(PTP_CALLBACK_INSTANCE instance, void *context)
{
  StdGITCall *call = context;
  HRESULT init;

  init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
  git_call_context(call->context, git_revoke_callback, call);
  IContextCallback_Release(call->context);
  free(call);
  if (SUCCEEDED(init))
    CoUninitialize();
}

/***
 * Here's the boring boilerplate stuff for IUnknown
 */

static HRESULT WINAPI
StdGlobalInterfaceTable_QueryInterface(IGlobalInterfaceTable* iface,
               REFIID riid, void** ppvObject)
{
  /* Make sure silly coders can't crash us */
  if (ppvObject == 0) return E_INVALIDARG;

  *ppvObject = 0; /* assume we don't have the interface */

  /* Do we implement that interface? */
  if (IsEqualIID(&IID_IUnknown, riid) ||
      IsEqualIID(&IID_IGlobalInterfaceTable, riid))
  {
    *ppvObject = iface;
  }
  else
  {
    FIXME("(%s), not supported.\n", debugstr_guid(riid));
    return E_NOINTERFACE;
  }

  /* Now inc the refcount */
  IGlobalInterfaceTable_AddRef(iface);
  return S_OK;
}

static ULONG WINAPI
StdGlobalInterfaceTable_AddRef(IGlobalInterfaceTable* iface)
{
  return 1;
}

static ULONG WINAPI
StdGlobalInterfaceTable_Release(IGlobalInterfaceTable* iface)
{
  return 1;
}

/***
 * Now implement the actual IGlobalInterfaceTable interface
 */

static HRESULT WINAPI
StdGlobalInterfaceTable_RegisterInterfaceInGlobal(
               IGlobalInterfaceTable* iface, IUnknown* pUnk,
               REFIID riid, DWORD* pdwCookie)
{
  StdGlobalInterfaceTableImpl* const This = impl_from_IGlobalInterfaceTable(iface);
  StdGITApartment* apartment;
  StdGITEntry* entry;
  UINT64 identifier;
  HRESULT hres;

  TRACE("iface=%p, pUnk=%p, riid=%s, pdwCookie=0x%p\n", iface, pUnk, debugstr_guid(riid), pdwCookie);

  if (pUnk == NULL) return E_INVALIDARG;

  hres = RoGetApartmentIdentifier(&identifier);
  if (FAILED(hres)) return hres;

  if (git_has_interface(pUnk, &IID_INoMarshal)) return CO_E_NOT_SUPPORTED;

  hres = git_add_apartment(This, identifier);
  if (FAILED(hres)) return hres;

  entry = calloc(1, sizeof(*entry));
  if (!entry) return E_OUTOFMEMORY;

  entry->iid = *riid;
  entry->free_threaded = git_is_free_threaded(pUnk, riid);
  entry->object = pUnk;
  IUnknown_AddRef(pUnk);

  EnterCriticalSection(&git_section);

  apartment = git_find_apartment(This, identifier);
  if (!apartment)
  {
    LeaveCriticalSection(&git_section);
    git_free_entry(entry);
    return CO_E_NOTINITIALIZED;
  }
  entry->apartment = apartment;
  entry->cookie = This->nextCookie;
  This->nextCookie++; /* inc the cookie count */

  /* insert the new entry at the end of the list */
  list_add_tail(&apartment->entries, &entry->entry);

  /* and return the cookie */
  *pdwCookie = entry->cookie;

  LeaveCriticalSection(&git_section);

  TRACE("Cookie is %#lx\n", *pdwCookie);
  return S_OK;
}

static HRESULT WINAPI
StdGlobalInterfaceTable_RevokeInterfaceFromGlobal(
               IGlobalInterfaceTable* iface, DWORD dwCookie)
{
  StdGlobalInterfaceTableImpl* This = impl_from_IGlobalInterfaceTable(iface);
  BOOL multi_threaded;
  StdGITEntry* entry;
  UINT64 identifier;
  StdGITCall *call;
  HRESULT hr;

  TRACE("%p, %#lx.\n", iface, dwCookie);

  hr = RoGetApartmentIdentifier(&identifier);
  if (FAILED(hr)) return hr;

  EnterCriticalSection(&git_section);

  entry = StdGlobalInterfaceTable_FindEntry(This, dwCookie);
  if (entry == NULL) {
    TRACE("Entry not found\n");
    LeaveCriticalSection(&git_section);
    return E_INVALIDARG; /* not found */
  }

  if (entry->apartment->identifier == identifier)
  {
    list_remove(&entry->entry);
    LeaveCriticalSection(&git_section);
    return git_free_entry(entry);
  }

  call = calloc(1, sizeof(*call));
  if (!call)
  {
    LeaveCriticalSection(&git_section);
    return E_OUTOFMEMORY;
  }
  call->git = This;
  call->cookie = dwCookie;
  call->context = entry->apartment->context;
  IContextCallback_AddRef(call->context);
  multi_threaded = entry->apartment->multi_threaded;

  LeaveCriticalSection(&git_section);

  /* the thread of the owner may be waiting for this one */
  if (!multi_threaded && TrySubmitThreadpoolCallback(git_revoke_work, call, NULL))
    return S_OK;

  hr = git_call_context(call->context, git_revoke_callback, call);
  IContextCallback_Release(call->context);
  free(call);
  return hr;
}

static HRESULT WINAPI
StdGlobalInterfaceTable_GetInterfaceFromGlobal(
               IGlobalInterfaceTable* iface, DWORD dwCookie,
               REFIID riid, void **ppv)
{
  StdGlobalInterfaceTableImpl* This = impl_from_IGlobalInterfaceTable(iface);
  StdGITCall call = { 0 };
  IUnknown *object;
  StdGITEntry* entry;
  UINT64 identifier;
  HRESULT hres = S_OK;

  TRACE("%#lx, %s, %p.\n", dwCookie, debugstr_guid(riid), ppv);

  *ppv = NULL;

  hres = RoGetApartmentIdentifier(&identifier);
  if (FAILED(hres)) return hres;

  EnterCriticalSection(&git_section);

  entry = StdGlobalInterfaceTable_FindEntry(This, dwCookie);
  if (entry == NULL) {
    WARN("Entry for cookie %#lx not found\n", dwCookie);
    LeaveCriticalSection(&git_section);
    return E_INVALIDARG;
  }

  TRACE("entry=%p\n", entry);

  if (entry->free_threaded || entry->apartment->identifier == identifier)
  {
    object = entry->object;
    IUnknown_AddRef(object);
    LeaveCriticalSection(&git_section);

    hres = IUnknown_QueryInterface(object, riid, ppv);
    IUnknown_Release(object);
    return hres;
  }

  if (entry->stream)
    hres = IStream_Clone(entry->stream, &call.stream);
  else
  {
    call.git = This;
    call.cookie = dwCookie;
    call.context = entry->apartment->context;
    IContextCallback_AddRef(call.context);
  }

  LeaveCriticalSection(&git_section);

  if (call.context)
  {
    hres = git_call_context(call.context, git_marshal_callback, &call);
    IContextCallback_Release(call.context);
    if (FAILED(hres))
    {
      WARN("Failed to marshal the interface, hr = %#lx.\n", hres);
      return E_UNEXPECTED;
    }
  }
  if (hres != S_OK) {
    WARN("Failed to clone stream with error %#lx.\n", hres);
    return hres;
  }
  assert(call.stream);

  /* unmarshal the interface */
  hres = CoUnmarshalInterface(call.stream, riid, ppv);
  IStream_Release(call.stream);

  if (hres != S_OK) {
    WARN("Failed to unmarshal stream\n");
    return hres;
  }

  TRACE("ppv=%p\n", *ppv);
  return S_OK;
}

static const IGlobalInterfaceTableVtbl StdGlobalInterfaceTableImpl_Vtbl =
{
    StdGlobalInterfaceTable_QueryInterface,
    StdGlobalInterfaceTable_AddRef,
    StdGlobalInterfaceTable_Release,
    StdGlobalInterfaceTable_RegisterInterfaceInGlobal,
    StdGlobalInterfaceTable_RevokeInterfaceFromGlobal,
    StdGlobalInterfaceTable_GetInterfaceFromGlobal
};

HRESULT WINAPI GlobalInterfaceTable_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **obj)
{
    StdGlobalInterfaceTableImpl *git;

    if (!std_git)
    {
        git = malloc(sizeof(*git));
        if (!git) return E_OUTOFMEMORY;

        git->IGlobalInterfaceTable_iface.lpVtbl = &StdGlobalInterfaceTableImpl_Vtbl;
        list_init(&git->apartments);
        git->nextCookie = 0xf100; /* that's where windows starts, so that's where we start */

        if (InterlockedCompareExchangePointer((void **)&std_git, &git->IGlobalInterfaceTable_iface, NULL))
        {
            free(git);
        }
        else
            TRACE("Created the GIT %p\n", git);
    }

    return IGlobalInterfaceTable_QueryInterface(std_git, riid, obj);
}

void release_std_git(void)
{
    StdGlobalInterfaceTableImpl *git;
    StdGITApartment *apartment, *next;

    if (!std_git) return;

    git = impl_from_IGlobalInterfaceTable(std_git);
    LIST_FOR_EACH_ENTRY_SAFE(apartment, next, &git->apartments, StdGITApartment, entry)
    {
        list_remove(&apartment->entry);
        git_free_apartment(apartment);
    }

    free(git);
}
