/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The client surfaces producers publish for their windows and the compositor reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

#define W32K_DX_PUBLISH_FLAGS                                                                                  \
    (DWM_DX_PUBLISH_PREMULTIPLIED | DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_SCANOUT | DWM_DX_PUBLISH_LAYER | \
     DWM_DX_PUBLISH_SOURCE_REGION)
#define W32K_DX_UPDATE_FLAGS (DWM_DX_PUBLISH_PREMULTIPLIED | DWM_DX_UPDATE_PREMULTIPLIED)

static
BOOLEAN
W32kIntersectRectl(
    _Out_ PRECTL Out,
    _In_ const RECTL *First,
    _In_ const RECTL *Second)
{
    Out->left = max(First->left, Second->left);
    Out->top = max(First->top, Second->top);
    Out->right = min(First->right, Second->right);
    Out->bottom = min(First->bottom, Second->bottom);
    if (Out->left < Out->right && Out->top < Out->bottom)
        return TRUE;
    RtlZeroMemory(Out, sizeof(*Out));
    return FALSE;
}

static
ULONGLONG
W32kNextDxUpdateId(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    State->NextDxUpdateId++;
    ASSERT(State->NextDxUpdateId != 0);
    return State->NextDxUpdateId;
}

static
VOID
W32kWakeDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLockedExclusive());

    Redirection->WholeDamaged = TRUE;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
VOID
W32kCompleteDxPublication(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_DX_PUBLICATION Publication)
{
    PW32K_REDIRECTION Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Publication->SurfaceId < DWM_MAX_SURFACES);
    ASSERT(Publication->ReadyEvent != NULL);
    ASSERT(State->PublicationCount != 0);

    Redirection = State->Surfaces[Publication->SurfaceId];
    if (Redirection != NULL && Redirection->Dx.Publication == Publication)
    {
        ASSERT(!Publication->Retired);
        ASSERT(Redirection->Dx.Generation == Publication->Generation);
        ASSERT(Redirection->Dx.PublishedUpdateId == Publication->UpdateId);
        Redirection->Dx.Publication = NULL;
        if (Publication->UpdateId > Redirection->Dx.ConsumedUpdateId)
            Redirection->Dx.ConsumedUpdateId = Publication->UpdateId;
    }
    KeSetEvent(Publication->ReadyEvent, IO_NO_INCREMENT, FALSE);
    ObDereferenceObject(Publication->ReadyEvent);
    RemoveEntryList(&Publication->Link);
    State->PublicationCount--;
    ExFreePoolWithTag(Publication, W32K_TAG_COMPOSE);
}

static
PW32K_DX_PUBLICATION
W32kFindDxPublication(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    PW32K_DX_PUBLICATION Publication;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Entry->Flink)
    {
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        if (Publication->SurfaceId == Request->SurfaceId && Publication->Generation == Request->Generation &&
            Publication->UpdateId == Request->UpdateId)
        {
            return Publication;
        }
    }
    return NULL;
}

static
VOID
W32kReplaceDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    PW32K_DX_PUBLICATION Publication = Dx->Publication;
    BOOLEAN Shown = Dx->PublishedUpdateId != 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Publication != NULL)
    {
        ASSERT(Publication->Retained);
        Dx->Publication = NULL;
        if (!Publication->Delivered || Publication->Idle)
            W32kCompleteDxPublication(State, Publication);
    }
    if (Dx->ReadyEvent != NULL)
    {
        if (Dx->Info.Version == DWM_DX_SURFACE_INFO_VERSION)
            KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(Dx->ReadyEvent);
    }
    RtlZeroMemory(Dx, sizeof(*Dx));
    if (Shown)
        W32kWakeDxSurface(State, Redirection);
}

VOID
W32kFreeDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_PUBLICATION Publication;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->SurfaceId < DWM_MAX_SURFACES);
    ASSERT(State->Surfaces[Redirection->SurfaceId] == Redirection);

    Redirection->Dx.Publication = NULL;
    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Next)
    {
        Next = Entry->Flink;
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        if (Publication->SurfaceId != Redirection->SurfaceId || Publication->Retired)
            continue;
        if (Publication->Delivered)
            Publication->Retired = TRUE;
        else
            W32kCompleteDxPublication(State, Publication);
    }
    W32kReplaceDxSurface(State, Redirection);
    ASSERT(Redirection->Dx.GlobalShare == 0);
    ASSERT(Redirection->Dx.ReadyEvent == NULL);
}

