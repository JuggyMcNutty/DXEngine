#pragma once

#include "Packages/Engine/Resources/Mesh/MeshPose.h"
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
	MeshPose Pose;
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
// A face of the actor's mesh a draw goes through, worked out ahead with the
// vertices (MeshPrep::Faces), in face order: within the budget, its corners
// in the mesh, its material visible and with a texture. Its material, its
// corners' entries
// in the prep's Vertices and their texture coordinates as bytes, slid as the
// top of the budget slides them. Flags: Translucent, the pass that draws it;
// Culled, facing away and one-sided, its texture still taken as the draw
// takes it; Unlit << i, corner i lit as unlit -- its face unlit, or an unlit
// face in view before it at its vertex, whichever pass draws that one
struct PreparedFace
{
	enum : uint8_t { Translucent = 1, Culled = 2, Unlit = 4 };
	uint32_t Material;
	uint32_t Vertex[3];
	uint8_t U[3], V[3];
	uint8_t Flags;
};

struct MeshPrep
{
	UActor* Actor = nullptr;
	UMesh* Mesh = nullptr;
	VertexLight Light;
	Array<CachedMeshVertex> Vertices;
	// The pose it was worked out in and its weapon triangle, which its draws
	// take as they are
	MeshPose Pose;
	BlendInfo Blends[4];
	int BlendCount = 0;
	Array<vec3> Attachment;
	uint32_t Generation = 0;
	bool Ready = false; // worked out whole; else the draw works its own out
	// The faces its draws go through, worked out ahead as a draw goes
	// through them, the draw left the textures, the batches and the device:
	// with FacesReady, and only while the draw finds the flags (PolyFlags)
	// and which texture slots hold a texture (TextureMask, HasEnvMap) as the
	// prep found them, and STAT MESH is not shown, whose figures the faces
	// would count as they are worked out. NeedTranslucent: the opaque pass's
	// answer.
	Array<PreparedFace> Faces;
	bool FacesReady = false;
	bool NeedTranslucent = false;
	uint32_t PolyFlags = 0;
	uint32_t TextureMask = 0;
	bool HasEnvMap = false;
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
	bool HoldingTriangleInView(VisibleFrame* frame);
	bool DrawMeshAtLocation(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& meshToWorld, const mat3& meshNormalToWorld, MeshPass pass);
	bool DrawMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass);
	bool DrawLodMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass);
	bool DrawLodMeshFaceDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const Array<MeshFace>& faces, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, int baseVertexOffset, const MeshPose& pose, MeshPass pass, const BlendInfo* blends, int blendCount);
	void SetupMeshTextures(UActor* actor, UMesh* mesh);
	// Which of the mesh's texture slots SetupMeshTextures fills, a bit each,
	// and whether it finds an environment map: read alone, nothing updated
	static uint32_t MeshTextureMask(UActor* actor, UMesh* mesh, bool& envmap);
	// DXE_MESH_FACES: 1 by default, the faces worked out ahead drawn; 0,
	// never; 2 (check), both ways, compared (VisibleMesh.cpp)
	static int FacesMode();
	// A draw's faces from those its MeshPrep worked out (MeshPrep::Faces)
	bool DrawPreparedFaces(VisibleFrame* frame, ULodMesh* mesh, const MeshPrep& prepared, const VertexLight& vertexLight, float fatness, uint32_t polyFlags, MeshPass pass);
	// A bParticles mesh's vertices, particlePoints, each drawn as a tile
	bool DrawParticles(VisibleFrame* frame, UActor* actor, uint32_t polyFlags, MeshPass pass);
	void PoseMesh(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, bool lod, MeshPose& pose, BlendInfo* blends, int& blendCount);
	static bool PosedVertex(UMesh* mesh, size_t vindex, const MeshPose& pose, const BlendInfo* blends, int blendCount, vec3& vertex);
	void FindAttachmentPoints(ULodMesh* mesh, const mat4& ObjectToWorld, const MeshPose& pose, const BlendInfo* blends, int blendCount);

	Array<vec3> attachmentTris;
	Array<vec3> particlePoints;

	Array<CachedMeshVertex> vertexCache;
	uint32_t vertexCacheGeneration = 0;
	Array<GouraudVertex> faceBatch;

	// Working out PrepareInto (Prepare), not drawing
	MeshPrep* PrepareInto = nullptr;
};
