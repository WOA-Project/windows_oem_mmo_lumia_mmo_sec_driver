#include "notifications.h"

/*
 * User event registration for the fixed 12-byte notification request. The
 * three slots are protected as a unit; stored PKEVENT values own references
 * and are released both on unregister and WDF context cleanup.
 *
 * Recovery deviations: the original (0x004124e4..0x004129e0) has no lock and
 * no cleanup callback. The wait lock serializes the IOCTL work item against
 * the notifier, and the cleanup callback releases event references that the
 * original leaked when the device was removed with registrations active.
 */
static VOID
MmoNotificationCleanup(WDFOBJECT Object)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Object);
    ULONG Index;
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Events); ++Index)
    {
        if (Context->Events[Index])
        {
            ObDereferenceObject(Context->Events[Index]);
            Context->Events[Index] = NULL;
        }
        Context->Handles[Index] = NULL;
        Context->Values[Index] = 0;
    }
}

NTSTATUS
MmoInitializeNotifications_004124e4(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_NOTIFICATION_CONTEXT *Context;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_NOTIFICATION_CONTEXT);
    Attributes.EvtCleanupCallback = MmoNotificationCleanup;
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Context->Device = Device;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Attributes.ParentObject = Device;
    return WdfWaitLockCreate(&Attributes, &Context->Lock);
}

NTSTATUS
MmoRegisterEvent_00412628(WDFDEVICE Device,
                          HANDLE Handle)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Device);
    PKEVENT Event = NULL;
    ULONG Index, Available = RTL_NUMBER_OF(Context->Handles);
    NTSTATUS Status;
    if (!Handle)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WdfWaitLockAcquire(Context->Lock, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Handles); ++Index)
    {
        if (Context->Handles[Index] == Handle)
        {
            Status = (NTSTATUS)0xc0000718U;
            goto done;
        }
        if (!Context->Handles[Index] && Available == RTL_NUMBER_OF(Context->Handles))
        {
            Available = Index;
        }
    }
    if (Available == RTL_NUMBER_OF(Context->Handles))
    {
        Status = STATUS_NO_MEMORY;
        goto done;
    }
    /* Store a referenced event object, not the address of the local pointer. */
    Status = ObReferenceObjectByHandle(Handle, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode,
                                       (PVOID *)&Event, NULL);
    if (NT_SUCCESS(Status))
    {
        Context->Handles[Available] = Handle;
        Context->Events[Available] = Event;
        Context->Values[Available] = 0;
    }
done:
    WdfWaitLockRelease(Context->Lock);
    return Status;
}

NTSTATUS
MmoUnregisterEvent_004127c0(WDFDEVICE Device,
                            HANDLE Handle)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Device);
    ULONG Index;
    NTSTATUS Status;
    if (!Handle)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WdfWaitLockAcquire(Context->Lock, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = STATUS_NOT_FOUND;
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Handles); ++Index)
    {
        if (Context->Handles[Index] == Handle)
        {
            ObDereferenceObject(Context->Events[Index]);
            Context->Events[Index] = NULL;
            Context->Handles[Index] = NULL;
            Context->Values[Index] = 0;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    WdfWaitLockRelease(Context->Lock);
    return Status;
}

NTSTATUS
MmoSetEventValue_004128d8(WDFDEVICE Device,
                          HANDLE Handle,
                          ULONG Value)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Device);
    ULONG Index;
    NTSTATUS Status;
    if (!Handle)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WdfWaitLockAcquire(Context->Lock, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = STATUS_NOT_FOUND;
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Handles); ++Index)
    {
        if (Context->Handles[Index] == Handle)
        {
            Context->Values[Index] = Value;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    WdfWaitLockRelease(Context->Lock);
    return Status;
}

/*++
Routine Description:
    Dispatches the three-ULONG caller-context notification record: operation
    1 registers, 2 unregisters, and 3 updates a threshold value. The event
    handle remains a 32-bit wire value until converted to HANDLE.

Arguments:
    Device - device with initialized notification context and wait lock.
    Input - validated 12-byte MMO_NOTIFICATION_REQUEST.

Return Value:
    Registration/update status or STATUS_NOT_SUPPORTED for unknown operations.
--*/
NTSTATUS
MmoInternalControl_0041259c(WDFDEVICE Device,
                            const void *Input)
{
    const MMO_NOTIFICATION_REQUEST *Request = Input;
    HANDLE Handle = ULongToHandle(Request->EventHandle);
    switch (Request->Operation)
    {
    case 1:
        return MmoRegisterEvent_00412628(Device, Handle);
    case 2:
        return MmoUnregisterEvent_004127c0(Device, Handle);
    case 3:
        return MmoSetEventValue_004128d8(Device, Handle, Request->Value);
    default:
        return STATUS_NOT_SUPPORTED;
    }
}

VOID
MmoNotifyEvents_004129e0(WDFDEVICE Device)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Device);
    ULONG Index;
    NTSTATUS Status = WdfWaitLockAcquire(Context->Lock, NULL);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "mmo_sec: event lock failed: %08lx\n",
                   Status);
        return;
    }
    /* Signal registered objects under the same lock used by unregister. */
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Handles); ++Index)
    {
        if (Context->Handles[Index] && Context->Events[Index])
        {
            /* 0x004129e0 signals with priority increment 1 (EVENT_INCREMENT). */
            KeSetEvent(Context->Events[Index], EVENT_INCREMENT, FALSE);
        }
        Context->Values[Index] = 0;
    }
    WdfWaitLockRelease(Context->Lock);
}
