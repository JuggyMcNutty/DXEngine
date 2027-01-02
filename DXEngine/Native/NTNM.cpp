
#include "Precomp.h"
#include "NTNM.h"
#include "NActor.h"
#include "Engine.h"
#include "VM/NativeFunc.h"
#include "VM/Frame.h"
#include "VM/Iterator.h"
#include "Package/PackageManager.h"
#include "Packages/TNM/UTNM.h"
#include "Utils/File.h"
#include "Utils/Logger.h"
#include <ctime>
#include <limits>

void NTNM::RegisterFunctions()
{
	RegisterVMNativeFunc_0("KentiesUIFix", "AssertHook", &NTNM::AssertUIHook, 0);
	RegisterVMNativeFunc_0("KentiesUIFix", "ApplyScaling", &NTNM::ApplyScaling, 0);
	RegisterVMNativeFunc_1("tnmHDSpacefix", "GetFreeHDSpace", &NTNM::GetFreeHDSpace, 0);
	RegisterVMNativeFunc_0("tnmTraceTextureFix", "AssertTraceTextureHook", &NTNM::AssertTraceTextureHook, 0);
	RegisterVMNativeFunc_10("tnmTraceTextureFix", "TNMFixedTraceTexture", &NTNM::FixedTraceTexture, 0);
	RegisterVMNativeFunc_0("tnmUnlitFix", "PatchUnlitSurfaces", &NTNM::PatchUnlitSurfaces, 0);

	RegisterVMNativeFunc_0("TNMSaveBugHotfix", "Install", &NTNM::Install, 0);
	RegisterVMNativeFunc_1("TNMSaveBugHotfix", "Installed", &NTNM::Installed, 0);
	RegisterVMNativeFunc_0("TNMSaveBugHotfix", "Uninstall", &NTNM::Uninstall, 0);

	RegisterVMNativeFunc_0("tnmNativeHookObject", "AssertHook", &NTNM::AssertHook, 0);
	RegisterVMNativeFunc_4("tnmSoundModifier", "ConfigureSound", &NTNM::ConfigureSound, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetYear", &NTNM::GetYear, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetMonth", &NTNM::GetMonth, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetDate", &NTNM::GetDate, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetDayOfWeek", &NTNM::GetDayOfWeek, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetHour", &NTNM::GetHour, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetMinute", &NTNM::GetMinute, 0);
	RegisterVMNativeFunc_1("tnmTime", "GetSecond", &NTNM::GetSecond, 0);
	RegisterVMNativeFunc_1("tnmLog", "fOpen", &NTNM::fOpen, 3051);
	RegisterVMNativeFunc_0("tnmLog", "fClose", &NTNM::fClose, 3052);
	RegisterVMNativeFunc_1("tnmLog", "fLog", &NTNM::fLog, 3053);
	RegisterVMNativeFunc_3("tnmRegEx", "regex_search", &NTNM::regex_search, 3054);
	RegisterVMNativeFunc_2("tnmRegEx", "subgroup_search", &NTNM::subgroup_search, 3055);
	RegisterVMNativeFunc_3("tnmRegEx", "regex_match", &NTNM::regex_match, 3056);
	RegisterVMNativeFunc_4("tnmRegEx", "regex_replace", &NTNM::regex_replace, 3057);
	RegisterVMNativeFunc_2("tnmRegEx", "subgroup_match", &NTNM::subgroup_match, 3058);
	RegisterVMNativeFunc_2("tnmLisp", "Execute", &NTNM::Execute, 0);
	RegisterVMNativeFunc_0("tnmRendererChanger", "ChangeRenderer", &NTNM::ChangeRenderer, 0);
	RegisterVMNativeFunc_0("tnmUIfix", "UpdateUIRes", &NTNM::UpdateUIRes, 0);
	RegisterVMNativeFunc_2("TestIterator", "IteratorTest", &NTNM::IteratorTest, 0);
	RegisterVMNativeFunc_1("TestGC", "LogInfo", &NTNM::LogInfo, 0);
	RegisterVMNativeFunc_1("TestReflection", "TestReflection1", &NTNM::TestReflection1, 0);
	RegisterVMNativeFunc_4("TestReflection", "TestReflection2", &NTNM::TestReflection2, 0);
	RegisterVMNativeFunc_0("TestReflection", "TestLisp", &NTNM::TestLisp, 0);
}

void NTNM::AssertUIHook(UObject* Self)
{
	TNMHooks::Get().UIScale = true;
}

// The hook's own body, which stands in for PlayerPawnExt.PreRenderWindows: no
// script calls it
void NTNM::ApplyScaling(UObject* Self)
{
}

