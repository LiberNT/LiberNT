# Software design document — LiberNT validation on Windows 11 and LiberNT

## Purpose

Find reproducible correctness and reliability defects in LiberNT applications, DLLs, drivers and OS services. Start a workload on LiberNT directly whenever its dependencies load. Run the identical binary on Windows 11 for comparison. Use Windows-only diagnostics on compatible LiberNT components in a separate Windows 11 VM. Keep the two kinds of evidence distinct.

## Required user interface for all ten tools

Every tool must be executable from the repository scripts. A contributor with provisioned machines and installed tools must be able to discover available tests, select one, start it and retrieve a verdict without operating a GUI or editing a script. The command surface, lab configuration loader, resolution, adapter dispatch, timeout enforcement, run-state tracking, status and offline collection in this section are implemented. The [README](README.md) describes the operational details and the current adapter contract.

The commands use a single entry point. The checkout includes `lab.sample.json` as a dry-run configuration. A contributor supplies paths, machine names, target identities, scratch storage and limits in a local configuration. The same commands work in CI without interactive prompts. Real VM adapters, binary provisioning and some tool-specific orchestration remain separate deliverables: guest blkdebug coordination, HLK controller automation and full duplex peer orchestration currently resolve to explicit `unsupported` results rather than being silently omitted.

```sh
python lab.py list
python lab.py query --lab lab.json --all
python lab.py query --lab lab.json --tool hlk --target usb-controller
python lab.py run --lab lab.json --tool sqlite --profile wal --target libernt
python lab.py run --lab lab.json --suite all --plan-only
python lab.py run --lab lab.json --suite all --run-id nightly-01
python lab.py status --lab lab.json --run-id nightly-01
python lab.py collect --lab lab.json --run-id nightly-01
```

For individual launches use the following values with `run --tool TOOL --profile PROFILE --target TARGET`. Each profile is independently selectable. Targets resolve to named entries in the lab configuration.

| Tool | Required profiles | What the script must actually do |
|---|---|---|
| driver | standard, systematic | Select the named compatible driver on Windows, arm one boot, coordinate reboot, confirm activation, run lifecycle and I/O workload, collect and restore |
| app | basics, lowres, cuzz | Enable the selected layer for each named EXE or DLL harness, launch it, capture verifier reports and disable the layer even after failure |
| blkdebug | read, write, flush, sector, second | Start QEMU with the selected rule on a disposable secondary disk, execute the guest workload, verify injection and inspect recovery against a control |
| sqlite | wal, crash | Invoke mptester on separate new databases, capture worker output and parse both summaries |
| fs | quiet, case | Launch FileSystemTest on matched volumes, collect and compare numbered cases and rerun a selected case ID |
| hlk | device-fundamentals | Query applicable tests, submit them on the configured controller for the named client and device, poll the run and export results and logs |
| traffic | duplex | Start listener and client on the assigned peers, wait for readiness, verify both reports and stop both processes |
| heap | snapshots | Arm user stack traces on the target image, snapshot with UMDH before and after the positive-control leak burst on the same process, generate and collect the allocation delta |
| power | sleep-resume | Launch PwrTest for a supported state, monitor wake externally and run post-resume functional checks |
| fio | persist | Execute the write and sync phase, coordinate reboot, check disk and boot identity and launch the verify-only phase |

