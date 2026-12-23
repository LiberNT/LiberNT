/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check full-width characters in pseudoconsole output
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include <string.h>
#include <limits.h>

static const WCHAR Sample[] =
    L"[ZH] \x7248\x672c \x7248\x6743\x6240\x6709 \x56e2\x961f\x3002 [/ZH]\r\n"
    L"\x1b[38;2;221;123;67mProgress\x1b[48;2;42;43;44m 50%\x1b[39m done\x1b[49m!\r\n"
    L"\x1b[31;44mPALETTE_BLUE\x1b[40mPALETTE_BLACK\x1b[49mPALETTE_RESET\x1b[m\r\n";
static const CHAR Expected[] =
    "[ZH] \xe7\x89\x88\xe6\x9c\xac \xe7\x89\x88\xe6\x9d\x83\xe6\x89\x80\xe6\x9c\x89 "
    "\xe5\x9b\xa2\xe9\x98\x9f\xe3\x80\x82 [/ZH]";

static HANDLE OutputPipe;
static DWORD Used;
static CHAR Output[4097];
static BOOL Overflow;

static DWORD WINAPI
ReadOutput(void *Unused)
{
    CHAR buffer[512];
    DWORD size;
    UNREFERENCED_PARAMETER(Unused);
    while (ReadFile(OutputPipe, buffer, sizeof(buffer), &size, NULL) && size)
    {
        if (size >= sizeof(Output) - Used)
            Overflow = TRUE;
        else if (!Overflow)
        {
            CopyMemory(Output + Used, buffer, size);
            Used += size;
        }
    }
    return 0;
}

#define BG_DEFAULT (-1)
#define BG_RGB (-2)

/* The background in effect where Marker is first printed: BG_DEFAULT, BG_RGB or the SGR color number */
static int
BackgroundAt(PCSTR Marker)
{
    SIZE_T length = strlen(Marker);
    int background = BG_DEFAULT;

    for (DWORD i = 0; i < Used; ++i)
    {
        if (Output[i] == 27 && i + 1 < Used && Output[i + 1] == '[')
        {
            unsigned int params[16], count = 0, value = 0;
            BOOL digits = FALSE;
            DWORD j;

            for (j = i + 2; j < Used; ++j)
            {
                unsigned char ch = Output[j];
                if (ch >= '0' && ch <= '9')
                {
                    value = value * 10 + (ch - '0');
                    digits = TRUE;
                }
                else if (ch == ';' || ch == ':')
                {
                    if (count < ARRAYSIZE(params))
                        params[count++] = value;
                    value = 0;
                    digits = FALSE;
                }
                else if (ch >= 0x40 && ch <= 0x7e)
                    break;
            }
            if (j < Used && Output[j] == 'm')
            {
                if ((digits || !count) && count < ARRAYSIZE(params))
                    params[count++] = value;
                for (unsigned int k = 0; k < count; ++k)
                {
                    if (params[k] == 0 || params[k] == 49)
                        background = BG_DEFAULT;
                    else if (params[k] >= 40 && params[k] <= 47)
                        background = params[k] - 40;
                    else if (params[k] >= 100 && params[k] <= 107)
                        background = params[k] - 100 + 8;
                    else if ((params[k] == 38 || params[k] == 48) && k + 1 < count)
                    {
                        if (params[k] == 48)
                            background = params[k + 1] == 5 && k + 2 < count ? (int)params[k + 2] : BG_RGB;
                        k += params[k + 1] == 2 ? 4 : 2;
                    }
                }
            }
            i = j;
        }
        else if (Used - i >= length && !memcmp(&Output[i], Marker, length))
            return background;
    }
    return INT_MIN;
}

static BOOL
ContainsSample(void)
{
    CHAR text[sizeof(Output) + 1];
    DWORD count = 0;
    for (DWORD i = 0; i < Used; ++i)
    {
        unsigned char ch = Output[i];
        if (ch != 27)
        {
            if (ch >= 32)
                text[count++] = ch;
        }
        else if (i + 1 < Used && Output[i + 1] == '[')
        {
            for (i += 2; i < Used; ++i)
            {
                unsigned char end = Output[i];
                if (end >= 0x40 && end <= 0x7e)
                    break;
            }
        }
        else if (i + 1 < Used && Output[i + 1] == ']')
        {
            for (i += 2; i < Used; ++i)
            {
                if (Output[i] == 7)
                    break;
                if (Output[i] == 27 && i + 1 < Used && Output[i + 1] == '\\')
                {
                    ++i;
                    break;
                }
            }
        }
    }
    text[count] = '\0';
    return strstr(text, Expected) != NULL;
}

