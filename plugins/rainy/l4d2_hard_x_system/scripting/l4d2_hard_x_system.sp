#pragma semicolon 1
#pragma newdecls required

#include <sourcemod>
#include <left4dhooks>
#include <multicolors>

#define ADMINS_FILE     "ems/admin system/admins.txt"
#define MIN_LEVEL       1
#define MAX_LEVEL       28
#define SI_COUNT        6
#define MAX_COMMON      100
#define BASE_COMMON     30
#define MAX_RESPAWN     999
#define MAX_RELAX_TIME  999
#define MAX_RELAX_FLOW  99999
#define BASE_RELAX_FLOW 3000.0
#define SLOT_MARGIN     5

// 디렉터가 묻는 키이자 저장 파일의 키
#define RELAX_FLOW_KEY  "RelaxMaxFlowTravel"

// 디렉터는 최대 특좀 수가 이보다 적어도 스폰 슬롯을 이만큼 유지한다
#define MIN_SPAWN_SLOTS 3

enum
{
    CMD_HARD,
    CMD_LIMIT,
    CMD_RESPAWN,
    CMD_AGGRESSIVE,
    CMD_COMMON,
    CMD_RELAX_TIME,
    CMD_RELAX_FLOW
};

enum
{
    RELAX_TIME_MIN,
    RELAX_TIME_MAX,
    RELAX_TIME_COUNT
};

// 디렉터가 묻는 키는 이름 + "Limit" (HunterLimit)
static const char g_sNames[SI_COUNT][] = { "Boomer", "Charger", "Hunter", "Jockey", "Smoker", "Spitter" };

// 디렉터가 묻는 키이자 저장 파일의 키
static const char g_sRelaxTimeKeys[RELAX_TIME_COUNT][] = { "RelaxMinInterval", "RelaxMaxInterval" };

// director_relax_min_interval, director_relax_max_interval의 게임 기본값
static const float g_fBaseRelaxTime[RELAX_TIME_COUNT] = { 30.0, 45.0 };

ConVar g_hConVarGameMode;
ConVar g_hConVarRelaxTime[RELAX_TIME_COUNT];
ConVar g_hConVarRelaxFlow;
bool   g_bAllowed;                        // coop, realism에서만 동작한다
char   g_sGameMode[32];
char   g_sPath[PLATFORM_MAX_PATH];
int    g_iLevel;                          // 0이면 꺼짐
int    g_iLimits[SI_COUNT];               // -1이면 GetBaseLimit() 값
int    g_iRespawn;                        // -1이면 레벨 기준 기본값 (6 이하 20, 7 이상 15)
bool   g_bAggressive;                     // cm_AggressiveSpecials. 꺼져 있으면 디렉터 기본값
int    g_iCommonLimit;                    // cm_CommonLimit. -1이면 디렉터 기본값
int    g_iRelaxTime[RELAX_TIME_COUNT];    // 최소, 최대는 항상 함께 설정한다. -1이면 디렉터 기본값
int    g_iRelaxFlow;                      // 이 거리만큼 전진하면 시간이 남아도 릴렉스가 끝난다. -1이면 디렉터 기본값
bool   g_bReadingDefault;                 // 디렉터 기본값을 읽는 동안에는 응답하지 않는다

public Plugin myinfo =
{
    name        = "L4D2 Hard X System",
    author      = "Rainy",
    description = "하드 모드를 적용합니다.",
    version     = "1.6.1",
    url         = "https://github.com/rainy-me/l4d2-sourcemod/tree/main/plugins/rainy/l4d2_hard_x_system"
};

