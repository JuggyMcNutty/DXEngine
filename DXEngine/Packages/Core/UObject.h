#pragma once

#include "Package/ObjectStream.h"
#include "Package/PackageStream.h"
#include "Math/vec.h"
#include "Math/mat.h"
#include "Math/rotator.h"
#include "Math/scale.h"
#include "Math/coords.h"
#include "PropertyOffsets.h"
#include "GC/GC.h"
#include <set>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>

class UObject;
class UClass;
class UProperty;
class Package;
class Frame;
enum class EventName;

enum UnrealPropertyType
{
	UPT_Invalid,
	UPT_Byte,
	UPT_Int,
	UPT_Bool,
	UPT_Float,
	UPT_Object,
	UPT_Name,
	UPT_String,
	UPT_Class,
	UPT_Array,
	UPT_Struct,
	UPT_Vector,
	UPT_Rotator,
	UPT_Str,
	UPT_Map,
	UPT_FixedArray
};

enum UnrealUPropertyStruct
{
	UPS_Invalid,
	UPS_Vector,
	UPS_Matrix,
	UPS_Plane,
	UPS_Sphere,
	UPS_Scale,
	UPS_Coords,
	UPS_ModelCoords,
	UPS_Rotator,
	UPS_Box,
	UPS_Color,
	UPS_Palette,
	UPS_Mipmap,
	UPS_PointRegion
};

enum CSGOper
{
	CSG_Active,
	CSG_Add,
	CSG_Sub,
	CSG_Intersect,
	CSG_Deintersect
};

struct PropertyHeader
{
	UnrealPropertyType type;
	int arrayIndex = 0;
	bool boolValue = false;
	NameString structName;
	int size = 0;
};

struct BoundingBox
{
	vec3* Min;
	vec3* Max;
	uint8_t IsValid;
};

struct BoundingVolume : BoundingBox
{
	vec4* Sphere; // Plane is a vec4
};

class Color
{
public:
	uint8_t R, G, B, A;
};

inline bool operator==(const Color& a, const Color& b) { return a.R == b.R && a.G == b.G && a.B == b.B && a.A == b.A; }
inline bool operator!=(const Color& a, const Color& b) { return a.R != b.R || a.G != b.G || a.B != b.B || a.A != b.A; }

struct IpAddr
{
	int32_t Addr;
	int32_t Port;
};

class ObjectDelayLoad
{
public:
	ObjectDelayLoad(Package* package, int index, NameString objName, UClass* cls, UObject* outer) : package(package), Index(index), ObjName(objName), Class(cls), Outer(outer) {}

	Package* package = nullptr;
	int Index = 0;
	NameString ObjName;
	UClass* Class = nullptr;
	UObject* Outer = nullptr;
};

struct BitfieldBool
{
	uint32_t* Ptr;
	uint32_t Mask;

	bool Get() const
	{
		return ((*Ptr) & Mask) != 0;
	}

	void Set(bool value)
	{
		if (value)
			(*Ptr) |= Mask;
		else
			(*Ptr) &= ~Mask;
	}

	operator bool() const { return Get(); }
	BitfieldBool& operator=(bool v) { Set(v); return *this; }
};

// Provides a view for fixed-size array properties
template <typename T, size_t n>
class FixedArrayView
{
public:
	FixedArrayView(T* data) : m_Data(data) {}
	T* data() { return m_Data; }
	size_t size() const { return n; }
	T* begin() { return m_Data; }
	T* end() { return m_Data + n; }
	T& operator[](size_t index) { return m_Data[index]; }

private:
	T* m_Data;
};

// Array class for unrealscript array properties
class ScriptArray
{
public:
	ScriptArray(UProperty* type);
	ScriptArray(const ScriptArray& other);
	ScriptArray(ScriptArray&& other);
	~ScriptArray();

	void ShrinkToFit();
	void Clear();

	void SetValue(size_t index, const void* src);
	void Insert(size_t index, size_t count);
	void Remove(size_t index, size_t count);

	void* GetData() { return Data; }
	const void* GetData() const { return Data; }
	UProperty* GetType() const { return Type; }

	size_t GetSize() const { return Size; }
	size_t GetCapacity() const { return Capacity; }

	void* GetItem(size_t index);

	void Reserve(size_t new_cap);
	void Swap(ScriptArray& other) noexcept;
	void Resize(size_t count);

	ScriptArray& operator=(const ScriptArray& other);
	ScriptArray& operator=(ScriptArray&& other) noexcept;

	bool operator==(const ScriptArray& rhs) const;
	bool operator!=(const ScriptArray& rhs) const;

private:
	UProperty* Type = nullptr;
	uint8_t* Data = nullptr;
	size_t Size = 0;
	size_t Capacity = 0;
};

