/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver package signature and file hash verification
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

namespace lntdrv
{

DWORD HashFile(const std::wstring &path, LPCWSTR algorithm, std::vector<BYTE> &digest);
/* Checks the package's catalogs, then that its files are in them: every file an INF names, or with `only`, the INFs
 * and the files at the paths listed there (the sources one driver's install section copies) */
DWORD VerifyPackage(const std::wstring &directory, std::wstring &file, const std::vector<std::wstring> *only = nullptr);

}
