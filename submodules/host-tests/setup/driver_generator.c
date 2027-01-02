/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     In-box driver database entries for the driver finish test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define main mkdrvdb_main
#include "mkdrvdb.c"
#undef main

unsigned long
InboxFlags(const char *Guid, int CoInstallers)
{
    char Text[512], *Line;
    unsigned long Flags = ~0UL;
    INF_FILE File = { "test.inf", "test.inf", NULL };
    ULONG ErrorLine;

    snprintf(Text, sizeof(Text), "[Version]\r\nSignature=\"$Windows NT$\"\r\nClassGUID=%s\r\n[Install]\r\nCopyFiles=Files\r\n%s",
             Guid, CoInstallers ? "[Install.CoInstallers]\r\nAddReg=Values\r\n" : "");
    if (InfHostOpenBufferedFile(&File.Inf, Text, strlen(Text), 0, &ErrorLine) != 0)
        return Flags;
    Out = tmpfile();
    EmitConfiguration(&File, "Package", "Install");
    rewind(Out);
    while (fgets(Text, sizeof(Text), Out))
    {
        if ((Line = strstr(Text, "\"ConfigFlags\"")) && (Line = strstr(Line, ",0x0")))
            sscanf(strrchr(Line, ',') + 1, "%lx", &Flags);
    }
    fclose(Out);
    InfHostCloseFile(File.Inf);
    return Flags;
}
