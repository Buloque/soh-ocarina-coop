# Arquitetura — `70_OcarinaCoop.dll`

```text
soh.exe (Ship of Harkinian 9.3.2)
  └── version.dll (soh-mod-loader)
        ├── plugins/50_LinkSprint.dll
        ├── plugins/50_VanillaMouseKeyboard.dll
        ├── plugins/60_AssignableBoots.dll
        └── plugins/70_OcarinaCoop.dll
              ├── Core
              │     ├── Logger (logs/OcarinaCoop.log)
              │     └── HookEngine (near code cave + chaining)
              ├── Networking (Sem .bat)
              │     ├── EmbeddedServer (oot_server_lib em std::thread)
              │     └── SteamRelay (steam_api64.dll Flat C API, AppID 480)
              ├── Skins & Áudio
              │     ├── SkinManager (ZIP Central Directory .o2r scanner + side-table)
              │     ├── SkinPreview (ModelPreview 3D RGBA rasterizer -> SohMenuApi::image)
              │     └── Pitch & Skins P2P (code_800F7260.c + CLIENT_PACKET_SKIN_REQUEST/CHUNK)
              ├── Co-op & Combate (ZeldaOnline Pré-linkado)
              │     ├── CoopBridge (Mapeamento de build/zo_prelink/zo_image.h + 21 redirects)
              │     ├── ZeldaOnline (130+ ActorControllers, StoryCoop, PartySettings, AbiSideTables)
              │     └── EnemyHarness (Lizalfos split + Dungeon Bosses split)
              └── UI
                    ├── Notifications (SohMenuApi::notify nativo do SoH 1.3.0)
                    └── CoopMenu (Aba "Co-op" via SohMenuApi::add_page)
```

## Decisões de Projeto

1. **Zero modificação em disco do `soh.exe` e zero quebra de ABI:** nenhuma struct do jogo (`Player`, `Actor`, `PlayState`, `SaveContext`) é redimensionada; dados extras por jogador/ator vivem em *side-tables* C++.
2. **Resolução de símbolos via PDB em tempo de build:** `tools/gen_symbols.py` extrai RVAs e prólogos de `soh.pdb` + `soh.exe` para `include/generated/soh932_symbols.h`, e `HookEngine` valida o prólogo em runtime antes de aplicar o salto.
3. **Convivência com outros mods:** nenhuma função desviada por `version.dll`, `50_VanillaMouseKeyboard.dll`, `50_LinkSprint.dll` ou `60_AssignableBoots.dll` é tocada pelo `70_OcarinaCoop.dll`.
