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
      *best = (FfSurfaceHit){t, v3_normalize(v3_cross(m4_mulv3(world,a,0),m4_mulv3(world,b,0))), ray_at(origin,dir,t)};
  }
}

typedef struct { EcsWorld *ecs; AssetSystem *assets; RendererState *renderer; const Camera *camera; } FfPickScene;

typedef void FfPickDraw(const void *, const FfDraw *, v3, v3, FfSurfaceHit *);
static void ff_pick_draw(const void *ctx, const FfDraw *ref, v3 origin, v3 dir, FfSurfaceHit *best) {
  const FfPickScene *scene = ctx;
  FfPickInstance instance;
  if (!ff_draw_pick_instance(scene->ecs,scene->renderer,ref->entity,&instance) ||
      ff_interact_box(instance.bounds,origin,dir,best->distance) >= best->distance || !asset_is_ready(scene->assets,ref->model)) return;
  ModelBlobAsset *model = asset_get(scene->assets,ref->model,ModelBlobAsset);
  Array(MeshBlobAsset) meshes = blob_array_get(MeshBlobAsset,&model->meshes);
  const EcsSkinnedModel *skin = ecs_component_get(scene->ecs,ref->entity,EcsSkinnedModel);
  for (u32 i=0; i<meshes.len; ++i) {
    MeshBlobAsset *mesh = &meshes.items[i];
    m4 world = m4_from_transform(instance.transform);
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

// IntersectBB tests the top, native front, bottom, back, left and right faces in that order,
// not the nearest face (Model.cpp:102–142, xUtil3D.cpp:26–60). The first intersection's
// parameter on GetPickRay's unnormalized ray gates the full-precision mesh hit.
static b32 ff_pick_box_in_range(const FlyffPlacement *placement, v3 origin, v3 ray, f32 far_plane) {
  if (!placement->pick_box) return false;
  m4 inv = m4_inv(m4_from_transform(placement->transform));
  v3 p = m4_mulv3(inv,origin,1), d = m4_mulv3(inv,ray,0);
  const aabb *box = placement->pick_box;
  static const u8 axes[] = {1,2,1,2,0,0}, high[] = {1,1,0,0,0,1};
  for (u32 i=0; i<ARRAY_SIZE(axes); ++i) {
    u32 axis = axes[i], b = (axis+1)%3, c = (axis+2)%3;
    if (!V3_IDX(d,axis)) continue;
    f32 v = high[i] ? V3_IDX(box->max,axis) : V3_IDX(box->min,axis);
    f32 t = (v - V3_IDX(p,axis))/V3_IDX(d,axis);
    v3 point = ray_at(p,d,t);
    if (t >= 0 && V3_IDX(point,b) >= V3_IDX(box->min,b) && V3_IDX(point,b) <= V3_IDX(box->max,b) &&
                  V3_IDX(point,c) >= V3_IDX(box->min,c) && V3_IDX(point,c) <= V3_IDX(box->max,c))
      return t < far_plane;
  }
  return false;
}

// PickObject walks the visible list by ascending origin distance and stops on the first
// exact hit. Only after choosing that object does ClientPointToVector compare it to land.
// World3D.cpp:365-383,671-684,758,2318-2459,2585-2676.
static b32 ff_pick_surfaces(const FlyffWorldState *field, u32 visible_land, const void *scene, FfPickDraw *pick,
                            v3 origin, v3 ray, f32 far_plane, FfSurfaceHit *hit) {
  f32 closest_origin = FLT_MAX;
  FfSurfaceHit object = {.distance = FLT_MAX};
  for (u32 i=0; i<ARRAY_SIZE(field->slots); ++i) {
    const FlyffTileSlot *slot = &field->slots[i];
    for (u32 j=0; j<slot->spawned; ++j) {
      const FlyffPlacement *p = &slot->tile->placements[j];
      f32 d = v3_distancesq(origin,p->transform.position);
      if (!p->top_pick || d >= closest_origin || !ff_pick_box_in_range(p,origin,ray,far_plane)) continue;
      FfSurfaceHit candidate = {.distance = FLT_MAX};
      const FfModelInstance *model = &slot->objects[j];
      for (u32 k=0; k<model->count; ++k)
        pick(scene,&model->draws[k],origin,ray,&candidate);
      if (candidate.distance < FLT_MAX) {
        closest_origin = d;
        object = candidate;
      }
    }
  }
  b32 land = flyff_ground_click(field,visible_land,origin,ray,far_plane,hit);
  if (closest_origin != FLT_MAX) {
    object.distance = v3_distance(origin,object.point);
    if (land && object.distance >= hit->distance) return true;
    if (!land && !flyff_pick_land_normal(field,object.point,&object.normal)) object.normal = V3_UP;
    *hit = object;
    return true;
  }
  return land;
}

static b32 ff_scene_click(const FlyffWorldState *field, const FfPickScene *scene,
                          v3 origin, v3 ray, f32 far_plane, FfSurfaceHit *hit) {
  u32 visible = 0;
  for (u32 i=0; i<ARRAY_SIZE(field->slots); ++i) {
    const FfModelInstance *land = &field->slots[i].ground;
    for (u32 j=0; j<land->count; ++j) {
      FfPickInstance draw;
      if (ff_draw_pick_instance(scene->ecs,scene->renderer,land->draws[j].entity,&draw) &&
          (!scene->camera || aabb_frustum(draw.bounds,scene->camera->frustum.planes))) { visible |= 1u<<i; break; }
    }
  }
  return ff_pick_surfaces(field,visible,scene,ff_pick_draw,origin,ray,far_plane,hit);
}

#endif
