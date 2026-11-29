//=============================================================================
// KeyboardFieldConsole: which edit fields take the UI's focus, for the Xbox
// 360's screen keyboard (bugs.md ENG.71). On the map the run starts on,
// 3 s in: a personal computer placed and its login opened, as the player
// frobs one (its user name field takes the focus); 4 s on, closed; then the
// main menu's Save Game screen (a save's name field); 4 s on, closed; then
// an exit. At each, the root window's class and the field with the focus
// and its screen are logged with "DXKBDFIELD:"; on the console the engine
// logs whether XAM's keyboard opened (ScreenKeyboard:). Run with
// DXController's root window (DXCAP_INI) and without.
//=============================================================================
class KeyboardFieldConsole extends Console;

var float RunTime;
var int Phase;
var Computers Comp;

function Say(string S)
{
	Log("DXKBDFIELD: " $ S);
}

function Focus(DeusExPlayer P, string Label)
{
	local Window W, S;

	W = P.rootWindow.GetFocusWindow();
	S = None;
	if (W != None)
		S = W.GetParent();
	Say(Label $ ": root " $ P.rootWindow.Class.Name $ ", focus " $ W $ " in " $ S);
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local DeusExRootWindow Root;
	local NetworkTerminal Term;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	Root = DeusExRootWindow(P.rootWindow);
	RunTime += Delta;

	if (Phase == 0 && RunTime > 3.0)
	{
		Comp = P.Spawn(class'ComputerPersonal',,, P.Location + 80 * vector(P.Rotation));
		if (Comp == None)
			Comp = P.Spawn(class'ComputerPersonal',,, P.Location + vect(0,0,40));
		if (Comp == None)
		{
			Say("could not place a computer, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		Comp.userList[0].userName = "JCD";
		Comp.userList[0].password = "BIONICMAN";
		Comp.bLockedOut = false;
		P.InvokeComputerScreen(Comp, 0, P.Level.TimeSeconds);
		Phase = 1;
	}
	else if (Phase == 1 && RunTime > 4.0)
	{
		Focus(P, "the computer's login");
		Phase = 2;
	}
	else if (Phase == 2 && RunTime > 7.0)
	{
		Term = NetworkTerminal(Root.GetTopWindow());
		if (Term != None)
			Term.CloseScreen("EXIT");
		Phase = 3;
	}
	else if (Phase == 3 && RunTime > 8.0)
	{
		P.ShowMainMenu();
		MenuUIMenuWindow(Root.GetTopWindow()).ButtonActivated(MenuUIMenuWindow(Root.GetTopWindow()).winButtons[1]);
		Phase = 4;
	}
	else if (Phase == 4 && RunTime > 9.0)
	{
		Focus(P, "Save Game");
		Phase = 5;
	}
	else if (Phase == 5 && RunTime > 12.0)
	{
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}
