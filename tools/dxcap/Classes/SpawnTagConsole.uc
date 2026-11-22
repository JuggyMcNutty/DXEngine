//=============================================================================
// SpawnTagConsole: a spawned actor's Tag, logged with "DXSPAWNTAG:". bugs.md
// ENG.66.
//
// From wherever the run starts, 2 s in: the class defaults' Tags (Actor's,
// the probe's, a stock class's), then a CapTagProbe spawned with no tag and
// one with the tag CapTagged, each logging its Tag at each of its spawn's
// events and the console its Tag once Spawn has returned, and whether a
// search by the class's name and by None finds it; then an exit.
//=============================================================================
class SpawnTagConsole extends Console;

var float RunTime;
var bool bDone;

function Say(string S)
{
	Log("DXSPAWNTAG: " $ S);
}

function Report(PlayerPawn P, CapTagProbe T, string What)
{
	local Actor A;
	local int ByClass, ByNone;

	if (T == None)
	{
		Say(What $ ": none spawned");
		return;
	}
	foreach P.AllActors(class'Actor', A, 'CapTagProbe')
		if (A == T)
			ByClass++;
	foreach P.AllActors(class'Actor', A, '')
		if (A == T)
			ByNone++;
	Say(What $ ": " $ T.Name $ " tag " $ T.Tag $ " found by the class's name " $ ByClass $ ", by None " $ ByNone);
}

event Tick(float Delta)
{
	local PlayerPawn P;
	local CapTagProbe T;

	Super.Tick(Delta);
	if (bDone || Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;
	RunTime += Delta;
	if (RunTime < 2.0)
		return;
	bDone = true;

	Say("defaults: Actor " $ class'Actor'.default.Tag $ ", CapTagProbe " $ class'CapTagProbe'.default.Tag
		$ ", Flare " $ class'DeusEx.Flare'.default.Tag $ ", DeusExPlayer " $ class'DeusEx.DeusExPlayer'.default.Tag);
	Say("the player's tag " $ P.Tag $ ", its level's " $ P.Level.Tag $ ", the game's " $ P.Level.Game.Tag);
	T = P.Spawn(class'CapTagProbe', P, , P.Location + vect(0, 0, 64));
	Report(P, T, "no tag");
	T = P.Spawn(class'CapTagProbe', P, 'CapTagged', P.Location + vect(0, 0, 96));
	Report(P, T, "CapTagged");
	Say("exiting");
	P.ConsoleCommand("exit");
}
