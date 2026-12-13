/*
 * PROJECT:     LiberNT Driver Installer
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Driver inventory and Microsoft Update Catalog installer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "catalog.hpp"
#include "devices.hpp"
#include "resource.h"
#include "text.hpp"
#include "trust.hpp"

#include <commctrl.h>
#include <libernt/pkgqueue.h>
#include <dwmapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <climits>
#include <wctype.h>
#include <map>
#include <set>

namespace lntdrv
{

namespace
{

enum : UINT
{
    WM_APP_PROGRESS = WM_APP + 1,
    WM_APP_FOUND,
    WM_APP_INSTALLED,
    WM_APP_ACTION,
    WM_APP_NAME,
    WM_APP_SCAN_DONE,
    WM_APP_SCAN_WAIT,
    WM_APP_ITEMSTATE,
};

enum Page
{
    PageDevices,
    PageInstall,
    PageDone,
    PageHistory,
    PageCount
};

enum class ChoiceState
{
    Missing,
    Newer,
    Same,
    Older
};

struct PageInfo
{
    UINT Template;
    UINT Title;
    UINT Subtitle;
};

const PageInfo Pages[PageCount] =
{
    { IDD_DEVICES, IDS_DEVICES_TITLE, IDS_DEVICES_SUBTITLE },
    { IDD_PROGRESS, IDS_INSTALL_TITLE, 0 },
    { IDD_DONE, IDS_DONE_TITLE, IDS_DONE_SUBTITLE },
    { IDD_HISTORY, IDS_HISTORY_TITLE, IDS_HISTORY_SUBTITLE },
};

const DWORD ChildInstallWait = 15000;
const DWORD ChildPollPeriod = 250;
const UINT_PTR SpinnerTimer = 1;
const UINT SpinnerInterval = 90;
const int SpinnerDots[8][2] = { { 1000, 0 }, { 707, 707 }, { 0, 1000 }, { -707, 707 },
                                { -1000, 0 }, { -707, -707 }, { 0, -1000 }, { 707, -707 } };
const size_t MaximumCandidates = 3;
const ULONGLONG RatePeriod = 700;
const unsigned SearchWorkers = 6;
const unsigned ScanDetailWorkers = 2;

struct ProgressMessage
{
    std::wstring Text;
    std::wstring Detail;
    std::wstring Speed;
    int Percent;
    size_t Finished;
    size_t Total;
};

struct FoundMessage
{
    std::wstring InstanceId;
    std::vector<CatalogUpdate> Updates;
    DWORD Error;
    std::wstring Note;
};

struct Choice
{
    DeviceInfo Device;
    CatalogUpdate Update;
    ChoiceState State;
};

struct Outcome
{
    std::wstring Device;
    std::wstring Driver;
    std::wstring Detail;
    DWORD Error;
    BOOL Reboot;
    bool Skipped;
    std::wstring Note;
};

struct InstalledMessage
{
    std::vector<Outcome> Outcomes;
    bool Cancelled;
};

struct ItemStateMessage
{
    ULONG Index;
    PKGQ_STATE State;
    ULONG Percent;
};

struct ActionMessage
{
    DWORD Error;
    BOOL Reboot;
};

struct NameMessage
{
    std::wstring InstanceId;
    std::wstring Name;
};

class Reporter
{
public:
    virtual void operator()(const std::wstring &text, int percent) const = 0;

    virtual void Download(const std::wstring &text, int percent, const std::wstring &speed) const
    {
        (*this)(speed.empty() ? text : text + L" " + speed, percent);
    }
};

class CancelFlag
{
public:
    CancelFlag() : m_Value(0), m_References(1) {}
    CancelFlag(const CancelFlag &) = delete;
    CancelFlag &operator=(const CancelFlag &) = delete;

    void AddRef()
    {
        InterlockedIncrement(&m_References);
    }

    void Release()
    {
        if (!InterlockedDecrement(&m_References))
            delete this;
    }

    volatile LONG *Value()
    {
        return &m_Value;
    }

private:
    volatile LONG m_Value;
    volatile LONG m_References;
};

template <class T>
void Post(HWND hwnd, UINT message, UINT job, T *payload)
{
    if (!PostMessageW(hwnd, message, job, (LPARAM)payload))
        delete payload;
}

bool IsCancelled(CancelFlag *cancel)
{
    return cancel && InterlockedCompareExchange(cancel->Value(), 0, 0) != 0;
}

std::wstring CatalogNote(const DeviceInfo &device, const std::vector<CatalogUpdate> &updates, DWORD error,
                         const std::wstring &others)
{
    if (error == ERROR_NOT_SUPPORTED)
        return LoadText(IDS_NOTE_NOT_SEARCHABLE);
    if (error == ERROR_LNTDRV_OTHER_ARCH)
        return FormatText(IDS_NOTE_OTHER_ARCH, NativeArchitecture(), others);
    if (error == ERROR_LNTDRV_OTHER_WINDOWS)
        return LoadText(IDS_NOTE_OTHER_WINDOWS);
    if (error == ERROR_NOT_FOUND || (!error && updates.empty()))
        return LoadText(IDS_NOTE_NOT_FOUND);
    if (error)
        return FormatText(IDS_NOTE_FAILED, ErrorText(error));
    switch (CompareVersionText(device, updates.front().Version, updates.front().HardwareIds))
    {
        case DriverOrder::Missing:
            return FormatText(IDS_NOTE_AVAILABLE, updates.front().Version);
        case DriverOrder::Newer:
            return FormatText(IDS_NOTE_NEWER, updates.front().Version);
        default:
            return LoadText(IDS_NOTE_CURRENT);
    }
}

ChoiceState StateOf(const DeviceInfo &device, const CatalogUpdate &update, const std::vector<HistoryEntry> &history)
{
    const HistoryEntry *entry = CatalogEntryInUse(device, history);

    if (entry && _wcsicmp(entry->UpdateId.c_str(), update.Id.c_str()) == 0)
        return ChoiceState::Same;
    switch (CompareVersionText(device, update.Version, update.HardwareIds))
    {
        case DriverOrder::Missing:
            return ChoiceState::Missing;
        case DriverOrder::Newer:
            return ChoiceState::Newer;
        case DriverOrder::Same:
            return ChoiceState::Same;
        default:
            return ChoiceState::Older;
    }
}

std::wstring OfferedVersion(const CatalogUpdate &update)
{
    return !update.Version.empty() && iswdigit(update.Version[0]) ? update.Version : update.LastUpdated;
}

bool Updatable(const DeviceInfo &device)
{
    return !CatalogQueries(device).empty();
}

bool Selectable(ChoiceState state)
{
    return state == ChoiceState::Missing || state == ChoiceState::Newer;
}

bool SearchFailed(DWORD error)
{
    return error && error != ERROR_NOT_FOUND && error != ERROR_NOT_SUPPORTED && error != ERROR_CANCELLED &&
           error != ERROR_LNTDRV_OTHER_ARCH && error != ERROR_LNTDRV_OTHER_WINDOWS;
}

SearchPlan DevicePlan(const DeviceInfo &device);

DWORD SearchDevice(Catalog &catalog, const DeviceInfo &device, std::vector<CatalogUpdate> &updates)
{
    SearchPlan plan = DevicePlan(device);

    updates.clear();
    if (plan.Ids.empty())
        return ERROR_NOT_SUPPORTED;
    return catalog.FindUpdates(plan, updates);
}

class PlanSink
{
public:
    virtual bool operator()(size_t index, SearchPlan &plan) = 0;
};

SearchPlan DevicePlan(const DeviceInfo &device)
{
    SearchPlan plan;

    plan.Ids = CatalogQueries(device);
    plan.Terms = CatalogSearchTerms(plan.Ids);
    if (!plan.Ids.empty())
    {
        plan.HardwareIds = device.HardwareIds;
        plan.CompatibleIds = device.CompatibleIds;
    }
    return plan;
}

struct ScanWork
{
    std::vector<SearchPlan> *Plans;
    PlanSink *Sink;
    volatile LONG *Cancel;
    ThrottleCallback *Throttle;
    HANDLE Report;
    volatile LONG Next;
    volatile LONG Parked;
    volatile LONG Pending;
    volatile LONG Error;
    volatile LONG Searches;
};

DWORD WINAPI ScanWorker(LPVOID parameter)
{
    ScanWork *work = (ScanWork *)parameter;
    Catalog catalog;

    catalog.SetCancel(work->Cancel);
    catalog.SetThrottleCallback(work->Throttle);
    catalog.SetThrottleWait(false);
    catalog.SetDetailWorkers(ScanDetailWorkers);
    for (;;)
    {
        LONG index = InterlockedIncrement(&work->Next);
        SearchPlan *plan;
        DWORD error;

        if (index >= (LONG)work->Plans->size() || InterlockedCompareExchange(&work->Error, 0, 0))
            break;
        plan = &(*work->Plans)[index];
        if (plan->Complete || plan->Terms.empty())
            continue;
        error = catalog.Advance(*plan);
        if (error == ERROR_CANCELLED)
        {
            InterlockedExchange(&work->Error, (LONG)error);
            break;
        }
        if (!plan->Complete)
        {
            if (error == ERROR_LNTDRV_CATALOG_THROTTLED)
                InterlockedExchange(&work->Parked, 1);
            else if (IsOfflineError(error))
            {
                InterlockedExchange(&work->Error, (LONG)error);
                break;
            }
            InterlockedExchange(&work->Pending, 1);
            continue;
        }
        if (work->Report && WaitForSingleObject(work->Report, INFINITE) != WAIT_FAILED)
        {
            bool more = (*work->Sink)((size_t)index, *plan);

            ReleaseMutex(work->Report);
            if (!more)
            {
                InterlockedExchange(&work->Error, (LONG)ERROR_CANCELLED);
                break;
            }
        }
    }
    InterlockedExchangeAdd(&work->Searches, (LONG)catalog.Searches());
    return 0;
}

DWORD ScanPlans(Catalog &catalog, std::vector<SearchPlan> &plans, PlanSink &sink)
{
    ScanWork work = { &plans, &sink, NULL, NULL, NULL, -1, 0, 0, ERROR_SUCCESS, 0 };
    DWORD error = ERROR_SUCCESS;

    catalog.SetThrottleWait(false);
    work.Cancel = catalog.Cancel();
    work.Throttle = catalog.Throttle();
    work.Report = CreateMutexW(NULL, FALSE, NULL);
    for (;;)
    {
        std::vector<HANDLE> threads;

        work.Next = -1;
        work.Parked = 0;
        work.Pending = 0;
        for (unsigned i = 0; i < SearchWorkers; i++)
        {
            HANDLE thread = CreateThread(NULL, 0, ScanWorker, &work, 0, NULL);

            if (thread)
                threads.push_back(thread);
        }
        if (threads.empty())
            ScanWorker(&work);
        else
        {
            WaitForMultipleObjects((DWORD)threads.size(), threads.data(), TRUE, INFINITE);
            for (HANDLE thread : threads)
                CloseHandle(thread);
        }
        error = (DWORD)work.Error;
        if (error || !work.Pending)
            break;
        if (work.Parked)
        {
            error = catalog.WaitForSearchWindow();
            if (error)
                break;
        }
    }
    if (work.Report)
        CloseHandle(work.Report);
    catalog.AddSearches((unsigned)work.Searches);
    return error == ERROR_CANCELLED ? error : (IsOfflineError(error) ? error : ERROR_SUCCESS);
}

std::wstring SafeFileName(const std::wstring &name)
{
    size_t slash = name.find_last_of(L"\\/");
    std::wstring file = slash == std::wstring::npos ? name : name.substr(slash + 1);

    if (file.empty() || file == L"." || file == L".." || file.find(L':') != std::wstring::npos)
        return std::wstring();
    return file;
}

static DWORD CheckChildFunctions(HWND owner, const DeviceInfo &device, const CatalogUpdate &update,
                                 const std::wstring &matchingId, const FunctionState &before, HistoryEntry &entry,
                                 BOOL &reboot)
{
    FunctionState after;
    DeviceInfo current;
    DWORD rolled = ERROR_NO_SUCH_DEVINST, saved = ERROR_SUCCESS;
    ULONGLONG deadline = GetTickCount64() + ChildInstallWait;

    /* A bus reports its functions level by level after it starts; wait until each one is back or lacks a driver */
    for (;;)
    {
        ULONGLONG now = GetTickCount64();

        CMP_WaitNoPendingInstallEvents(now < deadline ? (DWORD)(deadline - now) : 0);
        after = ChildFunctions(device.InstanceId);
        if (FunctionsSettled(before, after) || GetTickCount64() >= deadline)
            break;
        Sleep(ChildPollPeriod);
    }
    Trace(L"result: " + device.InstanceId + L": " + NumberText(after.Working.size()) + L" function(s) working, " +
          NumberText(after.Driverless.size()) + L" without a driver, " + NumberText(before.Working.size()) +
          L" working before");
    if (!LeavesFunctionsDriverless(before, after))
        return ERROR_SUCCESS;
    if (FindDevice(device.InstanceId, current))
    {
        entry.Inf = current.Inf;
        rolled = RollBackDriver(owner, entry, reboot);
    }
    if (!device.HardwareIds.empty())
    {
        saved = RememberUnfitUpdate(HKEY_LOCAL_MACHINE, update.Id, device.HardwareIds.front());
        if (!saved)
            saved = RememberUnfitMatch(HKEY_LOCAL_MACHINE, matchingId, device.HardwareIds.front());
    }
    Trace(L"result: " + device.InstanceId + L": back to " + entry.PreviousInf + L": " + CodeText(rolled) +
          (saved ? L"; cannot remember the update: " + CodeText(saved)
                 : L"; later scans skip updates that install through " + matchingId));
    if (!rolled && !current.Inf.empty())
    {
        if (SetupUninstallOEMInfW(current.Inf.c_str(), 0, NULL))
            Trace(L"result: " + current.Inf + L" removed from the driver store");
        else
            Trace(L"result: " + current.Inf + L" kept in the driver store: " + CodeText(GetLastError()));
    }
    entry.Inf = rolled ? current.Inf : entry.PreviousInf;
    return ERROR_LNTDRV_DRIVERLESS_FUNCTION;
}

class DownloadProgress : public ProgressCallback
{
public:
    DownloadProgress(const Reporter &reporter, const std::wstring &text)
        : m_Report(reporter), m_Text(text), m_Last(-2), m_Tick(GetTickCount64()), m_Bytes(0), m_Rate(0)
    {
    }

