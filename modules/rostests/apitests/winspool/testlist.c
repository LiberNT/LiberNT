/*
 * PROJECT:     ReactOS Print Spooler DLL API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Test list
 * COPYRIGHT:   Copyright 2015-2017 Colin Finck (colin@reactos.org)
 */

#define STANDALONE
#include <apitest.h>

extern void func_ChangeNotification(void);
extern void func_ClosePrinter(void);
extern void func_DeletePrinter(void);
extern void func_XcvData(void);
extern void func_EnumPrinters(void);
extern void func_EnumPrintProcessorDatatypes(void);
extern void func_GetDefaultPrinterA(void);
extern void func_GetDefaultPrinterW(void);
extern void func_GetPrinter(void);
extern void func_GetPrinterData(void);
extern void func_GetPrintProcessorDirectoryA(void);
extern void func_GetPrintProcessorDirectoryW(void);
extern void func_IsValidDevmodeA(void);
extern void func_IsValidDevmodeW(void);
extern void func_IppJobLifetime(void);
extern void func_JobSecurity(void);
extern void func_IppPortMonitor(void);
extern void func_IppSubmitDocument(void);
extern void func_OpenPrinter(void);
extern void func_OpenPrinter2(void);
extern void func_OutputContractCancel(void);
extern void func_OutputContractDevmode(void);
extern void func_OutputContractGdi(void);
extern void func_OutputContractRaw(void);
extern void func_OutputContractRefusal(void);
extern void func_PrinterHandle(void);
extern void func_StartDocPrinter(void);

const struct test winetest_testlist[] =
{
    { "ChangeNotification", func_ChangeNotification },
    { "ClosePrinter", func_ClosePrinter },
    { "DeletePrinter", func_DeletePrinter },
    { "XcvData", func_XcvData },
    { "EnumPrinters", func_EnumPrinters },
    { "EnumPrintProcessorDatatypes", func_EnumPrintProcessorDatatypes },
    { "GetDefaultPrinterA", func_GetDefaultPrinterA },
    { "GetDefaultPrinterW", func_GetDefaultPrinterW },
    { "GetPrinter", func_GetPrinter },
    { "GetPrinterData", func_GetPrinterData },
    { "GetPrintProcessorDirectoryA", func_GetPrintProcessorDirectoryA },
    { "GetPrintProcessorDirectoryW", func_GetPrintProcessorDirectoryW },
    { "IsValidDevmodeA", func_IsValidDevmodeA },
    { "IsValidDevmodeW", func_IsValidDevmodeW },
    { "IppJobLifetime", func_IppJobLifetime },
    { "JobSecurity", func_JobSecurity },
    { "IppPortMonitor", func_IppPortMonitor },
    { "IppSubmitDocument", func_IppSubmitDocument },
    { "OpenPrinter", func_OpenPrinter },
    { "OpenPrinter2", func_OpenPrinter2 },
    { "OutputContractCancel", func_OutputContractCancel },
    { "OutputContractDevmode", func_OutputContractDevmode },
    { "OutputContractGdi", func_OutputContractGdi },
    { "OutputContractRaw", func_OutputContractRaw },
    { "OutputContractRefusal", func_OutputContractRefusal },
    { "PrinterHandle", func_PrinterHandle },
    { "StartDocPrinter", func_StartDocPrinter },

    { 0, 0 }
};
