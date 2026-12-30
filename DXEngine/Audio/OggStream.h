#pragma once

#include "AudioDevice.h"
#include <atomic>
#include <string>

struct stb_vorbis;

// DXOgg.dll's stream (dx-reverse-info dxogg-dll.md): an intro played once,
// then a loop, read on the mix thread. Each file is read whole.
class OggStream : public AudioStream
{
public:
	// Throws for a loop that is no Ogg Vorbis file, or an intro that is none
	// or not of the loop's rate. start: seconds from the intro's beginning.
	OggStream(const std::string& introFile, const std::string& loopFile, double start);
	~OggStream();

	void Mix(float* block, int frames, int frequency, bool stereo) override;

	// Linear, 0-1
	void SetGain(float gain) { Gain.store(gain); }

	// Seconds, as the original gives them: where its decoder is, which fills
	// a buffer of 5 s a second at a time, ahead of what is heard
	float Position() const;

private:
	struct Song
	{
		Array<uint8_t> Data;
		stb_vorbis* Handle = nullptr;
		int Channels = 0;
		int Rate = 0;
		double Length = 0.0;

		void Open(const std::string& filename);
		~Song();
	};

	void Read(float* out, int frames);

	Song Intro, Loop;
	bool InIntro = false;
	double Start = 0.0;
	std::atomic<float> Gain{ 0.0f };
	std::atomic<uint64_t> Played{ 0 };  // the frames read, at the song's rate

	Array<float> Buffer;
	Array<float> Mono;
	double Place = 2.0;                 // between two of the song's frames, at another rate than the output's
	float Last[2] = {}, Next[2] = {};
};
