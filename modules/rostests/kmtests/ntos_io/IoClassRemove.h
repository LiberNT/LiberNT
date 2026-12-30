/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Names and codes shared by the mouse class removal fixture and its test
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#define IOCTL_CLASS_REMOVE_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_NEITHER, FILE_ANY_ACCESS)
#define CLASS_REMOVE_NAME L"KmtestMouRemove"
#define CLASS_REMOVE_DEVICE L"\\Device\\" CLASS_REMOVE_NAME
#define CLASS_REMOVE_LINK L"\\DosDevices\\" CLASS_REMOVE_NAME
