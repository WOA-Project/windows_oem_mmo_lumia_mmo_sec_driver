#include "hal.h"
#include "recovered.h"
#include "runtime.h"
#include "transport.h"
#include <string.h>

#define MMO_HAL_SCM_REQUEST_BYTES 0x30u
#define MMO_HAL_SCM_OUTPUT_OFFSET 0x30u
#define MMO_HAL_SCM_OUTPUT_DESCRIPTOR_BYTES 0x10u
#define MMO_HAL_SCM_COMMAND_WORDS_OFFSET 0x40u
#define MMO_HAL_SCM_RESPONSE_WORD_OFFSET 0x48u
#define MMO_HAL_SCM_TRANSFER_BYTES 0x50u
#define MMO_HAL_SCM_COMMAND_BYTES 8u
#define MMO_HAL_SCM_RESULT_BYTES 4u
#define MMO_HAL_SCM_RESERVED_WORD_COUNT 4u
#define MMO_HAL_SECURE_DESCRIPTOR_OFFSET 0x1000u
#define MMO_HAL_COMMAND_MINIMUM_INPUT_BYTES 3u
#define MMO_HAL_RAW_VALUE_REQUEST_BYTES 12u
#define MMO_HAL_RAW_VALUE_DATA_WORD 2u
#define MMO_HAL_RAW_VALUE_SECONDARY_RESULT 1u
/* Fallback result and no-mapping sentinel from the recovered HAL paths. */
#define MMO_HAL_FAILURE_RESULT 2u
#define MMO_HAL_NO_MAPPING_RESULT 0xfffffffbu

/* Raw operation IDs retain their recovered values; fixed actions are address-anchored. */
#define MMO_RAW_OPERATION_FIXED_VALUE_004074E0 0xf0000018u
#define MMO_RAW_OPERATION_FIXED_VALUE_00407588 0xf000001du
#define MMO_RAW_OPERATION_FIXED_VALUE_00407630 0xf000002cu
#define MMO_HAL_APPLET_INVOKE_OPERATION 0xf0000012u
#define MMO_HAL_SCM_HANDSHAKE_OPERATION 0xf0000030u
#define MMO_HAL_SCM_HANDSHAKE_RESULT 0x23u /* Recovered positive handshake marker. */

enum
{
    MMO_SECURE_DESCRIPTOR_OPERATION_WORD = 0,
    MMO_SECURE_DESCRIPTOR_RESERVED_WORD = 1,
    MMO_SECURE_DESCRIPTOR_FIRST_ARGUMENT_WORD = 2,
    MMO_SECURE_DESCRIPTOR_SECOND_ARGUMENT_WORD = 3,
    MMO_SECURE_DESCRIPTOR_THIRD_ARGUMENT_WORD = 4,
    MMO_SECURE_DESCRIPTOR_FOURTH_ARGUMENT_WORD = 5,
    MMO_SECURE_DESCRIPTOR_FIFTH_ARGUMENT_WORD = 6
};

/*
 * Secure HAL bridge.
 *
 * The shared descriptor and secure command arguments retain 32-bit physical
 * address fields. The SCM transport envelope below instead carries native
 * virtual addresses in 64-bit fields; these address domains must not be mixed.
 */
typedef struct _MMO_SCM_WIRE_REQUEST
{
    ULONG Reserved[MMO_HAL_SCM_RESERVED_WORD_COUNT];
    ULONGLONG InputAddress;
    ULONGLONG InputBytes;
    ULONGLONG OutputAddress;
    ULONGLONG OutputBytes;
} MMO_SCM_WIRE_REQUEST;

typedef char
    MmoScmWireRequestMustBe48Bytes[sizeof(MMO_SCM_WIRE_REQUEST) == MMO_HAL_SCM_REQUEST_BYTES ? 1
                                                                                             : -1];

/* Allocates per-device HAL state; repeated context allocation is left intact. */
NTSTATUS
MmoHalInitialize(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_HAL_CONTEXT *Context;
    NTSTATUS Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_HAL_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    Context->Device = Device;
    Context->Mapping = NULL;
    RtlZeroMemory(&Context->Arena, sizeof(Context->Arena));
    KeInitializeMutex(&Context->AllocationMutex, 0);
    KeInitializeMutex(&Context->CommandMutex, 0);
    Context->HandshakeComplete = FALSE;
    Context->State = 0;
    Context->Enabled = FALSE;
    return Status;
}

