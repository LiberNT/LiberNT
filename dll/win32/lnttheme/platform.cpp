/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files and text encodings of the theme engine on Windows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

namespace LntTheme
{

std::string
WideToUtf8(const std::wstring &Text)
{
    std::string Result;
    int Length;

    if (Text.empty())
        return Result;
    Length = WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), (int)Text.size(), NULL, 0, NULL, NULL);
    if (Length <= 0)
        return Result;
    Result.resize(Length);
    WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), (int)Text.size(), &Result[0], Length, NULL, NULL);
    return Result;
}

std::wstring
Utf8ToWide(const std::string &Text)
{
    std::wstring Result;
    int Length;

    if (Text.empty())
        return Result;
    Length = MultiByteToWideChar(CP_UTF8, 0, Text.c_str(), (int)Text.size(), NULL, 0);
    if (Length <= 0)
        return Result;
    Result.resize(Length);
    MultiByteToWideChar(CP_UTF8, 0, Text.c_str(), (int)Text.size(), &Result[0], Length);
    return Result;
}

bool
FileExists(const std::wstring &Path)
{
    DWORD Attributes = GetFileAttributesW(Path.c_str());

    return Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool
ReadWholeFile(const std::wstring &Path, std::string &Data)
{
    HANDLE File;
    LARGE_INTEGER Size;
    DWORD Read = 0;
    BOOL Ok;

    File = CreateFileW(Path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return false;
    if (!GetFileSizeEx(File, &Size) || Size.QuadPart > (LONGLONG)MaxFileSize)
    {
        CloseHandle(File);
        return false;
    }
    Data.resize((size_t)Size.QuadPart);
    Ok = Data.empty() || ReadFile(File, &Data[0], (DWORD)Data.size(), &Read, NULL);
    CloseHandle(File);
    return Ok && Read == Data.size();
}

}
