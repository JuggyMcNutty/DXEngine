#pragma once

#include <string>
#include <list>
#include <mutex>
#include <atomic>
#include <thread>
#include <functional>
#include <memory>
#ifdef __XSDK__
#include <condition_variable>
#endif

class File;

void LogMessage(const std::string& message);
void LogUnimplemented(const std::string& message);

struct LogMessageLine
{
	float Time = 0.0f;
	std::string Source;
	std::string Text;
};

class Logger
{
public:
	static Logger* Get();

	void LogMessage(const std::string& message);
	void LogUnimplemented(const std::string& message);
	void SetTimeSeconds(float value) { time = value; }
	void SetCallback(std::function<void(const LogMessageLine& line)> cb) { std::lock_guard<std::mutex> lock(mutex); printLogDebugger = std::move(cb); }
	// The lines kept, copied under the log's lock: another thread may log
	// meanwhile
	std::list<LogMessageLine> GetLog() const;

	void SaveLog(const std::string& filename) const;
	void SaveLogAsPlaintext(const std::string& filename) const;
	// The last run's log, DXE-Log-LastRun.txt in the engine's folder. Begun
	// as the engine starts, with the lines so far, each line after is added
	// to it and handed to the system at once, as the original writes its log
	// from its first line: a crash leaves the run's log up to it, not the run
	// before's (on the Xbox 360 up to what its writer still holds, below). A
	// flood's lines past StreamLines are left out until
	// SaveLastRun, which writes the file whole, its head and its tail, as the
	// run ends; false when the folder will not take it (a full disk, an I/O
	// error, no folder known), which loses the log and nothing else.
	void BeginLastRun();
	bool SaveLastRun();
	static std::string LastRunFilename();
	static std::list<LogMessageLine> LoadLog(const std::string& filename);
#ifdef __XSDK__
	// The writer below stopped once what it holds is written, the lines from
	// here written by the thread that logs them: by SaveLastRun, before the
	// title ends (MainGame.cpp) and at the process's end
	void StopWriter();
	// What the writer holds written by the thread that calls, where the
	// log's lock is free: the engine ending by no return (MainGame.cpp's
	// terminate), the writer not to be waited for
	void WriteQueuedNow();
#endif

private:
	void Add(LogMessageLine line);

	// The lines kept: the session's first HeadLines and its last TailLines,
	// those between dropped and counted, so that a long session's log keeps
	// its start and its end in bounded memory (bugs.md ENG.33)
	static constexpr size_t HeadLines = 1000;
	static constexpr size_t TailLines = 100000;

	std::atomic<float> time = 0.0f;
	mutable std::mutex mutex;
	std::thread::id mainThread = std::this_thread::get_id();
	std::list<LogMessageLine> Log;
	std::list<LogMessageLine>::iterator TailStart; // the first line past the head, once there is one
	size_t DroppedLines = 0;
	static constexpr size_t StreamLines = HeadLines + TailLines;
	std::shared_ptr<File> LastRun; // the last run's log while lines are added to it
	size_t LastRunLines = 0;
	void StreamLine(const LogMessageLine& line);
#ifdef __XSDK__
	// The Xbox 360's: each line onto the title's log too (stderr, the log
	// beside the .xex), in one write, so one datagram on the network log.
	// From BeginLastRun until the writer stops, the lines for both are
	// handed to a thread of its own, which writes them as they come: the
	// console's disk takes up to 0.4 s over a write now and then, which held
	// the thread that logged, the game's among them (bugs.md ENG.66). A line
	// before or after is written by the thread that logs it. What waits for
	// the title's log is held to QueuedStderrMost bytes, a flood's lines
	// past them left out and counted, the title's memory its game's.
	static constexpr size_t QueuedStderrMost = 1024 * 1024;
	size_t QueuedStderrDropped = 0;
	std::string QueuedStderr;
	std::string QueuedLastRun;
	std::condition_variable WriterWake;
	std::thread Writer;
	bool WritingBehind = false;
	bool WriterStopping = false;
	void WriteStderr(const LogMessageLine& line);
	void WriteBehind();
#endif
	static std::string PlainLine(const LogMessageLine& line);
	std::function<void(const LogMessageLine& line)> printLogDebugger;
	static std::vector<std::string> SplitNewlines(const std::string& str);

	Logger() = default;
#ifdef __XSDK__
	~Logger();
#endif
	Logger(const Logger&) = delete;
	Logger& operator=(const Logger&) = delete;
};
