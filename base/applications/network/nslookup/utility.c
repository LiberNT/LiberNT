/*
 * PROJECT:     ReactOS nslookup utility
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        base/applications/network/nslookup/utility.c
 * PURPOSE:     Support functions for nslookup.c
 * COPYRIGHT:   Copyright 2009 Lucas Suggs <lucas.suggs@gmail.com>
 */

#include "nslookup.h"
#include <assert.h>

BOOL SendRequest( PCHAR pInBuffer,
                  ULONG InBufferLength,
                  PCHAR pOutBuffer,
                  PULONG pOutBufferLength )
{
    int j;
    USHORT RequestID, ResponseID;
    BOOL bWait;
    SOCKET s;
    SOCKADDR_INET RecAddr, RecAddr2, SendAddr;
    int SendAddrLen = sizeof(SendAddr), AddrLen;
    DWORD Timeout = State.timeout * 1000;

    RtlZeroMemory( &RecAddr, sizeof(RecAddr) );
    RtlZeroMemory( &RecAddr2, sizeof(RecAddr2) );
    RtlZeroMemory( &SendAddr, sizeof(SendAddr) );

    /* Pull the request ID from the buffer. */
    RequestID = ntohs( ((PSHORT)&pInBuffer[0])[0] );

    /* If D2 flags is enabled, then display D2 information. */
    if( State.d2 ) PrintD2( pInBuffer, InBufferLength );

    if( inet_pton( AF_INET6, State.DefaultServerAddress, &RecAddr.Ipv6.sin6_addr ) == 1 )
        RecAddr.si_family = AF_INET6;
    else
        RecAddr.si_family = AF_INET;

    /* Create the sockets for both send and receive. */
    s = socket( RecAddr.si_family, SOCK_DGRAM, IPPROTO_UDP );

    if (s == INVALID_SOCKET)
        return FALSE;

    /* Set up the structure to tell it where we are going. */
    if( RecAddr.si_family == AF_INET6 )
    {
        RecAddr.Ipv6.sin6_port = htons( State.port );
        RecAddr.Ipv6.sin6_scope_id = State.DefaultServerScope;
        AddrLen = sizeof(SOCKADDR_IN6);
    }
    else
    {
        RecAddr.Ipv4.sin_port = htons( State.port );
        RecAddr.Ipv4.sin_addr.s_addr = inet_addr( State.DefaultServerAddress );
        AddrLen = sizeof(SOCKADDR_IN);
    }

    /* Set up the structure to tell it what port to listen on. */
    RecAddr2.si_family = RecAddr.si_family;

    setsockopt( s, SOL_SOCKET, SO_RCVTIMEO, (char*)&Timeout, sizeof(Timeout) );

    /* Bind the receive socket. */
    bind( s, (SOCKADDR*)&RecAddr2, AddrLen );

    /* Send the datagram to the DNS server. */
    j = sendto( s,
                pInBuffer,
                InBufferLength,
                0,
                (SOCKADDR*)&RecAddr,
                AddrLen );
    if( j == SOCKET_ERROR )
    {
        switch( WSAGetLastError() )
        {
        case WSANOTINITIALISED:
            _tprintf( _T("sendto() failed with WSANOTINITIALIZED\n") );
            break;
        case WSAENETDOWN:
            _tprintf( _T("sendto() failed with WSAENETDOWN\n") );
            break;
        case WSAEACCES:
            _tprintf( _T("sendto() failed with WSAEACCES\n") );
            break;
        case WSAEINVAL:
            _tprintf( _T("sendto() failed with WSAEINVAL\n") );
            break;
        case WSAEINTR:
            _tprintf( _T("sendto() failed with WSAEINTR\n") );
            break;
        case WSAEINPROGRESS:
            _tprintf( _T("sendto() failed with WSAEINPROGRESS\n") );
            break;
        case WSAEFAULT:
            _tprintf( _T("sendto() failed with WSAEFAULT\n") );
            break;
        case WSAENETRESET:
            _tprintf( _T("sendto() failed with WSAENETRESET\n") );
            break;
        case WSAENOBUFS:
            _tprintf( _T("sendto() failed with WSAENOBUFS\n") );
            break;
        case WSAENOTCONN:
            _tprintf( _T("sendto() failed with WSAENOTCONN\n") );
            break;
        case WSAENOTSOCK:
            _tprintf( _T("sendto() failed with WSAENOTSOCK\n") );
            break;
        case WSAEOPNOTSUPP:
            _tprintf( _T("sendto() failed with WSAEOPNOTSUPP\n") );
            break;
        case WSAESHUTDOWN:
            _tprintf( _T("sendto() failed with WSAESHUTDOWN\n") );
            break;
        case WSAEWOULDBLOCK:
            _tprintf( _T("sendto() failed with WSAEWOULDBLOCK\n") );
            break;
        case WSAEMSGSIZE:
            _tprintf( _T("sendto() failed with WSAEMSGSIZE\n") );
            break;
        case WSAEHOSTUNREACH:
            _tprintf( _T("sendto() failed with WSAEHOSTUNREACH\n") );
            break;
        case WSAECONNABORTED:
            _tprintf( _T("sendto() failed with WSAECONNABORTED\n") );
            break;
        case WSAECONNRESET:
            _tprintf( _T("sendto() failed with WSAECONNRESET\n") );
            break;
        case WSAEADDRNOTAVAIL:
            _tprintf( _T("sendto() failed with WSAEADDRNOTAVAIL\n") );
            break;
        case WSAEAFNOSUPPORT:
            _tprintf( _T("sendto() failed with WSAEAFNOSUPPORT\n") );
            break;
        case WSAEDESTADDRREQ:
            _tprintf( _T("sendto() failed with WSAEDESTADDRREQ\n") );
            break;
        case WSAENETUNREACH:
            _tprintf( _T("sendto() failed with WSAENETUNREACH\n") );
            break;
        case WSAETIMEDOUT:
            _tprintf( _T("sendto() failed with WSAETIMEDOUT\n") );
            break;
        default:
            _tprintf( _T("sendto() failed with unknown error\n") );
        }

        closesocket( s );
        return FALSE;
    }

    bWait = TRUE;

    while( bWait )
    {
        /* Wait for the DNS reply. */
        j = recvfrom( s,
                      pOutBuffer,
                      *pOutBufferLength,
                      0,
                      (SOCKADDR*)&SendAddr,
                      &SendAddrLen );
        if( j == SOCKET_ERROR )
        {
            switch( WSAGetLastError() )
            {
            case WSANOTINITIALISED:
                _tprintf( _T("recvfrom() failed with WSANOTINITIALIZED\n") );
                break;
            case WSAENETDOWN:
                _tprintf( _T("recvfrom() failed with WSAENETDOWN\n") );
                break;
            case WSAEACCES:
                _tprintf( _T("recvfrom() failed with WSAEACCES\n") );
                break;
            case WSAEINVAL:
                _tprintf( _T("recvfrom() failed with WSAEINVAL\n") );
                break;
            case WSAEINTR:
                _tprintf( _T("recvfrom() failed with WSAEINTR\n") );
                break;
            case WSAEINPROGRESS:
                _tprintf( _T("recvfrom() failed with WSAEINPROGRESS\n") );
                break;
            case WSAEFAULT:
                _tprintf( _T("recvfrom() failed with WSAEFAULT\n") );
                break;
            case WSAENETRESET:
                _tprintf( _T("recvfrom() failed with WSAENETRESET\n") );
                break;
            case WSAENOBUFS:
                _tprintf( _T("recvfrom() failed with WSAENOBUFS\n") );
                break;
            case WSAENOTCONN:
                _tprintf( _T("recvfrom() failed with WSAENOTCONN\n") );
                break;
            case WSAENOTSOCK:
                _tprintf( _T("recvfrom() failed with WSAENOTSOCK\n") );
                break;
            case WSAEOPNOTSUPP:
                _tprintf( _T("recvfrom() failed with WSAEOPNOTSUPP\n") );
                break;
            case WSAESHUTDOWN:
                _tprintf( _T("recvfrom() failed with WSAESHUTDOWN\n") );
                break;
            case WSAEWOULDBLOCK:
                _tprintf( _T("recvfrom() failed with WSAEWOULDBLOCK\n") );
                break;
            case WSAEMSGSIZE:
                _tprintf( _T("recvfrom() failed with WSAEMSGSIZE\n") );
                break;
            case WSAEHOSTUNREACH:
                _tprintf( _T("recvfrom() failed with WSAEHOSTUNREACH\n") );
                break;
            case WSAECONNABORTED:
                _tprintf( _T("recvfrom() failed with WSAECONNABORTED\n") );
                break;
            case WSAECONNRESET:
                _tprintf( _T("recvfrom() failed with WSAECONNRESET\n") );
                break;
            case WSAEADDRNOTAVAIL:
                _tprintf( _T("recvfrom() failed with WSAEADDRNOTAVAIL\n") );
                break;
            case WSAEAFNOSUPPORT:
                _tprintf( _T("recvfrom() failed with WSAEAFNOSUPPORT\n") );
                break;
            case WSAEDESTADDRREQ:
                _tprintf( _T("recvfrom() failed with WSAEDESTADDRREQ\n") );
                break;
            case WSAENETUNREACH:
                _tprintf( _T("recvfrom() failed with WSAENETUNREACH\n") );
                break;
            case WSAETIMEDOUT:
                _tprintf( _T("recvfrom() failed with WSAETIMEDOUT\n") );
                break;
            default:
                _tprintf( _T("recvfrom() failed with unknown error\n") );
            }

            closesocket( s );
            return FALSE;
        }

        if( j < 12 ) continue;

        ResponseID = ntohs( ((PSHORT)&pOutBuffer[0])[0] );

        if( ResponseID == RequestID ) bWait = FALSE;
    }

    /* We don't need the sockets anymore. */
    closesocket( s );

    /* If debug information then display debug information. */
    if( State.debug ) PrintDebug( pOutBuffer, j );

    /* Return the real output buffer length. */
    *pOutBufferLength = j;

    return TRUE;
}

