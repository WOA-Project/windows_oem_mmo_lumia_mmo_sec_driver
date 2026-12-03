#include "fixed_backends.h"

/*
 * SD and SWD secure packet adapters plus native WDF timer/work-item callbacks.
 * Timer callbacks enqueue passive work; secure command packets continue to
 * carry 32-bit physical addresses while their associated WDF state stays native.
 */
typedef struct _MMO_SD_TIMER_CONTEXT
{
    WDFDEVICE Device;
    WDFWORKITEM WorkItem;
} MMO_SD_TIMER_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SD_TIMER_CONTEXT,
                                   MmoSdTimerContext);

typedef struct _MMO_SWD_TIMER_CONTEXT
{
    WDFDEVICE Device;
    WDFWORKITEM WorkItem;
} MMO_SWD_TIMER_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SWD_TIMER_CONTEXT,
                                   MmoSwdTimerContext);

typedef struct _MMO_SD_SWD_WORK_CONTEXT
{
    WDFDEVICE Device;
} MMO_SD_SWD_WORK_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SD_SWD_WORK_CONTEXT,
                                   MmoSdSwdWorkContext);

static NTSTATUS
MmoSecurePacket(WDFDEVICE Device,
                const char *Applet,
                ULONG Command,
                ULONG Argument,
                UCHAR *Packet,
                ULONG ResultOffset)
{
    ULONG Primary, Secondary;
    Primary = MmoHalInvoke(Device, Applet, Command, Argument, Packet, Packet + ResultOffset);
    RtlCopyMemory(&Secondary, Packet + ResultOffset, sizeof(Secondary));
    return MmoHalComplete(Primary, Secondary);
}

static EVT_WDF_WORKITEM MmoSdWork;
static EVT_WDF_WORKITEM MmoSwdWork;
static EVT_WDF_TIMER MmoSdTransferTimer;
static EVT_WDF_TIMER MmoSdPollTimer;
static EVT_WDF_TIMER MmoSdCountdownTimer;
static EVT_WDF_TIMER MmoSwdTimer;

static NTSTATUS
MmoCreateWork(WDFDEVICE Device,
              WDFOBJECT Parent,
              PFN_WDF_WORKITEM Callback,
              WDFWORKITEM *Work)
{
    WDF_WORKITEM_CONFIG Config;
    WDF_OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    WDF_WORKITEM_CONFIG_INIT(&Config, Callback);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SD_SWD_WORK_CONTEXT);
    Attributes.ParentObject = Parent;
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    Status = WdfWorkItemCreate(&Config, &Attributes, Work);
    if (NT_SUCCESS(Status))
    {
        MmoSdSwdWorkContext(*Work)->Device = Device;
    }
    return Status;
}

static NTSTATUS
MmoCreateSdTimer(WDFDEVICE Device,
                 WDFTIMER *Timer,
                 PFN_WDF_TIMER Callback,
                 ULONG Milliseconds,
                 BOOLEAN Periodic)
{
    WDF_TIMER_CONFIG Config;
    WDF_OBJECT_ATTRIBUTES Attributes;
    if (Periodic)
    {
        WDF_TIMER_CONFIG_INIT_PERIODIC(&Config, Callback, Milliseconds);
    }
    else
    {
        WDF_TIMER_CONFIG_INIT(&Config, Callback);
    }
    Config.AutomaticSerialization = TRUE;
    /* WDF tolerable delay is derived separately from the requested timer interval. */
    Config.TolerableDelay = Milliseconds / 10;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Attributes.ParentObject = Device;
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfTimerCreate(&Config, &Attributes, Timer);
}

static NTSTATUS
MmoBindSdTimer(WDFDEVICE Device,
               WDFTIMER Timer,
               WDFWORKITEM Work)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SD_TIMER_CONTEXT *TimerContext;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SD_TIMER_CONTEXT);
    Status = WdfObjectAllocateContext(Timer, &Attributes, (PVOID *)&TimerContext);
    if (NT_SUCCESS(Status))
    {
        TimerContext->Device = Device;
        TimerContext->WorkItem = Work;
    }
    return Status;
}

static VOID
MmoSdTransferTimer(WDFTIMER Timer)
{
    MMO_SD_TIMER_CONTEXT *Binding = MmoSdTimerContext(Timer);
    MmoGetSdContext(Binding->Device)->TransferActive = FALSE;
    WdfWorkItemEnqueue(Binding->WorkItem);
}

static VOID
MmoSdPollTimer(WDFTIMER Timer)
{
    MMO_SD_TIMER_CONTEXT *Binding = MmoSdTimerContext(Timer);
    MmoGetSdContext(Binding->Device)->PollActive = FALSE;
    WdfWorkItemEnqueue(Binding->WorkItem);
}

