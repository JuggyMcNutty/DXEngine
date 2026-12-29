#pragma once

#include "RenderDevice/RenderDevice.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "CommandBufferManager.h"
#include "BufferManager.h"
#include "DescriptorSetManager.h"
#include "FramebufferManager.h"
#include "RenderPassManager.h"
#include "SamplerManager.h"
#include "ShaderManager.h"
#include "TextureManager.h"
#include "UploadManager.h"
#include "Math/vec.h"
#include "Math/mat.h"

class CachedTexture;

class VulkanRenderDevice : public RenderDevice
{
public:
	VulkanRenderDevice(Widget* viewport);
	~VulkanRenderDevice();

	void Flush(bool AllowPrecache) override;
	void Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear) override;
	void SetLODBias(float bias) override;
	bool LODBiasChanged = false;
	void Unlock(bool Blit) override;
	void DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet) override;
	void DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags) override;
	void DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags) override;
	void DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags) override;
	void Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 OrigP, vec3 OrigQ) override;
	void Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) override;
	void ClearZ() override;
	void ReadPixels(TextureColor* Pixels) override;
	void LastFrameSize(int& width, int& height) const override;
	void EndFlash() override;
	void TakeBloom() override;
	void SetSceneNode(SceneNode* Frame) override;
	void PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags) override;

	bool SupportsTextureFormat(TextureFormat Format) override;
	// Where the GPU filters no floats (PowerVR's, the Air X's Adreno, the
	// Xbox 360's), whose floats would be made bytes at each upload
	bool LightPagesAsBytes() const override { return !FiltersFloats; }
#ifdef __XSDK__
	// The Xbox 360's present reads its ten-bit scene by nearest
	// (SceneTextures.h): no render scale to choose, the scene drawn at the
	// window's size, but where its images are refused for memory, lowered
	// then (Lock) and stretched by nearest, coarse rather than the game's end
	bool SupportsRenderScale() const override { return false; }
#else
	bool SupportsRenderScale() const override { return true; }
#endif
	int MaxRenderSize() const override;
	void UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL) override;

	std::shared_ptr<VulkanDevice> Device;

	// False on GPUs without descriptor indexing. The renderer then binds one
	// descriptor set per texture combination instead of indexing a texture array.
	bool SupportsBindless = false;
	bool FiltersFloats = false; // RGBA32F sampled and filtered, as TextureUploader::GetUploader asks it

	std::unique_ptr<CommandBufferManager> Commands;

	std::unique_ptr<SamplerManager> Samplers;
	std::unique_ptr<TextureManager> Textures;
	std::unique_ptr<BufferManager> Buffers;
	std::unique_ptr<ShaderManager> Shaders;
	std::unique_ptr<UploadManager> Uploads;

	std::unique_ptr<DescriptorSetManager> DescriptorSets;
	std::unique_ptr<RenderPassManager> RenderPasses;
	std::unique_ptr<FramebufferManager> Framebuffers;

	int VkDeviceIndex = 0;

	// The most samples the scene's images take, once the GPU could not make
	// them with more (SceneTextures); 0 for the setting's
	int SceneSamplesCap = 0;

	void RunBloomPass();
	void BloomStep(VulkanCommandBuffer* cmdbuffer, VulkanPipeline* pipeline, VulkanDescriptorSet* input, VulkanFramebuffer* output, int width, int height, const BloomPushConstants &pushconstants);
	static float ComputeBlurGaussian(float n, float theta);
	static void ComputeBlurSamples(int sampleCount, float blurAmount, float* sampleWeights);

	void DrawPresentTexture(int width, int height);
	PresentPushConstants GetPresentPushConstants();

	struct
	{
		int ComplexSurfaces = 0;
		int GouraudPolygons = 0;
		int Tiles = 0;
		int DrawCalls = 0;
		int Uploads = 0;
		int RectUploads = 0;
	} Stats;
	FrameDrawStats GetFrameStats() const override;

	int GetSettingsMultisample()
	{
		switch (AntialiasMode)
		{
		default:
		case 0: return 0;
		case 1: return 2;
		case 2: return 4;
		}
	}

