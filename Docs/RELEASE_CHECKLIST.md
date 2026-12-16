# NULL-ACTION Release Checklist (owner)

Work through these in order and tick each one. Put anything that fails in [BUG_TRACKER.md](BUG_TRACKER.md), or send it to Claude.

## 1. Build and save the level (once)

- [ ] Open `NullAction.uproject`. Let it rebuild.
- [ ] If the editor opened an "Untitled" map: **File → Save Current Level As...** → `Content/NullAction/Maps/` → name it **`L_TestArena`** → Save. Packaging needs this level (BUG-006).
- [ ] **Tools → Execute Python Script → `Scripts/ImportRealAssets.py`** (only if the RealAssets folder is present).

## 2. Play test in the editor (one full loop)

- [ ] Start → walk into the forest (south). Find wolves or deer. Track (binoculars, B). Fight, take damage, retreat, heal (bandage).
- [ ] Gather wood and stone. Craft at a campfire. Build a foundation, wall and door. Use the door.
- [ ] Tame a horse (grassland, west) and ride it. Visit the desert (east) and the peaks (north): check the animals match the land.
- [ ] Die, then use Ash Rebirth at a shrine. Revive a downed friend (if two players).
- [ ] Quit and rejoin: level, skills, class **and backpack** come back.

## 3. Performance (measure, don't guess)

In Play mode press **`~`** and type:
- `stat fps`: frames per second.
- `stat unit`: Game / Draw / GPU milliseconds. The biggest number is the bottleneck.
- `stat memory`: memory.

Record each preset (Settings → Graphics: Low, Medium, High, Ultra) in three places: the arena, deep forest and the desert:

| Place | Low | Medium | High | Ultra |
|---|---|---|---|---|
| Arena | | | | |
| Forest | | | | |
| Desert | | | | |

Target: 60 fps on your PC at the preset you want as the default.

For deeper profiling, run the game with `-trace=cpu,gpu,frame` and open the result in **Unreal Insights** (Tools menu).

## 4. Multiplayer

- [ ] Two PCs on the same network: Host on one (Multiplayer → Host), Join from the other (`Scripts/JoinLocal.bat` or the menu).
- [ ] Both players shoot the same creature, both see it die, both get XP.
- [ ] One player unplugs the network for 10 seconds, then plugs it back in. Note what happens.
- [ ] Network check: in the console, `net pktlag=150` (adds 150 ms of lag) and `net pktloss=5` (5 % packet loss). Play 5 minutes and note any rubber-banding.
- [ ] Dedicated server: `Scripts/StartServer.bat`, then join from two clients.

## 5. Package

- [ ] Close the editor. Run **`Scripts/PackageWindows.bat`**. This is the playtest build; the console works.
- [ ] Open `Packaged_Dev/Windows/NullAction.exe`. Play 10 minutes.
- [ ] Final release (later): `Scripts/PackageShipping.bat`. Shipping has no console, so chat and owner commands need the in-game box first (BUG-007).

## 6. Before any public release (owner decisions)

- [ ] Choose a store (Steam, Epic, itch.io) and create the developer account. This is your action and needs your approval.
- [ ] Credits: ship ASSET_LICENSES.md with the game. CC-BY models (Sketchfab) **require** their authors to be credited. Poly Haven is CC0; the Epic mannequin is under the UE EULA.
- [ ] Android: set up the SDK/NDK in Unreal, then test on a real phone (BUG-014).
