# LiberNT Win32k: the Windows 11 graphical subsystem

This directory replaces the ReactOS win32ss tree. Nothing in it derives from
ReactOS: no file, no structure, no NT4/NT5 design. It is written for the shape
Windows 11 has, from the facts listed under "Evidence".

## Why the old tree was dropped

The ReactOS tree is the NT5 design:

- one `win32k.sys` that holds the window manager, GDI, the display drivers'
  engine and the font drivers;
- a service table ordered as "Windows 2003 Service Pack 2 x64";
- user32 talking to the kernel through `NtUserCallNoParam`,
  `NtUserCallOneParam`, `NtUserCallTwoParam` and `NtUserCallHwnd*`
  multiplexers keyed by routine numbers;
- XDDM display drivers on `videoprt.sys`, and GDI drawing to the screen
  directly.

Windows 11 has none of these. Its win32k is three session drivers, its system
service list has no routine-number multiplexers at all, its display path is
WDDM only, and the D3DKMT services go straight to `dxgkrnl.sys`.

## Components

| Module | Mode | Role |
|---|---|---|
| `win32k.sys` | kernel, system | Entry the session manager loads; every session enters it again. Owns the system service table (index 1) and registers it, establishes the Win32 callouts, keeps the slot of each session's state (`W32GetSessionState`, `W32GetUserSessionState`), and exports the GDI driver interface (`Eng*`, `*OBJ_*`) that display, font and printer drivers link against. |
| `win32kbase.sys` | kernel, system | Base services every other part needs: session state, the process, thread, job and object callouts, the USER and GDI handle managers, window stations, desktops and desktop heaps, input (raw input manager threads, the input queues' sources), the display device list, the GDI driver loader, PDEVs and the engine core (`Eng*` memory, semaphores, surfaces, palettes, clipping, `EngBitBlt`), the binding to `dxgkrnl.sys`, power. |
| `win32kfull.sys` | kernel, system | The window manager (classes, windows, z-order, activation, focus, message queues, hooks, timers, menus, painting) and GDI (DCs, brushes, pens, regions, fonts, and the drawing half of the engine: `EngTextOut`, the path and line calls, stretching, alpha, gradients and the software pointer). |
| `cdd.dll` | kernel, system | Canonical Display Driver: the only GDI display driver of a WDDM adapter, a demand-start driver (`Services\cdd`) whose `\Device\Cdd` gives its `DrvEnableDriver`. GDI draws into its surfaces; it presents through `dxgkrnl.sys`. |
| `win32u.dll` | user | One system-call stub per service. Every user-mode caller of the kernel side goes through it; nothing else holds a copy of the stubs. |
| `user32.dll` | user | Windowing client: window procedures, the client side of messages, the built-in control classes, the kernel callbacks (`PEB.KernelCallbackTable`). |
| `gdi32.dll` | user | Thin export surface. Everything forwards to `gdi32full.dll`, except `D3DKMT*`, which forwards to the `NtGdiDdDDI*` stubs of `win32u.dll`. |
| `gdi32full.dll` | user | GDI client: DC attribute caching, metafiles, the client half of fonts and bitmaps. |
| `imm32.dll` | user | Input method client. |
| `winsrv.dll` | user, csrss | `UserServerDllInitialization`: connects csrss to the session's win32k, starts the session's system threads, carries shutdown and hard errors. Not written yet: its API table (`ExitWindowsEx`, `EndTask`, cancelling a shutdown, logon) and the hard error box, so `ExitWindowsEx` reaches no server: user32's own, from Wine, starts `wineboot.exe`. |

### Load and start order

1. The session manager creates the session and loads
   `\SystemRoot\System32\win32k.sys` with
   `NtSetSystemInformation(SystemExtendServiceTableInformation)`. The first
   session loads it as a system image, mapped in every process; a later
   session finds it loaded. The kernel enters `DriverEntry` once for each
   session. Its imports bring in `win32kbase.sys` and `win32kfull.sys`, and
   `dxgkrnl.sys` for the services that live there.
2. `DriverEntry` gives the session its state: win32kbase and win32kfull each
   build their area of it and start the session in it. The first session
   then calls `KeAddSystemServiceTable` for table 1 and
   `PsEstablishWin32Callouts`.
3. The session manager starts csrss with
   `ServerDll=winsrv:UserServerDllInitialization,3`. winsrv calls
   `NtUserInitialize`, which opens the display devices, loads their display
   driver (`ZwLoadDriver` of `Services\cdd`, then `\Device\cdd` for its
   entry) and creates the primary surfaces, then starts the raw input and
   desktop threads.
4. winlogon creates `WinSta0` and its desktops and switches to `Winlogon`.

### System services

`include/w32ksvc.h` lists every Windows 11 service once:

    W32KSVC(Name, ArgumentCount, Provider, ConversionFailure)

- `Name` without its `Nt` prefix.
- `ArgumentCount` is the number of arguments of the Windows prototype.
- `Provider` says where the service is implemented: `BASE`
  (`win32kbase.sys`), `FULL` (`win32kfull.sys`), `DXG` (`dxgkrnl.sys`,
  bound by import, as Windows 11 binds them), or `STUB`.
- `ConversionFailure` is what the kernel returns from the service when the
  calling thread cannot become a GUI thread.

The same list generates the service table and argument table of
`win32k.sys`, the stubs of `win32u.dll`, and the WoW64 thunk table. Service
numbers are `0x1000` plus the index in this list. The first 1474 rows follow
the order of the 26100 `win32k.sys` service table; the 17 services that table
does not have follow it.

`ArgumentCount` comes from two measurements. Above four arguments it is the
26100 `W32pArgumentTable` byte (four times the stack arguments past the four
in registers), which covers all 1474 rows. At four or fewer that table holds
0, and the count is the one the 32-bit `win32u.dll` public symbols give
(`_NtX@N`, `N / 4`), from the build installed on the host. Five rows without a
32-bit stub take four arguments, the bound the table gives, with a `FIXME` in
their definition. Eight rows keep the argument list LiberNT takes, one more
than Windows passes, with a `FIXME` above the row, because which argument
Windows drops is not measured. A written service whose Windows list is longer
than its Wine counterpart takes the extra arguments last and ignores them;
`sdk/include/wine/ntuser.h` maps the Wine argument lists onto the Windows ones,
so the Wine sources keep calling with theirs.

A `STUB` service returns what a failed call of its kind returns: `0` with
`ERROR_CALL_NOT_IMPLEMENTED` as the thread's last error for the `NtUser*` and
`NtGdi*` calls, `STATUS_NOT_IMPLEMENTED` for the NTSTATUS families
(`NtGdiDdDDI*`, `NtDxgk*`, `NtDComposition*`, `NtMIT*`, `NtRIM*`, the
composition and token-manager calls).

A written service reaches a 32-bit caller through its `wow64_` thunk in
`dll/win32/wow64win`, which widens handles and pointers and converts every
structure whose layout differs between the two pointer sizes (window actions,
combo box, gesture, touch input, pointer device and touch contact records,
`POLYTEXTW`, the IME hotkey layout). A service without a thunk fails for
32-bit callers as a `STUB` does. `ConsoleControl`, `Initialize`, `GetEntry`
and `DrainThreadCoreMessagingCompletions2` have none: only 64-bit system
processes call the first two, and the other two carry layouts (the 20-byte
handle entry, the WoW64 dispatcher record) that are not written for 32-bit
threads yet.

The 1491 rows split into 103 `BASE`, 1136 `FULL`, 212 `DXG` and 40 `STUB`.
A `STUB` row is a service the 26100 table carries that no desktop module
provides: neither `win32kfull.sys` nor `win32kbase.sys` exports it in the
26100 x64 build or the ARM64 reference build, and no `dxgkrnl.sys` does
either (Moderncore window targets, the MinUser queue and input-transform
calls, the minuser input-thread messages, shared window data, suppressed
window actions and the other shell-only rows). `win32k.sys` resolves those
names at run time and finds nothing, so LiberNT leaves them unprovided and
`win32kfull.sys` does not export them. A row whose component is not written
yet stays in `win32kfull/absentcore.c` and fails as Windows fails without
that component (`STATUS_NOT_SUPPORTED`), with a `TODO` naming the component.
Every user service has a definition: where the component behind one is
missing, the service checks its arguments and refuses with a `TODO` naming
the component, and where its shape is not measured a `FIXME` names the
arguments that stand in.

### User-mode export surfaces

`user32.dll`, `gdi32.dll` and `imm32.dll` export the Windows 11 public
surface. A function that is not written yet returns `0` with
`ERROR_CALL_NOT_IMPLEMENTED`, as a failing call does. It never raises: an
application that probes a function must see a failure, not a crash. On x86 a
stub removes exactly the argument bytes of the Windows function.

### Kernel ↔ user contract

Private to LiberNT, kept in `include/w32kshared.h`:

- the kernel callback numbers (`PEB.KernelCallbackTable` slots);
- the per-thread client information kept in `TEB.Win32ClientInfo`;
- the shared, read-only views (handle table, desktop heap) once they exist.

No layout here is a Windows ABI. Applications reach none of it except through
documented calls.

- A thread becomes a GUI thread only when its process answers the client thread
  setup callback, the last thing `W32kCreateThreadState` does. A process without
  `user32` has no callback table and its services fail instead of waiting. csrss,
  and everything before csrss is known, is exempt.
- `user32` calls `GdiProcessSetup` of `gdi32` once its callback table is set.
  The `DllMain` of `gdi32` calls no win32k service.
- `fontdrvhost` loads no `user32` and has a table of its own with that one
  callback.

### Handles

- USER objects count against the process that owns them, or that owns their
  thread: past the `USERProcessHandleQuota` limit (10000 by default, 200 to
  18000) creating one fails with `ERROR_NO_MORE_USER_HANDLES`, except raw
  input and clipboard data, which belong to the system.
- USER handles: low 16 bits index the session's handle table, high 16 bits
  are the entry's reuse count. A handle stays invalid once its object is
  destroyed until the slot's count wraps. The upper 32 bits of a 64-bit handle
  are ignored. A count of `0xFFFF` stands for any count, and a count of 0 does
  so for 32-bit programs only; `GetWindowThreadProcessId` takes neither.
- GDI handles: low 16 bits index the table, bits 16 to 22 carry the object
  type, bit 23 marks a stock object, the high byte the reuse count. The type
  bits are what `GetObjectType` reads.
- `GetCurrentObject(OBJ_BITMAP)` on the DC of a window or display returns the
  handle of the engine's surface, so every surface has the layout of a bitmap
  (`W32K_BITMAP`). Three functions turn a bitmap handle into an object:
  `W32kReferenceBitmap` takes only bitmaps that were created as such, for
  selecting and for masks; `W32kReferenceBitmapInfo` also takes the picture of
  a window or display, for sizes and formats; `W32kReferenceBitmapBits` is for
  reading and writing pixels. The last one gives an empty bitmap of the same
  size for a display, and for a window protected from capture when another
  process asks.
- Engine objects (`W32K_GDI_CREATE_ENGINE`) are deleted only by the engine
  (`W32kDeleteEngineObject`). `DeleteObject` on one reports success and does
  nothing. A palette the engine makes for a program stops being one when it is
  given to the process.

### Calls answered in user mode

- `user32` runs the window procedure itself (`user32/ownwindow.c`) when a
  thread sends to, or dispatches a message of, a window of its own. It reads
  the procedure from the window's shared view. The kernel is asked for the
  windows of other threads, for the menu, desktop, icon title and message
  classes, for console owners, and for a sent message while the session has a
  `WH_CALLWNDPROC` or `WH_CALLWNDPROCRET` hook.
- `W32K_USER_SYSTEM_INFO.WindowProcHooks` counts those hooks.
  `win32kfull/hook.c` changes it, through `W32kPublishWindowProcHook`, where a
  hook joins or leaves its chain.
- `include/w32kdefproc.h` lists the messages the kernel's default window
  procedure acts on. `DefWindowProc` answers every other message with 0
  without a system call, so a case added to `W32kDefWindowProc` needs its
  message in that list; the procedure asserts when the two disagree.
- `GetKeyState` and `GetAsyncKeyState` keep what they have read in the calling
  thread's `TEB.Win32ClientInfo` (`W32K_KEY_CACHE`).
  `W32K_USER_SYSTEM_INFO.KeyStateGeneration` says whether it still holds: code
  that changes a key state, the foreground, a queue's windows or its waiting
  key and button messages calls `W32kKeyStateChanged` under the exclusive user
  lock. A new reason for a key to read differently needs that call as well.

### Drawing in memory

`EngBitBlt` and halftone stretches take the pixels of a row in runs of up to
`W32K_ENG_RUN`: `W32kEngReadRun` turns them into 32-bit values,
`W32kEngTranslateRun` translates the colors, and `W32kEngWriteRun` stores them.
A run stays inside one row of a surface. The result is the one `W32kEngGetPixel`,
`W32kEngTranslate` and `W32kEngPutPixel` give pixel by pixel, and the host tests
compare the two.

A path fill hands `EngBitBlt` one rectangle for the rows that cover the same
columns. Smooth text works out a mixture of text color and background once for
each background color it meets.

The files with these loops are built with `-O2` in every build type, and the
loops themselves without the undefined behavior and bounds checks, which would
keep them from being vectorized. Such a loop is a function of its own
(`W32K_PIXEL_LOOP`), so the code around it keeps its checks; a helper that works
on one pixel inside a loop is a `W32K_PIXEL_STEP`.

### Display

Display devices come from `HKLM\HARDWARE\DEVICEMAP\VIDEO`, which `dxgkrnl.sys`
fills for every WDDM display. Each device's display driver is `cdd.dll`;
`win32kbase` loads it with the GDI driver loader, enables its PDEV and primary
surface, and draws through the hooks it reports and `Eng*` for the rest.
There is no XDDM path: no `videoprt.sys`, no miniport display drivers.

`cdd.dll` imports the GDI driver interface from `win32k.sys`, whose exports
forward to `win32kbase.sys` and `win32kfull.sys`. It only records damage in its
drawing hooks and presents when the engine calls `DrvSynchronizeSurface` with
`DSS_FLUSH_EVENT`, as it asks with `GCAPS2_SYNCFLUSH`; the engine does that at
the end of every batch of drawing (`W32kEngFlushSurface`).

The console session is the first session other than 0 that starts a display:
session 0 never owns the console. Every other session has a display without a
device (`win32kbase/eng/stubdisp.c`): `win32kbase` starts the driver `StubDisp`,
part of the module, through the same loader, with a bitmap of 1024 x 768 in
32 bits as its primary. Services so get the metrics, device capabilities,
cursors, icons and bitmaps of a screen. Its one monitor is `WinDisc`, its PDEV
has no `Device` and no `DeviceFile` (`W32kIsStubDisplay`), and nothing may ask it
for a monitor, a source or a callout. No desktop of such a session is the input
desktop (`W32kIsInputDesktop`), so its screen DCs draw nowhere, and it has no
display devices, no display paths, no mouse and no mode changes.

### Window manager

`win32kfull` holds the window manager: classes, windows and their positions,
message queues, painting and the DC cache. `win32kbase` holds what both halves
share: the USER handle table, object references and the thread lock chain.

- Painting: each window keeps its update region and an internal-paint flag.
  `RedrawWindow`, `InvalidateRect`/`ValidateRect` and window moves change the
  regions; `WM_PAINT` is not queued but produced when the queue is read and a
  window of the thread needs painting. `BeginPaint` validates, sends
  `WM_NCPAINT` and `WM_ERASEBKGND` as the pending flags ask, and returns a DC
  clipped to the update region. The contract is the message sequences of the
  Windows-run `user32/tests/msg.c`. `RDW_UPDATENOW` paints every invalid child
  as well unless `RDW_NOCHILDREN` is given, while `RDW_ERASENOW` alone goes only
  below windows without `WS_CLIPCHILDREN` or takes `RDW_ALLCHILDREN`.
- DC cache: window DCs come from a cache owned by the window manager. Each
  entry records the window and the thread that owns it, and is released when
  either goes away. The visible region comes from the window tree
  (`WS_CLIPCHILDREN`, `WS_CLIPSIBLINGS`, the windows above).
- Held mouse buttons: from a press until every button is up the mouse belongs to
  the thread that got the press (`W32kButtonTarget` in `mouse.c`), also over the
  windows of other threads. Input queued in that time gets its window when it is
  read: the capture window of the queue, else the window at the pointer. A
  window that takes the capture on the press so gets the moves that were already
  queued, and input over a window of another thread is dropped.
- Queue events (`ShowWindowAsync`, activation from other threads, arranging by
  key) run when the thread peeks for both sent messages and input. A message sent
  while one of them runs is received by the same peek or still ends the next
  wait. Events end only waits that ask for `QS_SENDMESSAGE`.
- Mouse tracking: when the mouse goes to the window of another thread, the
  tracked thread is woken, but `WM_MOUSELEAVE` is posted only while it reads its
  queue. That read does not return it, the next one does.
- Arranged windows: `arrange.h` holds the zones, the arrangements and their
  places, `arrange.c` the state. A window keeps its normal rectangle while it is
  arranged; `Arrangement` and `ArrangedRect` survive minimizing, and maximizing or
  a restore to normal ends them. Only the thread of the window arranges it, so
  the keys queue an event to it.
- Thread locks: a reference held across a user-mode callback is pushed on the
  thread's lock chain (`W32kThreadLock`/`W32kThreadUnlock`, in `win32kbase`).
  A thread that dies inside a callback leaves its kernel frames behind;
  `W32kDestroyThreadState` releases its chain before the window manager tears
  the thread down, so no window, class or queue stays referenced.
- An exception that leaves a user-mode callback goes to the process unhandled
  exception filter (`KiUserCallbackDispatcherHandler` in `ntdll`). The process
  resumes if the filter returns `EXCEPTION_CONTINUE_EXECUTION` and is
  terminated with exit code 0xFF otherwise; it never reaches the frames of the
  thread below the system call.
- Lock order: the session's USER lock first, then a DC's lock; the region lock,
  the palette lock and the GDI handle lock are leaves, taken with nothing else
  acquired after them. The USER lock is dropped around every user-mode callback
  (`W32kLeaveUserForCallout`). A call that reads one DC and draws on another
  (`BitBlt`, `StretchBlt`) locks both through `W32kLockDcPair`: one lock when
  the handles name the same DC, otherwise the two in address order.
- A DIB section's bits live in its owner's address space, mapped from the
  caller's section or allocated there, and are secured with
  `MmSecureVirtualMemory` for the bitmap's lifetime. A DIB passed to a
  transfer (`StretchDIBits`, `SetDIBitsToDevice`, `SetDIBits`,
  `CreateDIBitmap`) is copied into a temporary engine surface with a palette
  built from its color table or masks; `DIB_PAL_COLORS` indexes the DC's
  logical palette. `GetDIBits` converts the bitmap into a kernel buffer in the
  caller's format and copies it out.
- Logical palettes (`win32kfull/gdi/palette.c`, a port of Wine 11's
  `win32u/palette.c`) are GDI objects owned by their process; their entries
  are read and written under the palette lock, and user memory is
  only touched outside it. A DC holds a referenced palette, the stock
  `DEFAULT_PALETTE` until `SelectPalette`.
- While a compositor is attached, each top-level window draws into its own
  redirection bitmap (`win32kfull/redirect.c`): a 32bpp top-down surface over
  a pagefile section mapped in session space, created when a DC of the window
  is first set up, recreated at a new size with the kept pixels, and deleted
  with the window or when it stops being composed (the compositor's own
  windows). A `WS_EX_NOREDIRECTIONBITMAP` window keeps its composition entry
  without a bitmap. A window DC
  holds a reference on the bitmap it is retargeted to (`W32kRedirectDc`); its
  visible region is computed inside its top-level window, which other
  top-level windows no longer clip, in that window's coordinates. Every draw
  adds its rectangle to the bitmap's dirty rectangle (`W32kDrawEnd`). Without
  a compositor, DCs draw on the primary surface, clipped by the top-level
  windows above them.
- The compositor (`win32kfull/compose.c`) is the session's `dwm.exe`, which
  reaches the kernel through a private escape of `NtGdiExtEscape`
  (`include/w32kdwm.h`, the `dwmkclient` library). It is a native process: a
  32-bit process cannot attach, and the requests applications make (blur,
  DX surfaces, DirectComposition, flush) have one layout in both widths, so
  a WoW64 caller needs no translation. Attaching gives it a wake
  event, makes it the session's DirectComposition compositor, registers it
  with dxgkrnl and repaints the desktop into redirection bitmaps. Each frame
  it pulls lists the shown redirected windows bottom first with the surface
  slot, generation, update ids and dirty rectangle of each bitmap and the
  screen damage; it opens a bitmap's section read-only by slot and
  generation. `DwmFlush` waits until the compositor presents the frame that
  took everything drawn before the call, by any process, or a frame it has
  taken already; it returns at once when nothing waits to be shown or the
  screen is not composed. The compositor's exit detaches it and repaints
  the desktop on the primary surface.
- A frame the compositor took and never presented is lost, as after a change of
  the display mode. The next frame is then drawn in full, and who waited in
  `DwmFlush` for the lost one waits for this.
- `DwmFlush` does not wait for an output the compositor reported as occluded. A
  change of the display ends that: the report was about the output before, and
  the compositor presents to the new one or reports it again.
- Producers publish the client surfaces of their windows through the same
  escape (`win32kfull/dxpub.c`): a GPU texture shared by its global handle
  (`PUBLISH`, from the D3D and DXGI swap chains), or a linear surface they
  register, issue and update (`REGISTER`, `ISSUE`, `UPDATE`, from dwmapi for
  the OpenGL and wined3d presents). The surface hangs off the entry of the
  window's top-level window and its frame fields place it over the client of
  the window that published it. A copied frame's ready event is set once the
  compositor acknowledges it; a retained frame belongs to the compositor from
  the frame that reports it until it releases it or reports it idle, and a
  destroyed window or a detached compositor releases what it still held.
  The GDI path through a GPU copy of the redirection bitmap (`ISSUE_GDI`,
  `UPDATE_GDI`) waits for the display driver's redirection device bitmap.
- The window attributes the compositor draws behind a window live on its
  composition entry (`win32kfull/dwmattr.c`). `DwmEnableBlurBehindWindow`
  sets the blur state, its transition on maximize and a copy of the region,
  taken when the call is made, in client coordinates; no region means the
  whole client. Each frame gives the blur rectangles in window coordinates,
  clipped to the client, in the frame's blur array, with the background
  effect the window's `LiberNT.Dwm.BackgroundEffect` property asks for.
  A window region (`SetWindowRgn`) shapes the window: its rectangles, in
  window coordinates and limited to the window, go in the frame's shape
  array, an empty region showing nothing; setting a region redraws the
  window in the next frame even when the caller asks for no redraw.
- Each frame also carries the attributes the compositor draws a window
  with (`win32kfull/frameattr.c`): caption, border and text colors,
  corner radius, the chrome it draws (caption, border, buttons), resize
  borders, the backdrop material and the frame extended into the client
  area. They come from the window's styles and from the properties dwmapi
  and uxtheme set on it; nothing is read from user mode while the frame is
  built. Setting or removing one of those properties (`LiberNT.Dwm.*`)
  redraws the window in the next frame.
- The theme's settings for the whole screen sit on the desktop window, and
  setting or removing one redraws the whole screen in the next frame. While
  the theme or the taskbar holds the composition (a start time no older
  than `DWM_COMPOSITION_HOLD_MS`) a frame presents nothing, keeps the
  pending damage and asks to be pulled again, and `DwmFlush` returns at
  once. A frame also carries the glass clip and the progress of the close
  transition.
- The theme engine publishes its settings through the LiberNT range of
  `SystemParametersInfo` (`SPI_LNT_FIRST`-`SPI_LNT_LAST`, `lntspi.h`):
  win32kbase captures the structure and win32kfull keeps it in the session
  (`win32kfull/lntspi.c`), refusing a wrong size or a value out of range
  with `ERROR_INVALID_PARAMETER`, and setting all zero brings the system
  look back. A changed window shadow redraws the screen; every frame carries
  its active and inactive layers. Not written yet: the menus reading the
  menu metrics, glass and arrow, which waits for themed menus drawn through
  the user API hook.
- A captioned top-level window that hides while it has content, with
  animations on and its transitions not disabled, leaves its surface slot
  and generation in the next frame's closed list, with the close transition
  and curve the theme sets, scaled by the animation speed. Up to
  `DWM_MAX_CLOSED_WINDOWS` wait for a frame; the compositor's exit drops
  them.
- `PrintWindow` with `PW_RENDERFULLCONTENT` asks the compositor for the
  window as it draws it, its caption and frame included
  (`win32kfull/winread.c`): the read is queued, named in the next frame,
  answered with the compositor's pixels and copied into the caller's DC,
  whose coordinates and clip region do not count. The caller waits outside
  the user lock; a compositor that exits fails every queued read, and a
  refused or empty answer falls back to the window's own bitmap. Without
  that flag the window prints itself.
- A read of a window DC (`BitBlt` and the other copies, `GetPixel`) gets the
  window the same way: its frame as the compositor draws it and its client
  area with the frames of blt-model swap chains and OpenGL, while those of a
  flip-model swap chain stay out. The last picture of an opaque frame is kept
  for a second. A held composition answers no such read.
- GDI that draws into a window with a presented frame draws into that frame:
  the frame is first merged into the window's bitmap (`win32kfull/dxpub.c`),
  outside the user lock, then the window presents its next frames into the
  bitmap directly. A window goes back to its own frames after a number of
  presents without GDI, and when its bitmap is dropped or it gets another
  parent.
- The screen shows finished pictures only, each rule for at most
  `W32K_HELD_PICTURE_TIME`. A new window appears once no window of its tree
  waits for a `WM_PAINT` (`W32kDefersPicture`), unless a program reads it, its
  thread calls `DwmFlush`, or it is drawn with `UpdateLayeredWindow`. Between
  `BeginPaint` and `EndPaint` the picture from before stays. A resized window
  keeps the bitmap, size and generation the screen shows (`Held` of the
  composition entry) until its tree has painted. A `WM_PAINT` that drew nothing
  into the client area belongs to a program that draws from another thread, so
  the picture stays until that drawing comes, for at most
  `W32K_LATE_CONTENT_TIME`. When the next size comes, a size the window has
  finished becomes the held picture even if no frame showed it, so a fast drag
  shows every size the program could finish. The window's bitmap is fitted to
  its rectangle while the frame is built, so a frame never names a window larger
  than its bitmap.
- A frame, its outline and its shadow need an edge: a caption, `WS_THICKFRAME`,
  or `WS_EX_WINDOWEDGE` or `WS_BORDER` with a client area smaller than the
  window (`W32kHasFrameEdge`).
- Every call that changes a window named by a handle of the program gets it with
  `W32kValidateWindowToChange`, which refuses the windows of a process of higher
  integrity. The default window procedure checks in the kernel, per message
  (`W32kDefaultProcAllows`), because a program can call it for any window. A menu
  of such a process is an invalid handle for a change and readable otherwise
  (`W32kMayChangeMenu`).
- The default window procedure acts on a window of another thread as on an own
  one, with these exceptions: `WM_CLOSE` is refused like `DestroyWindow`,
  `WM_NCDESTROY` leaves the window alone, and the modal loops of a menu, a move
  and a resize never start, because they read the input of the calling thread.
  `TrackPopupMenu` fails; `SC_KEYMENU` is posted to the window, whose thread
  opens the menu.
- A layered child without attributes and without a picture, or with
  `WS_EX_NOREDIRECTIONBITMAP`, shows nothing (`W32kIsLayeredWithoutPicture`).
  It cuts nothing out of its parent and its siblings, and the region of its own
  DC is empty. One without attributes and picture is not hit by the mouse
  either.
- A layered child with attributes or a picture draws into a bitmap of its own
  (`overlay.c`), and so do the windows inside it (`W32kRedirectionHolder`). It
  cuts nothing out of its parent and its siblings either, and the compositor
  blends it over them: its opacity is the product of its own, that of the
  layered children around it and that of the top-level window, and its visible
  part is what its parents and the windows above it leave of it
  (`W32kFillLayerShape`). `W32kUpdateLayer` is called after every change of the
  style, the attributes, the size and the parent, and gives or takes the
  bitmap. When that changes, the DCs are calculated again and the parent and
  the other children paint where the child was cut out of them. Gaps: without a
  compositor, in a window that is stretched to the DPI of the screen and
  without the memory for the bitmap, the child draws into the bitmap of its
  parent and is not blended; it is not rounded with a corner of its top-level
  window.
- A child without a bitmap that moves, changes its order or its look has no
  entry in the frame. It still asks for a frame when its top-level window has
  children with pictures (`W32kWakeForChildFrames`), because it covers or
  uncovers them.
- A frame keeps a reference on the section of every bitmap it names until the
  next frame is taken, so the compositor can open them although the window was
  resized or closed since.
- The damage of a frame tells a changed place, look or stacking (the whole
  window with its shadow) from drawn pixels or a published layer (the client
  content). The compositor is woken once for all damage added until it takes
  the next frame.
- Display devices come and go while the system runs. `win32kbase/dispdev.c` keeps
  one list for all sessions, sorted by number, and holds no device open. The
  arrival of an adapter's interface counts up `W32kDisplayArrivals`; only the
  arrival that finds none pending queues a scan, and the scan goes on until it
  has seen every arrival, so there is never more than one. The graphics kernel
  therefore registers the display devices of an adapter before it enables the
  interface. A device leaves the list when its removal is complete.
- Displays join and leave the desktop (`win32kbase/displayout.c`). A change
  first captures the whole layout, edits it and then applies it as one:
  `ChangeDisplaySettingsEx`, `SetDisplayConfig` and a monitor that was plugged
  or unplugged all end in `W32kApplyDisplayLayout`. The main display is the
  first of the layout and lies at the origin; the others are placed beside it
  without gaps or overlaps. Lock order: topology lock, user lock, mode-change
  lock, `Pdev->Lock`. The first display is only valid under the user lock or
  the mode-change lock; anything that keeps a display longer holds a reference.
- A display is turned by its mode (`dmDisplayOrientation`), and
  `sdk/include/libernt/displayrotate.h` has the arithmetic that everyone
  shares. The desktop, the monitor and the primary surface have the turned
  size. The source and target modes of the display configuration, the scanout
  and the outputs that the compositor registers have the unturned one. The
  compositor turns the picture, so a window never goes directly to a turned
  display, a new turn makes a registered output another output, and there the
  pointer is drawn and not a hardware one. A request for a size that names no
  orientation keeps the current one, or takes any in which the display has that
  size.
- A display DC takes the new primary surface at its next lock after a mode
  change (`W32kDcFollowMode`). Without a window it covers the new screen, larger
  or smaller. The region of a window's DC is only cut to the new screen there,
  and the window manager computes it again.
- The pointer that the engine draws is part of the primary surface. A drawing or
  a reader opens the surface (`W32kOpenScreenSurface`), which takes the pointer
  off the area it uses, and closes it again. While the surface is open the
  pointer only remembers its new place, and the last one to close it draws the
  pointer there. Each change of the pointer is sent to the display at once,
  since a device with its own copy of the screen shows nothing before that.
- A mode change reaches the desktops of every window station of the session, and
  only the input desktop tells its windows (`WM_DISPLAYCHANGE`) at once. Another
  desktop remembers the last change and tells them when it gets the input. A
  thread that is not on the input desktop cannot change the mode.
- The graphics kernel reports monitors with its own locks held, so the callout
  only sets signals and the raw input thread of the session does the work
  (`W32kProcessDisplayChanges`). A monitor's device appears only after the
  graphics kernel has rebuilt the displays for it, so a program that hears of a
  monitor finds its modes. An unplugged display waits a moment before it
  leaves, because a monitor that changes its size goes away and comes back.
  The desktop never loses its last display.
- The layout of a set of connected displays is remembered when a monitor of it
  is unplugged, and comes back when the same set is connected again. A choice
  a program or the user makes replaces what was remembered. A display that a
  request detached stays off, one that left with its monitor does not.
- Windows follow their displays (`win32kfull/departed.c`): a window moves by
  the distance its display moved. A window of an unplugged display goes to one
  that remains, by its own thread, and returns with the monitor.
  Gap: a new display does not extend the desktop by itself, and displays that
  show the same picture are not supported.
- The compositor tells a display of another adapter which area of a frame only
  moved (`base/system/dwm/gpumoves.h`). It is a hint: the frame's dirty
  rectangles cover that area as well, and no area is told unless the frame
  before was recorded, the canvas is the same and nothing covered either place.
- An input queue keeps its own key states. They follow the key and button
  messages its threads remove, also one that no window gets because a hook, a
  hit test or an activation took it. Each message carries what the keyboard
  held after its event (`W32K_KEY_CHANGE`), so `W32kSyncKeyState` copies only
  the changes that went to another queue, and a toggle the thread has read
  stays its own.
- A program that does not know about display scaling lives in logical pixels of
  96 DPI while the compositor runs (`win32kfull/dpivirt.c`). The window
  manager keeps every window, message and region in display pixels and converts
  at two borders: the services of the calling thread (`W32kCallerVirtualDpi`)
  and the messages and drawing of the window (`W32kWindowVirtualDpi`). Both
  return the system DPI, or 0 when nothing is converted. Edges on the screen
  are converted, sizes are the difference of two edges, so that neighbours
  still meet.
- The client area of such a top-level window, with all its children, is drawn
  at its logical size from the client origin of the picture, and
  `BaseClientWidth` and `BaseClientHeight` tell the compositor to stretch it.
  The frame of the top-level window is that of 96 DPI, scaled with the window,
  and it and the menus are drawn in display pixels. A
  DC the window manager opens for a frame therefore takes display pixels
  (`W32kGetDcEx`), and one a program opens takes logical pixels
  (`NtUserGetDCEx`); caret and scrolled areas are in the pixels of the window.
  Gaps: a frame that the graphics card rendered is not read back from a
  stretched window, the region of `WM_NCPAINT` is the whole frame, and each
  frame of a stretched swap chain counts as changed all over.
- `SystemParametersInfo` stores the sizes of window metrics in twips of the
  caller's DPI, so that programs of every awareness read back what one of them
  set. Fonts keep the height in pixels at the DPI they were set for.
- A frame of a flip swap chain follows the size of its window until the next
  one; every other frame keeps the size its window had when it was presented.
- The counters `gdi32` exports for display settings and for adapters are in the
  shared GDI section. The adapter counter also has a system address, because
  the notifications that raise it come outside of any session.
  A display scan or a request that leaves every display as it was does not count.
- Animations (`win32kfull/motion.c`): opening, minimizing, restoring and
  maximizing run in the kernel. The window has its new state at once and only
  the place and alpha in the frames move. The minimize target comes from the
  shell hook window, which gets `W32K_MOTION_SHELL_MS` to answer. A window
  without `SPI_GETANIMATION`, or with its transitions disabled, does not move.
  Gap: a minimizing window loses its blur, shape and child frames.
- A window the compositor frames is shown with its first drawing, or
  `W32K_FIRST_DRAW_MS` after it was shown when it draws nothing. Gap: its
  client area is then black, as is the area it grows by, where Windows shows
  white and the class background.
- A GDI read of the screen DC (`BitBlt`, `StretchBlt`, `MaskBlt`,
  `PlgBlt`, `TransparentBlt`, `AlphaBlend`, `GetPixel`) first sees what
  was drawn before it. When the display driver cannot read the composed
  desktop the compositor keeps a mirror of it: the read is queued, its
  serial named in the next frame (a held one included) and answered once
  the compositor reports that serial. A report counts once and only for a
  serial that was sent and is still open, and it makes the mirror current
  only when the compositor stored one for it. The read skips the wait while
  the mirror is current, that is until damage is pending, a changed frame is
  taken or the compositor takes DirectComposition content. A display change
  frees the mirror and gives the waiting reads new serials. A driver that
  reads the composed desktop itself waits for the present of the damage
  pending. The compositor's exit, or its report that it no longer
  mirrors, answers every waiting read.
- The compositor registers, per display, the window of the swap chain it
  flips to that display (`win32kfull/gpuout.c`). Registering looks up the
  display's VidPn source and claims it from dxgkrnl for the compositor and
  that window; unregistering, attaching again or detaching releases it.
  These calls reach dxgkrnl under the outputs' own lock, never under the
  user lock, and dxgkrnl drops the claims of a compositor that exits.
- A window that covers a monitor alone with the frames of a flip swap
  chain is shown without the compositor (`win32kfull/directflip.c`). The
  compositor nominates the window of the frame it took; the window manager
  grants it only while the snapshot that frame was built from still holds,
  and the next published frame then goes to the display by itself, its
  completion and ready events set as for a composed frame. Everything the
  display cannot show by itself takes the grant back: a shown window or a
  window's look above it, a move or resize, a composed pointer near the
  monitor, a reader of the screen, a display change, the compositor's
  exit. The window's last frame is then composed again. A window between
  two places of the Z-order counts for nothing, and a producer that stops
  after its grant falls back to the compositor after
  `W32K_FLIP_BEHIND_MS`. The state changes only under the exclusive user
  lock (`W32kFlipCheck` holds its invariants). The grant and its withdrawal
  are sent to dxgkrnl under that lock, a published frame is shown outside
  it and the state checked again afterwards. Not written yet: the direct display of a window on a
  monitor another display mirrors.
- `HWND_TOP`, a new window and a shown one go where `W32kTopPlace` in `window.c`
  says. It is the thread of the window that counts, not the caller: a window of
  the foreground queue goes above all that are not topmost, and so does one of a
  thread that may still take the foreground (`W32kHoldsForegroundRight`). That
  right ends with the activation it was for, or with the first visible window
  with `WS_EX_NOACTIVATE`. Any other goes above the highest visible window of its
  own thread that is not topmost, and stays if it is that one or above it; a
  thread without one has its window below the last visible window of the
  foreground queue. A program in the background so never covers the window in use.
- A thread that was given the foreground has it from then on, before it handles
  the activation and while its hooks and windows are told of it (`Activating`).
  A window that is active in its thread already gets `WM_NCACTIVATE` and goes to
  the top then, whichever thread brought it back. A window shown meanwhile takes
  the foreground only with the right of its thread.
- A move or show that activates a window of another input queue uses the rights
  of the caller: the window comes to the foreground if the caller may set it, and
  does not become active at all otherwise (`W32kActivateShownWindow`). Only a
  minimized window that another thread restores is then activated by its own
  thread (`W32kActivateRestoredWindow`).
- A `WS_EX_NOACTIVATE` window is activated like any other among the windows of
  its queue. It does not take the foreground from another queue, and its thread
  loses the right to.
- Restoring a window in the background does not take the foreground, unless it is
  the only window of its thread on the screen (`W32kMayReturnToForeground`).
- Minimizing a window that is not the active one activates the window that was
  active before the active one (`PreviousActive`), in the background too. Tool
  windows and windows that are hidden, minimized or disabled are not taken, and
  no other window takes their place.
- Right to take the foreground (`W32kMaySetForeground` in `focus.c`): the
  sender of the last keyboard or mouse input has it until anybody else sends
  input, and so has the process whose window got the last key. `SetCursorPos`
  is no input, and a sender that ended gives the right to nobody. Starting a
  child gives no right. Every process has it until the shown desktop gets
  input, and again when the last input went to another desktop. None of these
  gives the foreground to a window that is only shown.
- A program started by one that holds the foreground gets one activation in the
  foreground (`W32kGetLaunchGrant`), settled when its first thread appears. A key
  or mouse button for a window of another process takes it away; mouse moves and
  the wheel do not.
- The thread that switches to another desktop gets the thread's right described
  next, and input for other processes leaves that one alone.
- A thread whose foreground window is destroyed or hidden keeps a right for its
  next activation (`ForegroundRight`), unless another window of the thread takes
  the foreground over. `SetFocus` uses it up, while activating
  a window that is not visible keeps it. A hidden foreground window that is
  destroyed leaves no right.
- The foreground belongs to the desktop that is shown: a window of another
  desktop is refused, and a thread of another desktop sees no foreground window.
  After `SetForegroundWindow(GetDesktopWindow())` the desktop itself is in front
  (`DesktopInFront`) and is guarded like a window of another process.
- A console program has the right while its console is in front. The console host
  grants it when it reads `WM_SETFOCUS`; the kernel also remembers the host of
  each program, so that the right does not depend on when that happens.
- A queue that loses the foreground ends its capture first: the capture window
  gets `WM_CANCELMODE`, and only then the active window its `WM_NCACTIVATE` and
  `WM_ACTIVATE`. For the owner of an open menu, `WM_CANCELMODE` takes the whole
  menu away before it returns (`W32kEndMenuForWindow`), whatever callback the
  menu loop waits in; the loop then only leaves.
  Gap: before the first input of a session Windows keeps the foreground with a
  thread that has a menu open.
- A window that is hidden or minimized while its queue is in the background stays
  the active window, without the focus. In the foreground the activation passes
  on (`W32kActivateOtherWindow`).
- `EVENT_SYSTEM_FOREGROUND` goes out for every window that is activated, in the
  background as well.
- `SwitchToThisWindow` activates the window, minimized or not. As the task switcher
  (`TRUE`) it also posts `SC_RESTORE`; otherwise it sends the window that was in
  front to the bottom.
- WinEvents belong to the thread of their window, `EVENT_OBJECT_REORDER` to the
  thread that made the new order. Hooks are filtered by that thread and its
  process, not by the caller.
- Alt: releasing Alt is a plain `WM_KEYUP` once another key was a system key with
  it, until Alt is pressed without Ctrl again.
- Sent messages have no input source (`GetCurrentInputMessageSource`), also when
  they are sent while an input message is handled.
- Raw input for the background (`RIDEV_INPUTSINK`) reaches only windows on the
  desktop that receives input.
- An activation from another queue that is taken back before the thread read it
  still sends both `WM_ACTIVATEAPP` messages (`Activating` in the input queue).
- Focus: a queue whose focus was taken away with `SetFocus(NULL)` while a window
  was active gives its next activated window no default focus
  (`FocusEmptied`). The hook hears of a `SetFocus` for a child of the desktop
  before the call fails.
- Owners: each window lists the windows it owns, so that a window whose owner is
  destroyed goes with it wherever its parent is. A window whose owner died
  while it had another parent goes on naming the dead owner (`GoneOwner`).
- Threads that end: the children that other threads made in its windows stay
  alive, hidden and without a parent (`GoneParent`), until their own thread
  reads messages. If those threads shared the input queue, the first of their
  windows that can be active becomes active and gets the focus without a message.
- A destroyed menu goes on working in the item or window that uses it
  (`Uses`, `W32kUsedMenu`), but no service finds it any more. Every check in the
  menu loop therefore asks `W32kMenuGone`, not whether the handle was closed.
- `WM_INITMENU` may rebuild the menu bar: a click measures the bar again before
  it looks for the item under the pointer. While a pop-up menu closes,
  `GetMenuBarInfo` still gives its handle during `WM_UNINITMENUPOPUP`
  (`ClosedWindow`), though its window is already gone.
- Queue status: a wait never clears the changed bits, a look at the queue
  clears the bits of what it looked for (`W32kPeekedBits`), and only one that
  asks for sent and posted messages clears `QS_ALLPOSTMESSAGE`. A peek that
  leaves out sent messages delivers them only when what it asks for waits as
  well, and then returns nothing. A `WM_QUIT` that was taken stays in the status
  until the next look at posted messages.
- A frame that waits to be painted (`W32K_PAINT_NONCLIENT`) outlives the update
  region: it is painted with the next invalid part, unless `RDW_NOFRAME` or a
  paint clears it. A new window style alone does not make the frame dirty.
  `WM_NCPAINT` has 1 instead of a region when the region covers all that the
  parents show of the window. A window that ignored its `WM_PAINT` gets its frame
  and erase at once, also while its parent still waits for its own paint. A
  window that validated itself in `WM_PAINT` is asked no more for its frame.
- The border part of an invalid region counts for a top-level window, and for a
  child window only with `RDW_FRAME`. What lies outside the client area goes when
  the frame is painted or the window erased, and otherwise stays until a paint.
- A top-level window without a client area is invalid as a whole instead. It is
  asked to paint until `ValidateRect`, which leaves only a frame that is due.
- `NtUserSetWindowState` and `NtUserClearWindowState` change style bits without a
  message. The controls use them for `WS_TABSTOP`, which `NtUserAlterWindowStyle`
  leaves alone.
- `SendMessage` to a window of the calling thread hands over the pointer as it is
  while nothing hooks the call. `NtUserMessageCall`, and every send once a window
  procedure hook is set, give the window procedure and each hook a copy of their
  own (`W32kIsCopiedForOwnWindow`), and only what the message returns goes back.
  Plain strings are not copied.
- The length of the data is taken before the window procedure runs, because it can
  write over the value that tells it. The client gets no kernel address.
- An exception in a timer procedure ends that procedure only, unless
  `UOI_TIMERPROC_EXCEPTION_SUPPRESSION` is off.
- Update regions are cropped to the parents of a window. A window that is
  moved keeps its unpainted area, and a parent that clips its children gets the
  same area. What still waits to be painted is not copied with the window.
  `CS_PARENTDC` children pass their updates to the parent (`ParentUpdate`).
- `PrintWindow` lets a hidden window paint (`W32kPaintHiddenWindow`): it gets
  `WM_PAINT` and `WM_NCPAINT` but no `WM_ERASEBKGND`.
- A minimized window that the compositor shows is not painted; it paints when it
  is restored.
- Controls draw at the DPI of their window. A list box shares the DC of its parent
  (`CS_PARENTDC`) and clips to its own client area.
- The first window of a process loads the visual styles, before its class is looked
  up (`W32kPrepareFirstWindow`).
- The creation hook sees the styles as the program asked for them, but not
  `WS_EX_LAYERED`, which the window gets after the hook.
- Programs know the first atoms of the global and the user atom table by their
  numbers. `W32kAddFixedAtoms` adds and pins them, in order, in a new table.
- All window stations of a session share one global atom table. Windows keeps
  an atom when a process changes its window station. A desktop carries its name
  as an object, one level below the root, and is found through its window station.
- Limits of Windows 11: a window tree is 50 levels deep (`W32K_MAX_WINDOW_LEVELS`,
  counted when a window is created and when its parent changes), and a queue holds
  10000 posted messages (`W32K_MAX_POSTED_MESSAGES`). Only `W32kLinkPosted` and
  `W32kUnlinkPosted` change the list of posted messages, so its count stays right.
- A walk through menus marks the menus it has seen (`W32kVisitMenu`), so menus that
  hold each other in many ways are each looked at once.
- After a call into a program, a window that was locked for it may be gone: code
  reads `W32kWindowAlive` before it unlocks the window, never after. A parent, an
  owner or an insert-after window that went away during the call fails the service.
- An input queue may go with its last thread during a call into a program. Code that
  uses it afterwards pins it with `W32kLockInputQueue`, before it locks any window.
- A class lives as long as its windows: one whose process ends while another thread
  is still in a call with a window leaves the list of classes
  (`W32K_CLASS_ORPHANED`) and is freed with that window (`W32kReleaseWindowClass`).
- A wait for messages ends for a timer only when the filter of the wait takes its
  message, and only once for a timer that the queue status already reports.

### Fonts

The split is the Windows 11 one:

- The engine is in `win32kfull`: the tables of font files and faces, the
  family, substitute and link maps, `LOGFONT` mapping, the cache of realized
  fonts with their glyph metrics, and the font and text services. It is a port
  of Wine 11's `win32u/font.c`.
- Font files are parsed and glyphs rasterized in user mode, by the font driver
  host `fontdrvhost.exe`, one per session, built on FreeType. It is a port of
  Wine 11's `win32u/freetype.c` and `opentype.c`.
- The engine reaches the host with the calls of Wine's font backend (load a
  file, realize a font, glyph indices and outlines, metrics, font data,
  kerning). The host runs a loop of `NtGdiExtEscape` calls with a private
  escape: each call returns the answer to one request and blocks until the
  next. The requests and the escape are private to LiberNT, as the `Umfd*`
  protocol is on Windows 11.
