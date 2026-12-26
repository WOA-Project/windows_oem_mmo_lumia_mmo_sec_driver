#include "request_backends.h"
#include "hal.h"

/*
 * Variable secure-request backends. Each kind describes a recovered wire
 * descriptor and one or more shared data blocks; address words are 32-bit
 * physical values, not native pointers. Caller output lengths are checked
 * against both the request capacity and the allocated secure result block.
 */
typedef enum
{
    PvK,
    ServiceTag,
    ServiceTagExtended,
    Obc,
    Ssd,
    MirrorLink,
    UefiVar,
    CaFixed,
    CaVariable,
    Ased,
    Cryptx,
    Label,
    LabelExtended
} MMO_SECURE_KIND;

static ULONG
ReadWord(const UCHAR *Bytes,
         ULONG Offset)
{
    ULONG Value;
    RtlCopyMemory(&Value, Bytes + Offset, sizeof(Value));
    return Value;
}

static VOID
WriteWord(UCHAR *Bytes,
          ULONG Offset,
          ULONG Value)
{
    RtlCopyMemory(Bytes + Offset, &Value, sizeof(Value));
}

/*++
Routine Description:
    Builds and executes one recovered variable-request descriptor. Every
    ancillary buffer is shared-arena allocated and translated before its
    physical address is written; Cryptx serializes through the request lock.
    Returned lengths are bounded before data is copied to the public output,
    and all acquired buffers/locks are released through the common cleanup.

Arguments:
    Device - device with initialized HAL and request context.
    Input, Output - caller buffers in the recovered 32-bit request format.
    Kind - internal descriptor family selected by the address-anchored wrapper.

Return Value:
    Secure result status or request/allocation/address validation failure.
--*/
static NTSTATUS
RunSecure(WDFDEVICE Device,
          UCHAR *Input,
          UCHAR *Output,
          MMO_SECURE_KIND Kind)
{
    UCHAR *Blocks[3] = {NULL, NULL, NULL};
    ULONG Sizes[3] = {0, 0, 0}, Phys[3] = {0, 0, 0};
    ULONG Count = 0, PayloadBytes = 0, Capacity = 0, SourceOffset = 0;
    ULONG DescriptorSize = 0, ResultOffset = 0, ResultLengthOffset = 0;
    ULONG OutputBlock = 0, Command = 1, Argument = 0, Primary, ResultLength;
    ULONG Index;
    const char *Applet = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN HasLength = TRUE, Locked = FALSE;
    UCHAR *Wire;

    switch (Kind)
    {
    case PvK:
        DescriptorSize = 0x14;
        PayloadBytes = ReadWord(Input, 0);
        Capacity = PayloadBytes;
        SourceOffset = 4;
        ResultOffset = 12;
        HasLength = FALSE;
        Applet = "PA_PVK";
        Count = 2;
        break;
    case Ssd:
        DescriptorSize = 0x18;
        PayloadBytes = ReadWord(Input, 0);
        Capacity = PayloadBytes;
        SourceOffset = 4;
        ResultOffset = 12;
        ResultLengthOffset = 16;
        Applet = "PA_SSD";
        Count = 2;
        break;
    case UefiVar:
        DescriptorSize = 0x18;
        PayloadBytes = ReadWord(Input, 0);
        Capacity = ReadWord(Input, 4);
        SourceOffset = 8;
        ResultOffset = 12;
        ResultLengthOffset = 16;
        Applet = "PA_UEFIVAR";
        Count = 2;
        break;
    case Ased:
        DescriptorSize = 0x18;
        PayloadBytes = ReadWord(Input, 4);
        Capacity = ReadWord(Input, 8);
        SourceOffset = 12;
        ResultOffset = 12;
        ResultLengthOffset = 16;
        Command = ReadWord(Input, 0) & 0xff;
        Applet = "PA_ASED";
        Count = 2;
        break;
    case ServiceTag:
    case ServiceTagExtended:
        DescriptorSize = 0x40;
        PayloadBytes = ReadWord(Input, 0);
        Capacity = ReadWord(Input, 4);
        SourceOffset = Kind == ServiceTag ? 8 : 20;
        ResultOffset = 52;
        ResultLengthOffset = 56;
        Command = Kind == ServiceTag ? 2 : 3;
        Applet = "PA_SVCTAG2";
        Count = 3;
        break;
    case Obc:
        DescriptorSize = 0x1c;
        PayloadBytes = ReadWord(Input, 4);
        Capacity = ReadWord(Input, 8);
        SourceOffset = 12;
        ResultOffset = 16;
        ResultLengthOffset = 20;
        Argument = ReadWord(Input, 0);
        Applet = "PA_OBC";
        Count = 3;
        break;
    case MirrorLink:
        DescriptorSize = 0x78;
        PayloadBytes = ReadWord(Input, 0x5c);
        Capacity = ReadWord(Input, 0x60);
        SourceOffset = 0x64;
        ResultOffset = 0x6c;
        ResultLengthOffset = 0x70;
        Command = 2;
        Applet = "PA_MIRLINK";
        Count = 3;
        break;
    case CaFixed:
        DescriptorSize = 0x12c;
        PayloadBytes = ReadWord(Input, 0x118);
        SourceOffset = 0x11c;
        ResultOffset = 0x124;
        Applet = "PA_CA";
        Count = 2;
        HasLength = FALSE;
        break;
    case CaVariable:
        DescriptorSize = 0x2c;
        PayloadBytes = ReadWord(Input, 0x14);
        Capacity = ReadWord(Input, 0x10);
        SourceOffset = 0x18;
        ResultOffset = 0x20;
        ResultLengthOffset = 0x24;
        Command = 0x11;
        Argument = 1;
        Applet = "PA_CA";
        Count = 3;
        break;
    case Cryptx:
        DescriptorSize = 0x20;
        PayloadBytes = ReadWord(Input, 4);
        Capacity = ReadWord(Input, 8);
        SourceOffset = 12;
        ResultOffset = 0x14;
        ResultLengthOffset = 0x1c;
        Applet = "PA_CRYPTX";
        Count = 3;
        break;
    case Label:
        DescriptorSize = 0xc8;
        Capacity = ReadWord(Input, 0x9c);
        ResultOffset = 0xbc;
        ResultLengthOffset = 0xc4;
        Applet = "PA_LABEL2";
        Command = 10;
        Count = 2;
        break;
    case LabelExtended:
        DescriptorSize = 0xd0;
        PayloadBytes = ReadWord(Input, 0xb4);
        Capacity = ReadWord(Input, 0x9c);
        SourceOffset = 0xb8;
        ResultOffset = 0xc4;
        ResultLengthOffset = 0xcc;
        Applet = "PA_LABEL2";
        Command = 10;
        Count = 3;
        break;
    }

    Sizes[0] = DescriptorSize;
    if (Kind == Label)
    {
        Sizes[1] = Capacity;
    }
    else if (Kind == LabelExtended)
    {
        if (PayloadBytes > MAXULONG - 0x27U)
        {
            return STATUS_INTEGER_OVERFLOW;
        }
        Sizes[1] = ((PayloadBytes + 0x0bU) & ~3U) + 0x1cU;
        Sizes[2] = Capacity;
    }
    else
    {
        Sizes[1] = PayloadBytes;
        if (Count == 3)
        {
            Sizes[2] = Capacity;
        }
    }

    for (Index = 0; Index < Count; ++Index)
    {
        Blocks[Index] = MmoHalAllocate(Device, Sizes[Index]);
    }
    for (Index = 0; Index < Count; ++Index)
    {
        Status = MmoHalCheckAllocation(Device, Blocks[Index]);
        if (!NT_SUCCESS(Status))
        {
            goto cleanup;
        }
    }

    Wire = Blocks[0];
    if (Kind == Obc && Argument > 7)
    {
        Status = STATUS_NOT_SUPPORTED;
        goto cleanup;
    }

    if (Kind == Cryptx)
    {
        Status = MmoRequestEnter_004111c0(Device);
        if (!NT_SUCCESS(Status))
        {
            goto cleanup;
        }
        Locked = TRUE;
    }

    if (Kind == ServiceTag || Kind == ServiceTagExtended)
    {
        ULONG IdentityLength;
        Status = MmoRequestIdentity_00408cf8(Wire + 24, &IdentityLength);
        if (!NT_SUCCESS(Status))
        {
            goto cleanup;
        }
        WriteWord(Wire, 20, IdentityLength);
    }

    for (Index = 1; Index < Count; ++Index)
    {
        Status = MmoHalPhysical32(Blocks[Index], &Phys[Index]);
        if (!NT_SUCCESS(Status))
        {
            goto cleanup;
        }
    }

    if (Kind != Label && Kind != LabelExtended)
    {
        RtlCopyMemory(Blocks[1], Input + SourceOffset, PayloadBytes);
    }

    switch (Kind)
    {
    case PvK:
    case Ssd:
    case UefiVar:
    case Ased:
        WriteWord(Wire, 4, PayloadBytes);
        WriteWord(Wire, 8, Phys[1]);
        WriteWord(Wire, Kind == PvK ? 16 : 20, Phys[1]);
        OutputBlock = 1;
        break;
    case ServiceTag:
    case ServiceTagExtended:
        WriteWord(Wire, 4, 0);
        WriteWord(Wire, 8, PayloadBytes);
        WriteWord(Wire, 12, Phys[1]);
        WriteWord(Wire, 16, Capacity);
        if (Kind == ServiceTagExtended)
        {
            RtlCopyMemory(Wire + 40, Input + 8, 12);
        }
        else
        {
            RtlZeroMemory(Wire + 40, 12);
        }
        WriteWord(Wire, 60, Phys[2]);
        OutputBlock = 2;
        break;
    case Obc:
        WriteWord(Wire, 4, PayloadBytes);
        WriteWord(Wire, 8, Phys[1]);
        WriteWord(Wire, 12, Capacity);
        WriteWord(Wire, 24, Phys[2]);
        OutputBlock = 2;
        break;
    case MirrorLink:
        WriteWord(Wire, 4, PayloadBytes);
        WriteWord(Wire, 8, Phys[1]);
        RtlCopyMemory(Wire + 12, Input, 4);
        WriteWord(Wire, 16, Capacity);
        RtlCopyMemory(Wire + 20, Input + 4, 0x58);
        WriteWord(Wire, 0x74, Phys[2]);
        OutputBlock = 2;
        break;
    case CaFixed:
        RtlCopyMemory(Wire + 4, Input, 0x118);
        WriteWord(Wire, 0x11c, PayloadBytes);
        WriteWord(Wire, 0x120, Phys[1]);
        break;
    case CaVariable:
        RtlCopyMemory(Wire + 4, Input, 0x14);
        WriteWord(Wire, 0x18, PayloadBytes);
        WriteWord(Wire, 0x1c, Phys[1]);
        WriteWord(Wire, 0x28, Phys[2]);
        OutputBlock = 2;
        break;
    case Cryptx:
        WriteWord(Wire, 4, Phys[1]);
        WriteWord(Wire, 8, PayloadBytes);
        WriteWord(Wire, 12, Capacity);
        Wire[16] = ReadWord(Input, 0) == 0 ? 8 : 0;
        WriteWord(Wire, 24, Phys[2]);
        OutputBlock = 2;
        break;
    case Label:
    case LabelExtended:
        Wire[3] = Kind == LabelExtended ? 1 : 0;
        RtlCopyMemory(Wire + 4, Input + 0x11, 0x88);
        RtlCopyMemory(Wire + 0x8c, Input + 1, 0x10);
        RtlZeroMemory(Wire + 0xb0, 8);
        Wire[0xb8] = Input[0];
        if (Kind == Label)
        {
            WriteWord(Wire, 0xc0, Phys[1]);
            OutputBlock = 1;
        }
        else
        {
            WriteWord(Blocks[1], 0, 2);
            WriteWord(Blocks[1], 4, 0x14);
            RtlCopyMemory(Blocks[1] + 8, Input + 0xa0, 0x14);
            WriteWord(Blocks[1], 0x1c, 1);
            WriteWord(Blocks[1], 0x20, PayloadBytes);
            RtlCopyMemory(Blocks[1] + 0x24, Input + SourceOffset, PayloadBytes);
            WriteWord(Wire, 0xbc, Sizes[1]);
            WriteWord(Wire, 0xc0, Phys[1]);
            WriteWord(Wire, 0xc8, Phys[2]);
            OutputBlock = 2;
        }
        break;
    }

    Primary = MmoHalInvoke(Device, Applet, Command, Argument, Wire, Wire + ResultOffset);
    Status = MmoHalComplete(Primary, ReadWord(Wire, ResultOffset));
    if (Locked)
    {
        MmoRequestLeave_00411240(Device);
        Locked = FALSE;
    }
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }

    if (Kind == CaFixed)
    {
        WriteWord(Output, 0, ReadWord(Wire, 0x128));
    }
    else if (Kind == PvK)
    {
        RtlCopyMemory(Output, Blocks[1], PayloadBytes);
    }
    else if (HasLength)
    {
        ResultLength = ReadWord(Wire, ResultLengthOffset);
        if (ResultLength > Capacity || ResultLength > Sizes[OutputBlock])
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            goto cleanup;
        }
        WriteWord(Output, 0, ResultLength);
        if (Kind != Ased || ReadWord(Wire, 20) != 0)
        {
            RtlCopyMemory(Output + 4, Blocks[OutputBlock], ResultLength);
        }
    }

