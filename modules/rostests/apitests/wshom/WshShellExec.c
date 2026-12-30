/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streams, status and exit code of programs started with WshShell.Exec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <initguid.h>
#include <strsafe.h>
#include "wshom.h"

#define CTL_E_BADFILEMODE MAKE_HRESULT(SEVERITY_ERROR, FACILITY_CONTROL, 54)
#define CTL_E_ENDOFFILE MAKE_HRESULT(SEVERITY_ERROR, FACILITY_CONTROL, 62)
#define CTL_E_OBJECTNOTSET MAKE_HRESULT(SEVERITY_ERROR, FACILITY_CONTROL, 91)

static WCHAR TempFile[MAX_PATH];
static WCHAR ModulePath[MAX_PATH];
static WCHAR Unset[] = L"unset";

static IWshShell3 *CreateShell(void)
{
    IWshShell3 *pShell;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_WshShell, NULL, CLSCTX_INPROC_SERVER, &IID_IWshShell3, (void **)&pShell);
    ok(hr == S_OK, "Creating WScript.Shell returned 0x%08lx\n", hr);
    return SUCCEEDED(hr) ? pShell : NULL;
}

static IWshExec *StartCommand(IWshShell3 *pShell, PCWSTR Command)
{
    IWshExec *pExec = NULL;
    BSTR Text;
    HRESULT hr;

    Text = SysAllocString(Command);
    hr = IWshShell3_Exec(pShell, Text, &pExec);
    SysFreeString(Text);
    ok(hr == S_OK, "Exec(%ls) returned 0x%08lx\n", Command, hr);
    return SUCCEEDED(hr) ? pExec : NULL;
}

static void WaitForCommand(IWshExec *pExec)
{
    HANDLE hProcess;
    DWORD Wait;
    int Pid = 0;
    HRESULT hr;

    hr = IWshExec_get_ProcessID(pExec, &Pid);
    ok(hr == S_OK, "ProcessID returned 0x%08lx\n", hr);
    hProcess = OpenProcess(SYNCHRONIZE, FALSE, Pid);
    ok(hProcess != NULL, "OpenProcess(%d) failed with %lu\n", Pid, GetLastError());
    if (!hProcess)
        return;
    Wait = WaitForSingleObject(hProcess, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "Waiting for the program returned %lu\n", Wait);
    CloseHandle(hProcess);
}

static IWshExec *RunCommand(IWshShell3 *pShell, PCWSTR Command)
{
    IWshExec *pExec;

    pExec = StartCommand(pShell, Command);
    if (pExec)
        WaitForCommand(pExec);
    return pExec;
}

static ITextStream *GetStream(IWshExec *pExec, int Which)
{
    ITextStream *pStream = NULL;
    HRESULT hr;

    if (Which == 0)
        hr = IWshExec_get_StdIn(pExec, &pStream);
    else if (Which == 1)
        hr = IWshExec_get_StdOut(pExec, &pStream);
    else
        hr = IWshExec_get_StdErr(pExec, &pStream);
    ok(hr == S_OK, "Getting stream %d returned 0x%08lx\n", Which, hr);
    return SUCCEEDED(hr) ? pStream : NULL;
}

static void CheckText(HRESULT hr, BSTR Text, HRESULT Expected, PCWSTR ExpectedText, PCSTR Name, int Line)
{
    ok_(__FILE__, Line)(hr == Expected, "%s returned 0x%08lx instead of 0x%08lx\n", Name, hr, Expected);
    ok_(__FILE__, Line)(Text != Unset, "%s left the text unset\n", Name);
    if (Text == Unset)
        return;
    if (ExpectedText)
        ok_(__FILE__, Line)(Text && !wcscmp(Text, ExpectedText), "%s gave [%ls] instead of [%ls]\n", Name, Text, ExpectedText);
    else
        ok_(__FILE__, Line)(Text == NULL, "%s gave [%ls] instead of nothing\n", Name, Text);
    SysFreeString(Text);
}

