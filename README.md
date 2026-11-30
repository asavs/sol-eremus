# Sol Eremus · Flaris field prototype

Start as a level-one Vagrant with a Wooden Sword. The meadow opens on Small Aibatts; the path past the Mushpangs leads to Burudeng, Pukepuke and Lawolves. The characters, field layout and wind islets are prototype art, not a dump of the original world.

## Play on desktop

Sign in to Kaigen, clone with Git LFS, and run these commands from the checkout:

```sh
git lfs pull
kaigen restore
hz/hzbuild run
```

Left-click the ground to walk, click a monster to select it, or double-click it to approach and attack. W/S move forward and back, A/D turn, and X switches walking and running. Drag with the right mouse button to orbit; use the wheel to zoom. Tab cycles targets.

| Control | Action |
| --- | --- |
| F1 | Attack the selected monster |
| F2–F4 | Use the skills shown for your job; locked skills show their level requirement |
| C | Run the starter Action Slot sequence |
| F5 / F | Interact or collect loot |
| H / I / K | Character status, inventory, skills |
| F9 | Enter or leave the free Assist practice preset for herding and Burst Crack |

Seven solo, full-credit Small Aibatt kills award the 14 EXP needed to reach level two. Open Character Status to allocate your earned points. Practice is separate from earned progression; this is an in-session prototype, not a persistent character service.

## Build and verify

The project pins Kaigen Engine 0.7.1.002. For GPU-less Ubuntu hosts, install `mesa-vulkan-drivers` (software Vulkan). Use the test component for the fixtures:

```sh
kaigen engine add tests
hz/hzbuild linux test run --filter ff_ --no-gpu
hz/hzbuild --commands "2:screenshot;3:quit" -- --offscreen
```

The capture lands at `out/screenshot_commands.png`. On a software renderer, use a later capture to let all of the painted surfaces, buildings and grass finish loading.

## Reference and asset boundary

`src/village_mmo/ff_catalog.*` holds typed numerical rows. The combat reference is the [pinned v15 reconstruction](https://github.com/NukeZero/Flyff-v15/tree/937ca24f966410e13a1a8f8330261b49d5751c51); the entry costs for levels 1–60 also agree with the [v19 table](https://github.com/domz1/SourceFlyFF/blob/ce4897376fb9949fea768165c898c3e17c84607c/Resource/expTable.inc). This is a reconstruction of selected mechanics, not the retail client, protocol or a claim of parity with every release.

Do not add retail FlyFF or ESO assets to this public repository. Keep temporary **original or redistribution-cleared** assets under `assets/placeholder/`. Kaigen's SDK and local credentials stay outside Git.
