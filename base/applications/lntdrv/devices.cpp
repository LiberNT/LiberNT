/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device inventory, driver package install and install history
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "devices.hpp"
#include "catalog.hpp"
#include "resource.h"
#include "text.hpp"

#include <setupapi.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <shlobj.h>
#include <sfc.h>
#include <libernt/pkgqueue.h>

#include <algorithm>
#include <wctype.h>

namespace lntdrv
{

namespace
{

const WCHAR HistoryKey[] = L"SOFTWARE\\LiberNT\\Drivers\\History";
const WCHAR NamesKey[] = L"SOFTWARE\\LiberNT\\Drivers\\Names";
const size_t MaximumInfSize = 16 * 1024 * 1024;
const DWORD MsiTimeout = 10 * 60 * 1000;
const unsigned MaximumNesting = 3;

std::wstring Upper(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), ::towupper);
    return text;
}

bool StartsWith(const std::wstring &text, const WCHAR *prefix)
{
    return _wcsnicmp(text.c_str(), prefix, wcslen(prefix)) == 0;
}

bool HasExtension(const std::wstring &path, LPCWSTR extension)
{
    size_t length = wcslen(extension);
    return path.size() > length && _wcsicmp(path.c_str() + path.size() - length, extension) == 0;
}

std::vector<WCHAR> RawProperty(HDEVINFO set, SP_DEVINFO_DATA *data, DWORD property)
{
    DWORD type = 0, size = 0;
    std::vector<WCHAR> buffer;

    SetupDiGetDeviceRegistryPropertyW(set, data, property, &type, NULL, 0, &size);
    if (!size || (type != REG_SZ && type != REG_MULTI_SZ && type != REG_EXPAND_SZ))
        return buffer;
    buffer.resize(size / sizeof(WCHAR) + 2, L'\0');
    if (!SetupDiGetDeviceRegistryPropertyW(set, data, property, &type, (PBYTE)buffer.data(), size, NULL))
        buffer.clear();
    return buffer;
}

std::wstring Property(HDEVINFO set, SP_DEVINFO_DATA *data, DWORD property)
{
    std::vector<WCHAR> buffer = RawProperty(set, data, property);
    return buffer.empty() ? std::wstring() : std::wstring(buffer.data());
}

std::vector<std::wstring> MultiProperty(HDEVINFO set, SP_DEVINFO_DATA *data, DWORD property)
{
    std::vector<WCHAR> buffer = RawProperty(set, data, property);
    std::vector<std::wstring> list;

    for (const WCHAR *item = buffer.data(); !buffer.empty() && *item; item += wcslen(item) + 1)
        list.push_back(item);
    return list;
}

std::wstring RegistryString(HKEY key, LPCWSTR name)
{
    WCHAR value[512];
    DWORD type = 0, size = sizeof(value) - sizeof(WCHAR);

    if (RegQueryValueExW(key, name, NULL, &type, (LPBYTE)value, &size) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ))
    {
        return std::wstring();
    }
    value[size / sizeof(WCHAR)] = L'\0';
    return value;
}

DWORD RegistryDword(HKEY key, LPCWSTR name)
{
    DWORD value = 0, type = 0, size = sizeof(value);

    if (RegQueryValueExW(key, name, NULL, &type, (LPBYTE)&value, &size) != ERROR_SUCCESS || type != REG_DWORD)
        return 0;
    return value;
}

void SetString(HKEY key, LPCWSTR name, const std::wstring &value)
{
    RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value.c_str(), (DWORD)((value.size() + 1) * sizeof(WCHAR)));
}

void SetDword(HKEY key, LPCWSTR name, DWORD value)
{
    RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
}

bool IsSpecificId(const std::wstring &id)
{
    std::wstring upper = Upper(id);

    if (upper.empty() || upper[0] == L'*')
        return false;
    if (StartsWith(upper, L"ACPI\\"))
        return !StartsWith(upper, L"ACPI\\PNP") && !StartsWith(upper, L"ACPI\\VEN_PNP&") &&
               !StartsWith(upper, L"ACPI\\ACPI") && !StartsWith(upper, L"ACPI\\VEN_ACPI&");
    if (upper.find(L"DEV_") != std::wstring::npos || upper.find(L"PID_") != std::wstring::npos)
        return true;
    return (upper.find(L"VEN_") != std::wstring::npos || upper.find(L"VID_") != std::wstring::npos) &&
           upper.find(L"CC_") != std::wstring::npos;
}

DWORDLONG ParseVersion(const std::wstring &text)
{
    unsigned parts[4] = { 0, 0, 0, 0 };

    swscanf(text.c_str(), L"%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]);
    return ((DWORDLONG)(parts[0] & 0xFFFF) << 48) | ((DWORDLONG)(parts[1] & 0xFFFF) << 32) |
           ((DWORDLONG)(parts[2] & 0xFFFF) << 16) | (DWORDLONG)(parts[3] & 0xFFFF);
}

void ListFiles(const std::wstring &directory, std::vector<std::wstring> &files)
{
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);

    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        std::wstring name = data.cFileName, path = directory + L"\\" + name;

        if (name == L"." || name == L"..")
            continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            ListFiles(path, files);
        else
            files.push_back(path);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

struct CabinetContext
{
    std::wstring Directory;
    DWORD Error;
};

bool SafeCabinetName(const std::wstring &name)
{
    size_t start = 0;

    if (name.empty() || name[0] == L'\\' || name.find(L':') != std::wstring::npos)
        return false;
    while (start <= name.size())
    {
        size_t end = name.find(L'\\', start);
        std::wstring part = name.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);

        if (part.empty() || part == L"." || part == L"..")
            return false;
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }
    return true;
}

UINT CALLBACK CabinetCallback(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2)
{
    CabinetContext *cabinet = (CabinetContext *)context;

    UNREFERENCED_PARAMETER(param2);
    switch (notification)
    {
        case SPFILENOTIFY_FILEINCABINET:
        {
            FILE_IN_CABINET_INFO_W *info = (FILE_IN_CABINET_INFO_W *)param1;
            std::wstring name = info->NameInCabinet, target;
            size_t slash;

            std::replace(name.begin(), name.end(), L'/', L'\\');
            if (!SafeCabinetName(name))
            {
                cabinet->Error = ERROR_INVALID_DATA;
                return FILEOP_ABORT;
            }
            target = cabinet->Directory + L"\\" + name;
            if (target.size() >= MAX_PATH)
            {
                cabinet->Error = ERROR_FILENAME_EXCED_RANGE;
                return FILEOP_ABORT;
            }
            slash = target.rfind(L'\\');
            if (slash > cabinet->Directory.size())
                SHCreateDirectoryExW(NULL, target.substr(0, slash).c_str(), NULL);
            memcpy(info->FullTargetName, target.c_str(), (target.size() + 1) * sizeof(WCHAR));
            return FILEOP_DOIT;
        }
        case SPFILENOTIFY_FILEEXTRACTED:
        {
            FILEPATHS_W *paths = (FILEPATHS_W *)param1;
            if (paths->Win32Error)
                cabinet->Error = paths->Win32Error;
            return paths->Win32Error;
        }
        case SPFILENOTIFY_NEEDNEWCABINET:
            cabinet->Error = ERROR_FILE_NOT_FOUND;
            return ERROR_FILE_NOT_FOUND;
        default:
            return NO_ERROR;
    }
}

