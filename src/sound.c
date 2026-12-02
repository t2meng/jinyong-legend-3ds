

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <3ds.h>
#include "sound.h"
#include "WavLib.h"

bool soundEnabled;

FSOUND_SAMPLE SFX[NUMSFX];

int SFXMasterVolume = 128;
int MasterVolume = 128;
int channel;

int isMusicPlaying = 0;
Mix_Music * lastPlayed;
int musicPaused = 0;

void soundInit()
{
	int i;
	for(i=0;i<NUMSFX;i++)
	{
		SFX[i].used=false;
	}

	if(csndInit()==0)soundEnabled=true;
	else soundEnabled=false;
}

// Release CSND before sleeping. Keep decoded samples for the returning session.
static bool reopenCsnd;
void soundSuspend(void)
{
    if (!soundEnabled) return;
    for (int ch = 8; ch <= 15; ++ch)
        CSND_SetPlayState(ch, 0);
    csndExecCmds(true);
    csndExit();
    soundEnabled = false;
    reopenCsnd = true;
}

void soundResume(void)
{
    if (!reopenCsnd) return;
    soundEnabled = csndInit() == 0;
    reopenCsnd = !soundEnabled;
    if (soundEnabled && isMusicPlaying && !musicPaused)
        Mix_PlayMusic(lastPlayed, lastPlayed->loop);
}

void soundClose()
{
	int i;

	Mix_HaltMusic();

	for(i=0;i<NUMSFX;i++)
	{
		if(SFX[i].used)
		{
			if(SFX[i].data)
			{
				linearFree(SFX[i].data);
				SFX[i].data=NULL;
			}
			SFX[i].used=false;
		}
	}
	if(soundEnabled)csndExit();
}

FILE* openFile(const char* fn, const char* mode)
{
	if(!fn || !mode)return NULL;
	return fopen(fn, mode);
}

static bool loadSFX(FSOUND_SAMPLE *sample, const char *filename)
{
	WAVInfo_t wave = WAV_Open(filename);
	if (!wave) return false;

	int channels = WAV_Channels(wave);
	int bits = WAV_BitsPerSample(wave);
	long sampleRate = WAV_SampleFreq(wave);
	if (channels <= 0 || (bits != 8 && bits != 16) || sampleRate <= 0) {
		WAV_Free(wave);
		return false;
	}

	long sampleCount;
	u8 *data = WAV_GetData(wave, &sampleCount);
	WAV_Free(wave);
	if (!data) return false;
	if (sampleCount < channels || sampleCount % channels != 0) {
		free(data);
		return false;
	}

	// WAV_GetData counts interleaved samples. Keep one sample per frame.
	size_t frames = sampleCount / channels;
	size_t bytesPerSample = bits / 8;
	u32 size = frames * bytesPerSample;
	u8 *mono = linearMemAlign(size, 0x80);
	if (!mono) {
		free(data);
		return false;
	}

	if (channels == 1) {
		memcpy(mono, data, size);
	} else if (bits == 8) {
		for (size_t frame = 0; frame < frames; frame++)
			mono[frame] = data[frame * channels];
	} else {
		u16 *output = (u16 *)mono;
		const u16 *input = (const u16 *)data;
		for (size_t frame = 0; frame < frames; frame++)
			output[frame] = input[frame * channels];
	}
	free(data);

	*sample = (FSOUND_SAMPLE){
		.data = mono,
		.size = size,
		.format = bits == 8 ? SOUND_FORMAT_8BIT : SOUND_FORMAT_16BIT,
		.sampleRate = sampleRate,
		.used = true,
	};
	return true;
}

int FSOUND_Init(u32 freq, u32 bps, u32 unkn)
{
	return soundEnabled;
}

int FSOUND_GetSFXMasterVolume()
{
	return SFXMasterVolume;
}

int FMUSIC_GetMasterVolume(FMUSIC_MODULE* s)
{
	return MasterVolume;
}

void FMUSIC_SetMasterVolume(FMUSIC_MODULE* s, u8 volume)
{
	MasterVolume = volume;
}

void FSOUND_SetSFXMasterVolume(u8 volson)
{
	SFXMasterVolume = volson;
}

void FSOUND_PlaySound(int chl,FSOUND_SAMPLE* s)
{
	if(!s || !s->used || !s->data || !soundEnabled || SFXMasterVolume == 0)return;

	channel++;
	channel%=7;

	csndPlaySound(channel+8, s->format, s->sampleRate, (float)SFXMasterVolume/MIX_MAX_VOLUME, 0.0, (u32*)s->data, (u32*)s->data, s->size);
}

void FMUSIC_StopSong(FMUSIC_MODULE* s)
{
	CSND_SetPlayState(15, 0);//Stop music audio playback.
	csndExecCmds(0);
}

