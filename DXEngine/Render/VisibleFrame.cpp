
#include "Precomp.h"
#include "Utils/Prefetch.h"
#include "Lockstep.h"
#include "RenderDevice/Software/SoftwareWorkers.h"
#include "VisibleFrame.h"
#include <algorithm>
#include <cstring>
#include <tuple>
#include "RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/URenderIterator.h"
#include "Packages/TNM/UTNM.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/UPolys.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "VisibleBrush.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/Mesh/UMesh.h"
#include "Packages/Engine/Actors/Info/UWarpZoneInfo.h"
#include "Packages/Engine/Actors/Info/USkyZoneInfo.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Subsystems/UDXEngineRenderDevice.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Actors/UDecal.h"
#include "VisibleDecal.h"
#include "Packages/Engine/UDXEngineClient.h"
#include "Packages/Extension/Windows/TabGroup/URootWindow.h"
#include "Collision/TopLevel/CollisionSystem.h"

void VisibleFrame::Process(const vec3& location, const mat4& worldToView, const Coords& viewRotation, bool mirrorFlag, int portalDepth, const Array<PortalSpan>& portalSpans, const vec4& portalPlane, int viewZone, const ScreenBounds& bounds)
{
	engine->render->Stats.Frames++;
	// The walk timed for STAT GLOBAL's Occlusion, as the original's
	// OccludeBsp clocks its own (Render.dll 0x10b17473-0x10b19c5f)
	StatClock clock(engine->render->PanelStats.Occlusion);

	Device = engine->render->Device;
	FrameCounter = engine->render->FrameCounter++;
	SceneIndex = FrameCounter - engine->render->SceneFirstFrame;
	if (portalDepth == 0)
		engine->render->WorldCounter++;
	MirrorFlag = mirrorFlag;
	PortalDepth = portalDepth;
	DeusExOrder = true;
	UActor* viewActor = engine->viewport->Actor();
	UZoneInfo* viewActorZone = viewActor ? viewActor->Region().Zone : nullptr;
	VolumetricFog = engine->renderdev->VolumetricLighting && viewActorZone && viewActorZone->bFogZone();

	SetupSceneFrame(worldToView);

	Clipper.numDrawSpans = 0;
	Clipper.numSurfs = 0;
	Clipper.numTris = 0;
	// STAT OCCLUSION's figures of this walk, its stages timed while the
	// panel is shown (BspClipper::Stats)
	Clipper.Stats = {};
	Clipper.Timed = engine->render->StatPanels[RenderSubsystem::StatOcclusion];
	// One grid row per row of the image: finer only costs, coarser could lose
	// what shows through a one-pixel gap. A portal's frame is the same size,
	// so the spans it inherits are in the same grid.
	ViewZone = viewZone >= 0 ? viewZone : FindZoneAt(location);
	Clipper.SetViewportSize(Frame.X, Frame.Y);
	Clipper.Setup(Frame.Projection * Frame.WorldToView * Frame.ObjectToWorld, portalSpans, portalPlane, ViewZone);
	Clipper.SetView(location, Frame.WorldToView, FrustumTanX);
	Clipper.SetBounds(bounds);

	ViewLocation = vec4(location, 1.0f);
	PortalPlane = portalPlane;
	SeenZoneMask = 0;
	ViewRotation = viewRotation;

	// The frame's own zone counts as seen (the original's OccludeBsp stamps
	// it first); the zones behind visible portals are stamped as they pass
	// the clipper (ProcessNodeSurface).
	auto& zones = engine->Level->Model->Zones;
	if ((size_t)ViewZone < zones.size())
		zones[ViewZone].LastRenderTime = engine->LevelInfo->TimeSeconds();
	ZoneSeenFrame.resize(zones.size(), -1);
	MarkZoneSeen(ViewZone);

	OpaqueNodes.clear();
	Actors.clear();
	for (Array<VisibleTranslucent>& list : Translucents)
		list.clear();
	Portals.clear();

	Now = engine->LevelInfo->TimeSeconds();
	Proxies.clear();
	Fragments.clear();
	Cuts.clear();
	FragmentStack.clear();
	ViewToWorld = mat3::inverse(mat3(Frame.WorldToView));
	for (int i = 0; i < 4; i++)
		ViewCorners[i] = ViewToWorld * vec3(i & 1 ? FrustumTanX : -FrustumTanX, i & 2 ? FrustumTanY : -FrustumTanY, 1.0f);

	// Before the BSP walk: the clipper's spans fill as surfaces draw, so a
	// test after it would cull everything; here it clips items to the view
	// (and a portal's spans) only. Their proxies, and every actor's, go down
	// the whole walk.
	ProcessRenderIterators();
	ProcessMoverMirrors();
	AddActorProxies();

	// The walk's boxes and polygons worked out ahead on the scene's workers,
	// what the view alone gives, from the nodes this view's last walk
	// visited (WalkAhead); the walk takes each one ready and works any other
	// out itself, every test and fill of the grid its own
	{
		AheadUsed->Begin(this, PortalDepth == 0 || AheadUsed != &Ahead);
		struct AheadEnd
		{
			WalkAhead& ahead;
			~AheadEnd() { ahead.End(); }
		} aheadEnd{ *AheadUsed };
		ProcessNode(0, 0, FragmentStack.size(), engine->Level->Model->RootOutside != 0);
	}
	Portals.erase(std::remove_if(Portals.begin(), Portals.end(), [](const VisiblePortal& portal) { return portal.Mover && portal.Spans.empty(); }), Portals.end());
	ShareMirrorFrames();

	// STAT ZONE's: the zones this walk saw, of the level's model's own
	// count (its NumZones, not the list made up to 64), each walk's added,
	// as the original's OccludeBsp adds its (0x10b19bf9-0x10b19c31); and
	// STAT OCCLUSION's nodes of the level's BSP as the movers are filed into
	// it, the original's tracker filing them into the model's own nodes
	// (DrawFrame 0x10b1bb9d), and the clipper's figures
	auto& panel = engine->render->PanelStats;
	for (int seen : ZoneSeenFrame)
		panel.VisibleZones += seen == FrameCounter ? 1 : 0;
	panel.Zones += engine->Level->Model->NumZones;
	panel.Nodes += (int)engine->Level->Collision.LineNodes().size();
	panel.Clip.Add(Clipper.Stats);
}

// A mover's mirror, which the original files with the mover's other polygons
// into the level's BSP, to open a frame as any mirror there (dx-reverse-info
// render-dll.md, a frame). Before the walk each mirrored face of a mover where
// it is drawn -- a filed one hidden too, as its filing stays in the BSP --
// becomes a mirror's portal. A filed one's spans are what shows of the face
// where the walk meets its fragments (ProcessFiledSurface), and one none of
// which shows opens no frame; a mover's the tracker does not file, all of the
// face the frame shows, the depth test leaving out what is before it. Each a
// frame of its own, three frames deep at most; one seen from behind passed
// over, and a translucent one reflecting only while the render device's
// ShinySurfaces is on, as the BSP's mirrors. A face the brush tracker
// dropped whole, in solid or for want of room, lies in no node of the BSP:
// the original's walk never meets it, and it opens none, as it is not drawn
// (VisibleBrush::DrawBrushPoly). Six of the stock maps' 24 mirrored mover
// faces are so, glass buried in solid on 06_HongKong_WanChai_Underworld.
void VisibleFrame::ProcessMoverMirrors()
{
	if (PortalDepth >= engine->render->MaxFrameDepth)
		return;

	// Only the level's movers with a mirrored face (RenderSubsystem::MirrorMovers)
	for (UMover* mover : engine->render->MirrorMovers)
	{
		if (mover->bDeleteMe() || (!mover->Filed && mover->bHidden()) || mover->DrawType() != DT_Brush || !mover->Brush() || !mover->Brush()->Polys)
			continue;

		// Its polygons as the tracker last filed them; none for a mover it
		// does not file (spawned after the load)
		const Array<Array<BrushTracker::FiledFragment>>* filed = engine->Level->Collision.FiledFragments(mover);
		const Array<Poly>& polys = mover->Brush()->Polys->Polys;
		mat4 toWorld = VisibleBrush::MoverToWorld(mover);
		for (size_t index = 0; index < polys.size(); index++)
		{
			const Poly& poly = polys[index];
			uint32_t flags = poly.PolyFlags;
			if (!(flags & PF_Mirrored) || (flags & PF_Invisible) || poly.Vertices.size() < 3 || poly.Vertices.size() > 32)
				continue;
			if (filed && index < filed->size() && (*filed)[index].empty())
				continue;
			if ((flags & PF_Translucent) && !engine->renderdev->ShinySurfaces)
				continue;

			vec3 points[32];
			for (size_t i = 0; i < poly.Vertices.size(); i++)
				points[i] = (toWorld * vec4(poly.Vertices[i], 1.0f)).xyz();
			// The normal as the filing turns it, over PostScale squared where
			// the matrix takes it times PostScale, as the face's draw and its
			// light take it (VisibleBrush::DrawBrushPoly, LightSystem): the
			// plane of the face drawn
			vec3 postScale = mover->PostScale().Scale;
			vec3 normal = (toWorld * vec4(poly.Normal, 0.0f)).xyz() / (postScale * postScale);
			float len = length(normal);
			if (!(len > 0.0f) || !std::isfinite(len)) // a PostScale of 0 too
				continue;
			normal = normal / len;
			vec4 plane(normal, -dot(normal, points[0]));
			if (!(flags & PF_TwoSided) && dot(ViewLocation, plane) < 0.0f)
				continue;

			VisiblePortal portal;
			portal.Filed = filed != nullptr;
			Array<PortalSpan> spans;
			if (!filed)
			{
				spans = Clipper.ProjectPortal(points, (uint32_t)poly.Vertices.size());
				if (spans.empty())
					continue;
				portal.Bounds = Clipper.LastBounds();
			}

			portal.Mover = mover;
			portal.MoverPoly = &poly;
			portal.MirrorPoint = points[0];
			portal.MirrorNormal = normal;
			portal.Spans = std::move(spans);
			Portals.push_back(std::move(portal));
		}
	}
}

// A mirror's plane, the viewer's side of it positive, and the zone it is seen
// from there
vec4 VisibleFrame::MirrorPlane(const VisiblePortal& portal, int& zone) const
{
	vec3 v, n;
	if (portal.Mover)
	{
		v = portal.MirrorPoint;
		n = portal.MirrorNormal;
	}
	else
	{
		const VisibleNode& first = portal.Nodes.front();
		UModel* model = engine->Level->Model;
		const BspSurface& surface = model->Surfaces[first.Node->Surf];
		v = model->Points[surface.pBase];
		n = model->Vectors[surface.vNormal];
	}
	vec4 plane(n, -dot(n, v));
	if (dot(plane, ViewLocation) < 0.0f)
		plane = -plane;
	if (portal.Mover)
	{
		zone = portal.MirrorZone >= 0 ? portal.MirrorZone : FindZoneAt(v + plane.xyz() * 2.0f);
	}
	else
	{
		const VisibleNode& first = portal.Nodes.front();
		zone = first.ViewerBehind ? first.Node->Zone0 : first.Node->Zone1;
	}
	// From outside every zone the mirror's frame starts outside them too, each
	// zone's number masked by the view's (0x10b173d0): no portal leads on in it
	if (ViewZone == 0)
		zone = 0;
	return plane;
}

