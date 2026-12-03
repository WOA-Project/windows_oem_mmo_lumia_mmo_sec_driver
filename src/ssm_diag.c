#include "ssm_diag.h"
#include "fixed_backends.h"

/*
 * DiagCSI NV channel used by SSM state policy. It opens the named device,
 * performs the initialization request, then exchanges NV packets with a
 * synchronous ten-second timeout. The caller's actual reply capacity is
 * checked independently of the 4-KiB WDF allocation.
 */
/*++
Routine Description:
    Sends one DiagCSI NV packet synchronously with a ten-second timeout. The
    4-KiB WDF output allocation starts with the recovered 24-byte seed, but
    copied reply bytes are bounded by both minimumReply and outputBytes.

Arguments:
    Device - device with initialized DiagCSI target.
    Input, InputBytes - request packet and exact byte count.
    Output, OutputBytes - caller-owned result and its true capacity.
    MinimumReply - minimum acceptable returned byte count.
    ReplyBytes - receives the actual count on success.

Return Value:
    WDF send status or STATUS_INFO_LENGTH_MISMATCH for an invalid reply span.
--*/
static NTSTATUS
MmoDiagExchange_00404c18(WDFDEVICE Device,
                         PVOID Input,
                         ULONG InputBytes,
                         PVOID Output,
                         ULONG OutputBytes,
                         ULONG MinimumReply,
                         PULONG ReplyBytes)
{
    static const UCHAR Seed[24] = {0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
                                   0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
                                   0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a};
    MMO_DIAGNOSTIC_CONTEXT *Context = MmoGetDiagnosticContext(Device);
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_REQUEST_SEND_OPTIONS Options;
    WDFREQUEST Request = NULL;
    WDFMEMORY InputMemory = NULL, OutputMemory = NULL;
    ULONG_PTR Received;
    PVOID Buffer;
    NTSTATUS Status;
    *ReplyBytes = 0;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfRequestCreate(&Attributes, Context->Target, &Request);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = WdfMemoryCreate(&Attributes, NonPagedPoolNx, 0, InputBytes, &InputMemory, NULL);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = WdfMemoryCreate(&Attributes, NonPagedPoolNx, 0, 0x1000, &OutputMemory, NULL);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = WdfMemoryCopyFromBuffer(InputMemory, 0, Input, InputBytes);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Status = WdfMemoryCopyFromBuffer(OutputMemory, 0, (PVOID)Seed, sizeof(Seed));
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    /* The output buffer begins with the original 24-byte seed. */
    Status = WdfIoTargetFormatRequestForIoctl(Context->Target, Request, MMO_DIAGCSI_EXCHANGE_IOCTL,
                                              InputMemory, NULL, OutputMemory, NULL);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, WDF_REQUEST_SEND_OPTION_SYNCHRONOUS);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&Options, WDF_REL_TIMEOUT_IN_SEC(10));
    if (!WdfRequestSend(Request, Context->Target, &Options))
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Done;
    }
    Status = WdfRequestGetStatus(Request);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    Received = WdfRequestGetInformation(Request);
    if (Received < MinimumReply || Received > OutputBytes || Received > 0x1000)
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
        goto Done;
    }
    Buffer = WdfMemoryGetBuffer(OutputMemory, NULL);
    RtlCopyMemory(Output, Buffer, (SIZE_T)Received);
    *ReplyBytes = (ULONG)Received;
Done:
    if (OutputMemory != NULL)
    {
        WdfObjectDelete(OutputMemory);
    }
    if (InputMemory != NULL)
    {
        WdfObjectDelete(InputMemory);
    }
    if (Request != NULL)
    {
        WdfObjectDelete(Request);
    }
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: DiagCSI NV exchange failed: %08lx\n", Status);
    }
    return Status;
}

NTSTATUS
MmoSsmInitializeDiag_004049c0(WDFDEVICE Device)
{
    MMO_DIAGNOSTIC_CONTEXT *Context = MmoGetDiagnosticContext(Device);
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_IO_TARGET_OPEN_PARAMS Parameters;
    WDF_MEMORY_DESCRIPTOR Input, Output;
    UNICODE_STRING Name;
    ULONG Request[4] = {1, 0, 0x00070002, 0};
    UCHAR Reply[0x100] = {0};
    NTSTATUS Status;
    if (Context->Target != NULL)
    {
        return STATUS_SUCCESS;
    }
    Context->Device = Device;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Status = WdfIoTargetCreate(Device, &Attributes, &Context->Target);
    if (!NT_SUCCESS(Status))
    {
        goto Done;
    }
    RtlInitUnicodeString(&Name, L"\\Device\\DiagCSI");
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&Parameters, &Name, 0x1f0000);
    Parameters.ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE;
    Parameters.CreateDisposition = FILE_OPEN;
    Parameters.CreateOptions = FILE_NON_DIRECTORY_FILE;
    Status = WdfIoTargetOpen(Context->Target, &Parameters);
    if (!NT_SUCCESS(Status))
    {
        WdfObjectDelete(Context->Target);
        Context->Target = NULL;
        goto Done;
    }
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Input, Request, sizeof(Request));
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Output, Reply, sizeof(Reply));
    Status = WdfIoTargetSendIoctlSynchronously(Context->Target, NULL, MMO_DIAGCSI_INITIALIZE_IOCTL,
                                               &Input, &Output, NULL, NULL);
