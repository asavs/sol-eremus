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

// what a cast changed on the tick it landed: the caster's MP and the target's HP, each after less before, the
// target's HP before, and the server's simulation ticks from the cast's start to its landing; and the caster's FP on
// the tick the cast started, after less before
typedef struct {
  b32 landed;
  i32 mp, hp, hp_before;
  u32 ticks;
  i32 fp;
  b32 cast;
} FjLanded;

// every lane: the server runs ticks, recording whether client k's cast started and the changes on the tick it lands
// on the avatar of client to
hz_internal void fj_watch(FtSim *s, u32 k, u32 to, u32 ticks, FjLanded *out) {
  local_shared b32 casting;
  local_shared u32 began;
  if (is_main_thread()) *out = (FjLanded){0}, began = 0;
  lane_sync();
  local_shared i32 fp, fp_change;
  if (is_main_thread()) fp = FT_SERVER(s, k, FfProgress)->fp, fp_change = 0;
  for (u32 i = 0; i < ticks; ++i) {
    local_shared i32 mp, hp;
    if (is_main_thread()) {
      casting = FT_SERVER(s, k, FfSkillCasting)->skill != 0;
      if (casting && !began) began = ft_tick(s), fp_change = FT_SERVER(s, k, FfProgress)->fp - fp, out->cast = true;
      mp = FT_SERVER(s, k, FfProgress)->mp, hp = FT_SERVER(s, to, FfCharacter)->hp;
    }
    lane_sync();
    ft_run(s, 1);
    if (is_main_thread() && casting && !FT_SERVER(s, k, FfSkillCasting)->skill)
      *out = (FjLanded){true, FT_SERVER(s, k, FfProgress)->mp - mp, FT_SERVER(s, to, FfCharacter)->hp - hp, hp,
                        ft_tick(s) - began, fp_change, true};
    lane_sync();
  }
}

// every lane: client k casts a skill on the avatar of client to (to == k: itself), then fj_watch
hz_internal void fj_cast(FtSim *s, u32 k, CString symbol, u32 to, u32 ticks, FjLanded *out) {
  if (is_main_thread()) {
    u32 b = to == k ? 0 : ecs_component_get(s->sw, ft_avatar(s, to), FfAvatar)->slot + 1;
    ff_town_ask(&s->c[k].asks, FF_REQ_SKILL_CAST, (u32)fj_index(symbol) + 1, b, 0, 0);
  }
  lane_sync();
  fj_watch(s, k, to, ticks, out);
}

// a held buff's ticks in all, 0 when the skill is not held
hz_internal u32 fj_buff_total(const FfBuffs *bs, CString symbol) {
  for (u32 i = 0; i < bs->count; ++i)
    if (bs->skill[i] == ff_job_skills[fj_index(symbol)].id) return bs->total[i];
  return 0;
}

// main thread: a buff's milliseconds as client k's avatar would cast it at a level, before AddBuff's conversion to
// ticks: dwSkillTime plus SubReferTime's RT_TIME (Ctrl.cpp:1149-1187)
hz_internal u32 fj_buff_ms(FtSim *s, u32 k, CString symbol, i32 level) {
  i32 index = fj_index(symbol);
  const FfJobSkillRank *r = ff_town_skill_rank((u32)index, level);
  FfFighter f = ft_server_fighter(s, k);
  return (u32)r->skill_time_ms + (u32)ff_town_refer(&ff_job_skill_casts[index], r, &f, FF_RT_TIME);
}

// the reach within which a skill takes another player as its target: 0.8 of each avatar's radius plus the row's
// dwAttackRange (Obj.cpp:794-815)
hz_internal f32 fj_reach(CString symbol) {
  return 1.6f * ff_player_spec.radius + ff_job_skill_casts[fj_index(symbol)].range;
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
    // dwExpertSP: two points a rank for a first job's skill (Constant.inc:36-37; Project.cpp:5148-5158)
    test_check_true(g->skill[slash] == 1 && g->skill_points == 100 - paid && paid == 2);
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
    // client 1 a quarter metre past Heal's 15 m reach and hurt again: TID_GAME_RANGE with nothing spent
    test_check_true(ff_job_skill_casts[fj_index("SI_ASS_HEAL_HEALING")].range == 15.0f);
    FfBody *b = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBody);
    b->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){fj_reach("SI_ASS_HEAL_HEALING") + 0.25f, 0.0f, 0.0f});
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfCharacter)->hp = 10;
    amount = FT_SERVER(s, 0, FfProgress)->mp;
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_HEAL_HEALING", 1, 120, &landed);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(!landed.landed && FT_SERVER(s, 0, FfProgress)->mp >= amount);
    test_check_true(FT_SERVER(s, 1, FfCharacter)->hp == 10 && !FT_SERVER(s, 0, FfSkillCasting)->skill);
    ft_destroy(s);
  }
  lane_sync();
}

