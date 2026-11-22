
#include "Precomp.h"
#include "GC/ObjectTable.h"
#include <algorithm>
#include "Packages/Core/UObject.h"

int ObjectTable::suppressed = 0;
bool ObjectTable::sweeping = false;

// Never freed: an object destroyed as the program ends still finds them.
std::vector<UObject*>& ObjectTable::Objects()
{
	static std::vector<UObject*>* objects = new std::vector<UObject*>();
	return *objects;
}

std::vector<int32_t>& ObjectTable::Available()
{
	static std::vector<int32_t>* available = new std::vector<int32_t>();
	return *available;
}

std::vector<int32_t>& ObjectTable::Swept()
{
	static std::vector<int32_t>* swept = new std::vector<int32_t>();
	return *swept;
}

int32_t ObjectTable::Add(UObject* obj)
{
	if (suppressed)
		return -1;
	std::vector<UObject*>& objects = Objects();
	std::vector<int32_t>& available = Available();
	int32_t index;
	if (!available.empty())
	{
		index = available.back();
		available.pop_back();
	}
	else
	{
		index = (int32_t)objects.size();
		objects.push_back(nullptr);
	}
	objects[index] = obj;
	return index;
}

void ObjectTable::Remove(int32_t index)
{
	if (index < 0)
		return;
	Objects()[index] = nullptr;
	if (sweeping)
		Swept().push_back(index);
	else
		Available().push_back(index);
}

void ObjectTable::Release(UObject* obj)
{
	Remove(obj->ObjectTableIndex);
	obj->ObjectTableIndex = -1;
}

void ObjectTable::BeginSweep()
{
	sweeping = true;
}

void ObjectTable::EndSweep()
{
	sweeping = false;
	std::vector<int32_t>& swept = Swept();
	std::sort(swept.begin(), swept.end());
	std::vector<int32_t>& available = Available();
	available.insert(available.end(), swept.begin(), swept.end());
	swept.clear();
}
