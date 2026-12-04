// WL_PLAY.C

#include "c_cvars.h"
#include "wl_def.h"
#include "wl_menu.h"
#include "id_ca.h"
#include "id_sd.h"
#include "id_vl.h"
#include "id_vh.h"
#include "id_us.h"

#include "wl_cloudsky.h"
#include "wl_shade.h"
#include "language.h"
#include "lumpremap.h"
#include "thinker.h"
#include "actor.h"
#include "textures/textures.h"
#include "v_video.h"
#include "wl_agent.h"
#include "wl_debug.h"
#include "wl_draw.h"
#include "wl_game.h"
#include "wl_inter.h"
#include "wl_net.h"
#include "wl_play.h"
#include "g_mapinfo.h"
#include "a_inventory.h"
#include "am_map.h"
#include "g_playersetup.h"
#include "r_splitscreen.h"
#include "g_coop.h"
#include "g_autowolf.h"
#include "g_demo.h"
#include "g_arcade.h"
#include "g_deathmatch.h"
#include "templates.h"
#include <algorithm>

/*
=============================================================================

												LOCAL CONSTANTS

=============================================================================
*/

#define sc_Question     0x35

/*
=============================================================================

												GLOBAL VARIABLES

=============================================================================
*/

bool madenoise;              // true when shooting or screaming

exit_t playstate;

#ifdef __ANDROID__
extern bool ShadowingEnabled;
#endif

bool noclip, ammocheat, mouselook = false;
int godmode, singlestep;
bool notargetmode = false;
unsigned int extravbls = 0; // to remove flicker (gray stuff at the bottom)
unsigned short Paused;

//
// replacing refresh manager
//
bool noadaptive = false;
unsigned tics;

//
// control info
//
#define JoyAx(x) (32+(x<<1))
#define CS_AxisDigital -1
ControlScheme controlScheme[] =
{
	{ bt_moveforward,		"Forward",		JoyAx(1),	sc_UpArrow,		-1, offsetof(TicCmd_t, controly), 1 },
	{ bt_movebackward,		"Backward",		JoyAx(1)+1,	sc_DownArrow,	-1, offsetof(TicCmd_t, controly), 0 },
	// [WolfArcade] Tank-style defaults: the (first) stick turns and the
	// second stick strafes.  The WASD control style swaps them.
	{ bt_strafeleft,		"Strafe Left",	JoyAx(3),	sc_Comma,		-1, offsetof(TicCmd_t, controlstrafe), 1 },
	{ bt_straferight,		"Strafe Right",	JoyAx(3)+1,	sc_Peroid,		-1, offsetof(TicCmd_t, controlstrafe), 0 },
	{ bt_turnleft,			"Turn Left",	JoyAx(0),	sc_LeftArrow,	-1, offsetof(TicCmd_t, controlx), 1 },
	{ bt_turnright,			"Turn Right",	JoyAx(0)+1,	sc_RightArrow,	-1, offsetof(TicCmd_t, controlx), 0 },
	{ bt_attack,			"Attack",		0,			sc_Control,		0,  CS_AxisDigital, 0},
	{ bt_strafe,			"Strafe",		3,			sc_Alt,			-1, CS_AxisDigital, 0 },
	{ bt_run,				"Run",			2,			sc_LShift,		-1, CS_AxisDigital, 0 },
	{ bt_use,				"Use",			1,			sc_Space,		-1, CS_AxisDigital, 0 },
	{ bt_slot1,				"Slot 1",		-1,			sc_1,			-1, CS_AxisDigital, 0 },
	{ bt_slot2,				"Slot 2", 		-1,			sc_2,			-1, CS_AxisDigital, 0 },
	{ bt_slot3,				"Slot 3",		-1,			sc_3,			-1, CS_AxisDigital, 0 },
	{ bt_slot4,				"Slot 4",		-1,			sc_4,			-1, CS_AxisDigital, 0 },
	{ bt_slot5,				"Slot 5",		-1,			sc_5,			-1, CS_AxisDigital, 0 },
	{ bt_slot6,				"Slot 6",		-1,			sc_6,			-1, CS_AxisDigital, 0 },
	{ bt_slot7,				"Slot 7",		-1,			sc_7,			-1, CS_AxisDigital, 0 },
	{ bt_slot8,				"Slot 8",		-1,			sc_8,			-1, CS_AxisDigital, 0 },
	{ bt_slot9,				"Slot 9",		-1,			sc_9,			-1, CS_AxisDigital, 0 },
	{ bt_slot0,				"Slot 0",		-1,			sc_0,			-1, CS_AxisDigital, 0 },
	{ bt_nextweapon,		"Next Weapon",	4,			-1,				-1, CS_AxisDigital, 0 },
	{ bt_prevweapon,		"Prev Weapon",	5, 			-1,				-1, CS_AxisDigital, 0 },
	{ bt_altattack,			"Alt Attack",	-1,			-1,				-1, CS_AxisDigital, 0 },
	{ bt_reload,			"Reload",		-1,			-1,				-1, CS_AxisDigital, 0 },
	{ bt_zoom,				"Zoom",			-1,			-1,				-1, CS_AxisDigital, 0 },
	{ bt_automap,			"Automap",		-1,			-1,				-1, CS_AxisDigital, 0 },
	{ bt_showstatusbar,		"Show Status",	-1,			sc_Tab,			-1,	CS_AxisDigital, 0 },
	{ bt_pause,				"Pause",		-1,			sc_Pause,		-1, CS_AxisDigital, 0 },
	{ bt_esc,				"Main Menu",	-1,			-1,				-1, CS_AxisDigital, 0 },

	// End of List
	{ bt_nobutton,			NULL, -1, -1, -1, CS_AxisDigital, 0 }
};
ControlScheme &schemeAutomapKey = controlScheme[25]; // When the input system is redone, hopefully we don't need this kind of thing

