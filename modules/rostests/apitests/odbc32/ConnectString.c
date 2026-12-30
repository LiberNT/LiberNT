/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The driver manager finds the driver of a connection string and brings the string in order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

#define DRIVER "DRIVER={LiberNT wide test}"

typedef enum _CONNECTOR { DriverConnectA, BrowseConnectA, DriverConnectW, BrowseConnectW, Connectors } CONNECTOR;

static const char *const Names[Connectors] = { "SQLDriverConnectA", "SQLBrowseConnectA", "SQLDriverConnectW", "SQLBrowseConnectW" };

static SQLRETURN
Connect(SQLHDBC Connection, CONNECTOR Connector, const char *Text, SQLSMALLINT Length, void *Out, SQLSMALLINT *Needed)
{
    WCHAR Wide[256] = L"";

    MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, ARRAYSIZE(Wide));
    switch (Connector)
    {
        case DriverConnectA:
            return SQLDriverConnectA(Connection, NULL, (SQLCHAR *)Text, Length, Out, 20, Needed, SQL_DRIVER_NOPROMPT);
        case BrowseConnectA:
            return SQLBrowseConnectA(Connection, (SQLCHAR *)Text, Length, Out, 20, Needed);
        case DriverConnectW:
            return SQLDriverConnectW(Connection, NULL, Wide, Length, Out, 20, Needed, SQL_DRIVER_NOPROMPT);
        default:
            return SQLBrowseConnectW(Connection, Wide, Length, Out, 20, Needed);
    }
}

