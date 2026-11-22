//=============================================================================
// CapTagProbe: an actor SpawnTagConsole spawns -- its Tag at each of its
// spawn's events, logged with "DXSPAWNTAG:".
//=============================================================================
class CapTagProbe extends Actor;

function Say(string S)
{
	Log("DXSPAWNTAG: " $ Name $ " " $ S $ " tag " $ Tag);
}

event Spawned() { Say("Spawned"); }
event PreBeginPlay() { Say("PreBeginPlay"); Super.PreBeginPlay(); }
event BeginPlay() { Say("BeginPlay"); }
event PostBeginPlay() { Say("PostBeginPlay"); }
event SetInitialState() { Say("SetInitialState"); Super.SetInitialState(); }

defaultproperties
{
	bHidden=True
}