// [WolfArcade] Players 2-4 start with the same gamepad bindings as player 1
// (each on their own gamepad) and no keyboard or mouse bindings, since the
// keyboard is shared.
static const unsigned int NUM_CONTROLS = countof(controlScheme);
static ControlScheme extraControlSchemes[MAXLOCALPLAYERS-1][NUM_CONTROLS];
ControlScheme *playerControlScheme[MAXLOCALPLAYERS];

void InitPlayerControlSchemes()
{
	playerControlScheme[0] = controlScheme;
	for(unsigned int p = 1;p < MAXLOCALPLAYERS;++p)
	{
		ControlScheme *scheme = extraControlSchemes[p-1];
		memcpy(scheme, controlScheme, sizeof(controlScheme));
		for(unsigned int i = 0;scheme[i].button != bt_nobutton;++i)
			scheme[i].keyboard = scheme[i].mouse = -1;
		playerControlScheme[p] = scheme;
	}
}

ControlScheme amControlScheme[] =
{
	{ bt_zoomin,			"Zoom In",		JoyAx(2),	sc_Equals,		-1, -1, 0 },
	{ bt_zoomout,			"Zoom Out",		JoyAx(2)+1,	sc_Minus,		-1, -1, 0 },
	{ bt_panup,				"Pan Up",		JoyAx(1),	sc_UpArrow,		-1, offsetof(TicCmd_t, controlpany), 0 },
	{ bt_pandown,			"Pan Down",		JoyAx(1)+1,	sc_DownArrow,	-1, offsetof(TicCmd_t, controlpany), 1 },
	{ bt_panleft,			"Pan Left",		JoyAx(0),	sc_LeftArrow,	-1, offsetof(TicCmd_t, controlpanx), 0 },
	{ bt_panright,			"Pan Right",	JoyAx(0)+1,	sc_RightArrow,	-1, offsetof(TicCmd_t, controlpanx), 1 },

	{ bt_nobutton,			NULL, -1, -1, -1, -1, 0 }
};

void ControlScheme::setKeyboard(ControlScheme* scheme, Button button, int value)
{
	for(int i = 0;scheme[i].button != bt_nobutton;i++)
	{
		if(scheme[i].keyboard == value)
			scheme[i].keyboard = -1;
		if(scheme[i].button == button)
			scheme[i].keyboard = value;
	}
}

void ControlScheme::setJoystick(ControlScheme* scheme, Button button, int value)
{
	for(int i = 0;scheme[i].button != bt_nobutton;i++)
	{
		if(scheme[i].joystick == value)
			scheme[i].joystick = -1;
		if(scheme[i].button == button)
			scheme[i].joystick = value;
	}
}

void ControlScheme::setMouse(ControlScheme* scheme, Button button, int value)
{
	for(int i = 0;scheme[i].button != bt_nobutton;i++)
	{
		if(scheme[i].mouse == value)
			scheme[i].mouse = -1;
		if(scheme[i].button == button)
			scheme[i].mouse = value;
	}
}

int viewsize;

bool demorecord, demoplayback;

//
// current user input
//
unsigned int ConsolePlayer = 0;
TicCmd_t control[MAXPLAYERS];

//===========================================================================


void CenterWindow (word w, word h);
int StopMusic (void);
void StartMusic (void);
void ContinueMusic (int offs);
void PlayLoop (void);

/*
=============================================================================

							TIMING

=============================================================================
*/

static int32_t lasttimecount;

int32_t GetTimeCount()
{
	return MS2TICS(SDL_GetTicks());
}

/*
=====================
=
= CalcTics
=
=====================
*/

void CalcTics()
{
//
// calculate tics since last refresh for adaptive timing
//

	// Have we arrived too soon?
	while(lasttimecount == GetTimeCount()+1)
		SDL_Delay(1);

	// Detect rollover, particularly if the game were paused for a LONG time
	if(lasttimecount > GetTimeCount())
		ResetTimeCount();

	uint32_t curtime = SDL_GetTicks();
	tics = MS2TICS(curtime) - lasttimecount;
	if(!tics)
	{
		// wait until end of current tic
		SDL_Delay(TICS2MS(lasttimecount + 1) - curtime);
		tics = 1;
	}
	else if(noadaptive || Net::IsBlocked())
		tics = 1;

	lasttimecount += tics;

	if (tics>MAXTICS)
		tics = MAXTICS;
}

