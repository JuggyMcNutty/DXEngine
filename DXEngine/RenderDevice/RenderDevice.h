#pragma once

#include "Math/vec.h"
#include "Math/mat.h"
#include "Math/coords.h"

#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Utils/StatClock.h"

#include <dxwidgets/core/canvas.h>
#include <dxwidgets/core/rect.h>
#include <chrono>

class UTexture;
class UActor;
class Widget;
enum class RenderAPI;

struct SceneNode
{
	int XB, YB; // viewport top left
	int X, Y; // viewport size
	float FX, FY;
	float FX2, FY2;
	Widget* Viewport = nullptr;
	float FovAngle;

	mat4 ObjectToWorld;
	mat4 WorldToView;
	mat4 Projection;

	vec4 NearClip = vec4(0.0f, 0.0f, 1.0f, -1.0f);
	float Zoom = 1.0f;

	// A 3D frame's: its polygons half a pixel right of and below where the
	// projection puts them, as D3DDrv draws the original's. Render.dll
	// projects a polygon's corners about FX15, (FX + 1) / 2, but a sprite's
	// place and a corona's about FX2, and D3DDrv draws each half a pixel up
	// and left of its coordinates; a tile, and so the canvas, keeps the
	// projection's centre, as a sprite does (VisibleFrame::TileOffset).
	bool PolygonsAtFX15 = false;
};

// What a device puts before a frame's projection: the half pixel of
// SceneNode::PolygonsAtFX15 in clip space, NDC's y down the frame on each.
inline mat4 PolygonShift(const SceneNode* frame)
{
	if (!frame->PolygonsAtFX15 || frame->X <= 0 || frame->Y <= 0)
		return mat4::identity();
	return mat4::translate(1.0f / frame->X, 1.0f / frame->Y, 0.0f);
}

// Hor+: a view wider than 4:3 keeps the height a 4:3 view of the angle
// given would have and sees more at the sides, where the original keeps the
// angle across the width whatever the screen (docs/NATIVES.md, the
// view's width). How much wider the half angle's tangent is: 1 at 4:3 and
// narrower.
inline float HorPlusWidening(float width, float height)
{
	return std::max(1.0f, (width / height) / (4.0f / 3.0f));
}

// The angle the view's frame takes.
// The harness's lockstep keeps the original's view (Lockstep.h)
inline bool HorPlusOff = false;
inline float HorPlusFovAngle(float fovAngle, float width, float height)
{
	if (HorPlusOff)
		return fovAngle;
	return degrees(2.0f * std::atan(std::tan(radians(fovAngle) * 0.5f) * HorPlusWidening(width, height)));
}

struct GouraudVertex
{
	vec3 Point;
	vec3 Light;
	vec2 UV;
	vec4 Fog;
};

struct SurfaceFacet
{
	Coords MapCoords;
	vec3* Vertices;
	uint32_t VertexCount;
};

struct TextureColor
{
	TextureColor() = default;
	TextureColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a) : R(r), G(g), B(b), A(a) { }

	uint8_t R, G, B, A;
};

enum class TextureFormat : uint32_t;

struct TextureInfo
{
	uint64_t CacheID = 0;
	bool bRealtimeChanged = false;

	// With bRealtimeChanged, the part of a one-mip texture that changed, when
	// not all of it did (UpdateWidth > 0): a device that already holds the
	// texture uploads only that part
	int UpdateX = 0;
	int UpdateY = 0;
	int UpdateWidth = 0;
	int UpdateHeight = 0;
	// With a part changed: no draw of the device's frame so far shows that
	// part (a light map's place in its page, at the map's first draw of the
	// frame, RenderDevice::FrameSerial), so a device that holds the frame's
	// draws back sends it with them waiting. Drawn first, they have the GPU
	// use the page as it changes, and PowerVR's OpenGL ES copies it whole
	bool UpdateApart = false;

	UTexture* Texture = nullptr;
	float UScale = 1.0f;
	float VScale = 1.0f;
	vec2 Pan = { 0.0f };

