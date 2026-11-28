//=============================================================================
// GasConsole: a poison barrel's gas (bugs.md PHYS.44). On Liberty Island,
// 3 s in: PoisonGas spawned as Barrel1's broken barrel spawns it, at points
// around the player and 32 units up, each logged spawned or not with the
// class's collision defaults; then every poison barrel of the map (a
// Barrel1 of SkinColor SC_Poison or SC_Biohazard) given 1000 points of
// damage, the PoisonGas made counted, and each pawn within 400 units of it
// logged with its health 8 s on. Logged with "DXGAS:", then an exit.
// Run in both engines.
//=============================================================================
class GasConsole extends Console;

var float RunTime;
var int Phase;
var int Made;
var Barrel1 Hit[16];
var int NumHit;
var int HealthBefore[64];
var ScriptedPawn Near[64];
var int NumNear;

function Say(string S)
{
	Log("DXGAS: " $ S);
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local PoisonGas G;
	local Barrel1 B;
	local ScriptedPawn SP;
	local vector Loc;
	local int i;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	P.ReducedDamageType = 'All';

	if (Phase == 0 && RunTime > 3.0)
	{
		Say("PoisonGas defaults: collide actors " $ class'PoisonGas'.default.bCollideActors $ " world " $ class'PoisonGas'.default.bCollideWorld
			$ " when placing " $ class'PoisonGas'.default.bCollideWhenPlacing $ " radius " $ class'PoisonGas'.default.CollisionRadius
			$ " height " $ class'PoisonGas'.default.CollisionHeight);
		for (i = 0; i < 8; i++)
		{
			Loc = P.Location;
			Loc.X += 40 * cos(i * 0.785398);
			Loc.Y += 40 * sin(i * 0.785398);
			Loc.Z += 32;
			G = P.Spawn(class'PoisonGas', None,, Loc);
			Say("spawn " $ i $ " at " $ Loc $ ": " $ (G != None));
			if (G != None)
				G.Destroy();
		}
		foreach P.AllActors(class'Barrel1', B)
		{
			if ((B.SkinColor == SC_Poison || B.SkinColor == SC_Biohazard) && NumHit < 16)
				Hit[NumHit++] = B;
		}
		Say(NumHit $ " poison barrels");
		for (i = 0; i < NumHit; i++)
		{
			foreach P.RadiusActors(class'ScriptedPawn', SP, 400, Hit[i].Location)
			{
				if (NumNear < 64)
				{
					Near[NumNear] = SP;
					HealthBefore[NumNear] = SP.Health;
					NumNear++;
				}
			}
			Say("barrel " $ Hit[i].Name $ " at " $ Hit[i].Location $ " explosionRadius " $ Hit[i].explosionRadius $ " damaged");
			Hit[i].TakeDamage(1000, P, Hit[i].Location, vect(0,0,0), 'Shot');
		}
		foreach P.AllActors(class'PoisonGas', G)
			Made++;
		Say(Made $ " PoisonGas made by the barrels");
		// A cloud brought to each UNATCO troop that stands still, as the
		// owner's play had one near a cloud: the gas moves, not the troop,
		// whose patrol a move would break (a runaway loop in both engines)
		NumNear = 0;
		foreach P.AllActors(class'ScriptedPawn', SP)
		{
			if (SP.IsA('UNATCOTroop') && NumNear < 4)
			{
				G = None;
				foreach P.AllActors(class'PoisonGas', G)
				{
					if (G.Owner == None && G.Tag != 'Moved')
						break;
				}
				if (G != None)
				{
					G.SetLocation(SP.Location);
					G.Tag = 'Moved';
					Near[NumNear] = SP;
					HealthBefore[NumNear] = SP.Health;
					Say("gas " $ G.Name $ " brought to troop " $ SP.Name $ " in state " $ SP.GetStateName() $ " at " $ SP.Location $ " (" $ VSize(SP.Location - G.Location) $ " from it, radius " $ G.cloudRadius $ "), sees it " $ G.FastTrace(SP.Location, G.Location) $ ", health " $ SP.Health);
					NumNear++;
				}
			}
		}
		Phase = 1;
	}
	else if (Phase == 1 && RunTime > 11.0)
	{
		for (i = 0; i < NumNear; i++)
		{
			if (Near[i] != None)
				Say("pawn " $ Near[i].Name $ " now at " $ Near[i].Location $ " state " $ Near[i].GetStateName() $ " physics " $ Near[i].Physics);
		}
		for (i = 0; i < NumNear; i++)
		{
			if (Near[i] != None)
				Say("pawn " $ Near[i].Name $ " health " $ HealthBefore[i] $ " -> " $ Near[i].Health);
		}
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}