void ResetTimeCount()
{
	lasttimecount = GetTimeCount();
}

void Delay(int wolfticks)
{
	if(wolfticks>0)
		SDL_Delay(TICS2MS(wolfticks));
}

/*
=============================================================================

							USER CONTROL

=============================================================================
*/

/*
=============================================================================

	[WolfArcade] Input polling, one local player at a time.  Each player reads
	the shared keyboard (and mouse buttons) through their own bindings, plus
	their own gamepad.  Mouse movement and the automap belong to the console
	player.

=============================================================================
*/

/*
===================
=
= PollKeyboardButtons
=
===================
*/

static void PollKeyboardButtons (TicCmd_t &cmd, const ControlScheme *scheme, bool console)
{
	if(console && automap == AMA_Normal)
	{
		// HACK
		bool jam[512] = {false};
		bool jamall = !!(Paused & 2); // Paused for automap

		for(int i = 0;jamall ? amControlScheme[i].button != bt_nobutton : amControlScheme[i].button <= bt_zoomout;i++)
		{
			if(amControlScheme[i].keyboard != -1 && Keyboard[amControlScheme[i].keyboard])
			{
				cmd.ambuttonstate[amControlScheme[i].button] = true;
				jam[amControlScheme[i].keyboard] = true;
			}
		}
		for(int i = 0;scheme[i].button != bt_nobutton;i++)
		{
			if(scheme[i].keyboard != -1 && Keyboard[scheme[i].keyboard] && !jam[scheme[i].keyboard])
				cmd.buttonstate[scheme[i].button] = true;
		}
	}
	else
	{
		for(int i = 0;scheme[i].button != bt_nobutton;i++)
		{
			if(scheme[i].keyboard != -1 && Keyboard[scheme[i].keyboard])
				cmd.buttonstate[scheme[i].button] = true;
		}
	}
}


/*
===================
=
= PollMouseButtons
=
===================
*/

static void PollMouseButtons (TicCmd_t &cmd, const ControlScheme *scheme, int buttons)
{
	for (int i = 0; scheme[i].button != bt_nobutton; i++)
	{
		if (scheme[i].mouse == -1)
			continue;

		BYTE &state = cmd.buttonstate[scheme[i].button];
		switch(scheme[i].mouse)
		{
		case ControlScheme::MWheel_Left:
			if (MouseWheel[di_west])
				state = true;
			break;
		case ControlScheme::MWheel_Right:
			if (MouseWheel[di_east])
				state = true;
			break;
		case ControlScheme::MWheel_Down:
			if (MouseWheel[di_south])
				state = true;
			break;
		case ControlScheme::MWheel_Up:
			if (MouseWheel[di_north])
				state = true;
			break;
		default:
			if ((buttons & (1 << scheme[i].mouse)))
				state = true;
			break;
		}
	}
}



/*
===================
=
= PollJoystickButtons
=
===================
*/

static inline bool JoyBindingPressed(const ControlScheme &binding, int buttons, int axes)
{
	if(binding.joystick < 32)
		return (buttons & (1<<binding.joystick)) != 0;
	return binding.axis == -1 && (axes & (1<<(binding.joystick-32)));
}

static void PollJoystickButtons (TicCmd_t &cmd, const ControlScheme *scheme, int device, bool console)
{
	const int buttons = IN_JoyDeviceButtons(device);
	const int axes = IN_JoyDeviceAxes(device);

	// Start on a game controller opens the menu.
	if(IN_JoyDeviceStart(device))
		cmd.buttonstate[bt_esc] = true;

	// HACK
	bool jam[64] = {false};
	if(console && automap == AMA_Normal)
	{
		bool jamall = !!(Paused & 2); // Paused for automap

		for(int i = 0;jamall ? amControlScheme[i].button != bt_nobutton : amControlScheme[i].button <= bt_zoomout;i++)
		{
			if(amControlScheme[i].joystick != -1 && JoyBindingPressed(amControlScheme[i], buttons, axes))
			{
				cmd.ambuttonstate[amControlScheme[i].button] = true;
				jam[amControlScheme[i].joystick] = true;
			}
		}
	}

	for(int i = 0;scheme[i].button != bt_nobutton;i++)
	{
		if(scheme[i].joystick != -1 && !jam[scheme[i].joystick] && JoyBindingPressed(scheme[i], buttons, axes))
			cmd.buttonstate[scheme[i].button] = true;
	}
}


/*
===================
=
= PollKeyboardMove
=
===================
*/

// [WolfArcade] Doom's SLOWTURNTICS is 6 at 35Hz, where the tic that bumps
// the count to 6 is the first at full speed: 5 Doom tics, 10 of ours.
#define TURN_SLOWTICS	10

// Tics each player has held a digital turn control, for the slow start.
static unsigned int TurnHeldTics[MAXPLAYERS];

