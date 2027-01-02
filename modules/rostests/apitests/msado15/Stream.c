/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Stream local persistence
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_OPENING_FILE ((HRESULT)0x800a0bba)
#define ADO_E_WRITE_FILE ((HRESULT)0x800a0bbc)
#define ADO_E_ILLEGAL_OPERATION ((HRESULT)0x800a0c93)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_OBJECT_OPEN ((HRESULT)0x800a0e79)

static const CLSID CLSID_Stream = {0x00000566, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static HRESULT
Invoke(IDispatch *Stream, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Result, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Exception = {0};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Stream, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return hr;

    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Params.cNamedArgs = 1;
        Params.rgdispidNamedArgs = &Put;
    }
    hr = IDispatch_Invoke(Stream, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Result, &Exception, NULL);
    ok(hr == (FAILED(Expected) ? DISP_E_EXCEPTION : Expected), "%s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (hr == DISP_E_EXCEPTION && FAILED(Expected))
    {
        if (Exception.pfnDeferredFillIn)
            Exception.pfnDeferredFillIn(&Exception);
        ok(Exception.scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Exception.scode, Expected);
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    return hr;
}

static void
CheckLong(IDispatch *Stream, PWSTR Name, LONG Expected)
{
    BOOL ByteCount = !wcscmp(Name, L"Size") || !wcscmp(Name, L"Position");
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Stream, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4 || (!ByteCount && V_VT(&Result) == VT_I8),
       "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_I4)
        ok(V_I4(&Result) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Result), Expected);
    else if (V_VT(&Result) == VT_I8)
        ok(V_I8(&Result) == Expected, "%s is %I64d, expected %ld\n", wine_dbgstr_w(Name), V_I8(&Result), Expected);
    VariantClear(&Result);
}

static void
PutLong(IDispatch *Stream, PWSTR Name, LONG Value, HRESULT Expected)
{
    VARIANT Arg = {0};
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    Invoke(Stream, Name, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, Expected);
}

static void
SetLong(IDispatch *Stream, PWSTR Name, LONG Value)
{
    PutLong(Stream, Name, Value, S_OK);
}

static BOOL
MakeTempFile(PWSTR Path)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAY_SIZE(Temp), Temp);
    BOOL Ready = Length && Length < ARRAY_SIZE(Temp) && GetTempFileNameW(Temp, L"LAA", 0, Path);
    ok(Ready, "Creating a temporary file failed %lu\n", GetLastError());
    return Ready;
}

static void
FileOperation(IDispatch *Stream, PWSTR Name, PCWSTR Path, LONG Option, HRESULT Expected)
{
    VARIANT Args[2] = {0};
    UINT Index = !lstrcmpW(Name, L"SaveToFile");

    V_VT(&Args[Index]) = VT_BSTR;
    V_BSTR(&Args[Index]) = SysAllocString(Path);
    if (Index)
    {
        V_VT(&Args[0]) = VT_I4;
        V_I4(&Args[0]) = Option;
    }
    Invoke(Stream, Name, DISPATCH_METHOD, Args, Index + 1, NULL, Expected);
    VariantClear(&Args[Index]);
}

static const BYTE Sample[] = {0x41, 0, 0x42, 0xa5};

static void
WriteBinary(IDispatch *Stream, const BYTE *Data, ULONG Length, LONG LowerBound, HRESULT Expected)
{
    VARIANT Buffer = {0};
    BYTE *Bytes;
    SAFEARRAY *Array = SafeArrayCreateVector(VT_UI1, LowerBound, Length);
    HRESULT hr;

    ok(Array != NULL, "Cannot allocate the sample array\n");
    if (!Array)
        return;
    if (Length)
    {
        hr = SafeArrayAccessData(Array, (void **)&Bytes);
        ok(hr == S_OK, "SafeArrayAccessData returned %#lx\n", hr);
        if (FAILED(hr))
        {
            SafeArrayDestroy(Array);
            return;
        }
        memcpy(Bytes, Data, Length);
        SafeArrayUnaccessData(Array);
    }
    V_VT(&Buffer) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Buffer) = Array;
    Invoke(Stream, L"Write", DISPATCH_METHOD, &Buffer, 1, NULL, Expected);
    VariantClear(&Buffer);
}

static void
WriteBytes(IDispatch *Stream, const BYTE *Data, ULONG Length)
{
    WriteBinary(Stream, Data, Length, 0, S_OK);
}

static void
WriteFixture(PCWSTR Path, const BYTE *Bytes, DWORD Length)
{
    HANDLE File;
    DWORD Written = 0;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Bytes, Length, &Written, NULL) && Written == Length, "WriteFile failed %lu\n", GetLastError());
    CloseHandle(File);
}

static void
CheckFile(PCWSTR Path, const BYTE *Expected, DWORD Length)
{
    BYTE Buffer[16];
    HANDLE File;
    DWORD Read = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot open the saved file, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Success = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    ok(Success, "Cannot read the saved file, error %lu\n", GetLastError());
    ok(Read == Length, "The file contains %lu bytes, expected %lu\n", Read, Length);
    if (Success && Read == Length && Length)
        ok(!memcmp(Buffer, Expected, Length), "The file contains different bytes\n");
    CloseHandle(File);
}

static void
TestSave(IDispatch *Stream, PCWSTR Existing, PCWSTR New)
{
    static const BYTE Larger[] = {1, 2, 3, 4, 5, 6};

    WriteFixture(Existing, Larger, sizeof(Larger));
    WriteBytes(Stream, Sample, sizeof(Sample));
    SetLong(Stream, L"Position", 2);
    FileOperation(Stream, L"SaveToFile", New, 0, ADO_E_INVALID_ARGUMENT);
    FileOperation(Stream, L"SaveToFile", New, 3, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"Position", 2);
    FileOperation(Stream, L"SaveToFile", Existing, 1, ADO_E_WRITE_FILE);
    CheckLong(Stream, L"Position", 0);
    CheckFile(Existing, Larger, sizeof(Larger));

    SetLong(Stream, L"Position", 2);
    FileOperation(Stream, L"SaveToFile", New, 1, S_OK);
    CheckLong(Stream, L"Position", 0);
    CheckFile(New, Sample, sizeof(Sample));
    SetLong(Stream, L"Position", 2);
    FileOperation(Stream, L"SaveToFile", Existing, 2, S_OK);
    CheckLong(Stream, L"Position", 0);
    CheckLong(Stream, L"Size", sizeof(Sample));
    CheckFile(Existing, Sample, sizeof(Sample));
}

static void
CheckStreamBytes(IDispatch *Stream, const BYTE *Expected, LONG Length)
{
    VARIANT Arg = {0}, Value;
    SAFEARRAY *Array;
    LONG Lower, Upper;
    BYTE *Bytes;
    HRESULT hr;

    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = -1;
    VariantInit(&Value);
    Invoke(Stream, L"Read", DISPATCH_METHOD, &Arg, 1, &Value, S_OK);
    ok(V_VT(&Value) == (VT_ARRAY | VT_UI1), "Read returned type %u\n", V_VT(&Value));
    Array = V_VT(&Value) == (VT_ARRAY | VT_UI1) ? V_ARRAY(&Value) : NULL;
    if (Array)
    {
        if (SUCCEEDED(SafeArrayGetLBound(Array, 1, &Lower)) &&
            SUCCEEDED(SafeArrayGetUBound(Array, 1, &Upper)))
        {
            ok(Upper - Lower + 1 == Length, "Read returned %ld bytes\n", Upper - Lower + 1);
            hr = SafeArrayAccessData(Array, (void **)&Bytes);
            ok(hr == S_OK, "SafeArrayAccessData returned %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                if (Upper - Lower + 1 == Length)
                    ok(!memcmp(Bytes, Expected, Length), "The stream contains different bytes\n");
                SafeArrayUnaccessData(Array);
            }
        }
    }
    VariantClear(&Value);
}

