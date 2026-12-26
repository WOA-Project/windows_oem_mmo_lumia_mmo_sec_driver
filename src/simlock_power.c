#include "fixed_backends.h"
#include "simlock_power.h"
#include "notifications.h"
#include "request_backends.h"
#include "ssm_diag.h"

#define MMO_DIAGCSI_SIMLOCK_SETUP_IOCTL MMO_DIAGCSI_INITIALIZE_IOCTL
#define MMO_DIAGCSI_SIMLOCK_EXCHANGE_IOCTL MMO_DIAGCSI_EXCHANGE_IOCTL

/*
 * Recovered power-protocol and PA_SIMLOC30 adapters. Public request/output
 * buffers are distinct from the 32-bit physical-address fields in secure
 * packets; cached key/signature allocations are native contiguous backing.
 */
typedef struct _MMO_SIMLOCK_TIMER_CONTEXT
{
    WDFDEVICE Device;
    WDFWORKITEM WorkItem;
} MMO_SIMLOCK_TIMER_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SIMLOCK_TIMER_CONTEXT,
                                   MmoSimlockTimerContext);

typedef struct _MMO_SIMLOCK_WORK_CONTEXT
{
    WDFDEVICE Device;
    ULONGLONG LastTime;
} MMO_SIMLOCK_WORK_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SIMLOCK_WORK_CONTEXT,
                                   MmoSimlockWorkContext);

/* Relative 100-ns due time used by 0x00412cb4 for the first TUC tick. */
#define MMO_SIMLOCK_TUC_FIRST_DUE_TIME (-36000000LL)

static ULONG
MmoPowerReadUlong(const UCHAR *Bytes)
{
    ULONG Value;
    RtlCopyMemory(&Value, Bytes, sizeof(Value));
    return Value;
}

static VOID
MmoPowerWriteUlong(UCHAR *Bytes,
                   ULONG Value)
{
    RtlCopyMemory(Bytes, &Value, sizeof(Value));
}

/*
 * 004066ec and 00411678 use the same raw-read packet shape: an ID and byte
 * count in the packet, plus the 32-bit physical address of a separate buffer.
 */
static NTSTATUS
MmoPowerRead(WDFDEVICE Device,
             ULONG Operation,
             ULONG Id,
             UCHAR Record[12])
{
    UCHAR *Packet = MmoHalAllocate(Device, 0x14);
    UCHAR *Data = MmoHalAllocate(Device, 8);
    ULONG Physical = 0, Primary;
    NTSTATUS Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalCheckAllocation(Device, Data);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalPhysical32(Data, &Physical);
    }
    if (NT_SUCCESS(Status))
    {
        MmoPowerWriteUlong(Packet + 4, Id);
        MmoPowerWriteUlong(Packet + 8, 8);
        MmoPowerWriteUlong(Packet + 16, Physical);
        Primary = MmoHalInvokeRaw(Device, Operation, Id, Physical, 8, 0, 0);
        Status = MmoHalComplete(Primary, 1);
        if (NT_SUCCESS(Status))
        {
            MmoPowerWriteUlong(Record, 8);
            RtlCopyMemory(Record + 4, Data, 8);
        }
    }
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

