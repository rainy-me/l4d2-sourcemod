#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdkhooks>
#include <sdktools>

#define MAX_EDICTS 2048

ConVar g_hConVarMultiplier;
float  g_fBaseSpeed[MAX_EDICTS];    // 배율을 적용하기 전의 문 속도

public Plugin myinfo =
{
    name        = "L4D2 Tickrate Door Fix",
    author      = "Rainy",
    description = "틱레이트 변경에 따른 문 속도 문제를 고칩니다.",
    version     = "1.0.5",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_tickrate_door_fix"
};

public void OnPluginStart()
{
    g_hConVarMultiplier = CreateConVar(
        "l4d2_tickrate_door_fix_speed_multiplier", "1.6",
        "Sets the speed of all prop_door entities on a map. 1.15 = 115% speed",
        FCVAR_NOTIFY, true, 0.1);
    g_hConVarMultiplier.AddChangeHook(ConVarChanged_Multiplier);
    AutoExecConfig(true, "l4d2_tickrate_door_fix");

    // Late load
    int door = -1;
    while ((door = FindEntityByClassname(door, "prop_door_rotating*")) != -1)
        Hook_SpawnPost(door);
}

public void OnPluginEnd()
{
    ScaleAllDoors(1.0);
}

public void OnEntityCreated(int entity, const char[] classname)
{
    // prop_door_rotating, prop_door_rotating_checkpoint
    if (StrContains(classname, "prop_door_rotating", false) == 0)
        SDKHook(entity, SDKHook_SpawnPost, Hook_SpawnPost);
}

void Hook_SpawnPost(int door)
{
    if (!IsValidEntity(door))
        return;

    g_fBaseSpeed[door] = GetEntPropFloat(door, Prop_Data, "m_flSpeed");
    ScaleDoor(door, g_hConVarMultiplier.FloatValue);
}

void ConVarChanged_Multiplier(ConVar convar, const char[] oldValue, const char[] newValue)
{
    ScaleAllDoors(convar.FloatValue);
}

void ScaleAllDoors(float multiplier)
{
    int door = -1;
    while ((door = FindEntityByClassname(door, "prop_door_rotating*")) != -1)
        ScaleDoor(door, multiplier);
}

void ScaleDoor(int door, float multiplier)
{
    SetEntPropFloat(door, Prop_Data, "m_flSpeed", g_fBaseSpeed[door] * multiplier);
}
