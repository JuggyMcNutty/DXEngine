#pragma once

#include "ShaderManager.h"

class VulkanRenderDevice;
struct SceneVertex;

class BufferManager
{
public:
	BufferManager(VulkanRenderDevice* renderer);
	~BufferManager();

	std::unique_ptr<VulkanBuffer> SceneVertexBuffer;
	std::unique_ptr<VulkanBuffer> SceneIndexBuffer;
	std::unique_ptr<VulkanBuffer> UploadBuffer;

	SceneVertex* SceneVertices = nullptr;
	uint32_t* SceneIndexes = nullptr;
	uint8_t* UploadData = nullptr;

#ifdef __XSDK__
	// The Xbox 360's 480 MB holds its GPU's memory too: 30 MiB where the
	// desktop's take 148, a frame of more vertices drawn and waited on, a
	// texture larger than the staging buffer sent in bands of rows
	static const int SceneVertexBufferSize = 256 * 1024;
	static const int SceneIndexBufferSize = 512 * 1024;

	static const int UploadBufferSize = 8 * 1024 * 1024;
#else
	static const int SceneVertexBufferSize = 1 * 1024 * 1024;
	static const int SceneIndexBufferSize = 1 * 1024 * 1024;

	static const int UploadBufferSize = 64 * 1024 * 1024;
#endif

private:
	void CreateSceneVertexBuffer();
	void CreateSceneIndexBuffer();
	void CreateUploadBuffer();

	VulkanRenderDevice* renderer = nullptr;
};
