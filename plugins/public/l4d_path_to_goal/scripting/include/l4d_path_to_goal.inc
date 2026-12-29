//This program is free software: you can redistribute it and/or modify
//it under the terms of the GNU General Public License as published by
//the Free Software Foundation, either version 3 of the License, or
//(at your option) any later version.
//This program is distributed in the hope that it will be useful,
//but WITHOUT ANY WARRANTY; without even the implied warranty of
//MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//GNU General Public License for more details.
//You should have received a copy of the GNU General Public License
//along with this program.  If not, see <http://www.gnu.org/licenses/>.

#if defined _ptg_inc_included
 #endinput
#endif
#define _ptg_inc_included

/**
 * Draw survivor escape path in L4D1 or L4D2.
 *
 * @param client       Client entity index for which to draw beams. Must be a real in game client.
 * @param duration     Beam lifetime.
 * @param backward     Draw backwards-going path.
 * @param join_client  Visually connect client origin to nearest point in survivor path. Can be expensive.
 * @param hint         Print hints (PTG disabled, blocked, etc.)
 */
native void L4D_Path_To_Goal(int client = -1, float duration = 5.0, bool backward = false, bool join_client = true, bool hint = true);

public SharedPlugin __pl_l4d_path_to_goal =
{
    name     = "l4d_path_to_goal",
    file     = "l4d_path_to_goal.smx",
    #if defined REQUIRE_PLUGIN
    required = 1,
    #else
    required = 0,
    #endif
};

#if !defined REQUIRE_PLUGIN
public void __pl_l4d_path_to_goal_SetNTVOptional()
{
    MarkNativeAsOptional("L4D_Path_To_Goal");
}
#endif

#if !defined _PTG_IMPLEMENTATION
  #endinput
#endif

#pragma semicolon 1
#pragma newdecls required

#define DEBUG 0 // 1 basic debug, 2 details, 3 EXTREME detail

#include <sourcemod>
#include <profiler>
#include <left4dhooks>
#include <dhooks>
#include <gvazdas_navmesh_utils>

#define PLUGIN_NAME			    "l4d_path_to_goal"
#define GAMEDATA_FILE           PLUGIN_NAME
#define CONFIG_FILENAME         PLUGIN_NAME

#define NAV_COOLDOWN 3.5 // GameTime cooldown after nav events fire before Guide_Prep can be requested
float t_nav = -1.0; // nav event gametime

#define TEAM_SPECTATOR		1
#define TEAM_SURVIVOR		2
#define TEAM_INFECTED		3

#define VMT_LASERBEAM               "sprites/laserbeam.vmt"
#define VMT_LASERBEAM_WHITE         "sprites/white.vmt"

#define CUSTOM_MATERIAL_DEFAULT     "sprites/bloodspray"

ConVar g_hCvarAlive;
#define ACCEPT_ALL   0 // accept all players
#define ACCEPT_ALIVE 1 // accept only alive players
#define ACCEPT_DEAD  2 // accept only non-alive players

#define SOUND_BEAM_OFF "ui/buttonrollover.wav"
#define SOUND_BEAM_ON  "buttons/button22.wav"
#define SOUND_DENY     "player/suit_denydevice.wav"
bool g_bSound; // beam sound precache state

#define MASK_PTG ptg_mask()

#define MAX_BEAMS 256
#define PREP_TIMEOUT 1.0

// Physical parameters
#define DX_HULL 8.0
#define DZ_HULL 32.0
#define GROUND_WIDTH 16.0 // used as a dx
#define DZ_TOO_HIGH 54.0 // how high survivors can jump
#define DZ_TOO_LOW 216.0 // fall damage
#define BEAM_SPEED 2000.0 // units per second
#define CELLSPLIT_RANGE 500.0
#define NAV_RANGE DZ_TOO_LOW //500.0

#define LIFT_GROUND 16.0
#define LIFT_WATER 8.0

// Data structure for guide points
enum struct Cell
{
	float flow;
    Address navArea;
	float center[3]; // cell position slightly above ground
    bool fixed; // fixed cell (elevator, ladder). STAGE_TIGHTEN does not trim or move these
}

#define CELL_BLOCK_FLOW     Cell::flow
#define CELL_BLOCK_NAVAREA  Cell::navArea
#define CELL_BLOCK_CENTER   Cell::center
#define CELL_BLOCK_FIXED    Cell::fixed

// How are two nav areas connected?
enum NavConnectionType {
    CONNECTED_NOT = 0,
    CONNECTED_ADJACENT = 1, // dir
    CONNECTED_LADDER = 2, // ladder -> team filtered, some ladders are infected only
    CONNECTED_ELEVATOR = 3 // elevator -> only survivors can use, usually one way.
};

// Connection to navArea
enum struct NavConnection
{
	Address navArea;
    NavConnectionType type;
}

// GetNavConnections filter
#define CON_KEEP_ALL 0 // keep all adjacent connections
#define CON_KEEP_FORWARD 1 // keep only forward-going adjacent connections
#define CON_KEEP_BACKWARD 2 // keep only backwards-going adjacent connections

ArrayList g_GuideCells;
ConVar g_hCvarMPGameMode, g_hCvarEnable, g_hCvarMax, g_hCvarSurvivors, g_hCvarInfected, g_hCvarSpec,
       g_hCvarBudget, g_hCvarFinaleAuto, g_hCvarZM, g_hCvarCooldown, g_hCvarCustom, g_hCvarFix, g_hCvarTighten;
bool gamemode_guidable, guide_ready, map_started, round_started, nav_started, enable, g_bL4D2, finale, finale_rescue, finale_gauntlet;
int g_iLaser, g_iLaserCustom, g_iLaserWhite;

DynamicDetour g_hRecomputeFlowDetour;
Handle g_hRecomputeFlow;
bool g_bFlowRecomputeHooked;
bool g_bMapFail;

bool finale_stitched; // finale guide was drawn
bool finale_backwards; // rescue vehicle is not at max flow -> flow cannot be used for guiding

bool elevator_available, blocked_available; // check fi l4dhooks is up to date

float t_finale_auto = -1.0;

ConVar g_hCvarFinale;
#define FINALE_ALWAYS 0 
#define FINALE_STARTED 1
#define FINALE_RESCUE 2
#define FINALE_NEVER 3
bool g_bFoundRescueVehicle;
bool g_bBlockedRescueVehicle;
float g_fMaxFlow, g_fFlowRescueVehicle;

int color_forward[4], color_backward[4]; // randomized every OnMapStart()

static float g_vTraverseHit[3];
#if DEBUG
int g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags;
char g_sHitSurfaceName[64];
#endif

// Player cooldown
enum struct PlayerTime
{
    float t_game;
    float t_cooldown;
}
PlayerTime g_PlayerTime[MAXPLAYERS+1];
float tClientRequest[MAXPLAYERS+1];

int g_iMenuPage[MAXPLAYERS+1]; // 0 -> menu closed

#define MAXCUSTOMKEYS 7
char TempKeysEmpty[MAXCUSTOMKEYS]; // empty
char TempKeysDefault[MAXCUSTOMKEYS]; // default

#define DURATION_DEFAULT 5.0
#define BACKWARD_DEFAULT 0
#define JOIN_CLIENT_DEFAULT 1
#define HINT_DEFAULT 1
#define CHAT_DEFAULT 1

// client-index prefs, when cookies are not available.
enum struct PTG_Prefs
{
	char CustomKeys[MAXCUSTOMKEYS];
    bool Backward;
    float Duration;
    bool Hint;
    bool Chat;
    int Style;
    bool updated;   // did client explicitly update any of these?
    bool synced;    // are these synced to cookies?
}

PTG_Prefs g_TempPrefs[MAXPLAYERS+1];

// clientprefs
Cookie g_cCustomKeys;
Cookie g_cBackward;
Cookie g_cDuration;
Cookie g_cHint;
Cookie g_cChat;
Cookie g_cStyle;

// Internal data structure
enum struct DataDraw
{
	bool pending;
    bool backward;
    float duration;
	bool join_client;
    bool hint;
    bool chat; // true for hints in chat, false for console
    bool whitelist; // Zombie Master (ignores cooldowns)
    char CustomKeys[MAXCUSTOMKEYS];
}

static DataDraw g_Requests[MAXPLAYERS+1];
ArrayList ProcessOrder;

#define STAGE_NONE      0    // Prep not running
#define STAGE_PREP      1    // First frame of Prep
#define STAGE_COLLECT   2    // Get all ESCAPE_ROUTE, CHECKPOINT, PLAYER_START and RESCUE_VEHICLE navmeshes
#define STAGE_SORT      3    // Sort cells by flow, remove cells with duplicate flow
#define STAGE_FIX       4    // Clean up bad connections between navmeshes. Certified Valve Product Moment (TM)
#define STAGE_BUILD     5    // Build static g_GuideCells with continuity and line-of-sight.
#define STAGE_FINALE    6    // If there is RESCUE_VEHICLE -> calculate path to max flow from rescue vehicle
#define STAGE_STITCH    7    // Join path to rescue vehicle
#define STAGE_TIGHTEN   8    // Tighten connections between cells, remove cells with mutual LOS.
#define STAGE_END       9    // Guide ready.

int g_iPrepStage, g_iPrepFrames, g_iErased, g_iNavBlocked, g_iTotalCollected, g_iTighten, g_iLoop;
float g_fFlowStart, g_fFlowCheckpoint, g_fFrameSpent, g_fPrepTotalTime;
Profiler g_hFrameProf; // GetEngineTime() is a float of uptime: ~1 ms steps after 2.3 h, ~31 ms after 3 days
bool g_bFrameFirst; // first operation in GameFrame
ArrayList allAreas, all_cells, RescueVehicleCells;
bool g_bMissingStart, g_bMissingCheckpoint, g_bFoundStart, g_bFoundCheckpoint;
Address g_aNavStart, g_aNavCheckpoint, g_aNavRescueVehicle;
float g_vRescueVehicle[3];

#define DETOUR_RUNNING 0 // search paused, frame budget spent. Resume next frame.
#define DETOUR_FAIL    1 // no path found
#define DETOUR_SUCCESS 2 // path found, waypoints in queue

// detour_join state. Kept between frames so the search can pause when the frame budget is spent.
Address g_aDetourStart;  // nav area client is standing on
float g_vDetourStartPos[3]; // client position the walk starts from
float g_fDetourStartFlow;   // flow at the start of the walk
Address g_aDetourCurr;   // current nav area
float g_vDetourCurr[3];  // current position
float g_fDetourFlow;     // current flow
float g_fDetourDFlow;    // current distance from target flow
float g_fDetourTarget;   // target flow
bool g_bDetourBackwards; // trying to walk down in flow towards the rescue vehicle
bool g_bDetourDistance;  // walk by vector distance instead of flow
bool g_bDetourNearest;   // last attempt without usable flow: walk towards the nearest guide cell instead of the last one
float g_vDetourGoal[3];  // goal of distance walk
float g_vDetourSplit[3]; // split point between two guide cells, used when g_iForward!=g_iBackward
bool g_bDrawTrace;       // true only while OnFrameDraw runs. TraceFilterStatic uses it with g_iDrawTeam.
int g_iDrawTeam;         // which team client is on
float g_fDetourRange;    // cellsplit range for the straight join from the player's position

ArrayList ConAdj, AdjNN;

// Detour walk state at a step that had more than one valid candidate. Popped on a dead end to try the other branches.
enum struct Crossroads
{
    Address navArea; // g_aDetourCurr
    float pos[3];    // g_vDetourCurr
    float flow;      // g_fDetourFlow
    float d_flow;    // g_fDetourDFlow
    bool distance;   // g_bDetourDistance
    int cells;       // g_iNumDetourCells
    Cell last;       // g_DetourCells[cells-1]: later steps may replace or modify it
    Cell first;      // g_DetourCells[0] and [1]: the ladder shortcut in detour_add_waypoint overwrites them
    Cell second;
}
ArrayList DetourCrossroads;

enum struct QueuedBeam
{
    float start[3];
    float end[3];
    bool backward;
}
QueuedBeam g_BeamQueue[MAX_BEAMS+1];
int g_iNumBeams;

int g_iDrawClient;      // client whose beams are being prepared, 0 if none
bool g_bDrawDetour;     // detour search for g_iDrawClient is still running
Cell g_DetourCells[MAX_BEAMS+1];
int g_iNumDetourCells;
float g_vDrawPos[3];    // client position used to join the guide
float g_RequestFirstPos[3]; // for hint system
float g_fRequestFlow; // for hint system
int g_iForward, g_iBackward; // temporary cell position for green and red beams
bool g_bStartPoleDrawn;
bool g_bEndPoleDrawn;
float g_fDelayBackward;
float g_fDelayForward;
int g_iBeamsForward;
int g_iBeamsBackward;

#define DRAW_MAX_FRAMES 100
int g_iDrawFrames;

#define SPLIT_CANDIDATES 10 // up to 4 continuous points (guide segments around 2 cells), then up to 6 cells

// Split candidates: a point between cell g_iSplitBack and cell g_iSplitFwd (equal: the cell itself), at fraction g_fSplitT.
int g_iSplitBack[SPLIT_CANDIDATES], g_iSplitFwd[SPLIT_CANDIDATES], g_iSplitCount;
float g_fSplitT[SPLIT_CANDIDATES], g_fSplitDist[SPLIT_CANDIDATES]; // squared vector distance to pos, -1 once tried

ArrayList explored_finale;

ArrayList cells_explore;
#define STITCH_GAP_OK 2 // how many cells ahead to check for further disjointed navAreas

enum struct CustomBeamStyle
{
	int modelIndex;
    char name[64];
    char path[PLATFORM_MAX_PATH];
}
#define MAX_CUSTOMSTYLES 16
CustomBeamStyle g_CustomStyles[MAX_CUSTOMSTYLES];
StringMap CustomStyleMap;
int g_iNumCustomStyles;

bool g_bLate;
Menu menu_ptg;

bool g_bStaticWater;
bool g_bDynamicWater;

void Check_Guidable()
{
    gamemode_guidable = !L4D_IsSurvivalMode();
    if (gamemode_guidable && g_bL4D2) gamemode_guidable = !L4D2_IsScavengeMode();
    PTG_Allowed();
}

bool is_prep_cooldown() // Prevent Guide_Prep() from firing if navmesh just changed
{
    if (finale_rescue) return false;
    return t_nav>GetGameTime();
}

void GetCvars()
{
    if (enable == g_hCvarEnable.BoolValue) return;
    enable = g_hCvarEnable.BoolValue;
    if (!enable) Guide_Cleanup();
    beams_cooldown_reset(_,true); // reset all requests and cooldowns
}

// Check if PTG can be used. Automatically fires Guide_Cleanup() if appropriate.
stock bool PTG_Allowed()
{
    bool allowed = enable && map_started && round_started && nav_started && gamemode_guidable && g_iLaser>0 && !g_bMapFail;
    if (!allowed)
    {
        if (guide_ready || PrepBusy()) Guide_Cleanup();
        if (ProcessOrder!=null && ProcessOrder.Length>0) beams_cooldown_reset(_,true); // kill all requests
    }
    return allowed;
}

// Clear PTG request for client.
void ClearRequest(int client)
{
    if (client<=0 || client>MaxClients) return;
    if (client==g_iDrawClient) ResetDraw();
    g_Requests[client].pending = false;
    g_Requests[client].duration = -1.0;
}

// Check how long to wait until cooldown wears off
stock float beams_cooldown(int client)
{
    if (g_hCvarCooldown.FloatValue<=0.0) return -1.0; // 0 -> no cooldown
    if (g_PlayerTime[client].t_game<=0.0 || g_PlayerTime[client].t_cooldown<=0.0) return -1.0;
    float dt;
    if (!g_Requests[client].whitelist)
    {
        dt = g_PlayerTime[client].t_cooldown<g_hCvarCooldown.FloatValue ? g_hCvarCooldown.FloatValue : g_PlayerTime[client].t_cooldown;
    }
    else
    {
        dt = g_PlayerTime[client].t_cooldown;
    }
    return g_PlayerTime[client].t_game+dt-GetGameTime();
}

// Client just rendered beams for given duration. Set cooldown to half the duration.
void beams_cooldown_update(const int client, float duration)
{
    g_PlayerTime[client].t_game = GetGameTime();
    g_PlayerTime[client].t_cooldown = duration/2.0;
}

// Reset all beam cooldowns. If client is specified, reset only for that client
// If request, reset beam requests too
void beams_cooldown_reset(const int client = -1, bool request = false)
{
    int i = client>0 ? client : 1;
    while (i<=MaxClients)
    {
        g_PlayerTime[i].t_game = -1.0;
        if (request) ClearRequest(i);
        if (i==client) break;
        i += 1;
    }
    if (request && client<0)
    {
        ProcessOrder.Clear();
        ResetDraw();
    }
}

// Draw survivor path for client, for duration in seconds
// backward: include backwards-going path.
// join_client: draw connection between client's origin and nearest point in survivor path.
// return true if request was queued. Beams are drawn later by OnFrameDraw.
// fail_hint -> print failure related hints and sounds
bool RequestGuide(int client, float duration = 5.0, bool backward = false, bool join_client = true, bool hint = true, bool fail_hint = true)
{
    if ( !IsValidClient(client) || IsFakeClient(client) ) return false;

    if (!PTG_Allowed())
    {
        if (hint && fail_hint)
        {
            RespondClientPreferredChannel(client, "[PTG] %t", "ptg_disabled");
            EmitSoundToClient(client,SOUND_DENY);
        }
        ClearRequest(client);
        return false;
    }

    if (guide_ready)
    {
        if (g_GuideCells==null || g_GuideCells.Length<=0) // guide is ready but we have catastrophic failure.
        {
            if (hint && fail_hint)
            {
                RespondClientPreferredChannel(client, "[PTG] %t", "ptg_disabled");
                EmitSoundToClient(client,SOUND_DENY);
            }
            ClearRequest(client);
            return false;
        }
    }

    int team = GetClientTeam(client);

    bool whitelist = false; // Zombie Master whitelist
    if (g_hCvarZM && g_hCvarZM.BoolValue && team!=TEAM_SURVIVOR)
    {
        whitelist = team==TEAM_INFECTED; // guaranteed to be Zombie Master
        if (!whitelist) // may also be in Spectator team
        {
            static char targetName[16];
            GetEntPropString(client, Prop_Data, "m_iName", targetName, sizeof(targetName));
            whitelist = strcmp(targetName,"zm_client",false) == 0;
        }
        if (whitelist) hint = false;
    }
    g_Requests[client].whitelist = whitelist;

    if (!g_Requests[client].pending)
    {
        float t_cooldown = beams_cooldown(client);
        if (t_cooldown>=0.01)
        {
            if (hint && fail_hint)
            {
                RespondClientPreferredChannel(client, "[PTG] %t %.2f s", "ptg_wait", t_cooldown);
                EmitSoundToClient(client,SOUND_DENY);
            }
            return false;
        }
    }

    if (duration < 0.1) duration = 0.1; // prevent beams with infinite lifetime
    else if (duration > 25.0) duration = 25.0; // prevent beams with infinite lifetime

    bool alive = IsPlayerAlive(client);

    if (!whitelist) // Check if player is blocked from drawing beams
    {
        bool blocked;
        switch (team) // Check team
        {
            case TEAM_SPECTATOR:
            {
                if (!g_hCvarSpec.BoolValue) blocked = true;
            }
            case TEAM_SURVIVOR:
            {
                if (!g_hCvarSurvivors.BoolValue) blocked = true;
            }
            case TEAM_INFECTED:
            {
                if (!g_hCvarInfected.BoolValue) blocked = true;
            }
        }
        if (!blocked && g_hCvarAlive.IntValue>0) // 0 -> all states allowed
        {
            switch (alive)
            {
                case true:
                {
                    if (g_hCvarAlive.IntValue == ACCEPT_DEAD) blocked = true;
                }
                default:
                {
                    if (g_hCvarAlive.IntValue == ACCEPT_ALIVE) blocked = true;
                }
            }
        }
        if (blocked)
        {
            if (hint && fail_hint)
            {
                RespondClientPreferredChannel(client, "[PTG] %t", "ptg_blocked");
                EmitSoundToClient(client,SOUND_DENY);
            }
            ClearRequest(client);
            return false;
        }
    }

    g_Requests[client].duration = duration;
    g_Requests[client].hint = hint;
    strcopy(g_Requests[client].CustomKeys,MAXCUSTOMKEYS,g_TempPrefs[client].CustomKeys);

    // Overrides
    if (whitelist)                                            g_Requests[client].CustomKeys[5] = ' '; // disable sounds
    if (team==TEAM_SURVIVOR && L4D_SurvivorNearDeath(client)) g_Requests[client].CustomKeys[1] = 's'; // force shake

    if (g_Requests[client].pending)
    {
        if (ProcessOrder.Length<=0) ProcessOrder.Push(client);
        if (hint && fail_hint) RespondClientPreferredChannel(client, "[PTG] %t %d/%d", "ptg_wait", g_iPrepStage, STAGE_END);
        return false;
    }

    g_Requests[client].backward = backward;
    g_Requests[client].join_client = join_client;
    g_Requests[client].pending = true;
    ProcessOrder.Push(client);
    return true;
}