enum class PackageKind
{
    Cabinet,
    Installer,
    Program,
    Unknown
};

PackageKind DetectKind(const std::wstring &path)
{
    static const BYTE Compound[] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BYTE magic[8] = { 0 };
    DWORD read = 0;

    if (file == INVALID_HANDLE_VALUE)
        return PackageKind::Unknown;
    ReadFile(file, magic, sizeof(magic), &read, NULL);
    CloseHandle(file);
    if (read >= 4 && !memcmp(magic, "MSCF", 4))
        return PackageKind::Cabinet;
    if (read == sizeof(magic) && !memcmp(magic, Compound, sizeof(Compound)))
        return PackageKind::Installer;
    if (read >= 2 && magic[0] == 'M' && magic[1] == 'Z')
        return PackageKind::Program;
    return PackageKind::Unknown;
}

DWORD ExtractCabinet(const std::wstring &cabinet, const std::wstring &directory)
{
    CabinetContext context = { directory, ERROR_SUCCESS };
    int created = SHCreateDirectoryExW(NULL, directory.c_str(), NULL);

    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
    {
        Trace(L"unpack: cannot create " + directory + L": " + CodeText((DWORD)created));
        return (DWORD)created;
    }
    if (!SetupIterateCabinetW(cabinet.c_str(), 0, CabinetCallback, &context))
    {
        DWORD error = context.Error ? context.Error : (GetLastError() ? GetLastError() : ERROR_INVALID_DATA);

        Trace(L"unpack: cabinet " + cabinet + L" into " + directory + L" failed: " + CodeText(error));
        return error;
    }
    if (context.Error)
        Trace(L"unpack: cabinet " + cabinet + L" stopped on a member: " + CodeText(context.Error));
    return context.Error;
}

