
#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include "HX711.h"
#include "esp_sleep.h"
#include "driver/gpio.h"

// Dashboard (Adafruit IO)
#include <WiFi.h>
#include <time.h>
#include "Adafruit_MQTT.h"
#include "Adafruit_MQTT_Client.h"

// ==========================================
// WIFI E ADAFRUIT IO
// ==========================================

// No Wokwi a rede e sempre "Wokwi-GUEST", sem senha.
// No projeto real, troque pela rede de casa.
#define WIFI_SSID     "Wokwi-GUEST"
#define WIFI_SENHA    ""

// AIO_USUARIO e AIO_CHAVE ficam em secrets.h, que NAO vai
// para o GitHub. Copie secrets.example.h para secrets.h
// e preencha com os dados do Adafruit IO.
#include "secrets.h"

#define AIO_SERVIDOR  "io.adafruit.com"
#define AIO_PORTA     1883

// Fuso horario de Brasilia (UTC-3, sem horario de verao)
const long FUSO_HORARIO = -3 * 3600;

// ==========================================
// PINOS
// ==========================================

// RFID (SPI com pinos definidos manualmente)
#define RFID_SS       5
#define RFID_RST      21
#define RFID_MOSI     32
#define RFID_MISO     19
#define RFID_SCK      18

// Servo
// Atencao: GPIO 12 e pino de boot do ESP32. Se estiver em
// nivel alto ao ligar, a placa pode nao iniciar.
#define SERVO_PIN     12

// Botao
#define BUTTON_PIN    13

// LEDs
#define LED_SLEEP     25
#define LED_GREEN     26
#define LED_RED       27

// Sensor PIR (precisa ser um pino RTC para acordar do Deep Sleep)
#define PIR_PIN       33

// Balanca HX711
#define HX_DT         23
#define HX_SCK        22

// ==========================================
// CONFIGURACOES
// ==========================================

#define MAX_GATOS 10

const unsigned long TEMPO_SEM_MOVIMENTO = 60000;
// Tempo que o botao precisa ficar estavel para valer a leitura
const unsigned long DEBOUNCE = 40;

const unsigned long TEMPO_MAXIMO_DOSAGEM = 20000;

const int SERVO_FECHADO = 0;
const int SERVO_ABERTO = 90;

// Fator usado enquanto a balanca nunca foi calibrada
// (0.42 e o valor que funciona no Wokwi). Depois da
// calibracao, o fator salvo na memoria e usado no lugar.
const float FATOR_PADRAO = 0.42;

// Massa EXATA do peso usado na calibracao
const float PESO_REFERENCIA_G = 199.0;

// Leitura bruta minima (ja sem a tara) para aceitar a
// calibracao. Abaixo disso, considera que nao ha peso.
// No Wokwi, 199 g dao ~84; numa celula real, milhares.
const float LEITURA_MINIMA_CALIBRACAO = 50.0;

// Intervalo do pisca do LED azul durante a calibracao
const unsigned long PISCA_CALIBRACAO = 400;

// Comandos que chegam logo apos (re)conectar ao Adafruit IO
// sao ignorados, para nao repetir um comando antigo
const unsigned long JANELA_IGNORAR_COMANDOS = 3000;

// ==========================================
// OBJETOS
// ==========================================

MFRC522 leitor(RFID_SS, RFID_RST);

Servo servo;

Preferences preferencias;

HX711 balanca;

WiFiClient clienteWiFi;

Adafruit_MQTT_Client mqtt(
  &clienteWiFi,
  AIO_SERVIDOR,
  AIO_PORTA,
  AIO_USUARIO,
  AIO_CHAVE
);

// Feeds do Adafruit IO (crie com estes mesmos nomes)
Adafruit_MQTT_Publish feedHistorico(&mqtt, AIO_USUARIO "/feeds/historico");
Adafruit_MQTT_Publish feedUltimoGato(&mqtt, AIO_USUARIO "/feeds/ultimo-gato");
Adafruit_MQTT_Publish feedPorcao(&mqtt, AIO_USUARIO "/feeds/porcao");
Adafruit_MQTT_Publish feedStatus(&mqtt, AIO_USUARIO "/feeds/status");

// Um unico feed com o resumo do dia de todos os gatos,
// ex.: "Aurora 40.0g/2x | Bento 15.0g/1x | Cristal 0.0g/0x"
Adafruit_MQTT_Publish feedResumoHoje(&mqtt, AIO_USUARIO "/feeds/resumo-hoje");

