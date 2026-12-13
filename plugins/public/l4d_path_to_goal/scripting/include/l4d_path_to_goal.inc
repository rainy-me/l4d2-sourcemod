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

#define DEBUG 0 // 1 for basic debug, 2 for details, 3 for EXTREME amount of detail

#include <sourcemod>
#include <left4dhooks>
#include <dhooks>
#include <gvazdas_navmesh_utils>

#define PLUGIN_NAME			    "l4d_path_to_goal"
#define GAMEDATA_FILE           PLUGIN_NAME
#define CONFIG_FILENAME         PLUGIN_NAME

#define NAV_COOLDOWN 3.1416 // GameTime cooldown after nav events fire before Guide_Prep can be requested

#define TEAM_SPECTATOR		1
#define TEAM_SURVIVOR		2
#define TEAM_INFECTED		3

#define VMT_LASERBEAM         "sprites/laserbeam.vmt"
#define VMT_LASERBEAM_WHITE   "sprites/white.vmt"
#define VMT_LASERBEAM_CUSTOM  "sprites/bloodspray.vmt"

ConVar g_hCvarAlive;
#define ACCEPT_ALL   0 // accept all players
#define ACCEPT_ALIVE 1 // accept only alive players
#define ACCEPT_DEAD  2 // accept only non-alive players

#define SOUND_BEAM_OFF "ui/buttonrollover.wav"
#define SOUND_BEAM_ON  "buttons/button22.wav"
#define SOUND_DENY     "player/suit_denydevice.wav"

// TraceRay settings
//static int MASK_PTG = MASK_PLAYERSOLID | MASK_VISIBLE | CONTENTS_DETAIL;
static int MASK_PTG = MASK_PLAYERSOLID;
#define DX_HULL 8.0
#define DZ_HULL 30.0

// Data structure for guide points
enum struct Cell
{
	float flow;
    Address navArea;
	float center[3]; // cell position slightly above ground
}

// How are two nav areas connected?
enum ConnectionType {
    CONNECTED_NOT = 0,
    CONNECTED_ADJACENT = 1, // dir
    CONNECTED_LADDER = 2, // ladder -> team filtered, some ladders are infected only
    CONNECTED_ELEVATOR = 3 // elevator -> only survivors can use, usually one way.
};

// Connection to navArea
enum struct NavConnection
{
	Address navArea;
    ConnectionType connectiontype;
}

// GetNavConnections filter
#define CON_KEEP_ALL 0 // keep all adjacent connections
#define CON_KEEP_FORWARD 1 // keep only forward-going adjacent connections
#define CON_KEEP_BACKWARD 2 // keep only backwards-going adjacent connections

ArrayList g_GuideCells;
ConVar g_hCvarMPGameMode, g_hCvarEnable, g_hCvarMax, g_hCvarSurvivors, g_hCvarInfected, g_hCvarSpec,
       g_hCvarBudget, g_hCvarFinaleAuto, g_hCvarZM, g_hCvarCooldown;
bool gamemode_guidable, guide_ready, map_started, round_started, nav_started, enable, g_bL4D2, finale, finale_rescue, finale_gauntlet;
int g_iLaser, g_iLaserCustom, g_iLaserWhite;
float t_nav = -1.0; // nav event gametime
Handle timer_nav;
bool g_bSound; // beam sound precache state

DynamicDetour g_hRecomputeFlowDetour;
Handle g_hRecomputeFlow;
bool g_bFlowRecomputeHooked;
bool g_bMapFail;

bool finale_stitched; // finale guide was drawn
bool finale_backwards; // rescue vehicle is not at max flow -> flow cannot be used for guiding

bool elevator_available, blocked_available; // check fi l4dhooks is up to date

float t_finale_auto;

ConVar g_hCvarFinale;
#define FINALE_ALWAYS 0 
#define FINALE_STARTED 1
#define FINALE_RESCUE 2
#define FINALE_NEVER 3
bool g_bFoundRescueVehicle;
bool g_bBlockedRescueVehicle;
float g_fMaxFlow, g_fFlowRescueVehicle;

int color_forward[4], color_backward[4]; // randomized every OnMapStart()

#if DEBUG
int g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags;
char g_sHitSurfaceName[64];
#endif

bool is_prep_cooldown() // Prevent Guide_Prep() from firing if navmesh just changed
{
    if (t_nav<=0.0 || finale_rescue) return false;
    if ((t_nav+NAV_COOLDOWN)>GetGameTime()) return true;
    return false;
}

void GetCvars()
{
    if (enable == g_hCvarEnable.BoolValue) return;
    enable = g_hCvarEnable.BoolValue;
    if (!enable) Guide_Cleanup();
    beams_cooldown_reset(_,true); // reset all requests and cooldowns
}

// Player cooldown
enum struct PlayerTime
{
    float t_game;
    float t_cooldown;
}
PlayerTime g_PlayerTime[MAXPLAYERS+1];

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

enum struct QueuedBeam
{
    float start[3];
    float end[3];
    bool backward;
}
ArrayList g_BeamQueue;
int g_iDrawClient;      // client whose beams are being prepared, 0 if none
bool g_bDrawDetour;     // detour search for g_iDrawClient is still running
bool g_bDrawSplit;      // client was joined to a split between two guide cells
float g_vDrawPos[3];    // client position used to join the guide
int g_iDrawFrames;
#define DRAW_MAX_FRAMES 100

// Forget beams
void ResetDraw()
{
    g_iDrawClient = 0;
    g_iDrawFrames = 0;
    g_bDrawDetour = false;
    if (g_BeamQueue) g_BeamQueue.Clear();
}

// Reset DataDraw to empty default state.
void ClearRequest(int client)
{
    if (client<=0 || client>MaxClients) return;
    if (client==g_iDrawClient) ResetDraw();
    g_Requests[client].pending = false;
    g_Requests[client].backward = BACKWARD_DEFAULT>0;
    g_Requests[client].duration = -1.0;
    g_Requests[client].join_client = JOIN_CLIENT_DEFAULT>0;
    g_Requests[client].hint = HINT_DEFAULT>0;
    g_Requests[client].chat = CHAT_DEFAULT>0;
    g_Requests[client].whitelist = false;
    strcopy(g_Requests[client].CustomKeys,MAXCUSTOMKEYS,TempKeysDefault);
}

// Check if PTG can be used. Automatically fires Guide_Cleanup() if appropriate.
stock bool PTG_Allowed()
{
    bool allowed = enable && map_started && round_started && nav_started && gamemode_guidable && g_iLaser>0 && !g_bMapFail;
    if (!allowed)
    {
        if (guide_ready || PrepBusy()) Guide_Cleanup();
    }
    return allowed;
}

