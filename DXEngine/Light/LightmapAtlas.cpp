
#include "Precomp.h"
#include "LightmapAtlas.h"
#include "LightEffect.h"
#include "Math/vec.h"
#include "WholeFloats.h"
#include "Engine.h"
#include "Render/RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#include <algorithm>
#include <cstring>

// A page's texel in floats: a map's own, a row's run of them
static inline void ToPage(vec4& texel, const vec4& c) { texel = c; }
static void ToPageRow(vec4* line, const vec4* src, int count)
{
	for (int x = 0; x < count; x++)
		line[x] = src[x];
}

// A page's texel in bytes, B, G, R, A, made from a map's four floats by the RGBA32_F decoders' clamp, scale and
// rounding (the devices' for a GPU that filters no floats): a map's floats
// are whole numbers over 255 (LightSystem::GetLightmap), so its bytes are exact
static inline float PageClamp(float v)
{
	return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}
static inline uint8_t PageByte(float v)
{
	return (uint8_t)(PageClamp(v) * 255.0f + 0.5f);
}
static inline void ToPage(uint32_t& texel, const vec4& c)
{
	const uint8_t bytes[4] = { PageByte(c.z), PageByte(c.y), PageByte(c.x), PageByte(c.w) };
	std::memcpy(&texel, bytes, sizeof(texel));
}

// A run of a row's texels into the page: their channels' casts, four a
// texel, stored eight texels at a time before any is read back
// (CastsStored), the same bytes as ToPage's; read back each at once, they
// make the Xbox 360's core wait on memory at every channel
static void ToPageRow(uint32_t* line, const vec4* src, int count)
{
	for (int x = 0; x < count; x += 8)
	{
		int run = std::min(8, count - x);
		int32_t whole[32];
		for (int k = 0; k < run; k++)
		{
			const vec4& c = src[x + k];
			whole[4 * k + 0] = (int32_t)(PageClamp(c.z) * 255.0f + 0.5f);
			whole[4 * k + 1] = (int32_t)(PageClamp(c.y) * 255.0f + 0.5f);
			whole[4 * k + 2] = (int32_t)(PageClamp(c.x) * 255.0f + 0.5f);
			whole[4 * k + 3] = (int32_t)(PageClamp(c.w) * 255.0f + 0.5f);
		}
		CastsStored();
		for (int k = 0; k < run; k++)
		{
			const uint8_t bytes[4] = { (uint8_t)whole[4 * k], (uint8_t)whole[4 * k + 1], (uint8_t)whole[4 * k + 2], (uint8_t)whole[4 * k + 3] };
			std::memcpy(&line[x + k], bytes, sizeof(uint32_t));
		}
	}
}

LightmapAtlas::Place LightmapAtlas::Allocate(int width, int height)
{
	Place place;
	int w = width + 2 * Border;
	int h = height + 2 * Border;
	if (width <= 0 || height <= 0 || w > PageSize || h > PageSize)
		return place;

	// The first shelf of a page tall enough, but not twice the height, with
	// room along it; else a new shelf on top, its height the box's rounded up
	// to 8; else a new page
	int shelfHeight = (h + 7) & ~7;
	for (size_t i = 0; i < Pages.size(); i++)
	{
		Page& page = *Pages[i];
		for (Shelf& shelf : page.Shelves)
		{
			if (shelf.Height >= h && shelf.Height < h * 2 && PageSize - shelf.Used >= w)
			{
				place = { (int)i, shelf.Used + Border, shelf.Y + Border };
				shelf.Used += w;
				return place;
			}
		}
		if (PageSize - page.Top >= shelfHeight)
		{
			Shelf shelf;
			shelf.Y = page.Top;
			shelf.Height = shelfHeight;
			shelf.Used = w;
			page.Shelves.push_back(shelf);
			page.Top += shelfHeight;
			return { (int)i, Border, shelf.Y + Border };
		}
	}

	auto page = std::make_unique<Page>();
	page->Mip.Width = PageSize;
	page->Mip.Height = PageSize;
	page->Mip.UBits = 10;
	page->Mip.VBits = 10;
	page->Bytes = engine->render->Device->LightPagesAsBytes();
	page->Mip.Data.resize((size_t)PageSize * PageSize * (page->Bytes ? sizeof(uint32_t) : sizeof(vec4)));
	// A light map's cache ID ends in 1, a fog map's in 2, a texture's
	// address in 0 or 8
	page->CacheID = ((uint64_t)Generation << 32) | ((uint64_t)Pages.size() << 8) | 3;
	Shelf shelf;
	shelf.Height = shelfHeight;
	shelf.Used = w;
	page->Shelves.push_back(shelf);
	page->Top = shelfHeight;
	Pages.push_back(std::move(page));
	return { (int)Pages.size() - 1, Border, Border };
}

void LightmapAtlas::Write(const Place& place, const UnrealMipmap& map, const LightmapRect& changed, LightmapRect& written)
{
	written = {};
	if (place.Page < 0 || changed.Empty())
		return;
	if (Pages[place.Page]->Bytes)
		WriteTexels<uint32_t>(place, map, changed, written);
	else
		WriteTexels<vec4>(place, map, changed, written);
}

template<typename Texel>
void LightmapAtlas::WriteTexels(const Place& place, const UnrealMipmap& map, const LightmapRect& changed, LightmapRect& written)
{
	int width = map.Width;
	int height = map.Height;
	const vec4* src = (const vec4*)map.Data.data();
	Texel* dest = (Texel*)Pages[place.Page]->Mip.Data.data();

	for (int y = changed.y0; y < changed.y1; y++)
	{
		Texel* line = dest + (size_t)(place.Y + y) * PageSize + place.X;
		const vec4* srcline = src + (size_t)y * width;
		ToPageRow(line + changed.x0, srcline + changed.x0, changed.x1 - changed.x0);
	}
	written = { place.X + changed.x0, place.Y + changed.y0, place.X + changed.x1, place.Y + changed.y1 };

	// At an edge, the border beside the change again, each of its texels
	// the edge texel nearest it
	bool left = changed.x0 == 0, right = changed.x1 == width, top = changed.y0 == 0, bottom = changed.y1 == height;
	if (!left && !right && !top && !bottom)
		return;
	int x0 = left ? -Border : changed.x0;
	int x1 = right ? width + Border : changed.x1;
	int y0 = top ? -Border : changed.y0;
	int y1 = bottom ? height + Border : changed.y1;
	for (int y = y0; y < y1; y++)
	{
		Texel* line = dest + (size_t)(place.Y + y) * PageSize + place.X;
		const vec4* srcline = src + (size_t)std::clamp(y, 0, height - 1) * width;
		bool inside = y >= 0 && y < height;
		for (int x = x0; x < x1; x++)
		{
			if (inside && x >= 0 && x < width)
			{
				x = width - 1;
				continue;
			}
			ToPage(line[x], srcline[std::clamp(x, 0, width - 1)]);
		}
	}
	written = { place.X + x0, place.Y + y0, place.X + x1, place.Y + y1 };
}

void LightmapAtlas::Clear()
{
	Pages.clear();
	Generation++;
}
