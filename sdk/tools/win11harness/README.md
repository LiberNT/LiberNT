# Windows 11 validation harness

Black-box validation of LiberNT binaries on genuine Windows 11, without
keystrokes or a GUI. The harness boots a throwaway qcow2 overlay of a
Windows 11 reference image under qemu/KVM, drives the guest over a
reverse-connect command channel or a removable FAT payload drive, and
harvests results back offline. It is the reference implementation of the
project rule that behavior is validated against Windows 11 as a black box.

Nothing in this directory is needed to build LiberNT. Everything here runs
on the development host, except `xshell5.ps1`, which is baked into the
Windows image once.

## Safety contract

- The base Windows image is never booted directly and never opened
  read-write. Every boot uses a fresh qcow2 overlay chained on it; qemu
  opens backing files read-only by design.
- Overlays are disposable. Any machine state a job needs (notably the
  Application Verifier installation) is re-provisioned at every boot.
- The xshell channel is an unauthenticated plaintext command shell inside
  the guest. It exists for throwaway test VMs on qemu user networking
  only. Never expose the guest or the listener port to a real network.
- The harness never modifies the host outside its working directory and
  one monitor socket; it never kills a VM it did not start.

## Prerequisites

Host: Linux with KVM, `qemu-system-x86_64`, OVMF (`OVMF_CODE_4M.fd`),
Python 3 with `pyfatfs`, `qemu-img`, and — only for the elevation overlay
tool — `qemu-nbd` plus passwordless sudo for the nbd and mount operations
(the tool checks both and refuses loudly). Optionally `zstd`. No mtools
needed.

Deployment: the harness scripts expect to live in the image workspace —
the directory that holds the qcow2 images — because they resolve sibling
scripts, overlays, sockets and harvests relative to their own location.
Copy the contents of this directory into the workspace (for example
`~/win11vm`) once, and update the copies when the repository version
changes. Everything the harness writes lands in that workspace.

Guest image: a Windows 11 qcow2 the user owns, prepared once as follows.
LiberNT does not distribute Windows images; the steps below assume a
volume-licensed or evaluation installation the user is entitled to run.

### One-time image preparation

1. Install Windows 11 in qemu with an `apitest` user who is a member of
   BUILTIN\Administrators, and configure autologon (netplwiz or the
   `AutoAdminLogon`/`DefaultUserName`/`DefaultPassword` values under
   `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon`).
   Removing preinstalled applications ("debloating") is recommended but
   not required; it shortens boot to channel-ready in about 90–100 s on a
   fast host.

   Boot-to-channel timing is host-dependent and much worse than the fast
   case in practice: 9–15 minutes is normal on a memory-tight or heavily
   loaded host, and a first boot of a cold image lineage can exceed
   10 minutes even when the previous shutdown was clean. Always pass a
   boot timeout accordingly (`-t 1500`, not the 900 s default) until the
   timing of a new host is measured, and never treat a quiet 10 minutes
   as a failure by itself.
