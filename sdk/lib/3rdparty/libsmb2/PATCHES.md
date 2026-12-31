# libsmb2 in LiberNT: changes against upstream

Upstream: https://github.com/sahlberg/libsmb2, version 7.0.0, git commit
`62a861a043fadb69ee375464efb17e94099f8f76`.

The client library, which is everything imported here, is LGPL-2.1-or-later
(`COPYING`, `LICENCE-LGPL-2.1.txt`). It is built as the user-mode DLL `smb2.dll`
so that a user can replace the library without relinking the programs that load it
(LGPL 2.1 section 6). Every imported file keeps its upstream text and licence
header.

## What is imported

- `lib/*.c`, `lib/*.h` and `lib/libsmb2.syms`, except `lib/krb5-wrapper.c`: it needs
  libkrb5, which the tree does not have, and upstream leaves it out of the library
  without `ENABLE_LIBKRB5` too. `lib/krb5-wrapper.h` stays because `lib/libsmb2.c`
  includes it.
- `include/asprintf.h`, `include/libsmb2-private.h`, `include/slist.h`,
  `include/portable-endian.h` and `include/smb2/*.h`.
- `COPYING` and `LICENCE-LGPL-2.1.txt`.

## What is left out

- `libdcerpc/` (BSD-2-Clause, its own library): nothing in `lib/` or `include/`
  includes its headers; the srvsvc `NetrShareEnum` that share enumeration needs is
  encoded inside `lib/smb2-share-enum.c`. It comes back if something needs
  the other RPC interfaces it offers (lsa, samr, winreg, netlogon).
- Upstream's build systems (`lib/CMakeLists.txt`, `lib/Makefile.*`, `cmake/`,
  `bootstrap`, `configure.ac`, `Makefile.*`), the platform `config.h` files under
  `include/`, `lib/dreamcast/`, `lib/ps2/`, `Xbox*/`, `examples/`, `utils/`, `tests/`
  and `packaging/`. `HAVE_CONFIG_H` is never defined, so no file asks for a
  `config.h`.

## Changes to imported files

Every change stands under `#ifdef __LIBERNT__` with the original in the `#else`, and neighbouring
changes share one block. Without the name each imported `.c` and `.h` file is the one of the
revision above. In `include/asprintf.h`, `lib/compat.h` and `lib/init.c` (1., 2. and 6. below) the
name is part of a changed `#if` line instead. `lib/libsmb2.syms` is a list and cannot carry it: it
has the two names `smb2_set_previous_session_id` and `smb2_set_traffic_callback` more.
`lib/aesni.h` is not in that revision.

1. `include/asprintf.h`, line 16: the guard `#if !defined(_XBOX) && !defined(__MINGW32__)`
   around `_vscprintf_so` also lets `__LIBERNT__` in. Reason: the fallback `vasprintf`
   below it calls `_vscprintf_so` on every non-Xbox build, and the LiberNT CRT has
   neither `vasprintf` nor `_vscprintf`, so with the guard the name is undeclared.
2. `lib/init.c`, `smb2_random_bytes()`: a Windows branch (`_WIN32` without `_XBOX`)
   at the top of the function fills the buffer with
   `BCryptGenRandom(NULL, p, len, BCRYPT_USE_SYSTEM_PREFERRED_RNG)` and returns 0, or
   -1 when the call fails. `<windows.h>` and `<bcrypt.h>` are included for it after
   `compat.h`. Every other platform takes the unchanged chain (`#elif`). Reason: none of
   the function's strong sources (`HAVE_ARC4RANDOM_BUF`, `HAVE_GETRANDOM`,
   `HAVE_DEV_URANDOM`) exists on Windows, so it always ended in the `random()` fallback,
   which `lib/compat.c` maps to the CRT's `rand()`. The values it produces, the NTLMv2
   client challenge, the SMB 3.1.1 preauth salt and the AES-CCM nonces, must be
   unpredictable: a repeated or predicted CCM nonce under a given key breaks both the
   confidentiality and the integrity of the sealed traffic. Windows therefore gets no
   weak fallback: a failed call is reported as -1 instead of silently yielding bytes
   from `rand()`.
