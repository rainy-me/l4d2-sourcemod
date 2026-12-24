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

#pragma semicolon 1
#pragma newdecls required
#pragma dynamic 131072

#include <sourcemod>
#include <left4dhooks>
#include <dhooks>
#include <gvazdas_random>
#include <clientprefs>

#define _PTG_IMPLEMENTATION
#include <l4d_path_to_goal>

#define PLUGIN_VERSION 			"2.39 2026-12-24"

public Plugin myinfo =
{
	name = "[L4D1/L4D2] Path To Goal",
	author = "gvazdas, zyiks",
	description = "Draw survivor path to goal (Campaign gamemodes only).",
	version = PLUGIN_VERSION,
	url = "https://forums.alliedmods.net/showthread.php?t=352685, https://codeberg.org/gvazdas/l4d2_zombie_master"
}

// Called before OnPluginStart, in case the plugin wants to check for load failure. 
public APLRes AskPluginLoad2(Handle myself, bool late, char[] error, int err_max)
{
    switch (GetEngineVersion())
    {
        case Engine_Left4Dead2: g_bL4D2 = true; // FUTURE: Engine_Left4Dead2OB
        case Engine_Left4Dead:  g_bL4D2 = false;
        default:
        {
            strcopy(error,err_max,"Plugin only supports L4D1 and L4D2.");
		    return APLRes_Failure;
        }
    }
    MarkNativeAsOptional("L4D_NavArea_GetZ");
    MarkNativeAsOptional("L4D_NavArea_GetElevator");
    MarkNativeAsOptional("L4D_NavArea_IsBlocked");
    MarkNativeAsOptional("L4D_NavArea_GetCorner");
    MarkNativeAsOptional("L4D_NavArea_GetLadder");
    RegPluginLibrary("l4d_path_to_goal");
    CreateNative("L4D_Path_To_Goal", Native_RequestGuide);
    g_bLate = late;
    if (late)
    {
        map_started = true;
        nav_started = true;
        round_started = true;
    }
	return APLRes_Success;
}

