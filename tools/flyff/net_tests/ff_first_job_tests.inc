// ---------- call-path spec 09: the first jobs' L15-30 skills ----------

// a job skill's index in ff_job_skills by its propSkill symbol, -1 when the tree lacks it
hz_internal i32 fj_index(CString symbol) {
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
    if (cstr_equal((CString)ff_job_skills[i].symbol, symbol)) return i;
  return -1;
}

// main thread: client k's avatar as a job at a level with STR, STA, DEX and INT, the right hand holding a weapon, no
// buffs, its pools full and its skills unlearned
hz_internal void fj_set(FtSim *s, u32 k, i32 job, i32 level, const i32 stat[4], CString weapon) {
  EcsEntity e = ft_avatar(s, k);
  FfCharacter *c = ecs_component_get_mut(s->sw, e, FfCharacter);
  FfProgress *g = ecs_component_get_mut(s->sw, e, FfProgress);
  FfGear *gear = ecs_component_get_mut(s->sw, e, FfGear);
  FfBuffs *bs = ecs_component_get_mut(s->sw, e, FfBuffs);
  c->job = job, c->level = level;
  g->str = stat[0], g->sta = stat[1], g->dex = stat[2], g->intl = stat[3];
  for (u32 i = 0; i < FF_TOWN_SKILLS; ++i) g->skill[i] = 0;
  const FfItemProp *p = ff_item_prop(ff_item_id(weapon));
  gear->item[FF_PARTS_RWEAPON] = p->id, gear->count[FF_PARTS_RWEAPON] = 1;
  gear->hitpoint[FF_PARTS_RWEAPON] = (i32)p->endurance;
  *bs = (FfBuffs){0};
  ff_town_pools(c, g, gear, bs);
}

hz_internal void fj_learn(FtSim *s, u32 k, CString symbol, i32 level) {
  ecs_component_get_mut(s->sw, ft_avatar(s, k), FfProgress)->skill[fj_index(symbol)] = (u8)level;
}

// what a cast changed on the tick it landed: the caster's MP and the target's HP, each after less before, and the
// target's HP before
typedef struct {
  b32 landed;
  i32 mp, hp, hp_before;
} FjLanded;

// every lane: client k casts a skill on the avatar of client to (to == k: itself); the server runs until the cast
// lands or ticks pass, the landing tick's changes recorded, then runs on to the ticks
hz_internal void fj_cast(FtSim *s, u32 k, CString symbol, u32 to, u32 ticks, FjLanded *out) {
  local_shared u32 b;
  local_shared b32 casting;
  if (is_main_thread()) {
    b = to == k ? 0 : ecs_component_get(s->sw, ft_avatar(s, to), FfAvatar)->slot + 1;
    *out = (FjLanded){0};
  }
  lane_sync();
  if (is_main_thread()) ff_town_ask(&s->c[k].asks, FF_REQ_SKILL_CAST, (u32)fj_index(symbol) + 1, b, 0, 0);
  lane_sync();
  for (u32 i = 0; i < ticks; ++i) {
    local_shared i32 mp, hp;
    if (is_main_thread()) {
      casting = FT_SERVER(s, k, FfSkillCasting)->skill != 0;
      mp = FT_SERVER(s, k, FfProgress)->mp, hp = FT_SERVER(s, to, FfCharacter)->hp;
    }
    lane_sync();
    ft_run(s, 1);
    if (is_main_thread() && casting && !FT_SERVER(s, k, FfSkillCasting)->skill)
      *out = (FjLanded){true, FT_SERVER(s, k, FfProgress)->mp - mp, FT_SERVER(s, to, FfCharacter)->hp - hp, hp};
    lane_sync();
  }
}

// a held buff's ticks in all, 0 when the skill is not held
hz_internal u32 fj_buff_total(const FfBuffs *bs, CString symbol) {
  for (u32 i = 0; i < bs->count; ++i)
    if (bs->skill[i] == ff_job_skills[fj_index(symbol)].id) return bs->total[i];
  return 0;
}

static const i32 fj_oracle_stats[4] = {22, 55, 16, 60}; // the post15 oracle's L30 Assist and Mercenary

