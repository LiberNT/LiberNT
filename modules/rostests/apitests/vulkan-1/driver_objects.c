/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The Vulkan loader leaves the instance and physical device objects of a driver alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <sddl.h>
#include <stdio.h>
#include <wine/vulkan.h>
#include <wine/test.h>
#include "driver_objects.h"

#define VK_FUNCS \
    X(vkGetInstanceProcAddr) X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) \
    X(vkEnumeratePhysicalDeviceGroups) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkDestroyDevice)

#define X(name) static PFN_##name p##name;
VK_FUNCS
#undef X

static DRIVER_STATE *Driver;

static void CheckObjects(const char *When)
{
    ok(Driver->Calls != 0, "%s: the driver was not called\n", When);
    ok(Driver->Overwritten == 0, "%s: %lu of %lu calls got an overwritten object, %s first\n", When,
       Driver->Overwritten, Driver->Calls, Driver->FirstOverwritten);
    Driver->Calls = Driver->Overwritten = 0;
}

static void CheckInstance(VkInstance Instance, ULONG Index)
{
    VkPhysicalDeviceGroupProperties Group = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GROUP_PROPERTIES };
    VkPhysicalDevice First[DEVICES_PER_INSTANCE] = { 0 }, Again[DEVICES_PER_INSTANCE] = { 0 };
    PFN_vkGetPhysicalDeviceProperties GetProperties;
    VkDeviceCreateInfo DeviceInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkPhysicalDeviceProperties Properties;
    uint32_t Count, i;
    VkDevice Created;
    VkResult Result;

    Count = 0;
    Result = pvkEnumeratePhysicalDevices(Instance, &Count, NULL);
    ok(Result == VK_SUCCESS && Count == DEVICES_PER_INSTANCE, "instance %lu: result %d, %u devices\n", Index, Result, Count);
    Count = DEVICES_PER_INSTANCE;
    Result = pvkEnumeratePhysicalDevices(Instance, &Count, First);
    ok(Result == VK_SUCCESS && Count == DEVICES_PER_INSTANCE, "instance %lu: result %d, %u devices\n", Index, Result, Count);
    Count = DEVICES_PER_INSTANCE;
    Result = pvkEnumeratePhysicalDevices(Instance, &Count, Again);
    ok(Result == VK_SUCCESS && Count == DEVICES_PER_INSTANCE, "instance %lu: result %d, %u devices\n", Index, Result, Count);
    ok(!memcmp(First, Again, sizeof(First)), "instance %lu: the devices changed\n", Index);

    GetProperties = (PFN_vkGetPhysicalDeviceProperties)pvkGetInstanceProcAddr(Instance, "vkGetPhysicalDeviceProperties");
    ok(GetProperties != NULL, "instance %lu: no vkGetPhysicalDeviceProperties\n", Index);
    for (i = 0; i < DEVICES_PER_INSTANCE && First[i] && GetProperties; i++)
    {
        const ULONG Expected = Index * DEVICES_PER_INSTANCE + i;

        pvkGetPhysicalDeviceProperties(First[i], &Properties);
        ok(Properties.deviceID == Expected, "device %lu: exported function reached %u\n", Expected, Properties.deviceID);
        GetProperties(First[i], &Properties);
        ok(Properties.deviceID == Expected, "device %lu: queried function reached %u\n", Expected, Properties.deviceID);
        Count = 7;
        pvkGetPhysicalDeviceQueueFamilyProperties(First[i], &Count, NULL);
        ok(Count == 0, "device %lu: %u queue families\n", Expected, Count);
        Count = 7;
        Result = pvkEnumerateDeviceExtensionProperties(First[i], NULL, &Count, NULL);
        ok(Result == VK_SUCCESS && Count == 0, "device %lu: result %d, %u extensions\n", Expected, Result, Count);

        Created = VK_NULL_HANDLE;
        Result = pvkCreateDevice(First[i], &DeviceInfo, NULL, &Created);
        ok(Result == VK_SUCCESS && Created, "device %lu: vkCreateDevice %d\n", Expected, Result);
        if (Result != VK_SUCCESS)
            continue;
        ok(Driver->DevicePhysicalIndex == Expected, "device %lu: created on %lu\n", Expected, Driver->DevicePhysicalIndex);
        pvkDestroyDevice(Created, NULL);
        ok(!Driver->DeviceAlive, "device %lu: not destroyed\n", Expected);
    }

    Count = 1;
    Result = pvkEnumeratePhysicalDeviceGroups(Instance, &Count, &Group);
    ok(Result == VK_SUCCESS && Count == 1, "instance %lu: result %d, %u groups\n", Index, Result, Count);
    ok(Group.physicalDeviceCount == DEVICES_PER_INSTANCE, "instance %lu: %u devices in the group\n", Index,
       Group.physicalDeviceCount);
    for (i = 0; i < DEVICES_PER_INSTANCE && i < Group.physicalDeviceCount; i++)
        ok(Group.physicalDevices[i] == First[i], "instance %lu: group device %u is another one\n", Index, i);
    CheckObjects("after using an instance");
}

