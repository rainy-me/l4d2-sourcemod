#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <dhooks>
#include <left4dhooks>

#define GAMEDATA              "l4d2_silent_si_fix"

#define SMOKER_IDLE_INTERVAL  2.45
#define HUNTER_GROWL_INTERVAL 2.6
#define JOCKEY_IDLE_INTERVAL  1.7
#define CHARGER_IDLE_INTERVAL 1.7
#define RECOVERY_INTERVAL     0.5
#define JOCKEY_CUE_RANGE      500.0

// 플러그인이 alert를 낸 뒤 이 시간 동안 엔진의 alert를 막는다 (가장 긴 alert가 약 3초)
#define ALERT_BLOCK_TIME      3.0

// 이 거리 안의 생존자에게는 게임이 보내지 않은 목소리도 보낸다
#define VOICE_RANGE           1500.0

// CountdownTimer 안의 위치
#define TIMER_DURATION        4
#define TIMER_TIMESTAMP       8

ConVar      g_hConVarAutoConvars;

bool        g_bVoiceRangeHooked;
bool        g_bRoundEnded;
bool        g_bEmitting[MAXPLAYERS + 1];
bool        g_bIdleCue[MAXPLAYERS + 1];     // 헌터의 웅크림이나 자키의 생존자 포착을 이미 처리했는지
float       g_fAlertTime[MAXPLAYERS + 1];
float       g_fJockeyCueTime[MAXPLAYERS + 1];
Handle      g_hIdleTimer[MAXPLAYERS + 1];

int         g_iOffsetVocalizeTimer;
float       g_fSavedDuration[MAXPLAYERS + 1];
float       g_fSavedTimestamp[MAXPLAYERS + 1];

static char g_sSmokerAlert[][] = {
    "player/smoker/voice/alert/smoker_alert_01.wav",
    "player/smoker/voice/alert/smoker_alert_02.wav",
    "player/smoker/voice/alert/smoker_alert_03.wav",
    "player/smoker/voice/alert/smoker_alert_04.wav",
    "player/smoker/voice/alert/smoker_alert_05.wav",
    "player/smoker/voice/alert/smoker_alert_06.wav"
};
static char g_sHunterAlert[][] = {
    "player/hunter/voice/alert/hunter_alert_01.wav",
    "player/hunter/voice/alert/hunter_alert_02.wav",
    "player/hunter/voice/alert/hunter_alert_03.wav",
    "player/hunter/voice/alert/hunter_alert_04.wav",
    "player/hunter/voice/alert/hunter_alert_05.wav"
};
static char g_sJockeyAlert[][] = {
    "player/jockey/voice/alert/jockey_02.wav",
    "player/jockey/voice/alert/jockey_04.wav"
};
static char g_sChargerAlert[][] = {
    "player/charger/voice/alert/charger_alert_01.wav",
    "player/charger/voice/alert/charger_alert_02.wav"
};
static char g_sHunterGrowl[][] = {
    "player/hunter/voice/idle/hunter_stalk_04.wav",
    "player/hunter/voice/idle/hunter_stalk_05.wav",
    "player/hunter/voice/idle/hunter_stalk_06.wav",
    "player/hunter/voice/idle/hunter_stalk_07.wav",
    "player/hunter/voice/idle/hunter_stalk_08.wav",
    "player/hunter/voice/idle/hunter_stalk_09.wav"
};
static char g_sSmokerIdle[][] = {
    "player/smoker/voice/idle/smoker_lurk_01.wav",
    "player/smoker/voice/idle/smoker_lurk_03.wav",
    "player/smoker/voice/idle/smoker_lurk_04.wav",
    "player/smoker/voice/idle/smoker_lurk_06.wav",
    "player/smoker/voice/idle/smoker_lurk_08.wav",
    "player/smoker/voice/idle/smoker_lurk_10.wav",
    "player/smoker/voice/idle/smoker_lurk_11.wav",
    "player/smoker/voice/idle/smoker_lurk_12.wav",
    "player/smoker/voice/idle/smoker_lurk_13.wav"
};
static char g_sJockeyIdle[][] = {
    "player/jockey/voice/idle/jockey_recognize02.wav",
    "player/jockey/voice/idle/jockey_recognize06.wav",
    "player/jockey/voice/idle/jockey_recognize07.wav",
    "player/jockey/voice/idle/jockey_recognize08.wav",
    "player/jockey/voice/idle/jockey_recognize09.wav",
    "player/jockey/voice/idle/jockey_recognize10.wav",
    "player/jockey/voice/idle/jockey_recognize11.wav",
    "player/jockey/voice/idle/jockey_recognize13.wav",
    "player/jockey/voice/idle/jockey_recognize15.wav",
    "player/jockey/voice/idle/jockey_recognize17.wav",
    "player/jockey/voice/idle/jockey_recognize18.wav",
    "player/jockey/voice/idle/jockey_recognize20.wav",
    "player/jockey/voice/idle/jockey_recognize24.wav"
};
static char g_sChargerIdle[][] = {
    "player/charger/voice/idle/charger_lurk_01.wav",
    "player/charger/voice/idle/charger_lurk_02.wav",
    "player/charger/voice/idle/charger_lurk_03.wav",
    "player/charger/voice/idle/charger_lurk_05.wav",
    "player/charger/voice/idle/charger_lurk_06.wav",
    "player/charger/voice/idle/charger_lurk_08.wav",
    "player/charger/voice/idle/charger_lurk_09.wav",
    "player/charger/voice/idle/charger_lurk_10.wav"
};

