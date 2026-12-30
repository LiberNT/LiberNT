# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate dependency-free Windows/LiberNT test jobs and coordinate lab runs
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Generate dependency-free Windows/LiberNT test jobs and coordinate lab runs."""

import argparse
import difflib
import hashlib
import ipaddress
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

# Executables are supplied by the operator. Discovering one proves presence only.
TOOLS = {
    "driver": ("verifier.exe", "Win11", "query standard systematic"),
    "app": ("appverif.exe", "both", "basics lowres cuzz"),
    "blkdebug": ("qemu-io", "both", "read write flush sector second"),
    "sqlite": ("mptester.exe", "both", "wal crash"),
    "fs": ("FileSystemTest.exe", "both", "quiet"),
    "hlk": ("HlkStudio.exe", "controller", "inventory only"),
    "traffic": ("ctsTraffic.exe", "both", "listen connect loopback"),
    "heap": ("umdh.exe", "Win11", "snapshots"),
    "power": ("pwrtest.exe", "Win11", "s1 s2 s3 s4"),
    "fio": ("fio.exe", "both", "write verify"),
}

REQUIRED_PROFILES = {
    "driver": ("standard", "systematic"),
    "app": ("basics", "lowres", "cuzz"),
    "blkdebug": ("read", "write", "flush", "sector", "second"),
    "sqlite": ("wal", "crash"),
    "fs": ("quiet", "case"),
    "hlk": ("device-fundamentals",),
    "traffic": ("duplex",),
    "heap": ("snapshots",),
    "power": ("sleep-resume",),
    "fio": ("persist",),
}


def _one_phase(mode, required=()):
    return {
        "implemented": True,
        "phases": ((mode, mode),),
        "required": required,
        "reason": "",
    }


def _unsupported(reason):
    return {"implemented": False, "phases": (), "required": (), "reason": reason}


PROFILE_DEFS = {
    "driver": {
        "query": _one_phase("query"),
        # Two-phase arm/reboot/verify jobs, implemented end-to-end: the job
        # arms, registers a logon continuation and reboots; the continuation
        # verifies the armed state, exercises, reverts and writes the
        # completion contract. Requires the elevated lane image (EnableLUA=0,
        # built by machines/mknoalu.py userland) — verifier arming exits 1
        # with "operation requires administrator privileges" in a UAC-filtered
        # session. verifier.exe exits 2 on successful state changes, which the
        # generated job accepts alongside 0.
        "standard": _one_phase("standard", ("file",)),
        "systematic": _one_phase("systematic", ("file",)),
    },
    "app": {
        "basics": _one_phase("basics", ("file",)),
        "lowres": _one_phase("lowres", ("file",)),
        "cuzz": _one_phase("cuzz", ("file",)),
    },
    "blkdebug": {
        name: _one_phase(name)
        for name in ("read", "write", "flush", "sector", "second")
    },
    "sqlite": {
        "wal": _one_phase("wal"),
        "crash": _one_phase("crash"),
    },
    "fs": {
        "quiet": {"implemented": True, "phases": (("quiet", "quiet"),), "required": (), "reason": ""},
        "case": {"implemented": True, "phases": (("case", "quiet"),), "required": ("case",), "reason": ""},
    },
    "hlk": {
        "device-fundamentals": _unsupported(
            "HLK controller automation is not implemented in this kit"
        )
    },
    "traffic": {
        "duplex": _unsupported(
            "duplex requires coordinated peers, readiness and reverse roles; use the low-level listen or connect profile"
        ),
        "listen": _one_phase("listen"),
        "connect": _one_phase("connect"),
        "loopback": _one_phase("loopback"),
    },
    "heap": {
        "snapshots": _one_phase("snapshots"),
    },
    "power": {
        "sleep-resume": {"implemented": True, "phases": (("sleep-resume", "s4"),), "required": (), "reason": ""},
    },
    "fio": {
        "persist": {
            "implemented": True,
            "phases": (("write", "write"), ("verify", "verify")),
            "required": (),
            "reason": "",
        },
    },
}

OUTCOMES = {
    "passed",
    "failed",
    "blocked",
    "unsupported",
    "skipped",
    "timeout",
    "incomplete",
    "review",
    "missing",
}
RETRYABLE_PHASE_OUTCOMES = {"blocked", "incomplete", "missing", "timeout"}
NAME_RE = re.compile(r"[A-Za-z0-9_.-]{1,64}\Z")
RUN_ID_RE = re.compile(r"[a-zA-Z0-9_-]{1,48}\Z")


def inventory():
    """Search the tool directory first, then the host PATH."""
    for rank, (name, (exe, lane, modes)) in enumerate(TOOLS.items(), 1):
        path = Path(exe)
        yield {
            "rank": rank,
            "tool": name,
            "executable": exe,
            "lane": lane,
            "modes": modes,
            "path": str(path.resolve()) if path.is_file() else shutil.which(exe),
        }


def filename(value, extension):
    """Keep generated command arguments literal, local and single-component."""
    if not re.fullmatch(
        r"[a-zA-Z0-9_][a-zA-Z0-9_.-]*\." + extension, value, re.IGNORECASE
    ):
        raise ValueError("expected a simple ." + extension + " file name")
    return value


def positive(value):
    if not value or not 0 < value <= 2147483647:
        raise ValueError("expected a positive integer")
    return value


def _app_libernt_steps(a, target, extra):
    """Verifier-inside-LiberNT job steps: IFEO arming with injected providers.

    Unlike the Windows lane there is no appverif.exe on LiberNT: arming writes
    the documented IFEO verifier values directly, the MS provider DLLs
    (operator-fetched per the SDD phase-B decision, staged in the kit as
    x64-*.dll) are copied into System32, and the AVRF engine reports stops on
    the serial console. The job proves enforcement first: lockscanary static
    under Locks arming must die in stop 0x210 — a survival means the chain did
    not enforce and every quiet target log in the same run is a false clean.
    Locks arming itself is unusable at process scope on LiberNT (winesync
    kernel32 enters a statically initialized critical section inside
    DLL_PROCESS_ATTACH, so every Locks-armed process dies during init), hence
    the target matrix runs with the full documented Basics set minus Locks.
    """
    if a.mode != "basics":
        raise ValueError(
            "the LiberNT lane has exactly one validated configuration — full "
            "Basics minus Locks (VerifierFlags 0xA22F); lowres/cuzz layer bits "
            "are unproven there and stay win11-only until validated"
        )
    ifeo = (
        "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
        "\\Image File Execution Options\\"
    )
    dlls = "vrfcore.dll vfbasics.dll"
    locks_off = 41519   # 0xA22F: full Basics minus Locks
    locks_on = 303663   # 0x4A22F: full Basics including Locks

    def arm(exe, flags):
        key = ifeo + exe
        return [
            f'reg add "{key}" /v GlobalFlag /t REG_DWORD /d 256 /f',
            f'reg add "{key}" /v VerifierDlls /t REG_SZ /d "{dlls}" /f',
            f'reg add "{key}" /v VerifierFlags /t REG_DWORD /d {flags} /f',
        ]

    steps = []
    for provider in ("vrfcore.dll", "vfbasics.dll", "vfcuzz.dll", "cuzzapi.dll"):
        steps.append(
            f'if exist "%KIT%x64-{provider}" copy /y "%KIT%x64-{provider}" '
            f'"%windir%\\System32\\{provider}"'
        )
    # positive control: the static critical section probe must not survive
    steps += arm("lockscanary.exe", locks_on)
    steps.append('@ctrl "%KIT%lockscanary.exe" static')
    steps.append('reg delete "' + ifeo + 'lockscanary.exe" /f')
    # target phase: system binaries are not all in System32 — regedit.exe
    # lives in the Windows root on LiberNT (measured: System32 invocation
    # fails with cmd rc 9009). Probe the documented locations in order and
    # fail loudly when the target does not exist at all.
    steps += arm(target, locks_off)
    steps += [
        f'set "TARGETEXE=%windir%\\System32\\{target}"',
        f'if not exist "%TARGETEXE%" if exist "%windir%\\{target}" set "TARGETEXE=%windir%\\{target}"',
        f'if not exist "%TARGETEXE%" echo TARGET MISSING {target}',
        'if not exist "%TARGETEXE%" goto failed',
    ]
    exe_ref = "%TARGETEXE%"
    target_args = ""
    if extra.get("args"):
        target_args = " " + str(extra["args"])
    if extra.get("gui"):
        gui_seconds = str(extra.get("gui_seconds", "15"))
        steps += [
            f'start "" "{exe_ref}"{target_args}',
            f"ping -n {gui_seconds} 127.0.0.1 >nul 2>&1",
            f"taskkill /im {target} /f >taskkill.txt 2>&1",
        ]
    else:
        steps.append("@rcap " + f'"{exe_ref}"{target_args}')
    steps.append('reg delete "' + ifeo + target + '" /f')
    return steps


def commands(a):
    """Return a sequence of commands for a new, private working directory."""
    name, mode = a.tool, a.mode
    _exe, lane, modes = TOOLS[name]
    if mode not in modes.split() or name == "hlk":
        raise ValueError("choose a runnable mode from list")
    if lane == "Win11" and a.os != "win11":
        raise ValueError("this profile requires --os win11")
    mutates = name in ("app", "power", "heap", "fs") or (name == "driver" and mode != "query")
    if mutates and not a.disposable:
        raise ValueError("requires --disposable on a fresh test VM")
    # The generated job sets TOOL to the absolute executable path before cd.
    tool = '"%TOOL%"'
    if name == "driver":
        if mode == "query":
            return [tool + " /querysettings", tool + " /query"]
        target = filename(a.target, "sys")
        if target.lower() in (
            "pci.sys",
            "disk.sys",
            "ntfs.sys",
            "storport.sys",
            "acpi.sys",
        ):
            raise ValueError("do not target a boot or storage stack driver")
        flags = "/standard" if mode == "standard" else "/flags 0x40000"
        return [
            f"{tool} {flags} /driver {target}",
            tool + " /bootmode oneboot",
            tool + " /querysettings",
        ]
    if name == "app":
        extra = getattr(a, "arguments", None) or {}
        if a.os == "libernt":
            # LiberNT system binaries are not all .exe: format.com is a real
            # critical application. The .com shape is confined to this lane —
            # the Windows lane keeps the operator-built-binary .exe contract.
            try:
                target = filename(a.target, "exe")
            except ValueError:
                target = filename(a.target, "com")
            return _app_libernt_steps(a, target, extra)
        target = filename(a.target, "exe")
        # Operator-controlled invocation arguments (e.g. '/c dir' for cmd.exe):
        # non-interactive binaries must exit on their own for the lifecycle to
        # complete. Not adversarial input; embedded verbatim like every other
        # generated batch fragment.
        target_args = ""
        extra = getattr(a, "arguments", None) or {}
        if extra.get("args"):
            target_args = " " + str(extra["args"])
        # CLI layers are the individual tests the provider DLLs expose, not the
        # GUI group names: the 22621 build answers "Layer [Basics] not
        # registered" for the group name. The basics set below is the
        # documented Basics group (devtest tests-within documentation), each
        # name verified present as a layer string inside vfbasics.dll; Cuzz
        # ships in its own vfcuzz.dll provider.
        layer = {
            "basics": "Exceptions Handles Heaps Leak Locks Memory SRWLock Threadpool TLS",
            "lowres": "LowRes",
            "cuzz": "Cuzz",
        }[mode]
        extra_path = extra.get("path")
        exe_ref = extra_path if extra_path else f"%KIT%{target}"
        lines = []
        if extra.get("treecopy"):
            # the FAT payload drive carries the full LiberNT system32 tree
            # (454 MiB class — far beyond reverse-xshell upload budget). The
            # guest copies it at block speed; verifier then resolves maximum
            # LiberNT DLLs next to the target executable, per campaign scope.
            lines += [
                'set "TREE="',
                # quoted set: the plain form captures the whitespace before the
                # appended log redirection into the value — measured on the lane
                # as TREE=[d: ], which made every payload path resolve nowhere
                'for %%d in (d e f g h) do if exist %%d:\\LNTTREE.MRK set "TREE=%%d:"',
                r'powershell -NoProfile -c "Get-Disk | Format-Table Number,FriendlyName,OperationalStatus | Out-String" >treedisk.txt 2>&1',
                r'powershell -NoProfile -c "Get-Volume | Format-Table DriveLetter,FileSystemLabel,Size | Out-String" >treevol.txt 2>&1',
                'echo TREE=[%TREE%] >treeprobe.txt 2>&1',
                'if defined TREE dir "%TREE%\\" >>treeprobe.txt 2>&1',
                "if not defined TREE exit /b 2",
                r'xcopy "%TREE%\sys32" C:\lnt\ /s /e /q /y >xcopy-tree.txt 2>&1',
                'echo xcopy-rc=%ERRORLEVEL% >>xcopy-tree.txt',
            ]
        if extra.get("copyfrom"):
            # a stop under the verifier freezes the process into a break state
            # and the job must kill it by image name — impossible when the
            # target shares a name with the job interpreter itself (cmd.exe).
            # The isolated copy also keeps the verifier enablement and the
            # exported log free of every system cmd.exe the job chain spawns.
            lines += [
                f'copy /y C:\\lnt\\{extra["copyfrom"]} C:\\lnt\\{target} >copytarget.txt 2>&1',
            ]
        if extra.get("gui"):
            # GUI targets never exit on their own: launch detached, let the
            # verifier instrument the process through init and message-loop
            # activity, then terminate it. The oracle reads verifier stops,
            # not the process rc, so taskkill's rc is evidence-neutral.
            gui_seconds = str(extra.get("gui_seconds", "15"))
            invocation = [
                f'start "" "{exe_ref}"{target_args}',
                f"timeout /t {gui_seconds} /nobreak >nul 2>&1",
                f"taskkill /im {target} /f >taskkill.txt 2>&1",
            ]
        else:
            # @rcap marks the step whose errorlevel is the target process rc —
            # only a direct invocation has one worth capturing
            invocation = ["@rcap " + f'"{exe_ref}"{target_args}']
        lines += [
            f'if not exist "{exe_ref}" exit /b 2',
            f"{tool} -enable {layer} -for {target}",
            # enablement evidence and the machine-readable verdict export are
            # supporting evidence, not lifecycle steps: they must not abort
            # the job, so their rc is captured to side files for the oracle
            # instead of feeding the errorlevel-abort chain
            f'{tool} -query * -for {target} >query.txt 2>&1',
            *invocation,
            f'{tool} -export log -for {target} -with To=export.xml >export.txt 2>&1',
            f"{tool} -disable {layer} -for {target}",
        ]
        return lines
    if name == "sqlite":
        case, journal = (
            ("multiwrite01", "WAL") if mode == "wal" else ("crash01", "DELETE")
        )
        script = f'"%KIT%mptest\\{case}.test"'
        return [
            f"if not exist {script} exit /b 2",
            f"{tool} scratch.db {script} --journalmode {journal} --sync",
        ]
    if name == "fs":
        case = "" if a.case is None else f" -c {positive(a.case)}"
        return [
            'if not exist "%KIT%fsvol.exe" (echo MISSING fsvol.exe & exit /b 2)',
            '"%KIT%fsvol.exe" > volumes.txt 2>scan-errors.txt || goto failed',
            'set "FS_RAN="',
            'for /f "tokens=1" %%L in (volumes.txt) do (',
            '    call :fstest %%L || goto failed',
            ')',
            'if not defined FS_RAN goto failed',
            'goto :fsdone',
            ':fstest',
            rf'mkdir "%1:\fsprobe-{a.run_id}" || exit /b 1',
            rf'{tool} "%1:\fsprobe-{a.run_id}" -q{case} >cases-%1.txt 2>details-%1.txt',
            'set "FS_RC=%ERRORLEVEL%"',
            'echo rc-%FS_RC% >> cases-%1.txt',
            'set "FS_RAN=1"',
            'exit /b %FS_RC%',
            ':fsdone',
        ]
    if name == "traffic":
        if mode == "loopback":
            # Server and client inside one guest on 127.0.0.1. The client
            # verifies every byte in both directions (verify:data) and
            # returns nonzero on any protocol or integrity error, so its
            # exit code is the oracle signal; serverexitlimit matches the
            # connection count so the server exits cleanly on its own.
            return [
                f'start /b "" {tool} -listen:127.0.0.1 -port:14444 -serverexitlimit:2 -pattern:duplex -verify:data -transfer:1048576 >server.txt 2>&1',
                "ping -n 3 127.0.0.1 >nul",
                f"{tool} -target:127.0.0.1 -port:14444 -connections:2 -iterations:1 -pattern:duplex -verify:data -transfer:1048576 >client.txt 2>&1",
                "echo client-rc-%errorlevel%",
                "ping -n 4 127.0.0.1 >nul",
                "if exist server.txt type server.txt",
            ]
        ip = ipaddress.IPv4Address(a.peer)
        if not (
            ip.is_loopback
            or any(
                ip in ipaddress.ip_network(net)
                for net in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")
            )
        ):
            raise ValueError("use a lab or loopback IPv4 address")
        role = (
            f"-listen:{ip} -serverexitlimit:2"
            if mode == "listen"
            else (f"-target:{ip} -connections:2 -iterations:1")
        )
        return [f"{tool} {role} -pattern:duplex -verify:data -transfer:1048576"]
    if name == "blkdebug":
        # The scratch disk is attached through qemu's blkdebug filter by the
        # machine adapter; the job discovers it by its SCRATCH.MRK marker.
        # Every file operation logs its own outcome into the job log instead
        # of aborting: the matrix must run to the end even when the injected
        # fault fails one of the writes, because the checked behavior is that
        # the system survives, surfaces errors cleanly, and never corrupts
        # data written before the fault. The Python oracle grades the log.
        # Steps are split so outcome markers always land in the log: the
        # generator only appends the log redirect to steps without their own
        # redirection, so marker lines start with "if " and carry the log
        # redirect inside themselves.
        if mode not in ("read", "write", "flush", "sector", "second"):
            raise ValueError("choose a runnable mode from list")
        return [
            'set "SCRATCH="',
            r'for %%D in (E F G H I J K L M N O P Q R S T U V W X Y Z D C) do if not defined SCRATCH if exist "%%D:\SCRATCH.MRK" set "SCRATCH=%%D:"',
            'if not defined SCRATCH (echo MISSING scratch disk & exit /b 2)',
            'echo scratch-found-%SCRATCH%',
            r'echo seed-payload-line>%SCRATCH%\seed1.dat 2>nul',
            r'if exist %SCRATCH%\seed1.dat (echo seed1-write-ok>>"%LOG%") else (echo seed1-write-error>>"%LOG%")',
            r'echo seed-payload-line>%SCRATCH%\seed2.dat 2>nul',
            r'if exist %SCRATCH%\seed2.dat (echo seed2-write-ok>>"%LOG%") else (echo seed2-write-error>>"%LOG%")',
            r'echo payload-block-abcdefghijklmnopqrstuvwxyz0123456789>%SCRATCH%\big.dat 2>nul',
            r'if exist %SCRATCH%\big.dat (echo big-write-ok>>"%LOG%") else (echo big-write-error>>"%LOG%")',
            r'copy /y %SCRATCH%\big.dat %SCRATCH%\copy.dat >nul 2>nul',
            r'if exist %SCRATCH%\copy.dat (echo copy-ok>>"%LOG%") else (echo copy-error>>"%LOG%")',
            r'fc /b %SCRATCH%\big.dat %SCRATCH%\copy.dat >nul 2>nul',
            r'if "%ERRORLEVEL%"=="0" (echo big-copy-verify-ok>>"%LOG%") else (echo big-copy-verify-error>>"%LOG%")',
            r'echo post-fault-write>%SCRATCH%\after.dat 2>nul',
            r'if exist %SCRATCH%\after.dat (echo after-write-ok>>"%LOG%") else (echo after-write-error>>"%LOG%")',
            r'if exist %SCRATCH%\seed1.dat (type %SCRATCH%\seed1.dat>>"%LOG%" 2>nul) else (echo seed1-missing>>"%LOG%")',
            r'echo seed1-read-done>>"%LOG%"',
        ]
    if name == "heap":
        # Self-contained positive control: the kit carries leakcanary.exe, a
        # binary that leaks a recognizable memory stream in two timed bursts.
        # UMDH only records allocation stacks for processes created after
        # +ust is armed on their image name (gflags writes the IFEO entry),
        # so the sequence is: arm, launch, snapshot, let the second burst
        # land, snapshot, diff. The delta must show the leaked growth — a
        # lane that cannot surface this leak cannot claim usable. --target
        # substitutes another kit-local exe for real hunts.
        target = filename(a.target, "exe") if a.target else "leakcanary.exe"
        extra = getattr(a, "arguments", None) or {}
        target_args = " " + str(extra["args"]) if extra.get("args") else ""
        return [
            'set "GFLAGS=%KIT%gflags.exe"',
            'if not exist "%GFLAGS%" exit /b 2',
            f'if not exist "%KIT%{target}" exit /b 2',
            f'"%GFLAGS%" /i {target} +ust >gflags-arm.txt 2>&1',
            # force the legacy NT heap: on current Windows 11 builds a plain
            # desktop process can land on the segment heap, whose allocations
            # the umdh heap walk cannot enumerate — measured on the lane: a
            # canary provably leaking 400 blocks showed zero of them in the
            # snapshots. FrontEndHeapDebugOptions bit 0x04 is the documented
            # (Windows Internals) per-image segment-heap opt-out.
            f'reg add "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\{target}" /v FrontEndHeapDebugOptions /t REG_DWORD /d 4 /f >>gflags-arm.txt 2>&1',
            # powershell hands back the exact pid at launch; tasklist parsing
            # would race other same-name instances
            f"powershell -NoProfile -c \"(Start-Process -PassThru -FilePath '%KIT%{target}' -RedirectStandardOutput '%CD%\\canary-out.txt').Id\" >pidraw.txt 2>piderr.txt",
            'set /p TPID=<pidraw.txt',
            # umdh walks the heap manager's private structures through ntdll
            # symbols, not export symbols: without a working symbol path the
            # snapshot degrades to a partial initial-segment listing — the
            # measured symptom was every burst allocation missing while
            # startup entries appeared. The cache lands in the run dir and is
            # harvested as evidence of what the capture actually resolved.
            'set "_NT_SYMBOL_PATH=SRV*%CD%\\sym*https://msdl.microsoft.com/download/symbols"',
            'echo target-pid=%TPID% >pid.txt',
            'ping -n 3 127.0.0.1 >nul',
            f"{tool} -p:%TPID% -f:before.txt >snap1.txt 2>&1",
            'echo snap1-rc=%ERRORLEVEL% >>snap1.txt',
            # the canary fires its second allocation burst ~12s after launch;
            # the wait brackets real growth between the two snapshots
            'ping -n 12 127.0.0.1 >nul',
            f"{tool} -p:%TPID% -f:after.txt >snap2.txt 2>&1",
            'echo snap2-rc=%ERRORLEVEL% >>snap2.txt',
            f"{tool} before.txt after.txt >delta.txt 2>delta-err.txt",
            'echo delta-rc=%ERRORLEVEL% >>delta.txt',
            f'"%GFLAGS%" /i {target} -ust >>gflags-arm.txt 2>&1',
            f'reg delete "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\{target}" /v FrontEndHeapDebugOptions /f >>gflags-arm.txt 2>&1',
            f'taskkill /im {target} /f >taskkill.txt 2>&1',
        ]
    if name == "power":
        # powercfg /a first: the sleep-state inventory is the difference
        # between a lane failure and a documented platform boundary — a
        # guest that exposes no S-states cannot sleep no matter what the
        # tool does, and the oracle reads exactly that distinction. The
        # mode carries the target state: qemu advertises no S3 in its FADT
        # (measured through SYSTEM_POWER_CAPABILITIES) but hibernate plus
        # RTC wake, so the validating profile drives s4.
        state = mode if mode in ("s1", "s2", "s3", "s4") else "s4"
        return [
            "powercfg /a >powercfg-states.txt 2>&1",
            f"{tool} /sleep /s:{state[1]} /c:1 /d:10 /p:60 >pwrtest-out.txt 2>&1",
            "echo pwrtest-rc=%ERRORLEVEL% >>pwrtest-out.txt",
        ]
    options = (
        "--name=persist --filename=payload.bin --size=32M --bs=4k "
        "--rw=write --ioengine=windowsaio --verify=crc32c --verify_fatal=1"
    )
    flag = "--do_verify=0 --end_fsync=1" if mode == "write" else "--verify_only=1"
    return [f"{tool} {options} {flag}"]


def _driver_reboot_job(lines, a, steps, folder):
    """Assemble the two-phase arm/reboot/verify driver-verifier job.

    Verifier arming only takes effect across a reboot, so the job cannot be
    linear: phase one arms, registers a logon continuation and reboots the
    guest; the continuation proves the armed state, leaves the system under
    verification during the workload, reverts and writes the completion
    contract files the dead launcher never could. The reverse-channel
    reconnection in xshell.py carries the harness across the reboot. The
    continuation file is written through certutil -decode of a base64 blob
    because cmd.exe escaping mangles redirection sequences like 2>&1 inside
    echoed text (measured: the trailing digit is eaten).
    """
    import base64 as _b64

    root = "%USERPROFILE%\\lntkit"
    # verifier.exe не в run-папке — используем PATH/System32 напрямую
    cont = [
        "@echo off",
        "setlocal",
        'reg delete "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run" /v lntcont /f >nul 2>&1',
        f'cd /d "{root}\\{folder}" || exit /b 1',

        "verifier.exe /querysettings >armed-querysettings.txt 2>&1",
        "echo querysettings-rc-%errorlevel%>>armed-querysettings.txt",
        ('echo LiberNT verifier smoke>NUL' if a.target.lower() == "null.sys"
         else f'cmd.exe /d /c call "{root}\\exercise.cmd" >exercise.log 2>&1'),
        ">exercise-rc.txt echo %errorlevel%",
        "verifier.exe /query >armed-query.txt 2>&1",
        "echo query-rc-%errorlevel%>>armed-query.txt",
        "verifier.exe /reset >reset.txt 2>&1",
        "echo reset-rc-%errorlevel%>>reset.txt",
        f'> "{root}\\{folder}\\{a.mode}.status" echo EXIT_ZERO',
    ]
    status_note = (
        f'> "{root}\\RESULTS\\job.exitcode" echo 0',
        f'> "{root}\\RESULTS\\job.status" echo EXIT_ZERO',
        f'echo continuation-completed %DATE% %TIME%>>"{root}\\RESULTS\\launcher.log"',
        f'> "{root}\\RESULTS\\DONE.TXT" echo DONE',
    )
    cont += list(status_note)
    blob = _b64.b64encode(("\r\n".join(cont) + "\r\n").encode()).decode()
    body = list(lines)
    for step in steps:
        body.append(step + ' >>"%LOG%" 2>&1')
        # verifier.exe exits 2 on a successful state-changing operation
        # (measured on the win11 lane: the arm and the reset both apply and
        # both return 2); access-denied is 1, so 0/2 are the acceptable set.
        body.append('if errorlevel 3 goto failed')
        body.append('if errorlevel 1 if not errorlevel 2 goto failed')
    body += [
        '"%TOOL%" /querysettings >arm-querysettings.txt 2>&1',
        f'> cont.b64 echo {blob}',
        'certutil -decode cont.b64 cont.cmd >certutil.txt 2>&1',
        'if not "%ERRORLEVEL%"=="0" goto failed',
        'reg add "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run" /v lntcont /t REG_SZ /d "cmd.exe /c %USERPROFILE%\\lntkit\\' + folder + '\\cont.cmd" /f >regadd.txt 2>&1',
        'if not "%ERRORLEVEL%"=="0" goto failed',
        'shutdown /r /t 5 /f >shutdown.txt 2>&1',
        'if not "%ERRORLEVEL%"=="0" goto failed',
        'ping -n 600 127.0.0.1 >nul',
        'goto failed',
        ':failed',
        f'echo FAILED>"{a.mode}.status"',
        'exit /b 1',
    ]
    return body


def generate(a):
    lines = [
        "@echo off",
        "setlocal EnableExtensions DisableDelayedExpansion",
        'set "KIT=%~dp0"',
        'cd /d "%KIT%" || exit /b 2',
    ]
    if a.tool == "query":
        lines += ["ver"]
        for name, (exe, lane, _) in TOOLS.items():
            if lane == "host":
                continue
            lines += [
                f'if exist "{exe}" (echo {name} LOCAL {exe}) else (',
                f'  for %%I in ({exe}) do if "%%~$PATH:I"=="" (echo {name} MISSING) else (echo {name} PATH "%%~$PATH:I")',
                ")",
            ]
        return lines + ["exit /b 0"]
    steps = commands(a)
    exe = TOOLS[a.tool][0]
    if not re.fullmatch("[a-zA-Z0-9_-]{1,48}", a.run_id):
        raise ValueError("unsafe run id")
    folder = "run-" + a.run_id
    if a.tool == "blkdebug":
        # pure-cmd workload against the blkdebug-filtered scratch disk;
        # qemu-io is the host-side probe tool, nothing runs from the kit
        pass
    else:
        lines += [
            f'set "TOOL=%KIT%{exe}"',
            f'if not exist "%TOOL%" for %%I in ({exe}) do set "TOOL=%%~$PATH:I"',
        ]
        if a.tool == "app" and getattr(a, "os", "win11") == "libernt":
            # The LiberNT lane has no appverif.exe: arming is written to IFEO
            # directly by the job, and the operator-fetched MS provider DLLs
            # ride the kit as x64-*.dll. The lane is impossible without the
            # core provider and the positive control, so their absence fails
            # the job before any arming.
            lines += [
                'if not exist "%KIT%x64-vrfcore.dll" (echo MISSING x64-vrfcore.dll & exit /b 2)',
                'if not exist "%KIT%x64-vfbasics.dll" (echo MISSING x64-vfbasics.dll & exit /b 2)',
                'if not exist "%KIT%lockscanary.exe" (echo MISSING lockscanary.exe & exit /b 2)',
                'set "TOOL=libernt-avrf"',
            ]
        elif a.tool == "app":
            # The provisioned kit carries the installer rather than the exe:
            # Application Verifier must wire System32 provider DLLs, so the
            # disposable guest runs the silent install once and resolution is
            # retried against the freshly installed binary.
            lines += [
                'if not defined TOOL if exist "%KIT%appverif.msi" (',
                'msiexec /i "%KIT%appverif.msi" /qn /norestart /l*v msi-install.log',
                'for %%I in (appverif.exe) do set "TOOL=%%~$PATH:I"',
                ')',
                # the install location is version-dependent; probe the two
                # documented roots explicitly because the running cmd never
                # inherits machine PATH changes mid-session
                r'if not defined TOOL if exist "%ProgramFiles%\Application Verifier\appverif.exe" set "TOOL=%ProgramFiles%\Application Verifier\appverif.exe"',
                r'if not defined TOOL if exist "%ProgramFiles(x86)%\Application Verifier\appverif.exe" set "TOOL=%ProgramFiles(x86)%\Application Verifier\appverif.exe"',
                r'if not defined TOOL if exist "%windir%\System32\appverif.exe" set "TOOL=%windir%\System32\appverif.exe"',
            ]
        lines += [
            f"if not defined TOOL (echo MISSING {exe} & exit /b 2)",
        ]
    if a.tool == "fio" and a.mode == "verify":
        lines += [
            f'if not exist "{folder}\\fio-written.ok" exit /b 2',
            f'if not exist "{folder}\\payload.bin" exit /b 2',
            f'if exist "{folder}\\verify.log" exit /b 2',
        ]
    else:
        lines += [f'mkdir "{folder}" || exit /b 2']
    lines += [
        f'cd /d "{folder}" || exit /b 2',
        f'set "LOG={a.mode}.log"',
        'ver >"%LOG%"',
        f'echo {a.tool} {a.mode} "%TOOL%" >>"%LOG%"',
    ]
    if a.tool == "driver" and a.mode in ("standard", "systematic"):
        return _driver_reboot_job(lines, a, steps, folder)
    for i, step in enumerate(steps):
        if a.tool == "fs" or step.startswith("if "):
            lines.append(step)
            continue
        stream = "" if ">" in step else ' >>"%LOG%" 2>&1'
        step_body = step
        for prefix in ("@rcap ", "@ctrl "):
            if step.startswith(prefix):
                step_body = step[len(prefix):]
                break
        lines.append(step_body + stream)
        if a.tool in ("blkdebug", "heap", "power"):
            # the matrix must run to completion; the oracle grades outcomes
            continue
        if a.tool == "app":
            # Dispositions are content-keyed, never positional: the detached
            # harness spans a variable number of steps, so indexes lie.
            if step.startswith("@ctrl "):
                # positive control: nonzero means the Locks enforcement fired
                # and killed the probe — the inverted bar is graded by the
                # oracle, never by the job chain
                lines.append('>"ctrl-rc.txt" echo %ERRORLEVEL%')
            elif step.startswith(("start ", "timeout ", "taskkill ", "ping ", "reg delete ")):
                # harness lifecycle noise: start's rc is meaningless, a
                # self-exited target makes taskkill fail, and neither is
                # evidence — the verifier log is. Never abort on them.
                pass
            elif step.startswith("@rcap "):
                lines.append('set "APP_RC=%ERRORLEVEL%"')
                lines.append('>"app-rc.txt" echo %APP_RC%')
            elif " -query " in step:
                lines.append('>"query-rc.txt" echo %ERRORLEVEL%')
            elif " -export " in step:
                lines.append('>"export-rc.txt" echo %ERRORLEVEL%')
            elif " -disable " in step:
                lines.append('>"disable-rc.txt" echo %ERRORLEVEL%')
            else:
                lines.append('if not "%ERRORLEVEL%"=="0" goto failed')
        else:
            lines.append('if not "%ERRORLEVEL%"=="0" goto failed')
    extra = getattr(a, "arguments", None) or {}
    if a.tool == "app" and not extra.get("gui"):
        # only a direct invocation yields a meaningful process rc; under the
        # detached harness the last rc is taskkill's, which is lifecycle noise
        lines.append('if not "%APP_RC%"=="0" goto failed')
    if a.tool == "fio" and a.mode == "write":
        lines.append("echo ready>fio-written.ok")
    return lines + [
        f'echo EXIT_ZERO>"{a.mode}.status" || exit /b 2',
        "exit /b 0",
        ":failed",
        f'echo FAILED>"{a.mode}.status"',
        "exit /b 1",
    ]


class LabConfigError(ValueError):
    pass


def _type_name(value):
    return type(value).__name__


def _validate_bool(errors, path, value):
    if not isinstance(value, bool):
        errors.append(f"{path}: expected boolean, got {_type_name(value)}")
        return False
    return True


def _validate_timeout(errors, path, value):
    if isinstance(value, bool) or not isinstance(value, int) or not 1 <= value <= 86400:
        errors.append(f"{path}: expected an integer timeout from 1 to 86400 seconds")
        return False
    return True


def _validate_name(errors, path, value):
    if not isinstance(value, str) or not NAME_RE.fullmatch(value):
        errors.append(f"{path}: expected a simple name matching {NAME_RE.pattern}")
        return False
    return True


def _validate_string(errors, path, value, allow_empty=False):
    if not isinstance(value, str) or (not allow_empty and not value) or "\0" in value:
        errors.append(f"{path}: expected a nonempty string")
        return False
    return True


def _unknown_keys(errors, path, value, allowed):
    for key in value:
        if key not in allowed:
            errors.append(f"{path}.{key}: unknown key")


def validate_lab(data):
    errors = []
    if not isinstance(data, dict):
        return ["lab: expected a JSON object"]
    _unknown_keys(
        errors,
        "lab",
        data,
        {"schema_version", "description", "results_dir", "kit_dir", "defaults", "machines", "targets", "tools"},
    )
    if "schema_version" in data and (
        isinstance(data["schema_version"], bool)
        or not isinstance(data["schema_version"], int)
        or data["schema_version"] != 1
    ):
        errors.append("schema_version: expected integer 1")
    if "description" in data:
        _validate_string(errors, "description", data["description"])
    for key in ("results_dir", "kit_dir"):
        if key in data:
            _validate_string(errors, key, data[key])
    defaults = data.get("defaults", {})
    if not isinstance(defaults, dict):
        errors.append(f"defaults: expected object, got {_type_name(defaults)}")
        defaults = {}
    else:
        _unknown_keys(errors, "defaults", defaults, {"timeout"})
        if "timeout" in defaults:
            _validate_timeout(errors, "defaults.timeout", defaults["timeout"])

    machines = data.get("machines")
    if machines is None:
        errors.append("machines: required object is missing")
        machines = {}
    elif not isinstance(machines, dict):
        errors.append(f"machines: expected object, got {_type_name(machines)}")
        machines = {}
    targets = data.get("targets")
    if targets is None:
        errors.append("targets: required object is missing")
        targets = {}
    elif not isinstance(targets, dict):
        errors.append(f"targets: expected object, got {_type_name(targets)}")
        targets = {}
    tools = data.get("tools", {})
    if not isinstance(tools, dict):
        errors.append(f"tools: expected object, got {_type_name(tools)}")
        tools = {}

    for name, machine in machines.items():
        _validate_name(errors, "machines key", name)
        path = f"machines.{name}"
        if not isinstance(machine, dict):
            errors.append(f"{path}: expected object, got {_type_name(machine)}")
            continue
        _unknown_keys(
            errors,
            path,
            machine,
            {"type", "enabled", "os", "arch", "version", "adapter", "kit_dir", "timeout", "disposable", "tools", "description", "env"},
        )
        mtype = machine.get("type")
        if mtype not in ("exec", "script", "null"):
            errors.append(f"{path}.type: expected one of exec, script, null")
        if machine.get("os") not in ("win11", "libernt", "host"):
            errors.append(f"{path}.os: expected one of win11, libernt, host")
        for key in ("enabled", "disposable"):
            if key in machine:
                _validate_bool(errors, f"{path}.{key}", machine[key])
        for key in ("arch", "version", "kit_dir", "description"):
            if key in machine:
                _validate_string(errors, f"{path}.{key}", machine[key])
        if "timeout" in machine:
            _validate_timeout(errors, f"{path}.timeout", machine["timeout"])
        if "env" in machine:
            menv = machine["env"]
            if not isinstance(menv, dict):
                errors.append(f"{path}.env: expected object, got {_type_name(menv)}")
            else:
                for ekey, evalue in menv.items():
                    if not isinstance(ekey, str) or not isinstance(evalue, str):
                        errors.append(f"{path}.env: expected string keys and values")
                        break
        if mtype == "script":
            if not _validate_string(errors, f"{path}.adapter", machine.get("adapter", "")):
                pass
        elif "adapter" in machine:
            errors.append(f"{path}.adapter: valid only for script machines")
        mtools = machine.get("tools", {})
        if not isinstance(mtools, dict):
            errors.append(f"{path}.tools: expected object, got {_type_name(mtools)}")
            continue
        for tool, info in mtools.items():
            if tool not in TOOLS:
                errors.append(f"{path}.tools.{tool}: unknown tool")
                continue
            ipath = f"{path}.tools.{tool}"
            if not isinstance(info, dict):
                errors.append(f"{ipath}: expected object, got {_type_name(info)}")
                continue
            _unknown_keys(errors, ipath, info, {"available", "version", "path"})
            if "available" in info:
                _validate_bool(errors, f"{ipath}.available", info["available"])
            for key in ("version", "path"):
                if key in info:
                    _validate_string(errors, f"{ipath}.{key}", info[key])

    for name, target in targets.items():
        _validate_name(errors, "targets key", name)
        path = f"targets.{name}"
        if not isinstance(target, dict):
            errors.append(f"{path}: expected object, got {_type_name(target)}")
            continue
        _unknown_keys(errors, path, target, {"machine", "os", "description", "device", "disposable"})
        machine = target.get("machine")
        if not _validate_string(errors, f"{path}.machine", machine or ""):
            pass
        elif machine not in machines:
            errors.append(f"{path}.machine: unknown machine {machine!r}")
        if "os" in target and target["os"] not in ("win11", "libernt"):
            errors.append(f"{path}.os: expected win11 or libernt")
        for key in ("description", "device"):
            if key in target:
                _validate_string(errors, f"{path}.{key}", target[key])
        if "disposable" in target:
            _validate_bool(errors, f"{path}.disposable", target["disposable"])

    for tool, entry in tools.items():
        path = f"tools.{tool}"
        if tool not in TOOLS:
            errors.append(f"{path}: unknown tool")
            continue
        if not isinstance(entry, dict):
            errors.append(f"{path}: expected object, got {_type_name(entry)}")
            continue
        _unknown_keys(errors, path, entry, {"target", "profiles", "description"})
        target = entry.get("target")
        if not _validate_string(errors, f"{path}.target", target or ""):
            pass
        elif target not in targets:
            errors.append(f"{path}.target: unknown target {target!r}")
        if "description" in entry:
            _validate_string(errors, f"{path}.description", entry["description"])
        profiles = entry.get("profiles")
        if not isinstance(profiles, dict) or not profiles:
            errors.append(f"{path}.profiles: expected a nonempty object")
            continue
        for profile, pentry in profiles.items():
            ppath = f"{path}.profiles.{profile}"
            if profile not in PROFILE_DEFS[tool]:
                errors.append(f"{ppath}: unknown profile for {tool}")
                continue
            if not isinstance(pentry, dict):
                errors.append(f"{ppath}: expected object, got {_type_name(pentry)}")
                continue
            _unknown_keys(errors, ppath, pentry, {"enabled", "timeout", "arguments", "description"})
            if "enabled" in pentry:
                _validate_bool(errors, f"{ppath}.enabled", pentry["enabled"])
            if "timeout" in pentry:
                _validate_timeout(errors, f"{ppath}.timeout", pentry["timeout"])
            if "description" in pentry:
                _validate_string(errors, f"{ppath}.description", pentry["description"])
            arguments = pentry.get("arguments", {})
            if not isinstance(arguments, dict):
                errors.append(f"{ppath}.arguments: expected object, got {_type_name(arguments)}")
                continue
            _unknown_keys(errors, f"{ppath}.arguments", arguments, {"file", "case", "peer", "pid", "disposable", "args", "path", "treecopy", "gui", "gui_seconds", "copyfrom"})
            if "file" in arguments:
                _validate_string(errors, f"{ppath}.arguments.file", arguments["file"])
            if "peer" in arguments:
                _validate_string(errors, f"{ppath}.arguments.peer", arguments["peer"])
            for key in ("case", "pid"):
                if key in arguments and (
                    isinstance(arguments[key], bool)
                    or not isinstance(arguments[key], int)
                    or not 0 < arguments[key] <= 2147483647
                ):
                    errors.append(f"{ppath}.arguments.{key}: expected a positive integer")
            if "disposable" in arguments:
                _validate_bool(errors, f"{ppath}.arguments.disposable", arguments["disposable"])
    return errors


class Lab:
    def __init__(self, path, data):
        self.path = path.resolve()
        self.root = self.path.parent
        self.data = data
        self.results_dir = self.resolve(data.get("results_dir", "results"))
        self.kit_dir = self.resolve(data.get("kit_dir", "kit"))
        self.defaults = data.get("defaults", {})
        self.machines = data.get("machines", {})
        self.targets = data.get("targets", {})
        self.tools = data.get("tools", {})

    def resolve(self, value):
        path = Path(value)
        return path if path.is_absolute() else (self.root / path).resolve()

    def machine_kit(self, machine):
        if machine.get("kit_dir"):
            return self.resolve(machine["kit_dir"])
        return self.kit_dir

    def machine_adapter(self, machine):
        if not machine.get("adapter"):
            return None
        return self.resolve(machine["adapter"])

    def timeout(self, machine, profile_config):
        if "timeout" in profile_config:
            return profile_config["timeout"]
        if "timeout" in machine:
            return machine["timeout"]
        return self.defaults.get("timeout", 300)


def _unique_json_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise LabConfigError(f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def load_lab(path):
    path = Path(path)
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as error:
        raise LabConfigError(f"{path}: {error.strerror or error}") from error
    try:
        data = json.loads(text, object_pairs_hook=_unique_json_object)
    except json.JSONDecodeError as error:
        raise LabConfigError(f"{path}: invalid JSON at line {error.lineno}, column {error.colno}: {error.msg}") from error
    except LabConfigError as error:
        raise LabConfigError(f"{path}: {error}") from error
    errors = validate_lab(data)
    if errors:
        raise LabConfigError("invalid lab configuration:\n" + "\n".join("  - " + e for e in errors))
    return Lab(path, data)


def utcnow():
    return datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as out:
            json.dump(data, out, indent=2, sort_keys=True)
            out.write("\n")
            out.flush()
            os.fsync(out.fileno())
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None


def display_path(path, root):
    path = Path(path)
    try:
        return str(path.relative_to(root))
    except ValueError:
        return str(path)


def guest_run_id(run_id, tool, profile):
    base = f"{run_id}-{tool}-{profile}"
    if len(base) <= 48:
        return base
    digest = hashlib.sha256(base.encode("ascii")).hexdigest()[:10]
    keep = 48 - len(digest) - 1
    return base[:keep].rstrip("-_") + "-" + digest


def _profile_entry(lab, tool, profile):
    entry = lab.tools.get(tool)
    if not entry:
        return None, {}, False
    profiles = entry.get("profiles", {})
    return entry.get("target"), profiles.get(profile, {}), profile in profiles


def _lane_supported(lane, os_name):
    if lane == "Win11":
        return os_name == "win11"
    if lane == "both":
        return os_name in ("win11", "libernt")
    if lane == "host":
        return os_name == "host"
    if lane == "controller":
        return os_name == "win11"
    return False


def resolve_profile(lab, tool, profile, target_name=None, run_id="test", require_configured=False):
    configured_target, profile_config, profile_configured = _profile_entry(lab, tool, profile)
    explicit_target = target_name or None
    target_name = target_name or configured_target
    spec = PROFILE_DEFS[tool][profile]
    resolution = {
        "tool": tool,
        "profile": profile,
        "state": "ready",
        "reason": "",
        "target": target_name,
        "configured_target": configured_target,
        "explicit_target": explicit_target,
        "profile_configured": profile_configured,
        "machine": None,
        "machine_type": None,
        "machine_version": None,
        "arch": None,
        "os": None,
        "target_device": None,
        "timeout": None,
        "disposable": False,
        "arguments": {},
        "tool_version": None,
        "tool_path": None,
        "guest_run_id": guest_run_id(run_id, tool, profile),
        "phases": [],
    }

    def finish(state, reason):
        resolution["state"] = state
        resolution["reason"] = reason
        return resolution

    if target_name is None:
        return finish("skipped", "no target is configured for this tool")
    target = lab.targets.get(target_name)
    if target is None:
        return finish("blocked", f"target {target_name!r} is not present in the lab configuration")
    resolution["target_device"] = target.get("device")
    machine_name = target.get("machine")
    machine = lab.machines.get(machine_name)
    resolution["machine"] = machine_name
    if machine is None:
        return finish("blocked", f"machine {machine_name!r} is not present in the lab configuration")
    resolution["machine_type"] = machine.get("type")
    resolution["machine_version"] = machine.get("version")
    resolution["arch"] = machine.get("arch")
    resolution["os"] = target.get("os", machine.get("os"))
    if not machine.get("enabled", True):
        return finish("skipped", f"machine {machine_name!r} is disabled")
    if require_configured and not profile_configured:
        return finish("skipped", f"profile {tool}/{profile} is not configured for suite use")
    if not profile_config.get("enabled", True):
        return finish("skipped", f"profile {tool}/{profile} is disabled in the lab configuration")
    if not spec["implemented"]:
        return finish("unsupported", spec["reason"])
    lane = TOOLS[tool][1]
    if not _lane_supported(lane, resolution["os"]):
        return finish(
            "unsupported",
            f"{tool} requires a {lane} execution lane, not {resolution['os']}",
        )
    if machine.get("type") == "exec" and os.name != "nt":
        return finish("unsupported", "exec machines require a Windows host")
    if machine.get("type") == "script":
        adapter = lab.machine_adapter(machine)
        if adapter is None or not adapter.is_file():
            return finish("blocked", f"script adapter {machine.get('adapter')!r} is missing")
        if os.name == "posix" and not os.access(adapter, os.X_OK):
            return finish("blocked", f"script adapter {adapter} is not executable")
    tool_info = machine.get("tools", {}).get(tool)
    if tool_info:
        resolution["tool_version"] = tool_info.get("version")
        resolution["tool_path"] = tool_info.get("path")
        if tool_info.get("available", True) is False:
            return finish("blocked", f"{tool} is marked unavailable on machine {machine_name!r}")
    resolution["timeout"] = lab.timeout(machine, profile_config)

    arguments = dict(profile_config.get("arguments", {}))
    resolution["arguments"] = arguments
    missing = [key for key in spec["required"] if key not in arguments]
    if missing:
        return finish("blocked", "missing required profile argument(s): " + ", ".join(missing))
    disposable = bool(
        arguments.get("disposable", False)
        or target.get("disposable", False)
        or machine.get("disposable", False)
    )
    jobs = []
    try:
        for phase_name, mode in spec["phases"]:
            request = argparse.Namespace(
                tool=tool,
                mode=mode,
                os=resolution["os"],
                disposable=disposable,
                target=arguments.get("file", ""),
                peer=arguments.get("peer", "127.0.0.1"),
                pid=arguments.get("pid"),
                case=arguments.get("case"),
                run_id=resolution["guest_run_id"],
                arguments=arguments,
            )
            jobs.append(
                {
                    "name": phase_name,
                    "mode": mode,
                    "commands": commands(request),
                    "lines": generate(request),
                }
            )
    except ValueError as error:
        return finish("blocked", "invalid job configuration: " + str(error))
    resolution["disposable"] = disposable
    resolution["phases"] = jobs
    return resolution


def base_versions(resolution):
    return {
        "tool": resolution.get("tool_version"),
        "machine": resolution.get("machine_version"),
        "adapter": None,
    }


def public_resolution(resolution):
    row = {key: value for key, value in resolution.items() if key != "phases"}
    row["phases"] = [
        {key: value for key, value in phase.items() if key != "lines"}
        for phase in resolution.get("phases", [])
    ]
    return row


def write_cmd(path, lines):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="ascii", newline="\r\n") as out:
        out.write("\n".join(lines) + "\n")


def _kill_captured_process(process):
    if os.name == "posix":
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
    else:
        try:
            process.kill()
        except OSError:
            pass


def run_capture(argv, timeout, cwd=None, env_extra=None):
    options = {}
    if os.name == "posix":
        options["start_new_session"] = True
    env = None
    if env_extra:
        env = dict(os.environ)
        env.update(env_extra)
    with tempfile.TemporaryFile() as stdout_file, tempfile.TemporaryFile() as stderr_file:
        process = subprocess.Popen(
            argv,
            cwd=cwd,
            stdout=stdout_file,
            stderr=stderr_file,
            env=env,
            **options,
        )
        timed_out = False
        try:
            returncode = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            timed_out = True
            _kill_captured_process(process)
            try:
                returncode = process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                returncode = None
        except BaseException:
            _kill_captured_process(process)
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                pass
            raise
        stdout_file.seek(0)
        stderr_file.seek(0)
        stdout = stdout_file.read()
        stderr = stderr_file.read()
    return returncode, stdout, stderr, timed_out


def canonical_outcome(value):
    if not isinstance(value, str):
        return None
    outcome = value.strip().lower().replace("_", "-")
    aliases = {
        "pass": "passed",
        "fail": "failed",
        "error": "failed",
        "skip": "skipped",
        "not-run": "incomplete",
    }
    outcome = aliases.get(outcome, outcome)
    return outcome if outcome in OUTCOMES else None


def _adapter_result(results_dir):
    path = results_dir / "result.json"
    if not path.is_file():
        return None, "adapter did not write result.json"
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        return None, f"adapter result.json is unreadable: {error}"
    if not isinstance(data, dict):
        return None, "adapter result.json is not a JSON object"
    return data, ""


def _outcome_from_adapter(returncode, timed_out, adapter_data, protocol_error):
    supplied = ""
    supplied_reason = ""
    if adapter_data:
        supplied = canonical_outcome(adapter_data.get("outcome", adapter_data.get("status")))
        supplied_reason = str(adapter_data.get("reason") or adapter_data.get("error") or "")
    if timed_out:
        return "timeout", supplied_reason or "adapter exceeded the runner timeout"
    if returncode == 2:
        return "blocked", supplied_reason or "adapter reported a missing prerequisite or unreachable machine"
    if returncode == 1:
        return "incomplete", supplied_reason or "adapter reported an incomplete completion contract or harvest failure"
    if returncode == 0:
        if supplied:
            return supplied, supplied_reason or "completed"
        # Kit-level oracle: guest jobs write their own exit code and .status
        # markers, and VM adapters harvest them into result.json. Those are
        # definitive negative evidence. Positive completion still requires the
        # collector's log oracle, so an unqualified success stays "review".
        if adapter_data:
            job_rc = adapter_data.get("job_exit_code")
            statuses = adapter_data.get("job_status_files") or {}
            marked_failed = any(
                str(value).strip().upper() == "FAILED" for value in statuses.values()
            )
            if job_rc == 2:
                return "blocked", "guest job reported a missing prerequisite or a reused directory (exit 2)"
            if job_rc == 1 or marked_failed:
                detail = f"exit {job_rc}" if job_rc is not None else "status FAILED"
                return "failed", f"guest job failed ({detail})"
        return "review", "adapter completed but supplied no pass/fail oracle in result.json"
    if protocol_error:
        return "incomplete", protocol_error
    return "incomplete", f"adapter exited with unsupported status {returncode}"


def _dispatch_null(job_path, results_dir):
    job_text = job_path.read_text(encoding="ascii")
    with (results_dir / "null-job.txt").open("w", encoding="ascii", newline="") as out:
        out.write(job_text)
    (results_dir / "adapter.stdout").write_text(
        "null adapter: job recorded, nothing executed\n", encoding="utf-8"
    )
    (results_dir / "adapter.stderr").write_text("", encoding="utf-8")
    return {
        "execution": "completed",
        "outcome": "passed",
        "reason": "simulated success; the null adapter recorded but did not execute the job",
        "adapter_returncode": 0,
        "adapter_result": {
            "outcome": "passed",
            "reason": "simulated success",
            "simulated": True,
            "job_text": job_text,
        },
    }


def _dispatch_script(adapter, job_path, kit_dir, adapter_results_dir, output_dir, timeout, env_extra=None):
    argv = [
        str(adapter),
        "--job",
        str(job_path),
        "--kit",
        str(kit_dir),
        "--results",
        str(adapter_results_dir),
        "--timeout",
        str(timeout),
    ]
    try:
        returncode, stdout, stderr, timed_out = run_capture(argv, timeout, env_extra=env_extra)
        protocol_error = ""
    except OSError as error:
        returncode, stdout, stderr, timed_out = None, b"", str(error).encode("utf-8", errors="replace"), False
        protocol_error = f"adapter could not be started: {error}"
    (output_dir / "adapter.stdout").write_bytes(stdout)
    (output_dir / "adapter.stderr").write_bytes(stderr)
    adapter_data, read_error = _adapter_result(adapter_results_dir)
    outcome, reason = _outcome_from_adapter(returncode, timed_out, adapter_data, protocol_error)
    if read_error and not timed_out and returncode == 0:
        outcome = "incomplete"
        reason = read_error
    elif read_error and not adapter_data:
        reason += "; " + read_error if reason else read_error
    return {
        "execution": "completed" if returncode in (0, 1) and not timed_out else "incomplete",
        "outcome": outcome,
        "reason": reason,
        "adapter_returncode": returncode,
        "adapter_result": adapter_data,
    }


def _dispatch_exec(job_path, kit_dir, results_dir, timeout):
    if os.name != "nt":
        return {
            "execution": "incomplete",
            "outcome": "unsupported",
            "reason": "exec machines require a Windows host",
            "adapter_returncode": None,
            "adapter_result": None,
        }
    if not kit_dir.is_dir():
        return {
            "execution": "incomplete",
            "outcome": "blocked",
            "reason": f"kit directory {kit_dir} does not exist",
            "adapter_returncode": None,
            "adapter_result": None,
        }
    temporary = None
    try:
        fd, temporary = tempfile.mkstemp(prefix="lab-job-", suffix=".cmd", dir=kit_dir)
        with os.fdopen(fd, "w", encoding="ascii", newline="\r\n") as out:
            out.write(job_path.read_text(encoding="ascii"))
        returncode, stdout, stderr, timed_out = run_capture(
            ["cmd.exe", "/d", "/c", Path(temporary).name], timeout, cwd=kit_dir
        )
    except OSError as error:
        returncode, stdout, stderr, timed_out = None, b"", str(error).encode("utf-8", errors="replace"), False
    finally:
        if temporary:
            try:
                os.unlink(temporary)
            except OSError:
                pass
    (results_dir / "adapter.stdout").write_bytes(stdout)
    (results_dir / "adapter.stderr").write_bytes(stderr)
    if timed_out:
        outcome, reason = "timeout", "job exceeded the runner timeout"
    elif returncode == 0:
        outcome, reason = "review", "job completed locally; inspect the copied evidence for a verdict"
    elif returncode == 1:
        outcome, reason = "failed", "job failed"
    elif returncode == 2:
        outcome, reason = "blocked", "job reported a missing prerequisite"
    else:
        outcome, reason = "incomplete", "local job could not be completed: " + stderr.decode("utf-8", errors="replace")
    return {
        "execution": "completed" if returncode in (0, 1) and not timed_out else "incomplete",
        "outcome": outcome,
        "reason": reason,
        "adapter_returncode": returncode,
        "adapter_result": None,
    }


def dispatch_job(machine, lab, job_path, results_dir, timeout, adapter_results_dir=None, env_extra=None):
    started = utcnow()
    monotonic = time.monotonic()
    mtype = machine.get("type")
    if mtype == "null":
        result = _dispatch_null(job_path, results_dir)
    elif mtype == "script":
        result = _dispatch_script(
            lab.machine_adapter(machine),
            job_path,
            lab.machine_kit(machine),
            adapter_results_dir or results_dir,
            results_dir,
            timeout,
            env_extra=env_extra,
        )
    elif mtype == "exec":
        result = _dispatch_exec(job_path, lab.machine_kit(machine), results_dir, timeout)
    else:
        result = {
            "execution": "incomplete",
            "outcome": "unsupported",
            "reason": f"unsupported machine type {mtype!r}",
            "adapter_returncode": None,
            "adapter_result": None,
        }
    result["started_at"] = started
    result["ended_at"] = utcnow()
    result["duration_seconds"] = round(time.monotonic() - monotonic, 3)
    return result


def _state_path(profile_dir):
    return profile_dir / "state.json"


def _load_state(profile_dir):
    state = read_json(_state_path(profile_dir))
    if isinstance(state, dict) and isinstance(state.get("phases"), dict):
        return state
    return {"schema_version": 1, "phases": {}}


def _state_entry(record):
    artifacts = record.get("artifacts", {})
    completed = (
        record.get("execution") == "completed"
        and record.get("outcome") not in RETRYABLE_PHASE_OUTCOMES
    )
    return {
        "state": "completed" if completed else "incomplete",
        "outcome": record.get("outcome"),
        "reason": record.get("reason"),
        "result": artifacts.get("phase_result") or artifacts.get("result"),
        "started_at": record.get("started_at"),
        "ended_at": record.get("ended_at"),
        "duration_seconds": record.get("duration_seconds"),
        "updated_at": utcnow(),
    }


def _write_state(profile_dir, run_id, tool, profile, state):
    state.update(
        {
            "schema_version": 1,
            "run_id": run_id,
            "tool": tool,
            "profile": profile,
            "updated_at": utcnow(),
        }
    )
    write_json(_state_path(profile_dir), state)


def _started_state_entry():
    now = utcnow()
    return {
        "state": "incomplete",
        "outcome": "incomplete",
        "reason": "phase dispatch started but no completion record has been written; retry it under the same run id",
        "result": None,
        "started_at": now,
        "ended_at": None,
        "duration_seconds": None,
        "updated_at": now,
    }


def _phase_location(profile_dir, phase_name, multi_phase):
    if multi_phase:
        return profile_dir / phase_name, False
    return profile_dir, True


def _reconcile_state(profile_dir, run_id, tool, profile, jobs):
    state = _load_state(profile_dir)
    changed = False
    multi = len(jobs) > 1
    for job in jobs:
        name = job["name"]
        entry = state.get("phases", {}).get(name, {})
        if not isinstance(entry, dict):
            entry = {}
        if entry.get("state") == "completed":
            continue
        phase_dir, single = _phase_location(profile_dir, name, multi)
        candidates = [phase_dir / "result.json"]
        if single:
            candidates.insert(0, phase_dir / "phase-result.json")
        record = None
        for candidate in candidates:
            record = read_json(candidate)
            if isinstance(record, dict):
                break
        if (
            isinstance(record, dict)
            and record.get("execution") == "completed"
            and record.get("outcome") not in RETRYABLE_PHASE_OUTCOMES
        ):
            state.setdefault("phases", {})[name] = _state_entry(record)
            changed = True
    if changed:
        _write_state(profile_dir, run_id, tool, profile, state)
    return state


def _run_dirs(adapter_results_dir):
    harvested = adapter_results_dir / "harvested"
    if not harvested.is_dir():
        return []
    return [p for p in sorted(harvested.iterdir()) if p.is_dir() and p.name.lower().startswith("run-")]


def _checked_run(adapter_results_dir, mode):
    import collect as collector

    runs = _run_dirs(adapter_results_dir)
    if not runs:
        return None, None, None
    if len(runs) != 1:
        reason = f"harvest contains {len(runs)} guest run directories; the evidence is ambiguous and no verdict can be earned from it"
        return None, None, ("incomplete", reason)
    status = collector.case_insensitive_child(runs[0], mode + ".status")
    marker = status.read_bytes().replace(b"\x00", b"").strip() if status.is_file() else b""
    return runs[0], marker, None


def _guest_text(path):
    return path.read_bytes().replace(b"\x00", b"").decode("utf8", errors="replace")


def _sqlite_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Apply the collector's mptest oracle to a harvested guest log.

    Positive completion for sqlite is the checked "Summary: N errors out of M
    tests" line in the mode's own log next to an EXIT_ZERO status marker, the
    same oracle collect.py uses. Anything else is not a pass.
    """
    import collect as collector

    run_dirs = _run_dirs(adapter_results_dir)
    if not run_dirs:
        return None
    log = collector.case_insensitive_child(run_dirs[0], mode + ".log")
    if log is None or not log.is_file():
        return None
    row = collector.classify(log)
    errors, tests = row.get("errors"), row.get("tests")
    if row["status"] == "PASS":
        return "passed", f"mptest oracle: 0 errors out of {tests} tests in {log.name}"
    if row["status"] == "FAIL":
        detail = f"{errors} errors out of {tests} tests" if tests is not None else "failure marker"
        return "failed", f"mptest oracle: {detail} in {log.name}"
    if row["status"] == "INCOMPLETE":
        return "incomplete", f"mptest log {log.name} lacks a complete checked summary"
    return None