/* 0x00406960: PA_OTP command 0x1e; returns length plus up to 8 bytes. */
NTSTATUS
MmoFixedPowerProtocol1_00406960(WDFDEVICE Device,
                                PVOID Output,
                                ULONG OutputBytes)
{
    UCHAR *Packet;
    ULONG Primary, Secondary, Bytes;
    NTSTATUS Status;
    if (OutputBytes < 12)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    Packet = MmoHalAllocate(Device, 0x18);
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        MmoPowerWriteUlong(Packet + 4, 0);
        Primary = MmoHalInvoke(Device, "PA_OTP", 0x1e, 1, Packet, Packet + 8);
        Secondary = MmoPowerReadUlong(Packet + 8);
        Status = MmoHalComplete(Primary, Secondary);
        if (NT_SUCCESS(Status))
        {
            Bytes = MmoPowerReadUlong(Packet + 12);
            if (Bytes > 8)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                MmoPowerWriteUlong((UCHAR *)Output, Bytes);
                RtlCopyMemory((UCHAR *)Output + 4, Packet + 16, Bytes);
            }
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

/* Merge step of 0x00411df8: combine the two raw version/bit reads. */
NTSTATUS
MmoFixedPowerMerge_00411df8(WDFDEVICE Device,
                            PVOID First,
                            PVOID Second,
                            PVOID Output)
{
    const UCHAR *FirstBytes = (const UCHAR *)First;
    const UCHAR *SecondBytes = (const UCHAR *)Second;
    UCHAR *OutputBytes = (UCHAR *)Output;
    UCHAR FirstFlags = FirstBytes[8], SecondFlags = SecondBytes[8];
    ULONG FirstStatusWord = MmoPowerReadUlong(FirstBytes + 4);
    ULONG SecondStatusWord = MmoPowerReadUlong(SecondBytes + 4);
    UNREFERENCED_PARAMETER(Device);
    RtlZeroMemory(OutputBytes + 4, 8);
    if (!((FirstStatusWord == 2 && SecondStatusWord == 1) ||
          (FirstStatusWord == 1 && SecondStatusWord == 0)))
    {
        return (NTSTATUS)0xc0000002;
    }
    if (FirstFlags & 1)
    {
        OutputBytes[4] |= 4;
    }
    if (FirstFlags & 2)
    {
        OutputBytes[4] |= 0x20;
    }
    if (FirstFlags & 4)
    {
        OutputBytes[4] |= 0x80;
    }
    if (FirstFlags & 8)
    {
        OutputBytes[5] |= 2;
    }
    if (FirstFlags & 0x10)
    {
        OutputBytes[5] |= 4;
    }
    if (FirstFlags & 0x20)
    {
        OutputBytes[5] |= 0x40;
    }
    if (FirstFlags & 0x40)
    {
        OutputBytes[4] |= 8;
    }
    if (FirstStatusWord == 2)
    {
        if (FirstFlags & 0x80)
        {
            OutputBytes[4] |= 3;
            OutputBytes[5] |= 0x20;
        }
        if (SecondFlags & 4)
        {
            OutputBytes[4] |= 8;
        }
        if (SecondFlags & 0x40)
        {
            OutputBytes[6] |= 1;
        }
    }
    else
    {
        if (SecondFlags & 1)
        {
            OutputBytes[4] |= 1;
        }
        if (SecondFlags & 2)
        {
            OutputBytes[4] |= 2;
        }
        if (SecondFlags & 0x20)
        {
            OutputBytes[5] |= 0x20;
        }
    }
    if (SecondFlags & 8)
    {
        OutputBytes[4] |= 0x10;
    }
    if (SecondFlags & 0x10)
    {
        OutputBytes[4] |= 0x40;
    }
    MmoPowerWriteUlong(OutputBytes, 3);
    return STATUS_SUCCESS;
}

/* 0x00411df8: raw reads 0xf0000032/0xf0000035 merged into 12 bytes. */
NTSTATUS
MmoFixedPowerProtocol2_00411df8(WDFDEVICE Device,
                                PVOID Output,
                                ULONG OutputBytes)
{
    /* Two raw reads feed the recovered 12-byte merge result. */
    UCHAR First[12] = {0}, Second[12] = {0};
    NTSTATUS Status;
    if (OutputBytes < 12)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    Status = MmoPowerRead(Device, 0xf0000032, 0x1000, First);
    if (NT_SUCCESS(Status))
    {
        Status = MmoPowerRead(Device, 0xf0000035, 1, Second);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedPowerMerge_00411df8(Device, First, Second, Output);
    }
    return Status;
}

/* CA certificate exchange uses 0x400-byte data/result regions and checks returned length. */
NTSTATUS
MmoSimlockCertificate_00407f3c(WDFDEVICE Device,
                               const VOID *Input,
                               ULONG InputBytes,
                               PVOID Output)
{
    UCHAR *Packet = MmoHalAllocate(Device, 0x2c);
    UCHAR *Source = MmoHalAllocate(Device, 0x400);
    UCHAR *Result = MmoHalAllocate(Device, 0x400);
    ULONG SourcePhysical = 0, ResultPhysical = 0, Primary, Secondary, Bytes;
    NTSTATUS Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalCheckAllocation(Device, Source);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalCheckAllocation(Device, Result);
    }
    /*
     * Recovery guard: the original hands InputBytes straight to memcpy_s
     * (destination 0x400). Its only caller passes at most 0x400 bytes.
     */
    if (NT_SUCCESS(Status) && InputBytes > 0x400)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalPhysical32(Source, &SourcePhysical);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoHalPhysical32(Result, &ResultPhysical);
    }
    if (NT_SUCCESS(Status))
    {
        if (InputBytes != 0)
        {
            RtlCopyMemory(Source, Input, InputBytes);
        }
        MmoPowerWriteUlong(Packet + 4, 0xdead1600);
        MmoPowerWriteUlong(Packet + 8, 0x80);
        MmoPowerWriteUlong(Packet + 12, 4);
        MmoPowerWriteUlong(Packet + 16, 1);
        MmoPowerWriteUlong(Packet + 20, 0x400);
        MmoPowerWriteUlong(Packet + 24, InputBytes);
        MmoPowerWriteUlong(Packet + 28, SourcePhysical);
        MmoPowerWriteUlong(Packet + 40, ResultPhysical);
        Primary = MmoHalInvoke(Device, "PA_CA", 0x11, 1, Packet, Packet + 32);
        Secondary = MmoPowerReadUlong(Packet + 32);
        Status = MmoHalComplete(Primary, Secondary);
        if (NT_SUCCESS(Status))
        {
            Bytes = MmoPowerReadUlong(Packet + 36);
            if (Bytes > 0x400)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                RtlCopyMemory(Output, Result, Bytes);
            }
        }
    }
    MmoHalFree(Device, Result);
    MmoHalFree(Device, Source);
    MmoHalFree(Device, Packet);
    return Status;
}

