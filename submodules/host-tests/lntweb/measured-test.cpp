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

    Page(const char *Text, bool Built = true) : Document(Built ? std::make_shared<int>(1) : nullptr), Html(Text) { Alive++; }
    ~Page() { Alive--; }
};

int
main()
{
    {
        lntweb::MeasuredPage<Page> Measured;
        Page *First = new Page("a");

        CHECK(!Measured.Take("a", 0));
        Measured.Keep(std::unique_ptr<Page>(First), 2);
        std::unique_ptr<Page> Taken = Measured.Take("a", 2);
        CHECK(Taken.get() == First);
        CHECK(!Measured.Take("a", 2));
        Taken.reset();
        CHECK(Alive == 0);

        Measured.Keep(std::make_unique<Page>("a"), 2);
        CHECK(!Measured.Take("b", 2) && Alive == 0);
        CHECK(!Measured.Take("a", 2));

        Measured.Keep(std::make_unique<Page>("a"), 2);
        CHECK(!Measured.Take("a", 3) && Alive == 0);

        Measured.Keep(std::make_unique<Page>("a"), 2);
        Measured.Keep(std::make_unique<Page>("b"), 3);
        CHECK(Alive == 1);
        CHECK(Measured.Take("b", 3));

        Measured.Keep(std::make_unique<Page>("a"), 2);
        Measured.Drop();
        CHECK(Alive == 0 && !Measured.Take("a", 2));

        Measured.Keep(std::make_unique<Page>("a", false), 2);
        CHECK(Alive == 0 && !Measured.Take("a", 2));
        Measured.Keep(nullptr, 2);
        CHECK(!Measured.Take("", 2));
        Measured.Keep(std::make_unique<Page>("a"), 2);
    }
    CHECK(Alive == 0);
    printf("lntweb.measured: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
