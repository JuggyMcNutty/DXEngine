
#include "Precomp.h"
#include <chrono>
#include "Utils/Logger.h"
#include "UTexture.h"
#include "Engine.h"
#include "Packages/Engine/UDXEngineClient.h"
#include <algorithm>

void UTexture::Load(ObjectStream* stream)
{
	UBitmap::Load(stream);

	int mipsCount = stream->ReadUInt8();
	UncompressedMipmaps.resize(mipsCount);
	for (UnrealMipmap& mipmap : UncompressedMipmaps)
	{
		// The mip's skip offset, unused: its data a lazy array, the offset
		// from version 62 on, as the original's FMipmap reads it (Engine.dll
		// 0x103f0d80, the lazy array's 0x10371140), a compressed mip's alike
		if (stream->GetVersion() > 61)
			stream->ReadInt32();
		// Its bytes held to what the object has left before they are
		// allocated, a guard of ours (bugs.md PKG.61): a sound file holds
		// every byte it counts
		int bytes = stream->ReadIndex();
		if (bytes < 0 || (uint32_t)bytes > stream->Remaining())
			Exception::Throw("Texture " + Name.ToString() + " has a mip of " + std::to_string(bytes) + " bytes");
		mipmap.Data.resize(bytes);
		stream->ReadBytes(mipmap.Data.data(), bytes);
		mipmap.Width = stream->ReadUInt32();
		mipmap.Height = stream->ReadUInt32();
		mipmap.UBits = stream->ReadUInt8();
		mipmap.VBits = stream->ReadUInt8();

		// The data held to the mip's size in its format: the uploads read
		// Width by Height, and a hand-made texture's shorter data was read
		// past (every stock mip holds its size); the rest black
		size_t needed = 0;
		uint64_t w = mipmap.Width, h = mipmap.Height;
		uint8_t format = HasProperty("Format") ? GetByte("Format") : 0;
		switch (format)
		{
		case 0: needed = w * h; break;              // TEXF_P8
		case 1: case 5: needed = w * h * 4; break;  // TEXF_RGBA7 (32-bit light maps), TEXF_RGBA8
		case 2: needed = w * h * 2; break;          // TEXF_RGB16
		case 3: needed = ((w + 3) / 4) * ((h + 3) / 4) * 8; break; // TEXF_DXT1
		case 4: needed = w * h * 3; break;          // TEXF_RGB8
		default: break;
		}
		if (needed > (size_t)1 << 30)
			Exception::Throw("Texture " + Name.ToString() + " has a mip of " + std::to_string(w) + " by " + std::to_string(h));
		if (mipmap.Data.size() < needed)
		{
			// An empty mip is a procedural texture's (fire, scripted, wet, ice:
			// the effects fill theirs at run time), padded without a word
			if (!mipmap.Data.empty())
				LogMessage("Texture " + Name.ToString() + ": a mip of " + std::to_string(w) + " by " + std::to_string(h) + " holds " + std::to_string(mipmap.Data.size()) + " of " + std::to_string(needed) + " bytes");
			mipmap.Data.resize(needed, 0);
		}
	}

	bool compressed = false;
	if (HasProperty("bHasComp") && GetBool("bHasComp"))
	{
		mipsCount = stream->ReadUInt8();
		CompressedMipmaps.resize(mipsCount);
		for (UnrealMipmap& mipmap : CompressedMipmaps)
		{
			if (stream->GetVersion() > 61)
				stream->ReadInt32(); // its skip offset
			int bytes = stream->ReadIndex();
			if (bytes < 0 || (uint32_t)bytes > stream->Remaining())
				Exception::Throw("Texture " + Name.ToString() + " has a mip of " + std::to_string(bytes) + " bytes");
			mipmap.Data.resize(bytes);
			stream->ReadBytes(mipmap.Data.data(), bytes);
			mipmap.Width = stream->ReadUInt32();
			mipmap.Height = stream->ReadUInt32();
			mipmap.UBits = stream->ReadUInt8();
			mipmap.VBits = stream->ReadUInt8();
		}

		// The original's UTexture::Lock (Engine.dll 0x103ecc90) draws the
		// compressed mips only when they are DXT1, which every device here
		// draws; else the others.
		compressed = GetByte("CompFormat") == (uint8_t)TextureFormat::BC1 && !CompressedMipmaps.empty();
	}

	int format = compressed ? GetByte("CompFormat") : GetByte("Format");
	UsedIsCompressed = compressed;
	Array<UnrealMipmap>& drawn = compressed ? CompressedMipmaps : UncompressedMipmaps;
	UsedMipmaps = std::move(drawn);
	drawn.clear();
	if (format <= (int)TextureFormat::BGRA8)
	{
		UsedFormat = (TextureFormat)format;
	}
	else
	{
		UsedFormat = TextureFormat::Unknown;
		LogMessage("Texture " + Name.ToString() + ": format " + std::to_string(format) + " is none Deus Ex has; drawn white");
	}
}