/* Context cleanup: release the cached key and signature files. */
VOID
MmoSimlockDataCleanup(WDFOBJECT Object)
{
    MMO_SIMLOCK_DATA_CONTEXT *Context = MmoGetSimlockDataContext(Object);
    if (Context->Keys != NULL)
    {
        MmFreeContiguousMemory(Context->Keys);
    }
    if (Context->Signature != NULL)
    {
        MmFreeContiguousMemory(Context->Signature);
    }
    Context->Keys = NULL;
    Context->Signature = NULL;
}

static NTSTATUS
MmoSimlockLoadFile(WDFDEVICE Device,
                   const WCHAR *Relative,
                   PVOID *Buffer,
                   PULONG Bytes)
{
    WCHAR Path[0x104];
    PVOID Allocation;
    ULONG Length = 0, ReadBytes = 0;
    NTSTATUS Status;

    /*
     * Callers resolve the path with 0x0040f038 before 0x0040f470 checks the
     * cache, so a path failure is reported even when the file is cached.
     */
    Status = MmoFixedEsnPrepare_0040f038(Device, Path, sizeof(Path), Relative);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (*Buffer != NULL)
    {
        return STATUS_SUCCESS;
    }
    Status = MmoFixedUefiQuerySize_0040f5d4(Path, &Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Allocation = MmoAllocateContiguous32(Length);
    if (Allocation == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoFixedEsnEnvironment_0040f6f4(Path, NULL, Allocation, Length, &ReadBytes);
    if (!NT_SUCCESS(Status))
    {
        MmFreeContiguousMemory(Allocation);
        return Status;
    }
    *Buffer = Allocation;
    *Bytes = ReadBytes;
    return Status;
}

static NTSTATUS
MmoSimlockLoadLock(WDFDEVICE Device,
                   UCHAR *Request)
{
    MMO_SHARED_MEMORY_CONTEXT *Shared = MmoGetSharedMemoryContext(Device);
    MMO_SIMLOCK_DATA_CONTEXT *Cache = MmoGetSimlockDataContext(Device);
    WCHAR Path[0x104];
    ULONG Physical = 0;
    NTSTATUS Status = STATUS_NOT_FOUND, PhysicalStatus;
    USHORT Length;

    /*
     * 0x00407a38 reports STATUS_NOT_FOUND when the lock view is missing but
     * still stores the cached length and the (zero) physical address.
     */
    if (Shared->PageViews[3] != NULL)
    {
        if (!Cache->LockLoaded &&
            NT_SUCCESS(MmoFixedEsnPrepare_0040f038(Device, Path, sizeof(Path),
                                                   L"\\MMO\\simlock\\lock")))
        {
            Status = MmoFixedEsnEnvironment_0040f6f4(Path, NULL, Shared->PageViews[3], 0x1000,
                                                     &Cache->LockBytes);
            if (!NT_SUCCESS(Status))
            {
                Cache->LockBytes = 0x38;
                RtlZeroMemory(Shared->PageViews[3], 0x1000);
            }
            Cache->LockLoaded = TRUE;
        }
        Status = STATUS_SUCCESS;
    }
    Length = (USHORT)Cache->LockBytes;
    RtlCopyMemory(Request + 0xbf4, &Length, sizeof(Length));
    /* Recovery guard: an address above 4 GiB cannot be encoded (ARM64 port). */
    PhysicalStatus = MmoHalPhysical32(Shared->PageViews[3], &Physical);
    if (!NT_SUCCESS(PhysicalStatus))
    {
        return PhysicalStatus;
    }
    MmoPowerWriteUlong(Request + 0xbf8, Physical);
    return Status;
}

static NTSTATUS
MmoSimlockLoadDefaults(WDFDEVICE Device,
                       UCHAR *Request)
{
    MMO_SIMLOCK_DATA_CONTEXT *Context = MmoGetSimlockDataContext(Device);
    NTSTATUS LockStatus, KeyStatus, SignatureStatus;
    UCHAR *Signature;
    /*
     * The lock record is kept in the fourth 4-KiB state view. Key and
     * signature files are cached in contiguous backing; the two recovered
     * signature sizes use different source offsets when copied into request.
     */
    LockStatus = MmoSimlockLoadLock(Device, Request);
    if (LockStatus == STATUS_CONFLICTING_ADDRESSES)
    {
        return LockStatus;
    }
    KeyStatus =
        MmoSimlockLoadFile(Device, L"\\MMO\\simlock\\keys", &Context->Keys, &Context->KeysBytes);
    if (NT_SUCCESS(KeyStatus))
    {
        if (Context->KeysBytes < 0xa0)
        {
            KeyStatus = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            RtlCopyMemory(Request + 8, Context->Keys, 0xa0);
        }
    }
    SignatureStatus = MmoSimlockLoadFile(Device, L"\\MMO\\simlock\\sign2", &Context->Signature,
                                         &Context->SignatureBytes);
    if (!NT_SUCCESS(SignatureStatus))
    {
        SignatureStatus = MmoSimlockLoadFile(Device, L"\\MMO\\simlock\\sign", &Context->Signature,
                                             &Context->SignatureBytes);
    }
    if (NT_SUCCESS(SignatureStatus))
    {
        Signature = (UCHAR *)Context->Signature;
        if (Context->SignatureBytes >= 0x106)
        {
            Request[2] = Signature[0];
            Request[3] = Signature[1];
            RtlCopyMemory(Request + 0xa8, Signature + 2, 0x100);
            RtlCopyMemory(Request + 4, Signature + 0x102, 4);
        }
        else if (Context->SignatureBytes == 0x86)
        {
            RtlCopyMemory(Request + 0xa8, Signature, 0x80);
            Request[2] = Signature[0x80];
            Request[3] = Signature[0x81];
            RtlCopyMemory(Request + 4, Signature + 0x82, 4);
        }
        else
        {
            SignatureStatus = STATUS_BUFFER_TOO_SMALL;
        }
    }
    if (NT_SUCCESS(LockStatus) && NT_SUCCESS(KeyStatus) && NT_SUCCESS(SignatureStatus))
    {
        MmoSetSelftestFlags_00412214(Device, 1, 1);
    }
    return SignatureStatus;
}

static VOID
MmoSimlockLoadIdentity(WDFDEVICE Device,
                       UCHAR *Request)
{
    MMO_DIAGNOSTIC_CONTEXT *Context = MmoGetDiagnosticContext(Device);
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS OpenParams;
    WDF_MEMORY_DESCRIPTOR InputDescriptor, OutputDescriptor;
    WDF_REQUEST_SEND_OPTIONS Options;
    UNICODE_STRING Name;
    ULONG_PTR Returned = 0;
    UCHAR Initialize[16] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 7};
    UCHAR InitializeReply[0x100] = {0};
    UCHAR Query[0x8a] = {0x4b, 0x30, 1, 0, 0x26, 2};
    static const UCHAR Seed[24] = {0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
                                   0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
                                   0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a};
    UCHAR *Reply;
    NTSTATUS Status;
    if (Context->Target == NULL)
    {
        WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
        Status = WdfIoTargetCreate(Device, &Attributes, &Context->Target);
        if (!NT_SUCCESS(Status))
        {
            return;
        }
        RtlInitUnicodeString(&Name, L"\\Device\\DiagCSI");
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&OpenParams, &Name, 0x1f0000);
        OpenParams.ShareAccess = 3;
        OpenParams.CreateOptions = 0x40;
        Status = WdfIoTargetOpen(Context->Target, &OpenParams);
        if (!NT_SUCCESS(Status))
        {
            WdfObjectDelete(Context->Target);
            Context->Target = NULL;
            return;
        }
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InputDescriptor, Initialize, sizeof(Initialize));
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&OutputDescriptor, InitializeReply,
                                          sizeof(InitializeReply));
        Status = WdfIoTargetSendIoctlSynchronously(
            Context->Target, NULL, MMO_DIAGCSI_SIMLOCK_SETUP_IOCTL, &InputDescriptor,
            &OutputDescriptor, NULL, &Returned);
        if (!NT_SUCCESS(Status))
        {
            return;
        }
    }
    Reply = (UCHAR *)MmoAllocateContiguous32(0x1000);
    if (Reply == NULL)
    {
        return;
    }
    RtlZeroMemory(Reply, 0x1000);
    RtlCopyMemory(Reply, Seed, sizeof(Seed));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InputDescriptor, Query, sizeof(Query));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&OutputDescriptor, Reply, 0x1000);
    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    Options.Timeout = MMO_RELATIVE_TIMEOUT_10_SECONDS;
    Status =
        WdfIoTargetSendIoctlSynchronously(Context->Target, NULL, MMO_DIAGCSI_SIMLOCK_EXCHANGE_IOCTL,
                                          &InputDescriptor, &OutputDescriptor, &Options, &Returned);
    if (NT_SUCCESS(Status) && Returned >= 0x8a && Reply[0] == 0x4b && Reply[0x88] == 0 &&
        Reply[0x89] == 0)
    {
        RtlCopyMemory(Request + 0x28c, Reply + 9, 8);
    }
    MmFreeContiguousMemory(Reply);
}

