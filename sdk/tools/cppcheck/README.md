# Check a PR locally

Run this on the PR branch with a current local target ref. The command reads
Git objects and the local build database. It needs no GitHub job, token or
downloaded baseline.

```sh
sdk/tools/cppcheck/cppcheck-libernt.sh --base upstream/master
```

The default build is `output-Clang-amd64-debug`. Configure it first and generate
the headers needed by the changed files. Install Python 3, Ninja and cppcheck
with its matching `cppcheckdata.py`. For a custom installation, put cppcheck
on PATH and set `CPPCHECKDATA_DIR` to the directory containing that module.
The wrapper enables CPython's JIT by default with `PYTHON_JIT=1` when the
variable is unset. Python builds without the JIT ignore it; set
`PYTHON_JIT=0` before invoking the wrapper to disable it explicitly.

Use `--build-dir DIR` for another amd64 Ninja build or `--compdb FILE` for a
compile database from this checkout. `--timeout SECONDS` bounds the analysis of
each file version and defaults to 120; a file whose analysis exceeds the limit
is reported by name and the scan exits 2. A fork with a different remote can use
`--base origin/master` or a local target commit. To include staged and
unstaged edits before committing, run

```sh
sdk/tools/cppcheck/cppcheck-libernt.sh --base upstream/master --worktree
```

## Audit a local checkout

For a periodic review, use a trusted, fully populated checkout of the revision
you want to audit. Configure its amd64 build and generate headers first.
Run the command from that checkout. The tool can live in a separate worktree.

```sh
git rev-parse HEAD
cppcheck --version
sdk/tools/cppcheck/cppcheck-libernt.sh --audit-tree --advisories --build-dir output-Clang-amd64-debug
```

This scans the current contents of tracked `.c`, `.cc`, `.cpp` and `.cxx`
files, including local edits. It reports existing findings without comparing
to a Git base. Use a clean checkout for repeatable reports. Untracked files,
standalone headers and sources inside separate submodule repositories are
outside the inventory. Only the first matching compile command per file is
used. Files specific to other configurations may lack a command.

The final line counts tracked and analyzed files, incomplete files, missing
commands (a subset of incomplete files), errors and warnings. Warnings are
counted even when their details are hidden. Exit 0 means complete with no
errors, 1 means complete with errors, and 2 means incomplete. An incomplete
run can still report errors. Save both stdout and stderr and check the exit
status. Use the same tool version and build configuration for weekly reviews.

Keep this audit separate from the pre-push hook. The hook compares changes
with the target branch and can also detect removal of a previous output reset.
The audit runs locally and adds no GitHub Actions job.

## Block a push locally

In a trusted checkout, first check for an existing hooks directory and
pre-push hook. Changing `core.hooksPath` replaces the hook directory for all
hook types. If you already use hooks, integrate the check into your existing
pre-push hook and preserve its standard input.

For a single push in a checkout without other hooks, run

```sh
git -c core.hooksPath=sdk/tools/cppcheck/hooks push origin HEAD
```

For a checkout that already has `extensions.worktreeConfig=true`, enable it
for this worktree with

```sh
git config --worktree core.hooksPath sdk/tools/cppcheck/hooks
```

Remove that setting with `git config --worktree --unset core.hooksPath`.
Without worktree configuration, use the single-push form above.
This relative path requires the hook to exist on the checked-out branch.

The hook checks the outgoing branch tip against the PR target, including on
the first push. Set `LIBERNT_CPPCHECK_BASE` and `LIBERNT_CPPCHECK_BUILD` to
override `upstream/master` and `output-Clang-amd64-debug`, and
`LIBERNT_CPPCHECK_TIMEOUT` to override the per-file analysis limit. Update the target
ref locally before pushing. A branch pointing elsewhere than HEAD must be
checked out first. Tag updates and branch deletions do not trigger analysis.
Local hooks can be bypassed and cannot enforce a server-side merge policy.

## What gets checked

Git selects the delta from the merge base to HEAD. The primary inputs are
committed blobs unless `--worktree` is used. Stage new files to include them
in worktree mode. The tool reads included headers from the current checkout
and build. Use a clean checkout to reproduce a committed PR.

The same rules apply to kernel and userland files anywhere in the tree.
Each changed .c, .cc, .cpp or .cxx file is analyzed with its first matching
compile command and the amd64 Windows model in libernt.cfg. The tool checks
one configuration per file. Dumps live in a private temporary directory.

The checker scans the proposed file first. When it finds a candidate, it
runs the same checks on the merge-base version with the same build settings.
It subtracts prior reports by function, rule, severity, message and token,
preserving duplicate counts. This handles line shifts and catches regressions
caused by deleting a reset even when the reported free is unchanged.
Identical findings in the same function can be indistinguishable. Pure
renames, deleted files and header-only changes are outside this check.

Only new LiberNT errors appear by default. Use `--advisories` to see less
certain cleanup paths and outputs whose ownership on failure needs review.
Built-in diagnostics such as Windows API modeling warnings are excluded.
Missing compile commands and detected parser failures
are reported as incomplete analysis.

| Rule | Effect | What to review |
|---|---|---|
| danglingOutParam | Error | The delta removes a reset after release, or a same-file caller immediately frees the output, takes a shared cleanup path that frees it, or propagates a failed field update. |
| danglingOutParam | Optional warning | A function frees an output and no reset is visible. The caller may discard it on failure. |
| freedOutputCount | Error | A call receives the output buffer and the address of a local count. The function frees that buffer and returns the count without updating it. |
| freedListLink | Error | A pointer walks a list by following the address of the next field. Cleanup frees the newly linked node and leaves the link unchanged. |
| assertOnlyOutput | Error | A same-file caller checks an NTSTATUS only with an assertion before passing the output to a second call that overwrites the status. |
| absoluteWaitLiteral | Error | A local QuadPart is assigned a positive literal from 1 ms through one day immediately before an NT wait or delay. The system interprets it as a deadline in January 1601. |
| reversedByteCopy | Error | A REVERSE_BYTES macro reads a just-zeroed local into a field of the same name. The next range comparison uses the unchanged local. |
| loopIteratorUaf | Error | A loop increment reads an iterator after the body frees it. |
| uninitGotoCleanup | Error | A goto skips a full zeroing operation and cleanup directly tests a member of that object. |
| uninitGotoCleanup | Optional warning | Other cleanup reads that may depend on correlated guards or output parameters. |

Exit 0 means no blocking findings, including a warning-only result or an
empty delta. Exit 1 means at least one error. Exit 2 means the scan was
incomplete. Both nonzero results block the push. Review each reported path
in source. The checks are heuristic and cover only the selected configuration.

The wait check follows the [NT wait contract](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kewaitforsingleobject).
Zero polling, negative intervals, ordinary absolute timestamps and computed
expressions are outside the literal check. The byte-copy check requires
macro expansion from the build headers and follows the destination-first
definitions in `sdk/include/ddk/scsi.h`. Both checks deliberately match only
adjacent statements.

Caller matching is limited to simple control flow in the same translation
unit. An error in a caller in another file can appear as an advisory or be
missed entirely. The count rule looks for a count word or a `num` prefix with a
word boundary, as in `count`, `itemCount`, `item_count` and `NumServices`.
Assertions compiled away by the preprocessor cannot be matched.
A build with debug assertions provides the best coverage.

## Regression tests

```sh
python3 -B -m unittest discover -s sdk/tools/cppcheck
```

The tests use temporary repositories and small translation units. They require
Git and the same cppcheck installation as the local command.
