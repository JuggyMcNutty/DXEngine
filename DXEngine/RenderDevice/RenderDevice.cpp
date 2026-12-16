
#include "Precomp.h"
#include "RenderDevice.h"
#include "LauncherSettings.h"
#include "Utils/Logger.h"
#include "Vulkan/VulkanRenderDevice.h"
#include "OpenGL/GLRenderDevice.h"
#include "Software/SoftwareRenderDevice.h"
#ifdef WIN32
#include "D3D11/D3D11RenderDevice.h"
#endif
#ifdef __XSDK__
#include "Xbox360/DeviceThread.h"
#include <cstdlib>
#endif
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include <dxwidgets/core/colorf.h>
#include <dxwidgets/core/widget.h>

RenderDevice::RenderDevice()
{
	const auto& settings = LauncherSettings::Get();
	UseVSync = settings.RenderDevice.UseVSync;
	// HdrScale and BloomAmount held to the byte each is, 0 to 255, where
	// Settings.json's 300 wrapped to 44 (bugs.md ENG.38)
	Hdr = settings.RenderDevice.Hdr;
	HdrScale = (uint8_t)std::clamp(settings.RenderDevice.HdrScale, 0, 255);
	Bloom = settings.RenderDevice.Bloom;
	BloomAmount = (uint8_t)std::clamp(settings.RenderDevice.BloomAmount, 0, 255);
	AntialiasMode = (int)settings.RenderDevice.Antialias;
	GammaMode = (int)settings.RenderDevice.Gamma;
	LightMode = (int)settings.RenderDevice.Light;
	GammaCorrectScreenshots = settings.RenderDevice.GammaCorrectScreenshots;
	UseDebugLayer = settings.RenderDevice.UseDebugLayer;
	CPUDriver = settings.RenderDevice.CPUDriver;
	// Saturation to 1 at most, so the software present's grey and colour mix
	// within the frame's range, as the GPU devices' do
	Contrast = std::clamp(settings.RenderDevice.Contrast, 0.1f, 4.0f);
	Saturation = std::clamp(settings.RenderDevice.Saturation, 0.0f, 1.0f);
	GammaOffset = std::clamp(settings.RenderDevice.GammaOffset, -1.0f, 1.0f);
	GammaOffsetRed = std::clamp(settings.RenderDevice.GammaOffsetRed, -1.0f, 1.0f);
	GammaOffsetGreen = std::clamp(settings.RenderDevice.GammaOffsetGreen, -1.0f, 1.0f);
	GammaOffsetBlue = std::clamp(settings.RenderDevice.GammaOffsetBlue, -1.0f, 1.0f);
	// Within the 2 every Vulkan device takes (maxSamplerLodBias)
	ConfiguredLODBias = LODBias = std::clamp(settings.RenderDevice.LODBias, -2.0f, 2.0f);
}

// D3DDrv's DrawTile (D3DDrv.dll 0x10005ba0), which every tile goes through,
// a canvas's tile or text, a window's or a sprite: a texture whose palette
// has alpha, its entry 128's under 255 (the menu's TrueType font), is drawn
// PF_Highlighted, its alpha blending it, unless translucent; a modulated
// tile is drawn modulated and masked alone, every other flag dropped,
// PF_NoSmooth with them, so its colour 0 is cut out and the rest filtered,
// doubling what is behind it (in white: each device's DrawTile)
uint32_t RenderDevice::TileFlags(const TextureInfo& Info, uint32_t PolyFlags)
{
	if (PolyFlags == PF_SubpixelFont)
		return PolyFlags;
	if (Info.Palette && Info.Palette[128].A != 255 && !(PolyFlags & PF_Translucent))
		PolyFlags |= PF_Highlighted;
	if (PolyFlags & PF_Modulated)
		return PF_Modulated | PF_Masked;
	return PolyFlags;
}

// Each pool's name, as D3DDrv names its pixel formats by theirs: TEXF's
// own, DXEngine's float light and fog maps, an unknown format's
const char* TextureCacheStats::SlotName(int slot)
{
	static const char* const names[Slots] = { "P8", "RGBA7", "RGB16", "DXT1", "RGB8", "RGBA8", "RGBA32F", "Unknown" };
	return slot >= 0 && slot < Slots ? names[slot] : "Unknown";
}