// when a cast lands. Heal's dwCastingTime falls from 131 ms at rank 4 and 68 ms at rank 14 to 62 ms at rank 15 and 37
// ms at rank 20; (int)(ms / 1000 * 15) makes 1, then 0 SEC1 counts (MoverSkill.cpp:255-266). With a count the cast
// holds its raise motion to the motion's end before the fire motion; with none it starts on the fire motion, so it
// lands at the fire motion's OnMagicSkill marker alone (MoverSkill.cpp:830-831; ActionMoverMsg.cpp:788-800)
void test_ff_town_first_job_heal_casting(void) {
  local_shared FtSim *s;
  local_shared u32 raise, fire;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9125u, 9125u);
    const FfMotionDef *a = ff_town_player_clip("MTI_ASS_HEAL_CASTING01");
    const FfMotionDef *c = ff_town_player_clip("MTI_ASS_HEAL_CASTING03");
    test_check_true(a && c && c->mark_count);
    raise = ff_town_clip_end_ticks(a), fire = ff_town_clip_hit_ticks(c);
    test_check_true(raise > 4 && fire > 0);
  }
  lane_sync();
  ft_run(s, 60);
  static const i32 ranks[4] = {4, 14, 15, 20}, mps[4] = {19, 30, 33, 40};
  for (u32 n = 0; n < 4; ++n) {
    local_shared FjLanded landed;
    if (is_main_thread()) {
      fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
      fj_learn(s, 0, "SI_ASS_HEAL_HEALING", ranks[n]);
      const FfJobSkillRank *r = ff_town_skill_rank((u32)fj_index("SI_ASS_HEAL_HEALING"), ranks[n]);
      test_check_true(r && r->mp == mps[n] && ((i32)((r->casting_ms / 1000.0f) * 15) == 0) == (n >= 2));
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->hp = 1;
    }
    lane_sync();
    fj_cast(s, 0, "SI_ASS_HEAL_HEALING", 0, 240, &landed);
    if (is_main_thread()) {
      test_check_true(landed.landed && landed.mp == -mps[n] && landed.hp > 0);
      test_check_true(landed.ticks == (n >= 2 ? fire : raise + fire));
    }
    lane_sync();
  }
  if (is_main_thread()) ft_destroy(s);
  lane_sync();
}

// the cheers at rank 4, INT 60: AddBuff for dwSkillTime plus SubReferTime's (DWORD)(value / 10 * INT + 4 * INT / 50)
// (Ctrl.cpp:1149-1187; MoverActEvent.cpp:166-190), which the post15 oracle measured as Beef Up 240000 + 120004 =
// 360004 ms (STR 22 to 26) and Haste 180000 + 150004 = 330004 ms; under Mental Sign (INT 64) Quick Step holds 600000 +
// 128005 = 728005 ms and Stonehand 9000 + 128005 = 137005 ms. AddBuff keeps them in server ticks, 60 a second. A
// rank-4 Beef Up on a target holding rank 5 is TID_GAME_DONOTUSEBUFF with no MP spent (MoverSkill.cpp:571-596). Another
// player within the cheers' 10 m reach takes Beef Up; one a quarter metre past it is TID_GAME_RANGE's silent drop
void test_ff_town_first_job_buffs(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9131u, 9131u);
    ft_client_open(s, 1, 9132u, 9132u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
    static const char *const cheers[] = {"SI_ASS_HEAL_HEALING", "SI_ASS_CHEER_HEAPUP", "SI_ASS_CHEER_BEEFUP",
                                         "SI_ASS_CHEER_HASTE", "SI_ASS_CHEER_MENTALSIGN", "SI_ASS_CHEER_QUICKSTEP",
                                         "SI_ASS_KNU_TAMPINGHOLE", "SI_ASS_CHEER_STONEHAND"};
    for (u32 i = 0; i < ARRAY_SIZE(cheers); ++i) fj_learn(s, 0, (CString)cheers[i], 4);
    test_check_true(fj_buff_ms(s, 0, "SI_ASS_CHEER_BEEFUP", 4) == 360004u);
    test_check_true(fj_buff_ms(s, 0, "SI_ASS_CHEER_HASTE", 4) == 330004u);
    test_check_true(ff_job_skill_casts[fj_index("SI_ASS_CHEER_BEEFUP")].range == 10.0f);
  }
  lane_sync();
  local_shared FjLanded landed;
  fj_cast(s, 0, "SI_ASS_CHEER_BEEFUP", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.mp == -30);
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_BEEFUP") == 21600u);
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.strength + f.adj_str == 26);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_HASTE", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.mp == -49);
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_HASTE") == 19800u);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_MENTALSIGN", 0, 240, &landed);
  if (is_main_thread()) {
    FfFighter f = ft_server_fighter(s, 0);
    test_check_true(f.intelligence + f.adj_int == 64);
    test_check_true(fj_buff_ms(s, 0, "SI_ASS_CHEER_QUICKSTEP", 4) == 728005u);
    test_check_true(fj_buff_ms(s, 0, "SI_ASS_CHEER_STONEHAND", 4) == 137005u);
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_STONEHAND", 0, 240, &landed);
  if (is_main_thread())
    test_check_true(landed.landed && fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_STONEHAND") == 8220u);
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_QUICKSTEP", 0, 240, &landed);
  local_shared i32 mp;
  if (is_main_thread()) {
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_ASS_CHEER_QUICKSTEP") == 43680u);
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
    FfBody *b = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBody);
    b->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){fj_reach("SI_ASS_CHEER_BEEFUP") - 0.25f, 0.0f, 0.0f});
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_BEEFUP", 1, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.mp == -30);
    test_check_true(fj_buff_total(FT_SERVER(s, 1, FfBuffs), "SI_ASS_CHEER_BEEFUP") == 21600u);
    *ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBuffs) = (FfBuffs){0};
    FfBody *b = ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBody);
    b->pos = v3_add(FT_SERVER(s, 0, FfBody)->pos, (v3){fj_reach("SI_ASS_CHEER_BEEFUP") + 0.25f, 0.0f, 0.0f});
    mp = FT_SERVER(s, 0, FfProgress)->mp;
  }
  lane_sync();
  fj_cast(s, 0, "SI_ASS_CHEER_BEEFUP", 1, 120, &landed);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_RANGE);
    test_check_true(!landed.landed && FT_SERVER(s, 0, FfProgress)->mp >= mp && !FT_SERVER(s, 1, FfBuffs)->count);
    ft_destroy(s);
  }
  lane_sync();
}

