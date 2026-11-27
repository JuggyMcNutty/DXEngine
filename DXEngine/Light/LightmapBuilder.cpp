
#include "Precomp.h"
#include "LightmapBuilder.h"
#include "WholeFloats.h"
#include "Engine.h"
#include "Packages/Engine/UDXEngineClient.h"
#include "Packages/Engine/Resources/UPalette.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Actors/Info/UZoneInfo.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Core/UClass.h"
#include "RenderDevice/RenderDevice.h"
#include "Render/RenderSubsystem.h"
#include "Math/hsb.h"
#include "Utils/Random.h"
#include <array>
#include <bit>
#include <climits>
#include <cstring>

#ifdef USE_SSE2
#include <immintrin.h>
#endif

void LightmapBuilder::Setup(UModel* model, const Coords& mapCoords, int lightMap)
{
	const LightMapIndex& lmindex = model->LightMap[lightMap];

	width = lmindex.UClamp;
	height = lmindex.VClamp;
	normal = normalize(mapCoords.ZAxis);
	base = mapCoords.Origin;
	uaxis = mapCoords.XAxis;
	vaxis = mapCoords.YAxis;
	zaxis = mapCoords.ZAxis;
	panX = lmindex.PanX;
	panY = lmindex.PanY;
	uscale = lmindex.UScale;
	vscale = lmindex.VScale;

	// Stop allocations over time by building up a reserve

	size_t size = (size_t)width * height;
	if (points.size() < size)
		points.resize(size);
	if (lightcolors.size() < size)
		lightcolors.resize(size);
	if (illuminationmap.size() < size)
		illuminationmap.resize(size);
	if (rows.size() < (size_t)height)
		rows.resize(height);

	CalcRowLines(mapCoords, lmindex);
}

void LightmapBuilder::SetAmbientLight(UZoneInfo* zoneActor)
{
	// Deus Ex's maps are the original's bytes, 127 at most, a byte worth
	// 2/255 on the screen as D3DDrv shows it (dx-reverse-info/render-dll.md,
	// light maps): the zone's ambient light starts them, FGetHSV's
	// colour times 64
	vec3 ambient = FGetHSV(zoneActor->AmbientHue(), zoneActor->AmbientSaturation(), zoneActor->AmbientBrightness());
	vec3 bytes(std::floor(ambient.r * 64.0f), std::floor(ambient.g * 64.0f), std::floor(ambient.b * 64.0f));
	std::fill(lightcolors.begin(), lightcolors.begin() + (size_t)width * height, bytes);
}

void LightmapBuilder::LoadStaticLight(const Array<uint8_t>& staticLightColors, const LightmapRect& rect)
{
	for (int y = rect.y0; y < rect.y1; y++)
	{
		size_t offset = (size_t)y * width + rect.x0;
		const uint8_t* src = staticLightColors.data() + offset * 3;
		vec3* dest = lightcolors.data() + offset;
		for (int x = 0, count = rect.x1 - rect.x0; x < count; x++)
			dest[x] = vec3(WholeFloat[src[3 * x]], WholeFloat[src[3 * x + 1]], WholeFloat[src[3 * x + 2]]);
	}
}

void LightmapBuilder::SaveStaticLight(Array<uint8_t>& staticLightColors)
{
	size_t count = (size_t)width * height;
	staticLightColors.resize(count * 3);
	uint8_t* dest = staticLightColors.data();
	const vec3* src = lightcolors.data();
	// Eight texels' casts stored before any is read back (CastsStored), as
	// the Xbox 360's core moves each through memory
	for (size_t i = 0; i < count; i += 8)
	{
		size_t run = std::min<size_t>(8, count - i);
		int32_t whole[24];
		for (size_t k = 0; k < run; k++)
		{
			whole[3 * k] = (int32_t)src[i + k].r;
			whole[3 * k + 1] = (int32_t)src[i + k].g;
			whole[3 * k + 2] = (int32_t)src[i + k].b;
		}
		CastsStored();
		for (size_t k = 0; k < run * 3; k++)
			dest[i * 3 + k] = (uint8_t)whole[k];
	}
#ifdef DXE_CHECK_STATIC_LIGHT
	for (size_t i = 0; i < count; i++)
	{
		for (float v : { src[i].r, src[i].g, src[i].b })
		{
			if (!(v >= 0.0f && v <= 127.0f && v == (float)(int)v))
				Exception::Throw("A static light map's texel is no whole number of 0 to 127: " + std::to_string(v));
		}
	}
#endif
}

