# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A thread that ends while its hook is called
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define APIENTRY
#define FASTCALL
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define TRACE(...) ((void)0)
#define TRACE_CH(...) ((void)0)
#define ERR(...) ((void)0)
#define _SEH2_TRY do
#define _SEH2_EXCEPT(x) while (0); if (0)
#define _SEH2_END
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define MAKELPARAM(a, b) ((a) | (b) << 16)
typedef void VOID, *PVOID, *HHOOK;
typedef int32_t INT, BOOL, LONG;
typedef uint32_t DWORD;
typedef uint8_t BOOLEAN;
typedef intptr_t LRESULT, LPARAM;
typedef uintptr_t WPARAM;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LONG Refs; } ETHREAD, *PETHREAD;
typedef struct { LONG RefCount; } PROCESSINFO, *PPROCESSINFO;
typedef struct { DWORD fsHooks; } DESKTOPINFO;
typedef struct { DESKTOPINFO *pDeskInfo; } DESKTOP, *PDESKTOP;
typedef struct { PVOID phkCurrent; } CLIENTINFO, *PCLIENTINFO;
typedef struct _HOOK *PHOOK;
typedef struct { PETHREAD pEThread; LONG RefCount; PPROCESSINFO ppi; PVOID MessageQueue; PDESKTOP rpdesk; DWORD TIF_flags, fsHooks; LIST_ENTRY aphkStart[20]; PCLIENTINFO pClientInfo; PHOOK sphkCurrent; } THREADINFO, *PTHREADINFO;
typedef struct _HOOK { struct { LONG cLockObj; PTHREADINFO pti; } head; LIST_ENTRY Chain; PHOOK phkNext; PVOID Proc, ihmod, offPfn; BOOL Ansi; int ModuleName; } HOOK;
typedef struct { PVOID obj; } USER_REFERENCE_ENTRY;
typedef struct { int x, y; } POINT;
typedef struct { int message; WPARAM wParam; LPARAM lParam; POINT pt; } MSG;
enum { WH_MINHOOK = -1, WH_JOURNALRECORD = 0, WH_JOURNALPLAYBACK, WH_KEYBOARD, WH_CBT = 5, WH_MOUSE = 7, WH_KEYBOARD_LL = 13, WH_MOUSE_LL, WH_MAXHOOK = 14, TIF_INCLEANUP = 1, TIF_DONTATTACHQUEUE = 2, TIF_DISABLEHOOKS = 4, DLT_HOOK = 1, TAG_HOOK = 1, USERTAG_THREADINFO, TYPE_HOOK = 5, WM_MOUSEMOVE = 0x200, EXCEPTION_EXECUTE_HANDLER = 1 };
#define HOOKID_TO_INDEX(i) ((i) - WH_MINHOOK)
#define HOOKID_TO_FLAG(i) (1 << HOOKID_TO_INDEX(i))
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static void Fault(int s) { Fail("uses a thread that is gone"); }
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))

