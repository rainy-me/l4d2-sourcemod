#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <dhooks>

#define GAMEDATA              "l4d2_npc_lagcomp_fix"
#define MAX_ENTITIES          2049
#define QUERY_INTERVAL        5.0
#define LAG_COMPENSATE_BOUNDS 0    // LagCompensationType: 근접무기와 밀치기

DynamicDetour g_hStartLagCompensation;
DynamicDetour g_hBacktrackEntity;
int           g_iOffsetLerpTime;

ConVar        g_hConVarEnable;
ConVar        g_hConVarMaxUnlag;
bool          g_bEnable;
float         g_fMaxUnlag;

bool          g_bHooked;
bool          g_bGunshot;                       // 지금 랙 보상이 총격 때문인지
bool          g_bNpc[MAX_ENTITIES];
int           g_iShooter;                       // 지금 명령을 처리 중인 플레이어
int           g_iNpcInterpTicks[MAXPLAYERS + 1];

public Plugin myinfo =
{
    name        = "L4D2 NPC Lag Compensation Fix",
    author      = "Rainy",
    description = "총을 쏠 때 일반좀비와 윗치의 랙 보상에 cl_interp_npcs를 반영하여 화면에 보이는 위치와 피격 위치를 맞춥니다.",
    version     = "1.1.0",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_npc_lagcomp_fix"
};

public void OnPluginStart()
{
    GameData gameData = new GameData(GAMEDATA);
    if (gameData == null)
        SetFailState("Failed to load %s.txt gamedata.", GAMEDATA);

    // DHooks는 이름이 같은 함수 설정을 모든 게임데이터에서 하나로 합치므로 l4d2_posesync와 겹치지 않는 이름을 쓴다.
    // 이름이 같고 인자 이름이 다르면 인자 수가 늘어나 크래시한다.
    g_hStartLagCompensation = DynamicDetour.FromConf(gameData, "l4d2_npc_lagcomp_fix::StartLagCompensation");
    if (g_hStartLagCompensation == null)
        SetFailState("Failed to create detour 'CLagCompensationManager::StartLagCompensation'.");
    g_hBacktrackEntity = DynamicDetour.FromConf(gameData, "l4d2_npc_lagcomp_fix::BacktrackEntity");
    if (g_hBacktrackEntity == null)
        SetFailState("Failed to create detour 'CLagCompensationManager::BacktrackEntity'.");

    g_iOffsetLerpTime = gameData.GetOffset("CBasePlayer::m_fLerpTime");
    delete gameData;
    if (g_iOffsetLerpTime == -1)
        SetFailState("Failed to get offset 'CBasePlayer::m_fLerpTime'.");
    if (!g_hStartLagCompensation.Enable(Hook_Pre, DHook_StartLagCompensation))
        SetFailState("Failed to detour 'CLagCompensationManager::StartLagCompensation'.");

    g_hConVarEnable = CreateConVar(
        "l4d2_npc_lagcomp_fix", "1",
        "Rewind common infected and witches by the shooter's cl_interp_npcs for gunshots (0 = off, 1 = on)",
        _, true, 0.0, true, 1.0);
    g_hConVarMaxUnlag = FindConVar("sv_maxunlag");
    AutoExecConfig(true, "l4d2_npc_lagcomp_fix");

    g_hConVarEnable.AddChangeHook(ConVarChanged_Update);
    g_hConVarMaxUnlag.AddChangeHook(ConVarChanged_Update);
    ReadConVars();

    CreateTimer(QUERY_INTERVAL, Timer_QueryNpcInterp, _, TIMER_REPEAT);

    // Late load
    int entity = -1;
    while ((entity = FindEntityByClassname(entity, "infected")) != -1)
        g_bNpc[entity] = true;
    entity = -1;
    while ((entity = FindEntityByClassname(entity, "witch")) != -1)
        g_bNpc[entity] = true;
    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i))
            QueryNpcInterp(i);
    }
}

public void OnConfigsExecuted()
{
    ReadConVars();
}

public void OnMapStart()
{
    // l4d2_posesync도 같은 함수의 목표 시각을 읽어 애니메이션 시각을 계산하므로 그보다 나중에 실행되어야 한다.
    // 콜백은 등록한 순서대로 불리므로, 다른 플러그인이 모두 로드된 뒤인 여기서 등록하고 맵마다 다시 맨 뒤로 보낸다.
    if (g_bHooked)
        g_hBacktrackEntity.Disable(Hook_Pre, DHook_BacktrackEntity);
    g_bHooked = g_hBacktrackEntity.Enable(Hook_Pre, DHook_BacktrackEntity);
    if (!g_bHooked)
        SetFailState("Failed to detour 'CLagCompensationManager::BacktrackEntity'.");
}

