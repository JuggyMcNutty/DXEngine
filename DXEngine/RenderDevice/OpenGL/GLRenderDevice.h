#pragma once

#include "RenderDevice/RenderDevice.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"

#include "Math/vec.h"
#include "Math/mat.h"
#include <set>
#include <string>

#include "GLTextureManager.h"
#include "GLUploadManager.h"
#include "GLCachedTexture.h"

#include "GLHandles.h"

struct GLSceneVertex
{
	uint32_t Flags;
	vec3 Position;
	vec2 TexCoord;
	vec2 TexCoord2;
	vec2 TexCoord3;
	vec2 TexCoord4;
	vec4 Color;
};

struct GLScenePushConstants
{
	mat4 ObjectToProjection;
	mat4 ObjectToView;
	vec4 NearClip;
};

struct GLPresentPushConstants
{
	float Contrast;
	float Saturation;
	float Padding; // GammaCorrection kept at 16 bytes
	float HdrScale;
	vec4 GammaCorrection;
};

struct GLBloomPushConstants
{
	float SampleWeights[8];
};

struct GLViewport
{
	float X;
	float Y;
	float Width;
	float Height;
	float MinDepth;
	float MaxDepth;
};

class GLRenderDevice : public RenderDevice
{
public:
	GLRenderDevice(Widget* viewport);
	~GLRenderDevice();

	// The scene lives in offscreen buffers and the present pass scales it to
	// the window, so it can be drawn smaller (Settings.json
	// Performance.RenderScale -- the handheld's 853×480).
	bool SupportsRenderScale() const override { return true; }
	// The driver's largest scene (Init): its textures', framebuffers' and
	// viewport's limits
	int MaxRenderSize() const override { return MaxSceneSize; }
	int MaxSceneSize = 0;

	// To do: port this
	bool Init(int NewX, int NewY, bool Fullscreen);
	std::string InitError; // why Init failed, for the device's exception
	bool SetRes(int NewX, int NewY, bool Fullscreen);
	void Exit();

