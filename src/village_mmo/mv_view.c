// The camera's world: what is drawn, as triangles. The scene's procedural meshes and every placed model are static trimesh bodies in
// MV_LAYER_VIEW, which only the camera's boom and the name plates' sight lines see; walkers collide with the fitted colliders (mv_build.c).

// static bodies in the view layer: the walkers' default filter never meets them
hz_internal void mv_view_spawn(EcsWorld *w, ColliderBody *bodies, u32 n) { mv_bodies_spawn(w, bodies, n); }

hz_internal ColliderBody mv_view_body(const PhysicsMeshBlob *mesh, v3 pos, quat rot, f32 scale) {
  return (ColliderBody){.collider = collider_mesh(mesh), .pos = pos, .rot = rot, .scale = scale, .filter = {.category = MV_LAYER_VIEW, .mask = MV_LAYER_VIEW}};
}

// the procedural scene as built (world space): every slot but the water and the flames, which the lens passes through
hz_internal void mv_view_scene(EcsWorld *w, MeshBuilder *mb, Allocator *alloc) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  ColliderBody *bodies = ALLOC_ARRAY(&ta.allocator, ColliderBody, mb->slot_count);
  u32 n = 0;
  for (u32 s = 0; s < mb->slot_count; s++) {
    const PgMesh *m = &mb->slots[s];
    if (!mb->used[s] || s == MV_SLOT_WATER || s == MV_SLOT_FIRE || s == MV_SLOT_REED || s == MV_SLOT_CATTAIL || s == MV_SLOT_LILY || m->idx.len < 3u) // reeds are undergrowth: the lens passes through them
      continue;
    const PhysicsMeshBlob *blob = physics_mesh_cook(m->pos.items, m->pos.len, m->idx.items, m->idx.len / 3u, false, alloc);
    if (!blob)
      continue;
    bodies[n++] = mv_view_body(blob, V3_ZERO, quat_identity(), 1.0f);
  }
  mv_view_spawn(w, bodies, n);
  tctx_temp_allocator_end(ta);
}

// a model's triangles in its own space (every mesh node but the oaks' leaf canopies, which the lens passes through)
typedef struct MvModelTris {
  v3 *pos;
  u32 *idx;
  u32 vn, tn;
} MvModelTris;

hz_internal MvModelTris mv_model_tris(ModelBlobAsset *m, Allocator *alloc) {
  MvModelTris out = {0};
  Array(ModelNodeBlobAsset) nodes = blob_array_get(ModelNodeBlobAsset, &m->nodes);
  Array(MeshBlobAsset) meshes = blob_array_get(MeshBlobAsset, &m->meshes);
  u32 vcap = 0, icap = 0;
  for (u32 pass = 0; pass < 2u; pass++) {
    if (pass == 1u) {
      out.pos = ALLOC_ARRAY_NO_ZERO(alloc, v3, vcap + 1u);
      out.idx = ALLOC_ARRAY_NO_ZERO(alloc, u32, icap + 3u);
    }
    for (u32 i = 0; i < nodes.len; i++) {
      const ModelNodeBlobAsset *nd = &nodes.items[i];
      if (nd->mesh == MODEL_NODE_NO_MESH || nd->mesh >= meshes.len)
        continue;
      MeshBlobAsset *mesh = &meshes.items[nd->mesh];
      if (mesh->name.len && cstr_equal(string_blob_get(&mesh->name), "canopy"))
        continue;
      Array(SubMeshBlobAsset) subs = blob_array_get(SubMeshBlobAsset, &mesh->submeshes);
      for (u32 s = 0; s < subs.len; s++) {
        if (pass == 0u) {
          vcap += subs.items[s].vertex_count;
          icap += subs.items[s].index_count;
          continue;
        }
        TempAllocator ta = tctx_temp_allocator_begin(NULL);
        SubMeshDesc d = submesh_blob_unpack(&subs.items[s], &ta.allocator);
        u32 base = out.vn;
        for (u32 v = 0; v < d.vertex_count; v++) {
          v3 lp = d.positions[v];
          out.pos[out.vn++] = v3_add(nd->model_position, quat_rotate(nd->model_rotation, (v3){lp.x * nd->model_scale.x, lp.y * nd->model_scale.y, lp.z * nd->model_scale.z}));
        }
        for (u32 k = 0; k + 2u < d.index_count; k += 3u) {
          for (u32 c = 0; c < 3u; c++)
            out.idx[out.tn * 3u + c] = base + (d.index_format == GPU_INDEX_FORMAT_U32 ? ((const u32 *)d.indices)[k + c] : ((const u16 *)d.indices)[k + c]);
          out.tn++;
        }
        tctx_temp_allocator_end(ta);
      }
    }
  }
  return out;
}

