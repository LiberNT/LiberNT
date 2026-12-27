# LiberNT verification kit

Use Python 3.10+ on the build host. Generated jobs use native `cmd.exe` in the guest. No Python installation, network connection, SDK or package manager is required in the guest to launch a job. Each job still requires its named tool and that tool's dependencies.

Read the [design and rollout plan](SDD.md) and [acceptance criteria](DoD.md). Run these commands from this directory. Use fresh test volumes, VM overlays and trusted test binaries. Keep results outside the checkout when the data is large or sensitive.

## One Windows 11 test without lab.json

Use a Linux KVM worker with QEMU, OVMF 4M, and an existing Windows 11
xshell5 lab image with administrative test access and automatic logon after
reboot. A stock Windows ISO cannot run these jobs. Run one VM at a time.
The adapter creates and discards a writable overlay. Keep the base offline.

```sh
mkdir -p ~/reactos/work ~/win11vm
export XSHELL_BASE_IMAGE=/absolute/path/to/prepared-windows11.qcow2
mkdir app-kit driver-kit
x86_64-w64-mingw32-clang -municode -DUNICODE -D_UNICODE -O2 \
    ../../base/applications/cmdutils/hostname/hostname.c \
    -o app-kit/lntbuilt.exe -lws2_32 -luser32
cp "$SDK/appverif.msi" app-kit/    # omit if already installed in the guest
python3 lab.py app basics --target lntbuilt.exe --vm app-kit results/hostname
python3 lab.py driver standard --target null.sys --vm driver-kit results/null
```

The application example uses LLVM-MinGW to build the hostname workload for
Windows. It exercises the no-argument path and omits localized resources.
The packaged LiberNT hostname.exe exits with code 50 (ERROR_NOT_SUPPORTED)
on Windows 11 even with Application Verifier off. The LiberNT CRT checks
the host before calling wmain. Renaming the executable has no effect.
Check app-rc.txt and the expected output in basics.log. An empty verifier
log alone cannot establish that the workload ran.

The driver example writes to NUL using the Windows inbox driver as a
control. Use a compatible, signed, non-boot LiberNT driver already
installed in a dedicated guest. Put a trusted `exercise.cmd` in driver-kit
that exercises the device after reboot, checks the result and exits
with zero on success.
Use `%~dp0` to locate any helper files. Pass its exact SYS basename to
`--target`. Copying a SYS into the kit does not install it.

For example, prepare a disposable Windows 11 test guest with the
test-signed LiberNT `kmtest_drv.sys` registered as a demand-start service.
Use a lab that accepts the test certificate and has test signing enabled.
Use the matching kmtest.exe in the same directory as the driver. The
example assumes that directory is `C:\kmtest`. Confirm the two cases below
are present in that build. Save this as `driver-kit\exercise.cmd`.

```bat
@echo off
cd /d C:\kmtest || exit /b 1
kmtest.exe IoRemoveIoCompletionCount >io.txt 2>&1
if errorlevel 1 exit /b 2
type io.txt
findstr /c:"10 tests executed (0 marked as todo, 0 failures), 0 skipped" io.txt >nul || exit /b 3
kmtest.exe CmQueryMultipleValues >cm.txt 2>&1
if errorlevel 1 exit /b 4
type cm.txt
findstr /c:"39 tests executed (0 marked as todo, 0 failures), 0 skipped" cm.txt >nul || exit /b 5
exit /b 0
```

```sh
python3 lab.py driver standard --target kmtest_drv.sys --vm driver-kit results/kmtest
```

The counts pin the tested suite. Inspect changes to the cases before
updating the expected totals. Check exercise.log for both summaries,
armed-query.txt for a positive load count beside kmtest_drv.sys and
reset.txt for the reset result. A reset code of 2 requires a reboot to
take effect. Discard the overlay after collecting the evidence.

For a campaign, give each binary a small kit and a fresh results directory.
Record build ID and SHA-256. Run self-terminating EXEs and DLL-specific test
hosts with their dependencies. Confirm the host loaded the intended DLL.
Use lab profiles for arguments, GUI startup checks and multi-phase tests.
Review detached processes separately. Keep `result.json`, `job.cmd` and
`adapter/harvested` for each case. Only a checked pass exits zero.
Use `--timeout` in seconds for slow guests (default 1800).