// A mover's mirror and any other of its plane seen from its zone show in one
// frame, as the original's child frames merge, a mover's nodes the BSP's own
// to it (Render.dll CreateChildFrame 0x10b15a40). Each face is sealed on its
// own still.
void VisibleFrame::ShareMirrorFrames()
{
	for (size_t i = 0; i < Portals.size(); i++)
	{
		VisiblePortal& portal = Portals[i];
		if (!portal.Mover)
			continue;
		int zone = 0;
		vec4 plane = MirrorPlane(portal, zone);
		for (size_t j = 0; j < Portals.size(); j++)
		{
			VisiblePortal& other = Portals[j];
			if (other.WarpZone || other.SkyZone || other.Shared || j == i || (other.Mover && j > i))
				continue;
			int otherZone = 0;
			vec4 otherPlane = MirrorPlane(other, otherZone);
			if (otherZone == zone && std::abs(otherPlane.x - plane.x) < 0.001f && std::abs(otherPlane.y - plane.y) < 0.001f &&
				std::abs(otherPlane.z - plane.z) < 0.001f && std::abs(otherPlane.w - plane.w) < 0.1f)
			{
				other.Spans.insert(other.Spans.end(), portal.Spans.begin(), portal.Spans.end());
				other.Bounds.Add(portal.Bounds);
				portal.Shared = true;
				break;
			}
		}
	}
}

bool VisibleFrame::HasMoverMirror(const UMover* mover, const Poly* poly) const
{
	for (const VisiblePortal& portal : Portals)
	{
		if (portal.Mover == mover && portal.MoverPoly == poly)
			return true;
	}
	return false;
}

// A mesh's render box as the original's UMesh::GetRenderBoundingBox makes it
// (dx-reverse-info/render-dll.md, which actors are drawn): the boxes of the
// animation's frame and the next, or the whole mesh's while it is not
// animating, scaled -- by 1.5 for particles --, grown by a unit and turned
// and placed as the actor.
static BBox MakeMeshRenderBox(UActor* actor, UMesh* mesh);

// The box again while what it is made from is the same, bit for bit, as most
// actors stand still from frame to frame and from one frame of a scene to the
// next: each of a scene's frames made every mesh's box, 295 a frame on
// Liberty Island, from its animation's frames and its turn's sines and
// cosines. An actor's candidate is made on one thread alone, so its kept box
// is
static BBox MeshRenderBox(UActor* actor, UMesh* mesh)
{
	auto& kept = actor->BspInfo.ProxyBox;
	const vec3& location = actor->Location();
	const vec3& prePivot = actor->PrePivot();
	const Rotator& rotation = actor->Rotation();
	float drawScale = actor->DrawScale();
	float animFrame = actor->AnimFrame();
	const NameString& animSequence = actor->AnimSequence();
	bool particles = actor->bParticles();
	if (kept.Mesh == mesh && std::memcmp(&kept.Location, &location, sizeof(vec3)) == 0 &&
		std::memcmp(&kept.PrePivot, &prePivot, sizeof(vec3)) == 0 && kept.Pitch == rotation.Pitch &&
		kept.Yaw == rotation.Yaw && kept.Roll == rotation.Roll &&
		std::memcmp(&kept.DrawScale, &drawScale, sizeof(float)) == 0 &&
		std::memcmp(&kept.AnimFrame, &animFrame, sizeof(float)) == 0 &&
		kept.AnimSequence == animSequence && kept.Particles == particles)
	{
		return kept.Box;
	}
	kept.Box = MakeMeshRenderBox(actor, mesh);
	kept.Mesh = mesh;
	kept.Location = location;
	kept.PrePivot = prePivot;
	kept.Pitch = rotation.Pitch;
	kept.Yaw = rotation.Yaw;
	kept.Roll = rotation.Roll;
	kept.DrawScale = drawScale;
	kept.AnimFrame = animFrame;
	kept.AnimSequence = animSequence;
	kept.Particles = particles;
	return kept.Box;
}

static BBox MakeMeshRenderBox(UActor* actor, UMesh* mesh)
{
	BBox local = mesh->BoundingBox;
	const MeshAnimSeq* seq = nullptr;
	for (const MeshAnimSeq& s : mesh->AnimSeqs)
	{
		if (s.Name == actor->AnimSequence())
		{
			seq = &s;
			break;
		}
	}
	if (seq && seq->NumFrames > 0 && actor->AnimFrame() >= 0.0f)
	{
		// The nearest to half a frame before, a tie to the even: at a whole
		// frame of an odd number the one before (UMesh::GetRenderBoundingBox,
		// Engine.dll 0x103a6850)
		int frame = fistp((actor->AnimFrame() + 1.0f) * seq->NumFrames - 0.5f);
		size_t frame1 = seq->StartFrame + frame % seq->NumFrames;
		size_t frame2 = seq->StartFrame + (frame + 1) % seq->NumFrames;
		if (frame1 < mesh->BoundingBoxes.size() && frame2 < mesh->BoundingBoxes.size())
		{
			const BBox& a = mesh->BoundingBoxes[frame1];
			const BBox& b = mesh->BoundingBoxes[frame2];
			local = BBox(vec3(std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)),
				vec3(std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)));
		}
	}

	vec3 scale = mesh->Scale * (actor->bParticles() ? 1.5f : actor->DrawScale());
	vec3 low = (local.min - mesh->Origin) * scale - vec3(1.0f);
	vec3 high = (local.max - mesh->Origin) * scale + vec3(1.0f);
	// Its corners turned and placed in the original's sums (0x103a6ada-
	// 0x103a6b83): a corner a hair over a pixel's edge counts the actor in
	Coords coords = Coords::Identity();
	CoreCoords::Unturn(coords, mesh->RotOrigin);
	CoreCoords::Unturn(coords, actor->Rotation());
	coords.Origin = actor->Location() + actor->PrePivot();
	coords = CoreCoords::Transpose(coords);
	BBox box;
	for (int i = 0; i < 8; i++)
	{
		vec3 corner((i & 1) ? high.x : low.x, (i & 2) ? high.y : low.y, (i & 4) ? high.z : low.z);
		vec3 p = CoreCoords::TransformPoint(corner, coords);
		if (i == 0)
		{
			box = BBox(p, p);
		}
		else
		{
			box.min = vec3(std::min(box.min.x, p.x), std::min(box.min.y, p.y), std::min(box.min.z, p.z));
			box.max = vec3(std::max(box.max.x, p.x), std::max(box.max.y, p.y), std::max(box.max.z, p.z));
		}
	}
	return box;
}

bool VisibleFrame::SpriteRectangle(UActor* actor, ProxyRect& rect)
{
	ProxyCandidate candidate;
	if (!MakeProxyCandidate(actor, candidate))
	{
		rect.Z = Clipper.ToView(actor->Location()).z;
		return false;
	}
	return SpriteRectangle(candidate, rect);
}

// Whether a mesh whose place is behind the eye may reach past it, as
// RenderExt.dll (0x10015d6d) and The Nameless Mod's Render.dll (0x10b1bdcc)
// ask it: within 200 units of the eye, and no further than its size, half its
// box's longest side and its origin's furthest, scaled, times the root of 3
static bool ReachesPastEye(UActor* actor, const vec3& eye)
{
	UMesh* mesh = actor->Mesh();
	vec3 away = actor->Location() - eye;
	float distance = (away.z * away.z + away.y * away.y) + away.x * away.x;
	if (!(distance <= 40000.0f))
		return false;
	vec3 size = mesh->BoundingBox.max - mesh->BoundingBox.min;
	float side = std::max({ size.x * mesh->Scale.x, size.y * mesh->Scale.y, size.z * mesh->Scale.z });
	float origin = std::max({ std::abs(mesh->Origin.x), std::abs(mesh->Origin.y), std::abs(mesh->Origin.z) });
	float reach = ((side * 0.5f + origin) * actor->DrawScale()) * 1.7320510149002075f;
	return reach * reach >= distance;
}

// An actor's rectangle as the original's FDynamicSprite::Setup makes it
// (Render.dll 0x10b23910), its sums floats'
bool VisibleFrame::SpriteRectangle(ProxyCandidate& candidate, ProxyRect& rect)
{
	// Only a mesh or a sprite has one: at the depth of the actor's location,
	// none when that is behind the viewer, but for a mod's renderer that
	// keeps a mesh reaching past the eye.
	vec3 location = Clipper.ToView(candidate.Location);
	rect.Z = location.z;
	if (location.z < 0.0f && !(candidate.Mesh && engine->render->MeshesBehindEye && ReachesPastEye(candidate.Actor, ViewLocation.xyz())))
		return false;

	if (candidate.Mesh)
	{
		if (!candidate.MeshBoxMade)
		{
			candidate.MeshBox = MeshRenderBox(candidate.Actor, candidate.Actor->Mesh());
			candidate.MeshBoxMade = true;
		}
		BspClipper::BoxRect box = Clipper.ProjectBox(candidate.MeshBox);
		if (box.Kind == BspClipper::BoxRect::Behind || box.Kind == BspClipper::BoxRect::Outside)
			return false;
		rect.X1 = box.X0;
		rect.X2 = box.X1;
		rect.Y1 = box.TopY;
		rect.Y2 = box.BottomY;
		return rect.Y1 < rect.Y2;
	}

	// A sprite: the texture's size at the draw scale, around where the
	// location lands, each side rounded up; none nearer than a unit, nor
	// whose right edge's pixel is the frame's first or before it, or whose
	// left edge's is its last or past it (0x10b23c85-0x10b23c9a)
	if (location.z <= 1.0f)
		return false;
	float scale = Clipper.ViewProjection() / location.z;
	auto sides = [&](float middle, float half, int size, int& first, int& last)
	{
		first = std::clamp((int)std::ceil(std::clamp(middle - half, -1.0f, (float)size + 1.0f)), 0, size);
		last = std::clamp((int)std::ceil(std::clamp(half + middle, -1.0f, (float)size + 1.0f)), 0, size);
		if (first > last)
			std::swap(first, last);
	};
	sides(location.x * scale + (float)Frame.X * 0.5f, candidate.HalfWidth * scale, Frame.X, rect.X1, rect.X2);
	if (rect.X2 <= 0 || rect.X1 >= Frame.X - 1)
		return false;
	sides(location.y * scale + (float)Frame.Y * 0.5f, candidate.HalfHeight * scale, Frame.Y, rect.Y1, rect.Y2);
	return rect.Y1 < rect.Y2;
}