void LightmapBuilder::AddStaticLights(UModel* model, int lightMap, bool staticOnly)
{
	const LightMapIndex& lmindex = model->LightMap[lightMap];
	if (lmindex.LightActors >= 0)
	{
		UActor** lightlist = &model->Lights[lmindex.LightActors];
		for (int lightindex = 0; lightlist[lightindex] != nullptr; lightindex++)
		{
			UActor* light = lightlist[lightindex];
			if (light->LightType() != LT_None && light->LightBrightness() > 0)
			{
				// An animating light is added over the kept static map
				// each frame instead (AddLights), unless the
				// client's NoDynamicLights stills it into the map here;
				// a bDynamicLight one is a moving light, there or nowhere;
				// an LE_OmniBumpMap one is no map's (LightSystem::GetLightmap)
				if (light->bDynamicLight() || light->LightEffect() == LE_OmniBumpMap ||
					((LightAnimates(light) || (staticOnly && !light->bStatic())) && !engine->client->NoDynamicLights))
					continue;
				spans.clear();
				LightmapRect lightRect = FindLitSpans(light, spans);
				if (spans.empty())
					continue;
				Shadow.Load(model, lightMap, lightindex, LightmapRect::Of(spans.data(), spans.size()));
				Effect.Run(light, width, spans.data(), spans.size(), WorldLocations(), base, WorldNormal(), Shadow.Pixels(), illuminationmap.data());
				AddLightContributionDX(light, spans.data(), spans.size(), lightRect);
			}
		}
	}
}

void LightmapBuilder::FindAddedLights(UModel* model, int lightMap, const Array<int>& animatedIndices, const Array<UActor*>& dynamicLights)
{
	addedLights.clear();
	addedSpans.clear();
	addedRect = {};
	auto add = [&](UActor* light, int lightIndex)
	{
		if (light->LightType() == LT_None || light->LightBrightness() == 0)
			return;
		size_t first = addedSpans.size();
		LightmapRect lightRect = FindLitSpans(light, addedSpans);
		size_t count = addedSpans.size() - first;
		if (count == 0)
			return;
		LightmapRect rect = LightmapRect::Of(addedSpans.data() + first, count);
		addedLights.push_back({ light, lightIndex, first, count, rect, lightRect });
		addedRect.Add(rect);
	};

	const LightMapIndex& lmindex = model->LightMap[lightMap];
	if (lmindex.LightActors >= 0)
	{
		UActor** lightlist = &model->Lights[lmindex.LightActors];
		for (int lightindex : animatedIndices)
			add(lightlist[lightindex], lightindex);
	}
	for (UActor* light : dynamicLights)
		add(light, -1);
}

void LightmapBuilder::AddLights(UModel* model, int lightMap)
{
	// An animating light goes through its shadow bits, a moving one has none
	for (const AddedLight& added : addedLights)
	{
		const LightmapSpan* lit = addedSpans.data() + added.FirstSpan;
		if (added.LightIndex >= 0)
			Shadow.Load(model, lightMap, added.LightIndex, added.Rect);
		else
			Shadow.Clear(model, lightMap, added.Rect);
		Effect.Run(added.Light, width, lit, added.NumSpans, WorldLocations(), base, WorldNormal(), Shadow.Pixels(), illuminationmap.data());
		AddLightContributionDX(added.Light, lit, added.NumSpans, added.LightRect);
	}
}

bool LightmapBuilder::LightAnimates(UActor* light)
{
	uint8_t lightType = light->LightType();
	if (lightType > LT_Steady && lightType != LT_BackdropLight)
		return true;

	switch (light->LightEffect())
	{
	case LE_Searchlight:
		return light->LightPeriod() != 0;
	case LE_TorchWaver:
	case LE_FireWaver:
	case LE_WateryShimmer:
	case LE_SlowWave:
	case LE_FastWave:
	case LE_Shock:
	case LE_Disco:
	case LE_Interference:
	case LE_Rotor:
		return true;
	default:
		return false;
	}
}

