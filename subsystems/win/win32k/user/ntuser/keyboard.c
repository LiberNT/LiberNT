/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Keyboard functions
 * FILE:             win32ss/user/ntuser/keyboard.c
 * PROGRAMERS:       Casper S. Hornstrup (chorns@users.sourceforge.net)
 *                   Rafal Harabien (rafalh@reactos.org)
 */

#include <win32k.h>
#include <ime.h>
DBG_DEFAULT_CHANNEL(UserKbd);

BYTE gafAsyncKeyState[256 * 2 / 8]; // 2 bits per key
static BYTE gafAsyncKeyStateRecentDown[256 / 8]; // 1 bit per key
static BYTE gafRawKeyState[256 * 2 / 8]; // 2 bits per key
static UINT gfsSecureModifiers;
static PKEYBOARD_INDICATOR_TRANSLATION gpKeyboardIndicatorTrans = NULL;
static KEYBOARD_INDICATOR_PARAMETERS gIndicators = {0, 0};
KEYBOARD_ATTRIBUTES gKeyboardInfo;
static INT gLanguageToggleKeyState = 0;
DWORD gdwLanguageToggleKey = 1;
static INT gLayoutToggleKeyState = 0;
DWORD gdwLayoutToggleKey = 2;

#include <cjkcode.h>

/* State for Alt+Numpad character entry */
static enum _ALTNUM_STATE
{
    ALTNUM_INACTIVE,
    ALTNUM_OEM,     // Alt  xxx
    ALTNUM_ACP,     // Alt 0xxx
    ALTNUM_HEX_ACP, // Alt .xxx
    ALTNUM_HEX_UTF  // Alt +xxx
} gAltNumPadState = ALTNUM_INACTIVE;

static ULONG gAltNumPadValue = 0;
BOOL gbEnableHexNumpad = FALSE;

/* FUNCTIONS *****************************************************************/

/*
 * InitKeyboardImpl
 *
 * Initialization -- Right now, just zero the key state
 */
CODE_SEG("INIT")
NTSTATUS
NTAPI
InitKeyboardImpl(VOID)
{
    RtlZeroMemory(&gafAsyncKeyState, sizeof(gafAsyncKeyState));
    RtlZeroMemory(&gafAsyncKeyStateRecentDown, sizeof(gafAsyncKeyStateRecentDown));
    RtlZeroMemory(&gafRawKeyState, sizeof(gafRawKeyState));
    gfsSecureModifiers = 0;
    // Clear and set default information.
    RtlZeroMemory(&gKeyboardInfo, sizeof(gKeyboardInfo));
    gKeyboardInfo.KeyboardIdentifier.Type = 4; /* AT-101 */
    gKeyboardInfo.NumberOfFunctionKeys = 12; /* We're doing an 101 for now, so return 12 F-keys */
    return STATUS_SUCCESS;
}

/*
 * IntKeyboardGetIndicatorTrans
 *
 * Asks the keyboard driver to send a small table that shows which
 * lights should connect with which scancodes
 */
//static
NTSTATUS APIENTRY
IntKeyboardGetIndicatorTrans(HANDLE hKeyboardDevice,
                             PKEYBOARD_INDICATOR_TRANSLATION *ppIndicatorTrans)
{
    NTSTATUS Status;
    DWORD dwSize = 0;
    IO_STATUS_BLOCK Block;
    PKEYBOARD_INDICATOR_TRANSLATION pRet;

    dwSize = sizeof(KEYBOARD_INDICATOR_TRANSLATION);

    pRet = ExAllocatePoolWithTag(PagedPool,
                                 dwSize,
                                 USERTAG_KBDTABLE);

    while (pRet)
    {
        Status = ZwDeviceIoControlFile(hKeyboardDevice,
                                       NULL,
                                       NULL,
                                       NULL,
                                       &Block,
                                       IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION,
                                       NULL, 0,
                                       pRet, dwSize);

        if (Status != STATUS_BUFFER_TOO_SMALL)
            break;

        ExFreePoolWithTag(pRet, USERTAG_KBDTABLE);

        dwSize += sizeof(KEYBOARD_INDICATOR_TRANSLATION);

        pRet = ExAllocatePoolWithTag(PagedPool,
                                     dwSize,
                                     USERTAG_KBDTABLE);
    }

    if (!pRet)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(pRet, USERTAG_KBDTABLE);
        return Status;
    }

    /* The table is the driver's answer: its count must fit in what the driver returned */
    if (Block.Information < FIELD_OFFSET(KEYBOARD_INDICATOR_TRANSLATION, IndicatorList) ||
        Block.Information > dwSize ||
        pRet->NumberOfIndicatorKeys >
            (Block.Information - FIELD_OFFSET(KEYBOARD_INDICATOR_TRANSLATION, IndicatorList)) / sizeof(INDICATOR_LIST))
    {
        ExFreePoolWithTag(pRet, USERTAG_KBDTABLE);
        return STATUS_DEVICE_DATA_ERROR;
    }

    *ppIndicatorTrans = pRet;
    return Status;
}

/*
 * IntKeyboardUpdateLeds
 *
 * Sends the keyboard commands to turn on/off the lights
 */
static
NTSTATUS APIENTRY
IntKeyboardUpdateLeds(WORD wVk,
                      WORD wScanCode)
{
    UINT i;
    USHORT LedFlag = 0;

    if (!gpKeyboardIndicatorTrans)
        return STATUS_NOT_SUPPORTED;

    switch (wVk)
    {
        case VK_CAPITAL: LedFlag = KEYBOARD_CAPS_LOCK_ON; break;
        case VK_NUMLOCK: LedFlag = KEYBOARD_NUM_LOCK_ON; break;
        case VK_SCROLL: LedFlag = KEYBOARD_SCROLL_LOCK_ON; break;
        default:
            for (i = 0; i < gpKeyboardIndicatorTrans->NumberOfIndicatorKeys; i++)
            {
                if (gpKeyboardIndicatorTrans->IndicatorList[i].MakeCode == wScanCode)
                {
                    LedFlag = gpKeyboardIndicatorTrans->IndicatorList[i].IndicatorFlags;
                    break;
                }
            }
    }

    if (LedFlag)
    {
        gIndicators.LedFlags ^= LedFlag;

        /* Update the lights on the hardware */
        UserSendKeyboardControl(IOCTL_KEYBOARD_SET_INDICATORS, &gIndicators, sizeof(gIndicators));
    }

    return STATUS_SUCCESS;
}

/*
 * UserInitKeyboard
 *
 * Initializes keyboard indicators translation and their state
 */
VOID NTAPI
UserInitKeyboard(HANDLE hKeyboardDevice)
{
    NTSTATUS Status;
    IO_STATUS_BLOCK Block;

    IntKeyboardGetIndicatorTrans(hKeyboardDevice, &gpKeyboardIndicatorTrans);

    Status = ZwDeviceIoControlFile(hKeyboardDevice,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &Block,
                                   IOCTL_KEYBOARD_QUERY_INDICATORS,
                                   NULL, 0,
                                   &gIndicators,
                                   sizeof(gIndicators));

    if (!NT_SUCCESS(Status))
    {
        WARN("NtDeviceIoControlFile() failed, ignored\n");
        gIndicators.LedFlags = 0;
        gIndicators.UnitId = 0;
    }

    SET_KEY_LOCKED(gafAsyncKeyState, VK_CAPITAL,
                   gIndicators.LedFlags & KEYBOARD_CAPS_LOCK_ON);
    SET_KEY_LOCKED(gafAsyncKeyState, VK_NUMLOCK,
                   gIndicators.LedFlags & KEYBOARD_NUM_LOCK_ON);
    SET_KEY_LOCKED(gafAsyncKeyState, VK_SCROLL,
                   gIndicators.LedFlags & KEYBOARD_SCROLL_LOCK_ON);

    // FIXME: Need device driver to work! HID support more than one!!!!
    Status = ZwDeviceIoControlFile(hKeyboardDevice,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &Block,
                                   IOCTL_KEYBOARD_QUERY_ATTRIBUTES,
                                   NULL, 0,
                                   &gKeyboardInfo, sizeof(gKeyboardInfo));

    if (!NT_SUCCESS(Status))
    {
        WARN("NtDeviceIoControlFile() failed, ignored (Status 0x%08lx)\n", Status);
    }
    TRACE("Keyboard type %u, subtype %u and number of func keys %u\n",
             gKeyboardInfo.KeyboardIdentifier.Type,
             gKeyboardInfo.KeyboardIdentifier.Subtype,
             gKeyboardInfo.NumberOfFunctionKeys);

    UserSetKeyboardTypematic();
}

VOID
NTAPI
UserRefreshKeyboardIndicators(VOID)
{
    UserSendKeyboardControl(IOCTL_KEYBOARD_SET_INDICATORS, &gIndicators, sizeof(gIndicators));
}

VOID
NTAPI
UserGetKeyboardTypematic(
    _Out_ PULONG Delay,
    _Out_ PULONG Rate)
{
    *Delay = (((ULONG)gspv.iKbdDelay & 3) + 1) * 250;
    *Rate = 2 + (min(gspv.dwKbdSpeed, 31) * 28 + 15) / 31;
}

VOID
NTAPI
UserSetKeyboardTypematic(VOID)
{
    KEYBOARD_TYPEMATIC_PARAMETERS Typematic;
    ULONG Delay, Rate;

    if (!UserKeyboardPresent())
        return;

    UserGetKeyboardTypematic(&Delay, &Rate);
    Typematic.UnitId = 0;
    Typematic.Delay = (USHORT)Delay;
    Typematic.Rate = (USHORT)Rate;
    UserSendKeyboardControl(IOCTL_KEYBOARD_SET_TYPEMATIC, &Typematic, sizeof(Typematic));
}

/*
 * IntSimplifyVk
 *
 * Changes virtual keys which distinguish between left and right hand, to keys which don't distinguish
 */
static
WORD
IntSimplifyVk(WORD wVk)
{
    switch (wVk)
    {
        case VK_LSHIFT:
        case VK_RSHIFT:
            return VK_SHIFT;

        case VK_LCONTROL:
        case VK_RCONTROL:
            return VK_CONTROL;

        case VK_LMENU:
        case VK_RMENU:
            return VK_MENU;

        default:
            return wVk;
    }
}

/*
 * IntFixVk
 *
 * Changes virtual keys which don't not distinguish between left and right hand to proper keys
 */
static
WORD
IntFixVk(WORD wVk, BOOL bExt)
{
    switch (wVk)
    {
        case VK_SHIFT:
            return bExt ? VK_RSHIFT : VK_LSHIFT;

        case VK_CONTROL:
            return bExt ? VK_RCONTROL : VK_LCONTROL;

        case VK_MENU:
            return bExt ? VK_RMENU : VK_LMENU;

        default:
            return wVk;
    }
}

/*
 * IntTranslateNumpadKey
 *
 * Translates numpad keys when numlock is enabled
 */
static
WORD
IntTranslateNumpadKey(WORD wVk)
{
    switch (wVk)
    {
        case VK_INSERT: return VK_NUMPAD0;
        case VK_END: return VK_NUMPAD1;
        case VK_DOWN: return VK_NUMPAD2;
        case VK_NEXT: return VK_NUMPAD3;
        case VK_LEFT: return VK_NUMPAD4;
        case VK_CLEAR: return VK_NUMPAD5;
        case VK_RIGHT: return VK_NUMPAD6;
        case VK_HOME: return VK_NUMPAD7;
        case VK_UP: return VK_NUMPAD8;
        case VK_PRIOR: return VK_NUMPAD9;
        case VK_DELETE: return VK_DECIMAL;
        default: return wVk;
    }
}

