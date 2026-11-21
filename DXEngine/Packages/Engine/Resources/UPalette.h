#pragma once

#include "Packages/Core/UObject.h"

class UPalette : public UObject
{
public:
	using UObject::UObject;

	void Load(ObjectStream* stream) override;
	void Save(PackageStreamWriter* stream) override;

	// Its colours as the package stores them and the devices take them (as
	// TextureColor): each a word whose bytes are R, G, B, A in memory,
	// whatever the machine's byte order. A word's value is the package's,
	// little endian: code that reads one or makes one by shifts goes through
	// LittleEndian (Utils/ByteOrder.h), or a big-endian machine's red is
	// its alpha.
	Array<uint32_t> Colors;

	//TypedScriptArray<void*> Colors() { return DynamicArray<void*>(PropOffsets_Palette.Colors); } // native

	uint8_t FindBestColor(const Color& color) const;
};
