
#include "Precomp.h"
#include "VisibleMesh.h"
#include "Lockstep.h"
#include "VisibleFrame.h"
#include "RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#include "Engine.h"
#include "VM/Frame.h"
#include "Packages/Engine/Actors/Pawn/UPawn.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/UViewport.h"
#include "Packages/Engine/Actors/Inventory/UWeapon.h"
#include "Packages/Engine/Actors/Inventory/UInventory.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/NavigationPoint/UNavigationPoint.h"
#include "Packages/Engine/Resources/Mesh/ULodMesh.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/UPalette.h"
#include "Packages/Core/UClass.h"
#include <optional>

// Whether a mesh face faces the eye, as the original's DrawMesh and
// DrawLodMesh ask it (Render.dll 0x10b0d1a0, 0x10b0ea80): (A − B) × (C − A)
// against A from the eye, in its view space -- which mirrors the world's
// (x right, y down, z ahead), so the other way round here.
static bool FacesEye(const GouraudVertex* v, const vec3& eye)
{
	return dot(cross(v[0].Point - v[1].Point, v[2].Point - v[0].Point), v[0].Point - eye) > 0.0f;
}

// Whether a face is not wholly beyond one side of the frame's view, as the
// original's DrawMesh and DrawLodMesh keep a face (Render.dll 0x10b0d1a0,
// 0x10b0ea80): each corner's outcode against the view's four sides, in its
// view space, the face out only when all three corners are beyond one side.
static bool FaceInView(const SceneNode& node, const GouraudVertex* v)
{
	float tx = (float)std::tan(radians(node.FovAngle) * 0.5f);
	float ty = node.FX > 0.0f ? tx * node.FY / node.FX : tx;
	int all = 15;
	for (int i = 0; i < 3; i++)
	{
		vec4 p = node.WorldToView * vec4(v[i].Point, 1.0f);
		all &= (p.z * tx + p.x < 0.0f ? 1 : 0) | (p.z * tx - p.x < 0.0f ? 2 : 0) |
			(p.z * ty + p.y < 0.0f ? 4 : 0) | (p.z * ty - p.y < 0.0f ? 8 : 0);
	}
	return all == 0;
}

// A pass over a mesh's faces timed for STAT MESH while it is shown: its
// time, less the vertex light and the device's draws timed within it, to
// the stage given -- a plain mesh's Process, a LOD mesh's Sub
class FacePassClock
{
public:
	FacePassClock(bool on, double& stage) : On(on), Stage(stage)
	{
		if (On)
		{
			Within = Timed();
			Start = std::chrono::steady_clock::now();
		}
	}
	~FacePassClock()
	{
		if (On)
			Stage += std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count() - (Timed() - Within);
	}
	FacePassClock(const FacePassClock&) = delete;
	FacePassClock& operator=(const FacePassClock&) = delete;

private:
	static double Timed() { return engine->render->PanelStats.MeshLight + engine->render->PanelStats.MeshTmap; }
	bool On;
	double& Stage;
	double Within = 0.0;
	std::chrono::steady_clock::time_point Start;
};

// The sequence's two frames at an animation position (AnimFrame times the
// sequence's frames) and the second's weight: the weight taken before the
// position is wrapped into the sequence, as the original's GetFrame takes
// it (an AnimFrame of 1 or more, a script's, drew frames 0 and 1 at a weight
// of NumFrames or more, the vertices thrown far past both); a sequence of no
// frames (a hand-made mesh's) holds its first, not a division by zero.
static void SequenceFrames(const MeshAnimSeq* seq, float animFrame, int& frame0, int& frame1, float& t)
{
	int frame = animFrame < 2147483520.0f ? (int)animFrame : 0;
	t = animFrame - (float)frame;
	if (seq->NumFrames <= 0)
	{
		frame0 = 0;
		frame1 = 0;
		t = 0.0f;
		return;
	}
	frame0 = frame % seq->NumFrames;
	frame1 = (frame0 + 1) % seq->NumFrames;
}

// The actor's sequence of the mesh, or, for a name the mesh lacks (None, most
// decorations'), a sequence of the mesh's first frame alone: the original's
// GetFrame draws frame 0 for a sequence it does not find (Engine.dll
// ULodMesh::GetFrame 0x10355360, UMesh::GetFrame 0x103a7780)
static const MeshAnimSeq* SequenceOrFirstFrame(UMesh* mesh, const NameString& name)
{
	static const MeshAnimSeq firstFrame = { NameString(), NameString(), 0, 1, 0.0f, {} };
	const MeshAnimSeq* seq = mesh->GetSequence(name);
	return seq ? seq : &firstFrame;
}

// A tween's start in the mesh drawn. An actor's is recorded against its own
// Mesh (SetTweenFromAnimFrame); a held item is drawn with its
// ThirdPersonMesh, a mesh of other frames and vertices, where those offsets
// name nothing: there the start is the sequence the item was in, at its
// frame, as that mesh has it, or the mesh's first frame where it has none --
// the pose the original's GetFrame keeps for the actor from its last draw
// (engine-dll.md, the mesh; bugs.md REN.75).
static void TweenStart(UActor* animSource, UMesh* mesh, int& v0, int& v1, float& t)
{
	const auto& from = animSource->TweenFromAnimFrame;
	if (!from.Mesh || from.Mesh == mesh)
	{
		v0 = from.V0;
		v1 = from.V1;
		t = from.T;
		return;
	}
	v0 = 0;
	v1 = 0;
	t = 0.0f;
	const MeshAnimSeq* seq = mesh->GetSequence(from.Sequence);
	if (!seq || seq->NumFrames <= 0)
		return;
	float animFrame = from.Frame * seq->NumFrames;
	int frame0 = (int)animFrame;
	t = animFrame - (float)frame0;
	v0 = (seq->StartFrame + frame0 % seq->NumFrames) * mesh->FrameVerts;
	v1 = (seq->StartFrame + (frame0 + 1) % seq->NumFrames) * mesh->FrameVerts;
}

bool VisibleMesh::DrawsInFaceOrder(UActor* actor)
{
	UMesh* mesh = actor->Mesh();
	return mesh && mesh->OpaqueAfterTranslucent && actor->Style() != STY_Translucent && actor->Style() != STY_Modulated;
}

bool VisibleMesh::CanPrepare(UActor* actor)
{
	UMesh* mesh = actor->Mesh();
	return mesh && UObject::TryCast<ULodMesh>(mesh) && !actor->bParticles();
}

void VisibleMesh::Prepare(VisibleFrame* frame, MeshPrep& prep)
{
	PrepareInto = &prep;
	DrawMesh(frame, prep.Actor, MeshPass::Opaque);
	PrepareInto = nullptr;
}

bool VisibleMesh::DrawMesh(VisibleFrame* frame, UActor* actor, MeshPass pass)
{
	UMesh* mesh = actor->Mesh();
	if (!mesh)
		return false;

	if (!PrepareInto)
		engine->render->Stats.Actors++;
	// Timed for STAT GLOBAL's Mesh and STAT MESH, as the original's DrawMesh
	// and DrawLodMesh clock each (Render.dll 0x10b0d252, 0x10b0eac4), with
	// what it holds (DrawMeshAtLocation counts each)
	StatClock clock(engine->render->PanelStats.Mesh, !PrepareInto);
	// The actor's lights are picked in SetupForActorDX, not here

	// DrawDebugInfo(frame, actor);

	mat4 objectToWorld = mat4::translate(actor->Location() + actor->PrePivot()) * Coords::Rotation(actor->Rotation()).ToMatrix() * mat4::scale(actor->DrawScale());
	mat4 meshToWorld = objectToWorld * mesh->meshToObject;

	// Note: using transpose seems to be wrong here
	mat3 meshNormalToWorld = mat3(Coords::Rotation(actor->Rotation()).ToMatrix() * Coords::Rotation(mesh->RotOrigin).ToMatrix());

	bool needsTranslucentPass = DrawMeshAtLocation(frame, actor, actor, mesh, meshToWorld, meshNormalToWorld, pass);
	// Worked out ahead, the actor's own mesh alone (MeshPrep)
	if (PrepareInto)
		return needsTranslucentPass;

	// A pawn's own attachments (render-dll.md, A pawn's attachments): where its
	// mesh has a triangle to hold a weapon at, the weapon in its third-person
	// mesh and scale at that triangle -- or, holding no weapon, its selected
	// item the same way (a multitool or a lockpick in the player's hand) --
	// in the pawn's style and lit as the pawn. A mesh with no such triangle
	// draws neither; a plain mesh's is the face of its own PF_Invisible
	// (DrawMeshDX), a LOD mesh's its first special face.
	if (UPawn* pawn = UObject::TryCast<UPawn>(actor))
	{
		UInventory* held = pawn->Weapon();
		if (!held)
			held = pawn->SelectedItem();
		UMesh* heldMesh = held ? held->ThirdPersonMesh() : nullptr;
		if (heldMesh && attachmentTris.size() >= 3 && (!Wire || HoldingTriangleInView(frame)))
		{
			// Find attachment triangle location in the world:
			const vec3& v0 = attachmentTris[0];
			const vec3& v1 = attachmentTris[1];
			const vec3& v2 = attachmentTris[2];

			// Create a coordinate space converting from weapon to the world:
			Coords attachment;
			attachment.XAxis = normalize(v1 - v0);
			attachment.YAxis = normalize(cross(attachment.XAxis, v2 - v0));
			attachment.ZAxis = normalize(cross(attachment.XAxis, attachment.YAxis));
			attachment.Origin = -(v0 + v2) * 0.5f;

			// Place what is held in this coordinate space, drawn in the pawn's
			// style for the draw as the original swaps it in (a cloaked pawn's
			// weapon goes translucent with it), and at its ThirdPersonScale,
			// which the original swaps in for its DrawScale (DrawActorSprite
			// 0x10b25080), so that its detail budget goes by that scale:
			mat4 heldMeshToWorld = attachment.ToMatrix() * mat4::scale(held->ThirdPersonScale()) * heldMesh->meshToObject;
			// Its normals turned as the pawn's own are, by the rotation alone:
			// the attachment's axes (orthonormal) and the mesh's RotOrigin
			mat3 heldNormalToWorld = mat3(attachment.ToMatrix() * Coords::Rotation(heldMesh->RotOrigin).ToMatrix());
			uint8_t& heldStyle = held->Value<uint8_t>(PropOffsets_Actor.Style);
			uint8_t ownStyle = heldStyle;
			heldStyle = (uint8_t)pawn->Style();
			float& heldScale = held->DrawScale();
			float ownScale = heldScale;
			heldScale = held->ThirdPersonScale();
			needsTranslucentPass = DrawMeshAtLocation(frame, held, actor, heldMesh, heldMeshToWorld, heldNormalToWorld, pass) || needsTranslucentPass;
			heldScale = ownScale;
			heldStyle = ownStyle;
			// Its own rotation the original zeroes for the draw and leaves so
			// (0x10b25080), with bFirstFrame: what the weapon's script then
			// spawns with no turn of its own, its shot's blood, faces north.
			// What the original does not draw keeps its own: a weapon held
			// past the view's edge, drawn here by choice (NATIVES.md, what a
			// pawn holds), and a hidden pawn's, given to the depth buffer
			// to hide (VisibleActor::Process)
			if (Lockstep::On && Lockstep::Drawing(pawn))
			{
				std::string text = pawn->Name.ToString() + " holds " + held->Name.ToString() + (HoldingTriangleInView(frame) ? " in view" : " out of view") + (pawn->LastRenderTime() == frame->Now ? " drawn" : " not drawn");
				for (const vec3& corner : attachmentTris)
				{
					vec3 p = (frame->Frame.WorldToView * vec4(corner, 1.0f)).xyz();
					text += " " + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(p.z);
				}
				Lockstep::DrawnLine(text);
			}
			if (pawn->LastRenderTime() == frame->Now && HoldingTriangleInView(frame))
			{
				held->Rotation() = Rotator(0, 0, 0);
				held->bFirstFrame() = false;
			}
		}
	}

	return needsTranslucentPass;
}

