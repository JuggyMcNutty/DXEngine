
#include "Precomp.h"
#include "UActor.h"
#include "Utils/Logger.h"
#include "VM/ScriptCall.h"
#include "VM/Frame.h"
#include "Packages/Engine/Resources/Mesh/ULodMesh.h"
#include "Engine.h"

bool UActor::HasAnim(const NameString& sequence)
{
	return Mesh() && Mesh()->GetSequence(sequence);
}

bool UActor::IsAnimating()
{
	// The original's execIsAnimating (Engine.dll 0x103e15c0): a sequence,
	// tweening into it at a rate or playing at one -- a conversation's player
	// tweens to his turn before he breathes
	if (AnimSequence().IsNone())
		return false;
	return AnimFrame() < 0.0f ? TweenRate() != 0.0f : AnimRate() != 0.0f;
}

void UActor::FinishAnim()
{
	if (bAnimLoop())
	{
		bAnimLoop() = false;
		bAnimFinished() = false;
	}

	// The original's execFinishAnim (Engine.dll 0x103dff60): no wait with no
	// sequence, with nothing playing or tweening, or with the frame at
	// AnimLast or past; else the latent wait, which its poll ends once the
	// animation has finished (bAnimFinished, PollLatentAction): a non-loop's
	// end, a tween's end with no rate to go on at, a loop's AnimLast while
	// the wait runs
	if (!StateFrame || AnimSequence().IsNone())
		return;
	bool moving = AnimFrame() < 0.0f ? TweenRate() != 0.0f : AnimRate() != 0.0f;
	if (!moving || AnimFrame() >= AnimLast())
		return;
	StateFrame->LatentState = LatentRunState::FinishAnim;
}

NameString UActor::GetAnimGroup(const NameString& sequence)
{
	if (Mesh())
	{
		MeshAnimSeq* seq = Mesh()->GetSequence(sequence);
		if (seq)
			return seq->Group;
	}
	return {};
}

// UnrealScript variables controlling animation:
// 
// Tweening means animating (using vertex interpolation) from the last animation's frame to the current animation's first frame
//
// Mesh          - the mesh the animation belongs to
// AnimSequence  - current active animation sequence
// AnimFrame     - how far we've gotten in an animation 0.0 to 1.0 for current animation, negative for interpolation from old animation when tweening
// AnimLast      - end point for AnimFrame (when to stop/loop). It is zero when only tweening (don't play the animation). It is the start of the last frame (1-1/numframes) when playing an animation
// AnimRate      - how far AnimFrame moves in 1 second (AnimFrame += AnimRate * timeElapsed). If negative it is a scale factor used to convert Velocity length to animation speed
// AnimMinRate   - the minimum animation speed when AnimRate is negative (negative AnimRate means it should use length(Velocity) * abs(AnimRate) as the anim speed)
// TweenRate     - how fast to move when AnimFrame is negative (AnimFrame += TweenRate * timeElapsed)
// OldAnimRate   - AnimRate from previous call to PlayAnim/LoopAnim/TweenAnim
// bAnimLoop     - true if the animation should loop when AnimLast is reached
// bAnimNotify   - true if animation notify events should be fired when animating
// bAnimFinished - true if AnimLast was reached and there's no looping

// A sequence's rates and ends as the original works them out (execPlayAnim,
// Engine.dll 0x103e0160), at the x87's precision (X87), each stored a float:
// a script's rate a frame of it, its last frame, and the rate that tweens a
// frame over a time
static float RateOver(float rate, const MeshAnimSeq* seq)
{
	return (float)X87::Round(X87::Round((double)rate * seq->Rate) / seq->NumFrames);
}

static float LastFrame(int frames)
{
	return (float)X87::Round(1.0 - X87::Round(1.0 / frames));
}

static float TweenOver(int frames, double time)
{
	return (float)X87::Round(1.0 / X87::Round(frames * time));
}

