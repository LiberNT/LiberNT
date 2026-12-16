/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ntddk.h additions over wdm.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once
NTSTATUS ZwQueryDefaultLocale(BOOLEAN UserProfile, PLCID DefaultLocaleId);
NTSTATUS ZwQueryDefaultUILanguage(LANGID *UILanguageId);
NTSTATUS ZwQueryInstallUILanguage(LANGID *UILanguageId);
