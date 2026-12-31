/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which measured page is drawn without building it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "measuredpage.h"

#include <cstdio>

static int Failures, Alive;

#define CHECK(Condition) \
    do { if (!(Condition)) { printf("line %d: %s\n", __LINE__, #Condition); Failures++; } } while (0)

struct Page
{
    std::shared_ptr<int> Document;
    std::string Html;
    lntweb::PageState State;
    unsigned Changes = 0;

    Page(const char *Text, lntweb::PageState Built, bool Good = true)
        : Document(Good ? std::make_shared<int>(1) : nullptr), Html(Text), State(Built) { Alive++; }
    ~Page() { Alive--; }
};

int
main()
{
    const lntweb::PageState State = { 2, 800, 600 };
    const lntweb::PageState Others[] = { { 3, 800, 600 }, { 2, 801, 600 }, { 2, 800, 601 } };

    {
        lntweb::MeasuredPage<Page> Measured;
        Page *First = new Page("a", State);

        CHECK(Measured.Empty() && !Measured.Take("a", State) && !Measured.TakeAny(State));
        Measured.Keep(std::unique_ptr<Page>(First));
        CHECK(!Measured.Empty());
        std::unique_ptr<Page> Taken = Measured.Take("a", State);
        CHECK(Taken.get() == First);
        CHECK(Measured.Empty() && !Measured.Take("a", State));

        Measured.Keep(std::move(Taken));
        CHECK(!Measured.Take("b", State) && Alive == 1);
        Taken = Measured.TakeAny(State);
        CHECK(Taken.get() == First && Measured.Empty());

        Measured.Keep(std::move(Taken));
        Measured.LeaveText();
        CHECK(!Measured.Take("a", State));
        Taken = Measured.TakeAny(State);
        CHECK(Taken.get() == First);

        First->Changes = lntweb::MeasuredPage<Page>::ChangeLimit - 1;
        Measured.Keep(std::move(Taken));
        Taken = Measured.TakeAny(State);
        CHECK(Taken.get() == First);
        First->Changes++;
        Measured.Keep(std::move(Taken));
        CHECK(!Measured.TakeAny(State) && Alive == 0);

        for (const lntweb::PageState &Other : Others)
        {
            Measured.Keep(std::make_unique<Page>("a", State));
            CHECK(!Measured.Take("a", Other) && Alive == 0);
            Measured.Keep(std::make_unique<Page>("a", State));
            CHECK(!Measured.TakeAny(Other) && Alive == 0);
        }

        Measured.Keep(std::make_unique<Page>("a", State));
        Measured.Keep(std::make_unique<Page>("b", State));
        CHECK(Alive == 1);
        CHECK(Measured.Take("b", State));

        Measured.Keep(std::make_unique<Page>("a", State));
        Measured.Drop();
        CHECK(Alive == 0 && !Measured.Take("a", State));

        Measured.Keep(std::make_unique<Page>("a", State, false));
        CHECK(Alive == 0 && Measured.Empty());
        Measured.Keep(nullptr);
        CHECK(!Measured.Take("", State));
        Measured.LeaveText();
        Measured.Keep(std::make_unique<Page>("a", State));
    }
    CHECK(Alive == 0);
    printf("lntweb.measured: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
