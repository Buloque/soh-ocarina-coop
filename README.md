<p align="center">
  <img src="docs/images/icon.png" width="128" alt="Ícone do Ocarina Co-op">
</p>

<h1 align="center">Ocarina Co-op</h1>

<p align="center">Jogue Ocarina of Time com um amigo no Ship of Harkinian.</p>

<p align="center">
  <img src="docs/images/juntos.png" width="900" alt="As duas telas lado a lado: os dois Links na mesma sala, cada um vendo o nome do outro">
</p>

É um mod para o Ship of Harkinian 9.3.2, como plugin do
[SoH Mod Loader](https://github.com/Buloque/soh-mod-loader). O `soh.exe` não é alterado.

É uma adaptação do [Ocarina of Time Story Co-op](https://github.com/cranebeaker/ocarina-coop), de **cranebeaker**,
que por sua vez usa o netcode do [ShipwrightOnline](https://github.com/lukegrahamSydney/ShipwrightOnline), de
**lukegrahamSydney**. O modo cooperativo é trabalho deles; este repositório o leva para o mod loader e acrescenta
recursos.

## O que faz

- Inimigos, chefes, blocos, bombas, portas e interruptores sincronizados.
- Jogar por Steam (sem abrir portas no roteador) ou por IP / LAN, com o servidor dentro do próprio mod.
- **Cair em vez de morrer** (opção do host): quem chega a zero de vida fica no chão, e o parceiro segura A para
  levantá-lo, com 15% da vida.
- **Cutscenes em conjunto** (opção do host): quando um jogador dispara uma cutscene, o outro é puxado e assiste
  também. Em Gohma e King Dodongo a apresentação espera e começa junta.
- Skins `.o2r` e pacotes de skin com voz, com prévia 3D e tom de voz ajustável.
- Compartilhamento de itens, rupees e corações, PvP e outras opções, na aba **Co-op** do menu Esc.

## Imagens

| A mesma sala nas duas telas | A magia de um aparece para o outro |
| --- | --- |
| ![Um jogador na terra e outro sobre a lava, vistos um pelo outro](docs/images/mesma-sala.png) | ![Nayru's Love visto pelo parceiro](docs/images/magias.png) |

## Como usar

Abra o menu com Esc e entre na aba **Co-op**. Um jogador hospeda e os outros entram.

### 1. Conectar (Steam & Amigos)

<img src="docs/images/menu-steam.png" width="640" alt="Página Steam & Amigos, com os nomes dos amigos ocultados">

- **Pela Steam:** quem hospeda clica em **Hospedar via Steam** e manda o código da sala. O outro cola em **Código** e clica em **Entrar pelo Código**, ou usa a lista de amigos para convidar ou entrar.
- **Por IP / LAN:** quem hospeda clica em **Hospedar IP / LAN**. O outro digita o IP e a porta (padrão 21050) e conecta.

### 2. Jogar junto (Party & Sala)

<img src="docs/images/menu-party.png" width="640" alt="Página Party & Sala">

Inimigos, chefes e objetos já são sincronizados só por estar conectado. A party serve para **dividir o progresso**:

- Um jogador clica em **Criar Party** e convida o outro na lista de jogadores, que aceita o convite.
- **Itens, baús e progresso:** o que um pega vale para a party. Só funciona com party.
- **Rupees, munição e corações:** compartilha também os consumíveis. Precisa da opção acima.
- **Salvar em conjunto:** quando um salva, todos salvam.
- **Trazer quem entrar até mim:** quem entra aparece onde o host está.
- **Notificar itens importantes:** avisa quando alguém pega um item importante.

### 3. Nome, voz e skin (Skins & Perfil)

<img src="docs/images/menu-skins.png" width="640" alt="Página Skins & Perfil com a prévia de uma skin">

- **Origem do nome:** o nome que os outros veem pode vir da Steam, do save ou ser digitado.
- **Alterar o tom da voz:** deixa a voz do seu Link mais grave ou mais aguda, para você e para os outros. Há botões prontos: **Grossa**, **Normal** e **Fina**.
- **Skin:** lista os `.o2r` e os pacotes em `mods\Skins`, com prévia 3D de criança e adulto. Quem não tem a sua skin a recebe de você.

### 4. Regras do jogo (Sync & Combate)

<img src="docs/images/menu-sync.png" width="640" alt="Página Sync & Combate">

"Cair em vez de morrer", as cutscenes em conjunto e o inventário com o jogo ao fundo vêm ligados. As capturas são da 1.0.0 e alguns textos mudaram.

- **PvP:** vale entre dois jogadores quando os dois ativam.
- **Ocultar jogadores em baús e cutscenes:** esconde o parceiro nessas horas.
- **Cair em vez de morrer (host):** com a vida zerada você fica no chão. O parceiro chega perto e segura A para levantar, e você volta com 15% da vida. Precisa de alguém de pé na mesma sala.
- **Cutscenes em conjunto e puxar o parceiro (host):** quem dispara uma cutscene não espera; o outro, da mesma idade, é puxado e começa a assistir alguns segundos depois. Em Gohma e King Dodongo, quem chega primeiro espera e a apresentação começa junta. Nos outros chefes o parceiro é só puxado. Ficam de fora o voo da coruja, as canções de teletransporte, a troca de idade, as corridas e os minijogos.
- **Ícone de quem caiu:** coração que enche, com os segundos, ou coração que esvazia.
- **Inventário com o jogo ao fundo:** experimental.
- **Visual do fantasma:** como aparece quem já venceu o Dark Link e está esperando os outros.
- **Voltar para a última porta:** use se ficar preso.
- **Gravar log:** desligado por padrão; ligue para descobrir problemas. **Abrir pasta de logs** leva aos arquivos.

As opções marcadas com **(host)** valem para todos e só quem hospeda altera. Em uma party, quem altera é o host da party.

## Requisitos

- **Ship of Harkinian 9.3.2 oficial** (SoH-Dewey-Charlie-Win64). Não funciona em outras versões nem no executável do
  Ocarina Story Co-op.
- [SoH Mod Loader](https://github.com/Buloque/soh-mod-loader/releases/latest), versão mais recente.
- A **mesma versão do mod** em todos os jogadores.
- Para jogar pela Steam: a Steam aberta. Se não houver um `steam_api64.dll` (arquivo da Valve) ao lado do
  `soh.exe`, o mod da release cria um.

## Instalar

1. Instale o SoH Mod Loader na pasta do `soh.exe`.
2. Feche o jogo, baixe o zip em [Releases](https://github.com/Buloque/soh-ocarina-coop/releases/latest) e extraia na
   mesma pasta.
3. Abra o jogo, aperte Esc e use a aba **Co-op**: um jogador hospeda, o outro entra.

Para remover, apague `plugins\70_OcarinaCoop.dll`.

### Pacotes de skin (modelo adulto/criança + voz)

Coloque em `mods\Skins\` um `.zip` com os `.o2r` do pacote (nomes `*-adult-model*`, `*-adult-voice*`,
`*-child-model*`, `*-child-voice*`). O nome do zip vira o nome da skin. Não deixe esses `.o2r` soltos em `mods\`: lá o
jogo troca a voz de todos.

## Limites conhecidos

- Foi testado por uma pessoa, com dois jogos no mesmo computador.
- Em salas de fundo pré-renderizado o outro jogador já ficou invisível algumas vezes; a causa não foi encontrada.
- "Inventário com o jogo ao fundo" é experimental.

## Compilar

Este repositório não traz arquivos do Ship of Harkinian. Os que o mod modifica são refeitos a partir do seu código
do Ship mais os [`patches/`](patches/). Precisa de Visual Studio 2022, CMake, Python e Git, e em `upstream\`:

| Pasta | Origem |
| --- | --- |
| `upstream\Shipwright-9.3.2` | [HarbourMasters/Shipwright](https://github.com/HarbourMasters/Shipwright), tag `9.3.2`, com submódulos |
| `upstream\ocarina-coop` | [cranebeaker/ocarina-coop](https://github.com/cranebeaker/ocarina-coop), commit `c1ea8ec` |
| `upstream\vanilla-mouse-keyboard` | [Buloque/vanilla-mouse-keyboard](https://github.com/Buloque/vanilla-mouse-keyboard) (usa o prelinker em `dll/`) |

E o `soh.exe` 9.3.2 oficial com o seu `debug\soh.pdb` em `test_env\client1\`.

```powershell
python tools/apply_engine_patches.py
```

```powershell
python tools/build_zo_image.py
```

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build --config Release
```

Para o mod criar o `steam_api64.dll` sozinho, coloque o arquivo do Steamworks SDK em `third_party\steam\` antes de
configurar o CMake. Ele não faz parte deste repositório.

A compilação a partir de um clone limpo ainda não foi testada.

## Créditos

- [cranebeaker](https://github.com/cranebeaker/ocarina-coop): Ocarina of Time Story Co-op, base deste mod.
- [lukegrahamSydney](https://github.com/lukegrahamSydney/ShipwrightOnline): ShipwrightOnline, o netcode.
- [HarbourMasters](https://github.com/HarbourMasters/Shipwright): Ship of Harkinian.
- [miniz](third_party/miniz/LICENSE) e [JSON for Modern C++](https://github.com/nlohmann/json).

Os projetos de cranebeaker e lukegrahamSydney não publicam uma licença; os direitos sobre o código deles continuam
com eles. Este repositório não concede licença sobre esse código. Se você é o autor e quer que algo seja removido ou
creditado de outra forma, abra uma issue.

Documentos: [mudanças](CHANGELOG.md), [arquitetura](docs/ARCHITECTURE.md) e
[compatibilidade de hooks](docs/HOOK_COMPATIBILITY.md).

Projeto independente, sem vínculo com a Nintendo ou com a equipe do Ship of Harkinian. Não inclui nenhum arquivo do
jogo.