public void OnPluginStart()
{
    g_hConVarGameMode = FindConVar("mp_gamemode");
    g_hConVarGameMode.AddChangeHook(ConVarChanged_GameMode);
    ReadGameMode();

    g_hConVarRelaxTime[RELAX_TIME_MIN] = FindConVar("director_relax_min_interval");
    g_hConVarRelaxTime[RELAX_TIME_MAX] = FindConVar("director_relax_max_interval");
    g_hConVarRelaxFlow                 = FindConVar("director_relax_max_flow_travel");

    LoadTranslations("l4d2_hard_x_system.phrases");

    BuildPath(Path_SM, g_sPath, sizeof(g_sPath), "data/l4d2_hard_x_system.cfg");
    LoadSettings();

    RegConsoleCmd("sm_hard", Cmd_Hard, "Set the hard level.");
    RegConsoleCmd("sm_hardl", Cmd_Limit, "Set the limit of SI.");
    RegConsoleCmd("sm_hardr", Cmd_Respawn, "Set the SI respawn interval.");
    RegConsoleCmd("sm_harda", Cmd_Aggressive, "Turn aggressive SI on or off.");
    RegConsoleCmd("sm_hardc", Cmd_Common, "Set the limit of CI.");
    RegConsoleCmd("sm_hardt", Cmd_RelaxTime, "Set the director relax time.");
    RegConsoleCmd("sm_hardf", Cmd_RelaxFlow, "Set the director relax flow.");
}

void ConVarChanged_GameMode(ConVar convar, const char[] oldValue, const char[] newValue)
{
    ReadGameMode();
}

void ReadGameMode()
{
    g_hConVarGameMode.GetString(g_sGameMode, sizeof(g_sGameMode));
    for (int i = 0; g_sGameMode[i] != '\0'; i++)
        g_sGameMode[i] = CharToLower(g_sGameMode[i]);

    g_bAllowed     = StrEqual(g_sGameMode, "coop") || StrEqual(g_sGameMode, "realism");
    g_sGameMode[0] = CharToUpper(g_sGameMode[0]);
}

void LoadSettings()
{
    ResetCustomSettings();

    KeyValues kv = new KeyValues("HardXSystem");
    if (kv.ImportFromFile(g_sPath))
    {
        int level = kv.GetNum("level");
        if (IsValidLevel(level))
            g_iLevel = level;

        int respawn = kv.GetNum("respawn");
        if (respawn >= 1 && respawn <= MAX_RESPAWN)
            g_iRespawn = respawn;

        g_bAggressive = kv.GetNum("aggressive") != 0;

        int common = kv.GetNum("common", -1);
        if (common >= 0 && common <= MAX_COMMON)
            g_iCommonLimit = common;

        for (int i = 0; i < SI_COUNT; i++)
        {
            int limit = kv.GetNum(g_sNames[i], -1);
            if (limit >= 0 && limit <= MAX_LEVEL)
                g_iLimits[i] = limit;
        }

        int minTime = kv.GetNum(g_sRelaxTimeKeys[RELAX_TIME_MIN], -1);
        int maxTime = kv.GetNum(g_sRelaxTimeKeys[RELAX_TIME_MAX], -1);
        if (IsValidRelaxTime(minTime, maxTime))
        {
            g_iRelaxTime[RELAX_TIME_MIN] = minTime;
            g_iRelaxTime[RELAX_TIME_MAX] = maxTime;
        }

        int flow = kv.GetNum(RELAX_FLOW_KEY, -1);
        if (flow >= 1 && flow <= MAX_RELAX_FLOW)
            g_iRelaxFlow = flow;
    }
    delete kv;
}

void SaveSettings(int client)
{
    KeyValues kv = new KeyValues("HardXSystem");
    kv.SetNum("level", g_iLevel);
    if (g_iRespawn != -1)
        kv.SetNum("respawn", g_iRespawn);
    if (g_bAggressive)
        kv.SetNum("aggressive", 1);
    if (g_iCommonLimit != -1)
        kv.SetNum("common", g_iCommonLimit);

    for (int i = 0; i < SI_COUNT; i++)
    {
        if (g_iLimits[i] != -1)
            kv.SetNum(g_sNames[i], g_iLimits[i]);
    }
    for (int i = 0; i < RELAX_TIME_COUNT; i++)
    {
        if (g_iRelaxTime[i] != -1)
            kv.SetNum(g_sRelaxTimeKeys[i], g_iRelaxTime[i]);
    }
    if (g_iRelaxFlow != -1)
        kv.SetNum(RELAX_FLOW_KEY, g_iRelaxFlow);
    if (!kv.ExportToFile(g_sPath))
    {
        LogError("Failed to save settings: %s", g_sPath);
        CReplyToCommand(client, "%t", "Save Failed");
    }
    delete kv;
}

