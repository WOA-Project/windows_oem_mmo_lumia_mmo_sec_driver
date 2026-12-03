#ifndef MMO_NOTIFICATIONS_H
#define MMO_NOTIFICATIONS_H
#include "driver.h"

/*
 * Caller-context wire request: exactly three ULONGs (12 bytes). EventHandle
 * retains the recovered 32-bit user handle representation; it is converted
 * to a native HANDLE only for kernel object reference operations.
 */
typedef struct MMO_NOTIFICATION_REQUEST
{
    ULONG Operation;
    ULONG EventHandle;
    ULONG Value;
} MMO_NOTIFICATION_REQUEST;

/*
 * At most three registrations. Handles and values mirror the request state;
 * Events hold referenced event objects until unregister or context cleanup.
 * Lock protects all three parallel arrays and event signaling.
 */
typedef struct MMO_NOTIFICATION_CONTEXT
{
    WDFDEVICE Device;
    HANDLE Handles[3];
    ULONG Values[3];
    PKEVENT Events[3];
    WDFWAITLOCK Lock;
} MMO_NOTIFICATION_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_NOTIFICATION_CONTEXT,
                                   MmoGetNotificationContext);

NTSTATUS
MmoInitializeNotifications_004124e4(WDFDEVICE Device);
NTSTATUS
MmoRegisterEvent_00412628(WDFDEVICE Device,
                          HANDLE Handle);
NTSTATUS
MmoUnregisterEvent_004127c0(WDFDEVICE Device,
                            HANDLE Handle);
NTSTATUS
MmoSetEventValue_004128d8(WDFDEVICE Device,
                          HANDLE Handle,
                          ULONG Value);
VOID
MmoNotifyEvents_004129e0(WDFDEVICE Device);
#endif
