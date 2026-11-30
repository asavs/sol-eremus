// The crowd draw's main-lane half: the instance batches, the view each frame starts from, the submit and the NPC figures (the systems in mv_crowd_track.c are renderer-free)

hz_internal void mv_crowd_draw_init(MvCrowdDraw *c, ArenaAllocator *arena) {
  Allocator al = make_arena_allocator(arena);
  c->listed = ALLOC_ARRAY_NO_ZERO(&al, MvNearEntry, MV_NEAR_MAX);
  c->wolves = ALLOC_ARRAY_NO_ZERO(&al, MvMobEntry, MV_SPAWN_COUNT);
  c->npcs = ALLOC_ARRAY_NO_ZERO(&al, MvMobEntry, MV_NPC_COUNT);
  c->dress = ALLOC_ARRAY_NO_ZERO(&al, MvDressReq, MV_BODY_MAX);
  for (u32 k = 0; k < MC_KINDS; k++)
    c->buf[k] = ALLOC_ARRAY_NO_ZERO(&al, Transform, MV_CROWD_CAP);
  for (u32 w = 0; w < MVW_COUNT; w++)
    c->wp_buf[w] = ALLOC_ARRAY_NO_ZERO(&al, Transform, MV_WEAPON_CAP);
}

// a material asset as a renderer material: the shared base for its instances
hz_internal HzHandleT(RendererMaterial) mv_asset_material(RendererState *r, const AssetSystem *assets, HzHandleT(MaterialBlobAsset) h) {
  HzHandleT(RendererMaterial) m = renderer_material_for_asset(r, h);
  if (!handle_is_valid(HANDLE_CAST(HzHandle, m))) {
    MaterialBlobAsset *blob = asset_get(assets, h, MaterialBlobAsset);
    if (!blob)
      return m;
    m = renderer_create_material_from_asset(r, assets, blob);
    renderer_material_set_source_asset_rev(r, m, h, asset_revision(assets, h));
    renderer_material_cache_asset(r, h, m);
  }
  return m;
}

hz_global const char *const mv_weapon_paths[MVW_COUNT] = {"village_mmo/weapons/sword", "village_mmo/weapons/shield", "village_mmo/weapons/staff"};

// main lane, every frame: loads the weapon props and makes their batches once resident; a batch draws the prop's own lit material
hz_internal void mv_weapons_update(MvCrowdDraw *c, RendererState *r, AssetSystem *assets) {
  if (c->wp_ready)
    return;
  b32 ok = true;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 w = 0; w < MVW_COUNT; w++) {
    if (!c->wp_loaded) {
      c->wp_model[w] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "%.glb", fmt_cstr(mv_weapon_paths[w])).value);
      c->wp_mat[w] = asset_load(MaterialBlobAsset, assets, .path = str_format(&ta.allocator, "%_mat.hzt", fmt_cstr(mv_weapon_paths[w])).value);
    }
    ok = ok && asset_is_ready(assets, c->wp_model[w]) && asset_is_ready(assets, c->wp_mat[w]);
  }
  tctx_temp_allocator_end(ta);
  c->wp_loaded = true;
  if (!ok)
    return;
  for (u32 w = 0; w < MVW_COUNT; w++) {
    const RendererModel *rm = renderer_model(r, renderer_upload_model_asset(r, assets, c->wp_model[w]));
    c->wp_batch[w] = renderer_instance_batch_create(r, &(RendererInstanceBatchDesc){.submesh = rm->meshes.items[0].submeshes.items[0], .material = mv_asset_material(r, assets, c->wp_mat[w]), .capacity = MV_WEAPON_CAP, .casts_shadow = true});
  }
  c->wp_ready = true;
}

// the level-of-detail mesh of each body slot under assets/village_mmo/lod
hz_global const char *const mv_lod_names[MV_BODY_TOTAL] = {"warrior_m", "mage_m", "warrior_f", "mage_f", "wolf", "boar", "spider", "kobold", "fishfolk", "rabbit", "chicken", "deer", "sheep", "cow", "horse", "cat"};

