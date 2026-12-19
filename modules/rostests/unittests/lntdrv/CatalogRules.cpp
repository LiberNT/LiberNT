/*
 * PROJECT:     LiberNT Driver Installer - Unit-tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the catalog search page parser and cache, the search terms, the hardware-id filter, the search
 *              throttle wait and the offered version
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include "catalog.hpp"
#include "devices.hpp"
#include "text.hpp"

#include <setupapi.h>

using namespace lntdrv;

static const char ResultsPage[] =
    "<table id=\"ctl00_catalogBody_updateMatches\">"
    "<tr id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_R1\">"
    "<td id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_C1_R1\"><a>INTEL - System - 10.1.13.2</a></td>"
    "<td id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_C2_R1\">Windows 10 and later drivers</td>"
    "<td id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_C3_R1\">Drivers (Other Hardware)</td>"
    "<td id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_C4_R1\">7/17/1968</td>"
    "<td id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_C5_R1\">n/a</td>"
    "<td><span id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_size\">23 KB</span>"
    "<span id=\"d4bd3c82-d543-40b2-9272-bea87f18c8a0_originalSize\">23552</span></td>"
    "</tr></table>";
static const char NoResultPage[] = "<div id=\"ctl00_catalogBody_noResultText\">We did not find any results</div>";
static const char ThrottledPage[] =
    "<div id=\"ctl00_catalogBody_searchThrottled\" class=\"noResultsSpacing\" role=\"status\">"
    "<span>Too many search requests. Please wait a few minutes and try again.</span></div>";
static const char OtherPage[] = "<html><body>Service unavailable</body></html>";

static void CheckParser()
{
    std::vector<CatalogUpdate> updates;
    size_t rows = 99;
    DWORD error;

    error = ParseResults(ResultsPage, L"PCI\\VEN_8086&DEV_31D4", updates, rows);
    ok(error == ERROR_SUCCESS, "results page: error 0x%lx\n", error);
    ok(rows == 1 && updates.size() == 1, "results page: %u rows, %u updates\n", (unsigned)rows, (unsigned)updates.size());
    if (updates.size() == 1)
    {
        ok(updates[0].Id == L"d4bd3c82-d543-40b2-9272-bea87f18c8a0", "results page: id '%ls'\n", updates[0].Id.c_str());
        ok(updates[0].Title == L"INTEL - System - 10.1.13.2", "results page: title '%ls'\n", updates[0].Title.c_str());
        ok(updates[0].Version == L"n/a", "results page: version '%ls'\n", updates[0].Version.c_str());
        ok(updates[0].Bytes == 23552, "results page: %I64u bytes\n", updates[0].Bytes);
    }

    updates.clear();
    error = ParseResults(NoResultPage, L"PCI\\VEN_8086&DEV_31D5", updates, rows);
    ok(error == ERROR_SUCCESS && rows == 0 && updates.empty(), "no-result page: error 0x%lx, %u rows\n", error,
       (unsigned)rows);

    error = ParseResults(ThrottledPage, L"PCI\\VEN_8086&DEV_31D5", updates, rows);
    ok(error == ERROR_LNTDRV_CATALOG_THROTTLED && updates.empty(), "throttled page: error 0x%lx\n", error);

    error = ParseResults(OtherPage, L"PCI\\VEN_8086&DEV_31D5", updates, rows);
    ok(error == ERROR_LNTDRV_CATALOG_FORMAT, "other page: error 0x%lx\n", error);
}

static void CheckThrottle()
{
    const ULONGLONG Start = 1000000;

    ok(ThrottleDelay(0, Start) == 30000, "unknown window: delay %I64u\n", ThrottleDelay(0, Start));
    ok(ThrottleDelay(Start, Start + 5000) == 305000, "window 5 s old: delay %I64u\n", ThrottleDelay(Start, Start + 5000));
    ok(ThrottleDelay(Start, Start + 309999) == 1, "window ending: delay %I64u\n", ThrottleDelay(Start, Start + 309999));
    ok(ThrottleDelay(Start, Start + 310000) == 30000, "window over: delay %I64u\n", ThrottleDelay(Start, Start + 310000));

    ok(ThrottleWindowStart(0, Start) == Start, "first search starts the window\n");
    ok(ThrottleWindowStart(Start, Start + 299999) == Start, "search inside the window keeps its start\n");
    ok(ThrottleWindowStart(Start, Start + 300000) == Start + 300000, "first search after the window starts a new one\n");

    {
        ULONGLONG lowest = 10000, highest = 0;

        for (ULONGLONG seed = 0; seed < 64; seed++)
        {
            ULONGLONG jitter = ThrottleJitter(Start + seed);

            lowest = jitter < lowest ? jitter : lowest;
            highest = jitter > highest ? jitter : highest;
        }
        ok(highest < 10000, "retry spread reaches %I64u ms\n", highest);
        ok(highest - lowest >= 5000, "retries spread over only %I64u ms\n", highest - lowest);
    }
}

static void CheckSearchCache()
{
    const ULONGLONG Saved = 133000000000000000ULL, Day = 24ULL * 60 * 60 * 10000000;
    std::vector<CatalogUpdate> rows(2), loaded;
    std::wstring text;
    bool last = false;

    rows[0].Id = L"d4bd3c82-d543-40b2-9272-bea87f18c8a0";
    rows[0].Title = L"INTEL - System - 10.1.13.2";
    rows[0].Products = L"Windows 10 and later drivers";
    rows[0].Classification = L"Drivers (Other Hardware)";
    rows[0].LastUpdated = L"7/17/1968";
    rows[0].Version = L"n/a";
    rows[0].Size = L"23 KB";
    rows[0].Bytes = 23552;
    rows[1].Id = L"5bb315b6-e183-43e1-a94f-796aac8e4b7e";
    rows[1].Title = L"Intel Net Driver Update (12.19.2.66)";
    text = EncodeSearchPage(rows, true, Saved);
    ok(!text.empty(), "page with two rows was not encoded\n");

    ok(DecodeSearchPage(text, L"PCI\\VEN_8086&DEV_15BC", Saved + Day - 1, loaded, last), "fresh page not loaded\n");
    ok(last, "fresh page lost its last-page flag\n");
    ok(loaded.size() == 2, "fresh page: %u rows\n", (unsigned)loaded.size());
    if (loaded.size() == 2)
    {
        ok(loaded[0].Id == rows[0].Id && loaded[0].Title == rows[0].Title && loaded[0].Products == rows[0].Products &&
               loaded[0].Classification == rows[0].Classification && loaded[0].LastUpdated == rows[0].LastUpdated &&
               loaded[0].Version == rows[0].Version && loaded[0].Size == rows[0].Size && loaded[0].Bytes == 23552,
           "first row changed: '%ls' '%ls' %I64u\n", loaded[0].Id.c_str(), loaded[0].Title.c_str(), loaded[0].Bytes);
        ok(loaded[1].Title == rows[1].Title && loaded[1].Products.empty() && loaded[1].Bytes == 0,
           "second row changed: '%ls'\n", loaded[1].Title.c_str());
        ok(loaded[0].Query == L"PCI\\VEN_8086&DEV_15BC", "row query '%ls'\n", loaded[0].Query.c_str());
    }

    ok(!DecodeSearchPage(text, L"q", Saved + Day, loaded, last) && loaded.empty(), "day-old page was loaded\n");
    ok(!DecodeSearchPage(text, L"q", Saved - 1, loaded, last), "page saved in the future was loaded\n");

    text = EncodeSearchPage(std::vector<CatalogUpdate>(), false, Saved);
    ok(DecodeSearchPage(text, L"q", Saved, loaded, last) && loaded.empty() && !last, "empty page not loaded\n");

    ok(!DecodeSearchPage(L"", L"q", Saved, loaded, last), "empty text was loaded\n");
    ok(!DecodeSearchPage(L"133000000000000000\t1\nid\ttitle\n", L"q", Saved, loaded, last) && loaded.empty(),
       "row with missing fields was loaded\n");
    ok(!DecodeSearchPage(L"133000000000000000\t2\n", L"q", Saved, loaded, last), "bad last-page flag was loaded\n");

    rows[1].Title = L"tab\there";
    ok(EncodeSearchPage(rows, true, Saved).empty(), "row with a tab was encoded\n");
}

static void CheckCore(const wchar_t *id, const wchar_t *expected)
{
    ok(HardwareIdCore(id) == expected, "'%ls': core '%ls', expected '%ls'\n", id, HardwareIdCore(id).c_str(), expected);
}

static void CheckSearchTerms()
{
    static const wchar_t *Display[] = {
        L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086&REV_03", L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086",
        L"PCI\\VEN_8086&DEV_3185&CC_030000",              L"PCI\\VEN_8086&DEV_3185&CC_0300",
        L"PCI\\VEN_8086&DEV_3185&REV_03",                 L"PCI\\VEN_8086&DEV_3185",
        L"PCI\\VEN_8086&CC_030000",                       L"PCI\\VEN_8086&CC_0300"
    };
    static const wchar_t *Expected[] = { L"PCI\\VEN_8086&DEV_3185", L"PCI\\VEN_8086&CC_030000",
                                         L"PCI\\VEN_8086&CC_0300" };
    std::vector<std::wstring> ids(Display, Display + ARRAYSIZE(Display));
    std::vector<std::wstring> terms = CatalogSearchTerms(ids);

    CheckCore(L"PCI\\VEN_8086&DEV_3185&SUBSYS_20758086&REV_03", L"PCI\\VEN_8086&DEV_3185");
    CheckCore(L"PCI\\VEN_8086&DEV_3185", L"PCI\\VEN_8086&DEV_3185");
    CheckCore(L"USB\\VID_8087&PID_0A2B&REV_0001", L"USB\\VID_8087&PID_0A2B");
    CheckCore(L"HID\\VID_046D&PID_C52B&REV_1203&MI_01&COL01", L"HID\\VID_046D&PID_C52B");
    CheckCore(L"ACPI\\VEN_QEMU&DEV_0002", L"ACPI\\VEN_QEMU&DEV_0002");
    CheckCore(L"PCI\\VEN_8086&CC_030000", L"");
    CheckCore(L"ACPI\\QEMU0002", L"");

    ok(terms.size() == ARRAYSIZE(Expected), "%u search terms for 8 ids, expected %u\n", (unsigned)terms.size(),
       (unsigned)ARRAYSIZE(Expected));
    for (size_t i = 0; i < ARRAYSIZE(Expected) && i < terms.size(); i++)
        ok(terms[i] == Expected[i], "term %u is '%ls', expected '%ls'\n", (unsigned)i, terms[i].c_str(), Expected[i]);

    ids.clear();
    ids.push_back(L"ACPI\\VEN_QEMU&DEV_0002");
    ids.push_back(L"ACPI\\QEMU0002");
    terms = CatalogSearchTerms(ids);
    ok(terms.size() == 2 && terms[0] == ids[0] && terms[1] == ids[1], "ACPI device: %u terms\n",
       (unsigned)terms.size());

    ids.assign(Display, Display + ARRAYSIZE(Display));
    terms = CatalogNarrowerTerms(L"PCI\\VEN_8086&DEV_3185", ids);
    ok(terms.size() == 3, "%u narrower terms, expected 3\n", (unsigned)terms.size());
    if (terms.size() == 3)
    {
        ok(terms[0] == Display[0] && terms[1] == Display[1] && terms[2] == Display[4],
           "narrower terms '%ls', '%ls', '%ls'\n", terms[0].c_str(), terms[1].c_str(), terms[2].c_str());
    }
    terms = CatalogNarrowerTerms(L"PCI\\VEN_8086&CC_030000", ids);
    ok(terms.empty(), "%u narrower terms for a class-code term\n", (unsigned)terms.size());
}

static void CheckSupported()
{
    const std::wstring Core = L"PCI\\VEN_8086&DEV_7A70";
    std::vector<std::wstring> ids;
    CatalogUpdate update;

    ids.push_back(L"PCI\\VEN_8086&DEV_7A70&SUBSYS_00908086&REV_11");
    ids.push_back(L"PCI\\VEN_8086&DEV_7A70&SUBSYS_00908086");
    ids.push_back(L"PCI\\VEN_8086&DEV_7A70");

    ok(SupportsHardwareIds(update, ids), "update without a hardware-id list was rejected\n");

    update.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_51F0&SUBSYS_00748086");
    update.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_7A70&SUBSYS_00908086");
    ok(SupportsHardwareIds(update, ids), "exact hardware id was rejected\n");

    update.HardwareIds.clear();
    update.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_7A70&SUBSYS_00308086");
    ok(!SupportsHardwareIds(update, ids), "another subsystem in a complete list was accepted\n");

    while (update.HardwareIds.size() < 300)
        update.HardwareIds.push_back(Core + L"&SUBSYS_" + NumberText(update.HardwareIds.size()) + L"8086");
    ok(SupportsHardwareIds(update, ids), "same device in a truncated list was rejected\n");

    update.HardwareIds.clear();
    while (update.HardwareIds.size() < 300)
        update.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_51F0&SUBSYS_" + NumberText(update.HardwareIds.size()) +
                                     L"8086");
    ok(!SupportsHardwareIds(update, ids), "another device in a truncated list was accepted\n");
}

/* A truncated list whose every ID is one other maker's subsystem is that maker's build: an Intel UHD 770 (DEV_A780)
 * on an Intel board was given a Lenovo-only package and an ASUS-only Realtek package, neither with a model for it. */
