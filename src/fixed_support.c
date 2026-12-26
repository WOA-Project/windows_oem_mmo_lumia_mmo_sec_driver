#include "commands.h"
#include "fixed_backends.h"
#include "request_backends.h"
#include "simlock_power.h"
#include "startup.h"

/*
 * Initializes native projections for fixed-command backends and supplies
 * address-anchored adapters. Context field layouts are inferred from binary
 * offsets/call sites; no private PDB declarations were recovered.
 */
#define MMO_INITIALIZE_CONTEXT(Device, ContextType, Context)                                       \
    do                                                                                             \
    {                                                                                              \
        WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, ContextType);                         \
        Status = WdfObjectAllocateContext((Device), &Attributes, (PVOID *)&(Context));             \
    } while (0)

NTSTATUS
MmoBackendInitialize_004142f8(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SD_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_SD_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Device = Device;
    return Status;
}

NTSTATUS
MmoBackendInitialize_00415294(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SWD_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_SWD_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Device = Device;
    return Status;
}

NTSTATUS
MmoBackendInitialize_00410d54(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_MEMORY_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_MEMORY_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    RtlZeroMemory(Context, sizeof(*Context));
    return Status;
}

NTSTATUS
MmoBackendInitialize_0041243c(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SIMLOCK_DATA_CONTEXT *Context;
    NTSTATUS Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SIMLOCK_DATA_CONTEXT);
#ifndef MMO_TEST_TYPED_CONTEXTS
    Attributes.EvtCleanupCallback = MmoSimlockDataCleanup;
#endif
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    RtlZeroMemory(Context, sizeof(*Context));
    return Status;
}

NTSTATUS
MmoBackendInitialize_00411af8(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_FEATURES_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_FEATURES_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    Context->State = 2;
    return Status;
}

NTSTATUS
MmoBackendInitialize_0040eea4(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_FILE_SERVICES_CONTEXT *Context;
    NTSTATUS Status, FirstStatus;

    MMO_INITIALIZE_CONTEXT(Device, MMO_FILE_SERVICES_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }

    RtlZeroMemory(Context, sizeof(*Context));
    FirstStatus = MmoFixedFileServiceInstall_0040f134(
        (WCHAR *)(Context->Bytes + MMO_FILE_SERVICES_DPP_PATH), Context, L"\\DosDevices\\C:\\DPP",
        L"DPP");
    if (NT_SUCCESS(FirstStatus))
    {
        Context->Bytes[MMO_FILE_SERVICES_DPP_READY] = 1;
    }

    /* Only the EFIESP install status is returned, as in the original. */
    Status = MmoFixedFileServiceInstall_0040f134(
        (WCHAR *)(Context->Bytes + MMO_FILE_SERVICES_EFIESP_PATH), Context,
        L"\\DosDevices\\C:\\EFIESP", L"EFIESP");
    if (NT_SUCCESS(Status))
    {
        Context->Bytes[MMO_FILE_SERVICES_EFIESP_READY] = 1;
    }
    return Status;
}