// A velocity-scaled rate, under 0, at the actor's speed
static double SpeedRate(float rate, const vec3& velocity)
{
	auto R = X87::Round;
	double speed = R(std::sqrt(R(R(R((double)velocity.x * velocity.x) + R((double)velocity.y * velocity.y)) + R((double)velocity.z * velocity.z))));
	return -R(speed * rate);
}

// The tween into a sequence, as the original's execPlayAnim (Engine.dll
// 0x103e0160) and execLoopAnim (0x103e05e0) set it after the sequence's rate
// and last frame. A one-frame sequence tweens its whole frame over the time
// given, or in 0.1 s. Else a time given tweens a frame over it; -1, the
// default, tweens a frame at the last animation's rate -- in 0.025 s a frame
// after a tween or nothing, or at the greater of the velocity's rate and half
// the new rate after a velocity-scaled one; 0, or any other, tweens nothing
// and starts the frame a shade past 0 (noTweenFrame). The caller makes the
// default 0 when nothing played before: there is nothing to tween from.
void UActor::TweenIntoAnim(const MeshAnimSeq* seq, float tweenTime, float noTweenFrame)
{
	if (AnimLast() == 0.0f)
	{
		AnimMinRate() = 0.0f;
		bAnimNotify() = false;
		OldAnimRate() = 0.0f;
		TweenRate() = tweenTime > 0.0f ? 1.0f / tweenTime : 10.0f;
		AnimRate() = 0.0f;
		AnimFrame() = -1.0f / seq->NumFrames;
	}
	else if (tweenTime > 0.0f)
	{
		TweenRate() = TweenOver(seq->NumFrames, tweenTime);
		AnimFrame() = -1.0f / seq->NumFrames;
	}
	else if (tweenTime == -1.0f)
	{
		AnimFrame() = -1.0f / seq->NumFrames;
		if (OldAnimRate() > 0.0f)
			TweenRate() = OldAnimRate();
		else if (OldAnimRate() == 0.0f)
			TweenRate() = TweenOver(seq->NumFrames, 0.025);
		else
			TweenRate() = (float)std::max(SpeedRate(OldAnimRate(), Velocity()), AnimRate() * 0.5);
	}
	else
	{
		TweenRate() = 0.0f;
		AnimFrame() = noTweenFrame;
	}
}

// The original's execPlayAnim (Engine.dll 0x103e0160; Rate 1 and TweenTime
// -1 by default): the sequence's rate and last frame, no loop, notifies as
// the sequence has them, the tween in (TweenIntoAnim), the animation packed
// for the net (changed if the same, so it goes again), and the rate kept as
// the last one's. No mesh or a sequence the mesh lacks logs and does nothing.
void UActor::PlayAnim(const NameString& sequence, float rate, float tweenTime)
{
	if (!Mesh())
	{
		LogMessage("PlayAnim: No mesh");
		return;
	}
	MeshAnimSeq* seq = Mesh()->GetSequence(sequence);
	if (!seq)
	{
		LogMessage("PlayAnim: Sequence '" + sequence.ToString() + "' not found in Mesh '" + Mesh()->Name.ToString() + "'");
		return;
	}

	SetTweenFromAnimFrame();
	if (AnimSequence().IsNone())
		tweenTime = 0.0f;
	AnimSequence() = sequence;
	AnimRate() = RateOver(rate, seq);
	AnimLast() = LastFrame(seq->NumFrames);
	bAnimFinished() = false;
	bAnimLoop() = false;
	bAnimNotify() = !seq->Notifys.empty();
	TweenIntoAnim(seq, tweenTime, 0.001f);

	vec4 old = SimAnim();
	PackSimAnim(AnimLast());
	if (SimAnim() == old)
		SimAnim().w += 1.0f;
	OldAnimRate() = AnimRate();
}

