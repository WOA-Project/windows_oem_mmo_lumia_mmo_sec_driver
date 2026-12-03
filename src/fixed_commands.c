#include "commands.h"
#include "fixed_backends.h"
#include "hal.h"
#include "request_backends.h"
#include "selftest.h"

/*
 * Fixed secure-command adapters. Address suffixes identify original binary
 * virtual addresses; packet fields remain 32-bit wire words even though the
 * adapter, input, and output pointers are native.
 */
static ULONG
MmoFixedReadUlong(const UCHAR *Buffer,
                  ULONG Offset)
{
    ULONG Value;
    RtlCopyMemory(&Value, Buffer + Offset, sizeof(Value));
    return Value;
}

static NTSTATUS
MmoFixedSharedPhysical(WDFDEVICE Device,
                       PVOID Address,
                       PULONG Physical)
{
    NTSTATUS Status = MmoHalCheckAllocation(Device, Address);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return MmoHalPhysical32(Address, Physical);
}

static NTSTATUS
MmoFixedApplet(WDFDEVICE Device,
               PCSTR Applet,
               ULONG Command,
               ULONG Argument,
               PVOID Input,
               PVOID Output,
               ULONG SecondaryOffset)
{
    ULONG PrimaryResult, Secondary;
    PrimaryResult = MmoHalInvoke(Device, Applet, Command, Argument, Input, Output);
    Secondary = MmoFixedReadUlong((const UCHAR *)Input, SecondaryOffset);
    return MmoHalComplete(PrimaryResult, Secondary);
}

static NTSTATUS
MmoFixedRaw(WDFDEVICE Device,
            ULONG Operation,
            ULONG First,
            ULONG Second,
            ULONG Third,
            ULONG Fourth,
            ULONG Fifth)
{
    ULONG Primary = MmoHalInvokeRaw(Device, Operation, First, Second, Third, Fourth, Fifth);
    return MmoHalComplete(Primary, 1);
}

