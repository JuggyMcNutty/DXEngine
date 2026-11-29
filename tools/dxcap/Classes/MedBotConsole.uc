//=============================================================================
// MedBotConsole: a MedicalBot's health screen and its Heal All (bugs.md
// ENG.72), the game's own path. In UNATCO HQ (01_NYC_UNATCOHQ), 3 s in: the
// player hurt (each body region's health halved, Health from them), the
// nearest MedicalBot frobbed as the player frobs it, the screen it opens
// logged -- its class, whether its btnHealAll is sensitive, the medbot's
// CanHeal and the screen's IsPlayerDamaged --; 1 s on the button pressed as
// a click presses it (PressButton), then the player's health logged 1 s
// after, and an exit. With Pad ([DXCapture.MedBotConsole] Pad=True) the
// button is pressed as the pad presses it: the pad's A (IK_Joy1) through
// the root window's VirtualKeyPressed, where DXController's root hands it
// to its nav controller, the root's focus window logged before. Logged with
// "DXMEDBOT:". Run in both engines, and on the console with DXController's
// packages and root window.
//=============================================================================
class MedBotConsole extends Console;

var config bool Pad;

var float RunTime;
var int Phase;
var HUDMedBotHealthScreen Screen;

function Say(string S)
{
	Log("DXMEDBOT: " $ S);
}

function string Healths(DeusExPlayer P)
{
	return P.Health $ " (head " $ P.HealthHead $ " torso " $ P.HealthTorso $ " arms " $ P.HealthArmLeft $ "," $ P.HealthArmRight $ " legs " $ P.HealthLegLeft $ "," $ P.HealthLegRight $ ")";
}

event Tick(float Delta)
{
	local DeusExPlayer P;
	local MedicalBot Bot, Best;
	local DeusExRootWindow Root;
	local Window W;

	Super.Tick(Delta);
	if (Viewport == None || DeusExPlayer(Viewport.Actor) == None)
		return;
	P = DeusExPlayer(Viewport.Actor);
	RunTime += Delta;

	if (Phase == 0 && RunTime > 3.0)
	{
		P.HealthHead /= 2;
		P.HealthTorso /= 2;
		P.HealthArmLeft /= 2;
		P.HealthArmRight /= 2;
		P.HealthLegLeft /= 2;
		P.HealthLegRight /= 2;
		P.GenerateTotalHealth();
		Say("hurt: " $ Healths(P));
		foreach P.AllActors(class'MedicalBot', Bot)
		{
			if (Best == None || VSize(Bot.Location - P.Location) < VSize(Best.Location - P.Location))
				Best = Bot;
		}
		if (Best == None)
		{
			Say("no MedicalBot, exiting");
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		Say("frobbing " $ Best.Name $ ", CanHeal " $ Best.CanHeal());
		Best.Frob(P, None);
		Phase = 1;
	}
	else if (Phase == 1 && RunTime > 4.0)
	{
		Root = DeusExRootWindow(P.rootWindow);
		W = Root.GetTopWindow();
		Screen = HUDMedBotHealthScreen(W);
		Say("top window " $ W $ " (" $ W.Class $ "), the health screen " $ (Screen != None));
		if (Screen == None)
		{
			P.ConsoleCommand("exit");
			Phase = 9;
			return;
		}
		Say("btnHealAll sensitive " $ Screen.btnHealAll.bIsSensitive $ ", medBot " $ Screen.medBot $ " CanHeal " $ (Screen.medBot != None && Screen.medBot.CanHeal()) $ ", IsPlayerDamaged " $ Screen.IsPlayerDamaged());
		if (Pad)
		{
			Say("focus " $ Root.GetFocusWindow() $ ", the pad's A to the root");
			Root.VirtualKeyPressed(IK_Joy1, false);
			Say("A sent");
		}
		else
		{
			Screen.btnHealAll.PressButton();
			Say("Heal All pressed");
		}
		Phase = 2;
	}
	else if (Phase == 2 && RunTime > 5.5)
	{
		Say("after: " $ Healths(P));
		Say("done, exiting");
		P.ConsoleCommand("exit");
		Phase = 9;
	}
}