3. `lib/init.c`, `smb2_destroy_context()`; `lib/libsmb2.c`, `smb2_connect_share_async()`,
   `smb2_serve_port()` and `smb2_session_setup_request_cb()`; `lib/socket.c`,
   `smb2_connect_async()`; and `include/libsmb2-private.h`, `struct smb2_context`:
   `smb2->connect_data` held two kinds of pointer. For a server's context and for
   `smb2_connect_share_async()` it is a `struct connect_data` the library allocated, which
   `smb2_destroy_context()` frees (the guard in `free_c_data()` clears the field first, so a
   connect that already freed it is not freed twice); but the public `smb2_connect_async()`
   stored the caller's callback data there too, which is whatever pointer the caller chose,
   often an object on its stack. Destroying such a context, after a successful connect or
   while one was pending, called `free()` on the words at the `struct connect_data` offsets
   of that object and on the object itself. Reason: the free is right only for a
   `struct connect_data` the library allocated. How: the private field `connect_data_owned`
   (the public headers only forward-declare `struct smb2_context`) says whether
   `connect_data` is one the library allocated. Every assignment of `connect_data` sets it:
   the server's paths and `smb2_connect_share_async()` to 1, `smb2_connect_async()` to 0.
   `smb2_destroy_context()` frees only when it is set, so a public caller's callback data is
   never freed.
4. `lib/init.c`, `smb2_init_context()`; `lib/ntlmssp.c`, `encode_ntlm_challenge()`;
   `lib/smb3-seal.c`, `smb3_encrypt_pdu()`: the callers of `smb2_random_bytes()` ignored its
   result. `smb2_init_context()` handed out a context whose challenge, salt or GUID had not
   been filled when the fill failed (the zeros of the `calloc`), and the server's NTLMSSP
   challenge and the AES-CCM/GCM nonce were used with the same failure unreported. Reason: a
   value that has to be unpredictable is worse than useless when it is known, and the function
   already reports a failed fill instead of hiding it on Windows. How: `smb2_init_context()`
   fills the three values first and returns `NULL` when any fill fails (nothing else is
   allocated in the context at that point); `encode_ntlm_challenge()` leaves through its
   `finished` label with -1, which its caller already reports as "can not encode challenge";
   `smb3_encrypt_pdu()` sets an error, frees the sealed buffer and returns -1, which
   `smb2_queue_pdu()` already treats as a rejected PDU. On a platform with the `random()`
   fallback this also means no context is created when every strong source fails there.
5. `lib/libsmb2.c`, `smb2_connect_share_async()`: the `smb2->user == NULL` error path returned without
   freeing the `struct connect_data` the function had just allocated; it now calls `free_c_data()`, as
   the error paths around it do. clang's static analyzer reported the leak. The branch is not reached in
   practice, because `smb2_init_context()` always sets a user.
6. `lib/compat.h`: with `SMB2_EXTERNAL_UIO` the Winsock build declares `readv()` and `writev()` instead of
   defining them `inline`. Reason: an optimized build took the inline ones, which leave `errno` alone, so
   `socket.c` ended the connection when the send buffer was full; and MSVC gives such a function an external
   definition, the second one next to `port/smb2_uio.c`. `CMakeLists.txt` defines the name.

Nothing else in an imported file differs from the revision above.

## Files added

- `CMakeLists.txt`: builds `smb2.dll` from the sources above and the import library
  `libsmb2` that programs link against, and puts the DLL into the image.
- `smb2.spec`: one `@ cdecl <name>()` line per name of `lib/libsmb2.syms`, in the
  same order, which is the form the tree's `spec2def` reads. All the exports are
  cdecl functions. The `.syms` file names `smb2_get_user` twice (lines 113 and 175);
  the spec keeps the first, so it has 197 lines. Regenerate it from the `.syms` file
  when importing a newer revision.
