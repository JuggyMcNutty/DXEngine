
#include "Precomp.h"
#include "Iterator.h"
#include "Native/NHX.h"
#include "Packages/TNM/UTNM.h"
#include "Packages/RF/RFGame.h"
#include "GC/ObjectTable.h"
#include "Packages/Core/UClass.h"
#include "Utils/File.h"
#include "Utils/StrTools.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Engine.h"
#include "Package/PackageManager.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"

#include <algorithm>

// The slots of the level's actors that pass test, rebuilt only when the
// actor list has changed. The actor iterators tested every actor in the level
// for its class -- Liberty Island has ~2,500 -- at a cache miss each on the
// handheld.
template<typename Key, typename Test>
static const Array<int>& ActorSlots(std::map<Key, ULevelBase::ClassSlots>& indexes, ULevel* level, Key key, Test test)
{
	ULevelBase::ClassSlots& index = indexes[key];
	if (index.Version != level->ActorsVersion)
	{
		index.Slots.clear();
		const Array<UActor*>& actors = level->Actors;
		for (size_t i = 0; i < actors.size(); i++)
		{
			if (actors[i] && test(actors[i]))
				index.Slots.push_back((int)i);
		}
		index.Version = level->ActorsVersion;
	}
	return index.Slots;
}

// The slots of actors whose class is the one given or extends it, by
// pointer, as the original's iterators test it (UObject::IsA, Core.dll
// 0x101155f0)
static const Array<int>& ActorSlotsOfClass(ULevel* level, UStruct* cls)
{
	return ActorSlots(level->ActorsByClass, level, cls, [&](UActor* actor) { return actor->IsA(cls); });
}

// The caller's own level, whose actors the original's iterators walk (the
// caller's XLevel): an actor of Entry, ticking under a map, iterates Entry's
static ULevel* LevelOf(UObject* caller)
{
	UActor* actor = UObject::TryCast<UActor>(caller);
	return actor && actor->XLevel() ? actor->XLevel() : engine->Level;
}

AllObjectsIterator::AllObjectsIterator(UObject* BaseClass, UObject** ReturnValue)
	: BaseClass(BaseClass), ReturnValue(ReturnValue)
{
}

