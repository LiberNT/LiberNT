/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Force threads into the text services cookie table while it grows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

typedef uint32_t DWORD;
typedef unsigned int UINT;
typedef void *LPVOID;
typedef int32_t HRESULT;
typedef size_t SIZE_T;
struct GUID { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; };
typedef const GUID &REFGUID;
static bool operator==(REFGUID a, REFGUID b) { return !memcmp(&a, &b, sizeof(GUID)); }
#define S_OK 0
#define E_OUTOFMEMORY ((HRESULT)0x8007000E)

static std::mutex g_mutex;
static std::condition_variable g_changed;
static std::function<void()> g_inAllocation;
static bool g_intruderBlocked, g_intruderDone;
static thread_local bool t_intruder;
static bool g_failAllocation;
static unsigned g_checks, g_failures;

struct SRWLOCK { int readers; bool writer; };

static void Check(bool condition, const char *text)
{
    ++g_checks;
    if (!condition)
    {
        ++g_failures;
        printf("FAIL: %s\n", text);
    }
}

static void Acquire(SRWLOCK *lock, bool exclusive)
{
    std::unique_lock<std::mutex> guard(g_mutex);
    auto free = [&] { return !lock->writer && (!exclusive || !lock->readers); };
    if (t_intruder && !free())
    {
        g_intruderBlocked = true;
        g_changed.notify_all();
    }
    g_changed.wait(guard, free);
    if (exclusive) lock->writer = true;
    else ++lock->readers;
}

static void Release(SRWLOCK *lock, bool exclusive)
{
    std::lock_guard<std::mutex> guard(g_mutex);
    if (exclusive) lock->writer = false;
    else --lock->readers;
    g_changed.notify_all();
}

#define AcquireSRWLockExclusive(Lock) Acquire(Lock, true)
#define ReleaseSRWLockExclusive(Lock) Release(Lock, true)
#define AcquireSRWLockShared(Lock) Acquire(Lock, false)
#define ReleaseSRWLockShared(Lock) Release(Lock, false)

static void RunHook()
{
    if (t_intruder || !g_inAllocation)
        return;
    std::function<void()> hook = g_inAllocation;
    g_inAllocation = nullptr;
    hook();
}

static LPVOID cicMemAlloc(SIZE_T size)
{
    RunHook();
    return g_failAllocation ? nullptr : malloc(size);
}

static LPVOID cicMemAllocClear(SIZE_T size)
{
    RunHook();
    return g_failAllocation ? nullptr : calloc(1, size);
}

static LPVOID cicMemReCalloc(LPVOID memory, SIZE_T count, SIZE_T size)
{
    if (g_failAllocation)
        return nullptr;
    void *grown = calloc(count, size);
    memcpy(grown, memory, count / 2 * size);
    RunHook();
    memset(memory, 0xDD, count / 2 * size);
    free(memory);
    return grown;
}

static void cicMemFree(LPVOID memory) { free(memory); }

#include "base/ctf/msctf/cookietable.h"

static std::thread g_intruder;

static void Intrude(std::function<void()> body)
{
    g_intruderBlocked = g_intruderDone = false;
    g_intruder = std::thread([body] {
        t_intruder = true;
        body();
        std::lock_guard<std::mutex> guard(g_mutex);
        g_intruderDone = true;
        g_changed.notify_all();
    });
    std::unique_lock<std::mutex> guard(g_mutex);
    g_changed.wait(guard, [] { return g_intruderBlocked || g_intruderDone; });
}

static void Fill(COOKIE_TABLE *table, int *items, UINT count)
{
    for (UINT i = 0; i < count; ++i)
        Check(CookieTable_Add(table, 1, &items[i]) == i + 1, "cookies count up from one");
}

