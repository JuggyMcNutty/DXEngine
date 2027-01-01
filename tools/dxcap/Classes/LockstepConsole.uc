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
//   Talk    the player is taken to each actor with something to say in turn
//           and each of its conversations started, Talk ticks after he is put
//           there: its choices taken in turn, its lines passed on each 8
//           ticks, broken off after TalkFor (400); a radio message is sent
//   Bark    each that many ticks the nearest pawns bark, a mode after another
//   Trig    each that many ticks the player is put on the next trigger but a
//           map's exit
//   bTravel each map is travelled to as a map's exit does it, the player's
//           things with him
//   bReload after Ticks the game is saved to slot 9 and loaded, and Ticks
//           more played on it, before the next map
//   bMortal the player can be hurt
//   Flags   each that many ticks every flag is logged (512)
//   Shot    each that many ticks a picture is taken, the HUD hidden: the
//           tick's frame is marked for the original's grabber, which
//           lockstep.c holds it for, and the next tick takes DXEngine's
// and the next map, or an exit, after Ticks (640). Lines start "DXLOCK:".
//=============================================================================
class LockstepConsole extends Console;

var config string TargetMap, Maps, More;
var config string Gives;
var config int Ticks, Hop, HopSkip, Frob, Fire, Flags, Shot;
var config int Talk, TalkFor, Bark, Trig;
var config bool bMortal, bTravel, bReload;

var int Tick0, Count, Phase, NodeAt;
var float RunTime, LastTime;
var bool bGiven, bReloaded;
var int TalkAt, TalkWait, TalkRun, TalkPick, BarkMode, TrigAt;
var Actor Talker;
var Conversation Con;
var int Wait;
var int Marking, MarkShot; // Marking read by lockstep.c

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

// The next conversation of the level's, in the actors' order and each one's
// own: its owner and itself in Talker and Con
function bool NextTalk(DeusExPlayer P)
{
	local Actor A;
	local ConListItem L;
	local int I;

	foreach P.AllActors(class'Actor', A)
	{
		if (A == P)
			continue;
		for (L = ConListItem(A.conListItems); L != None; L = L.next)
		{
			if (L.con == None || InStr(string(L.con.conName), "_Bark") >= 0)
				continue;
			if (I == TalkAt)
			{
				TalkAt++;
				Talker = A;
				Con = L.con;
				return True;
			}
			I++;
		}
	}
	return False;
}

function TalkOn(DeusExPlayer P)
{
	local ConWindowActive W;
	local bool bIn;

	if (P.conPlay != None)
	{
		TalkRun++;
		if (TalkRun > TalkFor)
		{
			Log("DXLOCK: tick " $ Count $ " breaks off");
			P.conPlay.TerminateConversation();
			TalkRun = -100000;
			return;
		}
		W = P.conPlay.conWinThird;
		if (TalkRun % 8 != 0 || TalkRun < 0)
			return;
		if (W == None)
			P.conPlay.PlayNextEvent();
		else if (!W.bRestrictInput && W.moveMode == MM_None)
		{
			if (W.numChoices > 0)
			{
				Log("DXLOCK: tick " $ Count $ " chooses " $ (TalkPick % W.numChoices) $ " of " $ W.numChoices);
				W.ButtonActivated(W.conChoices[TalkPick % W.numChoices]);
				TalkPick++;
			}
			else
				P.conPlay.PlayNextEvent();
		}
		return;
	}
	if (TalkWait > 0)
	{
		TalkWait--;
		if (TalkWait > 0 || Con == None || Talker == None || Talker.bDeleteMe)
			return;
		TalkRun = 0;
		if (Con.bDataLinkCon)
			bIn = P.StartDataLinkTransmission(string(Con.conName));
		else
			bIn = P.StartConversation(Talker, IM_Named, Con);
		Log("DXLOCK: tick " $ Count $ " says " $ Con.conName $ " " $ bIn);
		return;
	}
	if (!NextTalk(P))
	{
		TalkAt = 0;
		TalkWait = Talk;
		Con = None;
		return;
	}
	TalkWait = Talk;
	if (!Con.bDataLinkCon)
	{
		bIn = P.SetLocation(Talker.Location + (Talker.CollisionRadius + P.CollisionRadius + 12) * vector(Talker.Rotation));
		P.SetPhysics(PHYS_Falling);
		P.Velocity = vect(0,0,0);
	}
}

