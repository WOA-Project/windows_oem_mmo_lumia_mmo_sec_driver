#ifndef MMO_SEC_DRIVER_H
#define MMO_SEC_DRIVER_H
#include <ntddk.h>
#include <wdf.h>
#include <devioctl.h>

/* Private driver-control type recovered from this device's IOCTL family. */
#define MMO_IOCTL_DEVICE_TYPE 0x9c41u
#define MMO_IOCTL_FUNCTION_0x90C                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x90c, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x90E                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x90e, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_CALLER_CONTEXT_NOTIFICATION                                                      \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x949, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* Negative 100-ns relative interval used for recovered ten-second waits. */
#define MMO_RELATIVE_TIMEOUT_10_SECONDS (-100000000LL)

/*
 * Native projection of SecData: recovered ARM32 fields at 0, 4, and 0x18
 * occupy a 0x1c-byte record. WDF handles and the synchronization object use
 * native ARM64 types; the original offsets are evidence, not this layout.
 */
typedef struct _MMO_DEVICE_CONTEXT
{
    WDFDEVICE Device;
    KSEMAPHORE Semaphore;
    WDFWORKITEM WorkItem;
} MMO_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_DEVICE_CONTEXT,
                                   MmoGetDeviceContext);

/*
 * Work-item state retained between queue dispatch and execution. The original
 * context contains three ARM32 words; Device and Request are native handles,
 * while IoControlCode remains the 32-bit control value.
 */
typedef struct _MMO_WORK_CONTEXT
{
    WDFDEVICE Device;
    WDFREQUEST Request;
    ULONG IoControlCode;
} MMO_WORK_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_WORK_CONTEXT,
                                   MmoGetWorkContext);

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD MmoDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP MmoDriverCleanup;
EVT_WDF_DEVICE_PREPARE_HARDWARE MmoPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE MmoReleaseHardware;
EVT_WDF_IO_IN_CALLER_CONTEXT MmoIoInCallerContext;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL MmoIoDeviceControl;
EVT_WDF_IO_QUEUE_IO_STOP MmoIoStop;
NTSTATUS
MmoCreateWorkItem(WDFDEVICE Device);
extern HANDLE MmoWorkerThreadHandle;

/*
 * Address-suffixed names are binary virtual-address anchors, not recovered
 * private-PDB symbol names. Their source prototypes are native projections.
 */
NTSTATUS
MmoInitializeGlobalState_004170e0(void);
EVT_WDF_DRIVER_UNLOAD MmoDriverUnload_0040e234;
DRIVER_DISPATCH MmoShutdown_0040e274;
NTSTATUS
MmoStartWorker_00405b78(WDFDEVICE Device);
NTSTATUS
MmoInternalControl_0041259c(WDFDEVICE Device,
                            const void *Input);
EVT_WDF_WORKITEM MmoIoctlWorkItem_004024d8;
#endif
