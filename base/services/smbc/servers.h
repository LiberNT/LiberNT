/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The servers the client knows: WS-Discovery, the cache, the console modes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The discovery side of the engine (milestone M1f): discovery.c is the WS-Discovery client
 * (its messages are in discovery_core.h), smbc_servers.c the known-servers cache in the
 * registry and the snapshot other modules read (lanes integrate: WNetEnumResource lists the
 * same names through SmbcServersSnapshot), smbc_console.c the `smbc --servers`, `--shares`
 * and `--probe` modes. Only windows.h here: the cache file compiles into any module.
 */
#ifndef _SMBC_SERVERS_H_
#define _SMBC_SERVERS_H_

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the configuration of the discovery thread: HKLM\SOFTWARE\LiberNT\SmbClient\Discovery
 * (Enabled DWORD, ProbeHost SZ "host[:port]", IntervalSeconds DWORD, WindowMs DWORD) */
#define SMBC_DISCOVERY_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Discovery"

/* the servers the client learned: HKLM\SOFTWARE\LiberNT\SmbClient\Servers\<name>, one subkey
 * per server named by the name a UNC uses, with Address (REG_SZ), LastSeen (REG_QWORD, Unix
 * seconds), Learned (REG_SZ: how, wsd or connect), Comment (REG_SZ, optional) */
#define SMBC_SERVERS_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Servers"

#define SMBC_SERVER_NAME_MAX     64
#define SMBC_SERVER_COMMENT_MAX  256

/* one server the client knows, as the snapshot lists it */
typedef struct _SMBC_SERVER_ENTRY {
    WCHAR Name[SMBC_SERVER_NAME_MAX];        /* the name a UNC names it by (\\NAME) */
    WCHAR Address[SMBC_SERVER_NAME_MAX];     /* where it was last reached, or empty */
    WCHAR Learned[16];                       /* how it was learned: wsd, connect */
    WCHAR Comment[SMBC_SERVER_COMMENT_MAX];  /* its description, or empty */
    ULONGLONG LastSeen;                      /* Unix seconds, 0 when unknown */
} SMBC_SERVER_ENTRY, *PSMBC_SERVER_ENTRY;

/* ---- the cache (smbc_servers.c: the registry only) ---------------------------------------------- */

/* a server enters or refreshes the cache: Learned says how (wsd, connect), Address and
 * Comment may be NULL to keep what is known; the name is the subkey; FALSE when the key
 * could not be written (not a plain key name, or no right to write it) */
BOOL
SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Learned, const WCHAR *Comment);

/* a snapshot of the known servers, the most recently seen first: up to Count entries are
 * written, *Total is the number known; returns the entries written */
ULONG
SmbcServersSnapshot(PSMBC_SERVER_ENTRY Entries, ULONG Count, PULONG Total);

/* the address the cache knows for a name (round 2, E5: the cache is the name resolver before
 * the system resolver): TRUE with the address text in Address when a fresh entry has one,
 * FALSE when the name is unknown, stale or has no address (the resolver is asked then) */
BOOL
SmbcServersAddress(const WCHAR *Name, WCHAR *Address, ULONG Chars);

/* ---- the console modes (smbc_console.c) --------------------------------------------------------- */

/* `smbc --servers` (one "name<TAB>comment" per line), `smbc --shares \\server` (one
 * "share<TAB>type<TAB>remark" per line), `smbc --probe` (one WS-Discovery cycle): TRUE when
 * the arguments were one of them, with the exit code in *Result */
BOOL
SmbcServersConsole(int argc, char **argv, int *Result);

/* ---- WS-Discovery (discovery.c) ---------------------------------------------------------------- */

/* the thread of the probe cycles: one at the start, then every interval (nothing when the
 * configuration disables it); FALSE when the thread could not be made */
BOOL
SmbcDiscoveryStart(VOID);

VOID
SmbcDiscoveryStop(VOID);

/* one cycle now, to the configured targets; the devices whose names were read */
ULONG
SmbcDiscoveryProbe(VOID);

#ifdef __cplusplus
}
#endif

#endif /* _SMBC_SERVERS_H_ */
