
#include "Precomp.h"
#include "Lockstep.h"
#include "Engine.h"
#include "GC/GC.h"
#include "Package/Package.h"
#include "Packages/Core/Properties/UBoolProperty.h"
#include "Packages/Core/Properties/UStructProperty.h"
#include "Packages/Core/UClass.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Packages/Engine/Actors/Pawn/UPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Render/RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#include "Utils/Random.h"
#include "VM/Frame.h"
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unordered_map>

bool Lockstep::On = false;
std::chrono::steady_clock::time_point Lockstep::Clock = std::chrono::steady_clock::time_point(std::chrono::seconds(1000));

std::chrono::system_clock::time_point Lockstep::Date()
{
	std::tm noon = {};
	noon.tm_year = 126;
	noon.tm_mday = 1;
	noon.tm_hour = 12;
	noon.tm_isdst = -1;
	static const auto date = std::chrono::system_clock::from_time_t(std::mktime(&noon));
	return date;
}

namespace
{
	FILE* Out = nullptr;
	int LevelTick = 0;
	int DumpNo = 0;
	bool Loaded = false;
	bool InLevel = false;

	struct Member
	{
		std::string Name;
		UProperty* Prop;
		size_t Offset;
		bool String;
	};

	struct Shadow
	{
		UClass* Class = nullptr;
		std::string Name;
		std::string State;
		Array<uint32_t> Values;
		int Seen = 0;
	};

	std::unordered_map<UClass*, Array<Member>> Layouts;
	std::unordered_map<UObject*, Shadow> Shadows;

	uint32_t Hash(const std::string& name)
	{
		uint32_t h = 2166136261u;
		for (char c : name)
		{
			if (c >= 'A' && c <= 'Z')
				c += 32;
			h = (h ^ (uint8_t)c) * 16777619u;
		}
		return h;
	}

	uint32_t SeedOf(const std::string& name)
	{
		return Hash(name) + (uint32_t)LevelTick * 2654435761u;
	}

	void AddMembers(UStruct* strct, const std::string& prefix, size_t base, Array<Member>& members)
	{
		for (UProperty* prop : strct->Properties)
		{
			// The engine's own words, most of a file's length
			if (prop->Name == "ObjectInternal" || prop->Name == "bTicked" || prop->Name == "CollisionTag")
				continue;
			for (int i = 0; i < prop->ArrayDimension; i++)
			{
				std::string name = prefix + prop->Name.ToString();
				if (prop->ArrayDimension > 1)
					name += "[" + std::to_string(i) + "]";
				size_t offset = base + prop->DataOffset.DataOffset + i * prop->ElementPitch();
				if (auto sub = UObject::TryCast<UStructProperty>(prop))
				{
					if (sub->Struct)
						AddMembers(sub->Struct, name + ".", offset, members);
					continue;
				}
				switch (prop->ValueType)
				{
				case ExpressionValueType::ValueByte:
				case ExpressionValueType::ValueInt:
				case ExpressionValueType::ValueBool:
				case ExpressionValueType::ValueFloat:
				case ExpressionValueType::ValueObject:
				case ExpressionValueType::ValueName:
				case ExpressionValueType::ValueString:
					members.push_back({ name, prop, offset, prop->ValueType == ExpressionValueType::ValueString });
					break;
				default:
					break;
				}
			}
		}
	}

	// The value as four bytes to tell a change by, and as text
	uint32_t Bits(const Member& m, const char* data)
	{
		const char* at = data + m.Offset;
		switch (m.Prop->ValueType)
		{
		case ExpressionValueType::ValueByte: return *(const uint8_t*)at;
		case ExpressionValueType::ValueBool: return static_cast<UBoolProperty*>(m.Prop)->GetBool(at) ? 1 : 0;
		case ExpressionValueType::ValueObject:
		{
			UObject* obj = *(UObject* const*)at;
			return obj ? Hash(obj->Name.ToString()) ^ (uint32_t)((uintptr_t)obj >> 4) : 0;
		}
		case ExpressionValueType::ValueString: return Hash(m.Prop->PrintValue(at));
		case ExpressionValueType::ValueName: return Hash(((const NameString*)at)->ToString());
		default: { uint32_t v; std::memcpy(&v, at, 4); return v; }
		}
	}

	void Print(const Member& m, const char* data)
	{
		const char* at = data + m.Offset;
		switch (m.Prop->ValueType)
		{
		case ExpressionValueType::ValueByte: fprintf(Out, "%d", *(const uint8_t*)at); break;
		case ExpressionValueType::ValueInt: fprintf(Out, "%d", *(const int32_t*)at); break;
		case ExpressionValueType::ValueBool: fputs(static_cast<UBoolProperty*>(m.Prop)->GetBool(at) ? "1" : "0", Out); break;
		case ExpressionValueType::ValueFloat: { uint32_t v; std::memcpy(&v, at, 4); fprintf(Out, "%08x", v); break; }
		case ExpressionValueType::ValueObject:
		{
			UObject* obj = *(UObject* const*)at;
			fputs(obj ? obj->Name.ToString().c_str() : "None", Out);
			break;
		}
		case ExpressionValueType::ValueName: fputs(((const NameString*)at)->ToString().c_str(), Out); break;
		case ExpressionValueType::ValueString:
			for (char16_t c : *(const ScriptString*)at)
			{
				if (c < 32 || c > 126 || c == '\\')
					fprintf(Out, "\\%x;", (unsigned)c);
				else
					fputc((char)c, Out);
			}
			break;
		default: break;
		}
	}

