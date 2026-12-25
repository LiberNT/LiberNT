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