static void
TestWrite(IDispatch *Stream)
{
    static const BYTE Overwrite[] = {0x51, 0x52};
    static const BYTE Expected[] = {0x41, 0x51, 0x52, 0xa5, 0x51, 0x52};

    SetLong(Stream, L"Type", 1);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Stream, Sample, sizeof(Sample));
    SetLong(Stream, L"Position", 1);
    WriteBytes(Stream, Overwrite, sizeof(Overwrite));
    CheckLong(Stream, L"Position", 3);
    CheckLong(Stream, L"Size", sizeof(Sample));
    WriteBytes(Stream, NULL, 0);
    CheckLong(Stream, L"Position", 3);
    CheckLong(Stream, L"Size", sizeof(Sample));
    SetLong(Stream, L"Position", sizeof(Sample));
    WriteBinary(Stream, Overwrite, sizeof(Overwrite), 5, S_OK);
    CheckLong(Stream, L"Position", sizeof(Expected));
    CheckLong(Stream, L"Size", sizeof(Expected));
    SetLong(Stream, L"Position", 0);
    CheckStreamBytes(Stream, Expected, sizeof(Expected));
    PutLong(Stream, L"Position", sizeof(Expected) + 2, E_INVALIDARG);
    CheckLong(Stream, L"Position", sizeof(Expected));
    CheckLong(Stream, L"Size", sizeof(Expected));
    SetLong(Stream, L"Position", 1);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    PutLong(Stream, L"Position", 3, E_INVALIDARG);
    CheckLong(Stream, L"Position", 1);
    CheckLong(Stream, L"Size", 1);
    SetLong(Stream, L"Position", 0);
    CheckStreamBytes(Stream, Expected, 1);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
TestType(IDispatch *Stream)
{
    SetLong(Stream, L"Type", 2);
    CheckLong(Stream, L"Type", 2);
    SetLong(Stream, L"Type", 1);
    PutLong(Stream, L"Type", 3, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"Type", 1);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Stream, Sample, sizeof(Sample));
    PutLong(Stream, L"Type", 1, ADO_E_ILLEGAL_OPERATION);
    PutLong(Stream, L"Type", 2, ADO_E_ILLEGAL_OPERATION);
    CheckLong(Stream, L"Type", 1);
    SetLong(Stream, L"Position", 0);
    SetLong(Stream, L"Type", 2);
    CheckLong(Stream, L"Type", 2);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static HRESULT
OpenWith(IDispatch *Stream, VARIANT Source, LONG Mode, LONG Options, HRESULT Expected)
{
    VARIANT Args[3] = {0};

    Args[2] = Source;
    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = Mode;
    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = Options;
    return Invoke(Stream, L"Open", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, Expected);
}

static void
TestOpen(IDispatch *Stream)
{
    VARIANT Source = {0};

    V_VT(&Source) = VT_ERROR;
    V_ERROR(&Source) = DISP_E_PARAMNOTFOUND;
    SetLong(Stream, L"Mode", 2);
    OpenWith(Stream, Source, 1, -1, ADO_E_INVALID_ARGUMENT);
    OpenWith(Stream, Source, 4096, -1, ADO_E_INVALID_ARGUMENT);
    OpenWith(Stream, Source, 0, 0, ADO_E_INVALID_ARGUMENT);
    OpenWith(Stream, Source, 0, 1, ADO_E_INVALID_ARGUMENT);
    OpenWith(Stream, Source, 0, 4, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_EMPTY;
    OpenWith(Stream, Source, 0, -1, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_NULL;
    OpenWith(Stream, Source, 0, -1, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_BSTR;
    V_BSTR(&Source) = SysAllocString(L"");
    ok(V_BSTR(&Source) != NULL, "Allocating an empty source failed\n");
    if (V_BSTR(&Source))
        OpenWith(Stream, Source, 0, -1, ADO_E_INVALID_ARGUMENT);
    VariantClear(&Source);
    CheckLong(Stream, L"State", 0);
    CheckLong(Stream, L"Mode", 2);
    V_VT(&Source) = VT_ERROR;
    V_ERROR(&Source) = DISP_E_PARAMNOTFOUND;
    OpenWith(Stream, Source, 0, -1, S_OK);
    CheckLong(Stream, L"State", 1);
    CheckLong(Stream, L"Mode", 2);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_OPEN);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Mode", 0);
}

static void
CheckOpenSource(IDispatch *Stream, VARIANT Source, HRESULT Expected)
{
    HRESULT hr = OpenWith(Stream, Source, 0, -1, Expected);

    CheckLong(Stream, L"State", SUCCEEDED(Expected) ? 1 : 0);
    if (SUCCEEDED(hr))
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
TestOpenSource(IDispatch *Stream)
{
    VARIANT Source = {0}, Reference = {0};
    LONG Number = 7;
    SCODE Error = E_FAIL;

    V_VT(&Source) = VT_I4;
    V_I4(&Source) = Number;
    CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);
    V_VT(&Reference) = VT_VARIANT | VT_BYREF;
    V_VARIANTREF(&Reference) = &Source;
    CheckOpenSource(Stream, Reference, ADO_E_INVALID_ARGUMENT);
    V_VT(&Reference) = VT_I4 | VT_BYREF;
    V_I4REF(&Reference) = &Number;
    CheckOpenSource(Stream, Reference, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_R8;
    V_R8(&Source) = 2.5;
    CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_BOOL;
    V_BOOL(&Source) = VARIANT_TRUE;
    CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);

    V_VT(&Source) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Source) = SafeArrayCreateVector(VT_UI1, 0, 2);
    ok(V_ARRAY(&Source) != NULL, "Allocating a byte array source failed\n");
    if (V_ARRAY(&Source))
        CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);
    VariantClear(&Source);

    V_VT(&Source) = VT_DISPATCH;
    V_DISPATCH(&Source) = NULL;
    CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_UNKNOWN;
    V_UNKNOWN(&Source) = NULL;
    CheckOpenSource(Stream, Source, ADO_E_INVALID_ARGUMENT);
    V_VT(&Source) = VT_ERROR;
    V_ERROR(&Source) = Error;
    OpenWith(Stream, Source, 0, 1, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"State", 0);
    CheckOpenSource(Stream, Source, S_OK);
    V_VT(&Reference) = VT_VARIANT | VT_BYREF;
    V_VARIANTREF(&Reference) = &Source;
    CheckOpenSource(Stream, Reference, S_OK);
    V_VT(&Reference) = VT_ERROR | VT_BYREF;
    V_ERRORREF(&Reference) = &Error;
    CheckOpenSource(Stream, Reference, ADO_E_INVALID_ARGUMENT);
}