	void Flush(bool AllowPrecache) override;
	void SetLODBias(float bias) override;
	void Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear) override;
	void Unlock(bool Blit) override;
	void DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet) override;
	void DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags) override;
	void DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags) override;
	void DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags) override;
	void Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 OrigP, vec3 OrigQ) override;
	void Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) override;
	void ClearZ() override;
	void ReadPixels(TextureColor* Pixels) override;
	// None while a failed resize leaves the buffers ReadPixels reads unmade:
	// the size is set before they are made
	void LastFrameSize(int& width, int& height) const override
	{
		bool made = SceneBuffers.PPImage[0] && SceneBuffers.PPFramebuffer[0] && SceneBuffers.PPFramebuffer[1];
		width = made ? SceneBuffers.Width : 0;
		height = made ? SceneBuffers.Height : 0;
	}
	void EndFlash() override;
	void TakeBloom() override;
	void SetSceneNode(SceneNode* Frame) override;
	void PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags) override;
	bool SupportsTextureFormat(TextureFormat Format) override;
	// On OpenGL ES: a GPU that filters no floats takes bytes alone (Mali's,
	// PowerVR's), and the Air X's Adreno, which does, draws a fifth more
	// frames by them
	bool LightPagesAsBytes() const override { return IsGLES; }
	// Whether the context is OpenGL ES (the upload manager's page images)
	bool IsES() const { return IsGLES; }
	void UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL) override;


	void SetDebugName(GLenum type, GLuint handle, const char* name);

	// A GL error in a frame (Lock, Unlock, a texture's upload, a read-back),
	// logged with its names, each line once, the game going on: the call
	// that erred did nothing, where its throw ended the game. A lost
	// context's is thrown, named.
	void LogFrameGLErrors(const char* what);

	template<typename T> void SetDebugName(const T& object, const char* name)
	{
		if (object)
			SetDebugName(object->Type, object->Handle, name);
	}

	int BufferCount = 2;

	struct PPBlurLevel
	{
		std::shared_ptr<GLTexture2D> VTexture;
		std::shared_ptr<GLFramebuffer> VFramebuffer;
		std::shared_ptr<GLTexture2D> HTexture;
		std::shared_ptr<GLFramebuffer> HFramebuffer;
		int Width = 0;
		int Height = 0;
	};

	struct
	{
		std::shared_ptr<GLFramebuffer> Framebuffer;
		std::shared_ptr<GLTexture2D> ColorBuffer;
		std::shared_ptr<GLTexture2D> DepthBuffer;
		std::shared_ptr<GLFramebuffer> PPFramebuffer[2];
		std::shared_ptr<GLTexture2D> PPImage[2];
		enum { NumBloomLevels = 4 };
		PPBlurLevel BlurLevels[NumBloomLevels];
		int Width = 0;
		int Height = 0;
		int Multisample = 0;
		GLenum ColorFormat = GL_RGBA8; // the color buffers': RGB10_A2, RGBA8 or RGBA16F
	} SceneBuffers;

	struct ScenePipelineState
	{
		GLenum PrimitiveTopology = GL_TRIANGLES;
		GLProgram* ShaderProgram = nullptr;
		std::shared_ptr<GLBlendState> BlendState;
		std::shared_ptr<GLDepthStencilState> DepthStencilState;
		float MinDepth = 0.1f;
		float MaxDepth = 1.0f;
		float DepthBias = 0.0f; // glPolygonOffset's factor and units; 0, none
	};

	struct
	{
		std::shared_ptr<GLVertexShader> VertexShader;
		std::shared_ptr<GLInputLayout> InputLayout;
		std::shared_ptr<GLBuffer> VertexBuffer;
		std::shared_ptr<GLBuffer> IndexBuffer;
		std::shared_ptr<GLBuffer> ConstantBuffer;
		std::shared_ptr<GLRasterizerState> RasterizerState[2];
		std::shared_ptr<GLFragmentShader> FragmentShader;
		std::shared_ptr<GLFragmentShader> FragmentShaderAlphaTest;
		std::shared_ptr<GLProgram> ShaderProgram;
		std::shared_ptr<GLProgram> ShaderProgramAlphaTest;
		// The two programs' twins for a mirror's frame without clip distances
		// (ClipDiscard), which discard what lies behind its plane
		std::shared_ptr<GLVertexShader> ClipVertexShader;
		std::shared_ptr<GLFragmentShader> ClipFragmentShader;
		std::shared_ptr<GLFragmentShader> ClipFragmentShaderAlphaTest;
		std::shared_ptr<GLProgram> ClipShaderProgram;
		std::shared_ptr<GLProgram> ClipShaderProgramAlphaTest;
		std::shared_ptr<GLSampler> Samplers[4];
		ScenePipelineState Pipelines[33];
		// Pipelines' first 32 a step toward the viewer, and away from it
		// (SurfaceInfo::DepthBias 1 and -1)
		ScenePipelineState BiasedPipelines[32];
		ScenePipelineState AwayPipelines[32];
		ScenePipelineState LinePipeline[2];
	} ScenePass;

	// What the staging arrays hold: a frame's draws, most frames
	static const int SceneVertexBufferSize = 64 * 1024;
	static const int SceneIndexBufferSize = 128 * 1024;

	struct DrawBatchEntry
	{
		size_t SceneIndexStart = 0;
		size_t SceneIndexEnd = 0;
		size_t Node = 0; // its scene node, in QueuedNodes
		ScenePipelineState* Pipeline = nullptr;
		GLCachedTexture* Tex = nullptr;
		GLCachedTexture* Lightmap = nullptr;
		GLCachedTexture* Detailtex = nullptr;
		GLCachedTexture* Macrotex = nullptr;
		uint32_t TexSamplerMode = 0;
		uint32_t DetailtexSamplerMode = 0;
		uint32_t MacrotexSamplerMode = 0;
		float BlendConstants[4] = {};
	} Batch;
	std::vector<DrawBatchEntry> QueuedBatches;
	GLCachedTexture* nulltex = nullptr;

	// What a scene node sets for the draws that follow it (SetSceneNode,
	// EndFlash): the scene's constants, the viewport and a mirror's clip.
	// The queued draws' nodes, in order, the last the one being drawn into;
	// their constants go up side by side in the one constant buffer, each at
	// a multiple of ConstantStride, and a draw binds its node's range.
	struct SceneNodeState
	{
		GLScenePushConstants Constants = {};
		GLViewport Viewport = {};
		bool ClipDistance = false;
		bool ClipDiscard = false;
	};
	std::vector<SceneNodeState> QueuedNodes;
	std::vector<uint8_t> StagingConstants;
	size_t ConstantStride = sizeof(GLScenePushConstants); // rounded up to GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT (CreateScenePass)
	static const size_t NoNode = ~(size_t)0;
	// The queue's number, from 1, a new one after each time it is drawn
	uint64_t QueueSerial = 1;
	// Before a texture's image changes: the queue drawn if a draw in it uses
	// the texture, so that draw has the image it was queued with
	void DrawQueuedWith(const GLCachedTexture* tex);

	// The state the scene's draws last set (DrawEntry), so that a draw sets
	// only what differs from the one before -- some 750 draws a frame, most
	// with the last one's program, samplers, blend and depth state. Whatever
	// sets that state elsewhere forgets it: the frame's start and end (the
	// present and bloom passes), a depth clear, a read-back, the texture
	// cache's flush (a deleted texture's name is given out again), and a
	// texture upload, which binds on unit 0, the unit active outside draws.
	struct
	{
		bool Valid = false;
		GLuint Program = 0;
		GLuint Samplers[4] = {};
		GLuint Textures[4] = {};
		GLBlendState* Blend = nullptr;
		float BlendConstants[4] = {};
		GLDepthStencilState* DepthStencil = nullptr;
		float DepthBias = 0.0f;
		size_t Node = NoNode; // the node whose constants and clip are set
		GLViewport Viewport = {};
	} DrawState;
	void ForgetDrawState() { DrawState.Valid = false; }
	void ForgetBoundTexture() { DrawState.Textures[0] = ~0u; }

	// The draw code writes into CPU staging arrays and queues its draws, each
	// with its scene node, until something must see them drawn (DrawBatches):
	// the frame's end, a depth clear, the bloom, a read-back, a queued
	// texture about to change, the texture cache's flush, or the arrays
	// full. Then the vertices, the indices and the nodes' constants go up
	// once, each buffer's store made anew with its data (glBufferData: the
	// draws before keep theirs), and the queue is drawn. A scene node comes
	// hundreds of times a frame, one for each mesh; an upload and a draw at
	// each was most of a frame on a handheld's driver (Mali's, PowerVR's).
	// Mapping the buffers instead costs a glMapBufferRange/glUnmapBuffer of
	// their whole unused tails at every flush (GL cannot unmap partially):
	// most of a frame on a driver without glBufferStorage (the GE8300's).
	std::vector<GLSceneVertex> StagingVertices;
	std::vector<uint32_t> StagingIndexes;
	GLSceneVertex* SceneVertices = nullptr;
	size_t GLSceneVertexPos = 0;

	uint32_t* SceneIndexes = nullptr;
	size_t SceneIndexPos = 0;

	struct
	{
		std::shared_ptr<GLVertexShader> PPStep;
		std::shared_ptr<GLInputLayout> PPStepLayout;
		std::shared_ptr<GLBuffer> PPStepVertexBuffer;
		std::shared_ptr<GLFragmentShader> Present[8];
		std::shared_ptr<GLProgram> PresentProgram[8];
		std::shared_ptr<GLBuffer> PresentConstantBuffer;
		std::shared_ptr<GLTexture2D> DitherTexture;
		// The post-process passes' own samplers, as the Vulkan device's: a
		// sampler object on a unit overrides the texture's own state, and the
		// scene's draws leave theirs bound
		std::shared_ptr<GLSampler> PPLinearClamp;
		std::shared_ptr<GLSampler> PPNearestRepeat;
		std::shared_ptr<GLBlendState> BlendState;
		std::shared_ptr<GLDepthStencilState> DepthStencilState;
		std::shared_ptr<GLRasterizerState> RasterizerState;
	} PresentPass;

	struct
	{
		std::shared_ptr<GLFragmentShader> Extract;
		std::shared_ptr<GLFragmentShader> Combine;
		std::shared_ptr<GLFragmentShader> BlurVertical;
		std::shared_ptr<GLFragmentShader> BlurHorizontal;
		std::shared_ptr<GLProgram> ExtractProgram;
		std::shared_ptr<GLProgram> CombineProgram;
		std::shared_ptr<GLProgram> BlurVerticalProgram;
		std::shared_ptr<GLProgram> BlurHorizontalProgram;
		std::shared_ptr<GLBuffer> ConstantBuffer;
		std::shared_ptr<GLBlendState> AdditiveBlendState;
	} BloomPass;

	std::unique_ptr<GLTextureManager> Textures;
	std::unique_ptr<GLUploadManager> Uploads;

	int RefreshRate = 0;

	struct
	{
		int ComplexSurfaces = 0;
		int GouraudPolygons = 0;
		int Tiles = 0;
		int DrawCalls = 0;
		int Uploads = 0;
		int RectUploads = 0;
		int BuffersUsed = 0;
	} Stats;
	FrameDrawStats GetFrameStats() const override;

