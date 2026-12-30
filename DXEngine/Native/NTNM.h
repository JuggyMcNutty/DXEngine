#pragma once

#include "Packages/Core/UObject.h"

// The Nameless Mod's natives (TNMFU.dll, TNMNative.dll, TNMSaveBugHotfix.dll;
// dx-reverse-info tnmnative-dll.md)
class NTNM
{
public:
	static void RegisterFunctions();

	// TNMFU
	static void AssertUIHook(UObject* Self);
	static void ApplyScaling(UObject* Self);
	static void GetFreeHDSpace(UObject* Self, int& ReturnValue);
	static void AssertTraceTextureHook(UObject* Self);
	static void FixedTraceTexture(UObject* Self, UObject* BaseClass, UObject*& Actor, NameString& texName, NameString& texGroup, int& flags, vec3& HitLoc, vec3& HitNorm, const vec3& End, std::optional<vec3> Start, std::optional<vec3> Extent);
	static void PatchUnlitSurfaces(UObject* Self);

	// TNMSaveBugHotfix
	static void Install(UObject* Self);
	static void Installed(UObject* Self, BitfieldBool& ReturnValue);
	static void Uninstall(UObject* Self);

	// TNMNative
	static void AssertHook(UObject* Self);
	static void ConfigureSound(UObject* Self, std::optional<bool> bEnabled, std::optional<float> volumeMult, std::optional<float> radiusMult, std::optional<float> pitchMult);
	static void GetYear(UObject* Self, int& ReturnValue);
	static void GetMonth(UObject* Self, int& ReturnValue);
	static void GetDate(UObject* Self, int& ReturnValue);
	static void GetDayOfWeek(UObject* Self, int& ReturnValue);
	static void GetHour(UObject* Self, int& ReturnValue);
	static void GetMinute(UObject* Self, int& ReturnValue);
	static void GetSecond(UObject* Self, int& ReturnValue);
	static void fOpen(UObject* Self, const std::string& fileName);
	static void fClose(UObject* Self);
	static void fLog(UObject* Self, const std::string& line);
	static void regex_search(UObject* Self, const std::string& str, const std::string& regex, std::string& match);
	static void regex_match(UObject* Self, const std::string& str, const std::string& regex, BitfieldBool& ReturnValue);
	static void regex_replace(UObject* Self, const std::string& str, const std::string& regex, const std::string& replacement, std::string& ReturnValue);
	static void subgroup_search(UObject* Self, int n, std::string& ReturnValue);
	static void subgroup_match(UObject* Self, int n, std::string& ReturnValue);
	static void Execute(UObject* Self, const std::string& code, std::string& ReturnValue);
	static void ChangeRenderer(UObject* Self);
	static void UpdateUIRes(UObject* Self);
	static void IteratorTest(UObject* Self, int c, int& n);
	static void LogInfo(UObject* Self, UObject* gc);
	static void TestReflection1(UObject* Self, UObject* lookup);
	static void TestReflection2(UObject* Self, UObject* targetObj, const NameString& targetFn, UObject* readObj, const NameString& params);
	static void TestLisp(UObject* Self);
};