// The polygon cut to the view's four sides, which all meet at the eye, so
// no plane before it cuts it, and in a mirror's or a warp zone's frame to
// its plane, as the original's ClipBspSurf cuts a surface for the walk to
// save (Render.dll 0x10b14cb0; the plane, a mirror frame's NearClip, at
// 0x10b1545e): a point put in where an edge crosses a side, then each point
// beyond it taken out
void VisibleFrame::ViewPolygon(const vec3* points, int count, Array<vec3>& out) const
{
	out.assign(points, points + count);
	mat3 back = mat3::transpose(mat3(Frame.WorldToView));
	vec3 translation(Frame.WorldToView[12], Frame.WorldToView[13], Frame.WorldToView[14]);
	vec4 planes[5];
	int numPlanes = 0;
	const float* slopes = Clipper.ViewSlopes();
	for (const vec3& side : { vec3(1.0f, 0.0f, slopes[0]), vec3(-1.0f, 0.0f, slopes[1]), vec3(0.0f, 1.0f, slopes[2]), vec3(0.0f, -1.0f, slopes[3]) })
		planes[numPlanes++] = vec4(back * side, dot(side, translation));
	if (PortalPlane.x != 0.0f || PortalPlane.y != 0.0f || PortalPlane.z != 0.0f)
		planes[numPlanes++] = PortalPlane;

	Array<float> dist;
	for (int k = 0; k < numPlanes && !out.empty(); k++)
	{
		const vec4& plane = planes[k];
		dist.clear();
		for (const vec3& p : out)
			dist.push_back(dot(plane, vec4(p, 1.0f)));
		for (size_t i = 0; i < out.size(); i++)
		{
			size_t next = (i + 1) % out.size();
			if ((dist[i] > 0.0f && dist[next] < 0.0f) || (dist[i] < 0.0f && dist[next] > 0.0f))
			{
				vec3 p = out[i] + (out[next] - out[i]) * (dist[i] / (dist[i] - dist[next]));
				out.insert(out.begin() + i + 1, p);
				dist.insert(dist.begin() + i + 1, 0.0f);
				i++;
			}
		}
		size_t kept = 0;
		for (size_t i = 0; i < out.size(); i++)
		{
			if (dist[i] >= 0.0f)
				out[kept++] = out[i];
		}
		out.resize(kept);
	}
}

vec3 VisibleFrame::TileOffset(const vec3& location) const
{
	if (!Frame.PolygonsAtFX15 || Frame.X <= 0 || Frame.Y <= 0)
		return vec3(0.0f);

	// The device's half pixel (PolygonShift) taken back at the location's
	// depth, in the view's plane: half a pixel there is the frustum's
	// tangent over the frame's size, times the depth.
	float z = (Frame.WorldToView * vec4(location, 1.0f)).z;
	return ViewToWorld * vec3(-z * FrustumTanX / Frame.X, -z * FrustumTanY / Frame.Y, 0.0f);
}

// Every actor's occlusion proxy starts at the BSP's root, as the original's
// SetupDynamics hands each actor it does not pass over to FDynamicSprite at
// node 0 (Render.dll 0x10b22d90, 0x10b233c0): cut at each plane on its way
// down (0x10b23e30), each piece tested where it comes to rest, a piece past
// a wall's plane on the wall's far side whatever node the actor lies under.
// The level's actors in its list's order; a mover has none, the brush
// tracker filing it, nor has an actor drawn as its render iterator's items,
// which have their own (ProcessRenderIterators).
void VisibleFrame::AddActorProxies()
{
	// None while the actors are hidden, SetupDynamics taking none
	// (RenderSubsystem::ActorsShown)
	if (!engine->render->ActorsShown)
		return;
	if (Lockstep::On && std::getenv("LOCKSTEP_DRAWN"))
	{
		// The frame's size and view, told as they change
		static std::string told;
		char line[256];
		std::snprintf(line, sizeof(line), "frame %d by %d at %d,%d from %.6f,%.6f,%.6f along %.6f,%.6f,%.6f", Frame.X, Frame.Y, Frame.XB, Frame.YB, ViewLocation.x, ViewLocation.y, ViewLocation.z, Frame.WorldToView[2], Frame.WorldToView[6], Frame.WorldToView[10]);
		if (told != line)
			Lockstep::DrawnLine(told = line);
	}
	bool hasRenderIterators = PropOffsets_Actor.RenderInterface.Exists();
	// An actor behind a mirror takes one in its frame too, as the original's:
	// its zone's spans alone keep it from counting as drawn

	// In DrawScene's scene, the level's actors are gone through at its first
	// frame alone, which keeps those that may take a proxy in any of its
	// frames: a frame past the main one (PortalDepth over 0) passes over just
	// what a main frame's other actors would be passed over for, the main
	// frame the view's own actor too (VisibleActor::PassedOver)
	RenderSubsystem* render = engine->render.get();
	bool shared = render->ProxyScene >= 0;
	// Both passes below share their items out among the scene's workers,
	// each item's work its own, what they find taken up in the level's order
	SoftwareWorkers* workers = render->SceneWorkers();
	if (workers && workers->Begun())
		workers = nullptr;
	// A script run since they were made (a scripted texture's, a warp
	// zone's Generate, between two of the scene's frames) may have hidden,
	// moved or destroyed an actor: they are made again, as each frame of
	// the original's goes through the actors itself
	if (shared && render->ProxyCandidatesMade && render->ProxyCandidatesRuns != Frame::ScriptRuns)
		render->ProxyCandidatesMade = false;
	if (shared && !render->ProxyCandidatesMade)
	{
		render->ProxyCandidates.clear();
		// Most of a level's actors are hidden -- its lights, its paths, its
		// triggers --, passed over on that flag alone, tested first; each is
		// a miss in the cache, so the actors ahead are fetched while one is
		// gone through, the object eight ahead, its flags four ahead. In runs
		// of the level's list, each run's candidates in order, joined in order.
		const Array<UActor*>& actors = engine->Level->Actors;
		size_t hiddenOffset = PropOffsets_Actor.bHidden.DataOffset;
		size_t count = actors.size();
		int runs = workers && count >= 256 ? workers->Threads() * 4 : 1;
		std::vector<std::vector<ProxyCandidate>> found(runs);
		auto gather = [&](int run, int)
		{
			std::vector<ProxyCandidate>& kept = found[run];
			for (size_t i = count * run / runs, end = count * (run + 1) / runs; i < end; i++)
			{
				if (i + 8 < end && actors[i + 8])
					DXE_PREFETCH(actors[i + 8]);
				if (i + 4 < end && actors[i + 4] && actors[i + 4]->PropertyData.Data)
					DXE_PREFETCH(static_cast<const uint8_t*>(actors[i + 4]->PropertyData.Data) + hiddenOffset);
				UActor* actor = actors[i];
				if (!actor || actor->bHidden() || actor->bDeleteMe() || UObject::TryCast<UMover>(actor))
					continue;
				if (hasRenderIterators && actor->RenderInterface())
					continue;
				if (VisibleActor::PassedOver(actor, 1))
					continue;
				ProxyCandidate candidate;
				if (!MakeProxyCandidate(actor, candidate))
					continue;
				candidate.MainPassedOver = VisibleActor::PassedOver(actor, 0);
				kept.push_back(candidate);
			}
		};
		if (runs > 1)
			workers->Run(runs, gather);
		else
			gather(0, 0);
		for (const std::vector<ProxyCandidate>& kept : found)
			render->ProxyCandidates.insert(render->ProxyCandidates.end(), kept.begin(), kept.end());
		render->ProxyCandidatesMade = true;
		render->ProxyCandidatesRuns = Frame::ScriptRuns;
	}
	if (shared)
	{
		// Each candidate's rectangle in this frame, then its proxy added in
		// the candidates' order (AddOcclusionProxy's own steps)
		Array<ProxyCandidate>& candidates = render->ProxyCandidates;
		size_t count = candidates.size();
		ProxyRects.resize(count);
		auto rectangle = [&](size_t i)
		{
			ProxyCandidate& candidate = candidates[i];
			ProxyRect& rect = ProxyRects[i];
			rect.Taken = false;
			if (PortalDepth == 0 && candidate.MainPassedOver)
				return;
			if (candidate.Actor->LastRenderTime() == Now)
				return;
			rect.Taken = SpriteRectangle(candidate, rect);
		};
		const size_t perItem = 16;
		int items = (int)((count + perItem - 1) / perItem);
		if (workers && items > 1)
		{
			workers->Run(items, [&](int item, int)
			{
				for (size_t i = (size_t)item * perItem, end = std::min(count, i + perItem); i < end; i++)
					rectangle(i);
			});
		}
		else
		{
			for (size_t i = 0; i < count; i++)
				rectangle(i);
		}
		for (size_t i = 0; i < count; i++)
		{
			const ProxyRect& rect = ProxyRects[i];
			if (rect.Taken)
				AddProxyRectangle(candidates[i].Actor, rect);
		}
		return;
	}

	for (UActor* actor : engine->Level->Actors)
	{
		if (!actor || actor->bDeleteMe() || UObject::TryCast<UMover>(actor))
			continue;
		if (hasRenderIterators && actor->RenderInterface())
			continue;
		if (VisibleActor::PassedOver(actor, PortalDepth))
			continue;

		AddOcclusionProxy(actor);
	}
}

bool VisibleFrame::MakeProxyCandidate(UActor* actor, ProxyCandidate& candidate)
{
	EDrawType dt = (EDrawType)actor->DrawType();
	candidate.Actor = actor;
	candidate.Bounds = actor->BspInfo.BoundingBox;
	candidate.Location = actor->Location();
	if (dt == DT_Mesh && actor->Mesh())
	{
		candidate.Mesh = true;
		return true;
	}
	if ((dt == DT_Sprite || dt == DT_SpriteAnimOnce) && actor->Texture())
	{
		candidate.HalfWidth = actor->Texture()->USize() * actor->DrawScale() * 0.5f;
		candidate.HalfHeight = actor->Texture()->VSize() * actor->DrawScale() * 0.5f;
		return true;
	}
	return false;
}

void VisibleFrame::AddOcclusionProxy(UActor* actor)
{
	if (actor->LastRenderTime() == Now)
		return;

	// Only a mesh or a sprite gets one, as the original's sprites.
	ProxyRect rect;
	if (SpriteRectangle(actor, rect))
		AddProxyRectangle(actor, rect);
}

void VisibleFrame::AddProxyRectangle(UActor* actor, const ProxyRect& rect)
{
	// The rectangle set back in the world at its depth, however near the
	// eye, as the original's FDynamicSprite sets it (Render.dll 0x10b233c0)
	OcclusionProxy proxy;
	proxy.Actor = actor;
	proxy.X1 = rect.X1;
	proxy.X2 = rect.X2;
	proxy.Y1 = rect.Y1;
	proxy.Y2 = rect.Y2;
	float scale = rect.Z / Clipper.ViewProjection();
	auto toWorld = [&](int x, int y) { return Clipper.ToWorld(vec3(((float)x - (float)Frame.X * 0.5f) * scale, ((float)y - (float)Frame.Y * 0.5f) * scale, rect.Z)); };
	proxy.Corners[0] = toWorld(proxy.X1, proxy.Y1);
	proxy.Corners[1] = toWorld(proxy.X2, proxy.Y1);
	proxy.Corners[2] = toWorld(proxy.X2, proxy.Y2);
	proxy.Corners[3] = toWorld(proxy.X1, proxy.Y2);

	OcclusionFragment fragment;
	fragment.Proxy = (int)Proxies.size();
	fragment.StartY = proxy.Y1;
	fragment.EndY = proxy.Y2;
	Proxies.push_back(proxy);
	FragmentStack.push_back((int)Fragments.size());
	Fragments.push_back(fragment);
}