private:
	struct ComplexSurfaceInfo
	{
		SurfaceFacet* facet;
		GLCachedTexture* tex;
		GLCachedTexture* lightmap;
		GLCachedTexture* macrotex;
		GLCachedTexture* detailtex;
		GLCachedTexture* fogmap;
		vec4* editorcolor;
		// The base's and the macro texture's pan and scale (pan U, pan V,
		// UMult, VMult) from the surface's own texture infos, as the Vulkan
		// device takes them: one texture can be both, panned apart, where its
		// cache entry keeps the last asked for.
		vec4 texPanMult;
		vec4 macroPanMult;
	};
	void DrawComplexSurfaceFaces(const ComplexSurfaceInfo& info);

	void ResizeSceneBuffers(int width, int height, int multisample);
	// ResizeSceneBuffers at the render size and the setting's samples, the
	// render scale lowered while the driver refuses them (bugs.md REN.76)
	void MakeSceneBuffers();
	void ClearTextureCache();

	void CreatePresentPass();
	void CreateBloomPass();
	void CreateScenePass();
	void CreateSceneShaders();
	void ApplyLODBias();
	bool LODBiasChanged = false;
	void ReleaseScenePass();
	void ReleaseBloomPass();
	void ReleasePresentPass();

	void CreateSceneSamplers();
	void ReleaseSceneSamplers();

	void ReleaseSceneBuffers();

	void RunBloomPass();
	void AddBloom(GLFramebuffer* target);
	void BlurStep(GLTexture2D* input, GLFramebuffer* output, bool vertical);
	float ComputeBlurGaussian(float n, float theta);
	void ComputeBlurSamples(int sampleCount, float blurAmount, float* sampleWeights);

	void SetPipeline(ScenePipelineState* pipeline);
	void SetPipeline(uint32_t polyflags, int depthBias = 0);
	void SetDescriptorSet(uint32_t polyflags, GLCachedTexture* tex = nullptr, bool clamp = false);
	void SetDescriptorSet(uint32_t polyflags, const ComplexSurfaceInfo& info);

	void AddDrawBatch();
	void DrawBatches();
	void DrawEntry(const DrawBatchEntry& entry);
	void PushSceneNode(bool clipDistance, bool clipDiscard);

	struct VertexReserveInfo
	{
		GLSceneVertex* vptr;
		uint32_t* iptr;
		uint32_t vpos;
	};

	VertexReserveInfo ReserveVertices(size_t vcount, size_t icount)
	{
		if (!SceneVertices || !SceneIndexes)
			return { nullptr, nullptr, 0 };

		// If buffers are full, flush and wait for room.
		if (GLSceneVertexPos + vcount > (size_t)SceneVertexBufferSize || SceneIndexPos + icount > (size_t)SceneIndexBufferSize)
		{
			// If the request is larger than our buffers we can't draw this.
			if (vcount > (size_t)SceneVertexBufferSize || icount > (size_t)SceneIndexBufferSize)
				return { nullptr, nullptr, 0 };

			DrawBatches();
		}

		return { SceneVertices + GLSceneVertexPos, SceneIndexes + SceneIndexPos, (uint32_t)GLSceneVertexPos };
	}

	void UseVertices(size_t vcount, size_t icount)
	{
		GLSceneVertexPos += vcount;
		SceneIndexPos += icount;
	}

	int GetSettingsMultisample();

	ScenePipelineState* GetPipeline(uint32_t PolyFlags, int depthBias = 0);

	std::shared_ptr<GLBlendState> CreateBlendState(const GLBlendDesc& desc);
	std::shared_ptr<GLRasterizerState> CreateRasterizerState(const GLRasterizerDesc& desc);
	std::shared_ptr<GLDepthStencilState> CreateDepthStencilState(const GLDepthStencilDesc& desc);

	std::shared_ptr<GLBuffer> CreateBuffer(GLenum target, GLenum usage, const void* data, size_t size, const char* debugName);

	std::shared_ptr<GLProgram> CreateProgram(const std::string& programName, std::shared_ptr<GLVertexShader> vertexShader, std::shared_ptr<GLFragmentShader> fragmentShader);
	std::shared_ptr<GLVertexShader> CreateVertexShader(const std::string& shaderName, const std::string& filename, const std::vector<std::string> defines = {});
	std::shared_ptr<GLFragmentShader> CreateFragmentShader(const std::string& shaderName, const std::string& filename, const std::vector<std::string> defines = {});
	void CompileGlsl(GLShader* shader, const std::string& filename, const std::vector<std::string> defines = {}, bool isFragmentShader = false);

	GLPresentPushConstants GetGLPresentPushConstants();

	bool VerticesMapped() const { return SceneVertices && SceneIndexes; }
	void ResetVertices();

	void SetViewport(const GLViewport& viewport);
	void SetClipDistance(bool on);
	void SetBufferData(GLenum target, GLenum usage, GLBuffer* buffer, const void* data, size_t size);
	void SetBlendState(GLBlendState* blendState, const float* BlendConstants = nullptr);
	void SetDepthStencilState(GLDepthStencilState* depthStencilState);
	void SetRasterizerState(GLRasterizerState* rasterizerState);
	void SetUniformBuffers(int start, int count, GLBuffer** buffers);
	void SetTextures(int start, int count, GLTexture** textures);
	void SetSamplers(int start, int count, GLSampler** samplers);

	bool UsePrecache = true;
	vec4 FlashScale = vec4(0.0f);
	vec4 FlashFog = vec4(0.0f);
	SceneNode* CurrentFrame = nullptr;
	float Aspect = 0.0f;
	float RProjZ = 0.0f;
	float RFX2 = 0.0f;
	float RFY2 = 0.0f;
	GLScenePushConstants SceneConstants = {};
	GLViewport SceneViewport = {};

	bool IsLocked = false;
	std::set<std::string> LoggedGLErrors; // LogFrameGLErrors' lines, each said once
	// The scene's samples: the setting and colour format they were found for
	// (ResizeSceneBuffers), the count found, and the most a refused storage
	// or framebuffer left, 0 for none
	int SceneSamplesAsked = 0;
	GLenum SceneSamplesFormat = 0;
	int SceneSamplesFound = 1;
	int SceneSamplesCap = 0;
	bool Exited = false; // set by Exit(); after it no GL work is done
	bool IsGLES = false; // an OpenGL ES context (RenderAPI::GLES): GLSL ES sources, no desktop versions
	// glGetGraphicsResetStatus, or its ARB, KHR or EXT name, where the context
	// is lost on a GPU reset; null where it reports none (bugs.md REN.80)
	GLenum (CODEGEN_FUNCPTR* GetResetStatus)(void) = nullptr;
	bool SamplerAnisotropy = true; // EXT_texture_filter_anisotropic; off where absent
	bool SamplerMirrorClampEdge = true; // GL_MIRROR_CLAMP_TO_EDGE; probed (absent on the GE8300)
	bool ClipDistance = true; // gl_ClipDistance: desktop GL's own; ES's with EXT_clip_cull_distance
	bool ClipDistanceOn = false; // GL_CLIP_DISTANCE0: on for a mirror's frame's draws
	bool ClipDiscard = false; // no clip distances (ES without EXT_clip_cull_distance): a mirror's frame drawn by the clip twins
	bool ClipDiscardOn = false; // a mirror's frame's draws being drawn with ClipDiscard
	bool SceneRGB10A2Failed = false; // a framebuffer with RGB10_A2 came up incomplete: RGBA8 from then on
	bool ActiveHdr = false;

	bool CurrentFullscreen = 0;
	int CurrentSizeX = 0;
	int CurrentSizeY = 0;
	int SwapIntervalVSync = -1; // the UseVSync the swap interval was set for, -1 none yet
};