static void CheckReadAll(ITextStream *pStream, HRESULT Expected, PCWSTR ExpectedText, int Line)
{
    BSTR Text = Unset;
    HRESULT hr;

    hr = ITextStream_ReadAll(pStream, &Text);
    CheckText(hr, Text, Expected, ExpectedText, "ReadAll", Line);
}

static void CheckReadLine(ITextStream *pStream, HRESULT Expected, PCWSTR ExpectedText, int Line)
{
    BSTR Text = Unset;
    HRESULT hr;

    hr = ITextStream_ReadLine(pStream, &Text);
    CheckText(hr, Text, Expected, ExpectedText, "ReadLine", Line);
}

static void CheckRead(ITextStream *pStream, LONG Length, HRESULT Expected, PCWSTR ExpectedText, int Line)
{
    BSTR Text = Unset;
    HRESULT hr;

    hr = ITextStream_Read(pStream, Length, &Text);
    CheckText(hr, Text, Expected, ExpectedText, "Read", Line);
}

static void CheckEnd(ITextStream *pStream, HRESULT Expected, VARIANT_BOOL ExpectedEnd, int Line)
{
    VARIANT_BOOL End = 0x1234;
    HRESULT hr;

    hr = ITextStream_get_AtEndOfStream(pStream, &End);
    ok_(__FILE__, Line)(hr == Expected, "AtEndOfStream returned 0x%08lx instead of 0x%08lx\n", hr, Expected);
    ok_(__FILE__, Line)(End == ExpectedEnd, "AtEndOfStream gave %d instead of %d\n", End, ExpectedEnd);
}

