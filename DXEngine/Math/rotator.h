#pragma once

#include "mat.h"
#include "floating.h"

class Rotator
{
public:
	Rotator() = default;
	Rotator(int pitch, int yaw, int roll) : Pitch(pitch), Yaw(yaw), Roll(roll) { }

	int Pitch;
	int Yaw;
	int Roll;

	float PitchDegrees() const { return (Pitch & 0xffff) * (360.0f / 65536.0f); }
	float YawDegrees() const { return (Yaw & 0xffff) * (360.0f / 65536.0f); }
	float RollDegrees() const { return (Roll & 0xffff) * (360.0f / 65536.0f); }

	Rotator& operator+=(const Rotator& b) { Pitch += b.Pitch; Yaw += b.Yaw; Roll += b.Roll; return *this; }
	Rotator& operator-=(const Rotator& b) { Pitch -= b.Pitch; Yaw -= b.Yaw; Roll -= b.Roll; return *this; }

	Rotator& operator*=(float scale) { Pitch = ftol(Pitch * scale); Yaw = ftol(Yaw * scale), Roll = ftol(Roll * scale); return *this; }
	Rotator& operator/=(float scale) { Pitch = ftol(Pitch / scale); Yaw = ftol(Yaw / scale), Roll = ftol(Roll / scale); return *this; }

	static int TurnToShortest(int from, int to, int speed)
	{
		from = from & 0xffff;
		to = to & 0xffff;

		if (from > to)
		{
			if (from - to < 0x8000)
				return (from - std::min((from - to), speed)) & 0xffff;
			else
				return (from + std::min((to + 0x10000 - from), speed)) & 0xffff;
		}
		else
		{
			if (to - from < 0x8000)
				return (from + std::min((to - from), speed)) & 0xffff;
			else
				return (from - std::min((from + 0x10000 - to), speed)) & 0xffff;
		}
	}

	static int TurnToFixed(int from, int to, int direction)
	{
		from = from & 0xffff;
		to = to & 0xffff;

		if (direction > 0)
		{
			if (from > to)
				return (from + std::min(direction, to - from + 0x10000)) & 0xffff;
			else
				return (from + std::min(direction, to - from)) & 0xffff;
		}
		else
		{
			if (from < to)
				return (from + std::max(direction, to - from - 0x10000)) & 0xffff;
			else
				return (from + std::max(direction, to - from)) & 0xffff;
		}
	}

	// The original's (Core.dll FVector::Rotation, RotatorConsole): the
	// angles scaled by 65535 over a turn, not 65536, truncated, unwrapped
	static Rotator FromVector(const vec3& v)
	{
		// In doubles, as the original's, each product at the x87's precision
		const double scale = 65535.0 / (2.0 * 3.14159265358979323846);
		double x = v.x, y = v.y, z = v.z;
		Rotator rotation;
		rotation.Yaw = (int)X87::Round(std::atan2(y, x) * scale);
		double across = X87::Round(std::sqrt(X87::Round(X87::Round(x * x) + X87::Round(y * y))));
		rotation.Pitch = (int)X87::Round(std::atan2(z, across) * scale);
		rotation.Roll = 0;
		return rotation;
	}
};

inline Rotator operator+(const Rotator& a, const Rotator& b) { return Rotator(a.Pitch + b.Pitch, a.Yaw + b.Yaw, a.Roll + b.Roll); }
inline Rotator operator-(const Rotator& a, const Rotator& b) { return Rotator(a.Pitch - b.Pitch, a.Yaw - b.Yaw, a.Roll - b.Roll); }
inline Rotator operator*(const Rotator& a, float scale) { return Rotator(ftol(a.Pitch * scale), ftol(a.Yaw * scale), ftol(a.Roll * scale)); }
inline Rotator operator*(float scale, const Rotator& b) { return Rotator(ftol(b.Pitch * scale), ftol(b.Yaw * scale), ftol(b.Roll * scale)); }
inline Rotator operator/(const Rotator& a, float scale) { return Rotator(ftol(a.Pitch / scale), ftol(a.Yaw / scale), ftol(a.Roll / scale)); }
inline Rotator operator/(float scale, const Rotator& b) { return Rotator(ftol(b.Pitch / scale), ftol(b.Yaw / scale), ftol(b.Roll / scale)); }
// The script's == and != (Core.dll's execEqualEqual_RotatorRotator,
// RotatorConsole): every bit of each angle, a whole turn apart not equal.
// The engine's own comparisons below take the angles a turn apart as one.
inline bool identical(const Rotator& a, const Rotator& b) { return a.Pitch == b.Pitch && a.Yaw == b.Yaw && a.Roll == b.Roll; }
inline bool operator==(const Rotator& a, const Rotator& b) { return (uint16_t)a.Pitch == (uint16_t)b.Pitch && (uint16_t)a.Yaw == (uint16_t)b.Yaw && (uint16_t)a.Roll == (uint16_t)b.Roll; }
inline bool operator!=(const Rotator& a, const Rotator& b) { return (uint16_t)a.Pitch != (uint16_t)b.Pitch || (uint16_t)a.Yaw != (uint16_t)b.Yaw || (uint16_t)a.Roll != (uint16_t)b.Roll; }

inline Rotator normalize(Rotator rot)
{
	int pitch = rot.Pitch & 0xffff;
	int roll = rot.Roll & 0xffff;
	int yaw = rot.Yaw & 0xffff;
	if (pitch > 32767) pitch -= 0x10000;
	if (roll > 32767) roll -= 0x10000;
	if (yaw > 32767) yaw -= 0x10000;
	return { pitch, yaw, roll };
}
