//=============================================================================
// MoverJoinConsole: a client's movers -- opens the server on this machine
// (ServeConsole's, either engine's). bugs.md NET.50.
//
// A client keeps the map's movers, its proxies, and runs only their
// simulated functions: a mover's PostBeginPlay, which hides one its game
// finds not relevant, is not, and a client has no game. 3 s and 6 s into
// the game, each mover's roles, bHidden, bCollideActors, bBlockPlayers and
// state, then how many of them are hidden, collide and block; then an exit,
// or one back in the menu. Each line starts "DXMOVERJOIN:".
//=============================================================================
class MoverJoinConsole extends Console;

var float MenuTime, GameTime;
var int Step;

function LogMovers(PlayerPawn P, string When)
{
	local Mover M;
	local int n, hidden, collide, block;

	foreach P.AllActors(class'Mover', M)
	{
		Log("DXMOVERJOIN: " $ When $ " " $ M.Name $ " role " $ M.Role $ "/" $ M.RemoteRole $ " hidden " $ M.bHidden
			$ " collide " $ M.bCollideActors $ " block " $ M.bBlockPlayers $ " state " $ M.GetStateName());
		n++;
		if (M.bHidden)
			hidden++;
		if (M.bCollideActors)
			collide++;
		if (M.bBlockPlayers)
			block++;
	}
	Log("DXMOVERJOIN: " $ When $ " " $ n $ " movers, " $ hidden $ " hidden, " $ collide $ " colliding, " $ block $ " blocking; net mode "
		$ P.Level.NetMode $ ", game " $ P.Level.Game);
}

event Tick(float Delta)
{
	local PlayerPawn P;

	Super.Tick(Delta);
	if (Viewport == None || Viewport.Actor == None)
		return;
	P = Viewport.Actor;

	if (P.Level.NetMode != NM_Client)
	{
		MenuTime += Delta;
		if (Step == 0 && MenuTime > 3.0)
		{
			Log("DXMOVERJOIN: opening 127.0.0.1:7790");
			P.ConsoleCommand("open 127.0.0.1:7790");
			Step = 1;
		}
		else if (Step >= 1 && Step < 9 && (GameTime > 0.0 || MenuTime > 40.0))
		{
			Log("DXMOVERJOIN: in the menu, " $ GameTime $ " s of game; exiting");
			P.ConsoleCommand("exit");
			Step = 9;
		}
		return;
	}

	GameTime += Delta;
	if (Step == 1 && GameTime > 3.0)
	{
		LogMovers(P, "3s");
		Step = 2;
	}
	else if (Step == 2 && GameTime > 6.0)
	{
		LogMovers(P, "6s");
		Log("DXMOVERJOIN: exiting");
		P.ConsoleCommand("exit");
		Step = 9;
	}
}