VOID
W32kDrainDxPublications(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ BOOLEAN RetiredOnly)
{
    PW32K_DX_PUBLICATION Publication;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Next)
    {
        Next = Entry->Flink;
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        if (!RetiredOnly || Publication->Retired)
            W32kCompleteDxPublication(State, Publication);
    }
    ASSERT(RetiredOnly || IsListEmpty(&State->Publications));
    ASSERT(RetiredOnly || State->PublicationCount == 0);
}

BOOLEAN
W32kHasDxContent(
    _In_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLocked());
    return Redirection->Dx.GlobalShare != 0 && Redirection->Dx.PublishedUpdateId != 0;
}

VOID
W32kFillFrameDx(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out)
{
    PW32K_WINDOW TopLevel = Redirection->Window;
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    PW32K_WINDOW Source;
    RECTL Backing;
    RECTL Client;
    RECTL Clip;
    BOOLEAN Native;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kHasDxContent(Redirection))
        return;
    Source = W32kValidateWindow((HWND)(ULONG_PTR)Dx->Window);
    if (Source == NULL || W32kRedirectionTopLevel(Source) != TopLevel)
    {
        W32kFreeDxSurface(State, Redirection);
        return;
    }

    Client.left = Source->ClientRect.left - TopLevel->WindowRect.left;
    Client.top = Source->ClientRect.top - TopLevel->WindowRect.top;
    Client.right = Client.left + (Source->ClientRect.right - Source->ClientRect.left);
    Client.bottom = Client.top + (Source->ClientRect.bottom - Source->ClientRect.top);
    Backing.left = 0;
    Backing.top = 0;
    Backing.right = Out->cx;
    Backing.bottom = Out->cy;
    Out->DxClientX = Client.left;
    Out->DxClientY = Client.top;
    (VOID)W32kIntersectRectl(&Out->DxClip, &Client, &Backing);
    Native = (Dx->Flags & DWM_DX_PUBLISH_LAYER) || Dx->Info.Version == DWM_DX_SURFACE_INFO_VERSION;
    Out->DxDrawWidth = Native ? Dx->Info.Width : (ULONG)(Client.right - Client.left);
    Out->DxDrawHeight = Native ? Dx->Info.Height : (ULONG)(Client.bottom - Client.top);
    if (Dx->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Out->DxClientX += Dx->LayerX;
        Out->DxClientY += Dx->LayerY;
        Clip = Dx->LayerClip;
        Clip.left += Client.left;
        Clip.top += Client.top;
        Clip.right += Client.left;
        Clip.bottom += Client.top;
        Backing = Out->DxClip;
        (VOID)W32kIntersectRectl(&Out->DxClip, &Backing, &Clip);
    }

    Out->DxGlobalShare = Dx->GlobalShare;
    Out->DxGeneration = Dx->Generation;
    Out->DxAdapterLuid = Dx->AdapterLuid;
    Out->DxUpdateId = Dx->PublishedUpdateId;
    Out->DxWidth = Dx->Info.Width;
    Out->DxHeight = Dx->Info.Height;
    Out->DxPitch = Dx->Info.Pitch;
    Out->DxFormat = Dx->Info.Format;
    Out->DxSourceX = Dx->SourceX;
    Out->DxSourceY = Dx->SourceY;
    Out->DxSourceWidth = Dx->SourceWidth;
    Out->DxSourceHeight = Dx->SourceHeight;
    if (Dx->Flags & DWM_DX_PUBLISH_PREMULTIPLIED)
        Out->LayerFlags |= DWM_WINDOW_DX_PREMULTIPLIED_ALPHA;
    if (Dx->Flags & DWM_DX_PUBLISH_RETAINED)
        Out->LayerFlags |= DWM_WINDOW_DX_RETAINED;
    if (Dx->Flags & DWM_DX_PUBLISH_SCANOUT)
        Out->LayerFlags |= DWM_WINDOW_DX_SCANOUT;
    if (Dx->Publication != NULL)
    {
        ASSERT(Dx->Publication->UpdateId == Dx->PublishedUpdateId);
        Dx->Publication->Delivered = TRUE;
        Dx->Publication->Idle = FALSE;
    }
}