void ResetCustomSettings()
{
    g_iRespawn     = -1;
    g_bAggressive  = false;
    g_iCommonLimit = -1;
    g_iRelaxFlow   = -1;
    for (int i = 0; i < SI_COUNT; i++)
        g_iLimits[i] = -1;
    for (int i = 0; i < RELAX_TIME_COUNT; i++)
        g_iRelaxTime[i] = -1;
}

public Action L4D_OnGetScriptValueInt(const char[] key, int &retVal)
{
    return OverrideScriptValue(key, retVal, false);
}

public Action L4D_OnGetScriptValueFloat(const char[] key, float &retVal)
{
    return OverrideScriptValue(key, retVal, true);
}

// 디렉터는 일반 coop에서도 cm_ 키를 먼저 묻고, 값이 -1이면 cm_ 없는 키로 넘어간다.
// 맵 스크립트의 종류별 Limit이 cm_BaseSpecialLimit을 덮어쓰는 버그 때문에 종류별 Limit도 함께 응답한다.
// https://github.com/Tsuey/L4D2-Community-Update/issues/317
Action OverrideScriptValue(const char[] key, any &retVal, bool isFloat)
{
    if (g_iLevel == 0 || !g_bAllowed || g_bReadingDefault)
        return Plugin_Continue;

    int value;
    if (StrEqual(key, "cm_MaxSpecials") || StrEqual(key, "DominatorLimit"))
    {
        value = g_iLevel;
    }
    else if (StrEqual(key, "cm_BaseSpecialLimit"))
    {
        value = GetBaseLimit();
    }
    else if (StrEqual(key, "cm_SpecialRespawnInterval"))
    {
        value = GetRespawnInterval();
        HoldSpareSlots(float(value));
    }
    else if (StrEqual(key, "cm_AggressiveSpecials"))
    {
        // 꺼져 있으면 응답하지 않고 디렉터 기본값에 맡긴다
        if (!g_bAggressive)
            return Plugin_Continue;

        value = 1;
    }
    else if (StrEqual(key, "cm_CommonLimit"))
    {
        // 설정하지 않았으면 응답하지 않고 디렉터 기본값에 맡긴다
        if (g_iCommonLimit == -1)
            return Plugin_Continue;

        value = g_iCommonLimit;
    }
    else if (StrEqual(key, g_sRelaxTimeKeys[RELAX_TIME_MIN]) || StrEqual(key, g_sRelaxTimeKeys[RELAX_TIME_MAX]))
    {
        // 설정하지 않았으면 응답하지 않고 디렉터 기본값에 맡긴다
        if (!HasCustomRelaxTime())
            return Plugin_Continue;

        int index = StrEqual(key, g_sRelaxTimeKeys[RELAX_TIME_MIN]) ? RELAX_TIME_MIN : RELAX_TIME_MAX;
        value     = g_iRelaxTime[index];
        if (IsShorterMapRelax(isFloat ? view_as<float>(retVal) : float(retVal), g_hConVarRelaxTime[index], value))
            return Plugin_Continue;
    }
    else if (StrEqual(key, RELAX_FLOW_KEY))
    {
        // 설정하지 않았으면 응답하지 않고 디렉터 기본값에 맡긴다
        if (g_iRelaxFlow == -1)
            return Plugin_Continue;

        value = g_iRelaxFlow;
        if (IsShorterMapRelax(isFloat ? view_as<float>(retVal) : float(retVal), g_hConVarRelaxFlow, value))
            return Plugin_Continue;
    }
    else
    {
        int index = FindLimitKey(key);
        if (index == -1)
            return Plugin_Continue;

        value = GetLimit(index);
    }

    if (isFloat)
        retVal = float(value);
    else
        retVal = value;
    return Plugin_Handled;
}

