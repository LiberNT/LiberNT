# SMP checks

Two boot options make a debug kernel watch its own locks and shake its timing. Use them for every change to the scheduler, the waits, APCs or DPCs.

## Options

| Boot option | Effect |
|---|---|
| `/SMPDIAG` | Records the order of the dispatcher locks, checks the DPC queues and counts scheduler events. A thread prints the results |
| `/SMPJITTER=<seed>` | Adds short delays at fixed places, most of them just before a lock is taken. Works only together with `/SMPDIAG` |

The seed is a decimal number from 1 to 4294967295. The same seed gives the same delays, but the scheduling can still differ between two runs.

Both need a 64-bit kernel built with `DBG`. Without `/SMPDIAG` a debug kernel only tests one flag at each place, and the lock and DPC checks are not built into a release kernel.

## Reports

These lines start with `[SMP]`. Each finding is printed once per boot, and a `Jitter` line again whenever its count has gone up.

| Report | Meaning |
|---|---|
| `LockOrderCycle` | Two kinds of lock were taken in both orders, directly or through others. `from` and `to` name them, `caller` is the place that took the second one |
| `ObjectAddressOrder` | The lock of a dispatcher object was taken while the same processor held the lock of an object at a higher address. `object` is the one taken second, `caller` the place that took it |
| `UntrackedRelease` | A lock was released that this processor had not recorded as held |
| `DpcDepth`, `DpcTail`, `DpcSingleton` | The length and the ends of a DPC queue do not agree |
| `Jitter site=` | How many calls a delay point saw and how many it delayed |

## Reading a report

- A cycle between two kinds of lock is a possible deadlock. Look at both callers: they may hold different objects that never meet.
- Several object locks are held only by a wait on all objects of a set, which takes them by rising address. `ObjectAddressOrder` means that some code broke that rule.
- A lock that is only tried is not recorded as taken in an order, because it cannot deadlock.
- No report means that this run took no wrong order. It does not prove that no run can.

`KI_LOCK_CLASS` and `KI_JITTER_SITE` in `ntos/include/internal/smpcheck.h` list the locks and delay points that are covered. The order itself is in [Dispatcher lock order](lock-order.md).

## Running it

1. Boot with at least 4 processors and `/SMPDIAG /SMPJITTER=42`.
2. Run a load that uses the changed code. Check that the count of the delay points goes up.
3. Search the log for `[SMP]`.
4. Repeat with another seed and once without delays.

The host test `ke.smp_check` checks the recorder. For compiler-based race and memory checks on amd64, see [the kernel sanitizers](../../ntos/ksan/README.md).
