#ifndef MMO_SEC_STARTUP_H
#define MMO_SEC_STARTUP_H
#include "driver.h"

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
VOID
MmoBackendStartup_00406f50(WDFDEVICE Device);
VOID
MmoBackendStartup_00405554(WDFDEVICE Device);
NTSTATUS
MmoBackendSetProtocol_00411b94(WDFDEVICE Device,
                               ULONG Protocol);

NTSTATUS
MmoInitializePlatformMode_00410ef0(WDFDEVICE Device);
NTSTATUS
MmoReadDisableSsm_00411498(UCHAR *Disabled);
NTSTATUS
MmoProvisionSsm_004086fc(WDFDEVICE Device);
VOID
MmoInitializeSsmPolicy_00405ef4(WDFDEVICE Device);
VOID
MmoCompleteInitialization_00405e40(WDFDEVICE Device);
KSTART_ROUTINE MmoWorkerMain_00405c04;
#endif
