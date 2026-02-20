#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

const char* WIFI_SSID = "SEU_WIFI_SSID"; // nome da rede Wi-Fi
const char* WIFI_PASS = "SUA_WIFI_SENHA"; // senha da rede Wi-Fi
const char* MSG_URL   = "https://script.google.com/macros/s/SEU_SCRIPT_ID/exec"; // endpoint de mensagens

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi...");
  while (WiFi.status()!=WL_CONNECTED) { delay(300); Serial.print("."); }
  Serial.print("\nIP: "); Serial.println(WiFi.localIP());
}

void loop() {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(8000);

  Serial.println("\nGET " + String(MSG_URL));
  if (!http.begin(client, MSG_URL)) { Serial.println("begin FAIL"); delay(5000); return; }
  int code = http.GET();
  Serial.print("code="); Serial.println(code);
  String body = http.getString(); http.end();
  Serial.println("body: " + body);

  delay(12000);
}
