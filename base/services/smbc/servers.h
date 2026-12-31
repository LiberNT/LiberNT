/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The servers the client knows: WS-Discovery, the cache, the console modes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The discovery side of the engine: discovery.c is the WS-Discovery client
 * (its messages are in discovery_core.h), smbc_servers.c the known-servers cache in the
 * registry and the snapshot other modules read (WNetEnumResource lists the
 * same names through SmbcServersSnapshot), smbc_console.c the `smbc --servers`, `--shares`
 * and `--probe` modes. Only windows.h here: the cache file compiles into any module.
 */
#ifndef _SMBC_SERVERS_H_
#define _SMBC_SERVERS_H_

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the configuration of the discovery: HKLM\SOFTWARE\LiberNT\SmbClient\Discovery
 * (Enabled DWORD, ProbeHost SZ "host[:port]", WindowMs DWORD) */
#define SMBC_DISCOVERY_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Discovery"

/* the servers the client learned: HKLM\SOFTWARE\LiberNT\SmbClient\Servers\<name>, one subkey
 * per server named by the name a UNC uses, with Address (REG_SZ), LastSeen (REG_QWORD, Unix
 * seconds), Learned (REG_SZ: how: wsd or connect), Comment (REG_SZ, optional), Found (REG_SZ,
 * optional: where a device says it is that calls itself like the server a logon reached at Address),
 * Search (REG_DWORD: the number of the last search that found it). In the key Servers itself, Search and
 * Search6 are the numbers of the last searches that asked every network over IPv4 and over IPv6 */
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
    DWORD Search;                            /* the number of the last search that found it */
} SMBC_SERVER_ENTRY, *PSMBC_SERVER_ENTRY;

/* ---- the cache (smbc_servers.c: the registry only) ---------------------------------------------- */

/* a server enters or refreshes the cache: Learned says how (wsd, connect), Address and
 * Comment may be NULL to keep what is known; the name is the subkey; FALSE when the key
 * could not be written (not a plain key name, or no right to write it) */
BOOL
SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Learned, const WCHAR *Comment);

/* a search for all the servers runs between these two: after it, only those that answered are listed, and those whose
 * address is one of a protocol that the search did not ask every network over */
VOID
SmbcServersSearchBegin(VOID);

VOID
SmbcServersSearchEnd(BOOL Asked4, BOOL Asked6);

/* a device answered at Address and did not say its name: the servers that are known there were found */
VOID
SmbcServersAnswered(const WCHAR *Address);

/* another address where the network says that a server is which a logon reached at Address; FALSE when there is none */
BOOL
SmbcServersFound(const WCHAR *Name, WCHAR *Address, ULONG Chars);

/* the servers that the last search found and those written by hand, the most recently seen first: up to Count entries
 * are written, *Total is the number known; returns the entries written */
ULONG
SmbcServersSnapshot(PSMBC_SERVER_ENTRY Entries, ULONG Count, PULONG Total);

/* the last address of a server; FALSE when it is unknown or was not seen for a week. ByHand (may be NULL): somebody wrote
 * the entry, which then goes before every other source */
BOOL
SmbcServersAddress(const WCHAR *Name, WCHAR *Address, ULONG Chars, PBOOL ByHand);

/* ---- the resolver (resolve.c) ------------------------------------------------------------------ */

/* what libsmb2 is told to connect to, in UTF-8: the address somebody wrote for the name, or the name, or when the name
 * does not resolve the address where a search finds the server, or the last known one */
BOOL
SmbcResolveServer(const WCHAR *Name, PSTR Host, ULONG Size);

/* the server cannot be reached at Tried, which SmbcResolveServer gave: TRUE when that was the address of its
 * last logon and the network says that it is somewhere else now, in Host (which may be Tried) */
BOOL
SmbcResolveMoved(const WCHAR *Name, PCSTR Tried, PSTR Host, ULONG Size);

/* ---- the share listing for the other processes (smbc_console.c) ---------------------------------- */

/* the control channel's SHARES command (mappings.c hands it over; netapi32's NetShareEnum sends it
 * through the redirector, as the provider sends the mapping commands): the server's shares as
 * "share<TAB>type<TAB>remark" lines after a first "<status>" line (0 listed, 5 the server refused
 * the account, 53 not reached or not listed, 234 not every line fit). Returns the reply's length
 * with its NUL, 0 when it does not fit ReplyChars characters */
ULONG
SmbcSharesControl(const LUID *LogonId, const WCHAR *Server, ULONG Start, WCHAR *Reply, ULONG ReplyChars);

/* ---- the console modes (smbc_console.c) --------------------------------------------------------- */

/* `smbc --servers` (one "name<TAB>comment" per line), `smbc --shares \\server` (one
 * "share<TAB>type<TAB>remark" per line), `smbc --probe` (one WS-Discovery cycle): TRUE when
 * the arguments were one of them, with the exit code in *Result */
BOOL
SmbcServersConsole(int argc, char **argv, int *Result);

/* ---- WS-Discovery (discovery.c) ---------------------------------------------------------------- */

/* somebody wants the list of the servers: searches the network, unless that was just done */
VOID
SmbcDiscoverySearch(VOID);

/* somebody opens the server Name, which nothing else knows: searches for it, unless that was just done, and until it is
 * found, the time is up or the caller's call is called off. Nothing but these two sends a Probe */
VOID
SmbcDiscoveryFind(const WCHAR *Name);

/* ends a search that runs, and allows no other */
VOID
SmbcDiscoveryStop(VOID);

/* what became of one search */
typedef struct _SMBC_DISCOVERY_REPORT {
    ULONG Questions, Unsent;       /* the Probe, to each network and protocol of this computer */
    ULONG Answers, Refused;        /* the datagrams that came back */
    ULONG Devices, Nameless;       /* who answered, with a name that was read and without one */
} SMBC_DISCOVERY_REPORT, *PSMBC_DISCOVERY_REPORT;

/* one cycle now, to the configured targets */
VOID
SmbcDiscoveryProbe(PSMBC_DISCOVERY_REPORT Report);

#ifdef __cplusplus
}
#endif

#endif /* _SMBC_SERVERS_H_ */
