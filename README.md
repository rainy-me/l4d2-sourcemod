# L4D2 SourceMod

Rainy의 Left 4 Dead 2 SourceMod 구성 모음입니다.

## 컴파일된 플러그인 모음

아래 링크에서 **최신** 컴파일 결과물(.smx 포함 전체 `plugins` 폴더)을 zip으로 받을 수 있습니다.  
코드가 수정되면 컴파일 결과물도 자동으로 업데이트됩니다.

- 다운로드: [`rainy_plugins_sm1.12.zip`](https://github.com/rainy-me/l4d2-sourcemod/releases/download/latest/rainy_plugins_sm1.12.zip)
- 설치 방법: [YouTube](https://youtu.be/vSR5Lb6wTy8)

## 개인 소장 플러그인 제작 (유료)

제가 제작하는 모든 플러그인은 공개를 원칙으로 합니다.  
공개하지 않고 개인적으로만 사용하실 플러그인은 유료로 제작해 드립니다.  
원하는 기능을 정리해서 [스팀 채팅](https://steamcommunity.com/id/rainy-me/)으로 문의해 주시면 제작 가능 여부와 비용을 안내해 드리겠습니다.

## 저장소 구조

- `base`: SourceMod, Metamod (Windows/Linux)
- `plugins`: SourceMod 플러그인
  - `rainy`: 자작 플러그인
  - `public`: 공개 플러그인
  - `libs`: 라이브러리
  - `archive`: 사용하지 않는 자작 플러그인 (설치·all-in-one 제외)
- `plugins_metamod`: Metamod 플러그인

## 요구 사항

1. SourceMod 1.12  
   <https://www.sourcemod.net/downloads.php?branch=stable>

2. Metamod  
   <https://www.sourcemm.net/downloads.php?branch=stable>

## 플러그인 목록

### A. 자작 플러그인

1. [l4d2_ai_stagger_claw_fix](/plugins/rainy/l4d2_ai_stagger_claw_fix/)  
   AI 특수좀비가 스태거 중이거나 공중에 떠 있는 동안 긁기 공격을 하지 못하도록 방지합니다.

2. [l4d2_bone_follower_lag_fix](/plugins/rainy/l4d2_bone_follower_lag_fix/)  
   감염자/생존자 모델의 phys_bone_follower를 제거하여 랙을 줄입니다.

3. [l4d2_campaign_progress_notifier](/plugins/rainy/l4d2_campaign_progress_notifier/)  
   캠페인 진행 상황을 알립니다.

4. [l4d2_charger_carry_ff_fix](/plugins/rainy/l4d2_charger_carry_ff_fix/)  
   차저에게 끌려가는 생존자에 대한 팀킬을 방지합니다.

5. [l4d2_consistent_checkpoint_heal](/plugins/rainy/l4d2_consistent_checkpoint_heal/)  
   맵 전환 시 생존자의 체력을 50까지 회복시키고, 무력화 효과를 제거합니다.

6. [l4d2_despawn_stuck_infected](/plugins/rainy/l4d2_despawn_stuck_infected/)  
   끼인 좀비를 제거합니다.

7. [l4d2_fast_map_transition](/plugins/rainy/l4d2_fast_map_transition/)  
   다음 챕터로 넘어가는 데 걸리는 시간을 줄여줍니다.

8. [l4d2_getup_damage_fix](/plugins/rainy/l4d2_getup_damage_fix/)  
   일어나는 애니메이션이 진행되는 동안의 무적 시간 불일치 문제를 고칩니다.

9. [l4d2_hang_fall_death_defib_fix](/plugins/rainy/l4d2_hang_fall_death_defib_fix/)  
   매달리는 중에 떨어져 사망한 생존자의 소생 불가 버그를 고칩니다.

10. [l4d2_hard_x_system](/plugins/rainy/l4d2_hard_x_system/)  
    하드 모드를 적용합니다.

11. [l4d2_hide_idle_message](/plugins/rainy/l4d2_hide_idle_message/)  
    유휴 상태 메시지를 채팅창에 표시하지 않도록 합니다.

12. [l4d2_hunter_audio_feedback](/plugins/rainy/l4d2_hunter_audio_feedback/)  
    헌터가 도약할 때 항상 소리를 내도록 합니다.

13. [l4d2_hunter_pounce_fix](/plugins/rainy/l4d2_hunter_pounce_fix/)  
    헌터가 생존자를 덮치는 동안 헌터의 위치와 속도를 생존자에 맞춰 어긋나 보이지 않게 합니다.

14. [l4d2_idle_command_fix](/plugins/rainy/l4d2_idle_command_fix/)  
    유휴 명령 미인식 문제를 고치고, 빈 슬롯이 없으면 유휴를 차단합니다.

15. [l4d2_idle_reload_on_all_weapons](/plugins/rainy/l4d2_idle_reload_on_all_weapons/)  
    모든 무기에서 유휴 장전이 가능하도록 합니다.

16. [l4d2_idle_state_fix](/plugins/rainy/l4d2_idle_state_fix/)  
    유휴 복귀 시 시야, 손전등, 아드레날린, 들고 있는 무기를 유휴 전 상태로 되돌립니다.

17. [l4d2_item_thrower](/plugins/rainy/l4d2_item_thrower/)  
    들고 있는 무기/아이템을 앞으로 던집니다.

18. [l4d2_jockey_shove_cap_block](/plugins/rainy/l4d2_jockey_shove_cap_block/)  
    생존자에게 밀쳐진 자키가 일정 시간 동안 생존자를 잡지 못하도록 합니다.

19. [l4d2_low_ammo_notifier](/plugins/rainy/l4d2_low_ammo_notifier/)  
    예비 탄약이 부족해지면 감염자를 제외한 플레이어에게 소리와 채팅으로 알립니다.

20. [l4d2_motd_title](/plugins/rainy/l4d2_motd_title/)  
    MOTD 제목을 변경할 수 있도록 합니다.

21. [l4d2_no_ci_melee_kill_collision](/plugins/rainy/l4d2_no_ci_melee_kill_collision/)  
    근접무기로 죽인 일반좀비와의 충돌을 제거합니다.

22. [l4d2_no_close_ff](/plugins/rainy/l4d2_no_close_ff/)  
    팀원이 너무 가까이 있을 때 팀킬을 차단합니다.

23. [l4d2_no_deathfall_cam](/plugins/rainy/l4d2_no_deathfall_cam/)  
    추락 시 카메라 시점 전환을 차단합니다.

24. [l4d2_no_melee_ff](/plugins/rainy/l4d2_no_melee_ff/)  
    근접무기 팀킬을 차단합니다.

25. [l4d2_no_saferoom_ff](/plugins/rainy/l4d2_no_saferoom_ff/)  
    은신처 안에 있는 생존자에 대한 팀킬을 차단합니다.

26. [l4d2_no_si_fall_stagger_cancel](/plugins/rainy/l4d2_no_si_fall_stagger_cancel/)  
    특수좀비가 낙하로 스태거를 취소하지 못하도록 착지 시 다시 스태거를 겁니다.

27. [l4d2_no_survivor_bots](/plugins/rainy/l4d2_no_survivor_bots/)  
    생존자 봇을 처치하고 중도 참가자를 부활시킵니다.

28. [l4d2_npc_lagcomp_fix](/plugins/rainy/l4d2_npc_lagcomp_fix/)  
    일반좀비와 윗치의 랙 보상에 cl_interp_npcs를 반영하여 화면에 보이는 위치와 피격 위치를 맞춥니다.

29. [l4d2_observer](/plugins/rainy/l4d2_observer/)  
    !ob 명령으로 캐릭터를 봇에게 넘기고 완전한 관전자가 될 수 있도록 합니다.

30. [l4d2_player_connect_notifier](/plugins/rainy/l4d2_player_connect_notifier/)  
    플레이어가 서버에 접속하면 채팅창에 알립니다.

31. [l4d2_priority_sounds](/plugins/rainy/l4d2_priority_sounds/)  
    우선순위가 높은 소리가 다른 소리에 끊기지 않게 합니다.

32. [l4d2_quick_healing](/plugins/rainy/l4d2_quick_healing/)  
    시작 은신처 내에서 1회 한정 킷을 즉시 사용할 수 있습니다.

33. [l4d2_ragdoll_remover](/plugins/rainy/l4d2_ragdoll_remover/)  
    일반좀비/특수좀비의 ragdoll을 즉시 제거합니다.

34. [l4d2_reserve_ammo_multiplier](/plugins/rainy/l4d2_reserve_ammo_multiplier/)  
    예비 탄약 소지량을 배율로 조정합니다.

35. [l4d2_round_restart_delay](/plugins/rainy/l4d2_round_restart_delay/)  
    라운드 재시작 지연 시간을 조정합니다.

36. [l4d2_silent_si_fix](/plugins/rainy/l4d2_silent_si_fix/)  
    특수좀비의 무음 문제를 고칩니다. l4d2_priority_sounds와 함께 쓰는 것을 권장합니다.

37. [l4d2_skip_outtro](/plugins/rainy/l4d2_skip_outtro/)  
    맵 클리어 시 아웃트로를 빠르게 건너뜁니다.

38. [l4d2_smoker_instant_grab_fix](/plugins/rainy/l4d2_smoker_instant_grab_fix/)  
    특정 물체 위에 서 있을 때 스모커에게 잡히면 즉시 조작이 불가능한 버그를 고칩니다.

39. [l4d2_spit_fizzle](/plugins/rainy/l4d2_spit_fizzle/)  
    스피터가 죽거나 스태거에 걸리면 스핏 투사체가 사라집니다.

40. [l4d2_static_shotgun_spread](/plugins/rainy/l4d2_static_shotgun_spread/)  
    샷건 펠릿을 바닐라 위력에 맞춘 고정 링 패턴으로 발사합니다.

41. [l4d2_suicide](/plugins/rainy/l4d2_suicide/)  
    어드민 권한 없이 !kill 또는 /kill 명령을 사용할 수 있도록 합니다.

42. [l4d2_tank_props_glow](/plugins/rainy/l4d2_tank_props_glow/)  
    탱크가 날릴 수 있는 물체에 글로우 효과를 줍니다.

43. [l4d2_tank_witch_spawn_notifier](/plugins/rainy/l4d2_tank_witch_spawn_notifier/)  
    탱크 및 윗치의 스폰을 알립니다.

44. [l4d2_tickrate_door_fix](/plugins/rainy/l4d2_tickrate_door_fix/)  
    틱레이트 변경에 따른 문 속도 문제를 고칩니다.

45. [l4d2_tickrate_fall_damage_fix](/plugins/rainy/l4d2_tickrate_fall_damage_fix/)  
    틱레이트가 높을 때 늘어나는 낙하 데미지를 30틱 기준으로 고칩니다.

46. [l4d2_unstuck](/plugins/rainy/l4d2_unstuck/)  
    끼인 플레이어가 스스로 탈출할 수 있는 명령을 제공합니다.

47. [l4d2_witch_update_rate](/plugins/rainy/l4d2_witch_update_rate/)  
    nb_update_frequency와 관계없이 윗치의 NextBot 업데이트 빈도를 별도로 설정합니다.

48. [l4d2_worker_bile_fix](/plugins/rainy/l4d2_worker_bile_fix/)  
    공사장 인부 좀비가 담즙 폭탄에 반응하도록 고칩니다.

### B. 미사용 자작 플러그인

1. [l4d2_block_idle_reload](/plugins/archive/l4d2_block_idle_reload/)  
   유휴 장전을 차단합니다.

2. [l4d2_block_thirdperson](/plugins/archive/l4d2_block_thirdperson/)  
   3인칭 모드를 차단합니다.

3. [l4d2_common_anim_tick](/plugins/archive/l4d2_common_anim_tick/)  
   일반좀비의 애니메이션을 매 틱 진행시켜 서버 히트박스의 자세가 NextBot 업데이트 주기만큼 늦는 문제를 고칩니다.

4. [l4d2_dingshot](/plugins/archive/l4d2_dingshot/)  
   헤드샷 시 띵 소리를 출력합니다.

5. [l4d2_grenade_sky_return](/plugins/archive/l4d2_grenade_sky_return/)  
   유탄이 하늘에 닿아 사라지지 않고, 하늘이 끝없이 열려 있는 것처럼 다시 떨어지게 합니다.

6. [l4d2_kick_dead_si](/plugins/archive/l4d2_kick_dead_si/)  
   죽은 특수좀비 봇을 즉시 추방하여 리스폰이 지연되지 않게 합니다.

7. [l4d2_no_ledge_hang](/plugins/archive/l4d2_no_ledge_hang/)  
   생존자가 난간에 매달리는 기능을 제거합니다.

8. [l4d2_one_punch_shove](/plugins/archive/l4d2_one_punch_shove/)  
   일반좀비, 특수좀비를 밀치기 한 번으로 죽일 수 있습니다.

9. [l4d2_print_entity_info](/plugins/archive/l4d2_print_entity_info/)  
   크로스헤어가 가리키는 엔티티의 상세 정보를 출력합니다.

### C. 공개 플러그인

이름 뒤 괄호는 원본에서 커스텀한 내용을 표시합니다. 괄호가 없으면 원본 그대로 사용합니다.

1. charging_takedamage_patch  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/charging_takedamage_patch>

2. drop_secondary (forward 추가)  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/drop_secondary>

3. l4d_ai_hunter_skeet_dmg_fix  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d_ai_hunter_skeet_dmg_fix>

4. l4d_cutscene_nodamage  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d_cutscene_nodamage>

5. l4d_shotgun_sound_fix (l4d2_thirdperson_state 사용)  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d_shotgun_sound_fix>

6. l4d_witch_retreat_panic_fix  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d_witch_retreat_panic_fix>

7. l4d2_chainsaw_fix  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d2_chainsaw_fix>

8. l4d2_item_hint  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d2_item_hint>

9. l4d2_skill_detect  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d2_skill_detect>

10. l4dffannounce (알림 문구 수정)  
    <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4dffannounce>

11. LMC_Black_and_White_Notifier (알림 문구 수정)  
    <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/LMC_Black_and_White_Notifier>

12. physics_object_pushfix  
    <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/physics_object_pushfix>

13. trigger_horde_notify (알림 문구 수정)  
    <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/trigger_horde_notify>

14. l4d_death_item_glow (보조무기 glow 추가, 버그 수정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_death_item_glow>

15. l4d_fix_common_shove (기본값 31 설정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_fix_common_shove>

16. l4d_fix_stagger_dir  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_fix_stagger_dir>

17. l4d_lagcomp_skeet (버그 수정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_lagcomp_skeet>

18. l4d_rock_invuln_duration (기본값 0 설정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_rock_invuln_duration>

19. l4d_tank_damage_announce (cfg 자동 생성 추가, 버그 수정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_tank_damage_announce>

20. l4d2_fix_jockey_hitbox (버그 수정)  
    <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d2_fix_jockey_hitbox>

21. l4d_skip_intro (버그 수정)  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d_skip_intro.sp>

22. l4d_witch_damage_announce (버그 수정)  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d_witch_damage_announce.sp>

23. l4d2_charge_target_fix (버그 수정)  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d2_charge_target_fix.sp>

24. l4d2_ellis_hunter_bandaid_fix  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d2_ellis_hunter_bandaid_fix.sp>

25. l4d2_fix_deathspit  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d2_fix_deathspit.sp>

26. l4d2_lagcomp_manager  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d2_lagcomp_manager.sp>

27. l4d2_sg552_zoom_fix  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/l4d2_sg552_zoom_fix.sp>

28. survivor_mvp (convar 기본값 수정, 버그 수정)  
    <https://github.com/SirPlease/L4D2-Competitive-Rework/blob/master/addons/sourcemod/scripting/survivor_mvp.sp>

29. l4d2_kill_sound (버그 수정)  
    <https://github.com/Hatsune-Imagine/l4d2-plugins/tree/main/l4d2_kill_sound>

30. l4d2_a2s_fix (버그 수정)  
    <https://github.com/lakwsh/l4d2_vomit_fix/blob/master/l4d2_a2s_fix.sp>

31. l4d2_parseline_fix  
    <https://github.com/xiaolinRM/L4D2Plugins/tree/main/l4d2_parseline_fix>

32. l4d2_posesync (로직 수정)  
    <https://github.com/Thumos96/L4D2-Pose-Parameter-Lag-Compensation-Fix>

33. Explosion Announcer (버그 수정)  
    <https://forums.alliedmods.net/showthread.php?t=328006>

34. Gear Transfer (버그 수정)  
    <https://forums.alliedmods.net/showthread.php?t=137616>

35. l4d_path_to_goal (버그 수정)  
    <https://forums.alliedmods.net/showthread.php?t=352685>

36. l4d2_pistol_reload_empty_fix  
    <https://forums.alliedmods.net/showthread.php?t=320496>

37. noteam_nudging (앉은 봇도 밀리지 않게 수정)  
    <https://forums.alliedmods.net/showthread.php?p=2758622>

38. Shove Direction Fix  
    <https://forums.alliedmods.net/showthread.php?p=2675039>

39. Throwable Announcer (버그 수정)  
    <https://forums.alliedmods.net/showthread.php?p=2719564>

40. Upgrade Ammo Pack Deploy Announce (버그 수정)  
    <https://forums.alliedmods.net/showthread.php?p=2797826>

41. weapon_give_no_auto_switch  
    <https://forums.alliedmods.net/showthread.php?t=341173>

### D. 라이브러리

`[Extension]`은 SourceMod 확장, `[Metamod]`는 Metamod 플러그인입니다.

1. Actions `[Extension]`  
   <https://github.com/Vinillia/actions.ext>

2. [hxlib](/plugins/libs/hxlib/)  
   다른 플러그인에서 사용하는 네이티브, 포워드, 스톡을 제공합니다.

3. [l4d2_thirdperson_state](/plugins/libs/l4d2_thirdperson_state/)  
   클라이언트의 3인칭 상태를 감지해 다른 플러그인에 알립니다.

4. l4d_heartbeat  
   <https://github.com/fbef0102/L4D1_2-Plugins/tree/master/l4d_heartbeat>

5. l4d_pellet_spread_customizer  
   <https://github.com/Target5150/MoYu_Server_Stupid_Plugins/tree/master/The%20Last%20Stand/l4d_pellet_spread_customizer>

6. l4dtoolz `[Metamod]`  
   <https://github.com/lakwsh/l4dtoolz/releases>

7. left4dhooks  
   <https://forums.alliedmods.net/showthread.php?t=321696>

8. Multi Colors  
   <https://github.com/Bara/Multi-Colors>

9. SourceScramble `[Extension]`  
   <https://github.com/nosoop/SMExt-SourceScramble/releases>

10. Use Priority Patch  
    <https://forums.alliedmods.net/showthread.php?t=327511>

## Rainy의 저장소

- [l4d2-server](https://github.com/rainy-me/l4d2-server): Left 4 Dead 2 데디케이티드 서버 구성 모음
- [l4d2-settings](https://github.com/rainy-me/l4d2-settings): Left 4 Dead 2 설정 모음
- [l4d2-sourcemod](https://github.com/rainy-me/l4d2-sourcemod): Left 4 Dead 2 SourceMod 구성 모음