static void
TestMode(IDispatch *Stream)
{
    CheckLong(Stream, L"Mode", 0);
    SetLong(Stream, L"Mode", 5);
    CheckLong(Stream, L"Mode", 5);
    SetLong(Stream, L"Mode", 15);
    PutLong(Stream, L"Mode", 4096, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"Mode", 15);
    SetLong(Stream, L"Mode", 3);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Mode", 3);
    PutLong(Stream, L"Mode", 1, ADO_E_OBJECT_OPEN);
    CheckLong(Stream, L"Mode", 3);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Mode", 0);
}

static void
CheckPropertyError(IDispatch *Stream, PWSTR Name, HRESULT Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Stream, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, Expected);
    VariantClear(&Result);
}

static void
TestBinaryAccess(IDispatch *Stream)
{
    WCHAR File[MAX_PATH];
    VARIANT Arg = {0}, Result;

    if (!MakeTempFile(File))
        return;
    WriteFixture(File, Sample, sizeof(Sample));
    SetLong(Stream, L"Type", 1);
    SetLong(Stream, L"Mode", 5);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBinary(Stream, Sample, sizeof(Sample), 0, ADO_E_ILLEGAL_OPERATION);
    FileOperation(Stream, L"LoadFromFile", File, 0, ADO_E_ILLEGAL_OPERATION);
    CheckLong(Stream, L"Size", 0);
    FileOperation(Stream, L"SaveToFile", File, 2, S_OK);
    CheckFile(File, NULL, 0);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    WriteFixture(File, Sample, sizeof(Sample));
    SetLong(Stream, L"Mode", 2);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    FileOperation(Stream, L"LoadFromFile", File, 0, S_OK);
    CheckLong(Stream, L"Size", sizeof(Sample));
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = -1;
    VariantInit(&Result);
    Invoke(Stream, L"Read", DISPATCH_METHOD, &Arg, 1, &Result, ADO_E_ILLEGAL_OPERATION);
    VariantClear(&Result);
    WriteBytes(Stream, Sample, sizeof(Sample));
    FileOperation(Stream, L"SaveToFile", File, 2, ADO_E_ILLEGAL_OPERATION);
    CheckFile(File, Sample, sizeof(Sample));
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Mode", 0);
    SetLong(Stream, L"Type", 2);
    DeleteFileW(File);
}

static void
TestLineSeparator(IDispatch *Stream)
{
    SetLong(Stream, L"Type", 2);
    CheckLong(Stream, L"LineSeparator", -1);
    SetLong(Stream, L"LineSeparator", 10);
    CheckLong(Stream, L"LineSeparator", 10);
    PutLong(Stream, L"LineSeparator", 0, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"LineSeparator", 10);
    SetLong(Stream, L"Type", 1);
    CheckPropertyError(Stream, L"LineSeparator", ADO_E_ILLEGAL_OPERATION);
    PutLong(Stream, L"LineSeparator", 13, ADO_E_ILLEGAL_OPERATION);
    PutLong(Stream, L"LineSeparator", 0, ADO_E_INVALID_ARGUMENT);
    SetLong(Stream, L"Type", 2);
    CheckLong(Stream, L"LineSeparator", 10);
    SetLong(Stream, L"LineSeparator", -1);
}

static void
SetCharset(IDispatch *Stream, PCWSTR Name, HRESULT Expected)
{
    VARIANT Arg = {0};
    V_VT(&Arg) = VT_BSTR;
    V_BSTR(&Arg) = SysAllocString(Name);
    ok(V_BSTR(&Arg) != NULL, "Allocating a charset name failed\n");
    if (V_BSTR(&Arg))
        Invoke(Stream, L"Charset", DISPATCH_PROPERTYPUT, &Arg, 1, NULL, Expected);
    VariantClear(&Arg);
}

static void
CheckCharset(IDispatch *Stream, PCWSTR Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Stream, L"Charset", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_BSTR, "Charset returned type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_BSTR)
        ok(!lstrcmpW(V_BSTR(&Result), Expected), "Charset is %s, expected %s\n",
           wine_dbgstr_w(V_BSTR(&Result)), wine_dbgstr_w(Expected));
    VariantClear(&Result);
}

