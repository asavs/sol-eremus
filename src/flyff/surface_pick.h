#ifndef FLYFF_SURFACE_PICK_H
#define FLYFF_SURFACE_PICK_H

// CObject3D::IntersectRayTri (Object3D.cpp:2326-2458) uses the group's render faces, not the
// optional collision mesh. xUtil3D.cpp:230-273 rejects back faces in the object's own space.
static void ff_pick_primitive(SubMeshDesc *part, m4 world, const EcsSkinnedModel *skin,
                              v3 origin, v3 dir, FfSurfaceHit *best) {
  m4 inv = m4_inv(world);
  v3 local = m4_mulv3(inv,origin,1), ray = m4_mulv3(inv,dir,0);
  if (skin && skin->bone_matrices && part->joint_indices && part->joint_weights) {
    for (u32 i=0; i<part->vertex_count; ++i) {
      v3 posed = V3_ZERO;
      for (u32 j=0; j<4; ++j) {
        u32 joint = part->joint_indices[4*i+j];
        f32 weight = V4_IDX(part->joint_weights[i],j);
        if (weight && joint < (skin->matrix_count ? skin->matrix_count : skin->joint_count))
          posed = v3_add(posed,v3_scale(m3x4_mulp(skin->bone_matrices[joint],part->positions[i]),weight));
      }
      part->positions[i] = posed;
    }
  }
  for (u32 i=0; i+2<part->index_count; i+=3) {
    v3 p[3];
    for (u32 j=0; j<3; ++j) {
      u32 idx = part->index_format == GPU_INDEX_FORMAT_U16 ? ((u16*)part->indices)[i+j] : ((u32*)part->indices)[i+j];
      p[j] = part->positions[idx];
    }
    v3 a = v3_sub(p[1],p[0]), b = v3_sub(p[2],p[0]);
    f32 t;
    if (ff_coll_ray_tri(p[0],p[1],p[2],local,ray,&t) && t >= 0 && t < best->distance)
      *best = (FfSurfaceHit){t, v3_normalize(v3_cross(m4_mulv3(world,a,0),m4_mulv3(world,b,0)))};
  }
}

typedef struct { EcsWorld *ecs; AssetSystem *assets; RendererState *renderer; } FfPickScene;

static b32 ff_pick_visible(const RendererModelInstance *instance, v3 origin, v3 dir, f32 limit) {
  return instance && instance->visible && !renderer_model_instance_culled(instance) &&
         ff_interact_box(instance->world_bounds,origin,dir,limit) < limit;
}

typedef void FfPickDraw(const void *, const FfDraw *, v3, v3, FfSurfaceHit *);
static void ff_pick_draw(const void *ctx, const FfDraw *ref, v3 origin, v3 dir, FfSurfaceHit *best) {
  const FfPickScene *scene = ctx;
  const EcsModelInstance *draw = ecs_component_get(scene->ecs,ref->entity,EcsModelInstance);
  const RendererModelInstance *instance = draw ? renderer_model_instance(scene->renderer,draw->instance) : NULL;
  if (!ff_pick_visible(instance,origin,dir,best->distance) || !asset_is_ready(scene->assets,ref->model)) return;
  ModelBlobAsset *model = asset_get(scene->assets,ref->model,ModelBlobAsset);
  Array(MeshBlobAsset) meshes = blob_array_get(MeshBlobAsset,&model->meshes);
  const EcsSkinnedModel *skin = ecs_component_get(scene->ecs,ref->entity,EcsSkinnedModel);
  for (u32 i=0; i<meshes.len; ++i) {
    MeshBlobAsset *mesh = &meshes.items[i];
    m4 world = m4_from_transform(instance->transform);
    if (mesh->attach_joint_plus_one && skin && skin->bone_globals && mesh->attach_joint_plus_one <= skin->joint_count)
      world = m4_mul(world,m4_mul(skin->bone_globals[mesh->attach_joint_plus_one-1],mesh->attach_local));
    Array(SubMeshBlobAsset) parts = blob_array_get(SubMeshBlobAsset,&mesh->submeshes);
    for (u32 j=0; j<parts.len; ++j) {
      TempAllocator ta = tctx_temp_allocator_begin(NULL);
      SubMeshDesc part = submesh_blob_unpack(&parts.items[j],&ta.allocator);
      ff_pick_primitive(&part,world,skin,origin,dir,best);
      tctx_temp_allocator_end(ta);
    }
  }
}

// PickObject walks the visible list by ascending origin distance and stops on the first
// exact hit. Only after choosing that object does ClientPointToVector compare it to land.
// World3D.cpp:365-383,671-684,758,2318-2459,2585-2676.
static b32 ff_scene_click(const FlyffWorldState *field, const void *scene, FfPickDraw *pick,
                          v3 origin, v3 dir, f32 far_plane, FfSurfaceHit *hit) {
  f32 closest_origin = FLT_MAX;
  FfSurfaceHit object = {.distance = far_plane};
  for (u32 i=0; i<ARRAY_SIZE(field->slots); ++i) {
    const FlyffTileSlot *slot = &field->slots[i];
    for (u32 j=0; j<slot->spawned; ++j) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      f32 d = v3_distancesq(origin,p->transform.position);
      if (!p->top_pick || d >= closest_origin) continue;
      FfSurfaceHit candidate = {.distance = far_plane};
      const FfModelInstance *model = &slot->objects[j];
      for (u32 k=0; k<model->count; ++k)
        pick(scene,&model->draws[k],origin,dir,&candidate);
      if (candidate.distance < far_plane) {
        closest_origin = d;
        object = candidate;
      }
    }
  }
  b32 land = flyff_ground_click(origin,dir,far_plane,hit);
  if (object.distance < far_plane && (!land || object.distance < hit->distance)) {
    *hit = object;
    return true;
  }
  return land;
}

#endif
