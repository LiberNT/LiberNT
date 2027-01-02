/*
 * RPC server API
 *
 * Copyright 2001 Ove Kåven, TransGaming Technologies
 * Copyright 2004 Filip Navara
 * Copyright 2006-2008 Robert Shearman (for CodeWeavers)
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

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "windef.h"
#include "winbase.h"
#include "winerror.h"

#include "rpc.h"
#include "rpcndr.h"
#include "excpt.h"

#include "wine/debug.h"
#include "wine/exception.h"

#include "rpc_server.h"
#include "rpc_assoc.h"
#include "rpc_message.h"
#include "rpc_defs.h"
#include "ncastatus.h"
#include "ndr_stubless.h"
#include "secext.h"

WINE_DEFAULT_DEBUG_CHANNEL(rpc);

typedef struct _RpcPacket
{
  struct _RpcConnection* conn;
  RpcPktHdr* hdr;
  RPC_MESSAGE* msg;
  unsigned char *auth_data;
  ULONG auth_length;
} RpcPacket;

typedef struct _RpcObjTypeMap
{
  /* FIXME: a hash table would be better. */
  struct _RpcObjTypeMap *next;
  UUID Object;
  UUID Type;
} RpcObjTypeMap;

#ifdef __LIBERNT__
typedef struct _RpcKnownInterface
{
  struct list entry;
  RPC_SYNTAX_IDENTIFIER InterfaceId;
} RpcKnownInterface;
#endif

static RpcObjTypeMap *RpcObjTypeMaps;

/* list of type RpcServerProtseq */
static struct list protseqs = LIST_INIT(protseqs);
static struct list server_interfaces = LIST_INIT(server_interfaces);
#ifdef __LIBERNT__
static struct list known_interfaces = LIST_INIT(known_interfaces);
#endif
static struct list server_registered_auth_info = LIST_INIT(server_registered_auth_info);

static CRITICAL_SECTION server_cs;
static CRITICAL_SECTION_DEBUG server_cs_debug =
{
    0, 0, &server_cs,
    { &server_cs_debug.ProcessLocksList, &server_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": server_cs") }
};
static CRITICAL_SECTION server_cs = { &server_cs_debug, -1, 0, 0, 0, 0 };

static CRITICAL_SECTION listen_cs;
static CRITICAL_SECTION_DEBUG listen_cs_debug =
{
    0, 0, &listen_cs,
    { &listen_cs_debug.ProcessLocksList, &listen_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": listen_cs") }
};
static CRITICAL_SECTION listen_cs = { &listen_cs_debug, -1, 0, 0, 0, 0 };

static CRITICAL_SECTION server_auth_info_cs;
static CRITICAL_SECTION_DEBUG server_auth_info_cs_debug =
{
    0, 0, &server_auth_info_cs,
    { &server_auth_info_cs_debug.ProcessLocksList, &server_auth_info_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": server_auth_info_cs") }
};
static CRITICAL_SECTION server_auth_info_cs = { &server_auth_info_cs_debug, -1, 0, 0, 0, 0 };

/* whether the server is currently listening */
static BOOL std_listen;
/* total listeners including auto listeners */
static LONG listen_count;
/* event set once all manual listening is finished */
static HANDLE listen_done_event;

static UUID uuid_nil;

static inline RpcObjTypeMap *LookupObjTypeMap(UUID *ObjUuid)
{
  RpcObjTypeMap *rslt = RpcObjTypeMaps;
  RPC_STATUS dummy;

  while (rslt) {
    if (! UuidCompare(ObjUuid, &rslt->Object, &dummy)) break;
    rslt = rslt->next;
  }

  return rslt;
}

static inline UUID *LookupObjType(UUID *ObjUuid)
{
  RpcObjTypeMap *map = LookupObjTypeMap(ObjUuid);
  if (map)
    return &map->Type;
  else
    return &uuid_nil;
}

static RpcServerInterface* RPCRT4_find_interface(UUID* object,
                                                 const RPC_SYNTAX_IDENTIFIER *if_id,
                                                 const RPC_SYNTAX_IDENTIFIER *transfer_syntax,
                                                 BOOL check_object)
{
  UUID* MgrType = NULL;
  RpcServerInterface* cif;
  RPC_STATUS status;

  if (check_object)
    MgrType = LookupObjType(object);
  EnterCriticalSection(&server_cs);
  LIST_FOR_EACH_ENTRY(cif, &server_interfaces, RpcServerInterface, entry) {
    if (!memcmp(if_id, &cif->If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER)) &&
        (!transfer_syntax || !memcmp(transfer_syntax, &cif->If->TransferSyntax, sizeof(RPC_SYNTAX_IDENTIFIER))) &&
        (check_object == FALSE || UuidEqual(MgrType, &cif->MgrTypeUuid, &status)) &&
        std_listen) {
      InterlockedIncrement(&cif->CurrentCalls);
      break;
    }
  }
  LeaveCriticalSection(&server_cs);
  if (&cif->entry == &server_interfaces) cif = NULL;
  TRACE("returning %p for object %s, if_id { %d.%d %s }\n", cif,
    debugstr_guid(object), if_id->SyntaxVersion.MajorVersion,
    if_id->SyntaxVersion.MinorVersion, debugstr_guid(&if_id->SyntaxGUID));
  return cif;
}

#ifdef __LIBERNT__
static BOOL is_compatible_syntax(const RPC_SYNTAX_IDENTIFIER *server, const RPC_SYNTAX_IDENTIFIER *client)
{
  return IsEqualGUID(&server->SyntaxGUID, &client->SyntaxGUID) &&
         server->SyntaxVersion.MajorVersion == client->SyntaxVersion.MajorVersion &&
         server->SyntaxVersion.MinorVersion >= client->SyntaxVersion.MinorVersion;
}

static BOOL RPCRT4_remember_interface_id(const RPC_SYNTAX_IDENTIFIER *if_id)
{
  RpcKnownInterface *known;

  LIST_FOR_EACH_ENTRY(known, &known_interfaces, RpcKnownInterface, entry)
    if (!memcmp(&known->InterfaceId, if_id, sizeof(*if_id)))
      return TRUE;

  known = malloc(sizeof(*known));
  if (!known)
    return FALSE;
  known->InterfaceId = *if_id;
  list_add_tail(&known_interfaces, &known->entry);
  return TRUE;
}

static RpcServerInterface* RPCRT4_find_bind_interface(const RPC_SYNTAX_IDENTIFIER *if_id,
                                                      const RPC_SYNTAX_IDENTIFIER *transfer_syntax,
                                                      RPC_SYNTAX_IDENTIFIER *server_if_id)
{
  RpcServerInterface *cif, *found = NULL;
  RpcKnownInterface *known;

  EnterCriticalSection(&server_cs);
  if (std_listen) {
    LIST_FOR_EACH_ENTRY(known, &known_interfaces, RpcKnownInterface, entry) {
      if (!is_compatible_syntax(&known->InterfaceId, if_id)) continue;
      LIST_FOR_EACH_ENTRY(cif, &server_interfaces, RpcServerInterface, entry) {
        if (!memcmp(&cif->If->InterfaceId, &known->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER)) &&
            (!transfer_syntax || is_compatible_syntax(&cif->If->TransferSyntax, transfer_syntax))) {
          InterlockedIncrement(&cif->CurrentCalls);
          if (server_if_id) *server_if_id = known->InterfaceId;
          found = cif;
          break;
        }
      }
      if (found) break;
    }
  }
  LeaveCriticalSection(&server_cs);
  TRACE("returning %p for if_id { %d.%d %s }\n", found, if_id->SyntaxVersion.MajorVersion,
        if_id->SyntaxVersion.MinorVersion, debugstr_guid(&if_id->SyntaxGUID));
  return found;
}

static void RPCRT4_release_server_interface(RpcServerInterface *sif)
{
  HANDLE event = NULL;
  BOOL last;

  EnterCriticalSection(&server_cs);
  last = !InterlockedDecrement(&sif->CurrentCalls) && sif->Delete;
  if (last)
    event = sif->CallsCompletedEvent;
  LeaveCriticalSection(&server_cs);

  if (!last)
    return;
  if (event)
    SetEvent(event);
  free(sif);
}
#else
static void RPCRT4_release_server_interface(RpcServerInterface *sif)
{
  if (!InterlockedDecrement(&sif->CurrentCalls) &&
      sif->Delete) {
    /* sif must have been removed from server_interfaces before
     * CallsCompletedEvent is set */
    if (sif->CallsCompletedEvent)
      SetEvent(sif->CallsCompletedEvent);
    free(sif);
  }
}
#endif

static RpcPktHdr *handle_bind_error(RpcConnection *conn, RPC_STATUS error)
{
    unsigned int reject_reason;
    switch (error)
    {
    case RPC_S_SERVER_TOO_BUSY:
        reject_reason = REJECT_TEMPORARY_CONGESTION;
        break;
    case ERROR_OUTOFMEMORY:
    case RPC_S_OUT_OF_RESOURCES:
        reject_reason = REJECT_LOCAL_LIMIT_EXCEEDED;
        break;
    case RPC_S_PROTOCOL_ERROR:
        reject_reason = REJECT_PROTOCOL_VERSION_NOT_SUPPORTED;
        break;
    case RPC_S_UNKNOWN_AUTHN_SERVICE:
        reject_reason = REJECT_UNKNOWN_AUTHN_SERVICE;
        break;
    case ERROR_ACCESS_DENIED:
        reject_reason = REJECT_INVALID_CHECKSUM;
        break;
    default:
        FIXME("unexpected status value %ld\n", error);
        /* fall through */
    case RPC_S_INVALID_BOUND:
        reject_reason = REJECT_REASON_NOT_SPECIFIED;
        break;
    }
    return RPCRT4_BuildBindNackHeader(NDR_LOCAL_DATA_REPRESENTATION,
                                      RPC_VER_MAJOR, RPC_VER_MINOR,
                                      reject_reason);
}

#ifdef __LIBERNT__
#define MGMT_IS_SERVER_LISTENING_OPNUM 2

static const RPC_SYNTAX_IDENTIFIER mgmt_syntax =
    {{0xafa8bd80, 0x7d8a, 0x11c9, {0xbe, 0xf4, 0x08, 0x00, 0x2b, 0x10, 0x29, 0x89}}, {1, 0}};
static const RPC_SYNTAX_IDENTIFIER mgmt_transfer_syntax =
    {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}};

static BOOL is_mgmt_syntax(const RPC_SYNTAX_IDENTIFIER *syntax)
{
  return !memcmp(syntax, &mgmt_syntax, sizeof(*syntax));
}

static BOOL is_std_listening(void)
{
  BOOL listening;

  EnterCriticalSection(&listen_cs);
  listening = listen_done_event && std_listen;
  LeaveCriticalSection(&listen_cs);
  return listening;
}

static RPC_STATUS process_mgmt_request(RpcConnection *conn, RpcPktRequestHdr *hdr)
{
  RpcPktHdr *response;
  ULONG reply[2];
  RPC_STATUS status;

  if (hdr->opnum != MGMT_IS_SERVER_LISTENING_OPNUM)
  {
    WARN("unsupported management operation %u\n", hdr->opnum);
    response = RPCRT4_BuildFaultHeader(NDR_LOCAL_DATA_REPRESENTATION, NCA_S_OP_RNG_ERROR);
    if (!response)
      return RPC_S_OUT_OF_RESOURCES;
    status = RPCRT4_Send(conn, response, NULL, 0);
    free(response);
    return status;
  }

  reply[0] = is_std_listening();
  reply[1] = RPC_S_OK;
  response = RPCRT4_BuildResponseHeader(NDR_LOCAL_DATA_REPRESENTATION, sizeof(reply));
  if (!response)
    return RPC_S_OUT_OF_RESOURCES;
  status = RPCRT4_Send(conn, response, reply, sizeof(reply));
  free(response);
  return status;
}
#endif