static void
TestCharset(IDispatch *Stream)
{
    SetLong(Stream, L"Type", 2);
    CheckCharset(Stream, L"Unicode");
    SetCharset(Stream, L"Windows-1252", S_OK);
    CheckCharset(Stream, L"Windows-1252");
    SetCharset(Stream, L"", ADO_E_INVALID_ARGUMENT);
    CheckCharset(Stream, L"Windows-1252");
    SetLong(Stream, L"Type", 1);
    CheckPropertyError(Stream, L"Charset", ADO_E_ILLEGAL_OPERATION);
    SetCharset(Stream, L"UTF-8", ADO_E_ILLEGAL_OPERATION);
    SetCharset(Stream, L"", ADO_E_INVALID_ARGUMENT);
    SetLong(Stream, L"Type", 2);
    CheckCharset(Stream, L"Windows-1252");
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetCharset(Stream, L"Unicode", S_OK);
    CheckCharset(Stream, L"Unicode");
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
WriteText(IDispatch *Stream, PCWSTR Text, LONG Option, HRESULT Expected)
{
    VARIANT Args[2] = {0};

    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = Option;
    V_VT(&Args[1]) = VT_BSTR;
    V_BSTR(&Args[1]) = SysAllocString(Text);
    ok(V_BSTR(&Args[1]) != NULL, "Allocating stream text failed\n");
    if (V_BSTR(&Args[1]))
        Invoke(Stream, L"WriteText", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, Expected);
    VariantClear(&Args[1]);
}

static void
CheckText(IDispatch *Stream, LONG Count, PCWSTR Expected, HRESULT ExpectedHr)
{
    VARIANT Arg = {0}, Result;

    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Count;
    VariantInit(&Result);
    Invoke(Stream, L"ReadText", DISPATCH_METHOD, &Arg, 1, &Result, ExpectedHr);
    if (SUCCEEDED(ExpectedHr))
    {
        ok(V_VT(&Result) == VT_BSTR, "ReadText returned type %u\n", V_VT(&Result));
        if (V_VT(&Result) == VT_BSTR)
        {
            UINT Length = lstrlenW(Expected), Actual = SysStringLen(V_BSTR(&Result));
            ok(Actual == Length, "ReadText returned %u characters, expected %u\n", Actual, Length);
            if (Actual == Length)
                ok(!Length || !memcmp(V_BSTR(&Result), Expected, Length * sizeof(WCHAR)),
                   "ReadText returned %s, expected %s\n", wine_dbgstr_w(V_BSTR(&Result)), wine_dbgstr_w(Expected));
        }
    }
    VariantClear(&Result);
}

static void
TestUnicode(IDispatch *Stream)
{
    static const BYTE Expected[] = {0xff, 0xfe, 'Z', 0, 'X', 0, 'c', 0, 'd', 0};

    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"unicode", S_OK);
    CheckText(Stream, -1, NULL, ADO_E_OBJECT_CLOSED);
    WriteText(Stream, L"A", 0, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckText(Stream, -1, L"", S_OK);
    CheckLong(Stream, L"Position", 0);
    WriteText(Stream, L"", 0, S_OK);
    CheckLong(Stream, L"Size", 2);
    CheckLong(Stream, L"Position", 2);
    WriteText(Stream, L"Abcd", 0, S_OK);
    CheckLong(Stream, L"Position", sizeof(Expected));
    SetLong(Stream, L"Position", 4);
    WriteText(Stream, L"X", 0, S_OK);
    SetLong(Stream, L"Position", 0);
    WriteText(Stream, L"Z", 0, S_OK);
    CheckLong(Stream, L"Position", 4);
    CheckLong(Stream, L"Size", sizeof(Expected));
    WriteText(Stream, L"unused", 2, ADO_E_INVALID_ARGUMENT);
    CheckText(Stream, -1, L"Xcd", S_OK);
    CheckText(Stream, -1, L"", S_OK);

    SetLong(Stream, L"Position", 0);
    CheckText(Stream, -3, NULL, ADO_E_INVALID_ARGUMENT);
    CheckLong(Stream, L"Position", 0);
    CheckText(Stream, 0, L"", S_OK);
    CheckLong(Stream, L"Position", 2);
    SetLong(Stream, L"Position", 0);
    CheckText(Stream, 1, L"Z", S_OK);
    CheckLong(Stream, L"Position", 4);
    SetLong(Stream, L"Position", 0);
    SetLong(Stream, L"Type", 1);
    CheckText(Stream, -1, NULL, ADO_E_ILLEGAL_OPERATION);
    WriteText(Stream, L"A", 0, ADO_E_ILLEGAL_OPERATION);
    CheckStreamBytes(Stream, Expected, sizeof(Expected));
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Type", 2);
}

static void
TestTextLines(IDispatch *Stream)
{
    static const LONG Separators[] = {-1, 10, 13};
    UINT Index;
    LONG Size, LineEnd;

    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"Unicode", S_OK);
    for (Index = 0; Index < ARRAY_SIZE(Separators); Index++)
    {
        LineEnd = Separators[Index] == -1 ? 4 : 2;
        Size = 2 + 4 + 2 * LineEnd + 10;
        SetLong(Stream, L"LineSeparator", Separators[Index]);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckText(Stream, -2, L"", S_OK);
        WriteText(Stream, L"A\x00e9", 1, S_OK);
        WriteText(Stream, L"", 1, S_OK);
        WriteText(Stream, L"B\rC\nD", 0, S_OK);
        CheckLong(Stream, L"Size", Size);
        SetLong(Stream, L"Position", 0);
        CheckText(Stream, 1, L"A", S_OK);
        CheckText(Stream, -2, L"\x00e9", S_OK);
        CheckLong(Stream, L"Position", 6 + LineEnd);
        CheckText(Stream, -2, L"", S_OK);
        CheckLong(Stream, L"Position", 6 + 2 * LineEnd);
        CheckText(Stream, -1, L"B\rC\nD", S_OK);
        CheckLong(Stream, L"Position", Size);
        CheckText(Stream, -2, L"", S_OK);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    SetLong(Stream, L"LineSeparator", -1);
}

static void
TestSkipLine(IDispatch *Stream)
{
    SetLong(Stream, L"Type", 2);
    SetLong(Stream, L"LineSeparator", -1);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Position", 0);
    WriteText(Stream, L"first\r\n\r\nlast", 0, S_OK);
    SetLong(Stream, L"Position", 0);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Position", 16);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Position", 20);
    CheckText(Stream, -2, L"last", S_OK);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Position", 28);
    SetLong(Stream, L"Position", 0);
    SetLong(Stream, L"Type", 1);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_ILLEGAL_OPERATION);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    SetLong(Stream, L"Type", 2);
    SetLong(Stream, L"Mode", 1);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Stream, L"A", 0, STG_E_ACCESSDENIED);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Mode", 2);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Stream, L"A\r\nB", 0, S_OK);
    SetLong(Stream, L"Position", 0);
    Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_ILLEGAL_OPERATION);
    CheckText(Stream, -2, L"A", S_OK);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Stream, L"Mode", 0);
}