// the body slot a crowd kind draws the mesh of
hz_internal u32 mv_crowd_kind_slot(u32 k) {
  if (k < MC_MOB)
    return k / CL_COUNT;
  u32 key = k - MC_MOB, s = key < MV_FAMILIES ? mv_creature_slot(key) : MV_SLOT_HORSE;
  return s == UINT32_MAX ? MV_BODY_SLOTS : s;
}

// main lane, every frame: loads the level-of-detail meshes and materials, and once they are all resident makes one batch per kind (a body slot by vest colour, a creature by coat)
hz_internal void mv_crowd_lod_update(MvCrowdDraw *c, RendererState *r, AssetSystem *assets) {
  if (c->lod_ready)
    return;
  if (!c->lod_loaded) {
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    for (u32 s = 0; s < MV_BODY_TOTAL; s++) {
      String stem = str_format(&ta.allocator, "village_mmo/lod/%", fmt_cstr(mv_lod_names[s]));
      c->lod_model[s] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "%.glb", fmt_str(stem)).value);
      c->lod_mat[s] = asset_load(MaterialBlobAsset, assets, .path = str_format(&ta.allocator, "%_lod_mat.hzt", fmt_str(stem)).value);
    }
    tctx_temp_allocator_end(ta);
    c->lod_loaded = true;
    return;
  }
  for (u32 s = 0; s < MV_BODY_TOTAL; s++)
    if (!asset_is_ready(assets, c->lod_model[s]) || !asset_is_ready(assets, c->lod_mat[s]))
      return;
  HzHandleT(RendererSubMesh) mesh[MV_BODY_TOTAL];
  HzHandleT(RendererMaterial) base[MV_BODY_TOTAL];
  for (u32 s = 0; s < MV_BODY_TOTAL; s++) {
    const RendererModel *rm = renderer_model(r, renderer_upload_model_asset(r, assets, c->lod_model[s]));
    mesh[s] = rm->meshes.items[0].submeshes.items[0];
    base[s] = mv_asset_material(r, assets, c->lod_mat[s]);
  }
  for (u32 k = 0; k < MC_KINDS; k++) {
    u32 s = mv_crowd_kind_slot(k);
    HzHandleT(RendererMaterial) m = renderer_create_material_instance(r, base[s]);
    if (k < MC_MOB) {
      ColorF32 vest = mv_cloth_col[k % CL_COUNT];
      material_set_color4(r, m, "cloth_a", vest);
      material_set_color4(r, m, "cloth_b", mv_cloth_col[CL_PANTS]);
      material_set_color4(r, m, "cloth_c", vest);
      material_set_color4(r, m, "skin_tint", mv_skin_col[1]);
    } else {
      v3 tn = mv_creature_tint[k - MC_MOB];
      material_set_color4(r, m, "color", (ColorF32){tn.x, tn.y, tn.z, 1.0f});
    }
    c->batch[k] = renderer_instance_batch_create(r, &(RendererInstanceBatchDesc){.submesh = mesh[s], .material = m, .capacity = MV_CROWD_CAP});
  }
  c->lod_ready = true;
}

// main lane, before the frame's systems: the crowd view for this frame, the buffers emptied
hz_internal void mv_crowd_begin(MvApp *a, f32 now, f32 dt, b32 hide_own, u32 canvas_w, u32 canvas_h) {
  MvCrowdDraw *c = a->crowd;
  Camera *cam = ecs_query_get_singleton(Camera, a->camera_query);
  if (!cam)
    return;
  camera_update(cam, canvas_w, canvas_h);
  if (!c->figures.buf[0]) {
    Allocator al = make_arena_allocator(a->arena);
    ff_figures_init(&c->figures, ecs_resource_get_mut(a->world, RendererState), &al);
  }
  mem_set(c->figures.n, 0, sizeof(c->figures.n));
  mv_bodies_update(a->bodies, ecs_resource_get_mut(a->world, AssetSystem));
  mv_crowd_lod_update(c, ecs_resource_get_mut(a->world, RendererState), ecs_resource_get_mut(a->world, AssetSystem));
  mv_weapons_update(c, ecs_resource_get_mut(a->world, RendererState), ecs_resource_get_mut(a->world, AssetSystem));
  mem_set(c->wp_count, 0, sizeof(c->wp_count));
  MvCrowdView *v = ecs_resource_get_mut(a->world, MvCrowdView);
  Frustum fr;
  frustum_planes(cam->view_proj, fr.planes);
  mem_cpy(v->planes, fr.planes, sizeof(v->planes));
  v->draw = c;
  v->bodies = a->bodies;
  v->pool = a->pool;
  v->nc = a->net ? netcode_client(a->net) : NULL;
  v->eye = cam->pos;
  v->hero = a->own_entity && ecs_entity_is_alive(a->world, a->own_entity) ? a->own_last : cam->pos; // the bodies' radius is the hero's, wherever the camera swings
  v->now = now;
  v->dt = dt;
  v->frame++;
  v->hide_own = hide_own;
  mem_set(v->drawn, 0, sizeof(v->drawn));
  v->sev = &a->snd->sev;
  mem_set(c->count, 0, sizeof(c->count));
  c->near_n = 0;
  c->wolf_n = 0;
  c->npc_n = 0;
  c->dress_n = 0;
  v->terrain = a->terrain;
  v->draw_tick = a->draw_tick;
  v->draw_frac = a->draw_frac;
}

