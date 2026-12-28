/*
 * PROJECT:     ReactOS package manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WinGet community source access
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#pragma once

#include "http.hpp"
#include "sqlite_index.hpp"

namespace lntget
{

/* Every public method holds the manager's lock, so one manager can serve several threads. */
class SourceManager
{
public:
    SourceManager();
    ~SourceManager();
    SourceManager(const SourceManager &) = delete;
    SourceManager &operator=(const SourceManager &) = delete;

    Status Update();
    Status Import(const std::wstring &packagePath);
    Status EnsureReady();
    Status Search(const PackageQuery &query, std::vector<PackageRecord> &results);
    Status Resolve(const PackageQuery &query, PackageRecord &package);
    Status FetchInstallerManifest(const PackageRecord &package, std::string &yaml);
    Status LoadArpCorrelation(std::map<std::string, PackageRecord> &productCodes,
                              std::map<std::string, PackageRecord> &packageFamilies,
                              std::map<std::string, PackageRecord> &packages);
    Status LoadCatalog(Catalog &catalog);

private:
    Status ActivateSource(const std::wstring &sourcePackage, bool copyPackage);
    Status UpdateUnlocked();

    class Guard
    {
    public:
        explicit Guard(CRITICAL_SECTION &lock) : lock_(lock) { EnterCriticalSection(&lock_); }
        ~Guard() { LeaveCriticalSection(&lock_); }
        Guard(const Guard &) = delete;
        Guard &operator=(const Guard &) = delete;

    private:
        CRITICAL_SECTION &lock_;
    };

    CRITICAL_SECTION lock_{};
    HttpClient http_;
    SQLiteIndex index_;
    std::wstring cacheDirectory_;
    std::wstring packagePath_;
    std::wstring indexPath_;
    bool ready_ = false;
};

Status RunSourceSelfTests();

} // namespace lntget