Use the suite below for SQLite, FileSystemTest, fio, blkdebug, UMDH and
PwrTest where supported. Run `python3 blkdebug.py smoke` for a host-only
check. Use the traffic loopback profile for a single guest. Coordinated
two-host duplex and HLK scheduling still require an external controller.

## Discover, configure and run

```sh
python3 lab.py list
python3 -B -m unittest -v test_lab.py
cp lab.sample.json lab.json
python3 lab.py query --lab lab.json --all
python3 lab.py query --lab lab.json --tool hlk --target usb-controller
python3 lab.py run --lab lab.json --tool sqlite --profile wal --target libernt
python3 lab.py run --lab lab.json --suite all --plan-only
python3 lab.py run --lab lab.json --suite all --run-id nightly-01
python3 lab.py status --lab lab.json --run-id nightly-01
python3 lab.py collect --lab lab.json --run-id nightly-01
```

Copy `lab.sample.json` and edit the copy for a real lab. The sample uses only `null` machines. They record the jobs they would run and report simulated success; their passes are harness evidence, never guest or tool evidence. `run --plan-only` performs resolution and prints the execution plan without creating the results directory or dispatching work.

`list` still prints the ten tools, modes and paths found on the current host as JSON. `query --lab` validates and resolves the lab configuration without launching anything. `run` dispatches independent profiles sequentially and continues after a blocked or failed profile. A suite exits zero only when every requested profile is `passed`; `failed`, `blocked`, `unsupported`, `skipped`, `timeout`, `incomplete` and `review` are all non-pass outcomes. `status` reads an existing run. `collect` re-classifies existing artifacts and writes `collect.json`; neither command launches new work. `status` and `collect` may also report `missing` when a manifest selection has no recorded result; it is a reporting outcome, not a successful adapter verdict.

The suite named `all` enumerates all ten tool IDs and every required profile from the SDD, plus any additional configured low-level profiles. A required profile absent from the configuration is reported `skipped`; the runner never guesses its arguments or silently omits it. The final report must therefore account for unsupported and unconfigured tools as well as executed jobs. A comma-separated list such as `--suite sqlite,fs` is accepted for focused development, but it is not a coverage claim.

## Lab configuration

`lab.sample.json` is schema version 1. `lab.schema.json` is the machine-readable JSON Schema for editors and external tooling; the loader performs the same validation plus cross-reference checks without requiring a Python JSON Schema package. It rejects unknown keys, unknown tools or profiles, bad types, bad references and unsafe values with dotted error paths such as `machines.vm1.type`. Paths in the configuration are relative to the configuration file unless absolute. `results_dir` defaults to `results` and `kit_dir` to `kit` beside the configuration.

A machine entry has this shape:

```json
"windows-vm": {
  "type": "script",
  "enabled": true,
  "os": "win11",
  "arch": "amd64",
  "version": "replace-with-windows-build",
  "adapter": "machines/valpipe.py",
  "kit_dir": "kit-windows",
  "timeout": 300,
  "disposable": true,
  "tools": {
    "sqlite": {"available": true, "version": "3.x.y", "path": "mptester.exe"}
  }
}
```

* `type` is `script`, `exec` or `null`. `enabled: false` makes every job using the machine resolve to `skipped` with the reason recorded.
* `os` is `win11`, `libernt` or `host`. A target may override it with `win11` or `libernt` when the target identity is more specific than the machine. `arch` and `version` record the machine architecture and exact OS build or LiberNT commit in every result.
* `disposable: true` is the explicit authorization required by destructive driver, application-verifier and power profiles. It may be set on the machine, target or individual profile arguments.
* `tools` is optional provisioning metadata. An entry with `available: false` blocks resolution before dispatch and supplies the missing-prerequisite reason. If no entry exists, the generated job still probes the executable in the guest and the adapter can report prerequisite failure.
* `env` is an optional string-to-string object passed to the adapter process environment. The xshell adapter uses it to select the boot image (`XSHELL_BASE_IMAGE`) or relocate the lane lock; tool-specific wiring in the runner (such as blkdebug rules) takes precedence over colliding keys.
* Timeout precedence is profile, machine, then `defaults.timeout` (300 seconds when omitted). The runner enforces the timeout around every adapter invocation.

