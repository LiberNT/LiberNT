/*
 * PROJECT:     LiberNT Web Services
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Channels whose transport the application provides
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <assert.h>

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "rpc.h"
#include "webservices.h"

#include "wine/debug.h"
#include "wine/list.h"
#include "webservices_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(webservices);

struct custom_channel
{
    WS_CUSTOM_CHANNEL_CALLBACKS callbacks;
    void                       *instance;
    WS_CHANNEL_TYPE             type;
    WS_TRANSFER_MODE            transfer_mode;
    WS_PROTECTION_LEVEL         protection_level;
    WS_ENVELOPE_VERSION         env_version;
    WS_ADDRESSING_VERSION       addr_version;
};

static HRESULT cache_properties( struct custom_channel *custom, WS_ERROR *error )
{
    WS_GET_CHANNEL_PROPERTY_CALLBACK get = custom->callbacks.getChannelPropertyCallback;
    HRESULT hr;

    if ((hr = get( custom->instance, WS_CHANNEL_PROPERTY_TRANSFER_MODE, &custom->transfer_mode,
                   sizeof(custom->transfer_mode), error )) != S_OK) return hr;
    if ((hr = get( custom->instance, WS_CHANNEL_PROPERTY_PROTECTION_LEVEL, &custom->protection_level,
                   sizeof(custom->protection_level), error )) != S_OK) return hr;
    if (custom->protection_level < WS_PROTECTION_LEVEL_NONE ||
        custom->protection_level > WS_PROTECTION_LEVEL_SIGN_AND_ENCRYPT) return E_INVALIDARG;
    if ((hr = get( custom->instance, WS_CHANNEL_PROPERTY_ENVELOPE_VERSION, &custom->env_version,
                   sizeof(custom->env_version), error )) != S_OK) return hr;
    return get( custom->instance, WS_CHANNEL_PROPERTY_ADDRESSING_VERSION, &custom->addr_version,
                sizeof(custom->addr_version), error );
}

HRESULT custom_channel_create( WS_CHANNEL_TYPE type, const WS_CHANNEL_PROPERTY *props, ULONG count,
                               struct custom_listener *listener, struct custom_channel **ret, WS_ERROR *error )
{
    const WS_CHANNEL_PROPERTY *callbacks = NULL, *params = NULL;
    struct custom_channel *custom;
    BOOL unknown = FALSE;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < count; i++)
    {
        if (props[i].id == WS_CHANNEL_PROPERTY_CUSTOM_CHANNEL_CALLBACKS) callbacks = &props[i];
        else if (props[i].id == WS_CHANNEL_PROPERTY_CUSTOM_CHANNEL_PARAMETERS) params = &props[i];
        else unknown = TRUE;
    }
    if (!callbacks || !callbacks->value || callbacks->valueSize != sizeof(custom->callbacks)) return E_INVALIDARG;

    if (!(custom = calloc( 1, sizeof(*custom) ))) return E_OUTOFMEMORY;
    custom->callbacks = *(const WS_CUSTOM_CHANNEL_CALLBACKS *)callbacks->value;
    custom->type      = type;

    if (listener) hr = custom_listener_create_channel( listener, params ? params->value : NULL,
                                                       params ? params->valueSize : 0, &custom->instance, error );
    else hr = custom->callbacks.createChannelCallback( type, params ? params->value : NULL,
                                                       params ? params->valueSize : 0, &custom->instance, error );
    if (hr != S_OK)
    {
        free( custom );
        return hr;
    }

    if ((hr = cache_properties( custom, error )) == S_OK && unknown) hr = E_INVALIDARG;
    if (hr != S_OK)
    {
        custom_channel_free( custom );
        return hr;
    }
    *ret = custom;
    return S_OK;
}

void custom_channel_free( struct custom_channel *custom )
{
    custom->callbacks.freeChannelCallback( custom->instance );
    free( custom );
}

HRESULT custom_channel_reset( struct custom_channel *custom, WS_ERROR *error )
{
    return custom->callbacks.resetChannelCallback( custom->instance, error );
}

HRESULT custom_channel_abort( struct custom_channel *custom, WS_ERROR *error )
{
    return custom->callbacks.abortChannelCallback( custom->instance, error );
}

HRESULT custom_channel_open( struct custom_channel *custom, const WS_ENDPOINT_ADDRESS *endpoint,
                             const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    return custom->callbacks.openChannelCallback( custom->instance, endpoint, ctx, error );
}

HRESULT custom_channel_close( struct custom_channel *custom, const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    return custom->callbacks.closeChannelCallback( custom->instance, ctx, error );
}

HRESULT custom_channel_shutdown( struct custom_channel *custom, const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    return custom->callbacks.shutdownSessionChannelCallback( custom->instance, ctx, error );
}

HRESULT custom_channel_get_property( struct custom_channel *custom, WS_CHANNEL_PROPERTY_ID id, void *buf, ULONG size,
                                     WS_ERROR *error )
{
    const void *value;

    switch (id)
    {
    case WS_CHANNEL_PROPERTY_CHANNEL_TYPE:       value = &custom->type; break;
    case WS_CHANNEL_PROPERTY_TRANSFER_MODE:      value = &custom->transfer_mode; break;
    case WS_CHANNEL_PROPERTY_PROTECTION_LEVEL:   value = &custom->protection_level; break;
    case WS_CHANNEL_PROPERTY_ENVELOPE_VERSION:   value = &custom->env_version; break;
    case WS_CHANNEL_PROPERTY_ADDRESSING_VERSION: value = &custom->addr_version; break;
    default: return custom->callbacks.getChannelPropertyCallback( custom->instance, id, buf, size, error );
    }

    if (!buf || size != sizeof(ULONG)) return E_INVALIDARG;
    memcpy( buf, value, sizeof(ULONG) );
    return S_OK;
}

HRESULT custom_channel_set_property( struct custom_channel *custom, WS_CHANNEL_PROPERTY_ID id, const void *value,
                                     ULONG size, WS_ERROR *error )
{
    return custom->callbacks.setChannelPropertyCallback( custom->instance, id, value, size, error );
}

HRESULT custom_channel_write_start( struct custom_channel *custom, WS_MESSAGE *msg, const WS_ASYNC_CONTEXT *ctx,
                                    WS_ERROR *error )
{
    return custom->callbacks.writeMessageStartCallback( custom->instance, msg, ctx, error );
}

HRESULT custom_channel_write_end( struct custom_channel *custom, WS_MESSAGE *msg, const WS_ASYNC_CONTEXT *ctx,
                                  WS_ERROR *error )
{
    return custom->callbacks.writeMessageEndCallback( custom->instance, msg, ctx, error );
}

HRESULT custom_channel_read_start( struct custom_channel *custom, WS_MESSAGE *msg, const WS_ASYNC_CONTEXT *ctx,
                                   WS_ERROR *error )
{
    return custom->callbacks.readMessageStartCallback( custom->instance, msg, ctx, error );
}

HRESULT custom_channel_read_end( struct custom_channel *custom, WS_MESSAGE *msg, const WS_ASYNC_CONTEXT *ctx,
                                 WS_ERROR *error )
{
    return custom->callbacks.readMessageEndCallback( custom->instance, msg, ctx, error );
}

enum transfer_stage
{
    TRANSFER_WRITE_START,
    TRANSFER_WRITE_BODY,
    TRANSFER_READ_START,
    TRANSFER_READ_BODY,
    TRANSFER_READ_DONE,
    TRANSFER_DONE,
};

/* a send, a receive or a request with its reply; the application may complete each step asynchronously */
struct transfer
{
    struct custom_channel         *custom;
    enum transfer_stage            stage;
    BOOL                           expect_reply;
    WS_ASYNC_CONTEXT               step;
    const WS_ASYNC_CONTEXT        *step_ptr;
    WS_ASYNC_CONTEXT               user;
    WS_ERROR                      *error;
    WS_MESSAGE                    *send_msg;
    const WS_ELEMENT_DESCRIPTION  *send_desc;
    WS_WRITE_OPTION                write_option;
    const void                    *send_value;
    ULONG                          send_size;
    WS_MESSAGE                    *recv_msg;
    const WS_MESSAGE_DESCRIPTION **recv_descs;
    const WS_MESSAGE_DESCRIPTION  *reply_desc;
    ULONG                          recv_count;
    WS_RECEIVE_OPTION              recv_option;
    WS_READ_OPTION                 read_option;
    WS_HEAP                       *heap;
    void                          *recv_value;
    ULONG                          recv_size;
    ULONG                         *index;
};