// 레벨이 MIN_SPAWN_SLOTS보다 낮으면 남는 슬롯의 대기 시간이 이미 끝나 있어, 특좀이 죽자마자 다른 종류가 스폰된다.
// 디렉터는 슬롯을 검사하기 직전마다 리스폰 간격을 물으므로, 그때 남는 슬롯의 대기 시간을 계속 미룬다.
void HoldSpareSlots(float interval)
{
    if (g_iLevel >= MIN_SPAWN_SLOTS)
        return;

    // CDirector에서 슬롯 배열(CUtlVectorFixedGrowable<CountdownTimer, 3>)은 차저 스폰 타이머 바로 뒤에 있다
    Address timer = view_as<Address>(L4D2Direct_GetSIClassSpawnTimer(view_as<int>(L4D2ZombieClass_Charger)));
    if (timer == Address_Null)
        return;

    Address vector = timer + view_as<Address>(12);
    Address slots  = LoadFromAddress(vector, NumberType_Int32);
    int     count  = LoadFromAddress(vector + view_as<Address>(52), NumberType_Int32);

    // 게임 업데이트로 구조가 바뀌면 엉뚱한 메모리를 건드리지 않는다
    if (slots == Address_Null || count < MIN_SPAWN_SLOTS || count > MAXPLAYERS)
        return;

    for (int i = g_iLevel; i < count; i++)
        CTimer_SetTimestamp(view_as<CountdownTimer>(slots + view_as<Address>(i * 12)), GetGameTime() + interval);
}

int FindLimitKey(const char[] key)
{
    for (int i = 0; i < SI_COUNT; i++)
    {
        int len = strlen(g_sNames[i]);
        if (strncmp(key, g_sNames[i], len) == 0 && StrEqual(key[len], "Limit"))
            return i;
    }
    return -1;
}

int GetBaseLimit()
{
    if (g_iLevel <= 4)
        return 1;
    if (g_iLevel <= 10)
        return 2;
    if (g_iLevel <= 15)
        return 3;
    if (g_iLevel <= 22)
        return 4;
    return 5;
}

int GetLimit(int index)
{
    return g_iLimits[index] != -1 ? g_iLimits[index] : GetBaseLimit();
}

int GetBaseRespawn()
{
    return g_iLevel <= 6 ? 20 : 15;
}

int GetRespawnInterval()
{
    return g_iRespawn != -1 ? g_iRespawn : GetBaseRespawn();
}

// 맵 스크립트가 정한 값, 없으면 게임 기본값. cvar는 서버에서 바꿨을 수 있어 읽지 않는다
int GetDefaultCommon()
{
    g_bReadingDefault = true;
    int limit         = L4D2_GetScriptValueInt("cm_CommonLimit", -1);
    if (limit == -1)
        limit = L4D2_GetScriptValueInt("CommonLimit", BASE_COMMON);
    g_bReadingDefault = false;
    return limit;
}

bool GetDefaultAggressive()
{
    g_bReadingDefault = true;
    bool aggressive   = L4D2_GetScriptValueInt("cm_AggressiveSpecials", 0) != 0;
    g_bReadingDefault = false;
    return aggressive;
}

int GetDefaultRelaxTime(int index)
{
    g_bReadingDefault = true;
    float seconds     = L4D2_GetScriptValueFloat(g_sRelaxTimeKeys[index], g_fBaseRelaxTime[index]);
    g_bReadingDefault = false;
    return RoundToNearest(seconds);
}

int GetDefaultRelaxFlow()
{
    g_bReadingDefault = true;
    float flow        = L4D2_GetScriptValueFloat(RELAX_FLOW_KEY, BASE_RELAX_FLOW);
    g_bReadingDefault = false;
    return RoundToNearest(flow);
}

