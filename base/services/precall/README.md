<!-- PROJECT: PreCall -->
<!-- LICENSE: GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later) -->
<!-- PURPOSE: PreCall desktop capture substitute on LiberNT (optional component) -->
<!-- COPYRIGHT: Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com> -->
# PreCall

Windows Recall's counterfactual as one optional component: the capture agent
streams this machine's desktop to a broker on the same machine, and the query
API serves a Recall-style timeline, search, Click-to-Do and web UI from the
captured screenshots and metadata. Both halves ship together, because a client
with no server captures nothing anyone can look at.

The server tier is here in full: store (the Recall-compatible `ukg.db` and
`si_*` semantic stores, encrypted object storage), broker (TLS ingestion) and
API (REST + WebSocket). The built web UI is in `web/` and served by the API.
The optional Python AI service is not in the image: without it the API uses its
built-in hash embedder, and an external service can be attached with
`--ai-url`.

## Optional component

Like Windows Recall, nothing is built or installed unless it is enabled:

```sh
./configure.sh -DENABLE_PRECALL=y    # or enable it in menuconfig
```

`ENABLE_PRECALL` is off by default and depends on a non-MSVC toolchain and on
i386, amd64 or arm64. It needs `cargo` with the matching Rust target in `PATH`:

| ARCH | Rust target |
|---|---|
| amd64 | `x86_64-pc-windows-gnu` |
| i386 | `i686-pc-windows-gnu` |
| arm64 | `aarch64-pc-windows-gnullvm` |

## What is installed, and what starts

| File | Role |
|---|---|
| `system32\precall-broker.exe` | TLS listener + ingestion; service `PrecallBroker` |
| `system32\precall-api.exe` | query API, and the web UI at `http://127.0.0.1:8080/`; service `PrecallApi` |
| `system32\precall-client.exe` | capture agent; service `Precall` |
| `system32\precall-probe.exe` | which capture/OCR/metadata APIs the image implements |
| `system32\precall\web\` | the built web UI served by the API |

`precall_reg.inf` registers the three automatic services. Nothing needs to be
configured: the defaults are the single-machine setup.

## Defaults (all on this machine)

| Setting | Default |
|---|---|
| Agent endpoint | `127.0.0.1:3390` |
| Broker listen | `127.0.0.1:3390` (loopback only) |
| API listen | `127.0.0.1:8080` (loopback only) |
| Web UI | `http://127.0.0.1:8080/` |
| Data | `%SystemDrive%\Precall\broker` (broker and API share it) |
| TLS | broker generates a self-signed certificate there on first start; the agent pins that file (`--pin-cert`) |
| Authentication | broker bound to loopback with no PSK configured accepts this machine's user; set `--psk` to require a paired token, and a non-loopback listen always requires one |
| Cadence | `3000` ms (Recall's collection cadence) |
| Audio | off |
| OCR | on where `Windows.Media.Ocr` exists; it is not in this tree yet, so the agent warns and `precall-probe` reports it |
| Exclusions | `credential manager`, `lockapp.exe`, plus the display-affinity gate |

To serve other machines instead, give the broker a PSK (`--psk`), bind it off
loopback (`--listen`), and enrol remote agents with the broker's fingerprint:
`precall-client enroll --server <host>:3390 --psk <token> --fingerprint <hex>`.

## Checking and running

```powershell
precall-probe --json             # capability report, no broker needed
precall-probe --require-capture  # exit 1 when no capture path exists
```

The timeline after a capture:
`GET http://127.0.0.1:8080/api/v1/clients`, then
`GET http://127.0.0.1:8080/api/v1/timeline?client=<id>`.

## Licensing and upstream

GPL-2.0-or-later, compatible with this tree's GPL-3.0-or-later. Third-party
code, listed in `media/doc/3rd Party Files.txt`. The services run in session 0;
whether a capture agent started by the SCM sees the interactive desktop on this
tree (session isolation) has not been verified.

AI tools (DeepSeek Harness) were used to write parts of the component; the PR
that added this directory states which parts and how they were tested.
