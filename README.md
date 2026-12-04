# Comedouro Inteligente com ESP32 (SmartPet Feeder)

Comedouro automático para gatos. Cada gato usa uma tag RFID na coleira; o comedouro reconhece o gato, libera a porção de ração do perfil dele (controlada por uma balança) e envia o histórico para um dashboard no **Adafruit IO**. Quando não há movimento por 60 s, o ESP32 entra em *deep sleep* e acorda pelo sensor de presença.

> Projeto em desenvolvimento: o circuito foi feito no simulador [Wokwi](https://wokwi.com/projects/480681500123448321) e deve mudar ao ser montado na prática.

## Funcionalidades

- Identificação do gato por **RFID** (MFRC522).
- Dosagem por peso: o **servo** abre a comporta e a **balança (HX711)** fecha quando atinge a porção do gato (limite de 20 s).
- **Troca de modo por cliques** no botão (Normal → Cadastro → Calibração → Normal).
- **Modo cadastro** para registrar novas tags (salvas na memória flash).
- **Calibração da balança** pelo próprio botão, com o fator salvo na memória flash.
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

## Como rodar no Wokwi

1. Crie um projeto ESP32 no Wokwi (ou abra o projeto do grupo) e copie `sketch.ino`, `diagram.json` e `libraries.txt`.
2. Clique no **"+"** ao lado das abas → *New file* → `secrets.h` e cole o conteúdo de `secrets.example.h`, preenchendo seu usuário e sua AIO Key.
3. Inicie a simulação e abra o Serial Monitor. Devem aparecer `conectado!`, `Relogio sincronizado` e `Adafruit IO conectado!`.
4. **Alimentar:** clique no leitor RFID e escolha uma tag. Durante a dosagem, clique na balança e **aumente o peso** para simular a ração caindo.
5. **Cadastrar tag:** clique no botão (LED vermelho) e aproxime a tag nova. O comedouro volta sozinho ao modo normal.
6. **Calibrar a balança:** veja a seção abaixo.
7. **Deep sleep:** espere 60 s sem acionar o PIR (LED azul acende); clique no PIR para acordar.

No Wokwi a rede é sempre `Wokwi-GUEST`, sem senha. No projeto físico, altere `WIFI_SSID` e `WIFI_SENHA` no início do `sketch.ino`.

## Modos e botão

Cada clique no botão avança para o próximo modo:

```
Normal ──clique──► Cadastro ──clique──► Calibração ──clique──► Normal
(verde)            (vermelho)           (azul piscando)
```

| Modo | O que faz | LED |
|---|---|---|
| **Normal** | Alimenta os gatos pelo RFID; dorme após 60 s sem movimento | Verde |
| **Cadastro** | Registra a próxima tag aproximada e volta sozinho ao Normal | Vermelho |
| **Calibração** | Ajusta a balança (RFID desligado, não dorme) | Azul piscando |

**Como calibrar:**

1. Esvazie a balança.
2. Clique até o LED vermelho (Cadastro) e clique de novo: a **tara** é feita nesse clique e o LED azul começa a piscar.
3. Coloque o peso de referência (`PESO_REFERENCIA_G`, 199 g) e clique: o fator é calculado, salvo na memória e o comedouro volta ao Normal.

Se o último clique for dado sem peso na balança, a calibração é recusada e o fator antigo é mantido; por isso, cliques a mais nunca estragam a calibração. Enquanto a balança nunca foi calibrada, é usado o fator padrão `FATOR_PADRAO` (0.42, o valor do Wokwi).

O botão tem debounce por estado estável (40 ms) e cliques feitos durante a dosagem ou a calibração são ignorados.

## Dashboard no Adafruit IO

1. Crie uma conta em [io.adafruit.com](https://io.adafruit.com) e copie o usuário e a chave (ícone da chave amarela, *My Key*) para o `secrets.h`.
2. Em **Feeds → New Feed**, crie os feeds abaixo com estes nomes exatos:

| Feed | Exemplo de valor | Bloco sugerido |
|---|---|---|
| `historico` | `14:32 \| Aurora \| 20.0 g` (e alertas) | Stream |
| `ultimo-gato` | `Aurora (14:32)` | Text |
| `porcao` | `20.0` | Line Chart |
| `status` | `Modo normal` / `Modo cadastro` / `Dormindo` | Text |
| `resumo-hoje` | `Aurora 40.0g/2x \| Bento 15.0g/1x \| Cristal 0.0g/0x` | Text |

3. Em **Dashboards → New Dashboard**, abra o dashboard, clique na engrenagem → **Create New Block** e adicione um bloco para cada feed.

O resumo do dia é zerado automaticamente à meia-noite (horário de Brasília, obtido via NTP).

Limites do plano grátis: 10 feeds, 30 envios por minuto e 30 dias de histórico. Cada alimentação usa 4 envios.

## Gatos cadastrados

Os perfis ficam nos arrays `nomes`, `perfis` e `porcoes` do `sketch.ino`, na mesma ordem das tags salvas:

| Posição | Gato | Perfil | Porção | Tag padrão |
|---|---|---|---|---|
| 0 | Aurora | Peso normal | 20 g | `01020304` |
| 1 | Bento | Sobrepeso | 15 g | `11223344` |
| 2 | Cristal | Filhote | 10 g | `55667788` |

Para adicionar um gato, inclua uma linha nos três arrays; o resto do código e o dashboard se ajustam sozinhos. Tags cadastradas pelo botão sem perfil correspondente são reconhecidas, mas a alimentação fica bloqueada.

## Segurança

- Nunca coloque a AIO Key no `sketch.ino` nem faça commit do `secrets.h`.
- Projetos salvos no Wokwi podem ser vistos por quem tiver o link; se a chave for exposta, use **Regenerate Key** no Adafruit IO.

## Próximos passos

### 1. Troca de modo remota (Adafruit IO)

O modo local (ciclo de cliques no botão) já está pronto; falta o remoto, que fica como forma principal, com o botão como alternativa offline.

- Criar o feed `comando` (total de 6 feeds, dentro do limite de 10 do plano grátis).
- No dashboard, um bloco **Momentary Button** por ação, cada um enviando um texto: `normal`, `cadastro`, `tara`, `calibrar`.
- No ESP32, assinar o feed com `Adafruit_MQTT_Subscribe` e ler com `mqtt.readSubscription(10)` (timeout curto para não travar o loop); cada comando chama `mudarModo()` / `realizarTara()` / `calcularCalibracao()`.
- **Ignorar o último valor do feed ao reconectar**, para não repetir um comando antigo (ex.: uma `tara`) ao acordar do deep sleep.
- Dormindo o ESP32 não recebe comandos: é preciso acordá-lo pelo PIR antes. Fora do modo Normal ele já não dorme.

### 2. Cadastro completo dos animais

Hoje só a **tag** é cadastrada; nome, perfil e porção ficam fixos nos arrays `nomes`, `perfis` e `porcoes`, ligados às tags pela ordem. Da 4ª tag em diante a alimentação fica bloqueada.

- Juntar os dados de cada gato em uma `struct` (UID, nome, perfil, porção) e salvar tudo na flash.
- Permitir definir nome e porção sem alterar o código, pelo dashboard (feed `config` + bloco de texto, recebido via `Adafruit_MQTT_Subscribe`).
- Permitir remover uma tag ou trocar o gato associado a ela.
- Alternativa simples já usada em uma versão anterior: perfis padrão para as 10 posições ("Gato 4" … "Gato 10", 20 g cada), para que qualquer tag cadastrada possa comer.

### 3. Melhorias menores

- Sinalizar nos LEDs a dosagem em andamento (ex.: verde piscando) e tag desconhecida (vermelho pisca).
- Tornar a dosagem não bloqueante (hoje o sistema fica até 20 s parado dosando).
- Adaptar a alimentação (5 V) para o circuito físico.
- Se o ESP32 não iniciar com o servo conectado, mover o servo do GPIO 12 (pino de boot) para o 16 ou 17, que ficaram livres.