bool HasCustomSettings()
{
    for (int i = 0; i < SI_COUNT; i++)
    {
        if (g_iLimits[i] != -1)
            return true;
    }
    return g_iRespawn != -1 || g_bAggressive || g_iCommonLimit != -1 || HasCustomRelaxTime() || g_iRelaxFlow != -1;
}

bool HasCustomRelaxTime()
{
    return g_iRelaxTime[RELAX_TIME_MIN] != -1;
}

public void L4D_OnFirstSurvivorLeftSafeArea_Post(int client)
{
    if (g_bAllowed)
        CreateTimer(0.5, Timer_PrintActivation, _, TIMER_FLAG_NO_MAPCHANGE);
}

void Timer_PrintActivation(Handle timer)
{
    PrintActivation(true);
}

Action Cmd_Hard(int client, int args)
{
    return HandleCommand(client, args, CMD_HARD);
}

Action Cmd_Limit(int client, int args)
{
    return HandleCommand(client, args, CMD_LIMIT);
}

Action Cmd_Respawn(int client, int args)
{
    return HandleCommand(client, args, CMD_RESPAWN);
}

Action Cmd_Aggressive(int client, int args)
{
    return HandleCommand(client, args, CMD_AGGRESSIVE);
}

Action Cmd_Common(int client, int args)
{
    return HandleCommand(client, args, CMD_COMMON);
}

Action Cmd_RelaxTime(int client, int args)
{
    return HandleCommand(client, args, CMD_RELAX_TIME);
}

Action Cmd_RelaxFlow(int client, int args)
{
    return HandleCommand(client, args, CMD_RELAX_FLOW);
}

Action HandleCommand(int client, int args, int type)
{
    if (!g_bAllowed)
        return Plugin_Handled;

    // 꺼져 있으면 !hard 말고는 상태만 알려준다
    if (g_iLevel == 0 && type != CMD_HARD)
    {
        PrintInfo();
        return Plugin_Handled;
    }

    // 인자가 없으면 조회. 조회는 관리자가 아니어도 된다
    if (args == 0)
    {
        if (type == CMD_HARD)
            PrintInfo();
        else if (type == CMD_LIMIT)
            PrintLimits();
        else
            PrintSetting(type, true);
        return Plugin_Handled;
    }

    if (!CheckCommandAccess(client, "sm_hard_set", ADMFLAG_ROOT) && !IsListedInAdminsTxt(client))
    {
        CReplyToCommand(client, "%t", "Admin Only");
        return Plugin_Handled;
    }

    if (type == CMD_HARD)
        OnHardCommand(client, args);
    else if (type == CMD_LIMIT)
        OnLimitCommand(client, args);
    else if (type == CMD_RESPAWN)
        OnRespawnCommand(client, args);
    else if (type == CMD_AGGRESSIVE)
        OnAggressiveCommand(client, args);
    else if (type == CMD_COMMON)
        OnCommonCommand(client, args);
    else if (type == CMD_RELAX_TIME)
        OnRelaxTimeCommand(client, args);
    else
        OnRelaxFlowCommand(client, args);
    return Plugin_Handled;
}

void OnHardCommand(int client, int args)
{
    char arg[16];
    int  level;
    GetCmdArg(1, arg, sizeof(arg));
    if (args != 1 || !ParseInt(arg, level) || !IsValidLevel(level))
    {
        CReplyToCommand(client, "%t", "Hard Usage", MIN_LEVEL, MAX_LEVEL);
        return;
    }

    g_iLevel = level;
    if (level == 0)
    {
        // 끌 때는 커스텀 설정도 전부 초기화
        ResetCustomSettings();
        CPrintToChatAll("%t", "Hard Off Reset");
    }
    else
    {
        PrintInfo();
    }
    SaveSettings(client);
}