bool LightmapBuilder::ShapeChanges(UActor* light)
{
	switch (light->LightEffect())
	{
	case LE_Searchlight:
	case LE_SlowWave:
	case LE_FastWave:
	case LE_CloudCast:
	case LE_Shock:
	case LE_Disco:
	case LE_Interference:
	case LE_Rotor:
		return true;
	default:
		return false;
	}
}

// The light manager's square root (Render.dll FLightManager::Init's table,
// 0x10b0225d-0x10b022ce, as SetupLight reads it, 0x10b06681-0x10b0669f, and
// SetupForSurf its fog's, 0x10b076cf-0x10b07720): the root of the value
// with its significand cut to its top 10 bits, a table's float by those
// bits and the exponent's parity, the exponent halved into it
float LightmapBuilder::LightSqrt(float x)
{
	static const std::array<uint32_t, 2048> table = []()
	{
		std::array<uint32_t, 2048> t = {};
		for (int i = 0; i < 1024; i++)
		{
			// The root of 1 + i / 1024 as a float, over 2^64; times the root
			// of 2 for an even exponent, 2 for an odd one
			uint32_t root = std::bit_cast<uint32_t>((float)std::sqrt(1.0 + i / 1024.0)) - 0x20000000u;
			t[i] = std::bit_cast<uint32_t>((float)((double)std::bit_cast<float>(root) * std::sqrt(2.0)));
			t[i + 1024] = std::bit_cast<uint32_t>(std::bit_cast<float>(root) * 2.0f);
		}
		return t;
	}();
	uint32_t bits = std::bit_cast<uint32_t>(x);
	return std::bit_cast<float>(((bits & 0x7f000000u) >> 1) + table[(bits >> 13) & 0x7ff]);
}

// fistp at the x87's rounding: to the nearest, ties to even; past an int's
// range, or a NaN, its integer indefinite, INT_MIN
static int RoundX87(float v)
{
	if (!(v >= -2147483648.0f && v < 2147483648.0f))
		return INT_MIN;
	return (int)std::nearbyint(v);
}

LightmapRect LightmapBuilder::CalcLightRect(UActor* light) const
{
	// The original's SetupLight (Render.dll 0x10b0660e-0x10b06865), in
	// floats, as its x87 is held to 24 bits while it draws
	// (dx-reverse-info/render-dll.md, lighting): from the light's foot on the
	// surface's plane, h under it, |axis| x sqrt(max(0, 1.05 r^2 - h^2))
	// along each of the map's axes, each edge over the map's scale rounded to
	// the nearest texel, the first held at 0 and the last, left out, at the
	// map's size. So a light 1.025 r or more off the plane lights none of the
	// map, and a texel on or past the last edge none, though within the
	// light's radius.
	const vec3 L = light->Location();
	const vec3& O = base;
	const vec3& X = uaxis;
	const vec3& Y = vaxis;
	const vec3& Z = zaxis;
	float h = ((L.y - O.y) * Z.y + (L.z - O.z) * Z.z) + (L.x - O.x) * Z.x;
	float r = light->WorldLightRadius();
	float rr = r * r;
	float reach2 = (float)((double)rr * 1.05) - h * h;
	if (!(reach2 >= 0.0f))
		reach2 = 0.0f;
	float reach = LightSqrt(reach2);

	vec3 foot(L.x - h * Z.x, L.y - h * Z.y, L.z - h * Z.z);
	vec3 d(foot.x - O.x, foot.y - O.y, foot.z - O.z);
	float u = ((d.y * X.y + d.z * X.z) + d.x * X.x) - panX;
	float v = ((d.y * Y.y + d.z * Y.z) + d.x * Y.x) - panY;
	float du = LightSqrt((X.x * X.x + X.y * X.y) + X.z * X.z) * reach;
	float dv = LightSqrt((Y.x * Y.x + Y.y * Y.y) + Y.z * Y.z) * reach;

	LightmapRect rect;
	rect.x0 = std::max(RoundX87((u - du) / uscale), 0);
	rect.y0 = std::max(RoundX87((v - dv) / vscale), 0);
	rect.x1 = std::min(RoundX87((du + u) / uscale), width);
	rect.y1 = std::min(RoundX87((dv + v) / vscale), height);
	return rect;
}

