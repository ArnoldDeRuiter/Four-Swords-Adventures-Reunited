/*
    Copyright 2019-2026 Hydr8gon
    Copyright 2026 michyprima

    This file comes from NooDS. It was changed for Four Swords Adventures: Reunited in 2026.

    This program is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
    General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <cstdint>
#include <cstring>

#define FORCE_INLINE inline __attribute__((always_inline))
#define BIT(i) (1U << (i))

// The GBA stores the lowest byte of a number first, and the Wii U the highest
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define FROM_GBA16(value) __builtin_bswap16(value)
#define FROM_GBA32(value) __builtin_bswap32(value)
#else
#define FROM_GBA16(value) (value)
#define FROM_GBA32(value) (value)
#endif

// Read a value from the GBA's memory
#define U8TO16(data, index) FROM_GBA16(*(uint16_t*)&(data)[index])
#define U8TO32(data, index) FROM_GBA32(*(uint32_t*)&(data)[index])

// Read or write a value of any size
template <typename T> FORCE_INLINE T readLsb(const uint8_t *data) {
    T value;
    memcpy(&value, data, sizeof(T));
    return (sizeof(T) == 2) ? FROM_GBA16(value) : (sizeof(T) == 4) ? FROM_GBA32(value) : value;
}
template <typename T> FORCE_INLINE void writeLsb(uint8_t *data, T value) {
    value = (sizeof(T) == 2) ? FROM_GBA16(value) : (sizeof(T) == 4) ? FROM_GBA32(value) : value;
    memcpy(data, &value, sizeof(T));
}

// Zero a 32-byte cache block without reading it from the Wii U's slow memory, when all of it is about to be written
FORCE_INLINE void claimBlock(void *data) {
#ifdef __PPC__
    __asm__ volatile("dcbz 0, %0" :: "r"(data) : "memory");
#else
    (void)data;
#endif
}
