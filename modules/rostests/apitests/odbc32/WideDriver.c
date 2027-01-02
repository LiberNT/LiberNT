/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ANSI functions work with a driver that has only the wide functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

#undef SQLColAttributes

#define CONNECTION "DRIVER={LiberNT wide test};"
#define GUARD 0xCC
#define TEXT_LENGTH (ARRAYSIZE(DRIVER_TEXT) - 1)

typedef enum _GETTER
{
    ConnectText, StatementText, FieldText, RecordText, ColumnText, OldColumnText, DescribeText, CursorText, InfoText,
    NativeText, MessageText, DiagText, ErrorText,
    ConnectNumber, StatementNumber, FieldNumber, DiagNumber, InfoNumber
} GETTER;

static DRIVER_CALL *Call;
static SQLHENV Environment;
static SQLHDBC Connection;
static SQLHSTMT Statement;
static SQLHDESC Descriptor;
static BYTE Out[80];

static SQLRETURN
Get(GETTER Getter, void *Buffer, SQLINTEGER Length, SQLINTEGER *Needed)
{
    SQLSMALLINT ShortLength = (SQLSMALLINT)Length, ShortNeeded = 0;
    SQLINTEGER Error;
    SQLRETURN Result;
    SQLCHAR State[6], Name[4];

    *Needed = 0;
    /* A result with information makes the driver manager ask for it */
    if (Getter == MessageText || Getter == DiagText || Getter == ErrorText || Getter == DiagNumber)
        SQLGetCursorNameA(Statement, Name, sizeof(Name), &ShortNeeded);

    ShortNeeded = 0;
    ZeroMemory(Call, sizeof(*Call));
    switch (Getter)
    {
        case ConnectText:
            return SQLGetConnectAttrA(Connection, SQL_ATTR_CURRENT_CATALOG, Buffer, Length, Needed);
        case ConnectNumber:
            return SQLGetConnectAttrA(Connection, SQL_ATTR_CONNECTION_TIMEOUT, Buffer, Length, Needed);
        case StatementText:
            return SQLGetStmtAttrA(Statement, DRIVER_TEXT_ATTRIBUTE, Buffer, Length, Needed);
        case StatementNumber:
            return SQLGetStmtAttrA(Statement, SQL_ATTR_QUERY_TIMEOUT, Buffer, Length, Needed);
        case FieldText:
            return SQLGetDescFieldA(Descriptor, 1, SQL_DESC_NAME, Buffer, Length, Needed);
        case FieldNumber:
            return SQLGetDescFieldA(Descriptor, 1, SQL_DESC_TYPE, Buffer, Length, Needed);
        case RecordText:
            Result = SQLGetDescRecA(Descriptor, 1, Buffer, ShortLength, &ShortNeeded, NULL, NULL, NULL, NULL, NULL, NULL);
            break;
        case ColumnText:
            Result = SQLColAttributeA(Statement, 1, SQL_DESC_NAME, Buffer, ShortLength, &ShortNeeded, NULL);
            break;
        case OldColumnText:
            Result = SQLColAttributesA(Statement, 1, SQL_COLUMN_NAME, Buffer, ShortLength, &ShortNeeded, NULL);
            break;
        case DescribeText:
            Result = SQLDescribeColA(Statement, 1, Buffer, ShortLength, &ShortNeeded, NULL, NULL, NULL, NULL);
            break;
        case CursorText:
            Result = SQLGetCursorNameA(Statement, Buffer, ShortLength, &ShortNeeded);
            break;
        case InfoText:
            Result = SQLGetInfoA(Connection, SQL_DATABASE_NAME, Buffer, ShortLength, &ShortNeeded);
            break;
        case InfoNumber:
            Result = SQLGetInfoA(Connection, SQL_MAX_COLUMN_NAME_LEN, Buffer, ShortLength, &ShortNeeded);
            break;
        case NativeText:
            return SQLNativeSqlA(Connection, (SQLCHAR *)"native", SQL_NTS, Buffer, Length, Needed);
        case MessageText:
            Result = SQLGetDiagRecA(SQL_HANDLE_STMT, Statement, 1, State, &Error, Buffer, ShortLength, &ShortNeeded);
            break;
        case DiagText:
            Result = SQLGetDiagFieldA(SQL_HANDLE_STMT, Statement, 1, SQL_DIAG_MESSAGE_TEXT, Buffer, ShortLength, &ShortNeeded);
            break;
        case DiagNumber:
            Result = SQLGetDiagFieldA(SQL_HANDLE_STMT, Statement, 0, SQL_DIAG_NUMBER, Buffer, ShortLength, &ShortNeeded);
            break;
        case ErrorText:
            Result = SQLErrorA(NULL, NULL, Statement, State, &Error, Buffer, ShortLength, &ShortNeeded);
            break;
        default:
            return SQL_ERROR;
    }
    *Needed = ShortNeeded;
    return Result;
}