A target names the machine on which a tool-specific identity executes:

```json
"usb-controller": {
  "machine": "windows-vm",
  "device": "PCI\\VEN_...",
  "description": "xHCI controller under test"
}
```

A tool entry selects its default target and the profiles enabled for suite use. Profile `arguments` use `file` for a driver or EXE, `case` for FileSystemTest, `peer` for ctsTraffic, `pid` for UMDH and `disposable` for a profile-specific destructive authorization. An explicitly requested `run --tool ... --target ...` may use a target without a suite default, but required arguments still come from the matching configured profile.

## Machine adapters

The `null` type is built in. It does not execute anything. It writes `null-job.txt`, empty or fixed adapter streams, and a simulated pass. Use it only for runner tests and dry-run demonstrations.

The `exec` type runs the job on the host through `cmd.exe`. It is supported only on a Windows host; on other hosts resolution reports `unsupported` without crashing. The runner copies the audited job into the configured kit, runs it there and captures the command streams. It does not provision binaries or copy the guest `run-*` evidence back into the results directory.

A `script` machine names an external adapter executable. For each phase the runner creates an empty `adapter/` subdirectory, passes it as the adapter results directory, and invokes the adapter exactly as:

```sh
<adapter> --job <file.cmd> --kit <dir> --results <dir> --timeout <secs>
```

The adapter contract is:

* exit 0: the job completed; classify it in `result.json`
* exit 1: the job failed
* exit 2: a prerequisite is missing or the machine is unreachable
* write `result.json` in the results directory even for failure

The preferred result fields are `outcome` (`passed`, `failed`, `review`, `blocked` or `incomplete`), `reason`, `version` or `versions`, and adapter-specific artifact paths in an `artifacts` object (`evidence_paths` is accepted as an alias). Relative artifact paths are interpreted inside the adapter results directory. `status` is accepted as an alias for `outcome`. Exit 0 without a result oracle becomes `review`, not a pass. The runner preserves the adapter's raw object under `adapter_result` in the normalized phase record. Adapter standard output and error are saved as `adapter.stdout` and `adapter.stderr` beside the job; adapter-written evidence remains under `adapter/`. A missing adapter, a non-executable adapter or missing `result.json` is a clean `blocked`/`incomplete` result, not a runner crash. VM adapters such as valpipe plug in through this contract; this directory does not provision VMs or tools.

## Results, resume and collection

Results are rooted at `results/<run-id>` under the configured results directory:

```text
run.json                 immutable selection manifest for resume
summary.json             machine-readable run summary
collect.json             optional offline collection report
sqlite-wal/
  job.cmd
  adapter.stdout
  adapter.stderr
  adapter/result.json    raw result written by a script adapter
  result.json            normalized per-profile record
  phase-result.json      phase evidence for a single-phase profile
  state.json
fio-persist/
  result.json
  state.json
  write/job.cmd
  write/result.json
  write/adapter/result.json
  verify/job.cmd
  verify/result.json
  verify/adapter/result.json
```

Each per-profile record contains the target, machine, OS lane, architecture, target device when configured, timeout, configured tool path/version, commands, declared or adapter-supplied versions, start/end timing, outcome, reason and artifact paths. Paths are relative to the lab configuration directory when possible. The guest-side working directory uses a unique derivative of the suite run ID, tool and profile so independent jobs in one suite do not collide.

