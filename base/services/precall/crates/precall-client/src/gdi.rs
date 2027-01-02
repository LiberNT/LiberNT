/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GDI screen-read capture backend
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! GDI screen reads — the capture path of last resort, and the one that works
//! on an NT system whose DWM surface is not published to duplication clients.
//!
//! It reads the composited desktop the way `BitBlt` has always read the
//! screen: a screen DC, a top-down 32-bpp DIB section, one blit per capture.
//! Where the display driver keeps a mirror of DWM's composed frame for screen
//! reads (LiberNT's `CDD_ESCAPE_MIRROR_FRAME`), that is the frame this gets —
//! not the raw scan-out and not a half-drawn update.
//!
//! What it cannot do is report *what changed*: GDI has no dirty rectangles, so
//! every frame is a candidate and the run loop's pixel hash decides whether it
//! is new. The cadence is therefore applied here, by sleeping out the interval,
//! so the fallback costs one blit per capture instead of one per loop spin.
//!
//! DPI awareness is set before the first DC is created so the blit reads
//! physical pixels, matching what DXGI hands duplication clients; otherwise a
//! DPI-unaware process blits a virtualized, down-scaled desktop.

use crate::capture::{Backend, CaptureFrame, FrameSource};
use crate::ClientError;
use std::time::{Duration, Instant};
use windows::Win32::Graphics::Gdi::{
    BitBlt, CreateCompatibleDC, CreateDIBSection, DeleteDC, DeleteObject, GetDC, ReleaseDC,
    SelectObject, BITMAPINFO, BITMAPINFOHEADER, BI_RGB, CAPTUREBLT, DIB_RGB_COLORS, HBITMAP, HDC,
    HGDIOBJ, SRCCOPY,
};
use windows::Win32::UI::HiDpi::{
    SetProcessDpiAwarenessContext, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2,
};
use windows::Win32::UI::WindowsAndMessaging::{GetSystemMetrics, SM_CXSCREEN, SM_CYSCREEN};

/// Bytes per pixel the DIB section uses. BGRA, no padding: the crop PreCall
/// encodes is the same layout DXGI produces.
const BPP: usize = 4;

/// Screen reads carry no change metadata.
const NO_METADATA: u32 = 0;

/// An open GDI screen-read session.
///
/// Every GDI object here is created and destroyed on the capture thread; the
/// handle is not shareable, and `Send` only moves ownership of the whole
/// session between threads that own it exclusively.
pub struct GdiSource {
    owner: std::thread::ThreadId,
    screen: HDC,
    mem: HDC,
    dib: HBITMAP,
    previous: HGDIOBJ,
    bits: *mut u8,
    width: u32,
    height: u32,
    cadence: Duration,
    last: Option<Instant>,
}

// The pointers are the DIB's pixel storage, owned by this session and touched
// only through `&mut self`, so the whole session may be moved (never shared).
unsafe impl Send for GdiSource {}

impl GdiSource {
    pub fn open(capture_interval_ms: u64) -> Result<Self, ClientError> {
        // Only meaningful before the first DC exists; a system that does not
        // know the call keeps its existing awareness, which is what a DPI
        // virtualized desktop needs anyway.
        unsafe {
            let _ = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }

        let screen = unsafe { GetDC(None) };
        if screen.0.is_null() {
            return Err(ClientError::Config("GDI: GetDC(NULL) failed".into()));
        }
        let (width, height) = match primary_output_size() {
            Ok(size) => size,
            Err(e) => {
                unsafe {
                    ReleaseDC(None, screen);
                }
                return Err(e);
            }
        };
        let mem = unsafe { CreateCompatibleDC(Some(screen)) };
        if mem.0.is_null() {
            unsafe {
                ReleaseDC(None, screen);
            }
            return Err(ClientError::Config("GDI: CreateCompatibleDC failed".into()));
        }

        let mut source = Self {
            owner: std::thread::current().id(),
            screen,
            mem,
            dib: HBITMAP::default(),
            previous: HGDIOBJ::default(),
            bits: std::ptr::null_mut(),
            width,
            height,
            cadence: crate::capture::cadence(capture_interval_ms),
            last: None,
        };
        source.allocate()?;
        Ok(source)
    }

    /// Create the DIB section that a capture blits into.
    ///
    /// A negative height asks for a top-down bitmap, so row 0 of the buffer is
    /// the top row of the desktop — the order the JPEG encoder and the OCR
    /// path both expect.
    fn allocate(&mut self) -> Result<(), ClientError> {
        unsafe {
            if !self.dib.0.is_null() {
                SelectObject(self.mem, self.previous);
                let _ = DeleteObject(HGDIOBJ(self.dib.0));
                self.dib = HBITMAP::default();
                self.bits = std::ptr::null_mut();
            }
            let info = BITMAPINFO {
                bmiHeader: BITMAPINFOHEADER {
                    biSize: std::mem::size_of::<BITMAPINFOHEADER>() as u32,
                    biWidth: self.width as i32,
                    biHeight: -(self.height as i32),
                    biPlanes: 1,
                    biBitCount: 32,
                    biCompression: BI_RGB.0,
                    ..Default::default()
                },
                ..Default::default()
            };
            let mut bits: *mut std::ffi::c_void = std::ptr::null_mut();
            let dib = CreateDIBSection(Some(self.mem), &info, DIB_RGB_COLORS, &mut bits, None, 0)?;
            if dib.0.is_null() || bits.is_null() {
                return Err(ClientError::Config(format!(
                    "GDI: CreateDIBSection {}x{} failed",
                    self.width, self.height
                )));
            }
            self.dib = dib;
            self.bits = bits as *mut u8;
            self.previous = SelectObject(self.mem, HGDIOBJ(dib.0));
            Ok(())
        }
    }

