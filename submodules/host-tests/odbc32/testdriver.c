/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The driver of the API tests under names that do not clash with the driver manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <string.h>
#include <wchar.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>

#define DllMain DriverMain
#define SQLAllocHandle DriverSQLAllocHandle
#define SQLFreeHandle DriverSQLFreeHandle
#define SQLSetEnvAttr DriverSQLSetEnvAttr
#define SQLSetConnectAttrW DriverSQLSetConnectAttrW
#define SQLGetConnectAttrW DriverSQLGetConnectAttrW
#define SQLDriverConnectW DriverSQLDriverConnectW
#define SQLBrowseConnectW DriverSQLBrowseConnectW
#define SQLConnectW DriverSQLConnectW
#define SQLDisconnect DriverSQLDisconnect
#define SQLGetInfoW DriverSQLGetInfoW
#define SQLSetStmtAttrW DriverSQLSetStmtAttrW
#define SQLGetStmtAttrW DriverSQLGetStmtAttrW
#define SQLGetDescFieldW DriverSQLGetDescFieldW
#define SQLSetDescFieldW DriverSQLSetDescFieldW
#define SQLSetCursorNameW DriverSQLSetCursorNameW
#define SQLGetDescRecW DriverSQLGetDescRecW
#define SQLGetDiagRecW DriverSQLGetDiagRecW
#define SQLGetDiagFieldW DriverSQLGetDiagFieldW
#define SQLColAttributeW DriverSQLColAttributeW
#define SQLDescribeColW DriverSQLDescribeColW
#define SQLGetCursorNameW DriverSQLGetCursorNameW
#define SQLNativeSqlW DriverSQLNativeSqlW
#define SQLPrepareW DriverSQLPrepareW
#define SQLExecDirectW DriverSQLExecDirectW
#define SQLNumResultCols DriverSQLNumResultCols
#define SQLFreeStmt DriverSQLFreeStmt
#define SQLCloseCursor DriverSQLCloseCursor
#define SQLTablesW DriverSQLTablesW
#define SQLColumnsW DriverSQLColumnsW
#include "modules/rostests/apitests/odbc32/driver.c"
#undef DllMain
#undef SQLAllocHandle
#undef SQLFreeHandle
#undef SQLSetEnvAttr
#undef SQLSetConnectAttrW
#undef SQLGetConnectAttrW
#undef SQLDriverConnectW
#undef SQLBrowseConnectW
#undef SQLConnectW
#undef SQLDisconnect
#undef SQLGetInfoW
#undef SQLSetStmtAttrW
#undef SQLGetStmtAttrW
#undef SQLGetDescFieldW
#undef SQLSetDescFieldW
#undef SQLSetCursorNameW
#undef SQLGetDescRecW
#undef SQLGetDiagRecW
#undef SQLGetDiagFieldW
#undef SQLColAttributeW
#undef SQLDescribeColW
#undef SQLGetCursorNameW
#undef SQLNativeSqlW
#undef SQLPrepareW
#undef SQLExecDirectW
#undef SQLNumResultCols
#undef SQLFreeStmt
#undef SQLCloseCursor
#undef SQLTablesW
#undef SQLColumnsW

#define FUNCTION(Name) { #Name, (FARPROC)Driver##Name }

FARPROC FindDriverFunction(const char *Name)
{
    static const struct { const char *Name; FARPROC Function; } Functions[] =
    {
        FUNCTION(SQLAllocHandle),
        FUNCTION(SQLFreeHandle),
        FUNCTION(SQLSetEnvAttr),
        FUNCTION(SQLSetConnectAttrW),
        FUNCTION(SQLGetConnectAttrW),
        FUNCTION(SQLDriverConnectW),
        FUNCTION(SQLBrowseConnectW),
        FUNCTION(SQLConnectW),
        FUNCTION(SQLDisconnect),
        FUNCTION(SQLGetInfoW),
        FUNCTION(SQLSetStmtAttrW),
        FUNCTION(SQLGetStmtAttrW),
        FUNCTION(SQLGetDescFieldW),
        FUNCTION(SQLSetDescFieldW),
        FUNCTION(SQLSetCursorNameW),
        FUNCTION(SQLGetDescRecW),
        FUNCTION(SQLGetDiagRecW),
        FUNCTION(SQLGetDiagFieldW),
        FUNCTION(SQLColAttributeW),
        FUNCTION(SQLDescribeColW),
        FUNCTION(SQLGetCursorNameW),
        FUNCTION(SQLNativeSqlW),
        FUNCTION(SQLPrepareW),
        FUNCTION(SQLExecDirectW),
        FUNCTION(SQLNumResultCols),
        FUNCTION(SQLFreeStmt),
        FUNCTION(SQLCloseCursor),
        FUNCTION(SQLTablesW),
        FUNCTION(SQLColumnsW),
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Functions); Index++)
    {
        if (!strcmp(Functions[Index].Name, Name))
            return Functions[Index].Function;
    }
    return NULL;
}