// Comandos enviados pelo dashboard (Momentary Buttons):
// "normal", "cadastro", "tara" e "calibrar"
Adafruit_MQTT_Subscribe feedComando(&mqtt, AIO_USUARIO "/feeds/comando");

// ==========================================
// CADASTRO DOS GATOS
// ==========================================

String uids[MAX_GATOS];

int totalGatos = 0;

String nomes[] = {
  "Aurora",
  "Bento",
  "Cristal"
};

String perfis[] = {
  "Peso normal",
  "Sobrepeso",
  "Filhote"
};

int porcoes[] = {
  20,
  15,
  10
};

// Quantos gatos tem perfil nutricional (calculado sozinho:
// para adicionar um gato, basta incluir nos tres arrays acima)
const int TOTAL_PERFIS = sizeof(porcoes) / sizeof(porcoes[0]);

// ==========================================
// ESTADOS DO SISTEMA
// ==========================================

// Cada clique no botao avanca o ciclo:
// NORMAL -> CADASTRO -> CALIBRACAO -> NORMAL
//
// NORMAL:     alimenta os gatos (LED verde)
// CADASTRO:   registra uma tag nova e volta sozinho ao
//             NORMAL (LED vermelho)
// CALIBRACAO: ao entrar, faz a tara com a balanca vazia;
//             no clique seguinte, le o peso de referencia,
//             salva o fator e volta ao NORMAL (LED azul piscando)
enum Modo {
  MODO_NORMAL,
  MODO_CADASTRO,
  MODO_CALIBRACAO
};

Modo modo = MODO_NORMAL;

// Prototipo explicito: a IDE do Arduino pode gerar o
// prototipo automatico antes do enum e falhar ao compilar
void mudarModo(Modo novoModo);

float fatorCalibracao = FATOR_PADRAO;

bool balancaDisponivel = false;

unsigned long ultimaMovimentacao = 0;

unsigned long ultimaLeitura = 0;

// Debounce do botao: so aceita a mudanca quando a leitura
// fica igual por DEBOUNCE ms seguidos
bool estadoEstavelBotao = HIGH;

bool ultimaLeituraBotao = HIGH;

unsigned long mudancaBotao = 0;

unsigned long ultimoPisca = 0;

bool ledPiscaAceso = false;

String ultimoUID = "";

// Consumo de hoje de cada gato, na mesma ordem de uids[]
// (salvo na memoria permanente para sobreviver ao Deep Sleep)
float gramasHoje[MAX_GATOS];

int refeicoesHoje[MAX_GATOS];

unsigned long ultimaTentativaMQTT = 0;

unsigned long ultimoPing = 0;

// Momento da ultima conexao bem-sucedida ao Adafruit IO
unsigned long conexaoMQTT = 0;

unsigned long ultimaChecagemDia = 0;

// ==========================================
// CONEXAO WIFI / MQTT
// ==========================================

void conectarWiFi() {

  Serial.print("Conectando ao WiFi");

  WiFi.mode(WIFI_STA);

  // Canal 6 deixa a conexao mais rapida no Wokwi
  WiFi.begin(WIFI_SSID, WIFI_SENHA, 6);

  unsigned long inicio = millis();

  // Espera no maximo 10 s: o comedouro precisa
  // funcionar mesmo sem internet
  while (WiFi.status() != WL_CONNECTED &&
         millis() - inicio < 10000) {

    delay(250);

    Serial.print(".");

  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println(" conectado!");

  } else {

    Serial.println(" falhou. Seguindo offline.");

  }

  // Relogio pela internet (NTP)
  configTime(FUSO_HORARIO, 0, "pool.ntp.org", "time.google.com");

  if (WiFi.status() == WL_CONNECTED) {

    struct tm t;

    // Espera ate 5 s pelo primeiro acerto do relogio
    if (getLocalTime(&t, 5000)) {

      Serial.println("Relogio sincronizado: " + horaAtual());

    }

  }

}

bool mqttPronto() {

  return WiFi.status() == WL_CONNECTED && mqtt.connected();

}

