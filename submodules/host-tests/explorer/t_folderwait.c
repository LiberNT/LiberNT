/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A tab shows only what the folder it is opening now answers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include "dll/win32/explorerframe/cabinet/folderwait.c"
#include <hostcheck.h>

static void TestQuickAnswer(void)
{
    FOLDER_WAIT Wait = { 0 };
    ULONG Ticket = FolderWaitBegin(&Wait);

    HOST_CHECK(Ticket != 0 && Wait.State == FolderWaitQuiet);
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, NO_ERROR) == FolderWaitBrowse);
    HOST_CHECK(Wait.State == FolderWaitIdle);
    HOST_CHECK_MSG(!FolderWaitDelayPassed(&Wait, Ticket), "the spinner came after the folder");
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, NO_ERROR) == FolderWaitIgnore);
}

static void TestSlowAnswer(void)
{
    FOLDER_WAIT Wait = { 0 };
    ULONG Ticket = FolderWaitBegin(&Wait);

    HOST_CHECK(FolderWaitDelayPassed(&Wait, Ticket) && Wait.State == FolderWaitSpinner);
    HOST_CHECK(!FolderWaitDelayPassed(&Wait, Ticket));
    HOST_CHECK(FolderWaitCurrent(&Wait, Ticket));
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, ERROR_BAD_NETPATH) == FolderWaitShowError);
    HOST_CHECK(Wait.State == FolderWaitFailed && Wait.Error == ERROR_BAD_NETPATH);
    HOST_CHECK(!FolderWaitCurrent(&Wait, Ticket) && !FolderWaitStop(&Wait) && Wait.State == FolderWaitFailed);
    Ticket = FolderWaitBegin(&Wait);
    HOST_CHECK(Wait.State == FolderWaitQuiet && Wait.Error == NO_ERROR);
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, NO_ERROR) == FolderWaitBrowse);
}

static void TestLateAnswers(void)
{
    static const DWORD Errors[] = { NO_ERROR, ERROR_BAD_NETPATH, ERROR_ACCESS_DENIED, ERROR_CANCELLED };
    ULONG i, Spinner;

    for (i = 0; i < ARRAYSIZE(Errors); i++)
    {
        for (Spinner = 0; Spinner < 2; Spinner++)
        {
            FOLDER_WAIT Wait = { 0 };
            ULONG First = FolderWaitBegin(&Wait), Second;

            if (Spinner)
                FolderWaitDelayPassed(&Wait, First);
            Second = FolderWaitBegin(&Wait);
            HOST_CHECK(First != Second);
            HOST_CHECK_MSG(!FolderWaitCurrent(&Wait, First), "the first folder can still ask for a password");
            HOST_CHECK(!FolderWaitDelayPassed(&Wait, First));
            HOST_CHECK_MSG(FolderWaitAnswer(&Wait, First, Errors[i]) == FolderWaitIgnore, "the first folder changed the second");
            HOST_CHECK(Wait.State == FolderWaitQuiet && FolderWaitCurrent(&Wait, Second));

            HOST_CHECK(FolderWaitLeave(&Wait) && Wait.State == FolderWaitIdle);
            HOST_CHECK(!FolderWaitDelayPassed(&Wait, Second));
            HOST_CHECK(FolderWaitAnswer(&Wait, Second, Errors[i]) == FolderWaitIgnore);
            HOST_CHECK(Wait.State == FolderWaitIdle && !FolderWaitLeave(&Wait));
        }
    }
}

static void TestStop(void)
{
    FOLDER_WAIT Wait = { 0 };
    ULONG Ticket;

    HOST_CHECK(!FolderWaitStop(&Wait) && Wait.State == FolderWaitIdle);
    Ticket = FolderWaitBegin(&Wait);
    FolderWaitDelayPassed(&Wait, Ticket);
    HOST_CHECK(FolderWaitStop(&Wait) && Wait.State == FolderWaitStopped);
    HOST_CHECK(!FolderWaitStop(&Wait));
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, NO_ERROR) == FolderWaitIgnore && Wait.State == FolderWaitStopped);
    HOST_CHECK(!FolderWaitLeave(&Wait) && Wait.State == FolderWaitIdle);
    Ticket = FolderWaitBegin(&Wait);
    HOST_CHECK(FolderWaitAnswer(&Wait, Ticket, ERROR_CANCELLED) == FolderWaitShowError && Wait.State == FolderWaitStopped);
}

static void TestTicketWrap(void)
{
    FOLDER_WAIT Wait = { FolderWaitIdle, 0xFFFFFFFF };

    HOST_CHECK(FolderWaitBegin(&Wait) == 1);
}

int main(void)
{
    TestQuickAnswer();
    TestSlowAnswer();
    TestLateAnswers();
    TestStop();
    TestTicketWrap();
    return HOST_CHECK_DONE();
}
