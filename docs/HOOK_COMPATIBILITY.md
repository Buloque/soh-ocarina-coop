# Hook & ABI Compatibility Audit (`70_OcarinaCoop.dll`)

Target executable: **Ship of Harkinian 9.3.2** (`SoH-Dewey-Charlie-Win64`)
- `TimeDateStamp`: `0x6B160C01`
- `SizeOfImage`: `0x07E7D000`
- `SHA-256`: `234C1C066AAFA089F4134A511FA30EDEDF19A7B1399ED6BB9054B7EC29B9BA81`

Load order:
1. `version.dll` (`soh-mod-loader`)
2. `plugins/50_LinkSprint.dll`
3. `plugins/50_VanillaMouseKeyboard.dll`
4. `plugins/60_AssignableBoots.dll`
5. `plugins/70_OcarinaCoop.dll` (this mod)

---

## 1. Functions Hooked / Redirected by Existing Mods (DO NOT COLLIDE)

### `version.dll` (`soh-mod-loader`)
- `SohMenu::AddMenuNetwork` (`0x008805B0`)
- `ConsoleVariable::Save` (`0x00D779A0`)

### `50_LinkSprint.dll` (`Buloque/soh-link-sprint`)
- `Player_GetMovementSpeedAndYaw` (`0x00CC68E0`)
- `View_ApplyPerspective` (`0x009D6AA0`)
- `MenuDrawItem` (`0x00852600`)
- `Player_UpdateCommon` (`0x00CDA170`)
- `SohInputEditorWindow::DrawButtonLine` (`0x00173D70`)

### `50_VanillaMouseKeyboard.dll` (`Buloque/vanilla-mouse-keyboard`)
From `dll/baseline.json` (72 redirected functions):
- `AudioOcarina_ReadControllerInput`, `Cutscene_Command_Terminator`, `EnMag_*`, `EnOssan_MainActionFunc`
- `Fast::Fast3dGui::DrawGame`, `Fast::Fast3dGui::LoadGuiTexture`, `Fast::GfxWindowBackendDXGI::*`, `Fast::gfx_dxgi_wnd_proc`
- `FileChoose_*` (ConfirmFile, CopyConfirm, DrawNameEntry*, DrawOptionsImplNES, DrawWindowContents, Erase*, Main, SelectCopy*, SetNameEntryVtxNES, Update*)
- `ImprovedRoll_Register`, `Interface_Draw`, `Interface_DrawItemButtons`
- `KaleidoScope_*` (DrawAButton, DrawDungeonMap, DrawEquipment, DrawInfoPanel, DrawItemCycleExtras, DrawItemSelect, DrawQuestStatus, DrawWorldMap, Update)
- `LUS::ControllerDefaultMappings::SetDefaultKeyboardKeyToButtonMappings`
- `Message_Decode`, `Message_DecodeName`, `Mouse_*`, `OnZTitleUpdatePressButtonToSkip`, `PadMgr_ThreadEntry`
- `Play_Update`, `Player_ActionHandler_10`, `Player_ActionHandler_Roll`, `Player_Action_8084CC98`
- `RegisterInputEditorWidgets`, `SohInputEditorWindow::DrawCameraControlPanel`, `SohInputEditorWindow::InitElement`

### `60_AssignableBoots.dll` (`Buloque/soh-assignable-boots`)
- `Player_GetItemOnButton`
- `Player_Update` (chains to previous if already redirected)
- `KaleidoScope_DrawEquipment` (chains to VMK)
- `Interface_DrawItemIconTexture`
- `Interface_Draw` (chains to VMK)
- `ClearAssignedTunicsBoots`

---

## 2. `ocarina-coop` External Integration Points & ABI-Safe Mapping

Every modification that `ocarina-coop` made outside `soh/soh/Network/ZeldaOnline/` and `PlayerSkin/` is mapped below to an ABI-safe hook or side-table in `70_OcarinaCoop.dll` with **zero struct size changes** and **zero collisions** with existing mods:

| Original `ocarina-coop` Edit | Purpose | `70_OcarinaCoop.dll` Strategy | Collision Check |
| --- | --- | --- | --- |
| `Player::skin` field in `z64player.h` | Store `PlayerSkin*` per player | Side-table `std::unordered_map<Player*, PlayerSkin*>` in `PlayerSkin.cpp` | Safe (no struct ABI change) |
| `OTRGlobals.cpp` (Init/Enable/Disable) | Start/stop `ZeldaOnlineClient` | `SohMenuApi::on_ready` + `GameInteractor::OnGameFrameUpdate` | Safe |
| `SohGui.cpp` + `ZeldaOnlineMenu.cpp` | UI windows & Network menu | `SohMenuApi::add_page("Co-op", ...)` top tab (`Steam & Amigos`, `Party & Sala`, `Skins & Perfil`, `Sync & Combate`) | Safe (uses `soh-mod-loader` API) |
| `z_scene_otr.cpp:507` (`Room_StartRoomTransition`) | Notify `RequestRoomSceneChange` on room load | Hook `Scene_CommandSpawnList` / `GameInteractor::OnSceneInit` or detour `func_8009728C` / `Room_StartRoomTransition` | Safe (not hooked by VMK/Boots/Sprint) |
| `code_800F7260.c` (`Audio_PlaySoundGeneral`) | Suppress puppet sounds, transmit local actor sounds, apply voice pitch | Detour `Audio_PlaySoundGeneral` (read/modify `freqScale` for local player voice pitch; suppress/transmit actor SFX) | Safe (not hooked by VMK/Boots/Sprint) |
| `z_actor.c` (`Actor_Spawn`, `Actor_SpawnAsChild`, `func_80031A28`, `func_80031B14`, `Actor_SetFeetPos` / switch flags) | Intercept actor spawns & engine cleanup | Detour `Actor_Spawn`, `Actor_SpawnAsChild`, `func_80031A28`, `func_80031B14` (and `GameInteractor` hooks) | Safe (not hooked by VMK/Boots/Sprint) |
| `z_player_lib.c` (`Player_DrawImpl`, limb overrides, `Player_GetSkin`) | Render custom `PlayerSkin*` DLs & textures | Detour `Player_DrawImpl`, `Player_OverrideLimbDrawGameplayCommon`, `Player_PostLimbDrawGameplay`, etc. using side-table `Player_GetSkin(player)` | Safe (not hooked by VMK/Boots/Sprint) |
| `z_player.c` (`Player_Init`, `Player_DrawGameplay`, `Player_ReapplySkeleton`) | Apply local skin on init, reapply skeleton on skin change | Detour `Player_Init` (post-hook or `GameInteractor::OnPlayerInit`), `Player_DrawGameplay`, `Player_ReapplySkeleton` | Safe (not hooked by VMK/Boots/Sprint) |
| `ZeldaOnlineClientActorHooks.cpp` | `COND_ID_HOOK(ShouldActorUpdate, ...)` & `GameInteractor` | Use `GameInteractor::Instance->RegisterGameHook<...>()` directly via `soh.exe` symbol bindings | Safe (GameInteractor supports multi-subscriber hooks) |
