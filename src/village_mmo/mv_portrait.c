// Unit frame and gossip portraits: a body's skinned model in its bind pose, in its own paint or its dress, drawn once round its head into a pooled texture (the editor thumbnails' path)
#include "shaders/editor_thumbnail_resolve.h"

#define MV_PORTRAIT_PX 128u
#define MV_PORTRAIT_SS 2u
#define MV_PORTRAIT_POOL 32u
#define MV_PORTRAIT_SETTLE 2u // frames a fresh instance's uploads settle before it is drawn
#define MV_PORTRAIT_DRAWS 8u  // submesh instances a body draws
#define MV_PORTRAIT_FOV 30.0f
#define MV_PORTRAIT_HDR GPU_TEXTURE_FORMAT_RGBA16F

typedef enum { MVP_FREE, MVP_WANTED, MVP_DRAWN } MvPortraitState;

typedef struct MvPortraitSlot {
  GpuRenderTarget rt;
  u32 slot, key; // the body slot and the dress key it shows
  u32 used;      // the frame it was last asked for
  u32 state, settle, draw_n;
  HzHandleT(RendererModelInstance) inst;
  HzHandleT(RendererSubMeshInstance) draws[MV_PORTRAIT_DRAWS];
  RenderView view;
} MvPortraitSlot;

struct MvPortraits {
  RendererState *r;
  AssetSystem *assets;
  MvBodies *bodies;
  MvBodyDress *dress;
  GpuRenderTarget hdr;
  RendererPassProfile profile;
  GpuPipeline resolve;
  RendererViewLighting lighting;
  MvPortraitSlot slots[MV_PORTRAIT_POOL];
  u32 frame;
};

hz_internal RendererViewLight mv_portrait_light(v3 euler_deg, v3 color, f32 lux) {
  quat q = quat_from_euler_yxz(v3_scale(euler_deg, M_PI / 180.0f));
  return (RendererViewLight){.direction = quat_rotate(q, V3_FORWARD), .color = color, .intensity = lux};
}

// the head of a body in its bind pose, in model space: between its skinning head joints' mean and the one farthest from the neck (a snout), and the reach of their vertices; false without one
hz_internal b32 mv_portrait_head(const ModelBlobAsset *m, v3 *center, f32 *radius, b32 *mixamo) {
  Array(JointBlobAsset) joints = blob_array_get(JointBlobAsset, (BlobPtr *)&m->joints);
  Array(StringBlob) names = blob_array_get(StringBlob, (BlobPtr *)&m->joint_names);
  v3 sum = V3_ZERO, base = V3_ZERO, tip = V3_ZERO;
  f32 reach = 0.0f, tip_d = -1.0f;
  u32 n = 0;
  *mixamo = false;
  for (u32 pass = 0; pass < 2u; pass++)
    for (u32 j = 0; j < joints.len && j < names.len; j++) {
      const char *jn = string_blob_get(&names.items[j]);
      if (!jn || !cstr_contains(jn, "Head") || joints.items[j].bound_radius <= 0.0f) // an end joint (HeadTop_End) moves no vertex and sits past the skull
        continue;
      m4 g = m4_inv(joints.items[j].inverse_bind_matrix);
      v3 at = {g.m[3][0], g.m[3][1], g.m[3][2]};
      i32 parent = joints.items[j].parent_index;
      const char *pn = parent >= 0 && (u32)parent < names.len ? string_blob_get(&names.items[parent]) : NULL;
      if (pass == 0u) {
        sum = v3_add(sum, at);
        reach = m_maxf(reach, joints.items[j].bound_radius * v3_length((v3){g.m[0][0], g.m[0][1], g.m[0][2]}));
        *mixamo = *mixamo || cstr_contains(jn, "mixamorig");
        if (!pn || !cstr_contains(pn, "Head"))
          base = at;
        n++;
      } else if (v3_length(v3_sub(at, base)) > tip_d) {
        tip_d = v3_length(v3_sub(at, base));
        tip = at;
      }
    }
  if (!n)
    return false;
  *center = v3_scale(v3_add(v3_scale(sum, 1.0f / (f32)n), tip), 0.5f);
  *radius = reach;
  return true;
}

