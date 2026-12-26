#include "runtime.h"

/*
 * Driver-wide result/debug values and their recovered registry operations.
 * The last-results IOCTL exposes three ULONGs in status/primary/secondary
 * order; debug flag combinations retain the original unsupported case.
 */
MMO_GLOBAL_STATE MmoGlobalState;

static NTSTATUS
MmoOpenSettings(WDFKEY *Key)
{
    DECLARE_CONST_UNICODE_STRING(SettingsPath,
                                 L"\\Registry\\Machine\\SOFTWARE\\OEM\\MMO\\mmo_sec_driver");
    return WdfRegistryCreateKey(NULL, &SettingsPath, KEY_READ | KEY_WRITE, 0, NULL,
                                WDF_NO_OBJECT_ATTRIBUTES, Key);
}

/* 0x004170e0: load or create the Debug setting (log rotation omitted). */
NTSTATUS
MmoInitializeGlobalState_004170e0(VOID)
{
    DECLARE_CONST_UNICODE_STRING(SettingName, L"Debug");
    WDFKEY Key;
    NTSTATUS Status;
    MmoGlobalState.Debug = 0;
    Status = MmoOpenSettings(&Key);
    if (NT_SUCCESS(Status))
    {
        Status = WdfRegistryQueryULong(Key, &SettingName, &MmoGlobalState.Debug);
        if (!NT_SUCCESS(Status))
        {
            Status = WdfRegistryAssignULong(Key, &SettingName, MmoGlobalState.Debug);
        }
        WdfRegistryClose(Key);
    }
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: settings initialization failed: %08lx\n", Status);
    }
    return Status;
}

/* 0x00410180: copy the last status/primary/secondary results. */
NTSTATUS
MmoReadLastResults_00410180(ULONG Results[3])
{
    Results[0] = (ULONG)MmoGlobalState.LastStatus;
    Results[1] = MmoGlobalState.PrimaryResult;
    Results[2] = MmoGlobalState.SecondaryResult;
    return STATUS_SUCCESS;
}

/* 0x004100f0: persist Debug; flags 1 and 2 together are unsupported. */
NTSTATUS
MmoSetDebug_004100f0(const ULONG *Value)
{
    DECLARE_CONST_UNICODE_STRING(SettingName, L"Debug");
    WDFKEY Key;
    NTSTATUS Status;
    if ((*Value & 3) == 3)
    {
        return STATUS_NOT_SUPPORTED;
    }
    MmoGlobalState.Debug = *Value;
    Status = MmoOpenSettings(&Key);
    if (NT_SUCCESS(Status))
    {
        Status = WdfRegistryAssignULong(Key, &SettingName, *Value);
        WdfRegistryClose(Key);
    }
    return Status;
}

/* The recovered unload path contains only omitted WPP cleanup. */
VOID
MmoDriverUnload_0040e234(WDFDRIVER Driver)
{
    UNREFERENCED_PARAMETER(Driver);
}
