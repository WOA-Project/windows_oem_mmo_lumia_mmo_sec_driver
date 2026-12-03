#ifndef MMO_FIXED_BACKENDS_H
#define MMO_FIXED_BACKENDS_H

#include "driver.h"
#include "hal.h"
#include "memory_backend.h"
#include "selftest.h"
#include "ssm_state.h"

/*
 * Native contexts retain known pointer fields as native pointers. Byte arrays
 * are used only where the recovered record is opaque or byte-addressed; these
 * declarations are projections, not original private structure definitions.
 */
typedef struct _MMO_SWD_CONTEXT
{
    /* Native SWD timer/flags and the two secure-reported time values. */
    WDFDEVICE Device;
    WDFTIMER Timer;
    USHORT Seconds;
    USHORT MaximumSeconds;
    ULONG TimerActive;
    ULONG Ready;
} MMO_SWD_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SWD_CONTEXT,
                                   MmoGetSwdContext);

typedef struct _MMO_SD_CONTEXT
{
    /* Native timer/work-item handles; flags record active transfer/poll/countdown. */
    WDFDEVICE Device;
    WDFTIMER TransferTimer;
    WDFTIMER PollTimer;
    WDFTIMER CountdownTimer;
    WDFWORKITEM WorkItem;
    BOOLEAN TransferActive;
    BOOLEAN PollActive;
    BOOLEAN TimerActive;
    UCHAR ReservedFlag;
    ULONGLONG LastTick;
    USHORT Ticks;
    UCHAR Reserved[6];
} MMO_SD_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SD_CONTEXT,
                                   MmoGetSdContext);

typedef struct _MMO_MEMORY_CONTEXT
{
    UCHAR Bytes[0x32];
} MMO_MEMORY_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_MEMORY_CONTEXT,
                                   MmoGetMemoryContext);

typedef struct _MMO_SIMLOCK_DATA_CONTEXT
{
    /* Cached contiguous key/signature files and the fourth-page lock record. */
    PVOID Keys;
    ULONG KeysBytes;
    PVOID Signature;
    ULONG SignatureBytes;
    ULONG LockBytes;
    BOOLEAN LockLoaded;
} MMO_SIMLOCK_DATA_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SIMLOCK_DATA_CONTEXT,
                                   MmoGetSimlockDataContext);

typedef struct _MMO_FEATURES_CONTEXT
{
    ULONG State;
} MMO_FEATURES_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_FEATURES_CONTEXT,
                                   MmoGetFeaturesContext);

typedef struct _MMO_FILE_SERVICES_CONTEXT
{
    /* Opaque recovered service state; known path bytes are accessed by offset. */
    UCHAR Bytes[0x412];
} MMO_FILE_SERVICES_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_FILE_SERVICES_CONTEXT,
                                   MmoGetFileServicesContext);

typedef struct _MMO_DPP_CONTEXT
{
    /* Native pointer to the file-service state used by DPP command adapters. */
    MMO_FILE_SERVICES_CONTEXT *FileServices;
} MMO_DPP_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_DPP_CONTEXT,
                                   MmoGetDppContext);

typedef struct _MMO_SIMLOCK_TUC_CONTEXT
{
    /* Native per-device timer state for the simlock time-unlock check. */
    WDFDEVICE Device;
    WDFTIMER Timer;
    ULONG TimerActive;
} MMO_SIMLOCK_TUC_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SIMLOCK_TUC_CONTEXT,
                                   MmoGetSimlockTucContext);

typedef struct _MMO_DIAGNOSTIC_CONTEXT
{
    /* Native target for the named DiagCSI device. */
    WDFDEVICE Device;
    WDFIOTARGET Target;
} MMO_DIAGNOSTIC_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_DIAGNOSTIC_CONTEXT,
                                   MmoGetDiagnosticContext);