// Whether the original's DrawLodMesh finds the weapon triangle in view, by
// its corners' outcodes against the view's sides (Render.dll 0x10b0f1b7): a
// triangle wholly out past one side holds nothing. A wire mesh's
// corners are in the world's axes, not the view's, so a corner is out by where
// it lies from the world's origin, a view up its Z axis -- nearly always, the
// world's distances dwarfing the heights. The sides' slopes are the frame's
// PrjXM, PrjXP, PrjYM and PrjYP, each of them positive (Engine.dll
// FSceneNode::ComputeRenderSize 0x10372980).
bool VisibleMesh::HoldingTriangleInView(VisibleFrame* frame)
{
	const SceneNode& node = frame->Frame;
	const float* slopes = frame->Clipper.ViewSlopes();
	float prjXM = slopes[0], prjXP = slopes[1], prjYM = slopes[2], prjYP = slopes[3];
	int all = 15;
	for (int i = 0; i < 3; i++)
	{
		vec3 p = Wire ? attachmentTris[i] : (node.WorldToView * vec4(attachmentTris[i], 1.0f)).xyz();
		int out = (std::signbit(p.z * prjXM + p.x) ? 1 : 0) | (std::signbit(p.z * prjYM + p.y) ? 2 : 0) |
			(std::signbit(p.z * prjYP - p.y) ? 4 : 0) | (std::signbit(p.z * prjXP - p.x) ? 8 : 0);
		all &= out;
	}
	return all == 0;
}

bool VisibleMesh::DrawMeshAtLocation(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& meshToWorld, const mat3& meshNormalToWorld, MeshPass pass)
{
	// Counted for STAT MESH's MeshCount, as the original's DrawMesh and
	// DrawLodMesh count each mesh they draw (0x10b0e9a7, 0x10b10d2f): once,
	// though a mesh with faces of both kinds is drawn in two passes
	if (pass != MeshPass::Translucent && !PrepareInto)
		engine->render->PanelStats.Meshes++;
	if (auto lodmesh = UObject::TryCast<ULodMesh>(mesh))
	{
		return DrawLodMeshDX(frame, actor, lightLocationActor, lodmesh, meshToWorld, meshNormalToWorld, pass);
	}
	else if (PrepareInto)
	{
		// A LOD mesh's alone (CanPrepare)
		return false;
	}
	else
	{
		return DrawMeshDX(frame, actor, lightLocationActor, mesh, meshToWorld, meshNormalToWorld, pass);
	}
}

// Each of the mesh's texture slots as the original fills it (UMesh::GetTexture):
// the actor's MultiSkins entry; else the mesh's own texture -- the Skin
// before it in slot 0 --, then the Skin; else none. Each is brought up to date
// and shown at its animation's current frame. What a face with none, or an
// environment-mapped face, draws with is the environment map: the actor's
// Texture, its zone's map, the level's, or at last the last slot's texture.
// The viewer's Sprite, when it has one (Deus Ex's Matrix easter egg), stands
// in for all of them.
void VisibleMesh::SetupMeshTextures(UActor* actor, UMesh* mesh)
{
	auto& textures = engine->render->Mesh.textures;
	if (textures.size() < mesh->Textures.size())
		textures.resize(mesh->Textures.size());

	UTexture* sprite = nullptr;
	if (UPlayerPawn* viewer = UObject::TryCast<UPlayerPawn>(engine->viewport->Actor()))
		sprite = viewer->Sprite();

	UTexture* last = nullptr;
	for (int i = 0; i < (int)mesh->Textures.size(); i++)
	{
		UTexture* tex = actor->GetMultiskin(i);
		if (!tex)
		{
			tex = (i != 0) ? mesh->Textures[i] : nullptr;
			if (!tex)
				tex = actor->Skin();
			if (!tex)
				tex = mesh->Textures[i];
		}
		if (sprite)
			tex = sprite;
		if (tex)
		{
			engine->render->UpdateTexture(tex);
			tex = tex->GetAnimTexture();
			last = tex;
		}
		textures[i] = tex;
	}

	UTexture* envmap = actor->Texture();
	if (!envmap && actor->Region().Zone)
		envmap = actor->Region().Zone->EnvironmentMap();
	if (!envmap)
		envmap = actor->Level()->EnvironmentMap();
	if (!envmap)
		envmap = last;
	if (sprite)
		envmap = sprite;
	engine->render->Mesh.envmap = envmap;
}

// Which of the mesh's slots SetupMeshTextures fills, and whether it finds an
// environment map, as it finds them, from the same properties: nothing
// brought up to date, a worker's (MeshPrep)
uint32_t VisibleMesh::MeshTextureMask(UActor* actor, UMesh* mesh, bool& envmap)
{
	UTexture* sprite = nullptr;
	if (UPlayerPawn* viewer = UObject::TryCast<UPlayerPawn>(engine->viewport->Actor()))
		sprite = viewer->Sprite();

	uint32_t mask = 0;
	for (int i = 0; i < (int)mesh->Textures.size() && i < 32; i++)
	{
		UTexture* tex = actor->GetMultiskin(i);
		if (!tex)
		{
			tex = (i != 0) ? mesh->Textures[i] : nullptr;
			if (!tex)
				tex = actor->Skin();
			if (!tex)
				tex = mesh->Textures[i];
		}
		if (sprite)
			tex = sprite;
		if (tex)
			mask |= 1u << i;
	}
	envmap = sprite || actor->Texture() || (actor->Region().Zone && actor->Region().Zone->EnvironmentMap()) ||
		actor->Level()->EnvironmentMap() || mask != 0;
	return mask;
}

// DXE_MESH_FACES: 0, every draw goes through its faces itself; check, each
// draw that could take the faces worked out ahead goes through them both
// ways, the batches compared, bit for bit, and each that differs logged
// (MeshFacesCheck), the draw's own drawn
int VisibleMesh::FacesMode()
{
	static const int mode = []
	{
		const char* value = std::getenv("DXE_MESH_FACES");
		if (value && std::strcmp(value, "0") == 0)
			return 0;
		if (value && std::strcmp(value, "check") == 0)
			return 2;
		return 1;
	}();
	return mode;
}

namespace
{
	struct CapturedBatch
	{
		UTexture* Texture;
		uint32_t Flags;
		Array<GouraudVertex> Vertices;
	};
	Array<CapturedBatch>* FacesCapture = nullptr;
	Array<CapturedBatch> CheckAhead, CheckOwn;
	bool CheckAheadTranslucent = false;
	bool Checking = false;
	struct FacesCheckStats { long Draws = 0, Same = 0, Differ = 0; } FacesCheck;

	bool SameBatches(const Array<CapturedBatch>& a, const Array<CapturedBatch>& b)
	{
		if (a.size() != b.size())
			return false;
		for (size_t i = 0; i < a.size(); i++)
		{
			if (a[i].Texture != b[i].Texture || a[i].Flags != b[i].Flags || a[i].Vertices.size() != b[i].Vertices.size())
				return false;
			if (!a[i].Vertices.empty() && std::memcmp(a[i].Vertices.data(), b[i].Vertices.data(), a[i].Vertices.size() * sizeof(GouraudVertex)) != 0)
				return false;
		}
		return true;
	}
}

// A draw's faces as DrawLodMeshFaceDX goes through them, from those worked
// out ahead: each face's texture taken and its batch begun as there, a face
// that faces away taking its texture before it is passed over, each corner
// placed, moved out by the fatness and lit as there
bool VisibleMesh::DrawPreparedFaces(VisibleFrame* frame, ULodMesh* mesh, const MeshPrep& prepared, const VertexLight& vertexLight, float fatness, uint32_t polyFlags, MeshPass pass)
{
	auto& panel = engine->render->PanelStats;
	const auto& textures = engine->render->Mesh.textures;
	UTexture* envmap = engine->render->Mesh.envmap;
	const Array<CachedMeshVertex>& vertices = prepared.Vertices;
	const vec3 unlitLight(vertexLight.UnlitLevel);
	const vec3 viewer = frame->ViewLocation.xyz();

	TextureInfo texinfo;
	UTexture* texinfoTexture = nullptr;
	float uscale = 1.0f, vscale = 1.0f;
	faceBatch.clear();
	uint32_t batchFlags = 0;
	auto drawBatch = [&]()
	{
		if (!faceBatch.empty())
		{
			if (FacesCapture)
				FacesCapture->push_back({ texinfoTexture, batchFlags, faceBatch });
			else
			{
				frame->Device->DrawGouraudTriangles(&frame->Frame, texinfo, faceBatch.data(), (int)(faceBatch.size() / 3), batchFlags);
				panel.MeshPolys += (int)(faceBatch.size() / 3);
			}
			faceBatch.clear();
		}
	};

	for (const PreparedFace& pf : prepared.Faces)
	{
		bool translucent = (pf.Flags & PreparedFace::Translucent) != 0;
		if ((pass == MeshPass::Opaque && translucent) || (pass == MeshPass::Translucent && !translucent))
			continue;

		const MeshMaterial& material = mesh->Materials[pf.Material];
		uint32_t renderflags = material.PolyFlags | polyFlags;
		UTexture* tex = material.TextureIndex >= 0 && (size_t)material.TextureIndex < mesh->Textures.size() ? textures[material.TextureIndex] : nullptr;
		if (!tex || (renderflags & PF_Environment))
			tex = envmap;
		renderflags |= tex->PolyFlags() & PF_Masked;

		uint32_t drawFlags = renderflags;
		if (tex != texinfoTexture || drawFlags != batchFlags)
			drawBatch();
		if (tex != texinfoTexture)
		{
			texinfo = {};
			// Captured, the texture's change left for the draw's own
			bool modified = tex->TextureModified;
			engine->render->UpdateTextureInfo(texinfo, tex);
			if (FacesCapture)
				tex->TextureModified = modified;
			texinfoTexture = tex;
			uscale = (texinfo.Texture ? texinfo.USize * texinfo.UScale : 256) * (1.0f / 256.0f);
			vscale = (texinfo.Texture ? texinfo.VSize * texinfo.VScale : 256) * (1.0f / 256.0f);
		}
		if (pf.Flags & PreparedFace::Culled)
			continue;

		GouraudVertex corners[3];
		for (int i = 0; i < 3; i++)
		{
			const CachedMeshVertex& c = vertices[pf.Vertex[i]];
			corners[i].Point = c.Point;
			if (fatness != 0.0f)
				corners[i].Point += c.Normal * fatness;
			corners[i].UV = { pf.U[i] * uscale, pf.V[i] * vscale };
			corners[i].Fog = vec4(0.0f);
			corners[i].Light = (pf.Flags & (PreparedFace::Unlit << i)) ? unlitLight : c.PrepLight;
		}
		if (renderflags & PF_Environment)
		{
			for (int i = 0; i < 3; i++)
			{
				vec3 p = reflect(normalize(corners[i].Point - viewer), vertices[pf.Vertex[i]].Normal);
				corners[i].UV = { (p.x + 1.0f) * 128.0f * uscale, (p.y + 1.0f) * 128.0f * vscale };
			}
		}

		faceBatch.push_back(corners[0]);
		faceBatch.push_back(corners[1]);
		faceBatch.push_back(corners[2]);
		batchFlags = drawFlags;
	}
	drawBatch();
	return pass == MeshPass::Opaque && prepared.NeedTranslucent;
}

