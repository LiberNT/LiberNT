/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ANSI driver of the API tests under names that do not clash with the driver manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <string.h>
#include <wchar.h>
#include <sql.h>
#include <sqlext.h>

#define DllMain AnsiDllMain
#define GetDriverCall AnsiGetDriverCall
#define SQLAllocHandle AnsiSQLAllocHandle
#define SQLFreeHandle AnsiSQLFreeHandle
#define SQLSetEnvAttr AnsiSQLSetEnvAttr
#define SQLSetConnectAttr AnsiSQLSetConnectAttr
#define SQLConnect AnsiSQLConnect
#define SQLDriverConnect AnsiSQLDriverConnect
#define SQLDisconnect AnsiSQLDisconnect
#define SQLGetInfo AnsiSQLGetInfo
#define SQLGetStmtAttr AnsiSQLGetStmtAttr
#define SQLSetStmtAttr AnsiSQLSetStmtAttr
#define SQLGetDiagRec AnsiSQLGetDiagRec
#define SQLExecDirect AnsiSQLExecDirect
#define SQLNumResultCols AnsiSQLNumResultCols
#define SQLFetch AnsiSQLFetch
#define SQLGetData AnsiSQLGetData
#define SQLFreeStmt AnsiSQLFreeStmt
#define SQLCloseCursor AnsiSQLCloseCursor
#include "modules/rostests/apitests/odbc32/ansidrv.c"
#undef DllMain
#undef GetDriverCall
#undef SQLAllocHandle
#undef SQLFreeHandle
#undef SQLSetEnvAttr
#undef SQLSetConnectAttr
#undef SQLConnect
#undef SQLDriverConnect
#undef SQLDisconnect
#undef SQLGetInfo
#undef SQLGetStmtAttr
#undef SQLSetStmtAttr
#undef SQLGetDiagRec
#undef SQLExecDirect
#undef SQLNumResultCols
#undef SQLFetch
#undef SQLGetData
#undef SQLFreeStmt
#undef SQLCloseCursor

#define FUNCTION(Name) { #Name, (FARPROC)Ansi##Name }

FARPROC FindAnsiDriverFunction(const char *Name)
{
    static const struct { const char *Name; FARPROC Function; } Functions[] =
    {
        FUNCTION(SQLAllocHandle),
        FUNCTION(SQLFreeHandle),
        FUNCTION(SQLSetEnvAttr),
        FUNCTION(SQLSetConnectAttr),
        FUNCTION(SQLConnect),
        FUNCTION(SQLDriverConnect),
        FUNCTION(SQLDisconnect),
        FUNCTION(SQLGetInfo),
        FUNCTION(SQLGetStmtAttr),
        FUNCTION(SQLSetStmtAttr),
        FUNCTION(SQLGetDiagRec),
        FUNCTION(SQLExecDirect),
        FUNCTION(SQLNumResultCols),
        FUNCTION(SQLFetch),
        FUNCTION(SQLGetData),
        FUNCTION(SQLFreeStmt),
        FUNCTION(SQLCloseCursor),
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Functions); Index++)
    {
        if (!strcmp(Functions[Index].Name, Name))
            return Functions[Index].Function;
    }
    return NULL;
}
