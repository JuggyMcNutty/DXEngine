
#include "Precomp.h"
#include "BufferManager.h"
#include "VulkanRenderDevice.h"

BufferManager::BufferManager(VulkanRenderDevice* renderer) : renderer(renderer)
{
	CreateSceneVertexBuffer();
	CreateSceneIndexBuffer();
	CreateUploadBuffer();
}

BufferManager::~BufferManager()
{
	if (SceneVertices) { SceneVertexBuffer->Unmap(); SceneVertices = nullptr; }
	if (SceneIndexes) { SceneIndexBuffer->Unmap(); SceneIndexes = nullptr; }
	if (UploadData) { UploadBuffer->Unmap(); UploadData = nullptr; }
}

void BufferManager::CreateSceneVertexBuffer()
{
	size_t size = sizeof(SceneVertex) * SceneVertexBufferSize;

	SceneVertexBuffer = BufferBuilder()
		.Usage(
			VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_UNKNOWN, VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT)
		.MemoryType(
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
		.Size(size)
		.DebugName("SceneVertexBuffer")
		.Create(renderer->Device.get());

	SceneVertices = (SceneVertex*)SceneVertexBuffer->Map(0, size);
}

void BufferManager::CreateSceneIndexBuffer()
{
	size_t size = sizeof(uint32_t) * SceneIndexBufferSize;

	SceneIndexBuffer = BufferBuilder()
		.Usage(
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
			VMA_MEMORY_USAGE_UNKNOWN, VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT)
		.MemoryType(
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
		.Size(size)
		.DebugName("SceneIndexBuffer")
		.Create(renderer->Device.get());

	SceneIndexes = (uint32_t*)SceneIndexBuffer->Map(0, size);
}

void BufferManager::CreateUploadBuffer()
{
#ifdef __XSDK__
	// vulkan4xenon's cached memory, the CPU's own (its type 1), where its
	// write-combined memory, the first type and the one taken before, the
	// CPU reads back at some 40 MB/s, as each copy from it into an image the
	// GPU does not draw reads it: a map's first frame waited 1.4 s on them
	// (vulkan4xenon docs/SUPPORT.md, memory and buffers; bugs.md ENG.64)
	const VkMemoryPropertyFlags preferred = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
#else
	const VkMemoryPropertyFlags preferred = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
#endif
	UploadBuffer = BufferBuilder()
		.Usage(
			VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
			VMA_MEMORY_USAGE_UNKNOWN, VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT)
		.MemoryType(
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
			preferred)
		.Size(UploadBufferSize)
		.DebugName("UploadBuffer")
		.Create(renderer->Device.get());

	UploadData = (uint8_t*)UploadBuffer->Map(0, UploadBufferSize);
}
