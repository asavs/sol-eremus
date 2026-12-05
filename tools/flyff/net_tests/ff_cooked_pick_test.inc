#ifndef HZ_TEST_LOGIC_ONLY
#include "ecs/ecs_assets/ecs_assets.h"
#include "ecs/transform/ecs_transform.h"
#include "flyff/click_dispatch.h"
#include "flyff/runtime.h"

enum { FT_RAIL, FT_NPC, FT_MOB_BEHIND, FT_MOB_AHEAD, FT_PICK_COUNT };

static Transform ft_click_transform(v3 position, u32 which) {
  Transform tr = {.position = position, .rotation = quat_identity(), .scale = V3_ONE};
  if (which == FT_RAIL) {
    tr.position.y += 6;
    tr.scale = (v3){2,3,2};
  } else if (which == FT_NPC) tr.rotation = quat_rotate_y(M_PI/4);
  else if (which == FT_MOB_BEHIND) tr.position.y -= 3;
  else if (which == FT_MOB_AHEAD) tr.position.y += 3;
  return tr;
}

static void ft_click_cases(FfPickScene scene, FfModelInstance *models, b32 culled) {
  const FfNpc *npc = &ff_npcs[0];
  TempAllocator temp = tctx_temp_allocator_begin(NULL);
  FlyffPlacement *placements = ALLOC_ARRAY(&temp.allocator, FlyffPlacement, 2);
  aabb box = {.min={-2,.5f,-2}, .max={8,1.5f,2}};
  placements[FT_RAIL] = (FlyffPlacement){.transform=ft_click_transform(npc->position,FT_RAIL),
                                          .top_pick=true,.pick_box=&box};
  placements[FT_NPC] = (FlyffPlacement){.type_id=npc->type_id,.index=npc->index,
                                         .transform=ft_click_transform(npc->position,FT_NPC)};
  FlyffTile tile = {.placements=placements,.count=2};
  FlyffWorldState field = {0};
  field.slots[0] = (FlyffTileSlot){.tile=&tile,.objects=models,.spawned=2};
  FfPlayMob mob = {.hp=1,.serial=791,.state=FF_MOB_IDLE,.spec=&ff_mob_specs[0]};
  FfPlay p = {.hp=1,.remote=true,.target=-1,.request_slot=-1,.mobs=&mob};
  FfInteraction interaction = {0};
  FfMotion motion = ff_motion_start(npc->position,0);
  v3 origin = v3_add(npc->position,(v3){0,20,0}), down = {0,-1,0};
  FfMotionInput keys = {0};
  if (!culled) {
    FfClickResult hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
    test_check_true(hit.kind == FF_CLICK_NPC && hit.npc == 0 && !motion.has_dest);
    // Model.cpp:104–142 tests the rotated model box, not its world-axis-aligned envelope.
    const EcsSubMeshInstance *e = ecs_component_get(scene.ecs,models[FT_NPC].draws->entity,EcsSubMeshInstance);
    const RendererSubMeshInstance *sub = renderer_submesh_instance(scene.renderer,e->instance);
    v3 corner = v3_add(npc->position,(v3){2,20,5.8f}), ray = {0,-1,-.2f};
    test_check_true(m_absf(ff_interact_box(sub->world_bounds,corner,ray,FF_CAMERA_FAR)-18.5f) < .001f);
    v3 rail = ray_at(corner,ray,10.25f);
    FfMotion walk = ff_motion_start(npc->position,0);
    hit = ff_dispatch_click(&p,&interaction,&walk,keys,&field,&scene,corner,ray,FF_CAMERA_FAR);
    test_check_true(hit.kind == FF_CLICK_WALK && hit.npc == -1 && walk.has_dest);
    test_check_true(v3_distancesq(rail,hit.point) < .000001f && v3_distancesq(rail,walk.dest) < .000001f);
    p.count = 1;
    mob.model = models[FT_MOB_BEHIND];
    mob.pos = ft_click_transform(npc->position,FT_MOB_BEHIND).position;
    hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
    test_check_true(hit.kind == FF_CLICK_NPC && hit.npc == 0 && p.target == -1);
    mob.model = models[FT_MOB_AHEAD];
    mob.pos = ft_click_transform(npc->position,FT_MOB_AHEAD).position;
    hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
    test_check_true(hit.kind == FF_CLICK_MOB && p.target == 0 && interaction.mode == FF_INTERACT_PRESSED);
    test_check_true(interaction.mob_serial == mob.serial && !motion.has_dest);
    FlyffRuntime *s = ALLOC(&temp.allocator,FlyffRuntime);
    s->field = field;
    s->play = p;
    s->interact = interaction;
    s->motion = motion;
    s->camera = *scene.camera;
    s->ecs = scene.ecs;
    s->assets = scene.assets;
    s->renderer = scene.renderer;
    s->focus = mob.pos;
    s->camera.pos = v3_add(ff_camera_target(s->focus),(v3){0,20,1});
    const AppInputEvent w = {.type=INPUT_EVENT_KEYDOWN,.key={KEY_W}}, up = {.type=INPUT_EVENT_KEYUP,.key={KEY_W}},
                        click = {.type=INPUT_EVENT_KEYDOWN,.key={MOUSE_LEFT}}, release = {.type=INPUT_EVENT_KEYUP,.key={MOUSE_LEFT}};
    AppMemory memory = {.canvas_width=1024,.canvas_height=768,
                        .input_events={.mouse_x=512,.mouse_y=384,.len=3,.events={w,up,click}}};
    input_update(&s->input,&memory.input_events,0);
    ff_world_frame_inputs(s,&memory,false);
    test_check_true(s->interact.mode == FF_INTERACT_AUTO && s->interact.mob_serial == mob.serial);
    memory.input_events = (AppInputEvents){.mouse_x=512,.mouse_y=384,.len=4,.events={release,click,w,up}};
    input_update(&s->input,&memory.input_events,.016f);
    ff_world_frame_inputs(s,&memory,false);
    test_check_true(s->interact.mode != FF_INTERACT_AUTO && s->play.target == 0);
  }
  p.count = 0;
  field.slots[0].spawned = 1;
  FfClickResult hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
  if (culled) {
    test_check_true(hit.kind == FF_CLICK_MISS && !motion.has_dest);
  } else {
    // At local x=0 the sloped triangle is y=1, not its bounds' top (1.5).
    v3 expect = v3_add(npc->position,(v3){0,6+3*1,0});
    test_check_true(hit.kind == FF_CLICK_WALK && motion.has_dest);
    test_check_true(v3_distancesq(expect,hit.point) < .0001f && v3_distancesq(expect,motion.dest) < .0001f);
    origin.x += 3.9f;
    origin.z -= 3;
    motion.has_dest = false;
    hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
    test_check_true(hit.kind == FF_CLICK_MISS && !motion.has_dest);
  }
  // A one-primitive model has an EcsSubMeshInstance, not an EcsModelInstance.
  placements[FT_RAIL].transform = ft_click_transform(npc->position,FT_NPC);
  box.max.x = 2;
  field.slots[0].objects = &models[FT_NPC];
  motion.has_dest = false;
  origin = v3_add(npc->position,(v3){0,20,0});
  hit = ff_dispatch_click(&p,&interaction,&motion,keys,&field,&scene,origin,down,FF_CAMERA_FAR);
  if (culled) test_check_true(hit.kind == FF_CLICK_MISS && !motion.has_dest);
  else {
    v3 expect = v3_add(npc->position,V3_UP);
    test_check_true(hit.kind == FF_CLICK_WALK && motion.has_dest && v3_distancesq(expect,motion.dest) < .0001f);
  }
  tctx_temp_allocator_end(temp);
}

