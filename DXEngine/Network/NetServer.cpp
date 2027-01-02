
#include "Precomp.h"
#include "NetServer.h"
#include "Packages/HX/HXGame.h"
#include "NetChannel.h"
#include "NetClient.h"
#include "Package/Package.h"
#include "Package/PackageManager.h"
#include "Packages/Core/UClass.h"
#include "Packages/Core/UFunction.h"
#include "Packages/Core/Properties/UProperty.h"
#include "Packages/Engine/UPlayer.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Info/UGameInfo.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Collision/TopLevel/CollisionSystem.h"
#include "Math/coords.h"
#include "Utils/Logger.h"
#include "Utils/StrTools.h"
#include "VM/Frame.h"
#include "VM/ScriptCall.h"
#include "Engine.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace
{
	std::map<UObject*, NetConnection*> PlayerConnections;

	void Refuse(NetConnection* connection, const std::string& text)
	{
		connection->SendText(text);
		connection->FlushNet();
		connection->State = ConnectionState::Closed;
	}

	// A value DXEngine has no accessor for, found by name once; none when
	// the class has no such property.
	template<typename T>
	T* FindValue(UObject* obj, const char* name, UProperty*& prop, bool& looked)
	{
		if (!looked)
		{
			looked = true;
			for (UProperty* p : obj->PropertyData.Class->Properties)
			{
				if (p->Name == name)
					prop = p;
			}
		}
		return prop && obj->PropertyData.Size > prop->DataOffset.DataOffset ? static_cast<T*>(obj->PropertyData.Ptr(prop)) : nullptr;
	}

	// Deus Ex's: the distance within which the viewer has every pawn.
	float RelevantRadius(UActor* viewer)
	{
		static UProperty* prop = nullptr;
		static bool looked = false;
		float* value = FindValue<float>(viewer, "RelevantRadius", prop, looked);
		return value ? *value : 0.0f;
	}

	// The first of a player's extra views (a remote camera, say).
	UActor* AdditionalView(UPlayerPawn* player)
	{
		static UProperty* prop = nullptr;
		static bool looked = false;
		UActor** value = FindValue<UActor*>(player, "AdditionalViews", prop, looked);
		return value ? value[0] : nullptr;
	}

	bool IsOwnedBy(UActor* actor, UActor* owner)
	{
		for (UActor* a = actor; a; a = a->Owner())
		{
			if (a == owner)
				return true;
		}
		return false;
	}

	// Whether an actor matters to a client viewing from a place
	// (AActor::IsNetRelevantFor, dx-reverse-info/network.md, replication).
	bool IsNetRelevantFor(UActor* actor, UPlayerPawn* realViewer, UActor* viewer, const vec3& srcLocation)
	{
		if (actor->bAlwaysRelevant())
			return true;
		for (;;)
		{
			if (IsOwnedBy(actor, viewer) || IsOwnedBy(actor, realViewer))
				return true;
			vec3 toViewer = actor->Location() - viewer->Location();
			float distSq = dot(toViewer, toViewer);
			if (actor->AmbientSound())
			{
				float reach = 25.0f * (actor->SoundRadius() + 1);
				if (distSq < reach * reach * 0.3f)
					return true;
			}
			float radius = RelevantRadius(viewer);
			if (radius > 0.0f && actor->bIsPawn() && distSq < radius * radius)
				return true;

			// A pawn's weapon matters as the pawn does; under HX's game
			// engine its selected item too (UHXLevel::ActorCanSee, HX.dll
			// 0x100493b0)
			UPawn* owner = UObject::TryCast<UPawn>(actor->Owner());
			bool held = owner && owner->bIsPawn() && (static_cast<UActor*>(owner->Weapon()) == actor ||
				(HXGameEngine::Active() && static_cast<UActor*>(owner->SelectedItem()) == actor));
			if (!held)
				break;
			actor = owner;
			if (actor->bAlwaysRelevant())
				return true;
		}

		if ((actor->bHidden() || actor->bOnlyOwnerSee()) && !actor->bBlockPlayers() && !actor->AmbientSound())
			return false;

		// Otherwise in sight through the world: a pawn at its feet or eyes,
		// each line walked from the viewer's place to the actor's, as the
		// original's FastLineCheck takes them (Engine.dll 0x103a3312,
		// 0x103a3373)
		// HX's lines see through invisible, masked, translucent and
		// modulated surfaces (UHXModel::FastRepLineCheck)
		auto clear = [&](const vec3& end) { return HXGameEngine::Active() ? HXGameEngine::FastRepLineCheck(actor->XLevel(), end, srcLocation) : actor->FastTrace(end, srcLocation); };
		if (clear(actor->Location()))
			return true;
		UPawn* pawn = UObject::TryCast<UPawn>(actor);
		if (!pawn || !actor->bIsPawn())
			return false;
		return clear(actor->Location() + vec3(0.0f, 0.0f, pawn->EyeHeight()));
	}

	template<typename T>
	const T& SentValue(const uint8_t* sent, PropertyDataOffset offset)
	{
		return *reinterpret_cast<const T*>(sent + offset.DataOffset);
	}

	bool SentBool(const uint8_t* sent, PropertyDataOffset offset)
	{
		return (SentValue<uint32_t>(sent, offset) & offset.BitfieldMask) != 0;
	}

	// How much an actor is worth sending: the time since it last went, by
	// its NetPriority; a walking player the more for how far it has moved
	// from where the client last had it, both predicted ahead
	// (GetNetPriority).
	float GetNetPriority(UActor* actor, const uint8_t* sent, float time, float lag)
	{
		UPawn* pawn = UObject::TryCast<UPawn>(actor);
		if (pawn && pawn->bIsPlayer() && sent && !SentBool(sent, PropOffsets_Actor.bNetOwner) &&
			pawn->Weapon() == SentValue<UWeapon*>(sent, PropOffsets_Pawn.Weapon) &&
			(bool)pawn->bHidden() == SentBool(sent, PropOffsets_Actor.bHidden) && pawn->Physics() == PHYS_Walking)
		{
			vec3 now = pawn->Location() + pawn->Velocity() * (lag * 0.5f);
			vec3 then = SentValue<vec3>(sent, PropOffsets_Actor.Location) + SentValue<vec3>(sent, PropOffsets_Actor.Velocity) * (time + lag * 0.5f);
			time = 2.0f * length(now - then) / pawn->GroundSpeed() + time * 0.5f;
		}
		return time * actor->NetPriority();
	}

	struct ActorPriority
	{
		int Priority = 0;
		UActor* Actor = nullptr;
		NetActorChannel* Channel = nullptr;
	};

	// An actor's place in this tick's order: its worth, the more the nearer
	// it lies to where the client looks; an optional one far down.
	ActorPriority Prioritize(UActor* actor, const vec3& viewLocation, const vec3& viewDir, NetConnection* connection)
	{
		ActorPriority result;
		result.Actor = actor;
		result.Channel = connection->FindActorChannel(actor);
		float time = result.Channel ? (float)(connection->Driver->Time - result.Channel->LastUpdateTime) : connection->Driver->SpawnPrioritySeconds;
		vec3 dir = X87::SafeNormal(actor->Location() - viewLocation);
		float worth = GetNetPriority(actor, result.Channel ? result.Channel->Recent() : nullptr, time, connection->BestLag);
		// As the original's: the product as the x87 holds it, stored as a
		// float, then fistp, INT_MIN past an int's range -- as a client's
		// first second of stats can make it --, and an optional actor's
		// 100000 taken off as 32 bits wrap (Engine.dll 0x103a4458-0x103a4488;
		// bugs.md NET.45)
		float product = (float)(((double)dot(dir, viewDir) + 3.0) * worth * 65536.0);
		result.Priority = fistp(product);
		if (actor->bNetOptional())
			result.Priority = (int)((uint32_t)result.Priority - 100000u);
		return result;
	}
}

