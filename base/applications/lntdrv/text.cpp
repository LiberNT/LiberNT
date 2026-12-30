/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Localized text and error messages
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "text.hpp"
#include "resource.h"

#include <wininet.h>
#include <setupapi.h>

#include <algorithm>
#include <vector>
#include <dpfilter.h>

extern "C" ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...);

namespace lntdrv
{

std::wstring LoadText(UINT id)
{
    const WCHAR *text = NULL;
    int length = LoadStringW(GetModuleHandleW(NULL), id, (LPWSTR)&text, 0);

    return length > 0 && text ? std::wstring(text, length) : std::wstring();
}

namespace
{

std::wstring FormatArgs(UINT id, const std::wstring *args, size_t count)
{
    std::wstring pattern = LoadText(id), out;
    std::vector<DWORD_PTR> values;
    WCHAR *buffer = NULL;

    for (size_t i = 0; i < count; i++)
        values.push_back((DWORD_PTR)args[i].c_str());
    values.push_back(0);
    if (FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY | FORMAT_MESSAGE_ALLOCATE_BUFFER,
                       pattern.c_str(), 0, 0, (LPWSTR)&buffer, 0, (va_list *)values.data()) && buffer)
    {
        out = buffer;
        LocalFree(buffer);
    }
    return out.empty() ? pattern : out;
}

}

std::wstring FormatText(UINT id, const std::wstring &first)
{
    return FormatArgs(id, &first, 1);
}

std::wstring FormatText(UINT id, const std::wstring &first, const std::wstring &second)
{
    const std::wstring args[] = { first, second };

    return FormatArgs(id, args, _countof(args));
}

std::wstring FormatText(UINT id, const std::wstring &first, const std::wstring &second, const std::wstring &third)
{
    const std::wstring args[] = { first, second, third };

    return FormatArgs(id, args, _countof(args));
}

std::wstring FormatText(UINT id, const std::wstring &first, const std::wstring &second, const std::wstring &third,
                        const std::wstring &fourth)
{
    const std::wstring args[] = { first, second, third, fourth };

    return FormatArgs(id, args, _countof(args));
}

std::wstring NumberText(ULONGLONG value)
{
    WCHAR text[32];

    _snwprintf(text, _countof(text) - 1, L"%I64u", value);
    text[_countof(text) - 1] = L'\0';
    return text;
}

std::wstring ClockText(DWORD seconds)
{
    FILETIME now, local;
    ULARGE_INTEGER time;
    SYSTEMTIME system;
    WCHAR text[64] = L"";

    GetSystemTimeAsFileTime(&now);
    time.LowPart = now.dwLowDateTime;
    time.HighPart = now.dwHighDateTime;
    time.QuadPart += (ULONGLONG)seconds * 10000000;
    now.dwLowDateTime = time.LowPart;
    now.dwHighDateTime = time.HighPart;
    if (FileTimeToLocalFileTime(&now, &local) && FileTimeToSystemTime(&local, &system))
        GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &system, NULL, text, _countof(text));
    return text;
}

bool IsOfflineError(DWORD error)
{
    return error == ERROR_INTERNET_NAME_NOT_RESOLVED || error == ERROR_INTERNET_CANNOT_CONNECT ||
           error == ERROR_INTERNET_DISCONNECTED;
}

bool StopsCatalogScan(DWORD error)
{
    return IsOfflineError(error) || error == ERROR_LNTDRV_CATALOG_THROTTLED;
}

bool InstallAllStopped(DWORD scanError, size_t failed, int &exitCode)
{
    bool stopped = StopsCatalogScan(scanError);

    exitCode = stopped ? (int)scanError : (int)failed;
    return stopped;
}

std::wstring SpeedNumber(ULONGLONG bytesPerSecond, bool &megabytes)
{
    ULONGLONG tenths;

    megabytes = bytesPerSecond >= 1024 * 1024;
    if (!bytesPerSecond)
        return std::wstring();
    if (!megabytes)
        return NumberText(std::max<ULONGLONG>(bytesPerSecond / 1024, 1));
    tenths = bytesPerSecond * 10 / (1024 * 1024);
    return NumberText(tenths / 10) + L"." + NumberText(tenths % 10);
}

std::wstring SpeedText(ULONGLONG bytesPerSecond)
{
    bool megabytes = false;
    std::wstring number = SpeedNumber(bytesPerSecond, megabytes);

    if (number.empty())
        return number;
    return FormatText(megabytes ? IDS_SPEED_MB : IDS_SPEED_KB, number);
}

