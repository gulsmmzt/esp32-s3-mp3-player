/*
  =====================================================================
   ESP32-S3 MP3 PLAYER  (dahili flash surumu)
   Kart      : ESP32-S3-DevKitC-1 N16R8 (16 MB Flash, 8 MB PSRAM)
   Ekran     : Waveshare 2" ST7789 SPI TFT (240x320)
   Depolama  : ESP32 dahili flash, LittleFS (~15 MB muzik alani)
   Ses       : MAX98357A I2S amfi + 8 ohm hoparlor
   Ortam     : PlatformIO + Arduino (ESP32)
  ---------------------------------------------------------------------
   Muzik yukleme:
     1. Proje klasorunde "data" klasoru olustur, MP3'leri icine koy
     2. Terminal: pio run -t uploadfs
  ---------------------------------------------------------------------
   Guvenilirlik / hata yonetimi ozellikleri:
    1. Acilista oz-test (POST): ekran, dosya sistemi, I2S, takili buton
    2. Dosya sistemi acilamazsa cihaz cokmez, ekranda nedenini gosterir
    3. Bozuk veya acilamayan MP3 atlanir, siradakine gecilir
    4. Tum parcalar art arda bozuksa oynatma durdurulur ve bildirilir
    5. macOS'un olusturdugu "._xxx.mp3" gizli dosyalari filtrelenir
    6. Takili (surekli basili) buton acilista tespit edilip devre disi birakilir
    7. Gercek duraklatma: kaldigi yerden devam eder
    8. Seri port komutlari ile butonsuz test imkani (h = yardim)
    9. Her buton basisi seri porta yazilir (kablolama testi icin)
  =====================================================================
*/

#include <Arduino.h>
#include <SPI.h>
#include <FS.h>
#include <LittleFS.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

#include "AudioFileSourceFS.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"

// =====================================================================
// PIN TANIMLARI (fiziksel devre ile ayni)
// =====================================================================

// TFT - ST7789
#define TFT_CS    10
#define TFT_DC     8
#define TFT_RST    9
#define TFT_BL    14

// SPI hatti (sadece ekran)
#define SPI_SCK   12
#define SPI_MISO  13
#define SPI_MOSI  11

// I2S ses hatti (MAX98357A)
#define I2S_BCLK  5
#define I2S_LRCK  6
#define I2S_DOUT  7

// Butonlar (diger bacak GND'ye, INPUT_PULLUP)
#define BTN_PLAY  39
#define BTN_NEXT  40
#define BTN_PREV  41
#define BTN_VOLUP 42
#define BTN_VOLDN  2
#define BTN_BACK   1

// Ekran yonu: yazi ters gorunurse 1 <-> 3 degistir
#define SCREEN_ROTATION 3

// =====================================================================
// AYARLAR
// =====================================================================

static const int      MAX_TRACKS         = 100;
static const uint32_t DEBOUNCE_MS        = 40;
static const uint32_t MIN_VALID_PLAY_MS  = 800;   // bundan kisa biten parca = hata
static const int      VOLUME_STEP        = 5;
static const int      DEFAULT_VOLUME     = 60;

// =====================================================================
// DURUM MAKINESI
// =====================================================================

enum class State {
  NO_FS,       // dosya sistemi acilamadi
  NO_TRACKS,   // dosya sistemi var ama MP3 yok
  STOPPED,
  PLAYING,
  PAUSED,
  ERROR_STATE  // tum parcalar bozuk / ses cikisi yok
};

// =====================================================================
// NESNELER
// =====================================================================

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);

AudioOutputI2S    *audioOut  = nullptr;
AudioGeneratorMP3 *mp3       = nullptr;
AudioFileSourceFS *audioFile = nullptr;

// =====================================================================
// DEGISKENLER
// =====================================================================

State state = State::NO_FS;

String tracks[MAX_TRACKS];
int    trackCount   = 0;
int    currentTrack = 0;
int    volume       = DEFAULT_VOLUME;

bool     fsReady          = false;
bool     audioReady       = false;
uint32_t playStartMs      = 0;
bool     resumedPlayback  = false;
uint32_t pausedPosition   = 0;
int      consecutiveFails = 0;

String lastMessage = "";

// =====================================================================
// BUTONLAR
// =====================================================================

struct Button {
  uint8_t     pin;
  const char *name;
  bool        lastReading;
  bool        stableReading;
  uint32_t    lastChangeMs;
  bool        disabled;   // acilista takili tespit edildiyse true
};