static RPC_STATUS process_bind_packet_no_send(
    RpcConnection *conn, RpcPktBindHdr *hdr, RPC_MESSAGE *msg,
    unsigned char *auth_data, ULONG auth_length, RpcPktHdr **ack_response,
    unsigned char **auth_data_out, ULONG *auth_length_out)
{
  RPC_STATUS status;
  RpcContextElement *ctxt_elem;
  unsigned int i;
  RpcResult *results;

  /* validate data */
  for (i = 0, ctxt_elem = msg->Buffer;
       i < hdr->num_elements;
       i++, ctxt_elem = (RpcContextElement *)&ctxt_elem->transfer_syntaxes[ctxt_elem->num_syntaxes])
  {
      if (((char *)ctxt_elem - (char *)msg->Buffer) > msg->BufferLength ||
          ((char *)&ctxt_elem->transfer_syntaxes[ctxt_elem->num_syntaxes] - (char *)msg->Buffer) > msg->BufferLength)
      {
          ERR("inconsistent data in packet - packet length %d, num elements %d\n",
              msg->BufferLength, hdr->num_elements);
          return RPC_S_INVALID_BOUND;
      }
  }

  if (hdr->max_tsize < RPC_MIN_PACKET_SIZE ||
      !UuidIsNil(&conn->ActiveInterface.SyntaxGUID, &status) ||
      conn->server_binding)
  {
    TRACE("packet size less than min size, or active interface syntax guid non-null\n");

    return RPC_S_INVALID_BOUND;
  }

  results = malloc(hdr->num_elements * sizeof(*results));
  if (!results)
    return RPC_S_OUT_OF_RESOURCES;

  for (i = 0, ctxt_elem = (RpcContextElement *)msg->Buffer;
       i < hdr->num_elements;
       i++, ctxt_elem = (RpcContextElement *)&ctxt_elem->transfer_syntaxes[ctxt_elem->num_syntaxes])
  {
      RpcServerInterface* sif = NULL;
      unsigned int j;

#ifdef __LIBERNT__
      if (is_mgmt_syntax(&ctxt_elem->abstract_syntax))
      {
          for (j = 0; j < ctxt_elem->num_syntaxes; j++)
              if (!memcmp(&ctxt_elem->transfer_syntaxes[j], &mgmt_transfer_syntax, sizeof(mgmt_transfer_syntax)))
                  break;
          if (j < ctxt_elem->num_syntaxes)
          {
              results[i].result = RESULT_ACCEPT;
              results[i].reason = REASON_NONE;
              results[i].transfer_syntax = ctxt_elem->transfer_syntaxes[j];
              conn->ActiveInterface = ctxt_elem->abstract_syntax;
          }
          else
          {
              results[i].result = RESULT_PROVIDER_REJECTION;
              results[i].reason = REASON_TRANSFER_SYNTAXES_NOT_SUPPORTED;
              memset(&results[i].transfer_syntax, 0, sizeof(results[i].transfer_syntax));
          }
          continue;
      }
#endif
      for (j = 0; !sif && j < ctxt_elem->num_syntaxes; j++)
      {
#ifdef __LIBERNT__
          sif = RPCRT4_find_bind_interface(&ctxt_elem->abstract_syntax, &ctxt_elem->transfer_syntaxes[j],
                                           &conn->ActiveInterface);
#else
          sif = RPCRT4_find_interface(NULL, &ctxt_elem->abstract_syntax,
                                      &ctxt_elem->transfer_syntaxes[j], FALSE);
#endif
          if (sif)
              break;
      }
      if (sif)
      {
          RPCRT4_release_server_interface(sif);
          TRACE("accepting bind request on connection %p for %s\n", conn,
                debugstr_guid(&ctxt_elem->abstract_syntax.SyntaxGUID));
          results[i].result = RESULT_ACCEPT;
          results[i].reason = REASON_NONE;
          results[i].transfer_syntax = ctxt_elem->transfer_syntaxes[j];

          /* save the interface for later use */
          /* FIXME: save linked list */
#ifndef __LIBERNT__
          conn->ActiveInterface = ctxt_elem->abstract_syntax;
#endif
      }
#ifdef __LIBERNT__
      else if ((sif = RPCRT4_find_bind_interface(&ctxt_elem->abstract_syntax, NULL, NULL)) != NULL)
#else
      else if ((sif = RPCRT4_find_interface(NULL, &ctxt_elem->abstract_syntax,
                                            NULL, FALSE)) != NULL)
#endif
      {
          RPCRT4_release_server_interface(sif);
          TRACE("not accepting bind request on connection %p for %s - no transfer syntaxes supported\n",
                conn, debugstr_guid(&ctxt_elem->abstract_syntax.SyntaxGUID));
          results[i].result = RESULT_PROVIDER_REJECTION;
          results[i].reason = REASON_TRANSFER_SYNTAXES_NOT_SUPPORTED;
          memset(&results[i].transfer_syntax, 0, sizeof(results[i].transfer_syntax));
      }
      else
      {
          TRACE("not accepting bind request on connection %p for %s - abstract syntax not supported\n",
                conn, debugstr_guid(&ctxt_elem->abstract_syntax.SyntaxGUID));
          results[i].result = RESULT_PROVIDER_REJECTION;
          results[i].reason = REASON_ABSTRACT_SYNTAX_NOT_SUPPORTED;
          memset(&results[i].transfer_syntax, 0, sizeof(results[i].transfer_syntax));
      }
  }

  /* create temporary binding */
  status = RPCRT4_MakeBinding(&conn->server_binding, conn);
  if (status != RPC_S_OK)
  {
      free(results);
      return status;
  }

  status = RpcServerAssoc_GetAssociation(rpcrt4_conn_get_name(conn),
                                         conn->NetworkAddr, conn->Endpoint,
                                         conn->NetworkOptions,
                                         hdr->assoc_gid,
                                         &conn->server_binding->Assoc);
  if (status != RPC_S_OK)
  {
      free(results);
      return status;
  }

  if (auth_length)
  {
      status = RPCRT4_ServerConnectionAuth(conn, TRUE,
                                           (RpcAuthVerifier *)auth_data,
                                           auth_length, auth_data_out,
                                           auth_length_out);
      if (status != RPC_S_OK)
      {
          free(results);
          return status;
      }
  }

  *ack_response = RPCRT4_BuildBindAckHeader(NDR_LOCAL_DATA_REPRESENTATION,
                                            RPC_MAX_PACKET_SIZE,
                                            RPC_MAX_PACKET_SIZE,
                                            conn->server_binding->Assoc->assoc_group_id,
                                            conn->Endpoint, hdr->num_elements,
                                            results);
  free(results);

  if (*ack_response)
      conn->MaxTransmissionSize = hdr->max_tsize;
  else
      status = RPC_S_OUT_OF_RESOURCES;

  return status;
}

static RPC_STATUS process_bind_packet(RpcConnection *conn, RpcPktBindHdr *hdr,
                                      RPC_MESSAGE *msg,
                                      unsigned char *auth_data,
                                      ULONG auth_length)
{
    RPC_STATUS status;
    RpcPktHdr *response = NULL;
    unsigned char *auth_data_out = NULL;
    ULONG auth_length_out = 0;

    status = process_bind_packet_no_send(conn, hdr, msg, auth_data, auth_length,
                                         &response, &auth_data_out,
                                         &auth_length_out);
    if (status != RPC_S_OK)
        response = handle_bind_error(conn, status);
    if (response)
        status = RPCRT4_SendWithAuth(conn, response, NULL, 0, auth_data_out, auth_length_out);
    else
        status = ERROR_OUTOFMEMORY;
    free(response);

    return status;
}


typedef struct _RpcRequestDispatch
{
  RpcConnection *conn;
  RpcServerInterface *sif;
  RPC_ASYNC_STATE *deferred; /* the stub answers the request itself */
} RpcRequestDispatch;

static void release_thread_context_handles(RpcConnection *conn)
{
  NDR_SCONTEXT context_handle;
  BOOL locked;

  while ((context_handle = RPCRT4_PopThreadContextHandle(&locked)) != NULL)
    RpcServerAssoc_ReleaseContextHandle(conn->server_binding->Assoc, context_handle, locked);
}

/* Takes the request over from the thread that dispatches it. Must be called by that thread. */
RpcDeferredCall *RPCRT4_DeferCall(RPC_MESSAGE *msg, RPC_ASYNC_STATE *state)
{
  RpcRequestDispatch *dispatch = msg->ReservedForRuntime;
  RpcDeferredCall *call;

  assert(dispatch && !dispatch->deferred);

  call = malloc(sizeof(*call));
  if (!call) return NULL;
  call->conn = RPCRT4_GrabConnection(dispatch->conn);
  call->sif = dispatch->sif;
  call->context_handles = RPCRT4_ExchangeThreadContextHandles(NULL);
  call->request = msg->Buffer;
  msg->Buffer = NULL;
  dispatch->deferred = state;
  return call;
}

struct context_handle_list *RPCRT4_EnterDeferredCall(RpcDeferredCall *call)
{
  struct context_handle_list *previous = RPCRT4_ExchangeThreadContextHandles(call->context_handles);

  call->context_handles = NULL;
  return previous;
}

void RPCRT4_LeaveDeferredCall(RpcDeferredCall *call, struct context_handle_list *previous)
{
  release_thread_context_handles(call->conn);
  RPCRT4_ExchangeThreadContextHandles(previous);
}

/* Sends msg, or a fault if there is one, and frees the call. */
RPC_STATUS RPCRT4_AnswerDeferredCall(RpcDeferredCall *call, RPC_MESSAGE *msg, RPC_STATUS fault)
{
  RpcPktHdr *response;
  RPC_STATUS status = RPC_S_OK;

  assert(!call->context_handles);

  if (fault)
    response = RPCRT4_BuildFaultHeader(msg->DataRepresentation, RPC2NCA_STATUS(fault));
  else
    response = RPCRT4_BuildResponseHeader(msg->DataRepresentation, msg->BufferLength);

  if (response)
  {
    /* a client that has gone does not make the answer fail */
    if (RPCRT4_Send(call->conn, response, fault ? NULL : msg->Buffer, fault ? 0 : msg->BufferLength) != RPC_S_OK)
      WARN("the client of %p has gone\n", call);
    free(response);
  }
  else
    status = RPC_S_OUT_OF_MEMORY;

  I_RpcFree(call->request);
  RPCRT4_release_server_interface(call->sif);
  RPCRT4_ReleaseConnection(call->conn);
  free(call);
  return status;
}

static RPC_STATUS process_request_packet(RpcConnection *conn, RpcPktRequestHdr *hdr, RPC_MESSAGE *msg)
{
  RPC_STATUS status;
  RpcPktHdr *response = NULL;
  RpcServerInterface* sif;
  RPC_DISPATCH_FUNCTION func;
  BOOL exception;
  UUID *object_uuid;
  RpcRequestDispatch dispatch = { conn };
  void *buf = msg->Buffer;

  /* fail if the connection isn't bound with an interface */
  if (UuidIsNil(&conn->ActiveInterface.SyntaxGUID, &status)) {
    /* FIXME: should send BindNack instead */
    response = RPCRT4_BuildFaultHeader(NDR_LOCAL_DATA_REPRESENTATION,
                                       status);

    RPCRT4_Send(conn, response, NULL, 0);
    free(response);
    return RPC_S_OK;
  }

#ifdef __LIBERNT__
  if (is_mgmt_syntax(&conn->ActiveInterface))
    return process_mgmt_request(conn, hdr);
#endif

  if (hdr->common.flags & RPC_FLG_OBJECT_UUID) {
    object_uuid = (UUID*)(hdr + 1);
  } else {
    object_uuid = NULL;
  }

  sif = RPCRT4_find_interface(object_uuid, &conn->ActiveInterface, NULL, TRUE);
  if (!sif) {
    WARN("interface %s no longer registered, returning fault packet\n", debugstr_guid(&conn->ActiveInterface.SyntaxGUID));
    response = RPCRT4_BuildFaultHeader(NDR_LOCAL_DATA_REPRESENTATION,
                                       NCA_S_UNK_IF);

    RPCRT4_Send(conn, response, NULL, 0);
    free(response);
    return RPC_S_OK;
  }
  msg->RpcInterfaceInformation = sif->If;
  /* copy the endpoint vector from sif to msg so that midl-generated code will use it */
  msg->ManagerEpv = sif->MgrEpv;
  if (object_uuid != NULL) {
    RPCRT4_SetBindingObject(msg->Handle, object_uuid);
  }

  /* find dispatch function */
  msg->ProcNum = hdr->opnum;
  if (sif->Flags & RPC_IF_OLE) {
    /* native ole32 always gives us a dispatch table with a single entry
    * (I assume that's a wrapper for IRpcStubBuffer::Invoke) */
    func = *sif->If->DispatchTable->DispatchTable;
  } else {
    if (msg->ProcNum >= sif->If->DispatchTable->DispatchTableCount) {
      WARN("invalid procnum (%d/%d)\n", msg->ProcNum, sif->If->DispatchTable->DispatchTableCount);
      response = RPCRT4_BuildFaultHeader(NDR_LOCAL_DATA_REPRESENTATION,
                                         NCA_S_OP_RNG_ERROR);

      RPCRT4_Send(conn, response, NULL, 0);
      free(response);
    }
    func = sif->If->DispatchTable->DispatchTable[msg->ProcNum];
  }

  /* put in the drep. FIXME: is this more universally applicable?
    perhaps we should move this outward... */
  msg->DataRepresentation =
    MAKELONG( MAKEWORD(hdr->common.drep[0], hdr->common.drep[1]),
              MAKEWORD(hdr->common.drep[2], hdr->common.drep[3]));

  exception = FALSE;
  dispatch.sif = sif;
  msg->ReservedForRuntime = &dispatch;

  /* dispatch */
  RPCRT4_SetThreadCurrentCallHandle(msg->Handle);
  __TRY {
    if (func) func(msg);
  } __EXCEPT_ALL {
    WARN("exception caught with code 0x%08lx = %ld\n", GetExceptionCode(), GetExceptionCode());
    exception = TRUE;
    if (GetExceptionCode() == STATUS_ACCESS_VIOLATION)
      status = ERROR_NOACCESS;
    else
      status = GetExceptionCode();
    response = RPCRT4_BuildFaultHeader(msg->DataRepresentation,
                                       RPC2NCA_STATUS(status));
  } __ENDTRY
    RPCRT4_SetThreadCurrentCallHandle(NULL);
  msg->ReservedForRuntime = NULL;

  /* release any unmarshalled context handles */
  release_thread_context_handles(conn);

  if (dispatch.deferred)
  {
    if (exception)
    {
      free(response);
      return NdrpAbortAsyncServerCall(dispatch.deferred, status);
    }
    return RPC_S_OK;
  }

  if (!exception)
    response = RPCRT4_BuildResponseHeader(msg->DataRepresentation,
                                          msg->BufferLength);

  /* send response packet */
  if (response) {
    status = RPCRT4_Send(conn, response, exception ? NULL : msg->Buffer,
                         exception ? 0 : msg->BufferLength);
    free(response);
  } else
    ERR("out of memory\n");

  msg->RpcInterfaceInformation = NULL;
  RPCRT4_release_server_interface(sif);

  if (msg->Buffer == buf) buf = NULL;
  TRACE("freeing Buffer=%p\n", buf);
  I_RpcFree(buf);

  return status;
}

static RPC_STATUS process_auth3_packet(RpcConnection *conn,
                                       RpcPktCommonHdr *hdr,
                                       RPC_MESSAGE *msg,
                                       unsigned char *auth_data,
                                       ULONG auth_length)
{
    RPC_STATUS status;

    if (UuidIsNil(&conn->ActiveInterface.SyntaxGUID, &status) ||
        !auth_length || msg->BufferLength != 0)
        status = RPC_S_PROTOCOL_ERROR;
    else
    {
        status = RPCRT4_ServerConnectionAuth(conn, FALSE,
                                             (RpcAuthVerifier *)auth_data,
                                             auth_length, NULL, NULL);
    }

    /* FIXME: client doesn't expect a response to this message so must store
     * status in connection so that fault packet can be returned when next
     * packet is received */

    return RPC_S_OK;
}

static void RPCRT4_process_packet(RpcConnection* conn, RpcPktHdr* hdr,
                                  RPC_MESSAGE* msg, unsigned char *auth_data,
                                  ULONG auth_length)
{
  msg->Handle = (RPC_BINDING_HANDLE)conn->server_binding;

  switch (hdr->common.ptype) {
    case PKT_BIND:
      TRACE("got bind packet\n");
      process_bind_packet(conn, &hdr->bind, msg, auth_data, auth_length);
      break;

    case PKT_REQUEST:
      TRACE("got request packet\n");
      process_request_packet(conn, &hdr->request, msg);
      break;

    case PKT_AUTH3:
      TRACE("got auth3 packet\n");
      process_auth3_packet(conn, &hdr->common, msg, auth_data, auth_length);
      break;
    default:
      FIXME("unhandled packet type %u\n", hdr->common.ptype);
      break;
  }

  /* clean up */
  I_RpcFree(msg->Buffer);
  free(hdr);
  free(msg);
  free(auth_data);
}

static DWORD CALLBACK RPCRT4_worker_thread(LPVOID the_arg)
{
  RpcPacket *pkt = the_arg;
  RPCRT4_process_packet(pkt->conn, pkt->hdr, pkt->msg, pkt->auth_data,
                        pkt->auth_length);
  RPCRT4_ReleaseConnection(pkt->conn);
  free(pkt);
  return 0;
}

#ifdef __LIBERNT__
static PTP_POOL server_pool;

static void CALLBACK RPCRT4_pool_worker(PTP_CALLBACK_INSTANCE instance, void *context)
{
  RPCRT4_worker_thread(context);
}

