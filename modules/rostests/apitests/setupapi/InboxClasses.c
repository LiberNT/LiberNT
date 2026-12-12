/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Device setup classes present on a fresh system before any device of the class is installed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const struct
{
    const GUID *ClassGuid;
    PCWSTR ClassName;
    BOOL NoInstaller;
} InboxClasses[] =
{
    { &GUID_DEVCLASS_BATTERY, L"Battery", TRUE },
    { &GUID_DEVCLASS_BLUETOOTH, L"Bluetooth", FALSE },
    { &GUID_DEVCLASS_COMPUTER, L"Computer", FALSE },
    { &GUID_DEVCLASS_LEGACYDRIVER, L"LegacyDriver", FALSE },
    { &GUID_DEVCLASS_MONITOR, L"Monitor", FALSE },
    { &GUID_DEVCLASS_PORTS, L"Ports", FALSE },
    { &GUID_DEVCLASS_UNKNOWN, L"Unknown", FALSE },
};

static const struct
{
    PCWSTR ClassGuid;
    PCWSTR ClassName;
    PCWSTR Description;
} DeviceManagerClasses[] =
{
    { L"{5175d334-c371-4806-b3ba-71fd53c9258d}", L"Sensor", L"Sensors" },
    { L"{ca3e7ab9-b4c3-4ae6-8251-579ef933890f}", L"Camera", L"Cameras" },
    { L"{d94ee5d8-d189-4994-83d2-f68d7d41b0e6}", L"SecurityDevices", L"Security devices" },
    { L"{53d29ef7-377c-4d14-864b-eb3a85769359}", L"Biometric", L"Biometric devices" },
    { L"{62f9c741-b25a-46ce-b54c-9bccce08b6f2}", L"SoftwareDevice", L"Software devices" },
    { L"{e6f1aa1c-7f3b-4473-b2e8-c97d8ac71d53}", L"UCM", L"USB Connector Managers" },
    { L"{f01a9d53-3ff6-48d2-9f97-c8a7004be10c}", L"ComputeAccelerator", L"Neural processors" },
    { L"{5099944a-f6b9-4057-a056-8c550228544c}", L"Memory", L"Memory devices" },
    { L"{4d36e971-e325-11ce-bfc1-08002be10318}", L"MultiFunction", L"Multifunction adapters" },
    { L"{4d36e96d-e325-11ce-bfc1-08002be10318}", L"Modem", L"Modems" },
    { L"{6bdd1fc5-810f-11d0-bec7-08002be2092f}", L"Infrared", L"Infrared devices" },
    { L"{990a2bd7-e738-46c7-b26f-1cf8fb9f1391}", L"SmartCard", L"Smart cards" },
    { L"{db4f6ddd-9c0e-45e4-9597-78dbbad0f412}", L"SmartCardFilter", L"Smart card filters" },
    { L"{5630831c-06c9-4856-b327-f5d32586e060}", L"Proximity", L"Proximity devices" },
    { L"{50906cb8-ba12-11d1-bf5d-0000f805f530}", L"MultiPortSerial", L"Multi-port serial adapters" },
    { L"{4d36e977-e325-11ce-bfc1-08002be10318}", L"PCMCIA", L"PCMCIA adapters" },
    { L"{6bdd1fc1-810f-11d0-bec7-08002be2092f}", L"1394", L"IEEE 1394 host controllers" },
    { L"{d48179be-ec20-11d1-b6b8-00c04fa372a7}", L"SBP2", L"SBP2 IEEE 1394 devices" },
    { L"{7ebefbc0-3200-11d2-b4c2-00a0c9697d07}", L"61883", L"61883 devices" },
    { L"{c06ff265-ae09-48f0-812c-16753d7cba83}", L"AVC", L"Audio/video control devices" },
    { L"{4d36e970-e325-11ce-bfc1-08002be10318}", L"MTD", L"Memory technology devices" },
    { L"{5989fce8-9cd0-467d-8a6a-5419e31529d4}", L"AudioProcessingObject", L"Audio Processing Objects (APOs)" },
    { L"{d612553d-06b1-49ca-8938-e39ef80eb16f}", L"Holographic", L"Mixed Reality devices" },
    { L"{75416e63-5912-4dfa-ae8f-3efaccaffb14}", L"NvmeDisk", L"NVMe disk drives" },
    { L"{ce5939ae-ebde-11d0-b181-0000f8753ec4}", L"MediumChanger", L"Medium Changer devices" },
    { L"{48721b56-6795-11d2-b1a8-0080c72e74a2}", L"Dot4", L"IEEE 1284.4 devices" },
    { L"{49ce6ac8-6f86-11d2-b1e5-0080c72e74a2}", L"Dot4Print", L"IEEE 1284.4 compatible printers" },
    { L"{25dbce51-6c8f-4a72-8a6d-b54c2b4fc835}", L"WCEUSBS", L"Mobile devices" },
    { L"{533c5b84-ec70-11d2-9505-00c04f79deaf}", L"VolumeSnapshot", L"Storage volume shadow copies" },
};