void publicarTexto(Adafruit_MQTT_Publish &feed, const String &texto) {

  if (!mqttPronto()) {

    Serial.println("[IO] Offline, nao enviado: " + texto);

    return;

  }

  if (!feed.publish(texto.c_str())) {

    Serial.println("[IO] Falha ao enviar: " + texto);

  }

}

void publicarNumero(Adafruit_MQTT_Publish &feed, float valor) {

  if (!mqttPronto()) {

    return;

  }

  if (!feed.publish(valor, 1)) {

    Serial.println("[IO] Falha ao enviar numero.");

  }

}

String textoStatus() {

  switch (modo) {

    case MODO_CADASTRO:
      return "Modo cadastro";

    case MODO_CALIBRACAO:
      return "Calibrando: coloque " + String(PESO_REFERENCIA_G, 0) + " g";

    default:
      return "Modo normal";

  }

}

// Envia o estado atual sempre que conecta,
// para o dashboard nunca ficar desatualizado
void publicarResumo() {

  publicarTexto(feedStatus, textoStatus());

  publicarTexto(feedResumoHoje, montarResumoDia());

}

// Tenta (re)conectar ao Adafruit IO sem travar o comedouro
void manterMQTT(bool forcar) {

  if (WiFi.status() != WL_CONNECTED) {

    return;

  }

  if (mqtt.connected()) {

    // Mantem a conexao viva
    if (millis() - ultimoPing > 60000) {

      ultimoPing = millis();

      if (!mqtt.ping()) {

        mqtt.disconnect();

      }

    }

    return;

  }

  if (!forcar && millis() - ultimaTentativaMQTT < 15000) {

    return;

  }

  ultimaTentativaMQTT = millis();

  Serial.println("Conectando ao Adafruit IO...");

  int8_t erro = mqtt.connect();

  if (erro != 0) {

    Serial.print("[IO] Erro: ");

    Serial.println(mqtt.connectErrorString(erro));

    mqtt.disconnect();

    return;

  }

  Serial.println("Adafruit IO conectado!");

  ultimoPing = millis();

  conexaoMQTT = millis();

  publicarResumo();

}

// ==========================================
// DATA E HORA
// ==========================================

String horaAtual() {

  struct tm t;

  if (!getLocalTime(&t, 100)) {

    return "--:--";

  }

  char texto[6];

  strftime(texto, sizeof(texto), "%H:%M", &t);

  return String(texto);

}

// Numero unico por dia (ex.: 2026326) ou -1 sem relogio
long codigoDia() {

  struct tm t;

  if (!getLocalTime(&t, 100)) {

    return -1;

  }

  return (t.tm_year + 1900) * 1000L + t.tm_yday;

}

// ==========================================
// TOTAIS DO DIA
// ==========================================

// Chaves na memoria permanente: g0, g1... (gramas)
// e n0, n1... (numero de refeicoes)
String chaveGramas(int indice) {

  return "g" + String(indice);

}

String chaveRefeicoes(int indice) {

  return "n" + String(indice);

}

// Gatos que tem tag cadastrada E perfil nutricional
int gatosComPerfil() {

  return min(totalGatos, TOTAL_PERFIS);

}

void carregarTotaisDia() {

  for (int i = 0; i < MAX_GATOS; i++) {

    gramasHoje[i] = preferencias.getFloat(
      chaveGramas(i).c_str(),
      0
    );

    refeicoesHoje[i] = preferencias.getInt(
      chaveRefeicoes(i).c_str(),
      0
    );

  }

}

void salvarTotaisGato(int indice) {

  preferencias.putFloat(
    chaveGramas(indice).c_str(),
    gramasHoje[indice]
  );

  preferencias.putInt(
    chaveRefeicoes(indice).c_str(),
    refeicoesHoje[indice]
  );

}

// Monta o texto do resumo com todos os gatos,
// ex.: "Aurora 40.0g/2x | Bento 15.0g/1x | Cristal 0.0g/0x"
String montarResumoDia() {

  String resumo = "";

  for (int i = 0; i < gatosComPerfil(); i++) {

    if (i > 0) {

      resumo += " | ";

    }

    resumo += nomes[i] + " " + String(gramasHoje[i], 1) +
              "g/" + String(refeicoesHoje[i]) + "x";

  }

  if (resumo.length() == 0) {

    resumo = "Nenhum gato cadastrado";

  }

  return resumo;

}

