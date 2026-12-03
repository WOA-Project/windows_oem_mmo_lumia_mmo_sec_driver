#ifndef MMO_SEC_SSM_STATE_H
#define MMO_SEC_SSM_STATE_H
#include "driver.h"

typedef struct _MMO_SSM_STATE_CONTEXT
{
    /* Target and timer are native handles; State and RequestedState are values. */
    WDFIOTARGET Target;
    WDFDEVICE Device;
    WDFTIMER Timer;
    USHORT Ticks;
    ULONG TimerActive;
    ULONG State;
    ULONG RequestedState;
} MMO_SSM_STATE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SSM_STATE_CONTEXT,
                                   MmoGetSsmStateContext);

NTSTATUS
MmoInitializeSsmState_004137f4(WDFDEVICE Device);
VOID
MmoStopShutdownTimer_00413acc(WDFDEVICE Device);
#endif