static VOID
MmoSdCountdownTimer(WDFTIMER Timer)
{
    MMO_SD_TIMER_CONTEXT *Binding = MmoSdTimerContext(Timer);
    MMO_SD_CONTEXT *Context = MmoGetSdContext(Binding->Device);
    Context->LastTick -= 5000;
    if ((LONGLONG)Context->LastTick <= 0)
    {
        WdfWorkItemEnqueue(Binding->WorkItem);
    }
}

static VOID
MmoSdWork(WDFWORKITEM Work)
{
    WDFDEVICE Device = MmoSdSwdWorkContext(Work)->Device;
    (void)MmoFixedSdReset_00414734(Device, MmoGetSdContext(Device));
}

static VOID
MmoSdCancel(WDFTIMER Timer,
            BOOLEAN *Active)
{
    KeFlushQueuedDpcs();
    if (Timer != NULL)
    {
        (void)WdfTimerStop(Timer, FALSE);
    }
    *Active = FALSE;
}

NTSTATUS
MmoFixedSdStart_0041496c(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    if (Context->TransferActive)
    {
        return Status;
    }
    if (Context->TransferTimer == NULL)
    {
        Status =
            MmoCreateSdTimer(Device, &Context->TransferTimer, MmoSdTransferTimer, 30000, FALSE);
    }
    if (NT_SUCCESS(Status) && Context->WorkItem == NULL)
    {
        Status = MmoCreateWork(Device, Device, MmoSdWork, &Context->WorkItem);
    }
    if (NT_SUCCESS(Status))
    {
        (void)MmoBindSdTimer(Device, Context->TransferTimer, Context->WorkItem);
        (void)WdfTimerStart(Context->TransferTimer, -300000000LL);
        Context->TransferActive = TRUE;
    }
    return Status;
}

NTSTATUS
MmoFixedSdEnable_00414a60(WDFDEVICE Device,
                          MMO_SD_CONTEXT *Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    if (Context->PollActive)
    {
        return Status;
    }
    if (Context->PollTimer == NULL)
    {
        Status = MmoCreateSdTimer(Device, &Context->PollTimer, MmoSdPollTimer, 12000, FALSE);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoBindSdTimer(Device, Context->PollTimer, Context->WorkItem);
    }
    if (NT_SUCCESS(Status))
    {
        (void)WdfTimerStart(Context->PollTimer, -120000000LL);
        Context->PollActive = TRUE;
    }
    return Status;
}

NTSTATUS
MmoFixedSdStop_00414b48(WDFDEVICE Device,
                        MMO_SD_CONTEXT *Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    if (Context->TimerActive)
    {
        return Status;
    }
    Context->LastTick = 300000;
    if (Context->CountdownTimer == NULL)
    {
        Status =
            MmoCreateSdTimer(Device, &Context->CountdownTimer, MmoSdCountdownTimer, 5000, TRUE);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoBindSdTimer(Device, Context->CountdownTimer, Context->WorkItem);
    }
    if (NT_SUCCESS(Status))
    {
        (void)WdfTimerStart(Context->CountdownTimer, -50000000LL);
        Context->TimerActive = TRUE;
    }
    return Status;
}

