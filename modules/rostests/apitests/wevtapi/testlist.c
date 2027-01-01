/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows Event Log test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_Bookmark(void);
extern void func_ChannelEnum(void);
extern void func_ChannelConfig(void);
extern void func_LogFile(void);
extern void func_LogInfo(void);
extern void func_LogSettings(void);
extern void func_ChannelQuery(void);
extern void func_EventQuery(void);
extern void func_EventRender(void);
extern void func_PublisherEnum(void);
extern void func_PublisherFile(void);
extern void func_PublisherMessage(void);
extern void func_QueryLimits(void);
extern void func_QueryStatus(void);
extern void func_Subscribe(void);

const struct test winetest_testlist[] =
{
    { "Bookmark", func_Bookmark },
    { "ChannelEnum", func_ChannelEnum },
    { "ChannelConfig", func_ChannelConfig },
    { "LogFile", func_LogFile },
    { "LogInfo", func_LogInfo },
    { "LogSettings", func_LogSettings },
    { "ChannelQuery", func_ChannelQuery },
    { "EventQuery", func_EventQuery },
    { "EventRender", func_EventRender },
    { "PublisherEnum", func_PublisherEnum },
    { "PublisherFile", func_PublisherFile },
    { "PublisherMessage", func_PublisherMessage },
    { "QueryLimits", func_QueryLimits },
    { "QueryStatus", func_QueryStatus },
    { "Subscribe", func_Subscribe },
    { 0, 0 }
};
