# Screen reads

What a program gets when it copies pixels from the screen, and how the windows it must not see are left out. The kernel, the display driver `cdd` and the compositor `dwm` share these rules.

## The order of a read

Every GDI function that reads the screen first calls `UserCaptureExcludedRegion`. It does two things, once per read:

1. `IntCompositionPrepareScreenRead` makes sure that the read sees everything drawn before it.
2. It returns the region of the windows whose pixels must not be handed out. The function paints over that region after the copy.

A new function that reads the screen needs this call and no other one.

## Where the pixels come from

| Case | Source |
|---|---|
| The display can capture the desktop | The picture on the display |
| The display cannot capture (`ScreenMirrorNeeded`) | The copy that dwm gives with `DWM_ESCAPE_MIRROR_FRAME` |
| A window in the frame has `WDA_EXCLUDEFROMCAPTURE` | The copy, whatever the display can do (`ScreenMirrorHeld`) |

When the frame has no excluded window any more, `IntCompositionSetScreenMirror` takes the copy back with an empty frame, and the display is read again.

## Leaving a window out

The kernel marks an excluded window with `DWM_WINDOW_CAPTURE_EXCLUDED`. When a read waits for such a frame, dwm composes it twice:

1. Without the excluded windows. This picture goes to `cdd`. The windows below come out with their real glass, blur and shadow.
2. With them, and this picture goes to the display. The canvas still holds the first picture, so only the areas of the excluded windows are drawn again.

Frames that no read waits for are composed once. A `WDA_MONITOR` window stays in the picture, and the kernel blackens it.

## The capture stamp

A copy may be older than the wish to be left out. The kernel therefore counts in `g_CaptureStamp` each time a window becomes excluded. dwm gets the number with the frame and returns it with the copy.

- The numbers are equal: the copy already leaves out every excluded window.
- They differ, or the copy has the number 0: the copy may show an excluded window. The kernel covers that window and repaints its area from the windows below.

dwm never gives a copy that shows an excluded window while the kernel expects one without it. During a composition hold it keeps the last copy.

## Known gaps

- The repaint from the windows below knows no window region, no transparency and no compositor effect.
