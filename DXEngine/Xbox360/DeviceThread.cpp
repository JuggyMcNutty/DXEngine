#include "Precomp.h"
#include "DeviceThread.h"
#include <algorithm>
#include <cstring>
#include <new>
#if defined(__XSDK__)
#include <xsdk/thread.h>
#endif

namespace
{
	enum Op : uint32_t
	{
		OpFlush, OpLODBias, OpLock, OpUnlock, OpSurface, OpPolygon, OpTriangles, OpTile,
		OpLine3D, OpLine2D, OpClearZ, OpEndFlash, OpBloom, OpSceneNode, OpPrecache, OpCall
	};

	// A recorded call: its operation and its bytes, this header's with them,
	// a multiple of 8 so that the next begins aligned
	struct Header
	{
		uint32_t Op;
		uint32_t Bytes;
	};

	struct LockCmd
	{
		DeviceThread::Settings Settings;
		vec4 FlashScale;
		vec4 FlashFog;
		vec4 ScreenClear;
	};

	struct UnlockCmd
	{
		DeviceThread::Settings Settings;
		bool Blit;
	};

	// The surface's textures' copies follow it, then its corners; a texture
	// given twice is one copy, as it is one texture to the device
	struct alignas(8) SurfaceCmd
	{
		uint32_t PolyFlags;
		int32_t DepthBias;
		uint32_t VertexCount;
		uint8_t Copies;
		uint8_t Slot[5]; // texture, light map, macro texture, detail texture, fog map: its copy, 255 none
		Coords MapCoords;
	};

	// The vertices follow: a polygon's points or the triangles' corners
	struct PolygonCmd
	{
		TextureInfo Info;
		uint32_t PolyFlags;
		int32_t Count;
	};

	struct TileCmd
	{
		TextureInfo Info;
		float X, Y, XL, YL, U, V, UL, VL, Z;
		vec4 Color;
		vec4 Fog;
		uint32_t PolyFlags;
		float FX2, FY2;
	};

	struct LineCmd
	{
		vec4 Color;
		uint32_t LineFlags;
		vec3 P1, P2;
		float FX2, FY2;
	};

	struct EndFlashCmd
	{
		uint32_t HasNode;
		SceneNode Node;
	};

	struct PrecacheCmd
	{
		TextureInfo Info;
		uint32_t PolyFlags;
	};

	struct CallCmd
	{
		DeviceThread::Settings Settings;
		const std::function<void()>* Call;
	};

	// A chunk's room, and how many may wait for the device's thread before
	// the engine waits for one of them: 2 MB of calls
	constexpr size_t ChunkBytes = 32 * 1024;
	constexpr size_t MostQueued = 64;

	// The hardware thread the device's thread runs on: the second core's
	// first, the engine's core's other thread left to it, and a priority
	// over the scene's worker there (RenderSubsystem::SceneWorkers), whose
	// phases it would otherwise share in turns; it sleeps when it has
	// nothing to make
	constexpr uint32_t DeviceHardwareThread = 2;
	constexpr int32_t DevicePriority = 1;

	const TextureFormat Formats[8] = { TextureFormat::P8, TextureFormat::BGRA8_LM, TextureFormat::R5G6B5, TextureFormat::BC1,
		TextureFormat::RGB8, TextureFormat::BGRA8, TextureFormat::RGBA32_F, TextureFormat::Unknown };

	int FormatIndex(TextureFormat format)
	{
		for (int i = 0; i < 8; i++)
		{
			if (Formats[i] == format)
				return i;
		}
		return -1;
	}

	// A cache ID mixed of both its halves: its top byte is the mip level
	// it starts at, its low bits an address (RenderSubsystem::GetTextureInfo)
	uint32_t MixID(uint64_t id)
	{
		uint32_t h = (uint32_t)id ^ ((uint32_t)(id >> 32) * 0x85ebca6bu);
		h ^= h >> 15;
		h *= 0x2c1b3c6du;
		h ^= h >> 12;
		return h;
	}