// Each piece goes to the side of the plane its proxy lies on -- the viewer's
// side into NearFragments, the far side onto the stack --, whole where no
// corner of the proxy is more than 0.01 on the other, and nowhere where none
// is on either. Across it the piece's rows are cut, as the original cuts
// them (Render.dll 0x10b23e30): by the line the plane makes across the whole
// proxy, not the piece, so a piece whose rows the line does not reach, cut
// off by a plane before, goes whole to both sides; its rows over the line
// and under it go to the side of the proxy's corner there. The sums are
// floats', as its x87 is held to 24 bits while it draws.
void VisibleFrame::SplitFragments(size_t first, size_t count, const vec4& plane, bool viewerInFront)
{
	const double epsilon = 0.01;
	auto give = [&](bool front, int index)
	{
		if (front == viewerInFront)
			NearFragments.push_back(index);
		else
			FragmentStack.push_back(index);
	};
	for (size_t i = 0; i < count; i++)
	{
		// Read before the pool grows: the pieces go into it last
		int index = FragmentStack[first + i];
		const OcclusionFragment piece = Fragments[index];
		const OcclusionProxy& proxy = Proxies[piece.Proxy];
		if (proxy.Actor->LastRenderTime() == Now)
			continue;

		float dist[4];
		int frontCorners = 0, backCorners = 0;
		for (int v = 0; v < 4; v++)
		{
			const vec3& corner = proxy.Corners[v];
			dist[v] = ((corner.x * plane.x + corner.z * plane.z) + corner.y * plane.y) + plane.w;
			if (dist[v] > epsilon)
				frontCorners++;
			else if (dist[v] < -epsilon)
				backCorners++;
		}
		if (backCorners == 0 || frontCorners == 0)
		{
			if (frontCorners)
				give(true, index);
			else if (backCorners)
				give(false, index);
			continue;
		}

		// Where the plane crosses the rectangle's sides, on screen
		const float cornerX[4] = { (float)proxy.X1, (float)proxy.X2, (float)proxy.X2, (float)proxy.X1 };
		const float cornerY[4] = { (float)proxy.Y1, (float)proxy.Y1, (float)proxy.Y2, (float)proxy.Y2 };
		vec2 ends[4];
		int numEnds = 0;
		for (int v = 0, before = 3; v < 4; before = v++)
		{
			if (dist[before] * dist[v] < 0.0f)
			{
				float t = dist[before] / (dist[before] - dist[v]);
				ends[numEnds++] = vec2((cornerX[v] - cornerX[before]) * t + cornerX[before], (cornerY[v] - cornerY[before]) * t + cornerY[before]);
			}
		}
		int top = 0, bottom = -1;
		if (numEnds >= 2)
		{
			if (ends[0].y > ends[1].y)
				std::swap(ends[0], ends[1]);
			top = std::max(fistp(ends[0].y - 0.5f), piece.StartY);
			bottom = std::min(fistp(ends[1].y - 0.5f), piece.EndY);
		}
		if (top > bottom)
		{
			give(true, index);
			give(false, index);
			continue;
		}

		// The rows the line crosses to both, cut, the left of it to the side
		// its slope and the top corners tell; those over it and under it
		// whole to one
		bool frontLeft = ends[1].x < ends[0].x ? dist[0] >= 0.0f : dist[1] < 0.0f;
		OcclusionFragment sides[2] = { piece, piece }; // the back's, the front's
		for (OcclusionFragment& side : sides)
		{
			side.StartY = top;
			side.EndY = bottom;
		}
		if (top > piece.StartY)
			sides[dist[0] >= 0.0f ? 1 : 0].StartY = piece.StartY;
		if (bottom < piece.EndY)
			sides[dist[2] < 0.0f ? 0 : 1].EndY = piece.EndY;
		if (top < bottom)
		{
			float slope = (ends[1].x - ends[0].x) * 65536.0f / (ends[1].y - ends[0].y);
			OcclusionCut cut;
			cut.Before = piece.Cut;
			cut.Y = top;
			cut.EndY = bottom;
			cut.Step = ftol(slope);
			cut.X = ftol((((float)top + 1.0f) - ends[0].y) * slope + ends[0].x * 65536.0f);
			for (int side = 0; side < 2; side++)
			{
				cut.Left = (side == 1) == frontLeft;
				sides[side].Cut = (int)Cuts.size();
				Cuts.push_back(cut);
			}
		}
		for (int side = 1; side >= 0; side--)
		{
			if (sides[side].EndY <= sides[side].StartY)
				continue;
			give(side == 1, (int)Fragments.size());
			Fragments.push_back(sides[side]);
		}
	}
}

void VisibleFrame::TestFragment(int index)
{
	const OcclusionFragment& fragment = Fragments[index];
	const OcclusionProxy& proxy = Proxies[fragment.Proxy];
	if (proxy.Actor->LastRenderTime() == Now)
		return;

	bool told = Lockstep::On && Lockstep::Drawing(proxy.Actor);
	if (told)
		Lockstep::DrawnLine(proxy.Actor->Name.ToString() + " piece rows " + std::to_string(fragment.StartY) + " to " + std::to_string(fragment.EndY));
	for (int y = fragment.StartY; y < fragment.EndY; y++)
	{
		int x0 = proxy.X1, x1 = proxy.X2;
		for (int c = fragment.Cut; c >= 0; c = Cuts[c].Before)
		{
			const OcclusionCut& cut = Cuts[c];
			if (y < cut.Y || y >= cut.EndY)
				continue;
			int x = (int)((uint32_t)cut.X + (uint32_t)cut.Step * (uint32_t)(y - cut.Y)) >> 16;
			if (cut.Left)
				x1 = std::min(x1, x);
			else
				x0 = std::max(x0, x);
		}
		if (told)
			Lockstep::DrawnLine(" " + std::to_string(y) + ": " + std::to_string(x0) + " to " + std::to_string(x1) + ", free" + Clipper.FreeText(y));
		if (x0 < x1 && Clipper.IsVisible((int16_t)y, (int16_t)x0, (int16_t)x1))
		{
			proxy.Actor->LastRenderTime() = Now;
			// What of it shows is drawn, though its box, tested as the walk
			// met its node, was hidden: the original draws an actor by this
			// alone
			if (!proxy.Item)
				VisibleActor::List(this, proxy.Actor);
			return;
		}
	}
}

void VisibleFrame::TestLeafFragments(size_t first, size_t count, bool outside, int zone)
{
	// Pieces that come to a leaf inside solid are not drawn, nor are those
	// in a zone no visible portal has led to yet, or one all filled: each is
	// tested against its zone's own spans (0x10b173d0).
	if (!outside || !ChooseZone(zone))
	{
		for (size_t i = 0; Lockstep::On && i < count; i++)
		{
			UActor* actor = Proxies[Fragments[FragmentStack[first + i]].Proxy].Actor;
			if (Lockstep::Drawing(actor))
				Lockstep::DrawnLine(actor->Name.ToString() + (outside ? " in unseen zone " + std::to_string(zone) : std::string(" in solid")));
		}
		return;
	}
	for (size_t i = 0; i < count; i++)
		TestFragment(FragmentStack[first + i]);
}

// The grid of what is seen in a zone, false with nothing of it left to show.
// A view from outside every zone, zone 0's, has the one for them all: the
// original masks each zone's number by the view's (0x10b173d0).
bool VisibleFrame::ChooseZone(int zone)
{
	return Clipper.ChooseZone(ViewZone == 0 ? 0 : zone);
}

// A surface drawn that leaves nothing of its zone to show has the walk pass
// over the subtrees that hold no other zone seen (0x10b173d0), until another
// portal shows it again
void VisibleFrame::DropFilledZone(int zone)
{
	if (!ChooseZone(zone))
		SeenZoneMask &= ~(1ULL << (zone & 63));
}

void VisibleFrame::MarkZoneSeen(int zone)
{
	if (zone >= 0 && (size_t)zone < ZoneSeenFrame.size())
	{
		ZoneSeenFrame[zone] = FrameCounter;
		SeenZoneMask |= 1ULL << (zone & 63);
	}
}

void VisibleFrame::ProcessRenderIterators()
{
	// An actor with a RenderIteratorClass is drawn as the items its
	// iterator lists, and gets no sprite of its own. Each scene frame: Init
	// with the viewer, First, then until IsDone an item for the actor
	// CurrentItem gives, and Next. The iterators move one proxy actor from
	// item to item, so each item keeps what the proxy was as it was listed
	// (dx-reverse-info/render-dll.md, render iterators).
	UPlayerPawn* viewer = UObject::TryCast<UPlayerPawn>(engine->viewport->Actor());
	if (!engine->render->ActorsShown)
		return;
	for (UActor* actor : engine->render->IteratorActors)
	{
		if (actor->bDeleteMe())
			continue;
		// Hidden, or kept from this viewer, it lists nothing: the original
		// asks that before its iterator (SetupDynamics, Render.dll 0x10b22e7b)
		if (VisibleActor::PassedOver(actor, PortalDepth))
			continue;
		URenderIterator* iterator = actor->RenderInterface();
		if (!iterator)
			continue;

		iterator->Init(viewer);
		iterator->First();
		while (!iterator->IsDone())
		{
			UActor* item = iterator->CurrentItem();
			iterator->Next();
			if (!item)
				continue;

			EDrawType dt = (EDrawType)item->DrawType();
			float extent;
			if (dt == DT_Mesh && item->Mesh())
			{
				// A proxy is a plain effect with no collision, so size the
				// box from the mesh itself
				const BBox& meshBox = item->Mesh()->BoundingBox;
				extent = std::max(length(meshBox.extents()) * item->DrawScale(), item->CollisionRadius() + item->CollisionHeight());
			}
			else if ((dt == DT_Sprite || dt == DT_SpriteAnimOnce) && item->Texture())
			{
				UTexture* texture = item->Texture();
				extent = std::max(texture->USize(), texture->VSize()) * item->DrawScale() * 0.5f;
			}
			else
			{
				continue;
			}

			vec3 location = item->Location();
			BBox box(location - vec3(extent), location + vec3(extent));
			if (!Clipper.IsAABBVisible(box))
				continue;

			// The proxy counts as drawn if some item survives the world in
			// front of it
			size_t before = Proxies.size();
			AddOcclusionProxy(item);
			if (Proxies.size() > before)
				Proxies.back().Item = true;

			VisibleIteratorItem visitem;
			visitem.Actor = item;
			visitem.Type = dt;
			visitem.Location = location;
			visitem.Rotation = item->Rotation();
			visitem.DrawScale = item->DrawScale();
			visitem.ScaleGlow = item->ScaleGlow();

			vec3 v = location - ViewLocation.xyz();
			AddTranslucent(ActorTranslucentList(item), VisibleTranslucent(visitem, dot(v, v)));
		}
	}
}