static DWORD
WriteSample(void)
{
    HANDLE output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, 0, NULL);
    if (output == INVALID_HANDLE_VALUE)
        return 1;
    DWORD written = 0;
    BOOL success = SetConsoleMode(output, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING) &&
                   WriteConsoleW(output, Sample, ARRAYSIZE(Sample) - 1, &written, NULL);
    CloseHandle(output);
    return !success || written != ARRAYSIZE(Sample) - 1;
}

START_TEST(PseudoConsoleVtOutput)
{
    typedef HRESULT (WINAPI *CreateFn)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
    typedef void (WINAPI *CloseFn)(HPCON);
    HANDLE inputRead = NULL, inputWrite = NULL, outputWrite = NULL, reader = NULL;
    HPCON pseudo = NULL;
    STARTUPINFOEXW startup = { { sizeof(startup) } };
    PROCESS_INFORMATION process = {0};
    SIZE_T length = 0;
    char **args;
    WCHAR module[MAX_PATH], command[MAX_PATH + 50];
    COORD size = {100, 25};
    DWORD child = 255;
    DWORD setup = 1;
    BOOL attributesInitialized = FALSE;

    if (winetest_get_mainargs(&args) >= 3 && !strcmp(args[2], "child"))
    {
        ExitProcess(WriteSample());
    }

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    CreateFn create = (CreateFn)(PVOID)GetProcAddress(kernel32, "CreatePseudoConsole");
    CloseFn close = (CloseFn)(PVOID)GetProcAddress(kernel32, "ClosePseudoConsole");
    if (!create || !close)
    {
        skip("Pseudoconsole is unavailable\n");
        return;
    }

    if (!CreatePipe(&inputRead, &inputWrite, NULL, 0) ||
        !CreatePipe(&OutputPipe, &outputWrite, NULL, 0) ||
        FAILED(create(size, inputRead, outputWrite, 0, &pseudo)))
        goto cleanup;
    CloseHandle(inputRead);
    inputRead = NULL;
    CloseHandle(outputWrite);
    outputWrite = NULL;
    reader = CreateThread(NULL, 0, ReadOutput, NULL, 0, NULL);
    if (!reader)
        goto cleanup;

    setup = 2;
    InitializeProcThreadAttributeList(NULL, 1, 0, &length);
    startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, length);
    if (!startup.lpAttributeList || !InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &length))
        goto cleanup;
    attributesInitialized = TRUE;
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                   pseudo, sizeof(pseudo), NULL, NULL) ||
        !GetModuleFileNameW(NULL, module, ARRAYSIZE(module)) ||
        FAILED(StringCchPrintfW(command, ARRAYSIZE(command), L"\"%s\" PseudoConsoleVtOutput child", module)))
        goto cleanup;

    setup = 3;
    if (!CreateProcessW(module, command, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT,
                        NULL, NULL, &startup.StartupInfo, &process))
        goto cleanup;
    if (WaitForSingleObject(process.hProcess, 12000) != WAIT_OBJECT_0)
    {
        TerminateProcess(process.hProcess, 99);
        WaitForSingleObject(process.hProcess, 1000);
        goto cleanup;
    }
    if (GetExitCodeProcess(process.hProcess, &child))
        setup = 0;

cleanup:
    if (pseudo)
        close(pseudo);
    if (inputRead)
        CloseHandle(inputRead);
    if (inputWrite)
        CloseHandle(inputWrite);
    if (outputWrite)
        CloseHandle(outputWrite);
    if (reader)
    {
        if (WaitForSingleObject(reader, 10000) != WAIT_OBJECT_0)
            setup = 4;
        CloseHandle(reader);
    }
    if (OutputPipe)
        CloseHandle(OutputPipe);
    if (process.hThread)
        CloseHandle(process.hThread);
    if (process.hProcess)
        CloseHandle(process.hProcess);
    if (attributesInitialized)
        DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (startup.lpAttributeList)
        HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);

    ok(!setup && !child && !Overflow, "Pseudoconsole setup %lu, child %lu, overflow %u\n",
       setup, child, Overflow);
    if (!setup && !child && !Overflow)
    {
        ok(ContainsSample(), "Each wide character should appear exactly once in the UTF-8 output\n");
        ok(strstr(Output, "38;2;221;123;67") != NULL, "Missing RGB foreground\n");
        ok(strstr(Output, "48;2;42;43;44") != NULL, "Missing RGB background\n");
        int background = BackgroundAt("PALETTE_BLUE");
        ok(background == 4, "PALETTE_BLUE background %d, expected SGR 44\n", background);
        background = BackgroundAt("PALETTE_BLACK");
        ok(background == 0, "PALETTE_BLACK background %d, expected SGR 40\n", background);
        background = BackgroundAt("PALETTE_RESET");
        ok(background == BG_DEFAULT, "PALETTE_RESET background %d, expected the default\n", background);
    }
}
