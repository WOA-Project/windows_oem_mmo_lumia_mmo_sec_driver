#ifndef MMO_SEC_SSM_DIAG_H
#define MMO_SEC_SSM_DIAG_H
#include "driver.h"

#define MMO_DIAGCSI_TARGET_DEVICE_TYPE 0x8009u
#define MMO_DIAGCSI_INITIALIZE_IOCTL                                                               \
    CTL_CODE(MMO_DIAGCSI_TARGET_DEVICE_TYPE, 0x910, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define MMO_DIAGCSI_EXCHANGE_IOCTL                                                                 \
    CTL_CODE(MMO_DIAGCSI_TARGET_DEVICE_TYPE, 0x911, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* Opens the named DiagCSI target and performs its initialization IOCTL. */
NTSTATUS
MmoSsmInitializeDiag_004049c0(WDFDEVICE Device);
/* Reads the original NV item, including the missing-item compatibility value. */
NTSTATUS
MmoSsmReadNv_00405164(WDFDEVICE Device,
                      PULONG Value);
#endif