// Draw beams for all clients. Use client's last duration for RequestGuide if available, or override=true to force duration.
void Guide_All_Clients(float duration = 5.0)
{
    #if DEBUG
        LogMessage("Guide_All_Clients %f", duration);
    #endif
    float t_now = GetGameTime();
    if (t_finale_auto>=0.0 && (t_now-t_finale_auto)<5.0) return;
    beams_cooldown_reset(); // reset cooldowns but not requests to draw
    for (int i = 1; i <= MaxClients; i++)
    {
        if (!IsValidClient(i) || IsFakeClient(i))
        {
            ClearRequest(i);
            continue;
        }
        if (g_Requests[i].pending)
        {
            if (ProcessOrder.Length<=0) ProcessOrder.Push(i);
            continue;
        }
        bool use_pref = g_Requests[i].duration<=0.0; // otherwise use parameters from latest request
        RequestGuide(i,
                    use_pref ? g_TempPrefs[i].Duration : duration,
                    use_pref ? g_TempPrefs[i].Backward : g_Requests[i].backward,
                    use_pref ? true                    : g_Requests[i].join_client,
                    use_pref ? g_TempPrefs[i].Hint     : g_Requests[i].hint,
                    false);
    }
    t_finale_auto = t_now;
}

Action Timer_Guide_All_Clients(Handle timer = null, float duration = 5.0)
{
    Guide_All_Clients(duration);
    return Plugin_Stop;
}

// Check if precalc is busy or about to start
stock bool PrepBusy()
{
    return STAGE_NONE < g_iPrepStage < STAGE_END;
}

// Kill prep, invalidate guide state and wipe all main data arrays.
void Guide_Cleanup()
{
    #if DEBUG   
        LogMessage("Guide_Cleanup");
    #endif
    guide_ready = false;
    finale_stitched = false;
    g_iPrepStage = STAGE_NONE;
    ResetDraw();
    delete g_GuideCells;
    delete allAreas;
    delete all_cells;
    delete RescueVehicleCells;
}

// Cleanup, and perform cell precalculation spanning many frames.
void Guide_Prep(bool force = false)
{
    if (!PTG_Allowed() || is_prep_cooldown()) return;
    if (!force && PrepBusy()) return;
    Guide_Cleanup();
    PrepBegin();
}

// Begin multi-frame guide beam precache calculation.
stock void PrepBegin()
{
    #if DEBUG>1
    LogMessage("PrepBegin");
    #endif
    g_iPrepStage = STAGE_PREP;
    g_iPrepFrames = 0;
    g_fPrepTotalTime = 0.0;
}

float frame_spent()
{
    g_hFrameProf.Stop();
    g_fFrameSpent += g_hFrameProf.Time;
    g_hFrameProf.Start();
    return g_fFrameSpent;
}

bool frame_budget_exceeded()
{
    float budget = g_hCvarBudget.FloatValue;
    if (budget<=0.0) return false;
    return (frame_spent()*1000.0)>=budget;
}

// Fired every OnGameFrame()
stock void ProcessPTG()
{
    if (!PTG_Allowed()) return;
    if (!PrepBusy() && ProcessOrder.Length<=0) return;
    if (g_hFrameProf==null) g_hFrameProf = new Profiler();
    g_fFrameSpent = 0.0;
    g_hFrameProf.Start();
    g_bFrameFirst = true;
    g_bDrawTrace = false;
    if (!guide_ready)
    {
        if (!PrepBusy()) Guide_Prep();
        if (PrepBusy())
        {
            static bool threw;
            if ( (threw && g_iPrepFrames>0) || (g_fPrepTotalTime>PREP_TIMEOUT && g_iPrepFrames>500) )
            {
                static char mapName[PLATFORM_MAX_PATH];
                GetCurrentMap(mapName,PLATFORM_MAX_PATH);
                threw = false;
                LogMessage("map %s stage %d failed after %.1f ms (%d frames). Please report any errors to plugin authors.", mapName, g_iPrepStage, g_fPrepTotalTime*1000.0, g_iPrepFrames);
                Guide_Cleanup();
                g_bMapFail = true;
                return;
            }
            g_iPrepFrames += 1;
            threw = true;
            OnFramePrep();
            threw = false;
        }
    }
    if (guide_ready && !frame_budget_exceeded())
    {
        g_bDrawTrace = true; // traversability traces will hit breakable walls
        OnFrameDraw();
        g_bDrawTrace = false;
    }
}

// Prepare and draw beams for clients in queue order.
// The client at the front of the queue stays there until all of its beams are ready. Only then is anything sent.
// When the frame budget is spent (including mid-detour), the loop exits and preparation resumes next frame.
stock void OnFrameDraw()
{
    if (!guide_ready || g_GuideCells==null || g_GuideCells.Length<=0) return; // keep requests queued until guide is rebuilt
    int client;
    while (ProcessOrder!=null && ProcessOrder.Length>0)
    {
        client = ProcessOrder.Get(0);
        // Drop stale requests
        if (!g_Requests[client].pending || !IsValidClient(client) || IsFakeClient(client))
        {
            ClearRequest(client);
            ProcessOrder.Erase(0);
            continue;
        }
        // Client already processing from last frame
        if (client==g_iDrawClient && (++g_iDrawFrames)>DRAW_MAX_FRAMES)
        {
            if (g_bDrawDetour)
            {
                g_bDrawDetour = false;
                g_iDrawFrames = 0;
            }
            else
            {
                g_Requests[client].pending = false;
                ProcessOrder.Erase(0);
                ResetDraw();
                continue;
            }
        }
        if (!g_bFrameFirst && frame_budget_exceeded()) return; // out of budget, resume next frame
        if (client!=g_iDrawClient) // Start preparing beams for this client
        {
            ResetDraw();
            DrawPrepare(client);
            g_bFrameFirst = false;
        }
        bool detoured = false;
        if (g_bDrawDetour)
        {
            int status = detour_step();
            if (status==DETOUR_RUNNING) return; // out of budget, continue next frame
            g_bDrawDetour = false;
            if (status==DETOUR_SUCCESS)
            {
                DrawQueueDetour(client);
                detoured = true;
            }
        }
        #if DEBUG
        int i_forward = g_iForward;
        #endif
        DrawQueueEnd(client,detoured);

        ProcessOrder.Erase(0);
        int beams = SendBeams(client,g_Requests[client].duration);
        #if DEBUG
        LogMessage("RequestGuide: client %d flow %f beams %d g_iForward %d frames %d", client, g_fRequestFlow, beams, i_forward, g_iDrawFrames);
        #endif
        if (beams>0) beams_cooldown_update(client,g_Requests[client].duration);
        ClearRequest(client);
        if (beams<=0) continue;
        if (g_Requests[client].hint && g_iBeamsForward>0) PrintGuideHint(client);
    }
}

// Tell client which way to look for the first forward beam. Uses g_RequestFirstPos and g_fRequestFlow from the latest draw.
void PrintGuideHint(int client)
{
    static float eye_client[3], dir[3];
    GetClientEyePosition(client,eye_client);
    SubtractVectors(g_RequestFirstPos, eye_client, dir);

    if (FloatAbs(dir[0])<=5.0 && FloatAbs(dir[1])<=5.0) // dir unstable if we are on the point
    {
        if (g_fRequestFlow>0.0)
            RespondClientPreferredChannel(client, "[PTG|%.0f|%.0f] %t%t", g_fRequestFlow, g_fMaxFlow, "ptg_look", dir[2]<=0.0 ? "ptg_down" : "ptg_up");
        else
            RespondClientPreferredChannel(client, "[PTG] %t%t", "ptg_look", dir[2]<=0.0 ? "ptg_down" : "ptg_up");
        return;
    }

    static float ang_client[3], ang_target[3], d_ang[3];
    GetClientEyeAngles(client,ang_client);
    GetVectorAngles(dir, ang_target);
    SubtractVectors(ang_target,ang_client,d_ang);
    d_ang[0] = AngleNormalized(d_ang[0]);
    d_ang[1] = AngleNormalized(d_ang[1]);

    static char str1[PLATFORM_MAX_PATH]; // left right ahead behind
    static char str2[PLATFORM_MAX_PATH]; // up down

    #define CONE 45.0

    // Yaw (horizontal)
    if (FloatAbs(d_ang[1])<=CONE) FormatEx(str1, sizeof(str1), "%T", "ptg_ahead", client);
    else if (FloatAbs(d_ang[1])>=(180.0-CONE)) FormatEx(str1, sizeof(str1), "%T", "ptg_behind", client);
    else FormatEx(str1, sizeof(str1), "%T", d_ang[1] > 0.0 ? "ptg_left" : "ptg_right", client);

    // Pitch (vertical)
    if (FloatAbs(d_ang[0])>=CONE) FormatEx(str2, sizeof(str2), "%T", d_ang[0] < 0.0 ? "ptg_up" : "ptg_down", client);
    else str2 = "";

    if (g_fRequestFlow>0.0)
        RespondClientPreferredChannel(client, "[PTG|%.0f|%.0f] %t%s %s", g_fRequestFlow, g_fMaxFlow, "ptg_look", str1, str2);
    else
        RespondClientPreferredChannel(client, "[PTG] %t%s %s", "ptg_look", str1, str2);
}


// Figure out where client is relative to static guide. If they can't reach it, explore navmesh.
void DrawPrepare(int client)
{
    g_iDrawClient = client;
    g_bDrawDetour = false;
    g_bStartPoleDrawn = false;
    g_bEndPoleDrawn = false;

    bool join_client = g_Requests[client].join_client;
    int team = GetClientTeam(client);
    g_iDrawTeam = team;
    bool alive = IsPlayerAlive(client);

    static float origin[3];
    bool self_origin = true;
    int target = client;

    if (!alive) // Check who their chase camera is set to. Take that origin instead.
    {
        int observermode = GetEntProp(client, Prop_Send, "m_iObserverMode");
        if (observermode==4 || observermode==5)
        {
            target = GetEntPropEnt(client, Prop_Send, "m_hObserverTarget");
            if (target>0 && IsValidEntity(target) && target!=INVALID_ENT_REFERENCE)
            {
                self_origin = false;
                if (IsValidClient(target)) alive = IsPlayerAlive(target);
            }
            else target = client;
        }
    }
    else if (team==TEAM_SURVIVOR && L4D_SurvivorNearDeath(client))
    {
        g_Requests[client].CustomKeys[1] = 's'; // force shake
    }

    GetEntPropVector(target, Prop_Data, "m_vecAbsOrigin", origin);

    Address navArea = GetNearestNavAreaHierarchy(origin,NAV_RANGE,true,TEAM_SURVIVOR);
    float flow = navArea!=Address_Null ? L4D2Direct_GetTerrorNavAreaFlow(navArea) : -1.0;
    g_fRequestFlow = flow;

    if (!alive && self_origin)
    {
        // origin is client eye pos
        if (join_client)
        {
            float low[3];
            low = origin;
            low[2] -= LIFT_GROUND;
            TR_TraceRayFilter(origin,low,MASK_PTG,RayType_EndPoint,TraceFilterStatic);
            if (TR_DidHit()) { TR_GetEndPosition(low); low[2] += 1.0; }
            origin[2] = low[2];
        }
    }
    else if (!alive || !MoveClientAboveWater(target,origin,_,true))
    {
        // origin is ground level, raise slightly
        LiftFromGroundCheap(origin,false);
    }

    g_vDrawPos = origin;
    detour_begin(navArea,origin,flow,team,alive ? CELLSPLIT_RANGE : -1.0);
}

// Start joining pos to the guide. Call detour_step until it stops returning DETOUR_RUNNING.
void detour_begin(Address navArea, float pos[3], float flow, int team, float range)
{
    #if DEBUG>1
    LogMessage("try detour_join %f", flow);
    #endif
    g_aDetourStart = navArea;
    g_vDetourStartPos = pos;
    g_fDetourStartFlow = flow;
    g_fDetourRange = range;
    g_iDrawTeam = team;
    g_bDrawDetour = true;
    if (ConAdj==null) ConAdj = new ArrayList(sizeof(NavConnection));
    if (AdjNN==null) AdjNN = new ArrayList(); // nearest neighbor explore for dips in flow when about to climb a ladder
    g_iNumDetourCells = 0; // detour_step tries the straight join first, then starts the walk
}

// reverse: head down in flow for the rescue vehicle, otherwise up in flow. nearest: head for the guide cell nearest to the start by vector distance.
void detour_restart(bool reverse, bool nearest = false)
{
    g_bDetourBackwards = reverse;
    g_bDetourNearest = nearest;
    g_fDetourTarget = reverse ? g_fFlowRescueVehicle : g_fMaxFlow;
    g_aDetourCurr = g_aDetourStart;
    g_vDetourCurr = g_vDetourStartPos;
    g_fDetourFlow = g_fDetourStartFlow;
    g_bDetourDistance = reverse || g_fDetourStartFlow<=0.0; // flow may be useless, but we can try walking towards goal until we have useful flow
    if (reverse) g_vDetourGoal = g_vRescueVehicle;
    else if (nearest)
    {
        int i_fwd, i_back;
        try_guide_cellsplit(g_vDetourStartPos,-1.0,g_vDetourGoal,i_fwd,i_back,g_aDetourStart,_,true,g_iDrawTeam);
    }
    else g_GuideCells.GetArray(g_GuideCells.Length-1,g_vDetourGoal,3,CELL_BLOCK_CENTER);
    g_fDetourDFlow = g_bDetourDistance ? detour_goal_dist_sq(g_aDetourStart) : FloatAbs(g_fDetourFlow-g_fDetourTarget);
    g_DetourCells[0].center = g_vDetourStartPos;
    g_DetourCells[0].flow = g_fDetourStartFlow;
    g_DetourCells[0].navArea = g_aDetourStart;
    g_DetourCells[0].fixed = true;
    g_iNumDetourCells = 1;
    ResetExplored();
    AddExplored(L4D_GetNavAreaID(g_aDetourStart));
    if (DetourCrossroads==null) DetourCrossroads = new ArrayList(sizeof(Crossroads));
    else DetourCrossroads.Clear();
}

// Distance to goal
float detour_goal_dist_sq(Address navArea)
{
    float p[3];
    p = g_vDetourGoal;
    if (elevator_available) navmesh_clip(navArea,p);
    else                    L4D_GetNavAreaCenter(navArea,p);
    p[2] += LIFT_GROUND;
    return GetVectorDistance(p,g_vDetourGoal,true);
}

// returns DETOUR_*. On DETOUR_SUCCESS, sets g_iForward, g_iBackward and g_vDetourSplit, unless detour hit beam limit and gave up early.
int detour_step()
{
    float flow_temp, flow_best, d_flow_temp, d_flow_best;
    static float pos_temp[3], pos_best[3];
    Address navArea_best;
    static NavConnection nav_connection;
    int i;
    NavConnectionType best_NavConnectionType;
    static Crossroads cross;

    if (g_iNumDetourCells<=0)
    {
        if (!g_bFrameFirst && frame_budget_exceeded()) return DETOUR_RUNNING;
        g_bFrameFirst = false;
        g_DetourCells[0].center = g_vDetourStartPos;
        g_iNumDetourCells = 1;
        if (GetEntityMoveType(g_iDrawClient)==MOVETYPE_LADDER)
        {
            if (try_guide_cellsplit(g_vDetourStartPos,-1.0,g_vDetourSplit,g_iForward,g_iBackward,_,_,true,g_iDrawTeam) && g_iForward!=g_iBackward &&
                g_GuideCells.Get(g_iBackward,CELL_BLOCK_FIXED) && g_GuideCells.Get(g_iForward,CELL_BLOCK_FIXED) &&
                GetVectorDistance(g_vDetourStartPos,g_vDetourSplit,true)<=10000.0 && twopos_traversable(g_vDetourStartPos,g_vDetourSplit,_,_,false) )
            {
                g_DetourCells[0].center = g_vDetourSplit;
                return DETOUR_SUCCESS;
            }
        }
        if (try_guide_cellsplit(g_vDetourStartPos,g_fDetourStartFlow,g_vDetourSplit,g_iForward,g_iBackward,g_aDetourStart,g_fDetourRange,_,g_iDrawTeam))
            return DETOUR_SUCCESS;
        if (g_aDetourStart==Address_Null || !g_Requests[g_iDrawClient].join_client) return DETOUR_FAIL;
        detour_restart(finale_stitched && finale_backwards);
    }

    while (g_aDetourCurr != Address_Null)
    {
        if (!g_bFrameFirst && frame_budget_exceeded())
        {
            #if DEBUG>1
            LogMessage("DETOUR_RUNNING out of budget");
            #endif
            return DETOUR_RUNNING;
        }
        g_bFrameFirst = false;

        bool found;
        bool success;
        bool best_steep;
        int valid = 0; // candidates that passed the filters. More than one makes this step a crossroads
        flow_best = g_fDetourFlow;
        d_flow_best = g_fDetourDFlow;
        int count = GetNavConnections(g_aDetourCurr,ConAdj,g_iDrawTeam,true,true,true,CON_KEEP_FORWARD);
        bool walls = hit_infected_walls();
        for (i = 0; i < count; i++)
        {
            ConAdj.GetArray(i,nav_connection,sizeof(NavConnection));
            if (nav_connection.navArea==Address_Null || nav_connection.type<=CONNECTED_NOT) continue;
            if (nav_connection.navArea==g_aDetourCurr) continue;
            if (IsExplored(nav_connection.navArea,false)) continue; // false to keep branches open
            int spawnAttrs = L4D_GetNavArea_SpawnAttributes(nav_connection.navArea);
            bool goal = (!g_bDetourBackwards && escape_route_in_guide() && spawnAttrs&NAV_SPAWN_ESCAPE_ROUTE) || (finale_stitched && spawnAttrs&NAV_SPAWN_RESCUE_VEHICLE);
            if (!goal && blocked_available && L4D_NavArea_IsBlocked(nav_connection.navArea,g_iDrawTeam,true)) continue;
            flow_temp = L4D2Direct_GetTerrorNavAreaFlow(nav_connection.navArea);
            L4D_GetNavAreaCenter(nav_connection.navArea,pos_temp); LiftFromGroundCheap(pos_temp,false);
            d_flow_temp = g_bDetourDistance ? detour_goal_dist_sq(nav_connection.navArea) : FloatAbs(flow_temp-g_fDetourTarget);
            #if DEBUG>1
                LogMessage("detour_join %d %.1f try %d %d %.1f %.1f", g_aDetourCurr, g_fDetourFlow, nav_connection.type, nav_connection.navArea, flow_temp, d_flow_temp);
            #endif
            int count2 = navArea_ladder_navAreas(nav_connection.navArea,AdjNN,g_iDrawTeam); // ladder intervention. flow dips when stepping onto ladder navmeshes...
            for (int i2 = 0; i2 < count2; i2++)
            {
                Address adjArea = AdjNN.Get(i2);
                if (adjArea == Address_Null || adjArea == g_aDetourCurr || adjArea == nav_connection.navArea) continue;
                float new_flow = L4D2Direct_GetTerrorNavAreaFlow(adjArea);
                float new_d_flow = g_bDetourDistance ? detour_goal_dist_sq(adjArea) : FloatAbs(new_flow-g_fDetourTarget);
                if (new_d_flow<d_flow_temp)
                {
                    #if DEBUG>1
                    LogMessage("Ladder intervention %.1f -> %.1f", flow_temp, new_flow);
                    #endif
                    d_flow_temp = new_d_flow;
                }
            }
            if (g_bDetourDistance && !g_bDetourBackwards && flow_temp>0.0) d_flow_temp = -flow_temp; // avoid losing cell that just stepped into valid flow
            if (d_flow_temp>g_fDetourDFlow) continue;
            bool steep = nav_connection.type == CONNECTED_ADJACENT && nav_too_steep(g_aDetourCurr,nav_connection.navArea,g_iDrawTeam);
            if (steep && g_bDetourDistance) continue;
            valid++;
            if (found && !goal && d_flow_temp>d_flow_best && !best_steep) continue;
            if (found && !best_steep && steep)
            {
                #if DEBUG>1
                LogMessage("detour_join steep skip");
                #endif
                continue; // prefer to go down than up
            }
            bool reaches_goal = goal && !steep;
            if ( !found || reaches_goal || d_flow_temp<=d_flow_best || best_steep )
            {
                if (walls && nav_connection.type==CONNECTED_ADJACENT && infected_wall_between(g_vDetourCurr,pos_temp))
                {
                    #if DEBUG>1
                    LogMessage("detour_join %d -> %d infected_wall_between", g_aDetourCurr, nav_connection.navArea);
                    #endif
                    continue;
                }
                success = reaches_goal;
                flow_best = flow_temp;
                d_flow_best = d_flow_temp;
                navArea_best = nav_connection.navArea;
                pos_best = pos_temp;
                found = true;
                best_steep = steep;
                best_NavConnectionType = nav_connection.type;
                if (success) break;
            }
        }

        if (found)
        {
            AddExplored(L4D_GetNavAreaID(navArea_best));
            if (valid>1 || success)
            {
                cross.navArea = g_aDetourCurr;
                cross.pos = g_vDetourCurr;
                cross.flow = g_fDetourFlow;
                cross.d_flow = g_fDetourDFlow;
                cross.distance = g_bDetourDistance;
                cross.cells = g_iNumDetourCells;
                cross.last = g_DetourCells[g_iNumDetourCells-1];
                cross.first = g_DetourCells[0];
                cross.second = g_DetourCells[1];
                DetourCrossroads.PushArray(cross);
            }
            L4D_GetNavAreaCenter(navArea_best,pos_best); LiftFromGround(pos_best,true,true);
            detour_add_waypoint(pos_best,navArea_best,flow_best,best_NavConnectionType);
        }

        if (!found) // nowhere to go
        {
            if (DetourCrossroads.Length>0) // back to the closest crossroads and try its other branches
            {
                int top = DetourCrossroads.Length-1;
                DetourCrossroads.GetArray(top,cross);
                DetourCrossroads.Erase(top);
                #if DEBUG>1
                LogMessage("detour_join dead end at %d, back to crossroads %d (%d left)", g_aDetourCurr, cross.navArea, top);
                #endif
                g_aDetourCurr = cross.navArea;
                g_vDetourCurr = cross.pos;
                g_fDetourFlow = cross.flow;
                g_fDetourDFlow = cross.d_flow;
                g_bDetourDistance = cross.distance;
                g_iNumDetourCells = cross.cells;
                g_DetourCells[0] = cross.first;
                g_DetourCells[1] = cross.second;
                g_DetourCells[cross.cells-1] = cross.last;
                continue;
            }
            #if DEBUG>1
            LogMessage("detour_join stuck at %d %.1f, target flow %.1f", g_aDetourCurr, g_fDetourFlow, g_fDetourTarget);
            #endif
            if (!g_bDetourBackwards && (g_bDetourNearest || g_fDetourStartFlow>0.0)) return DETOUR_FAIL;
            #if DEBUG>1
            LogMessage("detour_join %s",
            g_bDetourBackwards ? "reverse walk failed, walking forward in flow" : "no flow and no way to the last guide cell, walking to the nearest one");
            #endif
            detour_restart(false,!g_bDetourBackwards);
            continue;
        }

        if (g_iNumDetourCells>g_hCvarMax.IntValue) // past the beam limit: nothing more can be drawn
        {
            if (!g_bDetourDistance) return DETOUR_SUCCESS;
            if (g_bDetourNearest || g_fDetourStartFlow>0.0) return DETOUR_FAIL;
            detour_restart(false,true);
            continue;
        }

        #if DEBUG>1
        LogMessage("detour_join found %d %.1f -> %d %.1f", g_aDetourCurr, g_fDetourFlow, navArea_best, flow_best);
        #endif

        if (detour_finish()) return DETOUR_SUCCESS;

        g_vDetourCurr = pos_best;
        g_aDetourCurr = navArea_best;
        g_fDetourFlow = flow_best;
        g_fDetourDFlow = d_flow_best;
        if (g_bDetourDistance && !g_bDetourBackwards && flow_best>0.0) // flow recovered
        {
            g_bDetourDistance = false;
            g_fDetourDFlow = FloatAbs(flow_best-g_fDetourTarget);
        }

    }
    return DETOUR_FAIL;
}

