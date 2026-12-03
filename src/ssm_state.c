#include "ssm_state.h"

/* Per-device SSM state and shutdown timer lifetime. */
NTSTATUS
MmoInitializeSsmState_004137f4(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SSM_STATE_CONTEXT *Context;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SSM_STATE_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_EXISTS)
    {
        Context->Device = Device;
        Context->State = 0;
    }
    return Status;
}

VOID
MmoStopShutdownTimer_00413acc(WDFDEVICE Device)
{
    MMO_SSM_STATE_CONTEXT *Context = MmoGetSsmStateContext(Device);
    if (Context->TimerActive != 0)
    {
        /* Drain queued DPC work before marking this one-shot timer inactive. */
        KeFlushQueuedDpcs();
        WdfTimerStop(Context->Timer, FALSE);
        Context->TimerActive = 0;
        Context->Ticks = 0;
    }
}