// Zera os totais quando vira o dia
void verificarNovoDia() {

  long hoje = codigoDia();

  if (hoje == -1) {

    return;

  }

  if (hoje == preferencias.getLong("dia", -1)) {

    return;

  }

  preferencias.putLong("dia", hoje);

  for (int i = 0; i < MAX_GATOS; i++) {

    gramasHoje[i] = 0;

    refeicoesHoje[i] = 0;

    salvarTotaisGato(i);

  }

  publicarTexto(feedResumoHoje, montarResumoDia());

  Serial.println("Novo dia: totais zerados.");

}

void registrarAlimentacao(int indice, float gramas, int porcao) {

  verificarNovoDia();

  gramasHoje[indice] += gramas;

  refeicoesHoje[indice]++;

  salvarTotaisGato(indice);

  String hora = horaAtual();

  String linha = hora + " | " + nomes[indice] +
                 " | " + String(gramas, 1) + " g";

  if (gramas < porcao) {

    linha += " (tempo limite)";

  }

  publicarTexto(feedHistorico, linha);

  publicarTexto(feedUltimoGato, nomes[indice] + " (" + hora + ")");

  publicarNumero(feedPorcao, gramas);

  publicarTexto(feedResumoHoje, montarResumoDia());

}

void registrarAlerta(const String &mensagem) {

  publicarTexto(feedHistorico, horaAtual() + " | " + mensagem);

}

// ==========================================
// CONTROLE DOS LEDS
// ==========================================

void atualizarLEDs() {

  digitalWrite(LED_GREEN, modo == MODO_NORMAL);

  digitalWrite(LED_RED, modo == MODO_CADASTRO);

  // Na calibracao o azul pisca (ver piscarLEDCalibracao);
  // aceso fixo fica reservado para o Deep Sleep
  ledPiscaAceso = (modo == MODO_CALIBRACAO);

  digitalWrite(LED_SLEEP, ledPiscaAceso);

  ultimoPisca = millis();

}

void piscarLEDCalibracao() {

  if (modo != MODO_CALIBRACAO) {

    return;

  }

  if (millis() - ultimoPisca >= PISCA_CALIBRACAO) {

    ultimoPisca = millis();

    ledPiscaAceso = !ledPiscaAceso;

    digitalWrite(LED_SLEEP, ledPiscaAceso);

  }

}

// ==========================================
// PERSISTENCIA DAS TAGS
// ==========================================

void salvarTags() {

  String dados = "";

  for (int i = 0; i < totalGatos; i++) {

    if (i > 0) {
      dados += ",";
    }

    dados += uids[i];
  }

  preferencias.putString("uids", dados);

}

// ==========================================
// CARREGAR TAGS
// ==========================================

void carregarTags() {

  String dados = preferencias.getString(
    "uids",
    "01020304,11223344,55667788"
  );

  totalGatos = 0;

  int inicio = 0;

  while (inicio < dados.length() &&
         totalGatos < MAX_GATOS) {

    int separador = dados.indexOf(',', inicio);

    String uid;

    if (separador == -1) {

      uid = dados.substring(inicio);

      inicio = dados.length();

    } else {

      uid = dados.substring(inicio, separador);

      inicio = separador + 1;

    }

    if (uid.length() > 0) {

      uids[totalGatos] = uid;

      totalGatos++;

    }

  }

  Serial.print("Tags carregadas: ");
  Serial.println(totalGatos);

}

// ==========================================
// CONVERTER UID
// ==========================================

String obterUID() {

  String uid = "";

  for (byte i = 0; i < leitor.uid.size; i++) {

    if (leitor.uid.uidByte[i] < 0x10) {

      uid += "0";

    }

    uid += String(leitor.uid.uidByte[i], HEX);

  }

  uid.toUpperCase();

  return uid;

}

// ==========================================
// LOCALIZAR GATO
// ==========================================

int localizarGato(String uid) {

  for (int i = 0; i < totalGatos; i++) {

    if (uids[i] == uid) {

      return i;

    }

  }

  return -1;

}

// ==========================================
// MODO CADASTRO
// ==========================================