void VisibleFrame::SetupSceneFrame(const mat4& worldToView)
{
	Frame.XB = engine->viewport->ViewportX();
	Frame.YB = engine->viewport->ViewportY();
	Frame.X = engine->viewport->ViewportWidth();
	Frame.Y = engine->viewport->ViewportHeight();
	Frame.FX = (float)engine->viewport->ViewportWidth();
	Frame.FY = (float)engine->viewport->ViewportHeight();

	if (engine->render->ViewportRect.Set)
	{
		// A ViewportWindow's frame, and its mirrors', warp zones' and sky's:
		// the rectangle RenderSubsystem::DrawViewport takes from the window
		Frame.XB = engine->render->ViewportRect.X;
		Frame.YB = engine->render->ViewportRect.Y;
		Frame.X = engine->render->ViewportRect.Width;
		Frame.Y = engine->render->ViewportRect.Height;
		Frame.FX = (float)Frame.X;
		Frame.FY = (float)Frame.Y;
	}
	else if (engine->dxRootWindow && engine->dxRootWindow->RenderViewportSet && !TNMHooks::Get().SceneWhole())
	{
		float virtscale = engine->dxRootWindow->GetVirtualScale();
		float x = engine->dxRootWindow->renderX();
		float y = engine->dxRootWindow->renderY();
		float w = engine->dxRootWindow->renderWidth();
		float h = engine->dxRootWindow->renderHeight();

		// Center, scale and possibly extend viewport if it covers the entire root window
		if (x <= 0.0f && w >= engine->dxRootWindow->Width())
		{
			x = 0.0f;
			w = (float)engine->viewport->ViewportWidth();
		}
		else
		{
			x = (engine->dxRootWindow->UsedX + x) * virtscale;
			w *= virtscale;
		}
		if (y <= 0.0f && h >= engine->dxRootWindow->Height())
		{
			y = 0.0f;
			h = (float)engine->viewport->ViewportHeight();
		}
		else
		{
			y = (engine->dxRootWindow->UsedY + y) * virtscale;
			h *= virtscale;
		}

		// A pixel at the least and 16,384 at the most: a frame of no width
		// had no aspect, and one past an int's range no size at all
		w = clamp(w, 1.0f, 16384.0f);
		h = clamp(h, 1.0f, 16384.0f);

		Frame.X = (int)w;
		Frame.Y = (int)h;
		Frame.XB = (int)std::round(x);
		Frame.YB = (int)std::round(y);
		Frame.FX = w;
		Frame.FY = h;
	}

	Frame.FX2 = Frame.FX * 0.5f;
	Frame.FY2 = Frame.FY * 0.5f;
	Frame.PolygonsAtFX15 = true;
	Frame.ObjectToWorld = mat4::identity();
	Frame.WorldToView = worldToView;
	Frame.FovAngle = HorPlusFovAngle(engine->CameraFovAngle, Frame.FX, Frame.FY);
	float Aspect = Frame.FY / Frame.FX;
	float RProjZ = (float)std::tan(radians(Frame.FovAngle) * 0.5f);
	Frame.Projection = mat4::frustum(-RProjZ, RProjZ, -Aspect * RProjZ, Aspect * RProjZ, 1.0f, 32768.0f, handedness::left, clipzrange::zero_positive_w);
	FrustumTanX = RProjZ;
	FrustumTanY = Aspect * RProjZ;
}

// The walk takes the level's BSP with the movers' polygons the brush tracker
// filed into it, their nodes past the level's own, as the original's walk
// takes them, nodes of the level's own (OccludeBsp, Render.dll 0x10b173d0;
// dx-reverse-info render-dll.md, which actors are drawn): their planes cut
// the proxies, a solid one's back is solid, and their polygons fill the
// spans (ProcessFiledSurface). With no tracker, the level's own BSP.
void VisibleFrame::ProcessNode(int nodeIndex, size_t fragFirst, size_t fragCount, bool outside)
{

	UModel* model = engine->Level->Model;
	const Array<BspNode>& nodes = engine->Level->Collision.LineNodes();
	const int levelNodes = (int)model->Nodes.size();
	const BspNode* node = &nodes[nodeIndex];

	// The occlusion proxies' pieces that came down into this node's space
	// are FragmentStack[fragFirst, +fragCount), every proxy starting at the
	// root (AddActorProxies). All the walk has drawn so far lies in front
	// of them. Outside is whether this node's space is empty, not solid.
	size_t base = FragmentStack.size();
	engine->render->PanelStats.NodesVisited++;

	// A subtree with no zone seen so far is passed over, and what came down
	// into it, as the original's (0x10b173d0); a view outside every zone sees
	// them all
	if (ViewZone != 0 && (node->ZoneMask & SeenZoneMask) == 0)
		return;

	// Skip node if its AABB is not visible -- and what came down into its
	// space with it, as the original drops it. A filed node has none. Its
	// rectangle worked out ahead, where it was (WalkAhead), its test here.
	// One whose box hid when last tested is tested; any other in one world
	// drawn of 16, by its index, and taken as showing in the rest, as the
	// original's (0x10b17b0d): the walk goes on into some that are hidden,
	// and an actor there may count as drawn.
	bool levelNode = nodeIndex < levelNodes;
	uint8_t* flags = levelNode ? &model->Nodes[nodeIndex].NodeFlags : nullptr;
	if (node->RenderBound != -1 && flags && !(*flags & NF_BoxOccluded) && ((nodeIndex ^ engine->render->WorldCounter) & 15) != 0)
	{
		AheadUsed->Visited(nodeIndex, true);
	}
	else if (node->RenderBound != -1)
	{
		const BspClipper::BoxRect* box = levelNode ? AheadUsed->Box(nodeIndex) : nullptr;
		uint64_t zones = ViewZone == 0 ? ~0ull : node->ZoneMask & SeenZoneMask;
		bool visible = box ? Clipper.TestBox(*box, zones) : Clipper.IsAABBVisible(model->Bounds[node->RenderBound], zones);
		if (levelNode)
		{
			AheadUsed->Visited(nodeIndex, visible);
			if (Lockstep::DrawnRow() >= 0)
			{
				BspClipper::BoxRect rect = Clipper.ProjectBox(model->Bounds[node->RenderBound]);
				Lockstep::DrawnLine("box " + std::to_string(node->RenderBound) + (visible ? " shows" : " hides") + " at " + std::to_string(rect.X0) + "," + std::to_string(rect.TopY) + " to " + std::to_string(rect.X1) + "," + std::to_string(rect.BottomY) + " kind " + std::to_string(rect.Kind) + " node " + std::to_string(nodeIndex) + " mask " + std::to_string(node->ZoneMask) + " seen " + std::to_string(SeenZoneMask));
			}
			// Written as it changes alone: the walk's workers read the nodes
			uint8_t now = visible ? *flags & ~NF_BoxOccluded : *flags | NF_BoxOccluded;
			if (*flags != now)
				*flags = now;
		}
		if (!visible)
			return;
	}
	else if (levelNode)
	{
		AheadUsed->Visited(nodeIndex, true);
	}

	// Add bsp node actors to the visible set: those filed under a node of the
	// level's own; while the actors are hidden (RenderSubsystem::ActorsShown),
	// the filed movers alone, the level's polygons in the original
	bool actorsShown = engine->render->ActorsShown;
	if (nodeIndex < levelNodes)
	{
		for (UActor* actor = model->Nodes[nodeIndex].ActorList; actor != nullptr; actor = actor->BspInfo.Next)
		{
			if (!actorsShown)
			{
				UMover* mover = UObject::TryCast<UMover>(actor);
				if (!mover || !mover->Filed)
					continue;
			}
			if (actor->LastDrawFrame != FrameCounter)
			{
				actor->LastDrawFrame = FrameCounter;

				VisibleActor visactor;
				visactor.Process(this, actor);
			}
		}
	}

	// Decide which side the plane the camera is
	vec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
	bool swapFrontAndBack = dot(ViewLocation, plane) < 0.0f;
	int back = node->Back;
	int front = node->Front;
	if (swapFrontAndBack)
		std::swap(front, back);

	// Whether each side's space is empty, as the original's ChildOutside
	// works it out: a CSG node's front is, its back is not.
	bool csg = node->NumVertices > 0 && (node->NodeFlags & (NF_NotCsg | 0x20)) == 0;
	bool nearOutside = swapFrontAndBack ? (outside && !csg) : (outside || csg);
	bool farOutside = swapFrontAndBack ? (outside || csg) : (outside && !csg);
	int nearZone = swapFrontAndBack ? node->Zone0 : node->Zone1;
	int farZone = swapFrontAndBack ? node->Zone1 : node->Zone0;

	// The pieces beyond the plane stay on the stack under those on the
	// viewer's side, which the walk takes first. A piece that comes to a
	// leaf is tested there: before this plane's surfaces toward the viewer,
	// after them away from it.
	size_t farFirst = FragmentStack.size();
	NearFragments.clear();
	for (size_t i = 0; Lockstep::On && i < fragCount; i++)
	{
		const OcclusionFragment& piece = Fragments[FragmentStack[fragFirst + i]];
		UActor* actor = Proxies[piece.Proxy].Actor;
		if (Lockstep::Drawing(actor))
			Lockstep::DrawnLine(actor->Name.ToString() + " node " + std::to_string(nodeIndex) + " rows " + std::to_string(piece.StartY) + " to " + std::to_string(piece.EndY));
	}
	SplitFragments(fragFirst, fragCount, plane, !swapFrontAndBack);
	size_t farCount = FragmentStack.size() - farFirst;
	size_t nearFirst = FragmentStack.size();
	for (int index : NearFragments)
		FragmentStack.push_back(index);
	size_t nearCount = FragmentStack.size() - nearFirst;

	// Recursively divide front space (toward the viewer)
	if (front >= 0)
	{
		ProcessNode(front, nearFirst, nearCount, nearOutside);
	}
	else
	{
		TestLeafFragments(nearFirst, nearCount, nearOutside, nearZone);
	}
	FragmentStack.resize(nearFirst);

	// The zones left to show asked again, the near side drawn; and nothing of
	// the plane or beyond it shows where all four corners of the view look
	// away from it (0x10b173d0)
	bool looksAway = true;
	for (const vec3& corner : ViewCorners)
	{
		float along = dot(corner, plane.xyz());
		looksAway = looksAway && (swapFrontAndBack ? along < 0.0f : along > 0.0f);
	}
	if (looksAway || (ViewZone != 0 && (node->ZoneMask & SeenZoneMask) == 0))
	{
		FragmentStack.resize(base);
		return;
	}

	// Draw surfaces on this plane: the level's own, then a mover's polygon
	// filed in it, which hangs at the chain's end
	int poly = nodeIndex;
	while (true)
	{
		// Each coplanar node by its own plane, which may face the other way:
		// the side the viewer is on picks its zone (the original's
		// OccludeBsp, Render.dll 0x10b173d0).
		const BspNode& polynode = nodes[poly];
		vec4 polyPlane = { polynode.PlaneX, polynode.PlaneY, polynode.PlaneZ, -polynode.PlaneW };
		bool polyBehind = dot(ViewLocation, polyPlane) < 0.0f;
		if (Lockstep::DrawnRow() >= 0)
			Lockstep::DrawnLine("at node " + std::to_string(poly));
		if (poly < levelNodes)
			ProcessNodeSurface(&model->Nodes[poly], polyBehind);
		else
			ProcessFiledSurface(poly, polyBehind);

		if (polynode.Plane < 0) break;
		poly = polynode.Plane;
	}

	// Possibly divide back space (away from the viewer)
	if (back >= 0)
	{
		ProcessNode(back, farFirst, farCount, farOutside);
	}
	else
	{
		TestLeafFragments(farFirst, farCount, farOutside, farZone);
	}
	FragmentStack.resize(base);
}