// Helper class for working with ScriptArray with C++ types
template<typename T>
class TypedScriptArray
{
public:
	TypedScriptArray(ScriptArray* array) : Array(array) {}

	ScriptArray* Array;

	T* data() { return static_cast<T*>(Array->GetData()); }
	size_t size() const { return Array->GetSize(); }
	T* begin() { return data(); }
	T* end() { return data() + Array->GetSize(); }
	T& operator[](size_t index) { return data()[index]; }

	void push_back(const T& value)
	{
		size_t index = Array->GetSize();
		if (index == Array->GetCapacity())
			Array->Reserve((Array->GetCapacity() + 1) << 1);
		Array->Resize(index + 1);
		data()[index] = value;
	}

	void pop_back()
	{
		Array->Resize(Array->GetSize() - 1);
	}
};

class PropertyDataBlock
{
public:
	PropertyDataBlock() = default;
	~PropertyDataBlock() { Reset(); }

	void Init(UClass* cls);
	void Load(ObjectStream* stream);
	void Save(PackageStreamWriter* stream, PropertyDataBlock* defaultBlock);

	inline void* Ptr(const UProperty* prop);
	inline void* Ptr(size_t offset);
	inline const void* Ptr(const UProperty* prop) const;
	inline const void* Ptr(size_t offset) const;

	template<typename T>
	T& Value(size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(Data) + offset); }

	void* Data = nullptr;
	size_t Size = 0;
	UClass* Class = nullptr;

	// The values destructed with Class's properties, and the memory freed;
	// a view only forgets them.
	void Reset();

	// Another block's values, which this one reads and writes but does not
	// own: a class's defaults as its defaults object holds them
	// (UClass::GetDefaultObject).
	void ViewOf(PropertyDataBlock& block)
	{
		Data = block.Data;
		Size = block.Size;
		Class = block.Class;
		IsView = true;
	}
	bool IsView = false;

private:

	PropertyDataBlock(const PropertyDataBlock&) = delete;
	PropertyDataBlock& operator=(const PropertyDataBlock&) = delete;
};

class UObject : public GCObject
{
public:
	UObject(NameString name, UClass* base, ObjectFlags flags);
	virtual ~UObject();

	// Its slot in the original's object table (GC/ObjectTable.h), -1 for
	// none
	int32_t ObjectTableIndex = -1;

	void LoadNow();
	virtual void Load(ObjectStream* stream);
	virtual void Save(PackageStreamWriter* stream);

	// A new object's own values over its class's defaults, as the original's
	// C++ constructors set them after the defaults are copied in.
	virtual void InitNativeDefaults() {}

	bool HasProperty(const NameString& name) const;
	void* GetProperty(const NameString& name);
	const void* GetProperty(const NameString& name) const;
	void* GetProperty(UProperty* prop);
	const void* GetProperty(UProperty* prop) const;
	PropertyDataOffset GetPropertyDataOffset(const NameString& name) const;
	// A property's offset where its class lacks it, its name kept
	static PropertyDataOffset MissingProperty(const std::string& className, const std::string& propertyName);
	UProperty* GetMemberProperty(const NameString& name) const;
	// The property's first element as the original's ExportText writes it,
	// as GET and GetPropertyText give it: a string bare, an object its class
	// and path name (Texture'Engine.S_Actor') or None.
	std::string ExportPropertyText(UProperty* prop);

	// The original's path name: its outers' names and its own, dot-joined,
	// from its package.
	std::string GetPathName();

	virtual std::string GetPropertyAsString(const NameString& name) const;
	virtual void SetPropertyFromString(const NameString& name, const std::string& value);

	virtual void SaveConfig();

	// Told its properties changed under it -- a SET of its class, its
	// class's ResetConfig -- as the original's UObject::PostEditChange is,
	// which a few classes override: a mover's, a client's
	virtual void PostEditChange() {}

	uint8_t GetByte(const NameString& name) const;
	uint32_t GetInt(const NameString& name) const;
	bool GetBool(const NameString& name) const;
	float GetFloat(const NameString& name) const;
	vec3 GetVector(const NameString& name) const;
	Rotator GetRotator(const NameString& name) const;
	const ScriptString& GetString(const NameString& name) const;
	const NameString& GetName(const NameString& name) const;
	UObject* GetUObject(const NameString& name);
	Color GetColor(const NameString& name);

	void SetByte(const NameString& name, uint8_t value);
	void SetInt(const NameString& name, uint32_t value);
	void SetBool(const NameString& name, bool value);
	void SetFloat(const NameString& name, float value);
	void SetVector(const NameString& name, const vec3& value);
	void SetRotator(const NameString& name, const Rotator& value);
	void SetString(const NameString& name, const ScriptString& value);
	void SetName(const NameString& name, const NameString& value);
	void SetObject(const NameString& name, const UObject* value);

