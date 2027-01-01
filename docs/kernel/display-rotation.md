# Display rotation

A display can show the desktop turned by 90, 180 or 270 degrees. This page says which component uses which size, and who turns the picture.

## Sizes

| Unrotated size, as the monitor scans it out | Desktop size, width and height swapped at 90 and 270 |
|---|---|
| VidPN source mode, primary surface, `CommittedWidth` and `CommittedHeight` | `DEVMODEW` and `VIDEO_MODE_INFORMATION` |
| Target mode and its timing | `D3DKMT_DISPLAYMODE` |
| Output window of DWM | GDI surface and monitor rectangle |
| `DISPLAYCONFIG_SOURCE_MODE` and `DISPLAYCONFIG_VIDEO_SIGNAL_INFO`, as a Windows 11 test run shows | |

The orientation is a `DMDO_` value in GDI and win32k. `D3DDDI_ROTATION`, `D3DKMDT_VIDPN_PRESENT_PATH_ROTATION` and `DISPLAYCONFIG_ROTATION` hold the same value plus one.

## Who turns the picture

- Whoever writes the primary surface turns the picture. The path tells the miniport the rotation, but a miniport turns the picture itself only for a present that has the `Rotate` flag, and LiberNT never sets it.
- A driver that always turns the picture for a built-in panel, as `rpi5vc4` does for a portrait one, reports an unrotated path. A rotated one would have the picture turned twice.
- DWM turns the frame it draws, in the pixel shader (`frameUV`). It gets the orientation of each display in `DWM_FRAME_HEADER.Turns`.
- Without DWM, GDI draws an unturned desktop into system memory, and dxgkrnl turns it when it presents (`DisplayTurnRect`, `DisplayTurnBits`).
- The pixel at x, y of a desktop with the size W, H is on the primary surface at y, W-1-x for `DMDO_90`, at W-1-x, H-1-y for `DMDO_180` and at H-1-y, x for `DMDO_270`.

## What a rotated display does not use

- The hardware pointer: who has to turn its shape and position is not known, so dxgkrnl hides it and takes no shape. cdd offers no hardware pointer in a rotated mode, although the graphics card has one in every mode. One rotated display is enough: DWM then draws the pointer on all displays (`CDD_ESCAPE_HW_POINTER`), and GDI does without DWM.
- Independent flip and exclusive scanout of an application's own surface: DWM composes the window instead.

## Which modes exist

dxgkrnl lists a mode for each orientation that the miniport reports in `RotationSupport` of the path. A mode change without `DM_DISPLAYORIENTATION` takes the stored orientation, so win32k names the current one (`UserKeepOrientation`) whenever it changes a display on its own, for example to move it beside a neighbour.