LightmapRect LightmapBuilder::FindLitSpans(UActor* light, Array<LightmapSpan>& spans)
{
	// Each light's setup for the map, where it reaches on it, timed for STAT
	// GLOBAL's Ex, as the original's light manager clocks each light's setup
	// for a surface (Render.dll 0x10b063ae-0x10b06640, 0x10b068c2-
	// 0x10b06b92)
	StatClock setupClock(engine->render->PanelStats.Ex);
	LightmapRect rect = CalcLightRect(light);
	if (rect.Empty())
		return rect;

	// A cylinder light reaches any height: its shape has no radius of its
	// own, the rectangle holds it
	if (width < 2 || light->LightEffect() == LE_Cylinder)
	{
		for (int y = rect.y0; y < rect.y1; y++)
			spans.push_back({ y, rect.x0, rect.x1 });
		return rect;
	}

	// Every other shape is dark past the light's radius: of each row of the
	// rectangle, the texels within it. Each row of texel positions is a
	// line, p(x) = first + x * D, D the step from one texel to the next (the
	// texels are placed between the row's ends, so D is taken over the whole
	// row, not from two neighbours). The texels within the radius are where
	// |p(x) - light|^2 < radius^2; one texel of margin on each side covers
	// the rounding in the positions.
	vec3 lightLocation = light->Location();
	float radius = light->WorldLightRadius();
	float radiusSquared = radius * radius;
	for (int y = rect.y0; y < rect.y1; y++)
	{
		const RowLine& line = rows[y];
		vec3 P = line.first - lightLocation;
		vec3 D = (line.last - line.first) * (1.0f / (width - 1));
		float dd = dot(D, D), pd = dot(P, D), pp = dot(P, P);
		if (!(dd > 0.0f))
		{
			if (pp < radiusSquared)
				spans.push_back({ y, rect.x0, rect.x1 });
			continue;
		}
		float disc = pd * pd - dd * (pp - radiusSquared);
		if (!(disc > 0.0f))
			continue;
		float s = std::sqrt(disc);
		float x0 = std::floor((-pd - s) / dd) - 1.0f;
		float x1 = std::ceil((-pd + s) / dd) + 2.0f;
		int ix0 = (int)std::clamp(x0, (float)rect.x0, (float)rect.x1);
		int ix1 = (int)std::clamp(x1, (float)rect.x0, (float)rect.x1);
		if (ix0 < ix1)
			spans.push_back({ y, ix0, ix1 });
	}
	return rect;
}