	DeviceThread::Settings SettingsOf(const RenderDevice& device)
	{
		DeviceThread::Settings s;
		s.Brightness = device.Brightness;
		s.GammaOffset = device.GammaOffset;
		s.GammaOffsetRed = device.GammaOffsetRed;
		s.GammaOffsetGreen = device.GammaOffsetGreen;
		s.GammaOffsetBlue = device.GammaOffsetBlue;
		s.Contrast = device.Contrast;
		s.Saturation = device.Saturation;
		s.ConfiguredLODBias = device.ConfiguredLODBias;
		s.HdrScale = device.HdrScale;
		s.BloomAmount = device.BloomAmount;
		s.AntialiasMode = device.AntialiasMode;
		s.GammaMode = device.GammaMode;
		s.LightMode = device.LightMode;
		s.UseVSync = device.UseVSync;
		s.Hdr = device.Hdr;
		s.Bloom = device.Bloom;
		s.GammaCorrectScreenshots = device.GammaCorrectScreenshots;
		s.TimeDraws = device.TimeDraws;
		return s;
	}

	void GiveSettings(RenderDevice& device, const DeviceThread::Settings& s)
	{
		device.Brightness = s.Brightness;
		device.GammaOffset = s.GammaOffset;
		device.GammaOffsetRed = s.GammaOffsetRed;
		device.GammaOffsetGreen = s.GammaOffsetGreen;
		device.GammaOffsetBlue = s.GammaOffsetBlue;
		device.Contrast = s.Contrast;
		device.Saturation = s.Saturation;
		device.ConfiguredLODBias = s.ConfiguredLODBias;
		device.HdrScale = s.HdrScale;
		device.BloomAmount = s.BloomAmount;
		device.AntialiasMode = s.AntialiasMode;
		device.GammaMode = s.GammaMode;
		device.LightMode = s.LightMode;
		device.UseVSync = s.UseVSync;
		device.Hdr = s.Hdr;
		device.Bloom = s.Bloom;
		device.GammaCorrectScreenshots = s.GammaCorrectScreenshots;
		device.TimeDraws = s.TimeDraws;
	}

	// The fog map as the device takes it: only one with texels is given to
	// its cache (VulkanRenderDevice::DrawComplexSurface)
	bool FogMapTaken(const TextureInfo& info)
	{
		return info.NumMips > 0 && !info.Mips[0].Data.empty();
	}
}

size_t DeviceThread::IDHash::operator()(uint64_t id) const noexcept
{
	return MixID(id);
}

DeviceThread::DeviceThread(std::unique_ptr<RenderDevice> device) : Device(std::move(device))
{
	// The engine's view of the device: the settings, the bias and the render
	// scale it took at its start
	Viewport = Device->Viewport;
	GiveSettings(*this, SettingsOf(*Device));
	LODBias = Device->LODBias;
	PrecacheOnFlip = Device->PrecacheOnFlip;
	UseDebugLayer = Device->UseDebugLayer;
	CPUDriver = Device->CPUDriver;
	TakeRenderScale(*Device);
	for (int i = 0; i < 8; i++)
		FormatSupported[i] = Device->SupportsTextureFormat(Formats[i]);
	Thread = std::thread([this]() { Run(); });
}

// The calls not yet made dropped, not made: every call that must be made
// was waited for (Unlock, Flush, Call), so what is left is a frame's draws
// an exception cut short between its Lock and its Unlock, whose textures
// may be gone by now. The chunk the device's thread is making it finishes.
DeviceThread::~DeviceThread()
{
	{
		std::lock_guard<std::mutex> lock(Mutex);
		if (Open)
		{
			Open->Used = 0;
			Free.push_back(Open);
			Open = nullptr;
		}
		for (Chunk* chunk : Queue)
		{
			chunk->Used = 0;
			Free.push_back(chunk);
		}
		Queue.clear();
		Exiting = true;
	}
	WorkReady.notify_all();
	if (Thread.joinable())
		Thread.join();
	Device.reset();
}