static ULONG
CountTouched(ULONG First)
{
    ULONG Index, Count = 0;

    for (Index = First; Index < sizeof(Out); Index++)
        Count += Out[Index] != GUARD;
    return Count;
}

static void
CheckText(GETTER Getter, const char *Name, const char *Function, SQLINTEGER Unit)
{
    static const SQLINTEGER Lengths[] = { 0, 4, 5, TEXT_LENGTH, TEXT_LENGTH + 1, 20, 64 };
    SQLINTEGER Needed, Length, Stored;
    SQLRETURN Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        Length = Lengths[Index];
        Stored = min(Length, TEXT_LENGTH + 1);
        memset(Out, GUARD, sizeof(Out));
        Result = Get(Getter, Out, Length, &Needed);
        ok(!strcmp(Call->Function, Function), "%s, %ld bytes: the driver was asked for '%s'\n", Name, Length, Call->Function);
        ok(SQL_SUCCEEDED(Result), "%s, %ld bytes: returned %d\n", Name, Length, Result);
        ok(Length <= (SQLINTEGER)TEXT_LENGTH || Result == SQL_SUCCESS, "%s, %ld bytes: returned %d\n", Name, Length, Result);
        ok(Needed == (Length > (SQLINTEGER)TEXT_LENGTH ? TEXT_LENGTH : TEXT_LENGTH * Unit), "%s, %ld bytes: the length is %ld\n",
           Name, Length, Needed);
        ok(Call->BufferLength >= Length * Unit, "%s, %ld bytes: the driver was given %ld\n", Name, Length, Call->BufferLength);
        ok(CountTouched(Stored) == 0, "%s, %ld bytes: %lu bytes behind the text were changed\n", Name, Length, CountTouched(Stored));
        if (Stored == 0)
            continue;
        ok(Out[Stored - 1] == 0, "%s, %ld bytes: the text has no end\n", Name, Length);
        ok(!memcmp(Out, "Some wide text", Stored - 1), "%s, %ld bytes: the text is '%.64s'\n", Name, Length, Out);
    }
    for (Length = 0; Length <= 20; Length += 20)
    {
        Result = Get(Getter, NULL, Length, &Needed);
        ok(SQL_SUCCEEDED(Result), "%s without a buffer, %ld bytes: returned %d\n", Name, Length, Result);
        ok(Needed == TEXT_LENGTH * Unit, "%s without a buffer, %ld bytes: the length is %ld\n", Name, Length, Needed);
    }
}

static void
CheckNumber(GETTER Getter, const char *Name, const char *Function, ULONGLONG Expected, ULONG Size, BOOL Types)
{
    static const SQLINTEGER Lengths[] = { 0, 8, 64, SQL_IS_INTEGER, SQL_IS_UINTEGER, SQL_IS_POINTER };
    ULONGLONG Value;
    SQLINTEGER Needed;
    SQLRETURN Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Lengths); Index++)
    {
        if (Lengths[Index] < 0 && !Types)
            continue;
        memset(Out, GUARD, sizeof(Out));
        Result = Get(Getter, Out, Lengths[Index], &Needed);
        ok(!strcmp(Call->Function, Function), "%s, length %ld: the driver was asked for '%s'\n", Name, Lengths[Index],
           Call->Function);
        ok(Result == SQL_SUCCESS, "%s, length %ld: returned %d\n", Name, Lengths[Index], Result);
        Value = 0;
        memcpy(&Value, Out, Size);
        ok(Value == Expected, "%s, length %ld: the value is %I64x\n", Name, Lengths[Index], Value);
        ok(CountTouched(Size) == 0, "%s, length %ld: %lu bytes behind the number were changed\n", Name, Lengths[Index],
           CountTouched(Size));
    }
}