/* Bind the contiguous arena backing to the HAL once; later attaches are rejected. */
NTSTATUS
MmoHalAttachSharedMemory(WDFDEVICE Device,
                         PVOID Backing,
                         ULONG Bytes)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    MMO_SHARED_ARENA_STATUS Result;

    if (Context->Mapping != NULL)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    Result = MmoSharedArenaInitialize(&Context->Arena, Backing, Bytes);
    if (Result != MmoSharedArenaSuccess)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: invalid shared-memory mapping (%u)\n", Result);
        return STATUS_INVALID_PARAMETER;
    }
    Context->Mapping = Backing;
    return STATUS_SUCCESS;
}

/* 0x00403904 wrapper: arena allocation serialized by the allocation mutex. */
PVOID
MmoHalAllocate(WDFDEVICE Device,
               ULONG Bytes)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    MMO_SHARED_ARENA_STATUS Result;
    PVOID Allocation = NULL;

    if (Context->Mapping == NULL)
    {
        return NULL;
    }
    KeWaitForSingleObject(&Context->AllocationMutex, Executive, KernelMode, FALSE, NULL);
    Result = MmoSharedArenaAllocate_00403904(&Context->Arena, Bytes, &Allocation);
    KeReleaseMutex(&Context->AllocationMutex, FALSE);
    if (Result != MmoSharedArenaSuccess)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: shared allocation of %lu bytes failed (%u)\n", Bytes, Result);
    }
    return Allocation;
}

/* 0x004039d4 wrapper: return a chunk to the arena (NULL is ignored). */
VOID
MmoHalFree(WDFDEVICE Device,
           PVOID Allocation)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    MMO_SHARED_ARENA_STATUS Result;

    if (Allocation == NULL)
    {
        return;
    }
    KeWaitForSingleObject(&Context->AllocationMutex, Executive, KernelMode, FALSE, NULL);
    Result = MmoSharedArenaFree_004039d4(&Context->Arena, Allocation);
    KeReleaseMutex(&Context->AllocationMutex, FALSE);
    if (Result != MmoSharedArenaSuccess)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "mmo_sec: invalid shared free (%u)\n",
                   Result);
    }
}

/* 0x00403f10: allocation must be non-NULL and inside the arena payload range. */
NTSTATUS
MmoHalCheckAllocation(WDFDEVICE Device,
                      PVOID Allocation)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    ULONG_PTR Base = (ULONG_PTR)Context->Mapping;
    ULONG_PTR Address = (ULONG_PTR)Allocation;

    if (Allocation == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    if (Context->Mapping != NULL && Address >= Base &&
        Address - Base >= MMO_SHARED_ARENA_FIRST_PAYLOAD_OFFSET &&
        Address - Base < MMO_SHARED_ARENA_BACKING_SIZE)
    {
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_ADDRESS;
}

/*++
Routine Description:
    Translates a native virtual address and verifies that the result fits the
    recovered secure descriptor's 32-bit physical-address field. NULL maps to
    zero for optional buffers.

Arguments:
    Address - native virtual address to translate.
    PhysicalAddress - receives the 32-bit physical value.

Return Value:
    STATUS_SUCCESS or STATUS_CONFLICTING_ADDRESSES when the address exceeds
    MAXULONG.
--*/
NTSTATUS
MmoHalPhysical32(PVOID Address,
                 PULONG PhysicalAddress)
{
    PHYSICAL_ADDRESS Physical;

    *PhysicalAddress = 0;
    if (Address == NULL)
    {
        return STATUS_SUCCESS;
    }
    Physical = MmGetPhysicalAddress(Address);
    if ((ULONGLONG)Physical.QuadPart > MAXULONG)
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: physical address exceeds secure 32-bit wire format\n");
        return STATUS_CONFLICTING_ADDRESSES;
    }
    *PhysicalAddress = (ULONG)Physical.QuadPart;
    return STATUS_SUCCESS;
}

