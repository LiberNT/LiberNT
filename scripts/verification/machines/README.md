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
- Set `--image` to your read-only LiberNT master. The adapter boots a temporary qcow2 overlay.
- Set `--workdir` to scratch space for the overlay, payload and serial log. It is cleaned after harvest.

The payload is a raw disk with one MBR FAT32 partition at LBA 2048 (byte offset 1 MiB). QEMU attaches it as removable USB storage. The system image is IDE/AHCI. LiberNT `applaunch` is enabled by the SMBIOS OEM string `libernt.applaunch`; at logon it locates `launcher.cmd`, executes it, and emits `APPLAUNCH_*` lines on the serial log.

The generated launcher captures the job streams as `RESULTS/job.stdout.txt` and `RESULTS/job.stderr.txt`, records `RESULTS/job.exitcode`, writes `EXIT_ZERO` or `FAILED` to `RESULTS/job.status`, writes `RESULTS/DONE.TXT`, and requests a two-second graceful shutdown. FAT8.3 case folding can uppercase short names in the harvest; comparisons are case-insensitive.

After the VM exits or is stopped, the adapter compares every payload file with the pre-boot content manifest. New and modified files are copied to `<results>/harvested`, preserving payload-relative paths. This captures both `RESULTS` and `run-*` job output directories without copying unchanged tools. Deleted payload files are listed in `harvest-manifest.json`.

## Exit status

- `0`: the complete launcher contract was harvested. This means the job process returned and completion files exist; it does **not** mean the job passed. Inspect the job's own `.status` files and logs.
- `1`: applaunch/the launcher ran, but required completion or result files are missing, or the post-run payload cannot be harvested.
- `2`: prerequisites are missing, memory or the QEMU lane is unavailable, QEMU cannot start, or applaunch never reaches the payload control channel.

`result.json` is written for every run that can allocate the results directory. Required top-level keys are `status`, `boot_seconds`, `evidence_paths`, `sha256`, and `serial_tail_summary`. `boot_seconds` is host wall time from QEMU start to the first `APPLAUNCH_BEGIN` serial line. `sha256` covers every harvested regular file and the serial log. Additional keys record the exact QEMU argv, applaunch timing, termination action, job exit code, harvested file metadata, status-file contents, missing/invalid completion files and fatal/noise counters from the serial log.

## Firmware and lane notes

Use OVMF 4M (default) or set `VALPIPE_FIRMWARE=seabios`. Record the
firmware in the results. Set `VALPIPE_LANE_DIR` to a shared lock directory.
The adapter refuses concurrent QEMU runs. Let the active job finish.

## `xshell.py`: Windows 11 reverse shell

`xshell.py` executes one kit job in a disposable Windows 11 guest over the reverse-xshell channel used by `w11run2nic-gz.sh`:

```sh
python3 machines/xshell.py --job FILE.cmd --kit DIR --results DIR --timeout SECS \
    [--image PATH] [--workdir DIR] [--keep-vm] [--memory MIB] [--smp N]
```

Set `XSHELL_BASE_IMAGE` or `--image` to a prepared image with administrative
test access and automatic logon. The adapter uses a disposable overlay and
deletes scratch files after harvest unless `--keep-vm` is set. Keep
`guest.py` next to both adapters when copying the scripts to a worker.

The guest reconnects to `10.0.2.2:2324` after reboot. The listener binds to
`127.0.0.1:2324` and accepts one job at a time. Use an isolated lab network.
The second NIC is for test traffic. The adapter verifies the compressed
kit before launch and checks the size and hash of each returned file.

Inspect `result.json`, `xshell-console.log`, `serial.log` and `harvested/`.
Read the job exit code and status markers even when the adapter exits 0.
