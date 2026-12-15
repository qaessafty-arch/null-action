# NULL-ACTION Bug Tracker

Severity levels:
- **CRITICAL**: stops play, or is a serious security hole.
- **HIGH**: a major feature is broken.
- **MEDIUM**: a noticeable gameplay or performance problem.
- **LOW**: a minor visual or usability issue.

"Verified" means the owner saw it fixed on their PC. "Fixed (unverified)" means the code is changed but not yet compiled or tested there.

| ID | Severity | System | Description | Root cause | Fix | Status |
|---|---|---|---|---|---|---|
| BUG-001 | HIGH | Environment | Tree needles, grass blades and bush leaves are invisible: trees look like bare trunks (owner screenshot, v2.3). | Poly Haven glTFs mark foliage BLEND with JPG colour maps (no alpha); Nanite doesn't draw translucent materials. | The asset pack merges Poly Haven's alpha maps into PNGs; materials switched to MASK (cut-out). | Fixed (unverified), RealAssets v2 |
| BUG-002 | MEDIUM | Security / admin | An Admin could `NABring` an Owner or another Admin to them. | The Bring command didn't check the target's role. | Same rank rule as Kick/Ban: you can't move someone with your own role or higher (Owner exempt). | Fixed (unverified), v2.5 |
| BUG-003 | LOW | Admin / creatures | `NASpawn deer` (and goat/oryx) animals walked off towards the world origin. | Herd centre left at (0,0,0). | Herd centre is set to the spawn point. | Fixed (unverified), v2.5 |
| BUG-004 | MEDIUM | Save system | The backpack and class weren't saved: you lost them on reconnect. | The player record held only stats and progression. | Record v3 saves class and backpack (from a living body only, so dying then logging out can't duplicate items). Autosave every 2 minutes. | Fixed (unverified), v2.5 |
| BUG-005 | LOW | Save system | Lifetime play time could be counted twice. | Every save added the full time since joining. | The timer resets at each save. | Fixed (unverified), v2.5 |
| BUG-006 | HIGH | Release | A packaged build can't start without a saved level. | `L_TestArena` lives only in the owner's project; it isn't in the repository. | Owner saves the level once (see Docs/RELEASE_CHECKLIST.md, step 1). | Open: owner action |
| BUG-007 | MEDIUM | Release / UI | In a Shipping build, chat and owner commands don't work. | Shipping has no console, and both use the console today. | Use the Development package for playtests. The real fix is an in-game chat/admin box (Stage 6 UI). | Open |
| BUG-008 | MEDIUM | Multiplayer | Small position corrections when sprinting at high ping. | Sprint isn't part of the predicted movement. | Custom movement component with sprint in the saved move. | Open |
| BUG-009 | MEDIUM | Persistence | Buildings and world changes reset when the server restarts. | No world save yet. | World save/load (pieces, owners, crates). | Open |
| BUG-010 | LOW | Creatures | Bear, goat, boar, hyena and oryx reuse the procedural bodies. | No rigged animal models in the project. | Model slots exist (Project Settings). Needs free/licensed models from the owner. | Open: needs assets |
| BUG-011 | LOW | Rendering | Distant mountains past the view radius aren't drawn (hidden by fog). | Streamed terrain has no far, low-detail version. | Far-terrain impostor ring. | Open |
| BUG-012 | HIGH | Build | v2.4 and v2.5 are not compiled yet. | No Unreal on the build machine used for these changes. | Owner builds and reports errors. | Open: owner action |
| BUG-013 | MEDIUM | Server | A packaged dedicated server needs a source-built engine. | The launcher engine can't build Server targets. | Use the editor with `-server` (Scripts/StartServer.bat) or build the engine from source. | Open (documented) |
| BUG-014 | HIGH | Android | Android isn't configured or tested. | No Android SDK/NDK setup or device reported yet. | Stage 7 Android pass on a real device. | Open |
| BUG-015 | HIGH | Online accounts | No Google / Epic sign-in. | Needs the owner's developer accounts (Stage 3B). | Owner creates the accounts; then the integration is done. | Open: owner action |
