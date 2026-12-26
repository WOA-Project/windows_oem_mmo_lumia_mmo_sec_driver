#include "commands.h"
#include "runtime.h"
#include "firmware.h"
#include "firmware_ioctl.h"

#define MMO_IOCTL_FIRMWARE_SET                                                                     \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x92a, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* 0x9c4124a4: read a UEFI variable (input 100 bytes, output capacity + 11; 0x004091dc). */
#define MMO_IOCTL_FIRMWARE_READ_VARIABLE                                                           \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x929, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* 0x9c4124bc: query a UEFI variable length (input 0x60 bytes, output 4; 0x00409144). */
#define MMO_IOCTL_FIRMWARE_QUERY_LENGTH                                                            \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x92f, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_GET_LAST_RESULTS                                                                 \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x92c, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_SET_DEBUG CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x915, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x903                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x903, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x91A                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x91a, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x93B                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x93b, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x93C                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x93c, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_IOCTL_FUNCTION_0x93F                                                                   \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, 0x93f, METHOD_BUFFERED, FILE_ANY_ACCESS)

/*
 * Work-item IOCTL routing. Fixed minimums and variable-length fields below are
 * recovered public-buffer contracts; they are not inferred from private type
 * names. The driver serializes these routes before invoking command adapters.
 */
typedef struct MMO_IOCTL_ROUTE
{
    ULONG Code;
    ULONG InputMinimum;
    ULONG OutputMinimum;
    MMO_COMMAND *Execute;
    ULONG InputLengthOffset;
    ULONG InputPadding;
    ULONG OutputLengthOffset;
    ULONG OutputPadding;
    ULONG OutputScale;
} MMO_IOCTL_ROUTE;

/*
 * Route metadata describes the minimum fixed input/output bytes and, where
 * nonzero, the ULONG length field and padding used to compute a dynamic span.
 * The table keeps original low-word encodings; the helper extracts the
 * function field for CTL_CODE without changing those recovered route values.
 * Unsupported and legacy status paths below remain deliberate.
 */
#define MMO_IOCTL_FROM_ROUTE_LOW_WORD(ControlCode)                                                 \
    CTL_CODE(MMO_IOCTL_DEVICE_TYPE, (((ControlCode) >> 2) & 0x0fff), METHOD_BUFFERED,              \
             FILE_ANY_ACCESS)
#define ROUTE(ControlCode, InputLength, OutputLength, Address)                                     \
    {MMO_IOCTL_FROM_ROUTE_LOW_WORD(ControlCode),                                                   \
     InputLength,                                                                                  \
     OutputLength,                                                                                 \
     MmoCommand_##Address,                                                                         \
     0,                                                                                            \
     0,                                                                                            \
     0,                                                                                            \
     0,                                                                                            \
     0}
#define INPUT_ROUTE(ControlCode, InputLength, Offset, Padding, Address)                            \
    {MMO_IOCTL_FROM_ROUTE_LOW_WORD(ControlCode),                                                   \
     InputLength,                                                                                  \
     0,                                                                                            \
     MmoCommand_##Address,                                                                         \
     Offset,                                                                                       \
     Padding,                                                                                      \
     0,                                                                                            \
     0,                                                                                            \
     0}
#define OUTPUT_ROUTE(ControlCode, InputLength, Offset, Padding, Scale, Address)                    \
    {MMO_IOCTL_FROM_ROUTE_LOW_WORD(ControlCode),                                                   \
     InputLength,                                                                                  \
     0,                                                                                            \
     MmoCommand_##Address,                                                                         \
     0,                                                                                            \
     0,                                                                                            \
     Offset,                                                                                       \
     Padding,                                                                                      \
     Scale}
