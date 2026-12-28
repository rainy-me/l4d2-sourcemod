#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <sdkhooks>
#include <left4dhooks>

public Plugin myinfo =
{
    name        = "L4D2 Get-Up Damage Fix",
    author      = "Rainy",
    description = "일어나는 애니메이션이 진행되는 동안의 무적 시간 불일치 문제를 고칩니다.",
    version     = "1.1.2",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_getup_damage_fix"
};

public void OnPluginStart()
{
    for (int i = 1; i <= MaxClients; i++)
    {
        if (IsClientInGame(i))
            OnClientPutInServer(i);
    }
}

public void OnClientPutInServer(int client)
{
    SDKHook(client, SDKHook_OnTakeDamage, Hook_OnTakeDamage);
}

Action Hook_OnTakeDamage(int victim, int &attacker, int &inflictor, float &damage, int &damagetype, int &weapon, float damageForce[3], float damagePosition[3])
{
    if (IsAliveSurvivor(victim) && IsPlayingGetUpAnim(victim))
        return Plugin_Handled;

    return Plugin_Continue;
}

bool IsAliveSurvivor(int client)
{
    return (client > 0 && client <= MaxClients && IsClientInGame(client) && IsPlayerAlive(client) && GetClientTeam(client) == L4D_TEAM_SURVIVOR);
}

bool IsPlayingGetUpAnim(int client)
{
    switch (PlayerAnimState.FromPlayer(client).GetMainActivity())
    {
        case L4D2_ACT_TERROR_POUNCED_TO_STAND,     // 헌터에게서 풀려나 일어남
             L4D2_ACT_TERROR_CHARGERHIT_LAND_SLOW, // 차저에게서 풀려나거나 치여 날아간 뒤 일어남
             L4D2_ACT_TERROR_TANKPUNCH_LAND:       // 탱크 펀치나 돌에 맞고 일어남
            return true;

        // 제세동기로 소생되어 일어남. 무력화된 생존자를 팀원이 일으켜 줄 때도 같은 동작이 나온다
        case L4D2_ACT_TERROR_INCAP_TO_STAND:
            return L4D2_GetPlayerUseAction(client) == L4D2UseAction_GettingDefibed;

        // 벽이나 바닥에 처박힌 뒤 차저가 죽으면 이 동작이 이어지며 그대로 일어난다
        case L4D2_ACT_TERROR_SLAMMED_WALL, L4D2_ACT_TERROR_SLAMMED_GROUND:
            return !IsHeldByCharger(client);
    }
    return false;
}

bool IsHeldByCharger(int client)
{
    if (L4D_GetAttackerCarry(client) > 0 || L4D_GetAttackerCharger(client) > 0)
        return true;

    // 처박힌 뒤 내려찍기가 시작되기 전까지는 위의 두 값이 비어 있을 수 있다
    int charger = L4D2_GetQueuedPummelAttacker(client);
    return (charger > 0 && charger <= MaxClients && IsClientInGame(charger) && IsPlayerAlive(charger)
            && L4D2_GetQueuedPummelVictim(charger) == client && L4D2_IsInQueuedPummel(charger));
}
