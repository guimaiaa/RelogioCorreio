#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "DHT.h"
#include <Preferences.h>

const char* WIFI_SSID = "SEU_WIFI_SSID"; // nome da rede Wi-Fi
const char* WIFI_PASS = "SUA_WIFI_SENHA"; // senha da rede Wi-Fi
const long  gmtOffset_sec      = -3 * 3600; // gmt -3  (horario de brasilia)
const int   daylightOffset_sec = 0;

// endpoint do Google Apps Script
const char* MSG_URL = "https://script.google.com/macros/s/SEU_SCRIPT_ID/exec";

// pinagem
#define LCD_SDA   21 // SDA LCD
#define LCD_SCL   22 // SCL LCD
#define PIN_KEYS  39 // Teclas
#define PIN_DHT   14 // DHT
#define PIN_BUZZ  19 // Beep

// dispositivos 
LiquidCrystal_I2C lcd(0x27, 16, 2);
#define DHTTYPE DHT11
DHT dht(PIN_DHT, DHTTYPE);
Preferences prefs;

// estado 
enum Key  : uint8_t { K_NONE, K_LEFT, K_UP, K_DOWN, K_RIGHT, K_OK };
enum Page : uint8_t { P_CLOCK, P_TEMP, P_MSG, P_CONF };
Page page = P_CLOCK;

unsigned long tUI=0, tBlink=0, tSensor=0;
bool blinkSep = true;

// pagina de configs dentro do relogio
bool beepEnabled = true;
bool lcdOn = true;
uint8_t confIndex = 0; // 0 = som, 1 = luz

#define MSG_LIMIT      5 // limite de mensagem na pagina
#define MSG_MAX_CHARS 80 // limite de caractere por mensagem

struct Msg { String from; String text; time_t ts; };
Msg  inbox[MSG_LIMIT];
int  msgCount = 0;      // quantas mensagens válidas
int  msgIndex = 0;      // qual mensagem (0..msgCount-1)
int  msgPage  = 0;      // qual página dentro do texto da mensagem

Msg  lastMsg = {"","",0};
bool hasMsg  = false;

Page  prevPage = P_CLOCK;
bool  autoShowing   = false;
unsigned long autoHideAt = 0;
const unsigned long AUTO_MS      = 5000;
const unsigned long MSG_POLL_MS  = 30000;

//  sincronização 
SemaphoreHandle_t g_msgMutex;
volatile bool g_newBatchReady = false;

// helpers ui
String two(int v){ char b[3]; sprintf(b,"%02d",v); return String(b); }

String padTo16(String s){
  while(s.length()<16) s += ' ';
  return s.substring(0,16);
}

void printLine(uint8_t row, String s){
  lcd.setCursor(0,row);
  lcd.print(padTo16(s));
}

void center(uint8_t row, String s){
  if (s.length()>16){
    lcd.setCursor(0,row);
    lcd.print(s.substring(0,16));
    return;
  }
  int col = (16 - (int)s.length())/2;
  lcd.setCursor(col,row); lcd.print(s);
  for (int i = col + s.length(); i < 16; i++) lcd.print(' ');
}

void beep(int ms=100){
  if (!beepEnabled) return;
  pinMode(PIN_BUZZ, OUTPUT);
  digitalWrite(PIN_BUZZ, HIGH); delay(ms);
  digitalWrite(PIN_BUZZ, LOW);
}

// botões e config de cada um
Key readKey(){
  int v = analogRead(PIN_KEYS);
  if (v < 100)                 return K_LEFT;
  if (v > 350  && v < 500)     return K_UP;
  if (v > 900  && v < 1150)    return K_DOWN;
  if (v > 1600 && v < 1900)    return K_RIGHT;
  if (v > 2700 && v < 3100)    return K_OK;
  return K_NONE;
  // Sem apertar: 4095
  // Botão confirmar: 2860 - 2900
  // Botão direita: 1730 - 1790
  // Botão esquerda: 0
  // Botão cima: 410 - 440
  // Botão baixo: 1010 -1050
  // DEPENDE DA CALIBRAGEM DE CADA JOGO DE BOTÕES
}