NetConnection* NetConnectionOfPlayer(UObject* player)
{
	auto it = PlayerConnections.find(player);
	return it != PlayerConnections.end() ? it->second : nullptr;
}

NetServerLevel::NetServerLevel(Package* level) : Level(level)
{
}

void NetServerLevel::BuildMasterMap(UObject* game)
{
	Packages = NetBuildMasterMap(Level, game);
}

NetServerLevel::~NetServerLevel()
{
	PlayerConnections.clear();
}

namespace
{
	void AddMasterPackage(Array<NetPackageMap::PackageInfo>& packages, Package* package)
	{
		for (const NetPackageMap::PackageInfo& info : packages)
		{
			if (info.Pkg == package)
				return;
		}
		if (((uint32_t)package->GetFlags() & (uint32_t)PackageFlags::ServerSideOnly) != 0)
			return;

		NetPackageMap::PackageInfo info;
		info.Pkg = package;
		info.Name = package->GetPackageName();
		info.Guid = package->GetGuidString();
		info.Flags = (uint32_t)package->GetFlags();
		info.File = package->GetPackageFilePath();
		std::error_code ec;
		info.FileSize = (int)fs::file_size(info.File, ec);
		info.LocalGeneration = (int)package->GetGenerations().size();
		// The other side's generation the server's own, as the original's
		// master map is left computed (UPackageMap::Compute); a client's
		// HAVE then gives its own
		info.RemoteGeneration = info.LocalGeneration;
		packages.push_back(info);

		for (const NameString& name : package->GetImportedPackages())
		{
			if (engine->packages->HasPackage(name))
				AddMasterPackage(packages, engine->packages->GetPackage(name));
		}
	}
}

