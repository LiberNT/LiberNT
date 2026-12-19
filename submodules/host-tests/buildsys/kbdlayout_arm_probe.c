/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout shaped ARM32 DLL linked with the layout link options
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef unsigned short USHORT;
typedef struct { unsigned char Vsc; USHORT Vk; } VSC_VK;
typedef struct { const USHORT *pusVSCtoVK; unsigned char bMaxVSCtoVK; const VSC_VK *pVSCtoVK_E0; const VSC_VK *pVSCtoVK_E1; } TABLES;
static const USHORT ausVK[] = { 0xff, 0x1b, 0x31 };
static VSC_VK aE0VscToVk[] = { { 0x1c, 0x10d }, { 0, 0 } };
static VSC_VK aE1VscToVk[] = { { 0x1d, 0x13 }, { 0, 0 } };
TABLES KbdTables = { ausVK, 3, aE0VscToVk, aE1VscToVk };
TABLES *KbdLayerDescriptor(void) { return &KbdTables; }
