#pragma once

#include "UBitmap.h"

class UTexture : public UBitmap
{
public:
	using UBitmap::UBitmap;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

	// The render device caches a texture by its address: the collection
	// flushes it (Engine::CollectGarbage) before another can take the place.
	void OnGCDestroy() override;

	UTexture* GetAnimTexture() { return AnimCurrent() ? AnimCurrent() : this; }

	int GetAnimTextureCount()
	{
		// A chain that enters a ring leaving out its first texture never
		// comes back: the walk stops at 2,048 (a mod's animation at most)
		int count = 1;
		UTexture* cur = AnimNext();
		while (cur && cur != this && count < 2048)
		{
			cur = cur->AnimNext();
			count++;
		}
		return count;
	}

	// Called each frame the texture is drawn, with the time since the last.
	virtual void Update(float elapsed);
	// One step, as the original's UTexture::Tick paces them: an animated
	// texture's next frame, a fractal texture's next image.
	virtual void UpdateFrame();
	// Once, before the first step: what the original sets up as it loads.
	virtual void Prepare() {}

	TextureFormat UsedFormat = TextureFormat::P8;
	// The mips drawn are UsedMipmaps alone, moved there from the package's
	// uncompressed or compressed set as the texture loads, which is left
	// empty: a copy held every texture's drawn mips twice, as the original's
	// one Mips and CompMips do not (the Xbox 360's memory short, bugs.md
	// ENG.62). Uncompressed() and Compressed() are the package's two sets
	// wherever they are held.
	Array<UnrealMipmap> UsedMipmaps, UncompressedMipmaps, CompressedMipmaps;
	bool UsedIsCompressed = false;
	const Array<UnrealMipmap>& Uncompressed() const { return UsedIsCompressed ? UncompressedMipmaps : UsedMipmaps; }
	const Array<UnrealMipmap>& Compressed() const { return UsedIsCompressed ? UsedMipmaps : CompressedMipmaps; }
	bool TextureModified = false;
	// The change, for the draw that takes it (TextureModified cleared)
	bool TakeChange();
	int RealtimeChangeCount = 0;

	int FrameCounter = -1;
	// The textures' clock: the real seconds, which the original's viewport
	// takes as it locks for each frame (Engine.dll UViewport::Lock) and hands
	// every texture it draws
	static double ClockNow();
	// The clock at the texture's last update: it steps by the time since, as
	// the original's InternalTime has it, however often it is drawn, from the
	// time it was made or loaded (UBitmap's constructor, UTexture::PostLoad)
	double LastUpdateTime = ClockNow();

	bool Prepared = false;
	float FrameTime = 0.0f;

	uint32_t PolyFlags()
	{
		// UE1 has this as a native uint32_t that is declared in unreal script as bitfield booleans.
		BitfieldBool flagsBool = bInvisible();
		return *flagsBool.Ptr;
	}

	float& Accumulator() { return Value<float>(PropOffsets_Texture.Accumulator); }
	float& Alpha() { return Value<float>(PropOffsets_Texture.Alpha); }
	UTexture*& AnimCurrent() { return Value<UTexture*>(PropOffsets_Texture.AnimCurrent); }
	UTexture*& AnimNext() { return Value<UTexture*>(PropOffsets_Texture.AnimNext); }
	UTexture*& BumpMap() { return Value<UTexture*>(PropOffsets_Texture.BumpMap); }
	uint8_t& CompFormat() { return Value<uint8_t>(PropOffsets_Texture.CompFormat); }
	TypedScriptArray<int32_t> CompMips() { return DynamicArray<int32_t>(PropOffsets_Texture.CompMips); } // native
	UTexture*& DetailTexture() { return Value<UTexture*>(PropOffsets_Texture.DetailTexture); }
	float& Diffuse() { return Value<float>(PropOffsets_Texture.Diffuse); }
	float& DrawScale() { return Value<float>(PropOffsets_Texture.DrawScale); }
	USound*& FootstepSound() { return Value<USound*>(PropOffsets_Texture.FootstepSound); }
	float& Friction() { return Value<float>(PropOffsets_Texture.Friction); }
	USound*& HitSound() { return Value<USound*>(PropOffsets_Texture.HitSound); }
	uint8_t& LODSet() { return Value<uint8_t>(PropOffsets_Texture.LODSet); }

