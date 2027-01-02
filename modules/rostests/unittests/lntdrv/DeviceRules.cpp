/*
 * PROJECT:     LiberNT Driver Installer - Unit-tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test which device IDs the driver installer searches the catalog for
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <cfg.h>

#include "devices.hpp"

#include <initializer_list>

using namespace lntdrv;

static DeviceInfo Device(const wchar_t *instance, std::initializer_list<const wchar_t *> hardware,
                         std::initializer_list<const wchar_t *> compatible)
{
    DeviceInfo device;

    device.InstanceId = instance;
    for (const wchar_t *id : hardware)
        device.HardwareIds.push_back(id);
    for (const wchar_t *id : compatible)
        device.CompatibleIds.push_back(id);
    return device;
}

static void CheckQueries(const DeviceInfo &device, std::initializer_list<const wchar_t *> expected, bool missing)
{
    std::vector<std::wstring> queries = CatalogQueries(device);
    size_t i = 0;

    ok(queries.size() == expected.size(), "%ls: %u queries, expected %u\n", device.InstanceId.c_str(),
       (unsigned)queries.size(), (unsigned)expected.size());
    for (const wchar_t *id : expected)
    {
        ok(i < queries.size() && queries[i] == id, "%ls: query %u is '%ls', expected '%ls'\n", device.InstanceId.c_str(),
           (unsigned)i, i < queries.size() ? queries[i].c_str() : L"", id);
        i++;
    }
    ok(NeedsDriver(device) == missing, "%ls: NeedsDriver %d, expected %d\n", device.InstanceId.c_str(),
       NeedsDriver(device), missing);
}

static void CheckVersion(const wchar_t *installed, const wchar_t *offered, DriverOrder expected)
{
    DeviceInfo device = Device(L"PCI\\VEN_8086&DEV_31D4&SUBSYS_20758086&REV_03\\3&11583659&0&12",
                               { L"PCI\\VEN_8086&DEV_31D4&SUBSYS_20758086&REV_03", L"PCI\\VEN_8086&DEV_31D4" }, {});

    device.Inf = L"oem12.inf";
    device.Service = L"null";
    device.DriverVersion = installed;
    device.MatchingId = L"PCI\\VEN_8086&DEV_31D4";
    ok(CompareVersionText(device, offered) == expected, "installed %ls, offered %ls: order %d, expected %d\n", installed,
       offered, (int)CompareVersionText(device, offered), (int)expected);
}

static void CheckPublishedBeforeInstalledDriver()
{
    DeviceInfo gpio = Device(L"ACPI\\AMDI0030\\0", { L"ACPI\\AMDI0030", L"*AMDI0030" }, {});
    const std::vector<std::wstring> sameId = { L"ACPI\\AMDI0030" };
    SYSTEMTIME installed = { 2026, 10, 0, 22 };

    gpio.Inf = L"amdgpio.inf";
    gpio.Service = L"amdgpio";
    gpio.DriverVersion = L"1.0.0.0";
    gpio.MatchingId = L"ACPI\\AMDI0030";
    ok(SystemTimeToFileTime(&installed, &gpio.DriverDateData), "SystemTimeToFileTime failed\n");
    ok(CompareVersionText(gpio, L"2.2.0.121", sameId, L"6/11/2021") == DriverOrder::Older,
       "update published before the installed driver's date: order %d\n",
       (int)CompareVersionText(gpio, L"2.2.0.121", sameId, L"6/11/2021"));
    ok(CompareVersionText(gpio, L"2.2.0.121", sameId, L"12/1/2026") == DriverOrder::Newer,
       "update published after the installed driver's date: order %d\n",
       (int)CompareVersionText(gpio, L"2.2.0.121", sameId, L"12/1/2026"));
}

static void CheckOfferedRank()
{
    DeviceInfo gpu = Device(L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2\\4&8AC26EC8&0&0041",
                            { L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2", L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002" },
                            { L"PCI\\VEN_1002&DEV_15D8&REV_C2", L"PCI\\VEN_1002&DEV_15D8", L"PCI\\CC_0300" });
    const std::vector<std::wstring> sameId = { L"pci\\ven_1002&dev_15d8&rev_c2" };
    const std::vector<std::wstring> subsysId = { L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002" };

    gpu.Inf = L"oem1.inf";
    gpu.Service = L"amdkmdag";
    gpu.DriverVersion = L"31.0.21923.11000";
    gpu.MatchingId = L"PCI\\VEN_1002&DEV_15D8&REV_C2";
    ok(GenericDriver(gpu), "vendor driver on a compatible ID is not ranked as a compatible-ID match\n");
    ok(CompareVersionText(gpu, L"31.0.12027.9001", sameId) == DriverOrder::Older,
       "older update on the same ID: order %d\n", (int)CompareVersionText(gpu, L"31.0.12027.9001", sameId));
    ok(CompareVersionText(gpu, L"31.0.25000.0", sameId) == DriverOrder::Newer,
       "newer update on the same ID: order %d\n", (int)CompareVersionText(gpu, L"31.0.25000.0", sameId));
    ok(CompareVersionText(gpu, L"31.0.21923.11000", sameId) == DriverOrder::Same,
       "same update on the same ID: order %d\n", (int)CompareVersionText(gpu, L"31.0.21923.11000", sameId));
    ok(CompareVersionText(gpu, L"31.0.12027.9001", subsysId) == DriverOrder::Newer,
       "older update on a hardware ID: order %d\n", (int)CompareVersionText(gpu, L"31.0.12027.9001", subsysId));
    ok(CompareVersionText(gpu, L"31.0.12027.9001") == DriverOrder::Newer,
       "update without IDs on a compatible-ID driver: order %d\n", (int)CompareVersionText(gpu, L"31.0.12027.9001"));

    gpu.Inf = L"basicdisplay.inf";
    gpu.Service = L"BasicDisplay";
    gpu.DriverVersion = L"10.0.26100.1";
    gpu.MatchingId = L"PCI\\CC_0300";
    ok(CompareVersionText(gpu, L"1.0.0.0", sameId) == DriverOrder::Newer,
       "vendor update over the class-code driver: order %d\n", (int)CompareVersionText(gpu, L"1.0.0.0", sameId));

    gpu.MatchingId = L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2";
    gpu.Inf = L"oem1.inf";
    gpu.Service = L"amdkmdag";
    gpu.DriverVersion = L"31.0.21923.11000";
    ok(CompareVersionText(gpu, L"31.0.30000.0", sameId) == DriverOrder::Older,
       "newer update on a compatible ID over a hardware-ID driver: order %d\n",
       (int)CompareVersionText(gpu, L"31.0.30000.0", sameId));
}

static void CheckCatalogSource()
{
    const wchar_t *nicIds[] = { L"PCI\\VEN_8086&DEV_15F3&SUBSYS_00008086&REV_03", L"PCI\\VEN_8086&DEV_15F3&SUBSYS_00008086" };
    DeviceInfo first = Device(L"PCI\\VEN_8086&DEV_15F3&SUBSYS_00008086&REV_03\\3&1D0E7AB&0&1", { nicIds[0], nicIds[1] }, {});
    DeviceInfo second = Device(L"PCI\\VEN_8086&DEV_15F3&SUBSYS_00008086&REV_03\\3&1D0E7AB&0&2", { nicIds[0], nicIds[1] }, {});
    DeviceInfo other = Device(L"PCI\\VEN_10EC&DEV_8168&SUBSYS_86771043&REV_15\\3&1D0E7AB&0&3",
                              { L"PCI\\VEN_10EC&DEV_8168&SUBSYS_86771043&REV_15" }, {});
    std::vector<HistoryEntry> history(1);

    history[0].Action = L"install";
    history[0].InstanceId = first.InstanceId;
    history[0].Inf = L"oem3.inf";
    history[0].HardwareId = L"pci\\ven_8086&dev_15f3&subsys_00008086";
    first.Inf = second.Inf = other.Inf = L"oem3.inf";
    ok(CatalogEntryInUse(first, history) == &history[0], "installed device: no catalog entry\n");
    ok(CatalogEntryInUse(second, history) == &history[0], "identical device the install also reached: no catalog entry\n");
    ok(CatalogEntryInUse(other, history) == NULL, "device without the installed hardware ID: catalog entry\n");
    second.Inf = L"oem4.inf";
    ok(CatalogEntryInUse(second, history) == NULL, "device on another INF: catalog entry\n");
    history[0].Result = ERROR_NO_MORE_ITEMS;
    ok(CatalogEntryInUse(first, history) == NULL, "failed install: catalog entry\n");
}

static void CheckCatalogTarget()
{
    DeviceInfo gpu = Device(L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2\\5&975E6B9D&0&00",
                            { L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2", L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002",
                              L"PCI\\VEN_1002&DEV_15D8&CC_030000", L"PCI\\VEN_1002&DEV_15D8&CC_0300" },
                            { L"PCI\\VEN_1002&DEV_15D8&REV_C2", L"PCI\\VEN_1002&DEV_15D8", L"PCI\\VEN_1002&CC_030000",
                              L"PCI\\VEN_1002&CC_0300", L"PCI\\VEN_1002", L"PCI\\CC_030000", L"PCI\\CC_0300" });
    DeviceInfo root = Device(L"ROOT\\DISPLAY\\0000", { L"ROOT\\BASICDISPLAY" }, { L"PCI\\CC_0300" });

    ok(WantsCatalogDriver(gpu), "GPU without a driver: not a catalog target\n");
    gpu.Inf = L"basicdisplay.inf";
    gpu.Service = L"BasicDisplay";
    gpu.MatchingId = L"PCI\\CC_0300";
    ok(!NeedsDriver(gpu), "GPU on the class-code driver: needs a driver\n");
    ok(GenericDriver(gpu), "GPU on the class-code driver: not generic\n");
    ok(WantsCatalogDriver(gpu), "GPU on the class-code driver: not a catalog target\n");
    gpu.Inf = L"oem7.inf";
    gpu.Service = L"amdkmdag";
    gpu.MatchingId = L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2";
    ok(!WantsCatalogDriver(gpu), "GPU on its vendor driver: catalog target\n");
    gpu.MatchingId = L"PCI\\VEN_1002&DEV_15D8";
    ok(WantsCatalogDriver(gpu), "GPU on a compatible-ID vendor driver: not a catalog target\n");
    root.Inf = L"basicdisplay.inf";
    root.Service = L"BasicDisplay";
    root.MatchingId = L"PCI\\CC_0300";
    ok(!WantsCatalogDriver(root), "root-enumerated device on a generic driver: catalog target\n");
    gpu.Inf = L"basicdisplay.inf";
    gpu.Service = L"BasicDisplay";
    gpu.MatchingId = L"PCI\\CC_0300";
    CheckQueries(gpu,
                 { L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2", L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002",
                   L"PCI\\VEN_1002&DEV_15D8&CC_030000", L"PCI\\VEN_1002&DEV_15D8&CC_0300",
                   L"PCI\\VEN_1002&DEV_15D8&REV_C2", L"PCI\\VEN_1002&DEV_15D8" },
                 false);
}

static void CheckInfClass(const char *klass, const char *guid, bool function)
{
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    char text[512];
    HANDLE file;
    DWORD written;
    int length;

    if (!GetTempPathW(ARRAYSIZE(directory), directory) || !GetTempFileNameW(directory, L"lnt", 0, path))
    {
        skip("no temporary INF for class %s\n", klass);
        return;
    }
    length = sprintf(text,
                     "[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=%s\r\nClassGuid=%s\r\n"
                     "ExtensionId={7C4BC2E8-56F6-4F2B-A2B9-6C1D9A20A41D}\r\nProvider=LiberNT\r\n"
                     "DriverVer=01/01/2026,1.0.0.0\r\n",
                     klass, guid);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "class %s: cannot write the INF (%lu)\n", klass, GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, text, (DWORD)length, &written, NULL);
    CloseHandle(file);
    ok(FunctionDriverInf(path) == function, "class %s: function driver %d, expected %d\n", klass,
       FunctionDriverInf(path), function);
    DeleteFileW(path);
}

static void CheckNullDriver(const wchar_t *inf, const wchar_t *service, bool expected)
{
    DeviceInfo device = Device(L"PCI\\VEN_1022&DEV_14EC&SUBSYS_14EC1022&REV_00\\4&6FF89C89&0&0042",
                               { L"PCI\\VEN_1022&DEV_14EC&SUBSYS_14EC1022&REV_00" }, {});

    device.Inf = inf;
    device.Service = service;
    ok(NullDriver(device) == expected, "inf '%ls', service '%ls': null driver %d, expected %d\n", inf, service,
       NullDriver(device), expected);
}

static void CheckInstallAllSelection()
{
    DeviceInfo generic = Device(L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2\\5&975E6B9D&0&00",
                                { L"PCI\\VEN_1002&DEV_15D8&SUBSYS_01231002&REV_C2" },
                                { L"PCI\\VEN_1002&DEV_15D8&REV_C2", L"PCI\\CC_0300" });
    std::vector<std::vector<DeviceInfo>> groups;

    generic.Inf = L"basicdisplay.inf";
    generic.Service = L"BasicDisplay";
    generic.MatchingId = L"PCI\\CC_0300";
    ok(GenericDriver(generic), "the test device is not on a generic driver\n");

    groups = MissingInstallAllGroups({ generic });
    ok(groups.empty(), "a working device on a generic driver is selected for /installall\n");

    groups = MissingInstallAllGroups({ generic }, true);
    ok(groups.size() == 1 && groups[0].size() == 1,
       "a working device on a generic driver is not selected for /installall /generic\n");

    groups = MissingGroups({ generic }, true, true);
    ok(groups.size() == 1 && groups[0].size() == 1,
       "the interactive generic selection dropped the device\n");

    generic.Problem = CM_PROB_FAILED_INSTALL;
    groups = MissingInstallAllGroups({ generic });
    ok(groups.size() == 1 && groups[0].size() == 1,
       "a device that needs a driver is not selected for /installall\n");
}

static void CheckInstalledSectionRanks()
{
    std::vector<DeviceInfo> devices;
    size_t checked = 0;

    ok(EnumerateDevices(devices) == ERROR_SUCCESS, "EnumerateDevices failed\n");
    for (const DeviceInfo &device : devices)
    {
        /* A device set up from the driver database names its decorated install section */
        if (!HasDriver(device) || device.InfSection.find(L'.') == std::wstring::npos ||
            _wcsnicmp(device.Inf.c_str(), L"oem", 3) == 0)
        {
            continue;
        }
        checked++;
        ok(InstalledPackageRank(device) != MAXDWORD, "%ls: %ls [%ls] has no rank\n", device.InstanceId.c_str(),
           device.Inf.c_str(), device.InfSection.c_str());
    }
    trace("%u device(s) on a decorated install section\n", (unsigned)checked);
}