static THREADINFO *Self;
static ETHREAD Threads[2];
static PROCESSINFO Process;
static HOOK *Hooks[3];
#define PsGetCurrentThreadWin32Thread() Self
#define IntGetActiveDesktop() NULL
#define ISITHOOKED(i) (Self->fsHooks & HOOKID_TO_FLAG(i))
#define IsListEmpty(h) ((h)->Flink == (h))
/* A thread object may only be released while somebody still holds it */
static void Changed(PETHREAD t, int n) { if (t < Threads || t >= Threads + 2 || t->Refs <= 0) Fail("uses a thread that is gone"); t->Refs += n; }
#define ObReferenceObject(t) Changed(t, 1)
#define ObDereferenceObject(t) Changed(t, -1)
static void UserRefObjectCo(PHOOK h, USER_REFERENCE_ENTRY *r) { h->head.cLockObj++; }
static void UserDerefObjectCo(PHOOK h) { h->head.cLockObj--; }
static BOOLEAN UserDomainLockExclusive(int d) { return TRUE; }
static void UserDomainUnlockExclusive(int d, BOOLEAN b) { }
static PHOOK IntGetNextHook(PHOOK h) { return NULL; }
static HHOOK *IntGetGlobalHookHandles(PDESKTOP d, int Id) { HHOOK *p = calloc(3, sizeof(*p)); int i, n = 0; for (i = 0; i < 2; i++) if (Hooks[i]) p[n++] = Hooks[i]; return p; }
static PVOID gHandleTable;
#define UserGetObject(t, h, y) (h)
/* The memory of a thread cannot be used any more once it is freed */
static int Freed;
static void ExFreePoolWithTag(PVOID p, int Tag) { if (Tag == TAG_HOOK) { free(p); return; } Freed++; mprotect(p, getpagesize(), PROT_NONE); }
static void MsqDestroyMessageQueue(PTHREADINFO t) { }
static void MsqCleanupThreadMsgs(PTHREADINFO t) { }
#define IntDereferenceProcessInfo(p) ((void)InterlockedDecrement(&(p)->RefCount))
#define UserGetMouseButtonsState() 0
static struct { POINT ptCursor; } Server, *gpsi = &Server;
static void co_MsqInsertMouseMessage(MSG *m, int a, int b, BOOL c) { }
static int Called, Ends;
static void End(PTHREADINFO t);
static LRESULT Call(PHOOK h) { Called++; if (Ends && h->head.pti != Self) End(h->head.pti); return 7; }
#define co_IntCallHookProc(i, c, w, l, p, m, o, a, n) Call(Hook)
static LRESULT co_IntCallLowLevelHook(PHOOK h, INT c, WPARAM w, LPARAM l) { return Call(h); }
static LRESULT co_HOOK_CallLowLevelChain(PHOOK h, INT c, WPARAM w, LPARAM l) { return Call(h); }
'''

MAIN = r'''
static DESKTOPINFO Info;
static DESKTOP Desktop = {&Info};
static CLIENTINFO Client;
static PTHREADINFO NewThread(int n)
{
    PTHREADINFO t = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    int i;
    if (t == MAP_FAILED) _exit(4);
    Threads[n].Refs = 2; Process.RefCount++;
    t->pEThread = &Threads[n]; t->RefCount = 1; t->ppi = &Process; t->rpdesk = &Desktop; t->pClientInfo = &Client;
    for (i = 0; i < 20; i++) t->aphkStart[i].Flink = t->aphkStart[i].Blink = &t->aphkStart[i];
    return t;
}
static HOOK *NewHook(PTHREADINFO t) { HOOK *h = calloc(1, sizeof(*h)); h->head.pti = t; h->head.cLockObj = 1; return h; }
/* What is left to do when a thread ends */
static void End(PTHREADINFO t) { PETHREAD e = t->pEThread; t->TIF_flags |= TIF_INCLEANUP | TIF_DONTATTACHQUEUE; IntDereferenceThreadInfo(t); Changed(e, -1); }
static PTHREADINFO Other;
static void Setup(int Id, int Local, int Global) { Self = NewThread(0); Other = NewThread(1); if (Local) { HOOK *h = NewHook(Self); LIST_ENTRY *l = &Self->aphkStart[HOOKID_TO_INDEX(Id)]; h->Chain.Flink = h->Chain.Blink = l; l->Flink = l->Blink = &h->Chain; Self->fsHooks = HOOKID_TO_FLAG(Id); } if (Global) Info.fsHooks = HOOKID_TO_FLAG(Id); }
static void Call2(int Id, int Calls) { if (co_HOOK_CallHooks(Id, 0, 0, 0) != 7 || Called != Calls) Fail("does not call the hook"); }
static void Check(int Others) { int i; if (Threads[0].Refs != 2 || Self->RefCount != 1) Fail("keeps the calling thread"); if (Threads[1].Refs != Others) Fail("keeps the thread of the hook, or releases it twice"); if (Freed != !Others) Fail("does not free the thread of the hook"); for (i = 0; i < 2; i++) if (Hooks[i] && Hooks[i]->head.cLockObj != 1) Fail("keeps the hook"); }
static void LocalHook(void) { Setup(WH_CBT, 1, 0); Call2(WH_CBT, 1); Check(2); }
static void OwnHook(void) { Setup(WH_CBT, 0, 1); Hooks[0] = NewHook(Self); Call2(WH_CBT, 1); Check(2); }
static void OwnLowLevel(void) { Setup(WH_MOUSE_LL, 0, 1); Hooks[0] = NewHook(Self); Call2(WH_MOUSE_LL, 1); Check(2); }
static void OtherHook(void) { Setup(WH_CBT, 0, 1); Hooks[0] = NewHook(Other); Call2(WH_CBT, 1); Check(2); }
static void OtherEnds(void) { Setup(WH_CBT, 0, 1); Hooks[0] = NewHook(Other); Ends = 1; Call2(WH_CBT, 1); Check(0); }
static void OtherEndsFirst(void) { Setup(WH_CBT, 0, 1); Hooks[0] = NewHook(Other); Hooks[1] = NewHook(Self); Ends = 1; Call2(WH_CBT, 2); Check(0); }

static int Cases, Failures;
static void Case(const char *Name, void (*Test)(void))
{
    int Result = 0;
    pid_t Child, Ended = -1;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(20); signal(SIGSEGV, Fault); signal(SIGBUS, Fault); Test(); _exit(0); }
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child || (WIFEXITED(Result) && WEXITSTATUS(Result) == 4)) { printf("a case could not run\n"); exit(2); }
    Cases++; Failures += Result != 0;
    printf("%s %s\n", Result ? "FAIL" : "ok  ", Name);
}
int main(void)
{
    Case("a hook of the calling thread only", LocalHook);
    Case("a hook for all threads, set by the calling thread", OwnHook);
    Case("a low level hook of the calling thread", OwnLowLevel);
    Case("a hook of another thread", OtherHook);
    Case("a hook of another thread, which ends meanwhile", OtherEnds);
    Case("the other thread ends and one more hook follows", OtherEndsFirst);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'subsystems/win/win32k/user/ntuser'
hook, main, header = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('hook.c', 'main.c', 'win32.h'))
code = [HEADER, re.search(r'(?m)^#define IntReferenceThreadInfo\(.*?\\\n.*$', header).group(0), re.search(r'(?ms)^VOID UserDeleteW32Thread\(PTHREADINFO\);\n+#define IntDereferenceThreadInfo\(.*?while\(0\)$', header).group(0),
        re.search(r'(?ms)^VOID\s+UserDeleteW32Thread\(PTHREADINFO pti\)\n\{.*?^\}\n', main).group(0), re.search(r'(?ms)^LRESULT\s+APIENTRY\s+co_HOOK_CallHooks\(.*?^\}\n', hook).group(0), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
