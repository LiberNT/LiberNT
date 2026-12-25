/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read XML files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <objbase.h>
#include <oleauto.h>
#include <msxml2.h>

DWORD OpenXml(PCWSTR Path, IXMLDOMDocument2 **Document);
IXMLDOMNode *SelectNode(IXMLDOMNode *Node, PCWSTR Path);
IXMLDOMNodeList *SelectNodes(IXMLDOMNode *Node, PCWSTR Path);
BSTR SelectText(IXMLDOMNode *Node, PCWSTR Path);