enum { B_PLAY, B_NEXT, B_PREV, B_VOLUP, B_VOLDN, B_BACK, BUTTON_COUNT };

Button buttons[BUTTON_COUNT] = {
  {BTN_PLAY,  "PLAY", HIGH, HIGH, 0, false},
  {BTN_NEXT,  "NEXT", HIGH, HIGH, 0, false},
  {BTN_PREV,  "PREV", HIGH, HIGH, 0, false},
  {BTN_VOLUP, "VOL+", HIGH, HIGH, 0, false},
  {BTN_VOLDN, "VOL-", HIGH, HIGH, 0, false},
  {BTN_BACK,  "BACK", HIGH, HIGH, 0, false},
};

// =====================================================================
// LOG
// =====================================================================

void logf(const char *fmt, ...) {
  char buf[192];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.printf("[%7lu ms] %s\n", (unsigned long)millis(), buf);
}

// =====================================================================
// YARDIMCI
// =====================================================================

const char *stateName(State s) {
  switch (s) {
    case State::NO_FS:       return "HAFIZA YOK";
    case State::NO_TRACKS:   return "MP3 YOK";
    case State::STOPPED:     return "DURDU";
    case State::PLAYING:     return "CALIYOR";
    case State::PAUSED:      return "DURAKLADI";
    case State::ERROR_STATE: return "HATA";
  }
  return "?";
}

uint16_t stateColor(State s) {
  switch (s) {
    case State::PLAYING: return ST77XX_GREEN;
    case State::PAUSED:  return ST77XX_YELLOW;
    case State::STOPPED: return ST77XX_WHITE;
    default:             return ST77XX_RED;
  }
}

// "/Sarki Adi.mp3" -> "Sarki Adi"
String displayName(const String &path) {
  String n = path;
  if (n.startsWith("/")) n = n.substring(1);
  String lower = n;
  lower.toLowerCase();
  if (lower.endsWith(".mp3")) n = n.substring(0, n.length() - 4);
  if (n.length() > 22) n = n.substring(0, 21) + "~";
  return n;
}

void setMessage(const String &msg) {
  lastMessage = msg;
  logf("MSG: %s", msg.c_str());
}

// =====================================================================
// EKRAN
// =====================================================================

void drawScreen() {
  tft.fillScreen(ST77XX_BLACK);

  // Baslik
  tft.setTextSize(2);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(10, 10);
  tft.print("MP3 PLAYER");

  // Durum etiketi (sag ust)
  tft.setTextColor(stateColor(state));
  const char *st = stateName(state);
  tft.setCursor(310 - (int)strlen(st) * 12, 10);
  tft.print(st);

  // Parca kutusu
  tft.drawRoundRect(10, 40, 300, 90, 10, ST77XX_CYAN);

  tft.setTextSize(2);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(22, 60);
  if (trackCount > 0) {
    tft.print(displayName(tracks[currentTrack]));
  } else if (state == State::NO_FS) {
    tft.print("Hafiza acilamadi");
  } else {
    tft.print("MP3 dosyasi yok");
  }

  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(22, 105);
  tft.printf("PARCA: %d / %d", trackCount > 0 ? currentTrack + 1 : 0, trackCount);

  // Ses seviyesi cubugu
  tft.setCursor(10, 148);
  tft.print("SES");
  tft.drawRect(40, 145, 200, 14, ST77XX_WHITE);
  int w = (196 * volume) / 100;
  if (w > 0) tft.fillRect(42, 147, w, 10, ST77XX_GREEN);
  tft.setCursor(250, 148);
  tft.printf("%d%%", volume);

  // Son mesaj
  tft.setTextColor(ST77XX_YELLOW);
  tft.setCursor(10, 180);
  tft.print(lastMessage.substring(0, 50));

  // Alt bilgi
  tft.setTextColor(tft.color565(130, 130, 130));
  tft.setCursor(10, 222);
  tft.print("PLAY  NEXT  PREV  VOL+  VOL-  BACK");
}

void drawSelfTest(bool fsOk, bool i2sOk, uint8_t stuckMask) {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(10, 10);
  tft.print("OZ-TEST");

  auto line = [](int y, const char *label, bool ok, const String &extra) {
    tft.setTextSize(2);
    tft.setCursor(10, y);
    tft.setTextColor(ST77XX_WHITE);
    tft.print(label);
    tft.setCursor(130, y);
    tft.setTextColor(ok ? ST77XX_GREEN : ST77XX_RED);
    tft.print(ok ? "OK" : "HATA");
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(190, y + 4);
    tft.print(extra);
  };

  String fsInfo = fsOk
    ? String(LittleFS.usedBytes() / 1024) + "/" + String(LittleFS.totalBytes() / 1024) + " KB"
    : "uploadfs?";

  line(50,  "EKRAN",  true,  "");
  line(80,  "HAFIZA", fsOk,  fsInfo);
  line(110, "I2S",    i2sOk, "");
  line(140, "BUTON",  stuckMask == 0, stuckMask ? "takili var" : "");
  line(170, "MP3",    trackCount > 0, String(trackCount) + " parca");
}