	// Its class, or one it extends, by name: the script's IsA(name), as the
	// original's execIsA (Core.dll 0x1013ee60), and C++'s tests of a class it
	// names
	bool IsA(const NameString& className) const;

	// Its class, or one it extends, the very class given -- a mod's class of
	// another's name is not it -- and a null class every object's, as the
	// original's UObject::IsA (Core.dll 0x101155f0): a cast, the iterators
	bool IsA(const UObject* cls) const;

	// Its class's defaults as an object (UClass::GetDefaultObject), which the
	// original's object table does not hold: not iterated, set, looked up,
	// saved or eliminated.
	bool IsDefaultsObject() const;

	// An actor destroyed and waiting to be freed (the original's).
	virtual bool IsPendingKill() { return false; }

	// The original keeps one 64-bit probe mask on the object, set afresh at
	// every GotoState -- the probes the state or the class has a function
	// for, less those the state ignores -- and checks nothing else: any
	// call that is not a probe runs.
	bool IsEventEnabled(const NameString& name) const;
	bool IsEventEnabled(EventName name) const { return (int)name >= 64 || ((CurrentProbeMask >> (int)name) & 1); }
	uint64_t ComputeProbeMask() const;
	void EnableEvent(const NameString& name);
	void DisableEvent(const NameString& name);
	uint64_t CurrentProbeMask = ~0ULL;

	NameString GetStateName() const;
	// As the original's UObject::GotoState (Core.dll 0x1012e8f0): 1 for a
	// state reached, its label found or not (labelFound), 0 for none -- no
	// state, a state the class has not, or no state frame --, 2 preempted by
	// a GotoState in EndState or BeginState
	int GotoState(NameString stateName, const NameString& labelName, bool* labelFound = nullptr);
	// Whether the original gives the object a state frame: an actor and the
	// console from their start (InitExecution, Core.dll 0x10150750), an object
	// loaded with a stack from its load; DXEngine makes theirs at the first
	// GotoState. Any other, an object new makes, has none, its GotoState
	// doing nothing.
	virtual bool TakesStateFrame() const { return AnyFlags(Flags, ObjectFlags::HasStack); }

	std::string PrintProperties();
	Array<UProperty*> GetAllProperties();
	Array<UProperty*> GetAllUserEditableProperties();
	Array<UProperty*> GetAllTravelProperties();


	std::unique_ptr<ObjectDelayLoad> DelayLoad;

	NameString Name;
	UClass* Class = nullptr;
	Package* package = nullptr;
	uint32_t exportIndex = 0;
	ObjectFlags Flags = ObjectFlags::NoFlags;
	void ReleaseName(); // its name free for another to bear, the object going
	bool NameCounted = false; // in package->ObjectNames (Package::NewObject), until destroyed

	PropertyDataBlock PropertyData;
	std::shared_ptr<Frame> StateFrame;

	template<typename T>
	T& Value(PropertyDataOffset offset) { return *static_cast<T*>(PropertyData.Ptr(offset.DataOffset)); }

#ifdef _MSC_VER
	// MSVC has a non-standard extension that makes this possible
	template<> bool& Value(PropertyDataOffset offset) = delete; // Booleans must use BoolValue
	template<> BitfieldBool& Value(PropertyDataOffset offset) = delete; // BitfieldBools must use BoolValue
#endif

	BitfieldBool BoolValue(PropertyDataOffset offset) { BitfieldBool b; b.Ptr = static_cast<uint32_t*>(PropertyData.Ptr(offset.DataOffset)); b.Mask = offset.BitfieldMask; return b; }

	template<typename T, size_t n>
	FixedArrayView<T, n> FixedArray(PropertyDataOffset offset)
	{
		return FixedArrayView<T, n>(static_cast<T*>(PropertyData.Ptr(offset.DataOffset)));
	}

	template<typename T>
	TypedScriptArray<T> DynamicArray(PropertyDataOffset offset) { return TypedScriptArray<T>(static_cast<ScriptArray*>(PropertyData.Ptr(offset.DataOffset))); }

	template<typename T>
	static T* Cast(UObject* obj)
	{
		T* target = TryCast<T>(obj);
		if (target == nullptr && obj != nullptr)
		{
			Exception::Throw("Could not cast object " + obj->Name.ToString() + " (class " + GetUClassName(obj).ToString() + ") to " + (std::string)typeid(T).name());
		}
		return target;
	}