NTSTATUS
MmoCommand_00408dc4(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x20);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, (UCHAR *)Input + 4, 0x10);
        Packet[0x14] = *(UCHAR *)Input;
        Status = MmoFixedApplet(Device, "PA_LABEL2", 0x0b, 0, Packet, Packet + 0x18, 0x18);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Packet + 0x1c, sizeof(ULONG));
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406a1c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x2c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, sizeof(ULONG));
        RtlCopyMemory(Packet + 8, (UCHAR *)Input + 4, 0x20);
        Status = MmoFixedApplet(Device, "PA_OTP", 0x15, 1, Packet, Packet + 0x28, 0x28);
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406ac4(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x0c);
    Data = MmoHalAllocate(Device, 0x20);
    if (Packet == NULL || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoFixedSharedPhysical(Device, Data, &Physical);
    if (NT_SUCCESS(Status))
    {
        Packet[0] = 0;
        RtlCopyMemory(Data, Input, 0x20);
        RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
        Status = MmoFixedRaw(Device, 0xf000000f, Physical, 0, 0, 0, 0);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Data, 0x20);
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_004120fc(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SELFTEST_CONTEXT *Context = MmoGetSelftestContext(Device);
    ULONG Operation = MmoFixedReadUlong(Input, 0);
    ULONG Result;
    UNREFERENCED_PARAMETER(Request);
    if (Operation == 0)
    {
        Context->Flags[0] = 0;
        MmoFixedSelftestInitialize_00405e40(Device);
        Result = Context->Flags[0];
        ((ULONG *)Output)[0] = Result == 5;
        ((ULONG *)Output)[1] = Result;
        return STATUS_SUCCESS;
    }
    if (Operation == 1)
    {
        MmoFixedSelftestRun_00412258(Device, 1);
        Result = Context->Flags[1];
        ((ULONG *)Output)[0] = Result == 3;
        ((ULONG *)Output)[1] = Result;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
MmoCommand_004153d8(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    ULONG Operation = MmoFixedReadUlong(Input, 0);
    if (Operation == 0)
    {
        return MmoFixedScmAction_0041548c(Device, Input, Output, Request);
    }
    if (Operation == 1)
    {
        return MmoFixedScmAction_00415554(Device, Input, Output, Request);
    }
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
MmoCommand_00407448(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    ULONG Operation = MmoFixedReadUlong(Input, 0);
    ULONG Value = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    switch (Operation)
    {
    case 0:
        Status = MmoFixedValueAction_004074e0(Device, &Value);
        break;
    case 1:
        Status = MmoFixedValueAction_00407588(Device, &Value);
        break;
    case 2:
        Status = MmoFixedValueAction_00407630(Device, &Value);
        break;
    default:
        return STATUS_NOT_SUPPORTED;
    }
    if (NT_SUCCESS(Status))
    {
        *(ULONG *)Output = Value;
    }
    return Status;
}

NTSTATUS
MmoCommand_004065ec(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data = NULL;
    ULONG Size, Physical = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 4);
    if (Size > MAXULONG - 11)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    if (Size != 0)
    {
        Data = MmoHalAllocate(Device, Size);
    }
    if (Size != 0 && Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        RtlCopyMemory(Data, (UCHAR *)Input + 8, Size);
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoRequestEnter_004111c0(Device);
    }
    if (NT_SUCCESS(Status))
    {
        ULONG Command = MmoFixedReadUlong(Input, 0);
        RtlCopyMemory(Packet + 4, &Command, sizeof(Command));
        RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
        RtlCopyMemory(Packet + 12, &Size, sizeof(Size));
        Status = MmoFixedRaw(Device, 0xf000002a, Command, Physical, Size, 0, 0);
        MmoRequestLeave_00411240(Device);
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406b90(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x7c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoRequestEnter_004111c0(Device);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 4, Input, 0x74);
            Status = MmoFixedApplet(Device, "PA_OTP", 0x17, 1, Packet, Packet + 0x78, 0x78);
            MmoRequestLeave_00411240(Device);
            if (NT_SUCCESS(Status))
            {
                Status = STATUS_SUCCESS;
            }
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406c48(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x15c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoRequestEnter_004111c0(Device);
        if (NT_SUCCESS(Status))
        {
            Status = MmoFixedApplet(Device, "PA_OTP", 0x16, 1, Packet, Packet + 4, 4);
            MmoRequestLeave_00411240(Device);
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(Output, Packet + 8, 0x154);
            }
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406d04(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x0c);
    Data = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoFixedSharedPhysical(Device, Data, &Physical);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Data, Input, 0x14);
        RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
        Status = MmoFixedRaw(Device, 0xf0000007, Physical, 0, 0, 0, 0);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Data, 0x14);
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00406e68(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Size, Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 0);
    if (Size > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x10);
    Data = Size == 0 ? NULL : MmoHalAllocate(Device, Size);
    if (Packet == NULL || Size == 0 || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Data, (UCHAR *)Input + 4, Size);
            RtlCopyMemory(Packet + 4, &Size, sizeof(Size));
            RtlCopyMemory(Packet + 12, &Physical, sizeof(Physical));
            Status = MmoFixedRaw(Device, 0xf000000a, Size, Physical, 0, 0, 0);
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(Output, &Size, sizeof(Size));
                RtlCopyMemory((UCHAR *)Output + 4, Data, Size);
            }
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_004073a0(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    ULONG Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x0c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoFixedSharedPhysical(Device, Packet + 8, &Physical);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 8, Input, sizeof(UCHAR));
        Status = MmoFixedRaw(Device, 0xf000002b, Physical, 0, 0, 0, 0);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Packet + 8, sizeof(UCHAR));
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_004089dc(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 8, Input, sizeof(ULONG));
        Status = MmoFixedApplet(Device, "PA_SVCTAG2", 1, 0, Packet, Packet + 12, 12);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Packet + 16, sizeof(ULONG));
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00401b1c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Packet[8] |= 1;
        Status = MmoFixedApplet(Device, "PA_OTP", 0x18, 1, Packet, Packet + 16, 16);
    }
    MmoHalFree(Device, Packet);
    UNREFERENCED_PARAMETER(Input);
    return Status;
}

NTSTATUS
MmoCommand_0040622c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Size, Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 0);
    if (Size > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x10);
    Data = Size == 0 ? NULL : MmoHalAllocate(Device, Size);
    if (Packet == NULL || Size == 0 || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        RtlCopyMemory(Data, (UCHAR *)Input + 4, Size);
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 4, &Size, sizeof(Size));
            RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
            Status = MmoFixedApplet(Device, "PA_MIRLINK", 1, 0, Packet, Packet + 12, 12);
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00404184(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Size, Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 0);
    if (Size > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x10);
    Data = Size == 0 ? NULL : MmoHalAllocate(Device, Size);
    if (Packet == NULL || Size == 0 || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        RtlCopyMemory(Data, (UCHAR *)Input + 4, Size);
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 4, &Size, sizeof(Size));
            RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
            Status = MmoFixedApplet(Device, "PA_BIF", 1, 0, Packet, Packet + 12, 12);
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00404358(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG Size, Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 0);
    if (Size > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x10);
    Data = Size == 0 ? NULL : MmoHalAllocate(Device, Size);
    if (Packet == NULL || Size == 0 || Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        RtlCopyMemory(Data, (UCHAR *)Input + 4, Size);
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 4, &Size, sizeof(Size));
            RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
            Status = MmoFixedApplet(Device, "PA_CA", 2, 0, Packet, Packet + 12, 12);
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00404434(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x0c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedApplet(Device, "PA_CA", 0x12, 1, Packet, Packet + 4, 4);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Packet + 8, sizeof(ULONG));
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_004056a8(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x30);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 8);
        Status = MmoFixedApplet(Device, "PA_ESN", 0x21, 1, Packet, Packet + 12, 12);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, Packet + 16, 0x20);
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

