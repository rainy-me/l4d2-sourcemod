#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <left4dhooks>

#define MAX_WEAPON_SLOTS      5
#define SWITCH_WAIT_TICKS     50
#define SWITCH_CHECK_INTERVAL 0.3
#define SWITCH_CHECK_TIMEOUT  1.5
#define EF_DIMLIGHT           4

ConVar g_hConVarAdrenalineDuration;
float  g_fIdleAngles[MAXPLAYERS + 1][3];
int    g_iIdleBotUserId[MAXPLAYERS + 1]     = { 0, ... };    // 0이면 유휴 기록 없음
int    g_iIdleSlot[MAXPLAYERS + 1]          = { -1, ... };
int    g_iHeldSlot[MAXPLAYERS + 1]          = { -1, ... };
bool   g_bIdleFlashlight[MAXPLAYERS + 1]    = { false, ... };
float  g_fAdrenalineEndTime[MAXPLAYERS + 1] = { 0.0, ... };

public Plugin myinfo =
{
    name        = "L4D2 Idle State Fix",
    author      = "Rainy",
    description = "유휴 복귀 시 시야, 손전등, 아드레날린, 들고 있는 무기를 유휴 전 상태로 되돌립니다.",
    version     = "1.0.1",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_idle_state_fix"
};

public void OnPluginStart()
{
    g_hConVarAdrenalineDuration = FindConVar("adrenaline_duration");

    HookEvent("round_start", Event_RoundStart);
    HookEvent("player_bot_replace", Event_GoIdle);
    HookEvent("bot_player_replace", Event_ReturnFromIdle);
    HookEvent("adrenaline_used", Event_AdrenalineUsed);
    HookEvent("player_incapacitated", Event_ResetState);
    HookEvent("player_death", Event_ResetState);
}

public void OnClientPutInServer(int client)
{
    ResetClient(client);
}

// 유휴 직전 상태를 매 틱 기록
public void OnPlayerRunCmdPost(int client)
{
    g_iHeldSlot[client] = GetHeldGunSlot(client);
}

void Event_RoundStart(Event event, const char[] name, bool dontBroadcast)
{
    for (int i = 0; i <= MAXPLAYERS; i++)
        ResetClient(i);
}

void ResetClient(int client)
{
    g_iIdleBotUserId[client]     = 0;
    g_fAdrenalineEndTime[client] = 0.0;
}

void Event_AdrenalineUsed(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("userid"));
    if (!IsValidAliveSurvivor(client))
        return;

    float endTime                = GetGameTime() + g_hConVarAdrenalineDuration.FloatValue;
    g_fAdrenalineEndTime[client] = endTime;

    // 유휴 중에는 봇 기준으로 이벤트가 오므로 유휴 플레이어에게도 기록
    int idlePlayer               = GetIdlePlayer(client);
    if (idlePlayer != 0)
        g_fAdrenalineEndTime[idlePlayer] = endTime;
}

void Event_ResetState(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("userid"));
    if (!IsClient(client))
        return;

    g_fAdrenalineEndTime[client] = 0.0;

    // 유휴 중에는 봇 기준으로 이벤트가 오므로 유휴 플레이어 기록도 지움
    int idlePlayer               = GetIdlePlayer(client);
    if (idlePlayer == 0)
        return;

    g_fAdrenalineEndTime[idlePlayer] = 0.0;

    // 유휴 중 봇이 죽으면 나중에 다른 봇을 넘겨받을 때 예전 시야/손전등을 되돌리지 않도록 유휴 기록도 지움
    if (StrEqual(name, "player_death"))
        g_iIdleBotUserId[idlePlayer] = 0;
}

void Event_GoIdle(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("player"));
    if (IsClient(client) && IsClientInGame(client))
    {
        GetClientEyeAngles(client, g_fIdleAngles[client]);
        g_iIdleBotUserId[client]  = event.GetInt("bot");
        g_iIdleSlot[client]       = g_iHeldSlot[client];
        g_bIdleFlashlight[client] = (GetEntProp(client, Prop_Send, "m_fEffects") & EF_DIMLIGHT) != 0;
    }
}

