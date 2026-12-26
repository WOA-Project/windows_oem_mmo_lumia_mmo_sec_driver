#include "startup.h"
#include "commands.h"
#include "hal.h"
#include "memory_backend.h"
#include "request_backends.h"
#include "selftest.h"

/*
 * Ordered worker startup and SSM policy. Platform selection is based on the
 * firmware version-query buffer; policy uses the original registry flag and
 * feature byte rather than inferring a generic secure-boot state.
 */
/*++
Routine Description:
    Reads the recovered version output and selects the protocol and legacy
    power gate for the recognized platform selectors.

Arguments:
    Device - device whose version command, protocol backend, and power state
             are initialized.

Return Value:
    The version query, protocol setup, or power setup status.
--*/
NTSTATUS
MmoInitializePlatformMode_00410ef0(WDFDEVICE Device)
{
    ULONG Version[0x94 / sizeof(ULONG)] = {0};
    ULONG Protocol;
    UCHAR PowerEnabled = TRUE;
    BOOLEAN Legacy = FALSE;
    NTSTATUS Status = MmoCommand_0040465c(Device, NULL, Version, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    switch (Version[0])
    {
    case 0x50000:
    case 0x60000:
    case 0x70000:
    case 0x80000:
        Protocol = 1;
        Legacy = TRUE;
        break;
    case 0x90000:
    case 0xa0000:
        Protocol = 2;
        Legacy = TRUE;
        break;
    case 0xb0000:
    case 0xd0000:
    case 0xe0000:
        Protocol = 2;
        PowerEnabled = FALSE;
        break;
    case 0xc0000:
        Protocol = 2;
        break;
    default:
        return STATUS_UNSUCCESSFUL;
    }
    Status = MmoBackendSetProtocol_00411b94(Device, Protocol);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoRequestPowerSetEnabled_004110a8(Device, PowerEnabled);
    if (NT_SUCCESS(Status) && Legacy)
    {
        MmoHalGetContext(Device)->Enabled = TRUE;
    }
    return Status;
}

/* 0x00411498: read HKLM\Software\OEM\MMO\NPETSEC\DisableSsm (KEY_READ). */
NTSTATUS
MmoReadDisableSsm_00411498(UCHAR *Disabled)
{
    DECLARE_CONST_UNICODE_STRING(Path, L"\\Registry\\Machine\\Software\\OEM\\MMO\\NPETSEC");
    DECLARE_CONST_UNICODE_STRING(Name, L"DisableSsm");
    WDFKEY Key;
    ULONG Value = 0;
    NTSTATUS Status;
    *Disabled = FALSE;
    Status = WdfRegistryCreateKey(NULL, &Path, KEY_READ, 0, NULL, WDF_NO_OBJECT_ATTRIBUTES, &Key);
    if (NT_SUCCESS(Status))
    {
        Status = WdfRegistryQueryULong(Key, &Name, &Value);
        WdfRegistryClose(Key);
        if (NT_SUCCESS(Status) && Value != 0)
        {
            *Disabled = TRUE;
        }
    }
    return Status;
}

/* 0x004086fc: PA_OTP command 0x1b provisioning with a 0xa0-byte data buffer. */
NTSTATUS
MmoProvisionSsm_004086fc(WDFDEVICE Device)
{
    ULONG *Request = (ULONG *)MmoHalAllocate(Device, 0x1c);
    PVOID Data = MmoHalAllocate(Device, 0xa0);
    ULONG Physical, Primary, Secondary;
    BOOLEAN Entered = FALSE;
    NTSTATUS Status = MmoHalCheckAllocation(Device, Request);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    Status = MmoHalCheckAllocation(Device, Data);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    Status = MmoRequestEnter_004111c0(Device);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    Entered = TRUE;
    Status = MmoHalPhysical32(Data, &Physical);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    /*
     * The PA_OTP packet carries a 0xa0-byte data buffer by physical address;
     * byte +0x10 selects the provisioning operation, while secure result and
     * returned length are written at request+0x14/+0x18.
     */
    Request[1] = 1;
    Request[2] = 0xa0;
    Request[3] = Physical;
    ((UCHAR *)Request)[0x10] = 2;
    Primary = MmoHalInvoke(Device, "PA_OTP", 0x1b, 1, Request, Request + 5);
    /* This normalization belongs to provisioning, not all PA_OTP calls. */
    Secondary = Request[5] == 0x35 ? 1 : Request[5];
    Status = MmoHalComplete(Primary, Secondary);
cleanup:
    if (Entered)
    {
        MmoRequestLeave_00411240(Device);
    }
    MmoHalFree(Device, Request);
    MmoHalFree(Device, Data);
    return Status;
}

/* 0x00405ef4: optional provisioning, then the initial SSM state transition. */
VOID
MmoInitializeSsmPolicy_00405ef4(WDFDEVICE Device)
{
    UCHAR Disabled = FALSE, Allowed = FALSE;
    UCHAR Flags[12] = {0};
    ULONG State = 2;
    NTSTATUS Status = MmoReadDisableSsm_00411498(&Disabled);
    if (NT_SUCCESS(Status) && Disabled)
    {
        return;
    }
    Status = MmoCommand_00404720(Device, NULL, &Allowed, NULL);
    if (NT_SUCCESS(Status) && Allowed)
    {
        return;
    }
    /* Feature byte 6 gates provisioning; the default requested state is 2. */
    Status = MmoCommand_00411cb8(Device, NULL, Flags, NULL);
    if (NT_SUCCESS(Status) && (Flags[6] & 1) != 0)
    {
        if (!NT_SUCCESS(MmoProvisionSsm_004086fc(Device)))
        {
            State = 3;
        }
    }
    Status = MmoCommand_00413894(Device, &State, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: initial SSM transition failed: %08lx\n", Status);
    }
}

/*
 * 0x00405e40: backing, platform mode, backend startup and SSM policy. The
 * original also calls 0x004101c8 (deletes the startup logs when Debug is 0)
 * and 0x004103b4 (debug dumps); both belong to the omitted file logging.
 */
VOID
MmoCompleteInitialization_00405e40(WDFDEVICE Device)
{
    MMO_SHARED_MEMORY_CONTEXT *Context = MmoGetSharedMemoryContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;
    if (Context->ArenaBacking == NULL && Context->StateBacking == NULL)
    {
        Status = MmoAllocateSharedMemory_00407770(Device);
    }
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: backing initialization failed: %08lx\n", Status);
        return;
    }
    /*
     * The original continues into platform/backends/SSM policy after a
     * platform-mode failure; preserve that continuation and its status log.
     */
    MmoSetSelftestFlags_00412214(Device, 0, 1);
    Status = MmoInitializePlatformMode_00410ef0(Device);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: platform initialization failed: %08lx\n", Status);
    }
    MmoBackendStartup_00406f50(Device);
    MmoBackendStartup_00405554(Device);
    MmoInitializeSsmPolicy_00405ef4(Device);
}
