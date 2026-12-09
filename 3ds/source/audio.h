#pragma once
#include <3ds.h>

// Streams Ogg Vorbis files (Tremor) to NDSP channels from a decoder thread. Up to two streams per song: the
// music (instrumental and opponent vocals) is the master clock, the player's vocals follow it.

bool audioInit(void);
bool audioReady(void); // false without the DSP firmware: the game runs silent on the system timer
void audioExit(void);
bool audioOpen(int slot, const char *path);
void audioClose(int slot);
void audioSetLoop(int slot, bool loop); // menu music
void audioPlay(void);            // starts every open stream on the same audio frame
void audioPause(bool paused);
void audioSetVolume(int slot, float volume);
double audioPositionMs(void);    // playback position of stream 0, in milliseconds
bool audioFinished(void);        // stream 0 played to its end
u32 audioDecodeUsecPerSec(void); // decoder CPU time per second of audio (performance readout)
void audioDebug(char *out, int size);

// Short sound effects, fully decoded in memory.
typedef struct Sfx Sfx;
Sfx *sfxLoad(const char *path);
void sfxFree(Sfx *s);
void sfxPlay(Sfx *s, float volume);
