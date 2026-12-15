# NULL-ACTION Stage 7 Audit (code review)

_Date: 2026-12-15. Version audited: v2.4 → fixes in v2.5._

## How this audit was done (and what it is not)

- This is a **code review**. Every server function a client can call, the admin system, saving, the world generator and the v2.4 changes were read and checked.
- **Nothing here was run inside Unreal.** There are no profiling numbers, multiplayer stress results or device tests in this report, because none were measured. Stage 7 forbids making them up.
- Those tests are listed as steps for the owner in [RELEASE_CHECKLIST.md](RELEASE_CHECKLIST.md). Results go in [BUG_TRACKER.md](BUG_TRACKER.md).

## Security (server authority)

Every client → server call was checked:

| Call | Server checks | Result |
|---|---|---|
| Fire weapon | Fire-rate limit, ammo, reload, alive, owner; the shot origin can't be far from the body; the server traces the shot | OK |
| Reload, equip | Equip only weapons you own | OK |
| Interact | Range (+ latency slack), `CanInteract`, not self | OK |
| Gather | Cooldown, range, and the server must find a real tree/rock there | OK |
| Build / place | Item owned, the server recomputes the snapped placement, range | OK |
| Craft / use item | Recipe exists, ingredients present (server inventory), alive; only consumables can be "used" | OK |
| Power (Q) | Cooldown, energy, alive; Storm strike: range + line of sight | OK |
| Buy skill | Skill index, points (server) | OK |
| Appearance | Indices clamped on the server | OK |
| Class change | Fixed list, not while downed | OK |
| Admin commands | Role from the server's `Saved/Server/Roles.ini`; every use and every denial written to the audit log; Ban/SetRole are Owner-only; can't kick, ban or (since v2.5) bring someone of equal or higher rank | Fixed (BUG-002) |
| Chat / report | Length limit, burst limit, mute, server log | OK |

Secrets:
- The client contains no keys or passwords. Roles, bans and the audit log live only in the server's `Saved/Server` folder, which is never packaged.
- The packaging settings cook `/Game` content only.

## Gameplay systems: what exists in code

| System | State |
|---|---|
| Movement, combat, weapons, AI soldiers | In code, running on the owner's PC (v2.1.1–v2.3 confirmed) |
| Creatures and hunting | Ash Stalker, wolves, deer, horses, Ash Gliders, boss; v2.4 adds bear, goat, boar, hyena, oryx (unverified) |
| Survival, gathering, crafting, building | In code, running |
| Progression | In code, running; saved per player |
| Mounts (horse, flying) | In code |
| Swimming, CPR/revive, Ash Rebirth | In code |
| World events, missions | In code |
| 8 x 8 km map, 4 biomes | v2.4, unverified |
| Saving | Stats, progression, class, backpack (v2.5). World and buildings: **not saved** (BUG-009) |
| Owner tools | God, Fly, Heal, Teleport, GoTo, Bring, Give, Spawn (all creatures), Difficulty, Kick, Ban, SetRole, Players, Weather, Time, DayLength, Survival, Event, GiveXP. All server-checked and logged. Used through the console, not a dashboard window yet. |

## Performance setup (configured, not yet measured)

- Graphics presets: Low / Medium / High / Ultra in Settings.
- Since v2.5 they also change the terrain view distance (about 250/320/380/450 m) and grass density and draw distance.
- The renderer is set for photo-real assets: Lumen, Nanite, virtual shadow maps and TSR. Low lets Unreal's scalability turn the expensive parts down.
- High-poly trees depend on Nanite.
- Wildlife is capped at 6 per player and 32 in total; animals far from everyone are removed.

## Gaps against the Stage 7 brief (honest)

1. No measurements yet. Frame time, memory, network and server tick numbers need the owner's PC. Steps are in RELEASE_CHECKLIST.md.
2. Android: not set up or tested (BUG-014).
3. The owner dashboard is console commands, not a window.
4. Google/Epic accounts and the online database are blocked on the owner's developer accounts (BUG-015).
5. Distribution (store page, signing) needs the owner's approval and accounts. Nothing has been published or paid for.