////////////////////////////////////////////////////////////////////////////
// The engine's thread

// Room for a call of that many bytes in the open chunk, which is handed
// over first if it has none, a chunk the call's size made for one larger
// than a chunk
uint8_t* DeviceThread::Record(uint32_t op, size_t bytes) const
{
	size_t size = (sizeof(Header) + bytes + 7) & ~(size_t)7;
	if (Open && Open->Used + size > Open->Words.size() * sizeof(uint64_t))
		Kick();
	if (!Open)
	{
		std::unique_lock<std::mutex> lock(Mutex);
		while (Free.empty() && Queue.size() >= MostQueued)
		{
			EngineWaiting = true;
			ChunkMade.wait(lock);
			EngineWaiting = false;
		}
		if (!Free.empty())
		{
			Open = Free.back();
			Free.pop_back();
		}
		else
		{
			Chunks.push_back(std::make_unique<Chunk>());
			Open = Chunks.back().get();
		}
	}
	if (Open->Words.size() * sizeof(uint64_t) < size)
		Open->Words.resize((std::max(ChunkBytes, size) + 7) / 8);
	Header* header = (Header*)((uint8_t*)Open->Words.data() + Open->Used);
	header->Op = op;
	header->Bytes = (uint32_t)size;
	Open->Used += size;
	return (uint8_t*)(header + 1);
}

// The open chunk handed to the device's thread: how many have been
uint64_t DeviceThread::Kick() const
{
	bool wake = false;
	uint64_t kicked;
	{
		std::lock_guard<std::mutex> lock(Mutex);
		if (Open && Open->Used > 0)
		{
			Queue.push_back(Open);
			Open = nullptr;
			Kicked++;
			wake = DeviceWaiting;
		}
		kicked = Kicked;
	}
	if (wake)
		WorkReady.notify_one();
	return kicked;
}

// Until the device's thread has made that many chunks
void DeviceThread::WaitFor(uint64_t chunks) const
{
	std::unique_lock<std::mutex> lock(Mutex);
	while (Made < chunks)
	{
		EngineWaiting = true;
		ChunkMade.wait(lock);
		EngineWaiting = false;
	}
}

// Every call recorded made
void DeviceThread::Drain() const
{
	WaitFor(Kick());
}

// Made on the device's thread with the engine's settings, and waited for
void DeviceThread::Call(const std::function<void()>& call) const
{
	TakeError();
	CallCmd* cmd = new (Record(OpCall, sizeof(CallCmd))) CallCmd;
	cmd->Settings = SettingsOf(*this);
	cmd->Call = &call;
	Drain();
	TakeError();
}

// A call's throw on the device's thread thrown here, once, the calls
// recorded after it dropped, and every call from then on: the calls dropped
// left the device short of what the engine's side holds of it -- the frame
// begun or ended, the textures given, the scene node --, so it makes nothing
// again, and each Lock after throws, as a device lost does
// (VulkanRenderDevice::Lock): an error a native's call caught on the way
// ends the game at the next frame
void DeviceThread::TakeError() const
{
	if (Broken || !Failed.load(std::memory_order_acquire))
		return;
	WaitFor(Kick());
	Broken = true;
	std::exception_ptr error;
	{
		std::lock_guard<std::mutex> lock(Mutex);
		error = Error;
	}
	if (error)
		std::rethrow_exception(error);
}

// The texture given to the device's cache: true where it is new there, to
// be uploaded whole at the call
bool DeviceThread::Take(const TextureInfo& info)
{
	uint64_t id = info.CacheID;
	uint64_t& slot = GivenSlots[MixID(id) & 1023];
	if (slot == id && id != 0)
		return false;
	bool added = Given.insert(id).second;
	slot = id;
	return added;
}

