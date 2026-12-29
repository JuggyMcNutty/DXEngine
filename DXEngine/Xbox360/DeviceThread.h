#pragma once

#include "RenderDevice/RenderDevice.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

// The Xbox 360's render device on a thread of its own (docs/ENGINE.md, the
// Xbox 360's device thread): each call recorded on the engine's thread with
// copies of what it was given, and made on the device's thread in the same
// order, so that the device's own work -- its vertices, batches and
// uploads, and the frame's submission to the GPU -- runs beside the
// engine's. The device is made and destroyed on the engine's thread, before
// that thread starts and after it has ended, and called from it alone
// between, as xsdk's GPU layer is to be called from one thread at a time.
//
// The device is given what the engine gave it. The copies are its
// arguments, and what it reads through them -- a texture's texels and
// palette, a texture object's flags -- is what it would have read at the
// call:
// - a texture the device holds no copy of is uploaded whole at the call
//   itself: the engine waits for the device's thread to make it, the
//   device's cache mirrored here by the textures it was given, emptied
//   whenever its cache is;
// - a texture the device holds whose texels changed is read later. The
//   engine writes them before the frame's first draw of the texture and not
//   again within the frame: a light map's place in its page is its own
//   until the map's level goes (LightmapAtlas), a fractal or scripted
//   texture steps once a frame, at its first draw. A page's changed
//   rectangle is sent as whole rows (UploadManager), read here as the
//   engine may be writing a neighbour's map in them: each write is followed
//   by its own upload of its rows, sent in order, so the page ends right,
//   a neighbour's texels showing at most a frame early;
// - every draw of a frame is made before Unlock returns, and the engine
//   collects garbage and loads maps outside the frame alone, so nothing a
//   draw reads is changed or freed under it; Unlock itself, the frame's
//   submission, runs while the next tick does;
// - the scene node the device keeps (EndFlash sets the last one again) and
//   reads at a tile or a 2D line is given as the engine's was at the call.
// A call that answers (ReadPixels, LastFrameSize, GetFrameStats), or whose
// effect the engine sees at once (UpdateTextureRect, Flush, a Lock that
// makes the scene's images again), waits for the device's thread to make
// it and every call before it. A call that throws there is thrown at the
// engine's next call, the calls recorded after it dropped and every call
// from then on, and each Lock after throws: the device draws nothing again.
class DeviceThread : public RenderDevice
{
public:
	explicit DeviceThread(std::unique_ptr<RenderDevice> device);
	~DeviceThread() override;

	void Flush(bool AllowPrecache) override;
	bool Exec(std::string Cmd, OutputDevice& Ar) override;
	void SetLODBias(float bias) override;
	void Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear) override;
	void Unlock(bool Blit) override;
	FrameDrawStats GetFrameStats() const override;
	void DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet) override;
	void DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags) override;
	void DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags) override;
	void DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags) override;
	void Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) override;
	void Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) override;
	void ClearZ() override;
	void ReadPixels(TextureColor* Pixels) override;
	void LastFrameSize(int& width, int& height) const override;
	void EndFlash() override;
	void TakeBloom() override;
	void SetSceneNode(SceneNode* Frame) override;
	void PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags) override;
	bool SupportsTextureFormat(TextureFormat Format) override;
	bool LightPagesAsBytes() const override { return Device->LightPagesAsBytes(); } // its device's, set as it was made
	void UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL) override;
	bool SupportsRenderScale() const override;
	int MaxRenderSize() const override;

	// The engine's settings the device reads, given to it with a Lock, an
	// Unlock and a call waited for, as the engine sets them between frames
	struct Settings
	{
		float Brightness;
		float GammaOffset;
		float GammaOffsetRed;
		float GammaOffsetGreen;
		float GammaOffsetBlue;
		float Contrast;
		float Saturation;
		float ConfiguredLODBias;
		uint8_t HdrScale;
		uint8_t BloomAmount;
		uint8_t AntialiasMode;
		uint8_t GammaMode;
		uint8_t LightMode;
		bool UseVSync;
		bool Hdr;
		bool Bloom;
		bool GammaCorrectScreenshots;
		bool TimeDraws;
	};

	// A chunk of recorded calls, handed to the device's thread whole
	struct Chunk
	{
		std::vector<uint64_t> Words;
		size_t Used = 0;
	};

private:
	// The engine's thread
	uint8_t* Record(uint32_t op, size_t bytes) const;
	uint64_t Kick() const;
	void WaitFor(uint64_t chunks) const;
	void Drain() const;
	void Call(const std::function<void()>& call) const;
	void TakeError() const;
	bool Take(const TextureInfo& info);
	void ForgetTextures();

	// The device's thread
	void Run();
	void Replay(Chunk& chunk);

	std::unique_ptr<RenderDevice> Device;

	mutable std::mutex Mutex;
	mutable std::condition_variable WorkReady;
	mutable std::condition_variable ChunkMade;
	mutable std::deque<Chunk*> Queue;
	mutable std::vector<std::unique_ptr<Chunk>> Chunks;
	mutable std::vector<Chunk*> Free;
	mutable Chunk* Open = nullptr;
	mutable uint64_t Kicked = 0;
	mutable uint64_t Made = 0;
	mutable bool DeviceWaiting = false;
	mutable bool EngineWaiting = false;
	bool Exiting = false;
	mutable std::exception_ptr Error;
	mutable std::atomic<bool> Failed{ false };
	mutable bool Broken = false; // the engine's thread's: the error thrown, each Lock throwing from then on
	std::thread Thread;

	// The device's cache as the textures it was given: their IDs, and the
	// last seen at each of a table's slots, for the draws' common case
	struct IDHash
	{
		size_t operator()(uint64_t id) const noexcept;
	};
	std::unordered_set<uint64_t, IDHash> Given;
	uint64_t GivenSlots[1024] = {};
	bool ForgetAtLock = false;

	// What the device's state reads here: the frame begun, its flash, the
	// scene node last set, the scene's size at the last Lock
	bool Locked = false;
	vec4 LockFlashScale = vec4(0.0f);
	vec4 LockFlashFog = vec4(0.0f);
	SceneNode* LastNode = nullptr;
	int LockWidth = -1;
	int LockHeight = -1;
	int LockAntialias = -1;

	bool FormatSupported[8] = {};

	// The device's thread's: the scene node it was last given, which it
	// keeps, and the one a tile or a 2D line reads the centre of
	SceneNode CurrentNode{};
	SceneNode TileNode{};
};
