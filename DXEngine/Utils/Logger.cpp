
#include "Precomp.h"
#include "Utils/Logger.h"
#include "Utils/JsonValue.h"
#include "Utils/File.h"
#include "VM/Frame.h"
#include "Packages/Core/UFunction.h"
#include <unordered_set>
#ifdef __XSDK__
#include <cstdio>
#include <system_error>
#include <xsdk/thread.h>
#endif

void LogMessage(const std::string& message)
{
	Logger::Get()->LogMessage(message);
}

void LogUnimplemented(const std::string& message)
{
	Logger::Get()->LogUnimplemented(message);
}

void Logger::LogMessage(const std::string& message)
{
	// The VM's call stack is the main thread's: a line from another thread
	// (a driver's own, a validation layer's) takes no source from it, and the
	// log itself is written under a lock
	bool onMainThread = std::this_thread::get_id() == mainThread;
	std::lock_guard<std::mutex> lock(mutex);
	if (onMainThread && !Frame::Callstack.empty() && Frame::Callstack.back()->Func)
	{
		// The line's source is the script function it was met in: the top
		// frame's -- the VM's own warnings, met in it --, or for a native's
		// line, the native's own frame on top, the one that called it, as the
		// original names a warning's function (bugs.md VM.44)
		UFunction* top = UObject::TryCast<UFunction>(Frame::Callstack.back()->Func);
		bool native = top && AllFlags(top->FuncFlags, FunctionFlags::Native);
		std::string name;

		if (!native || Frame::Callstack.size() > 1)
		{
			UStruct* func = Frame::Callstack[Frame::Callstack.size() - (native ? 2 : 1)]->Func;
			for (UStruct* s = func; s != nullptr; s = s->StructParent)
			{
				if (name.empty())
					name = s->Name.ToString();
				else
					name = s->Name.ToString() + "." + name;
			}
		}
		else
		{
			name = UObject::GetUClassFullName(Frame::Callstack.front()->Object).ToString();
		}

		for (const std::string& text : SplitNewlines(message))
		{
			LogMessageLine line;
			line.Time = time;
			line.Source = name;
			line.Text = text;
			Add(std::move(line));
		}
	}
	else
	{
		for (const std::string& text : SplitNewlines(message))
		{
			LogMessageLine line;
			line.Time = time;
			line.Text = text;
			Add(std::move(line));
		}
	}
}

// A line onto the log, under its lock: past the head and a full tail, the
// oldest of the tail goes
void Logger::Add(LogMessageLine line)
{
	Log.push_back(std::move(line));
	if (LastRun)
		StreamLine(Log.back());
#ifdef __XSDK__
	WriteStderr(Log.back());
#endif
	if (printLogDebugger)
		printLogDebugger(Log.back());
	if (Log.size() == HeadLines + 1)
		TailStart = std::prev(Log.end());
	else if (Log.size() > HeadLines + TailLines)
	{
		TailStart = Log.erase(TailStart);
		DroppedLines++;
	}
}

std::list<LogMessageLine> Logger::GetLog() const
{
	std::lock_guard<std::mutex> lock(mutex);
	std::list<LogMessageLine> log = Log;
	if (DroppedLines > 0)
	{
		LogMessageLine gap;
		gap.Time = std::next(Log.begin(), HeadLines)->Time;
		gap.Text = "(" + std::to_string(DroppedLines) + (DroppedLines == 1 ? " line" : " lines") + " not kept)";
		log.insert(std::next(log.begin(), HeadLines), std::move(gap));
	}
	return log;
}

void Logger::LogUnimplemented(const std::string& message)
{
	static std::unordered_set<std::string> seenMessages;
	static std::mutex seenMutex;
	bool first;
	{
		std::lock_guard<std::mutex> lock(seenMutex);
		first = seenMessages.insert(message).second;
	}
	if (first)
		LogMessage("Unimplemented: " + message);
}

std::vector<std::string> Logger::SplitNewlines(const std::string& str)
{
	std::vector<std::string> lines;
	size_t pos = 0;
	for (size_t i = 0, count = str.size(); i < count; i++)
	{
		if (str[i] == '\n')
		{
			lines.push_back(str.substr(pos, i - pos));
			if (!lines.back().empty() && lines.back().back() == '\r')
				lines.back().pop_back();
			pos = i + 1;
		}
	}
	lines.push_back(str.substr(pos));
	if (!lines.back().empty() && lines.back().back() == '\r')
		lines.back().pop_back();
	return lines;
}

Logger* Logger::Get()
{
	static Logger logger;
	return &logger;
}

void Logger::SaveLog(const std::string& filename) const
{
	// We want this formatted in a specific way so its reasonably readable both by humans and still by a json parser.
	std::string json = "[";
	bool firstLine = true;
	for (const LogMessageLine& line : GetLog())
	{
		if (!firstLine)
			json += ',';
		firstLine = false;
		json += '\n';
		JsonValue logMessage = JsonValue::array();
		logMessage.items().push_back(JsonValue::number(line.Time));
		logMessage.items().push_back(JsonValue::string(line.Source));
		logMessage.items().push_back(JsonValue::string(line.Text));
		json += logMessage.to_json(false);
	}
	json += "\n]\n";
	File::write_all_text(filename, json);
}

std::string Logger::PlainLine(const LogMessageLine& line)
{
	const auto source = line.Source.empty() ? "<DXEngine>" : line.Source;
	return "[" + std::to_string(line.Time) + "] " + source + ": " + line.Text + "\n";
}

void Logger::SaveLogAsPlaintext(const std::string& filename) const
{
	std::string finalLog;

	for (const LogMessageLine& line : GetLog())
		finalLog += PlainLine(line);

	File::write_all_text(filename, finalLog);
}

