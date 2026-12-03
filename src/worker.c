#include "startup.h"
#include "hal.h"
#include "memory_backend.h"
#include "notifications.h"
#include "request_backends.h"
#include "selftest.h"
#include "ssm_state.h"
#include "transport.h"

/*
 * Native system-thread startup. The address-tagged initializers run in the
 * original order; individual failures are logged but do not stop the sequence,
 * and the device semaphore is released only after final initialization.
 */
typedef NTSTATUS (*MMO_INITIALIZER)(WDFDEVICE Device);

/*++
Routine Description:
    Executes the ordered per-device initializer table, completes startup,
    releases the IOCTL semaphore, closes the thread handle, and terminates the
    system thread with the last initializer status.

Arguments:
    Parameter - WDFDEVICE passed when the system thread was created.

Return Value:
    None; the final status is supplied to PsTerminateSystemThread.
--*/
VOID
MmoWorkerMain_00405c04(PVOID Parameter)
{
    static const struct
    {
        MMO_INITIALIZER Initialize;
        ULONG OriginalAddress;
    } Steps[] = {{MmoHalInitialize, 0x00405c04},
                 {MmoBackendInitialize_004142f8, 0x004142f8},
                 {MmoInitializeSsmState_004137f4, 0x004137f4},
                 {MmoSsmInitialize_00411758, 0x00411758},
                 {MmoBackendInitializeDiag_00405c04, 0x00405c04},
                 {MmoBackendInitialize_00415294, 0x00415294},
                 {MmoBackendInitialize_00410d54, 0x00410d54},
                 {MmoInitializeSharedMemory_0041235c, 0x0041235c},
                 {MmoBackendInitialize_0041243c, 0x0041243c},
                 {MmoBackendInitialize_00411af8, 0x00411af8},
                 {MmoBackendInitialize_0040eea4, 0x0040eea4},
                 {MmoBackendInitialize_0040e508, 0x0040e508},
                 {MmoRequestPowerInitialize_00411010, 0x00411010},
                 {MmoInitializeSelftest_0041205c, 0x0041205c},
                 {MmoBackendInitialize_00412a8c, 0x00412a8c},
                 {MmoInitializeNotifications_004124e4, 0x004124e4},
                 {MmoScmInitialize_00414ef4, 0x00414ef4},
                 {MmoDiagCsiInitialize_004132cc, 0x004132cc}};

    WDFDEVICE Device = (WDFDEVICE)Parameter;
    MMO_DEVICE_CONTEXT *Context;
    NTSTATUS Status = STATUS_SUCCESS, CloseStatus;
    ULONG Index;
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); ++Index)
    {
        Status = Steps[Index].Initialize(Device);
        if (!NT_SUCCESS(Status))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "mmo_sec: initializer %08lx failed: %08lx\n", Steps[Index].OriginalAddress,
                       Status);
        }
    }
    MmoCompleteInitialization_00405e40(Device);
    Context = MmoGetDeviceContext(Device);
    KeReleaseSemaphore(&Context->Semaphore, 0, 1, FALSE);
    CloseStatus = ZwClose(MmoWorkerThreadHandle);
    if (!NT_SUCCESS(CloseStatus))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: worker handle close failed: %08lx\n", CloseStatus);
    }
    PsTerminateSystemThread(Status);
}