void VisibleMesh::FindAttachmentPoints(ULodMesh* mesh, const mat4& ObjectToWorld, const int* vertexOffsets, float t0, float t1)
{
	for (const MeshFace& face : mesh->SpecialFaces)
	{
		for (int i = 0; i < 3; i++)
		{
			size_t vbase = (size_t)face.Indices[i];
			size_t vindex = mesh->ReMapAnimVerts.empty() || vbase >= mesh->ReMapAnimVerts.size() ? vbase : mesh->ReMapAnimVerts[vbase];
			size_t vindex0 = vindex + vertexOffsets[0];
			size_t vindex1 = vindex + vertexOffsets[1];

			if (vindex0 >= mesh->Verts.size() || vindex1 >= mesh->Verts.size())
				return; // out of bounds

			const vec3& v0 = mesh->Verts[vindex0];
			const vec3& v1 = mesh->Verts[vindex1];
			vec3 vertex = mix(v0, v1, t0);
			if (t1 != 0.0f)
			{
				size_t vindex2 = vindex + vertexOffsets[2];
				if (vindex2 >= mesh->Verts.size())
					return; // out of bounds

				const vec3& v2 = mesh->Verts[vindex2];
				vertex = mix(vertex, v2, t1);
			}

			attachmentTris.push_back((ObjectToWorld * vec4(vertex, 1.0f)).xyz());
		}
	}
}

