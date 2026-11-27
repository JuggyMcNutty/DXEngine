#include "volk/volk.h"
#ifdef __XSDK__
// The Xbox 360's GPU memory is the title's own 480 MB, vulkan4xenon's heap
// given as 256 MB, which VMA counts small and takes in blocks of an eighth
// of it, 32 MB, where the device's textures need a few MB at a time: on
// Liberty Island's tour a new block took 32 MB at once with 45 MB of the
// title's free, 13 MB left (bugs.md ENG.62). No heap counted small, so the
// allocator's preferred block, 8 MB there (VulkanDevice::CreateAllocator),
// is each block's; a texture larger than a block has its own, as VMA makes
// one
#define VMA_SMALL_HEAP_MAX_SIZE 0
#endif
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 1

#define VMA_NULLABLE
#define VMA_NOT_NULL

#include "vk_mem_alloc/vk_mem_alloc.h"