// learning (OnDoUseSkillPoint, DPSrvr.cpp:3263-3324, with CheckSkill's job, level and prerequisite gate): a Mercenary
// at L15 raises Slash and pays its points per rank; Keenwheel at L15 (dwReqDisLV 18), an Assist skill and a rank past
// ExpertMax are each TID_RESKILLPOINT_ERROR with nothing spent; at L18 Slash 4 and Keenwheel 1 in one request pass
// because the prerequisite is read from the request itself
void test_ff_town_first_job_learning(void) {
  local_shared FtSim *s;
  local_shared i32 slash, keen, heal;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9101u, 9101u);
    slash = fj_index("SI_MER_ONE_SPLMASH"), keen = fj_index("SI_MER_ONE_KEENWHEEL");
    heal = fj_index("SI_ASS_HEAL_HEALING");
    test_check_true(slash > 2 && keen > slash && heal > 2);
    test_check_true(ff_job_skills[slash].job == FF_JOB_MERCENARY && ff_job_skills[heal].job == FF_JOB_ASSIST);
    test_check_true(ff_job_skills[slash].req_level == 15 && ff_job_skills[keen].req_level == 18);
    test_check_true(ff_job_skills[keen].re_skill1 == slash && ff_job_skills[keen].re_level1 == 4);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_MERCENARY, 15, fj_oracle_stats, "II_WEA_SWO_LONG");
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill_points = 100;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILLS, ff_skill_half(slash, 1), 0, 0, 0);
  local_shared i32 paid;
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    paid = ff_job_skills[slash].points;
    test_check_true(g->skill[slash] == 1 && g->skill_points == 100 - paid && paid > 0);
  }
  lane_sync();
  const u32 refused[3] = {ff_skill_half(keen, 1), ff_skill_half(heal, 1),
                          ff_skill_half(slash, ff_job_skills[slash].expert_max + 1)};
  for (u32 n = 0; n < 3; ++n) {
    ft_ask(s, 0, FF_REQ_SKILLS, refused[n], 0, 0, 0);
    if (is_main_thread()) {
      const FfProgress *g = FT_SERVER(s, 0, FfProgress);
      test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RESKILLPOINT);
      test_check_true(g->skill[slash] == 1 && !g->skill[keen] && !g->skill[heal] && g->skill_points == 100 - paid);
    }
    lane_sync();
  }
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 18;
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILLS, ff_skill_half(slash, 4) | ff_skill_half(keen, 1) << 16, 0, 0, 0);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(g->skill[slash] == 4 && g->skill[keen] == 1);
    test_check_true(g->skill_points == 100 - 4 * paid - ff_job_skills[keen].points);
    ft_destroy(s);
  }
  lane_sync();
}

// the hand (MoverSkill.cpp:470-619): Heal asks IK3_CHEERSTICK and Burst Crack IK3_KNUCKLEHAMMER of the active hand;
// an Assist holding the Long Sword is refused both with TID_GAME_WRONGITEM before any MP or FP goes or a cast starts
void test_ff_town_first_job_weapon(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  ft_skill_open(&s, &mob, &serial, 9111u);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_SWO_LONG");
    fj_learn(s, 0, "SI_ASS_HEAL_HEALING", 4);
    fj_learn(s, 0, "SI_ASS_KNU_TAMPINGHOLE", 4);
    fj_learn(s, 0, "SI_ASS_CHEER_STONEHAND", 4);
    fj_learn(s, 0, "SI_ASS_KNU_BURSTCRACK", 4);
    test_check_true(ff_job_skills[fj_index("SI_ASS_HEAL_HEALING")].link_kind == FF_IK3_CHEERSTICK);
    test_check_true(ff_job_skills[fj_index("SI_ASS_KNU_BURSTCRACK")].link_kind == FF_IK3_KNUCKLEHAMMER);
  }
  lane_sync();
  local_shared i32 mp, fp;
  local_shared FjLanded landed;
  if (is_main_thread()) mp = FT_SERVER(s, 0, FfProgress)->mp, fp = FT_SERVER(s, 0, FfProgress)->fp;
  lane_sync();
  fj_cast(s, 0, "SI_ASS_HEAL_HEALING", 0, 60, &landed);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_WRONGITEM);
    test_check_true(FT_SERVER(s, 0, FfProgress)->mp >= mp && !landed.landed && !FT_SERVER(s, 0, FfSkillCasting)->skill);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_ATTACK, mob, serial, (u32)fj_index("SI_ASS_KNU_BURSTCRACK") + 1, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_WRONGITEM);
    test_check_true(FT_SERVER(s, 0, FfProgress)->fp == fp && !(FT_SERVER(s, 0, FfStride)->flags & FF_STRIDE_SWING));
    test_check_true(ft_mob_get(s->sw, mob)->hp == ft_mob_get(s->sw, mob)->max_hp);
    ft_destroy(s);
  }
  lane_sync();
}