bool VisibleMesh::DrawMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, UMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass)
{
	auto lightsys = &engine->Level->Light;
	float fatness = actor->Fatness() / 16.0f - 8.0f;

	UActor* animSource = actor;
	if (actor->bAnimByOwner() && actor->Owner())
		animSource = actor->Owner();

	const MeshAnimSeq* seq = SequenceOrFirstFrame(mesh, animSource->AnimSequence());
	float animFrame = animSource->AnimFrame() * seq->NumFrames;

	int vertexOffsets[3];
	float t0, t1;

	if (animFrame >= 0.0f)
	{
		int frame0, frame1;
		SequenceFrames(seq, animFrame, frame0, frame1, t0);
		t1 = 0.0f;
		vertexOffsets[0] = (seq->StartFrame + frame0) * mesh->FrameVerts;
		vertexOffsets[1] = (seq->StartFrame + frame1) * mesh->FrameVerts;
		vertexOffsets[2] = 0;
	}
	else if (!mesh->GetSequence(animSource->AnimSequence()))
	{
		// A sequence the mesh lacks is drawn at the mesh's frame 0, not
		// tweened, as the original's GetFrame draws it: a held item's
		// first-person sequence on its third-person mesh
		t0 = 0.0f;
		t1 = 0.0f;
		vertexOffsets[0] = 0;
		vertexOffsets[1] = 0;
		vertexOffsets[2] = 0;
	}
	else // Tween from old animation
	{
		TweenStart(animSource, mesh, vertexOffsets[0], vertexOffsets[1], t0);
		t1 = clamp(animFrame + 1.0f, 0.0f, 1.0f);
		vertexOffsets[2] = seq->StartFrame * mesh->FrameVerts;
	}

	BlendInfo blends[4];
	int blendCount = 0;

	for (int i = 0; i < 4; i++)
	{
		if (animSource->BlendAnimSequence()[i].IsNone())
			continue;

		MeshAnimSeq* seq = mesh->GetSequence(animSource->BlendAnimSequence()[i]);
		if (!seq || seq->Name != animSource->BlendAnimSequence()[i])
			continue;

		float frame = animSource->BlendAnimFrame()[i] * seq->NumFrames;

		BlendInfo& b = blends[blendCount++];

		if (frame >= 0.0f)
		{
			int f0, f1;
			SequenceFrames(seq, frame, f0, f1, b.t0);
			b.t1 = 0.0f;

			b.offsets[0] = (seq->StartFrame + f0) * mesh->FrameVerts;
			b.offsets[1] = (seq->StartFrame + f1) * mesh->FrameVerts;
			b.offsets[2] = 0;

			b.weight = 1.0f;
		}
		else // Tween from old blend state to new frame 0
		{
			float tweenFactor = clamp(frame + 1.0f, 0.0f, 1.0f);

			if (animSource->TweenFromBlendAnimFrame[i].T < 0.0f)
			{
				b.offsets[0] = seq->StartFrame * mesh->FrameVerts;
				b.offsets[1] = seq->StartFrame * mesh->FrameVerts;
				b.offsets[2] = seq->StartFrame * mesh->FrameVerts;
				b.t0 = 0.0f;
				b.t1 = 0.0f;
				b.weight = tweenFactor;
			}
			else
			{
				b.offsets[0] = animSource->TweenFromBlendAnimFrame[i].V0;
				b.offsets[1] = animSource->TweenFromBlendAnimFrame[i].V1;
				b.offsets[2] = seq->StartFrame * mesh->FrameVerts;
				b.t0 = animSource->TweenFromBlendAnimFrame[i].T;
				b.t1 = tweenFactor;
				b.weight = 1.0f;
			}
		}
	}

	SetupMeshTextures(actor, mesh);

	uint32_t polyflags = 0;
	switch (actor->Style())
	{
	default: break;
	case STY_None: break;
	case STY_AlphaBlend: break;
	case STY_Masked: polyflags |= PF_Masked; break;
	case STY_Translucent: polyflags |= PF_Translucent; break;
	case STY_Modulated: polyflags |= PF_Modulated; break;
	}
	if (actor->bNoSmooth()) polyflags |= PF_NoSmooth;
	if (actor->bSelected()) polyflags |= PF_Selected;
	if (actor->bMeshEnviroMap()) polyflags |= PF_Environment;
	// Every face PF_Flat, whatever bMeshCurvy: the original's actor flags
	// give it unless bMeshCurvy (Render.dll 0x10b26284), but its DrawMesh
	// ORs it into the flags it is given (0x10b0d1c9), a LOD mesh's too before
	// it goes on to DrawLodMesh. The plain mesh's cull reads it (below), and
	// the face's draw, which would cut a face without it, a curved mesh's,
	// into four (0x10b0bc13), so never does; D3DDrv and our devices read none
	// of it.
	polyflags |= PF_Flat;
	if (actor->bNoSmooth()) polyflags |= PF_NoSmooth;
	// Unlit as the original's actor flags have it (Render.dll 0x10b2628c-
	// 0x10b262b7): bUnlit, an actor in zone 0, or a frame not lit, the
	// viewer's RendMap off REN_DynLight or the client's NoLighting on
	// (RenderSubsystem::SceneLit)
	if (actor->bUnlit() || actor->Region().ZoneNumber == 0 || !engine->render->SceneLit) polyflags |= PF_Unlit;

	bool needTranslucentPass = false;

	UZoneInfo* zoneActor = engine->GetZoneActor(actor->Region().ZoneNumber);

	// STAT MESH's figures, its stages timed while it is shown. The lights
	// picked, timed for its LightSet and counted once a mesh for its
	// MeshLights, as the original's DrawMesh clocks its light manager's
	// SetupForActor (0x10b0dfd9-0x10b0e024), which counts the lights it
	// leaves (0x10b0986b)
	auto& panel = engine->render->PanelStats;
	bool timed = engine->render->StatPanels[RenderSubsystem::StatMesh];
	VertexLight vertexLight;
	{
		StatClock lightSetClock(panel.MeshLightSet, timed);
		lightsys->InitVertexLight(vertexLight, actor, lightLocationActor, zoneActor, !OnItsOwn);
	}
	if (pass != MeshPass::Translucent)
		panel.MeshLights += vertexLight.NumLights;
	vec3 eye = frame->ViewLocation.xyz();

	// The weapon triangle, a face of its own PF_Invisible, where a pawn of
	// this mesh holds what it holds: the original's DrawMesh notes each such
	// face's place as it comes to it, the last one's kept (Render.dll
	// 0x10b0e329), at the frame's pose as FindAttachmentPoints takes a LOD
	// mesh's -- wherever it lies, as DXEngine holds a LOD mesh's by choice
	// (VisibleMesh::DrawMesh)
	for (const MeshTri& tri : mesh->Tris)
	{
		if (!(tri.PolyFlags & PF_Invisible))
			continue;
		vec3 corners[3];
		bool inside = true;
		for (int i = 0; i < 3 && inside; i++)
		{
			size_t vindex0 = tri.Indices[i] + vertexOffsets[0];
			size_t vindex1 = tri.Indices[i] + vertexOffsets[1];
			size_t vindex2 = tri.Indices[i] + vertexOffsets[2];
			inside = vindex0 < mesh->Verts.size() && vindex1 < mesh->Verts.size() && (t1 == 0.0f || vindex2 < mesh->Verts.size());
			if (inside)
			{
				vec3 vertex = mix(mesh->Verts[vindex0], mesh->Verts[vindex1], t0);
				if (t1 != 0.0f)
					vertex = mix(vertex, mesh->Verts[vindex2], t1);
				corners[i] = (ObjectToWorld * vec4(vertex, 1.0f)).xyz();
			}
		}
		if (inside)
			attachmentTris.assign(corners, corners + 3);
	}

	// Wire, as the original's DrawMesh draws a mesh with the viewer's RendMap
	// at wire (Render.dll 0x10b0d1a0): each triangle's lines, its last corner
	// to its first, then each to the next, a line only from the corner of the
	// greater X -- so an edge two triangles share is drawn once -- but every
	// line of a two-sided triangle; as the LOD mesh's otherwise
	if (Wire)
	{
		vec4 color = actor->bSelected() ? vec4(0.2f, 0.8f, 0.1f, 0.0f) : vec4(0.6f, 0.4f, 0.1f, 0.0f);
		for (const MeshTri& tri : mesh->Tris)
		{
			vec3 points[3];
			for (int i = 0; i < 3; i++)
			{
				size_t vindex = tri.Indices[i];
				size_t vindex0 = vindex + vertexOffsets[0];
				size_t vindex1 = vindex + vertexOffsets[1];
				if (vindex0 >= mesh->Verts.size() || vindex1 >= mesh->Verts.size())
					return false;
				vec3 vertex = mix(mesh->Verts[vindex0] + mesh->Normals[vindex0] * fatness, mesh->Verts[vindex1] + mesh->Normals[vindex1] * fatness, t0);
				if (t1 != 0.0f)
				{
					size_t vindex2 = vindex + vertexOffsets[2];
					if (vindex2 >= mesh->Verts.size())
						return false;
					vertex = mix(vertex, mesh->Verts[vindex2] + mesh->Normals[vindex2] * fatness, t1);
				}
				vec3 restPose = mesh->Verts[vindex];
				for (int j = 0; j < blendCount; j++)
				{
					BlendInfo& b = blends[j];
					size_t blendVindex0 = vindex + b.offsets[0];
					size_t blendVindex1 = vindex + b.offsets[1];
					if (b.weight <= 0.0f || blendVindex0 >= mesh->Verts.size() || blendVindex1 >= mesh->Verts.size())
						continue;
					vec3 blendVertex = mix(mesh->Verts[blendVindex0], mesh->Verts[blendVindex1], b.t0);
					if (b.t1 != 0.0f)
					{
						size_t blendVindex2 = vindex + b.offsets[2];
						if (blendVindex2 >= mesh->Verts.size())
							continue;
						blendVertex = mix(blendVertex, mesh->Verts[blendVindex2], b.t1);
					}
					vertex += (blendVertex - restPose) * b.weight;
				}
				points[i] = (ObjectToWorld * vec4(vertex, 1.0f)).xyz();
			}
			for (int i = 0; i < 3; i++)
			{
				const vec3& from = points[(i + 2) % 3];
				if ((tri.PolyFlags & PF_TwoSided) || from.x >= points[i].x)
					frame->Device->Draw3DLine(&frame->Frame, color, 0, from, points[i]);
			}
		}
		return false;
	}

	// A bParticles mesh draws no face, but each of its vertices at the
	// frame's pose as a particle (DrawParticles)
	if (actor->bParticles())
	{
		particlePoints.clear();
		for (int v = 0; v < mesh->FrameVerts; v++)
		{
			size_t vindex0 = v + vertexOffsets[0];
			size_t vindex1 = v + vertexOffsets[1];
			size_t vindex2 = v + vertexOffsets[2];
			if (vindex0 >= mesh->Verts.size() || vindex1 >= mesh->Verts.size() || (t1 != 0.0f && vindex2 >= mesh->Verts.size()))
				return false;
			vec3 vertex = mix(mesh->Verts[vindex0], mesh->Verts[vindex1], t0);
			if (t1 != 0.0f)
				vertex = mix(vertex, mesh->Verts[vindex2], t1);
			particlePoints.push_back((ObjectToWorld * vec4(vertex, 1.0f)).xyz());
		}
		return DrawParticles(frame, actor, polyflags, pass);
	}

	// The vertices an unlit face has taken this draw, as DrawLodMeshFaceDX
	// keeps them: the original's DrawMesh lights each vertex once, and its
	// face draw writes the unlit level over it (below)
	if (++vertexCacheGeneration == 0)
	{
		for (CachedMeshVertex& v : vertexCache)
			v.Generation = 0;
		vertexCacheGeneration = 1;
	}
	if (vertexCache.size() < (size_t)mesh->FrameVerts)
		vertexCache.resize(mesh->FrameVerts);
	const uint32_t generation = vertexCacheGeneration;
	auto takenUnlit = [&](size_t vindex) { return vindex < vertexCache.size() && vertexCache[vindex].Generation == generation && vertexCache[vindex].TakenUnlit; };

	// The faces, timed for STAT MESH's Process less their light and draws,
	// as the original's DrawMesh clocks its pass over them (0x10b0db31-
	// 0x10b0ddb6); a plain mesh's vertices are got face by face, in it
	FacePassClock facesClock(timed, panel.MeshProcess);
	GouraudVertex vertices[3];
	for (const MeshTri& tri : mesh->Tris)
	{
		// A face of its own PF_Invisible is the weapon triangle, which the
		// original's DrawMesh takes for the weapon's place and never draws
		// (Render.dll 0x10b0e329)
		if (tri.PolyFlags & PF_Invisible)
			continue;

		if ((size_t)tri.TextureIndex >= mesh->Textures.size())
			continue;

		uint32_t renderflags = tri.PolyFlags | polyflags;
		UTexture* tex = engine->render->Mesh.textures[tri.TextureIndex];
		if (!tex || (renderflags & PF_Environment))
			tex = engine->render->Mesh.envmap;
		if (!tex)
			continue;
		renderflags |= tex->PolyFlags() & PF_Masked;
		bool unlit = !!(renderflags & PF_Unlit);

		// A face of the other pass is not drawn here, but an unlit one is
		// still culled as the original culls it, for the level it writes
		// into its corners
		bool drawn = true;
		bool isTranslucent = (renderflags & (PF_Translucent | PF_Modulated | PF_Highlighted)) != 0;
		if (isTranslucent && pass == MeshPass::Opaque)
		{
			needTranslucentPass = true;
			drawn = false;
		}
		else if (!isTranslucent && pass == MeshPass::Translucent)
		{
			// We already drew the opaque surface
			drawn = false;
		}
		if (!drawn && !unlit)
			continue;

		TextureInfo texinfo;
		if (drawn)
			engine->render->UpdateTextureInfo(texinfo, tex);

		// A corner's U and V its bytes over 256 of the texture's size at its
		// scale, the factors the original's DrawMesh takes from the
		// texture's info (Render.dll 0x10b0e376), which the render device
		// divides by again: a texture's DrawScale moves nothing
		float uscale = (texinfo.Texture ? texinfo.USize * texinfo.UScale : 256) * (1.0f / 256.0f);
		float vscale = (texinfo.Texture ? texinfo.VSize * texinfo.VScale : 256) * (1.0f / 256.0f);

		vec3 normals[3];
		for (int i = 0; i < 3; i++)
		{
			size_t vindex = tri.Indices[i];
			size_t vindex0 = vindex + vertexOffsets[0];
			size_t vindex1 = vindex + vertexOffsets[1];

			if (vindex0 >= mesh->Verts.size() || vindex1 >= mesh->Verts.size())
				return false; // out of bounds

			const vec3& v0 = mesh->Verts[vindex0];
			const vec3& v1 = mesh->Verts[vindex1];
			const vec3& n0 = mesh->Normals[vindex0];
			const vec3& n1 = mesh->Normals[vindex1];
			vec3 vertex = mix(v0 + n0 * fatness, v1 + n1 * fatness, t0);
			vec3 normal = mix(n0, n1, t0);
			if (t1 != 0.0f)
			{
				size_t vindex2 = vindex + vertexOffsets[2];
				if (vindex2 >= mesh->Verts.size())
					return false; // out of bounds

				const vec3& v2 = mesh->Verts[vindex2];
				const vec3& n2 = mesh->Normals[vindex2];
				vertex = mix(vertex, v2 + n2 * fatness, t1);
				normal = mix(normal, n2, t1);
			}
			vec3 restPose = mesh->Verts[vindex];
			for (int i = 0; i < blendCount; i++)
			{
				BlendInfo& b = blends[i];
				if (b.weight > 0.0f)
				{
					size_t blendVindex0 = vindex + b.offsets[0];
					size_t blendVindex1 = vindex + b.offsets[1];

					// A blend's frames from before the mesh changed (a script's
					// change of mesh mid-blend) lie past the vertices: left out, as
					// the LOD mesh's draw leaves them
					if (blendVindex0 >= mesh->Verts.size() || blendVindex1 >= mesh->Verts.size())
						continue;

					const vec3& bv0 = mesh->Verts[blendVindex0];
					const vec3& bv1 = mesh->Verts[blendVindex1];
					vec3 blendVertex = mix(bv0, bv1, b.t0);

					if (b.t1 != 0.0f)
					{
						size_t blendVindex2 = vindex + b.offsets[2];
						if (blendVindex2 >= mesh->Verts.size())
							continue;
						const vec3& bv2 = mesh->Verts[blendVindex2];
						blendVertex = mix(blendVertex, bv2, b.t1);
					}

					vertex += (blendVertex - restPose) * b.weight;
				}
			}

			vertices[i].Point = (ObjectToWorld * vec4(vertex, 1.0f)).xyz();
			vertices[i].UV = { tri.UV[i].x * uscale, tri.UV[i].y * vscale };
			// Turned round in a mirror's frame, as the original's DrawMesh
			// makes a face's normal in the frame's reflected view space
			// (render-dll.md, a face's normal in a mirror's frame)
			normals[i] = normalize(ObjectNormalToWorld * normal) * (frame->MirrorFlag ? -1.0f : 1.0f);
		}

		// The original's DrawMesh culls a face that faces away when its own
		// flags with the actor's are PF_Flat without PF_TwoSided or
		// PF_Invisible (Render.dll 0x10b0dbac, 0x10b0dc8a): every face but a
		// two-sided one, the actor's flags holding PF_Flat
		if (((tri.PolyFlags | polyflags) & (PF_Flat | PF_TwoSided | PF_Invisible)) == PF_Flat && !FacesEye(vertices, eye))
			continue;

		// An unlit face writes the unlit level into its corners' light as it
		// is drawn, as DrawLodMeshFaceDX's
		if (unlit && FaceInView(frame->Frame, vertices))
		{
			for (int i = 0; i < 3; i++)
			{
				size_t vindex = tri.Indices[i];
				if (vindex < vertexCache.size())
				{
					vertexCache[vindex].Generation = generation;
					vertexCache[vindex].TakenUnlit = true;
				}
			}
		}
		if (!drawn)
			continue;

		if (renderflags & PF_Environment)
		{
			// The original's (Render.dll 0x10b0bab0): the eye's line to the
			// vertex mirrored by its normal, in the world's axes.
			vec3 viewer = frame->ViewLocation.xyz();
			for (int i = 0; i < 3; i++)
			{
				vec3 p = reflect(normalize(vertices[i].Point - viewer), normals[i]);
				vertices[i].UV = { (p.x + 1.0f) * 128.0f * uscale, (p.y + 1.0f) * 128.0f * vscale };
			}
		}

		// The corners lit, timed for STAT MESH's Light and counted for its
		// VertLights, then the draw timed for its Tmap, as the original's
		// vertex light and face draw clock and count theirs (0x10b0282e-
		// 0x10b02fdc, 0x10b02894; 0x10b0cc02-0x10b0cc57)
		StatClock faceClock(panel.MeshLight, timed);
		// No vertex fog: D3DDrv draws a mesh in a fog zone unfogged, the
		// game's UseVertexFog off (dx-reverse-info/d3ddrv-dll.md, fog)
		for (int i = 0; i < 3; i++)
		{
			vertices[i].Light = vertexLight.GetVertexLight(vertices[i].Point, normals[i], unlit || takenUnlit(tri.Indices[i]));
			vertices[i].Fog = vec4(0.0f);
		}
		panel.VertLights += 3 * vertexLight.NumLights;

		faceClock.Next(panel.MeshTmap);
		frame->Device->DrawGouraudPolygon(&frame->Frame, texinfo, vertices, 3, renderflags);
		panel.MeshPolys++;
	}
	return needTranslucentPass;
}

