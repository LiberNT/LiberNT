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

Use `--build-dir DIR` for another amd64 Ninja build or `--compdb FILE` for a
compile database from this checkout. A fork with a different remote can use
`--base origin/master` or a local target commit. To include staged and
unstaged edits before committing, run

```sh
sdk/tools/cppcheck/cppcheck-libernt.sh --base upstream/master --worktree
```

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
override `upstream/master` and `output-Clang-amd64-debug`. Update the target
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
certain cleanup paths. Built-in diagnostics such as Windows API modeling
warnings are excluded. Missing compile commands and detected parser failures
are reported as incomplete analysis.

| Rule | Effect | What to review |
|---|---|---|
| danglingOutParam | Error | An allocation stored through an output parameter is freed without resetting it. |
| loopIteratorUaf | Error | A loop increment reads an iterator after the body frees it. |
| uninitGotoCleanup | Error | A goto skips a full zeroing operation and cleanup directly tests a member of that object. |
| uninitGotoCleanup | Optional warning | Other cleanup reads that may depend on correlated guards or output parameters. |

Exit 0 means no blocking findings, including a warning-only result or an
empty delta. Exit 1 means at least one error. Exit 2 means the scan was
incomplete. Both nonzero results block the push. Review each reported path
in source. The checks are heuristic and cover only the selected configuration.

## Regression tests

```sh
python3 -B -m unittest discover -s sdk/tools/cppcheck
```

The tests use temporary repositories and small translation units. They require
Git and the same cppcheck installation as the local command.
