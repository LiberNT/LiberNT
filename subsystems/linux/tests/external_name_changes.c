/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that lookups see names deleted and created outside the subsystem
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* Run with the directory as argument. Once "ready" is printed, another program
 * deletes "link" and creates "created" in it from outside the subsystem. */

static int failures;

static void check(int condition, const char *what)
{
    printf("%s: %s\n", condition ? "ok" : "FAIL", what);
    if (!condition)
        failures++;
}

static int listed(const char *dir, const char *name)
{
    char buffer[8192];
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    int found = 0;
    long count;

    if (fd < 0)
        return -1;
    while (!found && (count = syscall(SYS_getdents64, fd, buffer, sizeof(buffer))) > 0)
    {
        long offset = 0;

        while (offset < count)
        {
            struct { unsigned long long ino; long long off; unsigned short reclen; unsigned char type; char name[]; } *entry =
                (void *)(buffer + offset);

            if (strcmp(entry->name, name) == 0)
                found = 1;
            offset += entry->reclen;
        }
    }
    close(fd);
    return found;
}

static int wait_listed(const char *dir, const char *name, int expected)
{
    struct timespec delay = { 0, 10000000 };
    int i;

    for (i = 0; i < 1000; i++)
    {
        if (listed(dir, name) == expected)
            return 1;
        nanosleep(&delay, NULL);
    }
    return 0;
}

int main(int argc, char **argv)
{
    char link[512], created[512];
    struct stat st;

    if (argc < 2)
        return 2;
    snprintf(link, sizeof(link), "%s/link", argv[1]);
    snprintf(created, sizeof(created), "%s/created", argv[1]);
    unlink(link);
    unlink(created);

    check(symlink("target", link) == 0, "symlink creates the link");
    errno = 0;
    check(symlink("target", link) == -1 && errno == EEXIST, "symlink on the existing link fails with EEXIST");
    errno = 0;
    check(lstat(created, &st) == -1 && errno == ENOENT, "lstat of the missing name fails with ENOENT");

    printf("ready\n");
    fflush(stdout);

    check(wait_listed(argv[1], "link", 0), "the external delete removes the link from the directory");
    check(wait_listed(argv[1], "created", 1), "the external create adds the name to the directory");

    errno = 0;
    check(lstat(link, &st) == -1 && errno == ENOENT, "lstat of the externally deleted link fails with ENOENT");
    check(symlink("target", link) == 0, "symlink recreates the externally deleted link");
    check(lstat(created, &st) == 0, "lstat finds the externally created name");

    unlink(link);
    unlink(created);
    printf("external_name_changes: %d failures\n", failures);
    return failures != 0;
}