	// to do: give these correct values
	TextureFormat Format = {};
	int USize = 1;
	int VSize = 1;
	int NumMips = 0;
	UnrealMipmap* Mips = nullptr;
	TextureColor* Palette = nullptr;
};

inline float GetUMult(const TextureInfo& Info) { return 1.0f / (Info.UScale * Info.USize); }
inline float GetVMult(const TextureInfo& Info) { return 1.0f / (Info.VScale * Info.VSize); }

struct SurfaceInfo
{
	uint32_t PolyFlags = 0;
	TextureInfo* Texture = nullptr;
	TextureInfo* LightMap = nullptr;
	TextureInfo* MacroTexture = nullptr;
	TextureInfo* DetailTexture = nullptr;
	TextureInfo* FogMap = nullptr;
	// A Deus Ex mover's step in the depth buffer (VisibleBrush), the Vulkan
	// device's depth bias: 1 toward the viewer, so that one filed in front
	// of the level's surfaces shows over them instead of fighting them; -1
	// away, for one the brush tracker filed in the plane of a surface of the
	// level's own, which the original's walk draws first and lets hide it;
	// 0 none
	int DepthBias = 0;
};

class OutputDevice
{
public:
	void Log(const std::string& text) { }
};

class RenderDevice
{
public:
	static std::unique_ptr<RenderDevice> Create(Widget* viewport, RenderAPI renderAPI);

	RenderDevice();
	virtual ~RenderDevice() = default;

	virtual void Flush(bool AllowPrecache) = 0;
	virtual bool Exec(std::string Cmd, OutputDevice& Ar) { return false; }
	// The console's LODBIAS (D3DDrv.dll 0x10006377): the textures' mip bias
	// from the next frame, for the run, until the device's mode is set again
	// (SetRes's InitTextureStageState, 0x10009e20); each GPU device makes its
	// samplers, or GL ES its scene shaders, again at the next Lock
	virtual void SetLODBias(float bias) { LODBias = bias; }
	virtual void Lock(vec4 FlashScale, vec4 FlashFog, vec4 ScreenClear) = 0;
	virtual void Unlock(bool Blit) = 0;
	// STAT HARDWARE's figures of the frame so far, as D3DDrv's GetStats gives
	// its own (D3DDrv.dll 0x10007330): the surfaces, polygons and tiles drawn
	// and the time each kind took in the device, the draw calls made in
	// place of its vertex buffer's flushes; its texture cache a pool a
	// format, as D3DDrv's pixel formats: the textures set this frame and
	// their bytes, all it holds and theirs, the frame's sets and uploads and
	// the uploads' time; a device's own stages after them (the software
	// device's). Each device's, cleared at its Lock.
	struct TexturePoolStats
	{
		std::string Name;
		int Active = 0;
		int Binned = 0;
		size_t ActiveBytes = 0;
		size_t BinnedBytes = 0;
		int Sets = 0;
		int Uploads = 0;
		double UploadTime = 0.0;
	};
	struct FrameDrawStats
	{
		int Surfaces = 0;
		int Polygons = 0;
		int Tiles = 0;
		int Flushes = 0;
		double SurfaceTime = 0.0;
		double PolygonTime = 0.0;
		double TileTime = 0.0;
		Array<TexturePoolStats> Pools;
		std::string Stages;
	};
	virtual FrameDrawStats GetFrameStats() const { return {}; }