NTSTATUS
MmoBackendInitialize_0040e508(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_DPP_CONTEXT *Context;
    MMO_FILE_SERVICES_CONTEXT *Files;
    NTSTATUS Status;

    Files = MmoGetFileServicesContext(Device);
    if (Files == NULL || Files->Bytes[MMO_FILE_SERVICES_DPP_READY] == 0)
    {
        return (NTSTATUS)0xc0000225;
    }
    MMO_INITIALIZE_CONTEXT(Device, MMO_DPP_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    Context->FileServices = Files;
    return Status;
}

NTSTATUS
MmoBackendInitialize_00412a8c(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SIMLOCK_TUC_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_SIMLOCK_TUC_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Device = Device;
    return Status;
}

NTSTATUS
MmoBackendInitializeDiag_00405c04(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_DIAGNOSTIC_CONTEXT *Context;
    NTSTATUS Status;

    MMO_INITIALIZE_CONTEXT(Device, MMO_DIAGNOSTIC_CONTEXT, Context);
    if (!NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_EXISTS)
    {
        return Status;
    }
    Context->Device = Device;
    Context->Target = NULL;
    return Status;
}

NTSTATUS
MmoBackendSetProtocol_00411b94(WDFDEVICE Device,
                               ULONG Protocol)
{
    MmoGetFeaturesContext(Device)->State = Protocol;
    return STATUS_SUCCESS;
}

#undef MMO_INITIALIZE_CONTEXT

static NTSTATUS
MmoFixedRunSwdStartup(WDFDEVICE Device)
{
    return MmoFixedSwdStartup_00406f50(Device);
}

static NTSTATUS
MmoFixedRunEsnStartup(WDFDEVICE Device)
{
    MMO_SHARED_MEMORY_CONTEXT *Shared = MmoGetSharedMemoryContext(Device);
    WCHAR Path[0x104];
    UCHAR *Packet;
    ULONG Physical, Primary, Secondary, EsnBytes = 0;
    NTSTATUS Status;
    PVOID EsnPage = Shared->PageViews[2];

    if (EsnPage == NULL)
    {
        return (NTSTATUS)0xc0000225;
    }
    Status = MmoFixedEsnPrepare_0040f038(Device, Path, sizeof(Path), L"\\MMO\\certs\\npc");
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedEsnEnvironment_0040f6f4(Path, Path, EsnPage, 0x1000, &EsnBytes);
    }
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoHalPhysical32(EsnPage, &Physical);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Packet = MmoHalAllocate(Device, 0x0c);
    if (Packet == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = MmoHalCheckAllocation(Device, Packet);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Packet + 4, &Physical, sizeof(Physical));
        Primary = MmoHalInvoke(Device, "PA_ESN", 0x11, 0, Packet, Packet + 8);
        RtlCopyMemory(&Secondary, Packet + 8, sizeof(Secondary));
        Status = MmoHalComplete(Primary, Secondary);
        if (NT_SUCCESS(Status))
        {
            MmoSetSelftestFlags_00412214(Device, 0, 4);
        }
    }
    MmoHalFree(Device, Packet);
    return Status;
}

VOID
MmoBackendStartup_00406f50(WDFDEVICE Device)
{
    (void)MmoFixedRunSwdStartup(Device);
}

VOID
MmoBackendStartup_00405554(WDFDEVICE Device)
{
    (void)MmoFixedRunEsnStartup(Device);
}

NTSTATUS
MmoCommand_00415330(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SWD_CONTEXT *Context = MmoGetSwdContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    if (Context->TimerActive == 0)
    {
        Status = MmoFixedSwdProbe_004156d0(Context);
        if (NT_SUCCESS(Status))
        {
            Status = MmoFixedSwdStart_004155ec(Context);
            if (NT_SUCCESS(Status))
            {
                Context->Ready = 1;
            }
        }
    }
    return Status;
}

NTSTATUS
MmoCommand_00406dd0(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UCHAR Result[12] = {0};
    UCHAR Enabled;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    Status = MmoCommand_00411cb8(Device, NULL, Result, NULL);
    if (NT_SUCCESS(Status))
    {
        /* 0x00406dd0 tests bit 1 of the power-state byte at offset 4. */
        Enabled = (Result[4] & 2) != 0 ? 1 : 0;
        RtlCopyMemory(Output, &Enabled, sizeof(Enabled));
    }
    return Status;
}

NTSTATUS
MmoCommand_00413894(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SSM_STATE_CONTEXT *Context = MmoGetSsmStateContext(Device);
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(&Context->RequestedState, Input, sizeof(Context->RequestedState));
    /* The evaluation status is only returned; it does not gate the transition. */
    Status = MmoFixedSsmEvaluate_00413cf8(Context);
    if (Context->State == 0 && Context->TimerActive == 0)
    {
        Status = MmoFixedSsmTransition_00413988(Context);
        if (NT_SUCCESS(Status))
        {
            Status = MmoFixedSsmStartTimer_00413a58(Context);
        }
    }
    return Status;
}

