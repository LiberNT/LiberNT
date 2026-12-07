/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identify the length of a DOS memory-access instruction
 */

#include <ntifs.h>

/*
 * Hardware may omit the instruction bytes on a nested page fault.
 * Identify the DOS memory-access forms for which WHP can report bytes.
 */
UCHAR
WhpMmioInstructionLength(const UCHAR *Bytes, ULONG Count, BOOLEAN Default32)
{
    ULONG Index = 0, Immediate = 0, Opcode, Modrm, Mode, Rm;
    BOOLEAN Op32 = Default32, Addr32 = Default32, Repeat = FALSE;

    while (Index < Count)
    {
        switch (Bytes[Index])
        {
            case 0x66:
                Op32 = !Default32;
                break;
            case 0x67:
                Addr32 = !Default32;
                break;
            case 0xf2: case 0xf3:
                Repeat = TRUE;
                break;
            case 0x26: case 0x2e: case 0x36: case 0x3e: case 0x64: case 0x65:
                break;
            default:
                goto OpcodeFound;
        }
        Index++;
    }

OpcodeFound:
    if (Index >= Count)
        return 0;
    Opcode = Bytes[Index++];
    if (Repeat && !(Opcode >= 0xa4 && Opcode <= 0xaf && Opcode != 0xa8 && Opcode != 0xa9))
        return 0;
    switch (Opcode)
    {
        case 0xa0: case 0xa1: case 0xa2: case 0xa3: /* MOV moffs */
            Index += Addr32 ? 4 : 2;
            goto Done;
        case 0xa4: case 0xa5: /* MOVS */
        case 0xa6: case 0xa7: /* CMPS */
        case 0xaa: case 0xab: /* STOS */
        case 0xac: case 0xad: /* LODS */
        case 0xae: case 0xaf: /* SCAS */
        case 0x06: case 0x07: case 0x0e: case 0x16: case 0x17: case 0x1e: case 0x1f:
        case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
        case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
        case 0x9c: case 0x9d:
            goto Done;
        case 0x68: case 0x6a: /* PUSH immediate */
            Index += (Opcode == 0x6a) ? 1 : Op32 ? 4 : 2;
            goto Done;
        case 0x0f:
            if (Index >= Count)
                return 0;
            switch (Bytes[Index++])
            {
                case 0xa0: case 0xa1: case 0xa8: case 0xa9: /* PUSH/POP FS/GS */
                    goto Done;
                case 0xb6: case 0xb7: case 0xbe: case 0xbf: /* MOVZX/MOVSX */
                    break;
                default:
                    return 0;
            }
            break;
        case 0xc6: case 0xc7:
            Immediate = (Opcode == 0xc6) ? 1 : Op32 ? 4 : 2;
            break;
        case 0xf6: case 0xf7: /* TEST r/m, immediate (/0) */
            Immediate = Opcode == 0xf6 ? 1 : Op32 ? 4 : 2;
            break;
        case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8e:
        case 0xff:
            break;
        default:
            return 0;
    }

    if (Index >= Count)
        return 0;
    Modrm = Bytes[Index++];
    if ((Opcode == 0xff && ((Modrm >> 3) & 7) != 6) ||
        (Immediate && (Modrm & 0x38)))
        return 0;
    Mode = Modrm >> 6;
    Rm = Modrm & 7;
    if (Mode != 3)
    {
        if (Addr32 && Rm == 4)
        {
            if (Index >= Count)
                return 0;
            Rm = Bytes[Index++] & 7;
        }
        if (Mode == 1)
            Index++;
        else if (Mode == 2 || (Mode == 0 && Rm == (Addr32 ? 5 : 6)))
            Index += Addr32 ? 4 : 2;
    }
    Index += Immediate;

Done:
    return Index <= Count && Index <= 15 ? (UCHAR)Index : 0;
}