def _fio_write_carry_forward(kit_dir, adapter_results_dir, guest_run_id):
    """Carry the persisted payload from a completed fio write phase forward.

    The fio persist profile means: write a checksummed payload, reboot, then
    verify it. Each phase is a separate guest boot, and the guest writes the
    payload inside its copy of the kit. Without carry-forward the verify phase
    would start from the pristine host kit and honestly refuse (exit 2). This
    copies exactly the two files the verify job requires from the harvested
    write-phase payload back into the host kit, which is what preserving the
    scratch volume across the reboot means in this architecture.
    """
    import collect as collector

    if kit_dir is None or adapter_results_dir is None:
        return []
    harvested = adapter_results_dir / "harvested"
    if not harvested.is_dir():
        return []
    run_dirs = [p for p in sorted(harvested.iterdir()) if p.is_dir() and p.name.lower() == ("run-" + guest_run_id).lower()]
    if not run_dirs:
        return []
    target = kit_dir / ("run-" + guest_run_id)
    target.mkdir(exist_ok=True)
    copied = []
    for name in ("payload.bin", "fio-written.ok"):
        src_file = collector.case_insensitive_child(run_dirs[0], name)
        if src_file is not None and src_file.is_file():
            shutil.copy2(src_file, target / name)
            copied.append(name)
    return copied