	// While STAT HARDWARE is shown (the render sets it before each Lock), the
	// time each kind of draw takes in the device, as D3DDrv times its
	// DrawComplexSurface, DrawGouraudPolygon and DrawTile (0x10003941,
	// 0x100056ee, 0x10005be0)
	bool TimeDraws = false;
	struct
	{
		double Surfaces = 0.0;
		double Polygons = 0.0;
		double Tiles = 0.0;
	} DrawTimes;
	virtual void DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet) = 0;
	virtual void DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags) = 0;

	// NumTris triangles, three vertices each, all with one texture and one
	// set of flags: what that many DrawGouraudPolygon calls draw, which a
	// device may set up once. The texture's modified flag goes with the first.
	virtual void DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags)
	{
		for (int i = 0; i < NumTris; i++)
		{
			DrawGouraudPolygon(Frame, Info, Pts + i * 3, 3, PolyFlags);
			Info.bRealtimeChanged = false;
		}
	}
	virtual void DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags) = 0;

	// The flags a tile is drawn with, as D3DDrv's DrawTile changes them
	// (RenderDevice.cpp): each device's DrawTile takes them first, and a
	// sprite, drawn as a polygon, takes its own
	static uint32_t TileFlags(const TextureInfo& Info, uint32_t PolyFlags);

	virtual void Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) = 0;
	virtual void Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2) = 0;
	virtual void ClearZ() = 0;
	// The last frame's pixels, as many as LastFrameSize gives: the scene the
	// device drew, which a window resized since no longer matches.
	virtual void ReadPixels(TextureColor* Pixels) = 0;
	virtual void LastFrameSize(int& width, int& height) const { width = GetRenderWidth(); height = GetRenderHeight(); }
	// A row of a ten-bit scene buffer, red in each pixel's low bits, made
	// bytes for ReadPixels (RenderDevice.cpp); y is the row's place in the
	// shot, presented whether the present pass drew it
	static void TenBitRowToBytes(const uint32_t* src, TextureColor* dest, int width, int y, bool presented);
	// The bytes a mip of the format holds in the package: a shorter one is
	// no mip, to the Vulkan and D3D11 uploads alike
	static size_t MipBytes(TextureFormat format, int width, int height);
	virtual void EndFlash() = 0;
	// The world's frame and the weapon's drawn: with Bloom on, its bloom
	// taken from them now and added into the scene, so the HUD's and the
	// menus' windows drawn after it stay sharp, and the screen flash and the
	// masks drawn over the world after it cover it. A device without a bloom
	// draws on.
	virtual void TakeBloom() { }
	virtual void SetSceneNode(SceneNode* Frame) = 0;
	virtual void PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags) = 0;
	virtual bool SupportsTextureFormat(TextureFormat Format) = 0;
	// Whether the light maps' shared pages (LightmapAtlas) are bytes for it,
	// else four floats a texel: where it would make bytes of the floats at
	// each upload, or draws faster by them
	virtual bool LightPagesAsBytes() const { return false; }
	virtual void UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL) = 0;

	// A device that draws the scene offscreen and scales it to the window when
	// presenting can draw it smaller than the window (Settings.json
	// Performance.RenderScale). The game -- the viewport, the canvas, the UI --
	// then sees the render size, not the window's.
	virtual bool SupportsRenderScale() const { return false; }
	// The largest side the device draws, the render scale held down to fit a
	// larger window; 0 for none.
	virtual int MaxRenderSize() const { return 0; }
	// The scale asked: the setting, held to MaxRenderSize
	float GetAskedRenderScale() const;
	// The scale drawn at: the one asked, or the lower one the GPU's memory
	// held the scene to (LowerRenderScale) at this window's size and that ask
	float GetRenderScale() const;
	int GetRenderWidth() const;
	int GetRenderHeight() const;
	// The scene's buffers could not be made at the render size (refused, the
	// device's error): the render scale a step lower, each step half the
	// pixels, down to the setting's own least, 0.25, logged with what was
	// asked, refused and taken. False at the least: the device fails as it
	// would have. A new window size or setting asks the GPU again (bugs.md
	// REN.76).
	bool LowerRenderScale(const char* device, const std::string& refused);
	// Said once the scene is made at a scale LowerRenderScale lowered to
	void LogLoweredRenderScale(const char* device);
#ifdef __XSDK__
	// The render scale another device lowered itself to taken, for the
	// device thread's wrapper of it, which the engine asks the frame's size
	// of (Xbox360/DeviceThread.h)
	void TakeRenderScale(const RenderDevice& other)
	{
		MemoryScale = other.MemoryScale;
		MemoryScaleWidth = other.MemoryScaleWidth;
		MemoryScaleHeight = other.MemoryScaleHeight;
		MemoryScaleAsked = other.MemoryScaleAsked;
	}
