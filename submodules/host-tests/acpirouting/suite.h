/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Temporary ACPI suite inputs and captured child processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <err.h>
#include <errno.h>
#include <getopt.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char Work[PATH_MAX];
static char *Compiler = "iasl";

static void
Format(char *Buffer, size_t Size, const char *Pattern, ...)
{
    va_list Args;
    va_start(Args, Pattern);
    int Length = vsnprintf(Buffer, Size, Pattern, Args);
    va_end(Args);
    if (Length < 0 || (size_t)Length >= Size)
        errx(1, "Path or argument too long");
}

static void
Cleanup(void)
{
    DIR *Directory = opendir(Work);
    struct dirent *Entry;

    if (!Directory)
        return;
    while ((Entry = readdir(Directory)))
    {
        if (strcmp(Entry->d_name, ".") && strcmp(Entry->d_name, ".."))
            unlinkat(dirfd(Directory), Entry->d_name, 0);
    }
    closedir(Directory);
    rmdir(Work);
}

static void
Begin(void)
{
    const char *Temp = getenv("TMPDIR");

    Format(Work, sizeof(Work), "%s/acpi.XXXXXX", Temp && *Temp ? Temp : "/tmp");
    if (!mkdtemp(Work))
        err(1, "mkdtemp");
    if (atexit(Cleanup))
        errx(1, "atexit");
}

static FILE *
Open(const char *FileName, const char *Mode)
{
    FILE *File = fopen(FileName, Mode);
    if (!File)
        err(1, "%s", FileName);
    return File;
}

static FILE *
Local(const char *Name, const char *Mode)
{
    char Path[PATH_MAX];

    Format(Path, sizeof(Path), "%s/%s", Work, Name);
    return Open(Path, Mode);
}

static void
Finish(FILE *File)
{
    int Failed = ferror(File);
    if (fclose(File) || Failed)
        err(1, "file I/O");
}

static char *
Contents(FILE *File)
{
    long Length;
    char *Text;

    if (fseek(File, 0, SEEK_END))
        err(1, "seek");
    Length = ftell(File);
    if (Length < 0 || fseek(File, 0, SEEK_SET))
        err(1, "seek");
    Text = calloc((size_t)Length + 1, 1);
    if (!Text || fread(Text, 1, Length, File) != (size_t)Length)
        err(1, "reading file");
    Finish(File);
    return Text;
}

static char *
Rtrim(char *Text)
{
    size_t End = strlen(Text);
    while (End && isspace((unsigned char)Text[End - 1]))
        Text[--End] = 0;
    return Text;
}

static int
Run(char *const Args[], unsigned Timeout, int InWork, char **Output, char **Errors)
{
    FILE *Out = Local("stdout", "w+e"), *Err = Errors ? Local("stderr", "w+e") : Out;
    int Status;
    pid_t Child;

    Child = fork();
    if (Child == -1)
        err(1, "fork");
    if (Child == 0)
    {
        if ((InWork && chdir(Work)) || dup2(fileno(Out), STDOUT_FILENO) < 0 || dup2(fileno(Err), STDERR_FILENO) < 0)
            _exit(126);
        alarm(Timeout);
        execvp(Args[0], Args);
        warn("%s", Args[0]);
        _exit(127);
    }
    while (waitpid(Child, &Status, 0) < 0)
        if (errno != EINTR)
            err(1, "waitpid");
    *Output = Contents(Out);
    if (Errors)
        *Errors = Contents(Err);
    if (WIFSIGNALED(Status))
        return WTERMSIG(Status) == SIGALRM ? -1 : 128 + WTERMSIG(Status);
    return WEXITSTATUS(Status);
}
