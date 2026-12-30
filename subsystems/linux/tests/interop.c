/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Static Linux test for binfmt controls, exec and bidirectional standard streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <sys/mount.h>
#include <sched.h>
#include <signal.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENTRY "/proc/sys/fs/binfmt_misc/WSLInterop"
#define TARGET "/host/lxinterop_apitest.exe"

static int
Control(const char *Path, const char *Command)
{
    int Fd = open(Path, O_WRONLY);
    int Ok = Fd >= 0 && write(Fd, Command, strlen(Command)) == (ssize_t)strlen(Command);
    if (Fd >= 0)
        close(Fd);
    return Ok;
}

static int
Denied(int Error)
{
    pid_t Pid = fork();
    int Status;
    if (Pid == 0)
    {
        if (Error == EPERM && prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
            _exit(2);
        execl(TARGET, TARGET, "child", NULL);
        _exit(errno == Error ? 0 : 1);
    }
    return Pid > 0 && waitpid(Pid, &Status, 0) == Pid && WIFEXITED(Status) && WEXITSTATUS(Status) == 0;
}

static int
Restricted(int Kind)
{
    pid_t Pid = fork();
    int Status;
    if (Pid == 0)
    {
        struct sock_filter Allow[] = { BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW) };
        struct sock_fprog Filter = {1, Allow};
        int Fd = open(TARGET, O_RDONLY);
        char *Args[] = {TARGET, "child", NULL};

        if (Fd < 0)
            _exit(1);
        if (Kind == 0 && chroot("/host/host"))
            _exit(2);
        if (Kind == 1 && unshare(CLONE_NEWNS))
            _exit(3);
        if (Kind == 2 && unshare(CLONE_NEWUSER))
            _exit(4);
        if (Kind == 3 && unshare(CLONE_NEWPID))
            _exit(5);
        if (Kind == 4 && prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &Filter))
            _exit(6);
        fexecve(Fd, Args, environ);
        _exit(errno == EPERM ? 0 : 20 + errno);
    }
    return Pid > 0 && waitpid(Pid, &Status, 0) == Pid && WIFEXITED(Status) && WEXITSTATUS(Status) == 0;
}

static int
Command(const char *Root)
{
    char Drive[] = {Root[0], ':', 0};
    int Status;
    pid_t Pid;
    mkdir("/system", 0755);
    if (mount(Drive, "/system", "drvfs", 0, NULL))
        return 0;
    Pid = fork();
    if (Pid == 0)
    {
        execl("/system/Windows/System32/cmd.exe", "cmd.exe", "/c", "exit", "42", NULL);
        _exit(100 + errno);
    }
    if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid || !WIFEXITED(Status) || WEXITSTATUS(Status) != 42)
        return 0;
    Pid = fork();
    if (Pid == 0)
    {
        char Script[4096];
        if (snprintf(Script, sizeof(Script), "%s\\interop.cmd", Root) >= (int)sizeof(Script))
            _exit(1);
        execl("/system/Windows/System32/cmd.exe", "cmd.exe", "/d", "/c", Script, "46", NULL);
        _exit(100 + errno);
    }
    return Pid > 0 && waitpid(Pid, &Status, 0) == Pid && WIFEXITED(Status) && WEXITSTATUS(Status) == 46;
}

static int
Invalid(int Kind)
{
    pid_t Pid = fork();
    int Status;
    if (Pid == 0)
    {
        if (!Kind)
        {
            static char Long[32768];
            memset(Long, 'x', sizeof(Long) - 1);
            execl(TARGET, TARGET, Long, NULL);
            _exit(errno == E2BIG ? 0 : 1);
        }
        if (Kind == 1)
        {
            execl("/system/Windows/System32/cmd.exe", "cmd.exe", "/c", "echo", "a&b", NULL);
            _exit(errno == EINVAL ? 0 : 1);
        }
        if (setenv("WSL_INTEROP", "/run/WSL/2_interop", 1))
            _exit(2);
        execl(TARGET, TARGET, "child", NULL);
        _exit(errno == ENOTCONN ? 0 : 1);
    }
    return Pid > 0 && waitpid(Pid, &Status, 0) == Pid && WIFEXITED(Status) && WEXITSTATUS(Status) == 0;
}