static
BOOLEAN
W32kIsValidDxLayer(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const LONG Limit = W32K_DX_LAYER_COORDINATE_LIMIT;

    return Request->Info.Width <= W32K_DX_LAYER_DIMENSION_LIMIT &&
           Request->Info.Height <= W32K_DX_LAYER_DIMENSION_LIMIT && Request->LayerOffsetX >= -Limit &&
           Request->LayerOffsetX <= Limit && Request->LayerOffsetY >= -Limit && Request->LayerOffsetY <= Limit &&
           Request->LayerClip.left >= -Limit && Request->LayerClip.right <= Limit &&
           Request->LayerClip.top >= -Limit && Request->LayerClip.bottom <= Limit &&
           Request->LayerClip.left <= Request->LayerClip.right && Request->LayerClip.top <= Request->LayerClip.bottom;
}

static
BOOLEAN
W32kIsValidDxPublication(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const DWM_DX_SHARED_SURFACE_INFO *Info = &Request->Info;
    ULONG Flags = Request->Flags;

    if (Info->Version != DWM_DX_SURFACE_INFO_VERSION_GPU || Info->Pitch != 0 || (Flags & ~W32K_DX_PUBLISH_FLAGS))
        return FALSE;
    if ((Flags & DWM_DX_PUBLISH_LAYER) && !W32kIsValidDxLayer(Request))
        return FALSE;
    if ((Flags & DWM_DX_PUBLISH_SCANOUT) && !(Flags & DWM_DX_PUBLISH_RETAINED))
        return FALSE;
    if (Flags & DWM_DX_PUBLISH_SOURCE_REGION)
    {
        if (Flags & (DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_SCANOUT))
            return FALSE;
        if (Request->SourceWidth == 0 || Request->SourceHeight == 0 || Request->SourceX >= Info->Width ||
            Request->SourceY >= Info->Height || Request->SourceWidth > Info->Width - Request->SourceX ||
            Request->SourceHeight > Info->Height - Request->SourceY)
        {
            return FALSE;
        }
    }
    switch (Info->Format)
    {
        case DWM_DX_FORMAT_B8G8R8A8_UNORM:
        case DWM_DX_FORMAT_R8G8B8A8_UNORM:
        case DWM_DX_FORMAT_R10G10B10A2_UNORM:
        case DWM_DX_FORMAT_R16G16B16A16_FLOAT:
            break;
        default:
            return FALSE;
    }
    return Request->UpdateRect.left == 0 && Request->UpdateRect.top == 0 &&
           (ULONG)Request->UpdateRect.right == Info->Width && (ULONG)Request->UpdateRect.bottom == Info->Height;
}

static
BOOLEAN
W32kIsValidDxRegistration(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const DWM_DX_SHARED_SURFACE_INFO *Info = &Request->Info;

    return Info->Version == DWM_DX_SURFACE_INFO_VERSION && Info->Format == DWM_DX_FORMAT_B8G8R8A8_UNORM &&
           Info->Width <= MAXULONG / sizeof(ULONG) && Info->Pitch >= Info->Width * sizeof(ULONG) &&
           Info->Height <= MAXULONG / Info->Pitch;
}

static
NTSTATUS
W32kCaptureDxSurface(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _Out_ PKEVENT *ReadyEvent,
    _Out_ PW32K_DX_PUBLICATION *Publication)
{
    BOOLEAN Publish = Request->Action == DWM_DX_SURFACE_PUBLISH;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    *ReadyEvent = NULL;
    *Publication = NULL;
    if (Request->GlobalShare == 0 || Request->ReadyEvent == 0 || Request->ReadyEvent > (ULONGLONG)MAXULONG_PTR ||
        Request->Info.Magic != DWM_DX_SURFACE_INFO_MAGIC || Request->Info.Width == 0 || Request->Info.Height == 0 ||
        Request->Info.Width > MAXLONG || Request->Info.Height > MAXLONG)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Publish ? !W32kIsValidDxPublication(Request) : !W32kIsValidDxRegistration(Request))
        return STATUS_INVALID_PARAMETER;

    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Request->ReadyEvent, EVENT_MODIFY_STATE, *ExEventObjectType,
                                       UserMode, (PVOID *)ReadyEvent, NULL);
    if (!NT_SUCCESS(Status))
    {
        *ReadyEvent = NULL;
        return Status;
    }
    if (!Publish)
        return STATUS_SUCCESS;

    if ((*ReadyEvent)->Header.Type != (UCHAR)NotificationEvent)
        Status = STATUS_INVALID_PARAMETER;
    else
        Status = W32kValidateDxShareOwner(&Request->AdapterLuid, Request->GlobalShare);
    if (NT_SUCCESS(Status))
    {
        *Publication = ExAllocatePoolZero(PagedPool, sizeof(**Publication), W32K_TAG_COMPOSE);
        if (*Publication == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(*ReadyEvent);
        *ReadyEvent = NULL;
    }
    return Status;
}

