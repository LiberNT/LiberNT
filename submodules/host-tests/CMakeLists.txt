# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/CMakeLists.txt
# PURPOSE:     Host-native test suite build configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.16)
project(reactos_host_tests LANGUAGES C)
include(CTest)
get_filename_component(LIBERNT_HOST_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include(hostwdk/hostwdk.cmake)
# Older branches still use the previous names
set(REACTOS_HOST_SOURCE_ROOT ${LIBERNT_HOST_SOURCE_ROOT})
set(REACTOS_BINARY_DIR ${LIBERNT_BINARY_DIR})
host_c_test(NAME hostwdk.complete_twice SOURCE hostwdk/t_complete_twice.c)
host_c_test(NAME hostwdk.printf SOURCE hostwdk/t_printf.c)

if(BUILD_TESTING)
    add_subdirectory(aclui)
    add_subdirectory(audio)
    add_subdirectory(pclm)
    add_subdirectory(battery)
    add_subdirectory(cmdutils)
    add_subdirectory(netapi32)
    add_subdirectory(netsh)
    add_subdirectory(cmd)
    add_subdirectory(condrv)
    add_subdirectory(fltmgr)
    add_subdirectory(lxcore)
    add_subdirectory(serialdrv)
    add_subdirectory(lsasrv)
    add_subdirectory(samsrv)
    add_subdirectory(secur32)
    add_subdirectory(iphlpapi)
    add_subdirectory(tcpip)
    add_subdirectory(taskmgr)
endif()

option(HOST_TEST_MMCC "Build native memory-manager and cache-manager tests" ON)
option(HOST_TEST_MM_STACK "Build native memory-manager stack tests" ON)
option(HOST_TEST_KE "Build native kernel executive tests" ON)
option(HOST_TEST_IOMGR "Build native I/O manager tests" ON)
option(HOST_TEST_CMFLUSHER "Build native registry lazy flusher tests" ON)
option(HOST_TEST_CONFIG "Build native configuration manager tests" ON)
option(HOST_TEST_NTDLL "Build native NT loader and runtime tests" ON)
option(HOST_TEST_RTL "Build native kernel runtime library tests" ON)
option(HOST_TEST_FSRTL "Build native file system runtime library tests" ON)
option(HOST_TEST_FTP "Build native FTP client tests" ON)
option(HOST_TEST_ITSS "Build native help file reader tests" ON)
option(HOST_TEST_GETMAC "Build native getmac tests" ON)
option(HOST_TEST_JSCRIPT "Build native JScript engine tests" ON)
option(HOST_TEST_POWERSHELL "Build native Windows PowerShell launcher tests" ON)
option(HOST_TEST_WSHTCPIP "Build native TCP/IP Winsock helper tests" ON)
option(HOST_TEST_NSI "Build native network store interface tests" ON)
option(HOST_TEST_TDILIB "Build native TDI helper library tests" ON)
option(HOST_TEST_LNTEXPAND "Build native storage expander tests" ON)
option(HOST_TEST_DEFRAG "Build native drive optimization tests" ON)
option(HOST_TEST_MKDISKIMG "Build native disk image creator tests" ON)
option(HOST_TEST_FATTEN "Build native FAT image creator tests" ON)
option(HOST_TEST_MKHIVE "Build native registry hive maker tests" ON)
option(HOST_TEST_BOOTDATA "Build native boot registry data tests" ON)
option(HOST_TEST_NTFSWIM "Build native WIM backed NTFS volume tests" ON)
option(HOST_TEST_RDSCRATCH "Build native boot RAM volume write space tests" ON)
option(HOST_TEST_WIMEXTRACT "Build native WIM image extraction tests" ON)
option(HOST_TEST_SERENUM "Build native serial mouse PnP tests" ON)
option(HOST_TEST_LIBERPY "Build native Pinyin input method tests" ON)
option(HOST_TEST_I8042 "Build native PS/2 controller tests" ON)
option(HOST_TEST_ACPI "Build native firmware table tests" ON)
option(HOST_TEST_HALTIME "Build native HAL time arithmetic tests" ON)
option(HOST_TEST_HALEXT "Build native HAL extension tests" ON)
option(HOST_TEST_HALGSI "Build native HAL interrupt line shape tests" ON)
option(HOST_TEST_CI "Build native image signature tests" ON)
option(HOST_TEST_KSECDD "Build native kernel security driver tests" ON)
option(HOST_TEST_USBEHCI "Build native EHCI register layout tests" ON)
option(HOST_TEST_GPIO "Build native GPIO controller tests" ON)
option(HOST_TEST_BUILDSYS "Build native build system tests" ON)
option(HOST_TEST_SPB "Build native SPB controller driver tests" ON)
option(HOST_TEST_I2CHID "Build native Serial IO I2C to Resource Hub to I2C-HID chain tests" ON)
option(HOST_TEST_SDBUS "Build native SD bus driver tests" ON)
option(HOST_TEST_CYW43455 "Build native CYW43455 Wi-Fi miniport tests" ON)
option(HOST_TEST_APPLAUNCH "Build native application disk launcher tests" ON)
option(HOST_TEST_NSLOOKUP "Build native nslookup tests" ON)
option(HOST_TEST_NWIFI "Build native Wi-Fi filter tests" ON)
option(HOST_TEST_MRVLWIFI "Build native Marvell Wi-Fi miniport tests" ON)
option(HOST_TEST_OOBEAPPS "Build native first-boot component tests" ON)
option(HOST_TEST_MSADO15 "Build native ADO tests" ON)
option(HOST_TEST_MSCTF "Build native text services tests" ON)
option(HOST_TEST_MSCOREE "Build native .NET runtime shim tests" ON)
option(HOST_TEST_MSGINA "Build native sign-in screen tests" ON)
option(HOST_TEST_MSTSC "Build native Remote Desktop client tests" ON)
option(HOST_TEST_RDPSERVER "Build native RDP server tests" ON)
option(HOST_TEST_UMPNPMGR "Build native Plug and Play service tests" ON)
option(HOST_TEST_CRT "Build native C runtime stack probe tests" ON)
option(HOST_TEST_MBEDTLS "Build native Mbed TLS dispatch tests" ON)
option(HOST_TEST_NDIS "Build native NDIS WDI tests" ON)
option(HOST_TEST_EVENTLOG "Build native event log service tests" ON)
option(HOST_TEST_DHCPCSVC "Build native DHCP client tests" ON)
option(HOST_TEST_NLASVC "Build native network location awareness tests" ON)
option(HOST_TEST_MSWSOCK "Build native name service provider tests" ON)
option(HOST_TEST_DNSAPI "Build native DNS API tests" ON)
option(HOST_TEST_LNTWEB "Build native web view page script tests" ON)
option(HOST_TEST_IEXPLORE "Build native web browser helper tests" ON)
option(HOST_TEST_EXPLORER "Run native shell taskbar tests" ON)
option(HOST_TEST_DISKMGMT "Build native Disk Management theme tests" ON)
option(HOST_TEST_GDIPLUS "Build native GDI+ tests" ON)
option(HOST_TEST_MFPLAT "Build native Media Foundation platform tests" ON)
option(HOST_TEST_DXVA2 "Build native Direct3D 9 video acceleration tests" ON)
option(HOST_TEST_CDD "Build native display driver tests" ON)
option(HOST_TEST_NTFS "Run native NTFS metadata and paging tests" ON)
option(HOST_TEST_EXT4 "Build native ext4 driver core tests" ON)
option(HOST_TEST_USB "Build native USB host controller tests" ON)
option(HOST_TEST_DMUSIC "Build native DirectMusic tests" ON)
option(HOST_TEST_MSI "Build native installer database tests" ON)
option(HOST_TEST_WINMM "Build native multimedia API tests" ON)
option(HOST_TEST_WINTYPES "Build native Windows Runtime property value tests" ON)
option(HOST_TEST_JXR "Build native JPEG XR decoder tests" ON)
option(HOST_TEST_XINPUT "Build native XInput controller tests" ON)
option(HOST_TEST_VKD3D "Build native vkd3d tests" ON)
option(HOST_TEST_DXGKRNL "Build native DirectX graphics kernel tests" ON)
option(HOST_TEST_BOOTLOADER "Build native boot loader tests" ON)
option(HOST_TEST_APPLEAGX "Build native Apple graphics firmware data tests" ON)
option(HOST_TEST_RPCRT4 "Build native RPC runtime tests" ON)
option(HOST_TEST_COMBASE "Build native COM activation tests" ON)
option(HOST_TEST_SETUP "Build native setup tests" ON)
option(HOST_TEST_COMCTL32 "Build native common controls tests" ON)
option(HOST_TEST_SYSTEMSETTINGS_CONTRAST "Build native Settings contrast theme tests" ON)
option(HOST_TEST_KDNET "Build native network debugger tests" ON)
option(HOST_TEST_REDIRECTION "Build native window redirection tests" ON)
option(HOST_TEST_MMDEVAPI "Build native audio device tests" ON)
option(HOST_TEST_DBGHELP "Build native debug help library tests" ON)
option(HOST_TEST_PCI "Build native PCI bus driver tests" ON)
option(HOST_TEST_PCMCIA "Build native PCMCIA bus driver tests" ON)
option(HOST_TEST_MOUNTMGR "Build native mount manager tests" ON)
option(HOST_TEST_COMPOSITION "Build native window surface tests" ON)
option(HOST_TEST_D3D11 "Build native Direct3D 11 runtime tests" ON)
option(HOST_TEST_D3D12 "Build native Direct3D 12 runtime tests" ON)
option(HOST_TEST_SERVICES "Build native service manager tests" ON)
option(HOST_TEST_BEEP "Build native beep driver tests" ON)
option(HOST_TEST_MONITOR "Build native monitor driver tests" ON)
option(HOST_TEST_RAMDISK "Build native RAM disk driver tests" ON)
option(HOST_TEST_PARTMGR "Build native partition manager tests" ON)
option(HOST_TEST_MUP "Build native multiple UNC provider tests" ON)
option(HOST_TEST_FASTFAT "Build native FAT file system driver tests" ON)
option(HOST_TEST_WDFLDR "Build native WDF loader tests" ON)
option(HOST_TEST_WDF01000 "Build the KMDF framework host tests" ON)
option(HOST_TEST_VIDEOPRT "Build native video port tests" ON)
option(HOST_TEST_HDAUDIO "Build native HD Audio driver tests" ON)
option(HOST_TEST_NETIO "Build native network I/O tests" ON)
option(HOST_TEST_ATAPI "Build native ATA port driver tests" ON)
option(HOST_TEST_DISK "Build native disk class driver tests" ON)
option(HOST_TEST_MSAFD "Build native socket provider tests" ON)
option(HOST_TEST_SFFDISK "Build native SD storage driver tests" ON)
option(HOST_TEST_VHDMP "Build native virtual hard disk driver tests" ON)
option(HOST_TEST_LNTUAS "Build native USB Attached SCSI driver tests" ON)
option(HOST_TEST_SDPORT "Build the SD port driver host tests" ON)
option(HOST_TEST_NFS "Build native NFS redirector tests" ON)
option(HOST_TEST_NPFS "Build native named pipe file system tests" ON)
option(HOST_TEST_WIN32K "Build native win32k tests" ON)
option(HOST_TEST_CLASSPNP "Build native storage class driver library tests" ON)
option(HOST_TEST_PCIIDEX "Build native IDE controller driver tests" ON)
option(HOST_TEST_SCSIPORT "Build native SCSI port driver tests" ON)
option(HOST_TEST_CDROM "Build native CD-ROM class driver tests" ON)
option(HOST_TEST_PARPORT "Build native parallel port driver tests" ON)
option(HOST_TEST_CDFS "Build native CD-ROM file system tests" ON)
option(HOST_TEST_UDFS "Build native UDF file system tests" ON)
option(HOST_TEST_STORPORT "Build native storage port driver tests" ON)
option(HOST_TEST_SERIAL "Build native serial enumerator driver tests" ON)
option(HOST_TEST_BLUETOOTH "Build native Bluetooth driver tests" ON)
option(HOST_TEST_EXFAT "Build native exFAT driver tests" ON)
option(HOST_TEST_BTRFS "Build native Btrfs driver tests" ON)
option(HOST_TEST_RDBSS "Build native RDBSS library tests" ON)
option(HOST_TEST_SYSTEMSETTINGS "Build native Settings UI tests" ON)
option(HOST_TEST_SHELL32 "Build native shell tests" ON)
option(HOST_TEST_WLANAPI "Build native wireless LAN API tests" ON)
option(HOST_TEST_CALC "Build native calculator tests" ON)
option(HOST_TEST_WMI "Build native WMI periodic capture tests" ON)
option(HOST_TEST_TASKMGR_USERS "Build native Task Manager session action tests" ON)
option(HOST_TEST_SETUPAPI "Build native device installation library tests" ON)
option(HOST_TEST_WININET "Build native Internet client library tests" ON)
option(HOST_TEST_PO "Build native power manager tests" ON)
option(HOST_TEST_WINDOWSCODECS "Build native imaging library tests" ON)
option(HOST_TEST_USRMGR "Build native user manager tests" ON)
option(HOST_TEST_EXPLORERFRAME "Build native explorer frame tests" ON)
option(HOST_TEST_RHPROXY "Build the Resource Hub proxy driver host tests" ON)
option(HOST_TEST_SHELLMENU "Build native shell menu tests" ON)
option(HOST_TEST_NCRYPT "Build native key storage library tests" ON)
option(HOST_TEST_CRYPT32 "Build native certificate library tests" ON)
option(HOST_TEST_MSRLE32 "Build native run length video codec tests" ON)
option(HOST_TEST_USERENV "Build native user environment library tests" ON)
option(HOST_TEST_MSXML3 "Build native XML parser tests" ON)
option(HOST_TEST_WBEMPROX "Build native WMI object tests" ON)
option(HOST_TEST_ODBC32 "Build native ODBC driver manager tests" ON)
option(HOST_TEST_MSADP32 "Build native MS ADPCM codec tests" ON)
option(HOST_TEST_L3CODECA "Build native MP3 codec tests" ON)
option(HOST_TEST_MSACM32 "Build native audio compression manager tests" ON)
option(HOST_TEST_MSG711 "Build native G.711 codec tests" ON)
option(HOST_TEST_DMBAND "Build native DirectMusic band tests" ON)
option(HOST_TEST_DMSYNTH "Build native DirectMusic synthesizer tests" ON)
option(HOST_TEST_WLDAP32 "Build native directory client tests" ON)
option(HOST_TEST_WINTRUST "Build native trust provider tests" ON)
option(HOST_TEST_MCICDA "Build native CD audio driver tests" ON)
option(HOST_TEST_MCIAVI32 "Build native video player tests" ON)
option(HOST_TEST_MCIWAVE "Build native wave player tests" ON)
option(HOST_TEST_HHCTRL "Build native HTML Help viewer tests" ON)
option(HOST_TEST_AMSTREAM "Build native multimedia stream library tests" ON)
option(HOST_TEST_QUARTZ "Build native DirectShow filter tests" ON)
option(HOST_TEST_QCAP "Build native DirectShow capture library tests" ON)
option(HOST_TEST_ROMETADATA "Build native metadata library tests" ON)
option(HOST_TEST_AVIFIL32 "Build native AVI file library tests" ON)
option(HOST_TEST_APPHELP "Build native application compatibility library tests" ON)
option(HOST_TEST_KEYBOARD "Build native keyboard layout tests" ON)
option(HOST_TEST_SHELLLINK "Build native shell link tests" ON)
option(HOST_TEST_WSHOM "Build native script host object tests" ON)
option(HOST_TEST_SHELLEXECUTE "Build native tests of the start of programs" ON)
option(HOST_TEST_KERNELBASE "Build native kernelbase tests" ON)
option(HOST_TEST_WINDOWS_STORAGE "Build native file system folder tests" ON)
option(HOST_TEST_DESK "Build native display control panel tests" ON)
option(HOST_TEST_HAL "Build native HAL DMA tests" ON)
option(HOST_TEST_AFUNIX "Build native local stream transport tests" ON)
option(HOST_TEST_WS2_32 "Build native Windows Sockets library tests" ON)
option(HOST_TEST_AFD "Build native socket driver tests" ON)
option(HOST_TEST_SYSSETUP "Build native system setup tests" ON)
option(HOST_TEST_INTL "Build native regional settings panel tests" ON)
option(HOST_TEST_PS "Build native process manager tests" ON)

if(BUILD_TESTING AND HOST_TEST_EVENTLOG)
    add_subdirectory(eventlog)
endif()

if(BUILD_TESTING AND HOST_TEST_DHCPCSVC)
    add_subdirectory(dhcpcsvc)
endif()

if(BUILD_TESTING AND HOST_TEST_NLASVC)
    add_subdirectory(nlasvc)
endif()

if(BUILD_TESTING AND HOST_TEST_MSWSOCK)
    add_subdirectory(mswsock)
endif()

if(BUILD_TESTING AND HOST_TEST_DNSAPI)
    add_subdirectory(dnsapi)
endif()

if(BUILD_TESTING AND HOST_TEST_LNTWEB)
    add_subdirectory(lntweb)
endif()

if(BUILD_TESTING AND HOST_TEST_IEXPLORE)
    add_subdirectory(iexplore)
endif()

if(BUILD_TESTING AND HOST_TEST_EXPLORER)
    add_subdirectory(explorer)
endif()

if(BUILD_TESTING AND HOST_TEST_GDIPLUS)
    add_subdirectory(gdiplus)
endif()

if(BUILD_TESTING AND HOST_TEST_MFPLAT)
    add_subdirectory(mfplat)
endif()

if(BUILD_TESTING AND HOST_TEST_DXVA2)
    add_subdirectory(dxva2)
endif()

if(BUILD_TESTING AND HOST_TEST_SHELL32)
    add_subdirectory(shell32)
endif()

if(BUILD_TESTING AND HOST_TEST_WLANAPI)
    add_subdirectory(wlanapi)
endif()

if(BUILD_TESTING AND HOST_TEST_CDD)
    add_subdirectory(cdd)
endif()

if(BUILD_TESTING AND HOST_TEST_NTFS)
    add_subdirectory(ntfs)
endif()

if(BUILD_TESTING AND HOST_TEST_EXT4)
    add_subdirectory(ext4)
endif()

if(BUILD_TESTING AND HOST_TEST_USB)
    add_subdirectory(usb)
endif()

if(BUILD_TESTING AND HOST_TEST_DXGKRNL)
    add_subdirectory(dxgkrnl)
    add_subdirectory(gdi32)
    add_subdirectory(dwmapi)
    add_subdirectory(opengl32)
    add_subdirectory(libwine)
endif()

if(BUILD_TESTING AND HOST_TEST_BOOTLOADER)
    add_subdirectory(bootloader)
endif()

if(BUILD_TESTING AND HOST_TEST_APPLEAGX)
    add_subdirectory(appleagx)
endif()

if(BUILD_TESTING AND HOST_TEST_CALC)
    add_subdirectory(calc)
endif()

if(BUILD_TESTING AND HOST_TEST_NDIS)
    add_subdirectory(ndis)
endif()

if(BUILD_TESTING AND HOST_TEST_ACPI)
    add_subdirectory(acpival)
    add_subdirectory(acpirouting)
    add_subdirectory(acpiids)
    add_subdirectory(acpica)
endif()

if(BUILD_TESTING AND HOST_TEST_HALTIME)
    add_subdirectory(haltime)
endif()

if(BUILD_TESTING AND HOST_TEST_HALEXT)
    add_subdirectory(halext)
endif()

if(BUILD_TESTING AND HOST_TEST_HALGSI)
    add_subdirectory(halgsi)
endif()

if(BUILD_TESTING AND HOST_TEST_CI)
    add_subdirectory(ci)
endif()

if(BUILD_TESTING AND HOST_TEST_KSECDD)
    add_subdirectory(ksecdd)
endif()

if(BUILD_TESTING AND HOST_TEST_USBEHCI)
    add_subdirectory(usbehci)
endif()

if(BUILD_TESTING AND HOST_TEST_GPIO)
    add_subdirectory(gpio)
endif()

if(BUILD_TESTING AND HOST_TEST_SPB)
    add_subdirectory(spb)
endif()

if(BUILD_TESTING AND HOST_TEST_I2CHID)
    add_subdirectory(i2chid)
endif()

if(BUILD_TESTING AND HOST_TEST_SDBUS)
    add_subdirectory(sdbus)
endif()

if(BUILD_TESTING AND HOST_TEST_CYW43455)
    add_subdirectory(cyw43455)
endif()

if(BUILD_TESTING AND HOST_TEST_APPLAUNCH)
    add_subdirectory(applaunch)
endif()

if(BUILD_TESTING AND HOST_TEST_NSLOOKUP)
    add_subdirectory(nslookup)
endif()

if(BUILD_TESTING AND HOST_TEST_NWIFI)
    add_subdirectory(nwifi)
endif()

if(BUILD_TESTING AND HOST_TEST_MRVLWIFI)
    add_subdirectory(mrvlwifi)
endif()

if(BUILD_TESTING AND HOST_TEST_BUILDSYS)
    add_subdirectory(buildsys)
endif()

if(BUILD_TESTING AND HOST_TEST_OOBEAPPS)
    add_subdirectory(oobeapps)
endif()

if(BUILD_TESTING AND HOST_TEST_RPCRT4)
    add_subdirectory(rpcrt4)
endif()

if(BUILD_TESTING AND HOST_TEST_COMBASE)
    add_subdirectory(combase)
endif()

if(BUILD_TESTING AND HOST_TEST_SETUP)
    add_subdirectory(setup)
endif()
if(BUILD_TESTING AND HOST_TEST_SYSTEMSETTINGS_CONTRAST)
    add_subdirectory(systemsettings/contrast)
endif()

if(BUILD_TESTING AND HOST_TEST_KDNET)
    add_subdirectory(kdnet)
endif()

if(BUILD_TESTING AND HOST_TEST_REDIRECTION)
    add_subdirectory(redirection)
endif()

if(BUILD_TESTING AND HOST_TEST_MMDEVAPI)
    add_subdirectory(mmdevapi)
endif()

if(BUILD_TESTING AND HOST_TEST_DBGHELP)
    add_subdirectory(dbghelp)
endif()

if(BUILD_TESTING AND HOST_TEST_PCI)
    add_subdirectory(pci)
endif()

if(BUILD_TESTING AND HOST_TEST_PCMCIA)
    add_subdirectory(pcmcia)
endif()

if(BUILD_TESTING AND HOST_TEST_MOUNTMGR)
    add_subdirectory(mountmgr)
endif()

if(BUILD_TESTING AND HOST_TEST_COMPOSITION)
    add_subdirectory(composition)
endif()

if(BUILD_TESTING AND HOST_TEST_D3D11)
    add_subdirectory(d3d11)
endif()

if(BUILD_TESTING AND HOST_TEST_D3D12)
    add_subdirectory(d3d12)
endif()

if(BUILD_TESTING AND HOST_TEST_SERVICES)
    add_subdirectory(appxsvc)
    add_subdirectory(csrsrv)
    add_subdirectory(services)
endif()

if(BUILD_TESTING AND HOST_TEST_BEEP)
    add_subdirectory(beep)
endif()

if(BUILD_TESTING AND HOST_TEST_MONITOR)
    add_subdirectory(monitor)
endif()

if(BUILD_TESTING AND HOST_TEST_RAMDISK)
    add_subdirectory(ramdisk)
endif()

if(BUILD_TESTING AND HOST_TEST_PARTMGR)
    add_subdirectory(partmgr)
endif()

if(BUILD_TESTING AND HOST_TEST_MUP)
    add_subdirectory(mup)
endif()

if(BUILD_TESTING AND HOST_TEST_FASTFAT)
    add_subdirectory(fastfat)
endif()

if(BUILD_TESTING AND HOST_TEST_NPFS)
    add_subdirectory(npfs)
endif()

if(BUILD_TESTING AND HOST_TEST_WDFLDR)
    add_subdirectory(wdfldr)
endif()

if(BUILD_TESTING AND HOST_TEST_WDF01000)
    add_subdirectory(wdf01000)
endif()

if(BUILD_TESTING AND HOST_TEST_VIDEOPRT)
    add_subdirectory(videoprt)
endif()

if(BUILD_TESTING AND HOST_TEST_HDAUDIO)
    add_subdirectory(hdacodec)
endif()

if(BUILD_TESTING AND HOST_TEST_NETIO)
    add_subdirectory(netio)
endif()

if(BUILD_TESTING AND HOST_TEST_ATAPI)
    add_subdirectory(atapi)
endif()

if(BUILD_TESTING AND HOST_TEST_DISK)
    add_subdirectory(disk)
endif()

if(BUILD_TESTING AND HOST_TEST_MSAFD)
    add_subdirectory(msafd)
endif()

if(BUILD_TESTING AND HOST_TEST_SFFDISK)
    add_subdirectory(sffdisk)
endif()

if(BUILD_TESTING AND HOST_TEST_VHDMP)
    add_subdirectory(vhdmp)
endif()

if(BUILD_TESTING AND HOST_TEST_LNTUAS)
    add_subdirectory(lntuas)
endif()

if(BUILD_TESTING AND HOST_TEST_SDPORT)
    add_subdirectory(sdport)
endif()

if(BUILD_TESTING AND HOST_TEST_NFS)
    add_subdirectory(nfs)
endif()

if(BUILD_TESTING AND HOST_TEST_WIN32K)
    add_subdirectory(win32k)
    add_subdirectory(uxtheme)
endif()

if(BUILD_TESTING AND HOST_TEST_CLASSPNP)
    add_subdirectory(classpnp)
endif()

if(BUILD_TESTING AND HOST_TEST_PCIIDEX)
    add_subdirectory(pciidex)
endif()

if(BUILD_TESTING AND HOST_TEST_SCSIPORT)
    add_subdirectory(scsiport)
endif()

if(BUILD_TESTING AND HOST_TEST_CDROM)
    add_subdirectory(cdrom)
endif()

if(BUILD_TESTING AND HOST_TEST_PARPORT)
    add_subdirectory(parport)
endif()

if(BUILD_TESTING AND HOST_TEST_CDFS)
    add_subdirectory(cdfs)
endif()

if(BUILD_TESTING AND HOST_TEST_UDFS)
    add_subdirectory(udfs)
endif()

if(BUILD_TESTING AND HOST_TEST_STORPORT)
    add_subdirectory(storport)
endif()

if(BUILD_TESTING AND HOST_TEST_SERIAL)
    add_subdirectory(serial)
endif()

if(BUILD_TESTING)
    add_subdirectory(dumpstor)
endif()

if(BUILD_TESTING AND HOST_TEST_BLUETOOTH)
    add_subdirectory(bluetooth)
endif()

if(BUILD_TESTING AND HOST_TEST_EXFAT)
    add_subdirectory(exfat)
endif()

if(BUILD_TESTING AND HOST_TEST_BTRFS)
    add_subdirectory(btrfs)
endif()

if(BUILD_TESTING AND HOST_TEST_RDBSS)
    add_subdirectory(rdbss)
endif()

if(BUILD_TESTING)
    add_subdirectory(oleaut32)
endif()

if(BUILD_TESTING AND HOST_TEST_MSADO15)
    add_subdirectory(msado15)
endif()

if(BUILD_TESTING AND HOST_TEST_DISKMGMT)
    add_subdirectory(diskmgmt)
endif()

if(BUILD_TESTING AND HOST_TEST_MSCTF)
    add_subdirectory(msctf)
endif()

if(BUILD_TESTING AND HOST_TEST_MSCOREE)
    add_subdirectory(mscoree)
endif()

if(BUILD_TESTING AND HOST_TEST_SYSTEMSETTINGS)
    add_subdirectory(systemsettings)
endif()

if(BUILD_TESTING AND HOST_TEST_TASKMGR_USERS)
endif()

if(BUILD_TESTING AND HOST_TEST_MSGINA)
    add_subdirectory(msgina)
endif()

if(BUILD_TESTING AND HOST_TEST_MSTSC)
    add_subdirectory(mstsc)
endif()

if(BUILD_TESTING AND HOST_TEST_FTP)
    add_subdirectory(ftp)
endif()

if(BUILD_TESTING AND HOST_TEST_ITSS)
    add_subdirectory(itss)
endif()

if(BUILD_TESTING AND HOST_TEST_RDPSERVER)
    add_subdirectory(rdpserver)
endif()

if(BUILD_TESTING AND HOST_TEST_UMPNPMGR)
    add_subdirectory(umpnpmgr)
endif()

if(BUILD_TESTING AND HOST_TEST_CRT)
    add_subdirectory(crt)
endif()

if(BUILD_TESTING AND HOST_TEST_MBEDTLS)
    add_subdirectory(mbedtls)
endif()

if(BUILD_TESTING AND HOST_TEST_SERENUM)
    add_subdirectory(serenum)
endif()

if(BUILD_TESTING AND HOST_TEST_LIBERPY)
    add_subdirectory(liberpy)
endif()

if(BUILD_TESTING AND HOST_TEST_I8042)
    add_subdirectory(i8042)
endif()
if(BUILD_TESTING)
    add_subdirectory(kernel32)
endif()

if(BUILD_TESTING AND HOST_TEST_KE)
    add_subdirectory(ke)
    add_subdirectory(kdbg)
endif()

if(BUILD_TESTING AND HOST_TEST_IOMGR)
    add_subdirectory(iomgr)
endif()

if(BUILD_TESTING AND HOST_TEST_CMFLUSHER)
    add_subdirectory(cmflusher)
endif()

if(BUILD_TESTING AND HOST_TEST_MMCC)
    add_subdirectory(mmcc)
endif()

if(BUILD_TESTING AND HOST_TEST_MM_STACK)
    add_subdirectory(mm/stackreserve)
endif()

if(BUILD_TESTING AND HOST_TEST_NTDLL)
    add_subdirectory(ntdll)
endif()

if(BUILD_TESTING AND HOST_TEST_RTL)
    add_subdirectory(rtl)
endif()

if(BUILD_TESTING AND HOST_TEST_FSRTL)
    add_subdirectory(fsrtl)
endif()

if(BUILD_TESTING AND HOST_TEST_GETMAC)
    add_subdirectory(getmac)
endif()

if(BUILD_TESTING AND HOST_TEST_JSCRIPT)
    add_subdirectory(jscript)
endif()

if(BUILD_TESTING)
    add_subdirectory(ifmon)
endif()

if(BUILD_TESTING)
    add_subdirectory(conhost)
endif()

if(BUILD_TESTING AND HOST_TEST_POWERSHELL)
    add_subdirectory(powershell)
    add_subdirectory(qmgr)
endif()

if(BUILD_TESTING AND HOST_TEST_WSHTCPIP)
    add_subdirectory(wshtcpip)
endif()

if(BUILD_TESTING AND HOST_TEST_NSI)
    add_subdirectory(nsi)
endif()

if(BUILD_TESTING AND HOST_TEST_TDILIB)
    add_subdirectory(tdilib)
endif()

if(BUILD_TESTING AND HOST_TEST_LNTEXPAND)
    add_subdirectory(lntexpand)
endif()

if(BUILD_TESTING AND HOST_TEST_DEFRAG AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(defrag)
endif()

if(BUILD_TESTING AND HOST_TEST_MKDISKIMG)
    add_subdirectory(mkdiskimg)
endif()

if(BUILD_TESTING AND HOST_TEST_FATTEN)
    add_subdirectory(fatten)
endif()

if(BUILD_TESTING AND HOST_TEST_MKHIVE AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(mkhive)
endif()

if(BUILD_TESTING AND (HOST_TEST_CONFIG OR (HOST_TEST_MKHIVE AND NOT CMAKE_HOST_WIN32)))
    add_subdirectory(config)
endif()

if(BUILD_TESTING AND HOST_TEST_NTFSWIM AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(ntfswim)
endif()

if(BUILD_TESTING AND HOST_TEST_RDSCRATCH AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(rdscratch)
endif()

if(BUILD_TESTING AND HOST_TEST_WIMEXTRACT AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(wimextract)
endif()

if(BUILD_TESTING AND HOST_TEST_DMUSIC)
    add_subdirectory(dmusic)
endif()

if(BUILD_TESTING AND HOST_TEST_MSI)
    add_subdirectory(msi)
endif()

if(BUILD_TESTING AND HOST_TEST_WINMM)
    add_subdirectory(winmm)
endif()

if(BUILD_TESTING AND HOST_TEST_COMCTL32)
    add_subdirectory(comctl32)
endif()

if(BUILD_TESTING AND HOST_TEST_WINTYPES)
    add_subdirectory(wintypes)
endif()
if(BUILD_TESTING AND HOST_TEST_WMI)
    add_subdirectory(wmi)
endif()

if(BUILD_TESTING AND HOST_TEST_JXR)
    add_subdirectory(jxr)
endif()

if(BUILD_TESTING AND HOST_TEST_XINPUT)
    add_subdirectory(xinput)
endif()

# The metadata tests read files of an image build: configure with -DWINMD_FILE=<build>/media/winmetadata/winmd/windows.media.winmd
if(BUILD_TESTING AND WINMD_FILE)
    add_subdirectory(widl)
endif()


if(BUILD_TESTING AND HOST_TEST_BOOTDATA)
    add_subdirectory(bootdata)
endif()

if(BUILD_TESTING AND HOST_TEST_VKD3D)
    add_subdirectory(vkd3d)
endif()

if(BUILD_TESTING AND HOST_TEST_SETUPAPI)
    add_subdirectory(setupapi)
endif()

if(BUILD_TESTING AND HOST_TEST_WININET)
    add_subdirectory(wininet)
endif()

if(BUILD_TESTING AND HOST_TEST_PO)
    add_subdirectory(po)
endif()

if(BUILD_TESTING AND HOST_TEST_WINDOWSCODECS)
    add_subdirectory(windowscodecs)
endif()

if(BUILD_TESTING AND HOST_TEST_USRMGR)
    add_subdirectory(usrmgr)
endif()

if(BUILD_TESTING AND HOST_TEST_EXPLORERFRAME)
    add_subdirectory(explorerframe)
endif()

if(BUILD_TESTING AND HOST_TEST_RHPROXY)
    add_subdirectory(rhproxy)
endif()

if(BUILD_TESTING AND HOST_TEST_SHELLMENU)
    add_subdirectory(shellmenu)
endif()

if(BUILD_TESTING AND HOST_TEST_NCRYPT)
    add_subdirectory(ncrypt)
endif()

if(BUILD_TESTING AND HOST_TEST_CRYPT32)
    add_subdirectory(crypt32)
endif()

if(BUILD_TESTING AND HOST_TEST_MSRLE32)
    add_subdirectory(msrle32)
endif()

if(BUILD_TESTING AND HOST_TEST_USERENV)
    add_subdirectory(userenv)
endif()

if(BUILD_TESTING AND HOST_TEST_MSXML3)
    add_subdirectory(msxml3)
endif()

if(BUILD_TESTING AND HOST_TEST_WBEMPROX)
    add_subdirectory(wbemprox)
endif()

if(BUILD_TESTING AND HOST_TEST_ODBC32)
    add_subdirectory(odbc32)
endif()

if(BUILD_TESTING AND HOST_TEST_MSADP32)
    add_subdirectory(msadp32)
endif()

if(BUILD_TESTING AND HOST_TEST_L3CODECA)
    add_subdirectory(l3codeca)
endif()

if(BUILD_TESTING AND HOST_TEST_MSACM32)
    add_subdirectory(msacm32)
endif()

if(BUILD_TESTING AND HOST_TEST_MSG711)
    add_subdirectory(msg711)
endif()

if(BUILD_TESTING AND HOST_TEST_DMBAND)
    add_subdirectory(dmband)
endif()

if(BUILD_TESTING AND HOST_TEST_DMSYNTH)
    add_subdirectory(dmsynth)
endif()

if(BUILD_TESTING AND HOST_TEST_WLDAP32)
    add_subdirectory(wldap32)
endif()

if(BUILD_TESTING AND HOST_TEST_WINTRUST)
    add_subdirectory(wintrust)
endif()

if(BUILD_TESTING AND HOST_TEST_MCICDA)
    add_subdirectory(mcicda)
endif()

if(BUILD_TESTING AND HOST_TEST_MCIAVI32)
    add_subdirectory(mciavi32)
endif()

if(BUILD_TESTING AND HOST_TEST_MCIWAVE)
    add_subdirectory(mciwave)
endif()

if(BUILD_TESTING AND HOST_TEST_HHCTRL)
    add_subdirectory(hhctrl)
endif()

if(BUILD_TESTING AND HOST_TEST_AMSTREAM)
    add_subdirectory(amstream)
endif()

if(BUILD_TESTING AND HOST_TEST_QUARTZ)
    add_subdirectory(quartz)
endif()

if(BUILD_TESTING AND HOST_TEST_QCAP)
    add_subdirectory(qcap)
endif()

if(BUILD_TESTING AND HOST_TEST_ROMETADATA)
    add_subdirectory(rometadata)
endif()

if(BUILD_TESTING AND HOST_TEST_AVIFIL32)
    add_subdirectory(avifil32)
endif()

if(BUILD_TESTING)
    add_subdirectory(sac)
endif()

if(BUILD_TESTING AND HOST_TEST_APPHELP)
    add_subdirectory(apphelp)
endif()

if(BUILD_TESTING AND HOST_TEST_KEYBOARD)
    add_subdirectory(keyboard)
endif()

if(BUILD_TESTING AND HOST_TEST_SHELLLINK)
    add_subdirectory(shelllink)
endif()

if(BUILD_TESTING AND HOST_TEST_WSHOM)
    add_subdirectory(wshom)
endif()

if(BUILD_TESTING AND HOST_TEST_SHELLEXECUTE)
    add_subdirectory(shellexecute)
endif()

if(BUILD_TESTING AND HOST_TEST_KERNELBASE)
    add_subdirectory(kernelbase)
endif()

if(BUILD_TESTING AND HOST_TEST_WINDOWS_STORAGE)
    add_subdirectory(windows.storage)
endif()

if(BUILD_TESTING AND HOST_TEST_DESK)
    add_subdirectory(desk)
endif()

if(BUILD_TESTING AND HOST_TEST_HAL)
    add_subdirectory(hal)
endif()

if(BUILD_TESTING AND HOST_TEST_AFUNIX)
    add_subdirectory(afunix)
endif()

if(BUILD_TESTING AND HOST_TEST_WS2_32)
    add_subdirectory(ws2_32)
endif()

if(BUILD_TESTING AND HOST_TEST_AFD)
    add_subdirectory(afd)
endif()

if(BUILD_TESTING AND HOST_TEST_SYSSETUP)
    add_subdirectory(syssetup)
endif()

if(BUILD_TESTING AND HOST_TEST_INTL)
    add_subdirectory(intl)
endif()

if(BUILD_TESTING AND HOST_TEST_PS)
    add_subdirectory(ps)
endif()
