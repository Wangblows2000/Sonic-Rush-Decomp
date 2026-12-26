# Dreamcast port — testing and latest results

All results are from Flycast (built from source, HLE BIOS, run headless under
Xvfb with software GL). Nothing has been verified on real Dreamcast hardware.
Emulated frame times are guest times from the frame profiler, not host speed.

## How the port is tested

1. **Host tests** (BUILD.md §3): the translated modules run on the PC against
   the converted data, with checks taken from the original code's behaviour.
2. **Flycast runs** of test discs (BUILD.md §4). Input is injected with
   `xdotool` (default Flycast keyboard: arrows = pad, X = A, C = B, S = X,
   D = Y, Return = Start); results come from the serial console
   (`Debug.SerialConsoleEnabled=yes`) and screenshots.
3. **Autopilot story runs**: `SRDC_AUTOMAP=s|b|x` plus `SRDC_AUTOCLEAR`
   play whole stories through the real menus, zone map, cutscenes and saves.
   In boss acts the boss starts attacking at "GO!", so a long autoclear delay
   loses lives; use `SRDC_AUTOCLEAR=200` for full-story runs.
4. **Frame pacing**: `/cd/debug/frameprof.txt` reports frames per vblank and
   the worst frame per second and per scene.

### Flycast save states

A cold boot of a test disc reaches the act in about 30 s; loading a state
takes about 1 s. The Flycast build used has states but no rewind and no Lua.

- State files: `<SavestatePath>/srdc.state` (slot 0) or `srdc_<n>.state`.
  Give each tester its own `HOME` or
  `-config config:Dreamcast.SavestatePath=<dir>`.
- Load on boot: `-config config:Dreamcast.SavestateSlot=<n> -config
  config:Dreamcast.AutoLoadState=yes`.
- Hotkeys are bound in `$HOME/.config/flycast/mappings/SDL_Keyboard.cfg`,
  section `[digital]`: `btn_quick_save` (F5, scancode 62), `btn_jump_state`
  (F8, 65), `btn_next_slot` / `btn_prev_slot`; keep the default pad bindings
  in the same file.
- A state holds all of RAM, code included: it is valid only for the disc
  build that saved it.

## Latest results (2026-12-07)

