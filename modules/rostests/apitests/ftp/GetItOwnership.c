/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ownership regression test for ftp.exe getit case mapping
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#undef trace

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "precomp.h"

int trace;
int hash;
int sendport;
int verbose;
int connected;
int fromatty;
int interactive;
int debug;
int bell;
int doglob;
int proxy;
int proxflag;
int sunique;
int runique;
int mcase;
int ntflag;
int mapflag;
int code;
int crflag;
char pasv[64];
int passivemode;
char *altarg;
char ntin[17];
char ntout[17];
char mapin[MAXPATHLEN];
char mapout[MAXPATHLEN];
char typename[32];
int type;
char structname[32];
int stru;
char formname[32];
int form;
char modename[32];
int mode;
char bytename[32];
int bytesize;
jmp_buf toplevel;
char line[LINELENGTH + 2];
char *stringbase;
char argbuf[LINELENGTH + 2];
char *argbase;
int margc;
const char *margv[LINELENGTH / 2 + 3];
int cpend;
int mflag;
int options;
int macnum;
struct macel macros[16];
char macbuf[4096];
char *globerr;
char home[MAXPATHLEN];
int allbinary;
off_t restart_point;
char reply_string[512];
short portnum;
char *hostname;
int autologin;
SOCKET cout;
int data;

static char CapturedLocal[MAXPATHLEN];
static char CapturedRemote[MAXPATHLEN];
static char CapturedCommand[256];
static int RecvRequestCalls;
static int AcctCommandCalls;
static int LoginContinue;

void recvrequest(const char *cmd, const char *local, const char *remote,
                 const char *mode_arg, int printnames)
{
    (void)cmd;
    (void)mode_arg;
    (void)printnames;
    RecvRequestCalls++;
    strncpy(CapturedLocal, local, sizeof(CapturedLocal) - 1);
    CapturedLocal[sizeof(CapturedLocal) - 1] = '\0';
    strncpy(CapturedRemote, remote, sizeof(CapturedRemote) - 1);
    CapturedRemote[sizeof(CapturedRemote) - 1] = '\0';
}

int command(const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    vsnprintf(CapturedCommand, sizeof(CapturedCommand), fmt, args);
    va_end(args);
    CapturedCommand[sizeof(CapturedCommand) - 1] = '\0';
    if (!strncmp(fmt, "ACCT ", 5))
        AcctCommandCalls++;
    if (LoginContinue && (!strncmp(fmt, "USER ", 5) || !strncmp(fmt, "PASS ", 5)))
        return CONTINUE;
    return COMPLETE;
}

void sendrequest(const char *cmd, const char *local, const char *remote, int printnames)
{
    (void)cmd;
    (void)local;
    (void)remote;
    (void)printnames;
}

char *hookup(const char *host, int port)
{
    (void)host;
    (void)port;
    return NULL;
}

int login(const char *host)
{
    (void)host;
    return 0;
}

int getreply(int expecteof)
{
    (void)expecteof;
    return COMPLETE;
}

char *getpass(const char *prompt)
{
    (void)prompt;
    return (char *)"password";
}

FTP_INPUT_STATUS ftp_gets(char *buffer, int size)
{
    if (size > 0)
        buffer[0] = '\0';
    return FTP_INPUT_LINE;
}

void makeargv(void)
{
    margc = 0;
    margv[0] = NULL;
}

void pswitch(int flag)
{
    (void)flag;
}

char **glob(const char *s)
{
    (void)s;
    return NULL;
}

void blkfree(char **av0)
{
    (void)av0;
}

struct cmd *getcmd(const char *name)
{
    (void)name;
    return NULL;
}

#include "cmds.c"

static void ResetGlobals(void)
{
    memset(CapturedLocal, 0, sizeof(CapturedLocal));
    memset(CapturedRemote, 0, sizeof(CapturedRemote));
    memset(CapturedCommand, 0, sizeof(CapturedCommand));
    RecvRequestCalls = 0;
    AcctCommandCalls = 0;
    LoginContinue = 0;
    line[0] = '\0';
    doglob = 0;
    mcase = 1;
    ntflag = 0;
    mapflag = 0;
    restart_point = 0;
    verbose = 1;
}

START_TEST(GetItOwnership)
{
    const char *Args[4] = { "get", "UPPERCASE.NAME", NULL, NULL };

    ResetGlobals();
    ok(getit(2, Args, 0, "w") == 0, "getit returned failure\n");
    ok(RecvRequestCalls == 1, "receive request count %d\n", RecvRequestCalls);
    ok(strcmp(CapturedRemote, "UPPERCASE.NAME") == 0,
       "remote name is %s\n", CapturedRemote);
    ok(strcmp(CapturedLocal, "uppercase.name") == 0,
       "mapped local name is %s\n", CapturedLocal);
    ok(Args[2] == Args[1],
       "caller argv local pointer changed from %p to %p\n", Args[1], Args[2]);
}

START_TEST(UserAccountOwnership)
{
    const char *Args[5] = { "user", "test-user", "test-password", NULL, NULL };
    char tempPath[MAX_PATH];
    char inputPath[MAX_PATH];
    DWORD pathLength;
    UINT tempName;
    FILE *input;
    FILE *reopened;

    ResetGlobals();
    LoginContinue = 1;
    pathLength = GetTempPathA(MAX_PATH, tempPath);
    ok(pathLength != 0 && pathLength < MAX_PATH,
       "temporary path length %lu\n", pathLength);
    tempName = GetTempFileNameA(tempPath, "ftp", 0, inputPath);
    ok(tempName != 0, "temporary file name status %u\n", tempName);
    input = fopen(inputPath, "wb");
    ok(input != NULL, "temporary input file was not created\n");
    if (input)
    {
        fputs("test-account\n", input);
        fclose(input);
    }
    reopened = freopen(inputPath, "rb", stdin);
    ok(reopened != NULL, "stdin redirection failed\n");
    if (input && reopened)
        user(3, Args);
    if (reopened)
        fclose(reopened);
    DeleteFileA(inputPath);
    ok(AcctCommandCalls == 1, "account command count %d\n", AcctCommandCalls);
    ok(strcmp(CapturedCommand, "ACCT test-account") == 0,
       "account command is %s\n", CapturedCommand);
    ok(Args[3] == NULL,
       "caller argv account pointer changed to %p\n", Args[3]);
}
