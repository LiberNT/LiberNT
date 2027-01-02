/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wide programs work with a driver that has only the ANSI functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

#define TEXT_LENGTH ((SQLSMALLINT)(sizeof(ANSI_DRIVER_TEXT) - 1))
#define GUARD 0xCCCC

static DRIVER_CALL *Call;
static SQLHDBC Connection;
static SQLHSTMT Statement;
static WCHAR Out[40];

/* A buffer of Size characters holds the text from First on, its end is there and nothing behind the buffer was changed */
static void
CheckBuffer(const char *Name, SQLLEN Length, SQLLEN Size, SQLLEN First)
{
    SQLLEN Index, Stored = min(Size, TEXT_LENGTH - First + 1);
    BOOL Same = TRUE, Touched = FALSE;

    for (Index = 0; Index < Stored - 1; Index++)
        Same = Same && Out[Index] == (WCHAR)ANSI_DRIVER_TEXT[First + Index];
    for (Index = Size; Index < (SQLLEN)ARRAYSIZE(Out); Index++)
        Touched = Touched || Out[Index] != GUARD;
    ok(Same, "%s, %Id: the text is wrong\n", Name, (ptrdiff_t)Length);
    ok(!Stored || !Out[Stored - 1], "%s, %Id: the text has no end\n", Name, (ptrdiff_t)Length);
    ok(!Touched, "%s, %Id: something behind the buffer was changed\n", Name, (ptrdiff_t)Length);
}

static void
Clear(void)
{
    memset(Out, 0xCC, sizeof(Out));
    ZeroMemory(Call, sizeof(*Call));
}

static void
TestConnect(SQLHENV Environment)
{
    static const SQLSMALLINT Lengths[] = { 0, 1, 2, 8, 14, 15, 16, 40 };
    SQLRETURN Result;
    SQLSMALLINT Needed;
    ULONG Index;

    for (Index = 0; Index <= ARRAYSIZE(Lengths); Index++)
    {
        SQLSMALLINT Length = Index < ARRAYSIZE(Lengths) ? Lengths[Index] : 0;

        SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
        Clear();
        Needed = 0;
        Result = SQLDriverConnectW(Connection, NULL, (SQLWCHAR *)L"DSN=lntwide;UID=me", SQL_NTS,
                                   Index < ARRAYSIZE(Lengths) ? Out : NULL, Length, &Needed, SQL_DRIVER_NOPROMPT);
        ok(Result == (Length && Length <= TEXT_LENGTH ? SQL_SUCCESS_WITH_INFO : SQL_SUCCESS), "Connect, %d: returned %d\n", Length, Result);
        ok(Needed == TEXT_LENGTH, "Connect, %d: the length is %d\n", Length, Needed);
        CheckBuffer("Connect", Length, Length, 0);
        SQLDisconnect(Connection);
        SQLFreeHandle(SQL_HANDLE_DBC, Connection);
    }

    SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
    Clear();
    Result = SQLDriverConnectW(Connection, NULL, (SQLWCHAR *)L"DSN=lntwide", SQL_NTS, Out, -5, &Needed, SQL_DRIVER_NOPROMPT);
    ok(Result == SQL_ERROR, "Connect, -5: returned %d\n", Result);
    ok(Out[0] == GUARD, "Connect, -5: the buffer was changed\n");
}

static void
TestInformation(void)
{
    static const SQLSMALLINT Lengths[] = { 0, 1, 2, 3, 8, 28, 29, 30, 80 };
    static const SQLUSMALLINT Types[] = { SQL_DBMS_NAME, SQL_USER_NAME };
    SQLRETURN Result;
    SQLSMALLINT Needed, Length;
    ULONG Index, Type;

    for (Type = 0; Type < ARRAYSIZE(Types); Type++)
    {
        for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
        {
            Length = Lengths[Index];
            Clear();
            Needed = 0;
            Result = SQLGetInfoW(Connection, Types[Type], Out, Length, &Needed);
            ok(Call->Field == Types[Type], "Information, %d: the driver was asked for %u\n", Length, Call->Field);
            ok(Result == (Length && Length < 30 ? SQL_SUCCESS_WITH_INFO : SQL_SUCCESS), "Information, %d: returned %d\n", Length, Result);
            ok(Needed == TEXT_LENGTH * 2, "Information, %d: the length is %d\n", Length, Needed);
            CheckBuffer("Information", Length, Length / 2, 0);
        }
        for (Length = 0; Length <= 20; Length += 20)
        {
            Needed = 0;
            Result = SQLGetInfoW(Connection, Types[Type], NULL, Length, &Needed);
            ok(Result == SQL_SUCCESS, "No buffer, %d: returned %d\n", Length, Result);
            ok(Needed == TEXT_LENGTH * 2, "No buffer, %d: the length is %d\n", Length, Needed);
        }
    }

    Clear();
    Result = SQLGetInfoW(Connection, SQL_DBMS_NAME, Out, -5, &Needed);
    ok(Result == SQL_ERROR, "Information, -5: returned %d\n", Result);
    ok(!Call->Function[0], "Information, -5: the driver was asked for %s\n", Call->Function);
    Clear();
    Needed = 0;
    Result = SQLGetInfoW(Connection, SQL_MAX_COLUMN_NAME_LEN, Out, 0, &Needed);
    ok(Result == SQL_SUCCESS, "A number returned %d\n", Result);
    ok(Out[0] == 2 && Out[1] == GUARD, "The number is %x %x\n", Out[0], Out[1]);
    ok(Needed == 2, "The length of the number is %d\n", Needed);
}