// Megabytes, of the disk the saves go to: the original's asks the disk of
// the folder it runs in, its save folder beside it
void NTNM::GetFreeHDSpace(UObject* Self, int& ReturnValue)
{
	std::error_code ec;
	std::filesystem::space_info info = std::filesystem::space(engine->packages->GetSaveFolderPath(), ec);
	if (ec)
		info = std::filesystem::space(engine->packages->GetSaveFolderPath().parent_path(), ec);
	ReturnValue = ec ? 0 : (int)std::min<uintmax_t>(info.free >> 20, (uintmax_t)std::numeric_limits<int>::max());
}

void NTNM::AssertTraceTextureHook(UObject* Self)
{
	TNMHooks::Get().TraceTexture = true;
}

void NTNM::FixedTraceTexture(UObject* Self, UObject* BaseClass, UObject*& Actor, NameString& texName, NameString& texGroup, int& flags, vec3& HitLoc, vec3& HitNorm, const vec3& End, std::optional<vec3> Start, std::optional<vec3> Extent)
{
	NActor::TraceTexture(Self, BaseClass, Actor, texName, texGroup, flags, HitLoc, HitNorm, End, Start, Extent);
}

// Every unlit surface's light map taken away, which TNM's render devices drew
// it with: DXEngine draws an unlit surface with none
void NTNM::PatchUnlitSurfaces(UObject* Self)
{
}

// The save's DeusExLevelInfo the level's own, not the first of any level
// left: DXEngine's always is (Engine::DeusExPreTravel)
static bool saveBugHotfix = false;

void NTNM::Install(UObject* Self)
{
	saveBugHotfix = true;
}

void NTNM::Installed(UObject* Self, BitfieldBool& ReturnValue)
{
	ReturnValue = saveBugHotfix;
}

void NTNM::Uninstall(UObject* Self)
{
	saveBugHotfix = false;
}

void NTNM::AssertHook(UObject* Self)
{
	TNMHooks::Get().Sound = true;
}

void NTNM::ConfigureSound(UObject* Self, std::optional<bool> bEnabled, std::optional<float> volumeMult, std::optional<float> radiusMult, std::optional<float> pitchMult)
{
	TNMHooks& hooks = TNMHooks::Get();
	hooks.SoundEnabled = bEnabled.value_or(hooks.SoundEnabled);
	hooks.Volume = volumeMult.value_or(hooks.Volume);
	hooks.Radius = radiusMult.value_or(hooks.Radius);
	hooks.Pitch = pitchMult.value_or(hooks.Pitch);
}

static std::tm LocalTime()
{
	std::time_t now = std::time(nullptr);
	std::tm local = {};
#ifdef WIN32
	localtime_s(&local, &now);
#else
	localtime_r(&now, &local);
#endif
	return local;
}

void NTNM::GetYear(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_year + 1900; }
void NTNM::GetMonth(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_mon + 1; }
void NTNM::GetDate(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_mday; }
void NTNM::GetDayOfWeek(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_wday; }
void NTNM::GetHour(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_hour; }
void NTNM::GetMinute(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_min; }
void NTNM::GetSecond(UObject* Self, int& ReturnValue) { ReturnValue = LocalTime().tm_sec; }

// By its name alone in the engine's own folder, by choice, where the
// original's is in the folder it runs in
void NTNM::fOpen(UObject* Self, const std::string& fileName)
{
	UTNMLog* log = UObject::Cast<UTNMLog>(Self);
	std::filesystem::path name = std::filesystem::path(convert_path_separators(fileName)).filename();
	log->File.close();
	log->File.clear();
	if (name.empty() || name == "." || name == "..")
		return;
	log->File.open(Directory::engineUserDir() / name, std::ios::out | std::ios::trunc);
}

void NTNM::fClose(UObject* Self)
{
	UObject::Cast<UTNMLog>(Self)->File.close();
}

void NTNM::fLog(UObject* Self, const std::string& line)
{
	UTNMLog* log = UObject::Cast<UTNMLog>(Self);
	if (log->File.is_open())
		log->File << line << std::endl;
}

// Perl's syntax through Boost there, ECMAScript's here: alike in what TNM's
// patterns hold. One that is not valid matches nothing and is logged, by
// choice, fatal in the original.
static bool Compile(std::regex& regex, const std::string& pattern)
{
	try
	{
		regex.assign(pattern, std::regex::ECMAScript);
		return true;
	}
	catch (const std::regex_error& e)
	{
		LogMessage("tnmRegEx: '" + pattern + "': " + e.what());
		return false;
	}
}