NTSTATUS
MmoCommand_00405554(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedRunEsnStartup(Device);
}

NTSTATUS
MmoCommand_00406f50(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedRunSwdStartup(Device);
}

NTSTATUS
MmoCommand_004080b4(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
#ifndef MMO_TEST_TYPED_CONTEXTS
    PVOID RequestInput;
    size_t InputBytes;
    USHORT ExtensionBytes;
    NTSTATUS Status;
    if (Input == NULL || Request == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (((UCHAR *)Input)[0] == 1)
    {
        Status = WdfRequestRetrieveInputBuffer(Request, 0x1204, &RequestInput, &InputBytes);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        RtlCopyMemory(&ExtensionBytes, (UCHAR *)RequestInput + 0x11fe, sizeof(ExtensionBytes));
        if (InputBytes < 0x1200 || ExtensionBytes > InputBytes - 0x1200)
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        Input = RequestInput;
    }
#else
    UNREFERENCED_PARAMETER(Request);
#endif
    return MmoFixedSimlock_004080b4(Device, Input, Output);
}

NTSTATUS
MmoCommand_00414394(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedSdRead_00414394(Device, MmoGetSdContext(Device), Input, Output);
}

NTSTATUS
MmoCommand_00414514(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedSdWrite_00414514(Device, MmoGetSdContext(Device), Input, Output);
}

NTSTATUS
MmoCommand_00414650(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedSdControl_00414650(Device, MmoGetSdContext(Device), Input, Output);
}

NTSTATUS
MmoCommand_0041482c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SD_CONTEXT *Context = MmoGetSdContext(Device);
    UCHAR Ticks = (UCHAR)(Context->LastTick / 1000);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(Output, &Ticks, sizeof(Ticks));
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_00414908(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SD_CONTEXT *Context = MmoGetSdContext(Device);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    Context->LastTick = 0;
    return MmoFixedSdReset_00414734(Device, Context);
}

NTSTATUS
MmoCommand_0041392c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SSM_STATE_CONTEXT *Context = MmoGetSsmStateContext(Device);
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    /* Reports the current state (ARM32 context +0x14), not the requested one. */
    RtlCopyMemory(Output, &Context->State, sizeof(Context->State));
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_0041134c(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedRegistryDispatch_0041134c(Device, Input, Output);
}

NTSTATUS
MmoCommand_00411c24(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    ULONG State = MmoGetFeaturesContext(Device)->State;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    if (State == 0)
    {
        return STATUS_UNSUCCESSFUL;
    }
    if (State > 2)
    {
        return STATUS_NOT_SUPPORTED;
    }
    State = 3;
    RtlCopyMemory(Output, &State, sizeof(State));
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_00411cb8(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    ULONG Protocol = MmoGetFeaturesContext(Device)->State;
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Input);
    if (Protocol == 0)
    {
        return STATUS_UNSUCCESSFUL;
    }
    if (Protocol == 1)
    {
        return MmoFixedPowerProtocol1_00406960(Device, Output, 12);
    }
    if (Protocol == 2)
    {
        return MmoFixedPowerProtocol2_00411df8(Device, Output, 12);
    }
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
MmoCommand_00414894(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_SD_CONTEXT *Context = MmoGetSdContext(Device);
    UCHAR Ticks = (UCHAR)(Context->LastTick / 1000);
    ULONG Count = Ticks == 0 ? 0 : Context->Ticks;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(Output, &Ticks, sizeof(Ticks));
    RtlCopyMemory((UCHAR *)Output + 4, &Count, sizeof(Count));
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_00410df4(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(Output, MmoGetMemoryContext(Device)->Bytes, 0x32);
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_00410e74(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(MmoGetMemoryContext(Device)->Bytes, Input, 0x32);
    return STATUS_SUCCESS;
}

NTSTATUS
MmoCommand_00413750(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    ULONG Bytes, StatusEntered = 0;
    PVOID Buffer;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    RtlCopyMemory(&Bytes, Input, sizeof(Bytes));
    Buffer = MmoHalAllocate(Device, Bytes);
    if (Bytes != 0 && Buffer == NULL)
    {
        return STATUS_NO_MEMORY;
    }
    Status = Bytes == 0 ? STATUS_INVALID_PARAMETER : MmoHalCheckAllocation(Device, Buffer);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Buffer, (UCHAR *)Input + sizeof(Bytes), Bytes);
        Status = MmoRequestEnter_004111c0(Device);
        if (NT_SUCCESS(Status))
        {
            StatusEntered = 1;
            Status = MmoFixedMemoryOperation_00403bd0(Device, Buffer, Bytes);
        }
    }
    if (StatusEntered != 0)
    {
        MmoRequestLeave_00411240(Device);
    }
    MmoHalFree(Device, Buffer);
    return Status;
}

NTSTATUS
MmoCommand_00404720(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedIdentity_00404720(Device, Input, Output);
}

NTSTATUS
MmoCommand_004071d8(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    UNREFERENCED_PARAMETER(Request);
    return MmoFixedDeviceRegistry_004071d8(Device, Input, Output);
}

/*
 * DPP file commands (0x0040e610-0x0040e9f4). Each request starts with a
 * 0x12c-byte relative path (0x96 WCHARs) appended to the DPP volume path held
 * in the file-service context. Offsets +0x12c/+0x130 carry per-command
 * arguments and +0x134 carries write data.
 */
#define MMO_DPP_REQUEST_ARGUMENT0 0x12c
#define MMO_DPP_REQUEST_ARGUMENT1 0x130
#define MMO_DPP_REQUEST_DATA 0x134
#define MMO_DPP_MINIMUM_FREE_BYTES 0x20000UL
#define MMO_DPP_DISK_FULL ((NTSTATUS)0xc000007fL)

/*++
Routine Description:
    Resolves a DPP request path to an absolute file path.

Return Value:
    STATUS_INVALID_ADDRESS when the DPP context is missing (recovery guard;
    the original dereferences it unconditionally), else the path-build status.
--*/
static NTSTATUS
MmoDppBuildPath(WDFDEVICE Device,
                PVOID Input,
                WCHAR *Path)
{
    MMO_DPP_CONTEXT *Dpp = MmoGetDppContext(Device);

    if (Dpp == NULL || Dpp->FileServices == NULL || Input == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    return MmoFixedUefiRead_0040ed00(
        (const WCHAR *)(Dpp->FileServices->Bytes + MMO_FILE_SERVICES_DPP_PATH), Input, NULL, Path);
}

/* 0x0040e610: query a DPP file size into Output[0]. */
NTSTATUS
MmoCommand_0040e610(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    WCHAR Path[0x104];
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    if (Output == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    Status = MmoDppBuildPath(Device, Input, Path);
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiQuerySize_0040f5d4(Path, (PULONG)Output);
    }
    return Status;
}

/* 0x0040e6d8: read Input[+0x130] bytes at offset Input[+0x12c] into Output+4. */
NTSTATUS
MmoCommand_0040e6d8(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    WCHAR Path[0x104];
    ULONG Offset, Bytes;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    if (Input == NULL || Output == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    RtlCopyMemory(&Offset, (UCHAR *)Input + MMO_DPP_REQUEST_ARGUMENT0, sizeof(Offset));
    RtlCopyMemory(&Bytes, (UCHAR *)Input + MMO_DPP_REQUEST_ARGUMENT1, sizeof(Bytes));
    Status = MmoDppBuildPath(Device, Input, Path);
    if (NT_SUCCESS(Status))
    {
        Status =
            MmoFixedUefiGetValue_0040f838(Path, Offset, Bytes, (UCHAR *)Output + sizeof(ULONG));
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Output, &Bytes, sizeof(Bytes));
    }
    return Status;
}

/*++
Routine Description:
    0x0040e780: writes a DPP file. The volume must report more than 0x20000
    free bytes (else STATUS_DISK_FULL), intermediate directories are created,
    and Input[+0x130] bytes from Input[+0x134] are written with the mode in
    Input[+0x12c]. The IOCTL has no output buffer.
--*/
NTSTATUS
MmoCommand_0040e780(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    MMO_DPP_CONTEXT *Dpp = MmoGetDppContext(Device);
    const WCHAR *Base;
    WCHAR Path[0x104];
    ULONG FreeBytes = 0, Mode, Bytes;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Output);
    UNREFERENCED_PARAMETER(Request);
    if (Dpp == NULL || Dpp->FileServices == NULL || Input == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    Base = (const WCHAR *)(Dpp->FileServices->Bytes + MMO_FILE_SERVICES_DPP_PATH);
    Status = MmoFixedUefiQueryState_0040fbf0(Base, &FreeBytes);
    if (NT_SUCCESS(Status) && FreeBytes <= MMO_DPP_MINIMUM_FREE_BYTES)
    {
        Status = MMO_DPP_DISK_FULL;
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiCheckState_0040ed74(Base, Input);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiRead_0040ed00(Base, Input, NULL, Path);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(&Mode, (UCHAR *)Input + MMO_DPP_REQUEST_ARGUMENT0, sizeof(Mode));
        RtlCopyMemory(&Bytes, (UCHAR *)Input + MMO_DPP_REQUEST_ARGUMENT1, sizeof(Bytes));
        Status = MmoFixedUefiWrite_0040f978(Path, Bytes, (UCHAR *)Input + MMO_DPP_REQUEST_DATA,
                                            Mode);
    }
    return Status;
}

/* 0x0040e890: delete a DPP file. */
NTSTATUS
MmoCommand_0040e890(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    WCHAR Path[0x104];
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Output);
    Status = MmoDppBuildPath(Device, Input, Path);
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiDelete_0040fab4(Path);
    }
    return Status;
}

/* 0x0040e928: report the byte size of a DPP directory listing in Output[0]. */
NTSTATUS
MmoCommand_0040e928(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    WCHAR Path[0x104];
    ULONG Bytes = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    if (Output == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    Status = MmoDppBuildPath(Device, Input, Path);
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiEnumerate_0040eaa8(Path, NULL, 0, &Bytes, NULL);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Output, &Bytes, sizeof(Bytes));
    }
    return Status;
}

