// ---------- ASA-40: starter rides through the shop, the mount cast, the takeoff and the NOWALK dismount ----------

#define FT_RIDE_TICKS 150u // the starter rides' dwSkillReadyType, 2,500 ms, at 60 ticks a second

// main lane: the ride slot as the server and client 0's newest snapshot see it
hz_internal b32 ft_riding(FtSim *s, u32 item) {
  return FT_SERVER(s, 0, FfGear)->item[FF_PARTS_RIDE] == item && s->c[0].view.said.gear.item[FF_PARTS_RIDE] == item;
}

// main lane: the item's bag count on the server and in client 0's newest snapshot, when both agree; else -1
hz_internal i32 ft_both_count(FtSim *s, u32 item) {
  i32 n = ft_bag_count(FT_SERVER(s, 0, FfPurse), item);
  return n == ft_bag_count(&s->c[0].view.said.purse, item) ? n : -1;
}

// main lane, setup: the server avatar at x/z, height above the land, its stride untouched
hz_internal void ft_hover_at(FtSim *s, f32 x, f32 z, f32 height) {
  v3 p = {x, 0, z};
  flyff_world_height(p.x, p.z, &p.y);
  p.y += height;
  ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfBody)->pos = p;
  s->c[0].going = false;
}

// propItem.txt:2529, 2545, 2850 as ProjectCmn.cpp:447-450 reads them (except.txt has no LANG_ENG 0 flight row),
// stocked by Dior's tabs 0 and 1 (character.inc:507-515). The Neuz gate and IsEquipAble read GetFlightLv, level >= 20
// (Mover.h:538; Mover.cpp:2772-2789; MoverEquip.cpp:1490-1513): an L19 USE is refused whole. At L20 IsItemRedyTime
// starts the 2,500 ms cast and the second DoUseItem equips (Mover.cpp:8577-8622; MoverEquip.cpp:2587-2608). A second
// ride (DoEquip, MoverEquip.cpp:1743), an empty or a malformed request change nothing. IsUnEquipAble refuses over
// NOWALK (MoverEquip.cpp:1707-1720; oracle §26 at 6915, 107.62, 2788.30); legal land returns the board to the bag.
// A Vagrant ride is removed only after a successful takeoff; a full bag refuses it and keeps it worn
// (MoverEquip.cpp:2555-2568; CItemContainer::UnEquip)
void test_ff_flight_equip(void) {
  local_shared FtSim *s;
  local_shared i32 dior, board_at, broom_at, temp_at;
  local_shared u32 board, broom, temp, since;
  local_shared b32 ready;
  if (is_main_thread()) {
    s = ft_create(NULL);
    ft_client_open(s, 0, 4001u, 0x4001ull);
    board = ff_item_id("II_RID_RID_BOR_HOVER"), broom = ff_item_id("II_RID_RID_STI_MAGIC");
    temp = ff_item_id("II_RID_RID_BOR_EVEINSHOVER");
    dior = ft_npc("MaFl_Dior");
    const FfItemProp *b = ff_item_prop(board), *m = ff_item_prop(broom), *t = ff_item_prop(temp);
    ready = b && m && t && dior >= 0;
    test_check_true(ready);
    if (ready) {
      test_check_true(b->parts == FF_PARTS_RIDE && m->parts == FF_PARTS_RIDE && t->parts == FF_PARTS_RIDE);
      test_check_true(b->job < 0 && m->job < 0 && t->job == FF_JOB_VAGRANT);
      test_check_true(b->cost == 3000 && m->cost == 3000 && b->ready_ms == 2500 && m->ready_ms == 2500);
      test_check_true(b->ready_ms * 60 / 1000 == FT_RIDE_TICKS);
      test_check_true(b->flight_speed == 0.0023f && b->flight_lr_angle == 0.7f && b->flight_tb_angle == 1.2f);
      test_check_true(m->flight_speed == 0.0023f && m->flight_lr_angle == 0.6f && m->flight_tb_angle == 1.0f);
      test_check_true(b->flight_limit == 1 && m->flight_limit == 1);
      test_check_true(ft_stock("MaFl_Dior", "II_RID_RID_BOR_HOVER") >= 0 && ft_stock("MaFl_Dior", "II_RID_RID_STI_MAGIC") >= 0);
      test_check_true(flyff_world_attribute(6915.0f, -2788.30f) == FF_ATTR_NOWALK);
      test_check_true(flyff_world_attribute(6915.0f, -2965.0f) == FF_ATTR_NONE);
    }
  }
  lane_sync();
  if (!ready) return;
  ft_run(s, 60);
  if (is_main_thread()) {
    EcsEntity e = ft_avatar(s, 0);
    ecs_component_get_mut(s->sw, e, FfPurse)->penya = 10000;
    ecs_component_get_mut(s->sw, e, FfCharacter)->level = 19;
  }
  lane_sync();

  // the route: both starter rides bought from Dior through the request, paid on the server
  ft_walk(s, 0, ft_at_npc(dior));
  ft_ask(s, 0, FF_REQ_BUY, (u32)dior, (u32)ft_stock("MaFl_Dior", "II_RID_RID_BOR_HOVER"), 0, 1);
  ft_ask(s, 0, FF_REQ_BUY, (u32)dior, (u32)ft_stock("MaFl_Dior", "II_RID_RID_STI_MAGIC"), 0, 1);
  if (is_main_thread()) {
    const FfPurse *u = FT_SERVER(s, 0, FfPurse);
    test_check_true(u->penya == 10000 - 6000 && s->c[0].view.said.purse.penya == u->penya);
    test_check_true(ft_both_count(s, board) == 1 && ft_both_count(s, broom) == 1);
    board_at = ft_bag_slot(u, board), broom_at = ft_bag_slot(u, broom);
    since = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();

  // L19: refused whole, no cast, nothing worn or taken, then or after the cast would have ended
  ft_ask(s, 0, FF_REQ_USE, (u32)board_at, 0, 0, 0);
  ft_run(s, FT_RIDE_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP) == 1);
    test_check_true(!ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_EQUIP, board));
    test_check_true(ft_riding(s, 0) && ft_no_cast(s) && ft_both_count(s, board) == 1);
    test_check_true(FT_SERVER(s, 0, FfPurse)->item[board_at] == board && !ff_town_flying(FT_SERVER(s, 0, FfGear)));
  }
  lane_sync();

  // malformed and empty requests: refused, nothing changes
  ft_ask(s, 0, FF_REQ_USE, (u32)board_at, 1, 0, 0);
  if (is_main_thread()) test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
  lane_sync();
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_TOWN_PARTS, 0, 0, 0);
  if (is_main_thread()) test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_INVALID);
  lane_sync();
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RIDE, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKSPACE);
    test_check_true(ft_riding(s, 0) && ft_no_cast(s) && ft_both_count(s, board) == 1 && ft_both_count(s, broom) == 1);
    test_check_true(FT_SERVER(s, 0, FfPurse)->penya == 4000);
  }
  lane_sync();

  // L20: the cast starts on the USE; the board stays in the bag until it ends, then it is worn
  if (is_main_thread()) ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfCharacter)->level = 20, since = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  local_shared FtCastTimes t;
  t = ft_cast(s, board_at);
  if (is_main_thread()) {
    test_check_true(t.end && t.end - t.accept <= FT_RIDE_TICKS && FT_SERVER(s, 0, FfCast)->item == board);
    test_check_true(ft_riding(s, 0) && ft_both_count(s, board) == 1);
  }
  lane_sync();
  ft_run(s, FT_RIDE_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(ft_riding(s, board) && ft_both_count(s, board) == 0 && ft_no_cast(s));
    test_check_true(ff_town_flying(FT_SERVER(s, 0, FfGear)) && ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_EQUIP, board) == 1);
    since = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();

  // a second ride while one is worn: refused, the broom stays in the bag and the board stays worn
  ft_ask(s, 0, FF_REQ_USE, (u32)broom_at, 0, 0, 0);
  ft_run(s, FT_RIDE_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(ft_riding(s, board) && ft_both_count(s, broom) == 1 && ft_no_cast(s));
    test_check_true(!ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_EQUIP, broom));
    ft_hover_at(s, 6915.0f, -2788.30f, 10.0f);
  }
  lane_sync();

  // over NOWALK the takeoff is refused and the board stays worn on both sides
  ft_run(s, 10);
  if (is_main_thread()) {
    v3 at = FT_SERVER(s, 0, FfBody)->pos;
    test_check_true(flyff_world_attribute(at.x, at.z) == FF_ATTR_NOWALK);
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RIDE, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_CANNOT_EQUIP);
    test_check_true(ft_riding(s, board) && ft_both_count(s, board) == 0);
    ft_hover_at(s, 6915.0f, -2965.0f, 0.0f);
  }
  lane_sync();

  // legal land: the board returns to the bag and the ride slot empties on both sides
  ft_run(s, 10);
  if (is_main_thread()) since = FT_SERVER(s, 0, FfFeed)->seq;
  lane_sync();
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RIDE, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_CANNOT_EQUIP));
    test_check_true(ft_riding(s, 0) && ft_both_count(s, board) == 1 && !ff_town_flying(FT_SERVER(s, 0, FfGear)));
    temp_at = ft_stack(s, temp, 1);
    test_check_true(temp_at >= 0);
  }
  lane_sync();

  // a Vagrant ride: worn, then a full bag refuses its takeoff and keeps it
  ft_run(s, 10);
  t = ft_cast(s, temp_at);
  ft_run(s, FT_RIDE_TICKS + 30);
  if (is_main_thread()) {
    test_check_true(ft_riding(s, temp) && !ft_bag_count(FT_SERVER(s, 0, FfPurse), temp));
    while (ft_stack(s, broom, 1) >= 0) {}
  }
  lane_sync();
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RIDE, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(ft_last_refusal(FT_SERVER(s, 0, FfFeed)) == FF_TID_LACKSPACE && ft_riding(s, temp));
    FfPurse *u = ecs_component_get_mut(s->sw, ft_avatar(s, 0), FfPurse);
    for (u32 i = 0; i < FF_TOWN_BAG; ++i)
      if (u->item[i] == broom && (i32)i != broom_at) u->item[i] = 0, u->count[i] = 0;
    since = FT_SERVER(s, 0, FfFeed)->seq;
  }
  lane_sync();
  ft_run(s, 10);
  ft_ask(s, 0, FF_REQ_TAKE_OFF, FF_PARTS_RIDE, 0, 0, 0);
  if (is_main_thread()) {
    test_check_true(!ft_said(FT_SERVER(s, 0, FfFeed), since, FF_FEED_REFUSED, FF_TID_LACKSPACE));
    test_check_true(ft_riding(s, 0) && ft_both_count(s, temp) == 0 && ft_both_count(s, board) == 1 && ft_both_count(s, broom) == 1);
    ft_destroy(s);
  }
  lane_sync();
}
