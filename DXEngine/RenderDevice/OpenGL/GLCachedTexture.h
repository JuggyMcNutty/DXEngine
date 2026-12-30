#pragma once

#include "RenderDevice/RenderDevice.h"

#include "GLHandles.h"

class GLCachedTexture
{
public:
	// STAT HARDWARE's: its format, bytes and the frame it was last set in
	TextureCacheStats::Entry Stat;
	std::shared_ptr<GLTexture2D> Texture;
	int RealtimeChangeCount = 0;
	// Colour 0 cleared in it, as the draw that made it was masked
	bool Masked = false;
	// The device's queue of draws it was last in (GLRenderDevice::QueueSerial):
	// while that queue waits, a change of its image draws the queue first
	uint64_t QueuedIn = 0;

	// As a light map: the device's frame its image was last drawn in, 0 for
	// never, and whether it was since it last changed in part
	uint64_t DrawnFrame = 0;
	bool Drawn = false;
	// More images of it, for one that changes in part while the GPU still
	// draws with it (GLUploadManager::TakeIdleImage): each with the frame it
	// was last drawn in and the parts changed since it was last the image drawn
	struct Rect
	{
		int X = 0, Y = 0, Width = 0, Height = 0;
	};
	struct SpareImage
	{
		std::shared_ptr<GLTexture2D> Texture;
		uint64_t DrawnFrame = 0;
		Array<Rect> Missed;
	};
	Array<SpareImage> Spares;

	float UScale = 0.0f;
	float VScale = 0.0f;
	float PanX = 0.0f;
	float PanY = 0.0f;
	float UMult = 0.0f;
	float VMult = 0.0f;
};
