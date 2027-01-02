/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DXGI Desktop Duplication capture backend
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! DXGI Desktop Duplication — the same capture mechanism Terminal Services
//! uses for session remoting. Runs on ONE dedicated thread (D3D11 objects
//! are !Send); frames go out over a std::mpsc channel.

use crate::capture::{Backend, CaptureFrame, FrameSource};
use crate::ClientError;
use windows::core::Interface;
use windows::Win32::Graphics::Direct3D11::{
    D3D11CreateDevice, D3D11_CPU_ACCESS_READ, D3D11_MAP_READ, D3D11_MAPPED_SUBRESOURCE,
    D3D11_SDK_VERSION, D3D11_TEXTURE2D_DESC, D3D11_USAGE_STAGING, ID3D11Device,
    ID3D11DeviceContext, ID3D11Texture2D,
};
use windows::Win32::Graphics::Dxgi::Common::{
    DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SAMPLE_DESC,
};
use windows::Win32::Graphics::Dxgi::{
    CreateDXGIFactory1, IDXGIAdapter1, IDXGIFactory1, IDXGIOutput1,
    IDXGIOutputDuplication, IDXGIResource, DXGI_ERROR_WAIT_TIMEOUT, DXGI_OUTDUPL_FRAME_INFO,
};
use windows::Win32::Graphics::Direct3D::{D3D_DRIVER_TYPE_HARDWARE, D3D_FEATURE_LEVEL_11_0};

/// Owns a duplication session for output `output_index` (0 = primary).
pub struct Duplicator {
    // Held for lifetime: the duplication interface dies with the device.
    _device: ID3D11Device,
    ctx: ID3D11DeviceContext,
    dup: IDXGIOutputDuplication,
    staging: ID3D11Texture2D,
    width: u32,
    height: u32,
}

impl Duplicator {
    pub fn new(output_index: u32) -> Result<Self, ClientError> {
        unsafe {
            let factory: IDXGIFactory1 = CreateDXGIFactory1()?;
            let mut adapter: Option<IDXGIAdapter1> = None;
            let mut output = None;
            for i in 0.. {
                match factory.EnumAdapters1(i) {
                    Ok(a) => {
                        if let Ok(o) = a.EnumOutputs(output_index) {
                            adapter = Some(a);
                            output = Some(o);
                            break;
                        }
                    }
                    Err(_) => break,
                }
            }
            let adapter = adapter.ok_or_else(|| {
                ClientError::Config("no DXGI adapter found".into())
            })?;
            let output = output.ok_or_else(|| {
                ClientError::Config(format!("no DXGI output #{output_index}"))
            })?;
            let desc = output.GetDesc()?;
            let (width, height) = (
                (desc.DesktopCoordinates.right - desc.DesktopCoordinates.left) as u32,
                (desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top) as u32,
            );

            let mut device = None;
            let mut ctx = None;
            D3D11CreateDevice(
                Some(&adapter.cast()?),
                D3D_DRIVER_TYPE_HARDWARE,
                windows::Win32::Foundation::HMODULE::default(),
                windows::Win32::Graphics::Direct3D11::D3D11_CREATE_DEVICE_FLAG(0),
                Some(&[D3D_FEATURE_LEVEL_11_0]),
                D3D11_SDK_VERSION,
                Some(&mut device),
                None,
                Some(&mut ctx),
            )?;
            let device: ID3D11Device = device.ok_or_else(|| {
                ClientError::Config("D3D11CreateDevice returned no device".into())
            })?;
            let ctx: ID3D11DeviceContext = ctx.ok_or_else(|| {
                ClientError::Config("D3D11CreateDevice returned no context".into())
            })?;

            let out1: IDXGIOutput1 = output.cast()?;
            let dup = out1.DuplicateOutput(&device)?;

            let staging_desc = D3D11_TEXTURE2D_DESC {
                Width: width,
                Height: height,
                MipLevels: 1,
                ArraySize: 1,
                Format: DXGI_FORMAT_B8G8R8A8_UNORM,
                SampleDesc: DXGI_SAMPLE_DESC { Count: 1, Quality: 0 },
                Usage: D3D11_USAGE_STAGING,
                BindFlags: 0,
                CPUAccessFlags: D3D11_CPU_ACCESS_READ.0 as u32,
                MiscFlags: 0,
            };
            let mut staging = None;
            device.CreateTexture2D(&staging_desc, None, Some(&mut staging))?;
            let staging = staging.ok_or_else(|| {
                ClientError::Config("staging texture allocation failed".into())
            })?;

            Ok(Self { _device: device, ctx, dup, staging, width, height })
        }
    }

    pub fn width(&self) -> u32 {
        self.width
    }
    pub fn height(&self) -> u32 {
        self.height
    }