// main lane, once the frame's flush has run: the buffers the systems filled go to the renderer
hz_internal void mv_crowd_submit(MvApp *a, RendererState *r) {
  MvCrowdDraw *c = a->crowd;
  for (u32 s = 0; s < FF_FIG_COUNT && c->figures.buf[0]; s++) {
    u32 n = c->figures.n[s] < MV_SPAWN_COUNT ? c->figures.n[s] : MV_SPAWN_COUNT;
    if (n)
      renderer_instance_batch_write(r, c->figures.batch[s], 0, c->figures.buf[s], n);
    renderer_instance_batch_submit(r, c->figures.batch[s], n);
  }
  for (u32 k = 0; k < MC_KINDS && c->lod_ready; k++) {
    u32 n = c->count[k] < MV_CROWD_CAP ? c->count[k] : MV_CROWD_CAP;
    renderer_instance_batch_write(r, c->batch[k], 0, c->buf[k], n);
    renderer_instance_batch_submit(r, c->batch[k], n);
  }
  for (u32 w = 0; w < MVW_COUNT && c->wp_ready; w++) {
    u32 n = c->wp_count[w] < MV_WEAPON_CAP ? c->wp_count[w] : MV_WEAPON_CAP;
    renderer_instance_batch_write(r, c->wp_batch[w], 0, c->wp_buf[w], n);
    renderer_instance_batch_submit(r, c->wp_batch[w], n);
  }
}

// main lane: the NPCs the collect system listed that have no skinned body, as their level-of-detail mesh
hz_internal void mv_draw_npcs(MvApp *a) {
  MvPut put = {.d = a->crowd};
  for (u32 k = 0; k < put.d->npc_n && k < MV_NPC_COUNT; k++) {
    const MvMobEntry *n = &put.d->npcs[k];
    if (n->skinned)
      continue;
    if (n->kind == MV_NPC_HORSE) {
      mv_crowd_lod_mob(&put, MV_FAMILIES + (n->look & 1u), n->pos, n->yaw, 1.3f, false, n->moving, n->phase);
      continue;
    }
    u32 class_id, female;
    MvAppearance ap = mv_npc_appearance(&mv_npcs[n->id % MV_NPC_COUNT], &class_id, &female);
    v4 trig = {m_sinf(n->yaw), m_cosf(n->yaw), m_sinf(0.5f * n->yaw), m_cosf(0.5f * n->yaw)};
    mv_crowd_lod(&put, n->pos, trig, &ap, class_id, MV_STATE_NONE, n->moving ? 2.0f : 0.0f, n->phase, 1.0f);
  }
}

// main lane, after the flush: a skinned body's right hand in world space, from the pose that flush evaluated
hz_internal b32 mv_hand(EcsWorld *w, EcsEntity e, u32 joint, v3 *pos, quat *rot, f32 *scale) {
  const EcsSkinnedModel *sk = joint == UINT32_MAX ? NULL : ecs_component_get(w, e, EcsSkinnedModel);
  const WorldTransform *xf = ecs_entity_exists(w, e) ? ecs_component_get(w, e, WorldTransform) : NULL;
  if (!sk || !xf || !sk->bone_globals || joint >= sk->joint_count)
    return false;
  m4 world = m4_mul(m4_trs(xf->position, xf->rotation, xf->scale), sk->bone_globals[joint]), r;
  v4 t;
  v3 s;
  m4_decompose(world, &t, &r, &s);
  m3 r3 = {{{r.m[0][0], r.m[0][1], r.m[0][2]}, {r.m[1][0], r.m[1][1], r.m[1][2]}, {r.m[2][0], r.m[2][1], r.m[2][2]}}};
  *pos = (v3){t.x, t.y, t.z};
  *rot = quat_from_m3(r3);
  *scale = s.y;
  return true;
}

