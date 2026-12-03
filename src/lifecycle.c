#include "driver.h"
#include "ssm_state.h"
#include "startup.h"

/* System worker handle returned by PsCreateSystemThread. */
HANDLE MmoWorkerThreadHandle;

/*++
Routine Description:
    Starts the recovered system worker during hardware preparation. Unlike the
    original unsafe wait-on-failure path, a failed thread creation is logged
    and propagated so startup cannot wait on a semaphore that will never post.

Arguments:
    Device - device passed to the worker entry routine.

Return Value:
    PsCreateSystemThread status.
--*/
NTSTATUS
MmoStartWorker_00405b78(WDFDEVICE Device)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&MmoWorkerThreadHandle, 0x001f0000, &Attributes, NULL, NULL,
                                  MmoWorkerMain_00405c04, Device);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: system worker creation failed: %08lx\n", Status);
        return Status;
    }
    return Status;
}

NTSTATUS
MmoShutdown_0040e274(PDEVICE_OBJECT Object,
                     PIRP Irp)
{
    WDFDEVICE Device = WdfWdmDeviceGetWdfDeviceHandle(Object);
    /* Shutdown stops the active SSM timer before completing the IRP. */
    MmoStopShutdownTimer_00413acc(Device);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}
