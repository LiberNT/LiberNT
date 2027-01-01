/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FTP client: commands are sent as they are and only when they fit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ftphost.h"
#include "base/applications/network/ftp/fake.c"
#include "base/applications/network/ftp/ftp.c"
#include <hostcheck.h>

static char sent[20000];
static int sent_length;
static const char *reply;
char pasv[64];
SOCKET cin = 1, cout = 1;
int debug, code, cpend, verbose, proxflag;

int PASCAL
send(SOCKET s, const char *buffer, int length, int flags)
{
    memcpy(sent + sent_length, buffer, length);
    sent_length += length;
    sent[sent_length] = 0;
    return length;
}

int PASCAL
recv(SOCKET s, char *buffer, int size, int flags)
{
    int length = (int)strlen(reply);

    memcpy(buffer, reply, length);
    reply += length;
    return length;
}

int
main(void)
{
    char text[3000];

    sent_length = 0;
    reply = "250 done\r\n";
    HOST_CHECK(command("RETR %s", "%s%n%5000d 100%") == 2);
    HOST_CHECK(!strcmp(sent, "RETR %s%n%5000d 100%\r\n"));
    reply = "";
    HOST_CHECK(command("QUIT") == 0 && code == 221);

    memset(text, 'a', sizeof(text));
    text[2999] = 0;
    sent_length = 0;
    HOST_CHECK(command("RETR %s", text) == 0 && code == -1 && !sent_length);
    text[1016] = 0;
    reply = "250 done\r\n";
    HOST_CHECK(command("RETR %s", text) == 2 && sent_length == 1023);
    text[1016] = 'a';
    text[1017] = 0;
    sent_length = 0;
    HOST_CHECK(command("RETR %s", text) == 0 && !sent_length);
    HOST_CHECK(command("RETR %s", "a\r\nDELE b") == 0 && !sent_length);
    HOST_CHECK(command("RETR %s", "a\nb") == 0 && !sent_length);

    memset(text, 'a', sizeof(text));
    text[2999] = 0;
    sent_length = 0;
    fprintfSocket(1, "%s%s%s%s", text, text, text, text);
    HOST_CHECK(sent_length == 10008);
    return HOST_CHECK_DONE();
}