// Called once in the entire lifetime of the plugin.
public void OnPluginStart()
{
    ProcessOrder = new ArrayList();
    CustomStyleMap = new StringMap();
    
    LoadTranslations("l4d_path_to_goal.phrases");
    LoadTranslations("common.phrases");
    LoadSDK();
    ReadData();

    RegConsoleCmd("path_to_goal",       CmdRequestGuide, "Draw survivor path to goal.");
    RegConsoleCmd("pathtogoal",         CmdRequestGuide, "Draw survivor path to goal.");
    RegConsoleCmd("wheretogo",          CmdRequestGuide, "Draw survivor path to goal.");
    RegConsoleCmd("imlost",             CmdRequestGuide, "Draw survivor path to goal.");
    RegConsoleCmd("guide",              CmdRequestGuide, "Draw survivor path to goal.");
    RegConsoleCmd("ptg",                CmdRequestGuide, "Draw survivor path to goal.");
    
    RegConsoleCmd("ptg_menu",           CmdMenu,         "Open Path To Goal menu.");
    RegConsoleCmd("ptgmenu",            CmdMenu,         "Open Path To Goal menu.");
    
    RegAdminCmd("l4d_path_to_goal_recalculate", CmdRecalculate, ADMFLAG_ROOT,"Recalculate guide points.");
    RegAdminCmd("l4d_path_to_goal_print",       CmdPrint, ADMFLAG_ROOT,"Print g_GuideCells.");
    if (g_bL4D2) RegAdminCmd("l4d_path_to_goal_rescue", CmdRescue, ADMFLAG_ROOT,"Send in rescue vehicle.");
    RegAdminCmd("l4d_path_to_goal_ground", CmdGround, ADMFLAG_ROOT,"Check if origin is near ground.");
    #if DEBUG
    RegAdminCmd("l4d_path_to_goal_validate", CmdValidate, ADMFLAG_ROOT,"Print validation results for cell index if provided, or closest cell to player.");
    #endif
    RegAdminCmd("l4d_path_to_goal_recomputeflow", CmdRecomputeFlow, ADMFLAG_ROOT,"Fire TerrorNavMesh::RecomputeFlowDistances.");

    g_hCvarEnable = CreateConVar("l4d_path_to_goal_enable", "1",
    "0=OFF, 1=ON.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hCvarEnable.AddChangeHook(ConVarChanged_Cvars);
  	
    g_hCvarMax = CreateConVar("l4d_path_to_goal_max", "16",
    "Max PTG beams per request. Lower this if your server is lagging. Do not increase past 32 unless you know what you are doing.",
    FCVAR_NOTIFY, true, 1.0, true, MAX_BEAMS*1.0);

    g_hCvarSurvivors = CreateConVar("l4d_path_to_goal_survivor", "1",
    "Allow survivors to request PTG.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);

    g_hCvarInfected = CreateConVar("l4d_path_to_goal_infected", "1",
    "Allow infected to request PTG.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);

    g_hCvarSpec = CreateConVar("l4d_path_to_goal_spec", "0",
    "Allow observers/spectators to request PTG.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);

    g_hCvarAlive = CreateConVar("l4d_path_to_goal_alive", "1",
    "Allow PTG request based on alive state: 0=all, 1=alive only, 2=dead only.",
    FCVAR_NOTIFY, true, 0.0, true, 2.0);

    g_hCvarBudget = CreateConVar("l4d_path_to_goal_budget", "0.5",
    "CPU budget in ms per GameFrame. Bigger budget draws PTG faster at the expense of server lag. 0 for infinite budget.",
    FCVAR_NOTIFY, true, 0.0, true, 1000.0);

    g_hCvarFinale = CreateConVar("l4d_path_to_goal_finale", "1",
    "On Finale maps, connect PTG to rescue vehicle... 0: ALWAYS, 1: FINALE STARTED, 2: RESCUE ARRIVED, 3: NEVER",
    FCVAR_NOTIFY, true, 0.0, true, 3.0);
    g_hCvarFinale.AddChangeHook(ConVarFinaleSetting);

    g_hCvarFinaleAuto = CreateConVar("l4d_path_to_goal_finale_auto", "0",
    "Automatically draw PTG to rescue vehicle for all clients. l4d_path_to_goal_finale must be less than 3.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);

    g_hCvarCooldown = CreateConVar("l4d_path_to_goal_cooldown", "2.0",
    "Cooldown in seconds between PTG calls. 0 for no cooldown. Zombie Master ignores this cooldown.",
    FCVAR_NOTIFY, true, 0.0, true, 1000.0);

    g_hCvarCustom = CreateConVar("l4d_path_to_goal_custom", CUSTOM_MATERIAL_DEFAULT,
    "Path to .vmt and .vtf inside /materials folder for custom beam style. If these are not in the base game: server needs fastdl, clients need Custom Content All.",
    FCVAR_NOTIFY);
    g_hCvarCustom.AddChangeHook(ConVarChangedCustom);

    g_hCvarTighten = CreateConVar("l4d_path_to_goal_tighten", "1.0",
    "Tighten static guide. Do not change this unless you understand the consequences.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hCvarTighten.AddChangeHook(ConVarPrepSetting);

    g_hCvarFix = CreateConVar("l4d_path_to_goal_fix", "1.0",
    "Fix poorly connected static guide cells. Do not change this unless you understand the consequences.",
    FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hCvarFix.AddChangeHook(ConVarPrepSetting);

  	g_hCvarMPGameMode = FindConVar("mp_gamemode");
  	g_hCvarMPGameMode.AddChangeHook(ConVarGameMode);

    HookEvent("round_start_post_nav",     evtPostNav,            EventHookMode_PostNoCopy); // -> same as evtRoundStart but sets nav_started=true
    HookEvent("round_start",              evtRoundStart,         EventHookMode_PostNoCopy);
    HookEvent("round_end",                evtRoundEnd,           EventHookMode_PostNoCopy);
    HookEvent("finale_win",               evtRoundEnd,           EventHookMode_PostNoCopy);
    HookEvent("mission_lost",             evtRoundEnd,           EventHookMode_PostNoCopy);
    HookEvent("map_transition",           evtRoundEnd,           EventHookMode_PostNoCopy);
    HookEvent("nav_blocked",              evtNavBlocked,         EventHookMode_Post);
    HookEvent("nav_generate",             evtNavGenerate,        EventHookMode_PostNoCopy);
	HookEvent("finale_start", 			  evtFinaleStart,        EventHookMode_PostNoCopy);
	HookEvent("finale_radio_start", 	  evtFinaleStart,        EventHookMode_PostNoCopy);
    HookEvent("finale_vehicle_ready", 	  evtFinaleVehicle,      EventHookMode_PostNoCopy);
    HookEntityOutput("trigger_finale",    "FinaleEscapeStarted", OnFinaleEscapeStarted);    // -> same as evtFinaleVehicle()
    if (g_bL4D2)
    {
        HookEvent("gauntlet_finale_start", 	  evtGauntletStart,  EventHookMode_PostNoCopy);
        HookEvent("finale_vehicle_incoming",  evtFinaleVehicle,  EventHookMode_PostNoCopy);
    }

    g_cCustomKeys = RegClientCookie("l4d_ptg_customkeys", "CustomKeys char array",    CookieAccess_Protected);
    g_cDuration =   RegClientCookie("l4d_ptg_duration",   "Beam duration",            CookieAccess_Protected);
    g_cBackward =   RegClientCookie("l4d_ptg_backward",   "Backward (red) beams",     CookieAccess_Protected);
    g_cHint =       RegClientCookie("l4d_ptg_hint",       "Hints",                    CookieAccess_Protected);
    g_cChat =       RegClientCookie("l4d_ptg_chat",       "Hints in chat or console", CookieAccess_Protected);
    g_cStyle =      RegClientCookie("l4d_ptg_style",      "Beam style index",         CookieAccess_Protected);
    
    AutoExecConfig(true, CONFIG_FILENAME); // this is queued, will run later

    // DEFAULT CONFIG //
    TempKeysEmpty[0] = ' ';
    TempKeysEmpty[1] = ' ';
    TempKeysEmpty[2] = ' ';
    TempKeysEmpty[3] = ' ';
    TempKeysEmpty[4] = ' ';
    TempKeysEmpty[5] = ' ';
    
    strcopy(TempKeysDefault,sizeof(TempKeysDefault),TempKeysEmpty);
    TempKeysDefault[4] = 'd'; // delay
    TempKeysDefault[5] = 's'; // sound

    for (int i = 1; i <= MaxClients; i++)
    {
        ResetTempPrefs(i,_,true);
        if (IsClientConnected(i) && AreClientCookiesCached(i))
            OnClientCookiesCached(i);
    }
    
    HookEvent("player_connect", Event_Connect, EventHookMode_Post);
}

// Read sourcemod/data/l4d_path_to_goal.cfg
bool ReadData()
{
    char path[PLATFORM_MAX_PATH];
    BuildPath(Path_SM, path, sizeof(path), "data/%s.cfg", PLUGIN_NAME);
    KeyValues kv = new KeyValues("ptg");
    if (!kv.ImportFromFile(path))
    {
        LogError("Failed to load %s", path);
        delete kv;
        return false;
    }
    ReadStyles(kv, "Styles");
    delete kv;
    return true;
}

void ReadStyles(KeyValues kv, const char[] section)
{
    kv.Rewind();
    if (!kv.JumpToKey(section) || !kv.GotoFirstSubKey(false)) return;
    char pathVmt[PLATFORM_MAX_PATH];
    CustomBeamStyle data;
    do
    {
        kv.GetSectionName(data.name, sizeof(data.name));
        kv.GetString(NULL_STRING, data.path, sizeof(data.path));
        TrimString(data.name);
        TrimString(data.path);
        if (!data.name[0] || !data.path[0])
        {
            LogError("Missing style name or file path in %s", section);
            continue;
        }
        FormatEx(pathVmt,PLATFORM_MAX_PATH,"materials/%s.vmt", data.path);
        if (!FileExists(pathVmt,true)) continue;
        if (g_iNumCustomStyles>=MAX_CUSTOMSTYLES)
        {
            LogError("Style %s skipped: maximum of %d styles reached.", data.name, MAX_CUSTOMSTYLES);
            break;
        }
        StringToLower(data.name);
        CustomStyleMap.SetValue(data.name,g_iNumCustomStyles+3);
        g_CustomStyles[g_iNumCustomStyles++] = data;
    }
    while (kv.GotoNextKey(false));
}

// OnMapStart() and OnMapEnd()
void UpdateStyles()
{
    if (g_iNumCustomStyles<=0) return;
    char pathVmt[PLATFORM_MAX_PATH], pathRel[PLATFORM_MAX_PATH], pathVtf[PLATFORM_MAX_PATH];
    bool fastdl = FastDL();
    for (int i = 0; i < g_iNumCustomStyles; i++)
    {
        g_CustomStyles[i].modelIndex = 0;
        if (!map_started) continue;
        
        FormatEx(pathVmt,PLATFORM_MAX_PATH,"materials/%s.vmt", g_CustomStyles[i].path);
        g_CustomStyles[i].modelIndex = GetModelIndex(pathVmt);
        if (g_CustomStyles[i].modelIndex>0) continue;

        FormatEx(pathRel,PLATFORM_MAX_PATH,"%s.vmt", g_CustomStyles[i].path);
        g_CustomStyles[i].modelIndex = GetModelIndex(pathRel);
        if (g_CustomStyles[i].modelIndex>0) continue;
        
        g_CustomStyles[i].modelIndex = PrecacheModel(pathRel); // not precached, we have to add to download table ourselves
        if (g_CustomStyles[i].modelIndex>0 && fastdl)
        {
            AddFileToDownloadsTable(pathVmt);
            FormatEx(pathVtf,PLATFORM_MAX_PATH,"materials/%s.vtf", g_CustomStyles[i].path);
            if (FileExists(pathVtf,true)) AddFileToDownloadsTable(pathVtf);
        }
    }
}

public void OnMapStart()
{
	g_bMapFail = false;
    map_started = true;
    
    Guide_Cleanup();

    // Randomize colors
    color_forward = {0,231,0,249};
    color_forward[0] = GetRandomInt(0,20);
    color_forward[1] += GetRandomInt(-10,10);
    color_forward[2] = GetRandomInt(0,20);

    color_backward = {128,0,0,128};
    color_backward[0] += GetRandomInt(-5,5);
    color_backward[1] = GetRandomInt(0,10);
    color_backward[2] = GetRandomInt(0,10);
    
    g_iLaser = PrecacheModel(VMT_LASERBEAM, true);
    g_iLaserWhite = PrecacheModel(VMT_LASERBEAM_WHITE, true);
    CustomChanged();
    UpdateStyles();
    
    g_bSound = PrecacheSound(SOUND_BEAM_ON) && PrecacheSound(SOUND_BEAM_OFF);
    PrecacheSound(SOUND_DENY);
    
    t_nav = -1.0;
}

public void OnEntityCreated(int entity, const char[] classname)
{
    if (!g_bDynamicWater && strncmp(classname,"func_water",10,false)==0) g_bDynamicWater = true;
}

// Called by every plugin after they have all started.
public void OnAllPluginsLoaded()
{
    elevator_available = GetFeatureStatus(FeatureType_Native,"L4D_NavArea_GetElevator")==FeatureStatus_Available; // introduced elevator, ladder and getZ at the same time.
    blocked_available = GetFeatureStatus(FeatureType_Native,"L4D_NavArea_IsBlocked")==FeatureStatus_Available;
    if (!elevator_available || !blocked_available) LogMessage("Please update l4dhooks for better performance.");
    g_hCvarZM = FindConVar("zm_enable"); // check if zombie master is active
    Check_Guidable();
    if (!g_bLate) return;
    g_bLate = false;
    if (!L4D_HasMapStarted()) return;
    map_started = true;
    round_started = true;
    nav_started = true;
    if (!L4D_IsFinaleActive()) return;
    // ignore "fake" VScript finales
    int entity = FindEntityByClassname(-1, "trigger_finale");
    finale = entity>0 && IsValidEntity(entity);
    if (!finale) return;
    int stage;
    if (g_bL4D2)
    {
        stage = L4D2_GetCurrentFinaleStage();
        switch (stage)
        {
            case FINALE_GAUNTLET_1,FINALE_GAUNTLET_2,FINALE_GAUNTLET_BOSS,FINALE_GAUNTLET_BOSS_INCOMING,
                 FINALE_GAUNTLET_HORDE, FINALE_GAUNTLET_HORDE_BONUSTIME, FINALE_GAUNTLET_START:
            {
                finale_gauntlet = true;
            }
            case FINALE_GAUNTLET_ESCAPE:
            {
                finale_gauntlet = true;
                finale_rescue = true;
            }
            case FINALE_HORDE_ESCAPE:
            {
                finale_rescue = true;
            }
        }
    }
    else
    {
        finale_rescue = true; // too much work to check for hammerids, assume the vehicle is ready
    }
    #if DEBUG
        LogMessage("Late start finale %d %d, finale stage %d", finale_gauntlet, finale_rescue, stage);
    #endif
}

public void OnMapEnd()
{
    Guide_Cleanup();
    g_bMapFail = false;
    map_started = false;
    nav_started = false;
    RoundChanged();
    t_nav = -1.0;
    g_iLaser = 0;
    g_iLaserWhite = 0;
    CustomChanged();
    UpdateStyles();
    g_bSound = false;
}

public void OnPluginEnd()
{
    Guide_Cleanup();
}

void ConVarChanged_Cvars(ConVar convar, const char[] oldValue, const char[] newValue)
{
    GetCvars();
}

void ConVarChangedCustom(ConVar convar, const char[] oldValue, const char[] newValue)
{
    if (strcmp(oldValue,newValue)==0) return;
    CustomChanged();
}

// Called when the map has loaded, servercfgfile (server.cfg) has been executed, and all plugin configs are done executing.
public void OnConfigsExecuted()
{
    GetCvars();
    Check_Guidable();
}

stock void CustomChanged()
{
    g_iLaserCustom = 0;
    if (!map_started) return;
    char base[PLATFORM_MAX_PATH];
    g_hCvarCustom.GetString(base,PLATFORM_MAX_PATH);
    TrimString(base);
    if (!base[0]) strcopy(base,PLATFORM_MAX_PATH,CUSTOM_MATERIAL_DEFAULT);

    char pathVmt[PLATFORM_MAX_PATH];
    FormatEx(pathVmt,PLATFORM_MAX_PATH,"materials/%s.vmt", base);
    if (!FileExists(pathVmt,true))
    {
        strcopy(base,PLATFORM_MAX_PATH,CUSTOM_MATERIAL_DEFAULT);
        FormatEx(pathVmt,PLATFORM_MAX_PATH,"materials/%s.vmt", base);
    }
    g_iLaserCustom = GetModelIndex(pathVmt);
    if (g_iLaserCustom>0) return;

    char pathRel[PLATFORM_MAX_PATH];
    FormatEx(pathRel,PLATFORM_MAX_PATH,"%s.vmt", base);
    g_iLaserCustom = GetModelIndex(pathRel);
    if (g_iLaserCustom>0) return;
    
    g_iLaserCustom = PrecacheModel(pathRel); // not precached, we have to add to download table ourselves
    if (g_iLaserCustom>0 && FastDL())
    {
        AddFileToDownloadsTable(pathVmt);
        char pathVtf[PLATFORM_MAX_PATH];
        FormatEx(pathVtf,PLATFORM_MAX_PATH,"materials/%s.vtf", base);
        if (FileExists(pathVtf,true)) AddFileToDownloadsTable(pathVtf);
    }
}

stock int GetModelIndex(const char[] model)
{
    int table = FindStringTable("modelprecache");
    if (table == INVALID_STRING_TABLE) return -1;
    return FindStringIndex(table, model);
}

// Check if fastDL is configured before adding files to download table
stock bool FastDL()
{
    ConVar allowdownload = FindConVar("sv_allowdownload");
    if (allowdownload && allowdownload.BoolValue)
    {
        ConVar g_hDownloadUrl = FindConVar("sv_downloadurl");
        if (g_hDownloadUrl)
        {
            char currentUrl[4];
            g_hDownloadUrl.GetString(currentUrl,sizeof(currentUrl));
            TrimString(currentUrl);
            if (currentUrl[0]) return true;
        }
    }
    return false;
}

void OnFinaleEscapeStarted(const char[] output, int activator, int caller, float delay)
{
    FinaleVehicleReady();
}

void evtFinaleVehicle(Event event, const char[] name, bool dontBroadcast)
{
    FinaleVehicleReady();
}

stock void FinaleVehicleReady()
{
    #if DEBUG
    LogMessage("FinaleVehicleReady");
    #endif
    if (!finale) return;
    finale_rescue = true;
    if (!PTG_Allowed()) return;
    if (g_hCvarFinale.IntValue==FINALE_NEVER) return;
    if (guide_ready && !finale_stitched && should_stitch_finale()) Guide_Cleanup();
    if ((!guide_ready || should_stitch_finale()) && g_hCvarFinaleAuto.BoolValue) CreateTimer(2.0,Timer_Guide_All_Clients,5.0,TIMER_FLAG_NO_MAPCHANGE);
}

void evtFinaleStart(Event event, const char[] name, bool dontBroadcast)
{
    #if DEBUG
    LogMessage("evtFinaleStart");
    #endif
    finale = true;
    if (!PTG_Allowed()) return;
    CreateTimer(0.1,FinalePost,_,TIMER_FLAG_NO_MAPCHANGE);
}

void evtGauntletStart(Event event, const char[] name, bool dontBroadcast)
{
    #if DEBUG
    LogMessage("evtGauntletStart");
    #endif
    if (finale_stitched && !use_gauntlet_logic()) Guide_Cleanup(); // need to recalculate
    finale = true;
    finale_gauntlet = true;
    if (!PTG_Allowed()) return;
    CreateTimer(0.1,FinalePost,_,TIMER_FLAG_NO_MAPCHANGE);
}

Action FinalePost(Handle timer)
{
    if (!PTG_Allowed()) return Plugin_Stop;
    if (guide_ready && !finale_stitched && should_stitch_finale()) Guide_Cleanup();
    return Plugin_Stop;
}

void evtPostNav(Event event, const char[] name, bool dontBroadcast)
{
    #if DEBUG>1
        LogMessage("round_start_post_nav");
    #endif
    nav_started = true;
    RoundStarted();
    NavChanged();
}

void evtRoundStart(Event event, const char[] name, bool dontBroadcast)
{
    RoundStarted();
}

stock void RoundStarted()
{
    #if DEBUG>1
        LogMessage("RoundStarted");
    #endif
    RoundChanged();
    round_started = true;
}

public void L4D1_OnSavingEntities_Post(int info_changelevel, Address Kv)
{
    RoundChanged();
}

public void L4D2_OnSavingEntities_Post(int info_changelevel)
{
    RoundChanged();
}

void evtRoundEnd(Event event, const char[] name, bool dontBroadcast)
{
    RoundChanged();
}

stock void RoundChanged()
{
    #if DEBUG>1
        LogMessage("RoundChanged");
    #endif
    t_finale_auto = -1.0;
    finale = false;
    finale_rescue = false;
    finale_gauntlet = false;
    Guide_Cleanup();
    beams_cooldown_reset(_,true); // reset cooldowns and requests
    round_started = false;
}

void evtNavBlocked(Event event, const char[] name, bool dontBroadcast)
{
    if (!map_started || !gamemode_guidable || !nav_started) return;
    if (g_bFlowRecomputeHooked && !finale) return;
    if ( !guide_ready && !PrepBusy() && t_nav>=(GetGameTime()+NAV_COOLDOWN) ) return; // already handled this tick
    int area = event.GetInt("area");
    if (area<=0) return;
    Address navArea = L4D_GetNavAreaByID(area);
    if (!navArea_escape(navArea)) return;
    NavChanged();
    #if DEBUG>1
    bool blocked = event.GetBool("blocked");
    LogMessage("nav_blocked %d id %d address %d", blocked, area, navArea);
    #endif
}

void evtNavGenerate(Event event, const char[] name, bool dontBroadcast)
{
    #if DEBUG>1
    LogMessage("nav_generate");
    #endif
    nav_started = true;
    NavChanged();
}

void ConVarGameMode(ConVar convar, const char[] oldValue, const char[] newValue)
{
	if (strcmp(oldValue,newValue)==0) return;
    RequestFrame(Check_Guidable);
}

// Finale cvar changed, may need to redraw.
void ConVarFinaleSetting(ConVar convar, const char[] oldValue, const char[] newValue)
{
	if (strcmp(oldValue,newValue)==0) return;
    if (!g_bFoundRescueVehicle || (!guide_ready && !PrepBusy())) return;
    Guide_Cleanup();
}

void ConVarPrepSetting(ConVar convar, const char[] oldValue, const char[] newValue)
{
	if (strcmp(oldValue,newValue)==0) return;
    if (guide_ready || PrepBusy()) Guide_Cleanup();
}

Action CmdRecalculate(int client, int args)
{
    g_bMapFail = false; // force recalculation
    if (!PTG_Allowed())
    {
        ReplyToCommand(client, "[PTG] %t", "ptg_disabled");
        if (IsValidClient(client)) EmitSoundToClient(client,SOUND_DENY);
        return Plugin_Handled;
    }
    if (!PrepBusy() && !is_prep_cooldown()) Guide_Prep();
    else
    {
        if (IsValidClient(client)) EmitSoundToClient(client,SOUND_DENY);
        ReplyToCommand(client, "[PTG] %t", "ptg_busy");
    }
    return Plugin_Handled;
}

Action CmdPrint(int client, int args)
{
    if (!guide_ready || g_GuideCells==null || g_GuideCells.Length<=0) return Plugin_Handled;
    Cell cell;
    ReplyToCommand(client, "index navID flow (pos) fixed");
    for (int i = 0; i < g_GuideCells.Length; i++)
    {
        g_GuideCells.GetArray(i,cell,sizeof(Cell));
        ReplyToCommand(client, "%d %d %.1f (%.1f %.1f %.1f) %d", i, cell.navArea!=Address_Null ? L4D_GetNavAreaID(cell.navArea) : -1, cell.flow, cell.center[0], cell.center[1], cell.center[2], cell.fixed);
    }
    return Plugin_Handled;
}

#if DEBUG
Action CmdValidate(int client, int args)
{
    if (!guide_ready || g_GuideCells == null || g_GuideCells.Length<1) return Plugin_Handled;
    int i = 0;
    if (args>0)
    {
        i = GetCmdArgInt(1);
        if (i<0) i = 0;
        else if (i>=g_GuideCells.Length) i = g_GuideCells.Length-1;
    }
    else if (IsValidClient(client))
    {
        float origin[3];
        Cell c;
        float best = -1.0;
        GetClientAbsOrigin(client,origin);
        for (int k = 0; k < g_GuideCells.Length; k++)
        {
            g_GuideCells.GetArray(k,c,sizeof(Cell));
            float d = GetVectorDistance(origin,c.center,true);
            if (best<0.0 || d<best) { best = d; i = k; }
        }
    }

    Cell cell, cell_before, cell_after;
    
    g_GuideCells.GetArray(i,cell,sizeof(Cell));
    ReplyToCommand(client, "%d %d %.1f (%.1f %.1f %.1f)", i, cell.navArea, cell.flow, cell.center[0], cell.center[1], cell.center[2]);
    ReplyToCommand(client, "valid ground %d", valid_ground(cell.center));
    if (IsValidClient(client))
    {
        float pos_down[3], pos_up[3];
        pos_down = cell.center; pos_down[2] -= 1000.0;
        pos_up = cell.center; pos_up[2] += 1000.0;
        DrawBeam(client,pos_down,pos_up);
    }
    bool cell_behind = (i-1)>=0;
    bool cell_ahead = (i+1)<g_GuideCells.Length;

    if (cell_behind)
    {
        g_GuideCells.GetArray(i-1,cell_before,sizeof(Cell));
        ReplyToCommand(client, "behind LOS %d (hit %d props %d flags %d name %s)",
        twopos_traversable(cell_before.center,cell.center), g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags, g_sHitSurfaceName);
    }
    if (cell_ahead)
    {
        g_GuideCells.GetArray(i+1,cell_after,sizeof(Cell));
        ReplyToCommand(client, "ahead LOS %d (hit %d props %d flags %d name %s)",
        twopos_traversable(cell_after.center,cell.center), g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags, g_sHitSurfaceName);
    }
    if (cell_behind && cell_ahead)
    {
        ReplyToCommand(client, "ahead-behind LOS %d (hit %d props %d flags %d name %s) mid-ground %d",
        twopos_traversable(cell_after.center,cell_before.center), g_iHitEntity, g_iHitSurfaceProps, g_iHitSurfaceFlags, g_sHitSurfaceName, midpoint_valid_ground(cell_after.center,cell_before.center));
    }
    return Plugin_Handled;
}
#endif

Action CmdRescue(int client, int args)
{
    L4D2_SendInRescueVehicle();
    return Plugin_Handled;
}

Action CmdGround(int client, int args)
{
    if (!IsValidClient(client) || IsFakeClient(client)) return Plugin_Stop;
    float pos[3];
    GetEntPropVector(client, Prop_Send, "m_vecOrigin", pos);
    ReplyToCommand(client,"Ground %d",valid_ground(pos));
    return Plugin_Handled;
}

Action CmdRecomputeFlow(int client, int args)
{
    if (g_hRecomputeFlow == null) return Plugin_Handled;
    Address ptr_navmesh = L4D_GetPointer(POINTER_NAVMESH);
    if (ptr_navmesh == Address_Null) return Plugin_Handled;
    SDKCall(g_hRecomputeFlow,ptr_navmesh);
    return Plugin_Handled;
}

public void OnClientPutInServer(int client)
{
    if (!IsValidClient(client) || IsFakeClient(client)) return;
    beams_cooldown_reset(client,true); // reset cooldown and last request for this client
    ClearRequest(client);
    g_iMenuPage[client] = 0;
    tClientRequest[client] = 0.0;
}

public void OnClientDisconnect(int client)
{
    beams_cooldown_reset(client,true); // reset cooldown and last request for this client
    ClearRequest(client);
    if (client<=0 || client>MaxClients) return;
    g_iMenuPage[client] = 0;
    tClientRequest[client] = 0.0;
}

// This fires only on first connect to server, and does not fire between map changes
void Event_Connect(Event event, const char[] name, bool dontBroadcast)
{
    if (event.GetInt("bot")) return;
    int client = event.GetInt("index")+1;
    if (client<=0 || client>MaxClients) return;
    ResetTempPrefs(client,_,true);
    beams_cooldown_reset(client,true); // reset cooldown and last request for this client
    ClearRequest(client);
    g_iMenuPage[client] = 0;
    tClientRequest[client] = 0.0;
}

public void OnClientCookiesCached(int client)
{
    if (!IsClientConnected(client) || IsFakeClient(client)) return;
    SyncPrefs(client);
    RefreshMenu(client);
}

// Plugin start or player_connect -> reset temporary prefs to default
stock void ResetTempPrefs(int client, bool empty = false, bool first_join = false)
{
    if (client<=0 || client>MaxClients) return;
    strcopy(g_TempPrefs[client].CustomKeys, MAXCUSTOMKEYS, empty ? TempKeysEmpty : TempKeysDefault);
    g_TempPrefs[client].Backward = BACKWARD_DEFAULT>0;
    g_TempPrefs[client].Duration = DURATION_DEFAULT;
    g_TempPrefs[client].Hint =     HINT_DEFAULT>0;
    g_TempPrefs[client].Chat =     CHAT_DEFAULT>0;
    g_TempPrefs[client].Style =    0;
    g_TempPrefs[client].updated =  !first_join;
    g_TempPrefs[client].synced =   false;
}

// Reconcile differences between persistent cookie prefs and temporary client index prefs.
stock void SyncPrefs(int client, bool force = false)
{
    if (!IsClientConnected(client) || IsFakeClient(client) || !AreClientCookiesCached(client) || (!force && g_TempPrefs[client].synced)) return;
    if (g_TempPrefs[client].updated)
    {
        // Client index storage takes preference over cookies.
        g_cBackward.SetInt(client,g_TempPrefs[client].Backward);
        g_cDuration.SetFloat(client,g_TempPrefs[client].Duration);
        g_cHint.SetInt(client,g_TempPrefs[client].Hint);
        g_cChat.SetInt(client,g_TempPrefs[client].Chat);
        g_cStyle.SetInt(client,g_TempPrefs[client].Style);
        g_cCustomKeys.Set(client,g_TempPrefs[client].CustomKeys);
    }
    else
    {
        // Cookies take preference over client index storage.        
        g_TempPrefs[client].Backward = g_cBackward.GetInt(client,BACKWARD_DEFAULT)>0;
        g_TempPrefs[client].Duration = g_cDuration.GetFloat(client,DURATION_DEFAULT);
        g_TempPrefs[client].Hint =     g_cHint.GetInt(client,HINT_DEFAULT)>0;
        g_TempPrefs[client].Chat =     g_cChat.GetInt(client,CHAT_DEFAULT)>0;
        g_TempPrefs[client].Style =    g_cStyle.GetInt(client,0);
        g_cCustomKeys.Get(client,g_TempPrefs[client].CustomKeys,MAXCUSTOMKEYS); // Empty cookies initialize to '\0' which might make strcopy do nothing.
        if (!g_TempPrefs[client].CustomKeys[0]) strcopy(g_TempPrefs[client].CustomKeys, MAXCUSTOMKEYS, TempKeysDefault);
    }
    g_TempPrefs[client].synced = true;
}

Action CmdRequestGuide(int client, int args)
{
    if (!IsValidClient(client) || IsFakeClient(client))
    {
        ClearRequest(client);
        return Plugin_Handled;
    }
    float t_now = GetGameTime();
    if (FloatAbs(tClientRequest[client]-t_now)<0.1) return Plugin_Handled; // anti-spam
    tClientRequest[client] = t_now;
    UpdateClientPreferredChannel(client,GetCmdReplySource());
    if (!PTG_Allowed())
    {
        RespondClientPreferredChannel(client, "[PTG] %t", "ptg_disabled");
        EmitSoundToClient(client,SOUND_DENY);
        return Plugin_Handled;
    }
    if (args>0)
    {
        ResetTempPrefs(client,true); // empty
        UpdateClientPreferredChannel(client,GetCmdReplySource());
        char arg[64];
        int i = 1;
        while (i<=args)
        {
            GetCmdArg(i,arg,sizeof(arg));
            TrimString(arg);
            if (arg[0])
            {
                StringToLower(arg);
                ProcessArgPref(client,arg);
            }
            i += 1;
        }
        SyncPrefs(client,true);
    }
    RefreshMenu(client);
    RequestGuide(client,
                 g_TempPrefs[client].Duration,
                 g_TempPrefs[client].Backward,
                 true,
                 g_TempPrefs[client].Hint,
                 true);
    return Plugin_Handled;
}

// Read client intent from command arguments.
stock void ProcessArgPref(int client, char arg[64])
{
    int styleIndex;
    if (CustomStyleMap.GetValue(arg,styleIndex))
    {
        g_TempPrefs[client].Style = styleIndex;
        return;
    }
    switch (arg[0])
    {
        case 'a':
        {
            g_TempPrefs[client].CustomKeys[3] = 'a'; // arrow. beam increases in width from start to end
            return;
        }
        case 'b':
        {
            g_TempPrefs[client].Backward = true; // backward
            return;
        }
        case 'c':
        {
            if (strncmp(arg,"ch",2,false)==0) UpdateClientPreferredChannel(client,SM_REPLY_TO_CHAT); // chat
            else if (strncmp(arg,"co",2,false)==0) UpdateClientPreferredChannel(client,SM_REPLY_TO_CONSOLE); // console
            else if (g_iLaserCustom>0) g_TempPrefs[client].Style = 2; // custom
            return;
        }
        case 'd':
        {
            g_TempPrefs[client].CustomKeys[4] = 'd'; // delay
            return;
        }
        case 's':
        {
            if (strncmp(arg,"sm",2,false)==0)      g_TempPrefs[client].CustomKeys[2] = 's'; // small
            else if (strncmp(arg,"sh",2,false)==0) g_TempPrefs[client].CustomKeys[1] = 's'; // shake
            else if (strncmp(arg,"so",2,false)==0) g_TempPrefs[client].CustomKeys[5] = 's'; // sound
            return;
        }
        case 'l':
        {
            g_TempPrefs[client].CustomKeys[2] = 'l'; // large
            return;
        }
        case 'w':
        {
            if (g_iLaserWhite>0) g_TempPrefs[client].Style = 1; // wallhack
            return;
        }
        case 'n':
        {
            if (strncmp(arg,"nod",3,false)==0)          g_TempPrefs[client].CustomKeys[4] = ' ';                  // nodelay
            else if (strncmp(arg,"nosh",4,false)==0)    g_TempPrefs[client].CustomKeys[1] = ' ';                  // noshake
            else if (strncmp(arg,"nos",3,false)==0)     g_TempPrefs[client].CustomKeys[5] = ' ';                  // nosound
            else if (strncmp(arg,"noh",3,false)==0)     g_TempPrefs[client].Hint = false;                         // nohint
            else if (strncmp(arg,"nob",3,false)==0)     g_TempPrefs[client].Backward = false;                     // nobackward
            else if (strncmp(arg,"noc",3,false)==0)     UpdateClientPreferredChannel(client,SM_REPLY_TO_CONSOLE); // nochat
            else if (strncmp(arg,"normal",6,false)==0)                                                            // normal
            {
                g_TempPrefs[client].CustomKeys[2] = ' ';                                                          // normal size
                g_TempPrefs[client].Style = 0;                                                                    // normal beam effect
            }
            return;
        }
        case 'h':
        {
            g_TempPrefs[client].Hint = true; // hint
            return;
        }
    }
    float duration_new;
    if (StringToFloatEx(arg,duration_new) != strlen(arg)) return;
    if (duration_new>=0.1 && duration_new<=25.0) g_TempPrefs[client].Duration = duration_new;
}

Action CmdMenu(int client, int args)
{
    if (!IsValidClient(client) || IsFakeClient(client)) return Plugin_Handled;
    UpdateClientPreferredChannel(client,GetCmdReplySource());
    if (!PTG_Allowed())
    {
        RespondClientPreferredChannel(client, "[PTG] %t", "ptg_disabled");
        EmitSoundToClient(client,SOUND_DENY);
        return Plugin_Handled;
    }
    ShowMenu(client,true);
    return Plugin_Handled;
}

void create_menu()
{
    menu_ptg = new Menu(main_menu_Handler, MENU_ACTIONS_DEFAULT|MenuAction_DisplayItem);
    menu_ptg.OptionFlags = MENUFLAG_NO_SOUND|MENUFLAG_BUTTON_EXIT;
    menu_ptg.SetTitle("l4d_path_to_goal");
    menu_ptg.AddItem("", "!ptg");     // 0
    menu_ptg.AddItem("", "Duration"); // 1
    menu_ptg.AddItem("", "Backward"); // 2
    menu_ptg.AddItem("", "Style");    // 3
    menu_ptg.AddItem("", "Delay");    // 4
    menu_ptg.AddItem("", "Sound");    // 5
    menu_ptg.AddItem("", "Size");     // 6
    menu_ptg.AddItem("", "Arrow");    // 7
    menu_ptg.AddItem("", "Shake");    // 8
    menu_ptg.AddItem("", "Hint");     // 9
    menu_ptg.AddItem("", "Chat");     // 10
    menu_ptg.AddItem("", "Reset");    // 11
}

// Open menu regardless
void ShowMenu(int client, bool start = false)
{
    if (!IsValidClient(client) || IsFakeClient(client)) return;
    if (!menu_ptg) create_menu();
    if (start)
    {
        if (!menu_ptg.Display(client,MENU_TIME_FOREVER)) g_iMenuPage[client] = 0;
        return;
    }
    int page = g_iMenuPage[client]>0 ? g_iMenuPage[client] : 1;
    if (!menu_ptg.DisplayAt(client,(page-1)*menu_ptg.Pagination,MENU_TIME_FOREVER)) g_iMenuPage[client] = 0;
}

// Update menu only if it's open
void RefreshMenu(int client)
{
    if (!menu_ptg || client<=0 || client>MaxClients) return;
    if (g_iMenuPage[client]>0 && IsValidClient(client) && !IsFakeClient(client)) ShowMenu(client);
}

static char display[64];

int main_menu_Handler(Menu menu, MenuAction action, int param1, int param2)
{
    switch(action) 
    {
        case MenuAction_Cancel: 
        {
            if (0<param1<=MaxClients) g_iMenuPage[param1] = 0;
        }
        case MenuAction_DisplayItem:
        {
            if (param1<=0 || param1>MaxClients) return 0;
            int pagination = menu.Pagination;
            g_iMenuPage[param1] = pagination>0 ? param2/pagination+1 : 1;
            switch (param2)
            {
                case 1: // Duration
                {
                    FormatEx(display, sizeof(display), "Duration: %.1f s", g_TempPrefs[param1].Duration);
                    return RedrawMenuItem(display);
                }
                case 2: // Backward
                {
                    FormatEx(display, sizeof(display), "Backward %T", g_TempPrefs[param1].Backward ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 3: // Style
                {
                    GetStyleName(g_TempPrefs[param1].Style,display);
                    Format(display, sizeof(display), "Style: %s", display);
                    return RedrawMenuItem(display);
                }
                case 4: // Delay
                {
                    FormatEx(display, sizeof(display), "Delay %T", g_TempPrefs[param1].CustomKeys[4]=='d' ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 5: // Sound
                {
                    FormatEx(display, sizeof(display), "Sound %T", g_TempPrefs[param1].CustomKeys[5]=='s' ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 6: // Size
                {
                    switch (g_TempPrefs[param1].CustomKeys[2])
                    {
                        case 's': FormatEx(display, sizeof(display), "Size: Small");
                        case 'l': FormatEx(display, sizeof(display), "Size: Large");
                        default:  FormatEx(display, sizeof(display), "Size: Normal");
                    }
                    return RedrawMenuItem(display);
                }
                case 7: // Arrow
                {
                    FormatEx(display, sizeof(display), "Arrow %T", g_TempPrefs[param1].CustomKeys[3]=='a' ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 8: // Shake
                {
                    FormatEx(display, sizeof(display), "Shake %T", g_TempPrefs[param1].CustomKeys[1]=='s' ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 9: // Hint
                {
                    FormatEx(display, sizeof(display), "Hint %T", g_TempPrefs[param1].Hint ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
                case 10: // Chat
                {
                    FormatEx(display, sizeof(display), "Chat %T", g_TempPrefs[param1].Chat ? "On" : "Off", param1);
                    return RedrawMenuItem(display);
                }
            }
        }
        case MenuAction_Select:
        {
            if (param1<=0 || param1>MaxClients) return 0;
            switch(param2)
        	{
                case 0: // PTG
                {
                    RequestGuide(param1,
                                 g_TempPrefs[param1].Duration,
                                 g_TempPrefs[param1].Backward,
                                 true,
                                 g_TempPrefs[param1].Hint,
                                 true);
                }
                case 1: // Duration
                {
                    g_TempPrefs[param1].Duration -= 3.0;
                    if (g_TempPrefs[param1].Duration<3.0) g_TempPrefs[param1].Duration = 9.0;
                    if (AreClientCookiesCached(param1)) g_cDuration.SetFloat(param1,g_TempPrefs[param1].Duration);
                }
                case 2: // Backward
                {
                    g_TempPrefs[param1].Backward = !g_TempPrefs[param1].Backward;
                    if (AreClientCookiesCached(param1)) g_cBackward.SetInt(param1,g_TempPrefs[param1].Backward);
                }
                case 3: // Style
                {
                    g_TempPrefs[param1].Style += 1;
                    if (g_TempPrefs[param1].Style<0 || g_TempPrefs[param1].Style>=(g_iNumCustomStyles+3))
                        g_TempPrefs[param1].Style = 0;
                    if (AreClientCookiesCached(param1)) g_cStyle.SetInt(param1,g_TempPrefs[param1].Style);
                }   
                case 4: // Delay
                {
                    SwitchBoolKey(param1,4,'d');
                }
                case 5: // Sound
                {
                    SwitchBoolKey(param1,5,'s');
                }
                case 6: // Size
                {
                    SwitchTripleKey(param1,2,'s',' ','l');
                }
                case 7: // Arrow
                {
                    SwitchBoolKey(param1,3,'a');
                }
                case 8: // Shake
                {
                    SwitchBoolKey(param1,1,'s');
                }
                case 9: // Hint
                {
                    g_TempPrefs[param1].Hint = !g_TempPrefs[param1].Hint;
                    if (AreClientCookiesCached(param1)) g_cHint.SetInt(param1,g_TempPrefs[param1].Hint);
                }
                case 10: // Chat
                {
                    g_TempPrefs[param1].Chat = !g_TempPrefs[param1].Chat;
                    if (AreClientCookiesCached(param1)) g_cChat.SetInt(param1,g_TempPrefs[param1].Chat);
                }
                case 11: // Reset
                {
                    ResetTempPrefs(param1); // default
                    SyncPrefs(param1,true);
                }
        	}
            if (param2>0) g_TempPrefs[param1].updated = true;
            ShowMenu(param1);
        }
    }
	return 0;
}

// Flip client CustomKeys value at index i. ON is val, OFF is space
stock void SwitchBoolKey(const int client, const int i, const char val)
{
    switch (g_TempPrefs[client].CustomKeys[i])
    {
        case 0,' ': g_TempPrefs[client].CustomKeys[i] = val;
        default:    g_TempPrefs[client].CustomKeys[i] = ' ';
    }
    if (AreClientCookiesCached(client)) g_cCustomKeys.Set(client,g_TempPrefs[client].CustomKeys);
}

// Cycle client CustomKeys index i value between val1, val2 and val3. val2 is the default value.
stock void SwitchTripleKey(const int client, const int i, const char val1, const char val2, const char val3)
{
    if (g_TempPrefs[client].CustomKeys[i]==val1 || g_TempPrefs[client].CustomKeys[i]==0) g_TempPrefs[client].CustomKeys[i] = val2;
    else if (g_TempPrefs[client].CustomKeys[i]==val2) g_TempPrefs[client].CustomKeys[i] = val3;
    else g_TempPrefs[client].CustomKeys[i] = val1;
    if (AreClientCookiesCached(client)) g_cCustomKeys.Set(client,g_TempPrefs[client].CustomKeys);
}

// Fired client command from console or chat.
stock void UpdateClientPreferredChannel(int client, ReplySource source)
{
    g_TempPrefs[client].Chat = source==SM_REPLY_TO_CHAT;
    if (AreClientCookiesCached(client)) g_cChat.SetInt(client,g_TempPrefs[client].Chat);
}

public void OnGameFrame()
{
    ProcessPTG();
}

// NATIVE //
void Native_RequestGuide(Handle plugin, int numParams)
{
    if (!PTG_Allowed()) return;
    int client = (numParams>0) ? GetNativeCell(1) : -1;
    if (!IsValidClient(client) || IsFakeClient(client)) return;
    float duration = (numParams>1) ? view_as<float>(GetNativeCell(2)) : 5.0;
    bool backward = (numParams>2) ? view_as<bool>(GetNativeCell(3)) : false;
    bool join_client = (numParams>3) ? view_as<bool>(GetNativeCell(4)) : true;
    bool hint = (numParams>4) ? view_as<bool>(GetNativeCell(5)) : true;
    RequestGuide(client,duration,backward,join_client,hint,hint);
}