// =====================================================================
// DAHILI HAFIZA (LittleFS)
// =====================================================================

bool mountStorage() {
  // false: acilamazsa FORMATLAMA (yuklenen muzikler silinmesin)
  if (!LittleFS.begin(false)) {
    logf("HAFIZA: LittleFS acilamadi. 'pio run -t uploadfs' yapildi mi?");
    return false;
  }
  logf("HAFIZA: OK  kullanilan %u KB / toplam %u KB",
       (unsigned)(LittleFS.usedBytes() / 1024),
       (unsigned)(LittleFS.totalBytes() / 1024));
  return true;
}

void sortTracks() {
  for (int i = 0; i < trackCount - 1; i++) {
    for (int j = 0; j < trackCount - 1 - i; j++) {
      String a = tracks[j];
      String b = tracks[j + 1];
      a.toLowerCase();
      b.toLowerCase();
      if (a > b) {
        String t = tracks[j];
        tracks[j] = tracks[j + 1];
        tracks[j + 1] = t;
      }
    }
  }
}

int scanTracks() {
  trackCount = 0;

  File root = LittleFS.open("/");
  if (!root || !root.isDirectory()) {
    logf("HAFIZA: kok dizin acilamadi");
    return 0;
  }

  File entry = root.openNextFile();
  while (entry && trackCount < MAX_TRACKS) {
    if (!entry.isDirectory()) {
      String name = String(entry.name());
      int slash = name.lastIndexOf('/');
      if (slash >= 0) name = name.substring(slash + 1);

      String lower = name;
      lower.toLowerCase();

      if (name.startsWith(".")) {
        logf("Atlandi (gizli dosya): %s", name.c_str());
      } else if (!lower.endsWith(".mp3")) {
        // MP3 degil, sessizce gec
      } else if (entry.size() == 0) {
        logf("Atlandi (bos dosya): %s", name.c_str());
      } else {
        tracks[trackCount++] = "/" + name;
      }
    }
    entry.close();
    entry = root.openNextFile();
  }
  root.close();

  sortTracks();

  logf("HAFIZA: %d MP3 bulundu", trackCount);
  for (int i = 0; i < trackCount; i++) {
    logf("  %2d. %s", i + 1, tracks[i].c_str());
  }

  if (currentTrack >= trackCount) currentTrack = 0;
  return trackCount;
}

// =====================================================================
// SES
// =====================================================================

bool initAudio() {
  audioOut = new AudioOutputI2S(0, AudioOutputI2S::EXTERNAL_I2S);
  if (!audioOut) return false;

  if (!audioOut->SetPinout(I2S_BCLK, I2S_LRCK, I2S_DOUT)) {
    logf("I2S: pin ayari basarisiz");
    return false;
  }
  audioOut->SetGain(volume / 100.0f);
  logf("I2S: OK  BCLK=%d LRCK=%d DOUT=%d", I2S_BCLK, I2S_LRCK, I2S_DOUT);
  return true;
}

void applyVolume() {
  if (audioOut) audioOut->SetGain(volume / 100.0f);
}

void stopPlayback() {
  if (mp3) {
    if (mp3->isRunning()) mp3->stop();
    delete mp3;
    mp3 = nullptr;
  }
  if (audioFile) {
    delete audioFile;
    audioFile = nullptr;
  }
}

// Tek bir parcayi baslatmayi dener. Basarisizsa false doner.
bool startTrack(int index, uint32_t startPos = 0) {
  if (!audioReady || trackCount == 0) return false;

  if (index < 0) index = trackCount - 1;
  if (index >= trackCount) index = 0;

  stopPlayback();
  currentTrack = index;

  const char *path = tracks[currentTrack].c_str();
  logf("Aciliyor: %s (konum %lu)", path, (unsigned long)startPos);

  audioFile = new AudioFileSourceFS(LittleFS, path);
  if (!audioFile || !audioFile->isOpen()) {
    logf("HATA: dosya acilamadi: %s", path);
    stopPlayback();
    return false;
  }

  if (startPos > 0 && startPos < audioFile->getSize()) {
    audioFile->seek(startPos, SEEK_SET);
  }

  mp3 = new AudioGeneratorMP3();
  if (!mp3->begin(audioFile, audioOut)) {
    logf("HATA: MP3 cozumleyici baslatilamadi: %s", path);
    stopPlayback();
    return false;
  }

  playStartMs     = millis();
  resumedPlayback = (startPos > 0);
  state           = State::PLAYING;
  return true;
}