Key getKeyStable(){
  static Key lastStable=K_NONE, lastRead=K_NONE;
  static unsigned long lastChange=0, lastPress=0;
  const unsigned long debounce=50, repeat=220;

  Key current = readKey(); unsigned long now = millis();
  if (current != lastRead){ lastChange = now; lastRead = current; }
  if ((now - lastChange) > debounce && current != lastStable){
    lastStable = current;
    if (current != K_NONE && (now - lastPress) > repeat){
      lastPress = now;
      return current;
    }
  }
  if (current == K_NONE) lastStable = K_NONE;
  return K_NONE;
}

// hora
time_t parseIso(String iso){
  int Y=iso.substring(0,4).toInt(), M=iso.substring(5,7).toInt(), D=iso.substring(8,10).toInt();
  int h=iso.substring(11,13).toInt(), m=iso.substring(14,16).toInt(), s=iso.substring(17,19).toInt();
  struct tm t={0}; t.tm_year=Y-1900; t.tm_mon=M-1; t.tm_mday=D; t.tm_hour=h; t.tm_min=m; t.tm_sec=s;
  return mktime(&t);
}

// paginas de mensagens 
// quantas páginas de 16 caracteres essa mensagem tem
int getMsgPageCount(int idx){
  if (msgCount == 0) return 1;
  int len = inbox[idx].text.length();
  if (len <= 16) return 1;
  int pages = len / 16;
  if (len % 16 != 0) pages++;
  return pages;
}

// texto da página (com '-' no fim se tiver continuação)
String getMsgPageText(int idx, int page){
  String txt = inbox[idx].text;
  int len = txt.length();
  int start = page * 16;
  if (start >= len) return String("");

  String slice = txt.substring(start, start + 16);
  if (len > start + 16 && slice.length() == 16){
    slice.setCharAt(15, '-'); // - pra continuar
  }
  return slice;
}

//  HTTP busca mensagens em um buffer local
bool fetchLastMessagesInto(int limit, Msg* outBox, int &outCount){
  outCount = 0;
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[MSG] WiFi nao conectado"));
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(5000); // 5s pra não segurar a task por muito tempo

  String url = String(MSG_URL) + "?limit=" + String(limit);
  Serial.print(F("[MSG] GET ")); Serial.println(url);

  if (!http.begin(client, url)) {
    Serial.println(F("[MSG] begin() falhou"));
    return false;
  }

  int code = http.GET();
  Serial.print(F("[MSG] code=")); Serial.println(code);
  if (code != 200){ http.end(); return false; }

  String body = http.getString();
  http.end();

  body.replace("\r", "");
  body.trim();
  if (body == "EMPTY" || body.length() == 0){
    outCount = 0;
    return true;
  }

  int count=0, start=0;
  while (count < MSG_LIMIT){
    int nl = body.indexOf('\n', start);
    String line = (nl < 0) ? body.substring(start) : body.substring(start, nl);
    line.trim();
    if (line.length() == 0) break;

    int p1 = line.indexOf('|'), p2 = line.indexOf('|', p1+1);
    if (p1 > 0 && p2 > p1){
      outBox[count].from = line.substring(0, p1);

      // texto, até a 80 chars
      String txt = line.substring(p1+1, p2);
      if (txt.length() > MSG_MAX_CHARS) txt = txt.substring(0, MSG_MAX_CHARS);
      outBox[count].text = txt;

      outBox[count].ts   = parseIso(line.substring(p2+1));
      count++;
    }
    if (nl < 0) break;
    start = nl + 1;
  }
  outCount = count;

  // mais recente na posição 0
  for (int i=0; i<outCount/2; ++i){
    Msg t=outBox[i]; outBox[i]=outBox[outCount-1-i]; outBox[outCount-1-i]=t;
  }
  return true;
}

