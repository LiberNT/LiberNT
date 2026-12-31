/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The timers of a browser page run without its window, one at a time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pagetimers.h"

#include <cstdio>
#include <string>

static int Failures;

#define CHECK(Condition) \
    do \
    { \
        if (!(Condition)) \
        { \
            printf("line %d: %s\n", __LINE__, #Condition); \
            Failures++; \
        } \
    } while (0)

struct Page
{
    lntweb::PageTimers Timers;
    std::string Log;
    bool Closed = false, PostFails = false;
    int Repeats = 0, Clears = 0;

    bool Stopped() const { return Closed; }
    bool PostTimer(int32_t Id)
    {
        if (!PostFails)
            Log += "post" + std::to_string(Id) + " ";
        return !PostFails;
    }
    void MessageSent() { Log += "sent "; }
    void RunTimer(int32_t Id)
    {
        Log += "run" + std::to_string(Id) + " ";
        if (Id == Repeats)
            Timers[Id] = 110;
        Timers.erase(Clears);
    }
    std::string Fire(unsigned long long Now, bool Browser, bool Messages = true, bool Others = true)
    {
        Log.clear();
        lntweb::FireDueTimers(*this, Timers, Now, Messages, Others, Browser);
        return Log;
    }
};

static void
TestBrowser()
{
    Page Target;

    Target.Timers = { { 1, 30 }, { 2, 10 }, { 3, 20 }, { 4, 500 } };
    Target.Repeats = 2;
    CHECK(Target.Fire(100, true) == "run2 ");
    CHECK(Target.Timers.size() == 4 && Target.Timers[2] == 110);
    CHECK(Target.Fire(120, true) == "run3 ");
    CHECK(Target.Fire(120, true) == "run1 ");
    CHECK(Target.Fire(120, true) == "run2 ");
    CHECK(Target.Fire(100, true) == "");
    CHECK(Target.Timers.count(4) == 1);

    Target.Timers = { { 5, 10 }, { 6, 0 } };
    CHECK(Target.Fire(100, true, false, false) == "");
    CHECK(Target.Fire(100, true, true, false) == "sent run6 ");
    CHECK(Target.Fire(100, true, false, true) == "run5 ");
    CHECK(Target.Timers.empty());

    Target.Timers = { { 7, 10 }, { 8, 20 } };
    Target.Clears = 8;
    CHECK(Target.Fire(100, true) == "run7 ");
    CHECK(Target.Fire(100, true) == "");

    Target.Timers = { { 9, 10 } };
    Target.Closed = true;
    CHECK(Target.Fire(100, true) == "");
    CHECK(Target.Timers.size() == 1);
}

static void
TestDocument()
{
    Page Target;

    Target.Timers = { { 1, 30 }, { 2, 0 }, { 3, 20 }, { 4, 500 } };
    CHECK(Target.Fire(100, false) == "post2 sent post3 post1 ");
    CHECK(Target.Timers.size() == 1);

    Target.Timers = { { 5, 0 }, { 6, 10 }, { 7, 20 } };
    Target.PostFails = true;
    Target.Clears = 7;
    CHECK(Target.Fire(100, false) == "sent run5 run6 ");
}

int
main()
{
    TestBrowser();
    TestDocument();
    printf("lntweb.timers: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
