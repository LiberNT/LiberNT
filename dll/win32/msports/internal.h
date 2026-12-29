/*
 * PROJECT:     Ports installer library
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll\win32\msports\internal.h
 * PURPOSE:     Global declarations
 * COPYRIGHT:   Copyright 2011 Eric Kohl
 */

extern HINSTANCE hInstance;

BOOL PortsRestartSerial(HDEVINFO Set, PSP_DEVINFO_DATA Device, PCWSTR PortName);
