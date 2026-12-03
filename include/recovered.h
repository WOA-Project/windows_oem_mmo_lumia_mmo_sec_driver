#ifndef MMO_SEC_RECOVERED_H
#define MMO_SEC_RECOVERED_H

#include <stdint.h>

/* These are analysis interfaces, not the original driver's ABI. */
uint32_t
MmoTranslateResult(uint16_t Result);
uint32_t
MmoRecordResults(uint32_t *FirstSlot,
                 uint32_t *SecondSlot,
                 uint32_t First,
                 uint32_t Second);
uint32_t
MmoLookupApplet(const char *Name);
uint32_t
MmoCheckSharedAddress32(uint32_t Base,
                        uint32_t Address);
uint32_t
MmoCheckPageAlignment(uint32_t Address);
void
MmoUpdateOpaqueState(uint32_t Mode,
                     const uint8_t *Input,
                     uint8_t *State);

#endif