// the Mercenary's KT_SKILL self-buffs (MoverSkill.cpp:699-807; Ctrl.cpp:1149-1187): Sword Mastery 1
// (SA_SWORDMASTER_LV01) spends its 55 FP as the cast starts and holds 100000 ms, no refer, both as the post15 oracle
// measured. Empower Weapon asks an element on the held weapon; no item here carries one, so it is
// TID_SKILL_NOTELEWEAPON with no FP spent (MoverSkill.cpp:533-541). Both are WUI_NOW and EXT_SELFCHGPARAMET: asked on
// another player they are dropped without a word or a cost (MoverSkill.cpp:405-411)
void test_ff_town_first_job_mastery(void) {
  local_shared FtSim *s;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 9135u, 9135u);
    ft_client_open(s, 1, 9136u, 9136u);
  }
  lane_sync();
  ft_run(s, 60);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_MERCENARY, 30, fj_oracle_stats, "II_WEA_SWO_LONG");
    fj_learn(s, 0, "SI_MER_SHIELD_PROTECTION", 5);
    fj_learn(s, 0, "SI_MER_SUP_IMPOWERWEAPON", 4);
    fj_learn(s, 0, "SI_MER_SUP_BLAZINGSWORD", 9);
    fj_learn(s, 0, "SI_MER_SUP_SWORDMASTER", 1);
    test_check_true(fj_buff_ms(s, 0, "SI_MER_SUP_SWORDMASTER", 1) == 100000u);
    const FfJobSkillCast *c = &ff_job_skill_casts[fj_index("SI_MER_SUP_SWORDMASTER")];
    test_check_true(c->type == FF_KT_SKILL && c->now && c->exe == FF_EXT_SELFCHGPARAMET);
    ecs_component_get_mut(s->sw, ft_avatar(s, 1), FfBody)->pos = FT_SERVER(s, 0, FfBody)->pos;
  }
  lane_sync();
  local_shared FjLanded landed;
  local_shared u32 said;
  local_shared i32 fp;
  if (is_main_thread()) said = FT_SERVER(s, 0, FfFeed)->seq, fp = FT_SERVER(s, 0, FfProgress)->fp;
  lane_sync();
  fj_cast(s, 0, "SI_MER_SUP_SWORDMASTER", 1, 120, &landed);
  if (is_main_thread()) {
    test_check_true(!landed.landed && !FT_SERVER(s, 0, FfSkillCasting)->skill && FT_SERVER(s, 0, FfProgress)->fp >= fp);
    test_check_true(FT_SERVER(s, 0, FfFeed)->seq == said && !FT_SERVER(s, 1, FfBuffs)->count);
  }
  lane_sync();
  fj_cast(s, 0, "SI_MER_SUP_SWORDMASTER", 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(landed.landed && landed.fp == -55 && landed.mp == 0);
    test_check_true(fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_MER_SUP_SWORDMASTER") == 6000u);
    fp = FT_SERVER(s, 0, FfProgress)->fp;
  }
  lane_sync();
  fj_cast(s, 0, "SI_MER_SUP_IMPOWERWEAPON", 0, 120, &landed);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_NOTELEWEAPON);
    test_check_true(!landed.landed && !FT_SERVER(s, 0, FfSkillCasting)->skill && FT_SERVER(s, 0, FfProgress)->fp >= fp);
    test_check_true(!fj_buff_total(FT_SERVER(s, 0, FfBuffs), "SI_MER_SUP_IMPOWERWEAPON"));
    ft_destroy(s);
  }
  lane_sync();
}

