/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include "Audio.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

namespace OpenXcom
{

namespace Audio
{

namespace
{

const int CHANNEL_COUNT = 16;
const int RESERVED_CHANNELS = 5;
const int UI_CHANNEL_FIRST = 1;
const int UI_CHANNEL_LAST = 2;

MIX_Mixer *mixer = nullptr;
MIX_Track *channels[CHANNEL_COUNT] = {};
MIX_Track *musicTrack = nullptr;
MIX_Track *hookTrack = nullptr;
SDL_AudioStream *hookStream = nullptr;
SDL_AudioSpec hookSpec = {};
MusicHook hookFunction = nullptr;
void *hookUserData = nullptr;
std::vector<Uint8> hookBuffer;
int musicVolume = MAX_VOLUME;

/**
 * Feeds the music hook's output to the mixer when it asks for more.
 */
void SDLCALL feedHook(void *, SDL_AudioStream *stream, int additionalAmount, int)
{
	if (!hookFunction || additionalAmount <= 0)
	{
		return;
	}
	int frameSize = SDL_AUDIO_FRAMESIZE(hookSpec);
	int len = (additionalAmount + frameSize - 1) / frameSize * frameSize;
	hookBuffer.assign(len, 0);
	hookFunction(hookUserData, hookBuffer.data(), len);
	SDL_PutAudioStreamData(stream, hookBuffer.data(), len);
}

/**
 * Converts a volume from 0 to MAX_VOLUME into a gain.
 */
float toGain(int volume)
{
	return SDL_clamp(volume, 0, MAX_VOLUME) / (float)MAX_VOLUME;
}

}

/**
 * Opens the audio device and sets up the channels.
 * @param sampleRate Output frequency in Hz.
 * @param format Output sample format.
 * @param sampleFrames Preferred size of the device buffer, in sample frames.
 * @return True if audio is available.
 */
bool init(int sampleRate, SDL_AudioFormat format, int sampleFrames)
{
	SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(sampleFrames).c_str());
	SDL_AudioSpec spec = { format, 2, sampleRate };
	mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
	if (!mixer)
	{
		return false;
	}

