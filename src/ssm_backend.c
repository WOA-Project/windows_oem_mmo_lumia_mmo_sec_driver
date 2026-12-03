#include "fixed_backends.h"
#include "request_backends.h"
#include "ssm_diag.h"

#define MMO_SSM_DEVICE_TYPE 0x8009u
#define MMO_SSM_STATE_QUERY_IOCTL                                                                  \
    CTL_CODE(MMO_SSM_DEVICE_TYPE, 0x902, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_SSM_STATE_CHANGE_IOCTL                                                                 \
    CTL_CODE(MMO_SSM_DEVICE_TYPE, 0x905, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_SSM_STATE_8_IOCTL CTL_CODE(MMO_SSM_DEVICE_TYPE, 0x907, METHOD_BUFFERED, FILE_ANY_ACCESS)

/*
 * SSM state backend and shutdown timer. This is separate from the SSM
 * interface-notification transport: it opens \Device\SSM and the DiagCSI NV
 * channel, then invokes PA_OTP for requested transitions.
 */
typedef struct _MMO_SSM_TIMER_CONTEXT
{
    WDFDEVICE Device;
    WDFTIMER Timer;
    WDFWORKITEM WorkItem;
} MMO_SSM_TIMER_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SSM_TIMER_CONTEXT,
                                   MmoGetSsmTimerContext);

typedef struct _MMO_SSM_WORK_CONTEXT
{
    WDFDEVICE Device;
} MMO_SSM_WORK_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SSM_WORK_CONTEXT,
                                   MmoGetSsmWorkContext);

static VOID
MmoSsmComplete_0041429c(WDFDEVICE Device)
{
    MmoStopShutdownTimer_00413acc(Device);
    MmoGetSsmStateContext(Device)->State = 1;
}

static NTSTATUS
MmoSsmOpen_00413fd0(MMO_SSM_STATE_CONTEXT *Context)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS Parameters;
    UNICODE_STRING Name;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfIoTargetCreate(Context->Device, &Attributes, &Context->Target);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    RtlInitUnicodeString(&Name, L"\\Device\\SSM");
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&Parameters, &Name, 0x1f0000);
    Parameters.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
    Parameters.CreateDisposition = FILE_OPEN;
    Parameters.CreateOptions = FILE_NON_DIRECTORY_FILE;
    Status = WdfIoTargetOpen(Context->Target, &Parameters);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Context->Target);
        Context->Target = NULL;
    }
    return Status;
}

static NTSTATUS
MmoSsmSend_004140cc(MMO_SSM_STATE_CONTEXT *Context,
                    PWDF_MEMORY_DESCRIPTOR Buffer,
                    ULONG Code,
                    PULONG Value)
{
    NTSTATUS Status;
    if (Context->Target == NULL)
    {
        return STATUS_DEVICE_NOT_READY;
    }
    Status =
        WdfIoTargetSendIoctlSynchronously(Context->Target, NULL, Code, Buffer, Buffer, NULL, NULL);
    if (NT_SUCCESS(Status) && Value != NULL)
    {
        RtlCopyMemory(Value, Buffer->u.BufferType.Buffer, sizeof(*Value));
    }
    return Status;
}

static NTSTATUS
MmoSsmReadState_004141d0(WDFDEVICE Device,
                         PULONG State)
{
    ULONG Value = 0;
    NTSTATUS Status = MmoSsmReadNv_00405164(Device, &Value);
    if (NT_SUCCESS(Status))
    {
        UCHAR First = (UCHAR)Value;
        *State = First >= '0' && First <= '9' ? (ULONG)(First - '0') : Value;
    }
    return Status;
}

