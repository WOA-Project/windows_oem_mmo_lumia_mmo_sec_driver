#ifndef MMO_RUNTIME_H
#define MMO_RUNTIME_H
#include "driver.h"

typedef struct MMO_GLOBAL_STATE
{
    /* Last dispatched status and the two secure-world result words. */
    NTSTATUS LastStatus;
    ULONG PrimaryResult;
    ULONG SecondaryResult;
    /* Recovered debug setting; accepted bit combinations are checked in source. */
    ULONG Debug;
} MMO_GLOBAL_STATE;

extern MMO_GLOBAL_STATE MmoGlobalState;
NTSTATUS
MmoReadLastResults_00410180(ULONG Results[3]);
NTSTATUS
MmoSetDebug_004100f0(const ULONG *Value);
#endif