void OnLimitCommand(int client, int args)
{
    char names[64], value[16];
    GetCmdArg(1, names, sizeof(names));
    GetCmdArg(2, value, sizeof(value));

    // limit이 -1이면 기본값으로 되돌린다
    int  mask, limit = -1;
    bool ok;
    if (args == 1 && StrEqual(names, "reset", false))
    {
        mask = (1 << SI_COUNT) - 1;
        ok   = true;
    }
    else if (args == 2)
    {
        mask = ParseNames(names);
        ok   = mask != 0 && ParseSetting(value, 0, MAX_LEVEL, limit);
    }

    if (!ok)
    {
        CReplyToCommand(client, "%t", "Limit Usage", MAX_LEVEL);
        return;
    }

    for (int i = 0; i < SI_COUNT; i++)
    {
        if (mask & (1 << i))
            g_iLimits[i] = limit;
    }
    PrintLimits();
    SaveSettings(client);
}

void OnRespawnCommand(int client, int args)
{
    char arg[16];
    int  seconds;
    GetCmdArg(1, arg, sizeof(arg));
    if (args != 1 || !ParseSetting(arg, 1, MAX_RESPAWN, seconds))
    {
        CReplyToCommand(client, "%t", "Respawn Usage", MAX_RESPAWN);
        return;
    }

    g_iRespawn = seconds;
    PrintSetting(CMD_RESPAWN, false);
    SaveSettings(client);
}

void OnAggressiveCommand(int client, int args)
{
    char arg[16];
    GetCmdArg(1, arg, sizeof(arg));

    bool enable = StrEqual(arg, "on", false) || StrEqual(arg, "1");
    if (args != 1 || (!enable && !StrEqual(arg, "off", false) && !StrEqual(arg, "0")))
    {
        CReplyToCommand(client, "%t", "Aggressive Usage");
        return;
    }

    g_bAggressive = enable;
    PrintSetting(CMD_AGGRESSIVE, false);
    SaveSettings(client);
}

void OnCommonCommand(int client, int args)
{
    char arg[16];
    int  limit;
    GetCmdArg(1, arg, sizeof(arg));
    if (args != 1 || !ParseSetting(arg, 0, MAX_COMMON, limit))
    {
        CReplyToCommand(client, "%t", "Common Usage", MAX_COMMON);
        return;
    }

    g_iCommonLimit = limit;
    PrintSetting(CMD_COMMON, false);
    SaveSettings(client);
}

void OnRelaxTimeCommand(int client, int args)
{
    char minArg[16], maxArg[16];
    GetCmdArg(1, minArg, sizeof(minArg));
    GetCmdArg(2, maxArg, sizeof(maxArg));

    int  minTime = -1, maxTime = -1;
    bool ok;
    if (args == 1)
        ok = StrEqual(minArg, "reset", false);
    else if (args == 2)
        ok = ParseInt(minArg, minTime) && ParseInt(maxArg, maxTime) && IsValidRelaxTime(minTime, maxTime);

    if (!ok)
    {
        CReplyToCommand(client, "%t", "Relax Time Usage", MAX_RELAX_TIME);
        return;
    }

    g_iRelaxTime[RELAX_TIME_MIN] = minTime;
    g_iRelaxTime[RELAX_TIME_MAX] = maxTime;
    PrintSetting(CMD_RELAX_TIME, false);
    SaveSettings(client);
}

void OnRelaxFlowCommand(int client, int args)
{
    char arg[16];
    int  flow;
    GetCmdArg(1, arg, sizeof(arg));
    if (args != 1 || !ParseSetting(arg, 1, MAX_RELAX_FLOW, flow))
    {
        CReplyToCommand(client, "%t", "Relax Flow Usage", MAX_RELAX_FLOW);
        return;
    }

    g_iRelaxFlow = flow;
    PrintSetting(CMD_RELAX_FLOW, false);
    SaveSettings(client);
}

// "a,b,c" -> 종류 비트마스크. 모르는 이름이 하나라도 있으면 0
int ParseNames(const char[] text)
{
    char parts[SI_COUNT][16];
    int  count = ExplodeString(text, ",", parts, sizeof(parts), sizeof(parts[]), true);
    int  mask;
    for (int i = 0; i < count; i++)
    {
        int index = -1;
        for (int j = 0; j < SI_COUNT; j++)
        {
            if (StrEqual(parts[i], g_sNames[j], false))
                index = j;
        }
        if (index == -1)
            return 0;

        mask |= 1 << index;
    }
    return mask;
}

