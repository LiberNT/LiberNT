/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Microsoft Update Catalog client
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wininet.h>

#include <map>
#include <string>
#include <vector>

namespace lntdrv
{

struct CatalogFile
{
    std::wstring Url;
    std::wstring FileName;
    std::vector<BYTE> Sha1;
};

struct CatalogUpdate
{
    std::wstring Id;
    std::wstring Title;
    std::wstring Products;
    std::wstring Classification;
    std::wstring LastUpdated;
    std::wstring Version;
    std::wstring Size;
    ULONGLONG Bytes = 0;
    std::wstring Architecture;
    std::wstring Model;
    std::wstring DriverVersion;
    std::vector<std::wstring> HardwareIds;
    std::wstring Query;
    std::wstring Revision;  /* Windows Update revision of the update; empty for a catalog update */
    std::vector<CatalogFile> Files;
    int Fit = 1;
    int Match = 0;      /* HardwareIdMatch of the device it was found for */
    bool SameVendor = false;
    bool Detailed = false;
};

struct SystemTarget
{
    ULONG Major = 0;
    ULONG Minor = 0;
    ULONG Build = 0;
    bool Server = false;
};

struct SearchPlan
{
    std::vector<std::wstring> Terms;
    std::vector<std::wstring> Ids;
    std::vector<std::wstring> HardwareIds;
    std::vector<std::wstring> CompatibleIds;
    std::vector<CatalogUpdate> Updates;
    std::wstring OtherArchitectures;
    std::wstring OtherModel;
    DWORD Error = ERROR_SUCCESS;
    bool Complete = false;

    size_t Term = 0;
    unsigned Page = 0;
    size_t Detailed = 0;
    std::vector<std::wstring> Seen;
    std::vector<std::wstring> Others;
    DWORD Failure = ERROR_SUCCESS;
    bool Rows = false;
    bool Fits = false;
    bool Supported = false;
    size_t OtherMakers = 0;
    size_t Unfit = 0;
    bool Offered = false;
};

class ProgressCallback
{
public:
    virtual void operator()(ULONGLONG received, ULONGLONG total) = 0;
};

class ThrottleCallback
{
public:
    virtual void operator()(DWORD seconds) = 0;
};

class Catalog
{
public:
    Catalog();
    ~Catalog();
    Catalog(const Catalog &) = delete;
    Catalog &operator=(const Catalog &) = delete;

    void SetCancel(volatile LONG *cancel);
    void SetThrottleCallback(ThrottleCallback *callback);
    void SetThrottleWait(bool wait);
    void SetDetailWorkers(unsigned workers);
    volatile LONG *Cancel() const;
    ThrottleCallback *Throttle() const;
    bool Deferred() const;
    DWORD WaitForSearchWindow();
    DWORD SearchPage(const std::wstring &query, unsigned page, std::vector<CatalogUpdate> &updates, bool &last);
    DWORD QueryDetails(CatalogUpdate &update);
    DWORD QueryAllDetails(std::vector<CatalogUpdate> &updates);
    DWORD Advance(SearchPlan &plan);
    DWORD FindUpdates(const SearchPlan &seed, std::vector<CatalogUpdate> &updates);
    DWORD QueryFiles(const std::wstring &id, std::vector<CatalogFile> &files);
    DWORD QueryFiles(const CatalogUpdate &update, std::vector<CatalogFile> &files);
    DWORD QueryOffers(SearchPlan &plan);
    DWORD Download(const CatalogFile &file, const std::wstring &path, ProgressCallback *progress);
    const std::wstring &OtherArchitectures() const;
    const std::wstring &OtherModel() const;
    unsigned Searches() const;
    void AddSearches(unsigned count);

private:
    class Sink
    {
    public:
        virtual DWORD Write(const BYTE *data, DWORD size, ULONGLONG total) = 0;
        virtual DWORD Reset() = 0;
    };

    struct Segment
    {
        Catalog *Owner;
        const std::wstring *Url;
        const std::wstring *Path;
        ULONGLONG From;
        ULONGLONG To;
        ULONGLONG Done;
        volatile LONG64 *Received;
        DWORD Error;
    };