// A mover's polygon the brush tracker filed, met where the walk meets its
// node, as the original's OccludeBsp takes it, a surface of the level's own
// (Render.dll 0x10b173d0): one-sided and seen from behind, passed over by
// its own flags; an opaque one -- neither masked, translucent, modulated nor
// invisible -- and a mirror fill the spans as a wall does, so that what lies
// behind a closed door, an actor's proxy or a zone portal, finds none; a
// portal's zones are seen. VisibleBrush draws it with its mover, and
// ProcessMoverMirrors opened a mirror's frame. A destroyed mover, drawn no
// more, hides nothing.
void VisibleFrame::ProcessFiledSurface(int index, bool behind)
{
	CollisionSystem& collision = engine->Level->Collision;
	const BspNode& node = collision.FiledNode(index);
	if (node.NumVertices < 3 || node.Surf < 0)
		return;
	const BspSurface& surface = collision.LineSurface(node.Surf);
	UMover* mover = UObject::TryCast<UMover>(surface.BrushActor);
	if (!mover || mover->bDeleteMe() || !mover->Brush())
		return;

	// The mover's box tested for its drawing before any of its polygons
	// fills the spans, should the walk meet one before the node the mover
	// is filed under
	if (mover->LastDrawFrame != FrameCounter)
	{
		mover->LastDrawFrame = FrameCounter;
		VisibleActor visactor;
		visactor.Process(this, mover);
	}

	// As one of the level's own (ProcessNodeSurface)
	int zone = behind ? node.Zone0 : node.Zone1;
	uint32_t PolyFlags = surface.PolyFlags;
	if (!ChooseZone(zone) || (ViewZone == 0 && (PolyFlags & PF_Portal)))
		return;
	if (!(PolyFlags & (PF_TwoSided | PF_Portal)) && behind)
		return;
	if (surface.Material)
		PolyFlags |= surface.Material->PolyFlags();

	// Its corners where the tracker filed it, turned round in a mirror's
	// frame as a level surface's are
	int numverts = node.NumVertices;
	vec3* points = engine->render->GetTempVertexBuffer(numverts);
	const vec3* corners = collision.FiledCorners(index);
	mat4 toWorld = mover->BrushToWorld();
	for (int j = 0; j < numverts; j++)
		points[MirrorFlag ? numverts - 1 - j : j] = (toWorld * vec4(corners[j], 1.0f)).xyz();

	// A mirror that reflects this frame: what shows of it is its frame's
	if (PolyFlags & PF_Mirrored)
	{
		for (VisiblePortal& portal : Portals)
		{
			if (portal.Mover != mover || portal.MoverPoly != &mover->Brush()->Polys->Polys[surface.BrushPoly])
				continue;
			size_t before = portal.Spans.size();
			Clipper.CheckPortal(points, numverts, portal.Spans);
			if (portal.Spans.size() != before)
			{
				portal.MirrorZone = zone;
				portal.Bounds.Add(Clipper.LastBounds());
			}
			DropFilledZone(zone);
			return;
		}
	}

	if (LeadsOn(PolyFlags, behind ? node.Zone1 : node.Zone0))
	{
		ZoneSpans.clear();
		if (FillsSpans(PolyFlags))
			Clipper.CheckPortal(points, numverts, ZoneSpans);
		else
			Clipper.ProjectPortal(points, numverts, ZoneSpans);
		if (ZoneSpans.empty())
			return;
		MarkPortalSeen(node, behind);
	}
	else if (!Clipper.CheckSurface(points, numverts, FillsSpans(PolyFlags)))
	{
		return;
	}
	if (!(PolyFlags & PF_Invisible))
		DropFilledZone(zone);

	// The decals on its surface that show on this fragment, counted as drawn
	// (VisibleDecal::StampDecals)
	Array<LevelDecal>* decals = collision.FiledDecals(node.Surf);
	vec3 base, normal;
	if (decals && !decals->empty() && UDecal::SurfaceFrame(engine->Level, node.Surf, base, normal))
		VisibleDecal::StampDecals(this, *decals, base, normal, mover, points, numverts);
}

// Whether a surface takes what it shows through from its zone's spans, as the
// original's (0x10b173d0): an opaque one, a mirror, and an invisible zone
// portal, whose zone ends at it
bool VisibleFrame::FillsSpans(uint32_t polyFlags)
{
	return (polyFlags & PF_NoOcclude) == 0 || (polyFlags & PF_Mirrored) ||
		(polyFlags & (PF_Portal | PF_Invisible)) == (PF_Portal | PF_Invisible);
}

// Whether a zone portal leads into the zone beyond it, or its warp zone's
// frame: one seen through -- masked, translucent, modulated or invisible -- to
// a zone other than 0. An opaque one is a wall (0x10b173d0).
bool VisibleFrame::LeadsOn(uint32_t polyFlags, int zoneBeyond)
{
	return (polyFlags & PF_Portal) && (polyFlags & PF_NoOcclude) && zoneBeyond != 0;
}

// A portal some of which shows, from a zone seen, has the zone beyond it seen
// through what shows (ZoneSpans): its render time is what stasis and the AI
// events read for actors there.
void VisibleFrame::MarkPortalSeen(const BspNode& node, bool behind)
{
	auto& zones = engine->Level->Model->Zones;
	int zone = behind ? node.Zone1 : node.Zone0;
	if ((size_t)zone < zones.size())
		zones[zone].LastRenderTime = engine->LevelInfo->TimeSeconds();
	MarkZoneSeen(zone);
	Clipper.GiveSpans(zone, ZoneSpans);
	if (Lockstep::On && std::getenv("LOCKSTEP_DRAWN"))
	{
		std::string text = "portal of surface " + std::to_string(node.Surf) + " to zone " + std::to_string(zone) + " flags " + std::to_string(engine->Level->Collision.LineSurface(node.Surf).PolyFlags) + ":";
		for (size_t i = 0; i < ZoneSpans.size() && i < 4; i++)
			text += " " + std::to_string(ZoneSpans[i].y) + ":" + std::to_string(ZoneSpans[i].x0) + "-" + std::to_string(ZoneSpans[i].x1);
		Lockstep::DrawnLine(text + " of " + std::to_string(ZoneSpans.size()));
	}
}

