#pragma once

#include "ShaderManager.h"
#include "Math/mat.h"
#include "Math/vec.h"

class VulkanRenderDevice;

enum { NumBloomLevels = 4 };

class SceneTextures
{
public:
	// The scene's, its post-process images' and the bloom's: 10-bit UNORM, as
	// the GL device's RGB10_A2, so every blend clamps as D3DDrv's 8-bit frame
	// does, darks banded less than in it; a float buffer kept a modulated
	// blend's 2 x src x dst past 1 for the blends after it
#ifdef __XSDK__
	// The Xbox 360's vulkan4xenon has D24S8 alone for depth, and samples
	// A2B10G10R10 nearest alone: the scene at ten bits all the same, the
	// present reading it by nearest (DescriptorSetManager.cpp), the same
	// pixels at 1:1. At eight bits the present's brightness curve parted the
	// darkest levels into steps, the near-blacks black
	static constexpr VkFormat SceneFormat = VK_FORMAT_A2B10G10R10_UNORM_PACK32;
	static constexpr VkFormat DepthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
	// The bloom's images, which its passes filter, at eight bits there, the
	// scene read into the first by nearest (DescriptorSetManager.cpp)
	static constexpr VkFormat BloomFormat = VK_FORMAT_B8G8R8A8_UNORM;
#else
	static constexpr VkFormat SceneFormat = VK_FORMAT_A2B10G10R10_UNORM_PACK32;
	static constexpr VkFormat DepthFormat = VK_FORMAT_D32_SFLOAT;
	// The bloom's images, which its passes filter
	static constexpr VkFormat BloomFormat = SceneFormat;
#endif

	SceneTextures(VulkanRenderDevice* renderer, int width, int height, int multisample);
	~SceneTextures();

	// Current active multisample setting
	VkSampleCountFlagBits SceneSamples = VK_SAMPLE_COUNT_1_BIT;

	// Scene framebuffer color image
	std::unique_ptr<VulkanImage> ColorBuffer;
	std::unique_ptr<VulkanImageView> ColorBufferView;

	// Scene framebuffer depth buffer
	std::unique_ptr<VulkanImage> DepthBuffer;
	std::unique_ptr<VulkanImageView> DepthBufferView;

	// Post processing image buffers
	std::unique_ptr<VulkanImage> PPImage[2];
	std::unique_ptr<VulkanImageView> PPImageView[2];

	// Size of the scene framebuffer
	int Width = 0;
	int Height = 0;
	int Multisample = 0;

	// Bloom post processing buffers
	struct
	{
		std::unique_ptr<VulkanImage> VTexture;
		std::unique_ptr<VulkanImageView> VTextureView;
		std::unique_ptr<VulkanImage> HTexture;
		std::unique_ptr<VulkanImageView> HTextureView;
		int Width = 0;
		int Height = 0;
	} BloomBlurLevels[NumBloomLevels];

private:
	static VkSampleCountFlagBits GetBestSampleCount(VulkanDevice* device, int multisample);
};
