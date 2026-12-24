/*
 * PROJECT:     LiberNT Radeon user-mode transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Dual-mode DRM render-node transport for Mesa r600 / Gallium:
 *              1) Native radeon.sys D3DKMT escape transport (bare-metal UEFI)
 *              2) Host radeon-drm-proxy TCP transport (no-reboot KVM on 10.0.2.2:7645)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS

#ifndef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0xF003
#endif

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <d3dkmthk.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/radeon_umd.h>

#ifndef __user
#define __user
#endif
#include <radeonkmt.h>
#include <radeon_proxy_proto.h>
#include <linux/types.h>
#include <drm/drm.h>
#include <drm/radeon_drm.h>
#include <xf86drm.h>
#include <sys/mman.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

#ifndef _IOC_NR
#define _IOC_NR(nr) (((nr) >> _IOC_NRSHIFT) & ((1UL << _IOC_NRBITS) - 1UL))
#endif
#ifndef _IOC_SIZE
#define _IOC_SIZE(nr) (((nr) >> _IOC_SIZESHIFT) & ((1UL << _IOC_SIZEBITS) - 1UL))
#endif

#define RADEONKMT_FD_BASE           0x4300
#define RADEONKMT_MAX_FDS           128
#define RADEONKMT_MAX_MAPPINGS      8192
#define RADEONKMT_PROXY_MAX_BOS     8192
#define RADEONKMT_DIFF_MAX_BO_SIZE  (32u * 1024u * 1024u)
#define RADEONKMT_CACHE_MAX_BO_SIZE (16u * 1024u * 1024u)
#define RADEONKMT_DIFF_BLOCK_SIZE   4096u

/* Minimal WinSock2 ABI definitions loaded dynamically from ws2_32.dll */
typedef uintptr_t RKM_SOCKET;
#define RKM_INVALID_SOCKET          ((RKM_SOCKET)(~(uintptr_t)0))
#define RKM_AF_INET                 2
#define RKM_SOCK_STREAM             1
#define RKM_IPPROTO_TCP             6
#define RKM_SOL_SOCKET              0xFFFF
#define RKM_SO_RCVTIMEO             0x1006
#define RKM_SO_SNDTIMEO             0x1005
#define RKM_TCP_NODELAY             0x0001
#define RKM_FIONBIO                 0x8004667Eu
#define RKM_WSAEWOULDBLOCK          10035
#define RKM_WSAEINPROGRESS          10036
#define RKM_INADDR_NONE             0xFFFFFFFFu

typedef struct _RKM_SOCKADDR_IN
{
    short    sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    char     sin_zero[8];
} RKM_SOCKADDR_IN;

typedef struct _RKM_FD_SET
{
    UINT       fd_count;
    RKM_SOCKET fd_array[1];
} RKM_FD_SET;

typedef struct _RKM_TIMEVAL
{
    long tv_sec;
    long tv_usec;
} RKM_TIMEVAL;

typedef struct _RKM_WS2_API
{
    BOOL Initialized;
    BOOL Available;
    int  (WINAPI *WSAStartup)(WORD, void *);
    RKM_SOCKET (WINAPI *socket)(int, int, int);
    int  (WINAPI *closesocket)(RKM_SOCKET);
    int  (WINAPI *connect)(RKM_SOCKET, const void *, int);
    int  (WINAPI *send)(RKM_SOCKET, const char *, int, int);
    int  (WINAPI *recv)(RKM_SOCKET, char *, int, int);
    int  (WINAPI *select)(int, RKM_FD_SET *, RKM_FD_SET *, RKM_FD_SET *, const RKM_TIMEVAL *);
    int  (WINAPI *ioctlsocket)(RKM_SOCKET, long, unsigned long *);
    int  (WINAPI *setsockopt)(RKM_SOCKET, int, int, const char *, int);
    uint32_t (WINAPI *inet_addr)(const char *);
    uint16_t (WINAPI *htons)(uint16_t);
    int  (WINAPI *WSAGetLastError)(void);
} RKM_WS2_API;

static RKM_WS2_API g_Ws2;
static SRWLOCK g_Ws2Lock = SRWLOCK_INIT;

typedef struct _RADEONKMT_PROXY_BO
{
    uint32_t Handle;
    uint64_t Size;
    uint8_t *ShadowPtr;
    uint8_t *PrevCopy;
    BOOL     Mapped;
    BOOL     CpuWritable;
    BOOL     GpuWritten;
    BOOL     HostHasData;
    BOOL     PrevCopyValid;
    BOOL     HostReadBaselineValid;
} RADEONKMT_PROXY_BO;

typedef struct _RADEONKMT_SESSION
{
    LONG RefCount;
    BOOL IsProxy;
    LUID Luid;
    D3DKMT_HANDLE Adapter;
    D3DKMT_HANDLE Device;
    RADEON_ESCAPE_INFO Info;

    /* Proxy transport state (valid when IsProxy == TRUE) */
    CRITICAL_SECTION IoLock;
    RKM_SOCKET ProxySock;
    RADEONKMT_PROXY_BO *ProxyBos;
    size_t ProxyBoCap;
    uint8_t *RpcScratch;
    size_t RpcScratchCap;
    uint8_t *PreadScratch;
    size_t PreadScratchCap;
    BOOL PreadDiffUnsupported;
} RADEONKMT_SESSION;

typedef struct _RADEONKMT_MAPPING
{
    void *Address;
    size_t Length;
    uint32_t ProxyHandle;
    RADEONKMT_SESSION *Session;
} RADEONKMT_MAPPING;

static RADEONKMT_SESSION *RadeonKmtFds[RADEONKMT_MAX_FDS];
static RADEONKMT_MAPPING RadeonKmtMappings[RADEONKMT_MAX_MAPPINGS];
static SRWLOCK RadeonKmtLock = SRWLOCK_INIT;

static int
RadeonKmtErrno(LONG LinuxError)
{
    switch (LinuxError)
    {
        case 1: return EPERM;
        case 2: return ENOENT;
        case 3: return ESRCH;
        case 4: return EINTR;
        case 5: return EIO;
        case 6: return ENXIO;
        case 7: return E2BIG;
        case 8: return ENOEXEC;
        case 9: return EBADF;
        case 11: return EAGAIN;
        case 12: return ENOMEM;
        case 13: return EACCES;
        case 14: return EFAULT;
        case 16: return EBUSY;
        case 17: return EEXIST;
        case 19: return ENODEV;
        case 22: return EINVAL;
        case 24: return EMFILE;
        case 25: return ENOTTY;
        case 28: return ENOSPC;
        case 32: return EPIPE;
        case 34: return ERANGE;
        case 35: return EDEADLK;
        case 36: return ENAMETOOLONG;
        case 38: return ENOSYS;
        case 39: return ENOTEMPTY;
        case 75: return EOVERFLOW;
        case 95: return EOPNOTSUPP;
        case 110: return ETIMEDOUT;
        case 114: return EALREADY;
        case 125: return ECANCELED;
        case 512: return EINTR;
        default: return EIO;
    }
}

static int
RadeonKmtSetError(LONG LinuxError)
{
    errno = RadeonKmtErrno(LinuxError);
    return -1;
}

/* ============================================================================
 * Dynamic WinSock2 + Proxy Wire Helpers
 * ============================================================================ */

static BOOL
RadeonKmtEnsureWs2(void)
{
    HMODULE Mod;
    uint8_t WsaBuf[512];

    AcquireSRWLockExclusive(&g_Ws2Lock);
    if (g_Ws2.Initialized)
    {
        BOOL Ok = g_Ws2.Available;
        ReleaseSRWLockExclusive(&g_Ws2Lock);
        return Ok;
    }
    g_Ws2.Initialized = TRUE;

    Mod = LoadLibraryA("ws2_32.dll");
    if (Mod)
    {
        g_Ws2.WSAStartup = (void *)GetProcAddress(Mod, "WSAStartup");
        g_Ws2.socket = (void *)GetProcAddress(Mod, "socket");
        g_Ws2.closesocket = (void *)GetProcAddress(Mod, "closesocket");
        g_Ws2.connect = (void *)GetProcAddress(Mod, "connect");
        g_Ws2.send = (void *)GetProcAddress(Mod, "send");
        g_Ws2.recv = (void *)GetProcAddress(Mod, "recv");
        g_Ws2.select = (void *)GetProcAddress(Mod, "select");
        g_Ws2.ioctlsocket = (void *)GetProcAddress(Mod, "ioctlsocket");
        g_Ws2.setsockopt = (void *)GetProcAddress(Mod, "setsockopt");
        g_Ws2.inet_addr = (void *)GetProcAddress(Mod, "inet_addr");
        g_Ws2.htons = (void *)GetProcAddress(Mod, "htons");
        g_Ws2.WSAGetLastError = (void *)GetProcAddress(Mod, "WSAGetLastError");

        if (g_Ws2.WSAStartup && g_Ws2.socket && g_Ws2.closesocket &&
            g_Ws2.connect && g_Ws2.send && g_Ws2.recv && g_Ws2.select &&
            g_Ws2.ioctlsocket && g_Ws2.setsockopt && g_Ws2.inet_addr &&
            g_Ws2.htons && g_Ws2.WSAGetLastError)
        {
            memset(WsaBuf, 0, sizeof(WsaBuf));
            if (g_Ws2.WSAStartup(0x0202, WsaBuf) == 0)
                g_Ws2.Available = TRUE;
        }
    }

    {
        BOOL Ok = g_Ws2.Available;
        ReleaseSRWLockExclusive(&g_Ws2Lock);
        return Ok;
    }
}

