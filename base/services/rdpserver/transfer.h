/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     File transfer interface of the RDP console server
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once
#include <windows.h>
#include <freerdp/freerdp.h>
#include <freerdp/server/rdpdr.h>

typedef struct RDP_TRANSFER RDP_TRANSFER;
typedef void (*TRANSFER_LOG)(const char *, ...);
RDP_TRANSFER *TransferStart(HANDLE vcm, rdpContext *rdp, const WCHAR *root, HANDLE token, TRANSFER_LOG log);
void TransferStop(RDP_TRANSFER *transfer);
RDP_TRANSFER *TransferAttach(RdpdrServerContext *channel, const WCHAR *root, HANDLE token, TRANSFER_LOG log);
void TransferDetach(RDP_TRANSFER *transfer);