// Slash 4 with the Long Sword (12-14) at L30, STR 22 (the post15 oracle's Mercenary): 23 FP as its clip starts, then
// one OnMeleeSkill per hit marker of MTI_MER_ONE_SPLMASH (MoverActEvent.cpp:139-156). GetMeleeSkillPower
// (MoverAttack.cpp:1459-1539) at SA_SPLMASH_L04's 8-9 refers (int)(15 / 10 * 22 + 4 * 22 / 50) = 34 and gives
// ((12 + 5 * 8 + 34 - 20) * 20) / 13 = 101 to ((14 + 5 * 9 + 34 - 20) * 20) / 13 = 112. The event's +1 and the Small
// Aibatt's armor 3, (int)(3 / 7 + 1) = 1, cancel, and a lower-level mob takes it whole. A melee skill rolls no hit
// (AF_MELEESKILL), so each strike is in 101-112; the oracle measured 109 and 101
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
    const FfMobSpec *spec = &ff_mob_specs[ft_mob_get(s->sw, mob)->spec];
    test_check_true(spec->armor == 3 && spec->level == 1);
    for (u32 i = 0; i < run.strikes; ++i)
      test_check_true(run.flags[i] == FF_AF_MELEESKILL && run.damage[i] >= 101 && run.damage[i] <= 112);
    ft_destroy(s);
  }
  lane_sync();
}

// Keenwheel 6 and Blindside 1 with the Long Sword (12-14) at L30, STR 22, on the Small Aibatt, one OnMeleeSkill per
// hit marker, Keenwheel's three and Blindside's one (MoverActEvent.cpp:139-156; MoverAttack.cpp:1459-1539).
// Keenwheel (SA_KEENWHEE_L06: 5-6, 30 FP) refers (int)(15 / 10 * 22 + 6 * 22 / 50) = 35 for
// ((12 + 5 * 5 + 35 - 20) * 22) / 13 = 88 to ((14 + 5 * 6 + 35 - 20) * 22) / 13 = 99. Blindside (SA_BLINDSIDE_L01:
// 35-36, 26 FP) refers (int)(20 / 10 * 22 + 22 / 50) = 44 for ((12 + 5 * 35 + 44 - 20) * 17) / 13 = 275 to
// ((14 + 5 * 36 + 44 - 20) * 17) / 13 = 285. Neither has a dwSkillReady. Blindside is CT_FINISH: its killing blow on
// a 120 HP Aibatt, which can fly by attack, flings it (SendDamageForce, Ctrl.cpp:1017-1023; DoDie,
// ActionMoverMsg.cpp:953-965)
void test_ff_town_first_job_chain(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9145u);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_MERCENARY, 30, fj_oracle_stats, "II_WEA_SWO_LONG");
    fj_learn(s, 0, "SI_MER_ONE_SPLMASH", 4);
    fj_learn(s, 0, "SI_MER_ONE_KEENWHEEL", 6);
    fj_learn(s, 0, "SI_MER_ONE_BLINDSIDE", 1);
  }
  lane_sync();
  static const char *const symbols[2] = {"SI_MER_ONE_KEENWHEEL", "SI_MER_ONE_BLINDSIDE"};
  static const i32 ranks[2] = {6, 1}, fps[2] = {30, 26}, los[2] = {88, 275}, his[2] = {99, 285};
  static const u32 marks[2] = {3u, 1u};
  for (u32 n = 0; n < 2; ++n) {
    if (is_main_thread()) {
      ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 311;
      ft_skill_durable(s, mob);
    }
    lane_sync();
    i32 index = fj_index((CString)symbols[n]);
    ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, (u32)index + 1, 0, 1200, 0);
    if (is_main_thread()) {
      test_check_true(run.starts == 1 && run.skill[0] == index + 1 && run.rank[0] == ranks[n]);
      test_check_true(run.fp[0] == 311 - fps[n]);
      const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id,
                                                    (CString)ff_town_skill_spec(ff_job_skills[index].id)->motion);
      test_check_true(clip && run.strikes == clip->mark_count && run.strikes == marks[n]);
      i32 sum = 0;
      for (u32 i = 0; i < run.strikes; ++i) {
        test_check_true(run.flags[i] == FF_AF_MELEESKILL && run.damage[i] >= los[n] && run.damage[i] <= his[n]);
        sum += run.damage[i];
      }
      const FfMob *m = ft_mob_get(s->sw, mob);
      test_check_true(m->state == FF_TOWN_MOB_ALIVE && m->hp == 1000 - sum && !m->death_force);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 311;
    ft_skill_calm(s, mob);
    FfMob *m = ecs_component_get_mut(s->sw, ecs_resource_get(s->sw, FfTownMobs)->entity[mob], FfMob);
    m->hp = m->max_hp = 120;
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, (u32)fj_index("SI_MER_ONE_BLINDSIDE") + 1, 0, 1200, 0);
  if (is_main_thread()) {
    const FfMob *m = ft_mob_get(s->sw, mob);
    test_check_true(run.starts == 1 && run.strikes >= 1 && run.damage[0] == 120);
    test_check_true(m->state != FF_TOWN_MOB_ALIVE && m->death_force);
    ft_destroy(s);
  }
  lane_sync();
}