Array<NetPackageMap::PackageInfo> NetBuildMasterMap(Package* level, UObject* game)
{
	Array<NetPackageMap::PackageInfo> packages;
	AddMasterPackage(packages, level);
	// The game engine's, as the Advanced Options may have left them
	// (Engine::GameEngineList)
	for (const std::string& name : engine->GameEngineList("ServerPackages"))
	{
		LogMessage("Server Package: " + name);
		if (!engine->packages->HasPackage(name))
		{
			LogMessage("   (not found)");
			continue;
		}
		Package* package = engine->packages->GetPackage(name);
		if (((uint32_t)package->GetFlags() & (uint32_t)PackageFlags::ServerSideOnly) != 0)
			LogMessage("   (server-side only)");
		AddMasterPackage(packages, package);
	}
	if (game && game->Class && game->Class->package)
		AddMasterPackage(packages, game->Class->package);

	// HX's packagemap hack (UHXGameEngine::BuildServerMasterMap, HX.dll
	// 0x1003f0e0): while a level loads from HX's run's folder, the entry of
	// that file announces the map's own, found by the package's name, with
	// that file's size and a generation of 1 on the other side -- a client
	// is sent the map, not the save, and the server counts only the map's
	// first generation of objects and names, which the conformed save keeps
	// at their indexes (bugs.md HX.7)
	if (HXGameEngine::Active() && !engine->hxFolderLevelFile.empty())
	{
		for (NetPackageMap::PackageInfo& info : packages)
		{
			if (!StrTools::equals_ignore_case(info.File, engine->hxFolderLevelFile))
				continue;
			const std::string name = info.Name.ToString();
			const std::string mapFile = engine->packages->MapExists(name) ? engine->packages->MapFilePath(name) : std::string();
			std::error_code ec;
			const uintmax_t size = mapFile.empty() ? 0 : fs::file_size(mapFile, ec);
			if (mapFile.empty())
				LogMessage("Warning: Failed to find package " + name + " for packagemap hack.");
			else if (ec)
				LogMessage("Warning: Failed to find suitable sized package " + name + " for packagemap hack.");
			else
			{
				info.File = mapFile;
				info.FileSize = (int)size;
				info.RemoteGeneration = 1;
			}
		}
	}
	return packages;
}

bool NetServerLevel::NotifyAcceptingConnection()
{
	// A server about to travel takes no one new: a client's packets are let
	// go until the next map listens (the original's ignores them).
	return engine->LevelInfo && engine->LevelInfo->NextURL().empty();
}

bool NetServerLevel::NotifyAcceptingChannel(NetChannel* channel)
{
	// A client opens the control channel, and one for each package it
	// downloads -- one at a time (the original's client too): a few at
	// once, each holding the package's file open, and no more, where one
	// client could take every descriptor the server has
	if (channel->ChType == ChannelType::Control && channel->ChIndex == 0)
		return true;
	if (channel->ChType != ChannelType::File)
		return false;
	int files = 0;
	for (NetChannel* open : channel->Connection->OpenChannels)
	{
		if (open != channel && open->ChType == ChannelType::File)
			files++;
	}
	if (files >= 4)
	{
		LogMessage("Net: " + channel->Connection->RemoteAddressString() + " asks for a fifth file at once: refused");
		return false;
	}
	return true;
}