static void
CheckColumns(void)
{
    static const struct { SQLUSMALLINT Old, New; BOOL Text; } Fields[] =
    {
        { SQL_COLUMN_COUNT, SQL_DESC_COUNT, FALSE }, { SQL_COLUMN_NAME, SQL_DESC_NAME, TRUE },
        { SQL_COLUMN_TYPE, SQL_COLUMN_TYPE, FALSE }, { SQL_COLUMN_LENGTH, SQL_COLUMN_LENGTH, FALSE },
        { SQL_COLUMN_NULLABLE, SQL_DESC_NULLABLE, FALSE }, { SQL_COLUMN_UNSIGNED, SQL_COLUMN_UNSIGNED, FALSE },
        { SQL_COLUMN_TYPE_NAME, SQL_COLUMN_TYPE_NAME, TRUE }, { SQL_COLUMN_TABLE_NAME, SQL_COLUMN_TABLE_NAME, TRUE },
        { SQL_COLUMN_LABEL, SQL_COLUMN_LABEL, TRUE },
    };
    SQLSMALLINT Needed;
    SQLRETURN Result;
    SQLLEN Number;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Fields); Index++)
    {
        memset(Out, GUARD, sizeof(Out));
        ZeroMemory(Call, sizeof(*Call));
        Number = 0;
        Result = SQLColAttributesA(Statement, 1, Fields[Index].Old, Out, 20, &Needed, &Number);
        ok(Result == SQL_SUCCESS, "Column field %u: returned %d\n", Fields[Index].Old, Result);
        ok(Call->Field == Fields[Index].New, "Column field %u: the driver was asked for %u\n", Fields[Index].Old, Call->Field);
        if (Fields[Index].Text)
            ok(!memcmp(Out, "Some wide text", TEXT_LENGTH + 1), "Column field %u: the text is '%.20s'\n", Fields[Index].Old, Out);
        else
            ok(Number == DRIVER_NUMBER, "Column field %u: the number is %Ix\n", Fields[Index].Old, (size_t)Number);
        ok(CountTouched(Fields[Index].Text ? TEXT_LENGTH + 1 : 0) == 0, "Column field %u: the buffer was changed\n",
           Fields[Index].Old);

        ZeroMemory(Call, sizeof(*Call));
        Number = 0;
        Result = SQLColAttributesW(Statement, 1, Fields[Index].Old, Out, 40, &Needed, &Number);
        ok(Result == SQL_SUCCESS, "Wide column field %u: returned %d\n", Fields[Index].Old, Result);
        ok(Call->Field == Fields[Index].New, "Wide column field %u: the driver was asked for %u\n", Fields[Index].Old, Call->Field);
        if (Fields[Index].Text)
            ok(!memcmp(Out, DRIVER_TEXT, sizeof(DRIVER_TEXT)), "Wide column field %u: the text is wrong\n", Fields[Index].Old);
        else
            ok(Number == DRIVER_NUMBER, "Wide column field %u: the number is %Ix\n", Fields[Index].Old, (size_t)Number);
    }

    Number = 0;
    memset(Out, GUARD, sizeof(Out));
    Result = SQLColAttributeA(Statement, 1, SQL_DESC_LENGTH, Out, sizeof(Out), &Needed, &Number);
    ok(Result == SQL_SUCCESS && Number == DRIVER_NUMBER,
       "A column number: returned %d, number %Ix\n", Result, (size_t)Number);
    ok(CountTouched(0) == 0, "A column number: the buffer was changed\n");
}

static void
CheckErrors(void)
{
    static const char *const States[] = { "01000", "01S02", "00000", "00000" };
    SQLCHAR State[6], Name[4], Message[20];
    SQLWCHAR WideState[6], WideMessage[20];
    SQLRETURN Result, Expected;
    SQLSMALLINT Needed;
    ULONG Round, Index;
    SQLINTEGER Error;

    /* Another function makes the messages start again */
    for (Round = 0; Round < 2; Round++)
    {
        Result = SQLGetCursorNameA(Statement, Name, sizeof(Name), &Needed);
        ok(Result == SQL_SUCCESS_WITH_INFO, "The cursor name returned %d\n", Result);
        for (Index = 0; Index < ARRAYSIZE(States); Index++)
        {
            Expected = Index < 2 ? SQL_SUCCESS : SQL_NO_DATA;
            Error = 5;
            Result = SQLErrorA(NULL, NULL, Statement, State, &Error, Message, sizeof(Message), &Needed);
            ok(Result == Expected, "Message %lu: returned %d\n", Index, Result);
            ok(!strcmp((char *)State, States[Index]), "Message %lu: the state is '%s'\n", Index, State);
            ok(Error == (Index < 2 ? DRIVER_NUMBER + (SQLINTEGER)Index + 1 : 5), "Message %lu: the number is %lx\n", Index, Error);
            Result = SQLGetDiagRecA(SQL_HANDLE_STMT, Statement, 1, State, &Error, Message, sizeof(Message), &Needed);
            ok(Result == SQL_SUCCESS, "The first message returned %d\n", Result);
        }
    }

    SQLGetCursorNameA(Statement, Name, sizeof(Name), &Needed);
    for (Index = 0; Index < ARRAYSIZE(States); Index++)
    {
        Expected = Index < 2 ? SQL_SUCCESS : SQL_NO_DATA;
        Error = 5;
        Result = SQLErrorW(NULL, NULL, Statement, WideState, &Error, WideMessage, ARRAYSIZE(WideMessage), &Needed);
        ok(Result == Expected, "Wide message %lu: returned %d\n", Index, Result);
        ok(WideState[1] == States[Index][1] && WideState[2] == States[Index][2], "Wide message %lu: the state is '%S'\n", Index,
           WideState);
        ok(Error == (Index < 2 ? DRIVER_NUMBER + (SQLINTEGER)Index + 1 : 5), "Wide message %lu: the number is %lx\n", Index, Error);
    }
}