NTSTATUS
MmoFixedSdReset_00414734(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context)
{
    UCHAR *Packet = MmoHalAllocate(Device, 12);
    NTSTATUS Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Packet[4] = 1;
        Status = MmoSecurePacket(Device, "PA_SD", 5, 0, Packet, 8);
    }
    MmoSdCancel(Context->TransferTimer, &Context->TransferActive);
    MmoSdCancel(Context->PollTimer, &Context->PollActive);
    MmoSdCancel(Context->CountdownTimer, &Context->TimerActive);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoFixedSdRead_00414394(WDFDEVICE Device,
                        MMO_SD_CONTEXT *Context,
                        PVOID Input,
                        PVOID Output)
{
    UCHAR *Packet = MmoHalAllocate(Device, 0x30);
    NTSTATUS Status = MmoHalCheckAllocation(Device, Packet);
    UNREFERENCED_PARAMETER(Input);
    if (NT_SUCCESS(Status))
    {
        Status = MmoSecurePacket(Device, "PA_SD", 2, 0, Packet, 4);
        if (!NT_SUCCESS(Status))
        {
            (void)MmoFixedSdReset_00414734(Device, Context);
        }
        else
        {
            RtlCopyMemory(Output, Packet + 8, 0x24);
            ((UCHAR *)Output)[0x24] = Packet[0x2c];
            RtlZeroMemory((UCHAR *)Output + 0x25, 3);
            Status = MmoFixedSdStart_0041496c(Device, Context);
            if (NT_SUCCESS(Status))
            {
                Status = MmoFixedSdEnable_00414a60(Device, Context);
            }
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoFixedSdWrite_00414514(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context,
                         PVOID Input,
                         PVOID Output)
{
    UCHAR *Packet, *Data;
    ULONG Physical;
    NTSTATUS Status;
    MmoSdCancel(Context->PollTimer, &Context->PollActive);
    Packet = MmoHalAllocate(Device, 0x60);
    Data = MmoHalAllocate(Device, 0x60);
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalCheckAllocation(Device, Data);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 0x18);
        RtlCopyMemory(Data, (UCHAR *)Input + 0x18, 0x60);
        Status = MmoHalPhysical32(Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 0x1c, &Physical, sizeof(Physical));
            Status = MmoSecurePacket(Device, "PA_SD", 3, 0, Packet, 0x20);
            if (!NT_SUCCESS(Status))
            {
                (void)MmoFixedSdReset_00414734(Device, Context);
            }
            else
            {
                RtlCopyMemory(Output, Packet + 0x30, 0x18);
                RtlCopyMemory(&Context->Ticks, Packet + 0x24, sizeof(Context->Ticks));
                Status = MmoFixedSdEnable_00414a60(Device, Context);
            }
        }
    }
    MmoHalFree(Device, Packet);
    MmoHalFree(Device, Data);
    return Status;
}

NTSTATUS
MmoFixedSdControl_00414650(WDFDEVICE Device,
                           MMO_SD_CONTEXT *Context,
                           PVOID Input,
                           PVOID Output)
{
    UCHAR *Packet;
    NTSTATUS Status;
    MmoSdCancel(Context->PollTimer, &Context->PollActive);
    Packet = MmoHalAllocate(Device, 0x20);
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 0x18);
        Status = MmoSecurePacket(Device, "PA_SD", 4, 0, Packet, 0x1c);
        MmoSdCancel(Context->TransferTimer, &Context->TransferActive);
        if (!NT_SUCCESS(Status))
        {
            (void)MmoFixedSdReset_00414734(Device, Context);
        }
        else
        {
            *(UCHAR *)Output = 0x2c;
            Status = MmoFixedSdStop_00414b48(Device, Context);
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

static VOID
MmoSwdTimer(WDFTIMER Timer)
{
    WdfWorkItemEnqueue(MmoSwdTimerContext(Timer)->WorkItem);
}

static VOID
MmoSwdWork(WDFWORKITEM Work)
{
    WDFDEVICE Device = MmoSdSwdWorkContext(Work)->Device;
    MMO_SWD_CONTEXT *Context = MmoGetSwdContext(Device);
    UCHAR *Packet = MmoHalAllocate(Device, 16);
    NTSTATUS Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Context->Seconds = Context->MaximumSeconds < 600 ? Context->MaximumSeconds : 600;
        RtlCopyMemory(Packet + 4, &Context->Seconds, sizeof(Context->Seconds));
        Status = MmoSecurePacket(Device, "PA_SWD", 0x1f, 2, Packet, 8);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(&Context->Seconds, Packet + 12, 2);
            RtlCopyMemory(&Context->MaximumSeconds, Packet + 14, 2);
        }
    }
    MmoHalFree(Device, Packet);
}

NTSTATUS
MmoFixedSwdProbe_004156d0(MMO_SWD_CONTEXT *Context)
{
    UCHAR *Packet = MmoHalAllocate(Context->Device, 12);
    NTSTATUS Status = MmoHalCheckAllocation(Context->Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Context->Seconds = 600;
        Context->MaximumSeconds = 600;
        Status = MmoSecurePacket(Context->Device, "PA_SWD", 0x0b, 0, Packet, 4);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(&Context->Seconds, Packet + 8, 2);
            RtlCopyMemory(&Context->MaximumSeconds, Packet + 10, 2);
        }
    }
    MmoHalFree(Context->Device, Packet);
    return Status;
}