static void PollKeyboardMove (TicCmd_t &cmd, unsigned int player, const PlayerSetup &setup)
{
	int delta = (!alwaysrun && cmd.buttonstate[bt_run]) || (alwaysrun && !cmd.buttonstate[bt_run]) ? RUNMOVE : BASEMOVE;

	// [WolfArcade] Which pair of controls turns depends on the control style
	// (ApplyControlStyle swaps them afterwards).  Holding strafe makes them
	// strafe instead, which isn't turning and keeps the stock speed.
	const bool wasd = setup.controlStyle == CTRL_WASD;
	const bool turnLeft = cmd.buttonstate[wasd ? bt_strafeleft : bt_turnleft];
	const bool turnRight = cmd.buttonstate[wasd ? bt_straferight : bt_turnright];
	int turnDelta = delta;
	if(turnLeft || turnRight)
	{
		++TurnHeldTics[player];
		if(!cmd.buttonstate[bt_strafe])
		{
			// In half units so the slow start (half of walking) is exact.
			int halfUnits = delta*2;
			if(setup.turnStyle == TURN_Doom && TurnHeldTics[player] <= TURN_SLOWTICS)
				halfUnits = BASEMOVE;
			turnDelta = (halfUnits*SpeedChoices[setup.turnSpeed] + 100)/200;
		}
	}
	else
		TurnHeldTics[player] = 0;

	if(cmd.buttonstate[bt_moveforward])
		cmd.controly -= delta;
	if(cmd.buttonstate[bt_movebackward])
		cmd.controly += delta;
	if(cmd.buttonstate[bt_turnleft])
		cmd.controlx -= wasd ? delta : turnDelta;
	if(cmd.buttonstate[bt_turnright])
		cmd.controlx += wasd ? delta : turnDelta;
	if(cmd.buttonstate[bt_strafeleft])
		cmd.controlstrafe -= wasd ? turnDelta : delta;
	if(cmd.buttonstate[bt_straferight])
		cmd.controlstrafe += wasd ? turnDelta : delta;
}


/*
===================
=
= PollMouseMove
=
===================
*/

static void PollMouseMove (void)
{
	SDL_GetRelativeMouseState(&control[ConsolePlayer].controlpanx, &control[ConsolePlayer].controlpany);

	control[ConsolePlayer].controlx += control[ConsolePlayer].controlpanx * 20 / (21 - mousexadjustment);
	if(mouselook)
	{
		int mousey = control[ConsolePlayer].controlpany;

		if(players[ConsolePlayer].ReadyWeapon && players[ConsolePlayer].ReadyWeapon->fovscale > 0)
			mousey = xs_ToInt(control[ConsolePlayer].controlpany*fabs(players[ConsolePlayer].ReadyWeapon->fovscale));

		players[ConsolePlayer].mo->pitch += mousey * (ANGLE_1 / (21 - mouseyadjustment));
		if(players[ConsolePlayer].mo->pitch+ANGLE_180 > ANGLE_180+56*ANGLE_1)
			players[ConsolePlayer].mo->pitch = 56*ANGLE_1;
		else if(players[ConsolePlayer].mo->pitch+ANGLE_180 < ANGLE_180-56*ANGLE_1)
			players[ConsolePlayer].mo->pitch = ANGLE_NEG(56*ANGLE_1);
	}
	else if(!mouseyaxisdisabled)
		control[ConsolePlayer].controly += control[ConsolePlayer].controlpany * 40 / (21 - mouseyadjustment);
}


/*
===================
=
= PollJoystickMove
=
===================
*/

static void PollJoystickMove (TicCmd_t &cmd, const ControlScheme *controls, int device, bool console)
{
	const bool useam = console && automap == AMA_Normal && Paused;
	const ControlScheme *scheme = useam ? amControlScheme+2 : controls;
	do
	{
		if(scheme->joystick >= 32)
		{
			int axisnum = (scheme->joystick-32)>>1;
			// Sensitivity is kept per axis for the largest device, so a
			// binding past it can't be scaled (and isn't on this device).
			if(axisnum >= JoyNumAxes || axisnum >= IN_JoyDeviceNumAxes(device))
				continue;

			bool positive = (scheme->joystick&1) != 0;
			// Scale to -100 - 100
			const int rawaxis = clamp(IN_GetJoyDeviceAxis(device, axisnum), -0x7FFF, 0x7FFF);
			const int dzfactor = clamp(JoySensitivity[axisnum].deadzone*0x8000/20, 0, 0x7FFF);
			int axis = clamp(abs(rawaxis)+1-dzfactor, 0, 0x8000)*5*JoySensitivity[axisnum].sensitivity/(0x8000-dzfactor);
			if(useam)
				axis >>= 2;
			else if(cmd.buttonstate[bt_run])
				axis <<= 1;
			if(positive ^ (rawaxis < 0))
				*(int*)((char*)&cmd + scheme->axis) += scheme->negative ? -axis : axis;
		}
	}
	while((++scheme)->axis != CS_AxisDigital);
}

/*
===================
=
= ApplyControlStyle
=
= WASD swaps turning and strafing on the same wiring.  Done before the mouse
= is read so that the mouse always turns.
=
===================
*/

