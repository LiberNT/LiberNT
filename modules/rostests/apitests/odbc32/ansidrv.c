/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ODBC driver that has only the ANSI functions, returns fixed values and notes its last call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <string.h>
#include <sql.h>
#include <sqlext.h>
#include "driver.h"

static DRIVER_CALL Call;
static ULONG_PTR NextHandle = 0x100;
static SQLLEN Position;

DRIVER_CALL *WINAPI GetDriverCall(void)
{
    return &Call;
}

static void NoteCall(const char *Function, void *Buffer, SQLINTEGER BufferLength)
{
    ZeroMemory(&Call, sizeof(Call));
    strcpy(Call.Function, Function);
    Call.Buffer = Buffer;
    Call.BufferLength = BufferLength;
}

static SQLRETURN ReturnText(const char *Text, SQLCHAR *Buffer, SQLLEN Length, SQLLEN *Needed)
{
    *Needed = strlen(Text);
    if (!Buffer || Length <= 0)
        return Buffer ? SQL_SUCCESS_WITH_INFO : SQL_SUCCESS;
    lstrcpynA((char *)Buffer, Text, (int)Length);
    return Length > *Needed ? SQL_SUCCESS : SQL_SUCCESS_WITH_INFO;
}

static SQLRETURN ReturnShortText(SQLCHAR *Buffer, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    SQLLEN Count;
    SQLRETURN Result = ReturnText(ANSI_DRIVER_TEXT, Buffer, Length, &Count);

    if (Needed)
        *Needed = (SQLSMALLINT)Count;
    return Result;
}

SQLRETURN SQL_API SQLAllocHandle(SQLSMALLINT Type, SQLHANDLE Input, SQLHANDLE *Output)
{
    *Output = (SQLHANDLE)(NextHandle += 0x100);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLFreeHandle(SQLSMALLINT Type, SQLHANDLE Handle)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLSetEnvAttr(SQLHENV Environment, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLSetConnectAttr(SQLHDBC Connection, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLConnect(SQLHDBC Connection, SQLCHAR *Server, SQLSMALLINT ServerLength, SQLCHAR *User,
                             SQLSMALLINT UserLength, SQLCHAR *Password, SQLSMALLINT PasswordLength)
{
    NoteCall("SQLConnect", NULL, 0);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLDriverConnect(SQLHDBC Connection, SQLHWND Window, SQLCHAR *Input, SQLSMALLINT InputLength,
                                   SQLCHAR *Output, SQLSMALLINT Length, SQLSMALLINT *Needed, SQLUSMALLINT Completion)
{
    ULONG Index;

    NoteCall("SQLDriverConnect", Output, Length);
    Call.TextLength[0] = InputLength;
    for (Index = 0; Index < 63 && Input[Index]; Index++)
        Call.Text[0][Index] = Input[Index];
    ReturnShortText(Output, Length, Needed);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLDisconnect(SQLHDBC Connection)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetInfo(SQLHDBC Connection, SQLUSMALLINT Type, SQLPOINTER Value, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    NoteCall("SQLGetInfo", Value, Length);
    Call.Field = Type;
    if (Type == SQL_DRIVER_ODBC_VER)
    {
        SQLLEN Count;
        SQLRETURN Result = ReturnText("03.00", Value, Length, &Count);

        if (Needed)
            *Needed = (SQLSMALLINT)Count;
        return Result;
    }
    if (Type == SQL_DBMS_NAME || Type == SQL_USER_NAME)
        return ReturnShortText(Value, Length, Needed);
    if (Value)
        *(SQLUSMALLINT *)Value = 2;
    if (Needed)
        *Needed = 2;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetStmtAttr(SQLHSTMT Statement, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length,
                                 SQLINTEGER *Needed)
{
    if (Attribute >= SQL_ATTR_APP_ROW_DESC && Attribute <= SQL_ATTR_IMP_PARAM_DESC)
        *(SQLHDESC *)Value = (SQLHDESC)((ULONG_PTR)Statement + Attribute - SQL_ATTR_APP_ROW_DESC + 1);
    else if (Value)
        *(SQLULEN *)Value = 0;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLSetStmtAttr(SQLHSTMT Statement, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetDiagRec(SQLSMALLINT Type, SQLHANDLE Handle, SQLSMALLINT Record, SQLCHAR *State, SQLINTEGER *Error,
                                SQLCHAR *Message, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    if (Type == SQL_HANDLE_STMT)
        NoteCall("SQLGetDiagRec", Message, Length);
    Call.Field = Record;
    if (Type != SQL_HANDLE_STMT || Record > 2)
        return SQL_NO_DATA;
    if (State)
        strcpy((char *)State, Record == 1 ? "01000" : "01S02");
    if (Error)
        *Error = DRIVER_NUMBER + Record;
    return ReturnShortText(Message, Length, Needed);
}

SQLRETURN SQL_API SQLExecDirect(SQLHSTMT Statement, SQLCHAR *Text, SQLINTEGER Length)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLNumResultCols(SQLHSTMT Statement, SQLSMALLINT *Count)
{
    *Count = 1;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLFetch(SQLHSTMT Statement)
{
    Position = 0;
    return SQL_SUCCESS;
}

/* Column 2 is null, the length of column 3 is unknown while it is cut off */
SQLRETURN SQL_API SQLGetData(SQLHSTMT Statement, SQLUSMALLINT Column, SQLSMALLINT Type, SQLPOINTER Buffer, SQLLEN Length,
                             SQLLEN *Needed)
{
    SQLRETURN Result;

    NoteCall("SQLGetData", Buffer, (SQLINTEGER)Length);
    Call.Field = Type;
    if (Column == 2)
    {
        *Needed = SQL_NULL_DATA;
        return SQL_SUCCESS;
    }
    if (Position == ARRAYSIZE(ANSI_DRIVER_TEXT) - 1)
        return SQL_NO_DATA;
    Result = ReturnText(&ANSI_DRIVER_TEXT[Position], Buffer, Length, Needed);
    if (Length > 0)
        Position += min(*Needed, Length - 1);
    if (Column == 3 && Result == SQL_SUCCESS_WITH_INFO)
        *Needed = SQL_NO_TOTAL;
    return Result;
}

SQLRETURN SQL_API SQLFreeStmt(SQLHSTMT Statement, SQLUSMALLINT Option)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLCloseCursor(SQLHSTMT Statement)
{
    return SQL_SUCCESS;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, void *Reserved)
{
    return TRUE;
}