    void operator()(ULONGLONG received, ULONGLONG total)
    {
        ULONGLONG now = GetTickCount64(), elapsed = now - m_Tick;
        int step = total ? (int)(received * 100 / total) : (int)(received >> 18);

        if (elapsed >= RatePeriod && received >= m_Bytes)
        {
            m_Rate = (received - m_Bytes) * 1000 / elapsed;
            m_Tick = now;
            m_Bytes = received;
        }
        if (step != m_Last)
        {
            m_Last = step;
            m_Report.Download(m_Text, total ? step : -1, SpeedText(m_Rate));
        }
    }

private:
    const Reporter &m_Report;
    std::wstring m_Text;
    int m_Last;
    ULONGLONG m_Tick;
    ULONGLONG m_Bytes;
    ULONGLONG m_Rate;
};

static const WCHAR PackageReadyName[] = L"\\ready";
static const WCHAR PackageSourcesName[] = L"\\sources";

/* Lists the shared download cache files an update was unpacked from, one path per line. */
static void RememberSources(const std::wstring &directory, const std::vector<std::wstring> &sources)
{
    std::wstring text;
    HANDLE file;
    DWORD written;

    for (const std::wstring &source : sources)
        text += source + L"\n";
    file = CreateFileW((directory + PackageSourcesName).c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, text.data(), (DWORD)(text.size() * sizeof(WCHAR)), &written, NULL);
    CloseHandle(file);
}

/* An installed update needs its downloads no more: they leave the shared cache. */
static void DiscardSources(const std::wstring &directory)
{
    HANDLE file = CreateFileW((directory + PackageSourcesName).c_str(), GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER size;
    std::wstring text;
    DWORD read = 0;
    size_t start = 0, end;

    if (file == INVALID_HANDLE_VALUE)
        return;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < 64 * 1024)
    {
        text.resize((size_t)size.QuadPart / sizeof(WCHAR));
        if (!ReadFile(file, &text[0], (DWORD)(text.size() * sizeof(WCHAR)), &read, NULL))
            text.clear();
        text.resize(read / sizeof(WCHAR));
    }
    CloseHandle(file);
    while ((end = text.find(L'\n', start)) != std::wstring::npos)
    {
        if (end > start)
            PkgqCacheDiscard(text.substr(start, end - start).c_str());
        start = end + 1;
    }
}

static bool PackageReady(const std::wstring &directory)
{
    return !directory.empty() && GetFileAttributesW((directory + PackageReadyName).c_str()) != INVALID_FILE_ATTRIBUTES;
}

static DWORD DownloadPackage(const CatalogUpdate &update, const Reporter &report, CancelFlag *cancel)
{
    Catalog catalog;
    std::vector<CatalogFile> files;
    std::wstring directory = PackageDirectory(update.Id), package = directory + L"\\package";
    DWORD error;

    catalog.SetCancel(cancel ? cancel->Value() : NULL);
    report(LoadText(update.Revision.empty() ? IDS_PROGRESS_QUERY : IDS_PROGRESS_QUERY_UPDATE), -1);
    error = PrepareDownloads();
    if (error)
        Trace(L"download: cannot prepare the download folder: " + CodeText(error));
    if (!error)
    {
        error = catalog.QueryFiles(update, files);
        if (error)
            Trace(L"download: cannot list the files of update " + update.Id + L": " + CodeText(error));
        else
            Trace(L"download: update " + update.Id + L" has " + NumberText(files.size()) + L" file(s)");
    }
    if (!error && directory.empty())
        error = ERROR_PATH_NOT_FOUND;
    if (!error)
    {
        int created = SHCreateDirectoryExW(NULL, directory.c_str(), NULL);
        if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
            error = (DWORD)created;
        DeleteTree(package);
    }
    std::vector<std::wstring> sources;
    for (size_t i = 0; !error && i < files.size(); i++)
    {
        std::wstring name = SafeFileName(files[i].FileName), path;
        DownloadProgress progress(report, FormatText(IDS_PROGRESS_DOWNLOADING, update.Title));
        WCHAR cached[MAX_PATH];

        if (name.empty())
        {
            error = ERROR_INVALID_DATA;
            break;
        }
        error = PkgqCachePath(files[i].Url.c_str(), name.c_str(), cached, ARRAYSIZE(cached));
        if (error)
        {
            Trace(L"download: no cache entry for " + name + L": " + CodeText(error));
            break;
        }
        path = cached;
        error = catalog.Download(files[i], path, &progress);
        if (error)
        {
            Trace(L"download: " + name + L" failed: " + CodeText(error));
            PkgqCacheDiscard(path.c_str());
        }
        else
        {
            if (PkgqCacheCommit(path.c_str()) != ERROR_SUCCESS)
                Trace(L"download: " + name + L" stays out of the download cache");
            sources.push_back(path);
        }
        if (!error)
        {
            report(LoadText(IDS_PROGRESS_UNPACK), -1);
            error = ExtractPackage(path, package);
            if (error)
                Trace(L"unpack: " + name + L" failed: " + CodeText(error));
        }
    }
    if (!error && IsCancelled(cancel))
        error = ERROR_CANCELLED;
    if (!error)
    {
        RememberSources(directory, sources);
        HANDLE ready = CreateFileW((directory + PackageReadyName).c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, NULL);

        if (ready == INVALID_HANDLE_VALUE)
            error = GetLastError();
        else
            CloseHandle(ready);
    }
    return error;
}

/* Fetches an update before any install of the run, so a driver that restarts the network cannot cut later downloads */
static DWORD PrefetchPackage(const CatalogUpdate &update, const Reporter &report, CancelFlag *cancel)
{
    DWORD error;

    if (PackageReady(PackageDirectory(update.Id)))
        return ERROR_SUCCESS;
    error = DownloadPackage(update, report, cancel);
    Trace(L"download: update " + update.Id + (error ? L" not fetched before the installs: " + CodeText(error)
                                                       : std::wstring(L" fetched before the installs")));
    return error;
}

static void DiscardPrefetchedPackage(const std::wstring &updateId)
{
    std::wstring directory = PackageDirectory(updateId);

    if (PackageReady(directory))
        DeleteTree(directory);
}

DWORD RunInstall(HWND owner, const DeviceInfo &device, const CatalogUpdate &update, BOOL &reboot,
                 std::wstring &detail, const Reporter &report, CancelFlag *cancel)
{
    std::wstring offered = OfferedName(update);
    std::wstring directory = PackageDirectory(update.Id), package = directory + L"\\package";
    HistoryEntry entry;
    PackageDriver driver;
    FunctionState functions;
    bool uncovered = false, prefetched = PackageReady(directory);
    DWORD error;

    reboot = FALSE;
    detail.clear();
    entry.Action = L"install";
    entry.UpdateId = update.Id;
    entry.Title = update.Title;
    entry.Version = update.Version;
    entry.Device = device.Name;
    entry.InstanceId = device.InstanceId;
    entry.PreviousInf = device.Inf;
    entry.PreviousVersion = device.DriverVersion;

    Trace(L"install: " + device.Name + L" (" + device.InstanceId + L"): " + update.Title + L" " + update.Version +
          L", update " + update.Id);
    if (prefetched)
    {
        Trace(L"download: update " + update.Id + L" was fetched before the installs");
        error = ERROR_SUCCESS;
    }
    else
    {
        error = DownloadPackage(update, report, cancel);
        DeleteFileW((directory + PackageReadyName).c_str());
    }
    if (!error && IsCancelled(cancel))
        error = ERROR_CANCELLED;
    if (!error)
    {
        report(LoadText(IDS_PROGRESS_VERIFY), -1);
        error = VerifyPackage(package, detail);
        if (error == ERROR_LNTDRV_NOT_COVERED)
        {
            /* A file of another model's section may be outside the catalog; decide on this driver's files below */
            uncovered = true;
            error = ERROR_SUCCESS;
        }
        else if (error)
        {
            Trace(L"verify: " + device.Name + L": signature check failed: " + CodeText(error) + L" " + detail);
            detail = LoadText(IDS_RESULT_UNSIGNED);
            error = ERROR_SUCCESS;
        }
    }
    if (!error)
    {
        report(LoadText(IDS_PROGRESS_CHECK), -1);
        error = FindPackageDriver(device, PackageInfs(package), driver);
        if (error == ERROR_NO_COMPAT_DRIVERS && !device.HardwareIds.empty())
        {
            DWORD saved = RememberUnfitUpdate(HKEY_LOCAL_MACHINE, update.Id, device.HardwareIds.front());

            Trace(L"check: update " + update.Id + L" has no driver for " + device.HardwareIds.front() +
                  (saved ? L"; cannot remember it: " + CodeText(saved) : L"; later scans skip it"));
        }
    }
    if (!error && uncovered)
    {
        std::vector<std::wstring> queued;

        error = QueuedFiles(driver, queued);
        if (error)
            Trace(L"verify: cannot list the files " + driver.Inf + L" section " + driver.Section + L" copies: " +
                  CodeText(error));
        if (!error)
        {
            error = VerifyPackage(package, detail, &queued);
            if (error)
                Trace(L"verify: the files of " + driver.Section + L" are not covered by the package catalog: " +
                      CodeText(error) + L" " + detail);
        }
    }
    if (!error)
    {
        DriverOrder order = CompareWithInstalled(device, driver);

        entry.HardwareId = driver.HardwareId;
        if (order == DriverOrder::Same)
            error = ERROR_LNTDRV_ALREADY_INSTALLED;
        else if (order == DriverOrder::Older)
            error = ERROR_LNTDRV_NOT_NEWER;
        if (error)
            Trace(L"check: installed " + device.Inf + L" " + device.DriverVersion + L" rank 0x" +
                  HexText(InstalledPackageRank(device)) + L" is " +
                  (order == DriverOrder::Same ? L"the same as" : L"newer than") + L" " + driver.Inf + L" rank 0x" +
                  HexText(driver.Rank));
    }
    if (!error)
    {
        std::wstring protectedFile;

        error = FindProtectedFile(driver, protectedFile);
        if (error == ERROR_LNTDRV_PROTECTED_FILE)
            detail = protectedFile;
        if (error)
            Trace(L"check: " + driver.Inf + L" would replace a protected system file " + protectedFile + L": " +
                  CodeText(error));
    }
    if (!error && IsCancelled(cancel))
        error = ERROR_CANCELLED;
    if (!error)
    {
        report(FormatText(IDS_PROGRESS_INSTALL, offered), -1);
        functions = ChildFunctions(device.InstanceId);
        error = InstallPackageDriver(owner, driver, false, reboot);
    }
    if (!error && !reboot && !functions.Working.empty())
        error = CheckChildFunctions(owner, device, update, driver.HardwareId, functions, entry, reboot);
    entry.Result = error;
    entry.Reboot = reboot;
    if (!error)
    {
        DeviceInfo current;
        if (FindDevice(device.InstanceId, current))
        {
            entry.Inf = current.Inf;
            Trace(L"result: " + device.InstanceId + L" now uses " + current.Inf + L" " + current.DriverVersion +
                  L", service " + current.Service + (current.Started ? L", started" : L", not started") +
                  (current.Problem ? L", problem " + NumberText(current.Problem) : L""));
        }
        else
        {
            Trace(L"result: " + device.InstanceId + L" is no longer present after the install");
        }
        DiscardSources(directory);
        if (!prefetched)
            DeleteTree(directory);
    }
    else
    {
        Trace(L"result: " + device.Name + L" (" + device.InstanceId + L"): " + update.Title + L" not installed: " +
              CodeText(error));
    }
    SaveHistory(entry);
    return error;
}

std::wstring OutcomeText(const Outcome &outcome)
{
    std::wstring text;

    if (!outcome.Note.empty())
        return outcome.Note;
    if (outcome.Skipped)
        return LoadText(IDS_RESULT_SKIPPED);
    if (!outcome.Error)
    {
        text = LoadText(outcome.Reboot ? IDS_RESULT_REBOOT : IDS_RESULT_INSTALLED);
        return outcome.Detail.empty() ? text : FormatText(IDS_RESULT_FILE, text, outcome.Detail);
    }
    text = ErrorText(outcome.Error);
    return outcome.Detail.empty() ? text : FormatText(IDS_RESULT_FILE, text, outcome.Detail);
}

std::wstring HistoryResult(const HistoryEntry &entry)
{
    if (entry.Result)
        return ErrorText(entry.Result);
    return LoadText(entry.Reboot ? IDS_RESULT_REBOOT : IDS_RESULT_INSTALLED);
}

UINT ActionText(const std::wstring &action)
{
    if (action == L"rollback")
        return IDS_ACTION_ROLLBACK;
    if (action == L"remove")
        return IDS_ACTION_REMOVE;
    return IDS_ACTION_INSTALL;
}

void SetCell(HWND list, int item, int column, const std::wstring &text)
{
    LVITEMW cell = { 0 };

    cell.iSubItem = column;
    cell.pszText = (LPWSTR)text.c_str();
    SendMessageW(list, LVM_SETITEMTEXTW, item, (LPARAM)&cell);
}

int AddRow(HWND list, const std::wstring &text)
{
    LVITEMW item = { 0 };

    item.mask = LVIF_TEXT;
    item.iItem = INT_MAX;
    item.pszText = (LPWSTR)text.c_str();
    return (int)SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item);
}

template <size_t Count>
void InitList(HWND list, DWORD extraStyle, const std::pair<UINT, int> (&columns)[Count])
{
    RECT client;
    int width;

    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | extraStyle);
    GetClientRect(list, &client);
    width = client.right - GetSystemMetrics(SM_CXVSCROLL);
    for (size_t i = 0; i < Count; i++)
    {
        LVCOLUMNW column = { 0 };
        std::wstring title = LoadText(columns[i].first);

        column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        column.pszText = (LPWSTR)title.c_str();
        column.cx = width * columns[i].second / 100;
        column.iSubItem = (int)i;
        SendMessageW(list, LVM_INSERTCOLUMNW, i, (LPARAM)&column);
    }
}

int SelectedRow(HWND list)
{
    return ListView_GetNextItem(list, -1, LVNI_SELECTED);
}

void PaintPanelEdge(HDC hdc, int x, int y, int cx, int cy, int radius, COLORREF color)
{
    BITMAPINFO bmi = {};
    ULONG *bits = NULL;
    HBITMAP bitmap;
    HDC memory;
    LONG limit = (LONG)radius * 8 * (LONG)radius * 8;

    if (cx <= 0 || cy <= 0)
        return;
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    bitmap = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (!bitmap)
        return;
    for (int j = 0; j < cy; j++)
    {
        for (int i = 0; i < cx; i++)
        {
            ULONG alpha = 255;

            if (i < radius && j < radius)
            {
                ULONG inside = 0;

                for (int sy = 0; sy < 4; sy++)
                {
                    for (int sx = 0; sx < 4; sx++)
                    {
                        LONG dx = radius * 8 - (i * 8 + sx * 2 + 1);
                        LONG dy = radius * 8 - (j * 8 + sy * 2 + 1);

                        if (dx * dx + dy * dy <= limit)
                            inside++;
                    }
                }
                alpha = inside * 255 / 16;
            }
            bits[(size_t)j * cx + i] = (alpha << 24) | ((GetRValue(color) * alpha / 255) << 16) |
                                       ((GetGValue(color) * alpha / 255) << 8) | (GetBValue(color) * alpha / 255);
        }
    }
    memory = CreateCompatibleDC(hdc);
    if (memory)
    {
        HGDIOBJ old = SelectObject(memory, bitmap);

        BitBlt(hdc, x, y, cx, cy, memory, 0, 0, SRCCOPY);
        SelectObject(memory, old);
        DeleteDC(memory);
    }
    DeleteObject(bitmap);
}