static BOOL
RadeonKmtReadProxyEndpoint(char HostOut[64], uint16_t *PortOut)
{
    char EnvBuf[128];
    DWORD Len;
    const char *Spec = NULL;

    strcpy(HostOut, RDP_DEFAULT_HOST_IP);
    *PortOut = (uint16_t)RDP_DEFAULT_PORT;

    Len = GetEnvironmentVariableA("LIBERNT_RADEON_PROXY", EnvBuf, sizeof(EnvBuf));
    if (Len > 0 && Len < sizeof(EnvBuf))
    {
        if (_stricmp(EnvBuf, "0") == 0 || _stricmp(EnvBuf, "off") == 0 ||
            _stricmp(EnvBuf, "none") == 0 || _stricmp(EnvBuf, "disable") == 0)
            return FALSE;
        Spec = EnvBuf;
    }
    else
    {
        /* Optional registry override via dynamic advapi32 lookup (keeps zero static import) */
        HMODULE Adv = LoadLibraryA("advapi32.dll");
        if (Adv)
        {
            typedef LONG (WINAPI *PFN_RegOpenKeyExA)(HKEY, LPCSTR, DWORD, DWORD, PHKEY);
            typedef LONG (WINAPI *PFN_RegQueryValueExA)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
            typedef LONG (WINAPI *PFN_RegCloseKey)(HKEY);
            PFN_RegOpenKeyExA pOpen = (PFN_RegOpenKeyExA)(void *)GetProcAddress(Adv, "RegOpenKeyExA");
            PFN_RegQueryValueExA pQuery = (PFN_RegQueryValueExA)(void *)GetProcAddress(Adv, "RegQueryValueExA");
            PFN_RegCloseKey pClose = (PFN_RegCloseKey)(void *)GetProcAddress(Adv, "RegCloseKey");
            HKEY Key = NULL;
            if (pOpen && pQuery && pClose &&
                pOpen((HKEY)(ULONG_PTR)0x80000002u, "SOFTWARE\\LiberNT\\RadeonProxy", 0, 0x20019u, &Key) == 0)
            {
                DWORD Disabled = 0, Type = 0, Sz = sizeof(Disabled);
                if (pQuery(Key, "Disabled", NULL, &Type, (LPBYTE)&Disabled, &Sz) == 0 &&
                    Type == 4 && Disabled != 0)
                {
                    pClose(Key);
                    return FALSE;
                }
                Sz = sizeof(EnvBuf) - 1;
                if (pQuery(Key, "Endpoint", NULL, &Type, (LPBYTE)EnvBuf, &Sz) == 0 &&
                    Type == 1 && Sz > 0)
                {
                    EnvBuf[Sz] = '\0';
                    Spec = EnvBuf;
                }
                pClose(Key);
            }
        }
    }

    if (Spec && Spec[0])
    {
        const char *Colon = strchr(Spec, ':');
        if (Colon)
        {
            size_t HLen = (size_t)(Colon - Spec);
            if (HLen > 0 && HLen < 64)
            {
                memcpy(HostOut, Spec, HLen);
                HostOut[HLen] = '\0';
            }
            int P = atoi(Colon + 1);
            if (P > 0 && P <= 65535)
                *PortOut = (uint16_t)P;
        }
        else if (strlen(Spec) < 64)
        {
            strcpy(HostOut, Spec);
        }
    }
    return TRUE;
}

static RKM_SOCKET
RadeonKmtProxyConnect(const char *HostIp, uint16_t Port)
{
    RKM_SOCKET Sock;
    RKM_SOCKADDR_IN Addr;
    uint32_t Ip;
    unsigned long NonBlock = 1;
    int One = 1;
    DWORD TimeoutMs = 15000;
    int Rc;

    if (!RadeonKmtEnsureWs2())
        return RKM_INVALID_SOCKET;

    Ip = g_Ws2.inet_addr(HostIp);
    if (Ip == RKM_INADDR_NONE)
        return RKM_INVALID_SOCKET;

    Sock = g_Ws2.socket(RKM_AF_INET, RKM_SOCK_STREAM, RKM_IPPROTO_TCP);
    if (Sock == RKM_INVALID_SOCKET)
        return RKM_INVALID_SOCKET;

    g_Ws2.ioctlsocket(Sock, (long)RKM_FIONBIO, &NonBlock);

    memset(&Addr, 0, sizeof(Addr));
    Addr.sin_family = RKM_AF_INET;
    Addr.sin_port = g_Ws2.htons(Port);
    Addr.sin_addr = Ip;

    Rc = g_Ws2.connect(Sock, &Addr, (int)sizeof(Addr));
    if (Rc != 0)
    {
        int WsaErr = g_Ws2.WSAGetLastError();
        if (WsaErr != RKM_WSAEWOULDBLOCK && WsaErr != RKM_WSAEINPROGRESS)
        {
            g_Ws2.closesocket(Sock);
            return RKM_INVALID_SOCKET;
        }
        RKM_FD_SET WSet, ESet;
        RKM_TIMEVAL Tv;
        WSet.fd_count = 1;
        WSet.fd_array[0] = Sock;
        ESet.fd_count = 1;
        ESet.fd_array[0] = Sock;
        Tv.tv_sec = 0;
        Tv.tv_usec = 300000; /* 300 ms fast-fail */
        Rc = g_Ws2.select(0, NULL, &WSet, &ESet, &Tv);
        if (Rc <= 0 || ESet.fd_count > 0 || WSet.fd_count == 0)
        {
            g_Ws2.closesocket(Sock);
            return RKM_INVALID_SOCKET;
        }
    }

    NonBlock = 0;
    g_Ws2.ioctlsocket(Sock, (long)RKM_FIONBIO, &NonBlock);
    g_Ws2.setsockopt(Sock, RKM_IPPROTO_TCP, RKM_TCP_NODELAY, (const char *)&One, sizeof(One));
    g_Ws2.setsockopt(Sock, RKM_SOL_SOCKET, RKM_SO_RCVTIMEO, (const char *)&TimeoutMs, sizeof(TimeoutMs));
    g_Ws2.setsockopt(Sock, RKM_SOL_SOCKET, RKM_SO_SNDTIMEO, (const char *)&TimeoutMs, sizeof(TimeoutMs));
    return Sock;
}

static BOOL
RadeonKmtSendExact(RKM_SOCKET Sock, const void *Buf, size_t Len)
{
    const char *P = (const char *)Buf;
    while (Len > 0)
    {
        int Chunk = (Len > 0x100000u) ? 0x100000 : (int)Len;
        int N = g_Ws2.send(Sock, P, Chunk, 0);
        if (N <= 0)
            return FALSE;
        P += N;
        Len -= (size_t)N;
    }
    return TRUE;
}

static BOOL
RadeonKmtRecvExact(RKM_SOCKET Sock, void *Buf, size_t Len)
{
    char *P = (char *)Buf;
    while (Len > 0)
    {
        int Chunk = (Len > 0x100000u) ? 0x100000 : (int)Len;
        int N = g_Ws2.recv(Sock, P, Chunk, 0);
        if (N <= 0)
            return FALSE;
        P += N;
        Len -= (size_t)N;
    }
    return TRUE;
}

static int
RadeonKmtProxyRpcLocked(RADEONKMT_SESSION *Session,
                        uint16_t Cmd,
                        const void *ReqData,
                        uint32_t ReqLen,
                        const void *ReqExtra,
                        uint32_t ReqExtraLen,
                        void *RepBuf,
                        uint32_t RepCap,
                        uint32_t *RepLenOut)
{
    RdpHeader Hdr;
    uint32_t TotalReq;

    if (RepLenOut)
        *RepLenOut = 0;

    if (Session->ProxySock == RKM_INVALID_SOCKET)
        return -EIO;
    if (ReqLen > RDP_MAX_PAYLOAD || ReqExtraLen > RDP_MAX_PAYLOAD - ReqLen)
        return -EINVAL;
    TotalReq = ReqLen + ReqExtraLen;

    Hdr.magic = RDP_MAGIC;
    Hdr.version = RDP_VERSION;
    Hdr.cmd = Cmd;
    Hdr.status = 0;
    Hdr.payload_len = TotalReq;

    if (!RadeonKmtSendExact(Session->ProxySock, &Hdr, sizeof(Hdr)) ||
        (ReqLen > 0 && !RadeonKmtSendExact(Session->ProxySock, ReqData, ReqLen)) ||
        (ReqExtraLen > 0 && !RadeonKmtSendExact(Session->ProxySock, ReqExtra, ReqExtraLen)))
    {
        g_Ws2.closesocket(Session->ProxySock);
        Session->ProxySock = RKM_INVALID_SOCKET;
        return -EIO;
    }

    if (!RadeonKmtRecvExact(Session->ProxySock, &Hdr, sizeof(Hdr)) ||
        Hdr.magic != RDP_MAGIC || Hdr.version != RDP_VERSION || Hdr.cmd != Cmd ||
        Hdr.payload_len > RDP_MAX_PAYLOAD)
    {
        g_Ws2.closesocket(Session->ProxySock);
        Session->ProxySock = RKM_INVALID_SOCKET;
        return -EIO;
    }

    if (Hdr.payload_len > 0)
    {
        if (RepBuf && Hdr.payload_len <= RepCap)
        {
            if (!RadeonKmtRecvExact(Session->ProxySock, RepBuf, Hdr.payload_len))
            {
                g_Ws2.closesocket(Session->ProxySock);
                Session->ProxySock = RKM_INVALID_SOCKET;
                return -EIO;
            }
            if (RepLenOut)
                *RepLenOut = Hdr.payload_len;
        }
        else
        {
            /* Drain unexpected/oversized payload to keep stream aligned, then fail */
            uint8_t Drain[1024];
            uint32_t Rem = Hdr.payload_len;
            while (Rem > 0)
            {
                uint32_t Take = (Rem > sizeof(Drain)) ? sizeof(Drain) : Rem;
                if (!RadeonKmtRecvExact(Session->ProxySock, Drain, Take))
                {
                    g_Ws2.closesocket(Session->ProxySock);
                    Session->ProxySock = RKM_INVALID_SOCKET;
                    return -EIO;
                }
                Rem -= Take;
            }
            return -EOVERFLOW;
        }
    }

    return Hdr.status;
}

static RADEONKMT_PROXY_BO *
RadeonKmtProxyBoFindLocked(RADEONKMT_SESSION *Session, uint32_t Handle)
{
    size_t i;
    if (!Handle)
        return NULL;
    for (i = 0; i < Session->ProxyBoCap; ++i)
    {
        if (Session->ProxyBos[i].Handle == Handle)
            return &Session->ProxyBos[i];
    }
    return NULL;
}