// Join the detour to the guide
bool detour_finish()
{
    int i_fwd, i_back, n = g_iNumDetourCells-1;
    if (!try_guide_cellsplit(g_DetourCells[n].center,g_DetourCells[n].flow,g_vDetourSplit,i_fwd,i_back,
                             g_DetourCells[n].navArea,CELLSPLIT_RANGE,_,g_iDrawTeam))
        return false;
    g_iForward = i_fwd; g_iBackward = i_back;

    // Shortcut: slide cell 1 along cell 1 -> cell 2 to the point nearest the start, if the start sees it
    if (g_iNumDetourCells>2 && !g_DetourCells[1].fixed)
    {
        float pos_mid[3];
        if (project_forward(g_DetourCells[1].center,g_DetourCells[2].center,g_DetourCells[0].center,pos_mid) &&
            twopos_traversable(g_DetourCells[0].center,pos_mid,_,_,false) && twopos_traversable(pos_mid,g_DetourCells[2].center,_,_,false))
            g_DetourCells[1].center = pos_mid;
    }
    #if DEBUG>1
    LogMessage("detour_join success flow %f i_forward %d i_backward %d", g_fDetourFlow, g_iForward, g_iBackward);
    #endif
    return true;
}

// Queue detour beams (always green)
int DrawQueueDetour(int client)
{
    static float pos_curr[3], pos_temp[3];
    int beams = 0;
    int max = g_hCvarMax.IntValue;
    if (max>MAX_BEAMS) max = MAX_BEAMS;
    
    pos_curr = g_DetourCells[0].center;

    #if DEBUG>1
    for (int i = 0; i < g_iNumDetourCells; i++)
    {
        LogMessage("detour cell %d (%.0f %.0f %.0f) fixed %d", i, g_DetourCells[i].center[0], g_DetourCells[i].center[1], g_DetourCells[i].center[2], g_DetourCells[i].fixed);
        if ((i+1)<g_iNumDetourCells)
            LogMessage("detour %d -> %d LOS %d", i, i+1, twopos_traversable(g_DetourCells[i].center,g_DetourCells[i+1].center,_,_,false));
        if ((i+2)<g_iNumDetourCells)
            LogMessage("detour %d -> %d LOS %d", i, i+2, twopos_traversable(g_DetourCells[i].center,g_DetourCells[i+2].center,_,_,false));
    }
    #endif

    for (int i = 1; i < g_iNumDetourCells; i++)
    {
        pos_temp = g_DetourCells[i].center;
        beams += QueueBeam(pos_curr,pos_temp);
        pos_curr = pos_temp;
        if (beams>=max) break;
    }
    if (beams<max) // join beams, same as DrawPrepare's for a client
    {
        if (g_Requests[client].join_client) beams += QueueBeam(pos_curr,g_vDetourSplit,_,g_iNumDetourCells>1 ? 1.0 : 256.0);
                                            beams += QueueBeamToCell(client,g_vDetourSplit,g_iForward,_,1.0);
        if (g_Requests[client].backward)    beams += QueueBeamToCell(client,g_vDetourSplit,g_iBackward,true,1.0);
    }
    #if DEBUG>1
    LogMessage("detour_join %d beams", beams);
    #endif
    return beams;
}

#define DETOUR_BASIC 0

bool detour_add_waypoint(float pos[3], Address navArea, float flow, NavConnectionType connection)
{
    #if DETOUR_BASIC
        g_DetourCells[g_iNumDetourCells].center = pos;
        g_DetourCells[g_iNumDetourCells].navArea = navArea;
        g_DetourCells[g_iNumDetourCells].flow = flow;
        g_iNumDetourCells += 1;
        return true;
    #endif

    static Cell cell;

    if (connection==CONNECTED_LADDER)
    {
        float close[3],far[3];
        if (GetLadderAttachmentPoints(g_aDetourCurr,navArea,close,far,g_iDrawTeam,true))
        {
            cell = g_DetourCells[g_iNumDetourCells-1];
            cell.center = close;
            cell.fixed = true;
            float pos_split[3];
            if ( g_iNumDetourCells<=3 && project_forward(close,far,g_vDetourStartPos,pos_split) &&
             GetVectorDistance(g_vDetourStartPos,pos_split,true)<=(GetEntityMoveType(g_iDrawClient)==MOVETYPE_LADDER ? 10000.0 : 1024.0) )
            {
                g_DetourCells[0].center = pos_split; // client is already on this ladder: start the path there
                g_iNumDetourCells = 1;               // drop the navmesh at the base, if the walk went there first
            }
            else if ( !g_DetourCells[g_iNumDetourCells-1].fixed && twopos_traversable(g_vDetourCurr,cell.center,_,_,false) &&
                 (g_iNumDetourCells<=1 || twopos_traversable(g_DetourCells[g_iNumDetourCells-2].center,cell.center,_,_,false)) )
            {
                g_DetourCells[g_iNumDetourCells-1] = cell;
            }
            else
            {
                g_DetourCells[g_iNumDetourCells++] = cell;
            }
            if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
            cell.navArea = navArea;
            cell.center = far;
            cell.flow = flow;
            cell.fixed = true;
            g_DetourCells[g_iNumDetourCells++] = cell;
            if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
            cell.center = pos;
            cell.fixed = false;
            g_DetourCells[g_iNumDetourCells++] = cell;
            return true;
        }
    }

    float pos_lifted[3], pos_mid[3];
    cell.center = pos;
    cell.navArea = navArea;
    cell.flow = flow;
    cell.fixed = connection==CONNECTED_ELEVATOR; // cell is static: set every call
    if (cell.fixed) g_DetourCells[g_iNumDetourCells-1].fixed = true;

    // Check if cell_prev can be shifted to this position instead of adding a new cell.
    if (g_iNumDetourCells>1 && !g_DetourCells[g_iNumDetourCells-1].fixed)
    {
        if ( GetVectorDistance(g_vDetourCurr,pos,true)<=1024.0 && twopos_traversable(g_DetourCells[g_iNumDetourCells-2].center,pos,_,_,false) )
        {
            g_DetourCells[g_iNumDetourCells-1] = cell;
            return true;
        }
    }

    bool LOS = twopos_traversable(g_vDetourCurr,pos);
    float vHit[3];
    vHit = g_vTraverseHit;

    // Check if cell_prev can be shifted to this position instead of adding a new cell.
    if (LOS && g_iNumDetourCells>1 && !g_DetourCells[g_iNumDetourCells-1].fixed)
    {
        if (twopos_traversable(g_DetourCells[g_iNumDetourCells-2].center,pos))
        {
            get_midpoint(pos,g_DetourCells[g_iNumDetourCells-2].center,pos_mid);
            if (valid_ground(pos_mid))
            {
                g_DetourCells[g_iNumDetourCells-1] = cell;
                return true;
            }
        }
    }

    int n_before = g_iNumDetourCells;
    while (!LOS)
    {
        
        // Try nav center
        if (g_iNumDetourCells == 1)
        {
            L4D_GetNavAreaCenter(g_aDetourStart,pos_mid);
            LiftFromGround(pos_mid,true,true);
            if (twopos_traversable(g_vDetourCurr,pos_mid,_,_,false) && twopos_traversable(pos,pos_mid,_,_,false))
            {
                cell.center = pos_mid;
                g_DetourCells[g_iNumDetourCells++] = cell;
                g_DetourCells[g_iNumDetourCells-1].fixed = false;
                if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
                LOS = true;
                break;
            }
        }
        
        // Try gateway navmesh (windows, doors, etc.)
        Address mid = TryNavGateway(g_aDetourCurr,navArea,g_vDetourCurr,pos,g_iDrawTeam);
        if (mid!=Address_Null)
        {
            L4D_GetNavAreaCenter(mid,pos_mid);
            LiftFromGround(pos_mid,true,true);
            if (twopos_traversable(g_vDetourCurr,pos_mid,_,_,false) && twopos_traversable(pos_mid,pos,_,_,false))
            {
                g_DetourCells[g_iNumDetourCells].center = pos_mid;
                g_DetourCells[g_iNumDetourCells].navArea = mid;
                g_DetourCells[g_iNumDetourCells].fixed = false;
                g_DetourCells[g_iNumDetourCells].flow = L4D2Direct_GetTerrorNavAreaFlow(mid);
                g_iNumDetourCells += 1;
                if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
                LOS = true;
                break;
            }
        }
        
        // Portal trick
        if (elevator_available)
        {
            if (nav_portal(g_aDetourCurr,navArea,pos_mid))
            {
                LiftFromGround(pos_mid,true,true);
                LOS = twopos_traversable(g_vDetourCurr,pos_mid,_,_,false) && twopos_traversable(pos_mid,pos,_,_,false);
                if (LOS)
                {
                    cell.center = pos_mid;
                    g_DetourCells[g_iNumDetourCells++] = cell;
                    g_DetourCells[g_iNumDetourCells-1].fixed = false;
                    if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
                    break;
                }
            }
        }

        // Try to z-climb over obstacle
        if (ClimbOverObstacle(g_vDetourCurr,pos,pos_mid,true,DZ_TOO_HIGH-LIFT_GROUND,LIFT_GROUND))
        {
            cell.center = pos_mid;
            g_DetourCells[g_iNumDetourCells++] = cell;
            g_DetourCells[g_iNumDetourCells-1].fixed = false;
            if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
            LOS=true;
            break;
        }
        
        // LOS rescue
        if (LOS_rescue_cheap(g_vDetourCurr,pos,pos_mid))
        {
            cell.center = pos_mid;
            g_DetourCells[g_iNumDetourCells++] = cell;
            g_DetourCells[g_iNumDetourCells-1].fixed = false;
            if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
            LOS = true;
            break;
        }
        
        // Try lifting 
        
        pos_mid = vHit;
        LiftFromGround(pos_mid,true,true,DZ_TOO_HIGH);
        LOS = !jump_too_steep(g_vDetourCurr[2],pos_mid[2]) && twopos_traversable(g_vDetourCurr,pos_mid,_,_,false) && twopos_traversable(pos_mid,pos,_,_,false);
        if (LOS)
        {
            cell.center = pos_mid;
            g_DetourCells[g_iNumDetourCells++] = cell;
            g_DetourCells[g_iNumDetourCells-1].fixed = false;
            if (g_iNumDetourCells>g_hCvarMax.IntValue) return true;
            LOS = true;
            break;
        }

        pos_lifted = pos;
        LiftFromGroundCheap(pos_lifted,false);
        LOS = twopos_traversable(g_vDetourCurr,pos_lifted,_,_,false);
        if (LOS) pos = pos_lifted;
        
        break;
    }
    if (g_iNumDetourCells>n_before) detour_skip_corner();
    cell.center = pos;
    g_DetourCells[g_iNumDetourCells++] = cell;
    return LOS;
}

// The last cell was just replaced: if the cell two back sees it, the cell between them is no longer needed.
void detour_skip_corner()
{
    int n = g_iNumDetourCells;
    if (n>2 && !g_DetourCells[n-2].fixed && twopos_traversable(g_DetourCells[n-3].center,g_DetourCells[n-1].center,_,_,false))
    {
        float mid[3];
        get_midpoint(g_DetourCells[n-3].center,g_DetourCells[n-1].center,mid);
        if (valid_ground(mid))
        {
            g_DetourCells[n-2] = g_DetourCells[n-1];
            g_iNumDetourCells -= 1;
        }
    }
}

// Find cells closest to pos (-1 on failure). i_flow by flow, i_dist by vector distance to the continuous guide
void closest_cells(float pos[3], float flow, int &i_dist, int &i_flow)
{
    static Cell cell;
    static float a[3], p[3];
    bool use_flow = flow_usable(flow);
    float best_dist = -1.0, best_flow = -1.0, d, t;
    i_dist = -1; i_flow = -1;
    for (int i = 0; i < g_GuideCells.Length; i++)
    {
        g_GuideCells.GetArray(i,cell,sizeof(Cell));
        t = i>0 ? segment_fraction(a,cell.center,pos) : 1.0; // nearest point p of segment i-1 -> i
        if (t<=0.0)      p = a;
        else if (t>=1.0) p = cell.center;
        else
        {
            p[0] = a[0]+(cell.center[0]-a[0])*t;
            p[1] = a[1]+(cell.center[1]-a[1])*t;
            p[2] = a[2]+(cell.center[2]-a[2])*t;
        }
        a = cell.center;
        d = GetVectorDistance(pos,p,true);
        if (best_dist<0.0 || d<best_dist)
        { 
            best_dist = d;
            i_dist = t<0.5 ? i-1 : i;
        }
        if (use_flow)
        {
            d = FloatAbs(cell.flow-flow);
            if (best_flow<0.0 || d<best_flow)
            {
                best_flow = d;
                i_flow = i;
            }
        }
        if (best_dist<=256.0 && (!use_flow || best_flow==0.0)) break; // found exact match
    }
}

// Fraction t of the projection of pos onto the line a -> b: 0 at a, 1 at b.
float segment_fraction(float a[3], float b[3], float pos[3])
{
    float abx = b[0]-a[0], aby = b[1]-a[1], abz = b[2]-a[2];
    float ab2 = abx*abx + aby*aby + abz*abz;
    if (ab2<=0.0) return 0.0;
    return ((pos[0]-a[0])*abx + (pos[1]-a[1])*aby + (pos[2]-a[2])*abz)/ab2;
}

// Position of split candidate k.
void split_point(int k, float p[3])
{
    g_GuideCells.GetArray(g_iSplitBack[k],p,3,CELL_BLOCK_CENTER);
    if (g_iSplitFwd[k]==g_iSplitBack[k]) return;
    static float b[3];
    g_GuideCells.GetArray(g_iSplitFwd[k],b,3,CELL_BLOCK_CENTER);
    p[0] += (b[0]-p[0])*g_fSplitT[k];
    p[1] += (b[1]-p[1])*g_fSplitT[k];
    p[2] += (b[2]-p[2])*g_fSplitT[k];
}

// Add a split candidate, unless the same point was already checked
void split_add(float pos[3], int back, int fwd, float t)
{
    for (int j = 0; j < g_iSplitCount; j++)
    {
        if (g_iSplitBack[j]==back && g_iSplitFwd[j]==fwd) return;
    }
    if (g_iSplitCount>=SPLIT_CANDIDATES) return;
    int k = g_iSplitCount;
    g_iSplitBack[k] = back; g_iSplitFwd[k] = fwd; g_fSplitT[k] = t;
    static float p[3];
    split_point(k,p);
    g_fSplitDist[k] = GetVectorDistance(pos,p,true);
    g_iSplitCount += 1;
}

// Try candidates from best to worst. A candidate counts if a survivor can walk to it in a straight line from pos. unchecked: do not check traversability
bool split_try(int first, float pos[3], Address navArea, float max_distance, float pos_split[3], int &i_forward, int &i_backward, bool unchecked = false, int team = TEAM_SURVIVOR)
{
    static float p[3];
    int best = 0;
    while (best>=0)
    {
        best = -1;
        for (int j = first; j < g_iSplitCount; j++)
        {
            if (g_fSplitDist[j]>=0.0 && (best<0 || g_fSplitDist[j]<g_fSplitDist[best])) best = j;
        }
        if (best<0) break;
        if (max_distance>0.0 && g_fSplitDist[best]>max_distance*max_distance) break; // nearest first: the rest are too far as well
        g_fSplitDist[best] = -1.0; // tried
        split_point(best,p);
        if (FloatAbs(p[2]-pos[2])>=DZ_TOO_HIGH)
        {
            int i_near = g_fSplitT[best]<0.5 ? g_iSplitBack[best] : g_iSplitFwd[best]; // cell whose navmesh the candidate is closest to
            Address navArea_test;
            if (g_fSplitT[best]<=0.01 || g_fSplitT[best]>=0.99) navArea_test = g_GuideCells.Get(i_near,CELL_BLOCK_NAVAREA);
            else                                                navArea_test = L4D_GetNearestNavArea(p,NAV_RANGE,true,false,false,team);
            bool steep;
            if (navArea!=Address_Null && navArea_test!=Address_Null) steep = nav_too_steep(navArea,navArea_test,team);
            else                                                     steep = jump_too_steep(pos[2],p[2],team);
            if (steep)
            {
                #if DEBUG>1
                LogMessage("split_try %d nav_too_steep %d %d", best, navArea, navArea_test);
                #endif
                continue;
            }
        }
        #if DEBUG>1
        if (!unchecked && IsValidClient(g_iDrawClient))
        {
            LogMessage("split_try %d %d->%d %.1f", best, g_iSplitBack[best], g_iSplitFwd[best], g_fSplitT[best]);
            TE_SetupBeamPoints(pos,p,g_iLaser,0,0,0,g_Requests[g_iDrawClient].duration/2.0,1.0,1.0,0,0.0,{255,255,255,255},0);
            TE_SendToClient(g_iDrawClient);
        }
        #endif
        if ( unchecked || twopos_traversable(pos,p,true,max_distance) )
        {
            pos_split = p;
            i_backward = g_iSplitBack[best];
            i_forward = g_iSplitFwd[best];
            return true;
        }
    }
    return false;
}