// Burst Crack 4 with the Overam knuckle (40-42) at L30, STR 22: 23 FP (the post15 oracle's first debit), and
// GetMeleeSkillPower at SA_BURSTCRACK_L04's 29-30 refers (int)(30 / 10 * 22 + 4 * 22 / 50) = 67 for
// ((40 + 5 * 29 + 67 - 20) * 20) / 13 = 356 to ((42 + 5 * 30 + 67 - 20) * 20) / 13 = 367, which the Small Aibatt takes
// whole (its armor's 1 cancels the event's +1). As SRO_REGION it is ApplySkillAround from its target, which also takes
// it: another live mob whose sphere meets the target's within the row's dwSkillRange 4 m, 0.8 of each radius plus 4
// (Ctrl.cpp:420-560, 1491-1505; Obj.cpp:794-815), is struck by every marker with the same band, and one a quarter
// metre past that is never struck
void test_ff_town_first_job_burst_crack(void) {
  local_shared FtSim *s;
  local_shared u32 mob, serial, near, far, near_seen, far_seen;
  local_shared FtSkillRun run;
  ft_skill_open(&s, &mob, &serial, 9151u);
  if (is_main_thread()) {
    fj_set(s, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_KNU_OVERAM");
    fj_learn(s, 0, "SI_ASS_KNU_TAMPINGHOLE", 4);
    fj_learn(s, 0, "SI_ASS_CHEER_STONEHAND", 4);
    fj_learn(s, 0, "SI_ASS_KNU_BURSTCRACK", 4);
    ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfProgress)->fp = 267;
    ft_skill_durable(s, mob);
    const FfTownMobs *ms = ecs_resource_get(s->sw, FfTownMobs);
    const FfMob *t = ft_mob_get(s->sw, mob);
    near = far = mob;
    for (u32 j = 0; j < ms->population && far == mob; ++j) {
      const FfMob *m = ft_mob_get(s->sw, j);
      if (j == mob || !m || m->state != FF_TOWN_MOB_ALIVE || m->spec != t->spec) continue;
      if (near == mob) near = j;
      else far = j;
    }
    test_check_true(near != mob && far != mob);
    f32 r = ff_mob_specs[t->spec].radius, limit = 0.8f * r + 0.8f * r + 4.0f;
    test_check_true(ff_town_skill_spec(ff_job_skills[fj_index("SI_ASS_KNU_BURSTCRACK")].id)->range == 4.0f);
    u32 both[2] = {near, far};
    for (u32 n = 0; n < 2; ++n) {
      ft_skill_durable(s, both[n]);
      FfMob *o = ecs_component_get_mut(s->sw, ms->entity[both[n]], FfMob);
      o->pos = v3_add(t->pos, (v3){0.0f, 0.0f, n ? -(limit + 0.25f) : limit - 0.25f});
    }
    near_seen = ft_mob_get(s->sw, near)->strike_seq, far_seen = ft_mob_get(s->sw, far)->strike_seq;
  }
  lane_sync();
  ft_skill_run(s, &run, mob, FF_REQ_ATTACK, mob, serial, (u32)fj_index("SI_ASS_KNU_BURSTCRACK") + 1, 0, 1200, 0);
  if (is_main_thread()) {
    test_check_true(run.starts == 1 && run.rank[0] == 4 && run.fp[0] == 267 - 23);
    const FfMotionDef *clip = ff_model_motion_def(ff_player_type, ff_player_spec.id, "MTI_ASS_KNU_BURSTCRACK");
    test_check_true(clip && run.strikes == clip->mark_count && run.strikes == 1u);
    for (u32 i = 0; i < run.strikes; ++i)
      test_check_true(run.flags[i] == FF_AF_MELEESKILL && run.damage[i] >= 356 && run.damage[i] <= 367);
    const FfMob *n = ft_mob_get(s->sw, near), *f = ft_mob_get(s->sw, far);
    test_check_true(n->strike_seq - near_seen == run.strikes && f->strike_seq == far_seen);
    for (u32 k = near_seen; k != n->strike_seq; ++k) {
      i32 d = n->strike_damage[k % FF_MOB_STRIKES];
      test_check_true(n->strike_flags[k % FF_MOB_STRIKES] == FF_AF_MELEESKILL && d >= 356 && d <= 367);
    }
    test_check_true(f->hp == 1000 && n->hp < 1000);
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

// roster versions (spec 09 §7): the authored v7 file, a Vagrant at L12 with Clean Hit 3, Brandish 3 and Over Cutter 1
// and an Action Slot of the three, loads with those, no first-job skill, and comes back the same from the v8 file the
// server writes. A Mercenary's v8 record keeps Slash 4 and Keenwheel 1 by propSkill id; one naming an id outside the
// tree, another job's skill, a skill twice, a level 0 or a level past ExpertMax is a damaged file, and so is a v7
// Vagrant level past a byte
void test_ff_town_first_job_roster(void) {
  if (!is_main_thread()) return;
  CString path = "out/ff_town_first_job_roster_versions.hzt";
  ft_roster_clear(path);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  FfRoster disk = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
  test_check_true(ff_town_roster_parse(&disk, "tests/fixtures/roster-v7-vagrant.hzt") == FF_ROSTER_OK &&
                  disk.count == 1);
  for (u32 pass = 0; pass < 2; ++pass) {
    const FfTownSave *v = &disk.saves[0];
    test_check_true(v->character.level == 12 && v->character.job == FF_JOB_VAGRANT);
    test_check_true(v->progress.skill[0] == 3 && v->progress.skill[1] == 3 && v->progress.skill[2] == 1);
    for (i32 i = 3; i < FF_JOB_SKILL_COUNT; ++i) test_check_true(!v->progress.skill[i]);
    test_check_true(v->skill_bar.slot[0] == 1 && v->skill_bar.slot[1] == 2 && v->skill_bar.slot[2] == 3 &&
                    !v->skill_bar.slot[3] && v->skill_bar.action_point == 42);
    if (pass) break;
    disk.due = true;
    test_check_true(ff_town_roster_write(&disk, 0));
    disk = (FfRoster){.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&disk, path) == FF_ROSTER_OK && disk.count == 1);
  }
  i32 slash = fj_index("SI_MER_ONE_SPLMASH"), keen = fj_index("SI_MER_ONE_KEENWHEEL");
  disk.saves[0].character.job = FF_JOB_MERCENARY, disk.saves[0].character.level = 18;
  disk.saves[0].progress.skill[slash] = 4, disk.saves[0].progress.skill[keen] = 1;
  disk.due = true;
  test_check_true(ff_town_roster_write(&disk, 0));
  PlatformFileData f = os_read_file(path, &ta.allocator);
  String v8text = STR(f.buffer, f.buffer_len);
  test_check_true(f.success && str_starts_with(v8text, STR_FROM_CSTR("type FfRosterFile\nversion 8\n")));
  FfRoster again = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
  test_check_true(ff_town_roster_parse(&again, path) == FF_ROSTER_OK && again.count == 1);
  test_check_true(again.saves[0].progress.skill[slash] == 4 && again.saves[0].progress.skill[keen] == 1);
  u32 version = 0;
  for (u32 k = 0; k < 6; ++k) {
    FfRosterFile *copy = ALLOC(&ta.allocator, FfRosterFile);
    test_check_true(hzt_read_file(v8text, &FfRosterFile_typeinfo, copy, &version, NULL) && version == 8);
    FfRosterEntry *e = &copy->characters.items[0];
    test_check_true(e->skills.len == 2 && e->skills.items[0].id == ff_job_skills[slash].id);
    if (k == 0) e->skills.items[0].id = 999999u;
    if (k == 1) e->skills.items[0].id = ff_job_skills[fj_index("SI_ASS_HEAL_HEALING")].id;
    if (k == 2) e->skills.items[1] = e->skills.items[0];
    if (k == 3) e->skills.items[0].level = 0;
    if (k == 4) e->skills.items[0].level = (u8)(ff_job_skills[slash].expert_max + 1);
    if (k == 5) e->skill[0] = 259;
    StringBuilder sb = sb_create(4096, &ta.allocator);
    hzt_write_file_generated(&sb, &FfRosterFile_typeinfo, copy, FF_TOWN_ROSTER_VERSION);
    test_check_true(os_write_file_atomic(path, (const u8 *)sb_get(&sb), sb_length(&sb), 0) == OS_WRITE_OK);
    FfRoster bad = {.path = path, .saves = ALLOC_ARRAY(&ta.allocator, FfTownSave, FF_TOWN_ROSTER)};
    test_check_true(ff_town_roster_parse(&bad, path) != FF_ROSTER_OK);
  }
  tctx_temp_allocator_end(ta);
  ft_roster_clear(path);
}

// every lane: one frame of client 0's runtime with the pointer at x, y and these events, run until a frame takes them
hz_internal void fj_frame(FtSim *sim, f32 x, f32 y, const AppInputEvent *events, u32 n) {
  if (is_main_thread()) {
    AppMemory *m = sim->c[0].frame;
    m->input_events.mouse_x = x, m->input_events.mouse_y = y;
    mem_cpy(m->input_events.events, events, n * sizeof *events);
    m->input_events.len = n;
    m->dt = FF_STEP_SECONDS;
  }
  lane_sync();
  for (u32 t = 0; t < 8; ++t) {
    local_shared b32 taken;
    if (is_main_thread()) taken = !sim->c[0].frame->input_events.len;
    lane_sync();
    if (taken) break;
    ft_run(sim, 1);
  }
  ft_run(sim, 1);
}

// every lane: a left click at x, y, pressed in one frame and let go in the next
hz_internal void fj_click(FtSim *sim, f32 x, f32 y) {
  fj_frame(sim, x, y, &ft_left_down, 1);
  fj_frame(sim, x, y, &ft_left_up, 1);
}

// every lane: a key pressed in one frame and let go in the next
hz_internal void fj_key(FtSim *sim, u32 key) {
  const AppInputEvent down = {.type = INPUT_EVENT_KEYDOWN, .key = {(App_InputButtonType)key}};
  const AppInputEvent up = {.type = INPUT_EVENT_KEYUP, .key = {(App_InputButtonType)key}};
  fj_frame(sim, 512, 384, &down, 1);
  fj_frame(sim, 512, 384, &up, 1);
}

// main thread: the centre of a skill's icon in client 0's open skill window
hz_internal v2 fj_icon(FtSim *sim, i32 index) {
  FlyffRuntime *s = sim->c[0].player;
  FfAppletRect f = {0};
  i32 id = ff_build_window("APP_SKILL3");
  test_check_true(ff_applet_find_open(&s->applets, id, &f) >= 0);
  FfAppletRect r = ff_build_skill_icon(f, id, index, s->play.job);
  return (v2){(f32)r.x + r.w * .5f, (f32)r.y + r.h * .5f};
}

// the client's way to a first-job skill (call-path spec 09): an Assist opens the skill window, whose Assist page puts
// Heal at GetSkillPoint's (18 - 9, 135 - 90) from WIDC_STATIC5 (WndField.cpp:7190, 7285-7290); a click focuses it, +
// stages a rank and Finish's warning sends FF_REQ_SKILLS (CWndSkillTreeEx::OnChildNotify, WndField.cpp:8008-8063).
// The learned icon dragged onto F1 is the slot's SHORTCUT_SKILL (WndTaskBar.cpp:1871-1994), and F1 asks
// FF_REQ_SKILL_CAST on the caster (UseSkillShortCut, WndManager.cpp:6808-6850), which heals it. Beef Up dragged onto
// F2 and pressed while a rank-5 Beef Up holds shows TID_GAME_DONOTUSEBUFF's text
void test_ff_town_first_job_client(void) {
  FtSim *sim = ft_walk_join();
  local_shared i32 heal, beef;
  if (is_main_thread()) {
    heal = fj_index("SI_ASS_HEAL_HEALING"), beef = fj_index("SI_ASS_CHEER_BEEFUP");
    // setup: the runtime took over the connection after the harness's guest request, so it numbers on from that one
    sim->c[0].player->asks.seq = sim->c[0].asks.seq;
    fj_set(sim, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
    ecs_component_get_mut(sim->sw, ft_avatar(sim, 0), FfProgress)->skill_points = 100;
  }
  lane_sync();
  ft_run(sim, 30);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->play.job == FF_JOB_ASSIST && s->play.level == 30 && s->play.skill_points == 100);
    ff_applets_open(&s->applets, ff_build_window("APP_SKILL3"));
  }
  lane_sync();
  fj_frame(sim, 512, 384, NULL, 0);
  local_shared v2 at;
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    FfAppletRect f = {0};
    i32 id = ff_build_window("APP_SKILL3");
    ff_applet_find_open(&s->applets, id, &f);
    FfAppletRect r = ff_build_skill_icon(f, id, heal, FF_JOB_ASSIST), want = ff_applet_at(f, 19, 235, 24, 24);
    test_check_true(r.x == want.x && r.y == want.y && r.w == 24 && r.h == 24);
    test_check_true(!ff_build_skill_icon(f, id, fj_index("SI_MER_ONE_SPLMASH"), FF_JOB_ASSIST).w);
    at = fj_icon(sim, heal);
  }
  lane_sync();
  fj_click(sim, at.x, at.y);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->build.skills.focus == heal + 1);
    FfAppletRect f = {0};
    i32 id = ff_build_window("APP_SKILL3");
    ff_applet_find_open(&s->applets, id, &f);
    FfAppletRect plus = ff_build_control(f, id, "WIDC_BUTTON1");
    at = (v2){(f32)plus.x + plus.w * .5f, (f32)plus.y + plus.h * .5f};
  }
  lane_sync();
  fj_click(sim, at.x, at.y);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->build.skills.staged[heal] == 1 && s->build.skills.points == 98);
    FfAppletRect f = {0};
    i32 id = ff_build_window("APP_SKILL3");
    ff_applet_find_open(&s->applets, id, &f);
    FfAppletRect finish = ff_build_control(f, id, "WIDC_BUTTON4");
    at = (v2){(f32)finish.x + finish.w * .5f, (f32)finish.y + finish.h * .5f};
  }
  lane_sync();
  fj_click(sim, at.x, at.y);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    FfAppletRect f = {0};
    i32 id = ff_build_window("APP_QUEITMWARNING");
    test_check_true(s->build.skills.warning && ff_applet_find_open(&s->applets, id, &f) >= 0);
    FfAppletRect yes = ff_build_control(f, id, "WIDC_BTN_YES");
    at = (v2){(f32)yes.x + yes.w * .5f, (f32)yes.y + yes.h * .5f};
  }
  lane_sync();
  fj_click(sim, at.x, at.y);
  ft_run(sim, 30);
  local_shared v2 f1;
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    const FfProgress *g = FT_SERVER(sim, 0, FfProgress);
    test_check_true(g->skill[heal] == 1 && g->skill_points == 98);
    test_check_true(s->build.skills.level[heal] == 1);
    FfAppletRect slot = ff_item_task_slot(0, 1024, 768);
    f1 = (v2){(f32)slot.x + 16, (f32)slot.y + 16};
    at = fj_icon(sim, heal);
  }
  lane_sync();
  fj_frame(sim, at.x, at.y, &ft_left_down, 1);
  fj_frame(sim, f1.x, f1.y, &ft_left_up, 1);
  local_shared i32 mp;
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->hud.taskbar[s->hud.page][0] == (FF_TASKBAR_SKILL | (u32)(heal + 1)));
    ecs_component_get_mut(sim->sw, ft_avatar(sim, 0), FfCharacter)->hp = 100;
    mp = FT_SERVER(sim, 0, FfProgress)->mp;
  }
  lane_sync();
  fj_key(sim, KEY_F1);
  ft_run(sim, 240);
  if (is_main_thread()) {
    // Heal 1 at INT 60 lands 100 + (DWORD)(30 / 10 * 60 + 1 * 60 / 50) = 281 HP for 17 MP
    test_check_true(FT_SERVER(sim, 0, FfCharacter)->hp >= 100 + 281 && FT_SERVER(sim, 0, FfProgress)->mp < mp);
    fj_learn(sim, 0, "SI_ASS_CHEER_BEEFUP", 4);
    FfBuffs *bs = ecs_component_get_mut(sim->sw, ft_avatar(sim, 0), FfBuffs);
    test_check_true(ff_town_buff_add(bs, ff_job_skills[beef].id, 5, 6000, ft_tick(sim)));
    FfAppletRect slot = ff_item_task_slot(1, 1024, 768);
    f1 = (v2){(f32)slot.x + 16, (f32)slot.y + 16};
  }
  lane_sync();
  ft_run(sim, 30);
  if (is_main_thread()) at = fj_icon(sim, beef);
  lane_sync();
  fj_frame(sim, at.x, at.y, &ft_left_down, 1);
  fj_frame(sim, f1.x, f1.y, &ft_left_up, 1);
  local_shared u32 seen;
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(s->hud.taskbar[s->hud.page][1] == (FF_TASKBAR_SKILL | (u32)(beef + 1)));
    seen = s->hud.notice_seq;
  }
  lane_sync();
  fj_key(sim, KEY_F2);
  ft_run(sim, 60);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(ft_last_refusal(FT_SERVER(sim, 0, FfFeed)) == FF_TID_DONOTUSEBUFF);
    const FfHudNotice *said = &s->hud.notices[(s->hud.notice_seq - 1) % FF_HUD_NOTICES];
    test_check_true(s->hud.notice_seq > seen && cstr_equal(said->text, ff_skill_donotusebuff_text));
    ft_destroy(sim);
  }
  lane_sync();
}

