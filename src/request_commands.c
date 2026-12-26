#include "commands.h"
#include "request_backends.h"

/*
 * Variable-length IOCTL adapters. These validate recovered length fields and
 * compute complete input/output spans before calling the secure backend; the
 * backend-specific descriptor layout remains in request_backends.c.
 */
static ULONG
MmoRequestWord(const UCHAR *Buffer,
               ULONG Offset)
{
    ULONG Value;
    RtlCopyMemory(&Value, Buffer + Offset, sizeof(Value));
    return Value;
}

static NTSTATUS
MmoRequestAdd(ULONG Value,
              ULONG Addend,
              ULONG *Result)
{
    if (Value > MAXULONG - Addend)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    *Result = Value + Addend;
    return STATUS_SUCCESS;
}

/* 00401bbc is the one variable request whose output size has no header. */
static NTSTATUS
MmoVariableRequest(WDFDEVICE Device,
                   WDFREQUEST Request,
                   ULONG InitialSize,
                   ULONG InputLengthOffset,
                   ULONG InputAddend,
                   ULONG OutputLengthOffset,
                   ULONG OutputAddend,
                   BOOLEAN FixedOutput,
                   ULONG FixedOutputSize,
                   MMO_REQUEST_BACKEND *Backend)
{
    UCHAR *InputBuffer;
    PVOID OutputBuffer;
    ULONG InputSize, OutputSize;
    NTSTATUS Status;

    Status = WdfRequestRetrieveInputBuffer(Request, InitialSize, (PVOID *)&InputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoRequestAdd(MmoRequestWord(InputBuffer, InputLengthOffset), InputAddend, &InputSize);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfRequestRetrieveInputBuffer(Request, InputSize, (PVOID *)&InputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (FixedOutput)
    {
        OutputSize = FixedOutputSize;
    }
    else
    {
        Status = MmoRequestAdd(MmoRequestWord(InputBuffer, OutputLengthOffset), OutputAddend,
                               &OutputSize);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    Status = WdfRequestRetrieveOutputBuffer(Request, OutputSize, &OutputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = Backend(Device, InputBuffer, OutputBuffer);
    WdfRequestSetInformation(Request, OutputSize);
    return Status;
}

#define MMO_VARIABLE_COMMAND(Address, Initial, InputOffset, InputExtra, OutputOffset, OutputExtra, \
                             Fixed, FixedSize, Leaf)                                               \
    NTSTATUS MmoCommand_##Address(WDFDEVICE Device, PVOID Input, PVOID Output, WDFREQUEST Request) \
    {                                                                                              \
        UNREFERENCED_PARAMETER(Input);                                                             \
        UNREFERENCED_PARAMETER(Output);                                                            \
        return MmoVariableRequest(Device, Request, Initial, InputOffset, InputExtra, OutputOffset, \
                                  OutputExtra, Fixed, FixedSize, Leaf);                            \
    }

MMO_VARIABLE_COMMAND(00401bbc,
                     0x08,
                     0x00,
                     0x07,
                     0x00,
                     0x00,
                     FALSE,
                     0,
                     MmoRequestBackend_00405ff0)
MMO_VARIABLE_COMMAND(00401c48,
                     0x0c,
                     0x00,
                     0x0b,
                     0x04,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_00408a84)
MMO_VARIABLE_COMMAND(00401cd8,
                     0x18,
                     0x00,
                     0x17,
                     0x04,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_00408bbc)
MMO_VARIABLE_COMMAND(00401d68,
                     0x10,
                     0x04,
                     0x0f,
                     0x08,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_0040645c)
MMO_VARIABLE_COMMAND(00401df8,
                     0x08,
                     0x00,
                     0x07,
                     0x00,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_0041366c)
MMO_VARIABLE_COMMAND(00401e88,
                     0x68,
                     0x5c,
                     0x67,
                     0x60,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_00406308)
MMO_VARIABLE_COMMAND(00401fdc,
                     0x0c,
                     0x00,
                     0x0b,
                     0x04,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_0040926c)
MMO_VARIABLE_COMMAND(0040206c,
                     0x120,
                     0x118,
                     0x11f,
                     0,
                     0,
                     TRUE,
                     4,
                     MmoRequestBackend_00404260)
MMO_VARIABLE_COMMAND(004020fc,
                     0x1c,
                     0x14,
                     0x1b,
                     0x10,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_004044d0)
MMO_VARIABLE_COMMAND(0040218c,
                     0x10,
                     0x04,
                     0x0f,
                     0x08,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_0040e2b0)
MMO_VARIABLE_COMMAND(0040221c,
                     0x10,
                     0x04,
                     0x0f,
                     0x08,
                     0x07,
                     FALSE,
                     0,
                     MmoRequestBackend_0040e3b0)
#undef MMO_VARIABLE_COMMAND

/* 0x00401a34: label request; input bit 0x10&8 selects the extended label backend. */
NTSTATUS
MmoCommand_00401a34(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *InputBuffer;
    PVOID OutputBuffer;
    ULONG InputSize, OutputSize;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);

    Status = WdfRequestRetrieveInputBuffer(Request, 0xbb, (PVOID *)&InputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoRequestAdd(MmoRequestWord(InputBuffer, 0xb4), 0xbb, &InputSize);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfRequestRetrieveInputBuffer(Request, InputSize, (PVOID *)&InputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoRequestAdd(MmoRequestWord(InputBuffer, 0x9c), 7, &OutputSize);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfRequestRetrieveOutputBuffer(Request, OutputSize, &OutputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if ((InputBuffer[0x10] & 8) != 0)
    {
        Status = MmoRequestBackend_00408f84(Device, InputBuffer, OutputBuffer);
    }
    else
    {
        Status = MmoRequestBackend_00408e78(Device, InputBuffer, OutputBuffer);
    }
    WdfRequestSetInformation(Request, OutputSize);
    return Status;
}

/* 0x004022ac: one-byte query of the secure handshake state. */
NTSTATUS
MmoCommand_004022ac(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *OutputBuffer;
    UCHAR Value = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    Status = WdfRequestRetrieveOutputBuffer(Request, 1, (PVOID *)&OutputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoRequestBackend_004040e0(Device, &Value);
    if (NT_SUCCESS(Status))
    {
        *OutputBuffer = Value;
    }
    WdfRequestSetInformation(Request, 1);
    return Status;
}

/* 0x00402354: fixed driver version (21, 1078, "21.1078.417.212"). */
NTSTATUS
MmoCommand_00402354(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    static const char Version[] = "21.1078.417.212";
    const ULONG Major = 21, Minor = 1078;
    PVOID InputBuffer;
    UCHAR *OutputBuffer;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    Status = WdfRequestRetrieveInputBuffer(Request, 4, &InputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = WdfRequestRetrieveOutputBuffer(Request, 0x28, (PVOID *)&OutputBuffer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    RtlCopyMemory(OutputBuffer, &Major, sizeof(Major));
    RtlCopyMemory(OutputBuffer + 4, &Minor, sizeof(Minor));
    RtlCopyMemory(OutputBuffer + 8, Version, sizeof(Version));
    WdfRequestSetInformation(Request, 0x28);
    return Status;
}
