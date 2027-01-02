#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdktools>
#include <hxlib>

#define KICK_DELAY 0.15
#define EFL_KILLME (1 << 0)

bool  g_bPluginStarted;

// 사망(탱크는 사망 애니메이션 시작 포함) 처리 중인지. 이 동안 나는 소리만 옮긴다
bool  g_bDying[MAXPLAYERS_L4D2 + 1];
float g_fDeathPos[MAXPLAYERS_L4D2 + 1][3];

public Plugin myinfo =
{
    name        = "L4D2 Kick Dead SI",
    author      = "Rainy",
    description = "죽은 특수좀비 봇을 추방하여 리스폰 간격이 6초 미만일 때의 지연을 막습니다.",
    version     = "1.0.1",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/archive/l4d2_kick_dead_si"
};

public void OnPluginStart()
{
    AddNormalSoundHook(SoundHook_Normal);
}

// 늦게 로드된 경우에도 OnPluginStart 직후에 불린다
public void OnAllPluginsLoaded()
{
    if (!g_bPluginStarted && LibraryExists(HXLIB_LIBRARY))
        StartPlugin();
}

public void OnLibraryAdded(const char[] name)
{
    if (!g_bPluginStarted && strcmp(name, HXLIB_LIBRARY) == 0)
        StartPlugin();
}

public void OnLibraryRemoved(const char[] name)
{
    if (strcmp(name, HXLIB_LIBRARY) == 0)
        g_bPluginStarted = false;
}

public void OnClientPutInServer(int client)
{
    if (g_bPluginStarted && IsFakeClient(client))
        HookClient(client);
}

void StartPlugin()
{
    g_bPluginStarted = true;

    // 늦게 로드되면 hxlib가 OnIncapacitatedAsTank 사용 여부를 다시 확인해야 한다
    HXLibRescanForwards();

    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i) && IsFakeClient(i))
            HookClient(i);
    }
}

void HookClient(int client)
{
    g_bDying[client] = false;

    AddEntityHook(client, EntityHook_EventKilled, EHook_Pre, EntityHook_EventKilledPre);
    AddEntityHook(client, EntityHook_EventKilled, EHook_Post, EntityHook_EventKilledPost);
}

// 탱크의 사망 소리는 실제 사망이 아니라 사망 애니메이션이 시작될 때 난다
public Action OnIncapacitatedAsTank(int client, int &attacker, int &inflictor, float &damage, int &damageType, int weapon, const float damageForce[3], const float damagePos[3])
{
    if (IsFakeClient(client))
        BeginDeath(client);

    return Plugin_Continue;
}

public void OnIncapacitatedAsTank_Post(int client, int attacker, int inflictor, float damage, int damageType, int weapon, const float damageForce[3], const float damagePos[3], bool handled)
{
    g_bDying[client] = false;
}

// 스피터가 추방되면 남은 침의 공격자가 사라져 피격 음악과 대사가 나지 않으므로 스피터는 추방하지 않는다
Action EntityHook_EventKilledPre(int victim, int &attacker, int &inflictor, float &damage, int &damageType, int &weapon, float damageForce[3], float damagePos[3])
{
    if (GetClientTeam(victim) == Team_Infected && GetZombieClass(victim) != ZClass_Spitter)
        BeginDeath(victim);

    return Plugin_Continue;
}

void EntityHook_EventKilledPost(int victim, int attacker, int inflictor, float damage, int damageType, int weapon, const float damageForce[3], const float damagePos[3], bool handled)
{
    if (!g_bDying[victim])
        return;

    g_bDying[victim] = false;
    if (!handled)
        CreateTimer(KICK_DELAY, Timer_Kick, GetClientUserId(victim), TIMER_FLAG_NO_MAPCHANGE);
}

void BeginDeath(int client)
{
    g_bDying[client] = true;
    GetCollisionCenter(client, g_fDeathPos[client]);
}

void Timer_Kick(Handle timer, int userid)
{
    int client = GetClientOfUserId(userid);
    if (client && IsClientInGame(client) && !IsPlayerAlive(client))
        KickClient(client);
}

// 봇이 추방되면 봇에서 나던 소리도 끊기므로, 사망 소리를 ragdoll이나 사망 위치에서 나게 한다
Action SoundHook_Normal(int clients[64], int &numClients, char sample[PLATFORM_MAX_PATH], int &entity, int &channel, float &volume, int &level, int &pitch, int &flags, char soundEntry[PLATFORM_MAX_PATH], int &seed)
{
    if (entity < 1 || entity > MaxClients || !g_bDying[entity])
        return Plugin_Continue;

    if (volume <= 0.0 || strcmp(sample, "common/null.wav") == 0)
        return Plugin_Continue;

    // 다른 소리가 많으면 SNDCHAN_AUTO는 재생되지 않을 수 있어 SNDCHAN_STATIC을 쓴다
    int ragdoll = GetRagdoll(entity);
    if (ragdoll == -1)
    {
        EmitSound(clients, numClients, sample, SOUND_FROM_WORLD, SNDCHAN_STATIC, level, flags, volume, pitch, _, g_fDeathPos[entity]);
        return Plugin_Handled;
    }

    entity  = ragdoll;
    channel = SNDCHAN_STATIC;
    return Plugin_Changed;
}

// l4d2_ragdoll_remover 등이 이미 제거를 예약한 ragdoll은 없는 것으로 본다
int GetRagdoll(int client)
{
    int ragdoll = GetEntPropEnt(client, Prop_Send, "m_hRagdoll");
    if (ragdoll <= MaxClients || GetEntProp(ragdoll, Prop_Data, "m_iEFlags") & EFL_KILLME)
        return -1;

    return ragdoll;
}
