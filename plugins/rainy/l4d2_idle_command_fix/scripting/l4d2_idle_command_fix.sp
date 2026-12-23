#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <left4dhooks>
#include <hxlib>

ConVar g_hConVarIdleSolo;
ConVar g_hConVarIdleMessage;
ConVar g_hConVarCooldownTime;
ConVar g_hConVarCooldownMessage;
float  g_fUseAllowTime[MAXPLAYERS + 1] = { 0.0, ... };

public Plugin myinfo =
{
    name        = "L4D2 Idle Command Fix",
    author      = "Rainy",
    description = "유휴 명령 미인식 문제를 고치고, 빈 슬롯이 없으면 유휴를 차단합니다.",
    version     = "1.1.0",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_idle_command_fix"
};

public void OnPluginStart()
{
    LoadTranslations("l4d2_idle_command_fix.phrases");

    g_hConVarIdleSolo = CreateConVar(
        "l4d2_idle_command_fix_idle_solo", "1",
        "ON/OFF idle command in solo. (1=ON, 0=OFF)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hConVarIdleMessage = CreateConVar(
        "l4d2_idle_command_fix_idle_message", "0",
        "ON/OFF idle message. (1=ON, 0=OFF)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    g_hConVarCooldownTime = CreateConVar(
        "l4d2_idle_command_fix_cooldown_time", "0.0",
        "Cooldown time in seconds a player can use the idle command again.",
        FCVAR_NOTIFY, true, 0.0);
    g_hConVarCooldownMessage = CreateConVar(
        "l4d2_idle_command_fix_cooldown_message", "0",
        "ON/OFF cooldown message. (1=ON, 0=OFF)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    AutoExecConfig(true, "l4d2_idle_command_fix");

    RegConsoleCmd("go_away_from_keyboard", Cmd_ForceIdle, "Override with forced idle mode.");
    HookEvent("round_start", Event_RoundStart);
}

public void OnConfigsExecuted()
{
    // 대전(versus, teamversus, 대전 계열 변이)과 스캐빈지에서는 작동하지 않는다
    if (IsVersusType())
        return;

    FindConVar("allow_all_bot_survivor_team").SetInt(1);
    FindConVar("sb_all_bot_game").SetInt(1);
}

public void OnClientPutInServer(int client)
{
    g_fUseAllowTime[client] = 0.0;
}

public void OnClientDisconnect(int client)
{
    g_fUseAllowTime[client] = 0.0;
}

void Event_RoundStart(Event event, const char[] name, bool dontBroadcast)
{
    for (int i = 0; i <= MAXPLAYERS; i++)
        g_fUseAllowTime[i] = 0.0;
}

Action Cmd_ForceIdle(int client, int args)
{
    // 대전과 스캐빈지에서는 게임 기본 처리에 맡긴다
    if (IsVersusType())
        return Plugin_Continue;

    if (!IsClient(client) || !IsClientInGame(client) || IsFakeClient(client) || !IsPlayerAlive(client))
        return Plugin_Handled;
    if (GetClientTeam(client) != L4D_TEAM_SURVIVOR)
        return Plugin_Handled;
    if (!g_hConVarIdleSolo.BoolValue && GetAliveSurvivorCount() < 2)
        return Plugin_Handled;

    if (GetEngineTime() < g_fUseAllowTime[client])
    {
        if (g_hConVarCooldownMessage.BoolValue)
            PrintToChat(client, "%t", "Cooldown Message");
        return Plugin_Handled;
    }

    if (!L4D_GoAwayFromKeyboard(client))
        return Plugin_Handled;
    if (g_hConVarIdleMessage.BoolValue)
        PrintToChatAll("%t", "Idle Message", client);
    g_fUseAllowTime[client] = GetEngineTime() + g_hConVarCooldownTime.FloatValue;
    return Plugin_Handled;
}

// 빈 슬롯이 없으면 유휴 봇을 만들지 못해 캐릭터가 사라진다
public Action OnGoAwayFromKeyboard(int client)
{
    return GetClientCount(false) < MaxClients ? Plugin_Continue : Plugin_Handled;
}

bool IsVersusType()
{
    return (L4D_GetGameModeType() & (GAMEMODE_VERSUS | GAMEMODE_SCAVENGE)) != 0;
}

int GetAliveSurvivorCount()
{
    int count = 0;
    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i) && !IsFakeClient(i) && IsPlayerAlive(i) && GetClientTeam(i) == L4D_TEAM_SURVIVOR)
            count++;
    }
    return count;
}

bool IsClient(int index)
{
    return index > 0 && index <= MaxClients;
}
