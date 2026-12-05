#include "ff_frame_fixture.h"

static b32 ft_stage_draw_ready(FfPickScene scene, const FfDraw *d) {
  if (!asset_is_ready(scene.assets,d->model)) return false;
  const EcsModelInstance *m = ecs_component_get(scene.ecs,d->entity,EcsModelInstance);
  const EcsSubMeshInstance *p = ecs_component_get(scene.ecs,d->entity,EcsSubMeshInstance);
  return (m && renderer_model_instance(scene.renderer,m->instance)) ||
         (p && renderer_submesh_instance(scene.renderer,p->instance));
}

static b32 ft_stage_cursor(FlyffRuntime *s, const FfPlayMob *mob, AppMemory *memory, v2 *cursor) {
  const FfModelInstance *m = &mob->model;
  const FfBindingDef *binding = ff_model_lookup(ff_player_type,mob->spec->id);
  if (!binding || !m->count || !m->pick_box || m->pick_box != binding->pick_box) return false;
  const FfDraw *draw = m->draws;
  FfPickInstance instance;
  if (!draw->def || !ff_draw_pick_instance(s->ecs,s->renderer,draw->entity,&instance)) return false;
  ModelBlobAsset *blob = asset_get(s->assets,draw->model,ModelBlobAsset);
  Array(MeshBlobAsset) meshes = blob_array_get(MeshBlobAsset,&blob->meshes);
  u32 vertices = 0;
  for (u32 i=0; i<meshes.len; ++i) {
    Array(SubMeshBlobAsset) parts = blob_array_get(SubMeshBlobAsset,&meshes.items[i].submeshes);
    for (u32 j=0; j<parts.len; ++j) vertices += parts.items[j].vertex_count;
  }
  if (vertices <= 3) return false;
  v3 centre = m4_mulv3(m4_from_transform(instance.transform),v3_lerp(m->pick_box->min,m->pick_box->max,.5f),1);
  f32 pixel[2];
  camera_project_to_screen(s->camera.view_proj,(vec3){centre.x,centre.y,centre.z},
                           memory->canvas_width,memory->canvas_height,pixel);
  *cursor = (v2){pixel[0],pixel[1]};
  return true;
}

static void ft_stage_frame(FlyffRuntime *s, AppMemory *m, AppInputEvents events) {
  m->input_events = events;
  m->total_time += m->dt;
  ff_play_frame(s,m);
}

static void ft_stage_mover_clicks(FfPickScene scene, FfPlayMob *mobs, v3 feet, const Camera *camera) {
  TempAllocator temp = tctx_temp_allocator_begin(NULL);
  FlyffRuntime *s = ft_frame_runtime(&temp.allocator);
  s->ecs = scene.ecs;
  s->assets = scene.assets;
  s->renderer = scene.renderer;
  s->play.mobs = mobs;
  s->play.count = 2;
  s->focus = s->play.position = feet;
  s->motion = ff_motion_start(feet,0);
  s->camera = *camera;
  AppMemory m = {.canvas_width=1024,.canvas_height=768,.dt=FF_STEP_SECONDS};
  camera_update(&s->camera,m.canvas_width,m.canvas_height);
  v2 first, second;
  b32 visible = ft_stage_cursor(s,mobs,&m,&first) && ft_stage_cursor(s,mobs+1,&m,&second);
  test_check_true(visible);
  if (visible) {
    const AppInputEvent click = {.type=INPUT_EVENT_KEYDOWN,.key={MOUSE_LEFT}},
                        release = {.type=INPUT_EVENT_KEYUP,.key={MOUSE_LEFT}},
                        w = {.type=INPUT_EVENT_KEYDOWN,.key={KEY_W}}, up = {.type=INPUT_EVENT_KEYUP,.key={KEY_W}};
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=first.x,.mouse_y=first.y,.len=1,.events={click}});
    test_check_true(s->play.target == 0 && s->interact.mode == FF_INTERACT_PRESSED && s->interact.mob_serial == mobs[0].serial);
    // WndWorld.cpp:6892-6917,7736-7740: W before a selected-mob click rearms auto; W after it cancels.
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=first.x,.mouse_y=first.y,.len=4,.events={release,w,up,click}});
    test_check_true(s->interact.mode == FF_INTERACT_AUTO && s->interact.mob_serial == mobs[0].serial);
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=first.x,.mouse_y=first.y,.len=4,.events={release,click,w,up}});
    test_check_true(s->interact.mode == FF_INTERACT_IDLE && s->play.target == 0);
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=first.x,.mouse_y=first.y,.len=2,.events={release,click}});
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=second.x,.mouse_y=second.y,.len=2,.events={release,click}});
    test_check_true(s->interact.mode == FF_INTERACT_AUTO && s->interact.has_next && s->interact.next == 1);
    ft_stage_frame(s,&m,(AppInputEvents){.mouse_x=second.x,.mouse_y=second.y,.len=1,.events={w}});
    test_check_true(s->interact.mode == FF_INTERACT_IDLE && s->play.target == 0 && s->interact.has_next &&
                    s->interact.next_serial == mobs[1].serial);
  }
  tctx_temp_allocator_end(temp);
}