INT_PTR CALLBACK DetailsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
        case WM_INITDIALOG:
            SetDlgItemTextW(hwnd, IDC_DETAILS_TEXT, (LPCWSTR)lParam);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(hwnd, IDOK);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

class Job
{
public:
    virtual ~Job() {}
    virtual void Run() = 0;
};

class ScanJob : public Job
{
public:
    ScanJob(HWND hwnd, const std::vector<DeviceInfo> &devices, UINT scan, CancelFlag *cancel)
        : m_hwnd(hwnd), m_Devices(devices), m_Scan(scan), m_Cancel(cancel)
    {
        m_Cancel->AddRef();
    }

    ~ScanJob()
    {
        m_Cancel->Release();
    }

    void Run()
    {
        class ScanThrottle : public ThrottleCallback
        {
        public:
            ScanThrottle(HWND hwnd, UINT scan) : m_hwnd(hwnd), m_Scan(scan) {}

            void operator()(DWORD seconds)
            {
                PostMessageW(m_hwnd, WM_APP_SCAN_WAIT, m_Scan, seconds);
            }

        private:
            HWND m_hwnd;
            UINT m_Scan;
        };
        class ScanSink : public PlanSink
        {
        public:
            ScanSink(ScanJob &job) : m_Job(job) {}

            bool operator()(size_t index, SearchPlan &plan)
            {
                m_Job.Report(m_Job.m_Devices[index], plan.Updates, plan.Error, plan.OtherArchitectures,
                             plan.OtherModel);
                return !IsCancelled(m_Job.m_Cancel);
            }

        private:
            ScanJob &m_Job;
        };
        Catalog catalog;
        ScanThrottle throttle(m_hwnd, m_Scan);
        ScanSink sink(*this);
        std::vector<SearchPlan> plans;
        DWORD failure;

        catalog.SetCancel(m_Cancel->Value());
        catalog.SetThrottleCallback(&throttle);
        std::stable_sort(m_Devices.begin(), m_Devices.end(), [](const DeviceInfo &left, const DeviceInfo &right) {
            return NeedsDriver(left) && !NeedsDriver(right);
        });
        for (const DeviceInfo &device : m_Devices)
            plans.push_back(DevicePlan(device));
        for (size_t i = 0; i < plans.size() && !IsCancelled(m_Cancel); i++)
        {
            if (plans[i].Terms.empty())
                Report(m_Devices[i], std::vector<CatalogUpdate>(), ERROR_NOT_SUPPORTED, std::wstring(), std::wstring());
        }
        failure = ScanPlans(catalog, plans, sink);
        if (failure == ERROR_CANCELLED)
            failure = ERROR_SUCCESS;
        Trace(L"Scan sent " + NumberText(catalog.Searches()) + L" catalog searches");
        PostMessageW(m_hwnd, WM_APP_SCAN_DONE, m_Scan, failure);
    }

    void Report(const DeviceInfo &device, const std::vector<CatalogUpdate> &updates, DWORD error,
                const std::wstring &others, const std::wstring &model)
    {
        FoundMessage *found = new FoundMessage{ device.InstanceId, updates, error, std::wstring() };
        std::wstring name;
        bool unnamed = NeedsDriver(device) && !device.NameResolved;

        found->Note = CatalogNote(device, updates, error, others);
        if (unnamed)
        {
            name = LocalDeviceName(device);
            if (name.empty())
                name = updates.empty() ? model : updates.front().Model;
        }
        if (!name.empty())
        {
            StoreDeviceName(device, name);
            Post(m_hwnd, WM_APP_NAME, m_Scan, new NameMessage{ device.InstanceId, name });
        }
        Trace((name.empty() ? device.Name : name) + L" (" + device.InstanceId + L"): " +
                            found->Note);
        Post(m_hwnd, WM_APP_FOUND, m_Scan, found);
    }

private:
    HWND m_hwnd;
    std::vector<DeviceInfo> m_Devices;
    UINT m_Scan;
    CancelFlag *m_Cancel;
};

class PostProgress : public Reporter
{
public:
    PostProgress(HWND hwnd, UINT job, const std::wstring &step, size_t finished, size_t total)
        : m_hwnd(hwnd), m_Job(job), m_Step(step), m_Finished(finished), m_Total(total)
    {
    }

    void operator()(const std::wstring &text, int percent) const
    {
        Post(m_hwnd, WM_APP_PROGRESS, m_Job,
             new ProgressMessage{ m_Step, text, std::wstring(), percent, m_Finished, m_Total });
    }

    void Download(const std::wstring &text, int percent, const std::wstring &speed) const
    {
        Post(m_hwnd, WM_APP_PROGRESS, m_Job,
             new ProgressMessage{ m_Step, text, speed, percent, m_Finished, m_Total });
    }

private:
    HWND m_hwnd;
    UINT m_Job;
    std::wstring m_Step;
    size_t m_Finished;
    size_t m_Total;
};

class InstallJob : public Job
{
public:
    InstallJob(HWND hwnd, const std::vector<Choice> &chosen, size_t offset, size_t total, UINT job, CancelFlag *cancel)
        : m_hwnd(hwnd), m_Chosen(chosen), m_Offset(offset), m_Total(total), m_Job(job), m_Cancel(cancel)
    {
        m_Cancel->AddRef();
    }

    ~InstallJob()
    {
        m_Cancel->Release();
    }

    /* The table shows each update's own progress; the step lines describe the install that runs. */
    class RowProgress : public Reporter
    {
    public:
        RowProgress(PPKGQ_QUEUE queue, ULONG index) : m_Queue(queue), m_Index(index) {}

        void operator()(const std::wstring &text, int percent) const
        {
            (void)text;
            if (percent >= 0 && percent <= 100)
                PkgqReportProgress(m_Queue, m_Index, (ULONG)percent);
        }

    private:
        PPKGQ_QUEUE m_Queue;
        ULONG m_Index;
    };

    static DWORD CALLBACK QueueDownload(PVOID context, PPKGQ_QUEUE queue, ULONG index)
    {
        InstallJob *self = (InstallJob *)context;
        const Choice &choice = self->m_Chosen[index];
        DeviceInfo current;
        DWORD fetch;

        if (choice.State == ChoiceState::Missing && FindDevice(choice.Device.InstanceId, current) &&
            !NeedsDriver(current))
        {
            self->m_Skipped[index] = true;
            return ERROR_SUCCESS;
        }
        if (IsCancelled(self->m_Cancel))
        {
            PkgqCancel(queue);
            return ERROR_CANCELLED;
        }
        /* Once the catalog is unreachable, later downloads fail the same way without trying */
        if (self->m_Offline)
            return self->m_Offline;
        fetch = PrefetchPackage(choice.Update, RowProgress(queue, index), self->m_Cancel);
        if (IsCancelled(self->m_Cancel))
            PkgqCancel(queue);
        if (!fetch)
            self->m_Fetched[index] = true;
        else if (IsOfflineError(fetch))
            self->m_Offline = fetch;
        self->m_Outcomes[index].Error = fetch;
        return fetch;
    }

    static DWORD CALLBACK QueueInstall(PVOID context, PPKGQ_QUEUE queue, ULONG index)
    {
        InstallJob *self = (InstallJob *)context;
        const Choice &choice = self->m_Chosen[index];
        Outcome &outcome = self->m_Outcomes[index];
        std::wstring step = FormatText(IDS_INSTALL_STEP, NumberText(self->m_Offset + index + 1),
                                       NumberText(self->m_Total), OfferedName(choice.Update));

        if (IsCancelled(self->m_Cancel))
        {
            PkgqCancel(queue);
            outcome.Error = ERROR_CANCELLED;
            return ERROR_CANCELLED;
        }
        if (self->m_Skipped[index])
        {
            outcome.Skipped = true;
            outcome.Error = ERROR_SUCCESS;
            return ERROR_SUCCESS;
        }
        outcome.Error = RunInstall(self->m_hwnd, choice.Device, choice.Update, outcome.Reboot, outcome.Detail,
                                   PostProgress(self->m_hwnd, self->m_Job, step, self->m_Offset + index,
                                                self->m_Total),
                                   self->m_Cancel);
        if (IsCancelled(self->m_Cancel))
            PkgqCancel(queue);
        Post(self->m_hwnd, WM_APP_PROGRESS, self->m_Job,
             new ProgressMessage{ step, std::wstring(), std::wstring(), 100,
                                  self->m_Offset + (size_t)InterlockedIncrement(&self->m_Done), self->m_Total });
        return outcome.Error;
    }

    static VOID CALLBACK QueueChanged(PVOID context, ULONG index, PKGQ_STATE state, ULONG percent, DWORD result)
    {
        InstallJob *self = (InstallJob *)context;

        (void)result;
        Post(self->m_hwnd, WM_APP_ITEMSTATE, self->m_Job, new ItemStateMessage{ index, state, percent });
    }

    void Run()
    {
        InstalledMessage *installed = new InstalledMessage;
        std::vector<ULONG> flags(m_Chosen.size(), 0);
        PKGQ_CALLBACKS callbacks = { this, QueueDownload, QueueInstall, QueueChanged };
        PPKGQ_QUEUE queue;

        installed->Cancelled = false;
        m_Outcomes.clear();
        m_Skipped.assign(m_Chosen.size(), false);
        m_Fetched.assign(m_Chosen.size(), false);
        m_Offline = ERROR_SUCCESS;
        m_Done = 0;
        for (size_t i = 0; i < m_Chosen.size(); i++)
        {
            const Choice &choice = m_Chosen[i];

            m_Outcomes.push_back(Outcome{ choice.Device.Name, choice.Update.Title, std::wstring(), ERROR_SUCCESS,
                                          FALSE, false, std::wstring() });
            /* A network driver restarts the adapter, so it installs once nothing is left to download */
            if (!_wcsicmp(choice.Device.Class.c_str(), L"Net"))
                flags[i] = PKGQ_ITEM_INSTALL_LAST;
        }

        queue = PkgqCreate((ULONG)m_Chosen.size(), flags.data(), &callbacks);
        if (queue)
        {
            PkgqRun(queue);
            for (size_t i = 0; i < m_Chosen.size(); i++)
            {
                if (PkgqGetState(queue, (ULONG)i) == PkgqCancelled)
                {
                    m_Outcomes[i].Error = ERROR_CANCELLED;
                    installed->Cancelled = true;
                }
                else if (m_Outcomes[i].Error == ERROR_CANCELLED)
                {
                    installed->Cancelled = true;
                }
            }
            PkgqDestroy(queue);
        }
        else
        {
            for (Outcome &outcome : m_Outcomes)
                outcome.Error = ERROR_NOT_ENOUGH_MEMORY;
        }
        for (size_t i = 0; i < m_Chosen.size(); i++)
        {
            Trace(m_Chosen[i].Device.Name + L": " + m_Chosen[i].Update.Title + L": " + OutcomeText(m_Outcomes[i]));
            if (m_Fetched[i])
                DiscardPrefetchedPackage(m_Chosen[i].Update.Id);
        }
        installed->Outcomes = m_Outcomes;
        Post(m_hwnd, WM_APP_INSTALLED, m_Job, installed);
    }

private:
    HWND m_hwnd;
    std::vector<Choice> m_Chosen;
    size_t m_Offset;
    size_t m_Total;
    UINT m_Job;
    CancelFlag *m_Cancel;
    std::vector<Outcome> m_Outcomes;
    std::vector<bool> m_Skipped;
    std::vector<bool> m_Fetched;
    DWORD m_Offline;
    LONG m_Done;
};

class ActionJob : public Job
{
public:
    ActionJob(HWND hwnd, const HistoryEntry &entry, bool rollback, UINT job)
        : m_hwnd(hwnd), m_Entry(entry), m_Rollback(rollback), m_Job(job)
    {
    }

    void Run()
    {
        ActionMessage *action = new ActionMessage;
        HistoryEntry record = m_Entry;

        action->Reboot = FALSE;
        action->Error = m_Rollback ? RollBackDriver(m_hwnd, m_Entry, action->Reboot)
                                   : RemoveCatalogDriver(m_Entry, action->Reboot);
        record.Action = m_Rollback ? L"rollback" : L"remove";
        record.Result = action->Error;
        record.Reboot = action->Reboot;
        SaveHistory(record);
        Post(m_hwnd, WM_APP_ACTION, m_Job, action);
    }

private:
    HWND m_hwnd;
    HistoryEntry m_Entry;
    bool m_Rollback;
    UINT m_Job;
};

