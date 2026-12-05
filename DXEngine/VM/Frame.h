#pragma once

#include "ExpressionValue.h"
#include "Iterator.h"

class Bytecode;
class UObject;
class UFunction;
class Expression;
struct ExpressionEvalResult;

// A script error that stops the game wherever it is met, as the original's
// critical errors do: no native's call catches it (Frame::CallNative)
class ScriptCriticalError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

enum class LatentRunState
{
	Continue,
	Stop,
	Sleep,
	FinishAnim,
	FinishInterpolation,
	MoveTo,
	MoveToward,
	StrafeTo,
	StrafeFacing,
	TurnTo,
	TurnToward,
	WaitForLanding
};

class LocalVariables
{
public:
	LocalVariables() = default;
	LocalVariables(const LocalVariables&) = delete;
	LocalVariables& operator=(const LocalVariables&) = delete;
	~LocalVariables() { Reset(); }

	// Constructs the locals of func, after destructing any there were
	void Init(UStruct* func);
	void Reset();

	UStruct* Func = nullptr;
	void* Data = nullptr;

private:
	// Most functions' locals fit here, so a script call allocates nothing for them
	alignas(16) uint8_t Inline[256];
};

// A call's arguments: the caller's, then what Frame::Call adds -- Nothing for
// trailing optional parameters left out, a native's return value. Up to
// InlineCount live on the stack, which covers nearly every call; Room says
// how many a call to a function can need.
class CallArguments
{
public:
	explicit CallArguments(size_t capacity)
	{
		if (capacity > InlineCount)
		{
			Values = static_cast<ExpressionValue*>(::operator new(capacity * sizeof(ExpressionValue)));
			Capacity = capacity;
		}
	}

	~CallArguments()
	{
		for (size_t i = 0; i < Count; i++)
			Values[i].~ExpressionValue();
		if (Values != reinterpret_cast<ExpressionValue*>(Inline))
			::operator delete(Values);
	}

	CallArguments(const CallArguments&) = delete;
	CallArguments& operator=(const CallArguments&) = delete;

	static size_t Room(UFunction* func, size_t passed);

	void push_back(ExpressionValue&& value)
	{
		if (Count == Capacity)
			Grow();
		new (Values + Count) ExpressionValue(std::move(value));
		Count++;
	}

	ExpressionValue* data() { return Values; }
	size_t size() const { return Count; }
	ExpressionValue& operator[](size_t index) { return Values[index]; }
	const ExpressionValue& operator[](size_t index) const { return Values[index]; }
	ExpressionValue& back() { return Values[Count - 1]; }
	const ExpressionValue* begin() const { return Values; }
	const ExpressionValue* end() const { return Values + Count; }

	// What a script function's parameter starts with (Frame::CallScript):
	// its argument, but for an out parameter whose variable a later argument
	// may have changed, the variable's value as it was evaluated, as the
	// original steps each argument into the frame in turn (Core.dll
	// CallFunction 0x1013f4e0). The argument stays the variable, which the
	// parameter is copied back to.
	void SetStart(size_t index, ExpressionValue&& value)
	{
		if (!Starts)
			Starts = std::make_unique<Array<std::pair<size_t, ExpressionValue>>>();
		Starts->push_back({ index, std::move(value) });
	}
	// The start SetStart gave the argument, or none
	ExpressionValue* StartOf(size_t index)
	{
		if (Starts)
		{
			for (auto& start : *Starts)
			{
				if (start.first == index)
					return &start.second;
			}
		}
		return nullptr;
	}
	ExpressionValue& Start(size_t index)
	{
		ExpressionValue* start = StartOf(index);
		return start ? *start : Values[index];
	}

	// A static array argument as it is now, every element copied, as the
	// original's variable token copies one into the callee's frame whole
	// (CopyCompleteValue; Core.dll execLocalVariable 0x1012ebc0): a value
	// laid out by the parameter, which lives as long as the arguments
	ExpressionValue CopyOf(ExpressionValue& variable, UProperty* parm);

private:
	// A static array's elements, made and freed by its parameter
	struct ArrayCopy
	{
		explicit ArrayCopy(UProperty* prop);
		ArrayCopy(ArrayCopy&& other) noexcept : Prop(other.Prop), Data(other.Data) { other.Data = nullptr; }
		ArrayCopy(const ArrayCopy&) = delete;
		ArrayCopy& operator=(const ArrayCopy&) = delete;
		~ArrayCopy();
		UProperty* Prop = nullptr;
		void* Data = nullptr;
	};

	void Grow()
	{
		size_t capacity = Capacity * 2 + 1;
		ExpressionValue* values = static_cast<ExpressionValue*>(::operator new(capacity * sizeof(ExpressionValue)));
		for (size_t i = 0; i < Count; i++)
		{
			new (values + i) ExpressionValue(std::move(Values[i]));
			Values[i].~ExpressionValue();
		}
		if (Values != reinterpret_cast<ExpressionValue*>(Inline))
			::operator delete(Values);
		Values = values;
		Capacity = capacity;
	}