bool VisibleMesh::DrawLodMeshDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, MeshPass pass)
{
	UActor* animSource = actor;
	if (actor->bAnimByOwner() && actor->Owner())
		animSource = actor->Owner();

	const MeshAnimSeq* seq = SequenceOrFirstFrame(mesh, animSource->AnimSequence());
	float animFrame = animSource->AnimFrame() * seq->NumFrames;

	int vertexOffsets[3];
	float t0, t1;

	if (animFrame >= 0.0f)
	{
		int frame0, frame1;
		SequenceFrames(seq, animFrame, frame0, frame1, t0);
		t1 = 0.0f;
		vertexOffsets[0] = (seq->StartFrame + frame0) * mesh->FrameVerts;
		vertexOffsets[1] = (seq->StartFrame + frame1) * mesh->FrameVerts;
		vertexOffsets[2] = 0;
	}
	else if (!mesh->GetSequence(animSource->AnimSequence()))
	{
		// A sequence the mesh lacks is drawn at the mesh's frame 0, not
		// tweened, as the original's GetFrame draws it: a held item's
		// first-person sequence on its third-person mesh
		t0 = 0.0f;
		t1 = 0.0f;
		vertexOffsets[0] = 0;
		vertexOffsets[1] = 0;
		vertexOffsets[2] = 0;
	}
	else // Tween from old animation
	{
		TweenStart(animSource, mesh, vertexOffsets[0], vertexOffsets[1], t0);
		t1 = clamp(animFrame + 1.0f, 0.0f, 1.0f);
		vertexOffsets[2] = seq->StartFrame * mesh->FrameVerts;
	}

	BlendInfo blends[4];
	int blendCount = 0;

	for (int i = 0; i < 4; i++)
	{
		if (animSource->BlendAnimSequence()[i].IsNone())
			continue;

		MeshAnimSeq* seq = mesh->GetSequence(animSource->BlendAnimSequence()[i]);
		if (!seq || seq->Name != animSource->BlendAnimSequence()[i])
			continue;

		float frame = animSource->BlendAnimFrame()[i] * seq->NumFrames;

		BlendInfo& b = blends[blendCount++];

		if (frame >= 0.0f)
		{
			int f0, f1;
			SequenceFrames(seq, frame, f0, f1, b.t0);
			b.t1 = 0.0f;

			b.offsets[0] = (seq->StartFrame + f0) * mesh->FrameVerts;
			b.offsets[1] = (seq->StartFrame + f1) * mesh->FrameVerts;
			b.offsets[2] = 0;

			b.weight = 1.0f;
		}
		else // Tween from old blend state to new frame 0
		{
			float tweenFactor = clamp(frame + 1.0f, 0.0f, 1.0f);

			if (animSource->TweenFromBlendAnimFrame[i].T < 0.0f)
			{
				b.offsets[0] = seq->StartFrame * mesh->FrameVerts;
				b.offsets[1] = seq->StartFrame * mesh->FrameVerts;
				b.offsets[2] = seq->StartFrame * mesh->FrameVerts;
				b.t0 = 0.0f;
				b.t1 = 0.0f;
				b.weight = tweenFactor;
			}
			else
			{
				b.offsets[0] = animSource->TweenFromBlendAnimFrame[i].V0;
				b.offsets[1] = animSource->TweenFromBlendAnimFrame[i].V1;
				b.offsets[2] = seq->StartFrame * mesh->FrameVerts;
				b.t0 = animSource->TweenFromBlendAnimFrame[i].T;
				b.t1 = tweenFactor;
				b.weight = 1.0f;
			}
		}
	}

	// The textures brought up to date as the draw takes them, in the frame's
	// order, not ahead of it
	if (!PrepareInto)
		SetupMeshTextures(actor, mesh);
	FindAttachmentPoints(mesh, ObjectToWorld, vertexOffsets, t0, t1);
	return DrawLodMeshFaceDX(frame, actor, lightLocationActor, mesh, mesh->Faces, ObjectToWorld, ObjectNormalToWorld, mesh->SpecialVerts, vertexOffsets, t0, t1, pass, blends, blendCount);
}