// Whether the texture changed since a draw last took its change, which
// this draw takes: the device makes its one copy of the texture again for
// it, and the frame's other draws take that copy, as the original's
// UTexture::Lock hands the texture's bRealtimeChanged to the lock that
// finds it and clears it (Engine.dll 0x103ecc90), D3DDrv making a changed
// texture again once
bool UTexture::TakeChange()
{
	bool changed = TextureModified;
	TextureModified = false;
	return changed;
}

// Engine.dll UTexture::Lock (0x103ecc90), a frame's texture locked with no
// LOD of its own: the client's TextureLODSet for the texture's LODSet,
// raised to the render device's RecommendedLOD (D3DDrv leaves it 0), held to
// 3 and to the last mip.
int UTexture::DetailLOD()
{
	if (!engine || !engine->client || UsedMipmaps.empty())
		return 0;
	int lod = engine->client->DetailLevel(LODSet());
	return std::max(std::min({ lod, 3, (int)UsedMipmaps.size() - 1 }), 0);
}

const UnrealMipmap* UTexture::P8Mip() const
{
	if (UsedFormat == TextureFormat::P8)
		return UsedMipmaps.empty() ? nullptr : &UsedMipmaps.front();
	if (const_cast<UTexture*>(this)->Format() == (uint8_t)TextureFormat::P8 && !Uncompressed().empty())
		return &Uncompressed().front();
	return nullptr;
}

void UTexture::Save(PackageStreamWriter* stream)
{
	UBitmap::Save(stream);

	// A parametric texture's pixels are made at run time (a fire's, a wet
	// texture's): its mips are saved with their sizes and no bytes, as every
	// stock package holds them, not the live pixels of the moment
	bool parametric = HasProperty("bParametric") && GetBool("bParametric");
	stream->WriteUInt8((uint8_t)Uncompressed().size());
	for (const UnrealMipmap& mipmap : Uncompressed())
	{
		if (stream->GetVersion() > 61)
			stream->BeginSkipOffset();
		int bytes = parametric ? 0 : (int)mipmap.Data.size();
		stream->WriteIndex(bytes);
		stream->WriteBytes(mipmap.Data.data(), bytes);
		if (stream->GetVersion() > 61)
			stream->EndSkipOffset();
		stream->WriteUInt32(mipmap.Width);
		stream->WriteUInt32(mipmap.Height);
		stream->WriteUInt8(mipmap.UBits);
		stream->WriteUInt8(mipmap.VBits);
	}

	if (HasProperty("bHasComp") && GetBool("bHasComp"))
	{
		stream->WriteUInt8((uint8_t)Compressed().size());
		for (const UnrealMipmap& mipmap : Compressed())
		{
			if (stream->GetVersion() > 61)
				stream->BeginSkipOffset();
			stream->WriteIndex((int)mipmap.Data.size());
			stream->WriteBytes(mipmap.Data.data(), (int)mipmap.Data.size());
			if (stream->GetVersion() > 61)
				stream->EndSkipOffset();
			stream->WriteUInt32(mipmap.Width);
			stream->WriteUInt32(mipmap.Height);
			stream->WriteUInt8(mipmap.UBits);
			stream->WriteUInt8(mipmap.VBits);
		}
	}
}

double UTexture::ClockNow()
{
	static const auto start = std::chrono::steady_clock::now();
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// The original steps a texture from its Update, at most once a frame that
// draws it (UTexture::Tick): PrimeCount steps the first time, then a step a
// frame with no MaxFrameRate, else one once 1/MaxFrameRate has built up, the
// excess kept up to 1/MinFrameRate. With no MaxFrameRate a step comes at
// most 60 times a second here, as at the original's 60 frames.
void UTexture::Update(float elapsed)
{
	if (!Prepared)
	{
		Prepared = true;
		Prepare();
	}

	while (PrimeCurrent() < PrimeCount())
	{
		PrimeCurrent()++;
		UpdateFrame();
	}

	if (MaxFrameRate() == 0.0f)
	{
		const float step = 1.0f / 60.0f;
		FrameTime += elapsed;
		if (FrameTime >= step)
		{
			FrameTime = std::min(FrameTime - step, step);
			UpdateFrame();
		}
		return;
	}

	float minInterval = 1.0f / clamp(MaxFrameRate(), 0.01f, 100.0f);
	float maxInterval = 1.0f / clamp(MinFrameRate(), 0.01f, 100.0f);
	Accumulator() += elapsed;
	if (Accumulator() < minInterval)
		return;
	UpdateFrame();
	if (Accumulator() >= maxInterval)
		Accumulator() = std::min(Accumulator() - maxInterval, maxInterval);
	else
		Accumulator() = 0.0f;
}

void UTexture::UpdateFrame()
{
	// Loop textures
	UTexture* cur = AnimCurrent();
	if (!cur) cur = this;
	cur = cur->AnimNext();
	if (!cur) cur = this;
	AnimCurrent() = cur;
}

void UTexture::OnGCDestroy()
{
	if (engine)
		engine->GarbageTextureDied = true;
	UBitmap::OnGCDestroy();
}