static BOOL match_action( const WS_MESSAGE_DESCRIPTION *desc, const WS_XML_STRING *action )
{
    return !desc->action || (action->length == desc->action->length &&
                             !memcmp( action->bytes, desc->action->bytes, action->length ));
}

static HRESULT read_body( struct transfer *t )
{
    const WS_MESSAGE_DESCRIPTION **descs = t->expect_reply ? &t->reply_desc : t->recv_descs;
    WS_XML_STRING action = {0};
    WS_HEAP *heap;
    HRESULT hr;
    ULONG i;

    if ((hr = message_read_fault( t->recv_msg, t->heap, t->error )) != S_OK) return hr;

    if ((hr = WsCreateHeap( 1 << 16, 0, NULL, 0, &heap, NULL )) != S_OK) return hr;
    hr = WsGetHeader( t->recv_msg, WS_ACTION_HEADER, WS_XML_STRING_TYPE, WS_READ_REQUIRED_VALUE, heap, &action,
                      sizeof(action), NULL );
    if (hr == WS_E_INVALID_FORMAT) hr = S_OK;
    for (i = 0; hr == S_OK && i < t->recv_count; i++) if (match_action( descs[i], &action )) break;
    WsFreeHeap( heap );
    if (hr != S_OK) return hr;
    if (i == t->recv_count) return WS_E_INVALID_FORMAT;

    if (descs[i]->bodyElementDescription &&
        (hr = WsReadBody( t->recv_msg, descs[i]->bodyElementDescription, t->read_option, t->heap,
                          t->recv_value, t->recv_size, t->error )) != S_OK) return hr;
    if (t->index) *t->index = i;
    return S_OK;
}