void LightmapBuilder::AddLightContributionDX(UActor* light, const LightmapSpan* spans, size_t count, const LightmapRect& lightRect)
{
	// The original's merge (dx-reverse-info/render-dll.md, light maps): a
	// texel's illumination i, its shadow byte (254 lit, a light without
	// shadow bits 127) times the effect's shape, rounded, goes through the
	// light's table -- i x its colour in 65536ths, at most 127 a channel --
	// and is added to the map, each channel held to 127. The colour is
	// GlobalLighting's times its brightness and the level's Brightness. A
	// torch or fire waver or a watery shimmer dims each texel by up to 5%,
	// 20% or 40% (MergeLight, 0x10b03040): i x (1 − amount + amount x a
	// draw) − 0.5, cut down, the draws from the frame's random tables
	// (LightSystem::TickRandoms), the shimmer's its own, taken in turn over
	// the texels of the light's rectangle on the map (CalcLightRect), row by
	// row from 0.
	// The scale held to what an int holds and the product taken in 64 bits:
	// a LevelInfo Brightness of 128 or more overflowed i x scale, and one
	// past about 32768 the conversion itself
	vec3 scale = GetLightColorDX(light) * 65536.0f;
	int64_t scaleR = (int64_t)std::clamp(std::floor(scale.r), 0.0f, 2147483520.0f);
	int64_t scaleG = (int64_t)std::clamp(std::floor(scale.g), 0.0f, 2147483520.0f);
	int64_t scaleB = (int64_t)std::clamp(std::floor(scale.b), 0.0f, 2147483520.0f);

	float waver = 0.0f;
	const float* randoms = engine->Level->Light.Randoms;
	switch (light->LightEffect())
	{
	case LE_TorchWaver: waver = 0.05f; break;
	case LE_FireWaver: waver = 0.2f; break;
	case LE_WateryShimmer: waver = 0.4f; randoms = engine->Level->Light.ShimmerRandoms; break;
	}

	const LightmapRect& rect = lightRect;
	int rectWidth = rect.x1 - rect.x0;

	// A light over few texels, each worked out from its illumination as it
	// comes: the table below would cost it more than it saves
	size_t lightTexels = 0;
	for (size_t s = 0; s < count; s++)
		lightTexels += spans[s].x1 - spans[s].x0;
	if (lightTexels < 256)
	{
		for (size_t s = 0; s < count; s++)
		{
			const LightmapSpan& span = spans[s];
			const float* src = illuminationmap.data() + span.y * width + span.x0;
			vec3* dest = lightcolors.data() + span.y * width + span.x0;
			int index = (span.y - rect.y0) * rectWidth + (span.x0 - rect.x0);
			for (int x = span.x0; x < span.x1; x++, src++, dest++, index++)
			{
				int i = std::clamp((int)(*src + 0.5f), 0, 255);
				if (waver != 0.0f)
					i = std::max((int)(i * (1.0f - waver + waver * randoms[index & 255]) - 0.5f), 0);
				dest->r = std::min(dest->r + (float)std::min<int64_t>((i * scaleR) >> 16, 127), 127.0f);
				dest->g = std::min(dest->g + (float)std::min<int64_t>((i * scaleG) >> 16, 127), 127.0f);
				dest->b = std::min(dest->b + (float)std::min<int64_t>((i * scaleB) >> 16, 127), 127.0f);
			}
		}
		return;
	}

	// Over more, the light's table: what a texel of each illumination it can
	// take adds to each channel, made once and read from then on. Each of a
	// texel's casts between the integer and floating-point registers made the
	// Xbox 360's core wait on memory, four a texel, where a light took 1.6%
	// of Area 51's bunker's frame: now the casts to whole numbers are stored
	// a run of eight at a time before any is read back (CastsStored), and the
	// casts back are the table's (WholeFloat), the same values. A dimmed
	// texel's illumination stays under 256, its draw at most 1.
	float addR[256], addG[256], addB[256];
	for (int i = 0; i < 256; i++)
	{
		addR[i] = WholeFloat[(int)std::min<int64_t>((i * scaleR) >> 16, 127)];
		addG[i] = WholeFloat[(int)std::min<int64_t>((i * scaleG) >> 16, 127)];
		addB[i] = WholeFloat[(int)std::min<int64_t>((i * scaleB) >> 16, 127)];
	}

	for (size_t s = 0; s < count; s++)
	{
		const LightmapSpan& span = spans[s];
		const float* src = illuminationmap.data() + span.y * width + span.x0;
		vec3* dest = lightcolors.data() + span.y * width + span.x0;
		int index = (span.y - rect.y0) * rectWidth + (span.x0 - rect.x0);
		int texels = span.x1 - span.x0;
		for (int x = 0; x < texels; x += 8)
		{
			int run = std::min(8, texels - x);
			int32_t whole[8];
			int lit[8];
			for (int k = 0; k < run; k++)
				whole[k] = (int32_t)(src[x + k] + 0.5f);
			CastsStored();
			for (int k = 0; k < run; k++)
				lit[k] = std::clamp((int)whole[k], 0, 255);
			if (waver != 0.0f)
			{
				for (int k = 0; k < run; k++)
					whole[k] = (int32_t)(WholeFloat[lit[k]] * (1.0f - waver + waver * randoms[(index + x + k) & 255]) - 0.5f);
				CastsStored();
				for (int k = 0; k < run; k++)
					lit[k] = std::max((int)whole[k], 0);
			}
			for (int k = 0; k < run; k++)
			{
				vec3& texel = dest[x + k];
				int i = lit[k];
				if (i < 256)
				{
					texel.r = std::min(texel.r + addR[i], 127.0f);
					texel.g = std::min(texel.g + addG[i], 127.0f);
					texel.b = std::min(texel.b + addB[i], 127.0f);
				}
				else
				{
					texel.r = std::min(texel.r + (float)std::min<int64_t>((i * scaleR) >> 16, 127), 127.0f);
					texel.g = std::min(texel.g + (float)std::min<int64_t>((i * scaleG) >> 16, 127), 127.0f);
					texel.b = std::min(texel.b + (float)std::min<int64_t>((i * scaleB) >> 16, 127), 127.0f);
				}
			}
		}
	}
}

