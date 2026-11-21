#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>

// The game's files -- packages, saves, demos -- are little endian, as every
// machine Deus Ex ran on was. A value read from one or written to one goes
// through LittleEndian: nothing on a little-endian machine, its bytes
// reversed on a big-endian one (the Xbox 360's PowerPC), floats by their bits.
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define DXE_BIG_ENDIAN
#endif

template<typename T>
inline T LittleEndian(T value)
{
#ifdef DXE_BIG_ENDIAN
	static_assert(std::is_trivially_copyable_v<T> && (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8));
	if constexpr (sizeof(T) == 1)
	{
		return value;
	}
	else
	{
		using Bits = std::conditional_t<sizeof(T) == 2, uint16_t, std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>>;
		Bits bits;
		std::memcpy(&bits, &value, sizeof(T));
		if constexpr (sizeof(T) == 2)
			bits = __builtin_bswap16(bits);
		else if constexpr (sizeof(T) == 4)
			bits = __builtin_bswap32(bits);
		else
			bits = __builtin_bswap64(bits);
		std::memcpy(&value, &bits, sizeof(T));
		return value;
	}
#else
	return value;
#endif
}