// The device's cache emptied
void DeviceThread::ForgetTextures()
{
	Given.clear();
	memset(GivenSlots, 0, sizeof(GivenSlots));
}

void DeviceThread::Flush(bool AllowPrecache)
{
	TakeError();
	*(bool*)Record(OpFlush, sizeof(bool)) = AllowPrecache;
	ForgetTextures();
	// What the engine frees next (a map's light maps at its load) read by
	// nothing waiting
	Drain();
	TakeError();
}

bool DeviceThread::Exec(std::string Cmd, OutputDevice& Ar)
{
	bool result = false;
	Call([&]() { result = Device->Exec(Cmd, Ar); });
	return result;
}

void DeviceThread::SetLODBias(float bias)
{
	TakeError();
	*(float*)Record(OpLODBias, sizeof(float)) = bias;
	LODBias = bias;
	// A new bias empties the device's cache at its next Lock
	ForgetTextures();
	ForgetAtLock = true;
}

void DeviceThread::Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear)
{
	TakeError();
	if (Broken)
		throw std::runtime_error("the render device's thread failed: it draws nothing again");
	if (ForgetAtLock)
	{
		ForgetTextures();
		ForgetAtLock = false;
	}
	LockCmd* cmd = new (Record(OpLock, sizeof(LockCmd))) LockCmd;
	cmd->Settings = SettingsOf(*this);
	cmd->FlashScale = FlashScale;
	cmd->FlashFog = FlashFog;
	cmd->ScreenClear = ScreenClear;
	Locked = true;
	LockFlashScale = FlashScale;
	LockFlashFog = FlashFog;

	// The scene's images made again at another size, or with another
	// antialiasing, waited for: the engine asks the size the device took,
	// a lower render scale where the GPU refused the images
	if (GetRenderWidth() != LockWidth || GetRenderHeight() != LockHeight || AntialiasMode != LockAntialias)
	{
		Drain();
		TakeError();
		TakeRenderScale(*Device);
		LockWidth = GetRenderWidth();
		LockHeight = GetRenderHeight();
		LockAntialias = AntialiasMode;
	}
	else
	{
		Kick();
	}
}

void DeviceThread::Unlock(bool Blit)
{
	TakeError();
	uint64_t drawn = Kick();
	UnlockCmd* cmd = new (Record(OpUnlock, sizeof(UnlockCmd))) UnlockCmd;
	cmd->Settings = SettingsOf(*this);
	cmd->Blit = Blit;
	Kick();
	Locked = false;
	// The frame's draws made before the engine goes on, its tick free to
	// change or free what they read; the submission runs beside it
	WaitFor(drawn);
	TakeError();
}

RenderDevice::FrameDrawStats DeviceThread::GetFrameStats() const
{
	FrameDrawStats stats;
	Call([&]() { stats = Device->GetFrameStats(); });
	return stats;
}