bool VisibleMesh::DrawLodMeshFaceDX(VisibleFrame* frame, UActor* actor, UActor* lightLocationActor, ULodMesh* mesh, const Array<MeshFace>& faces, const mat4& ObjectToWorld, const mat3& ObjectNormalToWorld, int baseVertexOffset, const int* vertexOffsets, float t0, float t1, MeshPass pass, BlendInfo* blends, int blendCount)
{
	auto lightsys = &engine->Level->Light;
	float fatness = actor->Fatness() / 16.0f - 8.0f;

	uint32_t polyFlags = 0;
	switch (actor->Style())
	{
	default: break;
	case STY_None: break;
	case STY_AlphaBlend: break;
	case STY_Masked: polyFlags |= PF_Masked; break;
	case STY_Translucent: polyFlags |= PF_Translucent; break;
	case STY_Modulated: polyFlags |= PF_Modulated; break;
	}
	if (actor->bNoSmooth()) polyFlags |= PF_NoSmooth;
	if (actor->bSelected()) polyFlags |= PF_Selected;
	if (actor->bMeshEnviroMap()) polyFlags |= PF_Environment;
	// PF_Flat as DrawMeshDX's: the original's DrawMesh hands it on
	polyFlags |= PF_Flat;
	if (actor->bNoSmooth()) polyFlags |= PF_NoSmooth;
	// Unlit as DrawMeshDX's
	if (actor->bUnlit() || actor->Region().ZoneNumber == 0 || !engine->render->SceneLit) polyFlags |= PF_Unlit;

	UZoneInfo* zoneActor = engine->GetZoneActor(actor->Region().ZoneNumber);

	// Worked out ahead into a MeshPrep, or its draw taking one: the actor's
	// own mesh, its faces all
	bool preparing = PrepareInto && PrepareInto->Actor == actor && PrepareInto->Mesh == mesh && &faces == &mesh->Faces;
	if (PrepareInto && !preparing)
		return false;
	const MeshPrep* prepared = Prepared && Prepared->Ready && Prepared->Actor == actor && Prepared->Mesh == mesh && &faces == &mesh->Faces ? Prepared : nullptr;

	// STAT MESH's figures, as DrawMeshDX's: the lights picked as the
	// original's DrawLodMesh clocks them (0x10b107b7-0x10b1080b); none
	// counted while worked out ahead, its lights set up before
	auto& panel = engine->render->PanelStats;
	bool timed = engine->render->StatPanels[RenderSubsystem::StatMesh] && !preparing;
	VertexLight vertexLight;
	if (preparing)
	{
		vertexLight = PrepareInto->Light;
	}
	else
	{
		StatClock lightSetClock(panel.MeshLightSet, timed);
		if (prepared)
		{
			vertexLight = prepared->Light;
			prepared->Taken = true;
		}
		else
			lightsys->InitVertexLight(vertexLight, actor, lightLocationActor, zoneActor, !OnItsOwn);
	}
	if (pass != MeshPass::Translucent && !preparing)
		panel.MeshLights += vertexLight.NumLights;
	vec3 eye = frame->ViewLocation.xyz();

	bool needTranslucentPass = false;

	// A check's draw that ended early compares nothing; the check is the
	// engine's thread's, a worker's Prepare leaving its flag alone, which
	// every worker would otherwise write at once
	if (!PrepareInto)
		Checking = false;
	// The faces worked out ahead (MeshPrep::Faces), while the flags and the
	// texture slots the draw finds are those the prep found them with: the
	// textures, the batches and the device's calls alone, in the faces'
	// order, as the draw below makes them
	if (prepared && prepared->FacesReady && !timed && !Wire && prepared->PolyFlags == polyFlags && mesh->Textures.size() <= 32)
	{
		const auto& textures = engine->render->Mesh.textures;
		UTexture* envmap = engine->render->Mesh.envmap;
		uint32_t mask = 0;
		for (size_t i = 0; i < mesh->Textures.size(); i++)
		{
			if (textures[i])
				mask |= 1u << i;
		}
		if (mask == prepared->TextureMask && (envmap != nullptr) == prepared->HasEnvMap)
		{
			if (FacesMode() == 1)
				return DrawPreparedFaces(frame, mesh, *prepared, vertexLight, fatness, polyFlags, pass);
			if (FacesMode() == 2)
			{
				// Gone through ahead's way into CheckAhead, then this draw's own
				// way, drawn, into CheckOwn, compared at its end
				CheckAhead.clear();
				CheckOwn.clear();
				FacesCapture = &CheckAhead;
				CheckAheadTranslucent = DrawPreparedFaces(frame, mesh, *prepared, vertexLight, fatness, polyFlags, pass);
				FacesCapture = nullptr;
				Checking = true;
			}
		}
	}

	// Faces share their vertices, and a vertex's place, normal and light
	// depend only on the vertex this draw (the light also on whether it is
	// unlit, below): each is worked out once a draw, in the cache.
	if (++vertexCacheGeneration == 0)
	{
		for (CachedMeshVertex& v : vertexCache)
			v.Generation = 0;
		vertexCacheGeneration = 1;
	}
	if (vertexCache.size() < (size_t)mesh->FrameVerts)
		vertexCache.resize(mesh->FrameVerts);
	const uint32_t generation = vertexCacheGeneration;

	// The vertex's place in the world at the frame's pose, its blends with
	// it; false if the mesh's data is out of bounds
	auto animateVertex = [&](size_t vindex, vec3& point) -> bool
	{
		size_t vindex0 = vindex + vertexOffsets[0];
		size_t vindex1 = vindex + vertexOffsets[1];

		if (vindex0 >= mesh->Verts.size() || vindex1 >= mesh->Verts.size())
			return false; // out of bounds

		vec3 vertex = mix(mesh->Verts[vindex0], mesh->Verts[vindex1], t0);
		if (t1 != 0.0f)
		{
			size_t vindex2 = vindex + vertexOffsets[2];
			if (vindex2 >= mesh->Verts.size())
				return false; // out of bounds

			vertex = mix(vertex, mesh->Verts[vindex2], t1);
		}
		vec3 restPose = mesh->Verts[vindex];
		for (int j = 0; j < blendCount; j++)
		{
			BlendInfo& b = blends[j];
			if (b.weight > 0.0f)
			{
				size_t blendVindex0 = vindex + b.offsets[0];
				size_t blendVindex1 = vindex + b.offsets[1];

				if (blendVindex0 >= mesh->Verts.size() || blendVindex1 >= mesh->Verts.size())
					continue;

				vec3 blendVertex = mix(mesh->Verts[blendVindex0], mesh->Verts[blendVindex1], b.t0);

				if (b.t1 != 0.0f)
				{
					size_t blendVindex2 = vindex + b.offsets[2];
					if (blendVindex2 >= mesh->Verts.size())
						continue;

					blendVertex = mix(blendVertex, mesh->Verts[blendVindex2], b.t1);
				}

				vertex += (blendVertex - restPose) * b.weight;
			}
		}

		point = (ObjectToWorld * vec4(vertex, 1.0f)).xyz();
		return true;
	};

	TextureInfo texinfo;
	UTexture* texinfoTexture = nullptr;

	// The original's vertex budget, worked out each draw
	// (dx-reverse-info/render-dll.md, mesh detail): it falls as one over the
	// actor's depth in the view, sooner for a complex mesh and a wide
	// view. Faces whose FaceLevel is past the budget go; each kept corner
	// walks its collapse list until its vertex is within it; and the
	// vertices past the whole number under (1 - LODMorph) of the unclamped
	// budget slide toward the vertex they collapse to, texture coordinates
	// with them, so detail fades rather than pops, beginning before the
	// first vertex goes -- but for one that collapses to the first vertex.
	// A mesh with LODStrength 0 or without the tables is drawn whole.
	bool lodActive = false;
	bool lodMorph = false;
	uint32_t lodBudget = 0;
	int lodMorphStart = 0;
	float lodMorphScale = 0.0f;
	if (&faces == &mesh->Faces && mesh->LODStrength > 0.0f && mesh->ModelVerts > 0 &&
		mesh->FaceLevel.size() >= mesh->Faces.size() &&
		mesh->CollapseWedgeThus.size() >= mesh->Wedges.size() &&
		mesh->CollapsePointThus.size() >= mesh->ModelVerts)
	{
		float depth = std::max((frame->Frame.WorldToView * vec4(actor->Location(), 1.0f)).z - mesh->LODZDisplace, 1.0f);
		float resolutionTerm = 0.3f + 0.7f * frame->Frame.FX / 640.0f;
		float complexityTerm = 0.25f + 0.003f * (float)mesh->ModelVerts;
		// The renderer's shape LOD (MLOD, 0.25) and mode (MLMODE, 1): from 3
		// the field of view left out, and at 0 the fixed factor (MLFIX, 1;
		// none 1) whatever the distance (DrawLodMesh 0x10b0ea80; bugs.md
		// WIN.29)
		RenderSubsystem* renderer = engine->render.get();
		float shapeLOD = renderer->ShapeLOD;
		// The original's angle, the view's unwidened: the original keeps its
		// angle across the width on any screen, so a mesh keeps its detail at
		// the same distance on a wide one as the original's, where the Hor+
		// angle would cut it (docs/NATIVES.md, mesh detail)
		float tanHalfFov = renderer->ShapeLODMode >= 3 ? 1.0f : std::tan(radians(frame->Frame.FovAngle) * 0.5f) / HorPlusWidening(frame->Frame.FX, frame->Frame.FY);
		float factor = 430.0f * resolutionTerm * actor->DrawScale() * actor->LODBias() * mesh->MeshScaleMax /
			(mesh->LODStrength * shapeLOD * tanHalfFov * depth * complexityTerm);
		if (renderer->ShapeLODMode == 0)
			factor = renderer->ShapeLODFix != 0.0f ? renderer->ShapeLODFix : 1.0f;
		// Held to the mesh's vertices as floats, before the conversions: a
		// budget past an int's range (a LODBias or DrawScale from script, a
		// field of view near 0) converted to 0 and INT_MIN on x86-64, so every
		// corner morphed fully to its target
		float budget = std::max((float)mesh->LODMinVerts, (float)mesh->ModelVerts * factor);
		lodBudget = (uint32_t)std::min(budget, (float)mesh->ModelVerts);
		lodMorphStart = (int)std::min((1.0f - mesh->LODMorph) * budget, (float)mesh->ModelVerts);
		// Morphing with the mode's first bit alone: 1 and 3
		lodMorph = (renderer->ShapeLODMode & 1) && mesh->LODMorph > 0.0f && lodMorphStart < (int)lodBudget;
		lodMorphScale = lodMorph ? 1.0f / (budget * mesh->LODMorph) : 0.0f;
		lodActive = true;
	}

	// Wire, as the original's DrawLodMesh draws a mesh with the viewer's
	// RendMap at wire (Render.dll 0x10b0ea80): each face within the budget,
	// whatever its material, as three lines -- its last corner to its first,
	// then each to the next --, its corners down their collapse lists and
	// slid as the faces' are; then each special face, the weapon triangle's,
	// between its special vertices; no face culled, nothing lit. The lines
	// of the colour of a mesh not selected, or green selected, over the
	// scene: D3DDrv draws every line at one depth before all (Draw2DLine)
	if (Wire)
	{
		vec4 color = actor->bSelected() ? vec4(0.2f, 0.8f, 0.1f, 0.0f) : vec4(0.6f, 0.4f, 0.1f, 0.0f);
		auto lines = [&](const vec3* points)
		{
			for (int i = 0; i < 3; i++)
				frame->Device->Draw3DLine(&frame->Frame, color, 0, points[(i + 2) % 3], points[i]);
		};
		size_t index = (size_t)-1;
		for (const MeshFace& face : faces)
		{
			index++;
			if (lodActive && mesh->FaceLevel[index] > lodBudget)
				continue;
			if (face.Indices[0] >= mesh->Wedges.size() || face.Indices[1] >= mesh->Wedges.size() || face.Indices[2] >= mesh->Wedges.size())
				continue;
			vec3 points[3];
			for (int i = 0; i < 3; i++)
			{
				uint16_t wedgeIndex = face.Indices[i];
				if (lodActive)
				{
					size_t steps = 0;
					while (mesh->Wedges[wedgeIndex].Vertex >= lodBudget && steps++ < mesh->Wedges.size())
					{
						uint16_t next = mesh->CollapseWedgeThus[wedgeIndex];
						if (next >= mesh->Wedges.size())
							break;
						wedgeIndex = next;
					}
				}
				const MeshWedge& wedge = mesh->Wedges[wedgeIndex];
				size_t vbase = (size_t)wedge.Vertex + baseVertexOffset;
				size_t vindex = mesh->ReMapAnimVerts.empty() || vbase >= mesh->ReMapAnimVerts.size() ? vbase : mesh->ReMapAnimVerts[vbase];
				if (!animateVertex(vindex, points[i]))
					return false;
				uint16_t morphTarget = lodMorph && (int)wedge.Vertex > lodMorphStart && wedge.Vertex < mesh->CollapsePointThus.size() ? mesh->CollapsePointThus[wedge.Vertex] : 0;
				if (morphTarget != 0)
				{
					float morphT = std::min((float)((int)wedge.Vertex - lodMorphStart) * lodMorphScale, 1.0f);
					size_t tbase = (size_t)morphTarget + baseVertexOffset;
					size_t tindex = mesh->ReMapAnimVerts.empty() ? tbase : (tbase < mesh->ReMapAnimVerts.size() ? mesh->ReMapAnimVerts[tbase] : tbase);
					vec3 targetPoint;
					if (animateVertex(tindex, targetPoint))
						points[i] = mix(points[i], targetPoint, morphT);
				}
			}
			lines(points);
		}
		if (&faces == &mesh->Faces)
		{
			for (const MeshFace& face : mesh->SpecialFaces)
			{
				vec3 points[3];
				bool inside = true;
				for (int i = 0; i < 3 && inside; i++)
				{
					size_t vbase = face.Indices[i];
					size_t vindex = mesh->ReMapAnimVerts.empty() || vbase >= mesh->ReMapAnimVerts.size() ? vbase : mesh->ReMapAnimVerts[vbase];
					inside = animateVertex(vindex, points[i]);
				}
				if (inside)
					lines(points);
			}
		}
		return false;
	}

	// A corner past the budget walks down its collapse list
	auto cornerWedge = [&](uint16_t wedgeIndex) -> uint16_t
	{
		if (lodActive)
		{
			size_t steps = 0;
			while (mesh->Wedges[wedgeIndex].Vertex >= lodBudget && steps++ < mesh->Wedges.size())
			{
				// A list leading past the wedges (a hand-made mesh's) ends here
				uint16_t next = mesh->CollapseWedgeThus[wedgeIndex];
				if (next >= mesh->Wedges.size())
					break;
				wedgeIndex = next;
			}
		}
		return wedgeIndex;
	};
	auto cornerIndex = [&](uint16_t vertex) -> size_t
	{
		size_t vbase = (size_t)vertex + baseVertexOffset;
		return mesh->ReMapAnimVerts.empty() || vbase >= mesh->ReMapAnimVerts.size() ? vbase : mesh->ReMapAnimVerts[vbase];
	};

	// A vertex of the budget where it lies this draw: at the frame's pose,
	// slid toward the vertex it collapses to at the top of the budget, as
	// the original's DrawLodMesh places it before it keeps a face
	// (0x10b0ea80); false if the mesh's data is out of bounds
	auto placeVertex = [&](uint16_t vertex, vec3& point) -> bool
	{
		if (!animateVertex(cornerIndex(vertex), point))
			return false;
		uint16_t morphTarget = lodMorph && (int)vertex > lodMorphStart && vertex < mesh->CollapsePointThus.size() ? mesh->CollapsePointThus[vertex] : 0;
		if (morphTarget != 0)
		{
			float morphT = std::min((float)((int)vertex - lodMorphStart) * lodMorphScale, 1.0f);
			vec3 targetPoint;
			if (animateVertex(cornerIndex(morphTarget), targetPoint))
				point = mix(point, targetPoint, morphT);
		}
		return true;
	};

	// A bParticles mesh draws no face, but each vertex of the budget, placed
	// as a face's would be, as a particle (DrawParticles)
	if (actor->bParticles())
	{
		uint32_t count = lodActive ? lodBudget : (uint32_t)mesh->ModelVerts;
		particlePoints.clear();
		for (uint32_t v = 0; v < count && v <= 0xffff; v++)
		{
			vec3 point;
			if (!placeVertex((uint16_t)v, point))
				return false;
			particlePoints.push_back(point);
		}
		return DrawParticles(frame, actor, polyFlags, pass);
	}

	// The vertex's entry in the cache, placed this draw, its normal begun;
	// none past the cache (a hand-made mesh's), its corner placed for its
	// face alone. False if the mesh's data is out of bounds.
	auto cachedVertex = [&](uint16_t vertex, CachedMeshVertex*& entry) -> bool
	{
		size_t vindex = cornerIndex(vertex);
		entry = nullptr;
		if (vindex >= vertexCache.size())
			return true;
		CachedMeshVertex& c = vertexCache[vindex];
		if (c.Generation != generation)
		{
			if (!placeVertex(vertex, c.Point))
				return false;
			c.Generation = generation;
			c.Normal = vec3(0.0f);
			c.LightKey = 0;
			c.TakenUnlit = false;
			c.Prepared = false;
		}
		entry = &c;
		return true;
	};

	// Each vertex's normal, as the original's DrawLodMesh makes it each draw
	// (0x10b0ea80): the sum of the unit normals of the faces within the
	// budget that use it, as they lie this draw, whatever their material,
	// made a unit -- |n|² + 0.001 under the root, as its table takes it --
	// so that at reduced detail the shading follows the coarse faces. A
	// vertex is moved out along its normal by the fatness once its face is
	// kept. The original makes each face's normal from its corners in the
	// frame's view space, which a mirror's frame reflects, and does not
	// multiply it by the frame's Mirror as its facing test does
	// (render-dll.md, a face's normal in a mirror's frame): in a mirror's
	// frame every normal is turned round, so a face lit from one side in
	// the main view is lit from the other in its reflection, as D3DDrv's
	// frames of Liberty Island's lobby floor show, and a mirror's in a
	// mirror the right way again.
	const float mirrored = frame->MirrorFlag ? -1.0f : 1.0f;
	auto faceNormal = [mirrored](const vec3& a, const vec3& b, const vec3& c)
	{
		vec3 n = cross(b - a, c - a);
		return n * (mirrored / std::sqrt(dot(n, n) + 0.001f));
	};
	// The vertices placed at the frame's pose and their normals made, timed
	// for STAT MESH's GetFrame, as the original's DrawLodMesh clocks its
	// GetFrame (0x10b0edd0-0x10b0ee3c)
	std::optional<StatClock> getFrameClock(std::in_place, panel.MeshGetFrame, timed);
	if (prepared)
	{
		// As the worker placed them, their normals made and each lit
		vertexCache = prepared->Vertices;
		for (CachedMeshVertex& c : vertexCache)
			c.Generation = c.Generation == prepared->Generation ? generation : 0;
	}
	else
	{
		size_t normalFace = (size_t)-1;
		for (const MeshFace& face : faces)
		{
			normalFace++;
			if (lodActive && mesh->FaceLevel[normalFace] > lodBudget)
				continue;
			if (face.Indices[0] >= mesh->Wedges.size() || face.Indices[1] >= mesh->Wedges.size() || face.Indices[2] >= mesh->Wedges.size())
				continue;
			CachedMeshVertex* corners[3];
			vec3 points[3];
			for (int i = 0; i < 3; i++)
			{
				uint16_t vertex = mesh->Wedges[cornerWedge(face.Indices[i])].Vertex;
				if (!cachedVertex(vertex, corners[i]))
					return false;
				if (corners[i])
					points[i] = corners[i]->Point;
				else if (!placeVertex(vertex, points[i]))
					return false;
			}
			vec3 n = faceNormal(points[0], points[1], points[2]);
			for (int i = 0; i < 3; i++)
			{
				if (corners[i])
					corners[i]->Normal += n;
			}
		}
		for (CachedMeshVertex& c : vertexCache)
		{
			if (c.Generation == generation)
				c.Normal = c.Normal * (1.0f / std::sqrt(dot(c.Normal, c.Normal) + 0.001f));
		}
	}
	getFrameClock.reset();

	// Worked out ahead: each vertex placed lit, at its place moved out by the
	// fatness, as a lit corner of a face is lit below, and kept for the draws
	if (preparing)
	{
		for (CachedMeshVertex& c : vertexCache)
		{
			if (c.Generation != generation)
				continue;
			vec3 point = c.Point;
			if (fatness != 0.0f)
				point += c.Normal * fatness;
			c.PrepLight = vertexLight.GetVertexLight(point, c.Normal, false);
			c.Prepared = true;
		}

		// The faces a draw goes through, as the draw below goes through
		// them: those it passes over left out, each kept one's corners, its
		// pass, whether it faces away, and which corners an unlit face in
		// view before it has made unlit (TakenUnlit, cleared after), the same
		// in every pass, an unlit face marking its corners in whichever pass
		MeshPrep& prep = *PrepareInto;
		prep.Faces.clear();
		prep.NeedTranslucent = false;
		prep.PolyFlags = polyFlags;
		bool facesOk = mesh->Textures.size() <= 32;
		if (facesOk)
			prep.TextureMask = MeshTextureMask(actor, mesh, prep.HasEnvMap);
		size_t prepFace = (size_t)-1;
		for (const MeshFace& face : faces)
		{
			prepFace++;
			if (!facesOk)
				break;
			if (lodActive && mesh->FaceLevel[prepFace] > lodBudget)
				continue;
			if (face.MaterialIndex >= mesh->Materials.size())
				continue;
			if (face.Indices[0] >= mesh->Wedges.size() || face.Indices[1] >= mesh->Wedges.size() || face.Indices[2] >= mesh->Wedges.size())
				continue;
			const MeshMaterial& material = mesh->Materials[face.MaterialIndex];
			if (material.PolyFlags & PF_Invisible)
				continue;
			uint32_t renderflags = material.PolyFlags | polyFlags;
			bool hasTexture = material.TextureIndex >= 0 && (size_t)material.TextureIndex < mesh->Textures.size() && ((prep.TextureMask >> material.TextureIndex) & 1);
			if (!hasTexture || (renderflags & PF_Environment))
				hasTexture = prep.HasEnvMap;
			if (!hasTexture)
				continue;
			bool unlit = !!(renderflags & PF_Unlit);
			bool twosided = !!(renderflags & PF_TwoSided);
			bool isTranslucent = (renderflags & (PF_Translucent | PF_Modulated | PF_Highlighted)) != 0;
			if (isTranslucent)
				prep.NeedTranslucent = true;

			PreparedFace pf;
			pf.Material = face.MaterialIndex;
			pf.Flags = isTranslucent ? PreparedFace::Translucent : 0;
			GouraudVertex corners[3];
			for (int i = 0; i < 3 && facesOk; i++)
			{
				uint16_t wedgeIndex = cornerWedge(face.Indices[i]);
				const MeshWedge& wedge = mesh->Wedges[wedgeIndex];
				size_t vindex = cornerIndex(wedge.Vertex);
				// A corner past the cache (a hand-made mesh's): the draw
				// works its faces out itself
				if (vindex >= vertexCache.size() || vertexCache[vindex].Generation != generation)
				{
					facesOk = false;
					break;
				}
				pf.Vertex[i] = (uint32_t)vindex;
				corners[i].Point = vertexCache[vindex].Point;
				pf.U[i] = wedge.U;
				pf.V[i] = wedge.V;
				uint16_t morphTarget = lodMorph && (int)wedge.Vertex > lodMorphStart && wedge.Vertex < mesh->CollapsePointThus.size() ? mesh->CollapsePointThus[wedge.Vertex] : 0;
				if (morphTarget != 0)
				{
					float morphT = std::min((float)((int)wedge.Vertex - lodMorphStart) * lodMorphScale, 1.0f);
					uint16_t targetWedgeIndex = mesh->CollapseWedgeThus[wedgeIndex];
					if (targetWedgeIndex != wedgeIndex && targetWedgeIndex < mesh->Wedges.size())
					{
						const MeshWedge& targetWedge = mesh->Wedges[targetWedgeIndex];
						if (targetWedge.U != wedge.U || targetWedge.V != wedge.V)
						{
							pf.U[i] = (uint8_t)(int)(((double)targetWedge.U - (double)wedge.U) * morphT + (double)wedge.U);
							pf.V[i] = (uint8_t)(int)(((double)targetWedge.V - (double)wedge.V) * morphT + (double)wedge.V);
						}
					}
				}
			}
			if (!facesOk)
				break;
			if (!twosided && !FacesEye(corners, eye))
				pf.Flags |= PreparedFace::Culled;
			else if (unlit && FaceInView(frame->Frame, corners))
			{
				for (int i = 0; i < 3; i++)
					vertexCache[pf.Vertex[i]].TakenUnlit = true;
			}
			for (int i = 0; i < 3; i++)
			{
				if (unlit || vertexCache[pf.Vertex[i]].TakenUnlit)
					pf.Flags |= PreparedFace::Unlit << i;
			}
			prep.Faces.push_back(pf);
		}
		for (CachedMeshVertex& c : vertexCache)
			c.TakenUnlit = false;
		prep.FacesReady = facesOk;

		PrepareInto->Vertices = std::move(vertexCache);
		PrepareInto->Generation = generation;
		PrepareInto->Ready = true;
		return false;
	}

	// The faces, timed for STAT MESH's Sub less their light and draws, as
	// the original clocks its face draw (0x10b0bc36-0x10b0c4fd)
	FacePassClock facesClock(timed, panel.MeshSub);

	// Consecutive faces with one texture and one set of flags go to the
	// device in one call, which sets up the texture and pipeline once
	faceBatch.clear();
	uint32_t batchFlags = 0;
	auto drawBatch = [&]()
	{
		if (!faceBatch.empty())
		{
			// Timed for STAT MESH's Tmap, as the original's face draw clocks
			// the device's (0x10b0cc02-0x10b0cc57)
			StatClock tmapClock(panel.MeshTmap, timed);
			if (Checking)
				CheckOwn.push_back({ texinfoTexture, batchFlags, faceBatch });
			frame->Device->DrawGouraudTriangles(&frame->Frame, texinfo, faceBatch.data(), (int)(faceBatch.size() / 3), batchFlags);
			panel.MeshPolys += (int)(faceBatch.size() / 3);
			faceBatch.clear();
		}
	};

	GouraudVertex vertices[3];
	size_t faceIndex = (size_t)-1;
	for (const MeshFace& face : faces)
	{
		faceIndex++;
		if (lodActive && mesh->FaceLevel[faceIndex] > lodBudget)
			continue;

		if (face.MaterialIndex >= mesh->Materials.size())
			continue;

		// A face naming a wedge past the mesh's (a hand-made mesh's) is passed
		// over, as the load passes it over for the normals
		if (face.Indices[0] >= mesh->Wedges.size() || face.Indices[1] >= mesh->Wedges.size() || face.Indices[2] >= mesh->Wedges.size())
			continue;

		const MeshMaterial& material = mesh->Materials[face.MaterialIndex];

		if (material.PolyFlags & PF_Invisible)
			continue;

		uint32_t renderflags = material.PolyFlags | polyFlags;
		// A slot past the mesh's textures (a hand-made mesh's material) holds
		// another mesh's: none, so the environment map stands in
		UTexture* tex = material.TextureIndex >= 0 && (size_t)material.TextureIndex < mesh->Textures.size() ? engine->render->Mesh.textures[material.TextureIndex] : nullptr;
		if (!tex || (renderflags & PF_Environment))
			tex = engine->render->Mesh.envmap;

		// skip if no texture
		if (!tex)
			continue;
		renderflags |= tex->PolyFlags() & PF_Masked;
		bool unlit = !!(renderflags & PF_Unlit);
		bool twosided = !!(renderflags & PF_TwoSided);

		// A face of the other pass is not drawn here, but an unlit one is
		// still culled as the original culls it, for the level it writes
		// into its corners (below)
		bool drawn = true;
		bool isTranslucent = (renderflags & (PF_Translucent | PF_Modulated | PF_Highlighted)) != 0;
		if (isTranslucent && pass == MeshPass::Opaque)
		{
			needTranslucentPass = true;
			drawn = false;
		}
		else if (!isTranslucent && pass == MeshPass::Translucent)
		{
			// We already drew the opaque surface
			drawn = false;
		}
		if (!drawn && !unlit)
			continue;

		uint32_t drawFlags = renderflags;
		if (drawn)
		{
			if (tex != texinfoTexture || drawFlags != batchFlags)
				drawBatch();

			// The texture's info once for all its faces: its modified flag
			// stays set until the device takes it with the first batch drawn.
			if (tex != texinfoTexture)
			{
				texinfo = {};
				engine->render->UpdateTextureInfo(texinfo, tex);
				texinfoTexture = tex;
			}
		}

		// As DrawMeshDX's, the factors DrawLodMesh takes (0x10b10b4e)
		float uscale = (texinfo.Texture ? texinfo.USize * texinfo.UScale : 256) * (1.0f / 256.0f);
		float vscale = (texinfo.Texture ? texinfo.VSize * texinfo.VScale : 256) * (1.0f / 256.0f);

		vec3 normals[3];
		CachedMeshVertex* cached[3] = {};
		bool uncached = false;
		for (int i = 0; i < 3; i++)
		{
			uint16_t wedgeIndex = cornerWedge(face.Indices[i]);
			const MeshWedge& wedge = mesh->Wedges[wedgeIndex];
			if (!cachedVertex(wedge.Vertex, cached[i]))
			{
				drawBatch();
				return false;
			}
			if (cached[i])
			{
				vertices[i].Point = cached[i]->Point;
				normals[i] = cached[i]->Normal;
			}
			else
			{
				if (!placeVertex(wedge.Vertex, vertices[i].Point))
				{
					drawBatch();
					return false;
				}
				uncached = true;
			}
			vertices[i].UV = { wedge.U * uscale, wedge.V * vscale };

			// The top of the budget slides its texture coordinates toward the
			// wedge it collapses to, as bytes, rounded down
			uint16_t morphTarget = lodMorph && (int)wedge.Vertex > lodMorphStart && wedge.Vertex < mesh->CollapsePointThus.size() ? mesh->CollapsePointThus[wedge.Vertex] : 0;
			if (morphTarget != 0)
			{
				float morphT = std::min((float)((int)wedge.Vertex - lodMorphStart) * lodMorphScale, 1.0f);
				uint16_t targetWedgeIndex = mesh->CollapseWedgeThus[wedgeIndex];
				if (targetWedgeIndex != wedgeIndex && targetWedgeIndex < mesh->Wedges.size())
				{
					const MeshWedge& targetWedge = mesh->Wedges[targetWedgeIndex];
					if (targetWedge.U != wedge.U || targetWedge.V != wedge.V)
					{
						uint8_t u = (uint8_t)(int)(((double)targetWedge.U - (double)wedge.U) * morphT + (double)wedge.U);
						uint8_t v = (uint8_t)(int)(((double)targetWedge.V - (double)wedge.V) * morphT + (double)wedge.V);
						vertices[i].UV = { u * uscale, v * vscale };
					}
				}
			}
		}
		// A corner past the cache takes its face's normal
		if (uncached)
		{
			vec3 n = faceNormal(vertices[0].Point, vertices[1].Point, vertices[2].Point);
			for (int i = 0; i < 3; i++)
			{
				if (!cached[i])
					normals[i] = n;
			}
		}

		// The original's DrawLodMesh draws a face that faces away only when
		// the actor's or its material's flags make it two-sided
		if (!twosided && !FacesEye(vertices, eye))
			continue;

		// The original lights each vertex once a draw, before any face is
		// drawn (DrawLodMesh 0x10b0ea80); its face draw then writes the
		// unlit level into the light of each corner of an unlit face as it
		// draws it (0x10b0bab0), so a face drawn after that one takes the
		// level at the corners they share: the LAM's, the NanoKey's, the
		// security camera's. It draws every face it keeps in their order,
		// whichever pass draws them here: within the budget, facing the eye
		// or two-sided, and not wholly beyond one side of the view.
		if (unlit && FaceInView(frame->Frame, vertices))
		{
			for (int i = 0; i < 3; i++)
			{
				if (cached[i])
					cached[i]->TakenUnlit = true;
			}
		}
		if (!drawn)
			continue;

		// Each corner moved out along its normal by the fatness, as the
		// original moves a vertex it lights, after the faces are kept
		if (fatness != 0.0f)
		{
			for (int i = 0; i < 3; i++)
				vertices[i].Point += normals[i] * fatness;
		}

		if (renderflags & PF_Environment)
		{
			// The original's (Render.dll 0x10b0bab0): the eye's line to the
			// vertex mirrored by its normal, in the world's axes.
			vec3 viewer = frame->ViewLocation.xyz();
			for (int i = 0; i < 3; i++)
			{
				vec3 p = reflect(normalize(vertices[i].Point - viewer), normals[i]);
				vertices[i].UV = { (p.x + 1.0f) * 128.0f * uscale, (p.y + 1.0f) * 128.0f * vscale };
			}
		}

		for (int i = 0; i < 3; i++)
		{
			CachedMeshVertex* c = cached[i];
			// No vertex fog, as DrawMeshDX's
			vertices[i].Fog = vec4(0.0f);
			bool cornerUnlit = unlit || (c && c->TakenUnlit);
			uint32_t lightKey = 1 | (cornerUnlit ? 2 : 0);
			if (c && c->LightKey == lightKey)
			{
				vertices[i].Light = c->Light;
			}
			else
			{
				// Timed for STAT MESH's Light and counted for its
				// VertLights, as the original's vertex light clocks and
				// counts its own (0x10b0282e-0x10b02fdc, 0x10b02894)
				StatClock lightClock(panel.MeshLight, timed);
				panel.VertLights += vertexLight.NumLights;
				// A lit corner lit ahead, on a worker, at this place (MeshPrep)
				vertices[i].Light = c && c->Prepared && !cornerUnlit ? c->PrepLight : vertexLight.GetVertexLight(vertices[i].Point, normals[i], cornerUnlit);
				if (c)
				{
					c->Light = vertices[i].Light;
					c->LightKey = lightKey;
				}
			}
		}

		faceBatch.push_back(vertices[0]);
		faceBatch.push_back(vertices[1]);
		faceBatch.push_back(vertices[2]);
		batchFlags = drawFlags;
	}
	drawBatch();

	if (Checking)
	{
		Checking = false;
		FacesCheck.Draws++;
		if (CheckAheadTranslucent == needTranslucentPass && SameBatches(CheckAhead, CheckOwn))
			FacesCheck.Same++;
		else
		{
			FacesCheck.Differ++;
			LogMessage("MESHFACES: differ, " + actor->Class->Name.ToString() + " " + actor->Name.ToString() + " pass " + std::to_string((int)pass) +
				" batches " + std::to_string(CheckAhead.size()) + "/" + std::to_string(CheckOwn.size()) + " translucent " + std::to_string(CheckAheadTranslucent) + "/" + std::to_string(needTranslucentPass));
		}
		if (FacesCheck.Draws % 2000 == 0)
			LogMessage("MESHFACES: " + std::to_string(FacesCheck.Draws) + " draws checked, " + std::to_string(FacesCheck.Same) + " the same, " + std::to_string(FacesCheck.Differ) + " differ");
	}
	return needTranslucentPass;
}

