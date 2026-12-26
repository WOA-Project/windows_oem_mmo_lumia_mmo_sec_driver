#include "selftest.h"
#include "memory_backend.h"
#include "startup.h"

/*
 * Recovered two-mode selftest dispatcher. Mode 0 reruns ordered initialization;
 * mode 1 builds the exact public simlock input/output extents and marker bytes.
 */
NTSTATUS
MmoFixedSimlock_004080b4(WDFDEVICE Device,
                         PVOID Input,
                         PVOID Output);

/* 0x0041205c: allocate the selftest context and clear both flag groups. */
NTSTATUS
MmoInitializeSelftest_0041205c(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SELFTEST_CONTEXT *Context;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SELFTEST_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_EXISTS)
    {
        Context->Flags[0] = 0;
        Context->Flags[1] = 0;
    }
    return Status;
}

/* 0x00412214: OR flags into group 0 (initialization) or 1 (simlock). */
VOID
MmoSetSelftestFlags_00412214(WDFDEVICE Device,
                             ULONG Group,
                             ULONG Flags)
{
    MMO_SELFTEST_CONTEXT *Context = MmoGetSelftestContext(Device);
    if (Group < RTL_NUMBER_OF(Context->Flags))
    {
        Context->Flags[Group] |= Flags;
    }
}

/* Fixed-command alias of the 0x00405e40 initialization sequence. */
VOID
MmoFixedSelftestInitialize_00405e40(WDFDEVICE Device)
{
    MmoCompleteInitialization_00405e40(Device);
}

/*++
Routine Description:
    Mode 0 reruns initialization; mode 1 runs the recovered simlock selftest
    using 0x1204-byte input and 0x1158-byte output buffers below the 4-GiB
    physical-address ceiling.

Arguments:
    Device - device whose initialization or simlock path is exercised.
    Mode - recovered selftest mode; other values perform no operation.

Return Value:
    None; results are recorded in the per-device flag groups.
--*/
VOID
MmoFixedSelftestRun_00412258(WDFDEVICE Device,
                             ULONG Mode)
{
    MMO_SELFTEST_CONTEXT *Context = MmoGetSelftestContext(Device);
    UCHAR *Input;
    PVOID Output;
    NTSTATUS Status;
    if (Mode == 0)
    {
        Context->Flags[0] = 0;
        MmoCompleteInitialization_00405e40(Device);
    }
    else if (Mode == 1)
    {
        /* These are public buffer extents; the backend builds its own packet. */
        Context->Flags[1] = 0;
        Input = (UCHAR *)MmoAllocateContiguous32(0x1204);
        Output = MmoAllocateContiguous32(0x1158);
        if (Input != NULL && Output != NULL)
        {
            RtlZeroMemory(Input, 0x1204);
            RtlZeroMemory(Output, 0x1158);
            Input[0] = 8;
            RtlFillMemory(Input + 0x17, 9, 0xff);
            RtlFillMemory(Input + 0x21, 0x19, 0xff);
            RtlFillMemory(Input + 0x3b, 0x10, 0xff);
            Status = MmoFixedSimlock_004080b4(Device, Input, Output);
            if (!NT_SUCCESS(Status))
            {
                DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                           "mmo_sec: simlock selftest failed: %08lx\n", Status);
            }
        }
        else
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "mmo_sec: selftest contiguous allocation failed\n");
        }
        if (Input != NULL)
        {
            MmFreeContiguousMemory(Input);
        }
        if (Output != NULL)
        {
            MmFreeContiguousMemory(Output);
        }
    }
}
