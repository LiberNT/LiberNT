# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A client of the account signed in at the console is recognised however it spells the account
# COPYRIGHT:   Copyright 2026 Mahmoud Ahmed <petv11@hotmail.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'base/system/winlogon/remote.c').read_text()


def definition(name):
    index = source.index('\n' + name + '(')
    start = index
    while True:
        line_start = source.rfind('\n', 0, start) + 1
        line = source[line_start:start].strip()
        if line == '' or line.endswith('*/') or line.endswith(';') or line.endswith('}') or line.startswith('#'):
            break
        start = line_start - 1
    start = start + 1 if source[start] == '\n' else start
    depth = 1
    end = source.index('{', index) + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char UCHAR;
typedef int BOOL;
typedef unsigned short WCHAR;
typedef void *PSID;
typedef struct { const WCHAR *UserName; const WCHAR *Domain; } WLSESSION, *PWLSESSION;
typedef struct { WCHAR UserName[514]; WCHAR Domain[256]; } REMOTE_CONSOLE_MESSAGE, *PREMOTE_CONSOLE_MESSAGE;

#define TRUE 1
#define FALSE 0
#define SECURITY_MAX_SID_SIZE 68
#define _In_
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)

static UCHAR SessionAccount[SECURITY_MAX_SID_SIZE];
static UCHAR LookupAccount[SECURITY_MAX_SID_SIZE];
static BOOL SessionAccountKnown, LookupWorks;
static const char *Scenario;

static BOOL GetSessionUserSid(PWLSESSION Session, UCHAR *Sid, unsigned long Size)
{
    (void)Session;
    if (!SessionAccountKnown) return FALSE;
    memcpy(Sid, SessionAccount, Size < SECURITY_MAX_SID_SIZE ? Size : SECURITY_MAX_SID_SIZE);
    return TRUE;
}

static BOOL AccountSid(const WCHAR *User, const WCHAR *Domain, UCHAR *Sid)
{
    (void)User;
    (void)Domain;
    if (!LookupWorks) return FALSE;
    memcpy(Sid, LookupAccount, SECURITY_MAX_SID_SIZE);
    return TRUE;
}

static BOOL EqualSid(PSID First, PSID Second)
{
    return memcmp(First, Second, SECURITY_MAX_SID_SIZE) == 0;
}

static int _wcsicmp(const WCHAR *First, const WCHAR *Second)
{
    for (;; First++, Second++)
    {
        unsigned a = *First, b = *Second;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return a < b ? -1 : 1;
        if (!a) return 0;
    }
}

@implementation@

/* What the session asked before the accounts were compared: the names themselves */
static BOOL NameOnly(PWLSESSION Session, PREMOTE_CONSOLE_MESSAGE Message)
{
    return !Session->UserName || _wcsicmp(Session->UserName, Message->UserName) ||
           (Session->Domain && Message->Domain[0] && _wcsicmp(Session->Domain, Message->Domain));
}

static WCHAR ConsoleUser[64], ConsoleDomain[64];
static WLSESSION Session;
static REMOTE_CONSOLE_MESSAGE Message;

static void Set(WCHAR *Destination, const char *Source, size_t Size)
{
    size_t i;
    for (i = 0; i + 1 < Size && Source[i]; i++) Destination[i] = (WCHAR)Source[i];
    Destination[i] = 0;
}

static void SignedIn(const char *User, const char *Domain)
{
    Set(ConsoleUser, User, 64);
    Set(ConsoleDomain, Domain, 64);
    Session.UserName = ConsoleUser;
    Session.Domain = ConsoleDomain;
}

static void Client(const char *User, const char *Domain)
{
    memset(&Message, 0, sizeof(Message));
    Set(Message.UserName, User, 514);
    Set(Message.Domain, Domain, 256);
}

int main(void)
{
    memset(SessionAccount, 0x11, sizeof(SessionAccount));
    memset(LookupAccount, 0x11, sizeof(LookupAccount));
    SessionAccountKnown = TRUE;
    LookupWorks = TRUE;

    Scenario = "the same name and domain is the same account";
    SignedIn("mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT");
    CHECK(SameAccount(&Session, &Message) == TRUE);

    Scenario = "a client that sends no domain is the account of the session";
    Client("mahmoud", "");
    CHECK(SameAccount(&Session, &Message) == TRUE);

    Scenario = "a client that sends \".\" for the domain is the account of the session";
    Client("mahmoud", ".");
    CHECK(NameOnly(&Session, &Message) == TRUE);
    CHECK(SameAccount(&Session, &Message) == TRUE);

    Scenario = "a client that sends the machine in the domain is the account of the session";
    Client("mahmoud", "libernt");
    CHECK(NameOnly(&Session, &Message) == FALSE);
    CHECK(SameAccount(&Session, &Message) == TRUE);

    Scenario = "a client that names the account as a UPN is the account of the session";
    Client("mahmoud@libernt", "");
    CHECK(NameOnly(&Session, &Message) == TRUE);
    CHECK(SameAccount(&Session, &Message) == TRUE);

    Scenario = "another account is refused";
    memset(LookupAccount, 0x22, sizeof(LookupAccount));
    Client("kaelvar", "LIBERNT");
    CHECK(SameAccount(&Session, &Message) == FALSE);

    Scenario = "a session without a user is refused";
    Session.UserName = NULL;
    CHECK(SameAccount(&Session, &Message) == FALSE);

    Scenario = "an account the client names that cannot be looked up is refused";
    Session.UserName = ConsoleUser;
    Client("kaelvar", "LIBERNT");
    LookupWorks = FALSE;
    CHECK(SameAccount(&Session, &Message) == FALSE);

    Scenario = "a session whose own account cannot be read is refused";
    LookupWorks = TRUE;
    SessionAccountKnown = FALSE;
    Client("mahmoud", ".");
    CHECK(SameAccount(&Session, &Message) == FALSE);

    puts("winlogon.remote_same_account: ok");
    return 0;
}
'''


program = fixture.replace('@implementation@', definition('SameAccount'))
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'same-account.c'
    path.write_text(program)
    binary = pathlib.Path(directory) / 'same-account'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', str(path), '-o', str(binary)],
                   check=True)
    subprocess.run([str(binary)], check=True)
