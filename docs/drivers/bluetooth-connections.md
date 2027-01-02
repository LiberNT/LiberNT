# Bluetooth connections

How a paired device is connected and disconnected on request, and why it stays disconnected afterwards.

## The user's disconnect holds

`IOCTL_BTHMINI_SET_CONNECTION` connects or disconnects one paired device. A disconnect sets `Held` in its `BTHMINI_REMOTE`. Without it the PC would bring the device back at once: the accept list reconnects every bonded LE device, and the audio driver retries its channel.

While `Held` is set, the PC starts no connection to the device:

| Path | Function |
|---|---|
| LE accept list | `BthLeAutoConnect` |
| Direct LE connection | `BthLeConnect` |
| Channel opened by a profile driver | `BthBrbOpenChannel` |
| Connection that was already on its way | `BthConnEvent` and `BthLeConnectionComplete` end it |

A new path that connects to a device on its own has to check `Held` too.

The hold ends when the user connects or pairs the device, when the device is removed, when the device itself connects, and when the radio restarts. It is kept in memory only.

## The user's connect

`BthConnConnectPaired` ends the hold and raises the link. For a classic device it also sends `BTHMINI_INDICATION_CONNECT` to every L2CAP server registered for that address, because the link alone carries no audio and no key. The profile driver then opens its channels: `A2dpServerIndication`, `HidBthServerIndication` and `HidAvrcpServerIndication`. The indication arrives on the radio's worker thread, so a profile driver must not wait in it.

The request stays in `ConnectRequest` until the link is up, the attempt fails or the caller cancels it. Every path that ends an attempt calls `BthConnFinishConnect`.

## The shell follows the radio

The radio reports each connect and disconnect with `GUID_BLUETOOTH_RADIO_IN_RANGE`. Settings, the taskbar flyouts and the notification icon listen through `BthWatchStart` in `radiolink.h` and do not poll. The watch keeps the radio open, so it closes its handle when the radio is about to be removed, and it tells its window only after the removal. A window that opened the radio in between would stop the removal.