static BOOL RPCRT4_queue_worker(RpcPacket *packet)
{
  TP_CALLBACK_ENVIRON environment;
  PTP_POOL pool = InterlockedCompareExchangePointer((void **)&server_pool, NULL, NULL);

  if (!pool)
    return QueueUserWorkItem(RPCRT4_worker_thread, packet, WT_EXECUTELONGFUNCTION);

  memset(&environment, 0, sizeof(environment));
  environment.Version = 3;
  environment.Pool = pool;
  environment.u.s.LongFunction = 1;
  environment.CallbackPriority = TP_CALLBACK_PRIORITY_NORMAL;
  environment.Size = sizeof(environment);
  return TrySubmitThreadpoolCallback(RPCRT4_pool_worker, packet, &environment);
}
#endif

static DWORD CALLBACK RPCRT4_io_thread(LPVOID the_arg)
{
  RpcConnection* conn = the_arg;
  RpcPktHdr *hdr;
  RPC_MESSAGE *msg;
  RPC_STATUS status;
  RpcPacket *packet;
  unsigned char *auth_data;
  ULONG auth_length;

  TRACE("(%p)\n", conn);
  SetThreadDescription(GetCurrentThread(), L"wine_rpcrt4_io");

  for (;;) {
    msg = calloc(1, sizeof(RPC_MESSAGE));
    if (!msg) break;

    status = RPCRT4_ReceiveWithAuth(conn, &hdr, msg, &auth_data, &auth_length);
    if (status != RPC_S_OK) {
      WARN("receive failed with error %lx\n", status);
      free(msg);
      break;
    }

    switch (hdr->common.ptype) {
    case PKT_BIND:
      TRACE("got bind packet\n");

      status = process_bind_packet(conn, &hdr->bind, msg, auth_data,
                                   auth_length);
      break;

    case PKT_REQUEST:
      TRACE("got request packet\n");

      packet = malloc(sizeof(RpcPacket));
      if (!packet) {
        I_RpcFree(msg->Buffer);
        free(hdr);
        free(msg);
        free(auth_data);
        goto exit;
      }
      packet->conn = RPCRT4_GrabConnection( conn );
      packet->hdr = hdr;
      packet->msg = msg;
      packet->auth_data = auth_data;
      packet->auth_length = auth_length;
#ifdef __LIBERNT__
      if (!RPCRT4_queue_worker(packet)) {
#else
      if (!QueueUserWorkItem(RPCRT4_worker_thread, packet, WT_EXECUTELONGFUNCTION)) {
#endif
        ERR("couldn't queue work item for worker thread, error was %ld\n", GetLastError());
        free(packet);
        status = RPC_S_OUT_OF_RESOURCES;
      } else {
        continue;
      }
      break;

    case PKT_AUTH3:
      TRACE("got auth3 packet\n");

      status = process_auth3_packet(conn, &hdr->common, msg, auth_data,
                                    auth_length);
      break;
    default:
      FIXME("unhandled packet type %u\n", hdr->common.ptype);
      break;
    }

    I_RpcFree(msg->Buffer);
    free(hdr);
    free(msg);
    free(auth_data);

    if (status != RPC_S_OK) {
      WARN("processing packet failed with error %lu\n", status);
      break;
    }
  }
exit:
  RPCRT4_ReleaseConnection(conn);
  return 0;
}

void RPCRT4_new_client(RpcConnection* conn)
{
  HANDLE thread = CreateThread(NULL, 0, RPCRT4_io_thread, conn, 0, NULL);
  if (!thread) {
    DWORD err = GetLastError();
    ERR("failed to create thread, error=%08lx\n", err);
    RPCRT4_ReleaseConnection(conn);
  }
  /* we could set conn->thread, but then we'd have to make the io_thread wait
   * for that, otherwise the thread might finish, destroy the connection, and
   * free the memory we'd write to before we did, causing crashes and stuff -
   * so let's implement that later, when we really need conn->thread */

  CloseHandle( thread );
}

static DWORD CALLBACK RPCRT4_server_thread(LPVOID the_arg)
{
  int res;
  unsigned int count;
  void *objs = NULL;
  RpcServerProtseq* cps = the_arg;
  RpcConnection* conn;
  BOOL set_ready_event = FALSE;

  TRACE("(the_arg == ^%p)\n", the_arg);
  SetThreadDescription(GetCurrentThread(), L"wine_rpcrt4_server");

  for (;;) {
    objs = cps->ops->get_wait_array(cps, objs, &count);

    if (set_ready_event)
    {
        /* signal to function that changed state that we are now sync'ed */
        SetEvent(cps->server_ready_event);
        set_ready_event = FALSE;
    }

    /* start waiting */
    res = cps->ops->wait_for_new_connection(cps, count, objs);

    if (res == -1 || (res == 0 && !std_listen))
    {
      /* cleanup */
      EnterCriticalSection(&listen_cs);
      cps->server_exiting = TRUE;
      LeaveCriticalSection(&listen_cs);
      cps->ops->free_wait_array(cps, objs);
      break;
    }
    else if (res == 0)
      set_ready_event = TRUE;
  }

  TRACE("closing connections\n");

  EnterCriticalSection(&cps->cs);
  LIST_FOR_EACH_ENTRY(conn, &cps->listeners, RpcConnection, protseq_entry)
    RPCRT4_CloseConnection(conn);
  LIST_FOR_EACH_ENTRY(conn, &cps->connections, RpcConnection, protseq_entry)
  {
    RPCRT4_GrabConnection(conn);
    rpcrt4_conn_close_read(conn);
  }
  LeaveCriticalSection(&cps->cs);

  if (res == 0 && !std_listen)
      SetEvent(cps->server_ready_event);

  TRACE("waiting for active connections to close\n");

  EnterCriticalSection(&cps->cs);
  while (!list_empty(&cps->connections))
  {
    conn = LIST_ENTRY(list_head(&cps->connections), RpcConnection, protseq_entry);
    LeaveCriticalSection(&cps->cs);
    rpcrt4_conn_release_and_wait(conn);
    EnterCriticalSection(&cps->cs);
  }
  LeaveCriticalSection(&cps->cs);

  TRACE("done\n");
  return 0;
}

/* tells the server thread that the state has changed and waits for it to
 * make the changes */
static void RPCRT4_sync_with_server_thread(RpcServerProtseq *ps)
{
  /* make sure we are the only thread sync'ing the server state, otherwise
   * there is a race with the server thread setting an older state and setting
   * the server_ready_event when the new state hasn't yet been applied */
  WaitForSingleObject(ps->mgr_mutex, INFINITE);

  ps->ops->signal_state_changed(ps);

  /* wait for server thread to make the requested changes before returning */
  WaitForSingleObject(ps->server_ready_event, INFINITE);

  ReleaseMutex(ps->mgr_mutex);
}

static RPC_STATUS RPCRT4_start_listen_protseq(RpcServerProtseq *ps, BOOL auto_listen)
{
  RPC_STATUS status = RPC_S_OK;

  EnterCriticalSection(&listen_cs);
  if (ps->server_thread) goto done;

  if (!ps->mgr_mutex) ps->mgr_mutex = CreateMutexW(NULL, FALSE, NULL);
  if (!ps->server_ready_event) ps->server_ready_event = CreateEventW(NULL, FALSE, FALSE, NULL);
  ps->server_exiting = FALSE;
  ps->server_thread = CreateThread(NULL, 0, RPCRT4_server_thread, ps, 0, NULL);
  if (!ps->server_thread)
    status = RPC_S_OUT_OF_RESOURCES;

done:
  LeaveCriticalSection(&listen_cs);
  return status;
}

static void RPCRT4_reap_server_threads(void)
{
  RpcServerProtseq *cps;
  HANDLE thread;

  do
  {
    thread = NULL;
    EnterCriticalSection(&server_cs);
    LIST_FOR_EACH_ENTRY(cps, &protseqs, RpcServerProtseq, entry)
    {
      EnterCriticalSection(&listen_cs);
      if (cps->server_thread && cps->server_exiting)
      {
        thread = cps->server_thread;
        cps->server_thread = NULL;
        cps->server_exiting = FALSE;
      }
      LeaveCriticalSection(&listen_cs);
      if (thread)
        break;
    }
    LeaveCriticalSection(&server_cs);
    if (thread)
    {
      WaitForSingleObject(thread, INFINITE);
      CloseHandle(thread);
    }
  } while (thread);
}

static RPC_STATUS RPCRT4_start_listen(BOOL auto_listen)
{
  RPC_STATUS status = RPC_S_ALREADY_LISTENING;
  RpcServerProtseq *cps;

  TRACE("\n");

  EnterCriticalSection(&listen_cs);
  if (auto_listen || !listen_done_event)
  {
    status = RPC_S_OK;
    if(!auto_listen)
      listen_done_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (++listen_count == 1)
      std_listen = TRUE;
  }
  LeaveCriticalSection(&listen_cs);
  if (status) return status;

  if (std_listen)
  {
    RPCRT4_reap_server_threads();
    EnterCriticalSection(&server_cs);
    LIST_FOR_EACH_ENTRY(cps, &protseqs, RpcServerProtseq, entry)
    {
      status = RPCRT4_start_listen_protseq(cps, TRUE);
      if (status != RPC_S_OK)
        break;
      
      /* make sure server is actually listening on the interface before
       * returning */
      RPCRT4_sync_with_server_thread(cps);
    }
    LeaveCriticalSection(&server_cs);
  }

  return status;
}

static RPC_STATUS RPCRT4_stop_listen(BOOL auto_listen)
{
  BOOL stop_listen = FALSE;
  RPC_STATUS status = RPC_S_OK;

  EnterCriticalSection(&listen_cs);
  if (!std_listen && (auto_listen || !listen_done_event))
  {
    status = RPC_S_NOT_LISTENING;
  }
  else
  {
    stop_listen = listen_count != 0 && --listen_count == 0;
    assert(listen_count >= 0);
    if (stop_listen)
      std_listen = FALSE;
  }
  LeaveCriticalSection(&listen_cs);

  if (status) return status;

  if (stop_listen) {
    RpcServerProtseq *cps;
    EnterCriticalSection(&server_cs);
    LIST_FOR_EACH_ENTRY(cps, &protseqs, RpcServerProtseq, entry)
      RPCRT4_sync_with_server_thread(cps);
    LeaveCriticalSection(&server_cs);
  }

  if (!auto_listen)
  {
      EnterCriticalSection(&listen_cs);
      SetEvent( listen_done_event );
      LeaveCriticalSection(&listen_cs);
  }
  return RPC_S_OK;
}

static BOOL RPCRT4_protseq_is_endpoint_registered(RpcServerProtseq *protseq, const char *endpoint)
{
  RpcConnection *conn;
  BOOL registered = FALSE;
  EnterCriticalSection(&protseq->cs);
  LIST_FOR_EACH_ENTRY(conn, &protseq->listeners, RpcConnection, protseq_entry) {
    if (!endpoint || !strcmp(endpoint, conn->Endpoint)) {
      registered = TRUE;
      break;
    }
  }
  LeaveCriticalSection(&protseq->cs);
  return registered;
}

static RPC_STATUS RPCRT4_use_protseq(RpcServerProtseq* ps, const char *endpoint, void *security)
{
  RPC_STATUS status;

  EnterCriticalSection(&ps->cs);

  if (RPCRT4_protseq_is_endpoint_registered(ps, endpoint))
    status = RPC_S_OK;
  else
    status = ps->ops->open_endpoint(ps, endpoint, security);

  LeaveCriticalSection(&ps->cs);

  if (status != RPC_S_OK)
    return status;

  if (std_listen)
  {
    RPCRT4_reap_server_threads();
    status = RPCRT4_start_listen_protseq(ps, FALSE);
    if (status == RPC_S_OK)
      RPCRT4_sync_with_server_thread(ps);
  }

  return status;
}

/***********************************************************************
 *             RpcServerInqBindings (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInqBindings( RPC_BINDING_VECTOR** BindingVector )
{
  RPC_STATUS status;
  DWORD count;
  RpcServerProtseq* ps;
  RpcConnection* conn;

  if (BindingVector)
    TRACE("(*BindingVector == ^%p)\n", *BindingVector);
  else
    ERR("(BindingVector == NULL!!?)\n");

  EnterCriticalSection(&server_cs);
  /* count connections */
  count = 0;
  LIST_FOR_EACH_ENTRY(ps, &protseqs, RpcServerProtseq, entry) {
    EnterCriticalSection(&ps->cs);
    LIST_FOR_EACH_ENTRY(conn, &ps->listeners, RpcConnection, protseq_entry)
      count++;
    LeaveCriticalSection(&ps->cs);
  }
  if (count) {
    /* export bindings */
    *BindingVector = malloc(sizeof(RPC_BINDING_VECTOR) + sizeof(RPC_BINDING_HANDLE) * (count - 1));
#ifdef __LIBERNT__
    if (!*BindingVector)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
    (*BindingVector)->Count = count;
    count = 0;
    LIST_FOR_EACH_ENTRY(ps, &protseqs, RpcServerProtseq, entry) {
      EnterCriticalSection(&ps->cs);
      LIST_FOR_EACH_ENTRY(conn, &ps->listeners, RpcConnection, protseq_entry) {
       RPCRT4_MakeBinding((RpcBinding**)&(*BindingVector)->BindingH[count],
                          conn);
       count++;
      }
      LeaveCriticalSection(&ps->cs);
    }
    status = RPC_S_OK;
  } else {
    *BindingVector = NULL;
    status = RPC_S_NO_BINDINGS;
  }
  LeaveCriticalSection(&server_cs);
  return status;
}

/***********************************************************************
 *             RpcServerUseProtseqEpA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqEpA( RPC_CSTR Protseq, UINT MaxCalls, RPC_CSTR Endpoint, LPVOID SecurityDescriptor )
{
  RPC_POLICY policy;
  
  TRACE( "(%s,%u,%s,%p)\n", Protseq, MaxCalls, Endpoint, SecurityDescriptor );
  
  /* This should provide the default behaviour */
  policy.Length        = sizeof( policy );
  policy.EndpointFlags = 0;
  policy.NICFlags      = 0;
  
  return RpcServerUseProtseqEpExA( Protseq, MaxCalls, Endpoint, SecurityDescriptor, &policy );
}

/***********************************************************************
 *             RpcServerUseProtseqEpW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqEpW( RPC_WSTR Protseq, UINT MaxCalls, RPC_WSTR Endpoint, LPVOID SecurityDescriptor )
{
  RPC_POLICY policy;
  
  TRACE( "(%s,%u,%s,%p)\n", debugstr_w( Protseq ), MaxCalls, debugstr_w( Endpoint ), SecurityDescriptor );
  
  /* This should provide the default behaviour */
  policy.Length        = sizeof( policy );
  policy.EndpointFlags = 0;
  policy.NICFlags      = 0;
  
  return RpcServerUseProtseqEpExW( Protseq, MaxCalls, Endpoint, SecurityDescriptor, &policy );
}

/***********************************************************************
 *             alloc_serverprotoseq (internal)
 *
 * Must be called with server_cs held.
 */