// the camera on the face, a little to the body's left and above, with the head and a margin filling the frame
hz_internal void mv_portrait_frame(MvPortraitSlot *s, aabb bounds, v3 head, f32 radius, b32 mixamo) {
  f32 h = m_maxf(bounds.max.y - bounds.min.y, 0.05f);
  radius = m_clampf(radius, 0.07f * h, (mixamo ? 0.115f : 0.3f) * h); // a person's head is an eighth of its height; long hair weighted to it reaches past
  v3 dir = v3_normalize((v3){m_sinf(0.42f), 0.12f, m_cosf(0.42f)}); // a body faces +z
  head.y += 0.3f * radius; // a head joint sits at the skull's base
  f32 dist = radius * 1.05f / m_tanf(MV_PORTRAIT_FOV * M_PI / 360.0f);
  Camera cam = camera_create(&(CameraInitDesc){.pos = v3_add(head, v3_scale(dir, dist)), .target = head, .fov_degrees = MV_PORTRAIT_FOV});
  cam.near_plane = m_maxf(dist - 4.0f * radius, dist * 0.05f);
  cam.far_plane = dist + 8.0f * radius;
  u32 px = MV_PORTRAIT_PX * MV_PORTRAIT_SS;
  camera_update(&cam, px, px);
  s->view = render_view_from_camera(&cam, cam.proj, px, px, true, NULL);
}

hz_internal b32 mv_portraits_has_draws(void *user) {
  const MvPortraits *p = user;
  for (u32 i = 0; i < MV_PORTRAIT_POOL; i++)
    if (p->slots[i].state == MVP_WANTED && p->slots[i].draw_n)
      return true;
  return false;
}

// AFTER_SHADOWS: each body made ready draws into the shared HDR target, then resolves into its pool texture
hz_internal void mv_portraits_record(RendererState *r, const RendererPassCtx *ctx, void *user) {
  UNUSED(ctx);
  MvPortraits *p = user;
  if (gpu_pipeline_state(p->resolve) != GPU_PIPELINE_READY)
    return;
  u32 drawn = 0;
  for (u32 i = 0; i < MV_PORTRAIT_POOL && drawn < 2u; i++) {
    MvPortraitSlot *s = &p->slots[i];
    if (s->state != MVP_WANTED || !s->draw_n)
      continue;
    RendererDrawDesc dd = {.view = &s->view, .instances = s->draws, .count = s->draw_n, .mode = RENDERER_DRAW_LIT,
                           .view_mask = RENDERER_VIEW_MASK_THUMBNAIL, .lighting = &p->lighting};
    if (!renderer_draw_instances_ready(r, &p->profile, &dd)) {
      s->settle = 0;
      continue;
    }
    if (s->settle++ < MV_PORTRAIT_SETTLE)
      continue;
    renderer_begin_view_pass(r, &(GpuPassDesc){.render_target = p->hdr, .clear_color = {0, 0, 0, 0}, .clear_depth = DEPTH_FAR}, &p->profile);
    renderer_draw_instances(r, &dd);
    renderer_end_view_pass(r);
    GpuTexture color = gpu_get_render_target_attachment(p->hdr, 0);
    GpuTexture depth = gpu_get_render_target_depth(p->hdr);
    gpu_texture_access(color, GPU_ACCESS_SHADER_READ); // inputs reach the read layout before the pass: a transition inside it splits the pass on Vulkan
    gpu_texture_access(depth, GPU_ACCESS_SHADER_READ);
    gpu_begin_pass(&(GpuPassDesc){.render_target = s->rt, .no_clear_color = true});
    gpu_apply_pipeline(p->resolve);
    shader_editor_thumbnail_resolve_apply_bindings((ShaderEditorThumbnailResolveBindings){.color_tex = color, .depth_tex = depth});
    ShaderEditorThumbnailResolveThumbnailResolveParams params = {.supersample = MV_PORTRAIT_SS, .tonemap = 6};
    shader_editor_thumbnail_resolve_apply_params(&params);
    gpu_draw(3, 1);
    gpu_end_pass();
    // the HUD samples it inside the UI pass: reach the read layout here, a transition inside that pass splits it on Vulkan
    gpu_texture_access(gpu_get_render_target_attachment(s->rt, 0), GPU_ACCESS_SHADER_READ);
    s->state = MVP_DRAWN;
    drawn++;
  }
}

hz_internal void mv_portraits_destroy(RendererState *r, void *user) {
  MvPortraits *p = user;
  for (u32 i = 0; i < MV_PORTRAIT_POOL; i++) {
    if (handle_is_valid(HANDLE_CAST(HzHandle, p->slots[i].inst)))
      renderer_model_destroy_instance(r, p->slots[i].inst);
    if (handle_is_valid(HANDLE_CAST(HzHandle, p->slots[i].rt)))
      gpu_destroy_render_target(p->slots[i].rt);
  }
  gpu_destroy_render_target(p->hdr);
  gpu_destroy_pipeline(p->resolve);
}

