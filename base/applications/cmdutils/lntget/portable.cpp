/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Portable package installation in the WinGet layout
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

#include <zlib.h>

#include "portable.hpp"
#include "installer.hpp"
#include "manifest.hpp"
#include "util.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace lntget
{

namespace
{

constexpr char WinGetSourceIdentifier[] = "Microsoft.Winget.Source_8wekyb3d8bbwe";

void TracePortable(const std::string &message)
{
    const std::string line = "[LNTGET:PORTABLE] " + message + "\n";
    OutputDebugStringA(line.c_str());
}

std::wstring KnownFolder(int folder)
{
    wchar_t path[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, folder, nullptr, SHGFP_TYPE_CURRENT, path)))
        return std::wstring();
    return path;
}

std::wstring PortableRoot(bool machineScope)
{
    if (machineScope)
        return JoinPath(JoinPath(KnownFolder(CSIDL_PROGRAM_FILES), L"WinGet"), L"Packages");
    return JoinPath(JoinPath(JoinPath(KnownFolder(CSIDL_LOCAL_APPDATA), L"Microsoft"), L"WinGet"), L"Packages");
}

std::wstring LinksDirectory(bool machineScope)
{
    if (machineScope)
        return JoinPath(JoinPath(KnownFolder(CSIDL_PROGRAM_FILES), L"WinGet"), L"Links");
    return JoinPath(JoinPath(JoinPath(KnownFolder(CSIDL_LOCAL_APPDATA), L"Microsoft"), L"WinGet"), L"Links");
}

std::wstring WithExecutableExtension(std::wstring name)
{
    const std::size_t dot = name.rfind(L'.');
    if (dot == std::wstring::npos || _wcsicmp(name.c_str() + dot, L".exe") != 0)
        name += L".exe";
    return name;
}

std::wstring FileNamePart(const std::wstring &path)
{
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool ContainsPath(const std::vector<std::wstring> &paths, const std::wstring &path)
{
    return std::find_if(paths.begin(), paths.end(),
                        [&path](const std::wstring &entry) { return _wcsicmp(entry.c_str(), path.c_str()) == 0; }) != paths.end();
}

bool SafeAlias(const std::wstring &alias)
{
    return !alias.empty() && alias.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos && alias != L"." && alias != L"..";
}

Status EnsureDirectoryPath(const std::wstring &path)
{
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return Status::Ok();
    const int result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
        return Status::Fail(static_cast<DWORD>(result), "cannot create " + Utf8FromWide(path) + ": " +
                            WindowsErrorMessage(static_cast<DWORD>(result)));
    return Status::Ok();
}

std::wstring RelativeNestedPath(const std::string &relativePath)
{
    std::wstring path = WideFromUtf8(relativePath);
    for (wchar_t &character : path)
    {
        if (character == L'/')
            character = L'\\';
    }
    while (path.size() >= 2 && path[0] == L'.' && path[1] == L'\\')
        path.erase(0, 2);
    if (path.empty() || path[0] == L'\\' || path.find(L':') != std::wstring::npos || path.find(L"..") != std::wstring::npos)
        return std::wstring();
    return path;
}

struct PortableLink
{
    std::wstring target;
    std::wstring alias;
};

Status SetString(HKEY key, const wchar_t *name, const std::wstring &value)
{
    const LONG result = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    return result == ERROR_SUCCESS ? Status::Ok() :
           Status::Fail(static_cast<DWORD>(result), "cannot write the portable registration: " + WindowsErrorMessage(static_cast<DWORD>(result)));
}

Status SetDword(HKEY key, const wchar_t *name, DWORD value)
{
    const LONG result = RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
    return result == ERROR_SUCCESS ? Status::Ok() :
           Status::Fail(static_cast<DWORD>(result), "cannot write the portable registration: " + WindowsErrorMessage(static_cast<DWORD>(result)));
}

Status SetMultiString(HKEY key, const wchar_t *name, const std::vector<std::wstring> &values)
{
    std::wstring data;
    for (const std::wstring &value : values)
    {
        data += value;
        data.push_back(L'\0');
    }
    data.push_back(L'\0');
    const LONG result = RegSetValueExW(key, name, 0, REG_MULTI_SZ, reinterpret_cast<const BYTE *>(data.data()),
                                       static_cast<DWORD>(data.size() * sizeof(wchar_t)));
    return result == ERROR_SUCCESS ? Status::Ok() :
           Status::Fail(static_cast<DWORD>(result), "cannot write the portable registration: " + WindowsErrorMessage(static_cast<DWORD>(result)));
}

std::wstring InstallDate()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t text[16]{};
    swprintf(text, ARRAYSIZE(text), L"%04u%02u%02u", now.wYear, now.wMonth, now.wDay);
    return text;
}