size_t RenderDevice::MipBytes(TextureFormat format, int width, int height)
{
	size_t texels = (size_t)width * (size_t)height;
	switch (format)
	{
	case TextureFormat::P8: return texels;
	case TextureFormat::BGRA8_LM: return texels * 4;
	case TextureFormat::R5G6B5: return texels * 2;
	case TextureFormat::BC1: return (size_t)((width + 3) / 4) * ((height + 3) / 4) * 8;
	case TextureFormat::RGB8: return texels * 3;
	case TextureFormat::BGRA8: return texels * 4;
	case TextureFormat::RGBA32_F: return texels * 16;
	default: return 0;
	}
}

// Ten bits a channel to a byte by a 4x4 ordered threshold, so that a region's
// mean is the buffer's: the driver's rounding to the nearest byte reads the
// darks a tenth of a level under, as 1023 is not four times 255 and below
// level 42 the step nearest each half-level lies under it (MeshConsole's pier
// 0.7% darker than with RGBA8 buffers). A gamma-corrected shot's levels were
// dithered to 8 bits by the present pass already: read back by rounding, not
// thresholded again, so the shot is the picture presented. Blue, green, red,
// alpha in each pixel's bytes, as the devices hand the engine its shots.
//
// The threshold's matrix, rows { 0, 8, 2, 10 }, { 12, 4, 14, 6 },
// { 3, 11, 1, 9 }, { 15, 7, 13, 5 }, its entry worked out from the bits of
// x ^ y and y, not looked up in a table: the NDK's clang (r30's, LLVM 21)
// vectorized a lookup bayer[(y & 3) * 4 + (x & 3)] 16 pixels at a time as
// 16 consecutive entries, lanes 4 to 15 reading the next rows and past the
// table's end (llvm-project issue 252163), which patterned Android's shots in
// blocks of 16 by 4 (bugs.md REN.104)
static inline int BayerEntry(int x, int y)
{
	int v = x ^ y;
	return ((v & 1) << 3) | ((y & 1) << 2) | (v & 2) | ((y >> 1) & 1);
}

void RenderDevice::TenBitRowToBytes(const uint32_t* src, TextureColor* dest, int width, int y, bool presented)
{
	for (int x = 0; x < width; x++)
	{
		float threshold = presented ? 0.5f : (BayerEntry(x, y) + 0.5f) / 16.0f;
		uint32_t c = src[x];
		dest[x].R = (uint8_t)(((c >> 20) & 1023) * (255.0f / 1023.0f) + threshold);
		dest[x].G = (uint8_t)(((c >> 10) & 1023) * (255.0f / 1023.0f) + threshold);
		dest[x].B = (uint8_t)((c & 1023) * (255.0f / 1023.0f) + threshold);
		dest[x].A = (uint8_t)((c >> 30) * 85);
	}
}

std::unique_ptr<RenderDevice> RenderDevice::Create(Widget* viewport, RenderAPI renderAPI)
{
	if (renderAPI == RenderAPI::Vulkan)
	{
#ifdef __XSDK__
		// On a thread of its own (Xbox360/DeviceThread.h), but where
		// DXE_DEVICE_THREAD=0 keeps it on the engine's
		std::unique_ptr<RenderDevice> device = std::make_unique<VulkanRenderDevice>(viewport);
		const char* asked = std::getenv("DXE_DEVICE_THREAD");
		if (asked && std::string(asked) == "0")
		{
			LogMessage("VulkanDrv: the device on the engine's thread (DXE_DEVICE_THREAD=0)");
			return device;
		}
		return std::make_unique<DeviceThread>(std::move(device));
#else
		return std::make_unique<VulkanRenderDevice>(viewport);
#endif
	}
	else if (renderAPI == RenderAPI::OpenGL || renderAPI == RenderAPI::GLES)
	{
		// The GL device runs on both a desktop core context and an OpenGL ES
		// one (RenderAPI::GLES); it detects which it got at init.
		return std::make_unique<GLRenderDevice>(viewport);
	}
	else if (renderAPI == RenderAPI::Bitmap)
	{
		// The software device, which presents its frame as a bitmap
		return std::make_unique<SoftwareRenderDevice>(viewport);
	}
#ifdef WIN32
	else if (renderAPI == RenderAPI::D3D11)
	{
		return std::make_unique<D3D11RenderDevice>(viewport);
	}
#endif
	else
	{
		Exception::Throw("Render API not available on this platform");
	}
}

float RenderDevice::GetAskedRenderScale() const
{
	if (!SupportsRenderScale())
		return 1.0f;
	float scale = LauncherSettings::Get().Performance.RenderScale;
	scale = std::isfinite(scale) ? std::clamp(scale, 0.25f, 1.0f) : 1.0f;
	int side = std::max(Viewport->GetNativePixelWidth(), Viewport->GetNativePixelHeight());
	if (MaxRenderSize() > 0 && side * scale > MaxRenderSize())
		scale = (float)MaxRenderSize() / side;
	return scale;
}