void cadastrarTag(String uid) {

  if (localizarGato(uid) != -1) {

    Serial.println("Essa tag ja esta cadastrada!");

    return;

  }

  if (totalGatos >= MAX_GATOS) {

    Serial.println("Limite de cadastros atingido!");

    return;

  }

  uids[totalGatos] = uid;

  totalGatos++;

  salvarTags();

  Serial.println("NOVA TAG CADASTRADA!");

  Serial.print("UID: ");
  Serial.println(uid);

  Serial.println(
    "Associe essa tag a um gato no cadastro nutricional."
  );

  // Cadastro concluido: volta sozinho ao modo normal
  mudarModo(MODO_NORMAL);

}

// ==========================================
// LIBERAR RACAO COM HX711
// ==========================================

// Retorna os gramas liberados, ou -1 se a balanca falhar
float liberarRacao(int quantidade) {

  Serial.println("\n========================");

  Serial.println("INICIANDO DOSAGEM");

  // Verifica a disponibilidade da balanca
  if (!balancaDisponivel || !balanca.is_ready()) {

    Serial.println("ERRO: balanca indisponivel!");

    Serial.println("Alimentacao cancelada.");

    return -1;

  }

  // Registra o peso inicial
  float pesoInicial = balanca.get_units(10);

  Serial.print("Peso inicial: ");

  Serial.print(pesoInicial, 1);

  Serial.println(" g");

  Serial.print("Porcao desejada: ");

  Serial.print(quantidade);

  Serial.println(" g");

  // Abre a comporta
  servo.write(SERVO_ABERTO);

  Serial.println("Comporta aberta.");

  unsigned long inicio = millis();

  float pesoLiberado = 0;

  bool dosagemConcluida = false;

  // Aguarda a quantidade desejada
  while (millis() - inicio < TEMPO_MAXIMO_DOSAGEM) {

    if (balanca.is_ready()) {

      float pesoAtual = balanca.get_units(5);

      // Calcula a diferenca de peso
      pesoLiberado = pesoAtual - pesoInicial;

      if (pesoLiberado < 0) {

        pesoLiberado = 0;

      }

      Serial.print("Racao liberada: ");

      Serial.print(pesoLiberado, 1);

      Serial.println(" g");

      // Verifica se atingiu a porcao
      if (pesoLiberado >= quantidade) {

        dosagemConcluida = true;

        break;

      }

    }

    delay(100);

  }

  // Fecha a comporta
  servo.write(SERVO_FECHADO);

  Serial.println("Comporta fechada.");

  if (dosagemConcluida) {

    Serial.println("DOSAGEM CONCLUIDA!");

  } else {

    Serial.println("ATENCAO: tempo limite atingido!");

  }

  Serial.print("Quantidade liberada: ");

  Serial.print(pesoLiberado, 1);

  Serial.println(" g");

  Serial.println("========================");

  return pesoLiberado;

}

// ==========================================
// IDENTIFICAR GATO
// ==========================================

void identificarGato(String uid) {

  int indice = localizarGato(uid);

  if (indice == -1) {

    Serial.println("Gato nao cadastrado!");

    registrarAlerta("Tag desconhecida: " + uid);

    return;

  }

  Serial.println("\n========================");

  // Os primeiros gatos (um por posicao nos arrays
  // nomes/perfis/porcoes) possuem perfis nutricionais

  if (indice < TOTAL_PERFIS) {

    Serial.print("Gato: ");

    Serial.println(nomes[indice]);

    Serial.print("Perfil: ");

    Serial.println(perfis[indice]);

    Serial.print("Porcao configurada: ");

    Serial.print(porcoes[indice]);

    Serial.println(" g");

    float liberado = liberarRacao(porcoes[indice]);

    if (liberado < 0) {

      registrarAlerta(
        nomes[indice] + " nao comeu: balanca indisponivel"
      );

    } else {

      registrarAlimentacao(indice, liberado, porcoes[indice]);

    }

    Serial.println("Processo de alimentacao finalizado.");

  } else {

    Serial.println("TAG IDENTIFICADA!");

    Serial.println(
      "Cadastro nutricional pendente."
    );

    Serial.println(
      "Alimentacao bloqueada ate configurar o gato."
    );

    registrarAlerta("Tag sem perfil nutricional: " + uid);

  }

  Serial.println("========================");

}

// ==========================================
// LEITURA RFID
// ==========================================

