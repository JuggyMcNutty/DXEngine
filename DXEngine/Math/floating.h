#pragma once
#include <bit>
#include <cmath>
#include <cfloat>
#include <cstdint>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

// The original's float to int (MSVCRT's _ftol, RotatorConsole): truncated
// to 64 bits and the low 32 kept, so past an int's range it wraps; NaN, or
// past 64 bits, 0. A C++ cast is undefined there, INT_MIN on x86 and
// saturated on aarch64.
inline int ftol(double v)
{
	if (!(v >= -9223372036854775808.0 && v < 9223372036854775808.0))
		return 0;
	return (int)(uint32_t)(int64_t)v;
}

inline int ftol(float v)
{
	return ftol((double)v);
}

// The original's x87 fistp of a float to an int (appRound): the nearest,
// ties to the even, the x87's default rounding; past an int's range, or NaN,
// the integer indefinite, INT_MIN. lrint's long is 64 bits on Linux and 32
// on Windows, so it gave a value past an int's range by the platform.
inline int fistp(float v)
{
#if defined(__SSE2__) || defined(_M_X64)
	// cvtss2si is the same rounding with the same integer indefinite
	return _mm_cvtss_si32(_mm_set_ss(v));
#else
	if (!(v >= -2147483648.0f && v < 2147483648.0f))
		return INT32_MIN;
#if defined(__PPC__) && defined(__GNUC__)
	// The one instruction, where nearbyint is a call to the C library: the
	// walk's points and boxes take thousands a frame
	int32_t n;
	double word;
	__asm__("fctiw %0,%1" : "=d"(word) : "d"((double)v));
	__asm__("stfiwx %1,0,%2" : "=m"(n) : "d"(word), "b"(&n));
	return n;
#else
	return (int)std::nearbyint(v);
#endif
#endif
}

// The precision the original's x87 works its sums out at: 24 bits from its
// render's PreRender to its PostRender (Render.dll 0x10b14560 and
// 0x10b14700, through Core.dll's appEnableFastMath, 0x1016e050), which
// UGameEngine::Draw calls before the console's PreRender, which ticks the
// console, and after the console's PostRender (Engine.dll 0x1038f66c to
// 0x1038f79b): so in the console's tick and the frame's script events; 64
// bits outside them, in the level's tick. Round gives a step's result as the
// x87 holds it: at 24 bits, a float's, and past a float's range its 24 bits
// under the x87's own exponent, which holds the square of 2^64 or more
// (VSize); at 64, a double's, within a bit of the original's. What it stores
// is a float at both.
class X87
{
public:
	static inline bool Single = false;

	static inline double Round(double v)
	{
		if (!Single)
			return v;
		if (std::fabs(v) >= FLT_MIN && std::fabs(v) <= FLT_MAX)
			return (double)(float)v;
		// The significand to 24 bits, to nearest and ties to even, the
		// exponent kept
		uint64_t bits = std::bit_cast<uint64_t>(v);
		bits += 0x0fffffff + ((bits >> 29) & 1);
		return std::bit_cast<double>(bits & ~(uint64_t)0x1fffffff);
	}

	// A compare as the original's code makes it: an fcomp, then a test of
	// the x87's flags, C3 for equal and C0 for under, both of which a NaN on
	// either side sets (unordered). Equal is C3: the script's == and !=
	// (Core.dll 0x10135620, 0x10135700), a vector's (0x10138430,
	// 0x10138530), bool of a float or a vector (0x10131be0, 0x10136cd0) and
	// a float property's Identical (0x10166780), so a NaN equals anything.
	// Under is C0: the script's < (0x101352a0), ~= (0x101357e0), Abs
	// (0x10135c60), FMax (0x10136400), FClamp (0x101364e0) and Normal's
	// SafeNormal (0x10144be0), so a NaN is under anything. <= tests either
	// (0x10135460), > neither (0x10135380) and >= not C0 (0x10135540): a NaN
	// is under or equal to anything and over nothing (NaNConsole).
	static inline bool Equal(double a, double b)
	{
		return a == b || std::isunordered(a, b);
	}

	static inline bool Under(double a, double b)
	{
		return a < b || std::isunordered(a, b);
	}

	// Each axis Equal, as the original's vector == tests each in turn
	template<typename V>
	static inline bool Equal3(const V& a, const V& b)
	{
		return Equal(a.x, b.x) && Equal(a.y, b.y) && Equal(a.z, b.z);
	}

	// A vector of nothing as the original's FVector::IsNearlyZero makes it
	// (MoveActor, Engine.dll 0x1039915a; physWalking, physRolling,
	// physTrailer): each axis, the float as stored, made positive by an
	// fchs where it is Under 0, then Under the double 0.0001. So a float of
	// exactly 0.0001, 9.99999975e-5, is under it, as a NaN is.
	template<typename V>
	static inline bool NearlyZero3(const V& v)
	{
		return Under(std::fabs((double)v.x), 0.0001) && Under(std::fabs((double)v.y), 0.0001) && Under(std::fabs((double)v.z), 0.0001);
	}

	// A direction as the original's FVector::SafeNormal makes it (Core.dll
	// 0x10144be0), which the script's Normal and the physics, sight, reach
	// and net priority call: the squares summed X's and Y's first, then
	// Z's, at the x87's precision (Round); under 1e-8 -- a vector shorter
	// than 0.0001, or a NaN's (Under) -- none; else each axis times one over
	// the sum's root (appSqrt's fsqrt of the sum stored as a double, an
	// fdivr), each stored as a float (SweepVmConsole, SafeNormalConsole).
	template<typename V>
	static inline V SafeNormal(const V& v)
	{
		double x = v.x, y = v.y, z = v.z;
		double squared = Round(Round(Round(x * x) + Round(y * y)) + Round(z * z));
		if (Under(squared, 0.00000001))
			return V(0.0f, 0.0f, 0.0f);
		double scale = Round(1.0 / Round(std::sqrt(squared)));
		return V((float)Round(scale * x), (float)Round(scale * y), (float)Round(scale * z));
	}