Use the documented [HLK automation interfaces](https://learn.microsoft.com/en-us/windows-hardware/test/hlk/developer/hlk-api-overview) or [HLK Automation Tool](https://learn.microsoft.com/en-us/windows-hardware/test/hlk/user/hlk-automation-tool) on the controller. Opening Studio or finding its executable does not satisfy the HLK profile. Record the controller project, machine pool, client, target ID, selected tests and run identifiers. Flag tests requiring physical intervention explicitly. Never silently omit them.

The suite must enumerate all ten tools before dispatch. Resolve each profile on its actual execution machine. Permit direct LiberNT jobs when supported, with explicit Windows reference and paired runs where applicable. A Windows fallback cannot count as LiberNT coverage. Require explicit configuration for disruptive operations, isolation and recovery. Report missing prerequisites and continue independent jobs. Resume interrupted multi-phase runs from verified checkpoints without repeating the write phase. Return per-profile JSON and a human-readable summary with commands, versions, target, timing, outcome, reason and artifact paths. A full suite exits zero only when all requested checks pass.

## Execution model

The developer supplies trusted tools, a target manifest and disposable storage. The host generates auditable CMD jobs using [lab.py](lab.py). The guest only needs its normal command processor and the workload dependencies. [collect.py](collect.py) reads result directories offline. [blkdebug.py](blkdebug.py) belongs on the QEMU host. No binary downloads, permanent guest services, automatic driver installation or changes to the boot volume are part of this design.

1. Identify the target and dependencies. Record commit, architecture, build type, artifact digest, guest build, tool version and hash, controller, volume format, test vector and timeout. Keep OS, tool and component binaries constant inside a comparison except for the intended variable.
2. Probe the guest with `query.cmd`. Exercise one small workload. An installed executable with missing imports is an unavailable dependency. Keep the loader error. Never silently substitute the Windows system DLL for the candidate.
3. For public behavior run Windows 11 reference, unfixed LiberNT and candidate LiberNT. For Windows-only instrumentation run a known-good control, the unfixed component and the candidate in separate copies of the same Windows VM. Accept only drivers built for that architecture and supported device contract. Use mocks or native LiberNT tests for components tied to private kernel interfaces.
4. Tag every run with an ID. Save immutable manifests alongside logs. The host owns timeout, crash capture, reboot and rollback. The generator emits one job per invocation or a sequential batch through [batch.py](batch.py). The runner coordinates execution, timeouts, result retrieval and multi-phase checkpoints on preconfigured machines. Machine-specific adapters remain responsible for VM power, reboot, rollback and artifact transfer; VM provisioning is a separate task.
5. Compare observations, reduce a failure to a deterministic regression test and repeat on both revisions. A new failure must be separated from baseline noise. Classify differences in undocumented behavior as observations pending a documented contract.

## Profiles and priorities

Scores are engineering priorities. Compatibility is established per workload and OS build. “Both” means intended for direct execution in each OS, subject to a successful probe.

| Rank | Tool | Value | Execution and acceptance signal |
|---|---|---|---|
| 1 | [Driver Verifier](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/verifier) | 10/10 | Windows 11. Query, standard, then separate systematic low-resource run. Verify selected driver is active. Exercise start, I/O, cancellation, removal, reload. Capture dump and settings for any stop. |
| 2 | [Application Verifier](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/application-verifier-testing-applications) | 10/10 | Windows 11. One EXE or DLL harness per process. Basics first, LowRes and Cuzz separately when installed. Compare application assertions, exit, verifier logs and resource lifetime. |
| 3 | [QEMU blkdebug](https://qemu.readthedocs.io/en/stable-10.0/devel/testing/blkdebug.html) | 10/10 | Host plus either guest. Verify read, write, flush, sector and second-event faults against a clean control. Then inspect guest handling and consistency after remount. |
| 4 | [SQLite mptester](https://sqlite.org/src/dir?ci=trunk&name=mptest) | 9/10 | Both. Run multiwrite01 under WAL and crash01 under DELETE with sync. Exercise locks, mappings, cache, process lifetime and recovery. Require a nonzero test count and zero errors. |
| 5 | [FileSystemTest](https://github.com/BenjaminKim/FileSystemTest) | 9/10 | Both. Capture numbered results on equivalent empty volumes, compare, reduce via one case. Record filesystem-specific differences. |
| 6 | [HLK Device Fundamentals](https://learn.microsoft.com/en-us/windows-hardware/test/hlk/user/hlk-studio) | 9/10 | Windows HLK controller and supported Windows client. Select exact hardware ID, applicable device fundamentals tests and prerequisites. Export project, test IDs, logs, failed tasks and package. Schedule and collect through the controller adapter. |
| 7 | [ctsTraffic](https://github.com/microsoft/ctsTraffic) | 9/10 | Both. Loopback first, then isolated peer, reverse roles. Record completed connections, network and data errors for each adapter. |
| 8 | [UMDH](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/using-umdh-to-find-a-user-mode-memory-leak) | 8/10 | Windows 11. Warm up a long-lived process. Compare two snapshots per equal workload, repeat three times with symbols. Inspect persistent growth by call stack. |
| 9 | [PwrTest](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/pwrtest-sleep-scenario) | 8/10 | Windows 11. Record supported states, exercise one supported sleep cycle, then repeat and check device functionality. On LiberNT use native power transitions with a recovery controller when available. |
| 10 | [fio](https://fio.readthedocs.io/en/latest/fio_doc.html) | 8/10 | Both. Write and sync a fixed-size test file, reboot, verify the same bytes and checksum. Keep boot IDs, I/O counts and corruption offsets. |

## Implementation sequence

| Workstream | First deliverable | Next gate |
|---|---|---|
| Driver lifecycle | Inventory and one-boot Verifier profiles on Windows 11 | One approved test driver, verified load and removal, then HLK and PwrTest with external recovery |
| User mode | Generate jobs for known self-testing utilities and DLL harnesses | Add a curated batch manifest, argument and expected-exit fixtures, automated verifier log export and UMDH growth comparison |
| Storage faults | Five qemu-io controls and reusable rules | Correlate a forced request with a guest log, run recovery from a preserved disk copy, then add fio reboot verification |
| File APIs and SQLite | Same guest kit twice with fresh test directories | Compare case IDs and DB summaries, add integrity checks on surviving databases and matched NTFS volumes |
| Networking | Two bounded duplex connections on loopback | Dedicated peer, repeat on e1000e, netkvm and vmxnet3 individually with adapter identities and traffic counters |

### Guest storage experiment

Use a read-only base with a disposable system overlay. Create two byte-identical copies of a separate formatted data disk. Keep logs on a third volume or serial. Run a control with no rule. Repeat with one injected error. The test path is the application, Cache Manager, filesystem, storage driver and emulated disk. The Linux FUSE daemon crash test covers a different failure boundary.

For a sector case map the intended test extent to a disk offset and record partition start and sector units. For a flush case use writeback cache, write new data and flush. Record QEMU events and the guest operation ID. A missing matching event or a fault consumed during boot is inconclusive. Retry behavior may mask a transient error. Check acknowledged durable records after reboot and allow only outcomes consistent with the operation's documented failure semantics. Preserve the failing image before repair. Never run the test against a raw physical drive.

### Power regression from PCI restart

Boot with the controller active. Record the device instance and descendants, disable the target, complete a supported sleep cycle, then re-enable and exercise actual I/O. Repeat without sleep and compare. Never disable the controller carrying the boot, logging or recovery path. Distinguish a real sleep transition from a simulated clock jump or a simple restart loop.

## Ownership and evidence

Each workstream owns one unique results directory and VM overlay. Run destructive and low-resource profiles sequentially inside a guest. Network peers share a run ID and use separate log roots. Standard output, standard error, stop dumps, tool logs and expected-case lists survive guest shutdown. The controller must retain artifacts on failure, including missing-start and missing-finish cases. See [Definition of Done](DoD.md) for release gates.

## Decision — reuse Microsoft verifier components before implementing equivalents

**Planning only.** Keep the first working reference in a licensed Windows 11 VM. Evaluate local reuse of complete, unmodified Microsoft user-mode components on an isolated LiberNT test copy where the applicable terms permit it. No Microsoft files, registry exports or packaged Windows images belong in the repository or its build artifacts. This plan authorizes no file transfer, install, reboot or change to a host.

### Phase A — inventory and reference

1. Record Windows build, target architecture, SDK/WDK and Application Verifier versions. Inventory the registered provider and layer names, installation sources, file versions, signatures and SHA-256 digests. Separate x64 and x86/WoW64. Use documented interfaces and black-box observations only.
2. Distinguish an unavailable executable on PATH from an absent installation. The Windows 11 26300.9457 probe located `verifier.exe` in System32 and did not locate `appverif.exe` in the kit or PATH. Check installed SDK features and official installation media before identifying anything as missing.
3. For each proposed component, record its source package, intended destination, applicable license and permission for local use on that destination. Check the specific package terms and redistributable list where provided. Record Windows-only or unresolved components as such. Never infer reuse rights from file availability.
4. Establish a Windows reference with a small self-testing LiberNT EXE and a distinct EXE exercising a LiberNT DLL. Run without verification, then with Basics. Save loaded paths, layer names, test checks, exit status and verifier evidence. Use a controlled failing fixture with a known diagnostic and a clean fixture. Validate LowRes and Cuzz independently.

### Phase B — decide what can move

| Component | Proposed handling | Stop condition or fallback |
|---|---|---|
| [Application Verifier](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/application-verifier-faqs) | First reuse candidate. Prefer the matching SDK installer. If permitted, stage only the required application, engine, provider modules and resources from one matching distribution in a private disposable guest. Record each file and installation requirement individually. | If the loader or provider registration cannot activate a layer, retain the Windows reference and document the missing OS interface. |
| [Driver Verifier utility](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/the-verifier-utility) | Keep active driver verification on Windows. The utility configures and reports verifier state. A copied executable cannot supply kernel enforcement. Run only compatible LiberNT test drivers in the Windows guest. | Require an active target and an observed verification event. Never transplant Windows kernel, HAL or boot drivers. Use existing native LiberNT checks for the rest. |
| UMDH and debugger dependencies | Evaluate a matching permitted Debugging Tools package after Application Verifier. Check symbol resolution and stack capture with a known allocation workload. | Keep analysis on Windows if stack tracing or symbols are unavailable. |
| PwrTest and HLK | Keep WDK power tooling and the HLK controller/client on supported Windows systems initially. | Compare observable device state and I/O on LiberNT through native tests. Record unsupported sleep states. |

### Phase C — bounded LiberNT experiment

Use a throwaway snapshot, a private staging directory outside the checkout and a known-good recovery disk. Compare three runs of the same harness. First use Windows with the enabled layer, then stock LiberNT, then LiberNT with the permitted staged package. Start with one architecture, one application and one layer. Verify actual module paths, provider activation and the expected diagnostic. Starting a GUI or finding an export is insufficient.

If a dependency is missing, identify its public contract and exact observable failure. Prioritize a small compatibility fix only when it unlocks a measured workload. Do not copy Windows source, disassemble Windows binaries, substitute core system DLLs or import a machine-wide registry snapshot. If the dependency requires unavailable OS internals, keep that test on Windows and continue direct LiberNT workloads independently.

### Phase D — decision record

Maintain a per-build matrix with component, version, architecture, source, permitted-use evidence, target OS, activation proof, positive control, negative control, rollback evidence and disposition. Allowed dispositions are **verified on LiberNT**, **Windows only**, **blocked by dependency**, **permission unresolved** and **not tested**. Re-evaluate on SDK or OS changes. Only after this decision consider automating local provisioning. No implementation of a replacement verifier is scheduled in this phase.