static LRESULT CALLBACK DarkListHeaderSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                               UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_NOTIFY)
    {
        NMHDR *hdr = (NMHDR *)lParam;
        if (hdr->code == NM_CUSTOMDRAW && hdr->hwndFrom == ListView_GetHeader(hwnd))
        {
            NMCUSTOMDRAW *nmcd = (NMCUSTOMDRAW *)lParam;
            if (nmcd->dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (nmcd->dwDrawStage == CDDS_ITEMPREPAINT)
            {
                SetTextColor(nmcd->hdc, RGB(240, 240, 240));
                return CDRF_DODEFAULT;
            }
        }
    }
    else if (msg == WM_NCDESTROY)
    {
        RemoveWindowSubclass(hwnd, DarkListHeaderSubclass, id);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static bool EnableUxThemeDarkMode(HWND hwnd)
{
    typedef int (WINAPI *SET_PREFERRED_APP_MODE)(int);
    typedef BOOLEAN (WINAPI *ALLOW_DARK_MODE_FOR_WINDOW)(HWND, BOOLEAN);
    typedef BOOLEAN (WINAPI *SHOULD_APPS_USE_DARK_MODE)(void);
    HMODULE uxtheme = LoadLibraryW(L"uxtheme.dll");
    bool dark = false;

    if (!uxtheme)
        return false;
    SET_PREFERRED_APP_MODE setMode = (SET_PREFERRED_APP_MODE)GetProcAddress(uxtheme, MAKEINTRESOURCEA(135));
    ALLOW_DARK_MODE_FOR_WINDOW allowWin = (ALLOW_DARK_MODE_FOR_WINDOW)GetProcAddress(uxtheme, MAKEINTRESOURCEA(133));
    SHOULD_APPS_USE_DARK_MODE shouldDark = (SHOULD_APPS_USE_DARK_MODE)GetProcAddress(uxtheme, MAKEINTRESOURCEA(132));
    if (setMode)
        setMode(1);
    if (shouldDark)
        dark = shouldDark() != FALSE;
    if (hwnd && allowWin)
    {
        allowWin(hwnd, TRUE);
        for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        {
            allowWin(child, TRUE);
            SendMessageW(child, WM_THEMECHANGED, 0, 0);
        }
    }
    return dark;
}

class DriversWizard
{
public:
    DriversWizard() = default;
    DriversWizard(const DriversWizard &) = delete;
    DriversWizard &operator=(const DriversWizard &) = delete;

    ~DriversWizard()
    {
        m_Cancel->Release();
        m_ScanCancel->Release();
    }

    INT_PTR Run(HINSTANCE instance)
    {
        INITCOMMONCONTROLSEX controls = { sizeof(controls),
                                          ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_LINK_CLASS };

        InitCommonControlsEx(&controls);
        m_Instance = instance;
        return DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_FRAME), NULL, FrameProc, (LPARAM)this);
    }

private:
    static INT_PTR CALLBACK FrameProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        DriversWizard *self;

        if (msg == WM_INITDIALOG)
        {
            self = (DriversWizard *)lParam;
            self->m_hwnd = hwnd;
            SetWindowLongPtrW(hwnd, DWLP_USER, (LONG_PTR)self);
        }
        else
        {
            self = (DriversWizard *)GetWindowLongPtrW(hwnd, DWLP_USER);
        }
        return self ? self->OnFrame(msg, wParam, lParam) : FALSE;
    }

    static INT_PTR CALLBACK PageProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        DriversWizard *self;

        if (msg == WM_INITDIALOG)
        {
            SetWindowLongPtrW(hwnd, DWLP_USER, lParam);
            return FALSE;
        }
        self = (DriversWizard *)GetWindowLongPtrW(hwnd, DWLP_USER);
        return self ? self->OnPage(hwnd, msg, wParam, lParam) : FALSE;
    }

    INT_PTR OnFrame(UINT msg, WPARAM wParam, LPARAM lParam)
    {
        switch (msg)
        {
            case WM_INITDIALOG:
                InitFrame();
                return FALSE;
            case WM_GETMINMAXINFO:
                if (m_MinSize.cx > 0 && m_MinSize.cy > 0)
                {
                    MINMAXINFO *info = (MINMAXINFO *)lParam;
                    info->ptMinTrackSize.x = m_MinSize.cx;
                    info->ptMinTrackSize.y = m_MinSize.cy;
                    return TRUE;
                }
                break;
            case WM_SIZE:
                if (wParam != SIZE_MINIMIZED)
                    LayoutFrame(LOWORD(lParam), HIWORD(lParam));
                return TRUE;
            case WM_ERASEBKGND:
                return TRUE;
            case WM_CTLCOLORDLG:
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN:
                if (m_Dark && m_DarkBrush)
                {
                    HDC hdc = (HDC)wParam;
                    SetTextColor(hdc, RGB(240, 240, 240));
                    SetBkColor(hdc, RGB(32, 32, 32));
                    return (INT_PTR)m_DarkBrush;
                }
                break;
            case WM_PAINT:
                PaintColumn();
                return TRUE;
            case WM_SYSCOMMAND:
                if ((wParam & 0xFFF0) == IDM_ABOUT)
                {
                    Message(MAKEINTRESOURCEW(IDI_LNTDRV), LoadText(IDS_ABOUT_TEXT));
                    return TRUE;
                }
                break;
            case WM_COMMAND:
                switch (LOWORD(wParam))
                {
                    case IDOK:
                    case IDC_FRAME_NEXT:
                        Next();
                        return TRUE;
                    case IDC_FRAME_BACK:
                        Back();
                        return TRUE;
                    case IDCANCEL:
                        Cancel();
                        return TRUE;
                }
                break;
            case WM_APP_PROGRESS:
            {
                ProgressMessage *progress = (ProgressMessage *)lParam;
                if ((UINT)wParam == m_Job && m_Current == PageInstall)
                {
                    SetProgress(m_Pages[m_Current], progress->Text,
                                IsCancelled(m_Cancel) ? LoadText(IDS_INSTALL_CANCELLING) : progress->Detail);
                    SetDlgItemTextW(m_Pages[m_Current], IDC_PROGRESS_SPEED,
                                    IsCancelled(m_Cancel) ? L"" : progress->Speed.c_str());
                    SetItemProgress(IsCancelled(m_Cancel) ? -1 : progress->Percent);
                    SetTotalProgress(progress->Finished, progress->Total);
                }
                delete progress;
                return TRUE;
            }
            case WM_APP_ITEMSTATE:
            {
                ItemStateMessage *item = (ItemStateMessage *)lParam;
                HWND table = GetDlgItem(m_Pages[PageInstall], IDC_INSTALL_TABLE);

                if ((UINT)wParam == m_Job && table)
                    PkgqViewSetState(table, (int)item->Index, item->State, item->Percent, NULL);
                delete item;
                return TRUE;
            }
            case WM_APP_FOUND:
            {
                FoundMessage *found = (FoundMessage *)lParam;
                if ((UINT)wParam == m_Scan)
                    OnFound(*found);
                delete found;
                return TRUE;
            }
            case WM_APP_INSTALLED:
            {
                InstalledMessage *installed = (InstalledMessage *)lParam;
                if ((UINT)wParam == m_Job)
                {
                    m_Outcomes.insert(m_Outcomes.end(), installed->Outcomes.begin(), installed->Outcomes.end());
                    m_Cancelled = m_Cancelled || installed->Cancelled;
                    ContinueInstall();
                }
                delete installed;
                return TRUE;
            }
            case WM_APP_ACTION:
            {
                ActionMessage *action = (ActionMessage *)lParam;
                if ((UINT)wParam == m_Job)
                {
                    m_Busy = false;
                    LoadDevices();
                    StartScan();
                    FillHistory();
                    UpdateButtons();
                    SetDlgItemTextW(m_Pages[PageHistory], IDC_HISTORY_NOTE, L"");
                    if (action->Error)
                        Message(TD_ERROR_ICON, FormatText(IDS_ACTION_FAILED, ErrorText(action->Error)));
                    else
                        Message(TD_INFORMATION_ICON,
                                LoadText(action->Reboot ? IDS_ACTION_DONE_REBOOT : IDS_ACTION_DONE));
                }
                delete action;
                return TRUE;
            }
            case WM_APP_NAME:
            {
                NameMessage *name = (NameMessage *)lParam;
                HWND list = GetDlgItem(m_Pages[PageDevices], IDC_DEVICES);

                for (size_t i = 0; i < m_Devices.size(); i++)
                {
                    if (m_Devices[i].InstanceId == name->InstanceId)
                    {
                        m_Devices[i].Name = name->Name;
                        m_Devices[i].NameResolved = true;
                        m_Names[name->InstanceId] = name->Name;
                        SetCell(list, (int)i, 0, name->Name);
                    }
                }
                delete name;
                return TRUE;
            }
            case WM_APP_SCAN_WAIT:
                if ((UINT)wParam == m_Scan && m_Scanning)
                {
                    m_ScanResume = lParam ? ClockText((DWORD)lParam) : std::wstring();
                    UpdateScanStatus();
                }
                return TRUE;
            case WM_APP_SCAN_DONE:
                if ((UINT)wParam == m_Scan)
                {
                    m_Scanning = false;
                    m_ScanResume.clear();
                    m_ScanError = (DWORD)lParam;
                    m_Resolving.clear();
                    KillTimer(m_hwnd, SpinnerTimer);
                    InvalidateRect(GetDlgItem(m_Pages[PageDevices], IDC_DEVICES), NULL, FALSE);
                    UpdateScanStatus();
                    UpdateButtons();
                    if (m_InstallIdle)
                        ContinueInstall();
                }
                return TRUE;
            case WM_NOTIFY:
            {
                NMHDR *header = (NMHDR *)lParam;

                if (header->idFrom == IDC_CATALOG_LINK && (header->code == NM_CLICK || header->code == NM_RETURN))
                    Message(NULL, LoadText(IDS_CATALOG_NOTICE));
                return TRUE;
            }
            case WM_TIMER:
                if (wParam == SpinnerTimer)
                {
                    HWND list = GetDlgItem(m_Pages[PageDevices], IDC_DEVICES);

                    m_Frame++;
                    for (size_t i = 0; i < m_Devices.size(); i++)
                    {
                        if (m_Resolving.count(m_Devices[i].InstanceId))
                            ListView_RedrawItems(list, (int)i, (int)i);
                    }
                    if (m_Resolving.empty())
                        KillTimer(m_hwnd, SpinnerTimer);
                    return TRUE;
                }
                break;
            case WM_DESTROY:
                KillTimer(m_hwnd, SpinnerTimer);
                InterlockedExchange(m_ScanCancel->Value(), 1);
                if (m_Cancel)
                    InterlockedExchange(m_Cancel->Value(), 1);
                if (m_TitleFont)
                    DeleteObject(m_TitleFont);
                if (m_Watermark)
                    DeleteObject(m_Watermark);
                if (m_DarkBrush)
                    DeleteObject(m_DarkBrush);
                m_TitleFont = NULL;
                m_Watermark = NULL;
                m_DarkBrush = NULL;
                break;
        }
        return FALSE;
    }

    INT_PTR OnPage(HWND page, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (m_Dark && m_DarkBrush &&
            (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN))
        {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(240, 240, 240));
            SetBkColor(hdc, RGB(32, 32, 32));
            return (INT_PTR)m_DarkBrush;
        }
        if (msg == WM_COMMAND && HIWORD(wParam) == BN_CLICKED)
        {
            switch (LOWORD(wParam))
            {
                case IDC_HISTORY:
                    FillHistory();
                    Show(PageHistory);
                    return TRUE;
                case IDC_DETAILS:
                    ShowDetails();
                    return TRUE;
                case IDC_SELECT_ALL:
                case IDC_SELECT_NONE:
                    SelectAll(page, LOWORD(wParam) == IDC_SELECT_ALL);
                    return TRUE;
                case IDC_ROLLBACK:
                    StartAction(true);
                    return TRUE;
                case IDC_REMOVE:
                    StartAction(false);
                    return TRUE;
            }
        }
        else if (msg == WM_NOTIFY)
        {
            NMHDR *header = (NMHDR *)lParam;

            if (header->idFrom == IDC_DEVICES)
                return OnDeviceNotify(page, header);
            else if (header->idFrom == IDC_HISTORY_LIST && header->code == LVN_ITEMCHANGED)
                UpdateButtons();
        }
        return FALSE;
    }

    INT_PTR OnDeviceNotify(HWND page, NMHDR *header)
    {
        NMLISTVIEW *change = (NMLISTVIEW *)header;
        bool image = (header->code == LVN_ITEMCHANGING || header->code == LVN_ITEMCHANGED) &&
                     change->iItem >= 0 && change->iItem < (int)m_Devices.size() && (change->uChanged & LVIF_STATE) &&
                     ((change->uNewState ^ change->uOldState) & LVIS_STATEIMAGEMASK);

        if (header->code == NM_CUSTOMDRAW)
        {
            NMLVCUSTOMDRAW *draw = (NMLVCUSTOMDRAW *)header;
            LRESULT result = CDRF_DODEFAULT;
            size_t row = (size_t)draw->nmcd.dwItemSpec;

            if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
                result = CDRF_NOTIFYITEMDRAW;
            else if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && row < m_Devices.size() &&
                     m_Resolving.count(m_Devices[row].InstanceId))
                result = CDRF_NOTIFYPOSTPAINT;
            else if (draw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT)
                PaintSpinner(header->hwndFrom, draw->nmcd.hdc, (int)row);
            SetWindowLongPtrW(page, DWLP_MSGRESULT, result);
            return TRUE;
        }
        if (header->code == NM_DBLCLK)
            ShowDetails();
        else if (header->code == LVN_ITEMCHANGING && image && !m_Filling &&
                 !m_Found.count(m_Devices[change->iItem].InstanceId))
        {
            SetWindowLongPtrW(page, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        else if (header->code == LVN_ITEMCHANGED)
        {
            if (image && !m_Filling)
            {
                m_Selected[m_Devices[change->iItem].InstanceId] =
                    ListView_GetCheckState(header->hwndFrom, change->iItem) == 1;
                UpdateDevicesNote();
            }
            UpdateButtons();
        }
        return FALSE;
    }

    void PaintSpinner(HWND list, HDC hdc, int row)
    {
        RECT cell;
        COLORREF fore = ListView_GetTextColor(list), back = ListView_GetTextBkColor(list);
        HGDIOBJ pen;
        int size, radius, dot, x, y;

        if (!ListView_GetItemRect(list, row, &cell, LVIR_LABEL))
            return;
        size = cell.bottom - cell.top - 4;
        if (size < 8)
            return;
        pen = SelectObject(hdc, GetStockObject(NULL_PEN));
        if (fore == CLR_DEFAULT)
            fore = GetSysColor(COLOR_WINDOWTEXT);
        if (back == CLR_DEFAULT || back == CLR_NONE)
            back = GetSysColor(COLOR_WINDOW);
        radius = size / 2 - 1;
        dot = std::max(1, size / 8);
        x = cell.right - size / 2 - 4;
        y = (cell.top + cell.bottom) / 2;
        for (int i = 0; i < 8; i++)
        {
            int age = (int)((m_Frame + 8 - i) % 8), weight = 255 - age * 28;
            COLORREF color = RGB((GetRValue(fore) * weight + GetRValue(back) * (255 - weight)) / 255,
                                 (GetGValue(fore) * weight + GetGValue(back) * (255 - weight)) / 255,
                                 (GetBValue(fore) * weight + GetBValue(back) * (255 - weight)) / 255);
            HBRUSH brush = CreateSolidBrush(color);
            HGDIOBJ old = SelectObject(hdc, brush);
            int cx = x + SpinnerDots[i][0] * radius / 1000, cy = y + SpinnerDots[i][1] * radius / 1000;

            Ellipse(hdc, cx - dot, cy - dot, cx + dot + 1, cy + dot + 1);
            SelectObject(hdc, old);
            DeleteObject(brush);
        }
        SelectObject(hdc, pen);
    }

    void Message(PCWSTR icon, const std::wstring &text)
    {
        TASKDIALOGCONFIG config = { sizeof(config) };

        config.hwndParent = m_hwnd;
        config.hInstance = m_Instance;
        config.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
        config.dwCommonButtons = TDCBF_OK_BUTTON;
        config.pszWindowTitle = MAKEINTRESOURCEW(IDS_CAPTION);
        config.pszMainIcon = icon;
        config.pszContent = text.c_str();
        TaskDialogIndirect(&config, NULL, NULL, NULL);
    }

    bool Ask(const std::wstring &instruction, const std::wstring &text)
    {
        TASKDIALOGCONFIG config = { sizeof(config) };
        int button = IDNO;

        config.hwndParent = m_hwnd;
        config.hInstance = m_Instance;
        config.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
        config.dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON;
        config.nDefaultButton = IDNO;
        config.pszWindowTitle = MAKEINTRESOURCEW(IDS_CAPTION);
        config.pszMainIcon = TD_WARNING_ICON;
        config.pszMainInstruction = instruction.c_str();
        config.pszContent = text.c_str();
        return SUCCEEDED(TaskDialogIndirect(&config, &button, NULL, NULL)) && button == IDYES;
    }

    bool EnsureAdministrator()
    {
        WCHAR path[MAX_PATH];
        SHELLEXECUTEINFOW execute = { sizeof(execute) };

        if (IsUserAnAdmin())
            return true;
        if (!Ask(LoadText(IDS_ADMIN_REQUIRED), LoadText(IDS_ADMIN_RESTART)) ||
            !GetModuleFileNameW(NULL, path, _countof(path)))
        {
            return false;
        }
        execute.hwnd = m_hwnd;
        execute.lpVerb = L"runas";
        execute.lpFile = path;
        execute.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&execute))
            EndDialog(m_hwnd, IDCANCEL);
        return false;
    }

    void InitFrame()
    {
        const std::pair<UINT, int> deviceColumns[] = { { IDS_COL_DEVICE, 46 }, { IDS_COL_DRIVER, 36 },
                                                       { IDS_COL_VERSION, 18 } };
        const std::pair<UINT, int> resultColumns[] = { { IDS_COL_DEVICE, 34 }, { IDS_COL_DRIVER, 34 },
                                                       { IDS_COL_RESULT, 32 } };
        const std::pair<UINT, int> historyColumns[] = { { IDS_COL_DATE, 22 }, { IDS_COL_ACTION, 14 },
                                                        { IDS_COL_DEVICE, 24 }, { IDS_COL_DRIVER, 24 },
                                                        { IDS_COL_RESULT, 16 } };
        NONCLIENTMETRICSW metrics = { sizeof(metrics) };
        MARGINS margins = { 0, 0, 0, 0 };
        HICON icon = LoadIconW(m_Instance, MAKEINTRESOURCEW(IDI_LNTDRV));
        HMENU systemMenu = GetSystemMenu(m_hwnd, FALSE);
        RECT rc, subtitle;
        HDC hdc;

        m_Dark = EnableUxThemeDarkMode(m_hwnd);
        if (m_Dark)
        {
            BOOL dark = TRUE;
            m_DarkBrush = CreateSolidBrush(RGB(32, 32, 32));
            DwmSetWindowAttribute(m_hwnd, 20, &dark, sizeof(dark));
        }

        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
        if (systemMenu)
        {
            AppendMenuW(systemMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuW(systemMenu, MF_STRING, IDM_ABOUT, LoadText(IDS_ABOUT_MENU).c_str());
        }
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        {
            LOGFONTW font = metrics.lfMessageFont;

            font.lfWeight = FW_BOLD;
            hdc = GetDC(NULL);
            font.lfHeight = -MulDiv(12, hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96, 72);
            if (hdc)
                ReleaseDC(NULL, hdc);
            m_TitleFont = CreateFontIndirectW(&font);
            SendDlgItemMessageW(m_hwnd, IDC_FRAME_TITLE, WM_SETFONT, (WPARAM)m_TitleFont, FALSE);
        }

        m_Watermark = LoadAlphaWatermark(m_Instance, IDB_WATERMARK, &m_WatermarkSize);
        hdc = GetDC(m_hwnd);
        m_Corner = MulDiv(8, hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96, 96);
        if (hdc)
            ReleaseDC(m_hwnd, hdc);
        margins.cxLeftWidth = m_WatermarkSize.cx + m_Corner;
        margins.cyTopHeight = m_Corner;
        DwmExtendFrameIntoClientArea(m_hwnd, &margins);

        GetWindowRect(GetDlgItem(m_hwnd, IDC_FRAME_PAGE), &rc);
        MapWindowPoints(HWND_DESKTOP, m_hwnd, (LPPOINT)&rc, 2);
        GetWindowRect(GetDlgItem(m_hwnd, IDC_FRAME_SUBTITLE), &subtitle);
        MapWindowPoints(HWND_DESKTOP, m_hwnd, (LPPOINT)&subtitle, 2);
        for (int page = 0; page < PageCount; page++)
        {
            LONG top = Pages[page].Subtitle ? rc.top : subtitle.top;

            m_Pages[page] = CreateDialogParamW(m_Instance, MAKEINTRESOURCEW(Pages[page].Template), m_hwnd, PageProc,
                                               (LPARAM)this);
            if (!m_Pages[page])
            {
                EndDialog(m_hwnd, IDABORT);
                return;
            }
            SetWindowPos(m_Pages[page], HWND_TOP, rc.left, top, rc.right - rc.left, rc.bottom - top,
                         SWP_NOACTIVATE);
        }
        InitList(GetDlgItem(m_Pages[PageDevices], IDC_DEVICES), LVS_EX_CHECKBOXES, deviceColumns);
        SetDlgItemTextW(m_hwnd, IDC_CATALOG_LINK, LoadText(IDS_CATALOG_LINK).c_str());
        InitList(GetDlgItem(m_Pages[PageDone], IDC_RESULTS), 0, resultColumns);
        InitList(GetDlgItem(m_Pages[PageHistory], IDC_HISTORY_LIST), 0, historyColumns);
        if (m_Dark)
        {
            HWND lists[3] = {
                GetDlgItem(m_Pages[PageDevices], IDC_DEVICES),
                GetDlgItem(m_Pages[PageDone], IDC_RESULTS),
                GetDlgItem(m_Pages[PageHistory], IDC_HISTORY_LIST)
            };
            for (HWND list : lists)
            {
                ListView_SetBkColor(list, RGB(25, 25, 25));
                ListView_SetTextBkColor(list, RGB(25, 25, 25));
                ListView_SetTextColor(list, RGB(240, 240, 240));
                SetWindowSubclass(list, DarkListHeaderSubclass, 1, 0);
            }
        }

        InitLayout();
        Center();
        if (IsUserAnAdmin())
        {
            CleanupDownloads(PKGQ_CACHE_KEEP_DAYS);
            PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
        }
        LoadDevices();
        Show(PageDevices);
        SetFocus(GetDlgItem(m_Pages[PageDevices], IDC_DEVICES));
        StartScan();
    }

    enum AnchorFlags
    {
        AnchorMoveX = 1,
        AnchorMoveY = 2,
        AnchorSizeX = 4,
        AnchorSizeY = 8,
    };

    struct AnchorItem
    {
        HWND Parent;
        HWND Control;
        RECT Base;
        unsigned Flags;
    };

    void TrackControl(HWND parent, HWND control, unsigned flags)
    {
        RECT rc;

        if (!control)
            return;
        GetWindowRect(control, &rc);
        MapWindowPoints(HWND_DESKTOP, parent, (LPPOINT)&rc, 2);
        m_Anchors.push_back({ parent, control, rc, flags });
    }

    void TrackId(HWND parent, int id, unsigned flags)
    {
        TrackControl(parent, GetDlgItem(parent, id), flags);
    }

    static void ResizeColumns(HWND list, const int *weights, int count)
    {
        RECT rc;
        int width, used = 0;

        if (!list)
            return;
        GetClientRect(list, &rc);
        width = (rc.right - rc.left) - GetSystemMetrics(SM_CXVSCROLL);
        if (width < 40)
            return;
        for (int i = 0; i < count; i++)
        {
            int cx = (i == count - 1) ? (width - used) : (width * weights[i] / 100);
            used += cx;
            ListView_SetColumnWidth(list, i, cx);
        }
    }

    void InitLayout()
    {
        RECT winRc, cliRc;

        GetWindowRect(m_hwnd, &winRc);
        m_MinSize.cx = winRc.right - winRc.left;
        m_MinSize.cy = winRc.bottom - winRc.top;
        GetClientRect(m_hwnd, &cliRc);
        m_BaseClient.cx = cliRc.right - cliRc.left;
        m_BaseClient.cy = cliRc.bottom - cliRc.top;

        TrackId(m_hwnd, IDC_FRAME_TITLE, AnchorSizeX);
        TrackId(m_hwnd, IDC_FRAME_SUBTITLE, AnchorSizeX);
        TrackId(m_hwnd, IDC_FRAME_PAGE, AnchorSizeX | AnchorSizeY);
        for (HWND child = GetWindow(m_hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        {
            if (GetDlgCtrlID(child) == -1 && (GetWindowLongPtrW(child, GWL_STYLE) & SS_ETCHEDHORZ) == SS_ETCHEDHORZ)
            {
                TrackControl(m_hwnd, child, AnchorMoveY | AnchorSizeX);
                break;
            }
        }
        TrackId(m_hwnd, IDC_CATALOG_LINK, AnchorMoveY);
        TrackId(m_hwnd, IDC_FRAME_BACK, AnchorMoveX | AnchorMoveY);
        TrackId(m_hwnd, IDC_FRAME_NEXT, AnchorMoveX | AnchorMoveY);
        TrackId(m_hwnd, IDCANCEL, AnchorMoveX | AnchorMoveY);
        for (int page = 0; page < PageCount; page++)
            TrackControl(m_hwnd, m_Pages[page], AnchorSizeX | AnchorSizeY);

        TrackId(m_Pages[PageDevices], IDC_DEVICES_STATUS, AnchorSizeX);
        TrackId(m_Pages[PageDevices], IDC_DEVICES, AnchorSizeX | AnchorSizeY);
        TrackId(m_Pages[PageDevices], IDC_DEVICES_NOTE, AnchorMoveY | AnchorSizeX);
        TrackId(m_Pages[PageDevices], IDC_DETAILS, AnchorMoveY);
        TrackId(m_Pages[PageDevices], IDC_SELECT_ALL, AnchorMoveY);
        TrackId(m_Pages[PageDevices], IDC_SELECT_NONE, AnchorMoveY);
        TrackId(m_Pages[PageDevices], IDC_HISTORY, AnchorMoveX | AnchorMoveY);

        TrackId(m_Pages[PageInstall], IDC_PROGRESS_TEXT, AnchorSizeX);
        TrackId(m_Pages[PageInstall], IDC_PROGRESS_DETAIL, AnchorSizeX);
        TrackId(m_Pages[PageInstall], IDC_PROGRESS_SPEED, AnchorMoveX);
        TrackId(m_Pages[PageInstall], IDC_PROGRESS_ITEM, AnchorSizeX);
        TrackId(m_Pages[PageInstall], IDC_PROGRESS_TOTAL, AnchorSizeX);
        TrackId(m_Pages[PageInstall], IDC_PROGRESS_COUNT, AnchorSizeX);

        TrackId(m_Pages[PageDone], IDC_RESULTS, AnchorSizeX | AnchorSizeY);
        TrackId(m_Pages[PageDone], IDC_DONE_NOTE, AnchorMoveY | AnchorSizeX);

        TrackId(m_Pages[PageHistory], IDC_HISTORY_LIST, AnchorSizeX | AnchorSizeY);
        TrackId(m_Pages[PageHistory], IDC_ROLLBACK, AnchorMoveY);
        TrackId(m_Pages[PageHistory], IDC_REMOVE, AnchorMoveY);
        TrackId(m_Pages[PageHistory], IDC_HISTORY_NOTE, AnchorMoveY | AnchorSizeX);
    }

    void ApplyAnchors(HWND parent, int dx, int dy)
    {
        int count = 0;

        for (const AnchorItem &item : m_Anchors)
            if (item.Parent == parent)
                count++;
        if (count == 0)
            return;
        HDWP hdwp = BeginDeferWindowPos(count);
        for (const AnchorItem &item : m_Anchors)
        {
            if (item.Parent != parent)
                continue;
            int x = item.Base.left + ((item.Flags & AnchorMoveX) ? dx : 0);
            int y = item.Base.top + ((item.Flags & AnchorMoveY) ? dy : 0);
            int cx = (item.Base.right - item.Base.left) + ((item.Flags & AnchorSizeX) ? dx : 0);
            int cy = (item.Base.bottom - item.Base.top) + ((item.Flags & AnchorSizeY) ? dy : 0);
            if (hdwp)
                hdwp = DeferWindowPos(hdwp, item.Control, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
            else
                SetWindowPos(item.Control, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (hdwp)
            EndDeferWindowPos(hdwp);
        for (const AnchorItem &item : m_Anchors)
        {
            if (item.Parent == parent && (item.Flags & AnchorSizeX) && !(item.Flags & AnchorSizeY))
                RedrawWindow(item.Control, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
        }
    }

    void LayoutFrame(int width, int height)
    {
        static const int deviceWeights[3] = { 46, 36, 18 };
        static const int resultWeights[3] = { 34, 34, 32 };
        static const int historyWeights[5] = { 22, 14, 24, 24, 16 };
        int dx, dy;

        if (m_BaseClient.cx <= 0 || m_BaseClient.cy <= 0)
            return;
        dx = width - m_BaseClient.cx;
        dy = height - m_BaseClient.cy;
        ApplyAnchors(m_hwnd, dx, dy);
        for (int page = 0; page < PageCount; page++)
            ApplyAnchors(m_Pages[page], dx, dy);
        ResizeColumns(GetDlgItem(m_Pages[PageDevices], IDC_DEVICES), deviceWeights, 3);
        ResizeColumns(GetDlgItem(m_Pages[PageDone], IDC_RESULTS), resultWeights, 3);
        ResizeColumns(GetDlgItem(m_Pages[PageHistory], IDC_HISTORY_LIST), historyWeights, 5);
        InvalidateRect(m_hwnd, NULL, FALSE);
    }

    void Center()
    {
        RECT work, window;

        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        GetWindowRect(m_hwnd, &window);
        SetWindowPos(m_hwnd, HWND_TOP, work.left + ((work.right - work.left) - (window.right - window.left)) / 2,
                     work.top + ((work.bottom - work.top) - (window.bottom - window.top)) / 2, 0, 0, SWP_NOSIZE);
    }

    static HBITMAP LoadAlphaWatermark(HINSTANCE instance, UINT resourceId, SIZE *outSize)
    {
        HBITMAP src = (HBITMAP)LoadImageW(instance, MAKEINTRESOURCEW(resourceId), IMAGE_BITMAP, 0, 0,
                                          LR_CREATEDIBSECTION);
        HBITMAP dst = NULL;
        BITMAP bm = {};
        BITMAPINFO bmi = {};
        PULONG bits = NULL;
        HDC hdc = NULL;

        outSize->cx = 0;
        outSize->cy = 0;
        if (!src)
            return NULL;
        if (!GetObjectW(src, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0 ||
            bm.bmWidth > 8192 || bm.bmHeight > 8192)
        {
            DeleteObject(src);
            return NULL;
        }

        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = bm.bmWidth;
        bmi.bmiHeader.biHeight = -bm.bmHeight;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        dst = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (PVOID *)&bits, NULL, 0);
        hdc = CreateCompatibleDC(NULL);
        if (dst && bits && hdc &&
            GetDIBits(hdc, src, 0, (UINT)bm.bmHeight, bits, &bmi, DIB_RGB_COLORS) == bm.bmHeight)
        {
            SIZE_T count = (SIZE_T)bm.bmWidth * (SIZE_T)bm.bmHeight;
            for (SIZE_T i = 0; i < count; ++i)
            {
                ULONG px = bits[i] & 0x00FFFFFFu;
                bits[i] = (px != 0) ? (0xFF000000u | px) : 0u;
            }
            outSize->cx = bm.bmWidth;
            outSize->cy = bm.bmHeight;
        }
        else if (dst)
        {
            DeleteObject(dst);
            dst = NULL;
        }
        if (hdc)
            DeleteDC(hdc);
        DeleteObject(src);
        return dst;
    }

    void PaintColumn()
    {
        PAINTSTRUCT ps;
        RECT rc;
        HDC hdc = BeginPaint(m_hwnd, &ps);

        GetClientRect(m_hwnd, &rc);
        rc.right = m_WatermarkSize.cx;
        FillRect(hdc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (m_Watermark)
        {
            HDC memory = CreateCompatibleDC(hdc);

            if (memory)
            {
                HGDIOBJ old = SelectObject(memory, m_Watermark);

                BitBlt(hdc, 0, 0, m_WatermarkSize.cx, std::min<LONG>(m_WatermarkSize.cy, rc.bottom), memory, 0, 0,
                       SRCCOPY);
                SelectObject(memory, old);
                DeleteDC(memory);
            }
        }
        GetClientRect(m_hwnd, &rc);
        COLORREF bg = m_Dark ? RGB(32, 32, 32) : GetSysColor(COLOR_3DFACE);
        PaintPanelEdge(hdc, m_WatermarkSize.cx, 0, rc.right - m_WatermarkSize.cx, m_Corner, m_Corner, bg);
        PaintPanelEdge(hdc, m_WatermarkSize.cx, m_Corner, m_Corner, rc.bottom - m_Corner, 0, bg);
        RECT body = { m_WatermarkSize.cx + m_Corner, m_Corner, rc.right, rc.bottom };
        FillRect(hdc, &body, m_Dark && m_DarkBrush ? m_DarkBrush : GetSysColorBrush(COLOR_3DFACE));
        EndPaint(m_hwnd, &ps);
    }

    void Show(int page)
    {
        if (page != PageInstall)
            HideInstallTable();
        if (m_Current >= 0 && m_Current != page)
            ShowWindow(m_Pages[m_Current], SW_HIDE);
        m_Current = page;
        SetDlgItemTextW(m_hwnd, IDC_FRAME_TITLE, LoadText(Pages[page].Title).c_str());
        SetDlgItemTextW(m_hwnd, IDC_FRAME_SUBTITLE, LoadText(Pages[page].Subtitle).c_str());
        ShowWindow(GetDlgItem(m_hwnd, IDC_FRAME_SUBTITLE), Pages[page].Subtitle ? SW_SHOW : SW_HIDE);
        SetDlgItemTextW(m_hwnd, IDC_FRAME_BACK, LoadText(IDS_BACK).c_str());
        SetDlgItemTextW(m_hwnd, IDC_FRAME_NEXT,
                        LoadText(page == PageDevices ? IDS_INSTALL : page == PageDone ? IDS_FINISH : IDS_NEXT).c_str());
        SetDlgItemTextW(m_hwnd, IDCANCEL, LoadText(IDS_CANCEL).c_str());
        ShowWindow(m_Pages[page], SW_SHOW);
        UpdateButtons();
    }

    const DeviceInfo *SelectedDevice() const
    {
        int row = SelectedRow(GetDlgItem(m_Pages[PageDevices], IDC_DEVICES));
        return row >= 0 && row < (int)m_Devices.size() ? &m_Devices[row] : NULL;
    }

    const HistoryEntry *SelectedEntry() const
    {
        int row = SelectedRow(GetDlgItem(m_Pages[PageHistory], IDC_HISTORY_LIST));
        return row >= 0 && row < (int)m_History.size() ? &m_History[row] : NULL;
    }

    bool EntryInUse(const HistoryEntry &entry) const
    {
        for (const DeviceInfo &device : m_Present)
        {
            if (_wcsicmp(device.InstanceId.c_str(), entry.InstanceId.c_str()) == 0)
                return !entry.Inf.empty() && _wcsicmp(device.Inf.c_str(), entry.Inf.c_str()) == 0;
        }
        return false;
    }

    void UpdateButtons()
    {
        const DeviceInfo *device = SelectedDevice();
        const HistoryEntry *entry = SelectedEntry();
        bool back = m_Current == PageHistory;
        bool next = m_Current != PageHistory && m_Current != PageInstall;
        bool cancel = m_Current != PageDone;
        bool cancelEnabled = m_Current != PageInstall || !IsCancelled(m_Cancel);
        bool nextEnabled = m_Current == PageDone;
        bool usable = entry && !m_Busy && entry->Action == L"install" && !entry->Result && EntryInUse(*entry);
        bool anyTicked = false, anyUnticked = false;

        for (const DeviceInfo &item : m_Devices)
        {
            if (!m_Found.count(item.InstanceId))
                continue;
            if (Ticked(item))
                anyTicked = true;
            else
                anyUnticked = true;
        }
        if (m_Current == PageDevices)
            nextEnabled = !InstallList().empty();
        ShowWindow(GetDlgItem(m_hwnd, IDC_FRAME_BACK), back ? SW_SHOW : SW_HIDE);
        ShowWindow(GetDlgItem(m_hwnd, IDC_FRAME_NEXT), next ? SW_SHOW : SW_HIDE);
        ShowWindow(GetDlgItem(m_hwnd, IDCANCEL), cancel ? SW_SHOW : SW_HIDE);
        EnableWindow(GetDlgItem(m_hwnd, IDC_FRAME_BACK), back && !m_Busy);
        EnableWindow(GetDlgItem(m_hwnd, IDC_FRAME_NEXT), nextEnabled);
        EnableWindow(GetDlgItem(m_hwnd, IDCANCEL), cancelEnabled && !m_Busy);
        EnableMenuItem(GetSystemMenu(m_hwnd, FALSE), SC_CLOSE,
                       MF_BYCOMMAND | (m_Current != PageInstall && !m_Busy ? MF_ENABLED : MF_GRAYED));
        EnableWindow(GetDlgItem(m_Pages[PageDevices], IDC_DETAILS), device != NULL);
        EnableWindow(GetDlgItem(m_Pages[PageDevices], IDC_SELECT_ALL), anyUnticked && !m_Busy);
        EnableWindow(GetDlgItem(m_Pages[PageDevices], IDC_SELECT_NONE), anyTicked && !m_Busy);
        EnableWindow(GetDlgItem(m_Pages[PageHistory], IDC_ROLLBACK), usable);
        EnableWindow(GetDlgItem(m_Pages[PageHistory], IDC_REMOVE), usable);
    }

    void Next()
    {
        HWND next = GetDlgItem(m_hwnd, IDC_FRAME_NEXT);

        if (!IsWindowVisible(next) || !IsWindowEnabled(next))
            return;
        if (m_Current == PageDevices)
        {
            if (EnsureAdministrator())
                PrepareInstall();
        }
        else if (m_Current == PageDone)
            EndDialog(m_hwnd, IDOK);
    }

    void Back()
    {
        HWND back = GetDlgItem(m_hwnd, IDC_FRAME_BACK);

        if (IsWindowVisible(back) && IsWindowEnabled(back))
            Show(PageDevices);
    }

    void Cancel()
    {
        if (m_Current == PageDone)
        {
            EndDialog(m_hwnd, IDOK);
            return;
        }
        if (!IsWindowEnabled(GetDlgItem(m_hwnd, IDCANCEL)))
            return;
        if (m_Current == PageInstall)
        {
            InterlockedExchange(m_Cancel->Value(), 1);
            InterlockedExchange(m_ScanCancel->Value(), 1);
            m_Cancelled = true;
            SetDlgItemTextW(m_Pages[PageInstall], IDC_PROGRESS_DETAIL, LoadText(IDS_INSTALL_CANCELLING).c_str());
            SetItemProgress(-1);
            UpdateButtons();
            if (m_InstallIdle)
                ContinueInstall();
        }
        else
        {
            EndDialog(m_hwnd, IDCANCEL);
        }
    }

    bool Ticked(const DeviceInfo &device) const
    {
        auto selected = m_Selected.find(device.InstanceId);

        if (!m_Found.count(device.InstanceId))
            return false;
        return selected == m_Selected.end() || selected->second;
    }

    std::vector<Choice> InstallList() const
    {
        std::vector<Choice> choices;

        for (const DeviceInfo &device : m_Devices)
        {
            auto found = m_Found.find(device.InstanceId);

            if (found != m_Found.end() && Ticked(device))
            {
                Choice choice = found->second;

                choice.Device = device;
                choices.push_back(choice);
            }
        }
        return choices;
    }

    void LoadDevices()
    {
        HWND list = GetDlgItem(m_Pages[PageDevices], IDC_DEVICES);

        m_History = LoadHistory();
        m_Found.clear();
        EnumerateDevices(m_Devices);
        m_Devices.erase(std::remove_if(m_Devices.begin(), m_Devices.end(),
                                       [](const DeviceInfo &device) { return !Updatable(device); }),
                        m_Devices.end());
        for (DeviceInfo &device : m_Devices)
        {
            auto name = m_Names.find(device.InstanceId);
            if (name != m_Names.end() && NeedsDriver(device))
            {
                device.Name = name->second;
                device.NameResolved = true;
            }
        }
        m_Filling = true;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        for (const DeviceInfo &device : m_Devices)
        {
            int row = AddRow(list, device.Name);

            ListView_SetItemState(list, row, INDEXTOSTATEIMAGEMASK(0), LVIS_STATEIMAGEMASK);
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        m_Filling = false;
        UpdateDevicesNote();
    }

    void UpdateDevicesNote()
    {
        size_t missing = 0;

        for (const DeviceInfo &device : m_Devices)
        {
            if (NeedsDriver(device))
                missing++;
        }
        SetDlgItemTextW(m_Pages[PageDevices], IDC_DEVICES_NOTE,
                        FormatText(IDS_DEVICES_NOTE, NumberText(m_Devices.size()), NumberText(missing),
                                   NumberText(InstallList().size()), NativeArchitecture()).c_str());
    }

    std::wstring ScanStatusText() const
    {
        if (m_Scanning && !m_ScanResume.empty())
            return FormatText(IDS_SCAN_THROTTLED, m_ScanResume);
        if (m_Scanning)
            return FormatText(IDS_SCAN_PROGRESS, NumberText(std::min(m_Scanned + 1, m_ScanTotal)),
                              NumberText(m_ScanTotal));
        if (m_ScanError)
            return ErrorText(m_ScanError);
        if (!m_Found.empty())
            return FormatText(IDS_SCAN_FOUND, NumberText(m_Found.size()));
        return LoadText(IDS_SCAN_NONE);
    }

    void UpdateScanStatus()
    {
        SetDlgItemTextW(m_Pages[PageDevices], IDC_DEVICES_STATUS, ScanStatusText().c_str());
        if (m_InstallIdle)
            SetProgress(m_Pages[PageInstall], ScanStatusText(), std::wstring());
    }

    void StartScan()
    {
        std::vector<DeviceInfo> devices = m_Devices;
        HWND hwnd = m_hwnd;
        UINT scan = ++m_Scan;
        CancelFlag *cancel;

        InterlockedExchange(m_ScanCancel->Value(), 1);
        m_ScanCancel->Release();
        m_ScanCancel = new CancelFlag;
        cancel = m_ScanCancel;
        m_Found.clear();
        m_Resolving.clear();
        m_Scanned = 0;
        m_ScanTotal = devices.size();
        m_ScanError = ERROR_SUCCESS;
        m_ScanResume.clear();
        m_Scanning = !devices.empty();
        for (const DeviceInfo &device : devices)
            m_Resolving.insert(device.InstanceId);
        UpdateScanStatus();
        UpdateButtons();
        if (devices.empty())
            return;
        SetTimer(m_hwnd, SpinnerTimer, SpinnerInterval, NULL);
        if (!StartJob(new ScanJob(hwnd, devices, scan, cancel)))
        {
            m_Scanning = false;
            m_Resolving.clear();
            KillTimer(m_hwnd, SpinnerTimer);
            UpdateScanStatus();
        }
    }

    void OnFound(const FoundMessage &found)
    {
        HWND list = GetDlgItem(m_Pages[PageDevices], IDC_DEVICES);

        m_Resolving.erase(found.InstanceId);
        m_Scanned++;
        for (size_t i = 0; i < m_Devices.size(); i++)
        {
            const DeviceInfo &device = m_Devices[i];

            if (device.InstanceId != found.InstanceId)
                continue;
            for (const CatalogUpdate &update : found.Updates)
            {
                ChoiceState state = StateOf(device, update, m_History);

                if (Selectable(state))
                {
                    m_Found[device.InstanceId] = Choice{ device, update, state };
                    break;
                }
            }
            if (m_Found.count(device.InstanceId))
            {
                size_t top = 0;

                m_Filling = true;
                SetCell(list, (int)i, 1, m_Found[device.InstanceId].Update.Title);
                SetCell(list, (int)i, 2, OfferedVersion(m_Found[device.InstanceId].Update));
                ListView_SetCheckState(list, (int)i, Ticked(device));
                m_Filling = false;
                ListView_RedrawItems(list, (int)i, (int)i);
                while (top < i && m_Found.count(m_Devices[top].InstanceId))
                    top++;
                if (top < i)
                    MoveDeviceRow(list, i, top);
            }
            else if (SearchFailed(found.Error))
            {
                SetCell(list, (int)i, 1, found.Note);
                ListView_RedrawItems(list, (int)i, (int)i);
            }
            else
            {
                ListView_DeleteItem(list, (int)i);
                m_Devices.erase(m_Devices.begin() + i);
            }
            break;
        }
        UpdateScanStatus();
        UpdateDevicesNote();
        UpdateButtons();
        if (m_InstallIdle)
            ContinueInstall();
    }

    void MoveDeviceRow(HWND list, size_t from, size_t to)
    {
        const UINT States = LVIS_STATEIMAGEMASK | LVIS_SELECTED | LVIS_FOCUSED;
        std::vector<WCHAR> text[3];
        UINT state = ListView_GetItemState(list, (int)from, States);
        DeviceInfo device = m_Devices[from];
        bool filling = m_Filling;
        int row;

        for (int column = 0; column < 3; column++)
        {
            text[column].assign(512, L'\0');
            ListView_GetItemText(list, (int)from, column, text[column].data(), (int)text[column].size());
        }
        m_Filling = true;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        m_Devices.erase(m_Devices.begin() + from);
        ListView_DeleteItem(list, (int)from);
        m_Devices.insert(m_Devices.begin() + to, device);
        {
            LVITEMW item = { 0 };

            item.mask = LVIF_TEXT;
            item.iItem = (int)to;
            item.pszText = text[0].data();
            row = (int)SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item);
        }
        SetCell(list, row, 1, text[1].data());
        SetCell(list, row, 2, text[2].data());
        ListView_SetItemState(list, row, state, States);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, NULL, FALSE);
        m_Filling = filling;
    }

    void SelectAll(HWND page, bool check)
    {
        HWND list = GetDlgItem(page, IDC_DEVICES);

        m_Filling = true;
        for (size_t i = 0; i < m_Devices.size(); i++)
        {
            if (!m_Found.count(m_Devices[i].InstanceId))
                continue;
            m_Selected[m_Devices[i].InstanceId] = check;
            ListView_SetCheckState(list, (int)i, check);
        }
        m_Filling = false;
        UpdateDevicesNote();
        UpdateButtons();
    }

    void ShowDetails()
    {
        const DeviceInfo *device = SelectedDevice();
        std::wstring text;

        if (!device)
            return;
        text = DeviceDetails(*device, m_History);
        DialogBoxParamW(m_Instance, MAKEINTRESOURCEW(IDD_DETAILS), m_hwnd, DetailsProc, (LPARAM)text.c_str());
    }

    void SetProgress(HWND page, const std::wstring &text, const std::wstring &detail)
    {
        SetDlgItemTextW(page, IDC_PROGRESS_TEXT, text.c_str());
        SetDlgItemTextW(page, IDC_PROGRESS_DETAIL, detail.c_str());
        if (detail.empty())
            SetDlgItemTextW(page, IDC_PROGRESS_SPEED, L"");
    }

    void SetItemProgress(int percent)
    {
        HWND bar = GetDlgItem(m_Pages[PageInstall], IDC_PROGRESS_ITEM);
        LONG_PTR style = GetWindowLongPtrW(bar, GWL_STYLE);
        bool busy = percent < 0;

        if (busy != ((style & PBS_MARQUEE) != 0))
        {
            if (!busy)
                SendMessageW(bar, PBM_SETMARQUEE, FALSE, 0);
            SetWindowLongPtrW(bar, GWL_STYLE, busy ? style | PBS_MARQUEE : style & ~(LONG_PTR)PBS_MARQUEE);
            if (busy)
                SendMessageW(bar, PBM_SETMARQUEE, TRUE, 30);
        }
        if (!busy)
        {
            SendMessageW(bar, PBM_SETRANGE32, 0, 100);
            SendMessageW(bar, PBM_SETPOS, std::min(percent, 100), 0);
        }
    }

    void SetTotalProgress(size_t finished, size_t total)
    {
        HWND bar = GetDlgItem(m_Pages[PageInstall], IDC_PROGRESS_TOTAL);

        SendMessageW(bar, PBM_SETRANGE32, 0, (LPARAM)std::max<size_t>(total, 1));
        SendMessageW(bar, PBM_SETPOS, (WPARAM)std::min(finished, total), 0);
        SetDlgItemTextW(m_Pages[PageInstall], IDC_PROGRESS_COUNT,
                        (NumberText(std::min(finished, total)) + L" / " + NumberText(total)).c_str());
    }

    bool StartJob(Job *job)
    {
        HANDLE thread = CreateThread(NULL, 0, JobMain, job, 0, NULL);

        if (!thread)
        {
            delete job;
            Message(TD_ERROR_ICON, FormatText(IDS_WORKER_FAILED, ErrorText(GetLastError())));
            return false;
        }
        CloseHandle(thread);
        return true;
    }

    static DWORD WINAPI JobMain(LPVOID parameter)
    {
        Job *job = (Job *)parameter;

        job->Run();
        delete job;
        return 0;
    }

    UINT NewJob()
    {
        m_Cancel->Release();
        m_Cancel = new CancelFlag;
        return ++m_Job;
    }

    void PrepareInstall()
    {
        std::vector<Choice> chosen = InstallList();

        if (chosen.empty())
            return;
        m_Outcomes.clear();
        m_Installed.clear();
        m_Cancelled = false;
        StartInstall(chosen);
    }

    std::vector<Choice> PendingInstalls() const
    {
        std::vector<Choice> pending;

        for (const Choice &choice : InstallList())
        {
            if (!m_Installed.count(choice.Device.InstanceId))
                pending.push_back(choice);
        }
        return pending;
    }

    void ContinueInstall()
    {
        std::vector<Choice> pending = m_Cancelled ? std::vector<Choice>() : PendingInstalls();

        if (!pending.empty())
        {
            StartInstall(pending);
            return;
        }
        if (m_Scanning && !m_Cancelled)
        {
            m_InstallIdle = true;
            SetProgress(m_Pages[PageInstall], ScanStatusText(), std::wstring());
            SetItemProgress(-1);
            SetTotalProgress(m_Outcomes.size(), m_Installed.size());
            return;
        }
        m_InstallIdle = false;
        FillDone(m_Cancelled);
        m_Selected.clear();
        LoadDevices();
        Show(PageDone);
    }

    /* The package list: one row per update of the batch, in queue order, where the single item bar was. */
    void ShowInstallTable(const std::vector<Choice> &chosen)
    {
        static const UINT StateText[PkgqStateCount] = {
            IDS_QUEUE_QUEUED, IDS_QUEUE_DOWNLOADING, IDS_QUEUE_DOWNLOADED, IDS_QUEUE_INSTALLING,
            IDS_QUEUE_INSTALLED, IDS_QUEUE_FAILED, IDS_QUEUE_CANCELLED };
        static const UINT StateIcon[PkgqStateCount] = {
            IDI_PKGQ_WAITING, IDI_PKGQ_DOWNLOAD, IDI_PKGQ_WAITING, IDI_PKGQ_INSTALLING, IDI_PKGQ_DONE,
            IDI_PKGQ_FAILED, IDI_PKGQ_WAITING };
        HWND page = m_Pages[PageInstall];
        HWND item = GetDlgItem(page, IDC_PROGRESS_ITEM), total = GetDlgItem(page, IDC_PROGRESS_TOTAL);
        HWND count = GetDlgItem(page, IDC_PROGRESS_COUNT), table;
        RECT bar, client, area;
        int iconSize = GetSystemMetrics(SM_CXSMICON);

        HideInstallTable();
        for (int i = 0; i < PkgqStateCount; i++)
        {
            m_TableText[i] = LoadText(StateText[i]);
            m_ViewText.State[i] = m_TableText[i].c_str();
            if (StateIcon[i] && !m_ViewText.Icons[i])
                m_ViewText.Icons[i] = (HICON)LoadImageW(m_Instance, MAKEINTRESOURCEW(StateIcon[i]), IMAGE_ICON,
                                                        iconSize, iconSize, LR_DEFAULTCOLOR);
        }
        m_TableText[PkgqStateCount] = LoadText(IDS_QUEUE_PERCENT);
        m_TableText[PkgqStateCount + 1] = LoadText(IDS_QUEUE_SUMMARY);
        m_TableText[PkgqStateCount + 2] = LoadText(IDS_QUEUE_ACTIVE);
        m_ViewText.PercentFormat = m_TableText[PkgqStateCount].c_str();
        m_ViewText.SummaryFormat = m_TableText[PkgqStateCount + 1].c_str();
        m_ViewText.ActiveFormat = m_TableText[PkgqStateCount + 2].c_str();

        /* The list has its own summary and overall bar; the page's step lines stay above it */
        GetWindowRect(item, &bar);
        MapWindowPoints(HWND_DESKTOP, page, (LPPOINT)&bar, 2);
        GetClientRect(page, &client);
        ShowWindow(item, SW_HIDE);
        ShowWindow(total, SW_HIDE);
        ShowWindow(count, SW_HIDE);
        SetRect(&area, bar.left, bar.top, bar.right, client.bottom);
        table = PkgqViewCreate(page, IDC_INSTALL_TABLE, &area, &m_ViewText,
                               (HFONT)SendMessageW(page, WM_GETFONT, 0, 0));
        if (!table)
            return;
        for (const Choice &choice : chosen)
        {
            std::wstring name = choice.Device.Name + L" \x00B7 " + OfferedName(choice.Update);

            PkgqViewAddItem(table, name.c_str());
        }
    }

    void HideInstallTable()
    {
        HWND page = m_Pages[PageInstall];
        HWND table = page ? GetDlgItem(page, IDC_INSTALL_TABLE) : NULL;

        if (!table)
            return;
        DestroyWindow(table);
        ShowWindow(GetDlgItem(page, IDC_PROGRESS_ITEM), SW_SHOW);
        ShowWindow(GetDlgItem(page, IDC_PROGRESS_TOTAL), SW_SHOW);
        ShowWindow(GetDlgItem(page, IDC_PROGRESS_COUNT), SW_SHOW);
    }

    void StartInstall(const std::vector<Choice> &chosen)
    {
        HWND hwnd = m_hwnd;
        CancelFlag *cancel;
        UINT job;

        job = NewJob();
        cancel = m_Cancel;
        m_InstallIdle = false;
        for (const Choice &choice : chosen)
            m_Installed.insert(choice.Device.InstanceId);
        SetProgress(m_Pages[PageInstall], FormatText(IDS_INSTALL_START, NumberText(chosen.size())), std::wstring());
        SetItemProgress(-1);
        SetTotalProgress(m_Outcomes.size(), m_Installed.size());
        Show(PageInstall);
        ShowInstallTable(chosen);
        if (!StartJob(new InstallJob(hwnd, chosen, m_Outcomes.size(), m_Installed.size(), job, cancel)))
        {
            Show(PageDevices);
        }
    }

    void FillDone(bool cancelled)
    {
        HWND list = GetDlgItem(m_Pages[PageDone], IDC_RESULTS);
        size_t failed = 0, installed = 0;
        bool reboot = false;
        std::wstring note;

        ListView_DeleteAllItems(list);
        for (const Outcome &outcome : m_Outcomes)
        {
            int row = AddRow(list, outcome.Device);

            SetCell(list, row, 1, outcome.Driver);
            SetCell(list, row, 2, OutcomeText(outcome));
            if (outcome.Error && outcome.Error != ERROR_CANCELLED)
                failed++;
            else if (!outcome.Error && !outcome.Skipped && outcome.Note.empty())
                installed++;
            if (outcome.Reboot)
                reboot = true;
        }
        if (cancelled)
            note = LoadText(IDS_DONE_CANCELLED);
        else if (failed)
            note = FormatText(IDS_DONE_FAILED, NumberText(failed));
        else if (!installed)
            note = LoadText(IDS_DONE_NOTHING);
        else
            note = LoadText(IDS_DONE_OK);
        if (reboot)
            note += L" " + LoadText(IDS_DONE_REBOOT);
        SetDlgItemTextW(m_Pages[PageDone], IDC_DONE_NOTE, note.c_str());
    }

    void FillHistory()
    {
        HWND list = GetDlgItem(m_Pages[PageHistory], IDC_HISTORY_LIST);

        m_History = LoadHistory();
        EnumerateDevices(m_Present);
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        for (const HistoryEntry &entry : m_History)
        {
            int row = AddRow(list, entry.Installed);

            SetCell(list, row, 1, LoadText(ActionText(entry.Action)));
            SetCell(list, row, 2, entry.Device);
            SetCell(list, row, 3, entry.Title.empty() ? entry.Inf : entry.Title + L" " + entry.Version);
            SetCell(list, row, 4, HistoryResult(entry));
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        UpdateButtons();
    }

    void StartAction(bool rollback)
    {
        const HistoryEntry *selected = SelectedEntry();
        HistoryEntry entry;
        HWND hwnd = m_hwnd;
        UINT job;

        if (!selected || m_Busy)
            return;
        entry = *selected;
        if (!Ask(LoadText(rollback ? IDS_ACTION_ROLLBACK : IDS_ACTION_REMOVE),
                 rollback ? FormatText(IDS_ROLLBACK_CONFIRM, entry.Device,
                                       entry.PreviousVersion.empty() ? LoadText(IDS_DETAIL_NONE) : entry.PreviousVersion)
                          : FormatText(IDS_REMOVE_CONFIRM, entry.Device)) ||
            !EnsureAdministrator())
        {
            return;
        }
        job = NewJob();
        m_Busy = true;
        UpdateButtons();
        SetDlgItemTextW(m_Pages[PageHistory], IDC_HISTORY_NOTE, LoadText(IDS_HISTORY_WORKING).c_str());
        if (!StartJob(new ActionJob(hwnd, entry, rollback, job)))
        {
            m_Busy = false;
            UpdateButtons();
        }
    }

    HINSTANCE m_Instance = NULL;
    HWND m_hwnd = NULL;
    HWND m_Pages[PageCount] = { 0 };
    int m_Current = -1;
    HFONT m_TitleFont = NULL;
    HBITMAP m_Watermark = NULL;
    bool m_Dark = false;
    HBRUSH m_DarkBrush = NULL;
    SIZE m_WatermarkSize = { 0, 0 };
    SIZE m_MinSize = { 0, 0 };
    SIZE m_BaseClient = { 0, 0 };
    std::vector<AnchorItem> m_Anchors;
    int m_Corner = 8;
    UINT m_Job = 0;
    CancelFlag *m_Cancel = new CancelFlag;
    CancelFlag *m_ScanCancel = new CancelFlag;
    UINT m_Scan = 0;
    bool m_Scanning = false;
    size_t m_Scanned = 0;
    size_t m_ScanTotal = 0;
    DWORD m_ScanError = ERROR_SUCCESS;
    std::wstring m_ScanResume;
    std::set<std::wstring> m_Installed;
    bool m_InstallIdle = false;
    std::wstring m_TableText[PkgqStateCount + 4];
    PKGQ_VIEW_TEXT m_ViewText = {};
    bool m_Cancelled = false;
    bool m_Busy = false;
    UINT m_Frame = 0;
    bool m_Filling = false;
    std::vector<DeviceInfo> m_Devices;
    std::vector<DeviceInfo> m_Present;
    std::vector<HistoryEntry> m_History;
    std::map<std::wstring, Choice> m_Found;
    std::map<std::wstring, bool> m_Selected;
    std::map<std::wstring, std::wstring> m_Names;
    std::set<std::wstring> m_Resolving;
    std::vector<Outcome> m_Outcomes;
};

HANDLE g_Output = NULL;

void Print(const std::wstring &line)
{
    std::wstring text = line + L"\r\n";
    DWORD written;

    Trace(line);
    if (!g_Output || g_Output == INVALID_HANDLE_VALUE)
        return;
    if (!WriteConsoleW(g_Output, text.c_str(), (DWORD)text.size(), &written, NULL))
    {
        int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), NULL, 0, NULL, NULL);
        std::string bytes(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &bytes[0], size, NULL, NULL);
        WriteFile(g_Output, bytes.data(), (DWORD)bytes.size(), &written, NULL);
    }
}

void PrintUpdate(const CatalogUpdate &update)
{
    Print(L"  " + update.Title + L" | " + update.Version + L" | " + update.LastUpdated + L" | " + update.Architecture +
          L" | " + update.Size + L" | " + update.Id + L" | " + update.Query);
}

class PrintProgress : public Reporter
{
public:
    void operator()(const std::wstring &text, int percent) const
    {
        if (percent < 0 || percent % 25 == 0)
            Print(L"  " + text + (percent >= 0 ? L" " + NumberText(percent) + L"%" : std::wstring()));
    }
};

class PrintThrottle : public ThrottleCallback
{
public:
    void operator()(DWORD seconds)
    {
        if (seconds)
            Print(L"  " + FormatText(IDS_SCAN_THROTTLED, ClockText(seconds)));
    }
};

std::wstring GroupName(const std::vector<DeviceInfo> &group)
{
    const DeviceInfo &first = group.front();

    if (group.size() == 1)
        return first.Name + L" (" + first.InstanceId + L")";
    return FormatText(IDS_CLI_GROUP, first.Name, GroupKey(first), NumberText(group.size()));
}

std::wstring ErrorWithDetail(DWORD error, const std::wstring &detail)
{
    return detail.empty() ? ErrorText(error) : FormatText(IDS_RESULT_FILE, ErrorText(error), detail);
}

int RunCommand(int argc, LPWSTR *argv)
{
    std::wstring command = argv[1] + 1;
    std::vector<DeviceInfo> devices;
    std::vector<HistoryEntry> history = LoadHistory();
    const DeviceInfo *device = NULL;
    bool install = _wcsicmp(command.c_str(), L"install") == 0;
    bool installAll = _wcsicmp(command.c_str(), L"installall") == 0;
    bool generic = installAll && argc > 2 && _wcsicmp(argv[2], L"/generic") == 0;
    DWORD error;

    g_Output = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((!g_Output || g_Output == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS))
        g_Output = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                               NULL);
    if ((install || installAll) && !IsUserAnAdmin())
    {
        Print(LoadText(IDS_ADMIN_REQUIRED));
        return ERROR_ACCESS_DENIED;
    }
    if (install || installAll)
    {
        CleanupDownloads(PKGQ_CACHE_KEEP_DAYS);
        PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    }
    error = EnumerateDevices(devices);
    if (error)
    {
        Print(FormatText(IDS_CLI_LIST_ERROR, ErrorText(error)));
        return (int)error;
    }
    if (argc > 2)
    {
        for (const DeviceInfo &current : devices)
        {
            if (_wcsicmp(current.InstanceId.c_str(), argv[2]) == 0)
                device = &current;
        }
    }

    if (_wcsicmp(command.c_str(), L"list") == 0)
    {
        devices.erase(std::remove_if(devices.begin(), devices.end(),
                                     [](const DeviceInfo &current) { return !Updatable(current); }),
                      devices.end());
        for (const DeviceInfo &current : devices)
        {
            Print(current.Name + L" | " + DeviceStatus(current) + L" | " + current.Class + L" | " +
                  current.DriverVersion + L" | " + current.Provider + L" | " + current.Inf + L" | " +
                  DriverSource(current, history) + L" | " + current.InstanceId);
        }
        Print(FormatText(IDS_CLI_LIST_TOTAL, NumberText(devices.size()), NativeArchitecture()));
        return 0;
    }
    if (_wcsicmp(command.c_str(), L"scan") == 0)
    {
        class ScanSink : public PlanSink
        {
        public:
            ScanSink(const std::vector<std::vector<DeviceInfo>> &groups) : m_Groups(groups) {}

            bool operator()(size_t index, SearchPlan &plan)
            {
                const std::vector<DeviceInfo> &group = m_Groups[index];
                std::wstring line = GroupName(group) + L": " +
                                    CatalogNote(group.front(), plan.Updates, plan.Error, plan.OtherArchitectures);

                if (plan.Updates.empty())
                {
                    Later(line);
                    return true;
                }
                Print(line);
                PrintUpdate(plan.Updates.front());
                return true;
            }

            void Later(const std::wstring &line)
            {
                m_Later.push_back(line);
            }

            void PrintLater() const
            {
                for (const std::wstring &line : m_Later)
                    Print(line);
            }

        private:
            const std::vector<std::vector<DeviceInfo>> &m_Groups;
            std::vector<std::wstring> m_Later;
        };
        Catalog catalog;
        PrintThrottle throttle;
        std::vector<std::vector<DeviceInfo>> groups = MissingGroups(devices, false, false);
        std::vector<SearchPlan> plans;
        ScanSink sink(groups);
        size_t missing = 0;

        catalog.SetThrottleCallback(&throttle);
        for (const std::vector<DeviceInfo> &group : groups)
        {
            missing += group.size();
            plans.push_back(DevicePlan(group.front()));
        }
        for (size_t i = 0; i < plans.size(); i++)
        {
            if (plans[i].Terms.empty())
            {
                sink.Later(GroupName(groups[i]) + L": " +
                           CatalogNote(groups[i].front(), std::vector<CatalogUpdate>(), ERROR_NOT_SUPPORTED,
                                       std::wstring()));
            }
        }
        error = ScanPlans(catalog, plans, sink);
        sink.PrintLater();
        Print(FormatText(IDS_CLI_MISSING_TOTAL, NumberText(missing)));
        Trace(L"Scan sent " + NumberText(catalog.Searches()) + L" catalog searches");
        return StopsCatalogScan(error) ? (int)error : 0;
    }
    if (installAll)
    {
        class InstallSink : public PlanSink
        {
        public:
            InstallSink(const std::vector<std::vector<DeviceInfo>> &groups, const std::vector<HistoryEntry> &history,
                        bool generic)
                : m_Groups(groups), m_History(history), m_Installed(0), m_Failed(0), m_Absent(0), m_Restart(false),
                  m_Generic(generic)
            {
            }

            bool operator()(size_t index, SearchPlan &plan)
            {
                const std::vector<DeviceInfo> &group = m_Groups[index];
                DeviceInfo target;
                std::wstring detail;
                BOOL reboot = FALSE;
                DWORD error = plan.Error;

                if (!FindDevice(group.front().InstanceId, target) ||
                    !(m_Generic ? WantsCatalogDriver(target) : NeedsDriver(target)))
                {
                    Print(FormatText(IDS_CLI_ALREADY, GroupName(group)));
                    return true;
                }
                if (plan.Updates.empty())
                {
                    Print(GroupName(group) + L": " +
                          CatalogNote(target, plan.Updates, error, plan.OtherArchitectures));
                    if (error && error != ERROR_NOT_FOUND && error != ERROR_LNTDRV_OTHER_ARCH &&
                        error != ERROR_LNTDRV_OTHER_WINDOWS)
                    {
                        m_Failed++;
                    }
                    else
                    {
                        m_Absent++;
                    }
                    return !IsOfflineError(error);
                }
                Print(FormatText(IDS_CLI_INSTALLING, GroupName(group), target.InstanceId));
                for (size_t i = 0; i < plan.Updates.size() && i < MaximumCandidates; i++)
                {
                    if (IsUnfitOffer(HKEY_LOCAL_MACHINE, plan.Updates[i], plan.Ids))
                    {
                        Trace(L"install: " + target.InstanceId + L" skips update " + plan.Updates[i].Id +
                              L": an update installing through the same ID left one of its functions without a driver");
                        continue;
                    }
                    PrintUpdate(plan.Updates[i]);
                    if (StateOf(target, plan.Updates[i], m_History) == ChoiceState::Same)
                    {
                        error = ERROR_LNTDRV_ALREADY_INSTALLED;
                        Trace(L"install: " + target.InstanceId + L" already uses update " + plan.Updates[i].Id +
                              L" " + plan.Updates[i].Version + L", not downloaded");
                        Print(target.Name + L": " + ErrorWithDetail(error, std::wstring()));
                        continue;
                    }
                    error = RunInstall(NULL, target, plan.Updates[i], reboot, detail, PrintProgress(), NULL);
                    if (!error)
                    {
                        m_Installed++;
                        m_Restart = m_Restart || reboot;
                        Print(FormatText(reboot ? IDS_CLI_INSTALLED_REBOOT : IDS_CLI_INSTALLED, target.Name,
                                         plan.Updates[i].Title));
                        break;
                    }
                    if (error == ERROR_LNTDRV_ALREADY_INSTALLED || error == ERROR_LNTDRV_NOT_NEWER)
                        Print(target.Name + L": " + ErrorWithDetail(error, detail));
                    else
                        Print(FormatText(IDS_CLI_FAILED, target.Name, ErrorWithDetail(error, detail)));
                    if (IsOfflineError(error))
                        break;
                }
                if (error && error != ERROR_LNTDRV_ALREADY_INSTALLED && error != ERROR_LNTDRV_NOT_NEWER)
                    m_Failed++;
                return !IsOfflineError(error);
            }

            const CatalogUpdate *Candidate(size_t index, const SearchPlan &plan) const
            {
                DeviceInfo target;

                if (!FindDevice(m_Groups[index].front().InstanceId, target) ||
                    !(m_Generic ? WantsCatalogDriver(target) : NeedsDriver(target)))
                {
                    return NULL;
                }
                for (size_t i = 0; i < plan.Updates.size() && i < MaximumCandidates; i++)
                {
                    if (!IsUnfitOffer(HKEY_LOCAL_MACHINE, plan.Updates[i], plan.Ids) &&
                        StateOf(target, plan.Updates[i], m_History) != ChoiceState::Same)
                    {
                        return &plan.Updates[i];
                    }
                }
                return NULL;
            }

            size_t Installed() const { return m_Installed; }
            size_t Failed() const { return m_Failed; }
            size_t Absent() const { return m_Absent; }
            bool Restart() const { return m_Restart; }

        private:
            const std::vector<std::vector<DeviceInfo>> &m_Groups;
            const std::vector<HistoryEntry> &m_History;
            size_t m_Installed;
            size_t m_Failed;
            size_t m_Absent;
            bool m_Restart;
            bool m_Generic;
        };
        Catalog catalog;
        PrintThrottle throttle;
        std::vector<std::vector<DeviceInfo>> groups = MissingInstallAllGroups(devices, generic);
        std::vector<SearchPlan> plans;
        InstallSink sink(groups, history, generic);
        size_t missing = 0;
        int exitCode;

        catalog.SetThrottleCallback(&throttle);
        for (const std::vector<DeviceInfo> &group : groups)
        {
            missing += std::count_if(group.begin(), group.end(), NeedsDriver);
            plans.push_back(DevicePlan(group.front()));
        }
        class CollectSink : public PlanSink
        {
        public:
            bool operator()(size_t index, SearchPlan &plan)
            {
                UNREFERENCED_PARAMETER(index);
                UNREFERENCED_PARAMETER(plan);
                return true;
            }
        } collect;
        std::vector<std::wstring> fetched;

        Print(FormatText(IDS_CLI_MISSING_TOTAL, NumberText(missing)));
        error = ScanPlans(catalog, plans, collect);
        for (size_t index = 0; !error && index < plans.size(); index++)
        {
            const CatalogUpdate *candidate = sink.Candidate(index, plans[index]);
            DWORD fetch;

            if (!candidate)
                continue;
            fetch = PrefetchPackage(*candidate, PrintProgress(), NULL);
            if (!fetch)
                fetched.push_back(candidate->Id);
            else if (IsOfflineError(fetch))
                break;
        }
        for (size_t index = 0; !error && index < plans.size(); index++)
        {
            if (!sink(index, plans[index]))
                error = ERROR_CANCELLED;
        }
        for (const std::wstring &id : fetched)
            DiscardPrefetchedPackage(id);
        if (InstallAllStopped(error, sink.Failed(), exitCode))
            Print(ErrorText(error));
        Print(FormatText(IDS_CLI_SUMMARY, NumberText(sink.Installed()), NumberText(sink.Absent()),
                         NumberText(sink.Failed())) +
              (sink.Restart() ? L" " + LoadText(IDS_CLI_RESTART) : std::wstring()));
        Trace(L"Scan sent " + NumberText(catalog.Searches()) + L" catalog searches");
        return exitCode;
    }
    if (_wcsicmp(command.c_str(), L"search") == 0 || install)
    {
        Catalog catalog;
        PrintThrottle throttle;
        std::vector<CatalogUpdate> updates;
        const CatalogUpdate *update = NULL;
        std::wstring detail;
        BOOL reboot = FALSE;

        catalog.SetThrottleCallback(&throttle);
        if (!device)
        {
            Print(FormatText(IDS_CLI_NO_DEVICE, argc > 2 ? std::wstring(argv[2]) : std::wstring()));
            return ERROR_NOT_FOUND;
        }
        error = SearchDevice(catalog, *device, updates);
        Print(device->Name + L": " + CatalogNote(*device, updates, error, catalog.OtherArchitectures()));
        for (const CatalogUpdate &current : updates)
            PrintUpdate(current);
        if (!install || updates.empty())
            return error;
        update = &updates.front();
        for (const CatalogUpdate &current : updates)
        {
            if (argc > 3 && _wcsicmp(current.Id.c_str(), argv[3]) == 0)
                update = &current;
        }
        error = RunInstall(NULL, *device, *update, reboot, detail, PrintProgress(), NULL);
        Print(error ? FormatText(IDS_CLI_FAILED, device->Name, ErrorWithDetail(error, detail))
                    : FormatText(reboot ? IDS_CLI_INSTALLED_REBOOT : IDS_CLI_INSTALLED, device->Name, update->Title));
        return (int)error;
    }
    Print(LoadText(IDS_CLI_USAGE));
    return ERROR_INVALID_PARAMETER;
}

}

}

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR commandLine, int show)
{
    int argc = 0, result;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    UNREFERENCED_PARAMETER(previous);
    UNREFERENCED_PARAMETER(commandLine);
    UNREFERENCED_PARAMETER(show);
    if (argv && argc > 1 && (argv[1][0] == L'/' || argv[1][0] == L'-'))
        result = lntdrv::RunCommand(argc, argv);
    else
        result = (int)lntdrv::DriversWizard().Run(instance);
    if (argv)
        LocalFree(argv);
    return result;
}
