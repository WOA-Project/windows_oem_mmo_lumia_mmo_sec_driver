#include "driver.h"

/*
 * Caller-context notification IOCTLs must inspect the original request
 * context. Other requests are enqueued to the WDF queue for serialized
 * processing; the notification payload is the fixed three-ULONG wire record.
 */
VOID
MmoIoInCallerContext(WDFDEVICE Device,
                     WDFREQUEST Request)
{
    WDF_REQUEST_PARAMETERS Parameters;
    PVOID Input;
    NTSTATUS Status;
    WDF_REQUEST_PARAMETERS_INIT(&Parameters);
    WdfRequestGetParameters(Request, &Parameters);
    if (Parameters.Type == WdfRequestTypeDeviceControl &&
        Parameters.Parameters.DeviceIoControl.IoControlCode ==
            MMO_IOCTL_CALLER_CONTEXT_NOTIFICATION)
    {
        Status = WdfRequestRetrieveInputBuffer(Request, 12, &Input, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = MmoInternalControl_0041259c(Device, Input);
        }
    }
    else
    {
        Status = WdfDeviceEnqueueRequest(Device, Request);
        if (NT_SUCCESS(Status))
        {
            return;
        }
    }
    WdfRequestComplete(Request, Status);
}

/*
 * Retains the request and its control code in the device-parented work item.
 * The semaphore in MMO_DEVICE_CONTEXT serializes the worker against concurrent
 * IOCTL execution; buffer validation and completion happen in ioctl.c.
 */
VOID
MmoIoDeviceControl(WDFQUEUE Queue,
                   WDFREQUEST Request,
                   size_t OutputLength,
                   size_t InputLength,
                   ULONG ControlCode)
{
    WDFDEVICE Device = WdfIoQueueGetDevice(Queue);
    MMO_DEVICE_CONTEXT *DeviceContext = MmoGetDeviceContext(Device);
    MMO_WORK_CONTEXT *WorkContext = MmoGetWorkContext(DeviceContext->WorkItem);
    UNREFERENCED_PARAMETER(OutputLength);
    UNREFERENCED_PARAMETER(InputLength);
    DeviceContext->Device = Device;
    WorkContext->Device = Device;
    WorkContext->Request = Request;
    WorkContext->IoControlCode = ControlCode;
    WdfWorkItemEnqueue(DeviceContext->WorkItem);
}

VOID
MmoIoStop(WDFQUEUE Queue,
          WDFREQUEST Request,
          ULONG Flags)
{
    UNREFERENCED_PARAMETER(Queue);
    UNREFERENCED_PARAMETER(Flags);
    WdfRequestStopAcknowledge(Request, TRUE);
}
