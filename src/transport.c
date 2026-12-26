#include "transport.h"
#include <devioctl.h>

/*
 * Three separate interface-arrival channels: SSM, DiagCSI, and SCM. Each
 * retains its WDF target in device context; an absent target reports not-ready
 * instead of silently substituting another transport.
 */
#define MMO_EVENT_CATEGORY_DEVICE_INTERFACE_CHANGE 2
#define MMO_PNPNOTIFY_INCLUDE_EXISTING_INTERFACES 1
#define MMO_TARGET_DESIRED_ACCESS 0x001f0000U
#define MMO_DIAGCSI_TRANSPORT_DEVICE_TYPE 0x0056u
#define MMO_DIAGCSI_IOCTL_CODE                                                                     \
    CTL_CODE(MMO_DIAGCSI_TRANSPORT_DEVICE_TYPE, 0x001, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define MMO_SCM_DEVICE_TYPE 0x0056u
#define MMO_SCM_IOCTL_CODE CTL_CODE(MMO_SCM_DEVICE_TYPE, 0x001, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define MMO_STATUS_DEVICE_NOT_READY ((NTSTATUS)0xc00000a3L)
#define MMO_STATUS_INVALID_HANDLE ((NTSTATUS)0xc0000008L)
#define MMO_STATUS_NOT_SUPPORTED ((NTSTATUS)0xc00000bbL)

static const GUID MmoSsmInterfaceClassGuid = {
    0x41c66d2a, 0xa9f1, 0x40ca, {0xa3, 0x29, 0xae, 0x09, 0x6c, 0x03, 0xee, 0x68}};

static const GUID MmoDiagCsiInterfaceClassGuid = {
    0xae865c08, 0x4a07, 0x404d, {0xbe, 0x51, 0xd9, 0xa0, 0x46, 0x5e, 0x23, 0xe5}};

static const GUID MmoScmInterfaceClassGuid = {
    0x77a02a29, 0x7f29, 0x4307, {0x9f, 0x76, 0x2a, 0xdc, 0x1f, 0x8b, 0x6c, 0x1d}};

static const GUID MmoInterfaceArrivalGuid = {
    0xcb3a4004, 0x46f0, 0x11d0, {0xb0, 0x8f, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3f}};

static BOOLEAN
MmoGuidEqual(const GUID *Left,
             const GUID *Right)
{
    const UCHAR *LeftBytes = (const UCHAR *)Left;
    const UCHAR *RightBytes = (const UCHAR *)Right;
    ULONG Index;

    for (Index = 0; Index < sizeof(*Left); ++Index)
    {
        if (LeftBytes[Index] != RightBytes[Index])
        {
            return FALSE;
        }
    }
    return TRUE;
}

static NTSTATUS
MmoRegisterInterfaceNotification(WDFDEVICE Device,
                                 const GUID *InterfaceClassGuid,
                                 PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callback,
                                 PVOID NotificationContext,
                                 PVOID *NotificationEntry)
{
    WDFDRIVER Driver;
    PDRIVER_OBJECT DriverObject;

    Driver = WdfDeviceGetDriver(Device);
    DriverObject = WdfDriverWdmGetDriverObject(Driver);
    return IoRegisterPlugPlayNotification(
        (IO_NOTIFICATION_EVENT_CATEGORY)MMO_EVENT_CATEGORY_DEVICE_INTERFACE_CHANGE,
        MMO_PNPNOTIFY_INCLUDE_EXISTING_INTERFACES, (PVOID)InterfaceClassGuid, DriverObject,
        Callback, NotificationContext, NotificationEntry);
}

/* 0x00411758: allocate the SSM transport context and register for arrival. */
NTSTATUS
MmoSsmInitialize_00411758(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SSM_TRANSPORT_CONTEXT *Context = NULL;
    NTSTATUS Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SSM_TRANSPORT_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Context->Device = Device;
    Context->Target = NULL;
    Context->NotificationEntry = NULL;
    return MmoRegisterInterfaceNotification(Device, &MmoSsmInterfaceClassGuid,
                                            MmoSsmInterfaceNotification_00411a50, Context,
                                            &Context->NotificationEntry);
}

/* 0x00411838: open the arrived SSM interface as a remote I/O target. */
NTSTATUS
MmoSsmOpenTarget_00411838(MMO_SSM_TRANSPORT_CONTEXT *Context,
                          PCUNICODE_STRING SymbolicLinkName)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS OpenParams;
    NTSTATUS Status;

    /* Arrival notifications may repeat; reuse an already-open target. */
    if (Context->Target != NULL)
    {
        return STATUS_SUCCESS;
    }

    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfIoTargetCreate(Context->Device, &Attributes, &Context->Target);
    if (NT_SUCCESS(Status))
    {
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&OpenParams, SymbolicLinkName,
                                                    MMO_TARGET_DESIRED_ACCESS);
        OpenParams.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
        Status = WdfIoTargetOpen(Context->Target, &OpenParams);
    }

    if (!NT_SUCCESS(Status))
    {
        /* Close only a created target; delete it because close alone retains it. */
        if (Context->Target != NULL)
        {
            WdfIoTargetClose(Context->Target);
            WdfObjectDelete(Context->Target);
        }
        Context->Target = NULL;
    }
    return Status;
}