#endif

	bool ParseCommand(std::string* cmd, const std::string& keyword) { return false; }

	Widget* Viewport = nullptr;
	bool PrecacheOnFlip = false;
	// The frame being drawn, counted at Lock by a device that holds a frame's
	// draws back (the GL device's queue); 0 on one that draws as it is asked
	uint64_t FrameSerial = 0;
	float Brightness = 0.5f;
	// The display gamma a brightness gives: GammaScale x Brightness. Deus
	// Ex's D3DDrv makes it 2.5, so 0.4 is neutral (dx-reverse-info's
	// d3ddrv-dll.md, gamma).
	static constexpr float GammaScale = 2.5f;
	// Surreal Engine's darkClamp, 3.1/255 off every texture's colour in the scene
	// shader. Deus Ex goes without: its D3DDrv draws a texture's colours as
	// they are, in 32-bit textures on any display of 24 bits or more
	// (dx-reverse-info/d3ddrv-dll.md, textures).
	static constexpr bool DarkClamp = false;
	// A surface with a macro texture drawn as Deus Ex's D3DDrv draws it, in
	// its two passes: the macro in the modulated blend, twice its colour,
	// then the light map, twice as bright as on one pass
	// (dx-reverse-info/d3ddrv-dll.md, the light maps' brightness).
	static constexpr bool MacroTwoPass = true;
	// A world surface's detail texture drawn as D3DDrv's passes draw it, a
	// band each nearer than 380, 90 and 21.3 units, in the scene shader's one
	// pass (dx-reverse-info/d3ddrv-dll.md, detail textures).
	static constexpr bool DetailBands = true;

	// Settings
	bool UseVSync = true;
	float GammaOffset = 0.0f;
	float GammaOffsetRed = 0.0f;
	float GammaOffsetGreen = 0.0f;
	float GammaOffsetBlue = 0.0f;
	// The present's colour correction: 1 each the picture unchanged
	float Contrast = 1.0f;
	float Saturation = 1.0f;
	bool Hdr = false;
	uint8_t HdrScale = 128;
	bool Bloom = false;
	uint8_t BloomAmount = 128;
	// The textures' mip bias, by default the one D3DDrv's frames choose their
	// mips by, as Wine's Direct3D 7 draws them on RADV: fitted against
	// LaserConsole's receding floor (its RMSE 0.66 at -0.5, 0.88 and 1.05 a
	// quarter either way). At -0.5 the software device's mip is
	// floor(log2 of the scale factor), its texels no larger than the
	// screen's pixels, and the factor below exactly 1.
	float LODBias = -0.5f;
	// The launcher's bias, LODBias again as the device's mode is set again
	float ConfiguredLODBias = -0.5f;
	uint8_t AntialiasMode = 2; // 4x multisample
	uint8_t GammaMode = 0;
	uint8_t LightMode = 0;
	bool GammaCorrectScreenshots = true;
	bool UseDebugLayer = false;
	bool CPUDriver = false; // Mesa's CPU driver asked for: lavapipe, llvmpipe

private:
	// The scale the GPU's memory held the scene to (LowerRenderScale), and
	// the window's size and the asked scale it holds for; 0 for none
	float MemoryScale = 0.0f;
	int MemoryScaleWidth = 0;
	int MemoryScaleHeight = 0;
	float MemoryScaleAsked = 0.0f;
};

// A device texture cache's figures for STAT HARDWARE's pools: each texture's
// format, the bytes of the mips it was given and the frame it was last set
// in, and the frame's sets and uploads a format, as D3DDrv's pixel formats
// count their Binned, Active, Sets and Uploads (D3DDrv.dll 0x10007330). The
// cache holds each texture until it is flushed: none is thrashed out.
class TextureCacheStats
{
public:
	struct Entry
	{
		TextureFormat Format = TextureFormat::Unknown;
		size_t Bytes = 0;
		int SetFrame = -1;
	};