static BOOL
Connect(void)
{
    SQLRETURN Result;

    Result = SQLAllocHandle(SQL_HANDLE_ENV, NULL, &Environment);
    ok(Result == SQL_SUCCESS, "The environment returned %d\n", Result);
    Result = SQLSetEnvAttr(Environment, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);
    ok(Result == SQL_SUCCESS, "The version returned %d\n", Result);
    Result = SQLAllocHandle(SQL_HANDLE_DBC, Environment, &Connection);
    ok(Result == SQL_SUCCESS, "The connection returned %d\n", Result);
    Result = SQLDriverConnectA(Connection, NULL, (SQLCHAR *)CONNECTION, SQL_NTS, NULL, 0, NULL, SQL_DRIVER_NOPROMPT);
    ok(SQL_SUCCEEDED(Result), "Connecting returned %d\n", Result);
    Result = SQLAllocHandle(SQL_HANDLE_STMT, Connection, &Statement);
    ok(Result == SQL_SUCCESS, "The statement returned %d\n", Result);
    if (Result != SQL_SUCCESS)
        return FALSE;
    Result = SQLPrepareA(Statement, (SQLCHAR *)"select", SQL_NTS);
    ok(Result == SQL_SUCCESS, "Preparing returned %d\n", Result);
    Result = SQLGetStmtAttrA(Statement, SQL_ATTR_IMP_ROW_DESC, &Descriptor, SQL_IS_POINTER, NULL);
    ok(Result == SQL_SUCCESS, "The descriptor returned %d\n", Result);
    return TRUE;
}

START_TEST(WideDriver)
{
    Call = RegisterDriver();
    if (!Call)
        return;

    if (Connect())
    {
        CheckText(ConnectText, "connection attribute", "SQLGetConnectAttrW", sizeof(WCHAR));
        CheckText(StatementText, "statement attribute", "SQLGetStmtAttrW", sizeof(WCHAR));
        CheckText(FieldText, "descriptor field", "SQLGetDescFieldW", sizeof(WCHAR));
        CheckText(RecordText, "descriptor record", "SQLGetDescRecW", 1);
        CheckText(ColumnText, "column attribute", "SQLColAttributeW", sizeof(WCHAR));
        CheckText(OldColumnText, "old column attribute", "SQLColAttributeW", sizeof(WCHAR));
        CheckText(DescribeText, "column", "SQLDescribeColW", 1);
        CheckText(CursorText, "cursor name", "SQLGetCursorNameW", 1);
        CheckText(InfoText, "information", "SQLGetInfoW", sizeof(WCHAR));
        CheckText(NativeText, "native statement", "SQLNativeSqlW", 1);
        CheckText(MessageText, "message", "SQLGetDiagRecW", 1);
        CheckText(DiagText, "message field", "SQLGetDiagFieldW", sizeof(WCHAR));
        CheckText(ErrorText, "error", "SQLGetDiagRecW", 1);

        CheckNumber(ConnectNumber, "connection number", "SQLGetConnectAttrW", DRIVER_NUMBER, sizeof(SQLUINTEGER), TRUE);
        CheckNumber(StatementNumber, "statement number", "SQLGetStmtAttrW", DRIVER_NUMBER, sizeof(SQLULEN), TRUE);
        CheckNumber(FieldNumber, "descriptor number", "SQLGetDescFieldW", 0x1234, sizeof(SQLSMALLINT), TRUE);
        CheckNumber(DiagNumber, "number of messages", "SQLGetDiagFieldW", 1, sizeof(SQLINTEGER), TRUE);
        CheckNumber(InfoNumber, "information number", "SQLGetInfoW", 2, sizeof(SQLUSMALLINT), FALSE);
        CheckColumns();
        CheckErrors();
        SQLFreeHandle(SQL_HANDLE_STMT, Statement);
    }
    SQLDisconnect(Connection);
    SQLFreeHandle(SQL_HANDLE_DBC, Connection);
    SQLFreeHandle(SQL_HANDLE_ENV, Environment);
    UnregisterDriver();
}
