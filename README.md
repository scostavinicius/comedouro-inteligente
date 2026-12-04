# Comedouro Inteligente com ESP32 (SmartPet Feeder)

Comedouro automático para gatos. Cada gato usa uma tag RFID na coleira; o comedouro reconhece o gato, libera a porção de ração do perfil dele (controlada por uma balança) e envia o histórico para um dashboard no **Adafruit IO**. Quando não há movimento por 60 s, o ESP32 entra em *deep sleep* e acorda pelo sensor de presença.

> Projeto em desenvolvimento: o circuito foi feito no simulador [Wokwi](https://wokwi.com/projects/480681500123448321) e deve mudar ao ser montado na prática.

## Funcionalidades

- Identificação do gato por **RFID** (MFRC522).
- Dosagem por peso: o **servo** abre a comporta e a **balança (HX711)** fecha quando atinge a porção do gato (limite de 20 s).
- **Troca de modo pelo dashboard** (botões no Adafruit IO) ou **por cliques** no botão físico, que funciona offline (Normal → Cadastro → Calibração → Normal).
- **Cadastro completo dos gatos** (tag, nome, perfil e porção) salvo na memória flash e editável pelo dashboard, sem alterar o código.
- **Calibração da balança** pelo dashboard ou pelo botão, com o fator salvo na memória flash.
- **Economia de energia**: deep sleep após 60 s sem movimento, despertar pelo **sensor PIR**.
- **Dashboard no Adafruit IO**: histórico de alimentações com horário, último gato, porção liberada, status do comedouro e resumo do dia de cada gato.
- Funciona **offline**: sem internet o comedouro continua alimentando; só o dashboard deixa de atualizar.

## Componentes e ligações

| Componente | Função | Pinos do ESP32 |
|---|---|---|
| MFRC522 (RFID) | Lê a tag do gato | SS=5, SCK=18, MOSI=32, MISO=19, RST=21 |
| Servo | Comporta (0° fechada, 90° aberta) | 12 |
| HX711 + célula de carga 5 kg | Balança | DT=23, SCK=22 |
| Sensor PIR | Presença / despertar | 33 |
| Botão | Troca de modo (ciclo de cliques) | 13 (outro lado no GND) |
| LED verde | Modo normal | 26 |
| LED vermelho | Modo cadastro | 27 |
| LED azul | Calibração (piscando) / deep sleep (aceso) | 25 |

LEDs com resistor de 220 Ω. Na simulação tudo é alimentado em 3,3 V; **na montagem real o servo e o PIR precisam de 5 V** (servo com fonte própria e GND em comum com o ESP32).

> O GPIO 12 (servo) é um pino de *boot* do ESP32: se estiver em nível alto ao ligar, a placa pode não iniciar. Se isso acontecer, troque o servo para outro pino (ex.: 4, 14 ou 15).

## Estrutura do repositório

| Arquivo | Conteúdo |
|---|---|
| `sketch.ino` | Código do ESP32 |
| `diagram.json` | Circuito do Wokwi |
| `libraries.txt` | Bibliotecas usadas pelo Wokwi |
| `secrets.example.h` | Modelo das credenciais do Adafruit IO |
| `secrets.h` | Suas credenciais (**não versionado**, ver `.gitignore`) |
| `docs/comandos-dashboard.md` | Referência dos comandos aceitos pelo dashboard |

## Como rodar no Wokwi

1. Crie um projeto ESP32 no Wokwi (ou abra o projeto do grupo) e copie `sketch.ino`, `diagram.json` e `libraries.txt`.
2. Clique no **"+"** ao lado das abas → *New file* → `secrets.h` e cole o conteúdo de `secrets.example.h`, preenchendo seu usuário e sua AIO Key.
3. Inicie a simulação e abra o Serial Monitor. Devem aparecer `conectado!`, `Relogio sincronizado` e `Adafruit IO conectado!`.
4. **Alimentar:** clique no leitor RFID e escolha uma tag. Durante a dosagem, clique na balança e **aumente o peso** para simular a ração caindo.
5. **Cadastrar tag:** clique no botão ou no botão `Cadastro` do dashboard (LED vermelho) e aproxime a tag nova. O comedouro volta sozinho ao modo normal. A tag nova fica bloqueada até você definir a porção pelo feed `config` (ver [Gatos cadastrados](#gatos-cadastrados)).
6. **Calibrar a balança:** veja a seção abaixo.
7. **Deep sleep:** espere 60 s sem acionar o PIR (LED azul acende); clique no PIR para acordar.

No Wokwi a rede é sempre `Wokwi-GUEST`, sem senha. No projeto físico, altere `WIFI_SSID` e `WIFI_SENHA` no início do `sketch.ino`.

## Modos, botão e dashboard

O modo pode ser trocado pelo dashboard (forma principal) ou pelo botão físico (alternativa offline). Cada clique no botão avança para o próximo modo:

```
Normal ──clique──► Cadastro ──clique──► Calibração ──clique──► Normal
(verde)            (vermelho)           (azul piscando)
```

| Modo | O que faz | LED |
|---|---|---|
| **Normal** | Alimenta os gatos pelo RFID; dorme após 60 s sem movimento | Verde |
| **Cadastro** | Registra a próxima tag aproximada e volta sozinho ao Normal | Vermelho |
| **Calibração** | Ajusta a balança (RFID desligado, não dorme) | Azul piscando |

No dashboard, cada ação tem seu próprio botão no feed `comando`, sem precisar seguir o ciclo:

| Botão do dashboard | Equivale no botão físico |
|---|---|
| `normal` | - (volta direto ao Normal) |
| `cadastro` | 1 clique no Normal |
| `tara` | Clique no Cadastro |
| `calibrar` | Clique na Calibração (só vale nesse modo) |

**Como calibrar:**

1. Esvazie a balança.
2. Faça a **tara**: botão `tara` do dashboard, ou clique até o LED vermelho (Cadastro) e clique de novo. O LED azul começa a piscar.
3. Coloque o peso de referência (`PESO_REFERENCIA_G`, 199 g) e use o botão `calibrar` (ou clique no botão físico): o fator é calculado, salvo na memória e o comedouro volta ao Normal.

Se o último clique for dado sem peso na balança, a calibração é recusada e o fator antigo é mantido; por isso, cliques a mais nunca estragam a calibração. Enquanto a balança nunca foi calibrada, é usado o fator padrão `FATOR_PADRAO` (0.42, o valor do Wokwi).

O botão tem debounce por estado estável (40 ms) e cliques feitos durante a dosagem ou a calibração são ignorados.

Comandos do dashboard que chegam nos primeiros 3 s após o ESP32 conectar ao Adafruit IO são ignorados, para não repetir um comando antigo (ex.: uma `tara`) ao acordar do deep sleep. Dormindo, o ESP32 não recebe comandos: acorde-o pelo PIR antes.

## Dashboard no Adafruit IO

1. Crie uma conta em [io.adafruit.com](https://io.adafruit.com) e copie o usuário e a chave (ícone da chave amarela, *My Key*) para o `secrets.h`.
2. Em **Feeds → New Feed**, crie os feeds abaixo com estes nomes exatos:

| Feed | Exemplo de valor | Bloco sugerido |
|---|---|---|
| Feed | Sentido | Exemplo de valor | Bloco sugerido |
|---|---|---|---|
| `historico` | ESP32 → dashboard | `14:32 \| Aurora \| 20.0 g` (e alertas e respostas do `config`) | Stream |
| `ultimo-gato` | ESP32 → dashboard | `Aurora (14:32)` | Text |
| `porcao` | ESP32 → dashboard | `20.0` | Line Chart |
| `status` | ESP32 → dashboard | `Modo normal` / `Modo cadastro` / `Dormindo` | Text |
| `resumo-hoje` | ESP32 → dashboard | `Aurora 40.0g/2x \| Bento 15.0g/1x` | Text |
| `comando` | dashboard → ESP32 | `normal`, `cadastro`, `tara`, `calibrar` | Momentary Button (um por comando) |
| `config` | dashboard → ESP32 | `4 porcao 25` | Text |

3. Em **Dashboards → New Dashboard**, abra o dashboard, clique na engrenagem → **Create New Block** e adicione um bloco para cada feed. Para o `comando`, crie 4 blocos **Momentary Button**, cada um com *Press Value* igual ao comando e *Release Value* vazio.

Os comandos aceitos pelos feeds `comando` e `config` estão em [docs/comandos-dashboard.md](docs/comandos-dashboard.md).

O resumo do dia é zerado automaticamente à meia-noite (horário de Brasília, obtido via NTP).

Limites do plano grátis: 10 feeds (o projeto usa 7), 30 envios por minuto e 30 dias de histórico. Cada alimentação usa 4 envios.

## Gatos cadastrados

Cada gato tem tag, nome, perfil e porção, salvos juntos na memória flash (até 10 gatos). Na primeira execução o cadastro começa com:

| Posição | Gato | Perfil | Porção | Tag padrão |
|---|---|---|---|---|
| 1 | Aurora | Peso normal | 20 g | `01020304` |
| 2 | Bento | Sobrepeso | 15 g | `11223344` |
| 3 | Cristal | Filhote | 10 g | `55667788` |

Quem já tinha tags salvas pela versão anterior do código as mantém: elas são convertidas para o novo formato na primeira execução.

- **Adicionar um gato:** cadastre a tag (modo Cadastro). Ela entra como "Gato N" com porção 0, ou seja, **bloqueada**, até você definir a porção.
- **Configurar:** pelo feed `config`, ex.: `4 nome Dora`, `4 porcao 25`. A posição de cada gato aparece com `listar`.
- **Trocar a tag** de um gato (`4 tag`) ou **removê-lo** (`4 remover`) também é feito pelo `config`.

O perfil é só uma anotação (ex.: "Sobrepeso"): quem define quanto o gato come é a porção. A lista completa de comandos está em [docs/comandos-dashboard.md](docs/comandos-dashboard.md).

## Segurança

- Nunca coloque a AIO Key no `sketch.ino` nem faça commit do `secrets.h`.
- Projetos salvos no Wokwi podem ser vistos por quem tiver o link; se a chave for exposta, use **Regenerate Key** no Adafruit IO.

## Próximos passos

- Sinalizar nos LEDs a dosagem em andamento (ex.: verde piscando) e tag desconhecida (vermelho pisca).
- Dividir o `resumo-hoje` em partes: a biblioteca MQTT envia no máximo ~150 bytes por mensagem, e com muitos gatos configurados (ou nomes longos) o resumo pode não ser enviado.
- Tornar a dosagem não bloqueante (hoje o sistema fica até 20 s parado dosando).
- Adaptar a alimentação (5 V) para o circuito físico.
- Se o ESP32 não iniciar com o servo conectado, mover o servo do GPIO 12 (pino de boot) para o 16 ou 17, que ficaram livres.