// Heal 4 (propSkillAdd: 19 MP, DST_HP 160; propSkill: RT_HEAL on INT, value 30) at INT 60 lands nAdjParamVal plus
// (DWORD)(30 / 10 * 60 + 4 * 60 / 50) = 160 + 184 HP on itself, then on another player in reach, its 19 MP spent as
// it lands (OnMagicSkill, MoverActEvent.cpp:366-401, 566-578); the post15 oracle's Heal 4 costs 19 MP
void test_ff_town_first_job_heal(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9121u, 9121u);
    ft_client_open(s, 1, 9122u, 9122u);
  }
  lane_sync();
  ft_run(s, 60);
  local_shared i32 amount;
  local_shared FjLanded landed;
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
    fj_learn(s, 0, "SI_ASS_HEAL_HEALING", 4);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.intelligence + f.adj_int == 60);
    amount = 160 + (i32)(u32)(30 / 10.0f * 60 + 4 * (60 / 50.0f));
    test_check_true(amount == 344);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 100;
    // client 1 a metre away, hurt
    FfBody *b = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBody);
    b->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){1.0f, 0.0f, 0.0f});
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->hp = 10;
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_HEAL_HEALING", 0, 240, &landed);
  if (is_main_thread()) test_check_true(landed.landed && landed.hp == amount && landed.mp == -19);
  lane_sync();
  fj_cast(s, 0, "SI_ASS_HEAL_HEALING", 1, 240, &landed);
  if (is_main_thread()) {
    // the level-1 Vagrant's HP stops at its maximum
    i32 max = FT_SERVER(s, 1, FfCharacter)->max_hp;
    test_check_true(max < 10 + amount);
    test_check_true(landed.landed && landed.hp_before + landed.hp == max && landed.mp == -19);
    ft_destroy(s);
  }
  lane_sync();
}

// the cheers at rank 4, INT 60: AddBuff for dwSkillTime plus SubReferTime's (DWORD)(value / 10 * INT + 4 * INT / 50)
// (Ctrl.cpp:1149-1187; MoverActEvent.cpp:166-190), which the post15 oracle measured as Beef Up 360004 ms (STR 22 to
// 26) and Haste 330004 ms; Quick Step cast under Mental Sign (INT 64) holds 728005 ms. A rank-4 Beef Up on a target
// holding rank 5 is TID_GAME_DONOTUSEBUFF with no MP spent (MoverSkill.cpp:571-596)
void test_ff_town_first_job_buffs(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9131u, 9131u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
    static const char *const cheers[] = {"SI_ASS_HEAL_HEALING", "SI_ASS_CHEER_HEAPUP", "SI_ASS_CHEER_BEEFUP",
                                         "SI_ASS_CHEER_HASTE", "SI_ASS_CHEER_MENTALSIGN", "SI_ASS_CHEER_QUICKSTEP"};
    for (u32 i = 0; i < ARRAY_SIZE(cheers); ++i) fj_learn(s, 0, (CString)cheers[i], 4);
  }
  lane_sync();
  local_shared FjLanded landed;
  fj_cast(s, 0, "SI_ASS_CHEER_BEEFUP", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.mp == -30);
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_BEEFUP") == 360004u * 60u / 1000u);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.strength + f.adj_str == 26);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_HASTE", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.mp == -49);
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_HASTE") == 330004u * 60u / 1000u);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_MENTALSIGN", 0, 240, &landed);
  if (is_main_thread()) {
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.intelligence + f.adj_int == 64);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_QUICKSTEP", 0, 240, &landed);
  local_shared i32 mp;
  if (is_main_thread()) {
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_QUICKSTEP") == 728005u * 60u / 1000u);
    FfBuffs *bs = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBuffs);
    *bs = (FfBuffs){0};
    test_check_true(ff_town_buff_add(bs, ff_job_skills[fj_index("SI_ASS_CHEER_BEEFUP")].id, 5, 600, ft_tick(s)));
    mp = FT_SERVER(s, 0, FfProgress)->mp;
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_BEEFUP", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_DONOTUSEBUFF);
    test_check_true(!landed.landed && FT_SERVER(s, 0, FfProgress)->mp >= mp && FT_SERVER(s, 0, FfBuffs)->level[0] == 5);
    ft_destroy(s);
  }
  lane_sync();
}