// The animation as a server sends it for a client to play (SimAnim, which
// the client unpacks; dx-reverse-info/network.md, animation): its frame, rate and
// tween rate scaled to whole numbers, and its end, negative for a loop.
void UActor::PackSimAnim(float last)
{
	SimAnim().x = AnimFrame() * 10000.0f;
	SimAnim().y = std::min(AnimRate() * 5000.0f, 32767.0f);
	SimAnim().z = TweenRate() * 1000.0f;
	SimAnim().w = last * 10000.0f;
}

// A slot's animation packed as the original's PlayBlendAnim and
// TweenBlendAnim pack it (Engine.dll 0x103e1053, 0x103e1433): the frame x
// 10,000, the rate x 10,000, the tween rate x 1,000 and the last frame x
// 10,000 as X, Y, Z and W. No game sends it: a script reads it, and a save
// keeps it.
void UActor::PackSimBlendAnim(int slot)
{
	SimBlendAnim()[slot].x = BlendAnimFrame()[slot] * 10000.0f;
	SimBlendAnim()[slot].y = BlendAnimRate()[slot] * 10000.0f;
	SimBlendAnim()[slot].z = BlendTweenRate()[slot] * 1000.0f;
	SimBlendAnim()[slot].w = BlendAnimLast()[slot] * 10000.0f;
}

// The original's execPlayBlendAnim (Engine.dll 0x103e0d80; Rate 1, TweenTime
// -1 and slot 0 by default): PlayAnim for a slot, without the main
// animation's notifies or loop. A slot with no sequence yet takes no tween
// time (0x103e0e58), so its first sequence starts untweened at 0.001, a
// one-frame one tweened in 0.1 s. Then the sequence's rate and last frame,
// and the tween in: a one-frame sequence tweens its whole frame, from -1,
// at 1 / TweenTime or 10 a second with none, its rate, least and old rates
// 0 (0x103e0eb1, 0x103e0efa) -- the head turns, one frame on every human
// mesh; else a TweenTime over 0 tweens a frame over it; -1 tweens a frame at
// OldBlendAnimRate, in 0.025 s a frame when that is 0, at the greater of the
// velocity's rate and half the new rate after a velocity-scaled one
// (0x103e0f6b); any other tweens nothing, the frame 0.001 (0x103e1040).
// SimBlendAnim packed, its W one more when all four are as they were, so
// the same animation again goes again (0x103e112d); then the rate kept as
// the slot's last.
void UActor::PlayBlendAnim(const NameString& sequenceName, float rate, float tweenTime, int blendSlot)
{
	// The original's texts; its slot message reads the mesh's name with no
	// mesh, a crash: None here
	if (blendSlot < 0 || blendSlot > 3)
	{
		LogMessage("PlayBlendAnim: BlendSlot out of range (0-3) for Mesh '" + (Mesh() ? Mesh()->Name.ToString() : std::string("None")) + "'");
		return;
	}
	if (!Mesh())
	{
		LogMessage("PlayBlendAnim: No mesh");
		return;
	}

	MeshAnimSeq* sequence = Mesh()->GetSequence(sequenceName);
	if (!sequence)
	{
		LogMessage("PlayBlendAnim: Sequence '" + sequenceName.ToString() + "' not found in Mesh '" + Mesh()->Name.ToString() + "'");
		return;
	}

	int numFrames = sequence->NumFrames;

	SetTweenFromBlendAnimFrame(blendSlot);
	if (BlendAnimSequence()[blendSlot].IsNone())
		tweenTime = 0.0f;
	BlendAnimSequence()[blendSlot] = sequenceName;
	BlendAnimRate()[blendSlot] = RateOver(rate, sequence);
	BlendAnimLast()[blendSlot] = LastFrame(numFrames);

	if (BlendAnimLast()[blendSlot] == 0.0f)
	{
		BlendAnimMinRate()[blendSlot] = 0.0f;
		OldBlendAnimRate()[blendSlot] = 0.0f;
		BlendTweenRate()[blendSlot] = tweenTime > 0.0f ? 1.0f / tweenTime : 10.0f;
		BlendAnimFrame()[blendSlot] = -1.0f / numFrames;
		BlendAnimRate()[blendSlot] = 0.0f;
	}
	else if (tweenTime > 0.0f)
	{
		BlendTweenRate()[blendSlot] = TweenOver(numFrames, tweenTime);
		BlendAnimFrame()[blendSlot] = -1.0f / numFrames;
	}
	else if (tweenTime == -1.0f)
	{
		BlendAnimFrame()[blendSlot] = -1.0f / numFrames;
		float oldRate = OldBlendAnimRate()[blendSlot];
		if (oldRate > 0.0f)
			BlendTweenRate()[blendSlot] = oldRate;
		else if (oldRate == 0.0f)
			BlendTweenRate()[blendSlot] = TweenOver(numFrames, 0.025);
		else
			BlendTweenRate()[blendSlot] = (float)std::max(SpeedRate(oldRate, Velocity()), BlendAnimRate()[blendSlot] * 0.5);
	}
	else
	{
		BlendTweenRate()[blendSlot] = 0.0f;
		BlendAnimFrame()[blendSlot] = 0.001f;
	}

	vec4 old = SimBlendAnim()[blendSlot];
	PackSimBlendAnim(blendSlot);
	if (SimBlendAnim()[blendSlot] == old)
		SimBlendAnim()[blendSlot].w += 1.0f;
	OldBlendAnimRate()[blendSlot] = BlendAnimRate()[blendSlot];
}