void verificarRFID() {

  if (!leitor.PICC_IsNewCardPresent()) {

    return;

  }

  if (!leitor.PICC_ReadCardSerial()) {

    return;

  }

  String uid = obterUID();

  if (uid == ultimoUID &&
      millis() - ultimaLeitura < 3000) {

    leitor.PICC_HaltA();

    leitor.PCD_StopCrypto1();

    return;

  }

  ultimoUID = uid;

  ultimaLeitura = millis();

  // Reinicia o tempo de inatividade
  ultimaMovimentacao = millis();

  Serial.print("UID detectado: ");

  Serial.println(uid);

  if (modo == MODO_CADASTRO) {

    cadastrarTag(uid);

  } else {

    identificarGato(uid);

  }

  leitor.PICC_HaltA();

  leitor.PCD_StopCrypto1();

  // A dosagem trava o loop por ate 20 s: descarta cliques
  // feitos nesse meio tempo para nao trocar de modo atrasado
  sincronizarBotao();

}

// ==========================================
// CALIBRACAO DA BALANCA
// ==========================================

// Espera o HX711 responder por ate "limite" ms
bool esperarBalanca(unsigned long limite) {

  unsigned long inicio = millis();

  while (!balanca.is_ready() && millis() - inicio < limite) {

    delay(10);

  }

  return balanca.is_ready();

}

bool realizarTara() {

  Serial.println("\nRealizando tara (balanca vazia)...");

  if (!esperarBalanca(1000)) {

    Serial.println("ERRO: HX711 nao responde. Confira DT, SCK, VCC e GND.");

    Serial.println("Calibracao cancelada.");

    return false;

  }

  balanca.tare(20);

  balancaDisponivel = true;

  Serial.println("Tara concluida!");

  return true;

}

void calcularCalibracao() {

  Serial.println("\nCalculando fator de calibracao...");

  if (!esperarBalanca(1000)) {

    Serial.println("ERRO: HX711 nao responde. Fator mantido.");

    return;

  }

  // Media de 20 leituras com o peso de referencia em cima,
  // ja descontando a tara
  float leituraBruta = balanca.get_value(20);

  // Protege contra calibrar sem peso (ex.: cliques a mais)
  if (fabs(leituraBruta) < LEITURA_MINIMA_CALIBRACAO) {

    Serial.println("Leitura muito baixa: nenhum peso detectado.");

    Serial.print("Fator mantido: ");

    Serial.println(fatorCalibracao, 6);

    return;

  }

  fatorCalibracao = leituraBruta / PESO_REFERENCIA_G;

  balanca.set_scale(fatorCalibracao);

  preferencias.putFloat("fator", fatorCalibracao);

  Serial.println("CALIBRACAO CONCLUIDA!");

  Serial.print("Leitura bruta: ");

  Serial.println(leituraBruta, 1);

  Serial.print("Novo fator (salvo na memoria): ");

  Serial.println(fatorCalibracao, 6);

  registrarAlerta("Balanca calibrada (fator " + String(fatorCalibracao, 4) + ")");

}

// ==========================================
// BOTAO
// ==========================================

// Considera o estado atual do botao como ja processado.
// Usado no inicio e depois de operacoes que travam o loop.
void sincronizarBotao() {

  estadoEstavelBotao = digitalRead(BUTTON_PIN);

  ultimaLeituraBotao = estadoEstavelBotao;

  mudancaBotao = millis();

}

// Retorna true uma unica vez a cada clique (no momento
// em que o botao e pressionado e se mantem estavel)
bool cliqueDetectado() {

  bool leitura = digitalRead(BUTTON_PIN);

  // Qualquer oscilacao reinicia a contagem do debounce
  if (leitura != ultimaLeituraBotao) {

    ultimaLeituraBotao = leitura;

    mudancaBotao = millis();

  }

  if (millis() - mudancaBotao >= DEBOUNCE &&
      leitura != estadoEstavelBotao) {

    estadoEstavelBotao = leitura;

    return estadoEstavelBotao == LOW;

  }

  return false;

}

void mudarModo(Modo novoModo) {

  modo = novoModo;

  atualizarLEDs();

  switch (modo) {

    case MODO_NORMAL:

      Serial.println("\nMODO NORMAL ATIVADO");

      break;

    case MODO_CADASTRO:

      Serial.println("\nMODO CADASTRO ATIVADO");

      Serial.println("Aproxime uma nova tag RFID.");

      Serial.println("(clique de novo para ir a calibracao)");

      break;

    case MODO_CALIBRACAO:

      Serial.println("\nMODO CALIBRACAO ATIVADO");

      Serial.print("Coloque o peso de ");

      Serial.print(PESO_REFERENCIA_G, 1);

      Serial.println(" g e clique no botao.");

      break;

  }

  publicarTexto(feedStatus, textoStatus());

  // Qualquer troca de modo conta como atividade
  ultimaMovimentacao = millis();

}