void VisibleFrame::ProcessNodeSurface(BspNode* node, bool front)
{
	if (node->NumVertices < 3 || node->Surf < 0)
		return;

	UModel* model = engine->Level->Model;
	const BspSurface& surface = model->Surfaces[node->Surf];

	// The surface's points, gathered only when a test needs them: over half
	// the surfaces in view are one-sided back faces, skipped below without.
	int numverts = node->NumVertices;
	vec3* points = nullptr;
	auto gatherPoints = [&]()
	{
		points = engine->render->GetTempVertexBuffer(numverts);
		BspVert* v = &model->Vertices[node->VertPool];
		if (MirrorFlag)
		{
			for (int j = 0; j < numverts; j++)
			{
				points[numverts - 1 - j] = model->Points[v[j].Vertex];
			}
		}
		else
		{
			for (int j = 0; j < numverts; j++)
			{
				points[j] = model->Points[v[j].Vertex];
			}
		}
	};

	uint32_t PolyFlags = surface.PolyFlags;

	// A surface seen from a zone not seen itself has no spans to show in, and
	// from outside every zone a zone portal is passed over (0x10b17fdc)
	int nearZone = front ? node->Zone0 : node->Zone1;
	if (!ChooseZone(nearZone) || (ViewZone == 0 && (PolyFlags & PF_Portal)))
		return;
	// The grid drops a zone it leaves nothing of once the surface is drawn,
	// a sky's, a warp zone's and a mirror's among them; an invisible one's
	// return comes before it, as the original's
	struct ZoneEnd
	{
		VisibleFrame* frame;
		int zone;
		bool drawn = false;
		~ZoneEnd() { if (drawn) frame->DropFilledZone(zone); }
	} zoneEnd{ this, nearZone };

	// A one-sided surface seen from behind is passed over first, a sky, a
	// warp zone and a mirror among them, by the surface's own flags: the
	// original's OccludeBsp (Render.dll 0x10b173d0) tests the surface's
	// with the viewport's ExtraPolyFlags at 0x10b17fc9, before anything
	// else, and ORs its texture's in only after (0x10b181b2), so a texture's
	// PF_TwoSided shows no surface from behind. Its test passes over a
	// surface more than a unit behind the eye (0x10b17fb9) and passes on one
	// within a unit, which no frame of the original's then shows either
	// (BackFaceConsole's views C and E). ExtraPolyFlags, which
	// UViewport::Lock sets as it locks (Engine.dll 0x10373750), is
	// PF_NoMerge with the viewer's RendMap at REN_Zones or REN_PolyCuts and
	// none otherwise: never PF_TwoSided or PF_Portal, so DXEngine keeps
	// none. A zone portal leads into the zone beyond it from either side, as
	// the original takes it. In a closed level a front face drawn earlier
	// already hides a back face, so a back face hides nothing either: the
	// clipper's test is skipped for over half of the surfaces in view. A
	// mirror's frame is seen from the reflected eye, its ViewLocation.
	if (!(PolyFlags & (PF_TwoSided | PF_Portal)))
	{
		vec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
		if (dot(ViewLocation, plane) < 0.0f)
			return;
	}

	// The texture's flags, a surface with none taking none, as the
	// original's OccludeBsp ORs in the surface's own texture's alone
	// (Render.dll 0x10b181a3-0x10b181b2): the level's DefaultTexture it is
	// drawn with (VisibleNode) gives it none
	if (surface.Material)
		PolyFlags |= surface.Material->PolyFlags();

	VisibleNode info;
	info.Node = node;
	info.ViewerBehind = front;
	info.PolyFlags = PolyFlags;

	// A sky's and a warp zone's frames open three deep at most, as a
	// mirror's, as the original's OccludeBsp opens them (Render.dll
	// 0x10b173d0, Recursion < 3); deeper, the surface is drawn as it is
	if (PortalDepth < engine->render->MaxFrameDepth)
	{
		if ((PolyFlags & (PF_FakeBackdrop | PF_Invisible)) == PF_FakeBackdrop)
		{
			int zone = front ? node->Zone1 : node->Zone0;
			UZoneInfo* zoneInfo = engine->GetZoneActor(zone);
			if (zoneInfo->SkyZone())
			{
				// Its spans appended to its sky zone's frame's, its rows
				// worked out ahead where they were (WalkAhead), else here from
				// its points; a frame of its own made only when some show.
				// Each sky surface's spans were an array of their own, copied
				// into the frame's: 2.8 ms of Liberty Island's frame on the
				// Xbox 360, its sky's surfaces tall and many.
				USkyZoneInfo* skyZone = zoneInfo->SkyZone();
				VisiblePortal* frame = nullptr;
				for (auto& p : Portals)
				{
					if (p.SkyZone == skyZone)
					{
						frame = &p;
						break;
					}
				}
				if (!frame)
					SkySpans.clear();
				Array<PortalSpan>& spans = frame ? frame->Spans : SkySpans;
				size_t before = spans.size();
				if (const BspClipper::PolygonRows* rows = AheadUsed->Polygon((int)(node - model->Nodes.data())))
				{
					Clipper.CheckPortal(*rows, numverts, spans);
				}
				else
				{
					gatherPoints();
					Clipper.CheckPortal(points, numverts, spans);
				}
				if (spans.size() != before)
				{
					if (frame)
					{
						frame->Nodes.push_back(info);
						frame->Bounds.Add(Clipper.LastBounds());
					}
					else
					{
						VisiblePortal portal;
						portal.Nodes.push_back(info);
						portal.SkyZone = skyZone;
						portal.Spans.swap(SkySpans);
						portal.Bounds = Clipper.LastBounds();
						Portals.push_back(std::move(portal));
					}
					zoneEnd.drawn = true;
				}
				return;
			}
		}
		else if (PolyFlags & PF_Portal)
		{
			int portalZone = front ? node->Zone1 : node->Zone0;
			if (LeadsOn(PolyFlags, portalZone))
			{
				UWarpZoneInfo* warpZone = UObject::TryCast<UWarpZoneInfo>(engine->GetZoneActor(portalZone));
				// The other side generated first when the zone has none, and
				// with none still (a cross-level warp's; an OtherSideURL that
				// names no zone of the level) no frame, the surface drawn as it
				// is: the original's OccludeBsp (Render.dll 0x10b173d0) calls
				// the zone's Generate and opens the frame only with the other
				// side set. The transforms dereferenced a missing other side.
				if (warpZone && !warpZone->OtherSideActor())
				{
					// The walk's workers read the level's nodes, which the
					// script may refile (a mover moved): they stop first, and
					// the walk works the rest out itself
					AheadUsed->Abandon();
					CallEvent(warpZone, "Generate", {});
				}
				if (warpZone && warpZone->OtherSideActor())
				{
					gatherPoints();
					Array<PortalSpan> spans = Clipper.CheckPortal(points, numverts);
					zoneEnd.drawn = !spans.empty();
					if (!spans.empty())
					{
						for (auto& p : Portals)
						{
							if (p.WarpZone == warpZone)
							{
								p.Nodes.push_back(info);
								p.Spans.insert(p.Spans.end(), spans.begin(), spans.end());
								return;
							}
						}
						VisiblePortal portal;
						portal.Nodes.push_back(info);
						portal.WarpZone = warpZone;
						portal.Spans = std::move(spans);
						Portals.push_back(std::move(portal));
					}
					return;
				}
			}
		}
		// A mirror opens a frame three frames deep at most, a sky's and a warp
		// zone's counted, as the original's (Render.dll OccludeBsp
		// 0x10b173d0, Recursion < 3); deeper, it is drawn as any surface. A
		// one-sided mirror seen from behind was passed over above.
		else if ((PolyFlags & PF_Mirrored) && PortalDepth < engine->render->MaxFrameDepth)
		{
			// A translucent mirror is a shiny surface: with the render
			// device's ShinySurfaces off, the original draws it solid and
			// reflects nothing.
			if ((PolyFlags & PF_Translucent) && !engine->renderdev->ShinySurfaces)
			{
				PolyFlags &= ~PF_Translucent;
				info.PolyFlags = PolyFlags;
			}
			else
			{
				gatherPoints();
				Array<PortalSpan> spans = Clipper.CheckPortal(points, numverts);
				zoneEnd.drawn = !spans.empty();
				if (!spans.empty())
				{
					// One frame for the mirrors of one plane seen from one
					// zone, as the original's child frames merge
					// (Render.dll CreateChildFrame 0x10b15a40)
					int zone = front ? node->Zone0 : node->Zone1;
					for (auto& p : Portals)
					{
						if (p.WarpZone || p.SkyZone || p.Mover)
							continue;
						const BspNode* other = p.Nodes.front().Node;
						int otherZone = p.Nodes.front().ViewerBehind ? other->Zone0 : other->Zone1;
						if (otherZone == zone && std::abs(other->PlaneX - node->PlaneX) < 0.001f && std::abs(other->PlaneY - node->PlaneY) < 0.001f &&
							std::abs(other->PlaneZ - node->PlaneZ) < 0.001f && std::abs(other->PlaneW - node->PlaneW) < 0.1f)
						{
							p.Nodes.push_back(info);
							p.Spans.insert(p.Spans.end(), spans.begin(), spans.end());
							p.Bounds.Add(Clipper.LastBounds());
							return;
						}
					}

					VisiblePortal portal;
					portal.Nodes.push_back(info);
					portal.Spans = std::move(spans);
					portal.Bounds = Clipper.LastBounds();
					Portals.push_back(std::move(portal));
				}
				return;
			}
		}
	}

	// Its rows worked out ahead, where they were (WalkAhead), else here from
	// its points
	bool solid = FillsSpans(PolyFlags);
	const BspClipper::PolygonRows* rows = AheadUsed->Polygon((int)(node - model->Nodes.data()));
	if (LeadsOn(PolyFlags, front ? node->Zone1 : node->Zone0))
	{
		ZoneSpans.clear();
		if (!rows)
			gatherPoints();
		if (solid && rows)
			Clipper.CheckPortal(*rows, numverts, ZoneSpans);
		else if (solid)
			Clipper.CheckPortal(points, numverts, ZoneSpans);
		else if (rows)
			Clipper.ProjectPortal(*rows, numverts, ZoneSpans);
		else
			Clipper.ProjectPortal(points, numverts, ZoneSpans);
		if (ZoneSpans.empty())
			return;
		MarkPortalSeen(*node, front);
	}
	else if (rows)
	{
		if (!Clipper.CheckSurface(*rows, numverts, solid))
			return;
	}
	else
	{
		gatherPoints();
		if (!Clipper.CheckSurface(points, numverts, solid))
			return;
	}

	// Its decals that ClipDecal leaves some of on it, counted as drawn, an
	// invisible surface's too, as the original's draw lists keep one: a
	// drawn decal stamps its own LastRenderedTime; LastRendered() reads
	// LastRenderTime, which a decal never gets, so a decal never counts as
	// drawn.
	if (!node->Decals.empty())
	{
		if (!points)
			gatherPoints();
		VisibleDecal::StampDecals(this, node->Decals, model->Points[surface.pBase], model->Vectors[surface.vNormal], nullptr, points, numverts);
	}

	if (PolyFlags & PF_Invisible)
		return;
	zoneEnd.drawn = true;

	if ((PolyFlags & (PF_Translucent | PF_Modulated)) == 0 && (PolyFlags & PF_Occlude) != PF_Occlude)
	{
		OpaqueNodes.push_back(info);
	}
	else
	{
		UModel* model = engine->Level->Model;
		const BspSurface& surface = model->Surfaces[node->Surf];
		vec3 v = model->Points[surface.pBase] - ViewLocation.xyz();
		AddTranslucent(TranslucentSurfaces, VisibleTranslucent(info, dot(v, v)));
	}
}

void VisibleFrame::AddTranslucent(TranslucentList list, const VisibleTranslucent& item)
{
	Translucents[DeusExOrder ? list : TranslucentSurfaces].push_back(item);
}

void VisibleFrame::SortTranslucent()
{
	// By the distance of one point of each: back to front (DeusExOrder), as
	// the original's lists run in the order its walk met them, each new one
	// at the head; nearest first without it. An item at no place (a NaN
	// location, a script's 0/0) sorts as nearest: a NaN key orders nothing,
	// and the sort then has no order to keep.
	auto key = [](const VisibleTranslucent& t) { return t.DistSqr == t.DistSqr ? t.DistSqr : 0.0f; };
	for (Array<VisibleTranslucent>& list : Translucents)
	{
		if (DeusExOrder)
			std::sort(list.begin(), list.end(), [&](const VisibleTranslucent& a, const VisibleTranslucent& b) { return key(a) > key(b); });
		else
			std::sort(list.begin(), list.end(), [&](const VisibleTranslucent& a, const VisibleTranslucent& b) { return key(a) < key(b); });
	}
}

int VisibleFrame::FindZoneAt(const vec3& location) const
{
	return FindZoneAt(vec4(location, 1.0f), &engine->Level->Model->Nodes.front(), engine->Level->Model->Nodes.data());
}

int VisibleFrame::FindZoneAt(const vec4& location, BspNode* node, BspNode* nodes) const
{
	while (true)
	{
		vec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
		bool swapFrontAndBack = dot(location, plane) < 0.0f;
		int front = node->Front;
		int back = node->Back;
		if (swapFrontAndBack)
			std::swap(front, back);

		if (front >= 0)
		{
			node = nodes + front;
		}
		else
		{
			return swapFrontAndBack ? node->Zone0 : node->Zone1;
		}
	}
}

void VisibleFrame::Draw()
{
	// The meshes worked out ahead are its draws' alone (EndMeshPreps)
	struct MeshPrepsEnd
	{
		VisibleFrame* frame;
		~MeshPrepsEnd() { frame->EndMeshPreps(); }
	} meshPrepsEnd{ this };

	DrawPortals();
	// The frames through its portals drawn, each from its own eye: its own
	// draws from its own
	engine->Level->Light.SetEye(ViewLocation.xyz(), SceneIndex, Frame.WorldToView);
	// The meshes worked out on the workers while the BSP's surfaces draw
	StartMeshes();
	DrawOpaqueNodes();
	FinishMeshes();
	DrawOpaqueActors();
	SortTranslucent();
	DrawTranslucent();
}

void VisibleFrame::DrawCoronas()
{
	// Tiles, about the frame's centre: the original projects a corona's
	// place about FX2 (Render.dll DrawFrame)
	SceneNode frame2d = Frame;
	frame2d.ObjectToWorld = mat4::identity();
	frame2d.WorldToView = mat4::identity();
	frame2d.PolygonsAtFX15 = false;
	Device->SetSceneNode(&frame2d);

	// Deus Ex coronas are kept and faded across frames, from the viewer's
	// leaf, not gathered from the drawn parts of the level
	engine->render->DrawCoronasDX(this);
}

void VisibleFrame::DrawOpaqueNodes()
{
	// By zone, then texture, then light map: a run of one texture and one
	// page of light maps is one batch (LightmapAtlas). The original's draw
	// list sorts its solid surfaces by a key of its objects' indices, the
	// zone actor's, the texture's and its palette's, in a sort that keeps no
	// order among equal keys (dx-reverse-info render-dll.md, a frame), which
	// no run can give: where two surfaces overlap at one depth, which shows
	// can differ, by choice. Elsewhere the depth test makes the order free.
	UModel* model = engine->Level->Model;
	auto key = [&](const VisibleNode& node)
	{
		const BspSurface& surface = model->Surfaces[node.Node->Surf];
		int zone = node.ViewerBehind ? node.Node->Zone0 : node.Node->Zone1;
		return std::make_tuple(zone, (uintptr_t)surface.Material, surface.LightMap);
	};
	std::stable_sort(OpaqueNodes.begin(), OpaqueNodes.end(), [&](const VisibleNode& a, const VisibleNode& b) { return key(a) < key(b); });

	Device->SetSceneNode(&Frame);
	for (VisibleNode& node : OpaqueNodes)
		node.Draw(this);
}

void VisibleFrame::DrawOpaqueActors()
{
	Device->SetSceneNode(&Frame);
	for (VisibleActor& actor : Actors)
		actor.DrawOpaque(this);
}