/*
 * IntGetModBits
 *
 * Gets layout specific modification bits, for example KBDSHIFT, KBDCTRL, KBDALT
 */
static
DWORD
IntGetModBits(PKBDTABLES pKbdTbl, PBYTE pKeyState)
{
    DWORD i, dwModBits = 0;

    /* DumpKeyState( KeyState ); */

    for (i = 0; pKbdTbl->pCharModifiers->pVkToBit[i].Vk; i++)
        if (IS_KEY_DOWN(pKeyState, pKbdTbl->pCharModifiers->pVkToBit[i].Vk))
            dwModBits |= pKbdTbl->pCharModifiers->pVkToBit[i].ModBits;

    TRACE("Current Mod Bits: %lx\n", dwModBits);

    return dwModBits;
}

/*
 * IntTranslateChar
 *
 * Translates virtual key to character
 */
static
BOOL
IntTranslateChar(WORD wVirtKey,
                 PBYTE pKeyState,
                 PBOOL pbDead,
                 PBOOL pbLigature,
                 PWCHAR pwcTranslatedChar,
                 PDWORD pdwModNumber,
                 PKBDTABLES pKbdTbl)
{
    PVK_TO_WCHAR_TABLE pVkToVchTbl;
    PVK_TO_WCHARS10 pVkToVch;
    DWORD i, dwModBits, dwVkModBits, dwModNumber = 0;
    WCHAR wch;
    BOOL bAltGr;
    WORD wCaplokAttr;

    dwModBits = pKeyState ? IntGetModBits(pKbdTbl, pKeyState) : 0;
    bAltGr = pKeyState && (pKbdTbl->fLocaleFlags & KLLF_ALTGR) &&
             (dwModBits & (KBDALT | KBDCTRL)) == (KBDALT | KBDCTRL) &&
             IS_KEY_DOWN(pKeyState, VK_RMENU);
    wCaplokAttr = bAltGr ? CAPLOKALTGR : CAPLOK;

    TRACE("TryToTranslate: %04x %x\n", wVirtKey, dwModBits);

    /* If ALT without CTRL has ben used, remove ALT flag */
    if ((dwModBits & (KBDALT|KBDCTRL)) == KBDALT)
        dwModBits &= ~KBDALT;

    if (dwModBits > pKbdTbl->pCharModifiers->wMaxModBits)
    {
        TRACE("dwModBits %x > wMaxModBits %x\n", dwModBits, pKbdTbl->pCharModifiers->wMaxModBits);
        return FALSE;
    }

    for (i = 0; pKbdTbl->pVkToWcharTable[i].pVkToWchars; i++)
    {
        pVkToVchTbl = &pKbdTbl->pVkToWcharTable[i];
        pVkToVch = (PVK_TO_WCHARS10)(pVkToVchTbl->pVkToWchars);
        while (pVkToVch->VirtualKey)
        {
            if (wVirtKey == (pVkToVch->VirtualKey & 0xFF))
            {
                dwVkModBits = dwModBits;

                if (pKeyState && IS_KEY_LOCKED(pKeyState, VK_CAPITAL))
                {
                    if (pVkToVch->Attributes & SGCAPS)
                    {
                        PVK_TO_WCHARS10 CapsRow = (PVK_TO_WCHARS10)((PBYTE)pVkToVch + pVkToVchTbl->cbSize);
                        if (CapsRow->VirtualKey == 0xff)
                            CapsRow = (PVK_TO_WCHARS10)((PBYTE)CapsRow + pVkToVchTbl->cbSize);
                        if (CapsRow->VirtualKey == pVkToVch->VirtualKey)
                            pVkToVch = CapsRow;
                    }
                    else if (pVkToVch->Attributes & wCaplokAttr)
                        dwVkModBits ^= KBDSHIFT;
                }

                if (dwVkModBits > pKbdTbl->pCharModifiers->wMaxModBits)
                    break;

                /* Get modification number */
                dwModNumber = pKbdTbl->pCharModifiers->ModNumber[dwVkModBits];
                if (dwModNumber >= pVkToVchTbl->nModifications)
                {
                    TRACE("dwModNumber %u >= nModifications %u\n", dwModNumber, pVkToVchTbl->nModifications);
                    break;
                }

                /* Read character */
                wch = pVkToVch->wch[dwModNumber];
                if (wch == WCH_NONE)
                    break;

                *pbDead = (wch == WCH_DEAD);
                *pbLigature = (wch == WCH_LGTR);
                *pwcTranslatedChar = wch;
                if (pdwModNumber)
                    *pdwModNumber = dwModNumber;

                TRACE("%lu %04x: dwModNumber %08x Char %04x\n",
                      i, wVirtKey, dwModNumber, wch);

                if (*pbDead)
                {
                    /* After WCH_DEAD, real character is located */
                    pVkToVch = (PVK_TO_WCHARS10)(((BYTE *)pVkToVch) + pVkToVchTbl->cbSize);
                    if (pVkToVch->VirtualKey != 0xFF)
                    {
                        WARN("Found dead key with no trailer in the table.\n");
                        WARN("VK: %04x, ADDR: %p\n", wVirtKey, pVkToVch);
                        break;
                    }
                    *pwcTranslatedChar = pVkToVch->wch[dwModNumber];
                }
                return TRUE;
            }
            pVkToVch = (PVK_TO_WCHARS10)(((BYTE *)pVkToVch) + pVkToVchTbl->cbSize);
        }
    }

    /* If nothing has been found in layout, check if this is ASCII control character.
       Note: we could add it to layout table, but windows does not have it there */
    if (wVirtKey >= 'A' && wVirtKey <= 'Z' &&
        pKeyState && IS_KEY_DOWN(pKeyState, VK_CONTROL) &&
        !IS_KEY_DOWN(pKeyState, VK_MENU) &&
        (!(dwModBits & KBDSHIFT) ||
         pKbdTbl->pCharModifiers->ModNumber[dwModBits] != SHFT_INVALID))
    {
        *pwcTranslatedChar = (wVirtKey - 'A') + 1; /* ASCII control character */
        *pbDead = FALSE;
        *pbLigature = FALSE;
        return TRUE;
    }

    return FALSE;
}

/*
 * IntToUnicodeEx
 *
 * Translates virtual key to characters
 */
static
int APIENTRY
IntToUnicodeEx(UINT wVirtKey,
               UINT wScanCode,
               PBYTE pKeyState,
               LPWSTR pwszBuff,
               int cchBuff,
               UINT wFlags,
               PKBDTABLES pKbdTbl)
{
    const UINT PreserveKeyboardState = 4;
    static WCHAR PendingDeadChar;
    WCHAR wchTranslatedChar;
    WCHAR wchDead = PendingDeadChar;
    BOOL bDead, bLigature;
    int iRet = 0;
    DWORD dwModNumber = 0;

    ASSERT(pKbdTbl);

    if (!IntTranslateChar(wVirtKey,
                          pKeyState,
                          &bDead,
                          &bLigature,
                          &wchTranslatedChar,
                          &dwModNumber,
                          pKbdTbl))
    {
        return 0;
    }

    if (wchDead && !bDead && !bLigature &&
        wVirtKey >= 'A' && wVirtKey <= 'Z' && wchTranslatedChar == wVirtKey - 'A' + 1 &&
        pKeyState && IS_KEY_DOWN(pKeyState, VK_CONTROL) && !IS_KEY_DOWN(pKeyState, VK_MENU))
    {
        if (cchBuff <= 0)
            return 0;
        pwszBuff[0] = wchTranslatedChar;
        return 1;
    }

    if (bLigature)
    {
        PLIGATURE1 pLigature = pKbdTbl->pLigature;
        UINT i;

        if (!pLigature || !pKbdTbl->cbLgEntry)
            return 0;

        while (pLigature->VirtualKey)
        {
            if (pLigature->VirtualKey == (wVirtKey & 0xFF) &&
                pLigature->ModificationNumber == dwModNumber)
            {
                if (wchDead && cchBuff > iRet)
                    pwszBuff[iRet++] = wchDead;
                if (!(wFlags & PreserveKeyboardState))
                    PendingDeadChar = 0;
                for (i = 0; i < pKbdTbl->nLgMax && cchBuff > iRet; i++)
                {
                    if (pLigature->wch[i] == WCH_NONE || !pLigature->wch[i])
                        break;
                    pwszBuff[iRet++] = pLigature->wch[i];
                }
                return iRet;
            }
            pLigature = (PLIGATURE1)((PBYTE)pLigature + pKbdTbl->cbLgEntry);
        }
        return 0;
    }

    /* If we got dead char in previous call check dead keys in keyboard layout */
    if (wchDead)
    {
        UINT i;
        WCHAR wchFirst, wchSecond;
        TRACE("Previous dead char: %lc (%x)\n", wchDead, wchDead);

        if (pKbdTbl->pDeadKey)
        {
            for (i = 0; pKbdTbl->pDeadKey[i].dwBoth; i++)
            {
                wchFirst = pKbdTbl->pDeadKey[i].dwBoth >> 16;
                wchSecond = pKbdTbl->pDeadKey[i].dwBoth & 0xFFFF;
                if (wchFirst == wchDead && wchSecond == wchTranslatedChar)
                {
                    if (pKbdTbl->pDeadKey[i].uFlags & DKF_DEAD)
                    {
                        if (!(wFlags & PreserveKeyboardState))
                            PendingDeadChar = pKbdTbl->pDeadKey[i].wchComposed;
                        if (cchBuff <= 0)
                            return 0;
                        pwszBuff[0] = 0;
                        return -1;
                    }

                    wchTranslatedChar = pKbdTbl->pDeadKey[i].wchComposed;
                    wchDead = 0;
                    bDead = FALSE;
                    break;
                }
            }
        }
        else
        {
#if defined(__GNUC__)
            if (wchDead == 0x8000)
            {
                ERR("GCC is inventing bits, ignoring fake dead key\n");
                wchDead = 0;
            }
#endif
        }

        TRACE("Final char: %lc (%x)\n", wchTranslatedChar, wchTranslatedChar);
    }

    /* Dead char has not been not found */
    if (wchDead)
    {
        /* Treat both characters normally */
        if (cchBuff > iRet)
            pwszBuff[iRet++] = wchDead;
        bDead = FALSE;
    }

    /* Add character to the buffer */
    if (cchBuff > iRet)
        pwszBuff[iRet++] = wchTranslatedChar;

    /* Save dead character */
    if (!(wFlags & PreserveKeyboardState))
        PendingDeadChar = bDead ? wchTranslatedChar : 0;

    return bDead ? -iRet : iRet;
}

/*
 * IntVkToVsc
 *
 * Translates virtual key to scan code
 */