inline void GLRenderDevice::SetPipeline(ScenePipelineState* pipeline)
{
	if (pipeline != Batch.Pipeline)
	{
		AddDrawBatch();
		Batch.Pipeline = pipeline;
	}
}

inline void GLRenderDevice::SetPipeline(uint32_t PolyFlags, int depthBias)
{
	auto pipeline = GetPipeline(PolyFlags, depthBias);
	if (pipeline != Batch.Pipeline)
	{
		AddDrawBatch();
		Batch.Pipeline = pipeline;
	}
}

inline void GLRenderDevice::SetDescriptorSet(uint32_t PolyFlags, GLCachedTexture* tex, bool clamp)
{
	if (!tex) tex = nulltex;

	uint32_t samplermode = 0;
	if (PolyFlags & PF_NoSmooth) samplermode |= 1;
	if (clamp) samplermode |= 2;

	if (Batch.Tex != tex || Batch.TexSamplerMode != samplermode || Batch.Lightmap != nulltex || Batch.Detailtex != nulltex || Batch.DetailtexSamplerMode != 0 || Batch.Macrotex != nulltex || Batch.MacrotexSamplerMode != 0)
	{
		AddDrawBatch();
		Batch.Tex = tex;
		Batch.Lightmap = nulltex;
		Batch.Detailtex = nulltex;
		Batch.Macrotex = nulltex;
		Batch.TexSamplerMode = samplermode;
		Batch.DetailtexSamplerMode = 0;
		Batch.MacrotexSamplerMode = 0;
	}
}