static void TestAddWhileGrowing(UINT filled)
{
    COOKIE_TABLE table = {};
    int items[32], mine, theirs;
    DWORD first, second = 0;

    Fill(&table, items, filled);
    g_inAllocation = [&] { Intrude([&] { second = CookieTable_Add(&table, 2, &theirs); }); };
    first = CookieTable_Add(&table, 1, &mine);
    g_intruder.join();
    Check(first && second && first != second, "two threads get two cookies");
    Check(CookieTable_GetData(&table, first) == &mine, "the growing thread's cookie keeps its data");
    Check(CookieTable_GetData(&table, second) == &theirs, "the other thread's cookie keeps its data");
    Check(CookieTable_GetMagic(&table, second) == 2, "the other thread's cookie keeps its kind");
    for (UINT i = 0; i < filled; ++i)
        Check(CookieTable_GetData(&table, i + 1) == &items[i], "older cookies keep their data");
    free(table.cookies);
}

static void TestRemoveWhileGrowing()
{
    COOKIE_TABLE table = {};
    int items[10], mine;
    LPVOID removed = nullptr;
    DWORD cookie;

    Fill(&table, items, 10);
    g_inAllocation = [&] { Intrude([&] { removed = CookieTable_Remove(&table, 4); }); };
    cookie = CookieTable_Add(&table, 1, &mine);
    g_intruder.join();
    Check(removed == &items[3], "a cookie removed during growth returns its data");
    Check(!CookieTable_GetData(&table, 4), "a cookie removed during growth stays removed");
    Check(CookieTable_GetData(&table, cookie) == &mine, "the new cookie is there");
    Check(!CookieTable_Remove(&table, 4), "a cookie is removed once");
    free(table.cookies);
}

static void TestReadWhileGrowing()
{
    COOKIE_TABLE table = {};
    int items[10], mine;
    LPVOID data = nullptr;

    Fill(&table, items, 10);
    g_inAllocation = [&] { Intrude([&] { data = CookieTable_GetData(&table, 10); }); };
    CookieTable_Add(&table, 1, &mine);
    g_intruder.join();
    Check(data == &items[9], "a cookie read during growth has its data");
    free(table.cookies);
}

static void TestSameGuid()
{
    const GUID guid = { 0x11223344, 0x5566, 0x7788, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    COOKIE_TABLE table = {};
    DWORD first = 0, second = 0, again = 0;

    g_inAllocation = [&] { Intrude([&] { CookieTable_AddGuid(&table, 3, guid, &second); }); };
    Check(CookieTable_AddGuid(&table, 3, guid, &first) == S_OK, "a GUID is registered");
    g_intruder.join();
    Check(first && first == second, "two threads get one cookie for one GUID");
    Check(CookieTable_AddGuid(&table, 3, guid, &again) == S_OK && again == first, "a known GUID keeps its cookie");
    for (UINT i = 0; i < table.id_last; ++i)
        free(table.cookies[i].data);
    free(table.cookies);
}

static void TestNoMemory()
{
    const GUID guid = {};
    COOKIE_TABLE table = {};
    int items[10];
    DWORD id = 7;

    Fill(&table, items, 10);
    g_failAllocation = true;
    Check(!CookieTable_Add(&table, 1, items), "no memory, no cookie");
    Check(CookieTable_AddGuid(&table, 3, guid, &id) == E_OUTOFMEMORY && !id, "no memory, no GUID cookie");
    g_failAllocation = false;
    Check(table.array_size == 10 && table.id_last == 10, "a failed growth leaves the table alone");
    Check(CookieTable_GetData(&table, 10) == &items[9], "a failed growth keeps the cookies");
    Check(!table.lock.writer && !table.lock.readers, "a failed growth leaves the lock free");
    free(table.cookies);
}

int main()
{
    TestAddWhileGrowing(0);
    TestAddWhileGrowing(10);
    TestAddWhileGrowing(20);
    TestRemoveWhileGrowing();
    TestReadWhileGrowing();
    TestSameGuid();
    TestNoMemory();
    printf("cookie_table: %u checks, %u failures\n", g_checks, g_failures);
    return g_failures != 0;
}