/*++
Routine Description:
    0x0040e9f4: lists a DPP directory. Output receives the byte count and
    record count followed by the 0x134-byte records at Output+8. The IOCTL
    route sizes the output as Input[+0x12c] + 8, so Input[+0x12c] bounds the
    record area (recovery guard; the original writes records unbounded).
--*/
NTSTATUS
MmoCommand_0040e9f4(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output,
                    WDFREQUEST Request)
{
    WCHAR Path[0x104];
    ULONG Capacity, Bytes = 0, Count = 0;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Request);
    if (Input == NULL || Output == NULL)
    {
        return STATUS_INVALID_ADDRESS;
    }
    RtlCopyMemory(&Capacity, (UCHAR *)Input + MMO_DPP_REQUEST_ARGUMENT0, sizeof(Capacity));
    Status = MmoDppBuildPath(Device, Input, Path);
    if (NT_SUCCESS(Status))
    {
        Status = MmoFixedUefiEnumerate_0040eaa8(Path, (UCHAR *)Output + sizeof(ULONG) * 2,
                                                Capacity, &Bytes, &Count);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Output, &Bytes, sizeof(Bytes));
        RtlCopyMemory((UCHAR *)Output + sizeof(ULONG), &Count, sizeof(Count));
    }
    return Status;
}