- `port/smb2_uio.c`: `readv` and `writev` over `WSARecv` and `WSASend`. LiberNT's
  CRT has neither function, and the `inline` ones of libsmb2's `lib/compat.h` are
  switched off with `SMB2_EXTERNAL_UIO` (6. above). Upstream's `NEED_READV`/`NEED_WRITEV` fallbacks in
  `lib/compat.c` are no alternative: they go through `read()` and `write()`, which
  on a Winsock socket are the wrong kind of handle. The shim copies up to
  `SMB2_MAX_VECTORS` (256) vectors into `WSABUF` arrays and fails instead of
  truncating beyond that. It sets `errno` for the write path, which `socket.c`
  checks, and leaves the Winsock last error alone for the read path, which
  `socket.c` checks with `WSAGetLastError()`.
- `include/libsmb2-private.h`: `SMB2_MAX_TREE_NESTING` is 256 instead of 32. The
  engine keeps every share of a server that is in use connected on one context, and
  the 32nd was refused with "Tree nesting too deep".
- `lib/libsmb2.c`, `include/libsmb2-private.h`, `include/smb2/libsmb2.h`: a server that
  logs the user on as its guest says so in the session flags. `smb2_is_guest()` returns
  it. When signing is required the logon ends with the NT status
  `STATUS_SMB_GUEST_LOGON_BLOCKED` instead of a missing signature.
- `lib/pdu.c`, `lib/libsmb2.c`, `include/libsmb2-private.h`: with SMB 3.1.1 the request for a
  share is not signed in the session of a guest or of nobody, which have no key (MS-SMB2
  3.2.4.2.4). Samba refused the signature with "access denied".

- `lib/smb2-cmd-query-info.c`, `include/libsmb2-private.h`, `include/smb2/libsmb2-raw.h`:
  `smb2_cmd_query_info_raw_async()` returns the bytes the server sent. The redirector's
  callers want the NT structures, which are the ones on the wire, for every class.

- `lib/smb2-cmd-ioctl.c`, `include/smb2/libsmb2-raw.h`: `smb2_cmd_ioctl_raw_async()` asks
  for exactly as much output as its caller has room for and returns it as it came.

- `lib/libsmb2.c`, `lib/smb2-cmd-negotiate.c`, `include/libsmb2-private.h`: after the logon to a server
  before SMB 3.1.1 the client asks it with a signature what the two had agreed on, and ends the connection
  when somebody changed that on the way (MS-SMB2 3.2.5.5 and 3.2.5.14.12). The answer of the server to the
  first message has no signature. It is not asked on a connection that is neither signed nor encrypted.

- `lib/aes128ccm.c`, `lib/aes_reference.c`, `lib/aesni.h`: the encryption expands the key once
  per message instead of once per 16 bytes and uses the AES instructions of the processor where
  it has them, as the signatures did. `lib/aesni.h` holds what `lib/smb2-signing.c` had for that.

- `lib/pdu.c`, `include/smb2/libsmb2-raw.h`: `smb2_pdu_set_dfs()` marks a command whose
  names are paths of a DFS namespace.

- `lib/init.c`, `lib/libsmb2.c`, `include/smb2/libsmb2.h`: `smb2_is_signed()`, `smb2_is_sealed()`
  and `smb2_get_server_capabilities()` tell how a connection is protected.

- `lib/socket.c`, `include/smb2/libsmb2.h`: `smb2_is_connected()` tells an address that
  nothing answers from a server that is slow to log on.

- `lib/socket.c`: the notice of an oplock or lease break is accepted without a signature, which
  a server never gives it (MS-SMB2 3.3.4.6 and 3.3.4.7), and in the clear on an encrypted
  session. Each break used to end the connection.

- `lib/init.c`, `lib/libsmb2.c`, `include/smb2/libsmb2.h`: `smb2_set_previous_session_id()` names
  the session of a lost connection in the logon, so that the server ends it at once.