void ReverseIP( PCHAR pIP, PCHAR pReturn )
{
    static const char Hex[] = "0123456789abcdef";
    IN6_ADDR Address6;
    IN_ADDR Address4;
    int i;

    assert(pReturn != pIP);

    pReturn[0] = '\0';
    if( inet_pton( AF_INET6, pIP, &Address6 ) == 1 )
    {
        for( i = 15; i >= 0; i -= 1 )
        {
            *pReturn++ = Hex[Address6.u.Byte[i] & 0x0F];
            *pReturn++ = '.';
            *pReturn++ = Hex[Address6.u.Byte[i] >> 4];
            *pReturn++ = '.';
        }
        strcpy( pReturn, &ARPA6_SIG[1] );
    }
    else if( inet_pton( AF_INET, pIP, &Address4 ) == 1 )
    {
        sprintf( pReturn, "%u.%u.%u.%u%s", Address4.S_un.S_un_b.s_b4, Address4.S_un.S_un_b.s_b3,
                 Address4.S_un.S_un_b.s_b2, Address4.S_un.S_un_b.s_b1, ARPA_SIG );
    }
}

BOOL IsValidIP( PCHAR pInput )
{
    IN6_ADDR Address6;
    IN_ADDR Address4;

    if( strlen( pInput ) >= SERVER_ADDRESS_LENGTH ) return FALSE;
    return inet_pton( AF_INET6, pInput, &Address6 ) == 1 ||
           inet_pton( AF_INET, pInput, &Address4 ) == 1;
}

