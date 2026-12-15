# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check what the CMI audio driver releases when a subdevice cannot be installed
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#define PAGED_CODE() ((void)0)
#define DBGPRINT(x) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_FAILED ((NTSTATUS)0xC000009A)
typedef int NTSTATUS;
typedef unsigned short *PWCHAR;
typedef void *PVOID, *PDEVICE_OBJECT, *PIRP, *PRESOURCELIST;
typedef const int &REFGUID;
enum POOL_TYPE { NonPagedPool };
static const int IID_IUnknown = 1;

enum Step { NewPort = 1, NewMiniport, InitPort, Register, Query };
static int FailAt, Reached;
static NTSTATUS At(Step s) { Reached = s; return s == FailAt ? STATUS_FAILED : STATUS_SUCCESS; }

struct Object
{
    int References;
    virtual int AddRef() { return ++References; }
    virtual int Release() { return --References; }
    virtual NTSTATUS QueryInterface(REFGUID, PVOID *Out)
    {
        NTSTATUS Status = At(Query);
        if (NT_SUCCESS(Status)) { AddRef(); *Out = this; }
        return Status;
    }
    virtual NTSTATUS Init(PDEVICE_OBJECT, PIRP, Object *Miniport, Object *, PRESOURCELIST);
};
typedef Object *PUNKNOWN, *PPORT, *PMINIPORT;
typedef NTSTATUS (*PFNCREATEINSTANCE)(PUNKNOWN *, REFGUID, PUNKNOWN, POOL_TYPE);
static Object Port, Miniport, *Given;
NTSTATUS Object::Init(PDEVICE_OBJECT, PIRP, Object *m, Object *, PRESOURCELIST) { Given = m; return At(InitPort); }

/* Like the real ones, these leave the pointer alone when they fail */
static NTSTATUS Make(Step s, Object *o, Object **Out)
{
    NTSTATUS Status = At(s);
    if (NT_SUCCESS(Status)) { o->References = 1; *Out = o; }
    return Status;
}
static NTSTATUS PcNewPort(PPORT *Out, REFGUID) { return Make(NewPort, &Port, Out); }
static NTSTATUS PcNewMiniport(PMINIPORT *Out, REFGUID) { return Make(NewMiniport, &Miniport, Out); }
static NTSTATUS Creator(PUNKNOWN *Out, REFGUID, PUNKNOWN, POOL_TYPE) { return Make(NewMiniport, &Miniport, Out); }
static NTSTATUS PcRegisterSubdevice(PDEVICE_OBJECT, PWCHAR, PUNKNOWN) { return At(Register); }
'''

MAIN = r'''
static int Install(int Fail, PFNCREATEINSTANCE Create, bool Ask)
{
    PUNKNOWN Out = NULL;
    FailAt = Fail;
    NTSTATUS Status = InstallSubdevice(NULL, NULL, NULL, 1, 2, Create, NULL, NULL, 3, Ask ? &Out : NULL);
    if (Status != (Fail ? STATUS_FAILED : STATUS_SUCCESS) || Miniport.References) return 0;
    if (Fail && Reached != Fail) return 0;
    if (Fail != NewPort && Fail != NewMiniport && Given != &Miniport) return 0;
    if (!Fail && Ask) return Out == &Port && Port.References == 1;
    return !Out && !Port.References;
}
static int PortCreator(void) { return Install(NewPort, Creator, true); }
static int PortStock(void) { return Install(NewPort, NULL, false); }
static int MiniportCreator(void) { return Install(NewMiniport, Creator, true); }
static int MiniportStock(void) { return Install(NewMiniport, NULL, false); }
static int Start(void) { return Install(InitPort, Creator, true); }
static int Registration(void) { return Install(Register, Creator, true); }
static int Interface(void) { return Install(Query, Creator, true); }
static int Works(void) { return Install(0, Creator, true); }
static int WorksAlone(void) { return Install(0, NULL, false); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    fflush(stdout);
    pid_t Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("no port, own miniport", PortCreator);
    Case("no port, stock miniport", PortStock);
    Case("no miniport, own", MiniportCreator);
    Case("no miniport, stock", MiniportStock);
    Case("port does not start", Start);
    Case("subdevice is not registered", Registration);
    Case("port has no such interface", Interface);
    Case("subdevice with the port handed out", Works);
    Case("subdevice with the port kept", WorksAlone);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

compiler = Path(options.cc)
compiler = shutil.which(str(compiler.with_name(re.sub(r'clang(?!\+)|gcc|^cc', lambda m: {'clang': 'clang++', 'gcc': 'g++', 'cc': 'c++'}[m.group(0)], compiler.name, count=1))))
if not compiler:
    print('skipped: there is no C++ compiler beside ' + options.cc)
    raise SystemExit(77)

source = (options.root / 'drivers/wdm/audio/drivers/CMIDriver/adapter.cpp').read_text(errors='replace').replace('\r\n', '\n')
routine = re.search(r'(?m)^static\nNTSTATUS\nInstallSubdevice\(.*?^\}\n', source, re.S).group(0)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.cpp', Path(temp) / 'test'
    command = [compiler, '-std=gnu++14', '-w', '-o', str(binary), str(path)]
    # A pointer that nothing set must not happen to be zero
    pattern = '-ftrivial-auto-var-init=pattern'
    path.write_text('int main(void) { return 0; }\n')
    if not subprocess.run([*command, pattern, '-Werror'], capture_output=True).returncode:
        command.append(pattern)
    path.write_text(PREFIX + routine + MAIN)
    subprocess.run(command, check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