	void DumpObject(UObject* obj)
	{
		auto& layout = Layouts[obj->Class];
		if (layout.empty())
		{
			AddMembers(obj->Class, "", 0, layout);
			// A name a class and a super of it both declare: the super's
			// marked ~1 on, the class's own coming last here
			for (size_t i = layout.size(); i-- > 0;)
			{
				int n = 0;
				for (size_t j = i; j-- > 0;)
				{
					if (NameString(layout[j].Name) == NameString(layout[i].Name))
						layout[j].Name += "~" + std::to_string(++n);
				}
			}
		}

		Shadow& shadow = Shadows[obj];
		bool fresh = shadow.Class != obj->Class || shadow.Seen != DumpNo - 1 || shadow.Name != obj->Name.ToString();
		if (fresh)
		{
			shadow.Class = obj->Class;
			shadow.Name = obj->Name.ToString();
			shadow.Values.assign(layout.size(), 0);
		}
		shadow.Seen = DumpNo;

		bool head = false;
		auto needHead = [&]()
		{
			if (!head)
				fprintf(Out, "%c %s %s\n", fresh ? '+' : '=', obj->Name.ToString().c_str(), obj->Class->Name.ToString().c_str());
			head = true;
		};

		std::string state = obj->StateFrame && obj->StateFrame->State ? obj->StateFrame->State->Name.ToString() : std::string("-");
		if (fresh || state != shadow.State)
		{
			needHead();
			fprintf(Out, " :State %s\n", state.c_str());
			shadow.State = state;
		}

		const char* data = static_cast<const char*>(obj->PropertyData.Data);
		for (size_t i = 0; i < layout.size(); i++)
		{
			uint32_t bits = Bits(layout[i], data);
			if (!fresh && bits == shadow.Values[i])
				continue;
			shadow.Values[i] = bits;
			needHead();
			fprintf(Out, " %s ", layout[i].Name.c_str());
			Print(layout[i], data);
			fputc('\n', Out);
		}
	}
}

void Lockstep::Start(const std::string& path)
{
	On = true;
	// The wider view, by choice, would show a cutscene's actors that the
	// original's leaves out
	HorPlusOff = true;
	Out = fopen(path.c_str(), "wb");
	if (!Out)
		Exception::Throw("--lockstep cannot write " + path);
	setvbuf(Out, nullptr, _IOFBF, 1 << 20);
}

float Lockstep::FrameTime()
{
	static bool begun = false;
	if (begun)
		Clock += std::chrono::microseconds(15625);
	begun = true;
	float step = Loaded ? 0.4f : 1.0f / 64.0f;
	Loaded = false;
	return step;
}

void Lockstep::MapLoad()
{
	if (!On)
		return;
	fputs("L\n", Out);
	Layouts.clear();
	Shadows.clear();
	// Each class's count its objects are named by begun again (lockstep.c)
	for (GCObject* object : GC::GetObjects(true))
	{
		if (UClass* cls = dynamic_cast<UClass*>(object))
			cls->ClassUnique = 0;
	}
	if (engine->render)
		engine->render->WorldCounter = 0;
	SetRandomState(Hash("load"));
	SetDrawRandomState(Hash("render"));
	LevelTick = 0;
	Loaded = true;
	InLevel = true;
	RandomDraws = 0;
}

void Lockstep::BeginLevel(ULevel* level, bool game)
{
	if (!On)
		return;
	if (game)
	{
		// A map's load has ended with its first tick
		if (LevelTick == 0)
			fprintf(Out, "R load %d\n", RandomDraws);
		LevelTick++;
	}
	SetRandomState(SeedOf("level"));
	InLevel = game;
}

