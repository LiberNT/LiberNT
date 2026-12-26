/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clipboard redirection (MS-RDPECLIP) between the client and the session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once
#include <windows.h>
#include <freerdp/freerdp.h>

typedef struct RDP_CLIPBOARD RDP_CLIPBOARD;
typedef void (*CLIPBOARD_LOG)(const char *, ...);

typedef struct CLIPBOARD_SESSION
{
    void *Context;
    BOOL (*Offer)(void *context, UINT format);
    BOOL (*Read)(void *context, UINT format, BYTE **data, UINT32 *size);
    BOOL (*Deliver)(void *context, const BYTE *data, UINT32 size);
    BOOL (*Fail)(void *context);
    HANDLE FileToken;
} CLIPBOARD_SESSION;

RDP_CLIPBOARD *ClipboardOpen(HANDLE vcm, rdpContext *rdp, const CLIPBOARD_SESSION *session, CLIPBOARD_LOG log);
void ClipboardClose(RDP_CLIPBOARD *clipboard);
HANDLE ClipboardEventHandle(const RDP_CLIPBOARD *clipboard);
BOOL ClipboardHandleMessages(RDP_CLIPBOARD *clipboard);
BOOL ClipboardPoll(RDP_CLIPBOARD *clipboard, ULONG serial, UINT format, BOOL render);
