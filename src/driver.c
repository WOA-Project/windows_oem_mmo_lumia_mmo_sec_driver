#include "driver.h"
#include "notifications.h"

/*
 * MMO native KMDF entry and device lifecycle.
 *
 * Address-suffixed routines retain original image-address anchors. Their
 * names and native context declarations are reconstruction labels, not
 * recovered private-PDB declarations; original WPP-only output is omitted.
 */
/*++
Routine Description:
    Creates the KMDF driver, installs the recovered unload and shutdown
    dispatch callbacks, initializes global state, and retrieves the framework
    version string. The resulting status is the version-query status when
    driver and string creation succeed.

Arguments:
    DriverObject - system driver object passed to the KMDF entry point.
    RegistryPath - service key path supplied by the I/O manager.

Return Value:
    The first driver/string creation failure, or version retrieval status.
--*/
NTSTATUS
DriverEntry(PDRIVER_OBJECT DriverObject,
            PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG DriverConfig;
    WDF_OBJECT_ATTRIBUTES ObjectAttributes;
    WDFDRIVER Driver;
    WDFSTRING Version;
    UNICODE_STRING VersionString;
    NTSTATUS Status;
    WDF_DRIVER_CONFIG_INIT(&DriverConfig, MmoDeviceAdd);
    DriverConfig.EvtDriverUnload = MmoDriverUnload_0040e234;
    WDF_OBJECT_ATTRIBUTES_INIT(&ObjectAttributes);
    ObjectAttributes.EvtCleanupCallback = MmoDriverCleanup;
    ObjectAttributes.ExecutionLevel = WdfExecutionLevelInheritFromParent;
    ObjectAttributes.SynchronizationScope = WdfSynchronizationScopeInheritFromParent;
    Status = WdfDriverCreate(DriverObject, RegistryPath, &ObjectAttributes, &DriverConfig, &Driver);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfStringCreate(NULL, WDF_NO_OBJECT_ATTRIBUTES, &Version);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    DriverObject->MajorFunction[IRP_MJ_SHUTDOWN] = MmoShutdown_0040e274;
    (void)MmoInitializeGlobalState_004170e0();
    Status = WdfDriverRetrieveVersionString(Driver, Version);
    if (NT_SUCCESS(Status))
    {
        WdfStringGetUnicodeString(Version, &VersionString);
    }
    WdfObjectDelete(Version);
    return Status;
}

/* The callback at 0x40e268 is empty apart from omitted tracing. */
VOID
MmoDriverCleanup(WDFOBJECT Object)
{
    UNREFERENCED_PARAMETER(Object);
}

/*++
Routine Description:
    Creates the NokiaSec device/interface and configures the original
    sequential default queue with WdfUseDefault power management. Shutdown
    registration and work-item setup occur before queue creation, matching
    0x0040e090 and its failure exits.

    Recovery deviation: the notification context is also created here. The
    original creates it only from the startup worker (0x004124e4 in the
    0x00405c04 table), so a caller-context IOCTL that arrived before the
    worker ran would dereference a missing context. Creating it early makes
    the worker's later call a no-op (STATUS_OBJECT_NAME_EXISTS -> success).

Arguments:
    Driver - framework driver handle; unused by this callback.
    DeviceInit - initialization data for the device being added.

Return Value:
    The first setup failure, or the queue-creation status.
--*/
NTSTATUS
MmoDeviceAdd(WDFDRIVER Driver,
             PWDFDEVICE_INIT DeviceInit)
{
    static const GUID InterfaceGuid = {
        0x4a0fcebd, 0x7b37, 0x43f9, {0xb9, 0xae, 0x40, 0x10, 0xc5, 0xe3, 0xaf, 0x6a}};
    DECLARE_CONST_UNICODE_STRING(LinkName, L"\\DosDevices\\NokiaSec");
    WDF_PNPPOWER_EVENT_CALLBACKS PowerCallbacks;
    WDF_OBJECT_ATTRIBUTES ObjectAttributes;
    WDF_IO_QUEUE_CONFIG QueueConfig;
    WDFDEVICE Device;
    WDFQUEUE Queue;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PowerCallbacks);
    PowerCallbacks.EvtDevicePrepareHardware = MmoPrepareHardware;
    PowerCallbacks.EvtDeviceReleaseHardware = MmoReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PowerCallbacks);
    WdfDeviceInitSetIoInCallerContextCallback(DeviceInit, MmoIoInCallerContext);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&ObjectAttributes, MMO_DEVICE_CONTEXT);
    ObjectAttributes.ExecutionLevel = WdfExecutionLevelInheritFromParent;
    ObjectAttributes.SynchronizationScope = WdfSynchronizationScopeInheritFromParent;
    Status = WdfDeviceCreate(&DeviceInit, &ObjectAttributes, &Device);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfDeviceCreateDeviceInterface(Device, &InterfaceGuid, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfDeviceCreateSymbolicLink(Device, &LinkName);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    /* Zeroed original config: sequential dispatch, PowerManaged=2 (default). */
    RtlZeroMemory(&QueueConfig, sizeof(QueueConfig));
    QueueConfig.Size = sizeof(QueueConfig);
    QueueConfig.DispatchType = WdfIoQueueDispatchSequential;
    QueueConfig.PowerManaged = WdfUseDefault;
    QueueConfig.DefaultQueue = TRUE;
    QueueConfig.EvtIoDeviceControl = MmoIoDeviceControl;
    QueueConfig.EvtIoStop = MmoIoStop;
    Status = IoRegisterShutdownNotification(WdfDeviceWdmGetDeviceObject(Device));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoCreateWorkItem(Device);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoInitializeNotifications_004124e4(Device);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return WdfIoQueueCreate(Device, &QueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &Queue);
}

/*
 * Creates the device-parented serialized IOCTL work item. The original code
 * initializes the semaphore/context even when work-item creation fails.
 */
NTSTATUS
MmoCreateWorkItem(WDFDEVICE Device)
{
    MMO_DEVICE_CONTEXT *DeviceContext = MmoGetDeviceContext(Device);
    WDF_WORKITEM_CONFIG WorkItemConfig;
    WDF_OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&ObjectAttributes, MMO_WORK_CONTEXT);
    ObjectAttributes.ParentObject = Device;
    ObjectAttributes.ExecutionLevel = WdfExecutionLevelInheritFromParent;
    ObjectAttributes.SynchronizationScope = WdfSynchronizationScopeInheritFromParent;
    WDF_WORKITEM_CONFIG_INIT(&WorkItemConfig, MmoIoctlWorkItem_004024d8);
    WorkItemConfig.AutomaticSerialization = TRUE;
    Status = WdfWorkItemCreate(&WorkItemConfig, &ObjectAttributes, &DeviceContext->WorkItem);
    KeInitializeSemaphore(&DeviceContext->Semaphore, 0, MAXLONG);
    DeviceContext->Device = Device;
    return Status;
}

/* Hardware preparation starts the native worker; resource lists are unused here. */
NTSTATUS
MmoPrepareHardware(WDFDEVICE Device,
                   WDFCMRESLIST Raw,
                   WDFCMRESLIST Translated)
{
    UNREFERENCED_PARAMETER(Raw);
    UNREFERENCED_PARAMETER(Translated);
    return MmoStartWorker_00405b78(Device);
}

/* The recovered 0x411190 release callback is trace-only and returns success. */
NTSTATUS
MmoReleaseHardware(WDFDEVICE Device,
                   WDFCMRESLIST Translated)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Translated);
    return STATUS_SUCCESS;
}
