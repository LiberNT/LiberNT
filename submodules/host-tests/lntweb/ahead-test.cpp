/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Web view host test of the files that are loaded ahead
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "aheadqueue.h"

#include <cstdio>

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

int
main()
{
    lntweb::AheadQueue Queue;
    std::string Url;

    CHECK(Queue.StartLoaders() == 0);
    for (int Index = 0; Index < 9; Index++)
        Queue.Want(std::to_string(Index));
    Queue.Want("3");
    CHECK(Queue.StartLoaders() == 6);
    CHECK(Queue.StartLoaders() == 0);
    for (int Index = 0; Index < 6; Index++)
        CHECK(Queue.Next(Url) && Url == std::to_string(Index));

    CHECK(Queue.Loading("2") && !Queue.Take("2"));
    CHECK(Queue.Loading("7") && Queue.Take("7") && !Queue.Take("7"));
    CHECK(Queue.Loading("7"));
    Queue.Done("7");
    CHECK(!Queue.Loading("7") && !Queue.Take("7"));
    CHECK(!Queue.Loading("other") && !Queue.Take("other"));

    Queue.Done("0");
    CHECK(!Queue.Loading("0"));
    CHECK(Queue.Next(Url) && Url == "6");
    CHECK(Queue.Next(Url) && Url == "8");
    CHECK(!Queue.Next(Url) && !Queue.Next(Url));
    for (int Index = 10; Index < 14; Index++)
        Queue.Want(std::to_string(Index));
    CHECK(Queue.StartLoaders() == 2);
    CHECK(Queue.Next(Url) && Url == "10");

    Queue.Drop();
    CHECK(Queue.Loading("10") && Queue.Loading("8") && !Queue.Loading("11") && !Queue.Loading("13"));
    for (int Index = 0; Index < 6; Index++)
        CHECK(!Queue.Next(Url));

    Queue.Want("a");
    Queue.Want("b");
    CHECK(Queue.StartLoaders() == 2);
    Queue.LoaderFailed();
    CHECK(Queue.Loading("a") && Queue.Next(Url) && Url == "a");
    Queue.LoaderFailed();
    CHECK(Queue.Loading("a") && !Queue.Loading("b"));
    CHECK(Queue.StartLoaders() == 0);

    printf("lntweb.ahead: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