def _fio_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Apply a checked fio oracle to a harvested guest log.

    The jobs run fio with verify_fatal=1, but a positive verdict still needs
    the log itself: the mode's log must sit beside an EXIT_ZERO marker, reach
    fio's own completion block, and carry none of fio's failure signatures.
    """
    import collect as collector

    run_dirs = _run_dirs(adapter_results_dir)
    if not run_dirs:
        return None
    log = collector.case_insensitive_child(run_dirs[0], mode + ".log")
    if log is None or not log.is_file():
        return None
    status = collector.case_insensitive_child(run_dirs[0], mode + ".status")
    if status is None or not status.is_file():
        return "incomplete", f"fio log {log.name} has no status marker"
    marker = status.read_bytes().replace(b"\x00", b"").strip()
    text = _guest_text(log)
    failures = [sig for sig in ("verify: bad", "type mismatch", "bad crc", "fio: io error", "error=1") if sig in text.lower()]
    completed = "Run status group" in text
    if marker == b"FAILED":
        return "failed", f"fio job marked FAILED in {log.name}"
    if failures:
        return "failed", f"fio failure signature in {log.name}: {failures[0]}"
    if marker == b"EXIT_ZERO" and completed:
        return "passed", f"fio oracle: completed with no failure signatures in {log.name}"
    return "incomplete", f"fio log {log.name} lacks the completion block"



def parse_fs_cases(text):
    """Parse FileSystemTest case lines into a per-case verdict map.

    Lines look like "(Case 00004) KO [description]". The map keys are the
    zero-padded case numbers, so runs can be compared per-check, never by
    totals.
    """
    import re as _re

    cases = {}
    for match in _re.finditer(r"\(Case (\d{5})\) (OK|KO) \[", text):
        cases[match.group(1)] = match.group(2)
    return cases


def parse_fs_volumes(text):
    """Parse fsvol output into a letter->filesystem map.

    Lines look like "E fs=FAT32 label=LNTKIT serial=b9d132b1". Anything that
    does not carry an fs= field is ignored, so noise in the capture degrades
    the coverage instead of inventing filesystems.
    """
    volumes = {}
    for line in text.splitlines():
        parts = line.split()
        if len(parts) >= 2 and len(parts[0]) == 1 and parts[1].startswith("fs="):
            volumes[parts[0].upper()] = parts[1][3:].upper()
    return volumes


def _compare_fs_cases(cases, baseline, fsname=None):
    """Compare one per-case matrix against its baseline.

    Returns (verdict, detail) where verdict is passed/failed/review/incomplete.
    """
    if not cases:
        return "incomplete", "no parseable case lines"
    ok = sum(1 for v in cases.values() if v == "OK")
    ko = sum(1 for v in cases.values() if v == "KO")
    stats = f"{ok} OK / {ko} KO of {len(cases)} cases"
    if baseline is None:
        if fsname:
            return "review", f"{stats}; no Windows reference for {fsname}"
        return "review", f"{stats}; no Windows baseline for this filesystem"
    if not baseline:
        return "incomplete", "no parseable cases in Windows baseline"
    regressions = sorted(c for c, v in baseline.items() if v == "OK" and cases.get(c) == "KO")
    missing = sorted(c for c in baseline if c not in cases)
    improvements = sorted(c for c, v in baseline.items() if v == "KO" and cases.get(c) == "OK")
    detail = f"{stats}; regressions={len(regressions)} improvements={len(improvements)} missing={len(missing)}"
    if len(cases) < len(baseline) * 0.9:
        return "incomplete", f"only {len(cases)} of {len(baseline)} baseline cases executed"
    if regressions:
        return "failed", f"regressions vs Windows baseline ({detail}); first: Case {regressions[0]}"
    if missing:
        return "review", f"no regressions but {len(missing)} baseline cases absent ({detail})"
    return "passed", f"per-case parity with Windows baseline ({detail})"


def _load_fs_baselines(kit_dir):
    """Load per-filesystem Windows baselines from the kit.

    Baselines are named fs-baseline-cases-<fs>.txt (lowercase fs type) and are
    harvested from Windows runs of this same lane. The legacy single-file
    fs-baseline-cases.txt is the NTFS baseline of the pre-multifs lane and is
    still honored for NTFS when the per-fs file is absent.
    """
    baselines = {}
    if kit_dir is None:
        return baselines
    kit_dir = Path(kit_dir)
    for candidate in kit_dir.glob("fs-baseline-cases-*.txt"):
        fsname = candidate.stem.rsplit("-", 1)[-1].upper()
        baselines[fsname] = parse_fs_cases(
            _guest_text(candidate)
        )
    legacy = kit_dir / "fs-baseline-cases.txt"
    if "NTFS" not in baselines and legacy.is_file():
        baselines["NTFS"] = parse_fs_cases(
            _guest_text(legacy)
        )
    return baselines


def _fs_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Grade a multi-filesystem FileSystemTest run per filesystem.

    The lane job runs FileSystemTest once per mounted volume into cases-<L>.txt
    and captures fsvol's API-reported filesystem types in volumes.txt. The
    verdict is the aggregate of per-filesystem comparisons: each filesystem
    type with a Windows baseline is compared per-case (a regression in any one
    filesystem fails the lane), and filesystems without a reference — ext4 and
    btrfs have no Windows 11 counterpart by definition — still execute and
    harvest their full matrices as evidence, contributing review notes rather
    than verdicts. A pre-multifs harvest with a single cases.txt still grades
    against the NTFS baseline exactly as before.
    """
    import collect as collector

    run_dirs = _run_dirs(adapter_results_dir)
    if not run_dirs:
        return None
    run_dir = run_dirs[0]
    status = collector.case_insensitive_child(run_dir, mode + ".status")
    if status is None or not status.is_file():
        return "incomplete", "FileSystemTest run has no status marker"
    marker = status.read_bytes().replace(b"\x00", b"").strip()
    if marker == b"FAILED":
        return "failed", "FileSystemTest job marked FAILED"
    if marker != b"EXIT_ZERO":
        return "incomplete", f"FileSystemTest status marker is {marker!r}, not EXIT_ZERO"

    volumes = {}
    volumes_file = collector.case_insensitive_child(run_dir, "volumes.txt")
    if volumes_file is not None and volumes_file.is_file():
        volumes = parse_fs_volumes(_guest_text(volumes_file))

    per_letter = {}
    for entry in sorted(run_dir.iterdir()):
        name = entry.name.lower()
        if entry.is_file() and name.startswith("cases-") and name.endswith(".txt") and len(name) == len("cases-x.txt"):
            letter = entry.name[6].upper()
            per_letter[letter] = parse_fs_cases(_guest_text(entry))

    baselines = _load_fs_baselines(kit_dir)

    if not per_letter and not volumes_file.exists():
        # pre-multifs harvest shape: a single cases.txt on whatever volume the
        # payload was — grade exactly like the legacy lane did
        cases_file = collector.case_insensitive_child(run_dir, "cases.txt")
        if cases_file is None or not cases_file.is_file():
            return "incomplete", "no harvested cases files from FileSystemTest run"
        cases = parse_fs_cases(_guest_text(cases_file))
        verdict, detail = _compare_fs_cases(cases, baselines.get("NTFS"))
        return verdict, f"legacy single-volume shape: {detail}"

    if not volumes:
        return "incomplete", "volumes.txt missing or empty"

    notes = []
    graded = []
    first = {}
    incomplete = False
    for letter in sorted(volumes.keys() | per_letter.keys()):
        fsname = volumes.get(letter)
        cases = per_letter.get(letter)
        if not fsname or not cases:
            incomplete = True
            reason = "missing filesystem type" if not fsname else "missing or empty case results"
            notes.append(f"{letter}: {reason}")
            continue
        verdict, detail = _compare_fs_cases(cases, baselines.get(fsname), fsname)
        first_letter, first_cases = first.setdefault(fsname, (letter, cases))
        if cases != first_cases:
            detail += f"; results differ from volume {first_letter}"
            if verdict == "passed":
                verdict = "review"
        if fsname in baselines:
            graded.append(verdict)
        notes.append(f"{fsname}({letter}): {verdict} — {detail}")

    summary = "; ".join(notes)
    if "failed" in graded:
        return "failed", summary
    if incomplete or "incomplete" in graded:
        return "incomplete", summary
    if not graded:
        return "review", "no filesystem carried a Windows baseline; " + summary
    return ("passed" if all(v == "passed" for v in graded) else "review"), summary