	// At the device's Lock: the frame's counts begun again
	void BeginFrame()
	{
		for (FrameCounts& counts : Frame)
			counts = {};
		FrameNumber++;
	}

	// The texture set for a draw
	void Set(Entry& entry, const TextureInfo& info)
	{
		entry.Format = info.Format;
		entry.SetFrame = FrameNumber;
		Frame[Slot(info.Format)].Sets++;
	}

	// An upload, timed; a whole one takes the texture's bytes again
	template<typename F>
	void Upload(Entry& entry, const TextureInfo& info, bool whole, F&& upload)
	{
		auto start = std::chrono::steady_clock::now();
		upload();
		double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		entry.Format = info.Format;
		if (whole)
		{
			entry.Bytes = 0;
			for (int i = 0; i < info.NumMips && info.Mips; i++)
				entry.Bytes += RenderDevice::MipBytes(info.Format, info.Mips[i].Width, info.Mips[i].Height);
		}
		FrameCounts& counts = Frame[Slot(info.Format)];
		counts.Uploads++;
		counts.UploadTime += seconds;
	}

	// The pools of a cache whose entries hold an Entry as Stat, a format each
	template<typename Cache>
	void AddPools(const Cache& cache, Array<RenderDevice::TexturePoolStats>& pools) const
	{
		RenderDevice::TexturePoolStats bySlot[Slots];
		for (const auto& it : cache)
		{
			if (!it.second)
				continue;
			const Entry& entry = it.second->Stat;
			RenderDevice::TexturePoolStats& pool = bySlot[Slot(entry.Format)];
			pool.Binned++;
			pool.BinnedBytes += entry.Bytes;
			if (entry.SetFrame == FrameNumber)
			{
				pool.Active++;
				pool.ActiveBytes += entry.Bytes;
			}
		}
		for (int slot = 0; slot < Slots; slot++)
		{
			RenderDevice::TexturePoolStats& pool = bySlot[slot];
			pool.Sets = Frame[slot].Sets;
			pool.Uploads = Frame[slot].Uploads;
			pool.UploadTime = Frame[slot].UploadTime;
			if (pool.Binned == 0 && pool.Sets == 0 && pool.Uploads == 0)
				continue;
			pool.Name = SlotName(slot);
			pools.push_back(pool);
		}
	}

private:
	// A format's place: TEXF's six, then DXEngine's float maps and the
	// unknown
	enum { Slots = 8 };
	static int Slot(TextureFormat format)
	{
		uint32_t value = (uint32_t)format;
		return value <= (uint32_t)TextureFormat::BGRA8 ? (int)value : format == TextureFormat::RGBA32_F ? 6 : 7;
	}
	static const char* SlotName(int slot);

	struct FrameCounts
	{
		int Sets = 0;
		int Uploads = 0;
		double UploadTime = 0.0;
	};
	FrameCounts Frame[Slots];
	int FrameNumber = 0;
};

class RenderDeviceTexture : public CanvasTexture
{
public:
	TextureInfo Info;
	UnrealMipmap Mip;
};

class RenderDeviceCanvas : public Canvas
{
public:
	RenderDeviceCanvas(RenderDevice* device);

	void begin(const Colorf& color) override;
	void end() override;

	void begin3d() override;
	void end3d() override;

	RenderDevice* GetRenderDevice() { return device; }

protected:
	std::unique_ptr<CanvasTexture> createTexture(int width, int height, const void* pixels, ImageFormat format) override;
	void drawLineAntialiased(float x0, float y0, float x1, float y1, Colorf color) override;
	void fillTile(float x, float y, float width, float height, Colorf color) override;
	void drawTile(CanvasTexture* texture, float x, float y, float width, float height, float u, float v, float uvwidth, float uvheight, Colorf color) override;
	void drawGlyph(CanvasTexture* texture, float x, float y, float width, float height, float u, float v, float uvwidth, float uvheight, Colorf color) override;

private:
	bool ClipTile(float& x, float& y, float& width, float& height, float& u, float& v, float& uvwidth, float& uvheight);

	RenderDevice* device = nullptr;
	SceneNode frame;
};
