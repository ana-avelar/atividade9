#include <WiFi.h>
#include <PubSubClient.h>

#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASSWORD ""

#define POT_PIN 34
#define BUTTON_PIN 27
#define RELAY_PIN 23

// ---- HiveMQ (broker publico, sem login) ----
const char* MQTT_SERVER = "broker.hivemq.com";
const int   MQTT_PORT   = 1883;

// Troque "lavinia" por algo unico seu (o mesmo prefixo vai no app.js)
const char* TOPIC_RPM     = "industrial/lavinia/rpm";               // ESP32 -> pagina (numero)
const char* TOPIC_ESTADO  = "industrial/lavinia/estado/emergencia"; // ESP32 -> pagina ("1" ativa | "0" normal)
const char* TOPIC_EVENTOS = "industrial/lavinia/eventos";           // ESP32 -> pagina (texto)
const char* TOPIC_CMD     = "industrial/lavinia/cmd/emergencia";    // pagina -> ESP32 ("ON" | "OFF")

WiFiClient espClient;
PubSubClient client(espClient);

int rpm = 0;
const int RPM_MAXIMO = 3000;
const int RPM_PERIGOSO = 2400;

bool emergencia = false;
bool publicarEstado = true;
bool ultimoBotao = HIGH;
bool estadoEstavel = HIGH;

unsigned long tempoDebounce = 0;
unsigned long ultimaTelemetria = 0;
unsigned long ultimaLeitura = 0;
unsigned long ultimaTentativaMQTT = 0;

String mqttClientId;

void atualizarRele() {
  digitalWrite(RELAY_PIN, emergencia ? LOW : HIGH);
}

void registrarEvento(const char* mensagem) {
  Serial.print("EVENTO: ");
  Serial.println(mensagem);

  if (!client.connected()) {
    Serial.println("MQTT DESCONECTADO - EVENTO NAO ENVIADO");
    return;
  }
  client.publish(TOPIC_EVENTOS, mensagem);
}

void acionarEmergencia(const char* origem) {
  if (emergencia) return;

  emergencia = true;
  publicarEstado = true;
  atualizarRele();

  String mensagem = String("Emergencia acionada ") + origem + " | RPM: " + String(rpm);
  registrarEvento(mensagem.c_str());
}

void rearmarSistema() {
  if (!emergencia) return;

  if (rpm >= RPM_PERIGOSO) {
    registrarEvento("Rearme negado: RPM perigoso");
    return;
  }
  if (digitalRead(BUTTON_PIN) == LOW) {
    registrarEvento("Rearme negado: botao pressionado");
    return;
  }

  emergencia = false;
  publicarEstado = true;
  atualizarRele();

  registrarEvento("Sistema rearmado pelo painel web");
}

void callback(char* topic, byte* payload, unsigned int length) {
  String mensagem = "";
  for (unsigned int i = 0; i < length; i++) mensagem += (char)payload[i];
  mensagem.trim();
  mensagem.toUpperCase();

  if (strcmp(topic, TOPIC_CMD) == 0) {
    Serial.print("COMANDO RECEBIDO: ");
    Serial.println(mensagem);

    if (mensagem == "ON" || mensagem == "1") acionarEmergencia("pelo painel web");
    else if (mensagem == "OFF" || mensagem == "0") rearmarSistema();
  }
}

void conectarWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("CONECTANDO WIFI");
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  Serial.println("WIFI CONECTADO");

  String mac = WiFi.macAddress();
  mac.replace(":", "");
  mqttClientId = "Industrial-" + mac;
}

void conectarMQTT() {
  if (client.connected()) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - ultimaTentativaMQTT < 5000) return;

  ultimaTentativaMQTT = millis();
  Serial.println("CONECTANDO MQTT...");

  if (client.connect(mqttClientId.c_str())) {   // HiveMQ publico: sem usuario/senha
    Serial.println("MQTT CONECTADO");
    if (client.subscribe(TOPIC_CMD)) Serial.println("SUBSCRICAO REALIZADA");

    publicarEstado = true;
    ultimaTelemetria = millis();
  } else {
    Serial.print("MQTT ERROR: ");
    Serial.println(client.state());
  }
}

void verificarBotao() {
  bool leitura = digitalRead(BUTTON_PIN);

  if (leitura != ultimoBotao) tempoDebounce = millis();

  if (millis() - tempoDebounce >= 50) {
    if (leitura != estadoEstavel) {
      estadoEstavel = leitura;
      if (estadoEstavel == LOW) acionarEmergencia("pelo botao fisico");
    }
  }
  ultimoBotao = leitura;
}

void verificarRPM() {
  if (millis() - ultimaLeitura < 100) return;
  ultimaLeitura = millis();

  int leitura = analogRead(POT_PIN);
  rpm = map(leitura, 0, 4095, 0, RPM_MAXIMO);

  if (rpm >= RPM_PERIGOSO) acionarEmergencia("por excesso de RPM");
}

void publicarRPM() {
  if (!client.connected()) return;
  if (millis() - ultimaTelemetria < 2000) return;
  ultimaTelemetria = millis();

  char valorRPM[12];
  snprintf(valorRPM, sizeof(valorRPM), "%d", rpm);

  if (client.publish(TOPIC_RPM, valorRPM)) {
    Serial.print("RPM PUBLICADO: ");
    Serial.println(rpm);
  } else {
    Serial.println("ERRO AO PUBLICAR RPM");
  }
}

void publicarEstadoEmergencia() {
  if (!client.connected() || !publicarEstado) return;

  // retain = true: a pagina recebe o ultimo estado ao conectar
  if (client.publish(TOPIC_ESTADO, emergencia ? "1" : "0", true)) {
    publicarEstado = false;
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(POT_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(RELAY_PIN, OUTPUT);

  emergencia = false;
  atualizarRele();

  conectarWiFi();

  client.setServer(MQTT_SERVER, MQTT_PORT);
  client.setCallback(callback);
  client.setBufferSize(512);
  client.setKeepAlive(60);

  Serial.println("MONITORAMENTO INDUSTRIAL INICIADO");
}

void loop() {
  verificarRPM();
  verificarBotao();
  conectarMQTT();

  if (client.connected()) client.loop();

  publicarRPM();
  publicarEstadoEmergencia();
  atualizarRele();

  yield();
}