static RADEONKMT_PROXY_BO *
RadeonKmtProxyBoAddLocked(RADEONKMT_SESSION *Session, uint32_t Handle, uint64_t Size)
{
    size_t i, NewCap;
    RADEONKMT_PROXY_BO *Bo = RadeonKmtProxyBoFindLocked(Session, Handle);
    if (Bo)
    {
        Bo->Size = Size;
        return Bo;
    }
    for (i = 0; i < Session->ProxyBoCap; ++i)
    {
        if (Session->ProxyBos[i].Handle == 0)
        {
            memset(&Session->ProxyBos[i], 0, sizeof(Session->ProxyBos[i]));
            Session->ProxyBos[i].Handle = Handle;
            Session->ProxyBos[i].Size = Size;
            return &Session->ProxyBos[i];
        }
    }
    if (Session->ProxyBoCap >= RADEONKMT_PROXY_MAX_BOS)
        return NULL;
    NewCap = Session->ProxyBoCap ? Session->ProxyBoCap * 2 : 128;
    if (NewCap > RADEONKMT_PROXY_MAX_BOS)
        NewCap = RADEONKMT_PROXY_MAX_BOS;
    {
        RADEONKMT_PROXY_BO *Nb = (RADEONKMT_PROXY_BO *)realloc(
            Session->ProxyBos, NewCap * sizeof(RADEONKMT_PROXY_BO));
        if (!Nb)
            return NULL;
        memset(Nb + Session->ProxyBoCap, 0,
               (NewCap - Session->ProxyBoCap) * sizeof(RADEONKMT_PROXY_BO));
        Session->ProxyBos = Nb;
        Bo = &Session->ProxyBos[Session->ProxyBoCap];
        Session->ProxyBoCap = NewCap;
        Bo->Handle = Handle;
        Bo->Size = Size;
        return Bo;
    }
}

static void
RadeonKmtProxyBoFreeShadowLocked(RADEONKMT_PROXY_BO *Bo)
{
    if (Bo->ShadowPtr)
    {
        VirtualFree(Bo->ShadowPtr, 0, MEM_RELEASE);
        Bo->ShadowPtr = NULL;
    }
    if (Bo->PrevCopy)
    {
        VirtualFree(Bo->PrevCopy, 0, MEM_RELEASE);
        Bo->PrevCopy = NULL;
    }
    Bo->Mapped = FALSE;
    Bo->CpuWritable = FALSE;
    Bo->PrevCopyValid = FALSE;
    Bo->HostReadBaselineValid = FALSE;
    if (Bo->HostHasData)
        Bo->GpuWritten = TRUE;
}

static int
RadeonKmtProxyPwriteRangeLocked(RADEONKMT_SESSION *Session,
                                uint32_t Handle,
                                uint64_t Offset,
                                const uint8_t *Data,
                                uint64_t Len)
{
    while (Len > 0)
    {
        uint32_t Chunk = (Len > RDP_IO_CHUNK_SIZE) ? RDP_IO_CHUNK_SIZE : (uint32_t)Len;
        RdpBoIoReq Req;
        int Rc;

        Req.handle = Handle;
        Req.length = Chunk;
        Req.offset = Offset;
        Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_BO_PWRITE,
                                     &Req, sizeof(Req),
                                     Data, Chunk,
                                     NULL, 0, NULL);
        if (Rc < 0)
            return Rc;
        Offset += Chunk;
        Data += Chunk;
        Len -= Chunk;
    }
    return 0;
}

static int
RadeonKmtProxyPreadRangeLocked(RADEONKMT_SESSION *Session,
                               uint32_t Handle,
                               uint64_t Offset,
                               uint8_t *Data,
                               uint64_t Len)
{
    while (Len > 0)
    {
        uint32_t Chunk = (Len > RDP_IO_CHUNK_SIZE) ? RDP_IO_CHUNK_SIZE : (uint32_t)Len;
        uint32_t Got = 0;
        RdpBoIoReq Req;
        int Rc;

        Req.handle = Handle;
        Req.length = Chunk;
        Req.offset = Offset;
        Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_BO_PREAD,
                                     &Req, sizeof(Req),
                                     NULL, 0,
                                     Data, Chunk, &Got);
        if (Rc < 0)
            return Rc;
        if (Got != Chunk)
            return -EIO;
        Offset += Chunk;
        Data += Chunk;
        Len -= Chunk;
    }
    return 0;
}

/* Flush CPU-dirty 4 KiB blocks of a mapped proxy BO to the host HD 6450 BO. */
static int
RadeonKmtProxyFlushBoLocked(RADEONKMT_SESSION *Session, RADEONKMT_PROXY_BO *Bo)
{
    if (!Bo || !Bo->Mapped || !Bo->ShadowPtr || !Bo->CpuWritable || Bo->Size == 0)
        return 0;

    if (Bo->PrevCopy && Bo->PrevCopyValid)
    {
        uint64_t Off = 0;
        while (Off < Bo->Size)
        {
            uint64_t Blk = Bo->Size - Off;
            if (Blk > RADEONKMT_DIFF_BLOCK_SIZE)
                Blk = RADEONKMT_DIFF_BLOCK_SIZE;
            if (memcmp(Bo->ShadowPtr + Off, Bo->PrevCopy + Off, (size_t)Blk) == 0)
            {
                Off += Blk;
                continue;
            }
            /* Coalesce contiguous dirty blocks up to RDP_IO_CHUNK_SIZE */
            uint64_t Start = Off;
            Off += Blk;
            while (Off < Bo->Size && (Off - Start) < RDP_IO_CHUNK_SIZE)
            {
                uint64_t NextBlk = Bo->Size - Off;
                if (NextBlk > RADEONKMT_DIFF_BLOCK_SIZE)
                    NextBlk = RADEONKMT_DIFF_BLOCK_SIZE;
                if (memcmp(Bo->ShadowPtr + Off, Bo->PrevCopy + Off, (size_t)NextBlk) == 0)
                    break;
                Off += NextBlk;
            }
            uint64_t Span = Off - Start;
            int Rc = RadeonKmtProxyPwriteRangeLocked(Session, Bo->Handle, Start,
                                                     Bo->ShadowPtr + Start, Span);
            if (Rc < 0)
                return Rc;
            memcpy(Bo->PrevCopy + Start, Bo->ShadowPtr + Start, (size_t)Span);
            Bo->HostHasData = TRUE;
        }
        return 0;
    }

    {
        int Rc = RadeonKmtProxyPwriteRangeLocked(Session, Bo->Handle, 0,
                                                 Bo->ShadowPtr, Bo->Size);
        if (Rc == 0)
        {
            Bo->HostHasData = TRUE;
            if (Bo->PrevCopy)
            {
                memcpy(Bo->PrevCopy, Bo->ShadowPtr, (size_t)Bo->Size);
                Bo->PrevCopyValid = TRUE;
            }
        }
        return Rc;
    }
}

static BOOL
RadeonKmtDecodeRle32(const uint8_t *Src, size_t SrcLen, uint8_t *Dst, size_t DstLen)
{
    const uint8_t *P = Src;
    const uint8_t *End = Src + SrcLen;
    size_t OutBytes = 0;

    if ((SrcLen & 3u) != 0 || (DstLen & 3u) != 0 || DstLen > RDP_PREAD_DIFF_BLOCK)
        return FALSE;

    while (P < End)
    {
        uint32_t Ctrl = 0;
        uint32_t Count;

        if ((size_t)(End - P) < 4u)
            return FALSE;
        memcpy(&Ctrl, P, 4u);
        P += 4u;

        Count = Ctrl & 0x7FFFFFFFu;
        if (Count == 0 || Count > (DstLen - OutBytes) / 4u)
            return FALSE;

        if (Ctrl & 0x80000000u)
        {
            uint32_t Val = 0;
            uint32_t i;
            if ((size_t)(End - P) < 4u)
                return FALSE;
            memcpy(&Val, P, 4u);
            P += 4u;
            if ((((uintptr_t)(Dst + OutBytes)) & 3u) == 0)
            {
                uint32_t *Out32 = (uint32_t *)(void *)(Dst + OutBytes);
                for (i = 0; i < Count; ++i)
                    Out32[i] = Val;
                OutBytes += (size_t)Count * 4u;
            }
            else
            {
                for (i = 0; i < Count; ++i)
                {
                    memcpy(Dst + OutBytes, &Val, 4u);
                    OutBytes += 4u;
                }
            }
        }
        else
        {
            size_t Need = (size_t)Count * 4u;
            if ((size_t)(End - P) < Need)
                return FALSE;
            memcpy(Dst + OutBytes, P, Need);
            P += Need;
            OutBytes += Need;
        }
    }

    return (OutBytes == DstLen) ? TRUE : FALSE;
}

static int
RadeonKmtProxyPreadDiffRangeLocked(RADEONKMT_SESSION *Session,
                                   uint32_t Handle,
                                   uint64_t Offset,
                                   uint8_t *Data,
                                   uint8_t *PrevData,
                                   uint64_t Len,
                                   BOOL NoDiff)
{
    if (Session->PreadDiffUnsupported)
    {
        int Rc = RadeonKmtProxyPreadRangeLocked(Session, Handle, Offset, Data, Len);
        if (Rc == 0 && PrevData)
            memcpy(PrevData, Data, (size_t)Len);
        return Rc;
    }

    while (Len > 0)
    {
        uint32_t Chunk = (Len > RDP_IO_CHUNK_SIZE) ? RDP_IO_CHUNK_SIZE : (uint32_t)Len;
        size_t MaxBlocks = ((size_t)Chunk + RDP_PREAD_DIFF_BLOCK - 1u) / RDP_PREAD_DIFF_BLOCK;
        size_t WorstCap = (size_t)Chunk + MaxBlocks * sizeof(RdpPreadDiffBlock);
        uint32_t Got = 0;
        RdpBoPreadDiffReq Req;
        int Rc;

        if (WorstCap > Session->PreadScratchCap)
        {
            uint8_t *Nb = (uint8_t *)realloc(Session->PreadScratch, WorstCap);
            if (!Nb)
            {
                Rc = RadeonKmtProxyPreadRangeLocked(Session, Handle, Offset, Data, Len);
                if (Rc == 0 && PrevData)
                    memcpy(PrevData, Data, (size_t)Len);
                return Rc;
            }
            Session->PreadScratch = Nb;
            Session->PreadScratchCap = WorstCap;
        }

        Req.handle = Handle;
        Req.length = Chunk;
        Req.offset = Offset;
        Req.flags = NoDiff ? RDP_PREAD_DIFF_NO_DIFF : 0u;
        Req.pad = 0;

        Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_BO_PREAD_DIFF,
                                     &Req, sizeof(Req),
                                     NULL, 0,
                                     Session->PreadScratch, (uint32_t)WorstCap, &Got);
        if (Rc == -ENOTTY)
        {
            Session->PreadDiffUnsupported = TRUE;
            Rc = RadeonKmtProxyPreadRangeLocked(Session, Handle, Offset, Data, Len);
            if (Rc == 0 && PrevData)
                memcpy(PrevData, Data, (size_t)Len);
            return Rc;
        }
        if (Rc < 0)
            return Rc;

        {
            const uint8_t *P = Session->PreadScratch;
            const uint8_t *End = Session->PreadScratch + Got;
            while (P < End)
            {
                RdpPreadDiffBlock Blk;
                if ((size_t)(End - P) < sizeof(Blk))
                    return -EIO;
                memcpy(&Blk, P, sizeof(Blk));
                P += sizeof(Blk);

                if (Blk.raw_len == 0 || Blk.raw_len > RDP_PREAD_DIFF_BLOCK ||
                    Blk.rel_off > Chunk || (uint32_t)Blk.raw_len > Chunk - Blk.rel_off ||
                    (size_t)(End - P) < (size_t)Blk.enc_len)
                {
                    return -EIO;
                }

                if (Blk.mode == RDP_PREAD_BLK_RAW)
                {
                    if (Blk.enc_len != Blk.raw_len)
                        return -EIO;
                    memcpy(Data + Blk.rel_off, P, Blk.raw_len);
                }
                else if (Blk.mode == RDP_PREAD_BLK_RLE32)
                {
                    if (!RadeonKmtDecodeRle32(P, Blk.enc_len, Data + Blk.rel_off, Blk.raw_len))
                        return -EIO;
                }
                else
                {
                    return -EIO;
                }
                if (PrevData)
                    memcpy(PrevData + Blk.rel_off, Data + Blk.rel_off, Blk.raw_len);
                P += Blk.enc_len;
            }
        }

        Offset += Chunk;
        Data += Chunk;
        if (PrevData)
            PrevData += Chunk;
        Len -= Chunk;
    }
    return 0;
}

