/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network worker interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/include/chew.h
 * COPYRIGHT:       See COPYING in the top level directory
 * PROGRAMMERS:     arty (ayerkes@speakeasy.net)
 */

#pragma once

NTSTATUS ChewInit(PDEVICE_OBJECT Device);
VOID ChewShutdown(VOID);
BOOLEAN ChewCreate(VOID (*Run)(PVOID), PVOID Context);
BOOLEAN ChewCreateHighPriority(VOID (*Run)(PVOID), PVOID Context);
