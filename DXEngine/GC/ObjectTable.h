#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class UObject;

// The original's object table (GObjObjects), the order foreach AllObjects
// walks: each object made takes the slot last freed, else a new one at the
// end (UObject::AddObject, Core.dll 0x10157830); one destroyed frees its
// slot, a collection's in the slots' order, as its PurgeGarbage deletes them
// (0x101581f0). A class's defaults, raw data in the original, take none.
class ObjectTable
{
public:
	static int32_t Add(UObject* obj);
	static void Remove(int32_t index);
	// An object the original deletes at once, freed here at the next
	// collection: its slot goes now.
	static void Release(UObject* obj);

	// A collection's sweep: the slots it frees go back once it is done, the
	// lowest first, so the next object made takes the highest.
	static void BeginSweep();
	static void EndSweep();

	static size_t Size() { return Objects().size(); }
	static UObject* At(size_t index) { return Objects()[index]; }

	// No slot for the objects made while one lives (a class's defaults).
	struct NoSlot
	{
		NoSlot() { suppressed++; }
		~NoSlot() { suppressed--; }
	};

private:
	static std::vector<UObject*>& Objects();
	static std::vector<int32_t>& Available();
	static std::vector<int32_t>& Swept();
	static int suppressed;
	static bool sweeping;
};