float RenderDevice::GetRenderScale() const
{
	float scale = GetAskedRenderScale();
	if (MemoryScale > 0.0f && MemoryScale < scale && MemoryScaleAsked == scale &&
		MemoryScaleWidth == Viewport->GetNativePixelWidth() && MemoryScaleHeight == Viewport->GetNativePixelHeight())
		return MemoryScale;
	return scale;
}

// A render scale for the log, to two places
static std::string ScaleText(float scale)
{
	char text[32];
	snprintf(text, sizeof(text), "%.2f", scale);
	return text;
}

bool RenderDevice::LowerRenderScale(const char* device, const std::string& refused)
{
	const float least = 0.25f; // Performance.RenderScale's own least
	float asked = GetAskedRenderScale();
	float tried = GetRenderScale();
	int triedWidth = GetRenderWidth(), triedHeight = GetRenderHeight();
	// At the least the caller's error says the refusal, once
	if (tried <= least * 1.001f)
		return false;
	MemoryScale = std::max(tried * 0.70710678f, least);
	MemoryScaleWidth = Viewport->GetNativePixelWidth();
	MemoryScaleHeight = Viewport->GetNativePixelHeight();
	MemoryScaleAsked = asked;
	LogMessage(std::string(device) + ": the scene could not be made at " + std::to_string(triedWidth) + "x" + std::to_string(triedHeight) +
		" (render scale " + ScaleText(tried) + ", asked " + ScaleText(asked) + "): " + refused + "; render scale " + ScaleText(MemoryScale) +
		", " + std::to_string(GetRenderWidth()) + "x" + std::to_string(GetRenderHeight()) + ", tried in its place");
	return true;
}

void RenderDevice::LogLoweredRenderScale(const char* device)
{
	float asked = GetAskedRenderScale(), scale = GetRenderScale();
	if (scale >= asked)
		return;
	LogMessage(std::string(device) + ": the scene drawn at " + std::to_string(GetRenderWidth()) + "x" + std::to_string(GetRenderHeight()) +
		", render scale " + ScaleText(scale) + " of the " + ScaleText(asked) + " asked, until the window's size or the setting changes");
}

int RenderDevice::GetRenderWidth() const
{
	return std::max((int)std::lround(Viewport->GetNativePixelWidth() * GetRenderScale()), 1);
}

int RenderDevice::GetRenderHeight() const
{
	return std::max((int)std::lround(Viewport->GetNativePixelHeight() * GetRenderScale()), 1);
}

////////////////////////////////////////////////////////////////////////////

RenderDeviceCanvas::RenderDeviceCanvas(RenderDevice* device) : device(device)
{
}

// The scale the window has, and the frame's size the clip is held to, as
// the bitmap canvas takes them
void RenderDeviceCanvas::begin(const Colorf& color)
{
	Canvas::begin(color);
	width = device->GetRenderWidth();
	height = device->GetRenderHeight();

	device->Lock(vec4(0.0f), vec4(0.0f), vec4(color.r, color.g, color.b, color.a));

	frame.XB = 0;
	frame.YB = 0;
	frame.X = device->GetRenderWidth();
	frame.Y = device->GetRenderHeight();
	frame.FX = (float)device->GetRenderWidth();
	frame.FY = (float)device->GetRenderHeight();
	frame.FX2 = (float)device->GetRenderWidth() * 0.5f;
	frame.FY2 = (float)device->GetRenderHeight() * 0.5f;
	frame.Viewport = device->Viewport;
	frame.FovAngle = 90.0f;
	frame.ObjectToWorld = mat4::identity();
	frame.WorldToView = mat4::identity();
	float Aspect = frame.FY / frame.FX;
	float RProjZ = (float)std::tan(radians(frame.FovAngle) * 0.5f);
	frame.Projection = mat4::frustum(-RProjZ, RProjZ, -Aspect * RProjZ, Aspect * RProjZ, 1.0f, 32768.0f, handedness::left, clipzrange::zero_positive_w);
	device->SetSceneNode(&frame);
}

void RenderDeviceCanvas::end()
{
	device->Unlock(true);
}

void RenderDeviceCanvas::begin3d()
{
	device->ClearZ();
}

void RenderDeviceCanvas::end3d()
{
	device->SetSceneNode(&frame);
	device->ClearZ();
}