static void ApplyControlStyle (TicCmd_t &cmd, EControlStyle style)
{
	if(style != CTRL_WASD)
		return;

	std::swap(cmd.controlx, cmd.controlstrafe);
	std::swap(cmd.buttonstate[bt_turnleft], cmd.buttonstate[bt_strafeleft]);
	std::swap(cmd.buttonstate[bt_turnright], cmd.buttonstate[bt_straferight]);
}

/*
===================
=
= ApplyStrafeSpeed
=
= [WolfArcade] Scales sideways movement from the keys and the stick by the
= player's strafe style and speed.  Done before the mouse is read, so mouse
= strafing keeps its own sensitivity.  With the strafe modifier held the
= turn controls strafe too (ControlMovement adds controlx in), so they're
= scaled the same way.
=
===================
*/

static int ScaleStrafe (int move, int permille)
{
	// Capped first, as ControlMovement would, so a stick pushed past full
	// speed still slows down.
	move = clamp(move, -100, 100);
	const int scaled = move*permille;
	return (scaled + (scaled < 0 ? -500 : 500))/1000;
}

static void ApplyStrafeSpeed (TicCmd_t &cmd, const PlayerSetup &setup)
{
	const bool running = (!alwaysrun && cmd.buttonstate[bt_run]) || (alwaysrun && !cmd.buttonstate[bt_run]);

	// Doom's sidemove/forwardmove: 24/25 walking, 40/50 running.
	int permille = 1000;
	if(setup.strafeStyle == STRAFE_Doom)
		permille = running ? 800 : 960;
	permille = permille*SpeedChoices[setup.strafeSpeed]/100;
	if(permille == 1000)
		return;

	cmd.controlstrafe = ScaleStrafe(cmd.controlstrafe, permille);
	if(cmd.buttonstate[bt_strafe])
		cmd.controlx = ScaleStrafe(cmd.controlx, permille);
}

static void ResetTicCmd (TicCmd_t &cmd)
{
	cmd.controlx = 0;
	cmd.controly = 0;
	cmd.controlpanx = 0;
	cmd.controlpany = 0;
	cmd.controlstrafe = 0;
	memcpy (cmd.buttonheld, cmd.buttonstate, sizeof (cmd.buttonstate));
	memset (cmd.buttonstate, 0, sizeof (cmd.buttonstate));
	if (automap)
	{
		memcpy (cmd.ambuttonheld, cmd.ambuttonstate, sizeof (cmd.ambuttonstate));
		memset (cmd.ambuttonstate, 0, sizeof (cmd.ambuttonstate));
	}
}

/*
===================
=
= PollPanelInput
=
= [WolfArcade] The join screen: one control panel's buttons and stick,
= through that panel's bindings and gamepad, outside of play.
=
===================
*/

void PollPanelInput (unsigned int panel, TicCmd_t &cmd)
{
	panel %= MAXLOCALPLAYERS;
	ResetTicCmd(cmd);

	const ControlScheme *scheme = playerControlScheme[panel];
	const int gamepad = joystickenabled ? playerSetup[panel].gamepad : -1;

	PollKeyboardButtons (cmd, scheme, false);
	if (gamepad >= 0)
	{
		PollJoystickButtons (cmd, scheme, gamepad, false);
		PollJoystickMove (cmd, scheme, gamepad, false);
	}
}

/*
===================
=
= PollLocalPlayer
=
= Reads one local player's devices into control[player].
=
===================
*/

static void PollLocalPlayer (unsigned int player, bool absolutes, int mouseButtons)
{
	TicCmd_t &cmd = control[player];
	const bool console = player == ConsolePlayer;
	// Over the network only the console player is local, and it always
	// uses player 1's setup.
	const unsigned int slot = Net::IsNetGame() ? 0 : PlayerPanel[player];
	const ControlScheme *scheme = playerControlScheme[slot];
	const PlayerSetup &setup = playerSetup[slot];
	const int gamepad = joystickenabled ? setup.gamepad : -1;

//
// get button states
//
	PollKeyboardButtons (cmd, scheme, console);

	if (mouseButtons >= 0)
		PollMouseButtons (cmd, scheme, mouseButtons);

	if (gamepad >= 0)
		PollJoystickButtons (cmd, scheme, gamepad, console);

//
// get movements
//
	PollKeyboardMove (cmd, player, setup);

	if (gamepad >= 0)
		PollJoystickMove (cmd, scheme, gamepad, console);

	ApplyControlStyle (cmd, setup.controlStyle);
	ApplyStrafeSpeed (cmd, setup);

	if (console && absolutes && mouseenabled && IN_IsInputGrabbed())
		PollMouseMove ();

#ifdef __ANDROID__
	if (console)
	{
		extern void pollAndroidControls();
		pollAndroidControls();
	}
#endif
}

/*
===================
=
= PollControls
=
= Gets user or demo input
= Enable absolute positioning once per frame. This prevents absolute devices
= from being carried over to adaptive tics.
=
= controlx              set between -100 and 100 per tic
= controly
= buttonheld[]  the state of the buttons LAST frame
= buttonstate[] the state of the buttons THIS frame
=
===================
*/