static HRESULT check_relation( struct custom_channel *custom, WS_MESSAGE *request, WS_MESSAGE *reply )
{
    WS_UNIQUE_ID id = {{0}}, related = {{0}};
    WS_HEAP *heap;
    HRESULT hr;

    if (custom->addr_version == WS_ADDRESSING_VERSION_TRANSPORT) return S_OK;

    if ((hr = WsCreateHeap( 1 << 16, 0, NULL, 0, &heap, NULL )) != S_OK) return hr;
    if ((hr = WsGetHeader( request, WS_MESSAGE_ID_HEADER, WS_UNIQUE_ID_TYPE, WS_READ_REQUIRED_VALUE, heap, &id,
                           sizeof(id), NULL )) == S_OK &&
        (hr = WsGetHeader( reply, WS_RELATES_TO_HEADER, WS_UNIQUE_ID_TYPE, WS_READ_REQUIRED_VALUE, heap, &related,
                           sizeof(related), NULL )) == S_OK &&
        (!IsEqualGUID( &id.guid, &related.guid ) || id.uri.length != related.uri.length ||
         memcmp( id.uri.chars, related.uri.chars, id.uri.length * sizeof(WCHAR) ))) hr = WS_E_INVALID_FORMAT;
    WsFreeHeap( heap );
    return hr;
}

static HRESULT run_transfer( struct transfer *t, HRESULT hr )
{
    struct custom_channel *custom = t->custom;

    for (;;)
    {
        enum transfer_stage stage = t->stage;

        assert( stage <= TRANSFER_DONE );
        TRACE( "%p stage %u result %#lx\n", t, stage, hr );
        if (stage == TRANSFER_READ_BODY && hr == WS_S_END)
            return t->recv_option == WS_RECEIVE_REQUIRED_MESSAGE ? WS_E_INVALID_FORMAT : WS_S_END;
        if (hr != S_OK) return hr;

        switch (stage)
        {
        case TRANSFER_WRITE_START:
            t->stage = TRANSFER_WRITE_BODY;
            hr = custom_channel_write_start( custom, t->send_msg, t->step_ptr, t->error );
            break;

        case TRANSFER_WRITE_BODY:
            if (t->send_desc && (hr = WsWriteBody( t->send_msg, t->send_desc, t->write_option, t->send_value,
                                                   t->send_size, t->error )) != S_OK)
            {
                custom->callbacks.abandonMessageCallback( custom->instance, t->send_msg, t->error );
                return hr;
            }
            t->stage = t->expect_reply ? TRANSFER_READ_START : TRANSFER_DONE;
            hr = custom_channel_write_end( custom, t->send_msg, t->step_ptr, t->error );
            break;

        case TRANSFER_READ_START:
            t->stage = TRANSFER_READ_BODY;
            hr = custom_channel_read_start( custom, t->recv_msg, t->step_ptr, t->error );
            break;

        case TRANSFER_READ_BODY:
            if ((hr = read_body( t )) != S_OK)
            {
                custom->callbacks.abandonMessageCallback( custom->instance, t->recv_msg, t->error );
                return hr;
            }
            t->stage = TRANSFER_READ_DONE;
            hr = custom_channel_read_end( custom, t->recv_msg, t->step_ptr, t->error );
            break;

        case TRANSFER_READ_DONE:
            t->stage = TRANSFER_DONE;
            if (t->expect_reply) hr = check_relation( custom, t->send_msg, t->recv_msg );
            break;

        case TRANSFER_DONE:
            return S_OK;
        }

        /* the callback may already be running, so t is not ours any more */
        if (hr == WS_S_ASYNC) return hr;
    }
}

