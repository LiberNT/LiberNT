# Processors in the debugger

When one processor enters the kernel debugger, it stops all the others first. This page gives the states of that protocol and who may change them.

## States

`KPRCB.IpiFrozen` holds the state of each processor. The names below start with `IPI_FROZEN_STATE_` in the source.

| State | Meaning | Next state is written by |
|---|---|---|
| `RUNNING` | Normal work | The owner |
| `TARGET_FREEZE` | The owner asked this processor to stop | The processor itself |
| `SAVING` | It is saving its registers. They must not be read yet | The processor itself |
| `FROZEN` | It is stopped and its registers are complete | The owner |
| `THAW` | It may go on. It restores its registers | The processor itself |
| `OWNER` | It stopped the others and controls the debugger | The owner |

`IPI_FROZEN_FLAG_ACTIVE` is added to the state of the one processor that talks to the debugger. That is the owner, until the user switches to another processor.

## Stopping and going on

1. The processor that enters the debugger becomes the owner. Only one can: a second one stops as a target and waits.
2. The owner sets the others to `TARGET_FREEZE`, sends them an interrupt, and waits until each is `FROZEN`.
3. The debugger works on a machine that stands still.
4. The owner sets the others to `THAW` and waits until each is `RUNNING` again.

## Rules

- `SAVING` and `RUNNING` are answers of the stopped processor. The owner never writes them for it.
- A processor stops only where it can save complete registers. A path without a trap frame either leaves the request pending or captures its own context first.
- During a bug check the owner does not wait forever. It goes on without a processor that does not answer.

## Switching to another processor

- The debugger may switch only to a processor that is `FROZEN` or that is the owner. No other state has complete registers.
- A switch moves the active flag and nothing else. The owner stays the owner.
- When the user continues from another processor, that processor sets the owner to `THAW`. The owner then takes the active flag back and wakes everybody.

## Source

`freeze.c` in `ntos/ke/amd64`, `ntos/ke/arm64` and `ntos/ke/riscv64`, and `KxSwitchKdProcessor` for the switch.