static void CheckOtherMakerBuild()
{
    std::vector<std::wstring> gpu, codec;
    CatalogUpdate lenovo, mixed, asus;

    gpu.push_back(L"PCI\\VEN_8086&DEV_A780&SUBSYS_22128086&REV_04");
    gpu.push_back(L"PCI\\VEN_8086&DEV_A780&SUBSYS_22128086");
    gpu.push_back(L"PCI\\VEN_8086&DEV_A780&CC_030000");
    gpu.push_back(L"PCI\\VEN_8086&DEV_A780&REV_04");
    gpu.push_back(L"PCI\\VEN_8086&DEV_A780");
    while (lenovo.HardwareIds.size() < 300)
        lenovo.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_" + std::wstring(lenovo.HardwareIds.size() < 200 ? L"4692" : L"A780") +
                                     L"&SUBSYS_" + NumberText(1000 + lenovo.HardwareIds.size()) + L"17AA");
    ok(!SupportsHardwareIds(lenovo, gpu), "another maker's build of the same chip was accepted\n");

    mixed = lenovo;
    mixed.HardwareIds[250] = L"PCI\\VEN_8086&DEV_A780&SUBSYS_0A5C1028";
    ok(SupportsHardwareIds(mixed, gpu), "a truncated build for several makers was rejected\n");
    mixed.HardwareIds[250] = L"PCI\\VEN_8086&DEV_A780";
    ok(SupportsHardwareIds(mixed, gpu), "a truncated build listing the chip itself was rejected\n");
    mixed = lenovo;
    gpu[0] = L"PCI\\VEN_8086&DEV_A780&SUBSYS_316017AA&REV_04";
    gpu[1] = L"PCI\\VEN_8086&DEV_A780&SUBSYS_316017AA";
    ok(SupportsHardwareIds(mixed, gpu), "the same maker's build was rejected\n");

    codec.push_back(L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003");
    codec.push_back(L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000");
    while (asus.HardwareIds.size() < 300)
        asus.HardwareIds.push_back(L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_1043" +
                                   NumberText(1000 + asus.HardwareIds.size()));
    ok(!SupportsHardwareIds(asus, codec), "another maker's codec build was accepted\n");
    codec[1] = L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_10431F43";
    ok(SupportsHardwareIds(asus, codec), "the same maker's codec build was rejected\n");
}

/* An RTX 2070 Max-Q (DEV_1F14) in an MSI laptop: a newer NVIDIA update for other OEMs' subsystems of the same chip
 * (a truncated list) must not outrank the older one that lists this laptop's subsystem: its package has no driver
 * this device can install (ERROR_NO_COMPAT_DRIVERS). */
static void CheckUnfitUpdate()
{
    const std::wstring update = L"00000000-0000-0000-0000-lntdrvunfit0";
    const std::wstring codec = L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_00000000&REV_1003";
    const std::wstring other = L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0888&SUBSYS_10431F43&REV_1003";
    HKEY key;
    DWORD error;

    ok(!IsUnfitUpdate(HKEY_CURRENT_USER, update, codec), "an update never tried counts as without a driver\n");
    error = RememberUnfitUpdate(HKEY_CURRENT_USER, update, codec);
    ok(error == ERROR_SUCCESS, "remembering the update failed: %lu\n", error);
    ok(IsUnfitUpdate(HKEY_CURRENT_USER, update, codec), "an update found without a driver for the device is offered again\n");
    ok(!IsUnfitUpdate(HKEY_CURRENT_USER, update, other), "an update without a driver for one device is skipped for another\n");
    ok(!IsUnfitUpdate(HKEY_CURRENT_USER, L"", codec), "an empty update ID counts as without a driver\n");
    ok(RememberUnfitUpdate(HKEY_CURRENT_USER, update, L"") == ERROR_INVALID_PARAMETER, "an empty hardware ID was remembered\n");
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\LiberNT\\Drivers\\Unfit", 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS)
    {
        RegDeleteValueW(key, (update + L" " + codec).c_str());
        RegCloseKey(key);
    }
}

/* An Intel audio DSP (DEV_7AD0) whose catalog bus driver left its codec without a driver: every build that installs
 * through the same ID is skipped for this device, a build listing a more specific ID is still offered. */
static void CheckUnfitMatch()
{
    const std::wstring dsp = L"PCI\\VEN_8086&DEV_7AD0&SUBSYS_72708086&REV_11";
    std::vector<std::wstring> ids, others;
    CatalogUpdate same, specific;
    HKEY key;
    DWORD error;

    ids.push_back(dsp);
    ids.push_back(L"PCI\\VEN_8086&DEV_7AD0&SUBSYS_72708086");
    ids.push_back(L"PCI\\VEN_8086&DEV_7AD0&REV_11");
    ids.push_back(L"PCI\\VEN_8086&DEV_7AD0");
    ids.push_back(L"PCI\\VEN_8086&DEV_7AD0&CC_040380");
    others = ids;
    others[0] = L"PCI\\VEN_8086&DEV_7AD0&SUBSYS_00000000&REV_11";
    same.Id = L"00000000-0000-0000-0000-lntdrvunfit1";
    same.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_7AD0&CC_040380");
    specific.Id = L"00000000-0000-0000-0000-lntdrvunfit2";
    specific.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_7AD0&CC_040380");
    specific.HardwareIds.push_back(L"PCI\\VEN_8086&DEV_7AD0&SUBSYS_72708086");

    ok(!IsUnfitOffer(HKEY_CURRENT_USER, same, ids), "a build never tried was skipped\n");
    error = RememberUnfitMatch(HKEY_CURRENT_USER, L"pci\\ven_8086&dev_7ad0&cc_040380", dsp);
    ok(error == ERROR_SUCCESS, "remembering the matching ID failed: %lu\n", error);
    ok(IsUnfitOffer(HKEY_CURRENT_USER, same, ids), "another build installing through the unfit ID was offered\n");
    ok(!IsUnfitOffer(HKEY_CURRENT_USER, specific, ids), "a build listing a more specific ID was skipped\n");
    ok(!IsUnfitOffer(HKEY_CURRENT_USER, same, others), "the unfit ID of one device was skipped for another\n");
    ok(!IsUnfitOffer(HKEY_CURRENT_USER, same, std::vector<std::wstring>()), "an offer was skipped for a device without IDs\n");
    ok(RememberUnfitMatch(HKEY_CURRENT_USER, L"", dsp) == ERROR_INVALID_PARAMETER, "an empty matching ID was remembered\n");
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\LiberNT\\Drivers\\Unfit", 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS)
    {
        RegDeleteValueW(key, (L"via pci\\ven_8086&dev_7ad0&cc_040380 " + dsp).c_str());
        RegCloseKey(key);
    }
}

static void CheckRanking()
{
    std::vector<std::wstring> ids;
    std::vector<CatalogUpdate> updates(2);

    ids.push_back(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_12B41462&REV_A1");
    ids.push_back(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_12B41462");
    ids.push_back(L"PCI\\VEN_10DE&DEV_1F14");
    updates[0].Title = L"NVIDIA Driver Update (32.0.15.7371)";
    updates[0].Version = L"32.0.15.7371";
    updates[0].Fit = 2;
    while (updates[0].HardwareIds.size() < 300)
        updates[0].HardwareIds.push_back(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_" + NumberText(updates[0].HardwareIds.size()) +
                                         L"103C");
    updates[1].Title = L"NVIDIA - Display - 31.0.15.2892";
    updates[1].Version = L"31.0.15.2892";
    updates[1].Fit = 1;
    updates[1].HardwareIds.push_back(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_12B41462");
    ok(!SupportsHardwareIds(updates[0], ids), "another maker's build of the same chip was accepted\n");
    ok(HardwareIdMatch(updates[0], ids) == 0, "a core-only match scored %d\n", HardwareIdMatch(updates[0], ids));
    ok(HardwareIdMatch(updates[1], ids) == 2, "the subsystem match scored %d\n", HardwareIdMatch(updates[1], ids));
    for (CatalogUpdate &update : updates)
        update.Match = HardwareIdMatch(update, ids);
    RankUpdates(updates);
    ok(updates[0].Title == L"NVIDIA - Display - 31.0.15.2892", "first update '%ls'\n", updates[0].Title.c_str());
}

static CatalogUpdate TruncatedUpdate(const wchar_t *title, const wchar_t *version, const wchar_t *date,
                                     const wchar_t *first, const wchar_t *subsystemVendor)
{
    CatalogUpdate update;

    update.Title = title;
    update.Version = version;
    update.LastUpdated = date;
    update.Fit = 2;
    update.Detailed = true;
    update.HardwareIds.push_back(first);
    while (update.HardwareIds.size() < 300)
        update.HardwareIds.push_back(std::wstring(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_") + subsystemVendor +
                                     NumberText(1000 + update.HardwareIds.size()));
    return update;
}

static void CheckTruncatedCodec()
{
    std::vector<std::wstring> ids;
    std::vector<CatalogUpdate> updates, ranked;

    ids.push_back(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454");
    ids.push_back(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256");
    updates.push_back(TruncatedUpdate(L"Huawei Device Co., Ltd. - Extension - 27.0.4.28", L"27.0.4.28", L"8/19/2024",
                                      L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_19E53221", L"19E5"));
    updates.push_back(TruncatedUpdate(L"Realtek Semiconductor Corp. - MEDIA - 6.0.9876.1", L"6.0.9876.1",
                                      L"8/18/2025", L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10431774",
                                      L"1043"));
    updates.push_back(TruncatedUpdate(L"Realtek Semiconductor Corp. MEDIA Driver Update (6.0.10029.1)", L"6.0.10029.1",
                                      L"8/10/2026", L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251603",
                                      L"1025"));

    ok(TitleClass(updates[0].Title) == L"Extension", "class '%ls'\n", TitleClass(updates[0].Title).c_str());
    ok(TitleClass(updates[1].Title) == L"MEDIA", "class '%ls'\n", TitleClass(updates[1].Title).c_str());
    ok(TitleClass(updates[2].Title) == L"MEDIA", "class '%ls'\n", TitleClass(updates[2].Title).c_str());
    ok(TitleClass(L"Microsoft driver update for Realtek Audio").empty(), "class of an untyped title\n");
    ok(!OffersFunctionDriver(updates[0]), "an extension package was offered as the codec's driver\n");
    ok(OffersFunctionDriver(updates[1]) && OffersFunctionDriver(updates[2]), "a MEDIA package was not offered\n");

    ok(SubsystemVendor(L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454") == L"1025", "INTELAUDIO vendor\n");
    ok(SubsystemVendor(L"HDAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_19E5321B") == L"19E5", "HDAUDIO vendor\n");
    ok(SubsystemVendor(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_12B41462&REV_A1") == L"1462", "PCI vendor\n");
    ok(SubsystemVendor(L"USB\\VID_0BDA&PID_8153&REV_3000").empty(), "USB vendor\n");
    ok(SubsystemVendor(L"PCI\\VEN_10DE&DEV_1F14&SUBSYS_12B").empty(), "short SUBSYS vendor\n");

    ok(!SupportsHardwareIds(updates[0], ids), "another maker's extension was accepted\n");
    ok(!SupportsHardwareIds(updates[1], ids), "another maker's MEDIA build was accepted\n");
    ok(SupportsHardwareIds(updates[2], ids), "same maker's truncated build was rejected\n");
    for (CatalogUpdate &update : updates)
        ok(HardwareIdMatch(update, ids) == 0, "'%ls' scored %d\n", update.Title.c_str(), HardwareIdMatch(update, ids));
    ok(!SubsystemVendorMatch(updates[0], ids), "Huawei subsystems matched an Acer codec\n");
    ok(!SubsystemVendorMatch(updates[1], ids), "Asus subsystems matched an Acer codec\n");
    ok(SubsystemVendorMatch(updates[2], ids), "Acer subsystems did not match an Acer codec\n");

    CatalogUpdate multiOem = TruncatedUpdate(L"Realtek Semiconductor Corp. - MEDIA - 6.0.9999.1", L"6.0.9999.1",
                                             L"8/10/2026", L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_103C1774",
                                             L"1043");
    ok(SupportsHardwareIds(multiOem, ids), "multi-OEM truncated build was rejected\n");
    ok(!SubsystemVendorMatch(multiOem, ids), "non-Acer multi-OEM matched an Acer codec\n");
    multiOem.Match = HardwareIdMatch(multiOem, ids);
    multiOem.SameVendor = SubsystemVendorMatch(multiOem, ids);
    updates[2].Match = HardwareIdMatch(updates[2], ids);
    updates[2].SameVendor = SubsystemVendorMatch(updates[2], ids);
    updates[2].LastUpdated = L"3/2/2026";
    ranked.push_back(multiOem);
    ranked.push_back(updates[2]);
    RankUpdates(ranked);
    ok(ranked[0].Version == L"6.0.10029.1", "first candidate %ls\n", ranked[0].Version.c_str());

    updates[0].Match = updates[1].Match = updates[2].Match = 0;
    updates[2].LastUpdated = L"8/10/2026";
    RankUpdates(updates);
    ok(updates[0].Version == L"6.0.10029.1", "first update %ls\n", updates[0].Version.c_str());

    ok(NeedsInfVerification(multiOem, ids), "mixed-OEM truncated build without Acer subsystem must verify INF\n");
    ok(NeedsInfVerification(updates[0], ids),
       "same-vendor truncated build without exact ID or generic chip ID must verify INF\n");
    CatalogUpdate bareChip = multiOem;
    bareChip.HardwareIds[250] = L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256";
    ok(!NeedsInfVerification(bareChip, ids), "truncated build listing bare chip ID should not require INF verification\n");
    CatalogUpdate exact = multiOem;
    exact.HardwareIds[250] = ids[0];
    ok(!NeedsInfVerification(exact, ids), "exact hardware ID match should not require INF verification\n");

    class InfFileVerifier : public OfferVerifier
    {
    public:
        InfFileVerifier(const std::wstring &infPath, const std::vector<std::wstring> &deviceIds)
            : Calls(0), m_InfPath(infPath), m_Ids(deviceIds)
        {
        }

        bool operator()(const CatalogUpdate &)
        {
            Calls++;
            if (!FunctionDriverInf(m_InfPath))
                return false;
            HINF inf = SetupOpenInfFileW(m_InfPath.c_str(), NULL, INF_STYLE_WIN4, NULL);
            if (inf == INVALID_HANDLE_VALUE)
                return false;
            bool matched = false;
            INFCONTEXT ctx;
            if (SetupFindFirstLineW(inf, L"Models", NULL, &ctx))
            {
                do
                {
                    WCHAR hwid[256] = L"";
                    if (SetupGetStringFieldW(&ctx, 2, hwid, _countof(hwid), NULL))
                    {
                        for (const std::wstring &id : m_Ids)
                        {
                            if (_wcsicmp(hwid, id.c_str()) == 0)
                            {
                                matched = true;
                                break;
                            }
                        }
                    }
                } while (!matched && SetupFindNextLine(&ctx, &ctx));
            }
            SetupCloseInfFile(inf);
            return matched;
        }

        unsigned Calls;

    private:
        std::wstring m_InfPath;
        std::vector<std::wstring> m_Ids;
    };

    WCHAR tempDir[MAX_PATH], infPath[MAX_PATH];
    DWORD tempLen = GetTempPathW(_countof(tempDir), tempDir);
    ok(tempLen > 0 && tempLen < _countof(tempDir), "GetTempPathW failed\n");
    if (tempLen > 0 && tempLen < _countof(tempDir) &&
        GetTempFileNameW(tempDir, L"lnt", 0, infPath))
    {
        auto writeInf = [&infPath](const char *text) {
            HANDLE file = CreateFileW(infPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (file == INVALID_HANDLE_VALUE)
                return false;
            DWORD written = 0;
            BOOL okWrite = WriteFile(file, text, (DWORD)strlen(text), &written, NULL);
            CloseHandle(file);
            return okWrite && written == strlen(text);
        };

        ok(writeInf("[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=MEDIA\r\n"
                    "ClassGUID={4d36e96c-e325-11ce-bfc1-08002be10318}\r\n"
                    "[Models]\r\n"
                    "%Asus%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10431774\r\n"
                    "%Hp%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_103C1774\r\n"),
           "write non-Acer INF failed\n");
        std::vector<CatalogUpdate> onlyMulti(1, multiOem);
        InfFileVerifier nonAcerVerifier(infPath, ids);
        FilterOfferedUpdates(onlyMulti, ids, nonAcerVerifier);
        ok(nonAcerVerifier.Calls == 1, "expected 1 INF check, got %u\n", nonAcerVerifier.Calls);
        ok(onlyMulti.empty(), "mixed-OEM package without Acer INF entry was still offered\n");

        ok(writeInf("[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=MEDIA\r\n"
                    "ClassGUID={4d36e96c-e325-11ce-bfc1-08002be10318}\r\n"
                    "[Models]\r\n"
                    "%Acer%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454\r\n"),
           "write Acer MEDIA INF failed\n");
        onlyMulti.assign(1, multiOem);
        InfFileVerifier acerVerifier(infPath, ids);
        FilterOfferedUpdates(onlyMulti, ids, acerVerifier);
        ok(acerVerifier.Calls == 1, "expected 1 INF check, got %u\n", acerVerifier.Calls);
        ok(onlyMulti.size() == 1 && onlyMulti[0].Version == L"6.0.9999.1",
           "mixed-OEM package with matching Acer INF entry was rejected\n");

        ok(writeInf("[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=Extension\r\n"
                    "ClassGUID={e2f84ce7-8efa-411c-aa69-97454ca4cb57}\r\n"
                    "[Models]\r\n"
                    "%AcerExt%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454\r\n"),
           "write Acer Extension INF failed\n");
        onlyMulti.assign(1, multiOem);
        InfFileVerifier extVerifier(infPath, ids);
        FilterOfferedUpdates(onlyMulti, ids, extVerifier);
        ok(extVerifier.Calls == 1, "expected 1 INF check, got %u\n", extVerifier.Calls);
        ok(onlyMulti.empty(), "extension INF package was offered as a function driver\n");

        ok(writeInf("[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=MEDIA\r\n"
                    "ClassGUID={4d36e96c-e325-11ce-bfc1-08002be10318}\r\n"
                    "[Models]\r\n"
                    "%OtherAcer%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251603\r\n"),
           "write other-Acer INF failed\n");
        std::vector<CatalogUpdate> onlySameVendor(1, updates[0]);
        InfFileVerifier otherAcerVerifier(infPath, ids);
        FilterOfferedUpdates(onlySameVendor, ids, otherAcerVerifier);
        ok(otherAcerVerifier.Calls == 1, "expected 1 INF check for same-vendor different-subsystem, got %u\n",
           otherAcerVerifier.Calls);
        ok(onlySameVendor.empty(),
           "same-vendor truncated package for a different Acer subsystem was still offered\n");

        std::vector<CatalogUpdate> withExact;
        withExact.push_back(exact);
        withExact.push_back(multiOem);
        InfFileVerifier unusedVerifier(infPath, ids);
        FilterOfferedUpdates(withExact, ids, unusedVerifier, 1);
        ok(unusedVerifier.Calls == 0, "INF verifier ran despite exact hardware ID match (%u calls)\n",
           unusedVerifier.Calls);
        ok(withExact.size() == 1 && withExact[0].Version == L"6.0.9999.1",
           "exact hardware ID match was not kept as the offer\n");

        ok(writeInf("[Version]\r\nSignature=\"$WINDOWS NT$\"\r\nClass=MEDIA\r\n"
                    "ClassGUID={4d36e96c-e325-11ce-bfc1-08002be10318}\r\n"
                    "[Models]\r\n"
                    "%Acer%=Install,INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454\r\n"),
           "write Acer MEDIA INF for two-offer fallback failed\n");
        CatalogUpdate firstMulti = multiOem;
        firstMulti.Id = L"first-multi-oem";
        CatalogUpdate secondMulti = multiOem;
        secondMulti.Id = L"second-multi-oem";
        secondMulti.Version = L"6.0.9998.1";
        std::vector<CatalogUpdate> twoOffers;
        twoOffers.push_back(firstMulti);
        twoOffers.push_back(secondMulti);
        InfFileVerifier twoVerifier(infPath, ids);
        FilterOfferedUpdates(twoOffers, ids, twoVerifier);
        ok(twoVerifier.Calls == 2, "expected 2 INF checks for two compatible truncated offers, got %u\n",
           twoVerifier.Calls);
        ok(twoOffers.size() == 2 && twoOffers[0].Id == firstMulti.Id && twoOffers[1].Id == secondMulti.Id,
           "two compatible truncated offers were not both preserved (size %Iu)\n", twoOffers.size());

        DeviceInfo installedDevice;
        installedDevice.InstanceId = L"INTELAUDIO\\FUNC_01&VEN_10EC&DEV_0256&SUBSYS_10251454\\4&1&0";
        installedDevice.HardwareIds = ids;
        installedDevice.Inf = L"oem1.inf";
        installedDevice.DriverVersion = firstMulti.Version;
        std::vector<HistoryEntry> history(1);
        history[0].Action = L"install";
        history[0].InstanceId = installedDevice.InstanceId;
        history[0].Inf = L"oem1.inf";
        history[0].Result = 0;
        history[0].UpdateId = firstMulti.Id;
        history[0].Version = firstMulti.Version;
        const HistoryEntry *inUse = CatalogEntryInUse(installedDevice, history);
        std::wstring chosenId;
        for (size_t i = 0; i < twoOffers.size(); i++)
        {
            if ((inUse && _wcsicmp(inUse->UpdateId.c_str(), twoOffers[i].Id.c_str()) == 0) ||
                CompareVersionText(installedDevice, twoOffers[i].Version, twoOffers[i].HardwareIds) == DriverOrder::Same)
            {
                continue;
            }
            chosenId = twoOffers[i].Id;
            break;
        }
        ok(chosenId == secondMulti.Id, "fallback after already-installed offer chose '%ls', expected '%ls'\n",
           chosenId.c_str(), secondMulti.Id.c_str());

        std::vector<CatalogUpdate> cappedOffers;
        cappedOffers.push_back(firstMulti);
        cappedOffers.push_back(secondMulti);
        InfFileVerifier cappedVerifier(infPath, ids);
        FilterOfferedUpdates(cappedOffers, ids, cappedVerifier, 1);
        ok(cappedVerifier.Calls == 1, "expected 1 INF check when capped to 1 offer, got %u\n",
           cappedVerifier.Calls);
        ok(cappedOffers.size() == 1 && cappedOffers[0].Id == firstMulti.Id,
           "scan cap did not keep only the first verified offer\n");

        DeleteFileW(infPath);
    }
}

static void CheckRankingAcrossVendors()
{
    std::vector<CatalogUpdate> updates(2);

    updates[0].Title = L"Huawei Device Co., Ltd. - Extension - 27.0.4.28";
    updates[0].Version = L"27.0.4.28";
    updates[0].LastUpdated = L"8/19/2024";
    updates[1].Title = L"Realtek Semiconductor Corp. - MEDIA - 6.0.9876.1";
    updates[1].Version = L"6.0.9876.1";
    updates[1].LastUpdated = L"8/18/2025";
    RankUpdates(updates);
    ok(updates[0].Version == L"6.0.9876.1", "first update %ls\n", updates[0].Version.c_str());

    updates[0].LastUpdated = updates[1].LastUpdated = L"8/18/2025";
    updates[1].Version = L"6.0.9752.1";
    RankUpdates(updates);
    ok(updates[0].Version == L"6.0.9876.1", "first update on the same date %ls\n", updates[0].Version.c_str());
}

static void CheckRanges(ULONGLONG size, size_t expected)
{
    std::vector<std::pair<ULONGLONG, ULONGLONG>> ranges = DownloadRanges(size);
    ULONGLONG next = 0;
    bool contiguous = true;

    ok(ranges.size() == expected, "%I64u bytes: %u ranges, expected %u\n", size, (unsigned)ranges.size(),
       (unsigned)expected);
    for (const std::pair<ULONGLONG, ULONGLONG> &range : ranges)
    {
        contiguous = contiguous && range.first == next && range.second >= range.first;
        next = range.second + 1;
    }
    ok(contiguous && (ranges.empty() || next == size), "%I64u bytes: ranges do not cover the file exactly\n", size);
}

static void CheckSpeed(ULONGLONG rate, const wchar_t *expected, bool megabytes)
{
    bool unit = false;
    std::wstring number = SpeedNumber(rate, unit);

    ok(number == expected && unit == megabytes, "%I64u B/s: '%ls' %s, expected '%ls' %s\n", rate, number.c_str(),
       unit ? "MB" : "KB", expected, megabytes ? "MB" : "KB");
}

static void CheckVersion(const wchar_t *row, const wchar_t *details, const wchar_t *expected)
{
    CatalogUpdate update;

    update.Version = row;
    update.DriverVersion = details;
    UseDriverVersion(update);
    ok(update.Version == expected, "row '%ls', details '%ls': version '%ls', expected '%ls'\n", row, details,
       update.Version.c_str(), expected);
}

static void CheckProductFit(const wchar_t *products, ULONG build, bool server, int expected)
{
    SystemTarget system;
    int fit;

    system.Build = build;
    system.Server = server;
    fit = ProductFit(products, system);
    ok(fit == expected, "'%ls' on %s build %lu: fit %d, expected %d\n", products, server ? "server" : "client", build,
       fit, expected);
}

static void CheckOfferedName(const wchar_t *model, const wchar_t *title, const wchar_t *expected)
{
    CatalogUpdate update;

    update.Model = model;
    update.Title = title;
    ok(OfferedName(update) == expected, "model '%ls', title '%ls': offered '%ls', expected '%ls'\n", model, title,
       OfferedName(update).c_str(), expected);
}

static void CheckInstallAllStopped(DWORD scanError, size_t failed, bool stopped, int exitCode)
{
    int code = -1;
    bool result = InstallAllStopped(scanError, failed, code);

    ok(result == stopped, "scan 0x%lx, %Iu failed: stopped %d, expected %d\n", scanError, failed, result, stopped);
    ok(code == exitCode, "scan 0x%lx, %Iu failed: exit %d, expected %d\n", scanError, failed, code, exitCode);
}

START_TEST(CatalogRules)
{
    CheckInstallAllStopped(ERROR_INTERNET_CANNOT_CONNECT, 0, true, ERROR_INTERNET_CANNOT_CONNECT);
    CheckInstallAllStopped(ERROR_INTERNET_NAME_NOT_RESOLVED, 0, true, ERROR_INTERNET_NAME_NOT_RESOLVED);
    CheckInstallAllStopped(ERROR_LNTDRV_CATALOG_THROTTLED, 1, true, (int)ERROR_LNTDRV_CATALOG_THROTTLED);
    CheckInstallAllStopped(ERROR_SUCCESS, 2, false, 2);
    CheckInstallAllStopped(ERROR_CANCELLED, 0, false, 0);
    CheckOfferedName(L"AMD Radeon(TM) 780M Graphics", L"Advanced Micro Devices, Inc. - Display - 32.0.21025.1001",
                     L"AMD Radeon(TM) 780M Graphics");
    CheckOfferedName(L"", L"Realtek Semiconductor Corp. - Net - 10.74.1128.2024",
                     L"Realtek Semiconductor Corp. - Net - 10.74.1128.2024");
    CheckParser();
    CheckThrottle();
    CheckSearchCache();
    CheckSearchTerms();
    CheckSupported();
    CheckOtherMakerBuild();
    CheckUnfitUpdate();
    CheckUnfitMatch();
    CheckRanking();
    CheckTruncatedCodec();
    CheckRankingAcrossVendors();
    CheckProductFit(L"Windows XP 64-Bit Edition Version 2003, Windows Server 2003", 26100, false, 0);
    CheckProductFit(L"Windows XP 64-Bit Edition Version 2003, Windows Server 2003", 20348, true, 0);
    CheckProductFit(L"Windows XP", 26100, false, 0);
    CheckProductFit(L"Windows 2000, Windows XP", 26100, false, 0);
    CheckProductFit(L"Windows XP, Windows Vista, Windows 7", 26100, false, 0);
    CheckProductFit(L"Windows 7", 26100, false, 0);
    CheckProductFit(L"Windows 8.1 and later drivers", 26100, false, 0);
    CheckProductFit(L"Windows Server 2008 R2", 20348, true, 0);
    CheckProductFit(L"Windows Server 2012 R2", 20348, true, 0);
    CheckProductFit(L"Windows 7, Windows 10 and later drivers", 26100, false, 2);
    CheckProductFit(L"Windows 10 and later drivers", 26100, false, 2);
    CheckProductFit(L"Windows 10 and later drivers", 20348, true, 2);
    CheckProductFit(L"Windows 11 Client, version 24H2 and later, Servicing Drivers", 26100, false, 2);
    CheckProductFit(L"Windows 11 Client, version 24H2 and later, Servicing Drivers", 22631, false, 0);
    CheckProductFit(L"Windows Server 2016 and Later Servicing Drivers", 20348, true, 2);
    CheckProductFit(L"Windows Server 2016 and Later Servicing Drivers", 26100, false, 0);
    CheckProductFit(L"", 26100, false, 0);
    CheckRanges(0, 0);
    CheckRanges(23552, 0);
    CheckRanges(2 * 1024 * 1024 - 1, 0);
    CheckRanges(2 * 1024 * 1024, 2);
    CheckRanges(5033164, 4);
    CheckRanges(24432640, 8);
    CheckRanges(550478830, 8);
    CheckSpeed(0, L"", false);
    CheckSpeed(400, L"1", false);
    CheckSpeed(838110, L"818", false);
    CheckSpeed(1024 * 1024, L"1.0", true);
    CheckSpeed(12 * 1024 * 1024 + 512 * 1024, L"12.5", true);
    CheckVersion(L"n/a", L"10.1.13.2", L"10.1.13.2");
    CheckVersion(L"", L"10.60.615.2022", L"10.60.615.2022");
    CheckVersion(L"31.0.101.2140", L"31.0.101.2141", L"31.0.101.2140");
    CheckVersion(L"n/a", L"", L"n/a");
    CheckVersion(L"n/a", L"n/a", L"n/a");
}