// main lane, at init once the renderer exists: the targets, the resolve and the feature that draws them
hz_internal MvPortraits *mv_portraits_create(Allocator *al, RendererState *r, AssetSystem *assets, MvBodies *bodies, MvBodyDress *dress) {
  MvPortraits *p = ALLOC(al, MvPortraits);
  p->r = r; // ALLOC zeroes; a compound literal of the slots would be the whole pool on the stack
  p->assets = assets;
  p->bodies = bodies;
  p->dress = dress;
  u32 px = MV_PORTRAIT_PX * MV_PORTRAIT_SS;
  p->hdr = gpu_make_render_target(&(GpuRenderTargetDesc){.name = "mv portrait hdr", .width = px, .height = px, .color_attachment_count = 1, .formats = {MV_PORTRAIT_HDR},
                                                         .sample_count = 1, .needs_depth = true, .depth_format = GPU_DEPTH_FORMAT_D32_FLOAT, .contents_undefined = true});
  p->profile = (RendererPassProfile){.color_count = 1, .formats = {MV_PORTRAIT_HDR}, .sample_count = 1, .has_depth = true, .depth_format = GPU_DEPTH_FORMAT_D32_FLOAT};
  p->lighting = (RendererViewLighting){
      .lights = {mv_portrait_light((v3){35.0f, 200.0f, 0.0f}, (v3){1.0f, 0.95f, 0.86f}, 100000.0f), // the key from the body's left, above: a body faces +z
                 mv_portrait_light((v3){15.0f, 120.0f, 0.0f}, (v3){0.70f, 0.80f, 1.0f}, 35000.0f)},
      .light_count = 2,
      .ambient = {0.80f, 0.84f, 0.92f},
      .ambient_intensity = 15000.0f,
      .ev100 = 15.0f,
  };
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  GpuPipelineDesc *pd = ALLOC(&ta.allocator, GpuPipelineDesc);
  *pd = *shader_editor_thumbnail_resolve_pipeline_desc();
  pd->color_attachment_count = 1;
  pd->color_formats[0] = GPU_TEXTURE_FORMAT_RGBA8_SRGB;
  pd->no_depth = true;
  pd->depth_test = false;
  pd->depth_write = false;
  pd->cull_mode = GPU_CULL_NONE;
  p->resolve = gpu_make_pipeline(pd);
  tctx_temp_allocator_end(ta);
  RendererFeatureDesc fd = {.name = "mv_portraits", .user = p, .destroy = mv_portraits_destroy, .order = RENDERER_ORDER_DEFAULT};
  fd.record[RENDERER_PHASE_AFTER_SHADOWS] = mv_portraits_record;
  fd.has_draws[RENDERER_PHASE_AFTER_SHADOWS] = mv_portraits_has_draws;
  renderer_add_feature(r, &fd);
  return p;
}

// main lane, once a frame: a wanted body whose assets are resident gets its instance, dress and camera; a drawn one gives its instance back
hz_internal void mv_portraits_update(MvPortraits *p) {
  if (!p)
    return;
  p->frame++;
  for (u32 i = 0; i < MV_PORTRAIT_POOL; i++) {
    MvPortraitSlot *s = &p->slots[i];
    b32 has = handle_is_valid(HANDLE_CAST(HzHandle, s->inst));
    if (s->state == MVP_DRAWN && has) {
      renderer_model_destroy_instance(p->r, s->inst);
      s->inst = (HzHandleT(RendererModelInstance)){0};
      s->draw_n = 0;
      continue;
    }
    if (s->state != MVP_WANTED || has || !p->bodies->ready[s->slot])
      continue;
    HzHandleT(RendererMaterial) dress = {0};
    if (s->slot < MV_BODY_TOTAL) { // a walker body or a creature wears its dress; a tier body is painted as it is
      dress = mv_dress_material(p->dress, p->r, p->assets, s->slot, s->key);
      if (!handle_is_valid(HANDLE_CAST(HzHandle, dress)))
        continue;
    }
    const ModelBlobAsset *mb = asset_get(p->assets, p->bodies->model[s->slot], ModelBlobAsset);
    v3 head;
    f32 radius;
    b32 mixamo;
    if (!mb || !mv_portrait_head(mb, &head, &radius, &mixamo)) {
      s->state = MVP_DRAWN; // no head joint: the frame keeps its plain disc
      continue;
    }
    HzHandleT(RendererModel) rm = renderer_upload_model_asset_v2(p->r, p->assets, p->bodies->model[s->slot]);
    s->inst = renderer_model_instantiate(p->r, &(RendererModelInstanceDesc){.model = rm, .transform = {.rotation = quat_identity(), .scale = V3_ONE},
                                                                         .view_mask = RENDERER_VIEW_MASK_THUMBNAIL});
    if (handle_is_valid(HANDLE_CAST(HzHandle, dress)))
      renderer_model_instance_set_material(p->r, s->inst, dress);
    const RendererModelInstance *mi = renderer_model_instance(p->r, s->inst);
    s->draw_n = 0;
    if (mi && mi->lods.len) {
      const RendererModelInstanceLod *lod = &mi->lods.items[0];
      for (u32 m = 0; m < lod->mesh_instances.len; m++)
        for (u32 c = 0; c < lod->mesh_instances.items[m].children.len && s->draw_n < MV_PORTRAIT_DRAWS; c++)
          s->draws[s->draw_n++] = lod->mesh_instances.items[m].children.items[c];
    }
    if (!s->draw_n || !mi || !aabb_is_valid(mi->world_bounds)) {
      s->state = MVP_DRAWN;
      continue;
    }
    mv_portrait_frame(s, mi->world_bounds, head, radius, mixamo);
    s->settle = 0;
  }
}