static int
RadeonKmtProxyRefreshBoLocked(RADEONKMT_SESSION *Session, RADEONKMT_PROXY_BO *Bo)
{
    int Rc;
    BOOL NoDiff;
    uint8_t *PrevSync = NULL;
    if (!Bo || !Bo->Mapped || !Bo->ShadowPtr || Bo->Size == 0)
        return 0;

    /* Preserve any dirty CPU-written sub-regions in slabs before refreshing */
    if (Bo->CpuWritable)
    {
        if (Bo->PrevCopy && Bo->PrevCopyValid)
        {
            Rc = RadeonKmtProxyFlushBoLocked(Session, Bo);
            if (Rc < 0)
                return Rc;
        }
        else
        {
            /* Unflushed CPU writes may diverge from host prev_read baseline */
            Bo->HostReadBaselineValid = FALSE;
        }
    }

    NoDiff = !Bo->HostReadBaselineValid;
    /* Only update PrevCopy incrementally when it already matches ShadowPtr;
     * read-only staging BOs never allocate PrevCopy at all (zero extra memcpy!). */
    if (Bo->PrevCopy && (NoDiff || Bo->PrevCopyValid))
        PrevSync = Bo->PrevCopy;

    Rc = RadeonKmtProxyPreadDiffRangeLocked(Session, Bo->Handle, 0,
                                            Bo->ShadowPtr, PrevSync, Bo->Size, NoDiff);
    if (Rc < 0)
    {
        Bo->HostReadBaselineValid = FALSE;
        return Rc;
    }
    if (Bo->PrevCopy)
    {
        if (!PrevSync)
            memcpy(Bo->PrevCopy, Bo->ShadowPtr, (size_t)Bo->Size);
        Bo->PrevCopyValid = TRUE;
    }
    if (!Session->PreadDiffUnsupported && Bo->Size <= RADEONKMT_DIFF_MAX_BO_SIZE)
        Bo->HostReadBaselineValid = TRUE;
    Bo->GpuWritten = FALSE;
    return 0;
}

static uint32_t
RadeonKmtInfoExpectedSize(uint32_t Req)
{
    switch (Req)
    {
        case RADEON_INFO_TIMESTAMP:
        case RADEON_INFO_NUM_BYTES_MOVED:
        case RADEON_INFO_VRAM_USAGE:
        case RADEON_INFO_GTT_USAGE:
            return 8;
        case RADEON_INFO_SI_TILE_MODE_ARRAY:
            return 128;
        case RADEON_INFO_CIK_MACROTILE_MODE_ARRAY:
            return 64;
        default:
            return 4;
    }
}

/* ============================================================================
 * Native D3DKMT Escape Helpers
 * ============================================================================ */

static void
RadeonKmtHeader(RADEON_ESCAPE_HEADER *Header, ULONG Command, ULONG Size)
{
    memset(Header, 0, Size);
    Header->Magic = RADEON_ESCAPE_MAGIC;
    Header->AbiVersion = RADEON_ESCAPE_ABI_VERSION;
    Header->Command = Command;
    Header->Size = Size;
}

static NTSTATUS
RadeonKmtEscape(D3DKMT_HANDLE Adapter, D3DKMT_HANDLE Device, void *Data, UINT Size)
{
    D3DKMT_ESCAPE Escape;

    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = Adapter;
    Escape.hDevice = Device;
    Escape.Type = D3DKMT_ESCAPE_DRIVERPRIVATE;
    Escape.Flags.NoAdapterSynchronization = 1;
    Escape.pPrivateDriverData = Data;
    Escape.PrivateDriverDataSize = Size;
    return D3DKMTEscape(&Escape);
}

static BOOL
RadeonKmtQueryAdapterInfo(D3DKMT_HANDLE Adapter, D3DKMT_HANDLE Device, RADEON_ESCAPE_INFO *Info)
{
    RadeonKmtHeader(&Info->Header, RADEON_ESCAPE_QUERY_INFO, sizeof(*Info));
    if (!NT_SUCCESS(RadeonKmtEscape(Adapter, Device, Info, sizeof(*Info))) || Info->Header.Status != 0)
        return FALSE;
    return Info->VendorId == 0x1002 && Info->DriverReady != 0;
}

/* ============================================================================
 * Session Management
 * ============================================================================ */

static RADEONKMT_SESSION *
RadeonKmtSessionAcquire(int Fd)
{
    RADEONKMT_SESSION *Session = NULL;

    if (Fd < RADEONKMT_FD_BASE || Fd >= RADEONKMT_FD_BASE + RADEONKMT_MAX_FDS)
        return NULL;

    AcquireSRWLockShared(&RadeonKmtLock);
    Session = RadeonKmtFds[Fd - RADEONKMT_FD_BASE];
    if (Session)
        InterlockedIncrement(&Session->RefCount);
    ReleaseSRWLockShared(&RadeonKmtLock);
    return Session;
}

static void
RadeonKmtSessionRelease(RADEONKMT_SESSION *Session)
{
    int Index;

    if (!Session)
        return;
    if (InterlockedDecrement(&Session->RefCount) != 0)
        return;

    AcquireSRWLockExclusive(&RadeonKmtLock);
    for (Index = 0; Index < RADEONKMT_MAX_MAPPINGS; ++Index)
    {
        if (RadeonKmtMappings[Index].Session == Session)
            memset(&RadeonKmtMappings[Index], 0, sizeof(RadeonKmtMappings[Index]));
    }
    ReleaseSRWLockExclusive(&RadeonKmtLock);

    if (Session->IsProxy)
    {
        size_t i;
        EnterCriticalSection(&Session->IoLock);
        for (i = 0; i < Session->ProxyBoCap; ++i)
        {
            if (Session->ProxyBos[i].Handle != 0)
                RadeonKmtProxyBoFreeShadowLocked(&Session->ProxyBos[i]);
        }
        free(Session->ProxyBos);
        Session->ProxyBos = NULL;
        free(Session->RpcScratch);
        Session->RpcScratch = NULL;
        free(Session->PreadScratch);
        Session->PreadScratch = NULL;
        Session->PreadScratchCap = 0;
        if (Session->ProxySock != RKM_INVALID_SOCKET)
        {
            g_Ws2.closesocket(Session->ProxySock);
            Session->ProxySock = RKM_INVALID_SOCKET;
        }
        LeaveCriticalSection(&Session->IoLock);
        DeleteCriticalSection(&Session->IoLock);
    }
    else
    {
        D3DKMT_DESTROYDEVICE Destroy = { Session->Device };
        D3DKMT_CLOSEADAPTER Close = { Session->Adapter };
        D3DKMTDestroyDevice(&Destroy);
        D3DKMTCloseAdapter(&Close);
    }
    free(Session);
}

static int
RadeonKmtInstallSession(RADEONKMT_SESSION *Session)
{
    int Index;

    AcquireSRWLockExclusive(&RadeonKmtLock);
    for (Index = 0; Index < RADEONKMT_MAX_FDS; ++Index)
    {
        if (!RadeonKmtFds[Index])
        {
            RadeonKmtFds[Index] = Session;
            ReleaseSRWLockExclusive(&RadeonKmtLock);
            return RADEONKMT_FD_BASE + Index;
        }
    }
    ReleaseSRWLockExclusive(&RadeonKmtLock);
    return -1;
}

static int
RadeonKmtOpenProxy(void)
{
    char HostIp[64];
    uint16_t Port = RDP_DEFAULT_PORT;
    RKM_SOCKET Sock;
    RADEONKMT_SESSION *Session;
    RdpPingReply Ping;
    uint32_t RepLen = 0;
    int Rc, Fd;

    if (!RadeonKmtReadProxyEndpoint(HostIp, &Port))
        return -1;

    Sock = RadeonKmtProxyConnect(HostIp, Port);
    if (Sock == RKM_INVALID_SOCKET)
        return -1;

    Session = (RADEONKMT_SESSION *)calloc(1, sizeof(*Session));
    if (!Session)
    {
        g_Ws2.closesocket(Sock);
        return -1;
    }

    Session->RefCount = 1;
    Session->IsProxy = TRUE;
    Session->ProxySock = Sock;
    InitializeCriticalSection(&Session->IoLock);

    EnterCriticalSection(&Session->IoLock);
    memset(&Ping, 0, sizeof(Ping));
    Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_PING,
                                 NULL, 0, NULL, 0,
                                 &Ping, sizeof(Ping), &RepLen);
    LeaveCriticalSection(&Session->IoLock);

    if (Rc < 0 || RepLen != sizeof(Ping) || Ping.vendor_id != 0x1002 || Ping.device_id == 0)
    {
        RadeonKmtSessionRelease(Session);
        return -1;
    }

    Session->Info.VendorId = Ping.vendor_id;
    Session->Info.DeviceId = Ping.device_id;
    Session->Info.VramSize = Ping.vram_size;
    Session->Info.GttSize = Ping.gtt_size;
    Session->Info.DriverReady = 1;

    Fd = RadeonKmtInstallSession(Session);
    if (Fd < 0)
    {
        RadeonKmtSessionRelease(Session);
        return -1;
    }
    return Fd;
}

