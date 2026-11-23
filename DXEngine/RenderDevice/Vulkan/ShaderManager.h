#pragma once

#include <dxgpu/vulkanobjects.h>
#include "Math/mat.h"
#include <map>

class VulkanRenderDevice;

struct SceneVertex
{
#ifdef __XSDK__
	float Flags;    // vulkan4xenon takes no integer vertex formats (RenderPassManager)
#else
	uint32_t Flags;
#endif
	vec3 Position;
	vec2 TexCoord;
	vec2 TexCoord2;
	vec2 TexCoord3;
	vec2 TexCoord4;
	vec4 Color;
	ivec4 TextureBinds;
};

// 80 bytes, within the 128 every Vulkan device grants (160 once, past the
// limit many a mobile driver reports): the near clip plane in the object's
// space, the view matrix it was transformed by folded into it
struct ScenePushConstants
{
	mat4 objectToProjection;
	vec4 nearClip;
};

struct PresentPushConstants
{
	float Contrast;
	float Saturation;
	float Padding; // GammaCorrection kept at 16 bytes
	float HdrScale;
	vec4 GammaCorrection;
};

struct BloomPushConstants
{
	float SampleWeights[8];
};

class ShaderManager
{
public:
	ShaderManager(VulkanRenderDevice* renderer);
	~ShaderManager();

	struct SceneShaders
	{
		std::vector<uint32_t> VertexShader;
		std::vector<uint32_t> FragmentShader;
		std::vector<uint32_t> FragmentShaderAlphaTest;
	};
	// SceneClip: a mirror's frames' on a device without shaderClipDistance,
	// what lies behind its plane discarded; empty on one with it
	SceneShaders Scene, SceneClip;

	struct
	{
		std::vector<uint32_t> VertexShader;
		std::vector<uint32_t> FragmentPresentShader[8];
	} Postprocess;

	struct
	{
		std::vector<uint32_t> Extract;
		std::vector<uint32_t> Combine;
		std::vector<uint32_t> BlurVertical;
		std::vector<uint32_t> BlurHorizontal;
	} Bloom;

	static std::string LoadShaderCode(const std::string& filename, const std::string& defines = {});

#ifdef __XSDK__
	// Xenos's scene fragment shader for a draw's flags, compiled the first
	// time a draw takes them and kept (Scene.frag's SPECIALIZED_FLAGS): key's
	// low 7 bits Scene.frag's flags, bits 8 and 9 the detail's bands; Scene's
	// fragment shaders are key 0's
	const std::vector<uint32_t>& SceneVariant(uint32_t key, bool alphaTest);

private:
	VulkanRenderDevice* Renderer = nullptr;
	std::string SceneDefines;
	std::map<uint32_t, std::vector<uint32_t>> SceneVariants;
#endif
};
