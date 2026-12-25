# Machine adapters

`valpipe.py` executes one dependency-free verification-kit job in a disposable LiberNT QEMU guest. It is a machine adapter: it neither interprets the job verdict nor replaces `collect.py`.

```sh
python3 machines/valpipe.py --job FILE.cmd --kit DIR --results DIR --timeout SECS [--image PATH] [--workdir DIR]
```

## Wire contract

- `--job` is a simple ASCII `.cmd` file. It is copied to the payload root. `launcher.cmd` is reserved and cannot be the job name.
- `--kit` is copied recursively to the same payload root. Put every tool, DLL, test script and data file the job needs in this directory. Symlinks, FAT-illegal names, case-insensitive duplicate names, a root `launcher.cmd`, and a root `RESULTS` entry are rejected.
- `--results` must be absent or empty. This prevents stale artifacts from being read as a fresh pass.
- `--timeout` is the hard guest budget in seconds. The adapter terminates only the QEMU process it started.
- `--image` is the read-only master OS image. The default is the validated amd64 CI master in `/home/xor/reactos/work/lnt-master-store/os-master-adaaef50347.qcow2`. The adapter always boots a qcow2 overlay backed by that image and never opens the master writable.
- `--workdir` is fixed scratch space for the overlay, payload image and serial log. The scratch files are removed after harvesting. `/home/xor/reactos/work/valpipe-work` is the default.

The payload is a raw disk with one MBR FAT32 partition at LBA 2048 (byte offset 1 MiB). QEMU attaches it as removable USB storage. The system image is IDE/AHCI. LiberNT `applaunch` is enabled by the SMBIOS OEM string `libernt.applaunch`; at logon it locates `launcher.cmd`, executes it, and emits `APPLAUNCH_*` lines on the serial log.

The generated launcher captures the job streams as `RESULTS/job.stdout.txt` and `RESULTS/job.stderr.txt`, records `RESULTS/job.exitcode`, writes `EXIT_ZERO` or `FAILED` to `RESULTS/job.status`, writes `RESULTS/DONE.TXT`, and requests a two-second graceful shutdown. FAT8.3 case folding can uppercase short names in the harvest; comparisons are case-insensitive.

After the VM exits or is stopped, the adapter compares every payload file with the pre-boot content manifest. New and modified files are copied to `<results>/harvested`, preserving payload-relative paths. This captures both `RESULTS` and `run-*` job output directories without copying unchanged tools. Deleted payload files are listed in `harvest-manifest.json`.

## Exit status

- `0`: the complete launcher contract was harvested. This means the job process returned and completion files exist; it does **not** mean the job passed. Inspect the job's own `.status` files and logs.
- `1`: applaunch/the launcher ran, but required completion or result files are missing, or the post-run payload cannot be harvested.
- `2`: prerequisites are missing, memory or the QEMU lane is unavailable, QEMU cannot start, or applaunch never reaches the payload control channel.

`result.json` is written for every run that can allocate the results directory. Required top-level keys are `status`, `boot_seconds`, `evidence_paths`, `sha256`, and `serial_tail_summary`. `boot_seconds` is host wall time from QEMU start to the first `APPLAUNCH_BEGIN` serial line. `sha256` covers every harvested regular file and the serial log. Additional keys record the exact QEMU argv, applaunch timing, termination action, job exit code, harvested file metadata, status-file contents, missing/invalid completion files and fatal/noise counters from the serial log.

## Firmware and lane notes

The default is the OVMF 4M pflash UEFI lane with a throwaway variables file, matching the historical validation pipeline and avoiding SeaBIOS x86-emulator noise. `VALPIPE_FIRMWARE=seabios` selects QEMU's PC/AT BIOS lane instead. Do not use a firmware selection merely to explain a guest failure; record it in the evidence.

On LiberNT validation hosts the adapter checks QEMU process occupancy and lane files under `/home/xor/reactos/work` (`VALPIPE_LANE_DIR` overrides that directory). It refuses parallel VMs and creates `lnt-guest-lane.lock` with its numeric PID while running. Legacy lane files without a numeric live owner are noted in `result.json`; actual QEMU occupancy remains the hard exclusion. Never kill a QEMU process not started by the adapter.

## `xshell.py`: Windows 11 reverse shell

`xshell.py` executes one kit job in a disposable Windows 11 guest over the reverse-xshell channel used by `w11run2nic-gz.sh`:

```sh
python3 machines/xshell.py --job FILE.cmd --kit DIR --results DIR --timeout SECS \
    [--image PATH] [--workdir DIR] [--keep-vm] [--memory MIB] [--smp N]
```

The default image is `/home/xor/win11vm/win11-cleanbase.qcow2`, backed by `win11-debloated.qcow2`. Other reverse-xshell-capable checkpoints such as `w11repaired.qcow2` or `win11-nodefender-base.qcow2` can be selected with `--image`. The adapter always creates a qcow2 overlay in `--workdir`; it never modifies a backing image. `--workdir` defaults to `/home/xor/reactos/work/xshell-work`, and run scratch is deleted after evidence is copied unless `--keep-vm` is set.