static
WORD FASTCALL
IntVkToVsc(WORD wVk, PKBDTABLES pKbdTbl)
{
    unsigned i;

    ASSERT(pKbdTbl);

    /* Check standard keys first */
    for (i = 0; i < pKbdTbl->bMaxVSCtoVK; i++)
    {
        if ((pKbdTbl->pusVSCtoVK[i] & 0xFF) == wVk)
            return i;
    }

    /* Check extended keys now */
    for (i = 0; pKbdTbl->pVSCtoVK_E0[i].Vsc; i++)
    {
        if ((pKbdTbl->pVSCtoVK_E0[i].Vk & 0xFF) == wVk)
            return 0xE000 | pKbdTbl->pVSCtoVK_E0[i].Vsc;
    }

    for (i = 0; pKbdTbl->pVSCtoVK_E1[i].Vsc; i++)
    {
        if ((pKbdTbl->pVSCtoVK_E1[i].Vk & 0xFF) == wVk)
            return 0xE100 | pKbdTbl->pVSCtoVK_E1[i].Vsc;
    }

    if ((wVk >= VK_NUMPAD0 && wVk <= VK_NUMPAD9) || wVk == VK_DECIMAL)
    {
        for (i = 0; i < pKbdTbl->bMaxVSCtoVK; i++)
        {
            WORD entry = pKbdTbl->pusVSCtoVK[i];
            if ((entry & KBDNUMPAD) && IntTranslateNumpadKey(entry & 0xFF) == wVk)
                return i;
        }
    }

    /* Virtual key has not been found */
    return 0;
}

/*
 * IntVscToVk
 *
 * Translates prefixed scancode to virtual key
 */
static
WORD FASTCALL
IntVscToVk(WORD wScanCode, PKBDTABLES pKbdTbl)
{
    unsigned i;
    WORD wVk = 0;

    ASSERT(pKbdTbl);

    if ((wScanCode & 0xFF00) == 0xE000)
    {
        for (i = 0; pKbdTbl->pVSCtoVK_E0[i].Vsc; i++)
        {
            if (pKbdTbl->pVSCtoVK_E0[i].Vsc == (wScanCode & 0xFF))
            {
                wVk = pKbdTbl->pVSCtoVK_E0[i].Vk;
            }
        }
    }
    else if ((wScanCode & 0xFF00) == 0xE100)
    {
        for (i = 0; pKbdTbl->pVSCtoVK_E1[i].Vsc; i++)
        {
            if (pKbdTbl->pVSCtoVK_E1[i].Vsc == (wScanCode & 0xFF))
            {
                wVk = pKbdTbl->pVSCtoVK_E1[i].Vk;
            }
        }
    }
    else if (wScanCode < pKbdTbl->bMaxVSCtoVK)
    {
        wVk = pKbdTbl->pusVSCtoVK[wScanCode];
    }

    /* 0xFF nad 0x00 are invalid VKs */
    return wVk != 0xFF ? wVk : 0;
}

/*
 * IntVkToChar
 *
 * Translates virtual key to character, ignoring shift state
 */
static
WCHAR FASTCALL
IntVkToChar(WORD wVk, PKBDTABLES pKbdTbl)
{
    WCHAR wch;
    BOOL bDead, bLigature;

    ASSERT(pKbdTbl);

    if (IntTranslateChar(wVk,
                         NULL,
                         &bDead,
                         &bLigature,
                         &wch,
                         NULL,
                         pKbdTbl))
    {
        return wch;
    }

    return 0;
}

/*
 * IntMapVkToChar
 *
 * Implements the MAPVK_VK_TO_CHAR API mapping. This is intentionally separate
 * from IntVkToChar because Windows preserves virtual-key identity for A-Z here,
 * while other translation paths use the layout table's unshifted character.
 */
static
UINT FASTCALL
IntMapVkToChar(WORD wVk, PKBDTABLES pKbdTbl)
{
    WCHAR wch;
    BOOL bDead, bLigature;

    ASSERT(pKbdTbl);

    if (wVk >= 'A' && wVk <= 'Z')
        return wVk;

    if (!IntTranslateChar(wVk,
                          NULL,
                          &bDead,
                          &bLigature,
                          &wch,
                          NULL,
                          pKbdTbl))
    {
        return 0;
    }

    if (bLigature)
        return 0;

    return bDead ? ((UINT)wch | 0x80000000) : (UINT)wch;
}

/*
 * NtUserGetAsyncKeyState
 *
 * Gets key state from global bitmap
 */
SHORT
APIENTRY
NtUserGetAsyncKeyState(INT Key)
{
    WORD wRet = 0;

    TRACE("Enter NtUserGetAsyncKeyState\n");

    if (Key >= 0x100 || Key < 0)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        ERR("Invalid parameter Key\n");
        return 0;
    }

    if (Key == 0)
        return (SHORT)0x8000;

    UserEnterShared();
    BOOLEAN bDom0 = UserDomainLockExclusive(DLT_ASYNCKEYSTATE);

    if (IS_KEY_DOWN(gafAsyncKeyState, Key))
        wRet |= 0x8000; // If down, windows returns 0x8000.
    if (gafAsyncKeyStateRecentDown[Key / 8] & (1 << (Key % 8)))
        wRet |= 0x1;
    gafAsyncKeyStateRecentDown[Key / 8] &= ~(1 << (Key % 8));

    UserDomainUnlockExclusive(DLT_ASYNCKEYSTATE, bDom0);
    UserLeave();

    TRACE("Leave NtUserGetAsyncKeyState, ret=%u\n", wRet);
    return wRet;
}

/*
 * UpdateAsyncKeyState
 *
 * Updates gafAsyncKeyState array
 */
static
VOID NTAPI
UpdateAsyncKeyState(WORD wVk, BOOL bIsDown)
{
    if (bIsDown)
    {
        /* If it's first key down event, xor lock bit */
        if (!IS_KEY_DOWN(gafAsyncKeyState, wVk))
            SET_KEY_LOCKED(gafAsyncKeyState, wVk, !IS_KEY_LOCKED(gafAsyncKeyState, wVk));

        SET_KEY_DOWN(gafAsyncKeyState, wVk, TRUE);
        gafAsyncKeyStateRecentDown[wVk / 8] |= (1 << (wVk % 8));
    }
    else
        SET_KEY_DOWN(gafAsyncKeyState, wVk, FALSE);
}

/*
 * co_CallLowLevelKeyboardHook
 *
 * Calls WH_KEYBOARD_LL hook
 */
static LRESULT
co_CallLowLevelKeyboardHook(WORD wVk, WORD wScanCode, DWORD dwFlags, BOOL bInjected, DWORD dwTime, DWORD dwExtraInfo, WORD wSimpleVk, BOOL bIsSimpleDown)
{
    KBDLLHOOKSTRUCT KbdHookData;
    UINT uMsg;
    BOOL bAltDown = (wSimpleVk == VK_MENU) ? bIsSimpleDown : IS_KEY_DOWN(gafRawKeyState, VK_MENU);
    BOOL bCtrlDown = (wSimpleVk == VK_CONTROL) ? bIsSimpleDown : IS_KEY_DOWN(gafRawKeyState, VK_CONTROL);

    KbdHookData.vkCode = wVk;
    KbdHookData.scanCode = wScanCode;
    KbdHookData.flags = 0;
    if (dwFlags & KEYEVENTF_EXTENDEDKEY)
        KbdHookData.flags |= LLKHF_EXTENDED;
    if (bAltDown && !bCtrlDown)
        KbdHookData.flags |= LLKHF_ALTDOWN;
    if (dwFlags & KEYEVENTF_KEYUP)
        KbdHookData.flags |= LLKHF_UP;
    if (bInjected)
        KbdHookData.flags |= LLKHF_INJECTED;
    KbdHookData.time = dwTime;
    KbdHookData.dwExtraInfo = dwExtraInfo;

    if (bAltDown && !bCtrlDown)
        uMsg = (dwFlags & KEYEVENTF_KEYUP) ? WM_SYSKEYUP : WM_SYSKEYDOWN;
    else
        uMsg = (dwFlags & KEYEVENTF_KEYUP) ? WM_KEYUP : WM_KEYDOWN;

    return co_HOOK_CallHooks(WH_KEYBOARD_LL, HC_ACTION, uMsg, (LPARAM)&KbdHookData);
}

/*
 * SnapWindow
 *
 * Saves snapshot of specified window or whole screen in the clipboard
 */
static VOID
SnapWindow(HWND hWnd)
{
    HBITMAP hbm = NULL, hbmOld;
    HDC hdc = NULL, hdcMem;
    SETCLIPBDATA scd;
    INT x = 0, y = 0, cx = 0, cy = 0;
    PWND pWnd = NULL;
    BOOL bFullScreen = (hWnd == NULL);

    TRACE("SnapWindow(%p)\n", hWnd);

    if (bFullScreen)
    {
        /* Capture the composed screen DC rather than the desktop window's DC,
         * which only holds the wallpaper and watermark under DWM composition. */
        hdc = UserGetDCEx(NULL, NULL, DCX_CACHE | DCX_WINDOW);
        if (!hdc)
        {
            ERR("UserGetDCEx(screen) failed!\n");
            goto cleanup;
        }
        x = UserGetSystemMetrics(SM_XVIRTUALSCREEN);
        y = UserGetSystemMetrics(SM_YVIRTUALSCREEN);
        cx = UserGetSystemMetrics(SM_CXVIRTUALSCREEN);
        cy = UserGetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (cx <= 0 || cy <= 0)
        {
            PWND pDesktop = UserGetWindowObject(IntGetInputDesktopWindow());
            if (!pDesktop)
            {
                ERR("Invalid desktop window\n");
                goto cleanup;
            }
            x = 0;
            y = 0;
            cx = pDesktop->rcWindow.right - pDesktop->rcWindow.left;
            cy = pDesktop->rcWindow.bottom - pDesktop->rcWindow.top;
        }
        IntCompositionPrepareScreenReadFromSnap(hdc);
    }
    else
    {
        pWnd = UserGetWindowObject(hWnd);
        if (!pWnd)
        {
            ERR("Invalid window\n");
            goto cleanup;
        }

        hdc = UserGetDCEx(pWnd, NULL, DCX_USESTYLE | DCX_WINDOW);
        if (!hdc)
        {
            ERR("UserGetDCEx failed!\n");
            goto cleanup;
        }

        cx = pWnd->rcWindow.right - pWnd->rcWindow.left;
        cy = pWnd->rcWindow.bottom - pWnd->rcWindow.top;
    }

    if (cx <= 0 || cy <= 0)
        goto cleanup;

    hbm = NtGdiCreateCompatibleBitmap(hdc, cx, cy);
    if (!hbm)
    {
        ERR("NtGdiCreateCompatibleBitmap failed!\n");
        goto cleanup;
    }

    hdcMem = NtGdiCreateCompatibleDC(hdc);
    if (!hdcMem)
    {
        ERR("NtGdiCreateCompatibleDC failed!\n");
        goto cleanup;
    }

    hbmOld = NtGdiSelectBitmap(hdcMem, hbm);
    NtGdiBitBlt(hdcMem, 0, 0, cx, cy, hdc, x, y, SRCCOPY | CAPTUREBLT, CLR_INVALID, 0);
    NtGdiSelectBitmap(hdcMem, hbmOld);
    IntGdiDeleteDC(hdcMem, FALSE);

    /* Save snapshot in clipboard */
    if (UserOpenClipboard(NULL))
    {
        UserEmptyClipboard();
        scd.fIncSerialNumber = TRUE;
        scd.fGlobalHandle = FALSE;
        if (UserSetClipboardData(CF_BITMAP, hbm, &scd))
        {
            /* Bitmap is managed by system now */
            hbm = NULL;
        }
        UserCloseClipboard();
    }

cleanup:
    if (hbm)
        GreDeleteObject(hbm);
    if (hdc)
        UserReleaseDC(pWnd, hdc, FALSE);
}

