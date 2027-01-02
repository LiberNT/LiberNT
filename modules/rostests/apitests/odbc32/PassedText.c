/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The texts and names of the ANSI functions reach a driver that has only the wide functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

#undef SQLColAttributes

static DRIVER_CALL *Call;
static SQLHDBC Connection;
static SQLHSTMT Statement;
static SQLHDESC Descriptor;

static void
Check(const char *Name, SQLRETURN Result, const char *Function, ULONG Index, const WCHAR *Text, SQLINTEGER Length)
{
    ok(Result == SQL_SUCCESS, "%s: returned %d\n", Name, Result);
    ok(!strcmp(Call->Function, Function), "%s: the driver was asked for '%s'\n", Name, Call->Function);
    ok(Call->HasText[Index] == (Text != NULL), "%s: text %lu is there: %d\n", Name, Index, Call->HasText[Index]);
    ok(!wcscmp(Call->Text[Index], Text ? Text : L""), "%s: text %lu is '%S'\n", Name, Index, Call->Text[Index]);
    ok(Call->TextLength[Index] == Length, "%s: the length of text %lu is %ld\n", Name, Index, Call->TextLength[Index]);
}

static void
CheckRefused(const char *Name, SQLRETURN Result)
{
    ok(Result == SQL_ERROR, "%s: returned %d\n", Name, Result);
    ok(!Call->Function[0], "%s: the driver was asked for '%s'\n", Name, Call->Function);
}

#define CALL(Expression) (ZeroMemory(Call, sizeof(*Call)), (Expression))
#define A(Text) ((SQLCHAR *)(Text))

static void
TestTables(void)
{
    SQLRETURN Result;

    Result = CALL(SQLTablesA(Statement, NULL, 0, NULL, SQL_NTS, A("table"), SQL_NTS, A("types"), 4));
    Check("Tables", Result, "SQLTablesW", 0, NULL, 0);
    Check("Tables", Result, "SQLTablesW", 1, NULL, SQL_NTS);
    Check("Tables", Result, "SQLTablesW", 2, L"table", SQL_NTS);
    Check("Tables", Result, "SQLTablesW", 3, L"type", 4);
    SQLFreeStmt(Statement, SQL_CLOSE);

    Result = CALL(SQLTablesA(Statement, A("a"), 0, A("b"), 1, NULL, 0, NULL, 0));
    Check("Empty catalog", Result, "SQLTablesW", 0, L"", 0);
    Check("Empty catalog", Result, "SQLTablesW", 1, L"b", 1);
    Check("Empty catalog", Result, "SQLTablesW", 2, NULL, 0);
    Check("Empty catalog", Result, "SQLTablesW", 3, NULL, 0);
    SQLFreeStmt(Statement, SQL_CLOSE);

    Result = CALL(SQLColumnsA(Statement, NULL, 0, NULL, 0, A("table"), SQL_NTS, NULL, 0));
    Check("Columns", Result, "SQLColumnsW", 0, NULL, 0);
    Check("Columns", Result, "SQLColumnsW", 2, L"table", SQL_NTS);
    Check("Columns", Result, "SQLColumnsW", 3, NULL, 0);
    SQLFreeStmt(Statement, SQL_CLOSE);

    CheckRefused("Tables with a wrong length", CALL(SQLTablesA(Statement, A("a"), -5, NULL, 0, NULL, 0, NULL, 0)));
}

static void
TestStatements(void)
{
    SQLRETURN Result;

    Check("Prepare", CALL(SQLPrepareA(Statement, A("select"), SQL_NTS)), "SQLPrepareW", 0, L"select", SQL_NTS);
    Check("Prepare, 3", CALL(SQLPrepareA(Statement, A("select"), 3)), "SQLPrepareW", 0, L"sel", 3);
    CheckRefused("Prepare, -5", CALL(SQLPrepareA(Statement, A("select"), -5)));
    CheckRefused("Prepare nothing", CALL(SQLPrepareA(Statement, NULL, SQL_NTS)));
    Result = CALL(SQLExecDirectA(Statement, A("select"), 3));
    Check("Execute", Result, "SQLExecDirectW", 0, L"sel", 3);
    SQLFreeStmt(Statement, SQL_CLOSE);

    Check("Cursor", CALL(SQLSetCursorNameA(Statement, A("cursor"), SQL_NTS)), "SQLSetCursorNameW", 0, L"cursor", SQL_NTS);
    Check("Cursor, 3", CALL(SQLSetCursorNameA(Statement, A("cursor"), 3)), "SQLSetCursorNameW", 0, L"cur", 3);
    CheckRefused("Cursor, -5", CALL(SQLSetCursorNameA(Statement, A("cursor"), -5)));
    CheckRefused("No cursor name", CALL(SQLSetCursorNameA(Statement, NULL, SQL_NTS)));

    Check("Native", CALL(SQLNativeSqlA(Connection, A("native"), SQL_NTS, NULL, 0, NULL)), "SQLNativeSqlW", 0, L"native", SQL_NTS);
    Check("Native, 3", CALL(SQLNativeSqlA(Connection, A("native"), 3, NULL, 0, NULL)), "SQLNativeSqlW", 0, L"nat", 3);
    CheckRefused("Native, -5", CALL(SQLNativeSqlA(Connection, A("native"), -5, NULL, 0, NULL)));
    CheckRefused("Native nothing", CALL(SQLNativeSqlA(Connection, NULL, SQL_NTS, NULL, 0, NULL)));
}