void DeviceThread::DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet)
{
	TakeError();
	TextureInfo* textures[5] = { Surface.Texture, Surface.LightMap, Surface.MacroTexture, Surface.DetailTexture, Surface.FogMap };
	uint8_t slots[5];
	int copies = 0;
	for (int i = 0; i < 5; i++)
	{
		slots[i] = 255;
		if (!textures[i])
			continue;
		for (int j = 0; j < i; j++)
		{
			if (textures[j] == textures[i])
				slots[i] = slots[j];
		}
		if (slots[i] == 255)
			slots[i] = (uint8_t)copies++;
	}

	uint32_t count = Facet.VertexCount;
	SurfaceCmd* cmd = new (Record(OpSurface, sizeof(SurfaceCmd) + copies * sizeof(TextureInfo) + (size_t)count * sizeof(vec3))) SurfaceCmd;
	cmd->PolyFlags = Surface.PolyFlags;
	cmd->DepthBias = Surface.DepthBias;
	cmd->VertexCount = count;
	cmd->Copies = (uint8_t)copies;
	memcpy(cmd->Slot, slots, sizeof(slots));
	cmd->MapCoords = Facet.MapCoords;
	TextureInfo* infos = (TextureInfo*)(cmd + 1);
	int copied = 0;
	for (int i = 0; i < 5; i++)
	{
		if (textures[i] && slots[i] == copied)
		{
			new (&infos[copied]) TextureInfo(*textures[i]);
			copied++;
		}
	}
	if (count > 0)
		memcpy((void*)(infos + copies), Facet.Vertices, (size_t)count * sizeof(vec3));

	// What the device's texture cache does to the engine's: each texture it
	// is given has its change taken and is held from then on
	bool whole = false;
	for (int i = 0; i < 5; i++)
	{
		TextureInfo* info = textures[i];
		if (!info || (i == 4 && !FogMapTaken(*info)))
			continue;
		info->bRealtimeChanged = false;
		whole |= Take(*info);
	}
	if (whole)
	{
		Drain();
		TakeError();
	}
}

void DeviceThread::DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags)
{
	TakeError();
	// The device reads no point, nor takes the texture, of fewer than three
	int count = NumPts >= 3 ? NumPts : 0;
	PolygonCmd* cmd = new (Record(OpPolygon, sizeof(PolygonCmd) + (size_t)count * sizeof(GouraudVertex))) PolygonCmd{ Info, PolyFlags, NumPts };
	if (count > 0)
		memcpy((void*)(cmd + 1), Pts, (size_t)count * sizeof(GouraudVertex));
	if (count > 0)
	{
		Info.bRealtimeChanged = false;
		if (Take(Info))
		{
			Drain();
			TakeError();
		}
	}
}

void DeviceThread::DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags)
{
	TakeError();
	int count = NumTris > 0 ? NumTris * 3 : 0;
	PolygonCmd* cmd = new (Record(OpTriangles, sizeof(PolygonCmd) + (size_t)count * sizeof(GouraudVertex))) PolygonCmd{ Info, PolyFlags, NumTris };
	if (count > 0)
		memcpy((void*)(cmd + 1), Pts, (size_t)count * sizeof(GouraudVertex));
	if (count > 0)
	{
		Info.bRealtimeChanged = false;
		if (Take(Info))
		{
			Drain();
			TakeError();
		}
	}
}

void DeviceThread::DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags)
{
	TakeError();
	new (Record(OpTile, sizeof(TileCmd))) TileCmd{ Info, X, Y, XL, YL, U, V, UL, VL, Z, Color, Fog, PolyFlags, Frame->FX2, Frame->FY2 };
	Info.bRealtimeChanged = false;
	if (Take(Info))
	{
		Drain();
		TakeError();
	}
}

void DeviceThread::Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2)
{
	TakeError();
	new (Record(OpLine3D, sizeof(LineCmd))) LineCmd{ Color, LineFlags, P1, P2, 0.0f, 0.0f };
}

void DeviceThread::Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2)
{
	TakeError();
	new (Record(OpLine2D, sizeof(LineCmd))) LineCmd{ Color, LineFlags, P1, P2, Frame->FX2, Frame->FY2 };
}

void DeviceThread::ClearZ()
{
	TakeError();
	Record(OpClearZ, 0);
}

void DeviceThread::ReadPixels(TextureColor* Pixels)
{
	Call([&]() { Device->ReadPixels(Pixels); });
}

void DeviceThread::LastFrameSize(int& width, int& height) const
{
	Call([&]() { Device->LastFrameSize(width, height); });
}

void DeviceThread::EndFlash()
{
	TakeError();
	// A flash drawn sets the last scene node again, as the engine's is now
	EndFlashCmd* cmd = new (Record(OpEndFlash, sizeof(EndFlashCmd))) EndFlashCmd;
	cmd->HasNode = Locked && LastNode && (LockFlashScale != vec4(0.5f, 0.5f, 0.5f, 0.0f) || LockFlashFog != vec4(0.0f, 0.0f, 0.0f, 0.0f));
	if (cmd->HasNode)
		cmd->Node = *LastNode;
}

