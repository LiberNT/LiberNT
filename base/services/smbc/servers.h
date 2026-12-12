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
 * (Enabled DWORD, ProbeHost SZ "host[:port]", IntervalSeconds DWORD, WindowMs DWORD,
 * LLMNRResponder SZ "a.b.c.d": the LLMNR query of resolve.c goes there instead of the group) */
#define SMBC_DISCOVERY_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Discovery"

/* the servers the client learned: HKLM\SOFTWARE\LiberNT\SmbClient\Servers\<name>, one subkey
 * per server named by the name a UNC uses, with Address (REG_SZ), LastSeen (REG_QWORD, Unix
 * seconds), Learned (REG_SZ: how: wsd, llmnr or connect), Comment (REG_SZ, optional) */
#define SMBC_SERVERS_KEY  L"SOFTWARE\\LiberNT\\SmbClient\\Servers"

#define SMBC_SERVER_NAME_MAX     64
#define SMBC_SERVER_COMMENT_MAX  256

/* one server the client knows, as the snapshot lists it */
typedef struct _SMBC_SERVER_ENTRY {
    WCHAR Name[SMBC_SERVER_NAME_MAX];        /* the name a UNC names it by (\\NAME) */
    WCHAR Address[SMBC_SERVER_NAME_MAX];     /* where it was last reached, or empty */
    WCHAR Learned[16];                       /* how it was learned: wsd, llmnr, connect */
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

/* ---- the resolver (resolve.c) ------------------------------------------------------------------ */

/* the engine's CONNECT calls it once with the server's name before the session is looked up:
 * a single-label name the cache has no address for is asked over LLMNR (three attempts 300 ms
 * apart, to the group or the configured LLMNRResponder) and a fresh entry keeps the answer.
 * TRUE when the name has an address the logon can aim at, FALSE when the resolver is to be
 * asked as before */
BOOL
SmbcResolveServer(const WCHAR *Name);

/* the same query on a thread of its own, so that the prompt does not wait for it (DELAY.md): Begin
 * starts it unless there is nothing to ask; End waits for it at most WaitMs (0: just releases the
 * handle, the query runs out and fills the cache) and returns whether it was over */
typedef struct _SMBC_RESOLVE {
    HANDLE Thread;      /* the query's thread; NULL when there was nothing to ask */
    DWORD Started;      /* GetTickCount() when it began */
    int Way;            /* SMBC_RESOLVE_* */
} SMBC_RESOLVE, *PSMBC_RESOLVE;

#define SMBC_RESOLVE_NOTHING   0   /* an address or a dotted name: no query */
#define SMBC_RESOLVE_CACHED    1   /* the known-servers cache had an address */
#define SMBC_RESOLVE_ASKING    2   /* LLMNR is out on the thread */
#define SMBC_RESOLVE_JOIN_MS   2000  /* the query is 3 x 300 ms; the logon waits this long for it at most */

VOID
SmbcResolveServerBegin(const WCHAR *Name, PSMBC_RESOLVE Resolve);

BOOL
SmbcResolveServerEnd(PSMBC_RESOLVE Resolve, DWORD WaitMs, const WCHAR *Name);

/* ---- the share listing for the other processes (smbc_console.c) ---------------------------------- */

/* the control channel's SHARES command (mappings.c hands it over; netapi32's NetShareEnum sends it
 * through the redirector, as the provider sends the mapping commands): the server's shares as
 * "share<TAB>type<TAB>remark" lines after a first "<status>" line (0 listed, 5 the server refused
 * the account, 53 not reached or not listed, 234 not every line fit). Returns the reply's length
 * with its NUL, 0 when it does not fit ReplyChars characters */
ULONG
SmbcSharesControl(const WCHAR *Server, WCHAR *Reply, ULONG ReplyChars);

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