// navArea: navmesh at pos, rejects candidates nav_too_steep from it. max_distance: ignore candidates farther away (<=0.0 for any).
// unchecked: skip traversability validation, pos_split gives the nearest point of the guide (always succeeds).
stock bool try_guide_cellsplit(float pos[3], float flow, float pos_split[3], int &i_forward, int &i_backward,
                                Address navArea = Address_Null, float max_distance = -1.0, bool unchecked = false, int team = TEAM_SURVIVOR)
{
    int length = g_GuideCells.Length;
    if (length<=0) return false;
    int closest[2];
    closest_cells(pos,flow,closest[0],closest[1]);
    if (closest[1]==closest[0]) closest[1] = -1;
    i_forward = closest[0];
    i_backward = closest[0];
    g_iSplitCount = 0;
    static float a[3], b[3], t;

    // 1) Continuous guide
    for (int c = 0; c < 2; c++)
    {
        if (closest[c]<0) continue;
        for (int s = closest[c]-1; s <= closest[c]; s++) // segment s -> s+1
        {
            if (s<0 || (s+1)>=length) continue;
            g_GuideCells.GetArray(s,a,3,CELL_BLOCK_CENTER);
            g_GuideCells.GetArray(s+1,b,3,CELL_BLOCK_CENTER);
            t =              segment_fraction(a,b,pos);
            if (t<=0.0)      split_add(pos,s,s,0.0);     // on top of cell s
            else if (t>=1.0) split_add(pos,s+1,s+1,0.0); // on top of cell s+1
            else             split_add(pos,s,s+1,t);
        }
    }
    if (split_try(0,pos,navArea,max_distance,pos_split,i_forward,i_backward,unchecked,team)) return true;

    // 2) Cells before, at and after
    int first = g_iSplitCount;
    for (int c = 0; c < 2; c++)
    {
        if (closest[c]<0) continue;
        for (int v = closest[c]-1; v <= closest[c]+1; v++)
        {
            if (v>=0 && v<length) split_add(pos,v,v,0.0);
        }
    }
    if (split_try(first,pos,navArea,max_distance,pos_split,i_forward,i_backward,unchecked,team)) return true;
    if (unchecked) g_GuideCells.GetArray(closest[0],pos_split,3,CELL_BLOCK_CENTER); // everything is too steep: nearest cell anyway
    return unchecked;
}

// Forget beams
void ResetDraw()
{
    g_iDrawClient = 0;
    g_iDrawFrames = 0;
    g_bDrawDetour = false;
    g_iNumBeams = 0;
}

// Add beam to g_BeamQueue. Nothing reaches the client until SendBeams. Skip if distance squared is below min_dist_sq.
// Return number of queued beams.
int QueueBeam(float pos_start[3], float pos_end[3], bool backward = false, float min_dist_sq = -1.0)
{
    if (g_iNumBeams>=MAX_BEAMS || g_iNumBeams>=g_hCvarMax.IntValue) return 0;
    if (min_dist_sq>0.0 && GetVectorDistance(pos_start,pos_end,true)<min_dist_sq) return 0;
    g_BeamQueue[g_iNumBeams].start = pos_start;
    g_BeamQueue[g_iNumBeams].end = pos_end;
    g_BeamQueue[g_iNumBeams].backward = backward;
    g_iNumBeams += 1;
    return 1;
}

// Queue beam from pos to known cell index. Knows when to queue vertical stripes for "Guide Start" and "Guide End". Updates vOut with i_end vector position.
int QueueBeamToCell(int client, float pos_start[3], int i_end, bool backward = false, float min_dist_sq = -1.0, float vOut[3] = {0.0,0.0,0.0})
{
    int i = 0;
    static Cell cell;
    g_GuideCells.GetArray(i_end,cell,sizeof(Cell));
    i += QueueBeam(pos_start,cell.center,backward,min_dist_sq);
    vOut = cell.center;
    i += QueueEnd(client,i_end);
    return i;
}

// Queue guide ends as vertical strips.
int QueueEnd(int client, int i)
{
    if (i!=0 && i!=(g_GuideCells.Length-1)) return 0;
    if (i==0)
    {
        if (g_bStartPoleDrawn || !g_Requests[client].backward) return 0;
        g_bStartPoleDrawn = true;
    }
    else
    {
        if (g_bEndPoleDrawn) return 0;
        g_bEndPoleDrawn = true;
    }
    static Cell cell;
    g_GuideCells.GetArray(i,cell,sizeof(Cell));
    static float pos_bot[3], pos_top[3];
    pos_bot = cell.center; pos_bot[2] -= LIFT_GROUND;
    pos_top = cell.center; pos_top[2] += LIFT_GROUND;
    return QueueBeam(pos_bot,pos_top,i==0);
}

// Send every queued beam to client. Returns number of beams sent.
int SendBeams(int client, float duration)
{
    g_fDelayBackward = 0.0;
    g_fDelayForward = 0.0;
    g_iBeamsForward = 0;
    g_iBeamsBackward = 0;
    int sent = 0;
    for (int i = 0; i < g_iNumBeams; i++)
    {
        sent += DrawBeam(client,g_BeamQueue[i].start,g_BeamQueue[i].end,duration,g_BeamQueue[i].backward);
    }
    return sent;
}

stock float GetTravelTime(const float distance, const float speed = BEAM_SPEED)
{
    float dt = distance/speed;
    float max = GetTickInterval();
    if (dt>max) return max; // for large distances, make it less choppy
    return dt;
}

// Send beam with given color to client from pos_start to pos_end for duration, right now. Normally called by SendBeams.
// Return number of drawn beams.
int DrawBeam(int client, float pos_start[3], float pos_end[3], float duration = 5.0, bool backward = false)
{
    if (g_iLaser<=0) return 0;
    if (duration<0.1) duration = 0.1;
    bool use_delay = g_Requests[client].CustomKeys[4]=='d';
    float travel_time = use_delay ? GetTravelTime(GetVectorDistance(pos_start,pos_end)) : 0.0;
    if (backward)
    {
        if (use_delay)
        {
            if (g_iBeamsBackward<=0) g_fDelayBackward = g_fDelayForward; // detour_join -> red beams cannot start drawing earlier than green
            else                     g_fDelayBackward += travel_time;
        }
        g_iBeamsBackward += 1;
    }
    else
    {
        if (use_delay) g_fDelayForward += travel_time;
        if (g_iBeamsForward==0)
        {
            g_RequestFirstPos = pos_end;
            if (g_Requests[client].CustomKeys[5]=='s' && g_bSound) ApplyBeamSound(client,0.0,pos_start,duration);
        }
        g_iBeamsForward += 1;
    }
    ApplyBeam(client,pos_start,pos_end,duration,backward,backward ? g_fDelayBackward : g_fDelayForward);
    return 1;
}

stock int GetStyleModelIndex(int i)
{
    if (i<=0 || i>=(g_iNumCustomStyles+3)) return g_iLaser;
    int laser;
    switch (i)
    {
        case 1:  laser = g_iLaserWhite;
        case 2:  laser = g_iLaserCustom;
        default: laser = g_CustomStyles[i-3].modelIndex;
    }
    if (laser<=0) return g_iLaser;
    return laser;
}

stock void GetStyleName(int i, char name[64])
{
    if (i<=0 || i>=(g_iNumCustomStyles+3))
    {
        name = "Normal";
        return;
    }
    switch (i)
    {
        case 1:  name = "Wallhack";
        case 2:  name = "Custom";
        default: name = g_CustomStyles[i-3].name;
    }
}

stock void ApplyBeam(int client, float pos_start[3], float pos_end[3], float duration, bool backward, float delay, float microDelay = 0.0)
{
    if (delay<=0.0)
    {
        if (g_Requests[client].CustomKeys[5]=='s' && g_bSound)
        {
            static float pos_sound[3];
            AddVectors(pos_start,pos_end,pos_sound);
            ScaleVector(pos_sound,0.5);
            ApplyBeamSound(client,0.0,pos_sound,duration);
        }

        int laser = GetStyleModelIndex(g_TempPrefs[client].Style);

        float amp = 0.0;
        if (g_Requests[client].CustomKeys[1]=='s') amp = GetRandomFloatV2(0.95,1.05);

        float start_width = 1.5;
        switch (g_Requests[client].CustomKeys[2])
        {
            case 'l': start_width *= 2.0; // large
            case 's': start_width /= 2.0; // small
        }

        float end_width = start_width*1.05;
        if (g_Requests[client].CustomKeys[3]=='a')
        {
            start_width /= 1.25;
            end_width = 1.5*start_width;
        }

        TE_SetupBeamPoints(pos_start,pos_end,laser,0,0,0,duration,start_width,end_width,10,amp,backward ? color_backward : color_forward,0);
        TE_SendToClient(client,microDelay);
    }
    else
    {
        DataPack pack;
        CreateDataTimer(delay,ApplyBeamTimer,pack,TIMER_FLAG_NO_MAPCHANGE);
        pack.WriteCell(EntIndexToEntRef(client));
        pack.WriteFloatArray(pos_start,3);
        pack.WriteFloatArray(pos_end,3);
        pack.WriteFloat(duration);
        pack.WriteCell(backward);
        pack.WriteFloat(GetGameTime()+delay); // precise GameTime beam should draw
    }
}

Action ApplyBeamTimer(Handle timer, DataPack pack)
{
    if (!PTG_Allowed()) return Plugin_Stop;
    pack.Reset();
    int client = EntRefToEntIndex(pack.ReadCell());
    if (!IsValidClient(client) || IsFakeClient(client)) return Plugin_Stop;
    static float pos_start[3], pos_end[3];
    pack.ReadFloatArray(pos_start,3);
    pack.ReadFloatArray(pos_end,3);
    float duration = pack.ReadFloat();
    bool backward = pack.ReadCell();
    float microDelay = pack.ReadFloat() - GetGameTime(); // how much we are off precise time
    if (microDelay<0.0) microDelay = 0.0;
    ApplyBeam(client,pos_start,pos_end,duration,backward,0.0,microDelay);
    return Plugin_Stop;
}

// Apply ON sound after delay for duration, and OFF sound after delay+duration.
stock void ApplyBeamSound(const int client, const float delay, float pos[3], float duration = -1.0, bool on = true)
{
    if (!g_bSound) return; // sound failed to precache
    if (delay<=0.0)
    {
        EmitSoundToClient(client,on ? SOUND_BEAM_ON : SOUND_BEAM_OFF,SOUND_FROM_WORLD,_,_,_,_,GetRandomIntV2(80,120),_,pos); // turn ON
        if (duration > 0.0) ApplyBeamSound(client,duration,pos,-1.0,false); // turn OFF
    }
    else
    {
        DataPack pack;
        CreateDataTimer(delay,ApplySoundTimer,pack,TIMER_FLAG_NO_MAPCHANGE);
        pack.WriteCell(EntIndexToEntRef(client));
        pack.WriteFloatArray(pos,3);
        pack.WriteFloat(duration);
        pack.WriteCell(on);
    }
} 

Action ApplySoundTimer(Handle timer, DataPack pack)
{
    if (!PTG_Allowed()) return Plugin_Stop;
    pack.Reset();
    int client = EntRefToEntIndex(pack.ReadCell());
    if (!IsValidClient(client) || IsFakeClient(client)) return Plugin_Stop;
    static float pos[3];
    pack.ReadFloatArray(pos,3);
    float duration = pack.ReadFloat();
    bool on = pack.ReadCell();
    ApplyBeamSound(client,0.0,pos,duration,on);
    return Plugin_Stop;
}

// Queue the rest of client's path: a direct join beam if there was no detour, then guide cells forward (and backward) up to the beam limit.
void DrawQueueEnd(int client, bool detoured)
{
    int max = g_hCvarMax.IntValue;
    if (max>MAX_BEAMS) max = MAX_BEAMS;
    bool backward = g_Requests[client].backward;

    if (g_Requests[client].join_client && !detoured) // No walkable join and no detour: connect client straight to the nearest point of the guide anyway
    {
        static float pos_split[3];
        int i_dist, i_flow;
        closest_cells(g_vDrawPos,g_fRequestFlow,i_dist,i_flow); // i_flow is -1 if the client's flow is invalid
        if (g_fRequestFlow>0.0 && i_flow>=0) // the cell nearest by flow
        {
            g_iForward = i_flow; g_iBackward = i_flow;
            g_GuideCells.GetArray(i_flow,pos_split,3,CELL_BLOCK_CENTER);
        }
        else try_guide_cellsplit(g_vDrawPos,g_fRequestFlow,pos_split,g_iForward,g_iBackward,_,_,true); // no flow or no navmesh: nearest point by vector distance
        QueueBeam(g_vDrawPos,pos_split,_,256.0);
        QueueBeamToCell(client,pos_split,g_iForward,_,1.0);
        if (backward) QueueBeamToCell(client,pos_split,g_iBackward,true,1.0);
    }

    if (g_iNumBeams>=max) return; // detour_join may have hit beam limit

    static float pos_forward[3], pos_backward[3];
    g_GuideCells.GetArray(g_iForward,pos_forward,3,CELL_BLOCK_CENTER);
    g_GuideCells.GetArray(g_iBackward,pos_backward,3,CELL_BLOCK_CENTER);
    QueueEnd(client,g_iForward);
    if (backward) QueueEnd(client,g_iBackward);
    bool end = false;
    while (!end && g_iNumBeams<max)
    {
        end = true;
        if ((g_iForward+1)<g_GuideCells.Length)
        {
            g_iForward += 1;
            QueueBeamToCell(client,pos_forward,g_iForward,_,5.0,pos_forward);
            end = false;
            if (g_iNumBeams>=max) break;
        }
        if (backward && g_iBackward>0)
        {
            g_iBackward -= 1;
            QueueBeamToCell(client,pos_backward,g_iBackward,true,5.0,pos_backward);
            end = false;
        }
    }
}

