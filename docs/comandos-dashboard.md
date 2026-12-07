# Comandos do dashboard (Adafruit IO)

O comedouro recebe comandos por dois feeds do Adafruit IO: `comando` (troca de modo) e `config` (cadastro dos gatos).

## Feed `comando`: troca de modo

No dashboard, crie um bloco **Momentary Button** por comando, com *Press Value* igual ao comando e *Release Value* vazio.

| Comando | O que faz |
|---|---|
| `normal` | Volta ao modo Normal (LED verde) |
| `cadastro` | Entra no modo Cadastro: a próxima tag lida é cadastrada (LED vermelho) |
| `tara` | Faz a tara com a balança **vazia** e entra na Calibração (LED azul piscando) |
| `calibrar` | Com o peso de referência (199 g) na balança, calcula e salva o fator e volta ao Normal. Só vale na Calibração |

Os comandos não diferenciam maiúsculas de minúsculas. Um comando desconhecido gera um aviso no `historico`.

## Feed `config`: cadastro dos gatos

No dashboard, crie um bloco **Text** ligado ao feed `config`, digite o comando e aperte Enter. Se o bloco não deixar digitar, abra o feed em **Feeds → config → Add Data**.

`n` é a posição do gato, começando em 1; use `listar` para ver as posições. As respostas, de sucesso ou de erro, aparecem no bloco do `historico`.

| Comando | O que faz | Exemplo |
|---|---|---|
| `listar` | Mostra todos os gatos: posição, nome, porção e tag | `listar` |
| `n nome <nome>` | Renomeia o gato (até 15 caracteres) | `4 nome Dora` |
| `n perfil <perfil>` | Troca o perfil (até 15 caracteres) | `4 perfil Filhote` |
| `n porcao <gramas>` | Define a porção, de 0 a 200 g. **0 bloqueia** a alimentação | `4 porcao 25` |
| `n tag` | Entra em Cadastro; a próxima tag lida passa a ser desse gato | `4 tag` |
| `n remover` | Remove o gato; os seguintes sobem uma posição, levando junto os totais do dia | `2 remover` |

## Observações

- Tag nova cadastrada entra como "Gato N", **bloqueada** (porção 0), até receber `n porcao <gramas>`.
- Espere cerca de 3 s depois que o ESP32 conectar ao Adafruit IO (`Adafruit IO conectado!` no Serial): mensagens que chegam antes são ignoradas, para não repetir um comando antigo ao acordar do deep sleep.
- Dormindo (LED azul aceso fixo), o ESP32 não recebe comandos: acorde-o pelo sensor de presença (PIR).
- Depois de um `remover`, use `listar`: a numeração dos gatos muda.
- Sair do modo Cadastro (por `normal` ou removendo um gato) cancela uma troca de tag pendente.
- Sem internet não há como trocar de modo: o comedouro fica no modo em que estava e continua alimentando os gatos já configurados.
