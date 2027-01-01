/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Received TCP data that a stream filter keeps and gives back later
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NTSTATUS StreamQueueBytesLocked(PCONNECTION_ENDPOINT Connection, const UCHAR *Data, ULONG Length, BOOLEAN Injected);
NTSTATUS LibTCPWfpQueueReceive(PCONNECTION_ENDPOINT Connection, const UCHAR *Data, ULONG Length);
BOOLEAN LibTCPWfpDetachEnded(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb);
VOID LibTCPWfpHoldReceiveFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb);
VOID LibTCPWfpEndConnection(PCONNECTION_ENDPOINT Connection, err_t Error);
