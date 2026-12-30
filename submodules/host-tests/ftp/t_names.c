/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: local names for files of the server, and name templates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define register
#define MAXPATHLEN 255
#define _strnicmp strncasecmp

#define CHECK(condition) do { if (!(condition)) { failures++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static int failures;
char mapin[MAXPATHLEN], mapout[MAXPATHLEN];

#include "names.h"

static void test_local_names(void)
{
    static const struct { const char *name, *expected; } names[] =
    {
        { "file.txt", "file.txt" }, { "dir/file", "file" }, { "..\\..\\file", "file" }, { "C:\\dir\\file", "file" },
        { "/etc/file name", "file name" }, { "C:file", "file" }, { "file:stream", "stream" }, { "console.txt", "console.txt" },
        { "com10", "com10" }, { ".profile", ".profile" }, { "a.b.c", "a.b.c" }, { "\xe9t\xe9", "\xe9t\xe9" },
        { "", NULL }, { "dir/", NULL }, { ".", NULL }, { "..", NULL }, { "dir/..", NULL }, { "-", NULL }, { "|calc", NULL },
        { "dir/|calc", NULL }, { "a|b", NULL }, { "a>b", NULL }, { "a?", NULL }, { "a\bb", NULL }, { "file.", NULL }, { "file ", NULL },
        { "con", NULL }, { "NUL.txt", NULL }, { "dir/Com1", NULL }, { "lpt9.x.y", NULL }, { "aux .txt", NULL }, { "CONIN$", NULL },
    };
    const char *result;
    size_t i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        result = localname(names[i].name);
        if (names[i].expected ? !result || strcmp(result, names[i].expected) : result != NULL)
        {
            fprintf(stderr, "%s gave %s\n", names[i].name, result ? result : "nothing");
            failures++;
        }
    }
}

static void test_templates(void)
{
    static const char *const templates[] = { "$0", "$0$0", "$0-$0-$0", "[$0$0,x]", "[$0]$0", "x$1$1" };
    char name[MAXPATHLEN];
    const char *result;
    size_t i;
    int length;

    strcpy(mapin, "$1");
    for (length = 1; length < MAXPATHLEN; length++)
    {
        memset(name, 'n', length);
        name[length] = 0;
        for (i = 0; i < sizeof(templates) / sizeof(templates[0]); i++)
        {
            strcpy(mapout, templates[i]);
            result = domap(name);
            CHECK(strlen(result) < MAXPATHLEN);
        }
    }
    strcpy(mapin, "$1.$2");
    strcpy(mapout, "$2-$1");
    CHECK(!strcmp(domap("one.two"), "two-one"));
    strcpy(mapout, "$0$0");
    CHECK(!strcmp(domap("one.two"), "one.twoone.two"));
}

int main(void)
{
    test_local_names();
    test_templates();
    return failures != 0;
}