static void CheckPosition(ITextStream *pStream, LONG ExpectedLine, LONG ExpectedColumn, int Line)
{
    LONG LineNumber = -7, Column = -7;
    HRESULT hr;

    hr = ITextStream_get_Line(pStream, &LineNumber);
    ok_(__FILE__, Line)(hr == S_OK, "Line returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(LineNumber == ExpectedLine, "Line is %ld instead of %ld\n", LineNumber, ExpectedLine);
    hr = ITextStream_get_Column(pStream, &Column);
    ok_(__FILE__, Line)(hr == S_OK, "Column returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Column == ExpectedColumn, "Column is %ld instead of %ld\n", Column, ExpectedColumn);
}

static void CheckWriteLine(ITextStream *pStream, PCWSTR String, HRESULT Expected, int Line)
{
    BSTR Text;
    HRESULT hr;

    Text = SysAllocString(String);
    hr = ITextStream_WriteLine(pStream, Text);
    ok_(__FILE__, Line)(hr == Expected, "WriteLine returned 0x%08lx instead of 0x%08lx\n", hr, Expected);
    SysFreeString(Text);
}

static void CheckWrite(ITextStream *pStream, PCWSTR String, HRESULT Expected, int Line)
{
    BSTR Text;
    HRESULT hr;

    Text = SysAllocString(String);
    hr = ITextStream_Write(pStream, Text);
    ok_(__FILE__, Line)(hr == Expected, "Write returned 0x%08lx instead of 0x%08lx\n", hr, Expected);
    SysFreeString(Text);
}

static void CheckState(IWshExec *pExec, WshExecStatus ExpectedStatus, int ExpectedCode, int Line)
{
    WshExecStatus Status = (WshExecStatus)0xdead;
    int Code = 0xdead;
    HRESULT hr;

    hr = IWshExec_get_Status(pExec, &Status);
    ok_(__FILE__, Line)(hr == S_OK, "Status returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Status == ExpectedStatus, "Status is %d instead of %d\n", Status, ExpectedStatus);
    hr = IWshExec_get_ExitCode(pExec, &Code);
    ok_(__FILE__, Line)(hr == S_OK, "ExitCode returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Code == ExpectedCode, "ExitCode is %d instead of %d\n", Code, ExpectedCode);
}

static void TestOutput(IWshShell3 *pShell)
{
    ITextStream *pOut, *pErr;
    IWshExec *pExec;

    pExec = RunCommand(pShell, L"%ComSpec% /c echo hello& echo world& exit 3");
    if (!pExec)
        return;
    CheckState(pExec, WshFinished, 3, __LINE__);
    pOut = GetStream(pExec, 1);
    pErr = GetStream(pExec, 2);
    if (pOut)
    {
        CheckEnd(pOut, S_OK, VARIANT_FALSE, __LINE__);
        CheckReadAll(pOut, S_FALSE, L"hello\r\nworld\r\n", __LINE__);
        CheckEnd(pOut, S_FALSE, VARIANT_TRUE, __LINE__);
        CheckReadAll(pOut, S_FALSE, L"", __LINE__);
        CheckPosition(pOut, 3, 1, __LINE__);
        CheckWrite(pOut, L"x", CTL_E_BADFILEMODE, __LINE__);
        ITextStream_Release(pOut);
    }
    if (pErr)
    {
        CheckEnd(pErr, S_FALSE, VARIANT_TRUE, __LINE__);
        CheckReadAll(pErr, S_FALSE, L"", __LINE__);
        ITextStream_Release(pErr);
    }
    IWshExec_Release(pExec);
}

static void TestLines(IWshShell3 *pShell)
{
    ITextStream *pOut;
    IWshExec *pExec;
    HRESULT hr;

    pExec = RunCommand(pShell, L"%ComSpec% /c echo one& echo two& echo three& echo four& <nul set /p =last& exit 0");
    if (!pExec)
        return;
    CheckState(pExec, WshFinished, 0, __LINE__);
    pOut = GetStream(pExec, 1);
    if (!pOut)
    {
        IWshExec_Release(pExec);
        return;
    }
    CheckPosition(pOut, 1, 1, __LINE__);
    CheckReadLine(pOut, S_OK, L"one", __LINE__);
    CheckPosition(pOut, 2, 1, __LINE__);
    CheckRead(pOut, 2, S_OK, L"tw", __LINE__);
    CheckPosition(pOut, 2, 3, __LINE__);
    hr = ITextStream_SkipLine(pOut);
    ok(hr == S_OK, "SkipLine returned 0x%08lx\n", hr);
    hr = ITextStream_Skip(pOut, 2);
    ok(hr == S_OK, "Skip returned 0x%08lx\n", hr);
    CheckReadLine(pOut, S_OK, L"ree", __LINE__);
    CheckPosition(pOut, 4, 1, __LINE__);
    CheckReadLine(pOut, S_OK, L"four", __LINE__);
    CheckEnd(pOut, S_OK, VARIANT_FALSE, __LINE__);
    CheckReadLine(pOut, S_FALSE, L"last", __LINE__);
    CheckPosition(pOut, 5, 5, __LINE__);
    CheckEnd(pOut, S_FALSE, VARIANT_TRUE, __LINE__);
    CheckReadLine(pOut, S_FALSE, L"", __LINE__);
    CheckRead(pOut, 1, S_FALSE, L"", __LINE__);
    hr = ITextStream_SkipLine(pOut);
    ok(hr == CTL_E_ENDOFFILE, "SkipLine at the end returned 0x%08lx\n", hr);
    hr = ITextStream_Skip(pOut, 1);
    ok(hr == CTL_E_ENDOFFILE, "Skip at the end returned 0x%08lx\n", hr);
    CheckPosition(pOut, 5, 5, __LINE__);
    hr = ITextStream_Close(pOut);
    ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
    CheckReadAll(pOut, CTL_E_OBJECTNOTSET, NULL, __LINE__);
    ITextStream_Release(pOut);
    IWshExec_Release(pExec);
}

static void TestErrorOutput(IWshShell3 *pShell)
{
    ITextStream *pErr;
    IWshExec *pExec;

    pExec = RunCommand(pShell, L"%ComSpec% /c (echo oops)1>&2");
    if (!pExec)
        return;
    pErr = GetStream(pExec, 2);
    if (pErr)
    {
        CheckReadAll(pErr, S_FALSE, L"oops\r\n", __LINE__);
        ITextStream_Release(pErr);
    }
    IWshExec_Release(pExec);
}

static void TestReadCodePage(IWshShell3 *pShell)
{
    static const BYTE Bytes[] = { 'A', 0x82, 0xe9, '\r', '\n' };
    WCHAR Command[MAX_PATH + 32];
    WCHAR Expected[8];
    ITextStream *pOut;
    IWshExec *pExec;
    HANDLE hFile;
    DWORD Written;
    int Length;

    hFile = CreateFileW(TempFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (hFile == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(hFile, Bytes, sizeof(Bytes), &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(hFile);
    Length = MultiByteToWideChar(CP_ACP, 0, (PCSTR)Bytes, sizeof(Bytes), Expected, ARRAYSIZE(Expected) - 1);
    Expected[Length] = UNICODE_NULL;

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"%%ComSpec%% /c type \"%s\"", TempFile);
    pExec = RunCommand(pShell, Command);
    if (!pExec)
        return;
    pOut = GetStream(pExec, 1);
    if (pOut)
    {
        CheckReadAll(pOut, S_FALSE, Expected, __LINE__);
        ITextStream_Release(pOut);
    }
    IWshExec_Release(pExec);
}

static void CopyInput(PCSTR Path)
{
    HANDLE hInput, hFile;
    BYTE Buffer[256];
    DWORD Read, Written;

    hInput = GetStdHandle(STD_INPUT_HANDLE);
    hFile = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    while (ReadFile(hInput, Buffer, sizeof(Buffer), &Read, NULL) && Read)
        WriteFile(hFile, Buffer, Read, &Written, NULL);
    CloseHandle(hFile);
    ExitProcess(7);
}

static DWORD ReadTempFile(BYTE *Buffer, DWORD Size)
{
    HANDLE hFile;
    DWORD Read = 0;

    hFile = CreateFileW(TempFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "Opening the copied input failed with %lu\n", GetLastError());
    if (hFile == INVALID_HANDLE_VALUE)
        return 0;
    ok(ReadFile(hFile, Buffer, Size, &Read, NULL), "ReadFile failed with %lu\n", GetLastError());
    CloseHandle(hFile);
    return Read;
}

static void TestInput(IWshShell3 *pShell)
{
    static const WCHAR Accented[] = { 0x00e9, 0x201a, 0 };
    WCHAR Command[2 * MAX_PATH + 32];
    BYTE Expected[64], Buffer[64];
    ITextStream *pIn;
    IWshExec *pExec;
    DWORD Size, Read;
    HRESULT hr;

    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" WshShellExec copy \"%s\"", ModulePath, TempFile);
    pExec = StartCommand(pShell, Command);
    if (!pExec)
        return;
    pIn = GetStream(pExec, 0);
    if (!pIn)
    {
        IWshExec_Terminate(pExec);
        IWshExec_Release(pExec);
        return;
    }
    CheckReadAll(pIn, CTL_E_BADFILEMODE, NULL, __LINE__);
    CheckWriteLine(pIn, L"alpha", S_OK, __LINE__);
    CheckWrite(pIn, L"beta\r\n", S_OK, __LINE__);
    hr = ITextStream_WriteBlankLines(pIn, 2);
    ok(hr == S_OK, "WriteBlankLines returned 0x%08lx\n", hr);
    hr = ITextStream_WriteBlankLines(pIn, -1);
    ok(hr == E_INVALIDARG, "WriteBlankLines(-1) returned 0x%08lx\n", hr);
    CheckWriteLine(pIn, Accented, S_OK, __LINE__);
    CheckPosition(pIn, 6, 1, __LINE__);
    hr = ITextStream_Close(pIn);
    ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
    if (FAILED(hr))
        IWshExec_Terminate(pExec);
    CheckWriteLine(pIn, L"late", CTL_E_OBJECTNOTSET, __LINE__);
    hr = ITextStream_Close(pIn);
    ok(hr == S_FALSE, "Closing again returned 0x%08lx\n", hr);
    ITextStream_Release(pIn);

    WaitForCommand(pExec);
    CheckState(pExec, WshFinished, 7, __LINE__);

    memcpy(Expected, "alpha\r\nbeta\r\n\r\n\r\n", 17);
    Size = 17;
    Size += WideCharToMultiByte(CP_ACP, 0, Accented, 2, (PSTR)Expected + Size, sizeof(Expected) - Size - 2, NULL, NULL);
    Expected[Size++] = '\r';
    Expected[Size++] = '\n';
    Read = ReadTempFile(Buffer, sizeof(Buffer));
    ok(Read == Size && !memcmp(Buffer, Expected, Size), "The program read %lu bytes instead of %lu: %.*s\n",
       Read, Size, (int)Read, Buffer);
    IWshExec_Release(pExec);
}

static void TestRunning(IWshShell3 *pShell)
{
    ITextStream *pIn;
    IWshExec *pExec;
    HRESULT hr = E_FAIL;

    pExec = StartCommand(pShell, L"%ComSpec% /c set /p v=& exit 5");
    if (!pExec)
        return;
    CheckState(pExec, WshRunning, 0, __LINE__);
    pIn = GetStream(pExec, 0);
    if (pIn)
    {
        BSTR Text = SysAllocString(L"x");
        CheckPosition(pIn, 1, 1, __LINE__);
        hr = ITextStream_Write(pIn, Text);
        ok(hr == S_OK, "Write returned 0x%08lx\n", hr);
        CheckPosition(pIn, 1, 2, __LINE__);
        SysFreeString(Text);
        if (SUCCEEDED(hr))
        {
            Text = SysAllocString(L"");
            hr = ITextStream_WriteLine(pIn, Text);
            ok(hr == S_OK, "WriteLine returned 0x%08lx\n", hr);
            CheckPosition(pIn, 2, 1, __LINE__);
            SysFreeString(Text);
        }
        ITextStream_Release(pIn);
    }
    if (FAILED(hr))
        IWshExec_Terminate(pExec);
    WaitForCommand(pExec);
    CheckState(pExec, WshFinished, SUCCEEDED(hr) ? 5 : 0, __LINE__);
    IWshExec_Release(pExec);
}

static void CheckFlag(HRESULT hr, VARIANT_BOOL Flag, HRESULT Expected, VARIANT_BOOL ExpectedFlag, PCSTR Name, int Line)
{
    ok_(__FILE__, Line)(hr == Expected, "%s returned 0x%08lx instead of 0x%08lx\n", Name, hr, Expected);
    ok_(__FILE__, Line)(Flag == ExpectedFlag, "%s gave %d instead of %d\n", Name, Flag, ExpectedFlag);
}

static void CheckEndOfLine(ITextStream *pStream, HRESULT Expected, VARIANT_BOOL ExpectedEnd, int Line)
{
    VARIANT_BOOL End = 0x1234;
    HRESULT hr;

    hr = ITextStream_get_AtEndOfLine(pStream, &End);
    CheckFlag(hr, End, Expected, ExpectedEnd, "AtEndOfLine", Line);
}

static void CheckHr(HRESULT hr, HRESULT Expected, PCSTR Name, int Line)
{
    ok_(__FILE__, Line)(hr == Expected, "%s returned 0x%08lx instead of 0x%08lx\n", Name, hr, Expected);
}

static void CheckRefused(ITextStream *pStream, HRESULT ReadError, HRESULT EndError, HRESULT PositionError,
                         HRESULT WriteError, HRESULT WriteLineError, int Line)
{
    VARIANT_BOOL Flag;
    LONG Number;
    BSTR Text;
    HRESULT hr;

    Text = Unset;
    hr = ITextStream_Read(pStream, 1, &Text);
    CheckText(hr, Text, ReadError, NULL, "Read", Line);
    Text = Unset;
    hr = ITextStream_ReadLine(pStream, &Text);
    CheckText(hr, Text, ReadError, NULL, "ReadLine", Line);
    Text = Unset;
    hr = ITextStream_ReadAll(pStream, &Text);
    CheckText(hr, Text, ReadError, NULL, "ReadAll", Line);
    Flag = 0x1234;
    hr = ITextStream_get_AtEndOfStream(pStream, &Flag);
    CheckFlag(hr, Flag, EndError, VARIANT_TRUE, "AtEndOfStream", Line);
    Flag = 0x1234;
    hr = ITextStream_get_AtEndOfLine(pStream, &Flag);
    CheckFlag(hr, Flag, ReadError, VARIANT_FALSE, "AtEndOfLine", Line);
    CheckHr(ITextStream_Skip(pStream, 1), ReadError, "Skip", Line);
    CheckHr(ITextStream_SkipLine(pStream), ReadError, "SkipLine", Line);
    if (PositionError != S_OK)
    {
        Number = -7;
        hr = ITextStream_get_Line(pStream, &Number);
        ok_(__FILE__, Line)(hr == PositionError && Number == 0, "Line returned 0x%08lx, %ld\n", hr, Number);
        Number = -7;
        hr = ITextStream_get_Column(pStream, &Number);
        ok_(__FILE__, Line)(hr == PositionError && Number == 0, "Column returned 0x%08lx, %ld\n", hr, Number);
    }
    Text = SysAllocString(L"x");
    CheckHr(ITextStream_Write(pStream, Text), WriteError, "Write", Line);
    CheckHr(ITextStream_WriteLine(pStream, Text), WriteLineError, "WriteLine", Line);
    CheckHr(ITextStream_WriteBlankLines(pStream, 1), WriteError, "WriteBlankLines", Line);
    SysFreeString(Text);
}

static void TestPartial(IWshShell3 *pShell)
{
    ITextStream *pOut;
    IWshExec *pExec;
    HRESULT hr;

    pExec = RunCommand(pShell, L"%ComSpec% /c echo ab& echo cd& <nul set /p =ef& exit 0");
    if (!pExec)
        return;
    pOut = GetStream(pExec, 1);
    if (pOut)
    {
        CheckEndOfLine(pOut, S_OK, VARIANT_FALSE, __LINE__);
        CheckHr(ITextStream_Skip(pOut, -1), E_INVALIDARG, "Skip(-1)", __LINE__);
        CheckHr(ITextStream_Skip(pOut, 0), S_OK, "Skip(0)", __LINE__);
        CheckRead(pOut, 2, S_OK, L"ab", __LINE__);
        CheckEndOfLine(pOut, S_OK, VARIANT_TRUE, __LINE__);
        CheckRead(pOut, 1, S_OK, L"\r", __LINE__);
        CheckEndOfLine(pOut, S_OK, VARIANT_TRUE, __LINE__);
        CheckHr(ITextStream_SkipLine(pOut), S_OK, "SkipLine", __LINE__);
        CheckPosition(pOut, 2, 1, __LINE__);
        CheckHr(ITextStream_Skip(pOut, 100), S_FALSE, "Skip(100)", __LINE__);
        CheckPosition(pOut, 3, 3, __LINE__);
        CheckEndOfLine(pOut, S_OK, VARIANT_TRUE, __LINE__);
        CheckEnd(pOut, S_FALSE, VARIANT_TRUE, __LINE__);
        ITextStream_Release(pOut);
    }
    IWshExec_Release(pExec);

    pExec = RunCommand(pShell, L"%ComSpec% /c <nul set /p =gh& exit 0");
    if (!pExec)
        return;
    pOut = GetStream(pExec, 1);
    if (pOut)
    {
        CheckHr(ITextStream_SkipLine(pOut), S_FALSE, "SkipLine", __LINE__);
        CheckPosition(pOut, 1, 3, __LINE__);
        CheckEnd(pOut, S_FALSE, VARIANT_TRUE, __LINE__);
        hr = ITextStream_Close(pOut);
        ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
        CheckRefused(pOut, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET, CTL_E_BADFILEMODE,
                     __LINE__);
        ITextStream_Release(pOut);
    }
    IWshExec_Release(pExec);
}

static void TestInheritance(IWshShell3 *pShell)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    WCHAR Command[MAX_PATH + 64];
    ITextStream *pIn;
    IWshExec *pExec;
    HANDLE hEvent;
    DWORD Wait;
    HRESULT hr;

    hEvent = CreateEventW(&Attributes, TRUE, FALSE, NULL);
    ok(hEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (!hEvent)
        return;
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" WshShellExec signal %Iu", ModulePath, (ULONG_PTR)hEvent);
    pExec = RunCommand(pShell, Command);
    if (pExec)
    {
        CheckState(pExec, WshFinished, 1, __LINE__);
        Wait = WaitForSingleObject(hEvent, 0);
        ok(Wait == WAIT_OBJECT_0, "The program did not get the inheritable event: %lu\n", Wait);
        pIn = GetStream(pExec, 0);
        if (pIn)
        {
            CheckRefused(pIn, CTL_E_BADFILEMODE, CTL_E_BADFILEMODE, S_OK, HRESULT_FROM_WIN32(ERROR_NO_DATA),
                         HRESULT_FROM_WIN32(ERROR_NO_DATA), __LINE__);
            CheckPosition(pIn, 1, 1, __LINE__);
            hr = ITextStream_Close(pIn);
            ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
            CheckRefused(pIn, CTL_E_BADFILEMODE, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET, CTL_E_OBJECTNOTSET,
                         __LINE__);
            ITextStream_Release(pIn);
        }
        IWshExec_Release(pExec);
    }
    CloseHandle(hEvent);

    pExec = RunCommand(pShell, L"%ComSpec% /c exit 259");
    if (pExec)
    {
        CheckState(pExec, WshRunning, 0, __LINE__);
        IWshExec_Release(pExec);
    }
}

static void TestTerminate(IWshShell3 *pShell)
{
    IWshExec *pExec;
    HRESULT hr;

    pExec = StartCommand(pShell, L"%ComSpec% /c set /p v=");
    if (!pExec)
        return;
    hr = IWshExec_Terminate(pExec);
    ok(hr == S_OK, "Terminate returned 0x%08lx\n", hr);
    WaitForCommand(pExec);
    CheckState(pExec, WshFinished, 0, __LINE__);
    IWshExec_Release(pExec);
}

START_TEST(WshShellExec)
{
    WCHAR TempPath[MAX_PATH];
    IWshShell3 *pShell;
    char **Argv;
    HRESULT hr;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "copy"))
    {
        CopyInput(Argv[3]);
        return;
    }
    if (Argc >= 4 && !strcmp(Argv[2], "signal"))
        ExitProcess(SetEvent((HANDLE)(ULONG_PTR)_strtoui64(Argv[3], NULL, 10)) ? 1 : 0);

    GetModuleFileNameW(NULL, ModulePath, ARRAYSIZE(ModulePath));
    GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    GetTempFileNameW(TempPath, L"wsh", 0, TempFile);

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize returned 0x%08lx\n", hr);

    pShell = CreateShell();
    if (pShell)
    {
        TestOutput(pShell);
        TestLines(pShell);
        TestErrorOutput(pShell);
        TestReadCodePage(pShell);
        TestInput(pShell);
        TestRunning(pShell);
        TestTerminate(pShell);
        TestPartial(pShell);
        TestInheritance(pShell);
        IWshShell3_Release(pShell);
    }

    CoUninitialize();
    DeleteFileW(TempFile);
}
