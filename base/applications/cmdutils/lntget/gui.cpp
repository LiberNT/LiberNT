/*
 * PROJECT:     ReactOS package manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     lntget package catalog window
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include "arp.hpp"
#include "category.hpp"
#include "details.hpp"
#include "gui.hpp"
#include "dependencies.hpp"
#include "http.hpp"
#include "installed.hpp"
#include "installer.hpp"
#include "manifest.hpp"
#include "opqueue.hpp"
#include "resource.h"
#include "scrollclip.hpp"
#include "util.hpp"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>

namespace lntget
{

namespace
{

enum : UINT
{
    MessageCatalogReady = WM_APP + 1,
    MessageDetailsReady = WM_APP + 2,
    MessageOperationUpdate = WM_APP + 3,
    MessageInstalledReady = WM_APP + 4,
};

enum : int
{
    IdSearch = 1001,
    IdList = 1002,
    IdTree = 1003,
    IdInfo = 1004,
    IdInstall = 1006,
    IdDownload = 1007,
    IdRefresh = 1008,
    IdOperationTitle = 1011,
    IdInstalled = 1015,
    IdAbout = 1016,
    IdHome = 1017,
    IdBrowse = 1018,
    IdQueue = 1019,
    IdBack = 1020,
    IdHomePage = 1021,
    IdHomeEdit = 1022,
    IdHomeSearch = 1023,
    IdHomeRefresh = 1024,
    IdQueuePage = 1025,
    IdQueueClear = 1026,
};

enum : UINT_PTR
{
    TimerSearch = 1,
    TimerSelect = 2,
    TimerSpinner = 3,
    TimerSize = 4,
    TimerDock = 5,
};

enum class BlockKind
{
    Title,
    Subtitle,
    Chips,
    Section,
    Body,
    Field,
    Link,
    Status,
};

struct InfoBlock
{
    BlockKind kind = BlockKind::Body;
    std::wstring label;
    std::wstring text;
    std::vector<std::wstring> chips;
    std::vector<COLORREF> chipAccents;
    COLORREF accent = 0;
    bool useAccent = false;
    bool spinner = false;
};

struct GuiPackage
{
    std::wstring name;
    std::wstring id;
    std::wstring version;
    std::wstring tagText;
    std::string utf8Id;
    std::string utf8Name;
    std::string utf8Version;
    std::string searchKey;
    std::string sortKey;
    uint8_t manifestHash[32]{};
    uint32_t categories = 0;
};

struct PreparedCatalog
{
    std::vector<GuiPackage> packages;
    std::vector<uint32_t> counts;
};

struct InstalledVersion
{
    std::wstring version;
    std::string available;
};

typedef std::map<std::string, InstalledVersion> InstalledVersions;

struct CatalogResult
{
    bool ok = false;
    std::string error;
    PreparedCatalog catalog;
    InstalledVersions installed;
};

struct DetailResult
{
    uint32_t generation = 0;
    int stage = 0;
    bool ok = false;
    std::string error;
    PackageDetails details;
    std::vector<PackageAgreement> agreements;
    std::vector<std::string> installers;
    std::string selected;
    std::string selectedArchitecture;
    std::string selectedError;
    std::string installerUrl;
    std::string installerHash;
    bool sizePending = false;
    bool sizeKnown = false;
    unsigned long long installerSize = 0;
    std::string sizeError;
};

enum class OperationStage
{
    Preparing,
    Downloading,
    Verifying,
    Downloaded,
    Installing,
    WaitingForInstall,
    Complete,
    Failed,
    NeedsAgreement,
    Cancelled,
};

struct OperationUpdate
{
    uint32_t item = 0;
    OperationStage stage = OperationStage::Preparing;
    bool install = false;
    unsigned long long received = 0;
    unsigned long long total = 0;
    DWORD exitCode = 0;
    std::string packageId;
    std::wstring packageName;
    std::wstring path;
    std::string error;
    std::vector<PackageAgreement> agreements;
};

COLORREF Blend(COLORREF front, COLORREF back, int weight)
{
    const int red = (GetRValue(front) * weight + GetRValue(back) * (255 - weight)) / 255;
    const int green = (GetGValue(front) * weight + GetGValue(back) * (255 - weight)) / 255;
    const int blue = (GetBValue(front) * weight + GetBValue(back) * (255 - weight)) / 255;
    return RGB(red, green, blue);
}

std::wstring FormatCount(unsigned long long value)
{
    std::wstring digits = DecimalWideString(value);
    std::wstring grouped;
    for (std::size_t index = 0; index < digits.size(); ++index)
    {
        if (index && !((digits.size() - index) % 3))
            grouped.push_back(L',');
        grouped.push_back(digits[index]);
    }
    return grouped;
}

std::wstring FormatByteCount(unsigned long long value)
{
    static const wchar_t *Units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    unsigned unit = 0;
    unsigned long long divisor = 1;
    while (unit + 1 < sizeof(Units) / sizeof(Units[0]) && value / divisor >= 1024)
    {
        divisor *= 1024;
        ++unit;
    }
    if (!unit) return DecimalWideString(value) + L" B";
    const unsigned long long whole = value / divisor;
    const unsigned long long tenth = (value % divisor) * 10 / divisor;
    return DecimalWideString(whole) + L"." + DecimalWideString(tenth) + L" " + Units[unit];
}

unsigned ScaleProgress(unsigned long long received, unsigned long long total, unsigned scale)
{
    if (!total)
        return 0;
    if (received >= total)
        return scale;
    return static_cast<unsigned>((static_cast<long double>(received) * scale) / total);
}

std::wstring JoinTags(const std::vector<uint32_t> &tags, const std::vector<std::wstring> &wide,
                      const std::vector<std::string> &lower, std::string &searchKey)
{
    std::wstring text;
    for (const uint32_t tag : tags)
    {
        if (tag >= wide.size())
            continue;
        if (!text.empty())
            text += L", ";
        text += wide[tag];
        searchKey.push_back('\n');
        searchKey += lower[tag];
    }
    return text;
}

void PrepareCatalog(const Catalog &catalog, PreparedCatalog &prepared)
{
    prepared.packages.clear();
    prepared.counts.assign(CategoryCount(), 0);
    prepared.packages.reserve(catalog.entries.size());
    const CategoryClassifier classifier;

    std::vector<std::wstring> wideTags;
    std::vector<std::string> loweredTags;
    wideTags.reserve(catalog.tags.size());
    loweredTags.reserve(catalog.tags.size());
    for (const std::string &tag : catalog.tags)
    {
        wideTags.push_back(WideFromUtf8(tag));
        loweredTags.push_back(AsciiLower(tag));
    }
    for (const CatalogEntry &entry : catalog.entries)
    {
        GuiPackage package;
        package.utf8Id = entry.package.id;
        package.utf8Name = entry.package.name;
        package.utf8Version = entry.package.version;
        std::memcpy(package.manifestHash, entry.package.manifestHash, sizeof(package.manifestHash));
        package.name = WideFromUtf8(entry.package.name);
        package.id = WideFromUtf8(entry.package.id);
        package.version = WideFromUtf8(entry.package.version);
        package.searchKey = AsciiLower(entry.package.id);
        package.searchKey.push_back('\n');
        package.searchKey += AsciiLower(entry.package.name);
        if (!entry.package.moniker.empty())
        {
            package.searchKey.push_back('\n');
            package.searchKey += AsciiLower(entry.package.moniker);
        }
        package.tagText = JoinTags(entry.tags, wideTags, loweredTags, package.searchKey);
        package.sortKey = AsciiLower(entry.package.name);
        package.categories = entry.tags.empty() ? classifier.ClassifyText(package.searchKey)
                                                : classifier.Classify(entry.tags, loweredTags);
        for (std::size_t index = 0; index < prepared.counts.size(); ++index)
        {
            if (package.categories & (1u << index))
                ++prepared.counts[index];
        }
        prepared.packages.push_back(package);
    }
}

void CollectInstalledVersions(SourceManager *source, InstalledVersions &versions)
{
    versions.clear();
    std::vector<InstalledPackage> packages;
    CollectInstalledPackages(source, packages);
    for (const InstalledPackage &package : packages)
    {
        /* TODO: show packaged applications as installed once the catalog can install them */
        if (!package.correlated || package.packageId.empty() || !package.entry.packageFullName.empty())
            continue;
        const auto inserted = versions.insert(std::make_pair(AsciiLower(package.packageId), InstalledVersion()));
        InstalledVersion &entry = inserted.first->second;
        if (inserted.second || CompareVersions(Utf8FromWide(package.entry.version), Utf8FromWide(entry.version)) > 0)
        {
            entry.version = package.entry.version;
            entry.available = package.available;
        }
    }
}

int RankPackage(const GuiPackage &package, const std::string &query)
{
    if (query.empty())
        return 0;
    const std::size_t split = package.searchKey.find('\n');
    const std::string id = package.searchKey.substr(0, split);
    const std::size_t nameEnd = package.searchKey.find('\n', split + 1);
    const std::string name = package.searchKey.substr(split + 1, nameEnd == std::string::npos ? std::string::npos : nameEnd - split - 1);
    if (id == query || name == query)
        return 0;
    if (name.rfind(query, 0) == 0)
        return 1;
    if (id.rfind(query, 0) == 0)
        return 2;
    if (name.find(query) != std::string::npos)
        return 3;
    if (id.find(query) != std::string::npos)
        return 4;
    return 5;
}

class Worker
{
public:
    ~Worker() { Stop(); }

    bool Start(HWND window, SourceManager *source)
    {
        window_ = window;
        source_ = source;
        InitializeCriticalSection(&lock_);
        signal_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        probeStop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!signal_ || !probeStop_)
        {
            if (signal_)
                CloseHandle(signal_);
            if (probeStop_)
                CloseHandle(probeStop_);
            signal_ = nullptr;
            probeStop_ = nullptr;
            DeleteCriticalSection(&lock_);
            return false;
        }
        thread_ = CreateThread(nullptr, 0, ThreadMain, this, 0, nullptr);
        if (!thread_)
        {
            CloseHandle(signal_);
            CloseHandle(probeStop_);
            signal_ = nullptr;
            probeStop_ = nullptr;
            DeleteCriticalSection(&lock_);
            return false;
        }
        return true;
    }

    void Stop()
    {
        if (!signal_)
            return;
        EnterCriticalSection(&lock_);
        quit_ = true;
        LeaveCriticalSection(&lock_);
        SetEvent(probeStop_);
        SetEvent(signal_);
        if (thread_)
        {
            WaitForSingleObject(thread_, INFINITE);
            CloseHandle(thread_);
            thread_ = nullptr;
        }
        CloseHandle(signal_);
        signal_ = nullptr;
        CloseHandle(probeStop_);
        probeStop_ = nullptr;
        DeleteCriticalSection(&lock_);
    }

    void RequestCatalog(bool refresh)
    {
        EnterCriticalSection(&lock_);
        catalogPending_ = true;
        catalogRefresh_ = catalogRefresh_ || refresh;
        LeaveCriticalSection(&lock_);
        SetEvent(signal_);
    }

    uint32_t RequestDetails(const PackageRecord &package)
    {
        const uint32_t generation = static_cast<uint32_t>(InterlockedIncrement(&generation_));
        EnterCriticalSection(&lock_);
        detailsPending_ = true;
        pending_ = package;
        pendingGeneration_ = generation;
        LeaveCriticalSection(&lock_);
        SetEvent(signal_);
        return generation;
    }

    void CancelDetails() { InterlockedIncrement(&generation_); }

    void RequestInstalled()
    {
        EnterCriticalSection(&lock_);
        installedPending_ = true;
        LeaveCriticalSection(&lock_);
        SetEvent(signal_);
    }

private:
    struct SizeProbeContext
    {
        HWND window = nullptr;
        HANDLE stop = nullptr;
        DetailResult *result = nullptr;
    };

    static DWORD WINAPI ThreadMain(LPVOID parameter)
    {
        static_cast<Worker *>(parameter)->Run();
        return 0;
    }

    static DWORD WINAPI SizeProbeMain(LPVOID parameter)
    {
        SizeProbeContext *context = static_cast<SizeProbeContext *>(parameter);
        unsigned long long installerSize = 0;
        HttpClient http;
        const Status status = http.ProbeContentLength(WideFromUtf8(context->result->installerUrl), installerSize);
        context->result->stage = 3;
        context->result->sizePending = false;
        if (status)
        {
            context->result->sizeKnown = true;
            context->result->installerSize = installerSize;
        }
        else
        {
            context->result->sizeError = status.message;
        }

        if (WaitForSingleObject(context->stop, 0) != WAIT_OBJECT_0 &&
            PostMessageW(context->window, MessageDetailsReady, context->result->generation,
                         reinterpret_cast<LPARAM>(context->result)))
        {
            context->result = nullptr;
        }
        CloseHandle(context->stop);
        delete context->result;
        delete context;
        return 0;
    }

    void StartSizeProbe(DetailResult *result)
    {
        HANDLE stop = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), probeStop_, GetCurrentProcess(), &stop, 0, FALSE,
                             DUPLICATE_SAME_ACCESS))
        {
            result->stage = 3;
            result->sizePending = false;
            result->sizeError = "cannot start installer size query";
            PostDetails(*result);
            delete result;
            return;
        }

        SizeProbeContext *context = new SizeProbeContext();
        context->window = window_;
        context->stop = stop;
        context->result = result;
        HANDLE thread = CreateThread(nullptr, 0, SizeProbeMain, context, 0, nullptr);
        if (!thread)
        {
            CloseHandle(stop);
            context->result->stage = 3;
            context->result->sizePending = false;
            context->result->sizeError = "cannot start installer size query";
            PostDetails(*context->result);
            delete context->result;
            delete context;
            return;
        }
        CloseHandle(thread);
    }

    uint32_t Generation() { return static_cast<uint32_t>(InterlockedCompareExchange(&generation_, 0, 0)); }

    void Run()
    {
        for (;;)
        {
            WaitForSingleObject(signal_, INFINITE);
            for (;;)
            {
                bool catalog = false;
                bool refresh = false;
                bool details = false;
                bool installed = false;
                PackageRecord package;
                uint32_t generation = 0;
                EnterCriticalSection(&lock_);
                const bool quit = quit_;
                if (catalogPending_)
                {
                    catalogPending_ = false;
                    refresh = catalogRefresh_;
                    catalogRefresh_ = false;
                    catalog = true;
                }
                else if (installedPending_)
                {
                    installedPending_ = false;
                    installed = true;
                }
                else if (detailsPending_)
                {
                    detailsPending_ = false;
                    package = pending_;
                    generation = pendingGeneration_;
                    details = true;
                }
                LeaveCriticalSection(&lock_);
                if (quit)
                    return;
                if (catalog)
                    RunCatalogJob(refresh);
                else if (installed)
                    RunInstalledJob();
                else if (details)
                    RunDetailsJob(package, generation);
                else
                    break;
            }
        }
    }

    void RunCatalogJob(bool refresh)
    {
        CatalogResult *result = new CatalogResult();
        Catalog catalog;
        Status status = refresh ? source_->Update() : source_->EnsureReady();
        if (status)
            status = source_->LoadCatalog(catalog);
        if (!status)
        {
            result->error = status.message;
        }
        else
        {
            PrepareCatalog(catalog, result->catalog);
            CollectInstalledVersions(source_, result->installed);
            result->ok = true;
        }
        if (!PostMessageW(window_, MessageCatalogReady, 0, reinterpret_cast<LPARAM>(result)))
            delete result;
    }

    void RunInstalledJob()
    {
        InstalledVersions *versions = new InstalledVersions();
        CollectInstalledVersions(source_, *versions);
        if (!PostMessageW(window_, MessageInstalledReady, 0, reinterpret_cast<LPARAM>(versions)))
            delete versions;
    }

    void PostDetails(const DetailResult &result)
    {
        DetailResult *copy = new DetailResult(result);
        if (!PostMessageW(window_, MessageDetailsReady, copy->generation, reinterpret_cast<LPARAM>(copy)))
            delete copy;
    }

    void RunDetailsJob(const PackageRecord &package, uint32_t generation)
    {
        DetailResult result;
        result.generation = generation;
        std::string yaml;
        Status status = source_->FetchInstallerManifest(package, yaml);
        if (status)
            status = ParseLocaleManifest(yaml, result.details);
        if (!status)
        {
            result.error = status.message;
            result.stage = 3;
            PostDetails(result);
            return;
        }
        result.ok = true;
        result.stage = 1;
        PostDetails(result);
        if (result.generation != Generation())
            return;

        Manifest manifest;
        if (status)
            status = ParseInstallerManifest(yaml, manifest);
        if (!status)
        {
            result.stage = 3;
            result.selectedError = status.message;
            PostDetails(result);
            return;
        }
        result.agreements = manifest.agreements;
        for (const InstallerEntry &installer : manifest.installers)
        {
            std::string entry = installer.architecture.empty() ? "unknown" : installer.architecture;
            if (!installer.type.empty())
                entry += " (" + installer.type + ")";
            if (std::find(result.installers.begin(), result.installers.end(), entry) == result.installers.end())
                result.installers.push_back(entry);
        }
        InstallerEntry selected;
        const Status selection = SelectInstaller(manifest, SelectionOptions(), selected);
        if (selection)
        {
            result.selectedArchitecture = selected.architecture.empty() ? "unknown" : selected.architecture;
            result.selected = selected.architecture + " \xc2\xb7 " + selected.type;
            result.installerUrl = selected.url;
            result.installerHash = selected.sha256;
            result.stage = 2;
            result.sizePending = true;
            PostDetails(result);
            if (result.generation != Generation())
                return;
            StartSizeProbe(new DetailResult(result));
            return;
        }
        else
        {
            result.stage = 3;
            result.selectedError = selection.message;
        }
        PostDetails(result);
    }

    HWND window_ = nullptr;
    SourceManager *source_ = nullptr;
    HANDLE thread_ = nullptr;
    HANDLE signal_ = nullptr;
    HANDLE probeStop_ = nullptr;
    CRITICAL_SECTION lock_{};
    PackageRecord pending_;
    uint32_t pendingGeneration_ = 0;
    volatile LONG generation_ = 0;
    bool quit_ = false;
    bool catalogPending_ = false;
    bool catalogRefresh_ = false;
    bool detailsPending_ = false;
    bool installedPending_ = false;
};

struct QueueJob
{
    PackageRecord package;
    bool install = false;
    bool acceptAgreements = false;
    SelectionOptions options;
    InstallerEntry installer;
    std::vector<DependencyStep> dependencies;
    std::wstring path;
};

enum class DownloadOutcome
{
    Failed,
    NeedsAgreement,
    Downloaded,
};

class OperationRunner
{
public:
    ~OperationRunner() { Stop(); }

