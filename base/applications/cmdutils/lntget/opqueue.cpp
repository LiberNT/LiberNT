/*
 * PROJECT:     ReactOS package manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Scheduler of the catalog window's download and install queue
 * COPYRIGHT:   Copyright 2026 Ahmed Arif
 */

#include "opqueue.hpp"

#include <algorithm>
#include <cassert>

namespace lntget
{

bool QueueStateFinished(QueueState state)
{
    return state == QueueState::Done || state == QueueState::Failed || state == QueueState::Cancelled ||
           state == QueueState::NeedsAgreement;
}

QueueEntry *OperationQueue::Find(uint32_t id)
{
    for (QueueEntry &entry : entries_)
    {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

const QueueEntry *OperationQueue::Find(uint32_t id) const
{
    for (const QueueEntry &entry : entries_)
    {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

uint32_t OperationQueue::Add(const std::string &packageKey, bool install)
{
    assert(!packageKey.empty());
    if (cancelled_ || Busy(packageKey))
        return 0;
    QueueEntry entry;
    entry.id = nextId_++;
    entry.packageKey = packageKey;
    entry.install = install;
    entries_.push_back(entry);
    return entry.id;
}

bool OperationQueue::NextDownload(uint32_t &id)
{
    assert(downloading_ <= DownloadSlots);
    if (downloading_ == DownloadSlots)
        return false;
    for (QueueEntry &entry : entries_)
    {
        if (entry.state != QueueState::Waiting)
            continue;
        entry.state = QueueState::Downloading;
        ++downloading_;
        id = entry.id;
        return true;
    }
    return false;
}

void OperationQueue::DownloadDone(uint32_t id, bool succeeded)
{
    QueueEntry *entry = Find(id);
    assert(entry && entry->state == QueueState::Downloading);
    assert(downloading_ > 0);
    --downloading_;
    if (!succeeded)
    {
        entry->state = QueueState::Failed;
        return;
    }
    if (!entry->install)
    {
        entry->state = QueueState::Done;
        return;
    }
    if (cancelled_)
    {
        entry->state = QueueState::Cancelled;
        return;
    }
    entry->state = QueueState::Downloaded;
    ready_.push_back(id);
}

void OperationQueue::DownloadNeedsAgreement(uint32_t id)
{
    QueueEntry *entry = Find(id);
    assert(entry && entry->state == QueueState::Downloading);
    assert(downloading_ > 0);
    --downloading_;
    entry->state = QueueState::NeedsAgreement;
}

bool OperationQueue::NextInstall(uint32_t &id)
{
    if (installing_ || ready_.empty())
        return false;
    id = ready_.front();
    ready_.erase(ready_.begin());
    QueueEntry *entry = Find(id);
    assert(entry && entry->state == QueueState::Downloaded && entry->install);
    entry->state = QueueState::Installing;
    installing_ = true;
    return true;
}

void OperationQueue::InstallDone(uint32_t id, bool succeeded)
{
    QueueEntry *entry = Find(id);
    assert(entry && entry->state == QueueState::Installing);
    assert(installing_);
    installing_ = false;
    entry->state = succeeded ? QueueState::Done : QueueState::Failed;
}

void OperationQueue::Cancel()
{
    cancelled_ = true;
    for (QueueEntry &entry : entries_)
    {
        if (entry.state == QueueState::Waiting || entry.state == QueueState::Downloaded)
            entry.state = QueueState::Cancelled;
    }
    ready_.clear();
}

QueueState OperationQueue::State(uint32_t id) const
{
    const QueueEntry *entry = Find(id);
    assert(entry);
    return entry ? entry->state : QueueState::Cancelled;
}

bool OperationQueue::Busy(const std::string &packageKey) const
{
    return std::any_of(entries_.begin(), entries_.end(), [&packageKey](const QueueEntry &entry) {
        return entry.packageKey == packageKey && !QueueStateFinished(entry.state);
    });
}

bool OperationQueue::Idle() const
{
    return downloading_ == 0 && !installing_ &&
           std::none_of(entries_.begin(), entries_.end(), [](const QueueEntry &entry) {
               return entry.state == QueueState::Waiting || entry.state == QueueState::Downloaded;
           });
}

} // namespace lntget