/* Find the next/previous keyboard layout of the same/different language */
static PKL FASTCALL
IntGetNextKL(
    _In_ PKL pKL,
    _In_ BOOL bNext,
    _In_ KEYBOARD_LAYOUT_FILTER Filter)
{
    PKL pFirstKL = pKL;
    LANGID LangID = LOWORD(pKL->hkl);

    do
    {
        pKL = (bNext ? pKL->pklNext : pKL->pklPrev);

        if (!(pKL->dwKL_Flags & KL_UNLOAD) &&
            (Filter == KeyboardLayoutAnyLanguage ||
             (Filter == KeyboardLayoutSameLanguage) == (LangID == LOWORD(pKL->hkl))))
            return pKL;
    } while (pKL != pFirstKL);

    return pFirstKL;
}

/* Perform layout toggle by [Left Alt]+Shift or Ctrl+Shift */
VOID FASTCALL
IntLanguageToggle(
    _In_ PUSER_MESSAGE_QUEUE pFocusQueue,
    _In_ KEYBOARD_LAYOUT_FILTER Filter,
    _In_ INT nKeyState)
{
    PWND pWnd;
    PTHREADINFO pti;
    PKL pkl;

    ASSERT(nKeyState == INPUTLANGCHANGE_FORWARD || nKeyState == INPUTLANGCHANGE_BACKWARD);

    if (!pFocusQueue)
    {
        ERR("IntLanguageToggle(): NULL pFocusQueue\n");
        return;
    }
    pWnd = pFocusQueue->spwndFocus;
    if (!pWnd)
        pWnd = pFocusQueue->spwndActive;
    if (!pWnd)
        return;

    pti = pWnd->head.pti;
    pkl = pti->KeyboardLayout;
    if (!pkl)
        return;

    if (nKeyState == INPUTLANGCHANGE_FORWARD)
        pkl = IntGetNextKL(pkl, TRUE, Filter);
    else if (nKeyState == INPUTLANGCHANGE_BACKWARD)
        pkl = IntGetNextKL(pkl, FALSE, Filter);

    if (pkl)
        IntSetForegroundKeyboardLayout(pkl->hkl);
}

/* Check Language Toggle by [Left Alt]+Shift or Ctrl+Shift */
static BOOL
IntCheckLanguageToggle(
    _In_ PUSER_MESSAGE_QUEUE pFocusQueue,
    _In_ BOOL bIsDown,
    _In_ WORD wVk,
    _Inout_ PINT pKeyState)
{
    if (bIsDown) /* Toggle key combination is pressed? */
    {
        if (wVk == VK_LSHIFT)
            *pKeyState = INPUTLANGCHANGE_FORWARD;
        else if (wVk == VK_RSHIFT)
            *pKeyState = INPUTLANGCHANGE_BACKWARD;
        else if (!wVk && IS_KEY_DOWN(gafAsyncKeyState, VK_LSHIFT))
            *pKeyState = INPUTLANGCHANGE_FORWARD;
        else if (!wVk && IS_KEY_DOWN(gafAsyncKeyState, VK_RSHIFT))
            *pKeyState = INPUTLANGCHANGE_BACKWARD;
        else
            return FALSE;
    }
    else
    {
        if (*pKeyState == 0)
            return FALSE;

        IntLanguageToggle(pFocusQueue,
                          pKeyState == &gLayoutToggleKeyState ?
                              KeyboardLayoutSameLanguage : KeyboardLayoutOtherLanguages,
                          *pKeyState);
        *pKeyState = 0;
    }
    return TRUE;
}

/**
 * @brief   Handles Alt+Numpad character composition.
 *
 * @param[in]   wVk
 * The virtual key code of the key being input, in its "simplified"
 * shift-less version, as given by IntSimplifyVk().
 *
 * @param[in]   bIsDown
 * TRUE if the current key is being pressed; FALSE if it is released.
 *
 * @return
 * TRUE if no further key processing needs to be done;
 * FALSE if regular key processing has to be done by the caller.
 **/
static BOOL
IntHandleAltNumpad(
    _In_ WORD wVk,
    _In_ BOOL bIsDown,
    _In_ DWORD dwTime /*,
    _In_ PUSER_MESSAGE_QUEUE pFocusQueue */)
{
    if (bIsDown &&
        IS_KEY_DOWN(gafAsyncKeyState, VK_MENU) &&
        !IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
    {
        TRACE("VK_MENU && !VK_CONTROL - wVk: 0x%04x\n", wVk);

        /* Initialize the Alt+Numpad state if necessary */
        if (gAltNumPadState == ALTNUM_INACTIVE)
        {
            if (gbEnableHexNumpad && (wVk == VK_DECIMAL)) // || (wVk == VK_OEM_PERIOD)
                gAltNumPadState = ALTNUM_HEX_ACP, wVk = VK_NUMPAD0; // Replace '.' by '0'
            else if (gbEnableHexNumpad && (wVk == VK_ADD)) // || (wVk == VK_OEM_PLUS)
                gAltNumPadState = ALTNUM_HEX_UTF, wVk = VK_NUMPAD0; // Replace '+' by '0'
            else if (wVk >= VK_NUMPAD0 && wVk <= VK_NUMPAD9) // || (wVk >= '0' && wVk <= '9')
                gAltNumPadState = (wVk == VK_NUMPAD0) ? ALTNUM_ACP : ALTNUM_OEM;
            else
                return FALSE; /* Unhandled, do regular key processing */
        }

        /* Check the incoming key */
        switch (gAltNumPadState)
        {
            case ALTNUM_OEM: case ALTNUM_ACP:
            {
                UINT uDigit;

                /* Check if it is a numpad digit */
                if (wVk >= VK_NUMPAD0 && wVk <= VK_NUMPAD9)
                    uDigit = wVk - VK_NUMPAD0;
                // else if (wVk >= '0' && wVk <= '9')
                //     uDigit = wVk - '0';
                else
                    break;

                /* Build the decimal value; the value can overflow
                 * and be truncated (same behaviour as on Windows) */
                gAltNumPadValue = (gAltNumPadValue * 10) + uDigit;
                return TRUE; /* No key processing needs to be done */
            }
            case ALTNUM_HEX_ACP: case ALTNUM_HEX_UTF:
            {
                UINT uDigit;

                /* Check if it represents a valid hexadecimal digit */
                if (wVk >= VK_NUMPAD0 && wVk <= VK_NUMPAD9)
                    uDigit = wVk - VK_NUMPAD0;
                else if (wVk >= '0' && wVk <= '9')
                    uDigit = wVk - '0';
                else if (wVk >= 'A' && wVk <= 'F')
                    uDigit = wVk - 'A' + 10;
                else
                    break;

                /* Build the hexadecimal value; the value can overflow
                 * and be truncated (same behaviour as on Windows) */
                gAltNumPadValue = (gAltNumPadValue * 16) + uDigit;
                return TRUE; /* No key processing needs to be done */
            }
            DEFAULT_UNREACHABLE;
        }

        /* If the incoming key is not the ALT key, reset the Alt+Numpad state */
        if (wVk != VK_MENU)
        {
            gAltNumPadState = ALTNUM_INACTIVE;
            gAltNumPadValue = 0;
        }
    }
    TRACE("gAltNumPadState: %lu, gAltNumPadValue: %lu\n",
          gAltNumPadState, gAltNumPadValue);

    /* Check for the end of an Alt+Numpad sequence, triggered by the ALT key release */
    if ((gAltNumPadState != ALTNUM_INACTIVE) && !bIsDown && (wVk == VK_MENU))
    {
        PUSER_MESSAGE_QUEUE pFocusQueue = IntGetFocusMessageQueue();

        TRACE("End of Alt+Numpad\n");
        if (gAltNumPadValue != 0 && pFocusQueue && pFocusQueue->ptiKeyboard)
        {
            NTSTATUS Status;
            WCHAR wchUnicodeChar;

            /* Convert the input codepoint value to UTF-16 */
            if (gAltNumPadState == ALTNUM_HEX_UTF)
            {
                /* Convert the Unicode codepoint to UTF-16 */
                // FIXME: We currently support only the Basic Multilingual Plane
                // (equivalent to UCS-2) and don't exclude the surrogate range
                // (U+D800 to U+DFFF). In the future, we should handle all the
                // valid values, generating two UTF-16 code units if necessary
                // so as to support the other Unicode planes.
                // See https://en.wikipedia.org/wiki/UTF-16#Description
                wchUnicodeChar = (WCHAR)(gAltNumPadValue & 0xFFFF);
                Status = STATUS_SUCCESS;
            }
            else
            {
                NTSTATUS (NTAPI* pRtlCPToUnicodeN)(
                    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) PWCH UnicodeString,
                    _In_ ULONG MaxBytesInUnicodeString,
                    _Out_opt_ PULONG BytesInUnicodeString,
                    _In_reads_bytes_(BytesInString) PCCH String,
                    _In_ ULONG BytesInString);

                USHORT AnsiCP, OemCP, wCodePage, mbChar;

                /* Check the current codepage and select a conversion function.
                 * NOTE: Windows WIN32K invokes the ClientCharToWchar
                 * USER32 callback to perform the conversion. */
                RtlGetDefaultCodePage(&AnsiCP, &OemCP);
                if (gAltNumPadState == ALTNUM_OEM)
                {
                    // TODO: Handle console where we do not know its active
                    // OEM codepage. In this case we need to directly send
                    // the raw OEM numpad value, OR'ed with ALTNUMPAD_BIT.
                    // For more details, see:
                    // https://github.com/microsoft/terminal/blob/e20e1f7bf92b61580baea69483a74a7f4578a586/src/host/stream.cpp#L170

                    /* Use the current OEM codepage -> Unicode function */
                    wCodePage = OemCP;
                    pRtlCPToUnicodeN = RtlOemToUnicodeN;
                }
                else // if ((gAltNumPadState == ALTNUM_ACP) ||
                     //     (gAltNumPadState == ALTNUM_HEX_ACP))
                {
                    /* Use the current ANSI codepage (ACP) MultiByte -> Unicode function */
                    wCodePage = AnsiCP;
                    pRtlCPToUnicodeN = RtlMultiByteToUnicodeN;
                }

                /* For CJK codepages, keep the input value on 2 bytes,
                 * otherwise truncate it to 1 byte for legacy behaviour. */
                if (IsCJKCodePage(wCodePage))
                {
                    mbChar = (USHORT)(gAltNumPadValue & 0xFFFF);
                }
                else
                {
                    /*
                     * NOTE: the input value is considered modulo 256 as it is
                     * stored in a 1-byte CHAR. Other input systems that hook and
                     * re-implement the Alt+Numpad system (e.g. RichEdit, ...)
                     * store instead the value in a 2-byte WORD, i.e. consider
                     * the value modulo 65536.
                     * See: https://devblogs.microsoft.com/oldnewthing/20240702-00/?p=109951
                     */
                    mbChar = (USHORT)(gAltNumPadValue & 0xFF);
                }

                Status = pRtlCPToUnicodeN(&wchUnicodeChar,
                                          sizeof(wchUnicodeChar),
                                          NULL,
                                          (PCCH)&mbChar,
                                          sizeof(mbChar));
            }

            /* Post the Unicode character to the focused message queue if conversion succeeded */
            if (NT_SUCCESS(Status))
            {
                MSG msgChar;
                msgChar.hwnd = pFocusQueue->spwndFocus ? UserHMGetHandle(pFocusQueue->spwndFocus) : NULL;
                msgChar.message = WM_CHAR;
                msgChar.wParam = wchUnicodeChar;
                msgChar.lParam = 1;
                msgChar.time = dwTime;
                msgChar.pt = gpsi->ptCursor;

                MsqPostMessage(pFocusQueue->ptiKeyboard, &msgChar, FALSE, QS_KEY, 0, 0);
            }
        }

        /* Reset the Alt+Numpad state */
        gAltNumPadState = ALTNUM_INACTIVE;
        gAltNumPadValue = 0;
    }

    return FALSE; /* More key processing has to be done */
}