    bool Start(HWND window, SourceManager *source)
    {
        window_ = window;
        source_ = source;
        InitializeCriticalSection(&lock_);
        downloadWake_ = CreateSemaphoreW(nullptr, 0, 0x7fffffff, nullptr);
        installWake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!downloadWake_ || !installWake_)
        {
            CloseEvents();
            DeleteCriticalSection(&lock_);
            return false;
        }
        for (unsigned index = 0; index < OperationQueue::DownloadSlots; ++index)
        {
            HANDLE thread = CreateThread(nullptr, 0, DownloadMain, this, 0, nullptr);
            if (thread)
                threads_[threadCount_++] = thread;
        }
        HANDLE thread = threadCount_ ? CreateThread(nullptr, 0, InstallMain, this, 0, nullptr) : nullptr;
        if (!thread)
        {
            started_ = true;
            Stop();
            return false;
        }
        threads_[threadCount_++] = thread;
        started_ = true;
        return true;
    }

    void Stop()
    {
        if (!started_)
            return;
        started_ = false;
        EnterCriticalSection(&lock_);
        quit_ = true;
        queue_.Cancel();
        LeaveCriticalSection(&lock_);
        ReleaseSemaphore(downloadWake_, OperationQueue::DownloadSlots, nullptr);
        SetEvent(installWake_);
        if (threadCount_)
            WaitForMultipleObjects(threadCount_, threads_, TRUE, INFINITE);
        for (unsigned index = 0; index < threadCount_; ++index)
            CloseHandle(threads_[index]);
        threadCount_ = 0;
        CloseEvents();
        DeleteCriticalSection(&lock_);
    }

    /* Returns 0 when the package is already waiting or running. */
    uint32_t Add(const PackageRecord &package, bool install, bool acceptAgreements)
    {
        assert(started_);
        QueueJob job;
        job.package = package;
        job.install = install;
        job.acceptAgreements = acceptAgreements;
        EnterCriticalSection(&lock_);
        const uint32_t id = queue_.Add(AsciiLower(package.id), install);
        if (id)
            jobs_[id] = job;
        LeaveCriticalSection(&lock_);
        if (id)
            ReleaseSemaphore(downloadWake_, 1, nullptr);
        return id;
    }

    bool Busy(const std::string &packageKey)
    {
        if (!started_)
            return false;
        EnterCriticalSection(&lock_);
        const bool busy = queue_.Busy(packageKey);
        LeaveCriticalSection(&lock_);
        return busy;
    }

    bool Idle()
    {
        if (!started_)
            return true;
        EnterCriticalSection(&lock_);
        const bool idle = queue_.Idle();
        LeaveCriticalSection(&lock_);
        return idle;
    }

private:
    class DownloadReporter : public DownloadProgressCallback, public InstallerStageCallback
    {
    public:
        DownloadReporter(OperationRunner &runner, const OperationUpdate &update) : runner_(runner), update_(update) {}

        void Progress(unsigned long long received, unsigned long long total) override
        {
            if (total)
            {
                const unsigned percent = ScaleProgress(received, total, 100);
                if (received != total && percent == lastPercent_) return;
                lastPercent_ = percent;
            }
            else if (received && received != lastReceived_ && received - lastReceived_ < 256 * 1024)
            {
                return;
            }
            lastReceived_ = received;
            OperationUpdate current = update_;
            current.stage = OperationStage::Downloading;
            current.received = received;
            current.total = total;
            runner_.Post(current);
        }

        void Stage(InstallerDownloadStage value) override
        {
            if (value == InstallerDownloadStage::Verified) return;
            OperationUpdate current = update_;
            current.stage = value == InstallerDownloadStage::Verifying ? OperationStage::Verifying : OperationStage::Downloading;
            runner_.Post(current);
        }

    private:
        OperationRunner &runner_;
        const OperationUpdate &update_;
        unsigned lastPercent_ = 101;
        unsigned long long lastReceived_ = 0;
    };

    class InstallWait : public InstallLockWait
    {
    public:
        InstallWait(OperationRunner &runner, const OperationUpdate &update) : runner_(runner), update_(update) {}

        void Waiting() override
        {
            OperationUpdate current = update_;
            current.stage = OperationStage::WaitingForInstall;
            runner_.Post(current);
        }

        void Acquired() override
        {
            runner_.Post(update_);
        }

    private:
        OperationRunner &runner_;
        const OperationUpdate &update_;
    };

    static DWORD WINAPI DownloadMain(LPVOID parameter)
    {
        static_cast<OperationRunner *>(parameter)->DownloadLoop();
        return 0;
    }

    static DWORD WINAPI InstallMain(LPVOID parameter)
    {
        static_cast<OperationRunner *>(parameter)->InstallLoop();
        return 0;
    }

    void CloseEvents()
    {
        if (downloadWake_)
            CloseHandle(downloadWake_);
        if (installWake_)
            CloseHandle(installWake_);
        downloadWake_ = nullptr;
        installWake_ = nullptr;
    }

    void Post(const OperationUpdate &update)
    {
        OperationUpdate *copy = new OperationUpdate(update);
        if (!PostMessageW(window_, MessageOperationUpdate, copy->item, reinterpret_cast<LPARAM>(copy)))
            delete copy;
    }

    void PostInstalledVersions()
    {
        InstalledVersions *versions = new InstalledVersions();
        CollectInstalledVersions(source_, *versions);
        if (!PostMessageW(window_, MessageInstalledReady, 0, reinterpret_cast<LPARAM>(versions)))
            delete versions;
    }

    void DownloadLoop()
    {
        for (;;)
        {
            uint32_t id = 0;
            QueueJob job;
            EnterCriticalSection(&lock_);
            const bool quit = quit_;
            const bool started = !quit && queue_.NextDownload(id);
            if (started)
                job = jobs_[id];
            LeaveCriticalSection(&lock_);
            if (quit)
                return;
            if (!started)
            {
                WaitForSingleObject(downloadWake_, INFINITE);
                continue;
            }

            OperationUpdate update;
            update.item = id;
            update.install = job.install;
            update.packageId = job.package.id;
            update.packageName = WideFromUtf8(job.package.name);
            const DownloadOutcome outcome = Download(job, update);

            if (outcome == DownloadOutcome::Downloaded && job.install)
            {
                update.stage = OperationStage::Downloaded;
                Post(update);
            }
            EnterCriticalSection(&lock_);
            assert(queue_.State(id) == QueueState::Downloading);
            if (outcome == DownloadOutcome::NeedsAgreement)
                queue_.DownloadNeedsAgreement(id);
            else
                queue_.DownloadDone(id, outcome == DownloadOutcome::Downloaded);
            const QueueState state = queue_.State(id);
            if (state == QueueState::Downloaded)
                jobs_[id] = job;
            else
                jobs_.erase(id);
            LeaveCriticalSection(&lock_);

            if (state == QueueState::Downloaded)
            {
                SetEvent(installWake_);
                continue;
            }
            if (outcome == DownloadOutcome::Downloaded)
            {
                update.stage = state == QueueState::Cancelled ? OperationStage::Cancelled : OperationStage::Complete;
                update.received = update.total = 1;
                Post(update);
                if (state == QueueState::Done)
                    std::printf("LNTGET_GUI_DOWNLOAD_DONE id=%s\n", job.package.id.c_str());
                continue;
            }
            Post(update);
        }
    }

    DownloadOutcome Fail(OperationUpdate &update, const Status &status)
    {
        update.stage = OperationStage::Failed;
        update.error = status.message;
        return DownloadOutcome::Failed;
    }

    DownloadOutcome Download(QueueJob &job, OperationUpdate &update)
    {
        update.stage = OperationStage::Preparing;
        Post(update);

        std::string yaml;
        Status status = source_->FetchInstallerManifest(job.package, yaml);
        Manifest manifest;
        if (status) status = ParseInstallerManifest(yaml, manifest);
        if (status && (!AsciiEquals(job.package.id, manifest.id) || job.package.version != manifest.version))
            status = Status::Fail(ERROR_BAD_FORMAT, "manifest identity does not match the source index");

        job.options.downloadOnly = !job.install;
        job.options.acceptPackageAgreements = job.acceptAgreements;
        if (status) status = SelectInstaller(manifest, job.options, job.installer);
        if (status && job.install) status = PlanPackageDependencies(*source_, job.installer, job.options, job.dependencies);
        if (!status)
            return Fail(update, status);

        if (!job.acceptAgreements)
        {
            update.agreements = manifest.agreements;
            for (const DependencyStep &step : job.dependencies)
            {
                for (PackageAgreement agreement : step.manifest.agreements)
                {
                    agreement.label = step.package.name + " (dependency)" + (agreement.label.empty() ? "" : ": " + agreement.label);
                    update.agreements.push_back(agreement);
                }
            }
            if (!update.agreements.empty())
            {
                update.stage = OperationStage::NeedsAgreement;
                return DownloadOutcome::NeedsAgreement;
            }
        }

        DownloadReporter progress(*this, update);
        InstallerService service;
        status = service.Download(job.package, job.installer, nullptr, job.path, &progress, &progress);
        if (!status)
            return Fail(update, status);
        update.path = job.path;
        return DownloadOutcome::Downloaded;
    }

    void InstallLoop()
    {
        for (;;)
        {
            uint32_t id = 0;
            QueueJob job;
            EnterCriticalSection(&lock_);
            const bool quit = quit_;
            const bool started = !quit && queue_.NextInstall(id);
            if (started)
                job = jobs_[id];
            LeaveCriticalSection(&lock_);
            if (quit)
                return;
            if (!started)
            {
                WaitForSingleObject(installWake_, INFINITE);
                continue;
            }

            OperationUpdate update;
            update.item = id;
            update.install = true;
            update.packageId = job.package.id;
            update.packageName = WideFromUtf8(job.package.name);
            update.path = job.path;
            update.stage = OperationStage::Installing;
            Post(update);

            InstallWait wait(*this, update);
            Status status = InstallDependencyPlan(*source_, job.dependencies, job.options, &wait);
            if (status)
            {
                InstallerService service;
                DWORD exitCode = 0;
                status = service.Install(job.package, job.installer, job.path, InstallMode::Default, exitCode, nullptr, &wait);
                update.exitCode = exitCode;
            }
            PostInstalledVersions();

            EnterCriticalSection(&lock_);
            queue_.InstallDone(id, static_cast<bool>(status));
            jobs_.erase(id);
            LeaveCriticalSection(&lock_);

            if (!status)
            {
                update.stage = OperationStage::Failed;
                update.error = status.message;
                Post(update);
                continue;
            }
            update.stage = OperationStage::Complete;
            update.received = update.total = 1;
            Post(update);
            std::printf("LNTGET_GUI_INSTALL_DONE id=%s\n", job.package.id.c_str());
        }
    }

    HWND window_ = nullptr;
    SourceManager *source_ = nullptr;
    CRITICAL_SECTION lock_{};
    HANDLE downloadWake_ = nullptr;
    HANDLE installWake_ = nullptr;
    HANDLE threads_[OperationQueue::DownloadSlots + 1]{};
    unsigned threadCount_ = 0;
    bool started_ = false;
    bool quit_ = false;
    OperationQueue queue_;
    std::map<uint32_t, QueueJob> jobs_;
};


enum Glyph : int
{
    GlyphHome,
    GlyphBrowse,
    GlyphInstalled,
    GlyphQueue,
    GlyphAbout,
    GlyphRefresh,
    GlyphSearch,
    GlyphBack,
    GlyphMinimize,
    GlyphMaximize,
    GlyphRestore,
    GlyphClose,
    GlyphCount,
};

/* One frame of a Fluent icon, kept as its alpha coverage so it can be drawn in any color. */
struct GlyphImage
{
    int size = 0;
    std::vector<uint8_t> alpha;
};

GlyphImage LoadGlyph(int resource, int wanted)
{
    GlyphImage glyph;
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC info = FindResourceW(module, MAKEINTRESOURCEW(resource), MAKEINTRESOURCEW(10));
    HGLOBAL handle = info ? LoadResource(module, info) : nullptr;
    const uint8_t *data = handle ? static_cast<const uint8_t *>(LockResource(handle)) : nullptr;
    const DWORD length = info ? SizeofResource(module, info) : 0;
    if (!data || length < 6)
        return glyph;
    const unsigned count = data[4] | (data[5] << 8);
    int best = -1;
    unsigned bestOffset = 0;
    for (unsigned index = 0; index < count && 6 + 16 * (index + 1) <= length; ++index)
    {
        const uint8_t *entry = data + 6 + 16 * index;
        const int size = entry[0] ? entry[0] : 256;
        const unsigned offset = entry[12] | (entry[13] << 8) | (entry[14] << 16) | (static_cast<unsigned>(entry[15]) << 24);
        if (size > 64)
            continue;
        if (best < 0 || std::abs(size - wanted) < std::abs(best - wanted) || (std::abs(size - wanted) == std::abs(best - wanted) && size < best))
        {
            best = size;
            bestOffset = offset;
        }
    }
    if (best < 0 || bestOffset + sizeof(BITMAPINFOHEADER) > length)
        return glyph;
    BITMAPINFOHEADER header;
    std::memcpy(&header, data + bestOffset, sizeof(header));
    const std::size_t pixels = static_cast<std::size_t>(best) * best * 4;
    if (header.biBitCount != 32 || header.biWidth != best || bestOffset + header.biSize + pixels > length)
        return glyph;
    const uint8_t *bits = data + bestOffset + header.biSize;
    glyph.size = best;
    glyph.alpha.resize(static_cast<std::size_t>(best) * best);
    for (int y = 0; y < best; ++y)
    {
        for (int x = 0; x < best; ++x)
            glyph.alpha[static_cast<std::size_t>(y) * best + x] = bits[(static_cast<std::size_t>(best - 1 - y) * best + x) * 4 + 3];
    }
    return glyph;
}

void DrawGlyph(HDC dc, const GlyphImage &glyph, int centerX, int centerY, COLORREF color)
{
    if (!glyph.size)
        return;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = glyph.size;
    info.bmiHeader.biHeight = -glyph.size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap)
        return;
    uint8_t *out = static_cast<uint8_t *>(bits);
    for (std::size_t index = 0; index < glyph.alpha.size(); ++index)
    {
        const unsigned alpha = glyph.alpha[index];
        out[index * 4 + 0] = static_cast<uint8_t>(GetBValue(color) * alpha / 255);
        out[index * 4 + 1] = static_cast<uint8_t>(GetGValue(color) * alpha / 255);
        out[index * 4 + 2] = static_cast<uint8_t>(GetRValue(color) * alpha / 255);
        out[index * 4 + 3] = static_cast<uint8_t>(alpha);
    }
    HDC memory = CreateCompatibleDC(dc);
    HGDIOBJ previous = SelectObject(memory, bitmap);
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    GdiAlphaBlend(dc, centerX - glyph.size / 2, centerY - glyph.size / 2, glyph.size, glyph.size, memory, 0, 0, glyph.size,
                  glyph.size, blend);
    SelectObject(memory, previous);
    DeleteDC(memory);
    DeleteObject(bitmap);
}

void FillSolid(HDC dc, const RECT &rect, COLORREF color)
{
    const COLORREF previous = SetBkColor(dc, color);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rect, nullptr, 0, nullptr);
    SetBkColor(dc, previous);
}

unsigned CircleCoverage(int x, int y, int center, int radius)
{
    const int limit = radius * 16;
    unsigned covered = 0;
    for (int row = 0; row < 8; ++row)
    {
        const int dy = (y - center) * 16 + row * 2 + 1;
        for (int column = 0; column < 8; ++column)
        {
            const int dx = (x - center) * 16 + column * 2 + 1;
            if (dx * dx + dy * dy <= limit * limit)
                ++covered;
        }
    }
    return covered;
}

void FillRound(HDC dc, const RECT &rect, int radius, COLORREF fill, COLORREF border)
{
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0)
        return;
    radius = std::max(0, std::min(radius, std::min(width, height) / 2));

    FillSolid(dc, RECT{rect.left + radius, rect.top, rect.right - radius, rect.top + 1}, border);
    FillSolid(dc, RECT{rect.left + radius, rect.bottom - 1, rect.right - radius, rect.bottom}, border);
    FillSolid(dc, RECT{rect.left, rect.top + radius, rect.left + 1, rect.bottom - radius}, border);
    FillSolid(dc, RECT{rect.right - 1, rect.top + radius, rect.right, rect.bottom - radius}, border);
    const int inset = std::max(1, radius);
    FillSolid(dc, RECT{rect.left + inset, rect.top + 1, rect.right - inset, rect.top + inset}, fill);
    FillSolid(dc, RECT{rect.left + 1, rect.top + inset, rect.right - 1, rect.bottom - inset}, fill);
    FillSolid(dc, RECT{rect.left + inset, rect.bottom - inset, rect.right - inset, rect.bottom - 1}, fill);
    if (!radius)
        return;

    const int size = radius * 2;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap)
        return;
    uint8_t *out = static_cast<uint8_t *>(bits);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x, out += 4)
        {
            const unsigned outer = CircleCoverage(x, y, radius, radius);
            const unsigned inner = CircleCoverage(x, y, radius, radius - 1);
            const unsigned edge = outer - inner;
            out[0] = static_cast<uint8_t>((GetBValue(fill) * inner + GetBValue(border) * edge) / 64);
            out[1] = static_cast<uint8_t>((GetGValue(fill) * inner + GetGValue(border) * edge) / 64);
            out[2] = static_cast<uint8_t>((GetRValue(fill) * inner + GetRValue(border) * edge) / 64);
            out[3] = static_cast<uint8_t>(255 * outer / 64);
        }
    }
    HDC memory = CreateCompatibleDC(dc);
    HGDIOBJ previous = SelectObject(memory, bitmap);
    const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const int right = rect.right - radius;
    const int bottom = rect.bottom - radius;
    GdiAlphaBlend(dc, rect.left, rect.top, radius, radius, memory, 0, 0, radius, radius, blend);
    GdiAlphaBlend(dc, right, rect.top, radius, radius, memory, radius, 0, radius, radius, blend);
    GdiAlphaBlend(dc, rect.left, bottom, radius, radius, memory, 0, radius, radius, radius, blend);
    GdiAlphaBlend(dc, right, bottom, radius, radius, memory, radius, radius, radius, radius, blend);
    SelectObject(memory, previous);
    DeleteDC(memory);
    DeleteObject(bitmap);
}

int Luminance(COLORREF color)
{
    return (GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114) / 1000;
}

struct Theme
{
    HFONT ui = nullptr;
    HFONT bold = nullptr;
    HFONT title = nullptr;
    HFONT mini = nullptr;
    HFONT semibold = nullptr;
    HFONT heading = nullptr;
    HFONT label = nullptr;
    HFONT tiny = nullptr;
    HFONT tile = nullptr;
    HFONT tileSmall = nullptr;
    HBRUSH windowBrush = nullptr;
    HBRUSH chromeBrush = nullptr;
    HBRUSH pillBrush = nullptr;
    HICON mark = nullptr;
    GlyphImage glyphs[GlyphCount];
    GlyphImage smallGlyphs[GlyphCount];
    int uiHeight = 16;
    int titleHeight = 22;
    int miniHeight = 14;
    int headingHeight = 34;
    int labelHeight = 16;
    int smallHeight = 14;
    int scale = 100;
    COLORREF window = 0;
    COLORREF text = 0;
    COLORREF dim = 0;
    COLORREF accent = 0;
    COLORREF chip = 0;
    COLORREF line = 0;
    COLORREF chrome = 0;
    COLORREF card = 0;
    COLORREF cardBorder = 0;
    COLORREF selectedCard = 0;
    COLORREF selectedBorder = 0;
    COLORREF pill = 0;
    COLORREF pillBorder = 0;
    COLORREF hover = 0;
    COLORREF railActive = 0;
    COLORREF onAccent = 0;
    COLORREF accentText = 0;
    COLORREF fillProgress = 0;
    COLORREF fillBusy = 0;
    COLORREF dock = 0;
    COLORREF dockBorder = 0;
    COLORREF dockRow = 0;
    COLORREF success = 0;
    COLORREF danger = 0;
    COLORREF thumb = 0;
    COLORREF thumbHot = 0;
    COLORREF closeHover = RGB(0xC4, 0x2B, 0x1C);