Done:
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: DiagCSI NV initialization failed: %08lx\n", Status);
    }
    return Status;
}

static LONG
MmoDiagNvOpen_00404eac(WDFDEVICE Device)
{
    static const char Path[] = "/nv/item_files/modem/ssm_mode";
    UCHAR Request[0x4c] = {0}, Reply[0x80] = {0};
    ULONG Bytes, Descriptor, Error;
    NTSTATUS Status;
    /* Open packet uses the path at +12; response descriptor/error are +4/+8. */
    Request[0] = 0x4b;
    Request[1] = 0x13;
    Request[2] = 2;
    RtlCopyMemory(Request + 12, Path, sizeof(Path));
    Status = MmoDiagExchange_00404c18(Device, Request, sizeof(Request), Reply, sizeof(Reply), 12,
                                      &Bytes);
    if (!NT_SUCCESS(Status))
    {
        return -1;
    }
    RtlCopyMemory(&Error, Reply + 8, sizeof(Error));
    if (Error != 0)
    {
        return (LONG)(0U - Error);
    }
    RtlCopyMemory(&Descriptor, Reply + 4, sizeof(Descriptor));
    return (LONG)Descriptor;
}

static NTSTATUS
MmoDiagNvRead_00405080(WDFDEVICE Device,
                       ULONG Descriptor,
                       PULONG Value)
{
    ULONG Request[4] = {0x0004134b, 0, 4, 0};
    UCHAR Reply[0x80] = {0};
    ULONG Bytes, Count, Error;
    NTSTATUS Status;
    Request[1] = Descriptor;
    Status = MmoDiagExchange_00404c18(Device, Request, sizeof(Request), Reply, sizeof(Reply), 20,
                                      &Bytes);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    /* Read response reports count at +12 and error at +16; payload starts +20. */
    RtlCopyMemory(&Error, Reply + 16, sizeof(Error));
    if (Error != 0)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "mmo_sec: DiagCSI NV read error: %lu\n",
                   Error);
    }
    RtlCopyMemory(&Count, Reply + 12, sizeof(Count));
    if (Count > sizeof(*Value) || Count > Bytes - 20)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: invalid DiagCSI NV read length: %lu\n", Count);
        return STATUS_INFO_LENGTH_MISMATCH;
    }
    RtlCopyMemory(Value, Reply + 20, Count);
    return Status;
}

static VOID
MmoDiagNvClose_00404fb0(WDFDEVICE Device,
                        ULONG Descriptor)
{
    ULONG Request[2] = {0x0003134b, 0};
    UCHAR Reply[0x80] = {0};
    ULONG Bytes, Error;
    NTSTATUS Status;
    Request[1] = Descriptor;
    Status =
        MmoDiagExchange_00404c18(Device, Request, sizeof(Request), Reply, sizeof(Reply), 8, &Bytes);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(&Error, Reply + 4, sizeof(Error));
        if (Error != 0)
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "mmo_sec: DiagCSI NV close error: %lu\n", Error);
        }
    }
}

/*++
Routine Description:
    Opens, reads, and closes /nv/item_files/modem/ssm_mode. NV error 2 on open
    maps to the original ASCII "1111" value; other open failures are errors.

Arguments:
    Device - device with initialized DiagCSI target.
    Value - receives the four-byte NV value or compatibility value.

Return Value:
    NV read status or STATUS_INVALID_HANDLE for other open failures.
--*/
NTSTATUS
MmoSsmReadNv_00405164(WDFDEVICE Device,
                      PULONG Value)
{
    LONG Descriptor = MmoDiagNvOpen_00404eac(Device);
    NTSTATUS Status;
    if (Descriptor == -2)
    {
        /* Original missing-item compatibility value: ASCII "1111". */
        *Value = 0x31313131;
        return STATUS_SUCCESS;
    }
    if (Descriptor < 0)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: opening ssm_mode failed: %ld\n", Descriptor);
        return STATUS_INVALID_HANDLE;
    }
    Status = MmoDiagNvRead_00405080(Device, (ULONG)Descriptor, Value);
    MmoDiagNvClose_00404fb0(Device, (ULONG)Descriptor);
    return Status;
}
