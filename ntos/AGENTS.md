# Memory-manager development

Use only the `mm/` (NT Virtual Memory Subsystem, formerly `nvs/`) and `cc/` implementations. The user retired the old
`mm/`, `vmm_backup/`, `cc_backup/`, pool backing bridge, and legacy debugger
extension from this worktree on 2026-09-20.

Do not seek, read, restore, or use the retired implementations as references,
including copies in temporary storage or Git history. They are not a fallback.
Implement missing behavior in NVS and validate it with host-native
regression tests first. Keep public NT ABI compatibility without importing the
old internal implementation.

Do not spawn subagents, commit, or push unless the user explicitly asks.
Do not add code comments. Preserve unrelated worktree changes.

## Session attach targets

A process becomes a session attach target only after its creation has fully succeeded in its final session:
`PspCreateProcessFromOperands` and `NtCreateUserProcess` call `MmPublishSessionProcess` as their last step, after
any token-session move. `MmMoveProcessToSession` refuses a process that is already published.

`MmAttachSessionTarget`, `MmParkSessionTarget` and `MmCancelSessionTarget` follow this contract:

- The wait routine of an `MM_SESSION_TARGET_WAIT` runs under `MiSessionLock`, a guarded mutex: at `PASSIVE_LEVEL`
  inside a guarded region, with all APCs disabled. It must not block, must not re-enter any MM session API, and must
  not free its wait record.
- The caller keeps its session reference and the wait record alive from the park until the routine has run or
  `MmCancelSessionTarget` has returned.
- `MmCancelSessionTarget` returning `FALSE` means the routine already ran, or was running under the lock and has
  finished by the time the call returns.
- `MmJoinSessionTargets` returns once every wait routine of the session that was running has finished. A consumer that
  has stopped registering new waits uses it to prove that no routine is still in flight before it frees what the
  routines touch.
