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
| `win32k.sys` | kernel, session | Entry the session manager loads. Owns the system service table (index 1) and registers it, establishes the Win32 callouts, and exports the GDI driver interface (`Eng*`, `*OBJ_*`) that display, font and printer drivers link against. Holds no subsystem state. |
| `win32kbase.sys` | kernel, session | Base services every other part needs: session state, the process, thread, job and object callouts, the USER and GDI handle managers, window stations, desktops and desktop heaps, input (raw input manager threads, the input queues' sources), the display device list, the GDI driver loader, PDEVs and the engine core (`Eng*` memory, semaphores, surfaces, palettes, clipping, `EngBitBlt`), the binding to `dxgkrnl.sys`, power. |
| `win32kfull.sys` | kernel, session | The window manager (classes, windows, z-order, activation, focus, message queues, hooks, timers, menus, painting) and GDI (DCs, brushes, pens, regions, fonts, and the drawing half of the engine: `EngTextOut`, the path and line calls, stretching, alpha, gradients and the software pointer). |
| `cdd.dll` | kernel, session | Canonical Display Driver: the only GDI display driver of a WDDM adapter. GDI draws into its surfaces; it presents through `dxgkrnl.sys`. |
| `discdd.dll` | kernel, session | Memory display of a session that does not own the console display. |
| `win32u.dll` | user | One system-call stub per service. Every user-mode caller of the kernel side goes through it; nothing else holds a copy of the stubs. |
| `user32.dll` | user | Windowing client: window procedures, the client side of messages, the built-in control classes, the kernel callbacks (`PEB.KernelCallbackTable`). |
| `gdi32.dll` | user | Thin export surface. Everything forwards to `gdi32full.dll`, except `D3DKMT*`, which forwards to the `NtGdiDdDDI*` stubs of `win32u.dll`. |
| `gdi32full.dll` | user | GDI client: DC attribute caching, metafiles, the client half of fonts and bitmaps. |
| `imm32.dll` | user | Input method client. |
| `winsrv.dll` | user, csrss | `UserServerDllInitialization`: connects csrss to the session's win32k, starts the session's system threads, carries shutdown and hard errors. |

### Load and start order

1. The session manager creates the session and loads
   `\SystemRoot\System32\win32k.sys` with
   `NtSetSystemInformation(SystemExtendServiceTableInformation)`. The kernel
   maps it in session space and enters `DriverEntry`. Its imports bring in
   `win32kbase.sys` and `win32kfull.sys`, and `dxgkrnl.sys` for the services
   that live there.
2. `DriverEntry` initializes the base, then the full driver, then calls
   `KeAddSystemServiceTable` for table 1 and `PsEstablishWin32Callouts`.
3. The session manager starts csrss with
   `ServerDll=winsrv:UserServerDllInitialization,3`. winsrv calls
   `NtUserInitialize`, which opens the display devices, loads their display
   drivers and creates the primary surfaces, then starts the raw input and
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
numbers are `0x1000` plus the index in this list. Windows renumbers them every
release and no contract fixes them, so the list is kept in name order.

A `STUB` service returns what a failed call of its kind returns: `0` with
`ERROR_CALL_NOT_IMPLEMENTED` as the thread's last error for the `NtUser*` and
`NtGdi*` calls, `STATUS_NOT_IMPLEMENTED` for the NTSTATUS families
(`NtGdiDdDDI*`, `NtDxgk*`, `NtDComposition*`, `NtMIT*`, `NtRIM*`, the
composition and token-manager calls).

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

### Handles

- USER handles: low 16 bits index the session's handle table, high 16 bits
  are the entry's reuse count. A handle stays invalid once its object is
  destroyed until the slot's count wraps.
- GDI handles: low 16 bits index the table, bits 16 to 22 carry the object
  type, bit 23 marks a stock object, the high byte the reuse count. The type
  bits are what `GetObjectType` reads.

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
session 0 never owns the console.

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
  Windows-run `user32/tests/msg.c`.
- DC cache: window DCs come from a cache owned by the window manager. Each
  entry records the window and the thread that owns it, and is released when
  either goes away. The visible region comes from the window tree
  (`WS_CLIPCHILDREN`, `WS_CLIPSIBLINGS`, the windows above).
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
- Redirection surfaces do not exist yet: DCs draw on the primary surface and
  are clipped by the top-level windows above them (a `FIXME` in `dce.c`).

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
- `AddFontMemResourceEx` copies the font bytes to the host in the request
  that adds them; the host keeps them under a memory font id until
  `RemoveFontMemResourceEx` and the last realized font of them are gone, and
  the engine's faces carry that id in place of a file. The handle is the id.
  Not written yet: memory fonts private to their process and removed when it
  exits.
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

## Evidence

| Fact | Source |
|---|---|
| The service names (1482) | `__win32kstub_*` symbols of the WDK `km/x64/win32k.lib` 10.0.26100, read with `llvm-nm`. |
| No `NtUserCall*Param`/`NtUserCallHwnd*` multiplexers | Same list: only `NtUserCallMsgFilter` and `NtUserCallNextHookEx` exist. |
| The GDI driver interface exported by `win32k.sys` | `Eng*`, `*OBJ_*`, `HT_*`, `CddEng*`, `Dx*` symbols of the same library. |
| `user32`, `gdi32`, `imm32` export names | SDK 10.0.26100 x64 import libraries, `llvm-nm`. |
| x86 argument bytes of those exports | SDK 10.0.26100 x86 import libraries, `llvm-nm` (stdcall decoration). |
| Service argument counts | Wine `dlls/win32u/win32u.spec` (user-mode shapes), `dxgkrnl.spec` for the `DXG` ones, and the prototypes of the LiberNT callers for the rest. `win32u.spec` is generated from `w32ksvc.h`. |
| One copy of `win32k`, `win32kbase` and `win32kfull` per session | The loader places a session image's `win32k*` imports in the importer's session (`mm.session_import_in_session` host test). |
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
| `D3DKMT*` / `NtGdiDdDDI*` | Bound to `dxgkrnl.sys` for the 165 it exports; the other 66 are `STUB`. |
| Session, process and thread callouts | Written. |
| USER and GDI handle managers | Written; no host tests yet. |
| Window stations, desktops | Written; both sessions boot to `WinSta0` and its desktops (phase 1). `BuildNameList` lists the window stations of the session directory and the desktops of a window station the caller may enumerate (`WINSTA_ENUMERATE`, `DESKTOP_ENUMERATE`), as Wine's name list; `GetUserObjectInformation` answers `UOI_FLAGS` (handle inheritance, `WSF_VISIBLE` for the interactive window station, `DF_ALLOWOTHERACCOUNTHOOK`), `UOI_NAME`, `UOI_TYPE`, `UOI_HEAPSIZE` and `UOI_IO`, and `SetUserObjectInformation` sets the inheritance and desktop flags. Not written yet: `UOI_USER_SID`, `UOI_TIMERPROC_EXCEPTION_SUPPRESSION` and setting `WSF_VISIBLE`. |
| GDI handle table in user mode | Mapped read-only into every GUI process as `PEB.GdiSharedHandleTable`. |
| Display | `cdd.dll` enabled on the BasicDisplay adapter at boot; drawing reaches the screen (phase 2). |
| GDI engine | Engine core in `win32kbase`, drawing calls in `win32kfull`. |
| Logon and services process registration | Written. |
| Window manager | Classes, windows, positions, queues and messages, painting and the DC cache written (phase 3). `NtUserBuildHwndList` gives the window lists of `EnumWindows`, `EnumThreadWindows`, `EnumDesktopWindows`, `EnumChildWindows` (z-order preorder) and `GetDlgItem`; `EnableWindow` sends `WM_CANCELMODE`, takes the focus from the window it disables and sends `WM_ENABLE`. `WindowFromPoint` lists the windows under the point the deepest child first and skips the ones answering `HTTRANSPARENT` (only windows of the calling thread are asked); `ChildWindowFromPointEx` and `RealChildWindowFromPoint` (which looks behind a group box) are written. `SetWindowRgn` keeps the region in left-to-right window coordinates, clips the window's DCs and its hit test with it, and `GetWindowRgnEx` returns it; `SetParent` hides the window, relinks it on top of its new parent at the same client position and shows it again. `SetLayeredWindowAttributes` and `GetLayeredWindowAttributes` (cleared with `WS_EX_LAYERED`), the help context ids, `SetWindowDisplayAffinity` with the checks Windows makes, `FlashWindowEx` on the caption, `LockWindowUpdate`, `DragDetect`, `TrackMouseEvent` (hover and leave through the `0xFFFA` system timer), `AlterWindowStyle`, `BuildPropList`, `SetWindowFNID`, `QueryWindow`, `SetClassWord` and the process default layout are written. Not written yet: the cross-thread input join of a reparented child, hung-window detection, `WindowFromPhysicalPoint`, layered blending, the display affinity in the compositor and the accumulated update region of `LockWindowUpdate`. |
| Controls | The Wine dialog manager runs on `NtUserSetDialogPointer`, which keeps each dialog's state pointer on its window; `MessageBox` shows its dialog from the modal loop once the queue is empty, as on Windows 11. Dialog procedures are called as they were set, without the thunks for the other character set. |
| Fonts | Engine, host, the font services and text output written; memory fonts and the logon load are not. |
| Drawing and bitmaps | `PatBlt`, `BitBlt`, `StretchBlt`, `StretchDIBits`, `AlphaBlend`, DIB sections, compatible bitmaps, `CreateBitmap`, `Get`/`SetBitmapBits`, the DIB transfers (`GetDIBits`, `SetDIBits`, `SetDIBitsToDevice`, `CreateDIBitmap` with `CBM_CREATDIB`), RLE4/RLE8 sources for bitmaps, `GetPixel`, `SetPixel`, `SetDIBitsToDevice` from RLE sources, `MaskBlt`, `TransparentBlt`, `GradientFill`, `PlgBlt` and the bitmap dimension written; the default bitmap is stock object 21 as on Windows 11. Dithered gradients at 16 and 8 bpp and the RLE runs of `StretchDIBits` are not. |
| Lines, shapes and paths | Written (`win32kfull/gdi/path.c`, from Wine's `win32u` paths, and `win32kfull/gdi/shapes.c`): a DC keeps one path in device coordinates, saved and restored with the DC. `BeginPath`, `EndPath`, `AbortPath`, `CloseFigure`, `GetPath`, `FlattenPath`, `WidenPath`, `PathToRegion` and `SelectClipPath` work on it. `MoveTo`, `LineTo`, the `PolyPolyDraw` functions, `PolyDraw`, `Rectangle`, `RoundRect`, `Ellipse`, `Arc`, `ArcTo`, `Chord`, `Pie` and `AngleArc` add to the open path, or build a path that is flattened and painted: the fill goes to `DrvFillPath` or `EngFillPath` with the DC brush, a cosmetic or one-pixel pen strokes through `DrvStrokePath` or `EngStrokePath`, and a wider geometric pen is widened (caps, joins, miter limit) and filled. `PS_INSIDEFRAME` insets closed shapes and arcs. Polygon regions are built from scanline crossings in `win32kbase/region.c`; `FillRgn`, `FrameRgn` and `InvertRgn` paint regions, `ExtFloodFill` fills on surfaces with CPU-visible bits, and the DC keeps its bounds rectangle (`Get`/`SetBoundsRect`), brush origin and miter limit. Not written yet: styled cosmetic pens (drawn solid) and the hatched and pattern brushes of geometric pens. |
| Palettes | Logical palettes, `SelectPalette`, the DIB color table services and the halftone palette written; realization against a palette-managed device is not (no WDDM display runs at 8 bpp). |
| Coordinate spaces | Mapping modes, the `GM_ADVANCED` world transform (`SetWorldTransform`, `ModifyWorldTransform`, `GetTransform`) and `NtGdiTransformPoints` written, with the Windows 11 modes (0 device to logical, 1 logical to device, 2 logical to device in 28.4 fixed point) and its 28.4 rounding and wrap; gdi32 returns early for an identity mapping. `MM_ISOTROPIC` re-fits the viewport extent on every change and derives the y scale from the rounded x extent, as Windows 11 does; `SetLayout` with `LAYOUT_RTL` mirrors points and blits. Its window origin argument and the pixel aspect ratio in the isotropic y scale are not. |
| Device contexts | Display, memory and information DCs from `NtGdiOpenDCW` (types 0, 1 and 2 for the unnamed display; a named display opens a display DC whatever the type, as on Windows 11) and `CreateIC`; the display size in millimetres follows the resolution and the logical DPI. Printer DCs are not. |
| Display DCs | `NtGdiOpenDCW` opens `DISPLAY` and `\\.\DISPLAYn` DCs; printer and information DCs are not written. |
| Cursors and icons | Cursor objects, the `LR_SHARED` cache, `SetCursorIconData`, `GetIconInfo`, `DestroyCursor` and `DrawIconEx` written (`win32kfull/cursor.c`). The session's system cursors are loaded once through the `LoadImage` callback and owned by no process; each input queue (`win32kbase/input.c`) holds its cursor and show count, starting with the wait cursor, and `SetCursor`, `GetCursor`, `ShowCursor`, `GetCursorInfo` and `GetCursorPos` are written (`win32kfull/syscursor.c`). Drawing the pointer, moving it and the queue that owns it come with input. |
| Input | Focus, activation, foreground and capture written (`win32kfull/focus.c`): each input queue (`win32kbase/input.c`) holds its active, focus and capture windows, the session holds the foreground queue, and `SetFocus`, `SetActiveWindow`, `SetForegroundWindow`, `GetForegroundWindow`, `SetCapture`, `ReleaseCapture`, `GetGUIThreadInfo` and `GetThreadState` are written, with hiding and destroying a window moving activation and focus on. The foreground right comes from owning the foreground window, from the console host (`ConsoleControl(ConsoleSetForeground)`, sent by conhost on every client attach and focus change) and from the process that started the caller, used up by the first activation. Keyboard input written (`win32kfull/keyboard.c`): `SendInput` turns keyboard events into key messages in the foreground input queue for its focus window (the active window gets them as system keys when nothing has the focus), with the Windows 11 rules for the system keys, the context, previous-state and extended bits and `VK_PACKET`; each input queue keeps the key state of its messages, updated when a thread removes one, and the session keeps the async key state; `GetKeyState`, `GetAsyncKeyState`, `GetKeyboardState`, `SetKeyboardState` and `TranslateMessage` of `VK_PACKET` are written. Keyboard layouts written (`win32kbase/kbdlayout.c`): user32 opens the layout file named in the registry and passes it with the offset of its `KBDTABLES` to `NtUserLoadKeyboardLayoutEx`, which copies the image into pool, relocates it and checks every table pointer before use; the session keeps the loaded layouts and its default layout, each thread its active layout and dead-key state; `ToUnicodeEx`, `MapVirtualKeyEx`, `VkKeyScanEx`, `GetKeyNameText`, `ActivateKeyboardLayout`, `UnloadKeyboardLayout`, `GetKeyboardLayout(List/Name)` and `TranslateMessage` (`WM_CHAR`, `WM_DEADCHAR` and their system forms) work from those tables. Mouse input written: the session keeps the pointer position and its clip rectangle (`win32kbase/input.c`, `SetCursorPos`, `ClipCursor`, `GetClipCursor`, `GetCursorPos`, `GetMessagePos`), and `SendInput` mouse events (`win32kfull/mouse.c`) move the pointer and post moves, buttons and wheels to the capture window of the foreground queue or to the window under the pointer, in one ordered stream with the keyboard messages, a move merging into a pending move. The receiving thread translates a mouse message when it retrieves it: `WM_NCHITTEST`, the client or nonclient message, double clicks (`CS_DBLCLKS` for the client area), `WM_MOUSEACTIVATE` and click activation, then `WM_SETCURSOR`; removing a button message updates the button keys of the queue. Not written yet: 32-bit layout files for WoW64 processes, AltGr injection, Alt with the number pad, `WM_INPUTLANGCHANGE`, pointer speed and acceleration for relative moves, `HTTRANSPARENT` passing a click to the window below, `TrackMouseEvent`, `WindowFromPoint`, HID devices other than keyboards and mice in raw input (their preparsed data and `RIM_TYPEHID` input), the Pause key's `E1` sequences, and the `WH_SHELL`, `WH_FOREGROUNDIDLE` and `WH_DEBUG` hooks. Raw input is written (`win32kfull/rawinput.c`, `win32kfull/rit.c`): csrss starts the raw input thread through `NtUserCreateSystemThreads` once the session is up; the thread follows the keyboard and mouse interfaces through Plug and Play, opens each one, gives it a device handle named by its interface path in `\\?\` form and turns every record it reads into the same keyboard or mouse event `SendInput` makes, on the input desktop. Each process keeps its registrations sorted by usage page and usage; an event produces a `WM_INPUT` for the foreground process (its target window, else the focus window) and an input-sink one for every other process that asked for it, posted in the input stream ahead of the legacy messages of the event, which `RIDEV_NOLEGACY` suppresses. A keyboard event reaches the low-level keyboard hooks of every process except the one receiving its raw input; a mouse event's raw input is posted before the low-level mouse hooks run and a blocking hook drops only the legacy messages. A `WM_INPUT` handle stays valid until its thread retrieves another message; `GetRawInputBuffer` takes the pending ones out of the queue. `RIDEV_DEVNOTIFY` posts `WM_INPUT_DEVICE_CHANGE` for every device present at registration and for every arrival and removal. Moving the foreground between input queues is written: `SetForegroundWindow` makes the new queue the foreground queue at once and queues an activation event to the thread of the new window and a deactivation event to the thread of the old active window (done in place when the caller owns that queue); each thread runs its event the next time it reads messages, so the queue losing the foreground is left with no active or focus window. `AttachThreadInput` is written (`win32kfull/attach.c`): every call adds or removes one ordered pair of threads, and the threads joined by pairs share one input queue. On a join the foreground queue keeps its state, and the threads of the other queue move into it with their input messages; on a detach, or when a thread ends, each group of threads still joined gets a queue of its own, the group that owns the active window keeping the old one and the others taking their focus and capture windows with them. An input queue counts its threads and the callers that hold it across a callout, so a queue a thread left while it was translating input or moving focus is freed only once that caller lets it go. A thread that is being ended leaves every message wait (`GetMessage`, `WaitMessage`, `SendMessage`) for user mode, where it ends. Hooks are written for registration and the low-level hooks (`win32kfull/hook.c`): `SetWindowsHookEx` checks the hook type, procedure, module and thread the way Windows 11 does and keeps each hook in the chain of its type, newest first, thread hooks before the global hooks of the desktop; `UnhookWindowsHookEx` and the end of the owning or hooked thread take a hook out, a hook being called staying linked until its call returns. `SendInput` calls the `WH_KEYBOARD_LL` and `WH_MOUSE_LL` chain before an event changes any state: a nonzero result drops the event, and a hook of another thread runs on that thread as a sent request that its owner answers while it reads messages; one that does not answer in time is removed and the event goes to the next hook. `CallNextHookEx` calls the next hook of the chain being run by the thread with the data it is given. The other hooks run on the thread they watch: `WH_CBT` before a window is created (the hook may change its position and size), destroyed, activated, focused, minimized, maximized or restored, a nonzero result refusing it; `WH_GETMESSAGE` on every message `GetMessage` and `PeekMessage` return, which the hook may change; `WH_CALLWNDPROC` and `WH_CALLWNDPROCRET` around the window procedure of every sent message (a sent message is then dispatched by the kernel, not by user32), with a `wParam` of 1 for a message from another thread; `WH_KEYBOARD` and `WH_MOUSE` when a thread reads a key or mouse message, a nonzero result discarding it; `WH_SYSMSGFILTER` then `WH_MSGFILTER` from `CallMsgFilter`. A hook set for a thread that ends is taken out of its chain but its handle stays valid until its owner ends. WinEvent hooks are written (`win32kfull/winevent.c`, from Wine's `win32u` and server hooks): `SetWinEventHook` checks the module, range, procedure and thread as Windows 11 does and keeps the hook on the desktop of its thread, newest first; `UnhookWinEvent` and the end of the owning thread take it out. `NotifyWinEvent`, and the kernel where Windows raises the event (window creation and destruction, show, hide, location and name changes, focus, foreground, capture, enabling, minimizing and scroll bar values), runs every hook whose range, process, thread and skip flags match: an in-context hook on the notifying thread through user32's callback (the module is loaded in a process other than the hook's), an out-of-context one queued to the hook's thread, which runs it the next time it reads messages. Not written yet: `IsWinEventHookInstalled` from shared state, the remaining event sources (menus, move and size, dialogs, carets, the cursor), and the deferral of events raised where the kernel cannot call out. |
| Caret | Written (`win32kfull/caret.c`): each input queue keeps one caret (its window, shape, rectangle, hide count and blink state). `CreateCaret` replaces the queue's caret with a hidden one of a window of that queue, solid, gray or the caller's bitmap; the caret services act only on a caret whose window belongs to the calling thread. The kernel draws the caret by inverting its rectangle and blinks it with the `WM_SYSTIMER` timer `0xFFFF` of the caret window, at the session's `CursorBlinkRate`; `BeginPaint` hides it and `EndPaint` shows it again, as do `SetWindowPos` hiding and showing the window. Destroying the window, or a thread moving to another input queue, takes the caret away. `GetGUIThreadInfo` reports it. `ScrollWindowEx` hides the caret it scrolls over and moves the caret of the window it scrolls. Not written yet: moving the IME composition window with the caret, and the `WINSTA_WRITEATTRIBUTES` check of `SetCaretBlinkTime`. |
| Clipboard | Written (`win32kfull/clipboard.c`, from Wine's server and `win32u` clipboard): each window station keeps one clipboard (open thread and window, owner, viewer, listeners, sequence number, the formats with their data or a delayed render, and the formats synthesized on close: `CF_LOCALE` from the default locale, the text, bitmap and metafile conversions); each process keeps the handles it got or set per format with the sequence number they belong to, and user32 frees them through `FreeCachedClipboardData` when they go stale. `GetClipboardData` renders a delayed format with `WM_RENDERFORMAT` to the owner or a synthesized one through `RenderSynthesizedFormat`; destroying the owner sends it `WM_RENDERALLFORMATS` and drops what it did not render; closing a changed clipboard posts `WM_CLIPBOARDUPDATE` to the listeners and sends `WM_DRAWCLIPBOARD` to the viewer. Not written yet: the `WINSTA_ACCESSCLIPBOARD` check and the system ownership of a cached `CF_BITMAP` or `CF_PALETTE`. |
| Window placement and the move and size loop | Written (`win32kfull/winpos.c` and `win32kfull/defwnd.c`, from Wine's `win32u`): each window keeps its normal rectangle and its minimized and maximized positions. `ShowWindow` minimizes, maximizes and restores with `HCBT_MINMAX`, `WM_QUERYOPEN` and `WM_GETMINMAXINFO`; with `ARW_HIDE` a minimized top-level window is parked at (-32000, -32000) and stays there, and a minimized child takes a free icon slot by the minimized metrics. `WM_GETMINMAXINFO` follows the monitor of the window, also at creation, where it bounds the size of overlapped and thick-frame windows and where `WS_MINIMIZE` and `WS_MAXIMIZE` take effect. `GetWindowPlacement`, `SetWindowPlacement` and `SetInternalWindowPos` keep the placement on screen and forget the maximized position of a top-level window covering its work area; `ShowWindowAsync` queues the command to the thread of a window of another thread; `ShowOwnedPopups` and `ArrangeIconicWindows` are written. The default window procedure runs `SC_MOVE` and `SC_SIZE` in the kernel (the `GUI_INMOVESIZE` capture, `MSGF_SIZE`, `WM_ENTERSIZEMOVE`, `WM_SIZING`, `WM_MOVING`, `HCBT_MOVESIZE`, `WM_EXITSIZEMOVE`, the arrow keys, Escape, full drag or the inverted frame for child windows), `SC_MINIMIZE`, `SC_MAXIMIZE` and `SC_RESTORE` with the owned popups, the caption drag, the sizing borders, the caption buttons with `MSGF_MAX`, double clicks, the right click on the caption, `WM_SETCURSOR` (the parent first, the class cursor, the sizing cursors), `WM_SHOWWINDOW` for owned popups, `WM_WINDOWPOSCHANGING` with the track sizes and the X buttons as `WM_APPCOMMAND`. Not written yet: DPI mapping of the placement, the dotted frame of a child window dragged as an outline, `SC_HOTKEY`, `SC_ARRANGE` and the window switches. |
| Shell windows, input idle and process startup | Written (`win32kfull/shellwnd.c`, `win32kfull/message.c`, `win32kfull/wmcore.c`, `win32kfull/winpos.c`, from Wine's `win32u`): `SetShellWindowEx` takes the shell window and its list view once per desktop, refuses topmost windows and moves both to the bottom; `SetWindowPos` keeps the shell window there, `SetWindowLong` never changes `WS_EX_TOPMOST`, and a destroyed window stops being the shell, list view, Progman or Taskman window. The desktop heap carries them, so user32 reads `GetShellWindow`, `GetProgmanWindow` and `GetTaskmanWindow` without a call. Each GUI process has an input idle event: a blocking `GetMessage`, `WaitMessage` or `MsgWaitForMultipleObjectsEx`, a `PeekMessage` that retrieves a timer without `PM_NOYIELD`, a `PeekMessage` filtered on `(HWND)-1` or `0xFFFF`, and the end of the process set it; `WaitForInputIdle` waits on it and on the process while dispatching sent messages, and fails for a process without user state. The first `ShowWindow` of an unowned top-level window or of a captioned popup takes the `STARTF_USESHOWWINDOW` command of the process, read from its parameters, and `ModifyUserStartupInfoFlags` changes the flags. `SetMessageExtraInfo` keeps the value in the queue, and `InternalGetWindowIcon` returns a copy of the window or class icon, or of the application icon. The default window icon of user32 is the LiberNT mark. Not written yet: the idle event of a GUI process before its first win32k call, `SetShellWindowEx` across desktops, `MessageBeep`, `DragObject` and the child window DPI messages. |
| DPI awareness | Written (`win32kfull/dpi.c`, from Wine's `win32u`): each process keeps the awareness context it set once with `SetProcessDpiAwarenessContext`, checked against the system DPI, and reads as unaware until then; `GetProcessDpiAwarenessContext` and `GetSystemDpiForProcess` answer for any process handle. The thread context user32 keeps in the client info, with 0 meaning the process context, picks what `GetDpiForMonitor` returns: 96 for an unaware thread, the system DPI for a system-aware one, the monitor's DPI otherwise. `LogicalToPerMonitorDPIPhysicalPoint` and `PerMonitorDPIPhysicalToLogicalPoint` check the point against the window. Not written yet: a system DPI other than 96, per-monitor DPI, the scaling of windows, messages and points between DPIs, angular and raw monitor DPI, and the client info of WoW64 threads. |
| Input contexts and the default IME window | Written (`win32kfull/imc.c`, from Wine's `win32u`): input contexts are user objects owned by the thread that creates them, listed per thread and freed when it exits. Each thread has a default context, created on first use and shared with imm32 through the client info; every window starts with it, and `AssociateInputContext` swaps it under Wine's rules. Every window that is not an IME window, the desktop or under the message window shares its thread's "Default IME" window, created with the first one and destroyed with the last. `DisableThreadIme` turns it off for a thread or for the process. Focus changes tell imm32 in the default IME window which window gains or loses the focus. Not written yet: `IACE_CHILDREN`, the input context attributes other than the client pointer, and moving the context of a window between threads. |
| Display devices and display settings | Written (`win32kbase/monitor.c`): `EnumDisplayDevices` lists each display as `\\.\DISPLAYn` with its monitor under it, the description and the registry key the graphics kernel publishes for its `\Device\VideoN`, and the attached and primary flags. `EnumDisplaySettings` gives the current mode from the display, the mode the registry holds, or the display driver's mode list in its own order, leaving out rotated modes unless `EDS_ROTATEDMODE` asks for them. Not written yet: the device IDs and the interface name of adapters and monitors, more than one monitor per display, detached displays, the monitor filter that `EDS_RAWMODE` turns off. |
| Input message source and mouse history | Written (`win32kfull/message.c`, `keyboard.c`, `mouse.c`, from Wine): each queued keyboard and mouse message carries its source, hardware or injected, and a mouse move made by `SetCursorPos` the system origin. Retrieving it publishes the source in the client info, a posted message, timer or paint message clears it, and a sent message runs with no source; `GetCurrentInputMessageSource` reads it. The last 64 mouse moves are kept for `GetMouseMovePointsEx`, which finds the given point and copies the older ones. Not written yet: touch, pen and touchpad sources, and `GMMP_USE_HIGH_RESOLUTION_POINTS`. |
| DC scaling, color adjustment, metafile DCs and client objects | Written (`win32kfull/gdi/dc.c`, `gdiobj.c`, `palette.c`): `ScaleViewportExtEx` and `ScaleWindowExtEx` scale the extents of an isotropic or anisotropic DC, `SetVirtualResolution` sets the device size the mapping modes use, and each DC keeps a validated `COLORADJUSTMENT`, reset with the DC. `CreateMetafileDC` makes an `OBJ_ENHMETADC` information DC of the reference device whose records gdi32 keeps; `CreateClientObj` and `DeleteClientObj` give gdi32 handles of metafile, enhanced metafile and metafile DC objects. `UnrealizeObject` accepts any live object and `UpdateColors` fails on devices without a palette. Not written yet: halftone color adjustment, `CancelDC` aborting another thread's drawing, and palette-managed devices. |
| DIB pattern brushes, brush DIBs and font directories | Written (`win32kfull/gdi/gdiobj.c`, `dibits.c`, `win32kfull/font/font.c`): `CreateDIBBrush` builds the pattern of a packed `DIB_RGB_COLORS` DIB into a private bitmap of the DIB's format and keeps the client pointer as the brush's hatch; `IcmBrushInfo` gives metafile recording the top-down DIB of any pattern brush; `MakeFontDir` (Wine) loads a TrueType file through the host and returns its `FONTDIR` resource for `CreateScalableFontResource`. Not written yet: `DIB_PAL_COLORS` pattern brushes and `IcmSetBrush`. |
| PrintWindow and UpdateLayeredWindow | Written (`win32kfull/paint.c`, `winattr.c`, from Wine): `PrintWindow` sends `WM_PRINT` with the client, children, owned windows, background and, without `PW_CLIENTONLY`, the frame. `UpdateLayeredWindow` checks its flags and a layered window without `SetLayeredWindowAttributes`, moves and sizes it, and draws the source DC into it with alpha, the color key or a copy. Not written yet: `PW_RENDERFULLCONTENT` and layered content kept and composed with what is below it, both of which need redirection surfaces. |
| Memory DCs for D3DKMT | Written (`win32kfull/gdi/dcmemory.c`, from Wine): `D3DKMTCreateDCFromMemory` checks the format, pitch and size, makes a DC compatible with the device DC and selects a top-down DIB over the caller's memory, which stays secured until the bitmap is deleted. `D3DKMTDestroyDCFromMemory` deletes both. The dxgkrnl-owned rows of the overlay, output duplication, shared resource and VidPN ownership services now go to dxgkrnl. |
| Foreground priority and mouse in pointer | Written (`win32kfull/fgboost.c`, `mouse.c`, from the Microsoft documentation): the process of the foreground window, and the processes a top-level window names with `SetAdditionalForegroundBoostProcesses` (at most 32, opened for `PROCESS_SET_INFORMATION`, the window owned by the caller), run with the foreground priority while that window is the foreground window and go back to the background priority when it is not; the set follows every activation and foreground change and is dropped with the window. `EnableMouseInPointer` takes effect on its first call only and refuses a later change; `IsMouseInPointerEnabled` reports it. `GdiFlush`, `NtGdiInit`, `GdiInitSpool` and `SetMagicColors` succeed. Not written yet: mouse input as `WM_POINTER` (the pointer stack), the spooler connection and magic colors on an 8 bpp palette device. `GdiDrawStream` stays a stub: its command stream is not published and nothing in LiberNT calls it. |
| Foreground grants, input blocking, shell hooks and GUI resource counts | Written (`win32kfull/focus.c`, `keyboard.c`, `shellwnd.c`, `guires.c`, from the Microsoft documentation): `AllowSetForegroundWindow` grants one process (or every process with `ASFW_ANY`) the right to take the foreground until the next key or button input goes to another process or another grant replaces it; the process that received the last key or button input, and a debugged caller or foreground process, may also take it. `LockSetForegroundWindow` lets the foreground process refuse foreground changes until Alt is pressed or a click changes the foreground. `BlockInput` drops hardware input and other threads' `SendInput` until the blocking thread unblocks or exits. `RegisterShellHookWindow` windows receive the `SHELLHOOK` message, and `WH_SHELL` hooks run, for `HSHELL_WINDOWCREATED`, `HSHELL_WINDOWDESTROYED`, `HSHELL_WINDOWACTIVATED` and `HSHELL_REDRAW` of top-level unowned windows, `HSHELL_FLASH` from `FlashWindowEx(FLASHW_TRAY)` and an unhandled `WM_APPCOMMAND`. `GetGuiResources` counts the live GDI and USER objects of a process or of the session. These services take the shape of the documented `user32` function, which `user32` now forwards to. Not written yet: the foreground lock time-out, active menus, `HSHELL_RUDEAPPACTIVATED` for full-screen windows, `HSHELL_GETMINRECT`, `HSHELL_LANGUAGE`, `HSHELL_TASKMAN`, Ctrl+Alt+Del lifting a block, peak object counts, and `LockWorkStation`, which needs the logon notify window. The last errors of refused calls stand in until measured. |
| Display settings changes and display configuration | Written (`win32kbase/monitor.c`, `dispconfig.c`, from the Microsoft documentation and Wine): `ChangeDisplaySettings` completes the requested mode from the registry mode or the current size and position, matches it against the display driver's modes, writes it for `CDS_UPDATEREGISTRY` and stops there for `CDS_TEST` and `CDS_NORESET`. `GetDisplayConfigBufferSizes` and `QueryDisplayConfig` give one active path per display, its adapter LUID and VidPn source from the graphics kernel, with a source mode, a target mode and, for `QDC_VIRTUAL_MODE_AWARE`, a desktop image mode. `DisplayConfigGetDeviceInfo` answers the source GDI name, the target name and base type, the preferred mode, the adapter interface path, SDR colour, the white level, monitor specialization and the DPI scale steps; `DisplayConfigSetDeviceInfo` and `SetDisplayConfig` check their packet, flags, paths and modes and set each display through the same mode change. Not written yet: setting a mode other than the current one, which needs the graphics kernel's mode change and `WM_DISPLAYCHANGE`, detaching displays, `CDS_SET_PRIMARY`, the inactive paths of `QDC_ALL_PATHS`, a topology database, clone paths, the VidPn target ids and output technologies, the monitor's EDID name, preferred timing and interface path, advanced colour, per-monitor DPI scale steps and the console session check. |
| Message filters, shutdown block reasons and small user settings | Written (`win32kfull/msgfilter.c`, `blockreason.c`, `spi.c`, `dpi.c`, `hittest.c`, from the Microsoft documentation): each process keeps the integrity level of its token, and a message at or above `WM_USER` that a lower-integrity process sends or posts to a window fails with `ERROR_ACCESS_DENIED` unless `ChangeWindowMessageFilter` allowed it for the process or `ChangeWindowMessageFilterEx` for the window, which reports the documented `MSGFLTINFO_*` status and refuses low-integrity callers. `ShutdownBlockReasonCreate` and `ShutdownBlockReasonQuery` keep and return a reason per window for its own thread, `ShutdownBlockReasonDestroy` passing a NULL reason; `DisableProcessWindowsGhosting` marks the process; `SetSystemCursor` (`win32kfull/syscursor.c`, `cursor.c`) moves the image of a cursor the caller owns into the system cursor, which keeps its handle, and destroys the caller's cursor, now holding the old image; `SwapMouseButton` and `SetDoubleClickTime` change the system parameters; `LogicalToPhysicalPoint` and `PhysicalToLogicalPoint` leave the point as Windows 8.1 and later do, failing for a window with no size, and `WindowFromPhysicalPoint` hit-tests like `WindowFromPoint`. Not written yet: the system messages below `WM_USER` that UIPI blocks, UIPI for thread messages and hooks, the shutdown screen that lists the reasons, ghost windows, `ShowSystemCursor`, `SPI_SETCURSORS`, which reloads the system cursors of the user's scheme, the screen showing a replaced cursor at once, and the last errors of refused calls, which stand in until measured. |
| Pop-up placement, control information and window switching | Written (`win32kfull/popuppos.c`, `ctlinfo.c`, `paint.c`, `focus.c`, `nonclient.c`, `win32kbase/kbdlayout.c`, from the Microsoft documentation): `CalculatePopupWindowPosition` aligns the pop-up on the anchor point, keeps it in the work area when `TPM_WORKAREA` is set or the anchor lies in it and in the monitor otherwise, flipping around the anchor before clamping, and moves it beside the excluded rectangle on the axis `TPM_VERTICAL` or `TPM_HORIZONTAL` names first; `GetComboBoxInfo` sends `CB_GETCOMBOBOXINFO` with a kernel buffer copied to the control's thread, and `GetListBoxInfo` sends `LB_GETLISTBOXINFO`; `UpdateWindow` redraws with `RDW_UPDATENOW | RDW_ALLCHILDREN`; `PaintDesktop` fills the DC with the desktop background; `SwitchToThisWindow` restores a minimized window and brings it to the foreground; `DrawCaption` draws through `DrawCaptionTemp` with its documented flags; `GetKeyboardType` returns the type and subtype of the thread's keyboard layout tables. Not written yet: the menus' own use of the excluded rectangle, the wallpaper in `PaintDesktop`, the type of the hardware keyboard when a layout gives none, and the placement when the pop-up fits on no side of the excluded rectangle. |
| Input message sources, tooltip dismissal and orientation preferences | Written (`win32kfull/message.c`, `tooltip.c`, `autorot.c`, `dpi.c`, `win32kbase/usrhandle.c`, from the Microsoft documentation): a sent message carries the input source of its sender, which `GetCIMSSM` returns inside the receiving window procedure while `GetCurrentInputMessageSource` reports none; `GetUnpredictedMessagePos` returns the message position; `GetWindowThreadProcessId` reads the owner of the window's handle; `RegisterForTooltipDismissNotification` keeps the windows of the caller's process that asked, and a solitary Ctrl press or Ctrl+Shift+F10 posts `WM_TOOLTIPDISMISS` to each and unregisters it, the return values following the documented already-registered and not-registered cases; `GetAutoRotationState` reports `AR_NOSENSOR`, and `SetDisplayAutoRotationPreferences` keeps the `ORIENTATION_PREFERENCE` of the process that `GetDisplayAutoRotationPreferences` returns; `EnableNonClientDpiScaling` marks a top-level window of a per-monitor (v1) aware thread. Not written yet: the orientation sensor and the rotation of the screen, the non-client rescaling the mark asks for, a DPI awareness of each window, pointer prediction, and the last errors of refused calls, which stand in until measured. |
| Feedback settings, touch hit-testing registration and transform services | Written (`win32kfull/feedback.c`, `gdi/xform.c`, `font/fontsvc.c`, from the Microsoft documentation and the GDI behaviour already measured): `SetWindowFeedbackSetting` sets or, with no data, resets a `BOOL` per `FEEDBACK_TYPE` on a window, and `GetWindowFeedbackSetting` finds it on the window or, with `GWFS_INCLUDE_ANCESTORS`, on its parent chain, returning `FALSE` without touching the data when nothing is set; `RegisterTouchHitTestingWindow` keeps the `TOUCH_HIT_TESTING_*` value of the window; `CombineTransform` combines in the kernel, refusing a translation of 2^32 or more as before, with gdi32 calling it; `PolyTextOutW` draws each `POLYTEXTW` through the text output of `ExtTextOutW` and stops at the first failure. Not written yet: the feedback and `WM_TOUCHHITTESTING` that touch and pen input would raise, gdi32 routing `PolyTextOutW` through the service once metafile and complex script handling stay in user mode, and the last errors of refused calls, which stand in until measured. |
| Window station user, caption animation, sound sentry and the switching window | Written (`win32kfull/logon.c`, `win32kbase/winsta.c`, `nonclient.c`, `spi.c`, `focus.c`, from the Microsoft documentation): `SetWindowStationUser` is refused to every process but the registered logon process, captures the logon LUID and a validated SID and keeps them on the window station, and `GetUserObjectInformation(UOI_USER_SID)` returns that SID for the window station and its desktops, nothing once it is reset; `DrawAnimatedRects` accepts only `IDANI_CAPTION` with both rectangles and succeeds; `SoundSentry` reads `SPI_GETSOUNDSENTRY` and succeeds; `GetAltTabInfo` checks `cbSize` and fails, since win32k has no application-switching window. Not written yet: the wireframe caption animation without the compositor, the sound sentry visual signal and its effect settings, the legacy switching window, `LockWorkStation` (it needs the channel to the logon process) and `InheritWindowMonitor` (what inheriting changes needs a measured run), and the last errors of refused calls, which stand in until measured. |
| Pixel formats, buffer swaps and printer documents | Written (`dce.c`, `gdi/dc.c`, `gdi/print.c`, from the Microsoft documentation and the WDDM display model): `SetPixelFormat` records the format on the window of a window DC, or on a memory DC, once, accepts the same format again and refuses another one; `DescribePixelFormat` reports no display driver formats and `SwapBuffers` no display driver swap, since WDDM ICDs and the opengl32 generic formats work in user mode; the document and page calls (`StartDoc`, `StartPage`, `EndPage`, `EndDoc`, `AbortDoc`, `ResetDC`) refuse every DC win32k has, printing going through the gdi32 EMF spooler, and `GetSpoolMessage` has no request to return. Not written yet: printer DCs of kernel and user-mode printer drivers with their spooler requests, display driver pixel formats, opengl32 recording its formats through `GdiSetPixelFormat`, and the results and last errors of refused calls, which stand in until measured. |
| Menus and accelerators | Written in part (`win32kfull/menu.c`, from Wine's `win32u` menus): a menu is a process-owned USER object with its items (type, state, id, submenu, check bitmaps, text, data, item bitmap) and its menu info; the item count and menu info are published in the desktop heap so user32 answers `GetMenuItemCount` and `GetMenuInfo` without a call. `ThunkedMenuItemInfo` inserts, changes and reads items (the text in either character set), checks radio items and reads the state, id, submenu and default item; loops in the submenu tree are refused. `SetMenu` and window creation attach a menu bar to a top-level window, `DestroyWindow` destroys its menu and system menu, and `GetSystemMenu` builds the system menu from user32's `SYSMENU` resource with the Windows 11 item bitmaps and `SC_CLOSE` as default. Accelerator tables are process-owned USER objects; `TranslateAccelerator` sends `WM_INITMENU`, `WM_INITMENUPOPUP` and `WM_COMMAND` or `WM_SYSCOMMAND` by the rules of the menu item the command names. The menu bar is sized and drawn in the kernel (text, bitmaps, the magic `HBMMENU_*` items, owner-drawn items through `WM_MEASUREITEM` and `WM_DRAWITEM`, flat menus, right-justified items), and `DrawMenuBarTemp` draws it into any DC; items are copied before each call out to user32, which can change the menu. Popup menus are `#32768` windows the kernel creates and paints (`NtUserMessageCall` with the popup menu procedure); `TrackPopupMenuEx`, a click on the menu bar or system menu, and Alt, F10 and the menu keys run the menu loop in the kernel: per-thread menu state (EndMenu ends the calling thread's menu), the `GUI_INMENUMODE` capture with screen coordinates, `WM_ENTERIDLE`, `MSGF_MENU` message filters, mnemonics and `WM_MENUCHAR`, `WM_NEXTMENU`, scrolling popups, multi-column popups, `WM_INITMENU`, `WM_INITMENUPOPUP`, `WM_UNINITMENUPOPUP`, `WM_MENUSELECT`, `WM_MENUCOMMAND` and `WM_HELP`. `HiliteMenuItem` sets or clears the item's highlight state whether the menu is shown or not, as Windows does; `GetMenuBarInfo` gives the bar rectangle from the window frame. The default window procedure starts the menus from `WM_NCLBUTTONDOWN`, `WM_SYSCOMMAND`, the system keys, `WM_CONTEXTMENU` on the caption and the taskbar's system-menu message, and `WM_CANCELMODE` ends them. Not written yet: `TPMPARAMS.rcExclude`, `MessageBeep` on an unknown mnemonic and the system menu of another process's window. |
| Non-client area | Written (`win32kfull/nonclient.c`, from Wine's `win32u` default window procedure): `WM_NCCALCSIZE` takes off the frame, the menu bar, the client edge and the scroll bars; `WM_NCHITTEST` finds the sizing borders, caption buttons, system menu, menu bar and scroll bars; `WM_NCPAINT` and `WM_NCACTIVATE` draw the frame, edges, caption (gradient when enabled), icon, caption buttons with the Marlett glyphs, menu bar and size box; `WM_SETICON` and `WM_GETICON` keep the window icons; `DrawCaptionTemp` and `GetTitleBarInfo` are written. Text goes through user32's `DrawText` callback, the default icon through its `LoadImage` callback, and the menu-bar buttons of an MDI child through its non-client button callback. The standard scroll bars are drawn with them (see Scroll bars). Not written yet: the small copy of the big icon for `ICON_SMALL2`. |
| Scroll bars and scrolling | Written (`win32kfull/scroll.c` and `win32kfull/scrollwnd.c`, from Wine's `win32u` scroll bars and window scrolling): the state of the standard bars of a window (range, position, page, enable flags, painted flag) lives in the desktop heap behind the window view, and that of a `ScrollBar` control in its window extra bytes, so user32 answers `GetScrollInfo`, `GetScrollPos` and `GetScrollRange` without a call; the thumb value of a drag is published there for `SIF_TRACKPOS`. `SetScrollInfo` checks the structure, clamps page and position, shows, hides or disables the bar by the `SIF_DISABLENOSCROLL` rules and refreshes it; a control gets `SBM_SETSCROLLINFO` through its own window procedure. `ShowScrollBar`, `EnableScrollBar` and `GetScrollBarInfo` (with the accessibility states) are written. The control procedure runs in the kernel through `NtUserMessageCall` (`SBM_*`, keys, focus caret, size grip and size box); user32 draws the bars through its scroll bar callback. Mouse tracking of standard bars (`SC_HSCROLL`, `SC_VSCROLL`) and controls runs in the kernel with per-thread tracking state, the `MSGF_SCROLLBAR` filter, `WM_SYSTIMER` 0 auto-repeat (200 ms, then 50 ms), hover drawing through `TrackMouseEvent` and the `WM_HSCROLL`/`WM_VSCROLL` notifications. `ScrollDC` moves the pixels inside the visible and clipping regions and returns the uncovered area; `ScrollWindowEx` scrolls the client area, its update region and, with `SW_SCROLLCHILDREN`, the children, and invalidates and erases by its flags. Not written yet: `EVENT_OBJECT_VALUECHANGE` (no win events yet), `SW_SMOOTHSCROLL`, per-window DPI for the minimum thumb, and the right-to-left mirroring of the bar rectangles. |

Phases, each ending in a boot:

1. Session start: winsrv connects, winlogon creates `WinSta0` and its desktops.
2. Display: `cdd.dll` enabled on the BasicDisplay adapter, desktop background
   painted.
3. Windows and messages: classes, windows, queues, `SendMessage`/`PostMessage`,
   painting, the desktop window.
4. Input: raw input threads on the keyboard and mouse interfaces, focus and
   activation.
5. GDI client and fonts; the controls; then the shell.
