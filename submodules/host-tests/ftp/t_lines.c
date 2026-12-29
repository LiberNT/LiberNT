/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: lines of up to 1999 characters, and the commands that copy them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#undef BUFSIZ
#define BUFSIZ 512
#define register
#define MAXPATHLEN 255
#define LINELENGTH 2000
#define PRELIM 1
#define COMPLETE 2

#define CHECK(condition) do { if (!(condition)) { failures++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

typedef enum { FTP_INPUT_LINE, FTP_INPUT_EOF, FTP_INPUT_ERROR, FTP_INPUT_TRUNCATED } FTP_INPUT_STATUS;

static int failures;
int code, verbose, debug, mcase, ntflag, mapflag, slrflag, margc;
long restart_point;
char line[LINELENGTH + 2], argbuf[LINELENGTH + 2], ntin[17], ntout[17], reply_string[512];
char *stringbase, *argbase, *altarg;
const char *margv[LINELENGTH / 2 + 3];
static char sent[4000], received[4000];

static int command(const char *format, const char *text)
{
    snprintf(sent, sizeof(sent), format, text);
    return COMPLETE;
}
static int getreply(int expecteof) { (void)expecteof; return COMPLETE; }
static int globulize(const char **name) { (void)name; return 1; }
static const char *domap(const char *name) { return name; }
static void recvrequest(const char *verb, const char *local, const char *remote, const char *mode, int print)
{
    (void)verb; (void)remote; (void)mode; (void)print;
    strcpy(received, local);
}

#include "arguments.h"
#include "readline.h"
#include "copies.h"

static void input(const char *text)
{
    static char buffer[20000];

    strcpy(buffer, text);
    stdin = fmemopen(buffer, strlen(buffer), "r");
}

static void test_reader(void)
{
    char text[6000];

    memset(text, 'x', sizeof(text));
    strcpy(text + 1999, "\nhelp\n");
    input(text);
    CHECK(readline(line, LINELENGTH) == FTP_INPUT_LINE && strlen(line) == 1999);
    CHECK(readline(line, LINELENGTH) == FTP_INPUT_LINE && !strcmp(line, "help"));
    strcpy(text + 1999, "help\n");
    input(text);
    CHECK(readline(line, LINELENGTH) == FTP_INPUT_TRUNCATED && strlen(line) == 1999);
    CHECK(readline(line, LINELENGTH) == FTP_INPUT_LINE && !strcmp(line, "help"));
    CHECK(readline(line, LINELENGTH) == FTP_INPUT_EOF);

    memset(text, 'x', sizeof(text));
    strcpy(text + 5000, "\nhelp\n");
    input(text);
    CHECK(ftp_gets(line, 512) == FTP_INPUT_TRUNCATED && !*line);
    CHECK(ftp_gets(line, 512) == FTP_INPUT_LINE && !strcmp(line, "help"));
}

static void fill(const char *start, char c, int length)
{
    memset(line, c, sizeof(line));
    memcpy(line, start, strlen(start));
    line[length] = 0;
    makeargv();
}

static void test_copies(void)
{
    fill("quote ", 'a', 1999);
    quote(margc, margv);
    CHECK(strlen(sent) == 1993);
    fill("si ", 'a', 1999);
    site(margc, margv);
    CHECK(strlen(sent) == 2001 && !strncmp(sent, "SITE aaa", 8));

    fill("get ", 'A', 1999);
    mcase = 1;
    getit(margc, margv, 0, "w");
    CHECK(strlen(received) == 1995 && received[0] == 'a' && received[1994] == 'a');
    mcase = 0;
    ntflag = 1;
    strcpy(ntin, "A");
    strcpy(ntout, "b");
    fill("get ", 'A', 1999);
    getit(margc, margv, 0, "w");
    CHECK(strlen(received) == 1995 && received[0] == 'b' && received[1994] == 'b');
    ntflag = 0;
}

static void test_prompts(void)
{
    char text[6000];
    int length;

    memset(text, 'x', sizeof(text));
    strcpy(text + 5000, "\n");
    fill("quote", ' ', 1999);
    input(text);
    *sent = 0;
    quote(margc, margv);
    CHECK(!*sent && code == -1);

    for (length = 1997; length >= 1995; length--) {
        text[length] = 0;
        fill("get", ' ', 3);
        input(text);
        *received = 0;
        getit(margc, margv, 0, "w");
        CHECK(!*received && code == -1);
    }
}

int main(void)
{
    test_reader();
    test_copies();
    test_prompts();
    return failures != 0;
}