// Perform pre calculations
void OnFramePrep()
{
    static float pos[3];
    float flow;
    static Cell cell, cell_before;
    Address navArea;
    bool budget_spent = false; // same variable for all stages
    
    #if DEBUG>3
    LogMessage("OnFramePrep %d %d", g_iPrepStage, g_iPrepFrames);
    #endif
    
    switch (g_iPrepStage)
    {
        case STAGE_PREP:
        {

            g_fMaxFlow = L4D2Direct_GetMapMaxFlowDistance();
            if (g_fMaxFlow<=0.0)
            {
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                LogMessage("WARNING: L4D2Direct_GetMapMaxFlowDistance returned <=0.0");
                return;
            }

            delete allAreas;
            allAreas = new ArrayList();
            L4D_GetAllNavAreas(allAreas);
            if (allAreas.Length<=1)
            {
                delete allAreas;
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                LogMessage("WARNING: L4D_GetAllNavAreas returned no areas");
                return;
            }

            #if DEBUG
                LogMessage("%d NavAreas", allAreas.Length);
            #endif

            g_fFlowRescueVehicle = -99999.0;
            g_bFoundRescueVehicle = false;
            g_bBlockedRescueVehicle = true;

            delete all_cells;
            all_cells = new ArrayList(sizeof(Cell)); // Collect nav areas in survivor path
            
            delete g_GuideCells;
            g_GuideCells = new ArrayList(sizeof(Cell));

            delete RescueVehicleCells;
            RescueVehicleCells = new ArrayList(sizeof(Cell));

            g_bMissingStart = true; // do we have a confirmed start area navmesh in g_GuideCells?
            g_bMissingCheckpoint = true; // do we have a confirmed end area navmesh in g_GuideCells?
            
            g_bFoundStart = false;
            g_bFoundCheckpoint = false;
            
            g_fFlowStart = g_fMaxFlow;
            g_fFlowCheckpoint = 0.0;

            finale_stitched = false;
            finale_backwards = false;

            g_iLoop = 0;
            g_iErased = 0;
            g_iNavBlocked = 0;
            g_iTotalCollected = 0;
            g_iTighten = 0;
            g_bFrameFirst = false;

            MapHasStaticWater();
            MapHasDynamicWater();
            cell.fixed = false;

        }
        case STAGE_COLLECT:
        {
            if (allAreas==null || all_cells==null)
            {
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                return;
            }
            while (g_iLoop<allAreas.Length)
            {
                if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                g_bFrameFirst = false;
                navArea = allAreas.Get(g_iLoop);
                g_iLoop += 1;
                if (!navArea || navArea==Address_Null) continue;
                int navSpawnAttrs = L4D_GetNavArea_SpawnAttributes(navArea);
                if (!(navSpawnAttrs & (NAV_SPAWN_ESCAPE_ROUTE|NAV_SPAWN_RESCUE_VEHICLE|NAV_SPAWN_PLAYER_START|NAV_SPAWN_CHECKPOINT))) continue;
                flow = L4D2Direct_GetTerrorNavAreaFlow(navArea);
                bool rescue = (navSpawnAttrs & NAV_SPAWN_RESCUE_VEHICLE) > 0;
                bool blocked = blocked_available && L4D_NavArea_IsBlocked(navArea,TEAM_SURVIVOR,true);

                if (rescue && (g_bBlockedRescueVehicle || !blocked)) // Rescue navareas might be blocked until rescue vehicle arrives.
                {
                    if (flow>g_fFlowRescueVehicle || (g_bBlockedRescueVehicle && !blocked && flow>=0.0))
                    {
                        g_bFoundRescueVehicle = true;
                        g_bBlockedRescueVehicle = blocked;
                        g_fFlowRescueVehicle = flow;
                        g_aNavRescueVehicle = navArea;
                    }
                }

                if (blocked)
                {
                    g_iNavBlocked += 1;
                    continue;
                }

                bool checkpoint = navSpawnAttrs & NAV_SPAWN_PLAYER_START || navSpawnAttrs & NAV_SPAWN_CHECKPOINT;

                if (flow > (-9000.0) && navSpawnAttrs & NAV_SPAWN_ESCAPE_ROUTE)
                {
                    L4D_GetNavAreaCenter(navArea,pos);
                    LiftFromGround(pos);
                    cell.navArea = navArea;
                    cell.center = pos;
                    cell.flow = flow;
                    all_cells.PushArray(cell);
                    if (g_bMissingStart && checkpoint && flow<=(g_fMaxFlow*0.1)) g_bMissingStart = false;
                    if (g_bMissingCheckpoint && (checkpoint || rescue) && flow>=(g_fMaxFlow*0.25)) g_bMissingCheckpoint = false;
                    //#if DEBUG>2
                    //    LogMessage("%d %f %f", g_iLoop, flow);
                    //#endif
                }
                
                if ( checkpoint && flow > (-9000.0) )
                {
                    if (flow<g_fFlowStart) // Find smallest flow starting position
                    {
                        g_bFoundStart = true;
                        g_aNavStart = navArea;
                        g_fFlowStart = flow;
                    }
                    if (flow>g_fFlowCheckpoint) // Find biggest flow ending position
                    {
                        g_bFoundCheckpoint = true;
                        g_aNavCheckpoint = navArea;
                        g_fFlowCheckpoint = flow;
                    }
                }

            }
            
            if (!budget_spent) // Stage has ended, prep for next stage.
            {
                if (g_bMissingStart && g_bFoundStart)
                {
                    cell.navArea = g_aNavStart;
                    L4D_GetNavAreaCenter(g_aNavStart,pos);
                    LiftFromGround(pos);
                    cell.center = pos;
                    cell.flow = g_fFlowStart;
                    all_cells.PushArray(cell);
                }
                if (g_bMissingCheckpoint && g_bFoundCheckpoint)
                {
                    cell.navArea = g_aNavCheckpoint;
                    L4D_GetNavAreaCenter(g_aNavCheckpoint,pos);
                    LiftFromGround(pos);
                    cell.center = pos;
                    cell.flow = g_fFlowCheckpoint;
                    all_cells.PushArray(cell);
                }

                delete allAreas;

                #if DEBUG>1
                    LogMessage("Initial cell num %d", all_cells.Length);
                #endif

                if (all_cells.Length <= 1)
                {
                    delete all_cells;
                    g_iPrepStage = STAGE_NONE;
                    g_bMapFail = true;
                    beams_cooldown_reset(_,true); // drop queued requests
                    #if DEBUG
                    LogMessage("WARNING: all_cells has no cells");
                    #endif
                    return;
                }

                if (g_bFoundRescueVehicle)
                {
                    cell.navArea = g_aNavRescueVehicle;
                    cell.flow = g_fFlowRescueVehicle;
                    L4D_GetNavAreaCenter(cell.navArea,pos);
                    LiftFromGround(pos);
                    cell.center = pos;
                    g_vRescueVehicle = pos;
                    RescueVehicleCells.PushArray(cell); 
                }

            }
        }
        case STAGE_SORT:
        {
            if (all_cells==null || g_GuideCells==null)
            {
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                return;
            }
            all_cells.Sort(Sort_Ascending,Sort_Float);
            // Drop cells whose flow equals the previous one
            int keep = 1;
            float last_flow = all_cells.Get(0);
            for (int i = 1; i < all_cells.Length; i++)
            {
                float f = all_cells.Get(i);
                if (f==last_flow) continue;
                last_flow = f;
                if (i!=keep)
                {
                    all_cells.GetArray(i,cell,sizeof(Cell));
                    all_cells.SetArray(keep,cell,sizeof(Cell));
                }
                keep += 1;
            }
            all_cells.Resize(keep);
            g_iTotalCollected = all_cells.Length;
            all_cells.GetArray(0,cell,sizeof(Cell));
            cell.fixed = true;
            guide_add_cell(g_GuideCells,cell);
            g_iLoop = 1;
            g_bFrameFirst = false;
        }
        case STAGE_FIX:
        {
            if (all_cells==null)
            {
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                return;
            }
            while (all_cells.Length>1 && g_iLoop>=0 && g_iLoop<all_cells.Length)
            {
                if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                g_bFrameFirst = false;
                all_cells.GetArray(g_iLoop,cell,sizeof(Cell));
                all_cells.GetArray(g_iLoop-1,cell_before,sizeof(Cell));
                if (!cell_connected(cell_before,cell) && !twopos_traversable(cell_before.center,cell.center))
                {
                    #if DEBUG
                    LogMessage("STAGE_FIX: %d (%.1f) -> %d (%.1f) not connected", g_iLoop-1, cell_before.flow, g_iLoop, cell.flow);
                    #endif
                    explore_stitch(all_cells,g_iLoop);
                }
                g_iLoop += 1;
            }
            if (!budget_spent) g_iLoop = 1;
        }
        case STAGE_BUILD:
        {
            if (all_cells==null || g_GuideCells==null)
            {
                g_iPrepStage = STAGE_NONE;
                g_bMapFail = true;
                return;
            }
            while (g_iLoop<all_cells.Length)
            {
                if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                g_bFrameFirst = false;
                all_cells.GetArray(g_iLoop,cell,sizeof(Cell));
                cell.fixed = g_iLoop<=0 || g_iLoop>=(all_cells.Length-1);
                guide_add_cell(g_GuideCells,cell);
                g_iLoop += 1;
            }
            if (!budget_spent) // Stage has ended, prep for next stage
            {
                delete all_cells;
                if (g_GuideCells.Length <= 1)
                {
                    delete g_GuideCells;
                    g_iPrepStage = STAGE_NONE;
                    g_bMapFail = true;
                    beams_cooldown_reset(_,true); // drop queued requests
                    return;
                }
                if (g_bFoundRescueVehicle)
                {
                    float max_guide_flow = view_as<float>(g_GuideCells.Get(g_GuideCells.Length-1,CELL_BLOCK_FLOW));
                    #if DEBUG
                    LogMessage("rescue vehicle flow %f max guide flow %f", g_fFlowRescueVehicle, max_guide_flow);
                    #endif
                    finale_backwards = g_fFlowRescueVehicle<max_guide_flow;
                    if (explored_finale==null) explored_finale = new ArrayList();
                    explored_finale.Clear();
                }
                g_iLoop = 1;
            }
        }
        case STAGE_FINALE:
        {
            if (RescueVehicleCells == null || RescueVehicleCells.Length <= 0) g_bFoundRescueVehicle = false;

            if (g_bFoundRescueVehicle)
            {
                RescueVehicleCells.GetArray(RescueVehicleCells.Length-1,cell,sizeof(Cell));
                static float pos_curr[3];
                float flow_curr = cell.flow;
                pos_curr = cell.center;
                if (ConAdj==null) ConAdj = new ArrayList(sizeof(NavConnection));
                if (AdjNN==null) AdjNN = new ArrayList(); // nearest neighbor explore for dips in flow when about to climb a ladder

                Address navArea_curr = cell.navArea;
                float flow_temp, flow_best;
                static float pos_temp[3], pos_best[3];
                Address navArea_best;
                float dz, dz_best;

                // when finale is backwards, we start at some flow value and must go to max flow. 
                // -> when finale_backwards, set increasing=true

                while (navArea_curr != Address_Null)
                {
                    if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                    g_bFrameFirst = false;
                    bool found = false;
                    flow_best = flow_curr;
                    bool best_steep = false;
                    int count = GetNavConnections(navArea_curr,ConAdj,TEAM_SURVIVOR,true,true,true,CON_KEEP_ALL);
                    static NavConnection nav_connection;
                    for (int i = 0; i < count; i++)
                    {
                        ConAdj.GetArray(i,nav_connection,sizeof(NavConnection));
                        if (nav_connection.navArea == Address_Null || nav_connection.type <= CONNECTED_NOT) continue;
                        if (nav_connection.navArea == navArea_curr) continue;
                        bool rescue = (L4D_GetNavArea_SpawnAttributes(nav_connection.navArea)&NAV_SPAWN_RESCUE_VEHICLE)>0;
                        if (!rescue && blocked_available && L4D_NavArea_IsBlocked(nav_connection.navArea,TEAM_SURVIVOR,true)) continue;
                        if (explored_finale.FindValue(nav_connection.navArea)>=0) continue;
                        explored_finale.Push(nav_connection.navArea);
                        flow_temp = L4D2Direct_GetTerrorNavAreaFlow(nav_connection.navArea);
                        #if DEBUG>1
                            LogMessage("STAGE_FINALE (%d %.1f) try %d %d %.1f", navArea_curr, flow_curr, nav_connection.type, nav_connection.navArea, flow_temp);
                        #endif
                        int count2 = navArea_ladder_navAreas(nav_connection.navArea,AdjNN,TEAM_SURVIVOR); // ladder intervention. flow dips when stepping onto ladder navmeshes...
                        for (int i2 = 0; i2 < count2; i2++)
                        {
                            Address adjArea = AdjNN.Get(i2);
                            if (adjArea == Address_Null || adjArea == navArea_curr || adjArea == nav_connection.navArea) continue;
                            float new_flow = L4D2Direct_GetTerrorNavAreaFlow(adjArea);
                            if (flow_better(new_flow,flow_temp,finale_backwards))
                            {
                                #if DEBUG>1
                                LogMessage("STAGE_FINALE Ladder intervention %.1f -> %.1f", flow_temp, new_flow);
                                #endif
                                flow_temp = new_flow;
                            }
                        }
                        if (!flow_better(flow_temp,flow_curr,finale_backwards)) continue; // finale_backwards -> increasing -> from finale vehicle we go up in flow to get to radio.
                        if (!best_steep && !flow_better(flow_temp,flow_best,finale_backwards)) continue;
                        L4D_GetNavAreaCenter(nav_connection.navArea,pos_temp);
                        LiftFromGroundCheap(pos_temp,false);
                        dz = pos_curr[2] - pos_temp[2];
                        bool steep = dz>0.0 && nav_connection.type == CONNECTED_ADJACENT && nav_too_steep(nav_connection.navArea,navArea_curr);
                        if (found && steep)
                        {
                            if (!best_steep || dz>dz_best) continue; // prefer to go down than up
                        }
                        if ( flow_better(flow_temp,flow_best,finale_backwards) || (best_steep && flow_better(flow_temp,flow_curr,finale_backwards)) )
                        {
                            flow_best = flow_temp;
                            navArea_best = nav_connection.navArea;
                            pos_best = pos_temp;
                            found = true;
                            best_steep = steep;
                            dz_best = dz;
                        }
                    }

                    if (found)
                    {
                        L4D_GetNavAreaCenter(navArea_best,pos_best); LiftFromGround(pos_best,true);
                        pos_curr = pos_best;
                        navArea_curr = navArea_best;
                        flow_curr = flow_best;
                        cell.flow = flow_curr;
                        cell.navArea = navArea_curr;
                        cell.center = pos_curr;
                        cell.fixed = (!finale_backwards || use_gauntlet_logic()) && (L4D_GetNavArea_SpawnAttributes(navArea_curr)&NAV_SPAWN_ESCAPE_ROUTE)>0;
                        guide_add_cell(RescueVehicleCells,cell);
                    }
                    else break;
                }
                if (!budget_spent)
                {
                    explored_finale.Clear();
                    #if DEBUG
                    LogMessage("Rescue vehicle cells %d", RescueVehicleCells.Length);
                    #endif
                }
            }
            g_iLoop = 0; // STAGE_STITCH searches RescueVehicleCells from the vehicle
        }
        case STAGE_STITCH:
        {
            if (should_stitch_finale() && !stitch_finale()) budget_spent = true; // out of budget: resume at g_iLoop next frame
            if (!budget_spent) g_iLoop = 1;
        }
        case STAGE_TIGHTEN:
        {
            if (g_GuideCells!=null && g_GuideCells.Length>2)
            {
                Cell cell_after;
                while (g_iLoop<(g_GuideCells.Length-1))
                {
                    if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                    g_bFrameFirst = false;
                    
                    g_GuideCells.GetArray(g_iLoop,cell,sizeof(Cell));
                    if (cell.fixed)
                    {
                        g_iLoop += 1;
                        continue;
                    }
                    
                    g_GuideCells.GetArray(g_iLoop+1,cell_after,sizeof(Cell));
                    g_GuideCells.GetArray(g_iLoop-1,cell_before,sizeof(Cell));

                    if (GetVectorDistance(cell_before.center,cell.center,true)<=1024.0 && twopos_traversable(cell_before.center,cell_after.center,_,_,false))
                    {
                        g_GuideCells.Erase(g_iLoop);
                        g_iErased += 1;
                        if (g_iLoop>1) g_iLoop -= 1;
                        continue;
                    }

                    // Erase cells with guaranteed mutual LOS
                    if ( twopos_traversable(cell_before.center,cell_after.center) && midpoint_valid_ground(cell_before.center,cell_after.center) &&
                         triple_valid_ground(cell_before.center,cell.center) && midpoint_valid_ground(cell.center,cell_after.center) &&
                         valid_ground(cell_after.center) && 
                         twopos_traversable(cell_before.center,cell.center,_,_,false) && twopos_traversable(cell.center,cell_after.center,_,_,false) )
                    {
                        g_GuideCells.Erase(g_iLoop);
                        g_iErased += 1;
                        if (g_iLoop>1) g_iLoop -= 1;
                        continue;
                    }

                    // Move cell to corner between cell_before and cell_after, if we gain LOS with cell_after2
                    bool success;
                    while (!success)
                    {
                        if (!elevator_available) break;
                        if ((g_iLoop+1)>=(g_GuideCells.Length-1)) break; // last cell wont budge anyway
                        float s = segment_fraction(cell_before.center,cell.center,cell_after.center);
                        if (s==1.0) break;
                        Cell cell_after2;
                        g_GuideCells.GetArray(g_iLoop+2,cell_after2,sizeof(Cell));
                        if (s>1.0 && twopos_traversable(cell.center,cell_after2.center)) break; // already have LOS, don't increase total length
                        pos[0] = cell_before.center[0] + (cell.center[0]-cell_before.center[0])*s;
                        pos[1] = cell_before.center[1] + (cell.center[1]-cell_before.center[1])*s;
                        pos[2] = cell_before.center[2] + (cell.center[2]-cell_before.center[2])*s;
                        if (GetVectorDistance(pos,cell_before.center,true)<1.0) break;
                        if (GetVectorDistance(pos,cell.center,true)<1.0) break;
                        if (GetVectorDistance(pos,cell_after.center,true)<1.0) break;
                        Address navArea_shift = cell.navArea;
                        if (navArea_shift==Address_Null || !project_navmesh_xy(navArea_shift,pos))
                        {
                            navArea_shift = cell_after.navArea;
                            if (navArea_shift==Address_Null || !project_navmesh_xy(navArea_shift,pos))
                            {
                                navArea_shift = L4D_GetNearestNavArea(pos,NAV_RANGE,true,false,false,TEAM_SURVIVOR);
                                if (navArea_shift==Address_Null || !project_navmesh_xy(navArea_shift,pos)) break;
                            }
                        }
                        LiftFromGround(pos);
                        if (GetVectorDistance(pos,cell.center,true)<1.0) break;
                        if (!twopos_traversable(cell_before.center,pos,_,_,false)) break;
                        if (!twopos_traversable(pos,cell_after.center,_,_,false)) break;
                        if (!triple_valid_ground(cell_before.center,pos)) break;
                        if (!valid_ground(cell_after.center) || !midpoint_valid_ground(pos,cell_after.center)) break;
                        if (cell_after.fixed) break;
                        if (!twopos_traversable(pos,cell_after2.center) || !triple_valid_ground(pos,cell_after2.center)) break;
                        if (jump_too_steep(pos[2],cell_after2.center[2]) && (cell_after2.navArea==Address_Null || nav_too_steep(navArea_shift,cell_after2.navArea))) break;
                        cell.center = pos;
                        cell.navArea = navArea_shift;
                        cell.flow = L4D2Direct_GetTerrorNavAreaFlow(navArea_shift);
                        g_GuideCells.SetArray(g_iLoop,cell,sizeof(Cell));
                        g_GuideCells.Erase(g_iLoop+1);
                        g_iErased += 1;
                        success = true;
                        break;
                    }
                    if (success)
                    {
                        g_iTighten += 1;
                        continue;
                    }
                    
                    // Tighten cell_before -> cell -> cell_after
                    if (twopos_traversable(cell_before.center,cell.center) && twopos_traversable(cell.center,cell_after.center) &&
                        triple_valid_ground(cell_before.center,cell.center) && midpoint_valid_ground(cell.center,cell_after.center) &&
                        valid_ground(cell_after.center)
                       )
                    {
                        // Move along both links, see which one reduces total vector length the most
                        float pos_back[3];
                        bool fwd = cell_slide(cell_before.center,cell.center,cell_after.center,pos);
                        bool back = cell_slide(cell_after.center,cell.center,cell_before.center,pos_back);
                        if (back && (!fwd || GetVectorDistance(cell_before.center,pos_back)+GetVectorDistance(pos_back,cell_after.center) <
                                             GetVectorDistance(cell_before.center,pos)+GetVectorDistance(pos,cell_after.center)))
                        {
                            pos = pos_back;
                            fwd = false;
                        }
                        else back = false;
                        if (fwd || back)
                        {
                            // Slide along the other link for another length reduction
                            if (fwd) cell_slide(cell_after.center,pos,cell_before.center,pos_back);
                            else     cell_slide(cell_before.center,pos,cell_after.center,pos_back);
                            cell.center = pos_back;
                            g_GuideCells.SetArray(g_iLoop,cell,sizeof(Cell));
                            g_iTighten += 1;
                        }
                    }

                    #if DEBUG>2
                        LogMessage("%d %f", g_iLoop, cell.flow);
                    #endif
                    g_iLoop += 1;
                }
            }
        }
        default:
        {
            
        }
    }
    
    if (!budget_spent)
    {
        g_iPrepStage += 1;
        if (g_iPrepStage==STAGE_FIX &&     !g_hCvarFix.BoolValue)     g_iPrepStage += 1;
        if (g_iPrepStage==STAGE_TIGHTEN && !g_hCvarTighten.BoolValue) g_iPrepStage += 1;
    }

    if (PrepBusy())
    {
        if (budget_spent || frame_budget_exceeded()) g_fPrepTotalTime += frame_spent();
        else                                         OnFramePrep();
        return;
    }

    if (!g_GuideCells || g_GuideCells.Length<=0)
    {
        Guide_Cleanup();
        g_bMapFail = true;
        return;
    }

    if (finale && !finale_stitched && should_stitch_finale())
    {
        Guide_Cleanup();
        PrepBegin();
        return;
    }

    guide_ready = true;
    beams_cooldown_reset(); // reset cooldowns but not requests to draw
    delete allAreas;
    delete all_cells;
    g_fPrepTotalTime += frame_spent();
    LogMessage("%d cells (%d initial %d erased %d tighten %d blocked) (%f ms %d frames) (water %d %d)",
    g_GuideCells.Length, g_iTotalCollected, g_iErased, g_iTighten, g_iNavBlocked, g_fPrepTotalTime*1000.0, g_iPrepFrames, g_bStaticWater, g_bDynamicWater);
    if (finale && finale_stitched && finale_rescue && g_hCvarFinaleAuto.BoolValue) Guide_All_Clients();
}

// Check if escape vehicle should be connected to RequestGuide
bool should_stitch_finale()
{
    if (!PTG_Allowed() || !g_bFoundRescueVehicle) return false;
    switch (g_hCvarFinale.IntValue)
    {
        case FINALE_ALWAYS: return true;
        case FINALE_STARTED: return finale;
        case FINALE_RESCUE: return finale && finale_rescue;
        default: return false; // FINALE_NEVER
    }
}

// Check if two cells are nearly identical. max_distance sets how far apart they can be.
stock bool cells_almost_identical(Cell cell1, Cell cell2, float max_distance = 250.0)
{
    if (cell1.navArea != Address_Null && cell1.navArea == cell2.navArea) return true;
    return GetVectorDistance(cell1.center,cell2.center)<=max_distance && twopos_traversable(cell1.center,cell2.center);
}

// Join RescueVehicleCells to the guide. Returns false when the frame budget runs out: call again next frame, the search resumes at g_iLoop.
bool stitch_finale()
{
    if (!enable || finale_stitched) return true;
    if (g_GuideCells==null || g_GuideCells.Length<=0 || RescueVehicleCells==null || RescueVehicleCells.Length<=0) return true;
    static Cell cell, cell2;
    g_GuideCells.GetArray(g_GuideCells.Length-1,cell2,sizeof(Cell));

    #if DEBUG
    static int erased;
    if (g_iLoop<=0) erased = 0;
    #endif

    bool cut_applied = false;
    bool stitch = !finale_backwards || use_gauntlet_logic(); // otherwise the guide keeps only the radio cell, nothing to cut
    static float pos_split[3];
    int i_cut, i_fwd;
    while (g_iLoop>=0 && g_iLoop<RescueVehicleCells.Length)
    {
        if (!g_bFrameFirst && frame_budget_exceeded()) return false; // resume here next frame
        g_bFrameFirst = false;
        RescueVehicleCells.GetArray(g_iLoop,cell,sizeof(Cell));
        if ( g_iLoop==0 && cells_almost_identical(cell,cell2) )
        {
            g_GuideCells.PushArray(cell,sizeof(Cell));
            finale_backwards = false;
            finale_stitched = true;
            #if DEBUG
            LogMessage("Rescue zone is close to last guide cell. Added 1 cell.");
            #endif
            return true;
        }
        // First rescue cell on the escape route or on a guide navmesh that sees the guide: join there
        if ( stitch && cell.navArea!=Address_Null && try_guide_cellsplit(cell.center,cell.flow,pos_split,i_fwd,i_cut,cell.navArea,CELLSPLIT_RANGE) )
        {
            if (i_cut==g_GuideCells.Length-1) g_GuideCells.Set(i_cut,false,CELL_BLOCK_FIXED); // old guide end is no longer an end
            g_GuideCells.Resize(i_cut+1); // keep the guide up to the split
            if (i_fwd!=i_cut) // split lies between two cells: add a cell there
            {
                g_GuideCells.GetArray(i_cut,cell2,sizeof(Cell));
                cell2.center = pos_split;
                cell2.fixed = false;
                g_GuideCells.PushArray(cell2,sizeof(Cell));
            }
            RescueVehicleCells.Resize(g_iLoop+1); // keep the rescue path from the vehicle up to this cell
            #if DEBUG
            LogMessage("Finale stitch: guide cell %d (split %d), rescue cell %d", i_cut, i_fwd!=i_cut, g_iLoop);
            #endif
            cut_applied = true;
            break;
        }
        g_iLoop += 1;
    }

    if (!finale_backwards) // simplest case. extend guide cells to escape vehicle
    {
        if (!cut_applied) g_GuideCells.Set(g_GuideCells.Length-1,false,CELL_BLOCK_FIXED);
        #if DEBUG
        LogMessage("Finale increasing in flow, erased %d cells, added %d cells", erased, RescueVehicleCells.Length);
        #endif
    }
    else
    {
        if (use_gauntlet_logic())
        {
            if (!cut_applied)
            {
                // Erase g_GuideCells after rescue flow
                g_iLoop = g_GuideCells.Length-1;
                while (g_GuideCells.Length>0 && g_iLoop>=0 && g_iLoop<g_GuideCells.Length)
                {
                    if (view_as<float>(g_GuideCells.Get(g_iLoop,CELL_BLOCK_FLOW))>=g_fFlowRescueVehicle)
                    {
                        g_GuideCells.Erase(g_iLoop);
                        #if DEBUG
                        erased += 1;
                        #endif
                    }
                    g_iLoop -= 1;
                }
                #if DEBUG
                LogMessage("Gauntlet flow backwards, erased %d cells, added %d cells", erased, RescueVehicleCells.Length);
                #endif
            }
        }
        else
        {
            // Connect radio to rescue vehicle. Delete everything else.
            #if DEBUG
            LogMessage("Finale flow backwards, guide from radio only. %d cells", RescueVehicleCells.Length);
            #endif
            g_GuideCells.GetArray(g_GuideCells.Length-1,cell,sizeof(Cell));
            g_GuideCells.Clear();
            g_GuideCells.PushArray(cell,sizeof(Cell));
        }
    }
    // Merge g_GuideCells with rescue vehicle cells
    // in RescueVehicleCells, the first cell is the rescue position (the very last point).
    g_iLoop = RescueVehicleCells.Length-1;
    while (g_iLoop>=0 && g_iLoop<RescueVehicleCells.Length)
    {
        RescueVehicleCells.GetArray(g_iLoop,cell,sizeof(Cell));
        g_GuideCells.PushArray(cell,sizeof(Cell));
        g_iLoop -= 1;
    }
    finale_stitched = true;
    return true;
}