int DecodeName( const UCHAR *Packet, int Length, int Offset, PCHAR Out, int OutSize )
{
    int Next = -1, Jumps = 0, o = 0;

    for( ;; )
    {
        UCHAR Label;

        if( Offset >= Length ) return -1;
        Label = Packet[Offset];
        if( (Label & 0xC0) == 0xC0 )
        {
            if( Offset + 1 >= Length || ++Jumps > 32 ) return -1;
            if( Next < 0 ) Next = Offset + 2;
            Offset = ((Label & 0x3F) << 8) | Packet[Offset + 1];
            continue;
        }
        Offset += 1;
        if( !Label ) break;
        if( Offset + Label > Length || o + Label + 2 > OutSize ) return -1;
        if( o ) Out[o++] = '.';
        memcpy( &Out[o], &Packet[Offset], Label );
        o += Label;
        Offset += Label;
    }
    Out[o] = '\0';
    return (Next >= 0) ? Next : Offset;
}

int DecodeRecord( const UCHAR *Packet, int Length, int Offset, PCHAR Name, int NameSize, PDNS_RECORD_INFO Record )
{
    Offset = DecodeName( Packet, Length, Offset, Name, NameSize );
    if( Offset < 0 || Offset + 10 > Length ) return -1;

    Record->Type = (Packet[Offset] << 8) | Packet[Offset + 1];
    Record->Class = (Packet[Offset + 2] << 8) | Packet[Offset + 3];
    Record->TTL = ((ULONG)Packet[Offset + 4] << 24) | (Packet[Offset + 5] << 16) |
                  (Packet[Offset + 6] << 8) | Packet[Offset + 7];
    Record->DataLength = (Packet[Offset + 8] << 8) | Packet[Offset + 9];
    Offset += 10;
    if( Offset + Record->DataLength > Length ) return -1;
    return Offset;
}