// task que roda em outro core
void msgTask(void *){
  Msg localBox[MSG_LIMIT];
  int localCount = 0;

  for(;;){
    if (fetchLastMessagesInto(MSG_LIMIT, localBox, localCount)){
      if (xSemaphoreTake(g_msgMutex, pdMS_TO_TICKS(100)) == pdTRUE){
        msgCount = localCount;
        for (int i=0; i<msgCount; ++i) inbox[i] = localBox[i];
        if (msgCount > 0){
          msgIndex = 0;
          msgPage  = 0;
        }
        g_newBatchReady = true;
        xSemaphoreGive(g_msgMutex);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(MSG_POLL_MS)); // espera 30s
  }
}

// setup
void setup(){
  Serial.begin(115200);
  Wire.begin(LCD_SDA, LCD_SCL);
  lcd.init(); lcd.backlight(); lcd.clear(); center(0,"Ligando...");

  prefs.begin("config", false);
  beepEnabled = prefs.getBool("beepEnabled", true);
  lcdOn = prefs.getBool("lcdOn", true);
  if (!lcdOn) lcd.noBacklight();

  // detalhe do pontinho piscando na mensagem nova
  byte dotChar[8] = {B00000,B00000,B00000,B00110,B00110,B00000,B00000,B00000};
  lcd.createChar(0, dotChar);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status()!=WL_CONNECTED){ delay(300); Serial.print("."); }
  center(0,"Conectado WiFi"); delay(500);

  lcd.clear(); center(0,"Ajustando hora...");
  configTime(gmtOffset_sec, daylightOffset_sec, "pool.ntp.org");
  struct tm timeinfo; int tries=0;
  while (!getLocalTime(&timeinfo, 1000) && tries < 15){ delay(500); tries++; }
  lcd.clear();

  dht.begin();

  // primeira leitura direta
  Msg tmp[MSG_LIMIT]; int tmpCount=0;
  if (fetchLastMessagesInto(MSG_LIMIT, tmp, tmpCount) && tmpCount > 0){
    msgCount = tmpCount;
    for (int i=0; i<msgCount; ++i) inbox[i] = tmp[i];
    msgIndex = 0;
    msgPage  = 0;
    lastMsg  = inbox[0];
    hasMsg   = false;
  }

  // mutex e task
  g_msgMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(msgTask, "msgTask", 8192, NULL, 1, NULL, 0); // core 0

  lcd.clear();
}