static void
TestData(void)
{
    static const SQLLEN Lengths[] = { 0, 2, 3, 8, 28, 29, 30, 40, 80 };
    SQLLEN Needed, Length, Size, Position;
    SQLRETURN Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        Length = Lengths[Index];
        Size = Length / 2;
        SQLFetch(Statement);
        for (Position = 0; Position < TEXT_LENGTH; Position += Size - 1)
        {
            Clear();
            Needed = 0;
            Result = SQLGetData(Statement, 1, SQL_C_WCHAR, Out, Length, &Needed);
            ok(Result == (TEXT_LENGTH - Position < Size ? SQL_SUCCESS : SQL_SUCCESS_WITH_INFO),
               "Data, %Id at %Id: returned %d\n", (ptrdiff_t)Length, (ptrdiff_t)Position, Result);
            ok(Needed == (TEXT_LENGTH - Position) * 2,
               "Data, %Id at %Id: the length is %Id\n", (ptrdiff_t)Length, (ptrdiff_t)Position, (ptrdiff_t)Needed);
            if (Size < 2)
                break;
            /* Characters behind the end of the last part may change */
            if (Position == 0)
                CheckBuffer("Data", Length, Size, 0);
            else
                ok(Out[0] == (WCHAR)ANSI_DRIVER_TEXT[Position],
                   "Data, %Id at %Id: the text starts with %x\n", (ptrdiff_t)Length, (ptrdiff_t)Position, Out[0]);
        }
        if (Size == 1)
            CheckBuffer("Data", Length, Size, 0);
        if (!Size)
            ok(Out[0] == GUARD, "Data, %Id: the buffer was changed\n", (ptrdiff_t)Length);
    }

    SQLFetch(Statement);
    Clear();
    Result = SQLGetData(Statement, 2, SQL_C_WCHAR, Out, 40, &Needed);
    ok(Result == SQL_SUCCESS, "Null data returned %d\n", Result);
    ok(Needed == SQL_NULL_DATA, "The length of null data is %Id\n", (ptrdiff_t)Needed);
    ok(Out[0] == GUARD, "Null data changed the buffer\n");

    SQLFetch(Statement);
    for (Position = 0; Position < TEXT_LENGTH; Position += 3)
    {
        Clear();
        Result = SQLGetData(Statement, 3, SQL_C_WCHAR, Out, 8, &Needed);
        ok(Result == (TEXT_LENGTH - Position < 4 ? SQL_SUCCESS : SQL_SUCCESS_WITH_INFO),
           "Unknown length at %Id: returned %d\n", (ptrdiff_t)Position, Result);
        CheckBuffer("Unknown length", Position, 4, Position);
    }

    SQLFetch(Statement);
    Clear();
    Result = SQLGetData(Statement, 1, SQL_C_WCHAR, Out, 40, NULL);
    ok(Result == SQL_SUCCESS, "Data without a length returned %d\n", Result);
    CheckBuffer("Data without a length", 40, 20, 0);

    SQLFetch(Statement);
    ZeroMemory(Call, sizeof(*Call));
    Result = SQLGetData(Statement, 1, SQL_C_WCHAR, NULL, 0, &Needed);
    ok(Result == SQL_ERROR, "Data without a buffer returned %d\n", Result);
    ok(!Call->Function[0], "Data without a buffer: the driver was asked for %s\n", Call->Function);
    Result = SQLGetData(Statement, 1, SQL_C_WCHAR, Out, -5, &Needed);
    ok(Result == SQL_ERROR, "Data, -5: returned %d\n", Result);
    ok(!Call->Function[0], "Data, -5: the driver was asked for %s\n", Call->Function);
}