static ULONGLONG
MmoSimlockTime(VOID)
{
    LARGE_INTEGER Time;
    KeQuerySystemTime(&Time);
    return (ULONGLONG)Time.QuadPart / 10000000ULL - 11644473600ULL;
}

static VOID
MmoSimlockNotifyThreshold(WDFDEVICE Device,
                          ULONG Seconds)
{
    MMO_NOTIFICATION_CONTEXT *Context = MmoGetNotificationContext(Device);
    ULONG Index;
    if (!NT_SUCCESS(WdfWaitLockAcquire(Context->Lock, NULL)))
    {
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Context->Handles); ++Index)
    {
        if (Context->Handles[Index] != NULL && Context->Events[Index] != NULL &&
            Seconds <= Context->Values[Index])
        {
            /* 0x00412a30 signals with priority increment 1 (EVENT_INCREMENT). */
            KeSetEvent(Context->Events[Index], EVENT_INCREMENT, FALSE);
            Context->Values[Index] = 0;
        }
    }
    WdfWaitLockRelease(Context->Lock);
}

static EVT_WDF_TIMER MmoSimlockTimer;
static EVT_WDF_WORKITEM MmoSimlockWork;

static VOID
MmoSimlockTimer(WDFTIMER Timer)
{
    MMO_SIMLOCK_TIMER_CONTEXT *Context = MmoSimlockTimerContext(Timer);
    if (Context != NULL && Context->WorkItem != NULL)
    {
        WdfWorkItemEnqueue(Context->WorkItem);
    }
}

