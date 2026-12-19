/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT translation and commit mode accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>

START_TEST(global_mode_accessors)
{
    int *FMode = __p__fmode();
    int *CommitMode = __p__commode();
    int OldFMode;
    int OldCommitMode;
    int Error;

    ok(FMode != NULL, "fmode accessor returned null\n");
    ok(CommitMode != NULL, "commode accessor returned null\n");
    if (!FMode || !CommitMode)
        return;

    errno = 7;
    ok(__p__fmode() == FMode, "fmode pointer unstable\n");
    ok(__p__commode() == CommitMode, "commode pointer unstable\n");
    Error = errno;
    ok(Error == 7, "mode accessor errno %d\n", Error);

    OldFMode = *FMode;
    OldCommitMode = *CommitMode;
    ok(OldFMode == _O_TEXT, "initial fmode %x expected %x\n", OldFMode, _O_TEXT);
    ok(OldCommitMode == 0, "initial commode %x expected 0\n", OldCommitMode);

    *FMode = _O_BINARY;
    ok(*FMode == _O_BINARY, "fmode write did not stick\n");
    *FMode = OldFMode;
    ok(*FMode == _O_TEXT, "fmode restore failed\n");

    *CommitMode = 0x1234;
    ok(*CommitMode == 0x1234, "commode write did not stick\n");
    *CommitMode = OldCommitMode;
    ok(*CommitMode == 0, "commode restore failed\n");
    ok(errno == 7, "mode mutation errno %d\n", errno);
}
