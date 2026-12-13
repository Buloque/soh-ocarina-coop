# Changelog — Ocarina Co-op (`70_OcarinaCoop.dll`)

## v33 e v34 — release 1.1.0

- **Dark Link com a sua skin:** se a skin tem um modelo de Dark Link (`objects/object_torch2/`), o seu Dark Link aparece com ele. Quem vence e vira fantasma vê o Dark Link do parceiro com o modelo da skin do parceiro. O seu não muda por causa da skin de ninguém. Skins sem esse modelo continuam com o Dark Link original.
- Corrigido: quem tinha virado fantasma no duelo do Dark Link e saía do templo com Ctrl+R (ou por um teleporte) continuava meio invisível para o parceiro em todas as áreas, até reconectar.
- Todos os jogadores precisam desta versão.

## v32 — release 1.0.1

- **Cena em conjunto em todas as cutscenes** (antes só Gohma e King Dodongo). Quando um jogador dispara uma cutscene, os outros da mesma idade são puxados e assistem também, com ou sem party. Quem disparou não espera: o parceiro começa alguns segundos depois. Nas cutscenes programadas dentro de chefes (além de Gohma e Dodongo) o parceiro é só puxado.
- Ficam de fora: voo da coruja, canções de teletransporte, troca de idade na Master Sword, corridas e minijogos, e quem está no meio de uma luta de chefe. Se quem dispara usa as opções de pular cutscene, não há o que acompanhar.
- **Padrões:** "cair em vez de morrer", "cutscenes em conjunto" e "inventário com o jogo ao fundo" ligados; fantasma "meio invisível"; "gravar log" desligado. Configurações salvas por versões anteriores recebem esses padrões uma única vez.
- **Voz:** botões Grossa (50), Normal (100) e Fina (135).
- Quem é puxado ou teletransportado para outro lugar vê o nome do lugar na chegada, como quem entrou andando.
- Todos os jogadores precisam da v32.

## v31 — 2026-12-12

### Corrigido
- Sem `steam_api64.dll` na pasta do jogo, o mod agora cria o arquivo sozinho e a conexão pela Steam funciona numa instalação nova.

## v30 — 2026-12-12 (versão oficial)