// ==========================================
// ACOES (usadas pelo botao e pelo dashboard)
// ==========================================

void acaoNormal() {

  mudarModo(MODO_NORMAL);

}

void acaoCadastro() {

  mudarModo(MODO_CADASTRO);

}

// Tara feita na hora: a balanca deve estar vazia
void acaoTara() {

  if (realizarTara()) {

    mudarModo(MODO_CALIBRACAO);

  } else {

    mudarModo(MODO_NORMAL);

  }

  // A tara trava o loop por alguns segundos
  sincronizarBotao();

}

void acaoCalibrar() {

  if (modo != MODO_CALIBRACAO) {

    Serial.println("Calibrar recusado: faca a tara primeiro.");

    registrarAlerta("Calibrar recusado: faca a tara primeiro");

    return;

  }

  calcularCalibracao();

  mudarModo(MODO_NORMAL);

  // A calibracao trava o loop por alguns segundos
  sincronizarBotao();

}

void verificarBotao() {

  if (!cliqueDetectado()) {

    return;

  }

  // Cada clique avanca o ciclo NORMAL -> CADASTRO -> CALIBRACAO
  switch (modo) {

    case MODO_NORMAL:

      acaoCadastro();

      break;

    case MODO_CADASTRO:

      acaoTara();

      break;

    case MODO_CALIBRACAO:

      acaoCalibrar();

      break;

  }

}

// ==========================================
// COMANDOS REMOTOS (feed "comando")
// ==========================================

void executarComando(String comando) {

  comando.trim();

  comando.toLowerCase();

  // Momentary Button envia um valor vazio ao soltar
  if (comando.length() == 0) {

    return;

  }

  Serial.println("[IO] Comando recebido: " + comando);

  if (comando == "normal") {

    acaoNormal();

  } else if (comando == "cadastro") {

    acaoCadastro();

  } else if (comando == "tara") {

    acaoTara();

  } else if (comando == "calibrar") {

    acaoCalibrar();

  } else {

    registrarAlerta("Comando desconhecido: " + comando);

  }

}

// Le os comandos do dashboard sem travar o loop
void verificarComandos() {

  if (!mqttPronto()) {

    return;

  }

  Adafruit_MQTT_Subscribe *sub = mqtt.readSubscription(10);

  if (sub != &feedComando) {

    return;

  }

  String comando = String((char *)feedComando.lastread);

  // Logo apos (re)conectar, descarta o que chegar: evita
  // repetir um comando antigo (ex.: uma "tara") ao acordar
  if (millis() - conexaoMQTT < JANELA_IGNORAR_COMANDOS) {

    Serial.println("[IO] Comando antigo ignorado: " + comando);

    return;

  }

  executarComando(comando);

}

// ==========================================
// DEEP SLEEP
// ==========================================

void entrarDeepSleep() {

  Serial.println("\nSem movimento por 60 segundos.");

  Serial.println("Entrando em Deep Sleep...");

  // Avisa o dashboard e desconecta
  publicarTexto(feedStatus, "Dormindo");

  delay(200);

  mqtt.disconnect();

  WiFi.disconnect(true);

  // Fecha a comporta
  servo.write(SERVO_FECHADO);

  delay(300);

  // Desliga LEDs de funcionamento
  digitalWrite(LED_RED, LOW);

  digitalWrite(LED_GREEN, LOW);

  // Acende LED azul
  pinMode(LED_SLEEP, OUTPUT);

  digitalWrite(LED_SLEEP, HIGH);

  // Mantem LED azul aceso durante o sono
  gpio_hold_en((gpio_num_t)LED_SLEEP);

  gpio_deep_sleep_hold_en();

  // Configura o PIR como fonte de despertar
  esp_sleep_enable_ext0_wakeup(
    (gpio_num_t)PIR_PIN,
    1
  );

  Serial.flush();

  esp_deep_sleep_start();

}

// ==========================================
// SETUP
// ==========================================