static RPC_STATUS alloc_serverprotoseq(UINT MaxCalls, const char *Protseq, RpcServerProtseq **ps)
{
  const struct protseq_ops *ops = rpcrt4_get_protseq_ops(Protseq);

  if (!ops)
  {
    FIXME("protseq %s not supported\n", debugstr_a(Protseq));
    return RPC_S_PROTSEQ_NOT_SUPPORTED;
  }

  *ps = ops->alloc();
  if (!*ps)
    return RPC_S_OUT_OF_RESOURCES;
  (*ps)->MaxCalls = MaxCalls;
  (*ps)->Protseq = strdup(Protseq);
  (*ps)->ops = ops;
  list_init(&(*ps)->listeners);
  list_init(&(*ps)->connections);
  InitializeCriticalSectionEx(&(*ps)->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
  (*ps)->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": RpcServerProtseq.cs");

  list_add_head(&protseqs, &(*ps)->entry);

  TRACE("new protseq %p created for %s\n", *ps, Protseq);

  return RPC_S_OK;
}

/* must be called with server_cs held */
static void destroy_serverprotoseq(RpcServerProtseq *ps)
{
    free(ps->Protseq);
    ps->cs.DebugInfo->Spare[0] = 0;
    DeleteCriticalSection(&ps->cs);
    CloseHandle(ps->mgr_mutex);
    CloseHandle(ps->server_ready_event);
    list_remove(&ps->entry);
    free(ps);
}

/* Finds a given protseq or creates a new one if one doesn't already exist */
static RPC_STATUS RPCRT4_get_or_create_serverprotseq(UINT MaxCalls, const char *Protseq, RpcServerProtseq **ps)
{
    RPC_STATUS status;
    RpcServerProtseq *cps;

    EnterCriticalSection(&server_cs);

    LIST_FOR_EACH_ENTRY(cps, &protseqs, RpcServerProtseq, entry)
        if (!strcmp(cps->Protseq, Protseq))
        {
            TRACE("found existing protseq object for %s\n", Protseq);
            *ps = cps;
            LeaveCriticalSection(&server_cs);
            return S_OK;
        }

    status = alloc_serverprotoseq(MaxCalls, Protseq, ps);

    LeaveCriticalSection(&server_cs);

    return status;
}

/***********************************************************************
 *             RpcServerUseProtseqEpExA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqEpExA( RPC_CSTR Protseq, UINT MaxCalls, RPC_CSTR Endpoint, LPVOID SecurityDescriptor,
                                            PRPC_POLICY lpPolicy )
{
  RpcServerProtseq* ps;
  RPC_STATUS status;

  TRACE("(%s,%u,%s,%p,{%u,%lu,%lu})\n", debugstr_a((const char *)Protseq),
       MaxCalls, debugstr_a((const char *)Endpoint), SecurityDescriptor,
       lpPolicy->Length, lpPolicy->EndpointFlags, lpPolicy->NICFlags );

  status = RPCRT4_get_or_create_serverprotseq(MaxCalls, (const char *)Protseq, &ps);
  if (status != RPC_S_OK)
    return status;

  return RPCRT4_use_protseq(ps, (const char *)Endpoint, SecurityDescriptor);
}

/***********************************************************************
 *             RpcServerUseProtseqEpExW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqEpExW( RPC_WSTR Protseq, UINT MaxCalls, RPC_WSTR Endpoint, LPVOID SecurityDescriptor,
                                            PRPC_POLICY lpPolicy )
{
  RpcServerProtseq* ps;
  RPC_STATUS status;
  LPSTR ProtseqA;
  LPSTR EndpointA;

  TRACE("(%s,%u,%s,%p,{%u,%lu,%lu})\n", debugstr_w( Protseq ), MaxCalls,
       debugstr_w( Endpoint ), SecurityDescriptor,
       lpPolicy->Length, lpPolicy->EndpointFlags, lpPolicy->NICFlags );

  ProtseqA = RPCRT4_strdupWtoA(Protseq);
  status = RPCRT4_get_or_create_serverprotseq(MaxCalls, ProtseqA, &ps);
  free(ProtseqA);
  if (status != RPC_S_OK)
    return status;

  EndpointA = RPCRT4_strdupWtoA(Endpoint);
  status = RPCRT4_use_protseq(ps, EndpointA, SecurityDescriptor);
  free(EndpointA);
  return status;
}

/***********************************************************************
 *             RpcServerUseProtseqA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqA(RPC_CSTR Protseq, unsigned int MaxCalls, void *SecurityDescriptor)
{
  RPC_STATUS status;
  RpcServerProtseq* ps;

  TRACE("(Protseq == %s, MaxCalls == %d, SecurityDescriptor == ^%p)\n", debugstr_a((char*)Protseq), MaxCalls, SecurityDescriptor);

  status = RPCRT4_get_or_create_serverprotseq(MaxCalls, (const char *)Protseq, &ps);
  if (status != RPC_S_OK)
    return status;

  return RPCRT4_use_protseq(ps, NULL, SecurityDescriptor);
}

/***********************************************************************
 *             RpcServerUseProtseqW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqW(RPC_WSTR Protseq, unsigned int MaxCalls, void *SecurityDescriptor)
{
  RPC_STATUS status;
  RpcServerProtseq* ps;
  LPSTR ProtseqA;

  TRACE("Protseq == %s, MaxCalls == %d, SecurityDescriptor == ^%p)\n", debugstr_w(Protseq), MaxCalls, SecurityDescriptor);

  ProtseqA = RPCRT4_strdupWtoA(Protseq);
  status = RPCRT4_get_or_create_serverprotseq(MaxCalls, ProtseqA, &ps);
  free(ProtseqA);
  if (status != RPC_S_OK)
    return status;

  return RPCRT4_use_protseq(ps, NULL, SecurityDescriptor);
}

void RPCRT4_destroy_all_protseqs(void)
{
    RpcServerProtseq *cps, *cursor2;

    if (listen_count != 0)
        std_listen = FALSE;

    EnterCriticalSection(&server_cs);
    LIST_FOR_EACH_ENTRY_SAFE(cps, cursor2, &protseqs, RpcServerProtseq, entry)
    {
        if (listen_count != 0)
            RPCRT4_sync_with_server_thread(cps);
        destroy_serverprotoseq(cps);
    }
    LeaveCriticalSection(&server_cs);
    DeleteCriticalSection(&server_cs);
    DeleteCriticalSection(&listen_cs);
}

/***********************************************************************
 *             RpcServerRegisterIf (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterIf( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, RPC_MGR_EPV* MgrEpv )
{
  TRACE("(%p,%s,%p)\n", IfSpec, debugstr_guid(MgrTypeUuid), MgrEpv);
  return RpcServerRegisterIf3( IfSpec, MgrTypeUuid, MgrEpv, 0, RPC_C_LISTEN_MAX_CALLS_DEFAULT, (UINT)-1, NULL, NULL );
}

/***********************************************************************
 *             RpcServerRegisterIfEx (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterIfEx( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, RPC_MGR_EPV* MgrEpv,
                       UINT Flags, UINT MaxCalls, RPC_IF_CALLBACK_FN* IfCallbackFn )
{
  TRACE("(%p,%s,%p,%u,%u,%p)\n", IfSpec, debugstr_guid(MgrTypeUuid), MgrEpv, Flags, MaxCalls, IfCallbackFn);
  return RpcServerRegisterIf3( IfSpec, MgrTypeUuid, MgrEpv, Flags, MaxCalls, (UINT)-1, IfCallbackFn, NULL );
}

/***********************************************************************
 *             RpcServerRegisterIf2 (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterIf2( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, RPC_MGR_EPV* MgrEpv,
                      UINT Flags, UINT MaxCalls, UINT MaxRpcSize, RPC_IF_CALLBACK_FN* IfCallbackFn )
{
  return RpcServerRegisterIf3( IfSpec, MgrTypeUuid, MgrEpv, Flags, MaxCalls, MaxRpcSize, IfCallbackFn, NULL );
}

/***********************************************************************
 *             RpcServerRegisterIf3 (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterIf3( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, RPC_MGR_EPV* MgrEpv,
    UINT Flags, UINT MaxCalls, UINT MaxRpcSize, RPC_IF_CALLBACK_FN* IfCallbackFn, void* SecurityDescriptor)
{
  PRPC_SERVER_INTERFACE If = IfSpec;
  RpcServerInterface* sif;
  unsigned int i;

  TRACE("(%p,%s,%p,%u,%u,%u,%p,%p)\n", IfSpec, debugstr_guid(MgrTypeUuid), MgrEpv, Flags, MaxCalls,
        MaxRpcSize, IfCallbackFn, SecurityDescriptor);

  if (SecurityDescriptor)
      FIXME("Unsupported SecurityDescriptor argument.\n");

  TRACE(" interface id: %s %d.%d\n", debugstr_guid(&If->InterfaceId.SyntaxGUID),
                                     If->InterfaceId.SyntaxVersion.MajorVersion,
                                     If->InterfaceId.SyntaxVersion.MinorVersion);
  TRACE(" transfer syntax: %s %d.%d\n", debugstr_guid(&If->TransferSyntax.SyntaxGUID),
                                        If->TransferSyntax.SyntaxVersion.MajorVersion,
                                        If->TransferSyntax.SyntaxVersion.MinorVersion);
  TRACE(" dispatch table: %p\n", If->DispatchTable);
  if (If->DispatchTable) {
    TRACE("  dispatch table count: %d\n", If->DispatchTable->DispatchTableCount);
    for (i=0; i<If->DispatchTable->DispatchTableCount; i++) {
      TRACE("   entry %d: %p\n", i, If->DispatchTable->DispatchTable[i]);
    }
    TRACE("  reserved: %Id\n", If->DispatchTable->Reserved);
  }
  TRACE(" protseq endpoint count: %d\n", If->RpcProtseqEndpointCount);
  TRACE(" default manager epv: %p\n", If->DefaultManagerEpv);
  TRACE(" interpreter info: %p\n", If->InterpreterInfo);

  sif = calloc(1, sizeof(RpcServerInterface));
#ifdef __LIBERNT__
  if (!sif)
      RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
  sif->If           = If;
  if (MgrTypeUuid) {
    sif->MgrTypeUuid = *MgrTypeUuid;
    sif->MgrEpv       = MgrEpv;
  } else {
    memset(&sif->MgrTypeUuid, 0, sizeof(UUID));
    sif->MgrEpv       = If->DefaultManagerEpv;
  }
  sif->Flags        = Flags;
  sif->MaxCalls     = MaxCalls;
  sif->MaxRpcSize   = MaxRpcSize;
  sif->IfCallbackFn = IfCallbackFn;

  EnterCriticalSection(&server_cs);
#ifdef __LIBERNT__
  if (!RPCRT4_remember_interface_id(&If->InterfaceId)) {
    LeaveCriticalSection(&server_cs);
    free(sif);
    return RPC_S_OUT_OF_MEMORY;
  }
#endif
  list_add_head(&server_interfaces, &sif->entry);
  LeaveCriticalSection(&server_cs);

  if (sif->Flags & RPC_IF_AUTOLISTEN)
      RPCRT4_start_listen(TRUE);

  return RPC_S_OK;
}

/***********************************************************************
 *             RpcServerUnregisterIf (RPCRT4.@)
 */
#ifdef __LIBERNT__
RPC_STATUS WINAPI RpcServerUnregisterIf( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, UINT WaitForCallsToComplete )
{
  PRPC_SERVER_INTERFACE If = IfSpec;
  RpcServerInterface *cif, *cif2;
  HANDLE *events = NULL;
  struct list removed = LIST_INIT(removed);
  unsigned int count = 0, found = 0, i;
  RPC_STATUS status;

  TRACE("(IfSpec == (RPC_IF_HANDLE)^%p, MgrTypeUuid == %s, WaitForCallsToComplete == %u)\n",
    IfSpec, debugstr_guid(MgrTypeUuid), WaitForCallsToComplete);

  EnterCriticalSection(&server_cs);
  LIST_FOR_EACH_ENTRY_SAFE(cif, cif2, &server_interfaces, RpcServerInterface, entry) {
    if (((!IfSpec && !(cif->Flags & RPC_IF_AUTOLISTEN)) ||
        (IfSpec && !memcmp(&If->InterfaceId, &cif->If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER)))) &&
        UuidEqual(MgrTypeUuid, &cif->MgrTypeUuid, &status)) {
      list_remove(&cif->entry);
      TRACE("unregistering cif %p\n", cif);
      found++;
      if (cif->CurrentCalls) {
        cif->Delete = TRUE;
        if (WaitForCallsToComplete) {
          HANDLE *new_events = realloc(events, (count + 1) * sizeof(*events));
          if (new_events) {
            events = new_events;
            cif->CallsCompletedEvent = events[count++] = CreateEventW(NULL, FALSE, FALSE, NULL);
          }
        }
      }
      else
        list_add_tail(&removed, &cif->entry);
      if (IfSpec) break;
    }
  }
  LeaveCriticalSection(&server_cs);

  if (!found) {
    ERR("not found for object %s\n", debugstr_guid(MgrTypeUuid));
    return IfSpec ? RPC_S_UNKNOWN_IF : RPC_S_UNKNOWN_MGR_TYPE;
  }

  LIST_FOR_EACH_ENTRY_SAFE(cif, cif2, &removed, RpcServerInterface, entry) {
    list_remove(&cif->entry);
    free(cif);
  }

  for (i = 0; i < count; i++) {
    if (!events[i]) continue;
    WaitForSingleObject(events[i], INFINITE);
    CloseHandle(events[i]);
  }
  free(events);

  return RPC_S_OK;
}
#else
RPC_STATUS WINAPI RpcServerUnregisterIf( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, UINT WaitForCallsToComplete )
{
  PRPC_SERVER_INTERFACE If = IfSpec;
  HANDLE event = NULL;
  BOOL found = FALSE;
  BOOL completed = TRUE;
  RpcServerInterface *cif;
  RPC_STATUS status;

  TRACE("(IfSpec == (RPC_IF_HANDLE)^%p (%s), MgrTypeUuid == %s, WaitForCallsToComplete == %u)\n",
    IfSpec, debugstr_guid(&If->InterfaceId.SyntaxGUID), debugstr_guid(MgrTypeUuid), WaitForCallsToComplete);

  EnterCriticalSection(&server_cs);
  LIST_FOR_EACH_ENTRY(cif, &server_interfaces, RpcServerInterface, entry) {
    if (((!IfSpec && !(cif->Flags & RPC_IF_AUTOLISTEN)) ||
        (IfSpec && !memcmp(&If->InterfaceId, &cif->If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER)))) &&
        UuidEqual(MgrTypeUuid, &cif->MgrTypeUuid, &status)) {
      list_remove(&cif->entry);
      TRACE("unregistering cif %p\n", cif);
      if (cif->CurrentCalls) {
        completed = FALSE;
        cif->Delete = TRUE;
        if (WaitForCallsToComplete)
          cif->CallsCompletedEvent = event = CreateEventW(NULL, FALSE, FALSE, NULL);
      }
      found = TRUE;
      break;
    }
  }
  LeaveCriticalSection(&server_cs);

  if (!found) {
    ERR("not found for object %s\n", debugstr_guid(MgrTypeUuid));
    return RPC_S_UNKNOWN_IF;
  }

  if (completed)
    free(cif);
  else if (event) {
    /* sif will be freed when the last call is completed, so be careful not to
     * touch that memory here as that could happen before we get here */
    WaitForSingleObject(event, INFINITE);
    CloseHandle(event);
  }

  return RPC_S_OK;
}
#endif

