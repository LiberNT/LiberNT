/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clipboard redirection (MS-RDPECLIP) between the client and the session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <assert.h>
#include <stdlib.h>
#include <freerdp/server/cliprdr.h>
#include "clipboard.h"

struct RDP_CLIPBOARD
{
    CliprdrServerContext *Context;
    CLIPBOARD_SESSION Session;
    CLIPBOARD_LOG Log;
    BOOL Ready, RenderRequested;
    ULONG Serial;
};

static UINT SendFormatList(RDP_CLIPBOARD *clipboard, BOOL text)
{
    CLIPRDR_FORMAT format = {CF_UNICODETEXT, NULL};
    CLIPRDR_FORMAT_LIST list = {0};
    list.common.msgType = CB_FORMAT_LIST;
    list.numFormats = text ? 1 : 0;
    list.formats = text ? &format : NULL;
    return clipboard->Context->ServerFormatList(clipboard->Context, &list);
}

static UINT SendDataResponse(RDP_CLIPBOARD *clipboard, const BYTE *data, UINT32 size)
{
    CLIPRDR_FORMAT_DATA_RESPONSE response = {0};
    response.common.msgType = CB_FORMAT_DATA_RESPONSE;
    response.common.msgFlags = data ? CB_RESPONSE_OK : CB_RESPONSE_FAIL;
    response.common.dataLen = data ? size : 0;
    response.requestedFormatData = data;
    return clipboard->Context->ServerFormatDataResponse(clipboard->Context, &response);
}

static UINT ClientCapabilities(CliprdrServerContext *context, const CLIPRDR_CAPABILITIES *capabilities)
{
    ((RDP_CLIPBOARD *)context->custom)->Ready = TRUE;
    return CHANNEL_RC_OK;
}

static UINT ClientFormatList(CliprdrServerContext *context, const CLIPRDR_FORMAT_LIST *list)
{
    RDP_CLIPBOARD *clipboard = context->custom;
    CLIPRDR_FORMAT_LIST_RESPONSE response = {0};
    BOOL text = FALSE;
    UINT32 i;
    UINT error;
    clipboard->Ready = TRUE;
    for (i = 0; i < list->numFormats; ++i)
        if (list->formats[i].formatId == CF_UNICODETEXT) text = TRUE;
    response.common.msgType = CB_FORMAT_LIST_RESPONSE;
    response.common.msgFlags = CB_RESPONSE_OK;
    error = context->ServerFormatListResponse(context, &response);
    if (error != CHANNEL_RC_OK) return error;
    if (!clipboard->Session.Offer(clipboard->Session.Context, text))
        clipboard->Log("The session did not take the clipboard of the client");
    return CHANNEL_RC_OK;
}

static UINT ClientFormatListResponse(CliprdrServerContext *context, const CLIPRDR_FORMAT_LIST_RESPONSE *response)
{
    return CHANNEL_RC_OK;
}

static UINT ClientFormatDataRequest(CliprdrServerContext *context, const CLIPRDR_FORMAT_DATA_REQUEST *request)
{
    RDP_CLIPBOARD *clipboard = context->custom;
    BYTE *data = NULL;
    UINT32 size = 0;
    UINT error;
    if (request->requestedFormatId != CF_UNICODETEXT ||
        !clipboard->Session.Read(clipboard->Session.Context, &data, &size))
        return SendDataResponse(clipboard, NULL, 0);
    error = SendDataResponse(clipboard, data, size);
    free(data);
    return error;
}

static UINT ClientFormatDataResponse(CliprdrServerContext *context, const CLIPRDR_FORMAT_DATA_RESPONSE *response)
{
    RDP_CLIPBOARD *clipboard = context->custom;
    BOOL delivered;
    if (!clipboard->RenderRequested) return CHANNEL_RC_OK;
    if ((response->common.msgFlags & CB_RESPONSE_OK) && response->requestedFormatData)
        delivered = clipboard->Session.Deliver(clipboard->Session.Context, response->requestedFormatData,
                                               response->common.dataLen);
    else
        delivered = clipboard->Session.Fail(clipboard->Session.Context);
    if (!delivered) clipboard->Log("The session did not take the clipboard data of the client");
    return CHANNEL_RC_OK;
}

