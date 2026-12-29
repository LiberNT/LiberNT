
include_directories(
    ${LIBERNT_SOURCE_DIR}
    ${LIBERNT_SOURCE_DIR}/sdk/lib/drivers/arblib
    ${LIBERNT_SOURCE_DIR}/sdk/lib/cmlib
    include
    ${CMAKE_CURRENT_BINARY_DIR}/include
    ${CMAKE_CURRENT_BINARY_DIR}/include/internal
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/drivers)

add_definitions(
    -D_NTOSKRNL_
    -D_NTSYSTEM_
    -DEX_LEGACY_PUSH_LOCKS
    -DNTDDI_VERSION=${LIBERNT_TARGET_NTDDI})
set_source_files_properties(${LIBERNT_SOURCE_DIR}/ntos/kd64/kdwatchdog.c PROPERTIES COMPILE_DEFINITIONS "KD_LOG_WATCHDOG_DEFAULT_SECONDS=${_KD_LOG_WATCHDOG_DEFAULT_SECONDS}")

# KiBugCheckDebugBreak relies on native SEH catching the deliberate breakpoint.
# Clang otherwise only models synchronous exceptions at selected instructions.
if((ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64") AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT USE_DUMMY_PSEH)
    set_property(SOURCE ${LIBERNT_SOURCE_DIR}/ntos/ke/crash.c PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    set_property(SOURCE ${LIBERNT_SOURCE_DIR}/ntos/ke/crash.c APPEND PROPERTY COMPILE_OPTIONS -Xclang -fasync-exceptions)
endif()

if(ARCH STREQUAL "arm" OR ARCH STREQUAL "arm64")
    # The HAL is part of the kernel.
    add_definitions(-D_NTHALDLL_)
    set(_hal_generic_dir ${LIBERNT_SOURCE_DIR}/ntos/hal/generic)
    set(_arm_hal_common_dir ${LIBERNT_SOURCE_DIR}/ntos/hal/armcommon)
    set(_arm_hal_arch_dir ${LIBERNT_SOURCE_DIR}/ntos/hal/${ARCH})
    set(_arm_hal_sources
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/acpi/halacpi.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/acpi/halpnpdd.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/acpi/acpival.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/acpi/acpifault.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/display.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/efi.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/fdtpnp.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/inttarget.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/misc.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/secondary.c
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/generic/sysinfo_stubs.c
        ${_arm_hal_common_dir}/acpi/halacpi.c
        ${_arm_hal_common_dir}/acpi/halpnpdd.c
        ${_arm_hal_common_dir}/acpi/arm64.c
        ${_arm_hal_common_dir}/halarm64.c
        ${_arm_hal_common_dir}/halarm64_acpi_int.c
        ${_arm_hal_common_dir}/halext.c
        ${_arm_hal_common_dir}/pciroutecache.c
        ${_arm_hal_common_dir}/sysinfo.c
        ${_arm_hal_common_dir}/timer.c
        ${_arm_hal_common_dir}/devtree.c
        ${_arm_hal_common_dir}/smp.c
        ${_arm_hal_arch_dir}/psci.c
        ${_arm_hal_arch_dir}/start.c
        ${_arm_hal_common_dir}/kernstubs.c
        ${_arm_hal_common_dir}/gic/gic_common.c
        ${_arm_hal_common_dir}/gic/gic_init.c
        ${_arm_hal_common_dir}/gic/gic_its.c
        ${_arm_hal_common_dir}/gic/gic_redist.c
        ${_arm_hal_common_dir}/gic/gicv2.c
        ${_arm_hal_common_dir}/gic/gicv3.c
        ${_hal_generic_dir}/acpi/phase0.c
        ${_hal_generic_dir}/acpi/tables.c
        ${_hal_generic_dir}/pci/roots.c
        ${_hal_generic_dir}/pci/names.c
        ${_hal_generic_dir}/pci/ecam.c
        ${_hal_generic_dir}/pci/pciconfig.c)
    if(ARCH STREQUAL "arm")
        list(APPEND _arm_hal_sources ${_arm_hal_arch_dir}/firmware.c)
    else()
        list(APPEND _arm_hal_sources ${_hal_generic_dir}/firmware.c)
    endif()
    set_property(SOURCE ${_arm_hal_sources} PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    set_property(SOURCE ${_arm_hal_sources} APPEND PROPERTY COMPILE_DEFINITIONS _NTHAL_)
    set_property(SOURCE ${_arm_hal_sources} APPEND PROPERTY INCLUDE_DIRECTORIES
        ${_arm_hal_arch_dir}
        ${_arm_hal_common_dir}
        ${_arm_hal_common_dir}/include
        ${_arm_hal_common_dir}/gic
        ${LIBERNT_SOURCE_DIR}/hal/arch/common/include
        ${LIBERNT_BINARY_DIR}/hal/arch/common)
    list(APPEND _arm_hal_sources ${_hal_generic_dir}/memory.c)
    set_source_files_properties(${_hal_generic_dir}/pci/names.c PROPERTIES
        OBJECT_DEPENDS "${LIBERNT_BINARY_DIR}/hal/arch/common/pci_classes.h;${LIBERNT_BINARY_DIR}/hal/arch/common/pci_vendors.h")
endif()

set(_bus_sources
    ${LIBERNT_SOURCE_DIR}/ntos/bus/aml.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/acpi.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/osc.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/acpievent.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/acpiids.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/ec.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/event.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/firmres.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/choices.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/assign.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/links.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/regmap.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/serial.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/sleep.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/slot.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/thermal.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/wake.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/eval.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/bus.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/devtext.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/message.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pci.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pcicap.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pcifunc.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pciids.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pcirange.c
    ${LIBERNT_SOURCE_DIR}/ntos/bus/pciwindow.c)
if(NOT _arm_hal_sources)
    list(APPEND _bus_sources ${LIBERNT_SOURCE_DIR}/ntos/bus/dispatchtables.c)
endif()
set_source_files_properties(${_bus_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
list(APPEND SOURCE ${_bus_sources})

list(APPEND SOURCE
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmboot.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmtrans.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmapphive.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmbackend.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmbigdata.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmcompact.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmcontrolset.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmdelayclose.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmfilter.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmflusher.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmhiveload.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmhivemgr.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmhwtree.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmkcbpool.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmkeyapi.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmkeycache.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmkeyobject.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmkeysecurity.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmmerge.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmnamespace.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmregistry.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmsecurecache.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmselfheal.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmstartup.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmsubkey.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmsystemcalls.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmvaluecache.c
    ${LIBERNT_SOURCE_DIR}/ntos/config/cmwatch.c
    ${LIBERNT_SOURCE_DIR}/ntos/dbgk/dbgobject.c
    ${LIBERNT_SOURCE_DIR}/ntos/dbgk/dbgreport.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/license.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/partition.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/reserve.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/spinlock.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/wddm.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/wnf.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exatom.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exbootdev.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/excallback.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exdbgctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exevent.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exfastmutex.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exfastresource.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exfirmware.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exhandle.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exharderror.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exheadless.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exinterlocked.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exintrinsics.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exlocale.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exlookaside.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exprofile.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/expushauto.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/expushcache.c
    ${LIBERNT_SOURCE_DIR}/ntos/em/em.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/expushlock.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exresource.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exrundown.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsecpool.c
    ${LIBERNT_SOURCE_DIR}/ntos/whea/wheaapi.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsemaphore.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exshutdown.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsyshandle.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsysinfo.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsysperf.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsysproc.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exsysset.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/extime.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/extimer.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exuuid.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exwin32.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exworker.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exxip.c
    ${LIBERNT_SOURCE_DIR}/ntos/ex/exzone.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/bytelock.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/cancelwait.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/largemcb.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/ansiname.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/charclass.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/datascan.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/deepstack.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/dirnotify.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/ecp.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/ecpirp.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/exception.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/fastpath.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/filesize.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/eoflock.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/fsrtlextras.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/kernelea.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/fsfilterctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/fsinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/ftvolume.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/lockquery.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/mupreg.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/oplockex.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/oplockpkg.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/pathdots.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/poolsup.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/reparse.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/runmap.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/streamctx.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/tunnelcache.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/unicodename.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/volnotify.c
    ${LIBERNT_SOURCE_DIR}/ntos/fsrtl/volstartup.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/bootdisk.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/bustranslate.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/diskio.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/disklayout.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/gpt.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/haldispatch.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/mbr.c
    ${LIBERNT_SOURCE_DIR}/ntos/fstub/mbrlegacy.c
    ${LIBERNT_SOURCE_DIR}/ntos/inbv/inbvgop.c
    ${LIBERNT_SOURCE_DIR}/ntos/inbv/bootlogo.c
    ${LIBERNT_SOURCE_DIR}/ntos/inbv/display.c
    ${LIBERNT_SOURCE_DIR}/ntos/inbv/serialport.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/bootcb.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/waitcomp.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iommu.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ksr.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/devobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/devqueue.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/devtimer.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/drvinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/drvobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/fileobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioadapter.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioarcname.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iobootlog.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iobootpath.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iobuild.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iocall.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iocancel.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iocomplete.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iocompport.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iocreate.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iodump.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioecp.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioerrlog.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioevents.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/copychunk.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iofileinfo.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iointr.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioextras.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iomisc.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iopacket.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioparse.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioramdisk.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iorawfs.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iordwr.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iorsrc.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/ioshutdown.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iosymlink.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/iovolume.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/removelock.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/shareacc.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/iomgr/workitem.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/rootarb.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/dif.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnppar.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpresdb.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/devinterface.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/devprop.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpdetect.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpcompletion.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpcontrol.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpdevapi.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpevent.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpdepend.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpnode.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnptext.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpnotif.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpquery.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpregutil.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpresource.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnprootbus.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpswdevice.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpstart.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpdrvdb.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpmgr/pnpstate.c
    ${LIBERNT_SOURCE_DIR}/ntos/io/pnpdbg.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdbreakpoint.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdcontrolspace.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdenable.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdengine.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdexception.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdfilter.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdglobals.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdmemory.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdoutput.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdport.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdregisters.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdstartup.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kddump.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdfile.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdlog.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdlink.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/passint.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/kercu.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/procgrp.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/timer2.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/smpdbg.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/apcobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/arcconfig.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/balance.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/clockint.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/cpuctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/crash.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/dispatch.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/dpcobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/exceptsvc.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/freezecpu.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/ioqueue.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/kernmain.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/ktimer.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/lockprim.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/procctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/profile.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/schedule.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/syncobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/thrdctrl.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/triagedump.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/waitobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/ke/workqueue.c
    ${LIBERNT_SOURCE_DIR}/ntos/kse/kse.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/nt/ntunloaded.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/va/varegion.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heapcore.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heapseg.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heaplfh.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heapvs.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heaplarge.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/heap/heapdebug.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/track/tagtable.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/ex/exinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/ex/exalloc.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/ex/exfree.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/ex/exquota.c
    ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/ex/exquery.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obcallback.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obdevmap.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obdirectory.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obhandles.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obstartup.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/oblifetime.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obsymlink.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obns.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obnamespace.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obreference.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obsdcache.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obsecurity.c
    ${LIBERNT_SOURCE_DIR}/ntos/ob/obsync.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/pep.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/pobutton.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/pofx.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/epm.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/powerlimit.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/hiber.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/sleep.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/standby.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/thermal.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/thermzone.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/ttm.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/podevice.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/poshutdown.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/pocoalesce.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/posystem.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/popowerreq.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/povolumes.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/ppm.c
    ${LIBERNT_SOURCE_DIR}/ntos/po/powersrc.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/apiset.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/energy.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pico.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/property.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/tls.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psaccessors.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psaffinity.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psavailcpus.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pssilo.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pscallback.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pscid.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pscpuset.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psexit.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pshandletrace.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psinfoprocess.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psinfoprocessset.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psinfothread.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psinfothreadset.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psjob.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pslivedump.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psprocess.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psquota.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/pssecurity.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psshimcache.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psstartup.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psstate.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psthread.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psthreadctx.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psuserprocess.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/psw32callout.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/bootstatus.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/guid.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/rtlextras.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/rtlsupp.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/tracememory.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/locale.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/misc.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/prefetch.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/security.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/system.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/time.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/unicode.c
    ${LIBERNT_SOURCE_DIR}/ntos/rtl/wddm.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seaccess.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seaccesschk.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seacl.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seclient.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seextras.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seobjtype.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seprivilege.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/sesd.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/sesddl.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seaudit.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/selowbox.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seobject.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/sesid.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seqos.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/sesrm.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/sesubject.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/seelevate.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/setoken.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/setokenadj.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/setokenattr.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/setokenquery.c
    ${LIBERNT_SOURCE_DIR}/ntos/se/setokenbind.c
    ${LIBERNT_SOURCE_DIR}/ntos/tm/enlist.c
    ${LIBERNT_SOURCE_DIR}/ntos/tm/rm.c
    ${LIBERNT_SOURCE_DIR}/ntos/tm/tm.c
    ${LIBERNT_SOURCE_DIR}/ntos/tm/tx.c
    ${LIBERNT_SOURCE_DIR}/ntos/vf/vfddi.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/etwenable.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/etwlog.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/etwreg.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/pcw.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/provider.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/etwprovider.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/guidobject.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/smbiostable.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/tracecontrol.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/wmiblock.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/wmidevice.c
    ${LIBERNT_SOURCE_DIR}/ntos/wmi/wmiguids.c)

list(APPEND SOURCE
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpchelp.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpcinit.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpcport.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpcconn.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpcsend.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpcattr.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpccompl.c
    ${LIBERNT_SOURCE_DIR}/ntos/alpc/alpclpc.c)

list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdwatchdog.c)

if(DBG)
    list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/se/sedebug.c)
endif()

list(APPEND ASM_SOURCE ${LIBERNT_SOURCE_DIR}/ntos/ex/zw.S)

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ex/i386/fastinterlck_asm.S
        ${LIBERNT_SOURCE_DIR}/ntos/ex/i386/ioport.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/ctxswitch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/trap.s
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/usercall_asm.S
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/i386/prefetch.S)
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/zeropage.c
        ${LIBERNT_SOURCE_DIR}/ntos/ex/i386/interlck.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/i386/kdx86.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/abios.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/exp.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/freeze.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/ipi.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/irqobj.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/ldt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/mtrr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/patpge.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/stackwalk.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/traphdlr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/i386/v86vdm.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/i386/psctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/i386/psldt.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/i386/framewalk.c
        ${LIBERNT_SOURCE_DIR}/ntos/vdm/vdmmain.c
        ${LIBERNT_SOURCE_DIR}/ntos/vdm/vdmexec.c)
    # x86 debuggers read control space as the processor state at an offset: kd64/i386/kdx86.c
    list(REMOVE_ITEM SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdcontrolspace.c)
    # i386 prefetches in rtl/i386/prefetch.S, patched in at boot when the processor has SSE
    list(REMOVE_ITEM SOURCE ${LIBERNT_SOURCE_DIR}/ntos/rtl/prefetch.c)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/mm/arch/amd64/cfgpage.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/boot.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/ctxswitch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/trap.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/usercall_asm.S)
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/zeropage.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/amd64/kdx64.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/boundcb.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/except.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/freeze.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/interrupt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/ipi.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/krnlinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/stackwalk.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/thrdini.c
    ${LIBERNT_SOURCE_DIR}/ntos/ps/amd64/psarchctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/stubs.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/svctable.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/traphandler.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/amd64/xstate.c)