// a prop held at a hand joint: the prop's up axis lies along the hand's x axis (thumb side) leaned by lean toward the fingers, its origin at the grip a little along the fingers
hz_internal void mv_prop_put(MvCrowdDraw *c, u32 w, v3 hp, quat hr, f32 sc, f32 lean, f32 grip) {
  u32 k = c->wp_count[w]++;
  if (k >= MV_WEAPON_CAP)
    return;
  quat q = quat_mul(hr, quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, lean - 0.5f * M_PI));
  c->wp_buf[w][k] = (Transform){.position = v3_add(hp, quat_rotate(hr, (v3){0.0f, grip * sc, 0.0f})), .rotation = q, .scale = (v3){sc, sc, sc}};
}

#define MV_SHIELD_ALONG 0.6f // the strap's place from the elbow to the wrist
#define MV_SHIELD_OFF 0.06f  // the forearm's half thickness: the shield's back rests on it
// a shield strapped to the left forearm: 60% from elbow to wrist, its face (+z) out along the back of the arm (the side the knuckles' back faces), its up (+y) along the
// forearm; the back of the arm comes from the joints themselves each frame (elbow to wrist across index to little finger), so no skeleton's axes need calibrating
hz_internal void mv_shield_put(MvCrowdDraw *c, v3 elbow, v3 wrist, v3 index, v3 pinky, f32 sc) {
  v3 along = v3_sub(wrist, elbow);
  f32 len = v3_length(along);
  v3 back = v3_cross(along, v3_sub(pinky, index));
  f32 bl = v3_length(back);
  if (len < 1.0e-4f || bl < 1.0e-6f)
    return;
  u32 k = c->wp_count[MVW_SHIELD]++;
  if (k >= MV_WEAPON_CAP)
    return;
  v3 y = v3_scale(along, 1.0f / len), z = v3_scale(back, 1.0f / bl);
  z = v3_normalize(v3_sub(z, v3_scale(y, v3_dot(z, y))));
  v3 x = v3_cross(y, z);
  quat q = quat_from_m3((m3){{{x.x, x.y, x.z}, {y.x, y.y, y.z}, {z.x, z.y, z.z}}});
  v3 at = v3_add(v3_add(elbow, v3_scale(along, MV_SHIELD_ALONG)), v3_scale(z, MV_SHIELD_OFF * sc));
  c->wp_buf[MVW_SHIELD][k] = (Transform){.position = at, .rotation = q, .scale = (v3){sc, sc, sc}};
}

// a body's props: warriors and guards carry a sword and a shield, mages a staff
hz_internal void mv_hold(MvApp *a, EcsEntity e, u32 slot, b32 mage, b32 shield) {
  v3 hp;
  quat hr;
  f32 sc;
  if (mv_hand(a->world, e, a->bodies->hand_r[slot], &hp, &hr, &sc))
    mv_prop_put(a->crowd, mage ? MVW_STAFF : MVW_SWORD, hp, hr, sc, mage ? 0.0f : 0.25f, 0.04f);
  v3 elbow, index, pinky;
  quat jr;
  f32 js;
  const MvBodies *bd = a->bodies;
  if (shield && mv_hand(a->world, e, bd->hand_l[slot], &hp, &hr, &sc) && mv_hand(a->world, e, bd->fore_l[slot], &elbow, &jr, &js) &&
      mv_hand(a->world, e, bd->index_l[slot], &index, &jr, &js) && mv_hand(a->world, e, bd->pinky_l[slot], &pinky, &jr, &js))
    mv_shield_put(a->crowd, elbow, hp, index, pinky, sc);
}