public Plugin myinfo =
{
    name        = "L4D2 Silent SI Fix",
    author      = "Rainy",
    description = "특수좀비의 무음 문제를 고칩니다. l4d2_priority_sounds와 함께 쓰는 것을 권장합니다.",
    version     = "1.1.1",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_silent_si_fix"
};

public void OnPluginStart()
{
    GameData gameData = new GameData(GAMEDATA);
    if (gameData == null)
        SetFailState("Failed to load %s.txt gamedata.", GAMEDATA);

    g_iOffsetVocalizeTimer = gameData.GetOffset("CTerrorPlayer::m_vocalizeTimer");
    if (g_iOffsetVocalizeTimer == -1)
        SetFailState("Failed to get offset 'CTerrorPlayer::m_vocalizeTimer'.");

    DynamicDetour detour = DynamicDetour.FromConf(gameData, "CTerrorPlayer::OnFallDamage");
    delete gameData;
    if (detour == null || !detour.Enable(Hook_Pre, DHook_OnFallDamagePre) || !detour.Enable(Hook_Post, DHook_OnFallDamagePost))
        SetFailState("Failed to detour 'CTerrorPlayer::OnFallDamage'.");
    delete detour;

    g_hConVarAutoConvars = CreateConVar(
        "l4d2_silent_si_fix_auto_convars", "1",
        "ON/OFF auto convars updater. (1=ON, 0=OFF)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    AutoExecConfig(true, "l4d2_silent_si_fix");

    AddNormalSoundHook(SoundHook_Normal);
    HookEvent("round_start", Event_RoundStart);
    HookEvent("round_end", Event_RoundEnd);
    HookEvent("player_spawn", Event_PlayerSpawn);
    HookEvent("player_death", Event_PlayerDeath);
    HookEvent("charger_charge_end", Event_ChargerChargeEnd);
    CreateTimer(RECOVERY_INTERVAL, Timer_RecoverIdle, _, TIMER_REPEAT);
}

public void OnConfigsExecuted()
{
    // Plugin_Changed를 반환하면 뒤에 등록된 훅은 불리지 않으므로, l4d2_priority_sounds보다 뒤에 오도록 맵마다 다시 등록한다
    if (g_bVoiceRangeHooked)
        RemoveNormalSoundHook(SoundHook_VoiceRange);
    AddNormalSoundHook(SoundHook_VoiceRange);
    g_bVoiceRangeHooked = true;

    if (!g_hConVarAutoConvars.BoolValue)
        return;

    // 리눅스 전용 서버에는 두 cvar가 없음
    ConVar maxSameSounds     = FindConVar("snd_max_same_sounds");
    ConVar multiplayerSounds = FindConVar("sv_multiplayer_sounds");
    if (maxSameSounds != null)
        maxSameSounds.IntValue = 8;
    if (multiplayerSounds != null)
        multiplayerSounds.IntValue = 40;
}

public void OnMapStart()
{
    g_bRoundEnded = false;

    PrecacheSounds(g_sSmokerAlert, sizeof(g_sSmokerAlert));
    PrecacheSounds(g_sHunterAlert, sizeof(g_sHunterAlert));
    PrecacheSounds(g_sJockeyAlert, sizeof(g_sJockeyAlert));
    PrecacheSounds(g_sChargerAlert, sizeof(g_sChargerAlert));
    PrecacheSounds(g_sSmokerIdle, sizeof(g_sSmokerIdle));
    PrecacheSounds(g_sHunterGrowl, sizeof(g_sHunterGrowl));
    PrecacheSounds(g_sJockeyIdle, sizeof(g_sJockeyIdle));
    PrecacheSounds(g_sChargerIdle, sizeof(g_sChargerIdle));

    for (int i = 0; i <= MAXPLAYERS; i++)
    {
        // TIMER_FLAG_NO_MAPCHANGE로 이미 닫힌 핸들이라 delete하면 안 된다
        g_hIdleTimer[i] = null;
        // 게임 시간이 맵마다 0부터 다시 시작하므로, 맵 시작 직후의 alert도 막히지 않게 음수로 둔다
        g_fAlertTime[i] = -10.0;
    }
}

public void OnClientDisconnect(int client)
{
    delete g_hIdleTimer[client];
    g_bIdleCue[client]       = false;
    g_fAlertTime[client]     = -10.0;
    g_fJockeyCueTime[client] = 0.0;
}

public void OnPlayerRunCmdPost(int client, int buttons, int impulse, const float vel[3], const float angles[3], int weapon, int subtype, int cmdnum, int tickcount, int seed, const int mouse[2])
{
    if (g_bRoundEnded || !IsInfected(client) || !IsPlayerAlive(client) || L4D_IsPlayerGhost(client))
        return;

    L4D2ZombieClassType zombieClass = L4D2_GetPlayerZombieClass(client);
    bool                cue;
    if (zombieClass == L4D2ZombieClass_Hunter)
        cue = (buttons & IN_DUCK) != 0;
    else if (zombieClass == L4D2ZombieClass_Jockey)
        cue = CanSeeSurvivor(client);
    else
        return;

    if (cue && !g_bIdleCue[client])
    {
        // 헌터가 공중에서 웅크렸으면 착지할 때까지 기다렸다가 소리를 낸다
        if (zombieClass == L4D2ZombieClass_Hunter && !CanHunterGrowl(client))
            return;

        // 자키가 모퉁이에서 보였다 안 보였다 할 때 소리가 연달아 끊기지 않게 한 주기 안에는 다시 내지 않는다
        if (zombieClass == L4D2ZombieClass_Hunter || GetEngineTime() - g_fJockeyCueTime[client] >= JOCKEY_IDLE_INTERVAL)
        {
            g_fJockeyCueTime[client] = GetEngineTime();
            PlayIdleNow(client);
        }
    }
    else if (!cue && g_bIdleCue[client] && zombieClass == L4D2ZombieClass_Hunter)
    {
        delete g_hIdleTimer[client];
    }
    g_bIdleCue[client] = cue;
}

void PrecacheSounds(const char[][] sounds, int count)
{
    for (int i = 0; i < count; i++)
        PrecacheSound(sounds[i], true);
}

bool TraceFilter_NoPlayers(int entity, int contentsMask)
{
    return entity > MaxClients;
}

void Event_RoundStart(Event event, const char[] name, bool dontBroadcast)
{
    g_bRoundEnded = false;
}

void Event_RoundEnd(Event event, const char[] name, bool dontBroadcast)
{
    g_bRoundEnded = true;
    for (int i = 0; i <= MAXPLAYERS; i++)
    {
        g_bIdleCue[i] = false;
        delete g_hIdleTimer[i];
    }
}

Action SoundHook_Normal(int clients[64], int &numClients, char sample[PLATFORM_MAX_PATH], int &entity, int &channel, float &volume, int &level, int &pitch, int &flags, char soundEntry[PLATFORM_MAX_PATH], int &seed)
{
    if (!IsInfected(entity) || g_bEmitting[entity])
        return Plugin_Continue;

    // 높은 곳에서 착지하면 게임이 빈 소리를 내서 재생 중이던 목소리를 끊으므로 막는다
    // 죽을 때 나는 빈 소리는 살아 있을 때의 목소리를 끊어야 하므로, 체력이 남아 있을 때만 막는다
    if (channel == SNDCHAN_VOICE && StrContains(sample, "common/null.wav", false) != -1 && IsPlayerAlive(entity) && GetClientHealth(entity) > 0 && !L4D_IsPlayerGhost(entity))
        return Plugin_Stop;

    // 플러그인이 방금 alert를 냈으면 엔진의 alert는 막는다 (같은 채널이라 겹치면 먼저 난 소리가 끊긴다)
    if (StrContains(sample, "/voice/alert/", false) != -1 && GetGameTime() - g_fAlertTime[entity] < ALERT_BLOCK_TIME)
        return Plugin_Stop;

    // 자키가 생존자에게 올라타고 있지 않으면 공격 소리 막기 (불필요한 소리 호출 버그 해결)
    if (StrContains(sample, "player/jockey/voice/attack/jockey_attackloop", false) != -1 && L4D_GetVictimJockey(entity) <= 0)
        return Plugin_Stop;

    // 엔진의 idle·growl 소리는 플러그인이 대신 내므로 막는다
    switch (L4D2_GetPlayerZombieClass(entity))
    {
        case L4D2ZombieClass_Smoker:
        {
            // 스모커 타겟 포착 소리 막기 (타겟 포착 소리 재생 때문에 warn 소리가 차단되는 문제 해결)
            if (StrContains(sample, "player/smoker/voice/idle/smoker_spotprey", false) != -1)
                return Plugin_Stop;
            if (StrContains(sample, "player/smoker/voice/idle/smoker_lurk", false) != -1)
                return Plugin_Stop;
            if (StrContains(sample, "player/smoker/voice/warn/smoker_warn", false) != -1)
                CreateIdleTimer(entity);
        }
        case L4D2ZombieClass_Hunter:
        {
            if (StrContains(sample, "player/hunter/voice/idle/hunter_stalk", false) != -1)
                return Plugin_Stop;
            if (StrContains(sample, "player/hunter/voice/warn/hunter_warn", false) != -1)
                CreateIdleTimer(entity);
        }
        case L4D2ZombieClass_Jockey:
        {
            if (StrContains(sample, "player/jockey/voice/idle/jockey_recognize", false) != -1)
                return Plugin_Stop;
        }
        case L4D2ZombieClass_Charger:
        {
            if (StrContains(sample, "player/charger/voice/idle/charger_lurk", false) != -1)
                return Plugin_Stop;
            if (StrContains(sample, "player/charger/voice/idle/charger_spotprey", false) != -1)
                CreateIdleTimer(entity);
        }
    }

    return Plugin_Continue;
}

// 게임은 특수좀비 목소리를 PAS(소리가 닿는다고 판단한 구역) 안의 플레이어에게만 보내서 모퉁이나 다른 층에서는 안 들릴 수 있다.
// 받는 사람만 늘리고 음량은 그대로 두므로, 거리에 따라 작아지는 것은 클라이언트가 처리한다
Action SoundHook_VoiceRange(int clients[64], int &numClients, char sample[PLATFORM_MAX_PATH], int &entity, int &channel, float &volume, int &level, int &pitch, int &flags, char soundEntry[PLATFORM_MAX_PATH], int &seed)
{
    // 플러그인이 직접 내는 소리는 이미 모두에게 보낸다
    if (!IsInfected(entity) || g_bEmitting[entity] || L4D_IsPlayerGhost(entity))
        return Plugin_Continue;
    if (StrContains(sample, "/voice/", false) == -1)
        return Plugin_Continue;

    float origin[3], pos[3];
    GetClientAbsOrigin(entity, origin);

    bool added;
    for (int i = 1; i <= MaxClients && numClients < sizeof(clients); i++)
    {
        if (!IsClientInGame(i) || IsFakeClient(i) || GetClientTeam(i) != L4D_TEAM_SURVIVOR)
            continue;

        GetClientAbsOrigin(i, pos);
        if (GetVectorDistance(origin, pos, true) > VOICE_RANGE * VOICE_RANGE || IsRecipient(i, clients, numClients))
            continue;

        clients[numClients++] = i;
        added                 = true;
    }
    return added ? Plugin_Changed : Plugin_Continue;
}

// 특수좀비는 낙하 피해를 받지 않는데도 게임이 착지 후 1초 동안 새 목소리를 막으므로, 타이머를 착지 전 값으로 되돌린다
MRESReturn DHook_OnFallDamagePre(int client, DHookParam params)
{
    if (IsInfected(client))
    {
        g_fSavedDuration[client]  = GetEntDataFloat(client, g_iOffsetVocalizeTimer + TIMER_DURATION);
        g_fSavedTimestamp[client] = GetEntDataFloat(client, g_iOffsetVocalizeTimer + TIMER_TIMESTAMP);
    }
    return MRES_Ignored;
}

MRESReturn DHook_OnFallDamagePost(int client, DHookParam params)
{
    if (IsInfected(client))
    {
        SetEntDataFloat(client, g_iOffsetVocalizeTimer + TIMER_DURATION, g_fSavedDuration[client]);
        SetEntDataFloat(client, g_iOffsetVocalizeTimer + TIMER_TIMESTAMP, g_fSavedTimestamp[client]);
    }
    return MRES_Ignored;
}

void Event_PlayerSpawn(Event event, const char[] name, bool dontBroadcast)
{
    int userid = event.GetInt("userid");
    int client = GetClientOfUserId(userid);
    if (!IsInfected(client))
        return;

    delete g_hIdleTimer[client];
    g_bIdleCue[client] = false;

    // 대전에서는 스폰 직후에 고스트가 되므로 다음 프레임에 고스트 여부를 확인한다
    RequestFrame(Frame_Spawned, userid);
}

void Frame_Spawned(int userid)
{
    int client = GetClientOfUserId(userid);
    if (IsInfected(client) && IsPlayerAlive(client) && !L4D_IsPlayerGhost(client))
        HandleSpawned(client);
}

public void L4D_OnMaterializeFromGhost(int client)
{
    if (IsInfected(client) && IsPlayerAlive(client))
        HandleSpawned(client);
}

void HandleSpawned(int client)
{
    L4D2ZombieClassType zombieClass = L4D2_GetPlayerZombieClass(client);

    if (GetIdleInterval(zombieClass) == 0.0)
        return;

    // 스폰과 실체화가 연달아 불려도 alert는 한 번만 낸다
    if (GetGameTime() - g_fAlertTime[client] >= 1.0)
    {
        g_fAlertTime[client] = GetGameTime();
        switch (zombieClass)
        {
            case L4D2ZombieClass_Smoker:
                EmitRandom(client, g_sSmokerAlert, sizeof(g_sSmokerAlert), 95, 95, 105);
            case L4D2ZombieClass_Hunter:
                EmitRandom(client, g_sHunterAlert, sizeof(g_sHunterAlert), 95, 100, 100);
            case L4D2ZombieClass_Jockey:
                EmitRandom(client, g_sJockeyAlert, sizeof(g_sJockeyAlert), 95, 100, 100);
            case L4D2ZombieClass_Charger:
                EmitRandom(client, g_sChargerAlert, sizeof(g_sChargerAlert), 105, 100, 100, 0.7);
        }
    }

    // 헌터가 웅크린 채 스폰하면 alert가 끊기지 않게 growl을 한 주기 뒤부터 낸다
    if (zombieClass == L4D2ZombieClass_Hunter)
        g_bIdleCue[client] = true;

    CreateIdleTimer(client);
}

void Event_PlayerDeath(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("userid"));
    if (IsInfected(client))
        delete g_hIdleTimer[client];
}