void enterError(const char *reason) {
  logf("HATA DURUMU: %s", reason);
  stopPlayback();
  state = State::ERROR_STATE;
  setMessage(reason);
  drawScreen();
}

// Verilen parcadan baslayip calabilen ilk parcayi bulur (bozuklari atlar)
void playWithSkip(int index, int direction) {
  if (trackCount == 0) return;
  if (!audioReady) {
    setMessage("Ses cikisi yok (I2S)");
    drawScreen();
    return;
  }

  for (int tries = 0; tries < trackCount; tries++) {
    int idx = ((index % trackCount) + trackCount) % trackCount;
    if (startTrack(idx)) {
      setMessage("Caliyor");
      drawScreen();
      return;
    }
    setMessage("Atlandi: " + displayName(tracks[idx]));
    index += direction;
  }

  enterError("Hicbir parca acilamadi");
}

void togglePause() {
  if (state == State::PLAYING) {
    pausedPosition = audioFile ? audioFile->getPos() : 0;
    stopPlayback();
    state = State::PAUSED;
    setMessage("Duraklatildi");
    drawScreen();
  } else if (state == State::PAUSED) {
    if (!startTrack(currentTrack, pausedPosition)) {
      logf("Devam edilemedi, parca bastan aciliyor");
      playWithSkip(currentTrack, +1);
      return;
    }
    setMessage("Devam ediyor");
    drawScreen();
  } else if (state == State::STOPPED || state == State::ERROR_STATE) {
    if (trackCount > 0) playWithSkip(currentTrack, +1);
  } else {
    setMessage(state == State::NO_FS ? "Hafiza acilamadi" : "MP3 dosyasi yok");
    drawScreen();
  }
}

// Parca bittiginde ya da beklenmedik sekilde durdugunda cagrilir
void onTrackEnded() {
  uint32_t playedMs = millis() - playStartMs;
  stopPlayback();

  if (!resumedPlayback && playedMs < MIN_VALID_PLAY_MS) {
    consecutiveFails++;
    logf("UYARI: parca %lu ms'de bitti (bozuk dosya?). Ardisik hata: %d",
         (unsigned long)playedMs, consecutiveFails);

    if (consecutiveFails >= trackCount) {
      consecutiveFails = 0;
      enterError("Tum parcalar bozuk gorunuyor");
      return;
    }
  } else {
    consecutiveFails = 0;
  }

  playWithSkip(currentTrack + 1, +1);
}

// =====================================================================
// BUTONLAR
// =====================================================================

uint8_t detectStuckButtons() {
  uint8_t mask = 0;
  for (int i = 0; i < BUTTON_COUNT; i++) {
    bool alwaysLow = true;
    for (int s = 0; s < 10; s++) {
      if (digitalRead(buttons[i].pin) == HIGH) { alwaysLow = false; break; }
      delay(30);
    }
    if (alwaysLow) {
      buttons[i].disabled = true;
      mask |= (1 << i);
      logf("UYARI: %s butonu (GPIO %d) surekli basili -> devre disi",
           buttons[i].name, buttons[i].pin);
    }
  }
  return mask;
}

bool buttonPressed(int i) {
  Button &b = buttons[i];
  if (b.disabled) return false;

  bool reading = digitalRead(b.pin);
  if (reading != b.lastReading) {
    b.lastReading  = reading;
    b.lastChangeMs = millis();
  }

  if (millis() - b.lastChangeMs >= DEBOUNCE_MS && reading != b.stableReading) {
    b.stableReading = reading;
    if (reading == LOW) {
      logf("BUTON: %s (GPIO %d)", b.name, b.pin);
      return true;
    }
  }
  return false;
}

void changeVolume(int delta) {
  volume = constrain(volume + delta, 0, 100);
  applyVolume();
  setMessage("Ses: " + String(volume) + "%");
  drawScreen();
}

void stopAndReset() {
  stopPlayback();
  if (trackCount > 0) {
    state        = State::STOPPED;
    currentTrack = 0;
  }
  setMessage("Durduruldu");
  drawScreen();
}

