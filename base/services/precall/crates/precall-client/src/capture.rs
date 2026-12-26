/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capture backend selection and the frame-source worker
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! Capture backends, and the policy that picks one.
//!
//! PreCall has always captured with DXGI Desktop Duplication — the mechanism
//! Terminal Services uses to remote a session. An NT system can implement the
//! Win32 surface PreCall needs without a *usable* duplicator: the interface may
//! be declared but unimplemented, implemented over a surface the client cannot
//! get, or already held by another duplicator. LiberNT, for instance,
//! implements `IDXGIOutputDuplication` by blitting and diffing the screen
//! (`dll/directx/wine/dxgi/duplication.c`), while its DWM frame contract keeps
//! the compositor's own surfaces for the attached compositor
//! (`sdk/include/libernt/dwmframe.h`). Which of those a given system does is
//! not something a client should assume in either direction: it opens the
//! duplicator, and if that does not deliver a frame it captures the composited
//! desktop through GDI screen reads, which the display driver serves from DWM's
//! mirror frame.
//!
//! The choice is therefore made at run time, it is reported, and it never
//! pretends to be the path it is not:
//!
//! 1. Open DXGI duplication and require it to deliver one frame. A duplicator
//!    that opens but never publishes is not a capture path; a frozen client is
//!    worse than a degraded one.
//! 2. On any failure, log the error and open the GDI backend.
//! 3. If neither opens, the caller gets the error and the capture thread ends,
//!    which the run loop treats as "capture is broken", not "desktop is idle".
//!
//! Frames keep one shape across backends. A backend with no change metadata
//! reports `dirty_regions: 0`, which the run loop already reads as "the hash
//! decides", so the fallback reuses the dedup path instead of inventing one.

use crate::ClientError;
use std::sync::mpsc::{channel, Receiver};
use std::time::Duration;

/// A desktop frame as tightly-packed BGRA.
pub struct CaptureFrame {
    pub bgra: Vec<u8>,
    pub width: u32,
    pub height: u32,
    /// Change metadata from the backend: `TotalMetadataBufferSize` for DXGI,
    /// `0` for a backend that cannot report it (the pixel hash decides then).
    pub dirty_regions: u32,
}

/// Which path produced a frame. Reported in logs and by `precall-probe`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Backend {
    /// DXGI Desktop Duplication — the Windows 11 path.
    Dxgi,
    /// GDI screen reads — the composited desktop, without change metadata.
    Gdi,
}

impl Backend {
    pub fn as_str(self) -> &'static str {
        match self {
            Backend::Dxgi => "dxgi",
            Backend::Gdi => "gdi",
        }
    }
}

impl std::fmt::Display for Backend {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(self.as_str())
    }
}

/// One opened capture path.
///
/// `next_frame` owns the wait: DXGI blocks on `AcquireNextFrame`, GDI sleeps
/// out the requested cadence. Both return `Ok(None)` when no frame is due, so
/// the worker loop has a single shape.
pub trait FrameSource: Send {
    fn backend(&self) -> Backend;
    fn width(&self) -> u32;
    fn height(&self) -> u32;
    fn next_frame(&mut self) -> Result<Option<CaptureFrame>, ClientError>;
}

/// Open the best capture path this system offers.
///
/// Returns the first backend that can actually deliver a frame, with the
/// reason the preferred one was skipped already logged at `warn`.
pub fn open_source(
    output_index: u32,
    capture_interval_ms: u64,
) -> Result<Box<dyn FrameSource>, ClientError> {
    match crate::dxgi::DxgiSource::open(output_index) {
        Ok(s) => Ok(Box::new(s)),
        Err(dxgi_err) => {
            tracing::warn!(
                "DXGI Desktop Duplication is not usable here ({dxgi_err}); \
                 falling back to GDI screen reads"
            );
            match crate::gdi::GdiSource::open(capture_interval_ms) {
                Ok(s) => Ok(Box::new(s)),
                Err(gdi_err) => Err(ClientError::Config(format!(
                    "no capture backend: DXGI: {dxgi_err}; GDI: {gdi_err}"
                ))),
            }
        }
    }
}

/// Reopen a backend after it failed mid-run.
///
/// The backend is kept, not re-selected: a transient DXGI access loss must not
/// silently downgrade a Windows 11 client to GDI, and a GDI client has nothing
/// better to try. Selection is a startup decision and is logged there.
fn reopen(
    backend: Backend,
    output_index: u32,
    capture_interval_ms: u64,
) -> Result<Box<dyn FrameSource>, ClientError> {
    match backend {
        Backend::Dxgi => Ok(Box::new(crate::dxgi::DxgiSource::open(output_index)?)),
        Backend::Gdi => Ok(Box::new(crate::gdi::GdiSource::open(capture_interval_ms)?)),
    }
}

/// Spawn the capture thread.
///
/// A frame source is `!Send` on the DXGI path (D3D11 objects are thread-bound),
/// so the source is opened, used and closed on this thread; only plain frames
/// cross the channel.
///
/// Errors are sent once and end the thread. `Receiver` closing without an error
/// means the send loop went away, which the run loop already distinguishes.
pub fn spawn_capture(
    output_index: u32,
    capture_interval_ms: u64,
) -> Receiver<Result<CaptureFrame, ClientError>> {
    let (tx, rx) = channel();
    std::thread::Builder::new()
        .name("precall-capture".into())
        .spawn(move || {
            let mut source = match open_source(output_index, capture_interval_ms) {
                Ok(s) => s,
                Err(e) => {
                    let _ = tx.send(Err(e));
                    return;
                }
            };
            tracing::info!("capture backend: {}", source.backend());
            loop {
                match source.next_frame() {
                    Ok(Some(f)) => {
                        if tx.send(Ok(f)).is_err() {
                            return;
                        }
                    }
                    Ok(None) => {}
                    Err(e) => {
                        // AccessLost / InvalidCall → recreate once; persistent
                        // failure propagates and kills the thread.
                        tracing::warn!("{} capture failed: {e}; reopening", source.backend());
                        match reopen(source.backend(), output_index, capture_interval_ms) {
                            Ok(s) => source = s,
                            Err(e2) => {
                                let _ = tx.send(Err(e2));
                                return;
                            }
                        }
                    }
                }
            }
        })
        .expect("spawn precall-capture");
    rx
}

/// Desktop size, whichever backend would be used.
///
/// The duplicator's output rectangle is authoritative on Windows; a system
/// without a usable duplicator reports the primary display through GDI.
pub fn primary_output_size() -> Result<(u32, u32), ClientError> {
    match crate::dxgi::primary_output_size() {
        Ok(size) => Ok(size),
        Err(e) => match crate::gdi::primary_output_size() {
            Ok(size) => Ok(size),
            Err(gdi_err) => Err(ClientError::Config(format!(
                "desktop size unavailable: DXGI: {e}; GDI: {gdi_err}"
            ))),
        },
    }
}

/// Cadence, floored the same way the run loop floors it.
pub(crate) fn cadence(capture_interval_ms: u64) -> Duration {
    Duration::from_millis(capture_interval_ms.max(200))
}