/***********************************************************************
 *             RpcServerUnregisterIfEx (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUnregisterIfEx( RPC_IF_HANDLE IfSpec, UUID* MgrTypeUuid, int RundownContextHandles )
{
  FIXME("(IfSpec == (RPC_IF_HANDLE)^%p, MgrTypeUuid == %s, RundownContextHandles == %d): stub\n",
    IfSpec, debugstr_guid(MgrTypeUuid), RundownContextHandles);

  return RPC_S_OK;
}

#define RPC_INTERFACE_GROUP_MAGIC 0x50524749

typedef struct _RpcGroupInterface
{
  RPC_IF_HANDLE IfSpec;
  BOOL HasMgrTypeUuid;
  UUID MgrTypeUuid;
  RPC_MGR_EPV *MgrEpv;
  unsigned int Flags;
  unsigned int MaxCalls;
  unsigned int MaxRpcSize;
  RPC_IF_CALLBACK_FN *IfCallback;
  UUID_VECTOR *UuidVector;
  RPC_WSTR Annotation;
  void *SecurityDescriptor;
  BOOL Registered;
  BOOL EpRegistered;
} RpcGroupInterface;

typedef struct _RpcGroupEndpoint
{
  RPC_WSTR ProtSeq;
  RPC_WSTR Endpoint;
  void *SecurityDescriptor;
  unsigned long Backlog;
} RpcGroupEndpoint;

typedef struct _RpcInterfaceGroup
{
  ULONG Magic;
  BOOL Active;
  BOOL EndpointsInUse;
  unsigned long NumIfs;
  RpcGroupInterface *Ifs;
  unsigned long NumEndpoints;
  RpcGroupEndpoint *Endpoints;
  unsigned long IdlePeriod;
  RPC_INTERFACE_GROUP_IDLE_CALLBACK_FN *IdleCallbackFn;
  void *IdleCallbackContext;
  RPC_BINDING_VECTOR *EpBindings;
} RpcInterfaceGroup;

static CRITICAL_SECTION group_cs;
static CRITICAL_SECTION_DEBUG group_cs_debug =
{
    0, 0, &group_cs,
    { &group_cs_debug.ProcessLocksList, &group_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": group_cs") }
};
static CRITICAL_SECTION group_cs = { &group_cs_debug, -1, 0, 0, 0, 0 };

static RpcInterfaceGroup *RPCRT4_get_group(RPC_INTERFACE_GROUP IfGroup)
{
  RpcInterfaceGroup *group = IfGroup;

  return group && group->Magic == RPC_INTERFACE_GROUP_MAGIC ? group : NULL;
}

static void RPCRT4_free_group(RpcInterfaceGroup *group)
{
  unsigned long i;

  for (i = 0; i < group->NumIfs; i++)
  {
    free(group->Ifs[i].UuidVector);
    free(group->Ifs[i].Annotation);
  }
  for (i = 0; i < group->NumEndpoints; i++)
  {
    free(group->Endpoints[i].ProtSeq);
    free(group->Endpoints[i].Endpoint);
  }
  free(group->Ifs);
  free(group->Endpoints);
  free(group);
}

static UUID_VECTOR *RPCRT4_copy_uuid_vector(const UUID_VECTOR *source)
{
  UUID_VECTOR *copy;
  UUID *uuids;
  unsigned long i;
  SIZE_T header = FIELD_OFFSET(UUID_VECTOR, Uuid[source->Count]);

  copy = malloc(header + source->Count * sizeof(UUID));
  if (!copy)
    return NULL;
  uuids = (UUID *)((char *)copy + header);
  copy->Count = source->Count;
  for (i = 0; i < source->Count; i++)
  {
    uuids[i] = *source->Uuid[i];
    copy->Uuid[i] = &uuids[i];
  }
  return copy;
}

static BOOL RPCRT4_group_if_matches(const RpcGroupInterface *gif, const RpcServerInterface *cif)
{
  PRPC_SERVER_INTERFACE If = gif->IfSpec;
  RPC_STATUS status;

  return !memcmp(&If->InterfaceId, &cif->If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER)) &&
         UuidEqual(gif->HasMgrTypeUuid ? (UUID *)&gif->MgrTypeUuid : NULL, (UUID *)&cif->MgrTypeUuid, &status);
}

static BOOL RPCRT4_group_has_connections(const RpcInterfaceGroup *group)
{
  RpcServerProtseq *cps;
  RpcConnection *conn;
  unsigned long i;
  BOOL found = FALSE;

  LIST_FOR_EACH_ENTRY(cps, &protseqs, RpcServerProtseq, entry)
  {
    EnterCriticalSection(&cps->cs);
    LIST_FOR_EACH_ENTRY(conn, &cps->connections, RpcConnection, protseq_entry)
    {
      for (i = 0; i < group->NumIfs && !found; i++)
      {
        PRPC_SERVER_INTERFACE If = group->Ifs[i].IfSpec;

        found = group->Ifs[i].Registered &&
                !memcmp(&conn->ActiveInterface, &If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER));
      }
      if (found)
        break;
    }
    LeaveCriticalSection(&cps->cs);
    if (found)
      break;
  }
  return found;
}

static RPC_STATUS RPCRT4_unregister_group(RpcInterfaceGroup *group, BOOL force)
{
  RpcServerInterface *cif, *cif2;
  struct list removed = LIST_INIT(removed);
  unsigned long i, stopped = 0;

  EnterCriticalSection(&server_cs);
  if (!force && RPCRT4_group_has_connections(group))
  {
    LeaveCriticalSection(&server_cs);
    return RPC_S_SERVER_TOO_BUSY;
  }
  if (!force)
  {
    for (i = 0; i < group->NumIfs; i++)
    {
      if (!group->Ifs[i].Registered)
        continue;
      LIST_FOR_EACH_ENTRY(cif, &server_interfaces, RpcServerInterface, entry)
      {
        if (RPCRT4_group_if_matches(&group->Ifs[i], cif) && cif->CurrentCalls)
        {
          LeaveCriticalSection(&server_cs);
          return RPC_S_SERVER_TOO_BUSY;
        }
      }
    }
  }
  for (i = 0; i < group->NumIfs; i++)
  {
    if (!group->Ifs[i].Registered)
      continue;
    LIST_FOR_EACH_ENTRY_SAFE(cif, cif2, &server_interfaces, RpcServerInterface, entry)
    {
      if (!RPCRT4_group_if_matches(&group->Ifs[i], cif))
        continue;
      list_remove(&cif->entry);
      if (cif->CurrentCalls)
        cif->Delete = TRUE;
      else
        list_add_tail(&removed, &cif->entry);
      break;
    }
    group->Ifs[i].Registered = FALSE;
    stopped++;
  }
  LeaveCriticalSection(&server_cs);

  LIST_FOR_EACH_ENTRY_SAFE(cif, cif2, &removed, RpcServerInterface, entry)
  {
    list_remove(&cif->entry);
    free(cif);
  }
  while (stopped--)
    RPCRT4_stop_listen(TRUE);

  for (i = 0; i < group->NumIfs; i++)
  {
    if (!group->Ifs[i].EpRegistered)
      continue;
    RpcEpUnregister(group->Ifs[i].IfSpec, group->EpBindings, group->Ifs[i].UuidVector);
    group->Ifs[i].EpRegistered = FALSE;
  }
  if (group->EpBindings)
    RpcBindingVectorFree(&group->EpBindings);
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcServerInterfaceGroupCreateW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupCreateW( RPC_INTERFACE_TEMPLATEW *Interfaces, unsigned long NumIfs,
    RPC_ENDPOINT_TEMPLATEW *Endpoints, unsigned long NumEndpoints, unsigned long IdlePeriod,
    RPC_INTERFACE_GROUP_IDLE_CALLBACK_FN IdleCallbackFn, void *IdleCallbackContext, PRPC_INTERFACE_GROUP IfGroup )
{
  RpcInterfaceGroup *group;
  unsigned long i;

  TRACE("(%p,%lu,%p,%lu,%lu,%p,%p,%p)\n", Interfaces, NumIfs, Endpoints, NumEndpoints, IdlePeriod,
        IdleCallbackFn, IdleCallbackContext, IfGroup);

  if (!IfGroup || (NumIfs && !Interfaces) || (NumEndpoints && !Endpoints) ||
      (!IdleCallbackFn && IdlePeriod != INFINITE))
    return RPC_S_INVALID_ARG;
  for (i = 0; i < NumIfs; i++)
    if (Interfaces[i].Version || !Interfaces[i].IfSpec)
      return RPC_S_INVALID_ARG;
  for (i = 0; i < NumEndpoints; i++)
    if (Endpoints[i].Version || !Endpoints[i].ProtSeq)
      return RPC_S_INVALID_ARG;

  group = calloc(1, sizeof(*group));
  if (!group)
    return RPC_S_OUT_OF_MEMORY;
  group->Magic = RPC_INTERFACE_GROUP_MAGIC;
  group->IdlePeriod = IdlePeriod;
  group->IdleCallbackFn = IdleCallbackFn;
  group->IdleCallbackContext = IdleCallbackContext;
  group->Ifs = calloc(NumIfs ? NumIfs : 1, sizeof(*group->Ifs));
  group->Endpoints = calloc(NumEndpoints ? NumEndpoints : 1, sizeof(*group->Endpoints));
  if (!group->Ifs || !group->Endpoints)
  {
    RPCRT4_free_group(group);
    return RPC_S_OUT_OF_MEMORY;
  }

  for (i = 0; i < NumIfs; i++)
  {
    RpcGroupInterface *gif = &group->Ifs[i];

    group->NumIfs = i + 1;
    gif->IfSpec = Interfaces[i].IfSpec;
    gif->HasMgrTypeUuid = Interfaces[i].MgrTypeUuid != NULL;
    if (gif->HasMgrTypeUuid)
      gif->MgrTypeUuid = *Interfaces[i].MgrTypeUuid;
    gif->MgrEpv = Interfaces[i].MgrEpv;
    gif->Flags = Interfaces[i].Flags;
    gif->MaxCalls = Interfaces[i].MaxCalls;
    gif->MaxRpcSize = Interfaces[i].MaxRpcSize;
    gif->IfCallback = Interfaces[i].IfCallback;
    gif->SecurityDescriptor = Interfaces[i].SecurityDescriptor;
    if ((Interfaces[i].UuidVector && !(gif->UuidVector = RPCRT4_copy_uuid_vector(Interfaces[i].UuidVector))) ||
        (Interfaces[i].Annotation && !(gif->Annotation = RPCRT4_strndupW(Interfaces[i].Annotation, -1))))
    {
      RPCRT4_free_group(group);
      return RPC_S_OUT_OF_MEMORY;
    }
  }

  for (i = 0; i < NumEndpoints; i++)
  {
    RpcGroupEndpoint *gep = &group->Endpoints[i];

    group->NumEndpoints = i + 1;
    gep->SecurityDescriptor = Endpoints[i].SecurityDescriptor;
    gep->Backlog = Endpoints[i].Backlog;
    if (!(gep->ProtSeq = RPCRT4_strndupW(Endpoints[i].ProtSeq, -1)) ||
        (Endpoints[i].Endpoint && !(gep->Endpoint = RPCRT4_strndupW(Endpoints[i].Endpoint, -1))))
    {
      RPCRT4_free_group(group);
      return RPC_S_OUT_OF_MEMORY;
    }
  }

  /* TODO: the idle callback is never invoked; IdlePeriod and IdleCallbackFn are only recorded */
  *IfGroup = group;
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcServerInterfaceGroupCreateA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupCreateA( RPC_INTERFACE_TEMPLATEA *Interfaces, unsigned long NumIfs,
    RPC_ENDPOINT_TEMPLATEA *Endpoints, unsigned long NumEndpoints, unsigned long IdlePeriod,
    RPC_INTERFACE_GROUP_IDLE_CALLBACK_FN IdleCallbackFn, void *IdleCallbackContext, PRPC_INTERFACE_GROUP IfGroup )
{
  RPC_INTERFACE_TEMPLATEW *ifs;
  RPC_ENDPOINT_TEMPLATEW *eps;
  RPC_STATUS status = RPC_S_OK;
  unsigned long i;

  if ((NumIfs && !Interfaces) || (NumEndpoints && !Endpoints))
    return RPC_S_INVALID_ARG;

  ifs = calloc(NumIfs ? NumIfs : 1, sizeof(*ifs));
  eps = calloc(NumEndpoints ? NumEndpoints : 1, sizeof(*eps));
  if (!ifs || !eps)
    status = RPC_S_OUT_OF_MEMORY;

  for (i = 0; status == RPC_S_OK && i < NumIfs; i++)
  {
    ifs[i].Version = Interfaces[i].Version;
    ifs[i].IfSpec = Interfaces[i].IfSpec;
    ifs[i].MgrTypeUuid = Interfaces[i].MgrTypeUuid;
    ifs[i].MgrEpv = Interfaces[i].MgrEpv;
    ifs[i].Flags = Interfaces[i].Flags;
    ifs[i].MaxCalls = Interfaces[i].MaxCalls;
    ifs[i].MaxRpcSize = Interfaces[i].MaxRpcSize;
    ifs[i].IfCallback = Interfaces[i].IfCallback;
    ifs[i].UuidVector = Interfaces[i].UuidVector;
    ifs[i].SecurityDescriptor = Interfaces[i].SecurityDescriptor;
    if (Interfaces[i].Annotation &&
        !(ifs[i].Annotation = RPCRT4_strdupAtoW((const char *)Interfaces[i].Annotation)))
      status = RPC_S_OUT_OF_MEMORY;
  }

  for (i = 0; status == RPC_S_OK && i < NumEndpoints; i++)
  {
    eps[i].Version = Endpoints[i].Version;
    eps[i].SecurityDescriptor = Endpoints[i].SecurityDescriptor;
    eps[i].Backlog = Endpoints[i].Backlog;
    if ((Endpoints[i].ProtSeq &&
         !(eps[i].ProtSeq = RPCRT4_strdupAtoW((const char *)Endpoints[i].ProtSeq))) ||
        (Endpoints[i].Endpoint &&
         !(eps[i].Endpoint = RPCRT4_strdupAtoW((const char *)Endpoints[i].Endpoint))))
      status = RPC_S_OUT_OF_MEMORY;
  }

  if (status == RPC_S_OK)
    status = RpcServerInterfaceGroupCreateW(ifs, NumIfs, eps, NumEndpoints, IdlePeriod,
                                            IdleCallbackFn, IdleCallbackContext, IfGroup);

  for (i = 0; ifs && i < NumIfs; i++)
    free(ifs[i].Annotation);
  for (i = 0; eps && i < NumEndpoints; i++)
  {
    free(eps[i].ProtSeq);
    free(eps[i].Endpoint);
  }
  free(ifs);
  free(eps);
  return status;
}

