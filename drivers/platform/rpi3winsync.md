<!-- Copyright 2026 Ahmed Arif <arif193@gmail.com> -->

# Raspberry Pi 3 Windows 10 driver parity

`rpi3winsync/` preserves the files and directory layout from the
[`raspberrypi/windows-drivers`](https://github.com/raspberrypi/windows-drivers)
source snapshot from commit `88ee238c9debecce810d208cac1e5f36add3d2a1`,
tracked directly in the ReactOS repository.
That commit was upstream `master` when the snapshot was imported.
ReactOS adds adjacent `CMakeLists.txt` files that compile those synchronized
sources in place and headers below `reactos-compat/`. Necessary source-level
ABI adaptations must preserve the native path and use `__LIBERNT__` guards.

Select `Target platform -> Raspberry Pi 3` in `menuconfig` or configure with
`-DLNTCONFIG_PROFILE=rpi3`. The profile enables the common Pi boot payload,
Pi 3-specific boot bindings, current native Pi 3 targets, and validates this
source snapshot.

Every upstream Pi 3 driver project now has an adjacent ReactOS `CMakeLists.txt`.
The KMDF class extensions they depend on (`msgpioclx`, `spbcx`, `sercx2`) live
in `sdk/lib/drivers/wdf/cx` and are loaded on demand by `wdfldr` through the
`Control\Wdf\Kmdf\<Class>\Versions` registry routing.

## Sync policy

- Keep synchronized source edits minimal. Put ReactOS-only additions below
  `#ifdef __LIBERNT__` and retain replaced native code below
  `#ifndef __LIBERNT__`.
- Update the directly tracked snapshot from a reviewed upstream commit and
  record that commit in `media/doc/3rd Party Files.txt`. Review a snapshot
  update separately from the ReactOS compatibility delta.
- Put reusable Windows-contract work in ReactOS WDM, KMDF, PortCls, SDPORT, or
  future class-extension layers. Keep WPP generated-header substitutes and INF
  build metadata in the matching `reactos-compat/` subdirectory.
- A source listed here is a compatibility reference, not a claim that its
  Windows binary can run on ReactOS unchanged.

The upstream repository targets Windows 10 IoT Core and includes both 32-bit
and ARM64 Pi 3 configurations. Its root and per-driver license files remain
authoritative for the synced source.

## Parity map

| Pi 3 function | Windows 10 reference | ReactOS state |
| --- | --- | --- |
| Arasan SD/SDIO | `drivers/sd/bcm2836/bcm2836sdhc` (`sdport`) | Native `sdbus` BCM2847 backend; active in the profile. Miniport `bcm2836sdhc` runs on the Windows `sdport.h` miniport contract (ReactOS `sdport` speaks the Windows two-phase request protocol to it); `sdbus` keeps the boot controller by DriverVer ranking |
| Broadcom SDHost | `drivers/sd/bcm2836/rpisdhc` (`sdport`) | Native `sdbus` BCM2855 backend; active in the profile. Miniport `rpisdhc` runs on the same Windows `sdport` contract |
| DWC2 USB host | Not published in this repository | Native `usbdwc2`; active and boot-start only in the Pi 3 profile |
| LAN951x Ethernet | No NIC miniport in this repository | Native USB `smsc95xx` behind DWC2; active in the profile |
| CYW43430 Wi-Fi | Firmware/BSP integration, not a matching driver source here | Native `cyw43455sdio` plus `cyw43455`; active in the profile |
| GPIO | `drivers/gpio/bcm2836` | Built as `bcmgpio` on the ReactOS `msgpioclx` class extension (controller PnP/power, bank interrupts, IO-pin connections); GpioInt consumers get secondary GSIVs from `HalPrivateDispatchTable.HalAllocateGsivForSecondaryInterrupt`; `msgpioclx` registers through `HalSetSystemInformation(HalRegisterSecondaryInterruptInterface)`, resolves pins through the resource hub and dispatches via `KeDispatchSecondaryInterrupt` |
| I2C | `drivers/i2c/bcm2836` | Built as `bcmi2c` on the ReactOS `spbcx` class extension; hardware validation pending |
| SPI and AUX SPI | `drivers/spi/bcm2836`, `drivers/spi/bcmauxspi` | Built as `bcmspi` and `bcmauxspi` on the ReactOS `spbcx` class extension; hardware validation pending |
| PL011 UART | `drivers/uart/bcm2836/serPL011` | Built as `SerPL011` on the ReactOS `sercx2` class extension (PIO transmit/receive, wait mask, timeouts, purge); hardware validation pending |
| Mini UART | `drivers/uart/bcm2836/miniUart` | Built as `pi_miniuart` with ReactOS source guards; hardware validation pending |
| PWM | `drivers/pwm/bcm2836` | Built as `bcm2836pwm`; DMA/interrupt hardware validation pending |
| Mailbox | `drivers/mailbox/bcm2836` | Built unchanged as `rpiq`; hardware/runtime validation pending |
| VCHIQ | `drivers/misc/vchiq` | Build adapters present for the driver and kernel DLLs; firmware/runtime validation pending |
| WaveRT audio | `drivers/audio/bcm2836` | Reference pending PortCls/WaveRT and mailbox/VCHIQ parity |

`drivers/RpiLanPropertyChange/bcm2836` is a user-mode configuration service,
not the Raspberry Pi 3 Ethernet driver. Pi 4-only `bcm2711` sources are also
outside this profile's parity scope even though they remain in the exact
upstream snapshot.

## Pi 4 audio

Pi 4 Model B HDMI0 audio reuses `drivers/wdm/audio/drivers/rpi5hdmi`;
it is not a second HDMI driver. HDMI0 is the micro-HDMI connector nearest
USB-C power. The backend obtains HDMI, DVP and DMA40 resources from the
firmware device tree, uses DMA12/DREQ10 and translates peripheral addresses
through the BCM2711 DMA window. The supported native format is stereo
48 kHz, 16-bit PCM.

On ACPI boots, `rpiq` exposes the `RPIQ\RPI4HDMI` PnP child when the native
HDMI0 node is enabled, or when that node is explicitly disabled and the
Pi 4 firmware-KMS node is enabled. Ancestors must be enabled in both cases.
The image selects the public
[Pi 4 FKMS overlay](https://github.com/raspberrypi/linux/blob/rpi-6.6.y/arch/arm/boot/dts/overlays/vc4-fkms-v3d-pi4-overlay.dts);
the captured firmware DT confirms native HDMI0 is disabled while
`raspberrypi,rpi-firmware-kms-2711` is enabled. The shared HDMI INF binds the
child automatically; no root-device installation command is required.
On DT-only boots the HAL enumerates enabled native HDMI0 and the same INF
binds `FDT\brcm_bcm2711-hdmi0` instead. The mailbox driver does not create an
additional child on that path.

Check that a fresh image exposes both Pi 4 audio endpoints with:

```cmd
rpiaudiotest --require-pi4
```

The unchanged read-only regression failed on the unfixed Pi with one headphone
endpoint and no HDMI endpoint, then passed after rebooting with the corrected
drivers: one HDMI endpoint, one headphone endpoint, the new PnP child present
and `rpi5hdmi` running. An initial enabled-native-node-only attempt failed on
the same board. Host coverage now includes firmware-KMS ownership, disabled
ancestors, faulted and missing nodes, DT-only enumeration and child-creation
cleanup. The hardware run used reversible driver staging and a separate lab
INF, not a fresh-image boot; no manual root-device installer was invoked.
The rebuilt image's driver, INF and regression payloads match the build
artifacts. The operator subsequently reflashed that image, booted it and
confirmed that both audio outputs work on the fresh image.

After automatic binding, one-second HDMI playback at 48 kHz completed with
192000 bytes and headphone playback at 44.1 kHz completed with 176400 bytes.
Open, prepare, write, reset, unprepare and close all returned success on both
outputs. The operator confirmed both outputs audibly. Original next-boot
driver paths were restored and the separate lab INF was removed after the
staged run, before the subsequent reflash.

An earlier manual root-device installation reached the desktop after a cold
boot; one-second playback completed with 192000 bytes and audible HDMI output.
That does not validate automatic installation. The first hot installation
stopped during critical-process termination; its cause remains unresolved.
Test with HDMI0 connected and firmware video
active: headless/unpowered HDMI initialization and Pi 4 jack-change
notifications remain unverified or unimplemented.

The headphone backend reuses the synchronized PWM and WaveRT drivers,
`bcm2836pwm` and `rpiwav`. Its BCM2711 adapter selects PWM1, legacy DMA0
and DREQ1 from firmware resources rather than the Pi 3 DMA11/PWM0 setup.
It requires firmware to permit DMA0, route DREQ1 to PWM1 and configure
GPIO40/41 for PWM1. Unsuitable or active resources fail initialization
without changing pin functions or taking over a busy DMA channel.
The shared mailbox transport requests the Pi 4 PWM clock at 125 MHz with a
range of 2835 and restores its previous state after playback, including
rollback on partial failure. This preserves the sample interval of the Pi 3
100 MHz/range-2268 setup. PCM conversion uses the negotiated range.
This firmware reports a disabled PWM clock with both requested and measured
rates zero. A bounded set/measure/restore test confirmed that this is a valid
initial state; a 100 MHz request actually measured approximately 107.143 MHz.
Playback with the 125 MHz request measured approximately 125 MHz.
Native headphone PCM is stereo 44.1 kHz, 16-bit; integer clock-configuration
IOCTLs are unsupported on this firmware-managed backend.

Resource, pin and DMA facts come from the
[BCM2711 peripheral specification](https://datasheets.raspberrypi.com/bcm2711/bcm2711-peripherals.pdf)
and the public Raspberry Pi firmware device-tree bindings. Clock messages use
the documented
[mailbox property interface](https://github.com/raspberrypi/firmware/wiki/Mailbox-property-interface).
No Linux implementation is copied.

Enumerate wave outputs before selecting an index:

```cmd
C:\rpiaudiotest.exe
C:\rpiaudiotest.exe --play 0 48000
C:\rpiaudiotest.exe --play 1 44100
C:\rpiaudiotest.exe --play headphones 44100
C:\rpiaudiotest.exe --play-trace headphones 44100
C:\rpiaudiotest.exe --pwm-clock
```

Indices can change between runs. The `headphones` selector requires a unique
Raspberry Pi Speaker endpoint. `--play-trace` temporarily enables the debug
filter and debug privilege, measures the active PWM clock during playback,
then restores the filter and privilege. `--pwm-clock` is read-only.
The utility checks bounded playback, completion, position and cleanup.
API completion alone establishes neither audibility nor complete hardware
playback. Production-source host tests cover HDMI platform/resource logic
and PWM clock messages, errors, clamping, rollback and repeated ownership.
The clock regression fails without rollback and passes with the fix.
Buffer-validation regressions also pin the shared wave client's two-packet
request and a nonzero priming threshold. Real Pi 4 boots enumerate both
endpoints, and repeated headphone open/play/reset/close operations now return
success. Clear headphone playback additionally depends on a separate common
Core Audio WaveRT packet-feeder fix; the driver-only change does not contain
it. Without that fix, the feeder inserts silence before waking its producer
and headphone playback stutters. With the separate Core Audio fix installed,
two normal WinMM headphone replays remained clear after a cold boot, HDMI
playback remained audible, and the PWM clock returned to its original
disabled state with requested and measured rates zero.

The headphone endpoint has no hardware volume control. Software endpoint
master-volume and mute support belongs in Core Audio and remains separate
work; working application/session volume does not establish working master
volume. Initialization failures retain their status and log the actual
buffer parameters instead of invoking a debug breakpoint.
A frozen software shutdown remains unresolved; use a cold boot
when loading another driver candidate rather than treating shutdown as fixed.
ARM64 audio targets and the amd64/i386 utility build; all three driver audio
host tests pass.
Headphone teardown stress, Pi 3 regression testing and a Windows 11 API
baseline are not yet established.

## Pi 4 networking

Generic ARM64 images now include `bcmgenet` for `ACPI\BCM6E4E`, plus the
`cyw43455sdio` transport, `cyw43455` miniport and their firmware. This does
not enable the unrelated Raspberry Pi graphics or platform-driver profile.
GENET is built on 64-bit targets with the existing KMDF 1.33 and NetAdapterCx
2.3 client libraries. Its C build uses Microsoft-compatible inline linkage;
the disabled TraceLogging provider leaves some upstream locals unused.

The GENET source has small, shared correctness fixes rather than preserving
the defective native paths: PHY initialization errors propagate, receive
cleanup visits only successfully allocated buffers, the DMA address limit
initializes the whole `PHYSICAL_ADDRESS`, cancellation halts transmission and
returns both rings without waiting for descriptor progress, and DPC draining
runs outside spin locks during queue stop. These are not LiberNT-specific
ABI adaptations. The original hardware halt sequence is retained.

The contracts come from Microsoft's documentation for
[WdfMemoryCreate](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfmemory/nf-wdfmemory-wdfmemorycreate),
[packet-queue cancellation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/netpacketqueue/nc-netpacketqueue-evt_packet_queue_cancel),
[packet-queue stop](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/netpacketqueue/nc-netpacketqueue-evt_packet_queue_stop)
and [KeFlushQueuedDpcs](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-keflushqueueddpcs).
Host regressions exercise the production callbacks, including partial
allocation, stalled transmit progress, queued notifications and repeated
cleanup. They do not prove DMA quiescence or real-hardware networking.

The first fresh-image Pi 4 boot reached both CYW firmware initialization and
GENET/NetAdapterCx initialization, then faulted through a null
`AllocateCommonBufferVector` callback. The ARM HAL now supplies vector
allocation, lookup, individual release and vector teardown, using its tracked
common-buffer allocator and translating logical address bounds through the
device's ACPI DMA windows. Partial allocation failure releases only owned
buffers. Default flags, node zero or an unspecified node, and cached/noncached
requests are supported; other flags, nodes and cache types return
`STATUS_NOT_SUPPORTED`. Existing HAL coherency policy determines the actual
CPU mapping.

The same boot exposed NetAdapterCx reading the system-managed RX union arm
for driver-owned buffers. Verifier and capability consumers now select that
arm only for system allocation, as defined by the published NetAdapterCx SDK
`NET_ADAPTER_RX_CAPABILITIES`. Production-code host regressions reproduce the
invalid-enum read and the advertised-but-null DMA callbacks before their fixes,
and exercise DMA address bounds, rollback and individual-buffer ownership.
The DMA callback signatures come from Microsoft's
[DMA_OPERATIONS](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_dma_operations)
and [AllocateCommonBufferVector](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nc-wdm-pallocate_common_buffer_vector)
documentation. With both fixes deployed, the Pi reaches the desktop.

EDK2 exposes the Arasan Wi-Fi controller through
`Dsdt.asl` -> `GpuDevs.asl` -> `Sdhc.asl`, with hardware ID `BCM2847`.
Keep the firmware's default SD routing to eMMC2; routing the SD slot to Arasan
disconnects Wi-Fi. The existing Wi-Fi NVRAM payload is byte-identical to the
vendor file shared by Pi 4 Model B and Pi 5 Model B; its provenance is in
`drivers/network/dd/cyw43455/fw/WHENCE`. Firmware notices accompany the blobs.

Real Pi 4 testing confirms both adapters appear, GENET reports a 1 Gbit/s link,
and Wi-Fi can associate, obtain an IPv4 lease, resolve DNS and ping an internet
host. Optional-component downloads also work after replacing the TLS DLL.
Previously BITS stopped with exit code 1067: Mbed TLS assumed ARM crypto
instructions were present on Windows and faulted during TLS random-generator
initialization. A Windows processor-feature check selects the software AES
fallback on this Pi; the replacement DLL is hardware-tested.
Ethernet now obtains its firmware MAC and a DHCP lease on the real Pi 4.
The Ethernet fix publishes a captured firmware device tree even when
ACPI enumerates the devices, without creating duplicate DT devices. If GENET's
MAC registers contain an invalid address, the driver reads `mac-address`, then
`local-mac-address`, from the matching GENET node at its translated MMIO address.
[EDK2's Raspberry Pi FDT driver](https://github.com/tianocore/edk2-platforms/blob/master/Platform/RaspberryPi/Drivers/FdtDxe/FdtDxe.c)
populates `mac-address` using the board firmware's MAC query. This fallback needs
the firmware to publish a DT; ACPI-only boots still require valid MAC registers.
Missing or invalid factory addresses fail initialization explicitly; configured
overrides must also be nonzero unicast addresses. Host regressions cover recovery,
invalid properties, preserved ACPI enumeration and unsigned MAC register packing.
The boot log confirms firmware MAC recovery. With Wi-Fi disconnected, wired
gateway and internet pings each returned four replies with no loss, and DNS
resolution succeeded. Only the kernel and GENET driver were replaced; raw NTFS
read-back verified both, with 3,304 other OS files and the boot partition unchanged.
Adapter stop/restart, unplugged-link shutdown, sustained transfers and a
Windows 11 baseline also remain untested. These results use the firmware's
3 GB RAM limit. Disabling it also crashes ordinary boots, not just boots with
the USB network debugger; that failure remains unresolved.

The disk images of the ARM64 Raspberry Pi profiles include a separate
`LiberNT (screen boot log)` boot entry (`BOOTLOADER_SCREEN_LOG_ENTRY`).
It preserves the normal default and uses `KDWATCHDOG=0 DEBUGPORT=SCREEN`, verbose
driver loading and no inherited debugger settings. It uses the kernel's debug
output infrastructure without selecting a USB/network or serial debugger
transport. Confirm this entry boots with the 3 GB cap before disabling the cap
to capture the unrestricted-memory failure. BCD generation is tested, and the
screen-log entry boots to the Pi desktop with the 3 GB cap enabled. An uncapped
run using this entry is still pending.

The hardware boot log also exposed a signed-shift UBSAN report while programming
the broadcast MAC filter. Filter packing now shifts an unsigned value; the host
regression exercises the production filter callback with broadcast, high-bit
unicast and multicast addresses, including the first and last filter slots.
It checks register data, unaffected slots and preserved control bits under UBSAN.

The porting loop is contract-first: build one selected upstream driver, record
the first missing or incompatible Windows contract, improve that ReactOS
subsystem, and keep only the smallest device-specific delta needed afterward.