static VOID
MmoSimlockWork(WDFWORKITEM Work)
{
    MMO_SIMLOCK_WORK_CONTEXT *Context = MmoSimlockWorkContext(Work);
    MMO_SIMLOCK_TUC_CONTEXT *Tuc = MmoGetSimlockTucContext(Context->Device);
    UCHAR *Input = (UCHAR *)MmoAllocateContiguous32(0x1204);
    UCHAR *Output = (UCHAR *)MmoAllocateContiguous32(0x1158);
    ULONGLONG Now = MmoSimlockTime();
    ULONG Elapsed = (ULONG)(Now - Context->LastTime), Seconds;
    PIRP Irp;
    KEVENT Event;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    if (Input == NULL || Output == NULL)
    {
        goto Exit;
    }
    RtlZeroMemory(Input, 0x1204);
    RtlZeroMemory(Output, 0x1158);
    Input[0] = 0x0c;
    MmoPowerWriteUlong(Input + 0x1054, Elapsed);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(MMO_IOCTL_FUNCTION_0x90C,
                                        WdfDeviceWdmGetDeviceObject(Context->Device), Input, 0x1204,
                                        Output, 0x1158, FALSE, &Event, &Io);
    if (Irp == NULL)
    {
        goto Exit;
    }
    Status = IoCallDriver(WdfDeviceWdmGetDeviceObject(Context->Device), Irp);
    if (Status == STATUS_PENDING)
    {
        /* 0x0040364c returns the wait status; the IRP status is used here. */
        (void)KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Io.Status;
    }
    if (NT_SUCCESS(Status) && NT_SUCCESS((NTSTATUS)MmoPowerReadUlong(Output)))
    {
        Context->LastTime = Now;
        Seconds = MmoPowerReadUlong(Output + 0x144);
        if (Seconds > 0 && Seconds <= 0xe0f)
        {
            (void)WdfTimerStart(Tuc->Timer, -(LONGLONG)(Seconds + 1) * 10000000LL);
        }
    }
Exit:
    if (Output != NULL)
    {
        MmFreeContiguousMemory(Output);
    }
    if (Input != NULL)
    {
        MmFreeContiguousMemory(Input);
    }
}

