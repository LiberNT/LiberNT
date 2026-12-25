# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Targets of the main build whose include directories and definitions host_c_test(COMPONENT) can take
# COPYRIGHT:   Copyright 2026 LiberNT

set(HOSTWDK_COMPONENTS
    ntoskrnl lib_hal_smp dxgkrnl acpi afd atapi audioses autochk basicnic bdasup beep bootlib bootmgfw bootntfs bthmini bthusb cmbatt
    cmipci combase condrv d3d11 d3d12 d3dwine dnsapi dwmapi dwmcore dxgi dxgmms2 explorer fdtnode fltmgr framebuf ftfd
    hdaudbus hidusb ip iphlpapi lib_hal_acpi lib_hal_generic lntuas mmdevapi disk mountmgr msado15 msafd msv1_0 mup ndis netadaptercx
    nfs41_driver netapi32 ntdll ntfs ntfslib ntfslib_new_km oobe partmgr pci ramdisk rtl rxce sdbus sdport sercx2 setupapi softgpu
    softgpu_engine storport tcpip tpadhid usbasix usbaudio usbccgp usbhub usbohci usbport usbstor usbxhci user32
    uxtheme vc4kmt vhdmp wddm_bridge wdf01000 win32k winload wlansvc wevtsvc bcmgenet btrfs d3d12_apitest e1000e exfat ext4
    kdnet kd_usbnet lsasrv samsrv scsiport stornvme usbrndis videoprt vmbus rpcrt4 pcmcia fastfat wdfldr syssetup
    winlogon netio sffdisk sffp_sd classpnp pciidex btha2dp vbthhci ufx01000 rdbsslib services setuplib_static mscoree ks userenv hdaudio
    dbghelp opengl32 rdpserver umpnpmgr portcls wificx pcip)
    samsrv scsiport stornvme usbrndis videoprt vmbus wdmaud rpcrt4 pcmcia fastfat wdfldr sysaudio syssetup winlogon mmixer netio sffdisk sffp_sd classpnp pciidex btha2dp vbthhci ufx01000 rdbsslib setuplib_static mscoree wshtcpip)
