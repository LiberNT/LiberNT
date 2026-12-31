/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Use the Device Manager view and intercept the property sheet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "hostcheck.h"
#include "dll/win32/devmgr/devmgmt/Node.cpp"
#include "dll/win32/devmgr/devmgmt/DeviceNode.h"
#include "dll/win32/devmgr/devmgmt/ClassNode.h"
#include "dll/win32/devmgr/devmgmt/RootNode.h"
#include "dll/win32/devmgr/devmgmt/ResourceNode.h"
#include "dll/win32/devmgr/devmgmt/ResourceTypeNode.h"

#ifdef DEVMGR_NATIVE_WINDOWS
unsigned int HostChecks, HostCheckFailures;
#endif

struct TestNode : CNode
{
    explicit TestNode(LPWSTR Id) : CNode(DeviceNode, nullptr) { m_DeviceId = Id; }
    bool SetupNode() override { return true; }
};

static HWND TreeWindow;
static unsigned Calls;
static LPCWSTR DeviceId;
static INT_PTR Result;
static POINT Click;

static BOOL TestGetCursorPos(POINT *Point)
{
    *Point = Click;
    return TreeWindow ? ClientToScreen(TreeWindow, Point) : TRUE;
}

static INT_PTR TestProperties(HWND Parent, LPCWSTR, LPCWSTR Id, DWORD, BOOL)
{
    HOST_CHECK(Parent == TreeWindow);
    ++Calls;
    DeviceId = Id;
    return Result;
}

#define GetCursorPos TestGetCursorPos
#define DevicePropertiesExW TestProperties
namespace
{
#include "dll/win32/devmgr/devmgmt/DeviceView.cpp"
}
#undef DevicePropertiesExW
#undef GetCursorPos
