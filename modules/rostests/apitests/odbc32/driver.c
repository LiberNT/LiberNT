/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An ODBC driver that has only the wide functions, returns fixed values and notes its last call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <string.h>
#include <wchar.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

static DRIVER_CALL Call;
static ULONG_PTR NextHandle = 0x100;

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

static void NoteText(ULONG Index, const SQLWCHAR *Text, SQLINTEGER Length)
{
    ULONG Count;

    Call.HasText[Index] = Text != NULL;
    Call.TextLength[Index] = Length;
    if (!Text || (Length < 0 && Length != SQL_NTS))
        return;
    for (Count = 0; Count < 63 && (Length == SQL_NTS ? Text[Count] != 0 : Count < (ULONG)Length); Count++)
        Call.Text[Index][Count] = Text[Count];
}

/* The length is a number of characters */
static SQLRETURN ReturnText(SQLWCHAR *Buffer, SQLINTEGER Length, SQLINTEGER *Needed)
{
    *Needed = ARRAYSIZE(DRIVER_TEXT) - 1;
    if (!Buffer || Length <= 0)
        return Buffer ? SQL_SUCCESS_WITH_INFO : SQL_SUCCESS;
    lstrcpynW(Buffer, DRIVER_TEXT, Length);
    return Length > *Needed ? SQL_SUCCESS : SQL_SUCCESS_WITH_INFO;
}

static SQLRETURN ReturnShortText(SQLWCHAR *Buffer, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    SQLINTEGER Count;
    SQLRETURN Result = ReturnText(Buffer, Length, &Count);

    if (Needed)
        *Needed = (SQLSMALLINT)Count;
    return Result;
}

/* The length is a number of bytes */
static SQLRETURN ReturnTextBytes(void *Buffer, SQLINTEGER Length, SQLINTEGER *Needed)
{
    SQLINTEGER Count;
    SQLRETURN Result = ReturnText(Buffer, Length / (SQLINTEGER)sizeof(SQLWCHAR), &Count);

    if (Needed)
        *Needed = Count * sizeof(SQLWCHAR);
    return Result;
}

