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
#include "filedrop.h"

#define FILE_GROUP 0xc001

struct RDP_CLIPBOARD
{
    CliprdrServerContext *Context;
    CLIPBOARD_SESSION Session;
    CLIPBOARD_LOG Log;
    BOOL Ready, RenderRequested, DiscardPending;
    ULONG Serial;
    UINT Local, Remote, Pending, Index, Filled, Stream, Requested;
    FILE_DROP Drop;
};

static UINT SendFormatList(RDP_CLIPBOARD *clipboard, UINT local)
{
    CLIPRDR_FORMAT format = {CF_UNICODETEXT, NULL};
    CLIPRDR_FORMAT_LIST list = {0};
    if (local == CF_HDROP)
    {
        if (!clipboard->Session.FileToken || !clipboard->Context->streamFileClipEnabled)
            local = 0;
        format.formatId = FILE_GROUP;
        format.formatName = "FileGroupDescriptorW";
    }
    clipboard->Local = local;
    list.common.msgType = CB_FORMAT_LIST;
    list.numFormats = local ? 1 : 0;
    list.formats = local ? &format : NULL;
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
    UINT remote = 0;
    UINT32 i;
    UINT error;
    clipboard->Ready = TRUE;
    for (i = 0; i < list->numFormats; ++i)
    {
        const CLIPRDR_FORMAT *f = &list->formats[i];
        if (clipboard->Session.FileToken && context->streamFileClipEnabled &&
            f->formatId >= 0xc000 && f->formatName && !strcmp(f->formatName,"FileGroupDescriptorW"))
        {
            remote = f->formatId;
            break;
        }
        if (f->formatId == CF_UNICODETEXT) remote = CF_UNICODETEXT;
    }
    if (clipboard->Pending) clipboard->DiscardPending = TRUE;
    if (clipboard->RenderRequested) clipboard->Session.Fail(clipboard->Session.Context);
    DropClear(&clipboard->Drop,clipboard->Session.FileToken);
    clipboard->Requested = clipboard->Local = 0;
    clipboard->Remote = remote;
    response.common.msgType = CB_FORMAT_LIST_RESPONSE;
    response.common.msgFlags = CB_RESPONSE_OK;
    error = context->ServerFormatListResponse(context, &response);
    if (error != CHANNEL_RC_OK) return error;
    if (!clipboard->Session.Offer(clipboard->Session.Context, remote > CF_UNICODETEXT ? CF_HDROP : remote))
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
    if (request->requestedFormatId == FILE_GROUP && clipboard->Local == CF_HDROP)
    {
        FILE_DROP *d = &clipboard->Drop;
        BYTE *group;
        BOOL ok;
        DropClear(d,clipboard->Session.FileToken);
        if (!clipboard->Session.Read(clipboard->Session.Context, CF_HDROP, &data, &size))
            return SendDataResponse(clipboard,NULL,0);
        ok = DropCapture(d,clipboard->Session.FileToken,data,size);
        free(data);
        size = sizeof(UINT32) + d->Count * sizeof(FILEDESCRIPTORW);
        group = ok ? malloc(size) : NULL;
        if (!group)
        {
            DropClear(d,clipboard->Session.FileToken);
            return SendDataResponse(clipboard,NULL,0);
        }
        memcpy(group,&d->Count,sizeof(UINT32));
        memcpy(group+sizeof(UINT32),d->Files,size-sizeof(UINT32));
        error = SendDataResponse(clipboard,group,size);
        free(group);
        return error;
    }
    if (request->requestedFormatId != CF_UNICODETEXT || clipboard->Local != CF_UNICODETEXT ||
        !clipboard->Session.Read(clipboard->Session.Context, CF_UNICODETEXT, &data, &size))
        return SendDataResponse(clipboard, NULL, 0);
    error = SendDataResponse(clipboard, data, size);
    free(data);
    return error;
}