    static DWORD WINAPI SegmentMain(LPVOID parameter);
    bool Cancelled() const;
    DWORD Finish(SearchPlan &plan) const;
    DWORD NextTerm(SearchPlan &plan) const;
    DWORD LockSearches(bool &locked);
    DWORD WaitThrottle(ULONGLONG delay);
    DWORD SendOnce(LPCWSTR verb, const std::wstring &url, const std::string &body, Sink &sink, DWORD &status,
                   LPCWSTR headers);
    DWORD Send(LPCWSTR verb, const std::wstring &url, const std::string &body, Sink &sink, LPCWSTR headers = NULL);
    DWORD Fetch(LPCWSTR verb, const std::wstring &url, const std::string &body, std::string &text,
                LPCWSTR headers = NULL);
    DWORD CallService(const std::wstring &url, const char *action, const std::string &body, std::string &text);
    DWORD OpenServiceSession();
    DWORD OpenRequest(LPCWSTR verb, const std::wstring &url, HINTERNET &connection, HINTERNET &request);
    DWORD QuerySize(const std::wstring &url, ULONGLONG &size, bool &ranges);
    DWORD FetchRange(Segment &segment, HANDLE file, DWORD &status);
    DWORD FetchSegment(Segment &segment);
    DWORD DownloadStream(const std::wstring &url, const std::wstring &path, ProgressCallback *progress);
    DWORD DownloadSegments(const std::wstring &url, const std::wstring &path, ULONGLONG size,
                           ProgressCallback *progress);

    HINTERNET m_Session;
    volatile LONG *m_Cancel;
    std::map<std::wstring, CatalogUpdate> m_Details;
    std::map<std::wstring, std::pair<std::vector<CatalogUpdate>, bool>> m_Pages;
    std::wstring m_OtherArchitectures;
    std::wstring m_OtherModel;
    ThrottleCallback *m_Throttle;
    HANDLE m_Lock;
    std::string m_Cookie;
    unsigned m_Searches;
    unsigned m_DetailWorkers;
    bool m_Wait;
    bool m_Deferred;
};

DWORD ParseResults(const std::string &html, const std::wstring &query, std::vector<CatalogUpdate> &updates,
                   size_t &rows);
std::wstring EncodeSearchPage(const std::vector<CatalogUpdate> &updates, bool last, ULONGLONG time);
bool DecodeSearchPage(const std::wstring &text, const std::wstring &query, ULONGLONG now,
                      std::vector<CatalogUpdate> &updates, bool &last);
std::string XmlText(const std::string &xml);
DWORD ParseUpdateOffers(const std::string &xml, std::vector<CatalogUpdate> &updates);
DWORD ParseFileLocations(const std::string &xml, const CatalogUpdate &update, std::vector<CatalogFile> &files);
void UseDriverVersion(CatalogUpdate &update);
std::wstring HardwareIdCore(const std::wstring &id);
std::wstring OfferedName(const CatalogUpdate &update);
std::vector<std::wstring> CatalogNarrowerTerms(const std::wstring &term, const std::vector<std::wstring> &ids);
std::vector<std::wstring> CatalogSearchTerms(const std::vector<std::wstring> &ids);
bool SupportsHardwareIds(const CatalogUpdate &update, const std::vector<std::wstring> &ids);
int HardwareIdMatch(const CatalogUpdate &update, const std::vector<std::wstring> &ids);
bool IsUnfitUpdate(HKEY root, const std::wstring &updateId, const std::wstring &hardwareId);
DWORD RememberUnfitUpdate(HKEY root, const std::wstring &updateId, const std::wstring &hardwareId);
DWORD RememberUnfitMatch(HKEY root, const std::wstring &matchingId, const std::wstring &hardwareId);
bool IsUnfitOffer(HKEY root, const CatalogUpdate &update, const std::vector<std::wstring> &ids);
struct OfferVerifier
{
    virtual ~OfferVerifier() {}
    virtual bool operator()(const CatalogUpdate &update) = 0;
};

std::wstring SubsystemVendor(const std::wstring &id);
bool SubsystemVendorMatch(const CatalogUpdate &update, const std::vector<std::wstring> &ids);
bool NeedsInfVerification(const CatalogUpdate &update, const std::vector<std::wstring> &ids);
void FilterOfferedUpdates(std::vector<CatalogUpdate> &updates, const std::vector<std::wstring> &ids,
                          OfferVerifier &verifier, size_t maxOffers = SIZE_MAX);
std::wstring TitleClass(const std::wstring &title);
bool OffersFunctionDriver(const CatalogUpdate &update);
void RankUpdates(std::vector<CatalogUpdate> &updates);
std::vector<std::pair<ULONGLONG, ULONGLONG>> DownloadRanges(ULONGLONG size);
ULONGLONG ThrottleDelay(ULONGLONG windowStart, ULONGLONG now);
ULONGLONG ThrottleWindowStart(ULONGLONG windowStart, ULONGLONG now);
ULONGLONG ThrottleJitter(ULONGLONG seed);
std::wstring NativeArchitecture();
SystemTarget CurrentSystem();
bool ArchitectureMatches(const std::wstring &architecture);
int ProductFit(const std::wstring &products, const SystemTarget &system);
int CompareVersions(const std::wstring &left, const std::wstring &right);
ULONG DateKey(const std::wstring &date);

}