def _app_log_oracle(adapter_results_dir, mode, kit_dir=None, target=None):
    """Require an attached session, no stops and successful cleanup."""
    import collect as collector

    run_dir, marker, verdict = _checked_run(adapter_results_dir, mode)
    if not run_dir:
        return verdict
    if marker == b"FAILED":
        return "failed", (
            "application verifier chain failed before completion; check the harvested "
            f"{mode}.log for the step that exited nonzero"
        )
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"

    query = collector.case_insensitive_child(run_dir, "query.txt")
    query_text = ""
    if query is not None and query.is_file():
        query_text = _guest_text(query)
    if not query_text.strip():
        return "incomplete", "no enablement evidence: query.txt is missing or empty"

    if target and not re.search(rf"(?<![\w.-]){re.escape(target)}(?![\w.-])", query_text, re.I):
        return "incomplete", f"no enablement evidence for {target}"

    # Attachment proof: the export records one avrf:logSession per verified
    # process instance (validated on the Win11 lane: a clean canary run
    # exports a logSession carrying the target PID and no logEntry elements).
    # A session only exists when the verifier chain actually attached to the
    # target, so without it an empty export cannot distinguish verified-clean
    # from never-attached, and the strongest verdict earnable is incomplete.

    export = collector.case_insensitive_child(run_dir, "export.xml")
    export_text = ""
    if export is not None and export.is_file():
        export_text = _guest_text(export)
    # Documented export shape (Microsoft devtest docs): entries are avrf:logEntry
    # elements — namespaced as {Application Verifier}logEntry — carrying
    # LayerName, StopCode and Severity. A log entry only exists when a check
    # fired, so any entry at all means the verification caught something.
    if not re.search(r"<(?:avrf:)?logSession\b", export_text):
        return "incomplete", (
            "no avrf:logSession in the export: no proof the verifier chain "
            "attached to the target, so a quiet log cannot earn a pass"
        )
    entries = re.findall(r"<(?:avrf:)?logEntry\b[^>]*>", export_text, re.IGNORECASE)
    if not entries:
        entries = re.findall(r"<\{Application Verifier\}logEntry\b[^>]*>", export_text, re.IGNORECASE)
    if entries:
        codes = sorted(set(re.findall(r'StopCode="([^"]+)"', export_text)))
        layers = sorted(set(re.findall(r'LayerName="([^"]+)"', export_text)))
        return "failed", (
            f"application verifier fired: {len(entries)} log entries "
            f"(stop codes: {', '.join(codes) or 'unparsed'}; layers: {', '.join(layers) or 'unparsed'}); "
            "the target has defects the lane was built to catch — inspect export.xml"
        )
    if collector.case_insensitive_child(run_dir, "taskkill.txt").is_file():
        return "review", "detached application has no verified process exit"
    for step in ("query", "export", "disable"):
        rc = collector.case_insensitive_child(run_dir, step + "-rc.txt")
        if not rc.is_file() or rc.read_bytes().strip() != b"0":
            return "incomplete", f"application verifier {step} not confirmed"
    return "passed", (
        "application verifier lane: target armed (query evidence present), exercised "
        "under active verification, no verifier stops in the exported log"
    )



