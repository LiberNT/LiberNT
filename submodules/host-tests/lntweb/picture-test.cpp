/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Web view picture queue host test
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "picturequeue.h"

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
    lntweb::PictureQueue Queue;
    std::string Url;

    CHECK(!Queue.Next(0, Url));
    for (int Index = 0; Index < 8; Index++)
        CHECK(Queue.Want(std::to_string(Index)));
    CHECK(!Queue.Want("3"));
    for (int Index = 0; Index < 6; Index++)
    {
        CHECK(Queue.Next(5000, Url));
        CHECK(Url == std::to_string(Index));
    }
    CHECK(!Queue.Next(5000, Url));
    CHECK(!Queue.Finish(5400));
    CHECK(Queue.Next(5400, Url) && Url == "6");
    CHECK(!Queue.Finish(5999));
    CHECK(Queue.Finish(6000));
    CHECK(!Queue.Finish(6100));
    CHECK(Queue.Next(6100, Url) && Url == "7");
    for (int Index = 0; Index < 3; Index++)
        CHECK(!Queue.Finish(6200));
    CHECK(Queue.Finish(6300));
    CHECK(!Queue.Next(6300, Url));
    CHECK(Queue.Want("8") && Queue.Next(9000, Url));
    CHECK(Queue.Finish(9001));

    printf("lntweb.picture: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