static BOOL
IntIsKeyDownForQueue(PUSER_MESSAGE_QUEUE MessageQueue, WORD wSimpleVk)
{
    PLIST_ENTRY ListEntry;
    PUSER_MESSAGE Message;
    BOOL bDown = IS_KEY_DOWN(MessageQueue->afKeyState, wSimpleVk);

    for (ListEntry = MessageQueue->HardwareMessagesListHead.Flink;
         ListEntry != &MessageQueue->HardwareMessagesListHead;
         ListEntry = ListEntry->Flink)
    {
        Message = CONTAINING_RECORD(ListEntry, USER_MESSAGE, ListEntry);
        switch (Message->Msg.message)
        {
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
            case WM_KEYUP:
            case WM_SYSKEYUP:
                if (IntSimplifyVk((WORD)(Message->Msg.wParam & 0xFF)) == wSimpleVk)
                    bDown = (Message->Msg.message == WM_KEYDOWN || Message->Msg.message == WM_SYSKEYDOWN);
                break;
        }
    }

    return bDown;
}

/*
 * UserSendKeyboardInput
 *
 * Process keyboard input from input devices and SendInput API
 */
static BOOL
IntProcessKeyEvent(
    _In_ WORD wVk,
    _In_ WORD wScanCode,
    _In_ DWORD dwFlags,
    _In_ BOOL bInjected,
    _In_ DWORD dwTime,
    _In_ DWORD dwExtraInfo,
    _In_ BOOL bModeEnds)
{
    WORD wSimpleVk, wFixedVk, wVk2;
    PUSER_MESSAGE_QUEUE pFocusQueue;
    PTHREADINFO pti;
    BOOL bExt = (dwFlags & KEYEVENTF_EXTENDEDKEY) ? TRUE : FALSE;
    BOOL bIsDown = (dwFlags & KEYEVENTF_KEYUP) ? FALSE : TRUE;
    BOOL bPacket = ((dwFlags & KEYEVENTF_UNICODE) && wVk == VK_PACKET) ? TRUE : FALSE;
    BOOL bWasSimpleDown = FALSE, bPostMsg = TRUE, bIsSimpleDown, bStateOnly, bSecure, bSwallowed;
    UINT fSecureModifiers;
    MSG Msg;
    static BOOL bMenuDownRecently = FALSE;
    BOOL bLangToggled = FALSE;

    if (gpdeskInputDesktop && gpdeskInputDesktop->pDeskInfo)
        gpdeskInputDesktop->pDeskInfo->LastInputWasMouse = FALSE;

    /* Get virtual key without shifts (VK_(L|R)* -> VK_*) */
    wSimpleVk = IntSimplifyVk(wVk);

    /* Handle Alt+Numpad character composition */
    if (IntHandleAltNumpad(wSimpleVk, bIsDown, dwTime))
        return TRUE;

    bWasSimpleDown = IS_KEY_DOWN(gafAsyncKeyState, wSimpleVk);

    /* Update key without shifts */
    wVk2 = IntFixVk(wSimpleVk, !bExt);
    bIsSimpleDown = bIsDown || IS_KEY_DOWN(gafAsyncKeyState, wVk2);
    bStateOnly = (!bIsDown && bIsSimpleDown && wVk2 != wSimpleVk);

    SET_KEY_DOWN(gafRawKeyState, IntFixVk(wSimpleVk, bExt), bIsDown);
    SET_KEY_DOWN(gafRawKeyState, wSimpleVk, bIsDown || IS_KEY_DOWN(gafRawKeyState, wVk2));

    if (!bInjected)
    {
        if (bIsDown)
            gfsSecureModifiers |= UserModifierFromVk(wSimpleVk);
        else
            gfsSecureModifiers &= ~UserModifierFromVk(wSimpleVk);
    }
    fSecureModifiers = gfsSecureModifiers;

    /* Call WH_KEYBOARD_LL hook */
    bSwallowed = co_CallLowLevelKeyboardHook((wVk == VK_SHIFT || wVk == VK_CONTROL || wVk == VK_MENU) ? IntFixVk(wVk, wVk != VK_SHIFT && bExt) : wVk,
                                             wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo, wSimpleVk, bIsSimpleDown) != 0;
    bSecure = !bInjected && UserIsSecureHotKey(fSecureModifiers, wSimpleVk);
    if (bSwallowed && !bSecure)
    {
        ERR("Kbd msg dropped by WH_KEYBOARD_LL hook\n");
        return TRUE;
    }

    if (bIsDown)
    {
        /* Update keyboard LEDs */
        IntKeyboardUpdateLeds(wSimpleVk,
                              wScanCode);
    }

    UpdateAsyncKeyState(wSimpleVk, bIsSimpleDown);

    /* Check if this is a hotkey */
    if (co_UserProcessHotKeys(wSimpleVk, bIsDown, bIsDown && bWasSimpleDown,
                             bSecure ? fSecureModifiers : UserGetModifiers(gafAsyncKeyState))) //// Check if this is correct, refer to hotkey sequence message tests.
    {
        TRACE("HotKey Processed\n");
        bPostMsg = FALSE;
    }

    wFixedVk = IntFixVk(wSimpleVk, bExt); /* LSHIFT + EXT = RSHIFT */
    if (wSimpleVk == VK_SHIFT) /* shift can't be extended */
        bExt = FALSE;

    /* If we have a focus queue, post a keyboard message */
    pFocusQueue = IntGetFocusMessageQueue();
    TRACE("ProcessKeyEvent Q 0x%p Active pWnd 0x%p Focus pWnd 0x%p\n",
          pFocusQueue,
          (pFocusQueue ? pFocusQueue->spwndActive : NULL),
          (pFocusQueue ? pFocusQueue->spwndFocus : NULL));

    /* If it is F10 or ALT is down and CTRL is up, it's a system key */
    if ( wVk == VK_F10 ||
        (wSimpleVk == VK_MENU && bMenuDownRecently) ||
        (IS_KEY_DOWN(gafAsyncKeyState, VK_MENU) &&
        !IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL)) ||
         // See MSDN WM_SYSKEYDOWN/UP fixes last wine Win test_keyboard_input.
        (pFocusQueue && !pFocusQueue->spwndFocus && pFocusQueue->spwndActive) )
    {
        bMenuDownRecently = FALSE; // reset
        if (bIsDown)
        {
            Msg.message = WM_SYSKEYDOWN;
            if (wSimpleVk == VK_MENU)
            {
                // Note: If only LALT is pressed WM_SYSKEYUP is generated instead of WM_KEYUP
                bMenuDownRecently = TRUE;
            }
        }
        else
            Msg.message = WM_SYSKEYUP;
    }
    else
    {
        if (bIsDown)
            Msg.message = WM_KEYDOWN;
        else
            Msg.message = WM_KEYUP;
    }

    if (!(dwFlags & KEYEVENTF_UNICODE))
        RawInputProcessKeyboard(wScanCode, wSimpleVk, dwFlags, Msg.message, dwExtraInfo, bInjected, dwTime);

    /* Update async state of not simplified vk here.
       See user32_apitest:GetKeyState */
    UpdateAsyncKeyState(wFixedVk, bIsDown);
    if (bModeEnds)
        SET_KEY_LOCKED(gafAsyncKeyState, wFixedVk, FALSE);

    /* Alt-Tab/Esc Check. Use FocusQueue or RIT Queue */
    if (bIsSimpleDown && !bWasSimpleDown &&
        IS_KEY_DOWN(gafAsyncKeyState, VK_MENU) &&
        !IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL) &&
        (wVk == VK_ESCAPE || wVk == VK_TAB))
    {
       TRACE("Alt-Tab/Esc Pressed wParam %x\n",wVk);
    }

    /* Another key pressed while the toggle combination is held makes it a different shortcut */
    if (bIsDown && wSimpleVk != VK_SHIFT)
    {
        if (wSimpleVk != (gdwLanguageToggleKey == 1 ? VK_MENU : VK_CONTROL))
            gLanguageToggleKeyState = 0;
        if (wSimpleVk != (gdwLayoutToggleKey == 1 ? VK_MENU : VK_CONTROL))
            gLayoutToggleKeyState = 0;
    }

    /*
     * Check Language/Layout Toggle by [Left Alt]+Shift or Ctrl+Shift.
     * @see https://learn.microsoft.com/en-us/previous-versions/windows/it-pro/windows-2000-server/cc976564%28v=technet.10%29
     */
    if (gdwLanguageToggleKey == 1 || gdwLanguageToggleKey == 2)
    {
        if (wSimpleVk == VK_SHIFT) /* Shift key is pressed or released */
        {
            UINT targetKey = ((gdwLanguageToggleKey == 1) ? VK_LMENU : VK_CONTROL);
            if (IS_KEY_DOWN(gafAsyncKeyState, targetKey))
                bLangToggled = IntCheckLanguageToggle(pFocusQueue, bIsDown, wVk, &gLanguageToggleKeyState);
        }
        else if ((wSimpleVk == VK_MENU && gdwLanguageToggleKey == 1) ||
                 (wSimpleVk == VK_CONTROL && gdwLanguageToggleKey == 2))
        {
            if (IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
                bLangToggled = IntCheckLanguageToggle(pFocusQueue, bIsDown, 0, &gLanguageToggleKeyState);
        }
    }
    if (!bLangToggled && (gdwLayoutToggleKey == 1 || gdwLayoutToggleKey == 2))
    {
        if (wSimpleVk == VK_SHIFT) /* Shift key is pressed or released */
        {
            UINT targetKey = ((gdwLayoutToggleKey == 1) ? VK_LMENU : VK_CONTROL);
            if (IS_KEY_DOWN(gafAsyncKeyState, targetKey))
                IntCheckLanguageToggle(pFocusQueue, bIsDown, wVk, &gLayoutToggleKeyState);
        }
        else if ((wSimpleVk == VK_MENU && gdwLayoutToggleKey == 1) ||
                 (wSimpleVk == VK_CONTROL && gdwLayoutToggleKey == 2))
        {
            if (IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
                IntCheckLanguageToggle(pFocusQueue, bIsDown, 0, &gLayoutToggleKeyState);
        }
    }

    if (bIsDown && wVk == VK_SNAPSHOT)
    {
        if (pFocusQueue &&
            IS_KEY_DOWN(gafAsyncKeyState, VK_MENU) &&
            !IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
        {
            // Snap from Active Window, Focus can be null.
            SnapWindow(pFocusQueue->spwndActive ? UserHMGetHandle(pFocusQueue->spwndActive) : NULL);
        }
        else
            SnapWindow(NULL); // Snap Desktop.
    }
    else if (pFocusQueue && bPostMsg)
    {
        PWND Wnd = pFocusQueue->spwndFocus; // SysInit.....

        pti = pFocusQueue->ptiKeyboard;

        if (!Wnd && pFocusQueue->spwndActive) // SysInit.....
        {
           // Going with Active. WM_SYSKEYXXX last wine Win test_keyboard_input.
           Wnd = pFocusQueue->spwndActive;
        }
        if (Wnd) pti = Wnd->head.pti;

        /* Init message */
        Msg.hwnd = Wnd ? UserHMGetHandle(Wnd) : NULL;
        if (bPacket)
        {
            Msg.wParam = MAKEWPARAM(VK_PACKET, wScanCode);
            Msg.lParam = MAKELPARAM(1, 0);
        }
        else
        {
            Msg.wParam = wFixedVk & 0xFF; /* Note: It's simplified by msg queue */
            Msg.lParam = MAKELPARAM(1, wScanCode);
        }
        Msg.time = dwTime;
        Msg.pt = gpsi->ptCursor;

        if ( Msg.message == WM_KEYDOWN || Msg.message == WM_SYSKEYDOWN )
        {
           if ( (Msg.wParam == VK_SHIFT ||
                 Msg.wParam == VK_CONTROL ||
                 Msg.wParam == VK_MENU ) &&
               !IS_KEY_DOWN(gafAsyncKeyState, Msg.wParam))
           {
              ERR("Set last input\n");
              //ptiLastInput = pti;
           }
        }

        /* If it is VK_PACKET, high word of wParam is used for wchar */
        if (bExt && !bPacket)
            Msg.lParam |= KF_EXTENDED << 16;
        if (IS_KEY_DOWN(gafAsyncKeyState, VK_MENU))
            Msg.lParam |= KF_ALTDOWN << 16;
        if (IntIsKeyDownForQueue(pti->MessageQueue, wSimpleVk))
            Msg.lParam |= KF_REPEAT << 16;
        if (!bIsDown)
            Msg.lParam |= (ULONG)KF_UP << 16;
        /* FIXME: Set KF_DLGMODE and KF_MENUMODE when needed */
        if (pFocusQueue->QF_flags & QF_DIALOGACTIVE)
            Msg.lParam |= KF_DLGMODE << 16;
        if (pFocusQueue->MenuOwner) // pti->pMenuState->fMenuStarted
            Msg.lParam |= KF_MENUMODE << 16;

        // Post mouse move before posting key buttons, to keep it syned.
        if (pFocusQueue->QF_flags & QF_MOUSEMOVED)
        {
           IntCoalesceMouseMove(pti);
        }

        /* Post a keyboard message */
        TRACE("Posting keyboard msg %u wParam 0x%x lParam 0x%x\n", Msg.message, Msg.wParam, Msg.lParam);
        if (!Wnd) TRACE("Posting keyboard msg to the focus thread without a window\n");
        if (bStateOnly)
        {
            SET_KEY_DOWN(pti->MessageQueue->afKeyState, wFixedVk & 0xFF, FALSE);
        }
        else if (!RawInputIsNoLegacy(pti->ppi, RIM_TYPEKEYBOARD))
        {
            INPUT_MESSAGE_SOURCE KbdSource = { IMDT_KEYBOARD, bInjected ? IMO_INJECTED : IMO_HARDWARE };
            MsqPostMessageEx(pti, &Msg, TRUE, QS_KEY, bModeEnds ? POSTEVENT_MODEENDS : 0, dwExtraInfo, &KbdSource);
            if (bIsDown)
                IntSetLastInputProcess(pti->ppi);
        }
    }
    return TRUE;
}

BOOL NTAPI
ProcessKeyEvent(WORD wVk, WORD wScanCode, DWORD dwFlags, BOOL bInjected, DWORD dwTime, DWORD dwExtraInfo)
{
    return IntProcessKeyEvent(wVk, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo, FALSE);
}

static BOOL
IntToggleInputMode(
    _In_ WORD wVkOn,
    _In_ WORD wVkOff,
    _In_ WORD wScanCode,
    _In_ DWORD dwFlags,
    _In_ BOOL bInjected,
    _In_ DWORD dwTime,
    _In_ DWORD dwExtraInfo)
{
    BOOL bOn = IS_KEY_LOCKED(gafAsyncKeyState, wVkOn) && !IS_KEY_LOCKED(gafAsyncKeyState, wVkOff);

    if (dwFlags & KEYEVENTF_KEYUP)
        return TRUE;

    IntProcessKeyEvent(bOn ? wVkOn : wVkOff, wScanCode, dwFlags | KEYEVENTF_KEYUP,
                       bInjected, dwTime, dwExtraInfo, TRUE);
    return ProcessKeyEvent(bOn ? wVkOff : wVkOn, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);
}

static BOOL
IntSelectInputMode(
    _In_ WORD wVk,
    _In_ WORD wScanCode,
    _In_ DWORD dwFlags,
    _In_ BOOL bInjected,
    _In_ DWORD dwTime,
    _In_ DWORD dwExtraInfo)
{
    WORD wVkOld = VK_DBE_ALPHANUMERIC;

    if (dwFlags & KEYEVENTF_KEYUP)
        return TRUE;

    if (!IS_KEY_LOCKED(gafAsyncKeyState, wVk))
    {
        if (!IS_KEY_LOCKED(gafAsyncKeyState, VK_DBE_ALPHANUMERIC))
        {
            if (IS_KEY_LOCKED(gafAsyncKeyState, VK_DBE_HIRAGANA))
                wVkOld = VK_DBE_HIRAGANA;
            else if (IS_KEY_LOCKED(gafAsyncKeyState, VK_DBE_KATAKANA))
                wVkOld = VK_DBE_KATAKANA;
        }
        IntProcessKeyEvent(wVkOld, wScanCode, dwFlags | KEYEVENTF_KEYUP,
                           bInjected, dwTime, dwExtraInfo, TRUE);
    }
    return ProcessKeyEvent(wVk, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);
}

static VK_FPARAM
IntGetNlsFunction(
    _Inout_ PKBDFILE pkf,
    _In_ const VK_F *pVkToF,
    _In_ BOOL bIsDown)
{
    PULONG pfAlternate = &pkf->afNlsAlternate[pVkToF->Vk / 32];
    ULONG fMask = 1UL << (pVkToF->Vk % 32);
    UINT iModifiers = 0;
    BOOL bAlternate;

    if (IS_KEY_DOWN(gafAsyncKeyState, VK_SHIFT))
        iModifiers |= KBDSHIFT;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_CONTROL))
        iModifiers |= KBDCTRL;
    if (IS_KEY_DOWN(gafAsyncKeyState, VK_MENU))
        iModifiers |= KBDALT;

    if (pVkToF->NLSFEProcType == KBDNLS_TYPE_TOGGLE && bIsDown && (pVkToF->NLSFEProcSwitch & (1 << iModifiers)))
        *pfAlternate |= fMask;

    bAlternate = (*pfAlternate & fMask) != 0;
    if (!bIsDown)
        *pfAlternate &= ~fMask;

    return bAlternate ? pVkToF->NLSFEProcAlt[iModifiers] : pVkToF->NLSFEProc[iModifiers];
}

