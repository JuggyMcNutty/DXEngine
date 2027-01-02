#pragma once

// The original's random numbers: every one is appRand's, the C runtime's
// rand (Core.dll 0x101232d0, 0x101232e0), 0 to 32,767, a sequence each step
// of which is the last's times 214,013 plus 2,531,011.
void SeedRandom(unsigned int Seed); // As the original seeds rand: once, from the clock
int AppRand(); // 0 to 32,767
float FRand(); // AppRand over 32,767: 0 to 1, both among them
float FRandRange(float Min, float Max);

// The same for what is drawn alone (the lights' flicker, the fire textures):
// a sequence of its own, so that the frame rate leaves the game's draws be
int DrawRand();
float DrawFRand();

// Lockstep's hold of the two sequences (Lockstep.h)
extern int RandomDraws; // the game's draws counted
unsigned int RandomState();
void SetRandomState(unsigned int state);
void SetDrawRandomState(unsigned int state);