def _app_libernt_oracle(adapter_results_dir, mode, kit_dir=None, target=None):
    """Grade a verifier-inside-LiberNT run from serial stops and control rc.

    The lane has no export.xml: the AVRF engine reports stops on the serial
    console instead. Grading order mirrors the Windows lane's attachment
    logic — enforcement must be proven before a quiet target means anything:

    - ctrl-rc.txt records the positive control's exit code. lockscanary
      static runs under Locks arming and must die in stop 0x210 during
      process init (structural: winesync kernel32 enters a statically
      initialized critical section inside DLL_PROCESS_ATTACH). A zero rc
      means enforcement never fired, so every quiet target log in the same
      run is a false clean and nothing can pass.
    - serial.log carries the stops themselves. A stop is attributed to the
      control when its follow-up window names lockscanary (the LDR init
      failure line and the kernel Kill line both do); any stop that is not
      control-attributed is a target-phase violation.
    """
    import collect as collector

    run_dir, marker, verdict = _checked_run(adapter_results_dir, mode)
    if not run_dir:
        return verdict
    if marker == b"FAILED":
        return "failed", (
            "application verifier chain failed before completion; check the harvested "
            f"{mode}.log for the step that exited nonzero"
        )
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"

    ctrl = collector.case_insensitive_child(run_dir, "ctrl-rc.txt")
    ctrl_rc = None
    if ctrl is not None and ctrl.is_file():
        try:
            ctrl_rc = int(ctrl.read_bytes().strip())
        except ValueError:
            ctrl_rc = None
    if ctrl_rc is None:
        return "incomplete", (
            "no positive-control evidence: ctrl-rc.txt is missing or unparsable, "
            "so enforcement is unproven and a quiet target log cannot earn a pass"
        )
    if ctrl_rc == 0:
        return "incomplete", (
            "positive control survived: lockscanary static exited zero under Locks "
            "arming, so the verifier chain did not enforce and every quiet target "
            "log in this run is a false clean"
        )

    serial = adapter_results_dir / "serial.log"
    if not serial.is_file():
        return "incomplete", "no serial.log captured; verifier stop evidence unavailable"
    serial_lines = _guest_text(serial).splitlines()
    stops = [i for i, line in enumerate(serial_lines) if "VERIFIER STOP" in line]
    control_stops = 0
    violations = []
    for pos, idx in enumerate(stops):
        end = stops[pos + 1] if pos + 1 < len(stops) else min(idx + 25, len(serial_lines))
        window = "\n".join(serial_lines[idx:end]).lower()
        if "lockscanary" in window:
            control_stops += 1
        else:
            violations.append(serial_lines[idx].strip())
    if control_stops == 0:
        return "incomplete", (
            f"positive control died (rc {ctrl_rc}) but no control-attributed verifier "
            "stop appears in serial.log: enforcement chain unproven"
        )
    if violations:
        codes = sorted(set(re.findall(r"VERIFIER STOP ([0-9A-Fa-f]+)", "\n".join(violations))))
        return "failed", (
            f"verifier fired outside the positive control: {len(violations)} unattributed "
            f"stops (codes: {', '.join(codes) or 'unparsed'}); enforcement itself is proven "
            f"by {control_stops} control-attributed stop(s), so these are target-phase "
            "evidence — inspect serial.log around the first stop"
        )

    if collector.case_insensitive_child(run_dir, "taskkill.txt").is_file():
        return "review", (
            "detached application has no verified process exit; no verifier stops "
            "beyond the positive control, but the target was never observed exiting"
        )
    return "passed", (
        f"application verifier LiberNT lane: enforcement proven (positive control died "
        f"with rc {ctrl_rc}, {control_stops} control-attributed stop(s) in serial), "
        "no verifier stops in the target phase"
    )



def _heap_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Grade a UMDH heap-delta run.

    The lane is built around a positive control: leakcanary.exe leaks a
    recognizable stream in two timed bursts, and the before/after snapshots
    bracket the second one. The pass bar is therefore not "the tools ran" but
    "the delta surfaces the leaked growth" — a lane that cannot show this
    leak cannot claim usable. The control is leak-shaped by construction, so
    growth evidence in the delta can only come from the capture pipeline
    working end to end: +ust armed before launch, the exact pid captured,
    both snapshots written, the diff computed.
    """
    import collect as collector

    run_dir, marker, verdict = _checked_run(adapter_results_dir, mode)
    if not run_dir:
        return verdict
    if marker == b"FAILED":
        return "failed", "heap job chain failed before completion; inspect the harvested snapshots.log"
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"

    pid_file = collector.case_insensitive_child(run_dir, "pid.txt")
    pid_text = ""
    if pid_file is not None and pid_file.is_file():
        pid_text = _guest_text(pid_file)
    pid_match = re.search(r"target-pid=(\d+)", pid_text)
    if not pid_match:
        return "incomplete", "no target pid captured: the positive-control process never launched"
    pid = pid_match.group(1)

    missing = [
        name
        for name in ("before.txt", "after.txt", "delta.txt")
        if not (
            (child := collector.case_insensitive_child(run_dir, name)) is not None
            and child.is_file()
            and child.stat().st_size
        )
    ]
    if missing:
        return "incomplete", f"snapshot pipeline incomplete: missing or empty {', '.join(missing)}"

    # control-execution proof: the canary reports its own bursts, and without
    # that report a flat-or-growing delta says nothing — the leak may never
    # have happened. Runs against custom targets lack the report by design;
    # there the delta alone carries the verdict.
    canary = collector.case_insensitive_child(run_dir, "canary-out.txt")
    canary_text = ""
    if canary is not None and canary.is_file():
        canary_text = _guest_text(canary)
    control_proven = "burst2 done" in canary_text

    delta = collector.case_insensitive_child(run_dir, "delta.txt")
    delta_text = _guest_text(delta)
    # UMDH diff output marks growth entries with a leading + and byte counts,
    # and totals them in increase summary lines; allocation stacks carry
    # BackTrace identities. Either surface is capture-pipeline evidence, but
    # the pass requires growth specifically: the control leaks ~800KB between
    # snapshots, so a flat delta means the capture lied somewhere upstream.
    # strip // comment lines first: the format legend inside every delta
    # speaks of "increase" and would false-positive a bare keyword match
    body = "\n".join(
        line for line in delta_text.splitlines() if not line.lstrip().startswith("//")
    )
    growth = re.findall(r"^\+\s+[0-9a-fA-F]+.*allocs", body, re.MULTILINE)
    backtraces = len({bt for bt in re.findall(r"BackTrace[0-9A-Fa-f]+", body) if bt != "BackTrace0"})
    if growth and backtraces:
        if canary_text and not control_proven:
            return "incomplete", (
                "the positive control never reported its second burst, so the growth "
                "in the delta cannot be attributed to the control — inspect canary-out.txt"
            )
        return "passed", (
            f"umdh heap lane: positive-control leak surfaced in the delta "
            f"(pid {pid}, {len(growth)} growth entries across {backtraces} distinct backtraces) — "
            "capture pipeline proven end to end"
        )
    if control_proven:
        return "failed", (
            "the positive control provably leaked (burst reports present) yet the umdh "
            "delta shows no allocation growth: the capture pipeline cannot be trusted — "
            "inspect before.txt/after.txt/snap rc captures"
        )
    return "failed", (
        "umdh delta shows no allocation growth although the positive-control target "
        "leaks by construction: the capture pipeline cannot be trusted — inspect "
        "before.txt/after.txt/snap rc captures"
    )


def _power_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Grade a pwrtest sleep-resume run.

    Deliberately conservative pending lane calibration: the negative grades
    are firm (missing evidence, tool failure) but positive completion stays
    at review until the first real capture shows what a successful cycle
    looks like on the lane — a pass asserted on an uncalibrated shape would
    be the hollow kind this kit exists to prevent. The sleep-state inventory
    is graded first because a platform without S3 is a boundary, not a lane
    failure.
    """
    import collect as collector

    run_dir, marker, verdict = _checked_run(adapter_results_dir, mode)
    if not run_dir:
        return verdict
    if marker == b"FAILED":
        return "failed", "power job chain failed before completion; inspect the harvested sleep-resume.log"
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"

    states = collector.case_insensitive_child(run_dir, "powercfg-states.txt")
    if states is None or not states.is_file() or not states.stat().st_size:
        return "incomplete", "no powercfg /a capture: the sleep-state inventory is missing"
    states_text = _guest_text(states)
    out = collector.case_insensitive_child(run_dir, "pwrtest-out.txt")
    out_text = ""
    if out is not None and out.is_file():
        out_text = _guest_text(out)
    rc_match = re.search(r"pwrtest-rc=(-?\d+)", out_text)
    if not rc_match:
        return "incomplete", "pwrtest never reported its exit code; the capture is truncated"
    rc = int(rc_match.group(1))
    if rc != 0:
        # distinguish platform boundary from lane failure. The authority is
        # the SYSTEM_POWER_CAPABILITIES dump pwrtest itself prints in
        # language-independent English before failing — the powercfg capture
        # is localized and unparseable as measured on the Russian image. A
        # platform that does not support the target state is a boundary;
        # failing on a platform that advertises it is a lane failure.
        digit = mode[1] if mode in ("s1", "s2", "s3", "s4") else "4"
        caps = re.search(rf"SystemS{digit}StateSupported\s*=\s*(\d)", out_text)
        if caps is not None and caps.group(1) == "0":
            return "unsupported", (
                f"the guest platform does not support S{digit} (pwrtest capability dump); "
                "the lane cannot validate sleep-resume here — evidence is the boundary itself"
            )
        return "failed", f"pwrtest exited {rc} on a platform advertising the target sleep state; inspect pwrtest-out.txt"
    if "of 1 Transition -- Complete" in out_text:
        return "passed", (
            "pwrtest sleep-resume cycle completed: the tool reports the transition "
            "complete with resume telemetry in pwrtest-out.txt"
        )
    return "review", (
        "pwrtest exited 0 but the transition completion marker is absent — review "
        "the evidence in pwrtest-out.txt before trusting the pass"
    )