void PrintInfo()
{
    if (g_iLevel == 0)
    {
        CPrintToChatAll("%t", "Hard Off");
        return;
    }

    PrintActivation(false);
    if (MaxClients < g_iLevel + SLOT_MARGIN)
        CPrintToChatAll("%t", "Player Slots Warning", MaxClients, g_iLevel + SLOT_MARGIN);
    PrintLimits();
    PrintSetting(CMD_RESPAWN, true, CMD_AGGRESSIVE);
    PrintSetting(CMD_COMMON, true);
    PrintSetting(CMD_RELAX_TIME, true, CMD_RELAX_FLOW);
}

// showCustom이면 바꾼 설정이 있는지도 알린다. 자세한 값은 !hard로 본다
void PrintActivation(bool showCustom)
{
    if (g_iLevel == 0)
        return;

    if (showCustom && HasCustomSettings())
        CPrintToChatAll("%t%t", "Activation", g_sGameMode, g_iLevel, "Custom");
    else
        CPrintToChatAll("%t", "Activation", g_sGameMode, g_iLevel);
}

// 바꾼 특좀만 이름을 적고, 나머지는 기본값 하나로 묶는다
void PrintLimits()
{
    char text[256];
    int  total, count;
    for (int i = 0; i < SI_COUNT; i++)
    {
        total += GetLimit(i);
        if (g_iLimits[i] == -1)
            continue;

        Format(text, sizeof(text), "%s%s%s {lightgreen}%d", text, count == 0 ? "" : "{default}, ", g_sNames[i], g_iLimits[i]);
        count++;
    }
    if (count == 0)
        CPrintToChatAll("%t", "SI Limits Default", GetBaseLimit());
    else if (count < SI_COUNT)
        CPrintToChatAll("%t %s%t", "SI Limits", text, "SI Limits Rest", GetBaseLimit());
    else
        CPrintToChatAll("%t %s", "SI Limits", text);

    if (total < g_iLevel)
        CPrintToChatAll("%t", "Slots Warning", total, g_iLevel);
}

// 설정의 현재 값을 알린다. showDefault면 바꾼 설정 뒤에 기본값을 덧붙이고, second가 있으면 한 줄에 함께 보여준다
void PrintSetting(int type, bool showDefault, int second = -1)
{
    // 두 문구를 받는 사람의 언어로 이어 붙여야 해서 한 명씩 보낸다
    char text[256], other[128];
    for (int i = 1; i <= MaxClients; i++)
    {
        if (!IsClientInGame(i) || IsFakeClient(i))
            continue;

        FormatSetting(i, type, showDefault, text, sizeof(text));
        if (second != -1)
        {
            FormatSetting(i, second, showDefault, other, sizeof(other));
            Format(text, sizeof(text), "%s{default} | %s", text, other);
        }
        CPrintToChat(i, "%s", text);
    }
}

