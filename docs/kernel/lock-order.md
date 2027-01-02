# Dispatcher lock order

The scheduler and the wait code have no global lock. Each process, thread, object, processor and group of timer buckets has its own, and this page gives the only order in which they may be nested.

## The order

| While holding | You may take | You may only try |
|---|---|---|
| Process | APC, object, thread | |
| APC | Object, thread | |
| Object | Timer bucket, thread | |
| Timer bucket | | Object |
| Thread | PRCB, wait | Object |
| PRCB | | Another PRCB |
| Wait | | |

Everything a lock allows may follow in turn: process, then object, then thread, then PRCB is a valid chain.

## The locks

| Lock | In the source | Protects |
|---|---|---|
| Process | `KPROCESS.ProcessLock` | The thread list, and settings applied to every thread of the process |
| APC | `KTHREAD.ApcQueueLock` | The APC queues, the suspend and freeze counts, attaching to a process |
| Object | `KOBJECT_LOCK_BIT` in the header | The signal state and the wait list of one object |
| Timer bucket | 16 queued spin locks | The 512 buckets of the timer table |
| Thread | `KTHREAD.ThreadLock` | The state, priority, affinity and wait register of one thread |
| PRCB | `KPRCB.PrcbLock` | The ready queues and the next thread of one processor |
| Wait | `KPRCB.WaitLock` | The list of threads that went to sleep on one processor |

Take a lock only with its own function in `ke_x.h`, such as `KiAcquireThreadLock` or `KiAcquireDispatcherObject`. They assert the IRQL, and most of them feed the checker. On i386 the wait lock is the PRCB lock, so the two are never nested.

## Rules

- **Raise first.** `KiEnterDispatcher` raises to `SYNCH_LEVEL` and takes no lock. It only keeps the caller on its processor.
- **One object at a time.** Only `KiLockWaitObjects`, for a wait on all objects of a set, holds several object locks. It takes them by rising address, and each object once even when the caller named it twice.
- **Do not reach for a second object.** A signal holds one object and one waiting thread. The thread removes its other wait blocks itself once it runs again, in `KiEndThreadWait`. A wait completion packet queues a DPC, because its port is a second object.
- **Against the order, only try.** When the try fails, release what you hold, yield, and start again. `KiTimerExpiration` and `KiLockThreadQueue` are the two examples for objects, `KiStealReadyThread` for processors.
- **Look again after a release.** The state you read before you dropped a lock may have changed when you take it back.
- **Place threads without locks.** `KiReadyThread` only puts a thread on the deferred list of the current processor. `KiExitDispatcher` then gives it to a processor, which needs that processor's lock.
- **Ask for a dispatch last.** `KiTryPlaceReadyThread` only names the processor to interrupt. `KiReleasePlacedThread` sends the request once the thread lock is free, because that lock is the first one the woken thread takes.
- **A DPC may be queued under any of them.** `KeInsertQueueDpc` takes none of these locks.
- **Nothing foreign inside.** No waiting, no pageable memory and no call into a driver under these locks. A driver may hold its own spin lock when it calls `KeSetEvent`, so its lock is always the outer one.

## Checking

Boot a debug kernel with `/SMPDIAG`. It reports cycles in the order it sees. See [SMP checks](smp-checks.md).

## Source

`ntos/include/internal/ke_x.h` has the lock functions, `ntos/ke/dispatch.c`, `waitobj.c`, `ktimer.c` and `schedule.c` most of their users.