void Lockstep::EndLevel(ULevel* level, bool game)
{
	if (!On)
		return;
	InLevel = false;
	SetRandomState(SeedOf("draw"));
	SetDrawRandomState(SeedOf("render"));
	if (!game || level->Actors.empty())
		return;
	DumpNo++;
	fprintf(Out, "T %d %d %d\n@ %s\n", LevelTick, (int)level->Actors.size(), (int)level->FirstDynamicActor, level->package->GetPackageName().ToString().c_str());
	DumpObject(level->Actors[0]);
	// With LOCKSTEP_DRAWN, when each zone was last seen, as it changes
	if (std::getenv("LOCKSTEP_DRAWN") && level->Model)
	{
		static float seen[64];
		for (size_t z = 0; z < 64 && z < level->Model->Zones.size(); z++)
		{
			if (seen[z] != level->Model->Zones[z].LastRenderTime)
				fprintf(Out, "D zone %d seen %.6f\n", (int)z, seen[z] = level->Model->Zones[z].LastRenderTime);
		}
	}
	for (size_t i = level->FirstDynamicActor; i < level->Actors.size(); i++)
	{
		if (level->Actors[i])
			DumpObject(level->Actors[i]);
	}
	for (GCObject* gcobj : GC::GetObjects(false))
	{
		UObject* obj = dynamic_cast<UObject*>(gcobj);
		if (obj && obj->Class && !obj->IsDefaultsObject() && (obj->Class->Name == "DeusExGoal" || obj->Class->Name == "DeusExNote"))
			DumpObject(obj);
	}
}

unsigned int Lockstep::BeginActor(UActor* actor)
{
	unsigned int kept = RandomState();
	RandomDraws = 0;
	Ticking = actor;
	SetRandomState(SeedOf(actor->Name.ToString()));
	// The mouth's next shape, which the audio writes by the real time its
	// voice has played: one of the tick's and the pawn's own instead, held six
	// ticks, in both engines
	if (UPawn* pawn = InLevel ? UObject::TryCast<UPawn>(actor) : nullptr)
	{
		if (PropOffsets_Pawn.nextPhoneme.Exists())
			pawn->nextPhoneme() = ScriptString(1, (char16_t)"AEFMOTUX"[(Hash(actor->Name.ToString()) + LevelTick / 6 * 2654435761u) >> 29]);
	}
	return kept;
}

void Lockstep::EndActor(UActor* actor, unsigned int kept)
{
	Ticking = nullptr;
	if (InLevel && RandomDraws)
		fprintf(Out, "R %s %d\n", actor->Name.ToString().c_str(), RandomDraws);
	RandomDraws = 0;
	SetRandomState(kept);
}

UActor* Lockstep::Ticking = nullptr;

void Lockstep::Filed(UActor* actor)
{
	static const std::string names = []
	{
		const char* value = std::getenv("LOCKSTEP_FILED");
		std::string s = value && *value ? "," + std::string(value) + "," : std::string();
		for (char& c : s)
			c = (char)std::tolower((unsigned char)c);
		return s;
	}();
	if (!InLevel || names.empty())
		return;
	std::string key = "," + actor->Name.ToString() + ",";
	for (char& c : key)
		c = (char)std::tolower((unsigned char)c);
	if (names.find(key) != std::string::npos)
		Note(actor, "filed at %.6f,%.6f,%.6f", actor->Location().x, actor->Location().y, actor->Location().z);
}

bool Lockstep::Tracing()
{
	static const char* name = std::getenv("LOCKSTEP_TRACE");
	if (!name || !*name)
		return false;
	return Ticking ? InLevel && Ticking->Name == name : !InLevel && !strcmp(name, "console");
}

bool Lockstep::Drawing(UActor* actor)
{
	static const char* name = std::getenv("LOCKSTEP_DRAWN");
	return On && name && *name && actor->Name == name;
}

int Lockstep::DrawnRow()
{
	static const char* row = std::getenv("LOCKSTEP_ROW");
	static const char* tick = std::getenv("LOCKSTEP_ROWTICK");
	return On && row && tick && LevelTick == std::atoi(tick) ? std::atoi(row) : -1;
}

void Lockstep::DrawnLine(const std::string& line)
{
	fprintf(Out, "D %s\n", line.c_str());
}

void Lockstep::Note(UObject* object, const char* format, ...)
{
	if (!On || (object && !InLevel))
		return;
	fprintf(Out, "V %s ", object ? object->Name.ToString().c_str() : "console");
	va_list args;
	va_start(args, format);
	vfprintf(Out, format, args);
	va_end(args);
	fputc('\n', Out);
}

void Lockstep::Event(UObject* object, const std::string& name)
{
	if (InLevel && name != "Tick" && name != "PlayerTick" && UObject::TryCast<UActor>(object))
	{
		fprintf(Out, "E %s %s\n", object->Name.ToString().c_str(), name.c_str());
		// LOCKSTEP_DRAWS: the numbers a map's load had drawn by each event
		static const bool draws = std::getenv("LOCKSTEP_DRAWS") != nullptr;
		if (draws && LevelTick == 0)
			fprintf(Out, "V %s after %d\n", object->Name.ToString().c_str(), RandomDraws);
		if (name == "HitWall" || name == "Landed" || name == "BumpWall" || name == "FootZoneChange" || name == "Bump")
		{
			UActor* a = static_cast<UActor*>(object);
			fprintf(Out, "V %s %s at %.6f,%.6f,%.6f going %.6f,%.6f,%.6f\n", a->Name.ToString().c_str(), name.c_str(), a->Location().x, a->Location().y, a->Location().z, a->Velocity().x, a->Velocity().y, a->Velocity().z);
		}
	}
}