static ULONG
MmoHalSendScm(WDFDEVICE Device,
              MMO_HAL_CONTEXT *Context,
              ULONG Command,
              ULONG Argument)
{
    UCHAR *Mapping = (UCHAR *)Context->Mapping;
    MMO_SCM_WIRE_REQUEST *Packet = (MMO_SCM_WIRE_REQUEST *)Mapping;
    ULONG *CommandWords = (ULONG *)(Mapping + MMO_HAL_SCM_COMMAND_WORDS_OFFSET);
    ULONG *Response = (ULONG *)(Mapping + MMO_HAL_SCM_RESPONSE_WORD_OFFSET);
    WDF_MEMORY_DESCRIPTOR Input, Output;
    ULONG Result = MMO_HAL_FAILURE_RESULT;
    NTSTATUS Status;

    RtlZeroMemory(Packet->Reserved, sizeof(Packet->Reserved));
    /*
     * This 0x30-byte SCM envelope holds 64-bit native virtual addresses to the
     * command and response words; the secure descriptor is a separate 32-bit
     * physical-address structure at mapping+0x1000.
     */
    Packet->InputAddress = (ULONGLONG)(ULONG_PTR)CommandWords;
    Packet->InputBytes = MMO_HAL_SCM_COMMAND_BYTES;
    Packet->OutputAddress = (ULONGLONG)(ULONG_PTR)Response;
    Packet->OutputBytes = MMO_HAL_SCM_RESULT_BYTES;

    CommandWords[0] = Command;
    CommandWords[1] = Argument;
    *Response = 0xbbbbbbbb;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Input, Packet, MMO_HAL_SCM_REQUEST_BYTES);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Output, Mapping + MMO_HAL_SCM_OUTPUT_OFFSET,
                                      MMO_HAL_SCM_OUTPUT_DESCRIPTOR_BYTES);
    Status = MmoScmSendIoctl_00415108(Device, &Input, &Output);
    if (NT_SUCCESS(Status))
    {
        Result = *Response;
    }
    RtlZeroMemory(Mapping, MMO_HAL_SCM_TRANSFER_BYTES);
    return Result;
}

static ULONG
MmoHalExecute(WDFDEVICE Device,
              MMO_HAL_CONTEXT *Context)
{
    ULONG *Descriptor = (ULONG *)((UCHAR *)Context->Mapping + MMO_HAL_SECURE_DESCRIPTOR_OFFSET);
    ULONG Physical;

    if (!NT_SUCCESS(
            MmoHalPhysical32(Descriptor + MMO_SECURE_DESCRIPTOR_FIRST_ARGUMENT_WORD, &Physical)))
    {
        return MMO_HAL_FAILURE_RESULT;
    }
    if (!Context->HandshakeComplete)
    {
        if (MmoHalSendScm(Device, Context, MMO_HAL_SCM_HANDSHAKE_OPERATION, 0) !=
            MMO_HAL_SCM_HANDSHAKE_RESULT)
        {
            return MMO_HAL_FAILURE_RESULT;
        }
        Context->HandshakeComplete = TRUE;
    }
    return MmoHalSendScm(Device, Context, Descriptor[MMO_SECURE_DESCRIPTOR_OPERATION_WORD],
                         Physical);
}

/*++
Routine Description:
    Serializes a raw secure operation and fills the seven-ULONG descriptor at
    mapping+0x1000 with the operation, reserved word, and five arguments.

Arguments:
    Device - device with attached shared backing.
    Operation - raw secure operation code.
    First through Fifth - recovered 32-bit raw arguments.

Return Value:
    Primary secure result, or the recovered no-mapping value.
--*/
ULONG
MmoHalInvokeRaw(WDFDEVICE Device,
                ULONG Operation,
                ULONG First,
                ULONG Second,
                ULONG Third,
                ULONG Fourth,
                ULONG Fifth)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    ULONG *Descriptor;
    ULONG Result;

    if (Context->Mapping == NULL)
    {
        return MMO_HAL_NO_MAPPING_RESULT;
    }
    KeWaitForSingleObject(&Context->CommandMutex, Executive, KernelMode, FALSE, NULL);
    /* Descriptor layout is seven ULONGs: operation, reserved, then five args. */
    Descriptor = (ULONG *)((UCHAR *)Context->Mapping + MMO_HAL_SECURE_DESCRIPTOR_OFFSET);
    Descriptor[MMO_SECURE_DESCRIPTOR_OPERATION_WORD] = Operation;
    Descriptor[MMO_SECURE_DESCRIPTOR_RESERVED_WORD] = 0;
    Descriptor[MMO_SECURE_DESCRIPTOR_FIRST_ARGUMENT_WORD] = First;
    Descriptor[MMO_SECURE_DESCRIPTOR_SECOND_ARGUMENT_WORD] = Second;
    Descriptor[MMO_SECURE_DESCRIPTOR_THIRD_ARGUMENT_WORD] = Third;
    Descriptor[MMO_SECURE_DESCRIPTOR_FOURTH_ARGUMENT_WORD] = Fourth;
    Descriptor[MMO_SECURE_DESCRIPTOR_FIFTH_ARGUMENT_WORD] = Fifth;

    Result = MmoHalExecute(Device, Context);
    KeReleaseMutex(&Context->CommandMutex, FALSE);
    return Result;
}

