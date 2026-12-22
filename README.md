# ESP32-S3 MP3 Çalar

ESP32-S3 tabanlı, ekranlı ve butonlu bir MP3 çalar. Müzikler SD kartta değil, kartın **dahili flash hafızasında** (LittleFS) duruyor. MP3 dosyaları ESP32 üzerinde **yazılımla çözülüyor** (libmad tabanlı decoder) ve I2S üzerinden MAX98357A amfiyle hoparlöre veriliyor.

> **Ders:** Microprocessors and Microcontrollers – Ara Dönem Projesi
> **Öğretim üyesi:** Ahmet Gürhanlı
> **Grup:** Hayrunnisa Gökduman (23040102066), Gülsüm Özata (23040102075)
> **GitHub:** https://github.com/gulsmmzt/esp32-s3-mp3-player

![Blok diyagram](docs/blok_diyagram.png)

## Özellikler

- 2" ST7789 TFT ekranda parça adı, parça numarası, ses seviyesi çubuğu ve durum
- 6 buton: PLAY/PAUSE, NEXT, PREV, VOL+, VOL−, BACK
- Gerçek duraklatma: kaldığı konumdan devam eder
- I2S dijital ses çıkışı: MAX98357A (DAC + D sınıfı amfi) hoparlörü doğrudan sürer
- Açılışta öz-test (POST): ekran, hafıza, I2S ve takılı buton kontrolü
- Hata yönetimi:
  - Dosya sistemi açılamazsa cihaz çökmez, ekranda nedenini gösterir
  - Bozuk veya açılamayan MP3 atlanır, sıradakine geçilir
  - Tüm parçalar art arda bozuksa çalma durdurulur ve bildirilir
  - Açılışta sürekli basılı (takılı) buton tespit edilip devre dışı bırakılır
  - macOS'un oluşturduğu `._xxx.mp3` gizli dosyaları ve boş dosyalar filtrelenir
- Seri port üzerinden butonsuz test komutları ve milisaniye zaman damgalı log

## Donanım

| Parça | Görevi |
|---|---|
| ESP32-S3-DevKitC-1 N16R8 | Ana denetleyici (16 MB flash, 8 MB PSRAM) |
| Waveshare 2" ST7789 TFT (240×320, SPI) | Ekran |
| MAX98357A I2S amfi + 8 Ω 3 W hoparlör | Hoparlör çıkışı |
| 6 × 6×6 mm buton | Kontrol |
| Breadboard, jumper kablolar | Bağlantı |

### Pin bağlantıları (özet)

| Modül | Bağlantı |
|---|---|
| TFT | VCC→3V3, GND→GND, DIN→**11**, CLK→**12**, CS→**10**, DC→**8**, RST→**9**, BL→**14** |
| I2S → MAX98357A | BCLK→**5**, LRCK→**6**, DIN→**7** |
| MAX98357A | VIN→5V, GND→GND, **SD→3V3**, GAIN boşta |
| Butonlar | PLAY→**39**, NEXT→**40**, PREV→**41**, VOL+→**42**, VOL−→**2**, BACK→**1** (diğer bacak GND) |

Tüm pinler, güç beslemesi ve pin seçiminin gerekçesi: [`docs/BAGLANTILAR.md`](docs/BAGLANTILAR.md)
Tam bağlantı şeması: [`docs/baglanti_semasi_tum_pinler.png`](docs/baglanti_semasi_tum_pinler.png)

## Klasör yapısı

```
MP3Player/
├── README.md
├── platformio.ini            # Kart, bellek ve kütüphane ayarları
├── partitions_music.csv      # 15 MB müzik bölümü içeren bölüm tablosu
├── src/
│   └── main.cpp              # Tüm uygulama kodu
├── data/
│   ├── sarki1.mp3            # Flash'a yüklenecek müzikler
│   └── sarki2.mp3
├── docs/
│   ├── BAGLANTILAR.md        # Pin tabloları, güç, pin seçimi
│   ├── baglanti_semasi_tum_pinler.png / .svg
│   ├── blok_diyagram.png / .svg
│   └── durum_diyagrami.png / .svg
├── test_kanitlari/           # Test ekran görüntüleri ve fotoğrafları
├── test_tablosu.xlsx         # Test senaryoları ve sonuçları
├── demo_video.mp4            # 30 saniyelik demo
└── rapor.pdf                 # Proje raporu
```

## Yazılım gereksinimleri

