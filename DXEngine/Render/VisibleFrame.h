#pragma once

#include "Engine.h"
#include "VisibleNode.h"
#include "VisibleTranslucent.h"
#include "VisibleActor.h"
#include "VisiblePortal.h"
#include "BspClipper.h"
#include "WalkAhead.h"
#include "VisibleMesh.h"
#include "RenderDevice/RenderDevice.h"
#include <unordered_map>
#include <vector>

class SoftwareWorkers;

class VisibleFrame
{
public:
	// A mirror's frame gives its eye reflected in the mirror, which lies behind
	// it, and the zone on the viewer's side, which it starts in (viewZone);
	// any other frame starts in the zone at its eye.
	void Process(const vec3& location, const mat4& worldToView, const Coords& viewRotation, bool mirrorFlag = false, int portalDepth = 0, const Array<PortalSpan>& portalSpans = {}, const vec4& portalPlane = vec4(0.0f, 0.0f, 0.0f, 1.0f), int viewZone = -1, const ScreenBounds& bounds = {});
	void Draw();
	void DrawCoronas();

	RenderDevice* Device = nullptr;

	SceneNode Frame;
	BspClipper Clipper;
	vec4 ViewLocation = vec4(0.0f);
	// A mirror's or a warp zone's plane, positive on the side its frame shows:
	// what lies wholly on the other is not drawn.
	vec4 PortalPlane = vec4(0.0f, 0.0f, 0.0f, 1.0f);
	Coords ViewRotation = {};
	int ViewZone = 0;
	uint64_t SeenZoneMask = 0; // the zones seen so far in the walk (MarkZoneSeen)
	int FrameCounter = 0;
	int SceneIndex = 0;   // its place among the scene's frames, 0 the main view's
	bool MirrorFlag = false;
	int PortalDepth = 0;
	// Deus Ex's fog maps drawn this frame: the render device's
	// VolumetricLighting on and the viewport's actor in a fog zone, as the
	// original's OccludeBsp gathers volumetric lights only then
	// (dx-reverse-info render-dll.md, light maps).
	bool VolumetricFog = false;

	Array<VisibleNode> OpaqueNodes;
	Array<VisibleActor> Actors;
	Array<VisiblePortal> Portals;

	// The mesh actors' vertices worked out on the scene's worker threads
	// before the opaque actors draw (MeshPrep), each draw of the actor in the
	// frame taking its own: none for an actor not worked out
	const MeshPrep* FindMeshPrep(UActor* actor) const
	{
		auto it = MeshPrepIndex.find(actor);
		return it != MeshPrepIndex.end() ? &MeshPreps[it->second] : nullptr;
	}

	// Whether an actor counts as drawn, for its LastRenderTime: stamped only
	// if some piece of its proxy survives the world in front of it.
	void AddOcclusionProxy(UActor* actor);

	// An actor of the level that may take a proxy in the scene's frames, and
	// what its proxy is made from that no frame of the scene changes: the
	// level's actors gone through once a scene, not once a frame -- the sky's
	// and each mirror's frame went through them all again --, and a mesh's
	// render box, its turns' sines and cosines, worked out once
	// (AddActorProxies; RenderSubsystem::ProxyCandidates).
	struct ProxyCandidate
	{
		UActor* Actor = nullptr;
		BBox Bounds;          // its BspInfo's, for a mirror's or a warp zone's plane
		vec3 Location;
		BBox MeshBox;         // a mesh's render box in the world, once MeshBoxMade
		float HalfWidth = 0.0f, HalfHeight = 0.0f; // a sprite's texture at its draw scale
		bool Mesh = false;    // a mesh's, else a sprite's
		bool MeshBoxMade = false;
		bool MainPassedOver = false; // the view's own actor, passed over in the main frame (VisibleActor::PassedOver)
	};

	// Whether a mover's polygon reflects this frame (ProcessMoverMirrors)
	bool HasMoverMirror(const UMover* mover, const Poly* poly) const;

	// What is drawn after the opaque world and actors. Deus Ex's goes in
	// three lists, each back to front, as its DrawFrame draws them
	// (dx-reverse-info/render-dll.md, a frame): the parts of the actors not
	// drawn translucent -- a mesh's translucent faces, a sprite of another
	// style --, then the translucent and modulated surfaces, the movers'
	// among them, then the actors drawn translucent (STY_Translucent). Other
	// games keep Surreal Engine's one list, nearest first.
	enum TranslucentList { SolidActorParts, TranslucentSurfaces, TranslucentActors, NumTranslucentLists };
	void AddTranslucent(TranslucentList list, const VisibleTranslucent& item);
	static TranslucentList ActorTranslucentList(UActor* actor) { return actor->Style() == STY_Translucent ? TranslucentActors : SolidActorParts; }

	// The actor's rectangle on the frame, as the original's sprite setup
	// makes it (Render.dll FDynamicSprite::Setup 0x10b23910): a mesh's
	// render box through BoundVisible, a sprite's texture at its draw scale,
	// none for a location behind the viewer or another draw type. In the
	// view's x across and y up over the depth; z the location's depth.
	struct ProxyRect
	{
		int X1, Y1, X2, Y2; // in whole pixels, the right and the bottom left out
		float Z;            // the depth of the actor's location
		bool Taken;
	};
	bool SpriteRectangle(UActor* actor, ProxyRect& rect);
	bool SpriteRectangle(ProxyCandidate& candidate, ProxyRect& rect);
	// The actor as a candidate, false for none: no mesh or sprite to draw
	static bool MakeProxyCandidate(UActor* actor, ProxyCandidate& candidate);