// a rider casts nothing: CMD_SetUseSkill sends no request off the ground (MoverMsg.cpp:176) and DoUseSkill drops one
// that arrives (MoverSkill.cpp:294); on foot the same F1 lands Heal 4's 344 HP for 19 MP
void test_ff_town_first_job_aloft(void) {
  FtSim *sim = ft_walk_join();
  local_shared i32 heal, mp;
  local_shared u32 board, acked, said;
  local_shared FjLanded landed;
  if (is_main_thread()) {
    heal = fj_index("SI_ASS_HEAL_HEALING"), board = ff_item_id("II_RID_RID_BOR_HOVER");
    test_check_true(ff_item_prop(board) && ff_item_prop(board)->parts == FF_PARTS_RIDE);
    sim->c[0].player->asks.seq = sim->c[0].asks.seq;
    fj_set(sim, 0, FF_JOB_ASSIST, 30, fj_oracle_stats, "II_WEA_CHEE_PLIM");
    fj_learn(sim, 0, "SI_ASS_HEAL_HEALING", 4);
    FlyffRuntime *s = sim->c[0].player;
    s->hud.taskbar[s->hud.page][0] = FF_TASKBAR_SKILL | (u32)(heal + 1);
    ecs_component_get_mut(sim->sw, ft_avatar(sim, 0), FfCharacter)->hp = 100;
    ft_flight_ride(sim, board);
  }
  lane_sync();
  ft_run(sim, 30);
  if (is_main_thread()) {
    test_check_true(sim->c[0].player->seen.said.gear.item[FF_PARTS_RIDE] == board);
    mp = FT_SERVER(sim, 0, FfProgress)->mp;
    acked = FT_SERVER(sim, 0, FfFeed)->ack, said = FT_SERVER(sim, 0, FfFeed)->seq;
  }
  lane_sync();
  fj_key(sim, KEY_F1);
  fj_watch(sim, 0, 0, 120, &landed);
  if (is_main_thread()) {
    // the client asked nothing, so the server acknowledged nothing new
    test_check_true(!sim->c[0].player->hud.cast_job && FT_SERVER(sim, 0, FfFeed)->ack == acked);
    test_check_true(!landed.cast && FT_SERVER(sim, 0, FfProgress)->mp == mp && FT_SERVER(sim, 0, FfFeed)->seq == said);
    // the server's own gate: the request sent past the client's
    ff_town_ask(&sim->c[0].player->asks, FF_REQ_SKILL_CAST, (u32)heal + 1, 0, 0, 0);
  }
  lane_sync();
  fj_watch(sim, 0, 0, 120, &landed);
  if (is_main_thread()) {
    FlyffRuntime *s = sim->c[0].player;
    test_check_true(FT_SERVER(sim, 0, FfFeed)->ack == acked + 1 && s->seen.said.feed.ack == acked + 1);
    test_check_true(!landed.cast && FT_SERVER(sim, 0, FfProgress)->mp == mp && FT_SERVER(sim, 0, FfFeed)->seq == said);
    test_check_true(s->seen.said.progress.mp == mp);
    ft_flight_ride(sim, 0);
  }
  lane_sync();
  ft_run(sim, 30);
  fj_key(sim, KEY_F1);
  fj_watch(sim, 0, 0, 240, &landed);
  if (is_main_thread()) {
    test_check_true(FT_SERVER(sim, 0, FfFeed)->ack == acked + 2);
    test_check_true(landed.landed && landed.hp == 344 && landed.mp == -19);
    ft_destroy(sim);
  }
  lane_sync();
}