void handleButtons() {
  if (buttonPressed(B_PLAY)) togglePause();

  if (buttonPressed(B_NEXT) && trackCount > 0) playWithSkip(currentTrack + 1, +1);
  if (buttonPressed(B_PREV) && trackCount > 0) playWithSkip(currentTrack - 1, -1);

  if (buttonPressed(B_VOLUP)) changeVolume(+VOLUME_STEP);
  if (buttonPressed(B_VOLDN)) changeVolume(-VOLUME_STEP);

  if (buttonPressed(B_BACK)) stopAndReset();
}

// =====================================================================
// SERI PORT KOMUTLARI (test icin)
// =====================================================================

void printStatus() {
  logf("--- DURUM ---");
  logf("Durum   : %s", stateName(state));
  logf("Parca   : %d / %d  %s", trackCount ? currentTrack + 1 : 0, trackCount,
       trackCount ? tracks[currentTrack].c_str() : "-");
  logf("Ses     : %d%%", volume);
  logf("Bos RAM : %u bayt  PSRAM: %u bayt", ESP.getFreeHeap(), ESP.getFreePsram());
  for (int i = 0; i < BUTTON_COUNT; i++) {
    logf("Buton %-4s GPIO %2d : %s%s", buttons[i].name, buttons[i].pin,
         digitalRead(buttons[i].pin) == LOW ? "BASILI" : "serbest",
         buttons[i].disabled ? " (devre disi)" : "");
  }
}

void printHelp() {
  Serial.println();
  Serial.println("Komutlar:");
  Serial.println("  p = oynat / duraklat     n = sonraki     b = onceki");
  Serial.println("  + = ses artir            - = ses azalt   s = durdur");
  Serial.println("  i = durum + buton bilgisi                h = yardim");
  Serial.println();
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'p': togglePause(); break;
      case 'n': if (trackCount) playWithSkip(currentTrack + 1, +1); break;
      case 'b': if (trackCount) playWithSkip(currentTrack - 1, -1); break;
      case '+': changeVolume(+VOLUME_STEP); break;
      case '-': changeVolume(-VOLUME_STEP); break;
      case 's': stopAndReset(); break;
      case 'i': printStatus(); break;
      case 'h': printHelp(); break;
      default: break;
    }
  }
}

// =====================================================================
// SETUP
// =====================================================================

void setup() {
  Serial.begin(115200);
  delay(300);

  Serial.println();
  Serial.println("=====================================");
  Serial.println("  ESP32-S3 MP3 PLAYER - acilis");
  Serial.println("=====================================");

  // Butonlar
  for (int i = 0; i < BUTTON_COUNT; i++) {
    pinMode(buttons[i].pin, INPUT_PULLUP);
  }

  // Ekran
  pinMode(TFT_CS, OUTPUT);
  digitalWrite(TFT_CS, HIGH);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);

  SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);

  // --- OZ-TEST ---
  tft.init(240, 320);
  tft.setRotation(SCREEN_ROTATION);
  tft.fillScreen(ST77XX_BLACK);
  logf("TFT: OK");

  uint8_t stuckMask = detectStuckButtons();

  fsReady = mountStorage();
  if (fsReady) scanTracks();

  audioReady = initAudio();

  logf("=== OZ-TEST SONUCU ===");
  logf("EKRAN  : OK");
  logf("HAFIZA : %s", fsReady ? "OK" : "HATA");
  logf("I2S    : %s", audioReady ? "OK" : "HATA");
  logf("BUTON  : %s", stuckMask ? "TAKILI VAR" : "OK");
  logf("MP3    : %d parca", trackCount);

  drawSelfTest(fsReady, audioReady, stuckMask);
  delay(2500);

  // Baslangic durumu
  if (!fsReady) {
    state = State::NO_FS;
    setMessage("Muzikleri yukleyin: pio run -t uploadfs");
  } else if (trackCount == 0) {
    state = State::NO_TRACKS;
    setMessage("data/ klasorune MP3 koyup uploadfs yapin");
  } else {
    state = State::STOPPED;
    setMessage("Hazir. PLAY'e basin");
  }

  if (!audioReady) {
    state = State::ERROR_STATE;
    setMessage("I2S baslatilamadi! Ses yok");
  }

  drawScreen();
  printHelp();
}

// =====================================================================
// LOOP
// =====================================================================

void loop() {
  handleButtons();
  handleSerial();

  if (state == State::PLAYING) {
    if (mp3 && mp3->isRunning()) {
      if (!mp3->loop()) onTrackEnded();
    } else {
      onTrackEnded();
    }
  }

  delay(1);
}
