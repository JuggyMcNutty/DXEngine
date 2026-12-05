#pragma once

#include <dxgpu/vulkanobjects.h>
#include "ShaderManager.h"

class VulkanRenderDevice;

struct PipelineState
{
	std::unique_ptr<VulkanPipeline> Pipeline;
	float MinDepth = 0.1f;
	float MaxDepth = 1.0f;
	bool DynamicDepthBias = false; // its depth bias set per draw (vkCmdSetDepthBias)
};

class RenderPassManager
{
public:
	RenderPassManager(VulkanRenderDevice* renderer);
	~RenderPassManager();

	void CreateRenderPass();
	void CreatePipelines();
	void CreateScenePipelines(const ShaderManager::SceneShaders& shaders, PipelineState* pipelines, PipelineState* linePipelines);
	void CreateScenePipeline(int i, const std::vector<uint32_t>& vertShader, const std::vector<uint32_t>& fragShader, const std::vector<uint32_t>& fragShaderAlphaTest, PipelineState& pipeline);

	void CreatePresentRenderPass();
	void CreatePresentPipeline();
	void CreateScreenshotPipeline();

	void CreatePostprocessRenderPass();
	void CreateBloomPipeline();

	PipelineState* GetPipeline(uint32_t polyflags);
#ifdef __XSDK__
	// Xenos's: the pipeline for a draw's flags, key as ShaderManager::SceneVariant's
	PipelineState* GetPipeline(uint32_t polyflags, uint32_t key);
#endif
	PipelineState* GetEndFlashPipeline();
	PipelineState* GetLinePipeline(bool occludeLines) { return &(MirrorClip ? Scene.ClipLinePipeline : Scene.LinePipeline)[occludeLines]; }

	// The frame drawn now a mirror's, its draws the pipelines that discard
	// behind its plane: on a device without shaderClipDistance alone
	void SetMirrorFrame(bool mirror) { MirrorClip = mirror && Scene.ClipPipeline[0].Pipeline; }

	struct
	{
		std::unique_ptr<VulkanPipelineLayout> PipelineLayout;
		std::unique_ptr<VulkanRenderPass> RenderPass;
		std::unique_ptr<VulkanRenderPass> RenderPassContinue;
		PipelineState Pipeline[33];
		PipelineState LinePipeline[2];
		PipelineState ClipPipeline[33];       // ShaderManager's SceneClip's: none with clip distances
		PipelineState ClipLinePipeline[2];
	} Scene;
	bool MirrorClip = false;
#ifdef __XSDK__
	// GetPipeline's variants by key and index, made as draws take them
	std::map<uint32_t, PipelineState> SceneVariants;
#endif
	// The sample count the scene's pass and its pipelines were made for
	VkSampleCountFlagBits RenderPassSamples = (VkSampleCountFlagBits)0;
	VkSampleCountFlagBits PipelineSamples = (VkSampleCountFlagBits)0;

	struct
	{
		std::unique_ptr<VulkanPipelineLayout> PipelineLayout;
		std::unique_ptr<VulkanRenderPass> RenderPass;
		std::unique_ptr<VulkanPipeline> Pipeline[8];
		std::unique_ptr<VulkanPipeline> ScreenshotPipeline[8];
	} Present;

	struct
	{
		std::unique_ptr<VulkanPipelineLayout> PipelineLayout;
		std::unique_ptr<VulkanPipeline> Extract;
		std::unique_ptr<VulkanPipeline> Combine;
		// The first level added into the scene's colour, in its pass and at
		// its samples (TakeBloom): made with the scene's pipelines
		std::unique_ptr<VulkanPipeline> CombineScene;
		std::unique_ptr<VulkanPipeline> Scale;
		std::unique_ptr<VulkanPipeline> BlurVertical;
		std::unique_ptr<VulkanPipeline> BlurHorizontal;
	} Bloom;

	struct
	{
		// The bloom's (SceneTextures::BloomFormat)
		std::unique_ptr<VulkanRenderPass> RenderPass;
		std::unique_ptr<VulkanRenderPass> RenderPassCombine;
		// Into the scene's post-process images (SceneTextures::SceneFormat):
		// the screenshot's present pass
		std::unique_ptr<VulkanRenderPass> SceneRenderPass;
#ifdef __XSDK__
		// The Xbox 360's copy of the scene into the first by a draw
		std::unique_ptr<VulkanPipeline> SceneCopy;
#endif
	} Postprocess;

private:
	void CreateScenePipelineLayout();
	void CreatePresentPipelineLayout();
	void CreateBloomPipelineLayout();

	VulkanRenderDevice* renderer = nullptr;
};