/*++
Routine Description:
    Resolves an applet name and invokes operation 0xf0000012. The command byte
    is written at input+2; input/output addresses passed to the secure
    descriptor are translated 32-bit physical values.

Arguments:
    Device - device with initialized HAL and shared arena.
    AppletName - case-sensitive recovered applet name (PA_LABEL2 has ID 1).
    Command, Argument - applet command and final raw argument.
    Input, Output - shared input and optional output buffers.

Return Value:
    Secure primary result, or the recovered invalid-buffer/name result.
--*/
ULONG
MmoHalInvoke(WDFDEVICE Device,
             const char *AppletName,
             ULONG Command,
             ULONG Argument,
             PVOID Input,
             PVOID Output)
{
    MMO_HAL_CONTEXT *Context = MmoHalGetContext(Device);
    ULONG AppletId, InputPhysical, OutputPhysical;

    if (Context->Mapping == NULL)
    {
        return MMO_HAL_NO_MAPPING_RESULT;
    }
    AppletId = strcmp(AppletName, "PA_LABEL2") == 0 ? 1 : MmoLookupApplet(AppletName);
    if (AppletId == 0)
    {
        return MAXULONG;
    }

    if (!NT_SUCCESS(MmoHalCheckAllocation(Device, Input)) ||
        (ULONG_PTR)Input - (ULONG_PTR)Context->Mapping >
            MMO_SHARED_ARENA_BACKING_SIZE - MMO_HAL_COMMAND_MINIMUM_INPUT_BYTES ||
        !NT_SUCCESS(MmoHalPhysical32(Input, &InputPhysical)) ||
        !NT_SUCCESS(MmoHalPhysical32(Output, &OutputPhysical)))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: invalid secure-command buffers\n");
        return MAXULONG;
    }

    /* The invocation command byte occupies input+2; raw argument five is separate. */
    ((UCHAR *)Input)[2] = (UCHAR)Command;
    return MmoHalInvokeRaw(Device, MMO_HAL_APPLET_INVOKE_OPERATION, AppletId, 0, InputPhysical,
                           OutputPhysical, Argument);
}

/*++
Routine Description:
    Stores both secure result words in global state and translates the first
    failing word to the recovered NTSTATUS mapping.

Arguments:
    Primary, Secondary - raw secure result words.

Return Value:
    Translated NTSTATUS; both original words remain available to query.
--*/
NTSTATUS
MmoHalComplete(ULONG Primary,
               ULONG Secondary)
{
    uint32_t First, Second;
    NTSTATUS Status = (NTSTATUS)MmoRecordResults(&First, &Second, Primary, Secondary);

    MmoGlobalState.PrimaryResult = First;
    MmoGlobalState.SecondaryResult = Second;
    return Status;
}

/*++
Routine Description:
    Allocates the recovered 12-byte packet. Its third ULONG is translated and
    passed to the raw action; the returned word is copied out before the shared
    allocation is released. The fixed-value action supplies secondary secure
    result 1.

Arguments:
    Device - device with an attached shared arena.
    Operation - raw operation ID from the address-anchored wrapper.
    Value - receives the returned third-ULONG value on success.

Return Value:
    Allocation, address-translation, or translated secure result status.
--*/
static NTSTATUS
MmoHalReadRawValue(WDFDEVICE Device,
                   ULONG Operation,
                   PULONG Value)
{
    ULONG *Request = (ULONG *)MmoHalAllocate(Device, MMO_HAL_RAW_VALUE_REQUEST_BYTES);
    ULONG Physical, Primary;
    NTSTATUS Status = MmoHalCheckAllocation(Device, Request);

    if (NT_SUCCESS(Status))
    {
        Status = MmoHalPhysical32(Request + MMO_HAL_RAW_VALUE_DATA_WORD, &Physical);
        if (NT_SUCCESS(Status))
        {
            Primary = MmoHalInvokeRaw(Device, Operation, Physical, 0, 0, 0, 0);
            Status = MmoHalComplete(Primary, MMO_HAL_RAW_VALUE_SECONDARY_RESULT);
            if (NT_SUCCESS(Status))
            {
                *Value = Request[MMO_HAL_RAW_VALUE_DATA_WORD];
            }
        }
    }

    MmoHalFree(Device, Request);
    return Status;
}

/* 0x004074e0/0x00407588/0x00407630: one-word raw secure reads by operation. */
NTSTATUS
MmoFixedValueAction_004074e0(WDFDEVICE Device,
                             PULONG Value)
{
    return MmoHalReadRawValue(Device, MMO_RAW_OPERATION_FIXED_VALUE_004074E0, Value);
}

NTSTATUS
MmoFixedValueAction_00407588(WDFDEVICE Device,
                             PULONG Value)
{
    return MmoHalReadRawValue(Device, MMO_RAW_OPERATION_FIXED_VALUE_00407588, Value);
}

NTSTATUS
MmoFixedValueAction_00407630(WDFDEVICE Device,
                             PULONG Value)
{
    return MmoHalReadRawValue(Device, MMO_RAW_OPERATION_FIXED_VALUE_00407630, Value);
}
