/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifiers that the import libraries do not hold
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <initguid.h>
#include <propsys.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <devicetopology.h>
#include <devpkey.h>
#include <dsound.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <spatialaudioclient.h>

DEFINE_GUID(CLSID_DSoundRender, 0x79376820, 0x07d0, 0x11cf, 0xa2, 0x4d, 0x00, 0x20, 0xaf, 0xd7, 0x97, 0x67);
DEFINE_DEVPROPKEY(DEVPKEY_KsAudio_PacketSize_Constraints, 0x13e004d6, 0xb066, 0x43bd, 0x91, 0x3b, 0xa4, 0x15, 0xcd, 0x13, 0xda, 0x87, 2);
