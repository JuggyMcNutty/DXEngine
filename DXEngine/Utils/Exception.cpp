
#include "Precomp.h"
#include "Utils/Exception.h"
#include "VM/Frame.h"
#include <ios>
#include <iostream>
#include <sstream>
#include <vector>

#ifdef WIN32

#include <windows.h>
#include <dbghelp.h>

struct InitDbgHelp
{
	InitDbgHelp()
	{
		bHasSymbols = false;
		HANDLE hCurrentProcess = GetCurrentProcess();
		SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
		if (DuplicateHandle(hCurrentProcess, hCurrentProcess, hCurrentProcess, &hProcess, 0, FALSE, DUPLICATE_SAME_ACCESS))
		{
			// initialize symbols
			bHasSymbols = SymInitialize(hProcess, NULL, TRUE);
		}
	}

	~InitDbgHelp()
	{
		SymCleanup(hProcess);
	}

	HANDLE hProcess;
	bool bHasSymbols;
};

#elif defined __linux__ && !defined __ANDROID__

#include <execinfo.h>
#include <cxxabi.h>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <algorithm>

#else

// A target with no stack walker of its own (the Xbox 360's; Android's, whose
// backtrace comes at API 33): an exception carries its message, and the
// scripts' frames, alone.

#endif

std::mutex Exception::mutex;

int Exception::CaptureStackFrames(std::ostringstream& sstream, int maxframes)
{
/////////////////////////////////////////////////////////////////////
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))

	static InitDbgHelp dbgHelp;

	CONTEXT context;
	RtlCaptureContext(&context);

	UNWIND_HISTORY_TABLE history;
	memset(&history, 0, sizeof(UNWIND_HISTORY_TABLE));

	ULONG64 establisherframe = 0;
	PVOID handlerdata = nullptr;
	HANDLE hProcess = dbgHelp.hProcess;

	int frame;
	for (frame = 0; frame < maxframes; frame++)
	{

		ULONG64 imagebase;
		PRUNTIME_FUNCTION rtfunc = RtlLookupFunctionEntry(context.Rip, &imagebase, &history);

		KNONVOLATILE_CONTEXT_POINTERS nvcontext;
		memset(&nvcontext, 0, sizeof(KNONVOLATILE_CONTEXT_POINTERS));
		if (!rtfunc)
		{
			// Leaf function
			context.Rip = (ULONG64)(*(PULONG64)context.Rsp);
			context.Rsp += 8;
		}
		else
		{
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, imagebase, context.Rip, rtfunc, &context, &handlerdata, &establisherframe, &nvcontext);
		}

		if (!context.Rip)
			break;

		// Skip Exception::Throw frame
		if (!frame)
			continue;

		char sibuf[sizeof(SYMBOL_INFO) + MAX_SYM_NAME];

		bool gotSymbol = false;
		DWORD64 symDisp = 0;
		DWORD lineDisp = 0;
		PSYMBOL_INFO si = reinterpret_cast<PSYMBOL_INFO>(sibuf);
		IMAGEHLP_LINE ih = {};
		si->SizeOfStruct = sizeof(SYMBOL_INFO);
		si->MaxNameLen = MAX_SYM_NAME;

		// DbgHelp is single-threaded: the line lookup under the lock too, its
		// struct sized and its result checked (the line was printed
		// uninitialized when it failed); the walk ends at wmain itself, not
		// at any symbol wmain begins with
		bool gotLine = false;
		mutex.lock();

		if (dbgHelp.bHasSymbols)
		{
			gotSymbol = SymFromAddr(hProcess, (DWORD64)context.Rip, &symDisp, si);
			if (gotSymbol)
			{
				ih.SizeOfStruct = sizeof(IMAGEHLP_LINE);
				gotLine = SymGetLineFromAddr(hProcess, (DWORD64)context.Rip, &lineDisp, &ih);
			}
		}

		mutex.unlock();

		if (gotSymbol)
		{
			std::string funcStr(&si->Name[0], si->NameLen);
			if (funcStr == "wmain")
				break;

			sstream << "at " << funcStr;
			if (gotLine)
				sstream << " line " << ih.LineNumber;
			sstream << std::endl;
		}
		else
		{
			sstream << "at 0x" << std::hex << context.Rip << std::dec << std::endl;
		}
	}

	return frame;


/////////////////////////////////////////////////////////////////////
#elif defined __linux__ && !defined __ANDROID__

	// The frames by backtrace, named where the dynamic symbols name them
	// (the engine's own are not exported: those stay addresses, which
	// addr2line resolves against the binary), demangled, down to main
	void* frames[64];
	int count = backtrace(frames, std::min(maxframes, 64));
	char** symbols = backtrace_symbols(frames, count);
	int written = 0;
	for (int i = 1; i < count && symbols; i++)
	{
		std::string line = symbols[i];
		size_t open = line.find('(');
		size_t plus = open == std::string::npos ? std::string::npos : line.find('+', open);
		if (open != std::string::npos && plus != std::string::npos && plus > open + 1)
		{
			std::string mangled = line.substr(open + 1, plus - open - 1);
			int status = 0;
			char* demangled = abi::__cxa_demangle(mangled.c_str(), nullptr, nullptr, &status);
			std::string name = status == 0 && demangled ? demangled : mangled;
			free(demangled);
			sstream << "at " << name << std::endl;
			written++;
			if (name == "main")
				break;
		}
		else
		{
			sstream << "at " << line << std::endl;
			written++;
		}
	}
	free(symbols);
	return written;

/////////////////////////////////////////////////////////////////////
#else

	return 0;

/////////////////////////////////////////////////////////////////////
#endif
}

void Exception::Throw(const std::string& text)
{
	std::ostringstream sstream;
	sstream << text << std::endl;

	std::string scriptcallstack = Frame::GetCallstack();
	if (scriptcallstack.empty())
	{
		CaptureStackFrames(sstream, 32);
	}
	else
	{
		sstream << std::endl << "Script call stack:" << std::endl << scriptcallstack << std::endl << std::endl << "Native call stack: " << std::endl;
		CaptureStackFrames(sstream, 4);
	}

	throw std::runtime_error(sstream.str());
}