static BOOL
IntProcessNlsKeyEvent(
    _Inout_ PKBDFILE pkf,
    _In_ WORD wVk,
    _In_ WORD wScanCode,
    _In_ DWORD dwFlags,
    _In_ BOOL bInjected,
    _In_ DWORD dwTime,
    _In_ DWORD dwExtraInfo)
{
    PKBDNLSTABLES pKbdNlsTbl = pkf->pKbdNlsTbl;
    VK_FPARAM Function = { KBDNLS_SEND_BASE_VK, 0 };
    UINT i;

    if (pKbdNlsTbl && !(dwFlags & KEYEVENTF_UNICODE))
    {
        for (i = 0; i < pKbdNlsTbl->NumOfVkToF; ++i)
        {
            if (pKbdNlsTbl->pVkToF[i].Vk == wVk)
            {
                Function = IntGetNlsFunction(pkf, &pKbdNlsTbl->pVkToF[i], !(dwFlags & KEYEVENTF_KEYUP));
                break;
            }
        }
    }

    switch (Function.NLSFEProcIndex)
    {
        case KBDNLS_NULL:
        case KBDNLS_NOEVENT:
            return TRUE;

        case KBDNLS_SEND_PARAM_VK:
            wVk = (WORD)Function.NLSFEProcParam;
            break;

        case KBDNLS_KANALOCK:
            wVk = VK_KANA;
            break;

        case KBDNLS_ALPHANUM:
            return IntSelectInputMode(VK_DBE_ALPHANUMERIC, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);

        case KBDNLS_HIRAGANA:
            return IntSelectInputMode(VK_DBE_HIRAGANA, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);

        case KBDNLS_KATAKANA:
            return IntSelectInputMode(VK_DBE_KATAKANA, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);

        case KBDNLS_SBCSDBCS:
            return IntToggleInputMode(VK_DBE_DBCSCHAR, VK_DBE_SBCSCHAR, wScanCode, dwFlags,
                                      bInjected, dwTime, dwExtraInfo);

        case KBDNLS_ROMAN:
            return IntToggleInputMode(VK_DBE_ROMAN, VK_DBE_NOROMAN, wScanCode, dwFlags,
                                      bInjected, dwTime, dwExtraInfo);

        case KBDNLS_CODEINPUT:
            return IntToggleInputMode(VK_DBE_CODEINPUT, VK_DBE_NOCODEINPUT, wScanCode, dwFlags,
                                      bInjected, dwTime, dwExtraInfo);

        default:
            break;
    }

    return ProcessKeyEvent(wVk, wScanCode, dwFlags, bInjected, dwTime, dwExtraInfo);
}

