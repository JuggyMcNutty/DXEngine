
#include "Precomp.h"
#include "UParticleIterator.h"
#include "Packages/Engine/Actors/UActor.h"
#include "Math/floating.h"
#include "Utils/Random.h"
#include <algorithm>

// The original's behaviour: dx-reverse-info/deusex-dll.md, particles and lasers.

void UParticleIterator::UpdateParticles(float deltaTime)
{
	auto particles = Particles();
	float fullLife = OwnerLifeSpan();
	bool anyAlive = false;
	auto R = X87::Round; // the sums in the original's order (0x1001ac50)

	for (int i = 0; i < 64; i++)
	{
		DXParticle& p = particles[i];
		if (!p.Active())
			continue;

		// Ages while its life is above 0 -- one whose life is 0 lives on --
		// and one whose life runs out is deleted
		if (p.LifeSpan > 0.0f)
		{
			double left = R((double)p.LifeSpan - deltaTime);
			p.LifeSpan = (float)left;
			if (left <= 0.0)
				p.LifeSpan = -1.0f;
		}
		if (p.LifeSpan < 0.0f)
		{
			DeleteParticle(i);
			continue;
		}
		anyAlive = true;
		double age = R((double)fullLife - p.LifeSpan);

		// Drifts: the initial horizontal velocity plus a new random offset
		// each update, from +2 down to -3 as the number drawn goes up
		p.Velocity.x = (float)R((float)R((double)p.InitVel.x + 2.0) - R(FRand() * 5.0));
		p.Velocity.y = (float)R((float)R((double)p.InitVel.y + 2.0) - R(FRand() * 5.0));

		// Rises or falls: with the generator's gravity a fifth of the
		// zone's; else the initial Z velocity plus the age at the rise rate,
		// give or take a tenth
		if (bOwnerUsesGravity())
			p.Velocity.z = (float)R(R(R((double)deltaTime * OwnerZoneGravity()) * 0.2) + p.Velocity.z);
		else
		{
			double share = R(R(FRand() * 0.2) + 0.9);
			p.Velocity.z = (float)R(R(share * R(age * OwnerRiseRate())) + p.InitVel.z);
		}

		// Grows with age, (age + 1) times the generator's draw scale held to
		// 0.01 to 3, when asked
		p.DrawScale = bOwnerScales() ? (float)std::clamp(R(R(age + 1.0) * OwnerDrawScale()), 0.01, 3.0) : OwnerDrawScale();

		// Fades with its remaining life, when asked
		p.ScaleGlow = bOwnerFades() && fullLife != 0.0f ? p.LifeSpan / fullLife : 1.0f;

		// Moves by its velocity
		p.Location.x = (float)R(R((double)deltaTime * p.Velocity.x) + p.Location.x);
		p.Location.y = (float)R((double)(float)R((double)deltaTime * p.Velocity.y) + p.Location.y);
		p.Location.z = (float)R((double)(float)R((double)deltaTime * p.Velocity.z) + p.Location.z);
	}

	// The proxy is hidden while no particle lives
	if (UActor* proxy = Proxy())
		proxy->bHidden() = !anyAlive;
}

UActor* UParticleIterator::CurrentItem()
{
	UActor* proxy = Proxy();
	int i = Index();
	if (!proxy || i < 0 || i >= 64)
		return nullptr;

	auto particles = Particles();
	DXParticle& p = particles[i];
	if (!p.Active())
		return nullptr;

	vec3 location = p.Location;
	if (!proxy->SetLocation(location))
	{
		DeleteParticle(i);
		return nullptr;
	}
	proxy->DrawScale() = p.DrawScale;
	proxy->ScaleGlow() = p.ScaleGlow;
	return proxy;
}

void UParticleIterator::DeleteParticle(int i)
{
	auto particles = Particles();
	if (particles[i].Active())
	{
		particles[i].SetActive(false);
		NextFreeParticle() = i;
	}
}