static const MMO_IOCTL_ROUTE MmoRoutes[] = {ROUTE(0x2404, 0x11, 4, 00408dc4),
                                            ROUTE(0x2408, 0, 0, 00401a34),
                                            ROUTE(0x2410, 4, 8, 004120fc),
                                            INPUT_ROUTE(0x2414, 12, 4, 11, 004065ec),
                                            ROUTE(0x2418, 0x24, 0, 00406a1c),
                                            ROUTE(0x241c, 0, 0x20, 00406ac4),
                                            ROUTE(0x2420, 0x74, 0, 00406b90),
                                            ROUTE(0x2424, 0, 0x154, 00406c48),
                                            ROUTE(0x2428, 0, 0x14, 00406d04),
                                            OUTPUT_ROUTE(0x242c, 4, 0, 7, 1, 00406e68),
                                            ROUTE(0x2430, 0x1204, 0x1158, 004080b4),
                                            ROUTE(0x2434, 0, 1, 00406dd0),
                                            ROUTE(0x2438, 4, 0, 00413894),
                                            ROUTE(0x243c, 0, 0, 00401bbc),
                                            ROUTE(0x2440, 0, 0, 00405554),
                                            ROUTE(0x2444, 8, 0x20, 004056a8),
                                            ROUTE(0x2448, 0, 0, 00406f50),
                                            ROUTE(0x244c, 0, 1, 004073a0),
                                            ROUTE(0x2450, 4, 4, 00407448),
                                            ROUTE(0x2458, 0, 0x28, 00414394),
                                            ROUTE(0x245c, 0x78, 0x18, 00414514),
                                            ROUTE(0x2460, 0x18, 1, 00414650),
                                            ROUTE(0x2464, 0, 1, 0041482c),
                                            ROUTE(0x246c, 4, 4, 004089dc),
                                            ROUTE(0x2470, 0, 0, 00401c48),
                                            ROUTE(0x2474, 0, 0, 00401d68),
                                            ROUTE(0x2478, 0, 0, 00401b1c),
                                            ROUTE(0x247c, 0, 0, 00401df8),
                                            ROUTE(0x2480, 300, 4, 0040e610),
                                            OUTPUT_ROUTE(0x2484, 0x134, 0x130, 7, 1, 0040e6d8),
                                            INPUT_ROUTE(0x2488, 0x138, 0x130, 0x137, 0040e780),
                                            ROUTE(0x248c, 300, 0, 0040e890),
                                            ROUTE(0x2490, 300, 4, 0040e928),
                                            OUTPUT_ROUTE(0x2494, 0x130, 300, 8, 1, 0040e9f4),
                                            INPUT_ROUTE(0x2498, 8, 0, 7, 0040622c),
                                            ROUTE(0x249c, 0, 0, 00401e88),
                                            ROUTE(0x24a0, 0, 0, 00414908),
                                            ROUTE(0x24ac, 0, 4, 0041392c),
                                            INPUT_ROUTE(0x24b4, 8, 0, 7, 00404184),
                                            INPUT_ROUTE(0x24b8, 12, 4, 11, 0041134c),
                                            ROUTE(0x24c0, 0, 0, 0040206c),
                                            INPUT_ROUTE(0x24c4, 8, 0, 7, 00404358),
                                            ROUTE(0x24c8, 0, 0, 004020fc),
                                            ROUTE(0x24cc, 0, 4, 00411c24),
                                            ROUTE(0x24d0, 0, 12, 00411cb8),
                                            ROUTE(0x24d4, 0, 4, 00404434),
                                            ROUTE(0x24d8, 0, 0, 00401fdc),
                                            ROUTE(0x24dc, 0, 0x94, 0040465c),
                                            ROUTE(0x24e0, 0, 0, 00401cd8),
                                            ROUTE(0x24e4, 0, 8, 00414894),
                                            OUTPUT_ROUTE(0x24e8, 8, 4, 7, 1, 004066ec),
                                            ROUTE(0x24f4, 0, 0x32, 00410df4),
                                            ROUTE(0x24f8, 0x32, 0, 00410e74),
                                            ROUTE(0x2500, 0, 0, 0040218c),
                                            ROUTE(0x2504, 0x60, 0, 00414474),
                                            INPUT_ROUTE(0x2508, 8, 0, 7, 00413750),
                                            INPUT_ROUTE(0x250c, 12, 4, 11, 00411578),
                                            OUTPUT_ROUTE(0x2510, 8, 4, 7, 1, 00411678),
                                            ROUTE(0x2514, 0, 0, 0040221c),
                                            ROUTE(0x2518, 0, 0, 004022ac),
                                            ROUTE(0x251c, 0, 1, 00404720),
                                            ROUTE(0x2520, 0, 0, 004071d8),
                                            ROUTE(0x258c, 0, 0, 00402354)};
#undef ROUTE
#undef INPUT_ROUTE
#undef OUTPUT_ROUTE

static ULONG
MmoReadUlong(const UCHAR *Buffer,
             ULONG Offset)
{
    ULONG Value;

    RtlCopyMemory(&Value, Buffer + Offset, sizeof(Value));
    return Value;
}