// A bParticles mesh as the original's DrawLodMesh and DrawMesh draw one
// (Render.dll 0x10b0f7a0, 0x10b0d6be): no face, but each vertex given that
// lies within the view's four sides and deeper than a unit as a tile of
// the actor's Texture, its size times the draw scale about the vertex,
// upright and facing the view, at the vertex's own projection, as a
// polygon's corner is projected -- or, with bRandomFrame, of the MultiSkins
// entry its place in the mesh picks, the ceiling of a third of 88 times its
// index over 32 (its byte offset in the original's vertex pool), mod 8, at
// the frame of that texture's animation the actor's life has reached, one
// with none passed over. Each is lit by the unlit level, AmbientGlow / 256 +
// ScaleGlow / 2 held to 0-1, times ScaleGlow, each channel at most 1, and
// drawn two-sided in the actor's style. With no Texture the original's
// DrawLodMesh fails an assertion and its DrawMesh draws nothing: none here.
bool VisibleMesh::DrawParticles(VisibleFrame* frame, UActor* actor, uint32_t polyFlags, MeshPass pass)
{
	UTexture* own = actor->Texture();
	if (!own)
		return false;
	bool translucent = (polyFlags & (PF_Translucent | PF_Modulated)) != 0;
	if (pass == MeshPass::Opaque && translucent)
		return true;
	if (pass == MeshPass::Translucent && !translucent)
		return false;

	engine->render->UpdateTexture(own);
	own = own->GetAnimTexture();

	float level = std::clamp(actor->AmbientGlow() / 256.0f + actor->ScaleGlow() * 0.5f, 0.0f, 1.0f);
	if (actor->ScaleGlow() != 1.0f)
		level = std::min(level * actor->ScaleGlow(), 1.0f);
	vec3 color(level);

	const SceneNode& node = frame->Frame;
	float tx = (float)std::tan(radians(node.FovAngle) * 0.5f);
	float ty = node.FX > 0.0f ? tx * node.FY / node.FX : tx;
	float life = 0.0f;
	if (actor->bRandomFrame())
	{
		float defaultLife = actor->Class->GetDefaultObject<UActor>()->LifeSpan();
		life = defaultLife > 0.0f ? std::clamp(1.0f - actor->LifeSpan() / defaultLife, 0.0f, 1.0f) : 0.0f;
	}

	for (size_t i = 0; i < particlePoints.size(); i++)
	{
		const vec3& point = particlePoints[i];
		vec4 p = node.WorldToView * vec4(point, 1.0f);
		if (!(p.z > 1.0f) || p.z * tx + p.x < 0.0f || p.z * tx - p.x < 0.0f || p.z * ty + p.y < 0.0f || p.z * ty - p.y < 0.0f)
			continue;

		UTexture* texture = own;
		if (actor->bRandomFrame())
		{
			texture = actor->GetMultiskin((int)std::ceil((float)((88 * i) >> 5) * 0.33333334f) % 8);
			if (!texture)
				continue;
			int count = texture->GetAnimTextureCount();
			int frameIndex = std::clamp((int)((float)count * life - 0.5f), 0, count - 1);
			for (int k = 0; k < frameIndex && texture->AnimNext(); k++)
				texture = texture->AnimNext();
			engine->render->UpdateTexture(texture);
		}
		if (texture->UsedMipmaps.empty())
			continue;

		TextureInfo texinfo;
		texinfo.Texture = texture;
		texinfo.CacheID = (uint64_t)(ptrdiff_t)texture;
		texinfo.bRealtimeChanged = texture->TakeChange();
		texinfo.Format = texture->UsedFormat;
		texinfo.Mips = texture->UsedMipmaps.data();
		texinfo.NumMips = (int)texture->UsedMipmaps.size();
		texinfo.USize = texture->USize();
		texinfo.VSize = texture->VSize();
		if (texture->Palette())
			texinfo.Palette = (TextureColor*)texture->Palette()->Colors.data();
		engine->render->ApplyDetailLOD(texinfo);

		uint32_t flags = PF_TwoSided | (polyFlags & (PF_Masked | PF_Translucent | PF_Modulated | PF_NoSmooth)) | texture->PolyFlags();
		if (texture->bMasked())
			flags |= PF_Masked;
		flags = RenderDevice::TileFlags(texinfo, flags);
		if (flags & PF_Invisible)
			continue;

		float width = (float)texture->USize(), height = (float)texture->VSize();
		vec3 side = frame->ViewRotation.YAxis * (width * actor->DrawScale() * 0.5f);
		vec3 up = frame->ViewRotation.ZAxis * (height * actor->DrawScale() * 0.5f);
		GouraudVertex vertices[4];
		vertices[0].Point = point - side - up;
		vertices[0].UV = { 0.0f, height };
		vertices[1].Point = point + side - up;
		vertices[1].UV = { width, height };
		vertices[2].Point = point + side + up;
		vertices[2].UV = { width, 0.0f };
		vertices[3].Point = point - side + up;
		vertices[3].UV = { 0.0f, 0.0f };
		for (GouraudVertex& v : vertices)
		{
			v.Light = color;
			v.Fog = vec4(0.0f);
		}
		frame->Device->DrawGouraudPolygon(&frame->Frame, texinfo, vertices, 4, flags);
	}
	return translucent;
}