static FfPickScene ft_pick_scene_open(AppMemory *memory) {
  FfPickScene scene = {.ecs=ecs_world_create()};
  ecs_resource_set_ref(scene.ecs,AppMemory,memory);
  ecs_assets_init(scene.ecs,NULL);
  ecs_transform_init(scene.ecs,NULL);
  ecs_renderer_init(scene.ecs,&(RendererInitDesc){.sample_count=1,.pool_growth_mode=1,
      .output_target=test_ctx()->gfx.rt,.output_width=memory->canvas_width,.output_height=memory->canvas_height});
  scene.assets = ecs_resource_get_mut(scene.ecs,AssetSystem);
  scene.renderer = ecs_resource_get_mut(scene.ecs,RendererState);
  return scene;
}

static void ft_pick_scene_close(FfPickScene scene) {
  ecs_world_destroy(scene.ecs);
  renderer_destroy(scene.renderer);
  asset_system_destroy(scene.assets);
}

static void ft_pick_scene_load(FfPickScene scene) {
  if (is_main_thread()) {
    ecs_transform_schedule(scene.ecs);
    ecs_renderer_schedule(scene.ecs);
  }
  lane_sync();
  test_ecs_flush(scene.ecs,1.f/60);
}

void test_ff_ground_cooked_dispatch(void) {
  local_shared FfPickScene scene;
  local_shared FfModelInstance *models;
  local_shared b32 ready, stop;
  const aabb face_box = {.min={-2,.5f,-2}, .max={2,1.5f,2}};
  AppMemory memory = {.canvas_width=test_ctx()->gfx.width,.canvas_height=test_ctx()->gfx.height};
  if (is_main_thread()) {
    scene = ft_pick_scene_open(&memory);
    models = ALLOC_ARRAY(&scene.assets->allocator,FfModelInstance,FT_PICK_COUNT);
    ready = stop = false;
    for (u32 i=0; i<FT_PICK_COUNT; ++i) {
      CString key = i == FT_RAIL ? "flyff-test/click-rail.gltf" : "flyff-test/click-face.gltf";
      b32 spawned = ff_model_spawn_asset(scene.ecs,scene.assets,key,
                                         ft_click_transform(ff_npcs[0].position,i),&models[i]);
      test_check_true(spawned);
      if (i != FT_RAIL) models[i].pick_box = &face_box;
      if (!spawned) stop = true;
    }
  }
  lane_sync();
  u64 start = os_time_now();
  while (!stop) {
    ft_pick_scene_load(scene);
    if (is_main_thread()) {
      ready = true;
      for (u32 i=0; i<FT_PICK_COUNT; ++i) {
        FfDraw *d = models[i].draws;
        if (asset_get_state(scene.assets,HANDLE_CAST(AssetHandle,d->model)) == ASSET_STATE_FAILED) stop = true;
        if (i == FT_RAIL) {
          const EcsModelInstance *e = ecs_component_get(scene.ecs,d->entity,EcsModelInstance);
          ready = ready && e && renderer_model_instance(scene.renderer,e->instance);
        } else {
          const EcsSubMeshInstance *e = ecs_component_get(scene.ecs,d->entity,EcsSubMeshInstance);
          ready = ready && e && renderer_submesh_instance(scene.renderer,e->instance);
        }
      }
      stop = stop || ready || os_ticks_to_ms(os_time_diff(os_time_now(),start)) > 10000;
    }
    lane_sync();
  }
  if (is_main_thread()) test_check_true(ready);
  if (ready) {
    Camera camera = camera_create(&(CameraInitDesc){.pos=v3_add(ff_npcs[0].position,(v3){0,60,12}),
                                                     .target=ff_npcs[0].position});
    camera_update(&camera,memory.canvas_width,memory.canvas_height);
    if (is_main_thread()) scene.camera = &camera;
    for (u32 frame=0; frame<2; ++frame) {
      if (is_main_thread()) {
        const EcsModelInstance *e = ecs_component_get(scene.ecs,models[FT_RAIL].draws->entity,EcsModelInstance);
        const EcsSubMeshInstance *single = ecs_component_get(scene.ecs,models[FT_NPC].draws->entity,EcsSubMeshInstance);
        renderer_model_instance_set_cull_coverage(scene.renderer,e->instance,frame ? 1.f : 0.f);
        renderer_submesh_instance_set_view_mask(scene.renderer,single->instance,
            frame ? ECS_RENDERER_VIEW_MASK_ATTACHED : RENDERER_VIEW_MASK_MAIN);
        test_renderer_begin_frame(scene.renderer);
      }
      lane_sync();
      renderer_update(scene.renderer,&(RendererBeginFrameDesc){.camera=&camera});
      if (is_main_thread()) {
        test_renderer_end_frame(scene.renderer);
        const EcsModelInstance *e = ecs_component_get(scene.ecs,models[FT_RAIL].draws->entity,EcsModelInstance);
        const RendererModelInstance *mi = renderer_model_instance(scene.renderer,e->instance);
        test_check_true(renderer_model_instance_culled(mi) == (frame != 0));
        ft_click_cases(scene,models,frame != 0);
      }
      lane_sync();
    }
  }
  if (is_main_thread()) {
    for (u32 i=0; i<FT_PICK_COUNT; ++i) ff_model_release(scene.ecs,scene.assets,&models[i]);
    ALLOC_FREE(&scene.assets->allocator,models);
    ft_pick_scene_close(scene);
  }
  lane_sync();
}
#include "ff_stage_mover_test.inc"
#endif
