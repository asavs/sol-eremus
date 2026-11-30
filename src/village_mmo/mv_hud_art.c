// Hearthvale's painted HUD art (artpipe images under assets/village_mmo/ui): each cooked texture is uploaded when it lands, invalid until then

ASSET_LOADED_PARAMS_DEFINE(TextureBlobAsset);

typedef enum MvHudTex {
  MVH_BAR_FRAME, MVH_CAP_L, MVH_CAP_R,
  MVH_ICON_SWORD, MVH_ICON_SHIELD, MVH_ICON_FIRE, MVH_ICON_ARCANE, MVH_ICON_BAG,
  MVH_RING_PORTRAIT, MVH_RING_MINIMAP, MVH_PLATE,
  MVH_MM_CHARACTER, MVH_MM_HELP, MVH_MM_SPELLBOOK, MVH_MM_QUEST, MVH_MM_BAG,
  MVH_CHAT_BUBBLE, MVH_CHAT_MENU,
  MVH_COUNT
} MvHudTex;

hz_global const char *const mv_hud_tex_files[MVH_COUNT] = {
    "bar_frame", "bar_cap_left", "bar_cap_right",
    "icon_sword", "icon_shield", "icon_fire_slash", "icon_arcane", "icon_bag",
    "ring_portrait", "ring_minimap", "plate",
    "mm_character", "mm_help", "mm_spellbook", "mm_quest", "mm_bag",
    "chat_bubble", "chat_menu"};

typedef struct MvHudArt MvHudArt;
typedef struct MvHudTexReq {
  MvHudArt *art;
  u32 id;
} MvHudTexReq;

struct MvHudArt {
  AssetSystem *assets;
  GpuTexture tex[MVH_COUNT];
  MvHudTexReq req[MVH_COUNT];
};

hz_internal void mv_hud_tex_loaded(OnAssetLoadedParams(TextureBlobAsset) params) {
  MvHudTexReq *q = params.user_data;
  u32 len = 0;
  u8 *img = params.data ? blob_asset_ref_resolve_raw(q->art->assets, &params.data->image, &len) : NULL;
  if (img && len)
    q->art->tex[q->id] = gpu_make_texture(&(GpuTextureDesc){.data = img, .size = len, .data_type = GPU_TEXTURE_DATA_FILE, .is_srgb = params.data->is_srgb});
}

// main lane, once: every piece requested; each arrives on the asset commit
hz_internal void mv_hud_art_init(MvHudArt *h, AssetSystem *assets) {
  h->assets = assets;
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 i = 0; i < MVH_COUNT; i++) {
    h->req[i] = (MvHudTexReq){.art = h, .id = i};
    asset_load_cb(TextureBlobAsset, assets, mv_hud_tex_loaded, .path = str_format(&ta.allocator, "village_mmo/ui/%.png", fmt_cstr(mv_hud_tex_files[i])).value,
                  .user_data = &h->req[i]);
  }
  tctx_temp_allocator_end(ta);
}

// the painted piece, or `fallback` (the baked art) until it lands
hz_internal GpuTexture mv_hud_tex(const MvHudArt *h, u32 id, GpuTexture fallback) {
  return handle_is_valid(HANDLE_CAST(HzHandle, h->tex[id])) ? h->tex[id] : fallback;
}