void PollControls (bool absolutes)
{
	// Every player sitting at this machine: all of them in a local game or
	// a demo, just the console player in a network game.
	const unsigned int firstLocal = Net::IsNetGame() ? ConsolePlayer : 0;
	const unsigned int lastLocal = Net::IsNetGame() ? ConsolePlayer : MIN<unsigned int>(Net::InitVars.numPlayers, MAXLOCALPLAYERS) - 1;

	for(unsigned int p = firstLocal;p <= lastLocal;++p)
		ResetTicCmd(control[p]);

	TicCmd_t &cmd = control[ConsolePlayer];

	if (demoplayback)
	{
		// [WolfArcade] Every player's input comes from the demo.
		Demo::ReadTic();
		return;
	}

	// [WolfArcade] In attract mode AutoWolf plays.
	if (AutoWolf::Active)
	{
		AutoWolf::Think(cmd);
		return;
	}

	// The mouse is one device shared by everyone's bindings; read it once.
	const int mouseButtons = mouseenabled && IN_IsInputGrabbed() ? IN_MouseButtons() : -1;

	for(unsigned int p = firstLocal;p <= lastLocal;++p)
		PollLocalPlayer(p, absolutes, mouseButtons);

	if (mouseButtons >= 0)
		IN_ClearWheel();

	// [WolfArcade] Demos record in PlayLoop, once the tic is known to run.
	if(Net::IsNetGame())
		Net::PollControls();

	// Check automap toggle before we set any buttons as held
	if (cmd.buttonstate[bt_automap] && !cmd.buttonheld[bt_automap] && !SplitScreen::IsActive())
	{
		AM_Toggle();
	}
	if (automap)
	{
		AM_CheckKeys();
	}

	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
	{
		if(control[i].buttonstate[bt_pause] && !control[i].buttonheld[bt_pause])
		{
			Paused ^= 1;

			static int lastoffs;
			if(Paused & 1)
			{
				lastoffs = StopMusic();
				IN_ReleaseMouse();
			}
			else
			{
				IN_GrabMouse();
				ContinueMusic(lastoffs);
				if (MousePresent && IN_IsInputGrabbed())
					IN_CenterMouse();     // Clear accumulated mouse movement
				ResetTimeCount();
			}
		}
	}
}

// This should be called once per frame
void ProcessEvents()
{
	IN_ProcessEvents();

//
// get timing info for last frame
//
	if (demoplayback)
	{
		// [WolfArcade] Run the frame with as many tics as it had when it
		// was recorded, at the speed it was recorded.
		tics = Demo::PlaybackFrameTics();
		if(!tics)
			tics = 1; // Out of tics; PollControls will stop the demo

		uint32_t curtime = SDL_GetTicks();
		lasttimecount += tics;
		int32_t timediff = TICS2MS(lasttimecount) - curtime;
		if(timediff > 0)
			SDL_Delay(timediff);

		if(timediff < -2 * MAXTICS)       // far behind? catch up
			lasttimecount = MS2TICS(curtime);
	}
	else
		CalcTics ();
}

//===========================================================================


void BumpGamma()
{
	screenGamma += 0.1f;
	if(screenGamma > 3.0f)
		screenGamma = 1.0f;
	screen->SetGamma(screenGamma);
	US_CenterWindow (10,2);
	FString msg;
	msg.Format("Gamma: %g", screenGamma);
	US_PrintCentered (msg);
	VW_UpdateScreen();
	IN_Ack(ACK_Block);
}

/*
=====================
=
= CheckKeys
=
= This should only cover control panel keys, debug mode key checks have been
= moved to CheckDebugKeys.
=
=====================
*/

