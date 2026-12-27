#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <sdkhooks>

#define TEAM_SURVIVOR   2
#define BASE_INTERVAL   (1.0 / 30.0)
#define GROUND_DISTANCE 2.0    // 엔진이 착지로 처리하는 바닥과의 거리
#define MAX_BASE_TICKS  600
#define MIN_EXCESS      0.01    // 소수 오차로 생긴 초과분은 낙뎀으로 보지 않는다

// 이번 틱의 이동 처리 직전 상태. Speed는 낙하 속도로, 아래 방향이 양수다.
bool   g_bAirborne[MAXPLAYERS + 1];
float  g_fStartOrigin[MAXPLAYERS + 1][3];
float  g_fStartVelocity[MAXPLAYERS + 1][3];
float  g_fStartSpeed[MAXPLAYERS + 1];

// 30틱이었다면 공중에서 맞았을 첫 틱의 상태
float  g_fBaseSpeed[MAXPLAYERS + 1];
float  g_fBaseZ[MAXPLAYERS + 1];

ConVar g_hConVarGravity;
ConVar g_hConVarFallSpeedSafe;

public Plugin myinfo =
{
    name        = "L4D2 Tickrate Fall Damage Fix",
    author      = "Rainy",
    description = "틱레이트가 높을 때 늘어나는 낙하 데미지를 30틱 기준으로 고칩니다.",
    version     = "1.0.0",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_tickrate_fall_damage_fix"
};

public void OnPluginStart()
{
    g_hConVarGravity       = FindConVar("sv_gravity");
    g_hConVarFallSpeedSafe = FindConVar("fall_speed_safe");

    if (g_hConVarFallSpeedSafe == null)
        SetFailState("fall_speed_safe cvar를 찾을 수 없습니다.");

    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i))
            OnClientPutInServer(i);
    }
}

public void OnClientPutInServer(int client)
{
    g_bAirborne[client] = false;

    SDKHook(client, SDKHook_PreThinkPost, Hook_PreThinkPost);
    SDKHook(client, SDKHook_OnTakeDamage, Hook_OnTakeDamage);
}

void Hook_PreThinkPost(int client)
{
    bool wasAirborne    = g_bAirborne[client];
    g_bAirborne[client] = IsAirborneSurvivor(client);

    if (!g_bAirborne[client])
        return;

    float lastZ     = g_fStartOrigin[client][2];
    float lastSpeed = g_fStartSpeed[client];

    GetClientAbsOrigin(client, g_fStartOrigin[client]);
    GetEntPropVector(client, Prop_Data, "m_vecAbsVelocity", g_fStartVelocity[client]);
    g_fStartSpeed[client] = -g_fStartVelocity[client][2];

    float speed           = g_fStartSpeed[client];
    float z               = g_fStartOrigin[client][2];
    float gravity         = GetGravity(client);
    float interval        = GetTickInterval();
    float tickSpeed       = gravity * interval;

    if (!wasAirborne)
    {
        if (speed > tickSpeed * 0.25 && speed < tickSpeed * 0.75)
        {
            // 걸어서 떨어짐: 발이 떨어진 틱에는 중력이 절반만 붙는다.
            speed += (gravity * BASE_INTERVAL - tickSpeed) * 0.5;
        }
        else if (speed < -tickSpeed || (speed >= tickSpeed * 0.75 && speed < tickSpeed * 1.25))
        {
            // 점프하거나 멈춘 상태에서 떨어짐: 이미 한 틱이 지났으므로 되돌린 뒤 30틱으로 한 틱 진행한다.
            z += (speed - tickSpeed * 0.5) * interval;
            speed -= tickSpeed;
            StepFall(speed, z, gravity);
        }
    }
    else if (FloatAbs(speed - lastSpeed - tickSpeed) < 1.0)
    {
        // 점프하거나 공중에서 앉고 일어설 때 속도는 그대로인데 위치만 옮겨지므로 그만큼 같이 옮긴다.
        float shift = z - (lastZ - (lastSpeed + tickSpeed * 0.5) * interval);
        if (FloatAbs(shift) > 1.0)
            g_fBaseZ[client] += shift;

        return;
    }

    // 공중에서 밀리거나 부딪혀 속도가 바뀌었으면 그 상태에서 다시 시작한다.
    g_fBaseSpeed[client] = speed;
    g_fBaseZ[client]     = z;
}

