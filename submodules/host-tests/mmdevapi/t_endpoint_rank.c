/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default endpoint among devices that no test machine has together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <mmreg.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <devicetopology.h>
#include <ks.h>
#include <ksmedia.h>
#include "dll/win32/mmdevapi/endpointrank.h"

static UINT Checks, Failures;

#define CHECK(condition, ...) \
    do { Checks++; if (!(condition)) { Failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static struct endpoint_traits Make(EndpointFormFactor FormFactor, GUID Category, enum endpoint_bus Bus, BOOL Jack)
{
    struct endpoint_traits Traits = { FormFactor, Category, Bus, Jack };

    return Traits;
}

#define NODE(name) ((GUID){ STATIC_KSNODETYPE_##name })
#define FIRST(flow, role, a, b, text) \
    CHECK(endpoint_rank(flow, role, &a) > endpoint_rank(flow, role, &b), "%s: %u is not above %u", text, \
                   endpoint_rank(flow, role, &a), endpoint_rank(flow, role, &b))

static VOID TestRender(VOID)
{
    struct endpoint_traits StaticSpeakers = Make(Speakers, NODE(SPEAKER), BUS_HDAUDIO, FALSE);
    struct endpoint_traits JackSpeakers = Make(Speakers, NODE(SPEAKER), BUS_HDAUDIO, TRUE);
    struct endpoint_traits StaticHeadphones = Make(Headphones, NODE(HEADPHONES), BUS_HDAUDIO, FALSE);
    struct endpoint_traits JackHeadphones = Make(Headphones, NODE(HEADPHONES), BUS_HDAUDIO, TRUE);
    struct endpoint_traits UsbHeadphones = Make(Headphones, NODE(HEADPHONES), BUS_USB, FALSE);
    struct endpoint_traits UsbHeadset = Make(Headset, NODE(HEADSET), BUS_USB, FALSE);
    struct endpoint_traits CallHeadset = Make(Headset, NODE(HEADSET), BUS_BTHHFENUM, TRUE);
    struct endpoint_traits Phone = Make(Handset, NODE(HANDSET), BUS_USB, TRUE);
    struct endpoint_traits StaticSpdif = Make(SPDIF, NODE(SPDIF_INTERFACE), BUS_HDAUDIO, FALSE);
    struct endpoint_traits JackSpdif = Make(SPDIF, NODE(SPDIF_INTERFACE), BUS_HDAUDIO, TRUE);
    struct endpoint_traits Hdmi = Make(DigitalAudioDisplayDevice, NODE(DIGITAL_AUDIO_INTERFACE), BUS_HDAUDIO, TRUE);
    struct endpoint_traits Line = Make(LineLevel, NODE(LINE_CONNECTOR), BUS_HDAUDIO, TRUE);
    struct endpoint_traits PciSpeakers = Make(Speakers, NODE(SPEAKER), BUS_PCI, TRUE);

    FIRST(eRender, eConsole, JackSpeakers, StaticHeadphones, "the example of Microsoft's page");
    FIRST(eRender, eConsole, JackSpeakers, StaticSpdif, "the example of Microsoft's page");
    FIRST(eRender, eConsole, UsbHeadphones, JackSpeakers, "USB headphones added to that example");
    FIRST(eRender, eConsole, Hdmi, StaticSpeakers, "a screen that is there before speakers that cannot tell");
    FIRST(eRender, eConsole, JackSpeakers, Hdmi, "plugged speakers before a screen");
    FIRST(eRender, eConsole, JackSpeakers, Line, "speakers before a line output");
    FIRST(eRender, eConsole, Line, Hdmi, "a line output before a screen");
    FIRST(eRender, eConsole, JackHeadphones, JackSpeakers, "headphones before speakers");
    FIRST(eRender, eConsole, Hdmi, JackSpdif, "a screen before another digital output");
    FIRST(eRender, eConsole, JackSpeakers, PciSpeakers, "HD Audio before PCI");
    FIRST(eRender, eConsole, UsbHeadset, JackSpeakers, "a USB headset is for everything");
    FIRST(eRender, eConsole, StaticSpdif, CallHeadset, "the call side of a Bluetooth headset is not for music");
    FIRST(eRender, eConsole, StaticSpdif, Phone, "a phone is not for music");
    FIRST(eRender, eCommunications, CallHeadset, JackSpeakers, "calls go to a headset");
    FIRST(eRender, eCommunications, Phone, JackHeadphones, "calls go to a phone");
    CHECK(endpoint_rank(eRender, eConsole, &Hdmi) == endpoint_rank(eRender, eMultimedia, &Hdmi), "%s", "wrong order or value");
    CHECK(endpoint_rank(eRender, eConsole, &StaticSpeakers) - RANK_NORMAL == 10 * 4000 + 2 * 100, "%s", "wrong order or value");
}

static VOID TestCapture(VOID)
{
    struct endpoint_traits Plain = Make(Microphone, NODE(MICROPHONE), BUS_HDAUDIO, FALSE);
    struct endpoint_traits Array = Make(Microphone, NODE(MICROPHONE_ARRAY), BUS_HDAUDIO, FALSE);
    struct endpoint_traits Front = Make(Microphone, NODE(MICROPHONE), BUS_HDAUDIO, FALSE);
    struct endpoint_traits Rear = Front;
    struct endpoint_traits Beam = Make(Microphone, NODE(PROCESSING_MICROPHONE_ARRAY), BUS_HDAUDIO, TRUE);
    struct endpoint_traits UsbMicrophone = Make(Microphone, NODE(MICROPHONE), BUS_USB, FALSE);
    struct endpoint_traits UsbPersonal = Make(Microphone, NODE(PERSONAL_MICROPHONE), BUS_USB, FALSE);
    struct endpoint_traits LineIn = Make(LineLevel, NODE(LINE_CONNECTOR), BUS_HDAUDIO, FALSE);

    Front.has_location = Rear.has_location = TRUE;
    Front.general_location = Rear.general_location = eGenLocPrimaryBox;
    Front.geometric_location = eGeoLocFront;
    Rear.geometric_location = eGeoLocRear;
    FIRST(eCapture, eConsole, Array, Plain, "the microphone example of Microsoft's page");
    FIRST(eCapture, eConsole, Beam, UsbMicrophone, "a processing array before a plain microphone");
    FIRST(eCapture, eConsole, UsbPersonal, Beam, "what only the user hears or speaks into comes before all others");
    FIRST(eCapture, eConsole, Front, Rear, "the front jack before the rear one");
    FIRST(eCapture, eConsole, Plain, LineIn, "a microphone before a line input");
}

static VOID TestClaims(VOID)
{
    struct endpoint_claim New = { FALSE, 0, 5 }, Better = { FALSE, 0, 9 };
    struct endpoint_claim Chosen = { TRUE, 7, 1 }, Seen = { TRUE, 6, 100 }, Tied = { TRUE, 7, 2 };

    CHECK(claims_before(&New, &Chosen) && !claims_before(&Chosen, &New), "%s", "wrong order or value");
    CHECK(claims_before(&Better, &New) && !claims_before(&New, &Better), "%s", "wrong order or value");
    CHECK(claims_before(&Chosen, &Seen) && !claims_before(&Seen, &Chosen), "%s", "wrong order or value");
    CHECK(claims_before(&Tied, &Chosen) && !claims_before(&Chosen, &Tied), "%s", "wrong order or value");
    CHECK(!claims_before(&Chosen, &Chosen), "%s", "wrong order or value");
}

int main(void)
{
    TestRender();
    TestCapture();
    TestClaims();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