RDP_CLIPBOARD *ClipboardOpen(HANDLE vcm, rdpContext *rdp, const CLIPBOARD_SESSION *session, CLIPBOARD_LOG log)
{
    CLIPRDR_GENERAL_CAPABILITY_SET general = {CB_CAPSTYPE_GENERAL, CB_CAPSTYPE_GENERAL_LEN, CB_CAPS_VERSION_2,
                                              CB_USE_LONG_FORMAT_NAMES};
    CLIPRDR_CAPABILITIES capabilities = {0};
    CLIPRDR_MONITOR_READY ready = {0};
    RDP_CLIPBOARD *clipboard = calloc(1, sizeof(*clipboard));
    if (!clipboard) return NULL;
    clipboard->Session = *session;
    clipboard->Log = log;
    clipboard->Serial = (ULONG)-1;
    clipboard->Context = cliprdr_server_context_new(vcm);
    if (!clipboard->Context)
    {
        free(clipboard);
        return NULL;
    }
    clipboard->Context->custom = clipboard;
    clipboard->Context->rdpcontext = rdp;
    clipboard->Context->useLongFormatNames = TRUE;
    clipboard->Context->autoInitializationSequence = FALSE;
    clipboard->Context->ClientCapabilities = ClientCapabilities;
    clipboard->Context->ClientFormatList = ClientFormatList;
    clipboard->Context->ClientFormatListResponse = ClientFormatListResponse;
    clipboard->Context->ClientFormatDataRequest = ClientFormatDataRequest;
    clipboard->Context->ClientFormatDataResponse = ClientFormatDataResponse;
    capabilities.common.msgType = CB_CLIP_CAPS;
    capabilities.common.dataLen = 4 + CB_CAPSTYPE_GENERAL_LEN;
    capabilities.cCapabilitiesSets = 1;
    capabilities.capabilitySets = (CLIPRDR_CAPABILITY_SET *)&general;
    ready.common.msgType = CB_MONITOR_READY;
    if (clipboard->Context->Open(clipboard->Context) != CHANNEL_RC_OK ||
        clipboard->Context->ServerCapabilities(clipboard->Context, &capabilities) != CHANNEL_RC_OK ||
        clipboard->Context->MonitorReady(clipboard->Context, &ready) != CHANNEL_RC_OK)
    {
        log("Cannot open the clipboard channel");
        ClipboardClose(clipboard);
        return NULL;
    }
    return clipboard;
}

void ClipboardClose(RDP_CLIPBOARD *clipboard)
{
    if (!clipboard) return;
    (void)clipboard->Context->Close(clipboard->Context);
    cliprdr_server_context_free(clipboard->Context);
    free(clipboard);
}

HANDLE ClipboardEventHandle(const RDP_CLIPBOARD *clipboard)
{
    return clipboard->Context->GetEventHandle(clipboard->Context);
}

BOOL ClipboardHandleMessages(RDP_CLIPBOARD *clipboard)
{
    HANDLE event = clipboard->Context->GetEventHandle(clipboard->Context);
    while (event && WaitForSingleObject(event, 0) == WAIT_OBJECT_0)
    {
        UINT error = clipboard->Context->CheckEventHandle(clipboard->Context);
        if (error != CHANNEL_RC_OK)
        {
            clipboard->Log("Clipboard channel failed error=%lu", (ULONG)error);
            return FALSE;
        }
    }
    return TRUE;
}

BOOL ClipboardPoll(RDP_CLIPBOARD *clipboard, ULONG serial, BOOL text, BOOL render)
{
    CLIPRDR_FORMAT_DATA_REQUEST request = {0};
    if (!clipboard->Ready) return TRUE;
    if (serial != clipboard->Serial)
    {
        if (SendFormatList(clipboard, text) != CHANNEL_RC_OK) return FALSE;
        clipboard->Serial = serial;
    }
    if (!render)
    {
        clipboard->RenderRequested = FALSE;
        return TRUE;
    }
    if (clipboard->RenderRequested) return TRUE;
    clipboard->RenderRequested = TRUE;
    request.common.msgType = CB_FORMAT_DATA_REQUEST;
    request.common.dataLen = 4;
    request.requestedFormatId = CF_UNICODETEXT;
    return clipboard->Context->ServerFormatDataRequest(clipboard->Context, &request) == CHANNEL_RC_OK;
}