// one cooked mesh per model at unit scale, the body scaling it (physics_mesh_scaled copies, no rebuild); a stretched instance gets its own cook
typedef struct MvViewKey {
  u32 id;
  v3 scale;
  const PhysicsMeshBlob *mesh;
} MvViewKey;

#define MV_VIEW_KEYS 4096u

// main lane, once the models are placed: a view body per placed model but the undergrowth (it dithers out of the camera's way, mv_foliage.glsl)
hz_internal void mv_view_props(EcsWorld *w, MvProps *p, AssetSystem *assets, Allocator *alloc) {
  ArenaAllocator *tmp = arena_create(MB(256), MB(8));
  Allocator ta = make_arena_allocator(tmp);
  MvModelTris *tris = ALLOC_ARRAY(&ta, MvModelTris, MVP_COUNT);
  for (u32 i = 0; i < MVP_COUNT; i++) {
    ModelBlobAsset *mb = asset_get(assets, p->model[i], ModelBlobAsset);
    if (mb && i != MVP_FERN && i != MVP_BUSH)
      tris[i] = mv_model_tris(mb, &ta);
  }
  MvViewKey *keys = ALLOC_ARRAY(&ta, MvViewKey, MV_VIEW_KEYS);
  ColliderBody *bodies = ALLOC_ARRAY(&ta, ColliderBody, p->inst_n + 1u);
  u32 kn = 0, n = 0;
  for (u32 k = 0; k < p->inst_n; k++) {
    const MvPropInst *in = &p->inst[k];
    const MvModelTris *mt = &tris[in->id];
    if (!mt->tn)
      continue;
    b32 uniform = in->scale.x > 0.0f && in->scale.x == in->scale.y && in->scale.y == in->scale.z;
    v3 cook_scale = uniform ? V3_ONE : in->scale;
    const PhysicsMeshBlob *mesh = NULL;
    for (u32 j = 0; j < kn && !mesh; j++)
      if (keys[j].id == in->id && keys[j].scale.x == cook_scale.x && keys[j].scale.y == cook_scale.y && keys[j].scale.z == cook_scale.z)
        mesh = keys[j].mesh;
    if (!mesh) {
      TempAllocator st = tctx_temp_allocator_begin(tmp);
      v3 *pos = ALLOC_ARRAY_NO_ZERO(&st.allocator, v3, mt->vn);
      for (u32 v = 0; v < mt->vn; v++)
        pos[v] = (v3){mt->pos[v].x * cook_scale.x, mt->pos[v].y * cook_scale.y, mt->pos[v].z * cook_scale.z};
      mesh = physics_mesh_cook(pos, mt->vn, mt->idx, mt->tn, false, alloc);
      tctx_temp_allocator_end(st);
      if (kn < MV_VIEW_KEYS)
        keys[kn++] = (MvViewKey){.id = in->id, .scale = cook_scale, .mesh = mesh};
    }
    if (mesh)
      bodies[n++] = mv_view_body(mesh, in->pos, in->rot, uniform ? in->scale.x : 1.0f);
  }
  mv_view_spawn(w, bodies, n);
  arena_destroy(tmp);
}
