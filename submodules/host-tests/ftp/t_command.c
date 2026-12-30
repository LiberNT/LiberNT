/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: commands are sent as they are and only when they fit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { failures++; \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static int failures;
static char sent[20000];
static int sent_length, last_reply_eof;
int abrtflag, debug, cout = 1, code, cpend;

static int send_scripted(int s, const char *buffer, int length, int flags)
{
    (void)s; (void)flags;
    memcpy(sent + sent_length, buffer, length);
    sent_length += length;
    sent[sent_length] = 0;
    return length;
}
#define send send_scripted

static void cmdabort(int sig) { (void)sig; }
static int getreply(int expecteof) { last_reply_eof = expecteof; return 2; }

#include "socket.h"
#include "command.h"

int main(void)
{
    char text[3000];

    sent_length = 0;
    CHECK(command("RETR %s", "%s%n%5000d 100%") == 2);
    CHECK(!strcmp(sent, "RETR %s%n%5000d 100%\r\n"));
    CHECK(!last_reply_eof);
    CHECK(command("QUIT") == 2 && last_reply_eof);

    memset(text, 'a', sizeof(text));
    text[2999] = 0;
    sent_length = 0;
    CHECK(command("RETR %s", text) == 0 && code == -1 && !sent_length);
    text[1016] = 0;
    CHECK(command("RETR %s", text) == 2 && sent_length == 1023);
    text[1016] = 'a';
    text[1017] = 0;
    sent_length = 0;
    CHECK(command("RETR %s", text) == 0 && !sent_length);
    CHECK(command("RETR %s", "a\r\nDELE b") == 0 && !sent_length);
    CHECK(command("RETR %s", "a\nb") == 0 && !sent_length);

    memset(text, 'a', sizeof(text));
    text[2999] = 0;
    sent_length = 0;
    fprintfSocket(1, "%s%s%s%s", text, text, text, text);
    CHECK(sent_length == 10008);
    return failures != 0;
}