static void CALLBACK transfer_callback( HRESULT hr, WS_CALLBACK_MODEL model, void *state )
{
    struct transfer *t = state;
    WS_ASYNC_CONTEXT user = t->user;

    if ((hr = run_transfer( t, hr )) == WS_S_ASYNC) return;
    free( t );
    user.callback( hr, model, user.callbackState );
}

static HRESULT start_transfer( const struct transfer *args, const WS_ASYNC_CONTEXT *ctx )
{
    struct transfer *t, local;
    HRESULT hr;

    if (!ctx)
    {
        local = *args;
        local.step_ptr = NULL;
        return run_transfer( &local, S_OK );
    }

    if (!(t = malloc( sizeof(*t) ))) return E_OUTOFMEMORY;
    *t = *args;
    t->user = *ctx;
    t->step.callback = transfer_callback;
    t->step.callbackState = t;
    t->step_ptr = &t->step;
    if ((hr = run_transfer( t, S_OK )) != WS_S_ASYNC) free( t );
    return hr;
}

HRESULT custom_channel_send( struct custom_channel *custom, WS_MESSAGE *msg, const WS_MESSAGE_DESCRIPTION *desc,
                             WS_WRITE_OPTION option, const void *value, ULONG size, const WS_MESSAGE *request,
                             const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    struct transfer t = {0};
    GUID id;
    HRESULT hr;

    if (request && ((hr = message_get_id( (WS_MESSAGE *)request, &id )) != S_OK ||
                    (hr = message_set_request_id( msg, &id )) != S_OK)) return hr;
    WsInitializeMessage( msg, request ? WS_REPLY_MESSAGE : WS_BLANK_MESSAGE, NULL, NULL );
    if ((hr = message_set_action( msg, desc->action )) != S_OK) return hr;
    t.custom       = custom;
    t.stage        = TRANSFER_WRITE_START;
    t.error        = error;
    t.send_msg     = msg;
    t.send_desc    = desc->bodyElementDescription;
    t.write_option = option;
    t.send_value   = value;
    t.send_size    = size;
    return start_transfer( &t, ctx );
}

HRESULT custom_channel_receive( struct custom_channel *custom, WS_MESSAGE *msg, const WS_MESSAGE_DESCRIPTION **descs,
                                ULONG count, WS_RECEIVE_OPTION option, WS_READ_OPTION read_option, WS_HEAP *heap,
                                void *value, ULONG size, ULONG *index, const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    struct transfer t = {0};

    t.custom      = custom;
    t.stage       = TRANSFER_READ_START;
    t.error       = error;
    t.recv_msg    = msg;
    t.recv_descs  = descs;
    t.recv_count  = count;
    t.recv_option = option;
    t.read_option = read_option;
    t.heap        = heap;
    t.recv_value  = value;
    t.recv_size   = size;
    t.index       = index;
    return start_transfer( &t, ctx );
}

