/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when the firewall asks about a listening program and which rules the answer creates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>

#include "mpssvc_policy.h"

#define TEST_KEY L"Software\\LiberNT\\MpsNotifyTest"
#define TEST_APP L"C:\\Tools\\server.exe"

static void SetNumber(HKEY Key, PCWSTR Profile, PCWSTR Name, DWORD Value)
{
    LONG Error = RegSetKeyValueW(Key, Profile, Name, REG_DWORD, &Value, sizeof(Value));

    ok(Error == ERROR_SUCCESS, "RegSetKeyValueW(%ls) failed: %ld\n", Name, Error);
}

static void SetRule(HKEY Key, PCWSTR Name, PCWSTR Text)
{
    LONG Error = RegSetKeyValueW(Key, L"FirewallRules", Name, REG_SZ, Text,
                                 (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));

    ok(Error == ERROR_SUCCESS, "RegSetKeyValueW(%ls) failed: %ld\n", Name, Error);
}

static void TestPrompt(HKEY Key)
{
    ULONG Both = MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC;
    ULONG Mask;

    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == MPS_PROFILE_PUBLIC, "defaults: got %lu\n", Mask);
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, Both);
    ok(Mask == Both, "two networks: got %lu\n", Mask);

    SetNumber(Key, L"PublicProfile", L"EnableFirewall", 0);
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, Both);
    ok(Mask == MPS_PROFILE_PRIVATE, "firewall off: got %lu\n", Mask);
    SetNumber(Key, L"PublicProfile", L"EnableFirewall", 1);

    SetNumber(Key, L"PublicProfile", L"DisableNotifications", 1);
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == 0, "notifications off: got %lu\n", Mask);
    SetNumber(Key, L"PublicProfile", L"DisableNotifications", 0);

    SetNumber(Key, L"PublicProfile", L"DefaultInboundAction", 0);
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == 0, "inbound allowed by default: got %lu\n", Mask);
    SetNumber(Key, L"PublicProfile", L"DefaultInboundAction", 1);

    SetNumber(Key, L"PublicProfile", L"DoNotAllowExceptions", 1);
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == 0, "everything blocked: got %lu\n", Mask);
    SetNumber(Key, L"PublicProfile", L"DoNotAllowExceptions", 0);

    SetRule(Key, L"other", L"v2.31|Action=Allow|Active=TRUE|Dir=In|App=C:\\Tools\\other.exe|");
    SetRule(Key, L"outbound", L"v2.31|Action=Block|Active=TRUE|Dir=Out|App=" TEST_APP L"|");
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == MPS_PROFILE_PUBLIC, "unrelated rules: got %lu\n", Mask);

    SetRule(Key, L"mine", L"v2.31|Action=Block|Active=TRUE|Dir=In|App=c:\\tools\\SERVER.exe|");
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == 0, "inbound rule present: got %lu\n", Mask);

    SetRule(Key, L"mine", L"v2.31|Action=Allow|Active=TRUE|Dir=In|App=%SystemDrive%\\Tools\\server.exe|");
    Mask = MpsGetNotificationProfiles(Key, TEST_APP, MPS_PROFILE_PUBLIC);
    ok(Mask == 0, "rule with a variable: got %lu\n", Mask);
}

static void TestAnswer(void)
{
    static const struct
    {
        DWORD Answer;
        BOOL Administrator;
        ULONG Allow, Block;
    } Cases[] =
    {
        { MPS_PROMPT_ALLOW | MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, TRUE, 6, 1 },
        { MPS_PROMPT_ALLOW | MPS_PROFILE_PRIVATE, TRUE, 2, 5 },
        { MPS_PROMPT_ALLOW | 7, TRUE, 7, 0 },
        { MPS_PROMPT_ALLOW, TRUE, 0, 7 },
        { MPS_PROMPT_ALLOW | 7, FALSE, 0, 7 },
        { MPS_PROMPT_BLOCK, TRUE, 0, 7 },
        { 0, TRUE, 0, 0 },
        { 1, TRUE, 0, 0 },
        { 0xc0000005, TRUE, 0, 0 },
    };
    ULONG Index, Allow, Block;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Allow = Block = 0xcc;
        MpsGetAnswerProfiles(Cases[Index].Answer, Cases[Index].Administrator, &Allow, &Block);
        ok(Allow == Cases[Index].Allow, "case %lu: allow %lu\n", Index, Allow);
        ok(Block == Cases[Index].Block, "case %lu: block %lu\n", Index, Block);
    }
}

static void TestInterfaces(void)
{
    static const MPS_INTERFACES Interfaces =
    {
        3,
        { { MPS_PROFILE_PRIVATE, 5 }, { MPS_PROFILE_PUBLIC, 7 }, { MPS_PROFILE_PRIVATE, 9 } }
    };
    ULONG Indexes[MPS_MAX_INTERFACES];
    BOOL Restrict;
    ULONG Count;

    Count = MpsSelectInterfaces(MPS_PROFILE_PRIVATE, MPS_PROFILE_PRIVATE, &Interfaces, Indexes, &Restrict);
    ok(!Restrict && !Count, "one active profile: restrict %d, count %lu\n", Restrict, Count);
    Count = MpsSelectInterfaces(7, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, &Interfaces, Indexes, &Restrict);
    ok(!Restrict && !Count, "rule for all profiles: restrict %d, count %lu\n", Restrict, Count);
    Count = MpsSelectInterfaces(MPS_PROFILE_PRIVATE, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, &Interfaces,
                                Indexes, &Restrict);
    ok(Restrict && Count == 2 && Indexes[0] == 5 && Indexes[1] == 9, "private rule: restrict %d, count %lu\n",
       Restrict, Count);
    Count = MpsSelectInterfaces(MPS_PROFILE_PUBLIC, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, &Interfaces,
                                Indexes, &Restrict);
    ok(Restrict && Count == 1 && Indexes[0] == 7, "public rule: restrict %d, count %lu\n", Restrict, Count);
    Count = MpsSelectInterfaces(MPS_PROFILE_DOMAIN, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, &Interfaces,
                                Indexes, &Restrict);
    ok(Restrict && !Count, "domain rule: restrict %d, count %lu\n", Restrict, Count);
    Count = MpsSelectInterfaces(MPS_PROFILE_PRIVATE, MPS_PROFILE_PRIVATE | MPS_PROFILE_PUBLIC, NULL, Indexes,
                                &Restrict);
    ok(Restrict && !Count, "unknown interfaces: restrict %d, count %lu\n", Restrict, Count);
}

START_TEST(mpssvc_notify)
{
    TestInterfaces();
    HKEY Key;
    LONG Error;

    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    TestPrompt(Key);
    TestAnswer();

    RegCloseKey(Key);
    RegDeleteTreeW(HKEY_CURRENT_USER, TEST_KEY);
}
