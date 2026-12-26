/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: replies of any length, and connections that end inside one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define register
#define IAC 255
#define DONT 254
#define DO 253
#define WONT 252
#define WILL 251
#define SOCKET_ERROR (-1)
#define ERROR 0

#define CHECK(condition) do { results->checks++; if (!(condition)) { results->failures++; \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static struct { int checks, failures; } *results;

char pasv[64], reply_string[BUFSIZ];
int code, cpend, verbose, proxflag, abrtflag, cin = 1, cout = 2;
char *hostname = "server";

static const char *input;
static size_t input_length;
static int input_error, lost, answered;
static char answer[32];

static int recv_scripted(int s, char *buffer, int size, int flags)
{
    int length = input_length < (size_t)size ? (int)input_length : size;

    (void)s; (void)flags;
    if (!length) return input_error ? SOCKET_ERROR : 0;
    memcpy(buffer, input, length);
    input += length;
    input_length -= length;
    return length;
}

#define recv recv_scripted
static int fgetcSocket(int s)
{
#include "fgetcsocket.h"
#undef recv

static void lostpeer(void)
{
    lost++;
}

static void cmdabort(int sig)
{
    (void)sig;
}

static const char *fprintfSocket(int s, const char *format, ...)
{
    va_list args;

    (void)s;
    va_start(args, format);
    answered += vsnprintf(answer, sizeof(answer), format, args);
    va_end(args);
    return NULL;
}

#include "getreply.h"

static int reply(const char *text, size_t length, int error)
{
    input = text;
    input_length = length;
    input_error = error;
    return getreply(0);
}

static void normal(void)
{
    CHECK(reply("220 ready\r\n", 11, 0) == 2);
    CHECK(code == 220 && !lost);
    CHECK(!strcmp(reply_string, "220 ready\r"));
    CHECK(reply("230-first\r\n more\r\n230 done\r\n", 28, 0) == 2);
    CHECK(code == 230 && !lost);
    CHECK(reply("550 no\r\n", 8, 0) == 5);
}

static void passive(void)
{
    static const char with[] = "227 Entering Passive Mode (127,0,0,1,200,13)\r\n";
    static const char without[] = "227 Entering Passive Mode 10,0,0,1,4,5\r\n";
    static const char bare[] = "227 Mode 1,2,3,4,5,6\n";
    static const char lines[] = "227-Entering\r\n227 Passive Mode (192,168,100,200,255,254)\r\n";

    CHECK(reply(with, sizeof(with) - 1, 0) == 2);
    CHECK(!strcmp(pasv, "127,0,0,1,200,13"));
    CHECK(reply(without, sizeof(without) - 1, 0) == 2);
    CHECK(!strcmp(pasv, "10,0,0,1,4,5"));
    CHECK(reply(bare, sizeof(bare) - 1, 0) == 2);
    CHECK(!strcmp(pasv, "1,2,3,4,5,6"));
    CHECK(reply(lines, sizeof(lines) - 1, 0) == 2);
    CHECK(!strcmp(pasv, "192,168,100,200,255,254"));
}

static void passive_length(int digits, int kept)
{
    char *text = malloc(digits + 16);
    int length = sprintf(text, "227 (");

    memset(text + length, '7', digits);
    length += digits;
    length += sprintf(text + length, ")\r\n");
    strcpy(pasv, "1,2,3,4,5,6");
    CHECK(reply(text, length, 0) == 2);
    CHECK(code == 227 && !lost);
    CHECK((int)strlen(pasv) == kept);
    free(text);
}

static void passive63(void) { passive_length(63, 63); }
static void passive64(void) { passive_length(64, 0); }
static void passive5000(void) { passive_length(5000, 0); }

static void passive_lines(void)
{
    char text[4096];
    int i, length = 0;

    for (i = 0; i < 40; i++) length += sprintf(text + length, "227-1,2,3,4,5,6,7,8,9,10,11,12\n");
    length += sprintf(text + length, "227 end\r\n");
    CHECK(reply(text, length, 0) == 2);
    CHECK(code == 227 && !lost);
    CHECK(strlen(pasv) < sizeof(pasv));
}

static void closed(void)
{
    CHECK(reply("220 rea", 7, 0) == 4);
    CHECK(code == 421 && lost == 1);
}

static void failed(void)
{
    CHECK(reply("220 rea", 7, 1) == 4);
    CHECK(code == 421 && lost == 1);
}

static void failed_passive(void)
{
    CHECK(reply("227 (1,2,3", 10, 1) == 4);
    CHECK(code == 421 && lost == 1);
}

static void high_bytes(void)
{
    CHECK(reply("220 \xe9t\xe9\r\n", 9, 0) == 2);
    CHECK(code == 220 && !lost);
    CHECK(reply("\xff\xfb\x01" "220 ready\r\n", 14, 0) == 2);
    CHECK(code == 220 && !lost);
    CHECK(answered == 3 && !memcmp(answer, "\xff\xfe\x01", 3));
}

static void run_case(const char *name, void (*test)(void))
{
    int status, before = results->failures;
    pid_t child;

    fflush(NULL);
    child = fork();
    if (child < 0) abort();
    if (!child)
    {
        alarm(10);
        test();
        fflush(NULL);
        _exit(0);
    }
    if (waitpid(child, &status, 0) != child) abort();
    results->checks++;
    if (!WIFEXITED(status) || WEXITSTATUS(status))
    {
        results->failures++;
        printf("%s: ended abnormally, status 0x%x\n", name, status);
    }
    printf("%s: %s\n", name, results->failures == before ? "ok" : "FAILED");
}

int main(void)
{
    results = mmap(NULL, sizeof(*results), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (results == MAP_FAILED) return 2;
    run_case("ordinary replies", normal);
    run_case("passive replies", passive);
    run_case("63 character address", passive63);
    run_case("64 character address", passive64);
    run_case("5000 character address", passive5000);
    run_case("address across lines", passive_lines);
    run_case("connection closed", closed);
    run_case("connection failed", failed);
    run_case("connection failed in an address", failed_passive);
    run_case("bytes above 127", high_bytes);
    printf("ftp.reply: %d checks, %d failures\n", results->checks, results->failures);
    return results->failures != 0;
}