// i_start is where the disconnected navmesh is. i_start-1 should be a good navarea.
stock bool explore_stitch(ArrayList cells, int &i_start, int max_steps = 50)
{
    if (i_start<=1 || i_start>=cells.Length) return false;
    static Cell cell, cell2;

    int stitch_gap = STITCH_GAP_OK;

    // Determine i_min>=i_start, where i_min is the furthest away cell index where disconnection was detected
    int i_min = i_start;
    int num_good = 0;
    int i = i_start+1;
    cells.GetArray(i_start,cell,sizeof(Cell)); // i_start-1 is the cell already explored. i_start does not have LOS.
    while (num_good<=stitch_gap && i<(cells.Length))
    {
        cells.GetArray(i,cell2,sizeof(Cell));
        if ( !cell_connected(cell,cell2) || !twopos_traversable(cell.center,cell2.center) )
        {
            num_good = 0;
            i_min = i-1;
        }
        else num_good += 1;
        cell = cell2;
        i += 1;
    }
    
    #if DEBUG
    LogMessage("explore_stitch i_start %d i_min %d", i_start, i_min);
    #endif

    int num_delete;

    if (i_min>i_start) // Delete chain of bad navmeshes
    {
        num_delete = i_min-i_start+1;
        #if DEBUG
        LogMessage("explore_stitch deleted %d cells", num_delete);
        #endif
        while (num_delete>0 && i_start<(cells.Length-1))
        {
            cells.Erase(i_start);
            num_delete -= 1;
        }
    }
    else if (i_start>0 && i_start<(cells.Length-1)) // is i_start+1 connected to i_start-1?
    {
        cells.GetArray(i_start-1,cell,sizeof(Cell));
        cells.GetArray(i_start+1,cell2,sizeof(Cell));
        if (cell_connected(cell,cell2) && (twopos_traversable(cell.center,cell2.center) || LOS_rescue_cheap(cell.center,cell2.center,_) ))
        {
            cells.Erase(i_start);
            #if DEBUG
            LogMessage("explore_stitch %d deleted", i_start);
            #endif
            return true;
        }
    }

    if (cells.Length<=1) return false;

    if (cells_explore==null) cells_explore = new ArrayList(sizeof(Cell));
    else cells_explore.Clear();
    
    if (ConAdj==null) ConAdj = new ArrayList(sizeof(NavConnection));
    if (AdjNN==null) AdjNN = new ArrayList(); // nearest neighbor explore for dips in flow when about to climb a ladder
    
    ResetExplored();

    cells.GetArray(i_start-1,cell,sizeof(Cell));
    static float pos_curr[3], pos_temp[3], pos_best[3];
    pos_curr = cell.center;
    float flow_curr = cell.flow;
    bool success = false; // success when we hit a forward navArea in cells
    Address navArea_curr = cell.navArea;
    Address navArea_best = navArea_curr;
    pos_best = pos_curr;
    float flow_temp, dz, dz_best;

    int steps = 0;
    int i_end = -1;
    while (steps<max_steps)
    {
        bool found = false;
        bool best_steep = false;
        float flow_best = flow_curr;
        int count = GetNavConnections(navArea_curr,ConAdj,TEAM_SURVIVOR,true,true,true,CON_KEEP_FORWARD);
        static NavConnection nav_connection;
        for (i = 0; i < count; i++)
        {
            ConAdj.GetArray(i,nav_connection,sizeof(NavConnection));
            if (nav_connection.navArea == Address_Null || nav_connection.type <= CONNECTED_NOT) continue;
            if (nav_connection.navArea == navArea_curr) continue;
            if (IsExplored(nav_connection.navArea)) continue;
            if (blocked_available && L4D_NavArea_IsBlocked(nav_connection.navArea,TEAM_SURVIVOR,true)) continue;
            flow_temp = L4D2Direct_GetTerrorNavAreaFlow(nav_connection.navArea);
            int count2 = navArea_ladder_navAreas(nav_connection.navArea,AdjNN,TEAM_SURVIVOR); // ladder intervention. flow dips when stepping onto ladder navmeshes...
            for (int i2 = 0; i2 < count2; i2++)
            {
                Address adjArea = AdjNN.Get(i2);
                if (adjArea == Address_Null || adjArea == navArea_curr || adjArea == nav_connection.navArea) continue;
                float new_flow = L4D2Direct_GetTerrorNavAreaFlow(adjArea);
                if (new_flow>flow_temp)
                {
                    #if DEBUG>1
                    LogMessage("Ladder intervention %.1f -> %.1f", flow_temp, new_flow);
                    #endif
                    flow_temp = new_flow;
                }
            }
            if (flow_temp<flow_curr) continue;
            L4D_GetNavAreaCenter(nav_connection.navArea,pos_temp);
            LiftFromGroundCheap(pos_temp,false);
            dz = pos_temp[2] - pos_curr[2];
            bool steep = nav_connection.type == CONNECTED_ADJACENT && nav_too_steep(navArea_curr,nav_connection.navArea);
            if (found && steep)
            {
                if (!best_steep || dz>dz_best) continue; // prefer to go down than up
            }
            else if (!steep)
            {
                i_end = cells.FindValue(nav_connection.navArea,CELL_BLOCK_NAVAREA);
                if (i_end>=i_start) success = true;
            }
            if ( success || flow_temp>=flow_best || (best_steep && flow_temp>=flow_curr) )
            {
                flow_best = flow_temp;
                navArea_best = nav_connection.navArea;
                pos_best = pos_temp;
                found = true;
                best_steep = steep;
                dz_best = dz;
                if (success) break;
            }
        }
        if (!found) break;
        L4D_GetNavAreaCenter(navArea_best,pos_best); LiftFromGround(pos_best,true);
        cell.flow = flow_best;
        cell.navArea = navArea_best;
        cell.center = pos_best;
        pos_curr = cell.center;
        navArea_curr = cell.navArea;
        flow_curr = cell.flow;
        #if DEBUG>1
        LogMessage("explore_stitch %d found %f", i_start, flow_best);
        #endif
        cells_explore.PushArray(cell,sizeof(Cell));
        if (!success) i_end = cells.FindValue(navArea_curr,CELL_BLOCK_NAVAREA);
        if (i_end>=0)
        {
            success = i_end>=i_start;
            if (success) break;
        } 
        steps += 1;
    }

    #if DEBUG
    LogMessage("explore_stitch %d %d %d", i_start, success, cells_explore.Length);
    #endif

    if (success)
    {
        cells_explore.GetArray(0,cell,sizeof(Cell));
        cells.SetArray(i_start,cell,sizeof(Cell));
        num_delete = i_end-i_start;
        while (num_delete>0 && i_start<(cells.Length-1))
        {
            cells.Erase(i_start+1);
            num_delete -= 1;
        }
        if (cells_explore.Length>1)
        {
            for (i = cells_explore.Length-1; i >= 1; i--)
            {
                cells_explore.GetArray(i,cell,sizeof(Cell));
                if ( i_start<(cells.Length-1) )
                {
                    cells.ShiftUp(i_start+1);
                    cells.SetArray(i_start+1,cell,sizeof(Cell));
                }
                else
                {
                    cells.PushArray(cell,sizeof(Cell));
                }
            }
        }
        i_start += cells_explore.Length - 1;
    }
    cells_explore.Clear();
    return success;
}

// Add cell to cells. If there is no LOS, attempt rescue. If check_ladder, add ladder mounting points.
void guide_add_cell(ArrayList cells, Cell cell, bool check_ladder = true)
{
    //cells.PushArray(cell); return;
    if (cells.Length<1) // no shortcuts available
    {
        cells.PushArray(cell);
        return;
    }
    static Cell cell_prev, cell_prev2;
    cells.GetArray(cells.Length-1,cell_prev,sizeof(Cell)); // last cell
    bool prev2 = cells.Length>=2;
    if (prev2) cells.GetArray(cells.Length-2,cell_prev2,sizeof(Cell));

    NavConnectionType connection = cell_connected(cell_prev,cell);
    if (connection==CONNECTED_ELEVATOR)
    {
        cell.fixed = true;
        cell_prev.fixed = true;
        cells.SetArray(cells.Length-1,cell_prev,sizeof(Cell));
    }

    if (check_ladder && connection==CONNECTED_LADDER) // Add ladder attachment points
    {
        float close[3],far[3];
        if (GetLadderAttachmentPoints(cell_prev.navArea,cell.navArea,close,far))
        {
            static Cell cell_ladder;
            cell_ladder = cell_prev;
            cell_ladder.center = close;
            cell_ladder.fixed = true;
            if (!cell_prev.fixed && twopos_traversable(cell_prev.center,cell_ladder.center,_,_,false) && (!prev2 || twopos_traversable(cell_prev2.center,cell_ladder.center,_,_,false)))
            {
                cell_prev = cell_ladder;
                cells.SetArray(cells.Length-1,cell_prev,sizeof(Cell));
            }
            else
            {
                guide_add_cell(cells,cell_ladder,false);
            }
            cell_ladder = cell;
            cell_ladder.center = far;
            cell_ladder.fixed = true;
            cells.PushArray(cell_ladder);
            guide_add_cell(cells,cell,false);
            return;
        }
    }
    
    // Check if cell_prev can be shifted forward, which prevents a new cell from being added.
    if (prev2 && !cell_prev.fixed)
    {
        if (GetVectorDistance(cell.center,cell_prev.center,true)<=1000.0 && twopos_traversable(cell.center,cell_prev2.center,_,_,false))
        {
            if (triple_valid_ground(cell_prev2.center,cell.center))
            {
                cells.SetArray(cells.Length-1,cell,sizeof(Cell));
                return;
            }
        }
    }

    bool LOS = twopos_traversable(cell.center,cell_prev.center);
    float hit_pos[3];
    hit_pos = g_vTraverseHit;

    // Check if cell_prev can be shifted forward, which prevents a new cell from being added.
    if (LOS && prev2 && !cell_prev.fixed)
    {
        if (twopos_traversable(cell.center,cell_prev2.center))
        {
            if (triple_valid_ground(cell_prev2.center,cell.center))
            {
                cells.SetArray(cells.Length-1,cell,sizeof(Cell));
                return;
            }
        }
    }

    while (!LOS)
    {   
        static Cell cell_after_prev;
        
        // Try gateway navmeshes (windows, doors, etc.)
        Address mid = TryNavGateway(cell_prev.navArea,cell.navArea,cell_prev.center,cell.center,TEAM_SURVIVOR);
        if (mid!=Address_Null)
        {
            cell_after_prev = cell_prev;
            L4D_GetNavAreaCenter(mid,cell_after_prev.center);
            LiftFromGround(cell_after_prev.center);
            if (twopos_traversable(cell_prev.center,cell_after_prev.center) && twopos_traversable(cell_after_prev.center,cell.center))
            {
                cell_after_prev.navArea = mid;
                cell_after_prev.flow = L4D2Direct_GetTerrorNavAreaFlow(mid);
                cell_after_prev.fixed = false;
                cells.PushArray(cell_after_prev);
                cells.PushArray(cell);
                return;
            }
        }

        // Try nav portal method
        cell_after_prev = cell_prev;
        if (elevator_available && nav_portal(cell_prev.navArea,cell.navArea,cell_after_prev.center))
        {
            LiftFromGround(cell_after_prev.center);
            if (twopos_traversable(cell_prev.center,cell_after_prev.center) && twopos_traversable(cell_after_prev.center,cell.center))
            {
                cell_after_prev.fixed = false;
                cells.PushArray(cell_after_prev);
                cells.PushArray(cell);
                return;
            }
        }
        
        // Try opposing-navmesh-clip-method
        if (elevator_available && cell.navArea!=Address_Null && cell_prev.navArea!=Address_Null)
        {
            cell_after_prev = cell_prev;
            navmesh_clip(cell.navArea,cell_after_prev.center,false); // move into edge of new navmesh, no GetZ
            navmesh_clip(cell_prev.navArea,cell_after_prev.center); // clip back into old navmesh
            LiftFromGround(cell_after_prev.center);
            if (twopos_traversable(cell_prev.center,cell_after_prev.center) && twopos_traversable(cell_after_prev.center,cell.center))
            {
                cell_after_prev.fixed = false;
                cells.PushArray(cell_after_prev);
                cells.PushArray(cell);
                return;
            }
        }

        // Try lifting, climbing over obstacle

        cell_after_prev = cell_prev;
        if (ClimbOverObstacle(cell_prev.center,cell.center,cell_after_prev.center,false,DZ_TOO_HIGH-LIFT_GROUND,LIFT_GROUND))
        {
            cell_after_prev.fixed = false;
            cells.PushArray(cell_after_prev);
            cells.PushArray(cell);
            return;
        }

        cell_after_prev = cell;
        cell_after_prev.center = hit_pos;
        LiftFromGround(cell_after_prev.center,true,false,DZ_TOO_HIGH);
        LOS = !jump_too_steep(cell_prev.center[2],cell_after_prev.center[2]) &&
              twopos_traversable(cell.center,cell_after_prev.center) &&
              twopos_traversable(cell_after_prev.center,cell_prev.center);
        if (LOS)
        {
            cell_after_prev.fixed = false;
            cells.PushArray(cell_after_prev);
            cells.PushArray(cell);
            return;
        }
        if (cell_rescue(cells,cell_prev,cell,cell_prev2,prev2)) return;
        break;
    }
    cells.PushArray(cell);
}

static bool g_bRescueRay;     // found a hull=false candidate with LOS
static float g_vRescueRay[3]; // hull=false position

// Can we travel pos_old -> pos -> pos_new ?
bool rescue_test(float pos_old[3], float pos_new[3], float pos[3], bool ground = false)
{
    if (ground) LiftFromGroundCheap(pos,false);
    if (TR_PointOutsideWorld(pos)) return false;
    if (!g_bRescueRay)
    {
        if (!twopos_traversable(pos_new,pos,_,_,false) || !twopos_traversable(pos_old,pos,_,_,false)) return false; // hull won't fit either
        g_bRescueRay = true;
        g_vRescueRay = pos;
    }
    if (ground) { pos[2] -= LIFT_GROUND; LiftFromGround(pos); }
    return twopos_traversable(pos_new,pos) && twopos_traversable(pos_old,pos);
}

// Test pos at the height of its nearest navmesh first (slopes, stairs etc.), then pos itself.
bool rescue_try(float pos_old[3], float pos_new[3], float pos[3])
{
    Address navArea = elevator_available ? L4D_GetNearestNavArea(pos,NAV_RANGE,true,false,false,TEAM_SURVIVOR) : Address_Null;
    if (navArea!=Address_Null)
    {
        static float pos_raw[3];
        pos_raw = pos;
        navmesh_clip(navArea,pos);
        LiftFromGroundCheap(pos,false);
        if (rescue_test(pos_old,pos_new,pos)) return true;
        if (GetVectorDistance(pos_raw,pos,true)<=5.0) return false; // same place
        pos = pos_raw;
    }
    return rescue_test(pos_old,pos_new,pos);
}

// Search around base: move it by fractions of the way from old to new, then nudge it in every direction.
bool rescue_around(float pos_old[3], float pos_new[3], float base[3], float pos[3])
{
    static const float scale[][3] = { {0.0,1.0,1.0}, {0.0,0.5,1.0}, {1.0,0.0,1.0}, {0.5,0.0,1.0}, {0.25,0.25,0.25},
                                      {0.0,0.0,1.0}, {0.0,0.0,0.5}, // height only
                                      {0.5,0.5,0.0}, {0.0,1.0,0.0}, {0.0,0.5,0.0}, {1.0,0.0,0.0}, {0.5,0.0,0.0}, {0.25,0.25,0.0} }; // level with base
    static const float nudge[][3] = { {16.0,0.0,0.0}, {-16.0,0.0,0.0}, {0.0,16.0,0.0}, {0.0,-16.0,0.0}, {0.0,0.0,16.0}, {0.0,0.0,-16.0} };
    int i;
    for (i = 0; i < sizeof(scale); i++)
    {
        if (i==7 && FloatAbs(pos_new[2]-pos_old[2])<=1.0) break; // no height difference: same positions again
        pos[0] = base[0] + (pos_new[0]-pos_old[0])*scale[i][0];
        pos[1] = base[1] + (pos_new[1]-pos_old[1])*scale[i][1];
        pos[2] = base[2] + (pos_new[2]-pos_old[2])*scale[i][2];
        if (i<5 ? rescue_try(pos_old,pos_new,pos) : rescue_test(pos_old,pos_new,pos)) return true; // first row also at navmesh height
    }
    for (i = 0; i < sizeof(nudge); i++)
    {
        AddVectors(base,nudge[i],pos);
        if (i<4 ? rescue_try(pos_old,pos_new,pos) : rescue_test(pos_old,pos_new,pos)) return true; // same for sideways nudges
    }
    return false;
}

// Find a position traversable from both cells. Stops at the first one.
bool rescue_find(Cell cell_old, Cell cell_new, float pos[3], Address &navArea)
{
    static float pos_old[3], pos_new[3], mid[3];
    static ArrayList adjAreas;
    int i, dir;
    pos_old = cell_old.center;
    pos_new = cell_new.center;
    navArea = Address_Null;

    if (elevator_available)
    {
        // Each cell moved onto the other cell's navmesh
        pos = pos_old; navmesh_clip(cell_new.navArea,pos);
        if (rescue_test(pos_old,pos_new,pos,true)) return true;
        pos = pos_new; navmesh_clip(cell_old.navArea,pos);
        if (rescue_test(pos_old,pos_new,pos,true)) return true;

        // All 4 corners of both navmeshes. These are usually in very good positions for LOS.
        for (dir = 0; dir < 4; dir++)
        {
            if (cell_new.navArea!=Address_Null)
            {
                L4D_NavArea_GetCorner(cell_new.navArea,view_as<NavCornerType>(dir),pos);
                if (rescue_test(pos_old,pos_new,pos,true)) return true;
            }
            if (cell_old.navArea!=Address_Null)
            {
                L4D_NavArea_GetCorner(cell_old.navArea,view_as<NavCornerType>(dir),pos);
                if (rescue_test(pos_old,pos_new,pos,true)) return true;
            }
        }
    }

    // Where the ray from new to old is blocked
    TR_TraceRayFilter(pos_new,pos_old,MASK_PTG,RayType_EndPoint,TraceFilterStatic);
    if (TR_DidHit() && !TR_StartSolid())
    {
        TR_GetEndPosition(mid);
        pos = mid; LiftFromGround(pos);
        if (rescue_try(pos_old,pos_new,pos)) return true;
        pos = mid; pos[2] = pos_new[2];
        if (rescue_test(pos_old,pos_new,pos)) return true;
    }
    else get_midpoint(pos_old,pos_new,mid);

    // Halfway, then around old, then around the middle
    get_midpoint(pos_old,pos_new,pos);
    if (rescue_try(pos_old,pos_new,pos)) return true;
    if (rescue_around(pos_old,pos_new,pos_old,pos) || rescue_around(pos_old,pos_new,mid,pos)) return true;

    // Center and corner of every navmesh adjacent to either cell
    if (adjAreas==null) adjAreas = new ArrayList();
    adjAreas.Clear();
    for (dir = 0; dir < 4 && cell_new.navArea!=Address_Null; dir++) L4D_NavArea_GetAdjacentAreas(cell_new.navArea,dir,adjAreas);
    for (dir = 0; dir < 4 && cell_old.navArea!=Address_Null; dir++) L4D_NavArea_GetAdjacentAreas(cell_old.navArea,dir,adjAreas);
    for (i = 0; i < adjAreas.Length; i++)
    {
        navArea = adjAreas.Get(i);
        if (navArea==Address_Null || (blocked_available && L4D_NavArea_IsBlocked(navArea,TEAM_SURVIVOR,true))) continue;
        L4D_GetNavAreaCenter(navArea,pos);
        if (rescue_test(pos_old,pos_new,pos,true)) return true;
        L4D_GetNavAreaPos(navArea,pos);
        if (rescue_test(pos_old,pos_new,pos,true)) return true;
    }
    navArea = Address_Null;

    if (g_bRescueRay) return false;
    pos = pos_new; pos[2] = pos_old[2]; // above or below new, level with old
    return rescue_test(pos_old,pos_new,pos);
}