Status CopyIntoPackage(const std::wstring &source, const std::wstring &target)
{
    if (!CopyFileW(source.c_str(), target.c_str(), FALSE))
    {
        const DWORD error = GetLastError();
        return Status::Fail(error, "cannot copy " + Utf8FromWide(FileNamePart(target)) + " into the package: " + WindowsErrorMessage(error));
    }
    return Status::Ok();
}

Status LinkAlias(const std::wstring &target, const std::wstring &alias)
{
    const std::wstring link = JoinPath(ParentPath(target), alias);
    if (_wcsicmp(link.c_str(), target.c_str()) == 0)
        return Status::Ok();
    DeleteFileW(link.c_str());
    if (CreateHardLinkW(link.c_str(), target.c_str(), nullptr))
        return Status::Ok();
    TracePortable("hard link " + Utf8FromWide(link) + " failed with " + DecimalString(GetLastError()) + "; copying instead");
    return CopyIntoPackage(target, link);
}

bool PathExists(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

Status RemovePackageEntry(const std::wstring &path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return Status::Ok();
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        DeleteDirectoryTree(path);
    else
    {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (attributes & FILE_ATTRIBUTE_DIRECTORY)
            RemoveDirectoryW(path.c_str());
        else
            DeleteFileW(path.c_str());
    }
    if (PathExists(path))
        return Status::Fail(ERROR_SHARING_VIOLATION, "cannot remove " + Utf8FromWide(path) + "; close the application and retry");
    return Status::Ok();
}

bool InsidePackage(const std::wstring &path, const std::wstring &directory)
{
    return !directory.empty() && path.size() > directory.size() + 1 &&
           _wcsnicmp(path.c_str(), directory.c_str(), directory.size()) == 0 && path[directory.size()] == L'\\' &&
           (path + L"\\").find(L"\\..\\", directory.size()) == std::wstring::npos && path.find(L'/') == std::wstring::npos;
}

Status RemovePackageEntries(const std::vector<std::wstring> &entries, const std::wstring &directory)
{
    for (const std::wstring &entry : entries)
    {
        if (!InsidePackage(entry, directory))
        {
            TracePortable("ignoring the recorded file " + Utf8FromWide(entry) + " outside " + Utf8FromWide(directory));
            continue;
        }
        const Status status = RemovePackageEntry(entry);
        if (!status) return status;
    }
    return Status::Ok();
}

bool PreviousInstallation(bool machineScope, const std::string &productCode, ArpEntry &previous)
{
    const std::wstring keyName = WideFromUtf8(productCode);
    for (const ArpEntry &entry : EnumerateArpEntries())
    {
        if (entry.portable && entry.machine == machineScope && _wcsicmp(entry.keyName.c_str(), keyName.c_str()) == 0)
        {
            previous = entry;
            return true;
        }
    }
    return false;
}

std::vector<std::wstring> TopLevelEntries(const std::wstring &directory)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(JoinPath(directory, L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do
    {
        if (wcscmp(data.cFileName, L".") && wcscmp(data.cFileName, L".."))
            names.push_back(data.cFileName);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

void AddTrackedEntry(std::vector<std::wstring> &entries, const std::wstring &path)
{
    if (std::find_if(entries.begin(), entries.end(),
                     [&path](const std::wstring &entry) { return _wcsicmp(entry.c_str(), path.c_str()) == 0; }) == entries.end())
        entries.push_back(path);
}

} // namespace

std::string PortableProductCode(const std::string &packageId)
{
    std::string code = packageId + "_" + WinGetSourceIdentifier;
    for (char &character : code)
    {
        if (static_cast<unsigned char>(character) < 0x20 || std::strchr("\\/:*?\"<>|", character))
            character = '_';
    }
    return code;
}

Status InstallPortable(const PackageRecord &package, const InstallerEntry &installer, const std::wstring &downloadPath,
                       bool machineScope)
{
    const std::string productCode = PortableProductCode(package.id);
    const std::wstring installDirectory = JoinPath(PortableRoot(machineScope), WideFromUtf8(productCode));
    const std::wstring linksDirectory = LinksDirectory(machineScope);
    const bool directoryExisted = GetFileAttributesW(installDirectory.c_str()) != INVALID_FILE_ATTRIBUTES;
    Status status = EnsureDirectoryPath(installDirectory);
    if (!status) return status;
    status = EnsureDirectoryPath(linksDirectory);
    if (!status) return status;

    ArpEntry previous;
    const bool previousInstalled = PreviousInstallation(machineScope, productCode, previous);
    const bool previousTracked = previousInstalled && previous.filesTracked;
    const bool directoryCreated = !directoryExisted || (previousInstalled && previous.installDirectoryCreated);
    std::vector<std::wstring> trackedFiles;
    std::vector<PortableLink> links;
    if (AsciiEquals(installer.type, "zip"))
    {
        const std::wstring staging = installDirectory + L".lntget-new";
        std::printf("Extracting archive...\n");
        status = ExtractArchiveInto(downloadPath, staging);
        if (!status)
        {
            DeleteDirectoryTree(staging);
            return status;
        }
        const std::vector<std::wstring> names = TopLevelEntries(staging);
        for (const std::wstring &name : names)
            trackedFiles.push_back(JoinPath(installDirectory, name));
        status = RemovePackageEntries(previousTracked ? previous.files : trackedFiles, installDirectory);
        if (status && previousTracked)
            status = RemovePackageEntries(trackedFiles, installDirectory);
        for (std::size_t index = 0; status && index < names.size(); ++index)
        {
            if (!MoveFileExW(JoinPath(staging, names[index]).c_str(), trackedFiles[index].c_str(), MOVEFILE_WRITE_THROUGH))
            {
                const DWORD error = GetLastError();
                status = Status::Fail(error, "cannot move " + Utf8FromWide(names[index]) + " into the package: " + WindowsErrorMessage(error));
            }
        }
        DeleteDirectoryTree(staging);
        if (!status) return status;
        for (const NestedInstallerFile &file : installer.nestedFiles)
        {
            const std::wstring relative = RelativeNestedPath(file.relativePath);
            if (relative.empty())
                return Status::Fail(ERROR_BAD_FORMAT, "the manifest names an invalid portable file: " + file.relativePath);
            PortableLink link;
            link.target = JoinPath(installDirectory, relative);
            link.alias = WithExecutableExtension(file.portableCommandAlias.empty() ? FileNamePart(relative) :
                                                 WideFromUtf8(file.portableCommandAlias));
            if (GetFileAttributesW(link.target.c_str()) == INVALID_FILE_ATTRIBUTES)
                return Status::Fail(ERROR_FILE_NOT_FOUND, "the archive does not contain " + file.relativePath);
            links.push_back(link);
        }
    }
    else
    {
        PortableLink link;
        const std::wstring fileName = WithExecutableExtension(FileNamePart(downloadPath));
        link.target = JoinPath(installDirectory, fileName);
        link.alias = WithExecutableExtension(installer.commands.empty() ? fileName : WideFromUtf8(installer.commands[0]));
        if (previousTracked)
        {
            status = RemovePackageEntries(previous.files, installDirectory);
            if (!status) return status;
        }
        status = CopyIntoPackage(downloadPath, link.target);
        if (!status) return status;
        trackedFiles.push_back(link.target);
        links.push_back(link);
    }

    const bool binariesDependOnPath = AsciiEquals(installer.type, "zip") && installer.archiveBinariesDependOnPath;
    std::vector<std::wstring> pathEntries;
    std::vector<std::wstring> symlinks;
    std::wstring firstTarget;
    for (const PortableLink &link : links)
    {
        if (!SafeAlias(link.alias))
            return Status::Fail(ERROR_BAD_FORMAT, "the manifest names an invalid command alias: " + Utf8FromWide(link.alias));
        status = LinkAlias(link.target, link.alias);
        if (!status) return status;
        const std::wstring aliasPath = JoinPath(ParentPath(link.target), link.alias);
        if (_wcsicmp(aliasPath.c_str(), link.target.c_str()) != 0)
            AddTrackedEntry(trackedFiles, aliasPath);
        if (firstTarget.empty()) firstTarget = link.target;
        if (!binariesDependOnPath)
        {
            const std::wstring symlink = JoinPath(linksDirectory, link.alias);
            DeleteFileW(symlink.c_str());
            if (CreateSymbolicLinkW(symlink.c_str(), link.target.c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE))
            {
                symlinks.push_back(symlink);
                continue;
            }
            TracePortable("symbolic link " + Utf8FromWide(symlink) + " failed with " + DecimalString(GetLastError()) +
                          "; adding the package directory to PATH");
        }
        const std::wstring directory = ParentPath(link.target);
        if (ContainsPath(pathEntries, directory))
            continue;
        status = AppendPathVariable(machineScope, directory);
        if (!status) return status;
        pathEntries.push_back(directory);
    }
    if (!symlinks.empty())
    {
        status = AppendPathVariable(machineScope, linksDirectory);
        if (!status) return status;
    }
    for (const std::wstring &symlink : previous.symlinks)
    {
        if (!ContainsPath(symlinks, symlink) && !DeleteFileW(symlink.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND &&
            GetLastError() != ERROR_PATH_NOT_FOUND)
        {
            const DWORD error = GetLastError();
            return Status::Fail(error, "cannot remove " + Utf8FromWide(symlink) + ": " + WindowsErrorMessage(error));
        }
    }
    for (const std::wstring &directory : previous.pathEntries)
    {
        if (ContainsPath(pathEntries, directory))
            continue;
        status = RemovePathVariable(machineScope, directory);
        if (!status) return status;
    }

    HKEY key = nullptr;
    const std::wstring subKey = std::wstring(ArpUninstallKey) + L"\\" + WideFromUtf8(productCode);
    const LONG result = RegCreateKeyExW(machineScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0,
                                        KEY_SET_VALUE | (machineScope ? KEY_WOW64_64KEY : 0), nullptr, &key, nullptr);
    if (result != ERROR_SUCCESS)
        return Status::Fail(static_cast<DWORD>(result), "cannot register the portable package: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    const std::wstring uninstall = L"\"" + JoinPath(KnownFolder(CSIDL_SYSTEM), L"lntget.exe") +
                                   L"\" uninstall --product-code " + WideFromUtf8(productCode);
    status = SetString(key, L"DisplayName", WideFromUtf8(package.name));
    if (status) status = SetString(key, L"DisplayVersion", WideFromUtf8(package.version));
    if (status) status = SetString(key, L"InstallDate", InstallDate());
    if (status) status = SetString(key, L"UninstallString", uninstall);
    if (status) status = SetString(key, L"WinGetInstallerType", L"portable");
    if (status) status = SetString(key, L"WinGetPackageIdentifier", WideFromUtf8(package.id));
    if (status) status = SetString(key, L"WinGetSourceIdentifier", WideFromUtf8(WinGetSourceIdentifier));
    if (status) status = SetString(key, L"InstallLocation", installDirectory);
    if (status) status = SetString(key, L"TargetFullPath", firstTarget);
    if (status)
    {
        if (!symlinks.empty())
        {
            status = SetString(key, L"SymlinkFullPath", symlinks[0]);
        }
        else
        {
            const LONG deleted = RegDeleteValueW(key, L"SymlinkFullPath");
            if (deleted != ERROR_SUCCESS && deleted != ERROR_FILE_NOT_FOUND)
                status = Status::Fail(static_cast<DWORD>(deleted),
                                      "cannot update the portable registration: " + WindowsErrorMessage(static_cast<DWORD>(deleted)));
        }
    }
    if (status) status = SetMultiString(key, L"LntGetSymlinks", symlinks);
    if (status) status = SetMultiString(key, L"LntGetPathEntries", pathEntries);
    if (status) status = SetMultiString(key, L"LntGetFiles", trackedFiles);
    if (status) status = SetDword(key, L"InstallDirectoryCreated", directoryCreated ? 1 : 0);
    if (status) status = SetDword(key, L"InstallDirectoryAddedToPath", pathEntries.empty() ? 0 : 1);
    RegCloseKey(key);
    if (!status) return status;
    for (const std::wstring &symlink : symlinks)
        std::printf("Command alias:  %s\n", Utf8FromWide(FileNamePart(symlink)).c_str());
    if (!symlinks.empty() || !pathEntries.empty())
        std::printf("PATH was updated; restart the shell to use the new command.\n");
    TracePortable("installed " + package.id + " into " + Utf8FromWide(installDirectory));
    return Status::Ok();
}

Status UninstallPortable(const ArpEntry &entry)
{
    assert(entry.portable);
    for (const std::wstring &symlink : entry.symlinks)
    {
        if (!DeleteFileW(symlink.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND)
        {
            const DWORD error = GetLastError();
            return Status::Fail(error, "cannot remove " + Utf8FromWide(symlink) + ": " + WindowsErrorMessage(error));
        }
    }
    for (const std::wstring &directory : entry.pathEntries)
    {
        const Status status = RemovePathVariable(entry.machine, directory);
        if (!status) return status;
    }
    if (entry.installDirectoryAddedToPath && entry.pathEntries.empty() && !entry.location.empty())
    {
        const Status status = RemovePathVariable(entry.machine, entry.location);
        if (!status) return status;
    }
    if (entry.filesTracked)
    {
        const Status status = RemovePackageEntries(entry.files, entry.location);
        if (!status) return status;
        if (entry.installDirectoryCreated && !entry.location.empty() && PathExists(entry.location) &&
            !RemoveDirectoryW(entry.location.c_str()))
            std::printf("Files remain in install directory: %s\n", Utf8FromWide(entry.location).c_str());
    }
    else if (entry.installDirectoryCreated && !entry.location.empty())
    {
        DeleteDirectoryTree(entry.location);
        if (PathExists(entry.location))
            return Status::Fail(ERROR_SHARING_VIOLATION, "cannot remove " + Utf8FromWide(entry.location) + "; close the application and retry");
    }
    const std::wstring subKey = std::wstring(ArpUninstallKey) + L"\\" + entry.keyName;
    const LONG result = RegDeleteKeyExW(entry.machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, subKey.c_str(),
                                        entry.machine ? (entry.wow64View ? KEY_WOW64_32KEY : KEY_WOW64_64KEY) : 0, 0);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
        return Status::Fail(static_cast<DWORD>(result), "cannot remove the portable registration: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    TracePortable("uninstalled " + entry.Identity());
    return Status::Ok();
}

static void AppendLittleEndian(std::vector<uint8_t> &bytes, uint32_t value, unsigned size)
{
    for (unsigned index = 0; index < size; ++index)
        bytes.push_back(static_cast<uint8_t>(value >> (index * 8)));
}

static std::vector<uint8_t> BuildSingleFileZip(const std::string &name, const std::string &content)
{
    const uint32_t crc = static_cast<uint32_t>(
        crc32(0, reinterpret_cast<const Bytef *>(content.data()), static_cast<uInt>(content.size())));
    std::vector<uint8_t> zip;
    AppendLittleEndian(zip, 0x04034b50, 4);
    AppendLittleEndian(zip, 20, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0x21, 2);
    AppendLittleEndian(zip, crc, 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(content.size()), 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(content.size()), 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(name.size()), 2);
    AppendLittleEndian(zip, 0, 2);
    zip.insert(zip.end(), name.begin(), name.end());
    zip.insert(zip.end(), content.begin(), content.end());
    const uint32_t centralOffset = static_cast<uint32_t>(zip.size());
    AppendLittleEndian(zip, 0x02014b50, 4);
    AppendLittleEndian(zip, 20, 2);
    AppendLittleEndian(zip, 20, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0x21, 2);
    AppendLittleEndian(zip, crc, 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(content.size()), 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(content.size()), 4);
    AppendLittleEndian(zip, static_cast<uint32_t>(name.size()), 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 4);
    AppendLittleEndian(zip, 0, 4);
    zip.insert(zip.end(), name.begin(), name.end());
    const uint32_t centralSize = static_cast<uint32_t>(zip.size()) - centralOffset;
    AppendLittleEndian(zip, 0x06054b50, 4);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 0, 2);
    AppendLittleEndian(zip, 1, 2);
    AppendLittleEndian(zip, 1, 2);
    AppendLittleEndian(zip, centralSize, 4);
    AppendLittleEndian(zip, centralOffset, 4);
    AppendLittleEndian(zip, 0, 2);
    return zip;
}

static bool HasArpValue(const std::string &productCode, const wchar_t *name)
{
    HKEY key = nullptr;
    const std::wstring subKey = std::wstring(ArpUninstallKey) + L"\\" + WideFromUtf8(productCode);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    const LONG result = RegQueryValueExW(key, name, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

struct UserPathSnapshot
{
    bool existed = false;
    DWORD type = REG_NONE;
    std::vector<BYTE> data;
};

static Status ReadUserPathSnapshot(UserPathSnapshot &snapshot)
{
    snapshot = UserPathSnapshot{};
    HKEY key = nullptr;
    LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_QUERY_VALUE, &key);
    if (result == ERROR_FILE_NOT_FOUND)
        return Status::Ok();
    if (result != ERROR_SUCCESS)
        return Status::Fail(static_cast<DWORD>(result), "cannot read the user PATH: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    DWORD type = REG_NONE;
    DWORD bytes = 0;
    result = RegQueryValueExW(key, L"Path", nullptr, &type, nullptr, &bytes);
    if (result == ERROR_FILE_NOT_FOUND)
    {
        RegCloseKey(key);
        return Status::Ok();
    }
    if (result != ERROR_SUCCESS)
    {
        RegCloseKey(key);
        return Status::Fail(static_cast<DWORD>(result), "cannot query the user PATH: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    }
    std::vector<BYTE> data(bytes);
    if (bytes > 0)
    {
        result = RegQueryValueExW(key, L"Path", nullptr, &type, data.data(), &bytes);
        if (result != ERROR_SUCCESS)
        {
            RegCloseKey(key);
            return Status::Fail(static_cast<DWORD>(result), "cannot read the user PATH data: " + WindowsErrorMessage(static_cast<DWORD>(result)));
        }
        data.resize(bytes);
    }
    RegCloseKey(key);
    snapshot.existed = true;
    snapshot.type = type;
    snapshot.data = std::move(data);
    return Status::Ok();
}

static Status RestoreUserPathSnapshot(const UserPathSnapshot &snapshot)
{
    HKEY key = nullptr;
    LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &key);
    if (result == ERROR_FILE_NOT_FOUND && !snapshot.existed)
        return Status::Ok();
    if (result == ERROR_FILE_NOT_FOUND)
        result = RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (result != ERROR_SUCCESS)
        return Status::Fail(static_cast<DWORD>(result), "cannot open the user PATH for restoration: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    if (!snapshot.existed)
    {
        result = RegDeleteValueW(key, L"Path");
        if (result == ERROR_FILE_NOT_FOUND)
            result = ERROR_SUCCESS;
    }
    else
    {
        const BYTE empty = 0;
        result = RegSetValueExW(key, L"Path", 0, snapshot.type,
                                snapshot.data.empty() ? &empty : snapshot.data.data(),
                                static_cast<DWORD>(snapshot.data.size()));
    }
    RegCloseKey(key);
    if (result != ERROR_SUCCESS)
        return Status::Fail(static_cast<DWORD>(result), "cannot restore the user PATH: " + WindowsErrorMessage(static_cast<DWORD>(result)));
    DWORD_PTR ignored = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 5000, &ignored);
    return Status::Ok();
}

static bool UserPathMatchesSnapshot(const UserPathSnapshot &expected)
{
    UserPathSnapshot actual;
    if (!ReadUserPathSnapshot(actual))
        return false;
    return actual.existed == expected.existed &&
           (!expected.existed || (actual.type == expected.type && actual.data == expected.data));
}

static bool SamePathDirectory(std::wstring left, std::wstring right)
{
    while (left.size() > 3 && (left[left.size() - 1] == L'\\' || left[left.size() - 1] == L'/'))
        left.pop_back();
    while (right.size() > 3 && (right[right.size() - 1] == L'\\' || right[right.size() - 1] == L'/'))
        right.pop_back();
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

static bool UserPathContainsDirectory(const std::wstring &directory)
{
    UserPathSnapshot snapshot;
    if (!ReadUserPathSnapshot(snapshot) || !snapshot.existed ||
        (snapshot.type != REG_SZ && snapshot.type != REG_EXPAND_SZ) || snapshot.data.size() < sizeof(wchar_t))
        return false;
    std::wstring value(snapshot.data.size() / sizeof(wchar_t), L'\0');
    std::memcpy(&value[0], snapshot.data.data(), value.size() * sizeof(wchar_t));
    const std::size_t nul = value.find(L'\0');
    if (nul != std::wstring::npos)
        value.resize(nul);
    std::size_t start = 0;
    for (;;)
    {
        const std::size_t end = value.find(L';', start);
        const std::wstring entry = value.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (!entry.empty())
        {
            if (SamePathDirectory(entry, directory))
                return true;
            if (snapshot.type == REG_EXPAND_SZ)
            {
                const DWORD needed = ExpandEnvironmentStringsW(entry.c_str(), nullptr, 0);
                if (needed > 1)
                {
                    std::wstring expanded(needed, L'\0');
                    const DWORD written = ExpandEnvironmentStringsW(entry.c_str(), &expanded[0], needed);
                    if (written > 0 && written <= needed)
                    {
                        expanded.resize(written - 1);
                        if (SamePathDirectory(expanded, directory))
                            return true;
                    }
                }
            }
        }
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }
    return false;
}

static Status RunPortablePathTransitionSelfTest()
{
    UserPathSnapshot originalPath;
    Status status = ReadUserPathSnapshot(originalPath);
    if (!status)
        return status;

    const std::wstring tempRoot = TemporaryDirectory();
    std::wstring tempDir;
    const DWORD pid = GetCurrentProcessId();
    const DWORD tick = GetTickCount();
    for (unsigned attempt = 0; attempt < 64; ++attempt)
    {
        const std::wstring candidate = JoinPath(
            tempRoot, L"lntget-pathtransition-" + DecimalWideString(pid) + L"-" + DecimalWideString(tick) + L"-" +
                          DecimalWideString(attempt));
        if (CreateDirectoryW(candidate.c_str(), nullptr))
        {
            tempDir = candidate;
            break;
        }
    }
    if (tempDir.empty())
        return Status::Fail(GetLastError(), "portable path transition self-test could not create a temporary directory");

    const std::wstring archivePath = JoinPath(tempDir, L"pkg.zip");
    const std::vector<uint8_t> zip = BuildSingleFileZip("bin/tool.exe", "lntget portable transition payload");
    status = WriteFileBytes(archivePath, zip);
    if (!status)
    {
        RemoveDirectoryW(tempDir.c_str());
        return status;
    }

    PackageRecord package;
    package.id = "LntGet.SelfTest.PathTransition." + DecimalString(pid) + "." + DecimalString(tick);
    package.name = "LntGet SelfTest PathTransition";
    package.version = "1.0";
    const std::string productCode = PortableProductCode(package.id);

    InstallerEntry installer;
    installer.type = "zip";
    installer.nestedType = "portable";
    NestedInstallerFile nested;
    nested.relativePath = "bin/tool.exe";
    nested.portableCommandAlias = "lntget-selftest-" + DecimalString(pid) + ".exe";
    installer.nestedFiles.push_back(nested);

    std::wstring expectedPathEntry;
    bool uninstalledRemovedPath = true;
    Status restoreStatus = Status::Ok();
    auto cleanup = [&]()
    {
        ArpEntry installed;
        if (PreviousInstallation(false, productCode, installed))
            UninstallPortable(installed);
        if (!expectedPathEntry.empty())
            uninstalledRemovedPath = !UserPathContainsDirectory(expectedPathEntry);
        restoreStatus = RestoreUserPathSnapshot(originalPath);
        DeleteFileW(archivePath.c_str());
        RemoveDirectoryW(tempDir.c_str());
    };

    status = InstallPortable(package, installer, archivePath, false);
    if (!status)
    {
        cleanup();
        return Status::Fail(status.code, "portable symlink install self-test failed: " + status.message);
    }

    ArpEntry before;
    if (!PreviousInstallation(false, productCode, before) || before.symlinks.size() != 1 || !before.pathEntries.empty() ||
        !PathExists(before.symlinks[0]) || !HasArpValue(productCode, L"SymlinkFullPath") ||
        !UserPathContainsDirectory(LinksDirectory(false)))
    {
        cleanup();
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable symlink registration self-test failed");
    }
    expectedPathEntry = JoinPath(before.location, L"bin");
    if (UserPathContainsDirectory(expectedPathEntry))
    {
        cleanup();
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable symlink install unexpectedly added package directory to user PATH");
    }
    const std::wstring oldSymlink = before.symlinks[0];

    package.version = "2.0";
    installer.archiveBinariesDependOnPath = true;
    status = InstallPortable(package, installer, archivePath, false);
    if (!status)
    {
        cleanup();
        return Status::Fail(status.code, "portable path transition reinstall self-test failed: " + status.message);
    }

    ArpEntry after;
    const bool transitioned = PreviousInstallation(false, productCode, after) && !PathExists(oldSymlink) &&
                              !HasArpValue(productCode, L"SymlinkFullPath") && after.symlinks.empty() &&
                              after.pathEntries.size() == 1 && SamePathDirectory(after.pathEntries[0], expectedPathEntry) &&
                              UserPathContainsDirectory(expectedPathEntry) &&
                              PathExists(JoinPath(after.pathEntries[0], WideFromUtf8(nested.portableCommandAlias)));
    cleanup();
    if (!transitioned)
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable symlink-to-PATH transition left stale link or missing PATH entry");
    if (!uninstalledRemovedPath)
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable path transition uninstall left package directory in user PATH");
    if (PreviousInstallation(false, productCode, after))
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable path transition self-test left registration behind");
    if (!restoreStatus)
        return restoreStatus;
    if (!UserPathMatchesSnapshot(originalPath))
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable path transition self-test did not restore original user PATH");
    return Status::Ok();
}

Status RunPortableSelfTests()
{
    if (PortableProductCode("Rufus.Rufus") != "Rufus.Rufus_Microsoft.Winget.Source_8wekyb3d8bbwe")
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable product code self-test failed");
    if (WithExecutableExtension(L"tool") != L"tool.exe" || WithExecutableExtension(L"Tool.EXE") != L"Tool.EXE" ||
        WithExecutableExtension(L"tool-1.2") != L"tool-1.2.exe")
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable alias extension self-test failed");
    if (!InsidePackage(L"C:\\P\\pkg\\tool.exe", L"C:\\P\\pkg") || InsidePackage(L"C:\\P\\pkg", L"C:\\P\\pkg") ||
        InsidePackage(L"C:\\P\\pkg2\\tool.exe", L"C:\\P\\pkg") || InsidePackage(L"C:\\P\\pkg\\..\\x", L"C:\\P\\pkg") || InsidePackage(L"C:\\P\\pkg\\a\\..", L"C:\\P\\pkg") ||
        !InsidePackage(L"C:\\P\\pkg\\..x", L"C:\\P\\pkg") ||
        InsidePackage(L"C:\\Users", L""))
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable package containment self-test failed");
    if (RelativeNestedPath(".\\bin/tool.exe") != L"bin\\tool.exe" || !RelativeNestedPath("..\\tool.exe").empty() ||
        !RelativeNestedPath("C:\\tool.exe").empty() || SafeAlias(L"..\\x.exe") || !SafeAlias(L"tool.exe"))
        return Status::Fail(ERROR_ASSERTION_FAILURE, "portable path validation self-test failed");
    return RunPortablePathTransitionSelfTest();
}

} // namespace lntget