START_TEST(ConnectString)
{
    static const struct { const char *Text; SQLSMALLINT Length; const char *Passed; } Good[] =
    {
        { DRIVER ";", SQL_NTS, DRIVER ";" },
        { DRIVER, SQL_NTS, DRIVER ";" },
        { "Driver=LiberNT wide test", SQL_NTS, DRIVER ";" },
        { "driver={LiberNT wide test};UID=me;PWD={a;b}", SQL_NTS, DRIVER ";UID=me;PWD={a;b};" },
        { "UID=me;" DRIVER ";PWD={a}}b};X=1;", SQL_NTS, DRIVER ";UID=me;PWD={a}}b};X=1;" },
        { "X=1;PWD=p;UID=u;DSN=lntwide", SQL_NTS, "DSN=lntwide;UID=u;PWD=p;X=1;" },
        { "dsn=lntwide;;UID=;", SQL_NTS, "DSN=lntwide;UID=;" },
        { DRIVER ";DSN=lntwide;Z=1", SQL_NTS, DRIVER ";Z=1;" },
        { DRIVER ";DSN=missing", SQL_NTS, DRIVER ";" },
        { "PWD=x;DSN=lntwide;" DRIVER, SQL_NTS, "DSN=lntwide;" DRIVER ";PWD=x;" },
        { "DSN=lntwide;DRIVER={missing}", SQL_NTS, "DSN=lntwide;DRIVER={missing};" },
        { "DSN=lntwide;" DRIVER ";DSN=lntwide", SQL_NTS, "DSN=lntwide;" DRIVER ";" },
        { "DSN=other;DSN=lntwide", SQL_NTS, "DSN=lntwide;" },
        { "DRIVER={other};" DRIVER, SQL_NTS, DRIVER ";" },
        { DRIVER ";UID=a;X=1;uid=b", SQL_NTS, DRIVER ";UID=b;X=1;" },
        { DRIVER ";X=1;X=2;x=3", SQL_NTS, DRIVER ";X=1;X=2;x=3;" },
        { DRIVER ";tail", SQL_NTS, DRIVER ";" },
        { DRIVER ";tail;X=1", SQL_NTS, DRIVER ";tail;X=1;" },
        { DRIVER ";=5;X=1", SQL_NTS, DRIVER ";=5;X=1;" },
        { DRIVER ";A={};B=;C=b=c", SQL_NTS, DRIVER ";A={};B=;C=b=c;" },
        { DRIVER ";UID= me ;X = 1", SQL_NTS, DRIVER ";UID= me ;X = 1;" },
        { DRIVER " ; UID=1", SQL_NTS, DRIVER ";UID=1;" },
        { DRIVER ";PWD=a}b;X=1", SQL_NTS, DRIVER ";PWD=a}b;X=1;" },
        { DRIVER ";PWD={a;X=1", SQL_NTS, DRIVER ";PWD={a;X=1;" },
        { DRIVER ";X={a}}", SQL_NTS, DRIVER ";X={a}};" },
        { DRIVER ";UID=me;more", 34, DRIVER ";UID=me;" },
        { DRIVER ";UID=me;more", 30, DRIVER ";" },
        { DRIVER, 26, DRIVER ";" },
        { DRIVER ";", 200, DRIVER ";" },
        { DRIVER ";PWD={a}", 33, DRIVER ";PWD={a;" },
        { "DSN=lntwide", 11, "DSN=lntwide;" },
    };
    static const struct { const char *Text; SQLSMALLINT Length; } Bad[] =
    {
        { DRIVER ";PWD={a}b;X=1", SQL_NTS },
        { DRIVER "x", SQL_NTS },
        { "DRIVER={LiberNT wide test", SQL_NTS },
        { " DRIVER = {LiberNT wide test}", SQL_NTS },
        { "tail;" DRIVER, SQL_NTS },
        { "DSN={lntwide}", SQL_NTS },
        { "DSN=missing", SQL_NTS },
        { "DSN=missing;" DRIVER, SQL_NTS },
        { "DSN=;" DRIVER, SQL_NTS },
        { "DSN=lntwide;" DRIVER ";DSN=missing", SQL_NTS },
        { DRIVER ";DRIVER={other}", SQL_NTS },
        { "DRIVER={missing}", SQL_NTS },
        { "UID=me", SQL_NTS },
        { "", SQL_NTS },
        { DRIVER ";", 0 },
        { DRIVER ";", -5 },
    };
    WCHAR Expected[64], Out[20];
    CONNECTOR Connector;
    DRIVER_CALL *Call;
    SQLHENV Environment;
    SQLHDBC Connection;
    SQLSMALLINT Needed;
    SQLINTEGER Length;
    SQLRETURN Result;
    ULONG Index;

    Call = RegisterDriver();
    if (!Call)
        return;
    SQLAllocHandle(SQL_HANDLE_ENV, NULL, &Environment);
    SQLSetEnvAttr(Environment, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);

    for (Connector = DriverConnectA; Connector < Connectors; Connector++)
    {
        for (Index = 0; Index < ARRAYSIZE(Good); Index++)
        {
            Result = SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
            ok(Result == SQL_SUCCESS, "The connection returned %d\n", Result);
            ZeroMemory(Call, sizeof(*Call));
            ZeroMemory(Out, sizeof(Out));
            Needed = 0;
            Result = Connect(Connection, Connector, Good[Index].Text, Good[Index].Length, Out, &Needed);
            ok(Result == SQL_SUCCESS, "%s '%s', %d: returned %d\n", Names[Connector], Good[Index].Text, Good[Index].Length, Result);
            MultiByteToWideChar(CP_ACP, 0, Good[Index].Passed, -1, Expected, ARRAYSIZE(Expected));
            ok(!wcscmp(Call->Text[0], Expected), "%s '%s', %d: the driver got '%S'\n", Names[Connector], Good[Index].Text,
               Good[Index].Length, Call->Text[0]);
            Length = Connector == BrowseConnectA || Connector == BrowseConnectW ? (SQLINTEGER)strlen(Good[Index].Passed) : SQL_NTS;
            ok(Call->TextLength[0] == Length, "%s '%s', %d: the driver got the length %ld\n", Names[Connector], Good[Index].Text,
               Good[Index].Length, Call->TextLength[0]);
            ok(Needed == ARRAYSIZE(DRIVER_TEXT) - 1, "%s '%s', %d: the length is %d\n", Names[Connector], Good[Index].Text,
               Good[Index].Length, Needed);
            if (Connector == DriverConnectA || Connector == BrowseConnectA)
                ok(!strcmp((char *)Out, "Some wide text"), "%s '%s': the text is '%s'\n", Names[Connector], Good[Index].Text, (char *)Out);
            else
                ok(!wcscmp(Out, DRIVER_TEXT), "%s '%s': the text is '%S'\n", Names[Connector], Good[Index].Text, Out);
            SQLDisconnect(Connection);
            SQLFreeHandle(SQL_HANDLE_DBC, Connection);
        }
        for (Index = 0; Index < ARRAYSIZE(Bad); Index++)
        {
            Result = SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
            ok(Result == SQL_SUCCESS, "The connection returned %d\n", Result);
            ZeroMemory(Call, sizeof(*Call));
            Result = Connect(Connection, Connector, Bad[Index].Text, Bad[Index].Length, Out, &Needed);
            ok(Result == SQL_ERROR, "%s '%s', %d: returned %d\n", Names[Connector], Bad[Index].Text, Bad[Index].Length, Result);
            ok(!Call->Function[0], "%s '%s', %d: the driver was asked for %s\n", Names[Connector], Bad[Index].Text, Bad[Index].Length,
               Call->Function);
            SQLFreeHandle(SQL_HANDLE_DBC, Connection);
        }
    }

    SQLFreeHandle(SQL_HANDLE_ENV, Environment);
    UnregisterDriver();
}