BOOL NTAPI
UserSendKeyboardInput(KEYBDINPUT *pKbdInput, BOOL bInjected)
{
    WORD wScanCode, wVk;
    DWORD dwFlags;
    PKL pKl = NULL;
    PKBDTABLES pKbdTbl;
    PUSER_MESSAGE_QUEUE pFocusQueue;
    DWORD dwTime;
    BOOL bExt = (pKbdInput->dwFlags & KEYEVENTF_EXTENDEDKEY) ? TRUE : FALSE;

    gppiInputProvider = ((PTHREADINFO)PsGetCurrentThreadWin32Thread())->ppi;

    /* Find the target thread whose locale is in effect */
    pFocusQueue = IntGetFocusMessageQueue();

    if (pFocusQueue && pFocusQueue->ptiKeyboard)
    {
        pKl = pFocusQueue->ptiKeyboard->KeyboardLayout;
    }

    if (!pKl)
        pKl = W32kGetDefaultKeyLayout();
    if (!pKl)
    {
        ERR("No keyboard layout!\n");
        return FALSE;
    }

    pKbdTbl = pKl->spkf->pKbdTbl;

    /* Note: wScan field is always used */
    wScanCode = pKbdInput->wScan;
    dwFlags = pKbdInput->dwFlags;

    if ((dwFlags & KEYEVENTF_UNICODE) && pKbdInput->wVk != 0)
    {
        wScanCode &= 0xFF;
        wVk = pKbdInput->wVk & 0xFF;
    }
    else if (dwFlags & KEYEVENTF_UNICODE)
    {
        /* Generate WM_KEYDOWN msg with wParam == VK_PACKET and
           high order word of lParam == pKbdInput->wScan */
        wVk = VK_PACKET;
    }
    else
    {
        wScanCode &= 0x7F;
        if (pKbdInput->dwFlags & KEYEVENTF_SCANCODE)
        {
            /* Don't ignore invalid scan codes */
            wVk = IntVscToVk(wScanCode | (bExt ? 0xE000 : 0), pKbdTbl);
            if (!wVk) /* use 0xFF if vsc is invalid */
                wVk = 0xFF;
            else if ((wVk & KBDNUMPAD) && IS_KEY_LOCKED(gafAsyncKeyState, VK_NUMLOCK))
                wVk = IntTranslateNumpadKey(wVk & 0xFF);
        }
        else
        {
            wVk = pKbdInput->wVk;
        }

        if (bInjected && (wVk & 0xFF) == VK_RSHIFT)
            dwFlags |= KEYEVENTF_EXTENDEDKEY;

        /* Remove all virtual key flags (KBDEXT, KBDMULTIVK, KBDSPECIAL, KBDNUMPAD) */
        wVk &= 0xFF;
    }

    /* If time is given, use it */
    if (pKbdInput->time)
        dwTime = pKbdInput->time;
    else
    {
        dwTime = EngGetTickCount32();
    }

    if (wVk == VK_RMENU && (pKbdTbl->fLocaleFlags & KLLF_ALTGR))
    {
        /* For AltGr keyboards RALT generates CTRL events */
        ProcessKeyEvent(VK_LCONTROL, 0, pKbdInput->dwFlags & KEYEVENTF_KEYUP, bInjected, dwTime, 0);
    }

    /* Finally process this key */
    return IntProcessNlsKeyEvent(pKl->spkf, wVk, wScanCode, dwFlags,
                                 bInjected, dwTime, pKbdInput->dwExtraInfo);
}

/*
 * UserProcessKeyboardInput
 *
 * Process raw keyboard input data
 */
VOID NTAPI
UserProcessKeyboardInput(
    PKEYBOARD_INPUT_DATA pKbdInputData)
{
    WORD wScanCode, wVk;
    PKL pKl = NULL;
    PKBDTABLES pKbdTbl;
    PUSER_MESSAGE_QUEUE pFocusQueue;

    if (pKbdInputData->Flags & KEY_TERMSRV_VKPACKET)
    {
        KEYBDINPUT KbdInput;

        KbdInput.wVk = 0;
        KbdInput.wScan = pKbdInputData->MakeCode;
        KbdInput.dwFlags = KEYEVENTF_UNICODE;
        if (pKbdInputData->Flags & KEY_BREAK)
            KbdInput.dwFlags |= KEYEVENTF_KEYUP;
        KbdInput.time = 0;
        KbdInput.dwExtraInfo = pKbdInputData->ExtraInformation;
        UserAccessKeyboardInput(&KbdInput);
        return;
    }

    /* Calculate scan code with prefix */
    wScanCode = pKbdInputData->MakeCode & 0x7F;
    if (pKbdInputData->Flags & KEY_E0)
        wScanCode |= 0xE000;
    if (pKbdInputData->Flags & KEY_E1)
        wScanCode |= 0xE100;

    /* Find the target thread whose locale is in effect */
    pFocusQueue = IntGetFocusMessageQueue();

    if (pFocusQueue && pFocusQueue->ptiKeyboard)
    {
        pKl = pFocusQueue->ptiKeyboard->KeyboardLayout;
    }

    if (!pKl)
        pKl = W32kGetDefaultKeyLayout();
    if (!pKl)
        return;

    pKbdTbl = pKl->spkf->pKbdTbl;

    /* Convert scan code to virtual key.
       Note: We could call UserSendKeyboardInput using scan code,
             but it wouldn't interpret E1 key(s) properly */
    wVk = IntVscToVk(wScanCode, pKbdTbl);
    TRACE("UserProcessKeyboardInput: %x (break: %u) -> %x\n",
          wScanCode, (pKbdInputData->Flags & KEY_BREAK) ? 1u : 0, wVk);

    if (wVk)
    {
        KEYBDINPUT KbdInput;

        /* Support numlock */
        if ((wVk & KBDNUMPAD) && IS_KEY_LOCKED(gafAsyncKeyState, VK_NUMLOCK))
        {
            wVk = IntTranslateNumpadKey(wVk & 0xFF);
        }

        /* Send keyboard input */
        KbdInput.wVk = wVk & 0xFF;
        KbdInput.wScan = wScanCode & 0x7F;
        KbdInput.dwFlags = 0;
        if (pKbdInputData->Flags & KEY_BREAK)
            KbdInput.dwFlags |= KEYEVENTF_KEYUP;

        if (wVk & KBDEXT)
            KbdInput.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        //
        // Based on wine input:test_Input_blackbox this is okay. It seems the
        // bit did not get set and more research is needed. Now the right
        // shift works.
        //
        if (wVk == VK_RSHIFT)
            KbdInput.dwFlags |= KEYEVENTF_EXTENDEDKEY;

        KbdInput.time = 0;
        KbdInput.dwExtraInfo = pKbdInputData->ExtraInformation;
        UserAccessKeyboardInput(&KbdInput);

        /* E1 keys don't have break code */
        if (pKbdInputData->Flags & KEY_E1)
        {
            /* Send key up event */
            KbdInput.dwFlags |= KEYEVENTF_KEYUP;
            UserAccessKeyboardInput(&KbdInput);
        }
    }
}

/*
 * IntTranslateKbdMessage
 *
 * Addes WM_(SYS)CHAR messages to message queue if message
 * describes key which produce character.
 */
BOOL FASTCALL
IntTranslateKbdMessage(LPMSG lpMsg,
                       UINT flags)
{
    PTHREADINFO pti;
    INT cch = 0, i;
    WCHAR wch[3] = { 0 };
    MSG NewMsg = { 0 };
    PKBDTABLES pKbdTbl;
    BOOL bResult = FALSE;

    switch(lpMsg->message)
    {
       case WM_KEYDOWN:
       case WM_KEYUP:
       case WM_SYSKEYDOWN:
       case WM_SYSKEYUP:
          break;
       default:
          return FALSE;
    }

    pti = PsGetCurrentThreadWin32Thread();

    if (!pti->KeyboardLayout)
    {
        PKL pDefKL = W32kGetDefaultKeyLayout();
        UserAssignmentLock((PVOID*)&(pti->KeyboardLayout), pDefKL);
        if (pDefKL)
        {
            pti->pClientInfo->hKL = pDefKL->hkl;
            pKbdTbl = pDefKL->spkf->pKbdTbl;
        }
        else
        {
            pti->pClientInfo->hKL = NULL;
            pKbdTbl = NULL;
        }
    }
    else
       pKbdTbl = pti->KeyboardLayout->spkf->pKbdTbl;
    if (!pKbdTbl)
        return FALSE;

    if (lpMsg->message != WM_KEYDOWN && lpMsg->message != WM_SYSKEYDOWN)
        return FALSE;

    /* Init pt, hwnd and time msg fields */
    NewMsg.pt = gpsi->ptCursor;
    NewMsg.hwnd = lpMsg->hwnd;
    NewMsg.time = EngGetTickCount32();

    TRACE("Enter IntTranslateKbdMessage msg %s, vk %x\n",
        lpMsg->message == WM_SYSKEYDOWN ? "WM_SYSKEYDOWN" : "WM_KEYDOWN", lpMsg->wParam);

    if (lpMsg->wParam == VK_PACKET)
    {
        if (!pti->wchInjected)
            return FALSE;

        NewMsg.message = (lpMsg->message == WM_KEYDOWN) ? WM_CHAR : WM_SYSCHAR;
        NewMsg.wParam = pti->wchInjected;
        NewMsg.lParam = lpMsg->lParam;
        MsqPostMessage(pti, &NewMsg, FALSE, QS_KEY, 0, 0);
        return TRUE;
    }

    cch = IntToUnicodeEx(lpMsg->wParam,
                         HIWORD(lpMsg->lParam) & 0xFF,
                         pti->MessageQueue->afKeyState,
                         wch,
                         sizeof(wch) / sizeof(wch[0]),
                         0,
                         pKbdTbl);

    if (cch)
    {
        if (cch > 0) /* Normal characters */
            NewMsg.message = (lpMsg->message == WM_KEYDOWN) ? WM_CHAR : WM_SYSCHAR;
        else /* Dead character */
        {
            cch = -cch;
            NewMsg.message =
                (lpMsg->message == WM_KEYDOWN) ? WM_DEADCHAR : WM_SYSDEADCHAR;
        }
        NewMsg.lParam = lpMsg->lParam;

        /* Send all characters */
        for (i = 0; i < cch; ++i)
        {
            TRACE("Msg: %x '%lc' (%04x) %08x\n", NewMsg.message, wch[i], wch[i], NewMsg.lParam);
            NewMsg.wParam = wch[i];
            MsqPostMessage(pti, &NewMsg, FALSE, QS_KEY, 0, 0);
        }
        bResult = TRUE;
    }

    TRACE("Leave IntTranslateKbdMessage ret %d, cch %d, msg %x, wch %x\n",
        bResult, cch, NewMsg.message, NewMsg.wParam);
    return bResult;
}

/*
 * Map a virtual key code, or virtual scan code, to a scan code, key code,
 * or unshifted unicode character.
 *
 * Code: See Below
 * Type:
 * 0 -- Code is a virtual key code that is converted into a virtual scan code
 *      that does not distinguish between left and right shift keys.
 * 1 -- Code is a virtual scan code that is converted into a virtual key code
 *      that does not distinguish between left and right shift keys.
 * 2 -- Code is a virtual key code that is converted into an unshifted unicode
 *      character.
 * 3 -- Code is a virtual scan code that is converted into a virtual key code
 *      that distinguishes left and right shift keys.
 * KeyLayout: Keyboard layout handle
 *
 * @implemented
 */
static UINT
IntMapVirtualKeyEx(UINT uCode, UINT Type, PKBDTABLES pKbdTbl)
{
    UINT uRet = 0;

    switch (Type)
    {
        case MAPVK_VK_TO_VSC:
            uCode = IntFixVk(uCode, FALSE);
            uRet = IntVkToVsc(uCode, pKbdTbl) & 0xFF;
            break;

        case MAPVK_VSC_TO_VK:
            uRet = IntVscToVk(uCode, pKbdTbl) & 0xFF;
            uRet = IntSimplifyVk(uRet);
            break;

        case MAPVK_VK_TO_CHAR:
            uRet = IntMapVkToChar(uCode, pKbdTbl);
        break;

        case MAPVK_VSC_TO_VK_EX:
            uRet = IntVscToVk(uCode, pKbdTbl) & 0xFF;
            break;

        case MAPVK_VK_TO_VSC_EX:
            uRet = IntVkToVsc(uCode, pKbdTbl);
            break;

        default:
            EngSetLastError(ERROR_INVALID_PARAMETER);
            ERR("Wrong type value: %u\n", Type);
    }

    return uRet;
}