// The object table by its slots, as the original's execAllObjects walks it
// (Core.dll 0x1013f1f0): its end read again at each step, so an object made
// in the loop at the end is reached, and one made in a freed slot behind it
// is not (bugs.md VM.45).
bool AllObjectsIterator::Next()
{
	while (index < ObjectTable::Size())
	{
		UObject* currentObject = ObjectTable::At(index++);

		// An object deleted (CriticalDelete) is gone to the script, as the
		// original's leaves the object table; a class's defaults object was
		// never in it.
		if (currentObject && !AnyFlags(currentObject->Flags, ObjectFlags::EliminateObject) && !currentObject->IsDefaultsObject() && currentObject->IsA(BaseClass))
		{
			*ReturnValue = currentObject;
			return true;
		}
	}
	*ReturnValue = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

AllActorsIterator::AllActorsIterator(UObject* Self, UObject* BaseClass, UObject** ReturnValue, NameString MatchTag)
	: BaseClass(BaseClass), ReturnValue(ReturnValue), MatchTag(MatchTag)
{
	Level = LevelOf(Self);
}

bool AllActorsIterator::Next()
{
	bool matchTag = !MatchTag.IsNone();

	const Array<UActor*>& actors = Level->Actors;
	const Array<int>& slots = ActorSlotsOfClass(Level, UObject::TryCast<UStruct>(BaseClass));
	for (auto it = std::lower_bound(slots.begin(), slots.end(), (int)index); it != slots.end(); ++it)
	{
		UActor* actor = actors[*it];
		index = (size_t)*it + 1;
		if (actor && (!matchTag || actor->Tag() == MatchTag))
		{
			*ReturnValue = actor;
			return true;
		}
	}
	index = actors.size();
	*ReturnValue = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

// The original's iterators walk the level's list at each step
// (AActor::execBasedActors and the rest): an actor spawned in reach during
// the body is reached, one destroyed is passed over, and the order is the
// level's. DXEngine's decided the actors at the start.
BasedActorsIterator::BasedActorsIterator(UActor* Caller, UObject* BaseClass, UObject** Actor) : Caller(Caller), BaseClass(BaseClass), Actor(Actor)
{
	Level = LevelOf(Caller);
}

bool BasedActorsIterator::Next()
{
	const Array<UActor*>& actors = Level->Actors;
	while (index < actors.size())
	{
		UActor* actor = actors[index++];
		if (actor && !actor->bDeleteMe() && actor->ActorBase() == Caller && actor->IsA(BaseClass))
		{
			*Actor = actor;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

// The original's ChildActors: every actor whose owner chain reaches the
// caller, the caller itself among them (AActor::IsOwnedBy starts at the
// actor), not its direct children alone.
ChildActorsIterator::ChildActorsIterator(UActor* Caller, UObject* BaseClass, UObject** Actor) : Caller(Caller), BaseClass(BaseClass), Actor(Actor)
{
	Level = LevelOf(Caller);
}

bool ChildActorsIterator::Next()
{
	const Array<UActor*>& actors = Level->Actors;
	while (index < actors.size())
	{
		UActor* actor = actors[index++];
		if (actor && !actor->bDeleteMe() && actor->IsOwnedBy(Caller) && actor->IsA(BaseClass))
		{
			*Actor = actor;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////
CycleActorsIterator::CycleActorsIterator(UObject* Self, UObject* BaseClass, UObject** Actor, int* outIndex) : BaseClass(UObject::TryCast<UStruct>(BaseClass)), Actor(Actor), outIndex(outIndex)
{
	Level = LevelOf(Self);
	size_t size = Level->Actors.size();
	position = (outIndex && *outIndex >= 0 && (size_t)*outIndex < size) ? (size_t)*outIndex : 0;
}

// Every NPC's CheckEnemyPresence cycles through the pawns this way each tick,
// and a scan of the level's actors for the next one cost a cache miss per
// actor -- about a sixth of the game tick on the handheld. The level keeps
// the slots holding each class asked for, rebuilt when its actor list
// changes, so each step jumps to the next such slot. The order, the lap and
// the indexes are the scan's.
bool CycleActorsIterator::Next()
{
	ULevel* level = Level;
	const Array<UActor*>& actors = level->Actors;
	size_t size = actors.size();
	if (!BaseClass || size == 0 || position >= size)
		return NextByScan();

	const Array<int>& slots = ActorSlotsOfClass(level, BaseClass);

	while (visited < size && !slots.empty())
	{
		// The next slot of the class after position, going round: the scan
		// would reach it after step more slots, the start's own slot last.
		auto it = std::upper_bound(slots.begin(), slots.end(), (int)position);
		size_t slot = (it != slots.end()) ? (size_t)*it : (size_t)slots.front();
		size_t step = (slot + size - position) % size;
		if (step == 0)
			step = size;
		if (visited + step > size)
			break;
		visited += step;
		position = slot;

		UActor* candidate = actors[slot];
		if (!candidate || candidate->bDeleteMe())
			continue;
		*Actor = candidate;
		if (outIndex)
			*outIndex = (int)position;
		return true;
	}
	visited = size;
	*Actor = nullptr;
	return false;
}

// No class, an empty level or a start past the end: the scan itself
bool CycleActorsIterator::NextByScan()
{
	const Array<UActor*>& actors = Level->Actors;
	size_t size = actors.size();
	while (BaseClass && size > 0 && visited < size)
	{
		visited++;
		position = (position + 1) % size;
		UActor* candidate = actors[position];
		if (!candidate || candidate->bDeleteMe())
			continue;

		if (candidate->IsA(BaseClass))
		{
			*Actor = candidate;
			if (outIndex)
				*outIndex = (int)position;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

RadiusActorsIterator::RadiusActorsIterator(UActor* Caller, UObject* BaseClass, UObject** Actor, float Radius, vec3 Location) : BaseClass(BaseClass), Actor(Actor), Radius(Radius), Location(Location)
{
	Level = LevelOf(Caller);
}

bool RadiusActorsIterator::Next()
{
	// Deus Ex's reaches each actor's own collision radius further, as the
	// original's does (Engine.dll 0x103e4fa0, dx-reverse-info engine-dll.md,
	// traces): its location strictly within Radius + CollisionRadius; the
	// level's list walked at each step, as the original walks it
	const Array<UActor*>& actors = Level->Actors;
	while (index < actors.size())
	{
		UActor* actor = actors[index++];
		if (!actor || actor->bDeleteMe() || !actor->IsA(BaseClass))
			continue;
		vec3 d = actor->Location() - Location;
		float reach = Radius + actor->CollisionRadius();
		if (dot(d, d) < reach * reach)
		{
			*Actor = actor;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

// The original's execTouchingActors (Engine.dll 0x103e4a00): the actor's
// Touching slots walked, each actor there of the class given, as the touches
// filled them -- a mover among them, which no overlap test of the actor's
// cylinder meets
TouchingActorsIterator::TouchingActorsIterator(UActor* Caller, UObject* BaseClass, UObject** outActor) : Caller(Caller), BaseClass(BaseClass), outActor(outActor)
{
}

bool TouchingActorsIterator::Next()
{
	while (index < UActor::TouchingArraySize)
	{
		UActor* actor = Caller->Touching()[index++];
		if (actor && !actor->bDeleteMe() && actor->IsA(BaseClass))
		{
			*outActor = actor;
			return true;
		}
	}
	*outActor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

static CollisionHitList DeusExMultiLineCheck(const vec3& start, const vec3& end, const vec3& extent, bool visibilityOnly);

// As the Deus Ex trace iterators: the original's MultiLineCheck from Start
// to End, every hit nearest first, the level's included as the LevelInfo,
// nothing past the first wall; BaseClass is not used (TraceConsole). Each
// hit where its check left it, as the original's give their FCheckResults'
// Locations (TraceActors 0x103e4dfc, TraceTexture 0x1036e746,
// TraceVisibleActors 0x1036ee8d), not the start moved along the line by its
// time.
TraceActorsIterator::TraceActorsIterator(UActor* SelfActor, UObject* BaseClass, UObject** Actor, vec3* HitLoc, vec3* HitNorm, const vec3& End, const vec3& Start, const vec3& Extent) : SelfActor(SelfActor), BaseClass(BaseClass), Actor(Actor), HitLoc(HitLoc), HitNorm(HitNorm), End(End), Start(Start), Extent(Extent)
{
	for (const CollisionHit& hit : DeusExMultiLineCheck(Start, End, Extent, false))
		tracedActors.push_back({ hit.Actor, hit.Location, hit.Normal });

	iterator = tracedActors.begin();
}

bool TraceActorsIterator::Next()
{
	if (iterator == tracedActors.end() || tracedActors.empty())
	{
		*Actor = nullptr;
		*HitLoc = vec3(0.0f);
		*HitNorm = vec3(0.0f);
		return false;
	}

	*Actor = iterator->tracedActor;
	*HitLoc = iterator->HitLoc;
	*HitNorm = iterator->HitNorm;
	iterator++;

	return *Actor;
}

/////////////////////////////////////////////////////////////////////////////

VisibleActorsIterator::VisibleActorsIterator(UActor* Caller, UObject* BaseClass, UObject** Actor, float Radius, const vec3& Location) : Caller(Caller), BaseClass(BaseClass), Actor(Actor), Radius(Radius), Location(Location)
{
	Level = LevelOf(Caller);
}

bool VisibleActorsIterator::Next()
{
	// Deus Ex's as the original's: not hidden, within the radius strictly, and
	// the line from the spot clear (FastTrace); the level's list walked at
	// each step, as the original walks it. The radius as the original's x87
	// tests it (Engine.dll 0x103e53bf to 0x103e5413), at its precision in the
	// tick the script runs in (X87): a radius of 0 -- a NaN too, to its C3
	// -- no limit; else the offset's squares summed Z's and Y's first, then
	// X's, strictly under the radius squared, so a negative radius reaches as
	// far as a positive one
	auto R = X87::Round;
	bool unlimited = X87::Equal(Radius, 0.0);
	double radiusSq = R((double)Radius * Radius);
	const Array<UActor*>& actors = Level->Actors;
	while (index < actors.size())
	{
		UActor* actor = actors[index++];
		if (!actor || actor->bDeleteMe() || actor->bHidden() || !actor->IsA(BaseClass))
			continue;
		if (!unlimited)
		{
			const vec3& at = actor->Location();
			double dx = R((double)at.x - Location.x);
			double dy = R((double)at.y - Location.y);
			double dz = R((double)at.z - Location.z);
			if (!(radiusSq > R(R(R(dz * dz) + R(dy * dy)) + R(dx * dx))))
				continue;
		}
		if (Caller->FastTrace(actor->Location(), Location))
		{
			*Actor = actor;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

// Deus Ex's as the original's (AActor::execVisibleCollidingActors): each
// colliding actor, movers too, whose location lies within the radius -- 1000
// for none --, of the class, passed over when hidden only if bIgnoreHidden
// asks, and with the line from the spot clear as it comes, as FastTrace asks
// it: UModel::FastLineCheck, the level's BSP with the movers' polygons in it.
// DXEngine's asked no line at all, so HurtRadius hurt through walls, and
// passed over the hidden unless asked not to.
VisibleCollidingActorsIterator::VisibleCollidingActorsIterator(UObject* Self, UObject* BaseClass, UObject** ReturnValue, float Radius, const vec3& Location, bool IgnoreHidden) : BaseClass(BaseClass), ReturnValue(ReturnValue), Radius(Radius), Location(Location), IgnoreHidden(IgnoreHidden)
{
	Level = LevelOf(Self);
	DeusEx = true;
	if (DeusEx)
		HitActors = Level->Collision.ActorRadiusCheck(Location, Radius != 0.0f ? Radius : 1000.0f);
	else
		HitActors = Level->Collision.CollidingActors(Location, Radius);
}

bool VisibleCollidingActorsIterator::Next()
{
	size_t size = HitActors.size();
	while (index < size)
	{
		UActor* actor = HitActors[index++];
		if (!actor || !actor->IsA(BaseClass))
			continue;
		if (DeusEx ? (IgnoreHidden && actor->bHidden()) || Level->Collision.TraceAnyHit(Location, actor->Location(), nullptr, false, true, false) : !(IgnoreHidden || !actor->bHidden()))
			continue;
		*ReturnValue = actor;
		return true;
	}
	*ReturnValue = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

ZoneActorsIterator::ZoneActorsIterator(UZoneInfo* zone, UObject* BaseClass, UObject** Actor) : Zone(zone), BaseClass(BaseClass), Actor(Actor)
{
	Level = LevelOf(zone);
}

bool ZoneActorsIterator::Next()
{
	// The level's list walked at each step, as the original walks it
	const Array<UActor*>& actors = Level->Actors;
	while (index < actors.size())
	{
		UActor* actor = actors[index++];
		if (actor && !actor->bDeleteMe() && actor->Region().Zone == Zone && actor->IsA(BaseClass))
		{
			*Actor = actor;
			return true;
		}
	}
	*Actor = nullptr;
	return false;
}

/////////////////////////////////////////////////////////////////////////////

// The original's MultiLineCheck under the two Deus Ex trace iterators: the
// hits as Deus Ex's trace orders them (TraceTester::Trace: the level's one
// hit, the line cut to 5 units past it, the actors along what is left,
// nearest first), the level's with the LevelInfo for its actor; up to 64 in
// all. Nothing beyond the first wall.
static CollisionHitList DeusExMultiLineCheck(const vec3& start, const vec3& end, const vec3& extent, bool visibilityOnly)
{
	// The extent's X is the cylinder's radius, as the original's
	// UPrimitive::LineCheck adds it to each actor's (Engine.dll 0x103d8af0)
	float radius = std::abs(extent.x);
	float height = std::abs(extent.z);

	CollisionHitList result;
	int count = 0;
	for (CollisionHit hit : engine->Level->Collision.Trace(start, end, height, radius, true, true, visibilityOnly))
	{
		if (count++ >= 64)
			break;
		if (!hit.Actor)
			hit.Actor = engine->LevelInfo;
		result.push_back(hit);
	}
	return result;
}

TraceTextureIterator::TraceTextureIterator(UObject* BaseClass, UObject** OutActor, NameString* TexName, NameString* TexGroup, int* Flags, vec3* HitLoc, vec3* HitNorm, const vec3& End, const vec3& Start, const vec3& Extent)
	: OutActor(OutActor), TexName(TexName), TexGroup(TexGroup), flags(Flags), HitLoc(HitLoc), HitNorm(HitNorm), End(End), Start(Start)
{
	m_CollList = DeusExMultiLineCheck(Start, End, Extent, false);
	m_Iterator = m_CollList.begin();
}

bool TraceTextureIterator::Next()
{
	if (m_Iterator == m_CollList.end())
	{
		*OutActor = nullptr;
		return false;
	}
	const CollisionHit& hit = *m_Iterator;
	++m_Iterator;

	// Every hit, in turn. A hit on the level gives the texture of the
	// surface hit, its group (the texture's outer) and the surface's
	// PolyFlags -- a filed mover's polygon's, where the node met is one
	// (BrushTracker) --; an actor, no texture and flags 0.
	*OutActor = hit.Actor;
	*HitLoc = hit.Location;
	*HitNorm = hit.Normal;
	UTexture* texture = nullptr;
	*flags = 0;
	if (TNMHooks::Get().TraceTexture || RFGameEngine::Active())
	{
		// The Nameless Mod's (TNMFU.dll 0x10003150) and RF's (RF.dll
		// 0x1000c410): the polygon crossed, a
		// mover's too, and no group for a texture in its package alone
		texture = HXFindTexture(engine->Level, engine->LevelInfo, hit, *flags);
		*TexName = texture ? texture->Name : NameString();
		*TexGroup = texture && texture->Outer() ? texture->Outer()->Name : NameString();
		return true;
	}
	if (hit.Actor == engine->LevelInfo && hit.Node)
	{
		// The node the line meets the level at, as the original's BSP check
		// gives it -- the head of the plane's coplanar nodes -- not the
		// polygon of them it crossed.
		const BspNode* node = hit.NodeHead ? hit.NodeHead : hit.Node;
		const BspSurface& surface = engine->Level->Collision.LineSurface(node->Surf);
		texture = surface.Material;
		*flags = surface.PolyFlags;
	}
	*TexName = texture ? texture->Name : NameString();
	if (texture && texture->Outer())
		*TexGroup = texture->Outer()->Name;
	else if (texture && texture->package)
		*TexGroup = texture->package->GetPackageName(); // a texture with no group: its package, the outer the original names
	else
		*TexGroup = NameString();
	return true;
}

/////////////////////////////////////////////////////////////////////////////

TraceVisibleActorsIterator::TraceVisibleActorsIterator(UObject* BaseClass, UObject** OutActor, vec3* HitLoc, vec3* HitNorm, const vec3& End, const vec3& Start, const vec3& Extent)
	: OutActor(OutActor), HitLoc(HitLoc), HitNorm(HitNorm), End(End), Start(Start)
{
	m_CollList = DeusExMultiLineCheck(Start, End, Extent, true);
	m_Iterator = m_CollList.begin();
}

bool TraceVisibleActorsIterator::Next()
{
	if (m_Iterator == m_CollList.end())
	{
		*OutActor = nullptr;
		return false;
	}
	const CollisionHit& hit = *m_Iterator;
	++m_Iterator;

	*OutActor = hit.Actor;
	*HitLoc = hit.Location;
	*HitNorm = hit.Normal;
	return true;
}

void AllObjectsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(BaseClass);
}

void AllActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(BaseClass);
}

void BasedActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(Caller);
	marker.MarkConst(BaseClass);
}

void ChildActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(Caller);
	marker.MarkConst(BaseClass);
}

void CycleActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(BaseClass);
}

void RadiusActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(BaseClass);
}

void TouchingActorsIterator::Mark(GCMarker& marker)
{
	marker.Mark(Caller);
	marker.Mark(BaseClass);
}

void TraceActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(SelfActor);
	marker.MarkConst(BaseClass);
	for (TraceInfo& t : tracedActors)
		marker.MarkConst(t.tracedActor);
}

void VisibleActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(Caller);
	marker.MarkConst(BaseClass);
}

void VisibleCollidingActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(BaseClass);
	for (UActor* a : HitActors)
		marker.MarkConst(a);
}

void ZoneActorsIterator::Mark(GCMarker& marker)
{
	marker.MarkConst(Zone);
	marker.MarkConst(BaseClass);
}

void TraceTextureIterator::Mark(GCMarker& marker)
{
	for (const CollisionHit& hit : m_CollList)
		marker.MarkConst(hit.Actor);
}

void TraceVisibleActorsIterator::Mark(GCMarker& marker)
{
	for (const CollisionHit& hit : m_CollList)
		marker.MarkConst(hit.Actor);
}
