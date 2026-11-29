//=============================================================================
// NavRectConsole: where DXController's focus frame goes on the new game's
// screen (bugs.md ENG.72), run with DXController's packages first in the
// paths (DXCAP_PATHS) and its root window (DXCAP_INI); the package names
// none of DXController's classes, reading their variables by name. From
// the map the run starts on, 3 s in: the main menu, then the New Game
// screen (MenuScreenNewGame) as the menu's button invokes it. 1 s on, and
// each second for 4 s: the root window's size, its cursorMode, activeNav
// and the nav's focused window, and for the screen and its name field and
// portrait button the place ConvertCoordinates gives its corner on the
// root, its own x, y, width and height and its parent's -- the frame
// DXController's MenuFocusOverlay draws is the focused window's corner on
// the root, its size, 4 pixels out. Between those the pad's D-pad up
// (IK_JoyPovUp through the root, as DXController's pad handling takes it), so the
// focus walks the screen's regions; a shot at each probe. Logged with "DXNAVRECT:", then an exit.
// Run in both engines.
//=============================================================================
class NavRectConsole extends Console;

var float RunTime;
var int Phase;
var int Probes;

function Say(string S)
{
	Log("DXNAVRECT: " $ S);
}

function string Num(float F)
{
	return string(int(F * 10) / 10.0);
}

function Place(Window Root, Window W, string Label)
{
	local float X, Y;
	local Window Up;

	if (W == None)
	{
		Say(Label $ ": None");
		return;
	}
	W.ConvertCoordinates(W, 0, 0, Root, X, Y);
	Up = W.GetParent();
	Say(Label $ " " $ W.Name $ ": on the root " $ Num(X) $ "," $ Num(Y) $ " own " $ Num(W.X) $ "," $ Num(W.Y)
		$ " size " $ Num(W.Width) $ "x" $ Num(W.Height) $ " parent " $ Up.Name $ " at " $ Num(Up.X) $ ","
		$ Num(Up.Y) $ " size " $ Num(Up.Width) $ "x" $ Num(Up.Height));
}

function Probe(DeusExPlayer P, string Label)
{
	local DeusExRootWindow Root;
	local MenuScreenNewGame S;

	Root = DeusExRootWindow(P.rootWindow);
	S = MenuScreenNewGame(Root.GetTopWindow());
	Say(Label $ ": root " $ Root.Class.Name $ " " $ Num(Root.Width) $ "x" $ Num(Root.Height) $ " top "
		$ Root.GetTopWindow() $ " focus " $ Root.GetFocusWindow());
	Say(Label $ ": cursorMode " $ Root.GetPropertyText("cursorMode") $ " activeNav "
		$ Root.GetPropertyText("activeNav"));
	if (S == None)
		return;
	Place(Root, S, Label $ " screen");
	Place(Root, S.editName, Label $ " editName");
	Place(Root, S.btnPortrait, Label $ " btnPortrait");
	Place(Root, S.lstSkills, Label $ " lstSkills");
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local DeusExRootWindow Root;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	Root = DeusExRootWindow(P.rootWindow);
	RunTime += Delta;

	if (Phase == 0 && RunTime > 3.0)
	{
		P.ShowMainMenu();
		Root.InvokeMenuScreen(class'MenuScreenNewGame');
		Phase = 1;
	}
	else if (Phase == 1 && RunTime > 4.0 + Probes)
	{
		Probe(P, "probe " $ Probes);
		P.ConsoleCommand("shot");
		Probes++;
		if (Probes > 4)
		{
			Say("done, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		Say("D-pad up");
		Root.VirtualKeyPressed(IK_JoyPovUp, false);
	}
}