elseif(ARCH STREQUAL "arm64")
    include_directories(${LIBERNT_SOURCE_DIR}/ntos/arch/arm64/include)
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/chkstk.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/earlyvec.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/fpstate_asm.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/trapvec.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/trapret.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/ctxswitch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/usercall_asm.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/bootstack.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/zeropage.S
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/arm64/ehandler_asm.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/strcpy.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/wcscmp.S)
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/hal/arm64/smp_trampoline.S)
    if(MSVC)
        list(APPEND ASM_SOURCE
            ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/msvc.S
            ${LIBERNT_SOURCE_DIR}/ntos/hal/arm64/psci.S)
    endif()
    list(APPEND SOURCE ${_arm_hal_sources})
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/config/arm64/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ex/arm64/init.c
        ${LIBERNT_SOURCE_DIR}/ntos/ex/arm64/probe.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/arm64/kdarm64.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/atomics.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/boot.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/cpuaudit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/early_uart.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/earlyscreen.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/emulsuspend.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/hypervisor.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/exceptinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/exp.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/floatstubs.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/freeze.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/interrupt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/ipi.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/rtlshim.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/smpdbg.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/spinlock.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/stubs.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/topology.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/trapc.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/trapdump.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm64/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/arm64/psctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/arm64/ehandler.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/arm64/rtlexcpt.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/arm64/rtlstubs.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/ctxswitch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/entry.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/float.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/stack.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/trap.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/usercall.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/usercopy.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/syscall.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/vector.S
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/riscv64/capture.S)
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/config/riscv64/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/riscv64/kdsup.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/cache.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/console.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/features.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/freeze.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/interrupt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/ipi.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/pcr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/spinlock.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/stack.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/stackwalk.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/stubs.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/syscall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/topology.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/tlb.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/trap.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/usercopy.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/vector.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/riscv64/xstate.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/riscv64/psctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/riscv64/rtlexcpt.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/riscv64/slist.c)
elseif(ARCH STREQUAL "alpha")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/arithmetic-trap.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/raise-status.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/raise-exception.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/processor.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/control-state.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/capture.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/thread-start.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/switch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/trap.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/syscall.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/float.S)
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/arithmetic.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/seh.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/seh-catalog.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/seh-trap.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/pseh.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/memory.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/processor.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/interrupt-control.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/spinlock.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/runtime.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/startup.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/except.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/trap.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/syscall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/objects.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/handoff.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/scheduler.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/switch.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/alpha/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/alpha/kdsup.c
        ${LIBERNT_SOURCE_DIR}/ntos/config/alpha/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/alpha/psctx.c)
    list(APPEND PCH_SKIP_SOURCE
        ke/alpha/arithmetic.c
        ke/alpha/seh.c
        ke/alpha/seh-catalog.c
        ke/alpha/seh-trap.c
        ke/alpha/pseh.c
        ke/alpha/memory.c
        ke/alpha/processor.c
        ke/alpha/interrupt-control.c
        ke/alpha/irql.c
        ke/alpha/spinlock.c
        ke/alpha/runtime.c
        ke/alpha/startup.c
        ke/alpha/context.c
        ke/alpha/except.c
        ke/alpha/trap.c
        ke/alpha/syscall.c
        ke/alpha/objects.c
        ke/alpha/thrdini.c
        ke/alpha/handoff.c
        ke/alpha/scheduler.c
        ke/alpha/switch.c
        ps/alpha/psctx.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/trap.S)
    list(APPEND SOURCE ${_arm_hal_sources})
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/config/arm/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/arm/kdarm.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/dispint.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/idleloop.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/align.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/console.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/firmware.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/interrupt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/mproc.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/services.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/syscall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/trapc.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/arm/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/arm/psctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/arm/rtlexcpt.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND ASM_SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/ctxswitch.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/entry.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/stack.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/syscall.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/trap.S
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/usercall.S)
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/config/ppc/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ex/ppc/ioaccess.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/ppc/kdsup.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/atomic64.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/cache.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/console.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/context.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/cpu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/interrupt.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/irql.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/kiinit.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/mmu.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/mp.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/spinlock.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/stack.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/stubs.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/syscall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/thrdini.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/trap.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/usercall.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/ppc/usercopy.c
        ${LIBERNT_SOURCE_DIR}/ntos/ps/ppc/psctx.c
        ${LIBERNT_SOURCE_DIR}/ntos/rtl/ppc/rtlexcpt.c)