The stock image runs every xshell process as a UAC-filtered administrator at medium integrity: `verifier.exe` arming exits 1 with "operation requires administrator privileges" and silent elevation is impossible (EnableLUA=1, ConsentPromptBehaviorAdmin=5, the secure-desktop prompt has nobody to approve it). The elevated variant is an overlay whose SOFTWARE hive carries `EnableLUA=0`, produced offline and entirely in userland by `mknoalu.py` (qemu-storage-daemon FUSE export of the NTFS partition slice, ntfsprogs extraction, a verified inline patch of the vk cell, write-back with readback verification — no sudo, no nbd, no image boot). Select it with `--image` or `XSHELL_BASE_IMAGE`; a machine entry in the lab can pin it through the machine-level `env` object. On that image the xshell session is high integrity (S-1-16-12288) and verifier arming succeeds — measured in probe5: level 0x001209bb with 11 enabled flags and the target driver named. Note verifier.exe exits 2 on a successful state-changing operation; the generated driver jobs accept 0/2 and treat 1 as failure.

QEMU uses q35/KVM, OVMF 4M pflash firmware, a throwaway variables file, one e1000 NIC on `10.0.2.0/24` for xshell and a second on `10.0.3.0/24` for link-sensitive tests. It runs headless, logs serial to `xshell-serial.log`, and exposes the historical monitor socket `/home/xor/win11vm/mon-w11run.sock`. The adapter verifies real `info status` and `info network` monitor responses before accepting the guest connection.

The guest connects outward to `10.0.2.2:2324`; the host listener is bound on `127.0.0.1:2324`. That port serializes all Windows xshell work. The adapter owns `/home/xor/reactos/work/win11-xshell-lane.lock` with a numeric live PID: first the adapter PID, then the QEMU PID. A legacy `win11-lane.lock` is treated as a foreign lane and left untouched. A `lnt-guest-lane.lock` is recorded but may coexist; total QEMU occupancy is still limited to one other VM. `XSHELL_LANE_LOCK` can relocate the xshell lock for controlled tests. The adapter never kills a foreign VM or removes a foreign lock.

Kit staging matches the valpipe name rules, rejects symlinks and case-insensitive collisions, reserves root `launcher.cmd` and `RESULTS`, requires ASCII job text, and packs the job plus kit into a SHA-256-verified ZIP inside a gzip stream. The gzip stream is uploaded as base64 through `B64:` cmd batches in 192 KiB raw chunks, decoded and extracted under `%USERPROFILE%\lntkit`, and verified by file count and ZIP hash. A generated `cmd.exe` launcher runs the job under the interactive `apitest` user and writes `RESULTS/job.stdout.txt`, `job.stderr.txt`, `job.exitcode`, `job.status`, `launcher.log`, inventory files and `DONE.TXT`.

The channel survives a guest reboot. The guest `xshell5.ps1` client loops forever and redials after every disconnect, so when a job reboots the machine (the driver-verifier lifecycle needs exactly that) the adapter re-accepts the reverse connection with a fresh banner handshake and keeps polling the same workspace — the qcow2 overlay persists guest state across the reboot. A job orchestrates the second phase itself: phase one registers a continuation batch in `HKCU\...\Run` (executed at the autologon that follows the reboot) and the continuation writes the completion contract files the pre-reboot launcher can no longer write. The probes that pinned this down are in `verify-evidence/reboot-orchestration-proof`: reconnection after 143 seconds of reboot, continuation completion in the harvest. Write the continuation through certutil-decoded base64 — cmd.exe escaping provably mangles echoed redirection sequences (`2>&1` loses the trailing digit).

Completion is polled over `PS64:` PowerShell control commands. The channel is strictly sequential and every response ends in a terminator line (`===EOF===`); when a command deadline expires mid-response the adapter drains the remainder to that terminator so later control commands stay aligned, and only declares the channel dead when the drain itself fails. `--timeout` is the hard QEMU budget; the adapter reserves up to about 100 seconds at the end for harvest and VM shutdown. A job that misses its execution deadline is stopped with `taskkill /T /F` through the recorded guest PID, then the adapter harvests partial results and returns incomplete. A complete required set is `/RESULTS/DONE.TXT`, `job.exitcode`, `job.stdout.txt`, `job.stderr.txt`, `job.status` and `launcher.log`.

Harvest enumerates the guest workspace, hashes every remote file, skips files unchanged from the uploaded kit, downloads new/modified files in verified batches, and preserves workspace-relative paths under `<results>/harvested`. Small files are batched to avoid one PowerShell process per file; larger files use 8 MiB verified chunks. `harvest-manifest.json` records new, modified and deleted files plus per-file errors. `result.json` follows the valpipe schema shape and adds monitor/channel timing, upload metadata, completion checks and console-tail summaries.

Exit status is `0` when the required completion files harvest cleanly, even if the job's own exit code is nonzero; the job oracle belongs to the job files and `collect.py`. Exit `1` means the guest/control channel ran but the job or harvest is incomplete. Exit `2` means prerequisites, lane arbitration, QEMU, the monitor or reverse channel failed before a harvestable job. `--keep-vm` is diagnostic only: it leaves QEMU, the overlay, monitor socket and lane lock for manual inspection; a later run still creates a fresh lane rather than reusing that VM. `--memory` defaults to 3072 MiB (`XSHELL_MEM`) and is capped at 4096; `--smp` defaults to 2 (`XSHELL_SMP`) and is capped at 4 on the shared host.