static
NTSTATUS
W32kWriteDxExchange(
    _Out_ PVOID User,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*Request), sizeof(ULONG));
        *(volatile DWM_DX_SURFACE_EXCHANGE *)User = *Request;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
W32kDxProducerWindow(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _Out_ PW32K_WINDOW *Source,
    _Out_ PW32K_WINDOW *TopLevel)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    *Source = NULL;
    *TopLevel = NULL;
    if (Request->Window == 0 || Request->Window > (ULONGLONG)MAXULONG_PTR)
        return STATUS_INVALID_HANDLE;
    Window = W32kValidateWindow((HWND)(ULONG_PTR)Request->Window);
    if (Window == NULL)
        return Request->Action == DWM_DX_SURFACE_UNREGISTER ? STATUS_NOT_FOUND : STATUS_ACCESS_DENIED;
    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return STATUS_NOT_FOUND;
    if (Window->Thread == NULL || Window->Thread->Process->Process != PsGetCurrentProcess())
        return STATUS_ACCESS_DENIED;
    *TopLevel = W32kRedirectionTopLevel(Window);
    if (*TopLevel == NULL || !W32kIsComposedTopLevel(*TopLevel))
    {
        *TopLevel = NULL;
        return STATUS_NOT_FOUND;
    }
    *Source = Window;
    return STATUS_SUCCESS;
}

static
BOOLEAN
W32kIsDxClientPlaced(
    _In_ PW32K_WINDOW Source,
    _In_ const W32K_DX_SURFACE *Dx)
{
    LONG Width = Source->ClientRect.right - Source->ClientRect.left;
    LONG Height = Source->ClientRect.bottom - Source->ClientRect.top;

    return Width > 0 && Height > 0 && (ULONG)Width == Dx->Info.Width && (ULONG)Height == Dx->Info.Height;
}

static
BOOLEAN
W32kIsSameDxResource(
    _In_ const W32K_DX_SURFACE *Dx,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    return Dx->GlobalShare != 0 && Dx->GlobalShare == Request->GlobalShare && Dx->Window == Request->Window &&
           RtlEqualMemory(&Dx->AdapterLuid, &Request->AdapterLuid, sizeof(LUID));
}