static void
TestAttributes(void)
{
    static const struct { SQLINTEGER Length; const WCHAR *Text; SQLINTEGER Passed, Bytes; } Values[] =
    {
        { SQL_NTS, L"value", SQL_NTS, SQL_NTS }, { 3, L"val", 3, 6 },
    };
    SQLRETURN Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        Result = CALL(SQLSetDescFieldA(Descriptor, 1, SQL_DESC_NAME, (void *)"value", Values[Index].Length));
        Check("Descriptor name", Result, "SQLSetDescFieldW", 0, Values[Index].Text, Values[Index].Passed);
        ok(Call->BufferLength == Values[Index].Bytes, "Descriptor name %lu: %ld bytes\n", Index, Call->BufferLength);
        Result = CALL(SQLSetStmtAttrA(Statement, DRIVER_TEXT_ATTRIBUTE, (void *)"value", Values[Index].Length));
        Check("Statement attribute", Result, "SQLSetStmtAttrW", 0, Values[Index].Text, Values[Index].Passed);
        ok(Call->BufferLength == Values[Index].Bytes, "Statement attribute %lu: %ld bytes\n", Index, Call->BufferLength);
        Result = CALL(SQLSetConnectAttrA(Connection, SQL_ATTR_CURRENT_CATALOG, (void *)"value", Values[Index].Length));
        Check("Catalog", Result, "SQLSetConnectAttrW", 0, Values[Index].Text, (SQLINTEGER)wcslen(Values[Index].Text));
        ok(Call->BufferLength == (SQLINTEGER)wcslen(Values[Index].Text) * 2, "Catalog %lu: %ld bytes\n", Index, Call->BufferLength);
    }
    CheckRefused("Catalog, -5", CALL(SQLSetConnectAttrA(Connection, SQL_ATTR_CURRENT_CATALOG, (void *)"catalog", -5)));

    CALL(SQLSetStmtAttrA(Statement, DRIVER_TEXT_ATTRIBUTE, (void *)5, SQL_IS_INTEGER));
    ok(Call->Buffer == (void *)5, "The number is %p\n", Call->Buffer);
    ok(Call->BufferLength == SQL_IS_INTEGER, "The length of the number is %ld\n", Call->BufferLength);
}

START_TEST(PassedText)
{
    static const struct { const char *User; SQLSMALLINT UserLength; const char *Password; SQLSMALLINT PasswordLength; } Logins[] =
    {
        { NULL, 0, NULL, 0 }, { "user", 4, "password", 4 }, { "u", SQL_NTS, NULL, SQL_NTS },
    };
    SQLHENV Environment;
    SQLRETURN Result;
    ULONG Index;

    Call = RegisterDriver();
    if (!Call)
        return;
    SQLAllocHandle(SQL_HANDLE_ENV, NULL, &Environment);
    SQLSetEnvAttr(Environment, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);

    for (Index = 0; Index < ARRAYSIZE(Logins); Index++)
    {
        SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
        Result = CALL(SQLConnectA(Connection, A("lntwide123"), 7, A(Logins[Index].User), Logins[Index].UserLength,
                                  A(Logins[Index].Password), Logins[Index].PasswordLength));
        Check("Connect", Result, "SQLConnectW", 0, L"lntwide", 7);
        Check("User", Result, "SQLConnectW", 1, Index == 0 ? NULL : Index == 1 ? L"user" : L"u", Logins[Index].UserLength);
        Check("Password", Result, "SQLConnectW", 2, Index == 1 ? L"pass" : NULL, Logins[Index].PasswordLength);
        SQLDisconnect(Connection);
        SQLFreeHandle(SQL_HANDLE_DBC, Connection);
    }

    SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
    CheckRefused("Connect to nothing", CALL(SQLConnectA(Connection, NULL, 0, NULL, 0, NULL, 0)));
    CheckRefused("Connect to a wrong length", CALL(SQLConnectA(Connection, A("lntwide"), 3, NULL, 0, NULL, 0)));
    Result = CALL(SQLConnectW(Connection, L"lntwide123", 7, NULL, 0, NULL, 0));
    ok(Result == SQL_SUCCESS, "The wide connection returned %d\n", Result);
    if (Result == SQL_SUCCESS)
    {
        SQLAllocHandle(SQL_HANDLE_STMT, Connection, &Statement);
        SQLGetStmtAttrA(Statement, SQL_ATTR_IMP_PARAM_DESC, &Descriptor, SQL_IS_POINTER, NULL);
        TestAttributes();
        TestTables();
        TestStatements();
        SQLFreeHandle(SQL_HANDLE_STMT, Statement);
        SQLDisconnect(Connection);
    }
    SQLFreeHandle(SQL_HANDLE_DBC, Connection);
    SQLFreeHandle(SQL_HANDLE_ENV, Environment);
    UnregisterDriver();
}
