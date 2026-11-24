#pragma once

#include "Package/IniProperty.h"

#include "UAudioSubsystem.h"
#include "Packages/Engine/Resources/USound.h"
#include "Audio/AudioDevice.h"

#include <chrono>
#include <unordered_map>

class UActor;
class UMusic;
class UViewport;
class UZoneInfo;
class AudioDevice;
struct ExecOutput;

struct PlayingSound
{
	PlayingSound() = default;
	PlayingSound(UActor* Actor, int Id, USound* Sound, vec3 Location, float Volume, float Radius, float Pitch, float Priority) : Id(Id), Priority(Priority), Actor(Actor), Sound(Sound), Location(Location), Volume(Volume), Radius(Radius), Pitch(Pitch) {}

	int Id = 0;
	bool IsActive = false;
	float Priority = 0.0f;
	UActor* Actor = nullptr;
	USound* Sound = nullptr;
	vec3 Location = { 0.0f, 0.0f, 0.0f };
	float Volume = 1.0f;
	float Radius = 1.0f;
	float Pitch = 1.0f;
	float PlayTime = 0.0f;          // Galaxy's time played: its updates' time steps since it started
	float NextLipSync = 0.0f;       // Deus Ex: when its mouth shape is next worked out
	float ObstructionTime = 0.0f;   // Deus Ex: how long the level's BSP has stood in the way, 0 to 0.5 s
};

class UDXEngineAudioDevice : public UAudioSubsystem
{
public:
	using UAudioSubsystem::UAudioSubsystem;

	std::string Class = "Engine.DXEngineAudioDevice";
	bool UseFilter = true;
	bool UseSurround = true;
	bool UseStereo = true;
	bool UseCDMusic = false;
	bool UseDigitalMusic = true;
	bool UseReverb = true;
	bool Use3dHardware = true;
	bool LowSoundQuality = false;
	bool ReverseStereo = false;
	int Latency = 40;
	AudioFrequency OutputRate = 44100;
	int Channels = 16;            // Deus Ex's EffectsChannels; the channels in use are SetChannelCount's
	uint8_t MusicVolume = 160;
	uint8_t SoundVolume = 200;
	uint8_t SpeechVolume = 255;   // Deus Ex's Speech slider
	// Deus Ex: the volumes as set (SET, the ini), which GET reads and the ini
	// saves; the three above are those playing, which a menu's slider also
	// moves as it goes (SetInstant*Volume), as the original's class
	// defaults and subsystem differ.
	uint8_t MusicVolumeSetting = 160;
	uint8_t SoundVolumeSetting = 200;
	uint8_t SpeechVolumeSetting = 255;
	float AmbientFactor = 0.7f;
	float DopplerSpeed = 6500.0f; // Deus Ex: the speed of sound for its ambient-only Doppler, units a second
	// The subsystem's own copies, which a SET holds as Galaxy's PostEditChange
	// (0x10605ad0) holds them, AmbientFactor to 0-10 and DopplerSpeed to
	// 1-100,000, where GET and the ini give the value as set; as loaded at
	// the start (galaxy-dll.md, Settings)
	float AmbientFactorInUse = 0.7f;
	float DopplerSpeedInUse = 6500.0f;
	// Galaxy's config properties DXEngine keeps no member for (UseDirectSound)
	NativeConfigProperties Extra;

	void LoadProperties(const NameString& from = "") override;
	void SaveConfig() override;

	// A config property of the original's UGalaxyAudioSubsystem: any other
	// name GET and SET answer "Unrecognized property"
	bool HasProperty(const NameString& propertyName) const;
	std::string GetPropertyAsString(const NameString& propertyName) const override;
	void SetPropertyFromString(const NameString& propertyName, const std::string& value) override;
	void SetFromText(const NameString& propertyName, const std::string& value);

	void InitDevice();
	void ShutdownDevice();
	void SetViewport(UViewport* InViewport);
	UViewport* GetViewport() { return m_Viewport; }

	void Update();

