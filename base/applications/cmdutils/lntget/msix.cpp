/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packaged applications of the current user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define NOMINMAX
#include <windows.h>
#include <winstring.h>

#include "msix.hpp"
#include "packagemanager.h"
#include "util.hpp"

#include <cassert>

namespace lntget
{

namespace
{

std::wstring RuntimeText(HSTRING value)
{
    UINT32 length = 0;
    const wchar_t *text = WindowsGetStringRawBuffer(value, &length);
    return std::wstring(text, length);
}

Status FailDeployment(HRESULT result, const std::string &action, const std::wstring &text = std::wstring())
{
    const DWORD code = static_cast<DWORD>(result);
    return Status::Fail(code, action + ": " + (text.empty() ? WindowsErrorMessage(code) : Trim(Utf8FromWide(text))));
}

} // namespace

Status EnumerateMsixEntries(std::vector<ArpEntry> &entries)
{
    DEPLOYED_PACKAGE *packages = nullptr;
    UINT32 count = 0;
    const HRESULT result = ListDeployedPackages(&packages, &count);
    if (FAILED(result))
        return FailDeployment(result, "packaged applications are not shown");
    for (UINT32 index = 0; index < count; ++index)
    {
        const DEPLOYED_PACKAGE &package = packages[index];
        ArpEntry entry;
        entry.name = RuntimeText(package.DisplayName);
        if (entry.name.empty())
            entry.name = RuntimeText(package.Name);
        entry.publisher = RuntimeText(package.Publisher);
        entry.version = DecimalWideString(package.Version[0]) + L"." + DecimalWideString(package.Version[1]) + L"." +
                        DecimalWideString(package.Version[2]) + L"." + DecimalWideString(package.Version[3]);
        entry.packageFamilyName = RuntimeText(package.FamilyName);
        entry.packageFullName = RuntimeText(package.FullName);
        entries.push_back(entry);
    }
    FreeDeployedPackages(packages, count);
    return Status::Ok();
}

Status RemoveMsixPackage(const std::wstring &fullName)
{
    assert(!fullName.empty());
    HSTRING errorText = nullptr;
    const HRESULT result = RemoveDeployedPackage(fullName.c_str(), &errorText);
    const std::wstring text = RuntimeText(errorText);
    WindowsDeleteString(errorText);
    return FAILED(result) ? FailDeployment(result, "cannot remove " + Utf8FromWide(fullName), text) : Status::Ok();
}

} // namespace lntget