vec3 LightmapBuilder::GetLightColorDX(UActor* light)
{
	vec3 color;
	float brightness = GlobalLighting(light, light->LightBrightness() * (1.0f / 255.0f), &color);
	return color * (brightness * light->Level()->Brightness());
}

float LightmapBuilder::GlobalLighting(UActor* light, float brightness, vec3* color)
{
	if (color)
		*color = FGetHSV(light->LightHue(), light->LightSaturation(), 255);

	double time = light->Level()->TimeSeconds();
	switch (light->LightType())
	{
	case LT_None:
		brightness = 0.0f;
		break;
	case LT_Pulse:
	case LT_SubtlePulse:
	{
		// 35 turns a second over the period, from the phase's 256ths of a turn
		double turns = time * 35.0 / std::max((int)light->LightPeriod(), 1) + light->LightPhase() * (1.0 / 256.0);
		float wave = (float)std::sin((turns - std::floor(turns)) * (2.0 * 3.14159265358979));
		brightness *= light->LightType() == LT_Pulse ? 0.6f + 0.39f * wave : 0.9f + 0.09f * wave;
		break;
	}
	case LT_Blink:
	{
		// Out when its turn count is odd (Render.dll 0x10b05a90): 35 turns
		// a second in 65536ths over the period plus one, from the phase's
		// 256ths of a turn, truncated. Taken at the level's time of the
		// lights' last step (LightSystem::Tick), where the original's takes it
		// each frame. In doubles, by choice, the level's time too
		// (LightSystem::AdvanceLevelTime): the original's x87 is held to 24
		// bits while it draws (URender::PreRender's appEnableFastMath), so
		// from 2^24 on its count is even and its light stays lit, some 7.3 s
		// x (the period + 1) into the level (docs/NATIVES.md, lighting)
		double count = engine->Level->Light.StepLevelTime * 2293760.0 / (double)(light->LightPeriod() + 1) +
			(double)(light->LightPhase() * 256);
		if ((int64_t)count & 1)
			brightness = 0.0f;
		break;
	}
	case LT_Strobe:
		// Out at every other step of the lights (LightSystem::Tick), every
		// strobe together, where the original's one switch turns over each
		// frame a strobe is lit at a new level time (Render.dll 0x10b05b30)
		if (engine->Level->Light.Steps & 1)
			brightness = 0.0f;
		break;
	case LT_Flicker:
		// The light's draw at the lights' last step (LightSystem::BeginFrame):
		// out below one half, else that much of the brightness (Render.dll
		// 0x10b05af0)
		brightness = light->Light.FlickerValue >= 0.5f ? brightness * light->Light.FlickerValue : 0.0f;
		break;
	case LT_TexturePaletteOnce:
	case LT_TexturePaletteLoop:
	{
		// The skin's palette gives the colour, its direction, and the
		// brightness, (2 red + 3 green + blue) / 1536 x 2.8 of it: through the
		// palette over the light's life once, or at 35 turns a second over the
		// period
		UTexture* skin = light->Skin();
		UPalette* palette = skin ? skin->Palette() : nullptr;
		if (!palette || palette->Colors.empty())
			break;
		int index;
		if (light->LightType() == LT_TexturePaletteOnce)
		{
			float lifeSpan = light->Class->GetDefaultObject<UActor>()->LifeSpan();
			float t = lifeSpan != 0.0f ? std::clamp(1.0f - light->LifeSpan() / lifeSpan, 0.0f, 1.0f) : 0.0f;
			index = (int)std::floor(t * 255.0f);
		}
		else
		{
			// The phase is added in whole turns, which the byte drops, and the
			// turn's 256ths are taken modulo 255: the phase changes nothing and
			// the last entry never shows, as in the original (Render.dll
			// 0x10b05d40)
			double turns = time * 35.0 / std::max((int)light->LightPeriod(), 1) + light->LightPhase();
			index = (uint8_t)(int64_t)(turns * 256.0) % 255;
		}
		// R, G, B, A in memory: the word's value little endian (UPalette.h)
		uint32_t c = LittleEndian(palette->Colors[std::min(index, (int)palette->Colors.size() - 1)]);
		vec3 rgb((float)(c & 0xff), (float)((c >> 8) & 0xff), (float)((c >> 16) & 0xff));
		if (color)
		{
			float len2 = dot(rgb, rgb);
			*color = len2 > 0.0f ? rgb / std::sqrt(len2) : vec3(0.0f);
		}
		brightness *= (2.0f * rgb.r + 3.0f * rgb.g + rgb.b) * (2.8f / 1536.0f);
		break;
	}
	}
	return std::clamp(brightness, 0.0f, 1.0f);
}

