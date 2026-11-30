// The sixteen one-shot emotes on the skinned bodies: the procedural figure's pose (mv_emote_pose) laid over the sampled clip between the pose and skin stages

// the limbs an emote moves: upper arms (pitch, sideways), elbows, thighs, knees, and the body (drop, lean, lying, head nod and shake)
typedef struct MvPose {
  f32 arm[2], side[2], elbow[2], thigh[2], knee[2];
  f32 drop, lean, lie, nod, shake, bob;
} MvPose;

// one emote at `t` seconds: the four states loop, the sixteen one-shots rise and fall over 1.6 s
hz_internal MvPose mv_emote_pose(u32 id, f32 t) {
  MvPose p = {0};
  f32 env = t < 1.6f ? m_sinf(M_PI * t / 1.6f) : 0.0f, w = m_sinf(t * 9.0f), w2 = m_sinf(t * 18.0f);
  switch (id) {
  case MV_EMOTE_WAVE: p.arm[1] = -2.6f * env; p.side[1] = 0.5f; p.elbow[1] = -0.5f + 0.5f * w * env; break;
  case MV_EMOTE_BOW: p.lean = 0.95f * env; p.arm[0] = p.arm[1] = 0.3f * env; break;
  case MV_EMOTE_CHEER: p.arm[0] = p.arm[1] = -2.9f * env; p.side[0] = -0.3f; p.side[1] = 0.3f; p.bob = 0.12f * env * (0.5f + 0.5f * w2); break;
  case MV_EMOTE_CLAP: p.arm[0] = p.arm[1] = -1.2f; p.elbow[0] = p.elbow[1] = -1.2f + 0.35f * w2 * env; p.side[0] = 0.25f; p.side[1] = -0.25f; break;
  case MV_EMOTE_LAUGH: p.lean = -0.25f * env; p.bob = 0.06f * env * (0.5f + 0.5f * w2); p.arm[0] = p.arm[1] = -0.4f * env; break;
  case MV_EMOTE_CRY: p.lean = 0.3f * env; p.nod = 0.4f * env; p.arm[0] = p.arm[1] = -1.4f * env; p.elbow[0] = p.elbow[1] = -2.0f * env; break;
  case MV_EMOTE_KISS: p.arm[1] = -1.2f * env; p.elbow[1] = -1.8f * env; p.lean = -0.1f * env; break;
  case MV_EMOTE_FLEX: p.arm[0] = p.arm[1] = -0.4f * env; p.side[0] = -1.3f * env; p.side[1] = 1.3f * env; p.elbow[0] = p.elbow[1] = -1.9f * env; break;
  case MV_EMOTE_SALUTE: p.arm[1] = -2.0f * env; p.elbow[1] = -1.6f * env; break;
  case MV_EMOTE_POINT: p.arm[1] = -1.55f * env; break;
  case MV_EMOTE_RUDE: p.arm[1] = -1.6f * env; p.elbow[1] = -0.2f * env; p.side[1] = 0.2f; break;
  case MV_EMOTE_ROAR: p.lean = -0.35f * env; p.arm[0] = p.arm[1] = -2.2f * env; p.side[0] = -0.7f; p.side[1] = 0.7f; break;
  case MV_EMOTE_CHICKEN: p.arm[0] = p.arm[1] = -0.2f; p.side[0] = -0.9f - 0.5f * w2; p.side[1] = 0.9f + 0.5f * w2; p.elbow[0] = p.elbow[1] = -1.5f; p.nod = 0.3f * w2; break;
  case MV_EMOTE_YES: p.nod = 0.4f * w * env; break;
  case MV_EMOTE_NO: p.shake = 0.6f * w * env; break;
  case MV_EMOTE_TALK: p.arm[1] = -0.8f * env * (0.6f + 0.4f * w); p.elbow[1] = -1.0f * env; p.arm[0] = -0.5f * env * (0.6f - 0.4f * w); p.nod = 0.1f * w; break;
  case MV_EMOTE_DANCE: {
    f32 b = m_sinf(t * 7.0f);
    p.bob = 0.1f * m_absf(b); p.drop = 0.04f;
    p.arm[0] = -2.4f * (0.5f + 0.5f * b); p.arm[1] = -2.4f * (0.5f - 0.5f * b); p.side[0] = -0.4f; p.side[1] = 0.4f;
    p.elbow[0] = p.elbow[1] = -0.5f; p.thigh[0] = 0.25f * b; p.thigh[1] = -0.25f * b; p.knee[0] = p.knee[1] = 0.35f; p.lean = 0.06f * b; p.shake = 0.3f * b;
  } break;
  case MV_EMOTE_SIT: p.drop = 0.36f; p.thigh[0] = p.thigh[1] = -1.5f; p.knee[0] = p.knee[1] = 1.5f; p.arm[0] = p.arm[1] = -0.3f; break;
  case MV_EMOTE_SWIM: { // prone on the water: a crawl stroke, the head up
    f32 st = m_sinf(t * 4.0f);
    p.lie = 1.45f; p.nod = -0.5f; p.arm[0] = -2.4f * st; p.arm[1] = 2.4f * st; p.elbow[0] = p.elbow[1] = -0.3f;
    p.thigh[0] = 0.5f * st; p.thigh[1] = -0.5f * st; p.knee[0] = p.knee[1] = 0.15f;
  } break;
  case MV_EMOTE_SLEEP: p.lie = -1.5f; p.drop = 0.54f; break;
  case MV_EMOTE_KNEEL: p.drop = 0.36f; p.thigh[0] = -1.4f; p.knee[0] = 1.5f; p.thigh[1] = 0.1f; p.knee[1] = 1.6f; p.lean = 0.25f; p.nod = 0.3f; break;
  default: break;
  }
  return p;
}

