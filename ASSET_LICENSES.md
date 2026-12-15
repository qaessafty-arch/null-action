# Third-party assets

## RealAssets pack (downloaded separately, not stored in git)

Every model and texture in the RealAssets pack comes from **Poly Haven** (https://polyhaven.com) and is licensed **CC0 1.0 Universal (public domain)**.
- You can use them commercially.
- No attribution is required. We credit Poly Haven anyway.

The pack is built by `Tools/AssetPack/build_pack.py` from `Tools/AssetPack/manifest.json`, so anyone can rebuild it.

The models were repackaged for Unreal:
- Variants were split into separate meshes; small clumps were merged into patches.
- Multi-part props were merged, with their transforms baked in.
- Some meshes were rescaled.
- The guns' origins were moved to the grip.
- For foliage, Poly Haven's separate alpha maps were merged into the colour textures (as PNG) so leaves cut out properly.

Geometry, materials and textures are otherwise unchanged.

| Meshes | Poly Haven asset |
|---|---|
| SM_FirTree | [fir_tree_01](https://polyhaven.com/a/fir_tree_01) |
| SM_FirYoung_A, SM_FirYoung_B, SM_FirYoung_C | [fir_sapling_medium](https://polyhaven.com/a/fir_sapling_medium) |
| SM_PineSapling_A, SM_PineSapling_B | [pine_sapling_small](https://polyhaven.com/a/pine_sapling_small) |
| SM_FirSapling_A, SM_FirSapling_B | [fir_sapling](https://polyhaven.com/a/fir_sapling) |
| SM_MossRock_A, SM_MossRock_B, SM_MossRock_C | [rock_moss_set_01](https://polyhaven.com/a/rock_moss_set_01) |
| SM_MossRockB_A, SM_MossRockB_B, SM_MossRockB_C | [rock_moss_set_02](https://polyhaven.com/a/rock_moss_set_02) |
| SM_Stump | [tree_stump_01](https://polyhaven.com/a/tree_stump_01) |
| SM_StumpB | [tree_stump_02](https://polyhaven.com/a/tree_stump_02) |
| SM_FallenLog | [dead_tree_trunk](https://polyhaven.com/a/dead_tree_trunk) |
| SM_DeadTrunk | [dead_tree_trunk_02](https://polyhaven.com/a/dead_tree_trunk_02) |
| SM_Roots | [root_cluster_01](https://polyhaven.com/a/root_cluster_01) |
| SM_Fern_A, SM_Fern_B, SM_Fern_C | [fern_02](https://polyhaven.com/a/fern_02) |
| SM_Moss | [moss_01](https://polyhaven.com/a/moss_01) |
| SM_PineRoots_A, SM_PineRoots_B | [pine_roots](https://polyhaven.com/a/pine_roots) |
| SM_Branches_A, SM_Branches_B, SM_Branches_C | [dry_branches_medium_01](https://polyhaven.com/a/dry_branches_medium_01) |
| SM_ShrubLow_A, SM_ShrubLow_B | [shrub_03](https://polyhaven.com/a/shrub_03) |
| SM_Nettle | [nettle_plant](https://polyhaven.com/a/nettle_plant) |
| SM_Bush_A, SM_Bush_B | [shrub_02](https://polyhaven.com/a/shrub_02) |
| SM_Searsia_A, SM_Searsia_B | [searsia_lucida](https://polyhaven.com/a/searsia_lucida) |
| SM_MeadowTree | [island_tree_02](https://polyhaven.com/a/island_tree_02) |
| SM_Boulder | [boulder_01](https://polyhaven.com/a/boulder_01) |
| SM_BoulderB | [namaqualand_boulder_04](https://polyhaven.com/a/namaqualand_boulder_04) |
| SM_BoulderC | [namaqualand_boulder_02](https://polyhaven.com/a/namaqualand_boulder_02) |
| SM_Grass_A, SM_Grass_B, SM_Grass_C | [grass_medium_02](https://polyhaven.com/a/grass_medium_02) |
| SM_TallGrass_A, SM_TallGrass_B | [grass_medium_01](https://polyhaven.com/a/grass_medium_01) |
| SM_Bermuda | [grass_bermuda_01](https://polyhaven.com/a/grass_bermuda_01) |
| SM_Dandelion_A, SM_Dandelion_B | [dandelion_01](https://polyhaven.com/a/dandelion_01) |
| SM_FlowerUrsinia | [flower_ursinia](https://polyhaven.com/a/flower_ursinia) |
| SM_FlowerGazania | [flower_gazania](https://polyhaven.com/a/flower_gazania) |
| SM_FlowerEmpodium | [flower_empodium](https://polyhaven.com/a/flower_empodium) |
| SM_Weed_A, SM_Weed_B | [weed_plant_02](https://polyhaven.com/a/weed_plant_02) |
| SM_ShrubSmall | [shrub_04](https://polyhaven.com/a/shrub_04) |
| SM_RockFace | [rock_face_01](https://polyhaven.com/a/rock_face_01) |
| SM_RockFaceB | [rock_face_02](https://polyhaven.com/a/rock_face_02) |
| SM_Mountainside | [mountainside](https://polyhaven.com/a/mountainside) |
| SM_Cliff | [namaqualand_cliff_01](https://polyhaven.com/a/namaqualand_cliff_01) |
| SM_BoulderD | [namaqualand_boulder_06](https://polyhaven.com/a/namaqualand_boulder_06) |
| SM_QuiverTree | [quiver_tree_01](https://polyhaven.com/a/quiver_tree_01) |
| SM_QuiverTreeB | [quiver_tree_02](https://polyhaven.com/a/quiver_tree_02) |
| SM_Othonna_A, SM_Othonna_B | [othonna_cerarioides](https://polyhaven.com/a/othonna_cerarioides) |
| SM_DesertTree_A, SM_DesertTree_B | [searsia_burchellii](https://polyhaven.com/a/searsia_burchellii) |
| SM_DeadQuiver | [dead_quiver_trunk](https://polyhaven.com/a/dead_quiver_trunk) |
| SM_DesertBoulder | [namaqualand_boulder_03](https://polyhaven.com/a/namaqualand_boulder_03) |
| SM_DesertBoulderB | [namaqualand_boulder_05](https://polyhaven.com/a/namaqualand_boulder_05) |
| SM_DesertStones_A, SM_DesertStones_B | [namaqualand_boulders_01](https://polyhaven.com/a/namaqualand_boulders_01) |
| SM_QuiverBranch | [dead_quiver_branch_01](https://polyhaven.com/a/dead_quiver_branch_01) |
| SM_QuiverLeaf_A, SM_QuiverLeaf_B | [dry_quiver_leaf](https://polyhaven.com/a/dry_quiver_leaf) |
| SM_Pebbles | [namaqualand_rocks_01](https://polyhaven.com/a/namaqualand_rocks_01) |
| SM_Stones | [namaqualand_stones_01](https://polyhaven.com/a/namaqualand_stones_01) |
| SM_Succulent_A, SM_Succulent_B | [cheiridopsis_succulent](https://polyhaven.com/a/cheiridopsis_succulent) |
| SM_IcePlant_A, SM_IcePlant_B | [crystalline_iceplant](https://polyhaven.com/a/crystalline_iceplant) |
| SM_Heliophila_A, SM_Heliophila_B | [flower_heliophila](https://polyhaven.com/a/flower_heliophila) |
| SM_DesertBush_A, SM_DesertBush_B, SM_DesertBush_C | [wild_rooibos_bush](https://polyhaven.com/a/wild_rooibos_bush) |
| SM_Didelta_A, SM_Didelta_B | [didelta_spinosa](https://polyhaven.com/a/didelta_spinosa) |
| SM_FirePit | [stone_fire_pit](https://polyhaven.com/a/stone_fire_pit) |
| SM_Crate | [wooden_military_crate](https://polyhaven.com/a/wooden_military_crate) |
| SM_Pistol | [service_pistol](https://polyhaven.com/a/service_pistol) |
| SM_Rifle | [bolt_action_rifle_7_62](https://polyhaven.com/a/bolt_action_rifle_7_62) |

Terrain textures: [aerial_grass_rock](https://polyhaven.com/a/aerial_grass_rock), [aerial_rocks_02](https://polyhaven.com/a/aerial_rocks_02), [forrest_ground_01](https://polyhaven.com/a/forrest_ground_01), [aerial_sand](https://polyhaven.com/a/aerial_sand), [snow_field_aerial](https://polyhaven.com/a/snow_field_aerial).

## Engine content

Stand-in shapes and materials come from Unreal Engine's `/Engine/BasicShapes` and are used under the Unreal Engine EULA. The optional Third Person mannequin is Epic content under the same EULA.