	// dynamic_cast's answer for an object rests on its class alone, which the
	// object's vtable pointer names: each T keeps its last answers by vtable,
	// so the class tree is walked once a class, not at each call. A failed
	// cast walked every base of the object's class, comparing type names, at
	// each call: on the Xbox 360 some 8% of a frame, every actor tested as a
	// mover each frame. An answer that moves the pointer, as a second base's
	// would, is never kept; a slot is one word, its vtable and its answer, so
	// threads casting at once read either answer whole.
	template<typename T>
	static T* TryCast(UObject* obj)
	{
		if (!obj)
			return nullptr;
		uintptr_t vtable;
		memcpy(&vtable, (const void*)obj, sizeof(vtable));
		static std::atomic<uintptr_t> answers[64];
		std::atomic<uintptr_t>& slot = answers[(vtable >> 4) & 63];
		uintptr_t answer = slot.load(std::memory_order_relaxed);
		if ((answer & ~(uintptr_t)1) == vtable)
			return (answer & 1) ? reinterpret_cast<T*>(obj) : nullptr;

		T* target;
		try
		{
			target = dynamic_cast<T*>(obj);
		}
		catch (const std::exception& e)
		{
			// dynamic_cast will NEVER throw unless something is very wrong. Launch the debugger in a debug build.
#if defined(_DEBUG) && defined(WIN32)
			DebugBreak();
#endif
			Exception::Throw(e.what());
		}
		if (!target || (const void*)target == (const void*)obj)
			slot.store(vtable | (target ? 1 : 0), std::memory_order_relaxed);
		return target;
	}

	template<typename T>
	static bool IsType(UObject* obj)
	{
		return TryCast<T>(obj);
	}

	static NameString GetUClassName(UObject* obj);
	static NameString GetUClassFullName(UObject* obj);

	UClass*& uc_Class() { return Value<UClass*>(PropOffsets_Object.Class); } // native
	NameString& uc_Name() { return Value<NameString>(PropOffsets_Object.Name); } // native
	int& uc_ObjectFlags() { return Value<int>(PropOffsets_Object.ObjectFlags); } // native
	int& uc_ObjectInternal() { return Value<int>(PropOffsets_Object.ObjectInternal); } // native
	UObject*& Outer() { return Value<UObject*>(PropOffsets_Object.Outer); } // native

	std::string GCClassName() const override;
	std::string GCDescribe() const override;

	// Every name it holds for the name collection (NameString::Mark): its
	// own, its delay load's, its properties' (a class's are its defaults)
	// and its state frame's locals.
	void MarkNames();

protected:
	// Its class, package and delay load, its state frame, and every
	// reference its properties hold (its class's RefProps). A native
	// class with members of its own marks them, then calls this.
	void Mark(GCMarker& marker) override;
	// Its properties destructed, its state frame and delay load gone, and
	// its package's export slot emptied, so a later reference loads it from
	// its file again. A class undoing more calls this last.
	void OnGCDestroy() override;
	bool IsGCEliminated() const override { return AnyFlags(Flags, ObjectFlags::EliminateObject); }
	void GCMarkNames() override { MarkNames(); }
};

template<typename T>
T* ObjectStream::ReadObject()
{
	return UObject::Cast<T>(package->GetUObject(ReadIndex()));
}

#ifndef _MSC_VER
// Same deal with above, but for non-MSVC compilers
template<> bool& UObject::Value(PropertyDataOffset offset) = delete; // Booleans must use BoolValue
template<> BitfieldBool& UObject::Value(PropertyDataOffset offset) = delete; // BitfieldBools must use BoolValue
#endif

template<class T>
Array<T*> Package::GetAllObjects()
{
	Array<T*> objects;
	int objref = 1;
	for (ExportTableEntry& e : ExportTable)
	{
		std::string className;
		if (e.ObjClass < 0)
		{
			className = GetName(GetImportEntry(e.ObjClass)->ObjName).ToString();
		}
		else if (e.ObjClass != 0)
		{
			className = GetName(GetExportEntry(e.ObjClass)->ObjName).ToString();
		}

		// ignore "Groups", they're not real objects
		if (className.compare("Package") != 0)
		{
			T* obj = UObject::TryCast<T>(GetUObject(objref));
			if (obj)
			{
				objects.push_back(obj);
			}
		}
		objref++;
	}
	return objects;
}

// An accessor bound by a property its class lacks names it (bugs.md VM.40)
[[noreturn]] inline void PropertyOffsetOutOfBounds(size_t offset)
{
	std::string missing = MissingPropertyName(offset);
	if (!missing.empty())
		Exception::Throw("Property " + missing + " is none of the game's: its class has no such property");
	Exception::Throw("Property offset out of bounds!");
}

inline void* PropertyDataBlock::Ptr(size_t offset)
{
	if (offset < Size)
		return static_cast<uint8_t*>(Data) + offset;
	PropertyOffsetOutOfBounds(offset);
}

inline const void* PropertyDataBlock::Ptr(size_t offset) const
{
	if (offset < Size)
		return static_cast<const uint8_t*>(Data) + offset;
	PropertyOffsetOutOfBounds(offset);
}
