/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of the ANSI functions with and without A stand for the same functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

START_TEST(AnsiNames)
{
    static const char *const Plain[] =
    {
        "SQLColAttributes", "SQLConnect", "SQLDescribeCol", "SQLError", "SQLExecDirect", "SQLGetCursorName", "SQLPrepare",
        "SQLSetCursorName", "SQLColAttribute", "SQLGetConnectAttr", "SQLGetDescField", "SQLGetDescRec", "SQLGetDiagField",
        "SQLGetDiagRec", "SQLGetStmtAttr", "SQLSetConnectAttr", "SQLColumns", "SQLDriverConnect", "SQLGetConnectOption",
        "SQLGetInfo", "SQLGetTypeInfo", "SQLSetConnectOption", "SQLSpecialColumns", "SQLStatistics", "SQLTables",
        "SQLBrowseConnect", "SQLColumnPrivileges", "SQLDataSources", "SQLForeignKeys", "SQLNativeSql", "SQLPrimaryKeys",
        "SQLProcedureColumns", "SQLProcedures", "SQLTablePrivileges", "SQLDrivers", "SQLSetDescField", "SQLSetStmtAttr",
    };
    HMODULE Module = GetModuleHandleW(L"odbc32.dll");
    FARPROC Function, Ansi;
    char Name[40];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Plain); Index++)
    {
        strcpy(Name, Plain[Index]);
        strcat(Name, "A");
        Function = GetProcAddress(Module, Plain[Index]);
        Ansi = GetProcAddress(Module, Name);
        ok(Function != NULL, "%s is missing\n", Plain[Index]);
        ok(Ansi == Function, "%s is %p, not %p\n", Name, Ansi, Function);
    }
}