// loop
void loop(){
  unsigned long now = millis();

  if (now - tBlink > 1000){ tBlink = now; blinkSep = !blinkSep; }

  static float T=nanf(""), H=nanf("");
  if (now - tSensor > 1500){
    tSensor = now;
    H = dht.readHumidity();
    T = dht.readTemperature();
  }

  // atualização das mensagem que vem de monte
  if (g_newBatchReady){
    if (xSemaphoreTake(g_msgMutex, pdMS_TO_TICKS(10)) == pdTRUE){
      g_newBatchReady = false;
      if (msgCount > 0){
        if (inbox[0].ts != lastMsg.ts || inbox[0].text != lastMsg.text){
          lastMsg = inbox[0];
          hasMsg  = true;

          beep(80); delay(120); beep(80);

          prevPage    = page;
          page        = P_MSG;
          autoShowing = true;
          autoHideAt  = millis() + AUTO_MS;
          msgIndex    = 0;
          msgPage     = 0;
          lcd.clear();
        }
      }
      xSemaphoreGive(g_msgMutex);
    }
  }

  // auto-hide
  if (autoShowing && millis() > autoHideAt){
    autoShowing = false;
    page = prevPage;
    lcd.clear();
  }

  Key k = getKeyStable();

  // navegação
  if (k != K_NONE){
    if (page == P_CONF){
      if (k==K_UP || k==K_DOWN) confIndex = (confIndex+1)%2;
      if (k==K_OK){
        if (confIndex==0){
          beepEnabled=!beepEnabled;
          prefs.putBool("beepEnabled",beepEnabled);
        }
        if (confIndex==1){
          lcdOn=!lcdOn;
          prefs.putBool("lcdOn",lcdOn);
          lcdOn?lcd.backlight():lcd.noBacklight();
        }
      }
      if (k==K_LEFT){ page=P_MSG; lcd.clear(); }
      if (k==K_RIGHT){ page=P_CLOCK; lcd.clear(); }
    }
    else if (page == P_MSG){
      if (autoShowing){
        if (k==K_OK){
          autoShowing=false;
          page=prevPage;
          lcd.clear();
        }
      } else {
        if (msgCount>0){
          int totalPages = getMsgPageCount(msgIndex);

          if (k==K_DOWN){
            if (msgPage + 1 < totalPages){
              // próxima página da mesma mensagem
              msgPage++;
            } else {
              // quando acabar o texto vai pra próxima
              msgIndex = (msgIndex + 1) % msgCount;
              msgPage  = 0;
            }
            lcd.clear();
          }

          if (k==K_UP){
            if (msgPage > 0){
              // página anterior da mesma mensagem
              msgPage--;
            } else {
              // se ja ta na primeira volta a msg
              msgIndex = (msgIndex - 1 + msgCount) % msgCount;
              msgPage  = getMsgPageCount(msgIndex) - 1;
            }
            lcd.clear();
          }

          if (k==K_OK){
            hasMsg = false;  // limpa o pontinho de nova mensagem
          }
        }
        if (k==K_LEFT){ page=P_TEMP; lcd.clear(); }
        if (k==K_RIGHT){ page=P_CONF; lcd.clear(); }
      }
    }
    else {
      // CLOCK / TEMP
      if (k==K_LEFT){
        page = (Page)((page + 3) % 4); // CLOCK<-CONF<-MSG<-TEMP<-CLOCK
        lcd.clear();
      }
      if (k==K_RIGHT || k==K_OK){
        page = (Page)((page + 1) % 4); // CLOCK->TEMP->MSG->CONF->CLOCK
        lcd.clear();
      }
    }
  }

  // desenho da interface
  if (now - tUI > 200){
    tUI = now;
    struct tm tmNow; bool haveTime = getLocalTime(&tmNow, 10);

    if (page == P_CLOCK){
      String sep = blinkSep ? ":" : " ";
      if (haveTime){
        String hora = two(tmNow.tm_hour)+sep+two(tmNow.tm_min)+sep+two(tmNow.tm_sec);
        int col=(16-hora.length())/2; lcd.setCursor(col,0); lcd.print(hora);
        String data = two(tmNow.tm_mday)+"/"+two(tmNow.tm_mon+1)+"/"+String(tmNow.tm_year+1900);
        col=(16-data.length())/2; lcd.setCursor(col,1); lcd.print(data);
      } else {
        center(0,"Aguardando NTP");
        center(1, WiFi.status()==WL_CONNECTED?"WiFi OK":"Sem WiFi");
      }
    }
    else if (page == P_TEMP){
      if (isnan(T)||isnan(H)){
        center(0,"Lendo sensor...");
        printLine(1,"");
      } else {
        char l1[17],l2[17];
        snprintf(l1,17,"Temp: %4.1f C",T);
        snprintf(l2,17,"Umid: %3.0f %%",H);
        printLine(0,String(l1));
        printLine(1,String(l2));
      }
    }
    else if (page == P_MSG){
      if (msgCount==0){
        center(0,"Sem mensagens");
        printLine(1,"");
      } else {
        // cabeçalho
        String head = inbox[msgIndex].from + " (" + String(msgIndex+1) + "/" + String(msgCount) + ")";
        lcd.setCursor(0,0);
        if (hasMsg && blinkSep) lcd.write((uint8_t)0); else lcd.print('>');
        lcd.print(' ');
        lcd.print(padTo16(head).substring(0,14));

        // linha 2: página do texto
        int totalPages = getMsgPageCount(msgIndex);
        if (msgPage >= totalPages) msgPage = totalPages - 1;
        String line = getMsgPageText(msgIndex, msgPage);
        printLine(1, line);
      }
    }
    else if (page == P_CONF){
      printLine(0, confIndex==0 ? "*Som: " + String(beepEnabled ? "ON ":"OFF")
                                : " Som: " + String(beepEnabled ? "ON ":"OFF"));
      printLine(1, confIndex==1 ? "*Luz: " + String(lcdOn ? "ON ":"OFF")
                                : " Luz: " + String(lcdOn ? "ON ":"OFF"));
    }
  }
}