public void OnClientPutInServer(int client)
{
    g_iNpcInterpTicks[client] = 0;
    QueryNpcInterp(client);
}

public void OnClientDisconnect(int client)
{
    g_iNpcInterpTicks[client] = 0;
}

public Action OnPlayerRunCmd(int client, int &buttons, int &impulse, float vel[3], float angles[3], int &weapon, int &subtype, int &cmdnum, int &tickcount, int &seed, int mouse[2])
{
    // 랙 보상은 플레이어의 명령을 처리하는 동안 실행된다
    g_iShooter = client;
    return Plugin_Continue;
}

public void OnPlayerRunCmdPost(int client, int buttons, int impulse, const float vel[3], const float angles[3], int weapon, int subtype, int cmdnum, int tickcount, int seed, const int mouse[2])
{
    g_iShooter = 0;
}

public void OnEntityCreated(int entity, const char[] classname)
{
    if (entity > MaxClients && entity < MAX_ENTITIES)
        g_bNpc[entity] = strcmp(classname, "infected") == 0 || strcmp(classname, "witch") == 0;
}

public void OnEntityDestroyed(int entity)
{
    if (entity > MaxClients && entity < MAX_ENTITIES)
        g_bNpc[entity] = false;
}

void ConVarChanged_Update(ConVar convar, const char[] oldValue, const char[] newValue)
{
    ReadConVars();
}

void ReadConVars()
{
    g_bEnable   = g_hConVarEnable.BoolValue;
    g_fMaxUnlag = g_hConVarMaxUnlag.FloatValue;
}

Action Timer_QueryNpcInterp(Handle timer)
{
    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i))
            QueryNpcInterp(i);
    }
    return Plugin_Continue;
}

// cl_interp_npcs는 서버로 전송되지 않는 클라이언트 cvar라서 직접 물어봐야 한다
void QueryNpcInterp(int client)
{
    if (!IsFakeClient(client))
        QueryClientConVar(client, "cl_interp_npcs", ConVarQuery_NpcInterp, GetClientUserId(client));
}

void ConVarQuery_NpcInterp(QueryCookie cookie, int client, ConVarQueryResult result, const char[] cvarName, const char[] cvarValue, int userId)
{
    if (GetClientOfUserId(userId) != client)
        return;

    float interp              = result == ConVarQuery_Okay ? StringToFloat(cvarValue) : 0.0;
    g_iNpcInterpTicks[client] = interp > 0.0 ? TimeToTicks(interp) : 0;
}

// 근접무기와 밀치기는 사거리가 짧아서 더 되감으면 달려오는 좀비가 늦게 닿으므로 총격에만 적용한다.
// 총격의 종류는 2이고 l4d2_posesync가 1로 바꾸기도 하지만, 근접무기와 밀치기는 항상 0이다.
MRESReturn DHook_StartLagCompensation(DHookParam params)
{
    g_bGunshot = params.Get(2) != LAG_COMPENSATE_BOUNDS;
    return MRES_Ignored;
}

// 엔진은 모든 엔티티를 cl_interp만큼만 되감지만, 클라이언트는 일반 좀비와 윗치를 cl_interp_npcs만큼 늦게 그린다.
// 클라이언트의 보간은 정수 틱 단위이므로 두 값의 틱 차이만큼 목표 시각을 더 과거로 옮긴다.
MRESReturn DHook_BacktrackEntity(DHookReturn ret, DHookParam params)
{
    if (!g_bEnable || !g_bGunshot || g_iShooter == 0 || g_iNpcInterpTicks[g_iShooter] == 0)
        return MRES_Ignored;

    int entity = params.Get(1);
    if (entity <= MaxClients || entity >= MAX_ENTITIES || !g_bNpc[entity])
        return MRES_Ignored;

    int extraTicks = g_iNpcInterpTicks[g_iShooter] - TimeToTicks(GetEntDataFloat(g_iShooter, g_iOffsetLerpTime));
    if (extraTicks <= 0)
        return MRES_Ignored;

    // sv_maxunlag보다 오래된 위치 기록은 엔진이 지운다
    float engineTime = params.Get(2);
    float targetTime = engineTime - extraTicks * GetTickInterval();
    float oldestTime = GetGameTime() - g_fMaxUnlag;
    if (targetTime < oldestTime)
        targetTime = oldestTime;
    if (targetTime >= engineTime)
        return MRES_Ignored;

    params.Set(2, targetTime);
    return MRES_ChangedHandled;
}

int TimeToTicks(float time)
{
    return RoundToFloor(time / GetTickInterval() + 0.5);
}
