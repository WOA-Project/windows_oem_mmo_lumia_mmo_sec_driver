#include "recovered.h"

/*
 * Small host-testable projections of recovered result translation, applet
 * lookup, shared-address checks, and opaque byte-state updates. These helpers
 * use fixed-width integers and do not expose native kernel pointers.
 */
static int
EqualString(const char *Left,
            const char *Right)
{
    while (*Left == *Right)
    {
        if (*Left == '\0')
        {
            return 1;
        }
        ++Left;
        ++Right;
    }
    return 0;
}

uint32_t
MmoTranslateResult(uint16_t Result)
{
    switch (Result)
    {
    case 1:
        return 0;
    case 4:
        return 0xc00000bbU;
    case 9:
    case 10:
        return 0xc0000708U;
    case 11:
        return 0xc0000017U;
    case 12:
    case 0x21:
    case 0x27:
    case 0x4f:
        return 0xc0000428U;
    case 0x2d:
    case 0x33:
    case 0x8c:
        return 0xc0000022U;
    case 0x32:
    case 0x40:
    case 0x4c:
    case 0x4d:
    case 0xb0:
        return 0xc000000dU;
    case 0x38:
        return 0xc00000f2U;
    case 0x4a:
        return 0xc00000efU;
    case 0x73:
        return 0xc00000f0U;
    case 0x81:
        return 0x102U;
    case 0x8d:
        return 0xc00000f1U;
    case 0x2b:
    case 0x2c:
    case 0x3a:
    case 0x3d:
    case 0x41:
    case 0x43:
    case 0x46:
    case 0x51:
    case 0x61:
    case 0x67:
    case 0x6f:
    case 0x70:
    case 0x7f:
    case 0xc7:
    case 0xfff6:
    case 0xfff7:
    case 0xfff9:
    case 0xfffc:
    case 0xfffd:
    case 0xfffe:
    case 0xffff:
        return 0xc0000225U;
    default:
        return 0xc0000001U;
    }
}

uint32_t
MmoRecordResults(uint32_t *FirstSlot,
                 uint32_t *SecondSlot,
                 uint32_t First,
                 uint32_t Second)
{
    *FirstSlot = First;
    *SecondSlot = Second;
    if (First == 1 && Second == 1)
    {
        return 0;
    }
    return MmoTranslateResult((uint16_t)(First == 1 ? Second : First));
}

uint32_t
MmoLookupApplet(const char *Name)
{
    static const struct
    {
        const char *name;
        uint32_t id;
    } Applets[] = {{"PA_ESN", 2},       {"PA_SD", 3},       {"PA_SWD", 6},      {"PA_CCC", 11},
                   {"PA_SIMLOC30", 22}, {"PA_OTP", 25},     {"PA_CA", 42},      {"PA_OBC", 45},
                   {"PA_PVK", 44},      {"PA_SSD", 47},     {"PA_SVCTAG2", 49}, {"PA_MIRLINK", 51},
                   {"PA_BIF", 52},      {"PA_UEFIVAR", 53}, {"PA_CRYPTES", 54}, {"PA_ASED", 55},
                   {"PA_CRYPTX", 56}};

    unsigned int Index;
    for (Index = 0; Index < sizeof(Applets) / sizeof(Applets[0]); ++Index)
    {
        if (EqualString(Name, Applets[Index].name))
        {
            return Applets[Index].id;
        }
    }
    return 0;
}

uint32_t
MmoCheckSharedAddress32(uint32_t Base,
                        uint32_t Address)
{
    if (Address == 0)
    {
        return 0xc0000017U;
    }
    if (Address >= Base + 0x104cU && Address < Base + 0x10000U)
    {
        return 0;
    }
    return 0xc0000141U;
}

uint32_t
MmoCheckPageAlignment(uint32_t Address)
{
    return (Address & 0xfffU) ? 0xc0000220U : 0;
}

static uint32_t
ReadLe32(const uint8_t *Bytes)
{
    return (uint32_t)Bytes[0] | ((uint32_t)Bytes[1] << 8) | ((uint32_t)Bytes[2] << 16) |
           ((uint32_t)Bytes[3] << 24);
}

static void
WriteLe32(uint8_t *Bytes,
          uint32_t Value)
{
    Bytes[0] = (uint8_t)Value;
    Bytes[1] = (uint8_t)(Value >> 8);
    Bytes[2] = (uint8_t)(Value >> 16);
    Bytes[3] = (uint8_t)(Value >> 24);
}

void
MmoUpdateOpaqueState(uint32_t Mode,
                     const uint8_t *Input,
                     uint8_t *State)
{
    uint32_t Value;
    if (Mode == 1)
    {
        WriteLe32(State + 0x20, ReadLe32(Input + 4));
        State[0x1d] = Input[2];
        WriteLe32(State + 0x10, ReadLe32(Input));
        Value = ReadLe32(Input + 4);
    }
    else if (Mode == 0)
    {
        Value = 0;
        State[0x1d] = 0;
        WriteLe32(State + 0x20, 0);
        WriteLe32(State + 0x10, 0);
    }
    else
    {
        return;
    }
    WriteLe32(State + 0x14, Value);
}