// the model-space transform of every joint of a pose, parents first
hz_internal void mv_gesture_globals(ModelBlobAsset *m, const JointPose *local, qvs *g, u32 n) {
  Array(u32) order = blob_array_get(u32, &m->joint_order);
  Array(JointBlobAsset) joints = blob_array_get(JointBlobAsset, &m->joints);
  qvs arm = {m->armature_translation, m->armature_rotation, m->armature_scale};
  for (u32 k = 0; k < order.len; k++) {
    u32 j = order.items[k];
    if (j >= n)
      continue;
    i32 p = joints.items[j].parent_index;
    g[j] = qvs_mul(p >= 0 && (u32)p < n ? g[p] : arm, joint_pose_to_qvs(local[j]));
  }
}

// turn joint `j` in model space by `r` about its own origin, written back as its local rotation
hz_internal void mv_gesture_turn(ModelBlobAsset *m, JointPose *local, const qvs *g, u32 j, quat r) {
  i32 p = blob_array_get(JointBlobAsset, &m->joints).items[j].parent_index;
  quat parent = p >= 0 ? g[p].rotation : m->armature_rotation;
  local[j].rotation = quat_normalize(quat_mul(quat_conjugate(parent), quat_mul(r, g[j].rotation)));
}

// swing a bone so the direction from joint `j` to joint `to` turns toward `want` by `weight`
hz_internal void mv_gesture_aim(ModelBlobAsset *m, JointPose *local, const qvs *g, u32 j, u32 to, v3 want, f32 weight) {
  v3 cur = v3_sub(g[to].translation, g[j].translation);
  if (v3_length(cur) < 1.0e-5f)
    return;
  quat r = quat_slerp(quat_identity(), quat_from_to(v3_normalize(cur), want), weight);
  mv_gesture_turn(m, local, g, j, r);
}

// parallel, client: a body playing a one-shot emote takes its arms, spine and head from the figure's pose of it
ecs_system(mv_body_gesture, EcsIn(MvBodyOf), EcsInOut(EcsSkinnedModel), EcsResIn(AssetSystem), EcsResIn(MvCrowdView), ecs_deps(EcsExternIn(MvTrack))) {
  const AssetSystem *assets = ecs_sys_get_resource(AssetSystem);
  const MvCrowdView *cv = ecs_sys_get_resource(MvCrowdView);
  const MvBodies *bodies = cv->bodies;
  for (i32 i = 0; i < it->count; i++) {
    EcsEntity owner = 0;
    const MvTrack *t = mv_body_owner(it->world, cv->pool, ecs_sys_get_component(MvBodyOf, i)->index, &owner);
    if (!t || !t->gesture || !t->body || t->body > MV_BODY_SLOTS)
      continue;
    u32 slot = t->body - 1u;
    const MvBodyJoints *bj = &bodies->joints[slot];
    EcsSkinnedModel *sk = ecs_sys_get_component_mut(EcsSkinnedModel, i);
    ModelBlobAsset *m = asset_get(assets, bodies->model[slot], ModelBlobAsset);
    if (!m || !sk->joint_poses || !bj->found || sk->joint_count == 0)
      continue;
    f32 et = t->gesture_t, env = et < 1.6f ? m_sinf(M_PI * et / 1.6f) : 0.0f;
    MvPose pose = mv_emote_pose(t->gesture - 1u, et);
    u32 n = sk->joint_count;
    TempAllocator ta = tctx_temp_allocator_begin(NULL);
    qvs *g = ALLOC_ARRAY_NO_ZERO(&ta.allocator, qvs, n);
    mv_gesture_globals(m, sk->joint_poses, g, n);
    quat lean = quat_rotate_x(pose.lean);
    if (pose.lean != 0.0f) {
      mv_gesture_turn(m, sk->joint_poses, g, bj->spine, lean);
      mv_gesture_globals(m, sk->joint_poses, g, n);
    }
    for (u32 side = 0; side < 2u; side++) { // 0 the right arm, 1 the left, as the figure numbers them
      if (pose.arm[side] == 0.0f && pose.side[side] == 0.0f && pose.elbow[side] == 0.0f)
        continue;
      quat up = quat_mul(lean, quat_mul(quat_rotate_z(pose.side[side] * (side ? -1.0f : 1.0f)), quat_rotate_x(pose.arm[side])));
      mv_gesture_aim(m, sk->joint_poses, g, bj->arm[side], bj->fore[side], quat_rotate(up, (v3){0.0f, -1.0f, 0.0f}), env);
    }
    mv_gesture_globals(m, sk->joint_poses, g, n);
    for (u32 side = 0; side < 2u; side++) {
      if (pose.arm[side] == 0.0f && pose.side[side] == 0.0f && pose.elbow[side] == 0.0f)
        continue;
      quat up = quat_mul(lean, quat_mul(quat_rotate_z(pose.side[side] * (side ? -1.0f : 1.0f)), quat_rotate_x(pose.arm[side])));
      quat fq = quat_mul(up, quat_rotate_x(-0.15f + pose.elbow[side]));
      mv_gesture_aim(m, sk->joint_poses, g, bj->fore[side], bj->hand[side], quat_rotate(fq, (v3){0.0f, -1.0f, 0.0f}), env);
    }
    if (pose.nod != 0.0f || pose.shake != 0.0f) {
      mv_gesture_globals(m, sk->joint_poses, g, n);
      mv_gesture_turn(m, sk->joint_poses, g, bj->head, quat_mul(quat_rotate_y(pose.shake), quat_rotate_x(pose.nod)));
    }
    tctx_temp_allocator_end(ta);
  }
}
