/*
 * PROJECT:     LiberNT Direct3D runtimes
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The removal state of a device, reported by the driver from any thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

class NativeRemovedState
{
    struct Event
    {
        Event *next;
        HANDLE event;
        DWORD cookie;
    };

    /* Leaf lock: a driver thread reports an error while another thread owns the device lock and waits for it. */
    SRWLOCK lock = SRWLOCK_INIT;
    volatile LONG reason = S_OK;
    Event *events = NULL;
    DWORD last_cookie = 0;

    NativeRemovedState(const NativeRemovedState &) = delete;
    NativeRemovedState &operator=(const NativeRemovedState &) = delete;

public:
    NativeRemovedState() = default;
    ~NativeRemovedState()
    {
        while (events)
        {
            Event *entry = events;
            events = entry->next;
            CloseHandle(entry->event);
            HeapFree(GetProcessHeap(), 0, entry);
        }
    }

    HRESULT Reason() const { return InterlockedCompareExchange(const_cast<volatile LONG *>(&reason), S_OK, S_OK); }

    static bool IsRemoval(HRESULT error)
    {
        return error == DXGI_ERROR_DEVICE_REMOVED || error == DXGI_ERROR_DEVICE_RESET || error == DXGI_ERROR_DEVICE_HUNG
                || error == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
    }

    void Set(HRESULT error)
    {
        if (SUCCEEDED(error)) return;
        AcquireSRWLockExclusive(&lock);
        if (InterlockedCompareExchange(&reason, error, S_OK) == S_OK)
            for (Event *entry = events; entry; entry = entry->next) SetEvent(entry->event);
        ReleaseSRWLockExclusive(&lock);
    }

    HRESULT Register(HANDLE event, DWORD *cookie)
    {
        HANDLE copy = NULL;
        if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
            return HRESULT_FROM_WIN32(GetLastError());
        Event *entry = static_cast<Event *>(HeapAlloc(GetProcessHeap(), 0, sizeof(*entry)));
        if (!entry)
        {
            CloseHandle(copy);
            return E_OUTOFMEMORY;
        }
        entry->event = copy;
        AcquireSRWLockExclusive(&lock);
        entry->cookie = ++last_cookie;
        entry->next = events;
        events = entry;
        *cookie = entry->cookie;
        if (FAILED(Reason())) SetEvent(copy);
        ReleaseSRWLockExclusive(&lock);
        return S_OK;
    }

    void Unregister(DWORD cookie)
    {
        Event *entry = NULL;
        AcquireSRWLockExclusive(&lock);
        for (Event **link = &events; *link; link = &(*link)->next)
        {
            if ((*link)->cookie != cookie) continue;
            entry = *link;
            *link = entry->next;
            break;
        }
        ReleaseSRWLockExclusive(&lock);
        if (!entry) return;
        CloseHandle(entry->event);
        HeapFree(GetProcessHeap(), 0, entry);
    }
};