static void
TestDeviceManagerClasses(void)
{
    WCHAR ClassName[MAX_CLASS_NAME_LEN];
    WCHAR Description[LINE_LEN];
    DWORD RequiredSize;
    GUID ClassGuid;
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(DeviceManagerClasses); Index++)
    {
        ok_hr(CLSIDFromString(DeviceManagerClasses[Index].ClassGuid, &ClassGuid), S_OK);

        ClassName[0] = UNICODE_NULL;
        Result = SetupDiClassNameFromGuidW(&ClassGuid, ClassName, ARRAYSIZE(ClassName), NULL);
        ok(Result, "%S: SetupDiClassNameFromGuidW failed: %lu\n", DeviceManagerClasses[Index].ClassName, GetLastError());
        ok(Result && !wcscmp(ClassName, DeviceManagerClasses[Index].ClassName), "Expected class name %S, got %S\n",
           DeviceManagerClasses[Index].ClassName, ClassName);

        Description[0] = UNICODE_NULL;
        RequiredSize = 0;
        Result = SetupDiGetClassDescriptionW(&ClassGuid, Description, ARRAYSIZE(Description), &RequiredSize);
        ok(Result, "%S: SetupDiGetClassDescriptionW failed: %lu\n", DeviceManagerClasses[Index].ClassName,
           GetLastError());
        ok(Result && !wcscmp(Description, DeviceManagerClasses[Index].Description),
           "%S: expected description %S, got %S\n", DeviceManagerClasses[Index].ClassName,
           DeviceManagerClasses[Index].Description, Description);
    }
}

START_TEST(InboxClasses)
{
    WCHAR ClassName[MAX_CLASS_NAME_LEN];
    DWORD RequiredSize;
    HKEY ClassKey;
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(InboxClasses); Index++)
    {
        ClassName[0] = UNICODE_NULL;
        RequiredSize = 0;
        Result = SetupDiClassNameFromGuidW(InboxClasses[Index].ClassGuid, ClassName, ARRAYSIZE(ClassName),
                                           &RequiredSize);
        ok(Result, "%S: SetupDiClassNameFromGuidW failed: %lu\n", InboxClasses[Index].ClassName, GetLastError());
        ok(Result && !wcscmp(ClassName, InboxClasses[Index].ClassName), "Expected class name %S, got %S\n",
           InboxClasses[Index].ClassName, ClassName);
        ok(!Result || RequiredSize == wcslen(InboxClasses[Index].ClassName) + 1, "%S: required size %lu\n",
           InboxClasses[Index].ClassName, RequiredSize);

        ClassKey = SetupDiOpenClassRegKey(InboxClasses[Index].ClassGuid, KEY_QUERY_VALUE);
        ok(ClassKey != INVALID_HANDLE_VALUE, "%S: SetupDiOpenClassRegKey failed: %lu\n", InboxClasses[Index].ClassName,
           GetLastError());
        if (ClassKey != INVALID_HANDLE_VALUE)
        {
            if (InboxClasses[Index].NoInstaller)
            {
                ok_long(RegQueryValueExW(ClassKey, L"Installer32", NULL, NULL, NULL, NULL), ERROR_FILE_NOT_FOUND);
            }
            RegCloseKey(ClassKey);
        }
    }

    TestDeviceManagerClasses();
}