// main lane: the props of the skinned bodies this frame lists
hz_internal void mv_draw_weapons(MvApp *a) {
  const MvCrowdDraw *cd = a->crowd;
  for (u32 k = 0; k < cd->near_n && k < MV_NEAR_MAX; k++) {
    const MvNearEntry *n = &cd->listed[k];
    if (n->skinned && n->emote <= MV_EMOTE_DANCE) // the four emote states put the arms away
      mv_hold(a, n->body, n->slot, n->class_id == MV_MAGE, n->class_id != MV_MAGE);
  }
  for (u32 k = 0; k < cd->npc_n && k < MV_NPC_COUNT; k++) {
    const MvMobEntry *n = &cd->npcs[k];
    if (n->skinned && (n->kind == MV_NPC_GUARD || n->kind == MV_NPC_MARSHAL))
      mv_hold(a, n->body, n->slot, false, n->kind == MV_NPC_GUARD);
  }
}

#define MV_DRESS_CAP 256u // looks a body slot keeps as material instances: 8 palettes by 4 skins is 32

// the dressed bodies' materials: one authored material per body slot, an instance of it per seeded look, applied to a body's model instance once it exists
struct MvBodyDress {
  HzHandleT(MaterialBlobAsset) asset[MV_BODY_TOTAL];
  HzHandleT(RendererMaterial) base[MV_BODY_TOTAL];
  u32 *key[MV_BODY_TOTAL];
  HzHandleT(RendererMaterial) *mat[MV_BODY_TOTAL];
  u32 count[MV_BODY_TOTAL];
  MvDressReq *pending;
  u32 pending_n;
};

hz_internal void mv_dress_init(MvBodyDress *d, AssetSystem *assets, Allocator *al) {
  d->pending = ALLOC_ARRAY(al, MvDressReq, 2u * MV_BODY_MAX);
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 s = 0; s < MV_BODY_SLOTS; s++) {
    d->key[s] = ALLOC_ARRAY(al, u32, MV_DRESS_CAP);
    d->mat[s] = ALLOC_ARRAY(al, HzHandleT(RendererMaterial), MV_DRESS_CAP);
    d->asset[s] = asset_load(MaterialBlobAsset, assets, .path = str_format(&ta.allocator, "%_dress_mat.hzt", fmt_cstr(mv_human_slots[s])).value);
  }
  for (u32 s = 0; s < MV_CREATURE_SLOTS; s++) {
    u32 at = MV_BODY_SLOTS + s;
    d->key[at] = ALLOC_ARRAY(al, u32, MV_DRESS_CAP);
    d->mat[at] = ALLOC_ARRAY(al, HzHandleT(RendererMaterial), MV_DRESS_CAP);
    d->asset[at] = asset_load(MaterialBlobAsset, assets, .path = mv_creature_mats[s]);
  }
  tctx_temp_allocator_end(ta);
}

// the material of one slot's look, made on first use: the dress material with the seeded vest, trousers and skin
hz_internal HzHandleT(RendererMaterial) mv_dress_material(MvBodyDress *d, RendererState *r, const AssetSystem *assets, u32 slot, u32 key) {
  HzHandleT(RendererMaterial) none = {0};
  for (u32 i = 0; i < d->count[slot]; i++)
    if (d->key[slot][i] == key)
      return d->mat[slot][i];
  if (d->count[slot] >= MV_DRESS_CAP)
    return none;
  if (!handle_is_valid(HANDLE_CAST(HzHandle, d->base[slot]))) {
    if (!asset_is_ready(assets, d->asset[slot]))
      return none;
    HzHandleT(RendererMaterial) base = mv_asset_material(r, assets, d->asset[slot]);
    if (!handle_is_valid(HANDLE_CAST(HzHandle, base)))
      return none;
    d->base[slot] = base;
  }
  HzHandleT(RendererMaterial) m = renderer_create_material_instance(r, d->base[slot]);
  if (slot >= MV_BODY_SLOTS) { // a creature: its family's tint on the standard material's colour
    v3 tn = mv_creature_tint[key % MV_TINTS];
    material_set_color4(r, m, "color", (ColorF32){tn.x, tn.y, tn.z, 1.0f});
  } else {
    material_set_color4(r, m, "cloth_a", mv_cloth_col[(key & 0xffu) % CL_COUNT]);
    material_set_color4(r, m, "cloth_b", mv_cloth_col[((key >> 8) & 0xffu) % CL_COUNT]);
    material_set_color4(r, m, "skin_tint", mv_skin_col[((key >> 16) & 0xffu) % MV_SKIN_COUNT]);
    material_set_color4(r, m, "cloth_c", mv_cloth_col[((key >> 24) & 0xffu) % CL_COUNT]);
  }
  d->key[slot][d->count[slot]] = key;
  d->mat[slot][d->count[slot]++] = m;
  return m;
}

