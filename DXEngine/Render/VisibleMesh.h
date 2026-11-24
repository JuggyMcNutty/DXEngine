#pragma once

#include "Math/mat.h"
#include "RenderDevice/RenderDevice.h"
#include "Light/LightSystem.h"
#include "Packages/Engine/Actors/UActor.h"

class UActor;
class UMesh;
struct MeshFace;
class ULodMesh;
class VisibleFrame;

struct BlendInfo
{
	int offsets[3];
	float t0, t1;
	float weight;
};

// One vertex of a mesh as DrawLodMeshFaceDX last computed it: valid for the
// draw whose Generation it holds, its light for the LightKey's flags.
// TakenUnlit: an unlit face drawn so far this draw has written the unlit
// level into its light, as the original's face draw does (DrawMeshDX keeps
// that alone of a plain mesh's vertices here).
struct CachedMeshVertex
{
	uint32_t Generation = 0;
	uint32_t LightKey = 0;
	bool TakenUnlit = false;
	vec3 Point;
	vec3 Normal;
	vec3 Light;
	// Worked out ahead of the draw (MeshPrep): its light, lit, at its place
	// moved out by the fatness, which a lit corner of a face takes
	bool Prepared = false;
	vec3 PrepLight;
};

// A mesh actor's vertices worked out ahead of its draws on a worker thread
// (VisibleFrame::StartMeshes): placed at the frame's pose, their normals
// made and each lit at its place, as the draw works them out, which its draws
// in the frame -- the opaque pass's, the translucent pass's -- then take,
// drawing the same. The actor's lights are set up before, on the frame's
// thread in the actors' order, as its first draw would set them up
// (LightSystem::InitVertexLight). Its own mesh alone: a LOD mesh, not
// particles; what it holds is worked out as it is drawn.
struct MeshPrep
{
	UActor* Actor = nullptr;
	UMesh* Mesh = nullptr;
	VertexLight Light;
	Array<CachedMeshVertex> Vertices;
	uint32_t Generation = 0;
	bool Ready = false; // worked out whole; else the draw works its own out
	// Whether a draw has taken Light as its own lights' set-up; until then
	// the set-up can be undone, the actor's lights as they were before it
	// and the STAT MESH figure it counted (VisibleFrame::DropLiveMeshPreps)
	mutable bool Taken = false;
	decltype(UActor::MeshLights) LightsBefore;
	int VtricsCounted = 0;
};

// Which of a mesh's faces a draw takes: the opaque ones, the translucent ones
// (the scene draws them later, back to front), or all of them in face order,
// as the original draws a mesh
enum class MeshPass { Opaque, Translucent, FaceOrder };

class VisibleMesh
{
public:
	// Whether the actor's mesh is drawn whole in face order, an opaque face
	// coming after a translucent one, the actor's style not translucent
	static bool DrawsInFaceOrder(UActor* actor);
	bool DrawMesh(VisibleFrame* frame, UActor* actor, MeshPass pass);

	// Drawn as lines, as the original's renderer draws a mesh with the
	// viewer's RendMap at wire (Canvas.DrawActor's WireFrame)
	bool Wire = false;

	// Drawn on its own (Canvas.DrawActor, Canvas.DrawClippedActor,
	// GC.DrawActor), not by the scene: lit without the moving lights, as
	// the original's URender::DrawActor gives its sprite no leaf lights
	// (Render.dll 0x10b262c0; LightSystem::SetupForActorDX)
	bool OnItsOwn = false;

	// The actor's vertices worked out ahead (MeshPrep), which its draw takes
	const MeshPrep* Prepared = nullptr;
	// Whether a scene's draw of the actor can take a MeshPrep
	static bool CanPrepare(UActor* actor);
	// The MeshPrep's vertices worked out, on a worker: nothing drawn, no
	// texture brought up to date, no figure counted
	void Prepare(VisibleFrame* frame, MeshPrep& prep);

private:
	void DrawDebugInfo(VisibleFrame* frame, UActor* actor);
	bool WireTriangleInView(VisibleFrame* frame);
	bool DrawMeshAtLocation(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& meshToWorld, const mat3& meshNormalToWorld, MeshPass pass);
	bool DrawMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass);
	bool DrawLodMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass);
	bool DrawLodMeshFaceDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const Array<MeshFace>& faces, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, int baseVertexOffset, const int* vertexOffsets, float t0, float t1, MeshPass pass, BlendInfo* blends, int blendCount);
	void SetupMeshTextures(UActor* actor, UMesh* mesh);
	// A bParticles mesh's vertices, particlePoints, each drawn as a tile
	bool DrawParticles(VisibleFrame* frame, UActor* actor, uint32_t polyFlags, MeshPass pass);
	void FindAttachmentPoints(ULodMesh* mesh, const mat4& ObjectToWorld, const int* vertexOffsets, float t0, float t1);

	Array<vec3> attachmentTris;
	Array<vec3> particlePoints;

	Array<CachedMeshVertex> vertexCache;
	uint32_t vertexCacheGeneration = 0;
	Array<GouraudVertex> faceBatch;

	// Working out PrepareInto (Prepare), not drawing
	MeshPrep* PrepareInto = nullptr;
};