void test_ff_stage_mover_dispatch(void) {
  local_shared FfPickScene scene;
  local_shared FfPlayMob *mobs;
  local_shared b32 ready, stop;
  v3 feet = ff_play_start;
  AppMemory memory = {.canvas_width=test_ctx()->gfx.width,.canvas_height=test_ctx()->gfx.height};
  if (is_main_thread()) {
    scene = ft_pick_scene_open(&memory);
    mobs = ALLOC_ARRAY(&scene.assets->allocator,FfPlayMob,2);
    const FfMobSpec *spec = NULL;
    for (u32 i=0; i<FF_MOB_SPEC_COUNT; ++i)
      if (cstr_equal(ff_mob_specs[i].name,"Small Aibatt")) spec = &ff_mob_specs[i];
    ready = false;
    stop = !spec;
    test_check_true(spec != NULL);
    for (u32 i=0; i<2 && !stop; ++i) {
      v3 pos = v3_add(feet,(v3){i ? 2.f : -2.f,0,-2});
      mobs[i] = (FfPlayMob){.spec=spec,.name=(CString)spec->name,.pos=pos,.hp=spec->hp,.max_hp=spec->hp,
                              .level=spec->level,.state=FF_MOB_IDLE,.serial=i+1};
      Transform tr = {.position=pos,.rotation=quat_identity(),.scale=v3_scale(V3_ONE,spec->scale)};
      stop = !ff_model_spawn_binding(scene.ecs,scene.assets,ff_player_type,spec->id,-1,tr,&mobs[i].model);
      test_check_true(!stop);
    }
  }
  lane_sync();
  u64 start = os_time_now();
  while (!stop) {
    ft_pick_scene_load(scene);
    if (is_main_thread()) {
      ready = true;
      for (u32 i=0; i<2; ++i) {
        for (u32 j=0; j<mobs[i].model.count; ++j) {
          FfDraw *d = &mobs[i].model.draws[j];
          if (asset_get_state(scene.assets,HANDLE_CAST(AssetHandle,d->model)) == ASSET_STATE_FAILED) stop = true;
          ready = ready && ft_stage_draw_ready(scene,d);
        }
      }
      stop = stop || ready || os_ticks_to_ms(os_time_diff(os_time_now(),start)) > 10000;
    }
    lane_sync();
  }
  if (is_main_thread()) test_check_true(ready);
  if (ready) {
    Camera camera = camera_create(&(CameraInitDesc){.pos=v3_add(feet,(v3){0,3,12}),
        .target=ff_camera_target(feet),.fov_degrees=FF_CAMERA_FOV});
    camera_update(&camera,memory.canvas_width,memory.canvas_height);
    if (is_main_thread()) test_renderer_begin_frame(scene.renderer);
    lane_sync();
    renderer_update(scene.renderer,&(RendererBeginFrameDesc){.camera=&camera});
    if (is_main_thread()) {
      test_renderer_end_frame(scene.renderer);
      ft_stage_mover_clicks(scene,mobs,feet,&camera);
    }
    lane_sync();
  }
  if (is_main_thread()) {
    for (u32 i=0; i<2; ++i) ff_model_release(scene.ecs,scene.assets,&mobs[i].model);
    ALLOC_FREE(&scene.assets->allocator,mobs);
    ft_pick_scene_close(scene);
  }
  lane_sync();
}