static NTSTATUS
MmoBufferSize(ULONG Length,
              ULONG Scale,
              ULONG Padding,
              size_t *Size)
{

    if (Length > (MAXULONG - Padding) / Scale)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    *Size = (size_t)Length * Scale + Padding;
    return STATUS_SUCCESS;
}

static NTSTATUS
MmoFirmwareRequest(WDFREQUEST Request,
                   BOOLEAN Read)
{
    /*
     * The input uses a UTF-16 name at +0, vendor GUID at +0x50, and for reads
     * a capacity ULONG at +0x60. The output starts with returned length and
     * attributes ULONGs followed by data; the helper validates the name's
     * terminator within its fixed 0x50-byte field.
     */
    UCHAR *Input, *Output;
    ULONG Index, Capacity;
    size_t Minimum;
    NTSTATUS Status =
        WdfRequestRetrieveInputBuffer(Request, Read ? 100 : 0x60, (PVOID *)&Input, NULL);

    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    for (Index = 0; Index < 0x50; Index += sizeof(WCHAR))
    {
        if (Input[Index] == 0 && Input[Index + 1] == 0)
        {
            break;
        }
    }

    if (Index == 0x50)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Capacity = Read ? MmoReadUlong(Input, 0x60) : 0;
    Status = MmoBufferSize(Capacity, 1, Read ? 11 : 4, &Minimum);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfRequestRetrieveOutputBuffer(Request, Minimum, (PVOID *)&Output, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (Read)
    {
        Status = MmoFirmwareRead((PCWSTR)Input, (LPGUID)(Input + 0x50), Capacity, (PULONG)Output,
                                 (PULONG)(Output + 4), Output + 8);
    }
    else
    {
        Status = MmoFirmwareQueryLength((PCWSTR)Input, (LPGUID)(Input + 0x50), (PULONG)Output);
    }
    WdfRequestSetInformation(Request, Minimum);
    return Status;
}

static NTSTATUS
MmoExecuteRoute(const MMO_IOCTL_ROUTE *Route,
                WDFDEVICE Device,
                WDFREQUEST Request)
{
    PVOID Input = NULL, Output = NULL;
    size_t OutputMinimum = Route->OutputMinimum, Minimum;
    NTSTATUS Status;

    /* Check fixed and derived input spans before exposing them to a backend. */
    if (Route->InputMinimum)
    {
        Status = WdfRequestRetrieveInputBuffer(Request, Route->InputMinimum, &Input, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    if (Route->InputPadding)
    {
        Status = MmoBufferSize(MmoReadUlong(Input, Route->InputLengthOffset), 1,
                               Route->InputPadding, &Minimum);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = WdfRequestRetrieveInputBuffer(Request, Minimum, &Input, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }

    if (Route->OutputScale)
    {
        Status = MmoBufferSize(MmoReadUlong(Input, Route->OutputLengthOffset), Route->OutputScale,
                               Route->OutputPadding, &OutputMinimum);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    if (OutputMinimum)
    {
        Status = WdfRequestRetrieveOutputBuffer(Request, OutputMinimum, &Output, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    Status = Route->Execute(Device, Input, Output, Request);
    if (OutputMinimum)
    {
        WdfRequestSetInformation(Request, OutputMinimum);
    }
    return Status;
}

/*++
Routine Description:
    Handles special firmware/result/debug requests, preserves explicit
    unsupported statuses, then validates and dispatches the matching recovered
    route. Buffer lengths are checked before adapter invocation.

Arguments:
    Device - target KMDF device.
    Request - framework request whose input/output buffers are validated.
    Code - 32-bit IOCTL code.

Return Value:
    Route/backend status or the original unsupported/invalid-request status.
--*/
NTSTATUS
MmoDispatchIoctl(WDFDEVICE Device,
                 WDFREQUEST Request,
                 ULONG Code)
{
    PVOID Input, Output;
    NTSTATUS Status;
    ULONG Index;

    /*
     * Firmware set/query/read and result/debug requests have distinct public
     * buffers and information counts, so they bypass the common route table.
     * Unsupported codes retain their recovered statuses rather than falling
     * through to an adapter.
     */
    if (Code == MMO_IOCTL_FIRMWARE_SET)
    {
        return MmoFirmwareSetRequest(Request);
    }
    if (Code == MMO_IOCTL_FIRMWARE_READ_VARIABLE || Code == MMO_IOCTL_FIRMWARE_QUERY_LENGTH)
    {
        return MmoFirmwareRequest(Request, Code == MMO_IOCTL_FIRMWARE_READ_VARIABLE);
    }
    if (Code == MMO_IOCTL_GET_LAST_RESULTS)
    {
        Status = WdfRequestRetrieveOutputBuffer(Request, 12, &Output, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = MmoReadLastResults_00410180(Output);
        WdfRequestSetInformation(Request, 12);
        return Status;
    }
    if (Code == MMO_IOCTL_SET_DEBUG)
    {
        Status = WdfRequestRetrieveInputBuffer(Request, 4, &Input, NULL);
        return NT_SUCCESS(Status) ? MmoSetDebug_004100f0(Input) : Status;
    }
    if (Code == MMO_IOCTL_FUNCTION_0x903)
    {
        Status = WdfRequestRetrieveInputBuffer(Request, 8, &Input, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = WdfRequestRetrieveOutputBuffer(Request, 4, &Output, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        if (MmoReadUlong(Input, 0) == 2)
        {
            Status = MmoCommand_00415330(Device, Input, Output, Request);
        }
        else
        {
            Status = MmoCommand_004153d8(Device, Input, Output, Request);
        }
        WdfRequestSetInformation(Request, 4);
        return Status;
    }
    if (Code == MMO_IOCTL_FUNCTION_0x93F)
    {
        size_t Minimum;
        ULONG OutputLength;
        Status = WdfRequestRetrieveInputBuffer(Request, 0x18, &Input, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        OutputLength = MmoReadUlong(Input, 0x10);
        Status = MmoBufferSize(MmoReadUlong(Input, 0xc), 1, 0x17, &Minimum);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = WdfRequestRetrieveInputBuffer(Request, Minimum, &Input, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = MmoBufferSize(OutputLength, 1, 11, &Minimum);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        Status = WdfRequestRetrieveOutputBuffer(Request, Minimum, &Output, NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        WdfRequestSetInformation(Request, Minimum);
        return STATUS_NOT_SUPPORTED;
    }

    switch (Code)
    {
    case MMO_IOCTL_FUNCTION_0x91A:
    case MMO_IOCTL_FUNCTION_0x93B:
    case MMO_IOCTL_FUNCTION_0x93C:
        return STATUS_NOT_SUPPORTED;
    case MMO_IOCTL_CALLER_CONTEXT_NOTIFICATION:
        return STATUS_INTERNAL_ERROR;
    default:
        break;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(MmoRoutes); ++Index)
    {
        if (MmoRoutes[Index].Code == Code)
        {
            return MmoExecuteRoute(MmoRoutes + Index, Device, Request);
        }
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

/*++
Routine Description:
    Clears per-request result state except for the last-results query,
    serializes dispatch for up to the recovered ten-second relative timeout,
    stores the final status, completes the request, and releases the semaphore.

Arguments:
    Item - device-parented work item containing the queued request and code.

Return Value:
    None; the request is completed through WDF.
--*/
VOID
MmoIoctlWorkItem_004024d8(WDFWORKITEM Item)
{
    MMO_WORK_CONTEXT *Work = MmoGetWorkContext(Item);
    MMO_DEVICE_CONTEXT *Context = MmoGetDeviceContext(Work->Device);
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    if (Work->IoControlCode != MMO_IOCTL_GET_LAST_RESULTS)
    {
        MmoGlobalState.LastStatus = 0;
        MmoGlobalState.PrimaryResult = 0;
        MmoGlobalState.SecondaryResult = 0;
    }
    /* Serialize command work for the recovered 10-second relative timeout. */
    Timeout.QuadPart = MMO_RELATIVE_TIMEOUT_10_SECONDS;
    Status = KeWaitForSingleObject(&Context->Semaphore, Executive, KernelMode, FALSE, &Timeout);
    if (Status != STATUS_TIMEOUT)
    {
        Status = MmoDispatchIoctl(Work->Device, Work->Request, Work->IoControlCode);
    }
    if (Work->IoControlCode != MMO_IOCTL_GET_LAST_RESULTS)
    {
        MmoGlobalState.LastStatus = Status;
    }
    WdfRequestComplete(Work->Request, Status);
    KeReleaseSemaphore(&Context->Semaphore, IO_NO_INCREMENT, 1, FALSE);
}