// The original's execTweenBlendAnim (Engine.dll 0x103e1300; slot 0 by
// default): TweenAnim for a slot, from its last pose toward the sequence's
// first frame. The sequence set with no rate, least or old rate or last
// frame (0x103e13ac); a Time over 0 tweens a frame over it, none tweens
// nothing, the frame 0; SimBlendAnim packed, never bumped (0x103e1433). A
// slot with no sequence keeps its time, unlike PlayBlendAnim's.
void UActor::TweenBlendAnim(const NameString& sequenceName, float time, int blendSlot)
{
	// The original's texts, a slot out of range PlayBlendAnim's (0x103e150d),
	// its mesh's name read with no mesh, a crash: None here
	if (blendSlot < 0 || blendSlot > 3)
	{
		LogMessage("PlayBlendAnim: BlendSlot out of range (0-3) for Mesh '" + (Mesh() ? Mesh()->Name.ToString() : std::string("None")) + "'");
		return;
	}
	if (!Mesh())
	{
		LogMessage("TweenBlendAnim: No mesh");
		return;
	}

	MeshAnimSeq* sequence = Mesh()->GetSequence(sequenceName);
	if (!sequence)
	{
		LogMessage("TweenBlendAnim: Sequence '" + sequenceName.ToString() + "' not found in Mesh '" + Mesh()->Name.ToString() + "'");
		return;
	}
	int numFrames = sequence->NumFrames;

	SetTweenFromBlendAnimFrame(blendSlot);
	BlendAnimSequence()[blendSlot] = sequenceName;
	BlendAnimLast()[blendSlot] = 0.0f;
	BlendAnimMinRate()[blendSlot] = 0.0f;
	BlendAnimRate()[blendSlot] = 0.0f;
	OldBlendAnimRate()[blendSlot] = 0.0f;
	if (time > 0.0f)
	{
		BlendTweenRate()[blendSlot] = TweenOver(numFrames, time);
		BlendAnimFrame()[blendSlot] = -1.0f / numFrames;
	}
	else
	{
		BlendTweenRate()[blendSlot] = 0.0f;
		BlendAnimFrame()[blendSlot] = 0.0f;
	}
	PackSimBlendAnim(blendSlot);
}