// Two cells cannot see each other. Attempt to remedy this. prev2 if cell before previous cell exists. return true on success
// If nothing is traversable, add the first position with ray LOS (hull=false) to both cells instead.
bool cell_rescue(ArrayList cells, Cell cell_old, Cell cell_new, Cell cell_prev2, bool prev2 = true)
{
    static Cell cell;
    static float pos[3], posGrounded[3];
    g_bRescueRay = false;
    if (!rescue_find(cell_old,cell_new,pos,cell.navArea))
    {
        if (!g_bRescueRay) return false;
        pos = g_vRescueRay;
        MoveAboveWater(pos);
    }
    cell.center = pos;
    cell.flow = cell_old.flow + GetVectorDistance(cell_old.center,pos);
    if (cell.flow>=cell_new.flow) cell.flow = (cell_old.flow + cell_new.flow)/2.0;

    // Ground floaty cells
    posGrounded = pos;
    posGrounded[2] -= 5000.0;
    if (!twopos_traversable(pos,posGrounded))
    {
        posGrounded[2] = g_vTraverseHit[2]; LiftFromGround(posGrounded);
        for (float step = pos[2]-posGrounded[2]; step>=2.0; step /= 2.0)
        {
            pos = cell.center; pos[2] -= step;
            if (pos[2]<posGrounded[2]) break;
            if (twopos_traversable(cell_old.center,pos,_,_,false) && twopos_traversable(pos,cell_new.center,_,_,false)) cell.center = pos;
        }
    }

    if (prev2 && !cell_old.fixed && twopos_traversable(cell.center,cell_prev2.center) && triple_valid_ground(cell_prev2.center,cell.center))
        cells.SetArray(cells.Length-1,cell,sizeof(Cell));
    else
        cells.PushArray(cell);
    cells.PushArray(cell_new);
    return true;
}

// Two vector positions do not have LOS. See if a vector position inbetween can fix it. Result stored in pos_mid. Returns true on success.
bool LOS_rescue_cheap(float pos1[3], float pos2[3], float pos_mid[3] = {0.0,0.0,0.0})
{
    bool x = FloatAbs(pos2[0]-pos1[0])>=5.0;
    bool y = FloatAbs(pos2[1]-pos1[1])>=5.0;
    bool z = FloatAbs(pos2[2]-pos1[2])>=5.0;
    if (x || y)
    {
        if (LOS_rescue_try(pos1,pos2,pos_mid,pos2,pos1,2)) return true;
        pos_mid = pos2; pos_mid[2] += 16.0;
        if (twopos_traversable(pos_mid,pos1,_,_,false)) return true;
    }
    if (x && y && LOS_rescue_try(pos1,pos2,pos_mid,pos1,pos2,0)) return true;
    if (x && z && LOS_rescue_try(pos1,pos2,pos_mid,pos2,pos1,1)) return true;
    if (x && y && LOS_rescue_try(pos1,pos2,pos_mid,pos1,pos2,1)) return true;
    if (y && z && LOS_rescue_try(pos1,pos2,pos_mid,pos2,pos1,0)) return true;
    return z && LOS_rescue_try(pos1,pos2,pos_mid,pos1,pos2,2);
}

// Fire two trace rays from both ends, see if hovering above middle recovers LOS.
bool ClimbOverObstacle(float from[3], float to[3], float out[3], bool water_dynamic = false, float max_dz = 32.0, float up = LIFT_GROUND)
{
    if (GetVectorDistance(from,to,true)<=512.0) return false;
    if (twopos_traversable(from,to,_,_,false)) return false;
    float vHit1[3];
    vHit1 = g_vTraverseHit;
    if (GetVectorDistance(vHit1,from,true)<=64.0) return false;
    if (twopos_traversable(to,from,_,_,false)) return false;
    float vHit2[3];
    vHit2 = g_vTraverseHit;
    if (GetVectorDistance(vHit2,to,true)<=64.0) return false;
    AddVectors(vHit1,vHit2,out); ScaleVector(out,0.5);
    out[2] = vHit1[2]>vHit2[2] ? vHit1[2] : vHit2[2];
    LiftFromGround(out,true,water_dynamic,max_dz,up);
    if (jump_too_steep(from[2],out[2]) || jump_too_steep(out[2],to[2])) return false;
    return twopos_traversable(from,out,_,_,false) && twopos_traversable(out,to,_,_,false);
}

bool LOS_rescue_try(float pos1[3], float pos2[3], float pos_mid[3], const float base[3], const float other[3], int k)
{
    pos_mid = base; pos_mid[k] = other[k];
    return twopos_traversable(pos_mid,pos2,_,_,false) && twopos_traversable(pos_mid,pos1,_,_,false);
}

// Test if you can travel between two vector positions without an obstruction. world_only to hit only world and static props. ladder to accept traversability if ladder was hit
bool twopos_traversable(float pos1[3], float pos2[3], bool world_only = true, float max_distance = -1.0, bool hull = true)
{
    float dist = GetVectorDistance(pos1,pos2);
    if (dist<=16.0) return true;
    if (max_distance>0.0 && dist>max_distance) return false;
    if (hull)
    {
        if (world_only) TR_TraceHullFilter(pos1,pos2,{-DX_HULL,-DX_HULL,1.0},{DX_HULL,DX_HULL,DZ_HULL},MASK_PTG,TraceFilterStatic);
        else            TR_TraceHullFilter(pos1,pos2,{-DX_HULL,-DX_HULL,1.0},{DX_HULL,DX_HULL,DZ_HULL},MASK_PTG,TraceFilterNoClients);
    }
    else
    {
       if (world_only) TR_TraceRayFilter(pos1,pos2,MASK_PTG,RayType_EndPoint,TraceFilterStatic);
       else TR_TraceRayFilter(pos1,pos2,MASK_PTG,RayType_EndPoint,TraceFilterNoClients);
    }
    if (!TR_DidHit(INVALID_HANDLE)) return true;
    TR_GetEndPosition(g_vTraverseHit);
    #if DEBUG
        g_iHitEntity = TR_GetEntityIndex(INVALID_HANDLE);
        g_iHitSurfaceProps = TR_GetSurfaceProps(INVALID_HANDLE);
        g_iHitSurfaceFlags = TR_GetSurfaceFlags(INVALID_HANDLE);
        TR_GetSurfaceName(INVALID_HANDLE,g_sHitSurfaceName,sizeof(g_sHitSurfaceName));
        #if DEBUG>1
            LogMessage("twopos_traversable hit %d %d %d %s", g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags, g_sHitSurfaceName);
            if (strncmp(g_sHitSurfaceName,"TOOLS/TOOLS",11,false)==0) return true;
        #endif
    #endif
    return false;
}

bool TraceFilterStatic(int entity, int contentsMask)
{
    if (entity==0) return true;
    if (entity>0 && entity<=MaxClients) return false;
    static char class[32];
    if (!GetEntityClassname(entity,class,sizeof(class))) return false;
    switch (class[0])
    {
        case 'f':
        {
            if (strcmp(class,"func_brush",false)==0) return entity_solid(entity);
            //if (strcmp(class,"func_simpleladder",false)==0) return false;
            //if (strcmp(class,"func_elevator",false)==0) return false;
        }
        case 'e':
        {
            if ( strcmp(class,"env_player_blocker",false)==0 || (g_bL4D2 && strcmp(class,"env_physics_blocker",false)==0) )
            {
                if (GetEntProp(entity, Prop_Data, "m_bBlocked"))
                {
                    int team = g_bDrawTrace ? g_iDrawTeam : TEAM_SURVIVOR;
                    switch (GetEntProp(entity, Prop_Data, "m_nBlockType"))
                    {
                        case 0,4: return true;                 // Everyone or All players and physics objects
                        case 1:   return team==TEAM_SURVIVOR;  // Survivors
                        case 2,3: return team==TEAM_INFECTED;  // Player Infected or All Special Infected (Player and AI)
                    }
                }
            }
            return false;
        }
    }
    return hit_infected_walls() && infected_breakable(entity,class);
}

// Determine if entity is solid to players and zombies from m_CollisionGroup, m_nSolidType and m_usSolidFlags
stock bool entity_solid(int entity)
{
    if (GetEntProp(entity, Prop_Send, "m_nSolidType") == 0) return false;
    if (GetEntProp(entity, Prop_Send, "m_usSolidFlags") & 0x0004) return false; // FSOLID_NOT_SOLID 
    switch (GetEntProp(entity, Prop_Send, "m_CollisionGroup"))
    {
        case 1,2: return false; // COLLISION_GROUP_DEBRIS, COLLISION_GROUP_DEBRIS_TRIGGER
    }
    return true;
}

int ptg_mask()
{
    if (g_bDrawTrace)
    {
        if (g_iDrawTeam==TEAM_SURVIVOR) return MASK_PLAYERSOLID;
        return (MASK_PLAYERSOLID & ~CONTENTS_PLAYERCLIP);
    }
    // if (!guide_ready && g_iPrepStage==STAGE_TIGHTEN) return MASK_PLAYERSOLID|MASK_VISIBLE|CONTENTS_DETAIL|MASK_WATER;
    return MASK_PLAYERSOLID;
}

// Should traces treat walls only infected can break as solid? Only while beams for a survivor are prepared (OnFrameDraw).
bool hit_infected_walls()
{
    return g_bDrawTrace && g_iDrawTeam==TEAM_SURVIVOR;
}

// Can only infected break entity? m_breakableType: 0 everyone, 1 all infected, 2 only tanks.
bool infected_breakable(int entity, const char[] class)
{
    bool breakable;
    switch (class[0])
    {
        case 'f':
        {
            breakable = strncmp(class,"func_breakable",14,false)==0;
        }
        case 'p':
        {
            if (g_bL4D2 && strcmp(class,"prop_wall_breakable",false)==0) return true;
            breakable = strncmp(class,"prop_physics",12,false)==0;
        }
    }
    return breakable && GetEntProp(entity,Prop_Data,"m_breakableType")!=0; // BreakableType: 0 everyone, 1 all infected, 2 only tanks
}

// Is the way from pos1 to pos2 blocked by something only infected can break? Needs hit_infected_walls().
bool infected_wall_between(float pos1[3], float pos2[3])
{
    if (twopos_traversable(pos1,pos2)) return false;
    int entity = TR_GetEntityIndex();
    if (entity<=MaxClients || !IsValidEntity(entity)) return false; // world, or a client
    static char class[32];
    if (!GetEntityClassname(entity,class,sizeof(class))) return false;
    return infected_breakable(entity,class);
}

bool TraceFilterNoClients(int entity, int contentsMask)
{
    if (entity > 0 && entity <= MaxClients) return false;
    return true;
}

// Get midpoint between pos1 and pos2.
stock void get_midpoint(float pos1[3], float pos2[3], float pos_mid[3])
{
    static float vDiff[3];
    MakeVectorFromPoints(pos1,pos2,vDiff);
    ScaleVector(vDiff,0.5);
    AddVectors(pos1,vDiff,pos_mid);
}

// Try to project pos onto line between pos_start and pos_end. Update pos_mid if success.
stock bool project_forward(float pos_start[3], float pos_end[3], float pos[3], float pos_mid[3])
{
    static float vDiff[3], vDiff2[3];
    MakeVectorFromPoints(pos_start,pos_end,vDiff);
    float mag_sq = GetVectorDotProduct(vDiff,vDiff);
    if (mag_sq<=0.0) return false;
    MakeVectorFromPoints(pos_start,pos,vDiff2);
    float dot = GetVectorDotProduct(vDiff,vDiff2);
    if (dot<=0.0) return false; // not pointing in the right direction
    float scale = dot/mag_sq;
    if (scale>=0.99 || scale<=0.01) return false; // projection is crappy
    ScaleVector(vDiff,scale);
    AddVectors(pos_start,vDiff,pos_mid);
    return true;
}

// Iteratively slide from towards to until LOS is lost, return true on success with output pos.
stock bool cell_slide(float anchor[3], float from[3], float to[3], float pos[3])
{
    float dir[3], pos_try[3];
    SubtractVectors(to,from,dir);
    float step = GetVectorLength(dir)/2.0;
    NormalizeVector(dir,dir);
    pos = from;
    bool moved = false;
    while (step>=16.0)
    {
        pos_try = dir; ScaleVector(pos_try,step); AddVectors(pos,pos_try,pos_try);
        if (!valid_ground(pos_try)) break;
        if (!midpoint_valid_ground(pos_try,anchor)) break;
        if (!midpoint_valid_ground(pos_try,to)) break;
        if (twopos_traversable(anchor,pos_try))
        {
            pos = pos_try;
            moved = true;
        }
        step /= 2.0;
    }
    return moved;
}

// See if from -> to is too steep: a step up of DZ_TOO_HIGH or more, or a drop of DZ_TOO_LOW or more.
stock bool nav_too_steep(Address from, Address to, int team = TEAM_SURVIVOR)
{
    if (from==to || from==Address_Null || to==Address_Null) return false;
    static float pos1[3], pos2[3];
    if (elevator_available) // read height step where two navmeshes meet
    {
        L4D_GetNavAreaCenter(from,pos1);
        navmesh_clip(to,pos1,false); // toward to, no GetZ
        navmesh_clip(from,pos1);     // back onto the edge of from facing to, with from's height there
        pos2 = pos1;
        navmesh_clip(to,pos2);       // onto to at the same spot, with to's height there
        return (jump_too_steep(pos1[2],pos2[2],team));
    }
    L4D_GetNavAreaCenter(from,pos1);
    L4D_GetNavAreaCenter(to,pos2);
    float dz = pos2[2]-pos1[2];
    bool up = dz >= 0.0;
    dz = FloatAbs(dz);
    if (dz<DZ_TOO_HIGH) return false;
    static float size1[3], size2[3];
    L4D_GetNavAreaSize(from,size1);
    L4D_GetNavAreaSize(to,size2);
    dz -= FloatAbs(size1[2]/2.0);
    dz -= FloatAbs(size2[2]/2.0);
    if (up) return dz>=DZ_TOO_HIGH;
    else return team==TEAM_SURVIVOR && dz>=DZ_TOO_LOW;
}

// z
stock bool jump_too_steep(float from, float to, int team = TEAM_SURVIVOR)
{
    float step = to-from;
    if (step>=0.0) return step>=DZ_TOO_HIGH;
    return team==TEAM_SURVIVOR && (-step>=DZ_TOO_LOW);
}

// Check if ground is valid at both positions and inbetween.
stock bool triple_valid_ground(float pos1[3], float pos2[3])
{
    if (!valid_ground(pos1)) return false;
    if (!valid_ground(pos2)) return false;
    return midpoint_valid_ground(pos1,pos2);
}

// Check if midpoint between two vector positions is reasonably close to the ground.
stock bool midpoint_valid_ground(float pos1[3], float pos2[3])
{
    static float diff[3], pos_mid[3];
    SubtractVectors(pos2,pos1,diff); // how to move to go from from pos1 to pos2
    if (GetVectorLength(diff,true)<=4096.0) return true;
    ScaleVector(diff,0.5);
    AddVectors(pos1,diff,pos_mid);
    return valid_ground(pos_mid);
}

stock bool valid_ground(float pos[3])
{
    static float pos_down[3];
    pos_down = pos; pos_down[2] -= 35.0;
    TR_TraceHullFilter(pos,pos_down,{-GROUND_WIDTH,-GROUND_WIDTH,2.0},{GROUND_WIDTH,GROUND_WIDTH,5.0},MASK_PTG|MASK_WATER,TraceFilterStatic);
    return TR_DidHit(INVALID_HANDLE);
}

///////////// Connections

// Fill conList with NavConnection (navArea+connection_type) to navArea. returns length of array
stock int GetNavConnections(Address navArea, ArrayList conList, int team = TEAM_SURVIVOR,
                            bool adjacent = true, bool elevator = true, bool ladder = true, int filter = CON_KEEP_FORWARD)
{
    if (navArea == Address_Null) return 0;
    conList.Clear();
    static ArrayList tempList;
    if (tempList==null) tempList = new ArrayList();
    static NavConnection nav_connection;
    Address adjArea;
    int i;
    if (adjacent)
    {
        for (int dir = 0; dir < 4; dir++)
        {
            tempList.Clear();
            L4D_NavArea_GetAdjacentAreas(navArea, dir, tempList);
            for (i = 0; i < tempList.Length; i++)
            {
                adjArea = tempList.Get(i);
                if (adjArea == Address_Null || adjArea == navArea) continue;
                if (navmesh_adjacent_too_far(navArea,adjArea))
                {
                    #if DEBUG>1
                        LogMessage("navmesh_adjacent_too_far %d -> %d", navArea, adjArea);
                    #endif
                    continue;
                }
                switch (filter)
                {
                    case CON_KEEP_BACKWARD:
                    {
                        if (!adjacent_connected(adjArea,navArea)) continue;
                    }
                    // case CON_KEEP_FORWARD:
                    // {
                    //     if (!adjacent_connected(navArea,adjArea)) continue;
                    // }
                    // default:
                    // {
                    //     if (!adjacent_connected(navArea,adjArea) && !adjacent_connected(adjArea,navArea)) continue;
                    // }
                }
                nav_connection.navArea = adjArea;
                nav_connection.type = CONNECTED_ADJACENT;
                conList.PushArray(nav_connection);
            }
        }
    }
    if (elevator && team!=TEAM_INFECTED) // typically only survivors can use elevators
    {
        adjArea = navArea_elevator_navArea(navArea);
        if (adjArea != Address_Null)
        {
            nav_connection.navArea = adjArea;
            nav_connection.type = CONNECTED_ELEVATOR;
            conList.PushArray(nav_connection);
        }
    }
    if (ladder)
    {
        int count = navArea_ladder_navAreas(navArea,tempList,team);
        for (i = 0; i < count; i++)
        {
            adjArea = tempList.Get(i);
            nav_connection.navArea = adjArea;
            nav_connection.type = CONNECTED_LADDER;
            conList.PushArray(nav_connection);
        }                
    }
    tempList.Clear();
    return conList.Length;
}

// Check if connection from -> to can be made.
stock NavConnectionType cell_connected(Cell from, Cell to, int team = TEAM_SURVIVOR)
{
    return navArea_connected(from.navArea,to.navArea,team);
}

// Check if connection from -> to can be made.
stock NavConnectionType navArea_connected(Address from, Address to, int team = TEAM_SURVIVOR)
{
    if (from == Address_Null || to == Address_Null) return CONNECTED_NOT;
    if (from == to) return CONNECTED_ADJACENT;
    if (adjacent_connected(from,to) && !navmesh_adjacent_too_far(from,to)) return CONNECTED_ADJACENT;
    if (elevator_from_to(from,to)>0) return CONNECTED_ELEVATOR;
    if (ladder_from_to(from,to,team)>0 || ladder_reaching(from,to,team)>0) return CONNECTED_LADDER;
    return CONNECTED_NOT;
}

// Check if from -> to is connected adjacently
stock bool adjacent_connected(Address from, Address to)
{
    for (int dir = 0; dir < 4; dir++)
    {
        if (L4D_NavArea_IsConnected(from,to,dir)) return true;
    }
    return false;
}

static ArrayList ladders1, ladders2;

// Return func_simpleladder connecting from -> to. returns -1 on failure.
stock int ladder_from_to(Address from, Address to, int team = TEAM_SURVIVOR, bool verify = true)
{
    if (from == Address_Null || to == Address_Null || !elevator_available) return -1;
    if (ladders1 == null) ladders1 = new ArrayList();
    else ladders1.Clear();
    int count1 = NavArea_GetLadders(from,ladders1);
    if (count1<=0) return -1;

    if (ladders2 == null) ladders2 = new ArrayList();
    else ladders2.Clear();
    int count2 = NavArea_GetLadders(to,ladders2);
    if (count2<=0) return -1;

    for (int i1 = 0; i1 < ladders1.Length; i1++)
    {
        int ladder = ladders1.Get(i1);
        if (ladder<=0 || !IsValidEntity(ladder)) continue;
        for (int i2 = 0; i2 < ladders2.Length; i2++)
        {
            if (ladders2.Get(i2)==ladder)
            {
                if (verify) // verify classname
                {
                    static char class[32];
                    if (!GetEntityClassname(ladder,class,sizeof(class))) continue;
                    if (strcmp(class,"func_simpleladder",false)!=0) continue;
                }
                int team_ladder = GetEntProp(ladder, Prop_Send, "m_iTeamNum");
                if (team_ladder==0 || team_ladder==team) return ladder;
            }
        }
    }
    return -1;
}