    /// Wait up to `timeout_ms` for a new frame. `Ok(None)` = timeout (desktop
    /// unchanged). `Err` on access-lost/invalid-ownership → caller recreates.
    pub fn next_frame(&mut self, timeout_ms: u32) -> Result<Option<CaptureFrame>, ClientError> {
        unsafe {
            let mut info = DXGI_OUTDUPL_FRAME_INFO::default();
            let mut resource: Option<IDXGIResource> = None;
            match self
                .dup
                .AcquireNextFrame(timeout_ms, &mut info, &mut resource)
            {
                Ok(()) => {}
                Err(e) if e.code() == DXGI_ERROR_WAIT_TIMEOUT => return Ok(None),
                Err(e) => return Err(ClientError::Windows(e)),
            }
            let result = (|| -> Result<CaptureFrame, ClientError> {
                let tex: ID3D11Texture2D =
                    resource.ok_or_else(|| ClientError::Config("frame resource empty".into()))?.cast()?;
                self.ctx.CopyResource(&self.staging, &tex);
                let mut map = D3D11_MAPPED_SUBRESOURCE::default();
                self.ctx.Map(
                    &self.staging,
                    0,
                    D3D11_MAP_READ,
                    0,
                    Some(&mut map),
                )?;
                let mut bgra = vec![0u8; (self.width * self.height * 4) as usize];
                let row_bytes = (self.width * 4) as usize;
                for y in 0..self.height as usize {
                    let src = (map.pData as *const u8).add(y * map.RowPitch as usize);
                    let dst = bgra.as_mut_ptr().add(y * row_bytes);
                    std::ptr::copy_nonoverlapping(src, dst, row_bytes);
                }
                self.ctx.Unmap(&self.staging, 0);
                Ok(CaptureFrame {
                    bgra,
                    width: self.width,
                    height: self.height,
                    dirty_regions: info.TotalMetadataBufferSize,
                })
            })();
            let _ = self.dup.ReleaseFrame();
            result.map(Some)
        }
    }
}

/// How long a fresh duplicator gets to publish its first frame.
///
/// Desktop Duplication always hands over the current desktop immediately after
/// `DuplicateOutput`, so a duplicator that stays silent is not capturing: it is
/// a declared-but-unimplemented interface, which is a real case on NT systems
/// that are not Windows. Selection treats silence as "this path does not work
/// here" instead of starting a client that heartbeats and captures nothing.
const WARMUP_MS: u32 = 2000;

/// The DXGI backend, as a [`FrameSource`].
pub struct DxgiSource {
    dup: Duplicator,
    /// The frame the warm-up acquire produced, handed out first.
    warm: Option<CaptureFrame>,
}

impl DxgiSource {
    pub fn open(output_index: u32) -> Result<Self, ClientError> {
        let mut dup = Duplicator::new(output_index)?;
        match dup.next_frame(WARMUP_MS) {
            Ok(Some(frame)) => Ok(Self { dup, warm: Some(frame) }),
            Ok(None) => Err(ClientError::Config(format!(
                "duplicator opened but published no frame within {WARMUP_MS} ms"
            ))),
            Err(e) => Err(e),
        }
    }
}

impl FrameSource for DxgiSource {
    fn backend(&self) -> Backend {
        Backend::Dxgi
    }

    fn width(&self) -> u32 {
        self.dup.width()
    }

    fn height(&self) -> u32 {
        self.dup.height()
    }

    fn next_frame(&mut self) -> Result<Option<CaptureFrame>, ClientError> {
        if let Some(frame) = self.warm.take() {
            return Ok(Some(frame));
        }
        self.dup.next_frame(100)
    }
}

/// Size of the output DXGI would capture from, for diagnostics and probes.
///
/// Walks adapters rather than assuming adapter 0 drives a display: a laptop
/// with the panel on the second adapter is ordinary, and a probe that reports
/// the wrong desktop is worse than one that reports none.
pub fn primary_output_size() -> Result<(u32, u32), ClientError> {
    unsafe {
        let factory: IDXGIFactory1 = CreateDXGIFactory1()?;
        for i in 0.. {
            let Ok(adapter) = factory.EnumAdapters1(i) else { break };
            if let Ok(output) = adapter.EnumOutputs(0) {
                let desc = output.GetDesc()?;
                let w = (desc.DesktopCoordinates.right as i64
                    - desc.DesktopCoordinates.left as i64)
                    .max(0);
                let h = (desc.DesktopCoordinates.bottom as i64
                    - desc.DesktopCoordinates.top as i64)
                    .max(0);
                return Ok((w as u32, h as u32));
            }
        }
        Err(ClientError::Config("no DXGI output".into()))
    }
}