/***********************************************************************
 *             RpcServerInterfaceGroupActivate (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupActivate( RPC_INTERFACE_GROUP IfGroup )
{
  RpcInterfaceGroup *group = RPCRT4_get_group(IfGroup);
  RPC_STATUS status = RPC_S_OK;
  unsigned long i;

  TRACE("(%p)\n", IfGroup);

  if (!group)
    return RPC_S_INVALID_ARG;

  EnterCriticalSection(&group_cs);
  if (group->Active)
  {
    LeaveCriticalSection(&group_cs);
    return RPC_S_ALREADY_LISTENING;
  }

  if (!group->EndpointsInUse)
  {
    /* FIXME: an endpoint stays in use after a failed activation or a deactivation; protocol sequences cannot be released */
    for (i = 0; status == RPC_S_OK && i < group->NumEndpoints; i++)
    {
      RpcGroupEndpoint *gep = &group->Endpoints[i];

      if (gep->Endpoint)
        status = RpcServerUseProtseqEpW(gep->ProtSeq, gep->Backlog, gep->Endpoint, gep->SecurityDescriptor);
      else
        status = RpcServerUseProtseqW(gep->ProtSeq, gep->Backlog, gep->SecurityDescriptor);
    }
    if (status != RPC_S_OK)
    {
      LeaveCriticalSection(&group_cs);
      return status;
    }
    group->EndpointsInUse = TRUE;
  }

  /* FIXME: group interfaces can be called over every endpoint of the server, not only over the group's */
  for (i = 0; status == RPC_S_OK && i < group->NumIfs; i++)
  {
    RpcGroupInterface *gif = &group->Ifs[i];
    PRPC_SERVER_INTERFACE If = gif->IfSpec;

    status = RpcServerRegisterIf3(gif->IfSpec, gif->HasMgrTypeUuid ? &gif->MgrTypeUuid : NULL,
                                  gif->MgrEpv ? gif->MgrEpv : If->DefaultManagerEpv,
                                  gif->Flags | RPC_IF_AUTOLISTEN, gif->MaxCalls, gif->MaxRpcSize,
                                  gif->IfCallback, gif->SecurityDescriptor);
    gif->Registered = status == RPC_S_OK;
  }

  if (status == RPC_S_OK)
    status = RpcServerInqBindings(&group->EpBindings);

  for (i = 0; status == RPC_S_OK && i < group->NumIfs; i++)
  {
    RpcGroupInterface *gif = &group->Ifs[i];

    status = RpcEpRegisterW(gif->IfSpec, group->EpBindings, gif->UuidVector, gif->Annotation);
    gif->EpRegistered = status == RPC_S_OK;
  }

  if (status != RPC_S_OK)
    RPCRT4_unregister_group(group, TRUE);
  else
    group->Active = TRUE;
  LeaveCriticalSection(&group_cs);
  return status;
}

/***********************************************************************
 *             RpcServerInterfaceGroupDeactivate (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupDeactivate( RPC_INTERFACE_GROUP IfGroup, unsigned long ForceDeactivation )
{
  RpcInterfaceGroup *group = RPCRT4_get_group(IfGroup);
  RPC_STATUS status = RPC_S_OK;

  TRACE("(%p,%lu)\n", IfGroup, ForceDeactivation);

  if (!group)
    return RPC_S_INVALID_ARG;

  EnterCriticalSection(&group_cs);
  if (group->Active)
  {
    status = RPCRT4_unregister_group(group, ForceDeactivation != FALSE);
    if (status == RPC_S_OK)
      group->Active = FALSE;
  }
  LeaveCriticalSection(&group_cs);
  return status;
}

/***********************************************************************
 *             RpcServerInterfaceGroupClose (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupClose( RPC_INTERFACE_GROUP IfGroup )
{
  RpcInterfaceGroup *group = RPCRT4_get_group(IfGroup);

  TRACE("(%p)\n", IfGroup);

  if (!group)
    return RPC_S_INVALID_ARG;

  EnterCriticalSection(&group_cs);
  if (group->Active)
  {
    RPCRT4_unregister_group(group, TRUE);
    group->Active = FALSE;
  }
  group->Magic = 0;
  LeaveCriticalSection(&group_cs);

  RPCRT4_free_group(group);
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcServerInterfaceGroupInqBindings (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInterfaceGroupInqBindings( RPC_INTERFACE_GROUP IfGroup, RPC_BINDING_VECTOR **BindingVector )
{
  RpcInterfaceGroup *group = RPCRT4_get_group(IfGroup);
  RPC_STATUS status;

  TRACE("(%p,%p)\n", IfGroup, BindingVector);

  if (!group || !BindingVector)
    return RPC_S_INVALID_ARG;

  EnterCriticalSection(&group_cs);
  /* FIXME: the vector holds the bindings of every protocol sequence of the server, not only the group's */
  status = group->Active ? RpcServerInqBindings(BindingVector) : RPC_S_NO_BINDINGS;
  LeaveCriticalSection(&group_cs);
  return status;
}

/***********************************************************************
 *             RpcObjectSetType (RPCRT4.@)
 *
 * PARAMS
 *   ObjUuid  [I] "Object" UUID
 *   TypeUuid [I] "Type" UUID
 *
 * RETURNS
 *   RPC_S_OK                 The call succeeded
 *   RPC_S_INVALID_OBJECT     The provided object (nil) is not valid
 *   RPC_S_ALREADY_REGISTERED The provided object is already registered
 *
 * Maps "Object" UUIDs to "Type" UUIDs.  Passing the nil UUID as the type
 * resets the mapping for the specified object UUID to nil (the default).
 * The nil object is always associated with the nil type and cannot be
 * reassigned.  Servers can support multiple implementations on the same
 * interface by registering different end-point vectors for the different
 * types.  There's no need to call this if a server only supports the nil
 * type, as is typical.
 */
RPC_STATUS WINAPI RpcObjectSetType( UUID* ObjUuid, UUID* TypeUuid )
{
  RpcObjTypeMap *map = RpcObjTypeMaps, *prev = NULL;
  RPC_STATUS dummy;

  TRACE("(ObjUUID == %s, TypeUuid == %s).\n", debugstr_guid(ObjUuid), debugstr_guid(TypeUuid));
  if ((! ObjUuid) || UuidIsNil(ObjUuid, &dummy)) {
    /* nil uuid cannot be remapped */
    return RPC_S_INVALID_OBJECT;
  }

  /* find the mapping for this object if there is one ... */
  while (map) {
    if (! UuidCompare(ObjUuid, &map->Object, &dummy)) break;
    prev = map;
    map = map->next;
  }
  if ((! TypeUuid) || UuidIsNil(TypeUuid, &dummy)) {
    /* ... and drop it from the list */
    if (map) {
      if (prev) 
        prev->next = map->next;
      else
        RpcObjTypeMaps = map->next;
      free(map);
    }
  } else {
    /* ... , fail if we found it ... */
    if (map)
      return RPC_S_ALREADY_REGISTERED;
    /* ... otherwise create a new one and add it in. */
    map = malloc(sizeof(RpcObjTypeMap));
#ifdef __LIBERNT__
    if (!map)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
    map->Object = *ObjUuid;
    map->Type = *TypeUuid;
    map->next = NULL;
    if (prev)
      prev->next = map; /* prev is the last map in the linklist */
    else
      RpcObjTypeMaps = map;
  }

  return RPC_S_OK;
}

struct rpc_server_registered_auth_info
{
    struct list entry;
    USHORT auth_type;
    WCHAR *package_name;
    WCHAR *principal;
    ULONG max_token;
};

static RPC_STATUS find_security_package(ULONG auth_type, SecPkgInfoW **packages_buf, SecPkgInfoW **ret)
{
    SECURITY_STATUS sec_status;
    SecPkgInfoW *packages;
    ULONG package_count;
    ULONG i;

    sec_status = EnumerateSecurityPackagesW(&package_count, &packages);
    if (sec_status != SEC_E_OK)
    {
        ERR("EnumerateSecurityPackagesW failed with error 0x%08lx\n", sec_status);
        return RPC_S_SEC_PKG_ERROR;
    }

    for (i = 0; i < package_count; i++)
        if (packages[i].wRPCID == auth_type)
            break;

    if (i == package_count)
    {
        WARN("unsupported AuthnSvc %lu\n", auth_type);
        FreeContextBuffer(packages);
        return RPC_S_UNKNOWN_AUTHN_SERVICE;
    }

    TRACE("found package %s for service %lu\n", debugstr_w(packages[i].Name), auth_type);
    *packages_buf = packages;
    *ret = packages + i;
    return RPC_S_OK;
}

RPC_STATUS RPCRT4_ServerGetRegisteredAuthInfo(
    USHORT auth_type, CredHandle *cred, TimeStamp *exp, ULONG *max_token)
{
    RPC_STATUS status = RPC_S_UNKNOWN_AUTHN_SERVICE;
    struct rpc_server_registered_auth_info *auth_info;
    SECURITY_STATUS sec_status;

    EnterCriticalSection(&server_auth_info_cs);
    LIST_FOR_EACH_ENTRY(auth_info, &server_registered_auth_info, struct rpc_server_registered_auth_info, entry)
    {
        if (auth_info->auth_type == auth_type)
        {
            sec_status = AcquireCredentialsHandleW((SEC_WCHAR *)auth_info->principal, auth_info->package_name,
                                                   SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL,
                                                   cred, exp);
            if (sec_status != SEC_E_OK)
            {
                status = RPC_S_SEC_PKG_ERROR;
                break;
            }

            *max_token = auth_info->max_token;
            status = RPC_S_OK;
            break;
        }
    }
    LeaveCriticalSection(&server_auth_info_cs);

    return status;
}

void RPCRT4_ServerFreeAllRegisteredAuthInfo(void)
{
    struct rpc_server_registered_auth_info *auth_info, *cursor2;

    EnterCriticalSection(&server_auth_info_cs);
    LIST_FOR_EACH_ENTRY_SAFE(auth_info, cursor2, &server_registered_auth_info, struct rpc_server_registered_auth_info, entry)
    {
        free(auth_info->package_name);
        free(auth_info->principal);
        free(auth_info);
    }
    LeaveCriticalSection(&server_auth_info_cs);
    DeleteCriticalSection(&server_auth_info_cs);
}

/***********************************************************************
 *             RpcServerRegisterAuthInfoA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterAuthInfoA( RPC_CSTR ServerPrincName, ULONG AuthnSvc, RPC_AUTH_KEY_RETRIEVAL_FN GetKeyFn,
                            LPVOID Arg )
{
    WCHAR *principal_name = NULL;
    RPC_STATUS status;

    TRACE("(%s,%lu,%p,%p)\n", ServerPrincName, AuthnSvc, GetKeyFn, Arg);

    if(ServerPrincName && !(principal_name = RPCRT4_strdupAtoW((const char*)ServerPrincName)))
        return RPC_S_OUT_OF_RESOURCES;

    status = RpcServerRegisterAuthInfoW(principal_name, AuthnSvc, GetKeyFn, Arg);

    free(principal_name);
    return status;
}

/***********************************************************************
 *             RpcServerRegisterAuthInfoW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerRegisterAuthInfoW( RPC_WSTR ServerPrincName, ULONG AuthnSvc, RPC_AUTH_KEY_RETRIEVAL_FN GetKeyFn,
                            LPVOID Arg )
{
    struct rpc_server_registered_auth_info *auth_info;
    SecPkgInfoW *packages, *package;
    WCHAR *package_name;
    ULONG max_token;
    RPC_STATUS status;

    TRACE("(%s,%lu,%p,%p)\n", debugstr_w(ServerPrincName), AuthnSvc, GetKeyFn, Arg);

    status = find_security_package(AuthnSvc, &packages, &package);
    if (status != RPC_S_OK)
        return status;

    package_name = wcsdup(package->Name);
    max_token = package->cbMaxToken;
    FreeContextBuffer(packages);
    if (!package_name)
        return RPC_S_OUT_OF_RESOURCES;

    auth_info = calloc(1, sizeof(*auth_info));
    if (!auth_info) {
        free(package_name);
        return RPC_S_OUT_OF_RESOURCES;
    }

    if (ServerPrincName && !(auth_info->principal = wcsdup(ServerPrincName))) {
        free(package_name);
        free(auth_info);
        return RPC_S_OUT_OF_RESOURCES;
    }

    auth_info->auth_type = AuthnSvc;
    auth_info->package_name = package_name;
    auth_info->max_token = max_token;

    EnterCriticalSection(&server_auth_info_cs);
    list_add_tail(&server_registered_auth_info, &auth_info->entry);
    LeaveCriticalSection(&server_auth_info_cs);

    return RPC_S_OK;
}

/******************************************************************************
 * RpcServerInqDefaultPrincNameA   (rpcrt4.@)
 */
RPC_STATUS RPC_ENTRY RpcServerInqDefaultPrincNameA(ULONG AuthnSvc, RPC_CSTR *PrincName)
{
    RPC_STATUS ret;
    RPC_WSTR principalW;

    TRACE("%lu, %p\n", AuthnSvc, PrincName);

    if ((ret = RpcServerInqDefaultPrincNameW( AuthnSvc, &principalW )) == RPC_S_OK)
    {
        if (!(*PrincName = (RPC_CSTR)RPCRT4_strdupWtoA( principalW ))) return RPC_S_OUT_OF_MEMORY;
        RpcStringFreeW( &principalW );
    }
    return ret;
}

/******************************************************************************
 * RpcServerInqDefaultPrincNameW   (rpcrt4.@)
 */
RPC_STATUS RPC_ENTRY RpcServerInqDefaultPrincNameW(ULONG AuthnSvc, RPC_WSTR *PrincName)
{
    ULONG len = 0;

    FIXME("%lu, %p\n", AuthnSvc, PrincName);

    if (AuthnSvc != RPC_C_AUTHN_WINNT) return RPC_S_UNKNOWN_AUTHN_SERVICE;

    GetUserNameExW( NameSamCompatible, NULL, &len );
    if (GetLastError() != ERROR_MORE_DATA) return RPC_S_INTERNAL_ERROR;

    if (!(*PrincName = malloc(len * sizeof(WCHAR))))
        return RPC_S_OUT_OF_MEMORY;

    GetUserNameExW( NameSamCompatible, *PrincName, &len );
    return RPC_S_OK;
}