void LightmapBuilder::CalcRowLines(Coords MapCoords, const LightMapIndex& lmindex)
{
	// Allow optimizer to move them into registers
	int width = this->width;
	int height = this->height;

	float UDot = dot(MapCoords.XAxis, MapCoords.Origin);
	float VDot = dot(MapCoords.YAxis, MapCoords.Origin);
	float LMUPan = UDot + lmindex.PanX - 0.5f * lmindex.UScale;
	float LMVPan = VDot + lmindex.PanY - 0.5f * lmindex.VScale;
	float LMUMult = 1.0f / lmindex.UScale;
	float LMVMult = 1.0f / lmindex.VScale;

	vec3 p[3] =
	{
		MapCoords.Origin,
		MapCoords.Origin + MapCoords.XAxis,
		MapCoords.Origin + MapCoords.YAxis
	};

	vec2 uv[3];
	for (int j = 0; j < 3; j++)
	{
		uv[j] =
		{
			(dot(MapCoords.XAxis, p[j]) - LMUPan) * LMUMult,
			(dot(MapCoords.YAxis, p[j]) - LMVPan) * LMVMult
		};
	}

	float leftDX = uv[2].x - uv[0].x;
	float leftDY = uv[2].y - uv[0].y;
	float leftStep = leftDX / leftDY;
	float rightDX = uv[2].x - uv[1].x;
	float rightDY = uv[2].y - uv[1].y;
	float rightStep = rightDX / rightDY;

	// Deus Ex lights texel i at its centre, Pan.X + i * UScale along U, as
	// its Render.dll does and where the devices draw it (TexelLocation takes
	// i + 0.5 in the row's texel coordinate); along V, the row's centre.
	for (int y = 0; y < height; y++)
	{
		float x0 = uv[0].x + leftStep * (y + 0.5f - uv[0].y);
		float x1 = uv[1].x + rightStep * (y + 0.5f - uv[1].y);
		float t0 = (y + 0.5f - uv[0].y) / leftDY;
		float t1 = (y + 0.5f - uv[1].y) / rightDY;
		vec3 p0 = mix(p[0], p[2], t0);
		vec3 p1 = mix(p[1], p[2], t1);
		if (x1 < x0)
		{
			std::swap(x0, x1);
			std::swap(p0, p1);
		}

		RowLine& line = rows[y];
		line.p0 = p0;
		line.p1 = p1;
		line.x0 = x0;
		line.x1 = x1;
		line.first = TexelLocation(line, 0);
		line.last = TexelLocation(line, width - 1);
	}
}

void LightmapBuilder::CalcWorldLocations(const LightmapRect& rect)
{
	for (int y = rect.y0; y < rect.y1; y++)
	{
		const RowLine& line = rows[y];
		vec3* dest = &points[y * width];
		for (int i = rect.x0; i < rect.x1; i++)
			dest[i] = TexelLocation(line, i);
	}
}