public void L4D_ActivateAbility_Hunter_Post(int client, int ability)
{
    if (!IsInfected(client))
        return;

    // 공중에서 웅크린 채 덮쳤을 때 착지하자마자 growl 소리가 나지 않게 한다
    g_bIdleCue[client] = true;
    CreateIdleTimer(client);
}

public void L4D2_ActivateAbility_Charger_Post(int client, int ability)
{
    if (IsInfected(client))
        delete g_hIdleTimer[client];
}

void Event_ChargerChargeEnd(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("userid"));
    if (IsInfected(client))
        CreateIdleTimer(client);
}

// 이미 타이머가 있으면 다시 시작해 다음 소리를 한 주기 뒤로 미룬다
void CreateIdleTimer(int client)
{
    delete g_hIdleTimer[client];
    if (g_bRoundEnded)
        return;

    float interval = GetIdleInterval(L4D2_GetPlayerZombieClass(client));
    if (interval > 0.0)
        g_hIdleTimer[client] = CreateTimer(interval, Timer_Idle, client, TIMER_REPEAT | TIMER_FLAG_NO_MAPCHANGE);
}

void PlayIdleNow(int client)
{
    CreateIdleTimer(client);
    TriggerTimer(g_hIdleTimer[client], true);
}

Action Timer_Idle(Handle timer, any client)
{
    if (!IsInfected(client) || !IsPlayerAlive(client))
    {
        g_hIdleTimer[client] = null;
        return Plugin_Stop;
    }
    if (L4D_IsPlayerGhost(client) || L4D2_GetSurvivorVictim(client) > 0)
        return Plugin_Continue;

    switch (L4D2_GetPlayerZombieClass(client))
    {
        case L4D2ZombieClass_Smoker:
            EmitRandom(client, g_sSmokerIdle, sizeof(g_sSmokerIdle), 85, 95, 105, 0.9);
        case L4D2ZombieClass_Hunter:
        {
            if (CanHunterGrowl(client))
                EmitRandom(client, g_sHunterGrowl, sizeof(g_sHunterGrowl), 85, 90, 105);
        }
        case L4D2ZombieClass_Jockey:
            EmitRandom(client, g_sJockeyIdle, sizeof(g_sJockeyIdle), 105, 100, 100);
        case L4D2ZombieClass_Charger:
        {
            if (!IsCharging(client))
                EmitRandom(client, g_sChargerIdle, sizeof(g_sChargerIdle), 85, 95, 105);
        }
        default:
        {
            g_hIdleTimer[client] = null;
            return Plugin_Stop;
        }
    }
    return Plugin_Continue;
}