BOOL DecodeFirstAnswer( const UCHAR *Packet, int Length, PCHAR Result, int ResultSize, PUSHORT Type )
{
    DNS_RECORD_INFO Record;
    CHAR Name[256];
    int Questions, Offset = 12;

    if( Length < 12 || !(Packet[6] | Packet[7]) ) return FALSE;

    for( Questions = (Packet[4] << 8) | Packet[5]; Questions > 0; Questions -= 1 )
    {
        Offset = DecodeName( Packet, Length, Offset, Name, sizeof(Name) );
        if( Offset < 0 ) return FALSE;
        Offset += 4;
    }

    Offset = DecodeRecord( Packet, Length, Offset, Name, sizeof(Name), &Record );
    if( Offset < 0 ) return FALSE;

    *Type = Record.Type;
    if( TYPE_PTR == Record.Type )
    {
        if( DecodeName( Packet, Length, Offset, Name, sizeof(Name) ) < 0 ) return FALSE;
        if( (int)strlen( Name ) >= ResultSize ) return FALSE;
        strcpy( Result, Name );
        return TRUE;
    }
    if( TYPE_A == Record.Type && Record.DataLength == 4 )
        return inet_ntop( AF_INET, &Packet[Offset], Result, ResultSize ) != NULL;
    return FALSE;
}