DWORD ExtractInstaller(const std::wstring &package, const std::wstring &directory)
{
    WCHAR system[MAX_PATH];
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    std::wstring command;
    DWORD code = ERROR_SUCCESS, wait;

    if (!GetSystemDirectoryW(system, _countof(system)))
        return GetLastError();
    command = L"\"" + std::wstring(system) + L"\\msiexec.exe\" /a \"" + package + L"\" /qn TARGETDIR=\"" + directory +
              L"\"";
    if (!CreateProcessW(NULL, &command[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup, &process))
    {
        code = GetLastError();
        Trace(L"unpack: cannot start " + command + L": " + CodeText(code));
        return code;
    }
    wait = WaitForSingleObject(process.hProcess, MsiTimeout);
    if (wait != WAIT_OBJECT_0)
    {
        TerminateProcess(process.hProcess, ERROR_TIMEOUT);
        code = ERROR_TIMEOUT;
    }
    else if (!GetExitCodeProcess(process.hProcess, &code))
    {
        code = GetLastError();
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (code != ERROR_SUCCESS && code != ERROR_SUCCESS_REBOOT_REQUIRED)
        Trace(L"unpack: " + command + L" ended with " + CodeText(code) + (wait != WAIT_OBJECT_0 ? L" (timed out)" : L""));
    return code == ERROR_SUCCESS_REBOOT_REQUIRED ? ERROR_SUCCESS : code;
}

DWORD ExtractNested(const std::wstring &directory, unsigned depth)
{
    std::vector<std::wstring> files;

    if (depth >= MaximumNesting)
        return ERROR_SUCCESS;
    ListFiles(directory, files);
    for (const std::wstring &file : files)
    {
        std::wstring target = file + L".files";
        DWORD error;

        if (DetectKind(file) != PackageKind::Cabinet || GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES)
            continue;
        error = ExtractCabinet(file, target);
        if (!error)
            error = ExtractNested(target, depth + 1);
        if (error)
            return error;
    }
    return ERROR_SUCCESS;
}

SP_DRVINFO_DETAIL_DATA_W *DriverDetail(HDEVINFO set, SP_DEVINFO_DATA *data, SP_DRVINFO_DATA_W *driver,
                                       std::vector<BYTE> &buffer)
{
    SP_DRVINFO_DETAIL_DATA_W *detail;
    DWORD size = 0;

    SetupDiGetDriverInfoDetailW(set, data, driver, NULL, 0, &size);
    if (size < sizeof(SP_DRVINFO_DETAIL_DATA_W))
        return NULL;
    buffer.assign(size + sizeof(WCHAR) * 2, 0);
    detail = (SP_DRVINFO_DETAIL_DATA_W *)buffer.data();
    detail->cbSize = sizeof(SP_DRVINFO_DETAIL_DATA_W);
    return SetupDiGetDriverInfoDetailW(set, data, driver, detail, size, NULL) ? detail : NULL;
}

std::wstring MatchingId(HDEVINFO set, SP_DEVINFO_DATA *data, SP_DRVINFO_DATA_W *driver, const DeviceInfo &device)
{
    std::vector<BYTE> buffer;
    SP_DRVINFO_DETAIL_DATA_W *detail = DriverDetail(set, data, driver, buffer);
    std::vector<std::wstring> ids;
    const std::vector<std::wstring> *lists[] = { &device.HardwareIds, &device.CompatibleIds };

    if (!detail)
        return std::wstring();
    if (detail->CompatIDsOffset != 1 && detail->HardwareID[0])
        ids.push_back(detail->HardwareID);
    if (detail->CompatIDsOffset > 1 && detail->CompatIDsLength)
    {
        const WCHAR *end = detail->HardwareID + detail->CompatIDsOffset + detail->CompatIDsLength;

        for (const WCHAR *id = detail->HardwareID + detail->CompatIDsOffset; id < end && *id; id += wcslen(id) + 1)
            ids.push_back(id);
    }
    for (const std::vector<std::wstring> *list : lists)
    {
        for (const std::wstring &own : *list)
        {
            for (const std::wstring &id : ids)
            {
                if (_wcsicmp(own.c_str(), id.c_str()) == 0)
                    return own;
            }
        }
    }
    return std::wstring();
}

DWORD InstalledDriverRank(const DeviceInfo &device)
{
    WCHAR windows[MAX_PATH];
    std::wstring inf;
    HDEVINFO set;
    SP_DEVINFO_DATA data = { sizeof(data) };
    SP_DEVINSTALL_PARAMS_W params = { sizeof(params) };
    SP_DRVINFO_DATA_W driver = { sizeof(driver) };
    DWORD rank = MAXDWORD;
    HINF hinf;

    if (device.Inf.empty() || device.InfSection.empty() || !GetWindowsDirectoryW(windows, _countof(windows)))
        return MAXDWORD;
    inf = std::wstring(windows) + L"\\INF\\" + device.Inf;
    if (inf.size() >= MAX_PATH)
        return MAXDWORD;
    hinf = SetupOpenInfFileW(inf.c_str(), NULL, INF_STYLE_WIN4, NULL);
    set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (set == INVALID_HANDLE_VALUE)
    {
        if (hinf != INVALID_HANDLE_VALUE)
            SetupCloseInfFile(hinf);
        return MAXDWORD;
    }
    if (SetupDiOpenDeviceInfoW(set, device.InstanceId.c_str(), NULL, 0, &data) &&
        SetupDiGetDeviceInstallParamsW(set, &data, &params))
    {
        params.Flags |= DI_ENUMSINGLEINF;
        memcpy(params.DriverPath, inf.c_str(), (inf.size() + 1) * sizeof(WCHAR));
        if (SetupDiSetDeviceInstallParamsW(set, &data, &params) &&
            SetupDiBuildDriverInfoList(set, &data, SPDIT_COMPATDRIVER))
        {
            for (DWORD i = 0; SetupDiEnumDriverInfoW(set, &data, SPDIT_COMPATDRIVER, i, &driver); i++)
            {
                SP_DRVINSTALL_PARAMS install = { sizeof(install) };
                std::vector<BYTE> buffer;
                SP_DRVINFO_DETAIL_DATA_W *detail = DriverDetail(set, &data, &driver, buffer);
                WCHAR actual[LINE_LEN];

                /* A device set up from the driver database names the decorated section, setupapi the model's */
                if (detail && (_wcsicmp(detail->SectionName, device.InfSection.c_str()) == 0 ||
                               (hinf != INVALID_HANDLE_VALUE &&
                                SetupDiGetActualSectionToInstallW(hinf, detail->SectionName, actual, _countof(actual),
                                                                  NULL, NULL) &&
                                _wcsicmp(actual, device.InfSection.c_str()) == 0)) &&
                    SetupDiGetDriverInstallParamsW(set, &data, &driver, &install) && install.Rank < rank)
                {
                    rank = install.Rank;
                }
            }
            SetupDiDestroyDriverInfoList(set, &data, SPDIT_COMPATDRIVER);
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    if (hinf != INVALID_HANDLE_VALUE)
        SetupCloseInfFile(hinf);
    return rank;
}

bool BetterDriver(const PackageDriver &candidate, const PackageDriver &current)
{
    LONG order;

    if (candidate.Rank != current.Rank)
        return candidate.Rank < current.Rank;
    order = CompareFileTime(&candidate.Date, &current.Date);
    if (order)
        return order > 0;
    return candidate.Version > current.Version;
}

bool HasId(const DeviceInfo &device, const std::wstring &id)
{
    const std::vector<std::wstring> *lists[] = { &device.HardwareIds, &device.CompatibleIds };

    for (const std::vector<std::wstring> *list : lists)
    {
        for (const std::wstring &own : *list)
        {
            if (!id.empty() && _wcsicmp(own.c_str(), id.c_str()) == 0)
                return true;
        }
    }
    return false;
}

DWORD RemoveDevice(const std::wstring &instanceId, BOOL &reboot)
{
    HDEVINFO set = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DEVINFO_DATA data = { sizeof(data) };
    SP_REMOVEDEVICE_PARAMS remove = { { sizeof(SP_CLASSINSTALL_HEADER), DIF_REMOVE }, DI_REMOVEDEVICE_GLOBAL, 0 };
    SP_DEVINSTALL_PARAMS_W params = { sizeof(params) };
    DWORD error = ERROR_SUCCESS;

    if (set == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!SetupDiOpenDeviceInfoW(set, instanceId.c_str(), NULL, 0, &data) ||
        !SetupDiSetClassInstallParamsW(set, &data, &remove.ClassInstallHeader, sizeof(remove)) ||
        !SetupDiCallClassInstaller(DIF_REMOVE, set, &data))
    {
        error = GetLastError();
    }
    else if (SetupDiGetDeviceInstallParamsW(set, &data, &params) && (params.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART)))
    {
        reboot = TRUE;
    }
    SetupDiDestroyDeviceInfoList(set);
    return error;
}

void Rescan()
{
    DEVINST root;

    if (CM_Locate_DevNodeW(&root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS)
        CM_Reenumerate_DevNode(root, CM_REENUMERATE_SYNCHRONOUS);
}

}

DWORD EnumerateDevices(std::vector<DeviceInfo> &devices)
{
    HDEVINFO set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA data = { sizeof(data) };

    devices.clear();
    if (set == INVALID_HANDLE_VALUE)
        return GetLastError();
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
    {
        DeviceInfo device;
        WCHAR id[MAX_DEVICE_ID_LEN];
        ULONG status = 0, problem = 0;
        HKEY key;

        if (CM_Get_Device_IDW(data.DevInst, id, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS)
            device.InstanceId = id;
        device.Name = Property(set, &data, SPDRP_FRIENDLYNAME);
        if (device.Name.empty())
            device.Name = Property(set, &data, SPDRP_DEVICEDESC);
        if (device.Name.empty())
            device.Name = device.InstanceId;
        device.Class = Property(set, &data, SPDRP_CLASS);
        device.Service = Property(set, &data, SPDRP_SERVICE);
        device.HardwareIds = MultiProperty(set, &data, SPDRP_HARDWAREID);
        device.CompatibleIds = MultiProperty(set, &data, SPDRP_COMPATIBLEIDS);
        if (CM_Get_DevNode_Status(&status, &problem, data.DevInst, 0) == CR_SUCCESS)
        {
            device.Started = (status & DN_STARTED) != 0;
            device.Problem = (status & DN_HAS_PROBLEM) ? problem : 0;
        }
        key = SetupDiOpenDevRegKey(set, &data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        if (key != INVALID_HANDLE_VALUE)
        {
            DWORD type = 0, size = sizeof(device.DriverDateData);

            device.DriverVersion = RegistryString(key, L"DriverVersion");
            device.DriverDate = RegistryString(key, L"DriverDate");
            device.Provider = RegistryString(key, L"ProviderName");
            device.Inf = RegistryString(key, L"InfPath");
            device.InfSection = RegistryString(key, L"InfSection");
            device.MatchingId = RegistryString(key, L"MatchingDeviceId");
            if (RegQueryValueExW(key, L"DriverDateData", NULL, &type, (LPBYTE)&device.DriverDateData, &size) !=
                    ERROR_SUCCESS || type != REG_BINARY || size != sizeof(device.DriverDateData))
            {
                device.DriverDateData.dwLowDateTime = device.DriverDateData.dwHighDateTime = 0;
            }
            RegCloseKey(key);
        }
        if (NeedsDriver(device))
        {
            std::wstring cached = CachedDeviceName(device);
            if (!cached.empty())
            {
                device.Name = cached;
                device.NameResolved = true;
            }
        }
        devices.push_back(device);
    }
    SetupDiDestroyDeviceInfoList(set);
    std::stable_sort(devices.begin(), devices.end(), [](const DeviceInfo &left, const DeviceInfo &right) {
        bool a = NeedsDriver(left) || left.Problem, b = NeedsDriver(right) || right.Problem;
        int order;

        if (a != b)
            return a;
        order = _wcsicmp(left.Class.c_str(), right.Class.c_str());
        if (order)
            return order < 0;
        return _wcsicmp(left.Name.c_str(), right.Name.c_str()) < 0;
    });
    return ERROR_SUCCESS;
}

bool FindDevice(const std::wstring &instanceId, DeviceInfo &device)
{
    std::vector<DeviceInfo> devices;

    EnumerateDevices(devices);
    for (const DeviceInfo &current : devices)
    {
        if (_wcsicmp(current.InstanceId.c_str(), instanceId.c_str()) == 0)
        {
            device = current;
            return true;
        }
    }
    return false;
}

bool HasDriver(const DeviceInfo &device)
{
    return !device.Inf.empty() || !device.Service.empty();
}

/* An INF that installs no service: the device needs no driver, and only one its bus runs raw starts */
bool NullDriver(const DeviceInfo &device)
{
    return !device.Inf.empty() && device.Service.empty();
}

static DWORD IdRank(const DeviceInfo &device, const std::wstring &id)
{
    const std::vector<std::wstring> *lists[] = { &device.HardwareIds, &device.CompatibleIds };
    const DWORD bases[] = { 0, 0x2000 };

    if (id.empty())
        return MAXDWORD;
    for (size_t list = 0; list < _countof(lists); list++)
    {
        for (size_t i = 0; i < lists[list]->size(); i++)
        {
            if (_wcsicmp((*lists[list])[i].c_str(), id.c_str()) == 0)
                return bases[list] + (DWORD)i;
        }
    }
    return MAXDWORD;
}

DWORD InstalledRank(const DeviceInfo &device)
{
    return IdRank(device, device.MatchingId);
}

DWORD OfferedRank(const DeviceInfo &device, const std::vector<std::wstring> &ids)
{
    DWORD best = MAXDWORD;

    for (const std::wstring &id : ids)
    {
        DWORD rank = IdRank(device, id);

        if (rank < best)
            best = rank;
    }
    return best;
}

bool GenericDriver(const DeviceInfo &device)
{
    DWORD rank = InstalledRank(device);

    return HasDriver(device) && rank != MAXDWORD && rank >= 0x2000;
}

bool NeedsDriver(const DeviceInfo &device)
{
    /* No driver loads for the kernel debugger's device while this boot lasts */
    if (device.Problem == CM_PROB_USED_BY_DEBUGGER)
        return false;
    return device.Problem == CM_PROB_FAILED_INSTALL || device.Problem == CM_PROB_NOT_CONFIGURED ||
           device.Problem == CM_PROB_REINSTALL || (!HasDriver(device) && !CatalogQueries(device).empty());
}

bool WantsCatalogDriver(const DeviceInfo &device)
{
    return NeedsDriver(device) || (GenericDriver(device) && !CatalogQueries(device).empty());
}

std::wstring GroupKey(const DeviceInfo &device)
{
    return device.HardwareIds.empty() ? device.InstanceId : device.HardwareIds.front();
}

std::vector<std::vector<DeviceInfo>> MissingGroups(const std::vector<DeviceInfo> &devices, bool searchable, bool generic)
{
    std::vector<std::vector<DeviceInfo>> groups;

    for (const DeviceInfo &device : devices)
    {
        std::wstring key = GroupKey(device);
        auto group = std::find_if(groups.begin(), groups.end(), [&key](const std::vector<DeviceInfo> &other) {
            return _wcsicmp(GroupKey(other.front()).c_str(), key.c_str()) == 0;
        });

        if (!(generic ? WantsCatalogDriver(device) : NeedsDriver(device)) ||
            (searchable && CatalogQueries(device).empty()))
        {
            continue;
        }
        if (group == groups.end())
            groups.push_back(std::vector<DeviceInfo>(1, device));
        else
            group->push_back(device);
    }
    return groups;
}

std::vector<std::vector<DeviceInfo>> MissingInstallAllGroups(const std::vector<DeviceInfo> &devices, bool generic)
{
    return MissingGroups(devices, true, generic);
}

std::wstring DeviceStatus(const DeviceInfo &device)
{
    if (NeedsDriver(device))
        return LoadText(IDS_STATUS_MISSING);
    if (device.Problem)
        return FormatText(IDS_STATUS_PROBLEM, NumberText(device.Problem));
    if (!device.Started && NullDriver(device))
        return LoadText(IDS_STATUS_NO_DRIVER_NEEDED);
    return LoadText(device.Started ? IDS_STATUS_WORKING : IDS_STATUS_STOPPED);
}

std::wstring DeviceDetails(const DeviceInfo &device, const std::vector<HistoryEntry> &history)
{
    static const UINT Titles[] = { IDS_DETAIL_HARDWARE, IDS_DETAIL_COMPATIBLE, IDS_DETAIL_QUERIES };
    std::wstring text;
    std::vector<std::wstring> queries = CatalogQueries(device);

    text += FormatText(IDS_DETAIL_NAME, device.Name) + L"\r\n";
    text += FormatText(IDS_DETAIL_STATUS, DeviceStatus(device)) + L"\r\n";
    text += FormatText(IDS_DETAIL_CLASS, device.Class) + L"\r\n";
    text += FormatText(IDS_DETAIL_INSTANCE, device.InstanceId) + L"\r\n";
    text += FormatText(IDS_DETAIL_DRIVER, device.Provider, device.DriverVersion, device.DriverDate) + L"\r\n";
    text += FormatText(IDS_DETAIL_INF, device.Inf) + L"\r\n";
    text += FormatText(IDS_DETAIL_SOURCE, DriverSource(device, history)) + L"\r\n";
    text += FormatText(IDS_DETAIL_SERVICE, device.Service) + L"\r\n\r\n";
    for (UINT title : Titles)
    {
        const std::vector<std::wstring> &list = title == IDS_DETAIL_HARDWARE     ? device.HardwareIds
                                                : title == IDS_DETAIL_COMPATIBLE ? device.CompatibleIds
                                                                                 : queries;

        text += LoadText(title) + L"\r\n";
        for (const std::wstring &id : list)
            text += L"    " + id + L"\r\n";
        if (list.empty())
            text += L"    " + LoadText(IDS_DETAIL_NONE) + L"\r\n";
        text += L"\r\n";
    }
    return text;
}

std::vector<std::wstring> CatalogQueries(const DeviceInfo &device)
{
    std::vector<std::wstring> queries;
    const std::vector<std::wstring> *lists[] = { &device.HardwareIds, &device.CompatibleIds };
    size_t count = HasDriver(device) && !GenericDriver(device) ? 1 : _countof(lists);

    if (StartsWith(device.InstanceId, L"ROOT\\") || StartsWith(device.InstanceId, L"SWD\\") ||
        StartsWith(device.InstanceId, L"HTREE\\"))
    {
        return queries;
    }
    for (size_t list = 0; list < count; list++)
    {
        for (const std::wstring &id : *lists[list])
        {
            bool seen = std::find_if(queries.begin(), queries.end(), [&id](const std::wstring &other) {
                return _wcsicmp(other.c_str(), id.c_str()) == 0;
            }) != queries.end();
            /* Over a generic driver, only compatible IDs naming the device itself, not its vendor's whole class */
            bool sameDevice = list == 0 || !HasDriver(device) ||
                              std::find_if(device.HardwareIds.begin(), device.HardwareIds.end(),
                                           [&id](const std::wstring &hardware) {
                                               std::wstring core = HardwareIdCore(hardware);
                                               return !core.empty() &&
                                                      _wcsicmp(core.c_str(), HardwareIdCore(id).c_str()) == 0;
                                           }) != device.HardwareIds.end();
            if (!seen && sameDevice && IsSpecificId(id))
                queries.push_back(id);
        }
    }
    return queries;
}

static bool PublishedDate(const std::wstring &text, FILETIME *date)
{
    SYSTEMTIME time = {};
    unsigned month = 0, day = 0, year = 0;

    if (swscanf(text.c_str(), L"%u/%u/%u", &month, &day, &year) != 3 || month < 1 || month > 12 || day < 1 ||
        day > 31 || year < 1980 || year > 9999)
    {
        return false;
    }
    time.wYear = (WORD)year;
    time.wMonth = (WORD)month;
    time.wDay = (WORD)day;
    return SystemTimeToFileTime(&time, date) != FALSE;
}

DriverOrder CompareVersionText(const DeviceInfo &device, const std::wstring &version,
                               const std::vector<std::wstring> &offeredIds, const std::wstring &published)
{
    DWORDLONG installed, offered;
    DWORD installedRank, offeredRank;
    FILETIME publishedDate;

    if (NeedsDriver(device) || device.Inf.empty() || device.DriverVersion.empty())
        return DriverOrder::Missing;
    installedRank = InstalledRank(device);
    offeredRank = OfferedRank(device, offeredIds);
    if (installedRank != MAXDWORD && offeredRank != MAXDWORD && offeredRank != installedRank)
        return offeredRank < installedRank ? DriverOrder::Newer : DriverOrder::Older;
    if (offeredRank == MAXDWORD && GenericDriver(device))
        return DriverOrder::Newer;
    /* At the same rank PnP prefers the later driver date, and a driver is never dated after its update was published */
    if ((device.DriverDateData.dwLowDateTime || device.DriverDateData.dwHighDateTime) &&
        PublishedDate(published, &publishedDate) && CompareFileTime(&publishedDate, &device.DriverDateData) < 0)
    {
        return DriverOrder::Older;
    }
    installed = ParseVersion(device.DriverVersion);
    offered = ParseVersion(version);
    if (offered == installed)
        return DriverOrder::Same;
    return offered > installed ? DriverOrder::Newer : DriverOrder::Older;
}

DWORD InstalledPackageRank(const DeviceInfo &device)
{
    return InstalledDriverRank(device);
}

std::wstring FunctionKey(const std::wstring &instanceId)
{
    size_t first = instanceId.find(L'\\'), second, revision;
    std::wstring key;

    if (first == std::wstring::npos)
        return instanceId;
    second = instanceId.find(L'\\', first + 1);
    key = instanceId.substr(first + 1, second == std::wstring::npos ? std::wstring::npos : second - first - 1);
    /* Not every bus driver puts the revision in the ID of the same function */
    revision = Upper(key).find(L"&REV_");
    if (revision != std::wstring::npos)
    {
        size_t next = key.find(L'&', revision + 1);

        key.erase(revision, next == std::wstring::npos ? std::wstring::npos : next - revision);
    }
    return key;
}

static bool HasFunction(const std::vector<std::wstring> &functions, const std::wstring &key)
{
    for (const std::wstring &function : functions)
    {
        if (_wcsicmp(function.c_str(), key.c_str()) == 0)
            return true;
    }
    return false;
}

static void CountFunctions(DEVINST parent, FunctionState &state, unsigned depth)
{
    DEVINST child;

    if (depth > 8 || CM_Get_Child(&child, parent, 0) != CR_SUCCESS)
        return;
    do
    {
        WCHAR id[MAX_DEVICE_ID_LEN];
        ULONG status = 0, problem = 0;

        if (CM_Get_Device_IDW(child, id, _countof(id), 0) == CR_SUCCESS &&
            CM_Get_DevNode_Status(&status, &problem, child, 0) == CR_SUCCESS)
        {
            if ((status & DN_STARTED) && !(status & DN_HAS_PROBLEM))
                state.Working.push_back(FunctionKey(id));
            else if ((status & DN_HAS_PROBLEM) && (problem == CM_PROB_FAILED_INSTALL ||
                                                  problem == CM_PROB_NOT_CONFIGURED || problem == CM_PROB_REINSTALL))
                state.Driverless.push_back(FunctionKey(id));
        }
        CountFunctions(child, state, depth + 1);
    } while (CM_Get_Sibling(&child, child, 0) == CR_SUCCESS);
}

FunctionState ChildFunctions(const std::wstring &instanceId)
{
    FunctionState state;
    DEVINST node;

    if (CM_Locate_DevNodeW(&node, (DEVINSTID_W)instanceId.c_str(), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS)
        CountFunctions(node, state, 0);
    return state;
}

bool LeavesFunctionsDriverless(const FunctionState &before, const FunctionState &after)
{
    for (const std::wstring &function : after.Driverless)
    {
        if (HasFunction(before.Working, function))
            return true;
    }
    return false;
}

bool FunctionsSettled(const FunctionState &before, const FunctionState &after)
{
    for (const std::wstring &function : before.Working)
    {
        if (!HasFunction(after.Working, function) && !HasFunction(after.Driverless, function))
            return false;
    }
    return true;
}

DriverOrder CompareWithInstalled(const DeviceInfo &device, const PackageDriver &driver)
{
    DWORDLONG installed;
    DWORD rank;
    LONG order;

    if (NeedsDriver(device) || device.Inf.empty())
        return DriverOrder::Missing;
    rank = InstalledDriverRank(device);
    if (rank != MAXDWORD && driver.Rank != rank)
        return driver.Rank < rank ? DriverOrder::Newer : DriverOrder::Older;
    order = CompareFileTime(&driver.Date, &device.DriverDateData);
    if (order)
        return order > 0 ? DriverOrder::Newer : DriverOrder::Older;
    installed = ParseVersion(device.DriverVersion);
    if (driver.Version == installed)
        return DriverOrder::Same;
    return driver.Version > installed ? DriverOrder::Newer : DriverOrder::Older;
}

std::wstring ReadInfText(const std::wstring &path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    std::vector<BYTE> bytes;
    std::wstring text;
    DWORD read = 0;

    if (file == INVALID_HANDLE_VALUE)
        return text;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && (ULONGLONG)size.QuadPart <= MaximumInfSize)
    {
        bytes.resize((size_t)size.QuadPart);
        if (!ReadFile(file, bytes.data(), (DWORD)bytes.size(), &read, NULL))
            read = 0;
        bytes.resize(read);
    }
    CloseHandle(file);
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE)
    {
        text.assign((const WCHAR *)(bytes.data() + 2), (bytes.size() - 2) / sizeof(WCHAR));
    }
    else if (!bytes.empty())
    {
        UINT codePage = CP_ACP;
        size_t skip = 0;
        int length;

        if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        {
            codePage = CP_UTF8;
            skip = 3;
        }
        length = MultiByteToWideChar(codePage, 0, (LPCSTR)bytes.data() + skip, (int)(bytes.size() - skip), NULL, 0);
        text.resize(length);
        MultiByteToWideChar(codePage, 0, (LPCSTR)bytes.data() + skip, (int)(bytes.size() - skip), &text[0], length);
    }
    return Upper(text);
}

std::wstring CachedDeviceName(const DeviceInfo &device)
{
    const std::wstring &id = device.HardwareIds.empty() ? device.InstanceId : device.HardwareIds.front();
    std::wstring name;
    HKEY key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, NamesKey, 0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
    {
        name = RegistryString(key, id.c_str());
        RegCloseKey(key);
    }
    return name;
}

void StoreDeviceName(const DeviceInfo &device, const std::wstring &name)
{
    const std::wstring &id = device.HardwareIds.empty() ? device.InstanceId : device.HardwareIds.front();
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, NamesKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS)
    {
        SetString(key, id.c_str(), name);
        RegCloseKey(key);
    }
}

std::wstring LocalDeviceName(const DeviceInfo &device)
{
    HDEVINFO set = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DEVINFO_DATA data = { sizeof(data) };
    SP_DRVINFO_DATA_W driver = { sizeof(driver) };
    std::wstring name;
    DWORD best = MAXDWORD;

    if (set == INVALID_HANDLE_VALUE)
        return name;
    if (SetupDiOpenDeviceInfoW(set, device.InstanceId.c_str(), NULL, 0, &data) &&
        SetupDiBuildDriverInfoList(set, &data, SPDIT_COMPATDRIVER))
    {
        for (DWORD i = 0; SetupDiEnumDriverInfoW(set, &data, SPDIT_COMPATDRIVER, i, &driver); i++)
        {
            SP_DRVINSTALL_PARAMS install = { sizeof(install) };

            if (driver.Description[0] && SetupDiGetDriverInstallParamsW(set, &data, &driver, &install) &&
                install.Rank < best)
            {
                best = install.Rank;
                name = driver.Description;
            }
        }
        SetupDiDestroyDriverInfoList(set, &data, SPDIT_COMPATDRIVER);
    }
    SetupDiDestroyDeviceInfoList(set);
    return name;
}

std::wstring DownloadsRoot()
{
    WCHAR root[MAX_PATH];

    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, SHGFP_TYPE_CURRENT, root)))
        return std::wstring();
    return std::wstring(root) + L"\\LiberNT\\Drivers";
}