	static const size_t InlineCount = 8;
	alignas(ExpressionValue) uint8_t Inline[InlineCount * sizeof(ExpressionValue)];
	ExpressionValue* Values = reinterpret_cast<ExpressionValue*>(Inline);
	size_t Count = 0;
	size_t Capacity = InlineCount;
	std::unique_ptr<Array<std::pair<size_t, ExpressionValue>>> Starts; // SetStart's, made at the first
	std::unique_ptr<Array<ArrayCopy>> Copies; // CopyOf's, made at the first
};

class Frame
{
public:
	static ExpressionValue Call(UFunction* func, UObject* instance, Array<ExpressionValue> args);
	// into: a Let's variable, which a script function writes its value into
	// itself (CallScript)
	static ExpressionValue Call(UFunction* func, UObject* instance, CallArguments& args, ExpressionValue* into = nullptr);
	static const Array<UProperty*>& CallParms(UFunction* func);
	static std::string GetCallstack();

	// Called before any script function runs, while set: the scene's meshes
	// worked out ahead, which a script could change what they were worked
	// out from, drop their work (VisibleFrame::DropLiveMeshPreps)
	static inline void (*ScriptRunHook)() = nullptr;
	// Counts every script function's run: what the renderer worked out once
	// for a scene's frames from the level's actors (its occlusion proxies'
	// candidates) is worked out again once a script has run, which may have
	// hidden, moved or destroyed an actor (VisibleFrame::AddActorProxies)
	static inline uint64_t ScriptRuns = 0;
	static std::string GetDisassembly(Expression* statement);

	static Array<Frame*> Callstack;
	static std::string ExceptionText;

	// Set by a script error and by a function's run past the instruction cap
	// (Break), and never cleared: from then on the engine takes no input.
	static bool Halted;

	static void Break();
	[[noreturn]] static void ThrowException(const std::string& text);
	// A native given None for an object it reads through, which stops the
	// original with a critical error, its fault: stopped so too, the native
	// named, never a crash (bugs.md VM.43)
	[[noreturn]] static void NoneCriticalError(const char* native);

	static std::unique_ptr<Iterator> CreatedIterator;

	// Deus Ex's guards on script, the original's (Core.dll execJump,
	// execJumpIfNot and ProcessInternal; dx-reverse-info core-dll.md, the
	// script interpreter), on while Guards is:
	// - a runaway loop: every jump run, taken or not, counted from the start
	//   of the level's tick or of a map's load (InitRunaway), the game
	//   stopped past 10,000,000;
	// - a singular function held off while any singular function of its
	//   object runs (CallScript);
	// - the game stopped at the 251st nested script function (CallScript).
	// With Guards off, Surreal Engine's warning instead, logged for each statement
	// past 500,000 in one function's run, and neither of the others.
	static bool Guards;
	static int Jumps;
	static int ScriptDepth;
	// The original's -norunaway: a runaway loop counted and let run on
	static bool NoRunaway;
	static void InitRunaway() { Jumps = 0; }

	Frame(UObject* instance, UStruct* func);

	// A native function's place on the call stack. Natives take their
	// arguments directly and never Run, so there are no locals to allocate.
	struct NoLocals {};
	Frame(UObject* instance, UStruct* func, NoLocals) : Object(instance), Func(func) {}

	void SetState(UStruct* func);

	// Whether the label, Begin for none, was found: none stops the state code
	bool GotoLabel(const NameString& label);
	void Tick();

	// What a state frame keeps alive: its function and the references its
	// locals and iterators hold.
	void Mark(GCMarker& marker);
	void MarkNames();

	std::string GetName();

	LatentRunState LatentState = LatentRunState::Continue;

	LocalVariables Variables;
	UObject* Object = nullptr;
	// The code's node: the state, a function, or a state the state extends
	// when a label took the code there
	UStruct* Func = nullptr;
	// The state the object is in (the original's StateNode): Func, or the
	// state extending it
	UStruct* State = nullptr;
	size_t StatementIndex = 0;
	Array<std::unique_ptr<Iterator>> Iterators;

	// A script function's caller's Let's variable (CallScript), which the
	// original's ProcessInternal (Core.dll 0x1013f690) hands on to the call
	// the function returns: its return steps the call into the caller's buffer
	ExpressionValue* Into = nullptr;

private:
	ExpressionEvalResult Run();
	bool FindLabel(const NameString& label);
	void ProcessSwitch(ExpressionValue& condition);
	static void CountJump()
	{
		if (Guards && ++Jumps > 10'000'000)
			RunawayLoop();
	}
	static void RunawayLoop();
	[[noreturn]] static void InfiniteRecursion();

	// A script function's run under Deus Ex's guards: its object's singular
	// mark and the nesting count, both undone however the run ends
	struct GuardedRun
	{
		GuardedRun(UFunction* func, UObject* instance);
		~GuardedRun();
		bool HeldOff = false;
		bool Counted = false;
		UObject* Singular = nullptr;
	};
	static void ClassifyStatement(Expression* statement, const Bytecode& code);

	static ExpressionValue CallNative(UFunction* func, UObject* instance, CallArguments& args);
	static ExpressionValue CallScript(UFunction* func, UObject* instance, CallArguments& args, ExpressionValue* into);
	static void TraceCall(UFunction* func, UObject* instance, const CallArguments& args);

	struct ActiveCallStackFrame
	{
		ActiveCallStackFrame(Frame* frame) { Frame::Callstack.push_back(frame); }
		~ActiveCallStackFrame() { Frame::Callstack.pop_back(); }
	};
};