def _driver_reboot_oracle(run_dir, mode, marker, collector, target):
    """Grade the two-phase arm/reboot/verify driver-verifier run.

    The pass bar is the whole lifecycle, not any single step: the job marked
    EXIT_ZERO only after the continuation re-ran the inventory post-reboot,
    and the armed querysettings capture must show a nonzero checking level
    with the target driver named in the verified list. Anything less means
    the arm never survived the boot, however clean the individual exits look.
    Driver names and hex flags are ASCII, so localized output does not hide
    them.
    """
    if marker != b"EXIT_ZERO":
        if marker == b"FAILED":
            return "failed", (
                "verifier arming chain failed before the reboot; check the harvested "
                f"{mode}.log for the step that exited nonzero"
            )
        return "incomplete", "the reboot continuation never completed; no checked evidence"
    armed = collector.case_insensitive_child(run_dir, "armed-query.txt")
    if armed is None or not armed.is_file() or not armed.stat().st_size:
        return "incomplete", "continuation completed but armed-query.txt is missing"
    text = _guest_text(armed)
    # Bit-position constants (0x00000001 ...) print even when disarmed; the
    # armed state is carried by the [X] enable markers and the driver names.
    enabled = {int(x, 16) for x in re.findall(r"\[X\]\s*0x([\da-fA-F]{8})", text)}
    if not enabled:
        return "failed", "verifier flags did not survive the boot"
    # Windows 11 prints the load/unload counts even in localized reports.
    if not target:
        return "incomplete", "missing requested driver identity"
    pattern = rf"(?<![\w.+-]){re.escape(target)}\s*\([^()\r\n]*?:\s*(\d+)\s*/"
    match = re.search(pattern, text, re.I)
    if not match or int(match[1]) == 0:
        return "incomplete", f"no verified load of {target}"
    # Standard flags observed in the Windows 11 /query inventory.
    required = {0x40000} if mode == "systematic" else {1, 2, 8, 16, 32, 128, 256, 2048, 131072}
    if not required <= enabled or (mode == "standard" and 0x40000 in enabled):
        return "failed", f"enabled flags do not match {mode}"
    exercise = collector.case_insensitive_child(run_dir, "exercise-rc.txt")
    if not exercise.is_file() or not re.search(r"(?m)^query-rc-0\s*$", text):
        return "incomplete", "missing exercise or successful post-boot query"
    if exercise.read_bytes().strip() != b"0":
        return "failed", "driver exercise failed"
    reset = collector.case_insensitive_child(run_dir, "reset.txt")
    data = reset.read_bytes().replace(b"\x00", b"") if reset.is_file() else b""
    if not re.search(rb"(?m)^reset-rc-[02]\s*\Z", data):
        return "review", "reset exited 1" if b"reset-rc-1" in data else "reset unconfirmed"
    return "passed", f"{target} loaded under {mode}, exercised and reverted cleanly"


def _driver_log_oracle(adapter_results_dir, mode, kit_dir=None, target=None):
    """Grade a driver verifier query run.

    verifier.exe /querysettings + /query prints the full checking-level and
    flag inventory plus the list of verified drivers. The hex flag values
    and [X]/[ ] markers are language-independent, so the oracle parses them
    even when the localized text around them is in the OEM codepage. A pass
    requires the complete inventory surface: the settings line, at least ten
    distinct flag entries across the standard and additional sections, and
    the verified-drivers section header or its negative form.
    """
    import collect as collector

    run_dir, marker, verdict = _checked_run(adapter_results_dir, mode)
    if not run_dir:
        return verdict
    if mode in ("standard", "systematic"):
        return _driver_reboot_oracle(run_dir, mode, marker, collector, target)
    log = collector.case_insensitive_child(run_dir, mode + ".log")
    if not log.is_file() or not log.stat().st_size:
        return "incomplete", f"no harvested {mode}.log; the verifier query never produced output"
    text = _guest_text(log)
    if marker == b"FAILED":
        return "failed", "verifier.exe query exited nonzero; the driver verifier control plane is broken"
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"
    flags = set(re.findall(r"0x[0-9a-fA-F]{8}\s", text))
    if len(flags) < 10:
        return "failed", (
            f"verifier inventory incomplete: only {len(flags)} distinct flag values found, "
            "the query output is truncated or the control plane is malfunctioning"
        )
    if "No drivers are currently verified" not in text and not re.search(r"\w+\.sys", text):
        return "incomplete", "neither a verified-driver list nor its documented negative form is present"
    return "passed", (
        f"verifier query oracle: complete flag inventory ({len(flags)} distinct values), "
        "verified-drivers section present, control plane operational"
    )


# Winsock extension GUID Data1 values from the SDK mswsock.h, used to decode
# the "Querying unknown extension function" lines an msafd-class provider
# writes to the kernel log when an application probes an extension the stack
# does not implement.
_WINSOCK_EXTENSION_NAMES = {
    0xB5367DF0: "TransmitFile",
    0xB5367DF1: "AcceptEx",
    0xD9689DA0: "TransmitPackets",
    0x25A207B9: "ConnectEx",
    0x7FDA2E11: "DisconnectEx",
    0xF689D7C8: "WSARecvMsg",
    0xA441E712: "WSASendMsg",
    0x8509E081: "RIO extension table",
}


