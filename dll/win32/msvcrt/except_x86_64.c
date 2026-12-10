/*
 * msvcrt C++ exception handling
 *
 * Copyright 2011 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#if defined(__x86_64__) && !defined(__arm64ec__)

#include <stdarg.h>
#include "include/fpieee.h"
#define longjmp ms_longjmp  /* avoid prototype mismatch */
#include <setjmp.h>
#undef longjmp

#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "msvcrt.h"
#include "wine/exception.h"
#include "excpt.h"
#include "wine/debug.h"

#include "cppexcept.h"

WINE_DEFAULT_DEBUG_CHANNEL(seh);

extern void *call_exc_handler( void *handler, ULONG_PTR frame, UINT flags );
__ASM_GLOBAL_FUNC( call_exc_handler,
                   "subq $0x28,%rsp\n\t"
                   __ASM_CFI(".cfi_adjust_cfa_offset 0x28\n\t")
                   __ASM_SEH(".seh_stackalloc 0x28\n\t")
                   __ASM_SEH(".seh_endprologue\n\t")
                   "movq %rcx, 0x0(%rsp)\n\t"
                   "movl %r8d, 0x8(%rsp)\n\t"
                   "movq %rdx, 0x10(%rsp)\n\t"
                   "callq *%rcx\n\t"
                   "addq $0x28,%rsp\n\t"
                   __ASM_CFI(".cfi_adjust_cfa_offset -0x28\n\t")
                   "ret" )


/*******************************************************************
 *		call_catch_handler
 */
void *call_catch_handler( EXCEPTION_RECORD *rec )
{
    ULONG_PTR frame = rec->ExceptionInformation[1];
    void *handler = (void *)rec->ExceptionInformation[5];

    TRACE( "calling %p frame %Ix\n", handler, frame );
    return call_exc_handler( handler, frame, 0x100 );
}


/*******************************************************************
 *		call_unwind_handler
 */
void *call_unwind_handler( void *handler, ULONG_PTR frame, DISPATCHER_CONTEXT *dispatch )
{
    TRACE( "calling %p frame %Ix\n", handler, frame );
    return call_exc_handler( handler, frame, 0x100 );
}


/*******************************************************************
 *		get_exception_pc
 */
ULONG_PTR get_exception_pc( DISPATCHER_CONTEXT *dispatch )
{
    return dispatch->ControlPc;
}


#ifndef __REACTOS__
/*******************************************************************
 *		longjmp (MSVCRT.@)
 */
#ifndef __WINE_PE_BUILD
void __cdecl longjmp( _JUMP_BUFFER *jmp, int retval )
{
    EXCEPTION_RECORD rec;

    if (!retval) retval = 1;
    if (jmp->Frame)
    {
        rec.ExceptionCode = STATUS_LONGJUMP;
        rec.ExceptionFlags = 0;
        rec.ExceptionRecord = NULL;
        rec.ExceptionAddress = NULL;
        rec.NumberParameters = 1;
        rec.ExceptionInformation[0] = (DWORD_PTR)jmp;
        RtlUnwind( (void *)jmp->Frame, (void *)jmp->Rip, &rec, IntToPtr(retval) );
    }
    __wine_longjmp( (__wine_jmp_buf *)jmp, retval );
}
#endif
#endif // __REACTOS__

/*******************************************************************
 *		_local_unwind (MSVCRT.@)
 */
void __cdecl _local_unwind( void *frame, void *target )
{
    RtlUnwind( frame, target, NULL, 0 );
}

static ULONG decode_modrm_operand_length( const unsigned char *ip, ULONG pos, ULONG modrm )
{
    ULONG length = pos + 3;
    ULONG mode = modrm >> 6;
    ULONG rm = modrm & 7;

    if (mode == 3)
        return length;
    if (rm == 4)
    {
        ULONG sib = ip[length];

        length++;
        if (mode == 0 && (sib & 7) == 5)
            return length + 4;
    }
    if (mode == 0)
    {
        if (rm == 5)
            return length + 4;
        return length;
    }
    if (mode == 1)
        return length + 1;
    return length + 4;
}

static BOOL decode_scalar_divsd( CONTEXT *context, ULONG *destination, ULONG *instruction_length )
{
    const unsigned char *ip = (const unsigned char *)context->Rip;
    unsigned int pos = 0;
    unsigned int rex = 0;
    BOOL have_f2_prefix = FALSE;
    unsigned int modrm;

    for (;;)
    {
        if (ip[pos] == 0xf2)
        {
            have_f2_prefix = TRUE;
            pos++;
            continue;
        }
        if (ip[pos] >= 0x40 && ip[pos] <= 0x4f)
        {
            rex = ip[pos];
            pos++;
            continue;
        }
        break;
    }

    if (!have_f2_prefix || ip[pos] != 0x0f || ip[pos + 1] != 0x5e)
        return FALSE;

    modrm = ip[pos + 2];
    *destination = ((modrm >> 3) & 7) | ((rex & 4) ? 8 : 0);
    *instruction_length = decode_modrm_operand_length(ip, pos, modrm);
    return TRUE;
}

