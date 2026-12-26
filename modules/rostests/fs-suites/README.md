# Portable filesystem tests

Build on one host and copy the same directory to each amd64 guest. The guest
needs no compiler, Python installation, network access or WinFsp driver.

**Use a disposable VM and a dedicated scratch volume.** Btrfs rename tests have
stopped a LiberNT guest. The suites write, rename, map, truncate and delete files.
Keep the runner and results on another volume. No formatting or driver installation
is performed. Use a throwaway overlay for the Windows 11 reference.

## Build once

Install Python 3.10 or later, Git, 7-Zip with MSI support and x86_64 MinGW-w64
GCC. Put their executables on PATH. Linux uses python3 and x86_64-w64-mingw32-gcc.
Windows uses python and gcc, for example from the MinGW64 toolchain. Set CC to
override the compiler executable. Run in this directory.

| Host | Build | Optional local archive |
|---|---|---|
| Linux | `./build.sh` | `./build.sh --zip` |
| Windows PowerShell | `.\build.ps1` | `.\build.ps1 --zip` |

The first build downloads pinned sources and archives. Reuse an existing cache
with --cache PATH. A checksum mismatch or dirty source checkout stops the build.
Move existing output aside before rebuilding, especially if it contains results.
Use --dist PATH to choose the output parent. Generated packages stay local.

Copy dist/fs-suites as a unit, or extract dist/fs-suites.zip. The archive contains
a top-level fs-suites folder. The test binaries are third-party components.
Consult their respective licenses before redistribution.

## Run on the guest

Open cmd.exe in the copied folder. Substitute a fresh directory directly below
the root of the test drive. Each example uses a separate directory.

```bat
run.cmd D:\fscheck
run.cmd D:\data --suite fsx
run.cmd D:\rename --suite rename
run.cmd D:\mapped --case rdwr_mmap_test
run.cmd D:\streams --issue FS-04 --results E:\logs
```

Choose all (default), fsx, winfstest, winfsp or rename. To run only the local
cached replacement regression, use --case replace. WinFsp runs in external,
resilient mode in separate directories. Security, privilege and volume-wide
operations are excluded. WinFSTest runs base00–09 and stream00–02. FSX uses
seed 12345 and 5000 operations, with additional internal file extensions.

| Selector | Reproduction |
|---|---|
| FS-01 | Cached replacement control and eleven WinFsp rename cases |
| FS-02, FS-03 | FSX data integrity on Btrfs or FAT32 |
| FS-04 | NTFS stream02 |
| FS-05 | NTFS rdwr_mmap_test |
| FS-07 | NTFS stream_dirnotify_test |
| FS-10 | Five previously unresolved rename cases |

Use NTFS, FAT32, exFAT, Btrfs or F2FS on an already mounted drive. F2FS requires
a build with the external driver and a prepared volume. Windows 11 provides the
NTFS, FAT32 and exFAT references. Do not infer Btrfs or F2FS parity from NTFS.
Keep volume geometry, account privileges and test selections equivalent.
Leave at least 32 MiB free. A 256 MiB or larger disposable volume is recommended.

## Read the results

Each invocation creates its own directory under RESULTS next to run.cmd unless
--results specifies a different parent. Keep report.json, summary.txt and the
per-case logs. The JSON includes build information, package hashes, filesystem,
free space, case outcomes and individual TAP checks. Log output can still be
buffered when a machine stops. An interrupted case is a lead, not proof of cause.
Rerun it with --case and a new scratch directory. No scratch tree is removed.

Exit 0 means every selected case passed. Exit 1 means at least one other
outcome, including skip, incomplete output or a 90-second case timeout. Exit 2
indicates an invocation or setup error. A timeout is not an assertion failure.

Compare two reports from the same package and filesystem with the bundled Python.

```bat
python.exe -B compare.py reference\report.json candidate\report.json > comparison.tsv
```

The TSV omits matching passes. Check the original logs for exact errors and
mismatched bytes. Compare Windows to the unfixed build and the unfixed build
to the candidate separately. Record guest revisions and driver identities
alongside the reports. Run host checks with python -m unittest -v.

## Inputs

manifest.json identifies the FSX and WinFSTest revisions, WinFsp 2.2.26323 and
embedded CPython 3.10.11. The builder adapts FSX getopt and signal declarations
for MinGW. errors.c logs Win32 failures and maps them to EIO. WinFSTest uses
MinGW wide-string conversion, filters missing error constants and disables
wildcard expansion. Python and WinFsp license files have separate names to
avoid collisions on case-insensitive filesystems. The upstream test scripts
retain their notices.
