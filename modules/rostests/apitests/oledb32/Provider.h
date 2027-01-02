/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     In-process OLE DB provider used by the OLE DB tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <stdio.h>
#include <ole2.h>
#include <msdadc.h>
#include <msdasc.h>
#include <msdaguid.h>
#include <oledb.h>
#include <oledberr.h>

#define PROVIDER_PROGID L"LiberNT.OleDbTest"
#define PROVIDER_NAME   L"LiberNT OLE DB test provider"
#define PROVIDER_CLASS  L"LiberNT OLE DB test class"
#define PROVIDER_CLSID  L"{7C1F3A52-90BE-4D0A-9D41-2E6B15C870F3}"

#define OTHER_PROGID    L"LiberNT.OleDbTestOther"
#define OTHER_CLSID     L"{7C1F3A54-90BE-4D0A-9D41-2E6B15C870F3}"

#define SERVICES_PROGID L"LiberNT.OleDbTestServices"
#define SERVICES_CLSID  L"{7C1F3A56-90BE-4D0A-9D41-2E6B15C870F3}"

#ifdef _WIN64
#define HANDLE_VARTYPE VT_I8
#else
#define HANDLE_VARTYPE VT_I4
#endif

#define DBPROP_TEST_NUMBER 0x1001
#define DBPROP_TEST_TEXT   0x1002
#define DBPROP_TEST_FLAG   0x1003

#ifndef DB_E_BADINITSTRING
#define DB_E_BADINITSTRING ((HRESULT)0x80040E73)
#endif
#ifndef DB_E_BADCONVERTFLAG
#define DB_E_BADCONVERTFLAG ((HRESULT)0x80040E5C)
#endif

extern const CLSID CLSID_TestProvider;
extern const GUID DBPROPSET_TestProvider;

BOOL Provider_Register(void);
void Provider_Unregister(void);
void Provider_Reset(void);
void Provider_ClearLog(void);
void Provider_SetValue(DBPROPID Id, const VARIANT *Value);
IUnknown *Provider_Get(void);
const WCHAR *Provider_Log(void);
void Provider_SetClass(const CLSID *Clsid);
void Provider_Limit(BOOL Limit);
void Provider_AllowSessions(BOOL Allow);
void Provider_SetServices(IUnknown *Services);