static NTSTATUS
MmoSimlockStartTimer(WDFDEVICE Device)
{
    MMO_SIMLOCK_TUC_CONTEXT *Context = MmoGetSimlockTucContext(Device);
    MMO_SIMLOCK_TIMER_CONTEXT *TimerContext;
    MMO_SIMLOCK_WORK_CONTEXT *WorkContext;
    WDF_TIMER_CONFIG TimerConfig;
    WDF_WORKITEM_CONFIG WorkConfig;
    WDF_OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    if (Context->Timer == NULL)
    {
        WDF_TIMER_CONFIG_INIT_PERIODIC(&TimerConfig, MmoSimlockTimer, 3600000);
        TimerConfig.AutomaticSerialization = TRUE;
        TimerConfig.TolerableDelay = 360000;
        WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SIMLOCK_TIMER_CONTEXT);
        /* 0x00412b4c keeps both levels at InheritFromParent (DISPATCH timer). */
        Attributes.ExecutionLevel = WdfExecutionLevelInheritFromParent;
        Attributes.SynchronizationScope = WdfSynchronizationScopeInheritFromParent;
        Attributes.ParentObject = Device;
        Status = WdfTimerCreate(&TimerConfig, &Attributes, &Context->Timer);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        TimerContext = MmoSimlockTimerContext(Context->Timer);
        TimerContext->Device = Device;
        TimerContext->WorkItem = NULL;
        WDF_WORKITEM_CONFIG_INIT(&WorkConfig, MmoSimlockWork);
        WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SIMLOCK_WORK_CONTEXT);
        /* 0x00412e48: work item parented to the timer, levels inherited. */
        Attributes.ExecutionLevel = WdfExecutionLevelInheritFromParent;
        Attributes.SynchronizationScope = WdfSynchronizationScopeInheritFromParent;
        Attributes.ParentObject = Context->Timer;
        Status = WdfWorkItemCreate(&WorkConfig, &Attributes, &TimerContext->WorkItem);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        WorkContext = MmoSimlockWorkContext(TimerContext->WorkItem);
        WorkContext->Device = Device;
        WorkContext->LastTime = MmoSimlockTime();
    }
    if (!Context->TimerActive)
    {
        /* 0x00412cb4: first due time is -36,000,000 (3.6 s), then hourly. */
        (void)WdfTimerStart(Context->Timer, MMO_SIMLOCK_TUC_FIRST_DUE_TIME);
        Context->TimerActive = 1;
    }
    return STATUS_SUCCESS;
}

static VOID
MmoSimlockStopTimer(WDFDEVICE Device)
{
    MMO_SIMLOCK_TUC_CONTEXT *Context = MmoGetSimlockTucContext(Device);
    KeFlushQueuedDpcs();
    if (Context->Timer != NULL && Context->TimerActive)
    {
        (void)WdfTimerStop(Context->Timer, TRUE);
        Context->TimerActive = 0;
    }
}