static
NTSTATUS
W32kDxRegister(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PKEVENT *ReadyEvent)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    LONG Width = Source->ClientRect.right - Source->ClientRect.left;
    LONG Height = Source->ClientRect.bottom - Source->ClientRect.top;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(*ReadyEvent != NULL);

    if (Width <= 0 || Height <= 0 || Request->Info.Width != (ULONG)Width || Request->Info.Height != (ULONG)Height)
        return STATUS_INVALID_PARAMETER;
    if (Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
        return STATUS_DEVICE_BUSY;

    Request->SurfaceId = Redirection->SurfaceId;
    Request->Generation = W32kNextRedirectionGeneration(State);
    Request->UpdateId = 0;
    Status = W32kWriteDxExchange(User, Request);
    if (!NT_SUCCESS(Status))
        return Status;

    W32kReplaceDxSurface(State, Redirection);
    Dx->Window = Request->Window;
    Dx->AdapterLuid = Request->AdapterLuid;
    Dx->GlobalShare = Request->GlobalShare;
    Dx->Generation = Request->Generation;
    Dx->Info = Request->Info;
    Dx->SourceWidth = Request->Info.Width;
    Dx->SourceHeight = Request->Info.Height;
    Dx->ReadyEvent = *ReadyEvent;
    *ReadyEvent = NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxPublish(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PKEVENT *ReadyEvent,
    _Inout_ PW32K_DX_PUBLICATION *Publication)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    PW32K_DX_PUBLICATION Record;
    BOOLEAN Supersede;
    ULONGLONG UpdateId;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(*ReadyEvent != NULL);
    ASSERT(*Publication != NULL);

    if (State->PublicationCount >= W32K_DX_MAX_PUBLICATIONS)
        return STATUS_INSUFFICIENT_RESOURCES;
    Supersede = (Request->Flags & DWM_DX_PUBLISH_RETAINED) && (Dx->Flags & DWM_DX_PUBLISH_RETAINED);
    if (!Supersede && Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
        return STATUS_DEVICE_BUSY;

    Request->SurfaceId = Redirection->SurfaceId;
    if (W32kIsSameDxResource(Dx, Request) && RtlEqualMemory(&Dx->Info, &Request->Info, sizeof(Dx->Info)))
        Request->Generation = Dx->Generation;
    else
        Request->Generation = W32kNextRedirectionGeneration(State);
    Request->UpdateId = State->NextDxUpdateId + 1;
    Status = W32kWriteDxExchange(User, Request);
    if (!NT_SUCCESS(Status))
        return Status;
    UpdateId = W32kNextDxUpdateId(State);
    ASSERT(UpdateId == Request->UpdateId);

    W32kReplaceDxSurface(State, Redirection);
    Dx->Window = Request->Window;
    Dx->AdapterLuid = Request->AdapterLuid;
    Dx->GlobalShare = Request->GlobalShare;
    Dx->Generation = Request->Generation;
    Dx->Flags = Request->Flags;
    Dx->Info = Request->Info;
    if (Request->Flags & DWM_DX_PUBLISH_SOURCE_REGION)
    {
        Dx->SourceX = Request->SourceX;
        Dx->SourceY = Request->SourceY;
        Dx->SourceWidth = Request->SourceWidth;
        Dx->SourceHeight = Request->SourceHeight;
    }
    else
    {
        Dx->SourceWidth = Request->Info.Width;
        Dx->SourceHeight = Request->Info.Height;
    }
    if (Request->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Dx->LayerX = Request->LayerOffsetX;
        Dx->LayerY = Request->LayerOffsetY;
        Dx->LayerClip = Request->LayerClip;
    }
    ASSERT(Dx->SourceX < Dx->Info.Width && Dx->SourceY < Dx->Info.Height);
    ASSERT(Dx->SourceWidth <= Dx->Info.Width - Dx->SourceX);
    ASSERT(Dx->SourceHeight <= Dx->Info.Height - Dx->SourceY);

    Dx->ReadyEvent = *ReadyEvent;
    *ReadyEvent = NULL;
    KeClearEvent(Dx->ReadyEvent);
    Record = *Publication;
    *Publication = NULL;
    ObReferenceObject(Dx->ReadyEvent);
    Record->ReadyEvent = Dx->ReadyEvent;
    Record->SurfaceId = Redirection->SurfaceId;
    Record->Generation = Dx->Generation;
    Record->UpdateId = UpdateId;
    Record->Retained = (Request->Flags & DWM_DX_PUBLISH_RETAINED) != 0;
    InsertTailList(&State->Publications, &Record->Link);
    State->PublicationCount++;
    Dx->Publication = Record;
    Dx->IssuedUpdateId = UpdateId;
    Dx->PublishedUpdateId = UpdateId;
    W32kWakeDxSurface(State, Redirection);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxIssue(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    ULONGLONG UpdateId;
    NTSTATUS Status;

    PAGED_CODE();

    if (!W32kIsSameDxResource(Dx, Request) || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION ||
        !W32kIsDxClientPlaced(Source, Dx))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Dx->IssuedUpdateId > Dx->ConsumedUpdateId && Dx->PublishedUpdateId != Dx->IssuedUpdateId)
        return STATUS_DEVICE_BUSY;
    ASSERT(Dx->ReadyEvent != NULL);
    ASSERT(Dx->Publication == NULL);

    Request->SurfaceId = Redirection->SurfaceId;
    Request->Generation = Dx->Generation;
    Request->UpdateId = State->NextDxUpdateId + 1;
    Status = W32kWriteDxExchange(User, Request);
    if (!NT_SUCCESS(Status))
        return Status;
    UpdateId = W32kNextDxUpdateId(State);
    ASSERT(UpdateId == Request->UpdateId);
    Dx->IssuedUpdateId = UpdateId;
    KeClearEvent(Dx->ReadyEvent);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxUpdate(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;

    PAGED_CODE();

    if (Dx->GlobalShare == 0)
        return STATUS_NOT_FOUND;
    if (Dx->Window != Request->Window || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION || Request->UpdateId == 0 ||
        Request->UpdateId != Dx->IssuedUpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Dx->ReadyEvent != NULL);
    if (!W32kIsDxClientPlaced(Source, Dx))
    {
        if (Request->UpdateId > Dx->ConsumedUpdateId)
            Dx->ConsumedUpdateId = Request->UpdateId;
        KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        return STATUS_NOT_FOUND;
    }
    if (Request->Flags & DWM_DX_UPDATE_CANCEL)
    {
        if (Request->Flags != DWM_DX_UPDATE_CANCEL || Request->UpdateId <= Dx->ConsumedUpdateId)
            return STATUS_INVALID_PARAMETER;
        if (Request->UpdateId == Dx->PublishedUpdateId)
            return STATUS_DEVICE_BUSY;
        Dx->ConsumedUpdateId = Request->UpdateId;
        KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        return STATUS_SUCCESS;
    }
    if (Request->Flags & ~W32K_DX_UPDATE_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if (Request->Flags & DWM_DX_UPDATE_PREMULTIPLIED)
        Dx->Flags |= DWM_DX_PUBLISH_PREMULTIPLIED;
    else
        Dx->Flags &= ~DWM_DX_PUBLISH_PREMULTIPLIED;
    /* TODO: the rectangle an update changed, for a compositor that redraws only what changed; the whole client is redrawn */
    Dx->PublishedUpdateId = Request->UpdateId;
    W32kWakeDxSurface(State, Redirection);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxProducerAction(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _Inout_ PKEVENT *ReadyEvent,
    _Inout_ PW32K_DX_PUBLICATION *Publication)
{
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW TopLevel;
    PW32K_WINDOW Source;
    PW32K_DX_SURFACE Dx;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == NULL)
        return STATUS_DEVICE_NOT_READY;
    Status = W32kDxProducerWindow(Request, &Source, &TopLevel);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Request->Action == DWM_DX_SURFACE_REGISTER || Request->Action == DWM_DX_SURFACE_PUBLISH)
    {
        Redirection = W32kGetCompositionEntry(TopLevel);
        if (Redirection == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Redirection = TopLevel->Redirection;
        if (Redirection == NULL)
            return STATUS_NOT_FOUND;
    }
    ASSERT(Redirection->Window == TopLevel);
    Dx = &Redirection->Dx;

    switch (Request->Action)
    {
        case DWM_DX_SURFACE_REGISTER:
            return W32kDxRegister(State, User, Request, Source, Redirection, ReadyEvent);
        case DWM_DX_SURFACE_PUBLISH:
            return W32kDxPublish(State, User, Request, Redirection, ReadyEvent, Publication);
        case DWM_DX_SURFACE_UNREGISTER:
            if (!W32kIsSameDxResource(Dx, Request) || Dx->Generation != Request->Generation)
                return STATUS_NOT_FOUND;
            if (!(Dx->Flags & DWM_DX_PUBLISH_RETAINED) && Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
                return STATUS_DEVICE_BUSY;
            W32kFreeDxSurface(State, Redirection);
            return STATUS_SUCCESS;
        case DWM_DX_SURFACE_PLACE:
            if (!W32kIsSameDxResource(Dx, Request) || !(Dx->Flags & DWM_DX_PUBLISH_LAYER) ||
                Request->Flags != DWM_DX_PUBLISH_LAYER || !W32kIsValidDxLayer(Request))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Dx->LayerX = Request->LayerOffsetX;
            Dx->LayerY = Request->LayerOffsetY;
            Dx->LayerClip = Request->LayerClip;
            W32kWakeDxSurface(State, Redirection);
            return STATUS_SUCCESS;
        case DWM_DX_SURFACE_ISSUE:
            return W32kDxIssue(State, User, Request, Source, Redirection);
        case DWM_DX_SURFACE_UPDATE:
            return W32kDxUpdate(State, Request, Source, Redirection);
        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

static
NTSTATUS
W32kDxCompositorAction(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    PW32K_DX_PUBLICATION Publication;
    PW32K_REDIRECTION Redirection;
    PW32K_DX_SURFACE Dx;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == NULL || State->Compositor != PsGetCurrentProcess())
        return STATUS_ACCESS_DENIED;

    Publication = W32kFindDxPublication(State, Request);
    if (Publication != NULL)
    {
        Redirection = State->Surfaces[Publication->SurfaceId];
        if (Request->Action == DWM_DX_SURFACE_IDLE)
        {
            if (!Publication->Retained || !Publication->Delivered)
                return STATUS_INVALID_PARAMETER;
            if (Redirection != NULL && Redirection->Dx.Publication == Publication)
                Publication->Idle = TRUE;
            else
                W32kCompleteDxPublication(State, Publication);
        }
        else if (Request->Action == DWM_DX_SURFACE_RELEASE || !Publication->Retained)
        {
            W32kCompleteDxPublication(State, Publication);
        }
        else if (Redirection != NULL && Redirection->Dx.Publication == Publication &&
                 Publication->UpdateId > Redirection->Dx.ConsumedUpdateId)
        {
            Redirection->Dx.ConsumedUpdateId = Publication->UpdateId;
        }
        return STATUS_SUCCESS;
    }

    if (Request->Action != DWM_DX_SURFACE_CONSUMED)
        return STATUS_NOT_FOUND;
    if (Request->SurfaceId >= DWM_MAX_SURFACES)
        return STATUS_INVALID_PARAMETER;
    Redirection = State->Surfaces[Request->SurfaceId];
    if (Redirection == NULL)
        return STATUS_INVALID_PARAMETER;
    Dx = &Redirection->Dx;
    if (Dx->GlobalShare == 0 || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION ||
        Dx->Generation != Request->Generation || Request->UpdateId == 0 || Request->UpdateId != Dx->PublishedUpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Dx->ReadyEvent != NULL);
    if (Request->UpdateId > Dx->ConsumedUpdateId)
        Dx->ConsumedUpdateId = Request->UpdateId;
    KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kDwmDxSurfaceRequest(
    _In_ PVOID User)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    PW32K_DX_PUBLICATION Publication = NULL;
    PKEVENT ReadyEvent = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_DX_SURFACE_EXCHANGE *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;

    switch (Request.Action)
    {
        case DWM_DX_SURFACE_CONSUMED:
        case DWM_DX_SURFACE_IDLE:
        case DWM_DX_SURFACE_RELEASE:
            W32kEnterUserExclusive();
            Status = W32kDxCompositorAction(W32kComposeState(), &Request);
            W32kLeaveUser();
            return Status;
        case DWM_DX_SURFACE_REGISTER:
        case DWM_DX_SURFACE_PUBLISH:
            Status = W32kCaptureDxSurface(&Request, &ReadyEvent, &Publication);
            if (!NT_SUCCESS(Status))
                return Status;
            break;
        case DWM_DX_SURFACE_UNREGISTER:
        case DWM_DX_SURFACE_PLACE:
        case DWM_DX_SURFACE_ISSUE:
        case DWM_DX_SURFACE_UPDATE:
            break;
        case DWM_DX_SURFACE_ISSUE_GDI:
        case DWM_DX_SURFACE_CANCEL_GDI:
        case DWM_DX_SURFACE_UPDATE_GDI:
            /* TODO: the GPU copy of a redirection bitmap that a producer draws into, which needs the display driver's redirection device bitmap */
            return STATUS_NOT_SUPPORTED;
        default:
            return STATUS_INVALID_PARAMETER;
    }

    W32kEnterUserExclusive();
    Status = W32kDxProducerAction(W32kComposeState(), User, &Request, &ReadyEvent, &Publication);
    W32kLeaveUser();

    if (ReadyEvent != NULL)
        ObDereferenceObject(ReadyEvent);
    if (Publication != NULL)
        ExFreePoolWithTag(Publication, W32K_TAG_COMPOSE);
    return Status;
}