NTSTATUS
MmoBackendInitialize_004142f8(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_00415294(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_00410d54(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_0041243c(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_00411af8(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_0040eea4(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_0040e508(WDFDEVICE Device);
NTSTATUS
MmoBackendInitialize_00412a8c(WDFDEVICE Device);
NTSTATUS
MmoBackendInitializeDiag_00405c04(WDFDEVICE Device);
NTSTATUS
MmoBackendSetProtocol_00411b94(WDFDEVICE Device,
                               ULONG Protocol);

VOID
MmoBackendStartup_00406f50(WDFDEVICE Device);
VOID
MmoBackendStartup_00405554(WDFDEVICE Device);

/* Native service implementations used by the fixed-command adapters. */
NTSTATUS
MmoFixedSwdProbe_004156d0(MMO_SWD_CONTEXT *Context);
NTSTATUS
MmoFixedSwdStart_004155ec(MMO_SWD_CONTEXT *Context);
NTSTATUS
MmoFixedSsmEvaluate_00413cf8(MMO_SSM_STATE_CONTEXT *Context);
NTSTATUS
MmoFixedSsmTransition_00413988(MMO_SSM_STATE_CONTEXT *Context);
NTSTATUS
MmoFixedSsmStartTimer_00413a58(MMO_SSM_STATE_CONTEXT *Context);
NTSTATUS
MmoFixedSdReset_00414734(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context);
NTSTATUS
MmoFixedSdStart_0041496c(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context);
NTSTATUS
MmoFixedSdEnable_00414a60(WDFDEVICE Device,
                          MMO_SD_CONTEXT *Context);
NTSTATUS
MmoFixedSdStop_00414b48(WDFDEVICE Device,
                        MMO_SD_CONTEXT *Context);
NTSTATUS
MmoFixedSdRead_00414394(WDFDEVICE Device,
                        MMO_SD_CONTEXT *Context,
                        PVOID Input,
                        PVOID Output);
NTSTATUS
MmoFixedSdWrite_00414514(WDFDEVICE Device,
                         MMO_SD_CONTEXT *Context,
                         PVOID Input,
                         PVOID Output);
NTSTATUS
MmoFixedSdControl_00414650(WDFDEVICE Device,
                           MMO_SD_CONTEXT *Context,
                           PVOID Input,
                           PVOID Output);
NTSTATUS
MmoFixedSimlock_004080b4(WDFDEVICE Device,
                         PVOID Input,
                         PVOID Output);
NTSTATUS
MmoFixedPowerProtocol1_00406960(WDFDEVICE Device,
                                PVOID Output,
                                ULONG OutputBytes);
NTSTATUS
MmoFixedPowerProtocol2_00411df8(WDFDEVICE Device,
                                PVOID Output,
                                ULONG OutputBytes);
NTSTATUS
MmoFixedFeatureUpdate_004066ec(WDFDEVICE Device,
                               PVOID Input,
                               PVOID Output);
NTSTATUS
MmoFixedRegistryDispatch_0041134c(WDFDEVICE Device,
                                  PVOID Input,
                                  PVOID Output);
NTSTATUS
MmoFixedIdentity_00404720(WDFDEVICE Device,
                          PVOID Input,
                          PVOID Output);
NTSTATUS
MmoFixedRequestIdentity_004040e0(WDFDEVICE Device,
                                 PVOID Input,
                                 PVOID Output);
NTSTATUS
MmoFixedDeviceRegistry_004071d8(WDFDEVICE Device,
                                PVOID Input,
                                PVOID Output);
NTSTATUS
MmoFixedSwdStartup_00406f50(WDFDEVICE Device);
NTSTATUS
MmoFixedEsnPrepare_0040f038(WDFDEVICE Device,
                            WCHAR *Buffer,
                            ULONG Bytes,
                            const WCHAR *Path);
NTSTATUS
MmoFixedEsnEnvironment_0040f6f4(WCHAR *Buffer,
                                PVOID PreviousBuffer,
                                PVOID State,
                                ULONG Bytes,
                                PULONG OutputBytes);
NTSTATUS
MmoFixedSimlockStatus_00413750(WDFDEVICE Device,
                               PVOID Input,
                               PVOID Output);
NTSTATUS
MmoFixedMemoryOperation_00403bd0(WDFDEVICE Device,
                                 PVOID Buffer,
                                 ULONG Bytes);
NTSTATUS
MmoFixedPowerMerge_00411df8(WDFDEVICE Device,
                            PVOID First,
                            PVOID Second,
                            PVOID Output);
#ifdef MMO_TEST_TYPED_CONTEXTS
NTSTATUS
MmoFixedIdentityProbe_00404818(WDFDEVICE Device,
                               const WCHAR *DevicePath,
                               PULONG Present);
#else
NTSTATUS
MmoFixedIdentityProbe_00404818(WDFDEVICE Device,
                               const WCHAR *Name,
                               const GUID *Vendor,
                               PULONG Length);
#endif
NTSTATUS
MmoFixedFileServiceInstall_0040f134(WCHAR *Destination,
                                    PVOID Context,
                                    const WCHAR *DevicePath,
                                    const WCHAR *Alias);
NTSTATUS
MmoFixedSimlockTucSupport_0041023c(WDFDEVICE Device,
                                   MMO_SIMLOCK_TUC_CONTEXT *Context);

#ifdef MMO_TEST_TYPED_CONTEXTS
typedef NTSTATUS
MMO_FIXED_UEFI_CALL(WDFDEVICE Device,
                    MMO_FILE_SERVICES_CONTEXT *Context,
                    PVOID Input,
                    PVOID Output);
MMO_FIXED_UEFI_CALL MmoFixedUefiRead_0040ed00;
MMO_FIXED_UEFI_CALL MmoFixedUefiEnumerate_0040eaa8;
MMO_FIXED_UEFI_CALL MmoFixedUefiWrite_0040f978;
MMO_FIXED_UEFI_CALL MmoFixedUefiDelete_0040fab4;
NTSTATUS
MmoFixedUefiQuerySize_0040f5d4(WDFDEVICE Device,
                               PULONG Bytes);
NTSTATUS
MmoFixedUefiGetValue_0040f838(WDFDEVICE Device,
                              PVOID Input,
                              PULONG Value);
NTSTATUS
MmoFixedUefiEnumerateFiles_0040eaa8(WDFDEVICE Device,
                                    PULONG Bytes,
                                    PULONG Count);
NTSTATUS
MmoFixedUefiQueryState_0040fbf0(WDFDEVICE Device,
                                PULONG Value);
NTSTATUS
MmoFixedUefiCheckState_0040ed74(WDFDEVICE Device,
                                PVOID Input);
#else
NTSTATUS
MmoFixedUefiRead_0040ed00(const WCHAR *Base,
                          const WCHAR *Suffix,
                          PVOID Unused,
                          WCHAR *Output);
NTSTATUS
MmoFixedUefiEnumerate_0040eaa8(const WCHAR *Path,
                               PVOID Output,
                               PULONG Bytes,
                               PULONG Count);
NTSTATUS
MmoFixedUefiWrite_0040f978(const WCHAR *Path,
                           ULONG Bytes,
                           PVOID Buffer,
                           ULONG Mode);
NTSTATUS
MmoFixedUefiDelete_0040fab4(const WCHAR *Path);
NTSTATUS
MmoFixedUefiQuerySize_0040f5d4(const WCHAR *Path,
                               PULONG Bytes);
NTSTATUS
MmoFixedUefiGetValue_0040f838(const WCHAR *Path,
                              ULONG Offset,
                              ULONG Bytes,
                              PVOID Buffer);
NTSTATUS
MmoFixedUefiQueryState_0040fbf0(const WCHAR *Path,
                                PULONG Value);
NTSTATUS
MmoFixedUefiCheckState_0040ed74(const WCHAR *Base,
                                const WCHAR *RelativePath);
#endif

/* Existing operation-switch leaves recovered in fixed_commands.c. */
VOID
MmoFixedSelftestInitialize_00405e40(WDFDEVICE Device);
VOID
MmoFixedSelftestRun_00412258(WDFDEVICE Device,
                             ULONG Mode);
NTSTATUS
MmoFixedScmAction_0041548c(WDFDEVICE Device,
                           PVOID Input,
                           PVOID Output,
                           WDFREQUEST Request);
NTSTATUS
MmoFixedScmAction_00415554(WDFDEVICE Device,
                           PVOID Input,
                           PVOID Output,
                           WDFREQUEST Request);
typedef NTSTATUS
MMO_FIXED_VALUE_ACTION(WDFDEVICE Device,
                       PULONG Value);
MMO_FIXED_VALUE_ACTION MmoFixedValueAction_004074e0;
MMO_FIXED_VALUE_ACTION MmoFixedValueAction_00407588;
MMO_FIXED_VALUE_ACTION MmoFixedValueAction_00407630;

#endif