endif()

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64" OR ARCH STREQUAL "arm")
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/ke/callout.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/excdispatch.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/faultreport.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/intobj.c)
endif()

if(NOT ARCH STREQUAL "ppc")
    list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdbus.c)
endif()

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/config/i386/cmhardwr.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/dispint.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/idleloop.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/nxpolicy.c
        ${LIBERNT_SOURCE_DIR}/ntos/ke/procinfo.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd64/i386/kdx86common.c)
endif()

if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64" OR ARCH STREQUAL "arm")
    list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/ke/spinlock.c)
endif()

if(NOT _WINKD_)
if(KDBG AND NOT ARCH STREQUAL "alpha")
    add_definitions(-DKDBG)
endif()

    if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/i386/kdserial.c)
        if(KDBG)
            list(APPEND ASM_SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/${ARCH}/kdb_help.S)
            list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/i386/i386-dis.c ${LIBERNT_SOURCE_DIR}/ntos/kdbg/i386/kdbwatch.c ${LIBERNT_SOURCE_DIR}/ntos/kdbg/${ARCH}/kdbregs.c)
        endif()
    elseif(ARCH STREQUAL "arm64")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/arm64/kdserial.c)
        if(KDBG)
            list(APPEND ASM_SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/arm64/kdb_help.S)
            list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/arm64/arm64-dis.c ${LIBERNT_SOURCE_DIR}/ntos/kdbg/arm64/kdbregs.c)
        endif()
    elseif(ARCH STREQUAL "ppc")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/ppc/kdserial.c)
    elseif(ARCH STREQUAL "alpha")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/i386/kdserial.c)
    elseif(ARCH STREQUAL "arm")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/arm/kdserial.c)
        if(KDBG)
            list(APPEND ASM_SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/arm/kdb_help.S)
            list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/arm/kdbregs.c)
        endif()
    elseif(ARCH STREQUAL "riscv64")
        list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd/riscv64/kdserial.c)
        if(KDBG)
            list(APPEND ASM_SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/riscv64/kdb_help.S)
            list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kdbg/riscv64/riscv64-decode.c ${LIBERNT_SOURCE_DIR}/ntos/kdbg/riscv64/riscv64-dis.c ${LIBERNT_SOURCE_DIR}/ntos/kdbg/riscv64/kdbregs.c)
        endif()
    endif()

    if(KDBG AND NOT ARCH STREQUAL "alpha")
        list(APPEND SOURCE
            ${LIBERNT_SOURCE_DIR}/ntos/mm/pool/debug/poolkdbg.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbanalyze.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbcli.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbcore.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbexpr.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbhistory.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbio.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbmem.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbobj.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbpci.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbpnp.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbsched.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbscript.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbshim.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbsymbols.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbtest.c
    ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdbtypes.c
            ${LIBERNT_SOURCE_DIR}/ntos/kdbg/kdb_symz.c)
    endif()

    list(APPEND SOURCE
        ${LIBERNT_SOURCE_DIR}/ntos/kd/kdinfo.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd/kdnetio.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdcomport.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdcomterm.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdconsole.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdkeyboard.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdlifecycle.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdlineedit.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdproviders.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdscreen.c
    ${LIBERNT_SOURCE_DIR}/ntos/kd/kdtransport.c
        ${LIBERNT_SOURCE_DIR}/ntos/kd/kdusbkbd.c)

else()
    add_definitions(-D_WINKD_)
    list(APPEND SOURCE ${LIBERNT_SOURCE_DIR}/ntos/kd64/kdwinkd.c)
endif()
