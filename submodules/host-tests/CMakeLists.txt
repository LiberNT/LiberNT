# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/CMakeLists.txt
# PURPOSE:     Host-native test suite build configuration
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

cmake_minimum_required(VERSION 3.16)
project(reactos_host_tests LANGUAGES C)
include(CTest)
get_filename_component(REACTOS_HOST_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

if(BUILD_TESTING)
    add_subdirectory(audio)
endif()

option(HOST_TEST_MMCC "Build native memory-manager and cache-manager tests" ON)
option(HOST_TEST_KE "Build native kernel executive tests" ON)
option(HOST_TEST_NTDLL "Build native NT loader and runtime tests" ON)
option(HOST_TEST_RTL "Build native kernel runtime library tests" ON)
option(HOST_TEST_FASTFAT_LIFETIME "Build the native FastFAT lifetime test" ON)
option(HOST_TEST_FSRTL "Build native file system runtime library tests" ON)
option(HOST_TEST_LNTEXPAND "Build native storage expander tests" ON)
option(HOST_TEST_MKDISKIMG "Build native disk image creator tests" ON)
option(HOST_TEST_FATTEN "Build native FAT image creator tests" ON)
option(HOST_TEST_FASTFAT "Build native FastFAT writeback and geometry tests" ON)
option(HOST_TEST_MKHIVE "Build native registry hive maker tests" ON)
option(HOST_TEST_NTFSWIM "Build native WIM backed NTFS volume tests" ON)
option(HOST_TEST_RDSCRATCH "Build native boot RAM volume write space tests" ON)
option(HOST_TEST_WIMEXTRACT "Build native WIM image extraction tests" ON)
option(HOST_TEST_MSV1_0 "Run native logon token tests" ON)
option(HOST_TEST_I8042 "Build native PS/2 controller tests" ON)
option(HOST_TEST_BASE "Run native base driver tests" ON)
option(HOST_TEST_ACPI "Build native firmware table tests" ON)
option(HOST_TEST_HALTIME "Build native HAL time arithmetic tests" ON)
option(HOST_TEST_OOBEAPPS "Build native first-boot component tests" ON)
option(HOST_TEST_MSGINA "Build native sign-in screen tests" ON)
option(HOST_TEST_RDPSERVER "Build native RDP server tests" ON)
option(HOST_TEST_WTSAPI32 "Build native terminal services API tests" ON)
option(HOST_TEST_WINSTA "Build native window station API tests" ON)
option(HOST_TEST_HALEXT "Build native HAL extension tests" ON)
option(HOST_TEST_SAMSRV "Run native security account manager tests" ON)
option(HOST_TEST_SDBUS "Build native SD bus driver tests" ON)
option(HOST_TEST_AUTOCHK "Run native autochk drive selection tests" ON)
option(HOST_TEST_BASICNIC "Run native polled network adapter library tests" ON)
option(HOST_TEST_HALDMA "Run native HAL DMA adapter tests" ON)
option(HOST_TEST_PNP "Run native Plug and Play notification tests" ON)
option(HOST_TEST_CRT "Build native C runtime stack probe tests" ON)
option(HOST_TEST_MBEDTLS "Build native Mbed TLS dispatch tests" ON)
option(HOST_TEST_LSASRV "Run native local security authority tests" ON)
option(HOST_TEST_NDIS "Build native NDIS WDI tests" ON)
option(HOST_TEST_VMBUS "Run native VMBus protocol tests" ON)
option(HOST_TEST_DHCPCSVC "Build native DHCP client tests" ON)
option(HOST_TEST_KDNET "Run native network debugger transport tests" ON)
option(HOST_TEST_DNSAPI "Run native DNS client tests" ON)
option(HOST_TEST_NLASVC "Build native network location awareness tests" ON)
option(HOST_TEST_LNTWEB "Build native web view page script tests" ON)
option(HOST_TEST_IEXPLORE "Build native web browser helper tests" ON)
option(HOST_TEST_EXPLORER "Run native shell taskbar tests" ON)
option(HOST_TEST_COMBASE "Run native component category tests" ON)
option(HOST_TEST_WIN32K "Run native window manager message queue tests" ON)
option(HOST_TEST_SETUP "Build native Setup helper tests" ON)
option(HOST_TEST_NTFS "Run native NTFS metadata and paging tests" ON)
option(HOST_TEST_SETUPAPI "Run native device installation tests" ON)
option(HOST_TEST_EXFAT "Run native exFAT driver tests" ON)
option(HOST_TEST_EXT4 "Build native ext4 driver core tests" ON)
option(HOST_TEST_USB "Build native USB host controller tests" ON)
option(HOST_TEST_BTHMINI "Run native Bluetooth stack tests" ON)
option(HOST_TEST_STORPORT "Build native Storport tests" ON)
option(HOST_TEST_WINMM "Build native multimedia API tests" ON)
option(HOST_TEST_SERCX2 "Build native serial class extension tests" ON)
option(HOST_TEST_DXGKRNL "Build native DirectX graphics kernel tests" ON)
option(HOST_TEST_BOOTLOADER "Build native boot loader tests" ON)
option(HOST_TEST_APPLEAGX "Build native Apple graphics firmware data tests" ON)
option(HOST_TEST_WINED3D "Build native Direct3D runtime tests" ON)
option(HOST_TEST_D3D12 "Build native Direct3D 12 runtime tests" ON)
option(HOST_TEST_BUILDSYS "Run build system helper tests" ON)
option(HOST_TEST_PCI "Build native PCI bus driver tests" ON)

if(BUILD_TESTING AND HOST_TEST_DHCPCSVC)
    add_subdirectory(dhcpcsvc)
endif()

if(BUILD_TESTING AND HOST_TEST_KDNET)
    add_subdirectory(kdnet)
endif()

if(BUILD_TESTING AND HOST_TEST_DNSAPI)
    add_subdirectory(dnsapi)
endif()

if(BUILD_TESTING AND HOST_TEST_NLASVC)
    add_subdirectory(nlasvc)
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

if(BUILD_TESTING AND HOST_TEST_COMBASE)
    add_subdirectory(combase)
endif()

if(BUILD_TESTING AND HOST_TEST_WIN32K)
    add_subdirectory(win32k)
endif()

if(BUILD_TESTING AND HOST_TEST_SETUP)
    add_subdirectory(setup)
endif()

if(BUILD_TESTING AND HOST_TEST_NTFS)
    add_subdirectory(ntfs)
endif()

if(BUILD_TESTING AND HOST_TEST_SETUPAPI)
    add_subdirectory(setupapi)
endif()

if(BUILD_TESTING AND HOST_TEST_EXFAT)
    add_subdirectory(exfat)
endif()

if(BUILD_TESTING AND HOST_TEST_EXT4)
    add_subdirectory(ext4)
endif()

if(BUILD_TESTING AND HOST_TEST_USB)
    add_subdirectory(usb)
endif()

if(BUILD_TESTING AND HOST_TEST_BTHMINI)
    add_subdirectory(bthmini)
endif()

if(BUILD_TESTING AND HOST_TEST_SERCX2)
    add_subdirectory(sercx2)
endif()

if(BUILD_TESTING AND HOST_TEST_STORPORT)
    add_subdirectory(storport)
    add_subdirectory(stornvme)
    add_subdirectory(vhdmp)
endif()

if(BUILD_TESTING AND HOST_TEST_DXGKRNL)
    add_subdirectory(dxgkrnl)
endif()

if(BUILD_TESTING AND HOST_TEST_BOOTLOADER)
    add_subdirectory(bootloader)
endif()

if(BUILD_TESTING AND HOST_TEST_APPLEAGX)
    add_subdirectory(appleagx)
endif()

if(BUILD_TESTING AND HOST_TEST_WINED3D)
    add_subdirectory(wined3d)
endif()

if(BUILD_TESTING AND HOST_TEST_LSASRV)
    add_subdirectory(lsasrv)
endif()

if(BUILD_TESTING AND HOST_TEST_D3D12)
    add_subdirectory(d3d12)
endif()

if(BUILD_TESTING AND HOST_TEST_NDIS)
    add_subdirectory(ndis)
endif()

if(BUILD_TESTING AND HOST_TEST_VMBUS)
    add_subdirectory(vmbus)
endif()

if(BUILD_TESTING AND HOST_TEST_ACPI)
    add_subdirectory(acpival)
    add_subdirectory(acpirouting)
endif()

if(BUILD_TESTING AND HOST_TEST_HALTIME)
    add_subdirectory(haltime)
    add_subdirectory(halnmi)
endif()

if(BUILD_TESTING AND HOST_TEST_OOBEAPPS)
    add_subdirectory(oobeapps)
endif()

if(BUILD_TESTING AND HOST_TEST_HALEXT)
    add_subdirectory(halext)
endif()

if(BUILD_TESTING AND HOST_TEST_SAMSRV)
    add_subdirectory(samsrv)
endif()

if(BUILD_TESTING AND HOST_TEST_SDBUS)
    add_subdirectory(sdbus)
endif()

if(BUILD_TESTING AND HOST_TEST_AUTOCHK)
    add_subdirectory(autochk)
endif()

if(BUILD_TESTING AND HOST_TEST_BASICNIC)
    add_subdirectory(basicnic)
endif()

if(BUILD_TESTING AND HOST_TEST_HALDMA)
    add_subdirectory(haldma)
endif()

if(BUILD_TESTING AND HOST_TEST_PNP)
    add_subdirectory(pnp)
endif()

if(BUILD_TESTING AND HOST_TEST_PCI)
    add_subdirectory(pci)
endif()

if(BUILD_TESTING AND HOST_TEST_BUILDSYS)
    add_subdirectory(buildsys)
endif()

if(BUILD_TESTING AND HOST_TEST_MSGINA)
    add_subdirectory(msgina)
endif()

if(BUILD_TESTING AND HOST_TEST_RDPSERVER)
    add_subdirectory(rdpserver)
endif()

if(BUILD_TESTING AND HOST_TEST_WTSAPI32)
    add_subdirectory(wtsapi32)
endif()

if(BUILD_TESTING AND HOST_TEST_WINSTA)
    add_subdirectory(winsta)
endif()

if(BUILD_TESTING AND HOST_TEST_CRT)
    add_subdirectory(crt)
endif()

if(BUILD_TESTING AND HOST_TEST_MBEDTLS)
    add_subdirectory(mbedtls)
endif()

if(BUILD_TESTING AND HOST_TEST_MSV1_0)
    add_subdirectory(msv1_0)
endif()

if(BUILD_TESTING AND HOST_TEST_I8042)
    add_subdirectory(i8042)
endif()
if(BUILD_TESTING AND HOST_TEST_BASE)
    add_subdirectory(base)
endif()


if(BUILD_TESTING AND HOST_TEST_KE)
    add_subdirectory(ke)
endif()

if(BUILD_TESTING AND HOST_TEST_MMCC)
    add_subdirectory(mmcc)
endif()

if(BUILD_TESTING AND HOST_TEST_NTDLL)
    add_subdirectory(ntdll)
endif()

if(BUILD_TESTING AND HOST_TEST_RTL)
    add_subdirectory(rtl)
endif()

if(BUILD_TESTING AND HOST_TEST_FASTFAT_LIFETIME)
    add_subdirectory(fastfat-lifetime)
endif()

if(BUILD_TESTING AND HOST_TEST_FSRTL)
    add_subdirectory(fsrtl)
endif()

if(BUILD_TESTING AND HOST_TEST_LNTEXPAND)
    add_subdirectory(lntexpand)
endif()

if(BUILD_TESTING AND HOST_TEST_MKDISKIMG)
    add_subdirectory(mkdiskimg)
endif()

if(BUILD_TESTING AND HOST_TEST_FASTFAT)
    add_subdirectory(fastfat)
endif()

if(BUILD_TESTING AND HOST_TEST_FATTEN)
    add_subdirectory(fatten)
endif()

if(BUILD_TESTING AND HOST_TEST_MKHIVE AND NOT CMAKE_HOST_WIN32)
    add_subdirectory(mkhive)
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

if(BUILD_TESTING AND HOST_TEST_WINMM)
    add_subdirectory(winmm)
endif()
