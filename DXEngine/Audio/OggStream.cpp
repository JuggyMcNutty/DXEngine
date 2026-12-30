
#include "Precomp.h"
#include "OggStream.h"
#include "Utils/File.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.h"

void OggStream::Song::Open(const std::string& filename)
{
	Data = File::read_all_bytes(filename);
	int error = 0;
	Handle = stb_vorbis_open_memory(Data.data(), (int)Data.size(), &error, nullptr);
	if (!Handle)
		throw std::runtime_error("File '" + filename + "' is not a valid ogg vorbis file");
	stb_vorbis_info info = stb_vorbis_get_info(Handle);
	Channels = info.channels;
	Rate = (int)info.sample_rate;
	if (Channels <= 0 || Rate <= 0)
		throw std::runtime_error("File '" + filename + "' is not a valid ogg vorbis file");
	Length = (double)stb_vorbis_stream_length_in_samples(Handle) / Rate;
}

OggStream::Song::~Song()
{
	if (Handle)
		stb_vorbis_close(Handle);
}

OggStream::OggStream(const std::string& introFile, const std::string& loopFile, double start)
{
	Loop.Open(loopFile);
	if (!introFile.empty())
	{
		Intro.Open(introFile);
		if (Intro.Rate != Loop.Rate || Intro.Channels != Loop.Channels)
			throw std::runtime_error("File '" + introFile + "' does not have the same channels or bitrate as '" + loopFile + "'");
	}

	// Within the intro, else that far into the loop; a place past its song's
	// end is refused by the seek, the song from its start
	Start = std::max(start, 0.0);
	InIntro = Intro.Handle && Start < Intro.Length;
	Song& song = InIntro ? Intro : Loop;
	double at = InIntro ? Start : Start - Intro.Length;
	if (at >= song.Length)
	{
		at = 0.0;
		Start = InIntro ? 0.0 : Intro.Length;
	}
	if (at > 0.0)
		stb_vorbis_seek(song.Handle, (unsigned int)(at * song.Rate));
}

OggStream::~OggStream() = default;

void OggStream::Read(float* out, int frames)
{
	bool restarted = false;
	int done = 0;
	while (done < frames)
	{
		Song& song = InIntro ? Intro : Loop;
		int got = 0;
		if (song.Channels == 1)
		{
			Mono.resize(frames);
			got = stb_vorbis_get_samples_float_interleaved(song.Handle, 1, Mono.data(), frames - done);
			for (int i = 0; i < got; i++)
				out[2 * (done + i)] = out[2 * (done + i) + 1] = Mono[i];
		}
		else
		{
			got = stb_vorbis_get_samples_float_interleaved(song.Handle, 2, out + 2 * done, 2 * (frames - done));
		}
		if (got > 0)
		{
			done += got;
			restarted = false;
		}
		else if (InIntro)
		{
			InIntro = false;
		}
		else if (!restarted)
		{
			stb_vorbis_seek_start(song.Handle);
			restarted = true;
		}
		else
		{
			// A song that decodes nothing from its start
			std::fill(out + 2 * done, out + 2 * frames, 0.0f);
			break;
		}
	}
	Played.fetch_add(frames);
}

void OggStream::Mix(float* block, int frames, int frequency, bool stereo)
{
	Buffer.resize((size_t)frames * 2);
	if (frequency == Loop.Rate)
	{
		Read(Buffer.data(), frames);
	}
	else
	{
		const double step = (double)Loop.Rate / frequency;
		for (int i = 0; i < frames; i++)
		{
			while (Place >= 1.0)
			{
				Last[0] = Next[0];
				Last[1] = Next[1];
				Read(Next, 1);
				Place -= 1.0;
			}
			for (int c = 0; c < 2; c++)
				Buffer[2 * i + c] = Last[c] + (Next[c] - Last[c]) * (float)Place;
			Place += step;
		}
	}

	const float gain = Gain.load();
	for (int i = 0; i < frames; i++)
	{
		float left = Buffer[2 * i] * gain, right = Buffer[2 * i + 1] * gain;
		if (!stereo)
			left = right = 0.5f * (left + right);
		block[2 * i] += left;
		block[2 * i + 1] += right;
	}
}

float OggStream::Position() const
{
	// Four seconds decoded before it plays, a fifth as it starts, then one
	// more as each second of the buffer has played (DXOgg.dll 0x10008c20,
	// 0x10008ab0)
	const uint64_t played = Played.load();
	double at = Start + (played ? 5.0 + (double)(played / (uint64_t)Loop.Rate) : 4.0);
	if (at >= Intro.Length && Loop.Length > 0.0)
		at = Intro.Length + std::fmod(at - Intro.Length, Loop.Length);
	return (float)at;
}
