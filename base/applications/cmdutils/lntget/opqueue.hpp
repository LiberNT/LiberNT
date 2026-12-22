/*
 * PROJECT:     ReactOS package manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Scheduler of the catalog window's download and install queue
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#pragma once

#include <stdint.h>
#include <string>
#include <vector>

namespace lntget
{

enum class QueueState
{
    Waiting,
    Downloading,
    Downloaded,
    Installing,
    Done,
    Failed,
    Cancelled,
    NeedsAgreement,
};

struct QueueEntry
{
    uint32_t id = 0;
    std::string packageKey;
    bool install = false;
    QueueState state = QueueState::Waiting;
};

/* Downloads start in the order the packages were added, DownloadSlots at a time; installs run one at a time, in the
 * order their downloads ended. A package is in the queue at most once until it finishes. Cancel ends the queue for
 * good: running work finishes, nothing else starts. Not thread safe: the caller holds its lock around every call. */
class OperationQueue
{
public:
    static constexpr unsigned DownloadSlots = 2;

    uint32_t Add(const std::string &packageKey, bool install);
    bool NextDownload(uint32_t &id);
    void DownloadDone(uint32_t id, bool succeeded);
    void DownloadNeedsAgreement(uint32_t id);
    bool NextInstall(uint32_t &id);
    void InstallDone(uint32_t id, bool succeeded);
    void Cancel();

    QueueState State(uint32_t id) const;
    bool Busy(const std::string &packageKey) const;
    bool Idle() const;
    unsigned Downloading() const { return downloading_; }
    bool Installing() const { return installing_; }
    const std::vector<QueueEntry> &Entries() const { return entries_; }

private:
    QueueEntry *Find(uint32_t id);
    const QueueEntry *Find(uint32_t id) const;

    std::vector<QueueEntry> entries_;
    std::vector<uint32_t> ready_;
    uint32_t nextId_ = 1;
    unsigned downloading_ = 0;
    bool installing_ = false;
    bool cancelled_ = false;
};

bool QueueStateFinished(QueueState state);

} // namespace lntget
