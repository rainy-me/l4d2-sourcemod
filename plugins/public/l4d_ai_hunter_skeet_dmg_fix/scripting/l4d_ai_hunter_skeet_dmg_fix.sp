#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <sdkhooks>

public Plugin myinfo =
{
    name = "Bot Hunter skeet damage fix",
    author = "Tabun, dcx2, Harry",
    description = "Makes AI Hunter take damage like human SI while pouncing.",
    version = "1.0h -2024/8/11",
    url = "https://steamcommunity.com/profiles/76561198026784913/"
}

bool bLateLoad;
public APLRes AskPluginLoad2(Handle myself, bool late, char[] error, int err_max)
{
    EngineVersion test = GetEngineVersion();

    if( test != Engine_Left4Dead && test != Engine_Left4Dead2 )
    {
        strcopy(error, err_max, "Plugin only supports Left 4 Dead 1 & 2.");
        return APLRes_SilentFailure;
    }

    RegPluginLibrary("l4d_ai_hunter_skeet_dmg_fix");

    bLateLoad = late;
    return APLRes_Success;
}

#define TEAM_SURVIVOR           2
#define TEAM_INFECTED           3

#define ZC_HUNTER               3

ConVar z_pounce_damage_interrupt;
int g_iCvarPounceInterrupt;  

ConVar g_hCvarEnable, g_hCvarLagComp;
bool g_bCvarEnable, g_bCvarLagComp;

// Lag compensation (L4D2 only), based on l4d_lagcomp_skeet by Forgetest
Address g_pLagCompensationManager;
int g_iOffs_m_pCurrentPlayer;
int g_iOffs_m_isCurrentlyDoingCompensation;

// Tells l4d2_skill_detect about the pounce, as the hunter isn't pouncing on the server anymore
// forward void L4D_OnLagCompPounce(int hunter, int attacker, int pouncing);
GlobalForward g_fwdOnLagCompPounce;

int 
    iHunterSkeetDamage[MAXPLAYERS+1];