/* 0x0041196c: synchronous internal IOCTL to the SSM target. */
NTSTATUS
MmoSsmSendInternalIoctl_0041196c(WDFDEVICE Device,
                                 ULONG IoctlCode,
                                 PWDF_MEMORY_DESCRIPTOR InputBuffer,
                                 PWDF_MEMORY_DESCRIPTOR OutputBuffer)
{
    MMO_SSM_TRANSPORT_CONTEXT *Context;
    ULONG_PTR BytesReturned = 0;

    Context = MmoSsmGetTransportContext(Device);
    if (Context->Target == NULL)
    {
        return MMO_STATUS_DEVICE_NOT_READY;
    }

    return WdfIoTargetSendInternalIoctlSynchronously(Context->Target, NULL, IoctlCode, InputBuffer,
                                                     OutputBuffer, NULL, &BytesReturned);
}

NTSTATUS NTAPI
MmoSsmInterfaceNotification_00411a50(PVOID NotificationStructure,
                                     PVOID Context)
{
    const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *Notification =
        (const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *)NotificationStructure;

    if (Notification == NULL || Context == NULL)
    {
        return MMO_STATUS_INVALID_HANDLE;
    }
    if (!MmoGuidEqual(&Notification->Event, &MmoInterfaceArrivalGuid) ||
        !MmoGuidEqual(&Notification->InterfaceClassGuid, &MmoSsmInterfaceClassGuid))
    {
        return MMO_STATUS_NOT_SUPPORTED;
    }

    return MmoSsmOpenTarget_00411838((MMO_SSM_TRANSPORT_CONTEXT *)Context,
                                     Notification->SymbolicLinkName);
}

/* 0x004132cc: allocate the DiagCSI transport context and register for arrival. */
NTSTATUS
MmoDiagCsiInitialize_004132cc(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_DIAGCSI_TRANSPORT_CONTEXT *Context = NULL;
    NTSTATUS Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_DIAGCSI_TRANSPORT_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Context->Device = Device;
    Context->Target = NULL;
    Context->NotificationEntry = NULL;
    return MmoRegisterInterfaceNotification(Device, &MmoDiagCsiInterfaceClassGuid,
                                            MmoDiagCsiInterfaceNotification_004135c4, Context,
                                            &Context->NotificationEntry);
}

/* 0x004133ac: open the arrived DiagCSI interface as a remote I/O target. */
NTSTATUS
MmoDiagCsiOpenTarget_004133ac(MMO_DIAGCSI_TRANSPORT_CONTEXT *Context,
                              PCUNICODE_STRING SymbolicLinkName)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS OpenParams;
    NTSTATUS Status;

    if (Context->Target != NULL)
    {
        return STATUS_SUCCESS;
    }

    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfIoTargetCreate(Context->Device, &Attributes, &Context->Target);
    if (NT_SUCCESS(Status))
    {
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&OpenParams, SymbolicLinkName,
                                                    MMO_TARGET_DESIRED_ACCESS);
        OpenParams.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
        Status = WdfIoTargetOpen(Context->Target, &OpenParams);
    }

    if (!NT_SUCCESS(Status))
    {
        /* Close only a created target; delete it because close alone retains it. */
        if (Context->Target != NULL)
        {
            WdfIoTargetClose(Context->Target);
            WdfObjectDelete(Context->Target);
        }
        Context->Target = NULL;
    }
    return Status;
}

/* 0x004134e0: synchronous IOCTL 0x568004 to the DiagCSI target. */
NTSTATUS
MmoDiagCsiSendIoctl_004134e0(WDFDEVICE Device,
                             PWDF_MEMORY_DESCRIPTOR InputBuffer,
                             PWDF_MEMORY_DESCRIPTOR OutputBuffer)
{
    MMO_DIAGCSI_TRANSPORT_CONTEXT *Context;
    ULONG_PTR BytesReturned = 0;

    Context = MmoDiagCsiGetTransportContext(Device);
    if (Context->Target == NULL)
    {
        return MMO_STATUS_DEVICE_NOT_READY;
    }

    return WdfIoTargetSendIoctlSynchronously(Context->Target, NULL, MMO_DIAGCSI_IOCTL_CODE,
                                             InputBuffer, OutputBuffer, NULL, &BytesReturned);
}

