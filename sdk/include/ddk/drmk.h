/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Content rights of audio streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _DRMK_H_
#define _DRMK_H_

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tagDRMRIGHTS
{
    BOOL CopyProtect;
    ULONG Reserved;
    BOOL DigitalOutputDisable;
} DRMRIGHTS, *PDRMRIGHTS;
typedef const DRMRIGHTS *PCDRMRIGHTS;

#define DEFINE_DRMRIGHTS_DEFAULT(DrmRights) const DRMRIGHTS DrmRights = { FALSE, 0, FALSE }

DEFINE_GUID(IID_IDrmAudioStream, 0x1915C967, 0x3299, 0x48CB, 0xA3, 0xE4, 0x69, 0xFD, 0x1D, 0x1B, 0x30, 0x6E);

#undef INTERFACE
#define INTERFACE IDrmAudioStream
DECLARE_INTERFACE_(IDrmAudioStream, IUnknown)
{
    STDMETHOD_(NTSTATUS, QueryInterface)(THIS_ _In_ REFIID InterfaceId, _Out_ PVOID *Interface) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
    STDMETHOD_(NTSTATUS, SetContentId)(THIS_ _In_ ULONG ContentId, _In_ PCDRMRIGHTS DrmRights) PURE;
};
#undef INTERFACE
typedef IDrmAudioStream *PDRMAUDIOSTREAM;

#define IMP_IDrmAudioStream STDMETHODIMP_(NTSTATUS) SetContentId(_In_ ULONG ContentId, _In_ PCDRMRIGHTS DrmRights);

typedef struct tagDRMFORWARD
{
    DWORD Flags;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    PVOID Context;
} DRMFORWARD, *PDRMFORWARD;
typedef const DRMFORWARD *PCDRMFORWARD;

/* Each routine runs at PASSIVE_LEVEL and has a pointer type for KSP_DRMAUDIOSTREAM_CONTENTID. */
#define DRMK_ROUTINE(Name, PointerType, ...) \
    _IRQL_requires_max_(PASSIVE_LEVEL) NTSTATUS NTAPI Name(__VA_ARGS__); \
    typedef NTSTATUS (NTAPI *PointerType)(__VA_ARGS__)

DRMK_ROUTINE(DrmAddContentHandlers, PFNDRMADDCONTENTHANDLERS,
             _In_ ULONG ContentId, _In_reads_(NumHandlers) PVOID *paHandlers, _In_ ULONG NumHandlers);
DRMK_ROUTINE(DrmCreateContentMixed, PFNDRMCREATECONTENTMIXED,
             _In_reads_(cContentId) PULONG paContentId, _In_ ULONG cContentId, _Out_ PULONG pMixedContentId);
DRMK_ROUTINE(DrmDestroyContent, PFNDRMDESTROYCONTENT,
             _In_ ULONG ContentId);
DRMK_ROUTINE(DrmForwardContentToDeviceObject, PFNDRMFORWARDCONTENTTODEVICEOBJECT,
             _In_ ULONG ContentId, _In_opt_ PVOID Reserved, _In_ PCDRMFORWARD DrmForward);
DRMK_ROUTINE(DrmForwardContentToFileObject, PFNDRMFORWARDCONTENTTOFILEOBJECT,
             _In_ ULONG ContentId, _In_ PFILE_OBJECT FileObject);
DRMK_ROUTINE(DrmForwardContentToInterface, PFNDRMFORWARDCONTENTTOINTERFACE,
             _In_ ULONG ContentId, _In_ PUNKNOWN pUnknown, _In_ ULONG NumMethods);
DRMK_ROUTINE(DrmGetContentRights, PFNDRMGETCONTENTRIGHTS,
             _In_ ULONG ContentId, _Out_ PDRMRIGHTS DrmRights);

#undef DRMK_ROUTINE

/* KSPROPERTY_DRMAUDIOSTREAM_CONTENTID */
typedef struct
{
    ULONG ContentId;
    DRMRIGHTS DrmRights;
} KSDRMAUDIOSTREAM_CONTENTID, *PKSDRMAUDIOSTREAM_CONTENTID;

typedef struct
{
    KSPROPERTY Property;
    PVOID Context;
    PFNDRMADDCONTENTHANDLERS DrmAddContentHandlers;
    PFNDRMCREATECONTENTMIXED DrmCreateContentMixed;
    PFNDRMDESTROYCONTENT DrmDestroyContent;
    PFNDRMFORWARDCONTENTTODEVICEOBJECT DrmForwardContentToDeviceObject;
    PFNDRMFORWARDCONTENTTOFILEOBJECT DrmForwardContentToFileObject;
    PFNDRMFORWARDCONTENTTOINTERFACE DrmForwardContentToInterface;
    PFNDRMGETCONTENTRIGHTS DrmGetContentRights;
} KSP_DRMAUDIOSTREAM_CONTENTID, *PKSP_DRMAUDIOSTREAM_CONTENTID;

#ifdef __cplusplus
}
#endif

#endif /* _DRMK_H_ */