A run ID is resumable and its completed evidence is immutable. Repeating the same command reuses phases whose state is `completed`, including a completed failure; use a new run ID to retry a completed negative result. Timeout, incomplete and prerequisite-blocked phases may be retried under the same ID after the lab is repaired. A completed checkpoint is reused only when its commands and recorded execution-affecting identity still match the current configuration: target, machine type/version/adapter/kit/timeout/disposition, OS, architecture, target device, declared tool path/version, profile arguments, effective timeout/disposition and guest-run identity. Otherwise the run stops as `incomplete` and requires a new run ID. The canonical case is `fio/persist`: once `write` is complete, an interrupted run resumes at `verify` and does not write the payload again. The runner records the phase boundary; a real VM adapter remains responsible for preserving the scratch disk and providing the required real reboot/recovery behavior between those invocations.

`collect --lab ... --run-id ...` reads the manifest, phase records and any copied `.log`/`.status` evidence. It can downgrade a positive adapter verdict when retained logs fail classification and can upgrade a completed SQLite result when the retained summary passes. It never dispatches an adapter. Its exit status is 0 only for an all-pass collection, 1 when a failure is present, and 2 for missing, incomplete, skipped, unsupported, timed-out or review-only evidence.

## Direct job generation

The original offline interface remains available. It writes auditable CMD files without requiring a lab configuration:

```sh
mkdir kit
python3 lab.py query --output kit/query.cmd
python3 lab.py sqlite wal   --run-id wal   --output kit/wal.cmd
python3 lab.py sqlite crash --run-id crash --output kit/crash.cmd
```

