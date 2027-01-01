# Shared flag words

When two processors change different bits of the same word with plain stores, one change can be lost. This page says when a flag needs an interlocked operation and when it does not.

## The problem

`Object->Flags |= A` reads the word, sets the bit and writes the word back. If another processor sets `B` between the read and the write, `B` is gone. A bit field does the same, because the compiler writes the whole word around it.

A lock helps only when every writer of the word holds that same lock. Two locks that each protect "their" bit do not.

## The rule

| The word | How to change it |
|---|---|
| Several threads or processors can write it | Interlocked, for every bit and every writer |
| Every writer holds the same lock | A plain store is correct. Assert the lock |
| Nobody else can reach the object yet, or any more | A plain store is correct |
| Only its own thread writes it, never an interrupt, a DPC or an APC | A plain store is correct |

One plain writer is enough to lose the bits of the interlocked ones. Convert a word completely or not at all.

## How to write it

| Task | Use |
|---|---|
| Set bits | `InterlockedOr` |
| Clear bits | `InterlockedAnd` with the complement |
| Set or clear one bit and learn its old value | `InterlockedBitTestAndSet`, `InterlockedBitTestAndReset` |
| Several bits that must change together, or depend on each other | A loop around `InterlockedCompareExchange` |

- Decide on the value the operation returned. A second read may see a newer value.
- Use the helper when the word has one, such as `PspSetProcessFlag` and `PspSetCrossThreadFlag`.
- When a structure declares the word as a bit field, give the bit a number, use it on the whole word, and check with `C_ASSERT` that both mean the same bit.
- An interlocked flag does not protect other fields. If a flag says that data is ready, write the data first and read the flag with acquire semantics.

## Source

The helpers for processes and threads are in `ntos/include/internal/ps_x.h`.