    int Px(int value) const { return MulDiv(value, scale, 100); }

    HFONT Font(const LOGFONTW &base, int pixels, int weight)
    {
        LOGFONTW variant = base;
        variant.lfHeight = -Px(pixels);
        variant.lfWeight = weight;
        return CreateFontIndirectW(&variant);
    }

    void Create()
    {
        HDC screen = GetDC(nullptr);
        scale = MulDiv(GetDeviceCaps(screen, LOGPIXELSY), 100, 96);
        LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_LNTGET), Px(18), Px(18), &mark);

        LOGFONTW base{};
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
            base = metrics.lfMessageFont;
        else
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(base), &base);

        ui = Font(base, 13, FW_NORMAL);
        bold = Font(base, 13, FW_BOLD);
        semibold = Font(base, 13, FW_SEMIBOLD);
        title = Font(base, 20, FW_SEMIBOLD);
        heading = Font(base, 26, FW_SEMIBOLD);
        label = Font(base, 12, FW_NORMAL);
        mini = Font(base, 12, FW_NORMAL);
        tiny = Font(base, 11, FW_NORMAL);
        tile = Font(base, 15, FW_SEMIBOLD);
        tileSmall = Font(base, 11, FW_SEMIBOLD);

        TEXTMETRICW metric{};
        HGDIOBJ previous = SelectObject(screen, ui);
        GetTextMetricsW(screen, &metric);
        uiHeight = metric.tmHeight;
        SelectObject(screen, title);
        GetTextMetricsW(screen, &metric);
        titleHeight = metric.tmHeight;
        SelectObject(screen, mini);
        GetTextMetricsW(screen, &metric);
        miniHeight = metric.tmHeight;
        labelHeight = metric.tmHeight;
        SelectObject(screen, heading);
        GetTextMetricsW(screen, &metric);
        headingHeight = metric.tmHeight;
        SelectObject(screen, tiny);
        GetTextMetricsW(screen, &metric);
        smallHeight = metric.tmHeight;
        SelectObject(screen, previous);
        ReleaseDC(nullptr, screen);

        window = GetSysColor(COLOR_WINDOW);
        text = GetSysColor(COLOR_WINDOWTEXT);
        accent = GetSysColor(COLOR_HOTLIGHT);
        const bool dark = Luminance(window) < 128;
        dim = Blend(text, window, 160);
        chip = Blend(text, window, 30);
        line = Blend(text, window, 40);
        chrome = Blend(RGB(0, 0, 0), window, dark ? 40 : 14);
        card = Blend(text, window, 10);
        cardBorder = Blend(text, window, 24);
        selectedCard = Blend(accent, window, 48);
        selectedBorder = Blend(accent, window, 110);
        pill = Blend(text, window, 14);
        pillBorder = Blend(text, window, 34);
        hover = Blend(text, window, 22);
        thumb = Blend(text, window, 110);
        thumbHot = Blend(text, window, 150);
        railActive = Blend(text, window, 16);
        onAccent = Luminance(accent) > 140 ? RGB(0, 0, 0) : RGB(255, 255, 255);
        accentText = dark ? Blend(accent, RGB(255, 255, 255), 150) : accent;
        fillProgress = Blend(accent, window, 64);
        fillBusy = Blend(accent, window, 36);
        dock = Blend(text, window, 16);
        dockBorder = Blend(text, window, 46);
        dockRow = Blend(text, window, 26);
        success = dark ? RGB(0x6C, 0xCB, 0x5F) : RGB(0x0F, 0x7B, 0x0F);
        danger = dark ? RGB(0xFF, 0x99, 0xA4) : RGB(0xC4, 0x2B, 0x1C);
        windowBrush = CreateSolidBrush(window);
        chromeBrush = CreateSolidBrush(chrome);
        pillBrush = CreateSolidBrush(pill);

        for (int index = 0; index < GlyphCount; ++index)
        {
            glyphs[index] = LoadGlyph(IDR_GLYPH_FIRST + index, Px(20));
            smallGlyphs[index] = LoadGlyph(IDR_GLYPH_FIRST + index, Px(16));
        }
    }

    void Destroy()
    {
        HFONT *const fonts[] = {&ui, &bold, &title, &mini, &semibold, &heading, &label, &tiny, &tile, &tileSmall};
        for (HFONT *font : fonts)
        {
            if (*font)
                DeleteObject(*font);
            *font = nullptr;
        }
        HBRUSH *const brushes[] = {&windowBrush, &chromeBrush, &pillBrush};
        for (HBRUSH *brush : brushes)
        {
            if (*brush)
                DeleteObject(*brush);
            *brush = nullptr;
        }
        if (mark)
            DestroyIcon(mark);
        mark = nullptr;
    }
};

struct ScrollStrip
{
    HWND window = nullptr;
    HWND target = nullptr;
    const Theme *theme = nullptr;
    SCROLLINFO shown{};
    bool active = false;
    bool hot = false;
    bool dragging = false;
    int grip = 0;
};

struct InfoPane
{
    HWND window = nullptr;
    ScrollStrip strip;
    Theme *theme = nullptr;
    std::vector<InfoBlock> blocks;
    std::vector<std::pair<RECT, std::wstring>> links;
    int scroll = 0;
    int content = 0;
    int spinner = 0;
};

int MeasureText(HDC dc, const std::wstring &text, int width, UINT flags)
{
    if (text.empty())
        return 0;
    RECT rect{0, 0, width, 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect, flags | DT_CALCRECT);
    return rect.bottom - rect.top;
}

void DrawSpinner(HDC dc, const RECT &bounds, const Theme &theme, int phase)
{
    static const int SineTable[8] = {0, 707, 1000, 707, 0, -707, -1000, -707};
    const int size = bounds.right - bounds.left;
    const int radius = size / 2 - theme.Px(2);
    const int centreX = bounds.left + size / 2;
    const int centreY = bounds.top + size / 2;
    const int dot = std::max(2, theme.Px(2));
    HGDIOBJ pen = SelectObject(dc, GetStockObject(NULL_PEN));
    for (int index = 0; index < 8; ++index)
    {
        const int x = centreX + radius * SineTable[index] / 1000;
        const int y = centreY - radius * SineTable[(index + 2) % 8] / 1000;
        const int age = (index - phase + 8) % 8;
        const int weight = 40 + (7 - age) * 26;
        HBRUSH brush = CreateSolidBrush(Blend(theme.accent, theme.window, weight));
        HGDIOBJ previous = SelectObject(dc, brush);
        Ellipse(dc, x - dot, y - dot, x + dot, y + dot);
        SelectObject(dc, previous);
        DeleteObject(brush);
    }
    SelectObject(dc, pen);
}

