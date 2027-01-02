# Waits, signals and timers

How a thread goes to sleep on an object without missing its signal, who may wake it, and what a timer does when it comes due.

## How a wait works

1. The thread raises to `SYNCH_LEVEL` and sets its wait register to *in progress*.
2. It locks the object. If the object is signalled, it takes the signal and returns.
3. Otherwise it puts a wait block on the object's list and releases the object. Both happen under one hold of the lock, so no signal falls in between.
4. With a timeout, it arms its own timer and puts a wait block on that too.
5. Under its thread lock it checks that nothing has ended the wait yet and that no APC is pending. Then it commits and leaves the processor.
6. When it runs again, it takes its remaining wait blocks off the other objects and cancels its timer.

If step 5 finds that something happened, the thread does not sleep. It cleans up and starts again with the time that is left.

## The wait register

`KTHREAD.WaitRegister.State` says how far the wait is. It changes only under the thread lock, except for the first value, which the thread sets before any wait block is visible.

| State | Meaning | Set by |
|---|---|---|
| `KI_WAIT_IN_PROGRESS` | The thread still runs and publishes its wait blocks | The thread |
| `KI_WAIT_COMMITTED` | The thread sleeps. Whoever holds its lock may end the wait | The thread |
| `KI_WAIT_ABORTED` | The wait is over, or the thread has to look at its objects again | The waker, or the thread |
| `KI_WAIT_SATISFIED` | A signal that leaves no trace ended the wait before the thread slept. `WaitStatus` has the result | The waker |

A pulse needs the last state. It closes the event again at once, so a thread that looked again would find nothing.

## Rules for the waker

- Hold the object, then lock the thread with `KiLockCommittedWaiter`, or with `KiLockWaiterOrSatisfy` when the signal leaves no trace.
- End the wait only when the state is *committed*, with `KiUnwaitThread`. The thread lock makes sure that only one waker does it.

## Rules for the waiting thread

- A kernel APC can run as soon as the IRQL is lowered. It may wait itself, and its wait uses the same wait register and `WaitStatus`. Read the result of a wait before you lower the IRQL.
- `STATUS_KERNEL_APC` is internal. The wait functions restart the wait and never return it.
- A wait with a timeout of zero never sleeps.

## What a signal releases

| Object | Released | Afterwards |
|---|---|---|
| Notification event, notification timer | Every waiter | Stays signalled |
| Synchronization event, synchronization timer | One waiter | Not signalled |
| Semaphore | One waiter for each count | The count goes down |
| Mutant | One waiter, which becomes the owner | The owner may take it again |
| Process, thread | Every waiter | Stays signalled |

- A wait for *any* object takes the signal and ends. A wait for *all* objects is only told to look again, and takes the signals when all of them are there at once.
- `KePulseEvent` releases only threads that wait at that moment, and leaves the event closed.
- `KeSetEvent`, `KePulseEvent`, `KeReleaseSemaphore` and `KeReleaseMutex` with `Wait` set return at `DISPATCH_LEVEL` and hold no lock. The caller must wait right away, and that wait puts back the IRQL from before the signal. Other processors keep running in between.

## What a wait returns

| Status | Reason |
|---|---|
| `STATUS_WAIT_0` + n | Object n ended the wait. 0 when all objects were asked for |
| `STATUS_ABANDONED_WAIT_0` + n | The same, and the owner of a mutant ended without releasing it |
| `STATUS_TIMEOUT` | The time ran out. `KeDelayExecutionThread` returns `STATUS_SUCCESS` instead |
| `STATUS_USER_APC` | A user APC has to run |
| `STATUS_ALERTED` | The thread was alerted |

A thread can wait for 3 objects with its own wait blocks and for 64 with an array from the caller. More stops the system with `MAXIMUM_WAIT_OBJECTS_EXCEEDED`. A mutant that its owner takes too often raises `STATUS_MUTANT_LIMIT_EXCEEDED`.

## Timers

- An armed timer sits in one of 512 buckets, chosen by its due time. The clock queues a DPC when a bucket has something due, and `KiTimerExpiration` empties it.
- A timer that is already due when it is armed fires at once.
- When a timer fires, it is signalled, its waiters are released, a periodic timer is armed again, and then its DPC runs.
- `KeCancelTimer` returns `FALSE` when the timer was not armed. A DPC that is already queued still runs. Call `KeFlushQueuedDpcs` before you free the memory.

The nesting of the locks is in [Dispatcher lock order](lock-order.md).

## Source

`ntos/ke/waitobj.c`, `dispatch.c`, `syncobj.c`, `ktimer.c`, and the wait register functions in `ntos/include/internal/ke_x.h`.