void CheckKeys (void)
{
	static bool changeSize = true;
	ScanCode scan;


	if (screenfaded || demoplayback || AutoWolf::Active)    // don't do anything with a faded screen
		return;

	scan = LastScan;

	// [WolfArcade] On a locked cabinet the keyboard is the control panels,
	// so only Escape and the Main Menu control do anything here.  The
	// function keys, resizing and the rest are the operator's (devmode).
	if(!Arcade::DevMode && scan >= sc_F1 && scan <= sc_F12)
		scan = sc_None;

	// [BL] Allow changing the screen size with the -/= keys a la Doom.
	if(Arcade::DevMode && automap != AMA_Normal && changeSize)
	{
		if(Keyboard[sc_Equals] && !Keyboard[sc_Minus])
			NewViewSize(viewsize+1);
		else if(!Keyboard[sc_Equals] && Keyboard[sc_Minus])
			NewViewSize(viewsize-1);
		if(Keyboard[sc_Equals] || Keyboard[sc_Minus])
		{
			SD_PlaySound("world/hitwall");
			if (viewsize < 21)
				DrawPlayScreen();
			changeSize = false;
		}
	}
	else if(!Keyboard[sc_Equals] && !Keyboard[sc_Minus])
		changeSize = true;

	if(Arcade::DevMode && Keyboard[sc_Alt] && Keyboard[sc_Enter])
		VL_ToggleFullscreen();

//
// F1-F7/ESC to enter control panel
//
	if (scan == sc_F10 ||
		scan == sc_F9 || scan == sc_F7 || scan == sc_F8)     // pop up quit dialog
	{
		ClearSplitVWB ();
		US_ControlPanel (scan);

		DrawPlayBorderSides ();

		IN_ClearKeysDown ();

		if(screenfaded && Net::IsBlocked())
			PlayFrame();
		return;
	}

	if ((scan >= sc_F1 && scan <= sc_F9) || scan == sc_Escape || control[ConsolePlayer].buttonstate[bt_esc])
	{
		int lastoffs = StopMusic ();
		SD_StopDigitized();

		US_ControlPanel (control[ConsolePlayer].buttonstate[bt_esc] ? sc_Escape : scan);

		IN_ClearKeysDown ();

		if(screenfaded)
		{
			if (!startgame && !loadedgame)
			{
				VW_FadeOut();
				ContinueMusic (lastoffs);
				if(viewsize != 21)
					DrawPlayScreen ();
			}
			if (loadedgame)
				playstate = ex_abort;
			if (MousePresent && IN_IsInputGrabbed())
				IN_CenterMouse();     // Clear accumulated mouse movement

			// If another player is blocking the play sim we may need to refresh
			// the frame now before we wait for input.
			if (Net::IsBlocked())
				PlayFrame();
		}
		else
		{
			ContinueMusic (lastoffs);
		}
		return;
	}

	if(scan == sc_F11)
	{
		BumpGamma();
		return;
	}
}


//===========================================================================

/*
=============================================================================

												MUSIC STUFF

=============================================================================
*/


/*
=================
=
= StopMusic
=
=================
*/
int StopMusic (void)
{
	return SD_MusicOff();
}

//==========================================================================


/*
=================
=
= StartMusic
=
=================
*/

void StartMusic ()
{
	SD_MusicOff ();
	SD_StartMusic(levelInfo->GetMusic(map));
}

void ContinueMusic (int offs)
{
	SD_MusicOff ();
	if(!(Paused & 1))
		SD_ContinueMusic(levelInfo->GetMusic(map), offs);
}

/*
=============================================================================

										PALETTE SHIFTING STUFF

=============================================================================
*/

#define NUMREDSHIFTS    6
#define REDSTEPS        8

#define NUMWHITESHIFTS  3
#define WHITESTEPS      20
#define WHITETICS       6

// [WolfArcade] Flash counters live on each player (player_t::damagecount and
// bonuscount) so that split-screen views can each show their own.
bool palshifted;

static void ForEachLocalPlayer (void (*func)(player_t &))
{
	for(unsigned int i = 0;i < Net::InitVars.numPlayers;++i)
		func(players[i]);
}

static void ClearPlayerFlash (player_t &player)
{
	player.bonuscount = player.damagecount = 0;
}

/*
=====================
=
= ClearPaletteShifts
=
=====================
*/

void ClearPaletteShifts (void)
{
	ForEachLocalPlayer(ClearPlayerFlash);
	palshifted = false;
}


/*
=====================
=
= StartBonusFlash
=
=====================
*/

void StartBonusFlash (player_t *player)
{
	if(player)
		player->bonuscount = NUMWHITESHIFTS * WHITETICS;    // white shift palette
}


/*
=====================
=
= StartDamageFlash
=
=====================
*/

void StartDamageFlash (player_t *player, int damage)
{
	if(player)
		player->damagecount += damage;
}


/*
=====================
=
= GetPlayerFlash
=
= The blend a player's view should get right now: a colour and an amount
= from 0 to 256.  Returns false when there's nothing to show.
=
=====================
*/

bool GetPlayerFlash (const player_t &player, PalEntry &color, int &amount)
{
	int red = 0, white = 0;

	if (player.bonuscount)
	{
		white = player.bonuscount / WHITETICS + 1;
		if (white > NUMWHITESHIFTS)
			white = NUMWHITESHIFTS;
	}

	if (player.damagecount)
	{
		red = player.damagecount / 10 + 1;
		if (red > NUMREDSHIFTS)
			red = NUMREDSHIFTS;
	}

	if (red && player.mo)
	{
		color = PalEntry(RPART(player.mo->damagecolor), GPART(player.mo->damagecolor), BPART(player.mo->damagecolor));
		amount = red*(174/NUMREDSHIFTS);
		return true;
	}
	else if (white)
	{
		// [BL] More of a yellow if you ask me.
		color = PalEntry(0xFF, 0xF8, 0x00);
		amount = white*(38/NUMWHITESHIFTS);
		return true;
	}
	return false;
}

static void TickPlayerFlash (player_t &player)
{
	if (player.bonuscount)
	{
		player.bonuscount -= tics;
		if (player.bonuscount < 0)
			player.bonuscount = 0;
	}

	if (player.damagecount)
	{
		player.damagecount -= tics;
		if (player.damagecount < 0)
			player.damagecount = 0;
	}
}


