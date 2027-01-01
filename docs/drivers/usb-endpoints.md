# USB endpoints

The USB port driver keeps a `USBPORT_ENDPOINT` for every open pipe, with the memory of the miniport directly behind it. This page gives the states of an endpoint, who may delete it, and the order of the locks.

## States

`StateNext` is the state that was asked for, `StateLast` the one that was reached. `USBPORT_GetEndpointState` returns `USBPORT_ENDPOINT_UNKNOWN` while they differ.

| State | Meaning |
|---|---|
| `PAUSED` | The controller does not work on the endpoint, transfers can be taken back |
| `ACTIVE` | Transfers are sent |
| `REMOVE` | The pipe is closed, the endpoint leaves the schedule |
| `CLOSED` | The endpoint is on `EndpointClosedList` and waits for its deletion |

`USBPORT_SetEndpointState` tells the miniport, puts the endpoint on `EpStateChangeList` and asks for an interrupt at the next frame. `USBPORT_IsrDpcHandler` publishes the new state once a frame has passed, or once a miniport with `USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE` reports it. Then the endpoint gets a visit from `USBPORT_EndpointWorker`.

## Lost endpoints

An endpoint with `ENDPOINT_FLAG_NUKE` or `ENDPOINT_FLAG_CLOSED` is unknown to the miniport. Its state changes at once, and its transfers end without a miniport call.

Test the two flags and call the miniport within one hold of `MiniportSpinLock`. `USBPORT_NukeAllEndpoints` takes that lock after it has set the flag, so no call is under way when the memory of the miniport is cleared. Only `CloseEndpoint` still comes for an endpoint that was open, because the miniport frees its own memory there.

## Life time

- Only the worker thread deletes endpoints, in `USBPORT_FlushClosedEndpointList`.
- `LockCounter` and `TimeoutPin` keep an endpoint. Release them with `USBPORT_ReleaseEndpointLock` and `USBPORT_ReleaseEndpointPin`, which wake the worker thread when an endpoint waits for its deletion. Do not touch the endpoint after that.
- `USBPORT_IsrDpcHandler` holds an endpoint that is on no list for a moment. `USBPORT_BlockStateChanges` keeps it out while the endpoints to be deleted leave `EpStateChangeList`.
- `USBPORT_WorkerRequestDpc` visits nobody while state changes are blocked. When `USBPORT_UnblockStateChanges` returns `TRUE`, wake the worker thread.

## Lock order

| While holding | You may take |
|---|---|
| `FlushTransferSpinLock`, `FlushPendingTransferSpinLock` | `EndpointSpinLock` |
| `EndpointSpinLock` | `MiniportSpinLock`, `EndpointListSpinLock`, `StateChangeSpinLock`, `EpStateChangeSpinLock`, `DoneTransferSpinLock` |
| `MiniportSpinLock` | `EndpointListSpinLock`, `StateChangeSpinLock` |
| `EndpointListSpinLock` | `StateChangeSpinLock`, `EndpointClosedSpinLock` |

A miniport calls back into the port driver under `MiniportSpinLock`, for example with `USBPORT_InvalidateEndpointHandler`. So never take `MiniportSpinLock` while holding `EndpointListSpinLock` or `StateChangeSpinLock`.

## Source

`drivers/usb/usbport`: `pipe.c` opens endpoints, `epstate.c` changes their state, `epworker.c` visits them, `eplife.c` deletes them, `bandwidth.c` counts their share of the bus. `usbport.c` has the DPCs and the worker thread.