// A line onto the last run's log, under the log's lock. A file that will
// not take it ends the adding, not the run.
void Logger::StreamLine(const LogMessageLine& line)
{
	if (LastRunLines >= StreamLines)
		return;
	try
	{
		std::string text = PlainLine(line);
#ifdef __XSDK__
		if (WritingBehind)
		{
			QueuedLastRun += text;
			LastRunLines++;
			WriterWake.notify_one();
			return;
		}
#endif
		LastRun->write(text.data(), text.size());
		LastRun->flush();
		LastRunLines++;
	}
	catch (...)
	{
		LastRun.reset();
	}
}

#ifdef __XSDK__
// A line onto the title's log, under the log's lock: handed to the writer
// while it runs, else written at once. A line the memory will not take is
// left out of it, not thrown at the thread that logs.
void Logger::WriteStderr(const LogMessageLine& line)
{
	try
	{
		std::string text = "[" + line.Source + "] " + line.Text + "\n";
		if (WritingBehind)
		{
			if (QueuedStderr.size() + text.size() > QueuedStderrMost)
			{
				QueuedStderrDropped++;
				return;
			}
			if (QueuedStderrDropped != 0)
			{
				QueuedStderr += "(" + std::to_string(QueuedStderrDropped) + " lines not written: the log's writer behind)\n";
				QueuedStderrDropped = 0;
			}
			QueuedStderr += text;
			WriterWake.notify_one();
		}
		else
		{
			fwrite(text.data(), 1, text.size(), stderr);
		}
	}
	catch (const std::bad_alloc&)
	{
	}
}

// The writer: what is handed it written as it comes, outside the log's lock,
// the title's log a line a write, until it is stopped with nothing left. On
// the last hardware thread, where the engine's is the first. The last run's
// lines handed after its file is let go (SaveLastRun) are dropped, the file
// written whole.
void Logger::WriteBehind()
{
	xsdk_thread_move(XSDK_HARDWARE_THREADS - 1);
	std::unique_lock<std::mutex> lock(mutex);
	while (true)
	{
		WriterWake.wait(lock, [this] { return WriterStopping || !QueuedStderr.empty() || !QueuedLastRun.empty(); });
		if (QueuedStderr.empty() && QueuedLastRun.empty())
		{
			WritingBehind = false;
			return;
		}
		std::string lines, lastRun;
		lines.swap(QueuedStderr);
		lastRun.swap(QueuedLastRun);
		std::shared_ptr<File> file;
		if (!lastRun.empty())
			file = LastRun;
		lock.unlock();
		for (size_t pos = 0; pos < lines.size();)
		{
			size_t end = lines.find('\n', pos);
			end = end == std::string::npos ? lines.size() : end + 1;
			fwrite(lines.data() + pos, 1, end - pos, stderr);
			pos = end;
		}
		bool written = true;
		if (file)
		{
			try
			{
				file->write(lastRun.data(), lastRun.size());
				file->flush();
			}
			catch (...)
			{
				written = false;
			}
			file.reset();
		}
		lock.lock();
		if (!written)
			LastRun.reset();
	}
}

void Logger::WriteQueuedNow()
{
	std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
	if (!lock.owns_lock())
		return;
	fwrite(QueuedStderr.data(), 1, QueuedStderr.size(), stderr);
	QueuedStderr.clear();
	if (LastRun && !QueuedLastRun.empty())
	{
		try
		{
			LastRun->write(QueuedLastRun.data(), QueuedLastRun.size());
			LastRun->flush();
		}
		catch (...)
		{
		}
	}
	QueuedLastRun.clear();
}

void Logger::StopWriter()
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		WriterStopping = true;
	}
	WriterWake.notify_one();
	if (Writer.joinable())
		Writer.join();
	std::lock_guard<std::mutex> lock(mutex);
	WriterStopping = false;
}

Logger::~Logger()
{
	try
	{
		StopWriter();
	}
	catch (...)
	{
	}
}
#endif

void Logger::BeginLastRun()
{
#ifdef __XSDK__
	StopWriter();
#endif
	std::lock_guard<std::mutex> lock(mutex);
#ifdef __XSDK__
	// The writer started before the lines so far are handed it; where no
	// thread can be had, the thread that logs writes them
	try
	{
		Writer = std::thread([this] { WriteBehind(); });
		WritingBehind = true;
	}
	catch (const std::system_error&)
	{
	}
#endif
	try
	{
		LastRun = File::create_always(LastRunFilename());
		LastRunLines = 0;
		for (const LogMessageLine& line : Log)
		{
			if (!LastRun)
				break;
			StreamLine(line);
		}
	}
	catch (...)
	{
		LastRun.reset();
	}
}


std::string Logger::LastRunFilename()
{
	return (Directory::engineUserDir() / "DXE-Log-LastRun.txt").string();
}

bool Logger::SaveLastRun()
{
	try
	{
		// The file is let go first: it is written anew, whole
		{
			std::lock_guard<std::mutex> lock(mutex);
			LastRun.reset();
		}
#ifdef __XSDK__
		// and the writer's hold on it with the writer, what it holds for
		// the title's log written first
		StopWriter();
#endif
		SaveLogAsPlaintext(LastRunFilename());
		return true;
	}
	catch (const std::exception&)
	{
		return false;
	}
}

std::list<LogMessageLine> Logger::LoadLog(const std::string& filename)
{
	std::list<LogMessageLine> log;
	JsonValue json = JsonValue::parse(File::read_all_text(filename));
	for (const JsonValue& logMessage : json.items())
	{
		LogMessageLine line;
		line.Time = logMessage.at(0).to_float();
		line.Source = logMessage.at(1).to_string();
		line.Text = logMessage.at(2).to_string();
		log.push_back(std::move(line));
	}
	return log;
}