void DeviceThread::TakeBloom()
{
	TakeError();
	Record(OpBloom, 0);
}

void DeviceThread::SetSceneNode(SceneNode* Frame)
{
	TakeError();
	new (Record(OpSceneNode, sizeof(SceneNode))) SceneNode(*Frame);
	LastNode = Frame;
}

void DeviceThread::PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags)
{
	TakeError();
	new (Record(OpPrecache, sizeof(PrecacheCmd))) PrecacheCmd{ Info, PolyFlags };
	Info.bRealtimeChanged = false;
	// Waited for whether the device holds the texture or not: no frame's
	// Unlock stands behind a precache to see it read before the engine goes on
	Take(Info);
	Drain();
	TakeError();
}

bool DeviceThread::SupportsTextureFormat(TextureFormat Format)
{
	int index = FormatIndex(Format);
	if (index >= 0)
		return FormatSupported[index];
	bool result = false;
	Call([&]() { result = Device->SupportsTextureFormat(Format); });
	return result;
}

// Made at once: the device takes the engine's change itself
void DeviceThread::UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL)
{
	Call([&]() { Device->UpdateTextureRect(Info, U, V, UL, VL); });
}

bool DeviceThread::SupportsRenderScale() const
{
	return Device->SupportsRenderScale();
}

int DeviceThread::MaxRenderSize() const
{
	return Device->MaxRenderSize();
}

////////////////////////////////////////////////////////////////////////////
// The device's thread

void DeviceThread::Run()
{
#if defined(__XSDK__)
	xsdk_thread_move(DeviceHardwareThread);
	xsdk_thread_set_priority(XSDK_CURRENT_THREAD, DevicePriority, nullptr);
#endif
	for (;;)
	{
		Chunk* chunk = nullptr;
		{
			std::unique_lock<std::mutex> lock(Mutex);
			while (Queue.empty() && !Exiting)
			{
				DeviceWaiting = true;
				WorkReady.wait(lock);
				DeviceWaiting = false;
			}
			if (Queue.empty())
				return;
			chunk = Queue.front();
			Queue.pop_front();
		}

		// After a throw, the calls dropped from then on (TakeError)
		if (!Failed.load(std::memory_order_acquire))
		{
			try
			{
				Replay(*chunk);
			}
			catch (...)
			{
				std::lock_guard<std::mutex> lock(Mutex);
				Error = std::current_exception();
				Failed.store(true, std::memory_order_release);
			}
		}

		chunk->Used = 0;
		// A chunk a call larger than a chunk made larger (Record) goes back
		// to a chunk's room: the queue's chunks would each keep the largest
		// call they ever held, the title's memory its game's
		if (chunk->Words.size() * sizeof(uint64_t) > ChunkBytes)
		{
			chunk->Words.resize(ChunkBytes / sizeof(uint64_t));
			chunk->Words.shrink_to_fit();
		}
		bool wake;
		{
			std::lock_guard<std::mutex> lock(Mutex);
			Free.push_back(chunk);
			Made++;
			wake = EngineWaiting;
		}
		if (wake)
			ChunkMade.notify_one();
	}
}

