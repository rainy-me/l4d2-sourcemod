#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <left4dhooks>

#define CLEANUP_DELAY    0.1
#define ZOMBAT_MUSIC_MAX 11
#define NO_SWITCH_LIMIT  9999

// 관전으로 바뀐 뒤에도 계속 반복될 수 있는 음악. Event.Zombat_1~11 계열은 Timer_Cleanup에서 따로 끈다
static const char g_sMusic[][] = {
    // 시작
    "Event.MissionStart_BaseLoop_Mall",
    "Event.MissionStart_BaseLoop_Fairgrounds",
    "Event.MissionStart_BaseLoop_Plankcountry",
    "Event.MissionStart_BaseLoop_Milltown",
    "Event.MissionStart_BaseLoop_BigEasy",
    // 은신처
    "Event.CheckPointBaseLoop_Mall",
    "Event.CheckPointBaseLoop_Fairgrounds",
    "Event.CheckPointBaseLoop_Plankcountry",
    "Event.CheckPointBaseLoop_Milltown",
    "Event.CheckPointBaseLoop_BigEasy",
    // 맵별 호드
    "Event.Zombat2_Intro_Mall",
    "Event.Zombat3_Intro_Mall",
    "Event.Zombat3_A_Mall",
    "Event.Zombat3_B_Mall",
    "Event.Zombat_Intro_Fairgrounds",
    "Event.Zombat_Fairgrounds",
    "Event.Zombat_A_Fairgrounds",
    "Event.Zombat_B_Fairgrounds",
    "Event.Zombat2_Intro_Fairgrounds",
    "Event.Zombat3_Intro_Fairgrounds",
    "Event.Zombat3_A_Fairgrounds",
    "Event.Zombat3_B_Fairgrounds",
    "Event.Zombat_PlankCountry",
    "Event.Zombat_A_PlankCountry",
    "Event.Zombat_B_PlankCountry",
    "Event.Zombat2_Intro_Plankcountry",
    "Event.Zombat3_Intro_Plankcountry",
    "Event.Zombat3_A_Plankcountry",
    "Event.Zombat3_B_Plankcountry",
    "Event.Zombat2_Intro_Milltown",
    "Event.Zombat3_Intro_Milltown",
    "Event.Zombat3_A_Milltown",
    "Event.Zombat3_B_Milltown",
    "Event.Zombat2_Intro_BigEasy",
    "Event.Zombat3_Intro_BigEasy",
    "Event.Zombat3_A_BigEasy",
    "Event.Zombat3_B_BigEasy",
    "Event.Zombat3_Intro_Clown",
    // 매달림, 무력화, 사망
    "Event.LedgeHangTwoHands",
    "Event.LedgeHangOneHand",
    "Event.LedgeHangFingers",
    "Event.LedgeHangAboutToFall",
    "Event.LedgeHangFalling",
    "Event.Down",
    "Event.BleedingOut",
    "Event.SurvivorDeath",
    "Event.ScenarioLose",
    // 탱크, 윗치
    "Event.Tank",
    "Event.TankMidpoint",
    "Event.TankMidpoint_Metal",
    "Event.TankBrothers",
    "C2M5.RidinTank1",
    "C2M5.RidinTank2",
    "C2M5.BadManTank1",
    "C2M5.BadManTank2",
    "Event.WitchAttack",
    "Event.WitchBurning",
    "Event.WitchRage",
    "Event.WitchDead",
    // 일반좀비, 특수좀비
    "Event.Mobbed",
    "Event.HunterPounce",
    "Event.SmokerChoke",
    "Event.SmokerDrag",
    "Event.VomitInTheFace",
    "Event.ChargerSlam",
    "Event.JockeyRide",
    "Event.SpitterSpit",
    "Event.SpitterBurn"
};

ConVar g_hConVarMessage;
ConVar g_hConVarMaxSwitches;
int    g_iMaxSwitches = -1;

public Plugin myinfo =
{
    name        = "L4D2 Observer",
    author      = "Rainy",
    description = "!ob 명령으로 캐릭터를 봇에게 넘기고 완전한 관전자가 될 수 있도록 합니다.",
    version     = "1.0.0",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_observer"
};