Action Timer_RecoverIdle(Handle timer)
{
    if (g_bRoundEnded)
        return Plugin_Continue;

    for (int i = 1; i <= MaxClients; i++)
    {
        if (g_hIdleTimer[i] != null || !IsInfected(i) || !IsPlayerAlive(i) || L4D_IsPlayerGhost(i))
            continue;

        L4D2ZombieClassType zombieClass = L4D2_GetPlayerZombieClass(i);
        if (GetIdleInterval(zombieClass) == 0.0 || (zombieClass == L4D2ZombieClass_Hunter && !CanHunterGrowl(i)))
            continue;

        // 차저는 돌진을 쓸 때 타이머를 지우므로, 돌진 직전에 소리가 나지 않게 한 주기 뒤부터 낸다
        if (zombieClass == L4D2ZombieClass_Charger)
            CreateIdleTimer(i);
        else
            PlayIdleNow(i);
    }
    return Plugin_Continue;
}

void EmitRandom(int client, const char[][] sounds, int count, int level, int pitchMin, int pitchMax, float volume = 1.0)
{
    g_bEmitting[client] = true;
    EmitSoundToAll(sounds[GetRandomInt(0, count - 1)], client, SNDCHAN_VOICE, level, SND_NOFLAGS, volume, GetRandomInt(pitchMin, pitchMax));
    g_bEmitting[client] = false;
}