static void TestLoader(const char *DriverPath)
{
    VkApplicationInfo Application = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo Info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkInstance Created[INSTANCE_COUNT] = { 0 };
    HMODULE Loader = LoadLibraryA("vulkan-1.dll"), Module = NULL;
    VkResult Result;
    ULONG i;

    ok(Loader != NULL, "No Vulkan loader, error %lu\n", GetLastError());
    if (!Loader)
        return;
#define X(name) p##name = (PFN_##name)GetProcAddress(Loader, #name); ok(p##name != NULL, "no %s\n", #name); if (!p##name) return;
    VK_FUNCS
#undef X

    Application.apiVersion = VK_API_VERSION_1_1;
    Info.pApplicationInfo = &Application;
    for (i = 0; i < INSTANCE_COUNT; i++)
    {
        Result = pvkCreateInstance(&Info, NULL, &Created[i]);
        ok(Result == VK_SUCCESS, "instance %lu: vkCreateInstance %d\n", i, Result);
        if (Result != VK_SUCCESS)
            return;
        if (!Driver)
        {
            /* The loader may unload the driver with its last instance. */
            ok(GetModuleHandleExA(0, DriverPath, &Module), "Created by another driver\n");
            Driver = Module ? (DRIVER_STATE *)GetProcAddress(Module, "DriverState") : NULL;
            if (!Driver)
                return;
        }
        ok(Driver->InstanceAlive[i], "instance %lu: not created\n", i);
    }
    for (i = 0; i < INSTANCE_COUNT; i++)
        CheckInstance(Created[i], i);

    pvkDestroyInstance(Created[0], NULL);
    ok(!Driver->InstanceAlive[0], "The first instance was not destroyed\n");
    CheckInstance(Created[1], 1);

    /* The driver hands out the object of the destroyed instance again. */
    Result = pvkCreateInstance(&Info, NULL, &Created[0]);
    ok(Result == VK_SUCCESS && Driver->InstanceAlive[0], "vkCreateInstance %d\n", Result);
    if (Result == VK_SUCCESS)
    {
        CheckInstance(Created[0], 0);
        pvkDestroyInstance(Created[0], NULL);
    }
    CheckInstance(Created[1], 1);
    pvkDestroyInstance(Created[1], NULL);
    ok(!Driver->InstanceAlive[1], "The second instance was not destroyed\n");
    CheckObjects("after destroying both instances");
    FreeLibrary(Module);
}

static BOOL WriteWholeFile(const char *Path, const void *Data, DWORD Size)
{
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static BOOL WriteDriver(const char *Path)
{
    HRSRC Resource = FindResourceA(NULL, "DRIVER", (LPCSTR)RT_RCDATA);

    return Resource && WriteWholeFile(Path, LockResource(LoadResource(NULL, Resource)), SizeofResource(NULL, Resource));
}

static BOOL WriteManifest(const char *Driver, const char *Path)
{
    char Text[2 * MAX_PATH + 128];
    int Length = sprintf(Text, "{ \"file_format_version\": \"1.0.0\", \"ICD\": { \"library_path\": \"");

    for (; *Driver; Driver++)
    {
        if (*Driver == '\\')
            Text[Length++] = '\\';
        Text[Length++] = *Driver;
    }
    Length += sprintf(Text + Length, "\", \"api_version\": \"1.1.0\" } }");
    return WriteWholeFile(Path, Text, Length);
}

/* A loader may ignore the driver list of the environment in an elevated process. */
static HANDLE MediumIntegrityToken(void)
{
    TOKEN_MANDATORY_LABEL Label = { { 0 } };
    HANDLE Token, Medium = NULL;
    BOOL Ok;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ASSIGN_PRIMARY, &Token))
        return NULL;
    Ok = DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Medium);
    CloseHandle(Token);
    if (!Ok || !ConvertStringSidToSidA("S-1-16-8192", &Label.Label.Sid))
        return NULL;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Ok = SetTokenInformation(Medium, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(Label.Label.Sid));
    LocalFree(Label.Label.Sid);
    if (Ok)
        return Medium;
    CloseHandle(Medium);
    return NULL;
}

START_TEST(driver_objects)
{
    char Program[MAX_PATH], Folder[MAX_PATH], Manifest[MAX_PATH + 16], DriverPath[MAX_PATH + 16], Command[2 * MAX_PATH + 48], **Arguments;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Token;
    BOOL Ok;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        TestLoader(Arguments[3]);
        return;
    }

    GetModuleFileNameA(NULL, Program, ARRAYSIZE(Program));
    GetTempPathA(ARRAYSIZE(Folder), Folder);
    sprintf(Manifest, "%svkd%lx.json", Folder, GetCurrentProcessId());
    sprintf(DriverPath, "%svkd%lx.dll", Folder, GetCurrentProcessId());
    ok(WriteDriver(DriverPath), "The driver was not written, error %lu\n", GetLastError());
    ok(WriteManifest(DriverPath, Manifest), "The manifest was not written, error %lu\n", GetLastError());
    SetEnvironmentVariableA("VK_DRIVER_FILES", Manifest);

    Token = MediumIntegrityToken();
    ok(Token != NULL, "No medium integrity token, error %lu\n", GetLastError());
    sprintf(Command, "\"%s\" driver_objects child \"%s\"", Program, DriverPath);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    fflush(stdout);
    Ok = Token && CreateProcessAsUserA(Token, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ok, "The driver process did not start, error %lu\n", GetLastError());
    if (Ok)
    {
        wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Token);
    SetEnvironmentVariableA("VK_DRIVER_FILES", NULL);
    ok(DeleteFileA(DriverPath), "The driver was not deleted, error %lu\n", GetLastError());
    ok(DeleteFileA(Manifest), "The manifest was not deleted, error %lu\n", GetLastError());
}