static void
TestNarrowText(IDispatch *Stream)
{
    static const struct
    {
        PCWSTR Charset;
        WCHAR Input, Output;
        BYTE Bytes[9];
        LONG Length, MarkLength;
    } Cases[] =
    {
        {L"UtF-8", 0x00e9, 0x00e9, {0xef, 0xbb, 0xbf, 'A', 0xc3, 0xa9, '\r', '\n', 'B'}, 9, 3},
        {L"Windows-1250", 0x0104, 0x0104, {'A', 0xa5, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1251", 0x0416, 0x0416, {'A', 0xc6, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1252", 0x00e9, 0x00e9, {'A', 0xe9, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1253", 0x03a9, 0x03a9, {'A', 0xd9, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1254", 0x011e, 0x011e, {'A', 0xd0, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1255", 0x05d0, 0x05d0, {'A', 0xe0, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1256", 0x0627, 0x0627, {'A', 0xc7, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1257", 0x017d, 0x017d, {'A', 0xde, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-1258", 0x0102, 0x0102, {'A', 0xc3, '\r', '\n', 'B'}, 5, 0},
        {L"ISO-8859-1", 0x20ac, L'?', {'A', '?', '\r', '\n', 'B'}, 5, 0},
        {L"ISO-8859-2", 0x0104, 0x0104, {'A', 0xa1, '\r', '\n', 'B'}, 5, 0},
        {L"ISO-8859-5", 0x0416, 0x0416, {'A', 0xb6, '\r', '\n', 'B'}, 5, 0},
        {L"ISO-8859-7", 0x03a9, 0x03a9, {'A', 0xd9, '\r', '\n', 'B'}, 5, 0},
        {L"ISO-8859-15", 0x20ac, 0x20ac, {'A', 0xa4, '\r', '\n', 'B'}, 5, 0},
        {L"US-ASCII", 0x00e9, L'e', {'A', 'e', '\r', '\n', 'B'}, 5, 0},
        {L"IBM437", 0x00e9, 0x00e9, {'A', 0x82, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-874", 0x0e01, 0x0e01, {'A', 0xa1, '\r', '\n', 'B'}, 5, 0},
        {L"Windows-874", 0x20ac, 0x20ac, {'A', 0x80, '\r', '\n', 'B'}, 5, 0},
        {L"TIS-620", 0x0e01, 0x0e01, {'A', 0xa1, '\r', '\n', 'B'}, 5, 0},
        {L"TIS-620", 0x20ac, 0x20ac, {'A', 0x80, '\r', '\n', 'B'}, 5, 0},
    };
    UINT Index;

    for (Index = 0; Index < ARRAY_SIZE(Cases); Index++)
    {
        WCHAR Text[] = {L'A', Cases[Index].Input, 0};
        WCHAR Expected[] = {Cases[Index].Output, 0};

        winetest_push_context("charset %s", wine_dbgstr_w(Cases[Index].Charset));
        SetLong(Stream, L"Type", 2);
        SetCharset(Stream, Cases[Index].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteText(Stream, L"", 0, S_OK);
        CheckLong(Stream, L"Position", Cases[Index].MarkLength);
        WriteText(Stream, Text, 1, S_OK);
        WriteText(Stream, L"B", 0, S_OK);
        CheckLong(Stream, L"Size", Cases[Index].Length);
        SetLong(Stream, L"Position", 0);
        CheckText(Stream, 1, L"A", S_OK);
        CheckLong(Stream, L"Position", Cases[Index].MarkLength + 1);
        CheckText(Stream, -2, Expected, S_OK);
        CheckLong(Stream, L"Position", Cases[Index].Length - 1);
        CheckText(Stream, -1, L"B", S_OK);
        SetLong(Stream, L"Position", 0);
        SetLong(Stream, L"Type", 1);
        CheckStreamBytes(Stream, Cases[Index].Bytes, Cases[Index].Length);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        winetest_pop_context();
    }

    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"UTF-8", S_OK);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Stream, L"A\xd83d\xde03" L"B", 0, S_OK);
    CheckLong(Stream, L"Size", 9);
    SetLong(Stream, L"Position", 0);
    CheckText(Stream, -1, L"A\xd83d\xde03" L"B", S_OK);
    SetLong(Stream, L"Position", 0);
    CheckText(Stream, 1, L"A", S_OK);
    CheckText(Stream, 2, L"\xd83d\xde03", S_OK);
    CheckLong(Stream, L"Position", 8);
    CheckText(Stream, 1, L"B", S_OK);
    SetLong(Stream, L"Position", 0);
    CheckText(Stream, 1, L"A", S_OK);
    CheckText(Stream, 1, L"\xd83d", S_OK);
    CheckLong(Stream, L"Position", 7);
    CheckText(Stream, 1, NULL, E_INVALIDARG);
    CheckLong(Stream, L"Position", 9);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetCharset(Stream, L"Unicode", S_OK);
}

static void
TestDoubleByteText(IDispatch *Stream)
{
    static const struct
    {
        PCWSTR Charset;
        WCHAR Character;
        BYTE Bytes[6];
    } Cases[] =
    {
        {L"Shift_JIS",      0x3042, {'A', 0x82, 0xa0, '\r', '\n', 'B'}},
        {L"GB2312",         0x4e2d, {'A', 0xd6, 0xd0, '\r', '\n', 'B'}},
        {L"Big5",           0x4e2d, {'A', 0xa4, 0xa4, '\r', '\n', 'B'}},
        {L"ks_c_5601-1987", 0xac00, {'A', 0xb0, 0xa1, '\r', '\n', 'B'}},
    };
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        WCHAR Text[] = {L'A', Cases[i].Character, 0};

        winetest_push_context("charset %s", wine_dbgstr_w(Cases[i].Charset));
        SetLong(Stream, L"Type", 2);
        SetCharset(Stream, Cases[i].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteText(Stream, Text, 1, S_OK);
        WriteText(Stream, L"B", 0, S_OK);
        CheckLong(Stream, L"Size", sizeof(Cases[i].Bytes));

        SetLong(Stream, L"Position", 0);
        CheckText(Stream, 1, L"A", S_OK);
        CheckLong(Stream, L"Position", 1);
        CheckText(Stream, 1, Text + 1, S_OK);
        CheckLong(Stream, L"Position", 3);
        CheckText(Stream, -2, L"", S_OK);
        CheckLong(Stream, L"Position", 5);
        CheckText(Stream, -1, L"B", S_OK);
        SetLong(Stream, L"Position", 0);
        SetLong(Stream, L"Type", 1);
        CheckStreamBytes(Stream, Cases[i].Bytes, sizeof(Cases[i].Bytes));
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        winetest_pop_context();
    }
}

static void
TestUtf16ByteOrder(IDispatch *Stream)
{
    static const BYTE LittleEndian[] = {0xff, 0xfe, 'A', 0, 0xe9, 0, '\r', 0, '\n', 0, 'B', 0};
    static const BYTE BigEndian[] = {0, 'A', 0, 0xe9, 0, '\r', 0, '\n', 0, 'B'};
    static const BYTE BigEndianCRLF[] = {0, 'A', 0, 0xe9, '\r', '\n', 0, 'B'};
    static const BYTE BigEndianCR[] = {0, 'A', 0, 0xe9, '\r', 0, 'B'};
    static const BYTE BigEndianLF[] = {0, 'A', 0, 0xe9, '\n', 0, 'B'};
    static const struct
    {
        PCWSTR Charset;
        LONG Separator, WriteOption;
        PCWSTR Input, Line, Tail;
        const BYTE *Bytes;
        LONG Length, MarkLength, AfterLine;
    } Cases[] =
    {
        {L"UTF-16LE", -1, 1, L"A\u00e9", L"", L"B", LittleEndian, sizeof(LittleEndian), 2, 10},
        {L"UTF-16BE", -1, 1, L"A\u00e9", L"\u0d0aB", L"", BigEndianCRLF, sizeof(BigEndianCRLF), 0, 8},
        {L"UTF-16BE", 13, 1, L"A\u00e9", NULL, NULL, BigEndianCR, sizeof(BigEndianCR), 0, 0},
        {L"UTF-16BE", 10, 1, L"A\u00e9", NULL, NULL, BigEndianLF, sizeof(BigEndianLF), 0, 0},
        {L"UTF-16BE", -1, 0, L"A\u00e9\r\n", L"", L"B", BigEndian, sizeof(BigEndian), 0, 8},
    };
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        winetest_push_context("charset %s, separator %ld, write option %ld", wine_dbgstr_w(Cases[i].Charset),
                              Cases[i].Separator, Cases[i].WriteOption);
        SetLong(Stream, L"Type", 2);
        SetCharset(Stream, Cases[i].Charset, S_OK);
        SetLong(Stream, L"LineSeparator", Cases[i].Separator);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteText(Stream, L"", 0, S_OK);
        CheckLong(Stream, L"Position", Cases[i].MarkLength);
        WriteText(Stream, Cases[i].Input, Cases[i].WriteOption, S_OK);
        WriteText(Stream, L"B", 0, S_OK);
        CheckLong(Stream, L"Size", Cases[i].Length);

        SetLong(Stream, L"Position", 0);
        CheckText(Stream, 1, L"A", S_OK);
        CheckLong(Stream, L"Position", Cases[i].MarkLength + 2);
        CheckText(Stream, 1, L"\u00e9", S_OK);
        CheckLong(Stream, L"Position", Cases[i].MarkLength + 4);
        if (Cases[i].Line)
        {
            CheckText(Stream, -2, Cases[i].Line, S_OK);
            CheckLong(Stream, L"Position", Cases[i].AfterLine);
            CheckText(Stream, -1, Cases[i].Tail, S_OK);
        }
        SetLong(Stream, L"Position", 0);
        SetLong(Stream, L"Type", 1);
        CheckStreamBytes(Stream, Cases[i].Bytes, Cases[i].Length);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        winetest_pop_context();
    }
}

static void
TestUtf16BigEndianReadPastLastCharacter(IDispatch *Stream)
{
    static const struct
    {
        LONG Start, Count, Position;
        VARIANT_BOOL Eos;
        HRESULT Status;
        PCWSTR Text;
    } Cases[] =
    {
        {0, 1, 2, VARIANT_FALSE, S_OK, L"A"},
        {0, -1, 3, VARIANT_TRUE, S_OK, L"A"},
        {0, 2, 3, VARIANT_TRUE, S_OK, L"A"},
        {0, -2, 3, VARIANT_TRUE, E_INVALIDARG, NULL},
        {2, -1, 3, VARIANT_TRUE, S_OK, L""},
        {2, 1, 3, VARIANT_TRUE, S_OK, L""},
    };
    static const BYTE Bytes[] = {0, 'A', '\r'};
    static const LONG SkipPositions[] = {0, 2};
    UINT i;

    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"UTF-16BE", S_OK);
    SetLong(Stream, L"LineSeparator", '\r');
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Stream, L"A", 1, S_OK);
    CheckLong(Stream, L"Size", sizeof(Bytes));
    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        VARIANT Result = {0};

        winetest_push_context("UTF-16BE ReadText(%ld) at %ld", Cases[i].Count, Cases[i].Start);
        SetLong(Stream, L"Position", Cases[i].Start);
        CheckText(Stream, Cases[i].Count, Cases[i].Text, Cases[i].Status);
        CheckLong(Stream, L"Position", Cases[i].Position);
        Invoke(Stream, L"EOS", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
        ok(V_VT(&Result) == VT_BOOL, "EOS has type %u\n", V_VT(&Result));
        if (V_VT(&Result) == VT_BOOL)
            ok(V_BOOL(&Result) == Cases[i].Eos, "EOS is %d, expected %d\n", V_BOOL(&Result), Cases[i].Eos);
        VariantClear(&Result);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAY_SIZE(SkipPositions); ++i)
    {
        VARIANT Result = {0};

        winetest_push_context("UTF-16BE SkipLine at %ld", SkipPositions[i]);
        SetLong(Stream, L"Position", SkipPositions[i]);
        Invoke(Stream, L"SkipLine", DISPATCH_METHOD, NULL, 0, NULL, E_INVALIDARG);
        CheckLong(Stream, L"Position", sizeof(Bytes));
        Invoke(Stream, L"EOS", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
        ok(V_VT(&Result) == VT_BOOL, "EOS has type %u\n", V_VT(&Result));
        if (V_VT(&Result) == VT_BOOL)
            ok(V_BOOL(&Result) == VARIANT_TRUE, "EOS is %d\n", V_BOOL(&Result));
        VariantClear(&Result);
        winetest_pop_context();
    }
    SetLong(Stream, L"Position", 0);
    SetLong(Stream, L"Type", 1);
    CheckStreamBytes(Stream, Bytes, sizeof(Bytes));
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
TestSaveText(IDispatch *Stream)
{
    static const BYTE Unicode[] = {0xff, 0xfe, 'A', 0, 0xe9, 0, '\r', 0, '\n', 0};
    static const BYTE Utf8[] = {0xef, 0xbb, 0xbf, 'A', 0xc3, 0xa9, '\r', '\n'};
    static const BYTE Cp1252[] = {'A', 0xe9, '\r', '\n'};
    static const struct
    {
        PCWSTR Charset;
        const BYTE *Bytes;
        DWORD Length;
    } Cases[] =
    {
        {L"Unicode", Unicode, sizeof(Unicode)},
        {L"UTF-8", Utf8, sizeof(Utf8)},
        {L"Windows-1252", Cp1252, sizeof(Cp1252)},
    };
    WCHAR Path[MAX_PATH];
    UINT Index;

    if (!MakeTempFile(Path))
        return;
    SetLong(Stream, L"Type", 2);
    SetLong(Stream, L"LineSeparator", -1);
    for (Index = 0; Index < ARRAY_SIZE(Cases); Index++)
    {
        SetCharset(Stream, Cases[Index].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteText(Stream, L"A\x00e9", 1, S_OK);
        SetLong(Stream, L"Position", 0);
        CheckText(Stream, 1, L"A", S_OK);
        FileOperation(Stream, L"SaveToFile", Path, 2, S_OK);
        CheckLong(Stream, L"Position", 0);
        CheckFile(Path, Cases[Index].Bytes, Cases[Index].Length);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    SetCharset(Stream, L"Unicode", S_OK);
    DeleteFileW(Path);
}

static void
TestUtf8IncompleteTail(IDispatch *Stream)
{
    static const struct
    {
        BYTE Bytes[8];
        LONG Size;
        PCWSTR Text;
    } Cases[] =
    {
        {{0xef, 0xbb, 0xbf, 'A', 0xc2}, 5, L"A"},
        {{0xef, 0xbb, 0xbf, 'A', 0xe2, 0x82}, 6, L"A"},
        {{0xef, 0xbb, 0xbf, 'A', 0xf0, 0x9f, 0x98}, 7, L"A"},
        {{0xef, 0xbb, 0xbf, 0xe2, 0x82}, 5, L"\xfffd"},
        {{0xef, 0xbb, 0xbf, 'A', 0xe2, 0x82, 0xac}, 7, L"A\x20ac"},
        {{0xef, 0xbb, 0xbf, 'A', 0xf0, 0x9f, 0x98, 0x83}, 8, L"A\xd83d\xde03"},
    };
    WCHAR Path[MAX_PATH];
    UINT i;

    if (!MakeTempFile(Path))
        return;
    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"UTF-8", S_OK);
    SetLong(Stream, L"LineSeparator", -1);
    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        winetest_push_context("UTF-8 tail case %u", i);
        SetLong(Stream, L"Type", 2);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteFixture(Path, Cases[i].Bytes, Cases[i].Size);
        FileOperation(Stream, L"LoadFromFile", Path, 0, S_OK);
        CheckLong(Stream, L"Size", Cases[i].Size);
        CheckText(Stream, -1, Cases[i].Text, S_OK);
        CheckLong(Stream, L"Position", Cases[i].Size);
        SetLong(Stream, L"Position", 0);
        CheckText(Stream, -2, Cases[i].Text, S_OK);
        CheckLong(Stream, L"Position", Cases[i].Size);
        if (i == 1)
        {
            SetLong(Stream, L"Position", 0);
            CheckText(Stream, 1, L"A", S_OK);
            CheckText(Stream, 1, NULL, E_INVALIDARG);
            CheckLong(Stream, L"Position", Cases[i].Size);
        }
        SetLong(Stream, L"Position", 0);
        SetLong(Stream, L"Type", 1);
        CheckStreamBytes(Stream, Cases[i].Bytes, Cases[i].Size);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        winetest_pop_context();
    }
    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"Unicode", S_OK);
    DeleteFileW(Path);
}

static void
TestLoadText(IDispatch *Stream)
{
    static const BYTE Unicode[] = {0xff, 0xfe, 'F', 0, '\r', 0, '\n', 0, 0xe9, 0};
    static const BYTE Utf8[] = {0xef, 0xbb, 0xbf, 'F', '\r', '\n', 0xc3, 0xa9};
    static const BYTE Cp1252[] = {'F', '\r', '\n', 0xe9};
    static const struct
    {
        PCWSTR Charset;
        const BYTE *Bytes;
        LONG Length, MarkLength;
    } Cases[] =
    {
        {L"Unicode", Unicode, sizeof(Unicode), 2},
        {L"UTF-8", Utf8, sizeof(Utf8), 3},
        {L"Windows-1252", Cp1252, sizeof(Cp1252), 0},
    };
    WCHAR Path[MAX_PATH];
    UINT Index;

    if (!MakeTempFile(Path))
        return;
    SetLong(Stream, L"Type", 2);
    SetLong(Stream, L"LineSeparator", -1);
    for (Index = 0; Index < ARRAY_SIZE(Cases); Index++)
    {
        SetCharset(Stream, Cases[Index].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteFixture(Path, Cases[Index].Bytes + Cases[Index].MarkLength,
                     Cases[Index].Length - Cases[Index].MarkLength);
        FileOperation(Stream, L"LoadFromFile", Path, 0, S_OK);
        CheckLong(Stream, L"Position", 0);
        CheckLong(Stream, L"Size", Cases[Index].Length);
        CheckText(Stream, -2, L"F", S_OK);
        CheckText(Stream, -1, L"\x00e9", S_OK);

        FileOperation(Stream, L"SaveToFile", Path, 2, S_OK);
        CheckFile(Path, Cases[Index].Bytes, Cases[Index].Length);
        FileOperation(Stream, L"LoadFromFile", Path, 0, S_OK);
        CheckLong(Stream, L"Size", Cases[Index].Length);
        CheckText(Stream, -2, L"F", S_OK);
        DeleteFileW(Path);
        FileOperation(Stream, L"LoadFromFile", Path, 0, ADO_E_OPENING_FILE);
        CheckLong(Stream, L"Position", 0);
        CheckLong(Stream, L"Size", Cases[Index].Length);
        CheckText(Stream, -2, L"F", S_OK);

        WriteFixture(Path, Cases[Index].Bytes, 0);
        FileOperation(Stream, L"LoadFromFile", Path, 0, S_OK);
        CheckLong(Stream, L"Size", Cases[Index].MarkLength);
        CheckText(Stream, -1, L"", S_OK);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    SetCharset(Stream, L"Unicode", S_OK);
    DeleteFileW(Path);
}

static void
TestLoadMarkedUtf16(IDispatch *Stream)
{
    static const BYTE LittleEndian[] = {0xff, 0xfe, 'A', 0, 0xe9, 0};
    static const BYTE BigEndian[] = {0xfe, 0xff, 0, 'A', 0, 0xe9};
    static const BYTE LittleEndianOdd[] = {0xff, 0xfe, 'A', 0, 0xe9, 0, 0x42};
    static const BYTE BigEndianOdd[] = {0xfe, 0xff, 0, 'A', 0, 0xe9, 0x42};
    static const struct
    {
        PCWSTR Charset, Text;
        const BYTE *Input, *Output;
        LONG Length;
    } Cases[] =
    {
        {L"Unicode", L"A\u00e9", BigEndian, LittleEndian, sizeof(BigEndian)},
        {L"UTF-16LE", L"A\u00e9", BigEndian, LittleEndian, sizeof(BigEndian)},
        {L"UTF-16BE", L"\ufeffA\u00e9", BigEndian, BigEndian, sizeof(BigEndian)},
        {L"UTF-16LE", NULL, BigEndianOdd, LittleEndianOdd, sizeof(BigEndianOdd)},
        {L"UTF-16LE", L"", BigEndian, LittleEndian, 2},
    };
    WCHAR Path[MAX_PATH];
    UINT i;

    if (!MakeTempFile(Path))
        return;
    SetLong(Stream, L"Type", 2);
    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        winetest_push_context("loading charset %s", wine_dbgstr_w(Cases[i].Charset));
        WriteFixture(Path, Cases[i].Input, Cases[i].Length);
        SetCharset(Stream, Cases[i].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        FileOperation(Stream, L"LoadFromFile", Path, 0, S_OK);
        CheckLong(Stream, L"Position", 0);
        CheckLong(Stream, L"Size", Cases[i].Length);
        if (Cases[i].Text)
            CheckText(Stream, -1, Cases[i].Text, S_OK);
        FileOperation(Stream, L"SaveToFile", Path, 2, S_OK);
        CheckFile(Path, Cases[i].Output, Cases[i].Length);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        winetest_pop_context();
    }
    DeleteFileW(Path);
    SetCharset(Stream, L"Unicode", S_OK);
}

static void
CopyTo(IDispatch *Source, IDispatch *Target, LONG Count, HRESULT Expected)
{
    VARIANT Args[2] = {0};

    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = Count;
    V_VT(&Args[1]) = VT_DISPATCH;
    V_DISPATCH(&Args[1]) = Target;
    Invoke(Source, L"CopyTo", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, Expected);
}

static void
TestLocalTextPosition(IDispatch *Stream)
{
    static const struct
    {
        PCWSTR Charset;
        LONG Size;
    } Cases[] = {{L"Unicode", 10}, {L"UTF-8", 8}, {L"Windows-1252", 4}};
    static const WCHAR SampleText[] = L"A\x00e9" L"BC";
    UINT Index;

    SetLong(Stream, L"Type", 2);
    for (Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        SetCharset(Stream, Cases[Index].Charset, S_OK);
        Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        WriteText(Stream, SampleText, 0, S_OK);
        CheckLong(Stream, L"Size", Cases[Index].Size);
        SetLong(Stream, L"Position", 1);
        PutLong(Stream, L"Position", Cases[Index].Size + 1, E_INVALIDARG);
        CheckLong(Stream, L"Position", 1);
        CheckLong(Stream, L"Size", Cases[Index].Size);
        SetLong(Stream, L"Position", Cases[Index].Size);
        CheckLong(Stream, L"Position", Cases[Index].Size);
        SetLong(Stream, L"Position", 0);
        CheckText(Stream, -1, SampleText, S_OK);
        Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    SetCharset(Stream, L"Unicode", S_OK);
}

static void
TestCopyToSelf(IDispatch *Stream)
{
    static const LONG Counts[] = {0, 1, -1};
    static const WCHAR SampleText[] = L"A\x00e9" L"BC";
    UINT Index;

    SetLong(Stream, L"Type", 1);
    CopyTo(Stream, Stream, 1, S_OK);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Stream, Sample, sizeof(Sample));
    SetLong(Stream, L"Position", 1);
    CopyTo(Stream, Stream, -2, S_OK);
    CheckLong(Stream, L"Position", 1);
    for (Index = 0; Index < ARRAY_SIZE(Counts); ++Index)
    {
        SetLong(Stream, L"Position", 1);
        CopyTo(Stream, Stream, Counts[Index], S_OK);
        CheckLong(Stream, L"Position", 1);
        CheckLong(Stream, L"Size", sizeof(Sample));
    }
    SetLong(Stream, L"Position", 0);
    CheckStreamBytes(Stream, Sample, sizeof(Sample));
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    SetLong(Stream, L"Type", 2);
    SetCharset(Stream, L"UTF-8", S_OK);
    Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Stream, SampleText, 0, S_OK);
    for (Index = 0; Index < ARRAY_SIZE(Counts); ++Index)
    {
        SetLong(Stream, L"Position", 0);
        CopyTo(Stream, Stream, Counts[Index], S_OK);
        CheckLong(Stream, L"Position", 0);
        CheckLong(Stream, L"Size", 8);
    }
    SetLong(Stream, L"Position", 0);
    CheckText(Stream, -1, SampleText, S_OK);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetCharset(Stream, L"Unicode", S_OK);
}

static void
TestCopyText(IDispatch *Source)
{
    static const BYTE Raw[] = {0xff, 0xfe, 'i', 'l'};
    static const BYTE Tail[] = {'t', 'a', 'i', 'l'};
    IDispatch *Target;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Stream, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Target);
    ok(hr == S_OK, "Text copy target activation returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    SetLong(Source, L"Type", 2);
    SetCharset(Source, L"Unicode", S_OK);
    Invoke(Source, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Source, L"A\x00e9" L"BC", 0, S_OK);
    SetLong(Source, L"Position", 0);

    SetLong(Target, L"Type", 2);
    SetCharset(Target, L"UTF-8", S_OK);
    Invoke(Target, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteText(Target, L"tail", 0, S_OK);
    SetLong(Target, L"Position", 0);
    CopyTo(Source, Target, 0, S_OK);
    CheckLong(Source, L"Position", 0);
    CheckLong(Target, L"Position", 0);
    CopyTo(Source, Target, 2, S_OK);
    CheckLong(Source, L"Position", 6);
    CheckLong(Target, L"Position", 6);
    SetLong(Target, L"Position", 0);
    CheckText(Target, -1, L"A\x00e9l", S_OK);
    Invoke(Target, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    SetLong(Source, L"Position", 0);
    SetLong(Target, L"Type", 1);
    Invoke(Target, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Target, Tail, sizeof(Tail));
    SetLong(Target, L"Position", 0);
    CopyTo(Source, Target, 2, S_OK);
    CheckLong(Source, L"Position", 2);
    CheckLong(Target, L"Position", 2);
    SetLong(Target, L"Position", 0);
    CheckStreamBytes(Target, Raw, sizeof(Raw));
    Invoke(Target, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Source, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Target);
}

static void
TestCopy(IDispatch *Source)
{
    static const BYTE Initial[] = {0x11, 0x22, 0x33, 0x44};
    static const BYTE Expected[] = {0x11, 0x42, 0xa5, 0x44};
    IDispatch *Target;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Stream, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Target);
    ok(hr == S_OK, "Target activation returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    SetLong(Source, L"Type", 1);
    SetLong(Target, L"Type", 1);
    CopyTo(Source, Target, 1, ADO_E_OBJECT_CLOSED);
    Invoke(Source, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Source, Sample, sizeof(Sample));
    SetLong(Source, L"Position", 2);
    CopyTo(Source, Target, 1, ADO_E_INVALID_ARGUMENT);
    CheckLong(Source, L"Position", 2);

    Invoke(Target, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    WriteBytes(Target, Initial, sizeof(Initial));
    SetLong(Target, L"Position", 1);
    CopyTo(Source, Target, -2, ADO_E_INVALID_ARGUMENT);
    CopyTo(Source, Target, 0, S_OK);
    CheckLong(Source, L"Position", 2);
    CheckLong(Target, L"Position", 1);
    CopyTo(Source, Target, 1, S_OK);
    CheckLong(Source, L"Position", 3);
    CheckLong(Target, L"Position", 2);
    CopyTo(Source, Target, 9, S_OK);
    CheckLong(Source, L"Position", sizeof(Sample));
    CheckLong(Target, L"Position", 3);
    CopyTo(Source, Target, -1, S_OK);
    CheckLong(Target, L"Position", 3);
    CheckLong(Target, L"Size", sizeof(Expected));
    SetLong(Target, L"Position", 0);
    CheckStreamBytes(Target, Expected, sizeof(Expected));

    SetLong(Source, L"Position", 0);
    CopyTo(Source, Target, -1, S_OK);
    CheckLong(Source, L"Position", sizeof(Sample));
    CheckLong(Target, L"Position", sizeof(Expected) + sizeof(Sample));
    SetLong(Target, L"Position", sizeof(Expected));
    CheckStreamBytes(Target, Sample, sizeof(Sample));
    Invoke(Target, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    SetLong(Target, L"Type", 2);
    Invoke(Target, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    SetLong(Source, L"Position", 0);
    CopyTo(Source, Target, 1, ADO_E_ILLEGAL_OPERATION);
    CheckLong(Source, L"Position", 0);
    CheckLong(Target, L"Position", 0);
    Invoke(Target, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Source, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Target);
}

static void
TestLoad(IDispatch *Stream, PCWSTR Existing, PCWSTR Missing)
{
    static const BYTE Shorter[] = {0x7f, 0xf0};

    DeleteFileW(Missing);
    SetLong(Stream, L"Position", 1);
    FileOperation(Stream, L"LoadFromFile", Missing, 0, ADO_E_OPENING_FILE);
    CheckLong(Stream, L"Position", 0);
    CheckLong(Stream, L"Size", sizeof(Sample));
    CheckStreamBytes(Stream, Sample, sizeof(Sample));

    WriteFixture(Existing, Shorter, sizeof(Shorter));
    FileOperation(Stream, L"LoadFromFile", Existing, 0, S_OK);
    CheckLong(Stream, L"Size", sizeof(Shorter));
    CheckLong(Stream, L"Position", 0);
    CheckStreamBytes(Stream, Shorter, sizeof(Shorter));

    SetLong(Stream, L"Position", 0);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    FileOperation(Stream, L"SaveToFile", Existing, 2, S_OK);
    CheckFile(Existing, NULL, 0);
}

static void
TestOpenStreamFiles(IDispatch *Stream, PCWSTR Existing, PCWSTR New)
{
    if (FAILED(Invoke(Stream, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK)))
        return;
    Invoke(Stream, L"Flush", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Stream, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Size", 0);
    CheckLong(Stream, L"Position", 0);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Stream, L"Size", 0);
    TestSave(Stream, Existing, New);
    TestLoad(Stream, Existing, New);
    Invoke(Stream, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
TestStream(IDispatch *Stream)
{
    WCHAR Existing[MAX_PATH], New[MAX_PATH];

    if (!MakeTempFile(Existing))
        return;
    if (!MakeTempFile(New))
    {
        DeleteFileW(Existing);
        return;
    }
    DeleteFileW(New);
    FileOperation(Stream, L"SaveToFile", New, 2, ADO_E_OBJECT_CLOSED);
    FileOperation(Stream, L"LoadFromFile", Existing, 0, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"Flush", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Stream, L"SetEOS", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    SetLong(Stream, L"Type", 1);
    TestOpenStreamFiles(Stream, Existing, New);
    DeleteFileW(Existing);
    DeleteFileW(New);
}

START_TEST(Stream)
{
    IDispatch *Stream;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_Stream, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Stream);
    ok(hr == S_OK, "Stream activation returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestStream(Stream);
        TestWrite(Stream);
        TestCopy(Stream);
        TestType(Stream);
        TestMode(Stream);
        TestOpen(Stream);
        TestOpenSource(Stream);
        TestBinaryAccess(Stream);
        TestLineSeparator(Stream);
        TestCharset(Stream);
        TestUnicode(Stream);
        TestTextLines(Stream);
        TestSkipLine(Stream);
        TestNarrowText(Stream);
        TestDoubleByteText(Stream);
        TestUtf16ByteOrder(Stream);
        TestUtf16BigEndianReadPastLastCharacter(Stream);
        TestSaveText(Stream);
        TestUtf8IncompleteTail(Stream);
        TestLoadText(Stream);
        TestLoadMarkedUtf16(Stream);
        TestCopyText(Stream);
        TestLocalTextPosition(Stream);
        TestCopyToSelf(Stream);
        IDispatch_Release(Stream);
    }
    CoUninitialize();
}