NTSTATUS NTAPI
MmoDiagCsiInterfaceNotification_004135c4(PVOID NotificationStructure,
                                         PVOID Context)
{
    const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *Notification =
        (const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *)NotificationStructure;

    if (Notification == NULL || Context == NULL)
    {
        return MMO_STATUS_INVALID_HANDLE;
    }
    if (!MmoGuidEqual(&Notification->Event, &MmoInterfaceArrivalGuid) ||
        !MmoGuidEqual(&Notification->InterfaceClassGuid, &MmoDiagCsiInterfaceClassGuid))
    {
        return MMO_STATUS_NOT_SUPPORTED;
    }

    return MmoDiagCsiOpenTarget_004133ac((MMO_DIAGCSI_TRANSPORT_CONTEXT *)Context,
                                         Notification->SymbolicLinkName);
}

/* 0x00414ef4: allocate the SCM transport context and register for arrival. */
NTSTATUS
MmoScmInitialize_00414ef4(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SCM_TRANSPORT_CONTEXT *Context = NULL;
    NTSTATUS Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SCM_TRANSPORT_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Context->Device = Device;
    Context->Target = NULL;
    Context->NotificationEntry = NULL;
    return MmoRegisterInterfaceNotification(Device, &MmoScmInterfaceClassGuid,
                                            MmoScmInterfaceNotification_004151ec, Context,
                                            &Context->NotificationEntry);
}

/* 0x00414fd4: open the arrived SCM interface as a remote I/O target. */
NTSTATUS
MmoScmOpenTarget_00414fd4(MMO_SCM_TRANSPORT_CONTEXT *Context,
                          PCUNICODE_STRING SymbolicLinkName)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS OpenParams;
    NTSTATUS Status;

    if (Context->Target != NULL)
    {
        return STATUS_SUCCESS;
    }

    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfIoTargetCreate(Context->Device, &Attributes, &Context->Target);
    if (NT_SUCCESS(Status))
    {
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&OpenParams, SymbolicLinkName,
                                                    MMO_TARGET_DESIRED_ACCESS);
        OpenParams.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
        Status = WdfIoTargetOpen(Context->Target, &OpenParams);
    }

    if (!NT_SUCCESS(Status))
    {
        /* Close only a created target; delete it because close alone retains it. */
        if (Context->Target != NULL)
        {
            WdfIoTargetClose(Context->Target);
            WdfObjectDelete(Context->Target);
        }
        Context->Target = NULL;
    }
    return Status;
}

/* 0x00415108: synchronous IOCTL 0x568004 to the SCM target. */
NTSTATUS
MmoScmSendIoctl_00415108(WDFDEVICE Device,
                         PWDF_MEMORY_DESCRIPTOR InputBuffer,
                         PWDF_MEMORY_DESCRIPTOR OutputBuffer)
{
    MMO_SCM_TRANSPORT_CONTEXT *Context;
    ULONG_PTR BytesReturned = 0;

    Context = MmoScmGetTransportContext(Device);
    if (Context->Target == NULL)
    {
        return MMO_STATUS_DEVICE_NOT_READY;
    }

    return WdfIoTargetSendIoctlSynchronously(Context->Target, NULL, MMO_SCM_IOCTL_CODE, InputBuffer,
                                             OutputBuffer, NULL, &BytesReturned);
}

NTSTATUS NTAPI
MmoScmInterfaceNotification_004151ec(PVOID NotificationStructure,
                                     PVOID Context)
{
    const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *Notification =
        (const MMO_DEVICE_INTERFACE_CHANGE_NOTIFICATION *)NotificationStructure;

    if (Notification == NULL || Context == NULL)
    {
        return MMO_STATUS_INVALID_HANDLE;
    }
    if (!MmoGuidEqual(&Notification->Event, &MmoInterfaceArrivalGuid) ||
        !MmoGuidEqual(&Notification->InterfaceClassGuid, &MmoScmInterfaceClassGuid))
    {
        return MMO_STATUS_NOT_SUPPORTED;
    }

    return MmoScmOpenTarget_00414fd4((MMO_SCM_TRANSPORT_CONTEXT *)Context,
                                     Notification->SymbolicLinkName);
}