void DeviceThread::Replay(Chunk& chunk)
{
	uint8_t* data = (uint8_t*)chunk.Words.data();
	size_t pos = 0;
	while (pos < chunk.Used)
	{
		const Header* header = (const Header*)(data + pos);
		uint8_t* p = (uint8_t*)(header + 1);
		switch (header->Op)
		{
		case OpFlush:
			Device->Flush(*(bool*)p);
			break;
		case OpLODBias:
			Device->SetLODBias(*(float*)p);
			break;
		case OpLock:
		{
			LockCmd* cmd = (LockCmd*)p;
			GiveSettings(*Device, cmd->Settings);
			Device->Lock(cmd->FlashScale, cmd->FlashFog, cmd->ScreenClear);
			break;
		}
		case OpUnlock:
		{
			UnlockCmd* cmd = (UnlockCmd*)p;
			GiveSettings(*Device, cmd->Settings);
			Device->Unlock(cmd->Blit);
			break;
		}
		case OpSurface:
		{
			SurfaceCmd* cmd = (SurfaceCmd*)p;
			TextureInfo* infos = (TextureInfo*)(cmd + 1);
			SurfaceInfo surface;
			surface.PolyFlags = cmd->PolyFlags;
			surface.DepthBias = cmd->DepthBias;
			TextureInfo** slots[5] = { &surface.Texture, &surface.LightMap, &surface.MacroTexture, &surface.DetailTexture, &surface.FogMap };
			for (int i = 0; i < 5; i++)
				*slots[i] = cmd->Slot[i] == 255 ? nullptr : &infos[cmd->Slot[i]];
			SurfaceFacet facet;
			facet.MapCoords = cmd->MapCoords;
			facet.Vertices = (vec3*)(infos + cmd->Copies);
			facet.VertexCount = cmd->VertexCount;
			Device->DrawComplexSurface(&CurrentNode, surface, facet);
			break;
		}
		case OpPolygon:
		{
			PolygonCmd* cmd = (PolygonCmd*)p;
			Device->DrawGouraudPolygon(&CurrentNode, cmd->Info, (const GouraudVertex*)(cmd + 1), cmd->Count, cmd->PolyFlags);
			break;
		}
		case OpTriangles:
		{
			PolygonCmd* cmd = (PolygonCmd*)p;
			Device->DrawGouraudTriangles(&CurrentNode, cmd->Info, (const GouraudVertex*)(cmd + 1), cmd->Count, cmd->PolyFlags);
			break;
		}
		case OpTile:
		{
			TileCmd* cmd = (TileCmd*)p;
			TileNode.FX2 = cmd->FX2;
			TileNode.FY2 = cmd->FY2;
			Device->DrawTile(&TileNode, cmd->Info, cmd->X, cmd->Y, cmd->XL, cmd->YL, cmd->U, cmd->V, cmd->UL, cmd->VL, cmd->Z, cmd->Color, cmd->Fog, cmd->PolyFlags);
			break;
		}
		case OpLine3D:
		{
			LineCmd* cmd = (LineCmd*)p;
			Device->Draw3DLine(&CurrentNode, cmd->Color, cmd->LineFlags, cmd->P1, cmd->P2);
			break;
		}
		case OpLine2D:
		{
			LineCmd* cmd = (LineCmd*)p;
			TileNode.FX2 = cmd->FX2;
			TileNode.FY2 = cmd->FY2;
			Device->Draw2DLine(&TileNode, cmd->Color, cmd->LineFlags, cmd->P1, cmd->P2);
			break;
		}
		case OpClearZ:
			Device->ClearZ();
			break;
		case OpEndFlash:
		{
			EndFlashCmd* cmd = (EndFlashCmd*)p;
			if (cmd->HasNode)
				CurrentNode = cmd->Node;
			Device->EndFlash();
			break;
		}
		case OpBloom:
			Device->TakeBloom();
			break;
		case OpSceneNode:
			CurrentNode = *(SceneNode*)p;
			Device->SetSceneNode(&CurrentNode);
			break;
		case OpPrecache:
		{
			PrecacheCmd* cmd = (PrecacheCmd*)p;
			Device->PrecacheTexture(cmd->Info, cmd->PolyFlags);
			break;
		}
		case OpCall:
		{
			CallCmd* cmd = (CallCmd*)p;
			GiveSettings(*Device, cmd->Settings);
			(*cmd->Call)();
			break;
		}
		}
		pos += header->Bytes;
	}
}
