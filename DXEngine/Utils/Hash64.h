#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

// A 64-bit key's hash where size_t has 32 bits (the Xbox 360's), both
// halves folded in: std::hash keeps the low one alone there, so keys apart
// in their high half alone -- a function's states (FindScriptFunction), a
// light map page's generations -- shared a bucket (bugs.md ENG.63). Where
// size_t has 64 bits, std::hash's own.
struct Hash64
{
	size_t operator()(uint64_t v) const noexcept
	{
		if constexpr (sizeof(size_t) >= sizeof(uint64_t))
			return std::hash<uint64_t>{}(v);
		else
			return (size_t)((uint32_t)v ^ ((uint32_t)(v >> 32) * 0x9e3779b9u));
	}
};
