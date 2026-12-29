#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <left4dhooks>

#define TANK_CHECK_INTERVAL 1.0
#define TEAM_INFECTED       3
#define Z_TANK              8

ConVar g_hConVarGlowColor;
ConVar g_hConVarGlowRange;
ConVar g_hConVarFlashing;
Handle g_hCheckTimer;

public Plugin myinfo =
{
    name        = "L4D2 Tank Props Glow",
    author      = "Rainy",
    description = "탱크가 날릴 수 있는 물체에 글로우 효과를 줍니다.",
    version     = "1.2.6",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_tank_props_glow"
};

public void OnPluginStart()
{
    g_hConVarGlowColor = CreateConVar(
        "l4d2_tank_props_glow_color", "255 0 0",
        "Glow color (RGB) for props.",
        FCVAR_NOTIFY);
    g_hConVarGlowRange = CreateConVar(
        "l4d2_tank_props_glow_range", "700",
        "Glow range for props. (0=unlimited)",
        FCVAR_NOTIFY, true, 0.0);
    g_hConVarFlashing = CreateConVar(
        "l4d2_tank_props_glow_flashing", "0",
        "Flashing glow effect for props. (0=OFF, 1=ON)",
        FCVAR_NOTIFY, true, 0.0, true, 1.0);
    AutoExecConfig(true, "l4d2_tank_props_glow");

    HookEvent("tank_spawn", Event_TankSpawn);
    HookEvent("tank_killed", Event_TankKilled);
    HookEvent("round_end", Event_RoundEnd);

    // Late load
    if (IsAnyTankAlive())
        StartTankPropsGlow();
}

public void OnPluginEnd()
{
    ToggleTankPropsGlow(false);
}

// OnMapStart는 늦은 로드 때도 불려서 OnPluginStart에서 만든 타이머를 잃어버리므로 여기서 비운다
public void OnMapEnd()
{
    // 타이머는 TIMER_FLAG_NO_MAPCHANGE로 닫힌다
    g_hCheckTimer = null;
}

void Event_TankSpawn(Event event, const char[] name, bool dontBroadcast)
{
    StartTankPropsGlow();
}

void StartTankPropsGlow()
{
    ToggleTankPropsGlow(true);
    // tank_killed 없이 탱크가 사라지는 경우 대비
    // 탱크가 여러 마리여도 타이머는 하나만 돈다
    if (g_hCheckTimer == null)
        g_hCheckTimer = CreateTimer(TANK_CHECK_INTERVAL, Timer_CheckTanks, _, TIMER_REPEAT | TIMER_FLAG_NO_MAPCHANGE);
}

void Event_TankKilled(Event event, const char[] name, bool dontBroadcast)
{
    RequestFrame(Frame_CheckTanksAndRemoveGlow);
}

void Event_RoundEnd(Event event, const char[] name, bool dontBroadcast)
{
    ToggleTankPropsGlow(false);
}

void Frame_CheckTanksAndRemoveGlow()
{
    if (!IsAnyTankAlive())
        ToggleTankPropsGlow(false);
}

Action Timer_CheckTanks(Handle timer)
{
    if (IsAnyTankAlive())
        return Plugin_Continue;
    ToggleTankPropsGlow(false);
    g_hCheckTimer = null;
    return Plugin_Stop;
}

void ToggleTankPropsGlow(bool enable)
{
    int color[3];
    if (enable)
        GetColor(color);

    static const char classnames[][] = { "prop_physics", "prop_car_alarm" };
    for (int i = 0; i < sizeof(classnames); i++)
    {
        int entity = -1;
        while ((entity = FindEntityByClassname(entity, classnames[i])) != -1)
        {
            if (!IsTankProp(entity))
                continue;

            if (enable)
            {
                L4D2_SetEntityGlow(entity, L4D2Glow_Constant, g_hConVarGlowRange.IntValue,
                                   0, color, g_hConVarFlashing.BoolValue);
            }
            else
            {
                L4D2_RemoveEntityGlow(entity);
            }
        }
    }
}

void GetColor(int color[3])
{
    char colorString[32];
    g_hConVarGlowColor.GetString(colorString, sizeof(colorString));
    if (!StringToColor(colorString, color))
        SetFailState("Invalid color format.");
}

bool IsTankProp(int entity)
{
    // 아틀라스 볼, 벽돌 팔레트, 쓰레기통, 지게차, 통나무, 택시, 나무
    static const char keywords[][] = { "atlas_break_ball", "brickpallets.mdl", "dumpster", "forklift", "log", "taxi", "tree" };

    char              modelName[128];
    GetEntPropString(entity, Prop_Data, "m_ModelName", modelName, sizeof(modelName));

    int fileStart = FindCharInString(modelName, '/', true) + 1;

    // 머플러, 바퀴 같은 작은 자동차 부품 제외 (carparts_*, tire001c_car)
    if (strncmp(modelName[fileStart], "carparts", 8, false) == 0 || strncmp(modelName[fileStart], "tire", 4, false) == 0)
        return false;

    // 자동차류 (트럭·밴 제외)
    if (StrContains(modelName, "vehicle", false) != -1 && StrContains(modelName, "car", false) != -1)
        return true;

    // 폴더명(props_street 등) 오탐 방지: 파일명만 비교
    for (int i = 0; i < sizeof(keywords); i++)
    {
        if (StrContains(modelName[fileStart], keywords[i], false) != -1)
            return true;
    }

    return false;
}

bool IsAnyTankAlive()
{
    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsAliveTank(i))
            return true;
    }
    return false;
}

bool IsAliveTank(int client)
{
    return (IsClient(client) && IsClientInGame(client) && GetClientTeam(client) == TEAM_INFECTED && IsPlayerAlive(client) && IsTank(client));
}

bool IsTank(int client)
{
    return (GetEntProp(client, Prop_Send, "m_zombieClass") == Z_TANK);
}

bool IsClient(int index)
{
    return index > 0 && index <= MaxClients;
}

bool StringToColor(const char[] str, int color[3])
{
    char parts[3][8];
    if (ExplodeString(str, " ", parts, sizeof(parts), sizeof(parts[])) != 3)
        return false;

    for (int i = 0; i < sizeof(parts); i++)
    {
        if (!StringToIntEx(parts[i], color[i]) || color[i] < 0 || color[i] > 255)
            return false;
    }
    return true;
}