bool NetServerLevel::NotifySendingFile(NetConnection* connection, const std::string& guid)
{
	LogMessage("Net: client requested file: allowed");
	return true;
}

void NetServerLevel::NotifyReceivedText(NetConnection* connection, const std::string& text)
{
	LogMessage("Net: level server received: " + text);

	std::string rest;
	if (NetParseCommand(text, "HELLO"))
	{
		// A version missing counts as 219's, the first networked engine's.
		int remoteMinVer = 219, remoteVer = 219;
		NetParseInt(text, "MINVER=", remoteMinVer);
		NetParseInt(text, "VER=", remoteVer);
		if (remoteVer < 1100 || remoteMinVer > 1100)
		{
			Refuse(connection, "UPGRADE MINVER=1100 VER=1100");
			return;
		}
		connection->NegotiatedVer = std::min(remoteVer, 1100);
		connection->Challenge = (int)(uint32_t)std::chrono::steady_clock::now().time_since_epoch().count();
		bool stats = false;
		if (UObject* game = engine->LevelInfo->Game())
		{
			for (UProperty* prop : game->PropertyData.Class->Properties)
			{
				if (prop->Name == "bWorldLog")
					stats = game->GetBool(prop->Name);
			}
		}
		connection->SendText("CHALLENGE VER=" + std::to_string(connection->NegotiatedVer) + " CHALLENGE=" + std::to_string(connection->Challenge) + " STATS=" + std::to_string(stats ? 1 : 0));
		connection->FlushNet();
	}
	else if (NetParseCommand(text, "NETSPEED", &rest))
	{
		int rate = StrTools::ue1_atoi(rest);
		if (rate >= 500)
		{
			connection->CurrentNetSpeed = std::min(rate, connection->Driver->MaxClientRate);
			if (UPlayer* player = UObject::TryCast<UPlayer>(connection->PlayerObject))
				player->CurrentNetSpeed() = connection->CurrentNetSpeed;
		}
		LogMessage("Net: client netspeed is " + std::to_string(connection->CurrentNetSpeed));
	}
	else if (NetParseCommand(text, "HAVE"))
	{
		// The client's generation of a package, taken as it is (ULevel::
		// NotifyReceivedText, Engine.dll 0x1039f780): both sides count only
		// what it has, a generation of 0 or past the server's own counting
		// all (NetPackageMap::Compute).
		std::string guid;
		int generation = 0;
		if (NetParseValue(text, "GUID=", guid) && NetParseInt(text, "GEN=", generation))
		{
			for (NetPackageMap::PackageInfo& info : connection->PackageMap.List)
			{
				if (StrTools::equals_ignore_case(info.Guid, guid))
					info.RemoteGeneration = generation;
			}
		}
	}
	else if (NetParseCommand(text, "LOGIN"))
	{
		// The URL to 1,023 characters, the original's buffer (ULevel::
		// NotifyReceivedText, Engine.dll 0x1039f780); a login with no
		// RESPONSE= refused, as there
		int response = 0;
		std::string url;
		bool answered = NetParseInt(text, "RESPONSE=", response);
		NetParseValue(text, "URL=", url, 1024);
		if (!answered || response != NetChallengeResponse(connection->Challenge))
		{
			Refuse(connection, "FAILURE CHALLENGE");
			return;
		}
		LogMessage("Net: login request: " + url);
		RequestURLs[connection] = UnrealURL(url);

		// The game may refuse: its message, and a code the client's menu
		// acts on, logged as the original's server logs them.
		std::string error, failcode;
		if (!engine->PreLogin(RequestURLs[connection].GetOptions(), connection->RemoteAddressString(), error, failcode))
		{
			LogMessage("Net: PreLogin failure: " + error + " (" + failcode + ")");
			connection->SendText("FAILURE " + error);
			if (!failcode.empty())
				connection->SendText("FAILCODE " + failcode);
			connection->FlushNet();
			connection->State = ConnectionState::Closed;
			return;
		}
		connection->LoginAccepted = true;
		Welcome(connection);
	}
	else if (NetParseCommand(text, "JOIN"))
	{
		// A join is taken only after a login that was accepted. One with no
		// login before it has no URL, and one after a login the game's
		// PreLogin refused -- its password, its bans -- in the same bunch,
		// whose every line is handed on though the refusal closed the
		// connection, would join past that refusal. The original's server
		// takes both and stops with a critical error, the player class not
		// loaded for a connection never welcomed (network.md, Joining): a
		// guard, the stranger sent away as one that failed the challenge
		// (bugs.md NET.41).
		if (!connection->LoginAccepted)
		{
			LogMessage("Net: " + connection->RemoteAddressString() + " joins with no login accepted: refused");
			if (connection->State != ConnectionState::Closed)
				Refuse(connection, "FAILURE CHALLENGE");
			return;
		}
		if (!connection->Actor)
			Join(connection);
	}
	else if (NetParseCommand(text, "USERFLAG", &rest))
	{
		connection->UserFlags = StrTools::ue1_atoi(rest);
	}
}

