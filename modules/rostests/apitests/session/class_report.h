/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Share class object registrations and lookups between the session API test and its COM child
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#include "child_report.h"

#define CLASS_SERVICE_NAME L"LiberNTClassProbe"

static const CLSID CLSID_SessionClass = { 0x7d3f2a91, 0x4c58, 0x4e0b, { 0x9a, 0x61, 0x2f, 0x8c, 0x0d, 0x5e, 0x73, 0xb4 } };
static const CLSID CLSID_ServiceClass = { 0x1e6b9c47, 0x83d2, 0x4a5f, { 0xb0, 0x3e, 0x6c, 0x91, 0x27, 0xd8, 0x4f, 0x0a } };
static const GUID APPID_ServiceClass = { 0x5a94e1c3, 0x2b7f, 0x4d86, { 0x8e, 0x15, 0xc7, 0x40, 0x9b, 0x6a, 0xd2, 0x38 } };
static const CLSID CLSID_InteractiveClass = { 0xb83c6e15, 0x5d29, 0x4f7a, { 0x84, 0x0c, 0x93, 0x1e, 0x6f, 0xa2, 0x57, 0xd1 } };
static const GUID APPID_InteractiveClass = { 0xb83c6e15, 0x5d29, 0x4f7a, { 0x84, 0x0c, 0x93, 0x1e, 0x6f, 0xa2, 0x57, 0xd2 } };
static const CLSID CLSID_SystemClass = { 0x2f71a8d6, 0x9e43, 0x4b15, { 0xa7, 0x2d, 0x58, 0xc0, 0x3b, 0x94, 0xe6, 0x1f } };
static const GUID APPID_SystemClass = { 0x2f71a8d6, 0x9e43, 0x4b15, { 0xa7, 0x2d, 0x58, 0xc0, 0x3b, 0x94, 0xe6, 0x20 } };

typedef struct _CLASS_LOOKUP
{
    HRESULT Get;
    HRESULT Create;
    DWORD ServerPid;
    DWORD ServerSession;
} CLASS_LOOKUP;

typedef struct _CLASS_CHILD_REPORT
{
    DWORD SessionId;
    DWORD ProcessId;
    DWORD Sequence;
    HRESULT Register;
    CLASS_LOOKUP Session;
    CLASS_LOOKUP Interactive;
    CLASS_LOOKUP Service;
    CLASS_LOOKUP ServiceRunning;
    CLASS_LOOKUP System;
} CLASS_CHILD_REPORT;