// Slash 4 with the Long Sword at L30, STR 22 (the post15 oracle's Mercenary): 23 FP as its clip starts, then one
// OnMeleeSkill per hit marker of MTI_MER_ONE_SPLMASH, each a GetMeleeSkillPower roll in its band (MoverActEvent.cpp:
// 139-156; MoverAttack.cpp:1459-1539); the oracle measured two, 109 and 101, on its mob
void test_ff_town_first_job_slash(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared FtSkillRun run;
  local_shared i32 slash;
  ft_skill_open(&s, &mob, &serial, 9141u);
  if (is_main_thread()) {
    slash = fj_index("SI_MER_ONE_SPLMASH");
    fj_set(s, 0, FF_JOB_MERCENARY, 30, fj_oracle_stats, "II_WEA_SWO_LONG");
    fj_learn(s, 0, "SI_MER_ONE_SPLMASH", 4);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 311;
    ft_skill_durable(s, mob);
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, (u32)slash + 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.skill[0] == slash + 1 && run.rank[0] == 4 && run.fp[0] == 311 - 23);
    const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, "MTI_MER_ONE_SPLMASH");
    test_check_true(clip && run.strikes == clip->mark_count && run.strikes == 2);
    FfFighter f = ft_server_fighter(s, 0);
    i32 lo, hi;
    ft_skill_band(&f, (u32)slash + 1, 4, &ff_mob_specs[ft_mob_get(s->sw, mob)->spec], &lo, &hi);
    for (u32 i = 0; i < run.strikes; ++i)
      test_check_true((run.flags[i] & FF_AF_MISS) || (run.damage[i] >= lo && run.damage[i] <= hi));
    ft_destroy(s);
  }
  lane_sync();
}

// Burst Crack 4 with the Overam knuckle: 23 FP (the post15 oracle's first debit), and as SRO_REGION ApplySkillAround
// from its target, which also takes it: a second mob within the row's 4 m of the target is struck by the same marker
// (Ctrl.cpp:420-560, 1491-1505)
void test_ff_town_first_job_burst_crack(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, other;
  local_shared FtSkillRun run;
  local_shared u32 seen;
  ft_skill_open(&s, &mob, &serial, 9151u);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_KNU_OVERAM");
    fj_learn(s, 0, "SI_ASS_KNU_TAMPINGHOLE", 4);
    fj_learn(s, 0, "SI_ASS_CHEER_STONEHAND", 4);
    fj_learn(s, 0, "SI_ASS_KNU_BURSTCRACK", 4);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 267;
    ft_skill_durable(s, mob);
    const FfTownMobs *ms = ecs_resource_get(s->sw, FfTownMobs);
    other = mob;
    for (u32 j = 0; j < ms->population && other == mob; ++j) {
      const FfMob *m = ft_mob_get(s->sw, j);
      if (j != mob && m && m->state == FF_TOWN_MOB_ALIVE) other = j;
    }
    test_check_true(other != mob);
    ft_skill_durable(s, other);
    FfMob *o = ecs_component_get_mut(s->sw, ms->entity[other], FfMob);
    o->pos = v3_add(ft_mob_get(s->sw, mob)->pos, (v3){0.0f, 0.0f, 1.5f});
    seen = o->strike_seq;
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, (u32)fj_index("SI_ASS_KNU_BURSTCRACK") + 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.rank[0] == 4 && run.fp[0] == 267 - 23 && run.strikes >= 1);
    test_check_true(ft_mob_get(s->sw, other)->strike_seq != seen);
    ft_destroy(s);
  }
  lane_sync();
}

// the roster file keeps learned first-job ranks (version 8, FfRosterSkill): a Mercenary learns Slash 4 and Keenwheel
// 1, the server stops, and the next server on the same file gives the character back with both ranks
void test_ff_town_first_job_restart(void) {
  local_shared FtSim *s;
  local_shared CString path;
  local_shared i32 slash, keen;
  const u64 guest = 0x5151515151515151ull;
  if (is_main_thread()) {
    path = "out/ff_town_first_job_roster.hzt";
    ft_roster_clear(path);
    s = ft_create(path);
    ft_client_open(s, 0, 9161u, guest);
    slash = fj_index("SI_MER_ONE_SPLMASH"), keen = fj_index("SI_MER_ONE_KEENWHEEL");
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_MERCENARY, 18, fj_oracle_stats, "II_WEA_SWO_LONG");
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->skill_points = 100;
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_SKILLS, ff_skill_half(slash, 4) | ff_skill_half(keen, 1) << 16, 0, 0, 0);
  ft_leave(s, 0);
  if (is_main_thread()) {
    ft_destroy(s);
    s = ft_create(path);
    ft_client_open(s, 0, 9162u, guest);
  }
  lane_sync();
  ft_run(s, 90);
  if (is_main_thread()) {
    const FfProgress *g = FT_SERVER(s, 0, FfProgress);
    test_check_true(FT_SERVER(s, 0, FfCharacter)->job == FF_JOB_MERCENARY);
    test_check_true(g->skill[slash] == 4 && g->skill[keen] == 1);
    ft_destroy(s);
  }
  lane_sync();
}
