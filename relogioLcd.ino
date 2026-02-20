#include <WiFi.h>
#include <time.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const char* WIFI_SSID = "SEU_WIFI_SSID"; // nome da rede Wi-Fi
const char* WIFI_PASS = "SUA_WIFI_SENHA"; // senha da rede Wi-Fi
const long gmtOffset_sec = -3 * 3600;  // horario brasilia
const int daylightOffset_sec = 0;

LiquidCrystal_I2C lcd(0x27, 16, 2);

String two(int v) {
  char b[3];
  sprintf(b, "%02d", v);
  return String(b);
}

void lcdCentered(uint8_t row, const String& s) {
  int col = max(0, (16 - (int)s.length()) / 2);
  lcd.setCursor(col, row);
  lcd.print(s);
}

bool connectWiFi(uint32_t timeoutMs = 20000) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.persistent(false);
  WiFi.disconnect(true, true);
  delay(200);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Conectando em ");
  Serial.print(WIFI_SSID);
  Serial.println(" ...");
  uint32_t t0 = millis();
  int dot = 0;
  while (WiFi.status() != WL_CONNECTED && (millis() - t0) < timeoutMs) {
    delay(200);
    Serial.print(".");
    // animação simples no lcd
    lcd.clear();
    lcdCentered(0, "Conectando");
    String anim = String("[") + String("----").substring(0, dot % 4) + String(">") + "]";
    lcdCentered(1, anim);
    dot++;
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi OK. IP: ");
    Serial.println(WiFi.localIP());
    lcd.clear();
    lcdCentered(0, "WiFi OK");
    lcdCentered(1, WiFi.localIP().toString());
    delay(1200);
    return true;
  } else {
    wl_status_t st = WiFi.status();
    Serial.print("Falha WiFi. Status=");
    Serial.println((int)st);
    lcd.clear();
    lcdCentered(0, "Falha WiFi");
    lcdCentered(1, String("Status ") + String((int)st));
    delay(1500);
    return false;
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcdCentered(0, "Inicializando...");
  delay(600);

  bool ok = connectWiFi();
  if (ok) {
    configTime(gmtOffset_sec, daylightOffset_sec, "pool.ntp.org", "time.nist.gov");
  }
}

unsigned long lastDraw = 0;
bool blink = true;

void loop() {
  // se cair tenta reconectar
  static unsigned long lastChk = 0;
  if (millis() - lastChk > 10000) {
    lastChk = millis();
    if (WiFi.status() != WL_CONNECTED) connectWiFi();
  }

  if (millis() - lastDraw >= 1000) {
    lastDraw = millis();
    struct tm now;
    if (getLocalTime(&now)) {
      String hh = two(now.tm_hour), mm = two(now.tm_min), ss = two(now.tm_sec);
      String sep = blink ? ":" : " ";
      blink = !blink;
      lcd.clear();
      lcdCentered(0, hh + sep + mm + sep + ss);
      lcdCentered(1, two(now.tm_mday) + "/" + two(now.tm_mon + 1) + "/" + String(now.tm_year + 1900));
    } else {
      lcd.clear();
      lcdCentered(0, "Aguardando NTP");
      lcdCentered(1, WiFi.status() == WL_CONNECTED ? "WiFi OK" : "Sem WiFi");
    }
  }
}