`provision.py fetch sqlite` performs the next step automatically. To build manually instead, copy the SQLite test executable and the full matching `mptest` folder into the kit. Build from a complete [SQLite source distribution](https://sqlite.org/download.html) with `nmake /f Makefile.msc mptester.exe` in a Visual Studio developer prompt. Use a fresh copy of the same kit for each OS. Run the following from the writable kit directory in either guest.

```bat
call query.cmd > inventory.txt 2>&1
call wal.cmd
call crash.cmd
```

On Windows with Python installed, add `--run` when generating a job to run it immediately. Without `--output`, the generator prints the job for review. Use simple ASCII directory names and local drives. The job searches its directory first, then PATH. Include the SDK and kit tool directories in PATH when installed elsewhere. Discovery proves only that a file exists.

Copy the kit back with its `run-*` directories. Never put production data in these directories. SQLite deletes its database on startup. Each job creates a new directory and refuses reuse, except fio verification which needs its write phase.

```sh
python3 collect.py kit --system WIN11_BUILD --expect wal/wal crash/crash > windows.json
python3 collect.py candidate --system LIBERNT_SHA --expect wal/wal crash/crash > candidate.json
```

Guest exit codes are 0 for completed commands, 1 for command failure and 2 for missing prerequisites or a reused directory. Capture both output streams of the launcher as well. The collector returns 0 for checked passes, 1 for a failure, 2 for missing or incomplete results or required manual review. It parses SQLite summaries and hashes the logs and local kit tools. A missing PATH-only binary hash must be supplied separately. A successful invocation alone never establishes a clean verifier log.

## Generate a batch

```sh
python3 batch.py storage-kit --portable wal crash fs --disposable
python3 batch.py app-kit --apps first-probe.exe second-probe.exe --disposable --layer basics
```

Choose only profiles whose prerequisites you can supply. Place the tools, DLLs, self-testing EXEs and data beside the generated scripts. Launch `run.cmd` in a fresh kit. It records discovery and all job return codes under `batch-results`, continues after a failed job and exits nonzero if any job failed. A guest hang still requires an external timeout when the batch is launched manually. Copy the entire kit back. The collector expects a separate `.status` file next to each log because child processes may retain the log handle briefly after the parent exits.

## Provisioning tool binaries

`provision.py` downloads and stages the redistributable tools from their official sources, pinned by SHA-256, and writes a manifest with versions, hashes and licenses. Nothing is ever downloaded inside a guest: provisioning happens on the operator host into the kit directory.

```sh
python3 provision.py list --kit kit           # inventory: present/missing/staged per tool
python3 provision.py fetch fio --kit kit      # download the official fio MSI, extract fio.exe
python3 provision.py fetch sqlite --kit kit   # download SQLite sources, cross-build mptester.exe
python3 provision.py fetch all --kit kit --manifest kit/manifest.json
```

Pipelines per tool:

| tool | pipeline | result |
|---|---|---|
| fio | official MSI from the axboe/fio GitHub release, extracted with 7z | `fio.exe` in the kit |
| sqlite | SQLite source + amalgamation from sqlite.org, cross-built with the zig C compiler (downloaded and hash-verified into the toolchain cache) | `mptester.exe` plus the `mptest/` scripts in the kit |
| fs | FileSystemTest sources pinned to a commit, plus boost 1.76, cross-built with zig c++ for x86-windows after mechanical portability patches (MSVC-only extensions replaced by standard C++; no test logic changes) | `FileSystemTest.exe` in the kit |
| traffic | Microsoft ships compiled `ctsTraffic.exe` binaries in the upstream repository itself under `Releases/<version>/<arch>/`; provisioning downloads the pinned source archive and extracts the official x64 binary — no toolchain needed | `ctsTraffic.exe` in the kit |
| app | the official SDK-installer MSI is downloaded from Microsoft's own CDN (URL pinned under the current SDK release layout, sha256 cross-confirmed) and the guest runs `msiexec /qn` inside the disposable machine; nothing Microsoft-owned is redistributed in the kit | `appverif.msi` in the kit |
| heap | the X64 Debuggers And Tools feature MSI of the **Windows 10 SDK (19041)** is downloaded from Microsoft's own CDN — pinned to that release on purpose because Microsoft documents that the umdh.exe shipping in the Windows 11 SDKs captures no allocation stacks at all (KB "The UMDH Tool Generates Warnings"), measured on this lane against a correct +ust arming; its cab members carry hashed `filXXXX` names the File table normally resolves, so instead of executing any installer the pipeline extracts every cab and identifies `umdh.exe`, `gflags.exe`, `dbghelp.dll` and `symsrv.dll` by their pinned content sha256 — deterministic, self-verifying, nothing Microsoft-owned redistributed beyond the provisioned kit | the four debugger files in the kit |
| canaries | `avcanary.c`, `leakcanary.c` and `fsvol.c` are kit-owned sources in this directory, cross-built with zig cc: the application-verifier positive control (proves the verifier chain loaded in-process), the umdh positive control (leaks a recognizable allocation stream on a timer) and the per-volume filesystem labeler of the multi-filesystem fs lane (reports the API-reported filesystem type of every mounted volume) | `avcanary.exe`, `leakcanary.exe`, `fsvol.exe` in the kit |
| power | PwrTest rides inside the WDK feature MSIs whose installable content lives in hashed sibling cabs — themselves stable CDN objects; the pin is the single six-megabyte cab carrying the x64 `pwrtest.exe` instead of the multi-gigabyte WDK layout, and the member is identified by pinned content sha256 exactly like the debuggers pipeline | `pwrtest.exe` in the kit |

Large builds need several GB of scratch (boost alone extracts to ~700 MB). `provision.py` honors `TMPDIR` for its scratch location and keeps zig caches inside the scratch tree, so operators on small root filesystems should export `TMPDIR` to a large volume first.

The Microsoft components (verifier.exe, umdh.exe, pwrtest.exe) are licensed operating system or SDK/WDK components and cannot be redistributed. verifier.exe already ships in System32 on every Windows install; `appverif.msi` and the debuggers MSI are provisioned from Microsoft's CDN as described above and installed inside the disposable guest at job time. The MSI install needs an unfiltered administrator token: the lane uses the `EnableLUA=0` image produced entirely in userland by `machines/mknoalu.py` (the measured blocker was MSI error 1925 / main-engine-thread 1603 in a UAC-filtered session).

Supply-chain rules: every download URL is pinned in the script with its SHA-256; a mismatch aborts before anything is written to the kit. The toolchain cache defaults to `~/.cache/libernt-verification-toolchain` and never enters the kit or the guest.

## Portable workloads

```sh
python3 lab.py fs quiet --disposable --run-id fs --output kit/fs.cmd
python3 lab.py fs quiet --disposable --case 42 --run-id fs42 --output kit/case42.cmd
python3 lab.py compare --logs reference/run-fs/cases.txt candidate/run-fs/cases.txt
python3 lab.py traffic listen --peer 192.168.50.2 --run-id listen --output kit/listen.cmd
python3 lab.py traffic connect --peer 192.168.50.2 --run-id client --output kit/client.cmd
python3 lab.py fio write --run-id disk --output kit/write.cmd
python3 lab.py fio verify --run-id disk --output kit/verify.cmd
```

Use identical empty scratch volumes for FileSystemTest. Compare only completed runs with nonempty captures. Exit 1 shows a unified diff, 2 flags empty captures or usage errors. Review `details.txt` separately. For ctsTraffic, start the listener on its own isolated address first. Use a second VM on the same lab network for the client. Loopback only measures the local stack. For fio, preserve the scratch disk across a real reboot between write and verify. Use identical fio builds. The job never selects a device or repartitions a disk.

The lab runner exposes low-level `traffic` profiles `listen` and `connect` plus a self-contained `loopback` profile that runs the server and client inside one guest with `-verify:data`: ctsTraffic validates every byte in both directions and exits nonzero on any API failure, premature close or integrity mismatch, so the client's exit code and statistics are a checked oracle signal. Full duplex orchestration across two peers — readiness, stop control and role reversal — is still reported as `unsupported` rather than approximated by one endpoint.

Traffic lane status, measured: on Windows 11 the loopback profile passes (2 connections, 1 MiB per direction, zero network/protocol errors — the reference capture is in the run evidence). On LiberNT the official binary fast-fails at startup with exception c0000409 before producing output. Root cause, traced through wine relay logging and the ctl source: `ctl::ctSocketExtensions` loads eight mandatory Winsock extension functions through `SIO_GET_EXTENSION_FUNCTION_POINTER` (TransmitFile, AcceptEx, GetAcceptExSockaddrs, TransmitPackets, ConnectEx, DisconnectEx, WSARecvMsg, WSASendMsg) — only the ninth, RIO, tolerates failure, and only with WSAEOPNOTSUPP. A guest that answers any mandatory query with an error kills the process through wil's failfast. The traffic oracle reads exactly this signature out of the serial capture and reports it as the failure reason instead of a bare nonzero exit.

## Per-case, per-filesystem comparison against Windows 11

Use a disposable guest with only test media attached. Disconnect network drives and host shares first. The job scans all responding drive letters, including the system drive. Each volume must allow a fresh `\fsprobe-<run-id>` directory. The job stops if creation fails. Stage `fsvol.exe` in the kit alongside the generated command file.

FileSystemTest prints one `(Case NNNNN) OK|KO` line per check, which makes per-check comparison possible instead of totals. The fs lane exercises **every mounted filesystem by default**, not only the payload volume: the job scans drive letters, labels each volume with its API-reported filesystem type through the kit `fsvol.exe` tool into `volumes.txt`, and runs the full case matrix once per volume into per-letter `cases-<L>.txt` files. On LiberNT the valpipe adapter ships a multi-partition payload for this lane (the `VALPIPE_MULTIFS` opt-in the runner sets automatically): the kit FAT32 stays in partition 1 at the standard offset, and NTFS, btrfs primaries plus exFAT and ext4 logical volumes join it, so one guest boot mounts every writable filesystem the tree ships. The partition geometry is measurement-driven — btrfs never mounted as a logical volume while the same content mounted as a primary, so btrfs holds a primary slot; exFAT is proven in the first logical position.

The oracle checks each drive letter against its own filesystem baseline. Missing or empty results for any reported volume prevent a pass. A confirmed regression takes precedence over a missing result on another drive. The correct outcome of many cases is filesystem-dependent, so each filesystem type is compared per case against its own Windows 11 baseline — `fs-baseline-cases-<fstype>.txt` in the kit, harvested from a Windows 11 run of this same lane (the legacy single `fs-baseline-cases.txt` still applies to NTFS). Filesystems with no Windows counterpart — ext4 and btrfs, by definition — still execute their full matrix and harvest it as evidence, contributing `review` notes rather than verdicts. The lane verdict is `failed` when any baselined filesystem regresses per-case, `passed` when every baselined filesystem is at parity, and `review`/`incomplete` otherwise. Same-type volumes must agree with each other; divergent letters of one filesystem type are evidence of volume-dependent behavior and never merge silently.

* A case KO on Windows but OK on LiberNT, or KO on both, is not a failure: the test author's expectation does not match Windows 11 either.
* A case OK on Windows but KO on LiberNT is a regression — a real behavioral divergence — and the verdict is `failed` with the diverging filesystem and first case number in the reason.
* Without a baseline for a filesystem the most the oracle reports for it is a `review` note, never a pass.

Typical workflow: run `fs quiet --disposable` on the windows target first — the Windows job probes its own mounted volumes the same way — copy each harvested `cases-<L>.txt` into the LiberNT kit as `fs-baseline-cases-<fstype>.txt` named after the filesystem `volumes.txt` reported for that letter, then run `fs quiet --disposable` on the libernt target.

## blkdebug guest orchestration

The blkdebug profiles (`read`, `write`, `flush`, `sector`, `second`) execute inside the guest. The runner generates QEMU blkdebug rules for the profile (same rule language `blkdebug.py` smoke-tests on the host), passes them to the machine adapter through `VALPIPE_BLKDEBUG_RULES`, and valpipe attaches an additional FAT scratch disk through the blkdebug fault-injection filter. The guest job discovers the disk by its `SCRATCH.MRK` marker file rather than guessing enumeration order, then runs a write/read matrix in which every operation logs its own outcome: the matrix must complete even when the injected fault fails one of the writes.

The oracle grades survival and correctness, not the absence of errors. Clean error lines are expected evidence that injection fired; the verdict is `passed` when the matrix ran to its end marker, the system kept executing, and data written before the fault reads back intact. A matrix that never completes means the guest crashed, hung or its storage stack broke down — `failed`. An adapter that ignores the rules variable records no blkdebug attachment and the verdict is honestly `incomplete` rather than a silent pass without injection.

## Windows 11 jobs

These are examples for a disposable test machine only. Create a clean checkpoint, ensure there are no pre-existing verifier settings and check that rollback works from the host. Run elevated where required. Use one compatible, independently installed non-boot test driver at a time. Never replace Windows system files. The generator cannot establish driver compatibility, image signing, boot criticality or isolation.

```sh
python3 lab.py driver query --os win11 --run-id before --output kit/before.cmd
python3 lab.py driver standard --os win11 --disposable --target sample.sys --run-id standard --output kit/standard.cmd
python3 lab.py driver systematic --os win11 --disposable --target sample.sys --run-id systematic --output kit/systematic.cmd
python3 lab.py app basics --os win11 --disposable --target probe.exe --run-id basics --output kit/basics.cmd
python3 lab.py heap snapshots --os win11 --disposable --run-id leak --output kit/leak.cmd
python3 lab.py power s3 --os win11 --disposable --run-id sleep --output kit/sleep.cmd
```

* Driver jobs arm one boot, reboot, run the exercise and reset. A pass needs the requested profile flags, a positive load count for the named driver, a successful exercise and query, and reset code 0 or 2. Unknown report formats require inspection. Never replace system files or target boot or storage drivers.
* Application jobs enable the selected tests, run the EXE, export the log and disable the tests. A pass requires a verified session, successful process exit and cleanup, and no verifier stops. Detached GUI runs require review.
* Heap jobs are self-contained positive controls: the kit carries `leakcanary.exe`, which leaks a recognizable allocation stream in two timed bursts. The generated job arms user stack traces on the image name with `gflags /i +ust` (UMDH only records allocation stacks for processes created after the arming), launches the target through powershell so the exact pid is captured at creation, snapshots with `umdh -p` before and after the second burst, diffs the two snapshots, then disarms and cleans up. The oracle passes only when the delta surfaces the leaked growth — a lane that cannot show a leak it planted itself cannot claim usable. `--target other.exe` substitutes another kit-local binary for real hunts.

For larger campaigns, use `machines/extract_lnt_tree.py` and
`machines/build_tree_payload.py` to pack the system32 tree from a CI image.
Set `XSHELL_PAYLOAD_IMAGE` to attach it as a snapshot. In a lab profile,
`treecopy` stages the tree under `C:\lnt`. Use `path` and `args` to select
the program and workload. Give binaries that share a Windows process name
an isolated name using `copyfrom`. The `gui` option captures startup evidence
for programs that require termination. A quiet log alone cannot establish
functional success.

Power lane status, measured on the Windows 11 xshell lane: qemu/q35 exposes no S3 to the guest even with `ICH9-LPC.disable_s3=0` — the capability dump reads `SystemS3StateSupported = 0` either way — while S4 hibernate plus RTC wake is offered (`SystemS4StateSupported = 1`, `RtcWakeSupported = S4`). A nonzero pwrtest exit on a platform not advertising the target state is graded `unsupported` from the language-independent SYSTEM_POWER_CAPABILITIES dump the tool prints before failing, so a virtual platform boundary never masquerades as a lane failure. For the positive cycle the lane drives s4: hibernation powers the guest off and terminates qemu by design, and the adapter relaunches the same machine once — the documented KVM resume path — letting the bootloader resume from hiberfil while the reverse xshell reconnects across it exactly as across a verifier reboot. The measured cycle: the guest hibernated mid-job, qemu exited, the relaunched machine resumed, and pwrtest finished `No.1 of 1 Transition -- Complete` with rc 0 and resume telemetry in the harvest (BiosInitTimeMs 1121 — the relaunch boot itself — DriverWakeTimeMs 249) — graded passed by the completion-marker oracle calibrated on that first real capture.

Heap lane status, measured on the Windows 11 xshell lane: the positive control leaks 200 blocks of 4096 bytes in a timed second burst and the harvested snapshots count 204 size-0x1000 entries before the burst and 404 after, with the delta carrying `+ c8000` bytes — 819200, exactly 200 times 4096 — under a real captured backtrace. The oracle passes only on that shape: control execution proven by the canary self-report, growth proven by the diff, attribution proven by both. Every weaker shape fails informatively: a flat delta against a proven leak is a capture-pipeline failure, and growth without the control report is unattributable.

* UMDH is armed and measured by the job itself: `gflags /i +ust` on the target image before launch, the exact pid captured through powershell at process creation, `_NT_SYMBOL_PATH` pointed at the Microsoft public symbol server (without ntdll public symbols the snapshot degrades to a partial listing — measured), and a positive-control leak planted between the two snapshots so the oracle passes only when growth it planted itself surfaces in `delta.txt`. The pinned umdh is the Windows 10 SDK build per the Microsoft-documented Windows 11 SDK umdh defect. PwrTest requires supported S3, a wake source and external recovery. It can suspend the whole machine.
* HLK Studio discovery is informational. Follow the controller workflow in the SDD. This kit does not install or schedule HLK; the `hlk/device-fundamentals` lab profile currently resolves to `unsupported` until controller automation is implemented.

## Disk fault injection

```sh
python3 blkdebug.py write --second --out second.ini
python3 blkdebug.py read --sector 8 --out sector.ini
python3 blkdebug.py flush --out flush.ini
```

For a guest test attach a **second**, disposable raw data image using the rule, for example
`-drive if=none,id=testdisk,format=raw,cache=writeback,file=blkdebug:second.ini:scratch.raw -device virtio-blk-pci,drive=testdisk`.
Select an emulated controller with a known working driver on both guests. Use a plain raw image for the control. A rule can trigger during discovery or mount. Record which request consumed it before interpreting workload results. The second-event state transition counts events before sector filtering. Only the injected I/O fails once. Host smoke tests never open a supplied disk.

The blkdebug host rule generator and smoke test are implemented in `blkdebug.py`. Guest orchestration is implemented for all five lab profiles: the runner generates the qemu second-disposable-scratch wiring, the guest job exercises reads, writes and flushes against the scratch disk while the rule is active, and the oracle passes only when the guest survived with the expected error-propagation evidence. Suite evidence on the LiberNT lane: 5/5 profiles passed under active injection with clean shutdowns.