static NTSTATUS
MmoSsmApplyState_00413e20(MMO_SSM_STATE_CONTEXT *Context,
                          PULONG State,
                          PVOID Data,
                          ULONG Bytes)
{
    UCHAR Reply[0x80] = {0}, Request[0xa0] = {0};
    WDF_MEMORY_DESCRIPTOR Descriptor;
    ULONG Current = 0, Wanted = *State;
    NTSTATUS Status;
    if (Context->Target == NULL)
    {
        Status = MmoSsmOpen_00413fd0(Context);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Reply, sizeof(Reply));
    if (Wanted == 10)
    {
        Status = MmoSsmSend_004140cc(Context, &Descriptor, MMO_SSM_STATE_QUERY_IOCTL, &Current);
        /* This query requires returned state word 1, regardless of IOCTL status. */
        return Current == 1 ? Status : STATUS_ACCESS_DENIED;
    }
    Status = MmoSsmInitializeDiag_004049c0(Context->Device);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoSsmReadState_004141d0(Context->Device, &Current);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (Wanted == 9)
    {
        MmoSsmComplete_0041429c(Context->Device);
        *State = Current;
        return Status;
    }
    if (Current != Wanted)
    {
        if (Bytes > sizeof(Request))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "mmo_sec: invalid SSM reply length: %lu\n", Bytes);
            return STATUS_INFO_LENGTH_MISMATCH;
        }
        RtlCopyMemory(Request, Data, Bytes);
        if ((LONG)Wanted >= 16)
        {
            /* States >=16 send the recovered NOKI marker and repeated value. */
            RtlCopyMemory(Request, "NOKI", 4);
            Request[4] = (UCHAR)(Wanted - 16);
            Request[7] = Request[4];
        }
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Request, Bytes);
        /* State 8 uses its distinct IOCTL; other transitions use state-change. */
        Status = MmoSsmSend_004140cc(
            Context, &Descriptor, Wanted == 8 ? MMO_SSM_STATE_8_IOCTL : MMO_SSM_STATE_CHANGE_IOCTL,
            NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = MmoSsmReadState_004141d0(Context->Device, State);
        if (*State != Wanted)
        {
            return Status;
        }
    }
    MmoSsmComplete_0041429c(Context->Device);
    return Status;
}

/*++
Routine Description:
    Reads the current SSM state, enters the secure request path, and invokes
    PA_OTP command 0x1b with the requested state byte at request+0x10. The
    0xa0-byte data allocation is passed by 32-bit physical address; returned
    result/length words are at request+0x14/+0x18. It then applies the returned
    data length to the SSM target and retains the original state-specific
    result overrides.

Arguments:
    Context - per-device SSM target, timer, and requested-state context.

Return Value:
    The secure or SSM transition status, with original overrides preserved.
--*/
NTSTATUS
MmoFixedSsmEvaluate_00413cf8(MMO_SSM_STATE_CONTEXT *Context)
{
    ULONG *Request;
    PVOID Data;
    ULONG State = 10, Physical, Primary;
    NTSTATUS Status;
    Context->State = 0;
    Request = (ULONG *)MmoHalAllocate(Context->Device, 0x1c);
    Data = MmoHalAllocate(Context->Device, 0xa0);
    Status = MmoHalCheckAllocation(Context->Device, Request);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = MmoHalCheckAllocation(Context->Device, Data);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = MmoSsmApplyState_00413e20(Context, &State, Data, 0);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = MmoRequestEnter_004111c0(Context->Device);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Request[1] = 1;
    Request[2] = 0xa0;
    ((UCHAR *)Request)[0x10] = (UCHAR)Context->RequestedState;
    Status = MmoHalPhysical32(Data, &Physical);
    if (!NT_SUCCESS(Status))
    {
        MmoRequestLeave_00411240(Context->Device);
        goto Done;
    }
    Request[3] = Physical;
    Primary = MmoHalInvoke(Context->Device, "PA_OTP", 0x1b, 1, Request, Request + 5);
    Status = MmoHalComplete(Primary, Request[5]);
    MmoRequestLeave_00411240(Context->Device);
    if (!NT_SUCCESS(Status))
    {
        MmoSsmComplete_0041429c(Context->Device);
    }
    if (Context->RequestedState == 4 || Context->RequestedState == 5 ||
        Context->RequestedState == 9 || Context->RequestedState == 8)
    {
        Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        State = Context->RequestedState;
        Status = MmoSsmApplyState_00413e20(Context, &State, Data, Request[6]);
    }
Done:
    MmoHalFree(Context->Device, Request);
    MmoHalFree(Context->Device, Data);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: SSM evaluation failed: %08lx\n", Status);
    }
    return Status;
}