/*++
Routine Description:
    Translates the public 0x1204-byte simlock request to the PA_SIMLOC30
    packet. The secure allocation is 0x1fe0 bytes, with its output region at
    +0xc08; its internal descriptor widths and 32-bit physical fields are not
    the public request/output layout. The operation byte is input[0], and
    operation 1 carries extension length/data at +0x11fe/+0x1200.

Arguments:
    Device - device state, shared buffers, notification context, and secure HAL.
    Input - recovered public simlock request.
    Output - recovered public 0x1158-byte result buffer.

Return Value:
    STATUS_SUCCESS after the secure call/result translation, or setup/allocation
    status. Secure result words are also copied into the public output.
--*/
NTSTATUS
MmoFixedSimlock_004080b4(WDFDEVICE Device,
                         PVOID Input,
                         PVOID Output)
{
    const UCHAR *In = (const UCHAR *)Input;
    UCHAR *Out = (UCHAR *)Output, *Packet, *Extension = NULL;
    UCHAR Operation = In[0];
    WCHAR Path[0x104];
    PVOID Unlock = NULL;
    ULONG UnlockBytes = 0, CertificateBytes = 0, ReadBytes = 0, Physical = 0;
    ULONG Primary, Secondary, Remaining;
    USHORT ExtensionBytes = 0, Count;
    ULONGLONG Time, Expiry;
    NTSTATUS Status, SecureStatus;

    Packet = (UCHAR *)MmoHalAllocate(Device, 0x1fe0);
    Status = MmoHalCheckAllocation(Device, Packet);
    if (!NT_SUCCESS(Status))
    {
        goto Exit;
    }
    if (Operation == 1)
    {
        RtlCopyMemory(&ExtensionBytes, In + 0x11fe, sizeof(ExtensionBytes));
        Extension = (UCHAR *)MmoHalAllocate(Device, ExtensionBytes);
        Status = MmoHalCheckAllocation(Device, Extension);
        if (!NT_SUCCESS(Status))
        {
            goto Exit;
        }
    }
    Status = MmoRequestEnter_004111c0(Device);
    if (!NT_SUCCESS(Status))
    {
        goto Exit;
    }

    Time = MmoSimlockTime();
    Packet[8] = Operation;
    if (NT_SUCCESS(
            MmoSimlockLoadFile(Device, L"\\MMO\\simlock\\unlock.bin", &Unlock, &UnlockBytes)))
    {
        if (UnlockBytes <= 0x93)
        {
            RtlCopyMemory(Packet + 0x1b0, Unlock, UnlockBytes);
        }
        else
        {
            RtlZeroMemory(Packet + 0x1b0, 0x93);
        }
        MmFreeContiguousMemory(Unlock);
        Unlock = NULL;
    }
    Packet[0x244] = In[0x16];
    RtlCopyMemory(Packet + 0x248, In + 2, 0x14);
    Packet[0x245] = In[1];
    Packet[0x265] = In[0x20];
    RtlCopyMemory(Packet + 0x25c, In + 0x17, 9);
    RtlCopyMemory(Packet + 0x268, In + 0x21, 8);
    RtlCopyMemory(Packet + 0x270, In + 0x29, 8);
    Packet[0x281] = In[0x3a];
    RtlCopyMemory(Packet + 0x278, In + 0x31, 9);
    RtlCopyMemory(Packet + 0x284, In + 0x3b, 8);
    RtlCopyMemory(Packet + 0x28c, In + 0x43, 8);
    if (Operation == 1)
    {
        Packet[10] = In[0x1058];
        Packet[11] = In[0x1059];
        RtlCopyMemory(Packet + 12, In + 0x105a, 4);
        RtlCopyMemory(Packet + 0x10, In + 0x105e, 0xa0);
        RtlCopyMemory(Packet + 0xb0, In + 0x10fe, 0x100);
        RtlCopyMemory(Extension, In + 0x1200, ExtensionBytes);
        Status = MmoHalPhysical32(Extension, &Physical);
        if (!NT_SUCCESS(Status))
        {
            goto Leave;
        }
        MmoPowerWriteUlong(Packet + 0xc00, Physical);
        RtlCopyMemory(Packet + 0xbfc, &ExtensionBytes, sizeof(ExtensionBytes));
    }
    else
    {
        /*
         * The original ignores the 0x00407c4c status. The only status acted on
         * here is the ARM64 recovery guard for a physical address above 4 GiB.
         */
        Status = MmoSimlockLoadDefaults(Device, Packet + 8);
        if (Status == STATUS_CONFLICTING_ADDRESSES)
        {
            goto Leave;
        }
    }
    MmoSimlockLoadIdentity(Device, Packet + 8);
    Packet[0x29c] = In[0x4b];
    if (Operation == 2 || Operation == 3)
    {
        if (Operation == 2)
        {
            Packet[0x244] = 7;
        }
        Status = MmoFixedEsnPrepare_0040f038(Device, Path, 0x104, L"\\MMO\\certs\\devcert.bin");
        if (NT_SUCCESS(Status))
        {
            Status = MmoFixedEsnEnvironment_0040f6f4(Path, NULL, Packet + 0x6a0, 0x400, &ReadBytes);
            if (NT_SUCCESS(Status))
            {
                CertificateBytes = ReadBytes;
            }
        }
        (void)MmoSimlockCertificate_00407f3c(Device, Packet + 0x6a0, CertificateBytes,
                                             Packet + 0x2a0);
    }
    RtlCopyMemory(Packet + 0xaa0, &Time, sizeof(Time));
    if (Operation == 3)
    {
        RtlCopyMemory(&Count, In + 0x4c, sizeof(Count));
        if (Count <= 0x14c)
        {
            RtlCopyMemory(Packet + 0xaa8, In + 0x4e, Count);
        }
    }
    RtlCopyMemory(Packet + 0xbf4, In + 0x1050, 4);
    if (Operation == 0x0c)
    {
        RtlCopyMemory(Packet + 0xbf8, In + 0x1054, 4);
    }
    Primary = MmoHalInvoke(Device, "PA_SIMLOC30", 1, 0, Packet, Packet + 0xc08);
    Secondary = MmoPowerReadUlong(Packet + 0xc08);
    SecureStatus = MmoHalComplete(Primary, Secondary);
    RtlZeroMemory(Out, 0x1158);
    if (NT_SUCCESS(SecureStatus))
    {
        Out[4] = Packet[0xc10];
        if (Operation == 6 && Packet[0xcbd] == 0 &&
            RtlCompareMemory(Packet + 0xc28, Packet + 0x1b0, 0x93) != 0x93 &&
            NT_SUCCESS(MmoFixedEsnPrepare_0040f038(Device, Path, sizeof(Path),
                                                   L"\\MMO\\simlock\\unlock.bin")))
        {
            /*
             * 0x00407e40 writes the same 0x93 bytes with FILE_OVERWRITE_IF but
             * without FILE_WRITE_THROUGH; the shared writer is reused here.
             */
            (void)MmoFixedUefiWrite_0040f978(Path, 0x93, Packet + 0xc28, 1);
        }
        if (Operation == 0x0e && NT_SUCCESS(MmoFixedEsnPrepare_0040f038(
                                     Device, Path, sizeof(Path), L"\\MMO\\simlock\\unlock.bin")))
        {
            (void)MmoFixedUefiDelete_0040fab4(Path);
        }
        Out[8] = Packet[0xcbb];
        Out[9] = Packet[0xcbc];
        Out[10] = Packet[0xcbd];
        RtlCopyMemory(Out + 0x10, Packet + 0xcc0, 0x50);
        RtlCopyMemory(Out + 0x61, Packet + 0xd10, 0x70);
        Out[0x60] = Packet[0xdf0];
        RtlCopyMemory(Out + 0xd2, Packet + 0xd80, 0x70);
        Out[0xd1] = Packet[0xdf1];
        if (Packet[0xcbf] == 0)
        {
            Out[0x0c] = 1;
            MmoSetSelftestFlags_00412214(Device, 1, 2);
        }
        if (Operation == 2 || Operation == 3)
        {
            Count = Operation == 2 ? 0x980 : 0x868;
            RtlCopyMemory(Out + 0x152, Packet + (Operation == 2 ? 0xdf8 : 0x1778), Count);
            RtlCopyMemory(Out + 0x150, &Count, sizeof(Count));
        }
        Remaining = MmoPowerReadUlong(Packet + 0xdf4);
        if (Remaining != 0)
        {
            MmoPowerWriteUlong(Out + 0x144, Remaining);
            Expiry = Time + (LONGLONG)(LONG)Remaining;
            RtlCopyMemory(Out + 0x148, &Expiry, sizeof(Expiry));
            SecureStatus = MmoSimlockStartTimer(Device);
            if (Operation == 0x0c)
            {
                MmoSimlockNotifyThreshold(Device, Remaining);
            }
        }
        else if (Operation == 0x0c)
        {
            MmoNotifyEvents_004129e0(Device);
            MmoSimlockStopTimer(Device);
        }
    }
    MmoPowerWriteUlong(Out, (ULONG)SecureStatus);
    MmoPowerWriteUlong(Out + 0x10, Primary);
    MmoPowerWriteUlong(Out + 0x14, Secondary);
    Status = STATUS_SUCCESS;
Leave:
    MmoRequestLeave_00411240(Device);
Exit:
    MmoHalFree(Device, Extension);
    MmoHalFree(Device, Packet);
    return Status;
}