	// The first of UsedMipmaps a frame draws: the client's level for its
	// LODSet, at most 3 and never past the last mip (UTexture::Lock).
	int DetailLOD();
	// The top P8 mip a fractal texture reads of another: the one drawn, a
	// frame's as it animates, or beside the DXT1 mips drawn the P8 ones;
	// none in another format.
	const UnrealMipmap* P8Mip() const;
	UTexture*& MacroTexture() { return Value<UTexture*>(PropOffsets_Texture.MacroTexture); }
	float& MaxFrameRate() { return Value<float>(PropOffsets_Texture.MaxFrameRate); }
	float& MinFrameRate() { return Value<float>(PropOffsets_Texture.MinFrameRate); }
	float& MipMult() { return Value<float>(PropOffsets_Texture.MipMult); }
	TypedScriptArray<int32_t> Mips() { return DynamicArray<int32_t>(PropOffsets_Texture.Mips); } // native
	uint8_t& PrimeCount() { return Value<uint8_t>(PropOffsets_Texture.PrimeCount); }
	uint8_t& PrimeCurrent() { return Value<uint8_t>(PropOffsets_Texture.PrimeCurrent); }
	float& Specular() { return Value<float>(PropOffsets_Texture.Specular); }
	BitfieldBool bAutoUPan() { return BoolValue(PropOffsets_Texture.bAutoUPan); }
	BitfieldBool bAutoVPan() { return BoolValue(PropOffsets_Texture.bAutoVPan); }
	BitfieldBool bBigWavy() { return BoolValue(PropOffsets_Texture.bBigWavy); }
	BitfieldBool bCloudWavy() { return BoolValue(PropOffsets_Texture.bCloudWavy); }
	BitfieldBool bDirtyShadows() { return BoolValue(PropOffsets_Texture.bDirtyShadows); }
	BitfieldBool bEnvironment() { return BoolValue(PropOffsets_Texture.bEnvironment); }
	BitfieldBool bFakeBackdrop() { return BoolValue(PropOffsets_Texture.bFakeBackdrop); }
	BitfieldBool bGouraud() { return BoolValue(PropOffsets_Texture.bGouraud); }
	BitfieldBool bHasComp() { return BoolValue(PropOffsets_Texture.bHasComp); }
	BitfieldBool bHighColorQuality() { return BoolValue(PropOffsets_Texture.bHighColorQuality); }
	BitfieldBool bHighLedge() { return BoolValue(PropOffsets_Texture.bHighLedge); }
	BitfieldBool bHighShadowDetail() { return BoolValue(PropOffsets_Texture.bHighShadowDetail); }
	BitfieldBool bHighTextureQuality() { return BoolValue(PropOffsets_Texture.bHighTextureQuality); }
	BitfieldBool bInvisible() { return BoolValue(PropOffsets_Texture.bInvisible); }
	BitfieldBool bLowShadowDetail() { return BoolValue(PropOffsets_Texture.bLowShadowDetail); }
	BitfieldBool bMasked() { return BoolValue(PropOffsets_Texture.bMasked); }
	BitfieldBool bMirrored() { return BoolValue(PropOffsets_Texture.bMirrored); }
	BitfieldBool bModulate() { return BoolValue(PropOffsets_Texture.bModulate); }
	BitfieldBool bNoMerge() { return BoolValue(PropOffsets_Texture.bNoMerge); }
	BitfieldBool bNoSmooth() { return BoolValue(PropOffsets_Texture.bNoSmooth); }
	BitfieldBool bNotSolid() { return BoolValue(PropOffsets_Texture.bNotSolid); }
	BitfieldBool bParametric() { return BoolValue(PropOffsets_Texture.bParametric); }
	BitfieldBool bPortal() { return BoolValue(PropOffsets_Texture.bPortal); }
	BitfieldBool bRealtime() { return BoolValue(PropOffsets_Texture.bRealtime); }
	BitfieldBool bRealtimeChanged() { return BoolValue(PropOffsets_Texture.bRealtimeChanged); }
	BitfieldBool bSemisolid() { return BoolValue(PropOffsets_Texture.bSemisolid); }
	BitfieldBool bSmallWavy() { return BoolValue(PropOffsets_Texture.bSmallWavy); }
	BitfieldBool bSpecialLit() { return BoolValue(PropOffsets_Texture.bSpecialLit); }
	BitfieldBool bTransparent() { return BoolValue(PropOffsets_Texture.bTransparent); }
	BitfieldBool bTwoSided() { return BoolValue(PropOffsets_Texture.bTwoSided); }
	BitfieldBool bUnlit() { return BoolValue(PropOffsets_Texture.bUnlit); }
	BitfieldBool bWaterWavy() { return BoolValue(PropOffsets_Texture.bWaterWavy); }
	BitfieldBool bX2() { return BoolValue(PropOffsets_Texture.bX2); }
	BitfieldBool bX3() { return BoolValue(PropOffsets_Texture.bX3); }
	BitfieldBool bX4() { return BoolValue(PropOffsets_Texture.bX4); }
	BitfieldBool bX5() { return BoolValue(PropOffsets_Texture.bX5); }
	BitfieldBool bX6() { return BoolValue(PropOffsets_Texture.bX6); }
	BitfieldBool bX7() { return BoolValue(PropOffsets_Texture.bX7); }
};
