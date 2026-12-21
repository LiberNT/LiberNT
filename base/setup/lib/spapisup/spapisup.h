/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Setup Library
 * FILE:            base/setup/lib/spapisup.h
 * PURPOSE:         Interfacing with Setup* API support functions
 * PROGRAMMERS:     Hermes Belusca-Maito (hermes.belusca@sfr.fr)
 */

#pragma once

/* Make setupapi.h to not define the API as exports to the DLL */
#ifdef __LIBERNT__
#define _SETUPAPI_
#endif

/* EOF */
