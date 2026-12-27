# Definition of Done

Apply these gates to the [design](SDD.md). Mark a row complete only for the recorded version, guest and workload. The priorities describe expected value. They do not imply compatibility or coverage.

## Mandatory release gate — all ten tools callable

- [ ] Ship a documented entry point, sample lab configuration and example targets. A second contributor can query, run and collect without editing repository code.
- [ ] For each row in the [required interface](SDD.md#required-user-interface-for-all-ten-tools), demonstrate a real launch and completed result on its supported execution machine. Record one successful run and one controlled failure or missing-dependency case per adapter. Discovery, generated command text and mocks alone do not count.
- [ ] Prove all listed profiles selectable. Exercise the EXE and DLL paths, both ctsTraffic peers, the real guest storage path, and both sides of each reboot. Confirm HLK actually queues Device Fundamentals tests and exports their verdicts through the controller.
- [ ] Run the complete suite from one command. The report accounts for all ten tool IDs and every selected profile, including unsupported, blocked, failed, timed-out and incomplete jobs. Any required non-pass yields a nonzero suite exit. A skipped tool prevents a 10/10 claim.
- [ ] Demonstrate that a missing tool leaves other eligible jobs runnable, that a stalled job times out and that recovery restores the lab. A second collection must not launch new work.
- [ ] Publish a reproducible evidence index by OS, architecture, tool and profile. Keep this gate open until all ten adapters have real execution evidence.

## Gate 1 — reproducible job

- [ ] The manifest names OS build, target commit and SHA-256, tool version and SHA-256, machine and storage topology, options, timeout, expected observations and a recovery owner.
- [ ] Discovery results distinguish absent, found and actually started tools. A missing dependency has the loader error and a reproduction command.
- [ ] The harness passes the [offline suite](test_lab.py). It rejects bad input, reusing an output file, missing evidence and unsafe selectors. A known failing control reaches the expected assertion.
- [ ] The operator has tested restore, retained the base image hash and allocated a unique working directory. An interrupted run can be recovered without relying on guest cooperation.

## Gate 2 — completed experiment

- [ ] Preserve the exact command, exit code, stdout, stderr, tool log and start/end evidence. Retain serial logs, crash dumps or VM state on failure, subject to project data-handling rules.
- [ ] For a public contract compare identical workloads on Windows 11, unfixed LiberNT and the candidate. Record all skips and differences. For a Windows-only tool identify the LiberNT binary actually exercised and retain paired before/after evidence. A host-only result is labelled as such.
- [ ] A test with no cases, missing output, unverified target, timed-out worker, unavailable tool or unsupported hardware cannot pass. Treat unexplained new warnings, assertions, checker stops, corruption or hangs as open failures.
- [ ] Restore settings and dismiss the overlay after exporting evidence. Confirm the original boot files and boot selection for any separately authorized physical test.

## Gate 3 — tool-specific proof

| Tool | Minimum evidence needed for a pass |
|---|---|
| Driver Verifier | Target listed as actively verified after boot, intended I/O and lifecycle exercised, no unexpected stop, systematic run shows allocation failures actually reached, clean rollback |
| Application Verifier | Harness proves correct loaded module and completed checks. Per-layer logs show no unaccounted stops. Include a controlled allocation failure and successful recovery for LowRes |
| blkdebug | Plain image control succeeds. Intended fault is observed once at the selected operation, sector or transition. Account for retries. Verify durable data and metadata after remount. The host smoke alone cannot pass this guest gate |
| SQLite | WAL and DELETE each finish with zero errors and positive test counts on fresh DBs. Confirm child processes ran and check integrity of any retained databases separately |
| FileSystemTest | Same executable, flags and comparable scratch filesystem. Both case lists complete. Every differing case reproduced with `-c` and explained or fixed |
| HLK | Exported controller results identify device and applicable tests. All applicable tasks pass, exclusions have recorded reasons |
| ctsTraffic | Both endpoints complete two matching duplex connections with zero network and data errors. For adapter claims capture interface counters and route on a separate peer |
| UMDH | Same process, symbols and workload. Three equal intervals after warmup with no unexplained monotonic outstanding allocation growth |
| PwrTest | Supported state entered and resumed, independent evidence of wake and successful post-resume device I/O. Repeat three times. Report simulated coverage separately |
| fio | Same payload and scratch disk across distinct boot IDs. Confirm 32 MiB written and verified with zero corruption. A separate damaged copy must fail verification |

## Gate 4 — a fix is ready for review

- [ ] Minimize each reproducible defect into a deterministic regression test, record an intentional before failure, then a passing result for the exact candidate.
- [ ] Rerun the affected integration job and relevant neighboring tests. Preserve baseline issues separately. Attach artifact IDs and counts to the PR.
- [ ] Each open gap has a concrete next experiment. A reviewer can reproduce the claim from the retained evidence without guessing which binary or device was involved.

The collector's `PASS` is a completed SQLite process verdict. It does not close the other gates. `REVIEW` requires an external oracle. `MISSING` and `INCOMPLETE` require investigation.

## Gate 5 — decision on temporary Microsoft verifier reuse

These are planned acceptance criteria. No Microsoft tool transfer is required to complete a Windows-only decision.

- [ ] Each proposed file or package has an identified owner, version, architecture, digest, source and documented permission for the proposed use. Unresolved items remain unstaged.
- [ ] Windows 11 control results identify the active verifier layer and the exact EXE, DLL or driver. A clean control passes and a diagnostic control produces the expected evidence.
- [ ] Each claimed LiberNT-compatible layer reproduces those controls with verified module paths in two fresh snapshots. Record the differences against stock LiberNT. An untested layer remains unverified.
- [ ] Driver Verifier claims include proof of active kernel checks for the selected driver. Utility output alone is insufficient.
- [ ] For each blocked layer, record the first observable failure and the Windows-only fallback. Separate installation, architecture, licensing and missing OS functionality.
- [ ] Revert the disposable guest. Confirm that neither checkout nor distributed builds contain Microsoft components. Preserve only permitted logs, hashes and decisions.
- [ ] Decide independently for Basics, LowRes, Cuzz, Driver Verifier and UMDH whether local reuse is justified. Keep working direct LiberNT tests available regardless of this decision.
