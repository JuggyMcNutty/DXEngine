#pragma once

#include <memory>
#include <string>
#include <filesystem>

namespace fs = std::filesystem;

enum class SeekPoint
{
	begin,
	current,
	end
};

class File
{
public:
	static std::shared_ptr<File> create_always(const std::string &filename);
	static std::shared_ptr<File> open_existing(const std::string &filename);

	static std::shared_ptr<File> try_open_existing(const std::string& filename)
	{
		try
		{
			return open_existing(filename);
		}
		catch (...)
		{
			return {};
		}
	}

	static void rename(const std::string& sourceName, const std::string& destinationName);

	// A whole file, on the disk, moved over the file it replaces, and the
	// folder's entry on the disk after: a power cut or a kill then leaves the
	// old file or the new one, never one cut short (bugs.md PKG.56)
	static void move_into_place(const std::string& tempName, const std::string& filename);

	// A file's new bytes written whole to a temporary file beside it, then
	// moved over it, so that a write that fails (a full disk, a kill) leaves
	// the file as it was (bugs.md D.86). A link is written where it leads,
	// the link kept; the new file takes the old one's permissions. A folder
	// that takes no new file has the file written in place.
	static void replace_all_bytes(const std::string& filename, const void* data, size_t size);

	static void write_all_bytes(const std::string& filename, const void* data, size_t size);
	static void write_all_text(const std::string& filename, const std::string& text);
	static Array<uint8_t> read_all_bytes(const std::string& filename);
	static std::string read_all_text(const std::string& filename);
	static Array<std::string> read_all_lines(const std::string& filename);

	static bool try_delete(const std::string& filename);
	static void delete_always(const std::string& filename);

	uint8_t read_uint8() { uint8_t v; read(&v, sizeof(uint8_t)); return v; }
	int8_t read_int8() { int8_t v; read(&v, sizeof(int8_t)); return v; }
	// Little endian, as the game's files are (Utils/ByteOrder.h)
	uint16_t read_uint16() { uint16_t v; read(&v, sizeof(uint16_t)); return LittleEndian(v); }
	int16_t read_int16() { int16_t v; read(&v, sizeof(int16_t)); return LittleEndian(v); }
	uint32_t read_uint32() { uint32_t v; read(&v, sizeof(uint32_t)); return LittleEndian(v); }
	int32_t read_int32() { int32_t v; read(&v, sizeof(int32_t)); return LittleEndian(v); }
	uint64_t read_uint64() { uint64_t v; read(&v, sizeof(uint64_t)); return LittleEndian(v); }
	int64_t read_int64() { int64_t v; read(&v, sizeof(int64_t)); return LittleEndian(v); }

	virtual ~File() = default;
	virtual int64_t size() = 0;
	virtual void read(void *data, size_t size) = 0;
	virtual void write(const void *data, size_t size) = 0;
	virtual void flush() = 0; // what was written handed to the system: the process's crash then loses none of it
	virtual void close() = 0; // the last flush checked: an error here is the write's
	// What was written, on the disk before a rename puts the file in place:
	// a power cut then leaves the old file or the new one whole, never one of
	// 0 bytes under the file's name (bugs.md PKG.56)
	virtual void sync() = 0;
	virtual void seek(int64_t offset, SeekPoint origin = SeekPoint::begin) = 0;
	virtual uint64_t tell() = 0;
};

class Directory
{
public:
	static void create(const std::string& path);
	static fs::path localAppData();

	// The engine's own folder: Settings.json, the last run's log, the crash
	// reports, and with --userdir the shots and a class's own config file.
	// --userdir names it (setEngineUserDir); otherwise it is
	// localAppData()/DXEngine.
	static fs::path engineUserDir();
	static void setEngineUserDir(const std::string& path);
	static bool hasEngineUserDir();

	// A folder as Windows finds it, whatever its case: each part spelt as it
	// is on disk when only a different case is there. A part not there at all
	// is kept as it is given.
	static fs::path resolveCase(const fs::path& folder);

	// A file or a folder renamed, over what is there where the system does
	// that: on Windows tried again for half a second while it fails, a
	// scanner or an indexer holding a newly written file a moment; once
	// elsewhere
	static void rename(const fs::path& from, const fs::path& to, std::error_code& ec);

	// A folder and all it holds, as fs::remove_all removes them, a link
	// removed and never followed, but each folder's entries listed before any
	// goes: the Xbox 360's file system will not delete a folder libstdc++'s
	// own walk still holds open, so remove_all left a folder that held a
	// folder (bugs.md PKG.67). The count removed; ec the first error, none for
	// a path not there.
	static uintmax_t removeTree(const fs::path& path, std::error_code& ec);

	// A folder's entries on the disk, a file renamed into it among them: an
	// fsync of the folder on Linux, any error passed over, a file system
	// with no such sync having nothing to write; nothing on Windows, where
	// NTFS's journal keeps the rename (bugs.md PKG.56)
	static void sync(const fs::path& folder);

	// Every file in a folder, and the folder, on the disk: each file's own
	// fsync, or FlushFileBuffers on Windows, so that the wait is for the
	// folder's bytes alone. Any error passed over (bugs.md PKG.56).
	static void syncFiles(const fs::path& folder);
};

class OS
{
public:
	static std::string executable_path();
};

// This is needed because on Linux, path::make_preferred() does NOT convert
// Windows directory separators to Linux ones on the grounds that they can be denoting a name
// e.g.: "this\is\a\file.txt"
// But since we know that we're definitely dealing with directories, we gotta
// convert the path delimiters into Linux ones.
inline fs::path convert_path_separators(std::string pathString)
{
#ifdef WIN32
	return fs::path{pathString}.make_preferred();
#else
	auto pos = pathString.find('\\');
	while (pos != std::string::npos)
	{
		pathString.replace(pathString.find('\\'), 1, "/");
		pos = pathString.find('\\');
	}

	return fs::path{pathString};
#endif
}