bool CanSeeSurvivor(int client)
{
    float eye[3], target[3];
    GetClientEyePosition(client, eye);
    for (int i = 1; i <= MaxClients; i++)
    {
        if (!IsClientInGame(i) || GetClientTeam(i) != L4D_TEAM_SURVIVOR || !IsPlayerAlive(i))
            continue;

        GetClientEyePosition(i, target);
        if (GetVectorDistance(eye, target, true) > JOCKEY_CUE_RANGE * JOCKEY_CUE_RANGE)
            continue;

        TR_TraceRayFilter(eye, target, MASK_VISIBLE, RayType_EndPoint, TraceFilter_NoPlayers);
        if (!TR_DidHit())
            return true;
    }
    return false;
}

bool CanHunterGrowl(int client)
{
    return (GetClientButtons(client) & IN_DUCK) != 0 && (GetEntityFlags(client) & FL_ONGROUND) != 0 && L4D_GetVictimHunter(client) <= 0;
}

bool IsCharging(int client)
{
    int ability = GetEntPropEnt(client, Prop_Send, "m_customAbility");
    return ability != -1 && HasEntProp(ability, Prop_Send, "m_isCharging") && GetEntProp(ability, Prop_Send, "m_isCharging") != 0;
}

float GetIdleInterval(L4D2ZombieClassType zombieClass)
{
    switch (zombieClass)
    {
        case L4D2ZombieClass_Smoker:
            return SMOKER_IDLE_INTERVAL;
        case L4D2ZombieClass_Hunter:
            return HUNTER_GROWL_INTERVAL;
        case L4D2ZombieClass_Jockey:
            return JOCKEY_IDLE_INTERVAL;
        case L4D2ZombieClass_Charger:
            return CHARGER_IDLE_INTERVAL;
    }
    return 0.0;
}

bool IsRecipient(int client, const int[] clients, int numClients)
{
    for (int i = 0; i < numClients; i++)
    {
        if (clients[i] == client)
            return true;
    }
    return false;
}

bool IsInfected(int client)
{
    return client > 0 && client <= MaxClients && IsClientInGame(client) && GetClientTeam(client) == L4D_TEAM_INFECTED;
}
