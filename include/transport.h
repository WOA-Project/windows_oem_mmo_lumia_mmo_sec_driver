#ifndef MMO_SEC_TRANSPORT_H
#define MMO_SEC_TRANSPORT_H

#include <ntddk.h>
#include <wdf.h>

typedef struct _MMO_SSM_TRANSPORT_CONTEXT
{
    /* Target is opened on interface arrival and used for SSM internal IOCTLs. */
    WDFDEVICE Device;
    WDFIOTARGET Target;
    PVOID NotificationEntry;
} MMO_SSM_TRANSPORT_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SSM_TRANSPORT_CONTEXT,
                                   MmoSsmGetTransportContext);

typedef struct _MMO_DIAGCSI_TRANSPORT_CONTEXT
{
    /* Named DiagCSI/NV device target, distinct from the SSM interface target. */
    WDFDEVICE Device;
    WDFIOTARGET Target;
    PVOID NotificationEntry;
} MMO_DIAGCSI_TRANSPORT_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_DIAGCSI_TRANSPORT_CONTEXT,
                                   MmoDiagCsiGetTransportContext);

typedef struct _MMO_SCM_TRANSPORT_CONTEXT
{
    /* SCM interface target used for secure command-envelope IOCTLs. */
    WDFDEVICE Device;
    WDFIOTARGET Target;
    PVOID NotificationEntry;
} MMO_SCM_TRANSPORT_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SCM_TRANSPORT_CONTEXT,
                                   MmoScmGetTransportContext);

typedef struct _MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION
{
    /* Native PnP notification layout consumed by the arrival callbacks. */
    USHORT Version;
    USHORT Size;
    GUID Event;
    GUID InterfaceClassGuid;
    PUNICODE_STRING SymbolicLinkName;
} MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION;

NTSTATUS
MmoSsmInitialize_00411758(WDFDEVICE Device);
NTSTATUS
MmoSsmOpenTarget_00411838(MMO_SSM_TRANSPORT_CONTEXT *Context,
                          PCUNICODE_STRING SymbolicLinkName);
NTSTATUS
MmoSsmSendInternalIoctl_0041196c(WDFDEVICE Device,
                                 ULONG IoctlCode,
                                 PWDF_MEMORY_DESCRIPTOR InputBuffer,
                                 PWDF_MEMORY_DESCRIPTOR OutputBuffer);
NTSTATUS NTAPI
MmoSsmInterfaceNotification_00411a50(PVOID NotificationStructure,
                                     PVOID Context);

NTSTATUS
MmoDiagCsiInitialize_004132cc(WDFDEVICE Device);
NTSTATUS
MmoDiagCsiOpenTarget_004133ac(MMO_DIAGCSI_TRANSPORT_CONTEXT *Context,
                              PCUNICODE_STRING SymbolicLinkName);
NTSTATUS
MmoDiagCsiSendIoctl_004134e0(WDFDEVICE Device,
                             PWDF_MEMORY_DESCRIPTOR InputBuffer,
                             PWDF_MEMORY_DESCRIPTOR OutputBuffer);
NTSTATUS NTAPI
MmoDiagCsiInterfaceNotification_004135c4(PVOID NotificationStructure,
                                         PVOID Context);

NTSTATUS
MmoScmInitialize_00414ef4(WDFDEVICE Device);
NTSTATUS
MmoScmOpenTarget_00414fd4(MMO_SCM_TRANSPORT_CONTEXT *Context,
                          PCUNICODE_STRING SymbolicLinkName);
NTSTATUS
MmoScmSendIoctl_00415108(WDFDEVICE Device,
                         PWDF_MEMORY_DESCRIPTOR InputBuffer,
                         PWDF_MEMORY_DESCRIPTOR OutputBuffer);
NTSTATUS NTAPI
MmoScmInterfaceNotification_004151ec(PVOID NotificationStructure,
                                     PVOID Context);

#endif