/*
 * NtUserMapVirtualKeyEx
 *
 * Map a virtual key code, or virtual scan code, to a scan code, key code,
 * or unshifted unicode character. See IntMapVirtualKeyEx.
 */
UINT
APIENTRY
NtUserMapVirtualKeyEx(UINT uCode, UINT uType, DWORD keyboardId, HKL dwhkl)
{
    PKBDTABLES pKbdTbl = NULL;
    UINT ret = 0;

    TRACE("Enter NtUserMapVirtualKeyEx\n");
    UserEnterShared();

    if (!dwhkl)
    {
        PTHREADINFO pti;

        pti = PsGetCurrentThreadWin32Thread();
        if (pti && pti->KeyboardLayout)
            pKbdTbl = pti->KeyboardLayout->spkf->pKbdTbl;
    }
    else
    {
        PKL pKl;

        pKl = UserHklToTranslationKbl(dwhkl);
        if (pKl)
            pKbdTbl = pKl->spkf->pKbdTbl;
    }

    if (pKbdTbl)
        ret = IntMapVirtualKeyEx(uCode, uType, pKbdTbl);

    UserLeave();
    TRACE("Leave NtUserMapVirtualKeyEx, ret=%u\n", ret);
    return ret;
}

/*
 * NtUserToUnicodeEx
 *
 * Translates virtual key to characters
 */
int
APIENTRY
NtUserToUnicodeEx(
    UINT wVirtKey,
    UINT wScanCode,
    PBYTE pKeyStateUnsafe,
    LPWSTR pwszBuffUnsafe,
    INT cchBuff,
    UINT wFlags,
    HKL dwhkl)
{
    PTHREADINFO pti;
    BYTE afKeyState[256 * 2 / 8] = {0};
    PWCHAR pwszBuff = NULL;
    INT i, iRet = 0;
    PKL pKl = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    TRACE("Enter NtUserSetKeyboardState\n");

    /* Return 0 if SC_KEY_UP bit is set */
    if (wScanCode & SC_KEY_UP || wVirtKey >= 0x100)
    {
        ERR("Invalid parameter\n");
        return 0;
    }

    _SEH2_TRY
    {
        /* Probe and copy key state to smaller bitmap */
        ProbeForRead(pKeyStateUnsafe, 256 * sizeof(BYTE), 1);
        for (i = 0; i < 256; ++i)
        {
            if (pKeyStateUnsafe[i] & KS_DOWN_BIT)
                SET_KEY_DOWN(afKeyState, i, TRUE);
            if (pKeyStateUnsafe[i] & KS_LOCK_BIT)
                SET_KEY_LOCKED(afKeyState, i, TRUE);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ERR("Cannot copy key state\n");
        SetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return 0);
    }
    _SEH2_END;

    pwszBuff = ExAllocatePoolWithTag(NonPagedPool, sizeof(WCHAR) * cchBuff, TAG_STRING);
    if (!pwszBuff)
    {
        ERR("ExAllocatePoolWithTag(%u) failed\n", sizeof(WCHAR) * cchBuff);
        return 0;
    }
    RtlZeroMemory(pwszBuff, sizeof(WCHAR) * cchBuff);

    UserEnterShared();
    BOOLEAN bDom1 = UserDomainLockExclusive(DLT_ASYNCKEYSTATE);

    if (dwhkl)
        pKl = UserHklToTranslationKbl(dwhkl);

    if (!pKl)
    {
        pti = PsGetCurrentThreadWin32Thread();
        pKl = pti->KeyboardLayout;
    }

    if (pKl)
    {
        iRet = IntToUnicodeEx(wVirtKey,
                            wScanCode,
                            afKeyState,
                            pwszBuff,
                            cchBuff,
                            wFlags,
                            pKl->spkf->pKbdTbl);

        if (iRet)
        {
            Status = MmCopyToCaller(pwszBuffUnsafe, pwszBuff, cchBuff * sizeof(WCHAR));
        }
    }
    else
    {
        ERR("No keyboard layout ?!\n");
        Status = STATUS_INVALID_HANDLE;
    }

    ExFreePoolWithTag(pwszBuff, TAG_STRING);

    if (!NT_SUCCESS(Status))
    {
        iRet = 0;
        SetLastNtError(Status);
    }

    UserDomainUnlockExclusive(DLT_ASYNCKEYSTATE, bDom1);
    UserLeave();
    TRACE("Leave NtUserSetKeyboardState, ret=%i\n", iRet);
    return iRet;
}

/*
 * NtUserGetKeyNameText
 *
 * Gets key name from keyboard layout
 */
DWORD
APIENTRY
NtUserGetKeyNameText(LONG lParam, LPWSTR lpString, int cchSize)
{
    PTHREADINFO pti;
    DWORD i, dwRet = 0;
    SIZE_T cchKeyName;
    WORD wScanCode = (lParam >> 16) & 0xFF;
    BOOL bExtKey = (HIWORD(lParam) & KF_EXTENDED) ? TRUE : FALSE;
    PKBDTABLES pKbdTbl;
    VSC_LPWSTR *pKeyNames = NULL;
    CONST WCHAR *pKeyName = NULL;
    WCHAR KeyNameBuf[2];

    TRACE("Enter NtUserGetKeyNameText\n");

    UserEnterShared();

    /* Get current keyboard layout */
    pti = PsGetCurrentThreadWin32Thread();
    pKbdTbl = (pti && pti->KeyboardLayout) ? pti->KeyboardLayout->spkf->pKbdTbl : NULL;

    if (!pKbdTbl || cchSize < 1)
    {
        ERR("Invalid parameter\n");
        goto cleanup;
    }

    /* "Do not care" flag */
    if(lParam & LP_DO_NOT_CARE_BIT)
    {
        /* Note: We could do vsc -> vk -> vsc conversion, instead of using
                 hardcoded scan codes, but it's not what Windows does */
        if (wScanCode == SCANCODE_RSHIFT && !bExtKey)
            wScanCode = SCANCODE_LSHIFT;
        else if (wScanCode == SCANCODE_CTRL || wScanCode == SCANCODE_ALT)
            bExtKey = FALSE;
    }

    if (bExtKey)
        pKeyNames = pKbdTbl->pKeyNamesExt;
    else
        pKeyNames = pKbdTbl->pKeyNames;

    for (i = 0; pKeyNames[i].pwsz; i++)
    {
        if (pKeyNames[i].vsc == wScanCode)
        {
            pKeyName = pKeyNames[i].pwsz;
            break;
        }
    }

    if (!pKeyName)
    {
        WORD wVk = IntVscToVk(wScanCode, pKbdTbl);

        if (wVk)
        {
            KeyNameBuf[0] = IntVkToChar(wVk, pKbdTbl);
            KeyNameBuf[1] = 0;
            if (KeyNameBuf[0])
                pKeyName = KeyNameBuf;
        }
    }

    if (pKeyName)
    {
        cchKeyName = wcslen(pKeyName);
        if (cchKeyName > (cchSize - 1UL))
            cchKeyName = cchSize - 1UL; // Don't count '\0'

        _SEH2_TRY
        {
            ProbeForWrite(lpString, (cchKeyName + 1) * sizeof(WCHAR), 1);
            RtlCopyMemory(lpString, pKeyName, cchKeyName * sizeof(WCHAR));
            lpString[cchKeyName] = UNICODE_NULL;
            dwRet = cchKeyName;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            SetLastNtError(_SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
    }

cleanup:
    UserLeave();
    TRACE("Leave NtUserGetKeyNameText, ret=%lu\n", dwRet);
    return dwRet;
}

/*
 * UserGetKeyboardType
 *
 * Returns some keyboard specific information
 */
DWORD FASTCALL
UserGetKeyboardType(
    DWORD dwTypeFlag)
{
    switch (dwTypeFlag)
    {
        case 0:        /* Keyboard type */
            return (DWORD)gKeyboardInfo.KeyboardIdentifier.Type;
        case 1:        /* Keyboard Subtype */
            return (DWORD)gKeyboardInfo.KeyboardIdentifier.Subtype;
        case 2:        /* Number of F-keys */
            return (DWORD)gKeyboardInfo.NumberOfFunctionKeys;
        default:
            ERR("Unknown type!\n");
            return 0;    /* Note: we don't have to set last error here */
    }
}

/*
 * NtUserVkKeyScanEx
 *
 * Based on IntTranslateChar, instead of processing VirtualKey match,
 * look for wChar match.
 */
DWORD
APIENTRY
NtUserVkKeyScanEx(
    WCHAR wch,
    HKL dwhkl,
    BOOL bUsehKL)
{
    PKBDTABLES pKbdTbl;
    PVK_TO_WCHAR_TABLE pVkToWchTbl;
    PVK_TO_WCHARS10 pVkToWch, pPrevVkToWch;
    PKL pKl = NULL;
    DWORD i, dwModBits = 0, dwModNumber = 0, Ret = (DWORD)-1;
    BYTE VirtualKey;

    TRACE("NtUserVkKeyScanEx() wch %u, KbdLayout 0x%p\n", wch, dwhkl);
    UserEnterShared();

    if (bUsehKL)
    {
        // Use given keyboard layout
        if (dwhkl)
            pKl = UserHklToTranslationKbl(dwhkl);
    }
    else
    {
        // Use thread keyboard layout
        pKl = ((PTHREADINFO)PsGetCurrentThreadWin32Thread())->KeyboardLayout;
    }

    if (!pKl)
        goto Exit;

    pKbdTbl = pKl->spkf->pKbdTbl;

    // Interate through all VkToWchar tables while pVkToWchars is not NULL
    for (i = 0; pKbdTbl->pVkToWcharTable[i].pVkToWchars; i++)
    {
        pVkToWchTbl = &pKbdTbl->pVkToWcharTable[i];
        pVkToWch = (PVK_TO_WCHARS10)(pVkToWchTbl->pVkToWchars);
        pPrevVkToWch = NULL;

        // Interate through all virtual keys
        while (pVkToWch->VirtualKey)
        {
            for (dwModNumber = 0; dwModNumber < pVkToWchTbl->nModifications; dwModNumber++)
            {
                if (pVkToWch->wch[dwModNumber] == wch)
                {
                    VirtualKey = pVkToWch->VirtualKey;
                    if (VirtualKey == 0xFF)
                    {
                        if (!pPrevVkToWch || pPrevVkToWch->wch[dwModNumber] != WCH_DEAD)
                            continue;

                        VirtualKey = pPrevVkToWch->VirtualKey;
                        if (VirtualKey == 0xFF)
                            continue;
                    }

                    dwModBits = pKbdTbl->pCharModifiers->ModNumber[dwModNumber];
                    TRACE("i %lu wC %04x: dwModBits %08x dwModNumber %08x MaxModBits %08x\n",
                          i, wch, dwModBits, dwModNumber, pKbdTbl->pCharModifiers->wMaxModBits);
                    Ret = (dwModBits << 8) | VirtualKey;
                    goto Exit;
                }
            }
            pPrevVkToWch = pVkToWch;
            pVkToWch = (PVK_TO_WCHARS10)(((BYTE *)pVkToWch) + pVkToWchTbl->cbSize);
        }
    }
Exit:
    UserLeave();
    return Ret;
}

/* EOF */
