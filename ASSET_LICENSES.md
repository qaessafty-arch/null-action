# Third-party assets

## RealAssets pack (downloaded separately, not stored in git)

Every model and texture in the RealAssets pack comes from **Poly Haven** (https://polyhaven.com) and is licensed **CC0 1.0 Universal (public domain)**.
- You can use them commercially.
- No attribution is required. We credit Poly Haven anyway.

| File | Poly Haven asset |
|---|---|
| SM_FirTree_C | fir_tree_01 (variant c) |
| SM_FirYoung_A/B/C | fir_sapling_medium |
| SM_Boulder_01 | boulder_01 |
| SM_Boulder_02 | namaqualand_boulder_04 |
| SM_Boulder_03 | namaqualand_boulder_02 |
| SM_MossRock_A/B/C | rock_moss_set_01 |
| SM_Stump | tree_stump_01 |
| SM_DeadTrunk | dead_tree_trunk_02 |
| SM_Grass_B | grass_medium_02 |
| SM_Bush_A | shrub_02 |
| SM_FirePit | stone_fire_pit |
| SM_Crate | wooden_military_crate |
| SM_Pistol | service_pistol |
| SM_Rifle | bolt_action_rifle_7_62 |
| SM_QuiverTree_A / B | quiver_tree_01 / quiver_tree_02 |
| SM_DeadQuiver | dead_quiver_trunk |
| SM_DesertBoulder_A / B | namaqualand_boulder_05 / namaqualand_boulder_03 |
| SM_DesertBush | wild_rooibos_bush |
| Terrain textures | aerial_grass_rock, aerial_rocks_02, forrest_ground_01, aerial_sand, snow_field_aerial |

The models were repackaged for Unreal:
- Variants were split into separate files.
- Multi-part props were merged into one mesh, with their transforms baked in.
- The guns' origins were moved to the grip.
- For foliage, Poly Haven's separate alpha maps were merged into the colour textures (as PNG) so leaves cut out properly.

Geometry, materials and textures are otherwise unchanged.

## Engine content

Stand-in shapes and materials come from Unreal Engine's `/Engine/BasicShapes` and are used under the Unreal Engine EULA.