void VisibleMesh::DrawDebugInfo(VisibleFrame* frame, UActor* actor)
{
	auto pawn = UObject::TryCast<UPawn>(actor);
	if (!pawn || !pawn->StateFrame)
		return;

	// Draw debug line to where pawn is trying to go
	{
		vec3 end;
		if (pawn->StateFrame->LatentState == LatentRunState::MoveTo)
		{
			end = pawn->Destination();
		}
		else if (pawn->StateFrame->LatentState == LatentRunState::MoveToward && pawn->MoveTarget())
		{
			end = pawn->MoveTarget()->Location();
		}
		else if (pawn->StateFrame->LatentState == LatentRunState::StrafeTo)
		{
			end = pawn->Destination();
		}
		else if (pawn->StateFrame->LatentState == LatentRunState::StrafeFacing)
		{
			end = pawn->Destination();
		}
		else
		{
			return;
		}

		vec3 start = pawn->Location();
		start.z += pawn->BaseEyeHeight();
		end.z += pawn->BaseEyeHeight();

		bool visible = pawn->FastTrace(end, start);
		engine->render->Device->Draw3DLine(
			&frame->Frame,
			visible ? vec4(1.0f, 1.0f, 1.0f, 1.0f) : vec4(1.0f, 0.0f, 0.0f, 1.0f),
			0,
			start,
			end);
	}

	// Draw desired rotation:
	{
		vec3 start = pawn->Location();
		start.z += pawn->BaseEyeHeight() * 0.5f;
		vec3 end = start + (Coords::Rotation(pawn->DesiredRotation()).ToMatrix() * vec4(1.0f, 0.0f, 0.0f, 1.0f)).xyz() * 100.0f;
		engine->render->Device->Draw3DLine(
			&frame->Frame,
			vec4(0.6f, 0.6f, 1.0f, 1.0f),
			0,
			start,
			end);

		end = pawn->Focus();
		engine->render->Device->Draw3DLine(
			&frame->Frame,
			vec4(0.6f, 1.0f, 0.6f, 1.0f),
			0,
			start,
			end);
	}

	// Draw last calculated path for the bot
	vec3 start = pawn->Location();
	start.z += pawn->BaseEyeHeight();

	for (UNavigationPoint* p : pawn->RouteCache())
	{
		if (!p)
			break;
		vec3 end = p->Location();
		end.z += pawn->BaseEyeHeight();
		engine->render->Device->Draw3DLine(
			&frame->Frame,
			vec4(1.0f, 1.0f, 0.0f, 1.0f),
			0,
			start,
			end);
		start = end;
	}
}