// When ladder_from_to() fails. This is more expensive
stock int ladder_reaching(Address from, Address to, int team = TEAM_SURVIVOR)
{
    if (from==Address_Null || to==Address_Null || !elevator_available) return -1;
    static ArrayList list;
    if (list==null) list = new ArrayList();
    else list.Clear();
    if (NavArea_GetLadders(from,list)<=0) return -1;
    static float start[3], pos1[3], pos2[3], origin[3];
    static char class[32];
    L4D_GetNavAreaCenter(from,start);
    for (int i = 0; i < list.Length; i++)
    {
        int ladder = list.Get(i);
        if (ladder<=0 || !IsValidEntity(ladder)) continue;
        if (!GetEntityClassname(ladder,class,sizeof(class)) || strcmp(class,"func_simpleladder",false)!=0) continue;
        int team_ladder = GetEntProp(ladder, Prop_Send, "m_iTeamNum");
        if (team_ladder!=0 && team_ladder!=team) continue;
        GetEntPropVector(ladder, Prop_Data, "m_vecAbsOrigin", origin);
        GetEntPropVector(ladder, Prop_Send, "m_vecMaxs", pos1); AddVectors(origin,pos1,pos1);
        GetEntPropVector(ladder, Prop_Send, "m_vecMins", pos2); AddVectors(origin,pos2,pos2);
        SortTwoVectorsClosest(start,pos1,pos2);
        if (navmesh_xy_too_far(from,pos1)) continue;
        if (GetNearestNavAreaHierarchy(pos2,NAV_RANGE,true,team)==to) return ladder;
    }
    return -1;
}

// Find other navAreas connected to navArea via ladder.
stock int navArea_ladder_navAreas(Address from, ArrayList navList, int team = TEAM_SURVIVOR, bool verify = true)
{
    if (from==Address_Null || !elevator_available || navList==null) return 0;
    if (ladders1 == null) ladders1 = new ArrayList();
    else ladders1.Clear();
    int count = NavArea_GetLadders(from,ladders1);
    if (count<=0) return 0;
    navList.Clear();
    static float start[3];
    L4D_GetNavAreaCenter(from,start);
    for (int i = 0; i < ladders1.Length; i++)
    {
        int ladder = ladders1.Get(i);
        if (ladder<=0 || !IsValidEntity(ladder)) continue;
        if (verify) // verify classname
        {
            static char class[32];
            if (!GetEntityClassname(ladder,class,sizeof(class))) continue;
            if (strcmp(class,"func_simpleladder",false)!=0) continue;
        }
        int team_ladder = GetEntProp(ladder, Prop_Send, "m_iTeamNum");
        if (team_ladder!=0 && team_ladder!=team) continue;
        static float pos1[3],pos2[3],origin[3];
        GetEntPropVector(ladder, Prop_Data, "m_vecAbsOrigin", origin);
        GetEntPropVector(ladder, Prop_Send, "m_vecMaxs", pos1); AddVectors(origin,pos1,pos1);
        GetEntPropVector(ladder, Prop_Send, "m_vecMins", pos2); AddVectors(origin,pos2,pos2);
        SortTwoVectorsClosest(start,pos1,pos2);
        if (navmesh_xy_too_far(from,pos1)) continue;
        Address to = GetNearestNavAreaHierarchy(pos2,NAV_RANGE,true,team);
        
        #if DEBUG>1
        LogMessage("navArea_ladder_navAreas %d -> %d", from, to);
        #endif
        if (to==Address_Null || to==from) continue;
        navList.Push(to);
    }
    return navList.Length;
}

// Fill ladderList with func_simpleladder connected to navArea.
stock int NavArea_GetLadders(Address navArea, ArrayList ladderList)
{
    if (!elevator_available || navArea == Address_Null) return 0;
    return L4D_NavArea_GetLadder(navArea,ladderList);
}

stock bool GetLadderAttachmentPoints(Address from, Address to, float vFrom[3], float vTo[3], int team = TEAM_SURVIVOR, bool water_dynamic = false)
{
    if (from==Address_Null || to==Address_Null || from==to) return false;
    int ladder = ladder_from_to(from,to,team);
    if (ladder<=0) ladder = ladder_reaching(from,to,team);
    if (ladder<=0) return false;
    static float origin[3], ang[3], mins[3], maxs[3], size[3], axis[3][3], normal[3], face[3], dir[3], v[3], cFrom[3], cTo[3];
    GetEntPropVector(ladder,Prop_Data,"m_vecAbsOrigin",origin);
    GetEntPropVector(ladder,Prop_Data,"m_angAbsRotation",ang);
    GetEntPropVector(ladder,Prop_Send,"m_vecMins",mins);
    GetEntPropVector(ladder,Prop_Send,"m_vecMaxs",maxs);
    GetEntPropVector(ladder,Prop_Send,"m_climbableNormal",normal);
    if (NormalizeVector(normal,normal)<0.1) return false;
    L4D_GetNavAreaCenter(from,cFrom); L4D_GetNavAreaCenter(to,cTo);
    GetAngleVectors(ang,axis[0],axis[1],axis[2]); NegateVector(axis[1]); // box axes in the world, right -> left
    SubtractVectors(maxs,mins,size);
    face = origin;
    float t = 0.0;
    for (int i = 0; i < 3; i++)
    {
        v = axis[i]; ScaleVector(v,(mins[i]+maxs[i])*0.5); AddVectors(face,v,face); // box center
        t += FloatAbs(GetVectorDotProduct(normal,axis[i]))*size[i]*0.5;             // how far the box reaches along the normal
    }
    int thin = size[0]<=size[1] ? 0 : 1; // thinner horizontal side
    if (FloatAbs(normal[2])>0.9 && FloatAbs(axis[2][2])>0.9 && size[2]>size[0] && size[2]>size[1]) // normal points up but the box stands upright. valve.mp3
    {
        normal = axis[thin];
        t = size[thin]*0.5;
        if (cTo[2]<cFrom[2]) SubtractVectors(cTo,face,v); // the lower area is on the climbable side
        else                 SubtractVectors(cFrom,face,v);
        if (GetVectorDotProduct(v,normal)<0.0) NegateVector(normal);
    }
    v = normal; ScaleVector(v,t); AddVectors(face,v,face); // onto the climbable face
    if (FloatAbs(normal[2])<=0.9) dir = {0.0,0.0,1.0}; // climb up the face,
    else                          dir = axis[1-thin];  // or along the longer side of a flat ladder
    v = normal; ScaleVector(v,GetVectorDotProduct(dir,normal)); SubtractVectors(dir,v,dir);
    if (NormalizeVector(dir,dir)<0.001) return false;
    cFrom[2] = L4D_NavArea_GetZ(from,cFrom);
    line_point(face,dir,cFrom,vFrom,water_dynamic);
    if (navmesh_xy_too_far(from,vFrom)) return false;
    cTo[2] = L4D_NavArea_GetZ(to,cTo);
    line_point(face,dir,cTo,vTo,water_dynamic);
    return !navmesh_xy_too_far(to,vTo);
}

stock void line_point(const float face[3], const float dir[3], const float pos[3], float out[3], bool water_dynamic = false)
{
    static float d[3];
    SubtractVectors(pos,face,d);
    float s = GetVectorDotProduct(d,dir);
    out = dir; ScaleVector(out,s); AddVectors(face,out,out);
    if (FloatAbs(dir[2])<0.01) return;             // flat ladder: moving along the line can't change height
    d = out; LiftFromGround(d,true,water_dynamic); // lifted height at this spot
    s = (d[2]-out[2])/dir[2];                      // how far along the line that height is
    d = dir; ScaleVector(d,s); AddVectors(out,d,out);
}

// Return func_elevator connecting from -> to. returns -1 on failure.
stock int elevator_from_to(Address from, Address to)
{
    if (!elevator_available || from == Address_Null || to == Address_Null) return -1;
    int elevator = NavArea_GetElevator(from);
    if (elevator<=0 || !IsValidEntity(elevator)) return -1;
    if (elevator == NavArea_GetElevator(to)) return elevator;
    return -1;
}

// Get other navArea connecting navArea via elevator
stock Address navArea_elevator_navArea(Address from)
{
    if (from==Address_Null || !elevator_available) return Address_Null;
    int elevator = NavArea_GetElevator(from);
    if (elevator<=0 || !IsValidEntity(elevator)) return Address_Null;
    static float start[3],pos[3],pos1[3],pos2[3];
    L4D_GetNavAreaCenter(from,start);
    GetEntPropVector(elevator, Prop_Send, "m_vecOrigin", pos);
    pos1 = pos; pos2 = pos;
    pos1[2] = GetEntPropFloat(elevator, Prop_Send, "m_movementStartZ");
    pos2[2] = GetEntPropFloat(elevator, Prop_Send, "m_destinationFloorPosition");
    SortTwoVectorsClosest(start,pos1,pos2);
    Address to = GetNearestNavAreaHierarchy(pos2,NAV_RANGE,true,TEAM_SURVIVOR);
    if (to==Address_Null || to==from) return Address_Null;
    return to;
}

// Wrapper for L4D_NavArea_GetElevator with classname verification.
// Fixes exception in custom campaign "Military Industrial Complex II"
stock int NavArea_GetElevator(const Address from)
{
    if (from==Address_Null || !elevator_available) return -1;
    int elevator = L4D_NavArea_GetElevator(from);
    if (elevator<=0 || !IsValidEntity(elevator)) return -1;
    static char class[16];
    if (!GetEntityClassname(elevator,class,sizeof(class))) return -1;
    if (strcmp(class,"func_elevator",false)==0) return elevator;
    return -1;
}

// Check if navArea is relevant to survivor escape path.
stock bool navArea_escape(Address navArea)
{
    if (navArea == Address_Null) return false;
    #define NAV_SPAWN_PTG (NAV_SPAWN_ESCAPE_ROUTE|NAV_SPAWN_RESCUE_VEHICLE|NAV_SPAWN_CHECKPOINT|NAV_SPAWN_PLAYER_START)
    return L4D_GetNavArea_SpawnAttributes(navArea) & NAV_SPAWN_PTG;
}

// Acknowledge navmesh change. Ptg must be recalculated after NAV_COOLDOWN. If recompute, reduce cooldown.
stock void NavChanged(bool recompute = false)
{
    t_nav = GetGameTime() + (recompute ? 0.25 : NAV_COOLDOWN);
    if (!PTG_Allowed()) return;
    bool stitched = guide_ready && finale_stitched;
    if (guide_ready || PrepBusy()) Guide_Cleanup();
    t_finale_auto = -1.0;
    if (finale && finale_rescue && stitched && g_hCvarFinaleAuto.BoolValue) Guide_All_Clients();
}

// return true if given flow value is better than old value. increasing=true if better is bigger.
stock bool flow_better(const float flow_new, const float flow_old, const bool increasing = true)
{
    if (increasing) return (flow_new)>=flow_old;
    else return (flow_new)<=flow_old;
}

// Can flow be used to find a guide cell? Not when the stitched finale guide runs backwards in flow.
bool flow_usable(float flow)
{
    return flow>0.0 && flow<=g_fMaxFlow && ( !finale_stitched || !finale_backwards || (use_gauntlet_logic() && flow<g_fFlowRescueVehicle) );
}

// Use Gauntlet-type logic for stitching escape route with rescue vehicle.
bool use_gauntlet_logic()
{
    return (finale && finale_gauntlet) || g_hCvarFinale.IntValue == FINALE_ALWAYS;
}

// Does the guide still follow the escape route? Not after a non-gauntlet backwards finale stitch, which keeps only the radio cell.
bool escape_route_in_guide()
{
    return !(finale_stitched && finale_backwards && !use_gauntlet_logic());
}

stock bool IsValidClient(int client, bool replaycheck = true)
{
	if (client<=0 || client>MaxClients) return false;
	if (!IsClientInGame(client)) return false;
	if (replaycheck)
	{
		if (IsClientSourceTV(client) || IsClientReplay(client)) return false;
	}
	return true;
}

///////////// SDK

void LoadSDK()
{
    g_bFlowRecomputeHooked = false;
    g_hRecomputeFlow = null;
    g_hRecomputeFlowDetour = null;

    char path[PLATFORM_MAX_PATH];
    BuildPath(Path_SM, path, sizeof(path), "gamedata/%s.txt", PLUGIN_NAME);
    Handle gd = FileExists(path) ? LoadGameConfigFile(PLUGIN_NAME) : null; // LoadGameConfigFile throws if the file is missing
    if (gd == null)
    {
        LogMessage("Missing gamedata file: %s.txt", PLUGIN_NAME);
        return;
    }

    StartPrepSDKCall(SDKCall_Raw);
    if (PrepSDKCall_SetFromConf(gd, SDKConf_Signature, "TerrorNavMesh::RecomputeFlowDistances"))
    {
        g_hRecomputeFlow = EndPrepSDKCall();
        if (g_hRecomputeFlow == null) LogMessage("RecomputeFlowDistances SDKCall setup failed");
    }
    else
    {
        LogMessage("RecomputeFlowDistances PrepSDKCall_SetFromConf failed");
        EndPrepSDKCall();
    }

    g_hRecomputeFlowDetour = DHookCreateDetour(Address_Null, CallConv_THISCALL, ReturnType_Void, ThisPointer_Ignore);
    if (g_hRecomputeFlowDetour == null)
    {
        LogMessage("RecomputeFlowDistances DHookCreateDetour failed");
    }
    else
    {
        if (!DHookSetFromConf(g_hRecomputeFlowDetour, gd, SDKConf_Signature, "TerrorNavMesh::RecomputeFlowDistances"))
        {
            LogMessage("RecomputeFlowDistances failed");
            delete g_hRecomputeFlowDetour;
        }
    }
    if (g_hRecomputeFlowDetour != null)
    {
        g_bFlowRecomputeHooked = g_hRecomputeFlowDetour.Enable(Hook_Post, Hook_RecomputeFlowPost);
    }
    delete gd;
}

public MRESReturn Hook_RecomputeFlowPost()
{
    #if DEBUG>0
    LogMessage("RecomputeFlowDistances");
    #endif
    NavChanged(true);
    return MRES_Ignored;
}

// force integer to fit into array length
stock int enforce_integer_length(int i, int length)
{
    if (i<0) return 0;
    if (i>=length) return length>0 ? length-1 : 0;
    return i;
}

stock void LiftFromGroundCheap(float pos[3], bool check_water = true, bool water_dynamic = false)
{
    pos[2] += LIFT_GROUND;
    if (check_water) MoveAboveWater(pos,_,water_dynamic);
}

stock void LiftFromGround(float pos[3], bool check_water = true, bool water_dynamic = false, float max_dz = DZ_HULL, float up = LIFT_GROUND)
{
    if (!HoverAboveGroundExpensive(pos,up,max_dz)) pos[2] += up;
    if (check_water) MoveAboveWater(pos,_,water_dynamic);
}

// Use trace hull to find actual hard ground position, then move up from it
stock bool HoverAboveGroundExpensive(float pos[3], float up = LIFT_GROUND, float max_dz = DZ_HULL)
{
    static float vTop[3], vBot[3], vMin[3];
    vTop = pos;  vTop[2] += (max_dz+up); // Top of trace
    vBot = pos;  vBot[2] -= (max_dz+up); // Bottom of trace
    vMin = vBot; vMin[2] += 1.0;          // Safeguard
	if (TR_PointOutsideWorld(vTop)) return false;
	TR_TraceHullFilter(vTop,vBot,
						{-DX_HULL,-DX_HULL,0.0},
						{DX_HULL,DX_HULL,1.0},
						MASK_PTG,HitWorld);
	if (!TR_DidHit() || TR_StartSolid() || TR_GetEntityIndex()!=0) return false;
	static float adjustedPos[3];
	TR_GetEndPosition(adjustedPos);
	if (adjustedPos[2]<=vMin[2]) return false;
	adjustedPos[2] += up;
	pos[2] = adjustedPos[2];
    return true;
}

bool HitWorld(int entity, int contentsMask)
{
	return entity==0;
}

// Move vector position above water by up units
stock void MoveAboveWater(float pos[3], float up = LIFT_WATER, bool dynamic = false)
{
    if (!g_bStaticWater && (!dynamic || !g_bDynamicWater)) return;
    static float top[3], bot[3];
    bot = pos; bot[2] -= up;
    top = pos; top[2] += 80.0;
    if (TR_PointOutsideWorld(top))
    {
        top[2] -= 36.0;
        if (TR_PointOutsideWorld(top)) return;
    }
	TR_TraceRayFilter(top,bot,MASK_WATER,RayType_EndPoint,(dynamic&&g_bDynamicWater) ? TraceFilterWaterDynamic : TraceFilterWaterStatic);
	if (!TR_DidHit() || TR_StartSolid()) return;
    static float end[3];
    TR_GetEndPosition(end);
    if (end[2]<=bot[2]) return;
    end[2] += up;
    if (TR_PointOutsideWorld(end)) return;
    pos[2] = end[2];
}

// Move client origin just above water, if this is below the client's eye level.
stock bool MoveClientAboveWater(int client, float origin[3], float up = LIFT_WATER, bool dynamic = false)
{
    if (!g_bStaticWater && (!dynamic || !g_bDynamicWater)) return false;
    float eye[3];
    GetClientEyePosition(client,eye);
    if (eye[2]<=origin[2]) return false;
    TR_TraceRayFilter(eye,origin,MASK_WATER,RayType_EndPoint,(dynamic&&g_bDynamicWater) ? TraceFilterWaterDynamic : TraceFilterWaterStatic);
	if (!TR_DidHit() || TR_StartSolid()) return false;
    float end[3];
    TR_GetEndPosition(end);
    if (end[2]<=origin[2]) return false;
    end[2] += up;
    if (TR_PointOutsideWorld(end)) return false;    
    origin = eye;
    origin[2] = end[2];
    return true;
}

// Hit world with MASK_WATER
bool TraceFilterWaterStatic(int entity, int ContentsMask)
{
    return entity==0;
}

// Hit world with MASK_WATER, func_water and func_water_analog.
bool TraceFilterWaterDynamic(int entity, int ContentsMask)
{
    if (entity==0) return true;
    if (entity<=MaxClients) return false;
    static char class[16];
	if (!GetEntityClassname(entity,class,sizeof(class))) return false;
    if (strncmp(class,"func_water",10,false)==0) return true;
    return false;
}

stock bool MapHasStaticWater()
{
    g_bStaticWater = FindEntityByClassname(-1,"water_lod_control")!=-1; // VBSP adds one for any %CompileWater material
    return g_bStaticWater;
}

stock bool MapHasDynamicWater()
{
    g_bDynamicWater = FindEntityByClassname(-1,"func_water_analog")!=-1 || FindEntityByClassname(-1,"func_water")!=-1;
    return g_bDynamicWater;
}

// Normalize angle between 180.0 and -180.0
stock float AngleNormalized(float angle)
{
    while (angle > 180.0)  angle -= 360.0;
    while (angle < -180.0) angle += 360.0;
    return angle;
}

// Check if survivor is gray
stock bool L4D_SurvivorNearDeath(const int client)
{
    if (g_bL4D2) return L4D_IsPlayerOnThirdStrike(client);
    return GetEntProp(client, Prop_Send, "m_isGoingToDie")>0;
}

// Multiple calls to L4D_GetNearestNavArea with increasingly relaxed restrictions.
stock Address GetNearestNavAreaHierarchy(const float vecPos[3], const float maxDist = 300.0, const bool anyZ = false, const int team = TEAM_SURVIVOR)
{
    Address navArea = L4D_GetNearestNavArea(vecPos,maxDist,anyZ,true,true,team);
    if (navArea == Address_Null)
    {
        navArea = L4D_GetNearestNavArea(vecPos,maxDist,anyZ,true,false,team);
        if (navArea == Address_Null) navArea = L4D_GetNearestNavArea(vecPos,maxDist,anyZ,false,false,team);
    }
    return navArea;
}

stock void RespondClientPreferredChannel(int client, const char[] format, any ...)
{
    static char buffer[PLATFORM_MAX_PATH];
    SetGlobalTransTarget(client);
    VFormat(buffer, sizeof(buffer), format, 3);
    if (g_TempPrefs[client].Chat) PrintToChat(client,"%s",buffer);
    else                          PrintToConsole(client,"%s",buffer);
}

void StringToLower(char[] str)
{
    int len = strlen(str);
    for (int i = 0; i < len; i++)
        str[i] = CharToLower(str[i]);
}

/////////////////////////////////////////////////////////////////

// Explored cache

static ArrayList explored;
static int explored_min = -1;
static int explored_max = -1;

// Check if navArea was explored. if add is true, mark as explored after checking
stock bool IsExplored(Address navArea, bool add = true)
{
    if (navArea==Address_Null) return false;
    int id = L4D_GetNavAreaID(navArea);
    if (explored.Length>0 && explored_min<=id <= explored_max && explored.FindValue(id)>=0) return true;
    if (add) AddExplored(id);
    return false;
}

// Mark nav area id as explored without searching. Only for an id that is not explored yet.
stock void AddExplored(int id)
{
    if (explored.Length<=0 || id<explored_min) explored_min = id;
    if (explored.Length<=0 || id>explored_max) explored_max = id;
    explored.Push(id);
}

stock void ResetExplored()
{
    if (explored!=null) explored.Clear();
    else explored = new ArrayList();
    explored_min = -1;
    explored_max = -1;
}