static SQLRETURN ReturnShortTextBytes(void *Buffer, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    SQLINTEGER Count;
    SQLRETURN Result = ReturnTextBytes(Buffer, Length, &Count);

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

SQLRETURN SQL_API SQLSetConnectAttrW(SQLHDBC Connection, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length)
{
    NoteCall("SQLSetConnectAttrW", Value, Length);
    if (Attribute == SQL_ATTR_CURRENT_CATALOG)
        NoteText(0, Value, Length < 0 ? Length : Length / (SQLINTEGER)sizeof(SQLWCHAR));
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetConnectAttrW(SQLHDBC Connection, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length,
                                     SQLINTEGER *Needed)
{
    NoteCall("SQLGetConnectAttrW", Value, Length);
    if (Attribute == SQL_ATTR_CURRENT_CATALOG)
        return ReturnTextBytes(Value, Length, Needed);
    if (Value)
        *(SQLUINTEGER *)Value = DRIVER_NUMBER;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLDriverConnectW(SQLHDBC Connection, SQLHWND Window, SQLWCHAR *Input, SQLSMALLINT InputLength,
                                    SQLWCHAR *Output, SQLSMALLINT Length, SQLSMALLINT *Needed, SQLUSMALLINT Completion)
{
    NoteCall("SQLDriverConnectW", Output, Length);
    NoteText(0, Input, InputLength);
    ReturnShortText(Output, Length, Needed);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLBrowseConnectW(SQLHDBC Connection, SQLWCHAR *Input, SQLSMALLINT InputLength, SQLWCHAR *Output,
                                    SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    NoteCall("SQLBrowseConnectW", Output, Length);
    NoteText(0, Input, InputLength);
    return ReturnShortText(Output, Length, Needed);
}

/* The driver manager takes a driver with this function for a wide one */
SQLRETURN SQL_API SQLConnectW(SQLHDBC Connection, SQLWCHAR *Server, SQLSMALLINT ServerLength, SQLWCHAR *User,
                              SQLSMALLINT UserLength, SQLWCHAR *Password, SQLSMALLINT PasswordLength)
{
    NoteCall("SQLConnectW", NULL, 0);
    NoteText(0, Server, ServerLength);
    NoteText(1, User, UserLength);
    NoteText(2, Password, PasswordLength);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLDisconnect(SQLHDBC Connection)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetInfoW(SQLHDBC Connection, SQLUSMALLINT Type, SQLPOINTER Value, SQLSMALLINT Length,
                              SQLSMALLINT *Needed)
{
    /* The driver manager asks for others by itself */
    if (Type == SQL_DATABASE_NAME || Type == SQL_MAX_COLUMN_NAME_LEN)
        NoteCall("SQLGetInfoW", Value, Length);
    switch (Type)
    {
        case SQL_DRIVER_ODBC_VER:
            if (Value && Length >= (SQLSMALLINT)sizeof(L"03.80"))
                wcscpy(Value, L"03.80");
            if (Needed)
                *Needed = sizeof(L"03.80") - sizeof(WCHAR);
            return SQL_SUCCESS;
        case SQL_DATABASE_NAME:
        case SQL_SERVER_NAME:
        case SQL_DBMS_NAME:
            return ReturnShortTextBytes(Value, Length, Needed);
        case SQL_CURSOR_COMMIT_BEHAVIOR:
        case SQL_CURSOR_ROLLBACK_BEHAVIOR:
        case SQL_MAX_COLUMN_NAME_LEN:
            if (Value)
                *(SQLUSMALLINT *)Value = 2;
            if (Needed)
                *Needed = sizeof(SQLUSMALLINT);
            return SQL_SUCCESS;
        default:
            if (Value)
                *(SQLUINTEGER *)Value = 0;
            if (Needed)
                *Needed = sizeof(SQLUINTEGER);
            return SQL_SUCCESS;
    }
}

SQLRETURN SQL_API SQLSetStmtAttrW(SQLHSTMT Statement, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length)
{
    NoteCall("SQLSetStmtAttrW", Value, Length);
    if (Attribute == DRIVER_TEXT_ATTRIBUTE)
        NoteText(0, Value, Length < 0 ? Length : Length / (SQLINTEGER)sizeof(SQLWCHAR));
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetStmtAttrW(SQLHSTMT Statement, SQLINTEGER Attribute, SQLPOINTER Value, SQLINTEGER Length,
                                  SQLINTEGER *Needed)
{
    NoteCall("SQLGetStmtAttrW", Value, Length);
    if (Attribute == SQL_ATTR_APP_ROW_DESC || Attribute == SQL_ATTR_APP_PARAM_DESC ||
        Attribute == SQL_ATTR_IMP_ROW_DESC || Attribute == SQL_ATTR_IMP_PARAM_DESC)
    {
        *(SQLHDESC *)Value = (SQLHDESC)((ULONG_PTR)Statement + Attribute - SQL_ATTR_APP_ROW_DESC + 1);
        return SQL_SUCCESS;
    }
    if (Attribute == DRIVER_TEXT_ATTRIBUTE)
        return ReturnTextBytes(Value, Length, Needed);
    if (Value)
        *(SQLULEN *)Value = DRIVER_NUMBER;
    if (Needed)
        *Needed = sizeof(SQLULEN);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetDescFieldW(SQLHDESC Descriptor, SQLSMALLINT Record, SQLSMALLINT Field, SQLPOINTER Value,
                                   SQLINTEGER Length, SQLINTEGER *Needed)
{
    NoteCall("SQLGetDescFieldW", Value, Length);
    if (Field == SQL_DESC_NAME || Field == SQL_DESC_LABEL)
        return ReturnTextBytes(Value, Length, Needed);
    if (Value)
        *(SQLSMALLINT *)Value = 0x1234;
    if (Needed)
        *Needed = sizeof(SQLSMALLINT);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLSetDescFieldW(SQLHDESC Descriptor, SQLSMALLINT Record, SQLSMALLINT Field, SQLPOINTER Value,
                                   SQLINTEGER Length)
{
    NoteCall("SQLSetDescFieldW", Value, Length);
    if (Field == SQL_DESC_NAME)
        NoteText(0, Value, Length < 0 ? Length : Length / (SQLINTEGER)sizeof(SQLWCHAR));
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLSetCursorNameW(SQLHSTMT Statement, SQLWCHAR *Name, SQLSMALLINT Length)
{
    NoteCall("SQLSetCursorNameW", Name, Length);
    NoteText(0, Name, Length);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLGetDescRecW(SQLHDESC Descriptor, SQLSMALLINT Record, SQLWCHAR *Name, SQLSMALLINT Length,
                                 SQLSMALLINT *Needed, SQLSMALLINT *Type, SQLSMALLINT *SubType, SQLLEN *Size,
                                 SQLSMALLINT *Precision, SQLSMALLINT *Scale, SQLSMALLINT *Nullable)
{
    NoteCall("SQLGetDescRecW", Name, Length);
    if (Type)
        *Type = SQL_INTEGER;
    return ReturnShortText(Name, Length, Needed);
}

SQLRETURN SQL_API SQLGetDiagRecW(SQLSMALLINT Type, SQLHANDLE Handle, SQLSMALLINT Record, SQLWCHAR *State,
                                 SQLINTEGER *Error, SQLWCHAR *Message, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    if (Type == SQL_HANDLE_STMT)
        NoteCall("SQLGetDiagRecW", Message, Length);
    Call.Field = Record;
    if (Record > 2)
        return SQL_NO_DATA;
    if (State)
        wcscpy(State, Record == 1 ? L"01000" : L"01S02");
    if (Error)
        *Error = DRIVER_NUMBER + Record;
    return ReturnShortText(Message, Length, Needed);
}

SQLRETURN SQL_API SQLGetDiagFieldW(SQLSMALLINT Type, SQLHANDLE Handle, SQLSMALLINT Record, SQLSMALLINT Field,
                                   SQLPOINTER Value, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    if (Type == SQL_HANDLE_STMT)
        NoteCall("SQLGetDiagFieldW", Value, Length);
    if (Record > 1)
        return SQL_NO_DATA;
    switch (Field)
    {
        case SQL_DIAG_NUMBER:
            if (Value)
                *(SQLINTEGER *)Value = 1;
            return SQL_SUCCESS;
        case SQL_DIAG_NATIVE:
            if (Value)
                *(SQLINTEGER *)Value = DRIVER_NUMBER;
            return SQL_SUCCESS;
        case SQL_DIAG_ROW_COUNT:
        case SQL_DIAG_ROW_NUMBER:
            if (Value)
                *(SQLLEN *)Value = DRIVER_NUMBER;
            return SQL_SUCCESS;
        case SQL_DIAG_SQLSTATE:
            if (Value && Length >= (SQLSMALLINT)sizeof(L"01000"))
                wcscpy(Value, L"01000");
            if (Needed)
                *Needed = sizeof(L"01000") - sizeof(WCHAR);
            return SQL_SUCCESS;
        default:
            return ReturnShortTextBytes(Value, Length, Needed);
    }
}

SQLRETURN SQL_API SQLColAttributeW(SQLHSTMT Statement, SQLUSMALLINT Column, SQLUSMALLINT Field, SQLPOINTER Text,
                                   SQLSMALLINT Length, SQLSMALLINT *Needed, SQLLEN *Number)
{
    NoteCall("SQLColAttributeW", Text, Length);
    Call.Field = Field;
    if (Field == SQL_COLUMN_NAME || Field == SQL_DESC_NAME || (Field >= SQL_DESC_TYPE_NAME && Field <= SQL_DESC_LABEL))
        return ReturnShortTextBytes(Text, Length, Needed);
    if (Number)
        *Number = DRIVER_NUMBER;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLDescribeColW(SQLHSTMT Statement, SQLUSMALLINT Column, SQLWCHAR *Name, SQLSMALLINT Length,
                                  SQLSMALLINT *Needed, SQLSMALLINT *Type, SQLULEN *Size, SQLSMALLINT *Digits,
                                  SQLSMALLINT *Nullable)
{
    NoteCall("SQLDescribeColW", Name, Length);
    if (Type)
        *Type = SQL_INTEGER;
    if (Size)
        *Size = 10;
    if (Digits)
        *Digits = 0;
    if (Nullable)
        *Nullable = SQL_NULLABLE;
    return ReturnShortText(Name, Length, Needed);
}

SQLRETURN SQL_API SQLGetCursorNameW(SQLHSTMT Statement, SQLWCHAR *Name, SQLSMALLINT Length, SQLSMALLINT *Needed)
{
    NoteCall("SQLGetCursorNameW", Name, Length);
    return ReturnShortText(Name, Length, Needed);
}

SQLRETURN SQL_API SQLNativeSqlW(SQLHDBC Connection, SQLWCHAR *Input, SQLINTEGER InputLength, SQLWCHAR *Output,
                                SQLINTEGER Length, SQLINTEGER *Needed)
{
    SQLINTEGER Count;
    SQLRETURN Result;

    NoteCall("SQLNativeSqlW", Output, Length);
    NoteText(0, Input, InputLength);
    Result = ReturnText(Output, Length, &Count);
    if (Needed)
        *Needed = Count;
    return Result;
}

SQLRETURN SQL_API SQLPrepareW(SQLHSTMT Statement, SQLWCHAR *Text, SQLINTEGER Length)
{
    NoteCall("SQLPrepareW", NULL, 0);
    NoteText(0, Text, Length);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLExecDirectW(SQLHSTMT Statement, SQLWCHAR *Text, SQLINTEGER Length)
{
    NoteCall("SQLExecDirectW", NULL, 0);
    NoteText(0, Text, Length);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLNumResultCols(SQLHSTMT Statement, SQLSMALLINT *Count)
{
    *Count = 1;
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLFreeStmt(SQLHSTMT Statement, SQLUSMALLINT Option)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLCloseCursor(SQLHSTMT Statement)
{
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLTablesW(SQLHSTMT Statement, SQLWCHAR *Catalog, SQLSMALLINT CatalogLength, SQLWCHAR *Schema,
                             SQLSMALLINT SchemaLength, SQLWCHAR *Table, SQLSMALLINT TableLength, SQLWCHAR *Type,
                             SQLSMALLINT TypeLength)
{
    NoteCall("SQLTablesW", NULL, 0);
    NoteText(0, Catalog, CatalogLength);
    NoteText(1, Schema, SchemaLength);
    NoteText(2, Table, TableLength);
    NoteText(3, Type, TypeLength);
    return SQL_SUCCESS;
}

SQLRETURN SQL_API SQLColumnsW(SQLHSTMT Statement, SQLWCHAR *Catalog, SQLSMALLINT CatalogLength, SQLWCHAR *Schema,
                              SQLSMALLINT SchemaLength, SQLWCHAR *Table, SQLSMALLINT TableLength, SQLWCHAR *Column,
                              SQLSMALLINT ColumnLength)
{
    NoteCall("SQLColumnsW", NULL, 0);
    NoteText(0, Catalog, CatalogLength);
    NoteText(1, Schema, SchemaLength);
    NoteText(2, Table, TableLength);
    NoteText(3, Column, ColumnLength);
    return SQL_SUCCESS;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    return TRUE;
}
