
#include "Precomp.h"
#include "UActor.h"
#include "VM/ScriptCall.h"
#include "Packages/Engine/Actors/Decoration/UDecoration.h"
#include "Packages/Engine/Actors/Info/ULevelInfo.h"
#include "Packages/Engine/Actors/Brush/UMover.h"
#include "Packages/Engine/Actors/Pawn/UPlayerPawn.h"
#include "Packages/Engine/Resources/Level/ULevel.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"

// The original's AMover::PostEditChange (Engine.dll 0x103afbd0), the
// editor's but run in play too: its key held to 7, its base made again from
// where it is and where its last move started, it put at that base and its
// key's place, no move made; then PostEditMove (0x103af920): from key 1 on,
// that key's place and turn made again from where it stands, and it put at
// its base and that place. So a mover at rest at a key past its first, its
// move started from the first, goes on by that key's place.
void UMover::PostEditChange()
{
	if (KeyNum() > 7)
		KeyNum() = 7;
	BasePos() = Location() - OldPos();
	BaseRot() = Rotation() - OldRot();
	OldPos() = KeyPos()[KeyNum()];
	OldRot() = KeyRot()[KeyNum()];
	Location() = OldPos() + BasePos();
	Rotation() = OldRot() + BaseRot();

	int key = KeyNum();
	if (key != 0)
	{
		KeyPos()[key] = Location() - (KeyPos()[0] + BasePos());
		KeyRot()[key] = Rotation() - (BaseRot() + KeyRot()[0]);
		OldPos() = KeyPos()[key];
		OldRot() = KeyRot()[key];
	}
	else
	{
		BasePos() = Location() - OldPos();
		BaseRot() = Rotation() - OldRot();
	}
	Location() = BasePos() + KeyPos()[key];
}

void UActor::TickMovingBrush(float elapsed)
{
	OldLocation() = Location();

	UMover* mover = UObject::TryCast<UMover>(this);
	if (mover)
	{
		// The key is taken once, before the loop (Engine.dll 0x103de6e1): what
		// is left of a tick in which InterpolateEnd sent the mover on to
		// another key still moves it to the key it has reached, so it starts
		// for the new one on the next tick, its PhysAlpha already begun
		const int keyIndex = clamp((int)mover->KeyNum(), 0, 7);
		float timeLeft = elapsed;
		while (timeLeft > 0.0f)
		{
			if (!bInterpolating())
				break;

			if (PhysRate() <= 0.0f)
				break;

			// The way done and the glide's share at the x87's precision, each
			// kept as a float (Engine.dll 0x103de690)
			auto R = X87::Round;
			double alpha = R(R((double)timeLeft * PhysRate()) + PhysAlpha());
			if (alpha > 1.0)
			{
				timeLeft = (float)R(R(R(alpha - 1.0) / R(alpha - PhysAlpha())) * timeLeft);
				alpha = 1.0;
			}
			else
			{
				timeLeft = 0.0f;
			}
			float physAlpha = (float)alpha;

			double share = alpha;
			if (mover->MoverGlideType() == 1/*MV_GlideByTime*/)
			{
				double squared = R(alpha * alpha), cubed = R(alpha * squared);
				share = R(R(squared * 3.0) - (cubed + cubed));
			}
			float t = (float)share;

			vec3 oldpos = mover->OldPos();
			vec3 basepos = mover->BasePos();
			vec3 keypos = mover->KeyPos()[keyIndex];
			Rotator oldrot = mover->OldRot();
			Rotator baserot = mover->BaseRot();
			Rotator keyrot = mover->KeyRot()[keyIndex];

			vec3 deltapos = basepos + keypos - oldpos;
			vec3 targetPos = oldpos + deltapos * t;

			Rotator turn = baserot + keyrot - oldrot;
			Rotator targetRotation = oldrot + Rotator(X87::TimesFloat(turn.Pitch, t), X87::TimesFloat(turn.Yaw, t), X87::TimesFloat(turn.Roll, t));

			// LogMessage("Moving brush: " + std::to_string(t) + " key=" + std::to_string(keyIndex) +" keypos=(" + std::to_string(keypos.x) + "," + std::to_string(keypos.y) + "," + std::to_string(keypos.z) + ")");

			if (MoveBrush(targetPos - Location(), targetRotation))
			{
				PhysAlpha() = physAlpha;

				if (physAlpha == 1.0f)
				{
					bInterpolating() = false;
					CallEvent(this, EventName::InterpolateEnd, { ExpressionValue::ObjectValue(nullptr) });
				}
			}
		}
	}

	if (elapsed > 0.0f)
		Velocity() = X87::Per(Location() - OldLocation(), elapsed);
}