void Event_ReturnFromIdle(Event event, const char[] name, bool dontBroadcast)
{
    int client = GetClientOfUserId(event.GetInt("player"));
    if (!IsValidAliveSurvivor(client))
        return;

    // 유휴 기록이 없는 봇 인수(라운드 시작 시 합류 등)와
    // 관전/팀 이동 후 다른 봇을 넘겨받은 경우에는 예전 상태를 되돌리지 않음
    int idleBot              = g_iIdleBotUserId[client];
    g_iIdleBotUserId[client] = 0;
    if (idleBot == 0 || event.GetInt("bot") != idleBot)
        return;

    float remaining = g_fAdrenalineEndTime[client] - GetGameTime();
    if (remaining > 0.0)
        L4D2_UseAdrenaline(client, remaining, false, false);

    RequestFrame(Frame_RestoreIdleState, GetClientUserId(client));

    // 유휴 중 봇이 무기를 바꿔 주웠을 수 있으므로 무기가 아니라 슬롯 기준으로 되돌림
    if (g_iIdleSlot[client] != -1)
        RedeployWeapon(client, g_iIdleSlot[client]);
}

void Frame_RestoreIdleState(int userid)
{
    int client = GetClientOfUserId(userid);
    if (IsValidAliveSurvivor(client))
    {
        TeleportEntity(client, NULL_VECTOR, g_fIdleAngles[client], NULL_VECTOR);

        int effects = GetEntProp(client, Prop_Send, "m_fEffects");
        SetEntProp(client, Prop_Send, "m_fEffects", g_bIdleFlashlight[client] ? (effects | EF_DIMLIGHT) : (effects & ~EF_DIMLIGHT));
    }
}

// 재장전 중 유휴하면 클라이언트의 1인칭 재장전 애니메이션이 멈춰 있다가 복귀 시 이어서 재생되며 시야가 2도가량 흔들림
// 클라이언트가 직접 유휴 전에 들고 있던 무기를 다시 꺼내게 해서 그 애니메이션을 덮어씀
void RedeployWeapon(int client, int currentSlot)
{
    int weapon = GetPlayerWeaponSlot(client, currentSlot);
    if (weapon == -1)
        return;

    int otherSlot = -1;
    for (int i = 0; i < MAX_WEAPON_SLOTS && otherSlot == -1; i++)
    {
        if (i != currentSlot && GetPlayerWeaponSlot(client, i) != -1)
            otherSlot = i;
    }

    // 봇이 다른 무기로 바꿔 들고 있었으면 원래 무기를 바로 꺼냄
    if (GetEntPropEnt(client, Prop_Send, "m_hActiveWeapon") != weapon)
    {
        SwitchToSlot(client, currentSlot);
        return;
    }

    if (otherSlot == -1 || !IsMagnum(weapon))
        return;

    // 매그넘을 그대로 들고 있으면 다른 슬롯으로 먼저 바꿈
    ClientCommand(client, "slot%d", otherSlot + 1);

    // 무기가 실제로 바뀌면 원래 슬롯으로 되돌림
    DataPack pack = new DataPack();
    pack.WriteCell(GetClientUserId(client));
    pack.WriteCell(EntIndexToEntRef(weapon));
    pack.WriteCell(currentSlot);
    pack.WriteCell(GetGameTickCount() + SWITCH_WAIT_TICKS);
    RequestFrame(Frame_SwitchBack, pack);
}

// 두 명령을 한꺼번에 보내면 클라이언트가 무기를 바꾸기 전에 원래 슬롯을 다시 골라 아무 일도 안 일어날 수 있어서,
// 실제로 무기가 바뀐 것을 확인한 프레임에 바로 원래 무기로 되돌림
void Frame_SwitchBack(DataPack pack)
{
    pack.Reset();
    int client = GetClientOfUserId(pack.ReadCell());
    int weapon = EntRefToEntIndex(pack.ReadCell());
    int slot   = pack.ReadCell();
    int expire = pack.ReadCell();

    if (!IsValidAliveSurvivor(client) || weapon == INVALID_ENT_REFERENCE)
    {
        delete pack;
        return;
    }

    if (GetEntPropEnt(client, Prop_Send, "m_hActiveWeapon") != weapon || GetGameTickCount() >= expire)
    {
        delete pack;
        SwitchToSlot(client, slot);
        return;
    }

    RequestFrame(Frame_SwitchBack, pack);
}

