/* DO NOT USE THE PRECOMPILED HEADER FOR THIS FILE! */

#include <stdarg.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <objbase.h>
#include <initguid.h>
#ifdef __REACTOS__
#include <audioclient.h>
#include <devicetopology.h>
#include <devpkey.h>
#include <dsound.h>
#include <spatialaudioclient.h>
#endif
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>

/* NO CODE HERE, THIS IS JUST REQUIRED FOR THE GUID DEFINITIONS */

#ifdef __REACTOS__
DEFINE_GUID(CLSID_DSoundRender, 0x79376820, 0x07d0, 0x11cf, 0xa2,0x4d, 0x00,0x20,0xaf,0xd7,0x97,0x67);
DEFINE_DEVPROPKEY(DEVPKEY_KsAudio_PacketSize_Constraints, 0x13e004d6, 0xb066, 0x43bd, 0x91, 0x3b, 0xa4, 0x15, 0xcd, 0x13, 0xda, 0x87, 2);
#endif