static void KeepGroups(const std::smatch& match, std::vector<std::string>& groups)
{
	groups.clear();
	for (const auto& group : match)
		groups.push_back(group.str());
}

class TNMRegExIterator : public Iterator
{
public:
	TNMRegExIterator(UTNMRegEx* owner, const std::string& text, const std::string& pattern, std::string* match) : Owner(owner), Text(text), Match(match)
	{
		Valid = Compile(Regex, pattern);
		At = Text.cbegin();
		Owner->Searching = true;
	}

	bool Next() override
	{
		std::smatch found;
		if (Valid && !Ended && std::regex_search(At, Text.cend(), found, Regex, At == Text.cbegin() ? std::regex_constants::match_default : std::regex_constants::match_prev_avail))
		{
			KeepGroups(found, Owner->Found);
			*Match = found[0].str();
			At = found[0].second;
			// An empty match once where it is, the original's without end
			if (found[0].length() == 0)
			{
				if (At == Text.cend())
					Ended = true;
				else
					++At;
			}
			return true;
		}
		Owner->Searching = false;
		return false;
	}

	void Mark(GCMarker& marker) override
	{
		marker.MarkConst(Owner);
	}

private:
	UTNMRegEx* Owner;
	std::string Text;
	std::string* Match;
	std::regex Regex;
	std::string::const_iterator At;
	bool Valid = false;
	bool Ended = false;
};

void NTNM::regex_search(UObject* Self, const std::string& str, const std::string& regex, std::string& match)
{
	Frame::CreatedIterator = std::make_unique<TNMRegExIterator>(UObject::Cast<UTNMRegEx>(Self), str, regex, &match);
}

void NTNM::regex_match(UObject* Self, const std::string& str, const std::string& regex, BitfieldBool& ReturnValue)
{
	UTNMRegEx* self = UObject::Cast<UTNMRegEx>(Self);
	std::regex compiled;
	std::smatch match;
	ReturnValue = false;
	self->Matched.clear();
	if (Compile(compiled, regex) && std::regex_match(str, match, compiled))
	{
		KeepGroups(match, self->Matched);
		ReturnValue = true;
	}
}

void NTNM::regex_replace(UObject* Self, const std::string& str, const std::string& regex, const std::string& replacement, std::string& ReturnValue)
{
	std::regex compiled;
	ReturnValue = Compile(compiled, regex) ? std::regex_replace(str, compiled, replacement) : str;
}

void NTNM::subgroup_search(UObject* Self, int n, std::string& ReturnValue)
{
	UTNMRegEx* self = UObject::Cast<UTNMRegEx>(Self);
	ReturnValue = self->Searching && n >= 0 && (size_t)n < self->Found.size() ? self->Found[n] : std::string();
}

void NTNM::subgroup_match(UObject* Self, int n, std::string& ReturnValue)
{
	UTNMRegEx* self = UObject::Cast<UTNMRegEx>(Self);
	ReturnValue = n >= 0 && (size_t)n < self->Matched.size() ? self->Matched[n] : std::string();
}

// Nothing is left of it in TNM 2's DLL (0x10005910)
void NTNM::Execute(UObject* Self, const std::string& code, std::string& ReturnValue)
{
	ReturnValue.clear();
}

// Starts a TNM.exe with TNM 1's inis, which TNM 2 has not; no script calls it
void NTNM::ChangeRenderer(UObject* Self)
{
	LogUnimplemented("tnmRendererChanger.ChangeRenderer");
}

void NTNM::UpdateUIRes(UObject* Self)
{
	LogUnimplemented("tnmUIfix.UpdateUIRes");
}

class TNMTestIterator : public Iterator
{
public:
	TNMTestIterator(int count, int* n) : Count(count), N(n) { *N = 0; }
	bool Next() override { return ++*N <= Count; }

private:
	int Count;
	int* N;
};

void NTNM::IteratorTest(UObject* Self, int c, int& n)
{
	Frame::CreatedIterator = std::make_unique<TNMTestIterator>(c, &n);
}

// The developers' tests, which nothing in the game spawns
void NTNM::LogInfo(UObject* Self, UObject* gc) { LogUnimplemented("TestGC.LogInfo"); }
void NTNM::TestReflection1(UObject* Self, UObject* lookup) { LogUnimplemented("TestReflection.TestReflection1"); }
void NTNM::TestReflection2(UObject* Self, UObject* targetObj, const NameString& targetFn, UObject* readObj, const NameString& params) { LogUnimplemented("TestReflection.TestReflection2"); }
void NTNM::TestLisp(UObject* Self) {}
