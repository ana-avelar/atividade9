#include <WiFi.h>
#include <PubSubClient.h>
#include <ESP32Servo.h>

#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASSWORD ""

#define SERVO_PIN 18
#define BUTTON_PIN 25
#define LED_GREEN 32
#define LED_RED 33

// ---- HiveMQ (broker publico, sem login) ----
const char* MQTT_SERVER = "broker.hivemq.com";
const int   MQTT_PORT   = 1883;

// Troque "lavinia" por algo unico seu (o mesmo prefixo vai no app.js)
const char* TOPIC_STATUS = "smartlock/lavinia/status";  // ESP32 -> pagina ("1" aberta | "0" trancada)
const char* TOPIC_EVENTO = "smartlock/lavinia/evento";  // ESP32 -> pagina (texto)
const char* TOPIC_CMD    = "smartlock/lavinia/cmd";     // pagina -> ESP32 ("ABRIR" | "FECHAR")

WiFiClient espClient;
PubSubClient mqtt(espClient);
Servo servo;

String mqttClientId;

bool aberta = false;
bool botaoAnterior = HIGH;
bool estadoBotao = HIGH;
bool publicarStatus = true;
bool conexaoAnterior = false;

unsigned long debounceTime = 0;
unsigned long aberturaTime = 0;
unsigned long publishTime = 0;
unsigned long reconnectTime = 0;

void hardware() {
  digitalWrite(LED_GREEN, aberta ? HIGH : LOW);
  digitalWrite(LED_RED, aberta ? LOW : HIGH);
  servo.write(aberta ? 90 : 0);
}

void publicarEvento(const char* texto) {
  if (mqtt.connected()) mqtt.publish(TOPIC_EVENTO, texto);
}

void abrir(const char* origem) {
  if (!aberta) {
    aberta = true;
    hardware();
    publicarStatus = true;

    if (strcmp(origem, "botao") == 0) {
      Serial.println("ABERTURA PELO BOTAO FISICO");
      publicarEvento("Aberta pelo botao fisico");
    } else {
      Serial.println("ABERTURA PELA NUVEM");
      publicarEvento("Aberta pelo painel web");
    }
  }
  aberturaTime = millis();
}

void fechar(const char* motivo) {
  if (!aberta) return;

  aberta = false;
  hardware();
  publicarStatus = true;

  Serial.println("FECHADURA TRAVADA");
  publicarEvento(motivo);
}

void callback(char* topic, byte* payload, unsigned int length) {
  String comando;
  for (unsigned int i = 0; i < length; i++) comando += (char)payload[i];
  comando.trim();
  comando.toUpperCase();

  if (strcmp(topic, TOPIC_CMD) == 0) {
    Serial.print("COMANDO RECEBIDO: ");
    Serial.println(comando);

    if (comando == "1" || comando == "ON" || comando == "ABRIR") {
      abrir("nuvem");
    } else if (comando == "0" || comando == "OFF" || comando == "FECHAR") {
      fechar("Trancada pelo painel web");
    }
  }
}

void conectarWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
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
  mqttClientId = "SmartLock-" + mac;
}

void conectarMQTT() {
  if (mqtt.connected()) return;
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - reconnectTime < 5000) return;

  reconnectTime = millis();
  Serial.println("CONECTANDO MQTT...");

  if (mqtt.connect(mqttClientId.c_str())) {   // HiveMQ publico: sem usuario/senha
    Serial.println("MQTT CONECTADO");
    if (mqtt.subscribe(TOPIC_CMD)) Serial.println("SUBSCRICAO REALIZADA");
    else Serial.println("ERRO NA SUBSCRICAO");

    publicarStatus = true;
    publishTime = millis();
  } else {
    Serial.print("ERRO MQTT: ");
    Serial.println(mqtt.state());
  }
}

void verificarBotao() {
  bool leitura = digitalRead(BUTTON_PIN);

  if (leitura != botaoAnterior) debounceTime = millis();

  if (millis() - debounceTime >= 50) {
    if (leitura != estadoBotao) {
      estadoBotao = leitura;
      if (estadoBotao == LOW) abrir("botao");
    }
  }
  botaoAnterior = leitura;
}

void publicar() {
  if (!mqtt.connected()) return;
  if (!publicarStatus) return;
  if (millis() - publishTime < 500) return;

  const char* estado = aberta ? "1" : "0";

  // retain = true: a pagina recebe o ultimo estado assim que conectar
  if (mqtt.publish(TOPIC_STATUS, estado, true)) {
    publicarStatus = false;
    Serial.print("STATUS PUBLICADO: ");
    Serial.println(estado);
  } else {
    Serial.println("ERRO AO PUBLICAR");
    publishTime = millis();
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, HIGH);

  servo.setPeriodHertz(50);
  servo.attach(SERVO_PIN, 500, 2400);
  servo.write(0);

  conectarWiFi();

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(callback);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(60);

  Serial.println("SMART LOCK INICIADO");
}

void loop() {
  verificarBotao();

  if (aberta && millis() - aberturaTime >= 5000) {
    fechar("Trancada automaticamente (5 s)");
  }

  conectarMQTT();

  if (mqtt.connected()) {
    if (!conexaoAnterior) {
      Serial.println("CONEXAO MQTT ATIVA");
      conexaoAnterior = true;
    }
    mqtt.loop();
    publicar();
  } else if (conexaoAnterior) {
    Serial.println("CONEXAO MQTT PERDIDA");
    conexaoAnterior = false;
  }

  yield();
}
