#ifndef MMO_SEC_SELFTEST_H
#define MMO_SEC_SELFTEST_H
#include "driver.h"

typedef struct _MMO_SELFTEST_CONTEXT
{
    /* Two original self-test/status groups, updated by bitwise OR. */
    ULONG Flags[2];
} MMO_SELFTEST_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SELFTEST_CONTEXT,
                                   MmoGetSelftestContext);

NTSTATUS
MmoInitializeSelftest_0041205c(WDFDEVICE Device);
VOID
MmoSetSelftestFlags_00412214(WDFDEVICE Device,
                             ULONG Group,
                             ULONG Flags);
#endif