    /// The desktop size the window manager reports, in physical pixels.
    fn desktop_size() -> (u32, u32) {
        let w = unsafe { GetSystemMetrics(SM_CXSCREEN) };
        let h = unsafe { GetSystemMetrics(SM_CYSCREEN) };
        (w.max(0) as u32, h.max(0) as u32)
    }

    fn assert_owner(&self, what: &str) {
        debug_assert_eq!(
            self.owner,
            std::thread::current().id(),
            "GDI capture object used from a second thread ({what})"
        );
    }

    /// Blit the desktop into the DIB and copy it out.
    fn capture(&mut self) -> Result<CaptureFrame, ClientError> {
        self.assert_owner("capture");
        // A display mode change invalidates the DIB's geometry. Re-create it
        // rather than blit into a buffer of the wrong size (a truncated blit
        // succeeds and would archive a mis-sized desktop).
        let (w, h) = Self::desktop_size();
        if (w, h) != (self.width, self.height) {
            if w == 0 || h == 0 {
                return Err(ClientError::Config("GDI: desktop is 0x0".into()));
            }
            tracing::info!(
                "display is now {}x{} (was {}x{}); rebuilding the capture buffer",
                w,
                h,
                self.width,
                self.height
            );
            self.width = w;
            self.height = h;
            self.allocate()?;
        }

        let ok = unsafe {
            BitBlt(
                self.mem,
                0,
                0,
                self.width as i32,
                self.height as i32,
                Some(self.screen),
                0,
                0,
                SRCCOPY | CAPTUREBLT,
            )
        };
        if ok.is_err() {
            return Err(ClientError::Io(std::io::Error::last_os_error()));
        }

        let len = self.width as usize * self.height as usize * BPP;
        // Safety: `bits` points at `len` bytes owned by this DIB section, which
        // is alive for the borrow; the copy is of initialized memory the blit
        // just wrote.
        let bgra = unsafe { std::slice::from_raw_parts(self.bits, len) }.to_vec();
        Ok(CaptureFrame {
            bgra,
            width: self.width,
            height: self.height,
            dirty_regions: NO_METADATA,
        })
    }
}

impl FrameSource for GdiSource {
    fn backend(&self) -> Backend {
        Backend::Gdi
    }

    fn width(&self) -> u32 {
        self.width
    }

    fn height(&self) -> u32 {
        self.height
    }

    /// Sleep out the cadence, then capture.
    ///
    /// Returns `Ok(None)` when the interval has not elapsed, so the caller can
    /// check its stop conditions between sleeps instead of blocking for a full
    /// capture interval.
    fn next_frame(&mut self) -> Result<Option<CaptureFrame>, ClientError> {
        self.assert_owner("next_frame");
        let now = Instant::now();
        let due = match self.last {
            Some(t) => t + self.cadence,
            None => now,
        };
        if now < due {
            std::thread::sleep((due - now).min(Duration::from_millis(100)));
            if Instant::now() < due {
                return Ok(None);
            }
        }
        self.last = Some(Instant::now());
        self.capture().map(Some)
    }
}

impl Drop for GdiSource {
    fn drop(&mut self) {
        // Releasing GDI objects from the wrong thread leaks them on some
        // systems; the owner is the only thread that should get here.
        debug_assert_eq!(
            self.owner,
            std::thread::current().id(),
            "GdiSource dropped on a thread it does not own"
        );
        unsafe {
            if !self.dib.0.is_null() {
                SelectObject(self.mem, self.previous);
                let _ = DeleteObject(HGDIOBJ(self.dib.0));
            }
            if !self.mem.0.is_null() {
                let _ = DeleteDC(self.mem);
            }
            if !self.screen.0.is_null() {
                ReleaseDC(None, self.screen);
            }
        }
    }
}

/// Primary display size as GDI reports it, for handshakes and diagnostics.
pub fn primary_output_size() -> Result<(u32, u32), ClientError> {
    let (w, h) = GdiSource::desktop_size();
    if w == 0 || h == 0 {
        return Err(ClientError::Config("GDI: no primary display".into()));
    }
    Ok((w, h))
}

/// A screen read that a probe or a doctor can run without owning a session.
///
/// Returns the blitted size on success, so a caller can distinguish "the call
/// exists" from "the desktop is readable".
pub fn probe_screen_read() -> Result<(u32, u32), ClientError> {
    let mut source = GdiSource::open(200)?;
    let frame = source.capture()?;
    Ok((frame.width, frame.height))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The DIB is top-down and 32-bpp; the buffer length the code copies must
    /// match what it allocates, or a capture reads past the section.
    #[test]
    fn bgra_size_is_width_times_height_times_four() {
        for (w, h) in [(1u32, 1u32), (1920, 1080), (3840, 2160)] {
            assert_eq!(w as usize * h as usize * BPP, (w * h * 4) as usize);
        }
    }
}