std::wstring ErrorText(DWORD error)
{
    WCHAR *text = NULL;
    std::wstring out;
    HMODULE module = NULL;
    WCHAR code[16];

    switch (error)
    {
        case ERROR_CRC:
            return LoadText(IDS_ERROR_CHECKSUM);
        case ERROR_BAD_NET_RESP:
            return LoadText(IDS_ERROR_SERVER);
        case ERROR_CANCELLED:
            return LoadText(IDS_ERROR_CANCELLED);
        case ERROR_NO_MORE_ITEMS:
            return LoadText(IDS_ERROR_NOT_BETTER);
        case ERROR_NO_COMPAT_DRIVERS:
            return LoadText(IDS_ERROR_NO_COMPAT);
        case ERROR_LNTDRV_CATALOG_FORMAT:
            return LoadText(IDS_ERROR_FORMAT);
        case ERROR_LNTDRV_CATALOG_THROTTLED:
            return LoadText(IDS_ERROR_THROTTLED);
        case ERROR_LNTDRV_PROGRAM_PACKAGE:
            return LoadText(IDS_ERROR_PROGRAM);
        case ERROR_LNTDRV_ALREADY_INSTALLED:
            return LoadText(IDS_ERROR_ALREADY);
        case ERROR_LNTDRV_NOT_NEWER:
            return LoadText(IDS_ERROR_NOT_NEWER);
        case ERROR_LNTDRV_NOT_COVERED:
            return LoadText(IDS_ERROR_NOT_COVERED);
        case ERROR_LNTDRV_NOT_IN_USE:
            return LoadText(IDS_ERROR_NOT_IN_USE);
        case ERROR_LNTDRV_NO_SIGNATURE:
            return LoadText(IDS_ERROR_NO_SIGNATURE);
        case ERROR_LNTDRV_OTHER_ARCH:
            return LoadText(IDS_ERROR_OTHER_ARCH);
        case ERROR_LNTDRV_OTHER_WINDOWS:
            return LoadText(IDS_NOTE_OTHER_WINDOWS);
        case ERROR_LNTDRV_PROTECTED_FILE:
            return LoadText(IDS_ERROR_PROTECTED);
        case ERROR_LNTDRV_DRIVERLESS_FUNCTION:
            return LoadText(IDS_ERROR_DRIVERLESS_FUNCTION);
    }
    if (IsOfflineError(error))
        return LoadText(IDS_ERROR_OFFLINE);
    if (error >= INTERNET_ERROR_BASE && error <= INTERNET_ERROR_LAST)
        module = GetModuleHandleW(L"wininet.dll");
    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS |
                       (module ? FORMAT_MESSAGE_FROM_HMODULE : FORMAT_MESSAGE_FROM_SYSTEM),
                       module, error, 0, (LPWSTR)&text, 0, NULL) && text)
    {
        out = text;
        LocalFree(text);
        while (!out.empty() && (out[out.size() - 1] == L'\n' || out[out.size() - 1] == L'\r' ||
                                out[out.size() - 1] == L' '))
            out.pop_back();
    }
    _snwprintf(code, _countof(code) - 1, L"0x%08lX", error);
    code[_countof(code) - 1] = L'\0';
    if ((error & 0xFFFF0000) == 0x800B0000 || (error & 0xFFFFF000) == 0x80096000)
        return FormatText(IDS_ERROR_SIGNATURE, out.empty() ? std::wstring(code) : out);
    if (out.empty())
        out = FormatText(IDS_ERROR_CODE, code);
    return out;
}

std::wstring CodeText(DWORD error)
{
    WCHAR code[16];
    LPWSTR text = NULL;
    std::wstring out;

    _snwprintf(code, _countof(code) - 1, L"0x%08lX", error);
    code[_countof(code) - 1] = L'\0';
    out = code;
    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                       error, 0, (LPWSTR)&text, 0, NULL) && text)
    {
        std::wstring message = text;

        LocalFree(text);
        while (!message.empty() && (message[message.size() - 1] == L'\n' || message[message.size() - 1] == L'\r' ||
                                     message[message.size() - 1] == L' '))
            message.pop_back();
        out += L" (" + message + L")";
    }
    return out;
}

std::wstring HexText(DWORD value)
{
    WCHAR text[16];

    _snwprintf(text, _countof(text) - 1, L"%lX", value);
    text[_countof(text) - 1] = L'\0';
    return text;
}

void Trace(const std::wstring &line)
{
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "[LNTDRV] %ws\n", line.c_str());
}

}