static void
TestErrors(void)
{
    static const SQLSMALLINT Lengths[] = { 0, 1, 4, 14, 15, 40 };
    SQLWCHAR State[6];
    SQLSMALLINT Needed;
    SQLINTEGER Error;
    SQLRETURN Result, Expected;
    SQLLEN DataLength;
    char Data[4];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        SQLFetch(Statement);
        Result = SQLGetData(Statement, 1, SQL_C_CHAR, Data, sizeof(Data), &DataLength);
        ok(Result == SQL_SUCCESS_WITH_INFO, "Cut data returned %d\n", Result);
        Expected = Lengths[Index] > TEXT_LENGTH ? SQL_SUCCESS : SQL_SUCCESS_WITH_INFO;

        Clear();
        ZeroMemory(State, sizeof(State));
        Result = SQLGetDiagRecW(SQL_HANDLE_STMT, Statement, 1, State, &Error, Out, Lengths[Index], &Needed);
        ok(!Lengths[Index] || Result == Expected, "Record, %d: returned %d\n", Lengths[Index], Result);
        ok(SQL_SUCCEEDED(Result), "Record, %d: returned %d\n", Lengths[Index], Result);
        ok(Needed == TEXT_LENGTH, "Record, %d: the length is %d\n", Lengths[Index], Needed);
        ok(Error == DRIVER_NUMBER + 1, "Record, %d: the number is %lx\n", Lengths[Index], Error);
        ok(!wcsncmp(State, L"01000", 6), "Record, %d: the state is %S\n", Lengths[Index], State);
        CheckBuffer("Record", Lengths[Index], Lengths[Index], 0);

        Clear();
        ZeroMemory(State, sizeof(State));
        Result = SQLErrorW(NULL, NULL, Statement, State, &Error, Out, Lengths[Index], &Needed);
        ok(SQL_SUCCEEDED(Result), "Error, %d: returned %d\n", Lengths[Index], Result);
        ok(Needed == TEXT_LENGTH, "Error, %d: the length is %d\n", Lengths[Index], Needed);
        ok(Error == DRIVER_NUMBER + 1, "Error, %d: the number is %lx\n", Lengths[Index], Error);
        ok(!wcsncmp(State, L"01000", 6), "Error, %d: the state is %S\n", Lengths[Index], State);
        CheckBuffer("Error", Lengths[Index], Lengths[Index], 0);
    }

    Result = SQLErrorW(NULL, NULL, Statement, State, &Error, Out, ARRAYSIZE(Out), &Needed);
    ok(Result == SQL_SUCCESS, "The second message returned %d\n", Result);
    ok(!wcsncmp(State, L"01S02", 6), "The second message has the state %S\n", State);
    Result = SQLErrorW(NULL, NULL, Statement, State, &Error, Out, ARRAYSIZE(Out), &Needed);
    ok(Result == SQL_NO_DATA, "The third message returned %d\n", Result);
    ok(!wcsncmp(State, L"00000", 6), "The third message has the state %S\n", State);
}

START_TEST(AnsiDriver)
{
    SQLHENV Environment;
    SQLRETURN Result;

    Call = RegisterAnsiDriver();
    if (!Call)
        return;
    SQLAllocHandle(SQL_HANDLE_ENV, NULL, &Environment);
    SQLSetEnvAttr(Environment, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);
    TestConnect(Environment);
    Result = SQLDriverConnectW(Connection, NULL, (SQLWCHAR *)L"DSN=lntwide", SQL_NTS, NULL, 0, NULL, SQL_DRIVER_NOPROMPT);
    ok(Result == SQL_SUCCESS, "Connecting returned %d\n", Result);
    if (Result == SQL_SUCCESS)
    {
        TestInformation();
        Result = SQLAllocHandle(SQL_HANDLE_STMT, Connection, &Statement);
        ok(Result == SQL_SUCCESS, "The statement returned %d\n", Result);
        Result = SQLExecDirectA(Statement, (SQLCHAR *)"select", SQL_NTS);
        ok(Result == SQL_SUCCESS, "Executing returned %d\n", Result);
        TestData();
        TestErrors();
        SQLFreeHandle(SQL_HANDLE_STMT, Statement);
        SQLDisconnect(Connection);
    }
    SQLFreeHandle(SQL_HANDLE_DBC, Connection);
    SQLFreeHandle(SQL_HANDLE_ENV, Environment);
    UnregisterDriver();
}
