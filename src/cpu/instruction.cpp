// SPDX-License-Identifier: GPL-2.0-or-later
#include "cpu/instruction.h"
#include <array>
#include <cstdint>

namespace neo3x
{

namespace
{

enum class Shape
{
    Other,
    Alone,      // nothing after the opcode
    Mode,       // a mode byte, and the offset that it asks for
    ModeByte,   // and a byte
    ModeNumber, // and a number of the instruction's size
    Offset,     // only an offset
};

Shape ShapeOf(uint8_t opcode, uint8_t field)
{
    if (opcode < 0x40 && (opcode & 7) < 4) // ADD, OR, ADC, SBB, AND, SUB, XOR, CMP
        return Shape::Mode;
    switch (opcode)
    {
    case 0x07: // POP ES, SS, DS
    case 0x17:
    case 0x1f:
    case 0xd7: // XLAT
        return Shape::Alone;
    case 0x80: // ADD to CMP with a number
    case 0x82:
    case 0x83:
    case 0xc0: // shifts by a number
    case 0xc1:
    case 0xc6: // MOV of a number
        return Shape::ModeByte;
    case 0x81:
    case 0xc7:
        return Shape::ModeNumber;
    case 0xa0: // MOV with AL, AX
    case 0xa1:
    case 0xa2:
    case 0xa3:
        return Shape::Offset;
    case 0xc4: // LES, LDS
    case 0xc5:
    case 0xd0: // shifts by 1 and CL
    case 0xd1:
    case 0xd2:
    case 0xd3:
        return Shape::Mode;
    case 0xf6: // TEST with a number; NOT, NEG, MUL, IMUL, DIV, IDIV
        return field < 2 ? Shape::ModeByte : Shape::Mode;
    case 0xf7:
        return field < 2 ? Shape::ModeNumber : Shape::Mode;
    case 0xfe: // INC, DEC, and a near CALL; not a far one, JMP or PUSH
    case 0xff:
        return field < 3 ? Shape::Mode : Shape::Other;
    default: // TEST, XCHG, MOV, LEA, POP
        return opcode >= 0x84 && opcode <= 0x8f ? Shape::Mode : Shape::Other;
    }
}

// Behind the prefix 0Fh
Shape LongShapeOf(uint8_t opcode)
{
    switch (opcode)
    {
    case 0xa1: // POP FS, GS
    case 0xa9:
        return Shape::Alone;
    case 0xba: // BT, BTS, BTR, BTC with a number
        return Shape::ModeByte;
    case 0xa3: // BT, BTS, BTR, BTC
    case 0xab:
    case 0xb3:
    case 0xbb:
    case 0xaf: // IMUL
    case 0xb2: // LSS, LFS, LGS
    case 0xb4:
    case 0xb5:
    case 0xb6: // MOVZX, MOVSX
    case 0xb7:
    case 0xbe:
    case 0xbf:
        return Shape::Mode;
    default: // SETcc
        return opcode >= 0x90 && opcode <= 0x9f ? Shape::Mode : Shape::Other;
    }
}

// Of the mode byte, the byte behind it that a 32-bit address may have, and the offset
unsigned ModeLength(uint8_t mode_byte, uint8_t next, bool long_address)
{
    const unsigned mode = mode_byte >> 6, place = mode_byte & 7;
    if (mode == 3)
        return 1;
    if (!long_address)
        return mode == 2 || (mode == 0 && place == 6) ? 3 : 1 + mode;
    const bool has_scale = place == 4;
    const bool only_offset = mode == 0 && (has_scale ? next & 7 : place) == 5;
    return 1u + has_scale + (mode == 2 || only_offset ? 4 : mode);
}

} // namespace

unsigned SkippableLength(const std::array<uint8_t, LongestInstruction> &code)
{
    bool long_number = false, long_address = false;
    unsigned at = 0;
    for (;; ++at)
    {
        if (at + 4 > code.size())
            return 0;
        if (code[at] == 0x66)
            long_number = true;
        else if (code[at] == 0x67)
            long_address = true;
        else if ((code[at] & 0xe7) != 0x26 && code[at] != 0x64 && code[at] != 0x65) // a segment
            break;
    }
    const bool is_long = code[at] == 0x0f;
    at += is_long;
    const Shape shape = is_long ? LongShapeOf(code[at]) : ShapeOf(code[at], code[at + 1] >> 3 & 7);
    ++at;
    const unsigned mode = ModeLength(code[at], code[at + 1], long_address);
    switch (shape)
    {
    case Shape::Alone:
        return at;
    case Shape::Mode:
        return at + mode;
    case Shape::ModeByte:
        return at + mode + 1;
    case Shape::ModeNumber:
        return at + mode + (long_number ? 4 : 2);
    case Shape::Offset:
        return at + (long_address ? 4 : 2);
    case Shape::Other:
        break;
    }
    return 0;
}

} // namespace neo3x