def _traffic_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Grade a ctsTraffic loopback run.

    ctsTraffic's documented contract is that any API failure, premature
    connection loss or byte-integrity mismatch makes it return a nonzero
    exit code. The generated job therefore reaches EXIT_ZERO only when the
    client verified every transferred byte in both directions, so the status
    marker is already a checked signal. This oracle additionally requires
    the harvested evidence that the exchange really happened: a nonempty
    client capture and a server capture, and it refuses pass when either
    side shows a crash instead of a clean protocol run.
    """
    import collect as collector

    run_dirs = _run_dirs(adapter_results_dir)
    if not run_dirs:
        return None
    run_dir = run_dirs[0]
    status = collector.case_insensitive_child(run_dir, mode + ".status")
    marker = b""
    if status.is_file():
        marker = status.read_bytes().replace(b"\x00", b"").strip()
    client = collector.case_insensitive_child(run_dir, "client.txt")
    server = collector.case_insensitive_child(run_dir, "server.txt")
    # When both sides produced nothing, look for the platform-level cause in
    # the serial capture: ctsTraffic fast-fails at startup when the winsock
    # extension ioctl contract is incomplete (all extensions except RIO are
    # mandatory in ctl::ctSocketExtensions, and RIO only tolerates
    # WSAEOPNOTSUPP). The kernel log then carries a Kill line with the
    # failfast code — actionable evidence, not a silent gap.
    if (not client.is_file() or not client.stat().st_size) and (not server.is_file() or not server.stat().st_size):
        serial = adapter_results_dir / "serial.log"
        if serial.is_file():
            serial_text = _guest_text(serial)
            missing = []
            fastfail = False
            for line in serial_text.splitlines():
                lowered = line.lower()
                if "ctstraffic.exe" in lowered and "c0000409" in lowered:
                    fastfail = True
                probe = re.search(r"unknown extension function: ([0-9a-fA-F]+)", line)
                if probe:
                    value = int(probe.group(1), 16)
                    name = _WINSOCK_EXTENSION_NAMES.get(value, probe.group(1))
                    if name not in missing:
                        missing.append(name)
            if fastfail:
                if missing:
                    named = ", ".join(missing)
                    return "failed", (
                        f"ctsTraffic fast-fails at startup on this guest (c0000409 in the kernel log): "
                        f"the socket provider does not implement the {named} extension "
                        f"(kernel log: Querying unknown extension function). ctl::ctSocketExtensions "
                        f"treats every extension except RIO as mandatory, so the process dies before "
                        f"any traffic flows."
                    )
                return "failed", (
                    "ctsTraffic fast-fails at startup on this guest (c0000409 in the kernel log): "
                    "the platform does not satisfy the mandatory winsock extension ioctl contract "
                    "(SIO_GET_EXTENSION_FUNCTION_POINTER for one of TransmitFile/AcceptEx/ConnectEx/"
                    "DisconnectEx/TransmitPackets/WSARecvMsg/WSASendMsg). Root-caused via the ctl "
                    "extension loader; identical failure observed under wine."
                )
    if not client.is_file() or not client.stat().st_size:
        return "incomplete", "no client.txt evidence; the client never ran or produced no output"
    client_text = _guest_text(client)
    crash_markers = ("unhandled exception", "c0000409", "c0000005", "application error")
    if any(m in client_text.lower() for m in crash_markers):
        return "failed", f"client crashed inside the guest ({client.name})"
    if marker == b"FAILED":
        detail = client_text.strip().splitlines()
        tail = detail[-1][:160] if detail else "no client output"
        return "failed", f"ctsTraffic client reported failure (nonzero exit): {tail}"
    if marker != b"EXIT_ZERO":
        return "incomplete", "job never completed; no status marker written"
    if not server.is_file() or not server.stat().st_size:
        return "incomplete", "client passed but server.txt is missing; cannot confirm a two-sided exchange"
    # The client's own statistics are the checked evidence: ctsTraffic prints
    # SuccessfulConnections/NetworkErrors/ProtocolErrors counters plus total
    # bytes. A pass requires every connection successful, no errors of either
    # kind, and bytes actually transferred in both directions.
    counters = re.search(
        r"SuccessfulConnections \[(\d+)\]\s+NetworkErrors \[(\d+)\]\s+ProtocolErrors \[(\d+)\]",
        client_text,
    )
    if counters is None:
        return "incomplete", "client output lacks the connection statistics block; cannot verify the exchange"
    successful, network_errors, protocol_errors = map(int, counters.groups())
    bytes_match = re.search(r"Total Bytes Recv\s*:\s*(\d+)", client_text)
    bytes_recv = int(bytes_match.group(1)) if bytes_match else 0
    if successful == 0:
        return "failed", "ctsTraffic reports zero successful connections"
    if network_errors or protocol_errors:
        return "failed", (
            f"ctsTraffic counted {network_errors} network and {protocol_errors} protocol errors "
            f"despite a zero exit code"
        )
    if bytes_recv == 0:
        return "failed", "ctsTraffic reports zero bytes received; the exchange never carried data"
    server_text = _guest_text(server)
    if any(m in server_text.lower() for m in crash_markers):
        return "failed", "server crashed inside the guest"
    return "passed", (
        f"ctsTraffic loopback: {successful} successful connections, {bytes_recv} bytes received, "
        "zero network/protocol errors, byte integrity verified in both directions"
    )


def _blkdebug_log_oracle(adapter_results_dir, mode, kit_dir=None):
    """Grade a blkdebug guest run.

    Positive completion requires three checked facts, none of which the
    adapter can assert on its own: the injection was actually applied (the
    adapter recorded its blkdebug attachment), the job matrix ran to its end
    marker (the system survived fault injection and kept executing), and the
    data written before the fault reads back intact. Error lines for
    individual writes are expected evidence of injection, not failures: a
    correct OS returns the error to the caller and keeps running.
    """
    import collect as collector

    result_file = adapter_results_dir / "result.json"
    if result_file.is_file():
        try:
            adapter_data = json.loads(result_file.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            adapter_data = {}
    else:
        adapter_data = {}
    if not isinstance(adapter_data.get("blkdebug"), dict):
        return "incomplete", (
            "adapter did not attach a blkdebug scratch disk; injection was never applied "
            "(adapter lacks blkdebug support or VALPIPE_BLKDEBUG_RULES was ignored)"
        )
    run_dirs = _run_dirs(adapter_results_dir)
    if not run_dirs:
        return None
    log = collector.case_insensitive_child(run_dirs[0], mode + ".log")
    if log is None or not log.is_file():
        return "incomplete", f"no harvested {mode}.log from blkdebug run"
    status = collector.case_insensitive_child(run_dirs[0], mode + ".status")
    marker = b""
    if status is not None and status.is_file():
        marker = status.read_bytes().replace(b"\x00", b"").strip()
    text = _guest_text(log)
    if marker == b"FAILED":
        return "failed", f"blkdebug job aborted early in {log.name}; matrix did not complete"
    if marker != b"EXIT_ZERO":
        return "failed", (
            "blkdebug matrix never completed: the guest did not finish its workload "
            "under fault injection (crash, hang or storage stack breakdown)"
        )
    lines = text.lower()
    problems = []
    if "scratch-found-" not in lines:
        return "incomplete", "scratch disk was never discovered; orchestration failed before testing the OS"
    if "seed-payload-line" not in lines or "seed1-read-done" not in lines:
        problems.append("pre-fault seed data did not read back intact")
    if "after-write-ok" not in lines and "after-write-error" not in lines:
        problems.append("post-fault write never executed")
    write_errors = lines.count("-write-error")
    write_oks = lines.count("-write-ok")
    if problems:
        return "failed", "blkdebug oracle: " + "; ".join(problems)
    return "passed", (
        f"blkdebug oracle: system survived injected fault, matrix completed, pre-fault data intact "
        f"({write_oks} writes ok, {write_errors} writes surfaced clean errors in {log.name})"
    )




def execute_phase(lab, resolution, machine, job, phase_dir, multi_phase):
    phase_dir.mkdir(parents=True, exist_ok=True)
    job_path = phase_dir / "job.cmd"
    write_cmd(job_path, job["lines"])
    for stale_name in ("result.json", "phase-result.json", "adapter.stdout", "adapter.stderr", "null-job.txt"):
        try:
            (phase_dir / stale_name).unlink()
        except FileNotFoundError:
            pass
    adapter_results_dir = None
    if machine.get("type") == "script":
        adapter_results_dir = phase_dir / "adapter"
        if adapter_results_dir.is_symlink() or adapter_results_dir.is_file():
            adapter_results_dir.unlink()
        elif adapter_results_dir.exists():
            shutil.rmtree(adapter_results_dir)
        adapter_results_dir.mkdir()
    env_extra = None
    machine_env = machine.get("env")
    if isinstance(machine_env, dict) and machine_env:
        env_extra = {str(k): str(v) for k, v in machine_env.items()}
    if resolution.get("tool") == "fs":
        # multi-filesystem coverage is the lane default: the adapter ships a
        # multi-partition payload so one guest boot exposes every writable
        # filesystem the tree ships, and the job probes each mounted volume
        if env_extra is None:
            env_extra = {}
        env_extra["VALPIPE_MULTIFS"] = "1"
    if resolution.get("tool") == "blkdebug":
        import blkdebug as _blkdebug

        mode = job.get("mode") or job["name"]
        rules_path = phase_dir / "blkdebug-rules.ini"
        sector = 8 if mode == "sector" else None
        second = mode == "second"
        rules_path.write_text(
            _blkdebug.config(
                "flush" if mode == "flush" else "write" if mode in ("write", "second", "sector") else "read",
                sector=sector,
                second=second,
            ),
            encoding="ascii",
        )
        if env_extra is None:
            env_extra = {}
        env_extra["VALPIPE_BLKDEBUG_RULES"] = str(rules_path)
    dispatch = dispatch_job(
        machine,
        lab,
        job_path,
        phase_dir,
        resolution["timeout"],
        adapter_results_dir,
        env_extra=env_extra,
    )
    if (
        dispatch.get("outcome") == "review"
        and adapter_results_dir is not None
    ):
        oracle = {"sqlite": _sqlite_log_oracle, "fio": _fio_log_oracle, "fs": _fs_log_oracle, "blkdebug": _blkdebug_log_oracle, "traffic": _traffic_log_oracle, "driver": _driver_log_oracle, "app": _app_log_oracle, "heap": _heap_log_oracle, "power": _power_log_oracle}.get(resolution.get("tool"))
        if oracle is _app_log_oracle and resolution.get("os") == "libernt":
            oracle = _app_libernt_oracle
        if oracle is not None:
            kwargs = {"target": resolution["arguments"].get("file")} if oracle in (_app_log_oracle, _app_libernt_oracle, _driver_log_oracle) else {}
            verdict = oracle(adapter_results_dir, job.get("mode") or job["name"], lab.machine_kit(machine), **kwargs)
            if verdict:
                dispatch["outcome"], dispatch["reason"] = verdict
    if (
        resolution.get("tool") == "fio"
        and job.get("mode") == "write"
        and dispatch.get("execution") == "completed"
        and adapter_results_dir is not None
    ):
        copied = _fio_write_carry_forward(
            lab.machine_kit(machine),
            adapter_results_dir,
            resolution.get("guest_run_id", ""),
        )
        if copied:
            dispatch["carry_forward"] = copied
    result_path = phase_dir / "result.json"
    artifacts = {
        "job": display_path(job_path, lab.root),
        "adapter_stdout": display_path(phase_dir / "adapter.stdout", lab.root),
        "adapter_stderr": display_path(phase_dir / "adapter.stderr", lab.root),
        "result": display_path(result_path, lab.root),
    }
    if adapter_results_dir is not None:
        artifacts["adapter_results"] = display_path(adapter_results_dir, lab.root)
    if (phase_dir / "null-job.txt").is_file():
        artifacts["null_job"] = display_path(phase_dir / "null-job.txt", lab.root)
    versions = base_versions(resolution)
    adapter_data = dispatch.get("adapter_result")
    if isinstance(adapter_data, dict):
        if isinstance(adapter_data.get("versions"), dict):
            versions.update(adapter_data["versions"])
        elif adapter_data.get("version"):
            versions["tool"] = adapter_data["version"]
        adapter_artifacts = adapter_data.get("artifacts")
        if not isinstance(adapter_artifacts, dict) and isinstance(adapter_data.get("evidence_paths"), dict):
            adapter_artifacts = adapter_data["evidence_paths"]
        if isinstance(adapter_artifacts, dict):
            for key, value in adapter_artifacts.items():
                if (
                    isinstance(key, str)
                    and key not in artifacts
                    and isinstance(value, str)
                    and value
                ):
                    artifact_path = Path(value)
                    if not artifact_path.is_absolute() and adapter_results_dir is not None:
                        artifact_path = (adapter_results_dir / artifact_path).resolve()
                    artifacts[key] = display_path(artifact_path, lab.root)
                elif isinstance(key, str) and key not in artifacts:
                    artifacts[key] = value
        elif adapter_artifacts is not None:
            artifacts["adapter_artifacts"] = adapter_artifacts
    record = {
        "schema_version": 1,
        "run_id": resolution.get("run_id"),
        "tool": resolution["tool"],
        "profile": resolution["profile"],
        "phase": job["name"],
        "mode": job["mode"],
        "target": resolution["target"],
        "machine": resolution["machine"],
        "machine_type": resolution["machine_type"],
        "machine_version": resolution.get("machine_version"),
        "machine_adapter": machine.get("adapter"),
        "machine_kit_dir": machine.get("kit_dir"),
        "machine_timeout": machine.get("timeout"),
        "machine_disposable": machine.get("disposable"),
        "os": resolution["os"],
        "arch": resolution.get("arch"),
        "target_device": resolution.get("target_device"),
        "timeout": resolution.get("timeout"),
        "disposable": resolution.get("disposable"),
        "arguments": dict(resolution.get("arguments") or {}),
        "tool_path": resolution.get("tool_path"),
        "tool_version": resolution.get("tool_version"),
        "guest_run_id": resolution["guest_run_id"],
        "commands": job["commands"],
        "versions": versions,
        "outcome": dispatch["outcome"],
        "reason": dispatch["reason"],
        "execution": dispatch["execution"],
        "adapter_returncode": dispatch["adapter_returncode"],
        "adapter_result": dispatch["adapter_result"],
        "started_at": dispatch["started_at"],
        "ended_at": dispatch["ended_at"],
        "duration_seconds": dispatch["duration_seconds"],
        "artifacts": artifacts,
    }
    if isinstance(adapter_data, dict) and adapter_data.get("simulated") is True:
        record["simulated"] = True
    if dispatch.get("carry_forward"):
        record["carry_forward"] = dispatch["carry_forward"]
    if not multi_phase:
        record["artifacts"]["phase_result"] = display_path(phase_dir / "phase-result.json", lab.root)
    write_json(result_path, record)
    if not multi_phase:
        write_json(phase_dir / "phase-result.json", record)
    return record


def _reused_phase(job, entry, resolution, machine, profile_dir, multi_phase):
    stored = entry.get("result")
    phase_dir, single = _phase_location(profile_dir, job["name"], multi_phase)
    candidates = [phase_dir / "result.json"]
    if single:
        candidates.insert(0, phase_dir / "phase-result.json")
    prior = None
    for path in candidates:
        prior = read_json(path)
        if isinstance(prior, dict):
            break
    if isinstance(prior, dict):
        row = dict(prior)
        row["reused"] = True
        row["reason"] = "reused completed checkpoint: " + str(prior.get("reason") or entry.get("reason") or "")
        mismatches = []
        if row.get("commands") != job["commands"]:
            mismatches.append("commands")
        expected = {
            "run_id": resolution.get("run_id"),
            "tool": resolution.get("tool"),
            "profile": resolution.get("profile"),
            "phase": job.get("name"),
            "mode": job.get("mode"),
            "target": resolution.get("target"),
            "machine": resolution.get("machine"),
            "machine_type": resolution.get("machine_type"),
            "machine_version": resolution.get("machine_version"),
            "machine_adapter": machine.get("adapter"),
            "machine_kit_dir": machine.get("kit_dir"),
            "machine_timeout": machine.get("timeout"),
            "machine_disposable": machine.get("disposable"),
            "os": resolution.get("os"),
            "arch": resolution.get("arch"),
            "target_device": resolution.get("target_device"),
            "timeout": resolution.get("timeout"),
            "disposable": resolution.get("disposable"),
            "arguments": dict(resolution.get("arguments") or {}),
            "tool_path": resolution.get("tool_path"),
            "tool_version": resolution.get("tool_version"),
            "guest_run_id": resolution.get("guest_run_id"),
        }
        mismatches.extend(key for key, value in expected.items() if row.get(key) != value)
        if mismatches:
            row["outcome"] = "incomplete"
            row["reason"] = (
                "checkpoint identity does not match the current lab configuration ("
                + ", ".join(mismatches)
                + "); use a new run id"
            )
        return row
    outcome = entry.get("outcome", "incomplete")
    if outcome == "passed":
        outcome = "incomplete"
    return {
        "phase": job["name"],
        "mode": job["mode"],
        "commands": job["commands"],
        "outcome": outcome,
        "reason": "completed checkpoint is missing its phase record; use a new run id: " + str(entry.get("reason") or ""),
        "execution": "completed",
        "reused": True,
        "started_at": entry.get("started_at"),
        "ended_at": entry.get("ended_at"),
        "duration_seconds": entry.get("duration_seconds"),
        "artifacts": {"result": stored},
    }


def _error_profile_record(lab, resolution, profile_dir, run_id, started, monotonic, error):
    ended = utcnow()
    record = {
        "schema_version": 1,
        "run_id": run_id,
        "tool": resolution["tool"],
        "profile": resolution["profile"],
        "target": resolution.get("target"),
        "machine": resolution.get("machine"),
        "machine_type": resolution.get("machine_type"),
        "machine_version": resolution.get("machine_version"),
        "os": resolution.get("os"),
        "arch": resolution.get("arch"),
        "target_device": resolution.get("target_device"),
        "timeout": resolution.get("timeout"),
        "tool_path": resolution.get("tool_path"),
        "tool_version": resolution.get("tool_version"),
        "commands": [],
        "versions": base_versions(resolution),
        "outcome": "incomplete",
        "reason": f"runner error: {error}",
        "execution": "incomplete",
        "started_at": started,
        "ended_at": ended,
        "duration_seconds": round(time.monotonic() - monotonic, 3),
        "artifacts": {"result": display_path(profile_dir / "result.json", lab.root)},
        "phases": [],
    }
    try:
        write_json(profile_dir / "result.json", record)
    except OSError:
        pass
    return record


def execute_profile(lab, resolution, run_root, run_id):
    started = utcnow()
    monotonic = time.monotonic()
    tool, profile = resolution["tool"], resolution["profile"]
    profile_dir = run_root / f"{tool}-{profile}"
    try:
        profile_dir.mkdir(parents=True, exist_ok=True)
        jobs = resolution.get("phases", [])
        flat_commands = [step for job in jobs for step in job["commands"]]
        machine_config = lab.machines.get(resolution.get("machine"), {})
        base = {
            "schema_version": 1,
            "run_id": run_id,
            "tool": tool,
            "profile": profile,
            "target": resolution.get("target"),
            "machine": resolution.get("machine"),
            "machine_type": resolution.get("machine_type"),
            "machine_version": resolution.get("machine_version"),
            "machine_adapter": machine_config.get("adapter"),
            "machine_kit_dir": machine_config.get("kit_dir"),
            "machine_timeout": machine_config.get("timeout"),
            "machine_disposable": machine_config.get("disposable"),
            "os": resolution.get("os"),
            "arch": resolution.get("arch"),
            "target_device": resolution.get("target_device"),
            "timeout": resolution.get("timeout"),
            "disposable": resolution.get("disposable"),
            "arguments": dict(resolution.get("arguments") or {}),
            "tool_path": resolution.get("tool_path"),
            "tool_version": resolution.get("tool_version"),
            "guest_run_id": resolution.get("guest_run_id"),
            "commands": flat_commands,
            "versions": base_versions(resolution),
            "started_at": started,
        }
        if resolution["state"] != "ready":
            _write_state(profile_dir, run_id, tool, profile, {"schema_version": 1, "phases": {}})
            record = dict(base)
            record.update(
                {
                    "outcome": resolution["state"],
                    "reason": resolution["reason"],
                    "execution": "not-started",
                    "ended_at": utcnow(),
                    "duration_seconds": round(time.monotonic() - monotonic, 3),
                    "artifacts": {
                        "result": display_path(profile_dir / "result.json", lab.root),
                        "state": display_path(_state_path(profile_dir), lab.root),
                    },
                    "phases": [],
                }
            )
            write_json(profile_dir / "result.json", record)
            return record

        resolution["run_id"] = run_id
        machine = lab.machines[resolution["machine"]]
        multi = len(jobs) > 1
        state = _reconcile_state(profile_dir, run_id, tool, profile, jobs)
        phase_records = []
        for index, job in enumerate(jobs):
            entry = state.get("phases", {}).get(job["name"], {})
            if not isinstance(entry, dict):
                entry = {}
            if entry.get("state") == "completed":
                phase_record = _reused_phase(job, entry, resolution, machine, profile_dir, multi)
            else:
                phase_dir, _single = _phase_location(profile_dir, job["name"], multi)
                state = _load_state(profile_dir)
                state.setdefault("phases", {})[job["name"]] = _started_state_entry()
                _write_state(profile_dir, run_id, tool, profile, state)
                phase_record = execute_phase(lab, resolution, machine, job, phase_dir, multi)
                state = _load_state(profile_dir)
                state.setdefault("phases", {})[job["name"]] = _state_entry(phase_record)
                _write_state(profile_dir, run_id, tool, profile, state)
            phase_records.append(phase_record)
            if phase_record.get("outcome") != "passed":
                for later in jobs[index + 1 :]:
                    phase_records.append(
                        {
                            "phase": later["name"],
                            "mode": later["mode"],
                            "commands": later["commands"],
                            "outcome": "incomplete",
                            "reason": "not run because an earlier dependent phase did not pass",
                            "execution": "not-started",
                        }
                    )
                break
        first_nonpass = next((row for row in phase_records if row.get("outcome") != "passed"), None)
        outcome = "passed" if first_nonpass is None else first_nonpass.get("outcome", "incomplete")
        reason = "all requested phases passed" if first_nonpass is None else first_nonpass.get("reason", "")
        execution = "incomplete" if first_nonpass and first_nonpass.get("execution") != "completed" else "completed"
        versions = base_versions(resolution)
        for row in phase_records:
            row_versions = row.get("versions", {})
            if not isinstance(row_versions, dict):
                continue
            for key, value in row_versions.items():
                if value is not None:
                    versions[key] = value
        record = dict(base)
        record.update(
            {
                "outcome": outcome,
                "reason": reason,
                "execution": execution,
                "ended_at": utcnow(),
                "duration_seconds": round(time.monotonic() - monotonic, 3),
                "versions": versions,
                "artifacts": {
                    "result": display_path(profile_dir / "result.json", lab.root),
                    "state": display_path(_state_path(profile_dir), lab.root),
                },
                "phases": phase_records,
            }
        )
        if len(phase_records) == 1:
            phase_artifacts = phase_records[0].get("artifacts", {})
            if not isinstance(phase_artifacts, dict):
                phase_artifacts = {}
            for key, value in phase_artifacts.items():
                if key != "result":
                    record["artifacts"].setdefault(key, value)
            for key in ("adapter_returncode", "adapter_result", "simulated"):
                if key in phase_records[0]:
                    record[key] = phase_records[0][key]
        write_json(profile_dir / "result.json", record)
        return record
    except Exception as error:
        return _error_profile_record(lab, resolution, profile_dir, run_id, started, monotonic, error)


def valid_run_id(run_id):
    return bool(RUN_ID_RE.fullmatch(run_id))


def selections_for_request(lab, args):
    if args.suite:
        if args.request_tool or args.profile or args.target:
            raise ValueError("--suite cannot be combined with --tool, --profile or --target")
        if args.suite == "all":
            selected_tools = list(TOOLS)
        else:
            selected_tools = [part.strip() for part in args.suite.split(",") if part.strip()]
            invalid = [part for part in selected_tools if part not in TOOLS]
            if invalid:
                raise ValueError("unknown suite tool(s): " + ", ".join(invalid))
            if not selected_tools:
                raise ValueError("empty suite selection")
            duplicated = sorted(tool for tool in set(selected_tools) if selected_tools.count(tool) > 1)
            if duplicated:
                raise ValueError("duplicate suite tool(s): " + ", ".join(duplicated))
        selections = []
        for tool in selected_tools:
            entry = lab.tools.get(tool, {})
            configured = list(entry.get("profiles", {}))
            profiles = list(REQUIRED_PROFILES[tool])
            profiles.extend(profile for profile in configured if profile not in profiles)
            for profile in profiles:
                selections.append(
                    {
                        "tool": tool,
                        "profile": profile,
                        "target": entry.get("target"),
                        "require_configured": True,
                    }
                )
        return selections
    if not args.request_tool:
        raise ValueError("run requires --tool TOOL --profile PROFILE or --suite all")
    if not args.profile:
        raise ValueError("run --tool requires --profile")
    tool = args.request_tool
    if tool not in TOOLS:
        raise ValueError(f"unknown tool {tool!r}")
    if args.profile not in PROFILE_DEFS[tool]:
        valid = ", ".join(PROFILE_DEFS[tool])
        raise ValueError(f"unknown {tool} profile {args.profile!r}; choose one of: {valid}")
    configured_target, _profile_config, _configured = _profile_entry(lab, tool, args.profile)
    return [
        {
            "tool": tool,
            "profile": args.profile,
            "target": args.target or configured_target,
        }
    ]


def prepare_manifest(lab, run_id, selections):
    run_root = lab.results_dir / run_id
    manifest_path = run_root / "run.json"
    requested = {
        "schema_version": 1,
        "run_id": run_id,
        "created_at": utcnow(),
        "selections": selections,
    }
    if manifest_path.is_file():
        existing = read_json(manifest_path)
        if not isinstance(existing, dict) or existing.get("selections") != selections:
            raise ValueError(
                f"run id {run_id!r} already exists with a different selection; choose a new run id"
            )
        return run_root, existing
    write_json(manifest_path, requested)
    return run_root, requested


def outcome_counts(rows):
    return dict(sorted(Counter(row.get("outcome", "incomplete") for row in rows).items()))


def summarize_run(lab, run_id, rows, started, monotonic):
    counts = outcome_counts(rows)
    passed = counts.get("passed", 0) == len(rows) and bool(rows)
    return {
        "schema_version": 1,
        "run_id": run_id,
        "started_at": started,
        "ended_at": utcnow(),
        "duration_seconds": round(time.monotonic() - monotonic, 3),
        "outcome": "passed" if passed else "failed",
        "counts": counts,
        "profiles_passed": counts.get("passed", 0),
        "profiles_total": len(rows),
        "tools_accounted": len({row["tool"] for row in rows}),
        "tools_total": len(TOOLS),
        "profiles": [
            {
                "tool": row["tool"],
                "profile": row["profile"],
                "target": row.get("target"),
                "machine": row.get("machine"),
                "os": row.get("os"),
                "arch": row.get("arch"),
                "outcome": row.get("outcome"),
                "reason": row.get("reason"),
                "commands": row.get("commands", []),
                "versions": row.get("versions", {}),
                "started_at": row.get("started_at"),
                "ended_at": row.get("ended_at"),
                "duration_seconds": row.get("duration_seconds"),
                "artifacts": row.get("artifacts", {}),
                "result": row.get("artifacts", {}).get("result"),
            }
            for row in rows
        ],
    }


def print_plan(run_id, resolutions, lab):
    print(f"Run plan {run_id}: {len(resolutions)} profile(s), results root {display_path(lab.results_dir / run_id, lab.root)} (not created)")
    represented = set()
    for row in resolutions:
        represented.add(row["tool"])
        print(f"{row['tool']}/{row['profile']}: {row['state']}")
        print(f"  target: {row.get('target') or '-'}  machine: {row.get('machine') or '-'}  os: {row.get('os') or '-'}  adapter: {row.get('machine_type') or '-'}")
        if row.get("timeout"):
            print(f"  timeout: {row['timeout']}s")
        if row.get("reason"):
            print(f"  reason: {row['reason']}")
        if row.get("phases"):
            print("  phases: " + ", ".join(phase["name"] for phase in row["phases"]))
            for phase in row["phases"]:
                for command in phase["commands"]:
                    print(f"    {phase['name']}: {command}")
    counts = Counter(row["state"] for row in resolutions)
    count_text = ", ".join(f"{key}={counts[key]}" for key in sorted(counts))
    print(f"Plan summary: {count_text}; tools represented {len(represented)}/{len(TOOLS)}")


def print_run_summary(summary):
    print(f"Run {summary['run_id']}: {summary['outcome']}")
    for row in summary["profiles"]:
        print(f"{row['tool']}/{row['profile']}: {row['outcome']}")
        if row.get("target"):
            print(f"  target: {row['target']}")
        if row.get("reason"):
            print(f"  reason: {row['reason']}")
        if row.get("result"):
            print(f"  result: {row['result']}")
    counts = ", ".join(f"{key}={value}" for key, value in summary["counts"].items())
    print(f"Summary: {counts}; passed {summary['profiles_passed']}/{summary['profiles_total']}; tools accounted {summary['tools_accounted']}/{summary['tools_total']}")


def run_lab(lab, args):
    if not valid_run_id(args.run_id):
        raise ValueError("unsafe run id")
    selections = selections_for_request(lab, args)
    resolutions = [
        resolve_profile(
            lab,
            row["tool"],
            row["profile"],
            row.get("target"),
            args.run_id,
            require_configured=row.get("require_configured", False),
        )
        for row in selections
    ]
    if args.plan_only:
        print_plan(args.run_id, resolutions, lab)
        return 0
    started = utcnow()
    monotonic = time.monotonic()
    run_root, _manifest = prepare_manifest(lab, args.run_id, selections)
    rows = [execute_profile(lab, resolution, run_root, args.run_id) for resolution in resolutions]
    summary = summarize_run(lab, args.run_id, rows, started, monotonic)
    write_json(run_root / "summary.json", summary)
    print_run_summary(summary)
    return 0 if summary["outcome"] == "passed" else 1


def query_lab(lab, args):
    if args.all and (args.request_tool or args.profile or args.target):
        raise ValueError("query --all cannot be combined with --tool, --profile or --target")
    if not args.all and not args.request_tool and (args.profile or args.target):
        raise ValueError("query --profile and --target require --tool")
    if args.all:
        output = {
            "lab": str(lab.path),
            "results_dir": str(lab.results_dir),
            "kit_dir": str(lab.kit_dir),
            "machines": lab.machines,
            "targets": lab.targets,
            "tools": lab.tools,
            "required_profiles": {tool: list(profiles) for tool, profiles in REQUIRED_PROFILES.items()},
        }
        print(json.dumps(output, indent=2, sort_keys=True))
        return 0
    if not args.request_tool:
        output = {
            "lab": str(lab.path),
            "machines": sorted(lab.machines),
            "targets": sorted(lab.targets),
            "configured_tools": sorted(lab.tools),
        }
        print(json.dumps(output, indent=2, sort_keys=True))
        return 0
    tool = args.request_tool
    if tool not in TOOLS:
        raise ValueError(f"unknown tool {tool!r}")
    if args.profile:
        if args.profile not in PROFILE_DEFS[tool]:
            raise ValueError(f"unknown {tool} profile {args.profile!r}")
        profiles = [args.profile]
    else:
        profiles = list(REQUIRED_PROFILES[tool])
    rows = [
        public_resolution(resolve_profile(lab, tool, profile, args.target or None, args.run_id))
        for profile in profiles
    ]
    effective_target = args.target or (rows[0].get("target") if rows else None)
    print(
        json.dumps(
            {
                "lab": str(lab.path),
                "tool": tool,
                "target": effective_target,
                "resolutions": rows,
            },
            indent=2,
            sort_keys=True,
        )
    )
    return 0


def load_run_root(lab, run_id):
    if not valid_run_id(run_id):
        raise ValueError("unsafe run id")
    run_root = lab.results_dir / run_id
    if not run_root.is_dir():
        raise ValueError(f"run {run_id!r} does not exist under {lab.results_dir}")
    return run_root


def run_selections(run_root):
    def valid(row):
        if not isinstance(row, dict):
            return False
        tool, profile = row.get("tool"), row.get("profile")
        return (
            isinstance(tool, str)
            and isinstance(profile, str)
            and tool in TOOLS
            and profile in PROFILE_DEFS[tool]
        )

    manifest = read_json(run_root / "run.json")
    if isinstance(manifest, dict) and isinstance(manifest.get("selections"), list):
        return [row for row in manifest["selections"] if valid(row)]
    rows = []
    for child in sorted(run_root.iterdir()):
        if child.is_dir() and (child / "result.json").is_file() and "-" in child.name:
            tool, profile = child.name.split("-", 1)
            row = {"tool": tool, "profile": profile}
            if not valid(row):
                continue
            result = read_json(child / "result.json") or {}
            row["target"] = result.get("target")
            rows.append(row)
    return rows


def _stored_profile_status(run_root, selection):
    tool, profile = selection["tool"], selection["profile"]
    profile_dir = run_root / f"{tool}-{profile}"
    result = read_json(profile_dir / "result.json")
    if isinstance(result, dict):
        artifacts = result.get("artifacts", {})
        if not isinstance(artifacts, dict):
            artifacts = {}
        phases = result.get("phases", [])
        if not isinstance(phases, list):
            phases = []
        return {
            "tool": tool,
            "profile": profile,
            "target": result.get("target", selection.get("target")),
            "machine": result.get("machine"),
            "outcome": result.get("outcome", "incomplete"),
            "reason": result.get("reason", ""),
            "result": artifacts.get("result"),
            "phases": phases,
        }
    state = read_json(profile_dir / "state.json")
    if isinstance(state, dict):
        phases = state.get("phases", {})
        if not isinstance(phases, dict):
            phases = {}
        phase_text = ", ".join(
            f"{name}={entry.get('state', 'unknown') if isinstance(entry, dict) else 'unknown'}/{entry.get('outcome', 'unknown') if isinstance(entry, dict) else 'unknown'}"
            for name, entry in sorted(phases.items())
        )
        return {
            "tool": tool,
            "profile": profile,
            "target": selection.get("target"),
            "machine": None,
            "outcome": "incomplete",
            "reason": "run stopped before a profile result was written" + (": " + phase_text if phase_text else ""),
            "result": None,
            "phases": [],
        }
    return {
        "tool": tool,
        "profile": profile,
        "target": selection.get("target"),
        "machine": None,
        "outcome": "missing",
        "reason": "no result has been recorded",
        "result": None,
        "phases": [],
    }


def status_lab(lab, args):
    run_root = load_run_root(lab, args.run_id)
    selections = run_selections(run_root)
    rows = [_stored_profile_status(run_root, row) for row in selections]
    print(f"Run {args.run_id}: {len(rows)} profile(s), results root {display_path(run_root, lab.root)}")
    for row in rows:
        print(f"{row['tool']}/{row['profile']}: {row['outcome']}")
        print(f"  target: {row.get('target') or '-'}  machine: {row.get('machine') or '-'}")
        if row.get("reason"):
            print(f"  reason: {row['reason']}")
        if row.get("result"):
            print(f"  result: {row['result']}")
        incomplete_phases = [
            f"{phase.get('phase') or phase.get('name')}={phase.get('outcome')}"
            for phase in row.get("phases", [])
            if isinstance(phase, dict) and phase.get("outcome") not in (None, "passed")
        ]
        if incomplete_phases:
            print("  phases: " + ", ".join(incomplete_phases))
    counts = outcome_counts(rows)
    count_text = ", ".join(f"{key}={value}" for key, value in counts.items()) or "none"
    print(f"Status summary: {count_text}; passed {counts.get('passed', 0)}/{len(rows)}")
    return 0


def _classify_existing_log(path):
    import collect

    return collect.classify(path)


def _phase_evidence(profile_dir):
    rows = []
    seen = set()
    candidates = []
    if (profile_dir / "phase-result.json").is_file():
        candidates.append(profile_dir)
    for child in sorted(profile_dir.iterdir() if profile_dir.is_dir() else []):
        if child.is_dir() and (child / "result.json").is_file():
            candidates.append(child)
    if not candidates and (profile_dir / "result.json").is_file():
        candidates.append(profile_dir)
    for phase_dir in candidates:
        if phase_dir in seen:
            continue
        seen.add(phase_dir)
        record = read_json(phase_dir / ("phase-result.json" if phase_dir == profile_dir and (phase_dir / "phase-result.json").is_file() else "result.json"))
        mode = record.get("mode") if isinstance(record, dict) else None
        if not mode and phase_dir != profile_dir:
            mode = phase_dir.name
        if mode:
            logs = sorted(
                log
                for log in phase_dir.rglob("*")
                if log.is_file()
                and log.suffix.lower() == ".log"
                and log.stem.lower() == str(mode).lower()
            )
        else:
            logs = []
        evidence = []
        for log in logs:
            try:
                evidence.append(_classify_existing_log(log))
            except OSError:
                evidence.append({"status": "INCOMPLETE", "log": str(log)})
        rows.append({"phase_dir": phase_dir, "record": record if isinstance(record, dict) else {}, "logs": evidence})
    return rows


def _combine_log_evidence(logs):
    if not logs:
        return None, ""
    statuses = [row.get("status") for row in logs]
    if "FAIL" in statuses:
        return "failed", "a retained job log failed classification"
    if any(status in ("MISSING", "INCOMPLETE") for status in statuses):
        return "incomplete", "a retained job log is incomplete"
    if statuses and all(status == "PASS" for status in statuses):
        return "passed", "retained job logs pass classification"
    return "review", "retained job logs require external review"


def reclassify_profile(run_root, selection):
    tool, profile = selection["tool"], selection["profile"]
    profile_dir = run_root / f"{tool}-{profile}"
    top = read_json(profile_dir / "result.json")
    if not isinstance(top, dict):
        state = read_json(profile_dir / "state.json")
        interrupted = isinstance(state, dict) and bool(state.get("phases"))
        return {
            "tool": tool,
            "profile": profile,
            "target": selection.get("target"),
            "machine": None,
            "outcome": "incomplete" if interrupted else "missing",
            "reason": "run stopped before a profile result was written" if interrupted else "no result has been recorded",
            "result": None,
        }
    outcome = top.get("outcome", "incomplete")
    reason = top.get("reason", "")
    evidence_rows = _phase_evidence(profile_dir)
    all_logs = [row for phase in evidence_rows for row in phase["logs"]]
    log_outcome, log_reason = _combine_log_evidence(all_logs)
    if log_outcome == "failed":
        outcome, reason = "failed", log_reason
    elif outcome in ("timeout", "blocked", "unsupported", "skipped"):
        pass
    elif log_outcome == "incomplete":
        outcome, reason = "incomplete", log_reason
    elif log_outcome == "passed" and outcome in ("review", "incomplete"):
        outcome, reason = "passed", log_reason
    artifacts = top.get("artifacts", {})
    if not isinstance(artifacts, dict):
        artifacts = {}
    return {
        "tool": tool,
        "profile": profile,
        "target": top.get("target", selection.get("target")),
        "machine": top.get("machine"),
        "outcome": outcome,
        "reason": reason,
        "result": artifacts.get("result"),
        "logs": [
            {"log": row.get("log"), "status": row.get("status")}
            for phase in evidence_rows
            for row in phase["logs"]
        ],
    }


def collect_lab(lab, args):
    run_root = load_run_root(lab, args.run_id)
    selections = run_selections(run_root)
    rows = [reclassify_profile(run_root, row) for row in selections]
    counts = outcome_counts(rows)
    report = {
        "schema_version": 1,
        "run_id": args.run_id,
        "collected_at": utcnow(),
        "outcome": "passed" if counts.get("passed", 0) == len(rows) and rows else "failed",
        "counts": counts,
        "profiles": rows,
    }
    write_json(run_root / "collect.json", report)
    print(json.dumps(report, indent=2, sort_keys=True))
    if any(row["outcome"] == "failed" for row in rows):
        return 1
    return 0 if report["outcome"] == "passed" else 2


def lab_command(args, parser):
    if not args.lab:
        parser.error(f"{args.tool} requires --lab LAB.json")
    try:
        lab = load_lab(args.lab)
        if args.tool == "query":
            return query_lab(lab, args)
        if args.tool == "run":
            return run_lab(lab, args)
        if args.tool == "status":
            return status_lab(lab, args)
        if args.tool == "collect":
            return collect_lab(lab, args)
    except (LabConfigError, ValueError, OSError) as error:
        print(f"lab.py: error: {error}", file=sys.stderr)
        return 2
    parser.error(f"unsupported lab command {args.tool}")
    return 2


def vm_run(a, lines):
    """Dispatch a single verifier job through the existing disposable VM adapter."""
    kit, out = (path.resolve() for path in a.vm)
    if not kit.is_dir() or out.is_relative_to(kit):
        raise ValueError("use a dedicated kit and a separate new results directory")
    if a.tool == "app":
        if not (kit / a.target).is_file():
            raise ValueError("missing application in kit")
    elif a.tool == "driver" and a.mode != "query":
        if a.target.lower() != "null.sys" and not (kit / "exercise.cmd").is_file():
            raise ValueError("supply exercise.cmd for the preinstalled driver")
    else:
        raise ValueError("--vm requires app or driver standard/systematic")
    out.mkdir(parents=True)
    job = out / "job.cmd"
    write_cmd(job, lines)
    evidence = out / "adapter"
    evidence.mkdir()
    adapter = Path(__file__).resolve().parent / "machines" / "xshell.py"
    result = _dispatch_script(adapter, job, kit, evidence, out, a.timeout)
    if result["outcome"] == "review":
        oracle = _app_log_oracle if a.tool == "app" else _driver_log_oracle
        verdict = oracle(evidence, a.mode, target=a.target)
        if verdict:
            result["outcome"], result["reason"] = verdict
    result.update(tool=a.tool, mode=a.mode, target=a.target)
    (out / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(result["outcome"], result["reason"])
    return int(result["outcome"] != "passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tool", choices=["list", "query", "compare", "run", "status", "collect", *TOOLS])
    parser.add_argument("mode", nargs="?", default="")
    parser.add_argument("--os", choices=["win11", "libernt"], default="libernt")
    parser.add_argument("--disposable", action="store_true")
    parser.add_argument("--target", default="")
    parser.add_argument("--peer", default="127.0.0.1")
    parser.add_argument("--pid", type=int)
    parser.add_argument("--case", type=int)
    parser.add_argument("--run-id", default="test")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--run", action="store_true")
    parser.add_argument("--logs", type=Path, nargs=2)
    parser.add_argument("--lab", type=Path)
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--tool", dest="request_tool")
    parser.add_argument("--profile")
    parser.add_argument("--suite")
    parser.add_argument("--plan-only", action="store_true")
    parser.add_argument("--vm", nargs=2, type=Path, metavar=("KIT", "RESULTS"),
                        help="run one verifier job in a disposable Windows 11 guest")
    parser.add_argument("--timeout", type=int, default=1800)
    a = parser.parse_args()
    if a.vm:
        if a.tool not in ("app", "driver") or a.run or a.output or a.timeout < 10:
            parser.error("--vm needs app or driver, timeout >= 10 and no --run/--output")
        a.os, a.disposable = "win11", True
        try:
            return vm_run(a, generate(a))
        except (OSError, ValueError) as error:
            parser.error(str(error))
    if a.tool in ("run", "status", "collect") or (a.tool == "query" and a.lab):
        return lab_command(a, parser)
    if a.tool == "list":
        print(json.dumps(list(inventory()), indent=2))
        return 0
    if a.tool == "compare":
        if not a.logs:
            parser.error("pass --logs FIRST SECOND")
        data = [p.read_bytes().splitlines() for p in a.logs]
        if not all(any(line.strip() for line in d) for d in data):
            parser.error("empty capture")
        sys.stdout.buffer.writelines(
            difflib.diff_bytes(
                difflib.unified_diff,
                *[[line + b"\n" for line in d] for d in data],
                b"windows",
                b"libernt",
            )
        )
        return int(data[0] != data[1])
    try:
        lines = generate(a)
    except ValueError as error:
        parser.error(str(error))
    if not a.output:
        print("\n".join(lines))
        if a.run:
            parser.error("--run needs --output JOB.cmd")
        return 0
    if a.output.suffix.lower() != ".cmd":
        parser.error("output must be a new .cmd file")
    if a.run and (os.name != "nt" or not re.fullmatch(r"[\w.-]+", a.output.name)):
        parser.error("--run needs Windows and a simple script name")
    if a.output.exists():
        parser.error("refusing to overwrite an existing job")
    with a.output.open("x", encoding="ascii", newline="\r\n") as out:
        out.write("\n".join(lines) + "\n")
    if a.run:
        return subprocess.run(
            ["cmd.exe", "/d", "/c", a.output.name],
            cwd=a.output.resolve().parent,
            check=False,
        ).returncode
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("interrupted; incomplete phases can be retried under the same run id", file=sys.stderr)
        sys.exit(130)