| Area | Result |
| --- | --- |
| Boot and front end | SEGA logo → title intro → title → menus → player select → zone map (character model, YES/NO box, talks) → stage; options pages and slides; records; sound test |
| Sonic story | full run, new save: every act, boss, cutscene, map talk, ending, staff roll and unlock notice; no crash; no model load after a stage's first frame |
| Blaze story | full run (39 min of play): zones in Blaze's order, talks, cutscenes, ending, staff roll; progress kept after a reboot |
| Extra story | full run (20 min): script, Extra boss, ExtraAct, ending, staff roll 2; extra-cleared flag kept after a reboot; START pause in the Extra boss (CONTINUE / GO BACK) |
| Altitude Limit act 2 end | the saucer (0xb3) and the goal ring stood past x 32767: their sprite position (ObjSprite x/y) was an s16, so both were drawn 64 K px away (invisible, still solid). Now s32: Flycast, the saucer under the player and the goal ring visible; the recorded line followed from the act start to the goal and the results (stage exit 1) |
| Goal (single player) | Player_Action_ReachGoal was only installed in Vs: in an act the player kept the pad after the goal, could run back, and the ring, left off screen, despawned mid-spin so the results never came. main.c story_goal_hook: the player belongs to the ring (camera on it), the keys freeze to the goal run (right; none in Water Palace act 2). The ring's spin sound (0x45) plays on its own handle, follows the spin tempo and stops for 0x46 (GoalRing_OnHit / GoalRing_State_Spin) |
| Lives across acts | the next act from the results loaded without the request's lives, so Player_Create_InitProgress read the lives the zone was entered with (2 on a new save); now the act-end lives carry on (Flycast: a forced death at the z62 lifts left 2 lives; the act was finished and the next act started with 2, the zone entry had 3) |
| Special stage return | the act came back with a title card (the port reset gGameState.unk18, losing 0x40): StageTitleCard_HoldPlayerX ran the player on the spot in mid-air, so a held direction walked him off the wheel's ledge into the pit, and the death went to the act start. Now as Stage_Create with unk18 & 0x40: no title card, the clock runs on, the progress is kept, a fade in; the restored checkpoint reaches W.check_x/y, the y offset follows the gravity, a barrier comes back with its model. Flycast (z11 wheel at 12608,2368, entered with a full gauge and boost): back under the wheel at 12608,2482 standing, no death |
| Pause | Resume / Restart / Exit in acts, boss acts, time attack and Battle Play (see BATTLE-PLAY.md); Flycast: story act and Vs |
| Effects | special wheel electricity (EffSpecial), the orange flash of a full gauge (model palette shift on the fast model paths), the barrier (item box kind 6), Blaze's boss-1 intro fire held on its last frame, water covering the whole wider view |
| Results audio | one-shot jingles (loop 0-0 streams) end instead of restarting; the tally roll plays on ClearDemo's handle and stops before the total |
| Battle Play presentation | the character-select models in the circles, the boost gauge fed from the tension, the timer centred on the safe area in every mode; a marker one player took still looks untaken in the other player's viewport (each console had its own) |
| Act death restart | a death in an act remakes its objects and rings from the level's lists, as the DS StageRestart does (`objects_stage_restart`). Before, the kept objects ran on the old stage clock after the timer reset: in Altitude Limit act 2 (Flycast, after a death at the cloud-lift pit past the second marker) the periodic platform spawners (0xaf) made no platform for as long as the act had run before the death, and destroyed enemies and taken rings stayed gone. Now the lifts, enemies and rings come back: after the same death the recorded line was followed past the pit to x 27000 with no new desync (the old build died again there), and the goal ring ends the act |
| Bosses | every boss (1–7, final, Extra) cleared as Sonic and as Blaze; uncapped Sonic fights showed every attack phase; mid-fight talks freeze the fight; a death restarts the fight at full boss health, with a new player at the start and the arena's rings and objects made again (StageRestart_Create: an idle player in each of the 7 story boss arenas died, restarted 2-3 times and reached the game over in Flycast; before, a crush could leave the player in the floor at every respawn) |
| Special stages | entry by boosting at the special ring, clear and fail paths, emerald saved; controller scheme (Trick Spring buttons, A attack, START prompt) |
| Water Palace | above / below the water line with the tinted palettes, bubbles, drown countdown and jingle, music restart after the respawn (Sonic and Blaze) |
| Time attack, game over, continue | reached and completed in Flycast |
| Frame rate | every act 59.86–60 fps; bosses 598 frames in 598 vblanks; special stage 59.93 fps; no 3-vblank goal frame after the act-clear prefetch |
| Memory | VRAM and sound RAM flat over a 95-minute session; heap at stage starts unchanged from loop 2 to loop 3 of the story |
| Dead Line swings (2026-11-29) | the port's Player_ResetGimmickState left the gimmick work the objects module keeps (unk3EC..unk3FC) set, so the Cannon's angle stayed in unk3F8 and the next Swing (0x96) read it as its retract radius: the player was thrown hundreds to thousands of px (into the walls past the final special wheel in act 1). Now cleared as on the DS (`DcpHooks.gimmick_reset`). Host: the act 1 path wheel → cannon → swings no longer jumps (before: 14146,1074 → 14975,1158 and 17400,755 → 33692,-846); objects test checks a stale unk3F8. Flycast: special stage 6 cleared and back at 13408,1030, the cannon ride; the swing catch itself was not reached in Flycast |
| Lives after a special stage (2026-11-29) | the stage entry cleared data_022c4590.unk24 also on the way back, so the first death after a special stage reloaded the lives from the save (a death that cost nothing). Flycast z71: deaths after the return went 3 → 2 → 1 → 0 → game over; ui test |
| Checkpoint timer (2026-11-29) | a respawn continues at the checkpoint's time (Player_Create: unk20 = unk18); the water splash test uses that clock, so splashes and their sound came back after a death too |
| Lives display | two digits up to 99 (the DS shows only the units) |
| Blaze special stages | no special ring for Blaze (GmkSpecial_Create returns NULL for gGameState.unk0 == 1) |
| Zone objects | z42/z52/z62/z72 use their act-1 archive, z81 z11's, z91/z92 z41/z51's: the right platform and door art |
| Bosses (2026-11-29) | Zone 5 hammer and neck palettes (bs5_*); rings in circular arenas face the camera (Sprite3D 0x14); the Sol Emerald cutscene shake ends after its frames; boss 1 crush restart already worked |
| Sidekick voices | damage lines in boss acts (Player_OnHurt navigator call); Cream / Tails voices 10-16 in the sys bank (map "don't be long" and welcome back) |
| Interrupted sounds | the Saucer (0x6c) and the Rocket (99) play on their own handles and stop as on the DS (code and host test; not heard in Flycast) |
| Hub music | quitting a stage restarts the zone map music |
| Title, pause, special hint, save notice | title card characters in silhouette until the stage lights fade in; GO BACK on new stages; RESTART drawn from the pause sprites; the special-stage steering hint only until the player steers once per session; a save needing 17 blocks is not started on a fuller VMU, with a notice on the title screen |
| Battle Play (2026-11-29) | each player's checkpoint is kept (the marker hit came before the players' frames swapped W.check); the boost bar fills (each viewport's HUD state is saved after drawing); the select dial keeps its white base |
| Issues #10 / #12 (2026-12-07) | shield wraps the whole body (object models drawn without the bind pose) and both Battle players get one; Dead Line cannon shows the player spinning inside (the barrel, not the backing disc, goes in front); Night Carnival Shooter charge sound stops; special-stage D-pad steering ramps from fine steps; character select illustration over the name banner, no white base; act select panel; Battle quit prompt frame; credits characters behind the text and the staff-roll music at the level of the other tracks; save looks on every VMU; VMU LCD pictures; map greetings, encounter characters leave after the talk, last program of a sound bank plays (Blaze boss result and rank voices, Cream's goodbye); boss rings kept off screen, circular-arena facing, defeat cut-in and flash, Blaze boss palettes; Altitude Limit rockets and parachutes frame the player low (camera test). Flycast: cannon, shield, act select, map greeting and encounter, boss defeat effect, final boss defeat to staff roll, Altitude Limit saucer ride; the rest host tests |
| Issue #10 (2026-12-25) | Flycast: Altitude Limit cloud strip gone from the window's bottom, parachute camera, lightning shield, VMU pictures (opening, logo, character, boss gauge), Extra boss from its title card through all rounds and the results into the ending without the crash, both boss demos play through without a death (the seed runs through the stage creation, as on the DS). Host tests of every module pass; the 28 Battle routes replay |
| Issues #5 / #10 (2026-12-26) | Flycast: Options > VOLUME (row, page, both bars); boss 1's dome flashes yellow after its slam, bosses 1 to 3 load and fight with their flash textures (hurt colours not seen in a run), restart after a death; Mirage Road boat: the player stands on the deck in front of the hull; Battle Play shields draw on both players. Code and host tests: AIR DASH in Battle Play, checkpoints stay collected, Night Carnival's long swings load 68 px earlier and unload 68 px later (the reported vanishing sprites were not reproduced). The 28 Battle routes replay |
| Kit | clean unpack + `make_disc.sh` with the owner's ROM: disc built in 2 min 46 s, boots to a playable first act |

Open items and accepted differences: KNOWN-ISSUES.md.