static int
RadeonKmtOpenInternal(BOOL FilterLuid, LUID TargetLuid)
{
    D3DKMT_ENUMADAPTERS2 EnumArgs;
    D3DKMT_ADAPTERINFO Adapters[16];
    ULONG Index;
    int Fd = -1;

    memset(&EnumArgs, 0, sizeof(EnumArgs));
    memset(Adapters, 0, sizeof(Adapters));
    EnumArgs.NumAdapters = sizeof(Adapters) / sizeof(Adapters[0]);
    EnumArgs.pAdapters = Adapters;

    if (NT_SUCCESS(D3DKMTEnumAdapters2(&EnumArgs)))
    {
        for (Index = 0; Index < EnumArgs.NumAdapters && Index < (sizeof(Adapters) / sizeof(Adapters[0])); ++Index)
        {
            D3DKMT_HANDLE Adapter = Adapters[Index].hAdapter;
            RADEON_ESCAPE_INFO Info;
            BOOL KeepAdapter = FALSE;

            if (Fd < 0 &&
                (!FilterLuid ||
                 (Adapters[Index].AdapterLuid.LowPart == TargetLuid.LowPart &&
                  Adapters[Index].AdapterLuid.HighPart == TargetLuid.HighPart)))
            {
                if (RadeonKmtQueryAdapterInfo(Adapter, 0, &Info))
                {
                    D3DKMT_CREATEDEVICE CreateDev;
                    memset(&CreateDev, 0, sizeof(CreateDev));
                    CreateDev.hAdapter = Adapter;
                    if (NT_SUCCESS(D3DKMTCreateDevice(&CreateDev)))
                    {
                        RADEONKMT_SESSION *Session = (RADEONKMT_SESSION *)calloc(1, sizeof(*Session));
                        if (Session)
                        {
                            Session->RefCount = 1;
                            Session->IsProxy = FALSE;
                            Session->Luid = Adapters[Index].AdapterLuid;
                            Session->Adapter = Adapter;
                            Session->Device = CreateDev.hDevice;
                            Session->Info = Info;
                            Fd = RadeonKmtInstallSession(Session);
                            if (Fd >= 0)
                            {
                                KeepAdapter = TRUE;
                            }
                            else
                            {
                                D3DKMT_DESTROYDEVICE Destroy = { CreateDev.hDevice };
                                D3DKMTDestroyDevice(&Destroy);
                                free(Session);
                            }
                        }
                        else
                        {
                            D3DKMT_DESTROYDEVICE Destroy = { CreateDev.hDevice };
                            D3DKMTDestroyDevice(&Destroy);
                        }
                    }
                }
            }

            if (!KeepAdapter)
            {
                D3DKMT_CLOSEADAPTER Close = { Adapter };
                D3DKMTCloseAdapter(&Close);
            }
        }
    }

    /* Priority 2: No-reboot KVM host radeon-drm-proxy fallback */
    if (Fd < 0)
        Fd = RadeonKmtOpenProxy();

    if (Fd < 0)
        errno = ENODEV;
    return Fd;
}

int
radeonkmt_open_primary(void)
{
    LUID Zero = { 0, 0 };
    return RadeonKmtOpenInternal(FALSE, Zero);
}

int
radeonkmt_open_luid(uint64_t luid64)
{
    LUID Luid;
    memcpy(&Luid, &luid64, sizeof(Luid));
    return RadeonKmtOpenInternal(TRUE, Luid);
}

int
radeonkmt_dup(int fd)
{
    RADEONKMT_SESSION *Session = RadeonKmtSessionAcquire(fd);
    int NewFd;

    if (!Session)
    {
        errno = EBADF;
        return -1;
    }

    NewFd = RadeonKmtInstallSession(Session);
    if (NewFd < 0)
    {
        RadeonKmtSessionRelease(Session);
        errno = EMFILE;
        return -1;
    }
    return NewFd;
}

int
radeonkmt_close(int fd)
{
    RADEONKMT_SESSION *Session = NULL;

    if (fd < RADEONKMT_FD_BASE || fd >= RADEONKMT_FD_BASE + RADEONKMT_MAX_FDS)
    {
        errno = EBADF;
        return -1;
    }

    AcquireSRWLockExclusive(&RadeonKmtLock);
    Session = RadeonKmtFds[fd - RADEONKMT_FD_BASE];
    RadeonKmtFds[fd - RADEONKMT_FD_BASE] = NULL;
    ReleaseSRWLockExclusive(&RadeonKmtLock);

    if (!Session)
    {
        errno = EBADF;
        return -1;
    }

    RadeonKmtSessionRelease(Session);
    return 0;
}

int
radeonkmt_is_fd(int fd)
{
    return (fd >= RADEONKMT_FD_BASE && fd < RADEONKMT_FD_BASE + RADEONKMT_MAX_FDS) ? 1 : 0;
}

int
radeonkmt_is_proxy(int fd)
{
    RADEONKMT_SESSION *Session = RadeonKmtSessionAcquire(fd);
    int IsProxy = 0;
    if (Session)
    {
        IsProxy = Session->IsProxy ? 1 : 0;
        RadeonKmtSessionRelease(Session);
    }
    return IsProxy;
}

int
radeonkmt_is_available(void)
{
    int Fd = radeonkmt_open_primary();
    if (Fd < 0)
        return 0;
    radeonkmt_close(Fd);
    return 1;
}

/* ============================================================================
 * Proxy IOCTL Dispatcher
 * ============================================================================ */

static int
RadeonKmtProxyCsLocked(RADEONKMT_SESSION *Session, struct drm_radeon_cs *Cs)
{
    const uint64_t *ChunkPtrs;
    uint32_t i;
    size_t TotalBytes = sizeof(RdpCsReqHeader);
    uint8_t *Out;
    RdpCsReqHeader ReqHdr;
    RdpCsReply Rep;
    uint32_t RepLen = 0;
    int Rc;

    if (!Cs || Cs->num_chunks == 0 || Cs->num_chunks > RDP_MAX_CS_CHUNKS || !Cs->chunks)
        return -EINVAL;

    ChunkPtrs = (const uint64_t *)(uintptr_t)Cs->chunks;

    /* Pass 1: Flush dirty CPU-mapped BOs in reloc list and compute wire payload size */
    for (i = 0; i < Cs->num_chunks; ++i)
    {
        const struct drm_radeon_cs_chunk *Ch =
            (const struct drm_radeon_cs_chunk *)(uintptr_t)ChunkPtrs[i];
        size_t DataBytes;
        if (!Ch || Ch->length_dw > (RDP_MAX_PAYLOAD / 4u))
            return -EINVAL;
        DataBytes = (size_t)Ch->length_dw * 4u;
        if (DataBytes > 0 && !Ch->chunk_data)
            return -EFAULT;
        if (TotalBytes > RDP_MAX_PAYLOAD - sizeof(RdpCsChunkHeader) - DataBytes)
            return -E2BIG;
        TotalBytes += sizeof(RdpCsChunkHeader) + DataBytes;

        if (Ch->chunk_id == RADEON_CHUNK_ID_RELOCS)
        {
            const struct drm_radeon_cs_reloc *Relocs =
                (const struct drm_radeon_cs_reloc *)(uintptr_t)Ch->chunk_data;
            size_t Count = DataBytes / sizeof(*Relocs);
            size_t r;
            for (r = 0; r < Count; ++r)
            {
                RADEONKMT_PROXY_BO *Bo = RadeonKmtProxyBoFindLocked(Session, Relocs[r].handle);
                if (Bo && Bo->Mapped && Bo->CpuWritable)
                {
                    Rc = RadeonKmtProxyFlushBoLocked(Session, Bo);
                    if (Rc < 0)
                        return Rc;
                }
            }
        }
    }

    if (TotalBytes > Session->RpcScratchCap)
    {
        uint8_t *Nb = (uint8_t *)realloc(Session->RpcScratch, TotalBytes);
        if (!Nb)
            return -ENOMEM;
        Session->RpcScratch = Nb;
        Session->RpcScratchCap = TotalBytes;
    }

    Out = Session->RpcScratch;
    ReqHdr.num_chunks = Cs->num_chunks;
    ReqHdr.cs_id = Cs->cs_id;
    memcpy(Out, &ReqHdr, sizeof(ReqHdr));
    Out += sizeof(ReqHdr);

    for (i = 0; i < Cs->num_chunks; ++i)
    {
        const struct drm_radeon_cs_chunk *Ch =
            (const struct drm_radeon_cs_chunk *)(uintptr_t)ChunkPtrs[i];
        RdpCsChunkHeader ChHdr;
        size_t DataBytes = (size_t)Ch->length_dw * 4u;
        ChHdr.chunk_id = Ch->chunk_id;
        ChHdr.length_dw = Ch->length_dw;
        memcpy(Out, &ChHdr, sizeof(ChHdr));
        Out += sizeof(ChHdr);
        if (DataBytes > 0)
        {
            memcpy(Out, (const void *)(uintptr_t)Ch->chunk_data, DataBytes);
            Out += DataBytes;
        }
    }

    memset(&Rep, 0, sizeof(Rep));
    Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_CS,
                                 Session->RpcScratch, (uint32_t)TotalBytes,
                                 NULL, 0,
                                 &Rep, sizeof(Rep), &RepLen);
    if (Rc < 0)
        return Rc;

    if (RepLen == sizeof(Rep))
        Cs->cs_id = Rep.cs_id;

    /* Pass 2: Mark all GPU-written BOs so subsequent CPU map/wait refreshes them */
    for (i = 0; i < Cs->num_chunks; ++i)
    {
        const struct drm_radeon_cs_chunk *Ch =
            (const struct drm_radeon_cs_chunk *)(uintptr_t)ChunkPtrs[i];
        if (Ch->chunk_id == RADEON_CHUNK_ID_RELOCS)
        {
            const struct drm_radeon_cs_reloc *Relocs =
                (const struct drm_radeon_cs_reloc *)(uintptr_t)Ch->chunk_data;
            size_t Count = ((size_t)Ch->length_dw * 4u) / sizeof(*Relocs);
            size_t r;
            for (r = 0; r < Count; ++r)
            {
                if (Relocs[r].write_domain != 0)
                {
                    RADEONKMT_PROXY_BO *Bo = RadeonKmtProxyBoFindLocked(Session, Relocs[r].handle);
                    if (Bo)
                    {
                        Bo->GpuWritten = TRUE;
                        Bo->HostHasData = TRUE;
                        Bo->PrevCopyValid = FALSE;
                    }
                }
            }
        }
    }
    return 0;
}

