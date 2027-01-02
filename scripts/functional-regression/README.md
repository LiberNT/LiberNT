# LiberNT functional regression

One boot, one desktop session, sequential tasks. Every step finishes before the next one starts. Every run starts from a disposable write layer, while the OS keeps its state between tasks inside that run. This makes late failures visible even when they are caused by a program that has already exited.

The suite contains four unsigned x64 helper executables, their sources, deterministic fixtures, a host-side runner and offline host tests. Stress workloads are deliberately outside its scope.

## Running it

The host needs Linux, Python 3.10 or newer, xorriso, QEMU x86 and SeaBIOS. The guest image must be a raw amd64 LiberNT Debug disk image with working autologon, a writable TEMP directory and the serial output every debug image keeps. Start with one short case, then run the whole suite. Every run writes a new output directory.

```sh
python3 run.py vm /path/to/LiberNT.img first --pick sort
python3 run.py vm /path/to/LiberNT.img day1
python3 run.py vm /path/to/new/LiberNT.img day2 --reference day1/report.json
```

Add `--accel tcg` when KVM is unavailable. `--pick` accepts comma-separated case IDs and uses exactly that order. Keep the original order and the preceding tasks when reproducing interaction between tasks.

## Test contract

| ID | Input and action | Pass criterion |
| --- | --- | --- |
| sort | Feed sort.exe the three lines 10, 9 and 1 | Exit status 0 and the exact bytes 1, 10 and 9 with CRLF line endings |
| jscript | Run cscript.exe with lang.js | Array sorting, array checks, a regular expression and the sum 5050 all succeed |
| command | Run cmd.exe in its own console and echo an environment variable | The expanded value appears on the console screen and cmd exits normally |
| pager | Open a generated file in more.com | The second page is absent before Space, appears after Space, and Q exits the application |
| save_dialog | Start Notepad and open its save dialog | The cancel button is enabled; after it is clicked the dialog disappears and the program closes |
| local_page | Open a local HTML file in the LiberNT browser | The title contains the fixture's unique marker, the window answers and closes with exit status 0 |

Only one scenario is tested at a time. GUI and console scenarios are driven by a helper process. Every step runs in its own Job Object, and the dispatcher waits for the whole process tree to finish. When a step fails, the dependent steps of the same case do not run. After cleanup the dispatcher checks that the shell answers, still has the same PID, and that a newly created process can write, flush and reread a short temporary file.

If an application result mismatches but the system health check passes, later cases continue. If process-tree cleanup fails, the shell restarts or stops answering, or the VM connection is lost, the remaining cases are not run. The host supervises guest readiness, heartbeat loss, per-step progress, the overall wall clock and protocol completeness. Limit the total time with `--wall` in seconds. A timeout can also indicate an emulation or environment problem.

## Expectations and reports

The expected results are part of `suite.json`. Reviewed expectation changes can be versioned with the scenario. A report from a failed build never becomes the new expectation automatically.

- `stdout` requires byte-for-byte equality, including line endings. Input and expectations in JSON are UTF-8. Captured output is limited to 64 KiB. stderr is retained for diagnosis.
- `last_line` compares only the final line after removing trailing CR and LF characters. Use it for programs that check themselves and also print variable data such as PIDs or times.
- Both modes also check the exit status. `exit` defaults to 0. Every step has a `timeout` in seconds, defaulting to 30.
- `--reference` adds the previous statuses to the report table. Only runs with identical tasks, ordering and input hashes are compared. An incompatible report is a comparison error. Comparing reports from different OS builds is valid when the test inputs did not change.

Read `summary.md` and `report.json`. `Result` is the application outcome; `System` is the OS health outcome. `MISMATCH` with `OK` means the output changed while the OS remained healthy. `INCOMPLETE` and `UNKNOWN` mean the result was lost, for example after a hang. `NOT_RUN` means this case was never reached. Also check the separate `session` testcase in `junit.xml`. For a mismatch, `serial.log` contains the mismatch offset and hex fragments of the expected and actual bytes. A failing run can also contain the final screen as `failure.ppm` and QEMU diagnostics in `qemu.log`.

For re-evaluation, keep `serial.log` next to `profile.json`. This mode rechecks the records that are present; it cannot reconstruct information lost to an external timeout. Keep the original `report.json` as well.

```sh
python3 run.py check day2/serial.log checked --reference day1/report.json
```

## Building and running a language inside LiberNT

These optional cases need separate input trees. Pass the path to an unpacked portable Windows x64 Tiny C Compiler containing `tcc.exe`, `include` and `lib`. For Lua, pass the clean `src` directory of a Lua 5.4 source release. Use pinned versions. These components are not part of the repository and are never downloaded automatically. The complete specified directories are copied to the test ISO.

```sh
python3 run.py vm /path/to/LiberNT.img compiler-run \
    --tcc /path/to/tcc-win64 --lua-src /path/to/lua-5.4/src
```

After the base cases, the compiler builds `sample.exe`; the next step runs it and checks `C PASS 5050`. TCC then builds `lua.exe` from the Lua sources except `luac.c` and `onelua.c`. The newly built interpreter runs `lang.lua`, which checks source loading, bytecode dumping and reloading, coroutines, tables and the final `LUA PASS 5050`. This is a small functional test, not a compatibility certification of TCC or Lua on LiberNT.

## External site check

Networking is disabled by default. `--youtube` enables QEMU user networking for the whole session and appends the `youtube_live` case. Use a separate report so a site or network failure does not affect the repeatable baseline.

```sh
python3 run.py vm /path/to/LiberNT.img online --youtube --pick youtube_live
```

The check requires the YouTube title, an HTTPS www.youtube.com root address in the LiberNT browser, a responsive window and a clean close. The result depends on the network driver, DNS, TLS, redirects and the availability of the site. Success does not prove JavaScript execution, account sign-in or video playback. See `PAGE.md` for details.

## Adding a task

Copy `suite.json` and pass `--suite my-suite.json`. Every task needs a unique `id` and a `steps` array. Paths can start with `@sys` for System32, `@win` for the OS directory, `@disc` for the test ISO and `@work` for the run's new temporary directory. Every argv element is one line in the command file. No command shell is inserted automatically. Put data files in `fixtures` next to `run.py`. For example, a second sort test can be added as:

```json
{
  "id": "sort_letters",
  "steps": [
    {"argv": ["@sys\\sort.exe"], "stdin": "B\r\nA\r\n", "stdout": "A\r\nB\r\n"}
  ]
}
```

One XML testcase corresponds to one task, including all its steps. For unusual applications, include a checking executable in `fixtures` and compare its final line. Run only trusted tests in an isolated environment.

## Continuous integration

The Build workflow runs the six guest cases for the amd64 Clang Debug image on scheduled builds and on manual unsigned master builds. The workflow relies on the serial output every debug image keeps, rebuilds the helpers from `scripts/functional-regression`, runs the offline host tests, executes the VM suite and uploads logs, reports and the failure screenshot for seven days. There is no automatic download of a previous report.

For a local helper build, install MinGW-w64 or set `ZIG` to a Zig executable. The Python checks use a simulated VM and do not need QEMU.

```sh
bash build.sh
python3 -m unittest discover -s .
python3 run.py stage staged
```

The `stage` action prepares `staged/payload` for a custom launcher. In the normal `vm` action the host creates an ISO from those files, passes the `libernt.applaunch` SMBIOS marker, collects the COM1 log, terminates QEMU and discards the temporary disk layer. Python inside LiberNT is not required.
