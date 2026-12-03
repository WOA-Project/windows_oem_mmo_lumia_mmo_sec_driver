#ifndef MMO_SIMLOCK_POWER_H
#define MMO_SIMLOCK_POWER_H

#include "driver.h"

NTSTATUS
MmoSimlockCertificate_00407f3c(WDFDEVICE Device,
                               const VOID *Input,
                               ULONG InputBytes,
                               PVOID Output);
EVT_WDF_OBJECT_CONTEXT_CLEANUP MmoSimlockDataCleanup;

#endif