static VOID
MmoSsmTimer_004086c8(WDFTIMER Timer)
{
    MMO_SSM_TIMER_CONTEXT *Context = MmoGetSsmTimerContext(Timer);
    WdfWorkItemEnqueue(Context->WorkItem);
}

static VOID
MmoSsmWork_00413c2c(WDFWORKITEM WorkItem)
{
    WDFDEVICE Device = MmoGetSsmWorkContext(WorkItem)->Device;
    MMO_SSM_STATE_CONTEXT *Context = MmoGetSsmStateContext(Device);
    ULONG State = Context->RequestedState;
    PDEVICE_OBJECT Target = WdfDeviceWdmGetDeviceObject(Device);
    KEVENT Event;
    IO_STATUS_BLOCK Result;
    PIRP Irp;
    NTSTATUS Status;
    USHORT OldTicks;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    /* Timer work sends the recovered self-device IOCTL with the requested ULONG. */
    Irp = IoBuildDeviceIoControlRequest(MMO_IOCTL_FUNCTION_0x90E, Target, &State, sizeof(State),
                                        NULL, 0, FALSE, &Event, &Result);
    if (Irp == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Status = IoCallDriver(Target, Irp);
        if (Status == STATUS_PENDING)
        {
            Status = KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            if (NT_SUCCESS(Status))
            {
                Status = Result.Status;
            }
        }
    }
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: SSM timer request failed: %08lx\n", Status);
    }
    /* Restart tests the old count; expiry is not a periodic 60-count interval. */
    OldTicks = Context->Ticks++;
    if (OldTicks < 60 && Context->TimerActive != 0)
    {
        MmoFixedSsmStartTimer_00413a58(Context);
    }
    else
    {
        MmoStopShutdownTimer_00413acc(Device);
    }
}

NTSTATUS
MmoFixedSsmTransition_00413988(MMO_SSM_STATE_CONTEXT *Context)
{
    WDF_TIMER_CONFIG TimerConfig;
    WDF_WORKITEM_CONFIG WorkConfig;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDFTIMER Timer;
    MMO_SSM_TIMER_CONTEXT *TimerContext;
    NTSTATUS Status;
    WDF_TIMER_CONFIG_INIT(&TimerConfig, MmoSsmTimer_004086c8);
    TimerConfig.AutomaticSerialization = TRUE;
    /* TolerableDelay is the WDF tolerance field, not a 100-ms timer period. */
    TimerConfig.TolerableDelay = 100;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SSM_TIMER_CONTEXT);
    Attributes.ParentObject = Context->Device;
    Status = WdfTimerCreate(&TimerConfig, &Attributes, &Timer);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    TimerContext = MmoGetSsmTimerContext(Timer);
    TimerContext->Device = Context->Device;
    TimerContext->Timer = Timer;
    WDF_WORKITEM_CONFIG_INIT(&WorkConfig, MmoSsmWork_00413c2c);
    WorkConfig.AutomaticSerialization = TRUE;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SSM_WORK_CONTEXT);
    Attributes.ParentObject = Timer;
    Status = WdfWorkItemCreate(&WorkConfig, &Attributes, &TimerContext->WorkItem);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Timer);
        return Status;
    }
    MmoGetSsmWorkContext(TimerContext->WorkItem)->Device = Context->Device;
    Context->Timer = Timer;
    return Status;
}

NTSTATUS
MmoFixedSsmStartTimer_00413a58(MMO_SSM_STATE_CONTEXT *Context)
{
    if (Context->Timer == NULL)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: cannot start an uninitialized SSM timer\n");
        return STATUS_INVALID_DEVICE_STATE;
    }
    WdfTimerStart(Context->Timer, WDF_REL_TIMEOUT_IN_SEC(1));
    Context->TimerActive = 1;
    return STATUS_SUCCESS;
}