// main lane, while the UI is laid out: the portrait of a body slot in a dress, or an invalid texture until it is drawn; a pool slot unseen the longest is reused
hz_internal GpuTexture mv_portrait_get(MvPortraits *p, u32 slot, u32 key) {
  GpuTexture none = {0};
  if (!p || slot >= MV_BODY_ALL)
    return none;
  for (u32 i = 0; i < MV_PORTRAIT_POOL; i++) {
    MvPortraitSlot *s = &p->slots[i];
    if (s->state == MVP_FREE || s->slot != slot || s->key != key)
      continue;
    s->used = p->frame;
    b32 done = s->state == MVP_DRAWN && !handle_is_valid(HANDLE_CAST(HzHandle, s->inst)) && s->draw_n == 0u && s->settle > 0u;
    return done ? gpu_get_render_target_attachment(s->rt, 0) : none;
  }
  u32 pick = UINT32_MAX;
  for (u32 i = 0; i < MV_PORTRAIT_POOL && (pick == UINT32_MAX || p->slots[pick].state != MVP_FREE); i++) {
    const MvPortraitSlot *s = &p->slots[i];
    b32 idle = s->state == MVP_FREE || (s->state == MVP_DRAWN && !handle_is_valid(HANDLE_CAST(HzHandle, s->inst)) && s->used + 1u < p->frame);
    if (idle && (pick == UINT32_MAX || s->state == MVP_FREE || s->used < p->slots[pick].used))
      pick = i;
  }
  if (pick == UINT32_MAX)
    return none;
  MvPortraitSlot *s = &p->slots[pick];
  if (!handle_is_valid(HANDLE_CAST(HzHandle, s->rt)))
    s->rt = gpu_make_render_target(&(GpuRenderTargetDesc){.name = "mv portrait", .width = MV_PORTRAIT_PX, .height = MV_PORTRAIT_PX, .color_attachment_count = 1,
                                                          .formats = {GPU_TEXTURE_FORMAT_RGBA8_SRGB}, .sample_count = 1});
  *s = (MvPortraitSlot){.rt = s->rt, .slot = slot, .key = key, .used = p->frame, .state = MVP_WANTED};
  return none;
}

// the body a player wears: the hero of its sex
hz_internal GpuTexture mv_portrait_player(MvPortraits *p, b32 female) { return mv_portrait_get(p, MV_TIER_SLOT(female ? MVT_HERO_F : MVT_HERO_M), 0u); }

// the body an NPC wears, as the crowd dresses it (mv_npc_collect)
hz_internal GpuTexture mv_portrait_npc(MvPortraits *p, u32 id) {
  if (!p)
    return (GpuTexture){0};
  id %= MV_NPC_COUNT;
  const MvNpcRow *row = &mv_npcs[id];
  u32 class_id, female;
  MvAppearance ap = mv_npc_appearance(row, &class_id, &female);
  if (row->kind == MV_NPC_HORSE)
    return mv_portrait_get(p, MV_SLOT_HORSE, MV_FAMILIES + (row->look & 1u));
  if (mv_npc_tier[id] != MVT_NONE)
    return mv_portrait_get(p, MV_TIER_SLOT(mv_npc_tier[id]), 0u);
  return mv_portrait_get(p, mv_body_slot(class_id, female), (u32)ap.vest | (u32)ap.legs << 8 | (u32)ap.skin << 16 | (u32)ap.sleeve << 24);
}

// the body a mob family wears, in its family's tint
hz_internal GpuTexture mv_portrait_mob(MvPortraits *p, u32 family) {
  u32 slot = mv_creature_slot(family);
  return slot == UINT32_MAX ? (GpuTexture){0} : mv_portrait_get(p, slot, family);
}