	bool PlaySound(UActor* Actor, int Id, USound* Sound, vec3 Location, float Volume, float Radius, float Pitch, bool isTalk);
	void StopSound(UActor* Actor, int Id);
	// Galaxy's StopSoundId (0x10607ef0), as HX's ClientStopSound calls it: the
	// first sound of the ID, its bNoOverride bit aside
	void StopSoundIdAnyOverride(int Id);
	int SoundId(UObject* Object, int Slot);
	void ActorDestroyed(UActor* Actor);
	// Every sound stopped, the music playing on, as Galaxy's SetViewport
	// given the viewport it has: a map's load (galaxy-dll.md, playing a
	// sound).
	void StopEffects();
	// The sounds and the music stopped, and the viewport let go of.
	void StopSounds();

	// Galaxy's console words (UGalaxyAudioSubsystem::Exec)
	bool Exec(const std::string& line, ExecOutput& out);

	// ASTAT's overlay, a line each with where it goes on the canvas, none
	// while ASTAT AUDIO is off (UGalaxyAudioSubsystem::PostRender)
	struct StatLine
	{
		float X = 0.0f;
		float Y = 0.0f;
		std::string Text;
	};
	void GetStatLines(Array<StatLine>& lines) const;
	// ASTAT AUDIO's and ASTAT DETAIL's, as Galaxy's two flags (its
	// subsystem's 0x6c and 0x70)
	bool ShowChannels = false;
	bool ShowChannelDetail = false;

	AudioDevice* GetDevice() { return m_Device.get(); }

	// The sounds playing and the song: kept while they play. A playing
	// sound's actor may be made None, and it plays on where it was; an
	// ambient sound's is kept.
	void Mark(GCMarker& marker) override;
	// SoundSerials and the reverb zone let go of the dying (GC::IsDying).
	void PurgeDying();

private:
	void SetChannelCount();
	void StartAmbience();
	void UpdateAmbience();
	void UpdateSounds(float timeStep);
	void UpdateObstruction(PlayingSound& Playing, float timeStep);
	void GalaxyVoice(const PlayingSound& Playing, int& volume, int& panning);

	void UpdateLipSync(PlayingSound& Playing, int channel);
	void UpdateMusic(float timeStep);
	void UpdateReverb();
	void StopSound(size_t index);

	static float SoundPriority(UViewport* Viewport, vec3 Location, float Volume, float Radius);

	UViewport* m_Viewport = nullptr;

	std::unique_ptr<AudioDevice> m_Device;
	Array<PlayingSound> PlayingSounds;
	// StartAmbience's runs of the level's actors on the scene's workers:
	// each run's actors with an ambient sound in reach, in order, kept from
	// frame to frame
	Array<Array<UActor*>> AmbientFound;
	UMusic* CurrentSong = nullptr;
	int CurrentSection = 255;
	int FreeSlot = 0x07ffffff;

	// Each object's own number in the IDs of the sounds it plays, given the
	// first time it plays one (SoundId).
	std::unordered_map<UObject*, int> SoundSerials;
	int NextSoundSerial = 1;
	std::chrono::steady_clock::time_point m_LastUpdateTime;

	// Galaxy's music fade (its subsystem's at 0x900): 1, but while a
	// transition fades the song out, falling past 0 through the hold after it
	// (UpdateMusic; galaxy-dll.md, Music).
	float m_MusicFade = 1.0f;

	// The reverb zone last set on the device, so it is set again only when it
	// changes (galaxy-dll.md, Reverb).
	UZoneInfo* m_ReverbZone = nullptr;

	// RECORDSOUND's recording until its ENDRECORDSOUND, as Galaxy's (its
	// hWaveIn and one buffer of 64 KB): the microphone, at 8 kHz, and the
	// samples it has given, at most 32,768, 4.096 s (ReadRecording)
	enum { RecordRate = 8000, RecordSamples = 32768 };
	std::unique_ptr<AudioCapture> Recording;
	Array<int16_t> RecordedSamples;
	void ReadRecording();
	void EndRecordSound();
};