/*********************************************************************
 *              handle_fpieee_flt
 */
int handle_fpieee_flt( __msvcrt_ulong exception_code, EXCEPTION_POINTERS *ep,
                       int (__cdecl *handler)(_FPIEEE_RECORD*) )
{
    CONTEXT *context = ep->ContextRecord;
    ULONG mxcsr = context->FltSave.MxCsr;
    ULONG destination;
    ULONG instruction_length;
    _FPIEEE_RECORD rec;
    int ret;

    memset(&rec, 0, sizeof(rec));
    rec.RoundingMode = (mxcsr >> 13) & 3;
    rec.Precision = _FpPrecisionFull;
    rec.Status.InvalidOperation = ((mxcsr & 0x0001) != 0);
    rec.Status.ZeroDivide = ((mxcsr & 0x0004) != 0);
    rec.Status.Overflow = ((mxcsr & 0x0008) != 0);
    rec.Status.Underflow = ((mxcsr & 0x0010) != 0);
    rec.Status.Inexact = ((mxcsr & 0x0020) != 0);
    rec.Enable.InvalidOperation = ((mxcsr & 0x0080) == 0);
    rec.Enable.ZeroDivide = ((mxcsr & 0x0200) == 0);
    rec.Enable.Overflow = ((mxcsr & 0x0400) == 0);
    rec.Enable.Underflow = ((mxcsr & 0x0800) == 0);
    rec.Enable.Inexact = ((mxcsr & 0x1000) == 0);
    rec.Cause.InvalidOperation = rec.Enable.InvalidOperation & rec.Status.InvalidOperation;
    rec.Cause.ZeroDivide = rec.Enable.ZeroDivide & rec.Status.ZeroDivide;
    rec.Cause.Overflow = rec.Enable.Overflow & rec.Status.Overflow;
    rec.Cause.Underflow = rec.Enable.Underflow & rec.Status.Underflow;
    rec.Cause.Inexact = rec.Enable.Inexact & rec.Status.Inexact;

    /* TODO: decode the remaining SSE floating-point instructions. */
    if (!decode_scalar_divsd(context, &destination, &instruction_length))
    {
        FIXME("unsupported opcode at %p\n", (void *)context->Rip);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    rec.Operation = _FpCodeDivide;
    rec.Operand1.OperandValid = 1;
    rec.Operand1.Format = _FpFormatFp64;
    memcpy(&rec.Operand1.Value.Fp64Value, &context->FltSave.XmmRegisters[destination].Low,
           sizeof(rec.Operand1.Value.Fp64Value));

    ret = handler(&rec);
    if (ret == EXCEPTION_CONTINUE_EXECUTION)
        context->Rip += instruction_length;
    return ret;
}

#if _MSVCR_VER>=110 && _MSVCR_VER<=120
/* FIXME: winnt.h does not declare RtlVirtualUnwind2 */
NTSYSAPI NTSTATUS WINAPI RtlVirtualUnwind2(ULONG,ULONG_PTR,ULONG_PTR,RUNTIME_FUNCTION*,CONTEXT*,BOOLEAN*,void**,ULONG_PTR*,KNONVOLATILE_CONTEXT_POINTERS*,ULONG_PTR*,ULONG_PTR*,PEXCEPTION_ROUTINE*,ULONG);

/*********************************************************************
 *  __crtCapturePreviousContext (MSVCR110.@)
 */
void __cdecl __crtCapturePreviousContext( CONTEXT *ctx )
{
    UNWIND_HISTORY_TABLE table;
    RUNTIME_FUNCTION *func;
    PEXCEPTION_ROUTINE handler;
    ULONG_PTR frame, base;
    void *data;
    ULONG i;

    RtlCaptureContext( ctx );
    for (i = 0; i < 2; i++)
    {
        if (!(func = RtlLookupFunctionEntry( ctx->Rip, &base, &table ))) break;
        if (RtlVirtualUnwind2( UNW_FLAG_NHANDLER, base, ctx->Rip, func, ctx, NULL,
                               &data, &frame, NULL, NULL, NULL, &handler, 0 )) break;
        if (!ctx->Rip) break;
        if (!frame) break;
    }
}
#endif

#endif  /* __x86_64__ */
