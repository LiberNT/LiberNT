# Three Vajra Backup (`backup-three-vajra`)

This orphan branch stores clean snapshots and exact `git format-patch` diffs for the three graphics stack pillars prior to upstream defaults/reverts, so they can be inspected or re-introduced onto the latest `origin/master` without digging through historical branches.

Each pillar contains:
- `patches/` — original `git format-patch` commits (recommended for re-applying onto shared files)
- `files/` — full file snapshots preserving their original repository paths

---

## 01. BasicRender Software UMD/ICD & Four-Tier Dispatch (`01-basicrender-sw-icd/`)

- **Source branch / commit**: `backup-1210-wip` (`e6b14f86158`)
- **Key original commits**:
  - `9f0fe8eb603` — `[CMAKE][MESA][OOBE] Build LLVMpipe in-tree across all targets and retire OOBE MSI payload`
  - `db10527b6d3` — `[DXGKRNL][OPENGL32][VULKAN][WOW64] Enable multi-arch Lavapipe and unify software ICDs on BasicRender`
  - `15e395f18ec` — `[DIRECTX] Implement four-tier driver dispatch and decouple D3D12 backends`
- **Contents**:
  - BasicRender WDDM registration (`softgpu_root_reg.inf`): D3D10/11 (`softgpud3d.dll`), D3D12 (`softgpud3d12.dll`), OpenGL (`mesa_gallium.dll`), Vulkan (`lvp_icd.json` -> `vulkan_lvp.dll`), Native + WoW64.
  - Four-tier dispatch (`d3d12_main.c`, `native12_swapchain.cpp`, `d3d12vk/`, `d3d12vk.h`, `vulkan-1/loader.c`, `opengl32/icdload.c`, `dxgkrnl/d3dkmt.c`, `tier_dispatch.cpp`, `d3dkmt_soft_icd.c`).
  - Pre-removal Mesa/LLVMpipe in-tree default build wiring (`dll/opengl/mesa_gallium/`, `submodules/mesa-llvmpipe*`, `submodules/vulkan-loader-*`, `sdk/cmake/{config,wow64,arm64ec}.cmake`).
- **Status vs `origin/master` (2026-12-16)**:
  - The WDDM wiring (`softgpu_root_reg.inf`, `icdload.c`, `d3dkmt_soft_icd.c`, `d3d12vk`) is still present upstream.
  - Upstream turned off default in-tree LLVMpipe/Lavapipe builds in `05180ffac5b` / `6ddb79b21c9` due to ~590 MB image size (static LLVM linked across 4 DLLs x Native/WoW64), and in `320fd80562b` defaults to packaging prebuilt `softgpud3d.dll` + `softgpud3d12.dll` while keeping OpenGL/Vulkan software ICDs optional.

---

## 02. Legacy DirectX (D3D9 / D3D8 / DDraw) on D3D11 (`02-legacy-dx-on-d3d11/`)

- **Source branch / commit**: `exp/unified-sw-d3d-dwm` (`992af174622`)
- **Key original commits**:
  - `c468b42d5b4` — `[D3D9] Replace wined3d-backed d3d9 with pure COM D3D9/9Ex on D3D11`
  - `ef92743d314` — `[D3D8][D3DX9] Forward d3d8 to d3d9 and detach d3dx9 from d3dwine`
  - `0bef786c3cc` — `[DDRAW] Replace wined3d-backed ddraw with lightweight 2D runtime on D3D11`
  - `0b3fdfbd1e5` — D3D9 hardening (`D3D9DeviceLock`, `D3D9SwapRB10`, `DecodeFloatConstReg`, `ApplyAlphaTest`, `d3d9_apitest:hardening`)
- **Contents**:
  - Complete `dll/directx/wine/d3d9/`, `dll/directx/wine/d3d8/`, `dll/directx/wine/ddraw/` sources and `modules/rostests/apitests/d3d9/hardening.c`.
- **Status vs `origin/master` (2026-12-16)**:
  - Upstream restored WineD3D (`d3dwine.dll`) in `a955d816181` citing: missing `IDirect3D`–`IDirect3D7` interfaces in `ddraw.dll`, device creation/reset/window issues in `d3d8`/`d3d9`, and regressions in video renderers and `dxdiag`.

---

## 03. DX11-on-10 (D3D10 / 10.1 DDI-only UMD Support) (`03-dx11-on-10/`)

- **Source branch / commit**: `backup-1210-wip` / `gfx-ddi10-and-perf` (`9ecd8a7d073`)
- **Key original commit**:
  - `9ecd8a7d073` — `[D3D11][DXGI][D3D11_APITEST] Support D3D10/10.1 DDI-only UMDs (11-on-10)`
- **Contents**:
  - All 11 files from `9ecd8a7d073`: `d3d11/{d3d11_main.c,native.cpp,native_ddi10.inl}`, `dxgi/{adapter.c,dxgi.spec,dxgi_private.h,factory.c}`, `sdk/include/ddk/d3d10umddi.h`, and `modules/rostests/apitests/d3d11/{CMakeLists.txt,d3d10_ddi.c,testlist.c}`.
- **Status vs `origin/master` (2026-12-16)**:
  - Reverted along with PR #2088 in `52692241a2f`. This commit is self-contained and can be ported back independently of the DWM/swapchain perf changes in PR #2088.