- [Visual Studio Code](https://code.visualstudio.com/)
- VS Code için **PlatformIO IDE** eklentisi
- Kütüphaneler (`platformio.ini` içinde tanımlı, ilk derlemede otomatik iner):
  - `adafruit/Adafruit GFX Library`
  - `adafruit/Adafruit ST7735 and ST7789 Library`
  - `earlephilhower/ESP8266Audio` (MP3 decoder ve I2S çıkışı)
- Platform: `espressif32` (Arduino çekirdeği 3.x/4.x)

`platformio.ini` içindeki `SD=symlink://...` satırı bilerek orada: Adafruit ST7789 kütüphanesi `SD` kütüphanesine bağımlı, bu satır PlatformIO'nun uyumsuz AVR sürümünü indirmesini engelleyip ESP32'nin kendi SD kütüphanesini kullandırıyor. Projede SD kart kullanılmıyor.

## Kurulum ve çalıştırma

1. Depoyu indir ve klasörü **iCloud ile eşitlenmeyen** bir yere koy (örneğin `~/MP3Player`).
2. VS Code'da **File → Open Folder** ile `MP3Player` klasörünü aç.
3. Kartı **COM/UART** yazan USB-C portundan bilgisayara bağla.
4. VS Code terminalini aç.
5. Kodu derleyip karta yükle:
   ```bash
   pio run -t upload
   ```
6. Müzikleri flash hafızaya yükle:
   ```bash
   pio run -t uploadfs
   ```
7. Seri monitörü aç:
   ```bash
   pio device monitor
   ```
8. Kartın **RST** tuşuna bas ve öz-test sonucunda her satırın `OK` olduğunu kontrol et.
9. **PLAY** butonuna bas.

`pio` komutu tanınmazsa tam yolunu kullan: `~/.platformio/penv/bin/pio`.

### Kendi müziklerini eklemek

1. MP3 dosyalarını `data/` klasörüne koy.
2. Toplam boyutun 15 MB'ı geçmediğini kontrol et.
3. `pio run -t uploadfs` komutunu çalıştır.

Dosyaları küçültmek ve etiket/kapak bilgisini çıkarmak için (isteğe bağlı):

```bash
ffmpeg -i girdi.mp3 -map 0:a -map_metadata -1 -c:a libmp3lame -b:a 128k -ar 44100 -ac 2 data/sarki3.mp3
```

## Kullanım

| Buton | Seri komut | İşlev |
|---|---|---|
| PLAY | `p` | Oynat / duraklat / devam et |
| NEXT | `n` | Sonraki parça (sondan başa sarar) |
| PREV | `b` | Önceki parça (baştan sona sarar) |
| VOL+ | `+` | Sesi %5 artır (en fazla %100) |
| VOL− | `-` | Sesi %5 azalt (en az %0) |
| BACK | `s` | Durdur, listenin başına dön |
| – | `i` | Durum ve buton bilgisi |
| – | `h` | Yardım |

Seri komutlar `pio device monitor` açıkken klavyeden yazılır.

## Nasıl çalışıyor

```
Flash (LittleFS) → AudioFileSourceFS → AudioGeneratorMP3 (libmad) → AudioOutputI2S → I2S (5/6/7) → MAX98357A → hoparlör
```

- **Sıkıştırma:** Ham ses (44,1 kHz, 16 bit, stereo) 1411 kbit/s'dir; iki şarkı WAV olarak ~70 MB tutardı. 128 kbit/s MP3 ile yaklaşık 11:1 sıkıştırılıp toplam 6,3 MB'a indirildi.
- **Çözme:** Ayrı bir decoder çipi yok. `AudioGeneratorMP3`, sabit noktalı (fixed-point) libmad decoder'ını kullanarak her MP3 çerçevesini (1152 örnek ≈ 26 ms) 16 bit PCM'e çeviriyor.
- **Çıkış:** PCM örnekleri ses seviyesi katsayısıyla çarpılıp DMA ile I2S'e veriliyor. MAX98357A dijital sesi analoğa çevirip hoparlörü doğrudan sürüyor.
- **Durum makinesi:** NO_FS, NO_TRACKS, STOPPED, PLAYING, PAUSED, ERROR_STATE.

![Durum diyagramı](docs/durum_diyagrami.png)

## Testler

5 test yapıldı, hepsi geçti. Ayrıntılar `test_tablosu.xlsx` içinde, kanıtlar `test_kanitlari/` klasöründe.

| No | Test | Tür | Sonuç |
|---|---|---|---|
| T1 | Normal çalışma (oynat, duraklat, devam, sonraki) | Normal | Geçti |
| T2 | Ses sınırları (%0 ve %100'de kalma) | Sınır | Geçti |
| T3 | Liste başı ve sonu (sarma) | Sınır | Geçti |
| T4 | Takılı buton (açılışta basılı VOL+) | Hata | Geçti |
| T5 | Bozuk MP3 dosyası (atlanıp sıradakine geçme) | Hata | Geçti |

## Sorun giderme

| Belirti | Çözüm |
|---|---|
| Ekranda "HAFIZA YOK" | `pio run -t uploadfs` yapılmamış. Müzikleri yükle. |
| Ekranda "MP3 YOK" | `data/` klasöründe MP3 yok ya da yüklenmemiş. |
| Kod çalışıyor ama ses yok | MAX98357A'nın **SD pini 3V3'e** bağlı olmalı; boşta kalırsa amfi kapalı kalıyor. |
| Ses yok, logda `BCLK=20` | GPIO19/20 USB pinleri, I2S için kullanılamaz. Kodda 5/6/7 olmalı. |
| Butona basınca log satırı çıkmıyor | Butonun çapraz bacağı GND'ye (mavi ray) gitmeli, + rayına değil. |
| `LFS_ERR_NOSPC` | Müzikler 15 MB'ı aşıyor. Dosyaları küçült. |
| Ekran yazısı ters | `main.cpp` içinde `SCREEN_ROTATION` değerini 1 ↔ 3 değiştir. |