std::unique_ptr<CanvasTexture> RenderDeviceCanvas::createTexture(int width, int height, const void* pixels, ImageFormat format)
{
	auto texture = std::make_unique<RenderDeviceTexture>();
	texture->Width = width;
	texture->Height = height;
	texture->Info.CacheID = (uint64_t)(ptrdiff_t)texture.get();
	texture->Info.Format = TextureFormat::BGRA8;
	texture->Info.USize = width;
	texture->Info.VSize = height;
	texture->Info.NumMips = 1;
	texture->Info.Mips = &texture->Mip;
	texture->Mip.Width = width;
	texture->Mip.Height = height;
	texture->Mip.Data.resize(width * height * 4);
	if (format == ImageFormat::B8G8R8A8)
	{
		memcpy(texture->Mip.Data.data(), pixels, width * height * 4);
	}
	else // Convert it to BGRA8
	{
		// Each pixel's bytes R, G, B, A in memory made B, G, R, A, by words
		// whose values are little endian on any machine
		const uint32_t* src = (const uint32_t*)pixels;
		uint32_t* dest = (uint32_t*)texture->Mip.Data.data();
		int count = width * height;
		for (int i = 0; i < count; i++)
		{
			uint32_t s = LittleEndian(src[i]);
			uint32_t a = (s >> 24) & 0xff;
			uint32_t b = (s >> 16) & 0xff;
			uint32_t g = (s >> 8) & 0xff;
			uint32_t r = s & 0xff;
			dest[i] = LittleEndian((a << 24) | (r << 16) | (g << 8) | b);
		}
	}
	return texture;
}

void RenderDeviceCanvas::drawLineAntialiased(float x0, float y0, float x1, float y1, Colorf color)
{
	device->Draw2DLine(&frame, vec4(color.r, color.g, color.b, color.a), 0, vec3(x0, y0, 1.0f), vec3(x1, y1, 1.0f));
}

// A tile cut to the canvas's clip, its texture's span cut with it, as the
// bitmap canvas cuts what it draws: the device draws a tile whole. False
// where nothing of it is left
bool RenderDeviceCanvas::ClipTile(float& x, float& y, float& width, float& height, float& u, float& v, float& uvwidth, float& uvheight)
{
	if (width <= 0.0f || height <= 0.0f)
		return false;
	float x0 = std::max(x, (float)getClipMinX());
	float y0 = std::max(y, (float)getClipMinY());
	float x1 = std::min(x + width, (float)getClipMaxX());
	float y1 = std::min(y + height, (float)getClipMaxY());
	if (x1 <= x0 || y1 <= y0)
		return false;
	float uscale = uvwidth / width;
	float vscale = uvheight / height;
	u += (x0 - x) * uscale;
	v += (y0 - y) * vscale;
	uvwidth = (x1 - x0) * uscale;
	uvheight = (y1 - y0) * vscale;
	x = x0;
	y = y0;
	width = x1 - x0;
	height = y1 - y0;
	return true;
}

void RenderDeviceCanvas::fillTile(float x, float y, float width, float height, Colorf color)
{
	float u = 0.0f, v = 0.0f, uvwidth = 1.0f, uvheight = 1.0f;
	if (!ClipTile(x, y, width, height, u, v, uvwidth, uvheight))
		return;
	device->DrawTile(&frame, static_cast<RenderDeviceTexture*>(whiteTexture.get())->Info, x, y, width, height, u, v, uvwidth, uvheight, 1.0f, vec4(color.r, color.g, color.b, color.a), vec4(0.0f), PF_Highlighted);
}

void RenderDeviceCanvas::drawTile(CanvasTexture* texture, float x, float y, float width, float height, float u, float v, float uvwidth, float uvheight, Colorf color)
{
	if (!ClipTile(x, y, width, height, u, v, uvwidth, uvheight))
		return;
	device->DrawTile(&frame, static_cast<RenderDeviceTexture*>(texture)->Info, x, y, width, height, u, v, uvwidth, uvheight, 1.0f, vec4(color.r, color.g, color.b, color.a), vec4(0.0f), PF_Highlighted);
}

void RenderDeviceCanvas::drawGlyph(CanvasTexture* texture, float x, float y, float width, float height, float u, float v, float uvwidth, float uvheight, Colorf color)
{
	if (!ClipTile(x, y, width, height, u, v, uvwidth, uvheight))
		return;
	device->DrawTile(&frame, static_cast<RenderDeviceTexture*>(texture)->Info, x, y, width, height, u, v, uvwidth, uvheight, 1.0f, vec4(color.r, color.g, color.b, color.a), vec4(0.0f), PF_SubpixelFont);
}