// Draw beams for all clients. Use client's last duration for RequestGuide if available, or override=true to force duration.
void Guide_All_Clients(float duration = 5.0)
{
    #if DEBUG
        LogMessage("Guide_All_Clients %f", duration);
    #endif
    float t_now = GetGameTime();
    beams_cooldown_reset(); // reset cooldowns but not requests to draw
    if (FloatAbs(t_finale_auto-t_now)>=5.0) // If not spamming, make all clients ask for beams
    {
        for (int i = 1; i <= MaxClients; i++)
        {
            if (!IsValidClient(i) || IsFakeClient(i))
            {
                g_Requests[i].pending = false;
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
}

Action Timer_Guide_All_Clients(Handle timer = null, float duration = 5.0)
{
    Guide_All_Clients(duration);
    return Plugin_Stop;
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

int g_iClosestFlow, g_iClosestDist, g_iStart; // closest cell by flow, by distance, and final determination.
float g_RequestFirstPos[3]; // for hint system
float g_fRequestFlow; // for hint system
int g_iForward, g_iBackward; // temporary cell position for green and red beams
bool g_bStartPoleDrawn;
bool g_bEndPoleDrawn;

stock void RespondClientPreferredChannel(int client, const char[] format, any ...)
{
    static char buffer[PLATFORM_MAX_PATH];
    SetGlobalTransTarget(client);
    VFormat(buffer, sizeof(buffer), format, 3);
    if (g_TempPrefs[client].Chat) PrintToChat(client,"%s",buffer);
    else                          PrintToConsole(client,"%s",buffer);
}

float g_fDelayBackward;
float g_fDelayForward;
int g_iBeamsForward;
int g_iBeamsBackward;

// Draw survivor path for client, for duration in seconds
// backward: include backwards-going path.
// join_client: draw connection between client's origin and nearest point in survivor path.
// return true if request was queued. Beams are drawn later by OnFrameDraw.
// fail_hint -> print failure related hints and sounds
bool RequestGuide(int client, float duration = 5.0, bool backward = false, bool join_client = true, bool hint = true, bool fail_hint = true)
{
    if ( !IsValidClient(client) || IsFakeClient(client) ) return false;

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
    
    if (!PTG_Allowed())
    {
        if (hint && fail_hint)
        {
            RespondClientPreferredChannel(client, "[PTG] %t", "ptg_disabled");
            EmitSoundToClient(client,SOUND_DENY);
        }
        g_Requests[client].pending = false;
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
            g_Requests[client].pending = false;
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
            g_Requests[client].pending = false;
            return false;
        }
    }

    g_Requests[client].duration = duration;
    g_Requests[client].hint = hint;
    strcopy(g_Requests[client].CustomKeys,MAXCUSTOMKEYS,g_TempPrefs[client].CustomKeys);

    // Overrides
    if (whitelist)
        g_Requests[client].CustomKeys[5] = ' '; // disable sounds
    if (team==TEAM_SURVIVOR && L4D_SurvivorNearDeath(client))
        g_Requests[client].CustomKeys[1] = 's'; // force shake

    if (g_Requests[client].pending)
    {
        if (ProcessOrder.Length<=0) ProcessOrder.Push(client);
        if (hint && fail_hint) RespondClientPreferredChannel(client, "[PTG] %t", "ptg_wait");
        return false;
    }

    g_Requests[client].backward = backward;
    g_Requests[client].join_client = join_client;
    g_Requests[client].pending = true;
    ProcessOrder.Push(client);
    return true;
}

ArrayList i_candidates,i_explored;

// See if pos can be connected to a split inbetween two cells. return true on success
// Outputs pos_split, and sets correct i_forward (closest first green cell)
stock bool try_guide_cellsplit(float pos[3],float pos_split[3], int &i_forward)
{
    if (g_GuideCells.Length<=1) return false;
    
    if (i_candidates==null) i_candidates = new ArrayList();
    else i_candidates.Clear();
    
    if (i_explored==null) i_explored = new ArrayList();
    else i_explored.Clear();

    // Each index in i_candidates will be g_iBackward from which split is drawn towards i_forward
    if (g_iClosestFlow>=0)
    {
        if (g_iClosestFlow < (g_GuideCells.Length-1)) i_candidates.Push(g_iClosestFlow);
        if (g_iClosestFlow>0) i_candidates.Push(g_iClosestFlow-1);
        if (g_iClosestDist < 0) // search more
        {
            if (g_iClosestFlow < (g_GuideCells.Length-2)) i_candidates.Push(g_iClosestFlow+1);
            if (g_iClosestFlow>1) i_candidates.Push(g_iClosestFlow-2);
        }
    }
    if (g_iClosestDist>=0 && g_iClosestDist!=g_iClosestFlow)
    {
        if (g_iClosestDist < (g_GuideCells.Length-1)) i_candidates.Push(g_iClosestDist);
        if (g_iClosestDist>0) i_candidates.Push(g_iClosestDist-1);
        if (g_iClosestFlow < 0) // search more
        {
            if (g_iClosestDist < (g_GuideCells.Length-2)) i_candidates.Push(g_iClosestDist+1);
            if (g_iClosestDist>1) i_candidates.Push(g_iClosestDist-2);
        }
    }

    float dist;
    float best_dist = -1.0;
    static float pos_temp[3], pos_start[3], pos_end[3];
    int i_cell, i_forward_best;
    for (int i = 0; i < i_candidates.Length; i++)
    {
        i_cell = i_candidates.Get(i);
        if (i_explored.FindValue(i_cell)>=0) continue;
        i_explored.Push(i_cell);
        g_GuideCells.GetArray(i_cell,pos_start,3,2);
        dist = GetVectorDistance(pos,pos_start,true);
        if (best_dist<0.0 || dist<best_dist)
        {
            i_forward_best = i_cell+1; pos_split = pos_start;
            best_dist = dist;
            if (best_dist<=256.0) break; // if very close to client position, we found our answer
        }
        g_GuideCells.GetArray(i_cell+1,pos_end,3,2);
        dist = GetVectorDistance(pos,pos_end,true);
        if (best_dist<0.0 || dist<best_dist)
        {
            i_forward_best = i_cell+1+1; pos_split = pos_end;
            best_dist = dist;
            if (best_dist<=256.0) break; // if very close to client position, we found our answer
        }
        if (!project_forward(pos_start,pos_end,pos,pos_temp)) continue;
        dist = GetVectorDistance(pos,pos_temp,true);
        if (best_dist<0.0 || dist<best_dist)
        {
            i_forward_best = i_cell+1; pos_split = pos_temp;
            best_dist = dist;
            if (best_dist<=256.0) break; // if very close to client position, we found our answer
        }
    }
    if (best_dist>=0.0)
    {
        i_forward = i_forward_best;
        if (i_forward>=g_GuideCells.Length) i_forward = g_GuideCells.Length - 1;
        return true;
    }
    return false;
}

// Find closest guide cell for given flow value. 
// If check_LOS, wiggle cell forward/backward to improve LOS for given vector position
int get_flow_iStart(float flow, bool check_LOS = true, float pos[3])
{
    int i_start = g_GuideCells.Length-1;
    for (int i = 0; i < g_GuideCells.Length; i++)
    {
        if ( view_as<float>(g_GuideCells.Get(i,0)) >= flow )
        {
            i_start = i;
            break;
        }
    }
    if (check_LOS)
    {
        if ((i_start+1)<g_GuideCells.Length && cell_traversable(i_start+1,pos,_,250.0))
        {
            i_start += 1; // Move forward
        }
        else if (i_start>0 && !cell_traversable(i_start,pos) && cell_traversable(i_start-1,pos,_,250.0))
        {
            i_start -=1; // Move backward
        }
    }
    return i_start;
}

// Can flow be used to find a guide cell? Not when the stitched finale guide runs backwards in flow.
bool flow_usable(float flow)
{
    return flow>0.0 && flow<=g_fMaxFlow && ( !finale_stitched || !finale_backwards || (use_gauntlet_logic() && flow<g_fFlowRescueVehicle) );
}

// Closest guide cell to pos by distance. When flow can't be used.
int get_closest_iStart(float pos[3])
{
    static Cell cell;
    int i_start = 0;
    float best = -1.0;
    for (int i = 0; i < g_GuideCells.Length; i++)
    {
        g_GuideCells.GetArray(i,cell,sizeof(Cell));
        float dist = GetVectorDistance(pos,cell.center,true);
        if (best<0.0 || dist<best)
        {
            best = dist;
            i_start = i;
        }
    }
    return i_start;
}

ArrayList ConAdj, AdjNN, queue;

// Add beam to g_BeamQueue. Nothing reaches the client until SendBeams. Skip if distance squared is below min_dist_sq.
// Return number of queued beams.
int QueueBeam(float pos_start[3], float pos_end[3], bool backward = false, float min_dist_sq = -1.0)
{
    if (min_dist_sq>0.0 && GetVectorDistance(pos_start,pos_end,true)<min_dist_sq) return 0;
    static QueuedBeam beam;
    beam.start = pos_start;
    beam.end = pos_end;
    beam.backward = backward;
    g_BeamQueue.PushArray(beam);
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
    pos_bot = cell.center; pos_bot[2] -= 16.0;
    pos_top = cell.center; pos_top[2] += 16.0;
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
    static QueuedBeam beam;
    for (int i = 0; i < g_BeamQueue.Length; i++)
    {
        g_BeamQueue.GetArray(i,beam,sizeof(QueuedBeam));
        sent += DrawBeam(client,beam.start,beam.end,duration,beam.backward);
    }
    g_BeamQueue.Clear();
    return sent;
}

#define BEAM_SPEED 2000.0 // units per second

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
            g_fDelayBackward += travel_time;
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

        float start_width = 1.5;
        float amp = 0.0;
        
        int laser = g_iLaser;
        switch (g_Requests[client].CustomKeys[0])
        {
            case 'c':
            {
                if (g_iLaserCustom>0) laser = g_iLaserCustom;
            }
            case 'w':
            {
                if (g_iLaserWhite>0) laser = g_iLaserWhite;
            }
        }

        if (g_Requests[client].CustomKeys[1]=='s') amp = 1.0;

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

void Check_Guidable()
{
    gamemode_guidable = !L4D_IsSurvivalMode();
    if (gamemode_guidable && g_bL4D2) gamemode_guidable = !L4D2_IsScavengeMode();
    PTG_Allowed();
}

#define STAGE_NONE      0    // Prep not running
#define STAGE_PREP      1    // First frame of Prep
#define STAGE_COLLECT   2    // Get all ESCAPE_ROUTE, CHECKPOINT, PLAYER_START and RESCUE_VEHICLE navmeshes
#define STAGE_SORT      3    // Sort ESCAPE_ROUTE by flow
#define STAGE_FIX       4    // Clean up bad connections between navmeshes. Certified Valve Product Moment (TM)
#define STAGE_BUILD     5    // Build static g_GuideCells with continuity and line-of-sight.
#define STAGE_FINALE    6    // If there is RESCUE_VEHICLE
#define STAGE_VALIDATE  7    // Tighten connections between cells, remove cells with mutual LOS.
#define STAGE_END       8    // Guide ready.

int g_iPrepStage, g_iLoop;
float g_fFlowStart, g_fFlowCheckpoint, g_tFrameStart;
bool g_bFrameFirst; // first operation in GameFrame
ArrayList allAreas, all_cells, RescueVehicleCells;
bool g_bMissingStart, g_bMissingCheckpoint, g_bFoundStart, g_bFoundCheckpoint;
Address g_aNavStart, g_aNavCheckpoint, g_aNavRescueVehicle;

float g_fPrepTotalTime;
int g_iPrepFrames, g_iErased, g_iNavBlocked, g_iTotalCollected, g_iTighten;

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
int g_iDetourTeam;
float g_vDetourSplit[3]; // split point between two guide cells, used when g_iForward!=g_iBackward
bool g_bDrawTrace;       // true only while OnFrameDraw runs. TraceFilterStatic uses it with g_iDetourTeam.

#define DETOUR_LOS_RANGE 1000.0 // only trace LOS to the guide from walk positions this close to the chosen cell

// Start detour_join at navArea and pos. Call detour_step until it stops returning DETOUR_RUNNING.
void detour_begin(Address navArea, float pos[3], float flow, int team = TEAM_SURVIVOR)
{
    #if DEBUG>1
    LogMessage("detour_join %f", flow);
    #endif
    g_aDetourStart = navArea;
    g_vDetourStartPos = pos;
    float area_flow = L4D2Direct_GetTerrorNavAreaFlow(navArea);
    g_fDetourStartFlow = area_flow>=0.0 ? area_flow : flow; // for consistency
    g_iDetourTeam = team;
    if (ConAdj==null) ConAdj = new ArrayList(sizeof(NavConnection));
    if (AdjNN==null) AdjNN = new ArrayList(); // nearest neighbor explore for dips in flow when about to climb a ladder
    if (queue==null) queue = new ArrayList(3);
    // Start detour walking backwards first if applicable, only then walk do forward detour
    detour_restart(finale_stitched && finale_backwards && g_fDetourStartFlow>g_fFlowRescueVehicle);
}

// reverse: head down in flow for the rescue vehicle, otherwise up in flow.
void detour_restart(bool reverse)
{
    g_bDetourBackwards = reverse;
    g_fDetourTarget = reverse ? g_fFlowRescueVehicle : g_fMaxFlow;
    g_aDetourCurr = g_aDetourStart;
    g_vDetourCurr = g_vDetourStartPos;
    g_fDetourFlow = g_fDetourStartFlow;
    g_fDetourDFlow = FloatAbs(g_fDetourFlow-g_fDetourTarget);
    queue.Clear();
    queue.PushArray(g_vDetourStartPos);
    ResetExplored();
}

// returns DETOUR_*. On DETOUR_SUCCESS, sets g_iStart, g_iForward, g_iBackward and g_vDetourSplit.
int detour_step()
{
    float flow_temp, flow_best, d_flow_temp, d_flow_best, dz, dz_best;
    static float pos_temp[3], pos_best[3], pos_from[3];
    Address navArea_best;
    static Cell cell;
    static NavConnection nav_connection;
    int i, i_found;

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

        bool found = false;
        bool success = false;
        bool best_steep = false;
        flow_best = g_fDetourFlow;
        d_flow_best = g_fDetourDFlow;
        int count = GetNavConnections(g_aDetourCurr,ConAdj,g_iDetourTeam,true,true,true,CON_KEEP_FORWARD);
        bool walls = hit_infected_walls();
        if (walls)
        {
            L4D_GetNavAreaCenter(g_aDetourCurr,pos_from);
            LiftFromGround(pos_from,false);
        }
        for (i = 0; i < count; i++)
        {
            ConAdj.GetArray(i,nav_connection,sizeof(NavConnection));
            if (nav_connection.navArea == Address_Null || nav_connection.connectiontype <= CONNECTED_NOT) continue;
            if (nav_connection.navArea == g_aDetourCurr) continue;
            if (IsExplored(nav_connection.navArea)) continue;
            if (blocked_available && L4D_NavArea_IsBlocked(nav_connection.navArea,g_iDetourTeam,true)) continue;
            flow_temp =  L4D2Direct_GetTerrorNavAreaFlow(nav_connection.navArea);
            d_flow_temp = FloatAbs(flow_temp-g_fDetourTarget);
            #if DEBUG>1
                LogMessage("detour_join %d %.1f try %d %d %.1f", g_aDetourCurr, g_fDetourFlow, nav_connection.connectiontype, nav_connection.navArea, flow_temp);
            #endif
            int count2 = navArea_ladder_navAreas(nav_connection.navArea,AdjNN,g_iDetourTeam); // ladder intervention. flow dips when stepping onto ladder navmeshes...
            for (int i2 = 0; i2 < count2; i2++)
            {
                Address adjArea = AdjNN.Get(i2);
                if (adjArea == Address_Null || adjArea == g_aDetourCurr || adjArea == nav_connection.navArea) continue;
                float new_flow = L4D2Direct_GetTerrorNavAreaFlow(adjArea);
                float new_d_flow = FloatAbs(new_flow-g_fDetourTarget);
                if (new_d_flow<d_flow_temp)
                {
                    #if DEBUG>1
                    LogMessage("Ladder intervention %.1f -> %.1f", flow_temp, new_flow);
                    #endif
                    d_flow_temp = new_d_flow;
                }
            }
            if (d_flow_temp>g_fDetourDFlow) continue;
            L4D_GetNavAreaCenter(nav_connection.navArea,pos_temp); LiftFromGround(pos_temp,false);
            dz = pos_temp[2] - g_vDetourCurr[2];
            bool steep = nav_connection.connectiontype == CONNECTED_ADJACENT && nav_too_steep(g_aDetourCurr,nav_connection.navArea);
            bool reaches_goal;
            if (found && steep)
            {
                if (!best_steep || dz>dz_best)
                {
                    #if DEBUG>1
                    LogMessage("detour_join steep or dz skip");
                    #endif
                    continue; // prefer to go down than up
                }
            }
            else if (!steep)
            {
                int spawnAttrs = L4D_GetNavArea_SpawnAttributes(nav_connection.navArea);
                reaches_goal = (!g_bDetourBackwards && escape_route_in_guide() && spawnAttrs & NAV_SPAWN_ESCAPE_ROUTE) || (finale_stitched && spawnAttrs & NAV_SPAWN_RESCUE_VEHICLE);
            }
            if ( reaches_goal || d_flow_temp<=d_flow_best || (best_steep && d_flow_temp<=g_fDetourDFlow ) )
            {
                if (walls && nav_connection.connectiontype==CONNECTED_ADJACENT && infected_wall_between(pos_from,pos_temp)) continue; // only infected can break through
                success = reaches_goal;
                flow_best = flow_temp;
                d_flow_best = d_flow_temp;
                navArea_best = nav_connection.navArea;
                pos_best = pos_temp;
                found = true;
                best_steep = steep;
                dz_best = dz;
                if (success) break;
            }
        }

        if (!found) // Try searching for unconnected ladders in vicinity
        {
            if (try_ladder(g_fDetourFlow,g_vDetourCurr,cell,!g_bDetourBackwards))
            {
                found = true;
                flow_best = cell.flow;
                d_flow_best = FloatAbs(flow_best-g_fDetourTarget);
                navArea_best = cell.navArea;
                pos_best = cell.center;
            }
        }

        if (!found) // nowhere to go
        {
            if (!g_bDetourBackwards) return DETOUR_FAIL;
            #if DEBUG>1
            LogMessage("detour_join reverse walk failed, walking forward in flow");
            #endif
            detour_restart(false);
            continue;
        }

        #if DEBUG>1
        LogMessage("detour_join found %d %.1f -> %d %.1f", g_aDetourCurr, g_fDetourFlow, navArea_best, flow_best);
        #endif
        detour_add_waypoint(pos_best); // also moves g_vDetourCurr to pos_best
        g_aDetourCurr = navArea_best;
        g_fDetourFlow = flow_best;
        g_fDetourDFlow = d_flow_best;

        i_found = g_GuideCells.FindValue(navArea_best,1);
        if (!success)
        {
            success = i_found>=0;
            if (!success)
            {
                success = !g_bDetourBackwards && queue.Length >= g_hCvarMax.IntValue;
                if (!success)
                {
                    int spawnAttrs = L4D_GetNavArea_SpawnAttributes(g_aDetourCurr);
                    success = (!g_bDetourBackwards && escape_route_in_guide() && spawnAttrs & NAV_SPAWN_ESCAPE_ROUTE) || (finale_stitched && spawnAttrs & NAV_SPAWN_RESCUE_VEHICLE);
                }
            }
        }
        if (success) return detour_finish(i_found);
        int i_los = flow_usable(g_fDetourFlow) ? get_flow_iStart(g_fDetourFlow,false,g_vDetourCurr) : get_closest_iStart(g_vDetourCurr);
        if ( (i_los+1)<g_GuideCells.Length && cell_traversable(i_los+1,g_vDetourCurr,_,DETOUR_LOS_RANGE)) return detour_finish(i_los+1);
        if (cell_traversable(i_los,g_vDetourCurr,_,DETOUR_LOS_RANGE))                                     return detour_finish(i_los);
        if ( (i_los-1)>=0 && cell_traversable(i_los-1,g_vDetourCurr,_,DETOUR_LOS_RANGE))                  return detour_finish(i_los-1);
    }
    return DETOUR_FAIL;
}

// The walk ends at g_vDetourCurr: pick the guide cell to join (i_cell if already known, else by flow or distance)
// and set g_iStart, g_iForward, g_iBackward and g_vDetourSplit. Returns DETOUR_SUCCESS.
int detour_finish(int i_cell)
{
    static float pos_end[3];
    static Cell cell;
    if (i_cell>=0) g_iStart = i_cell;
    else if (flow_usable(g_fDetourFlow)) g_iStart = get_flow_iStart(g_fDetourFlow,true,g_vDetourCurr);
    else g_iStart = get_closest_iStart(g_vDetourCurr); // finale guide runs backwards in flow
    g_iStart = enforce_integer_length(g_iStart,g_GuideCells.Length);
    g_iClosestFlow = g_iStart;
    g_iClosestDist = g_iStart;
    if (i_cell<0 && try_guide_cellsplit(g_vDetourCurr,g_vDetourSplit,g_iForward) && twopos_traversable(g_vDetourCurr,g_vDetourSplit))
    {
        g_iForward = enforce_integer_length(g_iForward,g_GuideCells.Length);
        g_iBackward = g_iForward>0 ? g_iForward-1 : 0;
        g_iStart = g_iForward;
    }
    else
    {
        g_iForward = g_iStart; g_iBackward = g_iStart;
    }
    #if DEBUG>1
    LogMessage("detour_join success flow %f i_forward %d i_backward %d", g_fDetourFlow, g_iForward, g_iBackward);
    #endif
    if (g_iBackward==g_iForward)
    {
        g_GuideCells.GetArray(g_iForward,cell,sizeof(Cell));
        pos_end = cell.center;
    }
    else pos_end = g_vDetourSplit;
    detour_trim(pos_end);
    return DETOUR_SUCCESS;
}

// Queue detour beams (always green)
int DrawQueueDetour(int client)
{
    static float pos_curr[3], pos_temp[3];
    int beams = 0;
    int max = g_hCvarMax.IntValue;
    queue.GetArray(0,pos_curr,3);
    for (int i = 1; i < queue.Length; i++)
    {
        queue.GetArray(i,pos_temp,3);
        beams += QueueBeam(pos_curr,pos_temp);
        pos_curr = pos_temp;
        if (beams>=max) break;
    }
    if (beams<max)
    {
        if (g_iForward==g_iBackward) beams += QueueBeamToCell(client,pos_curr,g_iForward);
        else
        {
            beams += QueueBeam(pos_curr,g_vDetourSplit);
            beams += QueueBeamToCell(client,g_vDetourSplit,g_iForward,_,1.0);
            if (g_Requests[client].backward && g_iBackward>=0) beams += QueueBeamToCell(client,g_vDetourSplit,g_iBackward,true,1.0);
        }
    }
    #if DEBUG
    LogMessage("detour_join %d beams", beams);
    #endif
    return beams;
}

// Append pos to the detour path with basic LOS rescue. Moves g_vDetourCurr to pos.
void detour_add_waypoint(float pos[3])
{
    static float pos_lifted[3], pos_mid[3], pos_last[3];
    MoveAboveWater(pos,_,true);
    bool LOS = twopos_traversable(g_vDetourCurr,pos);
    if (!LOS)
    {
        pos_lifted = pos;
        LiftFromGround(pos_lifted,false);
        LOS = twopos_traversable(g_vDetourCurr,pos_lifted);
        if (LOS) pos = pos_lifted;
    }
    if (!LOS)
    {
        if (LOS_rescue_cheap(g_vDetourCurr,pos,pos_mid)) queue.PushArray(pos_mid);
        else if (queue.Length == 1) // Try nav center of client origin
        {
            L4D_GetNavAreaCenter(g_aDetourStart,pos_mid);
            LiftFromGround(pos_mid,true,true);
            if (twopos_traversable(g_vDetourCurr,pos_mid) && twopos_traversable(pos,pos_mid)) queue.PushArray(pos_mid);
        }
        queue.PushArray(pos);
    }
    else if (queue.Length>1)
    {
        queue.GetArray(queue.Length-2,pos_last,3);
        if (twopos_traversable(pos,pos_last) && midpoint_valid_ground(pos_last,pos)) queue.SetArray(queue.Length-1,pos,3);
        else queue.PushArray(pos);
    }
    else queue.PushArray(pos);
    g_vDetourCurr = pos;
}

// Drop the last waypoint if the one before it can already see pos_end.
void detour_trim(float pos_end[3])
{
    static float pos_last[3];
    if (queue.Length<=1 || !twopos_traversable(g_vDetourCurr,pos_end)) return;
    queue.GetArray(queue.Length-2,pos_last,3);
    if (twopos_traversable(pos_last,pos_end)) queue.Erase(queue.Length-1);
}

// Figure out where client is relative to static guide. Explore navmesh if they don't have LOS with static guide.
void DrawPrepare(int client)
{
    g_iDrawClient = client;
    g_bDrawDetour = false;
    g_bStartPoleDrawn = false;
    g_bEndPoleDrawn = false;

    bool backward = g_Requests[client].backward;
    bool join_client = g_Requests[client].join_client;
    int team = GetClientTeam(client);
    g_iDetourTeam = team;
    bool alive = IsPlayerAlive(client);

    static float last_pos[3], origin[3];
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

    GetEntPropVector(target, Prop_Send, "m_vecOrigin", origin);
    float flow = L4D_GetFlowFromPoint(origin);

    g_iStart = -1;
    g_iClosestFlow = -1;
    g_iClosestDist = -1;

    Address navArea = L4D_GetNearestNavArea(origin,500.0,true,alive,false,TEAM_SURVIVOR);
    if (navArea != Address_Null)
    {
        g_iClosestFlow = g_GuideCells.FindValue(navArea,1);
        g_iStart = g_iClosestFlow;
        if (flow<=0.0)
        {
            L4D_GetNavAreaCenter(navArea,last_pos);
            flow = L4D_GetFlowFromPoint(last_pos);
        }
    }
    g_fRequestFlow = flow;

    last_pos = origin;
    if (alive || !self_origin) LiftFromGround(last_pos,false);
    if (alive)
    {
        switch (GetEntProp(target, Prop_Send, "m_nWaterLevel"))
        {
            case 1: last_pos[2] += 16.0;
            case 2: last_pos[2] += 32.0;
        }
    }
    else if (self_origin) last_pos[2] -= 16.0; // origin is client eye pos

    static Cell cell;

    bool use_flow = flow_usable(flow);

    if (g_iStart<0) // if we aren't standing on a guide cell, search all guide cells.
    {
        float min_dist = -1.0;
        float min_dist_flow = -1.0;
        float dist, dist_flow;
        for (int i = 0; i < g_GuideCells.Length; i++)
        {
            g_GuideCells.GetArray(i,cell,sizeof(Cell));
            bool end = true;
            if (min_dist<0.0 || min_dist>256.0) // end if very close cell already found
            {
                end = false;
                dist = GetVectorDistance(last_pos,cell.center,true);
                if (min_dist<0.0 || dist<min_dist)
                {
                    min_dist = dist;
                    g_iClosestDist = i;
                }
            }
            if (use_flow && min_dist_flow!=0.0) // exact flow match means we found the cell already
            {
                end = false;
                dist_flow = FloatAbs(cell.flow - flow);
                if (min_dist_flow<0.0 || dist_flow<min_dist_flow)
                {
                    min_dist_flow = dist_flow;
                    g_iClosestFlow = i;
                }
            }
            if (end) break;
        }
    }

    if (g_iClosestFlow==g_iClosestDist)
    {
        g_iClosestFlow = -1;
        g_iStart = g_iClosestDist;
    }
    else
    {
        g_iStart = (g_iClosestFlow>=0) ? g_iClosestFlow : g_iClosestDist;
    }
    g_iForward = g_iStart;
    g_iBackward = g_iStart;

    // Try cell splitting technique first. If it fails try usual LOS adjustments
    static float pos_split[3];
    bool LOS = false;
    bool found_split = try_guide_cellsplit(last_pos,pos_split,g_iForward) && twopos_traversable(last_pos,pos_split);
    if (found_split)
    {
        g_iBackward = g_iForward>0 ? g_iForward-1 : 0;
        if (join_client) QueueBeam(last_pos,pos_split,_,256.0);
        QueueBeamToCell(client,pos_split,g_iForward,_,1.0);
        if (backward && g_iBackward>=0) QueueBeamToCell(client,pos_split,g_iBackward,true,1.0);
        last_pos = pos_split;
        LOS = true;
        g_iStart = g_iForward;
    }

    if (!LOS) LOS = cell_traversable(g_iStart,last_pos);

    // Try starting at a more reasonable position with LOS
    if (!found_split)
    {
        if ( (join_client || !LOS) && (g_iStart+1)<g_GuideCells.Length && cell_traversable(g_iStart+1,last_pos,_,250.0))
        {
            g_iStart += 1; // Move forward
            LOS = true;
        }
        else if (g_iStart>0 && !LOS && cell_traversable(g_iStart-1,last_pos,_,250.0))
        {
            g_iStart -=1; // Move backward
            LOS = true;
        }
        g_iForward = g_iStart;
        g_iBackward = g_iStart;
    }

    g_bDrawSplit = found_split;
    g_vDrawPos = last_pos;

    if (join_client && !LOS && navArea!=Address_Null) // No LOS to static guide. Try detour search
    {
        detour_begin(navArea,last_pos,flow,team);
        g_bDrawDetour = true;
    }
}

// Queue the rest of client's path: a direct join beam if there was no detour, then guide cells forward (and backward) up to the beam limit.
void DrawQueueEnd(int client, bool detoured)
{
    int max = g_hCvarMax.IntValue;
    bool backward = g_Requests[client].backward;

    if (g_Requests[client].join_client && !detoured && !g_bDrawSplit) // Connect client straight to starting cell
    {
        static Cell cell;
        g_GuideCells.GetArray(g_iForward,cell,sizeof(Cell));
        if (GetVectorDistance(g_vDrawPos,cell.center,true)>=256.0) QueueBeamToCell(client,g_vDrawPos,g_iForward);
    }

    if (g_BeamQueue.Length>=max) return; // detour_join may have hit beam limit

    static float pos_forward[3], pos_backward[3];
    g_GuideCells.GetArray(g_iForward,pos_forward,3,2);
    g_GuideCells.GetArray(g_iBackward,pos_backward,3,2);
    QueueEnd(client,g_iForward);
    if (backward) QueueEnd(client,g_iBackward);
    bool end = false;
    while (!end && g_BeamQueue.Length<max)
    {
        end = true;
        if ((g_iForward+1)<g_GuideCells.Length)
        {
            g_iForward += 1;
            QueueBeamToCell(client,pos_forward,g_iForward,_,5.0,pos_forward);
            end = false;
            if (g_BeamQueue.Length>=max) break;
        }
        if (backward && g_iBackward>0)
        {
            g_iBackward -= 1;
            QueueBeamToCell(client,pos_backward,g_iBackward,true,5.0,pos_backward);
            end = false;
        }
    }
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

bool frame_budget_exceeded()
{
    if (g_hCvarBudget.FloatValue <= 0.0) return false;
    return (GetEngineTime()-g_tFrameStart)*1000.0 >= g_hCvarBudget.FloatValue;
}

// Fired every OnGameFrame()
stock void ProcessPTG()
{
    if (!PTG_Allowed()) return;
    if (!PrepBusy() && ProcessOrder.Length<=0) return;
    g_tFrameStart = GetEngineTime();
    g_bFrameFirst = true;
    g_bDrawTrace = false;
    if (!guide_ready)
    {
        if (!PrepBusy()) Guide_Prep();
        if (PrepBusy())
        {
            g_iPrepFrames += 1;
            OnFramePrep();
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
    if (g_BeamQueue==null) g_BeamQueue = new ArrayList(sizeof(QueuedBeam));
    int client;
    while (ProcessOrder!=null && ProcessOrder.Length>0)
    {
        client = ProcessOrder.Get(0);
        if (!g_Requests[client].pending || !IsValidClient(client) || IsFakeClient(client)) // drop stale request
        {
            g_Requests[client].pending = false;
            ProcessOrder.Erase(0);
            if (client==g_iDrawClient) ResetDraw();
            continue;
        }
        
        if (client==g_iDrawClient && ++g_iDrawFrames>DRAW_MAX_FRAMES)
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
            if (status==DETOUR_SUCCESS) detoured = DrawQueueDetour(client)>0;
        }

        DrawQueueEnd(client,detoured);

        // All beams ready. Remove request from queue first, then send everything at once.
        ProcessOrder.Erase(0);
        g_Requests[client].pending = false;
        float duration = g_Requests[client].duration;
        g_Requests[client].duration = -1.0; // request satisfied (Guide_All_Clients will use client prefs)
        beams_cooldown_update(client,duration);
        int beams = SendBeams(client,duration);
        ResetDraw();

        if (beams<=0) continue;

        #if DEBUG
        LogMessage("RequestGuide: client %d flow %f beams %d g_iStart %d", client, g_fRequestFlow, beams, g_iStart);
        #endif

        if (g_Requests[client].hint) PrintGuideHint(client);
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

ArrayList explored_finale;

#define VALIDATE 1

// Perform pre calculations
void OnFramePrep()
{
    static float pos[3];
    float flow;
    static Cell cell, cell_before, cell_after;
    Address navArea;
    bool budget_spent = false; // same variable for all stages
    if (g_iPrepFrames>=2000)
    {
        static char mapName[PLATFORM_MAX_PATH];
        GetCurrentMap(mapName,PLATFORM_MAX_PATH);
        LogMessage("map %s stage %d failed after %d frames. Please report any exceptions to plugin authors.", mapName, g_iPrepStage, g_iPrepFrames);
        Guide_Cleanup();
        g_bMapFail = true;
        return;
    }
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
                if (!navArea) continue;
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
                    
                    int i_found = all_cells.FindValue(flow,0);
                    if (i_found>=0)
                    {
                        #if DEBUG
                        LogMessage("STAGE_COLLECT WARNING: %d flow %f identical to %d", g_iLoop, flow, i_found);
                        #endif
                        continue; // if identical flow exists, ignore this cell
                    }
                    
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
            g_GuideCells.PushArray(cell);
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
                    float max_guide_flow = view_as<float>(g_GuideCells.Get(g_GuideCells.Length-1,0));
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
                        if (nav_connection.navArea == Address_Null || nav_connection.connectiontype <= CONNECTED_NOT) continue;
                        if (nav_connection.navArea == navArea_curr) continue;
                        if (blocked_available && L4D_NavArea_IsBlocked(nav_connection.navArea,TEAM_SURVIVOR,true)) continue;
                        if (explored_finale.FindValue(nav_connection.navArea)>=0) continue;
                        explored_finale.Push(nav_connection.navArea);
                        flow_temp = L4D2Direct_GetTerrorNavAreaFlow(nav_connection.navArea);
                        #if DEBUG>1
                            LogMessage("STAGE_FINALE (%d %.1f) try %d %d %.1f", navArea_curr, flow_curr, nav_connection.connectiontype, nav_connection.navArea, flow_temp);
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
                        L4D_GetNavAreaCenter(nav_connection.navArea,pos_temp);
                        LiftFromGround(pos_temp,false);
                        dz = pos_curr[2] - pos_temp[2];
                        bool steep = dz>0.0 && nav_connection.connectiontype == CONNECTED_ADJACENT && nav_too_steep(nav_connection.navArea,navArea_curr);
                        if (found && steep)
                        {
                            if (!best_steep || dz>dz_best) continue; // prefer to go down than up
                            //if (!best_steep) continue; // prefer to go down than up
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
                    
                    if (!found)
                    {
                        if (try_ladder(flow_curr,pos_curr,cell,finale_backwards))
                        {
                            found = true;
                            flow_best = cell.flow;
                            navArea_best = cell.navArea;
                            pos_best = cell.center;
                        }
                    }

                    if (found)
                    {
                        MoveAboveWater(pos_best);
                        pos_curr = pos_best;
                        navArea_curr = navArea_best;
                        flow_curr = flow_best;
                        cell.flow = flow_curr;
                        cell.navArea = navArea_curr;
                        cell.center = pos_curr;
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
                    if (!finale_stitched && should_stitch_finale()) stitch_finale();
                }
            }
            g_iLoop = 1;
        }
        case STAGE_VALIDATE:
        {
            #if VALIDATE>0
            if (g_GuideCells != null && g_GuideCells.Length>2)
            {
                while (g_iLoop<(g_GuideCells.Length-1))
                {
                    if (!g_bFrameFirst && frame_budget_exceeded()) { budget_spent = true; break; }
                    g_bFrameFirst = false;
                    g_GuideCells.GetArray(g_iLoop+1,cell_after,sizeof(Cell));
                    g_GuideCells.GetArray(g_iLoop,cell,sizeof(Cell));
                    g_GuideCells.GetArray(g_iLoop-1,cell_before,sizeof(Cell));

                    if ( twopos_traversable(cell_before.center,cell_after.center) &&
                         triple_valid_ground(cell_before.center,cell_after.center) &&
                         twopos_traversable(cell_before.center,cell.center,_,_,false) &&
                         twopos_traversable(cell.center,cell_after.center,_,_,false) )
                    {
                        g_GuideCells.Erase(g_iLoop); // Erase cells with guaranteed mutual LOS
                        g_iErased += 1;
                        if (g_iLoop>1) g_iLoop -= 1;
                        continue;
                    }
                    
                    if (g_iTighten<(g_GuideCells.Length*10) && !vecdiff_too_steep(cell_before.center,cell.center)) // Prevent 0-budget server hang
                    {
                        if (project_forward(cell_before.center,cell.center,cell_after.center,pos) && valid_ground(pos) && twopos_traversable(pos,cell_before.center) && twopos_traversable(pos,cell_after.center))
                        {
                            cell.center = pos; // Tighten connection
                            g_GuideCells.SetArray(g_iLoop,cell,sizeof(Cell));
                            g_iTighten += 1;
                            if (g_iLoop>1) g_iLoop -= 1;
                            continue;
                        }
                        if (project_forward(cell.center,cell_after.center,cell_before.center,pos) && valid_ground(pos) && twopos_traversable(pos,cell_before.center) && twopos_traversable(pos,cell_after.center))
                        {
                            cell.center = pos; // Tighten connection
                            g_GuideCells.SetArray(g_iLoop,cell,sizeof(Cell));
                            g_iTighten += 1;
                            if (g_iLoop>1) g_iLoop -= 1;
                            continue;
                        }
                        else
                        {
                            get_midpoint(cell_before.center,cell.center,pos);
                            if (valid_ground(pos) && twopos_traversable(pos,cell_before.center) && twopos_traversable(pos,cell_after.center))
                            {
                                cell.center = pos; // Tighten connection
                                g_GuideCells.SetArray(g_iLoop,cell,sizeof(Cell));
                                g_iTighten += 1;
                            }
                        }
                    }
                    #if DEBUG>2
                        LogMessage("%d %f", g_iLoop, cell.flow);
                    #endif
                    g_iLoop += 1;
                }
            }
            #endif
        }
        default:
        {
            
        }
    }
    
    if (!budget_spent) g_iPrepStage += 1;

    if (PrepBusy())
    {
        if (budget_spent || frame_budget_exceeded())
        {
            float dt = (GetEngineTime()-g_tFrameStart);
            g_fPrepTotalTime += dt;
        }
        else
        {
            OnFramePrep();
        }
        return;
    }

    if (!g_GuideCells || g_GuideCells.Length<=0)
    {
        Guide_Cleanup();
        g_bMapFail = true;
        return;
    }

    guide_ready = true;
    if (finale && !finale_stitched && should_stitch_finale()) stitch_finale(); 
    beams_cooldown_reset(); // reset cooldowns but not requests to draw
    delete allAreas;
    delete all_cells;
    g_fPrepTotalTime += (GetEngineTime()-g_tFrameStart);
    LogMessage("%d cells: %d collected %d erased %d tighten %d blocked (%f ms %d frames)",
    g_GuideCells.Length, g_iTotalCollected, g_iErased, g_iTighten, g_iNavBlocked, g_fPrepTotalTime*1000.0, g_iPrepFrames);
    if (finale && finale_stitched && finale_rescue && g_hCvarFinaleAuto.BoolValue) Guide_All_Clients();
}

// Look for closest survivor ladder manually, very expensive. Output cell_ladder
stock bool try_ladder(float flow_curr,float pos_curr[3],Cell cell_ladder,bool flow_increasing = true)
{
    if (elevator_available) return false; // ladder native already tried
    int entity = INVALID_ENT_REFERENCE;
    int closest = -1;
    static float mins[3],maxs[3],pos_temp[3],pos_best[3],origin[3];
    float best_dist = -1.0;
    float flow_best = -1.0;
    float flow_temp;
    bool found = false;
    Address navArea_best;
    while ((entity = FindEntityByClassname(entity, "func_simpleladder")) != INVALID_ENT_REFERENCE)
    {
        int team = GetEntProp(entity, Prop_Send, "m_iTeamNum");
        if (team!=0 && team!=TEAM_SURVIVOR) continue;
        GetEntPropVector(entity, Prop_Data, "m_vecAbsOrigin", origin);
        GetEntPropVector(entity, Prop_Send, "m_vecMaxs", maxs); AddVectors(origin,maxs,maxs);
        float dist = GetVectorDistance(pos_curr,maxs,true);
        if (best_dist<0.0 || dist<best_dist)
        {
            closest = entity;
            best_dist = dist;
        }
        GetEntPropVector(entity, Prop_Send, "m_vecMins", mins); AddVectors(origin,mins,mins);
        dist = GetVectorDistance(pos_curr,mins,true);
        if (best_dist<0.0 || dist<best_dist)
        {
            closest = entity;
            best_dist = dist;
        }
    }
    if (closest>0 && best_dist<100000.0)
    {
        //LogMessage("Found survivor ladder %d %f", closest, best_dist);
        flow_best = flow_curr;
        for (int i_nav = 0; i_nav < 2; i_nav++)
        {
            if (i_nav==0) GetEntPropVector(closest, Prop_Send, "m_vecMaxs", pos_temp);
            else GetEntPropVector(closest, Prop_Send, "m_vecMins", pos_temp);
            GetEntPropVector(closest, Prop_Data, "m_vecAbsOrigin", origin);
            AddVectors(origin,pos_temp,pos_temp);
            Address adjArea = L4D_GetNearestNavArea(pos_temp,500.0,true,false,false,TEAM_SURVIVOR);
            if (adjArea == Address_Null) continue;
            flow_temp = L4D2Direct_GetTerrorNavAreaFlow(adjArea);
            switch (flow_increasing)
            {
                case true: { if (flow_temp<=flow_best) continue; }
                default: { if (flow_temp>=flow_best) continue; }
            }
            //L4D_GetNavAreaCenter(adjArea,pos_temp);
            LiftFromGround(pos_temp,false);
            flow_best = flow_temp;
            navArea_best = adjArea;
            pos_best = pos_temp;
            found = true;
        }
    }
    if (found)
    {
        cell_ladder.flow = flow_best;
        cell_ladder.navArea = navArea_best;
        cell_ladder.center = pos_best;
        return true;
    }
    return false;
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

void stitch_finale()
{
    if (!enable || finale_stitched) return;
    if (g_GuideCells == null || g_GuideCells.Length<=0 || RescueVehicleCells == null || RescueVehicleCells.Length<=0) return;
    ResetDraw(); // guide cells are about to change, restart any beams being prepared
    static Cell cell, cell2;
    g_GuideCells.GetArray(g_GuideCells.Length-1,cell2,sizeof(Cell));

    #if DEBUG
    int erased = 0;
    #endif

    int i_finale_cut = -1; // which guide cell meets with rescue
    int i_finale_cut_rescue = -1; // which rescue cell meets with guide
    g_iLoop = 0;
    while (g_iLoop>=0 && g_iLoop<=(RescueVehicleCells.Length-1))
    {
        RescueVehicleCells.GetArray(g_iLoop,cell,sizeof(Cell));
        if ( g_iLoop==0 && cells_almost_identical(cell,cell2) )
        {
            g_GuideCells.PushArray(cell,sizeof(Cell));
            finale_backwards = false;
            finale_stitched = true;
            #if DEBUG
            LogMessage("Rescue zone is close to last guide cell. Added 1 cell.");
            #endif
            return;
        }
        if (cell.navArea != Address_Null)
        {
            i_finale_cut = g_GuideCells.FindValue(cell.navArea,1);
            if (i_finale_cut>=0)
            {
                i_finale_cut_rescue = g_iLoop;
                break;
            }
        }
        g_iLoop += 1;
    }

    bool cut_applied = false;

    if ( (!finale_backwards || use_gauntlet_logic()) && i_finale_cut_rescue>=0 && i_finale_cut>0)
    {
        // keep g_GuideCells up to i_finale_cut. keep i_finale_cut
        g_GuideCells.Resize(i_finale_cut+1);
        // keep RescueVehicleCells up to i_finale_cut_rescue. don't keep i_finale_cut_rescue
        RescueVehicleCells.Resize(i_finale_cut_rescue);
        #if DEBUG
        LogMessage("Finale resize g_GuideCells %d RescueVehicleCells %d", i_finale_cut+1, i_finale_cut_rescue);
        #endif
        cut_applied = true;
    }

    if (!finale_backwards) // simplest case. extend guide cells to escape vehicle
    {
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
                    if (view_as<float>(g_GuideCells.Get(g_iLoop,0))>=g_fFlowRescueVehicle)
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
}

// i_start is where the disconnected navmesh is. i_start-1 should be a good navarea.
ArrayList cells_explore;
#define STITCH_GAP_OK 2 // how many cells ahead to check for further disjointed navAreas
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
            if (nav_connection.navArea == Address_Null || nav_connection.connectiontype <= CONNECTED_NOT) continue;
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
            LiftFromGround(pos_temp,false);
            dz = pos_temp[2] - pos_curr[2];
            bool steep = nav_connection.connectiontype == CONNECTED_ADJACENT && nav_too_steep(navArea_curr,nav_connection.navArea);
            if (found && steep)
            {
                if (!best_steep || dz>dz_best) continue; // prefer to go down than up
            }
            else if (!steep)
            {
                i_end = cells.FindValue(nav_connection.navArea,1);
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
        
        if (found)
        {
            MoveAboveWater(pos_best);
            cell.flow = flow_best;
            cell.navArea = navArea_best;
            cell.center = pos_best;
        }
        else found = try_ladder(flow_curr,pos_curr,cell);
        if (!found) break;

        pos_curr = cell.center;
        navArea_curr = cell.navArea;
        flow_curr = cell.flow;
        #if DEBUG>1
        LogMessage("explore_stitch %d found %f", i_start, flow_best);
        #endif
        cells_explore.PushArray(cell,sizeof(Cell));
        if (!success) i_end = cells.FindValue(navArea_curr,1);
        if (i_end>=0)
        {
            //if (i_end<i_start) break; // fail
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
    if (cells.Length<1) // no shortcuts available
    {
        cells.PushArray(cell);
        return;
    }
    static Cell cell_prev, cell_prev2;
    cells.GetArray(cells.Length-1,cell_prev,sizeof(Cell)); // last cell

    if (check_ladder) // Add ladder attachment points
    {
        int ladder = ladder_from_to(cell_prev.navArea,cell.navArea); // won't return anything if l4dhooks is not updated
        if (ladder>0)
        {
            static float origin[3],pos1[3],pos2[3];
            GetEntPropVector(ladder, Prop_Data, "m_vecAbsOrigin", origin);
            GetEntPropVector(ladder, Prop_Send, "m_vecMaxs", pos1);
            GetEntPropVector(ladder, Prop_Send, "m_vecMins", pos2);
            AddVectors(origin,pos1,pos1);
            AddVectors(origin,pos2,pos2);
            SortTwoVectorsClosest(cell_prev.center,pos1,pos2);
            if (!navmesh_xy_too_far(cell_prev.navArea,pos1) && !navmesh_xy_too_far(cell.navArea,pos2))
            {
                navmesh_clip(cell_prev.navArea,pos1); LiftFromGround(pos1);
                navmesh_clip(cell.navArea,pos2); LiftFromGround(pos2);

                static Cell cell_ladder;
                
                cell_ladder = cell_prev;
                cell_ladder.center = pos1;
                guide_add_cell(cells,cell_ladder,false);
                //cells.PushArray(cell_ladder);

                if (!twopos_traversable(pos1,pos2))
                {
                    pos1[2] = pos2[2];
                    cell_ladder = cell_prev;
                    cell_ladder.center = pos1;
                    cells.PushArray(cell_ladder);
                }
                
                cell_ladder = cell;
                cell_ladder.center = pos2;
                guide_add_cell(cells,cell_ladder,false);
                //cells.PushArray(cell_ladder);
                cells.PushArray(cell);
                return;
            }
        }
    }
    
    bool prev2 = cells.Length>=2;
    if (prev2) cells.GetArray(cells.Length-2,cell_prev2,sizeof(Cell));

    bool LOS = twopos_traversable(cell.center,cell_prev.center);
    if (!LOS)
    {
        // Try opposing-navmesh-clip-method
        if (elevator_available && cell.navArea!=Address_Null && cell_prev.navArea!=Address_Null)
        {
            static Cell cell_after_prev,cell_before_new;
            cell_after_prev = cell_prev;
            navmesh_clip(cell.navArea,cell_after_prev.center,false); // move into edge of new navmesh, no GetZ
            navmesh_clip(cell_prev.navArea,cell_after_prev.center); // clip back into old navmesh
            LiftFromGround(cell_after_prev.center);
            if (twopos_traversable(cell_prev.center,cell_after_prev.center))
            {
                cell_before_new = cell;
                navmesh_clip(cell_prev.navArea,cell_before_new.center,false);
                navmesh_clip(cell.navArea,cell_before_new.center);
                LiftFromGround(cell_before_new.center);
                if (twopos_traversable(cell_after_prev.center,cell_before_new.center) && twopos_traversable(cell_before_new.center,cell.center))
                {
                    cells.PushArray(cell_after_prev);
                    cells.PushArray(cell_before_new);
                    cells.PushArray(cell);
                    return;
                }
            }
        }

        // Try lifting cells
        static Cell cell_lifted;
        cell_lifted = cell; LiftFromGround(cell_lifted.center);
        LOS = twopos_traversable(cell_lifted.center,cell_prev.center);
        if (LOS) cell = cell_lifted;
        else
        {
            cell_lifted = cell_prev; LiftFromGround(cell_lifted.center);
            if (twopos_traversable(cell_lifted.center,cell.center) && ( !prev2 || twopos_traversable(cell_lifted.center,cell_prev2.center) ) )
            {
                cell_prev = cell_lifted;
                cells.SetArray(cells.Length-1,cell_prev,sizeof(Cell));
                LOS = true;
            }
        }
    }
    
    if (LOS)
    {
        if (prev2 && twopos_traversable(cell.center,cell_prev2.center) && triple_valid_ground(cell_prev2.center,cell.center))
            cells.SetArray(cells.Length-1,cell,sizeof(Cell));
        else 
            cells.PushArray(cell);
    }
    else
    {
        if (!cell_rescue(cells,cell_prev,cell,cell_prev2,prev2)) cells.PushArray(cell);
    }
}

// Two cells cannot see each other. Attempt to remedy this. prev2 if cell before previous cell exists. return true on success
bool cell_rescue(ArrayList cells, Cell cell_old, Cell cell_new, Cell cell_prev2, bool prev2 = true)
{   
    static Cell cell;
    static float pos_candidate[3], diff[3], diff_candidate[3], diff_template[3], pos_template[3];

    static ArrayList pos_candidates, pos_candidates2;
    
    if (pos_candidates==null) pos_candidates = new ArrayList(3);
    else pos_candidates.Clear();

    if (pos_candidates2==null) pos_candidates2 = new ArrayList(3);
    else pos_candidates2.Clear();
    
    SubtractVectors(cell_new.center,cell_old.center,diff);
    diff_candidate = diff;

    static float pos_hit[3];
    bool hit;
    TR_TraceRayFilter(cell_old.center,cell_new.center,MASK_PTG,RayType_EndPoint,TraceFilterStatic);
    if (TR_DidHit() && !TR_StartSolid())
    {
        hit = true;
        TR_GetEndPosition(pos_hit);
        pos_candidate = pos_hit;
        LiftFromGround(pos_candidate,false);
        pos_candidates.PushArray(pos_candidate);
        if (FloatAbs(cell_new.center[2]-pos_candidate[2])>1.0)
        {
            pos_candidate[2] = cell_new.center[2];
            pos_candidates.PushArray(pos_candidate);
        }
    }

    bool flat = FloatAbs(diff[2])<=1.0; // flat -> nothing to do in z direction
    int i_turns_flat = 1;
    if (!flat) i_turns_flat += 1; // two turns if not flat
    int i_turns_mid = 2; // one cycle at old cell, then one cycle at midpoint

    if (elevator_available)
    {
        if (cell_new.navArea!=Address_Null) // clip cell_old.center to cell_new.navArea
        {
            pos_candidate = cell_old.center;
            navmesh_clip(cell_new.navArea,pos_candidate);
            LiftFromGround(pos_candidate,false);
            pos_candidates.PushArray(pos_candidate);
        }
        if (cell_old.navArea!=Address_Null) // clip cell_new.center to cell_old.navArea
        {
            pos_candidate = cell_new.center;
            navmesh_clip(cell_old.navArea,pos_candidate);
            LiftFromGround(pos_candidate,false);
            pos_candidates.PushArray(pos_candidate);
        }
        
        for (int dir = 0; dir < 4; dir++) // Add all 4 corners of navmesh. These are usually in very good positions for LOS.
        {
            if (cell_new.navArea!=Address_Null)
            {
                L4D_NavArea_GetCorner(cell_new.navArea,view_as<NavCornerType>(dir),pos_candidate);
                LiftFromGround(pos_candidate,false);
                pos_candidates.PushArray(pos_candidate);
            }
            if (cell_old.navArea!=Address_Null)
            {
                L4D_NavArea_GetCorner(cell_old.navArea,view_as<NavCornerType>(dir),pos_candidate);
                LiftFromGround(pos_candidate,false);
                pos_candidates.PushArray(pos_candidate);
            }
        }
    }
    else
    {
        // Add known corners of navmesh - crappy method
        if (cell_new.navArea!=Address_Null)
        {
            L4D_GetNavAreaPos(cell_new.navArea,pos_candidate);
            LiftFromGround(pos_candidate,false);
            pos_candidates.PushArray(pos_candidate);
        }
        if (cell_old.navArea!=Address_Null)
        {
            L4D_GetNavAreaPos(cell_old.navArea,pos_candidate);
            LiftFromGround(pos_candidate,false);
            pos_candidates.PushArray(pos_candidate);
        }
    }

    for (int i_turn_flat = 0; i_turn_flat < i_turns_flat; i_turn_flat++)
    {
        diff_template = diff;
        if (i_turn_flat==1) diff_template[2] = 0.0;
        for (int i_turn_mid = 0; i_turn_mid < i_turns_mid; i_turn_mid++) 
        {
            if (i_turn_mid==1) // Try wiggling at midpoint
            {
                if (hit)
                {
                    pos_template = pos_hit;
                }
                else
                {
                    diff_candidate = diff; ScaleVector(diff_candidate,0.5);
                    AddVectors(cell_old.center,diff_candidate,pos_template);
                }
            }
            else pos_template = cell_old.center;

            if (i_turn_mid==0)
            {
                diff_candidate = diff_template; ScaleVector(diff_candidate,0.5); // half
                AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            }

            diff_candidate = diff_template; diff_candidate[0] = 0.0; // dy
            AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            diff_candidate[1] *= 0.5; // dy/2
            AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            
            diff_candidate = diff_template; diff_candidate[1] = 0.0; // dx
            AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            diff_candidate[0] *= 0.5; // dx/2
            AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            
            diff_candidate = diff_template; ScaleVector(diff_candidate,0.25); // quarter
            AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);

            if (diff_template[2] != 0.0) // z is not flat
            {
                diff_candidate = diff_template; diff_candidate[0] = 0.0; diff_candidate[1] = 0.0; // dz
                AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
                diff_candidate[2] *= 0.5; // dz/2
                AddVectors(pos_template,diff_candidate,pos_candidate); pos_candidates.PushArray(pos_candidate);
            }

            // Try small static wiggles
            AddVectors(pos_template,{16.0,0.0,0.0},pos_candidate); pos_candidates.PushArray(pos_candidate);
            AddVectors(pos_template,{-16.0,0.0,0.0},pos_candidate); pos_candidates.PushArray(pos_candidate);
            AddVectors(pos_template,{0.0,16.0,0.0},pos_candidate); pos_candidates.PushArray(pos_candidate);
            AddVectors(pos_template,{0.0,-16.0,0.0},pos_candidate); pos_candidates.PushArray(pos_candidate);
            AddVectors(pos_template,{0.0,0.0,16.0},pos_candidate); pos_candidates.PushArray(pos_candidate);
            AddVectors(pos_template,{0.0,0.0,-16.0},pos_candidate); pos_candidates.PushArray(pos_candidate);

        }
    }

    // Priority: projected first (candidates), then stragglers (candidates2).
    bool success = false;
    bool priority = true;
    while (!success)
    {
        int length = (priority) ? pos_candidates.Length : pos_candidates2.Length;
        for (int i = 0; i<length; i++) 
        {
            bool projected = false;
            if (priority) pos_candidates.GetArray(i,pos_candidate,sizeof(pos_candidate));
            else pos_candidates2.GetArray(i,pos_candidate,sizeof(pos_candidate));
            if (TR_PointOutsideWorld(pos_candidate)) continue;
            pos_template = pos_candidate;
            if (priority && elevator_available) // try to project xy onto navmesh z
            {
                // Get appropriate z value for given xy position. Useful for slopes, stairs etc.
                projected = project_navmesh_xy(cell_new.navArea,pos_candidate);
                if (!projected) projected = project_navmesh_xy(cell_old.navArea,pos_candidate);
                if (projected)
                {
                    LiftFromGround(pos_candidate,false);
                    projected = GetVectorDistance(pos_template,pos_candidate,true)>5.0; // if we're in the exact same place, doesn't matter
                }
            }
            MoveAboveWater(pos_candidate);
            bool traversable = twopos_traversable(cell_new.center,pos_candidate) && twopos_traversable(cell_old.center,pos_candidate);
            if (!traversable)
            {
                if (!projected) continue;
                pos_candidates2.PushArray(pos_template); // Try non-projected candidate later
                continue;
            }
            float d_flow = GetVectorDistance(cell_old.center,pos_candidate);
            cell.flow = cell_old.flow + d_flow;
            if (cell.flow>=cell_new.flow) cell.flow = (cell_old.flow + cell_new.flow)/2.0;
            cell.navArea = Address_Null;
            cell.center = pos_candidate;
            if (prev2 && twopos_traversable(cell.center,cell_prev2.center) && triple_valid_ground(cell_prev2.center,cell.center))
                cells.SetArray(cells.Length-1,cell,sizeof(Cell));
            else
                cells.PushArray(cell);
            success = true;
            break;
        }
        if (priority && pos_candidates2.Length>0) priority = false; // try unprojected candidates now
        else break;
    }
    if (success)
    {
        cells.PushArray(cell_new);
        pos_candidates.Clear(); pos_candidates2.Clear();
        return true;
    }
    
    static Address navAreas[2];
    navAreas[0] = cell_new.navArea;
    navAreas[1] = cell_old.navArea;
    static ArrayList adjAreas;
    if (adjAreas==null) adjAreas = new ArrayList();
    else adjAreas.Clear();
    for (int i_nav = 0; i_nav < sizeof(navAreas); i_nav++) // Check adjacent areas
    {
        Address navArea = navAreas[i_nav];
        if (navArea == Address_Null) continue;
        for (int dir = 0; dir < 4; dir++) // Enqueue adjacent nav areas (all 4 directions)
        {
            adjAreas.Clear();
            L4D_NavArea_GetAdjacentAreas(navArea, dir, adjAreas);
            for (int i = 0; i < adjAreas.Length; i++)
            {
                Address adjArea = adjAreas.Get(i);
                if (adjArea == Address_Null) continue;
                if (blocked_available && L4D_NavArea_IsBlocked(adjArea,TEAM_SURVIVOR,true)) continue;
                for (int i_try = 0; i_try < 2; i_try++)
                {
                    if (i_try == 0) L4D_GetNavAreaCenter(adjArea,pos_candidate);
                    else L4D_GetNavAreaPos(adjArea,pos_candidate);
                    LiftFromGround(pos_candidate);
                    if (twopos_traversable(pos_candidate,cell_new.center) && twopos_traversable(pos_candidate,cell_old.center))
                    {
                        float d_flow = GetVectorDistance(cell_old.center,pos_candidate);
                        cell.flow = cell_old.flow + d_flow;
                        if (cell.flow>=cell_new.flow) cell.flow = (cell_old.flow + cell_new.flow)/2.0;
                        cell.navArea = adjArea;
                        cell.center = pos_candidate;
                        cells.PushArray(cell);
                        cells.PushArray(cell_new);
                        pos_candidates.Clear(); pos_candidates2.Clear(); adjAreas.Clear();
                        return true;
                    }
                }
            }
        }
    }
    pos_candidates.Clear(); pos_candidates2.Clear(); adjAreas.Clear();
    return success;
}

// Two vector positions do not have LOS. See if a vector position inbetween can fix it. Ground to accept only grounded positions.
// Result stored in pos_mid. Returns true on success.
bool LOS_rescue_cheap(float pos1[3], float pos2[3], float pos_mid[3] = {0.0,0.0,0.0}, bool ground = false)
{
    static float diff[3], diff_candidate[3];
    SubtractVectors(pos2,pos1,diff);
    
    // dx only
    if (FloatAbs(diff[0])>=5.0)
    {
        diff_candidate = diff; diff_candidate[1] = 0.0; diff_candidate[2] = 0.0;
        AddVectors(pos1,diff_candidate,pos_mid);
        if ( (!ground || valid_ground(pos_mid)) && twopos_traversable(pos_mid,pos1) && twopos_traversable(pos_mid,pos2) ) return true;
    }

    // dy only
    if (FloatAbs(diff[1])>=5.0)
    {
        diff_candidate = diff; diff_candidate[0] = 0.0; diff_candidate[2] = 0.0;
        AddVectors(pos1,diff_candidate,pos_mid);
        if ( (!ground || valid_ground(pos_mid)) && twopos_traversable(pos_mid,pos1) && twopos_traversable(pos_mid,pos2) ) return true;
    }

    // dz only
    if (FloatAbs(diff[2])>=5.0)
    {
        diff_candidate = diff; diff_candidate[0] = 0.0; diff_candidate[1] = 0.0;
        AddVectors(pos1,diff_candidate,pos_mid);
        if ( (!ground || valid_ground(pos_mid)) && twopos_traversable(pos_mid,pos1) && twopos_traversable(pos_mid,pos2) ) return true;
    }

    return false;
}

// Check how long to wait until cooldown wears off
stock float beams_cooldown(int client)
{
    if (g_PlayerTime[client].t_game<=0.0 || g_PlayerTime[client].t_cooldown<=0.0) return -1.0;
    float dt;
    if (g_hCvarCooldown.FloatValue>0.0 && !g_Requests[client].whitelist)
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
    if (!enable) return;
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

// Test if it's possible to travel to cell position from given position
bool cell_traversable(int i, float pos[3], bool world_only = true, float max_distance = -1.0)
{
    if (i<0 || i>=g_GuideCells.Length) return false;
    static Cell cell;
    g_GuideCells.GetArray(i,cell,sizeof(Cell));
    return twopos_traversable(pos,cell.center,world_only,max_distance);
}

// Test if you can travel between two vector positions without an obstruction. world_only to hit only world and static props. ladder to accept traversability if ladder was hit
bool twopos_traversable(float pos1[3], float pos2[3], bool world_only = true, float max_distance = -1.0, bool hull = true)
//bool twopos_traversable(float pos1[3], float pos2[3], bool world_only = true, float max_distance = -1.0, bool hull = true, bool ladder = true)
{
    //g_bHitLadder = false;
    if (max_distance>0.0 && GetVectorDistance(pos1,pos2)>max_distance) return false;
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
    //if (ladder && g_bHitLadder) return true;
    if (!TR_DidHit(INVALID_HANDLE)) return true;
    #if DEBUG
    g_iHitEntity = TR_GetEntityIndex(INVALID_HANDLE);
    g_iHitSurfaceProps = TR_GetSurfaceProps(INVALID_HANDLE);
    g_iHitSurfaceFlags = TR_GetSurfaceFlags(INVALID_HANDLE);
    TR_GetSurfaceName(INVALID_HANDLE,g_sHitSurfaceName,sizeof(g_sHitSurfaceName));
    #endif
    return false;
}

bool TraceFilterStatic(int entity, int contentsMask)
{
    if (entity == 0)
    {
        //LogMessage("TraceFilterStatic hit %d", entity);
        return true;
    }
    if (entity > 0 && entity <= MaxClients) return false;
    static char class[32];
    if (!GetEntityClassname(entity,class,sizeof(class))) return false;
    //LogMessage("TraceFilterStatic hit %d %s", entity, class);
    switch (class[0])
    {
        case 'f':
        {
            if (strcmp(class,"func_brush",false)==0) return true;
            //if (strcmp(class,"func_lod",false)==0) return false;
            if (strcmp(class,"func_simpleladder",false)==0) return true;
            if (strcmp(class,"func_elevator",false)==0) return true;
            //g_bHitLadder = strncmp(class,"func_simpleladder",17,false)==0;
        }
    }
    return hit_infected_walls() && infected_breakable(entity,class);
}

// Should traces treat walls only infected can break as solid? Only while beams for a survivor are prepared (OnFrameDraw).
bool hit_infected_walls()
{
    return g_bDrawTrace && g_iDetourTeam==TEAM_SURVIVOR;
}

// Can only infected break entity? m_breakableType: 0 everyone, 1 all infected, 2 only tanks.
bool infected_breakable(int entity, const char[] class)
{
    if (strncmp(class,"func_breakable",14,false)==0) return GetEntProp(entity,Prop_Data,"m_breakableType")!=0;
    return g_bL4D2 && strcmp(class,"prop_wall_breakable",false)==0; // survivors can't break these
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
    if (scale>=0.999 || scale<=0.001) return false; // projection is crappy
    ScaleVector(vDiff,scale);
    AddVectors(pos_start,vDiff,pos_mid);
    return true;
}

#define DZ_TOO_HIGH 50.0 // how high survivors can jump
#define DZ_TOO_LOW 200.0 // fall damage

// See if going from pos1 to pos2 is too steep (potentially dangerous, or obstacle too tall.)
// This is mostly useless.
stock bool vecdiff_too_steep(float pos1[3], float pos2[3])
{
    static float diff[3];
    SubtractVectors(pos2,pos1,diff); // how to move to go from from pos1 to pos2
    if (FloatAbs(diff[2])<=DZ_TOO_HIGH) return false;
    float length = GetVectorLength(diff);
    if (length<=DZ_TOO_HIGH) return false;
    float ratio = diff[2] / length;
    return FloatAbs(ratio)>=0.75;
}

stock bool cell_step_too_steep(Cell cell_before,Cell cell_after)
{
    if (cell_before.navArea != Address_Null && cell_after.navArea != Address_Null)
        return nav_too_steep(cell_before.navArea,cell_after.navArea);
    return vecdiff_too_steep(cell_before.center,cell_after.center);
    //float dz = FloatAbs(cell_before.center[2]-cell_after.center[2]);
    //return dz >= DZ_TOO_HIGH;
}

// See if from -> to is too steep
stock bool nav_too_steep(Address from, Address to)
{
    if (from==Address_Null || to==Address_Null) return false;
    static float pos1[3], pos2[3];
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
    else return dz>=DZ_TOO_LOW;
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

#define GROUND_WIDTH 16.0

stock bool valid_ground(float pos[3])
{
    static float pos_down[3];
    pos_down = pos; pos_down[2] -= 35.0;
    TR_TraceHullFilter(pos,pos_down,{-GROUND_WIDTH,-GROUND_WIDTH,2.0},{GROUND_WIDTH,GROUND_WIDTH,5.0},MASK_PTG|MASK_WATER,TraceFilterStatic);
    return TR_DidHit(INVALID_HANDLE);
    //if (TR_DidHit(INVALID_HANDLE))
    //{
        //static float pos_hit[3],normal[3];
        //TR_GetPlaneNormal(INVALID_HANDLE,normal);
        //LogMessage("Ground hit %f %f %f", normal[0], normal[1], normal[2]);
    //    return true;
    //}
    // TR_GetEndPosition(float pos[3], Handle hndl)
    // TR_GetPlaneNormal(Handle hndl, float normal[3])
    //return false;
}

// Determine if entity is solid to players and zombies from m_CollisionGroup, m_nSolidType and m_usSolidFlags
stock bool entity_solid(int entity)
{
    if (GetEntProp(entity, Prop_Send, "m_nSolidType") == 0) return false;
    if (GetEntProp(entity, Prop_Send, "m_usSolidFlags") & 0x0004) return false; // FSOLID_NOT_SOLID 
    switch (GetEntProp(entity, Prop_Send, "m_CollisionGroup"))
    {
        case 1: return false; // COLLISION_GROUP_DEBRIS
        case 2: return false; // COLLISION_GROUP_DEBRIS_TRIGGER
    }
    return true;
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
                if (filter==CON_KEEP_BACKWARD && !adjacent_connected(adjArea,navArea)) continue;
                nav_connection.navArea = adjArea;
                nav_connection.connectiontype = CONNECTED_ADJACENT;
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
            nav_connection.connectiontype = CONNECTED_ELEVATOR;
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
            nav_connection.connectiontype = CONNECTED_LADDER;
            conList.PushArray(nav_connection);
        }                
    }
    tempList.Clear();
    return conList.Length;
}

// Check if connection from -> to can be made.
// check_ladder manually searches for nearby func_simpleladder
//stock bool cell_connected(Cell from, Cell to)
stock bool cell_connected(Cell from, Cell to, bool check_ladder = true)
{
    if (from.navArea != Address_Null && to.navArea != Address_Null)
    { 
        if (navArea_connected(from.navArea,to.navArea)) return true;
    }
    if (check_ladder) // manual ladder search, expensive
    {
        static Cell cell;
        if (try_ladder(from.flow,from.center,cell) && cell_connected(cell,to,false)) return true;
    }
    return false;
}

// Check if connection from -> to can be made.
stock bool navArea_connected(Address from, Address to, int team = TEAM_SURVIVOR)
{
    if (from == Address_Null || to == Address_Null) return false;
    if (from == to) return true;
    if (adjacent_connected(from,to) && !navmesh_adjacent_too_far(from,to)) return true; // common case first
    if (elevator_from_to(from,to)>0) return true;
    return ladder_from_to(from,to,team)>0;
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

ArrayList ladders1, ladders2;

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
        Address to = L4D_GetNearestNavArea(pos2,500.0,true,false,false,team);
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
    Address to = L4D_GetNearestNavArea(pos2,500.0,true,false,false,TEAM_SURVIVOR);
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

// Check if nav area is relevant to survivor escape path.
stock bool navArea_escape(Address navArea)
{
    if (navArea == Address_Null) return false;
    int spawnAttrs = L4D_GetNavArea_SpawnAttributes(navArea);
    if (spawnAttrs & NAV_SPAWN_ESCAPE_ROUTE) return true;
    if (spawnAttrs & NAV_SPAWN_CHECKPOINT) return true;
    if (spawnAttrs & NAV_SPAWN_PLAYER_START) return true;
    if (spawnAttrs & NAV_SPAWN_RESCUE_VEHICLE) return true;
    return false;
}

// Acknowledge navmesh change. Ptg must be recalculated after NAV_COOLDOWN. If recompute, recalculate without cooldown.
stock void NavChanged(bool recompute = false)
{
    g_bMapFail = false;
    bool stitched = guide_ready && finale_stitched;
    t_finale_auto = -1.0;
    Guide_Cleanup();
    t_nav = GetGameTime();
    if (recompute) t_nav = t_nav - NAV_COOLDOWN + 0.1;
    if (!PTG_Allowed() || timer_nav != null) return;
    if (finale && finale_rescue && stitched && g_hCvarFinaleAuto.BoolValue) Guide_All_Clients();
}

// return true if given flow value is better than old value. increasing=true if better is bigger.
stock bool flow_better(const float flow_new, const float flow_old, const bool increasing = true)
{
    if (increasing) return (flow_new)>=flow_old;
    else return (flow_new)<=flow_old;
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

    Handle gd = LoadGameConfigFile(PLUGIN_NAME);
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

stock void LiftFromGround(float pos[3], bool check_water = true, bool water_dynamic = false)
{
    pos[2] += 16.0;
    if (check_water) MoveAboveWater(pos,_,water_dynamic);
}

// Move vector position above water by up units
stock void MoveAboveWater(float pos[3], float up = 8.0, bool dynamic = false)
{
    if (TR_PointOutsideWorld(pos)) return;
    static float top[3], bot[3];
    bot = pos; bot[2] -= up;
    top = pos; top[2] += 72.0;
    if (TR_PointOutsideWorld(top))
    {
        top[2] -= 36.0;
        if (TR_PointOutsideWorld(top)) return;
    }
	TR_TraceRayFilter(top,bot,MASK_WATER,RayType_EndPoint,TraceFilterWater,dynamic);
	if (!TR_DidHit() || TR_StartSolid()) return;
    static float end[3];
    TR_GetEndPosition(end);
    end[2] += up;
    if (TR_PointOutsideWorld(end)) return;
    pos = end;
}

// Hit world with MASK_WATER; if dynamic, also hit func_water and func_water_analog.
bool TraceFilterWater(int entity, int ContentsMask, bool dynamic)
{
    if (entity==0) return true;
    if (!dynamic) return false;
    static char class[16];
	if (!GetEntityClassname(entity,class,sizeof(class))) return false;
    if (strncmp(class,"func_water",10,false)==0) return true;
    return false;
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
    int length = explored.Length;
    if (length>0 && explored_min <= id <= explored_max)
    {
        if (explored.FindValue(id)>=0) return true;
        if (add) explored.Push(id);
        return false;
    }
    if (add)
    {
        if (length<=0 || id<explored_min) explored_min = id;
        if (length<=0 || id>explored_max) explored_max = id;
        explored.Push(id);
    }
    return false;
}

stock void ResetExplored()
{
    if (explored!=null) explored.Clear();
    else explored = new ArrayList();
    explored_min = -1;
    explored_max = -1;
}

//////////////////////////////////////////////////////////////