- A realized font keeps the glyph indices and pictures the host answered
  (`win32kfull/font/glyphcache.c`), and the smoothing it gave for a request, so
  that each is asked for once. A cache that reaches its limit is emptied, and it
  goes with the font.
- A request costs two thread switches. Widths and extents therefore ask for the
  characters they lack together, up to `W32K_UMFD_MAX_CHARS` in one request, and
  glyph indices up to `W32K_UMFD_MAX_INDICES`.
- `AddFontMemResourceEx` copies the font bytes to the host in the request
  that adds them; the host keeps them under a memory font id until
  `RemoveFontMemResourceEx` and the last realized font of them are gone, and
  the engine's faces carry that id in place of a file. The handle is the id.
  As `AddFontMemResourceEx` documents, a memory font is private to the
  process that added it and is not enumerable: the engine records the
  process of each memory font id, font matching skips the memory faces of
  other processes, enumeration skips every memory face, only the owner can
  remove it, and the process's memory fonts are removed when it exits.
- Fonts are loaded at logon: `user32!LoadLocalFonts` calls
  `NtUserLW_LoadFonts`, which reads `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts`
  and adds each file through the `__ClientAddFontResourceW` callback, that is
  `GdiAddFontResourceW` and `NtGdiAddFontResourceW`. Until that is written the
  engine loads the fonts directory and the registry list itself, once, on the
  first DC call after the host has registered (Wine's `font_init`).
- `winlogon` starts the host after it creates `WinSta0`; the host registers
  with the first escape, which only a caller holding `SeTcbPrivilege` may send
  and only while no host is registered. When the host exits, every pending
  request fails.
- A DC's font is realized lazily: the engine's DC entry (`get_dc_ptr`) locks
  the DC and realizes the selected font again when the font or the
  world-to-device transform changed since the last realization. Code that runs
  with the DC locked reads its device caps through `W32kDcGetDeviceCaps`, never
  through a service that locks the DC again.
- The font host trusts no offset, length or count of a font file: every table, name
  record and kerning pair is checked against the bytes of the file.
- `SetTextJustification` keeps the extra width of one break in sixteenths of a pixel.
  It is summed over the breaks and the sum is rounded, and a break never gets
  narrower than nothing.

## Evidence

| Fact | Source |
|---|---|
| The service names (1482) | `__win32kstub_*` symbols of the WDK `km/x64/win32k.lib` 10.0.26100, read with `llvm-nm`. |
| No `NtUserCall*Param`/`NtUserCallHwnd*` multiplexers | Same list: only `NtUserCallMsgFilter` and `NtUserCallNextHookEx` exist. |
| The GDI driver interface exported by `win32k.sys` | `Eng*`, `*OBJ_*`, `HT_*`, `CddEng*`, `Dx*` symbols of the same library. |
| `user32`, `gdi32`, `imm32` export names | SDK 10.0.26100 x64 import libraries, `llvm-nm`. |
| x86 argument bytes of those exports | SDK 10.0.26100 x86 import libraries, `llvm-nm` (stdcall decoration). |
| Service argument counts | Wine `dlls/win32u/win32u.spec` (user-mode shapes), `dxgkrnl.spec` for the `DXG` ones, and the prototypes of the LiberNT callers for the rest. `win32u.spec` is generated from `w32ksvc.h`. |
| One `win32k`, `win32kbase`, `win32kfull` and `cdd` image for every session; each session's state found from its session id | Windows 11 runs: the second session's load of `win32k.sys` returns `STATUS_IMAGE_ALREADY_LOADED` and the kernel enters the same entry point again; the images are readable from the System process; `win32k.sys` exports `W32GetSessionState` and the per-part `W32Get*SessionState` routines, which `win32kbase`, `win32kfull` and `cdd` import (`ex.extend_service_table` host test). |
| `cdd` started by its service, `IOCTL_GDI_DISPLAY_DRIVER_ENTRY` (0x232007) answering `DrvEnableDriver`, `\Device\Cdd` of type `FILE_DEVICE_UNKNOWN`, `FILE_DEVICE_SECURE_OPEN`, `SDDL_DEVOBJ_KERNEL_ONLY`, class `{a57f9624-6c8d-4d54-9a7e-4254cce942ec}` | Windows 11 runs, and the public symbols and strings of its `cdd.dll` and `win32kbase.sys`. |
| Window station and desktop generic mappings | Microsoft documentation, "Window Station Security and Access Rights" and "Desktop Security and Access Rights". |
| Conversion failure values | LiberNT's own Windows 11 runs (the `umkm` GuiServiceFailure apitest). |
| csrss server DLL entry | `ServerDll=winsrv:UserServerDllInitialization,3`, already in `hivesys.inf`. |
| Handle bit layout | Wine `include/ntgdi.h` (GDI object type bits). |
| Engine and driver loader placement (`win32kbase`: loader, PDEV, surfaces, palettes, clipping, `EngBitBlt`; `win32kfull`: text, paths, stretch, alpha, pointer) | Windows 11 `win32kbase.sys` and `win32kfull.sys` public symbols. |
| `NtUserRegisterServicesProcess` in `win32kfull` | Windows 11 `win32kfull.sys` public symbols; `user32.dll` imports it and `NtUserRegisterLogonProcess`. |
| Painting in `win32kfull` (`xxxBeginPaint`, `xxxDoPaint`, `xxxRedrawWindow`) | Windows 11 `win32kfull.sys` public symbols. |
| Thread lock chain in `win32kbase` | `win32kfull.sys` public symbols import `ThreadLock`, `ThreadLockAlways`, `ThreadUnlock1` and `ThreadUnlockWorker1` from it. |
| Exceptions leaving a callback | LiberNT's own Windows 11 runs (the `user32` CallbackException apitest); `KiUserCallbackDispatcherHandler` and `KiUserCallbackDispatcherContinue` in the Windows 11 `ntdll.dll` public symbols. |
| Font driver in a user-mode host | The `Umfd*` driver proxies (`UmfdLoadFontFile`, `UmfdQueryFont`, `UmfdQueryFontData`, `EnsureUmfdHost`, `UmfdDispatchEscape`) in the Windows 11 `win32kfull.sys` public symbols; no UMFD system service exists, only `NtGdiExtEscape`. |
| Font engine in `win32kfull` | 203 `PFTOBJ`, `PFFOBJ`, `PFEOBJ`, `RFONTOBJ`, `MAPPER` and `ESTROBJ` methods in the Windows 11 `win32kfull.sys` public symbols, one in `win32kbase.sys`. |
| Fonts loaded at logon through a callback | Windows 11 `user32.dll` public symbols: it imports `NtUserLW_LoadFonts` and `GdiAddFontResourceW`, implements `__ClientAddFontResourceW` and exports `LoadLocalFonts`; `win32kfull.sys` has `xxxLW_LoadFonts` and `xxxClientAddFontResourceW`. |

## Status

| Area | State |
|---|---|
| Service list, table, win32u stubs | Generated for all 1482 services. |
| `D3DKMT*` / `NtGdiDdDDI*` | All 204 bound to `dxgkrnl.sys`; the calls it does not write yet fail with `STATUS_NOT_SUPPORTED`. |
| Session, process and thread callouts | Written. |
| USER and GDI handle managers | Written. The GDI table (`win32k.gdi_handle` host test) hands a handle only to the process that owns it, unless the object is public, counts an object for its owner until it is deleted, and publishes a reused entry for its new object alone: the old handle no longer reaches it and the new object starts without the old one's user-mode attributes. The USER table has no host test yet. |
| Window stations, desktops | Written; both sessions boot to `WinSta0` and its desktops (phase 1). Only the input desktop is shown: the windows of the other desktops have empty visible regions, and `SwitchDesktop` repaints the desktop it switches to. `BuildNameList` lists the window stations of the session directory and the desktops of a window station the caller may enumerate (`WINSTA_ENUMERATE`, `DESKTOP_ENUMERATE`), as Wine's name list; `GetUserObjectInformation` answers `UOI_FLAGS` (handle inheritance, `WSF_VISIBLE` for the interactive window station, `DF_ALLOWOTHERACCOUNTHOOK`), `UOI_NAME`, `UOI_TYPE`, `UOI_HEAPSIZE` and `UOI_IO`, and `SetUserObjectInformation` sets the inheritance and desktop flags. `SetThreadDesktop` fails with `ERROR_BUSY` while the thread owns windows or hooks, unless the desktop is its current one. `SetUserObjectInformation` with `UOI_TIMERPROC_EXCEPTION_SUPPRESSION` on the current process pseudo handle records whether the process's TimerProc calls keep the exception handler that discards their exceptions; user32 keeps the setting it passed and calls a TimerProc without the handler once it is off. Before calling the TimerProc of a `WM_TIMER` or `WM_SYSTIMER` message, user32 asks `ValidateTimerCallback`, which accepts only a callback that a timer of the calling thread holds, so a posted message cannot name an arbitrary function. Not written yet: setting `WSF_VISIBLE`, the timers of the caller's other threads in the check, and the last errors of refused calls, which stand in until measured. |
| GDI handle table in user mode | Mapped read-only into every GUI process as `PEB.GdiSharedHandleTable`. |
| Display | `cdd.dll` enabled on the BasicDisplay adapter at boot; drawing reaches the screen (phase 2). |
| GDI engine | Engine core in `win32kbase`, drawing calls in `win32kfull`. `win32kbase/eng/engsys.c` holds the driver services over the kernel: events (`EngCreateEvent` makes a synchronization event; a mapped user event is only signalled, never waited on), fast mutexes, the safe semaphores (created by the first initialization and destroyed by the last deletion, under one engine lock), `EngMulDiv` (rounding half away from zero, -1 for a zero divisor or an overflow), `EngSort`, the debug and bug check calls, the local time, the code pages and conversions (the system ANSI and OEM code pages only), the probes, `EngSecureMem`, the floating point state and `EngQuerySystemAttribute` (processor features and count). `EngCreateBitmap` with `BMF_USERMEM` allocates the bits in the calling process, freed in it when the surface goes. `EngCreatePath` and the `PATHOBJ_bMoveTo`, `PATHOBJ_bPolyLineTo`, `PATHOBJ_bPolyBezierTo` and `PATHOBJ_bCloseFigure` builders keep one record per run of lines or Béziers of a figure, and `CLIPOBJ_ppoGetPath` outlines each rectangle of a clip region as a closed figure. `PATHOBJ_bEnumClipLines` returns each line segment of a path (the closing line of a closed figure included) with its style state at its first pixel and the runs of its pixels the clip region keeps, the pixels stepped as the engine's own lines are; a segment whose runs do not fit comes back with the next ones. The line style setup is shared with `win32kfull`'s strokes (`W32kEngInitLineStyle`). Not written yet: cosmetic wide lines in the clip line enumeration, the `FONTOBJ_*`, `XFORMOBJ_*` and remaining `STROBJ_*` queries (no realized font or transform object stands behind them), the region services `cdd.dll` imports (`EngCreateRectRgn` and the others, whose shapes no header gives), and the image, module, file, font file, printer, sprite, `WNDOBJ` and halftone services of display, font and printer drivers. |
| Logon and services process registration | Written. |
| Window manager | Classes, windows, positions, queues and messages, painting and the DC cache written (phase 3). `NtUserBuildHwndList` gives the window lists of `EnumWindows`, `EnumThreadWindows`, `EnumDesktopWindows`, `EnumChildWindows` (z-order preorder) and `GetDlgItem`; `EnableWindow` sends `WM_CANCELMODE`, takes the focus from the window it disables and sends `WM_ENABLE`. The builtin classes have the extra bytes programs count on (8 for a simple control, 16 for `MDIClient`, 24 for a menu, 80 for a scroll bar), and once the procedure of the control has run (`Fnid`) `Get/SetWindowLong` refuse them with `ERROR_INVALID_INDEX`, except the state word of a button, the state pointer of an edit control and the first bytes of an MDI client; a class made from a control uses the bytes after them (`W32kControlExtraBytes`). user32 keeps the state of its controls beside them, in `ControlData` of the window view. A window property named by a string takes the global atom of that string, from the table `GlobalAddAtom` uses, so `SetProp` with an atom, `GetProp` with its string and the names `EnumPropsEx` reads with `GlobalGetAtomName` agree. `WindowFromPoint` lists the windows under the point the deepest child first and skips the ones answering `HTTRANSPARENT` (only windows of the calling thread are asked); `ChildWindowFromPointEx` and `RealChildWindowFromPoint` (which looks behind a group box) are written. `SetWindowRgn` keeps the region in left-to-right window coordinates, clips the window's DCs and its hit test with it, and `GetWindowRgnEx` returns it; `SetParent` hides the window, relinks it on top of its new parent at the same client position and shows it again; `GWLP_HWNDPARENT` does the same for a window whose parent is not the desktop and returns the old parent, and otherwise changes the owner, refusing an owner chain that leads back to the window. The desktop window erases its background with the background colour and the wallpaper. The siblings keep the topmost windows first: `HWND_TOP` places a window at the top of its band, `HWND_TOPMOST` makes it topmost, `HWND_NOTOPMOST` moves a topmost window to the top of the others and leaves any other window alone, `HWND_BOTTOM` ends its topmost state, and a window placed among topmost windows becomes topmost. An owned window stays above its owner: a window moves no lower than just above its owner, the owned windows between its new and its old place move above it first, a window owned by a topmost window is topmost, and the topmost state a window gains passes to its owned windows, the one it loses to its owners and owned windows too. Activation raises the window to the top of the Z order before `WM_ACTIVATEAPP`, as Windows orders the messages. `SetLayeredWindowAttributes` and `GetLayeredWindowAttributes` (cleared with `WS_EX_LAYERED`), the help context ids, `SetWindowDisplayAffinity` with the checks Windows makes, `FlashWindowEx` (the caption through a `WM_NCACTIVATE` that never waits on another thread, the taskbar button through `HSHELL_FLASH`, then `uCount` flashes or `FLASHW_TIMER` until `FLASHW_STOP` and `FLASHW_TIMERNOFG` until the window takes the foreground, on a kernel system timer at `dwTimeout` or the caret blink time), `LockWindowUpdate`, `DragDetect`, `TrackMouseEvent` (hover and leave through the `0xFFFA` system timer), `AlterWindowStyle`, `BuildPropList`, `SetWindowFNID`, `QueryWindow`, `SetClassWord` and the process default layout are written. The default `WM_PAINT` of a minimized window draws its class icon centred in its client area. From the window views, `GetWindow(GW_ENABLEDPOPUP)` gives the first visible, enabled popup the window owns in z-order (a window with both `WS_POPUP` and `WS_CHILD` is a popup), else none, `GetWindowInfo` reports `WS_ACTIVECAPTION` while the caption is drawn active, and `MonitorFromWindow` places a minimized window by its restored rectangle. A `WS_EX_LAYOUTRTL` window is mirrored as Wine models it: its client coordinates run leftwards from the right edge of its client area, so its children are placed from that edge, its mouse messages, `ClientToScreen`, `ScreenToClient` and `MapWindowPoints` (which swaps the sides of a two-point rectangle between a mirrored and an unmirrored window) map through that edge, its update regions and `GetUpdateRect` are given in those coordinates, and `GetDC` returns a `LAYOUT_RTL` DC whose mirror axis is the width of the window or client area; inside, update regions keep unmirrored offsets from the client origin. A child window created or reparented under a window of another thread joins the input of its thread with that thread's, as `AttachThreadInput` does. Not written yet: the DPI mapping of `WindowFromPhysicalPoint`, layered blending, the display affinity in the compositor and the accumulated update region of `LockWindowUpdate`. |
| Controls | The Wine dialog manager runs on `NtUserSetDialogPointer`, which keeps each dialog's state pointer on its window; `MessageBox` shows its dialog from the modal loop once the queue is empty, as on Windows 11. Dialog procedures are called as they were set, without the thunks for the other character set. |
| Fonts | Engine, host, the font services and text output written; memory fonts and the logon load are not. |
| Drawing and bitmaps | `PatBlt`, `BitBlt`, `StretchBlt`, `StretchDIBits`, `AlphaBlend`, DIB sections, compatible bitmaps, `CreateBitmap`, `Get`/`SetBitmapBits`, the DIB transfers (`GetDIBits`, `SetDIBits`, `SetDIBitsToDevice`, `CreateDIBitmap` with `CBM_CREATDIB`), RLE4/RLE8 sources for bitmaps, `GetPixel`, `SetPixel`, `SetDIBitsToDevice` from RLE sources, `MaskBlt`, `TransparentBlt`, `GradientFill`, `PlgBlt` and the bitmap dimension written; the default bitmap is stock object 21 as on Windows 11. Dithered gradients at 16 and 8 bpp and the RLE runs of `StretchDIBits` are not. |
| Window queries and behaviour switches | Written as first drafts (`win32kfull/wndquery.c`, `win32kfull/focus.c`), their shapes and results to be measured: `IsTopLevelWindow`, `GetTopLevelWindow`, `GetWindowProcessHandle` (opened with the caller's access check), `CheckWindowThreadDesktop`, `CanCurrentThreadChangeForeground` (the foreground rules without using up a launch grant), the window band, the client state bits and the minimize rectangle, and the per-window switches (no-activate children, GDI-scaled DPI messages, suppressed display changes, resize optimization and layout synchronization, mouse in pointer, shell window management, raw mouse, deferred DPI changes, the modern keyboard intercept), which the window keeps. Not written yet: the behaviour each switch selects, band ordering, and the shell's minimize rectangle. |
| Thread, queue and window station queries | Written as first drafts, their shapes and results to be measured: `GetQueueStatusReadonly` (the queue status without clearing the changed bits), `QuerySendMessage` (the message the thread is receiving), `OpenThreadDesktop`, `ThreadMessageQueueAttached`, `CheckProcessSession`, `LockWindowStation` and `UnlockWindowStation` (a locked window station refuses desktop switches from other processes) and `TestForInteractiveUser` (the logon session of the input desktop's window station). |
| Menu bar, frame and control colour services | Written as first drafts, their shapes and results to be measured: `CalcMenuBar` (also behind user32's `CalcMenuBar`), `PaintMenuBar`, `GetMenuIndex`, `SetMenuFlagRtoL`, `SetSysMenu` (the system menu items enabled for the window's state), `SetDialogSystemMenu` (Move and Close kept), `GetControlColor` and `GetControlBrush` (the `WM_CTLCOLOR*` answer of the parent or owner, else the default colours), `FillWindow`, `RedrawFrame`, `RedrawFrameAndHook`, `RedrawTitle`, `UpdateClientRect`, `SetWindowRgnEx`, `GetClassIcoCur`, `MinMaximize`, `SetMsgBox`, `ZapActiveAndFocus` (active and focus cleared without messages) and `ClearForeground`. The default scroll bar colour is the 0x55AA brush of the session when the 3D highlight colour equals the window colour. Not written yet: the inactive menu bar colours and the caption parts of `RedrawTitle`. |
| Message wait, thread state and desktop queries | Written as first drafts, their shapes and results to be measured: `ClearWakeMask`, `GetSendMessageReceiver` (the window a thread's unanswered send waits on), `SetThreadState` (state bits kept on the queue), `RealWaitMessageEx`, `WaitAvailableMessageEx` (also behind user32's ordinal 2530), `RealInternalGetMessage`, `GetDpiForCurrentProcess`, `SetVisible` (the visible bit without messages), `ValidateHandleSecure` (any user object the caller may use), `GetDesktopID` and `GetInputDesktop`. Not written yet: the meaning Windows gives each thread state bit. |
| Process and thread settings | Written as first drafts (`win32kfull/procset.c` and others), their shapes and results to be measured: `SetProcessMousewheelRoutingMode`, `SetProcessInteractionFlags`, `InheritWindowMonitor`, `RegisterSystemThread` and `RegisterTasklist` (also behind user32's exports of the same names), `SetProcessLaunchForegroundPolicy` (a nonzero policy grants the process the foreground) and `EnableShellWindowManagementBehavior`; each keeps its setting. Not written yet: the behaviour each setting selects. |
| Older core messaging entry points | Written as first drafts over the completion port of the queue: `GetQueueIocp` (the port, created on first use), `InitThreadCoreMessagingIocp` and `DrainThreadCoreMessagingCompletions` (the forms without the 2 suffix) and `RemoveQueueCompletion` (a window's registration dropped). Their shapes are to be measured. |
| GDI object attributes, transfer and DC scaling | Written as first drafts, their shapes from `ntgdi.h` and their behaviour to be measured: `SetBitmapAttributes`, `ClearBitmapAttributes`, `SetBrushAttributes` and `ClearBrushAttributes` (bit 0 makes the object a stock object, and back), `MakeObjectXferable` and `MakeObjectUnXferable` (the object becomes public, and back), `SetSizeDevice`, `MirrorWindowOrg`, `ConvertMetafileRect` (logical units to 0.01 mm) and `ScaleValues`. Not written yet: handing a transferred object to the one process named. |
| Physical monitors, DDC/CI and OPM | Written in `win32kbase/monitor.c`, the shapes from the dxva2 contract and the method shapes of the Windows 11 symbols, to be measured: `GetNumberOfPhysicalMonitors`, `GetPhysicalMonitors` (one physical monitor per display, its handle kept per process and released when the process exits), `GetPhysicalMonitorDescription` and `DestroyPhysicalMonitor`. The six `DDCCI*` services validate the handle and fail with `STATUS_GRAPHICS_I2C_ERROR_TRANSMITTING_DATA`, as on a monitor that does not answer, and the thirteen OPM and certificate services fail with `STATUS_GRAPHICS_OPM_NOT_SUPPORTED`, as with a driver without OPM. Not written yet: DDC/CI through the miniport's I2C callbacks, the EDID name, and OPM. |
| Font, EUDC, sandbox and printer-side GDI services | Written as first drafts, shapes from `ntgdi.h`: `GetGlyphIndicesWInternal`, `SetFontEnumeration`, `QueryFontAssocInfo`, `EnableEudc`, `GetEudcTimeStampEx`, `AddRemoteFontToDC` (the font added to the process), `AddInitialFonts`, `Init2`, `DisableUMPDSandboxing` and `SetUMPDSandboxState` do what LiberNT can; `EudcLoadUnloadLink`, the embedded and ghost font services, `UnmapMemFont`, `RemoveMergeFont`, `AddRemoteMMInstanceToDC`, `GetProcessSessionFonts`, `DrawStream`, `GetStats`, `DoBanding`, `GetPerBandInfo`, `SetPUMPDOBJ` and `UMPDEngFreeUserMem` fail because the feature behind them (EUDC links, spool font embedding, multiple master fonts, theme draw streams, GDI statistics, printer drivers) does not exist yet; `UnloadPrinterDriver` succeeds with nothing loaded. |
| Engine callbacks of user-mode printer drivers | Written in `win32kfull/eng/umpdsvc.c` with the `ntgdi.h` shapes: the 63 `BRUSHOBJ_*`, `CLIPOBJ_*`, `Eng*`, `FONTOBJ_*`, `HT_*`, `PATHOBJ_*`, `STROBJ_*`, `XFORMOBJ_*` and `XLATEOBJ_*` services a user-mode printer driver calls on the objects the kernel lends it. LiberNT lends none yet (`SetPUMPDOBJ` fails), so each call fails. Not written yet: the user-mode printer driver host, the lent objects and the halftone palettes. |
| Server metafiles, colour transforms, DPI scale, DirectX surfaces and font ids | First drafts with the `ntgdi.h` shapes. `CreateServerMetaFile` and `GetServerMetaFileBits` keep the metafile bits in a GDI object for the clipboard; `CreateSessionMappedDIBSection` makes a DIB section; `GetDCDpiScaleValue` and `GetBitmapDpiScaleValue` report no scaling; `SetFontXform`, `ScaleRgn` and `EnsureDpiDepDefaultGuiFontForPlateau` validate and succeed. The colour transform, DirectX surface bitmap, GDI rendering, logical surface, full-screen sprite, universal font id, width table, extended text metric, string bitmap, monitor id and `DEVCAPS` services fail, each with the missing feature named; `GetCurrentDpiInfo`, `FullscreenControl` and `GetPhysicalMonitorFromTarget` wait for their shapes to be measured. The WoW64 thunks written twice were merged, and `GetStringBitmapW` takes its arguments in the `ntgdi.h` order. |
| Magnifier, interactive controls and visual identifiers | First drafts: lens context blobs kept per window and class (`win32kfull/magnify.c`), mirror rendering kept as a window flag, the compositor's magnifier offsets kept per session; the eight interactive control services refuse with `ERROR_DEVICE_NOT_CONNECTED`, no device ever attaching (`win32kfull/interactive.c`); visual identifiers name windows by LUID and points move between their client areas (`win32kfull/visualid.c`); `CompositionInputSinkLuidFromPoint` hit-tests the composition input regions of win32kbase. |
| Shell, core window and delegated input services | First drafts that keep what they are given and check the windows: core window roles and partners, bridge children, edge listeners, the fallback foreground, shell `SetWindowPos` and hotkeys (`win32kfull/shellwin.c`, `win32kfull/focus.c`), overlay and custom dock flags, delegated and handwriting input targets (`win32kfull/delegate.c`), palm rejection zones (`win32kfull/palmzone.c`), per-window DPI overrides and the owner-transformed monitor rectangle (`win32kfull/wndquery.c`). Base windows, focus navigation, window migration, inertia, gestures and the ink processor refuse with a `TODO`. |
| Composition window, input service and system services | First drafts: DirectComposition targets per window and layer, layout updates and resize confirmations, the compositor-only validation and thumbnail calls (`win32kfull/compwnd.c`); touchpad, input service state and the manipulation thread kept per session, digitizer calls refused with no digitizer attached (`win32kfull/inputsvc.c`); content rectangles, the clipboard access check and process boosts (`win32kfull/privsvc.c`); activation objects as kernel `ActivationObject` objects with their window, configuration and foreground redirection (`win32kbase/activation.c`). |
| Older user components | `win32kfull/legacy.c`: `InitAnsiOem` builds the two 256-byte tables from the system code pages; kernel DDE instances, 16-bit classes and desktops, CSRSS hard error and thread information, Terminal Server display controls, OEM system bitmaps and desktop heap menu offsets refuse with a `TODO`. |
| Composition, flip object, input thread and display core services | `win32kfull/absentcore.c` gives the 131 services of components not written yet an explicit `STATUS_NOT_SUPPORTED` that names the component: DirectComposition and composition surfaces, composition input sinks and input spaces, flip objects, the composition token manager, the modern input thread, Moderncore window targets, dxgkrnl tracked workloads, display mux switching, VAIL, the display manager and the remaining dxgkrnl services. Their shapes are measured before each is written. |
| Remaining D3DKMT services | In `win32kbase/dxgk/ntgdi_services.c`. `SharedPrimaryLockNotification` (the `d3dkmthk.h` shape) captures its request and acknowledges it, as no shared primary exists; `SetStereoEnabled` accepts the setting without driving stereo; `GetPresentQueueEvent` fails, the legacy present queue being absent. `ShareObjects` captures the handles, the object name and the security descriptor and has dxgkrnl insert the shared NT handle into the caller's table; `OpenResourceFromNtHandle` and `QueryResourceInfoFromNtHandle` have dxgkrnl resolve the NT handle to its share inside the kernel, then open or query it as a shared resource, with the keyed mutex and synchronization object shared beside it. `QueryVidPnExclusiveOwnership` references the caller's process, takes the monitor under the centre of the window, opens its adapter from the GDI display name for the LUID and source, and asks dxgkrnl for that process's exclusive owner there; a handle that names no window succeeds and leaves the outputs. `CheckExclusiveOwnership` asks dxgkrnl whether any source has an exclusive owner. The multiplane overlay checks and caps (`win32kbase/dxgk/mpo.c`) capture every plane and ask dxgkrnl, which asks the miniport; the overlay presents and `OutputDuplPresent` wait for the compositor to register its output. The 21 services the public headers do not declare (hybrid query cache, DDisplay, display manager, memory budget, scheduling priority band, yield percentage, flip manager, swap chain addresses, Miracast, bundle objects, device removal support) fail with `STATUS_NOT_SUPPORTED` until their shape is measured. |
| Character placement | Written (`win32kfull/font/fontsvc.c`, from the `GetCharacterPlacement` contract): `GetCharacterPlacementW` takes the partial extents of the string from the font layer and fills, for up to `nGlyphs` characters, the output string, the order, the advance widths, the caret positions and the glyph indices, adding the font's kerning pairs with `GCP_USEKERNING` and counting `nMaxFit` with `GCP_MAXEXTENT`; it returns the width and height of the string. Not written yet: reordering, ligatures, shaping, diacritics, kashida, justification and classes, which the language pack does in user mode for complex scripts, and the extent of only the fitting characters under `GCP_MAXEXTENT`. |
| Object queries | `NtGdiMonoBitmap`, `NtGdiGetDCforBitmap` (the memory DC holding the bitmap), `NtGdiGetDeviceWidth`, `NtGdiGetObjectBitmapHandle` (pattern brushes), `NtGdiEnumObjects` behind `EnumObjects`, `NtGdiDrawEscape` behind `DrawEscape` (no escape implemented), `NtGdiGetTextExtent` and `NtGdiGetCharSet` written. The enumerated pens and brushes and the charset packing are not measured. |
| Colour spaces | `CreateColorSpace`, `DeleteColorSpace`, `SetColorSpace`, `GetColorSpace` (from the DC attributes), `GetLogColorSpace` (through `NtGdiExtGetObjectW`) and `GetObjectType` written. A new DC holds no colour space, bitmaps carry none and the handle type value is not measured. `SetIcmMode` with `ICM_SET_MODE` keeps the DC's ICM mode (`ICM_OFF` by default, `ICM_ON` or `ICM_DONE_OUTSIDEDC`) in the DC attributes, where `SetICMMode` with `ICM_QUERY` reads it. |
| GDI state counters | `NtGdiDdQueryVisRgnUniqueness` (bumped by every visible region a DC receives), `NtGdiGetPublicFontTableChangeCookie` (bumped by every public font added or removed), `NtGdiAnyLinkedFonts`, `NtGdiWaitForTextReady`, `NtGdiUpdateTransform` and `NtGdiGetEntry` (a copy of the shared handle table entry) written; `NtGdiGetDhpdev` gives no display PDEV's driver pointer. |
| Lines, shapes and paths | Written (`win32kfull/gdi/path.c`, from Wine's `win32u` paths, and `win32kfull/gdi/shapes.c`): a DC keeps one path in device coordinates, saved and restored with the DC. `BeginPath`, `EndPath`, `AbortPath`, `CloseFigure`, `GetPath`, `FlattenPath`, `WidenPath`, `PathToRegion` and `SelectClipPath` work on it. `MoveTo`, `LineTo`, the `PolyPolyDraw` functions, `PolyDraw`, `Rectangle`, `RoundRect`, `Ellipse`, `Arc`, `ArcTo`, `Chord`, `Pie` and `AngleArc` add to the open path, or build a path that is flattened and painted: the fill goes to `DrvFillPath` or `EngFillPath` with the DC brush, a cosmetic or one-pixel pen strokes through `DrvStrokePath` or `EngStrokePath`, and a wider geometric pen is widened (caps, joins, miter limit) and filled. `PS_INSIDEFRAME` insets closed shapes and arcs. Polygon regions are built from scanline crossings in `win32kbase/region.c`; `FillRgn`, `FrameRgn` and `InvertRgn` paint regions, `ExtFloodFill` fills on surfaces with CPU-visible bits, and the DC keeps its bounds rectangle (`Get`/`SetBoundsRect`), brush origin and miter limit. Cosmetic `PS_DASH`, `PS_DOT`, `PS_DASHDOT` and `PS_DASHDOTDOT` pens reach the driver as styled lines in style steps ({6,2}, {1,1}, {3,2,1,2}, {3,1,1,1,1,1}), and a cosmetic `PS_USERSTYLE` pen with its own entries as the style steps; the path of a styled pen of `ExtCreatePen` that is geometric is cut into dashes first, before it is drawn or widened by `WidenPath` ({3,1}, {1,1}, {3,1,1,1}, {3,1,1,1,1,1} pen widths, the caps of a wide pen taken from each dash, a user style in logical units), and `EngStrokePath` draws styled and `LA_ALTERNATE` lines as the WDK's styled cosmetic lines describe: the style steps of the device's `GDIINFO`, x- or y-styled by slope, `LA_STARTGAP` and the style state written back; with an `OPAQUE` background the gaps are stroked first in the background colour, and a surface without a device's style steps, a DIB, takes three pixels a step on both axes. A geometric pen paints with its own brush, hatched or patterned: a wide one fills its outline with it, and the engine's lines take each pixel of a one-pixel one from it. |
| Palettes | Logical palettes, `SelectPalette`, the DIB color table services and the halftone palette written; realization against a palette-managed device is not (no WDDM display runs at 8 bpp). |
| Coordinate spaces | Mapping modes, the `GM_ADVANCED` world transform (`SetWorldTransform`, `ModifyWorldTransform`, `GetTransform`) and `NtGdiTransformPoints` written, with the Windows 11 modes (0 device to logical, 1 logical to device, 2 logical to device in 28.4 fixed point) and its 28.4 rounding and wrap; gdi32 returns early for an identity mapping. `MM_ISOTROPIC` fits the viewport extent again after every change, when the mapping or the extent is next used (`W32kDcReadAttr`); reads and changes of other state, and the selection of a font, leave the fit pending (`W32kDcCopyAttr`, `W32kDcPeekAttr`), except the layout and region calls,, and `SaveDC` keeps it with the level; `SetLayout` with `LAYOUT_RTL` mirrors points and blits. Its window origin argument and the pixel aspect ratio in the isotropic y scale are not. |
| Device contexts | Display, memory and information DCs from `NtGdiOpenDCW` (types 0, 1 and 2 for the unnamed display; a named display opens a display DC whatever the type, as on Windows 11) and `CreateIC`; the display size in millimetres follows the resolution and the logical DPI. Printer DCs are not. |
| Display DCs | `NtGdiOpenDCW` opens `DISPLAY` and `\\.\DISPLAYn` DCs; printer and information DCs are not written. |
| Cursors and icons | Cursor objects, the `LR_SHARED` cache, `SetCursorIconData`, `GetIconInfo`, `DestroyCursor` and `DrawIconEx` written (`win32kfull/cursor.c`). On a mirrored DC `DrawIconEx` draws the icon mirrored, and unmirrored with `DI_NOMIRROR`. The session's system cursors are loaded once through the `LoadImage` callback and owned by no process; each input queue (`win32kbase/input.c`) holds its cursor and show count, starting with the wait cursor, and `SetCursor`, `GetCursor`, `ShowCursor`, `GetCursorInfo` and `GetCursorPos` are written (`win32kfull/syscursor.c`). The queue of the window a mouse move goes to (the window under the pointer or the capture window) owns the pointer, as Windows 11's `gpqCursor` does, and the screen shows that queue's cursor while its show count is not negative; until a queue owns it the screen keeps the arrow. Touch input suppresses the cursor and a mouse motion shows it again, which a button, the wheel, a relative motion of 0 and `SetCursorPos` do not; before any motion `GetCursorInfo` reports `CURSOR_SUPPRESSED`. A hidden cursor has no handle there. The screen pointer (`win32kfull/screenptr.c`) gives the shape to the primary display driver with `DrvSetPointerShape` and moves it with `DrvMovePointer`; a shape the driver declines is drawn by the engine (`EngSetPointerShape`), and a mode change gives the shape again. An animated cursor steps at the rate of each frame on the raw input thread. While the compositor draws the pointer (no hardware pointer) the device shows none, and each frame carries the cursor handle and its step, a move or a change waking the compositor. `ShowSystemCursor` (and `MagShowSystemCursor`, which calls it) hides or shows the pointer of the session without a count, the last call deciding. With "Hide pointer while typing" on, a character typed into an edit control (`HideCursorNoCapture`) hides the pointer of the foreground queue when the mouse is not captured, until the next mouse input. `EnableMouseInputForCursorSuppression(FALSE)` keeps touch suppression past mouse input. `EnableSoftwareCursorForScreenCapture` has the compositor draw the pointer into its frames even with a hardware pointer, and erase it once it stops. `LockCursor` confines the pointer beside the `ClipCursor` rectangle. user32 can link a cursor made for another DPI to the cursor it scales (`LinkDpiCursor`, with `SetCursorIconDataEx` giving the DPI a cursor was made for), and the screen shows the variant for the display's DPI; `GetRequiredCursorSizes` gives the cursor size of that DPI. Not written yet: the shapes and rights of these calls, which stand in until measured, the `CursorBaseSize` of the scheme in the sizes, and a size per display DPI. |
| User API hook | Written (`win32kfull/apihook.c`, `user32/apihook.c`): `RegisterUserApiHook` takes a module and its initialization routine for native processes and an optional pair for WoW64 processes (without the pair they load nothing, so uxtheme names itself in both), and `NtUserRegisterUserApiHook` keeps one registration per session, owned by the registering process until it unregisters or ends. Each GUI process other than csrss loads the registered module once per registration, when one of its threads next reads messages or creates a window, through a client callback; user32 fills its `guah` table with its own `Real*` routines, calls the module's routine with `uahLoadInit` to take the table over, and from then on `DefWindowProc`, the window and dialog procedures of delivered messages (not `CallWindowProc`), the scroll bar, window region, metrics, `SystemParametersInfo`, frame control and caption calls go through it. A module that is unregistered or replaced stops taking calls at once and is freed with `uahShutdown` once no call into it is running. Not written yet: the `ForDpi` members of the table, the `WM_UAH*` menu messages, and the caller right and last errors of refused calls, which stand in until measured. |
| Input | Focus, activation, foreground and capture written (`win32kfull/focus.c`): each input queue (`win32kbase/input.c`) holds its active, focus and capture windows, the session holds the foreground queue, and `SetFocus`, `SetActiveWindow`, `SetForegroundWindow`, `GetForegroundWindow`, `SetCapture`, `ReleaseCapture`, `GetGUIThreadInfo` and `GetThreadState` are written, with hiding and destroying a window moving activation and focus on; `GetGUIThreadInfo` adds `GUI_POPUPMENUMODE` to the menu mode of a `TrackPopupMenu` loop and `GUI_SYSTEMMENUMODE` to that of a system menu. The foreground right comes from owning the foreground window, from the console host (`ConsoleControl(ConsoleSetForeground)`, sent by conhost on every client attach and focus change) and from the rules of the window manager section above. Keyboard input written (`win32kfull/keyboard.c`): `SendInput` turns keyboard events into key messages in the foreground input queue for its focus window (the active window gets them as system keys when nothing has the focus), with the Windows 11 rules for the system keys, the context, previous-state and extended bits and `VK_PACKET`; each input queue keeps the key state of its messages, updated when a thread removes one, and the session keeps the async key state; `GetKeyState`, `GetAsyncKeyState`, `GetKeyboardState`, `SetKeyboardState` and `TranslateMessage` of `VK_PACKET` are written; `GetAsyncKeyState` reads 0 for a thread whose desktop is not the input desktop, and for one of another process than the foreground window's whose desktop handle grants neither `DESKTOP_HOOKCONTROL` nor `DESKTOP_JOURNALRECORD`. Keyboard layouts written (`win32kbase/kbdlayout.c`): user32 opens the layout file named in the registry and passes it with the offset of its `KBDTABLES` to `NtUserLoadKeyboardLayoutEx`, which copies the image into pool, relocates it and checks every table pointer before use; the session keeps the loaded layouts and its default layout, each thread its active layout and dead-key state; `ToUnicodeEx`, `MapVirtualKeyEx`, `VkKeyScanEx`, `GetKeyNameText`, `ActivateKeyboardLayout`, `UnloadKeyboardLayout`, `GetKeyboardLayout(List/Name)` and `TranslateMessage` (`WM_CHAR`, `WM_DEADCHAR` and their system forms) work from those tables. `GetKeyNameText` names a dead key with the entry of the layout's dead key names that starts with its dead character. `KLF_REORDER` moves the layout to the head of the list (on load it also becomes the thread's layout) and `KLF_SETFORPROCESS` gives it to every thread of the process, only the calling thread getting `WM_INPUTLANGCHANGE`. Caps Lock, Num Lock and Scroll Lock toggle the session's lock state when they go down, injected keys included, which the raw input thread shows on every keyboard with `IOCTL_KEYBOARD_SET_INDICATORS` (a keyboard that arrives later gets it too) and a new input queue starts its toggles from; the user's `InitialKeyboardIndicators` sets it at logon. With Num Lock on and Shift up the `KBDNUMPAD` keys of the layout give `VK_NUMPAD0`-`VK_NUMPAD9` and `VK_DECIMAL`. `TranslateMessage` composes Alt with number pad digits (by scan code, whatever Num Lock gives) into the `WM_CHAR` of that code when Alt is released, from the Windows code page after a leading 0 and from the OEM code page otherwise, the digits giving no `WM_SYSCHAR`. Mouse input written: the session keeps the pointer position and its clip rectangle (`win32kbase/input.c`, `SetCursorPos`, `ClipCursor`, `GetClipCursor`, `GetCursorPos`, `GetMessagePos`), and `SendInput` mouse events (`win32kfull/mouse.c`) move the pointer and post moves, buttons and wheels to the capture window of the foreground queue or to the window under the pointer, in one ordered stream with the keyboard messages, a move merging into a pending move. The receiving thread translates a mouse message when it retrieves it: `WM_NCHITTEST`, the client or nonclient message, double clicks (`CS_DBLCLKS` for the client area), `WM_MOUSEACTIVATE` and click activation, then `WM_SETCURSOR`; removing a button message updates the button keys of the queue. Not written yet: 32-bit layout files for WoW64 processes, AltGr injection, pointer speed and acceleration for relative moves, and the Pause key's `E1` sequences. `WH_FOREGROUNDIDLE` runs when the foreground thread is about to wait for input, `WH_DEBUG` runs before every other hook procedure with its `DEBUGHOOKINFO` and keeps it from running when it answers nonzero, and a message a `WH_KEYBOARD` or `WH_MOUSE` hook removes is reported to `WH_CBT` as `HCBT_KEYSKIPPED` or `HCBT_CLICKSKIPPED`; `HCBT_QS` never comes, the journal hooks being refused. A window that answers `WM_NCHITTEST` with `HTTRANSPARENT` passes the mouse message to the windows below it in the same thread, in the order of the hit walk, until one answers otherwise. A click on it over a window of another thread is lost unless both threads share their input queue. `IsMouseInputEnabled` reports mouse input on, since nothing turns it off yet. Raw input is written (`win32kfull/rawinput.c`, `win32kfull/rit.c`): csrss starts the raw input thread through `NtUserCreateSystemThreads` once the session is up; the thread follows the keyboard and mouse interfaces through Plug and Play, opens each one, gives it a device handle named by its interface path in `\\?\` form and turns every record it reads into the same keyboard or mouse event `SendInput` makes, on the input desktop. `RegisterRawInputDevices` refuses `RIDEV_PAGEONLY` with a usage, and `RIDEV_CAPTUREMOUSE` for a mouse or `RIDEV_APPKEYS` for a keyboard outside `RIDEV_NOLEGACY`, as the `RAWINPUTDEVICE` documentation requires. Each process keeps its registrations sorted by usage page and usage; an event produces a `WM_INPUT` for the foreground process (its target window, else the focus window) and an input-sink one for every other process that asked for it, posted in the input stream ahead of the legacy messages of the event, which `RIDEV_NOLEGACY` suppresses. A keyboard event reaches the low-level keyboard hooks of every process except the one receiving its raw input; a mouse event's raw input is posted before the low-level mouse hooks run and a blocking hook drops only the legacy messages. A `WM_INPUT` handle stays valid until its thread retrieves another message; `GetRawInputBuffer` takes the pending ones out of the queue. The thread also follows the HID interfaces: each top-level collection other than the keyboard and mouse collections Windows keeps for itself becomes a `RIM_TYPEHID` device with its vendor, product, usage page and usage, `RIDI_PREPARSEDDATA` gives its preparsed data, and its input reports reach the processes registered for its usage page and usage as `WM_INPUT` carrying a `RAWHID` (`HIDPARSE.SYS` reads the capabilities, as in Windows 11). `InitializeGenericHidInjection` (from a report descriptor) and `InitializeInputDeviceInjection` (from `USAGE_PROPERTIES`, a report descriptor built from them) make HID collections of the calling process that `InjectGenericHidInput` and `InjectDeviceInput` feed the same way, `SetFeatureReportResponse` keeps their feature answer, and `RemoveInjectionDevice` or process exit removes them. Not written yet for HID: digitizer collections as pointer input, opening a collection only while a registration covers it, the device name of an injected collection, and the feature requests that would reach an injected collection. The raw input manager services of `rimext.h` are written (`win32kfull/rim.c`): `RIMRegisterForInputEx` (and `RIMRegisterForInput`, without the semaphore) gives a reader of the input types, usages or device it names a handle owned by its process; every device present then and every later arrival and removal signals its Plug and Play event (and its semaphore), and `RIMOnPnpNotification` runs its callback for each, from the calling thread. A reader is given each read of its devices by `RIMReadInput`, in a buffer it passes or one allocated in its process that `RIMFreeInputBuffer` gives back, its completion event signalled when a read arrives while it waits. An observer of `RIMAddInputObserver` gets the next read of its input types in its locked buffer after `RIMObserveNextInput`, as a `RIMOBSERVERMESSAGE`, or a dropped-input or buffer-too-small error, and one that suppresses input keeps the read from the system. `RIMGetDeviceProperties` gives the keyboard and mouse attributes the device reported, the HID vendor, product and version, the instance path and whether a process injects it; `RIMGetDevicePreparsedData`, `RIMQueryDevicePath` (either path form), `RIMAreSiblingDevices` (one parent device instance), `RIMDeviceIoControl` (to the device the raw input thread opened), `RIMGetPhysicalDeviceRect` (the physical extents of X and Y) and `RIMGetSourceProcessId` work from the devices of the raw input thread; the handles and buffers of a process go with it. Not written yet for the raw input manager: the layout of a read, the device identity and device type of the callback, the timer work of a reader, a reader taking its device's input from the system, the monitor a digitizer maps to, the 32-bit layout of observer messages, and what the extended property, deadzone rotation and test mode change. `RIDEV_DEVNOTIFY` posts `WM_INPUT_DEVICE_CHANGE` for every device present at registration and for every arrival and removal. Moving the foreground between input queues is written: `SetForegroundWindow` makes the new queue the foreground queue at once and queues an activation event to the thread of the new window and a deactivation event to the thread of the old active window (done in place when the caller owns that queue); a caller that may not set the foreground gets the taskbar button of the window's top-level window flashed `SPI_GETFOREGROUNDFLASHCOUNT` times instead; each thread runs its event the next time it reads messages, so the queue losing the foreground is left with no active or focus window. `SetWindowPos` with `SWP_ASYNCWINDOWPOS`, and `EndDeferWindowPosEx` asked to be asynchronous, post the position of a window of another input queue to the thread that owns it, which applies it the next time it reads messages. Hiding or destroying the foreground window hands the foreground to the next window to activate when that window is in another input queue, and a window of another queue shown with activation is activated by its own thread, with that thread's foreground rights. `AttachThreadInput` is written (`win32kfull/attach.c`): every call adds or removes one ordered pair of threads, and the threads joined by pairs share one input queue. A thread that has made only GDI calls gets its message queue on the call, as on its first window manager call, and a thread that later switches desktops with `SetThreadDesktop` gets the desktop and message windows of the new desktop in its client cache. On a join the foreground queue keeps its state, and the threads of the other queue move into it with their input messages; on a detach, or when a thread ends, each group of threads still joined gets a queue of its own, the group that owns the active window keeping the old one and the others taking their focus and capture windows with them. An input queue counts its threads and the callers that hold it across a callout, so a queue a thread left while it was translating input or moving focus is freed only once that caller lets it go. A thread that is being ended leaves every message wait (`GetMessage`, `WaitMessage`, `SendMessage`) for user mode, where it ends. Hooks are written for registration and the low-level hooks (`win32kfull/hook.c`): `SetWindowsHookEx` checks the hook type, procedure, module and thread the way Windows 11 does and keeps each hook in the chain of its type, newest first, thread hooks before the global hooks of the desktop; `UnhookWindowsHookEx` and the end of the owning or hooked thread take a hook out, a hook being called staying linked until its call returns. `SendInput` calls the `WH_KEYBOARD_LL` and `WH_MOUSE_LL` chain before an event changes any state: a nonzero result drops the event, and a hook of another thread runs on that thread as a sent request that its owner answers while it reads messages; one that does not answer within the `LowLevelHooksTimeout` milliseconds of the user's `Control Panel\Desktop` key, at most 1000 as on Windows 10 1709 and later, is removed and the event goes to the next hook. `CallNextHookEx` calls the next hook of the chain being run by the thread with the data it is given; a non-low-level hook always runs on the thread of the event, so the caller's pointer reaches the next hook as it is, and the structure of a low-level hook is captured, from its 32-bit layout when the caller is a WoW64 process. The other hooks run on the thread they watch: `WH_CBT` before a window is created (the hook may change its position and size), destroyed, activated, focused, minimized, maximized or restored, a nonzero result refusing it; `WH_GETMESSAGE` on every message `GetMessage` and `PeekMessage` return, which the hook may change; `WH_CALLWNDPROC` and `WH_CALLWNDPROCRET` around the window procedure of every sent message (a sent message is then dispatched by the kernel, not by user32), with a `wParam` of 1 for a message from another thread; `WH_KEYBOARD` and `WH_MOUSE` when a thread reads a key or mouse message, a nonzero result discarding it; `WH_SYSMSGFILTER` then `WH_MSGFILTER` from `CallMsgFilter`. A hook set for a thread that ends is taken out of its chain but its handle stays valid until its owner ends. WinEvent hooks are written (`win32kfull/winevent.c`, from Wine's `win32u` and server hooks): `SetWinEventHook` checks the module, range, procedure and thread as Windows 11 does and keeps the hook on the desktop of its thread, newest first; `UnhookWinEvent` and the end of the owning thread take it out. `NotifyWinEvent`, and the kernel where Windows raises the event (window creation and destruction, show, hide, location and name changes, focus, foreground, capture, enabling, minimizing and scroll bar values), runs every hook whose range, process, thread and skip flags match: an in-context hook on the notifying thread through user32's callback (the module is loaded in a process other than the hook's), an out-of-context one queued to the hook's thread, which runs it the next time it reads messages. Not written yet: `IsWinEventHookInstalled` from shared state, the remaining event sources (menus, move and size, dialogs, carets, the cursor), and the deferral of events raised where the kernel cannot call out. |
| Caret | Written (`win32kfull/caret.c`): each input queue keeps one caret (its window, shape, rectangle, hide count and blink state). `CreateCaret` replaces the queue's caret with a hidden one of a window of that queue, solid, gray or the caller's bitmap; the caret services act only on a caret whose window belongs to the calling thread. The kernel draws the caret by inverting its rectangle and blinks it with the `WM_SYSTIMER` timer `0xFFFF` of the caret window, at the session's `CursorBlinkRate`; `BeginPaint` hides it and `EndPaint` shows it again, as do `SetWindowPos` hiding and showing the window. Destroying the window, or a thread moving to another input queue, takes the caret away. `GetGUIThreadInfo` reports it. `ScrollWindowEx` hides the caret it scrolls over and moves the caret of the window it scrolls. `SetCaretBlinkTime` needs `WINSTA_WRITEATTRIBUTES` on the caller's window station. Not written yet: moving the IME composition window with the caret. |
| Clipboard | Written (`win32kfull/clipboard.c`, from Wine's server and `win32u` clipboard): each window station keeps one clipboard (open thread and window, owner, viewer, listeners, sequence number, the formats with their data or a delayed render, and the formats synthesized on close: `CF_LOCALE` from the default locale, the text, bitmap and metafile conversions); each process keeps the handles it got or set per format with the sequence number they belong to, and user32 frees them through `FreeCachedClipboardData` when they go stale. `GetClipboardData` renders a delayed format with `WM_RENDERFORMAT` to the owner or a synthesized one through `RenderSynthesizedFormat`; destroying the owner sends it `WM_RENDERALLFORMATS` and drops what it did not render; a process that changes to another window station does the same first, while it is still in the old one, and then closes the clipboard it holds open there and takes its viewer and listeners off it; closing a changed clipboard posts `WM_CLIPBOARDUPDATE` to the listeners and sends `WM_DRAWCLIPBOARD` to the viewer. `GetClipboardMetadata` (version 1) reports whether a format is delay-rendered or synthesized from another one. A process without `WINSTA_ACCESSCLIPBOARD` on its window station sees no clipboard: the clipboard services fail and `GetClipboardSequenceNumber` returns 0. A `CF_BITMAP` or `CF_PALETTE` the cache holds is marked undeletable in win32kbase, so `DeleteObject` reports success and leaves it usable until the clipboard frees it; a `CF_DSPBITMAP` is not protected. |
| Window placement and the move and size loop | Written (`win32kfull/winpos.c` and `win32kfull/defwnd.c`, from Wine's `win32u`): each window keeps its normal rectangle and its minimized and maximized positions. `ShowWindow` minimizes, maximizes and restores with `HCBT_MINMAX`, `WM_QUERYOPEN` and `WM_GETMINMAXINFO`; with `ARW_HIDE` a minimized top-level window is parked at (-32000, -32000) and stays there, and a minimized child takes a free icon slot by the minimized metrics. `WM_GETMINMAXINFO` follows the monitor of the window, also at creation, where it bounds the size of overlapped and thick-frame windows and where `WS_MINIMIZE` and `WS_MAXIMIZE` take effect. `GetWindowPlacement`, `SetWindowPlacement` and `SetInternalWindowPos` keep the placement on screen and forget the maximized position of a top-level window covering its work area; `ShowWindowAsync` queues the command to the thread of a window of another thread; `ShowOwnedPopups` and `ArrangeIconicWindows` are written. The default window procedure runs `SC_MOVE` and `SC_SIZE` in the kernel (the `GUI_INMOVESIZE` capture, `MSGF_SIZE`, `WM_ENTERSIZEMOVE`, `WM_SIZING`, `WM_MOVING`, `HCBT_MOVESIZE`, `WM_EXITSIZEMOVE`, the arrow keys, Escape, full drag or the inverted frame for child windows), `SC_MINIMIZE`, `SC_MAXIMIZE` and `SC_RESTORE` with the owned popups, the caption drag, the sizing borders, the caption buttons with `MSGF_MAX`, double clicks, the right click on the caption, `WM_SETCURSOR` (the parent first, the class cursor, the sizing cursors), `WM_SHOWWINDOW` for owned popups, `WM_WINDOWPOSCHANGING` with the track sizes and the X buttons as `WM_APPCOMMAND`. `SC_HOTKEY` brings the window named by lParam, or its last active popup when that one is visible and enabled, to the foreground. Not written yet: DPI mapping of the placement, the dotted frame of a child window dragged as an outline, the preview of the place a dragged window is arranged at, the arranged state in `ApplyWindowAction`, `SC_ARRANGE` and the window switches. |
| Shell windows, input idle and process startup | Written (`win32kfull/shellwnd.c`, `win32kfull/message.c`, `win32kfull/wmcore.c`, `win32kfull/winpos.c`, from Wine's `win32u`): `SetShellWindowEx` takes the shell window and its list view once per desktop, refuses topmost windows and moves both to the bottom; `SetWindowPos` keeps the shell window there, `SetWindowLong` never changes `WS_EX_TOPMOST`, and a destroyed window stops being the shell, list view, Progman or Taskman window. The desktop heap carries them, so user32 reads `GetShellWindow`, `GetProgmanWindow` and `GetTaskmanWindow` without a call. Each GUI process has an input idle event: a blocking `GetMessage`, `WaitMessage` or `MsgWaitForMultipleObjectsEx`, a `PeekMessage` that retrieves a timer without `PM_NOYIELD`, a `PeekMessage` filtered on `(HWND)-1` or `0xFFFF`, and the end of the process set it; `WaitForInputIdle` waits on it and on the process while dispatching sent messages, and fails for a process without user state. A thread is hung, for `IsHungAppWindow`, when it has not read its queue for 5 seconds, is not waiting for input (a wait for a sent reply is none) and its process has finished starting up; `SendMessageTimeout` with `SMTO_ABORTIFHUNG` fails with `ERROR_TIMEOUT` at once or as soon as the receiver turns hung, and with `SMTO_NOTIMEOUTIFNOTHUNG` keeps waiting past the time-out while the receiver reads its queue. The first `ShowWindow` of an unowned top-level window or of a captioned popup takes the `STARTF_USESHOWWINDOW` command of the process, read from its parameters, and `ModifyUserStartupInfoFlags` changes the flags. An overlapped window created with `CW_USEDEFAULT` is placed in the work area of its owner's monitor, or of the primary monitor, and the first one takes the `STARTF_USEPOSITION` position and the `STARTF_USESIZE` size of the process. `SetMessageExtraInfo` keeps the value in the queue, and `InternalGetWindowIcon` returns a copy of the window or class icon, or of the application icon. The default window icon of user32 is the LiberNT mark. `SetShellChangeNotifyWindow` keeps the shell change notify window of the desktop, which `GetShellChangeNotifyWindow` reads from the shared desktop view and the window's destruction clears. Not written yet: the idle event of a GUI process before its first win32k call, `SetShellWindowEx` across desktops, the notifications posted to the shell change notify window and the child window DPI messages. |
| DPI awareness | Written (`win32kfull/dpi.c`, from Wine's `win32u`): each process keeps the awareness context it set once with `SetProcessDpiAwarenessContext`, checked against the system DPI, and reads as unaware until then; `GetProcessDpiAwarenessContext` and `GetSystemDpiForProcess` answer for any process handle. The thread context user32 keeps in the client info, with 0 meaning the process context, picks what `GetDpiForMonitor` returns: 96 for an unaware thread, the system DPI for a system-aware one, the monitor's DPI otherwise. `LogicalToPerMonitorDPIPhysicalPoint` and `PerMonitorDPIPhysicalToLogicalPoint` check the point against the window. Windows, messages and points of unaware programs are scaled as described under Window manager. Not written yet: a DPI of its own for each monitor, angular and raw monitor DPI, and the client info of WoW64 threads. |
| Input contexts and the default IME window | Written (`win32kfull/imc.c`, from Wine's `win32u`): input contexts are user objects owned by the thread that creates them, listed per thread and freed when it exits. Each thread has a default context, created with its message queue and shared with imm32 through the client info; every window starts with it, and `AssociateInputContext` swaps it under Wine's rules. Every window that is not an IME window, the desktop or under the message window shares its thread's "Default IME" window, created with the first one and destroyed with the last. `DisableThreadIme` turns it off for a thread or for the process. Focus changes tell imm32 in the default IME window which window gains or loses the focus. `IACE_CHILDREN` gives the context to the window's descendants of the calling thread in the order of `EnumChildWindows` and leaves the window itself alone; imm32 passes the flag through. Not written yet: the input context attributes other than the client pointer, and moving the context of a window between threads. |
| Display devices and display settings | Written (`win32kbase/monitor.c`): `EnumDisplayDevices` lists each display as `\\.\DISPLAYn` with its monitor under it, the description and the registry key the graphics kernel publishes for its `\Device\VideoN`, and the attached and primary flags. `EnumDisplaySettings` gives the current mode from the display, the mode the registry holds, or the display driver's mode list in its own order, leaving out rotated modes unless `EDS_ROTATEDMODE` asks for them. Not written yet: the device IDs and the interface name of adapters and monitors, more than one monitor per display, detached displays, the monitor filter that `EDS_RAWMODE` turns off. |
| Input message source and mouse history | Written (`win32kfull/message.c`, `keyboard.c`, `mouse.c`, from Wine): each queued keyboard and mouse message carries its source, hardware or injected, and a mouse move made by `SetCursorPos` the system origin. Retrieving it publishes the source in the client info, a posted message, timer or paint message clears it, and a sent message runs with no source; `GetCurrentInputMessageSource` reads it. The last 64 mouse moves are kept for `GetMouseMovePointsEx`, which finds the given point and copies the older ones. Not written yet: touch, pen and touchpad sources, and `GMMP_USE_HIGH_RESOLUTION_POINTS`. |
| DC scaling, color adjustment, metafile DCs and client objects | Written (`win32kfull/gdi/dc.c`, `gdiobj.c`, `palette.c`): `ScaleViewportExtEx` and `ScaleWindowExtEx` scale the extents of an isotropic or anisotropic DC, `SetVirtualResolution` sets the device size the mapping modes use, and each DC keeps a validated `COLORADJUSTMENT`, reset with the DC. `CreateMetafileDC` makes an `OBJ_ENHMETADC` information DC of the reference device whose records gdi32 keeps; `CreateClientObj` and `DeleteClientObj` give gdi32 handles of metafile, enhanced metafile and metafile DC objects. `UnrealizeObject` accepts any live object and `UpdateColors` fails on devices without a palette. Not written yet: halftone color adjustment, `CancelDC` aborting another thread's drawing, and palette-managed devices. |
| DIB pattern brushes, brush DIBs and font directories | Written (`win32kfull/gdi/gdiobj.c`, `dibits.c`, `win32kfull/font/font.c`): `CreateDIBBrush` builds the pattern of a packed `DIB_RGB_COLORS` DIB into a private bitmap of the DIB's format and keeps the client pointer as the brush's hatch; `IcmBrushInfo` gives metafile recording the top-down DIB of any pattern brush; `MakeFontDir` (Wine) loads a TrueType file through the host and returns its `FONTDIR` resource for `CreateScalableFontResource`. Not written yet: `DIB_PAL_COLORS` pattern brushes and `IcmSetBrush`. |
| PrintWindow and UpdateLayeredWindow | Written (`win32kfull/paint.c`, `winattr.c`, from Wine): `PrintWindow` sends `WM_PRINT` with the client, children, owned windows, background and, without `PW_CLIENTONLY`, the frame. `UpdateLayeredWindow` checks its flags and a layered window without `SetLayeredWindowAttributes`, moves and sizes it, and draws the source DC into it with alpha, the color key or a copy. Not written yet: `PW_RENDERFULLCONTENT` and layered content kept and composed with what is below it from the redirection bitmaps. |
| Memory DCs for D3DKMT | Written (`win32kfull/gdi/dcmemory.c`, from Wine): `D3DKMTCreateDCFromMemory` checks the format, pitch and size, makes a DC compatible with the device DC and selects a top-down DIB over the caller's memory, which stays secured until the bitmap is deleted. `D3DKMTDestroyDCFromMemory` deletes both. The overlay, output duplication, shared resource and VidPN ownership services are defined in win32kbase (see the D3DKMT bridge row). |
| Foreground priority and mouse in pointer | Written (`win32kfull/fgboost.c`, `mouse.c`, from the Microsoft documentation): the process of the foreground window, and the processes a top-level window names with `SetAdditionalForegroundBoostProcesses` (at most 32, opened for `PROCESS_SET_INFORMATION`, the window owned by the caller), run with the foreground priority while that window is the foreground window and go back to the background priority when it is not; the set follows every activation and foreground change and is dropped with the window. `EnableMouseInPointer` takes effect on its first call only and refuses a later change; `IsMouseInPointerEnabled` reports it. `GdiFlush`, `NtGdiInit`, `GdiInitSpool` and `SetMagicColors` succeed. Not written yet: mouse input as `WM_POINTER` for ordinary windows, the spooler connection and magic colors on an 8 bpp palette device. `GdiDrawStream` stays a stub: its command stream is not published and nothing in LiberNT calls it. |
| Foreground grants, input blocking, shell hooks and GUI resource counts | Written (`win32kfull/focus.c`, `keyboard.c`, `shellwnd.c`, `guires.c`, from the Microsoft documentation): `AllowSetForegroundWindow` grants one process (or every process with `ASFW_ANY`) the right to take the foreground until the next key or button input goes to another process or another grant replaces it; the process that received the last key or button input, and a debugged caller or foreground process, may also take it. A thread takes the foreground with a window it shows once, when its process owned the foreground or had received the last input at the thread's first call; `AllowSetForegroundWindow` moves that right of new threads to the process it names, and `ASFW_ANY` ends it. `LockSetForegroundWindow` lets the foreground process refuse foreground changes until Alt is pressed or a click changes the foreground. `BlockInput` drops hardware input and other threads' `SendInput` until the blocking thread unblocks or exits. `RegisterShellHookWindow` windows receive the `SHELLHOOK` message, and `WH_SHELL` hooks run, for `HSHELL_WINDOWCREATED`, `HSHELL_WINDOWDESTROYED`, `HSHELL_WINDOWACTIVATED` and `HSHELL_REDRAW` of top-level unowned windows, `HSHELL_FLASH` from `FlashWindowEx(FLASHW_TRAY)` and an unhandled `WM_APPCOMMAND`. `GetGuiResources` counts the live GDI and USER objects of a process or of the session. These services take the shape of the documented `user32` function, which `user32` now forwards to. The physical Ctrl+Alt+Del, tracked from the scan codes of the keyboard devices because a block leaves the key state untouched, lifts a `BlockInput` block. Activating a keyboard layout, by `ActivateKeyboardLayout`, `LoadKeyboardLayout` with `KLF_ACTIVATE` or `DefWindowProc` answering `WM_INPUTLANGCHANGEREQUEST`, sends `WM_INPUTLANGCHANGE` to the focus window of the thread, else its active window, and `DefWindowProc` passes it on to the first-level children; activating or loading a layout reports `HSHELL_LANGUAGE` to the `WH_SHELL` hooks with that window and the layout, unless `KLF_NOTELLSHELL` is given. The character set the message carries is the one of the system ANSI code page until the kernel reads the code page of each language. `SC_TASKLIST` goes to the shell as `HSHELL_TASKMAN`, through the shell hooks and the shell hook windows; the system starts no task list of its own. The Windows key pressed and released alone and Ctrl+Esc post the same code to the shell hook windows of the input desktop. Each keyboard and mouse event, injected ones included and before hot keys take it, records the tick of the last input in win32kbase and publishes it as `LastSystemRITEventTickCount` of `KUSER_SHARED_DATA` through `RtlSetSystemGlobalData`, which `GetLastInputInfo` and the display idle time-out read; once `SPI_GETFOREGROUNDLOCKTIMEOUT` has passed since then, any process may set the foreground window, except while the foreground thread runs a menu loop or the foreground process locked it. The activation of a window that covers its monitor reaches the shell hook windows as `HSHELL_RUDEAPPACTIVATED` and the `WH_SHELL` hooks as `HSHELL_WINDOWACTIVATED` with `lParam` TRUE. Not written yet: `HSHELL_GETMINRECT`, the `WH_SHELL` hooks hearing of the Start menu keys, the hard error message box lifting a block, and peak object counts. The last errors of refused calls stand in until measured. |
| Display settings changes and display configuration | Written (`win32kbase/monitor.c`, `dispconfig.c`, from the Microsoft documentation and Wine): `ChangeDisplaySettings` completes the requested mode from the registry mode or the current size and position, matches it against the display driver's modes, writes it for `CDS_UPDATEREGISTRY` and stops there for `CDS_TEST` and `CDS_NORESET`; `CDS_NORESET` without `CDS_UPDATEREGISTRY` is refused. A mode other than the current one, or any mode with `CDS_RESET` or `SDC_NO_OPTIMIZATION`, goes through the display driver interface's dynamic mode change (`win32kbase/eng/pdev.c`, from the Windows Driver Kit's documentation of `DrvAssertMode`, `DrvEnablePDEV`, `DrvResetPDEV` and `DrvEnableSurface`): the pointer is hidden, the old mode is asserted off, the driver enables a PDEV and a primary for the new mode under the same HDEV, and the old ones are disabled once the new ones stand; a refusal anywhere gives the old mode back. The change holds the session's dynamic mode change lock exclusive; every DC of a display PDEV, and every reader of a PDEV's size, format and palette, holds it shared, so no drawing sees half a mode. A display DC moves to the new primary at its next lock. The monitor then takes the new size, its work area keeps its insets, the system metrics are published again, the cursor and its clip rectangle are kept on the screen, and on each desktop of the window station the desktop window takes the new screen, the DCs are recomputed, the maximized top-level windows take the maximized rectangle of their monitor, as they also do when `SPI_SETWORKAREA` changes a work area, and the top-level windows that do not suppress it get `WM_DISPLAYCHANGE` with the bits per pixel and the size, as the `ChangeDisplaySettingsEx` documentation gives. With a compositor and an unchanged depth the windows keep their pictures and get no paint message (`W32kRedrawChangedScreen`): the next frame draws the new screen from them, and only the desktop window and a window that has no picture are drawn again; without a compositor, or in a new depth, everything is. With a single display `SetDisplayConfig` accepts the internal topology and fails with `ERROR_GEN_FAILURE` for the clone, extended and external ones. `GetDisplayConfigBufferSizes` and `QueryDisplayConfig` give one active path per display, its adapter LUID and VidPn source from the graphics kernel, with a source mode, a target mode and, for `QDC_VIRTUAL_MODE_AWARE`, a desktop image mode. `QueryDisplayConfig`, `DisplayConfigGetDeviceInfo`, `DisplayConfigSetDeviceInfo` and `SetDisplayConfig` fail with `ERROR_ACCESS_DENIED` for a thread that is not on the input desktop or whose session does not own the console, as their documentation gives; `GetDisplayConfigBufferSizes` gives no path and no mode there. `DisplayConfigGetDeviceInfo` answers the source GDI name, the target name and base type, the preferred mode, the adapter interface path, SDR colour, the white level, monitor specialization and the DPI scale steps; `DisplayConfigSetDeviceInfo` and `SetDisplayConfig` check their packet, flags, paths and modes and set each display through the same mode change. Not written yet: a new position of a display in the desktop, the pointer shape set again after a mode change, a recalc that waits for the displays to settle and minimizes the windows of a monitor that went away, detaching displays, `CDS_SET_PRIMARY`, the inactive paths of `QDC_ALL_PATHS`, a topology database, clone paths, the VidPn target ids and output technologies, the monitor's EDID name, preferred timing and interface path, advanced colour, per-monitor DPI scale steps and telling a remote session apart from another session that does not own the console. |
| Message filters, shutdown block reasons and small user settings | Written (`win32kfull/msgfilter.c`, `blockreason.c`, `spi.c`, `dpi.c`, `hittest.c`, from the Microsoft documentation): each process keeps the integrity level of its token, and a message that a lower-integrity process sends or posts to a window fails with `ERROR_ACCESS_DENIED` unless it is one of the few that always pass (`W32kPassesIntegrityLevels`) or `ChangeWindowMessageFilter` allowed it for the process or `ChangeWindowMessageFilterEx` for the window, which reports the documented `MSGFLTINFO_*` status and refuses low-integrity callers; `PostThreadMessage` fails the same way unless the process filter allows the message. A service that changes a window takes it from `W32kValidateWindowToChange`, which refuses a window of a higher-integrity process with the same error before anything else is checked, and the default window procedure refuses the messages that would change it (`W32kDefaultProcAllows`); a new service that changes a window has to do the same. The desktop and message windows keep their own rules. FIXME: a thread with IAM access is not exempt, so a shell of lower integrity cannot minimize or close the windows of elevated programs. A field of the `Edit` class with `ES_PASSWORD` refuses `WM_GETTEXT`, `EM_GETLINE` and `EM_SETPASSWORDCHAR` from every other process with the same error, and another process cannot take the style from it. Keyboard, mouse and promoted touch input that a process injects does not reach a window of a higher-integrity process unless its token has UI access, and the injecting call still reports the events as sent; `SetWindowsHookEx` refuses a thread hook on a thread of a higher-integrity process, and a global hook other than the low-level ones does not run in a thread of a process of higher integrity than its own. `ShutdownBlockReasonCreate` and `ShutdownBlockReasonQuery` keep and return a reason per window for its own thread, `ShutdownBlockReasonDestroy` passing a NULL reason; `DisableProcessWindowsGhosting` marks the process; `SetSystemCursor` (`win32kfull/syscursor.c`, `cursor.c`) moves the image of a cursor the caller owns into the system cursor, which keeps its handle, and destroys the caller's cursor, now holding the old image; `SPI_SETCURSORS` and `UpdatePerUserSystemParameters` do the same for each system cursor with the file its `Control Panel\Cursors` value names, which the caller's user32 expands and loads, or with user32's own cursor when the scheme leaves the role out or the file does not load; `SwapMouseButton` and `SetDoubleClickTime` change the system parameters, and with the buttons swapped the physical left button sends the right button messages (low-level hooks and `MK_` flags included) while `GetAsyncKeyState` keeps reading the physical buttons; `SetSysColors` sends `WM_SYSCOLORCHANGE` to every top-level window of each desktop of the window station, as its documentation gives, without waiting for them, and invalidates the windows of the shown desktop, frames included, so they repaint, the others repainting when they are switched to; a `SystemParametersInfo` change made with `SPIF_UPDATEINIFILE` and `SPIF_SENDCHANGE` sends `WM_SETTINGCHANGE` the same way, on every desktop, the action in `wParam` and in `lParam` the leaf of the registry key that keeps the setting, such as `WindowMetrics` or `Desktop`, the string copied to each receiving thread; `LogicalToPhysicalPoint` and `PhysicalToLogicalPoint` leave the point as Windows 8.1 and later do, failing for a window with no size, and `WindowFromPhysicalPoint` hit-tests like `WindowFromPoint`. Not written yet: the shutdown screen that lists the reasons, ghost windows, `ShowSystemCursor`, the `CursorBaseSize` of the scheme, the screen showing a replaced cursor at once, and the last errors of refused calls, which stand in until measured. |
| Pop-up placement, control information and window switching | Written (`win32kfull/popuppos.c`, `ctlinfo.c`, `paint.c`, `focus.c`, `nonclient.c`, `win32kbase/kbdlayout.c`, from the Microsoft documentation): `CalculatePopupWindowPosition` aligns the pop-up on the anchor point, keeps it in the work area when `TPM_WORKAREA` is set or the anchor lies in it and in the monitor otherwise, flipping around the anchor before clamping, and moves it beside the excluded rectangle on the axis `TPM_VERTICAL` or `TPM_HORIZONTAL` names first; `GetComboBoxInfo` sends `CB_GETCOMBOBOXINFO` with a kernel buffer copied to the control's thread, and `GetListBoxInfo` sends `LB_GETLISTBOXINFO`; `UpdateWindow` redraws with `RDW_UPDATENOW | RDW_ALLCHILDREN`; `PaintDesktop` fills the DC with the desktop background; `SwitchToThisWindow` restores a minimized window and brings it to the foreground; `DrawCaption` draws through `DrawCaptionTemp` with its documented flags; `GetKeyboardType` returns the type and subtype of the thread's keyboard layout tables. `PaintDesktop` fills the background colour and draws the session's wallpaper over it (`win32kfull/wallpaper.c`): `SPI_SETDESKWALLPAPER` reads the `WallpaperStyle` and `TileWallpaper` values of the user's `Control Panel\Desktop` key again, with its `Wallpaper` value when the path is NULL or `SETWALLPAPER_DEFAULT`, and has user32 decode the file in the calling process (a bitmap through `LoadImage`, other formats through GDI+, which also writes `TranscodedWallpaper` for `SPIF_UPDATEINIFILE`) into a device bitmap the session then owns; it is centred, tiled from the screen origin, stretched, fitted or filled on the monitor nearest what is painted, or spanned over the virtual screen. Not written yet: the desktop pattern, `WallpaperOriginX` and `WallpaperOriginY`, the type of the hardware keyboard when a layout gives none, and the placement when the pop-up fits on no side of the excluded rectangle. The compositor names in a property of the desktop window how much a dark theme dims the wallpaper; the desktop is then drawn from a darkened copy of a 32 bpp wallpaper, and a changed wallpaper damages the whole composed desktop, because the compositor keeps its own picture of it. |
| Input message sources, tooltip dismissal and orientation preferences | Written (`win32kfull/message.c`, `tooltip.c`, `autorot.c`, `dpi.c`, `win32kbase/usrhandle.c`, from the Microsoft documentation): a sent message carries the input source of its sender, which `GetCIMSSM` returns inside the receiving window procedure while `GetCurrentInputMessageSource` reports none; `GetUnpredictedMessagePos` returns the message position; `GetWindowThreadProcessId` reads the owner of the window's handle; `RegisterForTooltipDismissNotification` keeps the windows of the caller's process that asked, and a solitary Ctrl press or Ctrl+Shift+F10 posts `WM_TOOLTIPDISMISS` to each and unregisters it, the return values following the documented already-registered and not-registered cases; `GetAutoRotationState` reports `AR_NOSENSOR` until the sensor service reports a sensor through `NtUserSetSensorPresence`, then `AR_ENABLED` with `AR_REMOTESESSION` and `AR_MULTIMON` when they apply, and `SetDisplayAutoRotationPreferences` keeps the `ORIENTATION_PREFERENCE` of the process that `GetDisplayAutoRotationPreferences` returns; `EnableNonClientDpiScaling` marks a top-level window of a per-monitor (v1) aware thread. Not written yet: the rotation lock, docked and laptop states, the rotation of the screen, the non-client rescaling the mark asks for, a DPI awareness of each window, pointer prediction, and the last errors of refused calls, which stand in until measured. |
| Feedback settings, touch hit-testing registration and transform services | Written (`win32kfull/feedback.c`, `gdi/xform.c`, `font/fontsvc.c`, from the Microsoft documentation and the GDI behaviour already measured): `SetWindowFeedbackSetting` sets or, with no data, resets a `BOOL` per `FEEDBACK_TYPE` on a window, and `GetWindowFeedbackSetting` finds it on the window or, with `GWFS_INCLUDE_ANCESTORS`, on its parent chain, returning `FALSE` without touching the data when nothing is set; `RegisterTouchHitTestingWindow` keeps the `TOUCH_HIT_TESTING_*` value of the window; `CombineTransform` combines in the kernel, refusing a translation of 2^32 or more as before, with gdi32 calling it; `PolyTextOutW` draws each `POLYTEXTW` through the text output of `ExtTextOutW` and stops at the first failure. Not written yet: the feedback and `WM_TOUCHHITTESTING` that touch and pen input would raise, gdi32 routing `PolyTextOutW` through the service once metafile and complex script handling stay in user mode, and the last errors of refused calls, which stand in until measured. |
| Window station user, caption animation, sound sentry and the switching window | Written (`win32kfull/logon.c`, `win32kbase/winsta.c`, `nonclient.c`, `spi.c`, `focus.c`, from the Microsoft documentation): `SetWindowStationUser` is refused to every process but the registered logon process, captures the logon LUID and a validated SID and keeps them on the window station, and `GetUserObjectInformation(UOI_USER_SID)` returns that SID for the window station and its desktops, nothing once it is reset; `LockWorkStation` posts `WM_LOGONNOTIFY` with `LN_LOCK_WORKSTATION` to the window on which the logon process registered its Ctrl+Alt+Del hot key, and the logon process decides whether to lock, as the documented asynchronous contract has it; `DrawAnimatedRects` accepts only `IDANI_CAPTION` with both rectangles and succeeds; `SoundSentry` reads `SPI_GETSOUNDSENTRY` and succeeds; `SPI_SETFILTERKEYS`, `SPI_SETTOGGLEKEYS`, `SPI_SETMOUSEKEYS`, `SPI_SETSTICKYKEYS`, `SPI_SETACCESSTIMEOUT`, `SPI_SETSOUNDSENTRY`, `SPI_SETHIGHCONTRAST` and `SPI_SETANIMATION` keep their settings and, with `SPIF_UPDATEINIFILE`, write them as the decimal strings of the user's `Control Panel\Accessibility` keys and the `MinAnimate` value of `WindowMetrics`, which their getters read; `GetAltTabInfo` checks `cbSize` and fails, since win32k has no application-switching window. Not written yet: the wireframe caption animation without the compositor, the sound sentry visual signal, the switch to the high contrast scheme, the legacy switching window and `InheritWindowMonitor` (what inheriting changes needs a measured run), and the last errors of refused calls, which stand in until measured. |
| Window station access of the caller | Written (`win32kbase/winsta.c`, from the Microsoft documentation of the window station rights and of the cursor functions): a process keeps the access its window station handle grants, from `SetProcessWindowStation` or from the startup window station opened for it. `SetCursorPos` and `ClipCursor` need `WINSTA_WRITEATTRIBUTES`, `GetCursorPos` and `GetClipCursor` need `WINSTA_READATTRIBUTES`, and `SetCursorPos` and `GetCursorPos` also need the calling thread on the input desktop. csrss, which has no window station, passes. Not written yet: the last errors of refused calls, which stand in until measured. |
| Desktop object addresses, the system cursor reload, pointer ids and compositor hit tests | Written as first drafts (`win32kfull/deskobj.c`, `syscursor.c`, `pointer.c`, `dwmint.c`), the shapes from the Windows 11 argument counts and the typed internals of its symbols, the behaviour to be measured: `MapDesktopObject` returns the client address of a user object's view in the desktop heap of the calling thread's desktop, mapping that heap into the process, and refuses an object without a view there; `LoadCursorsAndIcons` loads each system cursor not loaded yet, and the session's small window icon (the caption icon of a window that has none, owned by the session), through the caller's user32; `GetPointerProprietaryId` refuses every pointer id, as no pointer device exists; `ReleaseDwmHitTestWaiters` succeeds, as no thread waits on the compositor for a hit test. Not written yet: the other system icons of `LoadCursorsAndIcons`, and the last errors of refused calls, which stand in until measured. |
| Object dragging and sound requests | Written (`win32kfull/dragobj.c`, `sound.c`, from the `DragObject` and `DROPSTRUCT` shapes of `WinUser.h` and the drag loop of Wine's 16-bit user module): `DragObject` captures the mouse for the source window and shows the cursor; on each mouse message it asks the scope window and its enabled visible children under the pointer, innermost first, with `WM_QUERYDROPOBJECT`, the point in the client coordinates of the window asked. The given cursor shows over a window that accepts and the no-entry cursor elsewhere; the source gets `WM_DRAGLOOP`, the window left and the window entered get `WM_DRAGSELECT`, and the window still under the pointer gets `WM_DRAGMOVE`. Releasing the left button over a window that accepts sends it `WM_DROPOBJECT` and returns its result; otherwise the call returns 0. `MessageBeep`, `PlayEventSound`, the sound connection and mixed-mode telemetry succeed without effect. |
| Pixel formats, buffer swaps and printer documents | Written (`dce.c`, `gdi/dc.c`, `gdi/print.c`, from the Microsoft documentation and the WDDM display model): `SetPixelFormat` records the format on the window of a window DC, or on a memory DC, once, accepts the same format again and refuses another one; `DescribePixelFormat` reports no display driver formats and `SwapBuffers` no display driver swap, since WDDM ICDs and the opengl32 generic formats work in user mode; the document and page calls (`StartDoc`, `StartPage`, `EndPage`, `EndDoc`, `AbortDoc`, `ResetDC`) refuse every DC win32k has, printing going through the gdi32 EMF spooler, and `GetSpoolMessage` has no request to return. Not written yet: printer DCs of kernel and user-mode printer drivers with their spooler requests, display driver pixel formats, opengl32 recording its formats through `GdiSetPixelFormat`, and the results and last errors of refused calls, which stand in until measured. |
| Pointer devices and pointer queries | Written (`win32kfull/pointer.c`, from the Microsoft documentation and Wine): the session has no touch, pen or touchpad digitizer yet, so `GetPointerDevices` returns no device and the device queries (`GetPointerDevice`, `GetPointerDeviceProperties`, `GetPointerDeviceRects`, `GetPointerDeviceCursors`) refuse every handle; the pointer queries (`GetPointerCursorId`, `GetPointerInputTransform`, `GetRawPointerDeviceData`, `NtUserGetPointerInfoList`) and `SkipPointerFrameMessages` refuse every pointer id without a frame, and `GetPointerType` refuses an id that never had one; `RegisterPointerDeviceNotifications` records the request on the window. Mouse input over a composition visual with an input sink goes to the sink's window (`win32kfull/mousesink.c`) before any window gets it: as `WM_POINTER*` with pointer id 1 and the transform of the visual, which `GetPointerInputTransform` returns for exactly one entry, or as mouse messages when the program leaves the pointer message to `DefWindowProc` or the sink does not take pointers. A pressed button keeps the mouse on its sink until all buttons are up. Such messages skip the hooks and the mouse tracking. Not written yet: digitizer enumeration in the raw input thread and the pointer device notifications, the frame and history queries of user32 built on `NtUserGetPointerInfoList`, and the last errors of refused calls, which stand in until measured. |
| Shutdown reason removal, double-click reset, legacy hooks and the MPO entry points | Written (`blockreason.c`, `mouse.c`, `hook.c`, `dpi.c`): `ShutdownBlockReasonDestroy` reaches its own service, which frees the reason of a window of the calling thread; `ResetDblClk` forgets the last click of the calling thread so the next one is no double click; `SetWindowsHook` hooks the calling thread as `SetWindowsHookEx` does; `IsNonClientDpiScalingEnabled` reads what `EnableNonClientDpiScaling` set. The second and third multiplane overlay check and present entry points are bound to dxgkrnl, whose dispatcher still lacks their capture. Not written yet: that capture in dxgkrnl. |
| Native fences, doorbells, present queues and composition surface handles | Written (`win32kbase/dxgk/ntgdi_services.c`, bound through the D3DKMT bridge to dxgkrnl): the `NtDxgk*` services of native fences (`CreateNativeFence`, `OpenNativeFenceFromNtHandle`, `GetNativeFenceLogDetail`), doorbells (`CreateDoorbell`, `ConnectDoorbell`, `DestroyDoorbell`), hardware queue presents (`SubmitPresentToHwQueue`, `SubmitPresentBltToHwQueue`, `OutputDuplPresentToHwQueue`, `CancelPresents`), `EnumAdapters3`, `IsFeatureEnabled`, `NotifyWorkSubmission` and `RegisterVailProcess`, and `NtCreateCompositionSurfaceHandle`, each enter the bridge call that captures the argument and sends it to dxgkrnl. `win32k.sys` imports nothing from dxgkrnl: Windows 11 dxgkrnl hands its service table to win32k at run time (`DxgkGetWin32kImportTable`), and the session loader refuses a win32k image that imports a driver outside session space, so every `DXG` service is defined in win32kbase. Not written yet: the bridge requests of exclusive ownership, multiplane overlays, the output duplication present and the shared NT handles of resources, which fail with `STATUS_NOT_SUPPORTED`. |
| DirectComposition connections, channels and input sinks | Written (`win32kbase/dcomp/dcomposition.c` and `inputsink.c`, LiberNT's DirectComposition kernel moved onto the new structures, in win32kbase as on Windows 11): the compositor of the session creates the connection (`NtDCompositionCreateConnection`, `NtDCompositionDestroyConnection`); producers create channels with a section mapped in their process and the session, send command batches and commit them (`NtDCompositionCreateChannel`, `ProcessChannelBatchBuffer`, `CommitChannel`, `DestroyChannel`), and the kernel keeps their resources and hands the compositor ordered open, command and close batches. Window targets are bound to a window of the calling process and detached when it is destroyed (`W32kDCompositionWindowDestroyed`, the top-level window coming from win32kfull). `NtCreateCompositionInputSink` makes a composition object naming the windows that take a visual's input, and `NtCloseCompositionInputSink` closes it. A process's channels, targets, surfaces and connection go with it. The compositor's private exchange (`W32kDCompositionCall`: channel waits, target binding, surface publication, batch pulls, input regions) is exported for the compositor route. `win32kfull/compose.c` names the compositor process when it attaches (`W32kSetCompositor`). The compositor clock (`win32kfull/compclock.c`, from the `dcomp.h` contract, exported by `dcomp.dll`) ticks with each frame the compositor pulls: `NtDCompositionGetFrameId` returns the last frame created or presented, `GetStatistics` and `GetTargetStatistics` report a kept frame's start, target time and period at the display's refresh rate and the primary display's adapter and source, and `WaitForCompositorClock` waits for up to 32 objects, a tick or a timeout; `BoostCompositorClock` succeeds without raising the rate. Not written yet: the remaining `NtDComposition*` services (batch frame ids, synchronization objects, shared resources), a clock per display, and the time unit and frame id width of 32-bit callers, which stand in until measured. |
| Touch capability, touch input and gesture configuration | Written (`win32kfull/touch.c`, from the Microsoft documentation): `RegisterTouchWindow` and `UnregisterTouchWindow` set and clear the touch-capable state and the `TWF_` flags of a window of the calling thread through `NtUserModifyWindowTouchCapability`, refusing other threads with `ERROR_ACCESS_DENIED`; `IsTouchWindow` answers for a window of the caller's desktop and returns its flags. `SetGestureConfig` checks the reserved value, the structure size, the count (at most `GESTURECONFIGMAXCOUNT`) and that the global identifier 0 comes alone, then applies each want and block to the window's gesture flags for its lifetime; `GetGestureConfig` returns the enabled and blocked flags of each identifier asked, from the window or, with `GCF_INCLUDE_ANCESTORS`, the nearest ancestor that set them. `GetTouchInputInfo`, `GetGestureInfo` and `GetGestureExtraArgs` check their sizes and refuse every handle with `ERROR_INVALID_HANDLE`. Not written yet: a touch input source and gesture recognizer, so no touch input or gesture information handle exists, and the gesture configuration of a window that never set one is taken as every gesture enabled until it is measured. |
| Touch injection | Written (`win32kfull/touchinj.c`, from the Microsoft documentation): `InitializeTouchInjection` checks the contact count (1 to `MAX_TOUCH_COUNT`) and the feedback mode and gives the process an injection context, cancelling the contacts of an earlier one. `InjectTouchInput` captures the frame and refuses it unless every contact is a touch contact of an id below the count, unique in the frame, inside the virtual screen, with known flags, masks and documented orientation and pressure ranges, and moves through the documented hover and contact states; it refuses both timestamps at once, a timestamp ahead of the clock, a change of timestamp kind within a sequence, and gives `ERROR_NOT_READY` to a timestamp less than 1 ms (tick) or 0.1 ms (performance counter) after the last. An up away from the last update cancels every contact with `ERROR_INVALID_PARAMETER`. The primary contact is promoted to left-button mouse input tagged as touch (`IMDT_TOUCH`, the pen and touch signature in the extra information), after the frame is recorded. Not written yet: `WM_POINTER*` input, contact visualization, cancelling on a display change, releasing a promoted button when the process exits, and the last errors of refused frames the documentation does not name, which stand in until measured. Synthetic pointer devices are written in the same file: `CreateSyntheticPointerDevice` (through `CreateSyntheticPointerDevice2`) gives the calling process a touch device of up to `MAX_TOUCH_COUNT` contacts or a pen device of one, each with its own contact state; `InjectSyntheticPointerInput` (the same function as `InjectPointerInput`) checks a frame of `POINTER_TYPE_INFO` of the device's type and runs it through the touch state machine, a pen contact promoting to the left button like a touch contact; `DestroySyntheticPointerDevice` (the same function as `RemoveInjectionDevice`) cancels its contacts. A touchpad device made with `SDCO_TOUCHPAD_GESTURE_ONLY` takes only `InjectTouchpadAction`. Not written yet: the touchpad gestures of the shell, points relative to the device's monitor and physical size, and the barrel and eraser buttons. |
| Thread pointer modes, touchpad registration and child window DPI messages | Written (`win32kfull/pointer.c`, `dpi.c`, from the SDK prototypes and Wine): `EnableMouseInPointerForThread`, `RegisterTouchpadCapableThread` (`NtUserRegisterTouchPadCapable`) and `SetMaxTouchpadSensitivity` record the mode on the calling thread's queue; `RegisterTouchpadCapableWindow` marks a window of the calling thread; `EnableChildWindowDpiMessage` marks a window of the calling process and `IsChildWindowDpiMessageEnabled` reads the mark. Not written yet: what each mode changes (mouse and touchpad input as `WM_POINTER` messages, the touchpad sensitivity, `WM_DPICHANGED` for child windows), the scope of the touchpad sensitivity, and the last errors of refused calls, which stand in until measured. |
| Thread completion port and dispatch notifications | Written (`win32kfull/coremsg.c`, after the `ThreadCompletions` API test): `InitThreadCoreMessagingIocp2` gives a window of the calling thread the thread's completion port, created once and handed out protected from close; `DrainThreadCoreMessagingCompletions2` empties it for a registered window. A completion with no context goes on the list of the dispatcher record in the last slot of `TEB.Win32ClientInfo`, with `WM_DISPATCHNOTIFICATION` posted when the list was empty, or reaches the first registered window as `WM_DISPATCHNOTIFICATION` 3 (no record) or 4 (bad key); one with a context reaches it as 8 and stops the drain behind a mark packet. `GetMessage`, `PeekMessage` (window filter, pending input or a record), `GetQueueStatus` with `QS_POSTMESSAGE`, `MsgWaitForMultipleObjectsEx` (not `MWMO_WAITALL`), `WaitMessage` and a synchronous send to another thread drain the port, and the message waits wake on it. A retrieved posted `WM_DISPATCHNOTIFICATION` reaches its window procedure first and comes back with bit 31 set. `ScheduleDispatchNotification` queues a notification for a window of the calling process that the thread's next `GetMessage` or `PeekMessage` without `PM_QS_` flags dispatches after posted messages and input. Not written yet: the record of a 32-bit thread under WoW64 (such a thread drains as one without a record). |
| Window DPI point conversions | Written (`win32kfull/dpi.c`): `LogicalToPhysicalDpiPointForWindow` and `PhysicalToLogicalDpiPointForWindow` (user32 ordinals 2715 and 2716) map a point of a window as the per-monitor conversions do; their argument shapes stand in until measured. |
| Dialog control DPI behaviour and rotation preferences by process | Written (`win32kfull/dpi.c`, `win32kfull/autorot.c`, `w32kclient/userview.c`, from the Microsoft documentation): `SetDialogControlDpiChangeBehavior` changes the masked `DCDC_` flags of a window of the calling process (`ERROR_INVALID_HANDLE` for a bad window, `ERROR_ACCESS_DENIED` for another process) and publishes them in the window view, where `GetDialogControlDpiChangeBehavior` reads them in user mode; `GetDisplayAutoRotationPreferencesByProcessId` returns the orientation preference of a process of the caller's session and reports the screen as not rotated. Not written yet: the dialog rescaling the flags act on, and screen rotation. |
| Job desktop restrictions, handle grants and the restriction exemption | Written (`win32kbase/job.c`, `win32kfull/restrict.c`, from the Microsoft documentation): the kernel's job callout keeps one record per job that restricts the desktop, created when `JobObjectBasicUIRestrictions` is set and dropped when it is cleared or the job closes. A process of a job with `JOB_OBJECT_UILIMIT_HANDLES` validates only the USER handles of processes of its own job, objects without an owner and the handles granted to its job. `UserHandleGrantAccess` references the job with `JOB_OBJECT_SET_ATTRIBUTES`, refuses a job without the handle restriction, a caller in the job and a handle owned in the job, and adds or removes the handle from the job's grants. `SetProcessRestrictionExemption` sets the exemption with Developer Mode on. The other UI restrictions refuse the calls the `JOBOBJECT_BASIC_UI_RESTRICTIONS` documentation names: `JOB_OBJECT_UILIMIT_DESKTOP` `CreateDesktop` and `SwitchDesktop`, `JOB_OBJECT_UILIMIT_DISPLAYSETTINGS` `ChangeDisplaySettings`, `JOB_OBJECT_UILIMIT_READCLIPBOARD` `GetClipboardData`, `JOB_OBJECT_UILIMIT_WRITECLIPBOARD` `SetClipboardData` and `EmptyClipboard`, and `JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS` every `SystemParametersInfo` action that changes a setting. Not written yet: `JOB_OBJECT_UILIMIT_GLOBALATOMS` (an atom table of the job's own) and `JOB_OBJECT_UILIMIT_EXITWINDOWS`, a restriction set on an enclosing job, what the exemption lifts, and the last errors of refused calls, which stand in until measured. |
| DDE client impersonation | Written (`win32kfull/ddesec.c`, from the `ImpersonateDdeClientWindow` contract in `dde.h`): a server window of the calling thread impersonates the thread of the client window through `SeCreateClientSecurity` and `SeImpersonateClientEx`. A DDE message posted to a window of another process goes through user32 in Wine's model (`win32kfull/message.c`): the sender's user32 packs the global memory its `lParam` names and posts it with `NtUserPostDdeCall`, the posted message keeps the copy, and the receiver's user32 remakes the memory when the message is first retrieved, so the receiver gets handles of its own process. Not written yet: checking that the two windows hold a DDE conversation, the quality of service set by `DdeSetQualityOfService`, and the last errors, which stand in until measured. |
| Pointer input redirection targets | Written (`win32kfull/ptrtarget.c`, from the `RegisterPointerInputTarget` contract): each desktop holds one target window per pointer type (`PT_TOUCH` to `PT_TOUCHPAD`; `PT_POINTER` is refused); registering needs UI access in the process token and a window of the calling thread, and fails while another window holds the type; unregistering frees the slot, and so does destroying the window. `RegisterPointerInputTarget`, `UnregisterPointerInputTarget` and their `Ex` forms call one service. Not written yet: redirecting or observing the input itself, and the argument shape of the service, which stands in until measured. |
| Ghost windows | Written (`win32kfull/ghost.c`, from the Windows 11 public names `xxxRegisterGhostWindow`, `_GhostWindowFromHungWindow` and `_HungWindowFromGhostWindow` and the `DisableProcessWindowsGhosting` contract): `RegisterGhostWindow` pairs a top-level window of the calling thread with the hung top-level window it stands in for, unless the hung window's process turned ghosting off or either window is already paired; `GhostWindowFromHungWindow` and `HungWindowFromGhostWindow` return the partner; destroying either window drops the pair. `FrostCrashedWindow` pairs a crashed window with the frost window of the calling thread, or returns the ghost it already has. Not written yet: routing the hung window's input and activation to its ghost, drawing the frost image, and the callers allowed to register and the last errors, which stand in until measured. |
| Compositor lifecycle, composition attributes and system windows | Written (`win32kfull/compose.c`, `winattr.c`, `sysreg.c`, from the Windows 11 public names): `DwmKernelStartup` and `DwmKernelShutdown` accept only the compositor image, the shutdown detaching it. A compositor that goes leaves the last picture of `UpdateLayeredWindow` and the last frame of a flip chain with their windows, because the program does not draw them again; the next compositor shows them at once. A protected picture ends with its compositor. Every top-level window gets `WM_DWMCOMPOSITIONCHANGED` when a compositor attaches or goes; `DwmLockScreenUpdates` holds composition for one process until it releases it or exits; `SignalRedirectionStartComplete` sets the event `WaitForRedirectionStartComplete` waits on, which a detach clears; `DwmGetRemoteSessionOcclusionEvent` opens the session's occlusion event; `RegisterSessionPort` keeps the compositor's LPC port until it unregisters or exits. `SetWindowCompositionAttribute` validates the request as `GetWindowCompositionAttribute` does and keeps the accent policy, dark mode colors, corner style and backdrop type of the window, which `Get` returns. `RegisterErrorReportingDialog` marks a window, and `RegisterBSDRWindow` and `QueryBSDRWindow` keep the session's one BSDR window. Not written yet: sending the attributes the kernel does not keep to the compositor, the remote session occlusion state, messages on the session port, and the last errors, which stand in until measured. |
| Session MMCSS, telemetry and shell registrations | Written as first drafts: `EnableSessionForMMCSS` (the compositor only) and `DCompositionEnableMMCSS` (per process) record the request, which `dcomp.dll`'s `DwmEnableMMCSS` and `dwmapi.dll`'s forwarder reach; `CitSetInfo`, `DCompositionTelemetrySetApplicationId` and `DCompositionSetDebugCounter` succeed and keep nothing, as telemetry is not collected; `RegisterSiblingFrostWindow` pairs a frost window as `FrostCrashedWindow` does; `RegisterWindowArrangementCallout` and `Set`/`GetModernAppWindow` keep their window. Not written yet: MMCSS thread scheduling, and what the arrangement callout and the modern app partner change. |
| Pointer device queries and remote redraw | Written as first drafts (`win32kfull/pointer.c`, `remote.c`): the pointer device queries fail as for an unknown device and the pointer-id requests as for an unknown pointer, since no pointer device exists yet; `RemoteRedrawRectangle` and `RemoteRedrawScreen` (the trusted caller only) redraw the input desktop. Their 32-bit callers, with `NotifyProcessCreate`, `Set`/`QueryInformationThread`, `CtxDisplayIOCtl`, `GetWOWClass`, `HardErrorControl`, `RemoteConnect` and `RemoteStopScreenUpdates`, are refused, as the Windows 11 WoW64 layer refuses them. `NotifyProcessCreate` records the creator's foreground right when the process is created. |
| Composition input sinks, tracked workloads and resource pinning | `win32kbase/dcomp/inputsink.c` adds the implicit sink, the sink and implicit-flag queries and sink duplication, all in `win32kbase.sys` as in Windows 11. The tracked workload and `Pin`/`UnpinResources` services follow the WDK `D3DKMT_*` layouts through the dxgkrnl bridge: creation checks that every context is the caller's, on one device, on a node whose driver reports `SupportTrackedWorkload`, and fails with `STATUS_NOT_SUPPORTED` because workload objects are not written yet; pinning checks the device, every resource and the paging queue, and returns the queue's committed fence, without pinning (a `FIXME`). |
| Per-DPI metrics, process and queue switches | `NtUserScaleSystemMetricForDPIWithoutCache` computes the metric for the DPI asked from the current settings and displays (`W32kGetSystemMetricForDpi` in `win32kbase.sys`; the fixed-size metrics are not scaled yet, a `FIXME`), and `EnsureDpiDepSysMetCacheForPlateau` succeeds because nothing is cached. Window filtering, the UIAccess z-order (refused without the token's `TokenUIAccess`), the two mouse-in-pointer promotions, forced numpad translation, the per-window IME level, the per-thread message pump hook count, queue attach waits and queue merge settings are kept on the process, window or queue; what each changes is marked where it is not written. |
| Rotation lock, display names and the raw input thread | `SetAutoRotation` writes the `Enable` value of the `AutoRotation` key, which `GetAutoRotationState` now reads for `AR_DISABLED`. `NtUserGetHDevName` (in `win32kbase.sys`, as in Windows 11) gives the `\\.\DISPLAYn` name of the monitor that uses an HDEV. `WakeRITForShutdown` makes the raw input thread close its devices and open no new one. |
| Clipboard memory handles, menu drag targets and integrity checks | `ConvertMemHandle` keeps a copy of a process's data under a clip data user handle and `CreateLocalMemHandle` copies it back, reporting the size it needs (`win32kfull/clipdata.c`). `MNDragOver` reports the menu, item and owner window under a point of an `MNS_DRAGDROP` menu (`win32kfull/menudrag.c`; no drag highlight yet). `CheckAccessForIntegrityLevel` applies the UIPI rule: equal or lower integrity, or UIAccess. |
| Remote sessions and power requests | The session's server marks the session connected, disconnected or reconnected; screen updates stop while it is disconnected and the screen is drawn again on reconnect. The kernel's power event callout queues a request in the session (`win32kbase/power.c`) and signals the power request event csrss gave `NtUserInitialize`; the power thread of `winsrv.dll` calls `UserPowerCalloutWorker`, which handles each request: a system time change sends `WM_TIMECHANGE` to the top-level windows of the input desktop. The session records passthrough mode and a prepared or running shadow; the shadow display itself, the console shadow channels and thinwire statistics are not written. |
| Window stations, sink identity and the OneCore transform | `CreateWindowStationEx` creates a window station like `CreateWindowStation`; the arguments it adds are not read yet. Each composition input sink gets a locally unique identifier when it is created, which `NtQueryCompositionInputSinkLuid` returns; its view identifier is 0 until views exist. The OneCore transform mode is a session switch only the trusted computing base may set. |
| Foreground variants, IME ownership and thread switches | The application and brokered forms of `SetForegroundWindow` apply its rules. The IME window of a thread is owned by the top-level window of the focus it serves. A thread of the caller's process can be marked input-blocked; the TSF event state, the language pack entry points and the rotation delay hint window are kept. The immersive application manager key is handed out once per session, and a thread that presents it is granted IAM access. `SBGetParms` answers from the window's own scroll info. `LW_LoadFonts` loads the system fonts once the font host has started. |
| Desktop watermark | The session keeps one watermark string of at most 127 characters, as the Windows 11 session data does; `PaintDesktop` draws it at the bottom right of the work area of the monitor it paints, over the wallpaper. |
| Channel waits, releases and completion events | `NtDCompositionWaitForChannel` waits until the compositor has returned a commit of the channel. `NtDCompositionReleaseAllResources` releases every resource the channel names; the compositor learns it at the next commit. A commit completion event is set each time a commit of the channel comes back. |
| Hot keys | Written (`win32kfull/hotkey.c`, from the `RegisterHotKey`, `WM_HOTKEY`, `WM_SETHOTKEY` and `WM_GETHOTKEY` documentation, the hot key matching of Wine's server and the Windows 11 public names `DWP_SetHotKey`, `DestroyWindowsHotKeys` and `xxxReportWindowHotKey`): one session list holds the keys of `RegisterHotKey` and the window keys of `WM_SETHOTKEY`. A key press, after the low-level keyboard hooks and with the Alt, Ctrl, Shift and Windows keys down at that moment, that matches a registered key exactly is taken from the focus window and posted as `WM_HOTKEY` (wParam the id, lParam the modifiers and the key) to the key's window or, without one, to its thread, with `QS_HOTKEY`; a repeat of a `MOD_NOREPEAT` key is taken without a message. The system keeps the Windows key alone, Ctrl+Esc, Win+Space and Win+Shift+Space for itself (`W32kIsSystemHotKey`): registering one fails with `ERROR_HOTKEY_ALREADY_REGISTERED`. A press that matches a window key posts `WM_SYSCOMMAND` `SC_HOTKEY` with the window as lParam. Either way the receiving thread counts as the last input receiver, so it may set the foreground window. `WM_SETHOTKEY` refuses child windows (0) and Esc, Space, Tab and `VK_PACKET` (-1), replaces the window's key, removes it for 0 and returns 2 when another window has the same key; window keys go with their window. The window and each of its owners record the window activated last among them for `GetLastActivePopup`, which answers with the window itself for an owned window. Not written yet: `RIDEV_NOHOTKEYS`, matching `HOTKEYF_EXT`, and the order of a registered key and a window key on the same press. |
| IME hotkeys and the status window setting | Written (`win32kfull/imehotkey.c`, from `imm.h` and the Windows 11 public helper names `GetImeHotKey`, `SetImeHotKey`, `FindImeHotKeyByID`, `FindImeHotKeyByKey` and `gfIMEShowStatus`): one hotkey list per session holds the ID, modifiers, virtual key and, for the direct-switch IDs only, the layout; `SetImeHotKey` checks the ID against the `imm.h` ranges, refuses a key that another ID already holds and adds, replaces or removes the entry; `GetImeHotKey` reads it back; `GetIMEShowStatus` and `BroadcastImeShowStatusChange` read and set whether IME status windows are shown; `NotifyIMEStatus` checks its window. `ImmGetHotKey` and `ImmSetHotKey` call them. The list starts from the user's `Control Panel\Input Method\Hot Keys` and is read again when the user's settings are. A hotkey with Alt, Ctrl or Shift names the sides that count, two hotkeys share a key when they belong to the keyboard layouts of different languages, and removing one that is not set fails with `ERROR_FILE_NOT_FOUND`. Not written yet: the keyboard path handing hotkeys to the IME, the broadcast to the default IME windows, the open status passed to the keyboard layer, the status setting read from the user's settings. |
| Window actions, intercept windows and the move-size loop entry | Written (`win32kfull/winaction.c`, from the SDK 28000 `WinUser.h`): `ApplyWindowAction` checks the kinds, modifiers, placement state and size of the action and applies it to a top-level window of the calling process: the placement state, the normal rectangle, the position and size, a move to the nearest monitor of a point or a fit into the work area, the z-order (`WAM_INSERT_AFTER_NO_OWNER`), activation (`WAM_ACTIVATE_NO_ZORDER`) and visibility through one `SetWindowPos`. `ConvertToInterceptWindow` and `IsInterceptWindow` set and read the intercept mark; `RegisterCloakedNotification` records the request on the window; `EnterMoveSizeLoop` starts the move or size loop with `WM_SYSCOMMAND` (`SC_MOVE` with `HTCAPTION`, or `SC_SIZE` with the `WMSZ_` edge the `MSO_` value equals) on a top-level window of the calling thread. Not written yet: actions sent to intercept windows as `WM_INTERCEPTED_WINDOW_ACTION`, `WM_CLOAKED_STATE_CHANGED`, the arranged state, DPI, work-area and display-change modifiers, invisible resize borders, maximizing without activation, and the argument shapes and last errors, which stand in until measured. |
| Menus and accelerators | Written in part (`win32kfull/menu.c`, from Wine's `win32u` menus): a menu is a process-owned USER object with its items (type, state, id, submenu, check bitmaps, text, data, item bitmap) and its menu info; the item count and menu info are published in the desktop heap so user32 answers `GetMenuItemCount` and `GetMenuInfo` without a call. `ThunkedMenuItemInfo` inserts, changes and reads items (the text in either character set), checks radio items and reads the state, id, submenu and default item; loops in the submenu tree are refused. `SetMenu` and window creation attach a menu bar to a top-level window, `DestroyWindow` destroys its menu and system menu, and `GetSystemMenu` builds the system menu from user32's `SYSMENU` resource with the Windows 11 item bitmaps and `SC_CLOSE` as default. Accelerator tables are process-owned USER objects; `TranslateAccelerator` sends `WM_INITMENU`, `WM_INITMENUPOPUP` and `WM_COMMAND` or `WM_SYSCOMMAND` by the rules of the menu item the command names. The menu bar is sized and drawn in the kernel (text, bitmaps, the magic `HBMMENU_*` items, owner-drawn items through `WM_MEASUREITEM` and `WM_DRAWITEM`, flat menus, right-justified items), and `DrawMenuBarTemp` draws it into any DC; items are copied before each call out to user32, which can change the menu. Popup menus are `#32768` windows the kernel creates and paints (`NtUserMessageCall` with the popup menu procedure); `TrackPopupMenuEx`, a click on the menu bar or system menu, and Alt, F10 and the menu keys run the menu loop in the kernel: per-thread menu state (EndMenu ends the calling thread's menu), the `GUI_INMENUMODE` capture with screen coordinates, `WM_ENTERIDLE`, `MSGF_MENU` message filters, mnemonics and `WM_MENUCHAR`, `WM_NEXTMENU`, scrolling popups, multi-column popups, `WM_INITMENU`, `WM_INITMENUPOPUP`, `WM_UNINITMENUPOPUP`, `WM_MENUSELECT`, `WM_MENUCOMMAND` and `WM_HELP`. `HiliteMenuItem` sets or clears the item's highlight state whether the menu is shown or not, as Windows does; `GetMenuBarInfo` gives the bar rectangle from the window frame. The default window procedure starts the menus from `WM_NCLBUTTONDOWN`, `WM_SYSCOMMAND`, the system keys, `WM_CONTEXTMENU` on the caption and the taskbar's system-menu message, and `WM_CANCELMODE` ends them. A pop-up of `TrackPopupMenuEx` given `TPMPARAMS` is placed by the `CalculatePopupWindowPosition` rules, outside `rcExclude`. The menu fonts come from the `lfMenuFont` of the session's non-client metrics, a bold one for the default item, and are made again with the character size they measure once `SPI_SETNONCLIENTMETRICS` changes it. A popup menu with `MNS_AUTODISMISS` ends once the pointer has stayed outside the menus for 10 seconds. Not written yet: the system menu of another process's window, and the `MNS_DRAGDROP` and `MNS_MODELESS` styles. |
| Non-client area | Written (`win32kfull/nonclient.c`, from Wine's `win32u` default window procedure): `WM_NCCALCSIZE` takes off the frame, the menu bar, the client edge and the scroll bars; `WM_NCHITTEST` finds the sizing borders, caption buttons, system menu, menu bar and scroll bars; `WM_NCPAINT` and `WM_NCACTIVATE` draw the frame, edges, caption (gradient when enabled), icon, caption buttons with the Marlett glyphs, menu bar and size box; `WM_SETICON` and `WM_GETICON` keep the window icons; `DrawCaptionTemp` and `GetTitleBarInfo` are written. Text goes through user32's `DrawText` callback, the default icon through its `LoadImage` callback, and the menu-bar buttons of an MDI child through its non-client button callback. The standard scroll bars are drawn with them (see Scroll bars). A window given a big icon and no small one gets a small copy the system makes through user32's `CopyImage` at the small icon size; `WM_GETICON` returns it for `ICON_SMALL2` and the caption draws it, and it is destroyed when either icon changes and with the window. A class registered with `hIcon` and no `hIconSm` gets the same copy: `GetClassInfoEx` and `GCLP_HICONSM` report it until a small icon is set, setting either class icon destroys it, and it is made again from the class icon when no small icon is left. The built-in control classes take the system arrow cursor, the edit class the I-beam. A class registered under an activation context version prefix answers `GetClassName` with its base name. `SetClassLongPtr` with `GCLP_MENUNAME` swaps the class menu names with the client copies user32 hands over, which user32 then frees, and returns 0. `UnregisterClass` deletes the class background brush, which the documentation leaves to the system; a system colour index is not a brush. Not written yet: remaking the copies when the small icon size changes. |
| Scroll bars and scrolling | Written (`win32kfull/scroll.c` and `win32kfull/scrollwnd.c`, from Wine's `win32u` scroll bars and window scrolling): the state of the standard bars of a window (range, position, page, enable flags, painted flag) lives in the desktop heap behind the window view, and that of a `ScrollBar` control in its window extra bytes, which no program reaches once the control runs, so user32 answers `GetScrollInfo`, `GetScrollPos` and `GetScrollRange` without a call; the thumb value of a drag is published there for `SIF_TRACKPOS`. `SetScrollInfo` checks the structure, clamps page and position, shows, hides or disables the bar by the `SIF_DISABLENOSCROLL` rules and refreshes it; a control gets `SBM_SETSCROLLINFO` through its own window procedure. `ShowScrollBar`, `EnableScrollBar` and `GetScrollBarInfo` (with the accessibility states) are written. The control procedure runs in the kernel through `NtUserMessageCall` (`SBM_*`, keys, focus caret, size grip and size box); user32 draws the bars through its scroll bar callback. Mouse tracking of standard bars (`SC_HSCROLL`, `SC_VSCROLL`) and controls runs in the kernel with per-thread tracking state, the `MSGF_SCROLLBAR` filter, `WM_SYSTIMER` 0 auto-repeat (200 ms, then 50 ms), hover drawing through `TrackMouseEvent` and the `WM_HSCROLL`/`WM_VSCROLL` notifications. `ScrollDC` moves the pixels inside the visible and clipping regions and returns the uncovered area; `ScrollWindowEx` scrolls the client area, its update region and, with `SW_SCROLLCHILDREN`, the children, and invalidates and erases by its flags. A position change raises `EVENT_OBJECT_VALUECHANGE` for the bar's object. Under the theme's scroll metrics (`SPI_SETLNTSCROLLMETRICS`) a bar without arrows gives its whole length to the track and the thumb is no shorter than the theme's minimum, scaled to the window's DPI. The bars of a `WS_EX_LAYOUTRTL` window lie in its mirrored window coordinates, which its window DC draws and the tracking loop reads, and `ScrollWindowEx` scrolls such a window in its mirrored client coordinates. Not written yet: `SW_SMOOTHSCROLL` and per-window DPI for the minimum thumb. |

Phases, each ending in a boot:

1. Session start: winsrv connects, winlogon creates `WinSta0` and its desktops.
2. Display: `cdd.dll` enabled on the BasicDisplay adapter, desktop background
   painted.
3. Windows and messages: classes, windows, queues, `SendMessage`/`PostMessage`,
   painting, the desktop window.
4. Input: raw input threads on the keyboard and mouse interfaces, focus and
   activation.
5. GDI client and fonts; the controls; then the shell.