void setup() {

  Serial.begin(115200);

  // Libera a retencao do LED azul
  gpio_deep_sleep_hold_dis();

  gpio_hold_dis((gpio_num_t)LED_SLEEP);

  // Configura LEDs
  pinMode(LED_RED, OUTPUT);

  pinMode(LED_GREEN, OUTPUT);

  pinMode(LED_SLEEP, OUTPUT);

  // Configura botao
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  // Configura PIR
  pinMode(PIR_PIN, INPUT);

  // Inicializa modo normal
  modo = MODO_NORMAL;

  atualizarLEDs();

  // Um botao ja pressionado ao ligar nao conta como clique
  sincronizarBotao();

  // ========================================
  // MEMORIA PERMANENTE
  // ========================================

  preferencias.begin("smartpet", false);

  carregarTags();

  carregarTotaisDia();

  // ========================================
  // SERVO
  // ========================================

  servo.setPeriodHertz(50);

  servo.attach(SERVO_PIN, 500, 2400);

  servo.write(SERVO_FECHADO);

  // ========================================
  // BALANCA HX711
  // ========================================

  balanca.begin(HX_DT, HX_SCK);

  // Usa o fator salvo na ultima calibracao, se existir
  fatorCalibracao = preferencias.getFloat("fator", FATOR_PADRAO);

  balanca.set_scale(fatorCalibracao);

  Serial.print("Fator de calibracao: ");

  Serial.println(fatorCalibracao, 6);

  Serial.println("Inicializando balanca...");

  unsigned long inicioBalanca = millis();

  // Aguarda o sensor responder por ate 3 segundos
  while (!balanca.is_ready() &&
         millis() - inicioBalanca < 3000) {

    delay(50);

  }

  if (balanca.is_ready()) {

    balanca.tare();

    balancaDisponivel = true;

    Serial.println("Balanca iniciada!");

  } else {

    balancaDisponivel = false;

    Serial.println("ERRO: HX711 nao encontrado!");

  }

  // ========================================
  // RFID
  // ========================================

  SPI.begin(RFID_SCK, RFID_MISO, RFID_MOSI, RFID_SS);

  leitor.PCD_Init();

  // ========================================
  // WIFI + DASHBOARD
  // ========================================

  conectarWiFi();

  // A assinatura precisa ser registrada antes do connect();
  // a biblioteca reassina sozinha a cada reconexao
  mqtt.subscribe(&feedComando);

  // Zera os totais se o dia mudou enquanto dormia
  verificarNovoDia();

  manterMQTT(true);

  // ========================================
  // INICIALIZACAO
  // ========================================

  ultimaMovimentacao = millis();

  Serial.println("\n============================");

  Serial.println("     SMARTPET FEEDER");

  Serial.println("============================");

  Serial.println("Sistema iniciado!");

  Serial.println("Modo normal ativo.");

  Serial.print("Gatos cadastrados: ");

  Serial.println(totalGatos);

  if (digitalRead(PIR_PIN) == HIGH) {

    ultimaMovimentacao = millis();

  }

}

// ==========================================
// LOOP
// ==========================================

void loop() {

  // ========================================
  // DETECCAO DE MOVIMENTO
  // ========================================

  if (digitalRead(PIR_PIN) == HIGH) {

    ultimaMovimentacao = millis();

  }

  // ========================================
  // BOTAO
  // ========================================

  verificarBotao();

  piscarLEDCalibracao();

  // ========================================
  // DASHBOARD
  // ========================================

  manterMQTT(false);

  verificarComandos();

  if (millis() - ultimaChecagemDia > 60000) {

    ultimaChecagemDia = millis();

    verificarNovoDia();

  }

  // ========================================
  // RFID
  // ========================================

  // Na calibracao o RFID fica desligado
  if (modo == MODO_CADASTRO ||
      (modo == MODO_NORMAL &&
       millis() - ultimaMovimentacao < TEMPO_SEM_MOVIMENTO)) {

    verificarRFID();

  }

  // ========================================
  // DEEP SLEEP
  // ========================================

  // So dorme no modo normal (cadastro e calibracao
  // ficam acordados ate terminar)
  if (modo == MODO_NORMAL &&
      digitalRead(PIR_PIN) == LOW &&
      millis() - ultimaMovimentacao >= TEMPO_SEM_MOVIMENTO) {

    entrarDeepSleep();

  }

  delay(20);

}