	// A tile drawn in the frame, as the original's sprite is, lies half a
	// pixel left of and above its polygons (SceneNode::PolygonsAtFX15): the
	// move, in the world, that puts a quad facing the view at location there.
	vec3 TileOffset(const vec3& location) const;

	// A surface's polygon as the original's walk saves it for its decals to
	// be clipped to (VisibleDecal): cut to the view's four sides and, in a
	// mirror's or a warp zone's frame, to its plane
	void ViewPolygon(const vec3* points, int count, Array<vec3>& out) const;

	// An actor's occlusion proxy as the original's FDynamicSprite keeps it
	// (Render.dll 0x10b233c0): its rectangle in whole pixels, the right and
	// the bottom left out, and that set back in the world at the depth of the
	// actor's location, its corners from the top left clockwise
	struct OcclusionProxy
	{
		UActor* Actor = nullptr;
		bool Item = false; // a render iterator's, drawn with its iterator's
		int X1 = 0, Y1 = 0, X2 = 0, Y2 = 0;
		vec3 Corners[4];
	};
	// A piece of one on the walk: its rows, and the cuts made in them
	struct OcclusionFragment
	{
		int Proxy = 0;
		int StartY = 0, EndY = 0;
		int Cut = -1;
	};
	// A cut of a piece's rows Y to EndY along a plane's line, its column of
	// each row in 65536ths of a pixel, the pieces it was cut from before it:
	// what is left of the line kept, or what is right of it
	struct OcclusionCut
	{
		int Before = -1;
		int Y = 0, EndY = 0;
		int X = 0, Step = 0;
		bool Left = false;
	};

	void SetupSceneFrame(const mat4& worldToView);
	// The walk's geometry worked out ahead on the scene's workers, where the
	// last walk of this frame's view gives its nodes: the frame's own, or the
	// one a kept frame lends its sky's frame (SkyAhead), which is made anew
	// each time it is drawn
	WalkAhead Ahead;
	WalkAhead SkyAhead;
	WalkAhead* AheadUsed = &Ahead;
	// A sky surface's spans before its sky zone has a frame (ProcessNodeSurface)
	Array<PortalSpan> SkySpans;
	void StartMeshes();
	void FinishMeshes();
	SoftwareWorkers* MeshWorkers = nullptr; // its phase begun, till FinishMeshes
	// A script about to run while the live frame's meshes are worked out
	// ahead: their work dropped, the lights set up for an actor not yet drawn
	// undone, so that every draw from here works its own out as ever
	static void DropLiveMeshPreps();
	static inline VisibleFrame* LiveMeshPreps = nullptr;
	void EndMeshPreps();
	std::vector<MeshPrep> MeshPreps;
	std::unordered_map<UActor*, size_t> MeshPrepIndex;
	void AddActorProxies();
	// A candidate's rectangle in this frame, worked out on the scene's
	// workers (AddActorProxies): none when it takes no proxy here
	Array<ProxyRect> ProxyRects;
	void AddProxyRectangle(UActor* actor, const ProxyRect& rect);
	void ProcessNode(int nodeIndex, size_t fragFirst, size_t fragCount, bool outside);
	void SplitFragments(size_t first, size_t count, const vec4& plane, bool viewerInFront);
	void TestLeafFragments(size_t first, size_t count, bool outside, int zone);
	void TestFragment(int index);
	void MarkZoneSeen(int zone);

	Array<OcclusionProxy> Proxies;
	Array<OcclusionFragment> Fragments;
	Array<OcclusionCut> Cuts;
	Array<int> FragmentStack;
	Array<int> NearFragments;
	Array<int> ZoneSeenFrame;
	mat3 ViewToWorld;
	vec3 ViewCorners[4]; // the view's four corners' directions in the world
	float FrustumTanX = 1.0f;       // the frame's half width and height over the depth
	float FrustumTanY = 1.0f;
	float Now = 0.0f;
	void ProcessNodeSurface(BspNode* node, bool front);
	void ProcessFiledSurface(int index, bool behind);
	void MarkPortalSeen(const BspNode& node, bool behind);
	bool ChooseZone(int zone);
	void DropFilledZone(int zone);
	static bool FillsSpans(uint32_t polyFlags);
	static bool LeadsOn(uint32_t polyFlags, int zoneBeyond);
	Array<PortalSpan> ZoneSpans; // what shows of the zone portal in hand
	void ProcessRenderIterators();
	void ProcessMoverMirrors();
	vec4 MirrorPlane(const VisiblePortal& portal, int& zone) const;
	void ShareMirrorFrames();
	void SortTranslucent();

	Array<VisibleTranslucent> Translucents[NumTranslucentLists];
	bool DeusExOrder = false;

	void DrawOpaqueNodes();
	void DrawOpaqueActors();
	void DrawTranslucent();
	void DrawPortals();

	int FindZoneAt(const vec3& location) const;
	int FindZoneAt(const vec4& location, BspNode* node, BspNode* nodes) const;

	vec3 WarpLocationToOtherSide(UWarpZoneInfo* warpZone, vec3 p);
	vec3 WarpNormalToOtherSide(UWarpZoneInfo* warpZone, vec3 n);
	Coords WarpRotationToOtherSide(UWarpZoneInfo* warpZone, Coords rotation);
};
