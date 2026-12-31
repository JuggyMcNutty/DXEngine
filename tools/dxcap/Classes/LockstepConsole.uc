//=============================================================================
// LockstepConsole: a map played the same way in both engines under the
// harness's lockstep (docs/DEVELOPMENT.md, lockstep), which writes what each
// tick changed. TargetMap opened from the menu's map, or each of Maps
// ("a,b,...") in turn; then in each, by ticks of the level, not seconds:
//   Hop     each that many ticks the player is put at the next path node of
//           the level's list (0: he stands at his start), HopSkip nodes on
//   Frob    each that many ticks the nearest mover, decoration or pawn with
//           something to say within reach is frobbed
//   Fire    each that many ticks the weapon in hand is fired; Gives (a list
//           of classes) is given first, the last put in hand
//   bTravel each map is travelled to as a map's exit does it, the player's
//           things with him
//   bReload after Ticks the game is saved to slot 9 and loaded, and Ticks
//           more played on it, before the next map
//   bMortal the player can be hurt
//   Flags   each that many ticks every flag is logged (512)
// and the next map, or an exit, after Ticks (640). Lines start "DXLOCK:".
//=============================================================================
class LockstepConsole extends Console;

var config string TargetMap, Maps, More;
var config string Gives;
var config int Ticks, Hop, HopSkip, Frob, Fire, Flags;
var config bool bMortal, bTravel, bReload;

var int Tick0, Count, Phase, NodeAt;
var float RunTime, LastTime;
var bool bGiven, bReloaded;
var int Wait;

function string TakeWord(out string List)
{
	local int I;
	local string W;

	I = InStr(List, ",");
	if (I < 0)
	{
		W = List;
		List = "";
		return W;
	}
	W = Left(List, I);
	List = Mid(List, I + 1);
	return W;
}

function GiveAll(DeusExPlayer P)
{
	local string L, W;
	local class<Inventory> C;
	local Inventory I;

	L = Gives;
	while (L != "")
	{
		W = TakeWord(L);
		if (InStr(W, ".") < 0)
			W = "DeusEx." $ W;
		C = class<Inventory>(DynamicLoadObject(W, class'Class', True));
		if (C == None)
			continue;
		I = P.Spawn(C, , , P.Location);
		if (I != None)
		{
			I.Frob(P, None);
			P.PutInHand(I);
		}
	}
}

function LogFlags(DeusExPlayer P)
{
	local int It;
	local name N;

	It = P.flagBase.CreateIterator();
	while (P.flagBase.GetNextFlagName(It, N))
		Log("DXLOCK: flag " $ Count $ " " $ N $ " " $ P.flagBase.GetBool(N) $ " " $ P.flagBase.GetInt(N)
			$ " " $ P.flagBase.GetFloat(N) $ " " $ P.flagBase.GetName(N));
	P.flagBase.DestroyIterator(It);
}

function HopOn(DeusExPlayer P)
{
	local PathNode N;
	local int I;
	local bool bIn;

	foreach P.AllActors(class'PathNode', N)
	{
		if (I == NodeAt)
		{
			NodeAt += Max(HopSkip, 1);
			bIn = P.SetLocation(N.Location);
			P.SetPhysics(PHYS_Falling);
			P.Velocity = vect(0,0,0);
			Log("DXLOCK: tick " $ Count $ " at " $ N.Name $ " " $ bIn);
			return;
		}
		I++;
	}
	NodeAt = 0;
}

function FrobNear(DeusExPlayer P)
{
	local Actor A, Best;
	local float D, BestD;

	BestD = 300;
	foreach P.RadiusActors(class'Actor', A, 300)
	{
		if (A == P || A.bHidden || A.Owner == P)
			continue;
		if (!P.IsFrobbable(A))
			continue;
		D = VSize(A.Location - P.Location);
		if (D < BestD)
		{
			BestD = D;
			Best = A;
		}
	}
	if (Best == None)
		return;
	Log("DXLOCK: tick " $ Count $ " frobs " $ Best.Name);
	P.FrobTarget = Best;
	Best.Frob(P, P.inHand);
}

function Level_Travel(DeusExPlayer P)
{
	P.Level.Game.SendPlayer(P, TargetMap);
}

function NextMap(DeusExPlayer P)
{
	if (Maps == "")
	{
		P.ConsoleCommand("exit");
		Phase = 99;
		return;
	}
	TargetMap = TakeWord(Maps);
	Phase = 0;
	Count = 0;
	NodeAt = -1;
	LastTime = -1;
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local SaveHelper S;
	local LoadHelper L;

	Super.Tick(Delta);
	if (Phase == 99 || Viewport == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	if (P == None)
		return;
	RunTime += Delta;
	if (Ticks == 0)
		Ticks = 640;
	if (Flags == 0)
		Flags = 512;
	if (TargetMap == "")
	{
		if (More != "")
			Maps = Maps $ "," $ More;
		More = "";
		TargetMap = TakeWord(Maps);
	}
	if (!(string(P.Level.Outer.Name) ~= TargetMap))
	{
		// The map has left by itself, a cutscene's end or an exit walked
		// into: the next
		if (Count > 0)
		{
			Log("DXLOCK: left at " $ Count);
			NextMap(P);
			return;
		}
		if (Phase == 0 && (RunTime > 2.0 || NodeAt < 0))
		{
			Phase = 1;
			Log("DXLOCK: opening " $ TargetMap);
			if (bTravel)
				Level_Travel(P);
			else
				P.ConsoleCommand("open " $ TargetMap);
		}
		return;
	}
	if (P.Level.TimeSeconds == LastTime)
		return;
	LastTime = P.Level.TimeSeconds;
	Count++;
	if (Count == 1 && bTravel && bGiven)
		NodeAt = 0;
	else if (Count == 1)
	{
		bGiven = True;
		NodeAt = 0;
		P.ReducedDamageType = 'All';
		if (bMortal)
			P.ReducedDamageType = '';
		GiveAll(P);
	}
	if (Hop > 0 && Count % Hop == 0)
		HopOn(P);
	if (Frob > 0 && Count % Frob == Frob / 2)
		FrobNear(P);
	if (Fire > 0 && Count % Fire == 0 && P.Weapon != None)
		P.Weapon.Fire(0);
	if (Count % Flags == 0 || Count == Ticks)
		LogFlags(P);
	if (Count >= Ticks)
	{
		Log("DXLOCK: done at " $ Count);
		if (bReload && !bReloaded)
		{
			// The save a tick's end makes, then the load
			if (Wait == 0)
			{
				// From an actor's tick: from a draw the original faults
				S = P.Spawn(class'SaveHelper', P);
				S.Slot = 9;
				S.Description = "Lockstep";
			}
			else if (Wait == 3)
			{
				bReloaded = True;
				Wait = 0;
				Count = -1;
				NodeAt = 0;
				Log("DXLOCK: loading");
				L = P.Spawn(class'LoadHelper', P);
				L.Slot = 9;
				return;
			}
			Wait++;
			Count = Ticks - 1;
			return;
		}
		bReloaded = False;
		NextMap(P);
	}
}

defaultproperties
{
}