/*
=====================
=
= UpdatePaletteShifts
=
= A single view gets the authentic full-screen palette shift.  Split-screen
= views are tinted one by one when they're drawn (r_splitscreen.cpp).
=
=====================
*/

void UpdatePaletteShifts (void)
{
	PalEntry color;
	int amount;
	const bool flash = !SplitScreen::IsActive() && GetPlayerFlash(players[ConsolePlayer], color, amount);

	ForEachLocalPlayer(TickPlayerFlash);

	if (flash)
	{
		V_SetBlend(color.r, color.g, color.b, amount);
		palshifted = true;
	}
	else if (palshifted)
	{
		V_SetBlend(0, 0, 0, 0);
		palshifted = false;
	}
}


/*
=====================
=
= FinishPaletteShifts
=
= Resets palette to normal if needed
=
=====================
*/

void FinishPaletteShifts (void)
{
	ForEachLocalPlayer(ClearPlayerFlash);

	if (palshifted)
	{
		V_SetBlend(0, 0, 0, 0);
		VH_UpdateScreen();
		palshifted = false;
	}
}


/*
=============================================================================

												CORE PLAYLOOP

=============================================================================
*/

/*
===================
=
= PlayFrame
=
===================
*/

void PlayFrame()
{
	UpdatePaletteShifts ();

	ThreeDRefresh ();

	if(automap && !gamestate.victoryflag)
		BasicOverhead();
	if(Paused & 1)
		VWB_DrawGraphic(TexMan("PAUSED"), (20 - 4)*8, 80 - 2*8);

	if(Net::IsBlocked())
	{
		ClearSplitVWB();
		Message("Waiting for players to return");
	}

	if (!loadedgame)
	{
		StatusBar->Tick();
		if ((gamestate.TimeCount & 1) || !(tics & 1))
			StatusBar->DrawStatusBar();
	}

	Demo::DrawOverlay();
	AutoWolf::DrawOverlay();
	Arcade::DrawIdleWarning();

	if (screenfaded)
	{
		VW_FadeIn ();
		ResetTimeCount();
	}

	VH_UpdateScreen();
}

/*
===================
=
= PlayLoop
=
===================
*/
int32_t funnyticount;


void PlayLoop (void)
{
#if 0 // USE_CLOUDSKY
	if(GetFeatureFlags() & FF_CLOUDSKY)
		InitSky();
#endif

	playstate = ex_stillplaying;
	ResetTimeCount();
	frameon = 0;
	funnyticount = 0;
	memset (control[ConsolePlayer].buttonstate, 0, sizeof (control[ConsolePlayer].buttonstate));
	ClearPaletteShifts ();

	if(automap != AMA_Off)
	{
			// Force the automap to off if it were previously on, unpause the game if am_pause
		automap = AMA_Off;

		if(am_pause) Paused &= ~2;
	}


	if (MousePresent && IN_IsInputGrabbed())
		IN_CenterMouse();         // Clear accumulated mouse movement

	if (demoplayback || AutoWolf::Active)
		IN_StartAck (ACK_Local);

	StatusBar->NewGame();

	do
	{
		ProcessEvents();

//
// actor thinking
//
		madenoise = false;

		// Run tics
		Demo::BeginFrame();
		for (unsigned int i = 0;i < tics;++i)
		{
			PollControls(!i);

			// Net code may require this loop to abort early
			if(playstate != ex_stillplaying)
				break;

			if(!Paused)
			{
				Demo::RecordTic();

				++gamestate.TimeCount;

				CheckSpawnPlayer();

				// In single player if the player dies only tick the pawn
				if(Net::IsMultiplayer() || players[0].state != player_t::PST_DEAD)
					thinkerList.Tick();
				else
					thinkerList.Tick(ThinkerList::PLAYER);

				AActor::FinishSpawningActors();
				Coop::Tick();
				Deathmatch::Tick();

				Demo::AfterTic();
			}
		}

		// [WolfArcade] Nobody at the controls: count down mid screen, then
		// abandon the game for attract mode.
		if(playstate == ex_stillplaying && Arcade::CheckIdleInGame() == 0)
			playstate = ex_abort;

		PlayFrame();

		//
		// MAKE FUNNY FACE IF BJ DOESN'T MOVE FOR AWHILE
		//
		funnyticount += tics;

		TexMan.UpdateAnimations(lasttimecount*14);
		GC::CheckGC();

		UpdateSoundLoc ();      // JAB

		CheckKeys ();
		CheckDebugKeys ();

//
// debug aids
//
		if (singlestep)
		{
			VW_WaitVBL (singlestep);
			ResetTimeCount();
		}
		if (extravbls)
			VW_WaitVBL (extravbls);

		if (demoplayback || AutoWolf::Active)
		{
			if (IN_CheckAck ())
			{
				IN_ClearKeysDown ();
				playstate = ex_abort;
			}
		}
	}
	while (!playstate && !startgame);

	if (playstate != ex_died)
		FinishPaletteShifts ();
}