// The original's execLoopAnim (Engine.dll 0x103e05e0; Rate 1, TweenTime -1
// and MinRate 0 by default). The same sequence looping and moving (tweening
// at a rate, or playing at one) goes on: its rate and least rate alone
// change, the packed animation marked changed if the same. Else the sequence
// starts as PlayAnim's does, looping, its least rate MinRate of the
// sequence's own, its tween in (TweenIntoAnim) and the animation packed
// with its last frame negative, a loop's. No mesh or a sequence the mesh
// lacks logs and does nothing.
void UActor::LoopAnim(const NameString& sequence, float rate, float tweenTime, float minRate)
{
	if (!Mesh())
	{
		LogMessage("LoopAnim: No mesh");
		return;
	}
	MeshAnimSeq* seq = Mesh()->GetSequence(sequence);
	if (!seq)
	{
		LogMessage("LoopAnim: Sequence '" + sequence.ToString() + "' not found in Mesh '" + Mesh()->Name.ToString() + "'");
		return;
	}

	float minAnimRate = minRate == 0.0f ? 0.0f : (float)X87::Round(X87::Round((double)seq->Rate / seq->NumFrames) * minRate);
	bool moving = AnimFrame() < 0.0f ? TweenRate() != 0.0f : AnimRate() != 0.0f;
	if (AnimSequence() == sequence && bAnimLoop() && !AnimSequence().IsNone() && moving)
	{
		bAnimFinished() = false;
		AnimRate() = RateOver(rate, seq);
		AnimMinRate() = minAnimRate;
		vec4 old = SimAnim();
		SimAnim().y = AnimRate() * 5000.0f;
		OldAnimRate() = AnimRate();
		SimAnim().w = (1.0f - 1.0f / seq->NumFrames) * -10000.0f;
		if (SimAnim() == old)
			SimAnim().w += 1.0f;
		return;
	}

	SetTweenFromAnimFrame();
	if (AnimSequence().IsNone())
		tweenTime = 0.0f;
	AnimSequence() = sequence;
	AnimRate() = RateOver(rate, seq);
	AnimLast() = LastFrame(seq->NumFrames);
	AnimMinRate() = minAnimRate;
	bAnimFinished() = false;
	bAnimNotify() = !seq->Notifys.empty();
	bAnimLoop() = true;
	TweenIntoAnim(seq, tweenTime, 0.0001f);
	OldAnimRate() = AnimRate();
	PackSimAnim(-AnimLast());
}

// The original's execTweenAnim (Engine.dll 0x103e0bd0; Time 0 by default): a
// tween alone to the sequence's first frame, over the time, or none with no
// time, nothing playing after it and no loop, notify or last frame. No mesh
// or a sequence the mesh lacks logs and does nothing.
void UActor::TweenAnim(const NameString& sequence, float tweenTime)
{
	if (!Mesh())
	{
		LogMessage("TweenAnim: No mesh");
		return;
	}
	MeshAnimSeq* seq = Mesh()->GetSequence(sequence);
	if (!seq)
	{
		LogMessage("TweenAnim: Sequence '" + sequence.ToString() + "' not found in Mesh '" + Mesh()->Name.ToString() + "'");
		return;
	}

	SetTweenFromAnimFrame();
	bAnimFinished() = false;
	bAnimLoop() = false;
	bAnimNotify() = false;
	AnimSequence() = sequence;
	AnimLast() = 0.0f;
	AnimMinRate() = 0.0f;
	AnimRate() = 0.0f;
	OldAnimRate() = 0.0f;
	if (tweenTime > 0.0f)
	{
		TweenRate() = TweenOver(seq->NumFrames, tweenTime);
		AnimFrame() = -1.0f / seq->NumFrames;
	}
	else
	{
		TweenRate() = 0.0f;
		AnimFrame() = 0.0f;
	}
	PackSimAnim(0.0f);
}

// The sums of the ticks below at the x87's precision (X87), what the original
// stores of them floats: a frame, and the time a step leaves, that past where
// it stopped over the step it took
static float AnimStep(float from, double rate, float elapsed)
{
	return (float)X87::Round(X87::Round(rate * elapsed) + from);
}