static void CheckDriverlessFunctions()
{
    FunctionState before, after;

    before.Working = { L"FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003" };
    after.Working = { L"DSP_CTLR_DEV_7AD0&VEN_8086&DEV_0222&SUBSYS_72708086&REV_0011" };
    after.Driverless = { L"FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003" };
    ok(LeavesFunctionsDriverless(before, after), "a working function moved to another bus without a driver is not reported\n");
    ok(FunctionsSettled(before, after), "a function present without a driver is still awaited\n");

    after.Working = { L"FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003" };
    after.Driverless = { L"FUNC_02&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003" };
    ok(!LeavesFunctionsDriverless(before, after), "a new function without a driver next to the working one is reported\n");

    after.Working.clear();
    after.Driverless.clear();
    ok(!LeavesFunctionsDriverless(before, after), "a function that has not come back is reported\n");
    ok(!FunctionsSettled(before, after), "a function that has not come back is not awaited\n");

    before.Working.clear();
    after.Driverless = { L"FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003" };
    ok(!LeavesFunctionsDriverless(before, after), "a device that had no working function is reported\n");
    ok(FunctionKey(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0888\\5&9201675&0&0001") == L"FUNC_01&VEN_10EC&DEV_0888",
       "wrong function key\n");

    before.Working = { FunctionKey(L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0236&SUBSYS_103C85F4&REV_1000\\4&2135c508&0&0001"),
                       FunctionKey(L"HDAUDIO\\FUNC_01&VEN_8086&DEV_280F&SUBSYS_80860101&REV_1000\\4&2135c508&0&0201") };
    after.Working = { FunctionKey(L"INTELAUDIO\\FUNC_01&VEN_8086&DEV_280F&SUBSYS_80860101\\5&4bbaf51b&0&0201") };
    after.Driverless = { FunctionKey(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0236&SUBSYS_103C85F4\\5&4bbaf51b&0&0001") };
    ok(FunctionsSettled(before, after), "functions the new bus names without a revision are still awaited\n");
    ok(LeavesFunctionsDriverless(before, after), "a codec the new bus names without a revision is not reported\n");
    after.Driverless = { FunctionKey(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0236&SUBSYS_103C85F5\\5&4bbaf51b&0&0001") };
    ok(!LeavesFunctionsDriverless(before, after), "a codec of another subsystem is taken for the working one\n");
}

START_TEST(DeviceRules)
{
    CheckDriverlessFunctions();
    CheckInstalledSectionRanks();
    CheckNullDriver(L"oem27.inf", L"", true);
    CheckNullDriver(L"oem27.inf", L"amdgpio2", false);
    CheckNullDriver(L"", L"", false);
    CheckInfClass("System", "{4d36e97d-e325-11ce-bfc1-08002be10318}", true);
    CheckInfClass("Extension", "{e2f84ce7-8efa-411c-aa69-97454ca4cb57}", false);
    CheckInfClass("SoftwareComponent", "{5c4c3332-344d-483c-8739-259e934c9cc8}", false);

    CheckQueries(Device(L"ACPI\\VEN_PNP&DEV_0C14\\0", { L"ACPI\\VEN_PNP&DEV_0C14", L"ACPI\\PNP0C14", L"*PNP0C14" }, {}),
                 {}, false);
    CheckQueries(Device(L"ACPI\\ACPI0010\\2&CCB86D17&0", { L"ACPI\\VEN_ACPI&DEV_0010", L"ACPI\\ACPI0010", L"*ACPI0010" },
                        {}),
                 {}, false);
    CheckQueries(Device(L"ACPI\\QEMU0002\\2&CCB86D17&0", { L"ACPI\\VEN_QEMU&DEV_0002", L"ACPI\\QEMU0002", L"*QEMU0002" },
                        {}),
                 { L"ACPI\\VEN_QEMU&DEV_0002", L"ACPI\\QEMU0002" }, true);
    CheckQueries(Device(L"ACPI\\BCM2849\\0", { L"ACPI\\VEN_BCM&DEV_2849", L"ACPI\\BCM2849", L"*BCM2849" }, {}),
                 { L"ACPI\\VEN_BCM&DEV_2849", L"ACPI\\BCM2849" }, true);
    CheckQueries(Device(L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086&REV_03\\3&11583659&0&10",
                        { L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086&REV_03", L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086",
                          L"PCI\\VEN_8086&DEV_3185&CC_030000", L"PCI\\VEN_8086&DEV_3185&CC_0300" },
                        { L"PCI\\VEN_8086&DEV_3185&REV_03", L"PCI\\VEN_8086&DEV_3185", L"PCI\\VEN_8086&CC_030000",
                          L"PCI\\VEN_8086&CC_0300", L"PCI\\VEN_8086", L"PCI\\CC_030000", L"PCI\\CC_0300" }),
                 { L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086&REV_03", L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086",
                   L"PCI\\VEN_8086&DEV_3185&CC_030000", L"PCI\\VEN_8086&DEV_3185&CC_0300",
                   L"PCI\\VEN_8086&DEV_3185&REV_03", L"PCI\\VEN_8086&DEV_3185", L"PCI\\VEN_8086&CC_030000",
                   L"PCI\\VEN_8086&CC_0300" },
                 true);
    CheckQueries(Device(L"ROOT\\SYSTEM\\0000", { L"ROOT\\SWENUM" }, {}), {}, false);
    {
        DeviceInfo inbox = Device(L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4&REV_00\\3&11583659&0&38",
                                  { L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4&REV_00", L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4",
                                    L"PCI\\VEN_1AF4&DEV_1000&CC_020000", L"PCI\\VEN_1AF4&DEV_1000&CC_0200" },
                                  { L"PCI\\VEN_1AF4&DEV_1000&REV_00", L"PCI\\VEN_1AF4&DEV_1000", L"PCI\\VEN_1AF4&CC_020000",
                                    L"PCI\\VEN_1AF4&CC_0200", L"PCI\\VEN_1AF4", L"PCI\\CC_020000", L"PCI\\CC_0200" });

        inbox.Inf = L"netkvm.inf";
        inbox.Service = L"netkvm";
        inbox.MatchingId = L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4&REV_00";
        CheckQueries(inbox,
                     { L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4&REV_00", L"PCI\\VEN_1AF4&DEV_1000&SUBSYS_00011AF4",
                       L"PCI\\VEN_1AF4&DEV_1000&CC_020000", L"PCI\\VEN_1AF4&DEV_1000&CC_0200" },
                     false);
    }
    {
        DeviceInfo debugger = Device(L"PCI\\VEN_8086&DEV_10D3&SUBSYS_00008086&REV_00\\3&A5C7842&0&08",
                                     { L"PCI\\VEN_8086&DEV_10D3&SUBSYS_00008086&REV_00", L"PCI\\VEN_8086&DEV_10D3&SUBSYS_00008086",
                                       L"PCI\\VEN_8086&DEV_10D3&CC_020000", L"PCI\\VEN_8086&DEV_10D3&CC_0200" },
                                     { L"PCI\\VEN_8086&DEV_10D3&REV_00", L"PCI\\VEN_8086&DEV_10D3", L"PCI\\VEN_8086&CC_020000",
                                       L"PCI\\VEN_8086&CC_0200", L"PCI\\VEN_8086", L"PCI\\CC_020000", L"PCI\\CC_0200" });

        debugger.Problem = CM_PROB_USED_BY_DEBUGGER;
        CheckQueries(debugger,
                     { L"PCI\\VEN_8086&DEV_10D3&SUBSYS_00008086&REV_00", L"PCI\\VEN_8086&DEV_10D3&SUBSYS_00008086",
                       L"PCI\\VEN_8086&DEV_10D3&CC_020000", L"PCI\\VEN_8086&DEV_10D3&CC_0200",
                       L"PCI\\VEN_8086&DEV_10D3&REV_00", L"PCI\\VEN_8086&DEV_10D3", L"PCI\\VEN_8086&CC_020000",
                       L"PCI\\VEN_8086&CC_0200" },
                     false);
    }

    CheckVersion(L"10.1.13.2", L"10.1.13.3", DriverOrder::Newer);
    CheckVersion(L"10.1.13.2", L"10.1.13.2", DriverOrder::Same);
    CheckVersion(L"10.1.13.2", L"9.18.0.0", DriverOrder::Older);
    CheckVersion(L"31.0.101.2140", L"32.0.101.2140", DriverOrder::Newer);
    CheckVersion(L"65535.0.0.0", L"1.0.0.0", DriverOrder::Older);
    CheckVersion(L"1.65535.0.0", L"2.0.0.0", DriverOrder::Newer);
    CheckOfferedRank();
    CheckPublishedBeforeInstalledDriver();
    CheckCatalogSource();
    CheckCatalogTarget();
    CheckInstallAllSelection();
}