// 복귀 직후에는 클라이언트가 슬롯 명령을 무시할 수 있어서, 실제로 바뀔 때까지 확인하며 다시 보냄
void SwitchToSlot(int client, int slot)
{
    ClientCommand(client, "slot%d", slot + 1);

    int      activeWeapon = GetEntPropEnt(client, Prop_Send, "m_hActiveWeapon");
    DataPack pack;
    CreateDataTimer(SWITCH_CHECK_INTERVAL, Timer_CheckSwitch, pack, TIMER_REPEAT | TIMER_FLAG_NO_MAPCHANGE);
    pack.WriteCell(GetClientUserId(client));
    pack.WriteCell(slot);
    pack.WriteCell(activeWeapon > 0 ? EntIndexToEntRef(activeWeapon) : INVALID_ENT_REFERENCE);
    pack.WriteFloat(GetGameTime() + SWITCH_CHECK_TIMEOUT);
}

Action Timer_CheckSwitch(Handle timer, DataPack pack)
{
    pack.Reset();
    int   client    = GetClientOfUserId(pack.ReadCell());
    int   slot      = pack.ReadCell();
    int   oldWeapon = EntRefToEntIndex(pack.ReadCell());
    float expire    = pack.ReadFloat();

    // 무력화 중에는 무기를 바꿀 수 없음
    if (!IsValidAliveSurvivor(client) || GetEntProp(client, Prop_Send, "m_isIncapacitated") != 0)
        return Plugin_Stop;

    int weapon       = GetPlayerWeaponSlot(client, slot);
    int activeWeapon = GetEntPropEnt(client, Prop_Send, "m_hActiveWeapon");
    if (weapon == -1 || activeWeapon == weapon)
        return Plugin_Stop;

    // 그 사이 플레이어가 직접 다른 무기를 골랐으면 건드리지 않음
    if (oldWeapon != INVALID_ENT_REFERENCE && activeWeapon > 0 && activeWeapon != oldWeapon)
        return Plugin_Stop;

    if (GetGameTime() < expire)
    {
        ClientCommand(client, "slot%d", slot + 1);
        return Plugin_Continue;
    }

    // 클라이언트가 끝까지 바꾸지 않으면 서버에서 직접 바꿈
    char classname[64];
    GetEntityClassname(weapon, classname, sizeof(classname));
    FakeClientCommand(client, "use %s", classname);
    return Plugin_Stop;
}

// 손에 든 무기가 주무기면 0, 보조무기면 1, 아니면 -1을 반환
int GetHeldGunSlot(int client)
{
    if (!IsValidAliveSurvivor(client))
        return -1;

    int weapon = GetEntPropEnt(client, Prop_Send, "m_hActiveWeapon");
    if (weapon <= 0)
        return -1;

    return GetGunSlot(client, weapon);
}

// 무기가 주무기면 0, 보조무기면 1, 아니면 -1을 반환
int GetGunSlot(int client, int weapon)
{
    if (weapon == GetPlayerWeaponSlot(client, 0))
        return 0;
    else if (weapon == GetPlayerWeaponSlot(client, 1))
        return 1;
    else
        return -1;
}

bool IsMagnum(int weapon)
{
    char classname[32];
    return weapon > 0 && IsValidEntity(weapon) && GetEntityClassname(weapon, classname, sizeof(classname)) && StrEqual(classname, "weapon_pistol_magnum");
}

// 유휴 플레이어가 있는 봇이면 그 플레이어를, 아니면 0을 반환
int GetIdlePlayer(int client)
{
    if (!IsFakeClient(client))
        return 0;
    int idlePlayer = L4D_GetIdlePlayerOfBot(client);
    return IsClient(idlePlayer) ? idlePlayer : 0;
}

bool IsValidAliveSurvivor(int client)
{
    return IsClient(client) && IsClientInGame(client) && IsPlayerAlive(client) && GetClientTeam(client) == 2;
}

bool IsClient(int index)
{
    return index > 0 && index <= MaxClients;
}
