/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: words and macros of .netrc, and the lines that macros build
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define main ftp_main
#include "ftphost.h"
#include "base/applications/network/ftp/main.c"
#undef main
#include "base/applications/network/ftp/domacro.c"
#include "base/applications/network/ftp/ruserpass.c"
#include <hostcheck.h>

char *hostname = "server.test";
static int handled, handled_arguments;
static char handled_line[400];
static void handler(int argc, const char **argv)
{
    (void)argv;
    handled++;
    handled_arguments = argc;
    strcpy(handled_line, line);
}
static char long_name[201];
struct cmd cmdtab[] = { { "get", "", 0, 0, 0, handler }, { "append", "", 0, 0, 0, handler }, { long_name, "", 0, 0, 0, handler }, { NULL } };
static void run_macro(const char *body)
{
    static const char *arguments[] = { "$", "init", NULL };

    memset(macbuf, 0, sizeof(macbuf));
    strcpy(macbuf + 1, body);
    strcpy(macros[0].mac_name, "init");
    macros[0].mac_start = macbuf + 1;
    macros[0].mac_end = macbuf + 1 + strlen(body);
    macnum = 1;
    handled = handled_arguments = 0;
    strcpy(line, "$init");
    domacro(2, arguments);
}

static void test_macros(void)
{
    char body[3000];
    int i;

    memset(long_name, 'b', sizeof(long_name) - 1);
    run_macro("get one two");
    HOST_CHECK(handled == 1 && handled_arguments == 3 && !strcmp(handled_line, "get one two"));
    memset(body, 'b', sizeof(body));
    body[2999] = 0;
    run_macro(body);
    HOST_CHECK(!handled);
    body[197] = 0;
    run_macro(body);
    HOST_CHECK(handled == 1 && strlen(handled_line) == 197);
    for (i = 0; i < 95; i++)
        strcpy(body + 2 * i, "a ");
    run_macro(body);
    HOST_CHECK(handled == 1 && handled_arguments == 19 && !margv[19]);
}

static char *name, *password, *extra;

static int read_netrc(const char *directory, const char *text)
{
    char path[300];
    FILE *file;
    int result;

    snprintf(path, sizeof(path), "%s/.netrc", directory);
    file = fopen(path, "w");
    fputs(text, file);
    fclose(file);
    chmod(path, 0600);
    free(name);
    free(password);
    free(extra);
    name = password = extra = NULL;
    macnum = 0;
    result = ruserpass("server.test", &name, &password, &extra);
    unlink(path);
    return result;
}

static void test_netrc(const char *directory)
{
    char text[8000], word[6000];
    int length;

    setenv("HOME", directory, 1);
    HOST_CHECK(read_netrc(directory, "machine server.test login me password secret\n") == 0);
    HOST_CHECK(name && !strcmp(name, "me") && password && !strcmp(password, "secret"));
    HOST_CHECK(read_netrc(directory, "machine server.test password secret login me\n") == 0);
    HOST_CHECK(password && !strcmp(password, "secret"));
    HOST_CHECK(read_netrc(directory, "machine server.test login me macdef longername1\nget x\n\n") == 0);
    HOST_CHECK(macnum == 1 && strlen(macros[0].mac_name) == 8);
    for (length = 98; length <= 5000; length += length < 102 ? 1 : 1633)
    {
        memset(word, 'w', length);
        word[length] = 0;
        sprintf(text, "machine server.test login %s password secret\n", word);
        read_netrc(directory, text);
        HOST_CHECK(length < 100 ? name && strlen(name) == (size_t)length : !name);
        sprintf(text, "machine server.test login \"%s\" password secret\n", word);
        read_netrc(directory, text);
        HOST_CHECK(length < 100 ? name && strlen(name) == (size_t)length : !name);
    }

    unsetenv("HOME");
    unsetenv("USERPROFILE");
    HOST_CHECK(chdir(directory) == 0);
    read_netrc(directory, "machine server.test login me macdef init\n!run\n\n");
    HOST_CHECK(!name && !macnum);
    setenv("USERPROFILE", directory, 1);
    read_netrc(directory, "machine server.test login me macdef init\n!run\n\n");
    HOST_CHECK(name && macnum == 1);
}

int main(void)
{
    char directory[] = "/tmp/ftpnetrcXXXXXX";

    test_macros();
    HOST_CHECK(mkdtemp(directory) != NULL);
    test_netrc(directory);
    HOST_CHECK(rmdir(directory) == 0);
    free(name);
    free(password);
    free(extra);
    return HOST_CHECK_DONE();
}