public void OnPluginStart()
{
    LoadTranslations("l4d2_observer.phrases");

    g_hConVarMessage = CreateConVar(
        "l4d2_observer_message", "1",
        "ON/OFF chat message when a player uses the observer command. (1=ON, 0=OFF)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    AutoExecConfig(true, "l4d2_observer");

    g_hConVarMaxSwitches = FindConVar("vs_max_team_switches");

    RegConsoleCmd("sm_ob", Cmd_Observer, "Switch to a full spectator.");
    RegConsoleCmd("sm_observer", Cmd_Observer, "Switch to a full spectator.");
}

public void OnPluginEnd()
{
    RestoreMaxSwitches();
}

// 죽은 봇으로 복귀하면 게임이 팀 변경 횟수를 세고, vs_max_team_switches(기본값 1)에 닿으면
// 협동에서도 jointeam을 아무 메시지 없이 무시한다
public void OnConfigsExecuted()
{
    RestoreMaxSwitches();
    if (IsVersusType())
        return;

    g_iMaxSwitches = g_hConVarMaxSwitches.IntValue;
    g_hConVarMaxSwitches.SetInt(NO_SWITCH_LIMIT);
}

public void OnMapEnd()
{
    RestoreMaxSwitches();
}

void RestoreMaxSwitches()
{
    if (g_iMaxSwitches == -1)
        return;

    g_hConVarMaxSwitches.SetInt(g_iMaxSwitches);
    g_iMaxSwitches = -1;
}

Action Cmd_Observer(int client, int args)
{
    if (IsVersusType() || client <= 0 || !IsClientInGame(client) || IsFakeClient(client))
        return Plugin_Handled;

    if (GetClientTeam(client) == L4D_TEAM_SPECTATOR)
    {
        if (!IsIdle(client))
            return Plugin_Handled;

        // 유휴는 이미 관전 팀이므로, 봇을 넘겨받아 생존자로 돌아온 뒤 옮겨야 봇과의 연결이 끊어진다
        L4D_TakeOverBot(client);
    }

    ChangeClientTeam(client, L4D_TEAM_SPECTATOR);
    CreateTimer(CLEANUP_DELAY, Timer_Cleanup, GetClientUserId(client), TIMER_FLAG_NO_MAPCHANGE);
    if (g_hConVarMessage.BoolValue)
        PrintToChatAll("%t", "Observer Message", client);
    return Plugin_Handled;
}

// 잡힘, 치료, 심장 박동 소리 등 남은 상태와 음악을 정리한다
void Timer_Cleanup(Handle timer, int userid)
{
    int client = GetClientOfUserId(userid);
    if (client == 0 || !IsClientInGame(client) || GetClientTeam(client) != L4D_TEAM_SPECTATOR)
        return;

    L4D_CleanupPlayerState(client);

    for (int i = 0; i < sizeof(g_sMusic); i++)
        L4D_StopMusic(client, g_sMusic[i]);

    char music[32];
    for (int i = 1; i <= ZOMBAT_MUSIC_MAX; i++)
    {
        FormatEx(music, sizeof(music), "Event.Zombat_%d", i);
        L4D_StopMusic(client, music);
        FormatEx(music, sizeof(music), "Event.Zombat_A_%d", i);
        L4D_StopMusic(client, music);
        FormatEx(music, sizeof(music), "Event.Zombat_B_%d", i);
        L4D_StopMusic(client, music);
    }
}

bool IsVersusType()
{
    return (L4D_GetGameModeType() & (GAMEMODE_VERSUS | GAMEMODE_SCAVENGE)) != 0;
}

bool IsIdle(int client)
{
    int userid = GetClientUserId(client);
    for (int i = 1; i <= MaxClients; i++)
    {
        if (!IsClientInGame(i) || !IsFakeClient(i) || GetClientTeam(i) != L4D_TEAM_SURVIVOR || !IsPlayerAlive(i))
            continue;
        if (GetEntProp(i, Prop_Send, "m_humanSpectatorUserID") == userid)
            return true;
    }
    return false;
}