cleanup:
    if (Locked)
    {
        MmoRequestLeave_00411240(Device);
    }
    for (Index = 0; Index < Count; ++Index)
    {
        MmoHalFree(Device, Blocks[Index]);
    }
    return Status;
}

#define BACKEND(Address, Kind)                                                                     \
    NTSTATUS MmoRequestBackend_##Address(WDFDEVICE Device, PVOID Input, PVOID Output)              \
    {                                                                                              \
        return RunSecure(Device, (UCHAR *)Input, (UCHAR *)Output, Kind);                           \
    }
BACKEND(00405ff0,
        PvK)
BACKEND(00408a84,
        ServiceTag)
BACKEND(00408bbc,
        ServiceTagExtended)
BACKEND(0040645c,
        Obc)
BACKEND(0041366c,
        Ssd)
BACKEND(00406308,
        MirrorLink)
BACKEND(0040926c,
        UefiVar)
BACKEND(00404260,
        CaFixed)
BACKEND(004044d0,
        CaVariable)
BACKEND(0040e2b0,
        Ased)
BACKEND(0040e3b0,
        Cryptx)
BACKEND(00408e78,
        Label)
BACKEND(00408f84,
        LabelExtended)
#undef BACKEND

/* 0x004040e0: report whether the SCM handshake has completed. */
NTSTATUS
MmoRequestBackend_004040e0(WDFDEVICE Device,
                           UCHAR *Value)
{
    *Value = (UCHAR)MmoHalGetContext(Device)->HandshakeComplete;
    return STATUS_SUCCESS;
}