void PrintD2( PCHAR pBuffer, DWORD BufferLength )
{
    USHORT RequestID;
    UCHAR Header1, Header2;
    USHORT NumQuestions, NumAnswers, NumAuthority, NumAdditional;
    USHORT Type, Class;
    const UCHAR *Packet = (const UCHAR *)pBuffer;
    CHAR pName[256];
    int i = 0, k = 0;

    RequestID = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    Header1 = pBuffer[i];
    i += 1;

    Header2 = pBuffer[i];
    i += 1;

    NumQuestions = ntohs( ((PSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAnswers = ntohs( ((PSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAuthority = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAdditional = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    _tprintf( _T("------------\n") );
    _tprintf( _T("SendRequest(), len %d\n"), (int)BufferLength );
    _tprintf( _T("    HEADER:\n") );
    _tprintf( _T("        opcode = %s, id = %d, rcode = %s\n"),
                 OpcodeIDtoOpcodeName( (Header1 & 0x78) >> 3 ),
                 (int)RequestID,
                 RCodeIDtoRCodeName( Header2 & 0x0F ) );

    _tprintf( _T("        header flags:  query") );
    if( Header1 & 0x01 ) _tprintf( _T(", want recursion") );
    _tprintf( _T("\n") );

    _tprintf( _T("        questions = %d,  answers = %d,"
                 "  authority records = %d,  additional = %d\n\n"),
                 (int)NumQuestions,
                 (int)NumAnswers,
                 (int)NumAuthority,
                 (int)NumAdditional );

    if( NumQuestions )
    {
        _tprintf( _T("    QUESTIONS:\n") );

        for( k = 0; k < NumQuestions; k += 1 )
        {
            i = DecodeName( Packet, BufferLength, i, pName, sizeof(pName) );
            if( i < 0 || i + 4 > (int)BufferLength ) goto done;

            _tprintf( _T("        %s"), pName );

            Type = (Packet[i] << 8) | Packet[i + 1];
            Class = (Packet[i + 2] << 8) | Packet[i + 3];
            i += 4;

            _tprintf( _T(", type = %s, class = %s\n"),
                      TypeIDtoTypeName( Type ),
                      ClassIDtoClassName( Class ) );
        }
    }

done:
    _tprintf( _T("\n------------\n") );
}

void PrintDebug( PCHAR pBuffer, DWORD BufferLength )
{
    USHORT ResponseID;
    UCHAR Header1, Header2;
    USHORT NumQuestions, NumAnswers, NumAuthority, NumAdditional;
    USHORT Type, Class;
    DNS_RECORD_INFO Record;
    const UCHAR *Packet = (const UCHAR *)pBuffer;
    CHAR pName[256];
    int i = 0, k = 0, Data;

    ResponseID = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    Header1 = pBuffer[i];
    i += 1;

    Header2 = pBuffer[i];
    i += 1;

    NumQuestions = ntohs( ((PSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAnswers = ntohs( ((PSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAuthority = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    NumAdditional = ntohs( ((PUSHORT)&pBuffer[i])[0] );
    i += 2;

    _tprintf( _T("------------\n") );
    _tprintf( _T("Got answer (%d bytes):\n"), (int)BufferLength );
    _tprintf( _T("    HEADER:\n") );
    _tprintf( _T("        opcode = %s, id = %d, rcode = %s\n"),
                 OpcodeIDtoOpcodeName( (Header1 & 0x78) >> 3 ),
                 (int)ResponseID,
                 RCodeIDtoRCodeName( Header2 & 0x0F ) );

    _tprintf( _T("        header flags:  response") );
    if( Header1 & 0x01 ) _tprintf( _T(", want recursion") );
    if( Header2 & 0x80 ) _tprintf( _T(", recursion avail.") );
    _tprintf( _T("\n") );

    _tprintf( _T("        questions = %d,  answers = %d,  "
                 "authority records = %d,  additional = %d\n\n"),
                 (int)NumQuestions,
                 (int)NumAnswers,
                 (int)NumAuthority,
                 (int)NumAdditional );

    if( NumQuestions )
    {
        _tprintf( _T("    QUESTIONS:\n") );

        for( k = 0; k < NumQuestions; k += 1 )
        {
            i = DecodeName( Packet, BufferLength, i, pName, sizeof(pName) );
            if( i < 0 || i + 4 > (int)BufferLength ) goto done;

            _tprintf( _T("        %s"), pName );

            Type = (Packet[i] << 8) | Packet[i + 1];
            Class = (Packet[i + 2] << 8) | Packet[i + 3];
            i += 4;

            _tprintf( _T(", type = %s, class = %s\n"),
                      TypeIDtoTypeName( Type ),
                      ClassIDtoClassName( Class ) );
        }
    }

    if( NumAnswers )
    {
        _tprintf( _T("    ANSWERS:\n") );

        for( k = 0; k < NumAnswers; k += 1 )
        {
            Data = DecodeRecord( Packet, BufferLength, i, pName, sizeof(pName), &Record );
            if( Data < 0 ) goto done;
            i = Data + Record.DataLength;

            _tprintf( _T("    ->  %s\n"), pName );
            _tprintf( _T("        type = %s, class = %s, dlen = %d\n"),
                      TypeIDtoTypeName( Record.Type ),
                      ClassIDtoClassName( Record.Class ),
                      Record.DataLength );

            /* Print out the answer. */
            if( TYPE_A == Record.Type && Record.DataLength == 4 )
            {
                inet_ntop( AF_INET, &Packet[Data], pName, sizeof(pName) );
                _tprintf( _T("        internet address = %s\n"), pName );
            }
            else if( DecodeName( Packet, i, Data, pName, sizeof(pName) ) > 0 )
            {
                _tprintf( _T("        name = %s\n"), pName );
            }

            _tprintf( _T("        ttl = %d ()\n"), (int)Record.TTL );
        }
    }

    if( NumAuthority )
    {
        _tprintf( _T("    AUTHORITY RECORDS:\n") );

        for( k = 0; k < NumAuthority; k += 1 )
        {
            Data = DecodeRecord( Packet, BufferLength, i, pName, sizeof(pName), &Record );
            if( Data < 0 ) goto done;
            i = Data + Record.DataLength;

            _tprintf( _T("    ->  %s\n"), pName );
            _tprintf( _T("        type = %s, class = %s, dlen = %d\n"),
                      TypeIDtoTypeName( Record.Type ),
                      ClassIDtoClassName( Record.Class ),
                      Record.DataLength );

            /* TODO: There might be more types? */
            if( TYPE_NS == Record.Type )
            {
                /* Print out the NS. */
                if( DecodeName( Packet, i, Data, pName, sizeof(pName) ) > 0 )
                    _tprintf( _T("        nameserver = %s\n"), pName );

                _tprintf( _T("        ttl = %d ()\n"), (int)Record.TTL );
            }
            else if( TYPE_SOA == Record.Type )
            {
                _tprintf( _T("        ttl = %d ()\n"), (int)Record.TTL );

                /* Print out the primary NS. */
                Data = DecodeName( Packet, i, Data, pName, sizeof(pName) );
                if( Data < 0 ) continue;
                _tprintf( _T("        primary name server = %s\n"), pName );

                /* Print out the responsible mailbox. */
                Data = DecodeName( Packet, i, Data, pName, sizeof(pName) );
                if( Data < 0 ) continue;
                _tprintf( _T("        responsible mail addr = %s\n"), pName );

                /* Print out the serial, refresh, retry, expire and default TTL. */
                _tprintf( _T("        serial = ()\n") );
                _tprintf( _T("        refresh = ()\n") );
                _tprintf( _T("        retry = ()\n") );
                _tprintf( _T("        expire = ()\n") );
                _tprintf( _T("        default TTL = ()\n") );
            }
        }
    }

    if( NumAdditional )
    {
        _tprintf( _T("    ADDITIONAL:\n") );

        for( k = 0; k < NumAdditional; k += 1 )
        {
            Data = DecodeRecord( Packet, BufferLength, i, pName, sizeof(pName), &Record );
            if( Data < 0 ) goto done;
            i = Data + Record.DataLength;

            _tprintf( _T("    ->  %s\n"), pName );
            _tprintf( _T("        type = %s, class = %s, dlen = %d\n"),
                      TypeIDtoTypeName( Record.Type ),
                      ClassIDtoClassName( Record.Class ),
                      Record.DataLength );

            /* TODO: There might be more types? */
            if( TYPE_A == Record.Type && Record.DataLength == 4 )
            {
                inet_ntop( AF_INET, &Packet[Data], pName, sizeof(pName) );
                _tprintf( _T("        internet address = %s\n"), pName );
                _tprintf( _T("        ttl = %d ()\n"), (int)Record.TTL );
            }
        }
    }

done:
    _tprintf( _T("\n------------\n") );
}

PCHAR OpcodeIDtoOpcodeName( UCHAR Opcode )
{
    switch( Opcode & 0x0F )
    {
    case OPCODE_QUERY:
        return OpcodeQuery;

    case OPCODE_IQUERY:
        return OpcodeIQuery;

    case OPCODE_STATUS:
        return OpcodeStatus;

    default:
        return OpcodeReserved;
    }
}

PCHAR RCodeIDtoRCodeName( UCHAR RCode )
{
    switch( RCode & 0x0F )
    {
    case RCODE_NOERROR:
        return RCodeNOERROR;

    case RCODE_FORMERR:
        return RCodeFORMERR;

    case RCODE_FAILURE:
        return RCodeFAILURE;

    case RCODE_NXDOMAIN:
        return RCodeNXDOMAIN;

    case RCODE_NOTIMP:
        return RCodeNOTIMP;

    case RCODE_REFUSED:
        return RCodeREFUSED;

    default:
        return RCodeReserved;
    }
}

PCHAR TypeIDtoTypeName( USHORT TypeID )
{
    switch( TypeID )
    {
    case TYPE_A:
        return TypeA;

    case TYPE_NS:
        return TypeNS;

    case TYPE_CNAME:
        return TypeCNAME;

    case TYPE_SOA:
        return TypeSOA;

    case TYPE_WKS:
        return TypeSRV;

    case TYPE_PTR:
        return TypePTR;

    case TYPE_MX:
        return TypeMX;

    case TYPE_ANY:
        return TypeAny;

    default:
        return "Unknown";
    }
}

USHORT TypeNametoTypeID( PCHAR TypeName )
{
    if( !strncmp( TypeName, TypeA, strlen( TypeA ) ) ) return TYPE_A;
    if( !strncmp( TypeName, TypeNS, strlen( TypeNS ) ) ) return TYPE_NS;
    if( !strncmp( TypeName, TypeCNAME, strlen( TypeCNAME ) ) ) return TYPE_CNAME;
    if( !strncmp( TypeName, TypeSOA, strlen( TypeSOA ) ) ) return TYPE_SOA;
    if( !strncmp( TypeName, TypeSRV, strlen( TypeSRV ) ) ) return TYPE_WKS;
    if( !strncmp( TypeName, TypePTR, strlen( TypePTR ) ) ) return TYPE_PTR;
    if( !strncmp( TypeName, TypeMX, strlen( TypeMX ) ) ) return TYPE_MX;
    if( !strncmp( TypeName, TypeAny, strlen( TypeAny ) ) ) return TYPE_ANY;

    return 0;
}

PCHAR ClassIDtoClassName( USHORT ClassID )
{
    switch( ClassID )
    {
    case CLASS_IN:
        return ClassIN;

    case CLASS_ANY:
        return ClassAny;

    default:
        return "Unknown";
    }
}

USHORT ClassNametoClassID( PCHAR ClassName )
{
    if( !strncmp( ClassName, ClassIN, strlen( ClassIN ) ) ) return CLASS_IN;
    if( !strncmp( ClassName, ClassAny, strlen( ClassAny ) ) ) return CLASS_ANY;

    return 0;
}