static UINT ReadFileRange(CliprdrServerContext *context, const CLIPRDR_FILE_CONTENTS_REQUEST *r)
{
    RDP_CLIPBOARD *c = context->custom;
    CLIPRDR_FILE_CONTENTS_RESPONSE reply = {0};
    FILE_DROP *d = &c->Drop;
    ULONGLONG size = 0;
    reply.common.msgType = CB_FILECONTENTS_RESPONSE;
    reply.common.msgFlags = CB_RESPONSE_FAIL;
    reply.streamId = r->streamId;
    reply.requestedData = (const BYTE *)&size;
    if (c->Local == CF_HDROP && d->Data && r->listIndex < d->Count &&
        !(d->Files[r->listIndex].dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        size = d->Files[r->listIndex].nFileSizeLow;
        if (r->dwFlags == FILECONTENTS_SIZE && r->cbRequested == sizeof(size))
        {
            reply.common.msgFlags = CB_RESPONSE_OK;
            reply.cbRequested = sizeof(size);
        }
        else if (r->dwFlags == FILECONTENTS_RANGE && !r->nPositionHigh && r->nPositionLow <= size)
        {
            reply.common.msgFlags = CB_RESPONSE_OK;
            reply.cbRequested = min(r->cbRequested, (UINT32)size-r->nPositionLow);
            reply.requestedData = d->Data + d->Offset[r->listIndex] + r->nPositionLow;
        }
    }
    return context->ServerFileContentsResponse(context,&reply);
}

static UINT FailDrop(RDP_CLIPBOARD *c)
{
    DropClear(&c->Drop,c->Session.FileToken);
    c->Requested = 0;
    c->Session.Fail(c->Session.Context);
    return CHANNEL_RC_OK;
}

static UINT NextRange(RDP_CLIPBOARD *c)
{
    FILE_DROP *d = &c->Drop;
    BYTE *drop = NULL;
    UINT32 length;
    BOOL ok;
    while (c->Index < d->Count)
    {
        CLIPRDR_FILE_CONTENTS_REQUEST request = {0};
        UINT32 remaining = d->Files[c->Index].nFileSizeLow - c->Filled;
        if (!remaining)
        {
            ++c->Index;
            c->Filled = 0;
            continue;
        }
        request.common.msgType = CB_FILECONTENTS_REQUEST;
        request.streamId = ++c->Stream;
        request.listIndex = c->Index;
        request.dwFlags = FILECONTENTS_RANGE;
        request.nPositionLow = c->Filled;
        request.cbRequested = c->Requested = min(remaining,DROP_CHUNK);
        if (c->Context->ServerFileContentsRequest(c->Context,&request) != CHANNEL_RC_OK)
            return FailDrop(c);
        return CHANNEL_RC_OK;
    }
    if (!DropPublish(d,c->Session.FileToken,&drop,&length)) return FailDrop(c);
    ok = c->Session.Deliver(c->Session.Context,drop,length);
    free(drop);
    if (!ok) return FailDrop(c);
    return CHANNEL_RC_OK;
}

static UINT ReceiveRange(CliprdrServerContext *context, const CLIPRDR_FILE_CONTENTS_RESPONSE *r)
{
    RDP_CLIPBOARD *c = context->custom;
    FILE_DROP *d = &c->Drop;
    if (!c->Requested || r->streamId != c->Stream) return CHANNEL_RC_OK;
    if (r->common.msgFlags != CB_RESPONSE_OK || !r->requestedData || !r->cbRequested ||
        r->cbRequested > c->Requested || c->Index >= d->Count || !d->Data)
        return FailDrop(c);
    memcpy(d->Data + d->Offset[c->Index] + c->Filled,r->requestedData,r->cbRequested);
    c->Filled += r->cbRequested;
    c->Requested = 0;
    return NextRange(c);
}

static UINT ClientFormatDataResponse(CliprdrServerContext *context, const CLIPRDR_FORMAT_DATA_RESPONSE *response)
{
    RDP_CLIPBOARD *c = context->custom;
    UINT pending = c->Pending;
    c->Pending = 0;
    if (c->DiscardPending)
    {
        c->DiscardPending = FALSE;
        return CHANNEL_RC_OK;
    }
    if (!pending || !c->RenderRequested || pending != c->Remote) return CHANNEL_RC_OK;
    if (response->common.msgFlags != CB_RESPONSE_OK || !response->requestedFormatData) return FailDrop(c);
    if (pending == CF_UNICODETEXT)
    {
        if (!c->Session.Deliver(c->Session.Context,response->requestedFormatData,response->common.dataLen))
            return FailDrop(c);
        return CHANNEL_RC_OK;
    }
    if (!DropPrepare(&c->Drop,response->requestedFormatData,response->common.dataLen)) return FailDrop(c);
    c->Index = c->Filled = 0;
    return NextRange(c);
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
    if (session->FileToken) general.generalFlags |= CB_STREAM_FILECLIP_ENABLED | CB_FILECLIP_NO_FILE_PATHS;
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
    clipboard->Context->streamFileClipEnabled = session->FileToken != NULL;
    clipboard->Context->fileClipNoFilePaths = session->FileToken != NULL;
    clipboard->Context->autoInitializationSequence = FALSE;
    clipboard->Context->ClientCapabilities = ClientCapabilities;
    clipboard->Context->ClientFormatList = ClientFormatList;
    clipboard->Context->ClientFormatListResponse = ClientFormatListResponse;
    clipboard->Context->ClientFormatDataRequest = ClientFormatDataRequest;
    clipboard->Context->ClientFormatDataResponse = ClientFormatDataResponse;
    clipboard->Context->ClientFileContentsRequest = ReadFileRange;
    clipboard->Context->ClientFileContentsResponse = ReceiveRange;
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
    DropClear(&clipboard->Drop,clipboard->Session.FileToken);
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

BOOL ClipboardPoll(RDP_CLIPBOARD *clipboard, ULONG serial, UINT format, BOOL render)
{
    CLIPRDR_FORMAT_DATA_REQUEST request = {0};
    if (!clipboard->Ready) return TRUE;
    if (clipboard->Serial == (ULONG)-1 && clipboard->Remote) clipboard->Serial = serial;
    if (serial != clipboard->Serial)
    {
        DropClear(&clipboard->Drop,clipboard->Session.FileToken);
        if (clipboard->Pending) clipboard->DiscardPending = TRUE;
        clipboard->Remote = clipboard->Requested = 0;
        if (SendFormatList(clipboard, format) != CHANNEL_RC_OK) return FALSE;
        clipboard->Serial = serial;
    }
    if (!render)
    {
        if (clipboard->Pending) clipboard->DiscardPending = TRUE;
        if (clipboard->Requested) FailDrop(clipboard);
        clipboard->RenderRequested = FALSE;
        return TRUE;
    }
    if (clipboard->RenderRequested) return TRUE;
    clipboard->RenderRequested = TRUE;
    if (!clipboard->Remote || clipboard->Pending)
    {
        clipboard->Session.Fail(clipboard->Session.Context);
        return TRUE;
    }
    request.common.msgType = CB_FORMAT_DATA_REQUEST;
    request.common.dataLen = 4;
    request.requestedFormatId = clipboard->Pending = clipboard->Remote;
    return clipboard->Context->ServerFormatDataRequest(clipboard->Context, &request) == CHANNEL_RC_OK;
}