// Each mesh actor's own mesh worked out on the scene's worker threads while
// the BSP's surfaces draw (MeshPrep): its vertices placed, their normals made
// and each lit, the draws then taking them, the frame's thread left the
// faces, the textures and the device. Its lights are set up first, on this
// thread in the actors' order, as its first draw would set them up: which
// lights an actor's draw takes rests on no other actor's draw, nor on the
// surfaces', which take no actor's.
void VisibleFrame::StartMeshes()
{
	DropLiveMeshPreps();
	MeshPreps.clear();
	MeshPrepIndex.clear();
	SoftwareWorkers* workers = engine->render->SceneWorkers();
	if (!workers || workers->Begun())
		return;

	auto& panel = engine->render->PanelStats;
	bool timed = engine->render->StatPanels[RenderSubsystem::StatMesh];
	LightSystem* lightsys = &engine->Level->Light;
	for (VisibleActor& visible : Actors)
	{
		UActor* actor = visible.Actor;
		if (visible.Type != DT_Mesh || !VisibleMesh::CanPrepare(actor) || MeshPrepIndex.count(actor))
			continue;
		MeshPrepIndex[actor] = MeshPreps.size();
		MeshPrep& prep = MeshPreps.emplace_back();
		prep.Actor = actor;
		prep.Mesh = actor->Mesh();
		prep.LightsBefore = actor->MeshLights;
		int vtricsBefore = panel.MeshVtrics;
		StatClock lightSetClock(panel.MeshLightSet, timed);
		lightsys->InitVertexLight(prep.Light, actor, actor, engine->GetZoneActor(actor->Region().ZoneNumber), true);
		prep.VtricsCounted = panel.MeshVtrics - vtricsBefore;
	}
	if (MeshPreps.empty())
		return;

	// One that fails is drawn as ever, the draw working its own out
	MeshWorkers = workers;
	workers->Begin((int)MeshPreps.size(), [this](int item, int)
	{
		MeshPrep& prep = MeshPreps[item];
		try
		{
			VisibleMesh mesh;
			mesh.Prepare(this, prep);
		}
		catch (...)
		{
			prep.Ready = false;
		}
	});

	// From here a script that runs before the frame's draws are done drops
	// them: it may move an actor, or change what its draw takes, after its
	// mesh was worked out, or before
	LiveMeshPreps = this;
	Frame::ScriptRunHook = &VisibleFrame::DropLiveMeshPreps;
}

void VisibleFrame::FinishMeshes()
{
	SoftwareWorkers* workers = MeshWorkers;
	MeshWorkers = nullptr;
	if (!workers)
		return;
	try
	{
		workers->End();
	}
	catch (...)
	{
		for (MeshPrep& prep : MeshPreps)
			prep.Ready = false;
	}
}

void VisibleFrame::DropLiveMeshPreps()
{
	VisibleFrame* frame = LiveMeshPreps;
	LiveMeshPreps = nullptr;
	Frame::ScriptRunHook = nullptr;
	if (!frame)
		return;
	frame->FinishMeshes();
	auto& panel = engine->render->PanelStats;
	for (MeshPrep& prep : frame->MeshPreps)
	{
		// An actor not yet drawn sets its lights up as its draw comes, as ever
		if (!prep.Taken)
		{
			prep.Actor->MeshLights = prep.LightsBefore;
			panel.MeshVtrics -= prep.VtricsCounted;
		}
		prep.Ready = false;
	}
}

void VisibleFrame::EndMeshPreps()
{
	FinishMeshes();
	if (LiveMeshPreps == this)
	{
		LiveMeshPreps = nullptr;
		Frame::ScriptRunHook = nullptr;
	}
}

void VisibleFrame::DrawTranslucent()
{
	Device->SetSceneNode(&Frame);
	for (Array<VisibleTranslucent>& list : Translucents)
	{
		for (VisibleTranslucent& translucent : list)
			translucent.Draw(this);
	}
}

void VisibleFrame::DrawPortals()
{
	for (VisiblePortal& portal : Portals)
	{
		if (portal.SkyZone)
		{
			mat4 skyToView =
				Coords::ViewToRenderDev().ToMatrix() *
				ViewRotation.Inverse().ToMatrix() *
				Coords::Rotation(portal.SkyZone->Rotation()).Inverse().ToMatrix() *
				Coords::Location(portal.SkyZone->Location()).ToMatrix();

			VisibleFrame skyframe;
			// The kept frame's sky's walk ahead, its last walk the sky's last
			if (PortalDepth == 0)
				skyframe.AheadUsed = &SkyAhead;
			skyframe.Process(portal.SkyZone->Location(), skyToView, ViewRotation * Coords::Rotation(portal.SkyZone->Rotation()).Inverse(), MirrorFlag, PortalDepth + 1, portal.Spans, vec4(0.0f, 0.0f, 0.0f, 1.0f), -1, portal.Bounds);
			Device->SetSceneNode(&skyframe.Frame);
			skyframe.Draw();
			Device->ClearZ();
		}
		else if (portal.WarpZone)
		{
			// Warp camera
			vec3 newLocation = WarpLocationToOtherSide(portal.WarpZone, ViewLocation.xyz());
			Coords rotation = WarpRotationToOtherSide(portal.WarpZone, ViewRotation);
			mat4 worldToView = Coords::ViewToRenderDev().ToMatrix() * rotation.Inverse().ToMatrix() * mat4::translate(-newLocation);

			// Find clipping plane for portal and warp it
			auto node = portal.Nodes.front().Node;
			vec4 plane = { node->PlaneX, node->PlaneY, node->PlaneZ, -node->PlaneW };
			bool isFrontfacing = dot(ViewLocation, plane) < 0.0f;
			vec3 p = WarpLocationToOtherSide(portal.WarpZone, plane.xyz() * -plane.w);
			vec3 n = WarpNormalToOtherSide(portal.WarpZone, vec3(node->PlaneX, node->PlaneY, node->PlaneZ));
			vec4 portalPlane(n, -dot(p,n));
			if (!isFrontfacing)
				portalPlane = -portalPlane;

			VisibleFrame portalframe;
			portalframe.Process(newLocation, worldToView, rotation, MirrorFlag, PortalDepth + 1, portal.Spans, portalPlane);
			Device->SetSceneNode(&portalframe.Frame);
			portalframe.Draw();
			Device->ClearZ();
		}
		else // Mirror
		{
			// The original's child frame (dx-reverse-info render-dll.md, a
			// frame): the view and its eye reflected in the mirror's plane, so
			// the BSP is walked front to back, and faces culled, from the
			// reflected eye; it starts in the zone on the viewer's side, its
			// spans the mirror's. What lies behind the mirror would show in
			// front of it: the mirror's plane, the viewer's side kept, clips it
			// from the clipper, and on a device with a clip distance from
			// the drawing.
			if (portal.Shared)
				continue;
			int zone = 0;
			vec4 plane = MirrorPlane(portal, zone);
			vec3 n = plane.xyz();
			vec3 v = n * -plane.w;
			mat4 mirrorRotation = mat4::mirror(n);
			mat4 mirrorToView = Frame.WorldToView * mat4::translate(v) * mirrorRotation * mat4::translate(-v);

			vec3 eye = ViewLocation.xyz() - plane.xyz() * (2.0f * dot(plane, ViewLocation));
			VisibleFrame mirrorframe;
			mirrorframe.Process(eye, mirrorToView, ViewRotation * Coords::FromMatrix(mirrorRotation).Inverse(), !MirrorFlag, PortalDepth + 1, portal.Spans, plane, zone, portal.Bounds);

			// The clip distance is the plane's in the mirror frame's view
			// space, the parent's view of the reflected world, in which the
			// reflection flips the plane's sign.
			mat3 toView = mat3(Frame.WorldToView);
			vec3 translation(Frame.WorldToView[12], Frame.WorldToView[13], Frame.WorldToView[14]);
			vec3 viewNormal = mat3::transpose(mat3::inverse(toView)) * plane.xyz();
			mirrorframe.Frame.NearClip = -vec4(viewNormal, plane.w - dot(viewNormal, translation));

			Device->SetSceneNode(&mirrorframe.Frame);
			mirrorframe.Draw();
			Device->ClearZ();
		}
	}

	// Seal the portals
	Device->SetSceneNode(&Frame);
	for (VisiblePortal& portal : Portals)
	{
		if (portal.Mover)
			VisibleBrush().DrawMirrorSeal(this, portal.Mover, *portal.MoverPoly);

		for (const auto& info : portal.Nodes)
		{
			VisibleNode visnode(info);
			visnode.PolyFlags |= PF_Occlude | PF_Invisible;
			visnode.ViewerBehind = true;
			visnode.Draw(this);

			if (info.PolyFlags & PF_NoOcclude)
			{
				if ((info.PolyFlags & (PF_Translucent | PF_Modulated)) == 0)
				{
					OpaqueNodes.push_back(info);
				}
				else
				{
					UModel* model = engine->Level->Model;
					const BspSurface& surface = model->Surfaces[info.Node->Surf];
					vec3 v = model->Points[surface.pBase] - ViewLocation.xyz();
					AddTranslucent(TranslucentSurfaces, VisibleTranslucent(info, dot(v, v)));
				}
			}
		}
	}
}

vec3 VisibleFrame::WarpLocationToOtherSide(UWarpZoneInfo* warpZone, vec3 p)
{
	// Transform to warp space:
	{
		vec3 origin = warpZone->WarpCoords().Origin;
		mat3 rotate = warpZone->WarpCoords().ToMatrix();
		//mat3 invrotate = mat3::transpose(rotate);
		p = rotate * (p - origin);
	}

	// Transform from warp space:
	{
		vec3 origin = warpZone->OtherSideActor()->WarpCoords().Origin;
		mat3 rotate = warpZone->OtherSideActor()->WarpCoords().ToMatrix();
		mat3 invrotate = mat3::transpose(rotate);
		p = (invrotate * p) + origin;
	}

	return p;
}

// Turned as a location is, its origins aside: a rigid turn takes a normal
// by the same matrix as a direction, and the other order turned it back
// the other way, tilting the warped frame's clip plane
vec3 VisibleFrame::WarpNormalToOtherSide(UWarpZoneInfo* warpZone, vec3 n)
{
	// Transform to warp space:
	{
		mat3 rotate = warpZone->WarpCoords().ToMatrix();
		n = rotate * n;
	}

	// Transform from warp space:
	{
		mat3 rotate = warpZone->OtherSideActor()->WarpCoords().ToMatrix();
		mat3 invrotate = mat3::transpose(rotate);
		n = invrotate * n;
	}

	return n;
}

Coords VisibleFrame::WarpRotationToOtherSide(UWarpZoneInfo* warpZone, Coords rotation)
{
	mat3 newRotation = rotation.ToMatrix();

	// Transform to warp space:
	{
		mat3 rotate = warpZone->WarpCoords().ToMatrix();
		//mat3 invrotate = mat3::transpose(rotate);
		newRotation = rotate * newRotation;
	}

	// Transform from warp space:
	{
		mat3 rotate = warpZone->OtherSideActor()->WarpCoords().ToMatrix();
		mat3 invrotate = mat3::transpose(rotate);
		newRotation = invrotate * newRotation;
	}

	rotation.XAxis = vec3(newRotation[0], newRotation[1], newRotation[2]);
	rotation.YAxis = vec3(newRotation[3], newRotation[4], newRotation[5]);
	rotation.ZAxis = vec3(newRotation[6], newRotation[7], newRotation[8]);
	return rotation;
}