private:
	void ClearTextureCache();
	// The scene's images, render passes, pipelines and framebuffers at the
	// render size and the multisampling set
	void CreateSceneTargets();
	void BlitSceneToPostprocess();

	struct VertexReserveInfo
	{
		SceneVertex* vptr;
		uint32_t* iptr;
		uint32_t vpos;
	};

	void WriteGouraudVertices(SceneVertex* vertex, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags, int flags, float UMult, float VMult, ivec4 textureBinds);

	VertexReserveInfo ReserveVertices(size_t vcount, size_t icount)
	{
		// The frame in flight drawn first: this frame's vertices go where
		// its went (Submit)
		if (Commands->IsFramePending())
			Commands->WaitForFrame();

		// If buffers are full, flush and wait for room.
		if (SceneVertexPos + vcount > (size_t)BufferManager::SceneVertexBufferSize || SceneIndexPos + icount > (size_t)BufferManager::SceneIndexBufferSize)
		{
			// If the request is larger than our buffers we can't draw this.
			if (vcount > (size_t)BufferManager::SceneVertexBufferSize || icount > (size_t)BufferManager::SceneIndexBufferSize)
				return { nullptr, nullptr, 0 };

			FlushDrawBatchAndWait();
		}

		return { Buffers->SceneVertices + SceneVertexPos, Buffers->SceneIndexes + SceneIndexPos, (uint32_t)SceneVertexPos };
	}

	void FlushDrawBatchAndWait();

	void UseVertices(size_t vcount, size_t icount)
	{
		SceneVertexPos += vcount;
		SceneIndexPos += icount;
	}

	VkViewport viewportdesc = {};

	bool UsePrecache = true;
	vec4 FlashScale;
	vec4 FlashFog;
	SceneNode* CurrentFrame = nullptr;
	float Aspect = 0.0f;
	float RProjZ = 0.0f;
	float RFX2 = 0.0f;
	float RFY2 = 0.0f;

	bool IsLocked = false;

	void SetPipeline(PipelineState* pipeline, int depthBias = 0);
	void SetTextureSet(VulkanDescriptorSet* descriptorSet);
	VulkanDescriptorSet* GetTextureSet(uint32_t PolyFlags, CachedTexture* tex, CachedTexture* lightmap, CachedTexture* macrotex, CachedTexture* detailtex, bool clamp);
	ivec4 GetTextureIndexes(uint32_t PolyFlags, CachedTexture* tex, bool clamp = false);
	ivec4 GetTextureIndexes(uint32_t PolyFlags, CachedTexture* tex, CachedTexture* lightmap, CachedTexture* macrotex, CachedTexture* detailtex);
	void DrawBatch(VulkanCommandBuffer* cmdbuffer);
	void SubmitAndWait(bool present, int presentWidth, int presentHeight);
	void Submit(bool present, int presentWidth, int presentHeight, bool wait);

	struct
	{
		size_t SceneIndexStart = 0;
		PipelineState* Pipeline = nullptr;
		int DepthBias = 0; // a mover's surfaces' step (SurfaceInfo::DepthBias)
		VulkanDescriptorSet* DescriptorSet = nullptr;
		float BlendConstants[4] = {};
	} Batch;

	// The depth bias the draw commands have set: a mover's step, 1 toward
	// the viewer or -1 away; 0 none; DepthBiasUnknown none since a new
	// command buffer or a pipeline that fixes its own, which Vulkan forgets
	// it for.
	static constexpr int DepthBiasUnknown = 2;
	int DepthBiasSet = DepthBiasUnknown;

	ScenePushConstants pushconstants = {};

	size_t SceneVertexPos = 0;
	size_t SceneIndexPos = 0;
};

inline void VulkanRenderDevice::SetPipeline(PipelineState* pipeline, int depthBias)
{
	if (pipeline != Batch.Pipeline || depthBias != Batch.DepthBias)
	{
		DrawBatch(Commands->GetDrawCommands());
		Batch.Pipeline = pipeline;
		Batch.DepthBias = depthBias;
	}
}

inline void VulkanRenderDevice::SetTextureSet(VulkanDescriptorSet* descriptorSet)
{
	if (descriptorSet != Batch.DescriptorSet)
	{
		DrawBatch(Commands->GetDrawCommands());
		Batch.DescriptorSet = descriptorSet;
	}
}

inline VulkanDescriptorSet* VulkanRenderDevice::GetTextureSet(uint32_t PolyFlags, CachedTexture* tex, CachedTexture* lightmap, CachedTexture* macrotex, CachedTexture* detailtex, bool clamp)
{
	if (DescriptorSets->IsTextureSetCacheFull())
	{
		// Dropping the cache frees sets the pending commands still reference, so drain first.
		FlushDrawBatchAndWait();
		DescriptorSets->ClearCache();
		Batch.DescriptorSet = nullptr;
	}
	return DescriptorSets->GetTextureSet(PolyFlags, tex, lightmap, macrotex, detailtex, clamp);
}

inline ivec4 VulkanRenderDevice::GetTextureIndexes(uint32_t PolyFlags, CachedTexture* tex, bool clamp)
{
	if (!SupportsBindless)
	{
		SetTextureSet(GetTextureSet(PolyFlags, tex, nullptr, nullptr, nullptr, clamp));
		return ivec4(0);
	}

	// A full array cleared as a surface's four textures clear it: a tile or a
	// mesh's texture took slot 0, the white null texture, until a surface
	// came (a menu's frames never)
	if (DescriptorSets->IsTextureArrayFull())
	{
		FlushDrawBatchAndWait();
		DescriptorSets->ClearCache();
		Textures->ClearAllBindlessIndexes();
	}

	Batch.DescriptorSet = DescriptorSets->GetBindlessSet();
	return ivec4(DescriptorSets->GetTextureArrayIndex(PolyFlags, tex, clamp), 0, 0, 0);
}

inline ivec4 VulkanRenderDevice::GetTextureIndexes(uint32_t PolyFlags, CachedTexture* tex, CachedTexture* lightmap, CachedTexture* macrotex, CachedTexture* detailtex)
{
	if (!SupportsBindless)
	{
		SetTextureSet(GetTextureSet(PolyFlags, tex, lightmap, macrotex, detailtex, false));
		return ivec4(0);
	}

	if (DescriptorSets->IsTextureArrayFull())
	{
		FlushDrawBatchAndWait();
		DescriptorSets->ClearCache();
		Textures->ClearAllBindlessIndexes();
	}

	Batch.DescriptorSet = DescriptorSets->GetBindlessSet();

	ivec4 textureBinds;
	textureBinds.x = DescriptorSets->GetTextureArrayIndex(PolyFlags, tex);
	textureBinds.y = DescriptorSets->GetTextureArrayIndex(0, macrotex);
	textureBinds.z = DescriptorSets->GetTextureArrayIndex(0, detailtex);
	textureBinds.w = DescriptorSets->GetTextureArrayIndex(0, lightmap);
	return textureBinds;
}
