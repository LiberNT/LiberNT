/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the channel device object need from each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* ATAPORT_PORT_DATA.PortFlags: the port has made its DOS name. Somebody else may own a name like it */
#define PORT_FLAG_DOS_LINK_CREATED                0x00000400

/* channame.c */

CODE_SEG("PAGE")
NTSTATUS
AtaChanCreateLinks(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanDeleteLinks(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanEnableInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanDisableInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanDeleteInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

/* channel.c */

CODE_SEG("PAGE")
VOID
AtaChanStop(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanClose(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

CODE_SEG("PAGE")
VOID
AtaChanFree(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);

/* devlist.c */

DECLSPEC_NOINLINE_FROM_PAGED
PATAPORT_DEVICE_EXTENSION
AtaChanTakeDevice(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt);
