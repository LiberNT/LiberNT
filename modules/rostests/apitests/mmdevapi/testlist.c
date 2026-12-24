/*
 * PROJECT:     LiberNT API tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Core Audio session registry API-test registration
 */

#define STANDALONE
#include <apitest.h>

extern void func_capturestream(void);
extern void func_clientrules(void);
extern void func_defaultswitch(void);
extern void func_deviceapi(void);
extern void func_deviceenum(void);
extern void func_deviceformat(void);
extern void func_deviceremoval(void);
extern void func_devicetopology(void);
extern void func_endpointvolume(void);
extern void func_downmix(void);
extern void func_ducking(void);
extern void func_enhancements(void);
extern void func_listen(void);
extern void func_exclusivesettings(void);
extern void func_exclusivestream(void);
extern void func_oemformat(void);
extern void func_libraries(void);
extern void func_notifications(void);
extern void func_renderendpoint(void);
extern void func_renderstream(void);
extern void func_sandboxaudio(void);
extern void func_sandboxfirst(void);
extern void func_sandboxvolume(void);
extern void func_sessionapi(void);
extern void func_sessioncrossproc(void);
extern void func_sessionpersist(void);
extern void func_sessionregistry(void);
extern void func_sessionpublic(void);
extern void func_sharedtiming(void);
extern void func_usbvolume(void);
extern void func_limiter(void);
extern void func_softwarevolume(void);
extern void func_streamstart(void);
extern void func_volumenotify(void);
extern void func_muterestart(void);
extern void func_topologynodes(void);
extern void func_spatialrules(void);

const struct test winetest_testlist[] =
{
    { "capturestream", func_capturestream },
    { "clientrules", func_clientrules },
    { "defaultswitch", func_defaultswitch },
    { "deviceapi", func_deviceapi },
    { "deviceenum", func_deviceenum },
    { "deviceformat", func_deviceformat },
    { "deviceremoval", func_deviceremoval },
    { "devicetopology", func_devicetopology },
    { "endpointvolume", func_endpointvolume },
    { "downmix", func_downmix },
    { "ducking", func_ducking },
    { "enhancements", func_enhancements },
    { "listen", func_listen },
    { "exclusivesettings", func_exclusivesettings },
    { "exclusivestream", func_exclusivestream },
    { "oemformat", func_oemformat },
    { "libraries", func_libraries },
    { "notifications", func_notifications },
    { "renderendpoint", func_renderendpoint },
    { "renderstream", func_renderstream },
    { "sandboxaudio", func_sandboxaudio },
    { "sandboxfirst", func_sandboxfirst },
    { "sandboxvolume", func_sandboxvolume },
    { "sessionapi", func_sessionapi },
    { "sessioncrossproc", func_sessioncrossproc },
    { "sessionpersist", func_sessionpersist },
    { "sessionregistry", func_sessionregistry },
    { "sessionpublic", func_sessionpublic },
    { "sharedtiming", func_sharedtiming },
    { "usbvolume", func_usbvolume },
    { "limiter", func_limiter },
    { "softwarevolume", func_softwarevolume },
    { "streamstart", func_streamstart },
    { "volumenotify", func_volumenotify },
    { "muterestart", func_muterestart },
    { "topologynodes", func_topologynodes },
    { "spatialrules", func_spatialrules },
    { 0, 0 }
};
