add_executable(usbprobe usb/usbprobe.c)
set_module_type(usbprobe win32cui)
add_importlibs(usbprobe setupapi winusb msvcrt kernel32 ntdll)
add_rostests_file(TARGET usbprobe)

list(APPEND SOURCE
    ChangeNotification.c
    ClosePrinter.c
    DeletePrinter.c
    XcvData.c
    EnumPrinters.c
    EnumPrintProcessorDatatypes.c
    GetDefaultPrinter.c
    GetPrinter.c
    GetPrinterData.c
    GetPrintProcessorDirectory.c
    IsValidDevmode.c
    IppJobLifetime.c
    JobSecurity.c
    IppPortMonitor.c
    IppSubmitDocument.c
    OpenPrinter.c
    OpenPrinter2.c
    PrintJobOutput.c
    PrinterHandle.c
    prtcontract.c
    prtfixture.c
    rawpdf.c
    StartDocPrinter.c
    testlist.c)

add_executable(winspool_apitest ${SOURCE})
target_link_libraries(winspool_apitest wine ${PSEH_LIB})
set_module_type(winspool_apitest win32cui)
add_importlibs(winspool_apitest winspool gdi32 user32 advapi32 netapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET winspool_apitest)

add_executable(prtprobe
    prtprobe.c
    prtfixture.c
    rawpdf.c)
set_module_type(prtprobe win32cui UNICODE)
add_importlibs(prtprobe winspool gdi32 user32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET prtprobe)