2. Bake the command shell into the image:
   - copy `xshell5.ps1` from this directory to `C:\xshell5.ps1` in the guest;
   - place `xshell.bat` in both startup folders
     (`C:\ProgramData\Microsoft\Windows\Start Menu\Programs\Startup` and the
     apitest profile's `Startup`) with the content:

     ```bat
     @echo off
     echo %DATE% %TIME% > "%USERPROFILE%\xshell-startup.log"
     start "" powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File C:\xshell5.ps1
     ```

   Both steps can be done offline with `qemu-nbd` while the image is
   powered off, or interactively in one booted session.
3. Verify before freezing: boot the image once more (still before it
   becomes the frozen backing) and confirm the reverse channel connects
   and answers a command. A boot that reaches the desktop without the
   channel means the startup wiring — not the harness, not the network —
   and an image frozen in that state yields overlays that all fail the
   same way; the wiring must be repaired in the image first. Then shut
   the guest down cleanly. From now on the image is the pristine backing
   file: record its hash and never boot it again directly.

### Per-run overlay with elevation (optional but usually needed)

UAC token filtering leaves every process of the autologon session,
including the command channel, at medium integrity: writes to HKLM and
`C:\Windows\System32` fail, and `msiexec` elevation cannot be answered
through synthetic input. `mk-noalu-overlay.sh` creates an overlay whose
SOFTWARE hive is patched offline with `EnableLUA = 0` (a four-byte inline
DWORD patch applied through `qemu-nbd`), so the very first boot already
runs the session with the full administrator token at high integrity:

```sh
cd ~/win11vm                             # the image workspace the scripts were copied into
./mk-noalu-overlay.sh myjob-overlay.qcow2
```

The script refuses to overwrite an existing overlay, never touches the
base image (backing files open read-only), and always disconnects the
nbd device before exit. Set `W11_BASE` if the backing image has a name
other than `win11-debloated.qcow2`.

## The two harnesses

### `run-w11-payload.sh` — batch validation through a FAT payload drive

The canonical harness. Builds a partitioned FAT raw image from a staging
directory, boots the overlay with the image attached as a removable USB
drive, runs `RUNTESTS.BAT` from the drive inside Windows, waits for the
guest to shut down, and harvests `RESULTS/` back offline with pyfatfs:

```sh
mkdir -p mystage
cp RUNTESTS.BAT target.exe mystage/        # everything the batch needs
./run-w11-payload.sh -s mystage -n myrun -t 1500
```

Outputs land in `myrun-harvest/` (plus a `.tar.zst` and sha256 when zstd
is available). A minimal batch writes results onto its own drive and
shuts the guest down; see `examples/RUNTESTS.BAT`. Useful options:
`-t` boot timeout, `-T` batch response timeout, `-m` guest RAM,
`--smp` vCPUs, `--no-wait` refuse instead of waiting for a free qemu slot. `w11payload.py` operates the payload image
manually (`create`/`list`/`harvest`) when a run must be inspected.

### `w11run2nic-gz.sh` — interactive command execution over reverse xshell

Runs individual commands or whole batch files through the reverse xshell
channel and streams output back, for jobs that need observation mid-run
(tasklist of a live process, multi-step arming) rather than batch
harvest:

```sh
./w11run2nic-gz.sh -e "whoami & echo %SESSIONNAME%"
./w11run2nic-gz.sh myjob.bat
./w11run2nic-gz.sh -u local.exe -e "C:\pl\local.exe arg"     # upload then run
./w11run2nic-gz.sh -g 'C:\pl\out.txt':local-out.txt ...      # download back
```

Protocol: the guest agent connects outbound to the qemu host alias
`10.0.2.2:2324`, so no inbound firewall rule or hostfwd is needed. The
host listens on `127.0.0.1:2324` — one lane only, never run two harnesses
concurrently. Banner `XSHELL5-READY`, then lines of plain command,
`B64:<base64 batch>` or `PS64:<base64 ps1>`, each answered with output
and `===EOF===`. `-k` keeps the VM running after the job; `w11sess.py` re-attaches to it.

## The Application Verifier workflow

Validating a binary under Microsoft Application Verifier proves behavior
under the reference implementation of the Windows runtime, not just
observable outcomes. Application Verifier is part of the Windows SDK;
`appverif.msi` is a Microsoft binary and is not redistributable — copy it
into the kit yourself, it is not in this repository.

Measured procedure (see `examples/appverif-job.cmd` for a job template):

1. **Install at every boot.** Overlay state does not persist, and copying
   `appverif.exe` plus `vrfcore`/`vfbasics` into System32 by hand leaves
   every layer "not registered". The working path is
   `msiexec /i appverif.msi /qn /norestart` inside the high-integrity
   guest; verify `%windir%\System32\appverif.exe` exists afterwards.
2. **Arm layers per binary name:**
   `appverif.exe -enable Exceptions Handles Heaps Leak Memory SRWLock Threadpool TLS -for target.exe`
   and check `arm-rc=0`.
3. **Run the real workload**, not a smoke test: the binary must do the
   task it exists for (a batch workload for a shell, a full format of a
   fresh virtual disk for a format utility).
4. **Prove attachment while the process is live:**
   `tasklist /m verifier.dll` must list the workload process, and
   `vrfcore.dll`/`vfbasics.dll` must be loaded in it. Without this proof
   a clean run says nothing.
5. **Export the log** (`appverif.exe -export log -for target.exe -with To=...`)
   and require zero violation entries.
6. **Positive control, once per harness setup**: arm a deliberately
   broken binary (for example one closing an invalid handle) and confirm
   the export contains a genuine violation record — layer, stop code,
   and the binary's own frames in the stack. Only then does "zero
   violations" carry meaning. Note the inverse control too: a double
   delete of a critical section and `CloseHandle(GetCurrentProcess())`
   are not detected by the locks layer even on Windows — do not use them
   as positive controls.
7. Export entries may flush only on normal process exit; a frozen or
   taskkilled violator can leave the export empty. Read the log session
   of the real PID, and let workloads exit cleanly.

## Troubleshooting

- No channel within the boot timeout: before suspecting breakage, raise
  the timeout — see the timing note in the image preparation section.
  Then check memory pressure on the host (heavy builds during boot cause
  flakes), then the guest-side logs — `xshell-startup.log` tells whether
  the startup batch fired, `xshell5.log` whether the agent started and
  connected.
- Never probe-connect to host TCP port 2324 (a `nc`-style connect, a
  health check) while a harness listener is waiting for the guest: the
  listener accepts the probe as if it were the guest, fails the banner
  check and exits, destroying the real wait. The guest retries forever,
  so a listener restarted afterwards still catches the channel.
- If Windows runs `chkdsk`/`Fixing (C:)` during boot, let it finish —
  repairs land in the throwaway overlay. It appears after any unclean
  shutdown in the booted lineage and can add many minutes on a slow
  disk; it is a delay, not a failure.
- Only one qemu guest uses a port-2324 lane at a time. When another qemu
  is already running on the host, the harness waits for it to finish
  (up to 30 minutes) instead of interfering; `--no-wait` turns that into
  a refusal.
- No `xshell5.log` at all means the startup mechanism broke: re-check the
  two Startup folders and that `C:\xshell5.ps1` exists.
- Privileged operations failing despite a completed harness run means the
  session is at medium integrity: the overlay in use was not made with
  `mk-noalu-overlay.sh`. Check the channel identity (`whoami /groups`
  shows `S-1-16-12288` at high integrity) before trusting results.
- qemu refuses to start with a backing-file complaint: some other qemu is
  using the overlay chain, or a previous run left a stale overlay booted.
  Never rebuild or repack an image while a VM uses it.