NTSTATUS
MmoFixedSwdStart_004155ec(MMO_SWD_CONTEXT *Context)
{
    WDF_TIMER_CONFIG Config;
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SWD_TIMER_CONTEXT *TimerContext;
    ULONG Period = (ULONG)Context->Seconds * 1000;
    NTSTATUS Status;
    WDF_TIMER_CONFIG_INIT_PERIODIC(&Config, MmoSwdTimer, Period);
    Config.AutomaticSerialization = TRUE;
    Config.TolerableDelay = Period / 10;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SWD_TIMER_CONTEXT);
    Attributes.ParentObject = Context->Device;
    Attributes.ExecutionLevel = WdfExecutionLevelPassive;
    Status = WdfTimerCreate(&Config, &Attributes, &Context->Timer);
    if (NT_SUCCESS(Status))
    {
        TimerContext = MmoSwdTimerContext(Context->Timer);
        TimerContext->Device = Context->Device;
        Status =
            MmoCreateWork(Context->Device, Context->Timer, MmoSwdWork, &TimerContext->WorkItem);
    }
    return Status;
}

NTSTATUS
MmoFixedScmAction_0041548c(WDFDEVICE Device,
                           PVOID Input,
                           PVOID Output,
                           WDFREQUEST Request)
{
    MMO_SWD_CONTEXT *Context = MmoGetSwdContext(Device);
    ULONG Seconds;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    if (!Context->Ready)
    {
        return (NTSTATUS)0xc0000145;
    }
    if (Context->TimerActive)
    {
        return (NTSTATUS)0xc0000708;
    }
    Seconds = Context->Seconds;
    (void)WdfTimerStart(Context->Timer, -(LONGLONG)Seconds * 10000000LL);
    RtlCopyMemory(Output, &Seconds, sizeof(Seconds));
    Context->TimerActive = 1;
    return STATUS_SUCCESS;
}

NTSTATUS
MmoFixedScmAction_00415554(WDFDEVICE Device,
                           PVOID Input,
                           PVOID Output,
                           WDFREQUEST Request)
{
    MMO_SWD_CONTEXT *Context = MmoGetSwdContext(Device);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    if (!Context->Ready || !Context->TimerActive)
    {
        return (NTSTATUS)0xc0000145;
    }
    KeFlushQueuedDpcs();
    (void)WdfTimerStop(Context->Timer, FALSE);
    Context->TimerActive = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
MmoFixedSwdStartup_00406f50(WDFDEVICE Device)
{
    MMO_SHARED_MEMORY_CONTEXT *Shared = MmoGetSharedMemoryContext(Device);
    WCHAR Path[0x104];
    UNICODE_STRING KeyName, ValueName;
    WDFKEY Key;
    UCHAR *Packet = NULL;
    ULONG Physical, Primary, Enabled = 0, Flags = 0;
    NTSTATUS Status = (NTSTATUS)0xc0000225;
    if (Shared->PageViews[2] != NULL)
    {
        Status = MmoFixedEsnPrepare_0040f038(Device, Path, sizeof(Path), L"\\MMO\\certs\\rdc");
        if (NT_SUCCESS(Status))
        {
            Status = MmoFixedEsnEnvironment_0040f6f4(Path, Path, Shared->PageViews[2], 0x1000,
                                                     &Shared->SwdFileBytes);
        }
        if (NT_SUCCESS(Status))
        {
            Packet = MmoHalAllocate(Device, 12);
            Status = MmoHalCheckAllocation(Device, Packet);
            if (NT_SUCCESS(Status))
            {
                Status = MmoHalPhysical32(Shared->PageViews[2], &Physical);
                if (NT_SUCCESS(Status))
                {
                    RtlCopyMemory(Packet + 4, &Physical, sizeof(Physical));
                    Primary = MmoHalInvokeRaw(Device, 0xf0000011, Physical, 0, 0, 0, 0);
                    Status = MmoHalComplete(Primary, 1);
                    if (NT_SUCCESS(Status))
                    {
                        Enabled = 1;
                        Flags = 7;
                    }
                }
            }
        }
    }
    RtlInitUnicodeString(
        &KeyName, L"\\Registry\\Machine\\SYSTEM\\ControlSet001\\services\\QCCDI\\Parameters");
    if (NT_SUCCESS(
            WdfRegistryOpenKey(NULL, &KeyName, KEY_ALL_ACCESS, WDF_NO_OBJECT_ATTRIBUTES, &Key)))
    {
        RtlInitUnicodeString(&ValueName, L"SkipEbootFuseStatus");
        (void)WdfRegistryAssignULong(Key, &ValueName, Enabled);
        WdfRegistryClose(Key);
    }
    if (NT_SUCCESS(
            WdfRegistryOpenKey(NULL, &KeyName, KEY_ALL_ACCESS, WDF_NO_OBJECT_ATTRIBUTES, &Key)))
    {
        RtlInitUnicodeString(&ValueName, L"CrashDumpDbgFlags");
        (void)WdfRegistryAssignULong(Key, &ValueName, Flags);
        WdfRegistryClose(Key);
    }
    MmoHalFree(Device, Packet);
    return Status;
}