inline void GLRenderDevice::SetDescriptorSet(uint32_t PolyFlags, const ComplexSurfaceInfo& info)
{
	uint32_t samplermode = 0;
	if (PolyFlags & PF_NoSmooth) samplermode |= 1;

	uint32_t detailsamplermode = 0;
	uint32_t macrosamplermode = 0;

	if (Batch.Tex != info.tex || Batch.TexSamplerMode != samplermode || Batch.Lightmap != info.lightmap || Batch.Detailtex != info.detailtex || Batch.DetailtexSamplerMode != detailsamplermode || Batch.Macrotex != info.macrotex || Batch.MacrotexSamplerMode != macrosamplermode)
	{
		AddDrawBatch();
		Batch.Tex = info.tex;
		Batch.Lightmap = info.lightmap;
		Batch.Detailtex = info.detailtex;
		Batch.Macrotex = info.macrotex;
		Batch.TexSamplerMode = samplermode;
		Batch.DetailtexSamplerMode = detailsamplermode;
		Batch.MacrotexSamplerMode = macrosamplermode;
	}
}

// The errors GL has flagged since it was last asked, each by its name
// ("GL_INVALID_OPERATION"), "" for none: glGetError gives one flag a call.
// Each ask makes a threaded GL driver (Mesa's glthread) finish all it has
// queued before it answers: asked once a frame (Lock, Unlock) and when
// things are made, never per draw or texture upload.
inline std::string TakeGLErrors()
{
	std::string errors;
	for (int i = 0; i < 8; i++) // a lost context may answer without end
	{
		GLenum error = glGetError();
		if (error == GL_NO_ERROR)
			break;
		char name[40];
		switch (error)
		{
		case GL_INVALID_ENUM: snprintf(name, sizeof(name), "GL_INVALID_ENUM"); break;
		case GL_INVALID_VALUE: snprintf(name, sizeof(name), "GL_INVALID_VALUE"); break;
		case GL_INVALID_OPERATION: snprintf(name, sizeof(name), "GL_INVALID_OPERATION"); break;
		case GL_STACK_OVERFLOW: snprintf(name, sizeof(name), "GL_STACK_OVERFLOW"); break;
		case GL_STACK_UNDERFLOW: snprintf(name, sizeof(name), "GL_STACK_UNDERFLOW"); break;
		case GL_OUT_OF_MEMORY: snprintf(name, sizeof(name), "GL_OUT_OF_MEMORY"); break;
		case GL_INVALID_FRAMEBUFFER_OPERATION: snprintf(name, sizeof(name), "GL_INVALID_FRAMEBUFFER_OPERATION"); break;
		case GL_CONTEXT_LOST: snprintf(name, sizeof(name), "GL_CONTEXT_LOST"); break;
		default: snprintf(name, sizeof(name), "0x%04x", (unsigned)error); break;
		}
		if (!errors.empty())
			errors += ", ";
		errors += name;
	}
	return errors;
}

// Where a thing is made: its error the device's, named, which fails the
// device at its start (the engine then draws on the software device) or a
// resize of its scene buffers (Lock)
inline void ThrowIfGLError(const char* msg)
{
	std::string errors = TakeGLErrors();
	if (!errors.empty())
		throw std::runtime_error(std::string(msg) + ": " + errors);
}