static int
RadeonKmtProxyIoctl(RADEONKMT_SESSION *Session, unsigned long Request, void *Arg)
{
    unsigned long Nr = _IOC_NR(Request);
    uint32_t RepLen = 0;
    int Rc = -ENOTTY;

    EnterCriticalSection(&Session->IoLock);

    switch (Nr)
    {
        case 0x00: /* DRM_IOCTL_VERSION */
        {
            struct drm_version *Dv = (struct drm_version *)Arg;
            RdpVersionReply Rep;
            if (!Dv) { Rc = -EFAULT; break; }
            memset(&Rep, 0, sizeof(Rep));
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_VERSION,
                                         NULL, 0, NULL, 0,
                                         &Rep, sizeof(Rep), &RepLen);
            if (Rc == 0 && RepLen == sizeof(Rep))
            {
                Dv->version_major = Rep.version_major;
                Dv->version_minor = Rep.version_minor;
                Dv->version_patchlevel = Rep.version_patchlevel;
                if (Dv->name && Dv->name_len > 0)
                {
                    size_t N = strlen(Rep.name);
                    if (N >= Dv->name_len) N = Dv->name_len - 1;
                    memcpy(Dv->name, Rep.name, N);
                    Dv->name[N] = '\0';
                    Dv->name_len = N;
                }
                if (Dv->date && Dv->date_len > 0)
                {
                    size_t N = strlen(Rep.date);
                    if (N >= Dv->date_len) N = Dv->date_len - 1;
                    memcpy(Dv->date, Rep.date, N);
                    Dv->date[N] = '\0';
                    Dv->date_len = N;
                }
                if (Dv->desc && Dv->desc_len > 0)
                {
                    size_t N = strlen(Rep.desc);
                    if (N >= Dv->desc_len) N = Dv->desc_len - 1;
                    memcpy(Dv->desc, Rep.desc, N);
                    Dv->desc[N] = '\0';
                    Dv->desc_len = N;
                }
            }
            break;
        }

        case DRM_COMMAND_BASE + DRM_RADEON_INFO:
        {
            struct drm_radeon_info *Info = (struct drm_radeon_info *)Arg;
            RdpInfoReq Req;
            uint8_t OutBuf[RDP_MAX_INFO_BYTES];
            uint32_t ExpSz;
            if (!Info || !Info->value) { Rc = -EFAULT; break; }
            ExpSz = RadeonKmtInfoExpectedSize(Info->request);
            memset(&Req, 0, sizeof(Req));
            Req.request = Info->request;
            Req.value_size = ExpSz;
            if (Info->request == RADEON_INFO_RING_WORKING ||
                Info->request == RADEON_INFO_READ_REG ||
                Info->request == RADEON_INFO_CRTC_FROM_ID)
            {
                memcpy(&Req.in_u32, (const void *)(uintptr_t)Info->value, sizeof(uint32_t));
            }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_RADEON_INFO,
                                         &Req, sizeof(Req), NULL, 0,
                                         OutBuf, sizeof(OutBuf), &RepLen);
            if (Rc == 0)
            {
                if (RepLen > ExpSz)
                    RepLen = ExpSz;
                if (RepLen > 0)
                    memcpy((void *)(uintptr_t)Info->value, OutBuf, RepLen);
            }
            break;
        }

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_INFO:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_INFO,
                                         Arg, sizeof(struct drm_radeon_gem_info), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_info), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_CREATE:
        {
            struct drm_radeon_gem_create *Cr = (struct drm_radeon_gem_create *)Arg;
            if (!Cr) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_CREATE,
                                         Cr, sizeof(*Cr), NULL, 0,
                                         Cr, sizeof(*Cr), &RepLen);
            if (Rc == 0 && Cr->handle)
            {
                if (!RadeonKmtProxyBoAddLocked(Session, Cr->handle, Cr->size))
                {
                    struct drm_gem_close Cl = { Cr->handle, 0 };
                    (void)RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_CLOSE,
                                                  &Cl, sizeof(Cl), NULL, 0,
                                                  &Cl, sizeof(Cl), &RepLen);
                    Cr->handle = 0;
                    Rc = -ENOMEM;
                }
            }
            break;
        }

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_MMAP:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_MMAP,
                                         Arg, sizeof(struct drm_radeon_gem_mmap), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_mmap), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_WAIT_IDLE:
        {
            struct drm_radeon_gem_wait_idle *Wi = (struct drm_radeon_gem_wait_idle *)Arg;
            if (!Wi) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_WAIT_IDLE,
                                         Wi, sizeof(*Wi), NULL, 0,
                                         Wi, sizeof(*Wi), &RepLen);
            break;
        }

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_BUSY:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_BUSY,
                                         Arg, sizeof(struct drm_radeon_gem_busy), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_busy), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_OP:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_OP,
                                         Arg, sizeof(struct drm_radeon_gem_op), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_op), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_SET_TILING:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_SET_TILING,
                                         Arg, sizeof(struct drm_radeon_gem_set_tiling), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_set_tiling), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_GET_TILING:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_GET_TILING,
                                         Arg, sizeof(struct drm_radeon_gem_get_tiling), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_get_tiling), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_SET_DOMAIN:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_SET_DOMAIN,
                                         Arg, sizeof(struct drm_radeon_gem_set_domain), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_set_domain), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_VA:
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_VA,
                                         Arg, sizeof(struct drm_radeon_gem_va), NULL, 0,
                                         Arg, sizeof(struct drm_radeon_gem_va), &RepLen);
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_GEM_USERPTR:
            /* Disable userptr in proxy mode so Mesa cleanly uses standard GEM BOs */
            Rc = -EINVAL;
            break;

        case DRM_COMMAND_BASE + DRM_RADEON_CS:
            Rc = RadeonKmtProxyCsLocked(Session, (struct drm_radeon_cs *)Arg);
            break;

        case 0x09: /* DRM_IOCTL_GEM_CLOSE */
        {
            struct drm_gem_close *Cl = (struct drm_gem_close *)Arg;
            if (!Cl) { Rc = -EFAULT; break; }
            {
                RADEONKMT_PROXY_BO *Bo = RadeonKmtProxyBoFindLocked(Session, Cl->handle);
                if (Bo)
                {
                    RadeonKmtProxyBoFreeShadowLocked(Bo);
                    memset(Bo, 0, sizeof(*Bo));
                }
            }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_CLOSE,
                                         Cl, sizeof(*Cl), NULL, 0,
                                         Cl, sizeof(*Cl), &RepLen);
            break;
        }

        case 0x0a: /* DRM_IOCTL_GEM_FLINK */
            if (!Arg) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_FLINK,
                                         Arg, sizeof(struct drm_gem_flink), NULL, 0,
                                         Arg, sizeof(struct drm_gem_flink), &RepLen);
            break;

        case 0x0b: /* DRM_IOCTL_GEM_OPEN */
        {
            struct drm_gem_open *Op = (struct drm_gem_open *)Arg;
            if (!Op) { Rc = -EFAULT; break; }
            Rc = RadeonKmtProxyRpcLocked(Session, RDP_CMD_GEM_OPEN,
                                         Op, sizeof(*Op), NULL, 0,
                                         Op, sizeof(*Op), &RepLen);
            if (Rc == 0 && Op->handle)
                (void)RadeonKmtProxyBoAddLocked(Session, Op->handle, Op->size);
            break;
        }

        default:
            Rc = -ENOTTY;
            break;
    }

    LeaveCriticalSection(&Session->IoLock);

    if (Rc < 0)
        return RadeonKmtSetError(-Rc);
    return 0;
}

int
radeonkmt_ioctl(int fd, unsigned long request, void *arg)
{
    RADEONKMT_SESSION *Session;
    RADEON_DRM_IOCTL_ESCAPE Escape;
    NTSTATUS Status;
    ULONG ArgSize;

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return -1;
    }

    if (Session->IsProxy)
    {
        int Ret = RadeonKmtProxyIoctl(Session, request, arg);
        RadeonKmtSessionRelease(Session);
        return Ret;
    }

    ArgSize = (ULONG)_IOC_SIZE(request);
    RadeonKmtHeader(&Escape.Header, RADEON_ESCAPE_DRM_IOCTL, sizeof(Escape));
    Escape.Command = (ULONG)request;
    Escape.ArgumentSize = ArgSize;
    Escape.Argument = (ULONG64)(uintptr_t)arg;

    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Escape, sizeof(Escape));
    RadeonKmtSessionRelease(Session);

    if (!NT_SUCCESS(Status))
    {
        errno = EIO;
        return -1;
    }
    if (Escape.Header.Status < 0)
        return RadeonKmtSetError(-Escape.Header.Status);
    return 0;
}