- `lib/init.c`, `lib/socket.c`, `include/smb2/libsmb2.h`: `smb2_set_traffic_callback()` reports the
  bytes on the wire, for the speed of a connection.

- `lib/ntlmssp.c`, `ntlmssp_init_context()`: the error path frees the context too, not only its
  strings, when memory runs out during a logon.

- `lib/ntlmssp.c`, `lib/unicode.c`, `lib/spnego-wrapper.c`, `include/libsmb2-private.h`: the answer to a
  challenge is built as MS-NLMP 3.1.5.1.2 has it. The list of the server is read with lengths of 32 bits and
  copied into a buffer of the size it needs; a server that sends its time gets that time and a MIC over the three
  messages, and is told so; the target name is always ours. The user name is upper-cased outside of ASCII too, and
  the domain is left as it is. A message that ran out of memory or is longer than its length field is not sent.

- `lib/init.c`, `lib/libsmb2.c`, `lib/ntlmssp.c`, `include/libsmb2-private.h`: passwords, their hashes and the keys
  of a session are wiped before their memory is given back (`smb2_wipe()`, `smb2_free_secret()`,
  `smb2_forget_keys()`).

- `lib/libsmb2.c`, `lib/socket.c`, `include/libsmb2-private.h`: `keyed` says that the keys of a session come from a
  password that both sides know. Such a session asks an older server what the two had agreed on whether it is signed
  or not, and wants the signature of an SMB 3.1.1 server under the last answer to the logon; both answers must be
  signed. A request that was sent for a signed answer (`must_sign`) is not completed without one.

- `lib/smb2-cmd-ioctl.c`, `lib/smb2-cmd-query-info.c`, `include/smb2/libsmb2-raw.h`: the output of a raw query or
  control stays in the buffer of the reply until the callback returns, and is not copied. What was decoded for a
  reply that nobody takes is freed.

- `lib/socket.c`: a server with several addresses is given up when the last of them failed. The connection used to
  end with the first failure after the last address was tried, though others had not answered yet, and when there was
  no way to one of them.

## Build settings in `CMakeLists.txt`

Upstream's own Windows build adds `WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
HAVE_LINGER NEED_GETLOGIN_R NEED_GETPID NEED_RANDOM NEED_SRANDOM`
(upstream `CMakeLists.txt`, the MSVC branch) and, for non-MSVC compilers,
`_U_=__attribute__((unused))` (upstream `lib/Makefile.am`). The tree's build adds:

| Setting | Reason |
|---|---|
| `_WINDOWS` | selects the Winsock2 branch of `lib/compat.h` (`t_socket` is `SOCKET`, `poll` is `WSAPoll`) |
| `WIN32` | `lib/socket.c` switches the socket to non-blocking with `ioctlsocket` only under `WIN32`. The tree's command line ends in `-UWIN32`, so it is passed as a target option, after that |
| `HAVE_TIME_H`, `HAVE_FCNTL_H` | upstream gets them from `configure`; without them `<time.h>` is never included and `O_CREAT`, `O_EXCL`, `O_TRUNC` are undeclared |
| `HAVE_STDLIB_H`, `HAVE_STRING_H` | also from `configure`. `lib/alloc.c` and `lib/init.c` include `<stdlib.h>` only under it, and on arm64 nothing else declares `calloc`, `free`, `strtol` and `getenv` there |
| `-Wno-error=incompatible-function-pointer-types` (Clang), `-Wno-error=incompatible-pointer-types` (GCC) | the tree compiles with `-Werror`; `lib/smb2-share-enum.c` passes a callback with another arity. No other warning is silenced: the library builds with the tree's `-Wall -Werror` |
| `_U_=` (MSVC) | MSVC has no `__attribute__`; same as upstream |

The DLL imports `bcrypt`, `ws2_32`, `msvcrt` and `kernel32`. It needs no feed and no
download.
