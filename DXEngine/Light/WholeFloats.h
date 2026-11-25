#pragma once

#include <atomic>

// The float of each whole number from 0 to 255, for a cast a table can give:
// the Xbox 360's core moves a value between its integer and floating-point
// registers through memory, the load waiting on the store just made, some
// 40 cycles a conversion (docs/ENGINE.md, the light maps)
struct WholeFloatTable
{
	float Values[256];
	constexpr WholeFloatTable() : Values()
	{
		for (int i = 0; i < 256; i++)
			Values[i] = (float)i;
	}
	float operator[](int i) const { return Values[i]; }
};
inline constexpr WholeFloatTable WholeFloat{};

// Between a run of float-to-integer casts stored and their reads: the
// compiler keeps every store ahead of every read, so that the Xbox 360's
// core waits on its store queue once for the run, not at each read
inline void CastsStored()
{
	std::atomic_signal_fence(std::memory_order_seq_cst);
}