HRESULT custom_channel_request( struct custom_channel *custom, WS_MESSAGE *request,
                                const WS_MESSAGE_DESCRIPTION *request_desc, WS_WRITE_OPTION write_option,
                                const void *request_body, ULONG request_size, WS_MESSAGE *reply,
                                const WS_MESSAGE_DESCRIPTION *reply_desc, WS_READ_OPTION read_option, WS_HEAP *heap,
                                void *value, ULONG size, const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    struct transfer t = {0};
    HRESULT hr;

    WsInitializeMessage( request, WS_REQUEST_MESSAGE, NULL, NULL );
    if ((hr = message_set_action( request, request_desc->action )) != S_OK) return hr;
    t.custom       = custom;
    t.stage        = TRANSFER_WRITE_START;
    t.expect_reply = TRUE;
    t.error        = error;
    t.send_msg     = request;
    t.send_desc    = request_desc->bodyElementDescription;
    t.write_option = write_option;
    t.send_value   = request_body;
    t.send_size    = request_size;
    t.recv_msg     = reply;
    t.reply_desc   = reply_desc;
    t.recv_count   = 1;
    t.recv_option  = WS_RECEIVE_REQUIRED_MESSAGE;
    t.read_option  = read_option;
    t.heap         = heap;
    t.recv_value   = value;
    t.recv_size    = size;
    return start_transfer( &t, ctx );
}

struct custom_listener
{
    WS_CUSTOM_LISTENER_CALLBACKS callbacks;
    void                        *instance;
};

HRESULT custom_listener_create( WS_CHANNEL_TYPE type, const WS_LISTENER_PROPERTY *props, ULONG count,
                                struct custom_listener **ret, WS_ERROR *error )
{
    const WS_LISTENER_PROPERTY *callbacks = NULL, *params = NULL;
    struct custom_listener *custom;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < count; i++)
    {
        if (props[i].id == WS_LISTENER_PROPERTY_CUSTOM_LISTENER_CALLBACKS) callbacks = &props[i];
        else if (props[i].id == WS_LISTENER_PROPERTY_CUSTOM_LISTENER_PARAMETERS) params = &props[i];
        else return E_INVALIDARG;
    }
    if (!callbacks || !callbacks->value || callbacks->valueSize != sizeof(custom->callbacks)) return E_INVALIDARG;

    if (!(custom = calloc( 1, sizeof(*custom) ))) return E_OUTOFMEMORY;
    custom->callbacks = *(const WS_CUSTOM_LISTENER_CALLBACKS *)callbacks->value;
    if ((hr = custom->callbacks.createListenerCallback( type, params ? params->value : NULL,
                                                        params ? params->valueSize : 0, &custom->instance,
                                                        error )) != S_OK)
    {
        free( custom );
        return hr;
    }
    *ret = custom;
    return S_OK;
}

void custom_listener_free( struct custom_listener *custom )
{
    custom->callbacks.freeListenerCallback( custom->instance );
    free( custom );
}

HRESULT custom_listener_reset( struct custom_listener *custom, WS_ERROR *error )
{
    return custom->callbacks.resetListenerCallback( custom->instance, error );
}

HRESULT custom_listener_open( struct custom_listener *custom, const WS_STRING *url, const WS_ASYNC_CONTEXT *ctx,
                              WS_ERROR *error )
{
    return custom->callbacks.openListenerCallback( custom->instance, url, ctx, error );
}

HRESULT custom_listener_close( struct custom_listener *custom, const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    return custom->callbacks.closeListenerCallback( custom->instance, ctx, error );
}

HRESULT custom_listener_get_property( struct custom_listener *custom, WS_LISTENER_PROPERTY_ID id, void *buf,
                                      ULONG size, WS_ERROR *error )
{
    return custom->callbacks.getListenerPropertyCallback( custom->instance, id, buf, size, error );
}

HRESULT custom_listener_set_property( struct custom_listener *custom, WS_LISTENER_PROPERTY_ID id, const void *value,
                                      ULONG size, WS_ERROR *error )
{
    return custom->callbacks.setListenerPropertyCallback( custom->instance, id, value, size, error );
}

HRESULT custom_listener_create_channel( struct custom_listener *custom, const void *params, ULONG size, void **instance,
                                        WS_ERROR *error )
{
    return custom->callbacks.createChannelForListenerCallback( custom->instance, params, size, instance, error );
}

HRESULT custom_listener_accept( struct custom_listener *custom, struct custom_channel *channel,
                                const WS_ASYNC_CONTEXT *ctx, WS_ERROR *error )
{
    return custom->callbacks.acceptChannelCallback( custom->instance, channel->instance, ctx, error );
}