public void OnPluginStart()
{
    z_pounce_damage_interrupt = FindConVar("z_pounce_damage_interrupt");
    g_iCvarPounceInterrupt = z_pounce_damage_interrupt.IntValue;
    z_pounce_damage_interrupt.AddChangeHook(ConVarChanged_Cvars);

    // find/create cvars, hook changes, cache current values
    g_hCvarEnable = CreateConVar(     "l4d_ai_hunter_skeet_dmg_fix_enable", "1", "0=Plugin off, 1=Plugin on.", FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hCvarLagComp = CreateConVar(    "l4d_ai_hunter_skeet_dmg_fix_lagcomp", "1", "1=Also count damage if the AI Hunter has landed but was still pouncing on the attacker's screen (L4D2 only), 0=Off.", FCVAR_NOTIFY, true, 0.0, true, 1.0);
    AutoExecConfig(true,              "l4d_ai_hunter_skeet_dmg_fix");

    g_bCvarEnable = g_hCvarEnable.BoolValue;
    g_bCvarLagComp = g_hCvarLagComp.BoolValue;
    g_hCvarEnable.AddChangeHook(ConVarChanged_Cvars);
    g_hCvarLagComp.AddChangeHook(ConVarChanged_Cvars);

    g_fwdOnLagCompPounce = new GlobalForward("L4D_OnLagCompPounce", ET_Ignore, Param_Cell, Param_Cell, Param_Cell);

    if (GetEngineVersion() == Engine_Left4Dead2) {
        LoadLagCompGameData();
    }

    // events
    HookEvent("ability_use", Event_AbilityUse, EventHookMode_Post);
    
    // hook when loading late
    if (bLateLoad) {
        for (int i = 1; i <= MaxClients; i++) {
            if (IsClientAndInGame(i)) {
                OnClientPutInServer(i);
            }
        }
    }
}

void ConVarChanged_Cvars(ConVar convar, const char[] oldValue, const char[] newValue)
{
    g_iCvarPounceInterrupt = z_pounce_damage_interrupt.IntValue;

    g_bCvarEnable = g_hCvarEnable.BoolValue;
    g_bCvarLagComp = g_hCvarLagComp.BoolValue;
}

void LoadLagCompGameData()
{
    GameData gd = new GameData("l4d_ai_hunter_skeet_dmg_fix");
    if (gd == null) {
        LogError("Missing gamedata \"l4d_ai_hunter_skeet_dmg_fix\", lag compensation is disabled.");
        return;
    }

    Address manager = gd.GetAddress("g_LagCompensationManager");
    g_iOffs_m_pCurrentPlayer = gd.GetOffset("CLagCompensationManager::m_pCurrentPlayer");
    g_iOffs_m_isCurrentlyDoingCompensation = gd.GetOffset("CLagCompensationManager::m_isCurrentlyDoingCompensation");
    delete gd;

    if (manager == Address_Null || g_iOffs_m_pCurrentPlayer == -1 || g_iOffs_m_isCurrentlyDoingCompensation == -1) {
        LogError("Outdated gamedata \"l4d_ai_hunter_skeet_dmg_fix\", lag compensation is disabled.");
        return;
    }

    g_pLagCompensationManager = manager;
}

public void OnClientPutInServer(int client)
{
    // hook bots spawning
    SDKHook(client, SDKHook_OnTakeDamageAlive, OnTakeDamageAlive);
    iHunterSkeetDamage[client] = 0;
}

Action OnTakeDamageAlive(int victim, int &attacker, int &inflictor, float &damage, int &damagetype, int &weapon, float damageForce[3], float damagePosition[3])
{
    // Must be enabled, victim and attacker must be ingame, damage must be greater than 0, victim must be AI infected
    if (g_bCvarEnable && IsClientAndInGame(victim) && IsClientAndInGame(attacker) && damage > 0.0 && GetClientTeam(victim) == TEAM_INFECTED && IsFakeClient(victim))
    {
        int zombieClass = GetEntProp(victim, Prop_Send, "m_zombieClass");

        // Is this AI hunter attempting to pounce?
        if (zombieClass == ZC_HUNTER && (GetEntProp(victim, Prop_Send, "m_isAttemptingToPounce") || WasPouncingForAttacker(victim, attacker)))
        {
            iHunterSkeetDamage[victim] += RoundToFloor(damage);
            
            // have we skeeted it?
            if (iHunterSkeetDamage[victim] >= g_iCvarPounceInterrupt)
            {
                // Skeet the hunter
                iHunterSkeetDamage[victim] = 0;
                damage = float(GetClientHealth(victim));
                return Plugin_Changed;
            }
        }
    }
    
    return Plugin_Continue;
}

// hunters pouncing / tracking
void Event_AbilityUse(Event event, const char[] name, bool dontBroadcast)
{
    // track hunters pouncing
    int client = GetClientOfUserId(event.GetInt("userid"));
    char abilityName[64];
    
    if (!IsClientAndInGame(client) || GetClientTeam(client) != TEAM_INFECTED) { return; }
    
    event.GetString("ability", abilityName, sizeof(abilityName));
    
    if (strcmp(abilityName, "ability_lunge", false) == 0)
    {
        // Clear skeet tracking damage each time the hunter starts a pounce
        iHunterSkeetDamage[client] = 0;
    }
}

// The hunter has already landed on the server, but was it still pouncing when the attacker fired?
bool WasPouncingForAttacker(int victim, int attacker)
{
    if (!g_bCvarLagComp || g_pLagCompensationManager == Address_Null) { return false; }
    if (GetClientTeam(attacker) != TEAM_SURVIVOR || IsFakeClient(attacker)) { return false; }

    // Only bullets are lag compensated
    if (!LoadFromAddress(g_pLagCompensationManager + view_as<Address>(g_iOffs_m_isCurrentlyDoingCompensation), NumberType_Int8)
        || LoadFromAddress(g_pLagCompensationManager + view_as<Address>(g_iOffs_m_pCurrentPlayer), NumberType_Int32) != GetEntityAddress(attacker))
    {
        return false;
    }

    int ability = GetEntPropEnt(victim, Prop_Send, "m_customAbility");
    if (ability == -1) { return false; }

    char cls[64];
    GetEdictClassname(ability, cls, sizeof(cls));
    if (strcmp(cls, "ability_lunge") != 0 || GetEntProp(ability, Prop_Send, "m_isLunging")) { return false; }

    // CountdownTimer CLunge::m_lungeAgainTimer, started when the hunter lands
    static int iOffs_m_lungeAgainTimer = -1;
    if (iOffs_m_lungeAgainTimer == -1) {
        iOffs_m_lungeAgainTimer = FindSendPropInfo("CLunge", "m_isLunging") + 4;
    }

    float duration = GetEntDataFloat(ability, iOffs_m_lungeAgainTimer + 4);
    float timestamp = GetEntDataFloat(ability, iOffs_m_lungeAgainTimer + 8);
    if (timestamp <= 0.0) { return false; }

    float targetTime;
    if (!GetLagCompTargetTime(attacker, targetTime) || targetTime >= timestamp - duration) { return false; }

    Call_StartForward(g_fwdOnLagCompPounce);
    Call_PushCell(victim);
    Call_PushCell(attacker);
    Call_PushCell(true);
    Call_Finish();

    return true;
}

// The time the server rewinds to for this client, see CLagCompensationManager::StartLagCompensation
bool GetLagCompTargetTime(int client, float &targetTime)
{
    static int iOffs_m_pCurrentCommand = -1;
    if (iOffs_m_pCurrentCommand == -1) {
        iOffs_m_pCurrentCommand = FindDataMapInfo(client, "m_hViewModel")
                                    + 4*2 /* CHandle<CBaseViewModel> * MAX_VIEWMODELS */
                                    + 88 /* sizeof(m_LastCmd) */;
    }

    Address cmd = view_as<Address>(GetEntData(client, iOffs_m_pCurrentCommand, 4));
    if (cmd == Address_Null) { return false; }

    static ConVar sv_maxunlag = null, sv_lagpushticks = null;
    if (sv_maxunlag == null) {
        sv_maxunlag = FindConVar("sv_maxunlag");
        sv_lagpushticks = FindConVar("sv_lagpushticks");
    }

    float lerpTime = GetEntPropFloat(client, Prop_Data, "m_fLerpTime");

    // network latency + view interpolation, limited to [0, sv_maxunlag]
    float correct = GetClientLatency(client, NetFlow_Outgoing) + lerpTime;
    if (correct < 0.0) { correct = 0.0; }
    if (sv_maxunlag != null && correct > sv_maxunlag.FloatValue) { correct = sv_maxunlag.FloatValue; }

    // CUserCmd::tick_count
    int tickCount = LoadFromAddress(cmd + view_as<Address>(8), NumberType_Int32);
    targetTime = GetTickInterval() * tickCount - lerpTime;

    // difference between cmd time and latency is too big > 200ms, use time correction based on latency
    if (FloatAbs(correct - (GetGameTime() - targetTime)) > 0.2) {
        targetTime = GetGameTime() - correct;
    }

    if (sv_lagpushticks != null) { targetTime += GetTickInterval() * sv_lagpushticks.IntValue; }

    return true;
}

bool IsClientAndInGame(int index)
{
    return (index > 0 && index <= MaxClients && IsClientInGame(index));
}