static int
Interrupt(int Signal)
{
    int Ready[2], Input[2], Status;
    char Marker;
    pid_t Pid;
    int Ok;
    if (pipe(Ready))
        return 0;
    if (pipe(Input))
    {
        close(Ready[0]);
        close(Ready[1]);
        return 0;
    }
    Pid = fork();
    if (Pid == 0)
    {
        close(Ready[0]);
        close(Input[1]);
        dup2(Ready[1], 1);
        dup2(Input[0], 0);
        close(Ready[1]);
        close(Input[0]);
        execl(TARGET, TARGET, "block", NULL);
        _exit(100 + errno);
    }
    close(Ready[1]);
    close(Input[0]);
    Ok = Pid > 0 && read(Ready[0], &Marker, 1) == 1 && Marker == 'R' && !kill(Pid, Signal);
    close(Ready[0]);
    if (Pid > 0 && !Ok)
        kill(Pid, SIGKILL);
    if (Pid > 0 && waitpid(Pid, &Status, 0) != Pid)
        Ok = 0;
    close(Input[1]);
    return Ok && WIFSIGNALED(Status) && WTERMSIG(Status) == Signal;
}

int
main(int Argc, char **Argv)
{
    int Fds[2], Out[2], Status;
    pid_t Pid;
    ssize_t Count;
    char Buffer[4096];
    char *Args[] = {"alias/with spaces", "child", "", "a b", "x\\\"y", "z\\", NULL};

    if (Argc != 2 && Argc != 3)
        return 2;
    if (Argc == 2 && !strcmp(Argv[1], "joined"))
    {
        const char *Server = getenv("WSL_INTEROP");
        if (!Server || strcmp(Server, "/run/WSL/2_interop"))
            return 33;
        Pid = fork();
        if (Pid == 0)
        {
            if (setenv("WSL_INTEROP", "/run/WSL/1_interop", 1))
                _exit(1);
            execl(TARGET, TARGET, "joined", NULL);
            _exit(errno == ENOTCONN ? 0 : 2);
        }
        if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid || !WIFEXITED(Status) || WEXITSTATUS(Status))
            return 34;
        if (unsetenv("WSL_INTEROP"))
            return 35;
        execlp("lxinterop_apitest.exe", "lxinterop_apitest.exe", "joined", NULL);
        return 36;
    }
    mkdir("/host", 0755);
    if (mount(Argv[1], "/host", "drvfs", 0, NULL) || chdir("/host/host"))
        return 3;
    if (Argc == 3)
    {
        if (!strcmp(Argv[2], "tty") && !isatty(1))
            return 31;
        execl(TARGET, TARGET, Argv[2], NULL);
        return 32;
    }
    if (!getenv("WSL_INTEROP") && getenv("LX_FROM"))
        return Denied(ENOEXEC) ? 12 : 13;
    if (!getenv("WSL_INTEROP") || !getenv("LX_FROM") || strcmp(getenv("LX_FROM"), "host"))
        return 4;
    if (!Control(ENTRY, "0\n") || !Denied(ENOEXEC) || !Control(ENTRY, "1"))
        return 5;
    if (!Control(ENTRY, "-1") || !Denied(ENOEXEC) ||
        !Control("/proc/sys/fs/binfmt_misc/register", ":WSLInterop:M::MZ::/init:P\n"))
        return 6;
    if (!Denied(EPERM))
        return 7;
    if (!Control("/proc/sys/fs/binfmt_misc/status", "0") || !Denied(ENOEXEC) ||
        !Control("/proc/sys/fs/binfmt_misc/status", "1"))
        return 14;
    if (!Command(Argv[1]))
        return 15;
    for (int i = 0; i < 5; i++)
        if (!Restricted(i))
            return 20 + i;
    for (int i = 0; i < 3; i++)
        if (!Invalid(i))
            return 27 + i;
    if (!Interrupt(SIGINT))
        return 25;
    if (!Interrupt(SIGKILL))
        return 26;
    setenv("LX_PATH", "/host/host:/host", 1);
    setenv("WSLENV", "LX_SENT/w:LX_IN/u:LX_PATH/plw", 1);
    setenv("LX_SENT", "yes", 1);
    setenv("LX_PRIVATE", "secret", 1);
    setenv("LX_IN", "no", 1);
    if (pipe(Fds) || pipe(Out))
        return 8;
    Pid = fork();
    if (Pid == 0)
    {
        close(Fds[1]);
        close(Out[0]);
        dup2(Fds[0], 0);
        dup2(Out[1], 1);
        close(Fds[0]);
        close(Out[1]);
        execv(TARGET, Args);
        _exit(100 + errno);
    }
    close(Fds[0]);
    close(Out[1]);
    if (Pid < 0 || write(Fds[1], "hello\n", 6) != 6)
        return 9;
    close(Fds[1]);
    while ((Count = read(Out[0], Buffer, sizeof(Buffer))) > 0)
    {
        if (write(1, Buffer, Count) != Count)
            return 10;
    }
    close(Out[0]);
    if (Count < 0 || waitpid(Pid, &Status, 0) != Pid || !WIFEXITED(Status))
        return 11;
    return WEXITSTATUS(Status);
}