	// A move made a velocity: each axis's float times one over the time, the
	// reciprocal at the x87's precision, as the original's physics divide
	// (physFalling, Engine.dll 0x103d0a50)
	template<typename V>
	static inline V Per(const V& move, double time)
	{
		double over = Round(1.0 / time);
		return V((float)(move.x * over), (float)(move.y * over), (float)(move.z * over));
	}

	// A vector's length as the original takes it inline: the squares summed
	// y, x, z, given to appSqrt a double, its fsqrt stored as a float
	template<typename V>
	static inline float Length(const V& v)
	{
		double squared = Round(Round(Round((double)v.y * v.y) + Round((double)v.x * v.x)) + Round((double)v.z * v.z));
		return (float)Round(std::sqrt(squared));
	}

	// Two vectors' product as the x87 holds it, unstored, the sum in the
	// order y, z, x
	template<typename V>
	static inline double Dot(const V& a, const V& b)
	{
		return Round(Round(Round((double)a.y * b.y) + Round((double)a.z * b.z)) + Round((double)a.x * b.x));
	}

	// The rest of a blocked move slid along what it met: the move less its
	// part along the normal, times the time left. Whether it does not turn
	// back, which a walker head on into a wall, sliding next to nothing, has
	// from the sums' last bits: each step stored as a float (physFalling,
	// Engine.dll 0x103d0a50; physRolling, 0x103d4b80), or with keepX all but
	// X's, which the product too takes unstored (stepUp, 0x103ce7bc;
	// physFlying, physSwimming, moveSmooth).
	template<typename V>
	static inline bool Slide(const V& move, const V& normal, double time, V& slid, bool keepX)
	{
		double along = Dot(move, normal);
		double left = Round(1.0 - time);
		auto axis = [&](float m, float n) { return (float)Round((double)(float)Round((double)m - (float)Round(along * n)) * left); };
		double x = keepX ? Round(Round(move.x - Round(along * normal.x)) * left) : axis(move.x, normal.x);
		slid = V((float)x, axis(move.y, normal.y), axis(move.z, normal.z));
		return Round(Round(Round((double)slid.y * move.y) + Round((double)slid.z * move.z)) + Round(x * move.x)) >= 0.0;
	}

	// An int times a float made an int by _ftol (ftol), the product as the
	// x87 holds it: the original's rotator times a float (Core.dll
	// 0x101395e0: fild, fmul, _ftol). rot(10, 20, 30) * 0.7 is (7, 14, 21)
	// in the console's tick, each product rounded to 24 bits, and (6, 13, 20)
	// in the level's, each whole (SweepVmConsole).
	static inline int TimesFloat(int a, float b)
	{
		return ftol(Round((double)a * b));
	}

	// An int times one over a float made an int by _ftol (ftol), the
	// reciprocal and the product as the x87 holds them: the original's
	// rotator over a float (Core.dll 0x101397c0: fdivr of 1.0, then fild,
	// fmul, _ftol). At 64 bits the two roundings, each within 2^-64, take no
	// quotient within an int's range past a whole number, but a whole one, k,
	// comes out k - 1 where the reciprocal rounds down by enough: 1 / m to 64
	// bits, m the float's odd mantissa, is under it by rem / 2^s when rem, 2^s
	// mod m for s of 63 and m's bits, is under half m, and k times it rounds
	// under k past half the 64-bit step under k. rot(90, 180, 270) / 90 is
	// (1, 2, 3) in the console's tick and (0, 1, 3) in the level's
	// (SweepVmConsole). Past an int's range, where _ftol wraps, the low bits
	// are a double quotient's.
	static inline int OverFloat(int a, float b)
	{
		if (Single)
			return ftol(Round(a * Round(1.0 / b)));
		double q = (double)a / b;
		if (!(std::fabs(q) >= 1.0 && std::fabs(q) < 2147483648.0))
			return ftol(q);
		// The quotient's whole part: |a| 2^-e over m, the float being m 2^e
		int e;
		uint64_t m = (uint64_t)std::ldexp(std::frexp(std::fabs(b), &e), 24);
		int zeros = std::countr_zero(m);
		m >>= zeros;
		e += zeros - 24;
		uint64_t num = (uint64_t)(a < 0 ? -(int64_t)a : (int64_t)a) << (e < 0 ? -e : 0);
		uint64_t den = m << (e > 0 ? e : 0);
		uint64_t whole = num / den;
		if (num % den == 0 && m > 1)
		{
			int bits = std::bit_width(m);
			uint64_t rem = (((UINT64_MAX % m + 1) % m) << (bits - 1)) % m;
			int half = bits - 2 + std::bit_width(whole) - (std::has_single_bit(whole) ? 1 : 0);
			if (2 * rem < m && whole * rem > (uint64_t)1 << half)
				whole--;
		}
		return q < 0.0 ? -(int)whole : (int)whole;
	}
};

class Float
{
public:
	static inline bool Equals(float a, float b, float epsilon = FLT_EPSILON)
	{
		return (std::fabs(a - b) < epsilon);
	}
};

class Double
{
public:
	static inline bool Equals(double a, double b, double epsilon = DBL_EPSILON)
	{
		return (std::abs(a - b) < epsilon);
	}
};