Action Hook_OnTakeDamage(int victim, int &attacker, int &inflictor, float &damage, int &damagetype)
{
    // trigger_hurt가 주는 DMG_FALL은 제외하고, 엔진이 준 낙뎀(inflictor가 월드)만 고친다.
    if (!(damagetype & DMG_FALL) || inflictor != 0 || !g_bAirborne[victim])
        return Plugin_Continue;

    if (GetTickInterval() > BASE_INTERVAL - 0.0001)
        return Plugin_Continue;

    float safeSpeed    = g_hConVarFallSpeedSafe.FloatValue;
    float engineExcess = g_fStartSpeed[victim] - safeSpeed;
    if (engineExcess <= 0.0)
        return Plugin_Continue;

    float baseExcess = GetBaseLandingSpeed(victim) - safeSpeed;
    if (baseExcess < MIN_EXCESS)
        return Plugin_Handled;

    // 낙뎀은 (판정 속도 - fall_speed_safe)의 제곱에 비례한다.
    float ratio = baseExcess / engineExcess;
    damage *= ratio * ratio;
    return Plugin_Changed;
}

// 30틱이었다면 착지하는 틱이 시작될 때 가졌을 낙하 속도
float GetBaseLandingSpeed(int client)
{
    float gravity = GetGravity(client);
    float landZ   = GetGroundZ(client, gravity) + GROUND_DISTANCE;
    float speed   = g_fBaseSpeed[client];
    float z       = g_fBaseZ[client];

    for (int i = 0; i < MAX_BASE_TICKS; i++)
    {
        float judgedSpeed = speed;
        StepFall(speed, z, gravity);

        if (speed > 0.0 && z <= landZ)
            return judgedSpeed;
    }

    return g_fStartSpeed[client];
}

// 이동 처리 도중에는 엔티티 위치가 아직 갱신되지 않아, 이번 틱의 이동 경로를 추적해 바닥 높이를 구한다.
float GetGroundZ(int client, float gravity)
{
    float interval = GetTickInterval();
    float start[3];
    float end[3];
    float mins[3];
    float maxs[3];

    end = g_fStartVelocity[client];
    end[2] -= gravity * interval * 0.5;
    ScaleVector(end, interval);
    AddVectors(g_fStartOrigin[client], end, end);
    end[2] -= GROUND_DISTANCE;
    float endZ = end[2];

    GetClientMins(client, mins);
    GetClientMaxs(client, maxs);
    TR_TraceHullFilter(g_fStartOrigin[client], end, mins, maxs, MASK_PLAYERSOLID, TraceFilter_PlayerMovement);
    TR_GetEndPosition(start);

    // 바닥보다 벽에 먼저 닿았을 수 있으므로 그 자리에서 아래로 한 번 더 추적한다.
    end    = start;
    end[2] = endZ;
    TR_TraceHullFilter(start, end, mins, maxs, MASK_PLAYERSOLID, TraceFilter_PlayerMovement);
    TR_GetEndPosition(end);
    return end[2];
}

bool TraceFilter_PlayerMovement(int entity, int contentsMask)
{
    if (entity == 0)
        return true;

    if (entity <= MaxClients)
        return false;

    // 플레이어의 이동을 막지 않는 충돌 그룹 (무기, 잔해 등. SDK의 CGameRules::ShouldCollide 기준)
    switch (GetEntProp(entity, Prop_Data, "m_CollisionGroup"))
    {
        case 1, 2, 3, 10, 11, 12, 14, 16, 17:
            return false;
    }

    return true;
}

float GetGravity(int client)
{
    // m_flGravity가 0이면 엔진은 1배로 취급한다.
    float multiplier = GetEntityGravity(client);
    return g_hConVarGravity.FloatValue * (multiplier == 0.0 ? 1.0 : multiplier);
}

void StepFall(float &speed, float &z, float gravity)
{
    z -= (speed + gravity * BASE_INTERVAL * 0.5) * BASE_INTERVAL;
    speed += gravity * BASE_INTERVAL;
}

bool IsAirborneSurvivor(int client)
{
    return IsPlayerAlive(client) && GetClientTeam(client) == TEAM_SURVIVOR
        && GetEntityMoveType(client) == MOVETYPE_WALK
        && GetEntPropEnt(client, Prop_Send, "m_hGroundEntity") == -1;
}
