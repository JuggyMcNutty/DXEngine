
#include "Precomp.h"
#include "Random.h"

static unsigned int s_Game = 1;
static unsigned int s_Draw = 1;

static int Next(unsigned int& state)
{
	state = state * 214013u + 2531011u;
	return (state >> 16) & 0x7fff;
}

void SeedRandom(unsigned int Seed)
{
	s_Game = Seed;
	s_Draw = Seed ^ 0x5bd1e995u;
}

int RandomDraws = 0;

int AppRand()
{
	RandomDraws++;
	return Next(s_Game);
}

float FRand()
{
	return AppRand() / 32767.0f;
}

float FRandRange(float Min, float Max)
{
	return Min + (Max - Min) * FRand();
}

int DrawRand()
{
	return Next(s_Draw);
}

float DrawFRand()
{
	return DrawRand() / 32767.0f;
}

unsigned int RandomState()
{
	return s_Game;
}

void SetRandomState(unsigned int state)
{
	s_Game = state;
}

void SetDrawRandomState(unsigned int state)
{
	s_Draw = state;
}
