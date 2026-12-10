/*
 * PROJECT:     LiberNT Driver Installer - Unit-tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the Windows Update driver offer and file location parsers, then the offer, file and download
 *              round trip against the live service
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include "catalog.hpp"
#include "text.hpp"

using namespace lntdrv;

static const char SyncResponse[] =
    "<s:Envelope><s:Body><SyncUpdatesResponse><SyncUpdatesResult><NewUpdates>"
    "<UpdateInfo><ID>323937705</ID><Deployment><ID>582606373</ID><Action>Install</Action>"
    "<HardwareIds><string>pci\\ven_8086&amp;dev_125d</string></HardwareIds>"
    "<DriverMetadata><Model>Intel(R) Ethernet Controller I226-IT</Model><Manufacturer>Intel</Manufacturer>"
    "</DriverMetadata></Deployment><IsLeaf>true</IsLeaf>"
    "<Xml>&lt;UpdateIdentity UpdateID=\"d25e7b22-57ef-4f4f-899e-757808e86367\" RevisionNumber=\"1\" /&gt;"
    "&lt;Properties UpdateType=\"Driver\" /&gt;&lt;ApplicabilityRules&gt;&lt;Metadata&gt;"
    "&lt;d.WindowsDriverMetaData DriverVerDate=\"2025-09-03\" DriverVerVersion=\"2.1.5.7\" Class=\"Networking\" "
    "Provider=\"Intel\" /&gt;&lt;/Metadata&gt;&lt;/ApplicabilityRules&gt;</Xml></UpdateInfo>"
    "<UpdateInfo><ID>100</ID><Deployment><ID>101</ID></Deployment><IsLeaf>false</IsLeaf>"
    "<Xml>&lt;UpdateIdentity UpdateID=\"ebfc1fc5-71a4-4f7b-9aca-3b9a503104a0\" RevisionNumber=\"3\" /&gt;"
    "&lt;Properties UpdateType=\"Category\" /&gt;</Xml></UpdateInfo>"
    "<UpdateInfo><ID>200</ID><Deployment><HardwareIds><string>pci\\ven_8086&amp;dev_1234</string></HardwareIds>"
    "</Deployment><Xml>&lt;UpdateIdentity UpdateID=\"11111111-2222-3333-4444-555555555555\" RevisionNumber=\"7\" /&gt;"
    "&lt;d.WindowsDriverMetaData DriverVerDate=\"2024-01-02\" DriverVerVersion=\"1.0.0.0\" /&gt;</Xml></UpdateInfo>"
    "</NewUpdates><Truncated>false</Truncated><ExtendedUpdateInfo><Updates>"
    "<Update><ID>323937705</ID><Xml>&lt;LocalizedProperties&gt;&lt;Language&gt;en&lt;/Language&gt;"
    "&lt;Title&gt;Intel Driver Update (2.1.5.7) &amp;amp; more&lt;/Title&gt;&lt;/LocalizedProperties&gt;</Xml></Update>"
    "<Update><ID>323937705</ID><Xml>&lt;ExtendedProperties MaxDownloadSize=\"389037\" /&gt;&lt;Files&gt;"
    "&lt;File Digest=\"9pRTG00ma6Ncci1ZH7HjiUmOnqk=\" DigestAlgorithm=\"SHA1\" "
    "FileName=\"8ab44e3b-b4f2-4e0b-9eee-8b04b4be215e.cab\" Size=\"389037\" Modified=\"2025-12-02T10:36:36Z\"&gt;"
    "&lt;AdditionalDigest Algorithm=\"SHA256\"&gt;YHPnl9zZEZ5sD3un8ATn4eYLNKFvgQFSygBSbqelnJE=&lt;/AdditionalDigest&gt;"
    "&lt;/File&gt;&lt;/Files&gt;</Xml></Update>"
    "</Updates></ExtendedUpdateInfo></SyncUpdatesResult></SyncUpdatesResponse></s:Body></s:Envelope>";

static const char FilesResponse[] =
    "<s:Envelope><s:Body><GetExtendedUpdateInfo2Response><GetExtendedUpdateInfo2Result><FileLocations>"
    "<FileLocation><FileDigest>AAAAAAAAAAAAAAAAAAAAAAAAAAA=</FileDigest><Url>http://other.microsoft.com/x</Url>"
    "</FileLocation><FileLocation><FileDigest>9pRTG00ma6Ncci1ZH7HjiUmOnqk=</FileDigest>"
    "<Url>http://tlu.dl.delivery.mp.microsoft.com/filestreamingservice/files/258f61dd?P1=1&amp;P2=404</Url>"
    "</FileLocation></FileLocations></GetExtendedUpdateInfo2Result></GetExtendedUpdateInfo2Response></s:Body>"
    "</s:Envelope>";

static const char ForeignFilesResponse[] =
    "<GetExtendedUpdateInfo2Result><FileLocations><FileLocation><FileDigest>9pRTG00ma6Ncci1ZH7HjiUmOnqk=</FileDigest>"
    "<Url>http://files.example.com/x.cab</Url></FileLocation></FileLocations></GetExtendedUpdateInfo2Result>";

static const BYTE I226Digest[20] = { 0xF6, 0x94, 0x53, 0x1B, 0x4D, 0x26, 0x6B, 0xA3, 0x5C, 0x72,
                                     0x2D, 0x59, 0x1F, 0xB1, 0xE3, 0x89, 0x49, 0x8E, 0x9E, 0xA9 };

static void CheckXmlText()
{
    ok(XmlText("a &lt;b&gt; &amp;amp; &quot;c&quot; &apos;d&apos;") == "a <b> &amp; \"c\" 'd'",
       "entities: %s\n", XmlText("a &lt;b&gt; &amp;amp; &quot;c&quot; &apos;d&apos;").c_str());
    ok(XmlText("&#65;&#x42;") == "AB", "numeric references: %s\n", XmlText("&#65;&#x42;").c_str());
    ok(XmlText("a & b") == "a & b", "a bare ampersand is kept: %s\n", XmlText("a & b").c_str());
}

static void CheckOffers()
{
    std::vector<CatalogUpdate> updates;
    DWORD error;

    error = ParseUpdateOffers(SyncResponse, updates);
    ok(error == ERROR_SUCCESS, "offers: error 0x%lx\n", error);
    ok(updates.size() == 1, "offers: %Iu update(s), the category and the update without files skipped\n",
       updates.size());
    if (updates.size() != 1)
        return;

    const CatalogUpdate &update = updates.front();
    ok(update.Id == L"d25e7b22-57ef-4f4f-899e-757808e86367", "update ID: %ls\n", update.Id.c_str());
    ok(update.Revision == L"1", "revision: %ls\n", update.Revision.c_str());
    ok(update.Version == L"2.1.5.7", "version: %ls\n", update.Version.c_str());
    ok(update.DriverVersion == L"2.1.5.7", "driver version: %ls\n", update.DriverVersion.c_str());
    ok(update.LastUpdated == L"9/3/2025", "date: %ls\n", update.LastUpdated.c_str());
    ok(update.Classification == L"Networking", "class: %ls\n", update.Classification.c_str());
    ok(update.Model == L"Intel(R) Ethernet Controller I226-IT", "model: %ls\n", update.Model.c_str());
    ok(update.Title == L"Intel Driver Update (2.1.5.7) & more", "title: %ls\n", update.Title.c_str());
    ok(update.HardwareIds.size() == 1 && update.HardwareIds.front() == L"PCI\\VEN_8086&DEV_125D",
       "hardware IDs: %Iu, %ls\n", update.HardwareIds.size(),
       update.HardwareIds.empty() ? L"" : update.HardwareIds.front().c_str());
    ok(update.Bytes == 389037, "bytes: %I64u\n", update.Bytes);
    ok(update.Detailed, "an offer carries its details\n");
    ok(update.Files.size() == 1, "files: %Iu\n", update.Files.size());
    if (update.Files.size() == 1)
    {
        ok(update.Files.front().FileName == L"8ab44e3b-b4f2-4e0b-9eee-8b04b4be215e.cab", "file name: %ls\n",
           update.Files.front().FileName.c_str());
        ok(update.Files.front().Url.empty(), "the URL comes from the file query: %ls\n",
           update.Files.front().Url.c_str());
        ok(update.Files.front().Sha1 == std::vector<BYTE>(I226Digest, I226Digest + 20), "file digest\n");
    }
    ok(HardwareIdMatch(update, { L"PCI\\VEN_8086&DEV_125D&SUBSYS_00008086", L"PCI\\VEN_8086&DEV_125D" }) == 1,
       "the offer matches the device's own ID\n");

    error = ParseUpdateOffers("<html>Service unavailable</html>", updates);
    ok(error == ERROR_LNTDRV_CATALOG_FORMAT, "not a sync answer: error 0x%lx\n", error);
    ok(updates.empty(), "not a sync answer: %Iu update(s)\n", updates.size());
    error = ParseUpdateOffers("<SyncUpdatesResult><NewUpdates></NewUpdates></SyncUpdatesResult>", updates);
    ok(error == ERROR_SUCCESS && updates.empty(), "no offer: error 0x%lx, %Iu update(s)\n", error, updates.size());
}

static void CheckFileLocations()
{
    std::vector<CatalogUpdate> updates;
    std::vector<CatalogFile> files;
    DWORD error;

    ParseUpdateOffers(SyncResponse, updates);
    if (updates.size() != 1)
    {
        skip("no parsed offer to locate files for\n");
        return;
    }
    error = ParseFileLocations(FilesResponse, updates.front(), files);
    ok(error == ERROR_SUCCESS, "files: error 0x%lx\n", error);
    ok(files.size() == 1, "files: %Iu\n", files.size());
    if (files.size() == 1)
    {
        ok(files.front().Url ==
               L"http://tlu.dl.delivery.mp.microsoft.com/filestreamingservice/files/258f61dd?P1=1&P2=404",
           "URL by digest: %ls\n", files.front().Url.c_str());
        ok(files.front().FileName == L"8ab44e3b-b4f2-4e0b-9eee-8b04b4be215e.cab", "file name: %ls\n",
           files.front().FileName.c_str());
        ok(files.front().Sha1.size() == 20, "digest kept: %Iu bytes\n", files.front().Sha1.size());
    }
    error = ParseFileLocations(ForeignFilesResponse, updates.front(), files);
    ok(error == ERROR_INVALID_DATA, "a host outside Microsoft's: error 0x%lx\n", error);
    error = ParseFileLocations("<GetExtendedUpdateInfo2Result><FileLocations/></GetExtendedUpdateInfo2Result>",
                               updates.front(), files);
    ok(error == ERROR_NOT_FOUND, "no location for the file: error 0x%lx\n", error);
    error = ParseFileLocations("<html/>", updates.front(), files);
    ok(error == ERROR_LNTDRV_CATALOG_FORMAT, "not a file answer: error 0x%lx\n", error);
}

static void CheckServiceRoundTrip()
{
    Catalog catalog;
    SearchPlan plan;
    std::vector<CatalogFile> files;
    WCHAR directory[MAX_PATH];
    std::wstring path;
    DWORD error;

    plan.HardwareIds = { L"PCI\\VEN_8086&DEV_125D&SUBSYS_00008086&REV_04", L"PCI\\VEN_8086&DEV_125D&SUBSYS_00008086",
                         L"PCI\\VEN_8086&DEV_125D&CC_020000", L"PCI\\VEN_8086&DEV_125D&CC_0200" };
    plan.CompatibleIds = { L"PCI\\VEN_8086&DEV_125D&REV_04", L"PCI\\VEN_8086&DEV_125D", L"PCI\\VEN_8086&CC_020000",
                           L"PCI\\VEN_8086&CC_0200", L"PCI\\VEN_8086", L"PCI\\CC_020000", L"PCI\\CC_0200" };
    plan.Ids = plan.HardwareIds;
    plan.Ids.insert(plan.Ids.end(), plan.CompatibleIds.begin(), plan.CompatibleIds.end());

    error = catalog.QueryOffers(plan);
    if (error == ERROR_INTERNET_NAME_NOT_RESOLVED || error == ERROR_INTERNET_CANNOT_CONNECT)
    {
        skip("Windows Update is not reachable: error %lu\n", error);
        return;
    }
    ok(error == ERROR_SUCCESS, "offer query: error %lu (%ls)\n", error, CodeText(error).c_str());
    ok(plan.Offered, "the plan records the query\n");
    ok(!plan.Updates.empty(), "the service offers a driver for the I226\n");
    if (plan.Updates.empty())
        return;

    std::vector<CatalogUpdate> found;
    error = catalog.FindUpdates(plan, found);
    ok(error == ERROR_SUCCESS, "device search: error %lu (%ls)\n", error, CodeText(error).c_str());
    ok(!found.empty() && !found.front().Revision.empty(), "a device search takes the Windows Update offer first\n");

    const CatalogUpdate &update = plan.Updates.front();
    trace("offer %ls rev %ls: %ls %ls, %Iu file(s)\n", update.Id.c_str(), update.Revision.c_str(),
          update.Title.c_str(), update.Version.c_str(), update.Files.size());
    ok(!update.Revision.empty(), "an offer carries its revision\n");
    ok(update.Match > 0, "the offer matches one of the device's IDs\n");
    ok(!update.Files.empty(), "the offer lists its files\n");

    error = catalog.QueryFiles(update, files);
    ok(error == ERROR_SUCCESS, "file query: error %lu (%ls)\n", error, CodeText(error).c_str());
    ok(files.size() == update.Files.size(), "every file located: %Iu of %Iu\n", files.size(), update.Files.size());
    if (files.empty() || !GetTempPathW(_countof(directory), directory))
        return;

    path = std::wstring(directory) + L"lntdrv_wu_" + files.front().FileName;
    DeleteFileW(path.c_str());
    error = catalog.Download(files.front(), path, NULL);
    ok(error == ERROR_SUCCESS, "download %ls: error %lu (%ls)\n", files.front().Url.c_str(), error,
       CodeText(error).c_str());
    ok(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES, "the file passed its digest check\n");
    DeleteFileW(path.c_str());
}

START_TEST(WindowsUpdate)
{
    CheckXmlText();
    CheckOffers();
    CheckFileLocations();
    CheckServiceRoundTrip();
}