// main lane, app_init: the empty pool; bodies are made as ghosts first need them and are kept for the session
hz_internal MvBodyPool *mv_body_pool_create(Allocator *al) {
  MvBodyPool *p = ALLOC(al, MvBodyPool);
  p->ent = ALLOC_ARRAY(al, EcsEntity, MV_BODY_MAX);
  p->slot = ALLOC_ARRAY(al, u32, MV_BODY_MAX);
  p->owner = ALLOC_ARRAY(al, EcsEntity, MV_BODY_MAX);
  p->lend = ALLOC_ARRAY(al, u32, MV_BODY_MAX);
  p->back = ALLOC_ARRAY(al, u32, MV_BODY_MAX);
  p->want = ALLOC_ARRAY(al, MvBodyWant, MV_BODY_MAX);
  for (u32 s = 0; s < MV_BODY_ALL; s++)
    p->free[s] = ALLOC_ARRAY(al, u32, MV_BODY_MAX);
  return p;
}

// main lane, outside the scope: a new pooled body of the slot, hidden where its ghost stands until the renderer has instanced it
hz_internal EcsEntity mv_body_make(EcsWorld *w, const MvBodies *bodies, u32 slot, u32 index, const MvTrack *t, v3 at) {
  EcsEntity e = ecs_entity_create(w);
  ecs_component_set(w, e, WorldTransform, {.position = at, .rotation = quat_identity(), .scale = (v3){t->height, t->height, t->height}});
  ecs_component_set(w, e, EcsModelRef, {.model = blob_asset_ref_from_handle(ModelBlobAsset, bodies->model[slot])});
  ecs_component_set(w, e, EcsAnimationRef, {.animation = blob_asset_ref_from_handle(AnimationBlobAsset, bodies->clip[slot][t->clip])});
  ecs_component_set(w, e, EcsVisibility, {.visible = false, .casts_shadow = true});
  ecs_component_set(w, e, MvBodyOf, {.index = index, .playing = 0xffu, .step_clip = UINT32_MAX});
  return e;
}

// main lane, after the frame's flush: the lendings come off the slots' stacks, the parked bodies go back on, and each ghost whose slot had none parked is made one now
hz_internal void mv_body_pool_update(MvBodyPool *p, EcsWorld *w, const MvBodies *bodies) {
  for (u32 s = 0; s < MV_BODY_ALL; s++) {
    p->free_n[s] -= MIN(p->taken[s], p->free_n[s]);
    p->taken[s] = 0;
  }
  for (u32 k = 0; k < p->back_n && k < MV_BODY_MAX; k++) {
    u32 i = p->back[k];
    p->owner[i] = 0;
    p->free[p->slot[i]][p->free_n[p->slot[i]]++] = i;
  }
  p->back_n = 0;
  for (u32 k = 0; k < p->want_n && k < MV_BODY_MAX; k++) {
    MvBodyWant q = p->want[k];
    MvTrack *t = ecs_entity_is_alive(w, q.owner) ? ecs_component_get_mut(w, q.owner, MvTrack) : NULL;
    if (!t || t->body != q.slot + 1u || t->body_i)
      continue;
    u32 i = UINT32_MAX;
    if (p->free_n[q.slot]) {
      i = p->free[q.slot][--p->free_n[q.slot]];
    } else if (p->n < MV_BODY_MAX) {
      i = p->n++;
      p->slot[i] = q.slot;
      p->ent[i] = 0;
    } else { // every body is made: a parked one of the slot with the most parked becomes this slot's
      u32 most = UINT32_MAX;
      for (u32 s = 0; s < MV_BODY_ALL; s++)
        most = p->free_n[s] && (most == UINT32_MAX || p->free_n[s] > p->free_n[most]) ? s : most;
      if (most == UINT32_MAX)
        continue;
      i = p->free[most][--p->free_n[most]];
      ecs_entity_destroy(w, p->ent[i]);
      p->slot[i] = q.slot;
      p->ent[i] = 0;
    }
    const MvBody *b = ecs_component_get(w, q.owner, MvBody);
    if (!p->ent[i])
      p->ent[i] = mv_body_make(w, bodies, q.slot, i, t, b ? b->pos : t->last);
    p->owner[i] = q.owner;
    p->lend[i]++;
    t->body_i = i + 1u;
  }
  p->want_n = 0;
}