std::wstring PackageDirectory(const std::wstring &updateId)
{
    std::wstring root = DownloadsRoot();
    return root.empty() ? root : root + L"\\" + updateId;
}

static std::wstring DownloadsParent(const std::wstring &root)
{
    size_t separator = root.rfind(L'\\');
    return separator == std::wstring::npos ? std::wstring() : root.substr(0, separator);
}

bool DownloadsTrusted()
{
    std::wstring root = DownloadsRoot(), parent = DownloadsParent(root);

    return !parent.empty() && PkgqDirectoryTrusted(parent.c_str()) && PkgqDirectoryTrusted(root.c_str());
}

DWORD PrepareDownloads()
{
    std::wstring root = DownloadsRoot(), parent = DownloadsParent(root);
    DWORD error;

    if (parent.empty())
        return ERROR_PATH_NOT_FOUND;
    error = PkgqAdoptTrustedDirectory(parent.c_str());
    if (!error)
        error = PkgqCreateTrustedDirectory(root.c_str());
    return error;
}

void DeleteTree(const std::wstring &path)
{
    WIN32_FIND_DATAW data;
    DWORD attributes = GetFileAttributesW(path.c_str());
    HANDLE find;

    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
    {
        RemoveDirectoryW(path.c_str());
        return;
    }
    find = FindFirstFileW((path + L"\\*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::wstring name = data.cFileName, child = path + L"\\" + name;

            if (name == L"." || name == L"..")
                continue;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                DeleteTree(child);
            else
            {
                if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                    SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

void CleanupDownloads(DWORD days)
{
    std::wstring root = DownloadsRoot();
    WIN32_FIND_DATAW data;
    FILETIME now;
    ULARGE_INTEGER limit;
    HANDLE find;

    if (root.empty() || !DownloadsTrusted())
        return;
    GetSystemTimeAsFileTime(&now);
    limit.LowPart = now.dwLowDateTime;
    limit.HighPart = now.dwHighDateTime;
    limit.QuadPart -= (ULONGLONG)days * 24 * 60 * 60 * 10000000ULL;
    find = FindFirstFileW((root + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        ULARGE_INTEGER written;
        std::wstring name = data.cFileName;

        written.LowPart = data.ftLastWriteTime.dwLowDateTime;
        written.HighPart = data.ftLastWriteTime.dwHighDateTime;
        if (name != L"." && name != L".." && (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            written.QuadPart < limit.QuadPart)
        {
            DeleteTree(root + L"\\" + name);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

DWORD ExtractPackage(const std::wstring &file, const std::wstring &directory)
{
    DWORD error;

    switch (DetectKind(file))
    {
        case PackageKind::Cabinet:
            error = ExtractCabinet(file, directory);
            break;
        case PackageKind::Installer:
            error = ExtractInstaller(file, directory);
            break;
        case PackageKind::Program:
            Trace(L"unpack: " + file + L" is a program, not a driver package");
            return ERROR_LNTDRV_PROGRAM_PACKAGE;
        default:
            Trace(L"unpack: " + file + L" is neither a cabinet nor an installer package");
            return ERROR_INVALID_DATA;
    }
    return error ? error : ExtractNested(directory, 0);
}

std::vector<std::wstring> PackageInfs(const std::wstring &directory)
{
    std::vector<std::wstring> files, infs;

    ListFiles(directory, files);
    for (const std::wstring &file : files)
    {
        if (HasExtension(file, L".inf"))
            infs.push_back(file);
    }
    Trace(L"check: " + NumberText(infs.size()) + L" INF file(s) in " + directory + L" (" + NumberText(files.size()) +
          L" files)");
    return infs;
}

bool FunctionDriverInf(const std::wstring &inf)
{
    GUID guid;
    WCHAR name[MAX_CLASS_NAME_LEN];

    if (!SetupDiGetINFClassW(inf.c_str(), &guid, name, _countof(name), NULL))
        return true;
    return !IsEqualGUID(guid, GUID_DEVCLASS_EXTENSION) && !IsEqualGUID(guid, GUID_DEVCLASS_SOFTWARECOMPONENT);
}

std::wstring DriverSection(HDEVINFO set, PSP_DEVINFO_DATA data, PSP_DRVINFO_DATA_W driver)
{
    std::vector<BYTE> buffer;
    PSP_DRVINFO_DETAIL_DATA_W detail;
    DWORD size = 0;

    SetupDiGetDriverInfoDetailW(set, data, driver, NULL, 0, &size);
    if (size < sizeof(SP_DRVINFO_DETAIL_DATA_W))
        return std::wstring();
    buffer.resize(size);
    detail = (PSP_DRVINFO_DETAIL_DATA_W)buffer.data();
    detail->cbSize = sizeof(*detail);
    if (!SetupDiGetDriverInfoDetailW(set, data, driver, detail, size, NULL))
        return std::wstring();
    return detail->SectionName;
}

DWORD FindPackageDriver(const DeviceInfo &device, const std::vector<std::wstring> &infs, PackageDriver &best)
{
    HDEVINFO set = SetupDiCreateDeviceInfoList(NULL, NULL);
    SP_DEVINFO_DATA data = { sizeof(data) };
    bool found = false;
    DWORD error = ERROR_SUCCESS;

    if (set == INVALID_HANDLE_VALUE)
    {
        error = GetLastError();
        Trace(L"check: " + device.InstanceId + L": cannot create a device list: " + CodeText(error));
        return error;
    }
    if (!SetupDiOpenDeviceInfoW(set, device.InstanceId.c_str(), NULL, 0, &data))
    {
        error = GetLastError();
        Trace(L"check: cannot open device " + device.InstanceId + L": " + CodeText(error));
        SetupDiDestroyDeviceInfoList(set);
        return error;
    }
    for (const std::wstring &inf : infs)
    {
        SP_DEVINSTALL_PARAMS_W params = { sizeof(params) };
        SP_DRVINFO_DATA_W driver = { sizeof(driver) };

        /* TODO: extension and software component INFs of a package are not installed */
        SetupDiDestroyDriverInfoList(set, &data, SPDIT_COMPATDRIVER);
        if (inf.size() >= MAX_PATH)
        {
            Trace(L"check: " + inf + L": path too long, skipped");
            continue;
        }
        if (!FunctionDriverInf(inf))
        {
            Trace(L"check: " + inf + L": extension or software component INF, skipped");
            continue;
        }
        if (!SetupDiGetDeviceInstallParamsW(set, &data, &params))
        {
            Trace(L"check: " + inf + L": cannot read the install parameters: " + CodeText(GetLastError()));
            continue;
        }
        params.Flags |= DI_ENUMSINGLEINF;
        memcpy(params.DriverPath, inf.c_str(), (inf.size() + 1) * sizeof(WCHAR));
        if (!SetupDiSetDeviceInstallParamsW(set, &data, &params) ||
            !SetupDiBuildDriverInfoList(set, &data, SPDIT_COMPATDRIVER))
        {
            Trace(L"check: " + inf + L": cannot build its driver list: " + CodeText(GetLastError()));
            continue;
        }
        DWORD listed = 0;
        for (DWORD i = 0; SetupDiEnumDriverInfoW(set, &data, SPDIT_COMPATDRIVER, i, &driver); i++)
        {
            SP_DRVINSTALL_PARAMS install = { sizeof(install) };
            PackageDriver candidate;

            listed++;
            if (!SetupDiGetDriverInstallParamsW(set, &data, &driver, &install))
            {
                Trace(L"check: " + inf + L": " + driver.Description + L": cannot read its rank: " +
                      CodeText(GetLastError()));
                continue;
            }
            candidate.HardwareId = MatchingId(set, &data, &driver, device);
            if (candidate.HardwareId.empty())
            {
                Trace(L"check: " + inf + L": " + driver.Description + L": no ID shared with the device, skipped");
                continue;
            }
            candidate.Inf = inf;
            candidate.Description = driver.Description;
            candidate.Date = driver.DriverDate;
            candidate.Version = driver.DriverVersion;
            candidate.Rank = install.Rank;
            candidate.Section = DriverSection(set, &data, &driver);
            Trace(L"check: " + inf + L": " + driver.Description + L" matches " + candidate.HardwareId + L", section " +
                  candidate.Section + L", rank 0x" + HexText(candidate.Rank));
            if (!found || BetterDriver(candidate, best))
            {
                best = candidate;
                found = true;
            }
        }
        if (!listed)
            Trace(L"check: " + inf + L": no model for this device or for this platform");
    }
    SetupDiDestroyDriverInfoList(set, &data, SPDIT_COMPATDRIVER);
    SetupDiDestroyDeviceInfoList(set);
    if (!found)
    {
        std::wstring ids;

        for (const std::wstring &id : device.HardwareIds)
            ids += L" " + id;
        for (const std::wstring &id : device.CompatibleIds)
            ids += L" " + id;
        Trace(L"check: no driver in " + NumberText(infs.size()) + L" INF file(s) for " + device.InstanceId +
              L"; its IDs:" + ids);
        return ERROR_NO_COMPAT_DRIVERS;
    }
    Trace(L"check: chose " + best.Inf + L" section " + best.Section + L" for " + best.HardwareId);
    return ERROR_SUCCESS;
}

UINT CALLBACK ProtectedFileScan(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2)
{
    std::wstring *file = (std::wstring *)context;
    PCWSTR target = (PCWSTR)param1;

    UNREFERENCED_PARAMETER(param2);
    if (notification != SPFILENOTIFY_QUEUESCAN || !target || !SfcIsFileProtected(NULL, target))
        return NO_ERROR;
    *file = target;
    return ERROR_LNTDRV_PROTECTED_FILE;
}

DWORD FindProtectedFile(const PackageDriver &driver, std::wstring &file)
{
    WCHAR section[MAX_PATH];
    std::wstring source = driver.Inf.substr(0, driver.Inf.find_last_of(L'\\') + 1);
    HSPFILEQ queue;
    HINF inf;
    DWORD result = 0, error = ERROR_SUCCESS;

    file.clear();
    if (driver.Section.empty())
        return ERROR_SECTION_NOT_FOUND;
    inf = SetupOpenInfFileW(driver.Inf.c_str(), NULL, INF_STYLE_WIN4, NULL);
    if (inf == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!SetupDiGetActualSectionToInstallW(inf, driver.Section.c_str(), section, _countof(section), NULL, NULL))
    {
        error = GetLastError();
        SetupCloseInfFile(inf);
        return error;
    }
    queue = SetupOpenFileQueue();
    if (queue == INVALID_HANDLE_VALUE)
    {
        error = GetLastError();
        SetupCloseInfFile(inf);
        return error;
    }
    if (!SetupInstallFilesFromInfSectionW(inf, NULL, queue, section, source.c_str(), SP_COPY_NEWER))
        error = GetLastError();
    if (!error)
        SetupScanFileQueueW(queue, SPQ_SCAN_USE_CALLBACK, NULL, ProtectedFileScan, &file, &result);
    SetupCloseFileQueue(queue);
    SetupCloseInfFile(inf);
    if (error)
        return error;
    return file.empty() ? ERROR_SUCCESS : ERROR_LNTDRV_PROTECTED_FILE;
}

UINT CALLBACK QueuedFileScan(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2)
{
    std::vector<std::wstring> *sources = (std::vector<std::wstring> *)context;
    const FILEPATHS_W *paths = (const FILEPATHS_W *)param1;

    UNREFERENCED_PARAMETER(param2);
    if (notification == SPFILENOTIFY_QUEUESCAN_EX && paths && paths->Source)
        sources->push_back(paths->Source);
    return NO_ERROR;
}

/* The source paths of the files the driver's install section copies: the files Windows checks against the package's
 * catalog (a package can ship another file of the same name, e.g. Intel's ocl\bin\x64\IntelOpenCL64.dll) */
DWORD QueuedFiles(const PackageDriver &driver, std::vector<std::wstring> &sources)
{
    WCHAR section[MAX_PATH];
    std::wstring source = driver.Inf.substr(0, driver.Inf.find_last_of(L'\\') + 1);
    HSPFILEQ queue;
    HINF inf;
    DWORD result = 0, error = ERROR_SUCCESS;

    sources.clear();
    if (driver.Section.empty())
        return ERROR_SECTION_NOT_FOUND;
    inf = SetupOpenInfFileW(driver.Inf.c_str(), NULL, INF_STYLE_WIN4, NULL);
    if (inf == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!SetupDiGetActualSectionToInstallW(inf, driver.Section.c_str(), section, _countof(section), NULL, NULL))
    {
        error = GetLastError();
        SetupCloseInfFile(inf);
        return error;
    }
    queue = SetupOpenFileQueue();
    if (queue == INVALID_HANDLE_VALUE)
    {
        error = GetLastError();
        SetupCloseInfFile(inf);
        return error;
    }
    if (!SetupInstallFilesFromInfSectionW(inf, NULL, queue, section, source.c_str(), 0))
        error = GetLastError();
    if (!error && !SetupScanFileQueueW(queue, SPQ_SCAN_USE_CALLBACKEX, NULL, QueuedFileScan, &sources, &result))
        error = GetLastError();
    SetupCloseFileQueue(queue);
    SetupCloseInfFile(inf);
    return error;
}

DWORD InstallPackageDriver(HWND owner, const PackageDriver &driver, bool force, BOOL &reboot)
{
    DWORD error;

    reboot = FALSE;
    Trace(L"install: " + driver.Inf + L" section " + driver.Section + L" for " + driver.HardwareId +
          (force ? L" (forced)" : L""));
    if (UpdateDriverForPlugAndPlayDevicesW(owner, driver.HardwareId.c_str(), driver.Inf.c_str(),
                                           force ? INSTALLFLAG_FORCE : 0, &reboot))
    {
        Trace(L"install: " + driver.HardwareId + L" done" + (reboot ? L", restart required" : L""));
        return ERROR_SUCCESS;
    }
    error = GetLastError();
    Trace(L"install: " + driver.HardwareId + L" from " + driver.Inf + L" failed: " + CodeText(error));
    return error;
}

DWORD RemoveCatalogDriver(const HistoryEntry &entry, BOOL &reboot)
{
    std::vector<DeviceInfo> devices;
    DWORD error;

    reboot = FALSE;
    if (entry.Inf.empty())
        return ERROR_LNTDRV_NOT_IN_USE;
    error = EnumerateDevices(devices);
    if (error)
        return error;
    for (const DeviceInfo &device : devices)
    {
        if (_wcsicmp(device.Inf.c_str(), entry.Inf.c_str()) != 0)
            continue;
        error = RemoveDevice(device.InstanceId, reboot);
        if (error)
            return error;
    }
    if (!SetupUninstallOEMInfW(entry.Inf.c_str(), SUOI_FORCEDELETE, NULL) && GetLastError() != ERROR_FILE_NOT_FOUND)
        error = GetLastError();
    Rescan();
    return error;
}

DWORD RollBackDriver(HWND owner, const HistoryEntry &entry, BOOL &reboot)
{
    DeviceInfo device;
    PackageDriver driver;
    std::vector<std::wstring> infs;
    WCHAR windows[MAX_PATH];
    DWORD error;

    reboot = FALSE;
    if (!FindDevice(entry.InstanceId, device))
        return ERROR_NO_SUCH_DEVINST;
    if (entry.Inf.empty() || _wcsicmp(device.Inf.c_str(), entry.Inf.c_str()) != 0)
        return ERROR_LNTDRV_NOT_IN_USE;
    if (entry.PreviousInf.empty())
        return RemoveCatalogDriver(entry, reboot);
    if (!GetWindowsDirectoryW(windows, _countof(windows)))
        return GetLastError();
    infs.push_back(std::wstring(windows) + L"\\inf\\" + entry.PreviousInf);
    error = FindPackageDriver(device, infs, driver);
    if (error)
        return error;
    return InstallPackageDriver(owner, driver, true, reboot);
}

DWORD SaveHistory(HistoryEntry &entry)
{
    SYSTEMTIME now;
    WCHAR stamp[32] = L"", name[96] = L"";
    HKEY key;
    DWORD error;

    GetLocalTime(&now);
    _snwprintf(stamp, _countof(stamp) - 1, L"%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond);
    _snwprintf(name, _countof(name) - 1, L"%04u%02u%02u%02u%02u%02u%03u-%ls", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, entry.UpdateId.c_str());
    entry.Installed = stamp;
    entry.Key = name;
    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, (std::wstring(HistoryKey) + L"\\" + name).c_str(), 0, NULL, 0,
                            KEY_SET_VALUE, NULL, &key, NULL);
    if (error)
        return error;
    SetString(key, L"Action", entry.Action);
    SetString(key, L"UpdateId", entry.UpdateId);
    SetString(key, L"Title", entry.Title);
    SetString(key, L"Version", entry.Version);
    SetString(key, L"Device", entry.Device);
    SetString(key, L"InstanceId", entry.InstanceId);
    SetString(key, L"HardwareId", entry.HardwareId);
    SetString(key, L"Inf", entry.Inf);
    SetString(key, L"PreviousInf", entry.PreviousInf);
    SetString(key, L"PreviousVersion", entry.PreviousVersion);
    SetString(key, L"Installed", entry.Installed);
    SetDword(key, L"Result", entry.Result);
    SetDword(key, L"Reboot", entry.Reboot);
    RegCloseKey(key);
    return ERROR_SUCCESS;
}

std::vector<HistoryEntry> LoadHistory()
{
    std::vector<HistoryEntry> history;
    HKEY root;
    WCHAR name[256];

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, HistoryKey, 0, KEY_READ, &root) != ERROR_SUCCESS)
        return history;
    for (DWORD i = 0;; i++)
    {
        DWORD length = _countof(name);
        HKEY key;
        HistoryEntry entry;

        if (RegEnumKeyExW(root, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        entry.Key = name;
        entry.Action = RegistryString(key, L"Action");
        entry.UpdateId = RegistryString(key, L"UpdateId");
        entry.Title = RegistryString(key, L"Title");
        entry.Version = RegistryString(key, L"Version");
        entry.Device = RegistryString(key, L"Device");
        entry.InstanceId = RegistryString(key, L"InstanceId");
        entry.HardwareId = RegistryString(key, L"HardwareId");
        entry.Inf = RegistryString(key, L"Inf");
        entry.PreviousInf = RegistryString(key, L"PreviousInf");
        entry.PreviousVersion = RegistryString(key, L"PreviousVersion");
        entry.Installed = RegistryString(key, L"Installed");
        entry.Result = RegistryDword(key, L"Result");
        entry.Reboot = RegistryDword(key, L"Reboot");
        if (entry.Action.empty())
            entry.Action = L"install";
        RegCloseKey(key);
        history.push_back(entry);
    }
    RegCloseKey(root);
    std::stable_sort(history.begin(), history.end(), [](const HistoryEntry &left, const HistoryEntry &right) {
        return left.Key > right.Key;
    });
    return history;
}

const HistoryEntry *CatalogEntryInUse(const DeviceInfo &device, const std::vector<HistoryEntry> &history)
{
    if (!StartsWith(device.Inf, L"oem"))
        return NULL;
    for (const HistoryEntry &entry : history)
    {
        if (!entry.Result && entry.Action == L"install" && _wcsicmp(entry.Inf.c_str(), device.Inf.c_str()) == 0 &&
            (_wcsicmp(entry.InstanceId.c_str(), device.InstanceId.c_str()) == 0 || HasId(device, entry.HardwareId)))
        {
            return &entry;
        }
    }
    return NULL;
}

std::wstring DriverSource(const DeviceInfo &device, const std::vector<HistoryEntry> &history)
{
    if (device.Inf.empty())
        return std::wstring();
    if (!StartsWith(device.Inf, L"oem"))
        return std::wstring();
    return LoadText(CatalogEntryInUse(device, history) ? IDS_SOURCE_CATALOG : IDS_SOURCE_THIRD_PARTY);
}

}
