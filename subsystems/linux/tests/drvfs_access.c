/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise Windows permissions through a manual drive mount
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <unistd.h>

static int checks, failures;

static void check(int ok, const char *name)
{
    checks++;
    if (!ok)
    {
        printf("FAIL %s errno %d\n", name, errno);
        failures++;
    }
}

static int denied(int result)
{
    return result == -1 && errno == EACCES;
}

static void probe(const char *path, int flags, int allow)
{
    int fd = open(path, flags, 0600);

    check(allow ? fd >= 0 : denied(fd), path);
    if (fd >= 0)
        close(fd);
}

static void metadata(void)
{
    struct timespec times[2] = {{100, 0}, {100, 0}};
    int fd = open("metadata", O_RDONLY);
    struct stat st;

    check(fd >= 0 && !fstat(fd, &st), "metadata read");
    if (fd >= 0)
    {
        check(denied(fchmod(fd, 0600)), "fchmod");
        check(denied(futimens(fd, times)), "futimens");
        check(denied(fsetxattr(fd, "user.test", "x", 1, 0)), "fsetxattr");
        close(fd);
    }
    check(denied(chmod("metadata", 0600)), "chmod");
    check(denied(utimensat(AT_FDCWD, "metadata", times, 0)), "utimensat");
    check(denied(setxattr("metadata", "user.test", "x", 1, 0)), "setxattr");
}

static void execute(void)
{
    int fd = open("noexec", O_RDONLY);
    void *view;

    check(fd >= 0, "read noexec");
    if (fd < 0)
        return;
    view = mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, 0);
    check(view == MAP_FAILED && errno == EACCES, "executable mapping");
    if (view != MAP_FAILED)
        munmap(view, 4096);
    view = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
    check(view != MAP_FAILED, "nonexecutable mapping");
    if (view != MAP_FAILED)
    {
        check(denied(mprotect(view, 4096, PROT_READ | PROT_EXEC)), "add execute");
        munmap(view, 4096);
    }
    close(fd);
    check(denied(execl("./noexec", "noexec", (char *)NULL)), "exec permission before image parsing");
}

static void root_modes(void)
{
    int fd = open("/private", O_CREAT | O_EXCL | O_RDWR, 0600);
    int status;
    pid_t pid;

    check(fd >= 0 && !fchmod(fd, 0), "root mode");
    if (fd >= 0)
        close(fd);
    pid = fork();
    if (!pid)
    {
        if (setuid(1000) || !denied(open("/private", O_RDONLY)))
            _exit(1);
        _exit(open("/drvfs_access", O_RDONLY) < 0);
    }
    check(pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status), "root uid 1000");
    check(!unlink("/private"), "root cleanup");
}

static void descriptors(void)
{
    int fd = open("deny", O_PATH);
    struct stat st;
    char buffer[1024];
    void *view;

    check(fd >= 0 && !fstat(fd, &st), "path descriptor stat");
    check(denied(syscall(SYS_faccessat2, fd, "", R_OK, AT_EMPTY_PATH)), "empty path access");
    view = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, fd, 0);
    check(view == MAP_FAILED && errno == EBADF, "path descriptor mapping");
    if (view != MAP_FAILED)
        munmap(view, 4096);
    if (fd >= 0)
        close(fd);
    fd = open("hidden", O_PATH | O_DIRECTORY);
    check(fd >= 0 && syscall(SYS_getdents64, fd, buffer, sizeof(buffer)) == -1 && errno == EBADF, "path descriptor listing");
    if (fd >= 0)
        close(fd);
}

static void changes(void)
{
    struct stat st;
    int fd = open("source", O_RDWR | O_CREAT | O_EXCL, 0600);

    check(fd >= 0 && write(fd, "x", 1) == 1, "create");
    if (fd >= 0)
        close(fd);
    probe("blocked/new", O_CREAT | O_EXCL | O_WRONLY, 0);
    check(denied(mkdir("blocked/sub", 0700)), "mkdir");
    check(denied(link("source", "blocked/link")), "link");
    check(denied(rename("source", "blocked/move")), "rename");
    check(!stat("source", &st) && st.st_size == 1, "rename retained source");
    check(!link("source", "alias") && !unlink("alias"), "link allowed");
    check(!rename("source", "moved") && !unlink("moved"), "rename allowed");
    check(denied(unlink("fixed/file")), "delete denied");
    check(denied(rename("fixed/file", "dest")), "source delete denied");
    check(!stat("fixed/file", &st), "source retained");
    check(!unlink("parent/child"), "parent delete child");
    check(!symlink("/drive/access/deny", "/indirect"), "root symlink");
    probe("/indirect", O_RDONLY, 0);
    probe("/drive/access/hidden/../deny", O_RDONLY, 0);
    check(!unlink("/indirect"), "root unlink");
    fd = open("replacement", O_CREAT | O_WRONLY | O_EXCL, 0600);
    check(fd >= 0 && !close(fd), "create replacement");
    check(denied(rename("replacement", "fixed/file")), "replacement delete denied");
    check(!stat("fixed/file", &st) && !unlink("replacement"), "retained both files");
}

int main(int argc, char **argv)
{
    int admin = argc == 2 && !strcmp(argv[1], "admin");
    struct stat st;
    pid_t pid;
    int status;

    if (argc != 2 || (getpid() == 1 && mount("C:", "/drive", "drvfs", 0, NULL)) || chdir("/drive/access"))
    {
        perror("mount or chdir");
        return 2;
    }
    if (!strcmp(argv[1], "hold"))
    {
        char signal;
        int fd = open("admin", O_RDONLY);

        if (fd < 0 || close(fd) || stat("admin", &st) || write(1, "R", 1) != 1)
            return 3;
        if (read(0, &signal, 1) != 1 || signal != 'X')
            return 4;
        return close(open("admin", O_RDONLY)) != 0;
    }
    probe("permit", O_RDONLY, 1);
    probe("permit", O_RDONLY, 1);
    probe("deny", O_RDONLY, 0);
    check(denied(access("deny", R_OK)), "read access");
    check(denied(access("write", W_OK)), "write access");
    check(denied(access("noexec", X_OK)), "execute access");
    check(!stat("deny", &st), "stat without data access");
    probe("admin", O_RDONLY, admin);
    check(admin ? !stat("admin", &st) : denied(stat("admin", &st)), "admin stat");
    probe("write", O_WRONLY, 0);
    probe("readonly", O_WRONLY, 0);
    probe("readonly", O_RDONLY, 1);
    probe("hidden", O_RDONLY | O_DIRECTORY, 0);
    probe("hidden/child", O_RDONLY, 1);
    probe("owner", O_RDONLY, 1);
    probe("high", O_WRONLY, admin);
    probe("high", O_RDONLY, 1);
    metadata();
    execute();
    descriptors();
    if (admin)
    {
        changes();
        root_modes();
    }
    pid = fork();
    if (!pid)
    {
        int fd = open("admin", O_RDONLY);
        int ok = admin ? fd >= 0 : denied(fd);

        if (fd >= 0)
            close(fd);
        _exit(ok && denied(open("deny", O_RDONLY)) ? 0 : 1);
    }
    check(pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status), "fork");
    check(!unshare(CLONE_NEWNS), "clone mount namespace");
    probe("/drive/access/deny", O_RDONLY, 0);
    check(denied(access("/drive/access/noexec", X_OK)), "clone execute");
    printf("drvfs %s %d checks, %d failures\n", getpid() == 1 ? argv[1] : "join", checks, failures);
    return failures != 0;
}