void FMUSIC_PlaySong(FMUSIC_MODULE* s)
{
	int flag;
	if(!s || !s->used || !s->data || !soundEnabled || MasterVolume == 0)return;
	flag = s->format;
	if(s->loop) flag |= SOUND_REPEAT;
	csndPlaySound(15, flag, s->sampleRate, (float)MasterVolume/MIX_MAX_VOLUME, 0.0, (u32*)s->data, (u32*)s->data, s->size);
}


FSOUND_SAMPLE* FSOUND_Sample_Load(int flag, const char * f,int a, int b, int c)
{
	int i;
	for(i=0;i<NUMSFX;i++)
	{
		if(!SFX[i].used)
		{
			return loadSFX(&SFX[i], f) ? &SFX[i] : NULL;
		}
	}
	return NULL;
}

FMUSIC_MODULE* FMUSIC_LoadSong(const char * f)
{
	int i;
	for(i=0;i<NUMSFX;i++)
	{
		if(!SFX[i].used)
		{
			return loadSFX(&SFX[i], f) ? &SFX[i] : NULL;
		}
	}
	return NULL;
}

void FSOUND_Close()
{
	return;
}

void Mix_CloseAudio()
{
	return;
}


void FMUSIC_SetLooping(FMUSIC_MODULE* s, bool flag)
{
	if (s)
		s->loop=flag;
}

void FSOUND_Sample_Free(FSOUND_SAMPLE* s)
{
	if(s) {
		if (s->data)
			linearFree(s->data);
		s->size=0;
		s->used=false;
		s->loop=false;
	}
}


void FMUSIC_FreeSong(FMUSIC_MODULE* s)
{
	if(s) {
		if (s->data)
			linearFree(s->data);
		s->size=0;
		s->used=false;
		s->loop=false;
	}
}

void Mix_FreeChunk(Mix_Chunk* s)
{
	if(s) {
		if (s->data)
			linearFree(s->data);
		s->size=0;
		s->used=false;
		s->loop=false;
	}
}

void Mix_FreeMusic(Mix_Music* s)
{
	if(s) {
		if (s->data)
			linearFree(s->data);
		s->size=0;
		s->used=false;
		s->loop=false;
	}
}

int Mix_PlayChannel(int channel, Mix_Chunk *s, int loops)
{
	if(!s || !s->used || !s->data || !soundEnabled || SFXMasterVolume == 0) return -1;

	channel++;
	channel%=7;
	if(loops) s->format |= SOUND_REPEAT;
	else s->format &= ~SOUND_REPEAT;

	csndPlaySound(channel+8, s->format, s->sampleRate, (float)SFXMasterVolume/MIX_MAX_VOLUME, 0.0, (u32*)s->data, (u32*)s->data, s->size);
	
	return 0;
}

int Mix_PlayMusic(Mix_Music * s , int loops )
{
	int flag;
	if(!s || !s->used || !s->data || !soundEnabled || MasterVolume == 0) return -1;
	lastPlayed = s;
	s->loop = loops != 0;
	musicPaused = 0;
	flag = s->format;
	if (loops) flag |= SOUND_REPEAT;
	csndPlaySound(15, flag, s->sampleRate, (float)MasterVolume/MIX_MAX_VOLUME, 0.0, (u32*)s->data, (u32*)s->data, s->size);
	isMusicPlaying = 1;
	return 0;
}

int Mix_PlayingMusic()
{
	return isMusicPlaying;
}

int Mix_OpenAudio( int audio_rate, u16 audio_format, int audio_channels, int bufsize ){
	return FSOUND_Init(audio_rate, 0, 0);
}

void Mix_VolumeMusic( int volume ){
	MasterVolume = volume;
}

void Mix_VolumeChunk(Mix_Chunk *chunk, int volume){
	SFXMasterVolume = volume;
}

Mix_Chunk * Mix_LoadWAV(const char * f) {
	return FSOUND_Sample_Load(0, f,0, 0, 0);
}

Mix_Music * Mix_LoadMUS(const char *f){
	return FMUSIC_LoadSong(f);
}

void Mix_HaltMusic()
{
	isMusicPlaying = musicPaused = 0;
	lastPlayed = NULL;
	if (!soundEnabled) return;
	
	CSND_SetPlayState(15, 0);//Stop music audio playback.
	CSND_UpdateInfo(0);
}

void Mix_PauseMusic()
{
	
	CSND_SetPlayState(15, 0);//Stop music audio playback.
	CSND_UpdateInfo(0);
	musicPaused = 1;
}

int Mix_PausedMusic()
{
	return musicPaused;
}

void Mix_ResumeMusic()
{
	Mix_PlayMusic(lastPlayed , 1 );
	musicPaused=0;
}


const char * Mix_GetError(){
	return SDL_GetError();
}