void NetServerLevel::Welcome(NetConnection* connection)
{
	NetWelcome(connection, Packages, Level, "");
}

void NetWelcome(NetConnection* connection, const Array<NetPackageMap::PackageInfo>& packages, Package* level, const std::string& optional)
{
	// The list as given, each package's other side's generation with it
	// (the original's copy of the master map, ULevel::WelcomePlayer), its
	// own generation announced (UNetConnection::SendPackageMap, Engine.dll
	// 0x10401ed0)
	connection->PackageMap.List = packages;
	for (const NetPackageMap::PackageInfo& info : connection->PackageMap.List)
	{
		connection->SendText("USES GUID=" + info.Guid + " PKG=" + info.Name.ToString() + " FLAGS=" + std::to_string(info.Flags) + " SIZE=" + std::to_string(info.FileSize) + " GEN=" + std::to_string(info.LocalGeneration));
	}
	std::string welcome = "WELCOME LEVEL=" + level->GetPackageName().ToString() + " LONE=" + std::to_string(engine->LevelInfo->bLonePlayer() ? 1 : 0);
	if (!optional.empty())
		welcome += " " + optional;
	connection->SendText(welcome);
	connection->SendText("DYNAMICRATE " + std::to_string(connection->Driver->DynamicUpdateRate));
	connection->SendText("STATICRATE " + std::to_string(connection->Driver->StaticUpdateRate));
	connection->FlushNet();
}

void NetServerLevel::Join(NetConnection* connection)
{
	connection->PackageMap.Compute();

	LogMessage("Net: join request: " + RequestURLs[connection].ToString());
	std::string error;
	// Its player object named by its class's count, as the original names
	// an object it makes (MakeUniqueObjectName), so no two share a name
	// after a leave and a join (bugs.md NET.45)
	Package* transient = engine->packages->GetTransientPackage();
	UClass* playerClass = engine->packages->FindClass("Engine.NetConnection");
	UObject* player = transient->NewObject(transient->MakeUniqueObjectName(playerClass), playerClass, ObjectFlags::Transient);
	PlayerConnections[player] = connection;
	connection->PlayerObject = player;

	// The original's connection is the player: the script reads its speed
	// (PlayerPawn.ServerMove corrects a client at most every
	// 180 / Player.CurrentNetSpeed s). Engine.dll ULevel::NotifyReceivedText.
	if (UPlayer* netPlayer = UObject::TryCast<UPlayer>(player))
		netPlayer->CurrentNetSpeed() = connection->CurrentNetSpeed;

	// A refusal's error goes as it is, nothing when there is none: "FAILURE "
	// (Engine.dll 0x1039f780)
	UPlayerPawn* pawn = engine->SpawnPlayActor(player, ROLE_AutonomousProxy, RequestURLs[connection], error, &connection->PackageMap);
	if (!pawn)
	{
		PlayerConnections.erase(player);
		connection->PlayerObject = nullptr;
		LogMessage("Net: join failure: " + error);
		Refuse(connection, "FAILURE " + error);
		return;
	}
	connection->Actor = pawn;
	LogMessage("Net: join succeeded: " + RequestURLs[connection].GetOption("Name"));
}

