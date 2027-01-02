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

### Application Verifier inside LiberNT

The same `app` tool also runs the other way: the Microsoft verifier engine
inside the LiberNT guest itself, checking LiberNT system applications. There
is no appverif.exe on LiberNT, so the generated job arms the documented IFEO
values directly after copying the operator-provisioned provider DLLs into
System32, and the AVRF engine reports stops on the serial console instead of
an export.xml. `provision.py fetch app` stages both artifacts from the one
pinned SDK payload: appverif.msi for the Windows lane and the x64-*.dll
providers (identified inside the hashed MSI cabs by content sha256) for this
lane. lockscanary.exe rides the kit from the canary build and is mandatory:
the job runs it under Locks arming as a positive control, and its death in
`VERIFIER STOP 0x210` is the enforcement proof — a control that survives
means the chain never enforced and every quiet target log in the same run is
a false clean, which the oracle reports as incomplete, never passed.

```sh
python3 lab.py run --lab lab.json --tool app --profile basics --target libernt
```

The lane has exactly one validated configuration: full Basics minus Locks
(VerifierFlags 0xA22F); lowres and cuzz are rejected until their bits are
measured. The Locks layer is structurally unusable at process scope on
LiberNT — winesync kernel32 enters a statically initialized critical section
inside DLL_PROCESS_ATTACH, so every Locks-armed process dies in the loader
before application code runs. That is also what makes the positive control
cheap: lockscanary never reaches main() either, so its death proves loader
enforcement, not application behavior. The measured matrix and dispositions
live in the SDD phase-D decision record.

The driver example writes to NUL using the Windows inbox driver as a
control. Use a compatible, signed, non-boot LiberNT driver already
installed in a dedicated guest. Put a trusted `exercise.cmd` in driver-kit
that exercises the device after reboot, checks the result and exits
with zero on success.
Use `%~dp0` to locate any helper files. Pass its exact SYS basename to
`--target`. Copying a SYS into the kit does not install it.

For example, prepare a disposable Windows 11 test guest with the
test-signed LiberNT `kmtest_drv.sys` registered as a demand-start service.
Enable test signing in the disposable lab and use a trusted test certificate.
Keep the matching kmtest.exe in the same directory as the driver. The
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

For a real VM set the machine type to `script`, supply `kit_dir` and use
`machines/xshell.py` for Windows 11 or `machines/valpipe.py` for LiberNT.
Map each target to its machine and optionally identify the device.

* `type` is `script`, `exec` or `null`. `enabled: false` makes every job using the machine resolve to `skipped` with the reason recorded.
* `os` is `win11`, `libernt` or `host`. A target may override it with `win11` or `libernt` when the target identity is more specific than the machine. `arch` and `version` record the machine architecture and exact OS build or LiberNT commit in every result.
* `disposable: true` is the explicit authorization required by destructive driver, application-verifier and power profiles. It may be set on the machine, target or individual profile arguments.
* `tools` is optional provisioning metadata. An entry with `available: false` blocks resolution before dispatch and supplies the missing-prerequisite reason. If no entry exists, the generated job still probes the executable in the guest and the adapter can report prerequisite failure.
* `env` is an optional string-to-string object passed to the adapter process environment. The xshell adapter uses it to select the boot image (`XSHELL_BASE_IMAGE`) or relocate the lane lock; tool-specific wiring in the runner (such as blkdebug rules) takes precedence over colliding keys.
* Timeout precedence is profile, machine, then `defaults.timeout` (300 seconds when omitted). The runner enforces the timeout around every adapter invocation.

A tool entry selects its default target and the profiles enabled for suite use. Profile `arguments` use `file` for a driver or EXE, `case` for FileSystemTest, `peer` for ctsTraffic, `pid` for UMDH and `disposable` for a profile-specific destructive authorization. An explicitly requested `run --tool ... --target ...` may use a target without a suite default, but required arguments still come from the matching configured profile.

## Machine adapters

The `null` type is built in. It does not execute anything. It writes `null-job.txt`, empty or fixed adapter streams, and a simulated pass. Use it only for runner tests and dry-run demonstrations.

The `exec` type runs the job on the host through `cmd.exe`. It is supported only on a Windows host; on other hosts resolution reports `unsupported` without crashing. The runner copies the audited job into the configured kit, runs it there and captures the command streams. It does not provision binaries or copy the guest `run-*` evidence back into the results directory.

For a `script` machine, see the [adapter contract and exit codes](machines/README.md).
Provide `outcome` (alias `status`), `reason`, `version` or `versions` and
`artifacts` (alias `evidence_paths`) relative to the adapter results directory.
An exit of 0 without workload evidence requires review.

## Results, resume and collection

Each run under `results/<run-id>` has a selection manifest (`run.json`), a
`summary.json` and per-profile state, results, job, streams and adapter
evidence. Multi-phase jobs keep separate directories such as
`fio-persist/write` and `fio-persist/verify`.