// main lane, after the frame's flush and the pool's update: the bodies given this frame join the pending list; each one whose model instance exists takes its look's material
hz_internal void mv_dress_update(MvBodyDress *d, const MvCrowdDraw *c, const MvBodyPool *pool, RendererState *r, EcsWorld *w, const AssetSystem *assets) {
  for (u32 k = 0; k < c->dress_n && k < MV_BODY_MAX; k++) {
    u32 at = UINT32_MAX;
    for (u32 i = 0; i < d->pending_n; i++)
      at = d->pending[i].entity == c->dress[k].entity ? i : at;
    if (at == UINT32_MAX && d->pending_n < 2u * MV_BODY_MAX)
      at = d->pending_n++;
    if (at != UINT32_MAX)
      d->pending[at] = c->dress[k];
  }
  u32 kept = 0;
  for (u32 i = 0; i < d->pending_n; i++) {
    MvDressReq q = d->pending[i];
    MvTrack *tk = ecs_entity_is_alive(w, q.entity) ? ecs_component_get_mut(w, q.entity, MvTrack) : NULL;
    if (!tk || tk->body != q.slot + 1u)
      continue; // the ghost is gone or gave the body back before it was dressed
    const EcsModelInstance *inst = tk->body_i ? ecs_component_get(w, pool->ent[tk->body_i - 1u], EcsModelInstance) : NULL;
    HzHandleT(RendererMaterial) m = inst ? mv_dress_material(d, r, assets, q.slot, q.key) : (HzHandleT(RendererMaterial)){0};
    if (!handle_is_valid(HANDLE_CAST(HzHandle, m))) {
      d->pending[kept++] = q;
      continue;
    }
    renderer_model_instance_set_material(r, inst->instance, m);
    tk->dressed = 1u; // its static figure keeps drawing until now
  }
  d->pending_n = kept;
}

// main lane, a click: the other player in this frame's near list whose chest, head or knee is nearest the mouse, closer than *best_d px
hz_internal EcsEntity mv_player_pick(MvApp *a, const Camera *cam, v2 mouse, f32 w, f32 h, f32 *best_d) {
  EcsEntity best = 0;
  const MvCrowdDraw *c = a->crowd;
  for (u32 k = 0; k < c->near_n && k < MV_NEAR_MAX; k++) {
    const MvNearEntry *ne = &c->listed[k];
    if (ne->owner == 1u || !ne->entity || ne->entity == a->own_entity || !ecs_entity_is_alive(a->world, ne->entity) || !ecs_component_get(a->world, ne->entity, MvUnit))
      continue;
    for (u32 part = 0; part < 3u; part++) {
      v3 p = v3_add(ne->pos, (v3){0.0f, part == 0u ? 1.0f : part == 1u ? 1.6f : 0.5f, 0.0f});
      v2 s;
      if (!mv_project(cam, p, w, h, &s) || !mv_world_seen(a, cam, p))
        continue;
      f32 d = m_sqrtf((s.x - mouse.x) * (s.x - mouse.x) + (s.y - mouse.y) * (s.y - mouse.y));
      if (d < *best_d) {
        *best_d = d;
        best = ne->entity;
      }
    }
  }
  return best;
}

// main lane: a mob that took a hit flinches
hz_internal void mv_mob_flinch(MvApp *a, EcsEntity e, f32 now) {
  if (!ecs_entity_is_alive(a->world, e) || !ecs_component_exists(a->world, e, MvMobUnit))
    return;
  MvTrack *ht = ecs_component_get_mut(a->world, e, MvTrack);
  if (ht)
    ht->hit_t0 = now;
}