/*++
Routine Description:
    Queries the secure firmware version with a 0xf0-byte shared allocation.
    The firmware-visible span begins at allocation+8 and is 0xe8 bytes; the
    recovered public result copies 0x94 bytes beginning at allocation+12.

Arguments:
    Device - device with initialized secure HAL and shared arena.
    Input, Request - unused by this command.
    Output - caller's version result buffer.

Return Value:
    Secure raw-command status or allocation/address failure.
--*/
NTSTATUS
MmoCommand_0040465c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    ULONG Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0xf0);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoFixedSharedPhysical(Device, Packet + 8, &Physical);
    if (NT_SUCCESS(Status))
    {
        Packet[8] = 1;
        Status = MmoFixedRaw(Device, 0xf0000033, Physical, 0, 0, 0, 0);
        if (NT_SUCCESS(Status))
        {
            Packet[0x9f] = 0;
            RtlCopyMemory(Output, Packet + 12, 0x94);
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

/*++
Routine Description:
    Reads secure memory using exactly two input ULONGs: offset at +0 and
    requested length at +4. The raw read writes into a separate shared buffer;
    successful output begins with the returned length followed by those bytes.

Arguments:
    Device - device with initialized secure HAL and shared arena.
    Input - two-word request header; no input payload follows it.
    Output - length-prefixed returned bytes.
    Request - unused by this command.

Return Value:
    Raw-read status, overflow, or allocation/address failure.
--*/
NTSTATUS
MmoCommand_004066ec(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data;
    ULONG FirstSize, SecondSize, Physical;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    FirstSize = MmoFixedReadUlong(Input, 0);
    SecondSize = MmoFixedReadUlong(Input, 4);
    if (SecondSize > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x14);
    Data = SecondSize == 0 ? NULL : MmoHalAllocate(Device, SecondSize);
    if (Packet == NULL || (SecondSize != 0 && Data == NULL))
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && SecondSize != 0)
    {
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Packet + 4, &FirstSize, sizeof(FirstSize));
            RtlCopyMemory(Packet + 8, &SecondSize, sizeof(SecondSize));
            RtlCopyMemory(Packet + 16, &Physical, sizeof(Physical));
            Status = MmoFixedRaw(Device, 0xf0000032, FirstSize, Physical, SecondSize, 0, 0);
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(Output, &SecondSize, sizeof(SecondSize));
                RtlCopyMemory((UCHAR *)Output + 4, Data, SecondSize);
            }
        }
    }
    else if (NT_SUCCESS(Status))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00411578(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data = NULL;
    ULONG Size, Physical = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 4);
    if (Size > MAXULONG - 11)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    if (Size != 0)
    {
        Data = MmoHalAllocate(Device, Size);
    }
    if (Size != 0 && Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        RtlCopyMemory(Data, (UCHAR *)Input + 8, Size);
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoRequestEnter_004111c0(Device);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 4);
        RtlCopyMemory(Packet + 12, &Size, sizeof(Size));
        RtlCopyMemory(Packet + 8, &Physical, sizeof(Physical));
        Status =
            MmoFixedRaw(Device, 0xf0000036, MmoFixedReadUlong(Packet, 4), Physical, Size, 0, 0);
        MmoRequestLeave_00411240(Device);
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00411678(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet, *Data = NULL;
    ULONG Size, Physical = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    Size = MmoFixedReadUlong(Input, 4);
    if (Size > MAXULONG - 7)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Packet = MmoHalAllocate(Device, 0x14);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    if (Size != 0)
    {
        Data = MmoHalAllocate(Device, Size);
    }
    if (Size != 0 && Data == NULL)
    {
        Status = STATUS_NO_MEMORY;
        goto Exit;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status) && Size != 0)
    {
        Status = MmoFixedSharedPhysical(Device, Data, &Physical);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 4);
        RtlCopyMemory(Packet + 8, &Size, sizeof(Size));
        RtlCopyMemory(Packet + 16, &Physical, sizeof(Physical));
        Status = MmoFixedRaw(Device, 0xf0000035, MmoFixedReadUlong(Input, 0), Physical, Size, 0, 0);
        if (NT_SUCCESS(Status))
        {
            RtlCopyMemory(Output, &Size, sizeof(Size));
            if (Size != 0)
            {
                RtlCopyMemory((UCHAR *)Output + 4, Data, Size);
            }
        }
    }
Exit:
    MmoHalFree(Device, Data);
    MmoHalFree(Device, Packet);
    return Status;
}

NTSTATUS
MmoCommand_00414474(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR *Packet;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Packet = MmoHalAllocate(Device, 0x68);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, Input, 0x60);
        Status = MmoFixedApplet(Device, "PA_SD", 1, 0, Packet, Packet + 0x64, 0x64);
    }
    MmoHalFree(Device, Packet);
    return Status;
}