Repeat the same command to resume incomplete phases. Completed phases
(including failures) are immutable. Use a fresh ID to retry them or change
the machine, tools, target or workload. For fio, keep the scratch disk
across a real reboot between write and verify. The adapter owns this step.

`collect --lab ... --run-id ...` regrades saved evidence offline and writes
`collect.json`. Exit 0 means all passed, 1 indicates a failure, and 2 means
the evidence is incomplete or needs review.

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

Provisioning extracts fio with 7z, builds SQLite mptester, FileSystemTest
and the kit controls with Zig, and extracts the upstream x64 ctsTraffic.
Allow several GB in `TMPDIR`. The toolchain cache stays on the host.

Use a disposable administrator guest for the Application Verifier and
Debugger Tools MSI installs. The kit pins SDK 19041 for UMDH and extracts
PwrTest from the WDK. Driver Verifier ships with Windows. Keep Microsoft
components in your private lab and follow their licensing terms.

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

Keep the peer address and the provider configuration with both traffic logs.
Use the same workload on each OS and distinguish connection errors from content errors.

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

## NTFS dismount after a media flush error

Build `ntfstestimg` and `ntfs_apitest`. From the build directory, start
the helper in a separate terminal on the QEMU host.

```sh
python3 ../scripts/verification/ntfs_dismount.py ntfstest.img
```

Add the printed drive and device arguments to one headless QEMU boot.
The helper serves a private, memory-backed view of the scratch disk over
a local Unix socket. Leave the boot disk and test payload on their usual
devices. Make sure the guest has only one volume labelled `NTFSTEST`.
Run the test as an administrator from another volume, then shut down.

```bat
set NTFS_FLUSH_RETRY=1
ntfs_apitest.exe DismountFlushRetry
```

The first 4 KiB pattern arms the fault. The disk rejects every media
flush with EIO until it sees the replacement pattern in the same block.
LiberNT should return `STATUS_IO_DEVICE_ERROR`, allow the original file
handle to read and write, and accept a second dismount on the original
volume handle. The helper must observe a successful flush and a new read
of the replacement data. Check both the guest result and the helper exit
status. This test covers remount recovery. Power loss is outside its scope.

For the Windows 11 reference run, start the helper with `--windows`.
Windows completed the first dismount in this setup. The test checks that
the remounted file holds the original pattern, and the helper requires
evidence of a rejected flush before that read.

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
* Application jobs enable the selected tests, run the EXE, export the log and disable the tests. A pass requires a verified session, successful process exit and cleanup, and no verifier stops. Detached GUI runs require review. The kit carries two positive controls for this lane. `avcanary.exe` answers "did the chain load": it reports in-process whether verifier.dll and the provider DLLs are present before main() runs, so an empty export cannot masquerade as a clean verification. `lockscanary.exe` answers "does the Locks layer enforce": it enters a wine-style statically initialized critical section — born pre-linked, never passed through RtlInitializeCriticalSection — which any NT10 verifier with the Locks tests armed must reject with stop 0x210. The behavior is measured identical on genuine Windows 11 and LiberNT, so a lockscanary run that exits cleanly under a Locks-armed arming proves the layer is not enforcing, and every clean log from that arming is a false clean. The default `static` mode is the positive control; `staticzero` isolates the trigger; `dynamic` is the negative control that must never stop.
* Heap jobs are self-contained positive controls: the kit carries `leakcanary.exe`, which leaks a recognizable allocation stream in two timed bursts. The generated job arms user stack traces on the image name with `gflags /i +ust` (UMDH only records allocation stacks for processes created after the arming), launches the target through powershell so the exact pid is captured at creation, snapshots with `umdh -p` before and after the second burst, diffs the two snapshots, then disarms and cleans up. The oracle passes only when the delta surfaces the leaked growth — a lane that cannot show a leak it planted itself cannot claim usable. `--target other.exe` substitutes another kit-local binary for real hunts.

For larger campaigns, use `machines/extract_lnt_tree.py` and
`machines/build_tree_payload.py` to pack the system32 tree from a CI image.
Set `XSHELL_PAYLOAD_IMAGE` to attach it as a snapshot. In a lab profile,
`treecopy` stages the tree under `C:\lnt`. Use `path` and `args` to select
the program and workload. Give binaries that share a Windows process name
an isolated name using `copyfrom`. The `gui` option captures startup evidence
for programs that require termination. A quiet log alone cannot establish
functional success.

PwrTest requires a supported state. Record the guest capability report and
wake evidence. For S4 the adapter restarts the same overlay once. UMDH
requires a matching process, symbols and a measured allocation delta.

Use the Microsoft public symbols for UMDH. Keep an external recovery
path for PwrTest because it can suspend the machine.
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