	for (MIX_Track *&channel : channels)
	{
		channel = MIX_CreateTrack(mixer);
	}
	musicTrack = MIX_CreateTrack(mixer);
	hookTrack = MIX_CreateTrack(mixer);
	return true;
}

/**
 * Closes the audio device, stopping everything playing.
 */
void quit()
{
	if (!mixer)
	{
		return;
	}
	// Before the mixer, as closing its device frees any audio streams left
	MIX_SetTrackAudioStream(hookTrack, nullptr);
	SDL_DestroyAudioStream(hookStream);
	MIX_DestroyMixer(mixer);
	mixer = nullptr;
	std::fill(std::begin(channels), std::end(channels), nullptr);
	musicTrack = nullptr;
	hookTrack = nullptr;
	hookStream = nullptr;
	hookFunction = nullptr;
}

/**
 * Loads a sound or music file.
 * @param io Stream with the file data, closed when done.
 * @param predecode Decode it all now instead of while playing.
 * @return The loaded audio, or nullptr on failure.
 */
MIX_Audio *load(SDL_IOStream *io, bool predecode)
{
	return MIX_LoadAudio_IO(mixer, io, predecode, true);
}

/**
 * Plays a sound on a channel.
 * @param channel Channel to use, -1 for any free channel past the reserved ones.
 * @param audio Sound to play.
 * @param loops Times to repeat the sound, -1 for forever.
 * @return Channel the sound is playing on, -1 on failure.
 */
int playChannel(int channel, MIX_Audio *audio, int loops)
{
	if (!mixer)
	{
		SDL_SetError("Audio is not available");
		return -1;
	}
	if (channel < 0)
	{
		for (int i = RESERVED_CHANNELS; i < CHANNEL_COUNT && channel < 0; ++i)
		{
			if (!MIX_TrackPlaying(channels[i]))
			{
				channel = i;
			}
		}
		if (channel < 0)
		{
			SDL_SetError("No free channels available");
			return -1;
		}
	}
	else if (channel >= CHANNEL_COUNT)
	{
		SDL_SetError("Invalid channel %d", channel);
		return -1;
	}

	MIX_Track *track = channels[channel];
	MIX_SetTrackStereo(track, nullptr);
	SDL_PropertiesID options = SDL_CreateProperties();
	SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
	bool played = MIX_SetTrackAudio(track, audio) && MIX_PlayTrack(track, options);
	SDL_DestroyProperties(options);
	return played ? channel : -1;
}

/**
 * Pans a channel like SDL_mixer 2 did for stereo output: sounds to the
 * side are quieter in the opposite speaker, as if heard around one's head.
 * @param channel Channel to pan.
 * @param angle Direction in degrees, 0 is ahead and 90 is to the right.
 * @param distance Distance from 0 (near) to 255 (far).
 */
void setChannelPosition(int channel, int angle, int distance)
{
	if (!mixer || channel < 0 || channel >= CHANNEL_COUNT)
	{
		return;
	}
	angle = SDL_abs(angle) % 360;
	float left = 1.0f, right = 1.0f;
	if (angle < 90)
	{
		left = 1.0f - angle / 89.0f;
	}
	else if (angle < 180)
	{
		left = (angle - 90) / 89.0f;
	}
	else if (angle < 270)
	{
		right = 1.0f - (angle - 180) / 89.0f;
	}
	else
	{
		right = (angle - 270) / 89.0f;
	}
	float closeness = (255 - SDL_clamp(distance, 0, 255)) / 255.0f;
	MIX_StereoGains gains = { left * closeness, right * closeness };
	MIX_SetTrackStereo(channels[channel], &gains);
}

/**
 * Sets the volume of a channel, kept for every sound played on it.
 * @param channel Channel to change, -1 for all of them.
 * @param volume Volume from 0 to MAX_VOLUME.
 */
void setChannelVolume(int channel, int volume)
{
	if (!mixer || channel >= CHANNEL_COUNT)
	{
		return;
	}
	if (channel < 0)
	{
		for (MIX_Track *track : channels)
		{
			MIX_SetTrackGain(track, toGain(volume));
		}
	}
	else
	{
		MIX_SetTrackGain(channels[channel], toGain(volume));
	}
}

/**
 * Stops a channel.
 * @param channel Channel to stop, -1 for all of them.
 */
void haltChannel(int channel)
{
	fadeOutChannel(channel, 0);
}

/**
 * Fades out a channel.
 * @param channel Channel to fade out, -1 for all of them.
 * @param ms Length of the fade in milliseconds.
 */
void fadeOutChannel(int channel, int ms)
{
	if (!mixer || channel >= CHANNEL_COUNT)
	{
		return;
	}
	for (int i = 0; i < CHANNEL_COUNT; ++i)
	{
		if (channel < 0 || channel == i)
		{
			MIX_StopTrack(channels[i], MIX_TrackMSToFrames(channels[i], ms));
		}
	}
}

/**
 * Checks if a channel is playing.
 * @param channel Channel to check, -1 for any of them.
 * @return True if it's playing.
 */
bool isChannelPlaying(int channel)
{
	if (!mixer || channel >= CHANNEL_COUNT)
	{
		return false;
	}
	for (int i = 0; i < CHANNEL_COUNT; ++i)
	{
		if ((channel < 0 || channel == i) && MIX_TrackPlaying(channels[i]))
		{
			return true;
		}
	}
	return false;
}

/**
 * Gets a UI channel that isn't playing anything.
 * @return Channel number, -1 if they're all busy.
 */
int getFreeUiChannel()
{
	for (int i = UI_CHANNEL_FIRST; i <= UI_CHANNEL_LAST; ++i)
	{
		if (!isChannelPlaying(i))
		{
			return i;
		}
	}
	return -1;
}

/**
 * Plays a music track, replacing any music playing.
 * @param music Music to play.
 * @param loops Times to repeat the music, -1 for forever.
 * @return True on success.
 */
bool playMusic(MIX_Audio *music, int loops)
{
	if (!mixer)
	{
		SDL_SetError("Audio is not available");
		return false;
	}
	SDL_PropertiesID options = SDL_CreateProperties();
	SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
	bool played = MIX_SetTrackAudio(musicTrack, music) && MIX_PlayTrack(musicTrack, options);
	SDL_DestroyProperties(options);
	return played;
}

/**
 * Plays music generated by a callback, which is called from the audio thread.
 * It's mixed alongside the music track at full volume, so it should apply
 * the music volume itself. The callback can replace itself while running.
 * @param hook Callback generating the music, nullptr to stop it.
 * @param userData Data passed to the callback.
 * @param spec Format the callback generates.
 */
void hookMusic(MusicHook hook, void *userData, const SDL_AudioSpec *spec)
{
	if (!mixer || (!hook && !hookStream))
	{
		return;
	}
	if (!hookStream)
	{
		SDL_AudioSpec mixerSpec;
		MIX_GetMixerFormat(mixer, &mixerSpec);
		hookSpec = *spec;
		hookStream = SDL_CreateAudioStream(&hookSpec, &mixerSpec);
		SDL_SetAudioStreamGetCallback(hookStream, feedHook, nullptr);
		MIX_SetTrackAudioStream(hookTrack, hookStream);
	}

	SDL_LockAudioStream(hookStream);
	hookFunction = hook;
	hookUserData = userData;
	SDL_ClearAudioStream(hookStream);
	if (hook && memcmp(&hookSpec, spec, sizeof(hookSpec)) != 0)
	{
		hookSpec = *spec;
		SDL_SetAudioStreamFormat(hookStream, &hookSpec, nullptr);
	}
	SDL_UnlockAudioStream(hookStream);

	if (hook && !MIX_TrackPlaying(hookTrack))
	{
		MIX_PlayTrack(hookTrack, 0);
	}
}

/**
 * Stops the music track.
 */
void haltMusic()
{
	fadeOutMusic(0);
}

/**
 * Fades out the music track.
 * @param ms Length of the fade in milliseconds.
 */
void fadeOutMusic(int ms)
{
	if (mixer)
	{
		MIX_StopTrack(musicTrack, MIX_TrackMSToFrames(musicTrack, ms));
	}
}

/**
 * Pauses the music, both the track and any hook.
 */
void pauseMusic()
{
	if (mixer)
	{
		MIX_PauseTrack(musicTrack);
		MIX_PauseTrack(hookTrack);
	}
}

/**
 * Resumes the music paused before.
 */
void resumeMusic()
{
	if (mixer)
	{
		MIX_ResumeTrack(musicTrack);
		MIX_ResumeTrack(hookTrack);
	}
}

/**
 * Sets the volume of the music track.
 * @param volume Volume from 0 to MAX_VOLUME.
 */
void setMusicVolume(int volume)
{
	musicVolume = SDL_clamp(volume, 0, MAX_VOLUME);
	if (mixer)
	{
		MIX_SetTrackGain(musicTrack, toGain(musicVolume));
	}
}

/**
 * Gets the volume of the music track.
 * @return Volume from 0 to MAX_VOLUME.
 */
int getMusicVolume()
{
	return musicVolume;
}

/**
 * Gets the format of the music track being played, as named by its decoder.
 * @return Format name, "Adlib" if no track is playing.
 */
std::string getMusicFormat()
{
	MIX_Audio *music = mixer && MIX_TrackPlaying(musicTrack) ? MIX_GetTrackAudio(musicTrack) : nullptr;
	if (!music)
	{
		return "Adlib";
	}
	return SDL_GetStringProperty(MIX_GetAudioProperties(music), MIX_PROP_AUDIO_DECODER_STRING, "?");
}

}

}