/***********************************************************************
 *             RpcServerListen (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerListen( UINT MinimumCallThreads, UINT MaxCalls, UINT DontWait )
{
  RPC_STATUS status = RPC_S_OK;

  TRACE("(%u,%u,%u)\n", MinimumCallThreads, MaxCalls, DontWait);

  if (list_empty(&protseqs))
    return RPC_S_NO_PROTSEQS_REGISTERED;

  status = RPCRT4_start_listen(FALSE);

  if (DontWait || (status != RPC_S_OK)) return status;

  return RpcMgmtWaitServerListen();
}

/***********************************************************************
 *             RpcMgmtServerWaitListen (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtWaitServerListen( void )
{
  RpcServerProtseq *protseq;
  HANDLE event, wait_thread;

  TRACE("()\n");

  EnterCriticalSection(&listen_cs);
  event = listen_done_event;
  LeaveCriticalSection(&listen_cs);

  if (!event)
      return RPC_S_NOT_LISTENING;

  TRACE( "waiting for server calls to finish\n" );
  WaitForSingleObject( event, INFINITE );
  TRACE( "done waiting\n" );

#ifdef __LIBERNT__
  do
  {
      wait_thread = NULL;
      EnterCriticalSection(&server_cs);
      EnterCriticalSection(&listen_cs);
      if (!listen_count)
      {
          LIST_FOR_EACH_ENTRY(protseq, &protseqs, RpcServerProtseq, entry)
          {
              if ((wait_thread = protseq->server_thread))
              {
                  protseq->server_thread = NULL;
                  break;
              }
          }
      }
      if (!wait_thread && listen_done_event == event)
      {
          listen_done_event = NULL;
          CloseHandle( event );
      }
      LeaveCriticalSection(&listen_cs);
      LeaveCriticalSection(&server_cs);
      if (wait_thread)
      {
          TRACE("waiting for thread %lu\n", GetThreadId(wait_thread));
          WaitForSingleObject(wait_thread, INFINITE);
          CloseHandle(wait_thread);
      }
  } while (wait_thread);
#else
  EnterCriticalSection(&listen_cs);
  /* wait for server threads to finish */
  while(1)
  {
      if (listen_count)
          break;

      wait_thread = NULL;
      EnterCriticalSection(&server_cs);
      LIST_FOR_EACH_ENTRY(protseq, &protseqs, RpcServerProtseq, entry)
      {
          if ((wait_thread = protseq->server_thread))
          {
              protseq->server_thread = NULL;
              break;
          }
      }
      LeaveCriticalSection(&server_cs);
      if (!wait_thread)
          break;

      TRACE("waiting for thread %lu\n", GetThreadId(wait_thread));
      LeaveCriticalSection(&listen_cs);
      WaitForSingleObject(wait_thread, INFINITE);
      CloseHandle(wait_thread);
      EnterCriticalSection(&listen_cs);
  }
  if (listen_done_event == event)
  {
      listen_done_event = NULL;
      CloseHandle( event );
  }
  LeaveCriticalSection(&listen_cs);
#endif
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcMgmtStopServerListening (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtStopServerListening ( RPC_BINDING_HANDLE Binding )
{
  TRACE("(Binding == (RPC_BINDING_HANDLE)^%p)\n", Binding);

  if (Binding) {
    FIXME("client-side invocation not implemented.\n");
    return RPC_S_WRONG_KIND_OF_BINDING;
  }
  
  return RPCRT4_stop_listen(FALSE);
}

/***********************************************************************
 *             RpcMgmtEnableIdleCleanup (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtEnableIdleCleanup(void)
{
    FIXME("(): stub\n");
    return RPC_S_OK;
}

/***********************************************************************
 *             I_RpcServerStartListening (RPCRT4.@)
 */
RPC_STATUS WINAPI I_RpcServerStartListening( HWND hWnd )
{
  FIXME( "(%p): stub\n", hWnd );

  return RPC_S_OK;
}

/***********************************************************************
 *             I_RpcServerStopListening (RPCRT4.@)
 */
RPC_STATUS WINAPI I_RpcServerStopListening( void )
{
  FIXME( "(): stub\n" );

  return RPC_S_OK;
}

/***********************************************************************
 *             I_RpcWindowProc (RPCRT4.@)
 */
UINT WINAPI I_RpcWindowProc( void *hWnd, UINT Message, UINT wParam, ULONG lParam )
{
  FIXME( "(%p,%08x,%08x,%08lx): stub\n", hWnd, Message, wParam, lParam );

  return 0;
}

/***********************************************************************
 *             RpcMgmtInqIfIds (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtInqIfIds(RPC_BINDING_HANDLE Binding, RPC_IF_ID_VECTOR **IfIdVector)
{
  FIXME("(%p,%p): stub\n", Binding, IfIdVector);
  return RPC_S_INVALID_BINDING;
}

/***********************************************************************
 *             RpcMgmtInqStats (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtInqStats(RPC_BINDING_HANDLE Binding, RPC_STATS_VECTOR **Statistics)
{
  RPC_STATS_VECTOR *stats;

  FIXME("(%p,%p)\n", Binding, Statistics);

  if ((stats = malloc(sizeof(RPC_STATS_VECTOR))))
  {
    stats->Count = 1;
    stats->Stats[0] = 0;
    *Statistics = stats;
    return RPC_S_OK;
  }
  return RPC_S_OUT_OF_RESOURCES;
}

/***********************************************************************
 *             RpcMgmtStatsVectorFree (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtStatsVectorFree(RPC_STATS_VECTOR **StatsVector)
{
  FIXME("(%p)\n", StatsVector);

  if (StatsVector)
  {
    free(*StatsVector);
    *StatsVector = NULL;
  }
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcMgmtEpEltInqBegin (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtEpEltInqBegin(RPC_BINDING_HANDLE Binding, ULONG InquiryType,
    RPC_IF_ID *IfId, ULONG VersOption, UUID *ObjectUuid, RPC_EP_INQ_HANDLE* InquiryContext)
{
  FIXME("(%p,%lu,%p,%lu,%p,%p): stub\n",
        Binding, InquiryType, IfId, VersOption, ObjectUuid, InquiryContext);
  return RPC_S_INVALID_BINDING;
}

#ifdef __LIBERNT__
static RPC_STATUS mgmt_is_server_listening(RPC_BINDING_HANDLE Binding)
{
  static const RPC_CLIENT_INTERFACE mgmt_client_if =
  {
    sizeof(RPC_CLIENT_INTERFACE),
    {{0xafa8bd80, 0x7d8a, 0x11c9, {0xbe, 0xf4, 0x08, 0x00, 0x2b, 0x10, 0x29, 0x89}}, {1, 0}},
    {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}},
  };
  RPC_MESSAGE msg;
  RPC_STATUS status;
  ULONG reply[2];

  memset(&msg, 0, sizeof(msg));
  msg.Handle = Binding;
  msg.RpcInterfaceInformation = (void *)&mgmt_client_if;
  msg.ProcNum = MGMT_IS_SERVER_LISTENING_OPNUM;
  status = I_RpcGetBuffer(&msg);
  if (status != RPC_S_OK)
    return status;

  status = I_RpcSendReceive(&msg);
  if (status == RPC_S_OK)
  {
    if (msg.BufferLength < sizeof(reply))
      status = RPC_X_BAD_STUB_DATA;
    else
    {
      memcpy(reply, msg.Buffer, sizeof(reply));
      if (reply[1] != RPC_S_OK)
        status = reply[1];
      else if (!reply[0])
        status = RPC_S_NOT_LISTENING;
    }
  }
  I_RpcFreeBuffer(&msg);
  return status;
}
#endif

/***********************************************************************
 *             RpcMgmtIsServerListening (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtIsServerListening(RPC_BINDING_HANDLE Binding)
{
  RPC_STATUS status = RPC_S_NOT_LISTENING;

  TRACE("(%p)\n", Binding);

  if (Binding) {
    RpcBinding *rpc_binding = (RpcBinding*)Binding;
    status = RPCRT4_IsServerListening(rpc_binding->Protseq, rpc_binding->Endpoint);
#ifdef __LIBERNT__
    if (status == RPC_S_OK)
      status = mgmt_is_server_listening(Binding);
#endif
  }else {
    EnterCriticalSection(&listen_cs);
    if (listen_done_event && std_listen) status = RPC_S_OK;
    LeaveCriticalSection(&listen_cs);
  }

  return status;
}

/***********************************************************************
 *             RpcMgmtSetAuthorizationFn (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtSetAuthorizationFn(RPC_MGMT_AUTHORIZATION_FN fn)
{
  FIXME("(%p): stub\n", fn);
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcMgmtSetServerStackSize (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcMgmtSetServerStackSize(ULONG ThreadStackSize)
{
#ifdef __LIBERNT__
  TP_POOL_STACK_INFORMATION stack;
  RPC_STATUS status = RPC_S_OK;

  TRACE("(0x%lx)\n", ThreadStackSize);

  EnterCriticalSection(&server_cs);
  if (!server_pool)
    server_pool = CreateThreadpool(NULL);
  if (!server_pool || !QueryThreadpoolStackInformation(server_pool, &stack))
  {
    status = RPC_S_OUT_OF_RESOURCES;
  }
  else
  {
    stack.StackCommit = ThreadStackSize;
    if (stack.StackReserve < stack.StackCommit)
      stack.StackReserve = stack.StackCommit;
    if (!SetThreadpoolStackInformation(server_pool, &stack))
      status = RPC_S_OUT_OF_RESOURCES;
  }
  LeaveCriticalSection(&server_cs);
  return status;
#else
  FIXME("(0x%lx): stub\n", ThreadStackSize);
  return RPC_S_OK;
#endif
}

/***********************************************************************
 *             I_RpcGetCurrentCallHandle (RPCRT4.@)
 */
RPC_BINDING_HANDLE WINAPI I_RpcGetCurrentCallHandle(void)
{
    TRACE("\n");
    return RPCRT4_GetThreadCurrentCallHandle();
}

#ifdef __LIBERNT__
#ifndef RPC_PROTSEQ_TCP
#define RPC_PROTSEQ_TCP  0x1
#define RPC_PROTSEQ_NMP  0x2
#define RPC_PROTSEQ_LRPC 0x3
#define RPC_PROTSEQ_HTTP 0x4
#endif

static RPC_OBJECT_INQ_FN *object_inq_fn;

/***********************************************************************
 *             RpcObjectSetInqFn (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcObjectSetInqFn( RPC_OBJECT_INQ_FN *InquiryFn )
{
  TRACE("(%p)\n", InquiryFn);
  EnterCriticalSection(&server_cs);
  object_inq_fn = InquiryFn;
  LeaveCriticalSection(&server_cs);
  return RPC_S_OK;
}

/***********************************************************************
 *             RpcObjectInqType (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcObjectInqType( UUID *ObjUuid, UUID *TypeUuid )
{
  RPC_OBJECT_INQ_FN *inq_fn;
  RpcObjTypeMap *map;
  RPC_STATUS status;

  TRACE("(%s, %p)\n", debugstr_guid(ObjUuid), TypeUuid);

  if (!ObjUuid || UuidIsNil(ObjUuid, &status))
  {
    if (TypeUuid) *TypeUuid = uuid_nil;
    return RPC_S_OK;
  }

  EnterCriticalSection(&server_cs);
  map = LookupObjTypeMap(ObjUuid);
  if (map && TypeUuid) *TypeUuid = map->Type;
  inq_fn = object_inq_fn;
  LeaveCriticalSection(&server_cs);
  if (map) return RPC_S_OK;

  if (!inq_fn) return RPC_S_OBJECT_NOT_FOUND;
  status = RPC_S_OK;
  if (TypeUuid)
    inq_fn(ObjUuid, TypeUuid, &status);
  else
  {
    UUID type;
    inq_fn(ObjUuid, &type, &status);
  }
  return status;
}

/***********************************************************************
 *             RpcServerInqIf (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInqIf( RPC_IF_HANDLE IfSpec, UUID *MgrTypeUuid, RPC_MGR_EPV **MgrEpv )
{
  RPC_SERVER_INTERFACE *If = IfSpec;
  RpcServerInterface *cif;
  BOOL found_if = FALSE;
  RPC_STATUS status = RPC_S_UNKNOWN_IF;
  UUID *type = MgrTypeUuid ? MgrTypeUuid : &uuid_nil;

  TRACE("(%p, %s, %p)\n", IfSpec, debugstr_guid(MgrTypeUuid), MgrEpv);

  if (!If) return RPC_S_UNKNOWN_IF;
  if (!MgrEpv) return RPC_S_INVALID_ARG;

  EnterCriticalSection(&server_cs);
  LIST_FOR_EACH_ENTRY(cif, &server_interfaces, RpcServerInterface, entry)
  {
    if (memcmp(&If->InterfaceId, &cif->If->InterfaceId, sizeof(RPC_SYNTAX_IDENTIFIER))) continue;
    found_if = TRUE;
    if (UuidEqual(type, &cif->MgrTypeUuid, &status))
    {
      *MgrEpv = cif->MgrEpv ? cif->MgrEpv : If->DefaultManagerEpv;
      LeaveCriticalSection(&server_cs);
      return RPC_S_OK;
    }
  }
  LeaveCriticalSection(&server_cs);
  return found_if ? RPC_S_UNKNOWN_MGR_TYPE : RPC_S_UNKNOWN_IF;
}

static RPC_STATUS use_all_protseqs( UINT MaxCalls, void *SecurityDescriptor, PRPC_POLICY Policy )
{
  RPC_PROTSEQ_VECTORW *protseqs;
  RPC_STATUS status, last = RPC_S_OK;
  BOOL used = FALSE;
  unsigned int i;

  if ((status = RpcNetworkInqProtseqsW(&protseqs))) return status;
  for (i = 0; i < protseqs->Count; i++)
  {
    if (!_wcsnicmp(protseqs->Protseq[i], L"ncacn_at_dsp", 12) || !_wcsnicmp(protseqs->Protseq[i], L"ncacn_http", 10))
      continue;
    if (Policy)
      status = RpcServerUseProtseqExW(protseqs->Protseq[i], MaxCalls, SecurityDescriptor, Policy);
    else
      status = RpcServerUseProtseqW(protseqs->Protseq[i], MaxCalls, SecurityDescriptor);
    if (status == RPC_S_OK) used = TRUE;
    else if (status == ERROR_INVALID_SECURITY_DESCR || status == RPC_S_OUT_OF_MEMORY || status == RPC_S_OUT_OF_RESOURCES)
    {
      RpcProtseqVectorFreeW(&protseqs);
      return status;
    }
    else last = status;
  }
  RpcProtseqVectorFreeW(&protseqs);
  return used ? RPC_S_OK : last;
}

/***********************************************************************
 *             RpcServerUseAllProtseqs (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseAllProtseqs( UINT MaxCalls, void *SecurityDescriptor )
{
  TRACE("(%u, %p)\n", MaxCalls, SecurityDescriptor);
  return use_all_protseqs(MaxCalls, SecurityDescriptor, NULL);
}

/***********************************************************************
 *             RpcServerUseAllProtseqsEx (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseAllProtseqsEx( UINT MaxCalls, void *SecurityDescriptor, PRPC_POLICY Policy )
{
  TRACE("(%u, %p, %p)\n", MaxCalls, SecurityDescriptor, Policy);
  if (!Policy) return RPC_S_INVALID_ARG;
  if (Policy->Length < sizeof(RPC_POLICY)) return RPC_S_INVALID_BOUND;
  return use_all_protseqs(MaxCalls, SecurityDescriptor, Policy);
}

/***********************************************************************
 *             RpcServerUseProtseqExW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqExW( RPC_WSTR Protseq, UINT MaxCalls, void *SecurityDescriptor, PRPC_POLICY Policy )
{
  TRACE("(%s, %u, %p, %p)\n", debugstr_w(Protseq), MaxCalls, SecurityDescriptor, Policy);
  if (!Protseq || !Policy) return RPC_S_INVALID_ARG;
  return RpcServerUseProtseqEpExW(Protseq, MaxCalls, NULL, SecurityDescriptor, Policy);
}

/***********************************************************************
 *             RpcServerUseProtseqExA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqExA( RPC_CSTR Protseq, UINT MaxCalls, void *SecurityDescriptor, PRPC_POLICY Policy )
{
  TRACE("(%s, %u, %p, %p)\n", debugstr_a((const char *)Protseq), MaxCalls, SecurityDescriptor, Policy);
  if (!Protseq || !Policy) return RPC_S_INVALID_ARG;
  return RpcServerUseProtseqEpExA(Protseq, MaxCalls, NULL, SecurityDescriptor, Policy);
}

static RPC_STATUS use_if_protseqs( const char *protseq, UINT MaxCalls, RPC_IF_HANDLE IfSpec,
                                   void *SecurityDescriptor, PRPC_POLICY Policy )
{
  RPC_SERVER_INTERFACE *If = IfSpec;
  RPC_STATUS status, last = RPC_S_PROTSEQ_NOT_SUPPORTED;
  BOOL used = FALSE;
  unsigned int i;

  if (!If) return RPC_S_INVALID_ARG;
  for (i = 0; i < If->RpcProtseqEndpointCount; i++)
  {
    RPC_PROTSEQ_ENDPOINT *ep = &If->RpcProtseqEndpoint[i];

    if (protseq && _stricmp((const char *)ep->RpcProtocolSequence, protseq)) continue;
    if (!protseq)
    {
      RpcServerProtseq *ps;
      BOOL registered;

      if (RPCRT4_get_or_create_serverprotseq(MaxCalls, (const char *)ep->RpcProtocolSequence, &ps) != RPC_S_OK)
        continue;
      EnterCriticalSection(&ps->cs);
      registered = RPCRT4_protseq_is_endpoint_registered(ps, (const char *)ep->Endpoint);
      LeaveCriticalSection(&ps->cs);
      if (registered) continue;
    }
    if (Policy)
      status = RpcServerUseProtseqEpExA(ep->RpcProtocolSequence, MaxCalls, ep->Endpoint, SecurityDescriptor, Policy);
    else
      status = RpcServerUseProtseqEpA(ep->RpcProtocolSequence, MaxCalls, ep->Endpoint, SecurityDescriptor);
    if (status == RPC_S_OK) used = TRUE;
    else if (protseq) return status;
    else last = status;
  }
  if (used) return RPC_S_OK;
  if (!protseq) return RPC_S_NO_PROTSEQS;
  return last;
}

/***********************************************************************
 *             RpcServerUseProtseqIfA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqIfA( RPC_CSTR Protseq, UINT MaxCalls, RPC_IF_HANDLE IfSpec, void *SecurityDescriptor )
{
  TRACE("(%s, %u, %p, %p)\n", debugstr_a((const char *)Protseq), MaxCalls, IfSpec, SecurityDescriptor);
  if (!Protseq) return RPC_S_INVALID_ARG;
  return use_if_protseqs((const char *)Protseq, MaxCalls, IfSpec, SecurityDescriptor, NULL);
}

/***********************************************************************
 *             RpcServerUseProtseqIfExA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqIfExA( RPC_CSTR Protseq, UINT MaxCalls, RPC_IF_HANDLE IfSpec,
                                            void *SecurityDescriptor, PRPC_POLICY Policy )
{
  TRACE("(%s, %u, %p, %p, %p)\n", debugstr_a((const char *)Protseq), MaxCalls, IfSpec, SecurityDescriptor, Policy);
  if (!Protseq || !Policy) return RPC_S_INVALID_ARG;
  if (Policy->Length < sizeof(RPC_POLICY)) return RPC_S_INVALID_BOUND;
  return use_if_protseqs((const char *)Protseq, MaxCalls, IfSpec, SecurityDescriptor, Policy);
}

/***********************************************************************
 *             RpcServerUseProtseqIfW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqIfW( RPC_WSTR Protseq, UINT MaxCalls, RPC_IF_HANDLE IfSpec, void *SecurityDescriptor )
{
  RPC_STATUS status;
  char *protseq;

  TRACE("(%s, %u, %p, %p)\n", debugstr_w(Protseq), MaxCalls, IfSpec, SecurityDescriptor);
  if (!Protseq) return RPC_S_INVALID_ARG;
  if (!(protseq = RPCRT4_strdupWtoA(Protseq))) return RPC_S_OUT_OF_MEMORY;
  status = use_if_protseqs(protseq, MaxCalls, IfSpec, SecurityDescriptor, NULL);
  free(protseq);
  return status;
}

/***********************************************************************
 *             RpcServerUseProtseqIfExW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseProtseqIfExW( RPC_WSTR Protseq, UINT MaxCalls, RPC_IF_HANDLE IfSpec,
                                            void *SecurityDescriptor, PRPC_POLICY Policy )
{
  RPC_STATUS status;
  char *protseq;

  TRACE("(%s, %u, %p, %p, %p)\n", debugstr_w(Protseq), MaxCalls, IfSpec, SecurityDescriptor, Policy);
  if (!Protseq || !Policy) return RPC_S_INVALID_ARG;
  if (Policy->Length < sizeof(RPC_POLICY)) return RPC_S_INVALID_BOUND;
  if (!(protseq = RPCRT4_strdupWtoA(Protseq))) return RPC_S_OUT_OF_MEMORY;
  status = use_if_protseqs(protseq, MaxCalls, IfSpec, SecurityDescriptor, Policy);
  free(protseq);
  return status;
}

/***********************************************************************
 *             RpcServerUseAllProtseqsIf (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseAllProtseqsIf( UINT MaxCalls, RPC_IF_HANDLE IfSpec, void *SecurityDescriptor )
{
  TRACE("(%u, %p, %p)\n", MaxCalls, IfSpec, SecurityDescriptor);
  return use_if_protseqs(NULL, MaxCalls, IfSpec, SecurityDescriptor, NULL);
}

/***********************************************************************
 *             RpcServerUseAllProtseqsIfEx (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerUseAllProtseqsIfEx( UINT MaxCalls, RPC_IF_HANDLE IfSpec, void *SecurityDescriptor, PRPC_POLICY Policy )
{
  TRACE("(%u, %p, %p, %p)\n", MaxCalls, IfSpec, SecurityDescriptor, Policy);
  if (!Policy) return RPC_S_INVALID_ARG;
  if (Policy->Length < sizeof(RPC_POLICY)) return RPC_S_INVALID_BOUND;
  return use_if_protseqs(NULL, MaxCalls, IfSpec, SecurityDescriptor, Policy);
}

/***********************************************************************
 *             RpcIfIdVectorFree (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcIfIdVectorFree( RPC_IF_ID_VECTOR **IfIdVector )
{
  ULONG i;

  TRACE("(%p)\n", IfIdVector);
  if (!IfIdVector) return RPC_S_INVALID_ARG;
  if (!*IfIdVector) return RPC_S_OK;
  for (i = 0; i < (*IfIdVector)->Count; i++)
    free((*IfIdVector)->IfId[i]);
  free(*IfIdVector);
  *IfIdVector = NULL;
  return RPC_S_OK;
}

static RpcBinding *current_server_binding( RPC_BINDING_HANDLE Binding )
{
  RpcBinding *bind = Binding ? Binding : I_RpcGetCurrentCallHandle();

  if (!bind || !bind->server) return NULL;
  return bind;
}

/***********************************************************************
 *             RpcServerTestCancel (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerTestCancel( RPC_BINDING_HANDLE BindingHandle )
{
  TRACE("(%p)\n", BindingHandle);
  if (!BindingHandle && !I_RpcGetCurrentCallHandle()) return RPC_S_NO_CALL_ACTIVE;
  if (!current_server_binding(BindingHandle)) return RPC_S_INVALID_BINDING;
  /* TODO: deliver client cancel requests (orphaned and cancel PDUs) to the server call */
  return RPC_S_CALL_IN_PROGRESS;
}