### Alterado
- Pacotes de skin agora são `.zip` em `mods\Skins` com `*-(adult|child)-(model|voice)*.o2r`; outros zips são ignorados. A pasta `skinpacks\` não é mais lida. O arquivo mesclado fica em `.ocarinacoop\skins`, fora de `mods\`.

### Alterado (v30)
- Quem levanta o parceiro se abaixa (animação do jogo de pegar objeto) enquanto segura A e depois se ergue; os dois veem. Um golpe ou um agarrão interrompe.
- Quem é levantado volta com 15% da vida máxima (antes, até 3 corações).

### Corrigido (v30)
- Ícone de quem caiu é desenhado no mundo, como o nome: muda de tamanho com a distância, não trava quando a câmera ou o jogador se move e fica acima do nome. Fora da tela continua preso na borda.
- Corpo caído fica centralizado sob o nome, e o nome desce até ele.

### Corrigido (v29)
- "Cair em vez de morrer" não fazia nada sem party: agora funciona sem ela, com a caixa de quem hospeda, para todos que não estão numa party. Só o host altera (sem party, quem hospeda; com party, o host da party).
- O log do mod registra o motivo quando alguém morre sem cair.

### Alterado (v28)
- "Cena em conjunto e puxar o parceiro" não precisa mais de party: sem party vale a caixa de quem hospeda e todos da sala de jogo entram. Com party continua sendo a do host da party. ("Cair em vez de morrer" ainda precisa de party.)
- A contagem "Esperando o parceiro" saiu; ficam dois avisos: quem espera vê que está puxando, quem é puxado vê que está sendo puxado.

### Corrigido (v28)
- Cena de Gohma e King Dodongo começa junto nos dois jogos: cada um roda a apresentação inteira desde o primeiro quadro (antes só o jogo que comandava o chefe a rodava).
- Registro no log do mod quando o parceiro aparece, falha ao aparecer ou fica oculto (para achar o jogador invisível em salas pré-renderizadas; a causa ainda não foi encontrada).

### Corrigido (v27)
- "Cena em conjunto e puxar o parceiro" não fazia nada com o Skip Boss Intro do jogo ligado (ou numa segunda entrada na sala): agora espera e puxa também quando a apresentação já foi vista.
- Quem chega primeiro puxa o parceiro, seja o host ou o convidado, a cada 10 s durante a espera. Aparece o aviso "Chamando o parceiro para a cena"; sem party, o aviso diz para criar uma.

### Alterado (v26)
- Perto de um parceiro caído, o próprio botão A mostra "Save" (a figura do jogo, no idioma e no pacote de texturas de vocês); o círculo azul ao lado do coração saiu.
- "Cair em vez de morrer" e "Chefes: cena em conjunto e puxar o parceiro" (agora uma opção só) são escolhidas apenas pelo host da party; o convidado vê o estado no menu. As duas só valem dentro de uma party.

### Corrigido (v26)
- Queen Gohma: quem não comanda o chefe agora também recebe o bloco de pedra atrás do Link (antes só um dos jogadores o via).

### Adicionado (v25)
- Co-op > Sync & Combate > "Cair em vez de morrer" (os dois precisam ativar; desligado por padrão): ao zerar a vida Link fica no chão por 60 s; o parceiro chega perto e segura A para levantar com 3 corações. Até 3 quedas; na 4ª, sozinho, na água, a cavalo ou com os dois caídos a morte é a normal.
- Sobre quem caiu aparece um coração do HUD. "Ícone de quem caiu": "Coração que enche, com segundos" (enche enquanto o parceiro segura A) ou "Coração que esvazia com o tempo" (um quarto a cada 15 s; volta a encher ao segurar A).
- "Chefes: cena em conjunto" (os dois precisam ativar): a entrada da Gohma e do King Dodongo espera o parceiro estar na sala, carregado e livre (no máximo 60 s). O host pode marcar "puxar o parceiro para a cena". Outras cenas não mudam.
- "Inventário com o jogo ao fundo (experimental)": a cena continua desenhada atrás do menu de pausa, sem rodar a lógica (o parceiro fica parado no fundo).
- Protótipo `tools/zobj_to_o2r.py`: converte um modelo `.zobj` adulto (formato PlayAs) em skin `.o2r`.

### Alterado (v25)
- "Notificar itens importantes" avisa só equipamentos, mapa, chaves, canções, medalhões e pedras.
- Um puxão recebido com o jogador pausado, em diálogo, em cena ou recebendo um item é aplicado depois (até 10 s); é cancelado se ele estiver caído ou mudar de área.

### Corrigido desde o pacote v24
- O inventário com o jogo ao fundo travava o jogo ao ser aberto.
- Cair: travamento ao cair pendurado, golpes no jogador caído, objeto preso na mão e morte por queimadura.
- Gohma não fica parada se o jogador sair do ponto; King Dodongo não espera de novo depois da primeira luta; só o grupo pode puxar.
- Aviso de item importante não aparece em dobro.

### Adicionado (v23)
- Co-op > Sync & Combate > Visual do fantasma: "Azulado" ou "Meio invisível" (vale para o que você vê na sua tela).

### Corrigido (v22)
- Nayru's Love de outro jogador aparece em volta de quem castou, não mais em volta de você.
- Entrar na sala Steam do host usando a mesma conta (mesmo PC) mostra o motivo e não derruba mais a sala.

### Corrigido (v21)
- Voltar para a tela de título (Ctrl+R ou sair) tira o personagem do mapa dos outros, que recebem o aviso "X foi para a tela de inicio"; ele reaparece ao carregar um save.
- O trio de Deku Scrubs da Árvore Deku, já resolvido, não renasce mais após teleporte ou recarga da sala.
- Teleportar/puxar entre idades diferentes agora mostra o motivo na tela.

### Corrigido
- O tom da voz vale também para vozes de pacote, para a skin padrão e antes de carregar um save; vozes graves não são cortadas pelo comprimento da amostra.
- O tom de outro jogador afeta apenas a voz dele, não os demais sons.

## [1.0.0] - 2026-12-08

### Adicionado
- **Plugin SoH Mod Loader (`70_OcarinaCoop.dll`):** verificação estrita do executável oficial SoH 9.3.2 (`TimeDateStamp=0x6B160C01`, `SizeOfImage=0x07E7D000`), logger thread-safe em `logs/OcarinaCoop.log` e anúncio em `SOH_MODLOADER_MODS` ("Ocarina Co-op").
- **Gerador de símbolos (`tools/gen_symbols.py`):** leitura automática de `soh.pdb` + prólogos de `soh.exe` gerando `include/generated/soh932_symbols.h`.
- **Motor de Hooks (`HookEngine`):** alocação de *code cave* próximo e encadeamento de desvios (`E9` / `FF 25`) sem colisões com `version.dll`, `50_LinkSprint.dll`, `50_VanillaMouseKeyboard.dll` e `60_AssignableBoots.dll`.
- **Menu Superior `Co-op` (`CoopMenu`):** 4 páginas via `SohMenuApi::add_page` (`Steam & Amigos`, `Party & Sala`, `Skins & Perfil`, `Sync & Combate`).
- **Networking Embutido (Sem `.bat`):**
  - `EmbeddedServer`: compila `OOTServer` (`upstream/ocarina-coop/server/src`) como biblioteca estática (`oot_server_lib`) rodando em thread própria.
  - `SteamRelay`: relay P2P Steam Spacewar (AppID 480) carregando `steam_api64.dll` via Flat C API, com lista de amigos online, convite direto, código de sala e cópia para área de transferência.
- **Skins, Preview & Voice Pitch:**
  - `SkinManager`: scanner ZIP do diretório central de `mods/skins/*.o2r` e `mods/*.o2r`, filtrando pacotes que não são skins, com *side-table* ABI-safe.
  - `SkinPreview`: renderizador RGBA 3D em software exibido via `SohMenuApi::image` com rotação automática ou manual.
  - `VoicePitch`: hook em `Audio_PlaySfxGeneral` aplicando pitch de 50% a 200% nas vozes do Link (`0x6800..0x68FF`).
- **Perfect-Sync & Enemy Harness:**
  - `CoopClient` + `EnemySync`: sincronização de todos os atores `ACTORCAT_ENEMY` e `ACTORCAT_BOSS` via `Actor_UpdateAll` com encaminhamento de dano remoto para a autoridade da sala.
  - `EnemyHarness`: divisão inteligente de alvos para o par de Lizalfos (`EnZf`, desbloqueando `*gEnZfInactiveParams` em 2+ jogadores) e distribuição de alvos em chefes de masmorra (*Twinrova*, *Bongo Bongo*, *Gohma*, *King Dodongo*, *Barinade*, *Volvagia*, *Ganon*, *Ganon2*).
- **Testes Automatizados (`tests/coop_tests.cpp`):** validação de scanner de skins, divisão de Lizalfos, divisão de chefes, chaves determinísticas de inimigos e ciclo Start/Stop do servidor embutido.

### Atualizado
- **Preview 3D Real de `.o2r` (`SkinPreview` + `ModelPreview`/`miniz`):** renderização texturizada real da malha `.o2r` selecionada (com seletor de idade `Adulto`/`Crianca`, rotação automática ou manual e fallback para `canvas`).
- **Notificações Nativas (SoH Mod Loader 1.3.0):** integração com `SohMenuApi::notify` (`src/ui/notifications.cpp`) para avisar erros, criação/entrada em sala Steam, convites e entrada de jogadores.
- **Steam & Amigos / Skins & Perfil:** botões diretos para cada amigo online na Steam (entra na sala se estiver hospedando ou hospeda e convida com 1 clique), campo de porta IP apenas numérico e nome padrão preenchido automaticamente com o nome da Steam.

## [2.0.0] - 2026-12-09

### Adicionado / Reescrito
- **Motor Completo `OOTServer` + `ZeldaOnline` Pré-linkado (`zo_image.h`):**
  - Substituído o protótipo `Anchor`/`EnemySync` pelo servidor real `OOTServer` (`oot_server_lib`) e pelo cliente completo `ZeldaOnline` (~130+ `ActorControllers` + `PlayerSkin` + 5 *patches* mínimos do engine 9.3.2 em `src/zo/engine_patches/`), pré-linkados via `tools/build_zo_image.py` em `1.196.032` bytes com `21` *redirects* sem colisão de hooks e zero alteração de tamanho nas structs do `soh.exe` (`AbiSideTables`).
  - Sincronização completa de mundo: carregar/arremessar pedras/vasos, blocos, bombas, portas, alavancas, inimigos e chefes.
- **Opções de Compartilhamento do Host (`Party & Sala`):**
  - Novos toggles `Compartilhar Itens, Baus e Progresso` (`shareItemsAndChests`) e `Compartilhar Rupees, Municao e Coracoes` (`shareAmmoRupeesHp`). Quando desativados, cada jogador coleta seus próprios baús, itens e rupees sem *softlock*; inimigos continuam sempre sincronizados.
- **Transferência Automática P2P de Skins `.o2r`:**
  - Novos pacotes `CLIENT_PACKET_SKIN_REQUEST` (44) / `CLIENT_PACKET_SKIN_CHUNK` (45) no `OOTServer` e `ZeldaOnlineClient`: se um jogador usar uma skin `.o2r` que o colega não possui, o arquivo é transferido automaticamente pela sessão e montado em runtime.
- **Pitch de Voz por Jogador (Local + Remoto):**
  - Cada jogador transmite seu multiplicador de pitch (`PPROP_SOUND_FREQUENCY` / `SERVER_PACKET_ACTOR_SOUND`) e `code_800F7260.c` aplica o pitch local sem sobrescrever as frequências das marionetes remotas.

### Corrigido (Playtest 2026-12-09)
- **Inimigos, Pedra Rolante e Aparição Imediata na Mesma Sala:** `Room_RequestNewRoom` e `func_800973FC` adicionados aos *redirects* (`z_room.c`, 23 redirects no total) + `ReloadSceneInPlace` ao autenticar pela primeira vez (`SERVER_PACKET_AUTH_RESPONSE`).
- **Crash aleatório (`0xC0000005`):** `ZeldaOnlineClient_OnActorDeleted` acoplado ao `Actor_Delete` (`z_actor.c`) para evitar ponteiros pendentes de atores destruídos.
- **Nametag Local Escurecida:** removida a exibição da tag sobre a cabeça do jogador local em `ChangeName`.
- **Desconexão do Host:** *timeout* de 12s em `ZNetworking` + limpeza de marionetes e `ReloadSceneInPlace` em `OnDisconnected()` para retornar ao jogo solo sem ficar preso como "Conectado".
- **Log por Instância & UI:** logs com dia/mês/hora/PID (`OcarinaCoop_DD-MM_HH-MM-SS_PID<pid>.log`) com toggle em `Sync & Combate`; removidos cabeçalhos `"=== ... ==="` e `"(Sem .bat)"`; `Enemy Harness` sempre ativo; *cooldown* de 10s nos convites de amigos Steam.

### Adicionado & Corrigido (Hyper-Sync & Polimento 2026-12-09)
- **Dungeons e Hyper-Sync:** `setupActors` não é mais descartado durante `ZeldaOnline_ShouldBlockSetupActors()` em `z_actor.c` (corrigindo teia da Deku Tree e inimigos sumindo), transições aguardam `SERVER_PACKET_ROOM_LOADED` e `GenericEnemyController` cobre qualquer `ACTORCAT_ENEMY` / `ACTORCAT_BOSS` restante.
- **Drops por Jogador (`ACTOR_EN_ITEM00`):** quebrar pedras/vasos/arbustos gera o drop para todos os jogadores da sala, cada um pegando o seu.
- **Skin no Inventário/Pausa:** `Player_DrawPauseImpl` (24º *redirect*) renderiza o modelo `.o2r` selecionado no menu de pausa.
- **Nametags:** `NameTag_RemoveAllByActorTag` -> `NameTag_RemoveAllForActor` eliminando empilhamento escuro.
- **Novas Opções:** **Modo PvP Mútuo** (ambos precisam ativar para mirar e causar dano entre si), **Ocultar Jogadores em Baús / Cutscenes** e **Notificar Itens Importantes**.

### Corrigido (2026-12-09 — Inventário, PvP Z-Target, Nametag & Convite Steam)
- **Crash ao Abrir Inventário:** corrigido ponteiro de esqueleto em `Player_DrawPauseImpl` (`localPlayer->skelAnime.skeleton`).
- **Nametag na Altura Correta & Cutscenes:** mantido `ACTOR_FLAG_ATTENTION_ENABLED` nos puppets e movida a ocultação/restauração da tag para `PuppetDraw`.
- **Mira Z-Target no PvP:** `Attention_FindActor` agora busca `ACTORCAT_PLAYER` (`Attention_Update` adicionado aos 25 *redirects*).
- **Convite Steam no 1º Clique:** `StartHostAndInvite` não perde mais `m_pendingInviteFriend` dentro de `StopRelay()`; removido o botão de overlay Steam.
- **Inventário / Menu de Pausa (`Player_DrawPause`):** corrigido *crash* de ABI substituindo o *redirect* interno `Player_DrawPauseImpl` por `Player_DrawPause`.
- **Notificações de Itens Importantes (`OOTServer` + `ZeldaOnline`):** `CLIENT_PACKET_STORY_SHARE_ITEM` e `CLIENT_PACKET_CHEST_OPENED` agora são repassados mesmo fora de Party ou com compartilhamento de consumíveis desativado, exibindo nomes legíveis (ex.: `Espada Kokiri`, `Estilingue`).
- **Visibilidade, Câmera PvP & Skin no Inventário:** removido retorno antecipado em `PuppetUpdate` (evitando marionete invisível após cutscene), adicionado `Actor_SetFocus` + `targetMode` para a câmera Z-target acompanhar o jogador no PvP, e aplicada a skin do inventário diretamente em `Player_DrawImpl` (`postLimbDraw == NULL`).

### Adicionado & Corrigido (2026-12-09 — Câmera PvP, Carregamento de Sala, Drops, Deku Scrub, Save Conjunto & Debug)
- **Câmera Z-Target no PvP (`z_camera.c` — `Camera_Battle1`):** alterado `anim->target->id > 0` para `anim->target->id >= 0` (25º *redirect* em `zo_image.h`), impedindo que `ACTOR_PLAYER` (`id == 0`) caia em `CAM_MODE_TARGET` com câmera travada.
- **Carregamento Imediato de Sala (`SERVER_PACKET_ROOM_LOADED`):** `ZeldaOnlineClient::HandlePacket` agora trata `SERVER_PACKET_ROOM_LOADED` desbloqueando `m_blockSceneSetupActors` imediatamente (sem esperar o *timeout*, que também foi reduzido de 90 para 25 frames).
- **Drops Coletáveis (`ACTOR_EN_ITEM00`):** `ZeldaOnlineClientSceneTriggers.cpp` agora cria drops remotos via `Item_DropCollectible(gPlayState, &dropPos, params | 0x8000)`, eliminando texturas estáticas flutuantes no mapa.
- **Harness de Deku Scrub (`HintScrubController.hpp`):** quando o Deku Scrub foge ou se rende (`EnHintnuts_Run` / `EnHintnuts_Freeze`), ambos os jogadores podem se aproximar, mirar com Z-target e conversar com ele normalmente.
- **Notificação de Save & Salvar em Conjunto:** novos pacotes `CLIENT_PACKET_SAVE_NOTIFY` / `SERVER_PACKET_SAVE_NOTIFY` (46) com hook `GameInteractor::OnSaveFile` e opção `"Salvar em Conjunto (Todos salvam juntos)"` em `Party & Sala` (`Save_SaveFile()`).
- **Aba Lateral `Debug` (`Co-op -> Debug`):** página dedicada com botões para disparar e testar todas as notificações disponíveis no mod.

### Corrigido (2026-12-09 — Notificação Limpa, Drops Únicos, Progresso de Dungeons & Inimigos Persistentes)
- **Notificação de Item Limpa (`coop_bridge.cpp`, `coop_menu.cpp`):** removida a duplicação de prefixo, exibindo apenas `Co-op: Jogador pegou: <item>`.
- **Contagem Duplicada de Itens e Drops (`ZeldaOnlineStoryCoop.cpp`, `ZeldaOnlineClient.cpp`, `ZeldaOnlineClientSceneTriggers.cpp`):** evitado o envio duplicado de `CLIENT_PACKET_STORY_SHARE_ITEM` em `StoryOnItemReceive` e de `"spawn"` em `SpawnActor`, além de passar `params & 0x7FFF` em `Item_DropCollectible` para inicializar gravidade, coleta e *despawn* normalmente.
- **Progresso de Dungeons Preservado (`OOTServer.hpp/.cpp`, `Scene.hpp/.cpp`, `ZeldaOnlineClient.cpp`):** `dungeonsReset` desativado por padrão (`false`), `MergeSceneFlags` no `CLIENT_PACKET_SET_ROOM_SCENE` e remoção da limpeza de `saved->swch`/`saved->clear` em `OnSceneInited`, mantendo baús, chaves e puzzles salvos entre recarregamentos.
- **Inimigos Não Despawnam Quando Apenas 1 Jogador Sai da Sala (`ZeldaOnlineClient.cpp`, `OOTServer.cpp`):** `OnActorKill` ignora atores de outras salas descarregadas na transição (`actor->room != curRoom.num`) e o servidor reatribui a liderança ao jogador que permaneceu na sala em vez de destruir o inimigo.
- **Auto-Follow no Debug (`Co-op -> Debug`):** adicionada a opção **"Seguir Outro Jogador (Auto-Follow)"** (`ZO_SetDebugFollowPlayer` + `OnGameFrameUpdate`), fazendo o personagem seguir automaticamente o outro jogador na mesma cena para testes.

### Adicionado & Corrigido (2026-12-09 — Lizalfos Ativos, Teleporte no Debug, Teleporte ao Conectar & Unstuck)
- **Lizalfos Congelados em Co-op (`enemy_harness.cpp`, `LizalfosController.hpp`):** removido o *write* errado em `k_EnZf_InactiveParams` (que apontava para `D_80B4A1B0` / `gEnZfSwapRequest` e travava ambos em `EnZf_SetupSheatheSword`) e implementada a divisão limpa em `LizalfosController` usando `gEnZfInactiveParams` / `gEnZfSwapRequest` apenas em 2+ jogadores na sala.
- **Teleporte para Jogador no Debug (`OOTServer.cpp`, `ZeldaOnlineBridge.cpp`, `coop_menu.cpp`):** `CLIENT_PACKET_TELEPORT_TO_PARTY_MEMBER` liberado para qualquer jogador online na sessão; a aba `Debug` agora lista os jogadores online com botões individuais `"Teleportar -> <Nome>"`.
- **Teletransportar para a Área do Host ao Conectar (`OOTServer.hpp/.cpp`, `Player.hpp`, `embedded_server.cpp`, `coop_menu.cpp`):** nova opção do Host em `Party & Sala` (`"Teletransportar Jogadores para minha area ao conectar (Host)"`) que envia o jogador recém-conectado para a cena/sala/posição do Host na entrada.
- **Botão `Unstuck` (`ZeldaOnlineBridge.cpp`, `coop_menu.cpp`):** adicionado botão **"Unstuck (Voltar para Ultima Porta)"** em `Sync & Combate` e `Debug` disparando `PlayerListAction::UnstuckMe`.
- **Combate 2v2 Dinâmico dos Lizalfos (`LizalfosController.hpp`, `enemy_harness.cpp`):** ambos os Lizalfos agora lutam simultaneamente contra jogadores distintos (`SendDeclineActorLeader` ao acumular ambos no mesmo jogador), impedindo que o segundo lagarto embainhe a espada e fuja; ao acertar o Lizalfos do colega, o aggro é trocado dinamicamente entre os dois jogadores.
- **Auto-Follow Melhorado (`ZeldaOnlineClient.cpp`):** velocidade aumentada (`7.5f`), entrada automática em portas (`ACTORCAT_DOOR` com `BTN_A`), travessia entre salas da mesma cena e teleporte automático caso o outro jogador mude de cena/área.
- **Desbloqueio de Porta dos Lizalfos (`LizalfosController.hpp`):** em `ENZF_ACTION_DIE`, verifica se o parceiro ainda está vivo (`partnerAlive`); só libera `*gEnZfInactiveParams = -1` (que aciona `Flags_SetSwitch` na porta) quando ambos os Lizalfos são derrotados.
- **Fix de Crash ao Matar o 2º Lizalfos (`LizalfosController.hpp`):** em `UpdateLeader`, sempre que `!partnerAlive || !hasSafeSibling`, `*gEnZfInactiveParams = -1` é garantido antes de `EnZf_SetupDie` rodar, evitando acesso a `actor.prev`/`actor.next` nulos e liberando a porta/música corretamente.
- **Origem do Nome In-Game (`Skins & Perfil` + `ZO_GetSavePlayerName`):** novo seletor `"Origem do Nome"` (`Steam` [padrão], `Nome do Save` decodificado de `gSaveContext.playerName` e `Personalizado`).
- **Padrões & Persistência Automática (`OcarinaCoop.cfg`):** `"Salvar em Conjunto"` e `"Teletransportar Jogadores para minha area ao conectar"` agora iniciam ativados por padrão (`1`), `"Modo PvP"` desativado (`0`), e todas as opções são salvas imediatamente em `OcarinaCoop.cfg` na pasta do jogo para persistirem entre sessões.

### Adicionado & Corrigido (2026-12-10 — Teleportes de Chefes/Inimigos Únicos e Revisão)
- **Teleportes (`Co-op -> Debug`):** 10 chefes e 20 inimigos únicos/mini-chefes. Entradas, salas e posições conferidas contra os dados de cena do `oot.o2r` (sem Master Quest; ainda não testados em jogo). O teleporte exige save carregado, não troca a idade do Link e não limpa flags (chefes derrotados/salas limpas aparecem vazios).
- **Rodízio de alvo dos chefes:** a troca voluntária não grava mais recusa de 30 s no servidor (antes, a 2ª rotação com 2 jogadores deixava o chefe sem dono e congelado); com 3+ jogadores segue a ordem de ID.
- **Reconquista por proximidade:** King Dodongo, Gohma e par de Stalfos não retomam o alvo logo após cedê-lo.
- **Volvagia:** o rodízio passou para `BossFd2` (antes era desfeito no frame seguinte).
- **Bongo Bongo:** sem troca durante a intro (travava os controles do líder). **Twinrova:** sem troca com o escudo espelhado carregado.
- **Deku Scrub:** a conversa no cliente não-líder não é mais consumida antes do jogo vê-la.
- **Compilação:** corrigidos os includes ausentes em `ZeldaOnlineBridge.cpp`.
- **Pendência conhecida:** os hooks do `EnemyHarness` (`src/coop/enemy_harness.cpp`) repassam direto quando conectado; o co-op real está nos `ActorControllers`.
- **Menu `Co-op` reorganizado:** seções com título e linha de destaque, barra de status colorida, textos com acentos e listas suspensas para os teleportes e testes de notificação (`Disparar todas` agora dispara as 13).

- **2026-12-10 (Pacotes de skin com voz por jogador):** `<jogo>\skinpacks\` (pasta ou `.zip`) é convertido em `skinpacks\.cache\<nome>_<hash>.skinpack.o2r` (`skin_pack.cpp`); voz trocada por nota só nos canais de voz (`zo/VoicePack.cpp`, hook em `Audio_ProcessNotes` com `audio_notes_thunk.asm`); sem alteração de tom em skin com voz; corrigido o tom local aplicado duas vezes; marionete passa a montar a skin mesmo antes de o ator existir. `coop_tests.exe` OK. NÃO testado em jogo (nem 1 nem 2 clientes).
- **Skin de outro jogador sumindo à distância:** o nível de detalhe era decidido pela skin de quem olha; agora vale a do jogador desenhado.
- **Diagnóstico do ataque sem parar (causa não identificada):** linha `[co-op inputdiag]` no `Ship of Harkinian.log` quando o botão B se repete ou fica preso.
- **Animação travada / ataque sem parar:** trocar de skin ou mexer no tom reiniciava a animação do Link em repetição. Agora só o esqueleto é trocado. A skin de outro jogador também passa a usar o esqueleto da idade dele.

- **2026-12-10 (v15, hospedar de novo / trocar de sala):** quem hospedava de novo sem se desconectar ficava fora da própria sala (`ZNetworking::Enable` ignorava o pedido e a conexão antiga caía depois), por isso não via os outros entrarem. `ZeldaOnlineClient::Connect` agora encerra a conexão anterior antes; entrar na sala de outro desconecta e para o servidor próprio; código de sala inválido não derruba a sala atual; uma recarga dupla de cena não deixa mais o dano de queda no vazio desligado. Teste `zo_net_tests` reproduz a falha. NÃO testado em jogo.

- **2026-12-10 (v16, relatos do teste a dois). NADA TESTADO EM JOGO:**
  - **Flare Dancer (crash no 2º jogador):** as labaredas deixaram de ser atores de rede (nasciam sem o chefe "pai"); agora cada cliente cria as suas como filhas do chefe.
  - **Dark Link:** cada jogador luta com o próprio. Quem vence primeiro vira fantasma (pisca, não age nem leva dano, vê o Dark Link do outro) até o outro vencer; só então o portão abre (`src/zo/DarkLinkDuel.hpp`).
  - **Nabooru Knuckle:** o 2º jogador acompanha a troca cena/luta/derrota (antes ficava invisível ou travando).
  - **Dead Hand:** o outro jogador bate na mão e solta quem foi agarrado.
  - **Deku Scrubs:** quem não lidera consegue conversar (comerciante e dica); os três do quebra-cabeça somem para os dois.
  - **Itens duplicados:** o drop repetido a partir do estado remoto não é mais criado; o espelhado pelo líder é o único. Escudo/túnica engolidos por Like Like continuam só do dono.

- **2026-12-10 (v17, regras do duelo do Dark Link). NÃO TESTADO EM JOGO:** o vencedor espera todos os jogadores (os da party, ou todos fora de party), mesmo os que ainda não entraram na sala; a vitória é avisada pelo servidor de qualquer cenário (pacote 47). Fantasma só dentro da sala, com a porta de volta liberada e a de avanço trancada; voltar à sala não recria o seu Dark Link. Desconectar enquanto fantasma não abre mais o portão; corrigido com randomizer de inimigos/crowd control.

- **2026-12-10 (v18, duelo do Dark Link). NÃO TESTADO EM JOGO:** corrigido o personagem que ficava invisível para sempre (o efeito usava PLAYER_STATE2_DISABLE_DRAW, que o jogo não limpa); o fantasma agora é só um tom azulado, apenas dentro da sala do duelo. Enquanto os dois lutam, um não vê, não ouve e não colide com o outro (nome, bússola, sons, ocarina, flechas, bombas, hookshot, bumerangue). Quem vence passa a ver o amigo lutando.

- **2026-12-10 (v19). Compila e testes OK; NADA TESTADO COM DOIS JOGADORES:**
  - Steam: eventos tratados em dobro (log) agora uma vez só; quem hospeda não recebe mais "entrou na sala"; a entrada conecta mesmo com o menu fechado; convite aceito / "Entrar no jogo" na Steam passa a conectar.
  - Debug: "Puxar <jogador> até mim".
  - Magia: Din, Farore e Nayru aparecem no outro jogador (só visual, não causam dano).
  - Skins: as recebidas ficam em .ocarinacoop/received (apagado ao abrir e fechar o jogo); botão "Baixar" em Skins & Perfil salva em mods/Skins (pacotes vêm como .zip do dono, que precisa estar online); barra de progresso.

- **2026-12-10 (v20).** Nomes de pacote inteiros (limite 32 -> 64; nome de arquivo 64 -> 128). **Testado com dois jogos na mesma máquina (conexão por IP):** ver um ao outro, "Puxar jogador" (inclusive entre cenários), skin da Miku recebida em cache, botão Baixar (zip idêntica à original), cache apagado na abertura seguinte, Din's Fire e Nayru's Love. **Não testado:** Steam entre duas contas, convite, Farore, duelo do Dark Link, barra de progresso (a transferência é rápida demais em rede local).
