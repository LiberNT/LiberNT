/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: words and macros of .netrc, and the lines that macros build
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define register
#define MAXPATHLEN 255
#define LINELENGTH 2000

struct macel { char mac_name[9]; char *mac_start; char *mac_end; };
struct cmd { const char *c_name; const char *c_help; char c_bell, c_conn, c_proxy; void (*c_handler)(int, const char **); };

#define CHECK(condition) do { if (!(condition)) { failures++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static int failures;
int code, verbose, bell, connected = 1, proxy, macnum, slrflag, margc;
char line[LINELENGTH + 2], argbuf[LINELENGTH + 2], macbuf[4096];
char *stringbase, *argbase, *altarg, *hostname = "server.test";
const char *margv[LINELENGTH / 2 + 3];
struct macel macros[16];

static int handled, handled_arguments;
static char handled_line[LINELENGTH + 2];
static void handler(int argc, const char **argv)
{
    (void)argv;
    handled++;
    handled_arguments = argc;
    strcpy(handled_line, line);
}
static struct cmd command_entry = { "test", "", 0, 0, 0, handler };
static struct cmd *getcmd(const char *name) { (void)name; return &command_entry; }
static int ftp_gets(char *buffer, int size) { (void)size; *buffer = 0; return 0; }

#include "arguments.h"
#include "macros.h"
#include "netrc.h"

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

    run_macro("get one two");
    CHECK(handled == 1 && handled_arguments == 3 && !strcmp(handled_line, "get one two"));
    memset(body, 'b', sizeof(body));
    body[2999] = 0;
    run_macro(body);
    CHECK(!handled);
    body[1997] = 0;
    run_macro(body);
    CHECK(handled == 1 && strlen(handled_line) == 1997);
    for (i = 0; i < 900; i++)
        strcpy(body + 2 * i, "a ");
    run_macro(body);
    CHECK(handled == 1 && handled_arguments == 900 && !margv[900]);
}

static char *user, *password, *account;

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
    free(user);
    free(password);
    free(account);
    user = password = account = NULL;
    macnum = 0;
    result = ruserpass("server.test", &user, &password, &account);
    unlink(path);
    return result;
}

static void test_netrc(const char *directory)
{
    char text[8000], word[6000];
    int length;

    setenv("HOME", directory, 1);
    CHECK(read_netrc(directory, "machine server.test login me password secret\n") == 0);
    CHECK(user && !strcmp(user, "me") && password && !strcmp(password, "secret"));
    CHECK(read_netrc(directory, "machine server.test password secret login me\n") == 0);
    CHECK(password && !strcmp(password, "secret"));
    CHECK(read_netrc(directory, "machine server.test login me macdef longername1\nget x\n\n") == 0);
    CHECK(macnum == 1 && strlen(macros[0].mac_name) == 8);
    for (length = 98; length <= 5000; length += length < 102 ? 1 : 1633)
    {
        memset(word, 'w', length);
        word[length] = 0;
        sprintf(text, "machine server.test login %s password secret\n", word);
        read_netrc(directory, text);
        CHECK(length < 100 ? user && strlen(user) == (size_t)length : !user);
        sprintf(text, "machine server.test login \"%s\" password secret\n", word);
        read_netrc(directory, text);
        CHECK(length < 100 ? user && strlen(user) == (size_t)length : !user);
    }

    unsetenv("HOME");
    unsetenv("USERPROFILE");
    CHECK(chdir(directory) == 0);
    read_netrc(directory, "machine server.test login me macdef init\n!run\n\n");
    CHECK(!user && !macnum);
    setenv("USERPROFILE", directory, 1);
    read_netrc(directory, "machine server.test login me macdef init\n!run\n\n");
    CHECK(user && macnum == 1);
}

int main(void)
{
    char directory[] = "/tmp/ftpnetrcXXXXXX";

    test_macros();
    CHECK(mkdtemp(directory) != NULL);
    test_netrc(directory);
    CHECK(rmdir(directory) == 0);
    free(user);
    free(password);
    free(account);
    return failures != 0;
}
