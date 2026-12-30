/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARMv7 loader reads the PAR with an access every VMSAv7 core has (ARM ARM B3.15)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <regex.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;

/* Cortex-A9 (Tegra 3) has no Large Physical Address Extension: every 64-bit CP15 access is UNDEFINED there */
int main(int argc, char **argv)
{
    char Command[4096], Line[512], Operands[256];
    regex_t Instruction;
    regmatch_t Match[3];
    int Count = 0, Translate = -1, Translates = 0, Read = -1, Reads = 0;
    FILE *Disassembly;
    size_t i, j;

    if (argc != 3)
        return 2;
    snprintf(Command, sizeof(Command), "'%s' -d '%s'", argv[1], argv[2]);
    Disassembly = popen(Command, "r");
    HOST_CHECK(Disassembly != NULL);
    if (!Disassembly)
        return HOST_CHECK_DONE();
    HOST_CHECK(regcomp(&Instruction, "^ *[0-9a-f]+:[ \t]+([0-9a-f]{2,4} +)+[ \t]*([a-z0-9.]+)[ \t]+(.*)$", REG_EXTENDED) == 0);
    while (fgets(Line, sizeof(Line), Disassembly))
    {
        char Opcode[32];
        Line[strcspn(Line, "\n")] = 0;
        if (regexec(&Instruction, Line, 3, Match, 0) != 0)
            continue;
        snprintf(Opcode, sizeof(Opcode), "%.*s", (int)(Match[2].rm_eo - Match[2].rm_so), Line + Match[2].rm_so);
        for (i = Match[2].rm_eo, j = 0; Line[i] && j + 1 < sizeof(Operands); i++)
            if (Line[i] != '#' && Line[i] != ' ' && Line[i] != '\t')
                Operands[j++] = Line[i];
        Operands[j] = 0;
        HOST_CHECK_MSG(strncmp(Opcode, "mrrc", 4) != 0 && strncmp(Opcode, "mcrr", 4) != 0,
                       "64-bit coprocessor access %s %s needs LPAE, which Cortex-A9 lacks", Opcode, Operands);
        if (!strcmp(Opcode, "mcr") && !strncmp(Operands, "p15,0x0,r", 9) && strstr(Operands, ",c7,c8,0x1"))
            Translate = Count, Translates++;
        if (!strcmp(Opcode, "mrc") && !strncmp(Operands, "p15,0x0,r", 9) && strstr(Operands, ",c7,c4,0x0"))
            Read = Count, Reads++;
        Count++;
    }
    pclose(Disassembly);
    regfree(&Instruction);
    HOST_CHECK_MSG(Count != 0, "the probe disassembled to no instructions");
    HOST_CHECK_MSG(Translates == 1, "expected one ATS1CPW (mcr p15, 0, Rt, c7, c8, 1), found %d", Translates);
    HOST_CHECK_MSG(Reads == 1, "expected one 32-bit PAR read (mrc p15, 0, Rt, c7, c4, 0), found %d", Reads);
    HOST_CHECK_MSG(Read > Translate, "the PAR is read before the translation that fills it");
    return HOST_CHECK_DONE();
}