/***********************************************************************
 *             RpcTestCancel (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcTestCancel( void )
{
  TRACE("\n");
  if (!I_RpcGetCurrentCallHandle()) return RPC_S_NO_CALL_ACTIVE;
  return RPC_S_CALL_IN_PROGRESS;
}


static RPC_STATUS copy_principal( const WCHAR *name, BOOL unicode, ULONG *length, void *buffer )
{
  ULONG needed;

  if (!name) name = L"";
  needed = unicode ? (lstrlenW(name) + 1) * sizeof(WCHAR) : WideCharToMultiByte(CP_ACP, 0, name, -1, NULL, 0, NULL, NULL);
  if (!buffer || *length < needed)
  {
    *length = needed;
    return ERROR_MORE_DATA;
  }
  if (unicode) memcpy(buffer, name, needed);
  else WideCharToMultiByte(CP_ACP, 0, name, -1, buffer, needed, NULL, NULL);
  *length = needed;
  return RPC_S_OK;
}

static unsigned long protseq_id( const char *name )
{
  if (!name) return 0;
  if (!_stricmp(name, "ncacn_ip_tcp")) return RPC_PROTSEQ_TCP;
  if (!_stricmp(name, "ncacn_np")) return RPC_PROTSEQ_NMP;
  if (!_stricmp(name, "ncalrpc")) return RPC_PROTSEQ_LRPC;
  if (!_stricmp(name, "ncacn_http")) return RPC_PROTSEQ_HTTP;
  return 0;
}

static RPC_STATUS inq_call_attributes( RPC_BINDING_HANDLE ClientBinding, void *attributes, BOOL unicode )
{
  RPC_CALL_ATTRIBUTES_V2_W *attr = attributes;
  RpcBinding *bind;
  RPC_WSTR server_name = NULL, client_name = NULL;
  ULONG level = 0, service = 0;
  RPC_AUTHZ_HANDLE privs = NULL;
  RPC_STATUS status, result = RPC_S_OK;
  BOOL lrpc;

  if (!attr) return RPC_S_INVALID_ARG;
  if (attr->Version < 1 || attr->Version > 3) return RPC_S_INVALID_ARG;
  if (((attr->Flags & RPC_QUERY_SERVER_PRINCIPAL_NAME) && !attr->ServerPrincipalName && attr->ServerPrincipalNameBufferLength) ||
      ((attr->Flags & RPC_QUERY_CLIENT_PRINCIPAL_NAME) && !attr->ClientPrincipalName && attr->ClientPrincipalNameBufferLength))
    return RPC_S_INVALID_ARG;
  if (attr->Version >= 3 && (attr->Flags & RPC_QUERY_CLIENT_ID) &&
      !((RPC_CALL_ATTRIBUTES_V3_W *)attr)->ClientIdentifier && ((RPC_CALL_ATTRIBUTES_V3_W *)attr)->ClientIdentifierBufferLength)
    return RPC_S_INVALID_ARG;
  if (!ClientBinding && !I_RpcGetCurrentCallHandle()) return RPC_S_NO_CALL_ACTIVE;
  if (!(bind = current_server_binding(ClientBinding)) || !bind->FromConn) return RPC_S_INVALID_BINDING;
  lrpc = bind->Protseq && !strcmp(bind->Protseq, "ncalrpc");
  if (lrpc && (attr->Flags & RPC_QUERY_CALL_LOCAL_ADDRESS)) return RPC_S_CANNOT_SUPPORT;

  status = rpcrt4_conn_inquire_auth_client(bind->FromConn, &privs,
                                           (attr->Flags & RPC_QUERY_SERVER_PRINCIPAL_NAME) ? &server_name : NULL,
                                           &level, &service, NULL, 0);
  if (status == RPC_S_BINDING_HAS_NO_AUTH)
  {
    level = lrpc ? RPC_C_AUTHN_LEVEL_PKT_PRIVACY : RPC_C_AUTHN_LEVEL_NONE;
    service = lrpc ? RPC_C_AUTHN_WINNT : RPC_C_AUTHN_NONE;
    privs = NULL;
  }
  else if (status != RPC_S_OK)
    return status;
  client_name = privs;

  attr->AuthenticationLevel = level;
  attr->AuthenticationService = service;
  attr->NullSession = FALSE;

  if ((attr->Flags & RPC_QUERY_SERVER_PRINCIPAL_NAME) && lrpc)
    attr->ServerPrincipalNameBufferLength = 0;
  else if (attr->Flags & RPC_QUERY_SERVER_PRINCIPAL_NAME)
  {
    if (copy_principal(server_name, unicode, &attr->ServerPrincipalNameBufferLength, attr->ServerPrincipalName))
      result = ERROR_MORE_DATA;
  }
  if (attr->Flags & RPC_QUERY_CLIENT_PRINCIPAL_NAME)
  {
    if (copy_principal(client_name, unicode, &attr->ClientPrincipalNameBufferLength, attr->ClientPrincipalName))
      result = ERROR_MORE_DATA;
  }
  RpcStringFreeW(&server_name);

  if (attr->Version >= 2)
  {
    ULONG pid = 0;
    unsigned long protseq = protseq_id(bind->Protseq);

    attr->KernelModeCaller = FALSE;
    attr->ProtocolSequence = protseq;
    if (attr->Flags & RPC_QUERY_IS_CLIENT_LOCAL)
      attr->IsClientLocal = protseq == RPC_PROTSEQ_LRPC ? rcclLocal : rcclClientUnknownLocality;
    if (attr->Flags & RPC_QUERY_CLIENT_PID)
      attr->ClientPID = I_RpcBindingInqLocalClientPID(bind, &pid) == RPC_S_OK ? ULongToHandle(pid) : NULL;
    attr->CallStatus = 0;
    attr->CallType = rctNormal;
    attr->CallLocalAddress = NULL;
    attr->OpNum = 0;
    attr->InterfaceUuid = bind->FromConn->ActiveInterface.SyntaxGUID;
    /* FIXME: CallLocalAddress, OpNum and the V3 client ID are not tracked by the server call */
  }
  return result;
}

/***********************************************************************
 *             RpcServerInqCallAttributesW (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInqCallAttributesW( RPC_BINDING_HANDLE ClientBinding, void *RpcCallAttributes )
{
  TRACE("(%p, %p)\n", ClientBinding, RpcCallAttributes);
  return inq_call_attributes(ClientBinding, RpcCallAttributes, TRUE);
}

/***********************************************************************
 *             RpcServerInqCallAttributesA (RPCRT4.@)
 */
RPC_STATUS WINAPI RpcServerInqCallAttributesA( RPC_BINDING_HANDLE ClientBinding, void *RpcCallAttributes )
{
  TRACE("(%p, %p)\n", ClientBinding, RpcCallAttributes);
  return inq_call_attributes(ClientBinding, RpcCallAttributes, FALSE);
}
#endif