int RenderInfo(HDC dc, InfoPane &pane, int width, int originY, bool draw)
{
    const Theme &theme = *pane.theme;
    const int pad = theme.Px(14);
    const int inner = std::max(theme.Px(60), width - pad * 2);
    const int labelWidth = theme.Px(94);
    int y = originY + pad;
    if (draw)
        pane.links.clear();

    for (const InfoBlock &block : pane.blocks)
    {
        switch (block.kind)
        {
            case BlockKind::Title:
            {
                SelectObject(dc, theme.title);
                RECT rect{pad, y, pad + inner, y + theme.titleHeight};
                if (draw)
                {
                    SetTextColor(dc, theme.text);
                    DrawTextW(dc, block.text.c_str(), -1, &rect, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
                y += theme.titleHeight + theme.Px(3);
                break;
            }
            case BlockKind::Subtitle:
            {
                SelectObject(dc, theme.mini);
                RECT rect{pad, y, pad + inner, y + theme.miniHeight};
                if (draw)
                {
                    SetTextColor(dc, theme.dim);
                    DrawTextW(dc, block.text.c_str(), -1, &rect, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
                y += theme.miniHeight + theme.Px(10);
                break;
            }
            case BlockKind::Chips:
            {
                SelectObject(dc, theme.mini);
                const int chipHeight = theme.miniHeight + theme.Px(7);
                const int gap = theme.Px(6);
                int x = pad;
                int rows = block.chips.empty() ? 0 : 1;
                for (std::size_t chipIndex = 0; chipIndex < block.chips.size(); ++chipIndex)
                {
                    const std::wstring &chip = block.chips[chipIndex];
                    SIZE extent{};
                    GetTextExtentPoint32W(dc, chip.c_str(), static_cast<int>(chip.size()), &extent);
                    int chipWidth = extent.cx + theme.Px(16);
                    if (chipWidth > inner)
                        chipWidth = inner;
                    if (x + chipWidth > pad + inner && x > pad)
                    {
                        x = pad;
                        y += chipHeight + gap;
                        ++rows;
                    }
                    if (draw)
                    {
                        const bool coloured = chipIndex < block.chipAccents.size();
                        const COLORREF tint = coloured ? block.chipAccents[chipIndex] : block.accent;
                        const COLORREF fill = coloured || block.useAccent ? Blend(tint, theme.window, 55) : theme.chip;
                        FillRound(dc, RECT{x, y, x + chipWidth, y + chipHeight}, theme.Px(4), fill, fill);
                        RECT rect{x + theme.Px(8), y, x + chipWidth - theme.Px(8), y + chipHeight};
                        SetTextColor(dc, coloured || block.useAccent ? Blend(tint, theme.text, 150) : Blend(theme.text, theme.window, 210));
                        DrawTextW(dc, chip.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                    }
                    x += chipWidth + gap;
                }
                if (rows)
                    y += chipHeight + theme.Px(8);
                break;
            }
            case BlockKind::Section:
            {
                SelectObject(dc, theme.bold);
                y += theme.Px(10);
                RECT rect{pad, y, pad + inner, y + theme.uiHeight};
                if (draw)
                {
                    SetTextColor(dc, theme.dim);
                    DrawTextW(dc, block.text.c_str(), -1, &rect, DT_SINGLELINE | DT_NOPREFIX);
                }
                y += theme.uiHeight + theme.Px(4);
                if (draw)
                {
                    HBRUSH brush = CreateSolidBrush(theme.line);
                    RECT separator{pad, y, pad + inner, y + 1};
                    FillRect(dc, &separator, brush);
                    DeleteObject(brush);
                }
                y += theme.Px(8);
                break;
            }
            case BlockKind::Body:
            {
                SelectObject(dc, theme.ui);
                const int height = MeasureText(dc, block.text, inner, DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
                RECT rect{pad, y, pad + inner, y + height};
                if (draw)
                {
                    SetTextColor(dc, block.useAccent ? block.accent : theme.text);
                    DrawTextW(dc, block.text.c_str(), -1, &rect, DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS);
                }
                y += height + theme.Px(7);
                break;
            }
            case BlockKind::Field:
            case BlockKind::Link:
            {
                SelectObject(dc, theme.ui);
                const int valueWidth = std::max(theme.Px(40), inner - labelWidth);
                const int height = std::max(theme.uiHeight, MeasureText(dc, block.text, valueWidth, DT_WORDBREAK | DT_NOPREFIX));
                if (draw)
                {
                    SelectObject(dc, theme.mini);
                    SetTextColor(dc, theme.dim);
                    RECT label{pad, y, pad + labelWidth - theme.Px(8), y + theme.uiHeight};
                    DrawTextW(dc, block.label.c_str(), -1, &label, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(dc, theme.ui);
                    SetTextColor(dc, block.kind == BlockKind::Link ? theme.accent : theme.text);
                    RECT value{pad + labelWidth, y, pad + labelWidth + valueWidth, y + height};
                    DrawTextW(dc, block.text.c_str(), -1, &value, DT_WORDBREAK | DT_NOPREFIX);
                    if (block.kind == BlockKind::Link)
                        pane.links.push_back(std::make_pair(value, block.text));
                }
                y += height + theme.Px(5);
                break;
            }
            case BlockKind::Status:
            {
                SelectObject(dc, theme.ui);
                const int box = theme.Px(18);
                const int height = std::max(theme.uiHeight, box);
                if (draw)
                {
                    int textLeft = pad;
                    if (block.spinner)
                    {
                        RECT bounds{pad, y + (height - box) / 2, pad + box, y + (height - box) / 2 + box};
                        DrawSpinner(dc, bounds, theme, pane.spinner);
                        textLeft = pad + box + theme.Px(9);
                    }
                    SetTextColor(dc, block.useAccent ? block.accent : theme.dim);
                    RECT rect{textLeft, y, pad + inner, y + height};
                    DrawTextW(dc, block.text.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
                y += height + theme.Px(6);
                break;
            }
        }
    }
    return y - originY + pad;
}

SCROLLINFO ReadScroll(HWND target)
{
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    GetScrollInfo(target, SB_VERT, &info);
    return info;
}

int ScrollRoom(const SCROLLINFO &info)
{
    return info.nMax - info.nMin + 1 - static_cast<int>(info.nPage);
}

RECT ThumbRect(const ScrollStrip &strip, const SCROLLINFO &info)
{
    RECT client{};
    GetClientRect(strip.window, &client);
    const int room = ScrollRoom(info);
    if (room <= 0 || !info.nPage)
        return RECT{};
    const int length = std::min(static_cast<int>(client.bottom),
                                std::max(strip.theme->Px(28), MulDiv(client.bottom, info.nPage, info.nMax - info.nMin + 1)));
    const int top = MulDiv(client.bottom - length, std::min(info.nPos - info.nMin, room), room);
    const int width = strip.theme->Px(strip.hot || strip.dragging ? 8 : 4);
    const int left = (client.right - width) / 2;
    return RECT{left, top, left + width, top + length};
}

void UpdateStrip(ScrollStrip &strip)
{
    if (!strip.window)
        return;
    const SCROLLINFO info = ReadScroll(strip.target);
    const bool visible = strip.active && (GetWindowLongPtrW(strip.target, GWL_STYLE) & WS_VISIBLE) && ScrollRoom(info) > 0;
    const bool shown = (GetWindowLongPtrW(strip.window, GWL_STYLE) & WS_VISIBLE) != 0;
    if (visible != shown)
        ShowWindow(strip.window, visible ? SW_SHOWNA : SW_HIDE);
    if (info.nMin != strip.shown.nMin || info.nMax != strip.shown.nMax || info.nPage != strip.shown.nPage || info.nPos != strip.shown.nPos)
    {
        strip.shown = info;
        InvalidateRect(strip.window, nullptr, FALSE);
    }
}

void ScrollTarget(ScrollStrip &strip, int position)
{
    const SCROLLINFO info = ReadScroll(strip.target);
    position = std::max(info.nMin, std::min(position, info.nMin + std::max(0, ScrollRoom(info))));
    if (position == info.nPos)
        return;
    const int id = GetDlgCtrlID(strip.target);
    if (id == IdList)
    {
        RECT item{};
        ListView_GetItemRect(strip.target, info.nPos, &item, LVIR_BOUNDS);
        SendMessageW(strip.target, LVM_SCROLL, 0, (position - info.nPos) * (item.bottom - item.top));
    }
    else if (id == IdTree)
    {
        SendMessageW(strip.target, LB_SETTOPINDEX, position, 0);
    }
    else
    {
        SendMessageW(strip.target, WM_VSCROLL, MAKEWPARAM(SB_THUMBTRACK, position), 0);
    }
    UpdateStrip(strip);
}

LRESULT CALLBACK StripProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    ScrollStrip *strip = reinterpret_cast<ScrollStrip *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!strip)
        return DefWindowProcW(window, message, wParam, lParam);
    const int y = static_cast<short>(HIWORD(lParam));
    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            RECT client{};
            GetClientRect(window, &client);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, std::max(1L, client.right), std::max(1L, client.bottom));
            HGDIOBJ previous = SelectObject(memory, bitmap);
            FillSolid(memory, client, strip->theme->window);
            const RECT thumb = ThumbRect(*strip, ReadScroll(strip->target));
            const COLORREF color = strip->hot || strip->dragging ? strip->theme->thumbHot : strip->theme->thumb;
            FillRound(memory, thumb, (thumb.right - thumb.left) / 2, color, color);
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, previous);
            DeleteObject(bitmap);
            DeleteDC(memory);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_LBUTTONDOWN:
        {
            const SCROLLINFO info = ReadScroll(strip->target);
            const RECT thumb = ThumbRect(*strip, info);
            if (y >= thumb.top && y < thumb.bottom)
            {
                strip->dragging = true;
                strip->grip = y - thumb.top;
                SetCapture(window);
            }
            else
            {
                const int page = std::max(1, static_cast<int>(info.nPage) - 1);
                ScrollTarget(*strip, info.nPos + (y < thumb.top ? -page : page));
            }
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!strip->hot)
            {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
                strip->hot = TrackMouseEvent(&track) != FALSE;
                InvalidateRect(window, nullptr, FALSE);
            }
            if (strip->dragging)
            {
                const SCROLLINFO info = ReadScroll(strip->target);
                const RECT thumb = ThumbRect(*strip, info);
                RECT client{};
                GetClientRect(window, &client);
                const int travel = client.bottom - (thumb.bottom - thumb.top);
                if (travel > 0)
                    ScrollTarget(*strip, info.nMin + MulDiv(std::max(0, std::min(y - strip->grip, travel)), ScrollRoom(info), travel));
            }
            return 0;
        case WM_MOUSELEAVE:
            strip->hot = false;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            if (strip->dragging)
                ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            strip->dragging = false;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL:
            return SendMessageW(strip->target, message, wParam, lParam);
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

bool PlaceScrolled(ScrollStrip &strip, const RECT &rect, int stripLeft)
{
    strip.active = PlaceWithoutScrollBar(strip.target, strip.window, rect);
    if (strip.window)
        MoveWindow(strip.window, stripLeft, rect.top, strip.theme->Px(12), rect.bottom - rect.top, TRUE);
    UpdateStrip(strip);
    return strip.active;
}

void UpdateInfoScroll(InfoPane &pane)
{
    RECT client{};
    GetClientRect(pane.window, &client);
    const int page = client.bottom - client.top;
    if (pane.scroll > pane.content - page)
        pane.scroll = pane.content - page;
    if (pane.scroll < 0)
        pane.scroll = 0;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    info.nMin = 0;
    info.nMax = pane.content > 0 ? pane.content - 1 : 0;
    info.nPage = static_cast<UINT>(page > 0 ? page : 1);
    info.nPos = pane.scroll;
    SetScrollInfo(pane.window, SB_VERT, &info, TRUE);
    UpdateStrip(pane.strip);
}

void PaintInfo(InfoPane &pane)
{
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(pane.window, &paint);
    RECT client{};
    GetClientRect(pane.window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0)
    {
        EndPaint(pane.window, &paint);
        return;
    }

    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    FillRect(memory, &client, pane.theme->windowBrush);
    SetBkMode(memory, TRANSPARENT);

    if (pane.blocks.empty())
    {
        SelectObject(memory, pane.theme->ui);
        SetTextColor(memory, pane.theme->dim);
        RECT rect = client;
        DrawTextW(memory, L"Select a package to read its description.", -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    else
    {
        RenderInfo(memory, pane, width, -pane.scroll, true);
    }

    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
    EndPaint(pane.window, &paint);
}

void RelayoutInfo(InfoPane &pane)
{
    RECT client{};
    GetClientRect(pane.window, &client);
    HDC dc = GetDC(pane.window);
    HGDIOBJ previous = SelectObject(dc, pane.theme->ui);
    pane.content = RenderInfo(dc, pane, client.right - client.left, 0, false);
    SelectObject(dc, previous);
    ReleaseDC(pane.window, dc);
    UpdateInfoScroll(pane);
    InvalidateRect(pane.window, nullptr, FALSE);
}

LRESULT CALLBACK InfoPaneProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    InfoPane *pane = reinterpret_cast<InfoPane *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!pane)
        return DefWindowProcW(window, message, wParam, lParam);

    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintInfo(*pane);
            return 0;
        case WM_SIZE:
            RelayoutInfo(*pane);
            return 0;
        case WM_MOUSEWHEEL:
            pane->scroll -= GET_WHEEL_DELTA_WPARAM(wParam) * pane->theme->Px(48) / WHEEL_DELTA;
            UpdateInfoScroll(*pane);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_VSCROLL:
        {
            RECT client{};
            GetClientRect(window, &client);
            const int page = client.bottom - client.top;
            switch (LOWORD(wParam))
            {
                case SB_LINEUP: pane->scroll -= pane->theme->Px(24); break;
                case SB_LINEDOWN: pane->scroll += pane->theme->Px(24); break;
                case SB_PAGEUP: pane->scroll -= page; break;
                case SB_PAGEDOWN: pane->scroll += page; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: pane->scroll = HIWORD(wParam); break;
                case SB_TOP: pane->scroll = 0; break;
                case SB_BOTTOM: pane->scroll = pane->content; break;
                default: return 0;
            }
            UpdateInfoScroll(*pane);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_SETCURSOR:
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            for (const auto &link : pane->links)
            {
                if (PtInRect(&link.first, point))
                {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }
        case WM_LBUTTONUP:
        {
            const POINT point{static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            for (const auto &link : pane->links)
            {
                if (PtInRect(&link.first, point))
                {
                    if (link.second.size() >= 8 && _wcsnicmp(link.second.c_str(), L"https://", 8) == 0)
                        ShellExecuteW(window, L"open", link.second.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
            }
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

enum class Page
{
    Home,
    Browse,
    Details,
    Queue,
};

struct QueueRow
{
    uint32_t id = 0;
    PackageRecord record;
    std::wstring name;
    bool install = false;
    OperationStage stage = OperationStage::Preparing;
    unsigned long long received = 0;
    unsigned long long total = 0;
    std::wstring error;
    bool unregistered = false;
    COLORREF tile = 0;
    wchar_t letter = L'?';
};

struct CatalogWindow
{
    HWND window = nullptr;
    HWND search = nullptr;
    HWND list = nullptr;
    HWND cats = nullptr;
    ScrollStrip listStrip;
    ScrollStrip catsStrip;
    int listWidth = 0;
    HWND install = nullptr;
    HWND download = nullptr;
    HWND refresh = nullptr;
    HWND railHome = nullptr;
    HWND railBrowse = nullptr;
    HWND installed = nullptr;
    HWND railQueue = nullptr;
    HWND about = nullptr;
    HWND dock = nullptr;
    HWND back = nullptr;
    HWND home = nullptr;
    HWND homeSearch = nullptr;
    HWND homeGo = nullptr;
    HWND homeRefresh = nullptr;
    HWND queuePage = nullptr;
    HWND queueClear = nullptr;
    Theme theme;
    InfoPane info;
    Worker worker;
    OperationRunner runner;
    SourceManager *source = nullptr;
    PreparedCatalog catalog;
    InstalledVersions installedVersions;
    std::vector<uint32_t> filtered;
    std::map<std::string, DetailResult> cache;
    DetailResult shownResult;
    bool hasShownResult = false;
    std::string query;
    std::string failure;
    std::wstring placeholder;
    int category = -1;
    int sortColumn = -1;
    bool sortDescending = false;
    int selected = -1;
    uint32_t generation = 0;
    bool loading = true;
    bool spinning = false;
    bool sizeAnimating = false;
    unsigned sizeDotPhase = 1;
    bool selectFirst = false;
    Page page = Page::Browse;
    std::vector<QueueRow> queue;
    std::wstring headline;
    bool dockVisible = false;
    bool dockHold = false;
    int queueScroll = 0;
    int hotCaption = -1;
    int pressedCaption = -1;
    bool trackingMouse = false;
    RECT homeSearchPill{};
    std::vector<std::pair<RECT, int>> homeTiles;
};

WNDPROC OriginalSearchProc = nullptr;
WNDPROC OriginalListProc = nullptr;
WNDPROC OriginalCatsProc = nullptr;

void UpdateActionButtons(CatalogWindow &state);
void StopSpinner(CatalogWindow &state);
void StopSizeAnimation(CatalogWindow &state);
void LayoutWindow(CatalogWindow &state);
void PlaceRowButtons(CatalogWindow &state);
void SetPage(CatalogWindow &state, Page page);
void UpdateDock(CatalogWindow &state);

int CompareAscii(const std::string &left, const std::string &right)
{
    const std::size_t count = std::min(left.size(), right.size());
    for (std::size_t index = 0; index < count; ++index)
    {
        const unsigned char first = static_cast<unsigned char>(left[index]);
        const unsigned char second = static_cast<unsigned char>(right[index]);
        const int lowerFirst = first >= 'A' && first <= 'Z' ? first + 32 : first;
        const int lowerSecond = second >= 'A' && second <= 'Z' ? second + 32 : second;
        if (lowerFirst != lowerSecond)
            return lowerFirst < lowerSecond ? -1 : 1;
    }
    if (left.size() == right.size())
        return 0;
    return left.size() < right.size() ? -1 : 1;
}

std::vector<std::wstring> SplitChips(const std::wstring &text)
{
    std::vector<std::wstring> chips;
    std::wstring current;
    for (const wchar_t character : text)
    {
        if (character == L',')
        {
            if (!current.empty())
                chips.push_back(current);
            current.clear();
            continue;
        }
        if (character == L' ' && current.empty())
            continue;
        current.push_back(character);
    }
    if (!current.empty())
        chips.push_back(current);
    if (chips.size() > 18)
        chips.resize(18);
    return chips;
}

/* Geometry of the window, in pixels at the current scale. */
struct Metrics
{
    int title;
    int rail;
    int categories;
    int row;
    int card;
};

Metrics GetMetrics(const Theme &theme)
{
    return Metrics{theme.Px(40), theme.Px(72), theme.Px(210), theme.Px(64), theme.Px(58)};
}

/* Fills the left fraction of a rounded rectangle, keeping its corners. */
void FillRoundFraction(HDC dc, const RECT &rect, int radius, unsigned permille, COLORREF color)
{
    if (!permille)
        return;
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, rect.left, rect.top,
                      rect.left + MulDiv(rect.right - rect.left, static_cast<int>(std::min(permille, 1000u)), 1000), rect.bottom);
    FillRound(dc, rect, radius, color, color);
    RestoreDC(dc, saved);
}

int TextWidth(HDC dc, HFONT font, const std::wstring &text)
{
    HGDIOBJ previous = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
    SelectObject(dc, previous);
    return size.cx;
}

void DrawLine(HDC dc, HFONT font, COLORREF color, const std::wstring &text, RECT rect, UINT align = DT_LEFT)
{
    HGDIOBJ previous = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
    SelectObject(dc, previous);
}

wchar_t TileLetter(const std::wstring &name)
{
    for (const wchar_t character : name)
    {
        if (IsCharAlphaNumericW(character))
            return static_cast<wchar_t>(reinterpret_cast<ULONG_PTR>(CharUpperW(reinterpret_cast<LPWSTR>(static_cast<ULONG_PTR>(character)))));
    }
    return L'?';
}

COLORREF TileColor(const Theme &theme, uint32_t categories)
{
    for (std::size_t index = 0; index < CategoryCount(); ++index)
    {
        if (categories & (1u << index))
            return CategoryTable()[index].accent;
    }
    return theme.accent;
}

void DrawTile(HDC dc, const Theme &theme, const RECT &rect, COLORREF color, wchar_t letter, HFONT font)
{
    FillRound(dc, rect, std::max(theme.Px(5), static_cast<int>(rect.right - rect.left) / 5), color, color);
    const wchar_t text[2] = {letter, 0};
    DrawLine(dc, font, RGB(255, 255, 255), text, rect, DT_CENTER);
}

std::wstring Publisher(const GuiPackage &package)
{
    const std::size_t dot = package.id.find(L'.');
    return dot == std::wstring::npos ? package.id : package.id.substr(0, dot);
}

std::wstring InstallLabel(const CatalogWindow &state, const GuiPackage &package)
{
    const auto installed = state.installedVersions.find(AsciiLower(package.utf8Id));
    if (installed == state.installedVersions.end())
        return L"Install";
    return installed->second.available.empty() ? L"Reinstall" : L"Update";
}

struct RowParts
{
    RECT card;
    RECT tile;
    RECT text;
    RECT download;
    RECT install;
};

RowParts GetRowParts(const CatalogWindow &state, HDC dc, const RECT &item, const std::wstring &label)
{
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);
    RowParts parts{};
    parts.card = item;
    parts.card.bottom = parts.card.top + metrics.card;
    const int pad = theme.Px(14);
    const int middle = (parts.card.top + parts.card.bottom) / 2;
    const int button = theme.Px(32);
    const int installWidth = TextWidth(dc, theme.semibold, label) + theme.Px(32);
    parts.install = RECT{parts.card.right - pad - installWidth, middle - button / 2, parts.card.right - pad, middle + button / 2};
    parts.download = RECT{parts.install.left - pad - button, middle - button / 2, parts.install.left - pad, middle + button / 2};
    parts.tile = RECT{parts.card.left + pad, middle - theme.Px(18), parts.card.left + pad + theme.Px(36), middle + theme.Px(18)};
    parts.text = RECT{parts.tile.right + pad, parts.card.top, parts.download.left - pad, parts.card.bottom};
    return parts;
}

void DrawActionButton(HDC dc, const Theme &theme, const RECT &rect, const std::wstring &label, bool enabled)
{
    const COLORREF fill = enabled ? theme.accent : theme.card;
    FillRound(dc, rect, theme.Px(6), fill, enabled ? theme.accent : theme.cardBorder);
    SetBkMode(dc, TRANSPARENT);
    DrawLine(dc, theme.semibold, enabled ? theme.onAccent : theme.dim, label, rect, DT_CENTER);
}

void DrawIconButton(HDC dc, const Theme &theme, const RECT &rect, Glyph glyph, bool enabled, COLORREF background)
{
    FillRound(dc, rect, theme.Px(6), background, theme.pillBorder);
    DrawGlyph(dc, theme.smallGlyphs[glyph], (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, enabled ? theme.text : theme.dim);
}

/* The painted row, the buttons over it and the hit test share this rectangle. */
RECT RowRect(const CatalogWindow &state, const RECT &item)
{
    return RECT{0, item.top, state.listWidth, item.bottom};
}

void DrawPackageRow(CatalogWindow &state, const DRAWITEMSTRUCT &draw)
{
    const Theme &theme = state.theme;
    HDC dc = draw.hDC;
    FillSolid(dc, draw.rcItem, theme.window);
    if (draw.itemID >= state.filtered.size())
        return;
    const GuiPackage &package = state.catalog.packages[state.filtered[draw.itemID]];
    const bool selected = (draw.itemState & ODS_SELECTED) != 0;
    const std::wstring label = InstallLabel(state, package);
    const RowParts parts = GetRowParts(state, dc, RowRect(state, draw.rcItem), label);
    SetBkMode(dc, TRANSPARENT);
    FillRound(dc, parts.card, theme.Px(8), selected ? theme.selectedCard : theme.card, selected ? theme.selectedBorder : theme.cardBorder);
    DrawTile(dc, theme, parts.tile, TileColor(theme, package.categories), TileLetter(package.name), theme.tile);

    RECT name = parts.text;
    name.top = parts.card.top + theme.Px(10);
    name.bottom = name.top + theme.uiHeight + theme.Px(2);
    DrawLine(dc, theme.semibold, theme.text, package.name, name);
    RECT detail = parts.text;
    detail.top = name.bottom + theme.Px(2);
    detail.bottom = detail.top + theme.labelHeight + theme.Px(2);
    std::wstring line = Publisher(package) + L" · " + package.version;
    if (!package.tagText.empty())
        line += L" · " + package.tagText;
    DrawLine(dc, theme.label, theme.dim, line, detail);

    const bool busy = state.runner.Busy(AsciiLower(package.utf8Id));
    const bool enabled = !state.loading && !busy;
    DrawIconButton(dc, theme, parts.download, GlyphQueue, enabled, selected ? theme.selectedCard : theme.card);
    DrawActionButton(dc, theme, parts.install, label, enabled);
}

void DrawCategoryItem(CatalogWindow &state, const DRAWITEMSTRUCT &draw)
{
    const Theme &theme = state.theme;
    HDC dc = draw.hDC;
    FillSolid(dc, draw.rcItem, theme.window);
    if (draw.itemID == static_cast<UINT>(-1))
        return;
    const int category = static_cast<int>(static_cast<LONG_PTR>(draw.itemData));
    RECT item = draw.rcItem;
    item.bottom -= theme.Px(2);
    const bool selected = (draw.itemState & ODS_SELECTED) != 0;
    SetBkMode(dc, TRANSPARENT);
    if (selected)
    {
        FillRound(dc, item, theme.Px(6), theme.railActive, theme.railActive);
        const int middle = (item.top + item.bottom) / 2;
        RECT pill{item.left, middle - theme.Px(7), item.left + theme.Px(3), middle + theme.Px(7)};
        FillRound(dc, pill, theme.Px(1), theme.accent, theme.accent);
    }
    const int middle = (item.top + item.bottom) / 2;
    const COLORREF dot = category < 0 ? theme.accent : CategoryTable()[category].accent;
    RECT dotRect{item.left + theme.Px(10), middle - theme.Px(4), item.left + theme.Px(18), middle + theme.Px(4)};
    FillRound(dc, dotRect, theme.Px(4), dot, dot);
    const std::wstring name = category < 0 ? L"All packages" : CategoryTable()[category].name;
    const unsigned count = category < 0 ? static_cast<unsigned>(state.catalog.packages.size()) : state.catalog.counts[category];
    const std::wstring number = FormatCount(count);
    RECT countRect = item;
    countRect.right -= theme.Px(10);
    DrawLine(dc, theme.tiny, theme.dim, number, countRect, DT_RIGHT);
    RECT nameRect = item;
    nameRect.left = dotRect.right + theme.Px(9);
    nameRect.right = countRect.right - TextWidth(dc, theme.tiny, number) - theme.Px(8);
    DrawLine(dc, theme.ui, theme.text, name, nameRect);
}

struct RailItem
{
    int id;
    Glyph glyph;
    const wchar_t *label;
};

const RailItem RailItems[] = {
    {IdHome, GlyphHome, L"Home"},
    {IdBrowse, GlyphBrowse, L"Browse"},
    {IdInstalled, GlyphInstalled, L"Installed"},
    {IdQueue, GlyphQueue, L"Queue"},
    {IdAbout, GlyphAbout, L"About"},
};

unsigned ActiveQueueCount(const CatalogWindow &state)
{
    unsigned count = 0;
    for (const QueueRow &row : state.queue)
    {
        if (row.stage != OperationStage::Complete && row.stage != OperationStage::Failed &&
            row.stage != OperationStage::Cancelled && row.stage != OperationStage::NeedsAgreement)
        {
            ++count;
        }
    }
    return count;
}

bool RailActive(const CatalogWindow &state, int id)
{
    switch (id)
    {
        case IdHome: return state.page == Page::Home;
        case IdBrowse: return state.page == Page::Browse || state.page == Page::Details;
        case IdQueue: return state.page == Page::Queue;
        default: return false;
    }
}

void DrawRailItem(CatalogWindow &state, const DRAWITEMSTRUCT &draw)
{
    const Theme &theme = state.theme;
    HDC dc = draw.hDC;
    FillSolid(dc, draw.rcItem, theme.chrome);
    const RailItem *item = nullptr;
    for (const RailItem &candidate : RailItems)
    {
        if (static_cast<int>(draw.CtlID) == candidate.id)
            item = &candidate;
    }
    if (!item)
        return;
    const bool active = RailActive(state, item->id);
    const bool enabled = !(draw.itemState & ODS_DISABLED);
    SetBkMode(dc, TRANSPARENT);
    RECT rect = draw.rcItem;
    if (active || (draw.itemState & ODS_SELECTED))
        FillRound(dc, rect, theme.Px(6), theme.railActive, theme.railActive);
    if (active)
    {
        const int middle = (rect.top + rect.bottom) / 2;
        RECT pill{rect.left, middle - theme.Px(9), rect.left + theme.Px(3), middle + theme.Px(9)};
        FillRound(dc, pill, theme.Px(1), theme.accent, theme.accent);
    }
    const int centerX = (rect.left + rect.right) / 2;
    const COLORREF ink = !enabled ? theme.dim : active ? theme.text : Blend(theme.text, theme.chrome, 200);
    DrawGlyph(dc, theme.glyphs[item->glyph], centerX, rect.top + theme.Px(20), active ? theme.accent : ink);
    RECT text{rect.left, rect.top + theme.Px(32), rect.right, rect.top + theme.Px(48)};
    DrawLine(dc, theme.tiny, ink, item->label, text, DT_CENTER);
    if (item->id == IdQueue)
    {
        const unsigned count = ActiveQueueCount(state);
        if (count)
        {
            const std::wstring number = DecimalWideString(count);
            const int width = std::max(theme.Px(16), TextWidth(dc, theme.tileSmall, number) + theme.Px(8));
            RECT badge{rect.right - theme.Px(12) - width, rect.top + theme.Px(4), rect.right - theme.Px(12), rect.top + theme.Px(20)};
            FillRound(dc, badge, theme.Px(8), theme.accent, theme.accent);
            DrawLine(dc, theme.tileSmall, theme.onAccent, number, badge, DT_CENTER);
        }
    }
    if (draw.itemState & ODS_FOCUS)
    {
        RECT focus = rect;
        InflateRect(&focus, -theme.Px(2), -theme.Px(2));
        DrawFocusRect(dc, &focus);
    }
}

void DrawPushButton(CatalogWindow &state, const DRAWITEMSTRUCT &draw)
{
    const Theme &theme = state.theme;
    HDC dc = draw.hDC;
    const bool enabled = !(draw.itemState & ODS_DISABLED);
    const bool pressed = (draw.itemState & ODS_SELECTED) != 0;
    wchar_t buffer[64]{};
    GetWindowTextW(draw.hwndItem, buffer, 63);
    const COLORREF behind = draw.CtlID == IdInstall || draw.CtlID == IdDownload
                                ? (state.page == Page::Browse ? theme.selectedCard : theme.window)
                                : theme.window;
    FillSolid(dc, draw.rcItem, behind);
    SetBkMode(dc, TRANSPARENT);
    RECT rect = draw.rcItem;
    switch (draw.CtlID)
    {
        case IdInstall:
        case IdHomeSearch:
            DrawActionButton(dc, theme, rect, buffer, enabled);
            break;
        case IdDownload:
            DrawIconButton(dc, theme, rect, GlyphQueue, enabled, pressed ? theme.hover : behind);
            break;
        case IdRefresh:
            DrawIconButton(dc, theme, rect, GlyphRefresh, enabled, pressed ? theme.hover : theme.window);
            break;
        case IdBack:
        {
            FillRound(dc, rect, theme.Px(6), pressed ? theme.hover : theme.window, pressed ? theme.hover : theme.window);
            DrawGlyph(dc, theme.smallGlyphs[GlyphBack], rect.left + theme.Px(16), (rect.top + rect.bottom) / 2, theme.text);
            RECT text = rect;
            text.left += theme.Px(30);
            DrawLine(dc, theme.ui, theme.text, buffer, text);
            break;
        }
        default:
        {
            const bool icon = draw.CtlID == IdHomeRefresh;
            FillRound(dc, rect, theme.Px(6), pressed ? theme.hover : theme.pill, theme.pillBorder);
            RECT text = rect;
            if (icon)
            {
                const int width = TextWidth(dc, theme.ui, buffer) + theme.Px(22);
                const int left = (rect.left + rect.right - width) / 2;
                DrawGlyph(dc, theme.smallGlyphs[GlyphRefresh], left + theme.Px(8), (rect.top + rect.bottom) / 2,
                          enabled ? theme.text : theme.dim);
                text.left = left + theme.Px(22);
                DrawLine(dc, theme.ui, enabled ? theme.text : theme.dim, buffer, text);
            }
            else
            {
                DrawLine(dc, theme.ui, enabled ? theme.text : theme.dim, buffer, text, DT_CENTER);
            }
            break;
        }
    }
    if (draw.itemState & ODS_FOCUS)
    {
        InflateRect(&rect, -theme.Px(3), -theme.Px(3));
        DrawFocusRect(dc, &rect);
    }
}

RECT SearchPillRect(const CatalogWindow &state, int width)
{
    const Theme &theme = state.theme;
    const int pill = std::max(theme.Px(200), std::min(theme.Px(440), width - theme.Px(600)));
    const int top = (GetMetrics(theme).title - theme.Px(32)) / 2;
    return RECT{(width - pill) / 2, top, (width + pill) / 2, top + theme.Px(32)};
}

RECT CaptionButtonRect(const CatalogWindow &state, int width, int index)
{
    const int button = state.theme.Px(46);
    return RECT{width - button * (3 - index), 0, width - button * (2 - index), GetMetrics(state.theme).title};
}

int CaptionButtonAt(const CatalogWindow &state, POINT point)
{
    RECT client{};
    GetClientRect(state.window, &client);
    for (int index = 0; index < 3; ++index)
    {
        const RECT rect = CaptionButtonRect(state, client.right, index);
        if (PtInRect(&rect, point))
            return index;
    }
    return -1;
}

RECT DockRect(const CatalogWindow &state, int width, int height)
{
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);
    std::size_t rows = 0;
    for (const QueueRow &row : state.queue)
    {
        (void)row;
        if (++rows == 3)
            break;
    }
    const int dockWidth = std::min(theme.Px(600), width - metrics.rail - theme.Px(48));
    const int dockHeight = theme.Px(10) + theme.Px(20) + static_cast<int>(rows) * (theme.Px(34) + theme.Px(8)) + theme.Px(10);
    const int center = metrics.rail + (width - metrics.rail) / 2;
    return RECT{center - dockWidth / 2, height - theme.Px(16) - dockHeight, center + dockWidth / 2, height - theme.Px(16)};
}

void FitListColumn(CatalogWindow &state)
{
    if (state.listWidth && ListView_GetColumnWidth(state.list, 0) != state.listWidth)
        ListView_SetColumnWidth(state.list, 0, state.listWidth);
}

void LayoutWindow(CatalogWindow &state)
{
    RECT client{};
    GetClientRect(state.window, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0)
        return;
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);

    const RECT pill = SearchPillRect(state, width);
    HDC dc = GetDC(state.window);
    const int kbd = TextWidth(dc, theme.tiny, L"Ctrl+K") + theme.Px(10);
    ReleaseDC(state.window, dc);
    const int editHeight = theme.uiHeight + theme.Px(2);
    MoveWindow(state.search, pill.left + theme.Px(36), (pill.top + pill.bottom - editHeight) / 2,
               std::max(theme.Px(40), static_cast<int>(pill.right - pill.left) - theme.Px(12) - kbd - theme.Px(8) - theme.Px(36)), editHeight, TRUE);

    const HWND rail[] = {state.railHome, state.railBrowse, state.installed, state.railQueue};
    int y = metrics.title + theme.Px(8);
    for (HWND button : rail)
    {
        MoveWindow(button, theme.Px(6), y, theme.Px(60), theme.Px(54), TRUE);
        y += theme.Px(58);
    }
    MoveWindow(state.about, theme.Px(6), height - theme.Px(8) - theme.Px(54), theme.Px(60), theme.Px(54), TRUE);

    const int contentLeft = metrics.rail;
    const int contentTop = metrics.title;
    const int listLeft = contentLeft + metrics.categories + theme.Px(8);
    const int listRight = width - theme.Px(20);
    const int headerTop = contentTop + theme.Px(16);
    const int catsLeft = contentLeft + theme.Px(12);
    const int catsTop = headerTop + theme.Px(22);
    const int catsRight = contentLeft + metrics.categories - theme.Px(8);
    PlaceScrolled(state.catsStrip, RECT{catsLeft, catsTop, catsRight, std::max(catsTop + theme.Px(60), height - theme.Px(8))},
                  catsRight + theme.Px(1));
    MoveWindow(state.refresh, listRight - theme.Px(32), headerTop + theme.Px(2), theme.Px(32), theme.Px(32), TRUE);
    const int listTop = headerTop + theme.Px(36) + theme.Px(12);
    state.listWidth = std::max(theme.Px(120), listRight - listLeft);
    if (!PlaceScrolled(state.listStrip, RECT{listLeft, listTop, listLeft + state.listWidth, std::max(listTop + theme.Px(60), height)},
                       listLeft + state.listWidth + theme.Px(5)))
        state.listWidth -= GetSystemMetrics(SM_CXVSCROLL);
    FitListColumn(state);

    MoveWindow(state.back, contentLeft + theme.Px(16), headerTop, theme.Px(88), theme.Px(32), TRUE);
    const int infoLeft = contentLeft + theme.Px(12);
    const int infoTop = headerTop + theme.Px(44);
    const int infoRight = std::max(infoLeft + theme.Px(120), listRight);
    PlaceScrolled(state.info.strip, RECT{infoLeft, infoTop, infoRight, std::max(infoTop + theme.Px(80), height - theme.Px(12))},
                  infoRight + theme.Px(5));
    if (state.page == Page::Details)
    {
        HDC measure = GetDC(state.window);
        wchar_t label[32]{};
        GetWindowTextW(state.install, label, 31);
        const int installWidth = TextWidth(measure, theme.semibold, label) + theme.Px(32);
        ReleaseDC(state.window, measure);
        MoveWindow(state.install, width - theme.Px(24) - installWidth, headerTop, installWidth, theme.Px(32), TRUE);
        MoveWindow(state.download, width - theme.Px(24) - installWidth - theme.Px(10) - theme.Px(32), headerTop, theme.Px(32), theme.Px(32), TRUE);
    }

    MoveWindow(state.home, contentLeft, contentTop, width - contentLeft, height - contentTop, TRUE);
    const int homeLeft = contentLeft + theme.Px(28);
    const int homeSearchTop = contentTop + theme.Px(26) + theme.Px(44) + theme.Px(14);
    const int searchWidth = std::min(theme.Px(560), std::max(theme.Px(200), width - homeLeft - theme.Px(360)));
    state.homeSearchPill = RECT{homeLeft - contentLeft, homeSearchTop - contentTop, homeLeft - contentLeft + searchWidth,
                                homeSearchTop - contentTop + theme.Px(44)};
    MoveWindow(state.homeSearch, homeLeft + theme.Px(40), homeSearchTop + (theme.Px(44) - editHeight) / 2, searchWidth - theme.Px(56), editHeight, TRUE);
    MoveWindow(state.homeGo, homeLeft + searchWidth + theme.Px(8), homeSearchTop, theme.Px(84), theme.Px(44), TRUE);
    MoveWindow(state.homeRefresh, width - theme.Px(28) - theme.Px(160), homeSearchTop + theme.Px(4), theme.Px(160), theme.Px(36), TRUE);

    MoveWindow(state.queuePage, contentLeft, contentTop, width - contentLeft, height - contentTop, TRUE);
    MoveWindow(state.queueClear, width - theme.Px(28) - theme.Px(130), contentTop + theme.Px(22), theme.Px(130), theme.Px(32), TRUE);

    const RECT dock = DockRect(state, width, height);
    SetWindowPos(state.dock, HWND_TOP, dock.left, dock.top, dock.right - dock.left, dock.bottom - dock.top, SWP_NOACTIVATE);
    PlaceRowButtons(state);
}

void PlaceRowButtons(CatalogWindow &state)
{
    if (state.page == Page::Details)
    {
        ShowWindow(state.install, SW_SHOW);
        ShowWindow(state.download, SW_SHOW);
        return;
    }
    bool visible = false;
    if (state.page == Page::Browse && state.selected >= 0 && static_cast<std::size_t>(state.selected) < state.filtered.size())
    {
        RECT item{};
        RECT client{};
        GetClientRect(state.list, &client);
        if (ListView_GetItemRect(state.list, state.selected, &item, LVIR_BOUNDS))
        {
            item = RowRect(state, item);
            HDC dc = GetDC(state.list);
            const GuiPackage &package = state.catalog.packages[state.filtered[state.selected]];
            const RowParts parts = GetRowParts(state, dc, item, InstallLabel(state, package));
            ReleaseDC(state.list, dc);
            if (parts.install.top >= client.top && parts.install.bottom <= client.bottom)
            {
                RECT install = parts.install;
                RECT download = parts.download;
                MapWindowPoints(state.list, state.window, reinterpret_cast<POINT *>(&install), 2);
                MapWindowPoints(state.list, state.window, reinterpret_cast<POINT *>(&download), 2);
                SetWindowPos(state.install, HWND_TOP, install.left, install.top, install.right - install.left, install.bottom - install.top,
                             SWP_NOACTIVATE | SWP_SHOWWINDOW);
                SetWindowPos(state.download, HWND_TOP, download.left, download.top, download.right - download.left,
                             download.bottom - download.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                visible = true;
            }
        }
    }
    if (!visible)
    {
        ShowWindow(state.install, SW_HIDE);
        ShowWindow(state.download, SW_HIDE);
    }
    if (state.dockVisible)
        SetWindowPos(state.dock, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void InvalidateHeader(CatalogWindow &state)
{
    RECT client{};
    GetClientRect(state.window, &client);
    const Metrics metrics = GetMetrics(state.theme);
    RECT header{metrics.rail, metrics.title, client.right, metrics.title + state.theme.Px(64)};
    InvalidateRect(state.window, &header, FALSE);
}

void SetPage(CatalogWindow &state, Page page)
{
    state.page = page;
    const bool browse = page == Page::Browse;
    const bool details = page == Page::Details;
    ShowWindow(state.cats, browse ? SW_SHOW : SW_HIDE);
    ShowWindow(state.list, browse ? SW_SHOW : SW_HIDE);
    ShowWindow(state.refresh, browse ? SW_SHOW : SW_HIDE);
    ShowWindow(state.back, details ? SW_SHOW : SW_HIDE);
    ShowWindow(state.info.window, details ? SW_SHOW : SW_HIDE);
    ShowWindow(state.home, page == Page::Home ? SW_SHOW : SW_HIDE);
    ShowWindow(state.homeSearch, page == Page::Home ? SW_SHOW : SW_HIDE);
    ShowWindow(state.homeGo, page == Page::Home ? SW_SHOW : SW_HIDE);
    ShowWindow(state.homeRefresh, page == Page::Home ? SW_SHOW : SW_HIDE);
    ShowWindow(state.queuePage, page == Page::Queue ? SW_SHOW : SW_HIDE);
    ShowWindow(state.queueClear, page == Page::Queue ? SW_SHOW : SW_HIDE);
    UpdateStrip(state.listStrip);
    UpdateStrip(state.catsStrip);
    UpdateStrip(state.info.strip);
    if (page == Page::Queue)
        state.queueScroll = 0;
    LayoutWindow(state);
    UpdateDock(state);
    const HWND rail[] = {state.railHome, state.railBrowse, state.railQueue};
    for (HWND button : rail)
        InvalidateRect(button, nullptr, FALSE);
    InvalidateRect(state.window, nullptr, FALSE);
    if (browse)
        SetFocus(state.list);
    else if (details)
        SetFocus(state.back);
    else if (page == Page::Home)
        SetFocus(state.homeSearch);
}

void PaintTitleBar(CatalogWindow &state, HDC dc, int width)
{
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);
    if (theme.mark)
        DrawIconEx(dc, theme.Px(14), (metrics.title - theme.Px(18)) / 2, theme.mark, theme.Px(18), theme.Px(18), 0, nullptr, DI_NORMAL);
    RECT name{theme.Px(42), 0, theme.Px(200), metrics.title};
    DrawLine(dc, theme.label, theme.text, L"lntget", name);

    const RECT pill = SearchPillRect(state, width);
    FillRound(dc, pill, (pill.bottom - pill.top) / 2, theme.pill, theme.pillBorder);
    DrawGlyph(dc, theme.smallGlyphs[GlyphSearch], pill.left + theme.Px(20), (pill.top + pill.bottom) / 2, theme.dim);
    const int kbdWidth = TextWidth(dc, theme.tiny, L"Ctrl+K") + theme.Px(10);
    RECT kbd{pill.right - theme.Px(12) - kbdWidth, (pill.top + pill.bottom) / 2 - theme.Px(9), pill.right - theme.Px(12),
             (pill.top + pill.bottom) / 2 + theme.Px(9)};
    FillRound(dc, kbd, theme.Px(4), theme.pill, theme.pillBorder);
    DrawLine(dc, theme.tiny, theme.dim, L"Ctrl+K", kbd, DT_CENTER);

    const Glyph glyphs[3] = {GlyphMinimize, IsZoomed(state.window) ? GlyphRestore : GlyphMaximize, GlyphClose};
    for (int index = 0; index < 3; ++index)
    {
        const RECT rect = CaptionButtonRect(state, width, index);
        COLORREF ink = theme.text;
        if (state.hotCaption == index)
        {
            const COLORREF hot = index == 2 ? theme.closeHover : theme.hover;
            FillSolid(dc, rect, hot);
            if (index == 2)
                ink = RGB(255, 255, 255);
        }
        DrawGlyph(dc, theme.smallGlyphs[glyphs[index]], (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, ink);
    }
}

void PaintBrowseHeader(CatalogWindow &state, HDC dc, int width)
{
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);
    const int headerTop = metrics.title + theme.Px(16);
    RECT label{metrics.rail + theme.Px(22), headerTop, metrics.rail + metrics.categories, headerTop + theme.Px(16)};
    DrawLine(dc, theme.label, theme.dim, L"Categories", label);

    const int left = metrics.rail + metrics.categories + theme.Px(8);
    const std::wstring heading = state.category < 0 ? L"All packages" : CategoryTable()[state.category].name;
    RECT title{left, headerTop, width - theme.Px(64), headerTop + theme.Px(36)};
    DrawLine(dc, theme.heading, theme.text, heading, title);
    std::wstring count;
    if (state.loading)
        count = L"Loading the winget catalog…";
    else if (!state.failure.empty())
        count = WideFromUtf8(state.failure);
    else if (state.query.empty())
        count = FormatCount(state.filtered.size());
    else
        count = FormatCount(state.filtered.size()) + L" of " + FormatCount(state.catalog.packages.size()) + L" match “" +
                WideFromUtf8(state.query) + L"”";
    RECT sub = title;
    sub.left += TextWidth(dc, theme.heading, heading) + theme.Px(12);
    sub.top += theme.Px(8);
    DrawLine(dc, theme.ui, theme.dim, count, sub);
}

void PaintWindow(CatalogWindow &state)
{
    PAINTSTRUCT paint{};
    HDC target = BeginPaint(state.window, &paint);
    RECT client{};
    GetClientRect(state.window, &client);
    if (client.right <= 0 || client.bottom <= 0)
    {
        EndPaint(state.window, &paint);
        return;
    }
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    const Theme &theme = state.theme;
    const Metrics metrics = GetMetrics(theme);
    FillSolid(dc, client, theme.chrome);
    SetBkMode(dc, TRANSPARENT);
    PaintTitleBar(state, dc, client.right);
    RECT content{metrics.rail, metrics.title, client.right + theme.Px(16), client.bottom + theme.Px(16)};
    FillRound(dc, content, theme.Px(8), theme.window, theme.window);
    if (state.page == Page::Browse)
        PaintBrowseHeader(state, dc, client.right);
    BitBlt(target, paint.rcPaint.left, paint.rcPaint.top, paint.rcPaint.right - paint.rcPaint.left, paint.rcPaint.bottom - paint.rcPaint.top,
           dc, paint.rcPaint.left, paint.rcPaint.top, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(state.window, &paint);
}

bool RowFinished(const QueueRow &row)
{
    return row.stage == OperationStage::Complete || row.stage == OperationStage::Failed ||
           row.stage == OperationStage::Cancelled || row.stage == OperationStage::NeedsAgreement;
}

std::wstring RowStatus(const QueueRow &row)
{
    switch (row.stage)
    {
        case OperationStage::Preparing: return L"Preparing";
        case OperationStage::Downloading:
            return row.total ? L"Downloading " + DecimalWideString(ScaleProgress(row.received, row.total, 100)) + L"%" : L"Downloading";
        case OperationStage::Verifying: return L"Verifying";
        case OperationStage::Downloaded: return L"Waiting to install";
        case OperationStage::Installing: return L"Installing";
        case OperationStage::WaitingForInstall: return L"Waiting for another installer";
        case OperationStage::Complete:
            if (!row.install)
                return L"Downloaded";
            return row.unregistered ? L"Installer finished" : L"Installed";
        case OperationStage::Failed: return L"Failed";
        case OperationStage::NeedsAgreement: return L"Needs your agreement";
        case OperationStage::Cancelled: return L"Cancelled";
    }
    return std::wstring();
}

unsigned RowFill(const QueueRow &row, bool &busy)
{
    busy = false;
    if (row.stage == OperationStage::Downloading && row.total)
        return ScaleProgress(row.received, row.total, 1000);
    if (row.stage == OperationStage::Preparing || row.stage == OperationStage::Downloading || row.stage == OperationStage::Verifying ||
        row.stage == OperationStage::Installing || row.stage == OperationStage::WaitingForInstall)
    {
        busy = true;
        return 1000;
    }
    return 0;
}

COLORREF RowStatusColor(const Theme &theme, const QueueRow &row)
{
    if (row.stage == OperationStage::Complete)
        return row.unregistered ? theme.dim : theme.success;
    if (row.stage == OperationStage::Failed)
        return theme.danger;
    if (RowFinished(row) || row.stage == OperationStage::Downloaded)
        return theme.dim;
    return theme.accentText;
}

std::wstring QueueSummary(const CatalogWindow &state)
{
    unsigned installs = 0, downloads = 0, installed = 0, downloaded = 0, active = 0;
    for (const QueueRow &row : state.queue)
    {
        if (row.install)
        {
            ++installs;
            if (row.stage == OperationStage::Complete)
                ++installed;
        }
        else
        {
            ++downloads;
            if (row.stage == OperationStage::Complete)
                ++downloaded;
        }
        if (!RowFinished(row))
            ++active;
    }
    std::wstring text;
    if (!downloads)
        text = DecimalWideString(installed) + L" of " + DecimalWideString(installs) + L" installed";
    else if (!installs)
        text = DecimalWideString(downloaded) + L" of " + DecimalWideString(downloads) + L" downloaded";
    else
        text = DecimalWideString(installed + downloaded) + L" of " + DecimalWideString(installs + downloads) + L" done";
    if (active)
        text += L" · " + DecimalWideString(active) + L" in progress";
    return text;
}

void DrawQueueRow(HDC dc, const Theme &theme, const QueueRow &row, const RECT &rect, int radius, int tileSize, HFONT nameFont,
                  const std::wstring *detail)
{
    FillRound(dc, rect, radius, theme.dockRow, theme.dockRow);
    bool busy = false;
    const unsigned fill = RowFill(row, busy);
    FillRoundFraction(dc, rect, radius, fill, busy ? theme.fillBusy : theme.fillProgress);
    const int middle = (rect.top + rect.bottom) / 2;
    const int pad = theme.Px(10);
    RECT tile{rect.left + pad, middle - tileSize / 2, rect.left + pad + tileSize, middle + tileSize / 2};
    DrawTile(dc, theme, tile, row.tile, row.letter, tileSize >= theme.Px(30) ? theme.tile : theme.tileSmall);
    const std::wstring status = RowStatus(row);
    RECT statusRect{rect.left, rect.top, rect.right - pad - theme.Px(4), rect.bottom};
    DrawLine(dc, theme.label, RowStatusColor(theme, row), status, statusRect, DT_RIGHT);
    RECT nameRect{tile.right + pad, rect.top, statusRect.right - TextWidth(dc, theme.label, status) - pad, rect.bottom};
    if (detail)
    {
        nameRect.bottom = middle + theme.Px(1);
        nameRect.top = nameRect.bottom - theme.uiHeight - theme.Px(2);
        DrawLine(dc, nameFont, theme.text, row.name, nameRect);
        RECT sub = nameRect;
        sub.top = middle + theme.Px(1);
        sub.bottom = sub.top + theme.labelHeight + theme.Px(2);
        DrawLine(dc, theme.label, theme.dim, *detail, sub);
    }
    else
    {
        DrawLine(dc, nameFont, theme.text, row.name, nameRect);
    }
}

std::vector<const QueueRow *> DockRows(const CatalogWindow &state)
{
    std::vector<const QueueRow *> rows;
    for (const QueueRow &row : state.queue)
    {
        if (!RowFinished(row) && rows.size() < 3)
            rows.push_back(&row);
    }
    for (auto row = state.queue.rbegin(); row != state.queue.rend() && rows.size() < 3; ++row)
    {
        if (RowFinished(*row))
            rows.push_back(&*row);
    }
    return rows;
}

RECT DockLinkRect(const CatalogWindow &state, HDC dc, const RECT &client)
{
    const int width = TextWidth(dc, state.theme.label, L"Open queue");
    return RECT{client.right - state.theme.Px(12) - width, state.theme.Px(10), client.right - state.theme.Px(12),
                state.theme.Px(10) + state.theme.Px(20)};
}

void PaintDock(CatalogWindow &state, HWND window)
{
    PAINTSTRUCT paint{};
    HDC target = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, std::max(1L, client.right), std::max(1L, client.bottom));
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    const Theme &theme = state.theme;
    FillSolid(dc, client, theme.window);
    SetBkMode(dc, TRANSPARENT);
    RECT frame = client;
    frame.right -= 1;
    frame.bottom -= 1;
    FillRound(dc, frame, theme.Px(10), theme.dock, theme.dockBorder);
    const int pad = theme.Px(12);
    RECT header{pad, theme.Px(10), client.right - pad, theme.Px(30)};
    DrawLine(dc, theme.semibold, theme.text, L"Queue", header);
    RECT summary = header;
    summary.left += TextWidth(dc, theme.semibold, L"Queue") + theme.Px(10);
    const RECT link = DockLinkRect(state, dc, client);
    summary.right = link.left - theme.Px(8);
    DrawLine(dc, theme.label, theme.dim, QueueSummary(state), summary);
    DrawLine(dc, theme.label, theme.accentText, L"Open queue", link, DT_RIGHT);
    int y = header.bottom + theme.Px(8);
    for (const QueueRow *row : DockRows(state))
    {
        RECT rect{pad, y, client.right - pad, y + theme.Px(34)};
        DrawQueueRow(dc, theme, *row, rect, theme.Px(6), theme.Px(22), theme.ui, nullptr);
        y += theme.Px(34) + theme.Px(8);
    }
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window, &paint);
}

void UpdateDock(CatalogWindow &state)
{
    SetWindowTextW(state.dock, state.headline.c_str());
    const bool visible = !state.queue.empty() && state.page != Page::Queue && (ActiveQueueCount(state) || state.dockHold);
    state.dockVisible = visible;
    RECT client{};
    GetClientRect(state.window, &client);
    const RECT dock = DockRect(state, client.right, client.bottom);
    SetWindowPos(state.dock, HWND_TOP, dock.left, dock.top, dock.right - dock.left, dock.bottom - dock.top,
                 SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    InvalidateRect(state.dock, nullptr, FALSE);
    InvalidateRect(state.railQueue, nullptr, FALSE);
    if (state.page == Page::Queue)
        InvalidateRect(state.queuePage, nullptr, FALSE);
}

LRESULT CALLBACK DockProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state)
        return DefWindowProcW(window, message, wParam, lParam);
    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintDock(*state, window);
            return 0;
        case WM_SETCURSOR:
        case WM_LBUTTONUP:
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            RECT client{};
            GetClientRect(window, &client);
            HDC dc = GetDC(window);
            const RECT link = DockLinkRect(*state, dc, client);
            ReleaseDC(window, dc);
            if (!PtInRect(&link, point))
                break;
            if (message == WM_SETCURSOR)
            {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            SetPage(*state, Page::Queue);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void PaintQueuePage(CatalogWindow &state, HWND window)
{
    PAINTSTRUCT paint{};
    HDC target = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, std::max(1L, client.right), std::max(1L, client.bottom));
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    const Theme &theme = state.theme;
    FillSolid(dc, client, theme.window);
    SetBkMode(dc, TRANSPARENT);
    const int left = theme.Px(28);
    const int right = client.right - theme.Px(28);
    RECT title{left, theme.Px(20), right, theme.Px(20) + theme.Px(36)};
    DrawLine(dc, theme.heading, theme.text, L"Queue", title);
    RECT summary = title;
    summary.left += TextWidth(dc, theme.heading, L"Queue") + theme.Px(12);
    summary.top += theme.Px(8);
    summary.right -= theme.Px(150);
    DrawLine(dc, theme.ui, theme.dim, state.queue.empty() ? std::wstring(L"Nothing to download or install") : QueueSummary(state), summary);

    int y = title.bottom + theme.Px(16) - state.queueScroll;
    for (int pass = 0; pass < 2; ++pass)
    {
        bool header = false;
        for (const QueueRow &row : state.queue)
        {
            if (RowFinished(row) != (pass == 1))
                continue;
            if (!header)
            {
                RECT label{left, y, right, y + theme.Px(20)};
                DrawLine(dc, theme.semibold, theme.dim, pass ? L"Done" : L"Now", label);
                y += theme.Px(28);
                header = true;
            }
            RECT rect{left, y, right, y + theme.Px(56)};
            std::wstring detail = WideFromUtf8(row.record.id) + L" · " + WideFromUtf8(row.record.version);
            if (row.stage == OperationStage::Failed && !row.error.empty())
                detail = row.error;
            else if (row.stage == OperationStage::Complete && row.unregistered)
                detail = L"May not be installed: its installer added no installed app.";
            DrawQueueRow(dc, theme, row, rect, theme.Px(8), theme.Px(32), theme.semibold, &detail);
            y += theme.Px(56) + theme.Px(6);
        }
        if (header)
            y += theme.Px(10);
    }
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window, &paint);
}

LRESULT CALLBACK QueuePageProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state)
        return DefWindowProcW(window, message, wParam, lParam);
    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintQueuePage(*state, window);
            return 0;
        case WM_MOUSEWHEEL:
        {
            RECT client{};
            GetClientRect(window, &client);
            const int content = state->theme.Px(92) + static_cast<int>(state->queue.size()) * state->theme.Px(62) + state->theme.Px(80);
            state->queueScroll -= GET_WHEEL_DELTA_WPARAM(wParam) * state->theme.Px(62) / WHEEL_DELTA;
            state->queueScroll = std::max(0, std::min(state->queueScroll, std::max(0, content - static_cast<int>(client.bottom))));
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void PaintHome(CatalogWindow &state, HWND window)
{
    PAINTSTRUCT paint{};
    HDC target = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, std::max(1L, client.right), std::max(1L, client.bottom));
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    const Theme &theme = state.theme;
    FillSolid(dc, client, theme.window);
    SetBkMode(dc, TRANSPARENT);
    const int left = theme.Px(28);
    const int right = client.right - theme.Px(28);
    RECT title{left, theme.Px(26), right, theme.Px(26) + theme.Px(44)};
    DrawLine(dc, theme.heading, theme.text, L"Find signed software", title);
    const RECT &pill = state.homeSearchPill;
    FillRound(dc, pill, (pill.bottom - pill.top) / 2, theme.pill, theme.pillBorder);
    DrawGlyph(dc, theme.glyphs[GlyphSearch], pill.left + theme.Px(22), (pill.top + pill.bottom) / 2, theme.dim);

    int y = pill.bottom + theme.Px(28);
    RECT label{left, y, right, y + theme.Px(20)};
    DrawLine(dc, theme.semibold, theme.text, L"Categories", label);
    y += theme.Px(30);
    state.homeTiles.clear();
    const int columns = std::max(2, std::min(6, (right - left) / theme.Px(150)));
    const int gap = theme.Px(8);
    const int tileWidth = (right - left - gap * (columns - 1)) / columns;
    int index = 0;
    for (int category = -1; category < static_cast<int>(CategoryCount()); ++category)
    {
        if (category >= 0 && (state.catalog.counts.size() <= static_cast<std::size_t>(category) || !state.catalog.counts[category]))
            continue;
        const int column = index % columns;
        const int rowTop = y + (index / columns) * (theme.Px(52) + gap);
        RECT tile{left + column * (tileWidth + gap), rowTop, left + column * (tileWidth + gap) + tileWidth, rowTop + theme.Px(52)};
        FillRound(dc, tile, theme.Px(8), theme.card, theme.cardBorder);
        const COLORREF accent = category < 0 ? theme.accent : CategoryTable()[category].accent;
        RECT bar{tile.left + theme.Px(12), tile.top + theme.Px(13), tile.left + theme.Px(22), tile.bottom - theme.Px(13)};
        FillRound(dc, bar, theme.Px(3), accent, accent);
        RECT name{bar.right + theme.Px(10), tile.top + theme.Px(8), tile.right - theme.Px(8), tile.top + theme.Px(26)};
        DrawLine(dc, theme.semibold, theme.text, category < 0 ? std::wstring(L"All packages") : std::wstring(CategoryTable()[category].name), name);
        RECT count{name.left, name.bottom, name.right, tile.bottom - theme.Px(6)};
        const unsigned number = category < 0 ? static_cast<unsigned>(state.catalog.packages.size()) : state.catalog.counts[category];
        DrawLine(dc, theme.tiny, theme.dim, state.loading ? std::wstring(L"…") : FormatCount(number), count);
        state.homeTiles.push_back(std::make_pair(tile, category));
        ++index;
    }
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window, &paint);
}

void SelectCategory(CatalogWindow &state, int category);

LRESULT CALLBACK HomeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!state)
        return DefWindowProcW(window, message, wParam, lParam);
    switch (message)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintHome(*state, window);
            return 0;
        case WM_SETCURSOR:
        case WM_LBUTTONUP:
        {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            for (const auto &tile : state->homeTiles)
            {
                if (!PtInRect(&tile.first, point))
                    continue;
                if (message == WM_SETCURSOR)
                {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
                SelectCategory(*state, tile.second);
                SetPage(*state, Page::Browse);
                return 0;
            }
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void ApplyFilter(CatalogWindow &state)
{
    std::vector<std::string> terms;
    std::string term;
    for (const char character : state.query)
    {
        if (character == ' ')
        {
            if (!term.empty())
                terms.push_back(term);
            term.clear();
            continue;
        }
        term.push_back(character);
    }
    if (!term.empty())
        terms.push_back(term);

    const uint32_t mask = state.category >= 0 ? (1u << state.category) : 0;
    std::vector<std::pair<int, uint32_t>> scored;
    scored.reserve(state.catalog.packages.size());
    for (std::size_t index = 0; index < state.catalog.packages.size(); ++index)
    {
        const GuiPackage &package = state.catalog.packages[index];
        if (mask && !(package.categories & mask))
            continue;
        bool matched = true;
        for (const std::string &needle : terms)
        {
            if (package.searchKey.find(needle) == std::string::npos)
            {
                matched = false;
                break;
            }
        }
        if (!matched)
            continue;
        scored.push_back(std::make_pair(RankPackage(package, state.query), static_cast<uint32_t>(index)));
    }

    const PreparedCatalog *catalog = &state.catalog;
    const int column = state.sortColumn;
    const bool descending = state.sortDescending;
    std::sort(scored.begin(), scored.end(), [catalog, column, descending](const std::pair<int, uint32_t> &left, const std::pair<int, uint32_t> &right) {
        const GuiPackage &first = catalog->packages[left.second];
        const GuiPackage &second = catalog->packages[right.second];
        int order = 0;
        switch (column)
        {
            case 0: order = CompareAscii(first.utf8Name, second.utf8Name); break;
            case 1: order = CompareAscii(first.utf8Id, second.utf8Id); break;
            case 2: order = CompareAscii(first.utf8Version, second.utf8Version); break;
            case 3: order = lstrcmpiW(first.tagText.c_str(), second.tagText.c_str()); break;
            default:
                if (left.first != right.first)
                    return left.first < right.first;
                order = CompareAscii(first.utf8Name, second.utf8Name);
                break;
        }
        if (!order)
            order = CompareAscii(first.utf8Id, second.utf8Id);
        return descending ? order > 0 : order < 0;
    });

    state.filtered.clear();
    state.filtered.reserve(scored.size());
    for (const auto &entry : scored)
        state.filtered.push_back(entry.second);

    state.selected = -1;
    state.worker.CancelDetails();
    state.generation = 0;
    StopSpinner(state);
    StopSizeAnimation(state);
    UpdateActionButtons(state);
    SendMessageW(state.list, LVM_SETITEMCOUNT, static_cast<WPARAM>(state.filtered.size()), LVSICF_NOSCROLL | LVSICF_NOINVALIDATEALL);
    FitListColumn(state);
    InvalidateRect(state.list, nullptr, FALSE);
    InvalidateHeader(state);
    PlaceRowButtons(state);
}

void BuildCategoryList(CatalogWindow &state)
{
    SendMessageW(state.cats, WM_SETREDRAW, FALSE, 0);
    SendMessageW(state.cats, LB_RESETCONTENT, 0, 0);
    SendMessageW(state.cats, LB_ADDSTRING, 0, static_cast<LPARAM>(-1));
    for (std::size_t index = 0; index < CategoryCount(); ++index)
    {
        if (state.catalog.counts.size() > index && state.catalog.counts[index])
            SendMessageW(state.cats, LB_ADDSTRING, 0, static_cast<LPARAM>(index));
    }
    SendMessageW(state.cats, WM_SETREDRAW, TRUE, 0);
    SelectCategory(state, state.category);
}

void SelectCategory(CatalogWindow &state, int category)
{
    const int count = static_cast<int>(SendMessageW(state.cats, LB_GETCOUNT, 0, 0));
    for (int index = 0; index < count; ++index)
    {
        if (static_cast<int>(SendMessageW(state.cats, LB_GETITEMDATA, index, 0)) == category)
        {
            SendMessageW(state.cats, LB_SETCURSEL, index, 0);
            break;
        }
    }
    InvalidateRect(state.cats, nullptr, FALSE);
    if (category != state.category)
    {
        state.category = category;
        ApplyFilter(state);
    }
}

void StopSpinner(CatalogWindow &state)
{
    if (!state.spinning)
        return;
    KillTimer(state.window, TimerSpinner);
    state.spinning = false;
}

void StartSpinner(CatalogWindow &state)
{
    if (state.spinning)
        return;
    SetTimer(state.window, TimerSpinner, 90, nullptr);
    state.spinning = true;
}

void StopSizeAnimation(CatalogWindow &state)
{
    if (!state.sizeAnimating)
        return;
    KillTimer(state.window, TimerSize);
    state.sizeAnimating = false;
    state.sizeDotPhase = 1;
}

void StartSizeAnimation(CatalogWindow &state)
{
    StopSizeAnimation(state);
    state.sizeAnimating = true;
    state.sizeDotPhase = 1;
    SetTimer(state.window, TimerSize, 350, nullptr);
}

void AdvanceSizeAnimation(CatalogWindow &state)
{
    if (!state.sizeAnimating)
        return;
    state.sizeDotPhase = state.sizeDotPhase == 3 ? 1 : state.sizeDotPhase + 1;
    for (InfoBlock &block : state.info.blocks)
    {
        if (block.kind == BlockKind::Field && block.label == L"Size")
        {
            block.text.assign(state.sizeDotPhase, L'.');
            InvalidateRect(state.info.window, nullptr, FALSE);
            break;
        }
    }
}

void SetInfoBlocks(CatalogWindow &state, const GuiPackage &package, const DetailResult *result)
{
    if (result != &state.shownResult)
    {
        state.hasShownResult = result != nullptr;
        if (result)
            state.shownResult = *result;
        result = state.hasShownResult ? &state.shownResult : nullptr;
    }
    std::vector<InfoBlock> blocks;

    InfoBlock title;
    title.kind = BlockKind::Title;
    title.text = package.name;
    blocks.push_back(title);

    InfoBlock subtitle;
    subtitle.kind = BlockKind::Subtitle;
    subtitle.text = package.id + L"   ·   version " + package.version;
    blocks.push_back(subtitle);

    const auto installed = state.installedVersions.find(AsciiLower(package.utf8Id));
    if (installed != state.installedVersions.end())
    {
        InfoBlock field;
        field.kind = BlockKind::Field;
        field.label = L"Installed";
        field.text = installed->second.version.empty() ? L"yes" : L"version " + installed->second.version;
        if (!installed->second.available.empty())
            field.text += L"; version " + WideFromUtf8(installed->second.available) + L" is available";
        blocks.push_back(field);
    }

    InfoBlock categories;
    categories.kind = BlockKind::Chips;
    for (std::size_t index = 0; index < CategoryCount(); ++index)
    {
        if (!(package.categories & (1u << index)))
            continue;
        categories.chips.push_back(CategoryTable()[index].name);
        categories.chipAccents.push_back(CategoryTable()[index].accent);
    }
    if (!categories.chips.empty())
        blocks.push_back(categories);

    if (!result)
    {
        InfoBlock loading;
        loading.kind = BlockKind::Status;
        loading.spinner = true;
        loading.text = L"Fetching the description from winget-pkgs…";
        blocks.push_back(loading);
    }
    else if (!result->ok)
    {
        InfoBlock failed;
        failed.kind = BlockKind::Status;
        failed.text = L"No description available: " + WideFromUtf8(result->error);
        blocks.push_back(failed);
    }
    else
    {
        const PackageDetails &details = result->details;
        if (!details.shortDescription.empty())
        {
            InfoBlock summary;
            summary.kind = BlockKind::Body;
            summary.text = WideFromUtf8(details.shortDescription);
            blocks.push_back(summary);
        }
        if (!details.description.empty() && details.description != details.shortDescription)
        {
            InfoBlock body;
            body.kind = BlockKind::Body;
            body.text = WideFromUtf8(details.description);
            blocks.push_back(body);
        }

        InfoBlock section;
        section.kind = BlockKind::Section;
        section.text = L"About";
        blocks.push_back(section);

        const std::pair<const wchar_t *, const std::string *> fields[] = {
            {L"Publisher", &details.publisher},
            {L"Author", &details.author},
            {L"License", &details.license},
            {L"Copyright", &details.copyright},
        };
        for (const auto &field : fields)
        {
            if (field.second->empty())
                continue;
            InfoBlock entry;
            entry.kind = BlockKind::Field;
            entry.label = field.first;
            entry.text = WideFromUtf8(*field.second);
            blocks.push_back(entry);
        }
        const std::pair<const wchar_t *, const std::string *> links[] = {
            {L"Homepage", &details.packageUrl},
            {L"Publisher site", &details.publisherUrl},
            {L"Support", &details.supportUrl},
            {L"License terms", &details.licenseUrl},
            {L"Release notes", &details.releaseNotesUrl},
        };
        for (const auto &field : links)
        {
            if (field.second->empty())
                continue;
            InfoBlock entry;
            entry.kind = AsciiStartsWith(*field.second, "https://") ? BlockKind::Link : BlockKind::Field;
            entry.label = field.first;
            entry.text = WideFromUtf8(*field.second);
            blocks.push_back(entry);
        }
        if (!details.tags.empty())
        {
            InfoBlock section2;
            section2.kind = BlockKind::Section;
            section2.text = L"Tags";
            blocks.push_back(section2);
            InfoBlock chips;
            chips.kind = BlockKind::Chips;
            for (const std::string &tag : details.tags)
                chips.chips.push_back(WideFromUtf8(tag));
            blocks.push_back(chips);
        }
        else if (!package.tagText.empty())
        {
            InfoBlock section2;
            section2.kind = BlockKind::Section;
            section2.text = L"Tags";
            blocks.push_back(section2);
            InfoBlock chips;
            chips.kind = BlockKind::Chips;
            chips.chips = SplitChips(package.tagText);
            blocks.push_back(chips);
        }

        if (!result->agreements.empty())
        {
            InfoBlock agreementsSection;
            agreementsSection.kind = BlockKind::Section;
            agreementsSection.text = L"Package agreements";
            blocks.push_back(agreementsSection);
            for (const PackageAgreement &agreement : result->agreements)
            {
                if (!agreement.label.empty())
                {
                    InfoBlock label;
                    label.kind = BlockKind::Field;
                    label.label = L"Agreement";
                    label.text = WideFromUtf8(agreement.label);
                    blocks.push_back(label);
                }
                if (!agreement.text.empty())
                {
                    InfoBlock text;
                    text.kind = BlockKind::Body;
                    text.text = WideFromUtf8(agreement.text);
                    blocks.push_back(text);
                }
                if (!agreement.url.empty())
                {
                    InfoBlock url;
                    url.kind = AsciiStartsWith(agreement.url, "https://") ? BlockKind::Link : BlockKind::Field;
                    url.label = L"Terms";
                    url.text = WideFromUtf8(agreement.url);
                    blocks.push_back(url);
                }
            }
        }

        InfoBlock section3;
        section3.kind = BlockKind::Section;
        section3.text = L"Installer";
        blocks.push_back(section3);

        if (result->stage < 2)
        {
            InfoBlock loading;
            loading.kind = BlockKind::Status;
            loading.spinner = true;
            loading.text = L"Reading the installer manifest…";
            blocks.push_back(loading);
        }
        else
        {
            if (!result->installers.empty())
            {
                std::string joined;
                for (const std::string &entry : result->installers)
                {
                    if (!joined.empty())
                        joined += ", ";
                    joined += entry;
                }
                InfoBlock available;
                available.kind = BlockKind::Field;
                available.label = L"Available";
                available.text = WideFromUtf8(joined);
                blocks.push_back(available);
            }
            InfoBlock selected;
            selected.kind = BlockKind::Field;
            selected.label = L"Selected";
            if (!result->selected.empty())
            {
                selected.text = WideFromUtf8(result->selected);
            }
            else
            {
                selected.text = result->selectedError.empty() ? L"no supported installer" : WideFromUtf8(result->selectedError);
                selected.useAccent = true;
                selected.accent = state.theme.dim;
            }
            blocks.push_back(selected);
            if (!result->selectedArchitecture.empty())
            {
                InfoBlock architecture;
                architecture.kind = BlockKind::Field;
                architecture.label = L"Architecture";
                architecture.text = WideFromUtf8(result->selectedArchitecture);
                blocks.push_back(architecture);
            }
            if (!result->installerUrl.empty())
            {
                InfoBlock size;
                size.kind = BlockKind::Field;
                size.label = L"Size";
                if (result->sizePending)
                    size.text = L".";
                else if (result->sizeKnown)
                    size.text = FormatByteCount(result->installerSize) + L" (" +
                                FormatCount(result->installerSize) + L" bytes)";
                else
                {
                    size.text = result->sizeError.empty() ? L"not reported" : L"not reported by server";
                    size.useAccent = true;
                    size.accent = state.theme.dim;
                }
                blocks.push_back(size);
            }
            if (!result->installerUrl.empty())
            {
                InfoBlock url;
                url.kind = BlockKind::Field;
                url.label = L"Installer URL";
                url.text = WideFromUtf8(result->installerUrl);
                blocks.push_back(url);
            }
            if (!result->installerHash.empty())
            {
                InfoBlock hash;
                hash.kind = BlockKind::Field;
                hash.label = L"SHA-256";
                hash.text = WideFromUtf8(result->installerHash);
                blocks.push_back(hash);
            }
        }
    }

    state.info.blocks.swap(blocks);
    state.info.scroll = 0;
    RelayoutInfo(state.info);
}

bool ConfirmPackageAgreements(HWND owner, const std::wstring &name, const std::vector<PackageAgreement> &agreements)
{
    constexpr std::size_t MaximumPromptText = 3000;
    std::wstring terms;
    for (const PackageAgreement &agreement : agreements)
    {
        std::wstring entry;
        if (!agreement.label.empty()) entry += WideFromUtf8(agreement.label) + L"\n";
        if (!agreement.text.empty()) entry += WideFromUtf8(agreement.text) + L"\n";
        if (!agreement.url.empty()) entry += WideFromUtf8(agreement.url) + L"\n";
        if (!entry.empty()) terms += entry + L"\n";
    }
    if (terms.size() > MaximumPromptText)
    {
        terms.resize(IS_HIGH_SURROGATE(terms[MaximumPromptText - 1]) ? MaximumPromptText - 1 : MaximumPromptText);
        terms += L"…\n\nThe full terms are shown in the details pane.\n\n";
    }
    const std::wstring text = name + L" comes with the following package agreements.\n\n" + terms +
                              L"Do you accept them?";
    return MessageBoxW(owner, text.c_str(), L"Package agreements", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

void ShowDetails(CatalogWindow &state)
{
    StopSizeAnimation(state);
    if (state.selected < 0 || static_cast<std::size_t>(state.selected) >= state.filtered.size())
    {
        state.worker.CancelDetails();
        StopSpinner(state);
        state.info.blocks.clear();
        RelayoutInfo(state.info);
        return;
    }

    const GuiPackage &package = state.catalog.packages[state.filtered[state.selected]];
    const std::string key = package.utf8Id + "/" + package.utf8Version;
    const auto cached = state.cache.find(key);
    if (cached != state.cache.end())
    {
        state.worker.CancelDetails();
        state.generation = 0;
        StopSpinner(state);
        SetInfoBlocks(state, package, &cached->second);
        return;
    }

    PackageRecord record;
    record.id = package.utf8Id;
    record.name = package.utf8Name;
    record.version = package.utf8Version;
    std::memcpy(record.manifestHash, package.manifestHash, sizeof(record.manifestHash));
    state.generation = state.worker.RequestDetails(record);
    SetInfoBlocks(state, package, nullptr);
    StartSpinner(state);
}

void UpdateActionButtons(CatalogWindow &state)
{
    const bool selected = state.selected >= 0 && static_cast<std::size_t>(state.selected) < state.filtered.size();
    std::wstring action = L"Install";
    bool busy = false;
    if (selected)
    {
        const GuiPackage &package = state.catalog.packages[state.filtered[state.selected]];
        action = InstallLabel(state, package);
        busy = state.runner.Busy(AsciiLower(package.utf8Id));
    }
    wchar_t current[32]{};
    GetWindowTextW(state.install, current, 31);
    if (action != current)
        SetWindowTextW(state.install, action.c_str());
    EnableWindow(state.install, selected && !state.loading && !busy);
    EnableWindow(state.download, selected && !state.loading && !busy);
    EnableWindow(state.refresh, !state.loading);
    EnableWindow(state.homeRefresh, !state.loading);
    EnableWindow(state.installed, state.runner.Idle());
    InvalidateRect(state.list, nullptr, FALSE);
    if (state.page == Page::Details)
        LayoutWindow(state);
    else
        PlaceRowButtons(state);
}

QueueRow *FindQueueRow(CatalogWindow &state, uint32_t id)
{
    for (QueueRow &row : state.queue)
    {
        if (row.id == id)
            return &row;
    }
    return nullptr;
}

void Enqueue(CatalogWindow &state, const PackageRecord &record, bool install, bool acceptAgreements, COLORREF tile)
{
    const uint32_t id = state.runner.Add(record, install, acceptAgreements);
    if (!id)
        return;
    QueueRow row;
    row.id = id;
    row.record = record;
    row.name = WideFromUtf8(record.name);
    row.install = install;
    row.tile = tile;
    row.letter = TileLetter(row.name);
    state.queue.push_back(row);
    state.headline = L"Preparing " + row.name;
    UpdateActionButtons(state);
    UpdateDock(state);
}

void BeginOperation(CatalogWindow &state, bool install)
{
    if (state.loading || state.selected < 0 || static_cast<std::size_t>(state.selected) >= state.filtered.size())
        return;
    const GuiPackage &package = state.catalog.packages[state.filtered[state.selected]];
    PackageRecord record;
    record.id = package.utf8Id;
    record.name = package.utf8Name;
    record.version = package.utf8Version;
    std::memcpy(record.manifestHash, package.manifestHash, sizeof(record.manifestHash));
    Enqueue(state, record, install, false, TileColor(state.theme, package.categories));
}

void ApplyOperationUpdate(CatalogWindow &state, const OperationUpdate &update)
{
    QueueRow *row = FindQueueRow(state, update.item);
    if (!row)
        return;
    const std::wstring name = update.packageName.empty() ? L"package" : update.packageName;
    const bool staged = row->stage != update.stage;
    row->stage = update.stage;
    row->received = update.received;
    row->total = update.total;
    switch (update.stage)
    {
        case OperationStage::Preparing:
            state.headline = L"Preparing " + name;
            break;
        case OperationStage::Downloading:
            state.headline = L"Downloading " + name;
            break;
        case OperationStage::Verifying:
            state.headline = L"Verifying download";
            break;
        case OperationStage::Downloaded:
            state.headline = L"Downloaded " + name;
            break;
        case OperationStage::Installing:
            state.headline = L"Installing " + name;
            break;
        case OperationStage::WaitingForInstall:
            state.headline = L"Waiting to install " + name;
            break;
        case OperationStage::Complete:
        {
            const bool registered = !update.install ||
                                    state.installedVersions.find(AsciiLower(update.packageId)) != state.installedVersions.end();
            row->unregistered = !registered;
            if (!update.install)
                state.headline = L"Download complete";
            else
                state.headline = registered ? L"Installation complete" : L"Installer finished";
            break;
        }
        case OperationStage::Cancelled:
            state.headline = update.install ? L"Installation cancelled" : L"Download cancelled";
            break;
        case OperationStage::Failed:
            state.headline = update.install ? L"Installation failed" : L"Download failed";
            row->error = WideFromUtf8(update.error);
            break;
        case OperationStage::NeedsAgreement:
        {
            state.headline = L"Package agreements for " + name;
            UpdateDock(state);
            const PackageRecord record = row->record;
            const bool install = row->install;
            const COLORREF tile = row->tile;
            const uint32_t id = row->id;
            const bool accepted = ConfirmPackageAgreements(state.window, name, update.agreements);
            if (!IsWindow(state.window))
                return;
            row = FindQueueRow(state, id);
            if (accepted)
            {
                state.queue.erase(std::remove_if(state.queue.begin(), state.queue.end(),
                                                 [id](const QueueRow &entry) { return entry.id == id; }),
                                  state.queue.end());
                Enqueue(state, record, install, true, tile);
                return;
            }
            if (row)
                row->stage = OperationStage::Cancelled;
            state.headline = install ? L"Installation cancelled" : L"Download cancelled";
            break;
        }
    }
    if (!ActiveQueueCount(state))
    {
        state.dockHold = true;
        SetTimer(state.window, TimerDock, 6000, nullptr);
    }
    if (staged)
        UpdateActionButtons(state);
    UpdateDock(state);
}

LRESULT CALLBACK SearchProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_PAINT && state && !GetWindowTextLengthW(window) && GetFocus() != window)
    {
        const std::wstring placeholder = window == state->homeSearch ? std::wstring(L"Search by name, identifier or tag") : state->placeholder;
        const LRESULT result = CallWindowProcW(OriginalSearchProc, window, message, wParam, lParam);
        if (placeholder.empty())
            return result;
        HDC dc = GetDC(window);
        RECT rect{};
        GetClientRect(window, &rect);
        HGDIOBJ previous = SelectObject(dc, state->theme.ui);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, state->theme.dim);
        DrawTextW(dc, placeholder.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, previous);
        ReleaseDC(window, dc);
        return result;
    }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
        InvalidateRect(window, nullptr, TRUE);
    return CallWindowProcW(OriginalSearchProc, window, message, wParam, lParam);
}

LRESULT CALLBACK ListProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    const LRESULT result = CallWindowProcW(OriginalListProc, window, message, wParam, lParam);
    if (message == WM_PAINT || message == WM_VSCROLL || message == WM_MOUSEWHEEL || message == WM_SIZE || message == WM_KEYDOWN)
    {
        CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (state)
        {
            if (message == WM_SIZE)
                FitListColumn(*state);
            PlaceRowButtons(*state);
            UpdateStrip(state->listStrip);
        }
    }
    return result;
}

LRESULT CALLBACK CatsProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    const LRESULT result = CallWindowProcW(OriginalCatsProc, window, message, wParam, lParam);
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (state && message == WM_PAINT)
        UpdateStrip(state->catsStrip);
    return result;
}

void ShowAbout(HWND owner)
{
    const std::wstring text = L"lntget " + WideFromUtf8(Version) +
                              L"\nLiberNT package manager for the WinGet community repository\n\n"
                              L"Copyright (C) 2026 Ahmed Arif\n"
                              L"Licensed under the GNU General Public License, version 3 or later.\n\n"
                              L"WinGet community repository and source index:\n"
                              L"Copyright (c) Microsoft Corporation. All rights reserved.\n"
                              L"Licensed under the MIT License.";
    MSGBOXPARAMSW params{};
    params.cbSize = sizeof(params);
    params.hwndOwner = owner;
    params.hInstance = GetModuleHandleW(nullptr);
    params.lpszText = text.c_str();
    params.lpszCaption = L"About lntget";
    params.dwStyle = MB_OK | MB_USERICON;
    params.lpszIcon = MAKEINTRESOURCEW(IDI_LNTGET);
    MessageBoxIndirectW(&params);
}

HWND CreateChild(CatalogWindow &state, DWORD exStyle, const wchar_t *className, const wchar_t *text, DWORD style, int id)
{
    HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(state.window, GWLP_HINSTANCE));
    HWND child = CreateWindowExW(exStyle, className, text, WS_CHILD | style, 0, 0, 10, 10, state.window,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    if (child)
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(state.theme.ui), FALSE);
    return child;
}

void CreateStrip(CatalogWindow &state, ScrollStrip &strip, HWND target)
{
    strip.target = target;
    strip.theme = &state.theme;
    strip.window = CreateChild(state, 0, L"LntGetScrollStrip", L"", WS_CLIPSIBLINGS, 0);
    if (strip.window)
        SetWindowLongPtrW(strip.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&strip));
}

void CreateChildren(CatalogWindow &state)
{
    const DWORD button = WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW;
    state.railHome = CreateChild(state, 0, L"BUTTON", L"Home", button, IdHome);
    state.railBrowse = CreateChild(state, 0, L"BUTTON", L"Browse", button, IdBrowse);
    state.installed = CreateChild(state, 0, L"BUTTON", L"Installed apps", button, IdInstalled);
    state.railQueue = CreateChild(state, 0, L"BUTTON", L"Queue", button, IdQueue);
    state.about = CreateChild(state, 0, L"BUTTON", L"About", button, IdAbout);

    state.search = CreateChild(state, 0, L"EDIT", L"", WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, IdSearch);
    SetWindowLongPtrW(state.search, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    OriginalSearchProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(state.search, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SearchProc)));

    state.cats = CreateChild(state, 0, L"LISTBOX", L"Categories",
                             WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_CLIPSIBLINGS | LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                 LBS_DISABLENOSCROLL,
                             IdTree);
    SetWindowLongPtrW(state.cats, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    OriginalCatsProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(state.cats, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(CatsProc)));
    CreateStrip(state, state.catsStrip, state.cats);
    state.refresh = CreateChild(state, 0, L"BUTTON", L"Refresh", button, IdRefresh);

    state.list = CreateChild(state, 0, WC_LISTVIEWW, L"Packages",
                             WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                                 LVS_OWNERDRAWFIXED | LVS_NOCOLUMNHEADER,
                             IdList);
    ListView_SetExtendedListViewStyle(state.list, LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(state.list, state.theme.window);
    LVCOLUMNW column{};
    column.mask = LVCF_WIDTH;
    column.cx = state.theme.Px(600);
    ListView_InsertColumn(state.list, 0, &column);
    SetWindowLongPtrW(state.list, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    OriginalListProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(state.list, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ListProc)));
    CreateStrip(state, state.listStrip, state.list);

    state.back = CreateChild(state, 0, L"BUTTON", L"Back", WS_TABSTOP | BS_OWNERDRAW, IdBack);
    state.info.theme = &state.theme;
    state.info.window = CreateChild(state, 0, L"LntGetInfoPane", L"", WS_VSCROLL | WS_CLIPSIBLINGS, IdInfo);
    SetWindowLongPtrW(state.info.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state.info));
    CreateStrip(state, state.info.strip, state.info.window);

    state.home = CreateChild(state, 0, L"LntGetHome", L"Home", WS_CLIPSIBLINGS, IdHomePage);
    SetWindowLongPtrW(state.home, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    state.homeSearch = CreateChild(state, 0, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, IdHomeEdit);
    SetWindowLongPtrW(state.homeSearch, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    SetWindowLongPtrW(state.homeSearch, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(SearchProc));
    state.homeGo = CreateChild(state, 0, L"BUTTON", L"Search", WS_TABSTOP | BS_OWNERDRAW, IdHomeSearch);
    state.homeRefresh = CreateChild(state, 0, L"BUTTON", L"Refresh catalog", WS_TABSTOP | BS_OWNERDRAW, IdHomeRefresh);

    state.queuePage = CreateChild(state, 0, L"LntGetQueuePage", L"Queue", WS_CLIPSIBLINGS, IdQueuePage);
    SetWindowLongPtrW(state.queuePage, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    state.queueClear = CreateChild(state, 0, L"BUTTON", L"Clear finished", WS_TABSTOP | BS_OWNERDRAW, IdQueueClear);

    state.install = CreateChild(state, 0, L"BUTTON", L"Install", WS_TABSTOP | WS_DISABLED | BS_OWNERDRAW, IdInstall);
    state.download = CreateChild(state, 0, L"BUTTON", L"Download", WS_TABSTOP | WS_DISABLED | BS_OWNERDRAW, IdDownload);
    state.dock = CreateChild(state, 0, L"LntGetDock", L"", 0, IdOperationTitle);
    SetWindowLongPtrW(state.dock, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
}

LRESULT HandleNotify(CatalogWindow &state, LPARAM lParam)
{
    const NMHDR *header = reinterpret_cast<const NMHDR *>(lParam);
    if (header->idFrom != IdList)
        return 0;
    if (header->code == LVN_GETDISPINFOW)
    {
        NMLVDISPINFOW *info = reinterpret_cast<NMLVDISPINFOW *>(lParam);
        const int index = info->item.iItem;
        if ((info->item.mask & LVIF_TEXT) && index >= 0 && static_cast<std::size_t>(index) < state.filtered.size())
            info->item.pszText = const_cast<LPWSTR>(state.catalog.packages[state.filtered[index]].name.c_str());
        return 0;
    }
    if (header->code == LVN_ITEMCHANGED)
    {
        const NMLISTVIEW *view = reinterpret_cast<const NMLISTVIEW *>(lParam);
        if ((view->uChanged & LVIF_STATE) && (view->uNewState & LVIS_SELECTED))
        {
            state.worker.CancelDetails();
            state.generation = 0;
            StopSpinner(state);
            StopSizeAnimation(state);
            state.selected = view->iItem;
            UpdateActionButtons(state);
            SetTimer(state.window, TimerSelect, 160, nullptr);
        }
        return 0;
    }
    if (header->code == NM_CLICK || header->code == NM_DBLCLK)
    {
        const NMITEMACTIVATE *activate = reinterpret_cast<const NMITEMACTIVATE *>(lParam);
        if (activate->iItem < 0 || static_cast<std::size_t>(activate->iItem) >= state.filtered.size())
            return 0;
        RECT item{};
        ListView_GetItemRect(state.list, activate->iItem, &item, LVIR_BOUNDS);
        item = RowRect(state, item);
        HDC dc = GetDC(state.list);
        const GuiPackage &package = state.catalog.packages[state.filtered[activate->iItem]];
        const RowParts parts = GetRowParts(state, dc, item, InstallLabel(state, package));
        ReleaseDC(state.list, dc);
        state.selected = activate->iItem;
        if (PtInRect(&parts.install, activate->ptAction))
        {
            BeginOperation(state, true);
            return 0;
        }
        if (PtInRect(&parts.download, activate->ptAction))
        {
            BeginOperation(state, false);
            return 0;
        }
        if (header->code == NM_DBLCLK)
        {
            KillTimer(state.window, TimerSelect);
            ShowDetails(state);
            SetPage(state, Page::Details);
        }
        return 0;
    }
    return 0;
}

void RequestRefresh(CatalogWindow &state)
{
    if (state.loading)
        return;
    state.loading = true;
    state.cache.clear();
    state.worker.CancelDetails();
    state.generation = 0;
    StopSpinner(state);
    StopSizeAnimation(state);
    UpdateActionButtons(state);
    InvalidateHeader(state);
    InvalidateRect(state.home, nullptr, FALSE);
    state.worker.RequestCatalog(true);
}

void SearchFromHome(CatalogWindow &state)
{
    wchar_t buffer[256]{};
    GetWindowTextW(state.homeSearch, buffer, 255);
    SetWindowTextW(state.search, buffer);
    SetPage(state, Page::Browse);
}

void ClickCaption(CatalogWindow &state, int index)
{
    if (index == 0)
        ShowWindow(state.window, SW_MINIMIZE);
    else if (index == 1)
        ShowWindow(state.window, IsZoomed(state.window) ? SW_RESTORE : SW_MAXIMIZE);
    else if (index == 2)
        PostMessageW(state.window, WM_CLOSE, 0, 0);
}

void InvalidateCaptionButtons(CatalogWindow &state)
{
    RECT client{};
    GetClientRect(state.window, &client);
    RECT buttons{client.right - state.theme.Px(46) * 3, 0, client.right, GetMetrics(state.theme).title};
    InvalidateRect(state.window, &buttons, FALSE);
}

LRESULT CALLBACK CatalogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CatalogWindow *state = reinterpret_cast<CatalogWindow *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const CREATESTRUCTW *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return DefWindowProcW(window, message, wParam, lParam);
    }
    if (!state)
        return DefWindowProcW(window, message, wParam, lParam);

    switch (message)
    {
        case WM_CREATE:
            state->window = window;
            CreateChildren(*state);
            SetPage(*state, Page::Browse);
            SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            return 0;
        case WM_NCCALCSIZE:
        {
            if (!wParam)
                break;
            NCCALCSIZE_PARAMS *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam);
            const LONG top = params->rgrc[0].top;
            DefWindowProcW(window, message, wParam, lParam);
            params->rgrc[0].top = top;
            if (IsZoomed(window))
                params->rgrc[0].top += GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
            return 0;
        }
        case WM_NCHITTEST:
        {
            const LRESULT hit = DefWindowProcW(window, message, wParam, lParam);
            if (hit != HTCLIENT)
                return hit;
            POINT point{static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            ScreenToClient(window, &point);
            if (!IsZoomed(window) && point.y < GetSystemMetrics(SM_CYFRAME))
                return HTTOP;
            if (point.y >= GetMetrics(state->theme).title)
                return HTCLIENT;
            RECT client{};
            GetClientRect(window, &client);
            const RECT pill = SearchPillRect(*state, client.right);
            if (PtInRect(&pill, point) || CaptionButtonAt(*state, point) >= 0)
                return HTCLIENT;
            return HTCAPTION;
        }
        case WM_SIZE:
            LayoutWindow(*state);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO:
        {
            MINMAXINFO *info = reinterpret_cast<MINMAXINFO *>(lParam);
            info->ptMinTrackSize.x = state->theme.Px(760);
            info->ptMinTrackSize.y = state->theme.Px(520);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(*state);
            return 0;
        case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT *measure = reinterpret_cast<MEASUREITEMSTRUCT *>(lParam);
            if (measure->CtlType == ODT_LISTVIEW)
                measure->itemHeight = GetMetrics(state->theme).row;
            else if (measure->CtlType == ODT_LISTBOX)
                measure->itemHeight = state->theme.Px(30);
            return TRUE;
        }
        case WM_DRAWITEM:
        {
            const DRAWITEMSTRUCT *draw = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (draw->CtlType == ODT_LISTVIEW)
                DrawPackageRow(*state, *draw);
            else if (draw->CtlType == ODT_LISTBOX)
                DrawCategoryItem(*state, *draw);
            else if (draw->CtlID == IdHome || draw->CtlID == IdBrowse || draw->CtlID == IdInstalled || draw->CtlID == IdQueue ||
                     draw->CtlID == IdAbout)
                DrawRailItem(*state, *draw);
            else
                DrawPushButton(*state, *draw);
            return TRUE;
        }
        case WM_CTLCOLOREDIT:
        {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, state->theme.text);
            SetBkColor(dc, state->theme.pill);
            return reinterpret_cast<LRESULT>(state->theme.pillBrush);
        }
        case WM_CTLCOLORLISTBOX:
        {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, state->theme.text);
            SetBkColor(dc, state->theme.window);
            return reinterpret_cast<LRESULT>(state->theme.windowBrush);
        }
        case WM_SETFOCUS:
            SetFocus(state->page == Page::Browse ? state->list : state->search);
            return 0;
        case WM_NOTIFY:
            return HandleNotify(*state, lParam);
        case WM_MOUSEMOVE:
        {
            const POINT point{static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            const int hot = CaptionButtonAt(*state, point);
            if (hot != state->hotCaption)
            {
                state->hotCaption = hot;
                InvalidateCaptionButtons(*state);
            }
            if (!state->trackingMouse)
            {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
                state->trackingMouse = TrackMouseEvent(&track) != FALSE;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            state->trackingMouse = false;
            if (state->hotCaption >= 0)
            {
                state->hotCaption = -1;
                InvalidateCaptionButtons(*state);
            }
            return 0;
        case WM_LBUTTONDOWN:
        {
            const POINT point{static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            state->pressedCaption = CaptionButtonAt(*state, point);
            if (state->pressedCaption >= 0)
                SetCapture(window);
            else if (point.y < GetMetrics(state->theme).title)
                SetFocus(state->search);
            return 0;
        }
        case WM_LBUTTONUP:
        {
            const POINT point{static_cast<LONG>(static_cast<short>(LOWORD(lParam))), static_cast<LONG>(static_cast<short>(HIWORD(lParam)))};
            const int pressed = state->pressedCaption;
            state->pressedCaption = -1;
            if (pressed >= 0)
            {
                ReleaseCapture();
                if (CaptionButtonAt(*state, point) == pressed)
                    ClickCaption(*state, pressed);
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == TimerSearch)
            {
                KillTimer(window, TimerSearch);
                wchar_t buffer[256]{};
                GetWindowTextW(state->search, buffer, 255);
                const std::string text = AsciiLower(Trim(Utf8FromWide(buffer)));
                if (text != state->query)
                {
                    state->query = text;
                    ApplyFilter(*state);
                }
                return 0;
            }
            if (wParam == TimerSelect)
            {
                KillTimer(window, TimerSelect);
                ShowDetails(*state);
                return 0;
            }
            if (wParam == TimerSpinner)
            {
                state->info.spinner = (state->info.spinner + 1) % 8;
                InvalidateRect(state->info.window, nullptr, FALSE);
                return 0;
            }
            if (wParam == TimerSize)
            {
                AdvanceSizeAnimation(*state);
                return 0;
            }
            if (wParam == TimerDock)
            {
                KillTimer(window, TimerDock);
                state->dockHold = false;
                UpdateDock(*state);
                return 0;
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IdSearch:
                    if (HIWORD(wParam) == EN_CHANGE)
                    {
                        if (state->page != Page::Browse)
                            SetPage(*state, Page::Browse);
                        SetTimer(window, TimerSearch, 140, nullptr);
                    }
                    return 0;
                case IdTree:
                    if (HIWORD(wParam) == LBN_SELCHANGE)
                    {
                        const LRESULT index = SendMessageW(state->cats, LB_GETCURSEL, 0, 0);
                        if (index != LB_ERR)
                            SelectCategory(*state, static_cast<int>(SendMessageW(state->cats, LB_GETITEMDATA, index, 0)));
                    }
                    return 0;
                case IdInstall:
                    BeginOperation(*state, true);
                    return 0;
                case IdDownload:
                    BeginOperation(*state, false);
                    return 0;
                case IdRefresh:
                case IdHomeRefresh:
                    RequestRefresh(*state);
                    return 0;
                case IdHome:
                    SetPage(*state, Page::Home);
                    return 0;
                case IdBrowse:
                case IdBack:
                    SetPage(*state, Page::Browse);
                    return 0;
                case IdQueue:
                    SetPage(*state, Page::Queue);
                    return 0;
                case IdHomeSearch:
                    SearchFromHome(*state);
                    return 0;
                case IdQueueClear:
                    state->queue.erase(std::remove_if(state->queue.begin(), state->queue.end(), RowFinished), state->queue.end());
                    UpdateDock(*state);
                    return 0;
                case IdInstalled:
                {
                    const Status status = ShowInstalledAppsManager(window);
                    if (IsWindow(window))
                        state->worker.RequestInstalled();
                    if (!status)
                    {
                        const std::wstring message = WideFromUtf8(status.message);
                        MessageBoxW(window, message.c_str(), L"Installed apps", MB_OK | MB_ICONERROR);
                    }
                    return 0;
                }
                case IdAbout:
                    ShowAbout(window);
                    return 0;
                case IDOK:
                    if (GetFocus() == state->search)
                        SetFocus(state->list);
                    else if (GetFocus() == state->homeSearch)
                        SearchFromHome(*state);
                    else if (GetFocus() == state->list && state->selected >= 0)
                    {
                        KillTimer(window, TimerSelect);
                        ShowDetails(*state);
                        SetPage(*state, Page::Details);
                    }
                    return 0;
                case IDCANCEL:
                    if (state->page == Page::Details || state->page == Page::Queue || state->page == Page::Home)
                        SetPage(*state, Page::Browse);
                    else if (GetWindowTextLengthW(state->search))
                    {
                        SetWindowTextW(state->search, L"");
                        SetFocus(state->search);
                    }
                    else
                        DestroyWindow(window);
                    return 0;
                default:
                    return 0;
            }
        case MessageCatalogReady:
        {
            CatalogResult *result = reinterpret_cast<CatalogResult *>(lParam);
            state->loading = false;
            UpdateActionButtons(*state);
            if (!result->ok)
            {
                state->failure = result->error;
                InfoBlock title;
                title.kind = BlockKind::Title;
                title.text = L"The winget catalog is not available";
                InfoBlock reason;
                reason.kind = BlockKind::Body;
                reason.text = WideFromUtf8(result->error);
                InfoBlock hint;
                hint.kind = BlockKind::Status;
                hint.text = L"Run “lntget source update”, or import a source2.msix, then press Refresh.";
                state->info.blocks.clear();
                state->info.blocks.push_back(title);
                state->info.blocks.push_back(reason);
                state->info.blocks.push_back(hint);
                RelayoutInfo(state->info);
                SetPage(*state, Page::Details);
                delete result;
                return 0;
            }
            state->failure.clear();
            state->catalog.packages.swap(result->catalog.packages);
            state->catalog.counts.swap(result->catalog.counts);
            state->installedVersions.swap(result->installed);
            delete result;
            state->placeholder = L"Search " + FormatCount(state->catalog.packages.size()) + L" packages";
            InvalidateRect(state->search, nullptr, TRUE);
            BuildCategoryList(*state);
            ApplyFilter(*state);
            InvalidateRect(state->home, nullptr, FALSE);
            if (state->selectFirst && !state->filtered.empty())
            {
                state->selectFirst = false;
                SetFocus(state->list);
                ListView_SetItemState(state->list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ListView_EnsureVisible(state->list, 0, FALSE);
            }
            std::wstring caption = L"lntget — winget catalog (" + FormatCount(state->catalog.packages.size()) + L" packages)";
            SetWindowTextW(window, caption.c_str());
            return 0;
        }
        case MessageDetailsReady:
        {
            DetailResult *result = reinterpret_cast<DetailResult *>(lParam);
            if (static_cast<uint32_t>(wParam) != state->generation ||
                state->selected < 0 || static_cast<std::size_t>(state->selected) >= state->filtered.size())
            {
                delete result;
                return 0;
            }
            const GuiPackage &package = state->catalog.packages[state->filtered[state->selected]];
            if (result->stage >= 2)
                StopSpinner(*state);
            if (result->stage >= 3)
                state->cache[package.utf8Id + "/" + package.utf8Version] = *result;
            SetInfoBlocks(*state, package, result);
            if (result->sizePending)
                StartSizeAnimation(*state);
            else
                StopSizeAnimation(*state);
            delete result;
            return 0;
        }
        case MessageInstalledReady:
        {
            InstalledVersions *versions = reinterpret_cast<InstalledVersions *>(lParam);
            state->installedVersions.swap(*versions);
            delete versions;
            UpdateActionButtons(*state);
            if (state->selected >= 0 && static_cast<std::size_t>(state->selected) < state->filtered.size())
            {
                SetInfoBlocks(*state, state->catalog.packages[state->filtered[state->selected]],
                              state->hasShownResult ? &state->shownResult : nullptr);
            }
            return 0;
        }
        case MessageOperationUpdate:
        {
            OperationUpdate *update = reinterpret_cast<OperationUpdate *>(lParam);
            ApplyOperationUpdate(*state, *update);
            delete update;
            return 0;
        }
        case WM_DESTROY:
            StopSpinner(*state);
            StopSizeAnimation(*state);
            state->runner.Stop();
            state->worker.Stop();
            state->theme.Destroy();
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

Status RunCatalogGui(SourceManager &source, const std::string &initialQuery)
{
    FreeConsole();

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    CatalogWindow state;
    state.source = &source;
    state.query = AsciiLower(Trim(initialQuery));
    state.selectFirst = !state.query.empty();
    state.theme.Create();

    HINSTANCE instance = GetModuleHandleW(nullptr);
    const struct
    {
        const wchar_t *name;
        WNDPROC procedure;
    } Classes[] = {
        {L"LntGetInfoPane", InfoPaneProc},
        {L"LntGetScrollStrip", StripProc},
        {L"LntGetDock", DockProc},
        {L"LntGetQueuePage", QueuePageProc},
        {L"LntGetHome", HomeProc},
    };
    for (const auto &entry : Classes)
    {
        WNDCLASSEXW pane{};
        pane.cbSize = sizeof(pane);
        pane.lpfnWndProc = entry.procedure;
        pane.hInstance = instance;
        pane.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        pane.lpszClassName = entry.name;
        RegisterClassExW(&pane);
    }

    WNDCLASSEXW catalog{};
    catalog.cbSize = sizeof(catalog);
    catalog.lpfnWndProc = CatalogProc;
    catalog.hInstance = instance;
    catalog.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    catalog.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_LNTGET));
    catalog.hIconSm = reinterpret_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_LNTGET), IMAGE_ICON,
                                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    catalog.lpszClassName = L"LntGetCatalog";
    if (!RegisterClassExW(&catalog))
    {
        const DWORD error = GetLastError();
        state.theme.Destroy();
        return Status::Fail(error, "cannot register the catalog window class: " + WindowsErrorMessage(error));
    }

    RECT work{0, 0, 1024, 720};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = std::min<int>(state.theme.Px(1040), work.right - work.left - 40);
    const int height = std::min<int>(state.theme.Px(720), work.bottom - work.top - 40);
    HWND window = CreateWindowExW(0, L"LntGetCatalog", L"lntget — winget catalog",
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                  work.left + (work.right - work.left - width) / 2,
                                  work.top + (work.bottom - work.top - height) / 2,
                                  width, height, nullptr, nullptr, instance, &state);
    if (!window)
    {
        const DWORD error = GetLastError();
        state.theme.Destroy();
        return Status::Fail(error, "cannot create the catalog window: " + WindowsErrorMessage(error));
    }

    if (!state.query.empty())
        SetWindowTextW(state.search, WideFromUtf8(state.query).c_str());
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);

    if (!state.worker.Start(window, &source) || !state.runner.Start(window, &source))
    {
        DestroyWindow(window);
        return Status::Fail(ERROR_NOT_ENOUGH_MEMORY, "cannot start the catalog worker threads");
    }
    state.worker.RequestCatalog(false);
    UpdateActionButtons(state);

    MessageBoxW(window,
                L"The winget catalog contains applications published for Windows. Some packages may not install or run correctly on LiberNT yet.",
                L"lntget compatibility notice", MB_OK | MB_ICONWARNING);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (message.message == WM_KEYDOWN && (message.wParam == 'F' || message.wParam == 'K') && (GetKeyState(VK_CONTROL) & 0x8000))
        {
            SetFocus(state.search);
            SendMessageW(state.search, EM_SETSEL, 0, -1);
            continue;
        }
        if (IsDialogMessageW(window, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return Status::Ok();
}

} // namespace lntget
