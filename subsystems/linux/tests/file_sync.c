/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check sync flags and live descriptors across directory moves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int checks, failures;

static void check(int result, const char *what)
{
    checks++;
    if (!result)
    {
        printf("FAIL %s (errno %d)\n", what, errno);
        failures++;
    }
}

static void test_open(int flags)
{
    struct stat original, current;
    int fd, copy, status;
    char data[4];

    fd = open("old/file", flags | O_CREAT | O_EXCL | O_RDWR, 0600);
    check(fd >= 0, "create");
    if (fd < 0)
        return;
    status = fcntl(fd, F_GETFL);
    check(status >= 0 && (status & O_SYNC) == flags, "create sync flags");
    check(write(fd, "test", 4) == 4, "write");
    check(fsync(fd) == 0 && fdatasync(fd) == 0, "flush");
    check(fstat(fd, &original) == 0 && original.st_size == 4, "size");
    for (int i = 0; i < 2; i++)
    {
        copy = open("old/file", flags | O_RDWR);
        check(copy >= 0, "reopen");
        status = fcntl(copy, F_GETFL);
        check(status >= 0 && (status & O_SYNC) == flags, "reopen sync flags");
        if (i == 0)
            check(close(copy) == 0, "first close");
    }
    check(rename("old", "new") == 0, "move with open children");
    check(stat("new/file", &current) == 0 && original.st_ino == current.st_ino, "identity");
    check(pwrite(copy, "x", 1, 0) == 1, "write after move");
    check(pread(fd, data, 4, 0) == 4 && !memcmp(data, "xest", 4), "data after move");
    check(close(copy) == 0 && close(fd) == 0, "close");
    check(rename("new", "old") == 0, "move after close");
    check(unlink("old/file") == 0, "unlink");
}

int main(int argc, char **argv)
{
    char dir[] = "sync-XXXXXX";

    if (argc != 2 || chdir(argv[1]) || !mkdtemp(dir) || chdir(dir) || mkdir("old", 0700))
        return 2;
    test_open(0);
    test_open(O_DSYNC);
    test_open(O_SYNC);
    check(!rmdir("old") && !chdir("..") && !rmdir(dir), "cleanup");
    printf("file_sync %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