void *
radeonkmt_mmap(void *addr, size_t length, int prot, int flags, int fd, int64_t offset)
{
    RADEONKMT_SESSION *Session;
    RADEON_DRM_MAP_ESCAPE Escape;
    NTSTATUS Status;
    int Index, FreeIndex = -1;

    (void)addr;
    (void)prot;
    (void)flags;

    if (!length || offset < 0)
    {
        errno = EINVAL;
        return MAP_FAILED;
    }

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return MAP_FAILED;
    }

    if (Session->IsProxy)
    {
        uint32_t Handle = (uint32_t)(((uint64_t)offset) >> 32);
        uint8_t *Shadow = NULL;
        RADEONKMT_PROXY_BO *Bo;
        BOOL ReusedShadow = FALSE;

        EnterCriticalSection(&Session->IoLock);
        Bo = RadeonKmtProxyBoFindLocked(Session, Handle);
        if (!Bo || (uint64_t)length > Bo->Size)
        {
            LeaveCriticalSection(&Session->IoLock);
            RadeonKmtSessionRelease(Session);
            errno = EINVAL;
            return MAP_FAILED;
        }
        if (Bo->Mapped && Bo->ShadowPtr)
        {
            Shadow = Bo->ShadowPtr;
            LeaveCriticalSection(&Session->IoLock);
            RadeonKmtSessionRelease(Session);
            return Shadow;
        }

        if (Bo->ShadowPtr)
        {
            Shadow = Bo->ShadowPtr;
            ReusedShadow = TRUE;
        }
        else
        {
            Shadow = (uint8_t *)VirtualAlloc(NULL, (SIZE_T)Bo->Size,
                                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!Shadow)
            {
                LeaveCriticalSection(&Session->IoLock);
                RadeonKmtSessionRelease(Session);
                errno = ENOMEM;
                return MAP_FAILED;
            }
            Bo->ShadowPtr = Shadow;
            /* Defer PrevCopy allocation until a CPU-writable map actually occurs */
            Bo->PrevCopyValid = FALSE;
        }
        Bo->Mapped = TRUE;
        Bo->CpuWritable = FALSE;
        LeaveCriticalSection(&Session->IoLock);

        AcquireSRWLockExclusive(&RadeonKmtLock);
        for (Index = 0; Index < RADEONKMT_MAX_MAPPINGS; ++Index)
        {
            if (!RadeonKmtMappings[Index].Address)
            {
                FreeIndex = Index;
                break;
            }
        }
        if (FreeIndex >= 0)
        {
            RadeonKmtMappings[FreeIndex].Address = Shadow;
            RadeonKmtMappings[FreeIndex].Length = (size_t)Bo->Size;
            RadeonKmtMappings[FreeIndex].ProxyHandle = Handle;
            RadeonKmtMappings[FreeIndex].Session = Session;
            InterlockedIncrement(&Session->RefCount);
        }
        ReleaseSRWLockExclusive(&RadeonKmtLock);

        if (FreeIndex < 0)
        {
            EnterCriticalSection(&Session->IoLock);
            Bo = RadeonKmtProxyBoFindLocked(Session, Handle);
            if (Bo)
            {
                Bo->Mapped = FALSE;
                Bo->CpuWritable = FALSE;
                if (!ReusedShadow)
                    RadeonKmtProxyBoFreeShadowLocked(Bo);
            }
            LeaveCriticalSection(&Session->IoLock);
            RadeonKmtSessionRelease(Session);
            errno = ENOMEM;
            return MAP_FAILED;
        }

        RadeonKmtSessionRelease(Session);
        return Shadow;
    }

    RadeonKmtHeader(&Escape.Header, RADEON_ESCAPE_DRM_MMAP, sizeof(Escape));
    Escape.Offset = (ULONG64)offset;
    Escape.Length = (ULONG64)length;
    Escape.Address = 0;

    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Escape, sizeof(Escape));
    if (!NT_SUCCESS(Status) || Escape.Header.Status < 0 || !Escape.Address)
    {
        LONG Err = !NT_SUCCESS(Status) ? 5 : (Escape.Header.Status < 0 ? -Escape.Header.Status : 12);
        RadeonKmtSessionRelease(Session);
        errno = RadeonKmtErrno(Err);
        return MAP_FAILED;
    }

    /* Guard against 64-bit kernel VA truncation on 32-bit WoW64 callers. */
    if (Escape.Address > (uint64_t)(uintptr_t)UINTPTR_MAX ||
        length > (size_t)(UINTPTR_MAX - (uintptr_t)Escape.Address))
    {
        RADEON_DRM_MAP_ESCAPE Unmap;
        RadeonKmtHeader(&Unmap.Header, RADEON_ESCAPE_DRM_MUNMAP, sizeof(Unmap));
        Unmap.Address = Escape.Address;
        (void)RadeonKmtEscape(Session->Adapter, Session->Device, &Unmap, sizeof(Unmap));
        RadeonKmtSessionRelease(Session);
        errno = ENOMEM;
        return MAP_FAILED;
    }

    AcquireSRWLockExclusive(&RadeonKmtLock);
    for (Index = 0; Index < RADEONKMT_MAX_MAPPINGS; ++Index)
    {
        if (!RadeonKmtMappings[Index].Address)
        {
            FreeIndex = Index;
            break;
        }
    }
    if (FreeIndex >= 0)
    {
        RadeonKmtMappings[FreeIndex].Address = (void *)(uintptr_t)Escape.Address;
        RadeonKmtMappings[FreeIndex].Length = length;
        RadeonKmtMappings[FreeIndex].ProxyHandle = 0;
        RadeonKmtMappings[FreeIndex].Session = Session;
        InterlockedIncrement(&Session->RefCount);
    }
    ReleaseSRWLockExclusive(&RadeonKmtLock);

    if (FreeIndex < 0)
    {
        RADEON_DRM_MAP_ESCAPE Unmap;
        RadeonKmtHeader(&Unmap.Header, RADEON_ESCAPE_DRM_MUNMAP, sizeof(Unmap));
        Unmap.Address = Escape.Address;
        (void)RadeonKmtEscape(Session->Adapter, Session->Device, &Unmap, sizeof(Unmap));
        RadeonKmtSessionRelease(Session);
        errno = ENOMEM;
        return MAP_FAILED;
    }

    RadeonKmtSessionRelease(Session);
    return (void *)(uintptr_t)Escape.Address;
}

int
radeonkmt_munmap(void *addr, size_t length)
{
    RADEONKMT_SESSION *Session = NULL;
    uint32_t ProxyHandle = 0;
    RADEON_DRM_MAP_ESCAPE Escape;
    NTSTATUS Status;
    int Index;

    (void)length;
    if (!addr)
    {
        errno = EINVAL;
        return -1;
    }

    AcquireSRWLockExclusive(&RadeonKmtLock);
    for (Index = 0; Index < RADEONKMT_MAX_MAPPINGS; ++Index)
    {
        if (RadeonKmtMappings[Index].Address == addr)
        {
            Session = RadeonKmtMappings[Index].Session;
            ProxyHandle = RadeonKmtMappings[Index].ProxyHandle;
            memset(&RadeonKmtMappings[Index], 0, sizeof(RadeonKmtMappings[Index]));
            break;
        }
    }
    ReleaseSRWLockExclusive(&RadeonKmtLock);

    if (!Session)
    {
        errno = EINVAL;
        return -1;
    }

    if (Session->IsProxy)
    {
        int Rc = 0;
        EnterCriticalSection(&Session->IoLock);
        {
            RADEONKMT_PROXY_BO *Bo = RadeonKmtProxyBoFindLocked(Session, ProxyHandle);
            if (Bo)
            {
                if (Bo->CpuWritable)
                    Rc = RadeonKmtProxyFlushBoLocked(Session, Bo);
                Bo->Mapped = FALSE;
                Bo->CpuWritable = FALSE;
                if (Bo->Size > RADEONKMT_CACHE_MAX_BO_SIZE)
                    RadeonKmtProxyBoFreeShadowLocked(Bo);
            }
        }
        LeaveCriticalSection(&Session->IoLock);
        RadeonKmtSessionRelease(Session);
        if (Rc < 0)
            return RadeonKmtSetError(-Rc);
        return 0;
    }

    RadeonKmtHeader(&Escape.Header, RADEON_ESCAPE_DRM_MUNMAP, sizeof(Escape));
    Escape.Address = (ULONG64)(uintptr_t)addr;
    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Escape, sizeof(Escape));
    RadeonKmtSessionRelease(Session);

    if (!NT_SUCCESS(Status))
    {
        errno = EIO;
        return -1;
    }
    if (Escape.Header.Status < 0)
        return RadeonKmtSetError(-Escape.Header.Status);
    return 0;
}

int
radeonkmt_bo_prepare_map(int fd, uint32_t handle, uint32_t map_flags)
{
    RADEONKMT_SESSION *Session;
    RADEONKMT_PROXY_BO *Bo;
    int Rc = 0;

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
        return 0;
    if (!Session->IsProxy)
    {
        RadeonKmtSessionRelease(Session);
        return 0;
    }

    EnterCriticalSection(&Session->IoLock);
    Bo = RadeonKmtProxyBoFindLocked(Session, handle);
    if (Bo && Bo->Mapped && Bo->ShadowPtr)
    {
        if (map_flags & RADEONKMT_MAP_DISCARD_WHOLE)
        {
            Bo->GpuWritten = FALSE;
            Bo->HostReadBaselineValid = FALSE;
        }
        else if (Bo->GpuWritten)
        {
            Rc = RadeonKmtProxyRefreshBoLocked(Session, Bo);
        }
        if (Rc == 0 && (map_flags & RADEONKMT_MAP_WRITE))
        {
            if (!Bo->PrevCopy && Bo->Size <= RADEONKMT_DIFF_MAX_BO_SIZE)
            {
                Bo->PrevCopy = (uint8_t *)VirtualAlloc(NULL, (SIZE_T)Bo->Size,
                                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (Bo->PrevCopy)
                {
                    if (!Bo->HostHasData)
                    {
                        Bo->PrevCopyValid = TRUE;
                    }
                    else if (!(map_flags & RADEONKMT_MAP_DISCARD_WHOLE))
                    {
                        memcpy(Bo->PrevCopy, Bo->ShadowPtr, (size_t)Bo->Size);
                        Bo->PrevCopyValid = TRUE;
                    }
                }
            }
            Bo->CpuWritable = TRUE;
        }
    }
    LeaveCriticalSection(&Session->IoLock);

    RadeonKmtSessionRelease(Session);
    if (Rc < 0)
        return RadeonKmtSetError(-Rc);
    return 0;
}

int
radeonkmt_query_info(int fd,
                     uint16_t *vendor_id,
                     uint16_t *device_id,
                     uint32_t *family,
                     uint64_t *vram_size,
                     uint64_t *gtt_size)
{
    RADEONKMT_SESSION *Session;

    if (vendor_id) *vendor_id = 0;
    if (device_id) *device_id = 0;
    if (family) *family = 0;
    if (vram_size) *vram_size = 0;
    if (gtt_size) *gtt_size = 0;

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return -1;
    }

    if (vendor_id) *vendor_id = Session->Info.VendorId;
    if (device_id) *device_id = Session->Info.DeviceId;
    if (family) *family = Session->Info.Family;
    if (vram_size) *vram_size = Session->Info.VramSize;
    if (gtt_size) *gtt_size = Session->Info.GttSize;
    RadeonKmtSessionRelease(Session);
    return 0;
}