function BarkOn(DeusExPlayer P)
{
	local ScriptedPawn S;
	local bool bIn;

	foreach P.RadiusActors(class'ScriptedPawn', S, 800)
	{
		if (S.conListItems == None)
			continue;
		switch (BarkMode % 8)
		{
			case 0: bIn = P.StartAIBarkConversation(S, BM_Idle); break;
			case 1: bIn = P.StartAIBarkConversation(S, BM_CriticalDamage); break;
			case 2: bIn = P.StartAIBarkConversation(S, BM_AreaSecure); break;
			case 3: bIn = P.StartAIBarkConversation(S, BM_TargetAcquired); break;
			case 4: bIn = P.StartAIBarkConversation(S, BM_TargetLost); break;
			case 5: bIn = P.StartAIBarkConversation(S, BM_SearchGiveUp); break;
			case 6: bIn = P.StartAIBarkConversation(S, BM_OutOfAmmo); break;
			case 7: bIn = P.StartAIBarkConversation(S, BM_Scanning); break;
		}
		if (bIn)
			Log("DXLOCK: tick " $ Count $ " barks " $ S.Name $ " " $ (BarkMode % 8));
	}
	BarkMode++;
}

function TrigOn(DeusExPlayer P)
{
	local Trigger T;
	local int I;
	local bool bIn;

	foreach P.AllActors(class'Trigger', T)
	{
		if (T.IsA('MapExit') || !T.bCollideActors)
			continue;
		if (I == TrigAt)
		{
			TrigAt++;
			bIn = P.SetLocation(T.Location);
			P.SetPhysics(PHYS_Falling);
			P.Velocity = vect(0,0,0);
			Log("DXLOCK: tick " $ Count $ " on " $ T.Name $ " " $ bIn);
			return;
		}
		I++;
	}
	TrigAt = 0;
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
	TalkAt = 0;
	TalkWait = 0;
	TrigAt = 0;
	Talker = None;
	Con = None;
	LastTime = -1;
}

event PostRender(canvas C)
{
	local int i;
	Super.PostRender(C);
	if (Marking == 0)
		return;
	C.Style = 1;
	C.SetPos(0, 0);
	C.DrawColor.R = 255;
	C.DrawColor.G = 0;
	C.DrawColor.B = 255;
	C.DrawRect(Texture'Solid', 12, 12);
	for (i = 0; i < 8; i++)
	{
		if ((MarkShot & (1 << i)) != 0)
		{
			C.DrawColor.R = 255;
			C.DrawColor.G = 255;
			C.DrawColor.B = 255;
		}
		else
		{
			C.DrawColor.R = 0;
			C.DrawColor.G = 0;
			C.DrawColor.B = 0;
		}
		C.SetPos(12 + 12 * i, 0);
		C.DrawRect(Texture'Solid', 12, 12);
	}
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
	if (Talk > 0)
		TalkOn(P);
	if (Bark > 0 && Count % Bark == 0)
		BarkOn(P);
	if (Trig > 0 && Count % Trig == 0 && P.conPlay == None)
		TrigOn(P);
	if (Count % Flags == 0 || Count == Ticks)
		LogFlags(P);
	if (Marking != 0)
	{
		P.ConsoleCommand("shot");
		Marking = 0;
		MarkShot++;
	}
	if (Shot > 0 && Count % Shot == 0 && Count < Ticks)
	{
		Log("DXLOCK: shot " $ MarkShot $ " " $ TargetMap $ " tick " $ Count);
		if (DeusExRootWindow(P.rootWindow) != None && DeusExRootWindow(P.rootWindow).hud != None)
			DeusExRootWindow(P.rootWindow).hud.Hide();
		Marking = 1;
	}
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
	TalkFor=400
}