static float TimePast(double to, float stop, float from, float elapsed)
{
	return (float)X87::Round(X87::Round(X87::Round(to - stop) * elapsed) / X87::Round(to - from));
}

// A rate, or for one under 0 the actor's speed's, never under least
static double AnimRateAt(float rate, float least, const vec3& velocity)
{
	return rate < 0.0f ? std::max((double)least, SpeedRate(rate, velocity)) : (double)rate;
}

void UActor::TickAnimation(float elapsed)
{
	// The main animation moves while a sequence is set and it tweens at a
	// rate or plays at one, as the original checks it before each pass and,
	// for the blend slots, after them (0x103a1bf9, 0x103a1fa1)
	auto moving = [this]() { return !AnimSequence().IsNone() && (AnimFrame() < 0.0f ? TweenRate() != 0.0f : AnimRate() != 0.0f); };

	// A simulated proxy pawn -- another player's or an NPC on a net client
	// -- is sent no AnimEnd, as the original's AActor::Tick decides it once
	// before the passes (0x103a1ba8-0x103a1bed: bIsPawn, a Pawn, its own
	// Role simulated proxy) and skips the three sends by it (0x103a1e34,
	// 0x103a1e88, 0x103a1f6c): its frame, its end, its finish, a loop's
	// wrap and its notifies all as any other's.
	bool sendAnimEnd = !(Role() == ROLE_SimulatedProxy && bIsPawn() && IsA("Pawn"));

	// Four passes a tick, as the original's AActor::Tick runs them (Engine.dll
	// 0x103a1aa0; engine-dll.md, the main animation's tick): each ends at a
	// notify, a loop's wrap or the sequence's end, so a long tick through a
	// fast loop plays four loops of it and leaves the rest of its time
	// unplayed. A step that ends the tick's animation leaves the time as it
	// was, for the blend slots after it.
	int passes = 0;
	while (moving() && elapsed > 0.0f && ++passes <= 4)
	{
		// If AnimFrame is positive we are doing a normal animation. If it is negative we are doing a tween animation.
		float fromAnimTime = AnimFrame();
		if (fromAnimTime >= 0.0f)
		{
			// If AnimRate is positive we are animating at a fixed rate. If it is negative we animate based on velocity (using AnimRate as a speed scale factor)
			double animRate = AnimRateAt(AnimRate(), AnimMinRate(), Velocity());
			if (animRate == 0.0)
				break;

			// Find what time will we be at the end of the animation
			float toAnimTime = AnimStep(fromAnimTime, animRate, elapsed);

			// The pass stops at the earliest notify the step crosses, the time
			// past it kept, its function called if the actor has one -- as
			// the original's, which spends the pass on a notify the actor has
			// no function for too
			if (Mesh() && bAnimNotify())
			{
				MeshAnimSeq* seq = Mesh()->GetSequence(AnimSequence());
				if (seq)
				{
					const MeshAnimNotify* first = nullptr;
					for (const MeshAnimNotify& n : seq->Notifys)
					{
						if (n.Time > fromAnimTime && n.Time <= toAnimTime && (!first || n.Time < first->Time))
							first = &n;
					}
					if (first)
					{
						elapsed = TimePast(toAnimTime, first->Time, fromAnimTime, elapsed);
						AnimFrame() = first->Time;
						if (FindEventFunction(this, first->Function))
							CallEvent(this, first->Function);
						continue;
					}
				}
			}

			// A step short of AnimLast is the tick's whole animation
			if (toAnimTime < AnimLast())
			{
				AnimFrame() = toAnimTime;
				break;
			}

			if (bAnimLoop())
			{
				// Past AnimLast a loop goes on to 1.0 in the same pass: it
				// wraps to 0 with the time past 1.0 kept for the next pass, or
				// stops where the step took it with no time left. AnimEnd when
				// the pass crossed AnimLast from below, the animation first
				// finished if a FinishAnim waits (0x103a1e20), so that the
				// wait's poll ends it after the AnimEnd.
				bool crossed = fromAnimTime < AnimLast();
				if (toAnimTime >= 1.0f)
				{
					elapsed = TimePast(toAnimTime, 1.0f, fromAnimTime, elapsed);
					AnimFrame() = 0.0f;
				}
				else
				{
					AnimFrame() = toAnimTime;
					elapsed = 0.0f;
				}
				if (crossed)
				{
					if (StateFrame && StateFrame->LatentState == LatentRunState::FinishAnim)
						bAnimFinished() = true;
					if (sendAnimEnd)
						CallEvent(this, EventName::AnimEnd);
				}
				continue;
			}

			// A non-looping animation stops at AnimLast, its rate 0 and
			// finished, with AnimEnd; the time past it is kept, and the next
			// pass ends on the rate
			elapsed = TimePast(toAnimTime, AnimLast(), fromAnimTime, elapsed);
			AnimFrame() = AnimLast();
			AnimRate() = 0.0f;
			bAnimFinished() = true;

			if (sendAnimEnd)
				CallEvent(this, EventName::AnimEnd);

			// A client that does not simulate the actor (a weapon aside) is
			// told where its animation stopped.
			if (RemoteRole() < ROLE_SimulatedProxy && !IsA("Weapon"))
			{
				SimAnim().x = AnimFrame() * 10000.0f;
				SimAnim().y = std::min(AnimRate() * 5000.0f, 32767.0f);
			}
		}
		else
		{
			// A tween up from a negative frame: short of 0 it ends the tick's
			// animation, the time as it was; reaching 0 it goes on with the
			// time past it, finished with AnimEnd when there is no rate to go
			// on at (0x103a1f26)
			double toAnimTime = X87::Round(X87::Round((double)elapsed * TweenRate()) + fromAnimTime);
			if (toAnimTime < 0.0)
			{
				AnimFrame() = (float)toAnimTime;
				break;
			}
			elapsed = TimePast(toAnimTime, 0.0f, fromAnimTime, elapsed);
			AnimFrame() = 0.0f;

			if (AnimRate() == 0.0f)
			{
				bAnimFinished() = true;
				if (sendAnimEnd)
					CallEvent(this, EventName::AnimEnd);
			}
		}
	}

	// The blend slots go on after it with the passes and the time it left,
	// as the original's (0x103a1fa1): only while it is still set and moving,
	// so not on a tick that stopped it or spent the four passes, nor, with
	// no time left, on one whose loop ended its step between AnimLast and
	// 1.0
	if (moving())
		TickBlendAnimation(elapsed, passes);
}