int
radeonkmt_present_blit(int fd,
                       const void *pixels,
                       int dst_x,
                       int dst_y,
                       uint32_t width,
                       uint32_t height,
                       uint32_t src_pitch,
                       uint32_t wait_bo_handle)
{
    RADEONKMT_SESSION *Session;
    RADEON_PRESENT_BLIT_ESCAPE Blit;
    NTSTATUS Status;

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return -1;
    }
    if (Session->IsProxy)
    {
        RadeonKmtSessionRelease(Session);
        errno = ENOSYS;
        return -1;
    }

    RadeonKmtHeader(&Blit.Header, RADEON_ESCAPE_PRESENT_BLIT, sizeof(Blit));
    Blit.UserPixels = (ULONG64)(uintptr_t)pixels;
    Blit.DstX = dst_x;
    Blit.DstY = dst_y;
    Blit.Width = width;
    Blit.Height = height;
    Blit.SrcPitch = src_pitch;
    Blit.WaitBoHandle = wait_bo_handle;

    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Blit, sizeof(Blit));
    RadeonKmtSessionRelease(Session);

    if (!NT_SUCCESS(Status) || Blit.Header.Status < 0)
    {
        errno = EIO;
        return -1;
    }
    return 0;
}

int
radeonkmt_has_vram_present(int fd)
{
    RADEONKMT_SESSION *Session;
    int Supported;

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
        return 0;
    Supported = (!Session->IsProxy && (Session->Info.Caps & RADEON_CAP_VRAM_PRESENT)) ? 1 : 0;
    RadeonKmtSessionRelease(Session);
    return Supported;
}

int
radeonkmt_vram_present(int fd,
                       uint32_t bo_handle,
                       uint64_t bo_offset,
                       uint32_t width,
                       uint32_t height,
                       uint32_t src_pitch,
                       uint32_t flags)
{
    RADEONKMT_SESSION *Session;
    RADEON_VRAM_PRESENT_ESCAPE Present;
    NTSTATUS Status;

    if (!bo_handle || !width || !height || !src_pitch)
    {
        errno = EINVAL;
        return -1;
    }

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return -1;
    }
    if (Session->IsProxy || !(Session->Info.Caps & RADEON_CAP_VRAM_PRESENT))
    {
        RadeonKmtSessionRelease(Session);
        errno = ENOSYS;
        return -1;
    }

    RadeonKmtHeader(&Present.Header, RADEON_ESCAPE_VRAM_PRESENT, sizeof(Present));
    Present.BoHandle = bo_handle;
    Present.Width = width;
    Present.Height = height;
    Present.SrcPitch = src_pitch;
    Present.Flags = (flags & RADEONKMT_VRAM_PRESENT_ASYNC) ? RADEON_VRAM_PRESENT_ASYNC : 0UL;
    Present.Reserved = 0;
    Present.BoOffset = bo_offset;

    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Present, sizeof(Present));
    RadeonKmtSessionRelease(Session);

    if (!NT_SUCCESS(Status))
    {
        errno = EIO;
        return -1;
    }
    if (Present.Header.Status < 0)
    {
        if (Present.Header.Status == STATUS_RETRY)
            errno = EAGAIN;
        else if (Present.Header.Status == STATUS_INVALID_PARAMETER)
            errno = EINVAL;
        else if (Present.Header.Status == STATUS_NOT_SUPPORTED)
            errno = ENOSYS;
        else
            errno = EIO;
        return -1;
    }
    return 0;
}

int
radeonkmt_shared_bo_op(int fd,
                       uint32_t op,
                       uint32_t flink_name,
                       uint32_t *consumer_count_out)
{
    RADEONKMT_SESSION *Session;
    RADEON_SHARED_BO_ESCAPE Req;
    NTSTATUS Status;

    if (consumer_count_out)
        *consumer_count_out = 0;

    if (!flink_name ||
        (op != RADEONKMT_SHARED_BO_ATTACH &&
         op != RADEONKMT_SHARED_BO_DETACH &&
         op != RADEONKMT_SHARED_BO_QUERY))
    {
        errno = EINVAL;
        return -1;
    }

    Session = RadeonKmtSessionAcquire(fd);
    if (!Session)
    {
        errno = EBADF;
        return -1;
    }
    if (Session->IsProxy)
    {
        RadeonKmtSessionRelease(Session);
        errno = ENOSYS;
        return -1;
    }

    RadeonKmtHeader(&Req.Header, RADEON_ESCAPE_SHARED_BO, sizeof(Req));
    Req.Op = op;
    Req.FlinkName = flink_name;
    Req.ConsumerCount = 0;
    Req.Reserved = 0;

    Status = RadeonKmtEscape(Session->Adapter, Session->Device, &Req, sizeof(Req));
    RadeonKmtSessionRelease(Session);

    if (!NT_SUCCESS(Status))
    {
        errno = EIO;
        return -1;
    }
    if (Req.Header.Status < 0)
    {
        if (Req.Header.Status == STATUS_INSUFFICIENT_RESOURCES)
            errno = ENOMEM;
        else if (Req.Header.Status == STATUS_INVALID_PARAMETER)
            errno = EINVAL;
        else if (Req.Header.Status == STATUS_NOT_SUPPORTED)
            errno = ENOSYS;
        else
            errno = EIO;
        return -1;
    }
    if (consumer_count_out)
        *consumer_count_out = Req.ConsumerCount;
    return 0;
}

static char *
RadeonKmtStrdup(const char *s)
{
    size_t len = strlen(s) + 1;
    char *copy = (char *)malloc(len);
    if (copy)
        memcpy(copy, s, len);
    return copy;
}

/* libdrm compatibility surface used by Mesa src/gallium/winsys/radeon/drm */
drmVersionPtr
drmGetVersion(int fd)
{
    drmVersionPtr v;
    struct drm_version dv;
    char name_buf[32];
    char date_buf[32];
    char desc_buf[64];

    if (!radeonkmt_is_fd(fd))
    {
        errno = EBADF;
        return NULL;
    }

    v = (drmVersionPtr)calloc(1, sizeof(*v));
    if (!v)
        return NULL;

    memset(&dv, 0, sizeof(dv));
    memset(name_buf, 0, sizeof(name_buf));
    memset(date_buf, 0, sizeof(date_buf));
    memset(desc_buf, 0, sizeof(desc_buf));
    dv.name_len = sizeof(name_buf) - 1;
    dv.name = name_buf;
    dv.date_len = sizeof(date_buf) - 1;
    dv.date = date_buf;
    dv.desc_len = sizeof(desc_buf) - 1;
    dv.desc = desc_buf;

    if (radeonkmt_ioctl(fd, DRM_IOCTL_VERSION, &dv) == 0 && dv.version_major > 0)
    {
        v->version_major = dv.version_major;
        v->version_minor = dv.version_minor;
        v->version_patchlevel = dv.version_patchlevel;
        v->name = RadeonKmtStrdup(name_buf[0] ? name_buf : "radeon");
        v->date = RadeonKmtStrdup(date_buf[0] ? date_buf : "20080528");
        v->desc = RadeonKmtStrdup(desc_buf[0] ? desc_buf : "ATI Radeon");
    }
    else
    {
        v->version_major = 2;
        v->version_minor = 50;
        v->version_patchlevel = 0;
        v->name = RadeonKmtStrdup("radeon");
        v->date = RadeonKmtStrdup("20080528");
        v->desc = RadeonKmtStrdup("ATI Radeon");
    }

    if (!v->name || !v->date || !v->desc)
    {
        drmFreeVersion(v);
        return NULL;
    }
    v->name_len = (int)strlen(v->name);
    v->date_len = (int)strlen(v->date);
    v->desc_len = (int)strlen(v->desc);
    return v;
}

void
drmFreeVersion(drmVersionPtr v)
{
    if (!v)
        return;
    free(v->name);
    free(v->date);
    free(v->desc);
    free(v);
}

int
drmIoctl(int fd, unsigned long request, void *arg)
{
    int ret;

    do
    {
        ret = radeonkmt_ioctl(fd, request, arg);
    } while (ret == -1 && (errno == EINTR || errno == EAGAIN));
    return ret;
}

int
drmCommandNone(int fd, unsigned long drmCommandIndex)
{
    unsigned long req = _IO(DRM_IOCTL_BASE, DRM_COMMAND_BASE + drmCommandIndex);
    return drmIoctl(fd, req, NULL) == 0 ? 0 : -errno;
}

int
drmCommandRead(int fd, unsigned long drmCommandIndex, void *data, unsigned long size)
{
    unsigned long req = _IOC(_IOC_READ, DRM_IOCTL_BASE, DRM_COMMAND_BASE + drmCommandIndex, size);
    return drmIoctl(fd, req, data) == 0 ? 0 : -errno;
}

int
drmCommandWrite(int fd, unsigned long drmCommandIndex, void *data, unsigned long size)
{
    unsigned long req = _IOC(_IOC_WRITE, DRM_IOCTL_BASE, DRM_COMMAND_BASE + drmCommandIndex, size);
    return drmIoctl(fd, req, data) == 0 ? 0 : -errno;
}

int
drmCommandWriteRead(int fd, unsigned long drmCommandIndex, void *data, unsigned long size)
{
    unsigned long req = _IOC(_IOC_READ | _IOC_WRITE, DRM_IOCTL_BASE, DRM_COMMAND_BASE + drmCommandIndex, size);
    return drmIoctl(fd, req, data) == 0 ? 0 : -errno;
}

int
drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd)
{
    (void)fd;
    (void)handle;
    (void)flags;
    if (prime_fd)
        *prime_fd = -1;
    errno = ENOSYS;
    return -1;
}

int
drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle)
{
    (void)fd;
    (void)prime_fd;
    if (handle)
        *handle = 0;
    errno = ENOSYS;
    return -1;
}