void NetServerLevel::TickNetServer(float deltaSeconds)
{
	auto& connections = engine->LevelNetDriver->ClientConnections;
	for (size_t i = connections.size(); i-- > 0;)
		ServerTickClient(connections[i].get());
}

int NetServerLevel::ServerTickClient(NetConnection* connection)
{
	if (!connection->Actor || !connection->IsNetReady(false) || connection->State != ConnectionState::Open)
		return 0;
	NetDriver* driver = connection->Driver;
	NetPackageMap& map = connection->PackageMap;

	NetTag++;
	connection->TickCount++;
	for (UActor* sent : connection->SentTemporaries)
		sent->NetTag() = NetTag;

	// Where the client sees from: its player's view (PlayerCalcView)...
	UPlayerPawn* realViewer = connection->Actor;
	UActor* viewer = realViewer;
	vec3 viewLocation = realViewer->Location();
	Rotator viewRotation = realViewer->ViewRotation();
	if (UFunction* calcView = FindEventFunction(realViewer, "PlayerCalcView"))
	{
		// The out parameters in a frame of the function's own layout.
		Array<UProperty*> parms = Frame::CallParms(calcView);
		if (parms.size() >= 3)
		{
			std::unique_ptr<uint64_t[]> frame(new uint64_t[((size_t)calcView->StructSize + 7) / 8 + 1]());
			uint8_t* data = reinterpret_cast<uint8_t*>(frame.get());
			for (UProperty* prop : parms)
				prop->ConstructArray(data + prop->DataOffset.DataOffset);
			*reinterpret_cast<UObject**>(data + parms[0]->DataOffset.DataOffset) = viewer;
			*reinterpret_cast<vec3*>(data + parms[1]->DataOffset.DataOffset) = viewLocation;
			*reinterpret_cast<Rotator*>(data + parms[2]->DataOffset.DataOffset) = viewRotation;
			CallEvent(realViewer, EventName::PlayerCalcView, {
				ExpressionValue::Variable(data, parms[0]),
				ExpressionValue::Variable(data, parms[1]),
				ExpressionValue::Variable(data, parms[2])
				});
			viewer = UObject::TryCast<UActor>(*reinterpret_cast<UObject**>(data + parms[0]->DataOffset.DataOffset));
			viewLocation = *reinterpret_cast<vec3*>(data + parms[1]->DataOffset.DataOffset);
			viewRotation = *reinterpret_cast<Rotator*>(data + parms[2]->DataOffset.DataOffset);
			for (UProperty* prop : parms)
				prop->DestructArray(data + prop->DataOffset.DataOffset);
		}
	}
	if (!viewer)
		viewer = realViewer;

	// ...every other tick from where it will be: 0.9 s ahead, or 0.4 s
	// every fourth tick, along the viewer's and its base's velocity, short
	// of the world: the level's line check, which passes the nodes that do
	// not block sight (NF_NotVisBlocking, Engine.dll 0x103a37d8, the call
	// at 0x103a3880), its hit's place the view's.
	if (connection->TickCount & 1)
	{
		float ahead = (connection->TickCount & 2) ? 0.4f : 0.9f;
		vec3 delta = viewer->Velocity() * ahead;
		if (UActor* base = viewer->ActorBase())
			delta += base->Velocity() * ahead;
		vec3 end = viewLocation + delta;
		vec3 predicted = end;
		for (const CollisionHit& hit : viewer->XLevel()->Collision.Trace(viewLocation, end, 0.0f, 0.0f, false, true, true))
		{
			if (!hit.Actor)
			{
				predicted = hit.Location;
				break;
			}
		}
		viewLocation = predicted;
	}

	// The actors due: each at its NetUpdateFrequency, on a clock 0.023 s
	// further on for each actor, so they do not all fall due together.
	Array<ActorPriority> due;
	vec3 viewDir = Coords::Rotation(realViewer->ViewRotation()).XAxis;
	double lastRep = connection->LastRepTime;
	double now = driver->Time;
	// HX's holds both clocks as floats and truncates each product
	// (UHXLevel::ServerTickClient, HX.dll 0x1004b4a0-0x1004b4b6)
	const bool hx = HXGameEngine::Active();
	float lastRepHX = (float)lastRep;
	float nowHX = (float)now;
	const Array<UActor*>& actors = viewer->XLevel()->Actors;
	for (size_t i = 0; i < actors.size(); i++)
	{
		UActor* actor = actors[i];
		if (!actor)
			continue;
		if (((i >= 2 && !actor->bStatic()) || actor->bAlwaysRelevant()) && actor->NetTag() != NetTag && actor->RemoteRole() != ROLE_None && !actor->bDeleteMe())
		{
			float frequency = actor->NetUpdateFrequency();
			bool isDue = hx ? (int64_t)((double)lastRepHX * frequency) != (int64_t)((double)nowHX * frequency) :
				std::lrint((float)(frequency * lastRep)) != std::lrint((float)(frequency * now));
			if (isDue)
			{
				actor->NetTag() = NetTag;
				due.push_back(Prioritize(actor, viewer->Location(), viewDir, connection));
			}
		}
		lastRep += 0.023;
		now += 0.023;
		lastRepHX = (float)((double)lastRepHX + 0.023);
		nowHX = (float)((double)nowHX + 0.023);
	}
	connection->LastRepTime = driver->Time;

	std::sort(due.begin(), due.end(), [](const ActorPriority& a, const ActorPriority& b) { return a.Priority > b.Priority; });

	// Most worth first, while the connection has room: a relevant actor is
	// replicated, on a channel opened for it if need be; one that has not
	// been relevant for RelevantTimeout loses its channel.
	int updated = 0;
	for (size_t j = 0; j < due.size() && connection->IsNetReady(false); j++)
	{
		UActor* actor = due[j].Actor;
		NetActorChannel* channel = due[j].Channel;

		bool relevant = IsNetRelevantFor(actor, realViewer, viewer, viewLocation);
		bool otherView = false;
		if (!relevant && hx)
		{
			// HX's: each of the three extra views from its own place, and an
			// actor relevant by any of them counted so, its LastRenderTime
			// the level's time (UHXLevel::ServerTickClient)
			if (PropOffsets_PlayerPawn.AdditionalViews.Exists())
			{
				for (UActor* other : realViewer->AdditionalViews())
				{
					if (!relevant && other)
						relevant = IsNetRelevantFor(actor, realViewer, other, other->Location());
				}
			}
		}
		else if (!relevant)
		{
			if (UActor* other = AdditionalView(realViewer))
				otherView = IsNetRelevantFor(actor, realViewer, other, other->Location());
		}
		if (relevant && hx)
			actor->LastRenderTime() = actor->Level()->TimeSeconds();

		if (relevant || otherView || (channel && driver->Time - channel->RelevantTime < driver->RelevantTimeout))
		{
			if (!channel)
			{
				if (map.ObjectToIndex(actor->Class) == -1)
					continue;
				channel = static_cast<NetActorChannel*>(connection->CreateChannel(ChannelType::Actor, true));
				if (!channel)
					continue;
				channel->SetChannelActor(actor);
			}
			if (relevant)
				channel->RelevantTime = driver->Time;
			if (channel->IsNetReady(false))
			{
				channel->ReplicateActor();
				updated++;
			}
		}
		else if (channel)
		{
			channel->Close();
		}
	}
	return updated;
}

void NetServerLevel::NotifyConnectionClosed(NetConnection* connection)
{
	LogMessage("Net: close " + connection->RemoteAddressString());
	RequestURLs.erase(connection);
	if (connection->PlayerObject)
		PlayerConnections.erase(connection->PlayerObject);

	// Its player goes with it, forced, as the original's UPlayer::Destroy
	// destroys its actor (Engine.dll 0x103d7e3a-0x103d7e4e).
	if (UPlayerPawn* pawn = connection->Actor)
	{
		connection->Actor = nullptr;
		pawn->Player() = nullptr;
		pawn->Destroy(true);
	}
}

void NetServerLevel::Mark(GCMarker& marker)
{
	marker.SetRoot("NetServerLevel");
	marker.MarkConst(Level);
	for (NetPackageMap::PackageInfo& info : Packages)
		marker.MarkConst(info.Pkg);
}