// The blend slots' passes, as the original's AActor::Tick runs them after
// the main animation's (Engine.dll 0x103a21d0; engine-dll.md, blend
// animations): the four passes go on from those the main animation took --
// three when its step ended the tick in its first, as it mostly does --,
// each with the time it left, while there is time. Each pass moves the
// slots in order: a tween up from a negative frame, then the rate (or a
// velocity-scaled one) up to the last frame, where the slot stops. A slot
// that ends its tween or reaches its last frame leaves the slots after it,
// and the passes after, only the time past that; one that stops is packed
// for a client that does not simulate the actor (a weapon aside), as the
// main animation's end is (0x103a2348).
void UActor::TickBlendAnimation(float elapsed, int passes)
{
	while (elapsed > 0.0f && ++passes <= 4)
	{
		for (int slot = 0; slot < 4; slot++)
		{
			float from = BlendAnimFrame()[slot];
			float last = BlendAnimLast()[slot];
			if (BlendAnimSequence()[slot].IsNone() || !(from < last))
				continue;

			if (from < 0.0f)
			{
				double to = X87::Round(X87::Round((double)elapsed * BlendTweenRate()[slot]) + from);
				if (to < 0.0)
				{
					BlendAnimFrame()[slot] = (float)to;
					continue;
				}
				elapsed = TimePast(to, 0.0f, from, elapsed);
				BlendAnimFrame()[slot] = 0.0f;
				continue;
			}

			// The rate, or a velocity-scaled one
			double rate = AnimRateAt(BlendAnimRate()[slot], BlendAnimMinRate()[slot], Velocity());
			float to = AnimStep(from, rate, elapsed);
			if (to < last)
			{
				BlendAnimFrame()[slot] = to;
				continue;
			}
			elapsed = TimePast(to, last, from, elapsed);
			BlendAnimFrame()[slot] = last;
			BlendAnimRate()[slot] = 0.0f;
			if (RemoteRole() < ROLE_SimulatedProxy && !IsA("Weapon"))
			{
				SimBlendAnim()[slot].x = BlendAnimFrame()[slot] * 10000.0f;
				SimBlendAnim()[slot].y = std::min(BlendAnimRate()[slot] * 5000.0f, 32767.0f);
			}
		}
	}
}

