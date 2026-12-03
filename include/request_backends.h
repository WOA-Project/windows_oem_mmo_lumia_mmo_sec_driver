#ifndef MMO_REQUEST_BACKENDS_H
#define MMO_REQUEST_BACKENDS_H

#include "driver.h"

/*
 * Internal projections of secure leaves, not original private-PDB ABIs.
 * Buffers retain the recovered 32-bit request layout; pointer arguments to the
 * native functions are not themselves 32-bit address fields.
 */
typedef NTSTATUS
MMO_REQUEST_BACKEND(WDFDEVICE Device,
                    PVOID Input,
                    PVOID Output);
MMO_REQUEST_BACKEND MmoRequestBackend_00405ff0;
MMO_REQUEST_BACKEND MmoRequestBackend_00408a84;
MMO_REQUEST_BACKEND MmoRequestBackend_00408bbc;
MMO_REQUEST_BACKEND MmoRequestBackend_0040645c;
MMO_REQUEST_BACKEND MmoRequestBackend_0041366c;
MMO_REQUEST_BACKEND MmoRequestBackend_00406308;
MMO_REQUEST_BACKEND MmoRequestBackend_0040926c;
MMO_REQUEST_BACKEND MmoRequestBackend_00404260;
MMO_REQUEST_BACKEND MmoRequestBackend_004044d0;
MMO_REQUEST_BACKEND MmoRequestBackend_0040e2b0;
MMO_REQUEST_BACKEND MmoRequestBackend_0040e3b0;
MMO_REQUEST_BACKEND MmoRequestBackend_00408e78;
MMO_REQUEST_BACKEND MmoRequestBackend_00408f84;
NTSTATUS
MmoRequestBackend_004040e0(WDFDEVICE Device,
                           UCHAR *Value);

/* Native projection of the one-byte context allocated by 00411010. */
typedef struct _MMO_REQUEST_POWER_CONTEXT
{
    UCHAR Enabled;
} MMO_REQUEST_POWER_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_REQUEST_POWER_CONTEXT,
                                   MmoRequestPowerGetContext);

NTSTATUS
MmoRequestPowerInitialize_00411010(WDFDEVICE Device);
NTSTATUS
MmoRequestPowerSetEnabled_004110a8(WDFDEVICE Device,
                                   UCHAR Enabled);
NTSTATUS
MmoRequestIdentity_00408cf8(UCHAR *Identity,
                            PULONG Length);
NTSTATUS
MmoRequestEnter_004111c0(WDFDEVICE Device);
VOID
MmoRequestLeave_00411240(WDFDEVICE Device);

#endif