void FormatSetting(int client, int type, bool showDefault, char[] text, int maxlen)
{
    if (type == CMD_RESPAWN)
    {
        if (g_iRespawn == -1)
        {
            FormatEx(text, maxlen, "%T", "Respawn Interval Default", client, GetBaseRespawn());
        }
        else
        {
            FormatEx(text, maxlen, "%T", "Respawn Interval", client, g_iRespawn);
            if (showDefault)
                Format(text, maxlen, "%s%T", text, "Seconds Default", client, GetBaseRespawn());
        }
    }
    else if (type == CMD_AGGRESSIVE)
    {
        bool enabled = GetDefaultAggressive();
        if (!g_bAggressive)
        {
            FormatEx(text, maxlen, "%T", enabled ? "Aggressive On Default" : "Aggressive Off Default", client);
        }
        else
        {
            FormatEx(text, maxlen, "%T", "Aggressive On", client);
            if (showDefault)
                Format(text, maxlen, "%s%T", text, enabled ? "On Default" : "Off Default", client);
        }
    }
    else if (type == CMD_COMMON)
    {
        if (g_iCommonLimit == -1)
        {
            FormatEx(text, maxlen, "%T", "Common Limit Default", client, GetDefaultCommon());
        }
        else
        {
            FormatEx(text, maxlen, "%T", "Common Limit", client, g_iCommonLimit);
            if (showDefault)
                Format(text, maxlen, "%s%T", text, "Limit Default", client, GetDefaultCommon());
        }
    }
    else if (type == CMD_RELAX_TIME)
    {
        int minTime = GetDefaultRelaxTime(RELAX_TIME_MIN);
        int maxTime = GetDefaultRelaxTime(RELAX_TIME_MAX);
        if (!HasCustomRelaxTime())
        {
            FormatEx(text, maxlen, "%T", "Relax Time Default", client, minTime, maxTime);
        }
        else
        {
            FormatEx(text, maxlen, "%T", "Relax Time", client, g_iRelaxTime[RELAX_TIME_MIN], g_iRelaxTime[RELAX_TIME_MAX]);
            if (showDefault)
                Format(text, maxlen, "%s%T", text, "Range Default", client, minTime, maxTime);
        }
    }
    else
    {
        if (g_iRelaxFlow == -1)
        {
            FormatEx(text, maxlen, "%T", "Relax Flow Default", client, GetDefaultRelaxFlow());
        }
        else
        {
            FormatEx(text, maxlen, "%T", "Relax Flow", client, g_iRelaxFlow);
            if (showDefault)
                Format(text, maxlen, "%s%T", text, "Limit Default", client, GetDefaultRelaxFlow());
        }
    }
}

bool IsListedInAdminsTxt(int client)
{
    char auth[32];
    if (client == 0 || !GetClientAuthId(client, AuthId_Steam2, auth, sizeof(auth)))
        return false;

    File file = OpenFile(ADMINS_FILE, "r");
    if (file == null)
        return false;

    char line[256];
    bool found;
    while (!found && file.ReadLine(line, sizeof(line)))
    {
        int comment = StrContains(line, "//");
        if (comment != -1)
            line[comment] = '\0';
        // UTF-8 BOM이 있으면 첫 줄 관리자가 인식되지 않으므로 떼어낸다
        ReplaceString(line, sizeof(line), "\xEF\xBB\xBF", "");
        TrimString(line);
        // GetClientAuthId는 STEAM_1 형식을 반환하므로 STEAM_0 표기를 맞춰줌
        ReplaceString(line, sizeof(line), "STEAM_0", "STEAM_1");
        found = line[0] != '\0' && StrEqual(line, auth);
    }
    delete file;
    return found;
}

bool IsValidLevel(int level)
{
    return level == 0 || (level >= MIN_LEVEL && level <= MAX_LEVEL);
}

// 맵 이벤트는 좀비 떼가 끊기지 않게 릴렉스를 짧게 줄여 두므로, 그 값이 설정보다 짧으면 덮어쓰지 않는다.
// 맵 스크립트에 값이 없으면 디렉터 값은 cvar 값과 같다.
bool IsShorterMapRelax(float current, ConVar convar, int custom)
{
    return current != convar.FloatValue && current < float(custom);
}

bool IsValidRelaxTime(int minTime, int maxTime)
{
    return minTime >= 1 && minTime <= maxTime && maxTime <= MAX_RELAX_TIME;
}

// "reset"이면 -1, 아니면 min ~ max 범위의 정수만 받는다
bool ParseSetting(const char[] text, int min, int max, int &value)
{
    if (StrEqual(text, "reset", false))
    {
        value = -1;
        return true;
    }
    return ParseInt(text, value) && value >= min && value <= max;
}

bool ParseInt(const char[] text, int &value)
{
    return text[0] != '\0' && StringToIntEx(text, value) == strlen(text);
}