void UActor::SetTweenFromAnimFrame()
{
	if (Mesh())
	{
		MeshAnimSeq* seq = Mesh()->GetSequence(AnimSequence());
		if (seq)
		{
			float animFrame = std::max(AnimFrame(), 0.0f) * seq->NumFrames;
			int frame0 = (int)animFrame;
			int frame1 = frame0 + 1;
			frame0 = frame0 % seq->NumFrames;
			frame1 = frame1 % seq->NumFrames;
			TweenFromAnimFrame.V0 = (seq->StartFrame + frame0) * Mesh()->FrameVerts;
			TweenFromAnimFrame.V1 = (seq->StartFrame + frame1) * Mesh()->FrameVerts;
			TweenFromAnimFrame.T = animFrame - (float)frame0;
			TweenFromAnimFrame.Sequence = AnimSequence();
			TweenFromAnimFrame.Frame = std::max(AnimFrame(), 0.0f);
		}
		else // For safety. Should never happen.
		{
			TweenFromAnimFrame.V0 = 0;
			TweenFromAnimFrame.V1 = 0;
			TweenFromAnimFrame.T = -1.0f;
			TweenFromAnimFrame.Sequence = NameString();
			TweenFromAnimFrame.Frame = 0.0f;
		}
		TweenFromAnimFrame.Mesh = Mesh();
	}
}

void UActor::SetTweenFromBlendAnimFrame(int slot)
{
	if (slot < 0 || slot > 3)
		return;

	if (!Mesh())
		return;

	if (BlendAnimSequence()[slot].IsNone())
	{
		TweenFromBlendAnimFrame[slot].V0 = 0;
		TweenFromBlendAnimFrame[slot].V1 = 0;
		TweenFromBlendAnimFrame[slot].T = -1.0f;
		return;
	}

	MeshAnimSeq* seq = Mesh()->GetSequence(BlendAnimSequence()[slot]);
	if (seq)
	{
		float frame = std::max(BlendAnimFrame()[slot], 0.0f) * seq->NumFrames;
		int frame0 = (int)frame;
		int frame1 = frame0 + 1;
		frame0 = frame0 % seq->NumFrames;
		frame1 = frame1 % seq->NumFrames;
		TweenFromBlendAnimFrame[slot].V0 = (seq->StartFrame + frame0) * Mesh()->FrameVerts;
		TweenFromBlendAnimFrame[slot].V1 = (seq->StartFrame + frame1) * Mesh()->FrameVerts;
		TweenFromBlendAnimFrame[slot].T = frame - (float)frame0;
	}
	else
	{
		TweenFromBlendAnimFrame[slot].V0 = 0;
		TweenFromBlendAnimFrame[slot].V1 = 0;
		TweenFromBlendAnimFrame[slot].T = -1.0f;
	}
}

UTexture* UActor::GetMultiskin(int index)
{
	if (index >= 0 && index < 8)
		return MultiSkins()[index];
	else
		return nullptr;
}
